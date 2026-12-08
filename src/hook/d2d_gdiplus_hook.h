#pragma once

#include <windows.h>

namespace saeot::hook {

bool InstallDirect2DHooks();
void UninstallDirect2DHooks();

bool InstallGdiPlusHooks();
void UninstallGdiPlusHooks();

} // namespace saeot::hook
