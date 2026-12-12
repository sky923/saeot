#include "titlebar_hook.h"
#include "hook_state.h"
#include "../common/saeot_diag.h"
#include "../common/saeot_process_probe.h"
#include "../engine/macos_color_emoji.h"

#include "saeot_hook_api.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace saeot::hook {

namespace {

constexpr wchar_t  kOverlayClassName[] = L"SaeotTitlebarEmojiOverlay_v1";
constexpr UINT_PTR kSettleTimerId      = 0x5A301u;
constexpr UINT_PTR kWatchdogTimerId    = 0x5A303u;
constexpr UINT     kMsgOverlayReveal   = WM_APP + 0x5A1;
constexpr UINT     kMsgOverlaySync     = WM_APP + 0x5A2;
// Transition settle timing:
// - When Windows Minimize/Maximize window animations are ENABLED, wait for Windows 11's ~250ms
//   DWM transition animation (+ 1 VSync margin = 270ms) before switching back to the color-emoji
//   overlay so the overlay never pops in mid-scale.
// - When animations are DISABLED, Maximize/Restore switches IMMEDIATELY (0ms delay)!
// - Non-animation geometry/display settles (WM_DPICHANGED / WM_DISPLAYCHANGE / stability poll)
//   use a 1-frame (16ms) check.
constexpr UINT     kMinMaxAnimSettleMs = 270u;
constexpr UINT     kSettlePollMs       = 16u;
constexpr UINT     kWatchdogIntervalMs = 50u;

enum class HandoffSettleMode : uint8_t {
    None = 0,        // Stay hidden until restored (SC_MINIMIZE, SW_HIDE, cloaked, Snap Bar hover)
    QuickFrame,      // 1-frame settle (16ms): WM_DPICHANGED, WM_DISPLAYCHANGE, Win+Tab, external drift
    MinMaxAnimation, // Minimize/Maximize/Restore/Snap animation: kMinMaxAnimSettleMs if enabled, else 0ms immediate
};

// Dynamic UxTheme & DWM API declarations (zero new static DLL imports in saeot_hook!)
struct SaeotWtaOptions {
    DWORD dwFlags;
    DWORD dwMask;
};
constexpr int   kWtaNonClient       = 1;
constexpr DWORD kWtncaNoDrawCaption = 0x00000001u;

constexpr DWORD kDwmwaNcRenderingPolicy      = 2;
constexpr DWORD kDwmwaCaptionButtonBounds    = 5;
constexpr DWORD kDwmwaExtendedFrameBounds    = 9;
constexpr DWORD kDwmwaCloaked                = 14;
constexpr DWORD kDwmwaUseImmersiveDarkMode19 = 19;
constexpr DWORD kDwmwaUseImmersiveDarkMode20 = 20;
constexpr DWORD kDwmwaWindowCornerPreference = 33;
constexpr DWORD kDwmNcrpDisabled             = 1;
constexpr DWORD kDwmWcpDoNotRound            = 1;

using FnSetWindowThemeAttribute     = HRESULT(WINAPI*)(HWND, int, LPCVOID, DWORD);
using FnDwmGetWindowAttribute       = HRESULT(WINAPI*)(HWND, DWORD, PVOID, DWORD);
using FnDwmSetWindowAttribute       = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
using FnDwmGetColorizationColor     = HRESULT(WINAPI*)(DWORD*, BOOL*);
using FnGetDpiForWindow             = UINT(WINAPI*)(HWND);
using FnGetDpiForMonitor            = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
using FnPhysicalToLogicalPointPMDpi = BOOL(WINAPI*)(HWND, LPPOINT);

using FnDefWindowProcW = LRESULT(WINAPI*)(HWND, UINT, WPARAM, LPARAM);
using FnDefWindowProcA = LRESULT(WINAPI*)(HWND, UINT, WPARAM, LPARAM);
using FnDefDlgProcW    = LRESULT(WINAPI*)(HWND, UINT, WPARAM, LPARAM);
using FnShowWindow     = BOOL(WINAPI*)(HWND, int);
using FnSetWindowTextW = BOOL(WINAPI*)(HWND, LPCWSTR);
using FnSetWindowTextA = BOOL(WINAPI*)(HWND, LPCSTR);

FnSetWindowThemeAttribute     g_pSetWindowThemeAttribute     = nullptr;
FnDwmGetWindowAttribute       g_pDwmGetWindowAttribute       = nullptr;
FnDwmSetWindowAttribute       g_pDwmSetWindowAttribute       = nullptr;
FnDwmGetColorizationColor     g_pDwmGetColorizationColor     = nullptr;
FnGetDpiForWindow             g_pGetDpiForWindow             = nullptr;
FnGetDpiForMonitor            g_pGetDpiForMonitor            = nullptr;
FnPhysicalToLogicalPointPMDpi g_pPhysicalToLogicalPointPMDpi = nullptr;
std::atomic<bool>             g_dynApisResolved{false};

FnDefWindowProcW g_origDefWindowProcW = nullptr;
FnDefWindowProcA g_origDefWindowProcA = nullptr;
FnDefDlgProcW    g_origDefDlgProcW    = nullptr;
FnShowWindow     g_origShowWindow     = nullptr;
FnSetWindowTextW g_origSetWindowTextW = nullptr;
FnSetWindowTextA g_origSetWindowTextA = nullptr;

void* g_targetDefWindowProcW = nullptr;
void* g_targetDefWindowProcA = nullptr;
void* g_targetDefDlgProcW    = nullptr;
void* g_targetShowWindow     = nullptr;
void* g_targetSetWindowTextW = nullptr;
void* g_targetSetWindowTextA = nullptr;

std::atomic<bool>     g_overlayClassRegistered{false};
std::atomic<uint64_t> g_captionFaceKey{0};

// Cached DWM accent theme settings (refreshed only on WM_THEMECHANGED / WM_SETTINGCHANGE)
struct CachedDwmTheme {
    bool  loaded             = false;
    bool  colorPrevalence    = false;
    bool  hasInactiveAccent  = false;
    bool  appsLightTheme     = true;
    DWORD accentAbgr         = 0xFF0078D4u;
    DWORD accentInactiveAbgr = 0xFF0078D4u;
};
std::mutex     g_themeMutex;
CachedDwmTheme g_dwmTheme;

struct TitlebarOverlayState {
    HWND         overlayHwnd     = nullptr;
    DWORD        ownerTid        = 0;
    bool         captionHidden   = false;
    bool         visible         = false;
    bool         isActive        = true;
    bool         inSizeMove      = false;
    bool         snapBarEngaged  = false; // True ONLY while cursor/window is inside Windows 11 top Snap Bar shrink zone
    bool         inHandoff       = false; // True ONLY during actual DWM transform/animation (Snap Bar, Max/Min, Rotation, Win+Tab)
    bool         hasBaselineGeom = false;
    bool         lastZoomed      = false;
    bool         wasIconic       = false;
    int          lastX           = 0;
    int          lastY           = 0;
    int          lastW           = 0;
    int          lastH           = 0;
    int          relOffsetX      = 0;     // Cached (capRc.left - winRc.left) for 0-lag synchronous 1:1 drag move
    int          relOffsetY      = 0;     // Cached (capRc.top  - winRc.top)  for 0-lag synchronous 1:1 drag move
    RECT         lastWinRc       = {};
    RECT         settleCheckRc   = {};
    UINT         lastDpi         = 96;
    COLORREF     lastFgColor     = 0;
    uint32_t     lastConfigGen   = 0;
    ULONGLONG    settleUntilTick = 0;
    std::wstring lastTitle;
};

struct ThreadHookPair {
    HHOOK cwp    = nullptr; // Pre-WndProc: zero-lag synchronous drag lockstep + Snap Bar / SC_MIN/MAX/RESTORE capture (incl. conhost.exe)
    HHOOK cwpRet = nullptr; // Post-WndProc: WM_EXITSIZEMOVE / WM_WINDOWPOSCHANGED / WM_SIZE / WM_SETTEXT / WM_DESTROY
};

std::mutex g_overlayMutex;
std::unordered_map<HWND, TitlebarOverlayState> g_overlays;
std::unordered_map<DWORD, ThreadHookPair> g_threadHooks;
std::atomic<size_t> g_activeOverlayCount{0};

struct TitlebarGuard {
    TitlebarGuard() noexcept { AdjustTitlebarReentrancyDepth(+1); }
    ~TitlebarGuard() noexcept { AdjustTitlebarReentrancyDepth(-1); }
};

// Queries live Windows 11 Minimize/Maximize window animation preference.
// Honors BOTH "Animate windows when minimizing and maximizing" (SPI_GETANIMATION::iMinAnimate)
// AND Settings -> Accessibility -> Visual effects -> "Animation effects" (SPI_GETCLIENTAREAANIMATION).
bool IsWindowMinMaxAnimationEnabled() noexcept {
    ANIMATIONINFO ai{};
    ai.cbSize = sizeof(ai);
    if (SystemParametersInfoW(SPI_GETANIMATION, sizeof(ai), &ai, 0) && ai.iMinAnimate == 0) {
        return false;
    }
    BOOL clientAnim = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &clientAnim, 0) && !clientAnim) {
        return false;
    }
    return true;
}

UINT ResolveSettleDelayMs(HandoffSettleMode mode) noexcept {
    switch (mode) {
        case HandoffSettleMode::MinMaxAnimation:
            return IsWindowMinMaxAnimationEnabled() ? kMinMaxAnimSettleMs : 0u;
        case HandoffSettleMode::QuickFrame:
            return kSettlePollMs;
        default:
            return 0u;
    }
}

void SafeUpdateTitlebar(HWND hwnd, UINT msg, WPARAM wParam, DWORD* outExCode);
void EnterNativeHandoff(HWND hwnd, bool keepInSizeMove, HandoffSettleMode settleMode, bool markIconic = false) noexcept;

void SetNativeCaptionHidden(HWND hwnd, bool hide) noexcept {
    if (!g_pSetWindowThemeAttribute || !hwnd || !IsWindow(hwnd)) return;
    SaeotWtaOptions opt{};
    opt.dwFlags = hide ? kWtncaNoDrawCaption : 0u;
    opt.dwMask  = kWtncaNoDrawCaption;
    g_pSetWindowThemeAttribute(hwnd, kWtaNonClient, &opt, sizeof(opt));
}

void HideOverlayWindowNow(HWND overlayHwnd) noexcept {
    if (!overlayHwnd || !IsWindow(overlayHwnd)) return;
    if (g_origShowWindow) g_origShowWindow(overlayHwnd, SW_HIDE);
    else ShowWindow(overlayHwnd, SW_HIDE);
}

bool IsOverlayTrackedWindow(HWND hwnd) noexcept {
    if (!hwnd || g_activeOverlayCount.load(std::memory_order_acquire) == 0) {
        return false;
    }
    std::lock_guard<std::mutex> lock(g_overlayMutex);
    return g_overlays.find(hwnd) != g_overlays.end();
}

bool IsWindowCloaked(HWND hwnd) noexcept {
    if (!g_pDwmGetWindowAttribute || !hwnd) return false;
    DWORD cloaked = 0;
    return SUCCEEDED(g_pDwmGetWindowAttribute(hwnd, kDwmwaCloaked, &cloaked, sizeof(cloaked))) && cloaked != 0;
}

// Detects Windows 11 Shell Task View (Win+Tab), Alt+Tab, and Snap Assist hosts where DWM
// shrinks/transforms desktop windows into live thumbnails without changing GetWindowRect.
// Note: Do NOT scan FindWindowExW("XamlExplorerHostIslandWindow") indiscriminately because
// Windows 11 pre-creates a dormant visible XamlExplorerHostIslandWindow (title="") at the top
// of the monitor the instant ANY normal window drag begins even when the Snap Bar is NOT open!
bool IsShellMultitaskingOrSnapActive() noexcept {
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    wchar_t cls[96]{};
    int n = GetClassNameW(fg, cls, _countof(cls));
    if (n > 0 &&
        (_wcsicmp(cls, L"MultitaskingViewFrame") == 0 ||
         _wcsicmp(cls, L"TaskSwitcherWnd") == 0 ||
         _wcsicmp(cls, L"ForegroundStaging") == 0 ||
         _wcsicmp(cls, L"XamlExplorerHostIslandWindow") == 0))
    {
        return true;
    }
    return false;
}

// Detects when an interactive drag triggers Windows 11's Top Snap Layouts Drag Bar
// (화면 상단의 화면 분할 도우미), which shrinks the dragged window in DWM without changing GetWindowRect!
// Uses a tight top-edge trigger (24dp) and hysteresis release (200dp, full Snap Bar drop height)
// so normal 1:1 dragging across 95% of the screen NEVER flickers or drops color emojis!
bool IsTopSnapBarActiveForDrag(bool alreadyEngaged, UINT dpi) noexcept {
    if (IsShellMultitaskingOrSnapActive()) return true;

    POINT pt{};
    if (!GetCursorPos(&pt)) return false;
    HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    if (!hMon) return false;
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hMon, &mi)) return false;

    const int effDpi = (dpi >= 96u && dpi <= 384u) ? static_cast<int>(dpi) : 96;
    const int triggerY = mi.rcMonitor.top + MulDiv(alreadyEngaged ? 200 : 24, effDpi, 96);
    return pt.y <= triggerY;
}

// Detects when releasing an interactive drag at a monitor edge will trigger an Aero Snap / Maximize animation
bool IsCursorAtScreenSnapEdge(UINT dpi) noexcept {
    POINT pt{};
    if (!GetCursorPos(&pt)) return false;
    HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    if (!hMon) return false;
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hMon, &mi)) return false;

    const int effDpi = (dpi >= 96u && dpi <= 384u) ? static_cast<int>(dpi) : 96;
    const int edgeX  = MulDiv(10, effDpi, 96);
    const int edgeTop = MulDiv(24, effDpi, 96);
    return (pt.y <= mi.rcMonitor.top + edgeTop) ||
           (pt.x <= mi.rcMonitor.left + edgeX) ||
           (pt.x >= mi.rcMonitor.right - edgeX);
}

// Atomically hands titlebar rendering back to dwm.exe ONLY during genuine DWM GPU transforms:
//   1. Hides the layered overlay immediately (zero chance of wrong scale / floating position!)
//   2. Clears WTNCA_NODRAWCAPTION so dwm.exe draws the title natively inside hwnd's own visual
//      in 100% hardware transform lockstep!
void EnterNativeHandoff(HWND hwnd, bool keepInSizeMove, HandoffSettleMode settleMode, bool markIconic) noexcept {
    if (!hwnd) return;
    const bool scheduleSettle = (settleMode != HandoffSettleMode::None);
    const UINT settleMs = ResolveSettleDelayMs(settleMode);
    if (settleMode == HandoffSettleMode::MinMaxAnimation && settleMs == 0u) {
        // Minimize/Maximize animations are DISABLED: switch immediately with zero handoff delay!
        HWND overlayHwnd = nullptr;
        {
            std::lock_guard<std::mutex> lock(g_overlayMutex);
            auto it = g_overlays.find(hwnd);
            if (it == g_overlays.end() || !it->second.overlayHwnd) return;
            overlayHwnd = it->second.overlayHwnd;
            if (!keepInSizeMove) {
                it->second.inSizeMove     = false;
                it->second.snapBarEngaged = false;
            }
            it->second.inHandoff       = false;
            it->second.settleUntilTick = 0;
        }
        TitlebarGuard guard;
        KillTimer(overlayHwnd, kSettleTimerId);
        return;
    }

    HWND overlayHwnd = nullptr;
    bool needRestoreCaption = false;
    bool needStartTimer = false;
    UINT timerDelayMs = settleMs;

    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        auto it = g_overlays.find(hwnd);
        if (it == g_overlays.end() || !it->second.overlayHwnd) return;

        auto& st = it->second;
        overlayHwnd = st.overlayHwnd;
        if (!keepInSizeMove) {
            st.inSizeMove     = false;
            st.snapBarEngaged = false;
        }
        if (markIconic) {
            st.wasIconic = true;
        }
        const ULONGLONG nowTick = GetTickCount64();
        const bool alreadyWaitingAnim =
            st.inHandoff && scheduleSettle && st.settleUntilTick > nowTick &&
            (st.settleUntilTick - nowTick) >= (settleMs > 40u ? settleMs - 40u : 0u);

        st.inHandoff = true;
        st.visible   = false;
        if (st.captionHidden) {
            st.captionHidden = false;
            needRestoreCaption = true;
        }
        if (scheduleSettle) {
            GetWindowRect(hwnd, &st.settleCheckRc);
            if (!alreadyWaitingAnim) {
                const ULONGLONG targetTick = nowTick + settleMs;
                if (targetTick > st.settleUntilTick) {
                    st.settleUntilTick = targetTick;
                }
                timerDelayMs = static_cast<UINT>(std::max<ULONGLONG>(
                    kSettlePollMs,
                    (st.settleUntilTick > nowTick) ? (st.settleUntilTick - nowTick) : settleMs));
                needStartTimer = true;
            }
        } else {
            st.settleUntilTick = 0;
        }
    }

    TitlebarGuard guard;
    KillTimer(overlayHwnd, kWatchdogTimerId);
    HideOverlayWindowNow(overlayHwnd);
    if (needRestoreCaption) {
        SetNativeCaptionHidden(hwnd, false);
    }
    if (!scheduleSettle) {
        KillTimer(overlayHwnd, kSettleTimerId);
    } else if (needStartTimer) {
        SetTimer(overlayHwnd, kSettleTimerId, timerDelayMs, nullptr);
    }
}

// Synchronous zero-lag drag follow called in WH_CALLWNDPROC(WM_WINDOWPOSCHANGING) BEFORE hwnd
// commits its move! Keeps full-color emojis locked 1:1 during normal desktop dragging, and
// instantaneously switches to native DWM caption the moment the top Snap Bar engages!
void HandleInteractiveDragStep(HWND hwnd, const WINDOWPOS* wp) noexcept {
    if (!hwnd || !wp) return;

    HWND overlayHwnd = nullptr;
    UINT dpi = 96;
    bool inSizeMove = false;
    bool wasSnapBar = false;
    bool isVisible  = false;
    bool inHandoff  = false;
    int  relX = 0, relY = 0;
    int  prevWinW = 0, prevWinH = 0;

    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        auto it = g_overlays.find(hwnd);
        if (it == g_overlays.end() || !it->second.overlayHwnd) return;
        auto& st = it->second;
        inSizeMove  = st.inSizeMove;
        wasSnapBar  = st.snapBarEngaged;
        isVisible   = st.visible;
        inHandoff   = st.inHandoff;
        overlayHwnd = st.overlayHwnd;
        dpi         = st.lastDpi;
        relX        = st.relOffsetX;
        relY        = st.relOffsetY;
        prevWinW    = st.lastWinRc.right - st.lastWinRc.left;
        prevWinH    = st.lastWinRc.bottom - st.lastWinRc.top;
    }

    if (!inSizeMove) return;

    const bool snapBarNow = IsTopSnapBarActiveForDrag(wasSnapBar, dpi);
    if (snapBarNow) {
        if (!wasSnapBar || !inHandoff) {
            {
                std::lock_guard<std::mutex> lock(g_overlayMutex);
                auto it = g_overlays.find(hwnd);
                if (it != g_overlays.end()) it->second.snapBarEngaged = true;
            }
            EnterNativeHandoff(hwnd, /*keepInSizeMove=*/true, HandoffSettleMode::None);
        }
        return;
    }

    if (wasSnapBar) {
        // User dragged back DOWN out of the Snap Bar without releasing: restore full-color
        // emojis immediately on the next frame (zero artificial delay)!
        {
            std::lock_guard<std::mutex> lock(g_overlayMutex);
            auto it = g_overlays.find(hwnd);
            if (it != g_overlays.end()) {
                it->second.snapBarEngaged  = false;
                it->second.inHandoff       = false;
                it->second.settleUntilTick = 0;
            }
        }
        TitlebarGuard guard;
        KillTimer(overlayHwnd, kSettleTimerId);
        PostMessageW(overlayHwnd, kMsgOverlaySync, 0, 0);
        return;
    }

    // Normal 1:1 desktop drag (pure move): Windows 11's modal drag loop often omits SWP_NOSIZE
    // in WM_WINDOWPOSCHANGING and passes cx==prevWinW, cy==prevWinH instead!
    const bool sameSize = ((wp->flags & SWP_NOSIZE) != 0) || (wp->cx == prevWinW && wp->cy == prevWinH);
    if (isVisible && !inHandoff && (wp->flags & SWP_NOMOVE) == 0 && sameSize) {
        const int newX = wp->x + relX;
        const int newY = wp->y + relY;
        {
            std::lock_guard<std::mutex> lock(g_overlayMutex);
            auto it = g_overlays.find(hwnd);
            if (it != g_overlays.end()) {
                const int w = it->second.lastWinRc.right - it->second.lastWinRc.left;
                const int h = it->second.lastWinRc.bottom - it->second.lastWinRc.top;
                it->second.lastX = newX;
                it->second.lastY = newY;
                it->second.lastWinRc = { wp->x, wp->y, wp->x + w, wp->y + h };
            }
        }
        TitlebarGuard guard;
        SetWindowPos(overlayHwnd, nullptr, newX, newY, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSENDCHANGING);
    }
}

void HandleEnterSizeMove(HWND hwnd) noexcept {
    if (!hwnd) return;
    UINT dpi = 96;
    bool tracked = false;
    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        auto it = g_overlays.find(hwnd);
        if (it != g_overlays.end() && it->second.overlayHwnd) {
            it->second.inSizeMove     = true;
            it->second.snapBarEngaged = false;
            dpi = it->second.lastDpi;
            tracked = true;
        }
    }
    if (!tracked) return;

    // Only hand off immediately if cursor is ALREADY inside the top Snap Bar zone!
    // Otherwise keep full-color emojis 100% visible throughout the drag!
    if (IsTopSnapBarActiveForDrag(false, dpi)) {
        {
            std::lock_guard<std::mutex> lock(g_overlayMutex);
            auto it = g_overlays.find(hwnd);
            if (it != g_overlays.end()) it->second.snapBarEngaged = true;
        }
        EnterNativeHandoff(hwnd, /*keepInSizeMove=*/true, HandoffSettleMode::None);
    }
}

void HandleExitSizeMove(HWND hwnd) noexcept {
    if (!hwnd) return;
    UINT dpi = 96;
    bool needSnapSettle = false;
    bool tracked = false;
    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        auto it = g_overlays.find(hwnd);
        if (it != g_overlays.end() && it->second.overlayHwnd) {
            auto& st = it->second;
            tracked = true;
            dpi = st.lastDpi;
            const bool isZoomedNow = (IsZoomed(hwnd) != FALSE);
            if (st.snapBarEngaged || st.inHandoff || st.lastZoomed != isZoomedNow || IsCursorAtScreenSnapEdge(dpi)) {
                needSnapSettle = true;
            }
            st.inSizeMove     = false;
            st.snapBarEngaged = false;
        }
    }
    if (!tracked) return;

    if (needSnapSettle) {
        if (IsWindowMinMaxAnimationEnabled()) {
            // Released on Snap Bar or screen edge while animations are enabled:
            // keep native DWM caption active for the animation duration, then restore color emoji!
            EnterNativeHandoff(hwnd, /*keepInSizeMove=*/false, HandoffSettleMode::MinMaxAnimation);
        } else {
            // Animations disabled: switch back to color-emoji titlebar immediately (0ms)!
            {
                std::lock_guard<std::mutex> lock(g_overlayMutex);
                auto it = g_overlays.find(hwnd);
                if (it != g_overlays.end()) {
                    it->second.inHandoff       = false;
                    it->second.settleUntilTick = 0;
                }
            }
            DWORD ex = 0;
            SafeUpdateTitlebar(hwnd, kMsgOverlayReveal, 0, &ex);
            if (ex != 0) GetHookState().RecordFaultAndTripBreaker(L"Titlebar::ExitSizeMoveInstant", ex);
        }
    } else {
        // Normal 1:1 drag/resize finished cleanly in open desktop space: overlay never hid once;
        // perform one exact final geometry sync!
        DWORD ex = 0;
        SafeUpdateTitlebar(hwnd, WM_EXITSIZEMOVE, 0, &ex);
        if (ex != 0) GetHookState().RecordFaultAndTripBreaker(L"Titlebar::ExitSizeMove", ex);
    }
}

bool IsTrackedTitlebarRetMessage(UINT msg) noexcept {
    switch (msg) {
        case WM_WINDOWPOSCHANGED:
        case WM_MOVE:
        case WM_SIZE:
        case WM_NCACTIVATE:
        case WM_SETTEXT:
        case WM_NCPAINT:
        case WM_SHOWWINDOW:
        case WM_DESTROY:
        case WM_DPICHANGED:
        case WM_DISPLAYCHANGE:
        case WM_THEMECHANGED:
        case WM_SETTINGCHANGE:
        case WM_STYLECHANGED:
        case WM_EXITSIZEMOVE:
            return true;
        default:
            return false;
    }
}

// Per-thread PRE-WndProc hook installed lazily ONLY on UI threads owning an active overlay.
// Catches WM_ENTERSIZEMOVE, WM_WINDOWPOSCHANGING (zero-lag 1:1 drag + instant Snap Bar handoff!),
// WM_SYSCOMMAND (SC_MINIMIZE/SC_MAXIMIZE/SC_RESTORE), WM_DPICHANGED, and WM_DISPLAYCHANGE
// BEFORE custom WndProcs (e.g. conhost.exe ConsoleWindowProc) consume them!
LRESULT CALLBACK TitlebarCallWndProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && lParam != 0) {
        const auto* cw = reinterpret_cast<const CWPSTRUCT*>(lParam);
        if (cw->hwnd &&
            GetTitlebarReentrancyDepth() == 0 &&
            !ReentrancyGuard::IsInsideHook())
        {
            if (cw->message == WM_WINDOWPOSCHANGING && cw->lParam != 0) {
                if (IsOverlayTrackedWindow(cw->hwnd)) {
                    LastErrorGuard errGuard;
                    HandleInteractiveDragStep(cw->hwnd, reinterpret_cast<const WINDOWPOS*>(cw->lParam));
                }
            } else if (cw->message == WM_ENTERSIZEMOVE) {
                if (IsOverlayTrackedWindow(cw->hwnd)) {
                    LastErrorGuard errGuard;
                    HandleEnterSizeMove(cw->hwnd);
                }
            } else if (cw->message == WM_SYSCOMMAND) {
                const UINT sc = static_cast<UINT>(cw->wParam & 0xFFF0u);
                if (sc == SC_MINIMIZE) {
                    if (IsOverlayTrackedWindow(cw->hwnd)) {
                        LastErrorGuard errGuard;
                        EnterNativeHandoff(cw->hwnd, false, HandoffSettleMode::None, /*markIconic=*/true);
                    }
                } else if (sc == SC_MAXIMIZE || sc == SC_RESTORE) {
                    if (IsOverlayTrackedWindow(cw->hwnd) && IsWindowMinMaxAnimationEnabled()) {
                        LastErrorGuard errGuard;
                        EnterNativeHandoff(cw->hwnd, false, HandoffSettleMode::MinMaxAnimation);
                    }
                }
            } else if (cw->message == WM_DPICHANGED || cw->message == WM_DISPLAYCHANGE) {
                if (IsOverlayTrackedWindow(cw->hwnd)) {
                    LastErrorGuard errGuard;
                    EnterNativeHandoff(cw->hwnd, false, HandoffSettleMode::QuickFrame);
                }
            }
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

// Per-thread POST-WndProc hook installed lazily ONLY on UI threads owning an active overlay.
// Catches WM_EXITSIZEMOVE / WM_WINDOWPOSCHANGED / WM_SIZE / WM_MOVE / WM_SETTEXT / WM_DESTROY
// AFTER custom WndProcs (e.g. conhost.exe ConsoleWindowProc) return 0 without calling DefWindowProcW!
LRESULT CALLBACK TitlebarCallWndRetProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && lParam != 0) {
        const auto* cw = reinterpret_cast<const CWPRETSTRUCT*>(lParam);
        if (cw->hwnd &&
            IsTrackedTitlebarRetMessage(cw->message) &&
            GetTitlebarReentrancyDepth() == 0 &&
            !ReentrancyGuard::IsInsideHook())
        {
            bool skipZOrderNoop = false;
            if (cw->message == WM_WINDOWPOSCHANGED && cw->lParam != 0) {
                const auto* wp = reinterpret_cast<const WINDOWPOS*>(cw->lParam);
                constexpr UINT kGeomOrVisFlags = SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW | SWP_HIDEWINDOW | SWP_FRAMECHANGED;
                if ((wp->flags & kGeomOrVisFlags) == (SWP_NOMOVE | SWP_NOSIZE)) {
                    skipZOrderNoop = true;
                }
            }
            if (!skipZOrderNoop && IsOverlayTrackedWindow(cw->hwnd)) {
                LastErrorGuard errGuard;
                if (cw->message == WM_EXITSIZEMOVE) {
                    HandleExitSizeMove(cw->hwnd);
                } else {
                    DWORD ex = 0;
                    SafeUpdateTitlebar(cw->hwnd, cw->message, cw->wParam, &ex);
                    if (ex != 0) GetHookState().RecordFaultAndTripBreaker(L"Titlebar::CallWndRet", ex);
                }
            }
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

void EnsureThreadHooksInstalled(DWORD tid) {
    if (tid == 0) return;
    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        auto it = g_threadHooks.find(tid);
        if (it != g_threadHooks.end() && it->second.cwp != nullptr && it->second.cwpRet != nullptr) {
            return;
        }
    }
    HHOOK hCwp    = SetWindowsHookExW(WH_CALLWNDPROC,    TitlebarCallWndProc,    nullptr, tid);
    HHOOK hCwpRet = SetWindowsHookExW(WH_CALLWNDPROCRET, TitlebarCallWndRetProc, nullptr, tid);

    HHOOK dropCwp = nullptr, dropCwpRet = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        auto& pair = g_threadHooks[tid];
        if (!pair.cwp && hCwp) pair.cwp = hCwp;
        else dropCwp = hCwp;
        if (!pair.cwpRet && hCwpRet) pair.cwpRet = hCwpRet;
        else dropCwpRet = hCwpRet;
    }
    if (dropCwp) UnhookWindowsHookEx(dropCwp);
    if (dropCwpRet) UnhookWindowsHookEx(dropCwpRet);
}

ThreadHookPair PopUnusedThreadHooksLocked(DWORD tid) {
    ThreadHookPair out{};
    if (tid == 0) return out;
    for (const auto& kv : g_overlays) {
        if (kv.second.ownerTid == tid) {
            return out;
        }
    }
    auto hit = g_threadHooks.find(tid);
    if (hit == g_threadHooks.end()) {
        return out;
    }
    out = hit->second;
    g_threadHooks.erase(hit);
    return out;
}

void UnhookThreadPair(const ThreadHookPair& pair) {
    if (pair.cwp) UnhookWindowsHookEx(pair.cwp);
    if (pair.cwpRet) UnhookWindowsHookEx(pair.cwpRet);
}

LRESULT CALLBACK OverlayWndProc(HWND hwndOverlay, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == kMsgOverlaySync) {
        HWND owner = GetWindow(hwndOverlay, GW_OWNER);
        if (owner && IsWindow(owner) && GetTitlebarReentrancyDepth() == 0 && !ReentrancyGuard::IsInsideHook()) {
            DWORD ex = 0;
            SafeUpdateTitlebar(owner, WM_SETTEXT, 0, &ex);
            if (ex != 0) GetHookState().RecordFaultAndTripBreaker(L"Titlebar::OverlaySync", ex);
        }
        return 0;
    }
    if (msg == WM_TIMER) {
        if (wParam == kSettleTimerId) {
            HWND owner = GetWindow(hwndOverlay, GW_OWNER);
            if (!owner || !IsWindow(owner)) {
                KillTimer(hwndOverlay, kSettleTimerId);
                return 0;
            }
            if (!IsWindowVisible(owner) || IsIconic(owner)) {
                KillTimer(hwndOverlay, kSettleTimerId);
                return 0;
            }
            if (IsWindowCloaked(owner) || IsShellMultitaskingOrSnapActive()) {
                SetTimer(hwndOverlay, kSettleTimerId, kWatchdogIntervalMs, nullptr);
                return 0;
            }

            RECT curWinRc{};
            GetWindowRect(owner, &curWinRc);
            const ULONGLONG nowTick = GetTickCount64();
            bool stillBusy = false;
            bool stillInSnapBar = false;
            UINT nextDelayMs = kSettlePollMs;
            {
                std::lock_guard<std::mutex> lock(g_overlayMutex);
                auto it = g_overlays.find(owner);
                if (it == g_overlays.end()) {
                    KillTimer(hwndOverlay, kSettleTimerId);
                    return 0;
                }
                auto& st = it->second;
                if (st.snapBarEngaged || (st.inSizeMove && IsTopSnapBarActiveForDrag(st.snapBarEngaged, st.lastDpi))) {
                    st.snapBarEngaged = true;
                    stillInSnapBar = true;
                } else if (st.settleUntilTick != 0 && nowTick < st.settleUntilTick) {
                    // Animation playback duration has not elapsed yet -> keep waiting for remaining duration
                    st.settleCheckRc = curWinRc;
                    nextDelayMs = static_cast<UINT>(std::clamp<ULONGLONG>(st.settleUntilTick - nowTick, kSettlePollMs, 500ULL));
                    stillBusy = true;
                } else if (!st.inSizeMove && !EqualRect(&curWinRc, &st.settleCheckRc)) {
                    // Window rect changed on final frame -> poll 1 more frame (16ms) until stable
                    st.settleCheckRc   = curWinRc;
                    st.settleUntilTick = nowTick + kSettlePollMs;
                    nextDelayMs        = kSettlePollMs;
                    stillBusy          = true;
                } else {
                    st.inHandoff       = false;
                    st.settleUntilTick = 0;
                }
            }
            if (stillInSnapBar) {
                KillTimer(hwndOverlay, kSettleTimerId);
                return 0;
            }
            if (stillBusy) {
                SetTimer(hwndOverlay, kSettleTimerId, nextDelayMs, nullptr);
                return 0;
            }
            KillTimer(hwndOverlay, kSettleTimerId);
            DWORD ex = 0;
            SafeUpdateTitlebar(owner, kMsgOverlayReveal, 0, &ex);
            if (ex != 0) GetHookState().RecordFaultAndTripBreaker(L"Titlebar::OverlayReveal", ex);
            return 0;
        }
        if (wParam == kWatchdogTimerId) {
            HWND owner = GetWindow(hwndOverlay, GW_OWNER);
            if (!owner || !IsWindow(owner)) {
                KillTimer(hwndOverlay, kWatchdogTimerId);
                return 0;
            }
            if (!IsWindowVisible(owner) || IsIconic(owner) || IsWindowCloaked(owner)) {
                EnterNativeHandoff(owner, false, HandoffSettleMode::None, IsIconic(owner) != FALSE);
                return 0;
            }
            if (IsShellMultitaskingOrSnapActive()) {
                EnterNativeHandoff(owner, false, HandoffSettleMode::QuickFrame);
                return 0;
            }

            bool inSizeMove = false;
            bool wasSnapBar = false;
            UINT dpi = 96;
            bool driftedOutsideDrag = false;
            RECT curWinRc{};
            const bool haveRc = (GetWindowRect(owner, &curWinRc) != FALSE);
            {
                std::lock_guard<std::mutex> lock(g_overlayMutex);
                auto it = g_overlays.find(owner);
                if (it != g_overlays.end()) {
                    inSizeMove = it->second.inSizeMove;
                    wasSnapBar = it->second.snapBarEngaged;
                    dpi        = it->second.lastDpi;
                    if (!inSizeMove && haveRc && it->second.visible && it->second.hasBaselineGeom &&
                        !EqualRect(&curWinRc, &it->second.lastWinRc))
                    {
                        driftedOutsideDrag = true;
                    }
                }
            }
            if (inSizeMove && IsTopSnapBarActiveForDrag(wasSnapBar, dpi)) {
                {
                    std::lock_guard<std::mutex> lock(g_overlayMutex);
                    auto it = g_overlays.find(owner);
                    if (it != g_overlays.end()) it->second.snapBarEngaged = true;
                }
                EnterNativeHandoff(owner, /*keepInSizeMove=*/true, HandoffSettleMode::None);
                return 0;
            }
            if (driftedOutsideDrag) {
                EnterNativeHandoff(owner, false, HandoffSettleMode::QuickFrame);
            }
            return 0;
        }
    }
    return g_origDefWindowProcW ? g_origDefWindowProcW(hwndOverlay, msg, wParam, lParam)
                                : DefWindowProcW(hwndOverlay, msg, wParam, lParam);
}

void ResolveDynamicApisOnce() {
    if (g_dynApisResolved.exchange(true)) return;

    if (HMODULE hUser = GetModuleHandleW(L"user32.dll")) {
        g_pGetDpiForWindow = reinterpret_cast<FnGetDpiForWindow>(GetProcAddress(hUser, "GetDpiForWindow"));
        g_pPhysicalToLogicalPointPMDpi = reinterpret_cast<FnPhysicalToLogicalPointPMDpi>(
            GetProcAddress(hUser, "PhysicalToLogicalPointForPerMonitorDPI"));
    }

    HMODULE hUx = GetModuleHandleW(L"uxtheme.dll");
    if (!hUx) hUx = LoadLibraryW(L"uxtheme.dll");
    if (hUx) {
        g_pSetWindowThemeAttribute = reinterpret_cast<FnSetWindowThemeAttribute>(
            GetProcAddress(hUx, "SetWindowThemeAttribute"));
    }

    HMODULE hDwm = GetModuleHandleW(L"dwmapi.dll");
    if (!hDwm) hDwm = LoadLibraryW(L"dwmapi.dll");
    if (hDwm) {
        g_pDwmGetWindowAttribute   = reinterpret_cast<FnDwmGetWindowAttribute>(GetProcAddress(hDwm, "DwmGetWindowAttribute"));
        g_pDwmSetWindowAttribute   = reinterpret_cast<FnDwmSetWindowAttribute>(GetProcAddress(hDwm, "DwmSetWindowAttribute"));
        g_pDwmGetColorizationColor = reinterpret_cast<FnDwmGetColorizationColor>(GetProcAddress(hDwm, "DwmGetColorizationColor"));
    }

    if (HMODULE hShcore = GetModuleHandleW(L"shcore.dll")) {
        g_pGetDpiForMonitor = reinterpret_cast<FnGetDpiForMonitor>(GetProcAddress(hShcore, "GetDpiForMonitor"));
    }
}

void RefreshDwmThemeCache(bool force) {
    std::lock_guard<std::mutex> lock(g_themeMutex);
    if (g_dwmTheme.loaded && !force) return;

    g_dwmTheme.loaded            = true;
    g_dwmTheme.colorPrevalence   = false;
    g_dwmTheme.hasInactiveAccent = false;
    g_dwmTheme.appsLightTheme    = true;

    HKEY hKey = nullptr;
    bool dwmRegOpened = (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\DWM", 0, KEY_READ, &hKey) == ERROR_SUCCESS);
    if (dwmRegOpened) {
        DWORD val = 0, sz = sizeof(val);
        if (RegQueryValueExW(hKey, L"ColorPrevalence", nullptr, nullptr, reinterpret_cast<LPBYTE>(&val), &sz) == ERROR_SUCCESS) {
            g_dwmTheme.colorPrevalence = (val != 0);
        }
        sz = sizeof(val);
        if (RegQueryValueExW(hKey, L"AccentColor", nullptr, nullptr, reinterpret_cast<LPBYTE>(&val), &sz) == ERROR_SUCCESS) {
            g_dwmTheme.accentAbgr = val;
        }
        sz = sizeof(val);
        if (RegQueryValueExW(hKey, L"AccentColorInactive", nullptr, nullptr, reinterpret_cast<LPBYTE>(&val), &sz) == ERROR_SUCCESS) {
            g_dwmTheme.accentInactiveAbgr = val;
            g_dwmTheme.hasInactiveAccent = true;
        }
        RegCloseKey(hKey);
    } else if (g_pDwmGetColorizationColor) {
        DWORD argb = 0;
        BOOL opaque = FALSE;
        if (SUCCEEDED(g_pDwmGetColorizationColor(&argb, &opaque))) {
            uint8_t r = static_cast<uint8_t>((argb >> 16) & 0xFFu);
            uint8_t g = static_cast<uint8_t>((argb >> 8) & 0xFFu);
            uint8_t b = static_cast<uint8_t>(argb & 0xFFu);
            g_dwmTheme.accentAbgr = 0xFF000000u | (static_cast<DWORD>(b) << 16) | (static_cast<DWORD>(g) << 8) | r;
        }
    }

    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        DWORD val = 1, sz = sizeof(val);
        if (RegQueryValueExW(hKey, L"AppsUseLightTheme", nullptr, nullptr, reinterpret_cast<LPBYTE>(&val), &sz) == ERROR_SUCCESS) {
            g_dwmTheme.appsLightTheme = (val != 0);
        }
        RegCloseKey(hKey);
    }
}

uint64_t EnsureCaptionFontFace() {
    uint64_t cached = g_captionFaceKey.load(std::memory_order_acquire);
    if (cached != 0 && GetGlobalEngine().HasFace(cached)) {
        return cached;
    }

    const wchar_t* candidates[] = {
        L"C:\\Windows\\Fonts\\segoeui.ttf",
        L"C:\\Windows\\Fonts\\malgun.ttf",
        L"C:\\Windows\\Fonts\\arial.ttf"
    };
    for (const wchar_t* path : candidates) {
        if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) continue;
        uint64_t key = ComputeFontKeyHash(path, wcslen(path) * sizeof(wchar_t), 0xCA97104EULL);
        if (GetGlobalEngine().RegisterOrGetFaceFromFile(key, path, 0)) {
            g_captionFaceKey.store(key, std::memory_order_release);
            return key;
        }
    }
    return 0;
}

bool EnsureOverlayClassRegistered() {
    if (g_overlayClassRegistered.load(std::memory_order_acquire)) return true;

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = OverlayWndProc;
    wc.hInstance     = GetModuleHandleW(nullptr);
    wc.lpszClassName = kOverlayClassName;

    if (RegisterClassExW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
        g_overlayClassRegistered.store(true, std::memory_order_release);
        return true;
    }
    return false;
}

bool IsExcludedCustomChromeClass(HWND hwnd) {
    wchar_t cls[96]{};
    int n = GetClassNameW(hwnd, cls, _countof(cls));
    if (n <= 0) return true;
    if (wcscmp(cls, kOverlayClassName) == 0) return true;

    static const wchar_t* kExcludedClasses[] = {
        L"ApplicationFrameWindow",
        L"Windows.UI.Core.CoreWindow",
        L"Chrome_WidgetWin_0",
        L"Chrome_WidgetWin_1",
        L"CabinetWClass",
        L"CASCADIA_HOSTING_WINDOW_CLASS",
        L"MozillaWindowClass",
        L"TaskManagerWindow",
        L"Shell_TrayWnd",
        L"Shell_SecondaryTrayWnd",
        L"Progman",
        L"WorkerW",
        L"#32768",
        L"tooltips_class32",
        L"SaeotTrayControllerClass"
    };
    for (const wchar_t* ex : kExcludedClasses) {
        if (_wcsicmp(cls, ex) == 0) return true;
    }
    return false;
}

bool ComputeCaptionTextRect(HWND hwnd, RECT& outRect, UINT& outDpi) {
    outDpi = g_pGetDpiForWindow ? g_pGetDpiForWindow(hwnd) : 96u;
    if (outDpi == 0) outDpi = 96u;

    if (!g_pDwmGetWindowAttribute) return false;
    if (IsWindowCloaked(hwnd)) return false;

    RECT extRc{};
    if (FAILED(g_pDwmGetWindowAttribute(hwnd, kDwmwaExtendedFrameBounds, &extRc, sizeof(extRc)))) {
        return false;
    }
    RECT capBtnRc{};
    if (FAILED(g_pDwmGetWindowAttribute(hwnd, kDwmwaCaptionButtonBounds, &capBtnRc, sizeof(capBtnRc)))) {
        return false;
    }

    RECT winRc{};
    if (!GetWindowRect(hwnd, &winRc)) return false;

    const int winW = winRc.right - winRc.left;
    const int extW = extRc.right - extRc.left;
    bool convertedViaWin32 = false;
    if (g_pPhysicalToLogicalPointPMDpi) {
        POINT tl{ extRc.left, extRc.top };
        POINT br{ extRc.right, extRc.bottom };
        if (g_pPhysicalToLogicalPointPMDpi(hwnd, &tl) && g_pPhysicalToLogicalPointPMDpi(hwnd, &br)) {
            const int convW = br.x - tl.x;
            if (convW > 0 && winW > 0 && std::abs(convW - winW) <= std::max(32, winW / 6)) {
                if (extW > 0 && std::abs(convW - extW) > 4) {
                    capBtnRc.left   = MulDiv(capBtnRc.left,   convW, extW);
                    capBtnRc.top    = MulDiv(capBtnRc.top,    convW, extW);
                    capBtnRc.right  = MulDiv(capBtnRc.right,  convW, extW);
                    capBtnRc.bottom = MulDiv(capBtnRc.bottom, convW, extW);
                }
                extRc.left   = tl.x;
                extRc.top    = tl.y;
                extRc.right  = br.x;
                extRc.bottom = br.y;
                convertedViaWin32 = true;
            }
        }
    }

    if (!convertedViaWin32 && winW > 0 && extW > 0 &&
        (extRc.left < winRc.left - 16 || extRc.right > winRc.right + 16 || std::abs(extW - winW) > 24)) {
        UINT monDpiX = outDpi, monDpiY = outDpi;
        if (g_pGetDpiForMonitor) {
            HMONITOR hMon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            if (hMon) g_pGetDpiForMonitor(hMon, 0 /*MDT_EFFECTIVE_DPI*/, &monDpiX, &monDpiY);
        }
        if (monDpiX != outDpi && monDpiX > 0) {
            extRc.left      = MulDiv(extRc.left,      static_cast<int>(outDpi), static_cast<int>(monDpiX));
            extRc.top       = MulDiv(extRc.top,       static_cast<int>(outDpi), static_cast<int>(monDpiX));
            extRc.right     = MulDiv(extRc.right,     static_cast<int>(outDpi), static_cast<int>(monDpiX));
            extRc.bottom    = MulDiv(extRc.bottom,    static_cast<int>(outDpi), static_cast<int>(monDpiX));
            capBtnRc.left   = MulDiv(capBtnRc.left,   static_cast<int>(outDpi), static_cast<int>(monDpiX));
            capBtnRc.top    = MulDiv(capBtnRc.top,    static_cast<int>(outDpi), static_cast<int>(monDpiX));
            capBtnRc.right  = MulDiv(capBtnRc.right,  static_cast<int>(outDpi), static_cast<int>(monDpiX));
            capBtnRc.bottom = MulDiv(capBtnRc.bottom, static_cast<int>(outDpi), static_cast<int>(monDpiX));
        } else {
            int borderX = MulDiv(7, static_cast<int>(outDpi), 96);
            extRc.left   = winRc.left + borderX;
            extRc.top    = winRc.top;
            extRc.right  = winRc.right - borderX;
            extRc.bottom = winRc.bottom - borderX;
        }
    }

    const int capBtnW = capBtnRc.right - capBtnRc.left;
    const int capBtnH = capBtnRc.bottom - capBtnRc.top;
    if (capBtnW < 24 || capBtnH < 16 || capBtnH > MulDiv(64, static_cast<int>(outDpi), 96)) {
        return false;
    }

    POINT clientOrigin{ 0, 0 };
    if (!ClientToScreen(hwnd, &clientOrigin)) return false;
    const int topChromeH = clientOrigin.y - extRc.top;
    const int minExpectedCaptionH = MulDiv(20, static_cast<int>(outDpi), 96);
    if (topChromeH < minExpectedCaptionH) {
        return false;
    }

    LONG style   = GetWindowLongW(hwnd, GWL_STYLE);
    LONG exStyle = GetWindowLongW(hwnd, GWL_EXSTYLE);
    if ((exStyle & WS_EX_LAYOUTRTL) != 0) {
        return false;
    }

    bool isToolWindow = (exStyle & WS_EX_TOOLWINDOW) != 0;
    bool hasClassIcon = (GetClassLongPtrW(hwnd, GCLP_HICONSM) != 0) || (GetClassLongPtrW(hwnd, GCLP_HICON) != 0);
    bool hasIcon = !isToolWindow && ((style & WS_SYSMENU) != 0) &&
                   (((exStyle & WS_EX_DLGMODALFRAME) == 0) || hasClassIcon);

    // Empirically verified Windows 11 native DWM caption text origins (96 DPI -> scaled by outDpi):
    //   Normal    + Icon   : icon [9..24],  text origin = extRc.left + 30dp ('H'->31, emoji->32, 6px gap)
    //   Normal    + NoIcon :                text origin = extRc.left +  9dp ('H'->10)
    //   Maximized + Icon   : icon [2..17],  text origin = extRc.left + 23dp ('H'->24, emoji->25, 6px gap)
    //   Maximized + NoIcon :                text origin = extRc.left +  2dp ('H'-> 3)
    const bool isMaximized = (IsZoomed(hwnd) != FALSE);
    const int leftPadDp = hasIcon
        ? (isMaximized ? 23 : 30)
        : (isMaximized ?  2 :  9);
    const int leftPad  = MulDiv(leftPadDp, static_cast<int>(outDpi), 96);
    const int rightPad = MulDiv(8, static_cast<int>(outDpi), 96);

    outRect.left   = extRc.left + leftPad;
    outRect.top    = extRc.top;
    outRect.right  = winRc.left + capBtnRc.left - rightPad;
    outRect.bottom = extRc.top + std::min<int>(topChromeH, capBtnH + 1);

    return (outRect.right - outRect.left) >= 24 && (outRect.bottom - outRect.top) >= 16;
}

COLORREF ComputeCaptionTextColor(HWND hwnd, bool isActive) {
    RefreshDwmThemeCache(false);

    BOOL isDarkWindow = FALSE;
    if (g_pDwmGetWindowAttribute) {
        if (FAILED(g_pDwmGetWindowAttribute(hwnd, kDwmwaUseImmersiveDarkMode20, &isDarkWindow, sizeof(isDarkWindow)))) {
            g_pDwmGetWindowAttribute(hwnd, kDwmwaUseImmersiveDarkMode19, &isDarkWindow, sizeof(isDarkWindow));
        }
    }

    bool colorPrev = false;
    bool hasInactiveAccent = false;
    DWORD accentAbgr = 0;
    DWORD accentInactiveAbgr = 0;
    {
        std::lock_guard<std::mutex> lock(g_themeMutex);
        colorPrev          = g_dwmTheme.colorPrevalence;
        hasInactiveAccent  = g_dwmTheme.hasInactiveAccent;
        accentAbgr         = g_dwmTheme.accentAbgr;
        accentInactiveAbgr = g_dwmTheme.accentInactiveAbgr;
    }

    if (colorPrev && (isActive || hasInactiveAccent)) {
        DWORD col = isActive ? accentAbgr : accentInactiveAbgr;
        uint8_t r = static_cast<uint8_t>(col & 0xFFu);
        uint8_t g = static_cast<uint8_t>((col >> 8) & 0xFFu);
        uint8_t b = static_cast<uint8_t>((col >> 16) & 0xFFu);
        float luma = MacOSGammaBlender::ComputeLuma(r, g, b);
        if (isActive) {
            return (luma > 0.58f) ? RGB(20, 20, 24) : RGB(255, 255, 255);
        }
        return (luma > 0.58f) ? RGB(105, 105, 112) : RGB(215, 215, 222);
    }

    if (isDarkWindow) {
        return isActive ? RGB(248, 248, 252) : RGB(158, 158, 166);
    }
    return isActive ? RGB(22, 22, 26) : RGB(118, 118, 124);
}

void DetachOverlayLocked(HWND hwnd, TitlebarOverlayState& st) {
    if (st.overlayHwnd && IsWindow(st.overlayHwnd)) {
        KillTimer(st.overlayHwnd, kSettleTimerId);
        KillTimer(st.overlayHwnd, kWatchdogTimerId);
        if (!DestroyWindow(st.overlayHwnd)) {
            ShowWindowAsync(st.overlayHwnd, SW_HIDE);
            PostMessageW(st.overlayHwnd, WM_CLOSE, 0, 0);
        }
    }
    st.overlayHwnd    = nullptr;
    st.visible        = false;
    st.inHandoff      = false;
    st.inSizeMove     = false;
    st.snapBarEngaged = false;
    if (st.captionHidden) {
        SetNativeCaptionHidden(hwnd, false);
        st.captionHidden = false;
    }
}

void DetachWindowAndCleanup(HWND hwnd) {
    ThreadHookPair unhookPair{};
    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        auto it = g_overlays.find(hwnd);
        if (it == g_overlays.end()) return;
        const DWORD tid = it->second.ownerTid;
        DetachOverlayLocked(hwnd, it->second);
        g_overlays.erase(it);
        g_activeOverlayCount.store(g_overlays.size(), std::memory_order_release);
        unhookPair = PopUnusedThreadHooksLocked(tid);
    }
    UnhookThreadPair(unhookPair);
}

void RenderOverlayBitmap(HWND overlayHwnd, const RECT& rc, UINT dpi, const std::wstring& title, COLORREF fgColor) {
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0 || w > 3840 || h > 128) return;

    uint64_t faceKey = EnsureCaptionFontFace();
    if (faceKey == 0) return;

    HDC screenDC = GetDC(nullptr);
    HDC memDC = CreateCompatibleDC(screenDC);
    if (!memDC) {
        if (screenDC) ReleaseDC(nullptr, screenDC);
        return;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = w;
    bmi.bmiHeader.biHeight      = -h;
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    uint8_t* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(memDC, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits), nullptr, 0);
    if (bmp && bits) {
        HGDIOBJ oldBmp = SelectObject(memDC, bmp);
        std::memset(bits, 0, static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);

        auto& engine = GetGlobalEngine();
        GetHookState().SyncEngineConfig();

        const float ppem = std::clamp(static_cast<float>(MulDiv(12, static_cast<int>(dpi), 96)), 10.0f, 36.0f);
        float asc = ppem * 0.80f, desc = ppem * 0.22f, lh = ppem * 1.2f;
        engine.GetFaceMetricsPixels(faceKey, ppem, asc, desc, lh);
        // Match Windows 11 native DWM vertical centering (Normal 31px -> baseline 19, Maximized 23px -> baseline 15)
        const float capHeight = ppem * 0.71f;
        const float baselineY = std::floor((static_cast<float>(h) + capHeight) * 0.5f);

        engine.RenderStringToPremulBGRA(
            faceKey,
            title.c_str(),
            title.size(),
            ppem,
            kSynthNone,
            0.0f,
            baselineY,
            static_cast<float>(w - 2),
            GetRValue(fgColor),
            GetGValue(fgColor),
            GetBValue(fgColor),
            bits,
            w,
            h,
            w * 4);

        POINT ptSrc{ 0, 0 };
        POINT ptDst{ rc.left, rc.top };
        SIZE  szWnd{ w, h };
        BLENDFUNCTION bf{};
        bf.BlendOp             = AC_SRC_OVER;
        bf.BlendFlags          = 0;
        bf.SourceConstantAlpha = 255;
        bf.AlphaFormat         = AC_SRC_ALPHA;

        UpdateLayeredWindow(overlayHwnd, screenDC, &ptDst, &szWnd, memDC, &ptSrc, 0, &bf, ULW_ALPHA);

        SelectObject(memDC, oldBmp);
        DeleteObject(bmp);
    }

    DeleteDC(memDC);
    if (screenDC) ReleaseDC(nullptr, screenDC);
}

void UpdateTitlebarForWindow(HWND hwnd, UINT triggerMsg, WPARAM wParam) {
    if (!hwnd || !IsWindow(hwnd)) return;

    LONG style = GetWindowLongW(hwnd, GWL_STYLE);
    if ((style & WS_CHILD) != 0 || (style & WS_CAPTION) != WS_CAPTION) {
        return;
    }

    TitlebarGuard guard;

    if (triggerMsg == WM_DESTROY) {
        DetachWindowAndCleanup(hwnd);
        return;
    }

    if (triggerMsg == WM_THEMECHANGED || triggerMsg == WM_SETTINGCHANGE) {
        RefreshDwmThemeCache(true);
    }

    auto& state = GetHookState();
    const bool enabled = state.IsTitlebarOverlayActive();
    if (!enabled) {
        DetachWindowAndCleanup(hwnd);
        return;
    }

    if (IsExcludedCustomChromeClass(hwnd)) return;

    if (triggerMsg == WM_DPICHANGED || triggerMsg == WM_DISPLAYCHANGE) {
        EnterNativeHandoff(hwnd, false, HandoffSettleMode::QuickFrame);
        return;
    }

    if ((triggerMsg == WM_SHOWWINDOW && wParam == FALSE) || !IsWindowVisible(hwnd) || IsIconic(hwnd)) {
        EnterNativeHandoff(hwnd, false, HandoffSettleMode::None, IsIconic(hwnd) != FALSE);
        return;
    }

    if (IsShellMultitaskingOrSnapActive()) {
        EnterNativeHandoff(hwnd, false, HandoffSettleMode::QuickFrame);
        return;
    }

    ResolveDynamicApisOnce();
    if (!g_pSetWindowThemeAttribute || !g_pDwmGetWindowAttribute) return;

    if (IsWindowCloaked(hwnd)) {
        EnterNativeHandoff(hwnd, false, HandoffSettleMode::None);
        return;
    }

    RECT capRc{};
    UINT dpi = 96;
    if (!ComputeCaptionTextRect(hwnd, capRc, dpi)) {
        DetachWindowAndCleanup(hwnd);
        return;
    }

    wchar_t titleBuf[512]{};
    int tlen = GetWindowTextW(hwnd, titleBuf, _countof(titleBuf));
    if (tlen <= 0) {
        DetachWindowAndCleanup(hwnd);
        return;
    }
    std::wstring title(titleBuf, static_cast<size_t>(tlen));

    const int w = capRc.right - capRc.left;
    const int h = capRc.bottom - capRc.top;

    bool isActive = (GetForegroundWindow() == hwnd);
    if (triggerMsg == WM_NCACTIVATE) {
        isActive = (wParam != FALSE);
    }
    COLORREF fgColor = ComputeCaptionTextColor(hwnd, isActive);
    uint32_t cfgGen = state.shared.IsValid() ? static_cast<uint32_t>(state.shared.Get()->generation) : 0u;

    RECT ownerWinRc{};
    GetWindowRect(hwnd, &ownerWinRc);
    const int winW = ownerWinRc.right - ownerWinRc.left;
    const int winH = ownerWinRc.bottom - ownerWinRc.top;
    const bool isZoomed = (IsZoomed(hwnd) != FALSE);
    const ULONGLONG nowTick = GetTickCount64();

    HWND overlayHwnd = nullptr;
    DWORD ensureHookTid = 0;
    bool needRender = false;
    bool needMoveOnly = false;
    bool needShow = false;
    bool needHideNativeCaption = false;
    bool triggerHandoff = false;
    bool triggerSnapBarHandoff = false;

    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        auto& st = g_overlays[hwnd];

        if (!st.overlayHwnd || !IsWindow(st.overlayHwnd)) {
            if (!EnsureOverlayClassRegistered()) {
                g_overlays.erase(hwnd);
                g_activeOverlayCount.store(g_overlays.size(), std::memory_order_release);
                return;
            }
            st.overlayHwnd = CreateWindowExW(
                WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                kOverlayClassName,
                L"",
                WS_POPUP,
                capRc.left, capRc.top, w, h,
                hwnd,
                nullptr,
                GetModuleHandleW(nullptr),
                nullptr);
            if (!st.overlayHwnd) {
                DWORD err = GetLastError();
                LogRenderFailure(DiagLevel::Warn, L"TITLEBAR", L"titlebar_overlay_create_failed", L"UpdateTitlebarForWindow",
                    L"CreateWindowExW failed creating layered titlebar overlay (" + std::to_wstring(w) + L"x" + std::to_wstring(h) + L")",
                    err, 0, 0, nullptr, state.shared.IsValid() ? &state.shared : nullptr, true);
                g_overlays.erase(hwnd);
                g_activeOverlayCount.store(g_overlays.size(), std::memory_order_release);
                return;
            }
            st.ownerTid = GetCurrentThreadId();
            ensureHookTid = st.ownerTid;
            g_activeOverlayCount.store(g_overlays.size(), std::memory_order_release);
            if (g_pDwmSetWindowAttribute) {
                DWORD ncrp = kDwmNcrpDisabled;
                g_pDwmSetWindowAttribute(st.overlayHwnd, kDwmwaNcRenderingPolicy, &ncrp, sizeof(ncrp));
                DWORD corner = kDwmWcpDoNotRound;
                g_pDwmSetWindowAttribute(st.overlayHwnd, kDwmwaWindowCornerPreference, &corner, sizeof(corner));
            }
            st.visible = false;
            needRender = true;
            needShow = true;
        } else if (st.ownerTid == 0) {
            st.ownerTid = GetCurrentThreadId();
            ensureHookTid = st.ownerTid;
        }

        // During interactive drag: check Top Snap Bar ONLY; keep 1:1 desktop drag & border resize
        // continuously rendered in full color!
        if (st.inSizeMove) {
            if (st.snapBarEngaged || IsTopSnapBarActiveForDrag(st.snapBarEngaged, dpi)) {
                st.snapBarEngaged = true;
                st.lastWinRc      = ownerWinRc;
                st.lastZoomed     = isZoomed;
                triggerSnapBarHandoff = true;
                overlayHwnd = nullptr;
            }
        }

        if (!triggerSnapBarHandoff) {
            const int prevWinW = st.lastWinRc.right - st.lastWinRc.left;
            const int prevWinH = st.lastWinRc.bottom - st.lastWinRc.top;
            // Non-interactive geometry jump (Win+Arrow Snap, Maximize, Restore, Snap Assist, external WM):
            // hand off cleanly to native DWM caption during animation!
            const bool isSizeJump = st.hasBaselineGeom && !st.inSizeMove && triggerMsg != WM_EXITSIZEMOVE &&
                (std::abs(winW - prevWinW) >= 32 || std::abs(winH - prevWinH) >= 32);
            const bool isZoomOrRestore = st.hasBaselineGeom && !st.inSizeMove && triggerMsg != WM_EXITSIZEMOVE &&
                (st.lastZoomed != isZoomed || st.wasIconic);

            st.hasBaselineGeom = true;
            st.lastZoomed      = isZoomed;
            st.wasIconic       = false;
            st.lastWinRc       = ownerWinRc;

            const bool minMaxAnimEnabled = IsWindowMinMaxAnimationEnabled();
            if (triggerMsg != kMsgOverlayReveal && (isZoomOrRestore || isSizeJump) && minMaxAnimEnabled) {
                st.settleCheckRc = ownerWinRc;
                triggerHandoff = true;
                overlayHwnd = nullptr;
            } else if (triggerMsg != kMsgOverlayReveal &&
                       ((st.settleUntilTick != 0 && nowTick < st.settleUntilTick) ||
                        (st.inHandoff && st.settleUntilTick != 0))) {
                // Active animation/display settle timer is still running -> refresh target rect and stay in native DWM
                st.settleCheckRc = ownerWinRc;
                overlayHwnd = nullptr;
            } else {
                st.inHandoff       = false;
                st.settleUntilTick = 0;

                const bool contentChanged =
                    needRender ||
                    triggerMsg == kMsgOverlayReveal ||
                    triggerMsg == WM_THEMECHANGED ||
                    triggerMsg == WM_SETTINGCHANGE ||
                    triggerMsg == WM_STYLECHANGED ||
                    st.lastW != w ||
                    st.lastH != h ||
                    st.lastDpi != dpi ||
                    st.lastFgColor != fgColor ||
                    st.lastConfigGen != cfgGen ||
                    st.lastTitle != title;

                const bool posChanged = (st.lastX != capRc.left || st.lastY != capRc.top);

                if (contentChanged) {
                    needRender = true;
                } else if (posChanged) {
                    needMoveOnly = true;
                }

                if (!st.visible) {
                    needShow = true;
                    st.visible = true;
                }
                if (!st.captionHidden ||
                    triggerMsg == kMsgOverlayReveal ||
                    triggerMsg == WM_THEMECHANGED ||
                    triggerMsg == WM_STYLECHANGED) {
                    st.captionHidden = true;
                    needHideNativeCaption = true;
                }

                st.isActive      = isActive;
                st.lastX         = capRc.left;
                st.lastY         = capRc.top;
                st.lastW         = w;
                st.lastH         = h;
                st.relOffsetX    = capRc.left - ownerWinRc.left;
                st.relOffsetY    = capRc.top  - ownerWinRc.top;
                st.lastDpi       = dpi;
                st.lastFgColor   = fgColor;
                st.lastConfigGen = cfgGen;
                st.lastTitle     = title;
                overlayHwnd      = st.overlayHwnd;
            }
        }
    }

    if (ensureHookTid != 0) {
        EnsureThreadHooksInstalled(ensureHookTid);
    }

    if (triggerSnapBarHandoff) {
        EnterNativeHandoff(hwnd, /*keepInSizeMove=*/true, HandoffSettleMode::None);
        return;
    }

    if (triggerHandoff) {
        EnterNativeHandoff(hwnd, /*keepInSizeMove=*/false, HandoffSettleMode::MinMaxAnimation);
        return;
    }

    if (!overlayHwnd) {
        return;
    }

    if (needRender) {
        RenderOverlayBitmap(overlayHwnd, capRc, dpi, title, fgColor);
    } else if (needMoveOnly) {
        SetWindowPos(overlayHwnd, nullptr, capRc.left, capRc.top, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSENDCHANGING);
    }

    if (needHideNativeCaption) {
        SetNativeCaptionHidden(hwnd, true);
    }

    if (needShow) {
        if (g_origShowWindow) g_origShowWindow(overlayHwnd, SW_SHOWNOACTIVATE);
        else ShowWindow(overlayHwnd, SW_SHOWNOACTIVATE);
        SetTimer(overlayHwnd, kWatchdogTimerId, kWatchdogIntervalMs, nullptr);
    }
}

void SafeUpdateTitlebar(HWND hwnd, UINT msg, WPARAM wParam, DWORD* outExCode) {
    __try {
        UpdateTitlebarForWindow(hwnd, msg, wParam);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (outExCode) *outExCode = GetExceptionCode();
    }
}

inline bool IsTrackedTitlebarMessage(UINT msg) noexcept {
    switch (msg) {
        case WM_WINDOWPOSCHANGED:
        case WM_NCACTIVATE:
        case WM_SETTEXT:
        case WM_NCPAINT:
        case WM_SHOWWINDOW:
        case WM_DESTROY:
        case WM_DPICHANGED:
        case WM_DISPLAYCHANGE:
        case WM_THEMECHANGED:
        case WM_SETTINGCHANGE:
        case WM_STYLECHANGED:
        case WM_ENTERSIZEMOVE:
        case WM_EXITSIZEMOVE:
        case WM_SYSCOMMAND:
            return true;
        default:
            return false;
    }
}

inline void PreHandleDefProcTransition(HWND hwnd, UINT msg, WPARAM wParam) noexcept {
    if (msg == WM_ENTERSIZEMOVE) {
        HandleEnterSizeMove(hwnd);
        return;
    }
    if (msg == WM_SYSCOMMAND) {
        const UINT sc = static_cast<UINT>(wParam & 0xFFF0u);
        if (sc == SC_MINIMIZE) {
            EnterNativeHandoff(hwnd, false, HandoffSettleMode::None, /*markIconic=*/true);
        } else if ((sc == SC_MAXIMIZE || sc == SC_RESTORE) && IsWindowMinMaxAnimationEnabled()) {
            EnterNativeHandoff(hwnd, false, HandoffSettleMode::MinMaxAnimation);
        }
        return;
    }
    if (msg == WM_DPICHANGED || msg == WM_DISPLAYCHANGE) {
        EnterNativeHandoff(hwnd, false, HandoffSettleMode::QuickFrame);
        return;
    }
    if (msg != WM_NCPAINT && msg != WM_NCACTIVATE && msg != WM_SETTEXT && msg != WM_THEMECHANGED) return;
    if (!g_pSetWindowThemeAttribute || !GetHookState().IsTitlebarOverlayActive()) return;

    bool shouldReassertHidden = false;
    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        auto it = g_overlays.find(hwnd);
        if (it != g_overlays.end() && it->second.captionHidden && !it->second.inHandoff && !it->second.snapBarEngaged) {
            shouldReassertHidden = true;
        }
    }
    if (shouldReassertHidden) {
        TitlebarGuard guard;
        SetNativeCaptionHidden(hwnd, true);
    }
}

LRESULT WINAPI Hook_DefWindowProcW(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    const bool tracked = IsTrackedTitlebarMessage(msg) && GetTitlebarReentrancyDepth() == 0 && !ReentrancyGuard::IsInsideHook();
    if (tracked) {
        LastErrorGuard preErr;
        PreHandleDefProcTransition(hwnd, msg, wParam);
    }
    LRESULT res = g_origDefWindowProcW(hwnd, msg, wParam, lParam);
    if (tracked && msg != WM_SYSCOMMAND && msg != WM_ENTERSIZEMOVE) {
        LastErrorGuard postErr;
        if (msg == WM_EXITSIZEMOVE) {
            HandleExitSizeMove(hwnd);
        } else {
            DWORD ex = 0;
            SafeUpdateTitlebar(hwnd, msg, wParam, &ex);
            if (ex != 0) GetHookState().RecordFaultAndTripBreaker(L"Titlebar::DefWindowProcW", ex);
        }
    }
    return res;
}

LRESULT WINAPI Hook_DefWindowProcA(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    const bool tracked = IsTrackedTitlebarMessage(msg) && GetTitlebarReentrancyDepth() == 0 && !ReentrancyGuard::IsInsideHook();
    if (tracked) {
        LastErrorGuard preErr;
        PreHandleDefProcTransition(hwnd, msg, wParam);
    }
    LRESULT res = g_origDefWindowProcA(hwnd, msg, wParam, lParam);
    if (tracked && msg != WM_SYSCOMMAND && msg != WM_ENTERSIZEMOVE) {
        LastErrorGuard postErr;
        if (msg == WM_EXITSIZEMOVE) {
            HandleExitSizeMove(hwnd);
        } else {
            DWORD ex = 0;
            SafeUpdateTitlebar(hwnd, msg, wParam, &ex);
            if (ex != 0) GetHookState().RecordFaultAndTripBreaker(L"Titlebar::DefWindowProcA", ex);
        }
    }
    return res;
}

LRESULT WINAPI Hook_DefDlgProcW(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    const bool tracked = IsTrackedTitlebarMessage(msg) && GetTitlebarReentrancyDepth() == 0 && !ReentrancyGuard::IsInsideHook();
    if (tracked) {
        LastErrorGuard preErr;
        PreHandleDefProcTransition(hwnd, msg, wParam);
    }
    LRESULT res = g_origDefDlgProcW(hwnd, msg, wParam, lParam);
    if (tracked && msg != WM_SYSCOMMAND && msg != WM_ENTERSIZEMOVE) {
        LastErrorGuard postErr;
        if (msg == WM_EXITSIZEMOVE) {
            HandleExitSizeMove(hwnd);
        } else {
            DWORD ex = 0;
            SafeUpdateTitlebar(hwnd, msg, wParam, &ex);
            if (ex != 0) GetHookState().RecordFaultAndTripBreaker(L"Titlebar::DefDlgProcW", ex);
        }
    }
    return res;
}

void UpdateOrDispatchFromExternalApi(HWND hwnd, UINT msg, WPARAM wParam, const wchar_t* site) {
    if (!hwnd || !IsWindow(hwnd)) return;
    const DWORD curTid = GetCurrentThreadId();
    HWND crossThreadOverlay = nullptr;
    bool isSameThread = false;
    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        auto it = g_overlays.find(hwnd);
        if (it != g_overlays.end() && it->second.ownerTid != 0) {
            if (it->second.ownerTid == curTid) {
                isSameThread = true;
            } else {
                crossThreadOverlay = it->second.overlayHwnd;
            }
        }
    }
    if (crossThreadOverlay) {
        if (IsWindow(crossThreadOverlay)) {
            PostMessageW(crossThreadOverlay, kMsgOverlaySync, 0, 0);
        }
        return;
    }
    if (!isSameThread && GetWindowThreadProcessId(hwnd, nullptr) != curTid) {
        return;
    }
    DWORD ex = 0;
    SafeUpdateTitlebar(hwnd, msg, wParam, &ex);
    if (ex != 0) GetHookState().RecordFaultAndTripBreaker(site, ex);
}

BOOL WINAPI Hook_ShowWindow(HWND hwnd, int nCmdShow) {
    const bool track = (GetTitlebarReentrancyDepth() == 0 && !ReentrancyGuard::IsInsideHook());
    if (track && hwnd && IsWindow(hwnd)) {
        LastErrorGuard preErr;
        bool sameThread = (GetWindowThreadProcessId(hwnd, nullptr) == GetCurrentThreadId());
        if (!sameThread && g_activeOverlayCount.load(std::memory_order_acquire) > 0) {
            std::lock_guard<std::mutex> lock(g_overlayMutex);
            auto it = g_overlays.find(hwnd);
            if (it != g_overlays.end() && it->second.ownerTid == GetCurrentThreadId()) {
                sameThread = true;
            }
        }
        if (sameThread) {
            if (nCmdShow == SW_MINIMIZE || nCmdShow == SW_SHOWMINIMIZED || nCmdShow == SW_FORCEMINIMIZE || nCmdShow == SW_HIDE) {
                const bool isMin = (nCmdShow != SW_HIDE);
                EnterNativeHandoff(hwnd, false, HandoffSettleMode::None, isMin);
            } else if ((nCmdShow == SW_MAXIMIZE || nCmdShow == SW_SHOWMAXIMIZED || nCmdShow == SW_RESTORE ||
                        (nCmdShow == SW_SHOWNORMAL && (IsIconic(hwnd) || IsZoomed(hwnd)))) &&
                       IsWindowMinMaxAnimationEnabled()) {
                EnterNativeHandoff(hwnd, false, HandoffSettleMode::MinMaxAnimation);
            }
        }
    }
    BOOL res = g_origShowWindow(hwnd, nCmdShow);
    if (track) {
        LastErrorGuard postErr;
        WPARAM showing = (nCmdShow == SW_HIDE || nCmdShow == SW_MINIMIZE || nCmdShow == SW_FORCEMINIMIZE || nCmdShow == SW_SHOWMINIMIZED) ? FALSE : TRUE;
        UpdateOrDispatchFromExternalApi(hwnd, WM_SHOWWINDOW, showing, L"Titlebar::ShowWindow");
    }
    return res;
}

BOOL WINAPI Hook_SetWindowTextW(HWND hwnd, LPCWSTR lpString) {
    BOOL res = g_origSetWindowTextW(hwnd, lpString);
    if (res && GetTitlebarReentrancyDepth() == 0 && !ReentrancyGuard::IsInsideHook()) {
        LastErrorGuard postErr;
        UpdateOrDispatchFromExternalApi(hwnd, WM_SETTEXT, 0, L"Titlebar::SetWindowTextW");
    }
    return res;
}

BOOL WINAPI Hook_SetWindowTextA(HWND hwnd, LPCSTR lpString) {
    BOOL res = g_origSetWindowTextA(hwnd, lpString);
    if (res && GetTitlebarReentrancyDepth() == 0 && !ReentrancyGuard::IsInsideHook()) {
        LastErrorGuard postErr;
        UpdateOrDispatchFromExternalApi(hwnd, WM_SETTEXT, 0, L"Titlebar::SetWindowTextA");
    }
    return res;
}

BOOL CALLBACK RefreshProcWindowCallback(HWND hwnd, LPARAM lParam) {
    DWORD targetPid = static_cast<DWORD>(lParam);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == targetPid && IsWindowVisible(hwnd)) {
        LONG style = GetWindowLongW(hwnd, GWL_STYLE);
        if ((style & WS_CAPTION) == WS_CAPTION && !(style & WS_CHILD)) {
            RedrawWindow(hwnd, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE);
        }
    }
    return TRUE;
}

} // namespace

bool InstallTitlebarHooks() {
    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    if (!hUser32) return false;

    auto hookOne = [&](const char* name, void* detour, void** orig, void*& slot) {
        if (slot) return true;
        void* target = reinterpret_cast<void*>(GetProcAddress(hUser32, name));
        if (!target) return false;
#if !defined(_WIN64)
        const uint8_t* bytes = static_cast<const uint8_t*>(target);
        if (bytes[0] == 0xFF && bytes[1] == 0x25) {
            uint32_t ptrAddr = 0;
            std::memcpy(&ptrAddr, bytes + 2, sizeof(ptrAddr));
            if (ptrAddr != 0) {
                void* realFn = *reinterpret_cast<void* const*>(static_cast<uintptr_t>(ptrAddr));
                if (realFn) target = realFn;
            }
        }
#endif
        if (MH_CreateHook(target, detour, orig) == MH_OK) {
            if (MH_QueueEnableHook(target) == MH_OK) {
                slot = target;
                return true;
            }
        }
        return false;
    };

    bool ok = false;
    ok |= hookOne("DefWindowProcW", reinterpret_cast<void*>(&Hook_DefWindowProcW), reinterpret_cast<void**>(&g_origDefWindowProcW), g_targetDefWindowProcW);
    ok |= hookOne("DefWindowProcA", reinterpret_cast<void*>(&Hook_DefWindowProcA), reinterpret_cast<void**>(&g_origDefWindowProcA), g_targetDefWindowProcA);
    ok |= hookOne("DefDlgProcW",    reinterpret_cast<void*>(&Hook_DefDlgProcW),    reinterpret_cast<void**>(&g_origDefDlgProcW),    g_targetDefDlgProcW);
    ok |= hookOne("ShowWindow",     reinterpret_cast<void*>(&Hook_ShowWindow),     reinterpret_cast<void**>(&g_origShowWindow),     g_targetShowWindow);
    ok |= hookOne("SetWindowTextW", reinterpret_cast<void*>(&Hook_SetWindowTextW), reinterpret_cast<void**>(&g_origSetWindowTextW), g_targetSetWindowTextW);
    ok |= hookOne("SetWindowTextA", reinterpret_cast<void*>(&Hook_SetWindowTextA), reinterpret_cast<void**>(&g_origSetWindowTextA), g_targetSetWindowTextA);
    return ok;
}

void RefreshCurrentProcessTitlebars() {
    if (IsConsoleHostProcessName(GetCurrentProcessNameLower())) {
        std::vector<HWND> ownWins;
        EnumOwnProcessTopWindows(ownWins);
        for (HWND hwnd : ownWins) {
            if (IsWindowVisible(hwnd)) {
                LONG style = GetWindowLongW(hwnd, GWL_STYLE);
                if ((style & WS_CAPTION) == WS_CAPTION && !(style & WS_CHILD)) {
                    RedrawWindow(hwnd, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE);
                }
            }
        }
        return;
    }
    EnumWindows(RefreshProcWindowCallback, static_cast<LPARAM>(GetCurrentProcessId()));
}

void UninstallTitlebarHooks() {
    auto rem = [](void*& t) {
        if (t) {
            MH_DisableHook(t);
            MH_RemoveHook(t);
            t = nullptr;
        }
    };

    rem(g_targetSetWindowTextA);
    rem(g_targetSetWindowTextW);
    rem(g_targetShowWindow);
    rem(g_targetDefDlgProcW);
    rem(g_targetDefWindowProcA);
    rem(g_targetDefWindowProcW);

    std::vector<ThreadHookPair> hooksToRemove;
    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        hooksToRemove.reserve(g_threadHooks.size());
        for (const auto& kv : g_threadHooks) {
            hooksToRemove.push_back(kv.second);
        }
        g_threadHooks.clear();
    }
    for (const auto& pair : hooksToRemove) {
        UnhookThreadPair(pair);
    }

    std::lock_guard<std::mutex> lock(g_overlayMutex);
    for (auto& kv : g_overlays) {
        DetachOverlayLocked(kv.first, kv.second);
    }
    g_overlays.clear();
    g_activeOverlayCount.store(0, std::memory_order_release);
}

} // namespace saeot::hook
