#pragma once

#include <cstdint>
#include <string>

// DEV sandbox identity (mirrors LightMusic lm_*): set once in wWinMain
// before any data path/identity lookup from --dev or a *-DEV.exe name.
void apm_set_dev_mode(bool dev);
bool apm_dev_mode();
const wchar_t* apm_data_folder_name();

// Pure identity selection (unit-testable; no Win32 calls): prod values are
// unchanged, DEV values swap leaf names so a sandbox instance can never
// collide with the installed app.
bool apm_path_is_dev_executable(const std::wstring& path);
bool apm_path_is_dev_data_dir(const std::wstring& dir);
const wchar_t* apm_mutex_name();
const wchar_t* apm_app_user_model_id();
const wchar_t* apm_main_window_class();
const wchar_t* apm_overlay_window_class();
const wchar_t* apm_tray_panel_class();
const wchar_t* apm_show_main_message_name();
const wchar_t* apm_quit_message_name();
const wchar_t* apm_overlay_window_title();
const wchar_t* apm_tray_panel_window_title();
std::wstring apm_main_window_title();
std::wstring apm_tray_tip();

// Monotonic millisecond clock backed by QueryPerformanceCounter.
int64_t wall_now_ms();

// Unix epoch seconds (wall clock, for session timestamps only).
int64_t unix_now_s();

// UTF-8 basename of the foreground process image, or empty when unavailable
// (no foreground window, LightAPM itself, or access denied).
std::string foreground_app_name();
