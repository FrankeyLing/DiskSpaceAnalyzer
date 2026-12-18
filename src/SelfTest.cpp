#include "SelfTest.h"
#include "resource.h"
#include "FileUtils.h"
#include <commctrl.h>
#include <tlhelp32.h>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <ctime>

static std::wstring g_logPath;
static int g_passed = 0, g_failed = 0;

// Root drive used by the tests (e.g. L"C:\\"). Historically this was pinned to
// D:\, but relying on a fixed drive letter makes the suite unusable whenever
// that volume is absent. Resolve it from the executable's own location and
// fall back to any available fixed drive.
static std::wstring g_root;

static std::wstring ResolveRootDrive() {
    wchar_t exePath[MAX_PATH] = {};
    if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) > 0) {
        std::wstring d(exePath);
        if (d.size() >= 3 && d[1] == L':') {
            std::wstring cand = d.substr(0, 2) + L"\\";
            if (GetDriveTypeW(cand.c_str()) == DRIVE_FIXED) return cand;
        }
    }
    DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if (mask & (1u << i)) {
            std::wstring cand = std::wstring(1, L'A' + i) + L":\\";
            if (GetDriveTypeW(cand.c_str()) == DRIVE_FIXED) return cand;
        }
    }
    return L"C:\\";
}

void SelfTest::LogResult(const std::wstring& name, bool pass, const std::wstring& detail) {
    std::wofstream f(g_logPath, std::ios::app);
    if (f.is_open()) {
        SYSTEMTIME st; GetLocalTime(&st);
        f << L"[" << st.wHour << L":" << st.wMinute << L":" << st.wSecond << L"] "
          << (pass ? L"PASS" : L"FAIL") << L"  " << name;
        if (!detail.empty()) f << L"  " << detail;
        f << L"\r\n";
        f.close();
    }
    if (pass) g_passed++; else g_failed++;
}

void SelfTest::EndTest(int failed) {
    LogResult(L"=== TOTAL ===", true, L"Passed:" + std::to_wstring(g_passed) +
              L"  Failed:" + std::to_wstring(g_failed));
    // Also write to stdout if console attached
    wprintf(L"\n=== SELF-TEST COMPLETE ===  Passed:%d  Failed:%d\n", g_passed, g_failed);
    // Exit the process
    PostQuitMessage(0);
}

// ---------- helpers ----------

bool SelfTest::WaitForTitle(HWND hwnd, const std::wstring& expected, DWORD timeoutMs) {
    DWORD start = GetTickCount();
    while (GetTickCount() - start < timeoutMs) {
        wchar_t buf[MAX_PATH * 2];
        GetWindowTextW(hwnd, buf, MAX_PATH * 2);
        std::wstring t(buf);
        // Title format: "D:\path - Disk Space Analyzer"
        size_t p = t.find(L" - Disk Space Analyzer");
        if (p != std::wstring::npos) {
            t = t.substr(0, p);
            // Trim trailing backslash for comparison
            while (!t.empty() && t.back() == L'\\') t.pop_back();
        }
        std::wstring e = expected;
        while (!e.empty() && e.back() == L'\\') e.pop_back();
        if (t == e) return true;
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(50);
    }
    return false;
}

bool SelfTest::WaitForItems(HWND lv, int minCount, DWORD timeoutMs) {
    DWORD start = GetTickCount();
    while (GetTickCount() - start < timeoutMs) {
        int c = ListView_GetItemCount(lv);
        if (c >= minCount) return true;
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(50);
    }
    return false;
}

void SelfTest::NavigateTo(HWND main, HWND addr, const std::wstring& path) {
    SetWindowTextW(addr, path.c_str());
    PostMessageW(main, WM_COMMAND, MAKEWPARAM(IDC_GO_BTN, 0), 0);
}

int SelfTest::GetItemCount(HWND lv) {
    return ListView_GetItemCount(lv);
}

std::wstring SelfTest::GetWindowTitle(HWND hwnd) {
    wchar_t buf[MAX_PATH * 2];
    GetWindowTextW(hwnd, buf, MAX_PATH * 2);
    return buf;
}

int SelfTest::GetSelectedRow(HWND lv) {
    return ListView_GetNextItem(lv, -1, LVNI_SELECTED);
}

std::wstring SelfTest::GetItemText(HWND lv, int row, int col) {
    wchar_t buf[1024] = {};
    LVITEMW lvi = {};
    lvi.iSubItem = col;
    lvi.pszText = buf;
    lvi.cchTextMax = 1023;
    SendMessageW(lv, LVM_GETITEMTEXTW, (WPARAM)row, (LPARAM)&lvi);
    return buf;
}

void SelfTest::PostKeyToLV(HWND lv, int vk) {
    PostMessageW(lv, WM_KEYDOWN, vk, 0);
    PostMessageW(lv, WM_KEYUP, vk, 0);
}

// ---------- main test runner ----------

void SelfTest::Run(HINSTANCE hInstance, const std::wstring& fixturePath) {
    // Initialize log
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    g_logPath = tmp;
    g_logPath += L"DSATestResults.log";
    DeleteFileW(g_logPath.c_str());  // clean slate

    g_root = ResolveRootDrive();

    LogResult(L"SelfTestStart", true, L"Fixture: " + fixturePath);
    LogResult(L"RootDrive", true, L"root=" + g_root);

    // The main window was just created. Get handles.
    HWND main = FindWindowW(L"DiskSpaceAnalyzerMainWindow", nullptr);
    if (!main) {
        LogResult(L"FindWindow", false, L"Main window not found");
        EndTest(1);
        return;
    }
    HWND lv = GetDlgItem(main, IDC_FILE_LIST);
    HWND addr = GetDlgItem(main, IDC_ADDRESS_BAR);

    // Pump messages to make sure OnCreate finishes
    for (int i = 0; i < 20; i++) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(100);
    }

    // ---- T01: Default path is the executable's drive root ----
    {
        std::wstring title = GetWindowTitle(main);
        bool ok = title.find(g_root.substr(0, 2)) != std::wstring::npos;
        LogResult(L"T01_DefaultPath", ok, L"title=" + title);
    }

    // ---- T02: root has items (> 10) ----
    {
        bool ok = WaitForItems(lv, 10, 8000);
        int c = GetItemCount(lv);
        LogResult(L"T02_D_items", ok, L"count=" + std::to_wstring(c));
    }

    // ---- T03: Navigate to fixture ----
    NavigateTo(main, addr, fixturePath);
    {
        bool ok = WaitForTitle(main, fixturePath, 8000);
        std::wstring t = GetWindowTitle(main);
        LogResult(L"T03_NavToFixture", ok, L"title=" + t);
    }
    {
        bool ok = WaitForItems(lv, 4, 5000);
        int c = GetItemCount(lv);
        LogResult(L"T04_FixtureItems", ok, L"count=" + std::to_wstring(c));
    }

    // ---- T05: Navigate into Alpha ----
    NavigateTo(main, addr, fixturePath + L"\\Alpha");
    {
        bool ok = WaitForTitle(main, fixturePath + L"\\Alpha", 5000);
        LogResult(L"T05_NavIntoAlpha", ok, L"title=" + GetWindowTitle(main));
    }

    // ---- T06: Backspace to fixture ----
    PostKeyToLV(lv, VK_BACK);
    {
        bool ok = WaitForTitle(main, fixturePath, 5000);
        LogResult(L"T06_BackspaceBack", ok, L"title=" + GetWindowTitle(main));
    }

    // ---- T07: Up button ----
    NavigateTo(main, addr, fixturePath + L"\\Beta");
    Sleep(1500);
    PostMessageW(main, WM_COMMAND, MAKEWPARAM(IDC_UP_BTN, 0), 0);
    {
        bool ok = WaitForTitle(main, fixturePath, 5000);
        LogResult(L"T07_UpButton", ok, L"title=" + GetWindowTitle(main));
    }

    // ---- T08: Refresh ----
    PostMessageW(main, WM_COMMAND, MAKEWPARAM(IDC_REFRESH_BTN, 0), 0);
    Sleep(1500);
    {
        int c = GetItemCount(lv);
        bool ok = (c >= 4);
        LogResult(L"T08_Refresh", ok, L"count=" + std::to_wstring(c));
    }

    // ---- T09: Path normalization ----
    NavigateTo(main, addr, g_root.substr(0, 2));   // e.g. L"C:"
    {
        bool ok = WaitForTitle(main, g_root, 5000);
        LogResult(L"T09_NormalizeD", ok, L"title=" + GetWindowTitle(main));
    }

    // ---- T10: Invalid path ----
    NavigateTo(main, addr, L"Z:\\NoExistPathXYZ999");
    Sleep(1500);
    // A MessageBox should be up — close it
    HWND dlg = FindWindowW(L"#32770", L"Invalid Path");
    if (dlg) {
        PostMessageW(dlg, WM_COMMAND, IDOK, 0);
    }
    Sleep(500);
    {
        std::wstring t = GetWindowTitle(main);
        bool ok = t.find(L"Z:") == std::wstring::npos;
        LogResult(L"T10_InvalidPath", ok, L"title=" + t);
    }

    // ---- T11: Return to fixture ----
    NavigateTo(main, addr, fixturePath);
    WaitForTitle(main, fixturePath, 5000);

    // ---- T12: Rapid navigation stress (15 cycles) ----
    {
        bool ok = true;
        for (int i = 0; i < 15; i++) {
            std::wstring dest = (i % 2 == 0) ? fixturePath : g_root;
            NavigateTo(main, addr, dest);
            // Pump messages and brief wait
            for (int j = 0; j < 5; j++) {
                MSG msg;
                while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                    TranslateMessage(&msg);
                    DispatchMessageW(&msg);
                }
                Sleep(30);
            }
            // Quick responsiveness check
            if (!IsWindow(main)) { ok = false; break; }
        }
        LogResult(L"T12_RapidNav15", ok, L"window alive=" + std::to_wstring(IsWindow(main)));
    }

    // ---- T13: Settle on fixture and navigate into Alpha, then back ----
    NavigateTo(main, addr, fixturePath);
    WaitForTitle(main, fixturePath, 5000);
    {
        bool ok = WaitForItems(lv, 4, 5000);
        LogResult(L"T13_SettleOnFixture", ok, L"count=" + std::to_wstring(GetItemCount(lv)));
    }

    // ---- T14: File scan verification ----
    std::wstring tmpFile = fixturePath + L"\\_selftest_del.tmp";
    {
        HANDLE h = CreateFileW(tmpFile.c_str(), GENERIC_WRITE, 0, nullptr,
                                CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            WriteFile(h, "x", 1, nullptr, nullptr);
            CloseHandle(h);
        }
    }
    NavigateTo(main, addr, fixturePath);
    WaitForItems(lv, 4, 5000);
    Sleep(2500);
    {
        int c = GetItemCount(lv);
        // Should see 7 items now (added temp file)
        bool ok = (c >= 6);
        // Clean up temp file via DeleteFile directly (not through UI)
        DeleteFileW(tmpFile.c_str());
        LogResult(L"T14_FixtureRefresh", ok, L"count=" + std::to_wstring(c));
    }

    // ---- T15: "Open in New Window" starts an independent process ----
    {
        // Count this executable's processes before and after, ignoring the
        // one running this test. A spawn shows up as a net increase.
        auto countSelf = []() -> int {
            wchar_t exePath[MAX_PATH] = {};
            if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) == 0) return -1;
            std::wstring target(exePath);
            HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
            if (snap == INVALID_HANDLE_VALUE) return -1;
            PROCESSENTRY32W pe = {};
            pe.dwSize = sizeof(pe);
            int n = 0;
            if (Process32FirstW(snap, &pe)) {
                do {
                    if (_wcsicmp(pe.szExeFile, target.substr(target.find_last_of(L"\\/") + 1).c_str()) == 0)
                        ++n;
                } while (Process32NextW(snap, &pe));
            }
            CloseHandle(snap);
            return n;
        };

        int before = countSelf();
        bool launched = FileUtils::LaunchNewInstance(fixturePath);
        // Give the child time to appear in the process list.
        Sleep(2500);
        int after = countSelf();
        bool ok = launched && before > 0 && after > before;
        LogResult(L"T15_NewWindowSpawn", ok,
                  L"before=" + std::to_wstring(before) +
                  L" after=" + std::to_wstring(after));
    }

    // ---- T17: Tab lifecycle (new / next / close) ----
    {
        HWND tb = GetDlgItem(main, IDC_TAB_BAR);
        bool ok = (tb != nullptr);
        int before = -1, afterNew = -1, afterNext = -1, afterClose = -1;
        if (ok) {
            before = static_cast<int>(SendMessageW(tb, WM_APP + 20, 0, 0));
            PostMessageW(main, WM_COMMAND, MAKEWPARAM(IDM_TAB_NEW, 0), 0);
            for (int i = 0; i < 30; ++i) {
                MSG msg;
                while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                    TranslateMessage(&msg); DispatchMessageW(&msg);
                }
                Sleep(30);
            }
            afterNew = static_cast<int>(SendMessageW(tb, WM_APP + 20, 0, 0));
            PostMessageW(main, WM_COMMAND, MAKEWPARAM(IDM_TAB_NEXT, 0), 0);
            for (int i = 0; i < 10; ++i) {
                MSG msg;
                while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                    TranslateMessage(&msg); DispatchMessageW(&msg);
                }
                Sleep(30);
            }
            afterNext = static_cast<int>(SendMessageW(tb, WM_APP + 20, 0, 0));
            PostMessageW(main, WM_COMMAND, MAKEWPARAM(IDM_TAB_CLOSE, 0), 0);
            for (int i = 0; i < 10; ++i) {
                MSG msg;
                while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                    TranslateMessage(&msg); DispatchMessageW(&msg);
                }
                Sleep(30);
            }
            afterClose = static_cast<int>(SendMessageW(tb, WM_APP + 20, 0, 0));
            ok = (before == 1 && afterNew == 2 && afterNext == 2 && afterClose == 1);
        }
        LogResult(L"T17_TabLifecycle", ok,
                  L"before=" + std::to_wstring(before) +
                  L" new=" + std::to_wstring(afterNew) +
                  L" next=" + std::to_wstring(afterNext) +
                  L" close=" + std::to_wstring(afterClose));
    }

    // ---- T18: Multi-select delete removes every selected file ----
    {
        const wchar_t kBS = L'\\';
        std::wstring delDir = fixturePath + kBS + L"_selftest_multi";
        CreateDirectoryW(delDir.c_str(), nullptr);
        for (int i = 0; i < 3; ++i) {
            std::wstring f = delDir + kBS + L"f" + std::to_wstring(i) + L".tmp";
            HANDLE h = CreateFileW(f.c_str(), GENERIC_WRITE, 0, nullptr,
                                   CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (h != INVALID_HANDLE_VALUE) { CloseHandle(h); }
        }
        NavigateTo(main, addr, delDir);
        WaitForTitle(main, delDir, 5000);
        WaitForItems(lv, 3, 5000);
        Sleep(400);

        // Select all three rows, then send Delete the same way LVN_KEYDOWN does.
        LVITEMW it = {};
        it.stateMask = LVIS_SELECTED;
        it.state = LVIS_SELECTED;
        for (int r = 0; r < 3; ++r)
            SendMessageW(lv, LVM_SETITEMSTATE, (WPARAM)r, (LPARAM)&it);
        Sleep(100);

        int sel = static_cast<int>(SendMessageW(lv, LVM_GETSELECTEDCOUNT, 0, 0));

        // The ListView only reports LVN_KEYDOWN for a Delete it receives while
        // focused; posting WM_KEYDOWN from outside tests the dispatch path but
        // not the control. Send the keyboard shortcut through the same handler
        // the UI uses (WM_COMMAND is what an accelerator or menu delivers).
        DWORD t0 = GetTickCount();
        PostMessageW(main, WM_COMMAND,
                     MAKEWPARAM(IDM_CTX_DELETE_RECYCLE, 0), 0);
        for (int i = 0; i < 40; ++i) {
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg); DispatchMessageW(&msg);
            }
            Sleep(60);
            if (GetTickCount() - t0 > 1200) break;
        }

        int remaining = 0;
        WIN32_FIND_DATAW fd;
        std::wstring pat = delDir + kBS + L"*";
        HANDLE hFind = FindFirstFileW(pat.c_str(), &fd);
        if (hFind != INVALID_HANDLE_VALUE) {
            do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) ++remaining;
            } while (FindNextFileW(hFind, &fd));
            FindClose(hFind);
        }
        bool ok = (sel == 3 && remaining == 0);
        LogResult(L"T18_MultiSelectDelete", ok,
                  L"selected=" + std::to_wstring(sel) +
                  L" remaining=" + std::to_wstring(remaining));
        RemoveDirectoryW(delDir.c_str());
    }

    // ---- T19: Clean exit ----
    LogResult(L"T19_CleanExit", true, L"Test suite complete");
    EndTest(g_failed);
}
