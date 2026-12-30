// Windowless PNG render harness (tests executable only, never shipped):
// paints the real MainWindow / Overlay / tray-panel code (unity-included
// below) with fake in-memory state into PNG files. No window is created, no
// user data, registry, hardware counter, ETW or driver is touched:
//  - App is default-constructed and init() is never called (no storage, no
//    input hook, no hardware monitor thread, no LightLink, no tray);
//    finalized_ is preset so ~App/shutdown never ticks or saves.
//  - Theme palettes are built locally (mirroring theme.cpp load_theme
//    without its registry accent read); startup_enabled_live() is pinned
//    to its cache so the HKCU Run read never happens.
//  - Overlay::render() presentation (UpdateLayeredWindow) is aimed at an
//    invalid HWND and fails harmlessly; only its premultiplied DIB pixels
//    are composited onto a neutral background for inspection.
// Each variant runs in a child process (self re-exec: --render-one) so the
// DirectWrite format/layout caches, GDI+ face cache and Canvas surfaces
// never leak across DPI/theme.
#define _WIN32_WINNT 0x0A00
#define NOMINMAX
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <objbase.h>
#include <gdiplus.h>

#include "util.h"

#define private public
#include "../ui/main_window.cpp"
#include "../ui/tray_panel.cpp"
#undef private

namespace {

// Fake theme palettes mirroring theme.cpp load_theme() (keep in sync);
// built locally so renders need no registry read beyond nothing at all.
Theme make_fake_theme(bool dark)
{
    Theme t;
    t.dark = dark;
    if (dark) {
        t.bg = RGB(32, 32, 32);
        t.card = RGB(43, 43, 43);
        t.border = RGB(58, 58, 58);
        t.text = RGB(255, 255, 255);
        t.text2 = RGB(196, 196, 196);
        t.accent = RGB(96, 205, 255);
        t.on_accent = RGB(0, 0, 0);
        t.control = RGB(55, 55, 55);
        t.hover = RGB(64, 64, 64);
        t.pressed = RGB(50, 50, 50);
        t.track = RGB(110, 110, 110);
        t.thumb = RGB(69, 69, 69);
        t.good = RGB(52, 211, 153);
        t.warn = RGB(251, 191, 36);
        t.bad = RGB(248, 113, 113);
        t.on_bad = RGB(16, 16, 16);
    } else {
        t.bg = RGB(243, 243, 243);
        t.card = RGB(251, 251, 251);
        t.border = RGB(229, 229, 229);
        t.text = RGB(26, 26, 26);
        t.text2 = RGB(96, 96, 96);
        t.accent = RGB(0, 95, 184);
        t.on_accent = RGB(255, 255, 255);
        t.control = RGB(255, 255, 255);
        t.hover = RGB(246, 246, 246);
        t.pressed = RGB(238, 238, 238);
        t.track = RGB(180, 180, 180);
        t.thumb = RGB(255, 255, 255);
        t.good = RGB(5, 150, 105);
        t.warn = RGB(180, 83, 9);
        t.bad = RGB(185, 28, 28);
        t.on_bad = RGB(255, 255, 255);
    }
    return t;
}

void reset_fake_app(App& app, bool dark)
{
    app.theme_ = make_fake_theme(dark);
    app.settings_ = AppSettings{};
    app.stats_ = ApmStats{};
    app.engine_.samples_.clear();
    app.history_.clear();
    app.hardware_ = HardwareReading{};
    app.paused_ = false;
    app.session_active_ = false;
    app.elevated_ = false;
    app.fps_available_ = false;
    app.fps_ = 0;
    app.update_state_ = UpdateUiState{};
    app.update_asset_name_.clear();
    app.update_asset_url_.clear();
    app.sensor_status_text_ = L"Ready (driver + device)";
    app.sensor_action_label_.clear();
    app.sensor_status_kind_ = 2;
    app.sensor_action_enabled_ = false;
    app.active_row_in_history_ = false;
    app.finalized_ = true; // ~App must not tick/archive/save anything.
    // Pin startup_enabled_live() to its cache: no HKCU Run read.
    app.startup_cache_ = false;
    app.startup_cache_tick_ = GetTickCount64();
    app.startup_cache_valid_ = true;
}

SessionRecord fake_record(int64_t start_unix, int64_t duration_ms, int64_t keys,
                          int64_t clicks, int peak, int avg, const char* app_name, int cpu_avg,
                          int cpu_max, int gpu_avg, int gpu_max)
{
    SessionRecord r;
    r.start_unix = start_unix;
    r.duration_ms = duration_ms;
    r.keys = keys;
    r.clicks = clicks;
    r.peak_apm = peak;
    r.average_apm = avg;
    r.app = app_name;
    r.peak_10s_apm = peak * 3 / 4;
    r.peak_60s_apm = peak / 2;
    r.avg_cpu_temp_deci_c = cpu_avg;
    r.max_cpu_temp_deci_c = cpu_max;
    r.avg_gpu_temp_deci_c = gpu_avg;
    r.max_gpu_temp_deci_c = gpu_max;
    return r;
}

void fill_active(App& app, bool with_history, bool long_app)
{
    app.session_active_ = true;
    app.stats_.current_apm = 312;
    app.stats_.keys_in_window = 4211;
    app.stats_.clicks_in_window = 987;
    app.stats_.peak_apm = 640;
    app.stats_.average_apm = 287;
    app.stats_.total_keys = 123456;
    app.stats_.total_clicks = 23456;
    app.stats_.elapsed_ms = 3600000 + 754000;
    for (int i = 0; i < 180; ++i)
        app.engine_.samples_.push_back(120 + static_cast<int>(180.0 * (0.5 + 0.5 * std::sin(i * 0.11))));
    HardwareReading& hw = app.hardware_;
    hw.cpu_temp_available = true;
    hw.cpu_temp_deci_c = 685;
    hw.gpu_temp_available = true;
    hw.gpu_temp_deci_c = 590;
    hw.cpu_usage_available = true;
    hw.cpu_usage_percent = 37;
    hw.gpu_usage_available = true;
    hw.gpu_usage_percent = 58;
    hw.ram_usage_available = true;
    hw.ram_usage_percent = 71;
    hw.vram_usage_available = true;
    hw.vram_usage_percent = 44;
    if (with_history) {
        const int64_t now = static_cast<int64_t>(std::time(nullptr));
        app.history_.push_back(fake_record(now - 6 * 86400 - 3600, 1800000, 5200, 900, 480, 203,
                                           "game.exe", 620, 780, 540, 690));
        app.history_.push_back(fake_record(now - 2 * 86400 - 7200, 2700000, 9100, 1400, 812, 231,
                                           long_app ? "a very long application executable name.exe"
                                                    : "editor.exe",
                                           655, 810, 575, 720));
        app.history_.push_back(fake_record(now - 3600, 900000, 3000, 500, 540, 233, "editor.exe",
                                           640, 790, 560, 700));
    }
}

bool apply_case(App& app, const wchar_t* screen, const wchar_t* name)
{
    if (wcscmp(screen, L"main") == 0) {
        if (wcscmp(name, L"empty") == 0)
            return true; // defaults: zero stats, no samples, no hardware, no history
        if (wcscmp(name, L"active") == 0) {
            fill_active(app, true, false);
            return true;
        }
        if (wcscmp(name, L"paused-extreme") == 0) {
            fill_active(app, true, true);
            app.paused_ = true;
            app.stats_.current_apm = 12345;
            app.stats_.keys_in_window = 19999;
            app.stats_.clicks_in_window = 19999;
            app.stats_.peak_apm = 54321;
            app.stats_.total_keys = 987654321;
            app.stats_.total_clicks = 123456789;
            app.stats_.elapsed_ms = 90061000;
            for (int& v : app.engine_.samples_)
                v = 4000 + (v % 1500);
            app.hardware_.cpu_temp_deci_c = 1000;
            app.hardware_.gpu_temp_deci_c = 255;
            app.settings_.overlay_box = true;
            app.settings_.overlay_click_through = true;
            app.settings_.overlay_anchor = kOverlayAnchorFree;
            app.settings_.overlay_opacity = kOverlayOpacityMin;
            app.settings_.overlay_scale = kOverlayScaleMax;
            app.settings_.session_idle_seconds = kSessionIdleSecondsMax;
            app.startup_cache_ = true;
            return true;
        }
        if (wcscmp(name, L"admin") == 0) {
            fill_active(app, false, false);
            app.elevated_ = true;
            app.settings_.count_keyboard = false;
            app.settings_.count_mouse = false;
            app.settings_.ignore_injected = false;
            app.settings_.overlay_visible = false;
            app.settings_.overlay_opacity = kOverlayOpacityMax;
            app.settings_.overlay_scale = kOverlayScaleMin;
            app.settings_.session_idle_seconds = kSessionIdleSecondsMin;
            app.startup_cache_ = true;
            return true;
        }
        if (wcscmp(name, L"updates") == 0 || wcscmp(name, L"updates-long") == 0) {
            fill_active(app, false, false);
            app.update_state_.phase = UpdatePhase::Available;
            app.update_state_.available_version = L"1.99.0";
            app.update_state_.status =
                wcscmp(name, L"updates") == 0
                    ? std::wstring(L"1.99.0 available")
                    : std::wstring(L"1.99.0 available - a very long update status message that "
                                   L"must ellipsize cleanly");
            app.update_asset_name_ = L"LightAPM-v1.99.0-Setup-win64.exe";
            app.update_asset_url_ =
                L"https://github.com/LightSuite/LightAPM/releases/download/v1.99.0/"
                L"LightAPM-v1.99.0-Setup-win64.exe";
            app.sensor_status_text_ =
                wcscmp(name, L"updates") == 0
                    ? std::wstring(L"Not installed")
                    : std::wstring(L"A very long CPU sensor status text that exceeds the row");
            app.sensor_status_kind_ = 1;
            app.sensor_action_label_ =
                wcscmp(name, L"updates") == 0 ? std::wstring(L"Install")
                                               : std::wstring(L"Repair");
            app.sensor_action_enabled_ = true;
            return true;
        }
        return false;
    }
    if (wcscmp(screen, L"overlay") == 0) {
        fill_active(app, false, false);
        AppSettings& s = app.settings_;
        s.overlay_opacity = 100;
        s.overlay_scale = 100;
        if (wcscmp(name, L"bar") == 0)
            return true; // default layout: APM + hardware enabled, FPS off
        if (wcscmp(name, L"bar-paused-unavailable") == 0) {
            app.paused_ = true;
            app.hardware_ = HardwareReading{};
            app.stats_.current_apm = 0;
            app.stats_.keys_in_window = 1234;
            app.stats_.clicks_in_window = 56;
            overlay_layout_set_enabled(s.overlay_layout, OverlayItem::Fps, true);
            overlay_layout_set_enabled(s.overlay_layout, OverlayItem::Keys, true);
            overlay_layout_set_enabled(s.overlay_layout, OverlayItem::Clicks, true);
            app.fps_available_ = false;
            return true;
        }
        if (wcscmp(name, L"box-all") == 0) {
            s.overlay_box = true;
            s.overlay_anchor = kOverlayAnchorBottomRight;
            for (int i = 0; i < kOverlayItemCount; ++i)
                overlay_layout_set_enabled(
                    s.overlay_layout, static_cast<OverlayItem>(i), true);
            app.fps_available_ = true;
            app.fps_ = 144;
            app.stats_.current_apm = 8888;
            app.stats_.keys_in_window = 8888;
            app.stats_.clicks_in_window = 8888;
            app.hardware_.cpu_usage_percent = 100;
            app.hardware_.gpu_usage_percent = 100;
            app.hardware_.ram_usage_percent = 100;
            app.hardware_.vram_usage_percent = 100;
            app.hardware_.cpu_temp_deci_c = 1000;
            app.hardware_.gpu_temp_deci_c = 1000;
            return true;
        }
        return false;
    }
    if (wcscmp(screen, L"tray") == 0) {
        fill_active(app, false, false);
        return true; // snapshot is built in the tray branch below
    }
    return false;
}

// Lossless PNG writer (GDI+ PNG encoder): real DEFLATE compression in a valid
// PNG, same RGB pixels as the old stored-block writer. Input BGRA, top-down.
bool write_png_bgra(const std::wstring& path, int w, int h, const uint8_t* bgra, int stride)
{
    if (w <= 0 || h <= 0 || !bgra || stride < w * 4)
        return false;
    static const bool gdi_ok = [] {
        Gdiplus::GdiplusStartupInput input;
        ULONG_PTR token = 0;
        return Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok;
    }();
    if (!gdi_ok)
        return false;
    std::vector<uint8_t> argb(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
    for (int y = 0; y < h; ++y) {
        const uint8_t* src = bgra + static_cast<size_t>(y) * stride;
        uint8_t* dst = argb.data() + static_cast<size_t>(y) * w * 4;
        for (int x = 0; x < w; ++x) {
            dst[x * 4 + 0] = src[x * 4 + 0];
            dst[x * 4 + 1] = src[x * 4 + 1];
            dst[x * 4 + 2] = src[x * 4 + 2];
            dst[x * 4 + 3] = 255; // opaque: the old PNG was 24-bit RGB
        }
    }
    Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppARGB, argb.data());
    if (bmp.GetLastStatus() != Gdiplus::Ok)
        return false;
    static const CLSID png_clsid = { 0x557cf406, 0x1a04, 0x11d3,
                                     { 0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e } };
    return bmp.Save(path.c_str(), &png_clsid, nullptr) == Gdiplus::Ok;
}

struct DibDC {
    HDC mem = nullptr;
    HBITMAP dib = nullptr;
    HGDIOBJ old = nullptr;
    uint8_t* bits = nullptr;
    int w = 0;
    int h = 0;
    bool create(int width, int height, COLORREF fill)
    {
        w = width;
        h = height;
        mem = CreateCompatibleDC(nullptr);
        if (!mem)
            return false;
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = w;
        bi.bmiHeader.biHeight = -h;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        dib = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits),
                               nullptr, 0);
        if (!dib || !bits)
            return false;
        old = SelectObject(mem, dib);
        HBRUSH bg = CreateSolidBrush(fill);
        RECT rc = { 0, 0, w, h };
        FillRect(mem, &rc, bg);
        DeleteObject(bg);
        return true;
    }
    void destroy()
    {
        if (mem) {
            if (old)
                SelectObject(mem, old);
            if (dib)
                DeleteObject(dib);
            DeleteDC(mem);
        }
        mem = nullptr;
    }
    uint32_t at(int x, int y) const
    {
        const uint32_t* row = reinterpret_cast<const uint32_t*>(bits) +
                              static_cast<size_t>(y) * w;
        return row[x];
    }
};

bool probe_text_renders(int dpi, const Theme& theme)
{
    const UiFont font = make_ui_font(14, 400, L"Segoe UI Variable Text", dpi);
    if (font.face.empty() || font.pixel_size <= 0.0f)
        return false;
    if (text_measure(font, L"LightAPM").cx <= 10)
        return false;
    const int w = MulDiv(360, dpi, 96);
    const int h = MulDiv(48, dpi, 96);
    const RECT rect{ MulDiv(4, dpi, 96), MulDiv(4, dpi, 96), MulDiv(344, dpi, 96),
                     MulDiv(40, dpi, 96) };
    // Canvas draws into its own DIB and copies back in Canvas::end, so the
    // probe goes through begin/end exactly like the real paint.
    DibDC d;
    if (!d.create(w, h, theme.bg))
        return false;
    Canvas canvas;
    if (!canvas.begin(d.mem, w, h, theme.bg, dpi))
        return false;
    canvas.text(font, L"LightAPM render probe", rect, DT_LEFT, theme.text);
    canvas.end(0, 0);
    canvas.discard();
    const uint32_t bg = d.at(0, 0);
    size_t changed = 0;
    for (int y = 0; y < d.h; ++y)
        for (int x = 0; x < d.w; ++x)
            if (d.at(x, y) != bg)
                ++changed;
    d.destroy();
    return changed >= 40;
}

bool check_not_blank(const DibDC& d, const wchar_t* tag)
{
    const uint32_t bg = d.at(0, 0);
    std::unordered_set<uint32_t> colors;
    size_t changed = 0;
    const size_t total = static_cast<size_t>(d.w) * static_cast<size_t>(d.h);
    for (int y = 0; y < d.h; ++y) {
        for (int x = 0; x < d.w; ++x) {
            const uint32_t c = d.at(x, y);
            colors.insert(c);
            if (c != bg)
                ++changed;
        }
    }
    if (colors.size() < 16 || changed * 50 < total) {
        std::printf("RENDER_FAIL blank/poor image %ls colors=%zu changed=%zu/%zu\n", tag,
                    colors.size(), changed, total);
        return false;
    }
    return true;
}

std::wstring out_path(const std::wstring& dir, const wchar_t* screen, const wchar_t* name,
                      int dark, int dpi)
{
    return dir + L"\\" + screen + L"_" + name + (dark ? L"_dark" : L"_light") +
           (dpi == 144 ? L"-144.png" : L"-96.png");
}

int run_one(const std::wstring& out_dir, const wchar_t* screen, const wchar_t* name, int dark,
            int dpi)
{
    apm_set_dev_mode(true); // sandbox identity before any App/harness work
    Gdiplus::GdiplusStartupInput gp_input;
    ULONG_PTR gp_token = 0;
    if (Gdiplus::GdiplusStartup(&gp_token, &gp_input, nullptr) != Gdiplus::Ok) {
        std::printf("RENDER_FAIL GdiplusStartup\n");
        return 1;
    }
    if (!text_init()) {
        std::printf("RENDER_FAIL text_init (DirectWrite)\n");
        Gdiplus::GdiplusShutdown(gp_token);
        return 1;
    }
    const Theme theme = make_fake_theme(dark != 0);
    if (!probe_text_renders(dpi, theme)) {
        std::printf("RENDER_FAIL text probe: no glyphs rasterized (DirectWrite/font init)\n");
        text_shutdown();
        Gdiplus::GdiplusShutdown(gp_token);
        return 1;
    }

    App app;
    reset_fake_app(app, dark != 0);
    if (!apply_case(app, screen, name)) {
        std::printf("RENDER_FAIL unknown case %ls/%ls\n", screen, name);
        text_shutdown();
        Gdiplus::GdiplusShutdown(gp_token);
        return 1;
    }

    int result = 1;
    if (wcscmp(screen, L"main") == 0) {
        MainWindow& mw = app.main_window_;
        mw.app_ = &app;
        mw.dpi_ = dpi;
        mw.recreate_fonts();
        mw.layout();
        const int w = MulDiv(MainWindow::kLogicalWidth, dpi, 96);
        const int h = MulDiv(MainWindow::kLogicalHeight, dpi, 96);
        DibDC d;
        if (!d.create(w, h, theme.bg)) {
            std::printf("RENDER_FAIL dib main\n");
        } else {
            mw.paint(d.mem, w, h);
            if (check_not_blank(d, L"main"))
                result = write_png_bgra(out_path(out_dir, screen, name, dark, dpi), w, h,
                                        d.bits, w * 4)
                             ? 0
                             : 1;
            d.destroy();
        }
        mw.destroy_fonts();
        mw.canvas_.discard();
    } else if (wcscmp(screen, L"overlay") == 0) {
        Overlay& ov = app.overlay_;
        ov.app_ = &app;
        ov.dpi_ = dpi;
        // Invalid handle: GetWindowRect/UpdateLayeredWindow fail harmlessly
        // and no window is ever created; pixels land in the cached DIB.
        ov.hwnd_ = reinterpret_cast<HWND>(static_cast<INT_PTR>(1));
        ov.render();
        const int w = ov.surface_width_;
        const int h = ov.surface_height_;
        if (w <= 0 || h <= 0 || !ov.bits_) {
            std::printf("RENDER_FAIL overlay produced no surface\n");
        } else {
            // Composite premultiplied pixels over a neutral grey backdrop.
            const uint32_t* src = static_cast<const uint32_t*>(ov.bits_);
            std::vector<uint8_t> bgra(static_cast<size_t>(w) * h * 4);
            size_t visible = 0;
            std::unordered_set<uint32_t> colors;
            for (size_t i = 0; i < static_cast<size_t>(w) * h; ++i) {
                const uint32_t p = src[i];
                const int a = static_cast<int>((p >> 24) & 0xFF);
                const int inv = 255 - a;
                auto blend = [inv](int premult) {
                    return static_cast<uint8_t>(premult + (128 * inv + 127) / 255);
                };
                bgra[i * 4 + 0] = blend(static_cast<int>(p & 0xFF));
                bgra[i * 4 + 1] = blend(static_cast<int>((p >> 8) & 0xFF));
                bgra[i * 4 + 2] = blend(static_cast<int>((p >> 16) & 0xFF));
                bgra[i * 4 + 3] = 255;
                if (a > 0)
                    ++visible;
                colors.insert(p);
            }
            if (visible < 100 || colors.size() < 8) {
                std::printf("RENDER_FAIL overlay blank visible=%zu colors=%zu\n", visible,
                            colors.size());
            } else {
                result = write_png_bgra(out_path(out_dir, screen, name, dark, dpi), w, h,
                                        bgra.data(), w * 4)
                             ? 0
                             : 1;
            }
        }
        ov.hwnd_ = nullptr;
        ov.destroy();
    } else if (wcscmp(screen, L"tray") == 0) {
        PanelState st;
        st.theme = theme;
        st.dpi = dpi;
        st.fonts = make_panel_fonts(dpi);
        st.icon = nullptr; // paint falls back to the accent tile (no HICON load)
        TrayPanelState& snap = st.snap;
        if (wcscmp(name, L"normal") == 0) {
            snap.apm = 312;
            snap.session_active = true;
            snap.chip_kind = 1;
            snap.chip_label = L"Active";
            snap.session_time = L"1:02:34";
            snap.keys = 123456;
            snap.clicks = 23456;
            snap.cpu_temp_available = true;
            snap.cpu_temp_deci_c = 685;
            snap.gpu_temp_available = true;
            snap.gpu_temp_deci_c = 590;
            snap.overlay_visible = true;
            snap.elevated = false;
            snap.can_reset = true;
            snap.sensor_text = L"PawnIO ready";
            snap.sensor_kind = 1;
        } else if (wcscmp(name, L"paused-sensor-missing") == 0) {
            snap.apm = 0;
            snap.session_active = true;
            snap.chip_kind = 2;
            snap.chip_label = L"Paused";
            snap.session_time = L"0:07:09";
            snap.keys = 42;
            snap.clicks = 7;
            snap.overlay_visible = false;
            snap.elevated = true;
            snap.can_reset = true;
            snap.sensor_text = L"Not installed";
            snap.sensor_kind = 2;
            snap.sensor_installable = true;
        } else if (wcscmp(name, L"confirm-reset") == 0) {
            snap.apm = 12345;
            snap.session_active = true;
            snap.chip_kind = 1;
            snap.chip_label = L"Active";
            snap.session_time = L"25:01:01";
            snap.keys = 987654321;
            snap.clicks = 123456789;
            snap.cpu_temp_available = true;
            snap.cpu_temp_deci_c = 1000;
            snap.gpu_temp_available = false;
            snap.overlay_visible = true;
            snap.can_reset = true;
            snap.sensor_text = L"A very long CPU sensor status text that exceeds the row";
            snap.sensor_kind = 0;
        } else if (wcscmp(name, L"idle-scrolled") == 0) {
            snap.apm = 0;
            snap.session_active = false;
            snap.chip_kind = 0;
            snap.chip_label = L"Idle";
            snap.session_time = L"0:00:00";
            snap.sensor_text = L"Not supported";
            snap.sensor_kind = 0;
        } else {
            std::printf("RENDER_FAIL unknown tray case %ls\n", name);
            text_shutdown();
            Gdiplus::GdiplusShutdown(gp_token);
            return 1;
        }
        panel_layout(st);
        if (wcscmp(name, L"confirm-reset") == 0)
            st.confirm_reset = true;
        if (wcscmp(name, L"idle-scrolled") == 0) {
            st.height = MulDiv(300, dpi, 96);
            st.scroll_max = std::max(0, st.content_h - st.height);
            st.scroll_y = st.scroll_max;
        }
        DibDC d;
        if (!d.create(st.width, st.height, theme.bg)) {
            std::printf("RENDER_FAIL dib tray\n");
        } else {
            paint_panel(st, d.mem, st.width, st.height);
            if (check_not_blank(d, L"tray"))
                result = write_png_bgra(out_path(out_dir, screen, name, dark, dpi), st.width,
                                        st.height, d.bits, st.width * 4)
                             ? 0
                             : 1;
            d.destroy();
        }
        st.canvas.discard();
    } else {
        std::printf("RENDER_FAIL unknown screen %ls\n", screen);
    }

    if (result == 0)
        std::printf("RENDER_OK %ls\n", out_path(out_dir, screen, name, dark, dpi).c_str());
    text_shutdown();
    Gdiplus::GdiplusShutdown(gp_token);
    app.finalized_ = true;
    return result;
}

std::wstring quoted(const std::wstring& s)
{
    return L"\"" + s + L"\"";
}

int spawn_one(const wchar_t* screen, const wchar_t* name, int dark, int dpi,
              const std::wstring& out_dir)
{
    wchar_t exe[MAX_PATH];
    if (!GetModuleFileNameW(nullptr, exe, MAX_PATH))
        return 1;
    std::wstring cmd = quoted(exe) + L" --render-one " + quoted(out_dir) + L" " + screen +
                       L" " + name + L" " + std::to_wstring(dark) + L" " +
                       std::to_wstring(dpi);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si,
                       &pi)) {
        std::printf("RENDER_FAIL spawn %ls/%ls err=%lu\n", screen, name, GetLastError());
        return 1;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0 ? 0 : 1;
}

struct ScreenCase {
    const wchar_t* screen;
    const wchar_t* name;
};

const ScreenCase kCases[] = {
    { L"main", L"empty" },
    { L"main", L"active" },
    { L"main", L"paused-extreme" },
    { L"main", L"admin" },
    { L"main", L"updates" },
    { L"main", L"updates-long" },
    { L"overlay", L"bar" },
    { L"overlay", L"bar-paused-unavailable" },
    { L"overlay", L"box-all" },
    { L"tray", L"normal" },
    { L"tray", L"paused-sensor-missing" },
    { L"tray", L"confirm-reset" },
    { L"tray", L"idle-scrolled" },
};

int run_all(const std::wstring& out_dir, const wchar_t* only_screen, bool full)
{
    std::error_code ec;
    std::filesystem::create_directories(out_dir, ec);
    int failures = 0;
    int written = 0;
    // Default = one light-96 pass (fast iteration gate); `all` = full matrix.
    const int darks = full ? 2 : 1;
    const int dpis[2] = { 96, 144 };
    const int dpi_count = full ? 2 : 1;
    for (const ScreenCase& c : kCases) {
        if (only_screen && wcscmp(c.screen, only_screen) != 0)
            continue;
        for (int dark = 0; dark < darks; ++dark) {
            for (int di = 0; di < dpi_count; ++di) {
                if (spawn_one(c.screen, c.name, dark, dpis[di], out_dir) == 0)
                    ++written;
                else
                    ++failures;
            }
        }
    }
    std::printf("RENDER_DONE written=%d failures=%d\n", written, failures);
    return failures == 0 ? 0 : 1;
}

// ---------------------------------------------------------------------------
// Windowless flow harness (--flows, alias --ux): drives the REAL MainWindow /
// Overlay / tray-panel handlers with fake in-memory state and paint-geometry
// points. Every step asserts PASS/FAIL and writes one PNG named
// <flow>-s<step>-<label>-<light|dark>-<96|144>.png.
//
// No visible window is ever shown and no synthetic OS input is sent:
//  - App is default-constructed with storage_ok_ == false (init() never
//    called), theme is the fake palette and startup_enabled_live() is pinned
//    to its cache; dev mode is set first so any accidental path would land in
//    the DEV data folders.
//  - MainWindow is created hidden (never shown/foreground) and its
//    on_mouse_* handlers are called directly with paint-geometry points.
//  - Tray panel uses a hidden HWND driven with SendMessageW to its real
//    panel_proc; never shown, never foreground.
//  - Overlay renders into its own DIB with an invalid HWND (no layered
//    window is created or presented).
// Never activated here (would touch live state / elevate / start ETW):
// Start-with-Windows writes (DEV guard makes it inert; covered as no-op),
// Run-as-administrator relaunch (DEV guard no-op), PawnIO install, and
// enabling the FPS overlay item while the overlay is visible.
// Not covered (not drivable without a visible window / OS modal): real
// WM_HOTKEY delivery from the OS (handlers are invoked in-process), tray
// icon/tooltip, modal UAC/MessageBox prompts, real mouse capture/clipping,
// PrintWindow of a live window, and a visible main-window pause/reset button
// (the main layout has no rect for ID_PAUSE/ID_RESET; their activate/hotkey
// handlers are covered, the tray Reset session confirm is covered).
// ---------------------------------------------------------------------------

struct FlowCtx {
    int step = 0;
    int failures = 0;
    int pngs = 0;
    std::wstring dir;
    std::wstring flow;
    int dark = 0;
    int dpi = 96;
    Theme theme;
    std::function<bool(const std::string&)> painter;

    bool check(bool cond, const std::string& label, const std::string& detail = "")
    {
        ++step;
        const bool painted = painter ? painter(label) : false;
        if (painted)
            ++pngs;
        const bool pass = cond && painted;
        std::printf("UX_STEP flow=%ls n=%02d %s %s%s%s%s\n", flow.c_str(), step,
                    pass ? "PASS" : "FAIL", label.c_str(),
                    detail.empty() ? "" : " ", detail.c_str(),
                    painted ? " png=ok" : " png=FAIL");
        if (!pass)
            ++failures;
        return pass;
    }

    std::wstring png(const std::string& label) const
    {
        const std::wstring name(label.begin(), label.end());
        return dir + L"\\" + flow + L"-s" + std::to_wstring(step) + L"-" + name +
               (dark ? L"-dark" : L"-light") + (dpi == 144 ? L"-144.png" : L"-96.png");
    }
};

POINT rect_center(const RECT& r)
{
    return POINT{ (r.left + r.right) / 2, (r.top + r.bottom) / 2 };
}

void ux_pump()
{
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT)
            break;
        DispatchMessageW(&msg);
    }
}

bool paint_main_png(FlowCtx& ctx, MainWindow& mw, const std::string& label)
{
    if (!mw.hwnd() || !mw.app_)
        return false;
    const int w = MulDiv(MainWindow::kLogicalWidth, ctx.dpi, 96);
    const int h = MulDiv(MainWindow::kLogicalHeight, ctx.dpi, 96);
    DibDC d;
    if (!d.create(w, h, ctx.theme.bg))
        return false;
    mw.paint(d.mem, w, h);
    const bool ok = check_not_blank(d, L"flow-main") &&
                    write_png_bgra(ctx.png(label), w, h, d.bits, w * 4);
    d.destroy();
    return ok;
}

bool paint_tray_png(FlowCtx& ctx, PanelState* st, const std::string& label)
{
    if (!st || st->width <= 0 || st->height <= 0)
        return false;
    DibDC d;
    if (!d.create(st->width, st->height, ctx.theme.bg))
        return false;
    paint_panel(*st, d.mem, st->width, st->height);
    const bool ok = check_not_blank(d, L"flow-tray") &&
                    write_png_bgra(ctx.png(label), st->width, st->height, d.bits,
                                   st->width * 4);
    d.destroy();
    return ok;
}

bool paint_overlay_png(FlowCtx& ctx, Overlay& ov, const std::string& label)
{
    ov.hwnd_ = reinterpret_cast<HWND>(static_cast<INT_PTR>(1));
    ov.render();
    const int w = ov.surface_width_;
    const int h = ov.surface_height_;
    bool ok = w > 0 && h > 0 && ov.bits_ != nullptr;
    if (ok) {
        const uint32_t* src = static_cast<const uint32_t*>(ov.bits_);
        std::vector<uint8_t> bgra(static_cast<size_t>(w) * h * 4);
        size_t visible = 0;
        std::unordered_set<uint32_t> colors;
        for (size_t i = 0; i < static_cast<size_t>(w) * h; ++i) {
            const uint32_t p = src[i];
            const int a = static_cast<int>((p >> 24) & 0xFF);
            const int inv = 255 - a;
            auto blend = [inv](int premult) {
                return static_cast<uint8_t>(premult + (128 * inv + 127) / 255);
            };
            bgra[i * 4 + 0] = blend(static_cast<int>(p & 0xFF));
            bgra[i * 4 + 1] = blend(static_cast<int>((p >> 8) & 0xFF));
            bgra[i * 4 + 2] = blend(static_cast<int>((p >> 16) & 0xFF));
            bgra[i * 4 + 3] = 255;
            if (a > 0)
                ++visible;
            colors.insert(p);
        }
        ok = visible >= 100 && colors.size() >= 8 &&
             write_png_bgra(ctx.png(label), w, h, bgra.data(), w * 4);
    }
    ov.hwnd_ = nullptr; // keep the surface/cache inspectable after the shot
    return ok;
}

void main_press(MainWindow& mw, POINT pt)
{
    mw.on_mouse_down(pt);
}

void main_release(MainWindow& mw, POINT pt)
{
    mw.on_mouse_up(pt);
}

void main_click_rect(MainWindow& mw, const RECT& r)
{
    const POINT pt = rect_center(r);
    mw.on_mouse_move(pt);
    mw.on_mouse_down(pt);
    mw.on_mouse_up(pt);
}

void main_click_pt(MainWindow& mw, POINT pt)
{
    mw.on_mouse_move(pt);
    mw.on_mouse_down(pt);
    mw.on_mouse_up(pt);
}

bool setup_main_window(FlowCtx& ctx, App& app)
{
    app.main_window_.create(&app, GetModuleHandleW(nullptr));
    MainWindow& mw = app.main_window_;
    if (!mw.hwnd())
        return false;
    mw.dpi_ = ctx.dpi;
    mw.recreate_fonts();
    mw.layout();
    Overlay& ov = app.overlay_;
    ov.app_ = &app;
    ov.dpi_ = ctx.dpi;
    ov.hwnd_ = nullptr;
    return true;
}

struct TrayFake {
    TrayPanelState snap;
    int toggles = 0;
    int resets = 0;
    int refreshs = 0;
    int admins = 0;
    int installs = 0;
};

TrayPanelCallbacks fake_callbacks(TrayFake& fake)
{
    TrayPanelCallbacks cb;
    cb.snapshot = [&fake]() { return fake.snap; };
    cb.toggle_overlay = [&fake]() {
        ++fake.toggles;
        fake.snap.overlay_visible = !fake.snap.overlay_visible;
    };
    cb.reset_session = [&fake]() {
        ++fake.resets;
        fake.snap.can_reset = false;
        fake.snap.session_active = false;
        fake.snap.chip_kind = 0;
        fake.snap.chip_label = L"Idle";
    };
    cb.install_sensor = [&fake]() { ++fake.installs; };
    cb.refresh = [&fake]() { ++fake.refreshs; };
    cb.run_as_admin = [&fake]() { ++fake.admins; };
    return cb;
}

TrayPanelCallbacks app_callbacks(App& app, int* refreshs)
{
    TrayPanelCallbacks cb;
    cb.snapshot = [&app]() { return app.tray_panel_state(); };
    cb.toggle_overlay = [&app]() { app.toggle_overlay(); };
    cb.reset_session = [&app]() { app.reset_session(); };
    cb.install_sensor = []() {};
    cb.refresh = [refreshs]() { ++*refreshs; };
    cb.run_as_admin = []() {};
    return cb;
}

struct TrayRig {
    PanelState st;
    ~TrayRig()
    {
        if (st.hwnd && IsWindow(st.hwnd))
            DestroyWindow(st.hwnd);
        st.hwnd = nullptr;
        st.canvas.discard();
    }
};

std::unique_ptr<TrayRig> make_tray_rig(FlowCtx& ctx, const TrayPanelCallbacks& cb)
{
    auto rig = std::make_unique<TrayRig>();
    PanelState& st = rig->st;
    st.theme = ctx.theme;
    st.dpi = ctx.dpi;
    st.fonts = make_panel_fonts(ctx.dpi);
    st.cb = cb;
    panel_layout(st);
    st.snap = cb.snapshot();
    if (!register_panel_class())
        return nullptr;
    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, tray_panel_class_name(),
                                apm_tray_panel_window_title(),
                                WS_POPUP | WS_CLIPCHILDREN, 0, 0, st.width, st.height,
                                nullptr, nullptr, GetModuleHandleW(nullptr), &st);
    if (!hwnd)
        return nullptr;
    return rig; // hidden: never shown, never foreground
}

LPARAM lparam_pt(POINT pt)
{
    return MAKELPARAM(static_cast<short>(pt.x), static_cast<short>(pt.y));
}

void tray_down(TrayRig& rig, POINT pt)
{
    SendMessageW(rig.st.hwnd, WM_LBUTTONDOWN, MK_LBUTTON, lparam_pt(pt));
}

void tray_up(TrayRig& rig, POINT pt)
{
    SendMessageW(rig.st.hwnd, WM_LBUTTONUP, 0, lparam_pt(pt));
}

void tray_click(TrayRig& rig, POINT pt)
{
    SendMessageW(rig.st.hwnd, WM_MOUSEMOVE, 0, lparam_pt(pt));
    tray_down(rig, pt);
    tray_up(rig, pt);
}

void tray_wheel(TrayRig& rig, int delta, POINT pt)
{
    SendMessageW(rig.st.hwnd, WM_MOUSEWHEEL,
                 static_cast<WPARAM>(static_cast<uint16_t>(delta)) << 16,
                 lparam_pt(pt));
}

TrayFake pilot_fake()
{
    TrayFake fake;
    TrayPanelState& s = fake.snap;
    s.apm = 312;
    s.session_active = true;
    s.chip_kind = 1;
    s.chip_label = L"Active";
    s.session_time = L"1:02:34";
    s.keys = 123456;
    s.clicks = 23456;
    s.cpu_temp_available = true;
    s.cpu_temp_deci_c = 685;
    s.gpu_temp_available = true;
    s.gpu_temp_deci_c = 590;
    s.overlay_visible = true;
    s.elevated = false;
    s.can_reset = true;
    s.sensor_text = L"PawnIO ready";
    s.sensor_kind = 1;
    return fake;
}

int ux_tray(FlowCtx& ctx)
{
    TrayFake fake = pilot_fake();
    auto rig = make_tray_rig(ctx, fake_callbacks(fake));
    PanelState* active = rig ? &rig->st : nullptr;
    ctx.painter = [&](const std::string& l) { return paint_tray_png(ctx, active, l); };
    ctx.check(rig && rig->st.hwnd != nullptr, "open-hidden");
    if (!rig)
        return ctx.failures;
    PanelState& st = rig->st;

    SendMessageW(st.hwnd, WM_MOUSEMOVE, 0, lparam_pt(rect_center(st.rc_overlay_row)));
    ctx.check(st.hover == kHitOverlay, "hover-overlay");

    tray_click(*rig, rect_center(st.rc_overlay_row));
    ctx.check(fake.toggles == 1 && !fake.snap.overlay_visible &&
                  st.snap.overlay_visible == fake.snap.overlay_visible &&
                  st.pressed == kHitNone,
              "click-overlay-off");
    tray_click(*rig, rect_center(st.rc_overlay_row));
    ctx.check(fake.toggles == 2 && fake.snap.overlay_visible, "click-overlay-on");

    SendMessageW(st.hwnd, WM_MOUSEMOVE, 0, lparam_pt(rect_center(st.rc_reset)));
    ctx.check(st.hover == kHitReset, "hover-reset");
    tray_click(*rig, rect_center(st.rc_reset));
    ctx.check(st.confirm_reset && fake.resets == 0, "reset-needs-confirm");

    SendMessageW(st.hwnd, WM_KEYDOWN, VK_ESCAPE, 0);
    ctx.check(!st.confirm_reset && fake.resets == 0 && !st.done,
              "esc-cancels-confirm-only");

    tray_click(*rig, rect_center(st.rc_reset));
    ctx.check(st.confirm_reset, "confirm-again");

    // Confirm ignores wheel scrolling.
    st.height = MulDiv(300, ctx.dpi, 96);
    st.scroll_max = std::max(0, st.content_h - st.height);
    st.scroll_y = 0;
    tray_wheel(*rig, -WHEEL_DELTA, POINT{ st.width / 2, st.height / 2 });
    ctx.check(st.confirm_reset && st.scroll_y == 0, "confirm-ignores-wheel");
    st.height = st.content_h;
    st.scroll_max = 0;
    st.scroll_y = 0;

    // Press No, release over Yes: must NOT reset (same press/release target rule
    // as the main window). Regression guard for the confirm-press defect.
    tray_down(*rig, rect_center(st.rc_confirm_no));
    SendMessageW(st.hwnd, WM_MOUSEMOVE, 0, lparam_pt(rect_center(st.rc_confirm_yes)));
    tray_up(*rig, rect_center(st.rc_confirm_yes));
    ctx.check(fake.resets == 0 && !st.confirm_reset,
              "press-no-release-yes-no-reset");

    // Press and release on No: cancel without reset.
    tray_click(*rig, rect_center(st.rc_reset));
    tray_click(*rig, rect_center(st.rc_confirm_no));
    ctx.check(fake.resets == 0 && !st.confirm_reset, "confirm-no-cancels");

    tray_click(*rig, rect_center(st.rc_reset));
    tray_click(*rig, rect_center(st.rc_confirm_yes));
    ctx.check(fake.resets == 1 && !st.confirm_reset && !fake.snap.can_reset,
              "confirm-yes-resets-once");

    SendMessageW(st.hwnd, WM_MOUSEMOVE, 0, lparam_pt(rect_center(st.rc_reset)));
    tray_down(*rig, rect_center(st.rc_reset));
    tray_up(*rig, rect_center(st.rc_reset));
    ctx.check(st.hover == kHitNone && fake.resets == 1 && !st.confirm_reset,
              "disabled-reset-never-activates");

    tray_click(*rig, rect_center(st.rc_rows[0]));
    ctx.check(fake.refreshs == 1 && !st.done, "click-refresh");

    // Scrollable geometry + wheel (confirm ignores wheel).
    st.height = MulDiv(300, ctx.dpi, 96);
    st.scroll_max = std::max(0, st.content_h - st.height);
    st.scroll_y = 0;
    const POINT mid{ st.width / 2, st.height / 2 };
    tray_wheel(*rig, WHEEL_DELTA, mid);
    ctx.check(st.scroll_y == 0, "wheel-up-clamps-top");
    tray_wheel(*rig, -WHEEL_DELTA, mid);
    ctx.check(st.scroll_y == st.s(48), "wheel-down-scrolls");
    tray_wheel(*rig, WHEEL_DELTA, mid);
    ctx.check(st.scroll_y == 0, "wheel-up-scrolls-back");
    st.scroll_y = st.scroll_max;
    SendMessageW(st.hwnd, WM_KEYDOWN, VK_HOME, 0);
    ctx.check(st.scroll_y == 0, "home-key-top");
    SendMessageW(st.hwnd, WM_KEYDOWN, VK_NEXT, 0);
    ctx.check(st.scroll_y == st.scroll_max, "pgdn-key-clamps-bottom");
    SendMessageW(st.hwnd, WM_KEYDOWN, VK_HOME, 0);
    SendMessageW(st.hwnd, WM_KEYDOWN, VK_END, 0);
    ctx.check(st.scroll_y == st.scroll_max, "end-key-bottom");
    // Esc with a scrolled, non-confirm panel closes it entirely.
    SendMessageW(st.hwnd, WM_KEYDOWN, VK_ESCAPE, 0);
    ux_pump();
    ctx.check(st.done && st.chosen == TrayPanelRow::None, "esc-closes-panel");

    // Elevated: Admin row is a status row ("Running as administrator"), not
    // clickable (hit none, no callback, panel stays open).
    {
        TrayFake elev = pilot_fake();
        elev.snap.elevated = true;
        auto rigE = make_tray_rig(ctx, fake_callbacks(elev));
        active = rigE ? &rigE->st : nullptr;
        ctx.check(rigE != nullptr, "open-elevated");
        if (rigE) {
            PanelState& sE = rigE->st;
            SendMessageW(sE.hwnd, WM_MOUSEMOVE, 0, lparam_pt(rect_center(sE.rc_rows[1])));
            ctx.check(sE.hover == kHitNone, "elevated-admin-row-not-hit");
            tray_click(*rigE, rect_center(sE.rc_rows[1]));
            ctx.check(elev.admins == 0 && !sE.done && sE.chosen == TrayPanelRow::None,
                      "elevated-admin-inert");
            SendMessageW(sE.hwnd, WM_KEYDOWN, VK_ESCAPE, 0);
            ux_pump();
            ctx.check(sE.done, "esc-closes-elevated");
        }
    }

    // Admin row: calls run_as_admin once and closes the panel (no row chosen).
    {
        TrayFake a = pilot_fake();
        auto rigA = make_tray_rig(ctx, fake_callbacks(a));
        active = rigA ? &rigA->st : nullptr;
        ctx.check(rigA != nullptr, "open-admin");
        if (rigA) {
            tray_click(*rigA, rect_center(rigA->st.rc_rows[1]));
            ux_pump();
            ctx.check(a.admins == 1 && rigA->st.done &&
                          rigA->st.chosen == TrayPanelRow::None,
                      "admin-row-calls-and-closes");
        }
    }

    // Sensor Install pill fires only when the snapshot says installable.
    {
        TrayFake si = pilot_fake();
        si.snap.sensor_installable = true;
        si.snap.sensor_kind = 2;
        si.snap.sensor_text = L"Not installed";
        auto rigS = make_tray_rig(ctx, fake_callbacks(si));
        active = rigS ? &rigS->st : nullptr;
        ctx.check(rigS != nullptr, "open-sensor-installable");
        if (rigS) {
            tray_click(*rigS, rect_center(rigS->st.rc_sensor_install));
            ctx.check(si.installs == 1 && !rigS->st.done, "install-pill-click");
            SendMessageW(rigS->st.hwnd, WM_KEYDOWN, VK_ESCAPE, 0);
            ux_pump();
            ctx.check(rigS->st.done, "esc-closes-installable");
        }
    }
    {
        TrayFake sn = pilot_fake();
        sn.snap.sensor_installable = false;
        auto rigN = make_tray_rig(ctx, fake_callbacks(sn));
        active = rigN ? &rigN->st : nullptr;
        ctx.check(rigN != nullptr, "open-sensor-fixed");
        if (rigN) {
            tray_click(*rigN, rect_center(rigN->st.rc_sensor_install));
            ctx.check(sn.installs == 0 && !rigN->st.done, "install-pill-inert");
            SendMessageW(rigN->st.hwnd, WM_KEYDOWN, VK_ESCAPE, 0);
            ux_pump();
            ctx.check(rigN->st.done, "esc-closes-fixed");
        }
    }

    // Reopen: press Open, release outside the client -> close, no activation.
    {
        auto rig2 = make_tray_rig(ctx, fake_callbacks(fake));
        active = rig2 ? &rig2->st : nullptr;
        ctx.check(rig2 != nullptr, "reopen");
        if (rig2) {
            PanelState& st2 = rig2->st;
            tray_down(*rig2, rect_center(st2.rc_rows[2]));
            tray_up(*rig2, POINT{ -10, -10 });
            ux_pump();
            ctx.check(st2.done && st2.chosen == TrayPanelRow::None,
                      "release-outside-closes-no-activate");
        }
    }

    // Reopen: proper Open click activates.
    {
        auto rig3 = make_tray_rig(ctx, fake_callbacks(fake));
        active = rig3 ? &rig3->st : nullptr;
        ctx.check(rig3 != nullptr, "reopen2");
        if (rig3) {
            PanelState& st3 = rig3->st;
            tray_click(*rig3, rect_center(st3.rc_rows[2]));
            ux_pump();
            ctx.check(st3.done && st3.chosen == TrayPanelRow::Open, "open-activates");
        }
    }
    return ctx.failures;
}

int ux_main(FlowCtx& ctx)
{
    App app;
    reset_fake_app(app, ctx.dark != 0);
    fill_active(app, true, false);
    app.last_tick_wall_ms_ = wall_now_ms();
    ctx.painter = [&](const std::string& l) {
        return paint_main_png(ctx, app.main_window_, l);
    };
    if (!ctx.check(setup_main_window(ctx, app), "create-hidden-main"))
        return ctx.failures;
    MainWindow& mw = app.main_window_;

    ctx.check(mw.hit_test(rect_center(mw.rc_anchor_)) == MainWindow::ID_ANCHOR &&
                  mw.hit_test(rect_center(mw.rc_overlay_)) == MainWindow::ID_OVERLAY &&
                  mw.hit_test(rect_center(mw.rc_overlay_box_)) == MainWindow::ID_OVERLAY_BOX &&
                  mw.hit_test(rect_center(mw.rc_click_through_)) ==
                      MainWindow::ID_CLICK_THROUGH &&
                  mw.hit_test(rect_center(mw.rc_toggle_[0])) ==
                      MainWindow::ID_CHECK_KEYBOARD &&
                  mw.hit_test(rect_center(mw.rc_toggle_[3])) ==
                      MainWindow::ID_CHECK_STARTUP &&
                  mw.hit_test(rect_center(mw.rc_shortcut_toggle_[0])) ==
                      MainWindow::ID_SHORTCUT_DESKTOP &&
                  mw.hit_test(rect_center(mw.rc_shortcut_toggle_[1])) ==
                      MainWindow::ID_SHORTCUT_STARTMENU &&
                  mw.hit_test(rect_center(mw.rc_about_link_)) == MainWindow::ID_ABOUT_LINK &&
                  mw.hit_test(rect_center(mw.rc_idle_timeout_)) ==
                      MainWindow::ID_IDLE_TIMEOUT &&
                  mw.hit_test(rect_center(mw.rc_opacity_hit_)) ==
                      MainWindow::ID_SLIDER_OPACITY &&
                  mw.hit_test(rect_center(mw.rc_scale_hit_)) ==
                      MainWindow::ID_SLIDER_SCALE &&
                  mw.hit_test(rect_center(mw.rc_overlay_reset_)) ==
                      MainWindow::ID_OVERLAY_RESET &&
                  mw.hit_test(rect_center(mw.rc_overlay_toggle_[0])) ==
                      MainWindow::ID_OVERLAY_TOGGLE_BASE &&
                  mw.hit_test(rect_center(mw.rc_overlay_up_[1])) ==
                      MainWindow::ID_OVERLAY_UP_BASE + 1 &&
                  mw.hit_test(rect_center(mw.rc_overlay_down_[0])) ==
                      MainWindow::ID_OVERLAY_DOWN_BASE &&
                  mw.hit_test(rect_center(mw.rc_clear_)) == MainWindow::ID_CLEAR,
              "hit-map");
    ctx.check(mw.hit_test(rect_center(mw.rc_overlay_up_[0])) == MainWindow::ID_NONE &&
                  mw.hit_test(rect_center(mw.rc_overlay_down_[kOverlayItemCount - 1])) ==
                      MainWindow::ID_NONE,
              "end-arrows-disabled-hit-none");
    ctx.check(mw.rc_overlay_items_.left == mw.s(16) &&
                  mw.rc_overlay_items_.right == mw.s(568) &&
                  mw.rc_options_.left == mw.s(592) &&
                  mw.rc_options_.left - mw.rc_overlay_items_.right == mw.s(24) &&
                  mw.rc_options_.right == mw.s(MainWindow::kLogicalWidth - 16) &&
                  mw.rc_records_.left == mw.rc_options_.left &&
                  mw.rc_records_.right == mw.rc_options_.right &&
                  mw.rc_records_.top == mw.rc_options_.bottom + mw.s(12) &&
                  mw.rc_records_.bottom == mw.s(812) &&
                  mw.rc_hero_.right == mw.rc_overlay_items_.right &&
                  mw.rc_hardware_.right == mw.rc_overlay_items_.right &&
                  mw.rc_graph_.right == mw.rc_overlay_items_.right &&
                  mw.rc_overlay_box_.right + mw.s(8) == mw.rc_click_through_.left &&
                  mw.rc_click_through_.right == mw.rc_overlay_items_.right &&
                  mw.rc_anchor_.top == mw.rc_overlay_box_.bottom + mw.s(8) &&
                  mw.rc_overlay_.bottom == mw.rc_anchor_.bottom &&
                  mw.rc_overlay_.right == mw.rc_overlay_items_.right &&
                  mw.rc_overlay_items_.top == mw.rc_overlay_.bottom + mw.s(12) &&
                  mw.rc_overlay_row_[0].bottom - mw.rc_overlay_row_[0].top == mw.s(28) &&
                  mw.rc_overlay_items_.bottom -
                          mw.rc_overlay_row_[kOverlayItemCount - 1].bottom >= mw.s(12) &&
                  mw.rc_overlay_up_[0].right - mw.rc_overlay_up_[0].left == mw.s(28) &&
                  mw.rc_overlay_up_[0].bottom - mw.rc_overlay_up_[0].top == mw.s(24) &&
                  mw.rc_idle_timeout_.bottom - mw.rc_idle_timeout_.top == mw.s(32) &&
                  mw.rc_idle_timeout_.right == mw.rc_options_.right - mw.s(16) &&
                  mw.rc_admin_.bottom - mw.rc_admin_.top == mw.s(32) &&
                  mw.rc_admin_.right == mw.rc_options_.right - mw.s(16) &&
                  mw.rc_toggle_[0].right - mw.rc_toggle_[0].left == mw.s(40) &&
                  mw.rc_toggle_[0].bottom - mw.rc_toggle_[0].top == mw.s(20) &&
                  mw.rc_toggle_[0].right == mw.rc_check_[0].right &&
                  mw.rc_toggle_[3].right == mw.rc_check_[3].right &&
                  mw.rc_check_[0].bottom - mw.rc_check_[0].top == mw.s(36) &&
                  mw.rc_check_[0].top == mw.rc_options_.top + mw.s(84) &&
                  mw.rc_check_[3].top == mw.rc_options_.top + mw.s(84) &&
                  mw.rc_shortcut_[0].top == mw.rc_options_.top + mw.s(120) &&
                  mw.rc_shortcut_[1].top == mw.rc_options_.top + mw.s(156) &&
                  mw.rc_shortcut_[0].bottom - mw.rc_shortcut_[0].top == mw.s(36) &&
                  mw.rc_shortcut_toggle_[0].right - mw.rc_shortcut_toggle_[0].left ==
                      mw.s(40) &&
                  mw.rc_shortcut_toggle_[0].bottom - mw.rc_shortcut_toggle_[0].top ==
                      mw.s(20) &&
                  mw.rc_shortcut_toggle_[0].right == mw.rc_shortcut_[0].right &&
                  mw.rc_shortcut_toggle_[1].right == mw.rc_shortcut_[1].right &&
                  mw.rc_options_.top == mw.s(16) &&
                  mw.rc_options_.bottom == mw.s(444) &&
                  mw.rc_about_.left == mw.s(16) &&
                  mw.rc_about_.right == mw.rc_overlay_items_.right &&
                  mw.rc_about_.top == mw.rc_overlay_items_.bottom + mw.s(12) &&
                  mw.rc_about_.bottom == mw.s(836) &&
                  mw.rc_about_.bottom + mw.s(12) <=
                      mw.s(MainWindow::kLogicalHeight - 16 - 16) &&
                  mw.rc_records_.bottom + mw.s(12) <=
                      mw.s(MainWindow::kLogicalHeight - 16 - 16) &&
                  mw.rc_about_link_.bottom - mw.rc_about_link_.top == mw.s(32) &&
                  mw.rc_about_link_.right == mw.rc_about_.right - mw.s(16) &&
                  mw.rc_clear_.right == mw.rc_records_.right - mw.s(16) &&
                  mw.rc_clear_.bottom - mw.rc_clear_.top == mw.s(32) &&
                  mw.rc_overlay_reset_.right == mw.rc_overlay_items_.right - mw.s(16) &&
                  mw.rc_overlay_reset_.bottom - mw.rc_overlay_reset_.top == mw.s(32),
              "polish-layout-metrics");

    // Settings rows: Keyboard / Mouse / Ignore injected toggle and back.
    mw.on_mouse_move(rect_center(mw.rc_toggle_[0]));
    ctx.check(mw.hover_id_ == MainWindow::ID_CHECK_KEYBOARD, "hover-keyboard");
    const bool kb0 = app.settings().count_keyboard;
    main_click_rect(mw, mw.rc_toggle_[0]);
    ctx.check(app.settings().count_keyboard == !kb0 && mw.pressed_id_ == MainWindow::ID_NONE,
              "click-keyboard-off");
    main_click_rect(mw, mw.rc_toggle_[0]);
    ctx.check(app.settings().count_keyboard == kb0, "double-click-keyboard-net-zero");

    const bool mouse0 = app.settings().count_mouse;
    main_press(mw, rect_center(mw.rc_toggle_[1]));
    mw.on_mouse_move(POINT{ mw.s(5), mw.s(5) });
    main_release(mw, POINT{ mw.s(5), mw.s(5) });
    ctx.check(app.settings().count_mouse == mouse0 && mw.pressed_id_ == MainWindow::ID_NONE,
              "press-drag-off-release-no-activate");
    main_click_rect(mw, mw.rc_toggle_[1]);
    ctx.check(app.settings().count_mouse == !mouse0, "click-mouse-off");
    main_click_rect(mw, mw.rc_toggle_[1]);
    ctx.check(app.settings().count_mouse == mouse0, "click-mouse-back");

    const bool inj0 = app.settings().ignore_injected;
    main_click_rect(mw, mw.rc_toggle_[2]);
    ctx.check(app.settings().ignore_injected == !inj0, "click-ignore-injected-off");
    main_click_rect(mw, mw.rc_toggle_[2]);
    ctx.check(app.settings().ignore_injected == inj0, "click-ignore-injected-back");

    // Startup row: DEV guard makes the handler a safe no-op (no HKCU write).
    main_click_rect(mw, mw.rc_toggle_[3]);
    ctx.check(!app.startup_enabled_live() && !app.startup_cache_ &&
                  mw.pressed_id_ == MainWindow::ID_NONE &&
                  mw.hit_test(rect_center(mw.rc_toggle_[3])) == MainWindow::ID_CHECK_STARTUP,
              "startup-click-inert-in-dev");

    // Shortcut rows: DEV wall blocks creation/removal (no filesystem writes).
    main_click_rect(mw, mw.rc_shortcut_toggle_[0]);
    main_click_rect(mw, mw.rc_shortcut_toggle_[1]);
    ctx.check(!app.shortcut_enabled_live(ShortcutKind::Desktop) &&
                  !app.shortcut_enabled_live(ShortcutKind::StartMenu) &&
                  mw.pressed_id_ == MainWindow::ID_NONE &&
                  mw.hit_test(rect_center(mw.rc_shortcut_toggle_[0])) ==
                      MainWindow::ID_SHORTCUT_DESKTOP &&
                  mw.hit_test(rect_center(mw.rc_shortcut_toggle_[1])) ==
                      MainWindow::ID_SHORTCUT_STARTMENU,
              "shortcut-click-inert-in-dev");

    // About & credits link: DEV wall blocks ShellExecute (no browser launch).
    main_click_rect(mw, mw.rc_about_link_);
    ctx.check(!app.open_repo_link() && mw.pressed_id_ == MainWindow::ID_NONE &&
                  mw.hit_test(rect_center(mw.rc_about_link_)) == MainWindow::ID_ABOUT_LINK,
              "about-link-dev-blocked");

    // Overlay buttons: click-through, box, anchor cycle, show/hide.
    main_click_rect(mw, mw.rc_click_through_);
    ctx.check(app.settings().overlay_click_through, "click-through-on");
    main_click_rect(mw, mw.rc_click_through_);
    ctx.check(!app.settings().overlay_click_through, "click-through-off");
    main_click_rect(mw, mw.rc_overlay_box_);
    ctx.check(app.settings().overlay_box, "box-on");
    main_click_rect(mw, mw.rc_overlay_box_);
    ctx.check(!app.settings().overlay_box, "box-off");
    main_click_rect(mw, mw.rc_overlay_box_);
    ctx.check(app.settings().overlay_box, "box-on-again");

    main_click_rect(mw, mw.rc_anchor_);
    ctx.check(app.settings().overlay_anchor == kOverlayAnchorBottomLeft,
              "anchor-TR-to-BL");
    main_click_rect(mw, mw.rc_anchor_);
    ctx.check(app.settings().overlay_anchor == kOverlayAnchorBottomRight,
              "anchor-BL-to-BR");
    main_click_rect(mw, mw.rc_anchor_);
    ctx.check(app.settings().overlay_anchor == kOverlayAnchorTopLeft,
              "anchor-BR-to-TL");
    main_click_rect(mw, mw.rc_anchor_);
    ctx.check(app.settings().overlay_anchor == kOverlayAnchorTopRight &&
                  app.settings().overlay_anchor != kOverlayAnchorFree,
              "anchor-TL-to-TR-skips-free");

    main_click_rect(mw, mw.rc_overlay_);
    ctx.check(!app.settings().overlay_visible, "hide-overlay");

    // FPS item toggle only while hidden: App early-returns, no ETW/UAC path.
    int fps_index = -1;
    for (int i = 0; i < kOverlayItemCount; ++i)
        if (app.settings().overlay_layout.order[static_cast<size_t>(i)] ==
            OverlayItem::Fps)
            fps_index = i;
    bool fps_ok = fps_index >= 0 && !app.settings().overlay_visible &&
                  !overlay_item_enabled(app.settings().overlay_layout, OverlayItem::Fps);
    if (fps_ok) {
        main_click_rect(mw, mw.rc_overlay_toggle_[fps_index]);
        fps_ok = overlay_item_enabled(app.settings().overlay_layout, OverlayItem::Fps);
    }
    ctx.check(fps_ok, "fps-item-on-while-hidden");
    if (fps_ok) {
        main_click_rect(mw, mw.rc_overlay_toggle_[fps_index]);
        fps_ok = !overlay_item_enabled(app.settings().overlay_layout, OverlayItem::Fps);
    }
    ctx.check(fps_ok, "fps-item-off-while-hidden");

    // DEV wall: clicking Show overlay cannot show the overlay in the sandbox.
    main_click_rect(mw, mw.rc_overlay_);
    ctx.check(!app.settings().overlay_visible && !app.overlay_visible(),
              "show-overlay-blocked-in-dev");

    // Pause/resume: in-process WM_HOTKEY delivery (no OS hotkey registered)
    // and the activate(ID_PAUSE) handler. The main layout has no pause button.
    mw.handle(WM_HOTKEY, HOTKEY_PAUSE, 0);
    ctx.check(app.paused() && mw.current_draw_state().paused, "pause-hotkey-handler");
    mw.handle(WM_HOTKEY, HOTKEY_PAUSE, 0);
    ctx.check(!app.paused() && !mw.current_draw_state().paused, "resume-hotkey-handler");
    mw.activate(MainWindow::ID_PAUSE);
    const bool pause_on = app.paused();
    mw.activate(MainWindow::ID_PAUSE);
    ctx.check(pause_on && !app.paused(), "pause-activate-handler");

    // Reset session: activate(ID_RESET) and the hotkey handler (manual end).
    app.session_active_ = true;
    mw.activate(MainWindow::ID_RESET);
    const bool reset_activate_ok = !app.session_active();
    app.session_active_ = true;
    mw.handle(WM_HOTKEY, HOTKEY_RESET, 0);
    const bool reset_hotkey_ok = !app.session_active();
    fill_active(app, false, false); // restore active visuals for the rest
    ctx.check(reset_activate_ok && reset_hotkey_ok && app.session_active(),
              "reset-activate-and-hotkey-handlers");

    // Every non-FPS overlay item toggles off and back on (FPS is covered
    // above while the overlay is hidden; enabling it while visible would
    // enter the real ETW/message-box path, which DEV blocks on purpose).
    bool all_toggle = true;
    int toggled_items = 0;
    for (int i = 0; i < kOverlayItemCount; ++i) {
        const OverlayItem item = app.settings().overlay_layout.order[static_cast<size_t>(i)];
        if (item == OverlayItem::Fps)
            continue;
        const bool was = overlay_item_enabled(app.settings().overlay_layout, item);
        main_click_rect(mw, mw.rc_overlay_toggle_[i]);
        const bool flipped = overlay_item_enabled(app.settings().overlay_layout, item) != was;
        main_click_rect(mw, mw.rc_overlay_toggle_[i]);
        const bool back = overlay_item_enabled(app.settings().overlay_layout, item) == was;
        all_toggle = all_toggle && flipped && back;
        ++toggled_items;
    }
    ctx.check(all_toggle && toggled_items == kOverlayItemCount - 1,
              "all-item-toggles-roundtrip");

    // Arrows reorder; disabled end arrow is inert.
    const OverlayItem first = app.settings().overlay_layout.order[0];
    const OverlayItem second = app.settings().overlay_layout.order[1];
    main_click_rect(mw, mw.rc_overlay_up_[1]);
    ctx.check(app.settings().overlay_layout.order[0] == second &&
                  app.settings().overlay_layout.order[1] == first,
              "arrow-up-reorders");
    main_click_rect(mw, mw.rc_overlay_down_[0]);
    ctx.check(app.settings().overlay_layout.order[0] == first &&
                  app.settings().overlay_layout.order[1] == second,
              "arrow-down-restores");
    main_click_rect(mw, mw.rc_overlay_up_[0]);
    ctx.check(app.settings().overlay_layout.order[0] == first &&
                  mw.pressed_id_ == MainWindow::ID_NONE,
              "disabled-arrow-inert");

    // Drag reorder row0 -> row2 (needs capture set by on_mouse_down).
    const OverlayItem drag_item = app.settings().overlay_layout.order[0];
    main_press(mw, rect_center(mw.rc_overlay_toggle_[0]));
    mw.on_mouse_move(rect_center(mw.rc_overlay_toggle_[2]));
    const bool drag_armed = mw.drag_overlay_active_ && mw.drag_overlay_target_ == 2;
    main_release(mw, rect_center(mw.rc_overlay_toggle_[2]));
    ctx.check(drag_armed && app.settings().overlay_layout.order[2] == drag_item &&
                  app.settings().overlay_layout.order[0] != drag_item,
              "drag-reorder-0-to-2");

    // Cancel drag by capture loss: no move, no toggle, no stuck drag state.
    const OverlayLayout before_cancel = app.settings().overlay_layout;
    main_press(mw, rect_center(mw.rc_overlay_toggle_[0]));
    mw.on_mouse_move(rect_center(mw.rc_overlay_toggle_[3]));
    mw.handle(WM_CAPTURECHANGED, 0, 0);
    ReleaseCapture(); // a real capture loss already dropped OS capture
    const bool cleared = mw.drag_overlay_index_ == -1 && !mw.drag_overlay_active_ &&
                         mw.pressed_id_ == MainWindow::ID_NONE;
    main_release(mw, rect_center(mw.rc_overlay_toggle_[3]));
    ctx.check(cleared && app.settings().overlay_layout == before_cancel,
              "capture-loss-cancels-drag");

    // Other toggles still work after the cancel (no stuck state).
    const OverlayItem row1_item = app.settings().overlay_layout.order[1];
    const bool row1_on = overlay_item_enabled(app.settings().overlay_layout, row1_item);
    main_click_rect(mw, mw.rc_overlay_toggle_[1]);
    ctx.check(mw.pressed_id_ == MainWindow::ID_NONE && mw.drag_overlay_index_ == -1 &&
                  mw.drag_slider_ == MainWindow::ID_NONE &&
                  overlay_item_enabled(app.settings().overlay_layout, row1_item) != row1_on,
              "no-stuck-state-after-cancel");
    main_click_rect(mw, mw.rc_overlay_toggle_[1]);

    // Sliders: press jumps, drag updates live, release ends drag.
    const RECT& ot = mw.rc_opacity_track_;
    const int oy = (mw.rc_opacity_hit_.top + mw.rc_opacity_hit_.bottom) / 2;
    auto x_at = [](const RECT& t, double f) {
        return t.left + static_cast<int>(f * (t.right - t.left));
    };
    main_press(mw, POINT{ x_at(ot, 0.25), oy });
    const int op_quarter = app.settings().overlay_opacity;
    const bool slider_down = mw.drag_slider_ == MainWindow::ID_SLIDER_OPACITY;
    mw.on_mouse_move(POINT{ x_at(ot, 0.75), oy });
    const int op_three_quarter = app.settings().overlay_opacity;
    main_release(mw, POINT{ x_at(ot, 0.75), oy });
    ctx.check(slider_down && op_quarter < op_three_quarter &&
                  mw.drag_slider_ == MainWindow::ID_NONE,
              "opacity-slider-drag");
    main_press(mw, POINT{ x_at(ot, 0.001), oy });
    main_release(mw, POINT{ x_at(ot, 0.001), oy });
    const int op_min = app.settings().overlay_opacity;
    main_press(mw, POINT{ x_at(ot, 0.999), oy });
    main_release(mw, POINT{ x_at(ot, 0.999), oy });
    const int op_max = app.settings().overlay_opacity;
    ctx.check(op_min == kOverlayOpacityMin && op_max == kOverlayOpacityMax,
              "opacity-slider-clamps");

    const RECT& st_t = mw.rc_scale_track_;
    const int sy = (mw.rc_scale_hit_.top + mw.rc_scale_hit_.bottom) / 2;
    main_press(mw, POINT{ x_at(st_t, 0.5), sy });
    mw.on_mouse_move(POINT{ x_at(st_t, 0.9), sy });
    main_release(mw, POINT{ x_at(st_t, 0.9), sy });
    ctx.check(app.settings().overlay_scale % 5 == 0 &&
                  app.settings().overlay_scale > kOverlayScaleMin,
              "scale-slider-snaps-5");
    main_press(mw, POINT{ x_at(st_t, 0.001), sy });
    main_release(mw, POINT{ x_at(st_t, 0.001), sy });
    const int scale_min = app.settings().overlay_scale;
    main_press(mw, POINT{ x_at(st_t, 0.999), sy });
    main_release(mw, POINT{ x_at(st_t, 0.999), sy });
    const int scale_max = app.settings().overlay_scale;
    ctx.check(scale_min == kOverlayScaleMin && scale_max == kOverlayScaleMax,
              "scale-slider-clamps");
    // Slider capture-loss cancel clears drag (value already applied live).
    main_press(mw, POINT{ x_at(st_t, 0.2), sy });
    mw.handle(WM_CAPTURECHANGED, 0, 0);
    ReleaseCapture(); // a real capture loss already dropped OS capture
    ctx.check(mw.drag_slider_ == MainWindow::ID_NONE, "slider-capture-loss-clears");
    main_click_pt(mw, POINT{ x_at(st_t, 0.5), sy });
    ctx.check(mw.drag_slider_ == MainWindow::ID_NONE, "slider-usable-after-cancel");
    // No wheel/keyboard slider handlers exist: state must stay put.
    const int op_before = app.settings().overlay_opacity;
    mw.handle(WM_MOUSEWHEEL, static_cast<WPARAM>(WHEEL_DELTA) << 16,
              lparam_pt(rect_center(mw.rc_opacity_hit_)));
    mw.handle(WM_KEYDOWN, VK_RIGHT, 0);
    ctx.check(app.settings().overlay_opacity == op_before,
              "slider-wheel-keyboard-no-handler");

    // Idle cycle walks 90 -> 120 -> 180 -> 300 -> 600 -> 30 (wrap) -> 60 -> 90.
    const int idle0 = app.settings().session_idle_seconds;
    const int expected[] = { 120, 180, 300, 600, 30, 60, 90 };
    bool idle_ok = idle0 == kSessionIdleSecondsDefault;
    for (int value : expected) {
        main_click_rect(mw, mw.rc_idle_timeout_);
        idle_ok = idle_ok && app.settings().session_idle_seconds == value;
    }
    ctx.check(idle_ok, "idle-cycle-full-wrap");

    // Admin pill: press+release-outside never activates; elevated disables hit;
    // a full click in DEV is a guarded no-op (no UAC/relaunch).
    app.elevated_ = false;
    const bool admin_hit = mw.hit_test(rect_center(mw.rc_admin_)) == MainWindow::ID_ADMIN;
    main_press(mw, rect_center(mw.rc_admin_));
    main_release(mw, POINT{ mw.s(5), mw.s(5) });
    const bool admin_cancel = mw.pressed_id_ == MainWindow::ID_NONE;
    app.elevated_ = true;
    const bool admin_disabled =
        mw.hit_test(rect_center(mw.rc_admin_)) == MainWindow::ID_NONE;
    ctx.check(admin_hit && admin_cancel && admin_disabled, "admin-hit-and-disabled");
    app.elevated_ = false;
    main_click_rect(mw, mw.rc_admin_);
    ctx.check(!app.quitting_ && !app.elevated() && mw.hwnd() != nullptr,
              "admin-click-noop-in-dev");

    // Options rows: stacked update + PawnIO actions (DEV walls keep
    // network/install inert while exercising the real handlers and painting).
    const int inner_right = mw.rc_options_.right - mw.s(16);
    const bool system_rows_layout =
        mw.hit_test(rect_center(mw.rc_update_button_)) == MainWindow::ID_UPDATE_ACTION &&
        mw.hit_test(rect_center(mw.rc_sensor_action_)) != MainWindow::ID_SENSOR_ACTION &&
        mw.rc_update_button_.right == inner_right &&
        mw.rc_update_row_.bottom <= mw.rc_sensor_row_.top &&
        mw.rc_sensor_row_.bottom < mw.rc_options_.bottom;
    ctx.check(system_rows_layout, "system-rows-hit-map");
    app.sensor_status_text_ = L"Not installed";
    app.sensor_status_kind_ = 1;
    app.sensor_action_label_ = L"Install";
    app.sensor_action_enabled_ = true;
    const bool sensor_hit =
        mw.hit_test(rect_center(mw.rc_sensor_action_)) == MainWindow::ID_SENSOR_ACTION;
    const bool update_action_hit =
        mw.hit_test(rect_center(mw.rc_update_button_)) == MainWindow::ID_UPDATE_ACTION;
    const bool actions_stacked =
        mw.rc_update_button_.right == inner_right &&
        mw.rc_sensor_action_.right == inner_right &&
        mw.rc_update_button_.bottom <= mw.rc_sensor_action_.top;
    main_click_rect(mw, mw.rc_sensor_action_);
    ctx.check(sensor_hit && update_action_hit && actions_stacked && !app.quitting_,
              "sensor-action-enabled-dev-noop");
    main_click_rect(mw, mw.rc_update_button_);
    ctx.check(app.update_state().status.find(L"DEV") != std::wstring::npos &&
                  !app.update_busy(),
              "update-check-dev-wall");
    app.update_state_ = UpdateUiState{};
    app.update_state_.phase = UpdatePhase::Available;
    app.update_state_.available_version = L"1.99.0";
    app.update_state_.status = L"1.99.0 available";
    app.update_asset_name_ = L"LightAPM-v1.99.0-Setup-win64.exe";
    app.update_asset_url_ = L"https://github.com/LightSuite/LightAPM/releases/download/v1.99.0/LightAPM-v1.99.0-Setup-win64.exe";
    const bool update_can_install = app.update_can_install();
    const bool update_install_hit =
        mw.hit_test(rect_center(mw.rc_update_button_)) == MainWindow::ID_UPDATE_ACTION;
    ctx.check(update_can_install && update_install_hit, "update-available-primary");
    main_click_rect(mw, mw.rc_update_button_);
    const bool update_dev_wall = app.update_state().status.find(L"DEV") != std::wstring::npos &&
                                 !app.update_busy();
    app.update_state_.phase = UpdatePhase::Downloading;
    app.update_state_.progress = 42;
    app.update_state_.status = L"Downloading update... 42%";
    const bool update_busy_disabled =
        app.update_busy() &&
        mw.hit_test(rect_center(mw.rc_update_button_)) == MainWindow::ID_NONE &&
        mw.hit_test(rect_center(mw.rc_sensor_action_)) == MainWindow::ID_SENSOR_ACTION;
    ctx.check(update_can_install && update_install_hit && update_dev_wall &&
                  update_busy_disabled,
              "update-install-dev-wall-progress");

    // Right-click on the main window: no handler, no state change.
    const AppSettings before_rc = app.settings();
    mw.handle(WM_RBUTTONUP, 0, lparam_pt(rect_center(mw.rc_toggle_[0])));
    ctx.check(app.settings().overlay_opacity == before_rc.overlay_opacity &&
                  app.settings().overlay_layout == before_rc.overlay_layout,
              "right-click-main-noop");

    // Overlay Reset restores the default layout (FPS off at this point).
    main_click_rect(mw, mw.rc_overlay_reset_);
    ctx.check(app.settings().overlay_layout == overlay_layout_default(),
              "overlay-reset-default");

    // Clear: in-memory only. After clearing, the hit goes inert (disabled).
    main_click_rect(mw, mw.rc_clear_);
    const bool cleared_now = app.history().empty();
    const bool clear_inert =
        mw.hit_test(rect_center(mw.rc_clear_)) == MainWindow::ID_NONE;
    main_click_rect(mw, mw.rc_clear_);
    ctx.check(cleared_now && clear_inert && app.history().empty() &&
                  mw.pressed_id_ == MainWindow::ID_NONE,
              "clear-then-disabled-inert");

    mw.destroy_fonts();
    mw.canvas_.discard();
    return ctx.failures;
}

int ux_jump(FlowCtx& ctx)
{
    App app;
    reset_fake_app(app, ctx.dark != 0);
    fill_active(app, false, false);
    app.last_tick_wall_ms_ = wall_now_ms(); // else the first tick sees a huge delta
    MainWindow& mw = app.main_window_;
    Overlay& ov = app.overlay_;
    ctx.painter = [&](const std::string& l) { return paint_main_png(ctx, mw, l); };
    if (!ctx.check(setup_main_window(ctx, app), "create-hidden-main"))
        return ctx.failures;
    int tray_refreshs = 0;

    main_click_rect(mw, mw.rc_overlay_);
    TrayPanelState snap1 = app.tray_panel_state();
    ctx.check(!app.settings().overlay_visible && !snap1.overlay_visible &&
                  !mw.current_draw_state().overlay_visible,
              "main-hide-reflected-in-tray-state");

    auto rig = make_tray_rig(ctx, app_callbacks(app, &tray_refreshs));
    PanelState* tray = rig ? &rig->st : nullptr;
    auto main_painter = [&](const std::string& l) { return paint_main_png(ctx, mw, l); };
    auto tray_painter = [&](const std::string& l) { return paint_tray_png(ctx, tray, l); };
    auto overlay_painter = [&](const std::string& l) {
        return paint_overlay_png(ctx, ov, l);
    };

    ctx.painter = tray_painter;
    ctx.check(rig != nullptr, "open-tray");
    if (!rig)
        return ctx.failures;
    PanelState& st = rig->st;
    ctx.check(!st.snap.overlay_visible, "tray-opens-hidden");

    // DEV wall: tray panel overlay toggle cannot show the overlay either.
    tray_click(*rig, rect_center(st.rc_overlay_row));
    ctx.check(!app.settings().overlay_visible && !st.snap.overlay_visible &&
                  !app.tray_panel_state().overlay_visible,
              "tray-toggle-blocked-in-dev");
    ctx.painter = main_painter;
    ctx.check(!mw.current_draw_state().overlay_visible, "main-after-tray-blocked-in-dev");

    // Pause via the in-process hotkey handler (no global hotkey involved):
    // every surface must report the same paused state.
    ctx.painter = tray_painter;
    app.on_hotkey(HOTKEY_PAUSE);
    refresh_snapshot(st);
    const TrayPanelState paused_snap = app.tray_panel_state();
    ctx.check(app.paused() && st.snap.chip_kind == 2 && st.snap.chip_label == L"Paused" &&
                  paused_snap.chip_label == L"Paused",
              "paused-in-tray");
    ctx.painter = main_painter;
    ctx.check(mw.current_draw_state().paused, "paused-in-main");
    ctx.painter = overlay_painter;
    app.hardware_ = HardwareReading{};
    app.fps_available_ = false;
    ctx.check(app.paused_ && overlay_layout_has_enabled(app.settings().overlay_layout),
              "overlay-paused-render");
    ctx.check(ov.last_paused_, "overlay-cache-paused");

    ctx.painter = tray_painter;
    app.on_hotkey(HOTKEY_PAUSE);
    refresh_snapshot(st);
    ctx.check(!app.paused() && st.snap.chip_kind == 1 && st.snap.chip_label == L"Active",
              "resumed-everywhere");

    tray_refreshs = 0;
    tray_click(*rig, rect_center(st.rc_rows[0]));
    ctx.check(tray_refreshs == 1, "tray-refresh-callback");

    // Real reset through the tray confirm: main state follows.
    tray_click(*rig, rect_center(st.rc_reset));
    const bool confirming = st.confirm_reset && app.session_active();
    tray_click(*rig, rect_center(st.rc_confirm_yes));
    ctx.painter = main_painter;
    ctx.check(confirming && !app.session_active() &&
                  !mw.current_draw_state().session_active &&
                  !app.tray_panel_state().can_reset,
              "tray-confirm-yes-real-reset");

    // Settings toggled in main are still what the tray snapshot reports.
    main_click_rect(mw, mw.rc_overlay_);
    ctx.check(!app.settings().overlay_visible &&
                  !app.tray_panel_state().overlay_visible,
              "main-toggle-after-tray-reset");

    ctx.painter = tray_painter;
    SendMessageW(st.hwnd, WM_KEYDOWN, VK_ESCAPE, 0);
    ux_pump();
    ctx.check(st.done, "esc-closes-after-jump");
    mw.destroy_fonts();
    mw.canvas_.discard();
    return ctx.failures;
}

int ux_overlay(FlowCtx& ctx)
{
    App app;
    reset_fake_app(app, ctx.dark != 0);
    fill_active(app, false, false);
    app.settings_.overlay_opacity = 100;
    app.settings_.overlay_scale = 100;
    Overlay& ov = app.overlay_;
    ov.app_ = &app;
    ov.dpi_ = ctx.dpi;
    ov.hwnd_ = nullptr;
    ctx.painter = [&](const std::string& l) { return paint_overlay_png(ctx, ov, l); };

    ctx.check(overlay_layout_has_enabled(app.settings().overlay_layout) &&
                  !app.settings().overlay_box,
              "bar-default");
    for (int i = 0; i < kOverlayItemCount; ++i)
        overlay_layout_set_enabled(app.settings_.overlay_layout, static_cast<OverlayItem>(i),
                                   true);
    app.fps_available_ = true;
    app.fps_ = 144;
    app.stats_.current_apm = 8888;
    app.stats_.keys_in_window = 8888;
    app.stats_.clicks_in_window = 8888;
    app.hardware_.cpu_usage_percent = 100;
    app.hardware_.gpu_usage_percent = 100;
    app.hardware_.ram_usage_percent = 100;
    app.hardware_.vram_usage_percent = 100;
    app.hardware_.cpu_temp_deci_c = 1000;
    app.hardware_.gpu_temp_deci_c = 1000;
    ctx.check(overlay_item_enabled(app.settings().overlay_layout, OverlayItem::Fps) &&
                  overlay_item_enabled(app.settings().overlay_layout, OverlayItem::Clicks) &&
                  app.fps() == 144 && app.stats().current_apm == 8888,
              "bar-all-items-extreme");

    app.settings_.overlay_box = true;
    app.settings_.overlay_anchor = kOverlayAnchorBottomRight;
    ctx.check(app.settings().overlay_box &&
                  overlay_layout_has_enabled(app.settings().overlay_layout),
              "box-all-items");
    app.settings_.overlay_scale = kOverlayScaleMax;
    ctx.check(app.settings().overlay_scale == kOverlayScaleMax, "box-scale-max");
    app.settings_.overlay_scale = kOverlayScaleMin;
    ctx.check(app.settings().overlay_scale == kOverlayScaleMin, "box-scale-min");
    app.settings_.overlay_opacity = kOverlayOpacityMin;
    ctx.check(app.settings().overlay_opacity == kOverlayOpacityMin, "box-opacity-min");

    app.paused_ = true;
    app.hardware_ = HardwareReading{};
    app.fps_available_ = false;
    app.stats_.current_apm = 0;
    ctx.check(app.paused() && !app.fps_available(), "box-paused-unavailable");
    ctx.check(ov.last_paused_, "overlay-cache-paused");

    // Resume, single-item bar, then reorder two items.
    reset_fake_app(app, ctx.dark != 0);
    app.overlay_.app_ = &app;
    app.overlay_.dpi_ = ctx.dpi;
    fill_active(app, false, false);
    app.settings_.overlay_opacity = 100;
    app.settings_.overlay_scale = 100;
    for (int i = 0; i < kOverlayItemCount; ++i)
        overlay_layout_set_enabled(app.settings_.overlay_layout, static_cast<OverlayItem>(i),
                                   false);
    overlay_layout_set_enabled(app.settings_.overlay_layout, OverlayItem::Apm, true);
    ctx.check(!app.settings().overlay_box &&
                  overlay_item_enabled(app.settings().overlay_layout, OverlayItem::Apm),
              "bar-single-item");
    overlay_layout_set_enabled(app.settings_.overlay_layout, OverlayItem::CpuUsage, true);
    app.move_overlay_item(OverlayItem::Apm, 1);
    ctx.check(app.settings().overlay_layout.order[0] == OverlayItem::CpuUsage &&
                  app.settings().overlay_layout.order[1] == OverlayItem::Apm,
              "bar-reordered-two-items");
    return ctx.failures;
}

int ux_edge(FlowCtx& ctx)
{
    App app;
    reset_fake_app(app, ctx.dark != 0);
    app.last_tick_wall_ms_ = wall_now_ms();
    MainWindow& mw = app.main_window_;
    auto main_painter = [&](const std::string& l) { return paint_main_png(ctx, mw, l); };
    ctx.painter = main_painter;
    if (!ctx.check(setup_main_window(ctx, app), "create-hidden-empty-main"))
        return ctx.failures;

    ctx.check(mw.current_draw_state().apm == 0 && app.samples().empty() &&
                  app.history().empty(),
              "empty-state-zero");
    ctx.check(mw.hit_test(rect_center(mw.rc_clear_)) == MainWindow::ID_NONE &&
                  mw.hit_test(rect_center(mw.rc_toggle_[0])) ==
                      MainWindow::ID_CHECK_KEYBOARD &&
                  mw.hit_test(rect_center(mw.rc_overlay_)) == MainWindow::ID_OVERLAY,
              "empty-hit-map");
    main_click_rect(mw, mw.rc_clear_);
    ctx.check(app.history().empty() && mw.pressed_id_ == MainWindow::ID_NONE,
              "empty-clear-inert");
    mw.handle(WM_HOTKEY, HOTKEY_PAUSE, 0);
    ctx.check(app.paused() && !app.session_active(), "empty-pause");
    mw.handle(WM_HOTKEY, HOTKEY_PAUSE, 0);
    ctx.check(!app.paused(), "empty-resume");
    mw.handle(WM_HOTKEY, HOTKEY_RESET, 0);
    ctx.check(!app.session_active() && app.history().empty(), "empty-reset-noop");
    app.elevated_ = false;
    main_click_rect(mw, mw.rc_admin_);
    ctx.check(!app.quitting_ && !app.elevated_ && mw.hwnd() != nullptr,
              "empty-admin-noop-in-dev");

    // All overlay items disabled -> no overlay segment has content to show.
    for (int i = 0; i < kOverlayItemCount; ++i)
        overlay_layout_set_enabled(app.settings_.overlay_layout, static_cast<OverlayItem>(i),
                                   false);
    ctx.check(!overlay_layout_has_enabled(app.settings().overlay_layout),
              "all-items-disabled");
    main_click_rect(mw, mw.rc_overlay_reset_);
    ctx.check(app.settings().overlay_layout == overlay_layout_default(),
              "reset-restores-items");

    // DEV wall: every overlay show path (button, hotkey, direct state, overlay
    // apply_state) keeps the overlay hidden in the sandbox.
    app.settings_.overlay_visible = false;
    main_click_rect(mw, mw.rc_overlay_);
    const bool show_btn_blocked =
        !app.settings().overlay_visible && !app.overlay_visible() &&
        !app.tray_panel_state().overlay_visible;
    app.on_hotkey(HOTKEY_TOGGLE_OVERLAY);
    const bool hotkey_blocked = !app.settings().overlay_visible && !app.overlay_visible();
    Overlay& ov = app.overlay_;
    ov.create(&app, GetModuleHandleW(nullptr));
    const bool overlay_created = ov.hwnd_ != nullptr;
    app.settings_.overlay_visible = true;
    ov.apply_state();
    const bool window_hidden = !overlay_created || !IsWindowVisible(ov.hwnd_);
    const bool refresh_blocked = !app.overlay_visible();
    ov.destroy();
    app.settings_.overlay_visible = false;
    ctx.check(show_btn_blocked && hotkey_blocked && window_hidden && refresh_blocked,
              "overlay-hidden-in-dev");

    // Extreme values / settings in the main window.
    reset_fake_app(app, ctx.dark != 0);
    fill_active(app, true, true);
    app.paused_ = true;
    app.stats_.current_apm = 12345;
    app.stats_.keys_in_window = 19999;
    app.stats_.clicks_in_window = 19999;
    app.stats_.peak_apm = 54321;
    app.stats_.total_keys = 987654321;
    app.stats_.total_clicks = 123456789;
    app.stats_.elapsed_ms = 90061000;
    for (int& v : app.engine_.samples_)
        v = 4000 + (v % 1500);
    app.hardware_.cpu_temp_deci_c = 1000;
    app.hardware_.gpu_temp_deci_c = 255;
    app.settings_.overlay_box = true;
    app.settings_.overlay_click_through = true;
    app.settings_.overlay_anchor = kOverlayAnchorFree;
    app.settings_.overlay_opacity = kOverlayOpacityMin;
    app.settings_.overlay_scale = kOverlayScaleMax;
    app.settings_.session_idle_seconds = kSessionIdleSecondsMax;
    app.startup_cache_ = true;
    app.startup_cache_valid_ = true;
    app.startup_cache_tick_ = GetTickCount64();
    app.last_tick_wall_ms_ = wall_now_ms();
    ctx.check(app.stats().current_apm == 12345 &&
                  app.settings().overlay_scale == kOverlayScaleMax &&
                  app.settings().session_idle_seconds == kSessionIdleSecondsMax &&
                  app.hardware().cpu_temp_deci_c == 1000,
              "extreme-main-state");
    ctx.check(mw.hit_test(rect_center(mw.rc_toggle_[3])) == MainWindow::ID_CHECK_STARTUP &&
                  mw.hit_test(rect_center(mw.rc_shortcut_toggle_[0])) ==
                      MainWindow::ID_SHORTCUT_DESKTOP &&
                  mw.hit_test(rect_center(mw.rc_shortcut_toggle_[1])) ==
                      MainWindow::ID_SHORTCUT_STARTMENU &&
                  mw.hit_test(rect_center(mw.rc_about_link_)) == MainWindow::ID_ABOUT_LINK &&
                  mw.hit_test(rect_center(mw.rc_overlay_)) == MainWindow::ID_OVERLAY,
              "extreme-main-hit-map");

    // Empty tray panel snapshot: idle, no reset, no scroll.
    PanelState* active = nullptr;
    auto tray_painter = [&](const std::string& l) {
        return paint_tray_png(ctx, active, l);
    };
    ctx.painter = tray_painter;
    {
        TrayFake idle;
        idle.snap.chip_kind = 0;
        idle.snap.chip_label = L"Idle";
        idle.snap.session_time = L"0:00:00";
        idle.snap.sensor_text = L"Not supported";
        idle.snap.sensor_kind = 0;
        auto rigEmpty = make_tray_rig(ctx, fake_callbacks(idle));
        active = rigEmpty ? &rigEmpty->st : nullptr;
        ctx.check(rigEmpty && !rigEmpty->st.snap.can_reset, "empty-tray-idle");
        if (rigEmpty) {
            PanelState& s0 = rigEmpty->st;
            tray_click(*rigEmpty, rect_center(s0.rc_reset));
            ctx.check(idle.resets == 0 && !s0.confirm_reset, "empty-tray-reset-inert");
            tray_wheel(*rigEmpty, -WHEEL_DELTA, POINT{ s0.width / 2, s0.height / 2 });
            ctx.check(s0.scroll_y == 0, "empty-tray-wheel-noop");
            SendMessageW(s0.hwnd, WM_KEYDOWN, VK_ESCAPE, 0);
            ux_pump();
            ctx.check(s0.done, "empty-tray-esc-closes");
        }
    }

    // Extreme tray snapshot: huge numbers, long sensor text, install pill,
    // confirm reset, elevated admin status, short-height scroll clamp.
    {
        TrayFake extreme;
        TrayPanelState& s = extreme.snap;
        s.apm = 12345;
        s.session_active = true;
        s.chip_kind = 1;
        s.chip_label = L"Active";
        s.session_time = L"25:01:01";
        s.keys = 987654321;
        s.clicks = 123456789;
        s.cpu_temp_available = true;
        s.cpu_temp_deci_c = 1000;
        s.gpu_temp_available = false;
        s.overlay_visible = true;
        s.can_reset = true;
        s.sensor_text = L"A very long CPU sensor status text that exceeds the row";
        s.sensor_kind = 2;
        s.sensor_installable = true;
        auto rigX = make_tray_rig(ctx, fake_callbacks(extreme));
        active = rigX ? &rigX->st : nullptr;
        ctx.check(rigX != nullptr, "extreme-tray-open");
        if (rigX) {
            PanelState& sx = rigX->st;
            tray_click(*rigX, rect_center(sx.rc_sensor_install));
            ctx.check(extreme.installs == 1 && !sx.done, "extreme-tray-install-pill");
            tray_click(*rigX, rect_center(sx.rc_reset));
            ctx.check(sx.confirm_reset, "extreme-tray-reset-confirm");
            tray_click(*rigX, rect_center(sx.rc_confirm_yes));
            ctx.check(extreme.resets == 1 && !sx.confirm_reset && !sx.snap.can_reset,
                      "extreme-tray-confirm-yes");
            SendMessageW(sx.hwnd, WM_KEYDOWN, VK_ESCAPE, 0);
            ux_pump();
            ctx.check(sx.done, "extreme-tray-esc-closes");
        }
    }
    {
        TrayFake elev = pilot_fake();
        elev.snap.elevated = true;
        elev.snap.apm = 99999;
        auto rigE = make_tray_rig(ctx, fake_callbacks(elev));
        active = rigE ? &rigE->st : nullptr;
        ctx.check(rigE != nullptr, "extreme-elevated-open");
        if (rigE) {
            PanelState& se = rigE->st;
            tray_click(*rigE, rect_center(se.rc_rows[1]));
            ctx.check(elev.admins == 0 && !se.done && se.chosen == TrayPanelRow::None,
                      "extreme-elevated-admin-inert");
            SendMessageW(se.hwnd, WM_KEYDOWN, VK_ESCAPE, 0);
            ux_pump();
            ctx.check(se.done, "extreme-elevated-esc-closes");
        }
    }
    {
        TrayFake sc = pilot_fake();
        auto rigS = make_tray_rig(ctx, fake_callbacks(sc));
        active = rigS ? &rigS->st : nullptr;
        ctx.check(rigS != nullptr, "short-tray-open");
        if (rigS) {
            PanelState& ss = rigS->st;
            ss.height = MulDiv(200, ctx.dpi, 96);
            ss.scroll_max = std::max(0, ss.content_h - ss.height);
            ss.scroll_y = 0;
            const POINT mid{ ss.width / 2, ss.height / 2 };
            tray_wheel(*rigS, -WHEEL_DELTA, mid);
            const bool stepped = ss.scroll_y == ss.s(48) && ss.scroll_max > 0 &&
                                 ss.scroll_y <= ss.scroll_max;
            SendMessageW(ss.hwnd, WM_KEYDOWN, VK_NEXT, 0);
            ctx.check(stepped && ss.scroll_y == ss.scroll_max, "short-tray-wheel-clamp");
            SendMessageW(ss.hwnd, WM_KEYDOWN, VK_ESCAPE, 0);
            ux_pump();
            ctx.check(ss.done, "short-tray-esc-closes");
        }
    }

    mw.destroy_fonts();
    mw.canvas_.discard();
    return ctx.failures;
}

int run_flow_one(const std::wstring& out_dir, const wchar_t* flow, int dark, int dpi)
{
    apm_set_dev_mode(true); // sandbox identity before any App/harness work
    Gdiplus::GdiplusStartupInput gp_input;
    ULONG_PTR gp_token = 0;
    if (Gdiplus::GdiplusStartup(&gp_token, &gp_input, nullptr) != Gdiplus::Ok)
        return 1;
    if (!text_init()) {
        std::printf("UX_FAIL text_init\n");
        Gdiplus::GdiplusShutdown(gp_token);
        return 1;
    }
    FlowCtx ctx;
    ctx.dir = out_dir;
    ctx.flow = flow;
    ctx.dark = dark;
    ctx.dpi = dpi;
    ctx.theme = make_fake_theme(dark != 0);
    if (!probe_text_renders(dpi, ctx.theme)) {
        std::printf("UX_FAIL text probe\n");
        text_shutdown();
        Gdiplus::GdiplusShutdown(gp_token);
        return 1;
    }
    int failures = 1;
    if (wcscmp(flow, L"tray") == 0)
        failures = ux_tray(ctx);
    else if (wcscmp(flow, L"main") == 0)
        failures = ux_main(ctx);
    else if (wcscmp(flow, L"jump") == 0)
        failures = ux_jump(ctx);
    else if (wcscmp(flow, L"overlay") == 0)
        failures = ux_overlay(ctx);
    else if (wcscmp(flow, L"edge") == 0)
        failures = ux_edge(ctx);
    else
        std::printf("UX_FAIL unknown flow %ls\n", flow);
    std::printf("UX_DONE flow=%ls dark=%d dpi=%d steps=%d pngs=%d failures=%d\n", flow, dark,
                dpi, ctx.step, ctx.pngs, failures);
    text_shutdown();
    Gdiplus::GdiplusShutdown(gp_token);
    return failures == 0 ? 0 : 1;
}

int spawn_flow(const wchar_t* flow, int dark, int dpi, const std::wstring& out_dir)
{
    wchar_t exe[MAX_PATH];
    if (!GetModuleFileNameW(nullptr, exe, MAX_PATH))
        return 1;
    std::wstring cmd = quoted(exe) + L" --flow-one " + quoted(out_dir) + L" " + flow +
                       L" " + std::to_wstring(dark) + L" " + std::to_wstring(dpi);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si,
                        &pi)) {
        std::printf("UX_FAIL spawn flow=%ls err=%lu\n", flow, GetLastError());
        return 1;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0 ? 0 : 1;
}

int run_flows_all(const std::wstring& out_dir, const wchar_t* only_flow, bool full)
{
    std::error_code ec;
    std::filesystem::create_directories(out_dir, ec);
    struct Variant {
        int dark;
        int dpi;
        bool all_flows;
    };
    // Default = light-96 only (fast gate); `all` = light/dark x 96/144.
    const Variant single = { 0, 96, true };
    const Variant allv[] = { { 0, 96, true }, { 1, 96, true }, { 0, 144, true } };
    std::vector<Variant> variants;
    if (full) variants.assign(allv, allv + 3); else variants.push_back(single);
    const wchar_t* flows[] = { L"tray", L"main", L"jump", L"overlay", L"edge" };
    int failures = 0;
    int ran = 0;
    for (const Variant& v : variants) {
        for (const wchar_t* flow : flows) {
            if (only_flow && wcscmp(flow, only_flow) != 0)
                continue;
            if (!v.all_flows && wcscmp(flow, L"jump") == 0)
                continue;
            ++ran;
            if (spawn_flow(flow, v.dark, v.dpi, out_dir) != 0)
                ++failures;
        }
    }
    std::printf("UX_ALL_DONE ran=%d failures=%d\n", ran, failures);
    return failures == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    auto wide = [](const char* s) {
        std::wstring r;
        for (const char* p = s; *p; ++p)
            r.push_back(static_cast<wchar_t>(*p));
        return r;
    };
    if (argc >= 2 && std::string(argv[1]) == "--render-one") {
        if (argc < 7)
            return 1;
        const std::wstring dir = wide(argv[2]);
        const std::wstring screen = wide(argv[3]);
        const std::wstring name = wide(argv[4]);
        return run_one(dir, screen.c_str(), name.c_str(), std::atoi(argv[5]),
                       std::atoi(argv[6]));
    }
    if (argc >= 3 && std::string(argv[1]) == "--render") {
        const std::wstring dir = wide(argv[2]);
        std::wstring only = argc >= 4 ? wide(argv[3]) : std::wstring();
        bool full = false;
        if (only == L"all") { only.clear(); full = true; }
        return run_all(dir, only.empty() ? nullptr : only.c_str(), full);
    }
    if (argc >= 6 && (std::string(argv[1]) == "--flow-one" ||
                      std::string(argv[1]) == "--ux-one")) {
        const std::wstring dir = wide(argv[2]);
        const std::wstring flow = wide(argv[3]);
        return run_flow_one(dir, flow.c_str(), std::atoi(argv[4]), std::atoi(argv[5]));
    }
    if (argc >= 3 && (std::string(argv[1]) == "--flows" ||
                      std::string(argv[1]) == "--ux")) {
        const std::wstring dir = wide(argv[2]);
        std::wstring only = argc >= 4 ? wide(argv[3]) : std::wstring();
        bool full = false;
        if (only == L"all") { only.clear(); full = true; }
        return run_flows_all(dir, only.empty() ? nullptr : only.c_str(), full);
    }
    std::printf("usage: test_render.exe --render <out_dir> [screen] | "
                "--flows <out_dir> [flow] (alias: --ux)\n");
    return 1;
}
