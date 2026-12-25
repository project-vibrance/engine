// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <string>

namespace vibrance::win32
{
inline constexpr wchar_t rendererStartupEnvironment[] = L"VIBRANCE_D3D12_STARTUP_ID";
inline constexpr wchar_t rendererRecoveryEnvironment[] = L"VIBRANCE_D3D12_STARTUP_FAILURE";
inline constexpr DWORD rendererStartupTimeout = 30000u;

inline bool directx_startup_recovery_requested() noexcept
{
    return GetEnvironmentVariableW(rendererRecoveryEnvironment, nullptr, 0u) != 0u;
}

inline std::wstring renderer_startup_event_name(const wchar_t* id, bool finished)
{
    return std::wstring(finished ? L"Local\\Vibrance.RendererFinished." :
        L"Local\\Vibrance.RendererStarted.") + id;
}

class DirectXStartupSignal
{
public:
    DirectXStartupSignal()
    {
        wchar_t id[40] {};
        if (GetEnvironmentVariableW(rendererStartupEnvironment, id, ARRAYSIZE(id)) != 38u) return;
        started = OpenEventW(EVENT_MODIFY_STATE, FALSE, renderer_startup_event_name(id, false).c_str());
        finished = OpenEventW(EVENT_MODIFY_STATE, FALSE, renderer_startup_event_name(id, true).c_str());
        if (started && finished)
        {
            ResetEvent(finished);
            SetEvent(started);
        }
    }

    DirectXStartupSignal(const DirectXStartupSignal&) = delete;
    DirectXStartupSignal& operator=(const DirectXStartupSignal&) = delete;

    ~DirectXStartupSignal()
    {
        if (started && finished)
        {
            ResetEvent(started);
            SetEvent(finished);
        }
        if (started) CloseHandle(started);
        if (finished) CloseHandle(finished);
    }

private:
    HANDLE started = nullptr;
    HANDLE finished = nullptr;
};
}
#endif
