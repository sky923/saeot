#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace saeot::hook {

// Initializes the lightweight, strictly read-only in-process TSF (EditContext / ITfContext)
// query bridge in Chromium/Electron/Monaco processes so saeot_svc can read exact line text & caret
// offsets when external UI Automation TextPattern is unavailable.
// If `titlebarDefProcHookActive` is true, dispatches via titlebar_hook's existing DefWindowProcW hook
// (avoiding duplicate MinHook targets); otherwise hooks DefWindowProcW directly.
bool InstallTsfSubwordHook(bool titlebarDefProcHookActive);
void UninstallTsfSubwordHook();
bool IsTsfSubwordHookInstalled() noexcept;

// Fast 1-compare dispatch entry called at the top of titlebar_hook's Hook_DefWindowProcW.
// Returns true iff `msg` was our registered SaeotTsfReadQuery_v1 message and was handled.
bool HandleTsfSubwordQueryMessage(UINT msg, WPARAM wParam) noexcept;

} // namespace saeot::hook
