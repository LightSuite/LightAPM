#pragma once

#include <functional>
#include <string>

// WinHTTP + BCrypt + elevated setup/portable install helpers for the in-app
// updater. Every network/install entry point is blocked in DEV mode.
struct UpdateCallbacks {
    // percent is 0..100 or -1 when the total size is unknown.
    std::function<void(const std::wstring& status, int percent)> progress;
    std::function<bool()> canceled;
};

std::wstring updater_downloads_dir();
std::wstring updater_local_programs_dir();

bool updater_http_get_text(const std::wstring& url, std::string& out, std::wstring& error);
bool updater_http_download_file(const std::wstring& url, const std::wstring& path,
                                const UpdateCallbacks& callbacks, std::wstring& error,
                                bool& was_canceled);
bool updater_sha256_file(const std::wstring& path, std::string& hex_lower,
                         std::wstring& error);
bool updater_fetch_latest_release_json(std::string& out, std::wstring& error);

struct UpdateLaunchResult {
    bool ok = false;
    bool canceled = false;
    bool quit_after = false;
    std::wstring message;
};

// Runs the SHA-256-verified setup elevated unattended. When runas is false
// the child inherits this (already elevated) process token with no UAC
// prompt; the setup self-elevates only when run unelevated.
UpdateLaunchResult updater_start_setup(const std::wstring& setup_path, unsigned long wait_pid,
                                       bool runas);
// Extracts an already SHA-256-verified portable zip under
// %LOCALAPPDATA%\Programs\LightAPM and starts the new copy after exit.
UpdateLaunchResult updater_install_portable_zip(const std::wstring& zip_path,
                                                const std::wstring& asset_name);
