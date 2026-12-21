#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace saeot {

inline constexpr const wchar_t* kSaeotSymbolsFamilyName = L"Saeot Symbols";
inline constexpr const wchar_t* kSaeotSymbolsFileName   = L"saeot_symbols.ttf";

enum class SaeotSymbolCategory : uint8_t {
    None = 0,
    AppleLogo,      // U+F8FF, U+F302, U+F179, U+E711, U+F0035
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

// Returns true if a local font path (.ttf or .ttc) is eligible for read-only mirrored symbol
// augmentation (skips Windows icon fonts, symbol-charset fonts, emoji fonts, and our own caches).
bool IsFontPathEligibleForSaeotSymbols(const std::wstring& fontPath) noexcept;

// Safely augments a TrueType (.ttf), OpenType Variable (.ttf with gvar/HVAR), or TrueType Collection
// (.ttc) buffer in-place by appending ONLY the Saeot Symbol glyphs that are MISSING from each host
// face's existing cmap (never overwriting any existing glyph, never modifying C:\Windows\Fonts,
// skipping CFF/OTF/Color/Symbol fonts). Returns true if at least one missing symbol glyph was appended.
bool AugmentTrueTypeBufferWithSaeotSymbols(std::vector<uint8_t>& sfntBytes, uint32_t* outAddedCodepoints = nullptr);

// Validates an in-memory SFNT (.ttf / .otf / .ttc) buffer through an isolated DirectWrite
// IDWriteInMemoryFontFileLoader (Analyze + CreateFontFace + GetGlyphCount > 0 for every face)
// so no malformed or WPF/DirectWrite-rejected mirror can ever be cached or registered.
bool ValidateSfntBufferWithDirectWrite(const std::vector<uint8_t>& sfntBytes) noexcept;

// Ensures a cached symbol-augmented mirror exists under %ProgramData%\saeot\sym_fonts
// (or %LOCALAPPDATA%\saeot\sym_fonts) for a local TrueType / Variable / TTC font file.
// If readOnlyProbe is true (used inside sandboxed content processes), only returns an existing
// cached mirror without attempting disk writes.
bool EnsureSymbolAugmentedFontCopy(
    const std::wstring& srcFontPath,
    std::wstring& outMirrorPath,
    bool readOnlyProbe = false);

// Resolves a mirror path inside \saeot\sym_fonts\ back to its original host font path
// (e.g. C:\Windows\Fonts\segoeui.ttf) so Chromium/Edge unhint/EBDT redirection can unwrap it cleanly.
bool ResolveOriginalPathForSymbolMirror(const std::wstring& mirrorPath, std::wstring& outOrigPath);

// Proactively builds symbol-augmented mirrors for core Windows UI/web/CJK fonts (Segoe UI Variable,
// Segoe UI, Malgun Gothic, Arial, Consolas, Cascadia Mono/Code, Calibri, Tahoma, Verdana, Times,
// Yu Gothic, Meiryo, MS Gothic, Microsoft YaHei/JhengHei, SimSun, Gulim, Batang, Cambria, etc.)
// so all apps and sandboxed browsers get instant cache hits on startup.
void WarmCoreSymbolAugmentedFontCache();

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
// - Auto-cleans any legacy v1.6.2-v1.6.5 absolute-path entries in HKLM Fonts & FontLink\SystemLink
//   (protecting WPF apps such as RaiDrive from HKLM absolute-path font parser crashes!)
// - Registers "Saeot Symbols (TrueType)" and DWrite-validated core shadow mirrors strictly in
//   Windows 10/11's official per-user HKCU Fonts key + live GDI font table
bool ActivateSaeotSymbolsFont();

// Cleanly deactivates "Saeot Symbols" when saeot is paused, stopped, emergency-reverted, or uninstalled:
// - Strips saeot_symbols.ttf from HKLM FontLink\SystemLink entries
// - Removes "Saeot Symbols (TrueType)" from both HKLM and HKCU Fonts
// - Removes saeot-managed Firefox/Gecko userContent.css & user.js symbol blocks cleanly
// - Unloads GDI font resource cleanly
bool DeactivateSaeotSymbolsFont();

// Synchronizes non-destructive, marker-delimited @font-face PUA rules in a single Gecko (Firefox)
// profile directory (chrome/userContent.css + user.js) so websites using @font-face webfonts
// followed only by generic families (e.g. 'Pretendard', sans-serif on meeco.kr) render Apple Logo,
// Nintendo Buttons & Linux Tux despite Gecko's W3C CSS Fonts Level 4 generic-family PUA restriction.
// Locally installed font families are automatically skipped to avoid shadowing native fonts.
bool SyncGeckoWebfontSymbolRulesForProfileDir(const std::wstring& profileDir, bool enable);

// Returns true if "Saeot Symbols (TrueType)" is currently registered in HKLM or HKCU Fonts.
bool IsSaeotSymbolsFontRegistered();

// Power-of-2 Google Docs transparent PNG resolution constants (default 2048px stays razor-sharp at full A4 width).
inline constexpr uint32_t kDefaultGoogleDocsPngSizePx = 2048u;
inline constexpr uint32_t kMinGoogleDocsPngSizePx     = 32u;
inline constexpr uint32_t kMaxGoogleDocsPngSizePx     = 4096u;

// Clamps and snaps `sizePx` to a valid power-of-2 resolution in [32, 4096] (0 -> default 2048px).
uint32_t NormalizeGoogleDocsPngSizePx(uint32_t sizePx) noexcept;

// Computes a high-contrast glyph ink color (0xRRGGBB) adapted to the sampled document background RGB
// around the current caret (light ink #F1F3F4/#FFFFFF on dark pages, charcoal #1F1F1F on light pages).
uint32_t ComputeAdaptiveGlyphInkRgbForBackground(uint32_t bgRgb) noexcept;

// Returns true if `codePoint` is a macOS special character rejected or tofu-corrupted by
// Google Docs' canvas editor (U+F8FF Apple Logo rendered via built-in BuildAppleLogoGlyph() vector,
// plus Lozenge, Presentation Ligatures fi/fl, and standalone spacing diacritics).
bool IsGoogleDocsPngFallbackCodepoint(uint32_t codePoint) noexcept;

// Rasterizes `codePoint` into an antialiased transparent RGBA buffer at `targetHeightPx` (10..4096px,
// directly rasterized via 4x supersampled analytical vector coverage at >= 128px or 256px->downsampled
// for small inline sizes) and encodes a standards-compliant compressed 32-bit RGBA PNG (pure C++20
// RFC 1951 Fixed-Huffman Deflate + PNG Sub filter, zero external/COM dependencies).
bool RenderMacSpecialCharToTransparentPng(
    uint32_t codePoint,
    uint32_t targetHeightPx,
    uint32_t inkRgb,
    std::vector<uint8_t>& outPngBytes,
    uint32_t* outWidthPx = nullptr,
    uint32_t* outHeightPx = nullptr);

} // namespace saeot
