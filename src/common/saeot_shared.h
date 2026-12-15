#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdint>
#include <cstddef>

namespace saeot {

constexpr uint32_t kSharedMagic = 0x5341454Fu; // "SAEO"
constexpr uint32_t kSharedVersion = 2u;

constexpr wchar_t kSharedMemGlobalName[] = L"Global\\SaeotSharedControl_v2";
constexpr wchar_t kSharedMemLocalName[]  = L"Local\\SaeotSharedControl_v2";
constexpr wchar_t kServiceName[]         = L"SaeotService";
constexpr wchar_t kServiceDisplayName[]  = L"saeot (새옷) macOS Font Rendering Engine";
constexpr wchar_t kTrayWindowClass[]     = L"SaeotTrayControllerClass";
constexpr wchar_t kDataDirSubpath[]      = L"saeot";
constexpr wchar_t kAppVersionW[]         = L"1.4.31";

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
    kPresetMacOSSequoia = 0, // Default balanced macOS Sequoia look
    kPresetMacOSLight   = 1, // Lighter stem darkening for 4K / HiDPI displays
    kPresetMacOSStrong  = 2, // Stronger stem darkening for 1080p 100% displays
    kPresetMacOSClassic = 3, // Classic macOS FreeType Light LCD
    kPresetCustom       = 4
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
    volatile LONG    reservedDiagPad;          // 8-byte struct alignment padding
};
#pragma pack(pop)

static_assert(sizeof(SaeotConfig) == 80, "SaeotConfig must have fixed ABI size across x86 and x64");
static_assert(offsetof(SaeotSharedControl, config) == 64, "SaeotSharedControl ABI layout must match across x86 and x64");
static_assert(offsetof(SaeotSharedControl, totalDiagFailures) == 176, "SaeotSharedControl diag telemetry offset must match across x86 and x64");
static_assert(offsetof(SaeotSharedControl, enableTraceLog) == 752, "SaeotSharedControl trace-log flag appended safely after v2 fields");
static_assert(sizeof(SaeotSharedControl) == 760, "SaeotSharedControl total ABI size must match across x86 and x64");

// Unified macOS-calibrated DirectWrite / Chromium Skia contrast & ClearType level formulas.
// 1. Hooked DirectWrite/D2D/Skia apps (Firefox, Electron, WPF, WinUI3) already receive FreeType
//    FT_Outline_EmboldenXY optical stem darkening, so RenderingParams keep cfg.gamma and bounded
//    contrast [0..1] (grayscale [0..4]).
// 2. Unhooked CIG-protected Chromium/Edge/Brave/Vivaldi/Opera/Whale/WebView2 renderers cannot load
//    unsigned hook DLLs and lack FreeType stem darkening. Their browser process queries
//    IDWriteFactory::CreateRenderingParams() (ui/gfx/font_util_win.cc), clamps contrast to [0..1]
//    (SkSurfaceProps::kMaxContrastInclusive), and blends via Skia SkMaskGamma:
//      - Light Mode: darkness = 1 - (1 - srca)^(1/gamma) with full contrast boost
//      - Dark Mode:  brightness = raw^(1/gamma) with adjustedContrast = 0 (zero Dark Mode bloom)
//    Calibrating Avalon/CIG gamma to ~1.26 (Sequoia), ~1.44 (Light), ~1.04 (Strong), ~1.33 (Classic)
//    with EnhancedContrast >= 1.0 (Sequoia/Strong/Classic) aligns Chromium's unhinted Japanese/CJK/Latin
//    stroke clarity and weight (~92-96% ink mass) cleanly with hooked Firefox FreeType while keeping
//    Dark Mode crisp and staying safely inside Windows/Java [1000, 2200] FontSmoothingGamma bounds!
inline float ComputeDirectWriteEnhancedContrast(const SaeotConfig& cfg) noexcept {
    float c = 0.50f + (cfg.darkTextContrast - 1.0f) * 0.65f + cfg.stemDarkeningStrength * 0.35f;
    return c < 0.0f ? 0.0f : (c > 1.0f ? 1.0f : c);
}

inline float ComputeDirectWriteGrayscaleContrast(const SaeotConfig& cfg) noexcept {
    float c = 0.85f + (cfg.darkTextContrast - 1.0f) * 0.85f + cfg.stemDarkeningStrength * 0.55f;
    return c < 0.0f ? 0.0f : (c > 4.0f ? 4.0f : c);
}

inline float ComputeAvalonGammaForConfig(const SaeotConfig& cfg) noexcept {
    const float weightBoost = cfg.stemDarkeningStrength * 0.65f + (cfg.darkTextContrast - 1.0f) * 0.35f;
    float g = 1.70f - weightBoost * 0.86f + (cfg.gamma - 1.80f) * 0.10f;
    return g < 1.00f ? 1.00f : (g > 2.20f ? 2.20f : g);
}

inline float ComputeAvalonEnhancedContrastForConfig(const SaeotConfig& cfg) noexcept {
    float c = 0.50f + (cfg.darkTextContrast - 1.0f) * 0.75f + cfg.stemDarkeningStrength * 0.70f;
    return c < 0.0f ? 0.0f : (c > 2.5f ? 2.5f : c);
}

inline float ComputeAvalonGrayscaleContrastForConfig(const SaeotConfig& cfg) noexcept {
    float c = 1.15f + (cfg.darkTextContrast - 1.0f) * 1.10f + cfg.stemDarkeningStrength * 1.15f;
    return c < 0.0f ? 0.0f : (c > 3.5f ? 3.5f : c);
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
    const SaeotConfig& cfg, bool isCigChromiumBrowser) noexcept
{
    if (isCigChromiumBrowser) {
        return {
            ComputeAvalonGammaForConfig(cfg),
            ComputeAvalonEnhancedContrastForConfig(cfg),
            ComputeAvalonGrayscaleContrastForConfig(cfg)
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
    cfg.stemDarkeningStrength = 0.55f;
    cfg.gamma                 = 1.80f;
    cfg.darkTextContrast      = 1.45f;
    cfg.lightTextContrast     = 1.12f;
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

private:
    HANDLE m_mapping = nullptr;
    SaeotSharedControl* m_view = nullptr;
    bool m_isGlobal = false;
    bool m_readOnly = true;
};

} // namespace saeot
