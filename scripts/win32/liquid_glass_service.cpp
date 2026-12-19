// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "../../engine/src/platform/win32/liquid_glass_dwm_session.h"
#include "../../engine/src/platform/win32/liquid_glass_dwm_protocol.h"
#include "../../engine/src/platform/win32/liquid_glass_dwm_windows10_layout.h"
#include "../../engine/src/platform/win32/liquid_glass_service_session.h"
#include "liquid_glass_service_install.h"
#include "liquid_glass_service_policy.h"

#include <algorithm>
#include <fstream>
#include <map>

namespace vibrance::win32::liquid_startup
{
namespace
{
bool native_service_supported()
{
    using RtlGetVersion = LONG(WINAPI*)(OSVERSIONINFOW*);
    const auto getVersion = reinterpret_cast<RtlGetVersion>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
    OSVERSIONINFOW version { sizeof(version) };
    USHORT processMachine = 0, machine = 0;
    return getVersion && getVersion(&version) == 0 && IsWow64Process2(GetCurrentProcess(), &processMachine, &machine) &&
        processMachine == IMAGE_FILE_MACHINE_UNKNOWN && liquid_dwm_native_hooks_allowed(version.dwBuildNumber, machine);
}

void service_log(DWORD session, const char* message, DWORD code = 0)
{
    const auto data = known_folder(FOLDERID_ProgramData);
    if (data.empty()) return;
    std::ofstream log(data / L"VibranceLiquidGlass" / L"service.log", std::ios::app);
    log << GetTickCount64() << " ms; session " << session << "; " << message << "; code " << code << '\n';
}

WinHandle session_token(DWORD session, std::wstring& sid, DWORD& error)
{
    HANDLE primary = nullptr;
    if (!WTSQueryUserToken(session, &primary)) { error = GetLastError(); return {}; }
    WinHandle token(primary);
    sid = token_sid(token.get());
    TOKEN_ELEVATION_TYPE type {};
    DWORD bytes = 0;
    if (sid.empty() || !GetTokenInformation(token.get(), TokenElevationType, &type, sizeof(type), &bytes))
    { error = ERROR_NO_TOKEN; return {}; }

    if (type == TokenElevationTypeLimited)
    {
        TOKEN_LINKED_TOKEN linked {};
        if (!GetTokenInformation(token.get(), TokenLinkedToken, &linked, sizeof(linked), &bytes))
        { error = ERROR_ELEVATION_REQUIRED; return {}; }
        token.reset(linked.LinkedToken);
    }

    TOKEN_ELEVATION elevation {};
    DWORD tokenSession = 0;
    if (token_sid(token.get()) != sid || !GetTokenInformation(token.get(), TokenSessionId, &tokenSession,
            sizeof(tokenSession), &bytes) || tokenSession != session ||
        !GetTokenInformation(token.get(), TokenElevation, &elevation, sizeof(elevation), &bytes) || !elevation.TokenIsElevated)
    { error = ERROR_ELEVATION_REQUIRED; return {}; }

    HANDLE duplicate = nullptr;
    if (!DuplicateTokenEx(token.get(), TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY, nullptr,
        SecurityImpersonation, TokenPrimary, &duplicate)) { error = GetLastError(); return {}; }
    return WinHandle(duplicate);
}

WinHandle publish_session(DWORD session, const std::wstring& sid)
{
    const auto sddl = L"O:SYD:P(A;;GA;;;SY)(A;;GR;;;" + sid + L")";
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &descriptor, nullptr)) return {};
    SECURITY_ATTRIBUTES security { sizeof(security), descriptor, FALSE };
    const auto name = liquid_service_session_name(session);
    WinHandle mapping(CreateFileMappingW(INVALID_HANDLE_VALUE, &security, PAGE_READWRITE, 0, sizeof(DWORD), name.c_str()));
    const DWORD error = GetLastError();
    LocalFree(descriptor);
    if (!mapping || error == ERROR_ALREADY_EXISTS) { SetLastError(error); return {}; }
    auto* version = static_cast<DWORD*>(MapViewOfFile(mapping.get(), FILE_MAP_WRITE, 0, 0, sizeof(DWORD)));
    if (!version) return {};
    *version = liquidServiceSessionVersion;
    UnmapViewOfFile(version);
    return mapping;
}

struct Session
{
    SessionRecovery recovery;
    LONGLONG logon = 0;
    bool present = false;
    WinHandle job, observer, publication;
    HANDLE wait = nullptr;

    void stop()
    {
        if (wait) UnregisterWaitEx(std::exchange(wait, nullptr), INVALID_HANDLE_VALUE);
        publication.reset();
        job.reset();
        observer.reset();
    }

    ~Session() { stop(); }
};

VOID CALLBACK observer_exited(void* event, BOOLEAN) { SetEvent(event); }

DWORD start_session(Session& runtime, DWORD session, const std::filesystem::path& directory, HANDLE wake)
{
    std::wstring sid;
    DWORD error = 0;
    const auto token = session_token(session, sid, error);
    if (!token) return error;
    const auto cache = cache_directory(sid, session);
    if (cache.empty() || !secure_directory(cache.parent_path(), true) || !secure_directory(cache, true))
        return ERROR_ACCESS_DENIED;

    WTSINFOEX_LEVEL1_W info {};
    if (!query_liquid_session(session, info) || !liquid_session_unlocked(info) || info.LogonTime.QuadPart != runtime.logon)
        return ERROR_RETRY;

    auto publication = publish_session(session, sid);
    if (!publication) return GetLastError();
    WinHandle job(CreateJobObjectW(nullptr, nullptr));
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits {};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job || !SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
        return GetLastError();

    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<BYTE> storage(size);
    auto* list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    if (!InitializeProcThreadAttributeList(list, 1, 0, &size)) return GetLastError();
    const std::unique_ptr<std::remove_pointer_t<LPPROC_THREAD_ATTRIBUTE_LIST>, decltype(&DeleteProcThreadAttributeList)>
        attributes(list, DeleteProcThreadAttributeList);
    HANDLE jobHandle = job.get();
    if (!UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, &jobHandle,
        sizeof(jobHandle), nullptr, nullptr)) return GetLastError();

    const auto executable = directory / observerExecutable;
    std::wstring command = L"\"" + executable.wstring() + L"\" --watch";
    wchar_t desktop[] = L"winsta0\\default";
    STARTUPINFOEXW startup {};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.lpDesktop = desktop;
    startup.lpAttributeList = list;
    PROCESS_INFORMATION child {};
    if (!CreateProcessAsUserW(token.get(), executable.c_str(), command.data(), nullptr, nullptr, FALSE,
        CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, directory.c_str(), &startup.StartupInfo, &child))
        return GetLastError();
    CloseHandle(child.hThread);
    WinHandle observer(child.hProcess);
    if (!RegisterWaitForSingleObject(&runtime.wait, observer.get(), observer_exited, wake, INFINITE,
        WT_EXECUTEONLYONCE)) return GetLastError();
    runtime.job = std::move(job);
    runtime.observer = std::move(observer);
    runtime.publication = std::move(publication);
    return ERROR_SUCCESS;
}

DWORD reconcile(std::map<DWORD, Session>& sessions, const std::filesystem::path& directory, HANDLE wake,
    SessionRecovery& enumeration)
{
    const auto now = GetTickCount64();
    if (!enumeration.can_start(now))
        return enumeration.blocked ? INFINITE : static_cast<DWORD>(enumeration.retryAt - now);
    PWTS_SESSION_INFOW list = nullptr;
    DWORD count = 0;
    if (!WTSEnumerateSessionsW(WTS_CURRENT_SERVER_HANDLE, 0, 1, &list, &count))
    {
        service_log(0, "session enumeration failed", GetLastError());
        enumeration.fail(now, false);
        return enumeration.blocked ? INFINITE : static_cast<DWORD>(enumeration.retryAt - now);
    }
    enumeration = {};
    const std::unique_ptr<WTS_SESSION_INFOW, decltype(&WTSFreeMemory)> entries(list, WTSFreeMemory);
    for (auto& item : sessions) item.second.present = false;
    DWORD timeout = INFINITE;
    for (DWORD index = 0; index < count; ++index)
    {
        const auto& entry = list[index];
        const auto id = entry.SessionId;
        if (!id || (entry.State != WTSActive && entry.State != WTSDisconnected)) continue;
        auto& runtime = sessions[id];
        runtime.present = true;
        WTSINFOEX_LEVEL1_W info {};
        const bool known = query_liquid_session(id, info) && info.LogonTime.QuadPart > 0;
        if (known && runtime.logon != info.LogonTime.QuadPart)
        {
            runtime.stop();
            runtime.logon = info.LogonTime.QuadPart;
            runtime.recovery = {};
        }
        if (runtime.observer && WaitForSingleObject(runtime.observer.get(), 0) == WAIT_OBJECT_0)
        {
            DWORD code = ERROR_GEN_FAILURE;
            GetExitCodeProcess(runtime.observer.get(), &code);
            runtime.stop();
            runtime.recovery.fail(now, code == 0 || code == 3 || code == 11 || code == 23);
            service_log(id, "observer exited", code);
        }
        if (known && !liquid_session_unlocked(info)) continue;
        if (!runtime.observer && runtime.recovery.can_start(now))
        {
            const DWORD code = known ? start_session(runtime, id, directory, wake) : ERROR_RETRY;
            if (code != ERROR_SUCCESS) runtime.recovery.fail(now, code == ERROR_ELEVATION_REQUIRED);
            service_log(id, code == ERROR_SUCCESS ? "observer started" : "observer unavailable", code);
        }
        if (!runtime.observer && !runtime.recovery.blocked && runtime.recovery.retryAt > now)
            timeout = std::min(timeout, static_cast<DWORD>(runtime.recovery.retryAt - now));
    }
    std::erase_if(sessions, [](const auto& item) { return !item.second.present; });
    return timeout;
}

struct ServiceContext
{
    SERVICE_STATUS_HANDLE status = nullptr;
    WinHandle stop { CreateEventW(nullptr, TRUE, FALSE, nullptr) };
    WinHandle wake { CreateEventW(nullptr, FALSE, FALSE, nullptr) };
    volatile LONG reconcileNow = 0;

    void report(DWORD state, DWORD error = NO_ERROR) const
    {
        const DWORD controls = SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN | SERVICE_ACCEPT_SESSIONCHANGE |
            SERVICE_ACCEPT_POWEREVENT;
        const bool pending = state == SERVICE_START_PENDING || state == SERVICE_STOP_PENDING;
        SERVICE_STATUS value { SERVICE_WIN32_OWN_PROCESS, state, state == SERVICE_RUNNING ? controls : 0,
            error, 0, pending ? 1u : 0u, pending ? 15000u : 0u };
        SetServiceStatus(status, &value);
    }
};

DWORD WINAPI service_control(DWORD control, DWORD event, void*, void* context)
{
    auto& service = *static_cast<ServiceContext*>(context);
    if (control == SERVICE_CONTROL_STOP || control == SERVICE_CONTROL_SHUTDOWN) SetEvent(service.stop.get());
    else if (control == SERVICE_CONTROL_SESSIONCHANGE ||
        (control == SERVICE_CONTROL_POWEREVENT && event == PBT_APMRESUMEAUTOMATIC))
    {
        InterlockedExchange(&service.reconcileNow, 1);
        SetEvent(service.wake.get());
    }
    return NO_ERROR;
}

void WINAPI service_main(DWORD, wchar_t**)
{
    ServiceContext service;
    service.status = RegisterServiceCtrlHandlerExW(serviceName, service_control, &service);
    if (!service.status) return;
    service.report(SERVICE_START_PENDING);
    DWORD error = NO_ERROR;
    try
    {
        const auto directory = std::filesystem::path(module_path(nullptr)).parent_path();
        if (!service.stop || !service.wake || directory != installed_directory(bundle_key(directory)))
        {
            service.report(SERVICE_STOPPED, ERROR_INVALID_DATA);
            return;
        }
        service.report(SERVICE_RUNNING);
        if (!native_service_supported())
        {
            service_log(0, "Windows or architecture unsupported", ERROR_NOT_SUPPORTED);
            WaitForSingleObject(service.stop.get(), INFINITE);
        }
        else
        {
            std::map<DWORD, Session> sessions;
            SessionRecovery enumeration;
            HANDLE events[] { service.stop.get(), service.wake.get() };
            for (;;)
            {
                if (WaitForSingleObject(service.stop.get(), 0) == WAIT_OBJECT_0) break;
                if (InterlockedExchange(&service.reconcileNow, 0)) enumeration = {};
                const DWORD timeout = reconcile(sessions, directory, service.wake.get(), enumeration);
                const DWORD wait = WaitForMultipleObjects(ARRAYSIZE(events), events, FALSE, timeout);
                if (wait == WAIT_OBJECT_0) break;
                if (wait == WAIT_FAILED) { error = GetLastError(); break; }
            }
            service.report(SERVICE_STOP_PENDING);
            sessions.clear();
        }
    }
    catch (...) { error = ERROR_GEN_FAILURE; }
    service.report(SERVICE_STOPPED, error);
}

bool query_current_elevation(bool& elevated)
{
    HANDLE rawToken = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &rawToken)) return false;
    const WinHandle token(rawToken);
    TOKEN_ELEVATION value {};
    DWORD size = 0;
    if (!GetTokenInformation(token.get(), TokenElevation, &value, sizeof(value), &size)) return false;
    elevated = value.TokenIsElevated != 0;
    return true;
}

int run_approved_management_command(bool install)
{
    const auto executable = module_path(nullptr);
    const auto directory = std::filesystem::path(executable).parent_path();
    SHELLEXECUTEINFOW launch { sizeof(launch) };
    launch.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    launch.lpVerb = L"runas";
    launch.lpFile = executable.c_str();
    launch.lpParameters = install ? L"--install" : L"--uninstall";
    launch.lpDirectory = directory.c_str();
    launch.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&launch))
    {
        const DWORD error = GetLastError();
        service_setup_error(L"requesting administrator approval", error);
        return static_cast<int>(error);
    }
    const WinHandle process(launch.hProcess);
    DWORD result = ERROR_GEN_FAILURE;
    if (process && WaitForSingleObject(process.get(), INFINITE) == WAIT_OBJECT_0 &&
        GetExitCodeProcess(process.get(), &result))
    {
        if (result != ERROR_SUCCESS)
            std::wcerr << L"The approved management command returned Win32 error " << result
                << L". An administrator terminal can show the failing setup step.\n";
        return static_cast<int>(result);
    }
    return ERROR_GEN_FAILURE;
}
}
}

int wmain(int argc, wchar_t** argv)
{
    using namespace vibrance::win32::liquid_startup;
    if (argc == 1)
    {
        SERVICE_TABLE_ENTRYW table[] { { const_cast<wchar_t*>(serviceName), service_main }, { nullptr, nullptr } };
        return StartServiceCtrlDispatcherW(table) ? 0 : static_cast<int>(GetLastError());
    }
    if (argc == 2 && std::wstring_view(argv[1]) == L"--status")
    {
        const ServiceHandle manager(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));
        const ServiceHandle service(manager ? OpenServiceW(manager.get(), serviceName, SERVICE_QUERY_STATUS) : nullptr);
        SERVICE_STATUS_PROCESS status {};
        if (!service || !service_status(service.get(), status)) return static_cast<int>(GetLastError());
        const bool managed = vibrance::win32::liquid_service_manages_session();
        const WinHandle ready(managed ? OpenEventW(SYNCHRONIZE, FALSE, vibrance::win32::liquidDwmReadyName) : nullptr);
        const bool nativeReady = ready && WaitForSingleObject(ready.get(), 0) == WAIT_OBJECT_0;
        const auto* state = !native_service_supported() ? L"unsupported" : nativeReady ? L"ready" :
            managed ? L"managed, native glass unavailable" : L"unavailable";
        std::wcout << L"SCM state " << status.dwCurrentState << L"\nCurrent session " << state << L'\n';
        return 0;
    }
    if (argc == 2 && std::wstring_view(argv[1]) == L"--verify")
    {
        const auto directory = std::filesystem::path(vibrance::win32::module_path(nullptr)).parent_path();
        const auto key = bundle_key(directory);
        if (key.empty()) return ERROR_INVALID_DATA;
        std::wcout << key << '\n';
        return 0;
    }
    if (argc == 2 && std::wstring_view(argv[1]) == L"--migration-status")
    {
        LegacyTaskMigration migration;
        std::vector<ComPtr<IRegisteredTask>> matches;
        if (migration.find_verified(matches))
        {
            std::wcout << L"Verified legacy tasks " << matches.size() << L'\n';
            return 0;
        }
    }
    else if (argc == 2 && (std::wstring_view(argv[1]) == L"--install" || std::wstring_view(argv[1]) == L"--uninstall"))
    {
        const bool install = std::wstring_view(argv[1]) == L"--install";
        if (install && !native_service_supported()) return ERROR_NOT_SUPPORTED;
        bool elevated = false;
        if (!query_current_elevation(elevated))
            service_setup_error(L"checking administrator elevation");
        else if (!elevated) return run_approved_management_command(install);
        else if (!install)
        {
            if (uninstall_service()) return 0;
        }
        else
        {
            const DWORD result = install_service(std::filesystem::path(vibrance::win32::module_path(nullptr)).parent_path());
            if (result == ERROR_SUCCESS)
                std::wcout << L"The service is running. Use --status to check native readiness in this session.\n";
            return static_cast<int>(result);
        }
    }
    else
    {
        std::wcerr << L"VibranceGlassService.exe --install | --status | --verify | --migration-status | --uninstall\n";
        return ERROR_INVALID_PARAMETER;
    }
    const DWORD error = GetLastError();
    std::wcerr << L"Liquid Glass service operation failed (Win32 error " << error << L").\n";
    return error ? static_cast<int>(error) : ERROR_GEN_FAILURE;
}
