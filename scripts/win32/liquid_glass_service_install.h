// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "liquid_glass_legacy_tasks.h"
#include <iostream>

namespace vibrance::win32::liquid_startup
{
using ServiceHandle = std::unique_ptr<std::remove_pointer_t<SC_HANDLE>, decltype([](SC_HANDLE handle) {
    CloseServiceHandle(handle);
})>;

inline bool service_setup_error(const wchar_t* operation, DWORD error = GetLastError())
{
    if (!error) error = ERROR_GEN_FAILURE;
    std::wcerr << L"Liquid Glass setup failed while " << operation << L" (Win32 error " << error << L").\n";
    SetLastError(error);
    return false;
}

inline bool service_status(SC_HANDLE service, SERVICE_STATUS_PROCESS& status)
{
    DWORD bytes = 0;
    return QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO, reinterpret_cast<BYTE*>(&status),
        sizeof(status), &bytes) != FALSE;
}

inline bool wait_for_service(SC_HANDLE service, DWORD state)
{
    const auto deadline = GetTickCount64() + 10000;
    do
    {
        SERVICE_STATUS_PROCESS status {};
        if (!service_status(service, status)) return false;
        if (status.dwCurrentState == state) return true;
        if (state == SERVICE_RUNNING && status.dwCurrentState == SERVICE_STOPPED)
        {
            SetLastError(status.dwWin32ExitCode ? status.dwWin32ExitCode : ERROR_SERVICE_NOT_ACTIVE);
            return false;
        }
        Sleep(100);
    } while (GetTickCount64() < deadline);
    SetLastError(ERROR_TIMEOUT);
    return false;
}

inline bool stop_service(SC_HANDLE service)
{
    SERVICE_STATUS_PROCESS running {};
    if (!service_status(service, running)) return false;
    if (running.dwCurrentState == SERVICE_STOPPED) return true;
    SERVICE_STATUS status {};
    return (running.dwCurrentState == SERVICE_STOP_PENDING || ControlService(service, SERVICE_CONTROL_STOP, &status) ||
        GetLastError() == ERROR_SERVICE_NOT_ACTIVE) && wait_for_service(service, SERVICE_STOPPED);
}

struct ServiceConfiguration
{
    std::wstring command;
    DWORD start = 0;
};

inline bool read_owned_service(SC_HANDLE service, ServiceConfiguration& configuration)
{
    DWORD size = 0;
    QueryServiceConfigW(service, nullptr, 0, &size);
    if (!size) return false;
    std::vector<BYTE> bytes(size);
    auto* config = reinterpret_cast<QUERY_SERVICE_CONFIGW*>(bytes.data());
    if (!QueryServiceConfigW(service, config, size, &size)) return false;
    configuration = { config->lpBinaryPathName, config->dwStartType };
    const auto& command = configuration.command;
    if (config->dwServiceType != SERVICE_WIN32_OWN_PROCESS ||
        _wcsicmp(config->lpServiceStartName, L"LocalSystem") != 0 || command.size() < 3 ||
        command.front() != L'"' || command.back() != L'"' || command.find(L'"', 1) != command.size() - 1)
    { SetLastError(ERROR_INVALID_OWNER); return false; }
    const std::filesystem::path executable(command.substr(1, command.size() - 2));
    const auto directory = executable.parent_path();
    const auto key = directory.filename().wstring();
    const bool owned = executable.filename() == serviceExecutable && liquid_runtime_key_valid(key) &&
        directory == installed_directory(key);
    if (!owned) SetLastError(ERROR_INVALID_OWNER);
    return owned;
}

inline bool protect_existing_runtime_file(const std::filesystem::path& path, PSECURITY_DESCRIPTOR descriptor)
{
    const DWORD flags = GetFileAttributesW(path.c_str());
    if (flags == INVALID_FILE_ATTRIBUTES) return false;
    if (flags & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))
    { SetLastError(ERROR_INVALID_DATA); return false; }
    return trusted_runtime_owner(path) && SetFileSecurityW(path.c_str(),
        DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, descriptor);
}

inline bool copy_runtime_file(const std::filesystem::path& source, const std::filesystem::path& target,
    PSECURITY_DESCRIPTOR descriptor)
{
    const DWORD existing = GetFileAttributesW(target.c_str());
    if (existing != INVALID_FILE_ATTRIBUTES) return protect_existing_runtime_file(target, descriptor);
    if (GetLastError() != ERROR_FILE_NOT_FOUND) return false;

    const WinHandle input(CreateFileW(source.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    if (input.get() == INVALID_HANDLE_VALUE) return false;
    BY_HANDLE_FILE_INFORMATION info {};
    if (!GetFileInformationByHandle(input.get(), &info)) return false;
    if (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))
    { SetLastError(ERROR_INVALID_DATA); return false; }

    auto temporary = target;
    temporary += L".pending-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
    SECURITY_ATTRIBUTES security { sizeof(security), descriptor, FALSE };
    WinHandle output(CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, &security, CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL, nullptr));
    if (output.get() == INVALID_HANDLE_VALUE) return false;

    DWORD error = ERROR_SUCCESS;
    std::array<BYTE, 65536> buffer {};
    for (;;)
    {
        DWORD read = 0, written = 0;
        if (!ReadFile(input.get(), buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr))
        { error = GetLastError(); break; }
        if (!read) break;
        if (!WriteFile(output.get(), buffer.data(), read, &written, nullptr))
        { error = GetLastError(); break; }
        if (written != read) { error = ERROR_WRITE_FAULT; break; }
    }
    output.reset();
    if (error == ERROR_SUCCESS && MoveFileExW(temporary.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH))
        return trusted_runtime_owner(target);
    if (error == ERROR_SUCCESS) error = GetLastError();
    DeleteFileW(temporary.c_str());
    if (error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS) return protect_existing_runtime_file(target, descriptor);
    SetLastError(error);
    return false;
}

inline std::filesystem::path stage_service_bundle(const std::filesystem::path& source)
{
    const auto key = bundle_key(source);
    const auto directory = installed_directory(key);
    const auto data = known_folder(FOLDERID_ProgramData);
    if (directory.empty() || data.empty())
    {
        service_setup_error(L"locating the complete service bundle and Windows installation directories", ERROR_INVALID_DATA);
        return {};
    }
    if (!secure_directory(directory.parent_path()) || !secure_directory(directory))
    {
        service_setup_error(L"securing the runtime directory in Program Files");
        return {};
    }
    if (!secure_directory(data / L"VibranceLiquidGlass"))
    {
        service_setup_error(L"securing the service data directory in ProgramData");
        return {};
    }

    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
        L"O:BAG:BAD:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;GRGX;;;BU)(A;;GRGX;;;S-1-5-90-0)",
        SDDL_REVISION_1, &descriptor, nullptr))
    {
        service_setup_error(L"creating protected runtime file permissions");
        return {};
    }
    const std::unique_ptr<void, decltype(&LocalFree)> security(descriptor, LocalFree);
    for (const auto* file : bundleNames)
    {
        if (!copy_runtime_file(source / file, directory / file, descriptor))
        {
            const DWORD error = GetLastError();
            const auto operation = std::wstring(L"deploying ") + file;
            service_setup_error(operation.c_str(), error);
            return {};
        }
    }
    if (bundle_key(directory) != key)
    {
        service_setup_error(L"verifying the deployed runtime bundle", ERROR_INVALID_DATA);
        return {};
    }
    return directory;
}

inline bool configure_service(SC_HANDLE service)
{
    wchar_t text[] = L"Manages the Windows Liquid Glass composition runtime for vibranceUI applications.";
    SERVICE_DESCRIPTIONW description { text };
    wchar_t privileges[] = L"SeTcbPrivilege\0SeAssignPrimaryTokenPrivilege\0SeIncreaseQuotaPrivilege\0"
        L"SeCreateGlobalPrivilege\0SeChangeNotifyPrivilege\0";
    SERVICE_REQUIRED_PRIVILEGES_INFOW required { privileges };
    SC_ACTION retry[] { { SC_ACTION_RESTART, 60000 }, { SC_ACTION_RESTART, 300000 }, { SC_ACTION_NONE, 0 } };
    SERVICE_FAILURE_ACTIONSW failures { 86400, nullptr, nullptr, ARRAYSIZE(retry), retry };
    SERVICE_FAILURE_ACTIONS_FLAG abnormal { TRUE };
    PSECURITY_DESCRIPTOR security = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
        L"D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;LCRC;;;AU)", SDDL_REVISION_1, &security, nullptr))
        return service_setup_error(L"building the service access policy");
    const bool secured = SetServiceObjectSecurity(service, DACL_SECURITY_INFORMATION, security) != FALSE;
    const DWORD securityError = GetLastError();
    LocalFree(security);
    if (!secured) return service_setup_error(L"applying the service access policy", securityError);
    if (!ChangeServiceConfig2W(service, SERVICE_CONFIG_DESCRIPTION, &description) ||
        !ChangeServiceConfig2W(service, SERVICE_CONFIG_REQUIRED_PRIVILEGES_INFO, &required))
        return service_setup_error(L"applying the service privilege configuration");
    if (!ChangeServiceConfig2W(service, SERVICE_CONFIG_FAILURE_ACTIONS, &failures) ||
        !ChangeServiceConfig2W(service, SERVICE_CONFIG_FAILURE_ACTIONS_FLAG, &abnormal))
        return service_setup_error(L"configuring service recovery");
    return true;
}

inline DWORD install_service(const std::filesystem::path& source)
{
    const auto fail = [](const wchar_t* operation) -> DWORD {
        const DWORD error = GetLastError();
        if (operation) service_setup_error(operation, error);
        return error ? error : ERROR_GEN_FAILURE;
    };
    constexpr DWORD access = SERVICE_QUERY_CONFIG | SERVICE_CHANGE_CONFIG | SERVICE_QUERY_STATUS |
        SERVICE_START | SERVICE_STOP | DELETE | WRITE_DAC;
    const ServiceHandle manager(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT | SC_MANAGER_CREATE_SERVICE));
    if (!manager) return fail(L"opening Service Control Manager for installation");
    const auto directory = stage_service_bundle(source);
    if (directory.empty()) return fail(nullptr);
    const auto command = L"\"" + (directory / serviceExecutable).wstring() + L"\"";

    ServiceHandle service(OpenServiceW(manager.get(), serviceName, access));
    ServiceConfiguration previous;
    SERVICE_STATUS_PROCESS originalStatus {};
    const bool existing = static_cast<bool>(service);
    if (existing)
    {
        if (!read_owned_service(service.get(), previous) || !service_status(service.get(), originalStatus))
            return fail(L"checking the existing service registration");
    }
    else
    {
        if (GetLastError() != ERROR_SERVICE_DOES_NOT_EXIST)
            return fail(L"opening the existing service registration");
        service.reset(CreateServiceW(manager.get(), serviceName, L"vibranceUI Liquid Glass Runtime", access,
            SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL, command.c_str(),
            nullptr, nullptr, nullptr, nullptr, nullptr));
        if (!service) return fail(L"registering the service");
    }

    LegacyTaskMigration migration;
    if (!migration.disable_for_migration())
    {
        const DWORD error = fail(L"disabling verified legacy tasks");
        if (!existing) DeleteService(service.get());
        return error;
    }
    const bool configured = (stop_service(service.get()) || service_setup_error(L"stopping the previous service")) &&
        configure_service(service.get()) &&
        (ChangeServiceConfigW(service.get(), SERVICE_NO_CHANGE, SERVICE_AUTO_START, SERVICE_NO_CHANGE,
            command.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr, nullptr) ||
            service_setup_error(L"setting automatic service startup")) &&
        (StartServiceW(service.get(), 0, nullptr) || service_setup_error(L"starting the service")) &&
        (wait_for_service(service.get(), SERVICE_RUNNING) || service_setup_error(L"waiting for the service to run"));
    if (configured)
    {
        migration.commit();
        return ERROR_SUCCESS;
    }

    const DWORD error = fail(nullptr);
    if (stop_service(service.get()))
    {
        if (!existing) DeleteService(service.get());
        else if (ChangeServiceConfigW(service.get(), SERVICE_NO_CHANGE, previous.start, SERVICE_NO_CHANGE,
            previous.command.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr, nullptr) &&
            originalStatus.dwCurrentState == SERVICE_RUNNING) StartServiceW(service.get(), 0, nullptr);
    }
    else migration.commit();
    return error;
}

inline bool uninstall_service()
{
    const ServiceHandle manager(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));
    if (!manager) return false;
    const ServiceHandle service(OpenServiceW(manager.get(), serviceName, SERVICE_QUERY_CONFIG | SERVICE_QUERY_STATUS |
        SERVICE_STOP | DELETE));
    if (!service && GetLastError() != ERROR_SERVICE_DOES_NOT_EXIST) return false;
    if (service)
    {
        ServiceConfiguration configuration;
        if (!read_owned_service(service.get(), configuration) || !stop_service(service.get()) ||
            !DeleteService(service.get())) return false;
    }

    const auto programFiles = known_folder(FOLDERID_ProgramFiles);
    if (programFiles.empty()) return true;
    const auto root = programFiles / L"VibranceLiquidGlass";
    const DWORD rootAttributes = GetFileAttributesW(root.c_str());
    if (rootAttributes == INVALID_FILE_ATTRIBUTES || (rootAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) return true;
    std::error_code error;
    for (std::filesystem::directory_iterator item(root, error), end; !error && item != end; item.increment(error))
    {
        const auto directory = item->path();
        const auto key = directory.filename().wstring();
        if (!liquid_runtime_key_valid(key)) continue;
        const DWORD attributes = GetFileAttributesW(directory.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY) ||
            (attributes & FILE_ATTRIBUTE_REPARSE_POINT) || bundle_key(directory) != key) continue;
        bool removed = true;
        for (const auto* file : bundleNames)
        {
            const auto target = directory / file;
            removed = DeleteFileW(target.c_str()) && removed;
        }
        if (removed) RemoveDirectoryW(directory.c_str());
        else std::wcerr << L"Some protected component files are still in use or could not be removed.\n";
    }
    return true;
}
}
