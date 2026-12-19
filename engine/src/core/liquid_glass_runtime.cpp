// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include <vibranceUI/core/liquid_glass_runtime.h>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "../platform/win32/liquid_glass_runtime_identity.h"
#include "../platform/win32/liquid_glass_dwm_session.h"
#include "../platform/win32/liquid_glass_service_session.h"
#include <sddl.h>
#include <shlobj.h>
#include <atomic>
#include <memory>
#include <thread>

namespace
{
using WinHandle = std::unique_ptr<void, decltype([](HANDLE handle) { CloseHandle(handle); })>;
using ChangeWatch = std::unique_ptr<void, decltype([](HANDLE handle) { FindCloseChangeNotification(handle); })>;

ChangeWatch watch_directory(const std::filesystem::path& directory, DWORD filter)
{
    const HANDLE watch = FindFirstChangeNotificationW(directory.c_str(), FALSE, filter);
    return ChangeWatch(watch != INVALID_HANDLE_VALUE ? watch : nullptr);
}

std::filesystem::path runtime_status_directory()
{
    DWORD session = 0;
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &session) || !session) return {};
    PWSTR root = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_ProgramData, 0, nullptr, &root))) return {};
    const std::filesystem::path directory(root);
    CoTaskMemFree(root);
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return {};
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    std::vector<BYTE> bytes(size);
    LPWSTR sid = nullptr;
    if (GetTokenInformation(token, TokenUser, bytes.data(), size, &size))
        ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(bytes.data())->User.Sid, &sid);
    CloseHandle(token);
    if (!sid) return {};
    const auto result = directory / L"VibranceLiquidGlass" / sid / std::to_wstring(session);
    LocalFree(sid);
    return result;
}

class RuntimeStatusMonitor
{
public:
    RuntimeStatusMonitor() : stop_(CreateEventW(nullptr, TRUE, FALSE, nullptr))
    {
        if (stop_) worker_ = std::thread([this] { run(); });
    }
    ~RuntimeStatusMonitor()
    {
        if (worker_.joinable())
        {
            SetEvent(stop_.get());
            worker_.join();
        }
    }
    bool restart_required() const noexcept { return restartRequired_.load(std::memory_order_relaxed); }
private:
    void run() noexcept
    {
        try
        {
            using namespace vibrance::win32;
            const auto directory = runtime_status_directory();
            if (directory.empty()) return;
            constexpr DWORD fileChanges = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE |
                FILE_NOTIFY_CHANGE_SIZE;
            std::filesystem::file_time_type checkedWriteTime {};
            LiquidRuntimeStatus checkedReport;
            std::wstring verifiedStagedKey;
            ChangeWatch statusWatch;
            bool watchingParent = false;
            WinHandle compositor;
            DWORD watchedPid = 0;
            for (;;)
            {
                if (!statusWatch)
                {
                    statusWatch = watch_directory(directory, fileChanges);
                    watchingParent = !statusWatch;
                    auto parent = directory.parent_path();
                    for (unsigned level = 0; level < 3 && !statusWatch; ++level, parent = parent.parent_path())
                        statusWatch = watch_directory(parent, FILE_NOTIFY_CHANGE_DIR_NAME);
                }
                std::error_code error;
                const auto writeTime = std::filesystem::last_write_time(directory / L"runtime-status.txt", error);
                if (!error && writeTime != checkedWriteTime)
                {
                    const auto report = read_liquid_runtime_status(directory);
                    const auto staged = directory / L"runtime" / report.requestedKey / liquidRuntimeNames[0];
                    const auto stagedKey = liquid_runtime_key_valid(report.requestedKey) && report.stagedExtension == staged ?
                        liquid_runtime_key(report.stagedExtension) : std::wstring {};
                    const auto afterRead = std::filesystem::last_write_time(directory / L"runtime-status.txt", error);
                    if (!error && afterRead == writeTime)
                    {
                        checkedReport = report;
                        verifiedStagedKey = stagedKey;
                        checkedWriteTime = writeTime;
                    }
                    else error = std::make_error_code(std::errc::resource_unavailable_try_again);
                }
                bool pending = !error && verifiedStagedKey == checkedReport.requestedKey &&
                    liquid_runtime_restart_required(checkedReport, checkedReport.compositorPid, checkedReport.requestedKey) &&
                    liquid_service_manages_session();
                if (pending && (!compositor || watchedPid != checkedReport.compositorPid))
                {
                    watchedPid = liquid_session_compositor();
                    pending = watchedPid == checkedReport.compositorPid;
                    compositor.reset(pending ? OpenProcess(SYNCHRONIZE, FALSE, watchedPid) : nullptr);
                    if (compositor && WaitForSingleObject(compositor.get(), 0) != WAIT_TIMEOUT)
                        pending = false;
                }
                if (!pending) compositor.reset();
                restartRequired_.store(pending, std::memory_order_relaxed);

                HANDLE handles[3] { stop_.get() };
                DWORD count = 1;
                if (statusWatch) handles[count++] = statusWatch.get();
                if (compositor) handles[count++] = compositor.get();
                const DWORD wake = WaitForMultipleObjects(count, handles, FALSE, 60000);
                if (wake == WAIT_OBJECT_0) return;
                if (wake == WAIT_TIMEOUT)
                {
                    statusWatch.reset();
                    continue;
                }
                if (wake >= WAIT_OBJECT_0 + count) break;
                const HANDLE signalled = handles[wake - WAIT_OBJECT_0];
                if (signalled == compositor.get())
                {
                    compositor.reset();
                    restartRequired_.store(false, std::memory_order_relaxed);
                }
                else if (watchingParent || !FindNextChangeNotification(signalled)) statusWatch.reset();
            }
        }
        catch (...) {}
        restartRequired_.store(false, std::memory_order_relaxed);
    }
    std::atomic<bool> restartRequired_ { false };
    WinHandle stop_;
    std::thread worker_;
};
}
#endif

bool vibrance::liquid_glass_runtime_restart_required() noexcept
{
#if defined(_WIN32)
    try { static RuntimeStatusMonitor monitor; return monitor.restart_required(); }
    catch (...) { return false; }
#else
    return false;
#endif
}
