#include "TabBar.h"
#include <windowsx.h>
#include "resource.h"
#include <algorithm>

const wchar_t* TabBar::CLASS_NAME = L"DiskSpaceAnalyzerTabBar";

namespace {
const COLORREF kBarBg        = RGB(240, 240, 240);
const COLORREF kInactiveTab  = RGB(229, 229, 229);
const COLORREF kActiveTab    = RGB(255, 255, 255);
const COLORREF kAccent       = RGB(0, 120, 212);
const COLORREF kTextActive   = RGB(0, 0, 0);
const COLORREF kTextInactive = RGB(60, 60, 60);
const COLORREF kGlyph        = RGB(90, 90, 90);
const COLORREF kHoverBg      = RGB(204, 204, 204);
const int kMinShrinkWidth = 44;
const int kTabTop = 4;
const int kCloseSize = 16;
}

TabBar::TabBar() = default;

TabBar::~TabBar() {
    if (m_hwnd && IsWindow(m_hwnd)) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
}

bool TabBar::Create(HWND parent, HINSTANCE hInstance, int id) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = WndProcStatic;
    wc.cbWndExtra = sizeof(LONG_PTR);
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = CLASS_NAME;

    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;

    m_hwnd = CreateWindowExW(
        0, CLASS_NAME, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
        0, 0, 100, TAB_BAR_HEIGHT, parent,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
        hInstance, this);
    return m_hwnd != nullptr;
}

void TabBar::SetFont(HFONT font) {
    m_font = font;
    if (m_hwnd) {
        Layout();
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }
}

void TabBar::SetTabs(const std::vector<Tab>& tabs, int activeIndex) {
    m_tabs = tabs;
    if (activeIndex < -1 || activeIndex >= static_cast<int>(m_tabs.size()))
        activeIndex = m_tabs.empty() ? -1 : static_cast<int>(m_tabs.size()) - 1;
    m_activeIndex = activeIndex;
    m_hoverClose = -1;
    if (m_hwnd) {
        Layout();
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }
}

void TabBar::Layout() {
    m_tabRects.clear();
    m_closeRects.clear();
    m_plusRect = {};
    if (!m_hwnd) return;

    RECT rc;
    GetClientRect(m_hwnd, &rc);
    const int n = static_cast<int>(m_tabs.size());
    const int plusX = (rc.right - TAB_PLUS_WIDTH - 2 > 0) ? (rc.right - TAB_PLUS_WIDTH - 2) : 0;
    m_plusRect = RECT{ plusX, 6, (plusX > rc.right - 2) ? plusX : rc.right - 2,
                       ((rc.bottom - 6) > 8) ? (rc.bottom - 6) : 8 };
    if (n == 0) return;

    int avail = static_cast<int>(rc.right) - TAB_PLUS_WIDTH - 4;
    if (avail < 1) avail = 1;

    HDC hdc = GetDC(m_hwnd);
    HFONT oldFont = nullptr;
    if (hdc && m_font) oldFont = static_cast<HFONT>(SelectObject(hdc, m_font));

    std::vector<int> widths(n, TAB_MIN_WIDTH);
    int total = 0;
    for (int i = 0; i < n; ++i) {
        SIZE sz = {};
        if (hdc) {
            GetTextExtentPoint32W(hdc, m_tabs[i].title.c_str(),
                                  static_cast<int>(m_tabs[i].title.size()), &sz);
        }
        int w = static_cast<int>(sz.cx) + 10 + 22 + 8;
        if (w < TAB_MIN_WIDTH) w = TAB_MIN_WIDTH;
        if (w > TAB_MAX_WIDTH) w = TAB_MAX_WIDTH;
        widths[i] = w;
        total += w;
    }
    if (hdc) {
        if (oldFont) SelectObject(hdc, oldFont);
        ReleaseDC(m_hwnd, hdc);
    }

    if (total > avail) {
        int scaled = 0;
        for (int i = 0; i < n; ++i) {
            widths[i] = static_cast<int>(
                static_cast<long long>(widths[i]) * avail / total);
            if (widths[i] < kMinShrinkWidth) widths[i] = kMinShrinkWidth;
            scaled += widths[i];
        }
        total = scaled;
        // If proportional shrink hit the floor, trim the tail one pixel at a
        // time until the row fits or every tab sits at the floor.
        while (total > avail) {
            bool changed = false;
            for (int i = n - 1; i >= 0 && total > avail; --i) {
                if (widths[i] > kMinShrinkWidth) {
                    --widths[i];
                    --total;
                    changed = true;
                }
            }
            if (!changed) break;
        }
    }

    int x = 0;
    const int closeTopOffset = (rc.bottom - kTabTop - kCloseSize) / 2;
    for (int i = 0; i < n; ++i) {
        if (x >= avail) {
            m_tabRects.push_back(RECT{ 0, 0, 0, 0 });
            m_closeRects.push_back(RECT{ 0, 0, 0, 0 });
            continue;
        }
        RECT r = { x, kTabTop, x + widths[i], rc.bottom };
        if (r.right > avail) r.right = avail;
        m_tabRects.push_back(r);

        int cy = kTabTop + closeTopOffset;
        if (cy < kTabTop) cy = kTabTop;
        RECT cr = { r.right - kCloseSize - 6, cy, r.right - 6, cy + kCloseSize };
        if (cr.left < r.left) cr.left = r.left;
        m_closeRects.push_back(cr);
        x += widths[i];
    }
}

int TabBar::HitTab(POINT pt) const {
    for (size_t i = 0; i < m_tabRects.size(); ++i) {
        const RECT& r = m_tabRects[i];
        if (r.right > r.left && PtInRect(&r, pt)) return static_cast<int>(i);
    }
    return -1;
}

bool TabBar::HittingClose(int index, POINT pt) const {
    if (index < 0 || index >= static_cast<int>(m_closeRects.size())) return false;
    const RECT& r = m_closeRects[index];
    return r.right > r.left && PtInRect(&r, pt);
}

bool TabBar::HittingPlus(POINT pt) const {
    return m_plusRect.right > m_plusRect.left && PtInRect(&m_plusRect, pt);
}

void TabBar::Paint(HDC hdc) {
    RECT rc;
    GetClientRect(m_hwnd, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) return;

    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
    HBITMAP oldBmp = static_cast<HBITMAP>(SelectObject(mem, bmp));
    HFONT oldFont = nullptr;
    if (m_font) oldFont = static_cast<HFONT>(SelectObject(mem, m_font));
    SetBkMode(mem, TRANSPARENT);

    HBRUSH bg = CreateSolidBrush(kBarBg);
    FillRect(mem, &rc, bg);
    DeleteObject(bg);

    Layout();

    // Pass 1: tab backgrounds and active accent.
    for (size_t i = 0; i < m_tabRects.size(); ++i) {
        const RECT& r = m_tabRects[i];
        if (r.right <= r.left) continue;
        bool active = (static_cast<int>(i) == m_activeIndex);

        HBRUSH tabBrush = CreateSolidBrush(active ? kActiveTab : kInactiveTab);
        HGDIOBJ oldBrush = SelectObject(mem, tabBrush);
        HGDIOBJ oldPen = SelectObject(mem, GetStockObject(NULL_PEN));
        // Extend below the client edge so only the top corners appear rounded;
        // the bottom joins the white content area below.
        RoundRect(mem, r.left, r.top, r.right, r.bottom + 12, 12, 12);
        SelectObject(mem, oldPen);
        SelectObject(mem, oldBrush);
        DeleteObject(tabBrush);

        if (active) {
            RECT accent = { r.left + 8, r.top, r.right - 8, r.top + 2 };
            if (accent.right > accent.left) {
                HBRUSH ab = CreateSolidBrush(kAccent);
                FillRect(mem, &accent, ab);
                DeleteObject(ab);
            }
        }
    }

    // Pass 2: titles and close glyphs.
    for (size_t i = 0; i < m_tabRects.size(); ++i) {
        const RECT& r = m_tabRects[i];
        if (r.right <= r.left) continue;
        bool active = (static_cast<int>(i) == m_activeIndex);

        RECT tr = { r.left + 10, r.top, r.right - 24, r.bottom };
        if (tr.right <= tr.left) tr.right = tr.left + 1;
        SetTextColor(mem, active ? kTextActive : kTextInactive);
        DrawTextW(mem, m_tabs[i].title.c_str(), -1, &tr,
                  DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_LEFT | DT_NOPREFIX);

        const RECT& cr = m_closeRects[i];
        if (cr.right > cr.left) {
            if (static_cast<int>(i) == m_hoverClose) {
                HBRUSH hb = CreateSolidBrush(kHoverBg);
                FillRect(mem, &cr, hb);
                DeleteObject(hb);
            }
            HPEN pen = CreatePen(PS_SOLID, 1, kGlyph);
            HGDIOBJ op = SelectObject(mem, pen);
            int x1 = cr.left + 4, y1 = cr.top + 4;
            int x2 = cr.right - 4, y2 = cr.bottom - 4;
            MoveToEx(mem, x1, y1, nullptr);
            LineTo(mem, x2, y2);
            MoveToEx(mem, x2, y1, nullptr);
            LineTo(mem, x1, y2);
            SelectObject(mem, op);
            DeleteObject(pen);
        }
    }

    // Plus button.
    if (m_plusRect.right > m_plusRect.left) {
        HPEN pen = CreatePen(PS_SOLID, 1, kGlyph);
        HGDIOBJ op = SelectObject(mem, pen);
        int cx = (m_plusRect.left + m_plusRect.right) / 2;
        int cy = (m_plusRect.top + m_plusRect.bottom) / 2;
        MoveToEx(mem, cx - 5, cy, nullptr);
        LineTo(mem, cx + 6, cy);
        MoveToEx(mem, cx, cy - 5, nullptr);
        LineTo(mem, cx, cy + 6);
        SelectObject(mem, op);
        DeleteObject(pen);
    }

    if (oldFont) SelectObject(mem, oldFont);
    BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

LRESULT CALLBACK TabBar::WndProcStatic(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    TabBar* self = nullptr;
    if (msg == WM_NCCREATE) {
        CREATESTRUCT* cs = reinterpret_cast<CREATESTRUCT*>(lp);
        self = static_cast<TabBar*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->m_hwnd = hwnd;
    } else {
        self = reinterpret_cast<TabBar*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->WndProc(msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT TabBar::WndProc(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_TABBAR_GETCOUNT:
        return static_cast<LRESULT>(m_tabs.size());
    case WM_TABBAR_GETACTIVE:
        return static_cast<LRESULT>(m_activeIndex);
    case WM_SIZE:
        Layout();
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(m_hwnd, &ps);
        if (hdc) Paint(hdc);
        EndPaint(m_hwnd, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        Layout();
        int tab = HitTab(pt);
        if (tab >= 0) {
            if (HittingClose(tab, pt)) {
                if (OnClose) OnClose(tab);
            } else {
                if (OnSelect) OnSelect(tab);
            }
        } else if (HittingPlus(pt)) {
            if (OnNew) OnNew();
        }
        return 0;
    }
    case WM_LBUTTONDBLCLK: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        Layout();
        if (HitTab(pt) < 0 && !HittingPlus(pt) && OnNew) OnNew();
        return 0;
    }
    case WM_MBUTTONDOWN: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        Layout();
        int tab = HitTab(pt);
        if (tab >= 0 && OnClose) OnClose(tab);
        return 0;
    }
    case WM_RBUTTONUP: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        Layout();
        int tab = HitTab(pt);
        POINT screenPt = pt;
        ClientToScreen(m_hwnd, &screenPt);
        if (OnContextMenu) OnContextMenu(tab, screenPt);
        return 0;
    }
    case WM_MOUSEMOVE: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        Layout();
        int tab = HitTab(pt);
        int hover = (tab >= 0 && HittingClose(tab, pt)) ? tab : -1;
        if (hover != m_hoverClose) {
            m_hoverClose = hover;
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        if (!m_trackingMouse) {
            TRACKMOUSEEVENT tme = {};
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = m_hwnd;
            TrackMouseEvent(&tme);
            m_trackingMouse = true;
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        m_trackingMouse = false;
        if (m_hoverClose != -1) {
            m_hoverClose = -1;
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_SETCURSOR: {
        if (LOWORD(lp) == HTCLIENT) {
            POINT pt;
            GetCursorPos(&pt);
            ScreenToClient(m_hwnd, &pt);
            Layout();
            int tab = HitTab(pt);
            if (HittingPlus(pt) || (tab >= 0 && HittingClose(tab, pt))) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
        }
        break;
    }
    }
    return DefWindowProcW(m_hwnd, msg, wp, lp);
}
