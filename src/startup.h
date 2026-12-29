#pragma once
#include <taskschd.h>
#include <sddl.h>
#include <wrl/client.h>
#pragma comment(lib,"taskschd.lib")

namespace startup {
using Microsoft::WRL::ComPtr;
constexpr wchar_t TaskName[]=L"TinyLaunch.Logon";

struct Bstr {
    BSTR value;
    explicit Bstr(const wchar_t* text):value(SysAllocString(text)) {}
    ~Bstr() { SysFreeString(value); }
    operator BSTR() const { return value; }
};

inline bool Root(ComPtr<ITaskFolder>& folder) {
    ComPtr<ITaskService> service;
    if(FAILED(CoCreateInstance(CLSID_TaskScheduler,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(service.GetAddressOf())))) return false;
    VARIANT empty{};
    if(FAILED(service->Connect(empty,empty,empty,empty))) return false;
    Bstr path(L"\\");
    return SUCCEEDED(service->GetFolder(path,folder.GetAddressOf()));
}

inline std::wstring CurrentUserSid() {
    HANDLE token=nullptr;
    if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token)) return {};
    DWORD bytes=0; GetTokenInformation(token,TokenUser,nullptr,0,&bytes);
    std::vector<BYTE> buffer(bytes);
    std::wstring result;
    if(bytes && GetTokenInformation(token,TokenUser,buffer.data(),bytes,&bytes)) {
        LPWSTR sid=nullptr;
        if(ConvertSidToStringSidW(((TOKEN_USER*)buffer.data())->User.Sid,&sid)) {
            result=sid; LocalFree(sid);
        }
    }
    CloseHandle(token); return result;
}

inline bool Enabled() {
    ComPtr<ITaskFolder> folder;
    if(!Root(folder)) return false;
    Bstr name(TaskName);
    ComPtr<IRegisteredTask> task;
    VARIANT_BOOL enabled=VARIANT_FALSE;
    return SUCCEEDED(folder->GetTask(name,task.GetAddressOf())) &&
        SUCCEEDED(task->get_Enabled(&enabled)) && enabled==VARIANT_TRUE;
}

inline bool EnabledForPath(const std::wstring& executable) {
    ComPtr<ITaskFolder> folder;
    if(!Root(folder)) return false;
    Bstr name(TaskName);
    ComPtr<IRegisteredTask> task;
    VARIANT_BOOL enabled=VARIANT_FALSE;
    if(FAILED(folder->GetTask(name,task.GetAddressOf())) ||
        FAILED(task->get_Enabled(&enabled)) || enabled!=VARIANT_TRUE) return false;
    ComPtr<ITaskDefinition> definition;
    ComPtr<IActionCollection> actions;
    ComPtr<IAction> action;
    ComPtr<IExecAction> exec;
    if(FAILED(task->get_Definition(definition.GetAddressOf())) ||
        FAILED(definition->get_Actions(actions.GetAddressOf())) ||
        FAILED(actions->get_Item(1,action.GetAddressOf())) ||
        FAILED(action.As(&exec))) return false;
    BSTR path=nullptr;
    bool matches=SUCCEEDED(exec->get_Path(&path)) && path && _wcsicmp(path,executable.c_str())==0;
    SysFreeString(path);
    return matches;
}

inline bool Remove() {
    ComPtr<ITaskFolder> folder;
    if(!Root(folder)) return false;
    Bstr name(TaskName);
    HRESULT result=folder->DeleteTask(name,0);
    return SUCCEEDED(result) || result==HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
}

inline bool Install(const std::wstring& executable) {
    ComPtr<ITaskFolder> folder;
    if(!Root(folder)) return false;
    std::wstring sid=CurrentUserSid();
    if(sid.empty()) return false;
    ComPtr<ITaskService> service;
    if(FAILED(CoCreateInstance(CLSID_TaskScheduler,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(service.GetAddressOf())))) return false;
    VARIANT empty{};
    if(FAILED(service->Connect(empty,empty,empty,empty))) return false;
    ComPtr<ITaskDefinition> definition;
    if(FAILED(service->NewTask(0,definition.GetAddressOf()))) return false;
    Bstr user(sid.c_str()),delay(L"PT10S"),noLimit(L"PT0S"),path(executable.c_str()),arguments(L"--background");
    ComPtr<IPrincipal> principal;
    if(FAILED(definition->get_Principal(principal.GetAddressOf())) ||
        FAILED(principal->put_UserId(user)) ||
        FAILED(principal->put_LogonType(TASK_LOGON_INTERACTIVE_TOKEN)) ||
        FAILED(principal->put_RunLevel(TASK_RUNLEVEL_LUA))) return false;
    ComPtr<ITriggerCollection> triggers;
    ComPtr<ITrigger> trigger;
    ComPtr<ILogonTrigger> logon;
    if(FAILED(definition->get_Triggers(triggers.GetAddressOf())) ||
        FAILED(triggers->Create(TASK_TRIGGER_LOGON,trigger.GetAddressOf())) ||
        FAILED(trigger.As(&logon)) ||
        FAILED(logon->put_UserId(user)) || FAILED(logon->put_Delay(delay))) return false;
    ComPtr<IActionCollection> actions;
    ComPtr<IAction> action;
    ComPtr<IExecAction> exec;
    if(FAILED(definition->get_Actions(actions.GetAddressOf())) ||
        FAILED(actions->Create(TASK_ACTION_EXEC,action.GetAddressOf())) ||
        FAILED(action.As(&exec)) || FAILED(exec->put_Path(path)) ||
        FAILED(exec->put_Arguments(arguments))) return false;
    ComPtr<ITaskSettings> settings;
    if(FAILED(definition->get_Settings(settings.GetAddressOf())) ||
        FAILED(settings->put_StartWhenAvailable(VARIANT_TRUE)) ||
        FAILED(settings->put_DisallowStartIfOnBatteries(VARIANT_FALSE)) ||
        FAILED(settings->put_StopIfGoingOnBatteries(VARIANT_FALSE)) ||
        FAILED(settings->put_ExecutionTimeLimit(noLimit)) ||
        FAILED(settings->put_MultipleInstances(TASK_INSTANCES_IGNORE_NEW))) return false;
    VARIANT account{}; account.vt=VT_BSTR; account.bstrVal=user.value;
    Bstr name(TaskName);
    ComPtr<IRegisteredTask> registered;
    return SUCCEEDED(folder->RegisterTaskDefinition(name,definition.Get(),TASK_CREATE_OR_UPDATE,
        account,empty,TASK_LOGON_INTERACTIVE_TOKEN,empty,registered.GetAddressOf()));
}
}
