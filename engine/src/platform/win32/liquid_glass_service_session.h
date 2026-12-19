// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <windows.h>
#include <aclapi.h>
#include <string>

namespace vibrance::win32
{
inline constexpr DWORD liquidServiceSessionVersion = 1;

inline std::wstring liquid_service_session_name(DWORD session)
{
    return L"Global\\VibranceGlassServiceSessionV1-" + std::to_wstring(session);
}

inline bool liquid_service_manages_session()
{
    DWORD session = 0;
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &session) || !session) return false;
    const auto name = liquid_service_session_name(session);
    const HANDLE mapping = OpenFileMappingW(FILE_MAP_READ | READ_CONTROL, FALSE, name.c_str());
    if (!mapping) return false;
    PSID owner = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    const bool ownedBySystem = GetSecurityInfo(mapping, SE_KERNEL_OBJECT, OWNER_SECURITY_INFORMATION,
        &owner, nullptr, nullptr, nullptr, &descriptor) == ERROR_SUCCESS && owner &&
        IsWellKnownSid(owner, WinLocalSystemSid);
    if (descriptor) LocalFree(descriptor);
    const auto* version = ownedBySystem ?
        static_cast<const DWORD*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, sizeof(DWORD))) : nullptr;
    const bool compatible = version && *version == liquidServiceSessionVersion;
    if (version) UnmapViewOfFile(version);
    CloseHandle(mapping);
    return compatible;
}
}
