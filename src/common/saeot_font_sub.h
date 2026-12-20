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

// Official Microsoft Windows UI system font roles (NONCLIENTMETRICSW / ICONMETRICS / UxTheme TMT_*FONT / WinUI).
enum class WinUiFontComponent : uint8_t {
    SystemUi     = 0, // Modern Windows System UI (Segoe UI / Segoe UI Variable / Text)
    Caption      = 1, // Window Title Bar (lfCaptionFont / TMT_CAPTIONFONT / Legacy Titlebar)
    SmallCaption = 2, // Tool Window Title Bar (lfSmCaptionFont / TMT_SMALLCAPTIONFONT)
    Menu         = 3, // Menu Bar & Context Menu (lfMenuFont / TMT_MENUFONT)
    Message      = 4, // Message Box & Dialog UI (lfMessageFont / TMT_MSGBOXFONT / MS Shell Dlg)
    Status       = 5, // Status Bar & Tooltip (lfStatusFont / TMT_STATUSFONT / Segoe UI Variable Small)
    Icon         = 6, // Desktop & Explorer Icon Title (SPI_GETICONTITLELOGFONT / TMT_ICONTITLEFONT)
    Count        = 7
};

inline constexpr size_t kWinUiFontComponentCount = static_cast<size_t>(WinUiFontComponent::Count);

struct WinUiSystemFontSettings {
    bool         enabled = false; // Separate enable checkbox for Windows UI System Font Replacement
    std::wstring fonts[kWinUiFontComponentCount];

    std::wstring& At(WinUiFontComponent c) noexcept {
        return fonts[static_cast<size_t>(c)];
    }
    const std::wstring& At(WinUiFontComponent c) const noexcept {
        return fonts[static_cast<size_t>(c)];
    }
    bool HasAnyConfigured() const noexcept {
        for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
            if (!fonts[i].empty()) return true;
        }
        return false;
    }
    bool operator==(const WinUiSystemFontSettings& o) const noexcept {
        if (enabled != o.enabled) return false;
        for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
            if (fonts[i] != o.fonts[i]) return false;
        }
        return true;
    }
};

struct FontSubstitutionRule {
    std::vector<std::wstring> sources; // 0..N source font names (case-insensitive; may include uninstalled names)
    std::wstring              target;  // 0 or 1 target font name (empty or not installed -> rule inactive, system default)

    bool operator==(const FontSubstitutionRule& o) const noexcept {
        return sources == o.sources && target == o.target;
    }
};

struct FontSubstitutionSettings {
    bool                    enabled            = false; // Master switch (bottom checkbox next to Save & Apply)
    WinUiSystemFontSettings winUi{};                    // 2nd priority: Windows UI System Font Replacement
    bool                    commonStyleEnabled = false; // 3rd priority: Common Style (Sans-serif / Serif / Fixed-width)
    std::wstring            sansSerifFont;              // Representative Sans-serif font (empty or not installed -> system default)
    std::wstring            serifFont;                  // Representative Serif font (empty or not installed -> system default)
    std::wstring            fixedWidthFont;             // Representative Fixed-width font (empty or not installed -> system default)
    std::vector<FontSubstitutionRule> rules;            // 1st priority (highest): Custom Font Group Replacement Rules

    bool operator==(const FontSubstitutionSettings& o) const noexcept {
        return enabled == o.enabled &&
               winUi == o.winUi &&
               commonStyleEnabled == o.commonStyleEnabled &&
               sansSerifFont == o.sansSerifFont &&
               serifFont == o.serifFont &&
               fixedWidthFont == o.fixedWidthFont &&
               rules == o.rules;
    }
};

// Priority conflict / adjustment reporting (Priority: 1. Custom Rules > 2. Windows UI System Fonts > 3. Common Styles)
enum class PriorityAdjustmentKind : uint8_t {
    None = 0,
    TargetRedirectedByCustomRule,    // Configured target font F is matched by Custom Rule #N -> redirected to T
    TargetClearedByCustomRule,       // Configured target font F is matched by Custom Rule #N (empty/uninstalled target) -> system default
    SystemSourceOverriddenByCustom,  // Underlying OS component font (e.g. Segoe UI / Malgun Gothic) is matched directly by Custom Rule #N
    StylePartiallyOverriddenByCustom,// One or more fonts in this Common Style are overridden by 1st-priority Custom Rule(s)
    StyleOverriddenByWinUi,          // 2nd-priority Windows UI System Font(s) take precedence over this 3rd-priority Common Style
};

struct FontPriorityAdjustment {
    PriorityAdjustmentKind kind = PriorityAdjustmentKind::None;
    size_t       ruleIndex = 0;         // 0-based index into settings.rules (when caused by a custom rule)
    std::wstring configuredFont;        // Original configured font in this slot
    std::wstring effectiveFont;         // Final effective font after priority adjustment (empty = system default)
    std::wstring conflictingSource;     // Conflicting source font(s) or active Windows UI component names
    std::wstring ruleTargetFont;        // Effective target of the conflicting custom rule (empty = system default)
};

struct WinUiComponentResolution {
    WinUiFontComponent component = WinUiFontComponent::SystemUi;
    std::wstring       configuredFont;
    std::wstring       effectiveFont;   // Final installed canonical font applied (empty = OS system default)
    bool               isUninstalled = false;
    std::vector<FontPriorityAdjustment> adjustments;
};

struct CommonStyleResolution {
    SaeotFontGenericStyle style = SaeotFontGenericStyle::SansSerif;
    std::wstring          configuredFont;
    std::wstring          effectiveFont; // Final installed canonical font applied (empty = OS system default)
    bool                  isUninstalled = false;
    std::vector<FontPriorityAdjustment> adjustments;
};

struct FontSubPriorityReport {
    WinUiComponentResolution winUi[kWinUiFontComponentCount];
    CommonStyleResolution    common[3]; // 0=SansSerif, 1=Serif, 2=FixedWidth
};

// Trims leading/trailing whitespace from a font name.
std::wstring TrimFontName(const std::wstring& s);

// Returns true if two font names refer to the same font family (case-insensitive or bilingual alias, e.g. "맑은 고딕" == "Malgun Gothic").
bool AreSameFontFamilyByAlias(const std::wstring& a, const std::wstring& b);

// Parses/formats canonical CLI/INI key names for WinUiFontComponent.
const wchar_t* WinUiComponentToIniKey(WinUiFontComponent c) noexcept;
const wchar_t* WinUiComponentToCliKey(WinUiFontComponent c) noexcept;
bool ParseWinUiComponentKey(const std::wstring& raw, WinUiFontComponent& outComp) noexcept;

// Queries authentic OS default font face names for each WinUiFontComponent (from NONCLIENTMETRICSW / ICONMETRICS).
void QueryNativeWinUiComponentFonts(std::wstring outNativeFonts[kWinUiFontComponentCount]);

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

// Pure deterministic 3-tier resolver (1. Custom Rules > 2. Windows UI System Fonts > 3. Common Styles).
// Skips empty/uninstalled targets; applies Custom Rule chaining when a Tier 2/3 target is overridden by Tier 1.
bool ResolveFontSubstitutionFromSettings(
    const FontSubstitutionSettings& settings,
    const std::wstring& requestedFont,
    uint8_t gdiPitchAndFamily,
    std::wstring& outTargetFont);

// Pure deterministic component resolver for Windows UI System Font roles (NONCLIENTMETRICSW / UxTheme / Titlebar).
// Priority: 1. Custom Rules (on originalOsFont or on chosen WinUI target) > 2. Windows UI System Font > 3. Common Style.
bool ResolveWinUiComponentFontFromSettings(
    const FontSubstitutionSettings& settings,
    WinUiFontComponent component,
    const std::wstring& originalOsFont,
    std::wstring& outTargetFont);

// Analyzes effective resolutions and all priority conflicts/adjustments for UI banners and CLI status output.
FontSubPriorityReport AnalyzeFontSubstitutionPriorities(
    const FontSubstitutionSettings& settings,
    const std::wstring* nativeFontsOverride = nullptr);

// High-speed cached runtime resolver used by injected hook DLLs (GDI, DirectWrite, GDI+, UxTheme, Titlebar).
// Automatically bypasses saeot_tray.exe so the Settings UI always renders authentic source/target previews!
bool IsFontSubstitutionBypassedForCurrentProcess() noexcept;
void SetRuntimeFontSubstitutionBypass(bool bypass) noexcept;
void SetRuntimeFontSubstitutionOverride(const FontSubstitutionSettings* settings);
void InvalidateRuntimeFontSubstitutionCache() noexcept;

bool HasActiveRuntimeFontSubstitution(LONG currentGeneration) noexcept;
bool HasActiveRuntimeWinUiFontSubstitution(LONG currentGeneration) noexcept;

bool ResolveRuntimeFontSubstitution(
    const wchar_t* requestedFont,
    uint8_t gdiPitchAndFamily,
    LONG currentGeneration,
    std::wstring& outTargetFont);

bool ResolveRuntimeWinUiComponentFont(
    WinUiFontComponent component,
    const wchar_t* originalOsFont,
    LONG currentGeneration,
    std::wstring& outTargetFont);

} // namespace saeot
