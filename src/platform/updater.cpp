#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <shlobj.h>
#include <knownfolders.h>
#include <objbase.h>

#include <algorithm>
#include <cstdint>
#include <cwchar>
#include <string>
#include <vector>

#include "updater.h"
#include "util.h"

#ifndef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
#define WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3 0x00002000
#endif
#ifndef WINHTTP_QUERY_FLAG_NUMBER64
#define WINHTTP_QUERY_FLAG_NUMBER64 0x10000000
#endif

namespace {

std::wstring format_win32_error(unsigned long code)
{
    wchar_t* buffer = nullptr;
    const DWORD size = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                          FORMAT_MESSAGE_IGNORE_INSERTS,
                                      nullptr, code, 0, reinterpret_cast<wchar_t*>(&buffer), 0,
                                      nullptr);
    std::wstring text;
    if (size && buffer) {
        text.assign(buffer, size);
        while (!text.empty() && (text.back() == L'\r' || text.back() == L'\n' || text.back() == L' '))
            text.pop_back();
    }
    if (buffer)
        LocalFree(buffer);
    return L"Win32 error " + std::to_wstring(code) + (text.empty() ? L"" : L" (" + text + L")");
}

std::wstring format_ntstatus(LONG status)
{
    wchar_t buffer[32];
    swprintf(buffer, 32, L"0x%08lX", static_cast<unsigned long>(status));
    return std::wstring(buffer);
}

std::wstring trim_ws(const std::wstring& value)
{
    size_t begin = 0;
    size_t end = value.size();
    while (begin < end && (value[begin] == L' ' || value[begin] == L'\t' || value[begin] == L'\r' ||
                           value[begin] == L'\n'))
        ++begin;
    while (end > begin &&
           (value[end - 1] == L' ' || value[end - 1] == L'\t' || value[end - 1] == L'\r' ||
            value[end - 1] == L'\n'))
        --end;
    return value.substr(begin, end - begin);
}

std::wstring parent_path(const std::wstring& path)
{
    const size_t pos = path.find_last_of(L"\\/");
    return pos == std::wstring::npos ? std::wstring() : path.substr(0, pos);
}

std::wstring join_path(const std::wstring& a, const std::wstring& b)
{
    if (a.empty())
        return b;
    if (a.back() == L'\\' || a.back() == L'/')
        return a + b;
    return a + L"\\" + b;
}

bool file_exists(const std::wstring& path)
{
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

bool dir_exists(const std::wstring& path)
{
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool ensure_dir(const std::wstring& path)
{
    if (path.empty())
        return false;
    if (dir_exists(path))
        return true;
    const int rc = SHCreateDirectoryExW(nullptr, path.c_str(), nullptr);
    return rc == ERROR_SUCCESS || rc == ERROR_ALREADY_EXISTS || rc == ERROR_FILE_EXISTS;
}

bool remove_tree(const std::wstring& path, int depth = 0)
{
    if (path.empty() || depth > 32)
        return true;
    const DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES)
        return true;
    if ((attrs & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
        return DeleteFileW(path.c_str()) != FALSE;
    }
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(join_path(path, L"*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
                continue;
            const std::wstring child = join_path(path, fd.cFileName);
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
                if ((fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
                    RemoveDirectoryW(child.c_str());
                else
                    remove_tree(child, depth + 1);
            } else {
                SetFileAttributesW(child.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(child.c_str());
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    for (int attempt = 0; attempt < 6; ++attempt) {
        if (RemoveDirectoryW(path.c_str()))
            return true;
        if (GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND)
            return true;
        Sleep(120);
    }
    return !dir_exists(path);
}

bool copy_tree(const std::wstring& src, const std::wstring& dst, std::wstring& error)
{
    if (!ensure_dir(dst)) {
        error = L"Could not create " + dst + L".";
        return false;
    }
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(join_path(src, L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) {
        error = L"Could not read " + src + L".";
        return false;
    }
    bool ok = true;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
            continue;
        const std::wstring from = join_path(src, fd.cFileName);
        const std::wstring to = join_path(dst, fd.cFileName);
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
                continue;
            if (!copy_tree(from, to, error)) {
                ok = false;
                break;
            }
        } else if (!CopyFileW(from.c_str(), to.c_str(), FALSE)) {
            error = L"Could not copy " + from + L": " + format_win32_error(GetLastError()) + L".";
            ok = false;
            break;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return ok;
}

bool extract_zip(const std::wstring& zip_path, const std::wstring& dest_dir, std::wstring& error)
{
    if (!ensure_dir(dest_dir)) {
        error = L"Could not create the update folder.";
        return false;
    }
    wchar_t sys[MAX_PATH] = L"";
    const UINT n = GetSystemDirectoryW(sys, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        error = L"Could not locate the system folder.";
        return false;
    }
    const std::wstring tar = std::wstring(sys, n) + L"\\tar.exe";
    if (!file_exists(tar)) {
        error = L"Could not locate tar.exe for the portable update.";
        return false;
    }
    const std::wstring params = L"-xf \"" + zip_path + L"\" -C \"" + dest_dir + L"\"";
    std::wstring cmd = L"\"" + tar + L"\" " + params;
    std::vector<wchar_t> buffer(cmd.begin(), cmd.end());
    buffer.push_back(L'\0');
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(tar.c_str(), buffer.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                        nullptr, &si, &pi)) {
        error = L"Could not start tar.exe: " + format_win32_error(GetLastError()) + L".";
        return false;
    }
    const DWORD wait = WaitForSingleObject(pi.hProcess, 120000);
    DWORD code = 1;
    if (wait == WAIT_OBJECT_0)
        GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (wait != WAIT_OBJECT_0) {
        error = L"The portable update extraction timed out.";
        return false;
    }
    if (code != 0) {
        error = L"The portable update archive could not be extracted (tar code " +
                std::to_wstring(code) + L").";
        return false;
    }
    return true;
}

struct ParsedUrl {
    std::wstring scheme;
    std::wstring authority;
    std::wstring host;
    std::wstring path;
    INTERNET_PORT port = 0;
    bool secure = false;
};

bool crack_url(const std::wstring& url, ParsedUrl& out)
{
    URL_COMPONENTS uc;
    ZeroMemory(&uc, sizeof(uc));
    uc.dwStructSize = sizeof(uc);
    uc.dwSchemeLength = static_cast<DWORD>(-1);
    uc.dwHostNameLength = static_cast<DWORD>(-1);
    uc.dwUrlPathLength = static_cast<DWORD>(-1);
    uc.dwExtraInfoLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &uc))
        return false;
    out.scheme.assign(uc.lpszScheme, uc.dwSchemeLength);
    out.host.assign(uc.lpszHostName, uc.dwHostNameLength);
    out.secure = uc.nScheme == INTERNET_SCHEME_HTTPS;
    out.port = uc.nPort;
    out.authority = out.host;
    const INTERNET_PORT default_port = out.secure ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT;
    if (out.port != 0 && out.port != default_port)
        out.authority += L":" + std::to_wstring(out.port);
    std::wstring path;
    if (uc.dwUrlPathLength > 0)
        path.assign(uc.lpszUrlPath, uc.dwUrlPathLength);
    if (uc.dwExtraInfoLength > 0)
        path.append(uc.lpszExtraInfo, uc.dwExtraInfoLength);
    if (path.empty())
        path = L"/";
    out.path = path;
    return !out.host.empty();
}

bool starts_with_i(const std::wstring& text, const wchar_t* prefix)
{
    const size_t n = wcslen(prefix);
    if (text.size() < n)
        return false;
    return _wcsnicmp(text.c_str(), prefix, n) == 0;
}

std::wstring resolve_redirect(const std::wstring& base_url, const std::wstring& location)
{
    const std::wstring loc = trim_ws(location);
    if (loc.empty())
        return base_url;
    if (starts_with_i(loc, L"http://") || starts_with_i(loc, L"https://"))
        return loc;
    ParsedUrl base;
    if (!crack_url(base_url, base))
        return loc;
    if (loc.size() >= 2 && loc[0] == L'/' && loc[1] == L'/')
        return base.scheme + L":" + loc;
    if (loc[0] == L'/')
        return base.scheme + L"://" + base.authority + loc;
    std::wstring dir;
    const size_t slash = base.path.find_last_of(L'/');
    if (slash != std::wstring::npos)
        dir = base.path.substr(0, slash + 1);
    return base.scheme + L"://" + base.authority + dir + loc;
}

struct WinHttpHandles {
    HINTERNET session = nullptr;
    HINTERNET connect = nullptr;
    HINTERNET request = nullptr;

    ~WinHttpHandles()
    {
        if (request)
            WinHttpCloseHandle(request);
        if (connect)
            WinHttpCloseHandle(connect);
        if (session)
            WinHttpCloseHandle(session);
    }

    void close_request()
    {
        if (request) {
            WinHttpCloseHandle(request);
            request = nullptr;
        }
        if (connect) {
            WinHttpCloseHandle(connect);
            connect = nullptr;
        }
    }
};

bool query_status(HINTERNET request, DWORD& status)
{
    status = 0;
    DWORD size = sizeof(status);
    return WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                               WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                               WINHTTP_NO_HEADER_INDEX) != FALSE;
}

bool http_open_get(WinHttpHandles& h, const std::wstring& url, std::wstring& error, DWORD& status)
{
    h.session = WinHttpOpen(L"LightAPM", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!h.session) {
        h.session = WinHttpOpen(L"LightAPM", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!h.session) {
        error = L"Could not initialize HTTP: " + format_win32_error(GetLastError()) + L".";
        return false;
    }
    WinHttpSetTimeouts(h.session, 15000, 15000, 15000, 30000);
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    if (!WinHttpSetOption(h.session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols,
                          sizeof(protocols))) {
        DWORD tls12 = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        WinHttpSetOption(h.session, WINHTTP_OPTION_SECURE_PROTOCOLS, &tls12, sizeof(tls12));
    }

    std::wstring current = url;
    for (int hop = 0; hop < 8; ++hop) {
        ParsedUrl parsed;
        if (!crack_url(current, parsed)) {
            error = L"Invalid URL: " + current;
            return false;
        }
        bool allowed = parsed.secure;
#ifdef LIGHTAPM_ACCEPTANCE_LOCAL_FEED
        if (!parsed.secure && (parsed.host == L"127.0.0.1" || parsed.host == L"localhost"))
            allowed = true;
#endif
        if (!allowed) {
            error = L"Only HTTPS update URLs are allowed.";
            return false;
        }
        h.connect = WinHttpConnect(h.session, parsed.host.c_str(), parsed.port, 0);
        if (!h.connect) {
            error = L"Could not connect to " + parsed.host + L": " +
                    format_win32_error(GetLastError()) + L".";
            return false;
        }
        h.request = WinHttpOpenRequest(h.connect, L"GET", parsed.path.c_str(), nullptr,
                                       WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                       parsed.secure ? WINHTTP_FLAG_SECURE : 0);
        if (!h.request) {
            error = L"Could not create the HTTP request: " +
                    format_win32_error(GetLastError()) + L".";
            return false;
        }
        const wchar_t* headers =
            L"User-Agent: LightAPM\r\nAccept: application/vnd.github+json\r\n";
        WinHttpAddRequestHeaders(h.request, headers, static_cast<DWORD>(-1),
                                 WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
        if (!WinHttpSendRequest(h.request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
            error = L"HTTP request failed: " + format_win32_error(GetLastError()) + L".";
            return false;
        }
        if (!WinHttpReceiveResponse(h.request, nullptr)) {
            error = L"HTTP response failed: " + format_win32_error(GetLastError()) + L".";
            return false;
        }
        if (!query_status(h.request, status)) {
            error = L"Could not read the HTTP status: " +
                    format_win32_error(GetLastError()) + L".";
            return false;
        }
        if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
            std::vector<wchar_t> buffer(4096, L'\0');
            DWORD size = static_cast<DWORD>(buffer.size() * sizeof(wchar_t));
            if (!WinHttpQueryHeaders(h.request, WINHTTP_QUERY_LOCATION,
                                     WINHTTP_HEADER_NAME_BY_INDEX, buffer.data(), &size,
                                     WINHTTP_NO_HEADER_INDEX)) {
                error = L"HTTP redirect without a usable Location header.";
                return false;
            }
            buffer.back() = L'\0';
            const std::wstring next = resolve_redirect(current, buffer.data());
            h.close_request();
            current = next;
            continue;
        }
        return true;
    }
    error = L"Too many HTTP redirects.";
    return false;
}

std::string format_digest(const unsigned char* digest, size_t len)
{
    static const char hex[] = "0123456789abcdef";
    std::string out;
    out.reserve(len * 2);
    for (size_t i = 0; i < len; ++i) {
        out.push_back(hex[(digest[i] >> 4) & 0xF]);
        out.push_back(hex[digest[i] & 0xF]);
    }
    return out;
}

std::wstring known_local_appdata()
{
    PWSTR raw = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &raw)) && raw) {
        out = raw;
        CoTaskMemFree(raw);
    }
    if (out.empty()) {
        wchar_t buf[MAX_PATH] = L"";
        if (GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH))
            out = buf;
    }
    return out;
}

bool iends_with(const std::wstring& text, const wchar_t* suffix)
{
    const size_t n = wcslen(suffix);
    if (text.size() < n)
        return false;
    return _wcsnicmp(text.c_str() + text.size() - n, suffix, n) == 0;
}

} // namespace

std::wstring updater_downloads_dir()
{
    const std::wstring base = known_local_appdata();
    if (base.empty())
        return std::wstring();
    return join_path(join_path(base, apm_data_folder_name()), L"downloads");
}

std::wstring updater_local_programs_dir()
{
    const std::wstring base = known_local_appdata();
    if (base.empty())
        return std::wstring();
    return join_path(base, L"Programs");
}

bool updater_http_get_text(const std::wstring& url, std::string& out, std::wstring& error)
{
    out.clear();
    error.clear();
    if (apm_dev_mode()) {
        error = L"DEV build: network is disabled.";
        return false;
    }
    WinHttpHandles h;
    DWORD status = 0;
    if (!http_open_get(h, url, error, status))
        return false;
    if (status != 200) {
        error = L"HTTP request failed with status " + std::to_wstring(status) + L".";
        return false;
    }
    for (;;) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(h.request, &available)) {
            error = L"Could not read the HTTP response: " +
                    format_win32_error(GetLastError()) + L".";
            out.clear();
            return false;
        }
        if (available == 0)
            break;
        const DWORD chunk = static_cast<DWORD>(std::min<DWORD>(available, 65536));
        const size_t old_size = out.size();
        out.resize(old_size + chunk);
        DWORD got = 0;
        if (!WinHttpReadData(h.request, &out[old_size], chunk, &got)) {
            error = L"Could not read the HTTP response: " +
                    format_win32_error(GetLastError()) + L".";
            out.clear();
            return false;
        }
        out.resize(old_size + got);
        if (got == 0)
            break;
    }
    return true;
}

bool updater_http_download_file(const std::wstring& url, const std::wstring& path,
                                const UpdateCallbacks& callbacks, std::wstring& error,
                                bool& was_canceled)
{
    was_canceled = false;
    error.clear();
    if (apm_dev_mode()) {
        error = L"DEV build: downloads are disabled.";
        return false;
    }
    if (path.empty()) {
        error = L"No download path was provided.";
        return false;
    }
    auto is_canceled = [&]() { return callbacks.canceled && callbacks.canceled(); };
    if (is_canceled()) {
        was_canceled = true;
        return false;
    }
    WinHttpHandles h;
    DWORD status = 0;
    if (!http_open_get(h, url, error, status))
        return false;
    if (status != 200) {
        error = L"HTTP request failed with status " + std::to_wstring(status) + L".";
        return false;
    }
    if (is_canceled()) {
        was_canceled = true;
        return false;
    }
    long long total = -1;
    {
        unsigned long long length64 = 0;
        DWORD size = sizeof(length64);
        if (WinHttpQueryHeaders(h.request,
                                WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER64,
                                WINHTTP_HEADER_NAME_BY_INDEX, &length64, &size,
                                WINHTTP_NO_HEADER_INDEX)) {
            if (length64 <= 0x7FFFFFFFFFFFFFFFULL)
                total = static_cast<long long>(length64);
        } else {
            DWORD length32 = 0;
            size = sizeof(length32);
            if (WinHttpQueryHeaders(h.request,
                                    WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                                    WINHTTP_HEADER_NAME_BY_INDEX, &length32, &size,
                                    WINHTTP_NO_HEADER_INDEX))
                total = static_cast<long long>(length32);
        }
    }
    const std::wstring parent = parent_path(path);
    if (!parent.empty() && !ensure_dir(parent)) {
        error = L"Could not create the download folder: " + parent;
        return false;
    }
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        error = L"Could not create " + path + L": " + format_win32_error(GetLastError()) + L".";
        return false;
    }
    auto fail_and_cleanup = [&]() {
        CloseHandle(file);
        file = INVALID_HANDLE_VALUE;
        SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(path.c_str());
    };
    std::vector<char> buffer(64 * 1024);
    unsigned long long received = 0;
    int last_percent = -2;
    unsigned long long last_report_bytes = 0;
    bool first = true;
    if (callbacks.progress) {
        const int initial = total > 0 ? 0 : -1;
        callbacks.progress(L"Downloading update...", initial);
        last_percent = initial;
    }
    for (;;) {
        if (is_canceled()) {
            fail_and_cleanup();
            was_canceled = true;
            return false;
        }
        DWORD got = 0;
        if (!WinHttpReadData(h.request, buffer.data(), static_cast<DWORD>(buffer.size()), &got)) {
            error = L"Download failed: " + format_win32_error(GetLastError()) + L".";
            fail_and_cleanup();
            return false;
        }
        if (got == 0)
            break;
        DWORD offset = 0;
        while (offset < got) {
            DWORD written = 0;
            if (!WriteFile(file, buffer.data() + offset, got - offset, &written, nullptr) ||
                written == 0) {
                error = L"Could not write " + path + L": " + format_win32_error(GetLastError()) +
                        L".";
                fail_and_cleanup();
                return false;
            }
            offset += written;
        }
        received += got;
        int percent = -1;
        if (total > 0) {
            unsigned long long value =
                (received * 100ULL) / static_cast<unsigned long long>(total);
            if (value > 100)
                value = 100;
            percent = static_cast<int>(value);
        }
        bool report = false;
        if (total > 0) {
            if (percent != last_percent)
                report = true;
        } else if (first || received - last_report_bytes >= 200ULL * 1024ULL) {
            report = true;
        }
        if (report) {
            if (callbacks.progress)
                callbacks.progress(L"Downloading update...", percent);
            last_percent = percent;
            last_report_bytes = received;
            first = false;
        }
    }
    FlushFileBuffers(file);
    CloseHandle(file);
    if (callbacks.progress && last_percent != 100)
        callbacks.progress(L"Downloading update...", 100);
    return true;
}

bool updater_sha256_file(const std::wstring& path, std::string& hex_lower, std::wstring& error)
{
    hex_lower.clear();
    error.clear();
    if (path.empty()) {
        error = L"No file path was provided.";
        return false;
    }
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                              OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        error = L"Could not open " + path + L": " + format_win32_error(GetLastError()) + L".";
        return false;
    }
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    bool ok = false;
    NTSTATUS status = BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
    if (status < 0 || !alg) {
        error = L"Could not start SHA-256 (status " + format_ntstatus(status) + L").";
        CloseHandle(file);
        return false;
    }
    DWORD object_length = 0;
    DWORD result_length = 0;
    DWORD cb = 0;
    status = BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&object_length),
                               sizeof(object_length), &cb, 0);
    if (status < 0) {
        error = L"Could not start SHA-256 (status " + format_ntstatus(status) + L").";
        BCryptCloseAlgorithmProvider(alg, 0);
        CloseHandle(file);
        return false;
    }
    status = BCryptGetProperty(alg, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&result_length),
                               sizeof(result_length), &cb, 0);
    if (status < 0 || result_length == 0) {
        error = L"Could not start SHA-256 (status " + format_ntstatus(status) + L").";
        BCryptCloseAlgorithmProvider(alg, 0);
        CloseHandle(file);
        return false;
    }
    std::vector<UCHAR> object_buffer(object_length);
    status = BCryptCreateHash(alg, &hash, object_buffer.data(), object_length, nullptr, 0, 0);
    if (status < 0 || !hash) {
        error = L"Could not start SHA-256 (status " + format_ntstatus(status) + L").";
        BCryptCloseAlgorithmProvider(alg, 0);
        CloseHandle(file);
        return false;
    }
    std::vector<unsigned char> buffer(64 * 1024);
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()), &got, nullptr)) {
            error = L"Could not read " + path + L": " + format_win32_error(GetLastError()) + L".";
            break;
        }
        if (got == 0) {
            std::vector<UCHAR> digest(result_length);
            status = BCryptFinishHash(hash, digest.data(), result_length, 0);
            if (status < 0) {
                error = L"SHA-256 failed (status " + format_ntstatus(status) + L").";
            } else {
                hex_lower = format_digest(digest.data(), digest.size());
                ok = true;
            }
            break;
        }
        status = BCryptHashData(hash, buffer.data(), got, 0);
        if (status < 0) {
            error = L"SHA-256 failed (status " + format_ntstatus(status) + L").";
            break;
        }
    }
    BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg, 0);
    CloseHandle(file);
    return ok;
}

bool updater_fetch_latest_release_json(std::string& out, std::wstring& error)
{
#ifdef LIGHTAPM_ACCEPTANCE_LOCAL_FEED
    {
        const std::wstring base = known_local_appdata();
        if (!base.empty()) {
            const std::wstring feed_file = join_path(base, L"LightAPM-acceptance-feed.txt");
            HANDLE file = CreateFileW(feed_file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file != INVALID_HANDLE_VALUE) {
                char buf[1024] = {};
                DWORD read = 0;
                const BOOL ok = ReadFile(file, buf, sizeof(buf) - 1, &read, nullptr);
                CloseHandle(file);
                if (ok && read > 0) {
                    std::string text(buf, buf + read);
                    const size_t eol = text.find_first_of("\r\n");
                    if (eol != std::string::npos)
                        text.resize(eol);
                    std::wstring url;
                    for (char c : text)
                        url.push_back(static_cast<wchar_t>(static_cast<unsigned char>(c)));
                    url = trim_ws(url);
                    if (!url.empty())
                        return updater_http_get_text(url, out, error);
                }
            }
        }
    }
#endif
    return updater_http_get_text(
        L"https://api.github.com/repos/LightSuite/LightAPM/releases/latest", out, error);
}

namespace {
std::wstring setup_arguments(unsigned long wait_pid)
{
    std::wstring args = L"--unattended --launch";
    if (wait_pid != 0)
        args += L" --wait-pid " + std::to_wstring(wait_pid);
    return args;
}
} // namespace

UpdateLaunchResult updater_start_setup(const std::wstring& setup_path, unsigned long wait_pid,
                                       bool runas)
{
    UpdateLaunchResult result;
    if (apm_dev_mode()) {
        result.message = L"DEV build: install/update is disabled.";
        return result;
    }
    if (!file_exists(setup_path)) {
        result.message = L"The downloaded update file is missing.";
        return result;
    }
    const std::wstring args = setup_arguments(wait_pid);
    const std::wstring workdir = parent_path(setup_path);
    if (runas) {
        SHELLEXECUTEINFOW sei{};
        sei.cbSize = sizeof(sei);
        sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
        sei.lpVerb = L"runas";
        sei.lpFile = setup_path.c_str();
        sei.lpParameters = args.c_str();
        sei.lpDirectory = workdir.empty() ? nullptr : workdir.c_str();
        sei.nShow = SW_HIDE;
        if (!ShellExecuteExW(&sei)) {
            const DWORD err = GetLastError();
            if (err == ERROR_CANCELLED) {
                result.canceled = true;
                result.message = L"Elevation was canceled.";
            } else {
                result.message = L"Could not start the installer: " +
                                 format_win32_error(err) + L".";
            }
            return result;
        }
        if (sei.hProcess)
            CloseHandle(sei.hProcess);
        result.ok = true;
        result.quit_after = true;
        result.message = L"Installing update...";
        return result;
    }
    const std::wstring cmd = L"\"" + setup_path + L"\" " + args;
    std::vector<wchar_t> mutable_cmd(cmd.begin(), cmd.end());
    mutable_cmd.push_back(L'\0');
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(setup_path.c_str(), mutable_cmd.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, workdir.empty() ? nullptr : workdir.c_str(), &si,
                        &pi)) {
        result.message = L"Could not start the installer: " +
                         format_win32_error(GetLastError()) + L".";
        return result;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    result.ok = true;
    result.quit_after = true;
    result.message = L"Installing update...";
    return result;
}

UpdateLaunchResult updater_install_portable_zip(const std::wstring& zip_path,
                                                const std::wstring& asset_name)
{
    UpdateLaunchResult result;
    if (apm_dev_mode()) {
        result.message = L"DEV build: install/update is disabled.";
        return result;
    }
    if (!file_exists(zip_path)) {
        result.message = L"The downloaded update file is missing.";
        return result;
    }
    if (!iends_with(asset_name, L".zip")) {
        result.message = L"Unsupported portable release asset type.";
        return result;
    }
    const std::wstring downloads = updater_downloads_dir();
    const std::wstring programs = updater_local_programs_dir();
    if (downloads.empty() || programs.empty()) {
        result.message = L"Could not resolve the local update folders.";
        return result;
    }
    const std::wstring staging_parent = join_path(downloads, L"staging");
    const std::wstring staging = join_path(staging_parent, L"portable");
    remove_tree(staging);
    std::wstring error;
    if (!extract_zip(zip_path, staging, error)) {
        remove_tree(staging);
        result.message = error;
        return result;
    }
    const std::wstring staged_exe = join_path(staging, L"LightAPM.exe");
    if (!file_exists(staged_exe)) {
        remove_tree(staging);
        result.message = L"The update archive does not contain LightAPM.exe.";
        return result;
    }
    const std::wstring target = join_path(programs, L"LightAPM");
    const std::wstring target_exe = join_path(target, L"LightAPM.exe");
    wchar_t self[MAX_PATH * 4] = L"";
    const DWORD self_len = GetModuleFileNameW(nullptr, self, static_cast<DWORD>(std::size(self)));
    const std::wstring self_path(self, self_len);
    if (_wcsicmp(self_path.c_str(), target_exe.c_str()) == 0) {
        remove_tree(staging);
        result.message = L"Close LightAPM and install this portable build from its setup.";
        return result;
    }
    if (dir_exists(target) && !remove_tree(target)) {
        remove_tree(staging);
        result.message = L"Could not replace the existing portable LightAPM folder.";
        return result;
    }
    bool moved = MoveFileExW(staging.c_str(), target.c_str(), 0) != FALSE;
    if (!moved) {
        error.clear();
        if (!copy_tree(staging, target, error)) {
            remove_tree(target);
            remove_tree(staging);
            result.message = error.empty() ? L"Could not install the portable update." : error;
            return result;
        }
        remove_tree(staging);
    }
    if (!file_exists(target_exe)) {
        result.message = L"The portable update did not produce LightAPM.exe.";
        return result;
    }
    SetFileAttributesW(zip_path.c_str(), FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(zip_path.c_str());
    const std::wstring cmd = L"cmd.exe /c ping -n 3 127.0.0.1 >nul & start \"\" \"" + target_exe + L"\"";
    std::vector<wchar_t> mutable_cmd(cmd.begin(), cmd.end());
    mutable_cmd.push_back(L'\0');
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, mutable_cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                       nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    result.ok = true;
    result.quit_after = true;
    result.message = L"Installing update...";
    return result;
}
