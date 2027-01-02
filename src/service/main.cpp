#include "injector.h"
#include "mac_input_engine.h"
#include "process_monitor.h"
#include "../common/saeot_shared.h"
#include "../common/saeot_perf_ipc.h"
#include "../common/saeot_config.h"
#include "../common/saeot_diag.h"
#include "../common/saeot_process_probe.h"
#include "../common/saeot_safety.h"
#include "../common/saeot_symbols_font.h"
#include "../common/saeot_i18n.h"

#include <atomic>
#include <sddl.h>
#include <string>
#include <thread>
#include <vector>

using namespace saeot;

namespace {

std::atomic<bool> g_stopRequested{false};
std::atomic<bool> g_osShutdownDetected{false};
std::atomic<HANDLE> g_shutdownWakeEvent{nullptr};
SERVICE_STATUS_HANDLE g_svcStatusHandle = nullptr;
SERVICE_STATUS g_svcStatus{};

LRESULT CALLBACK ServiceShutdownWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_QUERYENDSESSION) {
        return TRUE;
    }
    if (msg == WM_ENDSESSION) {
        if (wParam != 0) {
            g_osShutdownDetected.store(true, std::memory_order_release);
            g_stopRequested.store(true, std::memory_order_release);
            if (HANDLE hWake = g_shutdownWakeEvent.load(std::memory_order_acquire)) {
                SetEvent(hWake);
            }
        }
        return 0;
    }
    if (msg == WM_CLOSE) {
        DestroyWindow(hwnd);
        return 0;
    }
    if (msg == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// Active context for out-of-context WinEvent callback (zero hook overhead in target apps!)
struct WinEventContext {
    std::wstring hook64Path;
    std::wstring helper32Path;
    std::wstring hook32Path;
    std::vector<std::wstring> userExclusions;
    SharedControlHandle* shared = nullptr;
};
WinEventContext g_eventCtx;

BOOL CALLBACK InjectUwpChildProc(HWND hwnd, LPARAM) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid > 4 && pid != GetCurrentProcessId() && !svc::IsPidSettledOrBackingOff(pid)) {
        svc::InjectGuiProcessByPid(pid, g_eventCtx.hook64Path, g_eventCtx.helper32Path, g_eventCtx.hook32Path, g_eventCtx.userExclusions);
    }
    return TRUE;
}

void CALLBACK OnDesktopWindowEvent(
    HWINEVENTHOOK,
    DWORD event,
    HWND hwnd,
    LONG idObject,
    LONG idChild,
    DWORD,
    DWORD)
{
    if (!hwnd || !g_eventCtx.shared || !g_eventCtx.shared->IsRenderingActive()) return;
    if ((event == EVENT_OBJECT_CREATE || event == EVENT_OBJECT_SHOW || event == EVENT_OBJECT_NAMECHANGE) &&
        (idObject != OBJID_WINDOW || idChild != CHILDID_SELF)) {
        return;
    }

    HWND top = GetAncestor(hwnd, GA_ROOT);
    if (!top) top = hwnd;

    // Windows win32k spoofs GetWindowThreadProcessId() on ConsoleWindowClass HWNDs to the attached
    // console client (cmd.exe / pwsh.exe). Resolve the REAL conhost.exe / OpenConsole.exe host PID
    // ONLY when the console window is actually visible (never inject headless/hidden ConPTY hosts!).
    wchar_t cls[64]{};
    const bool hasCls = (GetClassNameW(top, cls, _countof(cls)) > 0);
    if (hasCls && wcscmp(cls, L"ConsoleWindowClass") == 0) {
        if (!IsWindowVisible(top)) return;
        DWORD hostPid = ResolveConsoleHostPidForWindow(top);
        if (hostPid > 4 && hostPid != GetCurrentProcessId() && !svc::IsPidSettledOrBackingOff(hostPid)) {
            svc::InjectGuiProcessByPid(hostPid, g_eventCtx.hook64Path, g_eventCtx.helper32Path, g_eventCtx.hook32Path, g_eventCtx.userExclusions);
            InterlockedExchange(&g_eventCtx.shared->Get()->cigProtectedProcesses, svc::GetActiveCigProtectedCount());
        }
        return;
    }

    DWORD pid = 0;
    GetWindowThreadProcessId(top, &pid);
    if (pid > 4 && pid != GetCurrentProcessId()) {
        const bool isAppFrame = hasCls && wcscmp(cls, L"ApplicationFrameWindow") == 0;
        if ((event == EVENT_OBJECT_CREATE || event == EVENT_OBJECT_SHOW || event == EVENT_SYSTEM_FOREGROUND) &&
            svc::IsPidSettledOrBackingOff(pid)) {
            // Fast ~5ns exit for already-injected or backoff-throttled processes showing menus/popups/flyouts
            // or switching focus (eliminates redundant TH32CS_SNAPPROCESS storms on every window transition!).
            // For UWP ApplicationFrameWindow, still check if a newly hosted CoreWindow child PID is unsettled.
            if (isAppFrame) {
                EnumChildWindows(top, InjectUwpChildProc, 0);
            }
            return;
        }
        bool visible = (IsWindowVisible(top) != FALSE);
        if (visible) {
            RECT rc{};
            const bool hasArea = GetWindowRect(top, &rc) && (rc.right > rc.left) && (rc.bottom > rc.top);
            const bool hasCaption = (GetWindowLongW(top, GWL_STYLE) & WS_CAPTION) == WS_CAPTION;
            if (!hasArea && !hasCaption) {
                visible = false;
            }
        }
        // Catch Win32 system dialogs & progress windows (e.g. fontext.dll "Installing Fonts" #32770
        // and Windows OperationStatusWindow inside dllhost.exe) at creation time BEFORE first paint!
        const bool isUiDialogWin = hasCls &&
            (wcscmp(cls, L"#32770") == 0 || wcscmp(cls, L"OperationStatusWindow") == 0);
        if ((event == EVENT_OBJECT_CREATE || event == EVENT_OBJECT_SHOW) &&
            !visible && !isUiDialogWin && !svc::ShouldInjectWindowEventPid(pid, false)) {
            // Skip invisible COM/IME/ole32 message windows owned by headless COM surrogates or short-lived CLI tools
            return;
        }
        if (event == EVENT_OBJECT_NAMECHANGE) {
            // Multi-process GUI tab switches & navigations change the top-level window title immediately.
            // Throttle to 400ms and only scan siblings for multi-process GUI/Chromium/WebEngine apps!
            static ULONGLONG s_lastTabScanTick = 0;
            ULONGLONG now = GetTickCount64();
            if (now - s_lastTabScanTick < 400ULL) return;
            if (!svc::IsMultiProcessGuiPid(pid)) return;
            s_lastTabScanTick = now;
        }
        svc::InjectGuiProcessByPid(pid, g_eventCtx.hook64Path, g_eventCtx.helper32Path, g_eventCtx.hook32Path, g_eventCtx.userExclusions);
        InterlockedExchange(&g_eventCtx.shared->Get()->cigProtectedProcesses, svc::GetActiveCigProtectedCount());

        // If UWP ApplicationFrameWindow, also inject its hosted CoreWindow process immediately
        if (isAppFrame) {
            EnumChildWindows(top, InjectUwpChildProc, 0);
        }
    }
}

void ReportServiceStatus(DWORD currentState, DWORD win32ExitCode = NO_ERROR, DWORD waitHint = 0) {
    if (!g_svcStatusHandle) return;
    g_svcStatus.dwCurrentState  = currentState;
    g_svcStatus.dwWin32ExitCode = win32ExitCode;
    g_svcStatus.dwWaitHint      = waitHint;
    g_svcStatus.dwControlsAccepted = (currentState == SERVICE_RUNNING)
        ? (SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN)
        : 0;
    SetServiceStatus(g_svcStatusHandle, &g_svcStatus);
}

void WINAPI ServiceCtrlHandler(DWORD ctrlCode) {
    if (ctrlCode == SERVICE_CONTROL_SHUTDOWN) {
        g_osShutdownDetected.store(true);
        ReportServiceStatus(SERVICE_STOP_PENDING, NO_ERROR, 3000);
        g_stopRequested.store(true);
    } else if (ctrlCode == SERVICE_CONTROL_STOP) {
        ReportServiceStatus(SERVICE_STOP_PENDING, NO_ERROR, 3000);
        g_stopRequested.store(true);
    }
}

int RunSaeotDaemonLoop(bool interactiveDesktopMode) {
    // Safety Check 1: Safe Mode Auto-Disable
    if (IsWindowsSafeMode()) {
        DeactivateSaeotSymbolsFont();
        LogMessage(L"Service", L"Windows Safe Mode detected. Saeot will remain completely inactive.");
        return 0;
    }

    StartupWatchdog watchdog;
    bool healthy = watchdog.RecordStartAndCheckHealthy();
    bool bypassKeyHeld = IsBootBypassKeyHeld();

    SharedControlHandle shared;
    if (!shared.CreateOrOpen(false)) {
        LogMessage(L"Service", L"Failed to create/open shared control memory!");
        return 1;
    }
    PerfTelemetryHandle perfTelemetry;
    perfTelemetry.CreateOrOpen(false);

    SaeotConfig cfg = MakePresetConfig(kDefaultPreset);
    SaeotGeneralSettings genSettings{};
    std::vector<std::wstring> userExclusions;
    std::wstring iniPath = GetDefaultConfigPath();
    if (!LoadConfigFromIni(iniPath, cfg, &userExclusions, &genSettings)) {
        SaveConfigToIni(iniPath, cfg, userExclusions, &genSettings);
    }
    i18n::Initialize();
    i18n::SetLanguage(genSettings.language);

    const bool elevated = IsCurrentProcessElevated();
    EnsureDiagLogDirectoryAcl();
    EnsureSaeotDataDirectoryAcls();
    shared.UpdateConfig(cfg);
    shared.SetTraceLogEnabled(genSettings.enableTraceLog);
    shared.SetChromiumBoostMode(genSettings.chromiumBoostMode);
    shared.SetAutoGdiScalingEnabled(genSettings.autoGdiScaling);
    shared.SetNfdRenderMode(genSettings.nfdRenderMode);
    InterlockedExchange(&shared.Get()->servicePid, static_cast<LONG>(GetCurrentProcessId()));
    InterlockedExchange(&shared.Get()->serviceElevated, elevated ? 1 : 0);

    {
        DiagEvent startEv{};
        startEv.level    = DiagLevel::Info;
        startEv.category = L"SERVICE";
        startEv.event    = L"service_started";
        startEv.site     = L"RunSaeotDaemonLoop";
        startEv.detail   = L"elevated=" + std::to_wstring(elevated ? 1 : 0) +
                           L", globalIPC=" + std::to_wstring(shared.IsGlobalNamespace() ? 1 : 0) +
                           L", mode=" + RenderModeToName(static_cast<SaeotRenderMode>(cfg.renderMode));
        LogDiagEvent(startEv, &shared);
    }

    if (interactiveDesktopMode) {
        NativeRegistryGuard::RepairInvalidSystemContrastIfNeeded();
        PurgeCorruptedOfficeFontBitmapCaches();
    }

    if (!healthy || bypassKeyHeld || !genSettings.enabled) {
        shared.SetEnabled(false);
        DeactivateSaeotSymbolsFont();
        LogMessage(L"Service", L"Starting in %s (healthy=%d, bootBypassKey=%d, savedEnabled=%d).",
            (!healthy || bypassKeyHeld) ? L"SAFE BYPASS MODE" : L"PAUSED MODE (saved user preference)",
            healthy ? 1 : 0, bypassKeyHeld ? 1 : 0, genSettings.enabled ? 1 : 0);
    } else {
        shared.SetEnabled(true);
        NativeRegistryGuard::BackupNativeSettingsIfNeeded();
        if (interactiveDesktopMode && cfg.forceDisableClearType) {
            NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(cfg, shared.GetChromiumBoostMode());
        } else {
            ActivateSaeotSymbolsFont();
        }
        LogMessage(L"Service", L"saeot activated (%s, elevated=%d, globalIPC=%d).",
            RenderModeToName(static_cast<SaeotRenderMode>(cfg.renderMode)).c_str(),
            elevated ? 1 : 0,
            shared.IsGlobalNamespace() ? 1 : 0);
    }

    std::wstring exeDir = GetExecutableDirectory();
#if defined(_M_ARM64) || defined(__aarch64__)
    g_eventCtx.hook64Path     = exeDir + L"\\saeot_hookarm64.dll";
#elif defined(_WIN64)
    g_eventCtx.hook64Path     = exeDir + L"\\saeot_hook64.dll";
#else
    g_eventCtx.hook64Path     = exeDir + L"\\saeot_hook32.dll";
#endif
    g_eventCtx.helper32Path   = exeDir + L"\\saeot_helper32.exe";
    g_eventCtx.hook32Path     = exeDir + L"\\saeot_hook32.dll";
    g_eventCtx.userExclusions = userExclusions;
    g_eventCtx.shared         = &shared;

    // Grant Windows 11 AppContainer (UWP/WinUI3) & LPAC Read+Execute ACL on install dir and hook DLLs
    if (!exeDir.empty() && exeDir != L".") {
        GrantAppContainerReadExecuteAcl(exeDir);
    }
    if (GetFileAttributesW(g_eventCtx.hook64Path.c_str()) != INVALID_FILE_ATTRIBUTES) {
        GrantAppContainerReadExecuteAcl(g_eventCtx.hook64Path);
    }
    if (GetFileAttributesW(g_eventCtx.hook32Path.c_str()) != INVALID_FILE_ATTRIBUTES) {
        GrantAppContainerReadExecuteAcl(g_eventCtx.hook32Path);
    }

    // Event-driven desktop GUI hooks (WINEVENT_OUTOFCONTEXT: ZERO win32k overhead in target processes!)
    HWINEVENTHOOK hEvCreate = nullptr;
    HWINEVENTHOOK hEvShow   = nullptr;
    HWINEVENTHOOK hEvFg     = nullptr;
    HWINEVENTHOOK hEvName   = nullptr;

    auto installEventHooks = [&]() {
        if (!interactiveDesktopMode) return;
        if (!hEvCreate) {
            hEvCreate = SetWinEventHook(
                EVENT_OBJECT_CREATE, EVENT_OBJECT_CREATE,
                nullptr, OnDesktopWindowEvent, 0, 0,
                WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        }
        if (!hEvFg) {
            hEvFg = SetWinEventHook(
                EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
                nullptr, OnDesktopWindowEvent, 0, 0,
                WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        }
        if (!hEvShow) {
            hEvShow = SetWinEventHook(
                EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW,
                nullptr, OnDesktopWindowEvent, 0, 0,
                WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        }
        if (!hEvName) {
            hEvName = SetWinEventHook(
                EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE,
                nullptr, OnDesktopWindowEvent, 0, 0,
                WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        }
    };

    auto removeEventHooks = [&]() {
        if (hEvName)   { UnhookWinEvent(hEvName);   hEvName   = nullptr; }
        if (hEvShow)   { UnhookWinEvent(hEvShow);   hEvShow   = nullptr; }
        if (hEvFg)     { UnhookWinEvent(hEvFg);     hEvFg     = nullptr; }
        if (hEvCreate) { UnhookWinEvent(hEvCreate); hEvCreate = nullptr; }
    };

    uint32_t lastSyncedHanjaTier = ComputeHanjaBoostTier(cfg, shared.GetChromiumBoostMode());
    auto syncEbdtMirrorCacheTelemetry = [&]() {
        const uint32_t curTier = ComputeHanjaBoostTier(shared.Get()->config, shared.GetChromiumBoostMode());
        lastSyncedHanjaTier = curTier;
        EbdtMirrorSummary ebdtSummary = InspectSystemEbdtMirrorStatus(true, curTier);
        InterlockedExchange(&shared.Get()->ebdtTotalFonts, static_cast<LONG>(ebdtSummary.totalFonts));
        InterlockedExchange(&shared.Get()->ebdtCachedMirrors, static_cast<LONG>(ebdtSummary.validCount));
        WarmCoreSymbolAugmentedFontCache();
        LogMessage(L"Service", L"System EBDT font mirror cache ready: %zu/%zu verified valid (hanjaTier=%u).",
            ebdtSummary.validCount, ebdtSummary.totalFonts, curTier);
    };

    // Proactively cache & verify ALL installed system/user EBDT fonts on startup so toggling
    // IgnoreEmbeddedBitmaps ON provides instant, verified per-font mirror selection in Chrome/Edge!
    syncEbdtMirrorCacheTelemetry();

    svc::ProcessStartMonitor processMonitor;
    auto startProcessMonitor = [&]() {
        processMonitor.Start(
            g_eventCtx.hook64Path, g_eventCtx.helper32Path, g_eventCtx.hook32Path,
            g_eventCtx.userExclusions, elevated);
    };
    auto stopProcessMonitor = [&]() {
        processMonitor.Stop();
    };

    auto reloadUserExclusionsFromDisk = [&]() -> bool {
        SaeotConfig tmpCfg{};
        std::vector<std::wstring> freshExclusions;
        LoadConfigFromIni(GetDefaultConfigPath(), tmpCfg, &freshExclusions, nullptr);
        if (freshExclusions == g_eventCtx.userExclusions) {
            return false;
        }
        g_eventCtx.userExclusions = std::move(freshExclusions);
        processMonitor.UpdateUserExclusions(g_eventCtx.userExclusions);
        svc::ResetInjectorCache();
        return true;
    };

    if (shared.IsRenderingActive()) {
        installEventHooks();
        startProcessMonitor();
        if (interactiveDesktopMode) {
            NativeRegistryGuard::ApplyLegacySystemFontSubstitutionFromDisk(true);
        }
        // Immediate targeted sweep of currently visible GUI apps + Windows 11 shell UI
        svc::ScanAndInjectDesktopProcesses(
            g_eventCtx.hook64Path, g_eventCtx.helper32Path, g_eventCtx.hook32Path, g_eventCtx.userExclusions);
        InterlockedExchange(&shared.Get()->cigProtectedProcesses, svc::GetActiveCigProtectedCount());
        BroadcastSystemFontRefresh();
    }

    // Named shutdown event with Medium-IL EVENT_MODIFY_STATE SDDL so non-elevated saeot_tray.exe
    // and saeot_cli stop can cleanly stop an elevated saeot_svc.exe without ACCESS_DENIED, while
    // blocking Low/AppContainer/Untrusted sandboxes from terminating the font engine.
    auto createStopEvent = []() -> HANDLE {
        const wchar_t* sddls[] = {
            L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;0x00100002;;;AU)S:(ML;;NW;;;ME)",
            L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;0x00100002;;;AU)"
        };
        for (const wchar_t* sddl : sddls) {
            PSECURITY_DESCRIPTOR sd = nullptr;
            if (ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &sd, nullptr) && sd) {
                SECURITY_ATTRIBUTES sa{};
                sa.nLength = sizeof(sa);
                sa.lpSecurityDescriptor = sd;
                sa.bInheritHandle = FALSE;
                HANDLE h = CreateEventW(&sa, TRUE, FALSE, L"Local\\SaeotDaemonStopEvent");
                LocalFree(sd);
                if (h) {
                    ResetEvent(h);
                    return h;
                }
            }
        }
        HANDLE h = CreateEventW(nullptr, TRUE, FALSE, L"Local\\SaeotDaemonStopEvent");
        if (h) ResetEvent(h);
        return h;
    };
    HANDLE hStopEvent = createStopEvent();
    HANDLE hSyncEvent = CreateMediumIlEvent(kEventConfigSyncName, FALSE, FALSE);
    g_shutdownWakeEvent.store(hStopEvent, std::memory_order_release);

    // Hidden top-level window (never HWND_MESSAGE!) on a DEDICATED non-blocking message thread so
    // interactive daemon receives WM_QUERYENDSESSION / WM_ENDSESSION cleanly AND responds to desktop
    // SendMessageW(HWND_BROADCAST, ...) in <0.05ms even while the main daemon thread runs injection
    // waits, process sweeps, or DirectWrite FontCache flushes (eliminates cross-process broadcast stalls!).
    std::atomic<HWND>  shutdownWndHandle{ nullptr };
    std::atomic<DWORD> shutdownWndTid{ 0u };
    std::atomic<bool>  shutdownWndReady{ false };
    std::thread        shutdownWndThread;
    if (interactiveDesktopMode) {
        shutdownWndThread = std::thread([&]() {
            shutdownWndTid.store(GetCurrentThreadId(), std::memory_order_release);
            WNDCLASSEXW swc{ sizeof(swc) };
            swc.lpfnWndProc   = ServiceShutdownWndProc;
            swc.hInstance     = GetModuleHandleW(nullptr);
            swc.lpszClassName = L"SaeotSvcShutdownWatcher";
            RegisterClassExW(&swc);
            HWND hw = CreateWindowExW(
                0, swc.lpszClassName, L"saeot Service", 0,
                0, 0, 0, 0, nullptr, nullptr, swc.hInstance, nullptr);
            shutdownWndHandle.store(hw, std::memory_order_release);
            shutdownWndReady.store(true, std::memory_order_release);
            if (!hw) return;
            MSG smsg{};
            while (GetMessageW(&smsg, nullptr, 0, 0) > 0) {
                TranslateMessage(&smsg);
                DispatchMessageW(&smsg);
            }
            shutdownWndHandle.store(nullptr, std::memory_order_release);
        });
        for (int i = 0; i < 40 && !shutdownWndReady.load(std::memory_order_acquire); ++i) {
            Sleep(5);
        }
    }

    ULONGLONG lastReconcileTick = GetTickCount64();
    ULONGLONG lastDeltaTick     = lastReconcileTick;
    ULONGLONG lastMacAcTick     = lastReconcileTick;
    bool wasActive = shared.IsRenderingActive();
    LONG lastSyncedGen = shared.Get()->generation;

    svc::MacInputEngine macInputEngine;
    auto isSaeotServiceEnabled = [&]() -> bool {
        return shared.IsValid() && shared.Get()->enabled != 0 && shared.Get()->emergencyKill == 0;
    };
    auto publishMacInputStatus = [&]() {
        if (!shared.IsValid()) return;
        SaeotMacInputRuntimeState st = kMacInputStateOff;
        DWORD err = 0u;
        std::wstring blocker;
        macInputEngine.GetRuntimeStatus(st, err, blocker);
        shared.SetMacInputRuntimeStatus(st, err, blocker.empty() ? nullptr : blocker.c_str());
    };
    macInputEngine.ReloadAndSync(isSaeotServiceEnabled(), interactiveDesktopMode);
    publishMacInputStatus();

    while (!g_stopRequested.load()) {
        // True zero-CPU idle wait: wakes instantly on WinEvents, Windows messages, stop event, or config-sync event!
        HANDLE waitHandles[2]{};
        DWORD  waitCount = 0;
        if (hStopEvent) waitHandles[waitCount++] = hStopEvent;
        if (hSyncEvent) waitHandles[waitCount++] = hSyncEvent;

        DWORD waitRes = (waitCount > 0)
            ? MsgWaitForMultipleObjects(waitCount, waitHandles, FALSE, 500, QS_ALLINPUT)
            : MsgWaitForMultipleObjects(0, nullptr, FALSE, 500, QS_ALLINPUT);

        if (hStopEvent && waitRes == WAIT_OBJECT_0) {
            break;
        }
        const bool syncEventSignaled = (hSyncEvent && waitRes == (WAIT_OBJECT_0 + (hStopEvent ? 1u : 0u)));

        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        bool isActive = shared.IsRenderingActive();
        bool isKilled = (shared.Get()->emergencyKill != 0);

        if (isKilled && wasActive) {
            LogMessage(L"Service", L"Emergency Kill Switch detected! Removing event hooks and restoring native Windows settings.");
            macInputEngine.Stop();
            publishMacInputStatus();
            stopProcessMonitor();
            removeEventHooks();
            InterlockedExchange(&shared.Get()->cigProtectedProcesses, 0);
            if (interactiveDesktopMode) {
                NativeRegistryGuard::RestoreNativeWindowsSettings();
                BroadcastSystemFontRefresh();
            } else {
                DeactivateSaeotSymbolsFont();
            }
            wasActive = false;
        } else if (isActive && !wasActive) {
            reloadUserExclusionsFromDisk();
            syncEbdtMirrorCacheTelemetry();
            svc::ResetInjectorCache();
            installEventHooks();
            startProcessMonitor();
            if (interactiveDesktopMode && shared.Get()->config.forceDisableClearType) {
                NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(shared.Get()->config, shared.GetChromiumBoostMode());
            } else {
                ActivateSaeotSymbolsFont();
            }
            if (interactiveDesktopMode) {
                NativeRegistryGuard::ApplyLegacySystemFontSubstitutionFromDisk(true);
            }
            lastSyncedGen = shared.Get()->generation;
            svc::ScanAndInjectDesktopProcesses(
                g_eventCtx.hook64Path, g_eventCtx.helper32Path, g_eventCtx.hook32Path, g_eventCtx.userExclusions);
            InterlockedExchange(&shared.Get()->cigProtectedProcesses, svc::GetActiveCigProtectedCount());
            BroadcastSystemFontRefresh();
            lastReconcileTick = GetTickCount64();
            lastDeltaTick     = lastReconcileTick;
            macInputEngine.ReloadAndSync(isSaeotServiceEnabled(), interactiveDesktopMode);
            publishMacInputStatus();
            wasActive = true;
        } else if (isActive && wasActive && (shared.Get()->generation != lastSyncedGen || syncEventSignaled)) {
            lastSyncedGen = shared.Get()->generation;
            const bool exclusionsChanged = reloadUserExclusionsFromDisk();
            macInputEngine.ReloadAndSync(isSaeotServiceEnabled(), interactiveDesktopMode);
            publishMacInputStatus();
            const uint32_t curTier = ComputeHanjaBoostTier(shared.Get()->config, shared.GetChromiumBoostMode());
            if (curTier != lastSyncedHanjaTier ||
                (shared.Get()->config.ignoreEmbeddedBitmaps != 0 &&
                 shared.Get()->ebdtCachedMirrors < shared.Get()->ebdtTotalFonts)) {
                syncEbdtMirrorCacheTelemetry();
            }
            if (interactiveDesktopMode && shared.Get()->config.forceDisableClearType) {
                NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(shared.Get()->config, shared.GetChromiumBoostMode());
            }
            if (interactiveDesktopMode) {
                NativeRegistryGuard::ApplyLegacySystemFontSubstitutionFromDisk(true);
            }
            if (exclusionsChanged) {
                svc::ScanAndInjectDesktopProcesses(
                    g_eventCtx.hook64Path, g_eventCtx.helper32Path, g_eventCtx.hook32Path, g_eventCtx.userExclusions);
                InterlockedExchange(&shared.Get()->cigProtectedProcesses, svc::GetActiveCigProtectedCount());
                BroadcastSystemFontRefresh();
            }
        } else if (!isActive && wasActive) {
            macInputEngine.ReloadAndSync(isSaeotServiceEnabled(), interactiveDesktopMode);
            publishMacInputStatus();
            stopProcessMonitor();
            removeEventHooks();
            InterlockedExchange(&shared.Get()->cigProtectedProcesses, 0);
            if (interactiveDesktopMode) {
                NativeRegistryGuard::RestoreNativeWindowsSettings();
                BroadcastSystemFontRefresh();
            } else {
                DeactivateSaeotSymbolsFont();
            }
            wasActive = false;
        } else if (shared.Get()->generation != lastSyncedGen || syncEventSignaled) {
            lastSyncedGen = shared.Get()->generation;
            reloadUserExclusionsFromDisk();
            macInputEngine.ReloadAndSync(isSaeotServiceEnabled(), interactiveDesktopMode);
            publishMacInputStatus();
        }

        // ETW ProcessStartMonitor + WinEvents already catch newly launched GUI apps & windows in <10ms.
        // Keep lightweight background fallback sweeps at 2.5s (delta) / 15s (full reconcile) and 5s
        // anti-cheat safety checks to minimize kernel snapshot overhead on high-core hybrid CPUs!
        ULONGLONG now = GetTickCount64();
        if (now - lastMacAcTick >= 5000ULL) {
            lastMacAcTick = now;
            macInputEngine.PeriodicSafetyCheck(isSaeotServiceEnabled(), interactiveDesktopMode);
            publishMacInputStatus();
        }
        if (isActive && (now - lastReconcileTick >= 15000ULL)) {
            lastReconcileTick = now;
            lastDeltaTick     = now;
            svc::ScanAndInjectDesktopProcesses(
                g_eventCtx.hook64Path, g_eventCtx.helper32Path, g_eventCtx.hook32Path, g_eventCtx.userExclusions);
            InterlockedExchange(&shared.Get()->cigProtectedProcesses, svc::GetActiveCigProtectedCount());
        } else if (isActive && (now - lastDeltaTick >= 2500ULL)) {
            lastDeltaTick = now;
            svc::ScanAndInjectNewGuiProcesses(
                g_eventCtx.hook64Path, g_eventCtx.helper32Path, g_eventCtx.hook32Path, g_eventCtx.userExclusions);
            InterlockedExchange(&shared.Get()->cigProtectedProcesses, svc::GetActiveCigProtectedCount());
        }
    }

    macInputEngine.Stop();
    publishMacInputStatus();
    stopProcessMonitor();
    removeEventHooks();
    g_shutdownWakeEvent.store(nullptr, std::memory_order_release);
    if (shutdownWndThread.joinable()) {
        if (HWND hw = shutdownWndHandle.load(std::memory_order_acquire)) {
            PostMessageW(hw, WM_CLOSE, 0, 0);
        } else if (DWORD stid = shutdownWndTid.load(std::memory_order_acquire)) {
            PostThreadMessageW(stid, WM_QUIT, 0, 0);
        }
        shutdownWndThread.join();
    }
    const bool keepForOsReboot =
        g_osShutdownDetected.load() && wasActive && (shared.Get()->emergencyKill == 0);
    shared.SetEnabled(false);
    InterlockedExchange(&shared.Get()->servicePid, 0);
    InterlockedExchange(&shared.Get()->serviceElevated, 0);
    InterlockedExchange(&shared.Get()->cigProtectedProcesses, 0);
    if (!keepForOsReboot) {
        if (interactiveDesktopMode) {
            NativeRegistryGuard::RestoreNativeWindowsSettings();
            BroadcastSystemFontRefresh();
        } else {
            DeactivateSaeotSymbolsFont();
        }
    } else {
        LogMessage(L"Service", L"OS logoff/shutdown while active: preserving HKCU symbol shadows for zero-lag next logon.");
    }
    if (hSyncEvent) CloseHandle(hSyncEvent);
    if (hStopEvent) CloseHandle(hStopEvent);

    watchdog.RecordCleanShutdown();
    LogMessage(L"Service", L"Saeot service stopped cleanly.");
    return 0;
}

void WINAPI ServiceMain(DWORD, LPWSTR*) {
    g_svcStatusHandle = RegisterServiceCtrlHandlerW(kServiceName, ServiceCtrlHandler);
    if (!g_svcStatusHandle) return;

    g_svcStatus.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    ReportServiceStatus(SERVICE_START_PENDING, NO_ERROR, 3000);
    ReportServiceStatus(SERVICE_RUNNING);

    RunSaeotDaemonLoop(false);

    ReportServiceStatus(SERVICE_STOPPED);
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR lpCmdLine, int) {
    // Critical: run PerMonitorV2 so UIA physical screen coordinates & BitBlt/GetWindowRect match 1:1 on HiDPI displays!
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    std::wstring cmdLine = lpCmdLine ? lpCmdLine : L"";

    bool alreadyRunning = false;
    HANDLE hMutex = CreateMediumIlMutex(kMutexSvcInstanceName, TRUE, &alreadyRunning);
    if (hMutex && alreadyRunning) {
        CloseHandle(hMutex);
        return 0;
    }

    int rc = 0;
    if (cmdLine.find(L"--daemon") != std::wstring::npos || cmdLine.find(L"--interactive") != std::wstring::npos) {
        rc = RunSaeotDaemonLoop(true);
    } else {
        SERVICE_TABLE_ENTRYW table[] = {
            { const_cast<LPWSTR>(kServiceName), ServiceMain },
            { nullptr, nullptr }
        };
        if (!StartServiceCtrlDispatcherW(table)) {
            if (GetLastError() == ERROR_FAILED_SERVICE_CONTROLLER_CONNECT) {
                rc = RunSaeotDaemonLoop(true);
            } else {
                rc = 1;
            }
        }
    }

    if (hMutex) CloseHandle(hMutex);
    return rc;
}
