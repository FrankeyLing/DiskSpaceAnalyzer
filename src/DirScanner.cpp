#include "DirScanner.h"
#include "resource.h"
#include <algorithm>

DirScanner::DirScanner() = default;

DirScanner::~DirScanner() {
    JoinAll();
}

std::shared_ptr<ScanSession> DirScanner::Current() const {
    std::lock_guard<std::mutex> lock(m_currentMutex);
    return m_current;
}

void DirScanner::CancelCurrent() {
    std::shared_ptr<ScanSession> s;
    {
        std::lock_guard<std::mutex> lock(m_currentMutex);
        s = m_current;
    }
    if (s) s->cancelled.store(true);
}

void DirScanner::ThreadStarted() {
    std::lock_guard<std::mutex> lock(m_trackMutex);
    ++m_liveThreads;
}

void DirScanner::ThreadFinished() {
    {
        std::lock_guard<std::mutex> lock(m_trackMutex);
        --m_liveThreads;
    }
    m_trackCv.notify_all();
}

void DirScanner::JoinAll() {
    {
        std::lock_guard<std::mutex> lock(m_currentMutex);
        if (m_current) m_current->cancelled.store(true);
    }
    std::unique_lock<std::mutex> lock(m_trackMutex);
    m_trackCv.wait(lock, [&] { return m_liveThreads == 0; });
}

std::shared_ptr<ScanSession> DirScanner::StartScan(const std::wstring& directory,
                                                     HWND hwndNotify) {
    // Cancel previous session (non-blocking); its workers self-terminate.
    {
        std::lock_guard<std::mutex> lock(m_currentMutex);
        if (m_current) m_current->cancelled.store(true);
    }

    auto session = std::make_shared<ScanSession>();
    session->rootPath = directory;
    session->hwndNotify = hwndNotify;
    session->generation = m_nextGeneration.fetch_add(1) + 1;

    // Fast synchronous enumeration of immediate children
    EnumerateChildren(directory, *session);

    // Build task queue (directories only); files already complete
    for (size_t i = 0; i < session->items.size(); ++i) {
        if (session->items[i].isDirectory)
            session->taskQueue.push_back(i);
    }
    session->totalTasks = static_cast<int>(session->taskQueue.size());

    // Publish as current
    {
        std::lock_guard<std::mutex> lock(m_currentMutex);
        m_current = session;
    }

    if (session->totalTasks == 0) {
        session->scanDone.store(true);
        session->NotifyComplete();
        return session;
    }

    unsigned int threadCount = std::thread::hardware_concurrency();
    if (threadCount == 0) threadCount = 4;
    if (threadCount > 32) threadCount = 32;
    if (threadCount > static_cast<unsigned int>(session->totalTasks))
        threadCount = static_cast<unsigned int>(session->totalTasks);
    if (threadCount < 1) threadCount = 1;

    for (unsigned int i = 0; i < threadCount; ++i) {
        ThreadStarted();
        std::thread([this, session]() { WorkerThreadProc(session, this); }).detach();
    }
    return session;
}

// ---------------- enumeration ----------------

void DirScanner::EnumerateChildren(const std::wstring& directory, ScanSession& session) {
    std::wstring searchPath = directory;
    if (!searchPath.empty() && searchPath.back() != L'\\')
        searchPath += L'\\';
    searchPath += L'*';

    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(searchPath.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE)
        return;

    session.items.reserve(512);

    do {
        if (fd.cFileName[0] == L'.') {
            if (fd.cFileName[1] == L'\0' ||
                (fd.cFileName[1] == L'.' && fd.cFileName[2] == L'\0'))
                continue;
        }

        ScanItem item;
        item.name = fd.cFileName;
        item.fullPath = directory;
        if (item.fullPath.back() != L'\\')
            item.fullPath += L'\\';
        item.fullPath += fd.cFileName;
        item.lastModified = fd.ftLastWriteTime;
        item.attributes = fd.dwFileAttributes;

        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
                continue;  // skip junctions/symlinks
            item.isDirectory = true;
            item.size = 0;
            item.scanComplete = false;
        } else {
            item.isDirectory = false;
            ULARGE_INTEGER fs;
            fs.LowPart = fd.nFileSizeLow;
            fs.HighPart = fd.nFileSizeHigh;
            item.size = fs.QuadPart;
            item.scanComplete = true;
        }
        session.items.push_back(std::move(item));
    } while (FindNextFileW(hFind, &fd));

    FindClose(hFind);
}

// ---------------- size computation ----------------

bool DirScanner::IsSystemProtected(const std::wstring& name) {
    static const wchar_t* protectedNames[] = {
        L"System Volume Information",
        L"$Recycle.Bin",
        L"$WinREAgent",
        L"Recovery",
        L"Config.Msi",
        L"MSOCache",
        L"$WINDOWS.~BT",
        L"$Windows.~WS",
        L"WindowsApps",
        L"WinSxS",
    };
    for (const auto* pn : protectedNames) {
        if (_wcsicmp(name.c_str(), pn) == 0)
            return true;
    }
    return false;
}

uint64_t DirScanner::ComputeDirectorySize(const std::wstring& rootPath,
                                           std::atomic<bool>& cancelled) {
    uint64_t totalSize = 0;

    // Iterative DFS using explicit stack — no recursion, no stack overflow.
    std::vector<std::wstring> stack;
    stack.reserve(256);
    stack.push_back(rootPath);

    while (!stack.empty()) {
        if (cancelled.load())
            return totalSize;

        std::wstring current = std::move(stack.back());
        stack.pop_back();

        std::wstring searchPath = current;
        if (!searchPath.empty() && searchPath.back() != L'\\')
            searchPath += L'\\';
        searchPath += L'*';

        WIN32_FIND_DATAW fd;
        HANDLE hFind = FindFirstFileW(searchPath.c_str(), &fd);
        if (hFind == INVALID_HANDLE_VALUE)
            continue;  // access denied / vanished — skip silently

        std::vector<std::wstring> subDirs;
        subDirs.reserve(64);

        do {
            if (cancelled.load()) {
                FindClose(hFind);
                return totalSize;
            }

            if (fd.cFileName[0] == L'.') {
                if (fd.cFileName[1] == L'\0' ||
                    (fd.cFileName[1] == L'.' && fd.cFileName[2] == L'\0'))
                    continue;
            }

            DWORD attrs = fd.dwFileAttributes;
            if (attrs & FILE_ATTRIBUTE_REPARSE_POINT)
                continue;

            if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
                if (IsSystemProtected(fd.cFileName))
                    continue;
                std::wstring subPath = current;
                if (subPath.back() != L'\\')
                    subPath += L'\\';
                subPath += fd.cFileName;
                subDirs.push_back(std::move(subPath));
            } else {
                ULARGE_INTEGER fs;
                fs.LowPart = fd.nFileSizeLow;
                fs.HighPart = fd.nFileSizeHigh;
                totalSize += fs.QuadPart;
            }
        } while (FindNextFileW(hFind, &fd));

        FindClose(hFind);

        for (auto it = subDirs.rbegin(); it != subDirs.rend(); ++it)
            stack.push_back(std::move(*it));
    }
    return totalSize;
}

// ---------------- worker ----------------

void DirScanner::WorkerThreadProc(std::shared_ptr<ScanSession> session,
                                   DirScanner* self) {
    while (true) {
        if (session->cancelled.load())
            break;

        size_t taskIndex = session->nextTask.fetch_add(1);
        if (taskIndex >= session->taskQueue.size())
            break;

        size_t itemIndex = session->taskQueue[taskIndex];
        const std::wstring dirPath = session->items[itemIndex].fullPath;

        uint64_t size = ComputeDirectorySize(dirPath, session->cancelled);

        if (session->cancelled.load())
            break;

        session->items[itemIndex].size = size;
        session->items[itemIndex].scanComplete = true;
        session->NotifyItem(itemIndex);

        int done = session->completedTasks.fetch_add(1) + 1;
        if (done >= session->totalTasks) {
            session->scanDone.store(true);
            session->NotifyComplete();
        }
    }

    self->ThreadFinished();
}
