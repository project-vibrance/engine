// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "../../engine/src/platform/win32/liquid_glass_dwm_startup.h"
#include "../../engine/src/platform/win32/liquid_glass_runtime_identity.h"
#include <taskschd.h>
#include <wrl/client.h>

namespace vibrance::win32::liquid_startup
{
using Microsoft::WRL::ComPtr;

struct TaskString
{
    BSTR value = nullptr;
    ~TaskString() { SysFreeString(value); }
    std::wstring_view view() const { return value ? std::wstring_view(value, SysStringLen(value)) : std::wstring_view {}; }
};

inline bool task_principal_matches_sid(std::wstring_view principal, std::wstring_view sid)
{
    PSID expected = nullptr;
    const std::wstring sidText(sid);
    if (!ConvertStringSidToSidW(sidText.c_str(), &expected)) return false;
    const std::unique_ptr<void, decltype(&LocalFree)> expectedOwner(expected, LocalFree);
    const std::wstring name(principal);
    PSID parsed = nullptr;
    if (ConvertStringSidToSidW(name.c_str(), &parsed))
    {
        const bool matches = EqualSid(expected, parsed);
        LocalFree(parsed);
        return matches;
    }
    DWORD bytes = 0, domainSize = 0;
    SID_NAME_USE type {};
    LookupAccountNameW(nullptr, name.c_str(), nullptr, &bytes, nullptr, &domainSize, &type);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || !bytes) return false;
    std::vector<BYTE> resolved(bytes);
    std::wstring domain(domainSize, L'\0');
    return LookupAccountNameW(nullptr, name.c_str(), resolved.data(), &bytes, domain.data(), &domainSize, &type) &&
        type == SidTypeUser && EqualSid(expected, resolved.data());
}

enum class LegacyTaskMatch { eOther, eVerified, eUnverifiedPrincipal };

inline bool task_call_failed(HRESULT result)
{
    if (SUCCEEDED(result)) return false;
    SetLastError(HRESULT_FACILITY(result) == FACILITY_WIN32 ? HRESULT_CODE(result) : ERROR_GEN_FAILURE);
    return true;
}

inline LegacyTaskMatch inspect_legacy_task(IRegisteredTask* task)
{
    constexpr std::wstring_view prefix = L"Vibrance Liquid Glass ";
    TaskString name, user, path, arguments, security;
    ComPtr<ITaskDefinition> definition;
    ComPtr<IPrincipal> principal;
    ComPtr<IActionCollection> actions;
    ComPtr<IAction> action;
    ComPtr<IExecAction> exec;
    LONG count = 0;
    TASK_LOGON_TYPE logon {};
    TASK_RUNLEVEL_TYPE runLevel {};
    if (FAILED(task->get_Name(&name.value)) || !name.view().starts_with(prefix) ||
        !name.view().substr(prefix.size()).starts_with(L"S-1-5-") ||
        FAILED(task->get_Definition(&definition)) || FAILED(definition->get_Principal(&principal)) ||
        FAILED(principal->get_UserId(&user.value)) ||
        FAILED(principal->get_LogonType(&logon)) || logon != TASK_LOGON_INTERACTIVE_TOKEN ||
        FAILED(principal->get_RunLevel(&runLevel)) || runLevel != TASK_RUNLEVEL_HIGHEST ||
        FAILED(definition->get_Actions(&actions)) || FAILED(actions->get_Count(&count)) || count != 1 ||
        FAILED(actions->get_Item(1, &action)) || FAILED(action.As(&exec)) ||
        FAILED(exec->get_Arguments(&arguments.value)) || arguments.view() != L"--watch" ||
        FAILED(exec->get_Path(&path.value)) || FAILED(task->GetSecurityDescriptor(OWNER_SECURITY_INFORMATION, &security.value)))
        return LegacyTaskMatch::eOther;

    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(security.value, SDDL_REVISION_1,
        &descriptor, nullptr)) return LegacyTaskMatch::eOther;
    PSID owner = nullptr;
    BOOL defaulted = FALSE;
    const bool trusted = GetSecurityDescriptorOwner(descriptor, &owner, &defaulted) && owner &&
        (IsWellKnownSid(owner, WinBuiltinAdministratorsSid) || IsWellKnownSid(owner, WinLocalSystemSid));
    LocalFree(descriptor);
    if (!trusted) return LegacyTaskMatch::eOther;

    const std::filesystem::path executable(path.view());
    const auto directory = executable.parent_path();
    const auto key = directory.filename().wstring();
    if (executable.filename() != observerExecutable || !liquid_runtime_key_valid(key) ||
        directory != installed_directory(key) || bundle_key(directory, true) != key) return LegacyTaskMatch::eOther;

    const auto sid = name.view().substr(prefix.size());
    ComPtr<ITriggerCollection> triggers;
    ComPtr<ITrigger> trigger;
    ComPtr<ILogonTrigger> logonTrigger;
    TaskString triggerUser;
    if (!task_principal_matches_sid(user.view(), sid) || FAILED(definition->get_Triggers(&triggers)) ||
        FAILED(triggers->get_Count(&count)) || count != 1 || FAILED(triggers->get_Item(1, &trigger)) ||
        FAILED(trigger.As(&logonTrigger)) || FAILED(logonTrigger->get_UserId(&triggerUser.value)) ||
        !task_principal_matches_sid(triggerUser.view(), sid)) return LegacyTaskMatch::eUnverifiedPrincipal;
    return LegacyTaskMatch::eVerified;
}

class LegacyTaskMigration
{
public:
    ~LegacyTaskMigration()
    {
        if (!committed_)
            for (const auto& task : disabled_) task->put_Enabled(VARIANT_TRUE);
        disabled_.clear();
        if (SUCCEEDED(com_)) CoUninitialize();
    }

    bool find_verified(std::vector<ComPtr<IRegisteredTask>>& matches)
    {
        if (com_ != RPC_E_CHANGED_MODE && task_call_failed(com_)) return false;
        ComPtr<ITaskService> scheduler;
        ComPtr<ITaskFolder> folder;
        ComPtr<IRegisteredTaskCollection> tasks;
        VARIANT empty {};
        TaskString root;
        root.value = SysAllocString(L"\\");
        LONG count = 0;
        if (task_call_failed(CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&scheduler))) ||
            task_call_failed(scheduler->Connect(empty, empty, empty, empty)) ||
            task_call_failed(scheduler->GetFolder(root.value, &folder)) ||
            task_call_failed(folder->GetTasks(TASK_ENUM_HIDDEN, &tasks)) || task_call_failed(tasks->get_Count(&count))) return false;
        for (LONG index = 1; index <= count; ++index)
        {
            VARIANT item {};
            item.vt = VT_I4;
            item.lVal = index;
            ComPtr<IRegisteredTask> task;
            if (task_call_failed(tasks->get_Item(item, &task))) return false;
            const auto match = inspect_legacy_task(task.Get());
            if (match == LegacyTaskMatch::eUnverifiedPrincipal)
            {
                SetLastError(ERROR_INVALID_OWNER);
                return false;
            }
            if (match == LegacyTaskMatch::eVerified) matches.push_back(std::move(task));
        }
        return true;
    }

    bool disable_for_migration()
    {
        std::vector<ComPtr<IRegisteredTask>> matches;
        if (!find_verified(matches)) return false;
        for (const auto& task : matches)
        {
            VARIANT_BOOL enabled = VARIANT_FALSE;
            if (task_call_failed(task->get_Enabled(&enabled))) return false;
            if (enabled)
            {
                disabled_.push_back(task);
                if (task_call_failed(task->put_Enabled(VARIANT_FALSE))) return false;
            }
            ComPtr<IRunningTaskCollection> running;
            LONG instances = 0;
            if (task_call_failed(task->GetInstances(0, &running)) || task_call_failed(running->get_Count(&instances))) return false;
            if (instances > 0 && task_call_failed(task->Stop(0))) return false;
            const auto deadline = GetTickCount64() + 5000;
            while (instances > 0 && GetTickCount64() < deadline)
            {
                Sleep(100);
                if (task_call_failed(task->GetInstances(0, running.ReleaseAndGetAddressOf())) ||
                    task_call_failed(running->get_Count(&instances))) return false;
            }
            if (instances > 0) { SetLastError(ERROR_TIMEOUT); return false; }
        }
        return true;
    }

    void commit() { committed_ = true; }

private:
    HRESULT com_ = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    std::vector<ComPtr<IRegisteredTask>> disabled_;
    bool committed_ = false;
};
}
