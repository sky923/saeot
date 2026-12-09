#pragma once

#include <windows.h>

namespace saeot::hook {

bool InstallDirectWriteHooks();
bool IsDirectWriteHookInstalled() noexcept;
void UninstallDirectWriteHooks();

} // namespace saeot::hook
