#include "process_hook.h"
#include "hook_state.h"
#include "../common/saeot_config.h"
#include "../common/saeot_diag.h"
#include "../common/saeot_process_probe.h"
#include "saeot_hook_api.h"

#include <algorithm>
#include <cwctype>
#include <mutex>
#include <string>
#include <vector>

namespace saeot::hook {

namespace {

using FnCreateProcessW = BOOL(WINAPI*)(
    LPCWSTR, LPWSTR, LPSECURITY_ATTRIBUTES, LPSECURITY_ATTRIBUTES,
    BOOL, DWORD, LPVOID, LPCWSTR, LPSTARTUPINFOW, LPPROCESS_INFORMATION);

using FnCreateProcessA = BOOL(WINAPI*)(
    LPCSTR, LPSTR, LPSECURITY_ATTRIBUTES, LPSECURITY_ATTRIBUTES,
    BOOL, DWORD, LPVOID, LPCSTR, LPSTARTUPINFOA, LPPROCESS_INFORMATION);

FnCreateProcessW g_origCreateProcessW = nullptr;
FnCreateProcessA g_origCreateProcessA = nullptr;
void* g_targetCreateProcessW = nullptr;
void* g_targetCreateProcessA = nullptr;

std::mutex g_procHookMutex;
std::wstring g_selfDllPath;
std::vector<std::wstring> g_cachedUserExclusions;

std::wstring ToLowerW(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
    return s;
}

bool FileExistsNormal(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool ResolveCandidatePath(const std::wstring& raw, std::wstring& outResolved) {
    if (raw.empty()) return false;
    std::wstring trimmed = raw;
    if (trimmed.size() >= 2 && trimmed.front() == L'"' && trimmed.back() == L'"') {
        trimmed = trimmed.substr(1, trimmed.size() - 2);
    }
    if (trimmed.empty()) return false;

    if (FileExistsNormal(trimmed)) {
        outResolved = trimmed;
        return true;
    }
    if (trimmed.find(L'.') == std::wstring::npos && FileExistsNormal(trimmed + L".exe")) {
        outResolved = trimmed + L".exe";
        return true;
    }

    wchar_t found[MAX_PATH * 4]{};
    DWORD n = SearchPathW(nullptr, trimmed.c_str(), L".exe", _countof(found), found, nullptr);
    if (n > 0 && n < _countof(found)) {
        outResolved.assign(found, n);
        return true;
    }
    return false;
}

bool ExtractTargetExecutablePathW(LPCWSTR lpAppName, LPCWSTR lpCmdLine, std::wstring& outExePath) {
    outExePath.clear();
    if (lpAppName && lpAppName[0]) {
        return ResolveCandidatePath(lpAppName, outExePath);
    }
    if (!lpCmdLine || !lpCmdLine[0]) {
        return false;
    }

    // Skip leading whitespace
    const wchar_t* p = lpCmdLine;
    while (*p == L' ' || *p == L'\t') ++p;
    if (!*p) return false;

    // Quoted first token
    if (*p == L'"') {
        ++p;
        const wchar_t* end = wcschr(p, L'"');
        std::wstring tok = end ? std::wstring(p, static_cast<size_t>(end - p)) : std::wstring(p);
        return ResolveCandidatePath(tok, outExePath);
    }

    // Unquoted token: match Windows CreateProcessW progressive space-boundary resolution
    std::wstring line(p);
    size_t pos = 0;
    for (int tries = 0; tries < 8; ++tries) {
        size_t sp = line.find_first_of(L" \t", pos);
        std::wstring cand = (sp == std::wstring::npos) ? line : line.substr(0, sp);
        if (ResolveCandidatePath(cand, outExePath)) {
            return true;
        }
        if (sp == std::wstring::npos) break;
        pos = sp + 1;
    }
    return false;
}

bool ShouldEarlyInjectTargetExe(const std::wstring& exePath) {
    if (exePath.empty()) return false;

    size_t sl = exePath.find_last_of(L"\\/");
    std::wstring baseLower = ToLowerW(sl == std::wstring::npos ? exePath : exePath.substr(sl + 1));

    // Check mandatory + cached user exclusions and anti-cheat-protected game directories.
    // Interactive GPU companion/overlay apps (NVIDIA App/Overlay, AMD Adrenalin, RTSS/Afterburner)
    // are NOT excluded; they run safely in Safe Font-Only Mode.
    if (IsConsoleHostProcessName(baseLower)) {
        return false;
    }
    if (IsAntiCheatProtectedImagePath(exePath)) {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(g_procHookMutex);
        if (IsProcessExcluded(baseLower, g_cachedUserExclusions)) {
            return false;
        }
    }

    // Generalized PE-header classification (ZERO app-name hardcoding!):
    // Inject ONLY same-architecture Windows GUI subsystem executables (IMAGE_SUBSYSTEM_WINDOWS_GUI).
    // Console/CLI tools (cmd, git, p4, cl, python, node, etc.) are CUI and skipped in ~15us!
    PeExecInfo pe{};
    if (!QueryExecutablePeInfo(exePath, pe)) {
        return false;
    }
    if (!pe.IsGuiSubsystem()) {
        return false;
    }
    if (pe.machine != GetCurrentBinaryMachine()) {
        return false; // Cross-arch (e.g. x64 -> x86) handled safely by saeot_svc + saeot_helper32
    }
    return true;
}

bool IsSameRuntimeArchAsCurrentProcess(HANDLE hChildProcess) noexcept {
    if (!hChildProcess) return false;
    using FnIsWow64Process2 = BOOL(WINAPI*)(HANDLE, USHORT*, USHORT*);
    HMODULE hK32 = GetModuleHandleW(L"kernel32.dll");
    auto pIsWow64Process2 = hK32
        ? reinterpret_cast<FnIsWow64Process2>(GetProcAddress(hK32, "IsWow64Process2"))
        : nullptr;

    if (pIsWow64Process2) {
        USHORT selfProc = IMAGE_FILE_MACHINE_UNKNOWN, selfNative = IMAGE_FILE_MACHINE_UNKNOWN;
        USHORT childProc = IMAGE_FILE_MACHINE_UNKNOWN, childNative = IMAGE_FILE_MACHINE_UNKNOWN;
        if (pIsWow64Process2(GetCurrentProcess(), &selfProc, &selfNative) &&
            pIsWow64Process2(hChildProcess, &childProc, &childNative)) {
            return selfProc == childProc;
        }
    }

    BOOL selfWow = FALSE, childWow = FALSE;
    if (IsWow64Process(GetCurrentProcess(), &selfWow) &&
        IsWow64Process(hChildProcess, &childWow)) {
        return (selfWow != FALSE) == (childWow != FALSE);
    }
    return false;
}

bool QueueEarlyApcLoadLibrary_Impl(
    HANDLE hProcess, HANDLE hThread, DWORD childPid,
    const wchar_t* childExePath, const wchar_t* dllPath, size_t pathLen)
{
    if (!hProcess || !hThread || !dllPath || pathLen == 0) return false;

    // Verify LIVE runtime architecture of the created child process!
    // .NET AnyCPU executables carry a PE32 (IMAGE_FILE_MACHINE_I386) header on disk,
    // yet Windows promotes them to native x64 at CreateProcess time — queueing a 32-bit
    // WoW64 APC into an x64 child fails with ERROR_INVALID_HANDLE (6); let saeot_svc inject x64 cleanly.
    if (!IsSameRuntimeArchAsCurrentProcess(hProcess)) {
        DiagProcessInfo skipInfo{};
        skipInfo.pid  = childPid;
        skipInfo.path = childExePath ? childExePath : L"";
        size_t sl = skipInfo.path.find_last_of(L"\\/");
        skipInfo.proc = (sl != std::wstring::npos) ? skipInfo.path.substr(sl + 1) : skipInfo.path;
        skipInfo.arch = GetCurrentBuildArchName();
        skipInfo.subsystem = L"GUI";
        DiagEvent skipEv{};
        skipEv.level    = DiagLevel::Info;
        skipEv.category = L"EARLY_APC";
        skipEv.event    = L"early_apc_skipped_arch_mismatch";
        skipEv.site     = L"QueueEarlyApcLoadLibrary_Impl";
        skipEv.detail   = L"Child runtime architecture differs from parent (e.g. .NET AnyCPU promoted to x64); deferring to saeot_svc";
        skipEv.target   = &skipInfo;
        LogDiagEvent(skipEv);
        return false;
    }

    // Never inject unsigned DLL into kernel-sandboxed/protected processes (CIG / Win32kLockdown / Untrusted / PPL)
    // or handles whose VM rights were stripped by a kernel anti-cheat/EDR driver (ObRegisterCallbacks).
    if (QueryProcessKernelSandboxBlock(hProcess) != KernelSandboxBlockReason::None ||
        !HasHandleAccessRights(hProcess, PROCESS_VM_OPERATION | PROCESS_VM_WRITE)) {
        return false;
    }

    DiagProcessInfo childInfo{};
    childInfo.pid  = childPid;
    childInfo.path = childExePath ? childExePath : L"";
    size_t sl = childInfo.path.find_last_of(L"\\/");
    childInfo.proc = (sl != std::wstring::npos) ? childInfo.path.substr(sl + 1) : childInfo.path;
    childInfo.arch = GetCurrentBuildArchName();
    childInfo.subsystem = L"GUI";
    childInfo.cig  = 0;

    auto& state = GetHookState();
    SharedControlHandle* sh = state.shared.IsValid() ? &state.shared : nullptr;

    LogRenderAttempt(L"EARLY_APC", L"early_apc_attempt", L"QueueEarlyApcLoadLibrary_Impl",
        L"Queueing pre-entry LoadLibraryW APC into suspended child process", &childInfo, sh);

    HMODULE hK32 = GetModuleHandleW(L"kernel32.dll");
    if (!hK32) return false;
    auto pLoadLibraryW = reinterpret_cast<PAPCFUNC>(GetProcAddress(hK32, "LoadLibraryW"));
    if (!pLoadLibraryW) return false;

    auto logDeferredToSvc = [&](const wchar_t* stage, DWORD err) {
        DiagEvent ev{};
        ev.level      = DiagLevel::Info;
        ev.category   = L"EARLY_APC";
        ev.event      = L"early_apc_deferred_to_svc";
        ev.site       = L"QueueEarlyApcLoadLibrary_Impl";
        ev.win32Error = err;
        ev.detail     = std::wstring(stage) +
                        L" unavailable during early APC (anti-tamper/sandbox/EDR or restricted child); deferring to saeot_svc";
        ev.target     = &childInfo;
        LogDiagEvent(ev, sh);
    };

    const size_t bytes = (pathLen + 1u) * sizeof(wchar_t);
    SetLastError(ERROR_SUCCESS);
    LPVOID remoteMem = VirtualAllocEx(hProcess, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remoteMem) {
        logDeferredToSvc(L"VirtualAllocEx", GetLastError());
        return false;
    }

    SetLastError(ERROR_SUCCESS);
    if (!WriteProcessMemory(hProcess, remoteMem, dllPath, bytes, nullptr)) {
        logDeferredToSvc(L"WriteProcessMemory", GetLastError());
        VirtualFreeEx(hProcess, remoteMem, 0, MEM_RELEASE);
        return false;
    }

    // Queue LoadLibraryW as a user-mode APC on the suspended main thread.
    // Windows ntdll!LdrpInitializeProcess invokes NtTestAlert() AFTER kernel32 is ready
    // and BEFORE mainCRTStartup / WinMain executes a single instruction!
    SetLastError(ERROR_SUCCESS);
    if (QueueUserAPC(pLoadLibraryW, hThread, reinterpret_cast<ULONG_PTR>(remoteMem)) == 0) {
        logDeferredToSvc(L"QueueUserAPC", GetLastError());
        VirtualFreeEx(hProcess, remoteMem, 0, MEM_RELEASE);
        return false;
    }

    // Intentionally keep remoteMem valid until the child's APC finishes LoadLibraryW.
    return true;
}

bool SafeQueueEarlyApc(
    HANDLE hProcess, HANDLE hThread, DWORD childPid,
    const wchar_t* childExePath, const wchar_t* dllPathPtr, size_t pathLen, DWORD* outExCode)
{
    __try {
        return QueueEarlyApcLoadLibrary_Impl(hProcess, hThread, childPid, childExePath, dllPathPtr, pathLen);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (outExCode) *outExCode = GetExceptionCode();
        return false;
    }
}

bool CanInterceptChildProcess(DWORD dwCreationFlags, LPPROCESS_INFORMATION lpProcessInformation) noexcept {
    if (!lpProcessInformation) return false;
    if (ReentrancyGuard::IsInsideHook()) return false;
    if (IsCurrentProcessSandboxed()) return false;

    // Skip debugged, protected, OR caller-suspended processes (browser sandbox brokers such as
    // Firefox/Chrome/Edge always pass CREATE_SUSPENDED to apply restricted tokens & mitigations before resume).
    constexpr DWORD kSkipFlags = DEBUG_PROCESS | DEBUG_ONLY_THIS_PROCESS | CREATE_PROTECTED_PROCESS | CREATE_SUSPENDED;
    if (dwCreationFlags & kSkipFlags) return false;

    auto& state = GetHookState();
    if (!state.IsGdiActive() && !state.IsDWriteActive()) return false;
    return true;
}

BOOL WINAPI Hook_CreateProcessW(
    LPCWSTR lpApplicationName,
    LPWSTR lpCommandLine,
    LPSECURITY_ATTRIBUTES lpProcessAttributes,
    LPSECURITY_ATTRIBUTES lpThreadAttributes,
    BOOL bInheritHandles,
    DWORD dwCreationFlags,
    LPVOID lpEnvironment,
    LPCWSTR lpCurrentDirectory,
    LPSTARTUPINFOW lpStartupInfo,
    LPPROCESS_INFORMATION lpProcessInformation)
{
    bool wantEarlyInject = false;
    std::wstring dllPathCopy;
    std::wstring targetExeCopy;

    if (CanInterceptChildProcess(dwCreationFlags, lpProcessInformation)) {
        LastErrorGuard preErr;
        ReentrancyGuard guard;
        std::wstring targetExe;
        const bool nonRenderingSub = (lpCommandLine && lpCommandLine[0]) &&
            IsNonRenderingChromiumSubprocessCommandLine(lpCommandLine);
        if (!nonRenderingSub &&
            ExtractTargetExecutablePathW(lpApplicationName, lpCommandLine, targetExe) &&
            ShouldEarlyInjectTargetExe(targetExe)) {
            std::lock_guard<std::mutex> lock(g_procHookMutex);
            if (!g_selfDllPath.empty()) {
                dllPathCopy = g_selfDllPath;
                targetExeCopy = std::move(targetExe);
                wantEarlyInject = true;
            }
        }
    }

    if (!wantEarlyInject) {
        return g_origCreateProcessW(
            lpApplicationName, lpCommandLine, lpProcessAttributes, lpThreadAttributes,
            bInheritHandles, dwCreationFlags, lpEnvironment, lpCurrentDirectory,
            lpStartupInfo, lpProcessInformation);
    }

    const bool callerSuspended = (dwCreationFlags & CREATE_SUSPENDED) != 0;
    BOOL ok = g_origCreateProcessW(
        lpApplicationName, lpCommandLine, lpProcessAttributes, lpThreadAttributes,
        bInheritHandles, dwCreationFlags | CREATE_SUSPENDED, lpEnvironment, lpCurrentDirectory,
        lpStartupInfo, lpProcessInformation);

    if (ok && lpProcessInformation) {
        DWORD savedErr = GetLastError();
        if (lpProcessInformation->hProcess && lpProcessInformation->hThread) {
            DWORD exCode = 0;
            SafeQueueEarlyApc(lpProcessInformation->hProcess, lpProcessInformation->hThread,
                lpProcessInformation->dwProcessId, targetExeCopy.c_str(),
                dllPathCopy.c_str(), dllPathCopy.size(), &exCode);
            if (exCode != 0) {
                LogRenderFailure(DiagLevel::Fault, L"EARLY_APC", L"apc_seh_exception", L"Hook_CreateProcessW",
                    L"SEH exception while queueing early APC into " + targetExeCopy, 0, 0, exCode, nullptr, nullptr, true);
            }
        }
        if (!callerSuspended && lpProcessInformation->hThread) {
            ResumeThread(lpProcessInformation->hThread);
        }
        SetLastError(savedErr);
    }
    return ok;
}

BOOL WINAPI Hook_CreateProcessA(
    LPCSTR lpApplicationName,
    LPSTR lpCommandLine,
    LPSECURITY_ATTRIBUTES lpProcessAttributes,
    LPSECURITY_ATTRIBUTES lpThreadAttributes,
    BOOL bInheritHandles,
    DWORD dwCreationFlags,
    LPVOID lpEnvironment,
    LPCSTR lpCurrentDirectory,
    LPSTARTUPINFOA lpStartupInfo,
    LPPROCESS_INFORMATION lpProcessInformation)
{
    bool wantEarlyInject = false;
    std::wstring dllPathCopy;
    std::wstring targetExeCopy;

    if (CanInterceptChildProcess(dwCreationFlags, lpProcessInformation)) {
        LastErrorGuard preErr;
        ReentrancyGuard guard;
        auto toWide = [](LPCSTR s) -> std::wstring {
            if (!s || !s[0]) return {};
            int len = MultiByteToWideChar(CP_ACP, 0, s, -1, nullptr, 0);
            if (len <= 1 || len > 4096) return {};
            std::wstring w(static_cast<size_t>(len - 1), L'\0');
            MultiByteToWideChar(CP_ACP, 0, s, -1, w.data(), len - 1);
            return w;
        };
        std::wstring appW = toWide(lpApplicationName);
        std::wstring cmdW = toWide(lpCommandLine);
        std::wstring targetExe;
        if (!IsNonRenderingChromiumSubprocessCommandLine(cmdW) &&
            ExtractTargetExecutablePathW(appW.empty() ? nullptr : appW.c_str(),
                                         cmdW.empty() ? nullptr : cmdW.c_str(),
                                         targetExe) &&
            ShouldEarlyInjectTargetExe(targetExe)) {
            std::lock_guard<std::mutex> lock(g_procHookMutex);
            if (!g_selfDllPath.empty()) {
                dllPathCopy = g_selfDllPath;
                targetExeCopy = std::move(targetExe);
                wantEarlyInject = true;
            }
        }
    }

    if (!wantEarlyInject) {
        return g_origCreateProcessA(
            lpApplicationName, lpCommandLine, lpProcessAttributes, lpThreadAttributes,
            bInheritHandles, dwCreationFlags, lpEnvironment, lpCurrentDirectory,
            lpStartupInfo, lpProcessInformation);
    }

    const bool callerSuspended = (dwCreationFlags & CREATE_SUSPENDED) != 0;
    BOOL ok = g_origCreateProcessA(
        lpApplicationName, lpCommandLine, lpProcessAttributes, lpThreadAttributes,
        bInheritHandles, dwCreationFlags | CREATE_SUSPENDED, lpEnvironment, lpCurrentDirectory,
        lpStartupInfo, lpProcessInformation);

    if (ok && lpProcessInformation) {
        DWORD savedErr = GetLastError();
        if (lpProcessInformation->hProcess && lpProcessInformation->hThread) {
            DWORD exCode = 0;
            SafeQueueEarlyApc(lpProcessInformation->hProcess, lpProcessInformation->hThread,
                lpProcessInformation->dwProcessId, targetExeCopy.c_str(),
                dllPathCopy.c_str(), dllPathCopy.size(), &exCode);
            if (exCode != 0) {
                LogRenderFailure(DiagLevel::Fault, L"EARLY_APC", L"apc_seh_exception", L"Hook_CreateProcessA",
                    L"SEH exception while queueing early APC into " + targetExeCopy, 0, 0, exCode, nullptr, nullptr, true);
            }
        }
        if (!callerSuspended && lpProcessInformation->hThread) {
            ResumeThread(lpProcessInformation->hThread);
        }
        SetLastError(savedErr);
    }
    return ok;
}

} // namespace

void SetSelfHookDllPath(const std::wstring& fullPath) {
    std::lock_guard<std::mutex> lock(g_procHookMutex);
    g_selfDllPath = fullPath;
}

bool InstallProcessHooks(const std::vector<std::wstring>& userExclusions) {
    if (IsCurrentProcessSandboxed()) {
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(g_procHookMutex);
        g_cachedUserExclusions = userExclusions;
        if (g_selfDllPath.empty()) {
            return false;
        }
    }

    HMODULE hKernel = GetModuleHandleW(L"kernelbase.dll");
    if (!hKernel) hKernel = GetModuleHandleW(L"kernel32.dll");
    if (!hKernel) return false;

    bool ok = false;
    if (!g_targetCreateProcessW) {
        void* pW = reinterpret_cast<void*>(GetProcAddress(hKernel, "CreateProcessW"));
        if (!pW) {
            HMODULE hK32 = GetModuleHandleW(L"kernel32.dll");
            if (hK32) pW = reinterpret_cast<void*>(GetProcAddress(hK32, "CreateProcessW"));
        }
        if (pW && MH_CreateHook(pW, reinterpret_cast<void*>(&Hook_CreateProcessW),
                                reinterpret_cast<void**>(&g_origCreateProcessW)) == MH_OK) {
            MH_QueueEnableHook(pW);
            g_targetCreateProcessW = pW;
            ok = true;
        }
    }

    if (!g_targetCreateProcessA) {
        void* pA = reinterpret_cast<void*>(GetProcAddress(hKernel, "CreateProcessA"));
        if (!pA) {
            HMODULE hK32 = GetModuleHandleW(L"kernel32.dll");
            if (hK32) pA = reinterpret_cast<void*>(GetProcAddress(hK32, "CreateProcessA"));
        }
        if (pA && MH_CreateHook(pA, reinterpret_cast<void*>(&Hook_CreateProcessA),
                                reinterpret_cast<void**>(&g_origCreateProcessA)) == MH_OK) {
            MH_QueueEnableHook(pA);
            g_targetCreateProcessA = pA;
            ok = true;
        }
    }

    return ok;
}

void UninstallProcessHooks() {
    auto rem = [](void*& t) {
        if (t) {
            MH_DisableHook(t);
            MH_RemoveHook(t);
            t = nullptr;
        }
    };
    rem(g_targetCreateProcessA);
    rem(g_targetCreateProcessW);
    g_origCreateProcessA = nullptr;
    g_origCreateProcessW = nullptr;
}

} // namespace saeot::hook
