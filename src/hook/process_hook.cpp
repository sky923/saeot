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
LONG g_lastExclusionsGen = -1;

void RefreshCachedUserExclusionsIfNeeded() {
    auto& state = GetHookState();
    const LONG curGen = state.shared.IsValid() ? state.shared.Get()->generation : 0;
    {
        std::lock_guard<std::mutex> lock(g_procHookMutex);
        if (g_lastExclusionsGen == curGen) return;
    }
    SaeotConfig tmpCfg{};
    std::vector<std::wstring> freshExclusions;
    LoadConfigFromIni(GetDefaultConfigPath(), tmpCfg, &freshExclusions, nullptr);
    std::lock_guard<std::mutex> lock(g_procHookMutex);
    g_cachedUserExclusions = std::move(freshExclusions);
    g_lastExclusionsGen = curGen;
}

// Safely queues a user-mode APC to a remote process thread WITHOUT leaking the caller's
// active WinSxS ActivationContext pointer into the target process!
//
// Background (7-Zip / SxS crash root cause):
// Windows KERNELBASE!QueueUserAPC queries the calling thread's current ActivationContext via
// RtlQueryInformationActivationContext and forwards that raw PACTIVATION_CONTEXT pointer as
// SystemArgument2 to NtQueueApcThreadEx2 -> ntdll!RtlDispatchAPC. When explorer.exe (or any
// SxS/COM/ComCtl32-active parent) spawns a child like 7zFM.exe while holding a non-NULL active
// ActivationContext, RtlDispatchAPC pushes the parent's heap pointer onto the child's TEB,
// causing an immediate 0xC0000005 AV inside ntdll!RtlFindActivationContextSectionString during
// LoadLibraryW before WinMain even begins.
//
// Isolating the call inside ActivateActCtx(nullptr, &cookie) / DeactivateActCtx(0, cookie) and
// double-checking RtlQueryInformationActivationContext ensures SystemArgument2 is ALWAYS NULL
// (0x0) or INVALID_HANDLE_VALUE (-1) across x64, x86 (WoW64), and ARM64!
bool QueueSafeCrossProcessApc(HANDLE hThread, PAPCFUNC pfnApc, ULONG_PTR dwData, DWORD* outErr) noexcept {
    if (outErr) *outErr = ERROR_SUCCESS;
    if (!hThread || !pfnApc) {
        if (outErr) *outErr = ERROR_INVALID_PARAMETER;
        return false;
    }

    ULONG_PTR actCtxCookie = 0;
    if (!ActivateActCtx(nullptr, &actCtxCookie)) {
        if (outErr) *outErr = GetLastError();
        return false;
    }

    // Belt-and-suspenders verification: confirm the active ActivationContext on this thread is
    // truly NULL (or NO_INHERIT) before calling QueueUserAPC so a cross-process pointer can NEVER escape.
    bool safeActCtx = true;
    if (HMODULE hNtdll = GetModuleHandleW(L"ntdll.dll")) {
        struct ActCtxBasicInfo {
            HANDLE hActCtx;
            ULONG  dwFlags;
        };
        using FnRtlQueryInfoActCtx = LONG(NTAPI*)(ULONG, HANDLE, PVOID, ULONG, PVOID, SIZE_T, PSIZE_T);
        auto pQuery = reinterpret_cast<FnRtlQueryInfoActCtx>(
            GetProcAddress(hNtdll, "RtlQueryInformationActivationContext"));
        if (pQuery) {
            ActCtxBasicInfo info{};
            SIZE_T retLen = 0;
            // Flags=1 (RTL_QUERY_INFORMATION_ACTIVATION_CONTEXT_FLAG_USE_ACTIVE_ACTIVATION_CONTEXT),
            // InfoClass=1 (ActivationContextBasicInformation) — exact query KERNELBASE!QueueUserAPC runs.
            if (pQuery(1u, nullptr, nullptr, 1u, &info, sizeof(info), &retLen) >= 0) {
                const bool noInherit = (info.dwFlags & 1u) != 0;
                if (!noInherit && info.hActCtx != nullptr && info.hActCtx != INVALID_HANDLE_VALUE) {
                    safeActCtx = false;
                }
            }
        }
    }

    DWORD queued = 0;
    DWORD err = ERROR_SUCCESS;
    if (safeActCtx) {
        SetLastError(ERROR_SUCCESS);
        queued = QueueUserAPC(pfnApc, hThread, dwData);
        err = queued ? ERROR_SUCCESS : GetLastError();
    } else {
        err = ERROR_SXS_INVALID_ACTCTXDATA_FORMAT;
    }

    DeactivateActCtx(0, actCtxCookie);
    if (outErr) *outErr = err;
    return queued != 0;
}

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

bool ShouldEarlyInjectTargetExe(const std::wstring& exePath, const std::wstring& cmdLine = {}) {
    if (exePath.empty()) return false;

    size_t sl = exePath.find_last_of(L"\\/");
    std::wstring baseLower = ToLowerW(sl == std::wstring::npos ? exePath : exePath.substr(sl + 1));

    // Check mandatory + cached user exclusions and anti-cheat-protected game directories.
    // Interactive GPU companion/overlay apps (NVIDIA App/Overlay, AMD Adrenalin, RTSS/Afterburner)
    // are NOT excluded; they run safely in Safe Font-Only Mode.
    if (IsConsoleHostProcessName(baseLower)) {
        return false;
    }
    // Never early-APC inject Cygwin/MSYS2 terminals (e.g. Git Bash mintty.exe):
    // msys-2.0.dll runs a time-critical CSI 6n DSR handshake during /etc/profile -> git.exe startup;
    // defer cleanly to saeot_svc post-settle injection so PTY echo/icanon never breaks!
    if (IsCygwinMsysTerminalProcessName(baseLower)) {
        return false;
    }
    // Never pre-entry APC inject GPU companion / overlay / CEF suites (NVIDIA App, NVIDIA Overlay,
    // AMD Adrenalin, Intel Arc, RTSS, MSI Afterburner): their libcef.dll + chrome_elf.dll + multi-plugin
    // loaders initialize CEF sandbox brokers before WinMain; defer cleanly to saeot_svc post-settle!
    if (IsGpuOverlayOrCefUiProcessName(baseLower) || IsGpuOverlayOrCefUiImagePath(exePath)) {
        return false;
    }
    if (IsComSurrogateProcessName(baseLower) && !IsInteractiveUiComSurrogateCommandLine(cmdLine)) {
        return false;
    }
    if (IsMsiInstallerProcessName(baseLower) && !IsInteractiveMsiInstallerCommandLine(cmdLine)) {
        return false;
    }
    if (IsAntiCheatProtectedImagePath(exePath)) {
        return false;
    }
    RefreshCachedUserExclusionsIfNeeded();
    {
        std::lock_guard<std::mutex> lock(g_procHookMutex);
        if (IsProcessExcluded(baseLower, g_cachedUserExclusions)) {
            return false;
        }
    }

    // Generalized PE-header classification (ZERO app-name hardcoding!):
    // Inject same-architecture Windows GUI subsystem executables (IMAGE_SUBSYSTEM_WINDOWS_GUI) plus
    // explicitly interactive CUI Java GUI launchers (e.g. JetBrains Patch Updater com.intellij.updater.Runner).
    // Console/CLI tools (cmd, git, p4, cl, python, node, headless java/gradle/maven) are skipped in ~15us!
    PeExecInfo pe{};
    if (!QueryExecutablePeInfo(exePath, pe)) {
        return false;
    }
    const bool isInteractiveJavaUi =
        IsJavaConsoleLauncherProcessName(baseLower) &&
        IsInteractiveJavaUiCommandLine(cmdLine, exePath);
    const bool isInteractiveWinPs =
        IsPowerShellConsoleCompatProcessName(baseLower) &&
        IsInteractiveWinPowerShellCommandLine(cmdLine);
    if (!pe.IsGuiSubsystem() && !isInteractiveJavaUi && !isInteractiveWinPs) {
        return false;
    }
    // Never pre-entry APC inject Microsoft Office Click-to-Run (.c2r) or embedded Detours (.detourc)
    // executables (e.g. EXCEL.EXE / WINWORD.EXE / POWERPNT.EXE opened directly from File Explorer):
    // their static imports intentionally delay-load user32/gdi32/ole32/shell32 so AppVIsvSubsystems
    // can initialize App-V virtual registry/COM/Detours before WinMain. Defer to saeot_svc!
    if (pe.IsClickToRunOrDetoursInstrumented() || IsOfficeClickToRunAppProcessName(baseLower)) {
        return false;
    }
    if (pe.machine != GetCurrentBinaryMachine()) {
        return false; // Cross-arch (e.g. x64 -> x86) handled safely by saeot_svc + saeot_helper32
    }
    return true;
}

bool IsSameRuntimeArchAsCurrentProcess(HANDLE hChildProcess, const wchar_t* childExePath) noexcept {
    if (!hChildProcess) return false;
    uint16_t selfMachine = GetCurrentBinaryMachine();
    QueryProcessRuntimeMachine(GetCurrentProcess(), L"", selfMachine);

    uint16_t childMachine = IMAGE_FILE_MACHINE_UNKNOWN;
    std::wstring childPath = childExePath ? std::wstring(childExePath) : std::wstring{};
    if (!QueryProcessRuntimeMachine(hChildProcess, childPath, childMachine) ||
        childMachine == IMAGE_FILE_MACHINE_UNKNOWN) {
        return false;
    }
    return selfMachine == childMachine;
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
    if (!IsSameRuntimeArchAsCurrentProcess(hProcess, childExePath)) {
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

    // Never inject into already-exited, cross-session, kernel-sandboxed/protected processes
    // (CIG / Win32kLockdown / Untrusted / PPL), or handles whose VM / thread-APC rights were stripped
    // by a kernel anti-cheat/EDR driver (ObRegisterCallbacks).
    if (WaitForSingleObject(hProcess, 0) != WAIT_TIMEOUT) {
        return false;
    }
    DWORD selfSess = 0, childSess = 0;
    if (ProcessIdToSessionId(GetCurrentProcessId(), &selfSess) &&
        ProcessIdToSessionId(childPid, &childSess) &&
        childSess != selfSess) {
        return false;
    }
    if (QueryProcessKernelSandboxBlock(hProcess) != KernelSandboxBlockReason::None ||
        !HasHandleAccessRights(hProcess, PROCESS_VM_OPERATION | PROCESS_VM_WRITE) ||
        !HasHandleAccessRights(hThread, THREAD_SET_CONTEXT)) {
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

    // Queue LoadLibraryW as a user-mode APC on the suspended main thread with ActivationContext isolation.
    // Windows ntdll!LdrpInitializeProcess invokes NtTestAlert() AFTER kernel32 is ready
    // and BEFORE mainCRTStartup / WinMain executes a single instruction!
    DWORD apcErr = ERROR_SUCCESS;
    if (!QueueSafeCrossProcessApc(hThread, pLoadLibraryW, reinterpret_cast<ULONG_PTR>(remoteMem), &apcErr)) {
        logDeferredToSvc(L"QueueSafeCrossProcessApc", apcErr);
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
    if (IsHookProcessTerminating()) return false;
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
        const std::wstring cmdW = (lpCommandLine && lpCommandLine[0]) ? std::wstring(lpCommandLine) : std::wstring{};
        const bool nonRenderingSub = !cmdW.empty() &&
            IsNonRenderingChromiumSubprocessCommandLine(cmdW);
        if (!nonRenderingSub &&
            ExtractTargetExecutablePathW(lpApplicationName, lpCommandLine, targetExe) &&
            ShouldEarlyInjectTargetExe(targetExe, cmdW)) {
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
            ShouldEarlyInjectTargetExe(targetExe, cmdW)) {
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
        auto& st = GetHookState();
        g_lastExclusionsGen = st.shared.IsValid() ? st.shared.Get()->generation : 0;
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
