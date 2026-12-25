// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <windows.h>

namespace vibrance::win32
{
inline DWORD windows_build_number() noexcept
{
    static const DWORD build = []() -> DWORD {
        using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
        const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        const auto rtlGetVersion = ntdll ?
            reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion")) :
            nullptr;
        OSVERSIONINFOW version { sizeof(version) };
        return rtlGetVersion && rtlGetVersion(&version) >= 0 ? version.dwBuildNumber : 0u;
    }();
    return build;
}
}
