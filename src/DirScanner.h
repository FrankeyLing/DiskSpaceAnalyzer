#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string>
#include <vector>
#include <atomic>
#include <mutex>
#include <memory>
#include <thread>
#include <condition_variable>

// One item (file or folder) in a directory listing.
struct ScanItem {
    std::wstring name;
    std::wstring fullPath;
    uint64_t size;
    bool isDirectory;
    bool scanComplete;
    FILETIME lastModified;
    DWORD attributes;

    ScanItem()
        : size(0), isDirectory(false), scanComplete(false), attributes(0) {
        ZeroMemory(&lastModified, sizeof(lastModified));
    }
};

// A complete scan of one directory. Fully self-contained. Workers hold a
// shared_ptr, so a session outlives navigation/cancel — no detached thread
// ever touches DirScanner members or freed memory.
struct ScanSession {
    std::wstring rootPath;
    HWND hwndNotify = nullptr;

    std::vector<ScanItem> items;
    std::vector<size_t> taskQueue;   // indices into items (directories only)
    std::atomic<size_t> nextTask{ 0 };
    std::atomic<bool> cancelled{ false };
    std::atomic<int> completedTasks{ 0 };
    int totalTasks = 0;              // fixed before workers start
    std::atomic<uint64_t> generation{ 0 };
    std::atomic<bool> scanDone{ false };

    void NotifyItem(size_t index) {
        if (hwndNotify && IsWindow(hwndNotify)) {
            PostMessageW(hwndNotify, WM_APP + 1, static_cast<WPARAM>(index),
                         static_cast<LPARAM>(generation.load()));
        }
    }
    void NotifyComplete() {
        if (hwndNotify && IsWindow(hwndNotify)) {
            PostMessageW(hwndNotify, WM_APP + 2, 0,
                         static_cast<LPARAM>(generation.load()));
        }
    }
};

// Scanner: runs one ScanSession at a time, never blocks the UI thread.
class DirScanner {
public:
    DirScanner();
    ~DirScanner();

    // Start a new scan (non-blocking). Cancels previous session; its workers
    // self-terminate. Returns the new session.
    std::shared_ptr<ScanSession> StartScan(const std::wstring& directory, HWND hwndNotify);

    // Cancel current session (non-blocking).
    void CancelCurrent();

    // Wait for every worker to exit. Called ONLY from destructor.
    void JoinAll();

    // Current session (may be null). Thread-safe.
    std::shared_ptr<ScanSession> Current() const;

private:
    static void WorkerThreadProc(std::shared_ptr<ScanSession> session, DirScanner* self);
    static uint64_t ComputeDirectorySize(const std::wstring& rootPath,
                                          std::atomic<bool>& cancelled);
    static bool IsSystemProtected(const std::wstring& name);
    static void EnumerateChildren(const std::wstring& directory, ScanSession& session);

    void ThreadStarted();
    void ThreadFinished();

    std::shared_ptr<ScanSession> m_current;
    mutable std::mutex m_currentMutex;

    std::mutex m_trackMutex;
    std::condition_variable m_trackCv;
    int m_liveThreads = 0;

    std::atomic<uint64_t> m_nextGeneration{ 0 };
};
