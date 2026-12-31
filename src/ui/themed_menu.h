#pragma once

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <string>
#include <vector>

#include "text.h"
#include "theme.h"

// Custom Windows 11 popup menu (flat surface, 1 px hairline border, accent checks,
// 32 px logical rows, soft CS_DROPSHADOW, 150 ms fade/slide, submenus, keyboard nav).
struct ThemedMenuItem {
    UINT id = 0;
    std::wstring label;
    std::wstring accel;
    bool enabled = true;
    bool checked = false;
    bool separator = false;
    std::vector<ThemedMenuItem> submenu;
    bool has_submenu() const { return !submenu.empty(); }
};

struct ThemedMenuFonts {
    UiFont label;
    UiFont accel;
    UiFont icon;
};

inline ThemedMenuFonts make_themed_menu_fonts(int dpi)
{
    ThemedMenuFonts f;
    f.label = make_ui_font(14, 400, L"Segoe UI Variable Text", dpi);
    f.accel = make_ui_font(12, 400, L"Segoe UI Variable Text", dpi);
    f.icon = make_icon_font(12, dpi);
    return f;
}

UINT themed_menu_show(HWND owner, const Theme& theme, const ThemedMenuFonts& fonts,
                      const std::vector<ThemedMenuItem>& items, POINT screen_pt,
                      int min_width = 0);
