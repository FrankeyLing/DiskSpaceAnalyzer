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
// shared_ptr, so a session outlives navigation/tab close — no detached thread
// ever touches a freed tab or window.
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

// Starts directory scans. Multiple sessions may run concurrently (one per
// tab); each session is independent and self-cancelling.
class DirScanner {
public:
    DirScanner() = default;
    ~DirScanner() = default;

    // Start a new scan (non-blocking). Does NOT cancel any other session.
    std::shared_ptr<ScanSession> StartScan(const std::wstring& directory, HWND hwndNotify);

    // Ask a session's workers to stop (non-blocking).
    static void Cancel(const std::shared_ptr<ScanSession>& session);

    // Wait for every worker thread (process-wide) to exit.
    static void JoinAll();

private:
    static void WorkerThreadProc(std::shared_ptr<ScanSession> session);
    static uint64_t ComputeDirectorySize(const std::wstring& rootPath,
                                          std::atomic<bool>& cancelled);
    static bool IsSystemProtected(const std::wstring& name);
    static void EnumerateChildren(const std::wstring& directory, ScanSession& session);

    static void ThreadStarted();
    static void ThreadFinished();

    // Process-wide so tab A's generation can never collide with tab B's.
    static std::atomic<uint64_t> s_nextGeneration;
};
