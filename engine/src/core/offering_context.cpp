// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include <vibranceUI/core/offering_context.h>
#include <vibranceUI/core/process.h>

#include <string>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <vibranceUI/core/windows_diagnostic_paths.h>
#else
#include <dlfcn.h>
#endif

namespace vibrance
{
#if defined(_WIN32)
bool set_offering_library(const std::filesystem::path& library)
{
    return SetEnvironmentVariableW(offering_library_environment, library.empty() ? nullptr : library.c_str()) != 0;
}
#endif

std::filesystem::path module_directory(const void* moduleAddress)
{
#if defined(_WIN32)
    HMODULE module = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(moduleAddress), &module))
    {
        std::wstring path(32768, L'\0');
        const auto length = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
        if (length && length < path.size())
        {
            path.resize(length);
            return std::filesystem::path(path).parent_path();
        }
    }
#else
    Dl_info module {};
    if (dladdr(moduleAddress, &module) && module.dli_fname)
        return std::filesystem::path(module.dli_fname).parent_path();
#endif
    return {};
}

bool relaunch_offering(int argc, char* argv[])
{
#if defined(_WIN32)
    using windows_diagnostic_paths::environment_path;
    if (const auto library = environment_path(offering_library_environment); !library.empty())
    {
        int count = 0;
        const auto original = CommandLineToArgvW(GetCommandLineW(), &count);
        const std::filesystem::path originalLauncher = original && count > 0 ? original[0] : L"";
        const bool explicitLaunch = original && count >= 3 &&
            (std::wstring_view(original[1]) == L"--app" || std::wstring_view(original[1]) == L"--offering");
        if (original) LocalFree(original);

        auto launcher = environment_path(offering_launcher_environment);
        std::error_code error;
        if (originalLauncher.is_absolute() && std::filesystem::is_regular_file(originalLauncher, error))
        {
            if (explicitLaunch) return relaunch_current_process(argc, argv);
            if (launcher.empty()) launcher = originalLauncher;
        }
        if (launcher.empty())
            launcher = current_executable_path();
        if (launcher.empty()) return false;
        std::wstring command = L"\"" + launcher.native() + L"\" --app \"" + library.native() + L"\"";
        STARTUPINFOW startup { sizeof(startup) };
        PROCESS_INFORMATION process {};
        if (!CreateProcessW(launcher.c_str(), command.data(), nullptr, nullptr, FALSE,
                CREATE_NEW_PROCESS_GROUP, nullptr, launcher.parent_path().c_str(), &startup, &process))
            return false;
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        return true;
    }
#endif
    return relaunch_current_process(argc, argv);
}
}
