#include <cwchar>

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <objbase.h>
#include <objidl.h>
#include <gdiplus.h>

#include "app.h"
#include "dialog.h"
#include "main_window.h"
#include "pawnio_sensor.h"
#include "text.h"
#include "util.h"

namespace {

struct ComScope {
    HRESULT hr;
    ComScope()
        : hr(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))
    {
    }
    ~ComScope()
    {
        if (SUCCEEDED(hr))
            CoUninitialize();
    }
    ComScope(const ComScope&) = delete;
    ComScope& operator=(const ComScope&) = delete;
};

void enable_per_monitor_dpi()
{
    /* The embedded manifest declares PerMonitorV2 for modern Windows; this
       runtime fallback keeps older toolchains and Windows builds covered. */
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (!user32)
        return;
    using SetProcessDpiAwarenessContextFn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    auto set_context = reinterpret_cast<SetProcessDpiAwarenessContextFn>(
        reinterpret_cast<void*>(GetProcAddress(user32, "SetProcessDpiAwarenessContext")));
    if (set_context) {
        if (set_context(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))
            return;
        if (GetLastError() == ERROR_ACCESS_DENIED)
            return; // Already set by the manifest.
    }
    using SetProcessDpiAwareFn = BOOL(WINAPI*)();
    auto set_aware = reinterpret_cast<SetProcessDpiAwareFn>(
        reinterpret_cast<void*>(GetProcAddress(user32, "SetProcessDPIAware")));
    if (set_aware)
        set_aware();
}

// A renamed copy (LightAPM-DEV.exe) runs in dev mode even without --dev.
bool exe_name_is_dev()
{
    wchar_t buf[MAX_PATH * 2] = {};
    const DWORD len = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    if (len == 0)
        return false;
    return apm_path_is_dev_executable(std::wstring(buf, len));
}

bool dev_paths_resolve()
{
    wchar_t appdata[MAX_PATH] = L"";
    wchar_t localdata[MAX_PATH] = L"";
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA | CSIDL_FLAG_CREATE, nullptr, 0,
                                appdata)) ||
        FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA | CSIDL_FLAG_CREATE, nullptr, 0,
                                localdata))) {
        return false;
    }
    const std::wstring app_dir = std::wstring(appdata) + L"\\" + apm_data_folder_name();
    const std::wstring local_dir = std::wstring(localdata) + L"\\" + apm_data_folder_name();
    return apm_path_is_dev_data_dir(app_dir) && apm_path_is_dev_data_dir(local_dir);
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int)
{
    ComScope com;
    enable_per_monitor_dpi();

    bool start_minimized = false;
    bool start_silent = false;
    bool quit_requested = false;
    bool takeover = false;
    bool install_driver = false;
    bool dev_mode = exe_name_is_dev();
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        for (int i = 1; i < argc; ++i) {
            if (wcscmp(argv[i], L"--minimized") == 0 || wcscmp(argv[i], L"--tray") == 0)
                start_minimized = true;
            else if (wcscmp(argv[i], L"--silent") == 0)
                start_silent = true;
            else if (wcscmp(argv[i], L"--quit") == 0)
                quit_requested = true;
            else if (wcscmp(argv[i], L"--takeover") == 0)
                takeover = true;
            else if (wcscmp(argv[i], L"--install-driver") == 0)
                install_driver = true;
            else if (wcscmp(argv[i], L"--dev") == 0)
                dev_mode = true;
        }
        LocalFree(argv);
    }
    // Dev mode must be known before any data path, identity or window-class
    // lookup: it swaps in isolated folders/names so a DEV instance can run
    // beside the installed app without touching its data or registration.
    apm_set_dev_mode(dev_mode);

    if (dev_mode) {
        // Fail closed: a DEV instance whose isolated folders cannot be
        // resolved must abort here, never fall back to the installed app's
        // %APPDATA%/%LOCALAPPDATA% data.
        if (!dev_paths_resolve()) {
            show_dialog_alert(nullptr, L"LightAPM DEV",
                              L"LightAPM DEV could not resolve its isolated data folders. "
                              L"Aborting instead of touching the installed app's data.",
                              DialogKind::Error);
            return 1;
        }
    }

    if (install_driver) {
        // Internal helper for setup/update: installs or repairs PawnIO with the
        // calling process's elevation (no UI, no single-instance mutex).
        if (dev_mode)
            return 1;
        if (!pawnio_cpu_supported())
            return 0;
        if (pawnio_driver_ready() && pawnio_device_openable())
            return 0;
        std::wstring error;
        const bool ok = pawnio_driver_ready() ? pawnio_repair_driver(&error)
                                              : pawnio_install_driver(&error);
        return ok ? 0 : 1;
    }

    /* Stable taskbar identity so the button groups under LightAPM (and its
       installed shortcut when present) instead of a generic icon. */
    SetCurrentProcessExplicitAppUserModelID(apm_app_user_model_id());

    if (quit_requested) {
        HWND existing = FindWindowW(MainWindow::class_name(), nullptr);
        const UINT quit_message = RegisterWindowMessageW(apm_quit_message_name());
        if (existing && quit_message)
            PostMessageW(existing, quit_message, 0, 0);
        return 0;
    }

    /* "--takeover" is used when relaunching elevated for the FPS counter: the
       old instance quits right after launching us, so wait briefly for it to
       release the single-instance mutex instead of exiting. */
    HANDLE mutex = nullptr;
    bool already_running = false;
    const int mutex_attempts = takeover ? 100 : 1;
    for (int attempt = 0; attempt < mutex_attempts; ++attempt) {
        mutex = CreateMutexW(nullptr, TRUE, apm_mutex_name());
        if (dev_mode && !mutex) {
            show_dialog_alert(nullptr, L"LightAPM DEV",
                              L"LightAPM DEV could not create its single-instance mutex. "
                              L"Aborting instead of risking the installed app's instance.",
                              DialogKind::Error);
            return 1;
        }
        already_running = mutex && GetLastError() == ERROR_ALREADY_EXISTS;
        if (!already_running)
            break;
        CloseHandle(mutex);
        mutex = nullptr;
        if (attempt + 1 < mutex_attempts)
            Sleep(50);
    }
    if (already_running) {
        const UINT show_message = RegisterWindowMessageW(apm_show_main_message_name());
        HWND existing = FindWindowW(MainWindow::class_name(), nullptr);
        if (existing && show_message && !start_silent) {
            /* This shortcut launch is the foreground activation; hand that
               right to the already-running instance so it can raise its window. */
            DWORD existing_pid = 0;
            GetWindowThreadProcessId(existing, &existing_pid);
            if (existing_pid)
                AllowSetForegroundWindow(existing_pid);
            PostMessageW(existing, show_message, 0, 0);
        }
        CloseHandle(mutex);
        return 0;
    }

    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) {
        show_dialog_alert(nullptr, L"LightAPM", L"LightAPM could not initialize GDI+.",
                          DialogKind::Error);
        if (mutex)
            CloseHandle(mutex);
        return 1;
    }

    if (!text_init()) {
        show_dialog_alert(nullptr, L"LightAPM",
                          L"LightAPM could not initialize DirectWrite text rendering.",
                          DialogKind::Error);
        Gdiplus::GdiplusShutdown(token);
        if (mutex) {
            ReleaseMutex(mutex);
            CloseHandle(mutex);
        }
        return 1;
    }

    int exit_code = 0;
    {
        App app;
        if (app.init(instance, start_minimized, start_silent, takeover)) {
            MSG msg{};
            while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            app.shutdown();
            exit_code = static_cast<int>(msg.wParam);
        } else {
            exit_code = 1;
        }
    }

    text_shutdown();
    Gdiplus::GdiplusShutdown(token);
    if (mutex) {
        ReleaseMutex(mutex);
        CloseHandle(mutex);
    }
    return exit_code;
}
