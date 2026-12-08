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
bool InjectDllSameArch(DWORD pid, const std::wstring& dllFullPath);

// Injects a single GUI process (and sibling renderers if multi-process browser/Electron app).
void InjectGuiProcessByPid(
    DWORD pid,
    const std::wstring& hook64Path,
    const std::wstring& helper32Path,
    const std::wstring& hook32Path,
    const std::vector<std::wstring>& userExclusions);

// Lightweight targeted scan: injects ONLY active GUI desktop apps, UWP CoreWindows,
// Windows 11 shell UI hosts, and sibling renderers of active GUI browsers/Electron apps.
// Never injects into headless CLI, compilers, indexers, or background daemons!
void ScanAndInjectDesktopProcesses(
    const std::wstring& hook64Path,
    const std::wstring& helper32Path,
    const std::wstring& hook32Path,
    const std::vector<std::wstring>& userExclusions);

// Clears attempted-PID cache (called when Saeot is re-enabled after being disabled).
void ResetInjectorCache();

} // namespace saeot::svc
