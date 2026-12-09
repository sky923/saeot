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
    std::atomic<bool> processCircuitBroken{false};
    std::atomic<uint32_t> faultCount{0};
    std::atomic<bool> standaloneEnabled{false}; // Used in unit tests without service
    SaeotConfig standaloneConfig{};

    // Batched local telemetry counters (flushed every 64 calls -> eliminates cross-core cache-line bouncing!)
    std::atomic<uint32_t> pendingGdiCalls{0};
    std::atomic<uint32_t> pendingDWriteCalls{0};
    std::atomic<uint32_t> pendingGlyphs{0};
    std::atomic<ULONGLONG> lastSharedRetryTick{0};
    std::atomic<bool> registeredInShared{false};
    std::atomic<uint32_t> lastDisplayEpoch{0};

    bool IsGdiActive() noexcept;
    bool IsDWriteActive() noexcept;
    bool IsD2DActive() noexcept;
    bool IsGdiPlusActive() noexcept;
    bool IsTitlebarOverlayActive() noexcept;

    SaeotConfig GetEffectiveConfig() noexcept;
    void SyncEngineConfig() noexcept;
    void TryReconnectSharedIfNeeded() noexcept;
    void FlushTelemetryNow() noexcept;

    void RecordGdiCall(uint32_t glyphCount) noexcept;
    void RecordDWriteCall(uint32_t glyphCount) noexcept;
    void RecordEbdtMirrorRedirect() noexcept;
    void RecordFaultAndTripBreaker(const wchar_t* site, DWORD exceptionCode) noexcept;
};

HookRuntimeState& GetHookState() noexcept;

// Thread-local re-entrancy guard prevents infinite recursion inside GDI/DWrite hooks.
struct ReentrancyGuard {
    bool entered = false;
    ReentrancyGuard() noexcept;
    ~ReentrancyGuard() noexcept;
    static bool IsInsideHook() noexcept;
};

} // namespace saeot::hook
