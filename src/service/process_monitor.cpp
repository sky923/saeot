#include "process_monitor.h"
#include "injector.h"
#include "../common/saeot_diag.h"

#include <evntrace.h>
#include <evntcons.h>

#include <array>

namespace saeot::svc {

namespace {

// Microsoft-Windows-Kernel-Process {22FB2CD6-0E7B-422B-A0C7-2FAD1FD0E716}
constexpr GUID kKernelProcessProviderGuid = {
    0x22FB2CD6u, 0x0E7Bu, 0x422Bu, { 0xA0u, 0xC7u, 0x2Fu, 0xADu, 0x1Fu, 0xD0u, 0xE7u, 0x16u }
};
constexpr ULONGLONG kKeywordProcess   = 0x10ULL;
constexpr USHORT    kEventProcessStart = 1u;
constexpr const wchar_t* kEtwSessionName = L"SaeotKernelProcessMonitor";

struct TracePropsBuffer {
    EVENT_TRACE_PROPERTIES props{};
    wchar_t                nameBuf[64]{};

    TracePropsBuffer() {
        std::memset(this, 0, sizeof(*this));
        props.Wnode.BufferSize    = sizeof(*this);
        props.Wnode.Flags         = WNODE_FLAG_TRACED_GUID;
        props.Wnode.ClientContext = 1; // QPC
        props.LoggerNameOffset    = offsetof(TracePropsBuffer, nameBuf);
        props.LogFileMode         = EVENT_TRACE_REAL_TIME_MODE;
        props.BufferSize          = 4;  // 4 KB small buffers for fast real-time delivery
        props.MinimumBuffers      = 2;
        props.MaximumBuffers      = 16;
        props.FlushTimer          = 1;  // 1s backstop flush
        wcsncpy_s(nameBuf, kEtwSessionName, _TRUNCATE);
    }
};

static void StopExistingEtwSession() noexcept {
    TracePropsBuffer stopBuf;
    ControlTraceW(0, kEtwSessionName, &stopBuf.props, EVENT_TRACE_CONTROL_STOP);
}

static std::atomic<ProcessStartMonitor*> g_activeMonitor{ nullptr };

} // namespace

void WINAPI ProcessStartMonitor::OnEtwEventRecord(void* eventRecordPtr) {
    auto* rec = reinterpret_cast<PEVENT_RECORD>(eventRecordPtr);
    if (!rec) return;
    if (rec->EventHeader.EventDescriptor.Id != kEventProcessStart) return;

    DWORD newPid = 0;
    if (!ExtractProcessStartPidFromEtwPayload(rec->UserData, rec->UserDataLength, newPid)) {
        return;
    }

    auto* self = g_activeMonitor.load(std::memory_order_acquire);
    if (!self || !self->m_running.load(std::memory_order_relaxed)) return;
    if (newPid == self->m_selfPid) return;

    DWORD sess = 0;
    if (!ProcessIdToSessionId(newPid, &sess) || sess == 0 ||
        (self->m_selfSession != 0 && sess != self->m_selfSession)) {
        return;
    }

    self->EnqueueCandidatePid(newPid);
}

void ProcessStartMonitor::EnqueueCandidatePid(DWORD pid) {
    {
        std::lock_guard<std::mutex> lock(m_queueMutex);
        if (m_pendingPids.size() >= 128u) {
            m_pendingPids.pop_front();
        }
        m_pendingPids.push_back(pid);
    }
    m_queueCv.notify_one();
}

bool ProcessStartMonitor::Start(
    const std::wstring& hook64Path,
    const std::wstring& helper32Path,
    const std::wstring& hook32Path,
    const std::vector<std::wstring>& userExclusions,
    bool elevated)
{
    if (m_running.load(std::memory_order_acquire)) return true;
    if (!elevated) return false;

    m_selfPid = GetCurrentProcessId();
    m_selfSession = 0;
    ProcessIdToSessionId(m_selfPid, &m_selfSession);

    m_hook64Path     = hook64Path;
    m_helper32Path   = helper32Path;
    m_hook32Path     = hook32Path;
    {
        std::lock_guard<std::mutex> lock(m_exclusionsMutex);
        m_userExclusions = userExclusions;
    }

    StopExistingEtwSession();

    TracePropsBuffer startBuf;
    TRACEHANDLE hSession = 0;
    ULONG st = StartTraceW(&hSession, kEtwSessionName, &startBuf.props);
    if (st != ERROR_SUCCESS) {
        DiagEvent ev{};
        ev.level      = DiagLevel::Info;
        ev.category   = L"SERVICE";
        ev.event      = L"etw_process_monitor_unavailable";
        ev.site       = L"ProcessStartMonitor::Start";
        ev.win32Error = st;
        ev.detail     = L"StartTraceW unavailable (falling back to WinEvent + delta sweep)";
        LogDiagEventOnce(ev);
        return false;
    }

    st = EnableTraceEx2(
        hSession,
        &kKernelProcessProviderGuid,
        EVENT_CONTROL_CODE_ENABLE_PROVIDER,
        TRACE_LEVEL_INFORMATION,
        kKeywordProcess,
        0,
        0,
        nullptr);
    if (st != ERROR_SUCCESS) {
        StopExistingEtwSession();
        return false;
    }

    EVENT_TRACE_LOGFILEW logFile{};
    logFile.LoggerName          = const_cast<LPWSTR>(kEtwSessionName);
    logFile.ProcessTraceMode    = PROCESS_TRACE_MODE_REAL_TIME | PROCESS_TRACE_MODE_EVENT_RECORD;
    logFile.EventRecordCallback = reinterpret_cast<PEVENT_RECORD_CALLBACK>(&ProcessStartMonitor::OnEtwEventRecord);

    TRACEHANDLE hTrace = OpenTraceW(&logFile);
    if (hTrace == INVALID_PROCESSTRACE_HANDLE) {
        StopExistingEtwSession();
        return false;
    }

    m_sessionHandle = static_cast<uint64_t>(hSession);
    m_traceHandle   = static_cast<uint64_t>(hTrace);
    m_running.store(true, std::memory_order_release);
    g_activeMonitor.store(this, std::memory_order_release);

    m_workerThread = std::thread(&ProcessStartMonitor::WorkerLoop, this);
    m_etwThread    = std::thread(&ProcessStartMonitor::EtwConsumerLoop, this);
    return true;
}

void ProcessStartMonitor::Stop() {
    if (!m_running.exchange(false, std::memory_order_acq_rel)) {
        return;
    }
    g_activeMonitor.store(nullptr, std::memory_order_release);

    StopExistingEtwSession();

    if (m_traceHandle != static_cast<uint64_t>(INVALID_PROCESSTRACE_HANDLE)) {
        CloseTrace(static_cast<TRACEHANDLE>(m_traceHandle));
        m_traceHandle = static_cast<uint64_t>(INVALID_PROCESSTRACE_HANDLE);
    }
    m_sessionHandle = 0;

    m_queueCv.notify_all();
    if (m_etwThread.joinable()) {
        m_etwThread.join();
    }
    if (m_workerThread.joinable()) {
        m_workerThread.join();
    }

    std::lock_guard<std::mutex> lock(m_queueMutex);
    m_pendingPids.clear();
}

void ProcessStartMonitor::UpdateUserExclusions(const std::vector<std::wstring>& userExclusions) {
    std::lock_guard<std::mutex> lock(m_exclusionsMutex);
    m_userExclusions = userExclusions;
}

void ProcessStartMonitor::EtwConsumerLoop() {
    TRACEHANDLE hTrace = static_cast<TRACEHANDLE>(m_traceHandle);
    if (hTrace != INVALID_PROCESSTRACE_HANDLE) {
        ProcessTrace(&hTrace, 1, nullptr, nullptr);
    }
}

void ProcessStartMonitor::WorkerLoop() {
    while (m_running.load(std::memory_order_acquire)) {
        DWORD pid = 0;
        {
            std::unique_lock<std::mutex> lock(m_queueMutex);
            m_queueCv.wait(lock, [&]() {
                return !m_running.load(std::memory_order_acquire) || !m_pendingPids.empty();
            });
            if (!m_running.load(std::memory_order_acquire)) break;
            pid = m_pendingPids.front();
            m_pendingPids.pop_front();
        }
        if (pid > 4 && m_running.load(std::memory_order_acquire)) {
            std::vector<std::wstring> exclusionsCopy;
            {
                std::lock_guard<std::mutex> lock(m_exclusionsMutex);
                exclusionsCopy = m_userExclusions;
            }
            InjectGuiProcessByPidEarly(
                pid,
                m_hook64Path,
                m_helper32Path,
                m_hook32Path,
                exclusionsCopy,
                &m_running);
        }
    }
}

} // namespace saeot::svc
