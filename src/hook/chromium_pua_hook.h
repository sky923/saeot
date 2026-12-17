#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <string>

namespace saeot::hook {

struct ChromiumRenderTextCallSite {
    bool     found          = false;
    uint32_t callSiteRva    = 0; // RVA of `E8 <rel32>` (`call u_charType`) inside gfx::RenderText::ReplaceControlCharacter
    uint32_t targetRva      = 0; // RVA of ICU `u_charType(UChar32)` resolved from `callSiteRva + 5 + rel32`
    uint32_t matchCount     = 0; // Total distinct structural matches found (must be == 1 to patch safely!)
};

// Pure structural scanner over an executable `.text` byte range.
// Searches for the unique Windows Chromium `ui/gfx/render_text.cc::ReplaceControlCharacter()`
// PUA whitelist + `call u_charType(codepoint)` + `U_CONTROL_CHAR(0x0F)/U_PRIVATE_USE_CHAR(0x11) -> 0xFFFD`
// sequence, verifying the call target resides in `.text` and contains ICU `u_charType`'s signature.
ChromiumRenderTextCallSite FindChromiumRenderTextCharTypeCallSiteInCode(
    const uint8_t* textBytes,
    size_t textSize,
    uint32_t textRva) noexcept;

// Streaming low-memory PE `.text` scanner over a browser DLL file on disk (`chrome.dll`, `msedge.dll`,
// `vivaldi.dll`, `opera_browser.dll`, `whale.dll`, etc.) using 1 MiB sequential reads so the browser's
// mapped working set is NOT faulted in during initial discovery.
ChromiumRenderTextCallSite FindChromiumRenderTextCharTypeCallSiteInPeFile(
    const std::wstring& modulePath,
    const std::atomic<bool>* cancelFlag = nullptr);

// Installs (synchronously on HKCU RVA cache hit, or asynchronously via background sequential file
// scan on first run of a new Chromium build) the surgical call-site hook inside
// `gfx::RenderText::ReplaceControlCharacter` so Omnibox, Tab Strip, Bookmarks Bar, and Views controls
// render Saeot PUA symbols (Apple Logo U+F8FF, Nintendo Buttons, Linux Tux) while saeot is active,
// while leaving all control characters and non-Saeot PUA untouched and reverting cleanly when OFF.
bool InstallChromiumRenderTextPuaHook();

// Returns true if the Chromium RenderText PUA call-site hook is currently installed.
bool IsChromiumRenderTextPuaHookInstalled() noexcept;

// Returns true if a supported Chromium browser core DLL is currently loaded in this process.
bool IsChromiumRenderTextHostModuleLoaded() noexcept;

// Cleanly restores the original 4-byte `call rel32` target, drains any in-flight call, and frees
// the W^X near-trampoline stub. Safe to call multiple times or when not installed.
void UninstallChromiumRenderTextPuaHook();

// Test-only harness helper: patches a single verified in-memory `E8 <rel32>` call site targeting a
// supplied `u_charType`-compatible function, allowing `saeot_tests.exe` to validate live fast-path,
// slow-path, ON/OFF toggling, and byte-exact unpatching on both x64 and x86.
bool InstallChromiumRenderTextPuaHookForTestSite(uint8_t* callSiteAddr, void* origCharTypeAddr) noexcept;

} // namespace saeot::hook
