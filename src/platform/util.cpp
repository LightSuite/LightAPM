#include "util.h"

#include <algorithm>
#include <ctime>

#include "app_version.h"

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace {
bool g_dev_mode = false;
} // namespace

void apm_set_dev_mode(bool dev)
{
    g_dev_mode = dev;
}

bool apm_dev_mode()
{
    return g_dev_mode;
}

const wchar_t* apm_data_folder_name()
{
    return g_dev_mode ? L"LightAPM-DEV" : L"LightAPM";
}

bool apm_path_is_dev_executable(const std::wstring& path)
{
    const size_t slash = path.find_last_of(L"\\/");
    std::wstring name = slash == std::wstring::npos ? path : path.substr(slash + 1);
    for (wchar_t& c : name) {
        if (c >= L'a' && c <= L'z')
            c = static_cast<wchar_t>(c - L'a' + L'A');
    }
    return name.find(L"-DEV.") != std::wstring::npos;
}

bool apm_path_is_dev_data_dir(const std::wstring& dir)
{
    const std::wstring leaf = L"\\LightAPM-DEV";
    return dir.size() > leaf.size() &&
           dir.compare(dir.size() - leaf.size(), leaf.size(), leaf) == 0;
}

const wchar_t* apm_mutex_name()
{
    return g_dev_mode ? L"Local\\LightAPM-DEV.SingleInstance"
                      : L"Local\\LightAPM.SingleInstance";
}

const wchar_t* apm_app_user_model_id()
{
    return g_dev_mode ? L"LightSuite.LightAPM-DEV" : L"LightSuite.LightAPM";
}

const wchar_t* apm_main_window_class()
{
    return g_dev_mode ? L"LightAPM-DEV.MainWindow" : L"LightAPM.MainWindow";
}

const wchar_t* apm_overlay_window_class()
{
    return g_dev_mode ? L"LightAPM-DEV.Overlay" : L"LightAPM.Overlay";
}

const wchar_t* apm_tray_panel_class()
{
    return g_dev_mode ? L"LightAPM-DEV.TrayPanel" : L"LightAPM.TrayPanel";
}

const wchar_t* apm_show_main_message_name()
{
    return g_dev_mode ? L"LightAPM-DEV.ShowMain" : L"LightAPM.ShowMain";
}

const wchar_t* apm_quit_message_name()
{
    return g_dev_mode ? L"LightAPM-DEV.Quit" : L"LightAPM.Quit";
}

const wchar_t* apm_overlay_window_title()
{
    return g_dev_mode ? L"LightAPM Overlay (DEV)" : L"LightAPM Overlay";
}

const wchar_t* apm_tray_panel_window_title()
{
    return g_dev_mode ? L"LightAPM (DEV)" : L"LightAPM";
}

std::wstring apm_main_window_title()
{
    return g_dev_mode ? L"LightAPM v" LIGHTAPM_VERSION_WIDE L" (DEV)"
                      : L"LightAPM v" LIGHTAPM_VERSION_WIDE;
}

std::wstring apm_tray_tip()
{
    return g_dev_mode ? L"LightAPM v" LIGHTAPM_VERSION_WIDE L" (DEV)" : L"LightAPM";
}

int64_t wall_now_ms()
{
    static const int64_t freq = [] {
        LARGE_INTEGER value{};
        QueryPerformanceFrequency(&value);
        return static_cast<int64_t>(value.QuadPart);
    }();
    if (freq <= 0)
        return static_cast<int64_t>(GetTickCount64());

    LARGE_INTEGER counter{};
    QueryPerformanceCounter(&counter);
    const int64_t ticks = static_cast<int64_t>(counter.QuadPart);
    return (ticks / freq) * 1000 + ((ticks % freq) * 1000) / freq;
}

int64_t unix_now_s()
{
    return static_cast<int64_t>(std::time(nullptr));
}

std::string foreground_app_name()
{
    HWND foreground = GetForegroundWindow();
    if (!foreground)
        return std::string();

    DWORD pid = 0;
    GetWindowThreadProcessId(foreground, &pid);
    if (pid == 0 || pid == GetCurrentProcessId())
        return std::string();

    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process)
        return std::string();

    std::string result;
    std::wstring buffer(1024, L'\0');
    for (;;) {
        DWORD size = static_cast<DWORD>(buffer.size());
        if (!QueryFullProcessImageNameW(process, 0, &buffer[0], &size)) {
            if (GetLastError() == ERROR_INSUFFICIENT_BUFFER && buffer.size() < 32768) {
                buffer.resize(std::min<size_t>(buffer.size() * 2, 32768));
                continue;
            }
            break;
        }
        if (size == 0)
            break;
        const wchar_t* base = buffer.data();
        size_t base_length = size;
        for (size_t i = size; i > 0; --i) {
            if (buffer[i - 1] == L'\\' || buffer[i - 1] == L'/') {
                base = buffer.data() + i;
                base_length = size - i;
                break;
            }
        }
        if (base_length > 0) {
            const int bytes = WideCharToMultiByte(CP_UTF8, 0, base,
                                                  static_cast<int>(base_length),
                                                  nullptr, 0, nullptr, nullptr);
            if (bytes > 0) {
                result.resize(static_cast<size_t>(bytes));
                WideCharToMultiByte(CP_UTF8, 0, base, static_cast<int>(base_length),
                                    &result[0], bytes, nullptr, nullptr);
            }
        }
        break;
    }
    CloseHandle(process);
    return result;
}
