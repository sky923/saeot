#pragma once

#include <windows.h>

namespace saeot::hook {

// Hooks user32 DefWindowProcW/A, DefDlgProcW, ShowWindow, and SetWindowTextW/A (plus lazy
// per-thread WH_CALLWNDPROC / WH_CALLWNDPROCRET for custom WndProcs like conhost.exe) to
// render macOS FreeType typography and full-color COLRv1/sbix/CBDT emojis on legacy Win32
// DWM title bars while preserving 100% native Windows 11 thin 1px borders, rounded corners,
// DWMWA_CAPTION_COLOR, icons, and Snap Layouts.
//
// Architecture — Smart 1:1 Lockstep + Targeted Native DWM Handoff:
// - Normal 1:1 dragging & border resizing keep full-color emojis + macOS typography visible
//   continuously with zero monochrome flash, moving synchronously in WM_WINDOWPOSCHANGING
//   using cached relative offsets (zero-lag, zero-rasterization drag frames).
// - Only when dwm.exe actually applies an independent GPU scale/animation transform that
//   Win32 exposes no transform matrix for (Windows 11 top Snap Layouts drag bar, edge-snap /
//   maximize / minimize / restore animations, display rotation / DPI change, Win+Tab / Alt+Tab /
//   Snap Assist, or Virtual Desktop cloaking), saeot hands off instantaneously to native DWM
//   caption (WTNCA_NODRAWCAPTION = 0) and seamlessly resumes full-color emoji once settled.
bool InstallTitlebarHooks();
void UninstallTitlebarHooks();

// Refreshes all existing top-level legacy windows in the current process (called on init & toggle).
void RefreshCurrentProcessTitlebars();

// Diagnostic/test helper: returns the actual GDI face name & resolved weight last loaded for a custom caption overlay.
bool GetLastLoadedCaptionFaceForTest(wchar_t* outFace, size_t cap, int* outWeight) noexcept;

} // namespace saeot::hook
