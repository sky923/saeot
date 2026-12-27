#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace saeot::svc {

// Pure binary layout parser for Microsoft-Windows-Kernel-Process Event ID 1 (ProcessStart).
// Across Windows 8/10/11 template versions 0..4, offset 0 is always UInt32 ProcessID.
inline bool ExtractProcessStartPidFromEtwPayload(
    const void* userData,
    uint16_t userDataLength,
    DWORD& outPid) noexcept
{
    outPid = 0;
    if (!userData || userDataLength < sizeof(uint32_t)) return false;
    uint32_t pid32 = 0;
    std::memcpy(&pid32, userData, sizeof(pid32));
    if (pid32 <= 4u) return false;
    outPid = static_cast<DWORD>(pid32);
    return true;
}

// Zero-driver real-time ETW ProcessStart monitor (Microsoft-Windows-Kernel-Process, keyword 0x10).
// Catches freshly launched interactive GUI apps & interactive dllhost.exe COM surrogates (such as
// fontext.dll "Installing Fonts", UAC-elevated installers, and 32-bit apps launched from x64 Explorer)
// BEFORE their first CreateWindowEx / CreateDialogParam call locks DPI awareness to UNAWARE.
// Gracefully no-ops when non-elevated (falls back to WinEvent + delta sweep).
class ProcessStartMonitor {
public:
    ProcessStartMonitor() = default;
    ~ProcessStartMonitor() { Stop(); }

    ProcessStartMonitor(const ProcessStartMonitor&) = delete;
    ProcessStartMonitor& operator=(const ProcessStartMonitor&) = delete;

    bool Start(
        const std::wstring& hook64Path,
        const std::wstring& helper32Path,
        const std::wstring& hook32Path,
        const std::vector<std::wstring>& userExclusions,
        bool elevated);

    void Stop();
    void UpdateUserExclusions(const std::vector<std::wstring>& userExclusions);
    bool IsRunning() const noexcept { return m_running.load(std::memory_order_acquire); }

private:
    void EnqueueCandidatePid(DWORD pid);
    void EtwConsumerLoop();
    void WorkerLoop();

    static void WINAPI OnEtwEventRecord(void* eventRecordPtr);

    std::atomic<bool> m_running{ false };
    DWORD             m_selfPid = 0;
    DWORD             m_selfSession = 0;
    uint64_t          m_sessionHandle = 0;
    uint64_t          m_traceHandle   = ~0ULL; // INVALID_PROCESSTRACE_HANDLE

    std::wstring              m_hook64Path;
    std::wstring              m_helper32Path;
    std::wstring              m_hook32Path;
    std::mutex                m_exclusionsMutex;
    std::vector<std::wstring> m_userExclusions;

    std::mutex              m_queueMutex;
    std::condition_variable m_queueCv;
    std::deque<DWORD>       m_pendingPids;

    std::thread m_etwThread;
    std::thread m_workerThread;
};

} // namespace saeot::svc
