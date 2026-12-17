#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace saeot {

inline constexpr const wchar_t* kSaeotSymbolsFamilyName = L"Saeot Symbols";
inline constexpr const wchar_t* kSaeotSymbolsFileName   = L"saeot_symbols.ttf";

enum class SaeotSymbolCategory : uint8_t {
    None = 0,
    AppleLogo,      // U+F8FF, U+F302, U+F179
    AppleKeyboard,  // U+2318, U+2325, U+2303, U+21E7, U+21EA, U+232B, U+2326, U+238B, ...
    NintendoButton, // U+E000..E006, U+E073..E07E, U+E0A0..E0B6, U+E0E0..E124
    LinuxPenguin,   // U+F17C, U+F31A, U+E712, U+F033D
};

// Fast O(1) classifier for all supported Saeot symbol codepoints.
SaeotSymbolCategory ClassifySaeotSymbol(uint32_t codepoint) noexcept;

inline bool IsSaeotSymbolCodepoint(uint32_t codepoint) noexcept {
    return ClassifySaeotSymbol(codepoint) != SaeotSymbolCategory::None;
}

// Returns the ordered list of all Unicode codepoints mapped in "Saeot Symbols".
const std::vector<uint32_t>& GetAllSaeotSymbolCodepoints();

// Builds the complete, valid TrueType SFNT (.ttf) binary for "Saeot Symbols" in memory.
std::vector<uint8_t> BuildSaeotSymbolsTtfBuffer();

// Returns the preferred on-disk path (%ProgramData%\saeot\fonts\saeot_symbols.ttf,
// falling back to %LOCALAPPDATA%\saeot\fonts\saeot_symbols.ttf when ProgramData is not writable).
std::wstring GetSaeotSymbolsFontPath();

// Returns the path to an already-materialized saeot_symbols.ttf on disk (or empty if none exists).
std::wstring ResolveExistingSaeotSymbolsFontPath();

// Materializes or updates saeot_symbols.ttf on disk with AppContainer/LPAC Read+Execute ACLs
// (never touches C:\Windows\Fonts). Returns the full file path on success, or empty on failure.
std::wstring EnsureSaeotSymbolsFontFile();

// Activates "Saeot Symbols" for the active saeot session:
// - Materializes saeot_symbols.ttf in %ProgramData%\saeot\fonts (or %LOCALAPPDATA%\saeot\fonts)
// - Registers "Saeot Symbols (TrueType)" in HKLM (elevated) or HKCU (standard user) Fonts
// - Registers GDI font resource for immediate visibility without relogin
// - Appends saeot_symbols.ttf to existing core UI FontLink\SystemLink entries (when elevated)
bool ActivateSaeotSymbolsFont();

// Cleanly deactivates "Saeot Symbols" when saeot is paused, stopped, emergency-reverted, or uninstalled:
// - Strips saeot_symbols.ttf from HKLM FontLink\SystemLink entries
// - Removes "Saeot Symbols (TrueType)" from both HKLM and HKCU Fonts
// - Unloads GDI font resource cleanly
bool DeactivateSaeotSymbolsFont();

// Returns true if "Saeot Symbols (TrueType)" is currently registered in HKLM or HKCU Fonts.
bool IsSaeotSymbolsFontRegistered();

} // namespace saeot
