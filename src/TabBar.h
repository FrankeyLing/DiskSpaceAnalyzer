#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <functional>
#include <string>
#include <vector>

// Lightweight owner-drawn tab strip. No external dependencies: one child
// window, GDI double-buffered painting, hit-testing done from cached rects.
//
// Query messages (wParam/lParam unused, return value is the answer):
//   WM_TABBAR_GETCOUNT  -> number of tabs
//   WM_TABBAR_GETACTIVE -> active tab index, -1 when empty
#define WM_TABBAR_GETCOUNT  (WM_APP + 20)
#define WM_TABBAR_GETACTIVE (WM_APP + 21)

class TabBar {
public:
    struct Tab {
        std::wstring title;
        std::wstring path;
    };

    TabBar();
    ~TabBar();

    bool Create(HWND parent, HINSTANCE hInstance, int id);
    HWND GetHwnd() const { return m_hwnd; }

    void SetTabs(const std::vector<Tab>& tabs, int activeIndex);
    void SetFont(HFONT font);
    int GetActiveIndex() const { return m_activeIndex; }
    int GetTabCount() const { return static_cast<int>(m_tabs.size()); }

    std::function<void(int)> OnSelect;
    std::function<void(int)> OnClose;
    std::function<void()> OnNew;
    std::function<void(int, POINT)> OnContextMenu;

private:
    static LRESULT CALLBACK WndProcStatic(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT WndProc(UINT msg, WPARAM wp, LPARAM lp);

    void Layout();
    void Paint(HDC hdc);
    int HitTab(POINT pt) const;
    bool HittingClose(int index, POINT pt) const;
    bool HittingPlus(POINT pt) const;

    HWND m_hwnd = nullptr;
    HFONT m_font = nullptr;
    std::vector<Tab> m_tabs;
    std::vector<RECT> m_tabRects;
    std::vector<RECT> m_closeRects;
    RECT m_plusRect = {};
    int m_activeIndex = -1;
    int m_hoverClose = -1;
    bool m_trackingMouse = false;

    static const wchar_t* CLASS_NAME;
};
