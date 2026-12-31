#pragma once

#include "../common/saeot_shared.h"
#include "../common/saeot_config.h"
#include "../common/saeot_safety.h"
#include "../engine/macos_freetype_engine.h"

#include <atomic>

namespace saeot::hook {

struct HookRuntimeState {
    SharedControlHandle shared;
    std::atomic<bool> initialized{false};
    std::atomic<bool> shuttingDown{false};
    std::atomic<bool> localEnabled{true};        // Per-process live toggle (used by saeot_tray self-rendering option)
    std::atomic<bool> isStandaloneMode{false};   // True when initialized via SaeotHookInit(TRUE) (automated tests)
    std::atomic<bool> userExcludedLive{false};   // Live per-process user exclusion updated on config generation change
    std::atomic<bool> processCircuitBroken{false};
    std::atomic<uint32_t> faultCount{0};
    std::atomic<bool> standaloneEnabled{false}; // Used in unit tests without service
    std::atomic<LONG> standaloneGen{1};
    std::atomic<uint32_t> standaloneNfdRenderMode{ static_cast<uint32_t>(kNfdRenderNfcDotted) };
    std::atomic<LONG>     standaloneNfdIndicatorPacked{ 0 };
    SaeotConfig standaloneConfig{};

    // Batched local telemetry counters (flushed every 64 calls -> eliminates cross-core cache-line bouncing!)
    std::atomic<uint32_t> pendingGdiCalls{0};
    std::atomic<uint32_t> pendingDWriteCalls{0};
    std::atomic<uint32_t> pendingGlyphs{0};
    std::atomic<ULONGLONG> lastSharedRetryTick{0};
    std::atomic<bool> registeredInShared{false};
    std::atomic<uint32_t> lastDisplayEpoch{0};
    std::atomic<LONG> lastExclusionSyncGen{-1};

    bool IsGdiActive() noexcept;
    bool IsDWriteActive() noexcept;
    bool IsD2DActive() noexcept;
    bool IsGdiPlusActive() noexcept;
    bool IsExternalFreeTypeActive() noexcept;
    bool IsTitlebarOverlayActive() noexcept;
    bool IsPsReadLineCompatActive() noexcept;

    SaeotConfig GetEffectiveConfig() noexcept;
    SaeotNfdRenderMode GetNfdRenderMode() noexcept;
    SaeotNfdIndicatorConfig GetNfdIndicatorConfig() noexcept;
    LONG GetCurrentGeneration() noexcept;
    void SyncEngineConfig() noexcept;
    void TryReconnectSharedIfNeeded() noexcept;
    void FlushTelemetryNow() noexcept;

    void RecordGdiCall(uint32_t glyphCount) noexcept;
    void RecordDWriteCall(uint32_t glyphCount, int64_t gpuQpcTicks = 0) noexcept;
    void RecordD2dGpuCall(int64_t gpuQpcTicks) noexcept;
    void RecordTitlebarCall(int64_t gpuQpcTicks) noexcept;
    void RecordExternalFreeTypeCall(uint32_t glyphCount) noexcept;
    void RecordEbdtMirrorRedirect() noexcept;
    void RecordFaultAndTripBreaker(const wchar_t* site, DWORD exceptionCode) noexcept;
};

HookRuntimeState& GetHookState() noexcept;

// Trivially-destructible process-termination sentinel (ZERO C++ atexit destructor!).
// During host ExitProcess -> LdrShutdownProcess(), saeot_hook*.dll (loaded last via LoadLibraryW)
// runs DLL_PROCESS_DETACH + CRT _cexit() BEFORE Office/system DLLs (mso.dll, oart.dll, gfx.dll,
// riched20.dll, gdiplus.dll, dwrite.dll), destroying all std::mutex / std::unordered_map globals
// while inline detours remain patched. Checking this 1-instruction atomic flag at EVERY hook entry
// point guarantees instant lock-free passthrough with zero use-after-destruction crashes!
extern std::atomic<bool> g_hookProcessTerminating;

inline bool IsHookProcessTerminating() noexcept {
    return g_hookProcessTerminating.load(std::memory_order_acquire);
}

inline void MarkHookProcessTerminating() noexcept {
    g_hookProcessTerminating.store(true, std::memory_order_release);
}

// Win32 TlsAlloc-backed per-thread state (NEVER uses implicit PE .tls / gs:[0x58],
// eliminating 0xC0000005 crashes on injected threads lacking static TLS pointers!).
enum class HookTlsFlag : uint32_t {
    InLazyModuleHook          = 1u << 16,
    BypassLocalLoaderRedirect = 1u << 17,
    BatchDWriteHooks          = 1u << 18,
    InFontFallbackHook        = 1u << 19,
    InDWriteFactoryInit       = 1u << 20,
    InGdiPlusDrawString       = 1u << 21,
    InD2dDrawGlyphRun         = 1u << 22,
};

// Second Win32 TlsAlloc-backed slot for GDI/UxTheme/Conhost per-thread guards (zero PE .tls).
enum class HookTlsFlag2 : uint32_t {
    InCompositedThemeText     = 1u << 8,
    InConhostCoordRemap       = 1u << 9,
    ForceConhostShiftDown     = 1u << 10,
    InSsaSymbolDxPass         = 1u << 11,
    InGdiMetricHook           = 1u << 12,
};

void InitHookTlsSlot() noexcept;
void FreeHookTlsSlot() noexcept;
bool GetHookTlsFlag(HookTlsFlag flag) noexcept;
void SetHookTlsFlag(HookTlsFlag flag, bool value) noexcept;
bool GetHookTlsFlag2(HookTlsFlag2 flag) noexcept;
void SetHookTlsFlag2(HookTlsFlag2 flag, bool value) noexcept;
int  GetDrawThemeTextDepth() noexcept;
void AdjustDrawThemeTextDepth(int delta) noexcept;
int  GetTitlebarReentrancyDepth() noexcept;
void AdjustTitlebarReentrancyDepth(int delta) noexcept;
int  GetLoadLibraryDepth() noexcept;
void AdjustLoadLibraryDepth(int delta) noexcept;

// Captured NFD-origin glyph cell box (in DIPs) collected by NfdObservingTextRendererProxy during
// ID2D1RenderTarget::DrawText / DrawTextLayout and rendered cleanly after the D2D call returns.
struct D2dDeferredNfdCell {
    float leftDip    = 0.0f;
    float topDip     = 0.0f;
    float rightDip   = 0.0f;
    float bottomDip  = 0.0f;
    bool  hasColor   = false;
    float colorR     = 0.0f;
    float colorG     = 0.0f;
    float colorB     = 0.0f;
    float colorA     = 1.0f;
    float brushOp    = 1.0f;
};

// Stack-allocated per-thread active DirectWrite/Direct2D NFD run context (stored in a Win32 TlsAlloc
// pointer slot — zero static PE .tls and zero heap allocation on non-NFD paths!).
struct ActiveDWriteNfdContext {
    const void*  glyphRun        = nullptr; // DWRITE_GLYPH_RUN const* (optional; matches active draw call)
    const void*  glyphRunDesc    = nullptr; // DWRITE_GLYPH_RUN_DESCRIPTION const* (exact original UTF-16 & clusterMap)
    const wchar_t* drawTextStr   = nullptr; // Fallback for ID2D1RenderTarget::DrawText raw string
    uint32_t     drawTextLen     = 0u;
    std::vector<D2dDeferredNfdCell>* d2dDeferredCells = nullptr; // Non-null during D2D DrawText / DrawTextLayout
    const ActiveDWriteNfdContext* prev = nullptr;
};

const ActiveDWriteNfdContext* GetActiveDWriteNfdContext() noexcept;
void SetActiveDWriteNfdContext(const ActiveDWriteNfdContext* ctx) noexcept;

struct ScopedActiveDWriteNfdContext {
    ActiveDWriteNfdContext ctx{};
    ScopedActiveDWriteNfdContext(
        const void* run,
        const void* desc,
        const wchar_t* str = nullptr,
        uint32_t len = 0u,
        std::vector<D2dDeferredNfdCell>* deferredCells = nullptr) noexcept
    {
        const ActiveDWriteNfdContext* prev = GetActiveDWriteNfdContext();
        ctx.glyphRun         = run;
        ctx.glyphRunDesc     = desc;
        ctx.drawTextStr      = str;
        ctx.drawTextLen      = len;
        ctx.d2dDeferredCells = deferredCells ? deferredCells : (prev ? prev->d2dDeferredCells : nullptr);
        ctx.prev             = prev;
        SetActiveDWriteNfdContext(&ctx);
    }
    ~ScopedActiveDWriteNfdContext() noexcept {
        SetActiveDWriteNfdContext(ctx.prev);
    }
    ScopedActiveDWriteNfdContext(const ScopedActiveDWriteNfdContext&) = delete;
    ScopedActiveDWriteNfdContext& operator=(const ScopedActiveDWriteNfdContext&) = delete;
};

// Cross-module DirectWrite NFD helpers (implemented in dwrite_hook.cpp, used by d2d_gdiplus_hook.cpp).
bool LookupDwNfdGlyphRunMask(
    const void* fontFace,
    const uint16_t* glyphIndices,
    uint32_t glyphCount,
    std::vector<uint8_t>& outIsNfd) noexcept;
bool IsTrackedDWriteNfdTextLayout(const void* textLayout) noexcept;

// One-time render-thread D2D1 vtable hookup for already-running D2D/WinUI apps (implemented in d2d_gdiplus_hook.cpp).
void EnsureD2DDeviceContextVtableHookedOnRenderThread() noexcept;

// Optional GDI+ foreground text alpha passed through to RenderGdiTextCore_Impl (255 = opaque GDI default).
uint8_t GetActiveGdiTextAlpha() noexcept;
void    SetActiveGdiTextAlpha(uint8_t alpha) noexcept;

// Minimum stack headroom required before entering heavy FreeType rasterization frames
// (FreeType smooth raster pool = 16 KB + CFF/TT interpreter frames up to ~26 KB).
inline constexpr size_t kMinFreeTypeStackHeadroomBytes = 64u * 1024u;

// Returns true if the current thread has at least `requiredBytes` of remaining stack space
// above its stack low limit (preventing 0xC00000FD / ntdll!__chkstk 0xC0000005 crashes on
// small-stack worker threads or deeply nested host call stacks).
bool HasSufficientStackHeadroom(size_t requiredBytes = kMinFreeTypeStackHeadroomBytes) noexcept;

// Acquires and immediately releases ntdll!LdrpLoaderLock so any concurrent LdrLoadDll/DllMain
// (e.g. SystemSettings loading SettingsHandlers_Display.dll or GPU UMD DLLs) finishes before
// MinHook calls SuspendThread inside MH_ApplyQueued(). Caller MUST NOT hold any internal hook mutex!
void WaitForOsLoaderLockDrain() noexcept;

// Zero-overhead RAII guard that preserves TEB->LastErrorValue across hook bookkeeping.
// Prevents Windows APIs like TlsGetValue() (which always resets LastError to 0) or
// internal GetModuleHandleW/GetFileAttributesW probes from breaking callers that check
// GetLastError() (e.g. SystemSettings.DataModel.dll LoadLibraryExW -> ERROR_MOD_NOT_FOUND).
struct LastErrorGuard {
    DWORD saved;
    LastErrorGuard() noexcept : saved(GetLastError()) {}
    ~LastErrorGuard() noexcept { SetLastError(saved); }
    LastErrorGuard(const LastErrorGuard&) = delete;
    LastErrorGuard& operator=(const LastErrorGuard&) = delete;
};

// Thread-local re-entrancy guard prevents infinite recursion inside GDI/DWrite hooks.
struct ReentrancyGuard {
    bool entered = false;
    ReentrancyGuard() noexcept;
    ~ReentrancyGuard() noexcept;
    static bool IsInsideHook() noexcept;
};

} // namespace saeot::hook
