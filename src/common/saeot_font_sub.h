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

// Valid Windows UI system font size override range in typographic points (0 = OS system default).
inline constexpr int kWinUiFontSizeMinPt = 6;
inline constexpr int kWinUiFontSizeMaxPt = 24;

inline int ClampWinUiFontSizePt(int pt) noexcept {
    if (pt <= 0) return 0;
    if (pt < kWinUiFontSizeMinPt) return kWinUiFontSizeMinPt;
    if (pt > kWinUiFontSizeMaxPt) return kWinUiFontSizeMaxPt;
    return pt;
}

// Unicode writing-system / character-region taxonomy used to detect coverage gaps between
// source font groups / major global writing systems and replacement target fonts, filter companion
// fallback font pickers, and drive runtime DirectWrite / GDI / Uniscribe / Titlebar fallback resolution.
enum class FontUnicodeRegion : uint16_t {
    LatinBasic    = 0,  // Basic Latin (English A-Z, a-z, 0-9)
    LatinExtended = 1,  // Extended Latin (European accents: ÀÉÜÑßçøłş)
    Vietnamese    = 2,  // Vietnamese Latin Extended Additional (ĂĐƠƯệộữ)
    Greek         = 3,  // Greek & Coptic (ΑΒΓΔαβγδΩ)
    Cyrillic      = 4,  // Cyrillic (АБВГДабвгдЯ)
    Hebrew        = 5,  // Hebrew (אבגדהוזח)
    Arabic        = 6,  // Arabic (ابتثجحخد)
    Thai          = 7,  // Thai (กขคงจฉชซ)
    Devanagari    = 8,  // Devanagari (अआइईकखगघ)
    Hangul        = 9,  // Korean Hangul (가나다라마바사한글)
    JapaneseKana  = 10, // Japanese Hiragana & Katakana (あいうえおアイウエオ)
    CjkKanjiJp    = 11, // Japanese Kanji (Shinjitai / Kokuji: 込働駅桜広読売払円)
    CjkHanziSc    = 12, // Simplified Chinese Hanzi (这说为们国发时欢体书)
    CjkHanjaTc    = 13, // Traditional Chinese / Korean Hanja (國學漢語體龍書長門電)
    SymbolsPunct  = 14, // General Punctuation, Currency, Arrows & Math Symbols (—…•→←±×÷€£¥)
    Count         = 15
};

inline constexpr size_t kFontUnicodeRegionCount = static_cast<size_t>(FontUnicodeRegion::Count);
using FontUnicodeRegionMask = uint32_t;

inline constexpr FontUnicodeRegionMask FontRegionBit(FontUnicodeRegion r) noexcept {
    return (static_cast<size_t>(r) < kFontUnicodeRegionCount)
        ? (FontUnicodeRegionMask{ 1u } << static_cast<uint32_t>(r))
        : 0u;
}

// Major global & C/J/K character regions checked for Windows UI System Fonts (Tier 2) and Common Style Fonts (Tier 3).
inline constexpr FontUnicodeRegionMask GetMajorFontUnicodeRegionsMask() noexcept {
    return FontRegionBit(FontUnicodeRegion::LatinBasic) |
           FontRegionBit(FontUnicodeRegion::LatinExtended) |
           FontRegionBit(FontUnicodeRegion::Hangul) |
           FontRegionBit(FontUnicodeRegion::JapaneseKana) |
           FontRegionBit(FontUnicodeRegion::CjkKanjiJp) |
           FontRegionBit(FontUnicodeRegion::CjkHanziSc) |
           FontRegionBit(FontUnicodeRegion::CjkHanjaTc) |
           FontRegionBit(FontUnicodeRegion::SymbolsPunct);
}

struct FontUnicodeCodepointRange {
    uint32_t first = 0;
    uint32_t last  = 0;
};

struct FontRegionFallback {
    FontUnicodeRegion region = FontUnicodeRegion::LatinBasic;
    std::wstring      font; // Installed companion fallback font for this missing region (empty = unset)

    bool operator==(const FontRegionFallback& o) const noexcept {
        return region == o.region && font == o.font;
    }
};

// Reusable per-slot fallback policy shared by Windows UI System Font components (Tier 2)
// and Common Style representative fonts (Tier 3).
struct FontSlotFallbackPolicy {
    bool                            fallbackToSystemDefault = true; // Default ON: render unassigned/unsupported regions via system UI default font
    std::vector<FontRegionFallback> regionFallbacks;

    std::wstring GetRegionFallbackFont(FontUnicodeRegion r) const {
        for (const auto& rf : regionFallbacks) {
            if (rf.region == r) return rf.font;
        }
        return {};
    }

    void SetRegionFallbackFont(FontUnicodeRegion r, const std::wstring& fontName) {
        for (auto it = regionFallbacks.begin(); it != regionFallbacks.end(); ++it) {
            if (it->region == r) {
                if (fontName.empty()) {
                    regionFallbacks.erase(it);
                } else {
                    it->font = fontName;
                }
                return;
            }
        }
        if (!fontName.empty()) {
            regionFallbacks.push_back(FontRegionFallback{ r, fontName });
        }
    }

    void ClearRegionFallbackFont(FontUnicodeRegion r) {
        SetRegionFallbackFont(r, L"");
    }

    bool operator==(const FontSlotFallbackPolicy& o) const noexcept {
        return fallbackToSystemDefault == o.fallbackToSystemDefault &&
               regionFallbacks == o.regionFallbacks;
    }
};

struct WinUiSystemFontSettings {
    bool                   enabled = false; // Separate enable checkbox for Windows UI System Font Replacement
    std::wstring           fonts[kWinUiFontComponentCount];
    int                    fontSizesPt[kWinUiFontComponentCount]{}; // 0 = OS default size, otherwise 6..24 pt
    FontSlotFallbackPolicy fallbacks[kWinUiFontComponentCount];

    std::wstring& At(WinUiFontComponent c) noexcept {
        return fonts[static_cast<size_t>(c)];
    }
    const std::wstring& At(WinUiFontComponent c) const noexcept {
        return fonts[static_cast<size_t>(c)];
    }
    int& SizePtAt(WinUiFontComponent c) noexcept {
        return fontSizesPt[static_cast<size_t>(c)];
    }
    int SizePtAt(WinUiFontComponent c) const noexcept {
        return fontSizesPt[static_cast<size_t>(c)];
    }
    FontSlotFallbackPolicy& FallbackAt(WinUiFontComponent c) noexcept {
        return fallbacks[static_cast<size_t>(c)];
    }
    const FontSlotFallbackPolicy& FallbackAt(WinUiFontComponent c) const noexcept {
        return fallbacks[static_cast<size_t>(c)];
    }
    bool HasAnyConfigured() const noexcept {
        for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
            if (!fonts[i].empty() || fontSizesPt[i] > 0) return true;
        }
        return false;
    }
    bool HasAnyConfiguredSize() const noexcept {
        for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
            if (fontSizesPt[i] > 0) return true;
        }
        return false;
    }
    bool operator==(const WinUiSystemFontSettings& o) const noexcept {
        if (enabled != o.enabled) return false;
        for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
            if (fonts[i] != o.fonts[i] ||
                ClampWinUiFontSizePt(fontSizesPt[i]) != ClampWinUiFontSizePt(o.fontSizesPt[i]) ||
                !(fallbacks[i] == o.fallbacks[i])) {
                return false;
            }
        }
        return true;
    }
};

struct FontSubstitutionRule {
    std::vector<std::wstring>       sources; // 0..N source font names (case-insensitive; may include uninstalled names)
    std::wstring                    target;  // 0 or 1 target font name (empty or not installed -> rule inactive, system default)
    bool                            fallbackToSystemDefault = true; // Default ON: render regions absent from sources (or unmapped missing regions) via system default font
    std::vector<FontRegionFallback> regionFallbacks; // Optional companion fallback fonts paired with regions present in sources but missing in target

    std::wstring GetRegionFallbackFont(FontUnicodeRegion r) const {
        for (const auto& rf : regionFallbacks) {
            if (rf.region == r) return rf.font;
        }
        return {};
    }

    void SetRegionFallbackFont(FontUnicodeRegion r, const std::wstring& fontName) {
        for (auto it = regionFallbacks.begin(); it != regionFallbacks.end(); ++it) {
            if (it->region == r) {
                if (fontName.empty()) {
                    regionFallbacks.erase(it);
                } else {
                    it->font = fontName;
                }
                return;
            }
        }
        if (!fontName.empty()) {
            regionFallbacks.push_back(FontRegionFallback{ r, fontName });
        }
    }

    void ClearRegionFallbackFont(FontUnicodeRegion r) {
        SetRegionFallbackFont(r, L"");
    }

    bool operator==(const FontSubstitutionRule& o) const noexcept {
        return sources == o.sources &&
               target == o.target &&
               fallbackToSystemDefault == o.fallbackToSystemDefault &&
               regionFallbacks == o.regionFallbacks;
    }
};

// Runtime fallback policy returned to DirectWrite, GDI, Uniscribe, and Titlebar hooks
// when a font substitution rule is active for a source or substituted target family.
struct RuntimeFontSubPolicy {
    bool         hasPolicy = false;
    bool         fromCustomRule = false;
    size_t       ruleIndex = 0;
    std::wstring targetFont;
    std::wstring originalRequestedFont; // Canonical (or trimmed) pre-substitution font face requested by the caller
    bool         fallbackToSystemDefault = true;
    FontUnicodeRegionMask sourceUnionMask = 0u;
    FontUnicodeRegionMask targetMask = 0u;
    std::wstring regionFallbackFont[kFontUnicodeRegionCount];
    std::vector<std::wstring> originalInstalledSources;

    bool HasAnyRegionFallback() const noexcept {
        for (size_t i = 0; i < kFontUnicodeRegionCount; ++i) {
            if (!regionFallbackFont[i].empty()) return true;
        }
        return false;
    }

    bool HasAnyOriginalSource() const noexcept {
        return !originalInstalledSources.empty();
    }
};

struct FontSubstitutionSettings {
    bool                    enabled            = false; // Effective overall active flag (automatically synced to HasAnyCategoryEnabled() in UI)
    bool                    rulesEnabled       = true;  // 1st priority (highest): Font Group Replacement Rules enable toggle (default true for legacy struct compat)
    WinUiSystemFontSettings winUi{};                    // 2nd priority: Windows UI System Font Replacement
    bool                    commonStyleEnabled = false; // 3rd priority: Common Style (Sans-serif / Serif / Fixed-width)
    std::wstring            sansSerifFont;              // Representative Sans-serif font (empty or not installed -> system default)
    std::wstring            serifFont;                  // Representative Serif font (empty or not installed -> system default)
    std::wstring            fixedWidthFont;             // Representative Fixed-width font (empty or not installed -> system default)
    FontSlotFallbackPolicy  sansFallback{};             // Per-slot fallback & missing major-region companion fonts for Sans-serif
    FontSlotFallbackPolicy  serifFallback{};            // Per-slot fallback & missing major-region companion fonts for Serif
    FontSlotFallbackPolicy  fixedFallback{};            // Per-slot fallback & missing major-region companion fonts for Fixed-width
    std::vector<FontSubstitutionRule> rules;            // 1st priority (highest): Custom Font Group Replacement Rules

    bool IsRulesEffective() const noexcept { return enabled && rulesEnabled; }
    bool IsWinUiEffective() const noexcept { return enabled && winUi.enabled; }
    bool IsCommonStyleEffective() const noexcept { return enabled && commonStyleEnabled; }
    bool HasAnyCategoryEnabled() const noexcept { return rulesEnabled || winUi.enabled || commonStyleEnabled; }

    FontSlotFallbackPolicy& CommonFallbackAt(int idx) noexcept {
        return (idx == 0) ? sansFallback : ((idx == 1) ? serifFallback : fixedFallback);
    }
    const FontSlotFallbackPolicy& CommonFallbackAt(int idx) const noexcept {
        return (idx == 0) ? sansFallback : ((idx == 1) ? serifFallback : fixedFallback);
    }

    bool operator==(const FontSubstitutionSettings& o) const noexcept {
        return enabled == o.enabled &&
               rulesEnabled == o.rulesEnabled &&
               winUi == o.winUi &&
               commonStyleEnabled == o.commonStyleEnabled &&
               sansSerifFont == o.sansSerifFont &&
               serifFont == o.serifFont &&
               fixedWidthFont == o.fixedWidthFont &&
               sansFallback == o.sansFallback &&
               serifFallback == o.serifFallback &&
               fixedFallback == o.fixedFallback &&
               rules == o.rules;
    }
};

// Circular substitution detection (self-loop, cross-rule cycles, entry into cycle, region fallback cycles, acyclic chain notices).
enum class FontSubOwnerTier : uint8_t {
    CustomRule     = 0,
    WinUiComponent = 1,
    CommonStyle    = 2,
};

enum class FontSubCycleKind : uint8_t {
    None = 0,
    SelfCycle,           // Rule #i maps source A -> target A (same family / bilingual alias) -> blocked at runtime
    RuleCycle,           // Rule #i's target participates in a cross-rule loop (e.g. A -> B -> A) -> blocked at runtime
    LeadsIntoCycle,      // Rule/slot's target enters a downstream cycle (e.g. X -> A -> B -> A) -> blocked at runtime
    RegionFallbackSelf,   // Missing-region fallback equals this rule/slot's own target font -> blocked at runtime
    RegionFallbackSource, // Region fallback equals one of this rule's own source fonts -> blocked at runtime
    RegionFallbackCycle,  // Missing-region fallback enters a cycle or loops back via another rule/tier -> blocked at runtime
    ChainedTargetNotice, // Acyclic cross-rule chain (Rule #i target is a source in Rule #j: A -> B -> C) -> notice only
    CrossTierCycle,      // Cross-tier or cross-style cycle (e.g. WinUI <-> Rule, CommonStyle <-> Rule, Sans <-> Serif) -> blocked at runtime
};

struct FontSubCycleIssue {
    FontSubCycleKind    kind = FontSubCycleKind::None;
    FontSubOwnerTier    ownerTier = FontSubOwnerTier::CustomRule;
    bool                blocksAtRuntime = false; // true = offending target/fallback ignored at runtime to prevent infinite loop
    size_t              ruleIndex = 0;           // 0-based index into settings.rules (for CustomRule)
    WinUiFontComponent  winUiComponent = WinUiFontComponent::SystemUi; // for WinUiComponent
    int                 commonStyleIndex = 0;    // 0=Sans, 1=Serif, 2=Fixed (for CommonStyle)
    bool                isRegionFallback = false;
    FontUnicodeRegion   region = FontUnicodeRegion::LatinBasic;
    std::wstring        offendingFont;           // Target font or region fallback font triggering the warning
    std::wstring        cycleChainText;          // Human-readable chain, e.g. L"Arial → Segoe UI → Arial"
    std::vector<size_t> involvedRuleIndices;     // 0-based indices of all Custom Rules involved
};

struct FontSubCycleReport {
    std::vector<FontSubCycleIssue>         issues;
    std::vector<bool>                      ruleTargetBlocked;    // Indexed by ruleIndex; true iff rule's target is blocked due to a cycle
    std::vector<std::vector<std::wstring>> ruleBlockedSources;   // Indexed by ruleIndex; exact source font names where a cycle begins
    bool                                   winUiSlotBlocked[kWinUiFontComponentCount]{}; // true iff WinUI component slot target is blocked
    bool                                   commonSlotBlocked[3]{}; // 0=Sans, 1=Serif, 2=Fixed; true iff Common Style slot target is blocked

    bool HasAnyBlockingCycle() const noexcept {
        for (const auto& iss : issues) {
            if (iss.blocksAtRuntime) return true;
        }
        return false;
    }
    bool HasBlockingCycleInTier(FontSubOwnerTier tier) const noexcept {
        for (const auto& iss : issues) {
            if (iss.blocksAtRuntime && iss.ownerTier == tier) return true;
        }
        return false;
    }
    bool HasAnyIssue() const noexcept {
        return !issues.empty();
    }
    bool IsRuleTargetBlocked(size_t ruleIdx) const noexcept {
        return ruleIdx < ruleTargetBlocked.size() && ruleTargetBlocked[ruleIdx];
    }
    bool IsRuleSourceBlocked(size_t ruleIdx, const std::wstring& srcFont) const;
    bool IsWinUiSlotBlocked(WinUiFontComponent comp) const noexcept {
        const size_t idx = static_cast<size_t>(comp);
        return idx < kWinUiFontComponentCount && winUiSlotBlocked[idx];
    }
    bool IsCommonSlotBlocked(int commonIdx) const noexcept {
        return commonIdx >= 0 && commonIdx < 3 && commonSlotBlocked[commonIdx];
    }
    bool IsRegionFallbackBlocked(size_t ruleIdx, FontUnicodeRegion region) const noexcept {
        for (const auto& iss : issues) {
            if (iss.blocksAtRuntime && iss.ownerTier == FontSubOwnerTier::CustomRule &&
                iss.isRegionFallback && iss.ruleIndex == ruleIdx && iss.region == region) {
                return true;
            }
        }
        return false;
    }
    bool IsWinUiRegionFallbackBlocked(WinUiFontComponent comp, FontUnicodeRegion region) const noexcept {
        for (const auto& iss : issues) {
            if (iss.blocksAtRuntime && iss.ownerTier == FontSubOwnerTier::WinUiComponent &&
                iss.isRegionFallback && iss.winUiComponent == comp && iss.region == region) {
                return true;
            }
        }
        return false;
    }
    bool IsCommonRegionFallbackBlocked(int commonIdx, FontUnicodeRegion region) const noexcept {
        for (const auto& iss : issues) {
            if (iss.blocksAtRuntime && iss.ownerTier == FontSubOwnerTier::CommonStyle &&
                iss.isRegionFallback && iss.commonStyleIndex == commonIdx && iss.region == region) {
                return true;
            }
        }
        return false;
    }
    std::vector<FontSubCycleIssue> IssuesForRule(size_t ruleIdx) const {
        std::vector<FontSubCycleIssue> out;
        for (const auto& iss : issues) {
            if (iss.ownerTier == FontSubOwnerTier::CustomRule && iss.ruleIndex == ruleIdx) out.push_back(iss);
        }
        return out;
    }
    std::vector<FontSubCycleIssue> IssuesForWinUiSlot(WinUiFontComponent comp) const {
        std::vector<FontSubCycleIssue> out;
        for (const auto& iss : issues) {
            if (iss.ownerTier == FontSubOwnerTier::WinUiComponent &&
                !iss.isRegionFallback && iss.winUiComponent == comp) {
                out.push_back(iss);
            }
        }
        return out;
    }
    std::vector<FontSubCycleIssue> IssuesForCommonSlot(int commonIdx) const {
        std::vector<FontSubCycleIssue> out;
        for (const auto& iss : issues) {
            if (iss.ownerTier == FontSubOwnerTier::CommonStyle &&
                !iss.isRegionFallback && iss.commonStyleIndex == commonIdx) {
                out.push_back(iss);
            }
        }
        return out;
    }
    std::vector<FontSubCycleIssue> IssuesForRegionFallback(size_t ruleIdx, FontUnicodeRegion region) const {
        std::vector<FontSubCycleIssue> out;
        for (const auto& iss : issues) {
            if (iss.ownerTier == FontSubOwnerTier::CustomRule &&
                iss.isRegionFallback && iss.ruleIndex == ruleIdx && iss.region == region) {
                out.push_back(iss);
            }
        }
        return out;
    }
    std::vector<FontSubCycleIssue> IssuesForWinUiRegionFallback(WinUiFontComponent comp, FontUnicodeRegion region) const {
        std::vector<FontSubCycleIssue> out;
        for (const auto& iss : issues) {
            if (iss.ownerTier == FontSubOwnerTier::WinUiComponent &&
                iss.isRegionFallback && iss.winUiComponent == comp && iss.region == region) {
                out.push_back(iss);
            }
        }
        return out;
    }
    std::vector<FontSubCycleIssue> IssuesForCommonRegionFallback(int commonIdx, FontUnicodeRegion region) const {
        std::vector<FontSubCycleIssue> out;
        for (const auto& iss : issues) {
            if (iss.ownerTier == FontSubOwnerTier::CommonStyle &&
                iss.isRegionFallback && iss.commonStyleIndex == commonIdx && iss.region == region) {
                out.push_back(iss);
            }
        }
        return out;
    }
};

// Priority conflict / adjustment reporting (Priority: 1. Custom Rules > 2. Windows UI System Fonts > 3. Common Styles)
enum class PriorityAdjustmentKind : uint8_t {
    None = 0,
    TargetRedirectedByCustomRule,    // Configured target font F is matched by Custom Rule #N -> redirected to T
    TargetClearedByCustomRule,       // Configured target font F is matched by Custom Rule #N (empty/uninstalled target) -> system default
    TargetBlockedByCycle,            // Configured font F hits a cyclic 1st-priority Custom Rule -> blocked to prevent infinite loop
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
    int                configuredSizePt = 0; // 0 = OS system default, otherwise 6..24 pt
    int                nativeSizePt     = 9; // Authentic pre-saeot OS default size in pt
    int                effectiveSizePt  = 9; // Final applied size in pt (configuredSizePt if > 0 else nativeSizePt)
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
    FontSubCycleReport       cycles;    // All detected circular references & cross-rule chain warnings
};

// Detailed per-font resolution trace used by `saeot_cli status --font "<name>"` and tests.
struct FontSubTraceResult {
    std::wstring          requestedFont;
    std::wstring          canonicalRequested;
    bool                  isInstalled = false;
    bool                  isExcluded = false;
    SaeotFontGenericStyle genericStyle = SaeotFontGenericStyle::None;
    FontUnicodeRegionMask coveredRegions = 0u;
    bool                  substituted = false;
    bool                  blockedByCycle = false;
    std::wstring          cycleChainText;
    int                   matchedTier = 0; // 0=none, 1=CustomRule, 2=WinUI, 3=CommonStyle
    size_t                matchedRuleIndex = 0;
    std::wstring          effectiveFont;
    RuntimeFontSubPolicy  policy;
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

// Queries authentic pre-saeot OS default font sizes (in typographic points, e.g. 9 pt) for each WinUiFontComponent.
void QueryNativeWinUiComponentFontSizesPt(int outNativeSizesPt[kWinUiFontComponentCount]);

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

// Unicode region key/label/sample helpers, cmap coverage analyzer & region-filtered autocomplete.
const wchar_t* FontUnicodeRegionToIniKey(FontUnicodeRegion r) noexcept;
const wchar_t* FontUnicodeRegionToCliKey(FontUnicodeRegion r) noexcept;
bool ParseFontUnicodeRegionKey(const std::wstring& raw, FontUnicodeRegion& outRegion) noexcept;
const wchar_t* GetFontUnicodeRegionSample(FontUnicodeRegion r) noexcept;
const char* GetFontUnicodeRegionI18nKey(FontUnicodeRegion r) noexcept;

// Classifies a Unicode codepoint into candidate FontUnicodeRegion(s) in priority order
// (returns 0 for control/format/unclassified chars, 1 for unambiguous scripts, or up to 3 for shared CJK ideographs).
size_t GetCandidateRegionsForCodepoint(
    uint32_t codepoint,
    const wchar_t* localeName,
    FontUnicodeRegion outRegions[3]) noexcept;

// Returns the Unicode codepoint ranges corresponding to a FontUnicodeRegion (for DirectWrite IDWriteFontFallbackBuilder).
std::vector<FontUnicodeCodepointRange> GetFontUnicodeRegionRanges(FontUnicodeRegion r);

// Queries live DirectWrite/GDI cmap region coverage for an installed font (0 if uninstalled).
FontUnicodeRegionMask GetInstalledFontUnicodeRegions(const std::wstring& fontName);

// GDI Standard font smoothing (FE_FONTSMOOTHINGSTANDARD, ClearType disabled) 'gasp' table compatibility
// for unhooked / excluded / sandboxed Win32 GDI windows.
enum class FontGdiStandardGaspSupport : uint8_t {
    Unknown = 0,          // Font uninstalled or unreadable
    Supported,            // OTF/CFF, or TrueType whose 'gasp' enables GASP_DOGRAY (0x0002) across UI sizes (12/15/18 ppem)
    MissingGaspTable,     // TrueType ('glyf') with no valid 'gasp' table -> unhooked GDI renders 1-bit monochrome at all sizes
    NoGrayscaleAtUiSizes, // TrueType ('glyf') whose 'gasp' disables GASP_DOGRAY (0x0002) in standard UI sizes (9-17px)
};

// Pure OpenType 'gasp' table evaluator for Windows GDI Standard smoothing at UI sizes (9pt @ 100%/125%/150% DPI).
FontGdiStandardGaspSupport EvaluateGaspTableForUiGdiStandard(
    bool hasGlyf,
    bool hasCff,
    const uint8_t* gaspBytes,
    size_t gaspSize) noexcept;

// Queries & caches GDI Standard smoothing 'gasp' support for an installed font (Unknown if uninstalled).
FontGdiStandardGaspSupport GetInstalledFontGdiStandardGaspSupport(const std::wstring& fontName);
// Queries effective Unicode coverage for a source font (live cmap if installed, canonical known mask if uninstalled).
FontUnicodeRegionMask GetEffectiveSourceFontUnicodeRegions(const std::wstring& fontName);
// Computes union of effective Unicode character regions supported by rule.sources.
FontUnicodeRegionMask ComputeRuleSourceUnionRegions(const FontSubstitutionRule& rule);
// Computes regions covered by rule.sources that rule.target cannot cover (0 if target is empty/uninstalled or covers all).
FontUnicodeRegionMask ComputeRuleMissingRegions(const FontSubstitutionRule& rule);
// Computes major character regions (Latin, Extended Latin, C/J/K, Symbols) that an installed font cannot cover (0 if empty/uninstalled).
FontUnicodeRegionMask ComputeMajorMissingRegionsForFont(const std::wstring& fontName);

bool DoesInstalledFontCoverRegion(const std::wstring& fontName, FontUnicodeRegion region);
std::vector<std::wstring> EnumerateInstalledSystemFontsForRegion(FontUnicodeRegion region, bool forceRefresh = false);
std::vector<std::wstring> SearchInstalledSystemFontsForRegion(
    FontUnicodeRegion region,
    const std::wstring& query,
    size_t maxResults = 0);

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

// Analyzes all circular substitution references (self-cycles, cross-rule cycles, entries into cycles,
// region fallback cycles) and non-cyclic cross-rule chains across Custom Rules.
FontSubCycleReport AnalyzeFontSubstitutionCycles(const FontSubstitutionSettings& settings);

// Traces exact runtime resolution, tier, policy, cycle-block status & cmap regions for a single font name.
FontSubTraceResult TraceFontSubstitutionFromSettings(
    const FontSubstitutionSettings& settings,
    const std::wstring& requestedFont,
    uint8_t gdiPitchAndFamily = 0);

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

// Returns true when a GDI/GDI+/DWrite LOGFONT with lfWidth != 0 should have its lfWidth normalized
// to 0 while font substitution is active (covers already-substituted target fonts, companion fallback
// fonts, empty face names, and Windows legacy/kernel FontSubstitutes aliases).
bool ShouldSanitizeLogFontWidthForRuntimeSub(
    const wchar_t* faceName,
    LONG currentGeneration) noexcept;

bool ResolveRuntimeFontSubstitution(
    const wchar_t* requestedFont,
    uint8_t gdiPitchAndFamily,
    LONG currentGeneration,
    std::wstring& outTargetFont);

bool ResolveRuntimeFontSubstitutionWithPolicy(
    const wchar_t* requestedFont,
    uint8_t gdiPitchAndFamily,
    LONG currentGeneration,
    RuntimeFontSubPolicy& outPolicy);

// Looks up an active runtime substitution policy by either a source family name OR a substituted target family name
// (used by DirectWrite IDWriteFontFallback::MapCharacters where baseFamilyName may already be the substituted target).
bool LookupRuntimeFontSubPolicyForBaseFamily(
    const wchar_t* baseFamilyName,
    LONG currentGeneration,
    RuntimeFontSubPolicy& outPolicy);

bool ResolveRuntimeWinUiComponentFont(
    WinUiFontComponent component,
    const wchar_t* originalOsFont,
    LONG currentGeneration,
    std::wstring& outTargetFont);

bool ResolveRuntimeWinUiComponentFontWithPolicy(
    WinUiFontComponent component,
    const wchar_t* originalOsFont,
    LONG currentGeneration,
    RuntimeFontSubPolicy& outPolicy);

// Resolves the effective typographic point size for a Windows UI component from settings,
// inheriting SystemUi's configured size when the individual component is left at Auto (0).
int ResolveEffectiveWinUiComponentFontSizePt(
    const FontSubstitutionSettings& settings,
    WinUiFontComponent component) noexcept;

// Returns the active configured Windows UI component font size override in points (6..24), or 0 if system default
// (inherits SystemUi size when individual component is left at Auto).
int ResolveRuntimeWinUiComponentFontSizePt(
    WinUiFontComponent component,
    LONG currentGeneration) noexcept;

// Returns ONLY the explicitly configured font size for a Windows UI component (does NOT inherit SystemUi).
int ResolveRuntimeWinUiComponentExplicitFontSizePt(
    WinUiFontComponent component,
    LONG currentGeneration) noexcept;

// Returns the authentic native OS font size (in pt, typically 9) cached for a Windows UI component.
int ResolveRuntimeWinUiComponentNativeSizePt(
    WinUiFontComponent component,
    LONG currentGeneration) noexcept;

// Returns the DirectWrite font-size multiplier (configuredPt / nativePt, clamped to [0.60, 2.50])
// for a Windows UI system font face (e.g. "Segoe UI Variable Text", "Segoe UI", "Malgun Gothic"),
// or 1.0f if no Windows UI size override applies to that face.
float ResolveRuntimeWinUiFontSizeScaleForFace(
    const wchar_t* faceName,
    LONG currentGeneration) noexcept;

} // namespace saeot
