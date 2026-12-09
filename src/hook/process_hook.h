#pragma once

#include <windows.h>
#include <string>
#include <vector>

namespace saeot::hook {

// Records the current hook DLL's own full path (captured in DllMain) for early child injection.
void SetSelfHookDllPath(const std::wstring& fullPath);

// Installs generalized CreateProcessW/A early-injection hooks so ANY same-arch GUI child process
// (IMAGE_SUBSYSTEM_WINDOWS_GUI, e.g. P4V -> P4Merge, Explorer -> any GUI app, IDE -> diff/viewer)
// receives saeot_hook*.dll via QueueUserAPC(LoadLibraryW) BEFORE WinMain/QApplication runs!
// Console/CLI tools, excluded apps, CIG-protected renderers, and cross-arch children are never touched.
bool InstallProcessHooks(const std::vector<std::wstring>& userExclusions);
void UninstallProcessHooks();

} // namespace saeot::hook
