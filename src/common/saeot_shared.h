#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdint>
#include <cstddef>

#include "saeot_version.h"

namespace saeot {

constexpr uint32_t kSharedMagic = 0x5341454Fu; // "SAEO"
constexpr uint32_t kSharedVersion = 2u;

constexpr wchar_t kSharedMemGlobalName[] = L"Global\\SaeotSharedControl_v2";
constexpr wchar_t kSharedMemLocalName[]  = L"Local\\SaeotSharedControl_v2";
constexpr wchar_t kServiceName[]         = L"SaeotService";
constexpr wchar_t kServiceDisplayName[]  = L"saeot (새옷) macOS Font Rendering Engine";
constexpr wchar_t kTrayWindowClass[]     = L"SaeotTrayControllerClass";
constexpr wchar_t kDataDirSubpath[]      = L"saeot";
constexpr int     kAppVersionMajor       = SAEOT_VER_MAJOR;
constexpr int     kAppVersionMinor       = SAEOT_VER_MINOR;
constexpr int     kAppVersionPatch       = SAEOT_VER_PATCH;
constexpr wchar_t kAppVersionW[]         = SAEOT_FULL_VERSION_W;
constexpr wchar_t kAppBuildChannelW[]    = SAEOT_BUILD_CHANNEL_W;
constexpr bool    kAppIsBetaBuild        = (SAEOT_IS_BETA_BUILD != 0);

enum SaeotRenderMode : uint32_t {
    kRenderModeMacOSGrayscale     = 0, // Modern macOS (Mojave..Sequoia): Pure Grayscale (Zero ClearType, OLED/HiDPI optimal)
    kRenderModeMacOSClassicLCD    = 1, // Subpixel LCD (RGB stripe order, FreeType LCD filter)
    kRenderModeWindowsNative      = 2, // Complete passthrough to Windows native rendering
    kRenderModeMacOSClassicLCDBGR = 3, // Subpixel LCD (BGR stripe order, for BGR panels)
    kRenderModeAliasedMono        = 4  // Crisp 1-bit pixel rendering (No antialiasing / Aliased)
};

enum SaeotHintingMode : uint32_t {
    kHintingNone   = 0, // Unhinted (macOS CoreGraphics standard, preserves true curves & spacing)
    kHintingLight  = 1, // Light vertical-only auto-hinting (crisp horizontal stems on 100% FHD)
    kHintingNormal = 2  // Full grid-fitting hinting (sharpest pixel alignment)
};

enum SaeotLcdFilterMode : uint32_t {
    kLcdFilterLight   = 0, // Soft Light LCD filter (macOS Classic, minimal color fringing)
    kLcdFilterDefault = 1, // Standard balanced 5-tap LCD filter
    kLcdFilterNone    = 2  // Raw unfiltered subpixels (maximum sharpness)
};

inline bool IsLcdRenderMode(uint32_t renderMode) noexcept {
    return renderMode == kRenderModeMacOSClassicLCD || renderMode == kRenderModeMacOSClassicLCDBGR;
}

enum SaeotPreset : uint32_t {
    kPresetMacOSSequoia          = 0, // Balanced macOS Sequoia look
    kPresetMacOSLight            = 1, // Lighter stem darkening for 4K / HiDPI displays
    kPresetMacOSStrong           = 2, // Stronger stem darkening for 1080p 100% displays
    kPresetMacOSClassic          = 3, // Classic macOS FreeType Light LCD
    kPresetCustom                = 4,
    kPresetMacOSClassicGrayscale = 5  // Default: Classic (Light LCD) tuning with pure Grayscale pixel mode
};
constexpr SaeotPreset kDefaultPreset = kPresetMacOSClassicGrayscale;

// Controls how unhooked CIG-protected Chromium/Edge browsers are boosted toward Firefox FreeType parity:
//  - Off (default): Balanced Avalon.Graphics + pure unhinted 'gasp' mirrors with no extra Chromium boost.
//  - HanjaOnly: Balanced Avalon.Graphics (keeps Hangul/Kana/Latin/Dark Mode untouched) +
//    per-glyph Hanja (CJK Ideograph) optical stem darkening inside mirrored TrueType fonts.
//  - All: Global Avalon.Graphics / CreateRenderingParams gamma & contrast boost across all characters.
enum SaeotChromiumBoostMode : uint32_t {
    kChromiumBoostOff       = 0,
    kChromiumBoostHanjaOnly = 1,
    kChromiumBoostAll       = 2
};

// Controls how NFD (decomposed non-English strings such as macOS Hangul Jamo / Kana Dakuten /
// Latin combining marks) are transparently rendered as NFC without mutating underlying text/paths:
//  - Off (0): Native Windows rendering (no NFD->NFC composition).
//  - NfcOnly (1): Compose NFD -> NFC cleanly at shaping/rendering time with no visual indicator.
//  - NfcDotted (2, default): Compose NFD -> NFC + draw configurable micro-dotted indicator on NFD-origin glyphs.
enum SaeotNfdRenderMode : uint32_t {
    kNfdRenderOff       = 0,
    kNfdRenderNfcOnly   = 1,
    kNfdRenderNfcDotted = 2
};

// Micro-dotted NFD origin indicator shape style:
//  - Line (0, default): Dotted horizontal or vertical line positioned within the character box.
//  - Box  (1): Dotted 4-sided frame surrounding the NFD-origin character box.
enum SaeotNfdIndicatorStyle : uint32_t {
    kNfdIndicatorLine = 0,
    kNfdIndicatorBox  = 1
};

// Line orientation when SaeotNfdIndicatorStyle == kNfdIndicatorLine:
//  - Horizontal (0, default): Horizontal dotted line positioned from character top (0%) to bottom (100%).
//  - Vertical   (1): Vertical dotted line positioned from character left (0%) to right (100%).
enum SaeotNfdLineOrientation : uint32_t {
    kNfdLineHorizontal = 0,
    kNfdLineVertical   = 1
};

struct SaeotNfdIndicatorConfig {
    SaeotNfdIndicatorStyle  style        = kNfdIndicatorLine;
    SaeotNfdLineOrientation orientation  = kNfdLineHorizontal;
    uint8_t                 horzPosPct   = 100u; // 0 = character top .. 100 = character bottom
    uint8_t                 vertPosPct   = 0u;   // 0 = character left .. 100 = character right
    uint8_t                 dotSizePx    = 1u;   // 1 .. 6 physical pixels per dot
    uint8_t                 alpha        = 180u; // 0 .. 255 indicator opacity
    bool                    inheritAlpha = true; // true = multiply by text/brush alpha; false = fixed alpha

    bool operator==(const SaeotNfdIndicatorConfig& o) const noexcept {
        return style == o.style &&
               orientation == o.orientation &&
               horzPosPct == o.horzPosPct &&
               vertPosPct == o.vertPosPct &&
               dotSizePx == o.dotSizePx &&
               alpha == o.alpha &&
               inheritAlpha == o.inheritAlpha;
    }
    bool operator!=(const SaeotNfdIndicatorConfig& o) const noexcept { return !(*this == o); }
};

inline SaeotNfdIndicatorConfig ClampNfdIndicatorConfig(SaeotNfdIndicatorConfig cfg) noexcept {
    if (cfg.style > kNfdIndicatorBox) cfg.style = kNfdIndicatorLine;
    if (cfg.orientation > kNfdLineVertical) cfg.orientation = kNfdLineHorizontal;
    if (cfg.horzPosPct > 100u) cfg.horzPosPct = 100u;
    if (cfg.vertPosPct > 100u) cfg.vertPosPct = 100u;
    if (cfg.dotSizePx < 1u) cfg.dotSizePx = 1u;
    if (cfg.dotSizePx > 6u) cfg.dotSizePx = 6u;
    return cfg;
}

inline LONG PackNfdIndicatorConfig(const SaeotNfdIndicatorConfig& raw) noexcept {
    const SaeotNfdIndicatorConfig c = ClampNfdIndicatorConfig(raw);
    const uint32_t bits =
        (static_cast<uint32_t>(c.style & 1u) << 0u) |
        (static_cast<uint32_t>(c.orientation & 1u) << 1u) |
        (static_cast<uint32_t>(c.horzPosPct & 0x7Fu) << 2u) |
        (static_cast<uint32_t>(c.vertPosPct & 0x7Fu) << 9u) |
        (static_cast<uint32_t>(c.dotSizePx & 0x7u) << 16u) |
        (static_cast<uint32_t>(c.alpha & 0xFFu) << 19u) |
        (static_cast<uint32_t>(c.inheritAlpha ? 1u : 0u) << 27u) |
        (1u << 28u); // valid bit so zero-initialized shared memory cleanly yields factory defaults
    return static_cast<LONG>(bits);
}

inline SaeotNfdIndicatorConfig UnpackNfdIndicatorConfig(LONG packed) noexcept {
    const uint32_t bits = static_cast<uint32_t>(packed);
    if ((bits & (1u << 28u)) == 0u) {
        return SaeotNfdIndicatorConfig{};
    }
    SaeotNfdIndicatorConfig c{};
    c.style        = static_cast<SaeotNfdIndicatorStyle>((bits >> 0u) & 1u);
    c.orientation  = static_cast<SaeotNfdLineOrientation>((bits >> 1u) & 1u);
    c.horzPosPct   = static_cast<uint8_t>((bits >> 2u) & 0x7Fu);
    c.vertPosPct   = static_cast<uint8_t>((bits >> 9u) & 0x7Fu);
    c.dotSizePx    = static_cast<uint8_t>((bits >> 16u) & 0x7u);
    c.alpha        = static_cast<uint8_t>((bits >> 19u) & 0xFFu);
    c.inheritAlpha = (((bits >> 27u) & 1u) != 0u);
    return ClampNfdIndicatorConfig(c);
}

// Controls clipboard NFD detection & NFC normalization inside saeot_tray.exe:
//  - Off (0): Disabled.
//  - Notify (1, default): Detect NFD on copy -> show tray notice + 1-click normalize (never touches CF_HDROP).
//  - Auto (2): Automatically normalize copied NFD plain text to NFC (never touches CF_HDROP).
enum SaeotClipboardNfdMode : uint32_t {
    kClipboardNfdOff    = 0,
    kClipboardNfdNotify = 1,
    kClipboardNfdAuto   = 2
};

// Update delivery channel:
//  - Release (default): Stable releases published from the master branch only (never pre-releases/beta).
//  - Beta: Latest revision across both release (stable) and beta (unstable/develop) builds.
enum SaeotUpdateChannel : uint32_t {
    kUpdateChannelRelease = 0,
    kUpdateChannelBeta    = 1
};

// Live runtime status of the macOS Keyboard Input WH_KEYBOARD_LL engine inside saeot_svc.exe.
enum SaeotMacInputRuntimeState : int32_t {
    kMacInputStateOff            = 0, // Both Special Chars and Subword Nav disabled
    kMacInputStateActive         = 1, // WH_KEYBOARD_LL installed and actively monitoring
    kMacInputStateSuspendedAc    = 2, // Temporarily paused while an active game / anti-cheat client runs
    kMacInputStateHookFailed     = 3, // SetWindowsHookExW failed (see macInputLastError)
    kMacInputStateServicePaused  = 4, // Enabled in config, waiting for saeot main engine to be ON
    kMacInputStateNonInteractive = 5  // Service running without interactive desktop (Session 0)
};

#pragma pack(push, 8)
struct SaeotConfig {
    uint32_t renderMode;             // SaeotRenderMode
    uint32_t preset;                 // SaeotPreset
    float    stemDarkeningStrength;  // 0.0 .. 1.5 (0.55 = macOS Medium)
    float    gamma;                  // 1.0 .. 2.6 (1.80 = macOS standard)
    float    darkTextContrast;       // 1.0 .. 2.2 (1.45 = dark-on-light core boost)
    float    lightTextContrast;      // 0.7 .. 1.6 (1.12 = light-on-dark dark mode tuning)
    float    lcdFilterStrength;      // 0.0 .. 1.0 (used only in Classic LCD mode)
    uint32_t subpixelPhases;         // 1, 2, 4, or 8 (4 = 1/4px fractional positioning)
    uint32_t hookGdi;                // 1 = enabled
    uint32_t hookDirectWrite;        // 1 = enabled
    uint32_t hookDirect2D;           // 1 = enabled
    uint32_t hookGdiPlus;            // 1 = enabled
    uint32_t forceDisableClearType;  // 1 = never allow ClearType
    uint32_t minPpem;                // Minimum pixel size to render with FreeType (default 5)
    uint32_t maxPpem;                // Maximum pixel size to render with FreeType (default 256)
    uint32_t enableColorEmoji;       // 1 = macOS-style full color emoji (COLRv1/COLRv0/sbix/CBDT)
    uint32_t enableTitlebarEmoji;    // 1 = macOS font + full-color emoji overlay on legacy Win32 title bars
    uint32_t hintingMode;            // SaeotHintingMode: 0=None(macOS), 1=Light(Vertical), 2=Normal(Grid-fit)
    uint32_t lcdFilterMode;          // SaeotLcdFilterMode: 0=Light, 1=Default, 2=None
    uint32_t ignoreEmbeddedBitmaps;  // 1 = Ignore EBDT/EBLC/bdat embedded bitmaps & render smooth outlines (recommended)
};

struct SaeotSharedControl {
    uint32_t         magic;
    uint32_t         version;
    volatile LONG    enabled;               // 1 = Active, 0 = Instant Windows Native Passthrough
    volatile LONG    emergencyKill;         // 1 = Emergency Kill Switch triggered
    volatile LONG    generation;            // Monotonic config revision for lock-free hot reload
    volatile LONG    servicePid;
    volatile LONG    trayPid;
    volatile LONG    activeHookedProcesses;
    volatile LONG64  totalGlyphsRendered;
    volatile LONG64  totalGdiCalls;
    volatile LONG64  totalDWriteCalls;
    volatile LONG64  totalFaultFallbacks;
    SaeotConfig    config;
    volatile LONG    serviceElevated;          // 1 = saeot_svc running with Administrator privileges
    volatile LONG    displayEpoch;             // Incremented on WM_DISPLAYCHANGE / DPI transitions to flush stale glyph caches
    volatile LONG    cigProtectedProcesses;    // Live count of CIG-protected Chromium/Edge renderers using Avalon.Graphics calibration
    volatile LONG    ebdtTotalFonts;           // Total installed system/user EBDT fonts detected
    volatile LONG    ebdtCachedMirrors;        // Verified EBDT-free mirror copies ready on disk
    volatile LONG64  totalEbdtMirrorRedirects; // Live count of Chromium/Edge DWriteFontProxy/FontDataService mirror selections
    // Cross-process diagnostic failure telemetry (detected in real time by Settings UI & CLI)
    volatile LONG64  totalDiagFailures;        // Total WARN/ERROR/FAULT diagnostic issues recorded
    volatile LONG    diagAlertEpoch;           // Monotonically incremented whenever a new issue is logged
    volatile LONG    diagAckEpoch;             // Last diagAlertEpoch acknowledged/dismissed by Settings UI
    volatile LONG    lastDiagPid;              // Target PID of the most recent compatibility/rendering issue
    volatile LONG    lastDiagErrorCode;        // Win32 / HRESULT / SEH exception code of most recent issue
    volatile LONG    lastDiagLevel;            // DiagLevel (2=WARN, 3=ERROR, 4=FAULT)
    volatile LONG    diagSeq;                  // Monotonic diagnostic sequence counter across all processes
    wchar_t          lastDiagProcess[64];      // Target executable basename (e.g. "app.exe")
    wchar_t          lastDiagEvent[48];        // Machine-readable event identifier (e.g. "loader_lock_timeout")
    wchar_t          lastDiagSummary[160];     // Concise human+AI-readable failure description
    volatile LONG    enableTraceLog;           // 0 = Errors-only (default, saeot_errors.jsonl), 1 = Full trace (saeot_diag.jsonl + saeot_errors.jsonl)
    volatile LONG    chromiumBoostMode;        // SaeotChromiumBoostMode: 0=Off (default), 1=HanjaOnly, 2=All
    // Live macOS Keyboard Input hook runtime diagnostics (safely appended after v2 fields inside 4KB mapping)
    volatile LONG    macInputState;            // SaeotMacInputRuntimeState
    volatile LONG    macInputLastError;        // Last Win32 error from SetWindowsHookExW(WH_KEYBOARD_LL)
    wchar_t          macInputBlocker[64];      // Process name pausing macOS input when macInputState == kMacInputStateSuspendedAc
    // Auto-promote DPI-Unaware legacy GDI apps/installers to UNAWARE_GDISCALED (0 = enabled [default], 1 = disabled)
    volatile LONG    disableAutoGdiScaling;
    // NFD-to-NFC transparent rendering mode stored as (mode + 1)
    //   0 -> default (kNfdRenderNfcDotted), 1 -> Off, 2 -> NfcOnly, 3 -> NfcDotted.
    volatile LONG    nfdRenderModeEncoded;
    // Atomic 29-bit packed NFD micro-dotted indicator styling (style, orientation, horz/vert pos,
    // dot pixel size, alpha, inheritAlpha). Zero-initialized -> factory defaults via valid bit 28.
    volatile LONG    nfdIndicatorPacked;
    volatile LONG    reservedNfdTail;
};
#pragma pack(pop)

static_assert(sizeof(SaeotConfig) == 80, "SaeotConfig must have fixed ABI size across x86 and x64");
static_assert(offsetof(SaeotSharedControl, config) == 64, "SaeotSharedControl ABI layout must match across x86 and x64");
static_assert(offsetof(SaeotSharedControl, totalDiagFailures) == 176, "SaeotSharedControl diag telemetry offset must match across x86 and x64");
static_assert(offsetof(SaeotSharedControl, enableTraceLog) == 752, "SaeotSharedControl trace-log flag appended safely after v2 fields");
static_assert(offsetof(SaeotSharedControl, chromiumBoostMode) == 756, "SaeotSharedControl chromiumBoostMode occupies former padding slot safely");
static_assert(offsetof(SaeotSharedControl, macInputState) == 760, "SaeotSharedControl macInputState offset must match across x86/x64/arm64");
static_assert(offsetof(SaeotSharedControl, disableAutoGdiScaling) == 896, "SaeotSharedControl disableAutoGdiScaling offset must match across x86/x64/arm64");
static_assert(offsetof(SaeotSharedControl, nfdRenderModeEncoded) == 900, "SaeotSharedControl nfdRenderModeEncoded offset must match");
static_assert(offsetof(SaeotSharedControl, nfdIndicatorPacked) == 904, "SaeotSharedControl nfdIndicatorPacked offset must match across x86/x64/arm64");
static_assert(sizeof(SaeotSharedControl) == 912, "SaeotSharedControl total ABI size must match across x86, x64, and arm64");

// Unified macOS-calibrated DirectWrite / Chromium Skia contrast & ClearType level formulas.
// 1. Hooked DirectWrite/D2D/Skia apps (Firefox, Electron, WPF, WinUI3) already receive FreeType
//    FT_Outline_EmboldenXY optical stem darkening, so RenderingParams keep cfg.gamma and bounded
//    contrast [0..1] (grayscale [0..4]).
// 2. Unhooked CIG-protected Chromium/Edge/Brave/Vivaldi/Opera/Whale/WebView2 renderers cannot load
//    unsigned hook DLLs. Depending on SaeotChromiumBoostMode:
//      - kChromiumBoostOff (default): Balanced Avalon.Graphics + pure unhinted 'gasp' mirrors only.
//      - kChromiumBoostHanjaOnly: Balanced Avalon.Graphics (Sequoia ~1.73) leaves Hangul,
//        Kana, Latin, and Dark Mode clean while per-glyph CJK Ideograph (Hanja) 'glyf' stem
//        darkening inside font mirrors brings dense ideographs up to Firefox clarity.
//      - kChromiumBoostAll: Global Avalon/CIG gamma (~1.26 Sequoia / ~1.04 Strong) & full Skia
//        contrast (>= 1.0) darkens all characters uniformly to match Firefox FreeType ink mass.
inline uint32_t ComputeHanjaBoostTier(
    const SaeotConfig& cfg,
    SaeotChromiumBoostMode boostMode = kChromiumBoostOff) noexcept
{
    if (boostMode != kChromiumBoostHanjaOnly ||
        cfg.renderMode == kRenderModeAliasedMono ||
        cfg.renderMode == kRenderModeWindowsNative ||
        cfg.stemDarkeningStrength <= 0.05f) {
        return 0u;
    }
    if (cfg.stemDarkeningStrength < 0.42f) return 1u; // Light  (+0.95% X / +0.60% Y)
    if (cfg.stemDarkeningStrength < 0.72f) return 2u; // Medium (+1.35% X / +0.85% Y)
    return 3u;                                        // Strong (+1.70% X / +1.10% Y)
}

inline float ComputeDirectWriteEnhancedContrast(const SaeotConfig& cfg) noexcept {
    float c = 0.50f + (cfg.darkTextContrast - 1.0f) * 0.65f + cfg.stemDarkeningStrength * 0.35f;
    return c < 0.0f ? 0.0f : (c > 1.0f ? 1.0f : c);
}

inline float ComputeDirectWriteGrayscaleContrast(const SaeotConfig& cfg) noexcept {
    float c = 0.85f + (cfg.darkTextContrast - 1.0f) * 0.85f + cfg.stemDarkeningStrength * 0.55f;
    return c < 0.0f ? 0.0f : (c > 4.0f ? 4.0f : c);
}

inline float ComputeAvalonGammaForConfig(
    const SaeotConfig& cfg,
    SaeotChromiumBoostMode boostMode = kChromiumBoostOff) noexcept
{
    const float weightBoost = cfg.stemDarkeningStrength * 0.65f + (cfg.darkTextContrast - 1.0f) * 0.35f;
    if (boostMode == kChromiumBoostAll) {
        float g = 1.70f - weightBoost * 0.86f + (cfg.gamma - 1.80f) * 0.10f;
        return g < 1.00f ? 1.00f : (g > 2.20f ? 2.20f : g);
    }
    float g = 1.94f - weightBoost * 0.40f + (cfg.gamma - 1.80f) * 0.15f;
    return g < 1.45f ? 1.45f : (g > 2.20f ? 2.20f : g);
}

inline float ComputeAvalonEnhancedContrastForConfig(
    const SaeotConfig& cfg,
    SaeotChromiumBoostMode boostMode = kChromiumBoostOff) noexcept
{
    if (boostMode == kChromiumBoostAll) {
        float c = 0.50f + (cfg.darkTextContrast - 1.0f) * 0.75f + cfg.stemDarkeningStrength * 0.70f;
        return c < 0.0f ? 0.0f : (c > 2.5f ? 2.5f : c);
    }
    float c = 0.45f + (cfg.darkTextContrast - 1.0f) * 0.65f + cfg.stemDarkeningStrength * 0.68f;
    return c < 0.0f ? 0.0f : (c > 2.0f ? 2.0f : c);
}

inline float ComputeAvalonGrayscaleContrastForConfig(
    const SaeotConfig& cfg,
    SaeotChromiumBoostMode boostMode = kChromiumBoostOff) noexcept
{
    if (boostMode == kChromiumBoostAll) {
        float c = 1.15f + (cfg.darkTextContrast - 1.0f) * 1.10f + cfg.stemDarkeningStrength * 1.15f;
        return c < 0.0f ? 0.0f : (c > 3.5f ? 3.5f : c);
    }
    float c = 0.85f + (cfg.darkTextContrast - 1.0f) * 0.85f + cfg.stemDarkeningStrength * 0.78f;
    return c < 0.0f ? 0.0f : (c > 3.0f ? 3.0f : c);
}

struct DirectWriteCalibrationParams {
    float gamma;
    float enhancedContrast;
    float grayscaleContrast;
};

// Resolves DirectWrite RenderingParams values for the current process so CIG Chromium browser
// processes forward Avalon-calibrated gamma/contrast to their unhooked CIG renderers instead of
// overriding CreateRenderingParams() with hooked-FreeType cfg.gamma (1.80 / 1.95).
inline DirectWriteCalibrationParams ComputeDirectWriteCalibrationForProcess(
    const SaeotConfig& cfg,
    bool isCigChromiumBrowser,
    SaeotChromiumBoostMode boostMode = kChromiumBoostOff) noexcept
{
    if (isCigChromiumBrowser) {
        return {
            ComputeAvalonGammaForConfig(cfg, boostMode),
            ComputeAvalonEnhancedContrastForConfig(cfg, boostMode),
            ComputeAvalonGrayscaleContrastForConfig(cfg, boostMode)
        };
    }
    return {
        cfg.gamma,
        ComputeDirectWriteEnhancedContrast(cfg),
        ComputeDirectWriteGrayscaleContrast(cfg)
    };
}

inline float ComputeDirectWriteClearTypeLevel(const SaeotConfig& cfg) noexcept {
    if (!IsLcdRenderMode(cfg.renderMode)) return 0.0f;
    switch (cfg.lcdFilterMode) {
        case kLcdFilterNone:    return 1.0f;
        case kLcdFilterDefault: return 0.75f;
        default:                return 0.50f;
    }
}

inline SaeotConfig MakePresetConfig(SaeotPreset preset) {
    SaeotConfig cfg{};
    cfg.renderMode            = kRenderModeMacOSGrayscale;
    cfg.preset                = preset;
    cfg.stemDarkeningStrength = 0.45f;
    cfg.gamma                 = 1.80f;
    cfg.darkTextContrast      = 1.38f;
    cfg.lightTextContrast     = 1.10f;
    cfg.lcdFilterStrength     = 0.0f;
    cfg.subpixelPhases        = 4;
    cfg.hookGdi               = 1;
    cfg.hookDirectWrite       = 1;
    cfg.hookDirect2D          = 1;
    cfg.hookGdiPlus           = 1;
    cfg.forceDisableClearType = 1;
    cfg.minPpem               = 5;
    cfg.maxPpem               = 256;
    cfg.enableColorEmoji      = 1;
    cfg.enableTitlebarEmoji   = 1;
    cfg.hintingMode           = kHintingNone;
    cfg.lcdFilterMode         = kLcdFilterLight;
    cfg.ignoreEmbeddedBitmaps = 1;

    switch (preset) {
        case kPresetMacOSClassicGrayscale:
            cfg.renderMode            = kRenderModeMacOSGrayscale;
            cfg.stemDarkeningStrength = 0.45f;
            cfg.gamma                 = 1.80f;
            cfg.darkTextContrast      = 1.38f;
            cfg.lightTextContrast     = 1.10f;
            cfg.lcdFilterStrength     = 0.0f;
            break;
        case kPresetMacOSSequoia:
            cfg.renderMode            = kRenderModeMacOSGrayscale;
            cfg.stemDarkeningStrength = 0.55f;
            cfg.gamma                 = 1.80f;
            cfg.darkTextContrast      = 1.45f;
            cfg.lightTextContrast     = 1.12f;
            break;
        case kPresetMacOSLight:
            cfg.renderMode            = kRenderModeMacOSGrayscale;
            cfg.stemDarkeningStrength = 0.30f;
            cfg.gamma                 = 1.65f;
            cfg.darkTextContrast      = 1.25f;
            cfg.lightTextContrast     = 1.05f;
            break;
        case kPresetMacOSStrong:
            cfg.renderMode            = kRenderModeMacOSGrayscale;
            cfg.stemDarkeningStrength = 0.85f;
            cfg.gamma                 = 1.95f;
            cfg.darkTextContrast      = 1.65f;
            cfg.lightTextContrast     = 1.18f;
            break;
        case kPresetMacOSClassic:
            cfg.renderMode            = kRenderModeMacOSClassicLCD;
            cfg.stemDarkeningStrength = 0.45f;
            cfg.gamma                 = 1.80f;
            cfg.darkTextContrast      = 1.38f;
            cfg.lightTextContrast     = 1.10f;
            cfg.lcdFilterStrength     = 1.0f;
            break;
        default:
            break;
    }
    return cfg;
}

class SharedControlHandle {
public:
    SharedControlHandle() = default;
    ~SharedControlHandle() { Close(); }

    SharedControlHandle(const SharedControlHandle&) = delete;
    SharedControlHandle& operator=(const SharedControlHandle&) = delete;

    // Creates or opens the shared control block with AppContainer-readable security descriptor.
    bool CreateOrOpen(bool readOnly = false);
    // Opens an existing shared control block (used by injected hook DLLs).
    bool OpenExisting(bool readOnly = false);
    void Close();

    SaeotSharedControl* Get() const noexcept { return m_view; }
    bool IsValid() const noexcept { return m_view != nullptr && m_view->magic == kSharedMagic; }
    bool IsReadOnly() const noexcept { return m_readOnly; }
    bool IsGlobalNamespace() const noexcept { return m_isGlobal; }

    inline bool IsRenderingActive() const noexcept {
        if (!m_view) return false;
        if (m_view->emergencyKill != 0) return false;
        if (m_view->enabled == 0) return false;
        return m_view->config.renderMode != kRenderModeWindowsNative;
    }

    inline void SetEnabled(bool enable) noexcept {
        if (!m_view || m_readOnly) return;
        if (enable) {
            InterlockedExchange(&m_view->emergencyKill, 0);
            InterlockedExchange(&m_view->enabled, 1);
        } else {
            InterlockedExchange(&m_view->enabled, 0);
        }
        InterlockedIncrement(&m_view->generation);
    }

    inline void TriggerEmergencyKill() noexcept {
        if (!m_view || m_readOnly) return;
        InterlockedExchange(&m_view->emergencyKill, 1);
        InterlockedExchange(&m_view->enabled, 0);
        InterlockedIncrement(&m_view->generation);
    }

    inline void UpdateConfig(const SaeotConfig& cfg) noexcept {
        if (!m_view || m_readOnly) return;
        m_view->config = cfg;
        InterlockedIncrement(&m_view->generation);
    }

    inline void NotifyDisplayChanged() noexcept {
        if (!m_view || m_readOnly) return;
        InterlockedIncrement(&m_view->displayEpoch);
        InterlockedIncrement(&m_view->generation);
    }

    inline LONG NextDiagSequence() noexcept {
        if (!m_view || m_readOnly) return 0;
        return InterlockedIncrement(&m_view->diagSeq);
    }

    inline void ReportDiagFailure(
        DWORD targetPid,
        LONG level,
        LONG errorCode,
        const wchar_t* processName,
        const wchar_t* eventName,
        const wchar_t* summary) noexcept
    {
        if (!m_view || m_readOnly) return;
        auto copyWide = [](wchar_t* dst, size_t cap, const wchar_t* src) noexcept {
            if (!dst || cap == 0) return;
            size_t i = 0;
            if (src) {
                for (; i + 1 < cap && src[i] != L'\0'; ++i) {
                    dst[i] = src[i];
                }
            }
            dst[i] = L'\0';
        };
        InterlockedExchange(&m_view->lastDiagPid, static_cast<LONG>(targetPid));
        InterlockedExchange(&m_view->lastDiagErrorCode, errorCode);
        InterlockedExchange(&m_view->lastDiagLevel, level);
        copyWide(m_view->lastDiagProcess, sizeof(m_view->lastDiagProcess) / sizeof(m_view->lastDiagProcess[0]), processName);
        copyWide(m_view->lastDiagEvent, sizeof(m_view->lastDiagEvent) / sizeof(m_view->lastDiagEvent[0]), eventName);
        copyWide(m_view->lastDiagSummary, sizeof(m_view->lastDiagSummary) / sizeof(m_view->lastDiagSummary[0]), summary);
        InterlockedIncrement64(&m_view->totalDiagFailures);
        InterlockedIncrement(&m_view->diagAlertEpoch);
    }

    inline void AcknowledgeDiagAlert() noexcept {
        if (!m_view || m_readOnly) return;
        LONG cur = m_view->diagAlertEpoch;
        InterlockedExchange(&m_view->diagAckEpoch, cur);
    }

    inline bool HasUnacknowledgedDiagFailure() const noexcept {
        if (!m_view) return false;
        return m_view->totalDiagFailures > 0 && m_view->diagAlertEpoch > m_view->diagAckEpoch;
    }

    inline bool IsTraceLogEnabled() const noexcept {
        if (!m_view) return false;
        return m_view->enableTraceLog != 0;
    }

    inline void SetTraceLogEnabled(bool enable) noexcept {
        if (!m_view || m_readOnly) return;
        InterlockedExchange(&m_view->enableTraceLog, enable ? 1 : 0);
    }

    inline SaeotChromiumBoostMode GetChromiumBoostMode() const noexcept {
        if (!m_view) return kChromiumBoostOff;
        LONG raw = m_view->chromiumBoostMode;
        if (raw == static_cast<LONG>(kChromiumBoostHanjaOnly)) return kChromiumBoostHanjaOnly;
        if (raw == static_cast<LONG>(kChromiumBoostAll)) return kChromiumBoostAll;
        return kChromiumBoostOff;
    }

    inline void SetChromiumBoostMode(SaeotChromiumBoostMode mode) noexcept {
        if (!m_view || m_readOnly) return;
        LONG val = (mode <= kChromiumBoostAll) ? static_cast<LONG>(mode) : static_cast<LONG>(kChromiumBoostOff);
        InterlockedExchange(&m_view->chromiumBoostMode, val);
        InterlockedIncrement(&m_view->generation);
    }

    inline bool IsAutoGdiScalingEnabled() const noexcept {
        if (!m_view) return true;
        return m_view->disableAutoGdiScaling == 0;
    }

    inline void SetAutoGdiScalingEnabled(bool enable) noexcept {
        if (!m_view || m_readOnly) return;
        InterlockedExchange(&m_view->disableAutoGdiScaling, enable ? 0 : 1);
        InterlockedIncrement(&m_view->generation);
    }

    inline SaeotNfdRenderMode GetNfdRenderMode() const noexcept {
        if (!m_view) return kNfdRenderNfcDotted;
        const LONG raw = m_view->nfdRenderModeEncoded;
        if (raw == 1) return kNfdRenderOff;
        if (raw == 2) return kNfdRenderNfcOnly;
        return kNfdRenderNfcDotted; // 0 (zero-init default) or 3 -> NfcDotted
    }

    inline void SetNfdRenderMode(SaeotNfdRenderMode mode) noexcept {
        if (!m_view || m_readOnly) return;
        const LONG enc = (mode <= kNfdRenderNfcDotted)
            ? static_cast<LONG>(mode) + 1
            : static_cast<LONG>(kNfdRenderNfcDotted) + 1;
        InterlockedExchange(&m_view->nfdRenderModeEncoded, enc);
        InterlockedIncrement(&m_view->generation);
    }

    inline SaeotNfdIndicatorConfig GetNfdIndicatorConfig() const noexcept {
        if (!m_view) return SaeotNfdIndicatorConfig{};
        return UnpackNfdIndicatorConfig(m_view->nfdIndicatorPacked);
    }

    inline void SetNfdIndicatorConfig(const SaeotNfdIndicatorConfig& cfg) noexcept {
        if (!m_view || m_readOnly) return;
        InterlockedExchange(&m_view->nfdIndicatorPacked, PackNfdIndicatorConfig(cfg));
        InterlockedIncrement(&m_view->generation);
    }

    inline void SetMacInputRuntimeStatus(
        SaeotMacInputRuntimeState state,
        DWORD lastErr = 0u,
        const wchar_t* blockerProc = nullptr) noexcept
    {
        if (!m_view || m_readOnly) return;
        constexpr size_t kCap = sizeof(m_view->macInputBlocker) / sizeof(m_view->macInputBlocker[0]);
        size_t i = 0;
        if (blockerProc) {
            for (; i + 1u < kCap && blockerProc[i] != L'\0'; ++i) {
                m_view->macInputBlocker[i] = blockerProc[i];
            }
        }
        m_view->macInputBlocker[i] = L'\0';
        InterlockedExchange(&m_view->macInputLastError, static_cast<LONG>(lastErr));
        InterlockedExchange(&m_view->macInputState, static_cast<LONG>(state));
    }

    inline SaeotMacInputRuntimeState GetMacInputRuntimeState() const noexcept {
        if (!m_view) return kMacInputStateOff;
        const LONG raw = m_view->macInputState;
        if (raw >= kMacInputStateOff && raw <= kMacInputStateNonInteractive) {
            return static_cast<SaeotMacInputRuntimeState>(raw);
        }
        return kMacInputStateOff;
    }

private:
    HANDLE m_mapping = nullptr;
    SaeotSharedControl* m_view = nullptr;
    bool m_isGlobal = false;
    bool m_readOnly = true;
};

} // namespace saeot
