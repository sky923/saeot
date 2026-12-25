#pragma once

#include <windows.h>

namespace saeot::hook {

bool TryPromoteCurrentProcessToGdiScaling(
    bool optionEnabled,
    bool renderingActive,
    bool standaloneMode,
    bool safeFontOnly);
bool InstallGdiHooks();
bool IsScriptTextOutHookInstalled() noexcept;
bool IsThemeSysFontHookInstalled() noexcept;
void UninstallGdiHooks();

} // namespace saeot::hook
