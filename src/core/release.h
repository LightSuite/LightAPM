#pragma once

#include <string>
#include <vector>

// Pure, Win32-free release metadata logic: version comparison, GitHub
// "latest release" JSON parsing, install-asset selection and SHA-256 sidecar
// parsing. Shared by the in-app updater and the pure tests.
struct AppVersion {
    int major = 0;
    int minor = 0;
    int patch = 0;
};

bool parse_version(const std::wstring& text, AppVersion& out);
int compare_versions(const AppVersion& a, const AppVersion& b);
std::wstring format_version(const AppVersion& v);
// True when release is newer than current.
bool release_is_newer(const AppVersion& release, const AppVersion& current);

struct ReleaseAsset {
    std::wstring name;
    std::wstring url;
    long long size = 0;
};

struct ReleaseInfo {
    std::wstring tag;
    AppVersion version;
    std::vector<ReleaseAsset> assets;
    bool valid = false;
};

// Parses tag_name and the assets array (name, browser_download_url, size)
// from GitHub's releases/latest response.
ReleaseInfo parse_release_json(const std::string& utf8);

bool is_checksum_asset(const std::wstring& name);
bool is_zip_asset(const std::wstring& name);
bool is_exe_asset(const std::wstring& name);
// Prefers a setup executable (*setup*.exe, excluding sidecars); falls back to
// a win64 zip, then any installable asset. Returns nullptr when none exists.
const ReleaseAsset* pick_install_asset(const ReleaseInfo& release);

// Parses the lowercase hex digest at the start of a .sha256 sidecar text.
bool parse_sha256_sidecar(const std::string& text, std::string& out);
