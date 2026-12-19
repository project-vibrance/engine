// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once


#include "liquid_glass_dwm_identity.h"
#include <aclapi.h>
#include <sddl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <KnownFolders.h>
#include <filesystem>
#include <memory>

namespace vibrance::win32
{
namespace liquid_startup
{
using WinHandle = std::unique_ptr<void, decltype([](HANDLE handle) {
    if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
})>;

inline std::wstring token_sid(HANDLE token)
{
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    std::vector<BYTE> bytes(size);
    LPWSTR sid = nullptr;
    if (GetTokenInformation(token, TokenUser, bytes.data(), size, &size))
        ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(bytes.data())->User.Sid, &sid);
    std::wstring result = sid ? sid : L"";
    if (sid) LocalFree(sid);
    return result;
}

inline std::wstring user_sid()
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return {};
    const WinHandle owner(token);
    return token_sid(token);
}

inline std::filesystem::path known_folder(REFKNOWNFOLDERID folder)
{
    PWSTR text = nullptr;
    if (FAILED(SHGetKnownFolderPath(folder, 0, nullptr, &text))) return {};
    std::filesystem::path result(text);
    CoTaskMemFree(text);
    return result;
}

inline std::filesystem::path cache_directory(const std::wstring& sid, DWORD session)
{
    const auto root = known_folder(FOLDERID_ProgramData);
    return root.empty() || sid.empty() || !session ? std::filesystem::path {} :
        root / L"VibranceLiquidGlass" / sid / std::to_wstring(session);
}

inline std::filesystem::path cache_directory()
{
    DWORD session = 0;
    return ProcessIdToSessionId(GetCurrentProcessId(), &session) ? cache_directory(user_sid(), session) :
        std::filesystem::path {};
}

inline constexpr wchar_t serviceName[] = L"VibranceGlassService";
inline constexpr wchar_t serviceExecutable[] = L"VibranceGlassService.exe";
inline constexpr wchar_t observerExecutable[] = L"liquid_glass_dwm_observer.exe";
inline constexpr std::array<const wchar_t*, 12> bundleNames {
    L"liquid_glass_dwm_broker.exe", L"vibrance_liquid_dwm_extension.dll",
    L"liquid_glass_win32.cso", L"liquid_glass_ui_win32.cso",
    L"liquid_glass_fullscreen.cso", L"liquid_glass_blur_horizontal.cso",
    L"liquid_glass_blur_vertical.cso", L"liquid_glass_compare.cso",
    L"dbghelp.dll", L"symsrv.dll", observerExecutable, serviceExecutable
};

inline std::wstring bundle_key(const std::filesystem::path& source, bool legacy = false)
{
    std::uint8_t hashes[bundleNames.size()][32] {}, digest[32] {};
    const auto count = bundleNames.size() - (legacy ? 1 : 0);
    for (std::size_t index = 0; index < count; ++index)
        if (!file_sha256((source / bundleNames[index]).wstring(), hashes[index])) return {};
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
        return {};
    const bool ok = BCryptHash(algorithm, nullptr, 0, &hashes[0][0], static_cast<ULONG>(count * sizeof(hashes[0])),
        digest, sizeof(digest)) >= 0;
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if (!ok) return {};
    std::wstring result;
    for (const auto byte : digest)
    {
        result += L"0123456789abcdef"[byte >> 4];
        result += L"0123456789abcdef"[byte & 15];
    }
    return result;
}

inline std::filesystem::path installed_directory(const std::wstring& key)
{
    const auto root = known_folder(FOLDERID_ProgramFiles);
    return root.empty() || key.empty() ? std::filesystem::path {} :
        root / L"VibranceLiquidGlass" / key;
}



inline bool trusted_runtime_owner(const std::filesystem::path& path)
{
    PSID owner = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    auto name = path.wstring();
    const DWORD result = GetNamedSecurityInfoW(name.data(), SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION,
        &owner, nullptr, nullptr, nullptr, &descriptor);
    const bool trusted = result == ERROR_SUCCESS && owner &&
        (IsWellKnownSid(owner, WinBuiltinAdministratorsSid) || IsWellKnownSid(owner, WinLocalSystemSid));
    if (descriptor) LocalFree(descriptor);
    if (!trusted) SetLastError(result == ERROR_SUCCESS ? ERROR_INVALID_OWNER : result);
    return trusted;
}

inline bool secure_directory(const std::filesystem::path& path, bool systemOwner = false)
{
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    const auto security = std::wstring(systemOwner ? L"O:SY" : L"O:BA") +
        L"G:BAD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;GRGX;;;BU)(A;OICI;GRGX;;;S-1-5-90-0)";
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(security.c_str(),
        SDDL_REVISION_1, &descriptor, nullptr)) return false;
    SECURITY_ATTRIBUTES attributes { sizeof(attributes), descriptor, FALSE };
    const bool created = CreateDirectoryW(path.c_str(), &attributes) != FALSE;
    DWORD error = created ? ERROR_SUCCESS : GetLastError();
    if (created && !trusted_runtime_owner(path)) error = GetLastError();
    else if (!created && error == ERROR_ALREADY_EXISTS)
    {
        const DWORD flags = GetFileAttributesW(path.c_str());
        if (flags == INVALID_FILE_ATTRIBUTES) error = GetLastError();
        else if (!(flags & FILE_ATTRIBUTE_DIRECTORY) || (flags & FILE_ATTRIBUTE_REPARSE_POINT))
            error = ERROR_INVALID_DATA;
        else if (!trusted_runtime_owner(path) || !SetFileSecurityW(path.c_str(),
            DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, descriptor)) error = GetLastError();
        else error = ERROR_SUCCESS;
    }
    LocalFree(descriptor);
    if (error != ERROR_SUCCESS) SetLastError(error);
    return error == ERROR_SUCCESS;
}

inline bool fullscreen_active()
{
    QUERY_USER_NOTIFICATION_STATE state {};
    if (SUCCEEDED(SHQueryUserNotificationState(&state)) &&
        (state == QUNS_RUNNING_D3D_FULL_SCREEN || state == QUNS_PRESENTATION_MODE)) return true;
    const HWND foreground = GetForegroundWindow();
    if (!foreground) return true;
    wchar_t windowClass[64] {};
    GetClassNameW(foreground, windowClass, ARRAYSIZE(windowClass));
    if (wcscmp(windowClass, L"Progman") == 0 || wcscmp(windowClass, L"WorkerW") == 0)
        return false;
    RECT bounds {};
    MONITORINFO display { sizeof(display) };
    return GetWindowRect(foreground, &bounds) &&
        GetMonitorInfoW(MonitorFromWindow(foreground, MONITOR_DEFAULTTONEAREST), &display) &&
        bounds.left <= display.rcMonitor.left + 2 && bounds.top <= display.rcMonitor.top + 2 &&
        bounds.right >= display.rcMonitor.right - 2 && bounds.bottom >= display.rcMonitor.bottom - 2;
}
}
}
