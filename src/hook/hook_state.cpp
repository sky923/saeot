#include "hook_state.h"
#include "../common/saeot_diag.h"
#include "../common/saeot_perf_ipc.h"
#include <cstdio>
#include <malloc.h>

namespace saeot::hook {

std::atomic<bool> g_hookProcessTerminating{ false };
static std::atomic<DWORD> g_hookTlsSlot{ TLS_OUT_OF_INDEXES };
static std::atomic<DWORD> g_hookTlsSlot2{ TLS_OUT_OF_INDEXES };
static std::atomic<DWORD> g_hookTlsNfdCtxSlot{ TLS_OUT_OF_INDEXES };
static HookRuntimeState g_hookState;

static inline DWORD EnsureSlotAllocated(std::atomic<DWORD>& atom) noexcept {
    DWORD slot = atom.load(std::memory_order_acquire);
    if (slot != TLS_OUT_OF_INDEXES) return slot;
    DWORD fresh = TlsAlloc();
    if (fresh == TLS_OUT_OF_INDEXES) return TLS_OUT_OF_INDEXES;
    DWORD expected = TLS_OUT_OF_INDEXES;
    if (!atom.compare_exchange_strong(expected, fresh, std::memory_order_acq_rel)) {
        TlsFree(fresh);
        return expected;
    }
    return fresh;
}

static inline uintptr_t ReadSlotBits(std::atomic<DWORD>& atom) noexcept {
    DWORD slot = atom.load(std::memory_order_acquire);
    if (slot == TLS_OUT_OF_INDEXES) return 0;
    // CRITICAL: Win32 TlsGetValue() unconditionally calls SetLastError(ERROR_SUCCESS)!
    // Always preserve TEB->LastErrorValue so hooks (especially LoadLibraryExW) never wipe
    // caller error codes such as ERROR_MOD_NOT_FOUND (126).
    const DWORD savedErr = GetLastError();
    LPVOID val = TlsGetValue(slot);
    SetLastError(savedErr);
    return reinterpret_cast<uintptr_t>(val);
}

static inline void WriteSlotBits(std::atomic<DWORD>& atom, uintptr_t bits) noexcept {
    const DWORD savedErr = GetLastError();
    DWORD slot = EnsureSlotAllocated(atom);
    if (slot != TLS_OUT_OF_INDEXES) {
        TlsSetValue(slot, reinterpret_cast<LPVOID>(bits));
    }
    SetLastError(savedErr);
}

static inline uintptr_t ReadHookTlsBits() noexcept {
    return ReadSlotBits(g_hookTlsSlot);
}

static inline void WriteHookTlsBits(uintptr_t bits) noexcept {
    WriteSlotBits(g_hookTlsSlot, bits);
}

void InitHookTlsSlot() noexcept {
    (void)EnsureSlotAllocated(g_hookTlsSlot);
    (void)EnsureSlotAllocated(g_hookTlsSlot2);
    (void)EnsureSlotAllocated(g_hookTlsNfdCtxSlot);
}

void FreeHookTlsSlot() noexcept {
    DWORD slot = g_hookTlsSlot.exchange(TLS_OUT_OF_INDEXES, std::memory_order_acq_rel);
    if (slot != TLS_OUT_OF_INDEXES) {
        TlsFree(slot);
    }
    DWORD slot2 = g_hookTlsSlot2.exchange(TLS_OUT_OF_INDEXES, std::memory_order_acq_rel);
    if (slot2 != TLS_OUT_OF_INDEXES) {
        TlsFree(slot2);
    }
    DWORD slot3 = g_hookTlsNfdCtxSlot.exchange(TLS_OUT_OF_INDEXES, std::memory_order_acq_rel);
    if (slot3 != TLS_OUT_OF_INDEXES) {
        TlsFree(slot3);
    }
}

const ActiveDWriteNfdContext* GetActiveDWriteNfdContext() noexcept {
    return reinterpret_cast<const ActiveDWriteNfdContext*>(ReadSlotBits(g_hookTlsNfdCtxSlot));
}

void SetActiveDWriteNfdContext(const ActiveDWriteNfdContext* ctx) noexcept {
    WriteSlotBits(g_hookTlsNfdCtxSlot, reinterpret_cast<uintptr_t>(ctx));
}

// Stored in bits [16..23] of g_hookTlsSlot2 as (255 - alpha) so zero-initialized TLS defaults to 255 (opaque).
uint8_t GetActiveGdiTextAlpha() noexcept {
    const uint32_t inv = static_cast<uint32_t>((ReadSlotBits(g_hookTlsSlot2) >> 16) & 0xFFu);
    return static_cast<uint8_t>(255u - inv);
}

void SetActiveGdiTextAlpha(uint8_t alpha) noexcept {
    uintptr_t bits = ReadSlotBits(g_hookTlsSlot2);
    const uintptr_t inv = static_cast<uintptr_t>(255u - alpha);
    bits = (bits & ~static_cast<uintptr_t>(0xFF0000u)) | (inv << 16);
    WriteSlotBits(g_hookTlsSlot2, bits);
}

bool GetHookTlsFlag(HookTlsFlag flag) noexcept {
    return (ReadHookTlsBits() & static_cast<uintptr_t>(flag)) != 0;
}

void SetHookTlsFlag(HookTlsFlag flag, bool value) noexcept {
    uintptr_t bits = ReadHookTlsBits();
    if (value) bits |= static_cast<uintptr_t>(flag);
    else       bits &= ~static_cast<uintptr_t>(flag);
    WriteHookTlsBits(bits);
}

bool GetHookTlsFlag2(HookTlsFlag2 flag) noexcept {
    return (ReadSlotBits(g_hookTlsSlot2) & static_cast<uintptr_t>(flag)) != 0;
}

void SetHookTlsFlag2(HookTlsFlag2 flag, bool value) noexcept {
    uintptr_t bits = ReadSlotBits(g_hookTlsSlot2);
    if (value) bits |= static_cast<uintptr_t>(flag);
    else       bits &= ~static_cast<uintptr_t>(flag);
    WriteSlotBits(g_hookTlsSlot2, bits);
}

int GetDrawThemeTextDepth() noexcept {
    return static_cast<int>(ReadSlotBits(g_hookTlsSlot2) & 0xFFu);
}

void AdjustDrawThemeTextDepth(int delta) noexcept {
    uintptr_t bits = ReadSlotBits(g_hookTlsSlot2);
    int cur = static_cast<int>(bits & 0xFFu);
    int next = cur + delta;
    if (next < 0) next = 0;
    if (next > 255) next = 255;
    bits = (bits & ~static_cast<uintptr_t>(0xFFu)) | static_cast<uintptr_t>(next);
    WriteSlotBits(g_hookTlsSlot2, bits);
}

bool HasSufficientStackHeadroom(size_t requiredBytes) noexcept {
    using FnGetCurrentThreadStackLimits = VOID(WINAPI*)(PULONG_PTR, PULONG_PTR);
    static std::atomic<void*> s_fn{ nullptr };
    static std::atomic<bool>  s_resolved{ false };
    if (!s_resolved.load(std::memory_order_acquire)) {
        HMODULE hK32 = GetModuleHandleW(L"kernel32.dll");
        void* p = hK32 ? reinterpret_cast<void*>(GetProcAddress(hK32, "GetCurrentThreadStackLimits")) : nullptr;
        s_fn.store(p, std::memory_order_relaxed);
        s_resolved.store(true, std::memory_order_release);
    }
    auto pGetLimits = reinterpret_cast<FnGetCurrentThreadStackLimits>(s_fn.load(std::memory_order_relaxed));
    if (!pGetLimits) return true;

    ULONG_PTR lowLimit = 0;
    ULONG_PTR highLimit = 0;
    pGetLimits(&lowLimit, &highLimit);

    volatile uint8_t stackAnchor = 0;
    const ULONG_PTR curSp = reinterpret_cast<ULONG_PTR>(&stackAnchor);
    if (lowLimit == 0 || curSp <= lowLimit || curSp > highLimit) {
        return true;
    }
    const size_t avail = static_cast<size_t>(curSp - lowLimit);
    return avail >= requiredBytes;
}

void WaitForOsLoaderLockDrain() noexcept {
    if (IsHookProcessTerminating()) return;
    using FnLdrLockLoaderLock   = LONG(NTAPI*)(ULONG Flags, ULONG* Disposition, PVOID* Cookie);
    using FnLdrUnlockLoaderLock = LONG(NTAPI*)(ULONG Flags, PVOID Cookie);
    static std::atomic<void*> s_lockFn{ nullptr };
    static std::atomic<void*> s_unlockFn{ nullptr };
    static std::atomic<bool>  s_resolved{ false };
    if (!s_resolved.load(std::memory_order_acquire)) {
        if (HMODULE hNt = GetModuleHandleW(L"ntdll.dll")) {
            s_lockFn.store(reinterpret_cast<void*>(GetProcAddress(hNt, "LdrLockLoaderLock")), std::memory_order_relaxed);
            s_unlockFn.store(reinterpret_cast<void*>(GetProcAddress(hNt, "LdrUnlockLoaderLock")), std::memory_order_relaxed);
        }
        s_resolved.store(true, std::memory_order_release);
    }
    auto pLock   = reinterpret_cast<FnLdrLockLoaderLock>(s_lockFn.load(std::memory_order_relaxed));
    auto pUnlock = reinterpret_cast<FnLdrUnlockLoaderLock>(s_unlockFn.load(std::memory_order_relaxed));
    if (!pLock || !pUnlock) return;

    LastErrorGuard leGuard;
    ULONG disposition = 0;
    PVOID cookie = nullptr;
    constexpr ULONG kDispositionAcquired = 1u;
    if (pLock(0, &disposition, &cookie) == 0 && disposition == kDispositionAcquired) {
        pUnlock(0, cookie);
    }
}

int GetTitlebarReentrancyDepth() noexcept {
    return static_cast<int>((ReadHookTlsBits() >> 8) & 0xFFu);
}

void AdjustTitlebarReentrancyDepth(int delta) noexcept {
    uintptr_t bits = ReadHookTlsBits();
    int cur = static_cast<int>((bits >> 8) & 0xFFu);
    int next = cur + delta;
    if (next < 0) next = 0;
    if (next > 255) next = 255;
    bits = (bits & ~static_cast<uintptr_t>(0xFF00u)) | (static_cast<uintptr_t>(next) << 8);
    WriteHookTlsBits(bits);
}

int GetLoadLibraryDepth() noexcept {
    return static_cast<int>((ReadHookTlsBits() >> 24) & 0xFFu);
}

void AdjustLoadLibraryDepth(int delta) noexcept {
    uintptr_t bits = ReadHookTlsBits();
    int cur = static_cast<int>((bits >> 24) & 0xFFu);
    int next = cur + delta;
    if (next < 0) next = 0;
    if (next > 255) next = 255;
    bits = (bits & ~static_cast<uintptr_t>(0xFF000000u)) | (static_cast<uintptr_t>(next) << 24);
    WriteHookTlsBits(bits);
}

ReentrancyGuard::ReentrancyGuard() noexcept {
    uintptr_t bits = ReadHookTlsBits();
    int cur = static_cast<int>(bits & 0xFFu);
    if (cur == 0) {
        entered = true;
    }
    if (cur < 255) ++cur;
    bits = (bits & ~static_cast<uintptr_t>(0xFFu)) | static_cast<uintptr_t>(cur);
    WriteHookTlsBits(bits);
}

ReentrancyGuard::~ReentrancyGuard() noexcept {
    uintptr_t bits = ReadHookTlsBits();
    int cur = static_cast<int>(bits & 0xFFu);
    if (cur > 0) --cur;
    bits = (bits & ~static_cast<uintptr_t>(0xFFu)) | static_cast<uintptr_t>(cur);
    WriteHookTlsBits(bits);
}

bool ReentrancyGuard::IsInsideHook() noexcept {
    return (ReadHookTlsBits() & 0xFFu) > 0;
}

HookRuntimeState& GetHookState() noexcept {
    return g_hookState;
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
    if (IsHookProcessTerminating()) return false;
    if (s.shuttingDown.load(std::memory_order_relaxed)) return false;
    if (!s.localEnabled.load(std::memory_order_relaxed)) return false;
    if (s.userExcludedLive.load(std::memory_order_relaxed)) return false;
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

SaeotNfdRenderMode HookRuntimeState::GetNfdRenderMode() noexcept {
    if (shared.IsValid()) {
        return shared.GetNfdRenderMode();
    }
    const uint32_t raw = standaloneNfdRenderMode.load(std::memory_order_acquire);
    return (raw <= kNfdRenderNfcDotted) ? static_cast<SaeotNfdRenderMode>(raw) : kNfdRenderNfcDotted;
}

SaeotNfdIndicatorConfig HookRuntimeState::GetNfdIndicatorConfig() noexcept {
    if (shared.IsValid()) {
        return shared.GetNfdIndicatorConfig();
    }
    return UnpackNfdIndicatorConfig(standaloneNfdIndicatorPacked.load(std::memory_order_acquire));
}

LONG HookRuntimeState::GetCurrentGeneration() noexcept {
    const LONG localGen = standaloneGen.load(std::memory_order_acquire);
    if (shared.IsValid()) {
        return shared.Get()->generation + localGen;
    }
    return localGen;
}

void HookRuntimeState::SyncEngineConfig() noexcept {
    if (shared.IsValid()) {
        SaeotSharedControl* ctrl = shared.Get();
        LONG genSigned = ctrl->generation;
        uint32_t gen = static_cast<uint32_t>(genSigned);
        uint32_t dispEpoch = static_cast<uint32_t>(ctrl->displayEpoch);
        if (dispEpoch != lastDisplayEpoch.load(std::memory_order_acquire)) {
            lastDisplayEpoch.store(dispEpoch, std::memory_order_release);
            // Multi-monitor scaling: adapt glyph cache capacity for newly connected/disconnected
            // displays (dual/triple/quad+) WITHOUT wiping warm glyphs already keyed by (ppemX, ppemY)!
            GetGlobalEngine().RefreshDisplayTopologyCapacity();
        }
        // Live user rendering-exclusion check on generation change (skips standalone test mode & self-tray):
        // allows adding/toggling a user exclusion in the Compatibility tab to pause/resume rendering
        // immediately even in already-running applications!
        if (!isStandaloneMode.load(std::memory_order_relaxed) &&
            !standaloneEnabled.load(std::memory_order_relaxed)) {
            LONG prevGen = lastExclusionSyncGen.load(std::memory_order_acquire);
            if (prevGen != genSigned &&
                lastExclusionSyncGen.compare_exchange_strong(prevGen, genSigned, std::memory_order_acq_rel)) {
                const std::wstring selfName = GetCurrentProcessNameLower();
                if (!selfName.empty() && selfName != L"saeot_tray.exe") {
                    SaeotConfig tmpCfg{};
                    std::vector<std::wstring> activeExcl;
                    if (LoadConfigFromIni(GetDefaultConfigPath(), tmpCfg, &activeExcl, nullptr)) {
                        bool nowExcluded = false;
                        for (const auto& ex : activeExcl) {
                            if (selfName == ex) {
                                nowExcluded = true;
                                break;
                            }
                        }
                        userExcludedLive.store(nowExcluded, std::memory_order_release);
                    }
                }
            }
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

bool HookRuntimeState::IsExternalFreeTypeActive() noexcept {
    if (!IsGlobalActive(*this)) return false;
    const SaeotConfig cfg = GetEffectiveConfig();
    return (cfg.hookGdi != 0 || cfg.hookDirectWrite != 0 || cfg.hookGdiPlus != 0);
}

bool HookRuntimeState::IsTitlebarOverlayActive() noexcept {
    if (!IsGlobalActive(*this)) return false;
    SaeotConfig cfg = GetEffectiveConfig();
    return cfg.hookGdi != 0 && cfg.enableTitlebarEmoji != 0;
}

bool HookRuntimeState::IsPsReadLineCompatActive() noexcept {
    return IsGlobalActive(*this);
}

void HookRuntimeState::FlushTelemetryNow() noexcept {
    PerfTelemetryFlushLocalBatches();
    if (!shared.IsValid() || shared.IsReadOnly()) return;
    uint32_t gdi = pendingGdiCalls.exchange(0, std::memory_order_relaxed);
    uint32_t dw  = pendingDWriteCalls.exchange(0, std::memory_order_relaxed);
    uint32_t gl  = pendingGlyphs.exchange(0, std::memory_order_relaxed);
    if (gdi > 0) InterlockedAdd64(&shared.Get()->totalGdiCalls, static_cast<LONG64>(gdi));
    if (dw  > 0) InterlockedAdd64(&shared.Get()->totalDWriteCalls, static_cast<LONG64>(dw));
    if (gl  > 0) InterlockedAdd64(&shared.Get()->totalGlyphsRendered, static_cast<LONG64>(gl));
}

void HookRuntimeState::RecordGdiCall(uint32_t glyphCount) noexcept {
    PerfTelemetryRecordHookActivity(kPerfApiGdi, 0, 0);
    if (!shared.IsValid() || shared.IsReadOnly()) return;
    uint32_t gdi = pendingGdiCalls.fetch_add(1, std::memory_order_relaxed) + 1;
    if (glyphCount > 0) pendingGlyphs.fetch_add(glyphCount, std::memory_order_relaxed);
    // Flush on first call (so tests/monitors see immediate activity) and every 32 calls thereafter
    if (gdi == 1 || (gdi & 31u) == 0) {
        FlushTelemetryNow();
    }
}

void HookRuntimeState::RecordDWriteCall(uint32_t glyphCount, int64_t gpuQpcTicks) noexcept {
    PerfTelemetryRecordHookActivity(kPerfApiDirectWrite, 0, gpuQpcTicks);
    if (!shared.IsValid() || shared.IsReadOnly()) return;
    uint32_t dw = pendingDWriteCalls.fetch_add(1, std::memory_order_relaxed) + 1;
    if (glyphCount > 0) pendingGlyphs.fetch_add(glyphCount, std::memory_order_relaxed);
    if (dw == 1 || (dw & 31u) == 0) {
        FlushTelemetryNow();
    }
}

void HookRuntimeState::RecordD2dGpuCall(int64_t gpuQpcTicks) noexcept {
    PerfTelemetryRecordHookActivity(kPerfApiDirect2DGpu, 0, gpuQpcTicks);
}

void HookRuntimeState::RecordTitlebarCall(int64_t gpuQpcTicks) noexcept {
    PerfTelemetryRecordHookActivity(kPerfApiTitlebar, 0, gpuQpcTicks);
}

void HookRuntimeState::RecordExternalFreeTypeCall(uint32_t glyphCount) noexcept {
    PerfTelemetryRecordHookActivity(kPerfApiExtFreeType, 0, 0);
    if (!shared.IsValid() || shared.IsReadOnly()) return;
    uint32_t gdi = pendingGdiCalls.fetch_add(1, std::memory_order_relaxed) + 1;
    if (glyphCount > 0) pendingGlyphs.fetch_add(glyphCount, std::memory_order_relaxed);
    if (gdi == 1 || (gdi & 31u) == 0) {
        FlushTelemetryNow();
    }
}

void HookRuntimeState::RecordEbdtMirrorRedirect() noexcept {
    if (!shared.IsValid() || shared.IsReadOnly()) return;
    InterlockedIncrement64(&shared.Get()->totalEbdtMirrorRedirects);
}

void HookRuntimeState::RecordFaultAndTripBreaker(const wchar_t* site, DWORD exceptionCode) noexcept {
    // CRITICAL STACK-OVERFLOW SAFETY:
    // Trip the process circuit breaker atomically FIRST with zero stack/heap allocations.
    // If exceptionCode == EXCEPTION_STACK_OVERFLOW (0xC00000FD), the thread's guard page has
    // already been consumed; calling LogMessage/LogRenderFailure without _resetstkoflw() would
    // immediately probe past TEB->DeallocationStack in ntdll!__chkstk and crash with 0xC0000005!
    processCircuitBroken.store(true, std::memory_order_release);
    uint32_t count = faultCount.fetch_add(1, std::memory_order_relaxed) + 1;
    if (shared.IsValid() && !shared.IsReadOnly()) {
        InterlockedIncrement64(&shared.Get()->totalFaultFallbacks);
    }
    if (exceptionCode == EXCEPTION_STACK_OVERFLOW) {
        if (_resetstkoflw() == 0) {
            return;
        }
    }
    if (!HasSufficientStackHeadroom(24u * 1024u)) {
        return;
    }

    const wchar_t* safeSite = site ? site : L"unknown";
    LogMessage(L"CircuitBreaker", L"Exception 0x%08lX caught at %s (fault #%u). Process permanently reverted to Windows Native rendering.",
        exceptionCode, safeSite, count);

    wchar_t hexBuf[32]{};
    swprintf_s(hexBuf, L"0x%08lX", exceptionCode);
    std::wstring detail = std::wstring(L"SEH exception ") + hexBuf + L" at " + safeSite +
        L" (fault #" + std::to_wstring(count) + L"); circuit breaker tripped and process reverted to Windows Native rendering";
    LogRenderFailure(
        DiagLevel::Fault,
        L"FAULT",
        L"seh_circuit_breaker_tripped",
        safeSite,
        detail,
        0,
        0,
        exceptionCode,
        nullptr,
        shared.IsValid() ? &shared : nullptr,
        false);
}

} // namespace saeot::hook
