#pragma once

// Native Windows task-dialog helpers shared by the app and setup. Both
// manifests declare Common Controls 6.0, which TaskDialogIndirect requires.
// Inline status notices stay in their windows; blocking alerts and
// confirmations go through these helpers.

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>

enum class DialogKind { Info, Warning, Error };

namespace dialog_detail {

inline PCWSTR main_icon(DialogKind kind)
{
    switch (kind) {
    case DialogKind::Warning:
        return TD_WARNING_ICON;
    case DialogKind::Error:
        return TD_ERROR_ICON;
    case DialogKind::Info:
    default:
        return TD_INFORMATION_ICON;
    }
}

inline UINT message_box_icon(DialogKind kind)
{
    switch (kind) {
    case DialogKind::Warning:
        return MB_ICONWARNING;
    case DialogKind::Error:
        return MB_ICONERROR;
    case DialogKind::Info:
    default:
        return MB_ICONINFORMATION;
    }
}

inline TASKDIALOGCONFIG base_config(HWND owner, PCWSTR title, PCWSTR text, DialogKind kind)
{
    TASKDIALOGCONFIG config{};
    config.cbSize = sizeof(config);
    config.hwndParent = owner;
    config.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION |
                     (owner ? TDF_POSITION_RELATIVE_TO_WINDOW : 0);
    config.pszWindowTitle = title;
    config.pszContent = text;
    config.pszMainIcon = main_icon(kind);
    return config;
}

using TaskDialogIndirectFn = HRESULT(WINAPI*)(const TASKDIALOGCONFIG*, int*, int*, BOOL*);

// Resolve through the activation context so no executable (test harnesses
// without a manifest) hard-imports TaskDialogIndirect from ComCtl32.
inline TaskDialogIndirectFn task_dialog_indirect()
{
    static TaskDialogIndirectFn fn = []() -> TaskDialogIndirectFn {
        HMODULE module = LoadLibraryW(L"comctl32.dll");
        if (!module)
            return nullptr;
        return reinterpret_cast<TaskDialogIndirectFn>(
            reinterpret_cast<void*>(GetProcAddress(module, "TaskDialogIndirect")));
    }();
    return fn;
}

} // namespace dialog_detail

// Blocking alert with a single OK button.
inline void show_dialog_alert(HWND owner, const wchar_t* title, const wchar_t* text,
                              DialogKind kind = DialogKind::Info)
{
    TASKDIALOGCONFIG config = dialog_detail::base_config(owner, title, text, kind);
    config.dwCommonButtons = TDCBF_OK_BUTTON;
    config.nDefaultButton = IDOK;
    int button = IDOK;
    const auto task_dialog = dialog_detail::task_dialog_indirect();
    // Fallback only if ComCtl32 v6 is not active (TaskDialogIndirect fails).
    if (!task_dialog || FAILED(task_dialog(&config, &button, nullptr, nullptr)))
        MessageBoxW(owner, text, title, dialog_detail::message_box_icon(kind) | MB_OK);
}

// Blocking confirmation with an explicit accept label and a Cancel button.
inline bool show_dialog_confirm(HWND owner, const wchar_t* title, const wchar_t* text,
                                DialogKind kind, const wchar_t* accept_label)
{
    const TASKDIALOG_BUTTON buttons[] = {
        { IDOK, accept_label ? accept_label : L"OK" },
        { IDCANCEL, L"Cancel" },
    };
    TASKDIALOGCONFIG config = dialog_detail::base_config(owner, title, text, kind);
    config.cButtons = static_cast<UINT>(ARRAYSIZE(buttons));
    config.pButtons = buttons;
    config.nDefaultButton = IDOK;
    int button = IDCANCEL;
    const auto task_dialog = dialog_detail::task_dialog_indirect();
    if (!task_dialog || FAILED(task_dialog(&config, &button, nullptr, nullptr))) {
        return MessageBoxW(owner, text, title,
                           dialog_detail::message_box_icon(kind) | MB_OKCANCEL |
                               MB_DEFBUTTON1) == IDOK;
    }
    return button == IDOK;
}
