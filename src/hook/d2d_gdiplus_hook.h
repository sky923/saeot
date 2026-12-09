#pragma once

#include <windows.h>

namespace saeot::hook {

bool InstallDirect2DHooks();
bool IsDirect2DHookInstalled() noexcept;
void UninstallDirect2DHooks();

bool InstallGdiPlusHooks();
bool IsGdiPlusHookInstalled() noexcept;
void UninstallGdiPlusHooks();

} // namespace saeot::hook
