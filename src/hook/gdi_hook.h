#pragma once

#include <windows.h>

namespace saeot::hook {

bool InstallGdiHooks();
void UninstallGdiHooks();

} // namespace saeot::hook
