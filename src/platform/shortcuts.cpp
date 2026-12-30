#include "shortcuts.h"

#include <algorithm>
#include <string>

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>

#include "util.h"

namespace {

constexpr wchar_t kLinkName[] = L"LightAPM.lnk";
constexpr wchar_t kAppDescription[] = L"LightAPM - Actions Per Minute counter";

std::wstring known_folder(REFKNOWNFOLDERID id)
{
    PWSTR raw = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &raw)) && raw)
        out = raw;
    if (raw)
        CoTaskMemFree(raw);
    return out;
}

std::wstring join_path(const std::wstring& dir, const wchar_t* leaf)
{
    if (dir.empty())
        return std::wstring();
    if (dir.back() == L'\\')
        return dir + leaf;
    return dir + L"\\" + leaf;
}

std::wstring user_link_path(ShortcutKind kind)
{
    return join_path(known_folder(kind == ShortcutKind::Desktop ? FOLDERID_Desktop : FOLDERID_Programs),
                     kLinkName);
}

std::wstring public_link_path(ShortcutKind kind)
{
    return join_path(known_folder(kind == ShortcutKind::Desktop ? FOLDERID_PublicDesktop
                                                               : FOLDERID_CommonPrograms),
                     kLinkName);
}

bool file_exists(const std::wstring& path)
{
    return !path.empty() && GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::wstring current_exe_path()
{
    std::wstring buffer(1024, L'\0');
    for (;;) {
        const DWORD length =
            GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0)
            return std::wstring();
        if (length < buffer.size()) {
            buffer.resize(length);
            return buffer;
        }
        if (buffer.size() >= 32768)
            return std::wstring();
        buffer.resize(std::min<size_t>(buffer.size() * 2, 32768));
    }
}

bool create_user_link(const std::wstring& lnk)
{
    const std::wstring exe = current_exe_path();
    if (lnk.empty() || exe.empty())
        return false;
    const size_t slash = exe.find_last_of(L"\\/");
    const std::wstring workdir = slash == std::wstring::npos ? std::wstring() : exe.substr(0, slash);
    IShellLinkW* link = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW,
                                reinterpret_cast<void**>(&link))) ||
        !link)
        return false;
    link->SetPath(exe.c_str());
    if (!workdir.empty())
        link->SetWorkingDirectory(workdir.c_str());
    link->SetDescription(kAppDescription);
    link->SetIconLocation(exe.c_str(), 0);
    IPersistFile* file = nullptr;
    bool ok = false;
    if (SUCCEEDED(link->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&file))) && file) {
        ok = SUCCEEDED(file->Save(lnk.c_str(), TRUE));
        file->Release();
    }
    link->Release();
    return ok;
}

bool delete_if_exists(const std::wstring& path)
{
    if (path.empty())
        return true;
    if (DeleteFileW(path.c_str()))
        return true;
    const DWORD e = GetLastError();
    return e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND;
}

} // namespace

bool shortcut_is_enabled(ShortcutKind kind)
{
    if (apm_dev_mode())
        return false;
    return file_exists(user_link_path(kind)) || file_exists(public_link_path(kind));
}

bool shortcut_set(ShortcutKind kind, bool enabled)
{
    if (apm_dev_mode())
        return false;
    if (enabled)
        return create_user_link(user_link_path(kind));
    const bool user_ok = delete_if_exists(user_link_path(kind));
    delete_if_exists(public_link_path(kind));
    return user_ok;
}
