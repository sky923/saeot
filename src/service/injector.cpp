#include "injector.h"
#include "../common/saeot_config.h"
#include "../common/saeot_diag.h"
#include "../common/saeot_process_probe.h"
#include "../common/saeot_safety.h"

#include <tlhelp32.h>
#include <algorithm>
#include <atomic>
#include <cwctype>
#include <memory>
#include <mutex>
#include <queue>
#include <unordered_map>
#include <unordered_set>

namespace saeot::svc {

namespace {

constexpr int kMaxRetryAttempts = 5;

struct PidState {
    uint64_t  createTime100ns   = 0ULL;
    int       attempts          = 0;
    int       deferredCount     = 0;
    ULONGLONG nextRetryTick     = 0;
    ULONGLONG lastTreeScanTick  = 0;
    bool      settled           = false;
    bool      isCig             = false;
    bool      isAntiCheatSkip   = false;
    bool      remoteLoadQueued  = false;
    bool      inFlight          = false;
};

std::mutex g_injCacheMutex;
std::unordered_map<DWORD, PidState> g_pidStates;
std::unordered_set<DWORD> g_cigProtectedPids;
std::unordered_set<DWORD> g_c2rWaitingPids;
std::atomic<int> g_activeC2rWaiters{ 0 };
constexpr int kMaxConcurrentC2rWaiters = 8;

uint64_t QueryPidCreateTime100ns(DWORD pid) noexcept {
    if (pid <= 4) return 0ULL;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return 0ULL;
    FILETIME ftCreate{}, ftExit{}, ftKernel{}, ftUser{};
    uint64_t ct = 0ULL;
    if (GetProcessTimes(h, &ftCreate, &ftExit, &ftKernel, &ftUser)) {
        ULARGE_INTEGER u{};
        u.LowPart  = ftCreate.dwLowDateTime;
        u.HighPart = ftCreate.dwHighDateTime;
        ct = u.QuadPart;
    }
    CloseHandle(h);
    return ct;
}

// Caller MUST hold g_injCacheMutex. Resets stale PidState automatically whenever Windows
// recycles an exited PID for a freshly-launched process (common on close -> immediate re-open!).
PidState& GetOrResetPidStateLocked(DWORD pid, uint64_t liveCreateTime100ns) {
    PidState& st = g_pidStates[pid];
    if (liveCreateTime100ns != 0ULL && st.createTime100ns != 0ULL &&
        st.createTime100ns != liveCreateTime100ns) {
        st = PidState{};
        g_cigProtectedPids.erase(pid);
    }
    if (liveCreateTime100ns != 0ULL) {
        st.createTime100ns = liveCreateTime100ns;
    }
    return st;
}

struct ClickToRunWaitArgs {
    DWORD pid = 0;
    uint64_t expectedCreateTime100ns = 0ULL;
    std::wstring nameLower;
    std::wstring hook64Path;
    std::wstring helper32Path;
    std::wstring hook32Path;
    std::vector<std::wstring> userExclusions;
    const std::atomic<bool>* keepRunning = nullptr;
};

bool IsPidStillAlive(DWORD pid) noexcept;

void TryInjectSinglePid(
    DWORD pid,
    const std::wstring& nameLower,
    const std::wstring& hook64Path,
    const std::wstring& helper32Path,
    const std::wstring& hook32Path,
    const std::vector<std::wstring>& userExclusions);

DWORD WINAPI ClickToRunGoldenWindowWaitWorker(LPVOID param) {
    std::unique_ptr<ClickToRunWaitArgs> args(static_cast<ClickToRunWaitArgs*>(param));
    struct WaiterGuard {
        DWORD pid;
        ~WaiterGuard() {
            {
                std::lock_guard<std::mutex> lock(g_injCacheMutex);
                g_c2rWaitingPids.erase(pid);
            }
            g_activeC2rWaiters.fetch_sub(1, std::memory_order_acq_rel);
        }
    } guard{ args->pid };

    // Adaptive low-overhead polling (zero cross-process module snapshots during startup!):
    // - First 3.0s: 20ms polls (150 iterations) so we detect XLMAIN visible + WM_NULL-idle and
    //   complete the >= 50ms two-probe settle within ~60-80ms of window appearance!
    // - Next 17.0s: 100ms polls (170 iterations) for large/network workbooks & slow COM add-ins.
    constexpr int kFastPolls  = 150; // 150 * 20ms  = 3000ms
    constexpr int kTotalPolls = 320; // + 170 * 100ms = 20000ms total
    for (int i = 0; i < kTotalPolls; ++i) {
        if (args->keepRunning && !args->keepRunning->load(std::memory_order_acquire)) {
            return 0;
        }
        if (!IsPidStillAlive(args->pid)) {
            return 0;
        }
        if (args->expectedCreateTime100ns != 0ULL) {
            const uint64_t liveCt = QueryPidCreateTime100ns(args->pid);
            if (liveCt != 0ULL && liveCt != args->expectedCreateTime100ns) {
                return 0; // PID was recycled by a different process; stop cleanly
            }
        }
        bool waitOtherThread = false;
        {
            std::lock_guard<std::mutex> lock(g_injCacheMutex);
            auto it = g_pidStates.find(args->pid);
            if (it != g_pidStates.end()) {
                const bool sameInstance =
                    (args->expectedCreateTime100ns == 0ULL ||
                     it->second.createTime100ns == 0ULL ||
                     it->second.createTime100ns == args->expectedCreateTime100ns);
                if (sameInstance) {
                    if (it->second.settled || it->second.remoteLoadQueued) {
                        return 0;
                    }
                    if (it->second.inFlight) {
                        waitOtherThread = true;
                    }
                }
            }
        }
        if (waitOtherThread) {
            Sleep(20);
            continue;
        }
        // Check sleeping Office Startup Boost background warmup on poll 0 and every 10th poll
        // (avoids per-20ms command-line / parent-PID overhead on normal interactive launches).
        if ((i == 0 || (i % 10) == 0) && IsOfficeStartupBoostPid(args->pid)) {
            return 0;
        }
        if (IsProcessReadyForClickToRunInjection(args->pid)) {
            TryInjectSinglePid(
                args->pid, args->nameLower,
                args->hook64Path, args->helper32Path, args->hook32Path,
                args->userExclusions);
            bool done = false;
            {
                std::lock_guard<std::mutex> lock(g_injCacheMutex);
                auto it = g_pidStates.find(args->pid);
                done = (it != g_pidStates.end() &&
                        (it->second.settled || it->second.remoteLoadQueued || it->second.attempts > 0));
            }
            if (done) {
                return 0;
            }
        }
        Sleep(i < kFastPolls ? 20 : 100);
    }
    return 0;
}

void ScheduleClickToRunGoldenWindowInject(
    DWORD pid,
    const std::wstring& nameLower,
    const std::wstring& hook64Path,
    const std::wstring& helper32Path,
    const std::wstring& hook32Path,
    const std::vector<std::wstring>& userExclusions,
    const std::atomic<bool>* keepRunning)
{
    if (pid <= 4) return;
    const uint64_t liveCt = QueryPidCreateTime100ns(pid);
    {
        std::lock_guard<std::mutex> lock(g_injCacheMutex);
        PidState& st = GetOrResetPidStateLocked(pid, liveCt);
        if (st.settled || st.remoteLoadQueued) return;
        if (g_c2rWaitingPids.count(pid) != 0) return;
        if (g_activeC2rWaiters.load(std::memory_order_acquire) >= kMaxConcurrentC2rWaiters) return;
        g_c2rWaitingPids.insert(pid);
    }
    g_activeC2rWaiters.fetch_add(1, std::memory_order_acq_rel);

    auto* args = new ClickToRunWaitArgs{
        pid, liveCt, nameLower, hook64Path, helper32Path, hook32Path, userExclusions, keepRunning
    };
    if (!QueueUserWorkItem(ClickToRunGoldenWindowWaitWorker, args, WT_EXECUTELONGFUNCTION)) {
        delete args;
        {
            std::lock_guard<std::mutex> lock(g_injCacheMutex);
            g_c2rWaitingPids.erase(pid);
        }
        g_activeC2rWaiters.fetch_sub(1, std::memory_order_acq_rel);
    }
}

std::wstring ToLower(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
    return s;
}

ULONGLONG BackoffMsForAttempt(int attempt) noexcept {
    switch (attempt) {
        case 1:  return 250ULL;
        case 2:  return 750ULL;
        case 3:  return 2000ULL;
        default: return 5000ULL;
    }
}

bool IsProcessHandleTerminatingOrExited(HANDLE hProc) noexcept {
    if (!hProc) return true;
    DWORD exitCode = STILL_ACTIVE;
    if (GetExitCodeProcess(hProc, &exitCode) && exitCode != STILL_ACTIVE) {
        return true;
    }
    if (WaitForSingleObject(hProc, 0) == WAIT_OBJECT_0) {
        return true;
    }
    return false;
}

bool IsPidStillAlive(DWORD pid) noexcept {
    if (pid <= 4) return false;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid);
    if (!h) {
        DWORD err = GetLastError();
        return err != ERROR_INVALID_PARAMETER;
    }
    bool alive = !IsProcessHandleTerminatingOrExited(h);
    CloseHandle(h);
    return alive;
}

InjectOutcome InvokeHelper32Inject(
    const std::wstring& helper32Path,
    DWORD pid,
    const std::wstring& hook32Path,
    const DiagProcessInfo* targetInfo)
{
    if (GetFileAttributesW(helper32Path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        LogRenderFailure(DiagLevel::Error, L"INJECT", L"helper32_missing", L"InvokeHelper32Inject",
            L"32-bit helper executable not found: " + helper32Path, ERROR_FILE_NOT_FOUND, 0, 0, targetInfo, nullptr, true);
        return InjectOutcome::Failed;
    }

    std::wstring cmd = L"\"" + helper32Path + L"\" --inject " + std::to_wstring(pid) + L" \"" + hook32Path + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};

    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        DWORD err = GetLastError();
        LogRenderFailure(DiagLevel::Error, L"INJECT", L"helper32_launch_failed", L"InvokeHelper32Inject",
            L"Failed to launch saeot_helper32.exe for WoW64 process injection", err, 0, 0, targetInfo, nullptr, true);
        return InjectOutcome::Failed;
    }
    // Wait generously (> InjectDllSameArch's 3500ms loader-lock wait) so 32-bit Qt/heavy apps don't time out!
    DWORD waitRes = WaitForSingleObject(pi.hProcess, 5000);
    DWORD exitCode = kHelper32ExitFailed;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (waitRes != WAIT_OBJECT_0) {
        if (!IsPidStillAlive(pid)) {
            return InjectOutcome::TargetExited;
        }
        DiagEvent ev{};
        ev.level      = DiagLevel::Info;
        ev.category   = L"INJECT";
        ev.event      = L"helper32_loader_lock_deferred";
        ev.site       = L"InvokeHelper32Inject";
        ev.win32Error = WAIT_TIMEOUT;
        ev.detail     = L"saeot_helper32.exe timed out (5000ms) while target held OS loader lock; polling module load without re-spawning";
        ev.target     = targetInfo;
        LogDiagEventOnce(ev);
        return InjectOutcome::LoaderLockTimeout;
    }
    if (exitCode == kHelper32ExitOk) {
        return InjectOutcome::Succeeded;
    }
    if (exitCode == kHelper32ExitTargetExited) {
        return InjectOutcome::TargetExited;
    }
    if (exitCode == kHelper32ExitSandboxProtected) {
        return InjectOutcome::SandboxProtected;
    }
    if (exitCode == kHelper32ExitLoaderLockTimeout) {
        return InjectOutcome::LoaderLockTimeout;
    }
    if (exitCode == kHelper32ExitDeferred) {
        return InjectOutcome::Deferred;
    }
    if (exitCode == kHelper32ExitLoadLibraryRejected) {
        // helper32 already logged the exact INJECT/load_library_returned_null record; do not emit duplicate helper32_failed!
        return InjectOutcome::LoadLibraryRejected;
    }
    // Short-lived processes often terminate while saeot_helper32.exe is launching; do not log false errors.
    if (!IsPidStillAlive(pid)) {
        return InjectOutcome::TargetExited;
    }
    if (HANDLE hCheck = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        KernelSandboxBlockReason sb = QueryProcessKernelSandboxBlock(hCheck);
        CloseHandle(hCheck);
        if (sb != KernelSandboxBlockReason::None) {
            return InjectOutcome::SandboxProtected;
        }
    }
    // Note: pass 0 for win32Error (helper32 exit code is NOT a Win32 error code).
    LogRenderFailure(DiagLevel::Error, L"INJECT", L"helper32_failed", L"InvokeHelper32Inject",
        L"saeot_helper32.exe exited with code " + std::to_wstring(exitCode) + L" while injecting saeot_hook32.dll",
        0, 0, 0, targetInfo, nullptr, true);
    return InjectOutcome::Failed;
}

DiagProcessInfo BuildTargetDiagInfo(DWORD pid, const std::wstring& nameLower, const std::wstring& fullPath, uint16_t targetMachine) {
    DiagProcessInfo info{};
    info.pid  = pid;
    info.proc = nameLower;
    info.path = fullPath;
    info.arch = (targetMachine != IMAGE_FILE_MACHINE_UNKNOWN)
        ? MachineTypeToArchName(targetMachine)
        : GetCurrentBuildArchName();
    info.cig  = 0;
    if (!fullPath.empty()) {
        PeExecInfo pe{};
        if (QueryExecutablePeInfo(fullPath, pe)) {
            if (pe.IsGuiSubsystem())          info.subsystem = L"GUI";
            else if (pe.IsConsoleSubsystem()) info.subsystem = L"CUI";
            else                              info.subsystem = L"OTHER";
        }
    }
    info.modules = ClassifyProcessRenderingModules(pid);
    return info;
}

bool HasAnyVisibleWindowForPid(DWORD pid) noexcept {
    return HasVisibleTopLevelWindowForPid(pid);
}

// Returns true if the process was created very recently (< maxAgeMs), indicating a freshly launched
// app (e.g. fast-starting P4Merge/Qt/Win32 tool) that should be hooked before it paints its first frame.
bool IsFreshlyStartedProcess(DWORD pid, ULONGLONG maxAgeMs) noexcept {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return false;
    FILETIME createFt{}, exitFt{}, kernFt{}, userFt{};
    bool fresh = false;
    if (GetProcessTimes(h, &createFt, &exitFt, &kernFt, &userFt)) {
        FILETIME nowFt{};
        GetSystemTimeAsFileTime(&nowFt);
        ULARGE_INTEGER c{}, n{};
        c.LowPart = createFt.dwLowDateTime; c.HighPart = createFt.dwHighDateTime;
        n.LowPart = nowFt.dwLowDateTime;    n.HighPart = nowFt.dwHighDateTime;
        if (n.QuadPart >= c.QuadPart) {
            ULONGLONG ageMs = (n.QuadPart - c.QuadPart) / 10000ULL;
            fresh = (ageMs <= maxAgeMs);
        }
    }
    CloseHandle(h);
    return fresh;
}

// Generalized, app-name-agnostic eligibility check for a non-visible or newly-spawned PID:
// - Any freshly launched (<3s) Windows GUI-subsystem binary (IMAGE_SUBSYSTEM_WINDOWS_GUI) is injected
//   immediately so fast-starting tools (P4Merge, diff viewers, Qt/Win32 apps) are hooked BEFORE first paint.
// - Already-running background processes must have loaded an actual GUI/font framework DLL
//   (DirectWrite/D2D/GDI+/Qt/Chromium/Skia/WPF/Java/FreeType/GTK/UxTheme) so headless driver/service
//   daemons that never render UI text remain completely untouched!
bool IsDescendantOfAntiCheatProcess(DWORD pid) {
    DWORD cur = pid;
    for (int depth = 0; depth < 3; ++depth) {
        DWORD parentPid = GetParentProcessId(cur);
        if (parentPid <= 4 || parentPid == cur) break;
        std::wstring parentPath, parentNameLower;
        if (GetProcessFullImagePath(parentPid, parentPath, &parentNameLower)) {
            if (IsAntiCheatProcessName(parentNameLower) ||
                IsAntiCheatProtectedImagePath(parentPath)) {
                return true;
            }
        }
        cur = parentPid;
    }
    return false;
}

bool IsGeneralizedGuiOrFontProcess(DWORD pid, const std::wstring& fullPath, bool allowModuleScan) {
    // Never touch anti-cheat launchers/games or Chromium/CEF non-rendering subprocesses
    // (--type=gpu-process, --type=utility, --type=crashpad-handler, etc. never draw UI text!).
    // Note: Interactive GPU companion/overlay apps (NVIDIA App, NVIDIA Overlay, NVIDIA Web Helper
    // main/renderer, AMD Adrenalin, Intel Arc, RTSS, MSI Afterburner, RaiDrive) ARE allowed and
    // run with active macOS FreeType font rendering via Safe Font-Only Mode!
    if (IsAntiCheatProtectedImagePath(fullPath) || IsNonRenderingChromiumSubprocessPid(pid)) {
        return false;
    }

    // Console hosts (conhost.exe / OpenConsole.exe) and COM surrogates (dllhost.exe) have PE subsystem GUI
    // even when running headless for ConPTY or background COM services:
    // - conhost/OpenConsole: ONLY inject when owning a visible ConsoleWindowClass window!
    // - dllhost.exe: ONLY inject when matching an interactive shell UI COM Surrogate AppID (e.g. font
    //   installation progress dialog, elevated file operation progress, Photo Viewer) or owning a visible UI window!
    if (!fullPath.empty()) {
        size_t sl = fullPath.find_last_of(L"\\/");
        std::wstring baseLower = ToLower(sl == std::wstring::npos ? fullPath : fullPath.substr(sl + 1));
        if (IsConsoleHostProcessName(baseLower)) {
            return false;
        }
        if (IsComSurrogateProcessName(baseLower)) {
            return IsInteractiveUiComSurrogatePid(pid) || HasVisibleTopLevelWindowForPid(pid);
        }
        if (IsMsiInstallerProcessName(baseLower)) {
            return IsInteractiveMsiInstallerPid(pid) || HasVisibleTopLevelWindowForPid(pid);
        }
        if (IsJavaConsoleLauncherProcessName(baseLower)) {
            if (IsInteractiveJavaUiPid(pid, fullPath) || HasVisibleTopLevelWindowForPid(pid)) {
                return true;
            }
        }
        if (IsPowerShellConsoleCompatProcessName(baseLower)) {
            return IsInteractiveWinPowerShellPid(pid);
        }
    }

    // Skip suspended (CREATE_SUSPENDED / AppCompat Fondue hold / UWP frozen) or uninitialized processes
    // until their loader finishes mapping kernel32.dll and a thread resumes.
    if (IsProcessSuspendedOrUninitialized(pid)) {
        return false;
    }

    PeExecInfo pe{};
    const bool isGuiSub = (!fullPath.empty() && QueryExecutablePeInfo(fullPath, pe) && pe.IsGuiSubsystem());
    if (isGuiSub && IsFreshlyStartedProcess(pid, 3000ULL)) {
        return true;
    }
    if (allowModuleScan) {
        uint32_t mods = ClassifyProcessRenderingModules(pid);
        if (HasGuiOrFontFrameworkFlags(mods)) {
            return true;
        }
    }
    return false;
}

void TryInjectSinglePid(
    DWORD pid,
    const std::wstring& nameLower,
    const std::wstring& hook64Path,
    const std::wstring& helper32Path,
    const std::wstring& hook32Path,
    const std::vector<std::wstring>& userExclusions)
{
    if (pid <= 4 || pid == GetCurrentProcessId()) return;

    const ULONGLONG now = GetTickCount64();
    const uint64_t liveCreateTime100ns = QueryPidCreateTime100ns(pid);
    bool alreadyQueuedRemoteLoad = false;
    bool deferBackoffActive = false;
    int attemptNum = 0;

    // CRITICAL MUTUAL EXCLUSION (eliminates concurrent double-injection into EXCEL.EXE):
    // ClickToRunGoldenWindowWaitWorker (threadpool), ETW worker, WinEvent callback, and periodic
    // sweeps can all target the same PID simultaneously. Atomically claim per-PID `inFlight` here
    // so AT MOST ONE thread can probe & call CreateRemoteThread(LoadLibraryW) for `pid` at a time!
    // Also resets stale PidState if Windows rapidly recycled this PID after a close -> reopen!
    {
        std::lock_guard<std::mutex> lock(g_injCacheMutex);
        PidState& st = GetOrResetPidStateLocked(pid, liveCreateTime100ns);
        if (st.settled || st.inFlight) return;
        if (st.attempts >= kMaxRetryAttempts) {
            st.settled = true;
            return;
        }
        if (st.attempts > 0 && now < st.nextRetryTick) return;
        deferBackoffActive = (st.attempts == 0 && st.deferredCount > 0 && now < st.nextRetryTick);
        st.inFlight = true;
        alreadyQueuedRemoteLoad = st.remoteLoadQueued;
    }

    struct InFlightGuard {
        DWORD targetPid;
        ~InFlightGuard() {
            std::lock_guard<std::mutex> lock(g_injCacheMutex);
            auto it = g_pidStates.find(targetPid);
            if (it != g_pidStates.end()) {
                it->second.inFlight = false;
            }
        }
    } inFlightGuard{ pid };

    // Evaluate deferred early wake-up OUTSIDE g_injCacheMutex (avoids holding global mutex during
    // EnumWindows / SendMessageTimeoutW):
    // - For Office Click-to-Run apps, strictly honor IsProcessReadyForClickToRunInjection (NEVER wake
    //   early just because MsoSplash or a freshly-shown non-settled XLMAIN became visible!).
    // - For standard GUI apps, wake early as soon as a real visible top-level window appears.
    if (deferBackoffActive) {
        if (IsOfficeClickToRunAppProcessName(nameLower)) {
            if (!IsProcessReadyForClickToRunInjection(pid)) {
                return;
            }
        } else {
            std::wstring deferPath;
            if (IsGpuOverlayOrCefUiProcessName(nameLower) ||
                (GetProcessFullImagePath(pid, deferPath) && IsGpuOverlayOrCefUiImagePath(deferPath))) {
                // Respect post-settle backoff for GPU companion / CEF suites (NVIDIA App, Overlay,
                // CefViewWing, Wallpaper Engine, libcef.dll hosts) so rapid startup WinEvents never
                // spam before plugin & CEF broker bootstrap completes.
                return;
            }
            if (!HasVisibleTopLevelWindowForPid(pid) &&
                !HasGuiOrFontFrameworkFlags(ClassifyProcessRenderingModules(pid))) {
                return;
            }
        }
    }

    auto markSettled = [&](bool isCig, bool isAntiCheat = false) {
        std::lock_guard<std::mutex> lock(g_injCacheMutex);
        PidState& st = g_pidStates[pid];
        st.settled = true;
        st.isCig = isCig;
        if (isAntiCheat) {
            st.isAntiCheatSkip = true;
            st.createTime100ns = 0ULL; // Never open handles again to settled anti-cheat games!
        }
        if (isCig) g_cigProtectedPids.insert(pid);
    };

    auto markDeferred = [&](int maxDeferCount = 8, bool fastClickToRun = false, bool neverSettle = false) {
        std::lock_guard<std::mutex> lock(g_injCacheMutex);
        PidState& st = g_pidStates[pid];
        if (st.deferredCount < 1000000) st.deferredCount++;
        const ULONGLONG waitMs = fastClickToRun
            ? ((st.deferredCount <= 25) ? 20ULL : (st.deferredCount <= 50 ? 50ULL : 200ULL))
            : ((st.deferredCount <= 4) ? 500ULL : (st.deferredCount <= 10 ? 1200ULL : 2500ULL));
        st.nextRetryTick = GetTickCount64() + waitMs;
        if (!neverSettle && st.deferredCount >= maxDeferCount) {
            st.settled = true;
        }
    };

    if (IsProcessExcluded(nameLower, userExclusions)) {
        markSettled(false);
        return;
    }

    DWORD procSession = 0;
    if (!ProcessIdToSessionId(pid, &procSession) || procSession == 0) {
        markSettled(false);
        return;
    }

    std::wstring targetPath;
    GetProcessFullImagePath(pid, targetPath);
    if (IsAntiCheatProtectedImagePath(targetPath) || IsDescendantOfAntiCheatProcess(pid)) {
        DiagProcessInfo acInfo{};
        acInfo.pid  = pid;
        acInfo.proc = nameLower;
        acInfo.path = targetPath;
        DiagEvent acEv{};
        acEv.level    = DiagLevel::Info;
        acEv.category = L"INJECT";
        acEv.event    = L"inject_skipped_anticheat";
        acEv.site     = L"TryInjectSinglePid";
        acEv.detail   = L"Skipped anti-cheat launcher or anti-cheat-protected game process cleanly (zero VM/thread probe)";
        acEv.target   = &acInfo;
        LogDiagEventOnce(acEv);
        markSettled(false, /*isAntiCheat=*/true);
        return;
    }
    if (IsNonRenderingChromiumSubprocessPid(pid)) {
        DiagProcessInfo subInfo{};
        subInfo.pid  = pid;
        subInfo.proc = nameLower;
        subInfo.path = targetPath;
        DiagEvent subEv{};
        subEv.level    = DiagLevel::Info;
        subEv.category = L"INJECT";
        subEv.event    = L"inject_skipped_non_rendering_subprocess";
        subEv.site     = L"TryInjectSinglePid";
        subEv.detail   = L"Skipped Chromium/CEF non-rendering subprocess (--type=gpu-process/utility/crashpad); renderer, UI, and UtilWin file-dialog helpers stay hooked";
        subEv.target   = &subInfo;
        LogDiagEventOnce(subEv);
        markSettled(false);
        return;
    }

    // Do NOT inject, burn retries, or permanently settle suspended / pre-init processes
    // (including CREATE_SUSPENDED, AppCompat holds, suspended UWP apps, and Microsoft 365
    // Office Startup Boost pre-warmed paused EXCEL.EXE / WINWORD.EXE processes!).
    // Keeping neverSettle=true lets WinEvent EVENT_OBJECT_SHOW wake us immediately when resumed!
    if (!alreadyQueuedRemoteLoad && IsProcessSuspendedOrUninitialized(pid)) {
        markDeferred(/*maxDeferCount=*/8, /*fastClickToRun=*/false, /*neverSettle=*/true);
        return;
    }

    // Cygwin/MSYS2 terminals (e.g. standalone Git Bash mintty.exe) invoke /etc/profile.d/git-prompt.sh
    // -> git.exe during the first ~100-900ms, where msys-2.0.dll switches /dev/ptyX to -icanon -echo
    // while waiting on a ~40ms CSI 6n DSR reply from mintty's UI loop. Wait until startup settles
    // (uptime >= 1500ms AND visible top-level window) so we never stall the initial DSR handshake!
    if (!alreadyQueuedRemoteLoad && IsCygwinMsysTerminalProcessName(nameLower)) {
        bool settled = false;
        if (liveCreateTime100ns != 0ULL && HasVisibleTopLevelWindowForPid(pid)) {
            FILETIME ftNow{};
            GetSystemTimeAsFileTime(&ftNow);
            ULARGE_INTEGER uNow{};
            uNow.LowPart  = ftNow.dwLowDateTime;
            uNow.HighPart = ftNow.dwHighDateTime;
            const uint64_t uptimeMs = (uNow.QuadPart >= liveCreateTime100ns)
                ? ((uNow.QuadPart - liveCreateTime100ns) / 10000ULL)
                : 0ULL;
            if (uptimeMs >= 1500ULL) {
                settled = true;
            }
        }
        if (!settled) {
            markDeferred(/*maxDeferCount=*/30, /*fastClickToRun=*/false, /*neverSettle=*/true);
            return;
        }
    }

    // GPU companion / overlay / CEF suites (NVIDIA App, NVIDIA Overlay, AMD Adrenalin, RTSS, etc.):
    // NVIDIA App loads libcef.dll + chrome_elf.dll + 19 concurrent plugins during t=0..800ms, while
    // its --type=renderer executes sandbox::TargetServices::LowerToken() during t=0..200ms.
    // Defer remote injection until bootstrap settles (main >= 1500ms & WM_NULL responsive if visible;
    // renderer >= 450ms) so we NEVER race LdrpLoaderLock or mid-LowerToken lockdown!
    if (!alreadyQueuedRemoteLoad &&
        (IsGpuOverlayOrCefUiProcessName(nameLower) || IsGpuOverlayOrCefUiImagePath(targetPath)))
    {
        uint64_t uptimeMs = 0ULL;
        if (liveCreateTime100ns != 0ULL) {
            FILETIME ftNow{};
            GetSystemTimeAsFileTime(&ftNow);
            ULARGE_INTEGER uNow{};
            uNow.LowPart  = ftNow.dwLowDateTime;
            uNow.HighPart = ftNow.dwHighDateTime;
            if (uNow.QuadPart >= liveCreateTime100ns) {
                uptimeMs = (uNow.QuadPart - liveCreateTime100ns) / 10000ULL;
            }
        }
        std::wstring procCmdLine;
        const bool isRendererSub = QueryProcessCommandLineW(pid, procCmdLine) &&
            IsChromiumRendererSubprocessCommandLine(procCmdLine);
        bool hasVisWin = false;
        const bool visResponsive = isRendererSub
            ? false
            : HasResponsiveVisibleTopLevelWindowForPid(pid, hasVisWin);
        if (!EvaluateGpuOverlayCefStartupSettled(uptimeMs, isRendererSub, hasVisWin, visResponsive)) {
            markDeferred(/*maxDeferCount=*/30, /*fastClickToRun=*/false, /*neverSettle=*/true);
            return;
        }
    }

    // For Microsoft Office Click-to-Run (.c2r) & embedded Detours (.detourc) processes (e.g. Excel,
    // Word, PowerPoint opening a document directly), wait until AppVIsvSubsystems*.dll & .detourc
    // finish startup bootstrap (settled pre-Frame-1 window OR visible window) before injecting!
    bool isClickToRunTarget = IsOfficeClickToRunAppProcessName(nameLower);
    if (!isClickToRunTarget && !targetPath.empty()) {
        PeExecInfo c2rPe{};
        if (QueryExecutablePeInfo(targetPath, c2rPe) && c2rPe.IsClickToRunOrDetoursInstrumented()) {
            isClickToRunTarget = true;
        }
    }
    if (!alreadyQueuedRemoteLoad && isClickToRunTarget && !IsProcessReadyForClickToRunInjection(pid)) {
        const bool isBoostSleeping = IsOfficeStartupBoostPid(pid);
        markDeferred(/*maxDeferCount=*/60, /*fastClickToRun=*/!isBoostSleeping, /*neverSettle=*/true);
        if (!isBoostSleeping) {
            // Ensure our 20ms Golden-Window waiter is active even if triggered via WinEvent/sweep without ETW!
            ScheduleClickToRunGoldenWindowInject(
                pid, nameLower, hook64Path, helper32Path, hook32Path, userExclusions, nullptr);
        }
        return;
    }

    {
        std::lock_guard<std::mutex> lock(g_injCacheMutex);
        PidState& st = g_pidStates[pid];
        if (st.settled) return;
        st.attempts++;
        attemptNum = st.attempts;
        // Optimistically set backoff immediately so rapid-fire WinEvents never re-enter concurrently
        st.nextRetryTick = GetTickCount64() + BackoffMsForAttempt(attemptNum);
    }

    auto markRetry = [&](bool timedOutLoaderLock) {
        std::lock_guard<std::mutex> lock(g_injCacheMutex);
        PidState& st = g_pidStates[pid];
        // Once a remote LoadLibraryW thread is pending behind the loader lock, keep remoteLoadQueued=true
        // permanently for this PID so subsequent polls NEVER spawn duplicate remote threads!
        if (timedOutLoaderLock) {
            st.remoteLoadQueued = true;
        }
        st.nextRetryTick = GetTickCount64() + BackoffMsForAttempt(st.attempts);
        if (st.attempts >= kMaxRetryAttempts) {
            st.settled = true;
        }
    };

    HANDLE hQuery = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid);
    if (!hQuery) {
        DWORD err = GetLastError();
        if (err == ERROR_INVALID_PARAMETER) {
            markSettled(false); // Process already exited
        } else {
            markRetry(false);
        }
        return;
    }

    if (IsProcessHandleTerminatingOrExited(hQuery)) {
        CloseHandle(hQuery);
        markSettled(false);
        return;
    }

    // Never attempt unsigned DLL injection into kernel-locked-down sandbox processes:
    // - Code Integrity Guard (MicrosoftSignedOnly / StoreSignedOnly: Chrome/Edge/Electron renderers)
    // - Win32k Lockdown (DisallowWin32kSystemCalls: Firefox content / sandboxed renderers)
    // - Untrusted Mandatory Integrity (SECURITY_MANDATORY_UNTRUSTED_RID / USER_LOCKDOWN restricted token)
    KernelSandboxBlockReason sbReason = QueryProcessKernelSandboxBlock(hQuery);
    if (sbReason != KernelSandboxBlockReason::None) {
        CloseHandle(hQuery);
        const bool isCig = (sbReason == KernelSandboxBlockReason::CodeIntegrity);
        DiagProcessInfo skipInfo{};
        skipInfo.pid  = pid;
        skipInfo.proc = nameLower;
        skipInfo.cig  = isCig ? 1 : 0;
        DiagEvent skipEv{};
        skipEv.level    = DiagLevel::Info;
        skipEv.category = L"INJECT";
        skipEv.event    = L"inject_skipped_sandbox_policy";
        skipEv.site     = L"TryInjectSinglePid";
        skipEv.detail   = std::wstring(L"Skipped kernel-restricted sandbox process (") +
                          KernelSandboxBlockReasonName(sbReason) + L")";
        skipEv.target   = &skipInfo;
        LogDiagEventOnce(skipEv);
        markSettled(isCig);
        return;
    }

    uint16_t targetMachine = IMAGE_FILE_MACHINE_UNKNOWN;
    const bool archOk = QueryProcessRuntimeMachine(hQuery, targetPath, targetMachine);
    CloseHandle(hQuery);
    if (!archOk || targetMachine == IMAGE_FILE_MACHINE_UNKNOWN) {
        markRetry(false);
        return;
    }

    DiagProcessInfo targetInfo = BuildTargetDiagInfo(pid, nameLower, targetPath, targetMachine);
    const uint16_t hostMachine = GetCurrentBinaryMachine();
    const TargetHookStrategy strategy = ClassifyTargetHookStrategy(hostMachine, targetMachine);

    if (strategy == TargetHookStrategy::UnsupportedCrossArch) {
        DiagEvent skipEv{};
        skipEv.level    = DiagLevel::Info;
        skipEv.category = L"INJECT";
        skipEv.event    = L"inject_skipped_cross_arch";
        skipEv.site     = L"TryInjectSinglePid";
        skipEv.detail   = std::wstring(L"Skipped cross-architecture target (host=") +
                          MachineTypeToArchName(hostMachine) + L", target=" +
                          MachineTypeToArchName(targetMachine) +
                          L"); uses system Avalon.Graphics calibration without incompatible DLL injection";
        skipEv.target   = &targetInfo;
        LogDiagEventOnce(skipEv);
        markSettled(false);
        return;
    }

    bool injectedOrLoaded = false;
    bool alreadyLoaded = false;
    bool timedOutLoaderLock = alreadyQueuedRemoteLoad;
    InjectOutcome outcome = alreadyQueuedRemoteLoad ? InjectOutcome::LoaderLockTimeout : InjectOutcome::Failed;
    if (strategy == TargetHookStrategy::Wow64Helper32) {
        if (IsModuleLoadedInProcess(pid, L"saeot_hook32.dll")) {
            injectedOrLoaded = true;
            alreadyLoaded = !alreadyQueuedRemoteLoad;
            outcome = InjectOutcome::Succeeded;
        } else if (!alreadyQueuedRemoteLoad) {
            LogRenderAttempt(L"INJECT", L"inject_attempt", L"TryInjectSinglePid",
                L"Attempting WoW64 x86 hook injection via saeot_helper32 (attempt #" + std::to_wstring(attemptNum) + L")",
                &targetInfo);
            outcome = InvokeHelper32Inject(helper32Path, pid, hook32Path, &targetInfo);
            injectedOrLoaded = (outcome == InjectOutcome::Succeeded);
            timedOutLoaderLock = (outcome == InjectOutcome::LoaderLockTimeout);
            if (!injectedOrLoaded && outcome == InjectOutcome::Failed &&
                IsModuleLoadedInProcess(pid, L"saeot_hook32.dll")) {
                injectedOrLoaded = true;
                outcome = InjectOutcome::Succeeded;
            }
        }
    } else {
        size_t sl = hook64Path.find_last_of(L"\\/");
        std::wstring nativeDllName = (sl == std::wstring::npos) ? hook64Path : hook64Path.substr(sl + 1);
        if (IsModuleLoadedInProcess(pid, nativeDllName.c_str())) {
            injectedOrLoaded = true;
            alreadyLoaded = !alreadyQueuedRemoteLoad;
            outcome = InjectOutcome::Succeeded;
        } else if (!alreadyQueuedRemoteLoad) {
            LogRenderAttempt(L"INJECT", L"inject_attempt", L"TryInjectSinglePid",
                L"Attempting same-arch hook injection with " + nativeDllName + L" (attempt #" + std::to_wstring(attemptNum) + L")",
                &targetInfo);
            injectedOrLoaded = InjectDllSameArch(pid, hook64Path, &timedOutLoaderLock, &outcome);
        }
    }

    if (injectedOrLoaded) {
        if (!alreadyLoaded) {
            DiagEvent okEv{};
            okEv.level    = DiagLevel::Info;
            okEv.category = L"INJECT";
            okEv.event    = L"inject_ok";
            okEv.site     = L"TryInjectSinglePid";
            okEv.detail   = L"Hook DLL loaded cleanly into target process (attempt #" + std::to_wstring(attemptNum) + L")";
            okEv.target   = &targetInfo;
            LogDiagEvent(okEv);
        }
        markSettled(false);
    } else if (outcome == InjectOutcome::TargetExited) {
        markSettled(false);
    } else if (outcome == InjectOutcome::Deferred) {
        markDeferred();
    } else if (outcome == InjectOutcome::LoadLibraryRejected) {
        // Target explicitly returned NULL from LoadLibraryW (anti-cheat, EDR, or AppContainer ACL).
        // InjectDllSameArch already self-healed ACLs and logged the exact load_library_returned_null record;
        // settle this PID cleanly so we don't spam 5x retries + helper32_failed + inject_retries_exhausted!
        markSettled(false);
    } else if (outcome == InjectOutcome::SandboxProtected) {
        bool isCig = false;
        if (HANDLE hPost = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
            isCig = HasCodeIntegrityGuard(hPost);
            CloseHandle(hPost);
        }
        markSettled(isCig);
    } else {
        if (attemptNum >= kMaxRetryAttempts) {
            if (!IsPidStillAlive(pid)) {
                markSettled(false);
                return;
            }
            if (HANDLE hPost = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
                KernelSandboxBlockReason postSb = QueryProcessKernelSandboxBlock(hPost);
                CloseHandle(hPost);
                if (postSb != KernelSandboxBlockReason::None) {
                    markSettled(postSb == KernelSandboxBlockReason::CodeIntegrity);
                    return;
                }
            }
            // If the target stayed suspended, uninitialized, or never loaded any GUI/font rendering
            // framework and has no visible window (e.g. a stalled SFX/bootstrapper or headless broker),
            // settle cleanly as Info rather than alarming the user with a false ERROR notification.
            const uint32_t postMods = ClassifyProcessRenderingModules(pid);
            const bool headlessNoFontFramework = !HasGuiOrFontFrameworkFlags(postMods) && !HasAnyVisibleWindowForPid(pid);
            if (timedOutLoaderLock || IsProcessSuspendedOrUninitialized(pid) || postMods == kFontModNone || headlessNoFontFramework) {
                DiagEvent stallEv{};
                stallEv.level      = DiagLevel::Info;
                stallEv.category   = L"INJECT";
                stallEv.event      = L"inject_deferred_stalled";
                stallEv.site       = L"TryInjectSinglePid";
                stallEv.win32Error = timedOutLoaderLock ? WAIT_TIMEOUT : 0;
                stallEv.detail     = L"Target remained stalled/suspended or headless without GUI font frameworks across polling window; settling without error";
                stallEv.target     = &targetInfo;
                LogDiagEventOnce(stallEv);
                markSettled(false);
                return;
            }
            LogRenderFailure(DiagLevel::Error, L"INJECT", L"inject_retries_exhausted", L"TryInjectSinglePid",
                L"Exhausted all " + std::to_wstring(kMaxRetryAttempts) + L" injection attempts; process could not be hooked",
                0, 0, 0, &targetInfo, nullptr, true);
        }
        markRetry(timedOutLoaderLock);
    }
}

struct WindowPidCollector {
    std::unordered_set<DWORD> pids;
};

BOOL CALLBACK CollectChildUwpPids(HWND hwnd, LPARAM lParam) {
    auto* col = reinterpret_cast<WindowPidCollector*>(lParam);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid > 4) col->pids.insert(pid);
    return TRUE;
}

BOOL CALLBACK CollectTopGuiPids(HWND hwnd, LPARAM lParam) {
    if (!IsWindowVisible(hwnd)) return TRUE;
    RECT rc{};
    const bool hasArea = GetWindowRect(hwnd, &rc) && (rc.right > rc.left) && (rc.bottom > rc.top);
    const bool hasCaption = (GetWindowLongW(hwnd, GWL_STYLE) & WS_CAPTION) == WS_CAPTION;
    if (!hasArea && !hasCaption) return TRUE;
    auto* col = reinterpret_cast<WindowPidCollector*>(lParam);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid > 4) {
        col->pids.insert(pid);
        // For UWP / WinUI 3 apps hosted inside ApplicationFrameHost, discover hosted CoreWindow PIDs too!
        wchar_t cls[64]{};
        if (GetClassNameW(hwnd, cls, _countof(cls)) > 0 && wcscmp(cls, L"ApplicationFrameWindow") == 0) {
            EnumChildWindows(hwnd, CollectChildUwpPids, lParam);
        }
    }
    return TRUE;
}

void PruneExitedPids(const std::unordered_set<DWORD>& alivePids) {
    std::lock_guard<std::mutex> lock(g_injCacheMutex);
    for (auto it = g_pidStates.begin(); it != g_pidStates.end(); ) {
        if (alivePids.find(it->first) == alivePids.end()) {
            it = g_pidStates.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = g_cigProtectedPids.begin(); it != g_cigProtectedPids.end(); ) {
        if (alivePids.find(*it) == alivePids.end()) {
            it = g_cigProtectedPids.erase(it);
        } else {
            ++it;
        }
    }
}

} // namespace

bool IsProcessWow64(HANDLE hProcess, bool& outIsWow64) {
    outIsWow64 = false;
    uint16_t machine = IMAGE_FILE_MACHINE_UNKNOWN;
    if (!QueryProcessRuntimeMachine(hProcess, L"", machine)) {
        return false;
    }
    outIsWow64 = (machine == IMAGE_FILE_MACHINE_I386);
    return true;
}

bool IsModuleLoadedInProcess(DWORD pid, const wchar_t* moduleFileName) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap == INVALID_HANDLE_VALUE) return false;

    std::wstring target = ToLower(moduleFileName);
    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);
    bool found = false;
    if (Module32FirstW(snap, &me)) {
        do {
            if (ToLower(me.szModule) == target) {
                found = true;
                break;
            }
        } while (Module32NextW(snap, &me));
    }
    CloseHandle(snap);
    return found;
}

bool ShouldInjectWindowEventPid(DWORD pid, bool windowVisible) {
    if (pid <= 4 || pid == GetCurrentProcessId()) return false;
    if (windowVisible) return true;
    std::wstring fullPath;
    if (!GetProcessFullImagePath(pid, fullPath) || fullPath.empty()) {
        return false;
    }
    return IsGeneralizedGuiOrFontProcess(pid, fullPath, true);
}

bool InjectDllSameArch(
    DWORD pid,
    const std::wstring& dllFullPath,
    bool* outTimedOutInLoaderLock,
    InjectOutcome* outOutcome)
{
    if (outTimedOutInLoaderLock) *outTimedOutInLoaderLock = false;
    if (outOutcome) *outOutcome = InjectOutcome::Failed;
    if (pid == 0 || pid == GetCurrentProcessId()) return false;

    std::wstring fullPath, nameLower;
    GetProcessFullImagePath(pid, fullPath, &nameLower);
    if (IsMandatoryExcludedProcess(nameLower) ||
        IsAntiCheatProtectedImagePath(fullPath) ||
        IsNonRenderingChromiumSubprocessPid(pid)) {
        if (outOutcome) *outOutcome = InjectOutcome::SandboxProtected;
        return false;
    }
    if (IsProcessSuspendedOrUninitialized(pid)) {
        if (outOutcome) *outOutcome = InjectOutcome::Deferred;
        return false;
    }
    uint16_t targetMachine = GetCurrentBinaryMachine();
    DiagProcessInfo targetInfo = BuildTargetDiagInfo(pid, nameLower.empty() ? L"unknown" : nameLower, fullPath, targetMachine);

    if (GetFileAttributesW(dllFullPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        LogRenderFailure(DiagLevel::Error, L"INJECT", L"hook_dll_missing", L"InjectDllSameArch",
            L"Hook DLL file does not exist: " + dllFullPath, ERROR_FILE_NOT_FOUND, 0, 0, &targetInfo, nullptr, true);
        return false;
    }

    HANDLE hProc = OpenProcess(
        PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ | SYNCHRONIZE,
        FALSE, pid);
    if (!hProc) {
        DWORD err = GetLastError();
        if (err == ERROR_INVALID_PARAMETER) {
            if (outOutcome) *outOutcome = InjectOutcome::TargetExited;
        } else if (err == ERROR_ACCESS_DENIED) {
            // Check if the target is protected by OS/kernel policy (PPL / CIG / Win32kLockdown / Untrusted)
            // using a minimal PROCESS_QUERY_LIMITED_INFORMATION handle.
            KernelSandboxBlockReason sbDenied = KernelSandboxBlockReason::None;
            if (HANDLE hLim = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
                sbDenied = QueryProcessKernelSandboxBlock(hLim);
                CloseHandle(hLim);
            }
            if (sbDenied != KernelSandboxBlockReason::None) {
                targetInfo.cig = (sbDenied == KernelSandboxBlockReason::CodeIntegrity) ? 1 : 0;
                DiagEvent ev{};
                ev.level      = DiagLevel::Info;
                ev.category   = L"INJECT";
                ev.event      = L"inject_skipped_sandbox_policy";
                ev.site       = L"InjectDllSameArch";
                ev.win32Error = err;
                ev.detail     = std::wstring(L"Target is protected by kernel policy (") +
                                KernelSandboxBlockReasonName(sbDenied) + L")";
                ev.target     = &targetInfo;
                LogDiagEventOnce(ev);
                if (outOutcome) *outOutcome = InjectOutcome::SandboxProtected;
            } else if (!IsCurrentProcessElevated()) {
                // Non-elevated service cannot open elevated processes; settle cleanly without error spam.
                DiagEvent ev{};
                ev.level      = DiagLevel::Info;
                ev.category   = L"INJECT";
                ev.event      = L"open_process_denied_not_elevated";
                ev.site       = L"InjectDllSameArch";
                ev.win32Error = err;
                ev.detail     = L"OpenProcess denied while saeot_svc is non-elevated; target may require Administrator privileges";
                ev.target     = &targetInfo;
                LogDiagEventOnce(ev);
                if (outOutcome) *outOutcome = InjectOutcome::SandboxProtected;
            } else {
                // Elevated service received ERROR_ACCESS_DENIED on OpenProcess: target is protected by a
                // kernel driver (anti-cheat/EDR/PPL security descriptor) — skip permanently with zero retries.
                DiagEvent ev{};
                ev.level      = DiagLevel::Info;
                ev.category   = L"INJECT";
                ev.event      = L"inject_skipped_kernel_protection";
                ev.site       = L"InjectDllSameArch";
                ev.win32Error = err;
                ev.detail     = L"OpenProcess denied for elevated service (kernel anti-cheat, EDR, or protected security descriptor)";
                ev.target     = &targetInfo;
                LogDiagEventOnce(ev);
                if (outOutcome) *outOutcome = InjectOutcome::SandboxProtected;
            }
        } else {
            LogRenderFailure(DiagLevel::Warn, L"INJECT", L"open_process_failed", L"InjectDllSameArch",
                L"OpenProcess failed with unexpected Win32 error",
                err, 0, 0, &targetInfo, nullptr, true);
        }
        return false;
    }

    auto logSkippedSandbox = [&](KernelSandboxBlockReason sb) {
        targetInfo.cig = (sb == KernelSandboxBlockReason::CodeIntegrity) ? 1 : 0;
        DiagEvent ev{};
        ev.level    = DiagLevel::Info;
        ev.category = L"INJECT";
        ev.event    = L"inject_skipped_sandbox_policy";
        ev.site     = L"InjectDllSameArch";
        ev.detail   = std::wstring(L"Target activated/enforced kernel sandbox policy (") +
                      KernelSandboxBlockReasonName(sb) + L")";
        ev.target   = &targetInfo;
        LogDiagEventOnce(ev);
        if (outOutcome) *outOutcome = InjectOutcome::SandboxProtected;
    };

    if (IsProcessHandleTerminatingOrExited(hProc)) {
        if (outOutcome) *outOutcome = InjectOutcome::TargetExited;
        CloseHandle(hProc);
        return false;
    }

    // Defense-in-depth runtime architecture verification: never inject a mismatched-arch DLL
    // (e.g. ARM64 DLL into x64 Prism / ARM64EC process on Windows 11 ARM64!).
    if (QueryProcessRuntimeMachine(hProc, fullPath, targetMachine) && targetMachine != IMAGE_FILE_MACHINE_UNKNOWN) {
        targetInfo.arch = MachineTypeToArchName(targetMachine);
        if (targetMachine != GetCurrentBinaryMachine()) {
            DiagEvent archEv{};
            archEv.level    = DiagLevel::Info;
            archEv.category = L"INJECT";
            archEv.event    = L"inject_skipped_cross_arch";
            archEv.site     = L"InjectDllSameArch";
            archEv.detail   = std::wstring(L"Skipped mismatched-architecture process (host=") +
                              MachineTypeToArchName(GetCurrentBinaryMachine()) + L", target=" +
                              MachineTypeToArchName(targetMachine) + L")";
            archEv.target   = &targetInfo;
            LogDiagEventOnce(archEv);
            if (outOutcome) *outOutcome = InjectOutcome::SandboxProtected;
            CloseHandle(hProc);
            return false;
        }
    }

    if (KernelSandboxBlockReason sb = QueryProcessKernelSandboxBlock(hProc);
        sb != KernelSandboxBlockReason::None) {
        logSkippedSandbox(sb);
        CloseHandle(hProc);
        return false;
    }

    // Detect ObRegisterCallbacks handle-access stripping BEFORE calling VirtualAllocEx / CreateRemoteThread!
    // Kernel anti-cheats (Riot Vanguard, EasyAntiCheat, BattlEye, etc.) and EDR drivers allow OpenProcess
    // to succeed but silently strip PROCESS_VM_OPERATION / PROCESS_VM_WRITE / PROCESS_CREATE_THREAD from the
    // returned handle. Checking GrantedAccess via NtQueryObject avoids touching protected game memory at all.
    constexpr ACCESS_MASK kRequiredInjectAccess =
        PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_CREATE_THREAD;
    ACCESS_MASK grantedAccess = 0;
    if (!HasHandleAccessRights(hProc, kRequiredInjectAccess, &grantedAccess)) {
        wchar_t detailBuf[256]{};
        swprintf_s(detailBuf,
            L"Kernel driver (anti-cheat/EDR ObRegisterCallbacks) stripped handle access (granted=0x%08lX); skipping cleanly",
            static_cast<unsigned long>(grantedAccess));
        DiagEvent ev{};
        ev.level    = DiagLevel::Info;
        ev.category = L"INJECT";
        ev.event    = L"inject_skipped_kernel_protection";
        ev.site     = L"InjectDllSameArch";
        ev.detail   = detailBuf;
        ev.target   = &targetInfo;
        LogDiagEventOnce(ev);
        if (outOutcome) *outOutcome = InjectOutcome::SandboxProtected;
        CloseHandle(hProc);
        return false;
    }

    const size_t bytes = (dllFullPath.size() + 1) * sizeof(wchar_t);
    LPVOID remoteMem = VirtualAllocEx(hProc, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remoteMem) {
        DWORD err = GetLastError();
        if (IsProcessHandleTerminatingOrExited(hProc)) {
            if (outOutcome) *outOutcome = InjectOutcome::TargetExited;
        } else if (KernelSandboxBlockReason sb = QueryProcessKernelSandboxBlock(hProc);
                   sb != KernelSandboxBlockReason::None) {
            logSkippedSandbox(sb);
        } else if (err == ERROR_ACCESS_DENIED) {
            // OpenProcess succeeded with full VM_OPERATION rights yet VirtualAllocEx was denied:
            // a kernel memory filter / anti-cheat / EDR actively blocks remote memory allocation.
            logSkippedSandbox(KernelSandboxBlockReason::KernelHandleProtection);
        } else {
            LogRenderFailure(DiagLevel::Error, L"INJECT", L"virtual_alloc_failed", L"InjectDllSameArch",
                L"VirtualAllocEx failed in target process; memory protection or EDR policy may block injection",
                err, 0, 0, &targetInfo, nullptr, true);
        }
        CloseHandle(hProc);
        return false;
    }

    bool ok = false;
    bool safeToFreeRemote = true;
    if (WriteProcessMemory(hProc, remoteMem, dllFullPath.c_str(), bytes, nullptr)) {
        HMODULE hK32 = GetModuleHandleW(L"kernel32.dll");
        auto pLoadLibraryW = reinterpret_cast<LPTHREAD_START_ROUTINE>(GetProcAddress(hK32, "LoadLibraryW"));
        if (pLoadLibraryW) {
            HANDLE hThread = CreateRemoteThread(hProc, nullptr, 0, pLoadLibraryW, remoteMem, 0, nullptr);
            if (hThread) {
                // Heavy Qt/QtWebEngine/Electron/IDE processes can hold the OS loader lock for 1.5~3s during startup.
                // NEVER free remoteMem if WaitForSingleObject times out (otherwise LoadLibraryW would fault reading it!).
                DWORD waitRes = WaitForSingleObject(hThread, 3500);
                if (waitRes == WAIT_OBJECT_0) {
                    size_t sl = dllFullPath.find_last_of(L"\\/");
                    std::wstring dllName = (sl == std::wstring::npos) ? dllFullPath : dllFullPath.substr(sl + 1);
                    DWORD exitCode = 0;
                    GetExitCodeThread(hThread, &exitCode);
                    ok = (exitCode != 0) || IsModuleLoadedInProcess(pid, dllName.c_str());
                    if (ok) {
                        if (outOutcome) *outOutcome = InjectOutcome::Succeeded;
                    } else if (IsProcessHandleTerminatingOrExited(hProc)) {
                        if (outOutcome) *outOutcome = InjectOutcome::TargetExited;
                    } else if (KernelSandboxBlockReason sb = QueryProcessKernelSandboxBlock(hProc);
                               sb != KernelSandboxBlockReason::None) {
                        // Catches Chromium/Electron/Edge LowerToken() race where MicrosoftSignedOnly /
                        // Untrusted / Win32kLockdown activated milliseconds before LoadLibraryW executed.
                        logSkippedSandbox(sb);
                    } else {
                        // Self-heal AppContainer/LPAC ACL on both parent directory and hook DLL
                        size_t dirSlash = dllFullPath.find_last_of(L"\\/");
                        if (dirSlash != std::wstring::npos && dirSlash > 2) {
                            GrantAppContainerReadExecuteAcl(dllFullPath.substr(0, dirSlash));
                        }
                        GrantAppContainerReadExecuteAcl(dllFullPath);

                        bool isAc = false, isLpac = false;
                        QueryProcessTokenContainerFlags(hProc, isAc, isLpac);
                        const uint32_t postMods = ClassifyProcessRenderingModules(pid);
                        const bool hasVisWin = HasAnyVisibleWindowForPid(pid);
                        const bool hasFontFw = HasGuiOrFontFrameworkFlags(postMods);
                        const std::wstring mitSummary = FormatProcessMitigationDiagSummary(hProc, targetMachine);

                        // LPAC sandboxes restrict parent directory traversal (e.g. C:\Program Files lacks S-1-15-2-2),
                        // and headless system proxies with zero visible windows & zero font frameworks never render text.
                        // Settle both cleanly as Info instead of retrying 5x and alarming the user with false ERRORs!
                        if (isLpac || (!hasVisWin && !hasFontFw)) {
                            DiagEvent skipEv{};
                            skipEv.level    = DiagLevel::Info;
                            skipEv.category = L"INJECT";
                            skipEv.event    = isLpac ? L"inject_skipped_lpac_policy" : L"inject_skipped_headless_restricted";
                            skipEv.site     = L"InjectDllSameArch";
                            skipEv.detail   = L"Remote LoadLibraryW declined in " +
                                              std::wstring(isLpac ? L"LPAC sandbox" : L"headless non-rendering process") +
                                              L" (" + mitSummary + L"); settling cleanly";
                            skipEv.target   = &targetInfo;
                            LogDiagEventOnce(skipEv);
                            if (outOutcome) *outOutcome = InjectOutcome::SandboxProtected;
                        } else {
                            LogRenderFailure(DiagLevel::Error, L"INJECT", L"load_library_returned_null", L"InjectDllSameArch",
                                L"Remote LoadLibraryW returned NULL for " + dllName +
                                L" (" + mitSummary + L"); check AppContainer/LPAC ACL, mitigation policy (CIG/ACG), or antivirus/EDR blocking",
                                0, 0, 0, &targetInfo, nullptr, true);
                            if (outOutcome) *outOutcome = InjectOutcome::LoadLibraryRejected;
                        }
                    }
                } else {
                    safeToFreeRemote = false;
                    ok = false;
                    if (IsProcessHandleTerminatingOrExited(hProc)) {
                        if (outOutcome) *outOutcome = InjectOutcome::TargetExited;
                    } else {
                        if (outTimedOutInLoaderLock) *outTimedOutInLoaderLock = true;
                        if (outOutcome) *outOutcome = InjectOutcome::LoaderLockTimeout;
                        // Log as Info (not Error): the queued LoadLibraryW thread remains alive and
                        // typically completes as soon as the target releases its startup loader lock.
                        DiagEvent llEv{};
                        llEv.level      = DiagLevel::Info;
                        llEv.category   = L"INJECT";
                        llEv.event      = L"loader_lock_deferred";
                        llEv.site       = L"InjectDllSameArch";
                        llEv.win32Error = WAIT_TIMEOUT;
                        llEv.detail     = L"Remote LoadLibraryW still waiting after 3500ms (OS loader lock busy); will poll completion without spawning duplicate threads";
                        llEv.target     = &targetInfo;
                        LogDiagEventOnce(llEv);
                    }
                }
                CloseHandle(hThread);
            } else {
                DWORD err = GetLastError();
                if (IsProcessHandleTerminatingOrExited(hProc)) {
                    if (outOutcome) *outOutcome = InjectOutcome::TargetExited;
                } else if (KernelSandboxBlockReason sb = QueryProcessKernelSandboxBlock(hProc);
                           sb != KernelSandboxBlockReason::None) {
                    logSkippedSandbox(sb);
                } else if (err == ERROR_ACCESS_DENIED) {
                    logSkippedSandbox(KernelSandboxBlockReason::KernelHandleProtection);
                } else {
                    LogRenderFailure(DiagLevel::Error, L"INJECT", L"create_remote_thread_failed", L"InjectDllSameArch",
                        L"CreateRemoteThread failed; process may enforce thread creation mitigation or EDR block",
                        err, 0, 0, &targetInfo, nullptr, true);
                }
            }
        }
    } else {
        DWORD err = GetLastError();
        if (IsProcessHandleTerminatingOrExited(hProc)) {
            if (outOutcome) *outOutcome = InjectOutcome::TargetExited;
        } else if (err == ERROR_ACCESS_DENIED) {
            logSkippedSandbox(KernelSandboxBlockReason::KernelHandleProtection);
        } else {
            LogRenderFailure(DiagLevel::Error, L"INJECT", L"write_process_memory_failed", L"InjectDllSameArch",
                L"WriteProcessMemory failed writing hook DLL path into target process",
                err, 0, 0, &targetInfo, nullptr, true);
        }
    }

    if (safeToFreeRemote) {
        VirtualFreeEx(hProc, remoteMem, 0, MEM_RELEASE);
    }
    CloseHandle(hProc);
    return ok;
}

void ResetInjectorCache() {
    std::lock_guard<std::mutex> lock(g_injCacheMutex);
    g_pidStates.clear();
    g_cigProtectedPids.clear();
}

bool IsMultiProcessGuiPid(DWORD pid) {
    if (pid <= 4) return false;
    uint32_t mods = ClassifyProcessRenderingModules(pid);
    if ((mods & kFontModChromiumSkia) != 0) {
        return true;
    }

    // Generalized multi-process detection: check if >=2 interactive processes share this executable name!
    std::wstring fullPath, nameLower;
    if (!GetProcessFullImagePath(pid, fullPath, &nameLower) || nameLower.empty()) {
        return false;
    }
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    int instances = 0;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (ToLower(pe.szExeFile) == nameLower) {
                if (++instances >= 2) break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return instances >= 2;
}

bool IsPidSettledOrBackingOff(DWORD pid, bool verifyCreateTime) {
    uint64_t cachedCreateTime = 0ULL;
    bool antiCheatSkip = false;
    bool provisionallySettled = false;
    {
        std::lock_guard<std::mutex> lock(g_injCacheMutex);
        auto it = g_pidStates.find(pid);
        if (it == g_pidStates.end()) return false;
        cachedCreateTime = it->second.createTime100ns;
        antiCheatSkip    = it->second.isAntiCheatSkip;
        provisionallySettled =
            it->second.settled ||
            it->second.inFlight ||
            (it->second.attempts > 0 && GetTickCount64() < it->second.nextRetryTick);
    }
    if (!provisionallySettled) return false;
    if (verifyCreateTime && !antiCheatSkip && cachedCreateTime != 0ULL) {
        const uint64_t liveCt = QueryPidCreateTime100ns(pid);
        if (liveCt != 0ULL && liveCt != cachedCreateTime) {
            std::lock_guard<std::mutex> lock(g_injCacheMutex);
            auto it = g_pidStates.find(pid);
            if (it != g_pidStates.end() && it->second.createTime100ns == cachedCreateTime) {
                g_pidStates.erase(it);
                g_cigProtectedPids.erase(pid);
            }
            return false;
        }
    }
    return true;
}

LONG GetActiveCigProtectedCount() {
    std::lock_guard<std::mutex> lock(g_injCacheMutex);
    return static_cast<LONG>(g_cigProtectedPids.size());
}

void InjectGuiProcessByPid(
    DWORD pid,
    const std::wstring& hook64Path,
    const std::wstring& helper32Path,
    const std::wstring& hook32Path,
    const std::vector<std::wstring>& userExclusions)
{
    if (pid <= 4 || pid == GetCurrentProcessId()) return;

    std::wstring fullPath, nameLower;
    if (!GetProcessFullImagePath(pid, fullPath, &nameLower)) {
        std::lock_guard<std::mutex> lock(g_injCacheMutex);
        g_pidStates[pid].settled = true;
        return;
    }

    if (IsProcessExcluded(nameLower, userExclusions) ||
        IsAntiCheatProtectedImagePath(fullPath) ||
        IsDescendantOfAntiCheatProcess(pid) ||
        IsNonRenderingChromiumSubprocessPid(pid)) {
        std::lock_guard<std::mutex> lock(g_injCacheMutex);
        g_pidStates[pid].settled = true;
        return;
    }

    const bool alreadySettledBefore = IsPidSettledOrBackingOff(pid, /*verifyCreateTime=*/true);
    if (!alreadySettledBefore) {
        TryInjectSinglePid(pid, nameLower, hook64Path, helper32Path, hook32Path, userExclusions);
    }

    // Throttle process-tree BFS / sibling snapshots per PID:
    // 1. If `pid` itself is currently in startup deferral (e.g. NVIDIA App / CEF / Office C2R / mintty
    //    waiting to settle with attempts==0 and now < nextRetryTick), skip sibling TH32CS_SNAPPROCESS +
    //    TH32CS_SNAPMODULE storms completely (avoids remote LdrpLoaderLock probes on bootstrapping CEF
    //    subprocesses across dozens of rapid startup WinEvents!).
    // 2. If `pid` was ALREADY settled and scanned within the last 3s, skip redundant TH32CS_SNAPPROCESS!
    {
        const ULONGLONG nowTick = GetTickCount64();
        std::lock_guard<std::mutex> lock(g_injCacheMutex);
        PidState& st = g_pidStates[pid];
        const bool isDeferredStartupBackoff =
            (!st.settled && st.attempts == 0 && st.deferredCount > 0 && nowTick < st.nextRetryTick);
        if (isDeferredStartupBackoff) {
            return;
        }
        if (alreadySettledBefore && st.lastTreeScanTick != 0 &&
            nowTick >= st.lastTreeScanTick && (nowTick - st.lastTreeScanTick) < 3000ULL) {
            return;
        }
        st.lastTreeScanTick = nowTick;
    }

    // Discover BOTH:
    //  1. Full process-tree descendants (children AND grandchildren — e.g. P4V -> P4Merge, P4V -> QtWebEngineProcess,
    //     IDE -> wrapper -> diff viewer, JetBrains -> jcef_helper)
    //  2. Same-image sibling processes (multi-process browsers, Electron, WebView2, CEF — generalized with zero hardcoded names!)
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;

    struct ProcRow {
        DWORD pid;
        DWORD parentPid;
        std::wstring nameLower;
    };
    std::vector<ProcRow> rows;
    std::unordered_map<DWORD, std::vector<DWORD>> childrenMap;
    std::unordered_map<DWORD, std::wstring> pidToName;

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            DWORD p = pe.th32ProcessID;
            if (p <= 4 || p == GetCurrentProcessId()) continue;
            std::wstring n = ToLower(pe.szExeFile);
            childrenMap[pe.th32ParentProcessID].push_back(p);
            pidToName[p] = n;
            rows.push_back({ p, pe.th32ParentProcessID, std::move(n) });
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);

    // BFS over descendants of `pid` (up to depth 4)
    std::unordered_set<DWORD> targets;
    std::queue<std::pair<DWORD, int>> q;
    q.push({ pid, 0 });
    while (!q.empty()) {
        auto [cur, depth] = q.front();
        q.pop();
        if (depth >= 4) continue;
        auto it = childrenMap.find(cur);
        if (it == childrenMap.end()) continue;
        for (DWORD child : it->second) {
            auto cnIt = pidToName.find(child);
            if (cnIt != pidToName.end() && IsAntiCheatProcessName(cnIt->second)) {
                // Never include an anti-cheat launcher or recurse into its children!
                continue;
            }
            if (child != pid && targets.insert(child).second) {
                q.push({ child, depth + 1 });
            }
        }
    }

    // Also include same-image multi-process GUI siblings (never fan out across headless sibling conhosts, COM surrogates, or MSI workers!)
    if (!IsConsoleHostProcessName(nameLower) &&
        !IsComSurrogateProcessName(nameLower) &&
        !IsMsiInstallerProcessName(nameLower)) {
        for (const auto& r : rows) {
            if (r.pid != pid && r.nameLower == nameLower) {
                targets.insert(r.pid);
            }
        }
    }

    for (DWORD targetPid : targets) {
        if (IsPidSettledOrBackingOff(targetPid, /*verifyCreateTime=*/true)) continue;
        auto nameIt = pidToName.find(targetPid);
        if (nameIt == pidToName.end()) continue;
        if (IsProcessExcluded(nameIt->second, userExclusions)) continue;

        std::wstring childPath;
        GetProcessFullImagePath(targetPid, childPath);
        if (IsGeneralizedGuiOrFontProcess(targetPid, childPath, true)) {
            TryInjectSinglePid(targetPid, nameIt->second, hook64Path, helper32Path, hook32Path, userExclusions);
        }
    }
}

void InjectGuiProcessByPidEarly(
    DWORD pid,
    const std::wstring& hook64Path,
    const std::wstring& helper32Path,
    const std::wstring& hook32Path,
    const std::vector<std::wstring>& userExclusions,
    const std::atomic<bool>* keepRunning)
{
    if (pid <= 4 || pid == GetCurrentProcessId()) return;
    if (IsPidSettledOrBackingOff(pid, /*verifyCreateTime=*/true)) return;

    DWORD procSession = 0;
    if (!ProcessIdToSessionId(pid, &procSession) || procSession == 0) return;

    std::wstring fullPath, nameLower;
    if (!GetProcessFullImagePath(pid, fullPath, &nameLower) || nameLower.empty()) {
        return;
    }

    if (IsConsoleHostProcessName(nameLower) ||
        IsProcessExcluded(nameLower, userExclusions) ||
        IsAntiCheatProtectedImagePath(fullPath) ||
        IsDescendantOfAntiCheatProcess(pid)) {
        return;
    }

    if (IsComSurrogateProcessName(nameLower)) {
        // Only early-inject interactive UI COM surrogates (e.g. fontext.dll "Installing Fonts"
        // {642ef9d6-...} / {50d69d24-...}, elevated file op {3ad05575-...}). Retry once after 5ms
        // in case PEB ProcessParameters.CommandLine is still settling right after ProcessStart.
        bool isInteractiveCom = IsInteractiveUiComSurrogatePid(pid);
        if (!isInteractiveCom) {
            Sleep(5);
            if (keepRunning && !keepRunning->load(std::memory_order_acquire)) return;
            if (!IsPidStillAlive(pid)) return;
            isInteractiveCom = IsInteractiveUiComSurrogatePid(pid);
        }
        if (!isInteractiveCom) {
            return;
        }
    } else if (IsMsiInstallerProcessName(nameLower)) {
        // Only early-inject interactive user-session MSI installers (/i, /x, /f, /p, /qb, etc.),
        // never Session-0 /V service, /qn /quiet silent installs, or headless -Embedding workers!
        bool isInteractiveMsi = IsInteractiveMsiInstallerPid(pid);
        if (!isInteractiveMsi) {
            Sleep(5);
            if (keepRunning && !keepRunning->load(std::memory_order_acquire)) return;
            if (!IsPidStillAlive(pid)) return;
            isInteractiveMsi = IsInteractiveMsiInstallerPid(pid);
        }
        if (!isInteractiveMsi) {
            return;
        }
    } else if (IsJavaConsoleLauncherProcessName(nameLower)) {
        // Early-inject interactive CUI Java GUI launches (e.g. JetBrains IDE Patch Updater
        // `com.intellij.updater.Runner` / `-Dswing.defaultlaf=...` / `patch-update\jre\bin\java.exe`)
        // at t~10ms BEFORE awt.dll / fontmanager.dll / freetype.dll initialize and cache glyphs,
        // while keeping headless CLI java invocations (gradle, maven, javac, -version) untouched!
        bool isInteractiveJava = IsInteractiveJavaUiPid(pid, fullPath);
        if (!isInteractiveJava) {
            Sleep(5);
            if (keepRunning && !keepRunning->load(std::memory_order_acquire)) return;
            if (!IsPidStillAlive(pid)) return;
            isInteractiveJava = IsInteractiveJavaUiPid(pid, fullPath);
        }
        if (!isInteractiveJava) {
            return;
        }
    } else if (IsPowerShellConsoleCompatProcessName(nameLower)) {
        // Early-inject interactive PowerShell sessions (powershell.exe & pwsh.exe) in ultra-lightweight
        // Console-Only Mode (zero FreeType / GDI / DWrite hooks) to fix PSReadLine 2.0.0 symbol drift
        // and PSReadLine 2.x NFD caret drift in Windows Terminal, while leaving scripts untouched!
        bool isInteractivePs = IsInteractiveWinPowerShellPid(pid);
        if (!isInteractivePs) {
            Sleep(5);
            if (keepRunning && !keepRunning->load(std::memory_order_acquire)) return;
            if (!IsPidStillAlive(pid)) return;
            isInteractivePs = IsInteractiveWinPowerShellPid(pid);
        }
        if (!isInteractivePs) {
            return;
        }
    } else if (IsCygwinMsysTerminalProcessName(nameLower)) {
        // Defer Cygwin/MSYS2 terminals (mintty.exe) past /etc/profile + initial git.exe ConPTY DSR handshake;
        // ScanAndInjectNewGuiProcesses / WinEvent will inject cleanly once uptime >= 1500ms & window is visible!
        return;
    } else if (IsGpuOverlayOrCefUiProcessName(nameLower) || IsGpuOverlayOrCefUiImagePath(fullPath)) {
        // Defer GPU companion / overlay / CEF suites (NVIDIA App, NVIDIA Overlay, AMD Adrenalin, RTSS)
        // past chrome_elf.dll + 19-plugin LoadLibraryExW storm and renderer LowerToken(); WinEvent / delta
        // sweep injects cleanly once EvaluateGpuOverlayCefStartupSettled() passes!
        return;
    } else {
        PeExecInfo pe{};
        if (!QueryExecutablePeInfo(fullPath, pe) || !pe.IsGuiSubsystem()) {
            return;
        }
        // For Microsoft Office Click-to-Run (.c2r) & embedded Detours (.detourc) apps, NEVER inject
        // during early startup, MsoSplash, or hidden XLMAIN; schedule our gentle 100ms post-visible
        // settled waiter so we attach ONLY after XLMAIN/OpusApp/PPTFrameClass is visibly shown,
        // WM_NULL-responsive (idle message pump, Resiliency startup marker cleared), and settled!
        if (pe.IsClickToRunOrDetoursInstrumented() || IsOfficeClickToRunAppProcessName(nameLower)) {
            if (!IsOfficeStartupBoostPid(pid)) {
                ScheduleClickToRunGoldenWindowInject(
                    pid, nameLower, hook64Path, helper32Path, hook32Path, userExclusions, keepRunning);
            }
            return;
        }
        if (IsNonRenderingChromiumSubprocessPid(pid)) {
            return;
        }
    }

    // Newborn processes reported by ETW ProcessStart may still be inside LdrInitializeThunk
    // for a few milliseconds. Wait adaptively in tight steps before calling TryInjectSinglePid
    // so we attach BEFORE the app's first CreateWindowEx / CreateDialogParam call!
    static constexpr DWORD kStartupWaitStepsMs[] = { 5, 8, 12, 20, 25 };
    for (DWORD waitMs : kStartupWaitStepsMs) {
        if (keepRunning && !keepRunning->load(std::memory_order_acquire)) return;
        if (!IsPidStillAlive(pid)) return;
        if (!IsProcessSuspendedOrUninitialized(pid)) break;
        Sleep(waitMs);
    }

    if (keepRunning && !keepRunning->load(std::memory_order_acquire)) return;
    if (!IsPidStillAlive(pid) || IsProcessSuspendedOrUninitialized(pid)) return;
    if (IsNonRenderingChromiumSubprocessPid(pid)) return;

    const bool alreadySettledBefore = IsPidSettledOrBackingOff(pid, /*verifyCreateTime=*/true);
    if (!alreadySettledBefore) {
        TryInjectSinglePid(pid, nameLower, hook64Path, helper32Path, hook32Path, userExclusions);
    }

    // Throttle process-tree BFS / sibling snapshots per PID:
    // 1. If `pid` itself is currently in startup deferral (e.g. NVIDIA App / CEF / Office C2R / mintty
    //    waiting to settle with attempts==0 and now < nextRetryTick), skip sibling TH32CS_SNAPPROCESS +
    //    TH32CS_SNAPMODULE storms completely (avoids remote LdrpLoaderLock probes on bootstrapping CEF
    //    subprocesses across dozens of rapid startup WinEvents!).
    // 2. If `pid` was ALREADY settled and scanned within the last 3s, skip redundant TH32CS_SNAPPROCESS!
    {
        const ULONGLONG nowTick = GetTickCount64();
        std::lock_guard<std::mutex> lock(g_injCacheMutex);
        PidState& st = g_pidStates[pid];
        const bool isDeferredStartupBackoff =
            (!st.settled && st.attempts == 0 && st.deferredCount > 0 && nowTick < st.nextRetryTick);
        if (isDeferredStartupBackoff) {
            return;
        }
        if (alreadySettledBefore && st.lastTreeScanTick != 0 &&
            nowTick >= st.lastTreeScanTick && (nowTick - st.lastTreeScanTick) < 3000ULL) {
            return;
        }
        st.lastTreeScanTick = nowTick;
    }
}

void ScanAndInjectNewGuiProcesses(
    const std::wstring& hook64Path,
    const std::wstring& helper32Path,
    const std::wstring& hook32Path,
    const std::vector<std::wstring>& userExclusions)
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;

    std::unordered_set<DWORD> alivePids;
    std::vector<std::pair<DWORD, std::wstring>> candidates;

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            DWORD pid = pe.th32ProcessID;
            alivePids.insert(pid);
            if (pid <= 4 || pid == GetCurrentProcessId()) continue;

            std::wstring nameLower = ToLower(pe.szExeFile);
            if (IsProcessExcluded(nameLower, userExclusions)) {
                std::lock_guard<std::mutex> lock(g_injCacheMutex);
                g_pidStates[pid].settled = true;
                continue;
            }
            if (IsPidSettledOrBackingOff(pid)) continue;
            candidates.emplace_back(pid, std::move(nameLower));
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);

    bool anyUnsettledConHost = false;
    for (const auto& c : candidates) {
        if (IsConsoleHostProcessName(c.second)) {
            anyUnsettledConHost = true;
            break;
        }
    }
    std::unordered_set<DWORD> visConHosts;
    if (anyUnsettledConHost) {
        std::vector<DWORD> visConHostList;
        CollectVisibleConsoleHostPids(visConHostList);
        visConHosts.insert(visConHostList.begin(), visConHostList.end());
    }

    auto isDeferredInSweep = [&](DWORD targetPid) -> bool {
        std::lock_guard<std::mutex> lock(g_injCacheMutex);
        auto it = g_pidStates.find(targetPid);
        return it != g_pidStates.end() &&
               it->second.attempts == 0 &&
               it->second.deferredCount > 0 &&
               GetTickCount64() < it->second.nextRetryTick;
    };
    auto deferSweepOnly = [&](DWORD targetPid, ULONGLONG delayMs) {
        std::lock_guard<std::mutex> lock(g_injCacheMutex);
        PidState& st = g_pidStates[targetPid];
        if (st.attempts == 0) {
            if (st.deferredCount < 1000000) st.deferredCount++;
            st.nextRetryTick = GetTickCount64() + delayMs;
        }
    };

    for (const auto& c : candidates) {
        DWORD procSession = 0;
        if (!ProcessIdToSessionId(c.first, &procSession) || procSession == 0) {
            std::lock_guard<std::mutex> lock(g_injCacheMutex);
            g_pidStates[c.first].settled = true;
            continue;
        }

        // Visible interactive ConsoleWindowClass host (conhost.exe / OpenConsole.exe):
        // inject immediately while leaving headless ConPTY / hidden background conhost processes untouched!
        if (IsConsoleHostProcessName(c.second)) {
            if (visConHosts.count(c.first)) {
                TryInjectSinglePid(c.first, c.second, hook64Path, helper32Path, hook32Path, userExclusions);
            } else {
                deferSweepOnly(c.first, 5000ULL);
            }
            continue;
        }

        // Interactive COM Surrogate host (dllhost.exe — e.g. system Font Installation progress dialog,
        // elevated File Operation progress, Photo Viewer, shell property/security dialogs):
        // inject ONLY when hosting a known interactive UI AppID or visible UI window, deferring headless
        // background COM surrogates for 5s (WinEvent still wakes them immediately if a dialog appears!).
        if (IsComSurrogateProcessName(c.second)) {
            if (isDeferredInSweep(c.first)) {
                continue;
            }
            if (HasVisibleTopLevelWindowForPid(c.first) || IsInteractiveUiComSurrogatePid(c.first)) {
                TryInjectSinglePid(c.first, c.second, hook64Path, helper32Path, hook32Path, userExclusions);
            } else {
                deferSweepOnly(c.first, 5000ULL);
            }
            continue;
        }

        // Interactive Windows Installer client (msiexec.exe — e.g. MSI setup wizards and
        // "Please wait while Windows configures..." progress dialogs):
        // inject ONLY in user sessions when hosting a visible UI window or interactive command line,
        // leaving Session-0 /V service, /qn silent installs, and headless custom-action workers untouched!
        if (IsMsiInstallerProcessName(c.second)) {
            if (isDeferredInSweep(c.first)) {
                continue;
            }
            if (HasVisibleTopLevelWindowForPid(c.first) || IsInteractiveMsiInstallerPid(c.first)) {
                TryInjectSinglePid(c.first, c.second, hook64Path, helper32Path, hook32Path, userExclusions);
            } else {
                deferSweepOnly(c.first, 5000ULL);
            }
            continue;
        }

        std::wstring fullPath;
        if (!GetProcessFullImagePath(c.first, fullPath)) {
            continue; // Protected/system/exiting process
        }
        if (IsAntiCheatProtectedImagePath(fullPath) || IsNonRenderingChromiumSubprocessPid(c.first)) {
            std::lock_guard<std::mutex> lock(g_injCacheMutex);
            g_pidStates[c.first].settled = true;
            continue;
        }

        // Skip CUI/background processes that were recently scanned and still have no visible UI window
        // (avoids re-scanning long-lived headless daemons every 2s while letting WinEvent wake up in 0ms!).
        {
            bool skipDeferredSweep = false;
            {
                std::lock_guard<std::mutex> lock(g_injCacheMutex);
                auto it = g_pidStates.find(c.first);
                if (it != g_pidStates.end() &&
                    it->second.attempts == 0 &&
                    it->second.deferredCount > 0 &&
                    GetTickCount64() < it->second.nextRetryTick) {
                    skipDeferredSweep = true;
                }
            }
            if (skipDeferredSweep && !HasVisibleTopLevelWindowForPid(c.first)) {
                continue;
            }
        }

        // Generalized PE-header + rendering-module classification:
        // Automatically catches EVERY freshly-launched GUI app (P4Merge, Qt apps, Chromium/Electron/CEF/
        // QtWebEngine renderers, WinUI/WPF/Win32 tools) even when launched from excluded CLI tools like git/p4/pwsh,
        // while keeping long-lived headless driver/system daemons untouched!
        if (IsGeneralizedGuiOrFontProcess(c.first, fullPath, true)) {
            TryInjectSinglePid(c.first, c.second, hook64Path, helper32Path, hook32Path, userExclusions);
        } else {
            // Defer background sweeps for 10s WITHOUT incrementing `attempts` (previously setting
            // attempts=1 poisoned IsPidSettledOrBackingOff and blocked WinEvent EVENT_OBJECT_CREATE /
            // EVENT_OBJECT_SHOW from injecting CUI-launched GUI apps like java.exe for 10 seconds!).
            std::lock_guard<std::mutex> lock(g_injCacheMutex);
            PidState& st = g_pidStates[c.first];
            if (st.attempts == 0) {
                if (st.deferredCount < 1000000) st.deferredCount++;
                st.nextRetryTick = GetTickCount64() + 10000ULL;
            }
        }
    }

    PruneExitedPids(alivePids);
}

void ScanAndInjectDesktopProcesses(
    const std::wstring& hook64Path,
    const std::wstring& helper32Path,
    const std::wstring& hook32Path,
    const std::vector<std::wstring>& userExclusions)
{
    // 1. Collect PIDs of all currently visible GUI top-level windows (+ UWP hosted CoreWindows + visible conhost.exe)
    WindowPidCollector col;
    EnumWindows(CollectTopGuiPids, reinterpret_cast<LPARAM>(&col));
    {
        std::vector<DWORD> visConHosts;
        CollectVisibleConsoleHostPids(visConHosts);
        for (DWORD chPid : visConHosts) {
            col.pids.insert(chPid);
        }
    }

    // 2. Single lightweight process snapshot:
    //    - Inject every visible GUI window PID
    //    - Inject every interactive IMAGE_SUBSYSTEM_WINDOWS_GUI process (generalized across ALL apps,
    //      including Windows 11 shell UI hosts, background/headless Chromium/Electron/QtWebEngine/CEF
    //      renderers, tray apps, and newly launched GUI utilities like P4Merge!)
    //    - Inject any interactive CUI process that has loaded a GUI/font rendering framework (Java/PyQt/etc.)
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;

    std::unordered_set<DWORD> alivePids;
    std::vector<std::pair<DWORD, std::wstring>> candidates;

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            DWORD pid = pe.th32ProcessID;
            alivePids.insert(pid);
            if (pid <= 4 || pid == GetCurrentProcessId()) continue;

            std::wstring nameLower = ToLower(pe.szExeFile);
            if (IsProcessExcluded(nameLower, userExclusions)) {
                std::lock_guard<std::mutex> lock(g_injCacheMutex);
                g_pidStates[pid].settled = true;
                continue;
            }
            if (IsPidSettledOrBackingOff(pid)) continue;

            candidates.emplace_back(pid, std::move(nameLower));
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);

    for (const auto& c : candidates) {
        DWORD procSession = 0;
        if (!ProcessIdToSessionId(c.first, &procSession) || procSession == 0) {
            std::lock_guard<std::mutex> lock(g_injCacheMutex);
            g_pidStates[c.first].settled = true;
            continue;
        }

        if (col.pids.count(c.first)) {
            TryInjectSinglePid(c.first, c.second, hook64Path, helper32Path, hook32Path, userExclusions);
            continue;
        }

        std::wstring fullPath;
        if (!GetProcessFullImagePath(c.first, fullPath)) {
            continue;
        }
        if (IsAntiCheatProtectedImagePath(fullPath) || IsNonRenderingChromiumSubprocessPid(c.first)) {
            std::lock_guard<std::mutex> lock(g_injCacheMutex);
            g_pidStates[c.first].settled = true;
            continue;
        }

        if (IsGeneralizedGuiOrFontProcess(c.first, fullPath, true)) {
            TryInjectSinglePid(c.first, c.second, hook64Path, helper32Path, hook32Path, userExclusions);
        }
    }

    PruneExitedPids(alivePids);
}

} // namespace saeot::svc
