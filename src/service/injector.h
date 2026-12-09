#pragma once

#include <windows.h>
#include <string>
#include <vector>

namespace saeot::svc {

// Checks whether a process handle is 32-bit WoW64 on 64-bit Windows.
bool IsProcessWow64(HANDLE hProcess, bool& outIsWow64);

// Checks if a DLL (by filename) is already loaded in the target process.
bool IsModuleLoadedInProcess(DWORD pid, const wchar_t* moduleFileName);

// Injects a same-architecture DLL into target PID via VirtualAllocEx + CreateRemoteThread(LoadLibraryW).
// If `outTimedOutInLoaderLock` is non-null, sets it true when LoadLibraryW is still pending behind loader lock.
bool InjectDllSameArch(DWORD pid, const std::wstring& dllFullPath, bool* outTimedOutInLoaderLock = nullptr);

// Injects a single GUI process, its full process-tree GUI descendants (children & grandchildren),
// and any same-image multi-process GUI sibling instances (generalized, zero hardcoded app lists!).
void InjectGuiProcessByPid(
    DWORD pid,
    const std::wstring& hook64Path,
    const std::wstring& helper32Path,
    const std::wstring& hook32Path,
    const std::vector<std::wstring>& userExclusions);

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
bool IsPidSettledOrBackingOff(DWORD pid);

// Returns live count of CIG-protected (MicrosoftSignedOnly) processes using Avalon.Graphics calibration.
LONG GetActiveCigProtectedCount();

// Clears attempted-PID cache (called when Saeot is re-enabled after being disabled).
void ResetInjectorCache();

} // namespace saeot::svc
