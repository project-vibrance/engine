// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <windows.h>
#include <wtsapi32.h>
#include <span>

namespace vibrance::win32
{
inline bool query_liquid_session(DWORD session, WTSINFOEX_LEVEL1_W& info) noexcept
{
    LPWSTR buffer = nullptr;
    DWORD bytes = 0;
    if (!session || !WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, session, WTSSessionInfoEx,
        &buffer, &bytes)) return false;
    const auto* extended = reinterpret_cast<const WTSINFOEXW*>(buffer);
    const bool valid = bytes >= sizeof(WTSINFOEXW) && extended->Level == 1 &&
        extended->Data.WTSInfoExLevel1.SessionId == session;
    if (valid) info = extended->Data.WTSInfoExLevel1;
    WTSFreeMemory(buffer);
    return valid;
}

inline bool liquid_session_unlocked(const WTSINFOEX_LEVEL1_W& info) noexcept
{
    return info.SessionState == WTSActive && info.SessionFlags == WTS_SESSIONSTATE_UNLOCK &&
        info.UserName[0] != L'\0' && info.LogonTime.QuadPart > 0;
}

inline DWORD liquid_session_compositor(std::span<const WTS_PROCESS_INFOW> processes,
    DWORD session) noexcept
{
    DWORD compositor = 0;
    for (const auto& process : processes)
    {
        if (process.SessionId != session || !process.pProcessName ||
            _wcsicmp(process.pProcessName, L"dwm.exe") != 0 || !process.ProcessId) continue;
        if (compositor && compositor != process.ProcessId) return 0;
        compositor = process.ProcessId;
    }
    return compositor;
}

inline DWORD liquid_session_compositor() noexcept
{
    DWORD session = 0;
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &session)) return 0;
    PWTS_PROCESS_INFOW processes = nullptr;
    DWORD count = 0;


    if (!WTSEnumerateProcessesW(WTS_CURRENT_SERVER_HANDLE, 0, 1, &processes, &count)) return 0;
    const auto compositor = liquid_session_compositor({ processes, count }, session);
    WTSFreeMemory(processes);
    return compositor;
}
}
