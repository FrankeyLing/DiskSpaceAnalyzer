// Run on a desktop with Explorer and "Minimize to tray" enabled.
// The harness targets only the two windows it launches. It uses the native
// tray popup and sends callbacks to the window without moving the mouse.
//   cl /nologo /EHsc /std:c++17 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0601 ^
//      tools\tray_regression.cpp user32.lib shell32.lib
//   tray_regression.exe DiskSpaceAnalyzer.exe data
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#include <cstdio>
#include <string>
#include <stdexcept>
#include <filesystem>
#include "../src/resource.h"

namespace fs = std::filesystem;
constexpr UINT IconId = IDI_DISK_SPACE_ANALYZER;
constexpr UINT TrayMessage = WM_APP + 3;
constexpr wchar_t MainClass[] = L"DiskSpaceAnalyzerMainWindow";
constexpr wchar_t MenuClass[] = L"#32768";

static void Check(bool cond, const char* detail) {
    if (!cond)
        throw std::runtime_error(detail);
}
template <typename Func> static void Await(const char* detail, const Func& f, unsigned ms = 3500) {
    ULONGLONG until = GetTickCount64() + ms;
    do {
        if (f())
            return;
        Sleep(25);
    } while (GetTickCount64() < until);
    throw std::runtime_error(detail);
}
static void Pass(const char* label) {
    printf("PASS  %s\n", label);
    fflush(stdout);
}

class TestInstance {
    PROCESS_INFORMATION pi = {};
    HWND hwnd = nullptr;
    HWND tabs = nullptr;
    HWND list = nullptr;
    std::wstring title;
    bool Owned(HWND target) const {
        DWORD pid = 0;
        return target && pi.hProcess && WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT &&
               GetWindowThreadProcessId(target, &pid) == pi.dwThreadId && pi.dwProcessId == pid;
    }
    HWND Find(const wchar_t* cls) const {
        struct Search {
            const wchar_t* name;
            HWND found;
        } s{cls, nullptr};
        EnumThreadWindows(
            pi.dwThreadId,
            [](HWND h, LPARAM p) -> BOOL {
                auto& search = *reinterpret_cast<Search*>(p);
                wchar_t name[128] = {};
                if (GetClassNameW(h, name, 128) && wcscmp(search.name, name) == 0) {
                    search.found = h;
                    return FALSE;
                }
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&s));
        return Owned(s.found) ? s.found : nullptr;
    }
    void Post(HWND target, UINT msg, WPARAM w = 0, LPARAM l = 0) const {
        Check(Owned(target) && PostMessageW(target, msg, w, l), "Cannot post message to test window");
    }
    DWORD_PTR Query(HWND target, UINT msg, WPARAM w = 0, LPARAM l = 0) const {
        DWORD_PTR result = 0;
        Check(Owned(target) &&
                  SendMessageTimeoutW(target, msg, w, l, SMTO_ABORTIFHUNG | SMTO_BLOCK, 1500, &result),
              "Window did not respond to query");
        return result;
    }
    bool Icon(bool details = false) const {
        NOTIFYICONIDENTIFIER ident{};
        ident.cbSize = sizeof(ident);
        ident.hWnd = hwnd;
        ident.uID = IconId;
        RECT coords{};
        const auto res = Shell_NotifyIconGetRect(&ident, &coords);
        if (details) {
            printf("  HWND %p  icon result=0x%08lx [%ld,%ld-%ld,%ld]  visible=%d  iconic=%d\n", hwnd,
                   (unsigned long)res, coords.left, coords.top, coords.right, coords.bottom,
                   IsWindowVisible(hwnd), IsIconic(hwnd));
        }
        return SUCCEEDED(res);
    }
    void State(bool tray) const {
        try {
            Await(tray ? "Did not minimize to tray" : "Did not restore from tray", [&] {
                return Owned(hwnd) && (!!IsWindowVisible(hwnd) != tray) && (tray || !IsIconic(hwnd)) &&
                       Icon() == tray;
            });
        } catch (...) {
            Icon(true);
            throw;
        }
        Icon(true);
        wchar_t text[1024] = {};
        Check(GetWindowTextW(hwnd, text, 1024) > 0 && title == text, "Active folder changed");
        Check(Query(tabs, WM_APP + 20) == 2 && Query(tabs, WM_APP + 21) == 1, "Tab state lost");
        Check(Query(list, LVM_GETITEMCOUNT) > 0, "No files listed");
    }

public:
    void Start(const fs::path& binary, const fs::path& fixture) {
        std::wstring cmd = L"\"" + binary.wstring() + L"\" \"" + fixture.wstring() + L"\"";
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        Check(CreateProcessW(binary.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si,
                             &pi),
              "Could not launch test executable");
        Check(WaitForInputIdle(pi.hProcess, 8000) == 0, "Cannot wait for main window");
        Await("No application window", [&] {
            hwnd = Find(MainClass);
            return hwnd != nullptr;
        });
        printf("  test pid=%lu  HWND=%p\n", pi.dwProcessId, hwnd);
        title = fixture.wstring() + L" - Disk Space Analyzer";
        tabs = GetDlgItem(hwnd, IDC_TAB_BAR);
        list = GetDlgItem(hwnd, IDC_FILE_LIST);
        Check(Owned(tabs) && Owned(list) && !Icon(), "Invalid initial window or icon");
        const UINT state = GetMenuState(GetSystemMenu(hwnd, FALSE), IDM_MINIMIZE_TO_TRAY, MF_BYCOMMAND);
        Check(state != UINT(-1) && (state & MF_CHECKED), "Enable Minimize to tray before this test");
        Post(hwnd, WM_COMMAND, IDM_TAB_NEW);
        Await("Failed to create second tab",
              [&] { return Query(tabs, WM_APP + 20) == 2 && Query(list, LVM_GETITEMCOUNT) > 0; });
        Check(ShowWindowAsync(hwnd, SW_SHOWNOACTIVATE), "Cannot show test window");
        State(false);
        Pass("Test window has two tabs in the data folder and no tray icon");
    }
    void Minimize() const {
        Post(hwnd, WM_SYSCOMMAND, SC_MINIMIZE);
        State(true);
        Pass("System minimize hides the window and registers an icon");
    }
    void Restore(UINT event) const {
        Post(hwnd, TrayMessage, 0, MAKELPARAM(event, IconId));
        State(false);
        printf("  event=0x%x\n", event);
        Pass("Notification restores both tabs and removes the icon");
    }
    void VerifyAliveInTray() const {
        State(true);
        Pass("The other minimized window retains its own icon");
    }
    void Recreate() const {
        const auto created = RegisterWindowMessageW(L"TaskbarCreated");
        Check(created != 0, "RegisterWindowMessageW failed");
        Query(hwnd, created);
        State(true);
        Pass("TaskbarCreated leaves an existing tray icon reachable");
        NOTIFYICONDATAW icon{};
        icon.cbSize = sizeof(icon);
        icon.hWnd = hwnd;
        icon.uID = IconId;
        Check(Owned(hwnd), "Test window is gone");
        if (Shell_NotifyIconW(NIM_DELETE, &icon)) {
            Await("Test icon not cleared", [&] { return !Icon(); });
            Post(hwnd, created);
            State(true);
            Pass("TaskbarCreated restores the missing icon without restarting Explorer");
        } else {
            printf("INFO  Shell refused removal from test process, repeated message only\n");
        }
    }
    void Menu(bool exit) const {
        Post(hwnd, TrayMessage, MAKEWPARAM(48, 48), MAKELPARAM(WM_CONTEXTMENU, IconId));
        HWND popup = nullptr;
        Await("Tray popup did not appear", [&] {
            popup = Find(MenuClass);
            return popup && IsWindowVisible(popup);
        });
        const auto menu = reinterpret_cast<HMENU>(Query(popup, MN_GETHMENU));
        Check(menu && GetMenuItemCount(menu) == 3 && GetMenuItemID(menu, 0) == IDM_TRAY_RESTORE &&
                  GetMenuItemID(menu, 2) == IDM_FILE_EXIT,
              "Unexpected tray menu items");
        Pass("Tray popup contains Restore and Exit");
        Sleep(120);
        Check(Owned(popup) && IsWindowVisible(popup), "Popup closed prematurely");
        Post(popup, WM_CHAR, exit ? 'x' : 'r', 1);
        Await("Tray popup did not close", [&] { return !Owned(popup) || !IsWindowVisible(popup); });
        if (exit) {
            Exited();
            Pass("Tray Exit closes the process and removes the icon");
        } else {
            State(false);
            Pass("Tray Restore returns to the same tabs");
        }
    }
    void Close() const {
        Post(hwnd, WM_CLOSE);
        Exited();
        Pass("Window close terminates the process and clears any icon");
    }
    void Exited() const {
        DWORD code = 999;
        Check(WaitForSingleObject(pi.hProcess, 5000) == WAIT_OBJECT_0 &&
                  GetExitCodeProcess(pi.hProcess, &code) && code == 0,
              "Application did not exit cleanly");
        Await("Tray icon remains after process exit", [&] { return !Icon(); });
    }
    ~TestInstance() {
        if (!pi.hProcess)
            return;
        if (Owned(hwnd)) {
            if (auto popup = Find(MenuClass))
                PostMessageW(popup, WM_KEYDOWN, VK_ESCAPE, 1);
            PostMessageW(hwnd, WM_CANCELMODE, 0, 0);
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
        }
        if (WaitForSingleObject(pi.hProcess, 1500) == WAIT_TIMEOUT) {
            fprintf(stderr, "Test process %lu failed to close, stopping just that instance\n",
                    pi.dwProcessId);
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, 1500);
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
};

int wmain(int argc, wchar_t** argv) {
    try {
        Check(argc == 3, "Usage: tray_regression.exe <DiskSpaceAnalyzer.exe> <data folder>");
        const auto exe = fs::canonical(argv[1]), folder = fs::canonical(argv[2]);
        Check(exe.filename() == L"DiskSpaceAnalyzer.exe" &&
                  fs::is_regular_file(folder / L"DiskSpaceAnalyzer.ico") && folder.filename() == L"data",
              "Expected analyzer executable and data directory");
        TestInstance first, second;
        first.Start(exe, folder);
        first.Minimize();
        first.Recreate();
        first.Restore(WM_LBUTTONUP);
        first.Minimize();
        first.Restore(NIN_KEYSELECT);
        first.Minimize();
        first.Restore(NIN_SELECT);
        first.Minimize();
        second.Start(exe, folder);
        second.Minimize();
        first.VerifyAliveInTray();
        first.Menu(false);
        second.VerifyAliveInTray();
        first.Close();
        second.Menu(true);
        Pass("All tray checks completed");
        return 0;
    } catch (const std::exception& ex) {
        fprintf(stderr, "FAILED  %s\n", ex.what());
        return 1;
    }
}
