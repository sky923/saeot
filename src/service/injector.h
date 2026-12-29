#pragma once

#include <windows.h>
#include <atomic>
#include <string>
#include <vector>

namespace saeot::svc {

// Checks whether a process handle is 32-bit WoW64 on 64-bit Windows.
bool IsProcessWow64(HANDLE hProcess, bool& outIsWow64);

// Checks if a DLL (by filename) is already loaded in the target process.
bool IsModuleLoadedInProcess(DWORD pid, const wchar_t* moduleFileName);

// Structured outcome for DLL injection attempts so callers can distinguish genuine errors
// from benign lifecycle events (process already exited, OS kernel sandbox / LowerToken race).
enum class InjectOutcome : int {
    Succeeded           = 0,
    Failed              = 1,
    TargetExited        = 2,
    SandboxProtected    = 3,
    LoaderLockTimeout   = 4,
    Deferred            = 5, // Target is CREATE_SUSPENDED or PEB.Ldr uninitialized; retry later with zero error
    LoadLibraryRejected = 6, // Target process explicitly returned NULL from LoadLibraryW (anti-cheat/EDR/ACL); already logged
};

// Exit codes returned by saeot_helper32.exe --inject
constexpr DWORD kHelper32ExitOk                  = 0;
constexpr DWORD kHelper32ExitFailed              = 2;
constexpr DWORD kHelper32ExitTargetExited        = 10;
constexpr DWORD kHelper32ExitSandboxProtected    = 11;
constexpr DWORD kHelper32ExitLoaderLockTimeout   = 12;
constexpr DWORD kHelper32ExitDeferred            = 13;
constexpr DWORD kHelper32ExitLoadLibraryRejected = 14;

// Injects a same-architecture DLL into target PID via VirtualAllocEx + CreateRemoteThread(LoadLibraryW).
// If `outTimedOutInLoaderLock` is non-null, sets it true when LoadLibraryW is still pending behind loader lock.
// If `outOutcome` is non-null, receives the structured InjectOutcome (including TargetExited / SandboxProtected).
bool InjectDllSameArch(
    DWORD pid,
    const std::wstring& dllFullPath,
    bool* outTimedOutInLoaderLock = nullptr,
    InjectOutcome* outOutcome = nullptr);

// Returns true if a PID discovered via a WinEvent is an eligible GUI/font rendering target.
// Rejects invisible message-only/COM windows owned by short-lived CUI CLI tools (e.g. vswhere.exe).
bool ShouldInjectWindowEventPid(DWORD pid, bool windowVisible);

// Injects a single GUI process, its full process-tree GUI descendants (children & grandchildren),
// and any same-image multi-process GUI sibling instances (generalized, zero hardcoded app lists!).
void InjectGuiProcessByPid(
    DWORD pid,
    const std::wstring& hook64Path,
    const std::wstring& helper32Path,
    const std::wstring& hook32Path,
    const std::vector<std::wstring>& userExclusions);

// Low-latency early injection for freshly spawned PIDs reported by ETW ProcessStart:
// waits briefly (adaptive 5..25ms steps) if the newborn process is still inside LdrInitializeThunk,
// then injects BEFORE its first CreateWindowEx / CreateDialogParam locks DPI awareness to UNAWARE.
void InjectGuiProcessByPidEarly(
    DWORD pid,
    const std::wstring& hook64Path,
    const std::wstring& helper32Path,
    const std::wstring& hook32Path,
    const std::vector<std::wstring>& userExclusions,
    const std::atomic<bool>* keepRunning = nullptr);

// Full desktop reconciliation sweep: discovers all interactive GUI processes via visible windows,
// UWP CoreWindows, PE IMAGE_SUBSYSTEM_WINDOWS_GUI headers, and loaded GUI/font framework modules.
void ScanAndInjectDesktopProcesses(
    const std::wstring& hook64Path,
    const std::wstring& helper32Path,
    const std::wstring& hook32Path,
    const std::vector<std::wstring>& userExclusions);

// Ultra-lightweight new-process delta sweep (500ms cadence): inspects ONLY newly spawned or
// backoff-ready interactive GUI-subsystem processes (e.g. P4Merge launched from git/p4/CLI,
// new browser/WebEngine/CEF tabs, fast-starting Qt/WPF/Win32 tools) with near-0% idle CPU!
void ScanAndInjectNewGuiProcesses(
    const std::wstring& hook64Path,
    const std::wstring& helper32Path,
    const std::wstring& hook32Path,
    const std::vector<std::wstring>& userExclusions);

// Returns true if the given PID belongs to a multi-process GUI/Chromium/WebEngine app
// (generalized: detects multiple instances of same GUI exe OR Chromium/Skia module loaded).
bool IsMultiProcessGuiPid(DWORD pid);

// Fast lock-checked query: returns true if PID is settled (injected/excluded/CIG) OR waiting on retry backoff.
// Pass `verifyCreateTime = true` on event-driven callbacks (ETW/WinEvent) to defeat fast Windows PID reuse
// while periodic 500ms sweeps keep `verifyCreateTime = false` (zero extra OpenProcess syscalls!).
bool IsPidSettledOrBackingOff(DWORD pid, bool verifyCreateTime = false);

// Returns live count of CIG-protected (MicrosoftSignedOnly) processes using Avalon.Graphics calibration.
LONG GetActiveCigProtectedCount();

// Clears attempted-PID cache (called when Saeot is re-enabled after being disabled).
void ResetInjectorCache();

} // namespace saeot::svc
