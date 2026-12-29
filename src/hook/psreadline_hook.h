#pragma once

namespace saeot::hook {

// Lightweight console-only hooks installed strictly inside interactive Windows PowerShell 5.1
// (`powershell.exe`, never `pwsh.exe` or non-interactive scripts) to fix Windows 11's built-in
// PSReadLine 2.0.0 `LengthInBufferCells` width bug (`U+2189..U+FFE6` -> 2 cells) that causes
// progressive caret drift in Windows Terminal (`wt.exe`) and `conhost.exe` when typing `` etc.
bool InstallPsReadLineConsoleHooks();
void UninstallPsReadLineConsoleHooks();
bool IsPsReadLineConsoleHookInstalled() noexcept;

} // namespace saeot::hook
