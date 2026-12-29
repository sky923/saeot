#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdint>
#include <cstddef>

namespace saeot {

// Dedicated cross-process performance telemetry shared memory.
// Kept strictly separate from SaeotSharedControl (904-byte ABI-locked control block)
// and implemented with zero static PE .tls, zero ole32.dll, zero pdh.dll, and zero dxgi.dll
// imports so saeot_hook64.dll / saeot_hook32.dll / saeot_hookarm64.dll retain all PE invariants.
inline constexpr wchar_t  kPerfMemGlobalName[]  = L"Global\\SaeotPerfTelemetry_v1";
inline constexpr wchar_t  kPerfMemLocalName[]   = L"Local\\SaeotPerfTelemetry_v1";
inline constexpr uint32_t kPerfTelemetryMagic   = 0x53505246u; // "SPRF"
inline constexpr uint32_t kPerfTelemetryVersion = 1u;
inline constexpr size_t   kPerfMaxProcessSlots  = 256u;

enum PerfHookModeTag : int32_t {
    kPerfModeUnknown          = 0,
    kPerfModeFull             = 1, // Full (GDI + DirectWrite + Direct2D + GDI+ + Titlebar)
    kPerfModeShellXamlSafe    = 2, // Windows 11 Shell/Settings XAML Safe (DirectWrite + GDI + GDI+)
    kPerfModeSafeFontOnly     = 3, // GPU Companion / CEF Safe Font-Only
    kPerfModeOfficeC2R        = 4, // Microsoft Office Click-to-Run Safe
    kPerfModeConsoleOnly      = 5, // PowerShell Console Compat
    kPerfModeExternalFreeType = 6, // External FreeType (Chromium/Electron/Qt/JetBrains)
    kPerfModeSelfTray         = 7, // Saeot Settings UI Self-Rendering
};

enum PerfRenderApiKind : int32_t {
    kPerfApiGdi         = 0,
    kPerfApiDirectWrite = 1,
    kPerfApiDirect2DGpu = 2,
    kPerfApiExtFreeType = 3,
    kPerfApiTitlebar    = 4,
};

// One 64-byte cache-line-aligned telemetry slot owned by a single hooked process.
// Eliminates cross-process cache-line contention on high-core-count hybrid CPUs
// and prevents live memory drift when a hooked process terminates unexpectedly.
struct alignas(64) SaeotPerfSlot {
    volatile LONG    pid;             // 0 = unoccupied slot
    volatile LONG    modeTag;         // PerfHookModeTag
    uint64_t         createTime100ns; // Process FILETIME creation stamp (prevents PID reuse collisions)
    volatile int64_t liveCacheBytes;  // Current live Saeot glyph + heap face cache bytes in this process
    volatile int64_t cpuQpcTicks;     // Cumulative QPC ticks spent inside Saeot FreeType & hook logic
    volatile int64_t gpuQpcTicks;     // Cumulative QPC ticks spent inside Saeot GPU-facing (D2D/DWrite/Titlebar) logic
    volatile int64_t ioReadBytes;     // Cumulative font-file & EBDT mirror I/O bytes read/mapped by Saeot
    volatile int64_t glyphHits;       // Cumulative glyph cache hits
    volatile int64_t glyphMisses;     // Cumulative glyph cache misses (FreeType rasterizations)
};
static_assert(sizeof(SaeotPerfSlot) == 64, "SaeotPerfSlot must occupy exactly one 64-byte cache line");

struct alignas(64) SaeotPerfSharedBlock {
    uint32_t         magic;
    uint32_t         version;
    int64_t          qpcFrequency;
    volatile int64_t overflowCpuQpcTicks;
    volatile int64_t overflowGpuQpcTicks;
    volatile int64_t overflowIoReadBytes;
    volatile int64_t overflowGlyphHits;
    volatile int64_t overflowGlyphMisses;
    volatile int64_t totalGdiRenderCalls;
    volatile int64_t totalDWriteRenderCalls;
    volatile int64_t totalD2dGpuCalls;
    volatile int64_t totalExtFreeTypeCalls;
    volatile int64_t totalTitlebarCalls;
    volatile int64_t lastFlushTickMs;
    uint64_t         reserved[2];
    SaeotPerfSlot    slots[kPerfMaxProcessSlots];
};

class PerfTelemetryHandle {
public:
    PerfTelemetryHandle() = default;
    ~PerfTelemetryHandle() { Close(); }

    PerfTelemetryHandle(const PerfTelemetryHandle&) = delete;
    PerfTelemetryHandle& operator=(const PerfTelemetryHandle&) = delete;

    // Creates or opens the shared telemetry mapping.
    // Pass non-null `customName` only for isolated unit tests.
    bool CreateOrOpen(bool readOnly = false, const wchar_t* customName = nullptr) noexcept;
    bool OpenExisting(bool readOnly = false, const wchar_t* customName = nullptr) noexcept;
    void Close() noexcept;

    bool IsValid() const noexcept { return m_view != nullptr && m_view->magic == kPerfTelemetryMagic; }
    bool IsReadOnly() const noexcept { return m_readOnly; }
    SaeotPerfSharedBlock* Get() noexcept { return m_view; }
    const SaeotPerfSharedBlock* Get() const noexcept { return m_view; }

private:
    HANDLE                m_mapping  = nullptr;
    SaeotPerfSharedBlock* m_view     = nullptr;
    bool                  m_readOnly = false;
};

// Queries a process's creation time as 100ns FILETIME ticks (0 on failure).
uint64_t QueryProcessCreateTime100nsQuick(DWORD pid) noexcept;

// Hook-side / engine-side process-local telemetry writers (lock-free, zero .tls, zero heap allocs).
void PerfTelemetryEnsureRegistered(PerfHookModeTag modeTag) noexcept;
void PerfTelemetrySetProcessMode(PerfHookModeTag modeTag) noexcept;
void PerfTelemetryUnregisterCurrentProcess() noexcept;
void PerfTelemetrySetLiveCacheBytes(int64_t bytes) noexcept;
void PerfTelemetryRecordGlyphHitBatched() noexcept;
void PerfTelemetryRecordRasterMiss(int64_t qpcTicks, int64_t liveCacheBytes) noexcept;
void PerfTelemetryRecordFontIoBytes(int64_t bytes) noexcept;
void PerfTelemetryRecordHookActivity(PerfRenderApiKind apiKind, int64_t cpuQpcTicks, int64_t gpuQpcTicks) noexcept;
void PerfTelemetryFlushLocalBatches() noexcept;

// Isolated unit-test binding: redirects current process's telemetry writers to a custom block
// (pass nullptr to restore default global/local mapping).
void PerfTelemetryBindForTest(SaeotPerfSharedBlock* block) noexcept;

} // namespace saeot
