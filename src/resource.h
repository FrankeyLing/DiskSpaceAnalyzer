#pragma once

// Application icon
#define IDI_DISK_SPACE_ANALYZER 101

// Control IDs
#define IDC_ADDRESS_BAR     1001
#define IDC_BROWSE_BTN      1002
#define IDC_FILE_LIST       1003
#define IDC_STATUS_BAR      1004
#define IDC_GO_BTN          1005
#define IDC_UP_BTN          1006
#define IDC_REFRESH_BTN     1007
#define IDC_TAB_BAR         1008

// Menu IDs
#define IDM_FILE_EXIT       2001
#define IDM_VIEW_REFRESH    2002
#define IDM_VIEW_LARGE_ICON 2003
#define IDM_VIEW_DETAILS    2004
#define IDM_HELP_ABOUT      2005
#define IDM_TRAY_RESTORE    2006
// Custom system-menu commands leave the low four bits to Windows.
#define IDM_MINIMIZE_TO_TRAY 0x1010

// Context menu IDs
#define IDM_CTX_OPEN             3001
#define IDM_CTX_OPEN_EXPLORER    3002
#define IDM_CTX_DELETE_RECYCLE   3003
#define IDM_CTX_DELETE_PERMANENT 3004
#define IDM_CTX_RENAME           3005
#define IDM_CTX_PROPERTIES       3006
#define IDM_CTX_COPY_PATH        3007
#define IDM_CTX_COPY_NAME        3008
#define IDM_CTX_OPEN_CMD         3009
#define IDM_CTX_OPEN_POWERSHELL  3010
#define IDM_CTX_OPEN_NEW_WINDOW  3011
#define IDM_CTX_OPEN_NEW_TAB     3012

// Custom messages
#define WM_SCAN_PROGRESS   (WM_USER + 100)
#define WM_SCAN_COMPLETE   (WM_USER + 101)
#define WM_SCAN_ITEM_READY (WM_USER + 102)
#define WM_SCAN_CANCELLED  (WM_USER + 103)

// Tab bar commands (menu, accelerators, self-test)
#define IDM_TAB_NEW           3201
#define IDM_TAB_CLOSE         3202
#define IDM_TAB_NEXT          3203
#define IDM_TAB_PREV          3204
#define IDM_TAB_CLOSE_OTHERS  3205
#define IDM_TAB_CLOSE_THIS    3206
#define IDM_TAB_SELECT_BASE   3220   // + 0..8 for Ctrl+1..Ctrl+9

// Timer IDs
#define IDT_RESIZE_DEBOUNCE 1
#define IDT_STATUSBAR_UPDATE 2

// Column indices for ListView
#define COL_NAME    0
#define COL_SIZE    1
#define COL_TYPE    2
#define COL_MODIFIED 3

// Application constants
#define APP_NAME        L"DiskSpaceAnalyzer"
#define APP_TITLE       L"Disk Space Analyzer"
#define APP_VERSION     L"1.3.2"
#define APP_VERSION_NUM 1,3,2,0
#define DEFAULT_WIDTH   960
#define DEFAULT_HEIGHT  680
#define MIN_WIDTH       780
#define MIN_HEIGHT      480
#define ADDRESS_BAR_HEIGHT 28
#define TAB_BAR_HEIGHT  30
#define TAB_PLUS_WIDTH  30
#define TAB_MIN_WIDTH   64
#define TAB_MAX_WIDTH   200
#define BROWSE_BTN_WIDTH    80
#define LISTVIEW_PADDING    2

// Scanner settings
#define MAX_SCANNER_THREADS 0   // 0 = use hardware concurrency
#define SCAN_UPDATE_INTERVAL_MS 150
#define STATUS_UPDATE_INTERVAL_MS 200
