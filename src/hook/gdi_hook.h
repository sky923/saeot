#pragma once

#include <windows.h>

namespace saeot::hook {

bool InstallGdiHooks();
bool IsScriptTextOutHookInstalled() noexcept;
bool IsThemeSysFontHookInstalled() noexcept;
void UninstallGdiHooks();

} // namespace saeot::hook
