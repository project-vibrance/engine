// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include "renderer_recovery.h"
#include "windows_version.h"
#include <vibranceUI/core/logger.h>
#include <vibranceUI/core/windows_renderer_startup.h>

#include <commdlg.h>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>

namespace vibrance::win32
{
namespace
{
std::atomic_bool recovered = false;
thread_local std::string pendingReport;
thread_local std::wstring pendingFailure;
thread_local HWND pendingWindow = nullptr;

void export_report(HWND window, const std::string& report)
{
    std::wstring path(32768u, L'\0');
    constexpr std::wstring_view filename = L"Vibrance-renderer-diagnostics.txt";
    path.replace(0, filename.size(), filename);
    OPENFILENAMEW dialog {};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = window;
    dialog.lpstrFilter = L"Text files (*.txt)\0*.txt\0\0";
    dialog.lpstrFile = path.data();
    dialog.nMaxFile = static_cast<DWORD>(path.size());
    dialog.lpstrDefExt = L"txt";
    dialog.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST;
    if (!GetSaveFileNameW(&dialog))
    {
        if (CommDlgExtendedError())
            MessageBoxW(window, L"Could not open the save dialogue.", L"Export renderer diagnostics", MB_ICONERROR);
        return;
    }
    std::ofstream file(std::filesystem::path(path.c_str()), std::ios::binary);
    file.write(report.data(), static_cast<std::streamsize>(report.size()));
    file.close();
    if (!file)
        MessageBoxW(window, L"Could not save the diagnostic report.", L"Export renderer diagnostics", MB_ICONERROR);
}
}

bool using_vulkan_after_directx_failure() noexcept
{
    return recovered.load(std::memory_order_relaxed);
}

void record_directx_recovery(HWND window, std::string_view operation, std::string_view failure)
{
    if (recovered.exchange(true, std::memory_order_relaxed)) return;
    wchar_t restarted[1024] {};
    const auto length = GetEnvironmentVariableW(rendererRecoveryEnvironment, restarted, ARRAYSIZE(restarted));
    if (!length || length >= ARRAYSIZE(restarted))
    {
        if (failure.empty()) failure = "DirectX 12 renderer initialisation did not complete.";
        pendingFailure = std::filesystem::path(std::u8string(failure.begin(), failure.end())).wstring();
    }
    else
    {
        pendingFailure.assign(restarted, length);
        SetEnvironmentVariableW(rendererRecoveryEnvironment, nullptr);
    }
    const auto detail = std::filesystem::path(pendingFailure).u8string();
    pendingReport = "Vibrance renderer diagnostics\r\n"
        "Window: " + std::string(operation) + "\r\n"
        "Windows build: " + std::to_string(windows_build_number()) + "\r\n"
        "Requested renderer: DirectX 12\r\n"
        "Active renderer: Vulkan\r\n"
        "DirectX 12 error: " + std::string(detail.begin(), detail.end()) + "\r\n";
    pendingWindow = window;
    Logger::fetch_logger()->warning(pendingReport);
}

void show_renderer_recovery_dialogue()
{
    if (pendingReport.empty()) return;
    auto report = std::exchange(pendingReport, {});
    const HWND window = IsWindow(pendingWindow) ? pendingWindow : nullptr;
    const auto message = L"Vibrance is running with Vulkan.\n\n" + pendingFailure +
        L"\n\nWould you like to export the error as a text file?";
    if (MessageBoxW(window, message.c_str(), L"DirectX 12 could not start",
            MB_YESNO | MB_ICONWARNING | MB_SETFOREGROUND) == IDYES)
        export_report(window, report);
}
}
