#pragma once

namespace saeot::hook {

// Lightweight console-only hooks installed strictly inside interactive PowerShell sessions
// (`powershell.exe` and `pwsh.exe`, never non-interactive scripts) to fix:
//  1) Windows 11 PSReadLine 2.0.0's `LengthInBufferCells` width bug (`U+2189..U+FFE6` -> 2 cells)
//     that causes progressive caret drift when typing `` etc.
//  2) PSReadLine 2.0.0 / 2.4.5+ NFD width overcounting (Hangul Jamo / Kana Dakuten / combining marks)
//     causing rightward caret drift in Windows Terminal (`wt.exe`).
bool InstallPsReadLineConsoleHooks();
void UninstallPsReadLineConsoleHooks();
bool IsPsReadLineConsoleHookInstalled() noexcept;

// Lightweight ConPTY input pipe hook installed strictly inside Windows Terminal (`WindowsTerminal.exe`)
// to transparently normalize pasted/typed NFD sequences (plain UTF-8 / bracketed paste and Win32 Input
// Mode) to NFC when Saeot NFD rendering is enabled — eliminating caret drift in PowerShell and broken
// mid-syllable / tofu editing corruption in Git Bash (`bash.exe`) while leaving stdout untouched!
bool InstallWindowsTerminalNfdInputHook();
void UninstallWindowsTerminalNfdInputHook();
bool IsWindowsTerminalNfdInputHookInstalled() noexcept;

} // namespace saeot::hook
