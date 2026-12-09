#pragma once

#include <windows.h>

namespace saeot::hook {

bool InstallDirectWriteHooks();
bool IsDirectWriteHookInstalled() noexcept;
bool IsDirectWriteCoreHookInstalled() noexcept;
void UninstallDirectWriteHooks();

} // namespace saeot::hook
