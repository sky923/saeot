#pragma once

#include <windows.h>
#include <string>

namespace saeot::hook {

bool InstallGdiHooks();
bool IsScriptTextOutHookInstalled() noexcept;
bool IsThemeSysFontHookInstalled() noexcept;
void UninstallGdiHooks();

} // namespace saeot::hook
