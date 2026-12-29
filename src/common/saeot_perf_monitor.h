#pragma once

#include "saeot_perf_ipc.h"
#include "saeot_updater.h"

#include <cstdint>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

namespace saeot {

inline constexpr size_t kPerfHistoryCapacity = 60u;

struct SaeotGpuAdapterSpec {
    std::wstring name;
    uint64_t     dedicatedVramMB = 0;
    uint64_t     sharedMemMB     = 0;
    uint32_t     vendorId        = 0;
    bool         isSoftware      = false;
};

struct SaeotMonitorSpec {
    std::wstring deviceName;
    int          widthPx   = 0;
    int          heightPx  = 0;
    int          refreshHz = 60;
    int          dpi       = 96;
    int          scalePct  = 100;
    bool         isPrimary = false;
};

struct SaeotSystemSpecs {
    std::wstring cpuName;
    int          cpuPhysicalCores = 0;
    int          cpuLogicalCores  = 0;
    int          cpuPCores        = 0; // >0 on Intel Hybrid P/E CPUs
    int          cpuECores        = 0;
    uint32_t     cpuBaseMhz       = 0;

    uint64_t     ramTotalBytes     = 0;
    uint64_t     ramTotalMB        = 0;
    uint64_t     ramAvailableMB    = 0;

    std::wstring osDisplayName;
    std::wstring osArch;
    uint32_t     osBuild = 0;
    uint32_t     osUbr   = 0;

    std::vector<SaeotGpuAdapterSpec> gpus;
    std::vector<SaeotMonitorSpec>    monitors;

    size_t       glyphCacheCapPerProc = 8192u;
    std::wstring saeotVersion;
    std::wstring saeotChannel;
};

struct SaeotAffectedProcessInfo {
    DWORD           pid              = 0;
    std::wstring    procName;
    std::wstring    arch;
    std::wstring    imagePath;
    std::wstring    windowTitle;
    bool            isCoreProcess    = false;
    PerfHookModeTag modeTag          = kPerfModeUnknown;

    // Strictly Saeot-scoped per-process resource figures:
    //   - Core processes: exact process CPU%, GPU%, Working Set KB, I/O KB/s
    //   - Hooked processes: exact Saeot hook CPU%, Saeot hook GPU pipeline%, Saeot glyph/face cache KB, Saeot font I/O KB/s
    double          saeotCpuPct      = 0.0;
    double          saeotGpuPct      = 0.0;
    double          saeotMemKB       = 0.0;
    double          saeotIoKBs       = 0.0;
    double          hostWorkingSetMB = 0.0;
    double          glyphHitRatePct  = -1.0; // -1 if no glyph lookups yet
};

struct SaeotPerfSnapshot {
    uint64_t timestampMs = 0;
    double   dtSeconds   = 1.0;

    // Strictly Saeot-scoped Memory (Core processes + Hooked glyph/face caches)
    double   totalMemMB     = 0.0;
    double   coreMemMB      = 0.0;
    double   hookCacheMemMB = 0.0;
    double   memSharePct    = 0.0; // % of total physical system RAM
    double   memDeltaKBs    = 0.0; // Signed real-time change rate (KB/s)

    // Strictly Saeot-scoped I/O (Core process R/W/Other + Hooked font/mirror reads)
    double   totalIoKBs     = 0.0;
    double   coreIoKBs      = 0.0;
    double   hookIoKBs      = 0.0;
    double   ioDeltaKBs     = 0.0; // Signed change rate (KB/s delta vs previous sample)

    // Strictly Saeot-scoped CPU (Core process CPU + Hooked FreeType/hook logic CPU)
    double   totalCpuPct    = 0.0;
    double   coreCpuPct     = 0.0;
    double   hookCpuPct     = 0.0;

    // Strictly Saeot-scoped GPU (Core process PDH GPU + Hooked D2D/DWrite/Titlebar GPU pipeline)
    double   totalGpuPct    = 0.0;
    double   coreGpuPct     = 0.0;
    double   hookGpuPct     = 0.0;
    double   coreVramMB     = 0.0;
    bool     pdhGpuAvailable = false;

    // Engine live counters
    double   glyphHitRatePct   = 0.0;
    double   glyphOpsPerSec    = 0.0;
    double   renderCallsPerSec = 0.0;
    size_t   coreProcessCount   = 0;
    size_t   hookedProcessCount = 0;

    // Rolling histories (oldest -> newest, up to kPerfHistoryCapacity samples)
    std::vector<double> histMemSharePct;
    std::vector<double> histMemDeltaKBs;
    std::vector<double> histIoTotalKBs;
    std::vector<double> histIoDeltaKBs;
    std::vector<double> histCpuTotalPct;
    std::vector<double> histGpuTotalPct;

    std::vector<SaeotAffectedProcessInfo> processes;
};

// Queries live hardware/OS/multi-monitor/Saeot specifications (CPU P/E cores, GPUs via DXGI, RAM, OS, monitors).
SaeotSystemSpecs QuerySaeotSystemSpecs();

// Real-time Saeot-scoped resource & performance monitor (safe to run on a background worker thread).
class SaeotPerfMonitor {
public:
    SaeotPerfMonitor();
    ~SaeotPerfMonitor();

    SaeotPerfMonitor(const SaeotPerfMonitor&) = delete;
    SaeotPerfMonitor& operator=(const SaeotPerfMonitor&) = delete;

    // Optional custom telemetry block name for isolated unit tests.
    void SetCustomTelemetryName(const std::wstring& name);

    // Resets rolling history & baselines.
    void Reset();

    // Takes a live Saeot-scoped performance sample and appends to rolling history.
    // Pass `refreshProcessList=true` when the affected process list should also be re-enumerated.
    SaeotPerfSnapshot SampleNow(bool refreshProcessList = true);

private:
    struct PdhGpuState;
    struct ProcPrevSample {
        uint64_t cpu100ns = 0;
        uint64_t ioBytes  = 0;
    };
    struct SlotPrevSample {
        uint64_t createTime100ns = 0;
        int64_t  cpuQpcTicks     = 0;
        int64_t  gpuQpcTicks     = 0;
        int64_t  ioReadBytes     = 0;
        int64_t  glyphHits       = 0;
        int64_t  glyphMisses     = 0;
    };

    void EnsurePdhInitialized();
    void ShutdownPdh();
    void SamplePdhGpuByPid(
        std::unordered_map<DWORD, double>& outGpuUtilPct,
        std::unordered_map<DWORD, double>& outVramMB,
        bool& outAvailable);

    PerfTelemetryHandle m_telemetry;
    std::wstring        m_customTelemetryName;
    PdhGpuState*        m_pdh = nullptr;
    bool                m_pdhInitAttempted = false;

    uint64_t            m_totalRamBytes  = 0;
    int                 m_logicalCpus    = 1;
    uint64_t            m_prevSampleMs   = 0;
    bool                m_hasPrevSample  = false;
    double              m_prevTotalMemBytes = 0.0;
    double              m_prevTotalIoKBs    = 0.0;
    int64_t             m_prevOverflowCpu   = 0;
    int64_t             m_prevOverflowGpu   = 0;
    int64_t             m_prevOverflowIo    = 0;
    int64_t             m_prevOverflowHits  = 0;
    int64_t             m_prevOverflowMiss  = 0;
    int64_t             m_prevRenderCalls   = 0;

    std::unordered_map<DWORD, ProcPrevSample> m_prevCoreProcs;
    std::unordered_map<DWORD, SlotPrevSample> m_prevSlots;
    std::vector<HookedProcessEntry>           m_cachedHookedList;
    uint64_t                                  m_lastHookEnumMs = 0;

    std::deque<double> m_histMemSharePct;
    std::deque<double> m_histMemDeltaKBs;
    std::deque<double> m_histIoTotalKBs;
    std::deque<double> m_histIoDeltaKBs;
    std::deque<double> m_histCpuTotalPct;
    std::deque<double> m_histGpuTotalPct;
};

struct PerfChartSeriesSpec {
    const std::vector<double>* values = nullptr;
    uint8_t r = 59;
    uint8_t g = 130;
    uint8_t b = 246;
    bool    fillArea = true;
    bool    signedAroundZero = false;
    double  minValue = 0.0;
    double  maxValue = 100.0;
};

// Renders a crisp, anti-aliased real-time performance chart into premultiplied BGRA pixels
// suitable for WinUI 3 WriteableBitmap (supports 1 or 2 overlaid series, Dark/Light themes, HiDPI).
void RenderPerfChartBGRA(
    int widthPx,
    int heightPx,
    double dpiScale,
    bool darkMode,
    const PerfChartSeriesSpec& primary,
    const PerfChartSeriesSpec* secondary,
    std::vector<uint8_t>& outPremulBgra);

} // namespace saeot
