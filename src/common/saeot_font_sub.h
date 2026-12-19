#pragma once

#include "saeot_shared.h"
#include <cstdint>
#include <string>
#include <vector>

namespace saeot {

enum class SaeotFontGenericStyle : uint8_t {
    None = 0,
    SansSerif,
    Serif,
    FixedWidth,
};

struct FontSubstitutionRule {
    std::vector<std::wstring> sources; // 0..N source font names (case-insensitive; may include uninstalled names)
    std::wstring              target;  // 0 or 1 target font name (empty or not installed -> rule inactive, system default)

    bool operator==(const FontSubstitutionRule& o) const noexcept {
        return sources == o.sources && target == o.target;
    }
};

struct FontSubstitutionSettings {
    bool enabled            = false; // Master switch (bottom checkbox next to Save & Apply)
    bool commonStyleEnabled = false; // Separate checkbox for Common Style (Sans-serif / Serif / Fixed-width)
    std::wstring sansSerifFont;      // Representative Sans-serif font (empty or not installed -> system default)
    std::wstring serifFont;          // Representative Serif font (empty or not installed -> system default)
    std::wstring fixedWidthFont;     // Representative Fixed-width font (empty or not installed -> system default)
    std::vector<FontSubstitutionRule> rules;

    bool operator==(const FontSubstitutionSettings& o) const noexcept {
        return enabled == o.enabled &&
               commonStyleEnabled == o.commonStyleEnabled &&
               sansSerifFont == o.sansSerifFont &&
               serifFont == o.serifFont &&
               fixedWidthFont == o.fixedWidthFont &&
               rules == o.rules;
    }
};

// Trims leading/trailing whitespace from a font name.
std::wstring TrimFontName(const std::wstring& s);

// Resolves the preferred readable font_sub.ini path (%ProgramData%\saeot or %LOCALAPPDATA%\saeot).
std::wstring GetFontSubConfigPath();

// Loads/saves FontSubstitutionSettings using atomic UTF-8 file I/O (lossless Korean/CJK/Unicode)
// with dual-location persistence (%ProgramData%\saeot\font_sub.ini + %LOCALAPPDATA%\saeot\font_sub.ini)
// and AppContainer/LPAC read ACLs. If explicitPath is provided, reads/writes only that file.
bool LoadFontSubstitutionSettings(
    FontSubstitutionSettings& outSettings,
    const std::wstring* explicitPath = nullptr);

bool SaveFontSubstitutionSettings(
    const FontSubstitutionSettings& settings,
    const std::wstring* explicitPath = nullptr);

// Installed system/user font enumeration & autocomplete (excludes '@' vertical, Saeot Symbols & (saeot) shadows).
std::vector<std::wstring> EnumerateInstalledSystemFonts(bool forceRefresh = false);
std::vector<std::wstring> SearchInstalledSystemFonts(const std::wstring& query, size_t maxResults = 25);
bool IsFontInstalledOnSystem(const std::wstring& fontName);
std::wstring ResolveCanonicalInstalledFontName(const std::wstring& fontName);
void InvalidateInstalledFontCatalog();

// Icon/emoji/symbol exclusion guard & generic style classifier (Sans-serif / Serif / Fixed-width).
bool IsFontExcludedFromSubstitution(const std::wstring& fontName) noexcept;
SaeotFontGenericStyle ClassifyFontGenericStyle(const std::wstring& fontName, uint8_t gdiPitchAndFamily = 0) noexcept;

// Pure deterministic resolver (custom rules > common style rules; skips empty/uninstalled targets; single-hop only).
bool ResolveFontSubstitutionFromSettings(
    const FontSubstitutionSettings& settings,
    const std::wstring& requestedFont,
    uint8_t gdiPitchAndFamily,
    std::wstring& outTargetFont);

// High-speed cached runtime resolver used by injected hook DLLs (GDI, DirectWrite, GDI+).
// Automatically bypasses saeot_tray.exe so the Settings UI always renders authentic source/target previews!
bool IsFontSubstitutionBypassedForCurrentProcess() noexcept;
void SetRuntimeFontSubstitutionBypass(bool bypass) noexcept;
void SetRuntimeFontSubstitutionOverride(const FontSubstitutionSettings* settings);
void InvalidateRuntimeFontSubstitutionCache() noexcept;

bool HasActiveRuntimeFontSubstitution(LONG currentGeneration) noexcept;
bool ResolveRuntimeFontSubstitution(
    const wchar_t* requestedFont,
    uint8_t gdiPitchAndFamily,
    LONG currentGeneration,
    std::wstring& outTargetFont);

} // namespace saeot
