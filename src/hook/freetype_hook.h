#pragma once

#include <windows.h>

namespace saeot::hook {

// Detects whether an external bundled FreeType DLL (e.g. OpenJDK/JetBrains Runtime jbr\bin\freetype.dll,
// GTK/GIMP freetype6.dll / libfreetype-6.dll) is currently loaded in this process.
bool IsExternalFreeTypeModuleLoaded() noexcept;

// Installs MinHook detours on the loaded external FreeType DLL so Java Swing / JetBrains IDE /
// JetBrains Patch Updater and other FreeType-bundled applications receive macOS FreeType rendering
// (unhinted/configured hinting, EBDT suppression, optical stem darkening, and coverage shaping).
bool InstallExternalFreeTypeHooks();
bool IsExternalFreeTypeHookInstalled() noexcept;
void UninstallExternalFreeTypeHooks();

// Retains an OS reference count on the hooked external FreeType module so the host cannot unload it
// while detours remain active. Returns the matched module name (or nullptr if not loaded).
const wchar_t* FindLoadedExternalFreeTypeModuleName() noexcept;

} // namespace saeot::hook
