// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <windows.h>

namespace vibrance::win32::liquid_startup
{
inline constexpr UINT observerResume = WM_APP + 1;

inline LRESULT CALLBACK observer_window_proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message == WM_QUERYENDSESSION) return TRUE;
    if (message == WM_ENDSESSION && wParam) PostQuitMessage(0);
    if (message == WM_POWERBROADCAST && wParam == PBT_APMRESUMEAUTOMATIC)
        PostThreadMessageW(GetCurrentThreadId(), observerResume, 0, 0);
    return DefWindowProcW(window, message, wParam, lParam);
}

enum class ObserverWake { eProcess, eTimeout, eResume, eStop, eFailure };

inline ObserverWake wait_for_observer(HANDLE process, DWORD timeout, bool wakeOnResume)
{
    const DWORD count = process ? 1 : 0;
    const auto deadline = GetTickCount64() + timeout;
    for (;;)
    {
        const auto now = GetTickCount64();
        const DWORD remaining = now < deadline ? static_cast<DWORD>(deadline - now) : 0;
        const DWORD wait = MsgWaitForMultipleObjectsEx(count, process ? &process : nullptr,
            remaining, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (wait == WAIT_TIMEOUT) return ObserverWake::eTimeout;
        if (process && wait == WAIT_OBJECT_0) return ObserverWake::eProcess;
        if (wait != WAIT_OBJECT_0 + count) return ObserverWake::eFailure;
        MSG message {};
        bool resumed = false;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            if (message.message == WM_QUIT) return ObserverWake::eStop;
            if (message.message == observerResume && !message.hwnd) resumed = true;
            DispatchMessageW(&message);
        }
        if (resumed && wakeOnResume) return ObserverWake::eResume;
        if (GetTickCount64() >= deadline) return ObserverWake::eTimeout;
    }
}
}
