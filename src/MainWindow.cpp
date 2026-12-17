#include "MainWindow.h"
#include <windowsx.h>
#include <algorithm>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "gdi32.lib")

const wchar_t* MainWindow::CLASS_NAME = L"DiskSpaceAnalyzerMainWindow";

// Custom scan messages (must match DirScanner's WM_APP usage)
#define WM_SCAN_ITEM    (WM_APP + 1)
#define WM_SCAN_DONE    (WM_APP + 2)

MainWindow::MainWindow(HINSTANCE hInstance, const std::wstring& initialPath)
    : m_hInstance(hInstance), m_initialPath(initialPath) {}

MainWindow::~MainWindow() {
    // Ensure all worker threads are joined before destruction completes.
    m_scanner.JoinAll();
    if (m_hFont) DeleteObject(m_hFont);
}

bool MainWindow::Create(int nCmdShow) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = WndProcStatic;
    wc.cbWndExtra = sizeof(LONG_PTR);
    wc.hInstance = m_hInstance;
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = CLASS_NAME;
    wc.hIconSm = wc.hIcon;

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
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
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
    switch (msg) {
    case WM_CREATE:        return OnCreate();
    case WM_DESTROY:       return OnDestroy();
    case WM_SIZE:          return OnSize(LOWORD(lp), HIWORD(lp));
    case WM_NOTIFY:        return OnNotify(reinterpret_cast<NMHDR*>(lp));
    case WM_CONTEXTMENU:   return OnContextMenu(reinterpret_cast<HWND>(wp),
                                                 GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
    case WM_COMMAND:       return OnCommand(LOWORD(wp), HIWORD(wp),
                                             reinterpret_cast<HWND>(lp));
    case WM_TIMER:         return OnTimer(wp);
    case WM_SCAN_ITEM:     return OnScanItemReady(wp, lp);
    case WM_SCAN_DONE:     return OnScanComplete(wp, lp);
    case WM_GETMINMAXINFO: {
        MINMAXINFO* mmi = reinterpret_cast<MINMAXINFO*>(lp);
        mmi->ptMinTrackSize.x = MIN_WIDTH;
        mmi->ptMinTrackSize.y = MIN_HEIGHT;
        return 0;
    }
    }
    return DefWindowProcW(m_hwnd, msg, wp, lp);
}

// ===================== lifecycle =====================

LRESULT MainWindow::OnCreate() {
    NONCLIENTMETRICSW ncm = {};
    ncm.cbSize = sizeof(ncm);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    m_hFont = CreateFontIndirectW(&ncm.lfMessageFont);

    CreateAddressBar();
    CreateListView();
    CreateStatusBar();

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
    NavigateTo(startPath);
    SetFocus(m_hwndListView);
    return 0;
}

LRESULT MainWindow::OnDestroy() {
    // Stop accepting updates and tear down scanner (joins all threads).
    if (m_session) m_session->cancelled.store(true);
    m_session.reset();
    m_scanner.JoinAll();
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
        // Idle fallback: if session finished but completion message was dropped
        if (m_isScanning && m_session && m_session->scanDone.load()) {
            m_isScanning = false;
            KillTimer(m_hwnd, IDT_STATUSBAR_UPDATE);
            SortItems(m_sortColumn, m_sortAscending);
            UpdateStatusBar();
            SetStatusText(0, L"Scan complete");
        }
    }
    return 0;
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

    RECT sbRect;
    GetWindowRect(m_hwndStatusBar, &sbRect);
    int sbHeight = sbRect.bottom - sbRect.top;

    int sw[] = { width / 4, width / 2, (width * 3) / 4, -1 };
    SendMessageW(m_hwndStatusBar, SB_SETPARTS, 4, reinterpret_cast<LPARAM>(sw));
    SetWindowPos(m_hwndStatusBar, nullptr, 0, height - sbHeight, width, sbHeight, SWP_NOZORDER);

    int barY = 4, barH = ADDRESS_BAR_HEIGHT, marginX = 8, spacing = 5;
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
    std::wstring p = FileUtils::NormalizePath(path);
    if (p.empty()) return;

    if (!FileUtils::PathExists(p) || !FileUtils::IsDirectory(p)) {
        MessageBoxW(m_hwnd, (L"The path does not exist or is not a folder:\n" + p).c_str(),
                     L"Invalid Path", MB_OK | MB_ICONWARNING);
        if (!m_currentPath.empty())
            SetWindowTextW(m_hwndAddressBar, m_currentPath.c_str());
        return;
    }

    m_currentPath = p;
    SetWindowTextW(m_hwndAddressBar, m_currentPath.c_str());
    SetWindowTextW(m_hwnd, (m_currentPath + L" - " + APP_TITLE).c_str());
    StartScan(m_currentPath);
}

void MainWindow::NavigateUp() {
    if (m_currentPath.empty()) return;
    std::wstring parent = FileUtils::GetParentPath(m_currentPath);
    if (!parent.empty() && parent != m_currentPath)
        NavigateTo(parent);
}

void MainWindow::RefreshCurrentDirectory() {
    if (!m_currentPath.empty()) NavigateTo(m_currentPath);
}

// ===================== scanning / list =====================

void MainWindow::StartScan(const std::wstring& directory) {
    // Non-blocking: old session's workers self-terminate.
    m_scanner.CancelCurrent();
    ClearListView();
    m_typeCache.clear();
    m_fileBytes = 0;

    m_session = m_scanner.StartScan(directory, m_hwnd);
    m_currentGen = m_session ? m_session->generation.load() : 0;
    m_isScanning = true;

    SetStatusText(0, L"Scanning...");
    // Compute file bytes and populate / sort
    m_fileBytes = 0;
    if (m_session) {
        for (const auto& it : m_session->items)
            if (!it.isDirectory) m_fileBytes += it.size;
    }
    SortItems(m_sortColumn, m_sortAscending);
    UpdateStatusBar();

    SetTimer(m_hwnd, IDT_STATUSBAR_UPDATE, STATUS_UPDATE_INTERVAL_MS, nullptr);
}

void MainWindow::PopulateListView() {
    // Sorting already populates; just call with defaults.
    SortItems(m_sortColumn, m_sortAscending);
}

void MainWindow::UpdateListViewItem(size_t itemIndex) {
    if (!m_session || itemIndex >= m_session->items.size()) return;
    const ScanItem& item = m_session->items[itemIndex];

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
    int di = DataIndexFromRow(row);
    if (di < 0 || !m_session) return nullptr;
    if (di >= static_cast<int>(m_session->items.size())) return nullptr;
    return &m_session->items[di];
}

int MainWindow::GetSelectedRow() {
    return ListView_GetNextItem(m_hwndListView, -1, LVNI_SELECTED);
}

// ===================== sorting (manual — no ListView callback) =====================

void MainWindow::SortItems(int column, bool ascending) {
    m_sortColumn = column;
    m_sortAscending = ascending;
    if (!m_session) return;

    const auto& items = m_session->items;
    const size_t n = items.size();
    ClearListView();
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
        int col = nmlv->iSubItem;
        if (col == m_sortColumn) m_sortAscending = !m_sortAscending;
        else { m_sortColumn = col; m_sortAscending = (col == COL_NAME); }
        SortItems(m_sortColumn, m_sortAscending);
        return 0;
    }
    case LVN_KEYDOWN: {
        NMLVKEYDOWN* pnkd = reinterpret_cast<NMLVKEYDOWN*>(pnmh);
        int row = GetSelectedRow();
        if (pnkd->wVKey == VK_DELETE) {
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            const ScanItem* item = (row >= 0) ? ItemFromRow(row) : nullptr;
            if (item)
                ExecuteItemCommand(shift ? IDM_CTX_DELETE_PERMANENT
                                         : IDM_CTX_DELETE_RECYCLE,
                                   item->fullPath, item->name, item->isDirectory);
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
        // Multi-select support: if the right-clicked row is part of the
        // current selection, keep the whole selection (Explorer behavior).
        // Only a right-click on an unselected row collapses the selection
        // to that row. Never clear LVIS_FOCUSED: the focused row stays the
        // anchor for single-target commands.
        if (!(ListView_GetItemState(m_hwndListView, row, LVIS_SELECTED) & LVIS_SELECTED)) {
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

void MainWindow::ShowItemContextMenu(int x, int y, int row) {
    const ScanItem* item = ItemFromRow(row);
    if (!item) return;

    // Capture the entries' identity before showing the menu. TrackPopupMenu
    // runs a modal loop, and during it a background scan may finish and
    // re-sort the list, so `row` can point at a different entry by the time
    // the user picks a command. Names, paths and the file/dir flag are copied
    // out now and never re-read from the list.
    const std::wstring targetPath = item->fullPath;
    const std::wstring targetName = item->name;
    const bool targetIsDir = item->isDirectory;

    // Multi-select: snapshot every selected row's entry. Mutating commands
    // that act on the whole selection (delete) use this list; single-target
    // commands (open, rename, properties) still use the anchor entry.
    std::vector<std::wstring> selPaths;
    std::vector<std::wstring> selNames;
    {
        int sel = -1;
        while ((sel = ListView_GetNextItem(m_hwndListView, sel, LVNI_SELECTED)) != -1) {
            const ScanItem* si = ItemFromRow(sel);
            if (si) {
                selPaths.push_back(si->fullPath);
                selNames.push_back(si->name);
            }
        }
    }
    const bool multiSelect = selPaths.size() > 1;

    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    if (targetIsDir) {
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_OPEN, L"&Open");
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_OPEN_NEW_WINDOW, L"Open in New &Window");
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_OPEN_EXPLORER, L"Open in &Explorer");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_OPEN_CMD, L"Open &Command Prompt here");
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_OPEN_POWERSHELL, L"Open Power&Shell here");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_DELETE_RECYCLE, L"&Delete (Recycle Bin)");
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_DELETE_PERMANENT, L"Permanently &Delete");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_RENAME, L"Re&name");
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_PROPERTIES, L"Propert&ies");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_COPY_PATH, L"Cop&y Path");
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_COPY_NAME, L"Copy &Name");
    } else {
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_OPEN, L"&Open");
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_OPEN_EXPLORER, L"Show in &Explorer");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_DELETE_RECYCLE, L"&Delete (Recycle Bin)");
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_DELETE_PERMANENT, L"Permanently &Delete");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_RENAME, L"Re&name");
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_PROPERTIES, L"Propert&ies");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_COPY_PATH, L"Cop&y Path");
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_COPY_NAME, L"Copy &Name");
    }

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

    if (cmd != 0) {
        if (multiSelect) {
            ExecuteItemCommandMulti(cmd, selPaths, selNames, targetPath,
                                    targetName, targetIsDir);
        } else {
            ExecuteItemCommand(cmd, targetPath, targetName, targetIsDir);
        }
    }
}

// Multi-select variant: mutating whole-selection commands (delete) run
// against every entry snapshotted when the menu opened; everything else
// falls back to the anchor entry the menu was opened on.
void MainWindow::ExecuteItemCommandMulti(
        WORD cmdId, const std::vector<std::wstring>& paths,
        const std::vector<std::wstring>& names,
        const std::wstring& anchorPath, const std::wstring& anchorName,
        bool anchorIsDir) {
    switch (cmdId) {
    case IDM_CTX_DELETE_RECYCLE:
    case IDM_CTX_DELETE_PERMANENT: {
        const bool permanent = (cmdId == IDM_CTX_DELETE_PERMANENT);

        // Single confirmation up front, listing what will be removed. The
        // count and total are captured before any deletion starts.
        std::wstring msg = permanent
            ? (L"Permanently delete " + std::to_wstring(paths.size()) +
               L" selected items?\n\nThis action cannot be undone!")
            : (L"Move " + std::to_wstring(paths.size()) +
               L" selected items to the Recycle Bin?");
        if (MessageBoxW(m_hwnd, msg.c_str(), L"Confirm Delete",
                        MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
            return;

        int okCount = 0, failCount = 0;
        for (size_t i = 0; i < paths.size(); ++i) {
            const std::wstring& path = paths[i];
            if (!FileUtils::PathExists(path)) { ++failCount; continue; }
            bool ok = permanent
                ? FileUtils::PermanentDeleteNoConfirm(m_hwnd, path)
                : FileUtils::DeleteToRecycleBin(m_hwnd, path);
            if (ok) ++okCount; else ++failCount;
        }

        std::wstring status = L"Deleted " + std::to_wstring(okCount) +
                              L" item(s)";
        if (failCount > 0)
            status += L", " + std::to_wstring(failCount) + L" failed/skipped";
        SetStatusText(0, status);
        RefreshCurrentDirectory();
        break;
    }
    case IDM_CTX_COPY_PATH: {
        std::wstring joined;
        for (size_t i = 0; i < paths.size(); ++i) {
            if (i) joined += L"\r\n";
            joined += paths[i];
        }
        FileUtils::CopyToClipboard(m_hwnd, joined);
        SetStatusText(0, std::to_wstring(paths.size()) +
                         L" paths copied to clipboard");
        break;
    }
    case IDM_CTX_COPY_NAME: {
        std::wstring joined;
        for (size_t i = 0; i < names.size(); ++i) {
            if (i) joined += L"\r\n";
            joined += names[i];
        }
        FileUtils::CopyToClipboard(m_hwnd, joined);
        SetStatusText(0, std::to_wstring(names.size()) +
                         L" names copied to clipboard");
        break;
    }
    // Single-target commands keep the anchor-entry semantics.
    default:
        ExecuteItemCommand(cmdId, anchorPath, anchorName, anchorIsDir);
        break;
    }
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

int MainWindow::RowForPath(const std::wstring& path) const {
    const int rows = ListView_GetItemCount(m_hwndListView);
    for (int r = 0; r < rows; ++r) {
        int di = DataIndexFromRow(r);
        if (di < 0 || !m_session) continue;
        if (di >= static_cast<int>(m_session->items.size())) continue;
        if (m_session->items[di].fullPath == path) return r;
    }
    return -1;
}

void MainWindow::ExecuteItemCommand(WORD cmdId, const std::wstring& path,
                                    const std::wstring& name, bool isDir) {
    // The entry was captured when the menu opened. Mutating commands therefore
    // re-verify that the path still exists before touching anything: while the
    // menu was modal the file may have been deleted or moved by someone else.
    switch (cmdId) {
    case IDM_CTX_OPEN:
        if (isDir) NavigateTo(path);
        else ShellExecuteW(m_hwnd, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        break;
    case IDM_CTX_OPEN_NEW_WINDOW:
        if (!FileUtils::LaunchNewInstance(isDir ? path : FileUtils::GetParentPath(path)))
            SetStatusText(0, L"Failed to start a new instance");
        break;
    case IDM_CTX_OPEN_EXPLORER:
        if (!FileUtils::PathExists(path)) {
            SetStatusText(0, L"Gone: " + name);
            RefreshCurrentDirectory();
            break;
        }
        FileUtils::OpenInExplorer(path);
        break;
    case IDM_CTX_OPEN_CMD:
        FileUtils::OpenCommandPrompt(isDir ? path : FileUtils::GetParentPath(path));
        break;
    case IDM_CTX_OPEN_POWERSHELL:
        FileUtils::OpenPowerShell(isDir ? path : FileUtils::GetParentPath(path));
        break;
    case IDM_CTX_DELETE_RECYCLE:
        if (!FileUtils::PathExists(path)) {
            SetStatusText(0, L"Already gone: " + name);
            RefreshCurrentDirectory();
            break;
        }
        if (FileUtils::DeleteToRecycleBin(m_hwnd, path)) {
            SetStatusText(0, L"Deleted: " + name);
            RefreshCurrentDirectory();
        }
        break;
    case IDM_CTX_DELETE_PERMANENT:
        if (!FileUtils::PathExists(path)) {
            SetStatusText(0, L"Already gone: " + name);
            RefreshCurrentDirectory();
            break;
        }
        if (FileUtils::PermanentDelete(m_hwnd, path)) {
            SetStatusText(0, L"Permanently deleted: " + name);
            RefreshCurrentDirectory();
        }
        break;
    case IDM_CTX_RENAME: {
        // Inline editing needs a current row, so resolve it by path now
        // instead of trusting the row captured when the menu opened.
        int row = RowForPath(path);
        if (row < 0) {
            SetStatusText(0, L"Item is no longer listed: " + name);
            break;
        }
        ListView_SetItemState(m_hwndListView, row,
                              LVIS_SELECTED | LVIS_FOCUSED,
                              LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EditLabel(m_hwndListView, row);
        break;
    }
    case IDM_CTX_PROPERTIES:
        if (!FileUtils::PathExists(path)) {
            SetStatusText(0, L"Gone: " + name);
            RefreshCurrentDirectory();
            break;
        }
        FileUtils::ShowProperties(m_hwnd, path);
        break;
    case IDM_CTX_COPY_PATH:
        FileUtils::CopyToClipboard(m_hwnd, path);
        SetStatusText(0, L"Path copied to clipboard");
        break;
    case IDM_CTX_COPY_NAME:
        FileUtils::CopyToClipboard(m_hwnd, name);
        SetStatusText(0, L"Name copied to clipboard");
        break;
    }
}

void MainWindow::ExecuteFolderCommand(WORD cmdId) {
    switch (cmdId) {
    case IDM_VIEW_REFRESH:
        RefreshCurrentDirectory();
        break;
    case IDM_CTX_OPEN_EXPLORER: FileUtils::OpenInExplorer(m_currentPath); break;
    case IDM_CTX_OPEN_CMD:      FileUtils::OpenCommandPrompt(m_currentPath); break;
    case IDM_CTX_OPEN_POWERSHELL: FileUtils::OpenPowerShell(m_currentPath); break;
    case IDM_CTX_OPEN_NEW_WINDOW:
        if (!FileUtils::LaunchNewInstance(m_currentPath))
            SetStatusText(0, L"Failed to start a new instance");
        break;
    case IDM_CTX_PROPERTIES:
        FileUtils::ShowProperties(m_hwnd, m_currentPath);
        break;
    case IDM_CTX_COPY_PATH:
        FileUtils::CopyToClipboard(m_hwnd, m_currentPath);
        SetStatusText(0, L"Path copied to clipboard");
        break;
    }
}

// ===================== command =====================

LRESULT MainWindow::OnCommand(WORD id, WORD code, HWND hwndCtrl) {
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
    }

    // Context-menu ids arriving as ordinary WM_COMMAND (keyboard menu key).
    // Resolve the selection to a path here so the command never depends on a
    // row index that the list may have re-sorted since.
    if (id < IDM_CTX_OPEN || id > IDM_CTX_OPEN_NEW_WINDOW) return 0;

    int row = GetSelectedRow();
    const ScanItem* item = (row >= 0) ? ItemFromRow(row) : nullptr;
    if (item) ExecuteItemCommand(id, item->fullPath, item->name, item->isDirectory);
    else      ExecuteFolderCommand(id);
    return 0;
}

// ===================== scan notifications =====================

LRESULT MainWindow::OnScanItemReady(WPARAM wp, LPARAM lp) {
    // Ignore stale-session messages
    if (static_cast<uint64_t>(lp) != m_currentGen) return 0;
    size_t itemIndex = static_cast<size_t>(wp);
    UpdateListViewItem(itemIndex);
    return 0;
}

LRESULT MainWindow::OnScanComplete(WPARAM /*wp*/, LPARAM lp) {
    if (static_cast<uint64_t>(lp) != m_currentGen) return 0;
    m_isScanning = false;
    KillTimer(m_hwnd, IDT_STATUSBAR_UPDATE);
    SortItems(m_sortColumn, m_sortAscending);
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
    if (!m_session) {
        SetStatusText(0, L"Ready");
        return;
    }
    const auto& items = m_session->items;
    int totalItems = static_cast<int>(items.size());

    // Sum completed sizes (folders scanned so far + all files)
    uint64_t totalSize = m_fileBytes;
    int completed = 0, dirs = 0, files = 0;
    for (const auto& it : items) {
        if (it.isDirectory) { dirs++; if (it.scanComplete) { totalSize += it.size; completed++; } }
        else { files++; completed++; }
    }

    wchar_t buf[256];

    if (m_isScanning) {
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
