#include "saeot_perf_ipc.h"
#include <sddl.h>
#include <atomic>

namespace saeot {

namespace {

// Allow SYSTEM, Administrators, Authenticated Users, AppContainer (AC), LPAC (S-1-15-2-2),
// and Everyone read+write access to telemetry counters with Untrusted mandatory label
// so sandboxed Chrome/Edge/UWP/WebView2 hooked processes can report their own cache/CPU ticks.
static bool CreatePerfTelemetrySD(PSECURITY_DESCRIPTOR* outSD, int saclLevel) noexcept {
    const wchar_t* sddl = nullptr;
    if (saclLevel == 0) {
        sddl = L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGW;;;AU)(A;;GRGW;;;AC)(A;;GRGW;;;S-1-15-2-2)(A;;GRGW;;;WD)S:(ML;;NW;;;S-1-16-0)";
    } else if (saclLevel == 1) {
        sddl = L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGW;;;AU)(A;;GRGW;;;AC)(A;;GRGW;;;S-1-15-2-2)(A;;GRGW;;;WD)S:(ML;;NW;;;LW)";
    } else {
        sddl = L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGW;;;AU)(A;;GRGW;;;AC)(A;;GRGW;;;S-1-15-2-2)(A;;GRGW;;;WD)";
    }
    return ConvertStringSecurityDescriptorToSecurityDescriptorW(
        sddl, SDDL_REVISION_1, outSD, nullptr) != FALSE;
}

static HANDLE CreatePerfMappingWithBestSD(const wchar_t* name, DWORD size, bool& outCreatedNew) noexcept {
    outCreatedNew = false;
    for (int level = 0; level <= 2; ++level) {
        PSECURITY_DESCRIPTOR sd = nullptr;
        SECURITY_ATTRIBUTES sa{};
        sa.nLength = sizeof(sa);
        sa.bInheritHandle = FALSE;
        if (CreatePerfTelemetrySD(&sd, level)) {
            sa.lpSecurityDescriptor = sd;
        }
        HANDLE h = CreateFileMappingW(INVALID_HANDLE_VALUE, sd ? &sa : nullptr, PAGE_READWRITE, 0, size, name);
        DWORD err = GetLastError();
        if (sd) LocalFree(sd);
        if (h != nullptr) {
            outCreatedNew = (err != ERROR_ALREADY_EXISTS);
            return h;
        }
        if (err == ERROR_ACCESS_DENIED && level == 2) {
            break;
        }
    }
    return nullptr;
}

static bool IsPidAliveQuick(DWORD pid, uint64_t expectedCreate100ns) noexcept {
    if (pid <= 4) return false;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) {
        // ERROR_ACCESS_DENIED means a protected/elevated process still exists!
        return GetLastError() == ERROR_ACCESS_DENIED;
    }
    DWORD code = 0;
    bool alive = (GetExitCodeProcess(h, &code) && code == STILL_ACTIVE);
    if (alive && expectedCreate100ns != 0) {
        FILETIME ftC{}, ftE{}, ftK{}, ftU{};
        if (GetProcessTimes(h, &ftC, &ftE, &ftK, &ftU)) {
            ULARGE_INTEGER u{};
            u.LowPart  = ftC.dwLowDateTime;
            u.HighPart = ftC.dwHighDateTime;
            if (u.QuadPart != 0 && u.QuadPart != expectedCreate100ns) {
                alive = false;
            }
        }
    }
    CloseHandle(h);
    return alive;
}

// Process-local state (trivially destructible atomics -> ZERO C++ atexit crash, ZERO PE .tls!)
static std::atomic<SaeotPerfSharedBlock*> g_testBoundBlock{ nullptr };
static std::atomic<HANDLE>                g_procMapping{ nullptr };
static std::atomic<SaeotPerfSharedBlock*> g_procView{ nullptr };
static std::atomic<int32_t>               g_procSlotIdx{ -1 };
static std::atomic<int32_t>               g_procModeTag{ kPerfModeUnknown };
static std::atomic<ULONGLONG>             g_lastOpenRetryTick{ 0 };
static std::atomic<int64_t>               g_pendingHits{ 0 };
static std::atomic<int64_t>               g_pendingGdiCalls{ 0 };
static std::atomic<int64_t>               g_pendingDwCalls{ 0 };
static std::atomic<int64_t>               g_pendingD2dCalls{ 0 };
static std::atomic<int64_t>               g_pendingExtFtCalls{ 0 };
static std::atomic<int64_t>               g_pendingTitlebarCalls{ 0 };
static std::atomic<int64_t>               g_pendingCpuTicks{ 0 };
static std::atomic<int64_t>               g_pendingGpuTicks{ 0 };
static std::atomic<int64_t>               g_lastLiveCacheBytes{ 0 };
static std::atomic<ULONGLONG>             g_lastFlushTick{ 0 };

static SaeotPerfSharedBlock* GetActiveWriterBlock(bool allowOpenRetry) noexcept {
    if (auto* tb = g_testBoundBlock.load(std::memory_order_acquire)) {
        return tb;
    }
    auto* v = g_procView.load(std::memory_order_acquire);
    if (v && v->magic == kPerfTelemetryMagic) {
        return v;
    }
    if (!allowOpenRetry) return nullptr;

    const ULONGLONG now = GetTickCount64();
    ULONGLONG prev = g_lastOpenRetryTick.load(std::memory_order_relaxed);
    if (prev != 0 && now >= prev && (now - prev) < 3000ULL) {
        return nullptr;
    }
    if (!g_lastOpenRetryTick.compare_exchange_strong(prev, now, std::memory_order_relaxed)) {
        return g_procView.load(std::memory_order_acquire);
    }

    const DWORD savedErr = GetLastError();
    HANDLE hm = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, kPerfMemGlobalName);
    if (!hm) {
        hm = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, kPerfMemLocalName);
    }
    if (hm) {
        auto* mapped = static_cast<SaeotPerfSharedBlock*>(
            MapViewOfFile(hm, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(SaeotPerfSharedBlock)));
        if (mapped && mapped->magic == kPerfTelemetryMagic) {
            HANDLE expectedH = nullptr;
            if (g_procMapping.compare_exchange_strong(expectedH, hm, std::memory_order_acq_rel)) {
                g_procView.store(mapped, std::memory_order_release);
                SetLastError(savedErr);
                return mapped;
            }
            UnmapViewOfFile(mapped);
        }
        CloseHandle(hm);
    }
    SetLastError(savedErr);
    return g_procView.load(std::memory_order_acquire);
}

static SaeotPerfSlot* AcquireOrGetCurrentSlot(SaeotPerfSharedBlock* blk) noexcept {
    if (!blk || blk->magic != kPerfTelemetryMagic) return nullptr;
    const LONG myPid = static_cast<LONG>(GetCurrentProcessId());
    int32_t idx = g_procSlotIdx.load(std::memory_order_acquire);
    if (idx >= 0 && idx < static_cast<int32_t>(kPerfMaxProcessSlots)) {
        SaeotPerfSlot& s = blk->slots[idx];
        if (s.pid == myPid) return &s;
    }

    const uint64_t myCreate = QueryProcessCreateTime100nsQuick(static_cast<DWORD>(myPid));
    const LONG mode = g_procModeTag.load(std::memory_order_relaxed);

    // Pass 1: find an already-owned slot or claim an empty slot (pid == 0)
    for (size_t i = 0; i < kPerfMaxProcessSlots; ++i) {
        SaeotPerfSlot& s = blk->slots[i];
        if (s.pid == myPid && (s.createTime100ns == 0 || s.createTime100ns == myCreate)) {
            if (mode != kPerfModeUnknown) InterlockedExchange(&s.modeTag, mode);
            g_procSlotIdx.store(static_cast<int32_t>(i), std::memory_order_release);
            return &s;
        }
    }
    for (size_t i = 0; i < kPerfMaxProcessSlots; ++i) {
        SaeotPerfSlot& s = blk->slots[i];
        if (s.pid == 0 && InterlockedCompareExchange(&s.pid, myPid, 0) == 0) {
            s.createTime100ns = myCreate;
            InterlockedExchange(&s.modeTag, mode);
            InterlockedExchange64(&s.liveCacheBytes, g_lastLiveCacheBytes.load(std::memory_order_relaxed));
            InterlockedExchange64(&s.cpuQpcTicks, 0);
            InterlockedExchange64(&s.gpuQpcTicks, 0);
            InterlockedExchange64(&s.ioReadBytes, 0);
            InterlockedExchange64(&s.glyphHits, 0);
            InterlockedExchange64(&s.glyphMisses, 0);
            g_procSlotIdx.store(static_cast<int32_t>(i), std::memory_order_release);
            return &s;
        }
    }

    // Pass 2: reclaim a dead process's slot
    for (size_t i = 0; i < kPerfMaxProcessSlots; ++i) {
        SaeotPerfSlot& s = blk->slots[i];
        const LONG otherPid = s.pid;
        if (otherPid > 4 && !IsPidAliveQuick(static_cast<DWORD>(otherPid), s.createTime100ns)) {
            if (InterlockedCompareExchange(&s.pid, myPid, otherPid) == otherPid) {
                s.createTime100ns = myCreate;
                InterlockedExchange(&s.modeTag, mode);
                InterlockedExchange64(&s.liveCacheBytes, g_lastLiveCacheBytes.load(std::memory_order_relaxed));
                InterlockedExchange64(&s.cpuQpcTicks, 0);
                InterlockedExchange64(&s.gpuQpcTicks, 0);
                InterlockedExchange64(&s.ioReadBytes, 0);
                InterlockedExchange64(&s.glyphHits, 0);
                InterlockedExchange64(&s.glyphMisses, 0);
                g_procSlotIdx.store(static_cast<int32_t>(i), std::memory_order_release);
                return &s;
            }
        }
    }
    return nullptr;
}

} // namespace

uint64_t QueryProcessCreateTime100nsQuick(DWORD pid) noexcept {
    if (pid <= 4) return 0ULL;
    HANDLE h = (pid == GetCurrentProcessId())
        ? GetCurrentProcess()
        : OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return 0ULL;
    FILETIME ftC{}, ftE{}, ftK{}, ftU{};
    uint64_t out = 0ULL;
    if (GetProcessTimes(h, &ftC, &ftE, &ftK, &ftU)) {
        ULARGE_INTEGER u{};
        u.LowPart  = ftC.dwLowDateTime;
        u.HighPart = ftC.dwHighDateTime;
        out = u.QuadPart;
    }
    if (pid != GetCurrentProcessId()) CloseHandle(h);
    return out;
}

bool PerfTelemetryHandle::CreateOrOpen(bool readOnly, const wchar_t* customName) noexcept {
    Close();
    const DWORD access = readOnly ? FILE_MAP_READ : (FILE_MAP_READ | FILE_MAP_WRITE);
    constexpr DWORD kSize = static_cast<DWORD>((sizeof(SaeotPerfSharedBlock) + 4095u) & ~4095u);

    bool createdNew = false;
    if (customName && customName[0]) {
        m_mapping = CreatePerfMappingWithBestSD(customName, kSize, createdNew);
        if (!m_mapping) {
            m_mapping = OpenFileMappingW(access, FALSE, customName);
        }
    } else {
        m_mapping = CreatePerfMappingWithBestSD(kPerfMemGlobalName, kSize, createdNew);
        if (!m_mapping) {
            m_mapping = OpenFileMappingW(access, FALSE, kPerfMemGlobalName);
            if (!m_mapping) {
                m_mapping = CreatePerfMappingWithBestSD(kPerfMemLocalName, kSize, createdNew);
            }
        }
    }
    if (!m_mapping) return false;

    m_view = static_cast<SaeotPerfSharedBlock*>(
        MapViewOfFile(m_mapping, access, 0, 0, sizeof(SaeotPerfSharedBlock)));
    if (!m_view) {
        Close();
        return false;
    }
    m_readOnly = readOnly;

    if (createdNew && !readOnly) {
        ZeroMemory(m_view, sizeof(SaeotPerfSharedBlock));
        LARGE_INTEGER freq{};
        QueryPerformanceFrequency(&freq);
        m_view->qpcFrequency = (freq.QuadPart > 0) ? freq.QuadPart : 10000000LL;
        m_view->version      = kPerfTelemetryVersion;
        MemoryBarrier();
        m_view->magic        = kPerfTelemetryMagic;
    }
    return m_view->magic == kPerfTelemetryMagic;
}

bool PerfTelemetryHandle::OpenExisting(bool readOnly, const wchar_t* customName) noexcept {
    Close();
    DWORD access = readOnly ? FILE_MAP_READ : (FILE_MAP_READ | FILE_MAP_WRITE);
    bool actualRo = readOnly;

    if (customName && customName[0]) {
        m_mapping = OpenFileMappingW(access, FALSE, customName);
        if (!m_mapping && !readOnly) {
            m_mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, customName);
            if (m_mapping) { access = FILE_MAP_READ; actualRo = true; }
        }
    } else {
        m_mapping = OpenFileMappingW(access, FALSE, kPerfMemGlobalName);
        if (!m_mapping && !readOnly) {
            m_mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, kPerfMemGlobalName);
            if (m_mapping) { access = FILE_MAP_READ; actualRo = true; }
        }
        if (!m_mapping) {
            access = readOnly ? FILE_MAP_READ : (FILE_MAP_READ | FILE_MAP_WRITE);
            actualRo = readOnly;
            m_mapping = OpenFileMappingW(access, FALSE, kPerfMemLocalName);
            if (!m_mapping && !readOnly) {
                m_mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, kPerfMemLocalName);
                if (m_mapping) { access = FILE_MAP_READ; actualRo = true; }
            }
        }
    }
    if (!m_mapping) return false;

    m_view = static_cast<SaeotPerfSharedBlock*>(
        MapViewOfFile(m_mapping, access, 0, 0, sizeof(SaeotPerfSharedBlock)));
    if (!m_view || m_view->magic != kPerfTelemetryMagic) {
        Close();
        return false;
    }
    m_readOnly = actualRo;
    return true;
}

void PerfTelemetryHandle::Close() noexcept {
    if (m_view) {
        UnmapViewOfFile(m_view);
        m_view = nullptr;
    }
    if (m_mapping) {
        CloseHandle(m_mapping);
        m_mapping = nullptr;
    }
    m_readOnly = false;
}

void PerfTelemetryEnsureRegistered(PerfHookModeTag modeTag) noexcept {
    if (modeTag != kPerfModeUnknown) {
        g_procModeTag.store(static_cast<int32_t>(modeTag), std::memory_order_relaxed);
    }
    if (auto* blk = GetActiveWriterBlock(true)) {
        if (auto* s = AcquireOrGetCurrentSlot(blk)) {
            if (modeTag != kPerfModeUnknown) {
                InterlockedExchange(&s->modeTag, static_cast<LONG>(modeTag));
            }
        }
    }
}

void PerfTelemetrySetProcessMode(PerfHookModeTag modeTag) noexcept {
    g_procModeTag.store(static_cast<int32_t>(modeTag), std::memory_order_relaxed);
    if (auto* blk = GetActiveWriterBlock(false)) {
        if (auto* s = AcquireOrGetCurrentSlot(blk)) {
            InterlockedExchange(&s->modeTag, static_cast<LONG>(modeTag));
        }
    }
}

void PerfTelemetryFlushLocalBatches() noexcept {
    auto* blk = GetActiveWriterBlock(false);
    if (!blk) return;

    const int64_t hits  = g_pendingHits.exchange(0, std::memory_order_relaxed);
    const int64_t cpu   = g_pendingCpuTicks.exchange(0, std::memory_order_relaxed);
    const int64_t gpu   = g_pendingGpuTicks.exchange(0, std::memory_order_relaxed);
    const int64_t gdi   = g_pendingGdiCalls.exchange(0, std::memory_order_relaxed);
    const int64_t dw    = g_pendingDwCalls.exchange(0, std::memory_order_relaxed);
    const int64_t d2d   = g_pendingD2dCalls.exchange(0, std::memory_order_relaxed);
    const int64_t extFt = g_pendingExtFtCalls.exchange(0, std::memory_order_relaxed);
    const int64_t tb    = g_pendingTitlebarCalls.exchange(0, std::memory_order_relaxed);

    if ((hits | cpu | gpu | gdi | dw | d2d | extFt | tb) == 0) return;

    if (auto* s = AcquireOrGetCurrentSlot(blk)) {
        if (hits > 0) InterlockedExchangeAdd64(&s->glyphHits, hits);
        if (cpu  > 0) InterlockedExchangeAdd64(&s->cpuQpcTicks, cpu);
        if (gpu  > 0) InterlockedExchangeAdd64(&s->gpuQpcTicks, gpu);
    } else {
        if (hits > 0) InterlockedExchangeAdd64(&blk->overflowGlyphHits, hits);
        if (cpu  > 0) InterlockedExchangeAdd64(&blk->overflowCpuQpcTicks, cpu);
        if (gpu  > 0) InterlockedExchangeAdd64(&blk->overflowGpuQpcTicks, gpu);
    }
    if (gdi   > 0) InterlockedExchangeAdd64(&blk->totalGdiRenderCalls, gdi);
    if (dw    > 0) InterlockedExchangeAdd64(&blk->totalDWriteRenderCalls, dw);
    if (d2d   > 0) InterlockedExchangeAdd64(&blk->totalD2dGpuCalls, d2d);
    if (extFt > 0) InterlockedExchangeAdd64(&blk->totalExtFreeTypeCalls, extFt);
    if (tb    > 0) InterlockedExchangeAdd64(&blk->totalTitlebarCalls, tb);
    InterlockedExchange64(&blk->lastFlushTickMs, static_cast<int64_t>(GetTickCount64()));
}

void PerfTelemetryUnregisterCurrentProcess() noexcept {
    PerfTelemetryFlushLocalBatches();
    auto* blk = GetActiveWriterBlock(false);
    const int32_t idx = g_procSlotIdx.exchange(-1, std::memory_order_acq_rel);
    if (blk && idx >= 0 && idx < static_cast<int32_t>(kPerfMaxProcessSlots)) {
        SaeotPerfSlot& s = blk->slots[idx];
        const LONG myPid = static_cast<LONG>(GetCurrentProcessId());
        if (s.pid == myPid) {
            InterlockedExchange64(&s.liveCacheBytes, 0);
            InterlockedCompareExchange(&s.pid, 0, myPid);
        }
    }
}

void PerfTelemetrySetLiveCacheBytes(int64_t bytes) noexcept {
    if (bytes < 0) bytes = 0;
    g_lastLiveCacheBytes.store(bytes, std::memory_order_relaxed);
    if (auto* blk = GetActiveWriterBlock(true)) {
        if (auto* s = AcquireOrGetCurrentSlot(blk)) {
            InterlockedExchange64(&s->liveCacheBytes, bytes);
        }
    }
}

void PerfTelemetryRecordGlyphHitBatched() noexcept {
    const int64_t cur = g_pendingHits.fetch_add(1, std::memory_order_relaxed) + 1;
    if ((cur & 63) == 0) {
        PerfTelemetryFlushLocalBatches();
    }
}

void PerfTelemetryRecordRasterMiss(int64_t qpcTicks, int64_t liveCacheBytes) noexcept {
    if (liveCacheBytes >= 0) {
        g_lastLiveCacheBytes.store(liveCacheBytes, std::memory_order_relaxed);
    }
    auto* blk = GetActiveWriterBlock(true);
    if (!blk) return;
    if (auto* s = AcquireOrGetCurrentSlot(blk)) {
        if (qpcTicks > 0) InterlockedExchangeAdd64(&s->cpuQpcTicks, qpcTicks);
        InterlockedIncrement64(&s->glyphMisses);
        if (liveCacheBytes >= 0) InterlockedExchange64(&s->liveCacheBytes, liveCacheBytes);
    } else {
        if (qpcTicks > 0) InterlockedExchangeAdd64(&blk->overflowCpuQpcTicks, qpcTicks);
        InterlockedIncrement64(&blk->overflowGlyphMisses);
    }
    const ULONGLONG now = GetTickCount64();
    ULONGLONG prev = g_lastFlushTick.load(std::memory_order_relaxed);
    if (now >= prev + 250ULL && g_lastFlushTick.compare_exchange_strong(prev, now, std::memory_order_relaxed)) {
        PerfTelemetryFlushLocalBatches();
    }
}

void PerfTelemetryRecordFontIoBytes(int64_t bytes) noexcept {
    if (bytes <= 0) return;
    auto* blk = GetActiveWriterBlock(true);
    if (!blk) return;
    if (auto* s = AcquireOrGetCurrentSlot(blk)) {
        InterlockedExchangeAdd64(&s->ioReadBytes, bytes);
    } else {
        InterlockedExchangeAdd64(&blk->overflowIoReadBytes, bytes);
    }
    InterlockedExchange64(&blk->lastFlushTickMs, static_cast<int64_t>(GetTickCount64()));
}

void PerfTelemetryRecordHookActivity(PerfRenderApiKind apiKind, int64_t cpuQpcTicks, int64_t gpuQpcTicks) noexcept {
    if (cpuQpcTicks > 0) g_pendingCpuTicks.fetch_add(cpuQpcTicks, std::memory_order_relaxed);
    if (gpuQpcTicks > 0) g_pendingGpuTicks.fetch_add(gpuQpcTicks, std::memory_order_relaxed);

    int64_t cnt = 0;
    switch (apiKind) {
        case kPerfApiGdi:         cnt = g_pendingGdiCalls.fetch_add(1, std::memory_order_relaxed) + 1; break;
        case kPerfApiDirectWrite: cnt = g_pendingDwCalls.fetch_add(1, std::memory_order_relaxed) + 1; break;
        case kPerfApiDirect2DGpu: cnt = g_pendingD2dCalls.fetch_add(1, std::memory_order_relaxed) + 1; break;
        case kPerfApiExtFreeType: cnt = g_pendingExtFtCalls.fetch_add(1, std::memory_order_relaxed) + 1; break;
        case kPerfApiTitlebar:    cnt = g_pendingTitlebarCalls.fetch_add(1, std::memory_order_relaxed) + 1; break;
    }

    if (cnt == 1 || (cnt & 31) == 0) {
        PerfTelemetryFlushLocalBatches();
    } else {
        const ULONGLONG now = GetTickCount64();
        ULONGLONG prev = g_lastFlushTick.load(std::memory_order_relaxed);
        if (now >= prev + 250ULL && g_lastFlushTick.compare_exchange_strong(prev, now, std::memory_order_relaxed)) {
            PerfTelemetryFlushLocalBatches();
        }
    }
}

void PerfTelemetryBindForTest(SaeotPerfSharedBlock* block) noexcept {
    PerfTelemetryFlushLocalBatches();
    g_procSlotIdx.store(-1, std::memory_order_release);
    g_pendingHits.store(0, std::memory_order_relaxed);
    g_pendingCpuTicks.store(0, std::memory_order_relaxed);
    g_pendingGpuTicks.store(0, std::memory_order_relaxed);
    g_pendingGdiCalls.store(0, std::memory_order_relaxed);
    g_pendingDwCalls.store(0, std::memory_order_relaxed);
    g_pendingD2dCalls.store(0, std::memory_order_relaxed);
    g_pendingExtFtCalls.store(0, std::memory_order_relaxed);
    g_pendingTitlebarCalls.store(0, std::memory_order_relaxed);
    g_lastLiveCacheBytes.store(0, std::memory_order_relaxed);
    g_testBoundBlock.store(block, std::memory_order_release);
}

} // namespace saeot
