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
#include "resource.h"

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

    // Scan notifications (session-based, generation-checked)
    LRESULT OnScanItemReady(WPARAM wp, LPARAM lp);
    LRESULT OnScanComplete(WPARAM wp, LPARAM lp);

    // UI creation
    void CreateAddressBar();
    void CreateListView();
    void CreateStatusBar();
    void LayoutControls(int width, int height);
    int MeasureButtonWidth(const std::wstring& text);

    // Navigation
    void NavigateTo(const std::wstring& path);
    void NavigateUp();
    void RefreshCurrentDirectory();

    // Scan / list management
    void StartScan(const std::wstring& directory);
    void PopulateListView();
    void UpdateListViewItem(size_t itemIndex);
    void ClearListView();

    // Row <-> data index mapping (ListView rows reorder on sort)
    int DataIndexFromRow(int row) const;         // via item lParam
    const ScanItem* ItemFromRow(int row) const;  // null if invalid

    // Sorting (manual, not listview-callback)
    void SortItems(int column, bool ascending);

    // Context menus
    void ShowItemContextMenu(int x, int y, int row);
    void ShowEmptyAreaContextMenu(int x, int y);

    // Commands run against an entry captured when its menu opened. They take
    // the path rather than a row index: while the menu is modal a background
    // scan can finish and re-sort the list, so a row index would address a
    // different entry by the time the command runs.
    void ExecuteItemCommand(WORD cmdId, const std::wstring& path,
                            const std::wstring& name, bool isDir);
    // Multi-select variant: whole-selection commands (delete, copy) run
    // against every entry snapshotted when the menu opened; single-target
    // commands still act on the anchor entry.
    void ExecuteItemCommandMulti(WORD cmdId,
                                 const std::vector<std::wstring>& paths,
                                 const std::vector<std::wstring>& names,
                                 const std::wstring& anchorPath,
                                 const std::wstring& anchorName,
                                 bool anchorIsDir);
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
    HWND m_hwndAddressBar = nullptr;
    HWND m_hwndGoBtn = nullptr;
    HWND m_hwndBrowseBtn = nullptr;
    HWND m_hwndUpBtn = nullptr;
    HWND m_hwndRefreshBtn = nullptr;
    HWND m_hwndListView = nullptr;
    HWND m_hwndStatusBar = nullptr;

    // Data
    std::wstring m_currentPath;
    std::wstring m_initialPath;  // from the command line, may be empty
    DirScanner m_scanner;
    std::shared_ptr<ScanSession> m_session;  // current scan session (UI snapshot)
    uint64_t m_currentGen = 0;

    // Sorting
    int m_sortColumn = COL_SIZE;
    bool m_sortAscending = false;  // size desc by default

    // Scan state
    bool m_isScanning = false;
    uint64_t m_fileBytes = 0;  // sum of file sizes (files complete immediately)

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

    static const wchar_t* CLASS_NAME;
};
