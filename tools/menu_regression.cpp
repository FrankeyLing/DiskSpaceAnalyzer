// Regression harness for the duplicate context menu bug (fixed in v1.1.1).
//
// A single physical right click used to open two menus, because the ListView
// reported it through both NM_RCLICK and WM_CONTEXTMENU. The user saw the
// menu vanish and immediately reappear after picking an item.
//
// This harness opens the menu with a REAL right click, dismisses it with a
// REAL left click on a menu item, then polls whether any popup menu is still
// visible. It cannot live in the in-process self-test: a modal menu loop is
// not reproducible from inside the app's own message pump.
//
// Build (repo root, after building DiskSpaceAnalyzer.exe):
//   cl /nologo /EHsc /std:c++17 /O2 /DUNICODE /D_UNICODE ^
//      tools\menu_regression.cpp /Fe:menu_regression.exe user32.lib comctl32.lib
//
// Run with the exe and a Target\ directory side by side:
//   menu_regression.exe 0     :: item 0 = Open
//   menu_regression.exe 1     :: item 1 = Open in New Window
//
// Expect: MENUS_OPEN=1, REAPPEAR_SAMPLES=0, RUN1_RESULT=CLEAN
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <cstdio>
#include <string>
#include <vector>

static DWORD g_pid = 0;
static HWND  g_main = nullptr;

static BOOL CALLBACK FindMain(HWND h, LPARAM) {
    DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
    if (pid != g_pid) return TRUE;
    wchar_t c[128] = {};
    GetClassNameW(h, c, 128);
    if (_wcsicmp(c, L"DiskSpaceAnalyzerMainWindow") == 0) { g_main = h; return FALSE; }
    return TRUE;
}

static BOOL CALLBACK CollectMenu(HWND h, LPARAM lp) {
    auto* v = reinterpret_cast<std::vector<HWND>*>(lp);
    wchar_t c[64] = {};
    GetClassNameW(h, c, 64);
    if (_wcsicmp(c, L"#32768") == 0 && IsWindowVisible(h)) v->push_back(h);
    return TRUE;
}

static std::vector<HWND> Menus() {
    std::vector<HWND> v;
    EnumWindows(CollectMenu, reinterpret_cast<LPARAM>(&v));
    return v;
}

static void RealClick(int x, int y, bool right) {
    SetCursorPos(x, y); Sleep(200);
    INPUT a[1] = {};
    a[0].type = INPUT_MOUSE;
    a[0].mi.dwFlags = right ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_LEFTDOWN;
    SendInput(1, a, sizeof(INPUT));
    Sleep(140);
    INPUT b[1] = {};
    b[0].type = INPUT_MOUSE;
    b[0].mi.dwFlags = right ? MOUSEEVENTF_RIGHTUP : MOUSEEVENTF_LEFTUP;
    SendInput(1, b, sizeof(INPUT));
}

static const char* RunOne(const wchar_t* exe, const wchar_t* target, int itemIndex) {
    std::wstring cmd = std::wstring(L"\"") + exe + L"\" \"" + target + L"\"";
    STARTUPINFOW si = {}; si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(exe, &cmd[0], nullptr, nullptr, FALSE, 0,
                        nullptr, nullptr, &si, &pi)) {
        printf("LAUNCH_FAIL %lu\n", GetLastError());
        return "LAUNCH_FAIL";
    }
    g_pid = pi.dwProcessId;
    g_main = nullptr;
    for (int i = 0; i < 60 && !g_main; ++i) { Sleep(200); EnumWindows(FindMain, 0); }
    if (!g_main) { TerminateProcess(pi.hProcess, 1); return "NO_WINDOW"; }

    SetForegroundWindow(g_main);
    Sleep(900);

    HWND lv = GetDlgItem(g_main, 1003);
    int n = 0;
    for (int i = 0; i < 40; ++i) {
        n = (int)SendMessageW(lv, LVM_GETITEMCOUNT, 0, 0);
        if (n > 0) break;
        Sleep(300);
    }
    RECT lr = {};
    GetWindowRect(lv, &lr);
    if (n <= 0) { TerminateProcess(pi.hProcess, 1); return "NO_ITEMS"; }

    int sx = lr.left + 40;
    int sy = lr.top + 26 + 10;

    RealClick(sx, sy, true);
    Sleep(1000);

    std::vector<HWND> m1 = Menus();
    printf("MENUS_OPEN=%d\n", (int)m1.size());
    if (m1.empty()) { TerminateProcess(pi.hProcess, 1); return "NO_MENU"; }

    RECT wm = {};
    GetWindowRect(m1[0], &wm);
    int mx = wm.left + 60;
    int my = wm.top + 12 + itemIndex * 24;
    printf("CLICK_ITEM=%d at %d,%d\n", itemIndex, mx, my);

    RealClick(mx, my, false);

    int reappear = 0;
    for (int i = 0; i < 16; ++i) {
        Sleep(250);
        if (!Menus().empty()) {
            ++reappear;
            if (reappear == 1) printf("  menu still visible at t=%dms\n", (i + 1) * 250);
        }
    }
    printf("REAPPEAR_SAMPLES=%d\n", reappear);
    TerminateProcess(pi.hProcess, 0);
    return reappear == 0 ? "CLEAN" : "BUG";
}

int wmain(int argc, wchar_t** argv) {
    wchar_t dir[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, dir, MAX_PATH);
    std::wstring base(dir);
    base = base.substr(0, base.find_last_of(L"\\/"));
    std::wstring exe = base + L"\\DiskSpaceAnalyzer.exe";
    std::wstring target = base + L"\\Target";

    // Item 0 = Open, item 1 = Open in New Window
    int idx = (argc > 1) ? _wtoi(argv[1]) : 0;
    const char* r1 = RunOne(exe.c_str(), target.c_str(), idx);
    printf("RUN1_RESULT=%s\n", r1);
    return 0;
}