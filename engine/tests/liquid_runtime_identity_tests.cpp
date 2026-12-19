// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "../src/platform/win32/liquid_glass_runtime_identity.h"
#include "../src/platform/win32/liquid_glass_dwm_session.h"
#include "../../scripts/win32/liquid_glass_observer_wait.h"
#include "../../scripts/win32/liquid_glass_service_policy.h"
#include <iostream>

int main(int argc, char** argv)
{
    using namespace vibrance::win32;
    unsigned failures = 0;
    const auto check = [&](bool value, const char* message) {
        if (!value) { ++failures; std::cerr << message << '\n'; }
    };
    {
        liquid_startup::SessionRecovery recovery;
        check(recovery.can_start(0), "New sessions must be eligible for initial startup");
        recovery.fail(100, false);
        check(!recovery.can_start(1099) && recovery.can_start(1100), "Initial failures need a delayed retry");
        recovery.fail(1100, false);
        check(!recovery.can_start(6099) && recovery.can_start(6100), "Repeated failures need longer backoff");
        recovery.fail(6100, false);
        check(!recovery.can_start(36099) && recovery.can_start(36100), "Final retry needs the longest backoff");
        recovery.fail(36100, false);
        check(!recovery.can_start(100000), "Exhausted sessions must stay on fallback");
        recovery = {};
        recovery.fail(0, true);
        check(!recovery.can_start(100000), "An unsupported session must stay on fallback immediately");

        WTSINFOEX_LEVEL1_W info {};
        info.UserName[0] = L'u';
        info.LogonTime.QuadPart = 1;
        info.SessionState = WTSActive;
        info.SessionFlags = WTS_SESSIONSTATE_UNLOCK;
        check(liquid_session_unlocked(info), "The service can start observers in unlocked interactive sessions");
        info.SessionFlags = WTS_SESSIONSTATE_LOCK;
        check(!liquid_session_unlocked(info), "The service must not start an observer on a locked desktop");
        info.SessionFlags = WTS_SESSIONSTATE_UNLOCK;
        info.SessionState = WTSDisconnected;
        check(!liquid_session_unlocked(info), "Disconnected sessions must not start an observer");
    }
    {
        using namespace liquid_startup;
        const HANDLE signal = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        check(signal != nullptr, "Could not create the observer wait fixture");
        if (signal)
        {
            check(wait_for_observer(signal, 0, true) == ObserverWake::eTimeout,
                "An idle wait must return its watchdog timeout");
            SetEvent(signal);
            check(wait_for_observer(signal, 1000, true) == ObserverWake::eProcess,
                "A signalled process handle must wake the observer immediately");
            CloseHandle(signal);
        }
        MSG message {};
        PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE);
        PostThreadMessageW(GetCurrentThreadId(), observerResume, 0, 0);
        check(wait_for_observer(nullptr, 1000, true) == ObserverWake::eResume,
            "The observer must recheck readiness after resume");
        observer_window_proc(nullptr, WM_ENDSESSION, TRUE, 0);
        check(wait_for_observer(nullptr, 1000, false) == ObserverWake::eStop,
            "Session end must cancel even a broker wait");
    }
    wchar_t dwm[] = L"dwm.exe", other[] = L"Vibrance.exe", uppercaseDwm[] = L"DWM.EXE";
    const WTS_PROCESS_INFOW processes[] {
        { 2, 42, dwm, nullptr }, { 1, 123, uppercaseDwm, nullptr },
        { 1, 321, other, nullptr }, { 1, 456, nullptr, nullptr }
    };
    check(liquid_session_compositor(processes, 1) == 123 &&
        liquid_session_compositor(processes, 2) == 42,
        "Compositor lookup must use WTS session IDs without querying protected processes");
    check(liquid_session_compositor(processes, 3) == 0 &&
        liquid_session_compositor({}, 1) == 0,
        "A missing compositor must not use another session's process");
    const WTS_PROCESS_INFOW ambiguous[] {
        { 1, 123, dwm, nullptr }, { 1, 456, dwm, nullptr }
    };
    check(liquid_session_compositor(ambiguous, 1) == 0,
        "Ambiguous compositor candidates must not trigger a sign-out prompt");
    const std::wstring desired(64, L'a'), active(64, L'b');
    check(liquid_runtime_key_valid(desired) && liquid_runtime_key_valid(std::wstring(64, L'0')),
        "Lowercase SHA-256 fingerprints must be accepted");
    check(!liquid_runtime_key_valid(L"short") && !liquid_runtime_key_valid(std::wstring(64, L'z')) &&
        !liquid_runtime_key_valid(std::wstring(64, L'A')),
        "Malformed fingerprints must not be treated as runtime identities");
    LiquidRuntimeStatus report { 123, desired, active, L"staged/extension.dll", L"active/extension.dll" };
    check(liquid_runtime_restart_required(report, 123, desired),
        "A verified staged replacement must identify the older pinned runtime");
    check(!liquid_runtime_restart_required(report, 124, desired),
        "An earlier compositor's report must not request sign-out");
    check(!liquid_runtime_restart_required(report, 0, desired),
        "A missing compositor is not a stale runtime");
    check(!liquid_runtime_restart_required(report, 123, active),
        "Another app generation's report must not request sign-out");
    report.activeKey = desired;
    check(!liquid_runtime_restart_required(report, 123, desired),
        "A matching loaded generation must not request sign-out");
    report.activeKey.clear();
    check(!liquid_runtime_restart_required(report, 123, desired),
        "Unavailable active identity is not proof of an outdated runtime");
    report.activeKey = L"short";
    check(!liquid_runtime_restart_required(report, 123, desired),
        "A short active fingerprint must not request sign-out");
    report.activeKey = std::wstring(64, L'z');
    check(!liquid_runtime_restart_required(report, 123, desired),
        "A non-hexadecimal active fingerprint must not request sign-out");
    report.activeKey = active;
    report.stagedExtension.clear();
    check(!liquid_runtime_restart_required(report, 123, desired),
        "An unstaged update must not request sign-out");
    if (argc > 1)
    {
        const std::filesystem::path directory(argv[1]);
        std::filesystem::create_directories(directory);
        for (const auto* name : liquidRuntimeNames)
        { std::ofstream file(directory / name, std::ios::binary); file << "original"; }
        const auto originalStamp = liquid_runtime_bundle_stamp(directory);
        check(originalStamp.complete && originalStamp == liquid_runtime_bundle_stamp(directory),
            "An unchanged installed bundle must retain its cached fingerprint");
        { std::ofstream file(directory / liquidRuntimeNames[1], std::ios::binary); file << "replacement shader"; }
        check(liquid_runtime_bundle_stamp(directory) != originalStamp,
            "An in-place shader update must invalidate the running app's cached runtime identity");
        report.stagedExtension = L"staged/extension.dll";
        check(write_liquid_runtime_status(directory, report), "Writing a complete runtime report failed");
        const auto restored = read_liquid_runtime_status(directory);
        check(restored.compositorPid == report.compositorPid && restored.requestedKey == desired &&
            restored.activeKey == active && restored.stagedExtension == report.stagedExtension &&
            restored.activeExtension == report.activeExtension, "Runtime status did not round-trip");
        { std::wofstream stream(directory / L"runtime-status.txt"); stream << L"invalid\n"; }
        check(!liquid_runtime_restart_required(read_liquid_runtime_status(directory), 123, desired),
            "A malformed status report must not request sign-out");
    }
    return failures ? 1 : 0;
}
