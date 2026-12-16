// saeot (새옷) System Tray Controller & Live macOS Font Control Panel
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <vssym32.h>

#include "../common/saeot_shared.h"
#include "../common/saeot_config.h"
#include "../common/saeot_safety.h"
#include "../common/saeot_i18n.h"
#include "../common/saeot_diag.h"
#include "../common/saeot_updater.h"
#include "../common/saeot_task_broker.h"
#include "../engine/macos_freetype_engine.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "uxtheme.lib")

using namespace saeot;

namespace {

constexpr UINT WM_TRAYICON                = WM_APP + 100;
constexpr UINT WM_UPD_BG_RESULT           = WM_APP + 110;
constexpr UINT WM_UPD_DLG_CHECK_DONE      = WM_APP + 111;
constexpr UINT WM_UPD_DLG_DL_PROGRESS     = WM_APP + 112;
constexpr UINT WM_UPD_DLG_DL_DONE         = WM_APP + 113;
constexpr UINT WM_SHOW_POST_UPGRADE_RPT   = WM_APP + 114;
constexpr UINT WM_SYNC_UI_THEME           = WM_APP + 115;
constexpr UINT WM_SYNC_UPDATE_CHANNEL     = WM_APP + 116;
constexpr UINT WM_OPEN_PREVIEW_FROM_CLI   = WM_APP + 117;
constexpr UINT kTrayIconId                = 1;
constexpr UINT_PTR kSyncTimerId           = 10;
constexpr UINT_PTR kTrayRetryTimerId      = 11;
constexpr UINT_PTR kBgUpdateTimerId       = 12;
constexpr int  kHotkeyEmergency     = 9001; // Ctrl + Alt + Shift + F12
constexpr wchar_t kAppUserModelId[] = L"saeot.Desktop";

UINT g_wmTaskbarCreated = 0;

enum TrayVisualState {
    kVisualStopped  = 0, // Service not running or emergency stopped (Amber)
    kVisualInactive = 1, // Service running, bypassed to Windows native (Gray)
    kVisualActive   = 2  // Service running, macOS FreeType active (Green)
};

enum MenuCmd : UINT {
    kCmdToggleActive     = 1001,
    kCmdOpenPreview      = 1002,
    kCmdShowDiagLog      = 1045,
    kCmdShowTerms        = 1046,
    kCmdCheckUpdate      = 1047,
    kCmdEmergencyStop    = 1020,
    kCmdStopAll          = 1021
};

enum CtrlId : int {
    kCtrlPresetLabel        = 2000,
    kCtrlPresetCombo        = 2001,
    kCtrlPixelModeLabel     = 2012,
    kCtrlPixelModeCombo     = 2013,
    kCtrlHintingLabel       = 2014,
    kCtrlHintingCombo       = 2015,
    kCtrlSubpixelLabel      = 2016,
    kCtrlSubpixelCombo      = 2017,
    kCtrlLcdFilterLabel     = 2018,
    kCtrlLcdFilterCombo     = 2019,
    kCtrlLangLabel          = 2023,
    kCtrlLangCombo          = 2024,
    kCtrlThemeLabel         = 2034,
    kCtrlThemeCombo         = 2035,
    kCtrlChromiumBoostLabel = 2036,
    kCtrlChromiumBoostCombo = 2037,
    kCtrlUpdateChannelLabel = 2038,
    kCtrlUpdateChannelCombo = 2039,
    kCtrlColorEmojiChk      = 2020,
    kCtrlTitlebarEmojiChk   = 2008,
    kCtrlIgnoreEbdtChk      = 2026,
    kCtrlApplyToTrayChk     = 2031,
    kCtrlTraceLogChk        = 2032,
    kCtrlEbdtStatusBtn      = 2027,
    kCtrlEbdtRefreshBtn     = 2028,
    kCtrlDiagLogBtn         = 2029,
    kCtrlTermsBtn           = 2030,
    kCtrlUpdateBtn          = 2033,
    kCtrlStemSlider         = 2002,
    kCtrlGammaSlider        = 2003,
    kCtrlContrastSlider     = 2004,
    kCtrlDarkContrastSlider = 2021,
    kCtrlStemLabel          = 2005,
    kCtrlGammaLabel         = 2006,
    kCtrlContrastLabel      = 2007,
    kCtrlDarkContrastLabel  = 2022,
    kCtrlApplyBtn           = 2009,
    kCtrlToggleBtn          = 2010,
    kCtrlResetBtn           = 2025,
    kCtrlRevertBtn          = 2011
};

struct TrayAppState {
    HINSTANCE hInst = nullptr;
    HWND hwndTray = nullptr;
    HWND hwndPreview = nullptr;
    HFONT uiFont = nullptr;
    HFONT uiBoldFont = nullptr;
    UINT currentDpi = 96;
    HICON iconActive = nullptr;
    HICON iconInactive = nullptr;
    HICON iconStopped = nullptr;
    HICON balloonIconInfo = nullptr;
    HICON balloonIconWarn = nullptr;
    HMODULE hSelfHookDll  = nullptr;
    bool    selfHookReady = false;
    NOTIFYICONDATAW nid{};
    SharedControlHandle shared;
    SaeotConfig editingCfg{};
    SaeotGeneralSettings generalSettings{};
    std::vector<std::wstring> userExclusions;
    std::vector<i18n::LanguageDescriptor> langList;
    MacOSFreeTypeEngine previewEngine;
    uint64_t previewFaceKey = 0;

    // Cached preview DIB so idle repaints cost 0% CPU!
    std::vector<uint8_t> cachedPreviewBgra;
    int cachedPreviewW = 0;
    int cachedPreviewH = 0;
    UINT cachedPreviewDpi = 96;
    bool previewDirty = true;

    TrayVisualState lastVisualState = kVisualStopped;
    bool trayIconAdded = false;
    uint32_t lastObservedGen = 0;
    LONG lastObservedProcs = -1;
    LONG lastObservedEbdtCached = -1;
    LONG64 lastObservedEbdtHits = -1;
    EbdtMirrorSummary ebdtSummary{};
    bool ebdtSummaryLoaded = false;

    LONG lastObservedDiagEpoch = 0;
    uint64_t lastObservedDiagLogSig = 0;
    size_t diagFailureCount = 0;
    std::wstring lastDiagProc;
    std::wstring lastDiagEvent;
    std::vector<DiagFailureRecord> recentDiagFailures;
    bool diagStatusLoaded = false;

    std::mutex        updateMutex;
    UpdateCheckResult cachedUpdate{};
    bool              hasCachedUpdate           = false;
    bool              bgUpdateChecked           = false;
    bool              updateCheckInFlight       = false;
    bool              pendingForceUpdateCheck   = false;
    bool              pendingForceUpdateBalloon = false;
    ULONGLONG         lastUpdateCheckTick       = 0;
    uint32_t          updateCheckSeq            = 0;
    PendingUpgradeReport pendingUpgradeReport{};

    // Re-entrancy, anti-bounce & single-modal-dialog protection
    HWND              activeModalDialog = nullptr;
    bool              uiActionBusy      = false;
    bool              shuttingDownTray  = false;
    int               lastActionId      = 0;
    ULONGLONG         lastActionTick    = 0;
    ULONGLONG         lastDisplayChangeTick = 0;
    std::atomic<bool> upgradeOpInFlight{ false };
    ULONGLONG         upgradeLaunchedTick = 0;

    // Active UI theme state (Dark / Light / Auto) & cached brushes
    bool              uiDarkMode = false;
    bool              trayMenuDarkMode = false;
    HBRUSH            hBrWindowBg = nullptr;
    HBRUSH            hBrInputBg  = nullptr;
};

TrayAppState g_app;

bool IsTrayUpgradeRecentlyLaunched() noexcept {
    const ULONGLONG t = g_app.upgradeLaunchedTick;
    if (t == 0) return false;
    const ULONGLONG now = GetTickCount64();
    return now >= t && (now - t) < kUpdateLaunchGraceMs;
}

inline int ScaleDpi(int px, UINT dpi) noexcept {
    return MulDiv(px, static_cast<int>(dpi > 0 ? dpi : 96u), 96);
}

// Clamps the Settings Panel (900x784dp) effective DPI to fit cleanly inside the target monitor's
// work area (e.g. 1080p@150%, 768p@100%, 1440p@200%, 4K@300%) so bottom action buttons never clip!
UINT ComputeEffectivePanelDpi(HWND hwnd, UINT rawDpi) {
    UINT dpi = (rawDpi >= 96u) ? rawDpi : 96u;
    HMONITOR mon = (hwnd && IsWindow(hwnd))
        ? MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST)
        : MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (mon && GetMonitorInfoW(mon, &mi)) {
        const int workW = std::max<int>(320, (mi.rcWork.right - mi.rcWork.left) - 16);
        const int workH = std::max<int>(240, (mi.rcWork.bottom - mi.rcWork.top) - 16);
        const UINT maxDpiW = static_cast<UINT>(MulDiv(workW, 96, 900));
        const UINT maxDpiH = static_cast<UINT>(MulDiv(workH, 96, 784));
        const UINT fitDpi  = std::max<UINT>(72u, std::min(maxDpiW, maxDpiH));
        if (dpi > fitDpi) {
            dpi = fitDpi;
        }
    }
    return dpi;
}

void RecreateUiFontsForDpi(UINT dpi) {
    if (dpi == 0) dpi = 96;
    g_app.currentDpi = dpi;
    if (g_app.uiFont) { DeleteObject(g_app.uiFont); g_app.uiFont = nullptr; }
    if (g_app.uiBoldFont) { DeleteObject(g_app.uiBoldFont); g_app.uiBoldFont = nullptr; }

    g_app.uiFont = CreateFontW(-ScaleDpi(13, dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    g_app.uiBoldFont = CreateFontW(-ScaleDpi(15, dpi), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

int PresetToComboIndex(uint32_t preset) noexcept {
    switch (preset) {
        case kPresetMacOSClassicGrayscale: return 0;
        case kPresetMacOSSequoia:          return 1;
        case kPresetMacOSLight:            return 2;
        case kPresetMacOSStrong:           return 3;
        case kPresetMacOSClassic:          return 4;
        case kPresetCustom:                return 5;
        default:                           return 5;
    }
}

SaeotPreset ComboIndexToPreset(int idx) noexcept {
    switch (idx) {
        case 0: return kPresetMacOSClassicGrayscale;
        case 1: return kPresetMacOSSequoia;
        case 2: return kPresetMacOSLight;
        case 3: return kPresetMacOSStrong;
        case 4: return kPresetMacOSClassic;
        default: return kPresetCustom;
    }
}

int PixelModeToComboIndex(uint32_t renderMode) noexcept {
    switch (renderMode) {
        case kRenderModeMacOSGrayscale:     return 0;
        case kRenderModeMacOSClassicLCD:    return 1;
        case kRenderModeMacOSClassicLCDBGR: return 2;
        case kRenderModeAliasedMono:        return 3;
        default:                            return 0;
    }
}

uint32_t ComboIndexToPixelMode(int idx) noexcept {
    switch (idx) {
        case 0: return kRenderModeMacOSGrayscale;
        case 1: return kRenderModeMacOSClassicLCD;
        case 2: return kRenderModeMacOSClassicLCDBGR;
        case 3: return kRenderModeAliasedMono;
        default: return kRenderModeMacOSGrayscale;
    }
}

int SubpixelPhasesToComboIndex(uint32_t phases) noexcept {
    switch (phases) {
        case 1: return 0;
        case 2: return 1;
        case 4: return 2;
        case 8: return 3;
        default: return 2;
    }
}

uint32_t ComboIndexToSubpixelPhases(int idx) noexcept {
    static constexpr uint32_t kMap[4] = { 1, 2, 4, 8 };
    return (idx >= 0 && idx < 4) ? kMap[idx] : 4u;
}

void PersistCurrentSettings() {
    SaveConfigToIni(GetDefaultConfigPath(), g_app.editingCfg, g_app.userExclusions, &g_app.generalSettings);
}

// Loads/toggles saeot_hook inside saeot_tray.exe itself when the user opts into
// "Apply to saeot Settings & Tray UI" — instant live ON/OFF with zero restart and zero FreeLibrary races!
void SyncSelfTrayHook(bool wantEnabled) {
    using FnHookInit       = BOOL(WINAPI*)(BOOL);
    using FnSetProcEnabled = void(WINAPI*)(BOOL);

    if (wantEnabled && !g_app.selfHookReady) {
        if (!g_app.hSelfHookDll) {
#if defined(_M_ARM64)
            const wchar_t* dllName = L"saeot_hookarm64.dll";
#elif defined(_WIN64)
            const wchar_t* dllName = L"saeot_hook64.dll";
#else
            const wchar_t* dllName = L"saeot_hook32.dll";
#endif
            std::wstring dllPath = GetExecutableDirectory() + L"\\" + dllName;
            g_app.hSelfHookDll = LoadLibraryW(dllPath.c_str());
        }
        if (g_app.hSelfHookDll) {
            auto pInit = reinterpret_cast<FnHookInit>(GetProcAddress(g_app.hSelfHookDll, "SaeotHookInit"));
            if (pInit && pInit(FALSE)) {
                g_app.selfHookReady = true;
            }
        }
    }

    if (g_app.selfHookReady && g_app.hSelfHookDll) {
        auto pSetEnabled = reinterpret_cast<FnSetProcEnabled>(GetProcAddress(g_app.hSelfHookDll, "SaeotSetProcessEnabled"));
        if (pSetEnabled) {
            pSetEnabled(wantEnabled ? TRUE : FALSE);
        }
    }

    if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
        RedrawWindow(g_app.hwndPreview, nullptr, nullptr,
            RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME | RDW_UPDATENOW);
    }
}

void ShutdownSelfTrayHook() {
    if (g_app.hSelfHookDll) {
        if (g_app.selfHookReady) {
            using FnHookShutdown = void(WINAPI*)();
            auto pShut = reinterpret_cast<FnHookShutdown>(GetProcAddress(g_app.hSelfHookDll, "SaeotHookShutdown"));
            if (pShut) pShut();
            g_app.selfHookReady = false;
        }
        FreeLibrary(g_app.hSelfHookDll);
        g_app.hSelfHookDll = nullptr;
    }
}

void RefreshEbdtMirrorStatus(bool ensureCached, bool forceRebuild = false) {
    const uint32_t hanjaTier = ComputeHanjaBoostTier(g_app.editingCfg, g_app.generalSettings.chromiumBoostMode);
    g_app.ebdtSummary = forceRebuild
        ? RebuildSystemEbdtCache(hanjaTier)
        : InspectSystemEbdtMirrorStatus(ensureCached, hanjaTier);
    g_app.ebdtSummaryLoaded = true;
    if (g_app.shared.IsValid() && !g_app.shared.IsReadOnly()) {
        InterlockedExchange(&g_app.shared.Get()->ebdtTotalFonts, static_cast<LONG>(g_app.ebdtSummary.totalFonts));
        InterlockedExchange(&g_app.shared.Get()->ebdtCachedMirrors, static_cast<LONG>(g_app.ebdtSummary.validCount));
        if (forceRebuild) {
            g_app.shared.NotifyDisplayChanged();
        }
    }
}

TrayVisualState QueryVisualState();
HICON GetIconForState(TrayVisualState st);
void ShowTrayBalloon(const std::wstring& title, const std::wstring& msg, DWORD flags);
bool RefreshDiagFailureStatus(bool notifyBalloonIfNew);

struct BgUpdatePayload {
    uint32_t          seq           = 0;
    bool              notifyBalloon = false;
    UpdateCheckResult result{};
};

void RefreshPreviewUpdateButton() {
    if (!g_app.hwndPreview || !IsWindow(g_app.hwndPreview)) return;
    std::wstring btnTxt = i18n::Tr("gui.upd.btn_check");
    {
        std::lock_guard<std::mutex> lock(g_app.updateMutex);
        if (g_app.hasCachedUpdate && g_app.cachedUpdate.ok && g_app.cachedUpdate.updateAvailable) {
            btnTxt = i18n::TrFmt("gui.upd.btn_avail", g_app.cachedUpdate.latestVersion.c_str());
        }
    }
    SetDlgItemTextW(g_app.hwndPreview, kCtrlUpdateBtn, btnTxt.c_str());
}

// Discards buffered button clicks / Space+Enter repeats accumulated while a synchronous action ran.
void DrainQueuedButtonClicks(HWND hwndRoot) {
    if (!hwndRoot || !IsWindow(hwndRoot)) return;
    MSG msg{};
    while (PeekMessageW(&msg, hwndRoot, WM_LBUTTONDOWN, WM_LBUTTONDBLCLK, PM_REMOVE)) {}
    EnumChildWindows(hwndRoot, [](HWND hChild, LPARAM) -> BOOL {
        wchar_t cls[32]{};
        if (GetClassNameW(hChild, cls, _countof(cls)) > 0 && _wcsicmp(cls, L"BUTTON") == 0) {
            MSG cm{};
            while (PeekMessageW(&cm, hChild, WM_LBUTTONDOWN, WM_LBUTTONDBLCLK, PM_REMOVE)) {}
            while (PeekMessageW(&cm, hChild, WM_KEYDOWN, WM_KEYUP, PM_REMOVE)) {}
            while (PeekMessageW(&cm, hChild, BM_CLICK, BM_CLICK, PM_REMOVE)) {}
        }
        return TRUE;
    }, 0);
}

// Serializes mutating Settings Panel & Tray actions against double-clicks, spam-clicks, re-entrancy,
// and concurrent CLI commands while providing clear visual busy feedback (disabled buttons + wait cursor).
class ScopedPanelActionGuard {
public:
    ScopedPanelActionGuard(HWND hwndPanel, int actionId, ULONGLONG cooldownMs, bool showWaitCursor, bool acquireControlLock = true)
        : m_hwndPanel(hwndPanel), m_actionId(actionId), m_showWaitCursor(showWaitCursor)
    {
        if (g_app.uiActionBusy || g_app.shuttingDownTray) {
            return;
        }
        const ULONGLONG now = GetTickCount64();
        if (actionId != 0 && cooldownMs > 0 &&
            g_app.lastActionId == actionId &&
            now >= g_app.lastActionTick &&
            (now - g_app.lastActionTick) < cooldownMs) {
            if (hwndPanel && IsWindow(hwndPanel)) {
                DrainQueuedButtonClicks(hwndPanel);
            }
            return;
        }

        g_app.uiActionBusy = true;
        m_active = true;

        if (m_showWaitCursor) {
            m_prevCursor = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
        }

        static constexpr int kActionCtrls[] = {
            kCtrlApplyBtn, kCtrlToggleBtn, kCtrlResetBtn, kCtrlRevertBtn,
            kCtrlEbdtRefreshBtn, kCtrlEbdtStatusBtn, kCtrlDiagLogBtn,
            kCtrlUpdateBtn, kCtrlTermsBtn, kCtrlChromiumBoostCombo
        };
        if (m_hwndPanel && IsWindow(m_hwndPanel)) {
            for (int cid : kActionCtrls) {
                HWND hc = GetDlgItem(m_hwndPanel, cid);
                if (hc && IsWindow(hc) && IsWindowEnabled(hc)) {
                    EnableWindow(hc, FALSE);
                    m_disabledCtrls.push_back(hc);
                }
            }
        }

        if (acquireControlLock) {
            m_controlLock.Acquire(kMutexControlName, 5000);
        }
    }

    ~ScopedPanelActionGuard() {
        if (!m_active) return;
        m_controlLock.Unlock();

        if (m_hwndPanel && IsWindow(m_hwndPanel)) {
            DrainQueuedButtonClicks(m_hwndPanel);
            for (HWND hc : m_disabledCtrls) {
                if (hc && IsWindow(hc)) {
                    EnableWindow(hc, TRUE);
                }
            }
            DrainQueuedButtonClicks(m_hwndPanel);
        }
        if (m_showWaitCursor) {
            SetCursor(m_prevCursor ? m_prevCursor : LoadCursorW(nullptr, IDC_ARROW));
        }
        g_app.lastActionId   = m_actionId;
        g_app.lastActionTick = GetTickCount64();
        g_app.uiActionBusy   = false;
    }

    ScopedPanelActionGuard(const ScopedPanelActionGuard&) = delete;
    ScopedPanelActionGuard& operator=(const ScopedPanelActionGuard&) = delete;

    bool IsEntered() const noexcept { return m_active; }

private:
    HWND               m_hwndPanel = nullptr;
    int                m_actionId  = 0;
    bool               m_showWaitCursor = false;
    bool               m_active    = false;
    HCURSOR            m_prevCursor = nullptr;
    std::vector<HWND>  m_disabledCtrls;
    ScopedNamedMutex   m_controlLock;
};

void TriggerAsyncUpdateCheck(bool notifyBalloon, bool forceCheck) {
    const SaeotUpdateChannel ch = g_app.generalSettings.updateChannel;
    uint32_t seq = 0;
    {
        std::lock_guard<std::mutex> lock(g_app.updateMutex);
        const ULONGLONG now = GetTickCount64();
        if (g_app.updateCheckInFlight) {
            // Never spawn a storm of parallel detached threads if channel is changed rapidly!
            // Coalesce into a single follow-up check once the in-flight worker completes.
            if (forceCheck) {
                g_app.pendingForceUpdateCheck   = true;
                g_app.pendingForceUpdateBalloon = g_app.pendingForceUpdateBalloon || notifyBalloon;
                g_app.hasCachedUpdate           = false;
                ++g_app.updateCheckSeq;
            }
            return;
        }
        if (!forceCheck) {
            if (g_app.hasCachedUpdate && g_app.cachedUpdate.ok &&
                g_app.cachedUpdate.channel == ch &&
                (now - g_app.lastUpdateCheckTick) < 30000ULL) {
                return;
            }
        }
        g_app.updateCheckInFlight       = true;
        g_app.pendingForceUpdateCheck   = false;
        g_app.pendingForceUpdateBalloon = false;
        seq = ++g_app.updateCheckSeq;
        if (forceCheck) {
            g_app.hasCachedUpdate = false;
        }
    }
    RefreshPreviewUpdateButton();
    if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
        InvalidateRect(g_app.hwndPreview, nullptr, FALSE);
    }

    HWND targetHwnd = g_app.hwndTray;
    if (!targetHwnd || !IsWindow(targetHwnd)) {
        targetHwnd = g_app.hwndPreview;
    }
    if (!targetHwnd || !IsWindow(targetHwnd)) {
        std::lock_guard<std::mutex> lock(g_app.updateMutex);
        g_app.updateCheckInFlight = false;
        return;
    }

    std::thread([targetHwnd, ch, seq, notifyBalloon]() {
        auto* payload = new BgUpdatePayload();
        payload->seq           = seq;
        payload->notifyBalloon = notifyBalloon;
        payload->result        = CheckForLatestRelease(ch);
        if (IsWindow(targetHwnd)) {
            PostMessageW(targetHwnd, WM_UPD_BG_RESULT, 0, reinterpret_cast<LPARAM>(payload));
        } else {
            delete payload;
        }
    }).detach();
}

void HandleAsyncUpdateResult(LPARAM lParam) {
    auto* payload = reinterpret_cast<BgUpdatePayload*>(lParam);
    if (!payload) return;

    bool accepted     = false;
    bool notify       = false;
    bool runFollowUp  = false;
    bool followBalloon = false;
    std::wstring latestTag;
    {
        std::lock_guard<std::mutex> lock(g_app.updateMutex);
        g_app.updateCheckInFlight = false;
        if (g_app.pendingForceUpdateCheck) {
            runFollowUp = true;
            followBalloon = g_app.pendingForceUpdateBalloon;
            g_app.pendingForceUpdateCheck   = false;
            g_app.pendingForceUpdateBalloon = false;
        } else if (payload->seq == g_app.updateCheckSeq) {
            g_app.lastUpdateCheckTick = GetTickCount64();
            g_app.cachedUpdate        = payload->result;
            g_app.hasCachedUpdate     = true;
            accepted = true;
            if (payload->notifyBalloon && payload->result.ok && payload->result.updateAvailable) {
                notify = true;
                latestTag = payload->result.latestTag;
            }
        }
    }
    if (accepted) {
        RefreshPreviewUpdateButton();
        if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
            InvalidateRect(g_app.hwndPreview, nullptr, FALSE);
        }
        if (notify) {
            ShowTrayBalloon(
                i18n::Tr("balloon.upd_avail.title"),
                i18n::TrFmt("balloon.upd_avail.msg", latestTag.c_str()),
                NIIF_INFO);
        }
    }
    delete payload;
    if (runFollowUp && !g_app.shuttingDownTray) {
        TriggerAsyncUpdateCheck(followBalloon, /*forceCheck=*/true);
    }
}

// ============================================================================
// Windows 11 Native Dark / Light Mode Engine (Settings Panel, Dialogs & Tray Menu)
// ============================================================================
enum class PreferredAppMode : int {
    Default    = 0,
    AllowDark  = 1,
    ForceDark  = 2,
    ForceLight = 3
};

struct UiPalette {
    bool     isDark;
    COLORREF windowBg;
    COLORREF surfaceBg;
    COLORREF inputBg;
    COLORREF listBg;
    COLORREF listAltBg;
    COLORREF border;
    COLORREF text;
    COLORREF subText;
    COLORREF mutedText;
    COLORREF pillBg;
};

struct SemanticCardColors {
    COLORREF bg;
    COLORREF border;
    COLORREF dot;
    COLORREF title;
};

enum class CardTone {
    Emerald,
    Slate,
    Amber,
    Red,
    Blue
};

UiPalette GetActiveUiPalette(bool isDark) noexcept {
    if (isDark) {
        return UiPalette{
            /*isDark=*/   true,
            /*windowBg=*/ RGB(32, 32, 32),
            /*surfaceBg=*/RGB(43, 43, 46),
            /*inputBg=*/  RGB(38, 39, 43),
            /*listBg=*/   RGB(28, 29, 32),
            /*listAltBg=*/RGB(36, 38, 43),
            /*border=*/   RGB(68, 72, 80),
            /*text=*/     RGB(243, 244, 246),
            /*subText=*/  RGB(186, 194, 206),
            /*mutedText=*/RGB(148, 163, 184),
            /*pillBg=*/   RGB(26, 28, 33)
        };
    }
    return UiPalette{
        /*isDark=*/   false,
        /*windowBg=*/ RGB(255, 255, 255),
        /*surfaceBg=*/RGB(248, 250, 252),
        /*inputBg=*/  RGB(255, 255, 255),
        /*listBg=*/   RGB(255, 255, 255),
        /*listAltBg=*/RGB(248, 250, 252),
        /*border=*/   RGB(203, 213, 225),
        /*text=*/     RGB(24, 24, 27),
        /*subText=*/  RGB(71, 85, 105),
        /*mutedText=*/RGB(100, 116, 139),
        /*pillBg=*/   RGB(255, 255, 255)
    };
}

SemanticCardColors GetSemanticCardColors(CardTone tone, bool isDark) noexcept {
    if (isDark) {
        switch (tone) {
            case CardTone::Emerald: return { RGB(18, 46, 36), RGB(16, 185, 129), RGB(52, 211, 153), RGB(110, 231, 183) };
            case CardTone::Slate:   return { RGB(42, 46, 54), RGB(82, 92, 108),  RGB(148, 163, 184), RGB(226, 232, 240) };
            case CardTone::Amber:   return { RGB(56, 40, 18), RGB(217, 119, 6),  RGB(251, 191, 36),  RGB(253, 224, 71)  };
            case CardTone::Red:     return { RGB(58, 24, 28), RGB(220, 38, 38),  RGB(248, 113, 113), RGB(252, 165, 165) };
            case CardTone::Blue:    return { RGB(24, 38, 66), RGB(59, 130, 246), RGB(96, 165, 250),  RGB(147, 197, 253) };
        }
    }
    switch (tone) {
        case CardTone::Emerald: return { RGB(236, 253, 245), RGB(16, 185, 129),  RGB(5, 150, 105),   RGB(6, 95, 70)    };
        case CardTone::Slate:   return { RGB(241, 245, 249), RGB(148, 163, 184), RGB(100, 116, 139), RGB(51, 65, 85)   };
        case CardTone::Amber:   return { RGB(255, 251, 235), RGB(245, 158, 11),  RGB(217, 119, 6),   RGB(146, 64, 14)  };
        case CardTone::Red:     return { RGB(254, 242, 242), RGB(239, 68, 68),   RGB(220, 38, 38),   RGB(153, 27, 27)  };
        case CardTone::Blue:    return { RGB(239, 246, 255), RGB(59, 130, 246),  RGB(37, 99, 235),   RGB(30, 64, 175)  };
    }
    return { RGB(241, 245, 249), RGB(148, 163, 184), RGB(100, 116, 139), RGB(51, 65, 85) };
}

void ApplyUxThemeProcessAppMode(PreferredAppMode mode) noexcept {
    HMODULE hUx = GetModuleHandleW(L"uxtheme.dll");
    if (!hUx) hUx = LoadLibraryW(L"uxtheme.dll");
    if (!hUx) return;
    using FnSetPreferredAppMode = PreferredAppMode(WINAPI*)(PreferredAppMode);
    using FnFlushMenuThemes     = void(WINAPI*)();
    auto pSetMode = reinterpret_cast<FnSetPreferredAppMode>(GetProcAddress(hUx, MAKEINTRESOURCEA(135)));
    auto pFlush   = reinterpret_cast<FnFlushMenuThemes>(GetProcAddress(hUx, MAKEINTRESOURCEA(136)));
    if (pSetMode) pSetMode(mode);
    if (pFlush)   pFlush();
}

void AllowDarkModeOnHwnd(HWND hwnd, bool isDark) noexcept {
    if (!hwnd || !IsWindow(hwnd)) return;
    HMODULE hUx = GetModuleHandleW(L"uxtheme.dll");
    if (hUx) {
        using FnAllowDarkModeForWindow = BOOL(WINAPI*)(HWND, BOOL);
        auto pAllow = reinterpret_cast<FnAllowDarkModeForWindow>(GetProcAddress(hUx, MAKEINTRESOURCEA(133)));
        if (pAllow) pAllow(hwnd, isDark ? TRUE : FALSE);
    }
    constexpr DWORD kDwmwaUseImmersiveDarkMode20 = 20;
    constexpr DWORD kDwmwaUseImmersiveDarkMode19 = 19;
    BOOL darkVal = isDark ? TRUE : FALSE;
    if (FAILED(DwmSetWindowAttribute(hwnd, kDwmwaUseImmersiveDarkMode20, &darkVal, sizeof(darkVal)))) {
        DwmSetWindowAttribute(hwnd, kDwmwaUseImmersiveDarkMode19, &darkVal, sizeof(darkVal));
    }
}

void RebuildThemeBrushes(bool isDark) noexcept {
    if (g_app.hBrWindowBg) { DeleteObject(g_app.hBrWindowBg); g_app.hBrWindowBg = nullptr; }
    if (g_app.hBrInputBg)  { DeleteObject(g_app.hBrInputBg);  g_app.hBrInputBg  = nullptr; }
    UiPalette pal = GetActiveUiPalette(isDark);
    g_app.hBrWindowBg = CreateSolidBrush(pal.windowBg);
    g_app.hBrInputBg  = CreateSolidBrush(pal.inputBg);
}

LRESULT CALLBACK DarkListViewSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR) {
    if (msg == WM_NOTIFY && g_app.uiDarkMode && lParam != 0) {
        auto* hdr = reinterpret_cast<NMHDR*>(lParam);
        HWND hHeader = ListView_GetHeader(hwnd);
        if (hHeader && hdr->hwndFrom == hHeader && hdr->code == NM_CUSTOMDRAW) {
            auto* cd = reinterpret_cast<NMCUSTOMDRAW*>(lParam);
            if (cd->dwDrawStage == CDDS_PREPAINT) {
                return CDRF_NOTIFYITEMDRAW;
            }
            if (cd->dwDrawStage == CDDS_ITEMPREPAINT) {
                SetTextColor(cd->hdc, RGB(230, 234, 240));
                return CDRF_NEWFONT;
            }
        }
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

void ApplyThemeToSingleControl(HWND hCtrl, bool isDark) noexcept {
    if (!hCtrl || !IsWindow(hCtrl)) return;
    wchar_t cls[64]{};
    if (GetClassNameW(hCtrl, cls, _countof(cls)) <= 0) return;
    UiPalette pal = GetActiveUiPalette(isDark);

    AllowDarkModeOnHwnd(hCtrl, isDark);

    if (_wcsicmp(cls, L"COMBOBOX") == 0) {
        SetWindowTheme(hCtrl, isDark ? L"DarkMode_CFD" : L"Explorer", nullptr);
        COMBOBOXINFO cbi{};
        cbi.cbSize = sizeof(cbi);
        if (GetComboBoxInfo(hCtrl, &cbi) && cbi.hwndList && IsWindow(cbi.hwndList)) {
            AllowDarkModeOnHwnd(cbi.hwndList, isDark);
            SetWindowTheme(cbi.hwndList, isDark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
        }
    } else if (_wcsicmp(cls, L"BUTTON") == 0) {
        SetWindowTheme(hCtrl, isDark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    } else if (_wcsicmp(cls, L"EDIT") == 0) {
        SetWindowTheme(hCtrl, isDark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    } else if (_wcsicmp(cls, TRACKBAR_CLASSW) == 0) {
        SetWindowTheme(hCtrl, isDark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    } else if (_wcsicmp(cls, WC_LISTVIEWW) == 0) {
        SetWindowTheme(hCtrl, isDark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
        ListView_SetBkColor(hCtrl, pal.listBg);
        ListView_SetTextBkColor(hCtrl, pal.listBg);
        ListView_SetTextColor(hCtrl, pal.text);
        SetWindowSubclass(hCtrl, DarkListViewSubclassProc, 0x5A30u, 0);
        if (HWND hHdr = ListView_GetHeader(hCtrl)) {
            AllowDarkModeOnHwnd(hHdr, isDark);
            SetWindowTheme(hHdr, isDark ? L"DarkMode_ItemsView" : L"Explorer", nullptr);
            InvalidateRect(hHdr, nullptr, TRUE);
        }
    }
    InvalidateRect(hCtrl, nullptr, TRUE);
}

void ApplyThemeToWindowAndChildren(HWND hwnd, bool isDark) noexcept {
    if (!hwnd || !IsWindow(hwnd)) return;
    AllowDarkModeOnHwnd(hwnd, isDark);
    EnumChildWindows(hwnd, [](HWND hChild, LPARAM lp) -> BOOL {
        ApplyThemeToSingleControl(hChild, lp != 0);
        return TRUE;
    }, isDark ? 1 : 0);
    // Notify DWM frame & our own titlebar overlay (if ApplyToTray is ON) to repaint immediately
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    SendMessageW(hwnd, WM_THEMECHANGED, 0, 0);
    RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME | RDW_UPDATENOW);
}

bool EraseWindowWithThemeBg(HWND hwnd, HDC hdc) noexcept {
    if (!hwnd || !hdc) return false;
    RECT rc{};
    GetClientRect(hwnd, &rc);
    if (!g_app.hBrWindowBg) {
        RebuildThemeBrushes(g_app.uiDarkMode);
    }
    FillRect(hdc, &rc, g_app.hBrWindowBg ? g_app.hBrWindowBg : reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1));
    return true;
}

bool HandleThemedControlColor(UINT msg, WPARAM wParam, LPARAM lParam, LRESULT& outResult) noexcept {
    HDC hdc = reinterpret_cast<HDC>(wParam);
    HWND hCtrl = reinterpret_cast<HWND>(lParam);
    if (!hdc) return false;
    if (!g_app.hBrWindowBg || !g_app.hBrInputBg) {
        RebuildThemeBrushes(g_app.uiDarkMode);
    }
    UiPalette pal = GetActiveUiPalette(g_app.uiDarkMode);

    if (msg == WM_CTLCOLORSTATIC) {
        wchar_t cls[32]{};
        bool isEdit = (hCtrl && GetClassNameW(hCtrl, cls, _countof(cls)) > 0 && _wcsicmp(cls, L"EDIT") == 0);
        SetTextColor(hdc, pal.text);
        SetBkColor(hdc, isEdit ? pal.inputBg : pal.windowBg);
        outResult = reinterpret_cast<LRESULT>(isEdit ? g_app.hBrInputBg : g_app.hBrWindowBg);
        return true;
    }
    if (msg == WM_CTLCOLORBTN) {
        SetTextColor(hdc, pal.text);
        SetBkColor(hdc, pal.windowBg);
        outResult = reinterpret_cast<LRESULT>(g_app.hBrWindowBg);
        return true;
    }
    if (msg == WM_CTLCOLOREDIT || msg == WM_CTLCOLORLISTBOX) {
        SetTextColor(hdc, pal.text);
        SetBkColor(hdc, pal.inputBg);
        outResult = reinterpret_cast<LRESULT>(g_app.hBrInputBg);
        return true;
    }
    return false;
}

// Handles NM_CUSTOMDRAW for dark-mode BS_AUTOCHECKBOX so Windows 11 renders the modern
// dark checkbox box WITH crisp bright text (avoiding Win32's black-text-on-dark-bg bug!).
bool HandleDarkCheckboxCustomDraw(LPARAM lParam, LRESULT& outResult) noexcept {
    if (!g_app.uiDarkMode) return false;
    auto* cd = reinterpret_cast<NMCUSTOMDRAW*>(lParam);
    if (!cd || !cd->hdr.hwndFrom) return false;
    wchar_t cls[32]{};
    if (GetClassNameW(cd->hdr.hwndFrom, cls, _countof(cls)) <= 0 || _wcsicmp(cls, L"BUTTON") != 0) {
        return false;
    }
    LONG style = GetWindowLongW(cd->hdr.hwndFrom, GWL_STYLE);
    LONG bsType = style & BS_TYPEMASK;
    if (bsType != BS_AUTOCHECKBOX && bsType != BS_CHECKBOX) {
        return false;
    }
    if (cd->dwDrawStage != CDDS_PREPAINT) return false;

    HDC hdc = cd->hdc;
    RECT rc = cd->rc;
    UiPalette pal = GetActiveUiPalette(true);
    if (g_app.hBrWindowBg) {
        FillRect(hdc, &rc, g_app.hBrWindowBg);
    }

    const UINT dpi = GetDpiForWindow(cd->hdr.hwndFrom);
    const int boxSz = ScaleDpi(16, dpi);
    RECT boxRc{};
    boxRc.left   = rc.left;
    boxRc.top    = rc.top + ((rc.bottom - rc.top) - boxSz) / 2;
    boxRc.right  = boxRc.left + boxSz;
    boxRc.bottom = boxRc.top + boxSz;

    const bool checked  = (SendMessageW(cd->hdr.hwndFrom, BM_GETCHECK, 0, 0) == BST_CHECKED);
    const bool disabled = (cd->uItemState & CDIS_DISABLED) != 0;
    const bool hot      = (cd->uItemState & CDIS_HOT) != 0;
    const bool pressed  = (cd->uItemState & CDIS_SELECTED) != 0;

    int stateId = checked ? CBS_CHECKEDNORMAL : CBS_UNCHECKEDNORMAL;
    if (disabled)     stateId = checked ? CBS_CHECKEDDISABLED : CBS_UNCHECKEDDISABLED;
    else if (pressed) stateId = checked ? CBS_CHECKEDPRESSED  : CBS_UNCHECKEDPRESSED;
    else if (hot)     stateId = checked ? CBS_CHECKEDHOT      : CBS_UNCHECKEDHOT;

    HTHEME hTheme = OpenThemeData(cd->hdr.hwndFrom, L"DarkMode_Explorer::Button");
    if (!hTheme) hTheme = OpenThemeData(cd->hdr.hwndFrom, L"Button");
    if (hTheme) {
        DrawThemeBackground(hTheme, hdc, BP_CHECKBOX, stateId, &boxRc, nullptr);
        CloseThemeData(hTheme);
    } else {
        DrawFrameControl(hdc, &boxRc, DFC_BUTTON, DFCS_BUTTONCHECK | (checked ? DFCS_CHECKED : 0));
    }

    wchar_t textBuf[256]{};
    GetWindowTextW(cd->hdr.hwndFrom, textBuf, _countof(textBuf));
    RECT textRc = rc;
    textRc.left = boxRc.right + ScaleDpi(6, dpi);

    HFONT hFont = reinterpret_cast<HFONT>(SendMessageW(cd->hdr.hwndFrom, WM_GETFONT, 0, 0));
    HGDIOBJ oldFont = hFont ? SelectObject(hdc, hFont) : nullptr;
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, disabled ? pal.mutedText : pal.text);
    DrawTextW(hdc, textBuf, -1, &textRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    if ((cd->uItemState & CDIS_FOCUS) != 0 && (cd->uItemState & CDIS_SHOWKEYBOARDCUES) != 0) {
        RECT focusRc = textRc;
        DrawTextW(hdc, textBuf, -1, &focusRc, DT_CALCRECT | DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        focusRc.top = rc.top + 1;
        focusRc.bottom = rc.bottom - 1;
        DrawFocusRect(hdc, &focusRc);
    }
    if (oldFont) SelectObject(hdc, oldFont);

    outResult = CDRF_SKIPDEFAULT;
    return true;
}

int UiThemeToComboIndex(const std::wstring& themePref) noexcept {
    std::wstring norm = NormalizeUiThemePreference(themePref);
    if (norm == L"light") return 1;
    if (norm == L"dark")  return 2;
    return 0; // auto (follow system)
}

std::wstring ComboIndexToUiTheme(int idx) {
    if (idx == 1) return L"light";
    if (idx == 2) return L"dark";
    return L"auto";
}

// Re-evaluates effective UI & tray menu dark mode from generalSettings.uiTheme + Windows Personalize,
// updates process UxTheme mode, cached brushes, and live windows immediately!
void SyncUiThemeState(bool forceRefresh = false) {
    std::wstring norm = NormalizeUiThemePreference(g_app.generalSettings.uiTheme);
    if (norm.empty()) norm = L"auto";
    g_app.generalSettings.uiTheme = norm;

    const bool wantUiDark   = ResolveEffectiveUiDarkMode(norm, /*forTrayMenu=*/false);
    const bool wantMenuDark = ResolveEffectiveUiDarkMode(norm, /*forTrayMenu=*/true);

    PreferredAppMode appMode = PreferredAppMode::AllowDark;
    if (norm == L"dark")       appMode = PreferredAppMode::ForceDark;
    else if (norm == L"light") appMode = PreferredAppMode::ForceLight;
    else                       appMode = wantMenuDark ? PreferredAppMode::ForceDark : PreferredAppMode::ForceLight;

    const bool changed = forceRefresh || (wantUiDark != g_app.uiDarkMode) || (wantMenuDark != g_app.trayMenuDarkMode) || !g_app.hBrWindowBg;
    g_app.uiDarkMode       = wantUiDark;
    g_app.trayMenuDarkMode = wantMenuDark;

    if (changed) {
        ApplyUxThemeProcessAppMode(appMode);
        RebuildThemeBrushes(wantUiDark);
        if (g_app.hwndTray && IsWindow(g_app.hwndTray)) {
            AllowDarkModeOnHwnd(g_app.hwndTray, wantMenuDark);
        }
        if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
            ApplyThemeToWindowAndChildren(g_app.hwndPreview, wantUiDark);
        }
    }
}

void ApplyWin11DialogChrome(HWND hwnd) {
    if (!hwnd) return;
    constexpr DWORD kDwmwaWindowCornerPreference = 33;
    constexpr DWORD kDwmwcpRound = 2;
    DwmSetWindowAttribute(hwnd, kDwmwaWindowCornerPreference, &kDwmwcpRound, sizeof(kDwmwcpRound));
    AllowDarkModeOnHwnd(hwnd, g_app.uiDarkMode);
    HICON icon = GetIconForState(QueryVisualState());
    if (icon) {
        SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon));
        SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon));
    }
}

void CenterDialogOnOwner(HWND hwndDlg, HWND owner) {
    RECT rcDlg{};
    GetWindowRect(hwndDlg, &rcDlg);
    int w = rcDlg.right - rcDlg.left;
    int h = rcDlg.bottom - rcDlg.top;

    RECT refRc{};
    if (owner && IsWindow(owner) && IsWindowVisible(owner)) {
        GetWindowRect(owner, &refRc);
    } else {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &refRc, 0);
    }
    int x = refRc.left + ((refRc.right - refRc.left) - w) / 2;
    int y = refRc.top  + ((refRc.bottom - refRc.top) - h) / 2;

    HMONITOR mon = MonitorFromPoint(POINT{ x + w / 2, y + h / 2 }, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(mon, &mi)) {
        if (x < mi.rcWork.left) x = mi.rcWork.left;
        if (y < mi.rcWork.top)  y = mi.rcWork.top;
        if (x + w > mi.rcWork.right)  x = std::max<int>(mi.rcWork.left, mi.rcWork.right - w);
        if (y + h > mi.rcWork.bottom) y = std::max<int>(mi.rcWork.top,  mi.rcWork.bottom - h);
    }
    SetWindowPos(hwndDlg, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

bool FocusExistingModalDialogIfOpen() {
    if (g_app.activeModalDialog && IsWindow(g_app.activeModalDialog)) {
        ShowWindow(g_app.activeModalDialog, SW_SHOWNORMAL);
        SetForegroundWindow(g_app.activeModalDialog);
        return true;
    }
    return false;
}

void RunModalOwnedWindow(HWND hwndDlg, HWND owner) {
    HWND prevModal = g_app.activeModalDialog;
    g_app.activeModalDialog = hwndDlg;

    const bool disableOwner = (owner && IsWindow(owner) && IsWindowVisible(owner) && owner != hwndDlg);
    if (disableOwner) {
        EnableWindow(owner, FALSE);
    }
    ShowWindow(hwndDlg, SW_SHOWNORMAL);
    UpdateWindow(hwndDlg);
    SetForegroundWindow(hwndDlg);

    MSG msg{};
    while (IsWindow(hwndDlg) && GetMessageW(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE &&
            (msg.hwnd == hwndDlg || IsChild(hwndDlg, msg.hwnd))) {
            // Route through WM_CLOSE so dialogs (e.g. UpdateDialog during download) can safely guard closing!
            SendMessageW(hwndDlg, WM_CLOSE, 0, 0);
            if (!IsWindow(hwndDlg)) break;
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (g_app.activeModalDialog == hwndDlg) {
        g_app.activeModalDialog = prevModal;
    }

    if (disableOwner && IsWindow(owner)) {
        DrainQueuedButtonClicks(owner);
        EnableWindow(owner, TRUE);
        DrainQueuedButtonClicks(owner);
        SetForegroundWindow(owner);
        InvalidateRect(owner, nullptr, FALSE);
    }
}

bool CopyWideTextToClipboard(HWND owner, const std::wstring& text) {
    if (text.empty()) return false;
    if (!OpenClipboard(owner)) return false;
    EmptyClipboard();
    const size_t bytes = (text.size() + 1u) * sizeof(wchar_t);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (hMem) {
        void* p = GlobalLock(hMem);
        if (p) {
            std::memcpy(p, text.c_str(), bytes);
            GlobalUnlock(hMem);
            SetClipboardData(CF_UNICODETEXT, hMem);
        } else {
            GlobalFree(hMem);
        }
    }
    CloseClipboard();
    return hMem != nullptr;
}

std::wstring ResolveActiveErrorLogPath() {
    std::wstring primary = GetSaeotErrorLogPath();
    if (GetFileAttributesW(primary.c_str()) != INVALID_FILE_ATTRIBUTES) {
        return primary;
    }
    std::wstring fb = GetSaeotUserFallbackErrorLogPath();
    if (!fb.empty() && GetFileAttributesW(fb.c_str()) != INVALID_FILE_ATTRIBUTES) {
        return fb;
    }
    return primary;
}

void OpenErrorLogFileInExplorer() {
    std::wstring primary = GetSaeotErrorLogPath();
    if (GetFileAttributesW(primary.c_str()) != INVALID_FILE_ATTRIBUTES) {
        std::wstring args = L"/select,\"" + primary + L"\"";
        ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
        return;
    }
    std::wstring fb = GetSaeotUserFallbackErrorLogPath();
    if (!fb.empty() && GetFileAttributesW(fb.c_str()) != INVALID_FILE_ATTRIBUTES) {
        std::wstring args = L"/select,\"" + fb + L"\"";
        ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
        return;
    }
    EnsureDiagLogDirectoryAcl();
    ShellExecuteW(nullptr, L"open", GetSaeotDiagLogDir().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void OpenDiagLogsDirectoryInExplorer() {
    std::wstring dir = GetSaeotDiagLogDir();
    if (GetFileAttributesW(dir.c_str()) == INVALID_FILE_ATTRIBUTES) {
        EnsureDiagLogDirectoryAcl();
    }
    ShellExecuteW(nullptr, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

// ============================================================================
// Custom Window 1: Per-Font EBDT Mirror Status Inspector
// ============================================================================
struct EbdtDialogState {
    HWND owner = nullptr;
    HWND hwndList = nullptr;
    HWND hwndDetailLbl = nullptr;
    HWND hwndDetailEdit = nullptr;
    HWND hwndBtnRefresh = nullptr;
    HWND hwndBtnOpenDir = nullptr;
    HWND hwndBtnClose = nullptr;
    HFONT fontNormal = nullptr;
    HFONT fontBold = nullptr;
    HFONT fontSmall = nullptr;
    HFONT fontMono = nullptr;
    UINT dpi = 96;
    bool ebdtActive = false;
    LONG64 hits = 0;
    bool busy = false;
    ULONGLONG lastRefreshTick = 0;

    enum Ctrl : int {
        kList = 3101,
        kDetailLbl = 3102,
        kDetailEdit = 3103,
        kBtnRefresh = 3104,
        kBtnOpenDir = 3105,
        kBtnClose = 3106
    };

    void CreateFonts(UINT newDpi) {
        if (newDpi == 0) newDpi = 96;
        dpi = newDpi;
        if (fontNormal) DeleteObject(fontNormal);
        if (fontBold)   DeleteObject(fontBold);
        if (fontSmall)  DeleteObject(fontSmall);
        if (fontMono)   DeleteObject(fontMono);
        fontNormal = CreateFontW(-ScaleDpi(13, dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        fontBold = CreateFontW(-ScaleDpi(15, dpi), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        fontSmall = CreateFontW(-ScaleDpi(12, dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        fontMono = CreateFontW(-ScaleDpi(12, dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
    }

    ~EbdtDialogState() {
        if (fontNormal) DeleteObject(fontNormal);
        if (fontBold)   DeleteObject(fontBold);
        if (fontSmall)  DeleteObject(fontSmall);
        if (fontMono)   DeleteObject(fontMono);
    }

    void UpdateSelectedDetail() {
        if (!hwndList || !hwndDetailEdit) return;
        int sel = ListView_GetNextItem(hwndList, -1, LVNI_SELECTED);
        if (sel < 0 || static_cast<size_t>(sel) >= g_app.ebdtSummary.fonts.size()) {
            SetWindowTextW(hwndDetailEdit, i18n::Tr("gui.ebdt.detail_empty").c_str());
            return;
        }
        const auto& f = g_app.ebdtSummary.fonts[static_cast<size_t>(sel)];
        const bool koActive = (i18n::GetActiveLanguageCode() == L"ko");
        std::wstring text;
        text += (koActive ? L"원본 폰트: " : L"Original:  ") + f.fullPath + L"\r\n";
        text += (koActive ? L"미러 캐시: " : L"Mirror:    ") + (f.mirrorPath.empty() ? L"-" : f.mirrorPath);
        SetWindowTextW(hwndDetailEdit, text.c_str());
    }

    void PopulateList() {
        if (!hwndList) return;
        const bool engineActive = (QueryVisualState() == kVisualActive);
        ebdtActive = engineActive && (g_app.editingCfg.ignoreEmbeddedBitmaps != 0);
        hits = g_app.shared.IsValid() ? g_app.shared.Get()->totalEbdtMirrorRedirects : 0LL;

        SendMessageW(hwndList, WM_SETREDRAW, FALSE, 0);
        ListView_DeleteAllItems(hwndList);

        for (size_t i = 0; i < g_app.ebdtSummary.fonts.size(); ++i) {
            const auto& f = g_app.ebdtSummary.fonts[i];
            std::wstring stStr = !f.mirrorValid
                ? i18n::Tr("gui.ebdt.st_invalid")
                : (ebdtActive ? i18n::Tr("gui.ebdt.st_active") : i18n::Tr("gui.ebdt.st_standby"));

            LVITEMW item{};
            item.mask = LVIF_TEXT | LVIF_PARAM;
            item.iItem = static_cast<int>(i);
            item.pszText = stStr.data();
            item.lParam = !f.mirrorValid ? 2 : (ebdtActive ? 1 : 0);
            int idx = ListView_InsertItem(hwndList, &item);
            if (idx < 0) continue;

            std::wstring fontName = f.fileName;
            ListView_SetItemText(hwndList, idx, 1, fontName.data());

            wchar_t faceBuf[32]{};
            swprintf_s(faceBuf, L"%u", f.subFaceCount);
            ListView_SetItemText(hwndList, idx, 2, faceBuf);

            std::wstring tblStr;
            if (f.hasEbdt && f.hasEblc) tblStr = L"EBDT + EBLC";
            else if (f.hasEbdt) tblStr = L"EBDT";
            else if (f.hasEblc) tblStr = L"EBLC";
            else tblStr = L"-";
            ListView_SetItemText(hwndList, idx, 3, tblStr.data());

            std::wstring mirrorLeaf = f.mirrorPath;
            size_t sl = mirrorLeaf.find_last_of(L"\\/");
            if (sl != std::wstring::npos) mirrorLeaf = mirrorLeaf.substr(sl + 1);
            if (mirrorLeaf.empty()) mirrorLeaf = L"-";
            ListView_SetItemText(hwndList, idx, 4, mirrorLeaf.data());

            std::wstring verStr = f.mirrorValid ? i18n::Tr("gui.ebdt.ver_ok") : i18n::Tr("gui.ebdt.ver_fail");
            ListView_SetItemText(hwndList, idx, 5, verStr.data());
        }
        SendMessageW(hwndList, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(hwndList, nullptr, TRUE);

        if (!g_app.ebdtSummary.fonts.empty()) {
            ListView_SetItemState(hwndList, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        }
        UpdateSelectedDetail();
    }

    void Layout(HWND hwnd) {
        RECT rc{};
        GetClientRect(hwnd, &rc);
        const int W = rc.right - rc.left;
        const int H = rc.bottom - rc.top;
        const int m = ScaleDpi(16, dpi);
        const int contentW = std::max<int>(ScaleDpi(420, dpi), W - m * 2);

        const int bannerBottom = ScaleDpi(92, dpi);
        const int footerH = ScaleDpi(34, dpi);
        const int detailEditH = ScaleDpi(54, dpi);
        const int detailLblH = ScaleDpi(20, dpi);
        const int gap = ScaleDpi(10, dpi);

        const int btnY = H - m - footerH;
        const int detailEditY = btnY - gap - detailEditH;
        const int detailLblY = detailEditY - detailLblH - ScaleDpi(2, dpi);
        const int listY = bannerBottom + ScaleDpi(10, dpi);
        const int listH = std::max<int>(ScaleDpi(120, dpi), detailLblY - gap - listY);

        if (hwndList) SetWindowPos(hwndList, nullptr, m, listY, contentW, listH, SWP_NOZORDER);
        if (hwndDetailLbl) SetWindowPos(hwndDetailLbl, nullptr, m, detailLblY, contentW, detailLblH, SWP_NOZORDER);
        if (hwndDetailEdit) SetWindowPos(hwndDetailEdit, nullptr, m, detailEditY, contentW, detailEditH, SWP_NOZORDER);

        const int btnW1 = ScaleDpi(122, dpi);
        const int btnW2 = ScaleDpi(136, dpi);
        const int btnWClose = ScaleDpi(96, dpi);
        if (hwndBtnRefresh) SetWindowPos(hwndBtnRefresh, nullptr, m, btnY, btnW1, footerH, SWP_NOZORDER);
        if (hwndBtnOpenDir) SetWindowPos(hwndBtnOpenDir, nullptr, m + btnW1 + ScaleDpi(8, dpi), btnY, btnW2, footerH, SWP_NOZORDER);
        if (hwndBtnClose)   SetWindowPos(hwndBtnClose,   nullptr, W - m - btnWClose, btnY, btnWClose, footerH, SWP_NOZORDER);
    }
};

LRESULT CALLBACK EbdtDialogWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<EbdtDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_CREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            st = reinterpret_cast<EbdtDialogState*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
            st->CreateFonts(GetDpiForWindow(hwnd));
            ApplyWin11DialogChrome(hwnd);

            st->hwndList = CreateWindowExW(
                WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                0, 0, 100, 100, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(EbdtDialogState::kList)), g_app.hInst, nullptr);
            ListView_SetExtendedListViewStyle(st->hwndList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_GRIDLINES);
            SetWindowTheme(st->hwndList, L"Explorer", nullptr);
            SendMessageW(st->hwndList, WM_SETFONT, reinterpret_cast<WPARAM>(st->fontNormal), TRUE);

            struct ColDef { const char* key; int width; int fmt; };
            const ColDef cols[] = {
                { "gui.ebdt.col_status", 86,  LVCFMT_LEFT },
                { "gui.ebdt.col_font",   142, LVCFMT_LEFT },
                { "gui.ebdt.col_faces",  58,  LVCFMT_RIGHT },
                { "gui.ebdt.col_tables", 104, LVCFMT_LEFT },
                { "gui.ebdt.col_mirror", 220, LVCFMT_LEFT },
                { "gui.ebdt.col_verify", 150, LVCFMT_LEFT }
            };
            for (int i = 0; i < 6; ++i) {
                std::wstring hdr = i18n::Tr(cols[i].key);
                LVCOLUMNW col{};
                col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
                col.fmt = cols[i].fmt;
                col.cx = ScaleDpi(cols[i].width, st->dpi);
                col.pszText = hdr.data();
                ListView_InsertColumn(st->hwndList, i, &col);
            }

            st->hwndDetailLbl = CreateWindowW(L"STATIC", i18n::Tr("gui.ebdt.detail_hdr").c_str(),
                WS_CHILD | WS_VISIBLE, 0, 0, 100, 20, hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(EbdtDialogState::kDetailLbl)), g_app.hInst, nullptr);
            SendMessageW(st->hwndDetailLbl, WM_SETFONT, reinterpret_cast<WPARAM>(st->fontSmall), TRUE);

            st->hwndDetailEdit = CreateWindowExW(
                WS_EX_CLIENTEDGE, L"EDIT", L"",
                WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | ES_AUTOHSCROLL,
                0, 0, 100, 50, hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(EbdtDialogState::kDetailEdit)), g_app.hInst, nullptr);
            SendMessageW(st->hwndDetailEdit, WM_SETFONT, reinterpret_cast<WPARAM>(st->fontMono), TRUE);
            SendMessageW(st->hwndDetailEdit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(ScaleDpi(8, st->dpi), ScaleDpi(8, st->dpi)));

            st->hwndBtnRefresh = CreateWindowW(L"BUTTON", i18n::Tr("gui.ebdt.btn_refresh").c_str(),
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 100, 30, hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(EbdtDialogState::kBtnRefresh)), g_app.hInst, nullptr);
            st->hwndBtnOpenDir = CreateWindowW(L"BUTTON", i18n::Tr("gui.ebdt.btn_open_dir").c_str(),
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 100, 30, hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(EbdtDialogState::kBtnOpenDir)), g_app.hInst, nullptr);
            st->hwndBtnClose = CreateWindowW(L"BUTTON", i18n::Tr("gui.ebdt.btn_close").c_str(),
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 0, 0, 100, 30, hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(EbdtDialogState::kBtnClose)), g_app.hInst, nullptr);

            SendMessageW(st->hwndBtnRefresh, WM_SETFONT, reinterpret_cast<WPARAM>(st->fontNormal), TRUE);
            SendMessageW(st->hwndBtnOpenDir, WM_SETFONT, reinterpret_cast<WPARAM>(st->fontNormal), TRUE);
            SendMessageW(st->hwndBtnClose,   WM_SETFONT, reinterpret_cast<WPARAM>(st->fontNormal), TRUE);

            st->PopulateList();
            st->Layout(hwnd);
            ApplyThemeToWindowAndChildren(hwnd, g_app.uiDarkMode);
            return 0;
        }
        case WM_ERASEBKGND:
            return EraseWindowWithThemeBg(hwnd, reinterpret_cast<HDC>(wParam)) ? 1 : 0;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX: {
            LRESULT res = 0;
            if (HandleThemedControlColor(msg, wParam, lParam, res)) return res;
            break;
        }
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            UINT dpi = st ? st->dpi : GetDpiForWindow(hwnd);
            mmi->ptMinTrackSize.x = ScaleDpi(680, dpi);
            mmi->ptMinTrackSize.y = ScaleDpi(420, dpi);
            return 0;
        }
        case WM_SIZE:
            if (st) {
                st->Layout(hwnd);
                InvalidateRect(hwnd, nullptr, TRUE);
            }
            return 0;
        case WM_NOTIFY: {
            auto* hdr = reinterpret_cast<NMHDR*>(lParam);
            if (st && hdr && hdr->idFrom == EbdtDialogState::kList) {
                if (hdr->code == LVN_ITEMCHANGED) {
                    auto* nmlv = reinterpret_cast<NMLISTVIEW*>(lParam);
                    if ((nmlv->uNewState & LVIS_SELECTED) != 0) {
                        st->UpdateSelectedDetail();
                    }
                } else if (hdr->code == NM_CUSTOMDRAW) {
                    auto* cd = reinterpret_cast<NMLVCUSTOMDRAW*>(lParam);
                    if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
                    if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) return CDRF_NOTIFYSUBITEMDRAW;
                    if (cd->nmcd.dwDrawStage == (CDDS_ITEMPREPAINT | CDDS_SUBITEM)) {
                        const bool odd = (cd->nmcd.dwItemSpec % 2) == 1;
                        UiPalette pal = GetActiveUiPalette(g_app.uiDarkMode);
                        cd->clrTextBk = odd ? pal.listAltBg : pal.listBg;
                        if (cd->iSubItem == 0) {
                            LPARAM tag = cd->nmcd.lItemlParam;
                            if (tag == 1)      cd->clrText = g_app.uiDarkMode ? RGB(52, 211, 153)  : RGB(5, 150, 105);
                            else if (tag == 2) cd->clrText = g_app.uiDarkMode ? RGB(251, 191, 36)  : RGB(217, 119, 6);
                            else               cd->clrText = pal.mutedText;
                        } else if (cd->iSubItem == 5) {
                            LPARAM tag = cd->nmcd.lItemlParam;
                            cd->clrText = (tag == 2)
                                ? (g_app.uiDarkMode ? RGB(251, 191, 36) : RGB(180, 83, 9))
                                : pal.subText;
                        } else {
                            cd->clrText = pal.text;
                        }
                        return CDRF_NEWFONT;
                    }
                }
            }
            break;
        }
        case WM_COMMAND: {
            if (!st) break;
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            if (code != BN_CLICKED && id != IDCANCEL) break;
            if (id == EbdtDialogState::kBtnClose || id == IDCANCEL) {
                if (!st->busy) DestroyWindow(hwnd);
                return 0;
            }
            if (id == EbdtDialogState::kBtnRefresh) {
                const ULONGLONG now = GetTickCount64();
                if (st->busy || (st->lastRefreshTick != 0 && (now - st->lastRefreshTick) < 600ULL)) {
                    DrainQueuedButtonClicks(hwnd);
                    return 0;
                }
                st->busy = true;
                if (st->hwndBtnRefresh) EnableWindow(st->hwndBtnRefresh, FALSE);
                if (st->hwndBtnClose)   EnableWindow(st->hwndBtnClose, FALSE);
                HCURSOR prevCur = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
                {
                    ScopedNamedMutex ctrlLock(kMutexControlName, 5000);
                    RefreshEbdtMirrorStatus(true, /*forceRebuild=*/true);
                    BroadcastSystemFontRefresh();
                }
                st->PopulateList();
                InvalidateRect(hwnd, nullptr, TRUE);
                if (st->owner && IsWindow(st->owner)) {
                    InvalidateRect(st->owner, nullptr, FALSE);
                }
                DrainQueuedButtonClicks(hwnd);
                if (st->hwndBtnRefresh) EnableWindow(st->hwndBtnRefresh, TRUE);
                if (st->hwndBtnClose)   EnableWindow(st->hwndBtnClose, TRUE);
                DrainQueuedButtonClicks(hwnd);
                SetCursor(prevCur ? prevCur : LoadCursorW(nullptr, IDC_ARROW));
                st->lastRefreshTick = GetTickCount64();
                st->busy = false;
                return 0;
            }
            if (id == EbdtDialogState::kBtnOpenDir) {
                std::wstring cacheDir = GetSaeotDataDir() + L"\\ebdt_cache";
                CreateDirectoryW(cacheDir.c_str(), nullptr);
                ShellExecuteW(nullptr, L"open", cacheDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                return 0;
            }
            break;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            if (st) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                const UINT dpi = st->dpi;
                const int m = ScaleDpi(16, dpi);
                const int contentW = std::max<int>(ScaleDpi(420, dpi), (rc.right - rc.left) - m * 2);

                const size_t total = g_app.ebdtSummary.totalFonts;
                const size_t valid = g_app.ebdtSummary.validCount;
                UiPalette pal = GetActiveUiPalette(g_app.uiDarkMode);
                CardTone tone = CardTone::Slate;
                std::wstring headline;
                if (total == 0) {
                    headline = i18n::Tr("gui.ebdt.ind_empty");
                } else if (valid < total) {
                    tone = CardTone::Amber;
                    headline = i18n::Tr("gui.ebdt.dlg_hdr_warn");
                } else if (st->ebdtActive) {
                    tone = CardTone::Emerald;
                    headline = i18n::Tr("gui.ebdt.dlg_hdr_active");
                } else {
                    headline = i18n::Tr("gui.ebdt.dlg_hdr_standby");
                }
                SemanticCardColors card = GetSemanticCardColors(tone, g_app.uiDarkMode);
                COLORREF bg = card.bg, bd = card.border, dot = card.dot, titleCol = card.title;

                const int top = ScaleDpi(14, dpi);
                const int h = ScaleDpi(74, dpi);
                HBRUSH br = CreateSolidBrush(bg);
                HPEN pn = CreatePen(PS_SOLID, 1, bd);
                HGDIOBJ oldBr = SelectObject(hdc, br);
                HGDIOBJ oldPn = SelectObject(hdc, pn);
                RoundRect(hdc, m, top, m + contentW, top + h, ScaleDpi(10, dpi), ScaleDpi(10, dpi));
                SelectObject(hdc, oldBr); SelectObject(hdc, oldPn);
                DeleteObject(br); DeleteObject(pn);

                HBRUSH dBr = CreateSolidBrush(dot);
                HPEN dPn = CreatePen(PS_SOLID, 1, dot);
                oldBr = SelectObject(hdc, dBr); oldPn = SelectObject(hdc, dPn);
                Ellipse(hdc, m + ScaleDpi(15, dpi), top + ScaleDpi(14, dpi), m + ScaleDpi(27, dpi), top + ScaleDpi(26, dpi));
                SelectObject(hdc, oldBr); SelectObject(hdc, oldPn);
                DeleteObject(dBr); DeleteObject(dPn);

                SetBkMode(hdc, TRANSPARENT);
                HGDIOBJ oldFont = SelectObject(hdc, st->fontBold);
                SetTextColor(hdc, titleCol);
                RECT rHead{ m + ScaleDpi(36, dpi), top + ScaleDpi(8, dpi), m + contentW - ScaleDpi(12, dpi), top + ScaleDpi(30, dpi) };
                DrawTextW(hdc, headline.c_str(), -1, &rHead, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

                SelectObject(hdc, st->fontNormal);
                SetTextColor(hdc, pal.subText);
                std::wstring meta = i18n::TrFmt("gui.ebdt.dlg_meta", total, valid, total, st->hits);
                RECT rMeta{ m + ScaleDpi(36, dpi), top + ScaleDpi(31, dpi), m + contentW - ScaleDpi(12, dpi), top + ScaleDpi(50, dpi) };
                DrawTextW(hdc, meta.c_str(), -1, &rMeta, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

                SelectObject(hdc, st->fontSmall);
                SetTextColor(hdc, pal.mutedText);
                std::wstring note = i18n::Tr("gui.ebdt.dlg_subnote");
                RECT rNote{ m + ScaleDpi(36, dpi), top + ScaleDpi(51, dpi), m + contentW - ScaleDpi(12, dpi), top + ScaleDpi(68, dpi) };
                DrawTextW(hdc, note.c_str(), -1, &rNote, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

                SelectObject(hdc, oldFont);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ShowEbdtMirrorStatusDialog(HWND owner) {
    if (FocusExistingModalDialogIfOpen()) return;
    RefreshEbdtMirrorStatus(true);
    if (owner && IsWindow(owner)) {
        InvalidateRect(owner, nullptr, FALSE);
    }

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = EbdtDialogWndProc;
    wc.hInstance     = g_app.hInst;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = L"SaeotEbdtMirrorDialogClass";
    RegisterClassExW(&wc);

    EbdtDialogState state{};
    state.owner = owner;
    UINT dpi = (owner && IsWindow(owner)) ? GetDpiForWindow(owner) : GetDpiForSystem();
    HWND hwndDlg = CreateWindowExW(
        0, wc.lpszClassName, i18n::Tr("gui.ebdt.dlg_title").c_str(),
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, ScaleDpi(820, dpi), ScaleDpi(540, dpi),
        owner, nullptr, g_app.hInst, &state);
    if (!hwndDlg) return;

    CenterDialogOnOwner(hwndDlg, owner);
    RunModalOwnedWindow(hwndDlg, owner);
}

bool RefreshDiagFailureStatus(bool notifyBalloonIfNew) {
    LONG curEpoch = 0;
    size_t sharedTotal = 0;
    std::wstring sharedProc;
    std::wstring sharedEvent;
    if (g_app.shared.IsValid()) {
        auto* s = g_app.shared.Get();
        curEpoch = s->diagAlertEpoch;
        if (s->totalDiagFailures > 0) {
            sharedTotal = static_cast<size_t>(s->totalDiagFailures);
        }
        sharedProc = s->lastDiagProcess;
        sharedEvent = s->lastDiagEvent;
    }

    const uint64_t curSig = GetDiagLogsChangeSignature();
    if (g_app.diagStatusLoaded &&
        curEpoch == g_app.lastObservedDiagEpoch &&
        curSig == g_app.lastObservedDiagLogSig) {
        return false;
    }

    const size_t prevTotal = g_app.diagFailureCount;
    const LONG prevEpoch = g_app.lastObservedDiagEpoch;
    const bool wasLoaded = g_app.diagStatusLoaded;

    std::vector<DiagFailureRecord> latest;
    size_t diskTotal = 0;
    ReadRecentDiagFailures(12, latest, &diskTotal);

    const size_t effectiveTotal = std::max(diskTotal, sharedTotal);
    std::wstring procName;
    std::wstring eventName;
    if (!latest.empty()) {
        procName = latest.front().proc;
        eventName = latest.front().event;
    } else if (!sharedProc.empty()) {
        procName = sharedProc;
        eventName = sharedEvent;
    }

    g_app.recentDiagFailures = std::move(latest);
    g_app.diagFailureCount = effectiveTotal;
    g_app.lastDiagProc = procName;
    g_app.lastDiagEvent = eventName;
    g_app.lastObservedDiagEpoch = curEpoch;
    g_app.lastObservedDiagLogSig = curSig;
    g_app.diagStatusLoaded = true;

    const bool hasNewFailure = wasLoaded &&
        (effectiveTotal > prevTotal || curEpoch > prevEpoch) &&
        effectiveTotal > 0;
    if (notifyBalloonIfNew && hasNewFailure) {
        const std::wstring dispProc = procName.empty() ? L"unknown" : procName;
        const std::wstring dispEvent = eventName.empty() ? L"render_failure" : eventName;
        ShowTrayBalloon(
            i18n::Tr("balloon.diag.title"),
            i18n::TrFmt("balloon.diag.msg", dispProc.c_str(), dispEvent.c_str()),
            NIIF_WARNING);
    }
    return true;
}

// ============================================================================
// Custom Window 2: Compatibility & Error Diagnostic Log Inspector
// ============================================================================
struct DiagDialogState {
    HWND owner = nullptr;
    HWND hwndList = nullptr;
    HWND hwndDetailLbl = nullptr;
    HWND hwndDetailEdit = nullptr;
    HWND hwndBtnOpenErr = nullptr;
    HWND hwndBtnOpenDir = nullptr;
    HWND hwndBtnCopy = nullptr;
    HWND hwndBtnRefresh = nullptr;
    HWND hwndBtnClear = nullptr;
    HWND hwndBtnClose = nullptr;
    HFONT fontNormal = nullptr;
    HFONT fontBold = nullptr;
    HFONT fontSmall = nullptr;
    UINT dpi = 96;
    bool korean = true;
    bool busy = false;
    ULONGLONG lastOpTick = 0;
    size_t totalFailures = 0;
    std::wstring errLogPath;
    std::vector<DiagFailureRecord> records;
    std::vector<DiagUserExplanation> explanations;
    std::wstring currentDetailText;

    enum Ctrl : int {
        kList = 3201,
        kDetailLbl = 3202,
        kDetailEdit = 3203,
        kBtnOpenErr = 3204,
        kBtnOpenDir = 3205,
        kBtnCopy = 3206,
        kBtnRefresh = 3207,
        kBtnClear = 3208,
        kBtnClose = 3209
    };
    static constexpr UINT_PTR kCopyFlashTimerId = 91;

    void CreateFonts(UINT newDpi) {
        if (newDpi == 0) newDpi = 96;
        dpi = newDpi;
        if (fontNormal) DeleteObject(fontNormal);
        if (fontBold)   DeleteObject(fontBold);
        if (fontSmall)  DeleteObject(fontSmall);
        fontNormal = CreateFontW(-ScaleDpi(13, dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        fontBold = CreateFontW(-ScaleDpi(15, dpi), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        fontSmall = CreateFontW(-ScaleDpi(12, dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    }

    ~DiagDialogState() {
        if (fontNormal) DeleteObject(fontNormal);
        if (fontBold)   DeleteObject(fontBold);
        if (fontSmall)  DeleteObject(fontSmall);
    }

    std::wstring FormatShortTime(const std::wstring& isoTs) const {
        // "2026-12-12T18:19:53.123" -> "12-12 18:19:53"
        if (isoTs.size() >= 19) {
            return isoTs.substr(5, 5) + L" " + isoTs.substr(11, 8);
        }
        return isoTs.empty() ? L"-" : isoTs;
    }

    std::wstring BuildInspectorText(size_t idx) const {
        if (idx >= records.size() || idx >= explanations.size()) {
            return i18n::Tr("gui.diag.detail_empty");
        }
        const auto& r = records[idx];
        const auto& ex = explanations[idx];

        std::wstring s;
        s.reserve(1024);
        s += i18n::Tr("gui.diag.sec_cause") + L"\r\n";
        s += ex.causeExplain + L"\r\n\r\n";

        s += i18n::Tr("gui.diag.sec_code") + L"\r\n";
        s += ex.codeExplain + L"\r\n\r\n";

        s += i18n::Tr("gui.diag.sec_action") + L"\r\n";
        s += ex.actionHint + L"\r\n\r\n";

        s += i18n::Tr("gui.diag.sec_tech") + L"\r\n";
        wchar_t procLine[320]{};
        swprintf_s(procLine,
            korean ? L"• 프로세스: %s (PID %lu, %s)  |  시각: %s\r\n"
                   : L"• Process:  %s (PID %lu, %s)  |  Time: %s\r\n",
            r.proc.empty() ? L"unknown" : r.proc.c_str(), r.pid,
            r.arch.empty() ? L"?" : r.arch.c_str(),
            r.ts.empty() ? L"-" : r.ts.c_str());
        s += procLine;
        if (!r.path.empty()) {
            s += (korean ? L"• 실행 경로: " : L"• Path:     ") + r.path + L"\r\n";
        }
        s += (korean ? L"• 이벤트/위치: " : L"• Event/Site: ") + r.category + L" / " + r.event;
        if (!r.site.empty()) s += L" (" + r.site + L")";
        s += L"\r\n";
        if (!r.detail.empty()) {
            s += (korean ? L"• 원본 메시지: " : L"• Raw Detail: ") + r.detail + L"\r\n";
        }
        s += (korean ? L"• 오류 로그: " : L"• Error Log:  ") + errLogPath;
        return s;
    }

    void UpdateSelectedDetail() {
        if (!hwndList || !hwndDetailEdit) return;
        int sel = ListView_GetNextItem(hwndList, -1, LVNI_SELECTED);
        if (sel < 0 || static_cast<size_t>(sel) >= records.size()) {
            currentDetailText = i18n::Tr("gui.diag.detail_empty");
        } else {
            currentDetailText = BuildInspectorText(static_cast<size_t>(sel));
        }
        SetWindowTextW(hwndDetailEdit, currentDetailText.c_str());
        if (hwndBtnCopy) {
            EnableWindow(hwndBtnCopy, (sel >= 0 && static_cast<size_t>(sel) < records.size()) ? TRUE : FALSE);
        }
    }

    void ReloadData() {
        korean = (i18n::GetActiveLanguageCode() == L"ko");
        errLogPath = ResolveActiveErrorLogPath();
        records.clear();
        explanations.clear();
        totalFailures = 0;
        ReadRecentDiagFailures(100, records, &totalFailures);
        if (g_app.shared.IsValid() && g_app.shared.Get()->totalDiagFailures > 0) {
            size_t shTot = static_cast<size_t>(g_app.shared.Get()->totalDiagFailures);
            if (shTot > totalFailures) totalFailures = shTot;
        }

        explanations.reserve(records.size());
        for (const auto& r : records) {
            explanations.push_back(ExplainDiagFailureForUser(r, korean));
        }

        if (!hwndList) return;
        SendMessageW(hwndList, WM_SETREDRAW, FALSE, 0);
        ListView_DeleteAllItems(hwndList);

        for (size_t i = 0; i < records.size(); ++i) {
            const auto& r = records[i];
            const auto& ex = explanations[i];
            std::wstring shortTs = FormatShortTime(r.ts);

            LPARAM sevTag = 0; // 0=WARN, 1=ERROR, 2=FAULT
            if (r.level == L"FAULT") sevTag = 2;
            else if (r.level == L"ERROR") sevTag = 1;

            LVITEMW item{};
            item.mask = LVIF_TEXT | LVIF_PARAM;
            item.iItem = static_cast<int>(i);
            item.pszText = shortTs.data();
            item.lParam = sevTag;
            int idx = ListView_InsertItem(hwndList, &item);
            if (idx < 0) continue;

            std::wstring lvl = r.level;
            ListView_SetItemText(hwndList, idx, 1, lvl.data());

            wchar_t procBuf[160]{};
            swprintf_s(procBuf, L"%s (%lu)", r.proc.empty() ? L"?" : r.proc.c_str(), r.pid);
            ListView_SetItemText(hwndList, idx, 2, procBuf);

            std::wstring stageEvt = r.category + L" / " + r.event;
            ListView_SetItemText(hwndList, idx, 3, stageEvt.data());

            std::wstring codeLbl = ex.codeLabel;
            ListView_SetItemText(hwndList, idx, 4, codeLbl.data());

            std::wstring sum = ex.summary;
            ListView_SetItemText(hwndList, idx, 5, sum.data());
        }

        SendMessageW(hwndList, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(hwndList, nullptr, TRUE);

        if (!records.empty()) {
            ListView_SetItemState(hwndList, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        }
        UpdateSelectedDetail();
    }

    void Layout(HWND hwnd) {
        RECT rc{};
        GetClientRect(hwnd, &rc);
        const int W = rc.right - rc.left;
        const int H = rc.bottom - rc.top;
        const int m = ScaleDpi(16, dpi);
        const int contentW = std::max<int>(ScaleDpi(500, dpi), W - m * 2);

        const int bannerBottom = ScaleDpi(80, dpi);
        const int footerH = ScaleDpi(34, dpi);
        const int detailLblH = ScaleDpi(20, dpi);
        const int gap = ScaleDpi(10, dpi);

        const int btnY = H - m - footerH;
        const int bodyTop = bannerBottom + ScaleDpi(10, dpi);
        const int bodyH = std::max<int>(ScaleDpi(240, dpi), btnY - gap - bodyTop);
        const int listH = std::max<int>(ScaleDpi(120, dpi), (bodyH - detailLblH - gap) * 46 / 100);
        const int detailLblY = bodyTop + listH + gap;
        const int detailEditY = detailLblY + detailLblH + ScaleDpi(2, dpi);
        const int detailEditH = std::max<int>(ScaleDpi(110, dpi), btnY - gap - detailEditY);

        if (hwndList)       SetWindowPos(hwndList,       nullptr, m, bodyTop, contentW, listH, SWP_NOZORDER);
        if (hwndDetailLbl)  SetWindowPos(hwndDetailLbl,  nullptr, m, detailLblY, contentW, detailLblH, SWP_NOZORDER);
        if (hwndDetailEdit) SetWindowPos(hwndDetailEdit, nullptr, m, detailEditY, contentW, detailEditH, SWP_NOZORDER);

        int x = m;
        const int sp = ScaleDpi(8, dpi);
        auto placeBtn = [&](HWND h, int wPx) {
            if (!h) return;
            int w = ScaleDpi(wPx, dpi);
            SetWindowPos(h, nullptr, x, btnY, w, footerH, SWP_NOZORDER);
            x += w + sp;
        };
        placeBtn(hwndBtnOpenErr, 134);
        placeBtn(hwndBtnOpenDir, 118);
        placeBtn(hwndBtnCopy,    118);
        placeBtn(hwndBtnRefresh,  92);
        placeBtn(hwndBtnClear,   104);

        const int closeW = ScaleDpi(92, dpi);
        if (hwndBtnClose) SetWindowPos(hwndBtnClose, nullptr, W - m - closeW, btnY, closeW, footerH, SWP_NOZORDER);
    }
};

LRESULT CALLBACK DiagDialogWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<DiagDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_CREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            st = reinterpret_cast<DiagDialogState*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
            st->CreateFonts(GetDpiForWindow(hwnd));
            ApplyWin11DialogChrome(hwnd);

            st->hwndList = CreateWindowExW(
                WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                0, 0, 100, 100, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(DiagDialogState::kList)), g_app.hInst, nullptr);
            ListView_SetExtendedListViewStyle(st->hwndList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_GRIDLINES);
            SetWindowTheme(st->hwndList, L"Explorer", nullptr);
            SendMessageW(st->hwndList, WM_SETFONT, reinterpret_cast<WPARAM>(st->fontNormal), TRUE);

            struct ColDef { const char* key; int width; };
            const ColDef cols[] = {
                { "gui.diag.col_time",    114 },
                { "gui.diag.col_level",    62 },
                { "gui.diag.col_proc",    152 },
                { "gui.diag.col_event",   174 },
                { "gui.diag.col_code",    156 },
                { "gui.diag.col_summary", 216 }
            };
            for (int i = 0; i < 6; ++i) {
                std::wstring hdr = i18n::Tr(cols[i].key);
                LVCOLUMNW col{};
                col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
                col.fmt = LVCFMT_LEFT;
                col.cx = ScaleDpi(cols[i].width, st->dpi);
                col.pszText = hdr.data();
                ListView_InsertColumn(st->hwndList, i, &col);
            }

            st->hwndDetailLbl = CreateWindowW(L"STATIC", i18n::Tr("gui.diag.detail_hdr").c_str(),
                WS_CHILD | WS_VISIBLE, 0, 0, 100, 20, hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(DiagDialogState::kDetailLbl)), g_app.hInst, nullptr);
            SendMessageW(st->hwndDetailLbl, WM_SETFONT, reinterpret_cast<WPARAM>(st->fontSmall), TRUE);

            st->hwndDetailEdit = CreateWindowExW(
                WS_EX_CLIENTEDGE, L"EDIT", L"",
                WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
                0, 0, 100, 100, hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(DiagDialogState::kDetailEdit)), g_app.hInst, nullptr);
            SendMessageW(st->hwndDetailEdit, WM_SETFONT, reinterpret_cast<WPARAM>(st->fontNormal), TRUE);
            SendMessageW(st->hwndDetailEdit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(ScaleDpi(10, st->dpi), ScaleDpi(10, st->dpi)));

            auto mkBtn = [&](int id, const char* key, DWORD style) -> HWND {
                HWND b = CreateWindowW(L"BUTTON", i18n::Tr(key).c_str(),
                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, 0, 0, 100, 30, hwnd,
                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g_app.hInst, nullptr);
                SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(st->fontNormal), TRUE);
                return b;
            };
            st->hwndBtnOpenErr = mkBtn(DiagDialogState::kBtnOpenErr, "gui.diag.btn_open_err", BS_PUSHBUTTON);
            st->hwndBtnOpenDir = mkBtn(DiagDialogState::kBtnOpenDir, "gui.diag.btn_open_dir", BS_PUSHBUTTON);
            st->hwndBtnCopy    = mkBtn(DiagDialogState::kBtnCopy,    "gui.diag.btn_copy",     BS_PUSHBUTTON);
            st->hwndBtnRefresh = mkBtn(DiagDialogState::kBtnRefresh, "gui.diag.btn_refresh",  BS_PUSHBUTTON);
            st->hwndBtnClear   = mkBtn(DiagDialogState::kBtnClear,   "gui.diag.btn_clear",    BS_PUSHBUTTON);
            st->hwndBtnClose   = mkBtn(DiagDialogState::kBtnClose,   "gui.diag.btn_close",    BS_DEFPUSHBUTTON);

            st->ReloadData();
            st->Layout(hwnd);
            ApplyThemeToWindowAndChildren(hwnd, g_app.uiDarkMode);
            return 0;
        }
        case WM_ERASEBKGND:
            return EraseWindowWithThemeBg(hwnd, reinterpret_cast<HDC>(wParam)) ? 1 : 0;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX: {
            LRESULT res = 0;
            if (HandleThemedControlColor(msg, wParam, lParam, res)) return res;
            break;
        }
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            UINT dpi = st ? st->dpi : GetDpiForWindow(hwnd);
            mmi->ptMinTrackSize.x = ScaleDpi(760, dpi);
            mmi->ptMinTrackSize.y = ScaleDpi(500, dpi);
            return 0;
        }
        case WM_SIZE:
            if (st) {
                st->Layout(hwnd);
                InvalidateRect(hwnd, nullptr, TRUE);
            }
            return 0;
        case WM_TIMER:
            if (st && wParam == DiagDialogState::kCopyFlashTimerId) {
                KillTimer(hwnd, DiagDialogState::kCopyFlashTimerId);
                if (st->hwndBtnCopy) {
                    SetWindowTextW(st->hwndBtnCopy, i18n::Tr("gui.diag.btn_copy").c_str());
                }
                return 0;
            }
            break;
        case WM_NOTIFY: {
            auto* hdr = reinterpret_cast<NMHDR*>(lParam);
            if (st && hdr && hdr->idFrom == DiagDialogState::kList) {
                if (hdr->code == LVN_ITEMCHANGED) {
                    auto* nmlv = reinterpret_cast<NMLISTVIEW*>(lParam);
                    if ((nmlv->uNewState & LVIS_SELECTED) != 0) {
                        st->UpdateSelectedDetail();
                    }
                } else if (hdr->code == NM_CUSTOMDRAW) {
                    auto* cd = reinterpret_cast<NMLVCUSTOMDRAW*>(lParam);
                    if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
                    if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) return CDRF_NOTIFYSUBITEMDRAW;
                    if (cd->nmcd.dwDrawStage == (CDDS_ITEMPREPAINT | CDDS_SUBITEM)) {
                        const bool odd = (cd->nmcd.dwItemSpec % 2) == 1;
                        UiPalette pal = GetActiveUiPalette(g_app.uiDarkMode);
                        cd->clrTextBk = odd ? pal.listAltBg : pal.listBg;
                        if (cd->iSubItem == 1) {
                            LPARAM sev = cd->nmcd.lItemlParam;
                            if (sev == 2)      cd->clrText = g_app.uiDarkMode ? RGB(252, 165, 165) : RGB(153, 27, 27);  // FAULT
                            else if (sev == 1) cd->clrText = g_app.uiDarkMode ? RGB(248, 113, 113) : RGB(220, 38, 38);  // ERROR
                            else               cd->clrText = g_app.uiDarkMode ? RGB(251, 191, 36)  : RGB(180, 83, 9);   // WARN
                        } else if (cd->iSubItem == 4) {
                            cd->clrText = g_app.uiDarkMode ? RGB(147, 197, 253) : RGB(30, 58, 138);
                        } else {
                            cd->clrText = pal.text;
                        }
                        return CDRF_NEWFONT;
                    }
                }
            }
            break;
        }
        case WM_COMMAND: {
            if (!st) break;
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            if (code != BN_CLICKED && id != IDCANCEL) break;
            if (id == DiagDialogState::kBtnClose || id == IDCANCEL) {
                if (!st->busy) DestroyWindow(hwnd);
                return 0;
            }
            if (id == DiagDialogState::kBtnOpenErr) {
                OpenErrorLogFileInExplorer();
                return 0;
            }
            if (id == DiagDialogState::kBtnOpenDir) {
                OpenDiagLogsDirectoryInExplorer();
                return 0;
            }
            if (id == DiagDialogState::kBtnCopy) {
                if (CopyWideTextToClipboard(hwnd, st->currentDetailText)) {
                    SetWindowTextW(st->hwndBtnCopy, i18n::Tr("gui.diag.btn_copied").c_str());
                    SetTimer(hwnd, DiagDialogState::kCopyFlashTimerId, 1600, nullptr);
                }
                return 0;
            }
            if (id == DiagDialogState::kBtnRefresh) {
                const ULONGLONG now = GetTickCount64();
                if (st->busy || (st->lastOpTick != 0 && (now - st->lastOpTick) < 350ULL)) {
                    DrainQueuedButtonClicks(hwnd);
                    return 0;
                }
                st->busy = true;
                g_app.diagStatusLoaded = false;
                RefreshDiagFailureStatus(false);
                st->ReloadData();
                InvalidateRect(hwnd, nullptr, TRUE);
                DrainQueuedButtonClicks(hwnd);
                st->lastOpTick = GetTickCount64();
                st->busy = false;
                return 0;
            }
            if (id == DiagDialogState::kBtnClear) {
                const ULONGLONG now = GetTickCount64();
                if (st->busy || (st->lastOpTick != 0 && (now - st->lastOpTick) < 350ULL)) {
                    DrainQueuedButtonClicks(hwnd);
                    return 0;
                }
                st->busy = true;
                if (st->hwndBtnClear)   EnableWindow(st->hwndBtnClear, FALSE);
                if (st->hwndBtnRefresh) EnableWindow(st->hwndBtnRefresh, FALSE);
                {
                    ScopedNamedMutex ctrlLock(kMutexControlName, 5000);
                    ClearDiagLogs();
                    if (g_app.shared.IsValid() && !g_app.shared.IsReadOnly()) {
                        auto* s = g_app.shared.Get();
                        InterlockedExchange64(&s->totalDiagFailures, 0);
                        InterlockedExchange(&s->diagAlertEpoch, 0);
                        InterlockedExchange(&s->diagAckEpoch, 0);
                        s->lastDiagProcess[0] = L'\0';
                        s->lastDiagEvent[0] = L'\0';
                        s->lastDiagSummary[0] = L'\0';
                    }
                }
                g_app.diagStatusLoaded = false;
                RefreshDiagFailureStatus(false);
                st->ReloadData();
                InvalidateRect(hwnd, nullptr, TRUE);
                if (st->owner && IsWindow(st->owner)) {
                    InvalidateRect(st->owner, nullptr, FALSE);
                }
                DrainQueuedButtonClicks(hwnd);
                if (st->hwndBtnClear)   EnableWindow(st->hwndBtnClear, TRUE);
                if (st->hwndBtnRefresh) EnableWindow(st->hwndBtnRefresh, TRUE);
                DrainQueuedButtonClicks(hwnd);
                st->lastOpTick = GetTickCount64();
                st->busy = false;
                return 0;
            }
            break;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            if (st) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                const UINT dpi = st->dpi;
                const int m = ScaleDpi(16, dpi);
                const int contentW = std::max<int>(ScaleDpi(500, dpi), (rc.right - rc.left) - m * 2);

                const bool hasErr = (st->totalFailures > 0 || !st->records.empty());
                UiPalette pal = GetActiveUiPalette(g_app.uiDarkMode);
                SemanticCardColors card = GetSemanticCardColors(hasErr ? CardTone::Red : CardTone::Emerald, g_app.uiDarkMode);
                COLORREF bg       = card.bg;
                COLORREF bd       = card.border;
                COLORREF dot      = card.dot;
                COLORREF titleCol = card.title;

                std::wstring headline = hasErr
                    ? i18n::TrFmt("gui.diag.dlg_banner_alert", st->totalFailures, st->records.size())
                    : i18n::Tr("gui.diag.dlg_banner_ok");
                std::wstring sub = hasErr
                    ? i18n::TrFmt("gui.diag.dlg_sub_alert", st->errLogPath.c_str())
                    : i18n::TrFmt("gui.diag.dlg_sub_ok", st->errLogPath.c_str());

                const int top = ScaleDpi(14, dpi);
                const int h = ScaleDpi(60, dpi);
                HBRUSH br = CreateSolidBrush(bg);
                HPEN pn = CreatePen(PS_SOLID, 1, bd);
                HGDIOBJ oldBr = SelectObject(hdc, br);
                HGDIOBJ oldPn = SelectObject(hdc, pn);
                RoundRect(hdc, m, top, m + contentW, top + h, ScaleDpi(10, dpi), ScaleDpi(10, dpi));
                SelectObject(hdc, oldBr); SelectObject(hdc, oldPn);
                DeleteObject(br); DeleteObject(pn);

                HBRUSH dBr = CreateSolidBrush(dot);
                HPEN dPn = CreatePen(PS_SOLID, 1, dot);
                oldBr = SelectObject(hdc, dBr); oldPn = SelectObject(hdc, dPn);
                Ellipse(hdc, m + ScaleDpi(15, dpi), top + ScaleDpi(14, dpi), m + ScaleDpi(27, dpi), top + ScaleDpi(26, dpi));
                SelectObject(hdc, oldBr); SelectObject(hdc, oldPn);
                DeleteObject(dBr); DeleteObject(dPn);

                SetBkMode(hdc, TRANSPARENT);
                HGDIOBJ oldFont = SelectObject(hdc, st->fontBold);
                SetTextColor(hdc, titleCol);
                RECT rHead{ m + ScaleDpi(36, dpi), top + ScaleDpi(8, dpi), m + contentW - ScaleDpi(12, dpi), top + ScaleDpi(31, dpi) };
                DrawTextW(hdc, headline.c_str(), -1, &rHead, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

                SelectObject(hdc, st->fontSmall);
                SetTextColor(hdc, pal.subText);
                RECT rSub{ m + ScaleDpi(36, dpi), top + ScaleDpi(33, dpi), m + contentW - ScaleDpi(12, dpi), top + ScaleDpi(54, dpi) };
                DrawTextW(hdc, sub.c_str(), -1, &rSub, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

                SelectObject(hdc, oldFont);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ShowDiagLogDialog(HWND owner) {
    if (FocusExistingModalDialogIfOpen()) return;
    RefreshDiagFailureStatus(false);
    if (g_app.shared.IsValid() && !g_app.shared.IsReadOnly()) {
        g_app.shared.AcknowledgeDiagAlert();
    }

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = DiagDialogWndProc;
    wc.hInstance     = g_app.hInst;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = L"SaeotDiagLogDialogClass";
    RegisterClassExW(&wc);

    DiagDialogState state{};
    state.owner = owner;
    UINT dpi = (owner && IsWindow(owner)) ? GetDpiForWindow(owner) : GetDpiForSystem();
    HWND hwndDlg = CreateWindowExW(
        0, wc.lpszClassName, i18n::Tr("gui.diag.dlg_title").c_str(),
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, ScaleDpi(920, dpi), ScaleDpi(640, dpi),
        owner, nullptr, g_app.hInst, &state);
    if (!hwndDlg) return;

    CenterDialogOnOwner(hwndDlg, owner);
    RunModalOwnedWindow(hwndDlg, owner);

    if (owner && IsWindow(owner)) {
        InvalidateRect(owner, nullptr, FALSE);
    }
}

// ============================================================================
// Custom Window 2B: Per-Monitor V2 Dark-Mode-Aware User Terms Dialog
// ============================================================================
struct TermsDialogState {
    HWND owner = nullptr;
    HWND hwndEdit = nullptr;
    HWND hwndBtnCopy = nullptr;
    HWND hwndBtnOk = nullptr;
    HFONT fontNormal = nullptr;
    HFONT fontBold = nullptr;
    HFONT fontSmall = nullptr;
    UINT dpi = 96;
    std::wstring termsTextRaw;
    std::wstring termsTextCrlf;

    enum Ctrl : int {
        kEdit    = 3251,
        kBtnCopy = 3252,
        kBtnOk   = 3253
    };
    static constexpr UINT_PTR kCopyFlashTimerId = 9102;

    void CreateFonts(UINT newDpi) {
        if (newDpi == 0) newDpi = 96;
        dpi = newDpi;
        if (fontNormal) DeleteObject(fontNormal);
        if (fontBold)   DeleteObject(fontBold);
        if (fontSmall)  DeleteObject(fontSmall);
        fontNormal = CreateFontW(-ScaleDpi(13, dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        fontBold = CreateFontW(-ScaleDpi(15, dpi), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        fontSmall = CreateFontW(-ScaleDpi(12, dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    }

    ~TermsDialogState() {
        if (fontNormal) DeleteObject(fontNormal);
        if (fontBold)   DeleteObject(fontBold);
        if (fontSmall)  DeleteObject(fontSmall);
    }

    void ApplyFonts() {
        if (hwndEdit)    SendMessageW(hwndEdit,    WM_SETFONT, reinterpret_cast<WPARAM>(fontNormal), TRUE);
        if (hwndBtnCopy) SendMessageW(hwndBtnCopy, WM_SETFONT, reinterpret_cast<WPARAM>(fontNormal), TRUE);
        if (hwndBtnOk)   SendMessageW(hwndBtnOk,   WM_SETFONT, reinterpret_cast<WPARAM>(fontNormal), TRUE);
    }

    void Layout(HWND hwnd) {
        RECT rc{};
        GetClientRect(hwnd, &rc);
        const int W = rc.right - rc.left;
        const int H = rc.bottom - rc.top;
        const int m = ScaleDpi(16, dpi);
        const int contentW = std::max<int>(ScaleDpi(320, dpi), W - m * 2);
        const int bannerBottom = ScaleDpi(74, dpi);
        const int footerH = ScaleDpi(34, dpi);
        const int gap = ScaleDpi(12, dpi);
        const int btnY = H - m - footerH;
        const int editTop = bannerBottom + ScaleDpi(10, dpi);
        const int editH = std::max<int>(ScaleDpi(160, dpi), btnY - gap - editTop);

        if (hwndEdit) {
            SetWindowPos(hwndEdit, nullptr, m, editTop, contentW, editH, SWP_NOZORDER);
            SendMessageW(hwndEdit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                         MAKELPARAM(ScaleDpi(10, dpi), ScaleDpi(10, dpi)));
        }
        const int copyW = ScaleDpi(118, dpi);
        const int okW   = ScaleDpi(96, dpi);
        if (hwndBtnCopy) SetWindowPos(hwndBtnCopy, nullptr, m, btnY, copyW, footerH, SWP_NOZORDER);
        if (hwndBtnOk)   SetWindowPos(hwndBtnOk,   nullptr, W - m - okW, btnY, okW, footerH, SWP_NOZORDER);
    }
};

std::wstring ConvertLfToCrlf(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size() + 64);
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == L'\n' && (i == 0 || s[i - 1] != L'\r')) {
            out += L"\r\n";
        } else {
            out += s[i];
        }
    }
    return out;
}

LRESULT CALLBACK TermsDialogWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<TermsDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_CREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            st = reinterpret_cast<TermsDialogState*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
            st->CreateFonts(GetDpiForWindow(hwnd));
            ApplyWin11DialogChrome(hwnd);

            st->hwndEdit = CreateWindowExW(
                WS_EX_CLIENTEDGE, L"EDIT", st->termsTextCrlf.c_str(),
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
                0, 0, 100, 100, hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(TermsDialogState::kEdit)), g_app.hInst, nullptr);

            st->hwndBtnCopy = CreateWindowW(
                L"BUTTON", i18n::Tr("gui.terms.btn_copy").c_str(),
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                0, 0, 100, 32, hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(TermsDialogState::kBtnCopy)), g_app.hInst, nullptr);

            st->hwndBtnOk = CreateWindowW(
                L"BUTTON", i18n::Tr("gui.terms.btn_ok").c_str(),
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                0, 0, 96, 32, hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(TermsDialogState::kBtnOk)), g_app.hInst, nullptr);

            st->ApplyFonts();
            st->Layout(hwnd);
            ApplyThemeToWindowAndChildren(hwnd, g_app.uiDarkMode);
            return 0;
        }
        case WM_DPICHANGED: {
            if (st) {
                UINT newDpi = HIWORD(wParam);
                if (newDpi >= 96u) {
                    st->CreateFonts(newDpi);
                    st->ApplyFonts();
                    if (const RECT* suggested = reinterpret_cast<const RECT*>(lParam)) {
                        SetWindowPos(hwnd, nullptr,
                            suggested->left, suggested->top,
                            suggested->right - suggested->left, suggested->bottom - suggested->top,
                            SWP_NOZORDER | SWP_NOACTIVATE);
                    }
                    st->Layout(hwnd);
                    InvalidateRect(hwnd, nullptr, TRUE);
                }
            }
            return 0;
        }
        case WM_ERASEBKGND:
            return EraseWindowWithThemeBg(hwnd, reinterpret_cast<HDC>(wParam)) ? 1 : 0;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLOREDIT: {
            LRESULT res = 0;
            if (HandleThemedControlColor(msg, wParam, lParam, res)) return res;
            break;
        }
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            UINT dpi = st ? st->dpi : GetDpiForWindow(hwnd);
            mmi->ptMinTrackSize.x = ScaleDpi(560, dpi);
            mmi->ptMinTrackSize.y = ScaleDpi(420, dpi);
            return 0;
        }
        case WM_SIZE:
            if (st) {
                st->Layout(hwnd);
                InvalidateRect(hwnd, nullptr, TRUE);
            }
            return 0;
        case WM_TIMER:
            if (st && wParam == TermsDialogState::kCopyFlashTimerId) {
                KillTimer(hwnd, TermsDialogState::kCopyFlashTimerId);
                if (st->hwndBtnCopy) {
                    SetWindowTextW(st->hwndBtnCopy, i18n::Tr("gui.terms.btn_copy").c_str());
                }
                return 0;
            }
            break;
        case WM_COMMAND: {
            if (!st) break;
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            if (code != BN_CLICKED && id != IDOK && id != IDCANCEL) break;
            if (id == TermsDialogState::kBtnOk || id == IDOK || id == IDCANCEL) {
                DestroyWindow(hwnd);
                return 0;
            }
            if (id == TermsDialogState::kBtnCopy) {
                if (CopyWideTextToClipboard(hwnd, st->termsTextRaw)) {
                    SetWindowTextW(st->hwndBtnCopy, i18n::Tr("gui.terms.btn_copied").c_str());
                    SetTimer(hwnd, TermsDialogState::kCopyFlashTimerId, 1600, nullptr);
                }
                return 0;
            }
            break;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            if (st) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                const UINT dpi = st->dpi;
                const int m = ScaleDpi(16, dpi);
                const int contentW = std::max<int>(ScaleDpi(320, dpi), (rc.right - rc.left) - m * 2);

                UiPalette pal = GetActiveUiPalette(g_app.uiDarkMode);
                SemanticCardColors card = GetSemanticCardColors(
                    kAppIsBetaBuild ? CardTone::Amber : CardTone::Emerald, g_app.uiDarkMode);

                std::wstring headline = i18n::TrFmt(
                    kAppIsBetaBuild ? "gui.terms.badge_beta" : "gui.terms.badge_release",
                    kAppVersionW);
                std::wstring sub = i18n::Tr(
                    kAppIsBetaBuild ? "gui.terms.sub_beta" : "gui.terms.sub_release");

                const int top = ScaleDpi(14, dpi);
                const int h = ScaleDpi(60, dpi);
                HBRUSH br = CreateSolidBrush(card.bg);
                HPEN pn = CreatePen(PS_SOLID, 1, card.border);
                HGDIOBJ oldBr = SelectObject(hdc, br);
                HGDIOBJ oldPn = SelectObject(hdc, pn);
                RoundRect(hdc, m, top, m + contentW, top + h, ScaleDpi(10, dpi), ScaleDpi(10, dpi));
                SelectObject(hdc, oldBr); SelectObject(hdc, oldPn);
                DeleteObject(br); DeleteObject(pn);

                HBRUSH dBr = CreateSolidBrush(card.dot);
                HPEN dPn = CreatePen(PS_SOLID, 1, card.dot);
                oldBr = SelectObject(hdc, dBr); oldPn = SelectObject(hdc, dPn);
                Ellipse(hdc, m + ScaleDpi(15, dpi), top + ScaleDpi(14, dpi), m + ScaleDpi(27, dpi), top + ScaleDpi(26, dpi));
                SelectObject(hdc, oldBr); SelectObject(hdc, oldPn);
                DeleteObject(dBr); DeleteObject(dPn);

                SetBkMode(hdc, TRANSPARENT);
                HGDIOBJ oldFont = SelectObject(hdc, st->fontBold);
                SetTextColor(hdc, card.title);
                RECT rHead{ m + ScaleDpi(36, dpi), top + ScaleDpi(8, dpi), m + contentW - ScaleDpi(12, dpi), top + ScaleDpi(31, dpi) };
                DrawTextW(hdc, headline.c_str(), -1, &rHead, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

                SelectObject(hdc, st->fontSmall);
                SetTextColor(hdc, pal.subText);
                RECT rSub{ m + ScaleDpi(36, dpi), top + ScaleDpi(33, dpi), m + contentW - ScaleDpi(12, dpi), top + ScaleDpi(54, dpi) };
                DrawTextW(hdc, sub.c_str(), -1, &rSub, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

                SelectObject(hdc, oldFont);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ShowUserTermsDialog(HWND owner) {
    if (FocusExistingModalDialogIfOpen()) return;
    SyncUiThemeState(false);

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = TermsDialogWndProc;
    wc.hInstance     = g_app.hInst;
    wc.hIcon         = g_app.balloonIconInfo ? g_app.balloonIconInfo : g_app.iconActive;
    wc.hIconSm       = g_app.iconActive;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = L"SaeotUserTermsDialogClass";
    RegisterClassExW(&wc);

    TermsDialogState state{};
    state.owner         = owner;
    state.termsTextRaw  = i18n::Tr("terms.body");
    state.termsTextCrlf = ConvertLfToCrlf(state.termsTextRaw);

    UINT dpi = (owner && IsWindow(owner) && IsWindowVisible(owner))
        ? GetDpiForWindow(owner) : GetDpiForSystem();
    if (dpi == 0) dpi = 96;
    HWND hwndDlg = CreateWindowExW(
        0, wc.lpszClassName, i18n::Tr("terms.title").c_str(),
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME,
        CW_USEDEFAULT, CW_USEDEFAULT, ScaleDpi(740, dpi), ScaleDpi(560, dpi),
        (owner && IsWindow(owner) && IsWindowVisible(owner)) ? owner : nullptr,
        nullptr, g_app.hInst, &state);
    if (!hwndDlg) return;

    CenterDialogOnOwner(hwndDlg, (owner && IsWindow(owner) && IsWindowVisible(owner)) ? owner : nullptr);
    RunModalOwnedWindow(hwndDlg, (owner && IsWindow(owner) && IsWindowVisible(owner)) ? owner : nullptr);
}

// ============================================================================
// Custom Window 3: Post-Upgrade Restart-Required Processes List
// ============================================================================
struct RestartProcsDialogState {
    HWND owner = nullptr;
    HWND hwndList = nullptr;
    HWND hwndBtnCopy = nullptr;
    HWND hwndBtnRefresh = nullptr;
    HWND hwndBtnClose = nullptr;
    HFONT fontNormal = nullptr;
    HFONT fontBold = nullptr;
    HFONT fontSmall = nullptr;
    UINT dpi = 96;
    std::wstring targetVersion;
    std::vector<HookedProcessEntry> snapshot;
    std::vector<HookedProcessEntry> alive;

    enum Ctrl : int {
        kList       = 3301,
        kBtnCopy    = 3302,
        kBtnRefresh = 3303,
        kBtnClose   = 3304
    };

    void CreateFonts(UINT newDpi) {
        if (newDpi == 0) newDpi = 96;
        dpi = newDpi;
        if (fontNormal) DeleteObject(fontNormal);
        if (fontBold)   DeleteObject(fontBold);
        if (fontSmall)  DeleteObject(fontSmall);
        fontNormal = CreateFontW(-ScaleDpi(13, dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        fontBold = CreateFontW(-ScaleDpi(15, dpi), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        fontSmall = CreateFontW(-ScaleDpi(12, dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    }

    ~RestartProcsDialogState() {
        if (fontNormal) DeleteObject(fontNormal);
        if (fontBold)   DeleteObject(fontBold);
        if (fontSmall)  DeleteObject(fontSmall);
    }

    void RefreshList() {
        alive = FilterStillRunningHookedProcesses(snapshot);
        if (!hwndList) return;
        SendMessageW(hwndList, WM_SETREDRAW, FALSE, 0);
        ListView_DeleteAllItems(hwndList);
        for (size_t i = 0; i < alive.size(); ++i) {
            const auto& p = alive[i];
            std::wstring proc = p.procName;
            LVITEMW item{};
            item.mask = LVIF_TEXT;
            item.iItem = static_cast<int>(i);
            item.pszText = proc.data();
            int idx = ListView_InsertItem(hwndList, &item);
            if (idx < 0) continue;

            std::wstring pidStr = std::to_wstring(p.pid);
            ListView_SetItemText(hwndList, idx, 1, pidStr.data());
            std::wstring arch = p.arch;
            ListView_SetItemText(hwndList, idx, 2, arch.data());
            std::wstring title = p.windowTitle.empty() ? L"-" : p.windowTitle;
            ListView_SetItemText(hwndList, idx, 3, title.data());
        }
        SendMessageW(hwndList, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(hwndList, nullptr, TRUE);
        if (hwndBtnCopy) {
            EnableWindow(hwndBtnCopy, alive.empty() ? FALSE : TRUE);
        }
    }

    void Layout(HWND hwnd) {
        RECT rc{};
        GetClientRect(hwnd, &rc);
        const int W = rc.right - rc.left;
        const int H = rc.bottom - rc.top;
        const int m = ScaleDpi(16, dpi);
        const int contentW = std::max<int>(ScaleDpi(420, dpi), W - m * 2);
        const int bannerBottom = ScaleDpi(88, dpi);
        const int footerH = ScaleDpi(34, dpi);
        const int btnY = H - m - footerH;
        const int listY = bannerBottom + ScaleDpi(10, dpi);
        const int listH = std::max<int>(ScaleDpi(120, dpi), btnY - ScaleDpi(12, dpi) - listY);

        if (hwndList) SetWindowPos(hwndList, nullptr, m, listY, contentW, listH, SWP_NOZORDER);
        const int btnW1 = ScaleDpi(112, dpi);
        const int btnW2 = ScaleDpi(104, dpi);
        const int btnWClose = ScaleDpi(96, dpi);
        if (hwndBtnCopy)    SetWindowPos(hwndBtnCopy,    nullptr, m, btnY, btnW1, footerH, SWP_NOZORDER);
        if (hwndBtnRefresh) SetWindowPos(hwndBtnRefresh, nullptr, m + btnW1 + ScaleDpi(8, dpi), btnY, btnW2, footerH, SWP_NOZORDER);
        if (hwndBtnClose)   SetWindowPos(hwndBtnClose,   nullptr, W - m - btnWClose, btnY, btnWClose, footerH, SWP_NOZORDER);
    }
};

LRESULT CALLBACK RestartProcsDialogWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<RestartProcsDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_CREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            st = reinterpret_cast<RestartProcsDialogState*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
            st->CreateFonts(GetDpiForWindow(hwnd));
            ApplyWin11DialogChrome(hwnd);

            st->hwndList = CreateWindowExW(
                WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                0, 0, 100, 100, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(RestartProcsDialogState::kList)), g_app.hInst, nullptr);
            ListView_SetExtendedListViewStyle(st->hwndList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_GRIDLINES);
            SetWindowTheme(st->hwndList, L"Explorer", nullptr);
            SendMessageW(st->hwndList, WM_SETFONT, reinterpret_cast<WPARAM>(st->fontNormal), TRUE);

            struct ColDef { const char* key; int width; int fmt; };
            const ColDef cols[] = {
                { "gui.rst.col_proc",  180, LVCFMT_LEFT },
                { "gui.rst.col_pid",    76, LVCFMT_RIGHT },
                { "gui.rst.col_arch",   72, LVCFMT_CENTER },
                { "gui.rst.col_title", 340, LVCFMT_LEFT }
            };
            for (int i = 0; i < 4; ++i) {
                std::wstring hdr = i18n::Tr(cols[i].key);
                LVCOLUMNW col{};
                col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
                col.fmt = cols[i].fmt;
                col.cx = ScaleDpi(cols[i].width, st->dpi);
                col.pszText = hdr.data();
                ListView_InsertColumn(st->hwndList, i, &col);
            }

            st->hwndBtnCopy = CreateWindowW(L"BUTTON", i18n::Tr("gui.rst.btn_copy").c_str(),
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 100, 30, hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(RestartProcsDialogState::kBtnCopy)), g_app.hInst, nullptr);
            st->hwndBtnRefresh = CreateWindowW(L"BUTTON", i18n::Tr("gui.rst.btn_refresh").c_str(),
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 100, 30, hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(RestartProcsDialogState::kBtnRefresh)), g_app.hInst, nullptr);
            st->hwndBtnClose = CreateWindowW(L"BUTTON", i18n::Tr("gui.rst.btn_close").c_str(),
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 0, 0, 100, 30, hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(RestartProcsDialogState::kBtnClose)), g_app.hInst, nullptr);

            SendMessageW(st->hwndBtnCopy,    WM_SETFONT, reinterpret_cast<WPARAM>(st->fontNormal), TRUE);
            SendMessageW(st->hwndBtnRefresh, WM_SETFONT, reinterpret_cast<WPARAM>(st->fontNormal), TRUE);
            SendMessageW(st->hwndBtnClose,   WM_SETFONT, reinterpret_cast<WPARAM>(st->fontNormal), TRUE);

            st->Layout(hwnd);
            st->RefreshList();
            ApplyThemeToWindowAndChildren(hwnd, g_app.uiDarkMode);
            return 0;
        }
        case WM_ERASEBKGND:
            return EraseWindowWithThemeBg(hwnd, reinterpret_cast<HDC>(wParam)) ? 1 : 0;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX: {
            LRESULT res = 0;
            if (HandleThemedControlColor(msg, wParam, lParam, res)) return res;
            break;
        }
        case WM_NOTIFY: {
            auto* hdr = reinterpret_cast<NMHDR*>(lParam);
            if (st && hdr && hdr->idFrom == RestartProcsDialogState::kList && hdr->code == NM_CUSTOMDRAW) {
                auto* cd = reinterpret_cast<NMLVCUSTOMDRAW*>(lParam);
                if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
                if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) return CDRF_NOTIFYSUBITEMDRAW;
                if (cd->nmcd.dwDrawStage == (CDDS_ITEMPREPAINT | CDDS_SUBITEM)) {
                    UiPalette pal = GetActiveUiPalette(g_app.uiDarkMode);
                    cd->clrTextBk = ((cd->nmcd.dwItemSpec % 2) == 1) ? pal.listAltBg : pal.listBg;
                    cd->clrText = pal.text;
                    return CDRF_NEWFONT;
                }
            }
            break;
        }
        case WM_SIZE:
            if (st) { st->Layout(hwnd); InvalidateRect(hwnd, nullptr, TRUE); }
            return 0;
        case WM_COMMAND:
            if (st) {
                int id = LOWORD(wParam);
                int code = HIWORD(wParam);
                if (code != BN_CLICKED && id != IDCANCEL) break;
                if (id == RestartProcsDialogState::kBtnCopy) {
                    std::wstring txt;
                    for (const auto& p : st->alive) {
                        txt += p.procName + L" (PID " + std::to_wstring(p.pid) + L", " + p.arch + L")";
                        if (!p.windowTitle.empty()) txt += L" - " + p.windowTitle;
                        txt += L"\r\n";
                    }
                    if (CopyWideTextToClipboard(hwnd, txt)) {
                        SetWindowTextW(st->hwndBtnCopy, i18n::Tr("gui.diag.btn_copied").c_str());
                    }
                    return 0;
                }
                if (id == RestartProcsDialogState::kBtnRefresh) {
                    st->RefreshList();
                    SetWindowTextW(st->hwndBtnCopy, i18n::Tr("gui.rst.btn_copy").c_str());
                    InvalidateRect(hwnd, nullptr, TRUE);
                    return 0;
                }
                if (id == RestartProcsDialogState::kBtnClose || id == IDCANCEL) {
                    DestroyWindow(hwnd);
                    return 0;
                }
            }
            break;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            if (st) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                const int m = ScaleDpi(16, st->dpi);
                const int bTop = ScaleDpi(12, st->dpi);
                const int bH = ScaleDpi(74, st->dpi);
                const bool needRestart = !st->alive.empty();
                UiPalette pal = GetActiveUiPalette(g_app.uiDarkMode);
                SemanticCardColors card = GetSemanticCardColors(needRestart ? CardTone::Amber : CardTone::Emerald, g_app.uiDarkMode);
                COLORREF bg  = card.bg;
                COLORREF brd = card.border;
                COLORREF ttl = card.title;

                HBRUSH br = CreateSolidBrush(bg);
                HPEN pn = CreatePen(PS_SOLID, 1, brd);
                HGDIOBJ ob = SelectObject(hdc, br);
                HGDIOBJ op = SelectObject(hdc, pn);
                RoundRect(hdc, m, bTop, rc.right - m, bTop + bH, ScaleDpi(10, st->dpi), ScaleDpi(10, st->dpi));
                SelectObject(hdc, ob); SelectObject(hdc, op);
                DeleteObject(br); DeleteObject(pn);

                SetBkMode(hdc, TRANSPARENT);
                HGDIOBJ of = SelectObject(hdc, st->fontBold ? st->fontBold : GetStockObject(DEFAULT_GUI_FONT));
                SetTextColor(hdc, ttl);
                std::wstring hdr = needRestart
                    ? i18n::TrFmt("gui.rst.hdr_need", st->targetVersion.c_str(), st->alive.size())
                    : i18n::TrFmt("gui.rst.hdr_none", st->targetVersion.c_str());
                RECT hdrRc{ m + ScaleDpi(14, st->dpi), bTop + ScaleDpi(10, st->dpi), rc.right - m - ScaleDpi(14, st->dpi), bTop + ScaleDpi(34, st->dpi) };
                DrawTextW(hdc, hdr.c_str(), -1, &hdrRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

                SelectObject(hdc, st->fontSmall ? st->fontSmall : GetStockObject(DEFAULT_GUI_FONT));
                SetTextColor(hdc, pal.subText);
                std::wstring sub = needRestart ? i18n::Tr("gui.rst.sub_need") : i18n::Tr("gui.rst.sub_none");
                RECT subRc{ m + ScaleDpi(14, st->dpi), bTop + ScaleDpi(36, st->dpi), rc.right - m - ScaleDpi(14, st->dpi), bTop + bH - ScaleDpi(6, st->dpi) };
                DrawTextW(hdc, sub.c_str(), -1, &subRc, DT_LEFT | DT_WORDBREAK);
                SelectObject(hdc, of);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ShowPostUpgradeRestartDialog(HWND owner, const PendingUpgradeReport& report) {
    if (FocusExistingModalDialogIfOpen()) return;
    WNDCLASSEXW wc{ sizeof(wc) };
    wc.lpfnWndProc   = RestartProcsDialogWndProc;
    wc.hInstance     = g_app.hInst;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = L"SaeotRestartProcsDialogClass";
    RegisterClassExW(&wc);

    RestartProcsDialogState state{};
    state.owner         = owner;
    state.targetVersion = report.toVersion.empty() ? std::wstring(kAppVersionW) : report.toVersion;
    state.snapshot      = report.preUpgradeHooked;

    UINT dpi = (owner && IsWindow(owner)) ? GetDpiForWindow(owner) : GetDpiForSystem();
    HWND hwndDlg = CreateWindowExW(
        0, wc.lpszClassName, i18n::Tr("gui.rst.dlg_title").c_str(),
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, ScaleDpi(740, dpi), ScaleDpi(470, dpi),
        owner, nullptr, g_app.hInst, &state);
    if (!hwndDlg) return;

    CenterDialogOnOwner(hwndDlg, owner);
    RunModalOwnedWindow(hwndDlg, owner);
}

// ============================================================================
// Custom Window 4: Check for Updates & One-Click Upgrade Dialog
// ============================================================================
struct UpdateCheckDonePayload {
    uint64_t          seq = 0;
    UpdateCheckResult res{};
};

struct UpdateDlDonePayload {
    uint64_t     seq = 0;
    bool         ok  = false;
    std::wstring localPath;
    std::wstring err;
};

struct UpdateDialogState {
    HWND owner = nullptr;
    HWND hwndDlg = nullptr;
    HWND hwndProgress = nullptr;
    HWND hwndStatusLbl = nullptr;
    HWND hwndBtnUpgrade = nullptr;
    HWND hwndBtnRecheck = nullptr;
    HWND hwndBtnRelease = nullptr;
    HWND hwndBtnClose = nullptr;
    HFONT fontNormal = nullptr;
    HFONT fontBold = nullptr;
    HFONT fontSmall = nullptr;
    UINT dpi = 96;

    UpdateDialogPhase phase = UpdateDialogPhase::Idle;
    UpdateCheckResult result{};
    std::wstring statusDetail;
    std::atomic<bool> closing{ false };
    std::atomic<bool> workerRunning{ false };
    uint64_t opSeq = 0;
    ULONGLONG lastCheckDoneTick = 0;
    ULONGLONG lastUpgradeFailTick = 0;
    bool ownsUpgradeOp = false;
    std::thread worker;

    static constexpr UINT_PTR kTimerCooldownId = 3499;

    enum Ctrl : int {
        kProgress   = 3401,
        kStatusLbl  = 3402,
        kBtnUpgrade = 3403,
        kBtnRecheck = 3404,
        kBtnRelease = 3405,
        kBtnClose   = 3406
    };

    void CreateFonts(UINT newDpi) {
        if (newDpi == 0) newDpi = 96;
        dpi = newDpi;
        if (fontNormal) DeleteObject(fontNormal);
        if (fontBold)   DeleteObject(fontBold);
        if (fontSmall)  DeleteObject(fontSmall);
        fontNormal = CreateFontW(-ScaleDpi(13, dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        fontBold = CreateFontW(-ScaleDpi(15, dpi), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        fontSmall = CreateFontW(-ScaleDpi(12, dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    }

    void ReleaseUpgradeOpSlot() noexcept {
        if (ownsUpgradeOp) {
            g_app.upgradeOpInFlight.store(false);
            ownsUpgradeOp = false;
        }
    }

    ~UpdateDialogState() {
        closing.store(true);
        if (worker.joinable()) worker.join();
        ReleaseUpgradeOpSlot();
        if (fontNormal) DeleteObject(fontNormal);
        if (fontBold)   DeleteObject(fontBold);
        if (fontSmall)  DeleteObject(fontSmall);
    }

    UpdateDialogPolicy BuildPolicy(ULONGLONG now = GetTickCount64()) const {
        UpdateDialogPolicyInput in{};
        in.phase                 = phase;
        in.workerRunning         = workerRunning.load();
        in.closing               = closing.load();
        in.resultOk              = result.ok;
        in.updateAvailable       = result.updateAvailable;
        in.hasSetupDownloadUrl   = !result.setupDownloadUrl.empty();
        in.hasReleaseUrl         = !result.releaseUrl.empty();
        in.externalUpgradeActive = (!ownsUpgradeOp && g_app.upgradeOpInFlight.load()) ||
                                   IsTrayUpgradeRecentlyLaunched() ||
                                   IsSaeotUpgradeOrSetupActive();
        in.nowTickMs             = now;
        in.lastCheckDoneTickMs   = lastCheckDoneTick;
        in.lastUpgradeFailTickMs = lastUpgradeFailTick;
        return EvaluateUpdateDialogPolicy(in);
    }

    void SyncButtons() {
        const UpdateDialogPolicy pol = BuildPolicy();
        auto S = [&](int px) { return ScaleDpi(px, dpi); };

        if (hwndBtnUpgrade) {
            if (pol.showUpgradeBtn) {
                SetWindowPos(hwndBtnUpgrade, nullptr, S(18), S(168), S(136), S(34),
                             SWP_NOZORDER | SWP_NOACTIVATE);
                ShowWindow(hwndBtnUpgrade, SW_SHOW);
                EnableWindow(hwndBtnUpgrade, pol.enableUpgradeBtn ? TRUE : FALSE);
            } else {
                if (GetFocus() == hwndBtnUpgrade && hwndBtnClose && IsWindow(hwndBtnClose)) {
                    SetFocus(hwndBtnClose);
                }
                EnableWindow(hwndBtnUpgrade, FALSE);
                ShowWindow(hwndBtnUpgrade, SW_HIDE);
            }
            SendMessageW(hwndBtnUpgrade, BM_SETSTYLE,
                         (pol.showUpgradeBtn && pol.enableUpgradeBtn) ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON, TRUE);
        }
        if (hwndBtnRecheck) {
            if (pol.showUpgradeBtn) {
                SetWindowPos(hwndBtnRecheck, nullptr, S(162), S(168), S(104), S(34),
                             SWP_NOZORDER | SWP_NOACTIVATE);
            } else {
                SetWindowPos(hwndBtnRecheck, nullptr, S(18), S(168), S(116), S(34),
                             SWP_NOZORDER | SWP_NOACTIVATE);
            }
            EnableWindow(hwndBtnRecheck, pol.enableRecheckBtn ? TRUE : FALSE);
        }
        if (hwndBtnRelease) {
            if (pol.showUpgradeBtn) {
                SetWindowPos(hwndBtnRelease, nullptr, S(274), S(168), S(142), S(34),
                             SWP_NOZORDER | SWP_NOACTIVATE);
            } else {
                SetWindowPos(hwndBtnRelease, nullptr, S(142), S(168), S(156), S(34),
                             SWP_NOZORDER | SWP_NOACTIVATE);
            }
            EnableWindow(hwndBtnRelease, pol.enableReleaseBtn ? TRUE : FALSE);
        }
        if (hwndBtnClose) {
            SetWindowPos(hwndBtnClose, nullptr, S(426), S(168), S(96), S(34),
                         SWP_NOZORDER | SWP_NOACTIVATE);
            EnableWindow(hwndBtnClose, pol.enableCloseBtn ? TRUE : FALSE);
            SendMessageW(hwndBtnClose, BM_SETSTYLE,
                         (!pol.showUpgradeBtn && pol.enableCloseBtn) ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON, TRUE);
        }
        if (hwndProgress) {
            ShowWindow(hwndProgress, pol.showProgress ? SW_SHOW : SW_HIDE);
        }
        if (hwndDlg && IsWindow(hwndDlg)) {
            if (pol.needCooldownTimer) {
                SetTimer(hwndDlg, kTimerCooldownId, 250, nullptr);
            } else {
                KillTimer(hwndDlg, kTimerCooldownId);
            }
        }
    }

    void StartCheck(HWND hwnd, bool isInitial = false) {
        const UpdateDialogPolicy pol = BuildPolicy();
        const bool allowed = isInitial ? pol.canStartInitialCheck : pol.canStartRecheck;
        if (!allowed) {
            if (!isInitial && !pol.busy && pol.recheckCooldownActive) {
                statusDetail = i18n::Tr("gui.upd.cooldown");
                if (hwndStatusLbl) SetWindowTextW(hwndStatusLbl, statusDetail.c_str());
            }
            SyncButtons();
            DrainQueuedButtonClicks(hwnd);
            return;
        }
        if (worker.joinable()) worker.join();

        phase = UpdateDialogPhase::Checking;
        result = {};
        workerRunning.store(true);
        const uint64_t seq = ++opSeq;
        statusDetail = i18n::Tr("gui.upd.checking");
        if (hwndStatusLbl) SetWindowTextW(hwndStatusLbl, statusDetail.c_str());
        SyncButtons();
        DrainQueuedButtonClicks(hwnd);
        InvalidateRect(hwnd, nullptr, TRUE);

        const SaeotUpdateChannel ch = g_app.generalSettings.updateChannel;
        worker = std::thread([this, hwnd, ch, seq]() {
            auto* payload = new UpdateCheckDonePayload();
            payload->seq = seq;
            payload->res = CheckForLatestRelease(ch);
            workerRunning.store(false);
            if (!closing.load() && IsWindow(hwnd)) {
                PostMessageW(hwnd, WM_UPD_DLG_CHECK_DONE, 0, reinterpret_cast<LPARAM>(payload));
            } else {
                delete payload;
            }
        });
    }

    void StartUpgrade(HWND hwnd) {
        const UpdateDialogPolicy pol = BuildPolicy();
        if (!pol.canStartUpgrade) {
            if (!pol.busy && phase == UpdateDialogPhase::Available &&
                result.ok && result.updateAvailable && !result.setupDownloadUrl.empty() &&
                (IsSaeotUpgradeOrSetupActive() || IsTrayUpgradeRecentlyLaunched() || g_app.upgradeOpInFlight.load())) {
                statusDetail = i18n::Tr("gui.upd.already_running");
                if (hwndStatusLbl) SetWindowTextW(hwndStatusLbl, statusDetail.c_str());
                InvalidateRect(hwnd, nullptr, TRUE);
            }
            SyncButtons();
            DrainQueuedButtonClicks(hwnd);
            return;
        }
        if (g_app.upgradeOpInFlight.exchange(true)) {
            statusDetail = i18n::Tr("gui.upd.already_running");
            if (hwndStatusLbl) SetWindowTextW(hwndStatusLbl, statusDetail.c_str());
            SyncButtons();
            DrainQueuedButtonClicks(hwnd);
            InvalidateRect(hwnd, nullptr, TRUE);
            return;
        }
        ownsUpgradeOp = true;
        if (IsSaeotUpgradeOrSetupActive() || IsTrayUpgradeRecentlyLaunched()) {
            ReleaseUpgradeOpSlot();
            statusDetail = i18n::Tr("gui.upd.already_running");
            if (hwndStatusLbl) SetWindowTextW(hwndStatusLbl, statusDetail.c_str());
            SyncButtons();
            DrainQueuedButtonClicks(hwnd);
            InvalidateRect(hwnd, nullptr, TRUE);
            return;
        }
        if (worker.joinable()) worker.join();

        phase = UpdateDialogPhase::Downloading;
        workerRunning.store(true);
        const uint64_t seq = ++opSeq;
        statusDetail = i18n::TrFmt("gui.upd.downloading", 0);
        if (hwndStatusLbl) SetWindowTextW(hwndStatusLbl, statusDetail.c_str());
        if (hwndProgress) SendMessageW(hwndProgress, PBM_SETPOS, 0, 0);
        SyncButtons();
        DrainQueuedButtonClicks(hwnd);
        InvalidateRect(hwnd, nullptr, TRUE);

        const UpdateCheckResult infoCopy = result;
        worker = std::thread([this, hwnd, infoCopy, seq]() {
            auto* done = new UpdateDlDonePayload();
            done->seq = seq;
            int lastPct = -1;
            done->ok = DownloadAndVerifyUpgradeInstaller(infoCopy, done->localPath, done->err,
                [this, hwnd, &lastPct, infoCopy, seq](uint64_t got, uint64_t total) {
                    if (closing.load() || !IsWindow(hwnd)) return;
                    uint64_t denom = (total > 0) ? total : infoCopy.setupSizeBytes;
                    int pct = (denom > 0) ? static_cast<int>(std::min<uint64_t>(100ULL, (got * 100ULL) / denom)) : 0;
                    if (pct != lastPct) {
                        lastPct = pct;
                        PostMessageW(hwnd, WM_UPD_DLG_DL_PROGRESS, static_cast<WPARAM>(pct), static_cast<LPARAM>(seq));
                    }
                });
            workerRunning.store(false);
            if (!closing.load() && IsWindow(hwnd)) {
                PostMessageW(hwnd, WM_UPD_DLG_DL_DONE, 0, reinterpret_cast<LPARAM>(done));
            } else {
                delete done;
            }
        });
    }
};

LRESULT CALLBACK UpdateDialogWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<UpdateDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_CREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            st = reinterpret_cast<UpdateDialogState*>(cs->lpCreateParams);
            st->hwndDlg = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
            st->CreateFonts(GetDpiForWindow(hwnd));
            ApplyWin11DialogChrome(hwnd);

            auto S = [&](int px) { return ScaleDpi(px, st->dpi); };
            st->hwndStatusLbl = CreateWindowW(L"STATIC", i18n::Tr("gui.upd.checking").c_str(),
                WS_CHILD | WS_VISIBLE, S(18), S(104), S(504), S(24), hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(UpdateDialogState::kStatusLbl)), g_app.hInst, nullptr);
            SendMessageW(st->hwndStatusLbl, WM_SETFONT, reinterpret_cast<WPARAM>(st->fontNormal), TRUE);

            st->hwndProgress = CreateWindowExW(0, PROGRESS_CLASSW, L"",
                WS_CHILD | PBS_SMOOTH, S(18), S(132), S(504), S(18), hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(UpdateDialogState::kProgress)), g_app.hInst, nullptr);
            SendMessageW(st->hwndProgress, PBM_SETRANGE, 0, MAKELPARAM(0, 100));

            // Create "Upgrade Now" hidden & disabled by default; SyncButtons() only reveals it when a downloadable update exists.
            st->hwndBtnUpgrade = CreateWindowW(L"BUTTON", i18n::Tr("gui.upd.btn_upgrade").c_str(),
                WS_CHILD | WS_TABSTOP | WS_DISABLED | BS_PUSHBUTTON, S(18), S(168), S(136), S(34), hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(UpdateDialogState::kBtnUpgrade)), g_app.hInst, nullptr);
            st->hwndBtnRecheck = CreateWindowW(L"BUTTON", i18n::Tr("gui.upd.btn_recheck").c_str(),
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_DISABLED | BS_PUSHBUTTON, S(18), S(168), S(116), S(34), hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(UpdateDialogState::kBtnRecheck)), g_app.hInst, nullptr);
            st->hwndBtnRelease = CreateWindowW(L"BUTTON", i18n::Tr("gui.upd.btn_release").c_str(),
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_DISABLED | BS_PUSHBUTTON, S(142), S(168), S(156), S(34), hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(UpdateDialogState::kBtnRelease)), g_app.hInst, nullptr);
            st->hwndBtnClose = CreateWindowW(L"BUTTON", i18n::Tr("gui.upd.btn_close").c_str(),
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, S(426), S(168), S(96), S(34), hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(UpdateDialogState::kBtnClose)), g_app.hInst, nullptr);

            SendMessageW(st->hwndBtnUpgrade, WM_SETFONT, reinterpret_cast<WPARAM>(st->fontNormal), TRUE);
            SendMessageW(st->hwndBtnRecheck, WM_SETFONT, reinterpret_cast<WPARAM>(st->fontNormal), TRUE);
            SendMessageW(st->hwndBtnRelease, WM_SETFONT, reinterpret_cast<WPARAM>(st->fontNormal), TRUE);
            SendMessageW(st->hwndBtnClose,   WM_SETFONT, reinterpret_cast<WPARAM>(st->fontNormal), TRUE);

            ApplyThemeToWindowAndChildren(hwnd, g_app.uiDarkMode);
            st->SyncButtons();
            st->StartCheck(hwnd, /*isInitial=*/true);
            return 0;
        }
        case WM_ERASEBKGND:
            return EraseWindowWithThemeBg(hwnd, reinterpret_cast<HDC>(wParam)) ? 1 : 0;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX: {
            LRESULT res = 0;
            if (HandleThemedControlColor(msg, wParam, lParam, res)) return res;
            break;
        }
        case WM_TIMER:
            if (st && wParam == UpdateDialogState::kTimerCooldownId) {
                st->SyncButtons();
                return 0;
            }
            break;
        case WM_UPD_DLG_CHECK_DONE: {
            auto* payload = reinterpret_cast<UpdateCheckDonePayload*>(lParam);
            if (st && payload && payload->seq == st->opSeq && st->phase == UpdateDialogPhase::Checking) {
                const UpdateCheckResult& res = payload->res;
                st->result = res;
                st->lastCheckDoneTick = GetTickCount64();
                {
                    std::lock_guard<std::mutex> lock(g_app.updateMutex);
                    g_app.cachedUpdate        = res;
                    g_app.hasCachedUpdate     = true;
                    g_app.lastUpdateCheckTick = GetTickCount64();
                    ++g_app.updateCheckSeq; // Supersede any older in-flight bg check without corrupting updateCheckInFlight
                }
                RefreshPreviewUpdateButton();
                if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
                    InvalidateRect(g_app.hwndPreview, nullptr, FALSE);
                }
                if (!res.ok) {
                    st->phase = UpdateDialogPhase::Error;
                    st->statusDetail = res.errorMessage;
                } else if (res.updateAvailable) {
                    st->phase = UpdateDialogPhase::Available;
                    st->statusDetail = !res.setupAssetName.empty() ? res.setupAssetName : res.releaseUrl;
                } else {
                    st->phase = UpdateDialogPhase::UpToDate;
                    st->statusDetail = res.releaseUrl;
                }
                SetWindowTextW(st->hwndStatusLbl, st->statusDetail.c_str());
                DrainQueuedButtonClicks(hwnd);
                st->SyncButtons();
                DrainQueuedButtonClicks(hwnd);
                InvalidateRect(hwnd, nullptr, TRUE);
            }
            delete payload;
            return 0;
        }
        case WM_UPD_DLG_DL_PROGRESS: {
            if (st && st->phase == UpdateDialogPhase::Downloading &&
                static_cast<uint64_t>(lParam) == st->opSeq) {
                int pct = static_cast<int>(wParam);
                SendMessageW(st->hwndProgress, PBM_SETPOS, static_cast<WPARAM>(pct), 0);
                std::wstring txt = (pct >= 100) ? i18n::Tr("gui.upd.verifying") : i18n::TrFmt("gui.upd.downloading", pct);
                SetWindowTextW(st->hwndStatusLbl, txt.c_str());
            }
            return 0;
        }
        case WM_UPD_DLG_DL_DONE: {
            auto* done = reinterpret_cast<UpdateDlDonePayload*>(lParam);
            if (st && done && done->seq == st->opSeq && st->phase == UpdateDialogPhase::Downloading) {
                if (!done->ok) {
                    st->ReleaseUpgradeOpSlot();
                    st->lastUpgradeFailTick = GetTickCount64();
                    st->phase = UpdateDialogPhase::Error;
                    st->statusDetail = done->err;
                    SetWindowTextW(st->hwndStatusLbl, done->err.c_str());
                    DrainQueuedButtonClicks(hwnd);
                    st->SyncButtons();
                    DrainQueuedButtonClicks(hwnd);
                    InvalidateRect(hwnd, nullptr, TRUE);
                } else {
                    // Transition to Launching & lock buttons BEFORE invoking UAC ShellExecuteExW so
                    // neither spam clicks nor concurrent CLI upgrade can spawn a second installer!
                    st->phase = UpdateDialogPhase::Launching;
                    st->SyncButtons();
                    DrainQueuedButtonClicks(hwnd);
                    SendMessageW(st->hwndProgress, PBM_SETPOS, 100, 0);
                    SetWindowTextW(st->hwndStatusLbl, i18n::Tr("gui.upd.verifying").c_str());

                    ScopedNamedMutex launchLock;
                    if (!launchLock.TryAcquire(kMutexUpgradeOpName) || IsNamedMutexPresent(kMutexSetupInstanceName)) {
                        st->ReleaseUpgradeOpSlot();
                        st->lastUpgradeFailTick = GetTickCount64();
                        st->phase = UpdateDialogPhase::Available;
                        st->statusDetail = i18n::Tr("gui.upd.already_running");
                        SetWindowTextW(st->hwndStatusLbl, st->statusDetail.c_str());
                        DrainQueuedButtonClicks(hwnd);
                        st->SyncButtons();
                        DrainQueuedButtonClicks(hwnd);
                        InvalidateRect(hwnd, nullptr, TRUE);
                    } else {
                        const SaeotInstallStatus instSt = QuerySaeotInstallStatus(0);
                        const std::wstring targetDir = instSt.hasOfficialInstallRecord
                            ? instSt.registeredInstallDir
                            : GetDefaultOfficialInstallDir();

                        // Save fallback pre-upgrade hooked snapshot in case setup runs in a restricted context
                        PendingUpgradeReport preRpt{};
                        FILETIME ftNow{}; GetSystemTimeAsFileTime(&ftNow);
                        ULARGE_INTEGER uNow{}; uNow.LowPart = ftNow.dwLowDateTime; uNow.HighPart = ftNow.dwHighDateTime;
                        preRpt.valid                 = true;
                        preRpt.fromVersion           = kAppVersionW;
                        preRpt.toVersion             = st->result.latestVersion;
                        preRpt.upgradeStartTime100ns = uNow.QuadPart;
                        preRpt.preUpgradeHooked      = EnumerateHookedProcesses();
                        SavePendingUpgradeReport(preRpt);

                        std::wstring launchErr;
                        DWORD dummyExit = 0;
                        if (!LaunchUpgradeInstallerElevated(done->localPath, targetDir, /*cliMode=*/false, /*waitForExit=*/false, &dummyExit, launchErr)) {
                            DeleteFileW(GetPendingUpgradeReportPath().c_str());
                            st->ReleaseUpgradeOpSlot();
                            st->lastUpgradeFailTick = GetTickCount64();
                            st->phase = UpdateDialogPhase::Available;
                            st->statusDetail = launchErr;
                            SetWindowTextW(st->hwndStatusLbl, launchErr.c_str());
                            DrainQueuedButtonClicks(hwnd);
                            st->SyncButtons();
                            DrainQueuedButtonClicks(hwnd);
                            InvalidateRect(hwnd, nullptr, TRUE);
                        } else {
                            // Record launch timestamp BEFORE releasing upgradeOpInFlight so reopening the
                            // dialog while saeot_setup.exe initializes cannot trigger a second upgrade.
                            g_app.upgradeLaunchedTick = GetTickCount64();
                            st->ReleaseUpgradeOpSlot();
                            st->phase = UpdateDialogPhase::Launching;
                            st->statusDetail = i18n::Tr("gui.upd.launching");
                            SetWindowTextW(st->hwndStatusLbl, st->statusDetail.c_str());
                            DrainQueuedButtonClicks(hwnd);
                            st->SyncButtons();
                            InvalidateRect(hwnd, nullptr, TRUE);
                        }
                    }
                }
            }
            delete done;
            return 0;
        }
        case WM_COMMAND:
            if (st) {
                int id = LOWORD(wParam);
                int code = HIWORD(wParam);
                if (code != BN_CLICKED && id != IDCANCEL) break;
                if (id == UpdateDialogState::kBtnUpgrade) {
                    if (st->hwndBtnUpgrade && IsWindowVisible(st->hwndBtnUpgrade) && IsWindowEnabled(st->hwndBtnUpgrade)) {
                        st->StartUpgrade(hwnd);
                    } else {
                        DrainQueuedButtonClicks(hwnd);
                    }
                    return 0;
                }
                if (id == UpdateDialogState::kBtnRecheck) {
                    if (st->hwndBtnRecheck && IsWindowEnabled(st->hwndBtnRecheck)) {
                        st->StartCheck(hwnd, /*isInitial=*/false);
                    } else {
                        DrainQueuedButtonClicks(hwnd);
                    }
                    return 0;
                }
                if (id == UpdateDialogState::kBtnRelease && !st->result.releaseUrl.empty()) {
                    ShellExecuteW(nullptr, L"open", st->result.releaseUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    return 0;
                }
                if (id == UpdateDialogState::kBtnClose || id == IDCANCEL) {
                    SendMessageW(hwnd, WM_CLOSE, 0, 0);
                    return 0;
                }
            }
            break;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            if (st) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                const int m = ScaleDpi(18, st->dpi);
                const int bTop = ScaleDpi(14, st->dpi);
                const int bH = ScaleDpi(76, st->dpi);

                UiPalette pal = GetActiveUiPalette(g_app.uiDarkMode);
                CardTone tone = CardTone::Blue;
                std::wstring hdr = i18n::Tr("gui.upd.checking");
                std::wstring sub = std::wstring(L"v") + kAppVersionW + L" (" + GetUpdaterArchTagW() + L")";

                const std::wstring chShort = (g_app.generalSettings.updateChannel == kUpdateChannelBeta)
                    ? i18n::Tr("channel.short.beta")
                    : i18n::Tr("channel.short.release");
                if (st->phase == UpdateDialogPhase::UpToDate) {
                    tone = CardTone::Emerald;
                    hdr = i18n::TrFmt("gui.upd.uptodate_hdr", chShort.c_str());
                    sub = st->result.latestTag.empty()
                        ? i18n::TrFmt("gui.upd.uptodate_none_sub", kAppVersionW)
                        : i18n::TrFmt("gui.upd.uptodate_sub", kAppVersionW, st->result.latestTag.c_str(), st->result.publishedAt.c_str());
                } else if (st->phase == UpdateDialogPhase::Available || st->phase == UpdateDialogPhase::Downloading || st->phase == UpdateDialogPhase::Launching) {
                    tone = CardTone::Amber;
                    hdr = i18n::TrFmt("gui.upd.avail_hdr", chShort.c_str(), st->result.latestTag.c_str());
                    double mb = static_cast<double>(st->result.setupSizeBytes) / (1024.0 * 1024.0);
                    sub = i18n::TrFmt("gui.upd.avail_sub", kAppVersionW, st->result.latestTag.c_str(), st->result.publishedAt.c_str(), mb);
                } else if (st->phase == UpdateDialogPhase::Error) {
                    tone = CardTone::Red;
                    hdr = i18n::Tr("gui.upd.err_hdr");
                    sub = st->statusDetail;
                }
                SemanticCardColors card = GetSemanticCardColors(tone, g_app.uiDarkMode);
                COLORREF bg = card.bg, brd = card.border, ttl = card.title;

                HBRUSH br = CreateSolidBrush(bg);
                HPEN pn = CreatePen(PS_SOLID, 1, brd);
                HGDIOBJ ob = SelectObject(hdc, br);
                HGDIOBJ op = SelectObject(hdc, pn);
                RoundRect(hdc, m, bTop, rc.right - m, bTop + bH, ScaleDpi(10, st->dpi), ScaleDpi(10, st->dpi));
                SelectObject(hdc, ob); SelectObject(hdc, op);
                DeleteObject(br); DeleteObject(pn);

                SetBkMode(hdc, TRANSPARENT);
                HGDIOBJ of = SelectObject(hdc, st->fontBold ? st->fontBold : GetStockObject(DEFAULT_GUI_FONT));
                SetTextColor(hdc, ttl);
                RECT hdrRc{ m + ScaleDpi(14, st->dpi), bTop + ScaleDpi(12, st->dpi), rc.right - m - ScaleDpi(14, st->dpi), bTop + ScaleDpi(38, st->dpi) };
                DrawTextW(hdc, hdr.c_str(), -1, &hdrRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

                SelectObject(hdc, st->fontSmall ? st->fontSmall : GetStockObject(DEFAULT_GUI_FONT));
                SetTextColor(hdc, pal.subText);
                RECT subRc{ m + ScaleDpi(14, st->dpi), bTop + ScaleDpi(40, st->dpi), rc.right - m - ScaleDpi(14, st->dpi), bTop + bH - ScaleDpi(8, st->dpi) };
                DrawTextW(hdc, sub.c_str(), -1, &subRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                SelectObject(hdc, of);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_CLOSE:
            if (st && st->phase == UpdateDialogPhase::Downloading) return 0;
            if (st) st->closing.store(true);
            KillTimer(hwnd, UpdateDialogState::kTimerCooldownId);
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd, UpdateDialogState::kTimerCooldownId);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ShowUpdateCheckDialog(HWND owner) {
    if (FocusExistingModalDialogIfOpen()) return;
    WNDCLASSEXW wc{ sizeof(wc) };
    wc.lpfnWndProc   = UpdateDialogWndProc;
    wc.hInstance     = g_app.hInst;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = L"SaeotUpdateCheckDialogClass";
    RegisterClassExW(&wc);

    UpdateDialogState state{};
    state.owner = owner;
    UINT dpi = (owner && IsWindow(owner)) ? GetDpiForWindow(owner) : GetDpiForSystem();
    HWND hwndDlg = CreateWindowExW(
        0, wc.lpszClassName, i18n::Tr("gui.upd.dlg_title").c_str(),
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
        CW_USEDEFAULT, CW_USEDEFAULT, ScaleDpi(556, dpi), ScaleDpi(258, dpi),
        owner, nullptr, g_app.hInst, &state);
    if (!hwndDlg) return;

    CenterDialogOnOwner(hwndDlg, owner);
    RunModalOwnedWindow(hwndDlg, owner);
}

// Creates a crisp 32x32 32-bit ARGB antialiased status badge icon for the tray & window
std::wstring EnsureCachedBrandIconFile() {
    wchar_t localApp[MAX_PATH]{};
    DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", localApp, _countof(localApp));
    if (len == 0 || len >= _countof(localApp)) return L"";

    std::wstring dir = std::wstring(localApp, len) + L"\\saeot";
    CreateDirectoryW(dir.c_str(), nullptr);
    std::wstring icoPath = dir + L"\\saeot.ico";

    HRSRC hRes = FindResourceW(nullptr, MAKEINTRESOURCEW(2), RT_RCDATA);
    if (!hRes) return L"";
    DWORD resSize = SizeofResource(nullptr, hRes);
    HGLOBAL hMem = LoadResource(nullptr, hRes);
    const void* resData = hMem ? LockResource(hMem) : nullptr;
    if (!resData || resSize == 0) return L"";

    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (GetFileAttributesExW(icoPath.c_str(), GetFileExInfoStandard, &fad) &&
        fad.nFileSizeHigh == 0 && fad.nFileSizeLow == resSize) {
        return icoPath;
    }

    HANDLE hFile = CreateFileW(icoPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(hFile, resData, resSize, &written, nullptr);
        CloseHandle(hFile);
        if (written == resSize) return icoPath;
    }
    return L"";
}

// Registers Windows 11 AppUserModelID + per-user display metadata (DisplayName + cached brand .ico)
// so Windows Notification Center / Action Center shows "새옷 (saeot)" + our emerald "옷" emblem
// instead of the raw executable filename "saeot_tray.exe"!
void RegisterProductNotificationIdentity(bool setProcessAumid) {
    if (setProcessAumid) {
        SetCurrentProcessExplicitAppUserModelID(kAppUserModelId);
    }

    std::wstring displayName = i18n::Tr("app.toast.brand");
    if (displayName.empty()) displayName = L"새옷 (saeot)";

    std::wstring iconUri = EnsureCachedBrandIconFile();

    HKEY hKey = nullptr;
    std::wstring subKey = std::wstring(L"Software\\Classes\\AppUserModelId\\") + kAppUserModelId;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, subKey.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) == ERROR_SUCCESS) {
        RegSetValueExW(hKey, L"DisplayName", 0, REG_SZ,
            reinterpret_cast<const BYTE*>(displayName.c_str()),
            static_cast<DWORD>((displayName.size() + 1) * sizeof(wchar_t)));
        if (!iconUri.empty()) {
            RegSetValueExW(hKey, L"IconUri", 0, REG_SZ,
                reinterpret_cast<const BYTE*>(iconUri.c_str()),
                static_cast<DWORD>((iconUri.size() + 1) * sizeof(wchar_t)));
        }
        const wchar_t bgTransparent[] = L"0";
        RegSetValueExW(hKey, L"IconBackgroundColor", 0, REG_SZ,
            reinterpret_cast<const BYTE*>(bgTransparent),
            static_cast<DWORD>(sizeof(bgTransparent)));
        RegCloseKey(hKey);
    }
}

HICON CreateStatusBadgeIcon(COLORREF bgColor, bool isWarning, bool isActive, int S = 32) {
    HDC screenDC = GetDC(nullptr);
    HDC memDC = CreateCompatibleDC(screenDC);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = S;
    bmi.bmiHeader.biHeight      = -S;
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    uint8_t* bits = nullptr;
    HBITMAP hColor = CreateDIBSection(memDC, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits), nullptr, 0);
    HBITMAP hMask  = CreateBitmap(S, S, 1, 1, nullptr);

    HICON result = nullptr;
    if (hColor && bits && hMask) {
        std::memset(bits, 0, static_cast<size_t>(S) * static_cast<size_t>(S) * 4u);
        const uint8_t bgR = GetRValue(bgColor);
        const uint8_t bgG = GetGValue(bgColor);
        const uint8_t bgB = GetBValue(bgColor);

        const float scale = static_cast<float>(S) / 32.0f;
        const float half = 13.5f * scale;
        const float rad  = 7.0f * scale;
        const float cx   = (static_cast<float>(S) - 1.0f) * 0.5f;
        const float cy   = (static_cast<float>(S) - 1.0f) * 0.5f;

        for (int y = 0; y < S; ++y) {
            for (int x = 0; x < S; ++x) {
                float dx = std::fabs(static_cast<float>(x) - cx) - (half - rad);
                float dy = std::fabs(static_cast<float>(y) - cy) - (half - rad);
                float dist = std::sqrt(std::max(dx, 0.0f) * std::max(dx, 0.0f) +
                                       std::max(dy, 0.0f) * std::max(dy, 0.0f)) +
                             std::min(std::max(dx, dy), 0.0f) - rad;
                float alpha = std::clamp(0.5f - dist, 0.0f, 1.0f);
                if (alpha <= 0.0f) continue;

                float shade = 1.05f - 0.12f * (static_cast<float>(y) / static_cast<float>(S));
                uint8_t r = static_cast<uint8_t>(std::clamp(static_cast<int>(bgR * shade), 0, 255));
                uint8_t g = static_cast<uint8_t>(std::clamp(static_cast<int>(bgG * shade), 0, 255));
                uint8_t b = static_cast<uint8_t>(std::clamp(static_cast<int>(bgB * shade), 0, 255));
                uint8_t a = static_cast<uint8_t>(std::lround(alpha * 255.0f));

                uint8_t* p = bits + (y * S + x) * 4;
                p[0] = b; p[1] = g; p[2] = r; p[3] = a;
            }
        }

        auto setWhitePx = [&](int x, int y, uint8_t a = 255) {
            if (x < 0 || x >= S || y < 0 || y >= S) return;
            uint8_t* p = bits + (y * S + x) * 4;
            uint32_t fg = isActive ? 255u : (isWarning ? 255u : 230u);
            uint32_t inv = 255u - a;
            p[0] = static_cast<uint8_t>((fg * a + p[0] * inv) / 255u);
            p[1] = static_cast<uint8_t>((fg * a + p[1] * inv) / 255u);
            p[2] = static_cast<uint8_t>((fg * a + p[2] * inv) / 255u);
            p[3] = std::max(p[3], a);
        };

        if (isWarning) {
            const int x0 = static_cast<int>(std::lround(14.0f * scale));
            const int x1 = static_cast<int>(std::lround(17.0f * scale));
            const int barY0 = static_cast<int>(std::lround(7.0f * scale));
            const int barY1 = static_cast<int>(std::lround(18.0f * scale));
            const int dotY0 = static_cast<int>(std::lround(21.0f * scale));
            const int dotY1 = static_cast<int>(std::lround(24.0f * scale));
            for (int y = barY0; y <= barY1; ++y)
                for (int x = x0; x <= x1; ++x) setWhitePx(x, y);
            for (int y = dotY0; y <= dotY1; ++y)
                for (int x = x0; x <= x1; ++x) setWhitePx(x, y);
        } else {
            // Crisp antialiased Korean "옷" (U+C637) glyph centered inside the SxS badge
            bool glyphDrawn = false;
            HFONT hGlyphFont = CreateFontW(
                -static_cast<int>(std::lround(22.0f * scale)), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                HANGEUL_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Malgun Gothic");
            if (hGlyphFont) {
                HGDIOBJ oldF = SelectObject(memDC, hGlyphFont);
                GLYPHMETRICS gm{};
                MAT2 mat{};
                mat.eM11.value = 1;
                mat.eM22.value = 1;
                DWORD bufSize = GetGlyphOutlineW(memDC, 0xC637u, GGO_GRAY8_BITMAP, &gm, 0, nullptr, &mat);
                if (bufSize > 0 && bufSize != GDI_ERROR && gm.gmBlackBoxX > 0 && gm.gmBlackBoxY > 0) {
                    std::vector<uint8_t> gbuf(bufSize, 0);
                    if (GetGlyphOutlineW(memDC, 0xC637u, GGO_GRAY8_BITMAP, &gm, bufSize, gbuf.data(), &mat) != GDI_ERROR) {
                        const int bw = static_cast<int>(gm.gmBlackBoxX);
                        const int bh = static_cast<int>(gm.gmBlackBoxY);
                        const int stride = (bw + 3) & ~3;
                        const int ox = (S - bw) / 2;
                        const int oy = (S - bh) / 2;
                        for (int gy = 0; gy < bh; ++gy) {
                            for (int gx = 0; gx < bw; ++gx) {
                                uint8_t v = gbuf[static_cast<size_t>(gy) * stride + gx];
                                if (v == 0) continue;
                                // Gentle optical boost so strokes stay solid & legible at 16x16 tray scale
                                float cov = std::clamp(static_cast<float>(v) / 64.0f, 0.0f, 1.0f);
                                float boosted = std::pow(cov, 0.78f);
                                setWhitePx(ox + gx, oy + gy, static_cast<uint8_t>(std::lround(boosted * 255.0f)));
                            }
                        }
                        glyphDrawn = true;
                    }
                }
                SelectObject(memDC, oldF);
                DeleteObject(hGlyphFont);
            }

            if (!glyphDrawn) {
                // Fallback geometric "옷" (ㅇ + ㅗ + ㅅ) if Malgun Gothic is unavailable
                for (int y = 5; y <= 26; ++y) {
                    for (int x = 6; x <= 25; ++x) {
                        float fx = static_cast<float>(x);
                        float fy = static_cast<float>(y);
                        float ringD = std::fabs(std::hypot(fx - 15.5f, fy - 9.2f) - 3.3f);
                        bool stemV  = (x >= 14 && x <= 16 && y >= 13 && y <= 16);
                        bool barH   = (y >= 15 && y <= 17 && x >= 7 && x <= 24);
                        float legD  = 99.0f;
                        if (y >= 19 && y <= 25) {
                            float t = (fy - 19.0f) / 6.0f;
                            legD = std::min(std::fabs(fx - (15.5f - t * 6.0f)),
                                            std::fabs(fx - (15.5f + t * 6.0f)));
                        }
                        float d = std::min(ringD, legD);
                        if (stemV || barH) {
                            setWhitePx(x, y, 255);
                        } else if (d < 1.55f) {
                            float cov = std::clamp((1.55f - d) / 0.85f, 0.0f, 1.0f);
                            setWhitePx(x, y, static_cast<uint8_t>(cov * 255.0f));
                        }
                    }
                }
            }
        }

        ICONINFO ii{};
        ii.fIcon    = TRUE;
        ii.hbmMask  = hMask;
        ii.hbmColor = hColor;
        result = CreateIconIndirect(&ii);
    }

    if (hMask)  DeleteObject(hMask);
    if (hColor) DeleteObject(hColor);
    if (memDC)  DeleteDC(memDC);
    if (screenDC) ReleaseDC(nullptr, screenDC);
    return result ? result : LoadIconW(nullptr, IDI_APPLICATION);
}

bool IsServiceRunning() {
    if (!g_app.shared.IsValid()) {
        g_app.shared.OpenExisting(false);
    }
    if (!g_app.shared.IsValid()) return false;
    LONG pid = g_app.shared.Get()->servicePid;
    return pid > 0 && IsProcessAlive(static_cast<DWORD>(pid));
}

bool IsServiceElevated() {
    if (!g_app.shared.IsValid()) return IsCurrentProcessElevated();
    return g_app.shared.Get()->serviceElevated != 0;
}

TrayVisualState QueryVisualState() {
    if (!IsServiceRunning()) return kVisualStopped;
    if (g_app.shared.Get()->emergencyKill != 0) return kVisualStopped;
    return g_app.shared.IsRenderingActive() ? kVisualActive : kVisualInactive;
}

HICON GetIconForState(TrayVisualState st) {
    switch (st) {
        case kVisualActive:   return g_app.iconActive;
        case kVisualInactive: return g_app.iconInactive;
        default:              return g_app.iconStopped;
    }
}

void LaunchBackgroundServiceIfNeeded() {
    if (IsServiceRunning()) return;
    if (IsNamedMutexPresent(kMutexSvcInstanceName)) {
        // Another launch just started saeot_svc.exe — wait briefly for its shared memory instead of spawning twice!
        for (int i = 0; i < 25; ++i) {
            Sleep(60);
            if (!g_app.shared.IsValid()) g_app.shared.OpenExisting(false);
            if (IsServiceRunning()) return;
        }
    }
    std::wstring svcPath = GetExecutableDirectory() + L"\\saeot_svc.exe";
    if (GetFileAttributesW(svcPath.c_str()) == INVALID_FILE_ATTRIBUTES) return;

    bool launched = false;
    // 1. Primary path (ZERO UAC prompt!): trigger pre-registered elevated Task Scheduler broker
    //    (\saeot\SaeotService) created during installation with least-privilege per-user GRGX SDDL.
    if (StartRegisteredSaeotServiceTask(svcPath)) {
        launched = true;
    } else {
        // 2. Fallback for portable / unregistered runs outside official install
        std::wstring cmd = L"\"" + svcPath + L"\" --daemon";
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, DETACHED_PROCESS, nullptr, nullptr, &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            launched = true;
        } else if (GetLastError() == ERROR_ELEVATION_REQUIRED) {
            SHELLEXECUTEINFOW sei{};
            sei.cbSize       = sizeof(sei);
            sei.lpVerb       = L"runas";
            sei.lpFile       = svcPath.c_str();
            sei.lpParameters = L"--daemon";
            sei.nShow        = SW_HIDE;
            launched = (ShellExecuteExW(&sei) != FALSE);
        }
    }
    if (launched) {
        for (int i = 0; i < 30; ++i) {
            Sleep(60);
            if (!g_app.shared.IsValid()) g_app.shared.OpenExisting(false);
            if (IsServiceRunning()) break;
        }
    }
}

void StopBackgroundServiceCleanly() {
    HANDLE ev = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Local\\SaeotDaemonStopEvent");
    if (ev) {
        SetEvent(ev);
        CloseHandle(ev);
        Sleep(300);
    }
}

void ShowTrayBalloon(const std::wstring& title, const std::wstring& msg, DWORD flags = NIIF_INFO) {
    NOTIFYICONDATAW nid = g_app.nid;
    nid.uFlags = NIF_INFO;
    wcsncpy_s(nid.szInfoTitle, title.c_str(), _TRUNCATE);
    wcsncpy_s(nid.szInfo, msg.c_str(), _TRUNCATE);
    HICON customIcon = ((flags & NIIF_ICON_MASK) == NIIF_WARNING || (flags & NIIF_ICON_MASK) == NIIF_ERROR)
        ? g_app.balloonIconWarn
        : g_app.balloonIconInfo;
    if (customIcon) {
        nid.hBalloonIcon = customIcon;
        nid.dwInfoFlags  = NIIF_USER | NIIF_LARGE_ICON;
    } else {
        nid.dwInfoFlags  = flags;
    }
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

std::wstring BuildTrayTooltip(TrayVisualState st) {
    if (st == kVisualActive) {
        std::wstring pName = PresetToName(static_cast<SaeotPreset>(g_app.editingCfg.preset));
        std::wstring priv  = IsServiceElevated() ? i18n::Tr("tray.priv.admin") : i18n::Tr("tray.priv.user");
        return i18n::TrFmt("tray.tip.active", pName.c_str(), priv.c_str());
    }
    if (st == kVisualInactive) {
        return i18n::Tr("tray.tip.inactive");
    }
    return i18n::Tr("tray.tip.stopped");
}

bool EnsureTrayIconAdded() {
    if (!g_app.hwndTray || !IsWindow(g_app.hwndTray)) return false;

    TrayVisualState st = QueryVisualState();
    g_app.lastVisualState = st;

    g_app.nid = {};
    g_app.nid.cbSize           = sizeof(g_app.nid);
    g_app.nid.hWnd             = g_app.hwndTray;
    g_app.nid.uID              = kTrayIconId;
    g_app.nid.uFlags           = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_app.nid.uCallbackMessage = WM_TRAYICON;
    g_app.nid.hIcon            = GetIconForState(st);
    wcsncpy_s(g_app.nid.szTip, BuildTrayTooltip(st).c_str(), _TRUNCATE);

    if (Shell_NotifyIconW(NIM_ADD, &g_app.nid)) {
        g_app.trayIconAdded = true;
        KillTimer(g_app.hwndTray, kTrayRetryTimerId);
        return true;
    }

    // At Windows logon via Task Scheduler, explorer.exe's taskbar (Shell_TrayWnd) may not exist yet.
    // Keep retrying every 500ms (and also listen for WM_TASKBARCREATED) until registration succeeds!
    g_app.trayIconAdded = false;
    SetTimer(g_app.hwndTray, kTrayRetryTimerId, 500, nullptr);
    return false;
}

void UpdateTrayIconAndTitle() {
    TrayVisualState st = QueryVisualState();
    g_app.lastVisualState = st;

    std::wstring tip = BuildTrayTooltip(st);
    g_app.nid.hIcon = GetIconForState(st);
    wcsncpy_s(g_app.nid.szTip, tip.c_str(), _TRUNCATE);

    if (!g_app.trayIconAdded) {
        EnsureTrayIconAdded();
    } else {
        NOTIFYICONDATAW nid = g_app.nid;
        nid.uFlags = NIF_ICON | NIF_TIP;
        if (!Shell_NotifyIconW(NIM_MODIFY, &nid)) {
            g_app.trayIconAdded = false;
            EnsureTrayIconAdded();
        }
    }

    if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
        HICON wIcon = GetIconForState(st);
        SendMessageW(g_app.hwndPreview, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(wIcon));
        SendMessageW(g_app.hwndPreview, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(wIcon));

        std::wstring winTitle;
        if (st == kVisualActive) {
            std::wstring pName = PresetToName(static_cast<SaeotPreset>(g_app.editingCfg.preset));
            winTitle = i18n::TrFmt("app.title.active", pName.c_str());
        } else if (st == kVisualInactive) {
            winTitle = i18n::Tr("app.title.inactive");
        } else {
            winTitle = i18n::Tr("app.title.stopped");
        }
        SetWindowTextW(g_app.hwndPreview, winTitle.c_str());
    }
}

void PopulateLocalizedControlStrings(HWND hwnd);
void SyncPreviewControls(HWND hwnd);

enum class RevertNotifyMode {
    kPause,
    kEmergency,
    kStopAll
};

void TriggerInstantRevertToNative(RevertNotifyMode mode) {
    const bool isEmergency = (mode == RevertNotifyMode::kEmergency || mode == RevertNotifyMode::kStopAll);
    g_app.generalSettings.enabled = false;
    SaveEnabledStateToIni(false);
    if (g_app.shared.IsValid()) {
        if (isEmergency) g_app.shared.TriggerEmergencyKill();
        else             g_app.shared.SetEnabled(false);
    }
    NativeRegistryGuard::RestoreNativeWindowsSettings();
    BroadcastSystemFontRefresh();
    UpdateTrayIconAndTitle();

    if (mode == RevertNotifyMode::kEmergency) {
        LogMessage(L"Tray", L"Emergency Kill triggered. Reverted to native Windows rendering.");
        ShowTrayBalloon(i18n::Tr("balloon.kill.title"), i18n::Tr("balloon.kill.msg"), NIIF_WARNING);
    } else if (mode == RevertNotifyMode::kStopAll) {
        LogMessage(L"Tray", L"Full shutdown requested. Stopping background engine and tray.");
        ShowTrayBalloon(i18n::Tr("balloon.stop_all.title"), i18n::Tr("balloon.stop_all.msg"), NIIF_INFO);
    } else {
        ShowTrayBalloon(i18n::Tr("balloon.off.title"), i18n::Tr("balloon.off.msg"), NIIF_INFO);
    }
    if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
        SyncPreviewControls(g_app.hwndPreview);
        InvalidateRect(g_app.hwndPreview, nullptr, TRUE);
    }
}

void EnableMacOSRendering() {
    g_app.generalSettings.enabled = true;
    PersistCurrentSettings();
    LaunchBackgroundServiceIfNeeded();
    if (!g_app.shared.IsValid()) {
        g_app.shared.CreateOrOpen(false);
    }
    if (g_app.shared.IsValid()) {
        g_app.shared.UpdateConfig(g_app.editingCfg);
        g_app.shared.SetTraceLogEnabled(g_app.generalSettings.enableTraceLog);
        g_app.shared.SetChromiumBoostMode(g_app.generalSettings.chromiumBoostMode);
        g_app.shared.SetEnabled(true);
    }
    if (g_app.editingCfg.forceDisableClearType) {
        NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(g_app.editingCfg, g_app.generalSettings.chromiumBoostMode);
    }
    BroadcastSystemFontRefresh();
    UpdateTrayIconAndTitle();

    if (IsServiceRunning()) {
        ShowTrayBalloon(
            i18n::Tr("balloon.active.title"),
            IsServiceElevated() ? i18n::Tr("balloon.active.admin") : i18n::Tr("balloon.active.user"),
            NIIF_INFO);
    } else {
        ShowTrayBalloon(
            i18n::Tr("balloon.svc_fail.title"),
            i18n::Tr("balloon.svc_fail.msg"),
            NIIF_WARNING);
    }

    if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
        SyncPreviewControls(g_app.hwndPreview);
        InvalidateRect(g_app.hwndPreview, nullptr, TRUE);
    }
}

void PerformResetToDefaults(bool showNotification) {
    g_app.editingCfg = ResetConfigToDefaults(true);
    g_app.generalSettings.chromiumBoostMode = kChromiumBoostOff;
    g_app.previewDirty = true;
    if (g_app.shared.IsValid()) {
        g_app.shared.UpdateConfig(g_app.editingCfg);
        g_app.shared.SetChromiumBoostMode(g_app.generalSettings.chromiumBoostMode);
    }
    if (QueryVisualState() == kVisualActive && g_app.editingCfg.forceDisableClearType) {
        NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(g_app.editingCfg, g_app.generalSettings.chromiumBoostMode);
    }
    BroadcastSystemFontRefresh();
    UpdateTrayIconAndTitle();
    if (showNotification) {
        ShowTrayBalloon(i18n::Tr("balloon.reset.title"), i18n::Tr("balloon.reset.msg"), NIIF_INFO);
    }
    if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
        SyncPreviewControls(g_app.hwndPreview);
        InvalidateRect(g_app.hwndPreview, nullptr, TRUE);
    }
}

bool LoadPreviewFont() {
    if (g_app.previewFaceKey != 0) return true;
    g_app.previewEngine.Initialize();

    const wchar_t* candidates[] = {
        L"C:\\Windows\\Fonts\\malgun.ttf",
        L"C:\\Windows\\Fonts\\segoeui.ttf",
        L"C:\\Windows\\Fonts\\arial.ttf"
    };
    for (const wchar_t* p : candidates) {
        if (GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES) {
            uint64_t key = ComputeFontKeyHash(p, wcslen(p) * sizeof(wchar_t), 0xA11CE01ULL);
            if (g_app.previewEngine.LoadFaceFromFile(key, p, 0)) {
                g_app.previewFaceKey = key;
                return true;
            }
        }
    }
    return false;
}

void RebuildPreviewBitmapIfNeeded(int panelW, int panelH, UINT dpi) {
    if (!g_app.previewDirty && g_app.cachedPreviewW == panelW && g_app.cachedPreviewH == panelH &&
        g_app.cachedPreviewDpi == dpi && !g_app.cachedPreviewBgra.empty()) {
        return;
    }

    g_app.cachedPreviewW = panelW;
    g_app.cachedPreviewH = panelH;
    g_app.cachedPreviewDpi = dpi;
    g_app.cachedPreviewBgra.assign(static_cast<size_t>(panelW) * static_cast<size_t>(panelH) * 4u, 255);
    const int halfW = panelW / 2;
    const float dpiScale = static_cast<float>(dpi > 0 ? dpi : 96u) / 96.0f;

    for (int y = 0; y < panelH; ++y) {
        uint8_t* row = g_app.cachedPreviewBgra.data() + static_cast<size_t>(y) * static_cast<size_t>(panelW) * 4u;
        for (int x = 0; x < panelW; ++x) {
            uint8_t* p = row + static_cast<size_t>(x) * 4u;
            if (x < halfW) {
                p[0] = 255; p[1] = 255; p[2] = 255; p[3] = 255;
            } else {
                p[0] = 30;  p[1] = 28;  p[2] = 28;  p[3] = 255;
            }
        }
    }

    if (LoadPreviewFont()) {
        g_app.previewEngine.UpdateConfig(g_app.editingCfg, 0);

        std::wstring title = i18n::Tr("gui.preview.title");
        const wchar_t* line1 = L"새옷 (saeot) 다람쥐 헌 쳇바퀴에 타고파 \U0001F600\U0001F680\U0001F34E\u2728\u2764\uFE0F";
        const wchar_t* line2 = L"The quick brown fox jumps over the lazy dog 0123456789";
        const wchar_t* line3 = L"const auto font = saeot::macOS(FreeType, /*ClearType=*/false); \U0001F389";

        auto drawSide = [&](float offsetX, uint8_t r, uint8_t g, uint8_t b) {
            g_app.previewEngine.RenderStringToBGRA(g_app.previewFaceKey, title.c_str(), title.size(), 12.0f * dpiScale, kSynthBold,
                offsetX + 14.0f * dpiScale, 25.0f * dpiScale, r, g, b, g_app.cachedPreviewBgra.data(), panelW, panelH, panelW * 4);
            g_app.previewEngine.RenderStringToBGRA(g_app.previewFaceKey, line1, wcslen(line1), 16.5f * dpiScale, kSynthNone,
                offsetX + 14.0f * dpiScale, 62.0f * dpiScale, r, g, b, g_app.cachedPreviewBgra.data(), panelW, panelH, panelW * 4);
            g_app.previewEngine.RenderStringToBGRA(g_app.previewFaceKey, line2, wcslen(line2), 13.5f * dpiScale, kSynthNone,
                offsetX + 14.0f * dpiScale, 99.0f * dpiScale, r, g, b, g_app.cachedPreviewBgra.data(), panelW, panelH, panelW * 4);
            g_app.previewEngine.RenderStringToBGRA(g_app.previewFaceKey, line3, wcslen(line3), 12.0f * dpiScale, kSynthNone,
                offsetX + 14.0f * dpiScale, 134.0f * dpiScale, r, g, b, g_app.cachedPreviewBgra.data(), panelW, panelH, panelW * 4);
        };

        drawSide(0.0f, 24, 24, 28);
        drawSide(static_cast<float>(halfW), 242, 242, 247);
    }

    g_app.previewDirty = false;
}

void PopulateLocalizedControlStrings(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) return;

    SetDlgItemTextW(hwnd, kCtrlPresetLabel,      i18n::Tr("gui.lbl.style").c_str());
    SetDlgItemTextW(hwnd, kCtrlPixelModeLabel,   i18n::Tr("gui.lbl.pixel").c_str());
    SetDlgItemTextW(hwnd, kCtrlHintingLabel,     i18n::Tr("gui.lbl.hinting").c_str());
    SetDlgItemTextW(hwnd, kCtrlSubpixelLabel,    i18n::Tr("gui.lbl.subpixel").c_str());
    SetDlgItemTextW(hwnd, kCtrlLcdFilterLabel,   i18n::Tr("gui.lbl.lcdfilter").c_str());
    SetDlgItemTextW(hwnd, kCtrlLangLabel,        i18n::Tr("gui.lbl.language").c_str());
    SetDlgItemTextW(hwnd, kCtrlThemeLabel,         i18n::Tr("gui.lbl.theme").c_str());
    SetDlgItemTextW(hwnd, kCtrlChromiumBoostLabel, i18n::Tr("gui.lbl.chromium_boost").c_str());
    SetDlgItemTextW(hwnd, kCtrlUpdateChannelLabel, i18n::Tr("gui.lbl.update_channel").c_str());
    SetDlgItemTextW(hwnd, kCtrlColorEmojiChk,    i18n::Tr("gui.chk.color_emoji").c_str());
    SetDlgItemTextW(hwnd, kCtrlTitlebarEmojiChk, i18n::Tr("gui.chk.titlebar_emoji").c_str());
    SetDlgItemTextW(hwnd, kCtrlIgnoreEbdtChk,    i18n::Tr("gui.chk.ignore_ebdt").c_str());
    SetDlgItemTextW(hwnd, kCtrlApplyToTrayChk,   i18n::Tr("gui.chk.apply_to_tray").c_str());
    SetDlgItemTextW(hwnd, kCtrlTraceLogChk,      i18n::Tr("gui.chk.trace_log").c_str());
    SetDlgItemTextW(hwnd, kCtrlEbdtRefreshBtn,   i18n::Tr("gui.ebdt.btn_refresh").c_str());
    SetDlgItemTextW(hwnd, kCtrlEbdtStatusBtn,    i18n::Tr("gui.ebdt.btn_status").c_str());
    SetDlgItemTextW(hwnd, kCtrlDiagLogBtn,       i18n::Tr("gui.diag.btn_log").c_str());
    {
        std::lock_guard<std::mutex> lock(g_app.updateMutex);
        std::wstring updTxt = (g_app.hasCachedUpdate && g_app.cachedUpdate.updateAvailable)
            ? i18n::TrFmt("gui.upd.btn_avail", g_app.cachedUpdate.latestVersion.c_str())
            : i18n::Tr("gui.upd.btn_check");
        SetDlgItemTextW(hwnd, kCtrlUpdateBtn, updTxt.c_str());
    }
    SetDlgItemTextW(hwnd, kCtrlTermsBtn,         i18n::Tr("gui.diag.btn_terms").c_str());
    SetDlgItemTextW(hwnd, kCtrlApplyBtn,         i18n::Tr("gui.btn.apply").c_str());
    SetDlgItemTextW(hwnd, kCtrlResetBtn,         i18n::Tr("gui.btn.reset").c_str());
    SetDlgItemTextW(hwnd, kCtrlRevertBtn,        i18n::Tr("gui.btn.revert").c_str());

    auto refillCombo = [&](int id, const std::vector<std::wstring>& items) {
        HWND c = GetDlgItem(hwnd, id);
        if (!c) return;
        SendMessageW(c, CB_RESETCONTENT, 0, 0);
        for (const auto& s : items) {
            SendMessageW(c, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s.c_str()));
        }
    };

    refillCombo(kCtrlPresetCombo, {
        i18n::Tr("preset.classic_grayscale"),
        i18n::Tr("preset.sequoia"), i18n::Tr("preset.light"),
        i18n::Tr("preset.strong"),  i18n::Tr("preset.classic"),
        i18n::Tr("preset.custom")
    });
    refillCombo(kCtrlPixelModeCombo, {
        i18n::Tr("pixel.grayscale"), i18n::Tr("pixel.rgb"),
        i18n::Tr("pixel.bgr"),       i18n::Tr("pixel.aliased")
    });
    refillCombo(kCtrlHintingCombo, {
        i18n::Tr("hinting.none"), i18n::Tr("hinting.light"), i18n::Tr("hinting.normal")
    });
    refillCombo(kCtrlSubpixelCombo, {
        i18n::Tr("subpixel.1"), i18n::Tr("subpixel.2"),
        i18n::Tr("subpixel.4"), i18n::Tr("subpixel.8")
    });
    refillCombo(kCtrlLcdFilterCombo, {
        i18n::Tr("lcdfilter.light"), i18n::Tr("lcdfilter.default"), i18n::Tr("lcdfilter.none")
    });

    g_app.langList = i18n::GetAvailableLanguages();
    std::vector<std::wstring> langItems;
    langItems.push_back(i18n::Tr("lang.auto"));
    for (const auto& l : g_app.langList) {
        langItems.push_back(l.displayName);
    }
    refillCombo(kCtrlLangCombo, langItems);
    refillCombo(kCtrlThemeCombo, {
        i18n::Tr("theme.auto"),
        i18n::Tr("theme.light"),
        i18n::Tr("theme.dark")
    });
    refillCombo(kCtrlChromiumBoostCombo, {
        i18n::Tr("chromium_boost.off"),
        i18n::Tr("chromium_boost.hanja"),
        i18n::Tr("chromium_boost.all")
    });
    refillCombo(kCtrlUpdateChannelCombo, {
        i18n::Tr("channel.release"),
        i18n::Tr("channel.beta")
    });
}

void SyncPreviewControls(HWND hwnd) {
    SendDlgItemMessageW(hwnd, kCtrlPresetCombo, CB_SETCURSEL, static_cast<WPARAM>(PresetToComboIndex(g_app.editingCfg.preset)), 0);
    SendDlgItemMessageW(hwnd, kCtrlPixelModeCombo, CB_SETCURSEL, static_cast<WPARAM>(PixelModeToComboIndex(g_app.editingCfg.renderMode)), 0);
    SendDlgItemMessageW(hwnd, kCtrlHintingCombo, CB_SETCURSEL, static_cast<WPARAM>(g_app.editingCfg.hintingMode), 0);
    SendDlgItemMessageW(hwnd, kCtrlSubpixelCombo, CB_SETCURSEL, static_cast<WPARAM>(SubpixelPhasesToComboIndex(g_app.editingCfg.subpixelPhases)), 0);
    SendDlgItemMessageW(hwnd, kCtrlLcdFilterCombo, CB_SETCURSEL, static_cast<WPARAM>(g_app.editingCfg.lcdFilterMode), 0);

    // Language combo selection (0 = auto, 1..N = g_app.langList)
    int langSel = 0;
    std::wstring pref = i18n::GetLanguagePreference();
    if (pref != L"auto") {
        for (size_t i = 0; i < g_app.langList.size(); ++i) {
            if (_wcsicmp(g_app.langList[i].code.c_str(), pref.c_str()) == 0) {
                langSel = static_cast<int>(i + 1);
                break;
            }
        }
    }
    SendDlgItemMessageW(hwnd, kCtrlLangCombo, CB_SETCURSEL, static_cast<WPARAM>(langSel), 0);
    SendDlgItemMessageW(hwnd, kCtrlThemeCombo, CB_SETCURSEL, static_cast<WPARAM>(UiThemeToComboIndex(g_app.generalSettings.uiTheme)), 0);
    SendDlgItemMessageW(hwnd, kCtrlChromiumBoostCombo, CB_SETCURSEL, static_cast<WPARAM>(static_cast<uint32_t>(g_app.generalSettings.chromiumBoostMode)), 0);
    SendDlgItemMessageW(hwnd, kCtrlUpdateChannelCombo, CB_SETCURSEL, static_cast<WPARAM>(static_cast<uint32_t>(g_app.generalSettings.updateChannel)), 0);

    const bool lcdActive = IsLcdRenderMode(g_app.editingCfg.renderMode);
    EnableWindow(GetDlgItem(hwnd, kCtrlLcdFilterCombo), lcdActive ? TRUE : FALSE);
    EnableWindow(GetDlgItem(hwnd, kCtrlSubpixelCombo), g_app.editingCfg.renderMode != kRenderModeAliasedMono ? TRUE : FALSE);
    EnableWindow(GetDlgItem(hwnd, kCtrlStemSlider), g_app.editingCfg.renderMode != kRenderModeAliasedMono ? TRUE : FALSE);

    SendDlgItemMessageW(hwnd, kCtrlColorEmojiChk, BM_SETCHECK, g_app.editingCfg.enableColorEmoji ? BST_CHECKED : BST_UNCHECKED, 0);
    SendDlgItemMessageW(hwnd, kCtrlTitlebarEmojiChk, BM_SETCHECK, g_app.editingCfg.enableTitlebarEmoji ? BST_CHECKED : BST_UNCHECKED, 0);
    SendDlgItemMessageW(hwnd, kCtrlIgnoreEbdtChk, BM_SETCHECK, g_app.editingCfg.ignoreEmbeddedBitmaps ? BST_CHECKED : BST_UNCHECKED, 0);
    SendDlgItemMessageW(hwnd, kCtrlApplyToTrayChk, BM_SETCHECK, g_app.generalSettings.applyToTray ? BST_CHECKED : BST_UNCHECKED, 0);
    SendDlgItemMessageW(hwnd, kCtrlTraceLogChk, BM_SETCHECK, g_app.generalSettings.enableTraceLog ? BST_CHECKED : BST_UNCHECKED, 0);

    SendDlgItemMessageW(hwnd, kCtrlStemSlider, TBM_SETPOS, TRUE, static_cast<LPARAM>(std::lround(g_app.editingCfg.stemDarkeningStrength * 100.0f)));
    SendDlgItemMessageW(hwnd, kCtrlGammaSlider, TBM_SETPOS, TRUE, static_cast<LPARAM>(std::lround(g_app.editingCfg.gamma * 100.0f)));
    SendDlgItemMessageW(hwnd, kCtrlContrastSlider, TBM_SETPOS, TRUE, static_cast<LPARAM>(std::lround(g_app.editingCfg.darkTextContrast * 100.0f)));
    SendDlgItemMessageW(hwnd, kCtrlDarkContrastSlider, TBM_SETPOS, TRUE, static_cast<LPARAM>(std::lround(g_app.editingCfg.lightTextContrast * 100.0f)));

    SetDlgItemTextW(hwnd, kCtrlStemLabel,         i18n::TrFmt("gui.sld.stem", g_app.editingCfg.stemDarkeningStrength).c_str());
    SetDlgItemTextW(hwnd, kCtrlGammaLabel,        i18n::TrFmt("gui.sld.gamma", g_app.editingCfg.gamma).c_str());
    SetDlgItemTextW(hwnd, kCtrlContrastLabel,     i18n::TrFmt("gui.sld.contrast", g_app.editingCfg.darkTextContrast).c_str());
    SetDlgItemTextW(hwnd, kCtrlDarkContrastLabel, i18n::TrFmt("gui.sld.dark_contrast", g_app.editingCfg.lightTextContrast).c_str());

    TrayVisualState st = QueryVisualState();
    if (st == kVisualActive) {
        SetDlgItemTextW(hwnd, kCtrlToggleBtn, i18n::Tr("gui.btn.turn_off").c_str());
    } else if (st == kVisualInactive) {
        SetDlgItemTextW(hwnd, kCtrlToggleBtn, i18n::Tr("gui.btn.turn_on").c_str());
    } else {
        SetDlgItemTextW(hwnd, kCtrlToggleBtn, i18n::Tr("gui.btn.start_on").c_str());
    }
}

void PaintControlWindow(HWND hwnd, HDC hdc) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const UINT dpi = ComputeEffectivePanelDpi(hwnd, GetDpiForWindow(hwnd));
    const int margin = ScaleDpi(18, dpi);
    const int contentW = std::max<int>(ScaleDpi(480, dpi), static_cast<int>(rc.right - rc.left) - margin * 2);

    UiPalette pal = GetActiveUiPalette(g_app.uiDarkMode);
    TrayVisualState st = QueryVisualState();
    CardTone bannerTone = CardTone::Amber;
    std::wstring statusHeadline = i18n::Tr("gui.banner.stopped");

    if (st == kVisualActive) {
        bannerTone = CardTone::Emerald;
        statusHeadline = i18n::Tr("gui.banner.active");
    } else if (st == kVisualInactive) {
        bannerTone = CardTone::Slate;
        statusHeadline = i18n::Tr("gui.banner.inactive");
    }
    SemanticCardColors bCard = GetSemanticCardColors(bannerTone, g_app.uiDarkMode);
    COLORREF bannerBg     = bCard.bg;
    COLORREF bannerBorder = bCard.border;
    COLORREF dotColor     = bCard.dot;
    COLORREF titleCol     = bCard.title;

    const int bannerTop = ScaleDpi(14, dpi);
    const int bannerH   = ScaleDpi(78, dpi);
    HBRUSH bBrush = CreateSolidBrush(bannerBg);
    HPEN   bPen   = CreatePen(PS_SOLID, 1, bannerBorder);
    HGDIOBJ oldBr = SelectObject(hdc, bBrush);
    HGDIOBJ oldPn = SelectObject(hdc, bPen);
    RoundRect(hdc, margin, bannerTop, margin + contentW, bannerTop + bannerH, ScaleDpi(10, dpi), ScaleDpi(10, dpi));
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPn);
    DeleteObject(bBrush);
    DeleteObject(bPen);

    HBRUSH dotBrush = CreateSolidBrush(dotColor);
    HPEN   dotPen   = CreatePen(PS_SOLID, 1, dotColor);
    oldBr = SelectObject(hdc, dotBrush);
    oldPn = SelectObject(hdc, dotPen);
    Ellipse(hdc, margin + ScaleDpi(16, dpi), bannerTop + ScaleDpi(14, dpi), margin + ScaleDpi(28, dpi), bannerTop + ScaleDpi(26, dpi));
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPn);
    DeleteObject(dotBrush);
    DeleteObject(dotPen);

    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ oldFont = SelectObject(hdc, g_app.uiBoldFont ? g_app.uiBoldFont : GetStockObject(DEFAULT_GUI_FONT));

    // Top-right corner version pill inside the status banner
    std::wstring verBadge = i18n::TrFmt(kAppIsBetaBuild ? "gui.banner.version_beta" : "gui.banner.version", kAppVersionW);
    SelectObject(hdc, g_app.uiFont ? g_app.uiFont : GetStockObject(DEFAULT_GUI_FONT));
    SIZE verSz{};
    GetTextExtentPoint32W(hdc, verBadge.c_str(), static_cast<int>(verBadge.size()), &verSz);
    const int verPadX = ScaleDpi(10, dpi);
    const int verPillW = verSz.cx + verPadX * 2;
    const int verPillH = ScaleDpi(22, dpi);
    const int verRight = margin + contentW - ScaleDpi(12, dpi);
    const int verLeft  = verRight - verPillW;
    const int verTop   = bannerTop + ScaleDpi(9, dpi);
    {
        HBRUSH vBr = CreateSolidBrush(pal.pillBg);
        HPEN   vPn = CreatePen(PS_SOLID, 1, bannerBorder);
        HGDIOBJ ob = SelectObject(hdc, vBr);
        HGDIOBJ op = SelectObject(hdc, vPn);
        RoundRect(hdc, verLeft, verTop, verRight, verTop + verPillH, ScaleDpi(10, dpi), ScaleDpi(10, dpi));
        SelectObject(hdc, ob);
        SelectObject(hdc, op);
        DeleteObject(vBr);
        DeleteObject(vPn);

        SetTextColor(hdc, titleCol);
        RECT verRc{ verLeft, verTop, verRight, verTop + verPillH };
        DrawTextW(hdc, verBadge.c_str(), -1, &verRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    SelectObject(hdc, g_app.uiBoldFont ? g_app.uiBoldFont : GetStockObject(DEFAULT_GUI_FONT));
    SetTextColor(hdc, titleCol);
    RECT headRc{ margin + ScaleDpi(36, dpi), bannerTop + ScaleDpi(8, dpi), verLeft - ScaleDpi(10, dpi), bannerTop + ScaleDpi(32, dpi) };
    DrawTextW(hdc, statusHeadline.c_str(), -1, &headRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    SelectObject(hdc, g_app.uiFont ? g_app.uiFont : GetStockObject(DEFAULT_GUI_FONT));
    SetTextColor(hdc, pal.subText);
    std::wstring subLine;
    if (st == kVisualActive && g_app.shared.IsValid()) {
        auto* s = g_app.shared.Get();
        std::wstring mName = RenderModeToName(static_cast<SaeotRenderMode>(s->config.renderMode));
        std::wstring pStr  = IsServiceElevated() ? i18n::Tr("tray.priv.admin_full") : i18n::Tr("tray.priv.user_short");
        subLine = i18n::TrFmt("gui.sub.active", mName.c_str(), pStr.c_str(), s->activeHookedProcesses);
    } else if (st == kVisualInactive) {
        std::wstring pStr = IsServiceElevated() ? i18n::Tr("tray.priv.admin") : i18n::Tr("tray.priv.user");
        subLine = i18n::TrFmt("gui.sub.inactive", pStr.c_str());
    } else {
        subLine = i18n::Tr("gui.sub.stopped");
    }
    RECT subRc{ margin + ScaleDpi(36, dpi), bannerTop + ScaleDpi(32, dpi), margin + contentW - ScaleDpi(14, dpi), bannerTop + ScaleDpi(52, dpi) };
    DrawTextW(hdc, subLine.c_str(), -1, &subRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    // Line 3: Official Installation Path Verification Indicator
    {
        DWORD svcPid = 0;
        if (st != kVisualStopped && g_app.shared.IsValid() && g_app.shared.Get()->servicePid > 0) {
            svcPid = static_cast<DWORD>(g_app.shared.Get()->servicePid);
        }
        const SaeotInstallStatus inst = QuerySaeotInstallStatus(svcPid);
        std::wstring instLine;
        COLORREF instCol = g_app.uiDarkMode ? RGB(253, 224, 71) : RGB(146, 64, 14);
        if (inst.hasOfficialInstallRecord && inst.runningFromInstalledPath &&
            (svcPid == 0 || inst.serviceFromInstalledPath)) {
            instCol  = g_app.uiDarkMode ? RGB(110, 231, 183) : RGB(6, 95, 70);
            instLine = i18n::TrFmt("gui.install.verified", inst.registeredInstallDir.c_str());
        } else if (inst.hasOfficialInstallRecord && inst.runningFromInstalledPath && !inst.serviceFromInstalledPath) {
            instCol  = g_app.uiDarkMode ? RGB(251, 191, 36) : RGB(180, 83, 9);
            instLine = i18n::TrFmt("gui.install.svc_mismatch", inst.serviceExecDir.c_str(), inst.registeredInstallDir.c_str());
        } else if (inst.hasOfficialInstallRecord) {
            instCol  = g_app.uiDarkMode ? RGB(251, 191, 36) : RGB(180, 83, 9);
            instLine = i18n::TrFmt("gui.install.mismatch", inst.currentExecDir.c_str(), inst.registeredInstallDir.c_str());
        } else {
            instCol  = pal.mutedText;
            instLine = i18n::TrFmt("gui.install.portable", inst.currentExecDir.c_str());
        }
        SetTextColor(hdc, instCol);
        RECT instRc{ margin + ScaleDpi(36, dpi), bannerTop + ScaleDpi(52, dpi), margin + contentW - ScaleDpi(14, dpi), bannerTop + ScaleDpi(72, dpi) };
        DrawTextW(hdc, instLine.c_str(), -1, &instRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    const int previewTop = bannerTop + bannerH + ScaleDpi(12, dpi);
    const int previewH   = ScaleDpi(156, dpi);
    RebuildPreviewBitmapIfNeeded(contentW, previewH, dpi);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = contentW;
    bmi.bmiHeader.biHeight      = -previewH;
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    StretchDIBits(hdc, margin, previewTop, contentW, previewH, 0, 0, contentW, previewH,
                  g_app.cachedPreviewBgra.data(), &bmi, DIB_RGB_COLORS, SRCCOPY);

    HPEN borderPen = CreatePen(PS_SOLID, 1, pal.border);
    oldPn = SelectObject(hdc, borderPen);
    oldBr = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, margin, previewTop, margin + contentW, previewTop + previewH);
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPn);
    DeleteObject(borderPen);

    // EBDT Per-Font Mirror Status Confirmation Indicator Bar (Row 4.5, below checkboxes)
    if (!g_app.ebdtSummaryLoaded) {
        RefreshEbdtMirrorStatus(true);
    }
    const size_t ebdtTotal  = g_app.ebdtSummary.totalFonts;
    const size_t ebdtValid  = g_app.ebdtSummary.validCount;
    const bool ebdtOptionOn = (g_app.editingCfg.ignoreEmbeddedBitmaps != 0);
    const bool ebdtEffective = (st == kVisualActive) && ebdtOptionOn;
    const LONG64 ebdtHits   = g_app.shared.IsValid() ? g_app.shared.Get()->totalEbdtMirrorRedirects : 0LL;

    CardTone indTone = CardTone::Slate;
    std::wstring indMsg;

    if (ebdtTotal == 0) {
        indMsg = i18n::Tr("gui.ebdt.ind_empty");
    } else if (ebdtValid < ebdtTotal) {
        indTone = CardTone::Amber;
        indMsg  = i18n::TrFmt("gui.ebdt.ind_warn", ebdtValid, ebdtTotal);
    } else if (ebdtEffective) {
        indTone = CardTone::Emerald;
        indMsg  = (ebdtHits > 0)
            ? i18n::TrFmt("gui.ebdt.ind_valid_hits", ebdtValid, ebdtTotal, ebdtHits)
            : i18n::TrFmt("gui.ebdt.ind_valid_active", ebdtValid, ebdtTotal);
    } else {
        indMsg = i18n::TrFmt("gui.ebdt.ind_standby", ebdtValid, ebdtTotal);
    }
    SemanticCardColors iCard = GetSemanticCardColors(indTone, g_app.uiDarkMode);
    COLORREF indBg     = iCard.bg;
    COLORREF indBorder = iCard.border;
    COLORREF indDot    = iCard.dot;
    COLORREF indText   = iCard.title;

    const int indTop = ScaleDpi(272 + 215, dpi);
    const int indH   = ScaleDpi(30, dpi);
    const int indLeft = ScaleDpi(20, dpi);
    const int indRight = ScaleDpi(600, dpi);

    HBRUSH iBrush = CreateSolidBrush(indBg);
    HPEN   iPen   = CreatePen(PS_SOLID, 1, indBorder);
    oldBr = SelectObject(hdc, iBrush);
    oldPn = SelectObject(hdc, iPen);
    RoundRect(hdc, indLeft, indTop, indRight, indTop + indH, ScaleDpi(8, dpi), ScaleDpi(8, dpi));
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPn);
    DeleteObject(iBrush);
    DeleteObject(iPen);

    HBRUSH iDotBr = CreateSolidBrush(indDot);
    HPEN   iDotPn = CreatePen(PS_SOLID, 1, indDot);
    oldBr = SelectObject(hdc, iDotBr);
    oldPn = SelectObject(hdc, iDotPn);
    Ellipse(hdc, indLeft + ScaleDpi(11, dpi), indTop + ScaleDpi(11, dpi), indLeft + ScaleDpi(21, dpi), indTop + ScaleDpi(21, dpi));
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPn);
    DeleteObject(iDotBr);
    DeleteObject(iDotPn);

    SelectObject(hdc, g_app.uiFont ? g_app.uiFont : GetStockObject(DEFAULT_GUI_FONT));
    SetTextColor(hdc, indText);
    RECT indRc{ indLeft + ScaleDpi(28, dpi), indTop + ScaleDpi(2, dpi), indRight - ScaleDpi(8, dpi), indTop + indH - ScaleDpi(2, dpi) };
    DrawTextW(hdc, indMsg.c_str(), -1, &indRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    // Compatibility & Rendering Diagnostic Failure Alert Bar (Row 4.75)
    if (!g_app.diagStatusLoaded) {
        RefreshDiagFailureStatus(false);
    }
    const bool hasDiagAlert = (g_app.diagFailureCount > 0);
    SemanticCardColors dCard = GetSemanticCardColors(hasDiagAlert ? CardTone::Red : CardTone::Slate, g_app.uiDarkMode);
    COLORREF diagBg     = hasDiagAlert ? dCard.bg     : pal.surfaceBg;
    COLORREF diagBorder = hasDiagAlert ? dCard.border : pal.border;
    COLORREF diagDot    = hasDiagAlert ? dCard.dot    : pal.mutedText;
    COLORREF diagText   = hasDiagAlert ? dCard.title  : pal.subText;
    std::wstring diagMsg;
    if (hasDiagAlert) {
        std::wstring dProc = g_app.lastDiagProc.empty() ? L"unknown" : g_app.lastDiagProc;
        std::wstring dEvt  = g_app.lastDiagEvent.empty() ? L"failure" : g_app.lastDiagEvent;
        diagMsg = i18n::TrFmt("gui.diag.ind_alert", g_app.diagFailureCount, dProc.c_str(), dEvt.c_str());
    } else {
        diagMsg = i18n::Tr("gui.diag.ind_ok");
    }

    const int diagTop   = ScaleDpi(272 + 251, dpi);
    const int diagRight = ScaleDpi(626, dpi);
    HBRUSH dBrush = CreateSolidBrush(diagBg);
    HPEN   dPen   = CreatePen(PS_SOLID, 1, diagBorder);
    oldBr = SelectObject(hdc, dBrush);
    oldPn = SelectObject(hdc, dPen);
    RoundRect(hdc, indLeft, diagTop, diagRight, diagTop + indH, ScaleDpi(8, dpi), ScaleDpi(8, dpi));
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPn);
    DeleteObject(dBrush);
    DeleteObject(dPen);

    HBRUSH dDotBr = CreateSolidBrush(diagDot);
    HPEN   dDotPn = CreatePen(PS_SOLID, 1, diagDot);
    oldBr = SelectObject(hdc, dDotBr);
    oldPn = SelectObject(hdc, dDotPn);
    Ellipse(hdc, indLeft + ScaleDpi(11, dpi), diagTop + ScaleDpi(10, dpi), indLeft + ScaleDpi(21, dpi), diagTop + ScaleDpi(20, dpi));
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPn);
    DeleteObject(dDotBr);
    DeleteObject(dDotPn);

    SelectObject(hdc, g_app.uiFont ? g_app.uiFont : GetStockObject(DEFAULT_GUI_FONT));
    SetTextColor(hdc, diagText);
    RECT diagRc{ indLeft + ScaleDpi(28, dpi), diagTop + ScaleDpi(2, dpi), diagRight - ScaleDpi(8, dpi), diagTop + indH - ScaleDpi(2, dpi) };
    DrawTextW(hdc, diagMsg.c_str(), -1, &diagRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    // Update Channel & Available Update Indicator Bar (Bar 3, painted 20..428, beside Channel combo + Update button)
    {
        UpdateCheckResult updSnap{};
        bool hasUpd = false;
        bool inFlight = false;
        {
            std::lock_guard<std::mutex> lock(g_app.updateMutex);
            updSnap  = g_app.cachedUpdate;
            hasUpd   = g_app.hasCachedUpdate;
            inFlight = g_app.updateCheckInFlight;
        }
        const std::wstring chShort = (g_app.generalSettings.updateChannel == kUpdateChannelBeta)
            ? i18n::Tr("channel.short.beta")
            : i18n::Tr("channel.short.release");
        CardTone updTone = CardTone::Slate;
        std::wstring updMsg;
        if (inFlight && (!hasUpd || updSnap.channel != g_app.generalSettings.updateChannel)) {
            updTone = CardTone::Blue;
            updMsg  = i18n::TrFmt("gui.upd.ind_checking", chShort.c_str(), kAppVersionW);
        } else if (hasUpd && updSnap.ok && updSnap.updateAvailable) {
            updTone = CardTone::Amber;
            std::wstring relKind = updSnap.latestIsPreRelease ? i18n::Tr("channel.kind.beta") : i18n::Tr("channel.kind.release");
            updMsg  = i18n::TrFmt("gui.upd.ind_avail", chShort.c_str(), updSnap.latestTag.c_str(), relKind.c_str(), kAppVersionW);
        } else if (hasUpd && updSnap.ok) {
            updTone = CardTone::Emerald;
            updMsg  = updSnap.latestTag.empty()
                ? i18n::TrFmt("gui.upd.ind_none", chShort.c_str(), kAppVersionW)
                : i18n::TrFmt("gui.upd.ind_uptodate", chShort.c_str(), kAppVersionW, updSnap.latestTag.c_str());
        } else if (hasUpd && !updSnap.ok) {
            updTone = CardTone::Slate;
            updMsg  = i18n::TrFmt("gui.upd.ind_err", chShort.c_str());
        } else {
            updTone = CardTone::Slate;
            updMsg  = i18n::TrFmt("gui.upd.ind_checking", chShort.c_str(), kAppVersionW);
        }

        SemanticCardColors uCard = GetSemanticCardColors(updTone, g_app.uiDarkMode);
        const bool useNeutral = (updTone == CardTone::Slate);
        COLORREF uBg     = useNeutral ? pal.surfaceBg : uCard.bg;
        COLORREF uBorder = useNeutral ? pal.border    : uCard.border;
        COLORREF uDot    = useNeutral ? pal.mutedText : uCard.dot;
        COLORREF uText   = useNeutral ? pal.subText   : uCard.title;

        const int updTop   = ScaleDpi(272 + 287, dpi);
        const int updRight = ScaleDpi(428, dpi);
        HBRUSH uBrush = CreateSolidBrush(uBg);
        HPEN   uPen   = CreatePen(PS_SOLID, 1, uBorder);
        oldBr = SelectObject(hdc, uBrush);
        oldPn = SelectObject(hdc, uPen);
        RoundRect(hdc, indLeft, updTop, updRight, updTop + indH, ScaleDpi(8, dpi), ScaleDpi(8, dpi));
        SelectObject(hdc, oldBr);
        SelectObject(hdc, oldPn);
        DeleteObject(uBrush);
        DeleteObject(uPen);

        HBRUSH uDotBr = CreateSolidBrush(uDot);
        HPEN   uDotPn = CreatePen(PS_SOLID, 1, uDot);
        oldBr = SelectObject(hdc, uDotBr);
        oldPn = SelectObject(hdc, uDotPn);
        Ellipse(hdc, indLeft + ScaleDpi(11, dpi), updTop + ScaleDpi(10, dpi), indLeft + ScaleDpi(21, dpi), updTop + ScaleDpi(20, dpi));
        SelectObject(hdc, oldBr);
        SelectObject(hdc, oldPn);
        DeleteObject(uDotBr);
        DeleteObject(uDotPn);

        SelectObject(hdc, g_app.uiFont ? g_app.uiFont : GetStockObject(DEFAULT_GUI_FONT));
        SetTextColor(hdc, uText);
        RECT updRc{ indLeft + ScaleDpi(28, dpi), updTop + ScaleDpi(2, dpi), updRight - ScaleDpi(8, dpi), updTop + indH - ScaleDpi(2, dpi) };
        DrawTextW(hdc, updMsg.c_str(), -1, &updRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    SetTextColor(hdc, pal.mutedText);
    RECT footRc{ margin, rc.bottom - ScaleDpi(26, dpi), margin + contentW, rc.bottom - ScaleDpi(6, dpi) };
    std::wstring footer = i18n::Tr("gui.footer");
    DrawTextW(hdc, footer.c_str(), -1, &footRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    SelectObject(hdc, oldFont);
}

void ApplyFontToChild(HWND hChild) {
    if (hChild && g_app.uiFont) {
        SendMessageW(hChild, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.uiFont), TRUE);
    }
}

void LayoutControlWindowChildren(HWND hwnd, UINT dpi) {
    auto S = [&](int px) { return ScaleDpi(px, dpi); };
    auto place = [&](int id, int x, int y, int w, int h) {
        if (HWND c = GetDlgItem(hwnd, id)) {
            SetWindowPos(c, nullptr, S(x), S(y), S(w), S(h), SWP_NOZORDER | SWP_NOACTIVATE);
            ApplyFontToChild(c);
        }
    };

    const int yBase = 272;
    // Row 1: Preset | Pixel Mode
    place(kCtrlPresetLabel,      20, yBase + 4, 118, 22);
    place(kCtrlPresetCombo,     142, yBase,     280, 180);
    place(kCtrlPixelModeLabel,  446, yBase + 4, 112, 22);
    place(kCtrlPixelModeCombo,  562, yBase,     300, 180);

    // Row 2: Hinting | Subpixel Positioning
    place(kCtrlHintingLabel,     20, yBase + 38, 118, 22);
    place(kCtrlHintingCombo,    142, yBase + 34, 280, 180);
    place(kCtrlSubpixelLabel,   446, yBase + 38, 112, 22);
    place(kCtrlSubpixelCombo,   562, yBase + 34, 300, 180);

    // Row 3: LCD Filter | Language Selector
    place(kCtrlLcdFilterLabel,   20, yBase + 72, 118, 22);
    place(kCtrlLcdFilterCombo,  142, yBase + 68, 280, 180);
    place(kCtrlLangLabel,       446, yBase + 72, 112, 22);
    place(kCtrlLangCombo,       562, yBase + 68, 300, 180);

    // Row 4: UI Theme Selector (System / Light / Dark) | Chromium Browser Boost (Off / Hanja / All)
    place(kCtrlThemeLabel,          20, yBase + 106, 118, 22);
    place(kCtrlThemeCombo,         142, yBase + 102, 280, 180);
    place(kCtrlChromiumBoostLabel, 446, yBase + 106, 112, 22);
    place(kCtrlChromiumBoostCombo, 562, yBase + 102, 300, 180);

    // Row 4b: Core rendering toggles (3 crisp columns) + Tray UI toggle + full-width diagnostic trace log option
    place(kCtrlColorEmojiChk,    20, yBase + 136, 224, 24);
    place(kCtrlTitlebarEmojiChk,254, yBase + 136, 280, 24);
    place(kCtrlIgnoreEbdtChk,   544, yBase + 136, 318, 24);
    place(kCtrlApplyToTrayChk,   20, yBase + 161, 416, 24);
    place(kCtrlTraceLogChk,      20, yBase + 185, 842, 24);

    // Bar 1: EBDT Mirror Status Indicator Bar (painted 20..600) + Refresh & Per-Font Check Buttons
    place(kCtrlEbdtRefreshBtn,   608, yBase + 216, 104, 28);
    place(kCtrlEbdtStatusBtn,    718, yBase + 216, 144, 28);

    // Bar 2: Diagnostic Failure Alert Bar (painted 20..626) + Diag Log & User Terms Buttons
    place(kCtrlDiagLogBtn,       634, yBase + 252, 110, 28);
    place(kCtrlTermsBtn,         750, yBase + 252, 112, 28);

    // Bar 3: Available Update Bar (painted 20..428) + Update Channel Selector + Check/Upgrade Button
    place(kCtrlUpdateChannelLabel, 434, yBase + 292,  96,  22);
    place(kCtrlUpdateChannelCombo, 536, yBase + 288, 192, 140);
    place(kCtrlUpdateBtn,          734, yBase + 288, 128,  28);

    // Sliders (2x2 clean grid)
    place(kCtrlStemLabel,           20, yBase + 332, 155, 22);
    place(kCtrlStemSlider,         178, yBase + 328, 244, 28);
    place(kCtrlGammaLabel,         446, yBase + 332, 148, 22);
    place(kCtrlGammaSlider,        598, yBase + 328, 264, 28);

    place(kCtrlContrastLabel,       20, yBase + 366, 155, 22);
    place(kCtrlContrastSlider,     178, yBase + 362, 244, 28);
    place(kCtrlDarkContrastLabel,  446, yBase + 366, 148, 22);
    place(kCtrlDarkContrastSlider, 598, yBase + 362, 264, 28);

    // Action buttons (4 crisp buttons: Toggle | Save & Apply | Reset Defaults | Emergency Revert)
    place(kCtrlToggleBtn,  20, yBase + 404, 250, 34);
    place(kCtrlApplyBtn,  284, yBase + 404, 186, 34);
    place(kCtrlResetBtn,  484, yBase + 404, 176, 34);
    place(kCtrlRevertBtn, 674, yBase + 404, 188, 34);
}

LRESULT CALLBACK PreviewWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            UINT dpi = ComputeEffectivePanelDpi(hwnd, GetDpiForWindow(hwnd));
            if (dpi != g_app.currentDpi) RecreateUiFontsForDpi(dpi);

            auto mkStatic = [&](int id) {
                CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, hwnd,
                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g_app.hInst, nullptr);
            };
            auto mkCombo = [&](int id) {
                CreateWindowW(L"COMBOBOX", nullptr, WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                    0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g_app.hInst, nullptr);
            };
            auto mkSlider = [&](int lblId, int sldId, int minV, int maxV) {
                mkStatic(lblId);
                HWND sld = CreateWindowW(TRACKBAR_CLASSW, nullptr, WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_AUTOTICKS,
                    0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(sldId)), g_app.hInst, nullptr);
                SendMessageW(sld, TBM_SETRANGE, TRUE, MAKELPARAM(minV, maxV));
                SendMessageW(sld, TBM_SETTICFREQ, 10, 0);
            };

            mkStatic(kCtrlPresetLabel);    mkCombo(kCtrlPresetCombo);
            mkStatic(kCtrlPixelModeLabel); mkCombo(kCtrlPixelModeCombo);
            mkStatic(kCtrlHintingLabel);   mkCombo(kCtrlHintingCombo);
            mkStatic(kCtrlSubpixelLabel);  mkCombo(kCtrlSubpixelCombo);
            mkStatic(kCtrlLcdFilterLabel); mkCombo(kCtrlLcdFilterCombo);
            mkStatic(kCtrlLangLabel);      mkCombo(kCtrlLangCombo);
            mkStatic(kCtrlThemeLabel);         mkCombo(kCtrlThemeCombo);
            mkStatic(kCtrlChromiumBoostLabel); mkCombo(kCtrlChromiumBoostCombo);
            CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_RIGHT, 0, 0, 10, 10, hwnd,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlUpdateChannelLabel)), g_app.hInst, nullptr);
            mkCombo(kCtrlUpdateChannelCombo);

            CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlColorEmojiChk)), g_app.hInst, nullptr);
            CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlTitlebarEmojiChk)), g_app.hInst, nullptr);
            CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlIgnoreEbdtChk)), g_app.hInst, nullptr);
            CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlApplyToTrayChk)), g_app.hInst, nullptr);
            CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlTraceLogChk)), g_app.hInst, nullptr);
            CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlEbdtRefreshBtn)), g_app.hInst, nullptr);
            CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlEbdtStatusBtn)), g_app.hInst, nullptr);
            CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlDiagLogBtn)), g_app.hInst, nullptr);
            CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlUpdateBtn)), g_app.hInst, nullptr);
            CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlTermsBtn)), g_app.hInst, nullptr);

            mkSlider(kCtrlStemLabel,         kCtrlStemSlider,         0,   150);
            mkSlider(kCtrlGammaLabel,        kCtrlGammaSlider,        120, 240);
            mkSlider(kCtrlContrastLabel,     kCtrlContrastSlider,     100, 200);
            mkSlider(kCtrlDarkContrastLabel, kCtrlDarkContrastSlider, 70,  160);

            CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlToggleBtn)), g_app.hInst, nullptr);
            CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlApplyBtn)), g_app.hInst, nullptr);
            CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlResetBtn)), g_app.hInst, nullptr);
            CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlRevertBtn)), g_app.hInst, nullptr);

            PopulateLocalizedControlStrings(hwnd);
            LayoutControlWindowChildren(hwnd, dpi);
            SyncPreviewControls(hwnd);
            ApplyThemeToWindowAndChildren(hwnd, g_app.uiDarkMode);
            return 0;
        }
        case WM_ERASEBKGND:
            return EraseWindowWithThemeBg(hwnd, reinterpret_cast<HDC>(wParam)) ? 1 : 0;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX: {
            LRESULT res = 0;
            if (HandleThemedControlColor(msg, wParam, lParam, res)) return res;
            break;
        }
        case WM_NOTIFY: {
            auto* hdr = reinterpret_cast<NMHDR*>(lParam);
            if (hdr && hdr->code == NM_CUSTOMDRAW) {
                LRESULT res = 0;
                if (HandleDarkCheckboxCustomDraw(lParam, res)) return res;
            }
            break;
        }
        case WM_SETTINGCHANGE: {
            const wchar_t* area = reinterpret_cast<const wchar_t*>(lParam);
            if (!area || _wcsicmp(area, L"ImmersiveColorSet") == 0) {
                SyncUiThemeState(false);
            }
            return 0;
        }
        case WM_DPICHANGED: {
            UINT newDpi = ComputeEffectivePanelDpi(hwnd, HIWORD(wParam));
            RecreateUiFontsForDpi(newDpi);
            if (const RECT* suggested = reinterpret_cast<const RECT*>(lParam)) {
                SetWindowPos(hwnd, nullptr,
                    suggested->left, suggested->top,
                    ScaleDpi(900, newDpi), ScaleDpi(784, newDpi),
                    SWP_NOZORDER | SWP_NOACTIVATE);
            } else {
                SetWindowPos(hwnd, nullptr, 0, 0,
                    ScaleDpi(900, newDpi), ScaleDpi(784, newDpi),
                    SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            }
            LayoutControlWindowChildren(hwnd, newDpi);
            g_app.previewDirty = true;
            InvalidateRect(hwnd, nullptr, TRUE);
            return 0;
        }
        case WM_UPD_BG_RESULT:
            HandleAsyncUpdateResult(lParam);
            return 0;
        case WM_SHOW_POST_UPGRADE_RPT: {
            if (g_app.pendingUpgradeReport.valid) {
                PendingUpgradeReport rpt = std::move(g_app.pendingUpgradeReport);
                g_app.pendingUpgradeReport = {};
                const auto needRestart = FilterStillRunningHookedProcesses(rpt.preUpgradeHooked);
                ShowTrayBalloon(
                    i18n::Tr("balloon.upd_done.title"),
                    i18n::TrFmt("balloon.upd_done.msg", rpt.toVersion.c_str(), needRestart.size()),
                    NIIF_INFO);
                HWND owner = (g_app.hwndPreview && IsWindow(g_app.hwndPreview) && IsWindowVisible(g_app.hwndPreview))
                    ? g_app.hwndPreview
                    : hwnd;
                ShowPostUpgradeRestartDialog(owner, rpt);
            }
            return 0;
        }
        case WM_DISPLAYCHANGE: {
            UINT dpi = ComputeEffectivePanelDpi(hwnd, GetDpiForWindow(hwnd));
            if (dpi != g_app.currentDpi) {
                RecreateUiFontsForDpi(dpi);
                SetWindowPos(hwnd, nullptr, 0, 0, ScaleDpi(900, dpi), ScaleDpi(784, dpi),
                             SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                LayoutControlWindowChildren(hwnd, dpi);
                CenterDialogOnOwner(hwnd, nullptr);
            }
            g_app.previewDirty = true;
            InvalidateRect(hwnd, nullptr, TRUE);
            return 0;
        }
        case WM_HSCROLL: {
            g_app.editingCfg.preset = kPresetCustom;
            g_app.editingCfg.stemDarkeningStrength = static_cast<float>(SendDlgItemMessageW(hwnd, kCtrlStemSlider, TBM_GETPOS, 0, 0)) / 100.0f;
            g_app.editingCfg.gamma                 = static_cast<float>(SendDlgItemMessageW(hwnd, kCtrlGammaSlider, TBM_GETPOS, 0, 0)) / 100.0f;
            g_app.editingCfg.darkTextContrast      = static_cast<float>(SendDlgItemMessageW(hwnd, kCtrlContrastSlider, TBM_GETPOS, 0, 0)) / 100.0f;
            g_app.editingCfg.lightTextContrast     = static_cast<float>(SendDlgItemMessageW(hwnd, kCtrlDarkContrastSlider, TBM_GETPOS, 0, 0)) / 100.0f;
            g_app.previewDirty = true;
            SyncPreviewControls(hwnd);
            UINT dpi = ComputeEffectivePanelDpi(hwnd, GetDpiForWindow(hwnd));
            RECT inv{ 0, ScaleDpi(98, dpi), ScaleDpi(1200, dpi), ScaleDpi(268, dpi) };
            InvalidateRect(hwnd, &inv, FALSE);
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            auto invalidatePreview = [&]() {
                g_app.previewDirty = true;
                SyncPreviewControls(hwnd);
                UINT dpi = ComputeEffectivePanelDpi(hwnd, GetDpiForWindow(hwnd));
                RECT inv{ 0, ScaleDpi(98, dpi), ScaleDpi(1200, dpi), ScaleDpi(268, dpi) };
                InvalidateRect(hwnd, &inv, FALSE);
            };
            if (id == kCtrlPresetCombo && code == CBN_SELCHANGE) {
                LRESULT sel = SendDlgItemMessageW(hwnd, kCtrlPresetCombo, CB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel <= 4) {
                    uint32_t keepTb   = g_app.editingCfg.enableTitlebarEmoji;
                    uint32_t keepEm   = g_app.editingCfg.enableColorEmoji;
                    uint32_t keepEbdt = g_app.editingCfg.ignoreEmbeddedBitmaps;
                    g_app.editingCfg = MakePresetConfig(ComboIndexToPreset(static_cast<int>(sel)));
                    g_app.editingCfg.enableTitlebarEmoji   = keepTb;
                    g_app.editingCfg.enableColorEmoji      = keepEm;
                    g_app.editingCfg.ignoreEmbeddedBitmaps = keepEbdt;
                    invalidatePreview();
                }
            } else if (id == kCtrlPixelModeCombo && code == CBN_SELCHANGE) {
                LRESULT sel = SendDlgItemMessageW(hwnd, kCtrlPixelModeCombo, CB_GETCURSEL, 0, 0);
                g_app.editingCfg.renderMode = ComboIndexToPixelMode(static_cast<int>(sel));
                g_app.editingCfg.preset = kPresetCustom;
                invalidatePreview();
            } else if (id == kCtrlHintingCombo && code == CBN_SELCHANGE) {
                LRESULT sel = SendDlgItemMessageW(hwnd, kCtrlHintingCombo, CB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel <= kHintingNormal) {
                    g_app.editingCfg.hintingMode = static_cast<uint32_t>(sel);
                    g_app.editingCfg.preset = kPresetCustom;
                    invalidatePreview();
                }
            } else if (id == kCtrlSubpixelCombo && code == CBN_SELCHANGE) {
                LRESULT sel = SendDlgItemMessageW(hwnd, kCtrlSubpixelCombo, CB_GETCURSEL, 0, 0);
                g_app.editingCfg.subpixelPhases = ComboIndexToSubpixelPhases(static_cast<int>(sel));
                g_app.editingCfg.preset = kPresetCustom;
                invalidatePreview();
            } else if (id == kCtrlLcdFilterCombo && code == CBN_SELCHANGE) {
                LRESULT sel = SendDlgItemMessageW(hwnd, kCtrlLcdFilterCombo, CB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel <= kLcdFilterNone) {
                    g_app.editingCfg.lcdFilterMode = static_cast<uint32_t>(sel);
                    g_app.editingCfg.preset = kPresetCustom;
                    invalidatePreview();
                }
            } else if (id == kCtrlLangCombo && code == CBN_SELCHANGE) {
                LRESULT sel = SendDlgItemMessageW(hwnd, kCtrlLangCombo, CB_GETCURSEL, 0, 0);
                std::wstring newPref = L"auto";
                if (sel > 0 && static_cast<size_t>(sel - 1) < g_app.langList.size()) {
                    newPref = g_app.langList[static_cast<size_t>(sel - 1)].code;
                }
                i18n::SetLanguage(newPref);
                RegisterProductNotificationIdentity(false);
                g_app.generalSettings.language = i18n::GetLanguagePreference();
                SaveLanguageToIni(g_app.generalSettings.language);
                PopulateLocalizedControlStrings(hwnd);
                SyncPreviewControls(hwnd);
                UpdateTrayIconAndTitle();
                g_app.previewDirty = true;
                InvalidateRect(hwnd, nullptr, TRUE);
            } else if (id == kCtrlThemeCombo && code == CBN_SELCHANGE) {
                LRESULT sel = SendDlgItemMessageW(hwnd, kCtrlThemeCombo, CB_GETCURSEL, 0, 0);
                g_app.generalSettings.uiTheme = ComboIndexToUiTheme(static_cast<int>(sel));
                SaveUiThemeToIni(g_app.generalSettings.uiTheme);
                SyncUiThemeState(true);
                SyncPreviewControls(hwnd);
            } else if (id == kCtrlChromiumBoostCombo && code == CBN_SELCHANGE) {
                LRESULT sel = SendDlgItemMessageW(hwnd, kCtrlChromiumBoostCombo, CB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel <= static_cast<LRESULT>(kChromiumBoostAll)) {
                    ScopedPanelActionGuard guard(hwnd, kCtrlChromiumBoostCombo, 200, /*showWaitCursor=*/true);
                    if (!guard.IsEntered()) return 0;
                    g_app.generalSettings.chromiumBoostMode = static_cast<SaeotChromiumBoostMode>(sel);
                    SaveChromiumBoostModeToIni(g_app.generalSettings.chromiumBoostMode);
                    if (g_app.shared.IsValid()) {
                        g_app.shared.SetChromiumBoostMode(g_app.generalSettings.chromiumBoostMode);
                    }
                    RefreshEbdtMirrorStatus(true);
                    if (QueryVisualState() == kVisualActive && g_app.editingCfg.forceDisableClearType) {
                        NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(g_app.editingCfg, g_app.generalSettings.chromiumBoostMode);
                        BroadcastSystemFontRefresh();
                    }
                    SyncPreviewControls(hwnd);
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            } else if (id == kCtrlUpdateChannelCombo && code == CBN_SELCHANGE) {
                LRESULT sel = SendDlgItemMessageW(hwnd, kCtrlUpdateChannelCombo, CB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel <= static_cast<LRESULT>(kUpdateChannelBeta)) {
                    g_app.generalSettings.updateChannel = static_cast<SaeotUpdateChannel>(sel);
                    SaveUpdateChannelToIni(g_app.generalSettings.updateChannel);
                    ClearCachedUpdateCheck();
                    if (g_app.shared.IsValid() && !g_app.shared.IsReadOnly()) {
                        InterlockedIncrement(&g_app.shared.Get()->generation);
                    }
                    SyncPreviewControls(hwnd);
                    TriggerAsyncUpdateCheck(/*notifyBalloon=*/false, /*forceCheck=*/true);
                }
            } else if (id == kCtrlColorEmojiChk && code == BN_CLICKED) {
                LRESULT chk = SendDlgItemMessageW(hwnd, kCtrlColorEmojiChk, BM_GETCHECK, 0, 0);
                g_app.editingCfg.enableColorEmoji = (chk == BST_CHECKED) ? 1u : 0u;
                invalidatePreview();
            } else if (id == kCtrlTitlebarEmojiChk && code == BN_CLICKED) {
                LRESULT chk = SendDlgItemMessageW(hwnd, kCtrlTitlebarEmojiChk, BM_GETCHECK, 0, 0);
                g_app.editingCfg.enableTitlebarEmoji = (chk == BST_CHECKED) ? 1u : 0u;
            } else if (id == kCtrlIgnoreEbdtChk && code == BN_CLICKED) {
                LRESULT chk = SendDlgItemMessageW(hwnd, kCtrlIgnoreEbdtChk, BM_GETCHECK, 0, 0);
                g_app.editingCfg.ignoreEmbeddedBitmaps = (chk == BST_CHECKED) ? 1u : 0u;
                if (g_app.editingCfg.ignoreEmbeddedBitmaps != 0 && !g_app.ebdtSummary.AllValid()) {
                    ScopedPanelActionGuard guard(hwnd, kCtrlIgnoreEbdtChk, 200, /*showWaitCursor=*/true);
                    if (guard.IsEntered()) {
                        RefreshEbdtMirrorStatus(true);
                    }
                }
                invalidatePreview();
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (id == kCtrlApplyToTrayChk && code == BN_CLICKED) {
                LRESULT chk = SendDlgItemMessageW(hwnd, kCtrlApplyToTrayChk, BM_GETCHECK, 0, 0);
                g_app.generalSettings.applyToTray = (chk == BST_CHECKED);
                PersistCurrentSettings();
                SyncSelfTrayHook(g_app.generalSettings.applyToTray);
            } else if (id == kCtrlTraceLogChk && code == BN_CLICKED) {
                LRESULT chk = SendDlgItemMessageW(hwnd, kCtrlTraceLogChk, BM_GETCHECK, 0, 0);
                g_app.generalSettings.enableTraceLog = (chk == BST_CHECKED);
                PersistCurrentSettings();
                if (g_app.shared.IsValid()) {
                    g_app.shared.SetTraceLogEnabled(g_app.generalSettings.enableTraceLog);
                }
            } else if (id == kCtrlEbdtRefreshBtn && code == BN_CLICKED) {
                ScopedPanelActionGuard guard(hwnd, kCtrlEbdtRefreshBtn, 600, /*showWaitCursor=*/true);
                if (!guard.IsEntered()) return 0;
                RefreshEbdtMirrorStatus(true, /*forceRebuild=*/true);
                BroadcastSystemFontRefresh();
                InvalidateRect(hwnd, nullptr, FALSE);
                ShowTrayBalloon(
                    i18n::Tr("balloon.ebdt_refreshed.title"),
                    i18n::TrFmt("balloon.ebdt_refreshed.msg", g_app.ebdtSummary.validCount, g_app.ebdtSummary.totalFonts),
                    NIIF_INFO);
            } else if (id == kCtrlEbdtStatusBtn && code == BN_CLICKED) {
                ShowEbdtMirrorStatusDialog(hwnd);
            } else if (id == kCtrlDiagLogBtn && code == BN_CLICKED) {
                ShowDiagLogDialog(hwnd);
            } else if (id == kCtrlUpdateBtn && code == BN_CLICKED) {
                ShowUpdateCheckDialog(hwnd);
            } else if (id == kCtrlTermsBtn && code == BN_CLICKED) {
                ShowUserTermsDialog(hwnd);
            } else if (id == kCtrlApplyBtn && code == BN_CLICKED) {
                ScopedPanelActionGuard guard(hwnd, kCtrlApplyBtn, 450, /*showWaitCursor=*/true);
                if (!guard.IsEntered()) return 0;
                g_app.generalSettings.enabled = true;
                RefreshEbdtMirrorStatus(true);
                PersistCurrentSettings();
                LaunchBackgroundServiceIfNeeded();
                if (g_app.shared.IsValid()) {
                    g_app.shared.UpdateConfig(g_app.editingCfg);
                    g_app.shared.SetChromiumBoostMode(g_app.generalSettings.chromiumBoostMode);
                    g_app.shared.SetEnabled(true);
                }
                if (g_app.editingCfg.forceDisableClearType) {
                    NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(g_app.editingCfg, g_app.generalSettings.chromiumBoostMode);
                }
                BroadcastSystemFontRefresh();
                UpdateTrayIconAndTitle();
                SyncPreviewControls(hwnd);
                ShowTrayBalloon(i18n::Tr("balloon.saved.title"), i18n::Tr("balloon.saved.msg"), NIIF_INFO);
                InvalidateRect(hwnd, nullptr, TRUE);
            } else if (id == kCtrlResetBtn && code == BN_CLICKED) {
                ScopedPanelActionGuard guard(hwnd, kCtrlResetBtn, 450, /*showWaitCursor=*/true);
                if (!guard.IsEntered()) return 0;
                PerformResetToDefaults(true);
            } else if (id == kCtrlToggleBtn && code == BN_CLICKED) {
                ScopedPanelActionGuard guard(hwnd, kCtrlToggleBtn, 450, /*showWaitCursor=*/true);
                if (!guard.IsEntered()) return 0;
                if (QueryVisualState() == kVisualActive) {
                    TriggerInstantRevertToNative(RevertNotifyMode::kPause);
                } else {
                    EnableMacOSRendering();
                }
            } else if (id == kCtrlRevertBtn && code == BN_CLICKED) {
                ScopedPanelActionGuard guard(hwnd, kCtrlRevertBtn, 450, /*showWaitCursor=*/true);
                if (!guard.IsEntered()) return 0;
                TriggerInstantRevertToNative(RevertNotifyMode::kEmergency);
            }
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            PaintControlWindow(hwnd, hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_CLOSE:
            ShowWindow(hwnd, SW_HIDE);
            return 0;
        case WM_DESTROY:
            g_app.hwndPreview = nullptr;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void OpenOrFocusPreviewWindow() {
    RefreshDiagFailureStatus(false);
    // Sync latest channel preference from disk (in case CLI changed it) and seed from cache if present
    const SaeotUpdateChannel diskCh = LoadUpdateChannelFromIni();
    const bool channelChanged = (diskCh != g_app.generalSettings.updateChannel);
    if (channelChanged) {
        g_app.generalSettings.updateChannel = diskCh;
    }
    {
        UpdateCheckResult diskCached{};
        if (LoadCachedUpdateCheck(diskCh, 900, diskCached)) {
            std::lock_guard<std::mutex> lock(g_app.updateMutex);
            if (!g_app.hasCachedUpdate || channelChanged) {
                g_app.cachedUpdate    = diskCached;
                g_app.hasCachedUpdate = true;
            }
        }
    }
    if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
        SyncUiThemeState(false);
        PopulateLocalizedControlStrings(g_app.hwndPreview);
        SyncPreviewControls(g_app.hwndPreview);
        UpdateTrayIconAndTitle();
        ShowWindow(g_app.hwndPreview, SW_SHOWNORMAL);
        SetForegroundWindow(g_app.hwndPreview);
        InvalidateRect(g_app.hwndPreview, nullptr, TRUE);
        TriggerAsyncUpdateCheck(/*notifyBalloon=*/false, channelChanged);
        return;
    }

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = PreviewWndProc;
    wc.hInstance     = g_app.hInst;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = L"SaeotPreviewWindowClass";
    RegisterClassExW(&wc);

    UINT initDpi = ComputeEffectivePanelDpi(nullptr, GetDpiForSystem());
    std::wstring title = i18n::Tr("app.title");
    g_app.hwndPreview = CreateWindowExW(
        0, wc.lpszClassName,
        title.c_str(),
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, ScaleDpi(900, initDpi), ScaleDpi(784, initDpi),
        nullptr, nullptr, g_app.hInst, nullptr);

    if (g_app.hwndPreview) {
        UINT wndDpi = ComputeEffectivePanelDpi(g_app.hwndPreview, GetDpiForWindow(g_app.hwndPreview));
        if (wndDpi != initDpi) {
            SetWindowPos(g_app.hwndPreview, nullptr, 0, 0, ScaleDpi(900, wndDpi), ScaleDpi(784, wndDpi),
                         SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            RecreateUiFontsForDpi(wndDpi);
            LayoutControlWindowChildren(g_app.hwndPreview, wndDpi);
        }
        CenterDialogOnOwner(g_app.hwndPreview, nullptr);
    }

    UpdateTrayIconAndTitle();
    ApplyThemeToWindowAndChildren(g_app.hwndPreview, g_app.uiDarkMode);
    ShowWindow(g_app.hwndPreview, SW_SHOWNORMAL);
    UpdateWindow(g_app.hwndPreview);
    TriggerAsyncUpdateCheck(/*notifyBalloon=*/false, channelChanged);
}

void ShowContextMenu(HWND hwnd) {
    if (g_app.shuttingDownTray || g_app.uiActionBusy) return;
    if (FocusExistingModalDialogIfOpen()) return;
    // Re-evaluate live system dark mode & apply native Windows 11 dark/light popup menu theme
    SyncUiThemeState(false);
    ApplyUxThemeProcessAppMode(g_app.trayMenuDarkMode ? PreferredAppMode::ForceDark : PreferredAppMode::ForceLight);
    AllowDarkModeOnHwnd(hwnd, g_app.trayMenuDarkMode);

    HMENU menu = CreatePopupMenu();
    TrayVisualState st = QueryVisualState();

    std::wstring statusHdr;
    if (st == kVisualActive) {
        std::wstring pName = PresetToName(static_cast<SaeotPreset>(g_app.editingCfg.preset));
        statusHdr = i18n::TrFmt("menu.status.active", pName.c_str());
    } else if (st == kVisualInactive) {
        statusHdr = i18n::Tr("menu.status.inactive");
    } else {
        statusHdr = i18n::Tr("menu.status.stopped");
    }

    AppendMenuW(menu, MF_STRING | MF_DISABLED, 0, statusHdr.c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    std::wstring toggleStr = (st == kVisualActive) ? i18n::Tr("menu.toggle.off") : i18n::Tr("menu.toggle.on");
    AppendMenuW(menu, MF_STRING, kCmdToggleActive, toggleStr.c_str());
    AppendMenuW(menu, MF_STRING, kCmdOpenPreview, i18n::Tr("menu.open_settings").c_str());
    {
        // Only display the update entry in the system tray popup menu when an update is actually available!
        std::lock_guard<std::mutex> lock(g_app.updateMutex);
        if (g_app.hasCachedUpdate && g_app.cachedUpdate.ok && g_app.cachedUpdate.updateAvailable) {
            std::wstring updMenuStr = i18n::TrFmt("menu.update_avail", g_app.cachedUpdate.latestVersion.c_str());
            AppendMenuW(menu, MF_STRING, kCmdCheckUpdate, updMenuStr.c_str());
        }
    }
    RefreshDiagFailureStatus(false);
    std::wstring diagMenuStr = (g_app.diagFailureCount > 0)
        ? i18n::TrFmt("menu.diag_alert", g_app.diagFailureCount)
        : i18n::Tr("menu.diag");
    AppendMenuW(menu, MF_STRING, kCmdShowDiagLog, diagMenuStr.c_str());
    AppendMenuW(menu, MF_STRING, kCmdShowTerms, i18n::Tr("menu.terms").c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kCmdEmergencyStop, i18n::Tr("menu.emergency").c_str());
    AppendMenuW(menu, MF_STRING, kCmdStopAll,       i18n::Tr("menu.stop_all").c_str());

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
    DestroyMenu(menu);

    // If Windows is in Custom mode (e.g. Dark taskbar + Light apps), restore app theme for dialogs/scrollbars
    if (g_app.trayMenuDarkMode != g_app.uiDarkMode) {
        ApplyUxThemeProcessAppMode(g_app.uiDarkMode ? PreferredAppMode::ForceDark : PreferredAppMode::ForceLight);
    }
}

LRESULT CALLBACK TrayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (g_wmTaskbarCreated != 0 && msg == g_wmTaskbarCreated) {
        g_app.trayIconAdded = false;
        EnsureTrayIconAdded();
        UpdateTrayIconAndTitle();
        return 0;
    }

    switch (msg) {
        case WM_TIMER:
            if (wParam == kBgUpdateTimerId) {
                KillTimer(hwnd, kBgUpdateTimerId);
                if (!g_app.bgUpdateChecked) {
                    g_app.bgUpdateChecked = true;
                    TriggerAsyncUpdateCheck(/*notifyBalloon=*/true, /*forceCheck=*/false);
                }
                return 0;
            }
            if (wParam == kTrayRetryTimerId) {
                if (EnsureTrayIconAdded()) {
                    UpdateTrayIconAndTitle();
                }
                return 0;
            }
            if (wParam == kSyncTimerId) {
                if (!g_app.trayIconAdded) {
                    EnsureTrayIconAdded();
                }
                TrayVisualState cur = QueryVisualState();
                if (g_app.shared.IsValid() && !g_app.shared.IsReadOnly() && g_app.shared.Get()->trayPid == 0) {
                    InterlockedExchange(&g_app.shared.Get()->trayPid, static_cast<LONG>(GetCurrentProcessId()));
                }
                uint32_t gen = g_app.shared.IsValid() ? static_cast<uint32_t>(g_app.shared.Get()->generation) : 0u;
                LONG procs = g_app.shared.IsValid() ? g_app.shared.Get()->activeHookedProcesses : 0;
                LONG ebdtCached = g_app.shared.IsValid() ? g_app.shared.Get()->ebdtCachedMirrors : -1;
                LONG64 ebdtHits = g_app.shared.IsValid() ? g_app.shared.Get()->totalEbdtMirrorRedirects : 0LL;

                if (cur != g_app.lastVisualState || gen != g_app.lastObservedGen) {
                    if (g_app.shared.IsValid()) {
                        const uint32_t oldTier = ComputeHanjaBoostTier(g_app.editingCfg, g_app.generalSettings.chromiumBoostMode);
                        g_app.editingCfg = g_app.shared.Get()->config;
                        g_app.generalSettings.chromiumBoostMode = g_app.shared.GetChromiumBoostMode();
                        const uint32_t newTier = ComputeHanjaBoostTier(g_app.editingCfg, g_app.generalSettings.chromiumBoostMode);
                        if (oldTier != newTier) {
                            g_app.ebdtSummaryLoaded = false;
                        }
                        g_app.previewDirty = true;
                    }
                    // Also check if CLI updated language or UI theme preference on disk
                    std::wstring diskLang = LoadLanguageFromIni();
                    if (_wcsicmp(diskLang.c_str(), i18n::GetLanguagePreference().c_str()) != 0) {
                        i18n::SetLanguage(diskLang);
                        RegisterProductNotificationIdentity(false);
                        g_app.generalSettings.language = i18n::GetLanguagePreference();
                        if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
                            PopulateLocalizedControlStrings(g_app.hwndPreview);
                        }
                    }
                    std::wstring diskTheme = LoadUiThemeFromIni();
                    if (_wcsicmp(diskTheme.c_str(), g_app.generalSettings.uiTheme.c_str()) != 0) {
                        g_app.generalSettings.uiTheme = diskTheme;
                        SyncUiThemeState(true);
                    }
                    g_app.lastObservedGen = gen;
                    g_app.lastObservedEbdtCached = ebdtCached;
                    g_app.lastObservedEbdtHits = ebdtHits;
                    UpdateTrayIconAndTitle();
                    if (g_app.hwndPreview && IsWindowVisible(g_app.hwndPreview)) {
                        SyncPreviewControls(g_app.hwndPreview);
                        InvalidateRect(g_app.hwndPreview, nullptr, TRUE);
                    }
                } else if ((procs != g_app.lastObservedProcs ||
                            ebdtCached != g_app.lastObservedEbdtCached ||
                            ebdtHits != g_app.lastObservedEbdtHits) &&
                           g_app.hwndPreview && IsWindowVisible(g_app.hwndPreview)) {
                    g_app.lastObservedProcs = procs;
                    g_app.lastObservedEbdtCached = ebdtCached;
                    g_app.lastObservedEbdtHits = ebdtHits;
                    InvalidateRect(g_app.hwndPreview, nullptr, FALSE);
                }

                if (RefreshDiagFailureStatus(/*notifyBalloonIfNew=*/true) &&
                    g_app.hwndPreview && IsWindowVisible(g_app.hwndPreview)) {
                    InvalidateRect(g_app.hwndPreview, nullptr, FALSE);
                }
                // Keep UI & tray menu synced with live Windows system theme or CLI theme/channel changes
                {
                    std::wstring diskTheme = LoadUiThemeFromIni();
                    if (_wcsicmp(diskTheme.c_str(), g_app.generalSettings.uiTheme.c_str()) != 0) {
                        g_app.generalSettings.uiTheme = diskTheme;
                        SyncUiThemeState(true);
                        if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
                            SyncPreviewControls(g_app.hwndPreview);
                        }
                    } else if (g_app.generalSettings.uiTheme == L"auto") {
                        SyncUiThemeState(false);
                    }
                    const SaeotUpdateChannel diskCh = LoadUpdateChannelFromIni();
                    if (diskCh != g_app.generalSettings.updateChannel) {
                        g_app.generalSettings.updateChannel = diskCh;
                        if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
                            SyncPreviewControls(g_app.hwndPreview);
                        }
                        TriggerAsyncUpdateCheck(/*notifyBalloon=*/false, /*forceCheck=*/true);
                    }
                }
            }
            return 0;
        case WM_SYNC_UI_THEME: {
            g_app.generalSettings.uiTheme = LoadUiThemeFromIni();
            SyncUiThemeState(true);
            if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
                SyncPreviewControls(g_app.hwndPreview);
            }
            return 0;
        }
        case WM_SYNC_UPDATE_CHANNEL: {
            const SaeotUpdateChannel diskCh = LoadUpdateChannelFromIni();
            g_app.generalSettings.updateChannel = diskCh;
            if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
                SyncPreviewControls(g_app.hwndPreview);
            }
            TriggerAsyncUpdateCheck(/*notifyBalloon=*/false, /*forceCheck=*/true);
            return 0;
        }
        case WM_SETTINGCHANGE: {
            const wchar_t* area = reinterpret_cast<const wchar_t*>(lParam);
            if (!area || _wcsicmp(area, L"ImmersiveColorSet") == 0) {
                SyncUiThemeState(false);
            }
            return 0;
        }
        case WM_UPD_BG_RESULT:
            HandleAsyncUpdateResult(lParam);
            return 0;
        case WM_OPEN_PREVIEW_FROM_CLI:
            OpenOrFocusPreviewWindow();
            return 0;
        case WM_SHOW_POST_UPGRADE_RPT: {
            if (g_app.pendingUpgradeReport.valid) {
                PendingUpgradeReport rpt = std::move(g_app.pendingUpgradeReport);
                g_app.pendingUpgradeReport = {};
                const auto needRestart = FilterStillRunningHookedProcesses(rpt.preUpgradeHooked);
                ShowTrayBalloon(
                    i18n::Tr("balloon.upd_done.title"),
                    i18n::TrFmt("balloon.upd_done.msg", rpt.toVersion.c_str(), needRestart.size()),
                    NIIF_INFO);
                HWND owner = (g_app.hwndPreview && IsWindow(g_app.hwndPreview) && IsWindowVisible(g_app.hwndPreview))
                    ? g_app.hwndPreview
                    : hwnd;
                ShowPostUpgradeRestartDialog(owner, rpt);
            }
            return 0;
        }
        case WM_DISPLAYCHANGE: {
            const ULONGLONG now = GetTickCount64();
            if (g_app.shared.IsValid() && g_app.shared.IsRenderingActive() &&
                (now - g_app.lastDisplayChangeTick) >= 400ULL) {
                g_app.lastDisplayChangeTick = now;
                g_app.shared.NotifyDisplayChanged();
                BroadcastSystemFontRefresh();
            }
            if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
                PostMessageW(g_app.hwndPreview, WM_DISPLAYCHANGE, wParam, lParam);
            }
            return 0;
        }
        case WM_HOTKEY:
            if (wParam == kHotkeyEmergency) {
                ScopedPanelActionGuard guard(g_app.hwndPreview, kHotkeyEmergency, 500, /*showWaitCursor=*/false);
                if (guard.IsEntered()) {
                    TriggerInstantRevertToNative(RevertNotifyMode::kEmergency);
                }
            }
            return 0;
        case WM_TRAYICON:
            if (g_app.shuttingDownTray) return 0;
            if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
                ShowContextMenu(hwnd);
            } else if (lParam == WM_LBUTTONDBLCLK) {
                if (!FocusExistingModalDialogIfOpen()) {
                    OpenOrFocusPreviewWindow();
                }
            }
            return 0;
        case WM_COMMAND:
            if (g_app.shuttingDownTray) return 0;
            switch (LOWORD(wParam)) {
                case kCmdToggleActive: {
                    ScopedPanelActionGuard guard(g_app.hwndPreview, kCmdToggleActive, 450, /*showWaitCursor=*/true);
                    if (guard.IsEntered()) {
                        if (QueryVisualState() == kVisualActive) TriggerInstantRevertToNative(RevertNotifyMode::kPause);
                        else EnableMacOSRendering();
                    }
                    break;
                }
                case kCmdOpenPreview:
                    if (!FocusExistingModalDialogIfOpen()) OpenOrFocusPreviewWindow();
                    break;
                case kCmdShowDiagLog:    ShowDiagLogDialog(g_app.hwndPreview && IsWindow(g_app.hwndPreview) ? g_app.hwndPreview : hwnd); break;
                case kCmdCheckUpdate:    ShowUpdateCheckDialog(g_app.hwndPreview && IsWindow(g_app.hwndPreview) ? g_app.hwndPreview : hwnd); break;
                case kCmdShowTerms:      ShowUserTermsDialog(g_app.hwndPreview && IsWindow(g_app.hwndPreview) ? g_app.hwndPreview : hwnd); break;
                case kCmdEmergencyStop: {
                    ScopedPanelActionGuard guard(g_app.hwndPreview, kCmdEmergencyStop, 450, /*showWaitCursor=*/true);
                    if (guard.IsEntered()) {
                        TriggerInstantRevertToNative(RevertNotifyMode::kEmergency);
                    }
                    break;
                }
                case kCmdStopAll: {
                    if (FocusExistingModalDialogIfOpen()) {
                        // Close non-busy modal dialog first; if an update download is active, focus it and refuse abrupt kill!
                        SendMessageW(g_app.activeModalDialog, WM_CLOSE, 0, 0);
                        if (g_app.activeModalDialog && IsWindow(g_app.activeModalDialog)) {
                            break;
                        }
                    }
                    if (g_app.shuttingDownTray || g_app.uiActionBusy) break;
                    g_app.shuttingDownTray = true;
                    {
                        ScopedNamedMutex ctrlLock(kMutexControlName, 5000);
                        TriggerInstantRevertToNative(RevertNotifyMode::kStopAll);
                        StopBackgroundServiceCleanly();
                    }
                    if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
                        DestroyWindow(g_app.hwndPreview);
                    }
                    DestroyWindow(hwnd);
                    break;
                }
            }
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd, kBgUpdateTimerId);
            KillTimer(hwnd, kTrayRetryTimerId);
            KillTimer(hwnd, kSyncTimerId);
            UnregisterHotKey(hwnd, kHotkeyEmergency);
            if (g_app.trayIconAdded) {
                Shell_NotifyIconW(NIM_DELETE, &g_app.nid);
                g_app.trayIconAdded = false;
            }
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR lpCmdLine, int) {
    if (IsWindowsSafeMode()) {
        return 0;
    }

    bool alreadyRunning = false;
    HANDLE hSingle = CreateMediumIlMutex(kMutexTrayInstanceName, TRUE, &alreadyRunning);
    if (hSingle && alreadyRunning) {
        if (lpCmdLine && wcsstr(lpCmdLine, L"--preview")) {
            HWND existing = FindWindowW(kTrayWindowClass, nullptr);
            if (existing) PostMessageW(existing, WM_OPEN_PREVIEW_FROM_CLI, 0, 0);
        }
        CloseHandle(hSingle);
        return 0;
    }

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_BAR_CLASSES | ICC_LISTVIEW_CLASSES | ICC_PROGRESS_CLASS };
    InitCommonControlsEx(&icc);

    i18n::Initialize();
    NativeRegistryGuard::RepairInvalidSystemContrastIfNeeded();
    LoadConfigFromIni(GetDefaultConfigPath(), g_app.editingCfg, &g_app.userExclusions, &g_app.generalSettings);
    i18n::SetLanguage(g_app.generalSettings.language);
    RegisterProductNotificationIdentity(true);
    SyncUiThemeState(true);

    g_app.hInst = hInstance;
    RecreateUiFontsForDpi(GetDpiForSystem());

    g_app.iconActive   = CreateStatusBadgeIcon(RGB(16, 185, 129), false, true);
    g_app.iconInactive = CreateStatusBadgeIcon(RGB(100, 116, 139), false, false);
    g_app.iconStopped  = CreateStatusBadgeIcon(RGB(245, 158, 11), true, false);
    g_app.balloonIconInfo = reinterpret_cast<HICON>(LoadImageW(hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR));
    if (!g_app.balloonIconInfo) {
        g_app.balloonIconInfo = CreateStatusBadgeIcon(RGB(16, 185, 129), false, true, 48);
    }
    g_app.balloonIconWarn = CreateStatusBadgeIcon(RGB(245, 158, 11), true, false, 48);

    g_app.shared.OpenExisting(false);
    if ((lpCmdLine && wcsstr(lpCmdLine, L"--start-svc")) ||
        (g_app.generalSettings.enabled && !IsServiceRunning())) {
        LaunchBackgroundServiceIfNeeded();
        if (!g_app.shared.IsValid()) {
            g_app.shared.OpenExisting(false);
        }
    }
    if (g_app.shared.IsValid()) {
        if (!g_app.shared.IsReadOnly()) {
            InterlockedExchange(&g_app.shared.Get()->trayPid, static_cast<LONG>(GetCurrentProcessId()));
            g_app.shared.SetTraceLogEnabled(g_app.generalSettings.enableTraceLog);
        }
        g_app.editingCfg = g_app.shared.Get()->config;
        g_app.generalSettings.chromiumBoostMode = g_app.shared.GetChromiumBoostMode();
        g_app.lastObservedGen = static_cast<uint32_t>(g_app.shared.Get()->generation);
    }

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = TrayWndProc;
    wc.hInstance     = hInstance;
    wc.hIcon         = g_app.balloonIconInfo ? g_app.balloonIconInfo : g_app.iconActive;
    wc.hIconSm       = g_app.iconActive;
    wc.lpszClassName = kTrayWindowClass;
    RegisterClassExW(&wc);

    g_wmTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    std::wstring trayWinTitle = i18n::Tr("app.toast.brand");
    g_app.hwndTray = CreateWindowExW(0, kTrayWindowClass, trayWinTitle.c_str(), 0, 0, 0, 0, 0, nullptr, nullptr, hInstance, nullptr);
    if (g_app.hwndTray && g_wmTaskbarCreated != 0) {
        // Allow TaskbarCreated & safe CLI messages from medium-IL processes even when tray is elevated
        ChangeWindowMessageFilterEx(g_app.hwndTray, g_wmTaskbarCreated, MSGFLT_ALLOW, nullptr);
        ChangeWindowMessageFilterEx(g_app.hwndTray, WM_SYNC_UI_THEME, MSGFLT_ALLOW, nullptr);
        ChangeWindowMessageFilterEx(g_app.hwndTray, WM_SYNC_UPDATE_CHANNEL, MSGFLT_ALLOW, nullptr);
        ChangeWindowMessageFilterEx(g_app.hwndTray, WM_OPEN_PREVIEW_FROM_CLI, MSGFLT_ALLOW, nullptr);
    }
    if (g_app.hwndTray) {
        AllowDarkModeOnHwnd(g_app.hwndTray, g_app.trayMenuDarkMode);
    }

    RegisterHotKey(g_app.hwndTray, kHotkeyEmergency, MOD_CONTROL | MOD_ALT | MOD_SHIFT | MOD_NOREPEAT, VK_F12);
    SetTimer(g_app.hwndTray, kSyncTimerId, 1500, nullptr);
    SetTimer(g_app.hwndTray, kBgUpdateTimerId, 4000, nullptr);

    EnsureTrayIconAdded();
    RefreshDiagFailureStatus(false);
    UpdateTrayIconAndTitle();
    SyncSelfTrayHook(g_app.generalSettings.applyToTray);

    if (lpCmdLine && wcsstr(lpCmdLine, L"--preview")) {
        OpenOrFocusPreviewWindow();
    }

    if (LoadAndConsumePendingUpgradeReport(g_app.pendingUpgradeReport)) {
        PostMessageW(g_app.hwndTray, WM_SHOW_POST_UPGRADE_RPT, 0, 0);
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    ShutdownSelfTrayHook();

    if (g_app.shared.IsValid() && !g_app.shared.IsReadOnly()) {
        InterlockedExchange(&g_app.shared.Get()->trayPid, 0);
    }
    g_app.previewEngine.Shutdown();
    if (g_app.hBrWindowBg) DeleteObject(g_app.hBrWindowBg);
    if (g_app.hBrInputBg)  DeleteObject(g_app.hBrInputBg);
    if (g_app.uiFont) DeleteObject(g_app.uiFont);
    if (g_app.uiBoldFont) DeleteObject(g_app.uiBoldFont);
    if (g_app.iconActive) DestroyIcon(g_app.iconActive);
    if (g_app.iconInactive) DestroyIcon(g_app.iconInactive);
    if (g_app.iconStopped) DestroyIcon(g_app.iconStopped);
    if (g_app.balloonIconInfo) DestroyIcon(g_app.balloonIconInfo);
    if (g_app.balloonIconWarn) DestroyIcon(g_app.balloonIconWarn);
    if (hSingle) CloseHandle(hSingle);
    return 0;
}
