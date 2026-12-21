#include "saeot_task_broker.h"
#include "saeot_safety.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <oleauto.h>
#include <sddl.h>
#include <taskschd.h>

#include <vector>

namespace saeot {

namespace {

struct ScopedComInit {
    bool shouldUninit = false;
    bool ok = false;

    ScopedComInit() noexcept {
        HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (hr == S_OK || hr == S_FALSE) {
            shouldUninit = true;
            ok = true;
        } else if (hr == RPC_E_CHANGED_MODE) {
            // Caller already initialized COM in MTA; Task Scheduler COM works cleanly in MTA too.
            shouldUninit = false;
            ok = true;
        }
    }
    ~ScopedComInit() noexcept {
        if (shouldUninit) {
            CoUninitialize();
        }
    }
    ScopedComInit(const ScopedComInit&) = delete;
    ScopedComInit& operator=(const ScopedComInit&) = delete;
};

struct ScopedBstr {
    BSTR value = nullptr;
    ScopedBstr() = default;
    explicit ScopedBstr(const wchar_t* s) : value(s ? SysAllocString(s) : nullptr) {}
    explicit ScopedBstr(const std::wstring& s) : value(SysAllocStringLen(s.c_str(), static_cast<UINT>(s.size()))) {}
    ~ScopedBstr() {
        if (value) SysFreeString(value);
    }
    ScopedBstr(const ScopedBstr&) = delete;
    ScopedBstr& operator=(const ScopedBstr&) = delete;
};

struct ScopedVariant {
    VARIANT v{};
    ScopedVariant() { VariantInit(&v); }
    explicit ScopedVariant(const wchar_t* s) {
        VariantInit(&v);
        if (s) {
            v.vt = VT_BSTR;
            v.bstrVal = SysAllocString(s);
        }
    }
    explicit ScopedVariant(const std::wstring& s) {
        VariantInit(&v);
        v.vt = VT_BSTR;
        v.bstrVal = SysAllocStringLen(s.c_str(), static_cast<UINT>(s.size()));
    }
    ~ScopedVariant() { VariantClear(&v); }
    ScopedVariant(const ScopedVariant&) = delete;
    ScopedVariant& operator=(const ScopedVariant&) = delete;
};

std::wstring GetCurrentProcessUserAccountName(const std::wstring& fallbackSid) {
    HANDLE hTok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hTok)) {
        return fallbackSid;
    }
    DWORD needed = 0;
    GetTokenInformation(hTok, TokenUser, nullptr, 0, &needed);
    std::wstring result = fallbackSid;
    if (needed > 0 && needed < 4096) {
        std::vector<BYTE> buf(needed);
        if (GetTokenInformation(hTok, TokenUser, buf.data(), needed, &needed)) {
            auto* tu = reinterpret_cast<TOKEN_USER*>(buf.data());
            wchar_t name[256]{};
            wchar_t domain[256]{};
            DWORD nameLen = _countof(name);
            DWORD domLen  = _countof(domain);
            SID_NAME_USE use = SidTypeUnknown;
            if (LookupAccountSidW(nullptr, tu->User.Sid, name, &nameLen, domain, &domLen, &use) && nameLen > 0) {
                if (domLen > 0) {
                    result = std::wstring(domain, domLen) + L"\\" + std::wstring(name, nameLen);
                } else {
                    result = std::wstring(name, nameLen);
                }
            }
        }
    }
    CloseHandle(hTok);
    return result;
}

std::wstring TrimQuotesAndSpaces(std::wstring s) {
    while (!s.empty() && (s.front() == L' ' || s.front() == L'\t' || s.front() == L'"')) s.erase(s.begin());
    while (!s.empty() && (s.back() == L' ' || s.back() == L'\t' || s.back() == L'"')) s.pop_back();
    return s;
}

std::wstring ExtractDirOfFile(const std::wstring& filePath) {
    size_t sl = filePath.find_last_of(L"\\/");
    return (sl == std::wstring::npos) ? std::wstring{} : filePath.substr(0, sl);
}

bool ConnectTaskService(ITaskService** outService) {
    if (!outService) return false;
    *outService = nullptr;
    ITaskService* svc = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_ITaskService, reinterpret_cast<void**>(&svc));
    if (FAILED(hr) || !svc) return false;

    ScopedVariant empty;
    hr = svc->Connect(empty.v, empty.v, empty.v, empty.v);
    if (FAILED(hr)) {
        svc->Release();
        return false;
    }
    *outService = svc;
    return true;
}

bool RegisterSingleLogonTask(
    ITaskService* svc,
    ITaskFolder* folder,
    const wchar_t* taskName,
    const wchar_t* description,
    const std::wstring& exePath,
    const wchar_t* arguments,
    const std::wstring& userAccount,
    TASK_RUNLEVEL_TYPE runLevel,
    const std::wstring& sddl)
{
    if (!svc || !folder || !taskName || exePath.empty()) return false;

    ITaskDefinition* def = nullptr;
    if (FAILED(svc->NewTask(0, &def)) || !def) return false;

    bool ok = false;
    do {
        IRegistrationInfo* regInfo = nullptr;
        if (SUCCEEDED(def->get_RegistrationInfo(&regInfo)) && regInfo) {
            ScopedBstr bAuthor(L"saeot");
            ScopedBstr bDesc(description ? description : L"saeot");
            regInfo->put_Author(bAuthor.value);
            regInfo->put_Description(bDesc.value);
            regInfo->Release();
        }

        IPrincipal* principal = nullptr;
        if (FAILED(def->get_Principal(&principal)) || !principal) break;
        ScopedBstr bUser(userAccount);
        principal->put_UserId(bUser.value);
        principal->put_LogonType(TASK_LOGON_INTERACTIVE_TOKEN);
        principal->put_RunLevel(runLevel);
        principal->Release();

        ITaskSettings* settings = nullptr;
        if (SUCCEEDED(def->get_Settings(&settings)) && settings) {
            ScopedBstr bUnlimited(L"PT0S");
            settings->put_Enabled(VARIANT_TRUE);
            settings->put_AllowDemandStart(VARIANT_TRUE);
            settings->put_DisallowStartIfOnBatteries(VARIANT_FALSE);
            settings->put_StopIfGoingOnBatteries(VARIANT_FALSE);
            settings->put_ExecutionTimeLimit(bUnlimited.value);
            settings->put_MultipleInstances(TASK_INSTANCES_IGNORE_NEW);
            settings->put_StartWhenAvailable(VARIANT_FALSE);
            settings->put_Hidden(VARIANT_FALSE);
            settings->Release();
        }

        ITriggerCollection* triggers = nullptr;
        if (SUCCEEDED(def->get_Triggers(&triggers)) && triggers) {
            ITrigger* trig = nullptr;
            if (SUCCEEDED(triggers->Create(TASK_TRIGGER_LOGON, &trig)) && trig) {
                ILogonTrigger* logon = nullptr;
                if (SUCCEEDED(trig->QueryInterface(IID_ILogonTrigger, reinterpret_cast<void**>(&logon))) && logon) {
                    ScopedBstr bTrigId(L"LogonTrigger");
                    ScopedBstr bTrigUser(userAccount);
                    logon->put_Id(bTrigId.value);
                    logon->put_UserId(bTrigUser.value);
                    logon->put_Enabled(VARIANT_TRUE);
                    logon->Release();
                }
                trig->Release();
            }
            triggers->Release();
        }

        IActionCollection* actions = nullptr;
        if (FAILED(def->get_Actions(&actions)) || !actions) break;
        IAction* act = nullptr;
        HRESULT hrAct = actions->Create(TASK_ACTION_EXEC, &act);
        actions->Release();
        if (FAILED(hrAct) || !act) break;

        IExecAction* exec = nullptr;
        HRESULT hrExec = act->QueryInterface(IID_IExecAction, reinterpret_cast<void**>(&exec));
        act->Release();
        if (FAILED(hrExec) || !exec) break;

        ScopedBstr bPath(exePath);
        ScopedBstr bArgs(arguments ? arguments : L"");
        ScopedBstr bWorkDir(ExtractDirOfFile(exePath));
        exec->put_Path(bPath.value);
        if (arguments && arguments[0]) {
            exec->put_Arguments(bArgs.value);
        }
        if (!ExtractDirOfFile(exePath).empty()) {
            exec->put_WorkingDirectory(bWorkDir.value);
        }
        exec->Release();

        ScopedBstr bTaskName(taskName);
        ScopedVariant empty;
        ScopedVariant vSddl(sddl);
        IRegisteredTask* regTask = nullptr;
        HRESULT hrReg = folder->RegisterTaskDefinition(
            bTaskName.value,
            def,
            TASK_CREATE_OR_UPDATE,
            empty.v,
            empty.v,
            TASK_LOGON_INTERACTIVE_TOKEN,
            sddl.empty() ? empty.v : vSddl.v,
            &regTask);
        if (SUCCEEDED(hrReg) && regTask) {
            if (!sddl.empty()) {
                ScopedBstr bSddl(sddl);
                regTask->SetSecurityDescriptor(bSddl.value, 0);
            }
            regTask->Release();
            ok = true;
        }
    } while (false);

    def->Release();
    return ok;
}

bool TriggerRegisteredTaskIfPathMatches(
    const wchar_t* taskName,
    const std::wstring& expectedExePath,
    bool requireHighestRunLevel)
{
    if (!taskName || expectedExePath.empty()) return false;
    ScopedComInit com;
    if (!com.ok) return false;

    ITaskService* svc = nullptr;
    if (!ConnectTaskService(&svc)) return false;

    bool started = false;
    ITaskFolder* folder = nullptr;
    ScopedBstr bFolder(L"\\saeot");
    if (SUCCEEDED(svc->GetFolder(bFolder.value, &folder)) && folder) {
        IRegisteredTask* task = nullptr;
        ScopedBstr bTask(taskName);
        if (SUCCEEDED(folder->GetTask(bTask.value, &task)) && task) {
            bool pathMatches = false;
            bool runLevelOk  = !requireHighestRunLevel;

            ITaskDefinition* def = nullptr;
            if (SUCCEEDED(task->get_Definition(&def)) && def) {
                if (requireHighestRunLevel) {
                    IPrincipal* principal = nullptr;
                    if (SUCCEEDED(def->get_Principal(&principal)) && principal) {
                        TASK_RUNLEVEL_TYPE rl = TASK_RUNLEVEL_LUA;
                        if (SUCCEEDED(principal->get_RunLevel(&rl))) {
                            runLevelOk = (rl == TASK_RUNLEVEL_HIGHEST);
                        }
                        principal->Release();
                    }
                }

                IActionCollection* actions = nullptr;
                if (SUCCEEDED(def->get_Actions(&actions)) && actions) {
                    IAction* act = nullptr;
                    if (SUCCEEDED(actions->get_Item(1, &act)) && act) {
                        IExecAction* exec = nullptr;
                        if (SUCCEEDED(act->QueryInterface(IID_IExecAction, reinterpret_cast<void**>(&exec))) && exec) {
                            BSTR bPath = nullptr;
                            if (SUCCEEDED(exec->get_Path(&bPath)) && bPath) {
                                std::wstring regPath = TrimQuotesAndSpaces(std::wstring(bPath, SysStringLen(bPath)));
                                std::wstring expPath = TrimQuotesAndSpaces(expectedExePath);
                                pathMatches = (_wcsicmp(regPath.c_str(), expPath.c_str()) == 0);
                                SysFreeString(bPath);
                            }
                            exec->Release();
                        }
                        act->Release();
                    }
                    actions->Release();
                }
                def->Release();
            }

            if (pathMatches && runLevelOk) {
                ScopedVariant empty;
                IRunningTask* running = nullptr;
                HRESULT hrRun = task->Run(empty.v, &running);
                if (SUCCEEDED(hrRun)) {
                    if (running) running->Release();
                    started = true;
                } else {
                    TASK_STATE st = TASK_STATE_UNKNOWN;
                    if (SUCCEEDED(task->get_State(&st)) && st == TASK_STATE_RUNNING) {
                        // Brief transition window while prior instance finishes exiting; retry once
                        Sleep(120);
                        hrRun = task->Run(empty.v, &running);
                        if (SUCCEEDED(hrRun)) {
                            if (running) running->Release();
                            started = true;
                        }
                    }
                }
            }
            task->Release();
        }
        folder->Release();
    }

    svc->Release();
    return started;
}

void DeleteTaskFolderQuietly(ITaskFolder* root, const wchar_t* folderName, const std::vector<const wchar_t*>& taskNames) {
    if (!root || !folderName) return;
    ITaskFolder* sub = nullptr;
    ScopedBstr bSub(folderName);
    if (SUCCEEDED(root->GetFolder(bSub.value, &sub)) && sub) {
        for (const wchar_t* t : taskNames) {
            ScopedBstr bTask(t);
            sub->DeleteTask(bTask.value, 0);
        }
        sub->Release();
    }
    root->DeleteFolder(bSub.value, 0);
}

} // namespace

std::wstring GetCurrentProcessUserSidString() {
    HANDLE hTok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hTok)) {
        return {};
    }
    DWORD needed = 0;
    GetTokenInformation(hTok, TokenUser, nullptr, 0, &needed);
    std::wstring sidOut;
    if (needed > 0 && needed < 4096) {
        std::vector<BYTE> buf(needed);
        if (GetTokenInformation(hTok, TokenUser, buf.data(), needed, &needed)) {
            auto* tu = reinterpret_cast<TOKEN_USER*>(buf.data());
            LPWSTR sidStr = nullptr;
            if (ConvertSidToStringSidW(tu->User.Sid, &sidStr) && sidStr) {
                sidOut = sidStr;
                LocalFree(sidStr);
            }
        }
    }
    CloseHandle(hTok);
    return sidOut;
}

std::wstring BuildSaeotServiceTaskSddl(const std::wstring& userSid) {
    if (userSid.empty()) {
        return L"D:(A;;FA;;;SY)(A;;FA;;;BA)";
    }
    // SYSTEM & Administrators: Full Access (FA)
    // Installing interactive user SID: Generic Read + Generic Execute ONLY (GRGX — strictly NO Write!)
    return L"D:(A;;FA;;;SY)(A;;FA;;;BA)(A;;GRGX;;;" + userSid + L")";
}

bool RegisterSaeotScheduledTasks(
    const std::wstring& svcExePath,
    const std::wstring& trayExePath,
    bool* outSvcOk,
    bool* outTrayOk)
{
    if (outSvcOk) *outSvcOk = false;
    if (outTrayOk) *outTrayOk = false;
    if (!IsCurrentProcessElevated()) return false;

    ScopedComInit com;
    if (!com.ok) return false;

    ITaskService* svc = nullptr;
    if (!ConnectTaskService(&svc)) return false;

    const std::wstring userSid     = GetCurrentProcessUserSidString();
    const std::wstring userAccount = GetCurrentProcessUserAccountName(userSid);
    const std::wstring sddl        = BuildSaeotServiceTaskSddl(userSid);

    ITaskFolder* root = nullptr;
    ITaskFolder* saeotFolder = nullptr;
    ScopedBstr bRoot(L"\\");
    if (SUCCEEDED(svc->GetFolder(bRoot.value, &root)) && root) {
        // Clean up legacy WinFont tasks if present
        DeleteTaskFolderQuietly(root, L"WinFont", { L"WinFontService", L"WinFontTray" });

        ScopedBstr bFolder(L"\\saeot");
        if (FAILED(svc->GetFolder(bFolder.value, &saeotFolder)) || !saeotFolder) {
            ScopedVariant vSddl(sddl);
            ScopedBstr bRelFolder(L"saeot");
            root->CreateFolder(bRelFolder.value, vSddl.v, &saeotFolder);
        } else {
            ScopedBstr bSddl(sddl);
            saeotFolder->SetSecurityDescriptor(bSddl.value, 0);
        }
        root->Release();
    }

    bool okSvc = false;
    bool okTray = false;
    if (saeotFolder) {
        okSvc = RegisterSingleLogonTask(
            svc, saeotFolder,
            L"SaeotService",
            L"새옷 (saeot) macOS Font Rendering Engine (Elevated Background Service)",
            svcExePath,
            L"--daemon",
            userAccount,
            TASK_RUNLEVEL_HIGHEST,
            sddl);

        okTray = RegisterSingleLogonTask(
            svc, saeotFolder,
            L"SaeotTray",
            L"새옷 (saeot) System Tray & Settings Controller",
            trayExePath,
            L"",
            userAccount,
            TASK_RUNLEVEL_HIGHEST,
            sddl);

        saeotFolder->Release();
    }

    svc->Release();
    if (outSvcOk) *outSvcOk = okSvc;
    if (outTrayOk) *outTrayOk = okTray;
    return okSvc;
}

bool StartRegisteredSaeotServiceTask(const std::wstring& expectedSvcExePath) {
    return TriggerRegisteredTaskIfPathMatches(L"SaeotService", expectedSvcExePath, /*requireHighestRunLevel=*/true);
}

bool StartRegisteredSaeotTrayTask(const std::wstring& expectedTrayExePath) {
    return TriggerRegisteredTaskIfPathMatches(L"SaeotTray", expectedTrayExePath, /*requireHighestRunLevel=*/true);
}

void UnregisterSaeotScheduledTasks() {
    ScopedComInit com;
    if (!com.ok) return;

    ITaskService* svc = nullptr;
    if (!ConnectTaskService(&svc)) return;

    ITaskFolder* root = nullptr;
    ScopedBstr bRoot(L"\\");
    if (SUCCEEDED(svc->GetFolder(bRoot.value, &root)) && root) {
        DeleteTaskFolderQuietly(root, L"saeot",   { L"SaeotService", L"SaeotTray" });
        DeleteTaskFolderQuietly(root, L"WinFont", { L"WinFontService", L"WinFontTray" });
        root->Release();
    }
    svc->Release();
}

} // namespace saeot
