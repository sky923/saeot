#pragma once

#include <windows.h>

namespace saeot::hook {

// Hooks user32 DefWindowProcW/A and DefDlgProcW to upgrade standard legacy Win32 DWM title bars
// with macOS FreeType typography and full-color COLRv1/sbix/CBDT emojis while keeping 100% native
// Windows 11 chrome (rounded corners, icon, min/max/close, Snap Layouts, dragging, dark/light/accent).
bool InstallTitlebarHooks();
void UninstallTitlebarHooks();

// Refreshes all existing top-level legacy windows in the current process (called on init & toggle).
void RefreshCurrentProcessTitlebars();

} // namespace saeot::hook
