#pragma once

#include <windows.h>
#include <string>

namespace saeot::hook {

bool TryEarlyDllMainPromoteToGdiScaling(const std::wstring& procNameLower) noexcept;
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
