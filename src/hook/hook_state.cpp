#include "hook_state.h"

namespace saeot::hook {

static thread_local int t_reentrancyDepth = 0;

ReentrancyGuard::ReentrancyGuard() noexcept {
    if (t_reentrancyDepth == 0) {
        entered = true;
    }
    ++t_reentrancyDepth;
}

ReentrancyGuard::~ReentrancyGuard() noexcept {
    --t_reentrancyDepth;
}

bool ReentrancyGuard::IsInsideHook() noexcept {
    return t_reentrancyDepth > 0;
}

HookRuntimeState& GetHookState() noexcept {
    static HookRuntimeState state;
    return state;
}

void HookRuntimeState::TryReconnectSharedIfNeeded() noexcept {
    if (shared.IsValid() || standaloneEnabled.load(std::memory_order_relaxed)) return;
    ULONGLONG now = GetTickCount64();
    ULONGLONG prev = lastSharedRetryTick.load(std::memory_order_relaxed);
    if (now - prev < 2000ULL) return;
    if (!lastSharedRetryTick.compare_exchange_strong(prev, now, std::memory_order_relaxed)) return;

    if (shared.OpenExisting(false) && shared.IsValid()) {
        if (!shared.IsReadOnly() && !registeredInShared.exchange(true)) {
            InterlockedIncrement(&shared.Get()->activeHookedProcesses);
        }
    }
}

static bool IsGlobalActive(HookRuntimeState& s) noexcept {
    if (s.shuttingDown.load(std::memory_order_relaxed)) return false;
    if (s.processCircuitBroken.load(std::memory_order_relaxed)) return false;

    if (!s.shared.IsValid() && !s.standaloneEnabled.load(std::memory_order_relaxed)) {
        s.TryReconnectSharedIfNeeded();
    }

    if (s.shared.IsValid()) {
        return s.shared.IsRenderingActive();
    }
    if (s.standaloneEnabled.load(std::memory_order_relaxed)) {
        return s.standaloneConfig.renderMode != kRenderModeWindowsNative;
    }
    return false;
}

SaeotConfig HookRuntimeState::GetEffectiveConfig() noexcept {
    if (shared.IsValid()) {
        return shared.Get()->config;
    }
    return standaloneConfig;
}

void HookRuntimeState::SyncEngineConfig() noexcept {
    if (shared.IsValid()) {
        SaeotSharedControl* ctrl = shared.Get();
        uint32_t gen = static_cast<uint32_t>(ctrl->generation);
        uint32_t dispEpoch = static_cast<uint32_t>(ctrl->displayEpoch);
        if (dispEpoch != lastDisplayEpoch.load(std::memory_order_acquire)) {
            lastDisplayEpoch.store(dispEpoch, std::memory_order_release);
            GetGlobalEngine().ClearGlyphCache();
        }
        GetGlobalEngine().UpdateConfig(ctrl->config, gen);
    } else if (standaloneEnabled.load(std::memory_order_relaxed)) {
        GetGlobalEngine().UpdateConfig(standaloneConfig, 0);
    }
}

bool HookRuntimeState::IsGdiActive() noexcept {
    if (!IsGlobalActive(*this)) return false;
    return GetEffectiveConfig().hookGdi != 0;
}

bool HookRuntimeState::IsDWriteActive() noexcept {
    if (!IsGlobalActive(*this)) return false;
    return GetEffectiveConfig().hookDirectWrite != 0;
}

bool HookRuntimeState::IsD2DActive() noexcept {
    if (!IsGlobalActive(*this)) return false;
    return GetEffectiveConfig().hookDirect2D != 0;
}

bool HookRuntimeState::IsGdiPlusActive() noexcept {
    if (!IsGlobalActive(*this)) return false;
    return GetEffectiveConfig().hookGdiPlus != 0;
}

bool HookRuntimeState::IsTitlebarOverlayActive() noexcept {
    if (!IsGlobalActive(*this)) return false;
    SaeotConfig cfg = GetEffectiveConfig();
    return cfg.hookGdi != 0 && cfg.enableTitlebarEmoji != 0;
}

void HookRuntimeState::FlushTelemetryNow() noexcept {
    if (!shared.IsValid() || shared.IsReadOnly()) return;
    uint32_t gdi = pendingGdiCalls.exchange(0, std::memory_order_relaxed);
    uint32_t dw  = pendingDWriteCalls.exchange(0, std::memory_order_relaxed);
    uint32_t gl  = pendingGlyphs.exchange(0, std::memory_order_relaxed);
    if (gdi > 0) InterlockedAdd64(&shared.Get()->totalGdiCalls, static_cast<LONG64>(gdi));
    if (dw  > 0) InterlockedAdd64(&shared.Get()->totalDWriteCalls, static_cast<LONG64>(dw));
    if (gl  > 0) InterlockedAdd64(&shared.Get()->totalGlyphsRendered, static_cast<LONG64>(gl));
}

void HookRuntimeState::RecordGdiCall(uint32_t glyphCount) noexcept {
    if (!shared.IsValid() || shared.IsReadOnly()) return;
    uint32_t gdi = pendingGdiCalls.fetch_add(1, std::memory_order_relaxed) + 1;
    if (glyphCount > 0) pendingGlyphs.fetch_add(glyphCount, std::memory_order_relaxed);
    // Flush on first call (so tests/monitors see immediate activity) and every 32 calls thereafter
    if (gdi == 1 || (gdi & 31u) == 0) {
        FlushTelemetryNow();
    }
}

void HookRuntimeState::RecordDWriteCall(uint32_t glyphCount) noexcept {
    if (!shared.IsValid() || shared.IsReadOnly()) return;
    uint32_t dw = pendingDWriteCalls.fetch_add(1, std::memory_order_relaxed) + 1;
    if (glyphCount > 0) pendingGlyphs.fetch_add(glyphCount, std::memory_order_relaxed);
    if (dw == 1 || (dw & 31u) == 0) {
        FlushTelemetryNow();
    }
}

void HookRuntimeState::RecordEbdtMirrorRedirect() noexcept {
    if (!shared.IsValid() || shared.IsReadOnly()) return;
    InterlockedIncrement64(&shared.Get()->totalEbdtMirrorRedirects);
}

void HookRuntimeState::RecordFaultAndTripBreaker(const wchar_t* site, DWORD exceptionCode) noexcept {
    uint32_t count = faultCount.fetch_add(1, std::memory_order_relaxed) + 1;
    processCircuitBroken.store(true, std::memory_order_release);
    if (shared.IsValid() && !shared.IsReadOnly()) {
        InterlockedIncrement64(&shared.Get()->totalFaultFallbacks);
    }
    LogMessage(L"CircuitBreaker", L"Exception 0x%08lX caught at %s (fault #%u). Process permanently reverted to Windows Native rendering.",
        exceptionCode, site ? site : L"unknown", count);
}

} // namespace saeot::hook
