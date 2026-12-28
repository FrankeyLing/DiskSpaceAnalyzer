#include "MainWindow.h"
#include <shellapi.h>
#include <windowsx.h>
#include <algorithm>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "gdi32.lib")

const wchar_t* MainWindow::CLASS_NAME = L"DiskSpaceAnalyzerMainWindow";

// Custom scan messages (must match DirScanner's WM_APP usage)
#define WM_SCAN_ITEM    (WM_APP + 1)
#define WM_SCAN_DONE    (WM_APP + 2)

namespace {

constexpr UINT WM_TRAYICON = WM_APP + 3;
constexpr UINT WM_HIDE_IN_TRAY = WM_APP + 4;
constexpr wchar_t SettingsKey[] = L"Software\\FrankeyLing\\DiskSpaceAnalyzer";
constexpr wchar_t TraySetting[] = L"MinimizeToTray";

bool MinimizeToTray() {
    DWORD enabled = 1;
    DWORD size = sizeof(enabled);
    return RegGetValueW(HKEY_CURRENT_USER, SettingsKey, TraySetting, RRF_RT_REG_DWORD,
                        nullptr, &enabled, &size) != ERROR_SUCCESS || enabled != 0;
}

NOTIFYICONDATAW TrayIcon(HWND hwnd) {
    NOTIFYICONDATAW icon = {};
    icon.cbSize = sizeof(icon);
    icon.hWnd = hwnd;  // The window and ID together distinguish separate instances.
    icon.uID = IDI_DISK_SPACE_ANALYZER;
    return icon;
}

std::wstring TabTitleFor(const std::wstring& path) {
    if (path.empty()) return L"New Tab";
    // Drive root: keep as-is ("C:\").
    if (path.size() <= 3 && path.find(L':') != std::wstring::npos) return path;
    std::wstring clean = path;
    while (clean.size() > 3 && clean.back() == L'\\') clean.pop_back();
    size_t pos = clean.find_last_of(L'\\');
    if (pos != std::wstring::npos && pos + 1 < clean.size())
        return clean.substr(pos + 1);
    return clean;
}

} // namespace

MainWindow::MainWindow(HINSTANCE hInstance, const std::wstring& initialPath)
    : m_hInstance(hInstance), m_initialPath(initialPath) {}

MainWindow::~MainWindow() {
    // Ensure all worker threads are joined before destruction completes.
    DirScanner::JoinAll();
    if (m_hAccel) DestroyAcceleratorTable(m_hAccel);
    if (m_hFont) DeleteObject(m_hFont);
}

bool MainWindow::Create(int nCmdShow) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = WndProcStatic;
    wc.cbWndExtra = sizeof(LONG_PTR);
    wc.hInstance = m_hInstance;
    const auto icon = MAKEINTRESOURCEW(IDI_DISK_SPACE_ANALYZER);
    wc.hIcon = LoadIconW(m_hInstance, icon);
    wc.hIconSm = static_cast<HICON>(LoadImageW(m_hInstance, icon, IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = CLASS_NAME;

    if (!RegisterClassExW(&wc)) return false;

    m_hwnd = CreateWindowExW(
        0, CLASS_NAME, APP_TITLE,
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, DEFAULT_WIDTH, DEFAULT_HEIGHT,
        nullptr, nullptr, m_hInstance, this);

    if (!m_hwnd) return false;
    ShowWindow(m_hwnd, nCmdShow);
    UpdateWindow(m_hwnd);
    return true;
}

int MainWindow::Run() {
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (!m_hAccel || !TranslateAcceleratorW(m_hwnd, m_hAccel, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return static_cast<int>(msg.wParam);
}

LRESULT CALLBACK MainWindow::WndProcStatic(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    MainWindow* pThis = nullptr;
    if (msg == WM_NCCREATE) {
        CREATESTRUCT* cs = reinterpret_cast<CREATESTRUCT*>(lp);
        pThis = static_cast<MainWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pThis));
        pThis->m_hwnd = hwnd;
    } else {
        pThis = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (pThis) return pThis->WndProc(msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT MainWindow::WndProc(UINT msg, WPARAM wp, LPARAM lp) {
    if (m_inTray && msg == m_taskbarCreated) {
        // Explorer may have restarted. Keep the window reachable on failure.
        if (!AddTrayIcon()) ShowWindow(m_hwnd, SW_RESTORE);
        return 0;
    }
    switch (msg) {
    case WM_CREATE:        return OnCreate();
    case WM_DESTROY:       return OnDestroy();
    case WM_INITMENUPOPUP:
        if (HIWORD(lp)) {
            CheckMenuItem(reinterpret_cast<HMENU>(wp), IDM_MINIMIZE_TO_TRAY,
                          MF_BYCOMMAND | (MinimizeToTray() ? MF_CHECKED : MF_UNCHECKED));
        }
        break;
    case WM_SYSCOMMAND:
        if ((wp & 0xFFF0) == IDM_MINIMIZE_TO_TRAY) {
            const DWORD enabled = !MinimizeToTray();
            if (RegSetKeyValueW(HKEY_CURRENT_USER, SettingsKey, TraySetting,
                                REG_DWORD, &enabled, sizeof(enabled)) != ERROR_SUCCESS) {
                MessageBoxW(m_hwnd, L"Could not save the minimize preference.",
                            APP_TITLE, MB_OK | MB_ICONWARNING);
            }
            return 0;
        }
        break;
    case WM_SIZE:
        if (wp == SIZE_MINIMIZED) {
            // Let Windows finish minimizing before changing visibility.
            if (MinimizeToTray()) PostMessageW(m_hwnd, WM_HIDE_IN_TRAY, 0, 0);
            return 0;
        }
        if (wp == SIZE_RESTORED || wp == SIZE_MAXIMIZED) RemoveTrayIcon();
        return OnSize(LOWORD(lp), HIWORD(lp));
    case WM_HIDE_IN_TRAY:
        if (!m_inDestroy && !m_inTray && IsIconic(m_hwnd) && AddTrayIcon()) {
            m_inTray = true;
            ShowWindow(m_hwnd, SW_HIDE);
        }
        return 0;
    case WM_TRAYICON:
        if (m_inTray && HIWORD(lp) == IDI_DISK_SPACE_ANALYZER) OnTrayIcon(wp, lp);
        return 0;
    case WM_NOTIFY:        return OnNotify(reinterpret_cast<NMHDR*>(lp));
    case WM_CONTEXTMENU:   return OnContextMenu(reinterpret_cast<HWND>(wp),
                                                 GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
    case WM_COMMAND:       return OnCommand(LOWORD(wp), HIWORD(wp),
                                             reinterpret_cast<HWND>(lp));
    case WM_TIMER:         return OnTimer(wp);
    case WM_SCAN_ITEM:     return OnScanItemReady(wp, lp);
    case WM_SCAN_DONE:     return OnScanComplete(wp, lp);
    case WM_GETMINMAXINFO: return OnGetMinMaxInfo(lp);
    case WM_MOUSEWHEEL:    return OnMouseWheel(wp, lp);
    }
    return DefWindowProcW(m_hwnd, msg, wp, lp);
}

bool MainWindow::AddTrayIcon() {
    auto icon = TrayIcon(m_hwnd);
    icon.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    icon.uCallbackMessage = WM_TRAYICON;
    icon.hIcon = reinterpret_cast<HICON>(GetClassLongPtrW(m_hwnd, GCLP_HICONSM));
    if (!m_taskbarCreated || !icon.hIcon) return false;
    GetWindowTextW(m_hwnd, icon.szTip, ARRAYSIZE(icon.szTip));
    // A taskbar refresh can leave the earlier icon in place.
    if (!Shell_NotifyIconW(NIM_ADD, &icon) && !Shell_NotifyIconW(NIM_MODIFY, &icon))
        return false;
    icon.uVersion = NOTIFYICON_VERSION_4;
    if (Shell_NotifyIconW(NIM_SETVERSION, &icon)) return true;
    Shell_NotifyIconW(NIM_DELETE, &icon);
    return false;
}

void MainWindow::RemoveTrayIcon() {
    if (!m_inTray) return;
    m_inTray = false;
    auto icon = TrayIcon(m_hwnd);
    Shell_NotifyIconW(NIM_DELETE, &icon);
}

void MainWindow::OnTrayIcon(WPARAM wp, LPARAM lp) {
    if (m_menuOpen) return;
    const UINT event = LOWORD(lp);
    if (event == WM_CONTEXTMENU) {
        HMENU menu = CreatePopupMenu();
        if (!menu) return;
        AppendMenuW(menu, MF_STRING, IDM_TRAY_RESTORE, L"&Restore");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, IDM_FILE_EXIT, L"E&xit");
        SetMenuDefaultItem(menu, IDM_TRAY_RESTORE, FALSE);
        m_menuOpen = true;
        SetForegroundWindow(m_hwnd);
        const UINT command = TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD,
                                            GET_X_LPARAM(wp), GET_Y_LPARAM(wp), 0, m_hwnd, nullptr);
        DestroyMenu(menu);
        m_menuOpen = false;
        if (!m_inTray) return;
        PostMessageW(m_hwnd, WM_NULL, 0, 0);
        if (command == IDM_FILE_EXIT) {
            PostMessageW(m_hwnd, WM_CLOSE, 0, 0);
            return;
        }
        if (command != IDM_TRAY_RESTORE) {
            auto icon = TrayIcon(m_hwnd);
            Shell_NotifyIconW(NIM_SETFOCUS, &icon);
            return;
        }
    } else if (event != WM_LBUTTONUP && event != NIN_SELECT && event != NIN_KEYSELECT) {
        return;
    }
    ShowWindow(m_hwnd, SW_RESTORE);
    SetForegroundWindow(m_hwnd);
}

LRESULT MainWindow::OnGetMinMaxInfo(LPARAM lp) {
    MINMAXINFO* mmi = reinterpret_cast<MINMAXINFO*>(lp);
    mmi->ptMinTrackSize.x = MIN_WIDTH;
    mmi->ptMinTrackSize.y = MIN_HEIGHT;
    return 0;
}

LRESULT MainWindow::OnMouseWheel(WPARAM wp, LPARAM lp) {
    // Ctrl+wheel switches tabs, matching browser/editor conventions.
    if (GET_KEYSTATE_WPARAM(wp) & MK_CONTROL) {
        int delta = GET_WHEEL_DELTA_WPARAM(wp);
        if (delta > 0) SelectNextTab(-1);
        else if (delta < 0) SelectNextTab(1);
        return 0;
    }
    return DefWindowProcW(m_hwnd, WM_MOUSEWHEEL, wp, lp);
}

// ===================== lifecycle =====================

LRESULT MainWindow::OnCreate() {
    HMENU systemMenu = GetSystemMenu(m_hwnd, FALSE);
    InsertMenuW(systemMenu, SC_CLOSE, MF_BYCOMMAND | MF_STRING |
                (MinimizeToTray() ? MF_CHECKED : MF_UNCHECKED),
                IDM_MINIMIZE_TO_TRAY, L"Minimize to &tray");
    InsertMenuW(systemMenu, SC_CLOSE, MF_BYCOMMAND | MF_SEPARATOR, 0, nullptr);

    NONCLIENTMETRICSW ncm = {};
    ncm.cbSize = sizeof(ncm);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    m_hFont = CreateFontIndirectW(&ncm.lfMessageFont);

    CreateTabBar();
    CreateAddressBar();
    CreateListView();
    CreateStatusBar();

    // Global shortcuts: work regardless of which child has focus.
    ACCEL accels[] = {
        { FVIRTKEY | FCONTROL,          'T',      IDM_TAB_NEW },
        { FVIRTKEY | FCONTROL,          'W',      IDM_TAB_CLOSE },
        { FVIRTKEY | FCONTROL,          VK_TAB,   IDM_TAB_NEXT },
        { FVIRTKEY | FCONTROL | FSHIFT, VK_TAB,   IDM_TAB_PREV },
        { FVIRTKEY,                     VK_F5,    IDM_VIEW_REFRESH },
        { FVIRTKEY | FCONTROL,          '1',      IDM_TAB_SELECT_BASE + 0 },
        { FVIRTKEY | FCONTROL,          '2',      IDM_TAB_SELECT_BASE + 1 },
        { FVIRTKEY | FCONTROL,          '3',      IDM_TAB_SELECT_BASE + 2 },
        { FVIRTKEY | FCONTROL,          '4',      IDM_TAB_SELECT_BASE + 3 },
        { FVIRTKEY | FCONTROL,          '5',      IDM_TAB_SELECT_BASE + 4 },
        { FVIRTKEY | FCONTROL,          '6',      IDM_TAB_SELECT_BASE + 5 },
        { FVIRTKEY | FCONTROL,          '7',      IDM_TAB_SELECT_BASE + 6 },
        { FVIRTKEY | FCONTROL,          '8',      IDM_TAB_SELECT_BASE + 7 },
        { FVIRTKEY | FCONTROL,          '9',      IDM_TAB_SELECT_BASE + 8 },
    };
    m_hAccel = CreateAcceleratorTableW(accels, static_cast<int>(sizeof(accels) / sizeof(accels[0])));

    // Start at the directory given on the command line when it exists.
    // Otherwise fall back to the root of the drive the executable lives on,
    // then to D:\ and C:\ if anything goes wrong.
    std::wstring startPath;
    if (!m_initialPath.empty() && FileUtils::PathExists(m_initialPath)) {
        startPath = m_initialPath;
    }
    if (startPath.empty()) {
        wchar_t exePath[MAX_PATH] = {};
        if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) > 0) {
            std::wstring dir(exePath);
            if (dir.size() >= 3 && dir[1] == L':') {
                startPath = dir.substr(0, 2) + L"\\";
            }
        }
        if (startPath.empty() || !FileUtils::PathExists(startPath)) {
            startPath = FileUtils::PathExists(L"D:\\") ? L"D:\\" : L"C:\\";
        }
    }
    NewTab(startPath);
    SetFocus(m_hwndListView);
    return 0;
}

LRESULT MainWindow::OnDestroy() {
    // Stop accepting updates and tear down every tab's scanner session.
    m_inDestroy = true;
    RemoveTrayIcon();
    for (auto& t : m_tabs) {
        if (t && t->session) t->session->cancelled.store(true);
    }
    m_tabs.clear();
    m_activeTab = -1;
    DirScanner::JoinAll();
    KillTimer(m_hwnd, IDT_STATUSBAR_UPDATE);
    PostQuitMessage(0);
    return 0;
}

LRESULT MainWindow::OnSize(int width, int height) {
    LayoutControls(width, height);
    return 0;
}

LRESULT MainWindow::OnTimer(WPARAM timerId) {
    if (timerId == IDT_STATUSBAR_UPDATE) {
        UpdateStatusBar();
        // Idle fallback: if the active tab finished but the completion
        // message was dropped.
        if (HasActiveTab()) {
            TabState& t = ActiveTab();
            if (t.isScanning && t.session && t.session->scanDone.load()) {
                t.isScanning = false;
                KillTimer(m_hwnd, IDT_STATUSBAR_UPDATE);
                SortItems(t.sortColumn, t.sortAscending);
                UpdateStatusBar();
                SetStatusText(0, L"Scan complete");
            }
        }
    }
    return 0;
}

// ===================== tabs =====================

TabState& MainWindow::ActiveTab() {
    return *m_tabs[m_activeTab];
}

bool MainWindow::HasActiveTab() const {
    return m_activeTab >= 0 && m_activeTab < static_cast<int>(m_tabs.size());
}

int MainWindow::TabIndexForSessionGeneration(uint64_t generation) const {
    for (size_t i = 0; i < m_tabs.size(); ++i) {
        if (m_tabs[i] && m_tabs[i]->currentGen == generation)
            return static_cast<int>(i);
    }
    return -1;
}

void MainWindow::CreateTabBar() {
    m_tabBar = std::make_unique<TabBar>();
    if (!m_tabBar->Create(m_hwnd, m_hInstance, IDC_TAB_BAR)) {
        m_tabBar.reset();
        return;
    }
    m_hwndTabBar = m_tabBar->GetHwnd();
    if (m_hFont) m_tabBar->SetFont(m_hFont);

    m_tabBar->OnSelect = [this](int index) {
        SelectTab(index);
        SetFocus(m_hwndListView);
    };
    m_tabBar->OnClose = [this](int index) {
        CloseTab(index);
    };
    m_tabBar->OnNew = [this]() {
        NewTab(L"");
        SetFocus(m_hwndAddressBar);
    };
    m_tabBar->OnContextMenu = [this](int index, POINT pt) {
        ShowTabContextMenu(index, pt);
    };
}

void MainWindow::NewTab(const std::wstring& path) {
    // An empty path means "same folder as the current tab" (Explorer's
    // Ctrl+N behavior). That avoids dead blank tabs: every tab always points
    // at a real directory and starts its scan immediately.
    std::wstring startPath = path;
    if (startPath.empty() && HasActiveTab() && !ActiveTab().currentPath.empty())
        startPath = ActiveTab().currentPath;

    auto tab = std::make_unique<TabState>();
    m_tabs.push_back(std::move(tab));
    m_activeTab = static_cast<int>(m_tabs.size()) - 1;

    if (!startPath.empty()) {
        NavigateTo(startPath);
    } else {
        ApplyTabToControls();
        RefreshTabBar();
        UpdateWindowTitle();
        UpdateStatusBar();
    }
    RefreshTabBar();
}

void MainWindow::CloseTab(int index) {
    if (index < 0 || index >= static_cast<int>(m_tabs.size())) return;
    if (m_inDestroy) return;

    DirScanner::Cancel(m_tabs[index]->session);
    bool wasActive = (index == m_activeTab);
    m_tabs.erase(m_tabs.begin() + index);

    if (m_tabs.empty()) {
        m_activeTab = -1;
        RefreshTabBar();
        // Closing the last tab closes the window (Explorer behavior).
        PostMessageW(m_hwnd, WM_CLOSE, 0, 0);
        return;
    }

    if (wasActive) {
        int next = index;
        if (next >= static_cast<int>(m_tabs.size()))
            next = static_cast<int>(m_tabs.size()) - 1;
        m_activeTab = next;
        ApplyTabToControls();
    } else if (m_activeTab > index) {
        --m_activeTab;
    }
    RefreshTabBar();
}

void MainWindow::SelectTab(int index) {
    if (index < 0 || index >= static_cast<int>(m_tabs.size())) return;
    if (index == m_activeTab) {
        RefreshTabBar();
        return;
    }
    m_activeTab = index;
    ApplyTabToControls();
    RefreshTabBar();
}

void MainWindow::SelectNextTab(int delta) {
    const int n = static_cast<int>(m_tabs.size());
    if (n < 2) return;
    int idx = (m_activeTab + delta) % n;
    if (idx < 0) idx += n;
    SelectTab(idx);
}

void MainWindow::CloseOtherTabs(int keepIndex) {
    if (keepIndex < 0 || keepIndex >= static_cast<int>(m_tabs.size())) return;
    for (int i = 0; i < static_cast<int>(m_tabs.size()); ++i) {
        if (i != keepIndex) DirScanner::Cancel(m_tabs[i]->session);
    }
    auto keep = std::move(m_tabs[keepIndex]);
    m_tabs.clear();
    m_tabs.push_back(std::move(keep));
    m_activeTab = 0;
    ApplyTabToControls();
    RefreshTabBar();
}

void MainWindow::ApplyTabToControls() {
    if (!HasActiveTab()) return;
    TabState& t = ActiveTab();

    SetWindowTextW(m_hwndAddressBar, t.currentPath.c_str());
    ClearListView();
    SortItems(t.sortColumn, t.sortAscending);
    UpdateWindowTitle();

    if (t.isScanning) {
        SetTimer(m_hwnd, IDT_STATUSBAR_UPDATE, STATUS_UPDATE_INTERVAL_MS, nullptr);
    } else {
        KillTimer(m_hwnd, IDT_STATUSBAR_UPDATE);
    }
    UpdateStatusBar();
}

void MainWindow::RefreshTabBar() {
    if (!m_tabBar) return;
    std::vector<TabBar::Tab> tabs;
    tabs.reserve(m_tabs.size());
    for (const auto& t : m_tabs) {
        TabBar::Tab tab;
        tab.title = TabTitleFor(t->currentPath);
        tab.path = t->currentPath;
        tabs.push_back(std::move(tab));
    }
    m_tabBar->SetTabs(tabs, m_activeTab);
}

void MainWindow::UpdateWindowTitle() {
    std::wstring title;
    if (HasActiveTab() && !ActiveTab().currentPath.empty()) {
        title = ActiveTab().currentPath + L" - " + APP_TITLE;
    } else {
        title = std::wstring(L"New Tab - ") + APP_TITLE;
    }
    SetWindowTextW(m_hwnd, title.c_str());
}

// ===================== UI creation =====================

int MainWindow::MeasureButtonWidth(const std::wstring& text) {
    HDC hdc = GetDC(m_hwnd);
    if (!hdc) return 80;
    HFONT old = nullptr;
    if (m_hFont) old = (HFONT)SelectObject(hdc, m_hFont);
    SIZE s;
    GetTextExtentPoint32W(hdc, text.c_str(), static_cast<int>(text.length()), &s);
    if (old) SelectObject(hdc, old);
    ReleaseDC(m_hwnd, hdc);
    return s.cx + 24;  // text + themed button padding
}

void MainWindow::CreateAddressBar() {
    int y = 4, x = 8, barH = ADDRESS_BAR_HEIGHT;

    m_hwndAddressBar = CreateWindowExW(
        0, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL | ES_LEFT,
        x, y, 400, barH, m_hwnd, reinterpret_cast<HMENU>(IDC_ADDRESS_BAR),
        m_hInstance, nullptr);

    m_hwndGoBtn = CreateWindowExW(
        0, L"BUTTON", L"Go", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        0, y, MeasureButtonWidth(L"Go"), barH, m_hwnd,
        reinterpret_cast<HMENU>(IDC_GO_BTN), m_hInstance, nullptr);

    m_hwndBrowseBtn = CreateWindowExW(
        0, L"BUTTON", L"Browse...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        0, y, MeasureButtonWidth(L"Browse..."), barH, m_hwnd,
        reinterpret_cast<HMENU>(IDC_BROWSE_BTN), m_hInstance, nullptr);

    m_hwndUpBtn = CreateWindowExW(
        0, L"BUTTON", L"Up", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        0, y, MeasureButtonWidth(L"Up"), barH, m_hwnd,
        reinterpret_cast<HMENU>(IDC_UP_BTN), m_hInstance, nullptr);

    m_hwndRefreshBtn = CreateWindowExW(
        0, L"BUTTON", L"Refresh", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        0, y, MeasureButtonWidth(L"Refresh"), barH, m_hwnd,
        reinterpret_cast<HMENU>(IDC_REFRESH_BTN), m_hInstance, nullptr);

    if (m_hFont) {
        for (HWND c : { m_hwndAddressBar, m_hwndGoBtn, m_hwndBrowseBtn,
                         m_hwndUpBtn, m_hwndRefreshBtn })
            SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(m_hFont), TRUE);
    }

    // Enter key in address bar
    SetWindowSubclass(m_hwndAddressBar,
        [](HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
           UINT_PTR, DWORD_PTR refData) -> LRESULT {
            if (msg == WM_KEYDOWN && wp == VK_RETURN) {
                MainWindow* p = reinterpret_cast<MainWindow*>(refData);
                wchar_t buf[MAX_PATH * 2];
                GetWindowTextW(hwnd, buf, MAX_PATH * 2);
                if (wcslen(buf) > 0) p->NavigateTo(buf);
                return 0;
            }
            if (msg == WM_CHAR && wp == VK_RETURN) return 0;
            return DefSubclassProc(hwnd, msg, wp, lp);
        }, 1, reinterpret_cast<DWORD_PTR>(this));

    SendMessageW(m_hwndAddressBar, EM_SETCUEBANNER, FALSE,
                  reinterpret_cast<LPARAM>(L"Enter folder path, then press Enter..."));
}

void MainWindow::CreateListView() {
    m_hwndListView = CreateWindowExW(
        WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
        WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_EDITLABELS | LVS_SHOWSELALWAYS,
        0, 0, 100, 100, m_hwnd, reinterpret_cast<HMENU>(IDC_FILE_LIST),
        m_hInstance, nullptr);

    ListView_SetExtendedListViewStyle(m_hwndListView,
        LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER |
        LVS_EX_LABELTIP | LVS_EX_HEADERDRAGDROP);

    if (m_hFont)
        SendMessageW(m_hwndListView, WM_SETFONT, reinterpret_cast<WPARAM>(m_hFont), TRUE);

    LVCOLUMNW lvc = {};
    lvc.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;

    lvc.pszText = const_cast<LPWSTR>(L"Name");      lvc.cx = 340; lvc.fmt = LVCFMT_LEFT;
    ListView_InsertColumn(m_hwndListView, COL_NAME, &lvc);
    lvc.pszText = const_cast<LPWSTR>(L"Size");      lvc.cx = 110; lvc.fmt = LVCFMT_RIGHT;
    ListView_InsertColumn(m_hwndListView, COL_SIZE, &lvc);
    lvc.pszText = const_cast<LPWSTR>(L"Type");      lvc.cx = 150; lvc.fmt = LVCFMT_LEFT;
    ListView_InsertColumn(m_hwndListView, COL_TYPE, &lvc);
    lvc.pszText = const_cast<LPWSTR>(L"Date Modified"); lvc.cx = 170; lvc.fmt = LVCFMT_LEFT;
    ListView_InsertColumn(m_hwndListView, COL_MODIFIED, &lvc);
}

void MainWindow::CreateStatusBar() {
    m_hwndStatusBar = CreateWindowExW(
        0, STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
        0, 0, 0, 0, m_hwnd, reinterpret_cast<HMENU>(IDC_STATUS_BAR),
        m_hInstance, nullptr);
    if (m_hFont)
        SendMessageW(m_hwndStatusBar, WM_SETFONT, reinterpret_cast<WPARAM>(m_hFont), TRUE);
}

void MainWindow::LayoutControls(int width, int height) {
    if (width <= 0 || height <= 0) return;

    if (m_hwndTabBar) {
        SetWindowPos(m_hwndTabBar, nullptr, 0, 0, width, TAB_BAR_HEIGHT,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }

    RECT sbRect;
    GetWindowRect(m_hwndStatusBar, &sbRect);
    int sbHeight = sbRect.bottom - sbRect.top;

    int sw[] = { width / 4, width / 2, (width * 3) / 4, -1 };
    SendMessageW(m_hwndStatusBar, SB_SETPARTS, 4, reinterpret_cast<LPARAM>(sw));
    SetWindowPos(m_hwndStatusBar, nullptr, 0, height - sbHeight, width, sbHeight, SWP_NOZORDER);

    int barY = TAB_BAR_HEIGHT + 6, barH = ADDRESS_BAR_HEIGHT, marginX = 8, spacing = 5;
    int rightX = width - marginX;

    int rw = MeasureButtonWidth(L"Refresh");
    int uw = MeasureButtonWidth(L"Up");
    int bw = MeasureButtonWidth(L"Browse...");
    int gw = MeasureButtonWidth(L"Go");

    SetWindowPos(m_hwndRefreshBtn, nullptr, rightX - rw, barY, rw, barH, SWP_NOZORDER);
    rightX -= rw + spacing;
    SetWindowPos(m_hwndUpBtn, nullptr, rightX - uw, barY, uw, barH, SWP_NOZORDER);
    rightX -= uw + spacing;
    SetWindowPos(m_hwndBrowseBtn, nullptr, rightX - bw, barY, bw, barH, SWP_NOZORDER);
    rightX -= bw + spacing;
    SetWindowPos(m_hwndGoBtn, nullptr, rightX - gw, barY, gw, barH, SWP_NOZORDER);
    rightX -= gw + spacing;

    int addrW = rightX - marginX;
    if (addrW < 200) addrW = 200;
    SetWindowPos(m_hwndAddressBar, nullptr, marginX, barY, addrW, barH, SWP_NOZORDER);

    int lvY = barY + barH + 4;
    int lvH = height - lvY - sbHeight - 2;
    SetWindowPos(m_hwndListView, nullptr, 4, lvY, width - 8, lvH, SWP_NOZORDER);
}

// ===================== navigation =====================

void MainWindow::NavigateTo(const std::wstring& path) {
    if (m_inDestroy || !HasActiveTab()) return;
    std::wstring p = FileUtils::NormalizePath(path);
    if (p.empty()) return;

    TabState& t = ActiveTab();
    if (!FileUtils::PathExists(p) || !FileUtils::IsDirectory(p)) {
        MessageBoxW(m_hwnd, (L"The path does not exist or is not a folder:\n" + p).c_str(),
                     L"Invalid Path", MB_OK | MB_ICONWARNING);
        if (!t.currentPath.empty())
            SetWindowTextW(m_hwndAddressBar, t.currentPath.c_str());
        else
            SetWindowTextW(m_hwndAddressBar, L"");
        return;
    }

    t.currentPath = p;
    if (m_activeTab >= 0) {
        SetWindowTextW(m_hwndAddressBar, t.currentPath.c_str());
        UpdateWindowTitle();
        StartScan(t.currentPath);
        RefreshTabBar();
    }
}

void MainWindow::NavigateUp() {
    if (!HasActiveTab()) return;
    TabState& t = ActiveTab();
    if (t.currentPath.empty()) return;
    std::wstring parent = FileUtils::GetParentPath(t.currentPath);
    if (!parent.empty() && parent != t.currentPath)
        NavigateTo(parent);
}

void MainWindow::RefreshCurrentDirectory() {
    if (!HasActiveTab()) return;
    TabState& t = ActiveTab();
    if (!t.currentPath.empty()) NavigateTo(t.currentPath);
}

// ===================== scanning / list =====================

void MainWindow::StartScan(const std::wstring& directory) {
    if (!HasActiveTab()) return;
    TabState& t = ActiveTab();

    // Non-blocking: the tab's previous session workers self-terminate.
    DirScanner::Cancel(t.session);
    ClearListView();
    t.fileBytes = 0;

    t.session = m_scanner.StartScan(directory, m_hwnd);
    t.currentGen = t.session ? t.session->generation.load() : 0;
    t.isScanning = true;

    SetStatusText(0, L"Scanning...");
    // Compute file bytes (files complete immediately)
    if (t.session) {
        for (const auto& it : t.session->items)
            if (!it.isDirectory) t.fileBytes += it.size;
    }
    SortItems(t.sortColumn, t.sortAscending);
    UpdateStatusBar();

    SetTimer(m_hwnd, IDT_STATUSBAR_UPDATE, STATUS_UPDATE_INTERVAL_MS, nullptr);
}

void MainWindow::UpdateListViewItem(size_t itemIndex) {
    if (!HasActiveTab()) return;
    TabState& t = ActiveTab();
    if (!t.session || itemIndex >= t.session->items.size()) return;
    const ScanItem& item = t.session->items[itemIndex];

    // Find the ListView ROW that displays this data index (lParam).
    LVFINDINFOW fi = {};
    fi.flags = LVFI_PARAM;
    fi.lParam = static_cast<LPARAM>(itemIndex);
    int row = ListView_FindItem(m_hwndListView, -1, &fi);
    if (row < 0) return;

    // Size
    std::wstring sizeStr = item.scanComplete
        ? FileUtils::FormatSize(item.size)
        : L"Calculating...";
    ListView_SetItemText(m_hwndListView, row, COL_SIZE,
                          const_cast<LPWSTR>(sizeStr.c_str()));

    // Type (cached)
    std::wstring typeStr = TypeStringFor(item);
    ListView_SetItemText(m_hwndListView, row, COL_TYPE,
                          const_cast<LPWSTR>(typeStr.c_str()));

    // Modified
    std::wstring dateStr = FileUtils::FormatFileTime(item.lastModified);
    ListView_SetItemText(m_hwndListView, row, COL_MODIFIED,
                          const_cast<LPWSTR>(dateStr.c_str()));
}

void MainWindow::ClearListView() {
    ListView_DeleteAllItems(m_hwndListView);
}

std::wstring MainWindow::TypeStringFor(const ScanItem& item) {
    if (item.isDirectory) return L"Folder";
    std::wstring ext = FileUtils::GetExtension(item.name);
    auto it = m_typeCache.find(ext);
    if (it != m_typeCache.end()) return it->second;
    std::wstring t = FileUtils::GetFileType(item.fullPath, false, ext);
    m_typeCache.emplace(ext, t);
    return t;
}

// ===================== row/index mapping =====================

int MainWindow::DataIndexFromRow(int row) const {
    if (row < 0) return -1;
    LVITEMW lvi = {};
    lvi.mask = LVIF_PARAM;
    lvi.iItem = row;
    if (!ListView_GetItem(m_hwndListView, &lvi)) return -1;
    return static_cast<int>(lvi.lParam);
}

const ScanItem* MainWindow::ItemFromRow(int row) const {
    if (!HasActiveTab()) return nullptr;
    int di = DataIndexFromRow(row);
    const TabState& t = *m_tabs[m_activeTab];
    if (di < 0 || !t.session) return nullptr;
    if (di >= static_cast<int>(t.session->items.size())) return nullptr;
    return &t.session->items[di];
}

int MainWindow::GetSelectedRow() {
    return ListView_GetNextItem(m_hwndListView, -1, LVNI_SELECTED);
}

std::vector<const ScanItem*> MainWindow::SelectedItems() const {
    std::vector<const ScanItem*> out;
    int row = -1;
    while ((row = ListView_GetNextItem(m_hwndListView, row, LVNI_SELECTED)) >= 0) {
        const ScanItem* item = ItemFromRow(row);
        if (item) out.push_back(item);
    }
    return out;
}

// ===================== sorting (manual — no ListView callback) =====================

void MainWindow::SortItems(int column, bool ascending) {
    ClearListView();
    if (!HasActiveTab()) return;
    TabState& t = ActiveTab();
    t.sortColumn = column;
    t.sortAscending = ascending;
    if (!t.session) return;

    const auto& items = t.session->items;
    const size_t n = items.size();
    if (n == 0) return;

    // Build row→item mapping, sort with std::sort
    std::vector<size_t> order(n);
    for (size_t i = 0; i < n; ++i) order[i] = i;

    std::sort(order.begin(), order.end(),
        [&](size_t ai, size_t bi) {
            const ScanItem& a = items[ai];
            const ScanItem& b = items[bi];
            // Folders first except name sort
            if (column != COL_NAME) {
                if (a.isDirectory != b.isDirectory)
                    return a.isDirectory;
            }
            switch (column) {
            case COL_NAME: return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0;
            case COL_SIZE: return a.size > b.size;  // desc default
            case COL_TYPE: {
                std::wstring ea = a.isDirectory ? L"" : FileUtils::GetExtension(a.name);
                std::wstring eb = b.isDirectory ? L"" : FileUtils::GetExtension(b.name);
                int r = _wcsicmp(ea.c_str(), eb.c_str());
                if (r == 0) r = _wcsicmp(a.name.c_str(), b.name.c_str());
                return r < 0;
            }
            case COL_MODIFIED: return CompareFileTime(&a.lastModified, &b.lastModified) < 0;
            default: return false;
            }
        });

    if (ascending) std::reverse(order.begin(), order.end());

    // Rebuild ListView in sorted order
    for (size_t row = 0; row < n; ++row) {
        size_t idx = order[row];
        const ScanItem& item = items[idx];

        LVITEMW lvi = {};
        lvi.mask = LVIF_TEXT | LVIF_PARAM;
        lvi.iItem = static_cast<int>(row);
        lvi.pszText = const_cast<LPWSTR>(item.name.c_str());
        lvi.lParam = static_cast<LPARAM>(idx);
        ListView_InsertItem(m_hwndListView, &lvi);

        std::wstring sz = item.scanComplete
            ? FileUtils::FormatSize(item.size) : L"Calculating...";
        ListView_SetItemText(m_hwndListView, static_cast<int>(row), COL_SIZE,
                              const_cast<LPWSTR>(sz.c_str()));
        std::wstring tp = TypeStringFor(item);
        ListView_SetItemText(m_hwndListView, static_cast<int>(row), COL_TYPE,
                              const_cast<LPWSTR>(tp.c_str()));
        std::wstring dt = FileUtils::FormatFileTime(item.lastModified);
        ListView_SetItemText(m_hwndListView, static_cast<int>(row), COL_MODIFIED,
                              const_cast<LPWSTR>(dt.c_str()));
    }

    // Header sort arrow
    HWND hdr = ListView_GetHeader(m_hwndListView);
    if (hdr) {
        HDITEMW hdi = {};
        hdi.mask = HDI_FORMAT;
        for (int i = 0; i < 4; ++i) {
            Header_GetItem(hdr, i, &hdi);
            hdi.fmt &= ~(HDF_SORTUP | HDF_SORTDOWN);
            if (i == column) hdi.fmt |= ascending ? HDF_SORTUP : HDF_SORTDOWN;
            Header_SetItem(hdr, i, &hdi);
        }
    }
}

// ===================== notify (ListView) =====================

LRESULT MainWindow::OnNotify(NMHDR* pnmh) {
    if (pnmh->hwndFrom != m_hwndListView)
        return DefWindowProcW(m_hwnd, WM_NOTIFY,
                               reinterpret_cast<WPARAM>(pnmh->hwndFrom),
                               reinterpret_cast<LPARAM>(pnmh));

    switch (pnmh->code) {
    case NM_DBLCLK: {
        NMITEMACTIVATE* nmia = reinterpret_cast<NMITEMACTIVATE*>(pnmh);
        const ScanItem* item = ItemFromRow(nmia->iItem);
        if (item) {
            if (item->isDirectory) NavigateTo(item->fullPath);
            else ShellExecuteW(m_hwnd, L"open", item->fullPath.c_str(),
                                nullptr, nullptr, SW_SHOWNORMAL);
        }
        return 0;
    }
    case NM_RCLICK: {
        // Deliberately ignored: the ListView already reports right clicks via
        // WM_CONTEXTMENU, which also covers the keyboard menu key. Handling
        // both opened two menus for one physical click — the second popped up
        // as soon as the user dismissed the first.
        return 0;
    }
    case LVN_COLUMNCLICK: {
        NMLISTVIEW* nmlv = reinterpret_cast<NMLISTVIEW*>(pnmh);
        if (!HasActiveTab()) return 0;
        TabState& t = ActiveTab();
        int col = nmlv->iSubItem;
        bool asc;
        if (col == t.sortColumn) asc = !t.sortAscending;
        else asc = (col == COL_NAME);
        SortItems(col, asc);
        return 0;
    }
    case LVN_KEYDOWN: {
        NMLVKEYDOWN* pnkd = reinterpret_cast<NMLVKEYDOWN*>(pnmh);
        int row = GetSelectedRow();
        if (pnkd->wVKey == VK_DELETE) {
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            std::vector<CapturedEntry> targets = CaptureSelection(row);
            if (!targets.empty())
                ExecuteItemCommand(shift ? IDM_CTX_DELETE_PERMANENT
                                         : IDM_CTX_DELETE_RECYCLE,
                                   targets);
        } else if (pnkd->wVKey == VK_BACK) {
            NavigateUp();
        } else if (pnkd->wVKey == VK_F5) {
            RefreshCurrentDirectory();
        } else if (pnkd->wVKey == VK_F2) {
            if (row >= 0) ListView_EditLabel(m_hwndListView, row);
        } else if (pnkd->wVKey == VK_RETURN) {
            const ScanItem* item = ItemFromRow(row);
            if (item && item->isDirectory) NavigateTo(item->fullPath);
        }
        return 0;
    }
    case LVN_ENDLABELEDITW: {
        NMLVDISPINFOW* pdi = reinterpret_cast<NMLVDISPINFOW*>(pnmh);
        if (!pdi->item.pszText) return 0;  // cancelled
        const ScanItem* item = ItemFromRow(pdi->item.iItem);
        if (!item) return 0;

        std::wstring oldPath = item->fullPath;
        std::wstring newName = pdi->item.pszText;
        if (newName.empty() ||
            newName.find_first_of(L"\\/:*?\"<>|") != std::wstring::npos) {
            MessageBoxW(m_hwnd, L"Invalid file name.", L"Rename Error",
                         MB_OK | MB_ICONWARNING);
            return 0;
        }
        std::wstring parentDir = FileUtils::GetParentPath(oldPath);
        std::wstring newPath = parentDir;
        if (!newPath.empty() && newPath.back() != L'\\') newPath += L'\\';
        newPath += newName;

        if (_wcsicmp(oldPath.c_str(), newPath.c_str()) == 0) return 0;
        if (FileUtils::PathExists(newPath)) {
            MessageBoxW(m_hwnd, L"A file or folder with that name already exists.",
                         L"Rename Error", MB_OK | MB_ICONWARNING);
            return 0;
        }
        if (MoveFileW(oldPath.c_str(), newPath.c_str())) {
            SetStatusText(0, L"Renamed successfully");
            RefreshCurrentDirectory();
        } else {
            wchar_t err[128];
            swprintf_s(err, L"Failed to rename. Error %lu", GetLastError());
            MessageBoxW(m_hwnd, err, L"Rename Error", MB_OK | MB_ICONERROR);
        }
        return 0;
    }
    }
    return DefWindowProcW(m_hwnd, WM_NOTIFY,
                           reinterpret_cast<WPARAM>(pnmh->hwndFrom),
                           reinterpret_cast<LPARAM>(pnmh));
}

// ===================== context menu =====================

LRESULT MainWindow::OnContextMenu(HWND hwndTarget, int x, int y) {
    if (hwndTarget != m_hwndListView)
        return DefWindowProcW(m_hwnd, WM_CONTEXTMENU,
                               reinterpret_cast<WPARAM>(hwndTarget), MAKELPARAM(x, y));

    // Windows can deliver a second WM_CONTEXTMENU for the same physical right
    // click. It arrives while the first menu is still blocked inside
    // TrackPopupMenu, so acting on it opens a duplicate menu the instant the
    // user picks an item from the first one.
    if (m_menuOpen) return 0;

    // If the previous menu was dismissed for some other reason (a scan
    // finishing, the window losing activation), a still-queued duplicate would
    // otherwise reopen it immediately. Ignore notifications that arrive right
    // after a menu closed; nobody right-clicks twice that fast on purpose.
    if (GetTickCount() - m_lastMenuCloseTick < 300) return 0;

    LVHITTESTINFO hti = {};
    hti.pt.x = x; hti.pt.y = y;
    ScreenToClient(m_hwndListView, &hti.pt);
    int row = ListView_HitTest(m_hwndListView, &hti);

    if (row >= 0 && (hti.flags & LVHT_ONITEM)) {
        // Right-clicking an unselected row collapses the selection to that
        // row; right-clicking inside an existing selection keeps it, so the
        // menu commands act on every selected entry.
        if (!(ListView_GetItemState(m_hwndListView, row, LVIS_SELECTED) & LVIS_SELECTED)) {
            ListView_SetItemState(m_hwndListView, -1, 0,
                                  LVIS_SELECTED | LVIS_FOCUSED);
            ListView_SetItemState(m_hwndListView, row,
                                  LVIS_SELECTED | LVIS_FOCUSED,
                                  LVIS_SELECTED | LVIS_FOCUSED);
        }
        ShowItemContextMenu(x, y, row);
    } else {
        ShowEmptyAreaContextMenu(x, y);
    }
    return 0;
}

std::vector<MainWindow::CapturedEntry> MainWindow::CaptureSelection(int row) {
    std::vector<CapturedEntry> out;
    for (const ScanItem* item : SelectedItems()) {
        out.push_back({ item->fullPath, item->name, item->isDirectory });
    }
    if (out.empty() && row >= 0) {
        const ScanItem* item = ItemFromRow(row);
        if (item) out.push_back({ item->fullPath, item->name, item->isDirectory });
    }
    return out;
}

void MainWindow::ShowItemContextMenu(int x, int y, int row) {
    std::vector<CapturedEntry> targets = CaptureSelection(row);
    if (targets.empty()) return;

    // Capture the entry identities before showing the menu. TrackPopupMenu
    // runs a modal loop, and during it a background scan may finish and
    // re-sort the list, so `row` can point at a different entry by the time
    // the user picks a command. Names, paths and the file/dir flags are copied
    // out now and never re-read from the list.
    bool anyDir = false;
    bool allDir = true;
    for (const auto& t : targets) {
        anyDir = anyDir || t.isDirectory;
        allDir = allDir && t.isDirectory;
    }
    const bool single = (targets.size() == 1);

    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    AppendMenuW(hMenu, MF_STRING, IDM_CTX_OPEN, L"&Open");
    if (anyDir) {
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_OPEN_NEW_TAB, L"Open in New &Tab");
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_OPEN_NEW_WINDOW, L"Open in New &Window");
    }
    if (single) {
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_OPEN_EXPLORER,
                    anyDir ? L"Open in &Explorer" : L"Show in &Explorer");
    }
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    if (allDir) {
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_OPEN_CMD, L"Open &Command Prompt here");
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_OPEN_POWERSHELL, L"Open Power&Shell here");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    }
    AppendMenuW(hMenu, MF_STRING, IDM_CTX_DELETE_RECYCLE, L"&Delete (Recycle Bin)");
    AppendMenuW(hMenu, MF_STRING, IDM_CTX_DELETE_PERMANENT, L"Permanently &Delete");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    if (single) {
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_RENAME, L"Re&name");
    }
    AppendMenuW(hMenu, MF_STRING, IDM_CTX_PROPERTIES, L"Propert&ies");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, IDM_CTX_COPY_PATH, single ? L"Cop&y Path" : L"Cop&y Paths");
    AppendMenuW(hMenu, MF_STRING, IDM_CTX_COPY_NAME, single ? L"Copy &Name" : L"Copy &Names");

    // TPM_RETURNCMD makes TrackPopupMenu return the chosen id directly instead
    // of posting WM_COMMAND. Handling the return value keeps the menu working
    // regardless of whether the notification reaches this window.
    m_menuOpen = true;
    WORD cmd = static_cast<WORD>(
        TrackPopupMenu(hMenu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RIGHTBUTTON |
                                      TPM_RETURNCMD,
                       x, y, 0, m_hwnd, nullptr));
    m_menuOpen = false;
    m_lastMenuCloseTick = GetTickCount();
    DestroyMenu(hMenu);

    if (cmd != 0) ExecuteItemCommand(cmd, targets);
}

void MainWindow::ShowEmptyAreaContextMenu(int x, int y) {
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;
    AppendMenuW(hMenu, MF_STRING, IDM_VIEW_REFRESH, L"&Refresh");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, IDM_CTX_OPEN_CMD, L"Open &Command Prompt here");
    AppendMenuW(hMenu, MF_STRING, IDM_CTX_OPEN_POWERSHELL, L"Open Power&Shell here");
    AppendMenuW(hMenu, MF_STRING, IDM_CTX_OPEN_EXPLORER, L"Open in &Explorer");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, IDM_CTX_COPY_PATH, L"Cop&y Folder Path");
    AppendMenuW(hMenu, MF_STRING, IDM_CTX_PROPERTIES, L"Folder Propert&ies");

    m_menuOpen = true;
    WORD cmd = static_cast<WORD>(
        TrackPopupMenu(hMenu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RIGHTBUTTON |
                                      TPM_RETURNCMD,
                       x, y, 0, m_hwnd, nullptr));
    m_menuOpen = false;
    m_lastMenuCloseTick = GetTickCount();
    DestroyMenu(hMenu);

    if (cmd != 0) ExecuteFolderCommand(cmd);
}

void MainWindow::ShowTabContextMenu(int tabIndex, POINT screenPt) {
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    AppendMenuW(hMenu, MF_STRING, IDM_TAB_NEW, L"New &Tab");
    if (tabIndex >= 0 && tabIndex < static_cast<int>(m_tabs.size())) {
        AppendMenuW(hMenu, MF_STRING, IDM_TAB_CLOSE_THIS, L"&Close Tab");
        AppendMenuW(hMenu, MF_STRING | (m_tabs.size() > 1 ? 0 : MF_GRAYED),
                    IDM_TAB_CLOSE_OTHERS, L"Close &Other Tabs");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        if (!m_tabs[tabIndex]->currentPath.empty()) {
            AppendMenuW(hMenu, MF_STRING, IDM_CTX_OPEN_NEW_WINDOW,
                        L"Open in New &Window");
        }
    }

    m_menuOpen = true;
    WORD cmd = static_cast<WORD>(
        TrackPopupMenu(hMenu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RIGHTBUTTON |
                                      TPM_RETURNCMD,
                       screenPt.x, screenPt.y, 0, m_hwnd, nullptr));
    m_menuOpen = false;
    m_lastMenuCloseTick = GetTickCount();
    DestroyMenu(hMenu);

    switch (cmd) {
    case IDM_TAB_NEW:
        NewTab(L"");
        SetFocus(m_hwndAddressBar);
        break;
    case IDM_TAB_CLOSE_THIS:
        if (tabIndex >= 0 && tabIndex < static_cast<int>(m_tabs.size())) {
            CloseTab(tabIndex);
            SetFocus(m_hwndListView);
        }
        break;
    case IDM_TAB_CLOSE_OTHERS:
        if (tabIndex >= 0 && tabIndex < static_cast<int>(m_tabs.size())) {
            CloseOtherTabs(tabIndex);
            SetFocus(m_hwndListView);
        }
        break;
    case IDM_CTX_OPEN_NEW_WINDOW:
        if (tabIndex >= 0 && tabIndex < static_cast<int>(m_tabs.size())
            && !m_tabs[tabIndex]->currentPath.empty()) {
            if (!FileUtils::LaunchNewInstance(m_tabs[tabIndex]->currentPath))
                SetStatusText(0, L"Failed to start a new instance");
        }
        break;
    }
}

int MainWindow::RowForPath(const std::wstring& path) const {
    const int rows = ListView_GetItemCount(m_hwndListView);
    for (int r = 0; r < rows; ++r) {
        int di = DataIndexFromRow(r);
        if (di < 0 || !HasActiveTab() || !m_tabs[m_activeTab]->session) continue;
        const auto& items = m_tabs[m_activeTab]->session->items;
        if (di >= static_cast<int>(items.size())) continue;
        if (items[di].fullPath == path) return r;
    }
    return -1;
}

void MainWindow::ExecuteItemCommand(WORD cmdId,
                                    const std::vector<CapturedEntry>& targets) {
    if (targets.empty()) return;

    auto existingPaths = [&]() {
        std::vector<std::wstring> out;
        for (const auto& t : targets) {
            if (FileUtils::PathExists(t.path)) out.push_back(t.path);
        }
        return out;
    };
    auto uniqueDirsForShell = [&]() {
        // Directories the command should run in: directory targets use their
        // own path, file targets use their parent directory; duplicates (for
        // files sharing a parent) collapse to one.
        std::vector<std::wstring> out;
        for (const auto& t : targets) {
            std::wstring dir = t.isDirectory ? t.path : FileUtils::GetParentPath(t.path);
            if (dir.empty()) continue;
            bool dup = false;
            for (const auto& d : out) {
                if (_wcsicmp(d.c_str(), dir.c_str()) == 0) { dup = true; break; }
            }
            if (!dup) out.push_back(dir);
        }
        return out;
    };
    const bool single = (targets.size() == 1);
    const CapturedEntry& first = targets[0];

    // The entries were captured when the menu opened. Mutating commands
    // therefore re-verify that the path still exists before touching anything:
    // while the menu was modal the file may have been deleted or moved.
    switch (cmdId) {
    case IDM_CTX_OPEN:
        if (single) {
            if (first.isDirectory) NavigateTo(first.path);
            else ShellExecuteW(m_hwnd, L"open", first.path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        } else {
            // Multi-selection: files open with their default handler, folders
            // each open in their own tab (no extra processes).
            for (const auto& t : targets) {
                if (t.isDirectory) NewTab(t.path);
                else ShellExecuteW(m_hwnd, L"open", t.path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
        }
        break;
    case IDM_CTX_OPEN_NEW_TAB:
        for (const auto& t : targets) {
            if (t.isDirectory) NewTab(t.path);
        }
        SetFocus(m_hwndListView);
        break;
    case IDM_CTX_OPEN_NEW_WINDOW: {
        bool allOk = true;
        for (const auto& t : targets) {
            std::wstring dir = t.isDirectory ? t.path : FileUtils::GetParentPath(t.path);
            if (!FileUtils::LaunchNewInstance(dir)) allOk = false;
        }
        if (!allOk) SetStatusText(0, L"Failed to start a new instance");
        break;
    }
    case IDM_CTX_OPEN_EXPLORER: {
        // Single-selection menu only; if invoked otherwise, act on the first.
        if (!FileUtils::PathExists(first.path)) {
            SetStatusText(0, L"Gone: " + first.name);
            RefreshCurrentDirectory();
            break;
        }
        FileUtils::OpenInExplorer(first.path);
        break;
    }
    case IDM_CTX_OPEN_CMD: {
        for (const auto& dir : uniqueDirsForShell())
            FileUtils::OpenCommandPrompt(dir);
        break;
    }
    case IDM_CTX_OPEN_POWERSHELL: {
        for (const auto& dir : uniqueDirsForShell())
            FileUtils::OpenPowerShell(dir);
        break;
    }
    case IDM_CTX_DELETE_RECYCLE: {
        std::vector<std::wstring> present = existingPaths();
        if (present.empty()) {
            SetStatusText(0, L"Already gone: " + first.name);
            RefreshCurrentDirectory();
            break;
        }
        int n = FileUtils::DeleteManyToRecycleBin(m_hwnd, present);
        if (n > 0) {
            if (single) SetStatusText(0, L"Deleted: " + first.name);
            else {
                wchar_t buf[64];
                swprintf_s(buf, L"Deleted %d items", n);
                SetStatusText(0, buf);
            }
            RefreshCurrentDirectory();
        } else {
            SetStatusText(0, L"Delete failed");
        }
        break;
    }
    case IDM_CTX_DELETE_PERMANENT: {
        std::vector<std::wstring> present = existingPaths();
        if (present.empty()) {
            SetStatusText(0, L"Already gone: " + first.name);
            RefreshCurrentDirectory();
            break;
        }
        int n = FileUtils::PermanentDeleteMany(m_hwnd, present);
        if (n > 0) {
            if (single) SetStatusText(0, L"Permanently deleted: " + first.name);
            else {
                wchar_t buf[64];
                swprintf_s(buf, L"Permanently deleted %d items", n);
                SetStatusText(0, buf);
            }
            RefreshCurrentDirectory();
        }
        break;
    }
    case IDM_CTX_RENAME: {
        // Inline editing needs a current row, so resolve it by path now
        // instead of trusting the row captured when the menu opened.
        int row = RowForPath(first.path);
        if (row < 0) {
            SetStatusText(0, L"Item is no longer listed: " + first.name);
            break;
        }
        ListView_SetItemState(m_hwndListView, row,
                              LVIS_SELECTED | LVIS_FOCUSED,
                              LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EditLabel(m_hwndListView, row);
        break;
    }
    case IDM_CTX_PROPERTIES: {
        std::vector<std::wstring> present = existingPaths();
        if (present.empty()) {
            SetStatusText(0, L"Gone: " + first.name);
            RefreshCurrentDirectory();
            break;
        }
        FileUtils::ShowPropertiesMany(m_hwnd, present);
        break;
    }
    case IDM_CTX_COPY_PATH: {
        std::wstring text;
        for (size_t i = 0; i < targets.size(); ++i) {
            if (i) text += L"\r\n";
            text += targets[i].path;
        }
        FileUtils::CopyToClipboard(m_hwnd, text);
        if (single) SetStatusText(0, L"Path copied to clipboard");
        else {
            wchar_t buf[64];
            swprintf_s(buf, L"%zu paths copied to clipboard", targets.size());
            SetStatusText(0, buf);
        }
        break;
    }
    case IDM_CTX_COPY_NAME: {
        std::wstring text;
        for (size_t i = 0; i < targets.size(); ++i) {
            if (i) text += L"\r\n";
            text += targets[i].name;
        }
        FileUtils::CopyToClipboard(m_hwnd, text);
        if (single) SetStatusText(0, L"Name copied to clipboard");
        else {
            wchar_t buf[64];
            swprintf_s(buf, L"%zu names copied to clipboard", targets.size());
            SetStatusText(0, buf);
        }
        break;
    }
    }
}

void MainWindow::ExecuteFolderCommand(WORD cmdId) {
    if (!HasActiveTab()) return;
    const std::wstring& currentPath = ActiveTab().currentPath;
    if (currentPath.empty()) return;

    switch (cmdId) {
    case IDM_VIEW_REFRESH:
        RefreshCurrentDirectory();
        break;
    case IDM_CTX_OPEN_EXPLORER: FileUtils::OpenInExplorer(currentPath); break;
    case IDM_CTX_OPEN_CMD:      FileUtils::OpenCommandPrompt(currentPath); break;
    case IDM_CTX_OPEN_POWERSHELL: FileUtils::OpenPowerShell(currentPath); break;
    case IDM_CTX_OPEN_NEW_WINDOW:
        if (!FileUtils::LaunchNewInstance(currentPath))
            SetStatusText(0, L"Failed to start a new instance");
        break;
    case IDM_CTX_OPEN_NEW_TAB:
        NewTab(currentPath);
        break;
    case IDM_CTX_PROPERTIES:
        FileUtils::ShowProperties(m_hwnd, currentPath);
        break;
    case IDM_CTX_COPY_PATH:
        FileUtils::CopyToClipboard(m_hwnd, currentPath);
        SetStatusText(0, L"Path copied to clipboard");
        break;
    }
}

// ===================== command =====================

LRESULT MainWindow::OnCommand(WORD id, WORD /*code*/, HWND /*hwndCtrl*/) {
    switch (id) {
    case IDC_GO_BTN: {
        wchar_t buf[MAX_PATH * 2];
        GetWindowTextW(m_hwndAddressBar, buf, MAX_PATH * 2);
        if (wcslen(buf) > 0) NavigateTo(buf);
        return 0;
    }
    case IDC_UP_BTN:
        NavigateUp();
        return 0;
    case IDC_BROWSE_BTN: {
        std::wstring folder = FileUtils::BrowseForFolder(m_hwnd, L"Select a folder to analyze");
        if (!folder.empty()) NavigateTo(folder);
        return 0;
    }
    case IDC_REFRESH_BTN:
    case IDM_VIEW_REFRESH:
        RefreshCurrentDirectory();
        return 0;
    case IDM_TAB_NEW:
        NewTab(L"");
        SetFocus(m_hwndAddressBar);
        return 0;
    case IDM_TAB_CLOSE:
        if (HasActiveTab()) {
            CloseTab(m_activeTab);
            if (HasActiveTab()) SetFocus(m_hwndListView);
        }
        return 0;
    case IDM_TAB_NEXT:
        SelectNextTab(1);
        return 0;
    case IDM_TAB_PREV:
        SelectNextTab(-1);
        return 0;
    default:
        if (id >= IDM_TAB_SELECT_BASE && id < IDM_TAB_SELECT_BASE + 9) {
            SelectTab(id - IDM_TAB_SELECT_BASE);
            return 0;
        }
        break;
    }

    // Context-menu ids arriving as ordinary WM_COMMAND (keyboard menu key).
    // Resolve the whole selection to paths here so the command never depends
    // on a row index that the list may have re-sorted since.
    if (id < IDM_CTX_OPEN || id > IDM_CTX_OPEN_NEW_TAB) return 0;

    int row = GetSelectedRow();
    std::vector<CapturedEntry> targets = CaptureSelection(row);
    if (!targets.empty()) ExecuteItemCommand(id, targets);
    else                  ExecuteFolderCommand(id);
    return 0;
}

// ===================== scan notifications =====================

LRESULT MainWindow::OnScanItemReady(WPARAM wp, LPARAM lp) {
    uint64_t gen = static_cast<uint64_t>(lp);
    int idx = TabIndexForSessionGeneration(gen);
    if (idx < 0) return 0;
    if (idx != m_activeTab) return 0;  // background tab: data updates in-session
    size_t itemIndex = static_cast<size_t>(wp);
    UpdateListViewItem(itemIndex);
    return 0;
}

LRESULT MainWindow::OnScanComplete(WPARAM /*wp*/, LPARAM lp) {
    uint64_t gen = static_cast<uint64_t>(lp);
    int idx = TabIndexForSessionGeneration(gen);
    if (idx < 0) return 0;  // tab closed
    TabState& t = *m_tabs[idx];
    t.isScanning = false;
    if (idx != m_activeTab) {
        // Background tab finished while another tab is shown: nothing to do
        // on screen; the results are already in its session.
        return 0;
    }
    KillTimer(m_hwnd, IDT_STATUSBAR_UPDATE);
    SortItems(t.sortColumn, t.sortAscending);
    UpdateStatusBar();
    SetStatusText(0, L"Scan complete");
    return 0;
}

// ===================== status bar =====================

void MainWindow::SetStatusText(int part, const std::wstring& text) {
    SendMessageW(m_hwndStatusBar, SB_SETTEXTW, part,
                  reinterpret_cast<LPARAM>(text.c_str()));
}

void MainWindow::UpdateStatusBar() {
    if (!HasActiveTab() || !m_tabs[m_activeTab]->session) {
        SetStatusText(0, L"Ready");
        SetStatusText(1, L"");
        SetStatusText(2, L"");
        return;
    }
    TabState& t = ActiveTab();
    const auto& items = t.session->items;
    int totalItems = static_cast<int>(items.size());

    // Sum completed sizes (folders scanned so far + all files)
    uint64_t totalSize = t.fileBytes;
    int completed = 0, dirs = 0, files = 0;
    for (const auto& it : items) {
        if (it.isDirectory) { dirs++; if (it.scanComplete) { totalSize += it.size; completed++; } }
        else { files++; completed++; }
    }

    wchar_t buf[256];

    if (t.isScanning) {
        swprintf_s(buf, L"Scanning %d / %d", completed, totalItems);
        SetStatusText(0, buf);
    } else {
        swprintf_s(buf, L"%d items", totalItems);
        SetStatusText(0, buf);
    }

    swprintf_s(buf, L"Total: %s", FileUtils::FormatSize(totalSize).c_str());
    SetStatusText(1, buf);

    swprintf_s(buf, L"%d folders, %d files", dirs, files);
    SetStatusText(2, buf);
}
