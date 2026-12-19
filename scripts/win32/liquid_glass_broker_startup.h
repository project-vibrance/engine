// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "../../engine/src/platform/win32/liquid_glass_dwm_startup.h"
#include "../../engine/src/platform/win32/liquid_glass_dwm_session.h"
#include "../../engine/src/platform/win32/liquid_glass_dwm_protocol.h"
#include "../../engine/src/platform/win32/liquid_glass_runtime_identity.h"
#include "liquid_glass_observer_wait.h"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>

namespace vibrance::win32::liquid_startup
{
inline const wchar_t* exit_description(DWORD code)
{
    switch (code)
    {
    case 0: return L"Native Liquid Glass is ready.";
    case 3: return L"Runtime files, cache access or permissions are unavailable.";
    case 4: return L"Matching Microsoft DWM symbols are unavailable. Check symbol-server access and dbghelp.dll/symsrv.dll.";
    case 5: return L"No compositor was found in the interactive session.";
    case 8: return L"Windows denied access to DWM; check elevation and device security policy.";
    case 9: return L"DWM could not load the extension; check runtime permissions, dependencies and device security policy.";
    case 10: return L"The extension loaded but its hooks did not become ready. This DWM layout may be unsupported.";
    case 11: return L"The helper requires an elevated administrator token.";
    case 16: return L"Startup is deferred until the unlocked interactive desktop is ready.";
    case 23: return L"This Windows build or process architecture does not support the native extension.";
    case static_cast<DWORD>(LiquidDwmSymbolStatus::eRendererLayoutUnsupported):
        return L"The matching DWM PDB lacks the required renderer interfaces. Composition glass remains available.";
    case 26: return L"The Liquid Glass observer could not continue. The service can retry the observer.";
    case ERROR_TIMEOUT: return L"The Liquid Glass broker exceeded its startup time limit.";
    case liquidRuntimeRestartRequired: return L"A replacement Liquid Glass runtime is staged. Sign out of Windows and sign back in to release the older pinned runtime.";
    default: return L"Liquid Glass broker startup failed; see the output above.";
    }
}

inline constexpr DWORD observerFailure = 26;
inline constexpr unsigned brokerAttemptLimit = 3;

using ObserverHandle = std::unique_ptr<void, decltype([](HANDLE handle) {
    if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
})>;

inline DWORD report_observer_failure(const std::filesystem::path& log, const char* stage)
{
    const DWORD error = GetLastError();
    std::ofstream report(log, std::ios::app);
    report << "\nObserver failure (" << stage << "); Win32 error: " << error << "\n";
    return observerFailure;
}

inline std::optional<DWORD> run_observed_broker(const std::filesystem::path& executable,
    const std::filesystem::path& log)
{
    SECURITY_ATTRIBUTES inherit { sizeof(inherit), nullptr, TRUE };
    const ObserverHandle output(CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
        &inherit, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
    const ObserverHandle input(CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
        &inherit, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (output.get() == INVALID_HANDLE_VALUE || input.get() == INVALID_HANDLE_VALUE) return 3;

    const ObserverHandle job(CreateJobObjectW(nullptr, nullptr));
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits {};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job || !SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
        return report_observer_failure(log, "broker job");

    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 2, 0, &size);
    std::vector<BYTE> storage(size);
    auto* attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    if (!InitializeProcThreadAttributeList(attributes, 2, 0, &size))
        return report_observer_failure(log, "broker attributes");
    const std::unique_ptr<std::remove_pointer_t<LPPROC_THREAD_ATTRIBUTE_LIST>,
        decltype(&DeleteProcThreadAttributeList)> attributeGuard(attributes, DeleteProcThreadAttributeList);
    HANDLE jobHandle = job.get();
    HANDLE streams[] { input.get(), output.get() };
    if (!UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST,
            &jobHandle, sizeof(jobHandle), nullptr, nullptr) ||
        !UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
            streams, sizeof(streams), nullptr, nullptr)) return report_observer_failure(log, "broker handles");

    const auto directory = executable.parent_path();
    std::wstring command = L"\"" + executable.wstring() + L"\" --initialise";
    STARTUPINFOEXW startup {};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = input.get();
    startup.StartupInfo.hStdOutput = startup.StartupInfo.hStdError = output.get();
    startup.lpAttributeList = attributes;
    PROCESS_INFORMATION child {};
    if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, directory.c_str(), &startup.StartupInfo, &child))
        return report_observer_failure(log, "broker launch");
    CloseHandle(child.hThread);
    const ObserverHandle process(child.hProcess);
    const auto result = wait_for_observer(process.get(), 300000, false);
    if (result == ObserverWake::eStop) return std::nullopt;
    if (result == ObserverWake::eTimeout)
    {
        TerminateJobObject(job.get(), ERROR_TIMEOUT);
        WaitForSingleObject(process.get(), 5000);
        return ERROR_TIMEOUT;
    }
    DWORD code = 0;
    if (result != ObserverWake::eProcess || !GetExitCodeProcess(process.get(), &code))
        return report_observer_failure(log, "broker wait");
    return code;
}

inline int watch_session(DWORD (*findDwm)())
{
    const auto executable = std::filesystem::path(module_path(nullptr)).parent_path() / bundleNames[0];
    const auto cache = cache_directory();
    if (cache.empty()) return 3;
    DWORD session = 0;
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &session) || !session) return 3;
    const auto log = cache / L"broker.log";
    const auto fail = [&](const char* stage) { return static_cast<int>(report_observer_failure(log, stage)); };

    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;SY)(A;;GA;;;BA)",
        SDDL_REVISION_1, &descriptor, nullptr)) return fail("mutex security");
    SECURITY_ATTRIBUTES security { sizeof(security), descriptor, FALSE };
    const ObserverHandle singleton(CreateMutexW(&security, FALSE, L"Local\\VibranceLiquidGlassObserver"));
    const DWORD mutexError = GetLastError();
    LocalFree(descriptor);
    if (mutexError == ERROR_ALREADY_EXISTS) return 0;
    if (!singleton) { SetLastError(mutexError); return fail("session mutex"); }

    const HINSTANCE instance = GetModuleHandleW(nullptr);
    const WNDCLASSW windowClass { .lpfnWndProc = observer_window_proc, .hInstance = instance,
        .lpszClassName = L"VibranceLiquidGlassObserver" };
    if (!RegisterClassW(&windowClass)) return fail("window class");
    const std::unique_ptr<std::remove_pointer_t<HWND>, decltype(&DestroyWindow)> window(
        CreateWindowExW(WS_EX_TOOLWINDOW, windowClass.lpszClassName, L"", WS_POPUP,
            0, 0, 0, 0, nullptr, nullptr, instance, nullptr), DestroyWindow);
    if (!window) return fail("session window");

    ObserverHandle compositor;
    DWORD pid = 0;
    DWORD retiredPid = 0;
    unsigned attempts = 0;
    bool validated = false;
    bool parked = false;
    ULONGLONG retryAt = 0;
    ULONGLONG readinessUntil = GetTickCount64() + 15000;
    for (;;)
    {
        if (!compositor)
        {
            const DWORD found = findDwm();
            const DWORD current = found != retiredPid ? found : 0;
            if (current != pid)
            {
                pid = current;
                attempts = 0;
                validated = parked = false;
                retryAt = 0;
            }
            if (pid) compositor.reset(OpenProcess(SYNCHRONIZE, FALSE, pid));
        }

        const auto now = GetTickCount64();
        DWORD timeout = compositor ? 60000 : pid ? 30000 : now < readinessUntil ? 1000 : 15000;
        if (pid && !parked && attempts < brokerAttemptLimit)
        {
            if (now < retryAt) timeout = std::min(timeout, static_cast<DWORD>(retryAt - now));
            else
            {
                ObserverHandle ready(OpenEventW(SYNCHRONIZE, FALSE, liquidDwmReadyName));
                const bool running = ready && WaitForSingleObject(ready.get(), 0) == WAIT_OBJECT_0;
                ready.reset();
                if (!running || !validated)
                {
                    WTSINFOEX_LEVEL1_W info {};
                    if (!query_liquid_session(session, info) || !liquid_session_unlocked(info)) timeout = 15000;
                    else if (fullscreen_active()) timeout = 5000;
                    else
                    {
                        ++attempts;
                        const auto result = run_observed_broker(executable, log);
                        if (!result) return 0;
                        const DWORD code = *result;
                        std::ofstream report(log, std::ios::app);
                        report << "\nBroker exit code: " << code << "; DWM process: " << pid
                            << "; attempt: " << attempts << "\n";
                        const std::wstring description = exit_description(code);
                        for (const wchar_t character : description) report.put(static_cast<char>(character));
                        report << "\n";
                        if (code == observerFailure) return static_cast<int>(observerFailure);
                        if (code == 0) { attempts = 0; validated = true; }
                        if (code == 16) --attempts;
                        parked = code == 11 || code == 23 || code == liquidRuntimeRestartRequired ||
                            code == static_cast<DWORD>(LiquidDwmSymbolStatus::eRendererLayoutUnsupported);
                        const bool transient = code == 3 || code == 4 || code == 8 || code == 15;
                        timeout = code == 5 ? 1000 : code == 16 ? 5000 : transient ? 300000 : 60000;
                        retryAt = GetTickCount64() + timeout;
                    }
                }
            }
        }
        switch (wait_for_observer(compositor.get(), timeout, true))
        {
        case ObserverWake::eProcess:
            compositor.reset();
            retiredPid = pid;
            readinessUntil = GetTickCount64() + 15000;
            break;
        case ObserverWake::eStop: return 0;
        case ObserverWake::eFailure: return fail("session wait");
        default: break;
        }
    }
}

inline void report_startup_failure()
{
    const auto cache = cache_directory();
    if (cache.empty()) return;
    std::ifstream log(cache / L"broker.log");
    std::string line;
    unsigned count = 0;
    while (count++ < 80 && std::getline(log, line))
        std::wcout << std::wstring(line.begin(), line.end()) << L'\n';
}
}
