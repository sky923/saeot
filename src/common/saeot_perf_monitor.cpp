#include "saeot_perf_monitor.h"
#include "saeot_shared.h"
#include "saeot_version.h"

#include <dxgi.h>
#include <psapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <unordered_set>

namespace saeot {

namespace {

std::wstring TrimWide(std::wstring s) {
    while (!s.empty() && iswspace(s.front())) s.erase(s.begin());
    while (!s.empty() && iswspace(s.back())) s.pop_back();
    return s;
}

std::wstring ToLowerW(std::wstring s) {
    for (wchar_t& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}

std::wstring ReadRegString(HKEY root, const wchar_t* subKey, const wchar_t* valName) {
    HKEY hk = nullptr;
    if (RegOpenKeyExW(root, subKey, 0, KEY_READ | KEY_WOW64_64KEY, &hk) != ERROR_SUCCESS) {
        if (RegOpenKeyExW(root, subKey, 0, KEY_READ, &hk) != ERROR_SUCCESS) return {};
    }
    DWORD type = 0, sz = 0;
    std::wstring out;
    if (RegQueryValueExW(hk, valName, nullptr, &type, nullptr, &sz) == ERROR_SUCCESS &&
        (type == REG_SZ || type == REG_EXPAND_SZ) && sz >= sizeof(wchar_t)) {
        out.resize(sz / sizeof(wchar_t), L'\0');
        if (RegQueryValueExW(hk, valName, nullptr, &type, reinterpret_cast<LPBYTE>(out.data()), &sz) == ERROR_SUCCESS) {
            while (!out.empty() && out.back() == L'\0') out.pop_back();
        } else {
            out.clear();
        }
    }
    RegCloseKey(hk);
    return TrimWide(out);
}

DWORD ReadRegDword(HKEY root, const wchar_t* subKey, const wchar_t* valName, DWORD defVal = 0) {
    HKEY hk = nullptr;
    if (RegOpenKeyExW(root, subKey, 0, KEY_READ | KEY_WOW64_64KEY, &hk) != ERROR_SUCCESS) {
        if (RegOpenKeyExW(root, subKey, 0, KEY_READ, &hk) != ERROR_SUCCESS) return defVal;
    }
    DWORD val = defVal, type = 0, sz = sizeof(val);
    if (RegQueryValueExW(hk, valName, nullptr, &type, reinterpret_cast<LPBYTE>(&val), &sz) != ERROR_SUCCESS ||
        type != REG_DWORD) {
        val = defVal;
    }
    RegCloseKey(hk);
    return val;
}

size_t ComputeMonitorCacheCap(int monitorCount) noexcept {
    const int clamped = std::clamp(monitorCount, 1, 16);
    const size_t rec = 4096u + static_cast<size_t>(clamped) * 4096u;
    return std::clamp<size_t>(rec, 8192u, 32768u);
}

bool IsSaeotCoreExeNameLower(const std::wstring& lower) noexcept {
    return lower == L"saeot_svc.exe" ||
           lower == L"saeot_tray.exe" ||
           lower == L"saeot_helper32.exe" ||
           lower == L"saeot_cli.exe" ||
           lower == L"saeot_setup.exe";
}

int SaeotCoreProcessSortRank(const std::wstring& lower) noexcept {
    if (lower == L"saeot_svc.exe")      return 0;
    if (lower == L"saeot_tray.exe")     return 1;
    if (lower == L"saeot_helper32.exe") return 2;
    if (lower == L"saeot_cli.exe")      return 3;
    if (lower == L"saeot_setup.exe")    return 4;
    return 5;
}

std::unordered_map<DWORD, std::wstring> CollectWindowTitlesForPids(const std::unordered_set<DWORD>& targetPids) {
    struct Ctx {
        const std::unordered_set<DWORD>* pids;
        std::unordered_map<DWORD, std::wstring> titles;
    } ctx{ &targetPids, {} };
    if (targetPids.empty()) return ctx.titles;

    EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        auto* c = reinterpret_cast<Ctx*>(lp);
        if (!IsWindowVisible(hwnd)) return TRUE;
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (c->pids->find(pid) == c->pids->end()) return TRUE;
        if (c->titles.find(pid) != c->titles.end()) return TRUE;
        wchar_t buf[256]{};
        const int len = GetWindowTextW(hwnd, buf, _countof(buf));
        if (len > 0) {
            c->titles.emplace(pid, std::wstring(buf, static_cast<size_t>(len)));
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));
    return ctx.titles;
}

std::wstring QueryProcessArchTag(HANDLE hProc) noexcept {
    using FnIsWow64Process2 = BOOL(WINAPI*)(HANDLE, USHORT*, USHORT*);
    static FnIsWow64Process2 pWow2 = reinterpret_cast<FnIsWow64Process2>(
        GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "IsWow64Process2"));
    if (pWow2) {
        USHORT procMach = 0, nativeMach = 0;
        if (pWow2(hProc, &procMach, &nativeMach)) {
            if (procMach == IMAGE_FILE_MACHINE_UNKNOWN) {
                if (nativeMach == IMAGE_FILE_MACHINE_ARM64) return L"arm64";
                if (nativeMach == IMAGE_FILE_MACHINE_AMD64) return L"x64";
                return L"x86";
            }
            if (procMach == IMAGE_FILE_MACHINE_I386)  return L"x86";
            if (procMach == IMAGE_FILE_MACHINE_AMD64) return L"x64";
            if (procMach == IMAGE_FILE_MACHINE_ARM64) return L"arm64";
        }
    }
    BOOL isWow = FALSE;
    if (IsWow64Process(hProc, &isWow) && isWow) return L"x86";
#if defined(_M_ARM64)
    return L"arm64";
#elif defined(_WIN64)
    return L"x64";
#else
    return L"x86";
#endif
}

bool QueryProcessCounters(
    DWORD pid,
    uint64_t& outCpu100ns,
    uint64_t& outWorkingSetBytes,
    uint64_t& outPrivateBytes,
    uint64_t& outIoBytes,
    std::wstring* outArch = nullptr,
    std::wstring* outImagePath = nullptr) noexcept
{
    outCpu100ns = 0;
    outWorkingSetBytes = 0;
    outPrivateBytes = 0;
    outIoBytes = 0;
    if (pid <= 4) return false;

    HANDLE h = (pid == GetCurrentProcessId())
        ? GetCurrentProcess()
        : OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    bool needClose = (pid != GetCurrentProcessId());
    if (!h && needClose) {
        h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    }
    if (!h) return false;

    FILETIME ftC{}, ftE{}, ftK{}, ftU{};
    if (GetProcessTimes(h, &ftC, &ftE, &ftK, &ftU)) {
        ULARGE_INTEGER k{}, u{};
        k.LowPart = ftK.dwLowDateTime; k.HighPart = ftK.dwHighDateTime;
        u.LowPart = ftU.dwLowDateTime; u.HighPart = ftU.dwHighDateTime;
        outCpu100ns = k.QuadPart + u.QuadPart;
    }

    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    if (K32GetProcessMemoryInfo(h, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc))) {
        outWorkingSetBytes = static_cast<uint64_t>(pmc.WorkingSetSize);
        outPrivateBytes    = static_cast<uint64_t>(pmc.PrivateUsage);
    }

    IO_COUNTERS ioc{};
    if (GetProcessIoCounters(h, &ioc)) {
        outIoBytes = ioc.ReadTransferCount + ioc.WriteTransferCount + ioc.OtherTransferCount;
    }

    if (outArch) {
        *outArch = QueryProcessArchTag(h);
    }
    if (outImagePath) {
        wchar_t buf[MAX_PATH * 2]{};
        DWORD len = _countof(buf);
        if (QueryFullProcessImageNameW(h, 0, buf, &len) && len > 0) {
            outImagePath->assign(buf, len);
        }
    }

    if (needClose) CloseHandle(h);
    return true;
}

void PushHistorySample(std::deque<double>& dq, double val) {
    if (!std::isfinite(val)) val = 0.0;
    dq.push_back(val);
    while (dq.size() > kPerfHistoryCapacity) dq.pop_front();
}

// Parse PID from PDH GPU instance name like "pid_12345_luid_0x00000000_0x00012345_phys_0_eng_0_engtype_3D"
bool ParsePdhGpuInstancePid(const wchar_t* name, DWORD& outPid) noexcept {
    if (!name) return false;
    if (_wcsnicmp(name, L"pid_", 4) != 0) return false;
    const wchar_t* p = name + 4;
    if (!iswdigit(*p)) return false;
    unsigned long val = 0;
    while (iswdigit(*p)) {
        val = val * 10ul + static_cast<unsigned long>(*p - L'0');
        ++p;
    }
    if (*p != L'_' && *p != L'\0') return false;
    outPid = static_cast<DWORD>(val);
    return outPid > 0;
}

} // namespace

// ============================================================================
// Dynamic PDH GPU Telemetry Bridge (zero static pdh.dll dependency!)
// ============================================================================
struct SaeotPerfMonitor::PdhGpuState {
    using PDH_HQUERY_T   = HANDLE;
    using PDH_HCOUNTER_T = HANDLE;
    struct PDH_FMT_COUNTERVALUE_T {
        DWORD CStatus;
        union {
            LONG     longValue;
            double   doubleValue;
            LONGLONG largeValue;
            LPCSTR   AnsiStringValue;
            LPCWSTR  WideStringValue;
        };
    };
    struct PDH_FMT_COUNTERVALUE_ITEM_W_T {
        LPWSTR                 szName;
        PDH_FMT_COUNTERVALUE_T FmtValue;
    };

    using FnPdhOpenQueryW                 = LONG(WINAPI*)(LPCWSTR, DWORD_PTR, PDH_HQUERY_T*);
    using FnPdhAddEnglishCounterW         = LONG(WINAPI*)(PDH_HQUERY_T, LPCWSTR, DWORD_PTR, PDH_HCOUNTER_T*);
    using FnPdhCollectQueryData           = LONG(WINAPI*)(PDH_HQUERY_T);
    using FnPdhGetFormattedCounterArrayW  = LONG(WINAPI*)(PDH_HCOUNTER_T, DWORD, LPDWORD, LPDWORD, PDH_FMT_COUNTERVALUE_ITEM_W_T*);
    using FnPdhCloseQuery                 = LONG(WINAPI*)(PDH_HQUERY_T);

    static constexpr DWORD kPdhFmtDouble   = 0x00000200u;
    static constexpr DWORD kPdhFmtNoCap100 = 0x00008000u;
    static constexpr LONG  kPdhMoreData    = static_cast<LONG>(0x800007D2L);

    HMODULE                        hPdh        = nullptr;
    PDH_HQUERY_T                   query       = nullptr;
    PDH_HCOUNTER_T                 ctrGpuEng   = nullptr;
    PDH_HCOUNTER_T                 ctrGpuVram  = nullptr;
    FnPdhOpenQueryW                pOpen       = nullptr;
    FnPdhAddEnglishCounterW        pAddEng     = nullptr;
    FnPdhCollectQueryData          pCollect    = nullptr;
    FnPdhGetFormattedCounterArrayW pGetArr     = nullptr;
    FnPdhCloseQuery                pClose      = nullptr;
    bool                           primed      = false;
    std::vector<uint8_t>           scratchBuf;
};

SaeotSystemSpecs QuerySaeotSystemSpecs() {
    SaeotSystemSpecs sp{};
    sp.saeotVersion = kAppVersionW;
    sp.saeotChannel = kAppIsBetaBuild ? L"Beta" : L"Release";

    // 1. CPU brand, base clock & Hybrid P/E core topology
    sp.cpuName = ReadRegString(
        HKEY_LOCAL_MACHINE,
        L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
        L"ProcessorNameString");
    sp.cpuBaseMhz = ReadRegDword(
        HKEY_LOCAL_MACHINE,
        L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
        L"~MHz", 0);

    SYSTEM_INFO si{};
    GetNativeSystemInfo(&si);
    sp.cpuLogicalCores = static_cast<int>(std::max<DWORD>(1, si.dwNumberOfProcessors));
    switch (si.wProcessorArchitecture) {
        case PROCESSOR_ARCHITECTURE_AMD64: sp.osArch = L"x64"; break;
        case PROCESSOR_ARCHITECTURE_ARM64: sp.osArch = L"ARM64"; break;
        case PROCESSOR_ARCHITECTURE_INTEL: sp.osArch = L"x86"; break;
        default:                           sp.osArch = L"Unknown"; break;
    }

    DWORD bufLen = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &bufLen);
    if (bufLen > 0) {
        std::vector<uint8_t> buf(bufLen);
        if (GetLogicalProcessorInformationEx(
                RelationProcessorCore,
                reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf.data()),
                &bufLen)) {
            int phys = 0;
            std::unordered_map<BYTE, int> effCounts;
            size_t off = 0;
            while (off + sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX) <= bufLen) {
                auto* info = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buf.data() + off);
                if (info->Size == 0) break;
                if (info->Relationship == RelationProcessorCore) {
                    ++phys;
                    effCounts[info->Processor.EfficiencyClass]++;
                }
                off += info->Size;
            }
            sp.cpuPhysicalCores = phys;
            if (effCounts.size() >= 2) {
                BYTE maxEff = 0;
                for (const auto& kv : effCounts) {
                    if (kv.first > maxEff) maxEff = kv.first;
                }
                sp.cpuPCores = effCounts[maxEff];
                sp.cpuECores = phys - sp.cpuPCores;
            }
        }
    }
    if (sp.cpuPhysicalCores <= 0) sp.cpuPhysicalCores = sp.cpuLogicalCores;

    // 2. Physical RAM
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms)) {
        sp.ramTotalBytes  = static_cast<uint64_t>(ms.ullTotalPhys);
        sp.ramTotalMB     = static_cast<uint64_t>(ms.ullTotalPhys / (1024ULL * 1024ULL));
        sp.ramAvailableMB = static_cast<uint64_t>(ms.ullAvailPhys / (1024ULL * 1024ULL));
    }

    // 3. Windows OS Version & Build
    std::wstring prodName = ReadRegString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"ProductName");
    std::wstring dispVer  = ReadRegString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"DisplayVersion");
    std::wstring buildStr = ReadRegString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"CurrentBuildNumber");
    sp.osBuild = buildStr.empty() ? 0u : static_cast<uint32_t>(_wtoi(buildStr.c_str()));
    sp.osUbr   = ReadRegDword(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"UBR", 0);
    if (sp.osBuild >= 22000u) {
        const size_t pos10 = prodName.find(L"Windows 10");
        if (pos10 != std::wstring::npos) {
            prodName.replace(pos10, 10, L"Windows 11");
        }
    }
    if (prodName.empty()) prodName = (sp.osBuild >= 22000u) ? L"Windows 11" : L"Windows 10";
    sp.osDisplayName = prodName;
    if (!dispVer.empty()) sp.osDisplayName += L" " + dispVer;
    if (sp.osBuild > 0) {
        sp.osDisplayName += L" (Build " + std::to_wstring(sp.osBuild);
        if (sp.osUbr > 0) sp.osDisplayName += L"." + std::to_wstring(sp.osUbr);
        sp.osDisplayName += L")";
    }

    // 4. GPU Adapters via dynamically loaded dxgi.dll (zero static import!)
    if (HMODULE hDxgi = LoadLibraryW(L"dxgi.dll")) {
        using FnCreateDXGIFactory1 = HRESULT(WINAPI*)(REFIID, void**);
        auto pCreate = reinterpret_cast<FnCreateDXGIFactory1>(GetProcAddress(hDxgi, "CreateDXGIFactory1"));
        if (pCreate) {
            IDXGIFactory1* factory = nullptr;
            if (SUCCEEDED(pCreate(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory))) && factory) {
                std::vector<SaeotGpuAdapterSpec> swFallback;
                for (UINT i = 0; i < 16; ++i) {
                    IDXGIAdapter1* adp = nullptr;
                    if (factory->EnumAdapters1(i, &adp) == DXGI_ERROR_NOT_FOUND || !adp) break;
                    DXGI_ADAPTER_DESC1 desc{};
                    if (SUCCEEDED(adp->GetDesc1(&desc))) {
                        SaeotGpuAdapterSpec g{};
                        g.name            = TrimWide(desc.Description);
                        g.dedicatedVramMB = static_cast<uint64_t>(desc.DedicatedVideoMemory / (1024ULL * 1024ULL));
                        g.sharedMemMB     = static_cast<uint64_t>(desc.SharedSystemMemory / (1024ULL * 1024ULL));
                        g.vendorId        = desc.VendorId;
                        g.isSoftware      = (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
                        if (g.isSoftware) swFallback.push_back(std::move(g));
                        else              sp.gpus.push_back(std::move(g));
                    }
                    adp->Release();
                }
                if (sp.gpus.empty() && !swFallback.empty()) {
                    sp.gpus.push_back(std::move(swFallback.front()));
                }
                factory->Release();
            }
        }
        FreeLibrary(hDxgi);
    }

    // 5. Multi-Monitor Topology (resolution, refresh Hz, per-monitor DPI scale %)
    using FnGetDpiForMonitor = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
    HMODULE hShcore = LoadLibraryW(L"shcore.dll");
    FnGetDpiForMonitor pGetMonDpi = hShcore
        ? reinterpret_cast<FnGetDpiForMonitor>(GetProcAddress(hShcore, "GetDpiForMonitor"))
        : nullptr;

    struct MonEnumCtx {
        std::vector<SaeotMonitorSpec>* out;
        FnGetDpiForMonitor             pGetDpi;
    };
    MonEnumCtx mctx{ &sp.monitors, pGetMonDpi };
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR hMon, HDC, LPRECT, LPARAM lp) -> BOOL {
        auto* c = reinterpret_cast<MonEnumCtx*>(lp);
        MONITORINFOEXW mi{};
        mi.cbSize = sizeof(mi);
        if (!GetMonitorInfoW(hMon, &mi)) return TRUE;

        SaeotMonitorSpec m{};
        m.deviceName = mi.szDevice;
        m.isPrimary  = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
        m.widthPx    = mi.rcMonitor.right - mi.rcMonitor.left;
        m.heightPx   = mi.rcMonitor.bottom - mi.rcMonitor.top;

        DEVMODEW dm{};
        dm.dmSize = sizeof(dm);
        if (EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm)) {
            if (dm.dmPelsWidth > 0 && dm.dmPelsHeight > 0) {
                m.widthPx  = static_cast<int>(dm.dmPelsWidth);
                m.heightPx = static_cast<int>(dm.dmPelsHeight);
            }
            if (dm.dmDisplayFrequency > 0) {
                m.refreshHz = static_cast<int>(dm.dmDisplayFrequency);
            }
        }

        UINT dx = 96, dy = 96;
        if (c->pGetDpi && SUCCEEDED(c->pGetDpi(hMon, 0 /*MDT_EFFECTIVE_DPI*/, &dx, &dy)) && dx >= 72) {
            m.dpi      = static_cast<int>(dx);
            m.scalePct = static_cast<int>(std::lround((static_cast<double>(dx) * 100.0) / 96.0));
        } else {
            m.dpi      = static_cast<int>(GetDpiForSystem());
            if (m.dpi < 72) m.dpi = 96;
            m.scalePct = static_cast<int>(std::lround((static_cast<double>(m.dpi) * 100.0) / 96.0));
        }
        c->out->push_back(std::move(m));
        return TRUE;
    }, reinterpret_cast<LPARAM>(&mctx));

    if (hShcore) FreeLibrary(hShcore);

    std::sort(sp.monitors.begin(), sp.monitors.end(), [](const SaeotMonitorSpec& a, const SaeotMonitorSpec& b) {
        if (a.isPrimary != b.isPrimary) return a.isPrimary > b.isPrimary;
        return a.deviceName < b.deviceName;
    });
    sp.glyphCacheCapPerProc = ComputeMonitorCacheCap(static_cast<int>(std::max<size_t>(1u, sp.monitors.size())));
    return sp;
}

SaeotPerfMonitor::SaeotPerfMonitor() {
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms) && ms.ullTotalPhys > 0) {
        m_totalRamBytes = static_cast<uint64_t>(ms.ullTotalPhys);
    } else {
        m_totalRamBytes = 16ULL * 1024ULL * 1024ULL * 1024ULL;
    }
    SYSTEM_INFO si{};
    GetNativeSystemInfo(&si);
    m_logicalCpus = static_cast<int>(std::max<DWORD>(1, si.dwNumberOfProcessors));
}

SaeotPerfMonitor::~SaeotPerfMonitor() {
    ShutdownPdh();
    m_telemetry.Close();
}

void SaeotPerfMonitor::SetCustomTelemetryName(const std::wstring& name) {
    m_customTelemetryName = name;
    m_telemetry.Close();
}

void SaeotPerfMonitor::Reset() {
    m_prevSampleMs = 0;
    m_hasPrevSample = false;
    m_prevTotalMemBytes = 0.0;
    m_prevTotalIoKBs = 0.0;
    m_prevOverflowCpu = 0;
    m_prevOverflowGpu = 0;
    m_prevOverflowIo = 0;
    m_prevOverflowHits = 0;
    m_prevOverflowMiss = 0;
    m_prevRenderCalls = 0;
    m_prevCoreProcs.clear();
    m_prevSlots.clear();
    m_histMemSharePct.clear();
    m_histMemDeltaKBs.clear();
    m_histIoTotalKBs.clear();
    m_histIoDeltaKBs.clear();
    m_histCpuTotalPct.clear();
    m_histGpuTotalPct.clear();
}

void SaeotPerfMonitor::EnsurePdhInitialized() {
    if (m_pdhInitAttempted) return;
    m_pdhInitAttempted = true;

    HMODULE hPdh = LoadLibraryW(L"pdh.dll");
    if (!hPdh) return;

    auto* st = new PdhGpuState();
    st->hPdh     = hPdh;
    st->pOpen    = reinterpret_cast<PdhGpuState::FnPdhOpenQueryW>(GetProcAddress(hPdh, "PdhOpenQueryW"));
    st->pAddEng  = reinterpret_cast<PdhGpuState::FnPdhAddEnglishCounterW>(GetProcAddress(hPdh, "PdhAddEnglishCounterW"));
    st->pCollect = reinterpret_cast<PdhGpuState::FnPdhCollectQueryData>(GetProcAddress(hPdh, "PdhCollectQueryData"));
    st->pGetArr  = reinterpret_cast<PdhGpuState::FnPdhGetFormattedCounterArrayW>(GetProcAddress(hPdh, "PdhGetFormattedCounterArrayW"));
    st->pClose   = reinterpret_cast<PdhGpuState::FnPdhCloseQuery>(GetProcAddress(hPdh, "PdhCloseQuery"));

    if (!st->pOpen || !st->pAddEng || !st->pCollect || !st->pGetArr || !st->pClose ||
        st->pOpen(nullptr, 0, &st->query) != ERROR_SUCCESS || !st->query) {
        FreeLibrary(hPdh);
        delete st;
        return;
    }

    const LONG rcEng  = st->pAddEng(st->query, L"\\GPU Engine(*)\\Utilization Percentage", 0, &st->ctrGpuEng);
    const LONG rcVram = st->pAddEng(st->query, L"\\GPU Process Memory(*)\\Dedicated Usage", 0, &st->ctrGpuVram);
    if (rcEng != ERROR_SUCCESS && rcVram != ERROR_SUCCESS) {
        st->pClose(st->query);
        FreeLibrary(hPdh);
        delete st;
        return;
    }

    // Prime baseline counter sample (rate counters require 2 samples to produce delta utilization)
    if (st->pCollect(st->query) == ERROR_SUCCESS) {
        st->primed = true;
    }
    m_pdh = st;
}

void SaeotPerfMonitor::ShutdownPdh() {
    if (!m_pdh) return;
    if (m_pdh->query && m_pdh->pClose) {
        m_pdh->pClose(m_pdh->query);
    }
    if (m_pdh->hPdh) {
        FreeLibrary(m_pdh->hPdh);
    }
    delete m_pdh;
    m_pdh = nullptr;
}

void SaeotPerfMonitor::SamplePdhGpuByPid(
    std::unordered_map<DWORD, double>& outGpuUtilPct,
    std::unordered_map<DWORD, double>& outVramMB,
    bool& outAvailable)
{
    outAvailable = false;
    EnsurePdhInitialized();
    if (!m_pdh || !m_pdh->query) return;

    if (m_pdh->pCollect(m_pdh->query) != ERROR_SUCCESS) return;
    if (!m_pdh->primed) {
        m_pdh->primed = true;
        return;
    }

    auto readArray = [&](PdhGpuState::PDH_HCOUNTER_T ctr, auto&& onItem) {
        if (!ctr) return false;
        DWORD bufSz = 0, itemCount = 0;
        LONG rc = m_pdh->pGetArr(ctr, PdhGpuState::kPdhFmtDouble | PdhGpuState::kPdhFmtNoCap100, &bufSz, &itemCount, nullptr);
        if (rc != PdhGpuState::kPdhMoreData || bufSz == 0) return false;
        if (m_pdh->scratchBuf.size() < bufSz) m_pdh->scratchBuf.resize(bufSz);
        auto* items = reinterpret_cast<PdhGpuState::PDH_FMT_COUNTERVALUE_ITEM_W_T*>(m_pdh->scratchBuf.data());
        rc = m_pdh->pGetArr(ctr, PdhGpuState::kPdhFmtDouble | PdhGpuState::kPdhFmtNoCap100, &bufSz, &itemCount, items);
        if (rc != ERROR_SUCCESS) return false;
        for (DWORD i = 0; i < itemCount; ++i) {
            if (items[i].FmtValue.CStatus != 0) continue;
            DWORD pid = 0;
            if (ParsePdhGpuInstancePid(items[i].szName, pid)) {
                const double val = items[i].FmtValue.doubleValue;
                if (std::isfinite(val) && val >= 0.0) {
                    onItem(pid, val);
                }
            }
        }
        return true;
    };

    const bool gotEng = readArray(m_pdh->ctrGpuEng, [&](DWORD pid, double pct) {
        outGpuUtilPct[pid] += pct;
    });
    const bool gotVram = readArray(m_pdh->ctrGpuVram, [&](DWORD pid, double bytes) {
        outVramMB[pid] += bytes / (1024.0 * 1024.0);
    });
    outAvailable = gotEng || gotVram;
}

SaeotPerfSnapshot SaeotPerfMonitor::SampleNow(bool refreshProcessList) {
    SaeotPerfSnapshot snap{};
    const uint64_t nowMs = GetTickCount64();
    snap.timestampMs = nowMs;

    const double dtSec = (m_hasPrevSample && nowMs > m_prevSampleMs)
        ? std::clamp(static_cast<double>(nowMs - m_prevSampleMs) / 1000.0, 0.1, 30.0)
        : 1.0;
    snap.dtSeconds = dtSec;

    // Ensure telemetry shared memory is open (re-check cleanly if service started after tray)
    if (!m_telemetry.IsValid()) {
        const wchar_t* custom = m_customTelemetryName.empty() ? nullptr : m_customTelemetryName.c_str();
        m_telemetry.OpenExisting(/*readOnly=*/true, custom);
    }

    // 1. Sample PDH GPU Engine % & VRAM per PID (single wildcard collect!)
    std::unordered_map<DWORD, double> pdhGpuByPid;
    std::unordered_map<DWORD, double> pdhVramByPid;
    SamplePdhGpuByPid(pdhGpuByPid, pdhVramByPid, snap.pdhGpuAvailable);

    // 2. Discover live Saeot core processes (saeot_svc.exe, saeot_tray.exe, saeot_helper32.exe)
    struct CoreProcRow {
        DWORD        pid = 0;
        std::wstring name;
    };
    std::vector<CoreProcRow> coreRows;
    {
        HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (hSnap != INVALID_HANDLE_VALUE) {
            PROCESSENTRY32W pe{};
            pe.dwSize = sizeof(pe);
            if (Process32FirstW(hSnap, &pe)) {
                do {
                    std::wstring nm(pe.szExeFile);
                    if (IsSaeotCoreExeNameLower(ToLowerW(nm))) {
                        coreRows.push_back({ pe.th32ProcessID, std::move(nm) });
                    }
                } while (Process32NextW(hSnap, &pe));
            }
            CloseHandle(hSnap);
        }
    }

    std::unordered_set<DWORD> liveCorePids;
    for (const auto& cr : coreRows) liveCorePids.insert(cr.pid);
    const auto coreWindowTitles = CollectWindowTitlesForPids(liveCorePids);

    uint64_t coreMemBytesTotal = 0;
    double   coreCpuPctTotal   = 0.0;
    double   coreIoKBsTotal    = 0.0;
    double   coreGpuPctTotal   = 0.0;
    double   coreVramMBTotal   = 0.0;

    for (const auto& cr : coreRows) {
        uint64_t cpu100 = 0, wsBytes = 0, privBytes = 0, ioBytes = 0;
        std::wstring arch, imgPath;
        if (!QueryProcessCounters(cr.pid, cpu100, wsBytes, privBytes, ioBytes, &arch, &imgPath)) {
            continue;
        }
        coreMemBytesTotal += wsBytes;

        double procCpuPct = 0.0;
        double procIoKBs  = 0.0;
        auto pit = m_prevCoreProcs.find(cr.pid);
        if (pit != m_prevCoreProcs.end() && m_hasPrevSample) {
            if (cpu100 >= pit->second.cpu100ns) {
                const double dCpuSec = static_cast<double>(cpu100 - pit->second.cpu100ns) / 1e7;
                procCpuPct = std::clamp((dCpuSec / (dtSec * static_cast<double>(m_logicalCpus))) * 100.0, 0.0, 100.0);
            }
            if (ioBytes >= pit->second.ioBytes) {
                procIoKBs = static_cast<double>(ioBytes - pit->second.ioBytes) / (1024.0 * dtSec);
            }
        }
        m_prevCoreProcs[cr.pid] = { cpu100, ioBytes };

        double procGpuPct = 0.0;
        auto git = pdhGpuByPid.find(cr.pid);
        if (git != pdhGpuByPid.end()) procGpuPct = std::clamp(git->second, 0.0, 100.0);

        double procVramMB = 0.0;
        auto vit = pdhVramByPid.find(cr.pid);
        if (vit != pdhVramByPid.end()) procVramMB = vit->second;

        coreCpuPctTotal += procCpuPct;
        coreIoKBsTotal  += procIoKBs;
        coreGpuPctTotal += procGpuPct;
        coreVramMBTotal += procVramMB;

        SaeotAffectedProcessInfo pi{};
        pi.pid              = cr.pid;
        pi.procName         = cr.name;
        pi.arch             = arch;
        pi.imagePath        = imgPath;
        auto wtit = coreWindowTitles.find(cr.pid);
        if (wtit != coreWindowTitles.end()) pi.windowTitle = wtit->second;
        pi.isCoreProcess    = true;
        pi.modeTag          = (ToLowerW(cr.name) == L"saeot_tray.exe") ? kPerfModeSelfTray : kPerfModeFull;
        pi.saeotCpuPct      = procCpuPct;
        pi.saeotGpuPct      = procGpuPct;
        pi.saeotMemKB       = static_cast<double>(wsBytes) / 1024.0;
        pi.saeotIoKBs       = procIoKBs;
        pi.hostWorkingSetMB = static_cast<double>(wsBytes) / (1024.0 * 1024.0);
        snap.processes.push_back(std::move(pi));
    }
    for (auto it = m_prevCoreProcs.begin(); it != m_prevCoreProcs.end(); ) {
        if (liveCorePids.find(it->first) == liveCorePids.end()) it = m_prevCoreProcs.erase(it);
        else ++it;
    }
    snap.coreProcessCount = snap.processes.size();
    (void)refreshProcessList;

    // 3. Read live per-process hook telemetry slots (strictly Saeot logic inside hooked apps!)
    struct SlotDeltaMetrics {
        PerfHookModeTag modeTag        = kPerfModeUnknown;
        int64_t         liveCacheBytes = 0;
        double          cpuPct         = 0.0;
        double          gpuPct         = 0.0;
        double          ioKBs          = 0.0;
        double          hitRatePct     = -1.0;
    };
    std::unordered_map<DWORD, SlotDeltaMetrics> slotMetricsByPid;
    int64_t hookCacheBytesTotal = 0;
    double  hookCpuPctTotal     = 0.0;
    double  hookGpuPctTotal     = 0.0;
    double  hookIoKBsTotal      = 0.0;
    int64_t deltaHitsTotal      = 0;
    int64_t deltaMissTotal      = 0;
    double  renderCallsPerSec   = 0.0;
    size_t  liveHookSlotCount   = 0u;

    if (m_telemetry.IsValid()) {
        const SaeotPerfSharedBlock* blk = m_telemetry.Get();
        const double qpcFreq = (blk->qpcFrequency > 0) ? static_cast<double>(blk->qpcFrequency) : 1e7;

        std::unordered_set<DWORD> seenSlotPids;
        for (size_t i = 0; i < kPerfMaxProcessSlots; ++i) {
            const SaeotPerfSlot& s = blk->slots[i];
            const DWORD pid = static_cast<DWORD>(s.pid);
            if (pid <= 4) continue;

            // Verify slot owner is still alive (zero memory-leak drift if a hooked app crashed!)
            const uint64_t liveCreate = QueryProcessCreateTime100nsQuick(pid);
            if (liveCreate == 0 || (s.createTime100ns != 0 && liveCreate != s.createTime100ns)) {
                continue;
            }
            seenSlotPids.insert(pid);

            const int64_t curCache = std::max<int64_t>(0, static_cast<int64_t>(s.liveCacheBytes));
            const int64_t curCpu   = std::max<int64_t>(0, static_cast<int64_t>(s.cpuQpcTicks));
            const int64_t curGpu   = std::max<int64_t>(0, static_cast<int64_t>(s.gpuQpcTicks));
            const int64_t curIo    = std::max<int64_t>(0, static_cast<int64_t>(s.ioReadBytes));
            const int64_t curHits  = std::max<int64_t>(0, static_cast<int64_t>(s.glyphHits));
            const int64_t curMiss  = std::max<int64_t>(0, static_cast<int64_t>(s.glyphMisses));

            SlotDeltaMetrics sm{};
            sm.modeTag        = static_cast<PerfHookModeTag>(s.modeTag);
            sm.liveCacheBytes = curCache;
            if (curHits + curMiss > 0) {
                sm.hitRatePct = (static_cast<double>(curHits) * 100.0) / static_cast<double>(curHits + curMiss);
            }

            auto sit = m_prevSlots.find(pid);
            if (sit != m_prevSlots.end() && sit->second.createTime100ns == liveCreate && m_hasPrevSample) {
                const int64_t dCpu  = std::max<int64_t>(0, curCpu - sit->second.cpuQpcTicks);
                const int64_t dGpu  = std::max<int64_t>(0, curGpu - sit->second.gpuQpcTicks);
                const int64_t dIo   = std::max<int64_t>(0, curIo  - sit->second.ioReadBytes);
                const int64_t dHit  = std::max<int64_t>(0, curHits - sit->second.glyphHits);
                const int64_t dMiss = std::max<int64_t>(0, curMiss - sit->second.glyphMisses);

                const double cpuSec = static_cast<double>(dCpu) / qpcFreq;
                const double gpuSec = static_cast<double>(dGpu) / qpcFreq;
                sm.cpuPct = std::clamp((cpuSec / (dtSec * static_cast<double>(m_logicalCpus))) * 100.0, 0.0, 100.0);
                // Saeot GPU-facing pipeline duty cycle (bounded by live PDH GPU utilization of that host process when available)
                double rawHookGpuPct = std::clamp((gpuSec / dtSec) * 100.0, 0.0, 100.0);
                if (snap.pdhGpuAvailable) {
                    auto pgit = pdhGpuByPid.find(pid);
                    if (pgit != pdhGpuByPid.end() && pgit->second > 0.0) {
                        sm.gpuPct = std::min(rawHookGpuPct, pgit->second);
                    } else {
                        sm.gpuPct = rawHookGpuPct;
                    }
                } else {
                    sm.gpuPct = rawHookGpuPct;
                }
                sm.ioKBs = static_cast<double>(dIo) / (1024.0 * dtSec);
                deltaHitsTotal += dHit;
                deltaMissTotal += dMiss;
            }
            m_prevSlots[pid] = { liveCreate, curCpu, curGpu, curIo, curHits, curMiss };

            // Avoid double-counting saeot_tray.exe self-rendering in core totals (still keep slotMetrics for hit rate)
            if (liveCorePids.find(pid) == liveCorePids.end()) {
                ++liveHookSlotCount;
                hookCacheBytesTotal += curCache;
                hookCpuPctTotal     += sm.cpuPct;
                hookGpuPctTotal     += sm.gpuPct;
                hookIoKBsTotal      += sm.ioKBs;
            }
            slotMetricsByPid[pid] = sm;
        }
        for (auto it = m_prevSlots.begin(); it != m_prevSlots.end(); ) {
            if (seenSlotPids.find(it->first) == seenSlotPids.end()) it = m_prevSlots.erase(it);
            else ++it;
        }

        // Global overflow & API call rate
        const int64_t ovCpu  = std::max<int64_t>(0, static_cast<int64_t>(blk->overflowCpuQpcTicks));
        const int64_t ovGpu  = std::max<int64_t>(0, static_cast<int64_t>(blk->overflowGpuQpcTicks));
        const int64_t ovIo   = std::max<int64_t>(0, static_cast<int64_t>(blk->overflowIoReadBytes));
        const int64_t ovHits = std::max<int64_t>(0, static_cast<int64_t>(blk->overflowGlyphHits));
        const int64_t ovMiss = std::max<int64_t>(0, static_cast<int64_t>(blk->overflowGlyphMisses));
        const int64_t totCalls =
            std::max<int64_t>(0, static_cast<int64_t>(blk->totalGdiRenderCalls)) +
            std::max<int64_t>(0, static_cast<int64_t>(blk->totalDWriteRenderCalls)) +
            std::max<int64_t>(0, static_cast<int64_t>(blk->totalD2dGpuCalls)) +
            std::max<int64_t>(0, static_cast<int64_t>(blk->totalExtFreeTypeCalls)) +
            std::max<int64_t>(0, static_cast<int64_t>(blk->totalTitlebarCalls));

        if (m_hasPrevSample) {
            if (ovCpu  > m_prevOverflowCpu)  hookCpuPctTotal += ((static_cast<double>(ovCpu - m_prevOverflowCpu) / qpcFreq) / (dtSec * m_logicalCpus)) * 100.0;
            if (ovGpu  > m_prevOverflowGpu)  hookGpuPctTotal += ((static_cast<double>(ovGpu - m_prevOverflowGpu) / qpcFreq) / dtSec) * 100.0;
            if (ovIo   > m_prevOverflowIo)   hookIoKBsTotal  += static_cast<double>(ovIo - m_prevOverflowIo) / (1024.0 * dtSec);
            if (ovHits > m_prevOverflowHits) deltaHitsTotal  += (ovHits - m_prevOverflowHits);
            if (ovMiss > m_prevOverflowMiss) deltaMissTotal  += (ovMiss - m_prevOverflowMiss);
            if (totCalls >= m_prevRenderCalls) {
                renderCallsPerSec = static_cast<double>(totCalls - m_prevRenderCalls) / dtSec;
            }
        }
        m_prevOverflowCpu  = ovCpu;
        m_prevOverflowGpu  = ovGpu;
        m_prevOverflowIo   = ovIo;
        m_prevOverflowHits = ovHits;
        m_prevOverflowMiss = ovMiss;
        m_prevRenderCalls  = totCalls;
    }

    // 4. Keep process list strictly scoped to saeot's own processes (stable order -> zero visual churn!)
    //    Hooked desktop app telemetry continues to feed the live graphs & engine summary cleanly.
    snap.hookedProcessCount = liveHookSlotCount;
    for (auto& pi : snap.processes) {
        auto smIt = slotMetricsByPid.find(pi.pid);
        if (smIt != slotMetricsByPid.end()) {
            pi.glyphHitRatePct = smIt->second.hitRatePct;
        }
    }

    std::sort(snap.processes.begin(), snap.processes.end(), [](const SaeotAffectedProcessInfo& a, const SaeotAffectedProcessInfo& b) {
        const int ra = SaeotCoreProcessSortRank(ToLowerW(a.procName));
        const int rb = SaeotCoreProcessSortRank(ToLowerW(b.procName));
        if (ra != rb) return ra < rb;
        int cmp = _wcsicmp(a.procName.c_str(), b.procName.c_str());
        if (cmp != 0) return cmp < 0;
        return a.pid < b.pid;
    });

    // 6. Compute aggregate strictly-Saeot-scoped KPIs & change rates
    const double totalMemBytes = static_cast<double>(coreMemBytesTotal) + static_cast<double>(hookCacheBytesTotal);
    snap.coreMemMB      = static_cast<double>(coreMemBytesTotal) / (1024.0 * 1024.0);
    snap.hookCacheMemMB = static_cast<double>(hookCacheBytesTotal) / (1024.0 * 1024.0);
    snap.totalMemMB     = totalMemBytes / (1024.0 * 1024.0);
    snap.memSharePct    = (m_totalRamBytes > 0)
        ? std::clamp((totalMemBytes * 100.0) / static_cast<double>(m_totalRamBytes), 0.0, 100.0)
        : 0.0;
    snap.memDeltaKBs = m_hasPrevSample
        ? ((totalMemBytes - m_prevTotalMemBytes) / (1024.0 * dtSec))
        : 0.0;

    snap.coreIoKBs  = coreIoKBsTotal;
    snap.hookIoKBs  = hookIoKBsTotal;
    snap.totalIoKBs = coreIoKBsTotal + hookIoKBsTotal;
    snap.ioDeltaKBs = m_hasPrevSample ? (snap.totalIoKBs - m_prevTotalIoKBs) : 0.0;

    snap.coreCpuPct  = std::clamp(coreCpuPctTotal, 0.0, 100.0);
    snap.hookCpuPct  = std::clamp(hookCpuPctTotal, 0.0, 100.0);
    snap.totalCpuPct = std::clamp(snap.coreCpuPct + snap.hookCpuPct, 0.0, 100.0);

    snap.coreGpuPct  = std::clamp(coreGpuPctTotal, 0.0, 100.0);
    snap.hookGpuPct  = std::clamp(hookGpuPctTotal, 0.0, 100.0);
    snap.totalGpuPct = std::clamp(snap.coreGpuPct + snap.hookGpuPct, 0.0, 100.0);
    snap.coreVramMB  = coreVramMBTotal;

    const int64_t totalGlyphOps = deltaHitsTotal + deltaMissTotal;
    if (totalGlyphOps > 0) {
        snap.glyphHitRatePct = (static_cast<double>(deltaHitsTotal) * 100.0) / static_cast<double>(totalGlyphOps);
        snap.glyphOpsPerSec  = static_cast<double>(totalGlyphOps) / dtSec;
    } else {
        // Fallback to cumulative weighted hit rate across active slots when idle
        double sumH = 0.0;
        int cntH = 0;
        for (const auto& kv : slotMetricsByPid) {
            if (kv.second.hitRatePct >= 0.0) {
                sumH += kv.second.hitRatePct;
                ++cntH;
            }
        }
        snap.glyphHitRatePct = (cntH > 0) ? (sumH / static_cast<double>(cntH)) : 0.0;
        snap.glyphOpsPerSec  = 0.0;
    }
    snap.renderCallsPerSec = renderCallsPerSec;

    m_prevSampleMs      = nowMs;
    m_prevTotalMemBytes = totalMemBytes;
    m_prevTotalIoKBs    = snap.totalIoKBs;
    m_hasPrevSample     = true;

    PushHistorySample(m_histMemSharePct, snap.memSharePct);
    PushHistorySample(m_histMemDeltaKBs, snap.memDeltaKBs);
    PushHistorySample(m_histIoTotalKBs,  snap.totalIoKBs);
    PushHistorySample(m_histIoDeltaKBs,  snap.ioDeltaKBs);
    PushHistorySample(m_histCpuTotalPct, snap.totalCpuPct);
    PushHistorySample(m_histGpuTotalPct, snap.totalGpuPct);

    snap.histMemSharePct.assign(m_histMemSharePct.begin(), m_histMemSharePct.end());
    snap.histMemDeltaKBs.assign(m_histMemDeltaKBs.begin(), m_histMemDeltaKBs.end());
    snap.histIoTotalKBs.assign(m_histIoTotalKBs.begin(), m_histIoTotalKBs.end());
    snap.histIoDeltaKBs.assign(m_histIoDeltaKBs.begin(), m_histIoDeltaKBs.end());
    snap.histCpuTotalPct.assign(m_histCpuTotalPct.begin(), m_histCpuTotalPct.end());
    snap.histGpuTotalPct.assign(m_histGpuTotalPct.begin(), m_histGpuTotalPct.end());

    return snap;
}

// ============================================================================
// High-DPI Anti-Aliased Real-Time Chart Renderer (Premultiplied BGRA)
// ============================================================================
void RenderPerfChartBGRA(
    int widthPx,
    int heightPx,
    double dpiScale,
    bool darkMode,
    const PerfChartSeriesSpec& primary,
    const PerfChartSeriesSpec* secondary,
    std::vector<uint8_t>& outPremulBgra)
{
    widthPx  = std::clamp(widthPx,  32, 4096);
    heightPx = std::clamp(heightPx, 24, 2048);
    const double scale = std::clamp(dpiScale, 1.0, 4.0);

    outPremulBgra.assign(static_cast<size_t>(widthPx) * static_cast<size_t>(heightPx) * 4u, 0u);

    auto blendPx = [&](int x, int y, uint8_t sr, uint8_t sg, uint8_t sb, double alpha) {
        if (x < 0 || x >= widthPx || y < 0 || y >= heightPx || alpha <= 0.001) return;
        const double a = std::clamp(alpha, 0.0, 1.0);
        uint8_t* dst = outPremulBgra.data() + (static_cast<size_t>(y) * static_cast<size_t>(widthPx) + static_cast<size_t>(x)) * 4u;
        const double inv = 1.0 - a;
        // Destination is opaque canvas -> straight over-blend produces premultiplied BGRA with A=255
        const double ob = static_cast<double>(dst[0]) * inv + static_cast<double>(sb) * a;
        const double og = static_cast<double>(dst[1]) * inv + static_cast<double>(sg) * a;
        const double orr = static_cast<double>(dst[2]) * inv + static_cast<double>(sr) * a;
        dst[0] = static_cast<uint8_t>(std::clamp(std::lround(ob), 0L, 255L));
        dst[1] = static_cast<uint8_t>(std::clamp(std::lround(og), 0L, 255L));
        dst[2] = static_cast<uint8_t>(std::clamp(std::lround(orr), 0L, 255L));
        dst[3] = 255u;
    };

    // 1. Clean subtle vertical gradient chart backdrop
    const uint8_t bgTopR = darkMode ? 24 : 248, bgTopG = darkMode ? 27 : 250, bgTopB = darkMode ? 34 : 253;
    const uint8_t bgBotR = darkMode ? 19 : 241, bgBotG = darkMode ? 22 : 245, bgBotB = darkMode ? 28 : 250;
    for (int y = 0; y < heightPx; ++y) {
        const double t = static_cast<double>(y) / static_cast<double>(std::max(1, heightPx - 1));
        const uint8_t r = static_cast<uint8_t>(bgTopR + (bgBotR - bgTopR) * t);
        const uint8_t g = static_cast<uint8_t>(bgTopG + (bgBotG - bgTopG) * t);
        const uint8_t b = static_cast<uint8_t>(bgTopB + (bgBotB - bgTopB) * t);
        uint8_t* row = outPremulBgra.data() + static_cast<size_t>(y) * static_cast<size_t>(widthPx) * 4u;
        for (int x = 0; x < widthPx; ++x) {
            row[x * 4 + 0] = b;
            row[x * 4 + 1] = g;
            row[x * 4 + 2] = r;
            row[x * 4 + 3] = 255u;
        }
    }

    const int padL = static_cast<int>(std::lround(8.0 * scale));
    const int padR = static_cast<int>(std::lround(8.0 * scale));
    const int padT = static_cast<int>(std::lround(8.0 * scale));
    const int padB = static_cast<int>(std::lround(8.0 * scale));
    const int plotW = std::max(8, widthPx  - padL - padR);
    const int plotH = std::max(8, heightPx - padT - padB);

    // 2. Subtle dashed horizontal & vertical gridlines
    const uint8_t gridR = darkMode ? 148 : 100, gridG = darkMode ? 163 : 116, gridB = darkMode ? 184 : 139;
    const int dashPeriod = std::max(4, static_cast<int>(std::lround(5.0 * scale)));
    for (int gi = 1; gi <= 3; ++gi) {
        const int gy = padT + (plotH * gi) / 4;
        const bool isCenterZero = (gi == 2) && (primary.signedAroundZero || (secondary && secondary->signedAroundZero));
        const double alpha = isCenterZero ? (darkMode ? 0.30 : 0.28) : (darkMode ? 0.13 : 0.14);
        for (int x = padL; x < padL + plotW; ++x) {
            if (!isCenterZero && ((x - padL) % dashPeriod) >= (dashPeriod * 2) / 3) continue;
            blendPx(x, gy, gridR, gridG, gridB, alpha);
        }
    }
    for (int gxIdx = 1; gxIdx <= 5; ++gxIdx) {
        const int gx = padL + (plotW * gxIdx) / 6;
        for (int y = padT; y < padT + plotH; ++y) {
            if (((y - padT) % dashPeriod) >= (dashPeriod / 2)) continue;
            blendPx(gx, y, gridR, gridG, gridB, darkMode ? 0.08 : 0.09);
        }
    }

    auto drawSeries = [&](const PerfChartSeriesSpec& spec) {
        if (!spec.values || spec.values->empty()) return;
        const auto& vals = *spec.values;
        const size_t n = vals.size();
        const double minV = spec.minValue;
        const double maxV = (spec.maxValue > spec.minValue + 1e-9) ? spec.maxValue : (spec.minValue + 1.0);
        const double span = maxV - minV;

        auto mapX = [&](size_t idx) -> double {
            if (kPerfHistoryCapacity <= 1) return static_cast<double>(padL + plotW);
            const size_t offset = (n < kPerfHistoryCapacity) ? (kPerfHistoryCapacity - n) : 0u;
            const double frac = static_cast<double>(offset + idx) / static_cast<double>(kPerfHistoryCapacity - 1);
            return static_cast<double>(padL) + frac * static_cast<double>(plotW);
        };
        auto mapY = [&](double v) -> double {
            const double norm = std::clamp((v - minV) / span, 0.0, 1.0);
            return static_cast<double>(padT) + (1.0 - norm) * static_cast<double>(plotH);
        };

        const double zeroY = spec.signedAroundZero
            ? mapY(0.0)
            : static_cast<double>(padT + plotH);

        // Translucent area fill under curve (or between curve and 0-baseline for signed series)
        if (spec.fillArea && n >= 2) {
            for (size_t i = 0; i + 1 < n; ++i) {
                const double x0 = mapX(i),     y0 = mapY(vals[i]);
                const double x1 = mapX(i + 1), y1 = mapY(vals[i + 1]);
                const int ix0 = std::max(padL, static_cast<int>(std::floor(x0)));
                const int ix1 = std::min(padL + plotW, static_cast<int>(std::ceil(x1)));
                const double dx = std::max(1e-6, x1 - x0);
                for (int x = ix0; x <= ix1; ++x) {
                    const double t = std::clamp((static_cast<double>(x) - x0) / dx, 0.0, 1.0);
                    const double yc = y0 + (y1 - y0) * t;
                    const int topY = std::clamp(static_cast<int>(std::floor(std::min(yc, zeroY))), padT, padT + plotH);
                    const int botY = std::clamp(static_cast<int>(std::ceil(std::max(yc, zeroY))), padT, padT + plotH);
                    const double colSpan = std::max(1.0, std::fabs(zeroY - yc));
                    for (int y = topY; y <= botY; ++y) {
                        const double distFromCurve = std::fabs(static_cast<double>(y) - yc) / colSpan;
                        const double a = (darkMode ? 0.24 : 0.19) * (1.0 - 0.80 * std::clamp(distFromCurve, 0.0, 1.0));
                        blendPx(x, y, spec.r, spec.g, spec.b, a);
                    }
                }
            }
        }

        // Anti-aliased SDF stroke segments
        const double halfThick = std::max(0.85, 1.15 * scale);
        auto drawSegment = [&](double x0, double y0, double x1, double y1) {
            const double dx = x1 - x0, dy = y1 - y0;
            const double len2 = dx * dx + dy * dy;
            const int minX = std::max(0, static_cast<int>(std::floor(std::min(x0, x1) - halfThick - 1.5)));
            const int maxX = std::min(widthPx - 1, static_cast<int>(std::ceil(std::max(x0, x1) + halfThick + 1.5)));
            const int minY = std::max(0, static_cast<int>(std::floor(std::min(y0, y1) - halfThick - 1.5)));
            const int maxY = std::min(heightPx - 1, static_cast<int>(std::ceil(std::max(y0, y1) + halfThick + 1.5)));
            for (int y = minY; y <= maxY; ++y) {
                for (int x = minX; x <= maxX; ++x) {
                    const double px = static_cast<double>(x) + 0.5;
                    const double py = static_cast<double>(y) + 0.5;
                    const double t = (len2 > 1e-9)
                        ? std::clamp(((px - x0) * dx + (py - y0) * dy) / len2, 0.0, 1.0)
                        : 0.0;
                    const double cx = x0 + t * dx;
                    const double cy = y0 + t * dy;
                    const double dist = std::hypot(px - cx, py - cy);
                    const double cov = std::clamp(halfThick + 0.65 - dist, 0.0, 1.0);
                    if (cov > 0.001) {
                        blendPx(x, y, spec.r, spec.g, spec.b, cov * 0.95);
                    }
                }
            }
        };

        if (n >= 2) {
            for (size_t i = 0; i + 1 < n; ++i) {
                drawSegment(mapX(i), mapY(vals[i]), mapX(i + 1), mapY(vals[i + 1]));
            }
        }

        // Crisp live endpoint marker dot
        const double lx = mapX(n - 1);
        const double ly = mapY(vals.back());
        const double dotR = std::max(2.0, 2.8 * scale);
        const int dMinX = std::max(0, static_cast<int>(std::floor(lx - dotR - 2.0)));
        const int dMaxX = std::min(widthPx - 1, static_cast<int>(std::ceil(lx + dotR + 2.0)));
        const int dMinY = std::max(0, static_cast<int>(std::floor(ly - dotR - 2.0)));
        const int dMaxY = std::min(heightPx - 1, static_cast<int>(std::ceil(ly + dotR + 2.0)));
        for (int y = dMinY; y <= dMaxY; ++y) {
            for (int x = dMinX; x <= dMaxX; ++x) {
                const double dist = std::hypot((x + 0.5) - lx, (y + 0.5) - ly);
                if (dist <= dotR + 1.5) {
                    const double halo = std::clamp((dotR + 1.5 - dist) / 2.0, 0.0, 1.0) * 0.28;
                    blendPx(x, y, spec.r, spec.g, spec.b, halo);
                }
                const double core = std::clamp(dotR - dist + 0.5, 0.0, 1.0);
                if (core > 0.001) {
                    blendPx(x, y, spec.r, spec.g, spec.b, core);
                }
            }
        }
    };

    // Draw secondary first so primary sits cleanly on top
    if (secondary) drawSeries(*secondary);
    drawSeries(primary);
}

} // namespace saeot
