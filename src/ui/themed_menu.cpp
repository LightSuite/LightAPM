#include "themed_menu.h"

#include <algorithm>
#include <cstdint>

#include <windowsx.h>

#include "gfx.h"

namespace {

// Shared popup menu metrics (logical 96 DPI px): 16 px glyph slot at x8, label at x32,
// 32 px rows, 8 px separators (8 px inset), 4 px top/bottom pad.
constexpr int kMenuGlyphX = 8;
constexpr int kMenuGlyphW = 16;
constexpr int kMenuLabelX = 32;
constexpr int kMenuRightPad = 16;
constexpr int kMenuSepInset = 8;
constexpr int kMenuRowH = 32;
constexpr int kMenuSepH = 8;
constexpr int kMenuPadY = 4;
constexpr int kMenuRadius = 6;
constexpr int kMenuHoverInsetX = 4;
constexpr int kMenuHoverInsetY = 2;
constexpr int kMenuHoverRadius = 4;

const wchar_t* menu_class_name()
{
    static const std::wstring name = L"LightAPM.ThemedMenu";
    return name.c_str();
}

bool system_animations_enabled()
{
    BOOL enabled = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0))
        return enabled != FALSE;
    return true;
}

struct MenuPopupState {
    HWND owner = nullptr;
    const Theme* theme = nullptr;
    const ThemedMenuFonts* fonts = nullptr;
    const std::vector<ThemedMenuItem>* items = nullptr;
    std::vector<RECT> hit_rects;
    int width = 0;
    int height = 0;
    int dpi = 96;
    int hover = -1;
    int pressed = -1;
    bool child_open = false;
    bool done = false;
    bool animating = false;
    bool capturing = false;
    uint64_t anim_start = 0;
    int anim_from_y = 0;
    int anim_to_y = 0;
    UINT result = 0;
    HWND hwnd = nullptr;

    int scale(int logical) const { return MulDiv(logical, dpi, 96); }

    int item_at(POINT pt) const
    {
        if (!items)
            return -1;
        for (size_t i = 0; i < hit_rects.size() && i < items->size(); ++i) {
            const RECT& r = hit_rects[i];
            if (r.right <= r.left)
                continue;
            if (pt.x >= r.left && pt.x < r.right && pt.y >= r.top && pt.y < r.bottom)
                return static_cast<int>(i);
        }
        return -1;
    }

    int step_enabled(int from, int dir) const
    {
        if (!items || items->empty())
            return -1;
        const int n = static_cast<int>(items->size());
        int i = from < 0 ? (dir > 0 ? -1 : n) : from;
        for (int step = 0; step < n; ++step) {
            i = (i + dir + n) % n;
            if (!(*items)[i].separator && (*items)[i].enabled)
                return i;
        }
        return -1;
    }
};

void menu_layout(const std::vector<ThemedMenuItem>& items, int dpi, const ThemedMenuFonts& fonts,
                 int min_width, int& width, int& height, std::vector<RECT>& rects)
{
    auto sc = [dpi](int v) { return MulDiv(v, dpi, 96); };
    const int row_h = sc(kMenuRowH);
    const int sep_h = sc(kMenuSepH);
    const int pad_y = sc(kMenuPadY);
    int max_w = sc(std::max(0, min_width));
    for (const ThemedMenuItem& e : items) {
        if (e.separator)
            continue;
        int w = sc(kMenuLabelX) + text_measure(fonts.label, e.label).cx + sc(kMenuRightPad);
        if (!e.accel.empty())
            w += sc(20) + text_measure(fonts.accel, e.accel).cx;
        if (e.has_submenu())
            w += sc(28);
        max_w = std::max(max_w, w);
    }
    // Keep a sensible minimum even when every entry is short.
    max_w = std::max(max_w, sc(140));
    width = max_w;
    rects.assign(items.size(), RECT{0, 0, 0, 0});
    int y = pad_y;
    for (size_t i = 0; i < items.size(); ++i) {
        const ThemedMenuItem& e = items[i];
        const int h = e.separator ? sep_h : row_h;
        rects[i] = RECT{sc(4), y, width - sc(4), y + h};
        y += h;
    }
    height = y + pad_y;
}

void menu_paint_window(HWND hwnd, MenuPopupState& st)
{
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(hwnd, &ps);
    if (!dc)
        return;
    Canvas canvas;
    if (!canvas.begin(dc, st.width, st.height, st.theme->menu_bg, st.dpi)) {
        EndPaint(hwnd, &ps);
        return;
    }
    const Theme& th = *st.theme;
    const int radius = MulDiv(kMenuRadius, st.dpi, 96);
    canvas.boxed(0, 0, st.width, st.height, radius, th.menu_bg, th.menu_border);
    const ThemedMenuFonts& fonts = *st.fonts;
    for (size_t i = 0; i < st.items->size(); ++i) {
        const ThemedMenuItem& e = (*st.items)[i];
        const RECT& row = st.hit_rects[i];
        if (e.separator) {
            const int mid = (row.top + row.bottom) / 2;
            const int inset = st.scale(kMenuSepInset);
            const int thickness = std::max(1, st.scale(1));
            canvas.fill_rect(inset, mid, st.width - inset, mid + thickness, th.menu_sep);
            continue;
        }
        const bool hovered = static_cast<int>(i) == st.hover && e.enabled;
        if (hovered) {
            const int inset_x = st.scale(kMenuHoverInsetX);
            const int inset_y = st.scale(kMenuHoverInsetY);
            canvas.round_fill(row.left + inset_x, row.top + inset_y, row.right - inset_x,
                              row.bottom - inset_y, st.scale(kMenuHoverRadius), th.menu_hover);
        }
        const COLORREF ink = e.enabled ? th.menu_text : th.menu_disabled;
        if (e.checked) {
            RECT check_rect{st.scale(kMenuGlyphX), row.top,
                            st.scale(kMenuGlyphX + kMenuGlyphW), row.bottom};
            canvas.text(fonts.icon, L"\uE73E", check_rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE,
                        e.enabled ? th.menu_check : th.menu_disabled);
        }
        int right_reserve = st.scale(12);
        if (!e.accel.empty())
            right_reserve = st.scale(16) + text_measure(fonts.accel, e.accel).cx + st.scale(16);
        else if (e.has_submenu())
            right_reserve = st.scale(34);
        RECT label_rect{st.scale(kMenuLabelX), row.top, st.width - right_reserve, row.bottom};
        canvas.text(fonts.label, e.label, label_rect,
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX, ink);
        if (!e.accel.empty()) {
            RECT accel_rect{row.left, row.top, st.width - st.scale(16), row.bottom};
            canvas.text(fonts.accel, e.accel, accel_rect,
                        DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX,
                        e.enabled ? th.menu_shortcut : th.menu_disabled);
        }
        if (e.has_submenu()) {
            RECT chev{st.width - st.scale(26), row.top, st.width - st.scale(8), row.bottom};
            canvas.text(fonts.icon, L"\uE76C", chev, DT_CENTER | DT_VCENTER | DT_SINGLELINE,
                        th.menu_check);
        }
    }
    canvas.end(0, 0);
    EndPaint(hwnd, &ps);
}

void menu_activate_submenu(HWND hwnd, MenuPopupState& st, int index)
{
    if (!st.items || index < 0 || index >= static_cast<int>(st.items->size()))
        return;
    const ThemedMenuItem& e = (*st.items)[index];
    if (!e.has_submenu())
        return;
    const RECT& row = st.hit_rects[index];
    POINT screen_left{0, 0};
    ClientToScreen(hwnd, &screen_left);
    POINT anchor{screen_left.x + st.width - st.scale(2), screen_left.y + row.top - st.scale(4)};
    st.child_open = true;
    const UINT child_cmd =
        themed_menu_show(st.owner, *st.theme, *st.fonts, e.submenu, anchor, 160);
    st.child_open = false;
    st.result = child_cmd;
    st.done = true;
    if (IsWindow(hwnd))
        DestroyWindow(hwnd);
}

LRESULT CALLBACK menu_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    MenuPopupState* st = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lparam);
        st = static_cast<MenuPopupState*>(cs->lpCreateParams);
        st->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
    } else {
        st = reinterpret_cast<MenuPopupState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!st)
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    switch (msg) {
    case WM_NCHITTEST:
        return HTCLIENT;
    case WM_SETCURSOR:
        SetCursor(LoadCursorW(nullptr, IDC_ARROW));
        return TRUE;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        menu_paint_window(hwnd, *st);
        return 0;
    case WM_TIMER: {
        if (wparam != 1 || !st->animating)
            return 0;
        const uint64_t elapsed = GetTickCount64() - st->anim_start;
        const double t = std::min(1.0, static_cast<double>(elapsed) / 150.0);
        const double ease = 1.0 - (1.0 - t) * (1.0 - t) * (1.0 - t);
        const int alpha = std::clamp(1 + static_cast<int>(254.0 * ease + 0.5), 1, 255);
        const int y = st->anim_from_y +
                      static_cast<int>((st->anim_to_y - st->anim_from_y) * ease + 0.5);
        RECT wr{};
        GetWindowRect(hwnd, &wr);
        SetWindowPos(hwnd, HWND_TOPMOST, wr.left, y, 0, 0,
                     SWP_NOSIZE | SWP_NOACTIVATE);
        SetLayeredWindowAttributes(hwnd, 0, static_cast<BYTE>(alpha), LWA_ALPHA);
        if (t >= 1.0) {
            KillTimer(hwnd, 1);
            st->animating = false;
        }
        return 0;
    }
    case WM_MOUSEMOVE: {
        SetCursor(LoadCursorW(nullptr, IDC_ARROW));
        if (st->child_open)
            return 0;
        POINT pt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        const int idx = st->item_at(pt);
        const int hover = (idx >= 0 && !(*st->items)[idx].separator && (*st->items)[idx].enabled)
                              ? idx
                              : -1;
        if (hover != st->hover) {
            st->hover = hover;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN: {
        if (st->child_open)
            return 0;
        POINT pt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        const int idx = st->item_at(pt);
        if (msg == WM_RBUTTONDOWN || idx < 0 || !(*st->items)[idx].enabled ||
            (*st->items)[idx].separator) {
            st->done = true;
            DestroyWindow(hwnd);
            return 0;
        }
        st->pressed = idx;
        st->hover = idx;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_LBUTTONUP: {
        if (st->child_open)
            return 0;
        POINT pt{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        const int idx = st->item_at(pt);
        if (st->pressed >= 0 && idx == st->pressed && idx >= 0 &&
            (*st->items)[idx].enabled && !(*st->items)[idx].separator) {
            if ((*st->items)[idx].has_submenu()) {
                menu_activate_submenu(hwnd, *st, idx);
                return 0;
            }
            st->result = (*st->items)[idx].id;
            st->done = true;
            DestroyWindow(hwnd);
            return 0;
        }
        st->pressed = -1;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_KEYDOWN:
        if (st->child_open)
            return 0;
        switch (wparam) {
        case VK_ESCAPE:
            st->done = true;
            DestroyWindow(hwnd);
            return 0;
        case VK_UP:
        case VK_DOWN:
            st->hover = st->step_enabled(st->hover, wparam == VK_DOWN ? 1 : -1);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case VK_RIGHT:
            if (st->hover >= 0 && st->hover < static_cast<int>(st->items->size()) &&
                (*st->items)[st->hover].has_submenu())
                menu_activate_submenu(hwnd, *st, st->hover);
            return 0;
        case VK_LEFT:
            st->done = true;
            DestroyWindow(hwnd);
            return 0;
        case VK_RETURN:
            if (st->hover >= 0 && st->hover < static_cast<int>(st->items->size()) &&
                (*st->items)[st->hover].enabled &&
                !(*st->items)[st->hover].separator) {
                if ((*st->items)[st->hover].has_submenu()) {
                    menu_activate_submenu(hwnd, *st, st->hover);
                } else {
                    st->result = (*st->items)[st->hover].id;
                    st->done = true;
                    DestroyWindow(hwnd);
                }
            }
            return 0;
        default:
            return 0;
        }
    case WM_CAPTURECHANGED:
        if (!st->child_open && !st->done) {
            st->done = true;
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
        }
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wparam) == WA_INACTIVE && !st->child_open && !st->done) {
            st->done = true;
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
        }
        return 0;
    case WM_CLOSE:
        st->done = true;
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        st->done = true;
        st->hwnd = nullptr;
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

void ensure_menu_class()
{
    static bool registered = false;
    if (registered)
        return;
    WNDCLASSW wc{};
    wc.style = CS_DROPSHADOW;
    wc.lpfnWndProc = menu_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = menu_class_name();
    RegisterClassW(&wc);
    registered = true;
}

}  // namespace

UINT themed_menu_show(HWND owner, const Theme& theme, const ThemedMenuFonts& fonts,
                      const std::vector<ThemedMenuItem>& items, POINT screen_pt, int min_width)
{
    if (items.empty())
        return 0;
    ensure_menu_class();
    int dpi = owner ? static_cast<int>(GetDpiForWindow(owner)) : 0;
    if (dpi <= 0)
        dpi = 96;
    MenuPopupState st;
    st.owner = owner;
    st.theme = &theme;
    st.fonts = &fonts;
    st.items = &items;
    st.dpi = dpi;
    menu_layout(items, dpi, fonts, min_width, st.width, st.height, st.hit_rects);

    HMONITOR mon = MonitorFromPoint(screen_pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    RECT bounds{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    if (mon && GetMonitorInfoW(mon, &mi))
        bounds = mi.rcMonitor;
    int x = screen_pt.x;
    int y = screen_pt.y;
    if (x + st.width > bounds.right)
        x = screen_pt.x - st.width;
    if (y + st.height > bounds.bottom)
        y = screen_pt.y - st.height;
    if (x < bounds.left)
        x = bounds.left;
    if (y < bounds.top)
        y = bounds.top;
    if (x + st.width > bounds.right)
        x = bounds.right - st.width;
    if (y + st.height > bounds.bottom)
        y = bounds.bottom - st.height;

    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, menu_class_name(), L"", WS_POPUP,
                                x, y, st.width, st.height, owner, nullptr, GetModuleHandleW(nullptr),
                                &st);
    if (!hwnd)
        return 0;
    apply_window_theme(hwnd, theme);
    if (system_animations_enabled()) {
        const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex | WS_EX_LAYERED);
        st.anim_to_y = y;
        st.anim_from_y = y - MulDiv(4, dpi, 96);
        st.anim_start = GetTickCount64();
        st.animating = true;
        SetWindowPos(hwnd, HWND_TOPMOST, x, st.anim_from_y, 0, 0,
                     SWP_NOSIZE | SWP_NOACTIVATE);
        SetLayeredWindowAttributes(hwnd, 0, 1, LWA_ALPHA);
        ShowWindow(hwnd, SW_SHOWNA);
        SetTimer(hwnd, 1, 15, nullptr);
    } else {
        SetWindowPos(hwnd, HWND_TOPMOST, x, y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
        ShowWindow(hwnd, SW_SHOWNA);
    }
    SetCapture(hwnd);
    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
    st.capturing = true;
    SetFocus(hwnd);
    MSG msg{};
    while (!st.done && IsWindow(hwnd)) {
        const BOOL got = GetMessageW(&msg, nullptr, 0, 0);
        if (got <= 0) {
            if (got == 0)
                PostQuitMessage(static_cast<int>(msg.wParam));
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (st.capturing && GetCapture() == hwnd)
        ReleaseCapture();
    if (IsWindow(hwnd)) {
        if (st.animating)
            KillTimer(hwnd, 1);
        DestroyWindow(hwnd);
    }
    return st.result;
}
