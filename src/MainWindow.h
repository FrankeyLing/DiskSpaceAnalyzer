#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <string>
#include <vector>
#include <memory>
#include <unordered_map>

#include "DirScanner.h"
#include "FileUtils.h"
#include "TabBar.h"
#include "resource.h"

// One "tab" is a complete view state: directory, running scan, row mapping,
// sort order. Only the active tab owns the shared ListView/address bar; the
// inactive tabs keep their session alive so their scans keep running while
// detached (switch back and the progress is already there).
struct TabState {
    std::wstring currentPath;
    std::shared_ptr<ScanSession> session;
    uint64_t currentGen = 0;
    bool isScanning = false;
    uint64_t fileBytes = 0;
    int sortColumn = COL_SIZE;
    bool sortAscending = false;
};

class MainWindow {
public:
    // initialPath: directory to show on startup. Empty means "root of the
    // drive the executable lives on", the historical default.
    MainWindow(HINSTANCE hInstance, const std::wstring& initialPath = std::wstring());
    ~MainWindow();

    bool Create(int nCmdShow);
    int Run();
    HWND GetHwnd() const { return m_hwnd; }

private:
    static LRESULT CALLBACK WndProcStatic(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT WndProc(UINT msg, WPARAM wp, LPARAM lp);

    LRESULT OnCreate();
    LRESULT OnDestroy();
    LRESULT OnSize(int width, int height);
    LRESULT OnNotify(NMHDR* pnmh);
    LRESULT OnContextMenu(HWND hwndTarget, int x, int y);
    LRESULT OnCommand(WORD id, WORD code, HWND hwndCtrl);
    LRESULT OnTimer(WPARAM timerId);
    LRESULT OnGetMinMaxInfo(LPARAM lp);
    LRESULT OnMouseWheel(WPARAM wp, LPARAM lp);

    bool AddTrayIcon();
    void RemoveTrayIcon();
    void OnTrayIcon(WPARAM wp, LPARAM lp);

    // Scan notifications (session-based, generation-checked)
    LRESULT OnScanItemReady(WPARAM wp, LPARAM lp);
    LRESULT OnScanComplete(WPARAM wp, LPARAM lp);

    // UI creation
    void CreateAddressBar();
    void CreateListView();
    void CreateStatusBar();
    void CreateTabBar();
    void LayoutControls(int width, int height);
    int MeasureButtonWidth(const std::wstring& text);

    // Tabs (active tab delegates to the historical single-view API)
    void NewTab(const std::wstring& path);
    void CloseTab(int index);
    void SelectTab(int index);
    void SelectNextTab(int delta);
    void CloseOtherTabs(int keepIndex);
    void ApplyTabToControls();
    void RefreshTabBar();
    void UpdateWindowTitle();
    TabState& ActiveTab();
    bool HasActiveTab() const;
    int TabIndexForSessionGeneration(uint64_t generation) const;

    // Navigation
    void NavigateTo(const std::wstring& path);
    void NavigateUp();
    void RefreshCurrentDirectory();

    // Scan / list management
    void StartScan(const std::wstring& directory);
    void UpdateListViewItem(size_t itemIndex);
    void ClearListView();

    // Row <-> data index mapping (ListView rows reorder on sort)
    int DataIndexFromRow(int row) const;         // via item lParam
    const ScanItem* ItemFromRow(int row) const;  // null if invalid
    std::vector<const ScanItem*> SelectedItems() const;

    // Sorting (manual, not listview-callback)
    void SortItems(int column, bool ascending);

    // Context menus
    void ShowItemContextMenu(int x, int y, int row);
    void ShowEmptyAreaContextMenu(int x, int y);
    void ShowTabContextMenu(int tabIndex, POINT screenPt);

    // Snapshot of everything the menu acts on, captured before the modal
    // TrackPopupMenu loop: the list may re-sort while the menu is open.
    struct CapturedEntry {
        std::wstring path;
        std::wstring name;
        bool isDirectory = false;
    };
    std::vector<CapturedEntry> CaptureSelection(int row);

    // Commands run against entries captured when the menu opened. They take
    // paths rather than row indices: while the menu is modal a background
    // scan can finish and re-sort the list, so a row index would address a
    // different entry by the time the command runs.
    void ExecuteItemCommand(WORD cmdId, const std::vector<CapturedEntry>& targets);
    // Commands that act on the directory being viewed (empty-area menu).
    void ExecuteFolderCommand(WORD cmdId);
    // Current row displaying this path, or -1 if it is no longer listed.
    int RowForPath(const std::wstring& path) const;

    // Helpers
    int GetSelectedRow();
    void SetStatusText(int part, const std::wstring& text);
    void UpdateStatusBar();
    std::wstring TypeStringFor(const ScanItem& item);

    // Window handles
    HINSTANCE m_hInstance;
    HWND m_hwnd = nullptr;
    HWND m_hwndTabBar = nullptr;
    HWND m_hwndAddressBar = nullptr;
    HWND m_hwndGoBtn = nullptr;
    HWND m_hwndBrowseBtn = nullptr;
    HWND m_hwndUpBtn = nullptr;
    HWND m_hwndRefreshBtn = nullptr;
    HWND m_hwndListView = nullptr;
    HWND m_hwndStatusBar = nullptr;

    const UINT m_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    bool m_inTray = false;

    // Data
    std::wstring m_initialPath;  // from the command line, may be empty
    std::vector<std::unique_ptr<TabState>> m_tabs;
    int m_activeTab = -1;
    std::unique_ptr<TabBar> m_tabBar;
    DirScanner m_scanner;  // only used to launch sessions; state lives per tab

    // Context-menu reentry guard. A single physical right-click on the
    // ListView produces two WM_CONTEXTMENU messages: one from the control and
    // one forwarded to this window. The second arrives while the first is
    // still blocked inside TrackPopupMenu, so without this guard it opens a
    // second menu the moment the user picks an item.
    bool m_menuOpen = false;
    DWORD m_lastMenuCloseTick = 0;

    // Type-name cache (SHGetFileInfo is expensive)
    std::unordered_map<std::wstring, std::wstring> m_typeCache;

    // Fonts
    HFONT m_hFont = nullptr;
    HACCEL m_hAccel = nullptr;
    bool m_inDestroy = false;

    static const wchar_t* CLASS_NAME;
};
