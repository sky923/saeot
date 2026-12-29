#include "titlebar_hook.h"
#include "tsf_subword_hook.h"
#include "hook_state.h"
#include "../common/saeot_diag.h"
#include "../common/saeot_font_sub.h"
#include "../common/saeot_process_probe.h"
#include "../common/saeot_titlebar_layout.h"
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
// - When Windows Minimize/Maximize window animations are ENABLED, wait for Windows 11's ~312ms
//   DWM transition animation (+ 1 VSync margin = 330ms) before switching back to the color-emoji
//   overlay so the overlay never pops in while the window frame/icon is still easing into place.
// - When animations are DISABLED, Maximize/Restore switches IMMEDIATELY (0ms delay)!
// - Non-animation geometry/display settles (WM_DPICHANGED / WM_DISPLAYCHANGE / stability poll)
//   use a 1-frame (16ms) check.
constexpr UINT     kMinMaxAnimSettleMs = 330u;
constexpr UINT     kSnapBarUnshrinkMs  = 220u;
constexpr UINT     kSnapDropAsyncMs    = 48u;
constexpr UINT     kSettlePollMs       = 16u;
constexpr UINT     kWatchdogIntervalMs = 50u;

enum class HandoffSettleMode : uint8_t {
    None = 0,        // Stay hidden until restored (SC_MINIMIZE, SW_HIDE, cloaked, Snap Bar hover)
    QuickFrame,      // 1-frame settle (16ms): WM_DPICHANGED, WM_DISPLAYCHANGE, Win+Tab, external drift
    SnapDropAsync,   // Async Shell Snap Bar drop settle (48ms when OS animations OFF, 270ms when ON)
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
using FnGetDpiForWindow                  = UINT(WINAPI*)(HWND);
using FnGetDpiForMonitor                 = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
using FnPhysicalToLogicalPointPMDpi      = BOOL(WINAPI*)(HWND, LPPOINT);
using FnGetSystemMetricsForDpi           = int(WINAPI*)(int, UINT);
using FnSystemParametersInfoForDpi       = BOOL(WINAPI*)(UINT, UINT, PVOID, UINT, UINT);
using FnGetThreadDpiAwarenessContext     = DPI_AWARENESS_CONTEXT(WINAPI*)();
using FnGetWindowDpiAwarenessContext     = DPI_AWARENESS_CONTEXT(WINAPI*)(HWND);
using FnSetThreadDpiAwarenessContext     = DPI_AWARENESS_CONTEXT(WINAPI*)(DPI_AWARENESS_CONTEXT);
using FnAreDpiAwarenessContextsEqual     = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT, DPI_AWARENESS_CONTEXT);
using FnGetAwarenessFromDpiAwarenessCtx  = DPI_AWARENESS(WINAPI*)(DPI_AWARENESS_CONTEXT);
using FnRtlGetVersion                    = LONG(WINAPI*)(OSVERSIONINFOEXW*);

// True on Windows 11+ (Build >= 22000); false on Windows 10 (1809-22H2) so Win11-only DWM
// features (Top Snap Bar handoff, DWMWA_WINDOW_CORNER_PREFERENCE) degrade cleanly on Win10.
bool IsWindows11OrNewer() noexcept {
    static std::atomic<int> s_isWin11{ -1 };
    int v = s_isWin11.load(std::memory_order_acquire);
    if (v >= 0) return v != 0;
    bool res = true;
    if (HMODULE hNtdll = GetModuleHandleW(L"ntdll.dll")) {
        auto pRtlGetVersion = reinterpret_cast<FnRtlGetVersion>(GetProcAddress(hNtdll, "RtlGetVersion"));
        if (pRtlGetVersion) {
            OSVERSIONINFOEXW osv{};
            osv.dwOSVersionInfoSize = sizeof(osv);
            if (pRtlGetVersion(&osv) == 0) {
                res = (osv.dwMajorVersion > 10u) ||
                      (osv.dwMajorVersion == 10u && osv.dwBuildNumber >= 22000u);
            }
        }
    }
    s_isWin11.store(res ? 1 : 0, std::memory_order_release);
    return res;
}

using FnDefWindowProcW = LRESULT(WINAPI*)(HWND, UINT, WPARAM, LPARAM);
using FnDefWindowProcA = LRESULT(WINAPI*)(HWND, UINT, WPARAM, LPARAM);
using FnDefDlgProcW    = LRESULT(WINAPI*)(HWND, UINT, WPARAM, LPARAM);
using FnDefDlgProcA    = LRESULT(WINAPI*)(HWND, UINT, WPARAM, LPARAM);
using FnShowWindow     = BOOL(WINAPI*)(HWND, int);
using FnSetWindowTextW = BOOL(WINAPI*)(HWND, LPCWSTR);
using FnSetWindowTextA = BOOL(WINAPI*)(HWND, LPCSTR);

FnSetWindowThemeAttribute     g_pSetWindowThemeAttribute     = nullptr;
FnDwmGetWindowAttribute       g_pDwmGetWindowAttribute       = nullptr;
FnDwmSetWindowAttribute       g_pDwmSetWindowAttribute       = nullptr;
FnDwmGetColorizationColor     g_pDwmGetColorizationColor     = nullptr;
FnGetDpiForWindow                  g_pGetDpiForWindow                 = nullptr;
FnGetDpiForMonitor                 g_pGetDpiForMonitor                = nullptr;
FnPhysicalToLogicalPointPMDpi      g_pPhysicalToLogicalPointPMDpi     = nullptr;
FnGetSystemMetricsForDpi           g_pGetSystemMetricsForDpi          = nullptr;
FnSystemParametersInfoForDpi       g_pSystemParametersInfoForDpi      = nullptr;
FnGetThreadDpiAwarenessContext     g_pGetThreadDpiAwarenessContext    = nullptr;
FnGetWindowDpiAwarenessContext     g_pGetWindowDpiAwarenessContext    = nullptr;
FnSetThreadDpiAwarenessContext     g_pSetThreadDpiAwarenessContext    = nullptr;
FnAreDpiAwarenessContextsEqual     g_pAreDpiAwarenessContextsEqual    = nullptr;
FnGetAwarenessFromDpiAwarenessCtx  g_pGetAwarenessFromDpiAwarenessCtx = nullptr;
std::atomic<bool>                  g_dynApisResolved{false};

FnDefWindowProcW g_origDefWindowProcW = nullptr;
FnDefWindowProcA g_origDefWindowProcA = nullptr;
FnDefDlgProcW    g_origDefDlgProcW    = nullptr;
FnDefDlgProcA    g_origDefDlgProcA    = nullptr;
FnShowWindow     g_origShowWindow     = nullptr;
FnSetWindowTextW g_origSetWindowTextW = nullptr;
FnSetWindowTextA g_origSetWindowTextA = nullptr;

void* g_targetDefWindowProcW = nullptr;
void* g_targetDefWindowProcA = nullptr;
void* g_targetDefDlgProcW    = nullptr;
void* g_targetDefDlgProcA    = nullptr;
void* g_targetShowWindow     = nullptr;
void* g_targetSetWindowTextW = nullptr;
void* g_targetSetWindowTextA = nullptr;

std::atomic<bool>     g_overlayClassRegistered{false};
std::atomic<uint64_t> g_captionFaceKey{0};

// Cached DWM accent theme & snap settings (refreshed on WM_THEMECHANGED / WM_SETTINGCHANGE)
struct CachedDwmTheme {
    bool  loaded                  = false;
    bool  colorPrevalence         = false;
    bool  hasInactiveAccent       = false;
    bool  appsLightTheme          = true;
    bool  enableSnapBar           = true;
    bool  windowArrangementActive = true;
    DWORD accentAbgr              = 0xFF0078D4u;
    DWORD accentInactiveAbgr      = 0xFF0078D4u;
};
struct CachedCaptionFontMetrics {
    float ppem      = 12.0f;
    int   tmHeight  = 15;
    int   tmAscent  = 12;
    int   tmDescent = 3;
    int   reqWeight = FW_NORMAL;
    int   tmWeight  = FW_NORMAL;
};
struct CachedCustomCaptionFace {
    uint64_t     faceKey    = 0;
    std::wstring actualFace;
    int          effWeight  = FW_NORMAL;
};
std::mutex     g_themeMutex;
CachedDwmTheme g_dwmTheme;
std::unordered_map<std::wstring, CachedCaptionFontMetrics> g_captionMetricsCache;
std::unordered_map<std::wstring, CachedCustomCaptionFace>  g_customCaptionFaceCache;
LONG         g_lastCaptionCacheGen     = -999999;
std::wstring g_lastLoadedCaptionFace;
int          g_lastLoadedCaptionWeight = 0;

struct TitlebarOverlayState {
    HWND         overlayHwnd     = nullptr;
    DWORD        ownerTid        = 0;
    bool         captionHidden   = false;
    bool         visible         = false;
    bool         isActive        = true;
    bool         inSizeMove      = false;
    bool         snapBarEngaged  = false; // True ONLY while cursor genuinely entered Windows 11 top Snap Bar strip
    bool         inHandoff       = false; // True ONLY during actual DWM transform/animation (Snap Bar, Max/Min, Rotation, Win+Tab)
    bool         hasBaselineGeom = false;
    bool         lastZoomed      = false;
    bool         wasIconic        = false;
    bool         hasDragCursorY   = false;
    bool         dragMovedUpward  = false;
    bool         dragScaleLogToPhys = false;
    int          dragStartCursorY = 0;
    int          lastDragCursorY  = 0;
    int          dragAnchorLogX   = 0;
    int          dragAnchorLogY   = 0;
    int          dragAnchorLogW   = 0;
    int          dragAnchorLogH   = 0;
    int          dragAnchorPhysX  = 0;
    int          dragAnchorPhysY  = 0;
    UINT         dragWinLogDpi    = 96;
    UINT         dragMonPhysDpi   = 96;
    int          lastX           = 0;
    int          lastY           = 0;
    int          lastW           = 0;
    int          lastH           = 0;
    int          relOffsetX      = 0;     // Cached physical (capRc.left - winRc.left) for 0-lag synchronous 1:1 drag move
    int          relOffsetY      = 0;     // Cached physical (capRc.top  - winRc.top)  for 0-lag synchronous 1:1 drag move
    RECT         lastWinRc       = {};    // Physical screen rect of hwnd
    RECT         settleCheckRc   = {};
    UINT         lastDpi         = 96;    // Physical monitor DPI used to rasterize overlay
    COLORREF     lastFgColor     = 0;
    BYTE         lastOwnerAlpha  = 255;
    uint32_t     lastConfigGen   = 0;
    ULONGLONG    settleUntilTick = 0;
    std::wstring lastTitle;
};

struct ThreadHookPair {
    HHOOK cwp    = nullptr; // Pre-WndProc: zero-lag synchronous drag lockstep + Snap Bar / SC_MIN/MAX/RESTORE capture (incl. conhost.exe)
    HHOOK cwpRet = nullptr; // Post-WndProc: WM_EXITSIZEMOVE / WM_WINDOWPOSCHANGED / WM_SIZE / WM_SETTEXT / WM_DESTROY
    HHOOK getMsg = nullptr; // GetMessage: intercepts every WM_MOUSEMOVE inside user32!xxxMoveSize modal drag loop (immune to WM_TIMER starvation!)
};

std::mutex g_overlayMutex;
std::unordered_map<HWND, TitlebarOverlayState> g_overlays;
std::unordered_map<DWORD, ThreadHookPair> g_threadHooks;
std::atomic<size_t> g_activeOverlayCount{0};
std::atomic<int>    g_activeDragCount{0};

void SetInSizeMoveLocked(TitlebarOverlayState& st, bool newVal) noexcept {
    if (st.inSizeMove == newVal) return;
    st.inSizeMove = newVal;
    if (newVal) {
        g_activeDragCount.fetch_add(1, std::memory_order_relaxed);
    } else {
        int prev = g_activeDragCount.fetch_sub(1, std::memory_order_relaxed);
        if (prev <= 0) {
            g_activeDragCount.store(0, std::memory_order_relaxed);
        }
    }
}

struct TitlebarGuard {
    TitlebarGuard() noexcept { AdjustTitlebarReentrancyDepth(+1); }
    ~TitlebarGuard() noexcept { AdjustTitlebarReentrancyDepth(-1); }
};

void ResolveDynamicApisOnce();

// Ensures all Win32 geometry queries, DWM coordinate conversions, overlay window creation,
// SetWindowPos, and UpdateLayeredWindow calls execute in hwnd's exact DPI_AWARENESS_CONTEXT.
// Eliminates scaled/drifting overlay positions when a Per-Monitor V2 process (e.g. saeot_tray.exe)
// hosts a System-Aware or DPI-Unaware dialog such as MessageBoxW (#32770) and the watchdog,
// settle timer, or drag hook executes under a different thread DPI awareness context.
// Always operate overlay creation, physical screen geometry queries, SetWindowPos, and
// UpdateLayeredWindow in PER_MONITOR_AWARE_V2 (falling back to hwnd's own awareness on pre-1703 OS).
// Because dwm.exe ALWAYS renders legacy window titlebars at crisp native monitor DPI even for
// DPI-Unaware (aw=0) and System-Aware (aw=1) windows, creating overlayHwnd in PMv2 guarantees
// razor-sharp native-DPI text with zero 96-DPI virtualization blur and exact 1:1 font sizing!
class ScopedOverlayDpiContext {
public:
    explicit ScopedOverlayDpiContext(HWND hwnd) noexcept {
        ResolveDynamicApisOnce();
        if (!g_pSetThreadDpiAwarenessContext) return;
        DPI_AWARENESS_CONTEXT target = reinterpret_cast<DPI_AWARENESS_CONTEXT>(-4); // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
        DPI_AWARENESS_CONTEXT cur = g_pGetThreadDpiAwarenessContext ? g_pGetThreadDpiAwarenessContext() : nullptr;
        if (cur && g_pAreDpiAwarenessContextsEqual && g_pAreDpiAwarenessContextsEqual(cur, target)) {
            return;
        }
        prev_ = g_pSetThreadDpiAwarenessContext(target);
        if (!prev_ && hwnd && g_pGetWindowDpiAwarenessContext) {
            DPI_AWARENESS_CONTEXT winCtx = g_pGetWindowDpiAwarenessContext(hwnd);
            if (winCtx && (!cur || !g_pAreDpiAwarenessContextsEqual || !g_pAreDpiAwarenessContextsEqual(cur, winCtx))) {
                prev_ = g_pSetThreadDpiAwarenessContext(winCtx);
            }
        }
    }
    ~ScopedOverlayDpiContext() noexcept {
        if (prev_ && g_pSetThreadDpiAwarenessContext) {
            g_pSetThreadDpiAwarenessContext(prev_);
        }
    }
    ScopedOverlayDpiContext(const ScopedOverlayDpiContext&) = delete;
    ScopedOverlayDpiContext& operator=(const ScopedOverlayDpiContext&) = delete;
private:
    DPI_AWARENESS_CONTEXT prev_ = nullptr;
};

// Queries the true physical effective DPI of the monitor currently hosting hwnd (matches dwm.exe's
// native titlebar rasterization DPI even for DPI-Unaware and mixed-DPI System-Aware windows!).
UINT ResolveWindowPhysicalMonitorDpi(HWND hwnd) noexcept {
    ResolveDynamicApisOnce();
    UINT dpi = 0;
    if (hwnd && g_pGetDpiForMonitor) {
        HMONITOR hMon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        if (hMon) {
            UINT mx = 0, my = 0;
            if (SUCCEEDED(g_pGetDpiForMonitor(hMon, 0 /*MDT_EFFECTIVE_DPI*/, &mx, &my)) && mx >= 96u) {
                dpi = mx;
            }
        }
    }
    if (dpi == 0 && hwnd && g_pGetDpiForWindow) {
        dpi = g_pGetDpiForWindow(hwnd);
    }
    return (dpi >= 96u && dpi <= 576u) ? dpi : 96u;
}

DPI_AWARENESS_CONTEXT ResolveOverlayTargetDpiContext(HWND hwnd) noexcept {
    ResolveDynamicApisOnce();
    if (g_pSetThreadDpiAwarenessContext) {
        return reinterpret_cast<DPI_AWARENESS_CONTEXT>(-4); // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
    }
    return (hwnd && g_pGetWindowDpiAwarenessContext) ? g_pGetWindowDpiAwarenessContext(hwnd) : nullptr;
}

// Verifies that overlayHwnd sits strictly immediately above owner in Win32 Z-order (same topmost
// band, above owner, and with ZERO visible or cross-process windows between overlayHwnd and owner).
// Distinguishes opaque/constant-alpha standard WS_CAPTION windows that set WS_EX_LAYERED solely for
// optional user opacity (most notably Windows 11 conhost.exe ConsoleWindowClass with exStyle=0xC0110,
// LWA_ALPHA=255, plus terminals/editors with a transparency slider) from click-through overlays,
// color-key popups, and per-pixel UpdateLayeredWindow surfaces (WPF AllowsTransparency=True, GPU HUDs,
// transparent CEF chrome), which MUST remain untouched!
bool IsUnsupportedLayeredWindow(HWND hwnd, LONG exStyle, BYTE* outWindowAlpha = nullptr) noexcept {
    if (outWindowAlpha) *outWindowAlpha = 255u;
    if ((exStyle & WS_EX_TRANSPARENT) != 0) {
        return true;
    }
    if ((exStyle & WS_EX_LAYERED) == 0) {
        return false;
    }
    COLORREF crKey = 0;
    BYTE alpha = 255u;
    DWORD lwaFlags = 0;
    if (!GetLayeredWindowAttributes(hwnd, &crKey, &alpha, &lwaFlags)) {
        // Per-pixel UpdateLayeredWindow surface (no LWA_* attributes) -> never attach caption overlay
        return true;
    }
    if ((lwaFlags & LWA_COLORKEY) != 0) {
        return true;
    }
    if ((lwaFlags & LWA_ALPHA) != 0) {
        if (alpha < 32u) {
            return true;
        }
        if (outWindowAlpha) *outWindowAlpha = alpha;
    }
    return false;
}

bool IsConsoleWindowClassHwnd(HWND hwnd) noexcept {
    wchar_t cls[48]{};
    return hwnd && GetClassNameW(hwnd, cls, _countof(cls)) > 0 && wcscmp(cls, L"ConsoleWindowClass") == 0;
}

// Accurate current-thread window ownership check immune to Windows win32k's ConsoleWindowClass
// GetWindowThreadProcessId() spoofing (which returns cmd.exe/pwsh.exe's PID/TID instead of conhost.exe's!).
bool IsWindowOwnedByCurrentThread(HWND hwnd, DWORD curTid) noexcept {
    if (!hwnd || curTid == 0) return false;
    if (GetWindowThreadProcessId(hwnd, nullptr) == curTid) {
        return true;
    }
    if (!IsConsoleWindowClassHwnd(hwnd)) {
        return false;
    }
    struct ThreadFindCtx { HWND target; bool found; };
    ThreadFindCtx ctx{ hwnd, false };
    EnumThreadWindows(curTid, [](HWND h, LPARAM lp) -> BOOL {
        auto* c = reinterpret_cast<ThreadFindCtx*>(lp);
        if (h == c->target) {
            c->found = true;
            return FALSE;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));
    return ctx.found;
}

// Prevents background windows (such as HWiNFO64 Sensors owned by a hidden main frame) from ever
// leaking their titlebar text overlay on top of foreground windows!
bool IsOverlayZOrderAlignedWithOwner(HWND owner, HWND overlayHwnd) noexcept {
    if (!owner || !overlayHwnd || !IsWindow(owner) || !IsWindow(overlayHwnd)) return true;

    const bool ownerTopmost = ((GetWindowLongW(owner, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0);
    const bool ovTopmost    = ((GetWindowLongW(overlayHwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0);
    if (ownerTopmost != ovTopmost) {
        return false;
    }

    DWORD ownerPid = 0;
    GetWindowThreadProcessId(owner, &ownerPid);
    const DWORD selfPid = GetCurrentProcessId();

    HWND walk = GetWindow(overlayHwnd, GW_HWNDNEXT);
    for (int hops = 0; hops < 16 && walk != nullptr; ++hops) {
        if (walk == owner) {
            return true;
        }
        // Any visible window (another app OR a visible popup/tooltip/menu) sitting between
        // overlayHwnd and owner means overlayHwnd is wrongly painting on top of it!
        if (IsWindowVisible(walk)) {
            return false;
        }
        DWORD walkPid = 0;
        GetWindowThreadProcessId(walk, &walkPid);
        if (walkPid != ownerPid && walkPid != selfPid) {
            return false;
        }
        walk = GetWindow(walk, GW_HWNDNEXT);
    }
    return false;
}

// Atomically anchors overlayHwnd immediately above owner (strictly below every window that covers
// owner) and optionally reveals it with SWP_SHOWWINDOW — NEVER using ShowWindow(SW_SHOWNOACTIVATE),
// which pops background overlays to HWND_TOP on top of foreground apps!
void SyncOverlayZOrderImmediatelyAboveOwner(HWND owner, HWND overlayHwnd, bool showWindow) noexcept {
    if (!owner || !overlayHwnd || !IsWindow(owner) || !IsWindow(overlayHwnd)) return;

    const bool ownerTopmost = ((GetWindowLongW(owner, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0);
    const bool ovTopmost    = ((GetWindowLongW(overlayHwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0);

    // If owner dropped out of TOPMOST, clear overlay's TOPMOST flag first so subsequent non-topmost
    // relative insertion behind `prev` cannot stay pinned in the TOPMOST band.
    if (ovTopmost && !ownerTopmost) {
        SetWindowPos(overlayHwnd, HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOSENDCHANGING);
    }

    HWND prev = GetWindow(owner, GW_HWNDPREV);
    if (prev == overlayHwnd && (ovTopmost == ownerTopmost || !ownerTopmost)) {
        if (showWindow) {
            SetWindowPos(overlayHwnd, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOSENDCHANGING);
        }
        return;
    }

    HWND insertAfter = prev;
    if (!insertAfter) {
        insertAfter = ownerTopmost ? HWND_TOPMOST : HWND_TOP;
    } else {
        const bool prevTopmost = ((GetWindowLongW(insertAfter, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0);
        if (!ownerTopmost && prevTopmost) {
            // Owner is the topmost window in the normal band directly beneath a TOPMOST window:
            // HWND_NOTOPMOST places overlayHwnd at the top of the normal band (= right above owner).
            insertAfter = HWND_NOTOPMOST;
        } else if (ownerTopmost && !prevTopmost) {
            insertAfter = HWND_TOPMOST;
        }
    }

    UINT flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOSENDCHANGING;
    if (showWindow) {
        flags |= SWP_SHOWWINDOW;
    }
    if (SetWindowPos(overlayHwnd, insertAfter, 0, 0, 0, 0, flags)) {
        return;
    }

    // Defensive fallback if `insertAfter` disappeared concurrently or was rejected by UIPI:
    // walk upward until a valid anchor succeeds, never popping a background overlay to HWND_TOP!
    HWND retry = prev;
    for (int tries = 0; tries < 8 && retry != nullptr; ++tries) {
        retry = GetWindow(retry, GW_HWNDPREV);
        if (retry == overlayHwnd) continue;
        HWND cand = retry;
        if (!cand) {
            cand = ownerTopmost ? HWND_TOPMOST : HWND_TOP;
        } else {
            const bool candTopmost = ((GetWindowLongW(cand, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0);
            if (!ownerTopmost && candTopmost) cand = HWND_NOTOPMOST;
            else if (ownerTopmost && !candTopmost) cand = HWND_TOPMOST;
        }
        if (SetWindowPos(overlayHwnd, cand, 0, 0, 0, 0, flags)) {
            return;
        }
    }
    if (showWindow) {
        SetWindowPos(overlayHwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOSENDCHANGING);
    }
}

void SyncTrackedOverlayZOrderOnly(HWND hwnd) noexcept {
    if (!hwnd || !IsWindow(hwnd)) return;
    HWND overlayHwnd = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        auto it = g_overlays.find(hwnd);
        if (it == g_overlays.end() || !it->second.overlayHwnd || !it->second.visible || it->second.inHandoff) {
            return;
        }
        overlayHwnd = it->second.overlayHwnd;
    }
    if (!IsOverlayZOrderAlignedWithOwner(hwnd, overlayHwnd)) {
        TitlebarGuard guard;
        SyncOverlayZOrderImmediatelyAboveOwner(hwnd, overlayHwnd, false);
    }
}

class ScopedWindowDpiContext {
public:
    explicit ScopedWindowDpiContext(HWND hwnd) noexcept {
        if (!hwnd) return;
        ResolveDynamicApisOnce();
        if (!g_pGetWindowDpiAwarenessContext || !g_pSetThreadDpiAwarenessContext) return;
        DPI_AWARENESS_CONTEXT target = g_pGetWindowDpiAwarenessContext(hwnd);
        if (!target) return;
        DPI_AWARENESS_CONTEXT cur = g_pGetThreadDpiAwarenessContext ? g_pGetThreadDpiAwarenessContext() : nullptr;
        if (cur && g_pAreDpiAwarenessContextsEqual && g_pAreDpiAwarenessContextsEqual(cur, target)) {
            return;
        }
        prev_ = g_pSetThreadDpiAwarenessContext(target);
    }
    ~ScopedWindowDpiContext() noexcept {
        if (prev_ && g_pSetThreadDpiAwarenessContext) {
            g_pSetThreadDpiAwarenessContext(prev_);
        }
    }
    ScopedWindowDpiContext(const ScopedWindowDpiContext&) = delete;
    ScopedWindowDpiContext& operator=(const ScopedWindowDpiContext&) = delete;
private:
    DPI_AWARENESS_CONTEXT prev_ = nullptr;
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
        case HandoffSettleMode::SnapDropAsync:
            return IsWindowMinMaxAnimationEnabled() ? kMinMaxAnimSettleMs : kSnapDropAsyncMs;
        case HandoffSettleMode::QuickFrame:
            return kSettlePollMs;
        default:
            return 0u;
    }
}

void SafeUpdateTitlebar(HWND hwnd, UINT msg, WPARAM wParam, DWORD* outExCode);
void EnterNativeHandoff(HWND hwnd, bool keepInSizeMove, HandoffSettleMode settleMode, bool markIconic = false, bool forceResetTimer = false) noexcept;
bool IsWin11TopSnapBarSettingEnabled() noexcept;
bool IsWindowArrangementEnabled() noexcept;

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

// NOTE: Windows 11 (24H2/26100+) spawns a full-width transparent XamlExplorerHostIslandWindow
// (~3768x540, IsWindowVisible=TRUE, cloaked=0) at the top of the monitor the instant ANY drag
// begins anywhere on screen, and keeps it alive until AFTER WM_EXITSIZEMOVE. Therefore window
// existence/bounds of XamlExplorerHostIslandWindow MUST NOT be used to guess whether the Top Snap
// Bar is actively shrinking the dragged window — use strict physical cursor geometry instead!
int ResolveCursorMonitorEffectiveDpi(HMONITOR hMon, UINT fallbackDpi) noexcept {
    UINT dpi = fallbackDpi;
    if (hMon && g_pGetDpiForMonitor && g_pGetThreadDpiAwarenessContext && g_pGetAwarenessFromDpiAwarenessCtx) {
        DPI_AWARENESS_CONTEXT ctx = g_pGetThreadDpiAwarenessContext();
        if (g_pGetAwarenessFromDpiAwarenessCtx(ctx) == DPI_AWARENESS_PER_MONITOR_AWARE) {
            UINT monX = 0, monY = 0;
            if (SUCCEEDED(g_pGetDpiForMonitor(hMon, 0 /*MDT_EFFECTIVE_DPI*/, &monX, &monY)) && monX >= 96u) {
                dpi = monX;
            }
        }
    }
    return (dpi >= 96u && dpi <= 576u) ? static_cast<int>(dpi) : 96;
}

bool IsTopSnapBarActiveForDrag(
    bool alreadyEngaged,
    UINT dpi,
    int cursorDeltaY = 0,
    bool hasWinTop = false,
    int winTopY = 0,
    bool dragMovedUpward = true,
    int dragStartCursorY = 0) noexcept
{
    if (IsShellMultitaskingOrSnapActive()) return true;
    // Windows 10 (and Windows 11 with Top Snap Bar / Snap Layouts disabled) has no Top Snap Bar
    // that shrinks the window mid-drag; keep substituted titlebar continuously active!
    if (!IsWindows11OrNewer() || !IsWin11TopSnapBarSettingEnabled()) return false;

    POINT pt{};
    if (!GetCursorPos(&pt)) return false;
    HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    if (!hMon) return false;
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hMon, &mi)) return false;

    const int effDpi = ResolveCursorMonitorEffectiveDpi(hMon, dpi);
    const int directTopZone = mi.rcMonitor.top + MulDiv(6, effDpi, 96);
    const int fastTopZone   = mi.rcMonitor.top + MulDiv(6, effDpi, 96);

    if (alreadyEngaged) {
        // Once the cursor genuinely hit the top 6dp Snap Bar trigger strip, keep native DWM active
        // while hovering over the expanded Snap Bar dropdown (~135dp tall); once the user pulls
        // down below 135dp, release cleanly and restore our substituted titlebar overlay!
        const int releaseZone = mi.rcMonitor.top + MulDiv(135, effDpi, 96);
        return pt.y <= releaseZone;
    }

    // 1. Direct top-edge entry (6dp matches Windows 11's actual Snap Bar activation band).
    //    Require genuine upward approach (or starting well below the top bar) so grabbing a maximized
    //    or top-parked window and dragging downward/horizontally NEVER drops the substituted titlebar!
    const bool eligibleTopApproach =
        dragMovedUpward || (dragStartCursorY > mi.rcMonitor.top + MulDiv(24, effDpi, 96));
    if (eligibleTopApproach && pt.y <= directTopZone) {
        return true;
    }

    // 2. Window top edge slamming rapidly into monitor top while moving briskly upward toward Snap Bar
    if (hasWinTop && winTopY <= mi.rcMonitor.top + MulDiv(4, effDpi, 96) &&
        cursorDeltaY <= -MulDiv(10, effDpi, 96) &&
        pt.y <= mi.rcMonitor.top + MulDiv(18, effDpi, 96))
    {
        return true;
    }

    // 3. Fast upward flick prediction right below the top edge (48dp lookahead, high upward velocity):
    //    hands off 1~2 frames before y=0 without false-triggering during ordinary upper-screen drags!
    const int fastVelThresh = -MulDiv(16, effDpi, 96);
    const int fastLookaheadMaxY = mi.rcMonitor.top + MulDiv(48, effDpi, 96);
    if (cursorDeltaY <= fastVelThresh && pt.y <= fastLookaheadMaxY &&
        (pt.y + cursorDeltaY * 2) <= fastTopZone)
    {
        return true;
    }

    return false;
}

bool IsCursorInsideEngagedSnapBarReleaseBand(UINT dpi) noexcept {
    if (!IsWindows11OrNewer() || !IsWin11TopSnapBarSettingEnabled()) return false;
    POINT pt{};
    if (!GetCursorPos(&pt)) return false;
    HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    if (!hMon) return false;
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hMon, &mi)) return false;
    const int effDpi = ResolveCursorMonitorEffectiveDpi(hMon, dpi);
    return pt.y <= mi.rcMonitor.top + MulDiv(135, effDpi, 96);
}

// Detects when releasing an interactive drag at a monitor edge will trigger an Aero Snap / Maximize animation
bool IsCursorAtScreenSnapEdge(UINT dpi) noexcept {
    if (!IsWindowArrangementEnabled()) return false;
    POINT pt{};
    if (!GetCursorPos(&pt)) return false;
    HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    if (!hMon) return false;
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hMon, &mi)) return false;

    const int effDpi = ResolveCursorMonitorEffectiveDpi(hMon, dpi);
    const int edgeX  = MulDiv(4, effDpi, 96);
    const int edgeTop = MulDiv(4, effDpi, 96);
    return (pt.y <= mi.rcMonitor.top + edgeTop) ||
           (pt.x <= mi.rcMonitor.left + edgeX) ||
           (pt.x >= mi.rcMonitor.right - edgeX);
}

// Atomically hands titlebar rendering back to dwm.exe ONLY during genuine DWM GPU transforms:
//   1. Hides the layered overlay immediately (zero chance of wrong scale / floating position!)
//   2. Clears WTNCA_NODRAWCAPTION so dwm.exe draws the title natively inside hwnd's own visual
//      in 100% hardware transform lockstep!
void EnterNativeHandoff(HWND hwnd, bool keepInSizeMove, HandoffSettleMode settleMode, bool markIconic, bool forceResetTimer) noexcept {
    if (!hwnd) return;
    ScopedOverlayDpiContext dpiScope(hwnd);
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
                SetInSizeMoveLocked(it->second, false);
                it->second.snapBarEngaged  = false;
                it->second.hasDragCursorY  = false;
                it->second.dragMovedUpward = false;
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
            SetInSizeMoveLocked(st, false);
            st.snapBarEngaged  = false;
            st.hasDragCursorY  = false;
            st.dragMovedUpward = false;
        }
        if (markIconic) {
            st.wasIconic = true;
        }
        const ULONGLONG nowTick = GetTickCount64();
        const bool alreadyWaitingAnim =
            !forceResetTimer &&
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
    // Restore native DWM caption BEFORE hiding the overlay so DWM never composites a blank-title frame!
    if (needRestoreCaption) {
        SetNativeCaptionHidden(hwnd, false);
    }
    HideOverlayWindowNow(overlayHwnd);
    if (!scheduleSettle) {
        KillTimer(overlayHwnd, kSettleTimerId);
    } else if (needStartTimer) {
        SetTimer(overlayHwnd, kSettleTimerId, timerDelayMs, nullptr);
    }
}

// Evaluates Top Snap Bar state during an active drag (called from BOTH WH_GETMESSAGE WM_MOUSEMOVE
// inside user32!xxxMoveSize AND WH_CALLWNDPROC WM_WINDOWPOSCHANGING / WM_MOVING).
// Returns true if currently in Snap Bar / DWM un-shrink handoff (caller must NOT move/show overlay).
bool EvaluateDragSnapBarState(HWND hwnd, bool hasWinTop, int winTopY, bool allowInlineReveal = true) noexcept {
    if (!hwnd) return false;
    ScopedOverlayDpiContext dpiScope(hwnd);

    POINT curPt{};
    const bool haveCursor = (GetCursorPos(&curPt) != FALSE);

    HWND overlayHwnd = nullptr;
    UINT dpi = 96;
    bool inSizeMove      = false;
    bool wasSnapBar      = false;
    bool inHandoff       = false;
    bool dragMovedUpward = false;
    int  dragStartY      = 0;
    int  cursorDy        = 0;
    ULONGLONG settleUntil = 0;

    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        auto it = g_overlays.find(hwnd);
        if (it == g_overlays.end() || !it->second.overlayHwnd) return false;
        auto& st = it->second;
        inSizeMove  = st.inSizeMove;
        wasSnapBar  = st.snapBarEngaged;
        inHandoff   = st.inHandoff;
        settleUntil = st.settleUntilTick;
        overlayHwnd = st.overlayHwnd;
        dpi         = ResolveWindowPhysicalMonitorDpi(hwnd);
        if (dpi == 0) dpi = st.lastDpi;
        if (inSizeMove && haveCursor) {
            if (!st.hasDragCursorY) {
                st.dragStartCursorY = curPt.y;
                st.lastDragCursorY  = curPt.y;
                st.hasDragCursorY   = true;
            } else if (curPt.y != st.lastDragCursorY) {
                cursorDy = curPt.y - st.lastDragCursorY;
                st.lastDragCursorY = curPt.y;
                if (cursorDy < 0 || curPt.y < st.dragStartCursorY - MulDiv(4, static_cast<int>(dpi), 96)) {
                    st.dragMovedUpward = true;
                }
            }
        }
        dragMovedUpward = st.dragMovedUpward;
        dragStartY      = st.dragStartCursorY;
    }

    if (!inSizeMove) return false;

    const bool snapBarNow = IsTopSnapBarActiveForDrag(
        wasSnapBar, dpi, cursorDy, hasWinTop, winTopY, dragMovedUpward, dragStartY);
    if (snapBarNow) {
        if (!wasSnapBar || !inHandoff) {
            {
                std::lock_guard<std::mutex> lock(g_overlayMutex);
                auto it = g_overlays.find(hwnd);
                if (it != g_overlays.end()) it->second.snapBarEngaged = true;
            }
            EnterNativeHandoff(hwnd, /*keepInSizeMove=*/true, HandoffSettleMode::None);
        }
        return true;
    }

    if (wasSnapBar) {
        // User pulled back DOWN cleanly out of the Snap Bar without releasing:
        // keep native DWM active briefly while DWM un-shrinks the thumbnail back to 1:1 size,
        // then restore our substituted titlebar overlay cleanly (immune to WM_TIMER starvation!).
        const UINT unshrinkMs = IsWindowMinMaxAnimationEnabled() ? kSnapBarUnshrinkMs : kSnapDropAsyncMs;
        {
            std::lock_guard<std::mutex> lock(g_overlayMutex);
            auto it = g_overlays.find(hwnd);
            if (it != g_overlays.end()) {
                it->second.snapBarEngaged  = false;
                it->second.inHandoff       = true;
                it->second.settleUntilTick = GetTickCount64() + unshrinkMs;
                GetWindowRect(hwnd, &it->second.settleCheckRc);
            }
        }
        TitlebarGuard guard;
        SetTimer(overlayHwnd, kSettleTimerId, unshrinkMs, nullptr);
        return true;
    }

    // Immune to WM_TIMER starvation inside user32!xxxMoveSize: once the Snap Bar un-shrink settle
    // deadline has elapsed, reveal the overlay immediately right here instead of staying stuck in
    // native DWM handoff for the entire remainder of the drag!
    if (inHandoff && settleUntil != 0 && GetTickCount64() >= settleUntil) {
        {
            std::lock_guard<std::mutex> lock(g_overlayMutex);
            auto it = g_overlays.find(hwnd);
            if (it != g_overlays.end() && it->second.inHandoff && !it->second.snapBarEngaged) {
                it->second.inHandoff       = false;
                it->second.settleUntilTick = 0;
            }
        }
        {
            TitlebarGuard guard;
            KillTimer(overlayHwnd, kSettleTimerId);
        }
        if (allowInlineReveal && GetTitlebarReentrancyDepth() == 0) {
            DWORD ex = 0;
            SafeUpdateTitlebar(hwnd, kMsgOverlayReveal, 0, &ex);
            if (ex != 0) GetHookState().RecordFaultAndTripBreaker(L"Titlebar::DragUnshrinkReveal", ex);
        }
        return false;
    }

    return inHandoff;
}

// Synchronous zero-lag drag follow called in WH_CALLWNDPROC(WM_WINDOWPOSCHANGING) BEFORE hwnd
// commits its move! Keeps substituted titlebars locked 1:1 in physical PMv2 pixels during normal
// desktop dragging (even for DPI-Unaware / System-Aware windows!), and instantaneously switches to
// native DWM caption only when genuine Top Snap Bar engages!
void HandleInteractiveDragStep(HWND hwnd, const WINDOWPOS* wp) noexcept {
    if (!hwnd || !wp) return;
    ScopedOverlayDpiContext dpiScope(hwnd);

    HWND overlayHwnd = nullptr;
    bool inSizeMove = false;
    bool isVisible  = false;
    bool inHandoff  = false;
    bool prevZoomed = false;
    bool scaleLogToPhys = false;
    int  relX = 0, relY = 0;
    int  prevWinW = 0, prevWinH = 0;
    int  anchorLogX = 0, anchorLogY = 0, anchorLogW = 0, anchorLogH = 0;
    int  anchorPhysX = 0, anchorPhysY = 0;
    UINT winLogDpi = 96, monPhysDpi = 96;

    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        auto it = g_overlays.find(hwnd);
        if (it == g_overlays.end() || !it->second.overlayHwnd) return;
        auto& st = it->second;
        inSizeMove     = st.inSizeMove;
        isVisible      = st.visible;
        inHandoff      = st.inHandoff;
        prevZoomed     = st.lastZoomed;
        overlayHwnd    = st.overlayHwnd;
        relX           = st.relOffsetX;
        relY           = st.relOffsetY;
        prevWinW       = st.lastWinRc.right - st.lastWinRc.left;
        prevWinH       = st.lastWinRc.bottom - st.lastWinRc.top;
        scaleLogToPhys = st.dragScaleLogToPhys;
        anchorLogX     = st.dragAnchorLogX;
        anchorLogY     = st.dragAnchorLogY;
        anchorLogW     = st.dragAnchorLogW;
        anchorLogH     = st.dragAnchorLogH;
        anchorPhysX    = st.dragAnchorPhysX;
        anchorPhysY    = st.dragAnchorPhysY;
        winLogDpi      = st.dragWinLogDpi;
        monPhysDpi     = st.dragMonPhysDpi;
    }

    const bool hasWinTop = ((wp->flags & SWP_NOMOVE) == 0);
    int physWinX = wp->x;
    int physWinY = wp->y;
    if (hasWinTop && scaleLogToPhys && winLogDpi > 0 && monPhysDpi > 0) {
        physWinX = anchorPhysX + MulDiv(wp->x - anchorLogX, static_cast<int>(monPhysDpi), static_cast<int>(winLogDpi));
        physWinY = anchorPhysY + MulDiv(wp->y - anchorLogY, static_cast<int>(monPhysDpi), static_cast<int>(winLogDpi));
    }

    if (EvaluateDragSnapBarState(hwnd, hasWinTop, physWinY)) {
        return;
    }

    if (!inSizeMove || !isVisible || inHandoff) return;

    // Cross-monitor mixed-DPI transition during interactive drag (especially critical for System-Aware
    // apps like Notepad++ and DPI-Unaware windows, which NEVER receive WM_DPICHANGED when crossing
    // from e.g. a 100% 2K monitor onto a 150%/200% 4K monitor!):
    // Hand off briefly to native DWM for 1 frame so UpdateTitlebarForWindow re-renders at the new
    // monitor's physical DPI and re-anchors dragAnchorLog/Phys/Dpi instead of applying Monitor A's
    // stale coordinate ratio on Monitor B!
    const UINT liveMonDpi = ResolveWindowPhysicalMonitorDpi(hwnd);
    if (liveMonDpi != monPhysDpi) {
        EnterNativeHandoff(hwnd, /*keepInSizeMove=*/true, HandoffSettleMode::QuickFrame);
        return;
    }

    // Tear-off unmaximize drag (dragging a Maximized window downward) changes IsZoomed and jumps size:
    // skip applying stale maximized relOffsetX/relOffsetY so WM_WINDOWPOSCHANGED recomputes exact restored rect!
    const bool isZoomedNow = (IsZoomed(hwnd) != FALSE);
    const int refLogW = (anchorLogW > 0) ? anchorLogW : prevWinW;
    const int refLogH = (anchorLogH > 0) ? anchorLogH : prevWinH;
    const bool bigSizeJump = ((wp->flags & SWP_NOSIZE) == 0) && refLogW > 0 && refLogH > 0 &&
        (std::abs(wp->cx - refLogW) >= 32 || std::abs(wp->cy - refLogH) >= 32);
    if (isZoomedNow != prevZoomed || bigSizeJump) {
        return;
    }

    // Normal 1:1 desktop drag AND Left/Top border resize:
    // Move overlayHwnd synchronously in WM_WINDOWPOSCHANGING (BEFORE heavy apps like
    // Windows Media Player Legacy run their synchronous WM_WINDOWPOSCHANGED/WM_SIZE layout!).
    if (hasWinTop) {
        const int newX = physWinX + relX;
        const int newY = physWinY + relY;
        int newPhysWinW = prevWinW;
        int newPhysWinH = prevWinH;
        if ((wp->flags & SWP_NOSIZE) == 0 && wp->cx > 0 && wp->cy > 0) {
            if (scaleLogToPhys && winLogDpi > 0 && monPhysDpi > 0) {
                newPhysWinW = MulDiv(wp->cx, static_cast<int>(monPhysDpi), static_cast<int>(winLogDpi));
                newPhysWinH = MulDiv(wp->cy, static_cast<int>(monPhysDpi), static_cast<int>(winLogDpi));
            } else {
                newPhysWinW = wp->cx;
                newPhysWinH = wp->cy;
            }
        }
        {
            std::lock_guard<std::mutex> lock(g_overlayMutex);
            auto it = g_overlays.find(hwnd);
            if (it != g_overlays.end()) {
                it->second.lastX = newX;
                it->second.lastY = newY;
                it->second.lastWinRc = { physWinX, physWinY, physWinX + newPhysWinW, physWinY + newPhysWinH };
            }
        }
        TitlebarGuard guard;
        SetWindowPos(overlayHwnd, nullptr, newX, newY, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSENDCHANGING);
    }
}

void HandleEnterSizeMove(HWND hwnd) noexcept {
    if (!hwnd) return;
    RECT logRc{};
    UINT winLogDpi = 96;
    {
        ScopedWindowDpiContext winScope(hwnd);
        GetWindowRect(hwnd, &logRc);
        winLogDpi = g_pGetDpiForWindow ? g_pGetDpiForWindow(hwnd) : 96u;
        if (winLogDpi == 0) winLogDpi = 96u;
    }

    ScopedOverlayDpiContext dpiScope(hwnd);
    RECT physRc{};
    GetWindowRect(hwnd, &physRc);
    UINT monPhysDpi = ResolveWindowPhysicalMonitorDpi(hwnd);
    POINT pt{};
    const bool havePt = (GetCursorPos(&pt) != FALSE);

    bool tracked = false;
    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        auto it = g_overlays.find(hwnd);
        if (it != g_overlays.end() && it->second.overlayHwnd) {
            if (it->second.inSizeMove) {
                return; // Idempotent when both TitlebarCallWndProc and Hook_DefWindowProcW fire
            }
            SetInSizeMoveLocked(it->second, true);
            it->second.snapBarEngaged     = false;
            it->second.hasDragCursorY     = havePt;
            it->second.dragMovedUpward    = false;
            it->second.dragStartCursorY   = havePt ? pt.y : 0;
            it->second.lastDragCursorY    = havePt ? pt.y : 0;
            it->second.dragAnchorLogX     = logRc.left;
            it->second.dragAnchorLogY     = logRc.top;
            it->second.dragAnchorLogW     = logRc.right - logRc.left;
            it->second.dragAnchorLogH     = logRc.bottom - logRc.top;
            it->second.dragAnchorPhysX    = physRc.left;
            it->second.dragAnchorPhysY    = physRc.top;
            it->second.dragWinLogDpi      = winLogDpi;
            it->second.dragMonPhysDpi     = monPhysDpi;
            it->second.dragScaleLogToPhys = (winLogDpi != monPhysDpi) ||
                (std::abs((physRc.right - physRc.left) - (logRc.right - logRc.left)) > 4);
            tracked = true;
        }
    }
    if (!tracked) return;

    // On WM_ENTERSIZEMOVE, NEVER drop the substituted titlebar unless Shell Multitasking is active!
    if (IsShellMultitaskingOrSnapActive()) {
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
    ScopedOverlayDpiContext dpiScope(hwnd);
    UINT dpi = 96;
    bool needSnapSettle = false;
    bool activeSnapOrEdge = false;
    bool zoomChanged = false;
    bool tracked = false;
    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        auto it = g_overlays.find(hwnd);
        if (it != g_overlays.end() && it->second.overlayHwnd) {
            auto& st = it->second;
            // Idempotent when both Hook_DefWindowProcW and TitlebarCallWndRetProc handle WM_EXITSIZEMOVE:
            // once Call #1 cleared inSizeMove & snapBarEngaged, Call #2 must not clobber the settle transition!
            if (!st.inSizeMove && !st.snapBarEngaged) {
                return;
            }
            tracked = true;
            dpi = ResolveWindowPhysicalMonitorDpi(hwnd);
            if (dpi == 0) dpi = st.lastDpi;
            const bool isZoomedNow = (IsZoomed(hwnd) != FALSE);
            zoomChanged = (st.lastZoomed != isZoomedNow);
            const bool atEdge = IsCursorAtScreenSnapEdge(dpi);
            // Only treat as Snap Bar drop if Snap Bar was ACTUALLY engaged during this drag AND
            // the cursor is still inside the Snap Bar drop zone on mouse-up!
            const bool droppedInSnapBar = st.snapBarEngaged && IsCursorInsideEngagedSnapBarReleaseBand(dpi);
            activeSnapOrEdge = atEdge || droppedInSnapBar;
            if (activeSnapOrEdge || st.snapBarEngaged || st.inHandoff || zoomChanged) {
                needSnapSettle = true;
            }
            SetInSizeMoveLocked(st, false);
            st.snapBarEngaged     = false;
            st.hasDragCursorY     = false;
            st.dragMovedUpward    = false;
            st.dragScaleLogToPhys = false;
        }
    }
    if (!tracked) return;

    if (needSnapSettle) {
        if (activeSnapOrEdge) {
            // Released inside an expanded Top Snap Bar or at a screen snap edge: Explorer.exe commits
            // the split/snap rect asynchronously after WM_EXITSIZEMOVE.
            EnterNativeHandoff(hwnd, /*keepInSizeMove=*/false, HandoffSettleMode::SnapDropAsync);
        } else if (zoomChanged && IsWindowMinMaxAnimationEnabled()) {
            EnterNativeHandoff(hwnd, /*keepInSizeMove=*/false, HandoffSettleMode::MinMaxAnimation);
        } else {
            // Dropped in open desktop space without triggering a Snap Bar/edge snap or maximize animation:
            // restore full-color overlay immediately (0ms) so there is no awkward delayed handoff switch!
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
        case WM_SETICON:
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
            } else if (cw->message == WM_MOVING && cw->lParam != 0) {
                if (IsOverlayTrackedWindow(cw->hwnd)) {
                    LastErrorGuard errGuard;
                    const auto* rc = reinterpret_cast<const RECT*>(cw->lParam);
                    EvaluateDragSnapBarState(cw->hwnd, true, rc->top);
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
                    // Preserve active drag state when crossing mixed-DPI monitors mid-drag!
                    EnterNativeHandoff(cw->hwnd, /*keepInSizeMove=*/(cw->message == WM_DPICHANGED), HandoffSettleMode::QuickFrame);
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
            bool pureZOrderOnly = false;
            bool skipNoopPos = false;
            if (cw->message == WM_WINDOWPOSCHANGED && cw->lParam != 0) {
                const auto* wp = reinterpret_cast<const WINDOWPOS*>(cw->lParam);
                constexpr UINT kGeomOrVisFlags = SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW | SWP_HIDEWINDOW | SWP_FRAMECHANGED;
                if ((wp->flags & kGeomOrVisFlags) == (SWP_NOMOVE | SWP_NOSIZE)) {
                    if ((wp->flags & SWP_NOZORDER) == 0) {
                        pureZOrderOnly = true;
                    } else {
                        skipNoopPos = true;
                    }
                }
            }
            if (pureZOrderOnly && IsOverlayTrackedWindow(cw->hwnd)) {
                LastErrorGuard errGuard;
                SyncTrackedOverlayZOrderOnly(cw->hwnd);
            } else if (!skipNoopPos && IsOverlayTrackedWindow(cw->hwnd)) {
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

// Per-thread WH_GETMESSAGE hook: inspects WM_MOUSEMOVE directly inside user32!xxxMoveSize's
// modal drag loop (where WM_MOUSEMOVE never reaches WndProc and floods out low-priority WM_TIMER!).
// Zero overhead outside an active drag (single relaxed atomic load).
LRESULT CALLBACK TitlebarGetMsgProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && wParam == PM_REMOVE && lParam != 0 &&
        g_activeDragCount.load(std::memory_order_relaxed) > 0 &&
        GetTitlebarReentrancyDepth() == 0 &&
        !ReentrancyGuard::IsInsideHook())
    {
        const auto* msg = reinterpret_cast<const MSG*>(lParam);
        if (msg->message == WM_MOUSEMOVE || msg->message == WM_NCMOUSEMOVE) {
            HWND dragHwnd = nullptr;
            const DWORD curTid = GetCurrentThreadId();
            {
                std::lock_guard<std::mutex> lock(g_overlayMutex);
                for (const auto& kv : g_overlays) {
                    if (kv.second.ownerTid == curTid && kv.second.inSizeMove) {
                        dragHwnd = kv.first;
                        break;
                    }
                }
            }
            if (dragHwnd) {
                LastErrorGuard errGuard;
                EvaluateDragSnapBarState(dragHwnd, false, 0);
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
        if (it != g_threadHooks.end() && it->second.cwp != nullptr &&
            it->second.cwpRet != nullptr && it->second.getMsg != nullptr) {
            return;
        }
    }
    HHOOK hCwp    = SetWindowsHookExW(WH_CALLWNDPROC,    TitlebarCallWndProc,    nullptr, tid);
    HHOOK hCwpRet = SetWindowsHookExW(WH_CALLWNDPROCRET, TitlebarCallWndRetProc, nullptr, tid);
    HHOOK hGetMsg = SetWindowsHookExW(WH_GETMESSAGE,     TitlebarGetMsgProc,     nullptr, tid);

    HHOOK dropCwp = nullptr, dropCwpRet = nullptr, dropGetMsg = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        auto& pair = g_threadHooks[tid];
        if (!pair.cwp && hCwp) pair.cwp = hCwp;
        else dropCwp = hCwp;
        if (!pair.cwpRet && hCwpRet) pair.cwpRet = hCwpRet;
        else dropCwpRet = hCwpRet;
        if (!pair.getMsg && hGetMsg) pair.getMsg = hGetMsg;
        else dropGetMsg = hGetMsg;
    }
    if (dropCwp) UnhookWindowsHookEx(dropCwp);
    if (dropCwpRet) UnhookWindowsHookEx(dropCwpRet);
    if (dropGetMsg) UnhookWindowsHookEx(dropGetMsg);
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
    if (pair.getMsg) UnhookWindowsHookEx(pair.getMsg);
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
            ScopedOverlayDpiContext dpiScope(owner);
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
                if (st.snapBarEngaged ||
                    (st.inSizeMove && IsTopSnapBarActiveForDrag(
                        st.snapBarEngaged, st.lastDpi, 0, false, 0, st.dragMovedUpward, st.dragStartCursorY)))
                {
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
            ScopedOverlayDpiContext dpiScope(owner);
            if (!IsWindowVisible(owner) || IsIconic(owner) || IsWindowCloaked(owner)) {
                EnterNativeHandoff(owner, false, HandoffSettleMode::None, IsIconic(owner) != FALSE);
                return 0;
            }
            if (IsShellMultitaskingOrSnapActive()) {
                EnterNativeHandoff(owner, false, HandoffSettleMode::QuickFrame);
                return 0;
            }

            // Continuous Z-order occlusion guard: if any foreground window (e.g. browser/IDE) moved
            // in front of owner (especially owned dialogs like HWiNFO64 Sensors), snap overlayHwnd
            // strictly immediately above owner so it NEVER leaks over other windows' content!
            if (!IsOverlayZOrderAlignedWithOwner(owner, hwndOverlay)) {
                TitlebarGuard zGuard;
                SyncOverlayZOrderImmediatelyAboveOwner(owner, hwndOverlay, false);
            }

            bool inSizeMove = false;
            bool driftedPureMove = false;
            bool driftedSizeOrZoom = false;
            bool dpiChanged = false;
            bool configChanged = false;
            RECT curWinRc{};
            const bool haveRc = (GetWindowRect(owner, &curWinRc) != FALSE);
            const bool isZoomedNow = (IsZoomed(owner) != FALSE);
            const UINT liveMonDpi = ResolveWindowPhysicalMonitorDpi(owner);
            const uint32_t curGen = static_cast<uint32_t>(GetHookState().GetCurrentGeneration());
            {
                std::lock_guard<std::mutex> lock(g_overlayMutex);
                auto it = g_overlays.find(owner);
                if (it != g_overlays.end()) {
                    inSizeMove = it->second.inSizeMove;
                    if (it->second.visible && it->second.lastConfigGen != curGen) {
                        configChanged = true;
                    }
                    if (!inSizeMove && it->second.visible && it->second.lastDpi != liveMonDpi) {
                        dpiChanged = true;
                    }
                    if (!inSizeMove && haveRc && it->second.visible && it->second.hasBaselineGeom &&
                        !EqualRect(&curWinRc, &it->second.lastWinRc))
                    {
                        const int curW  = curWinRc.right - curWinRc.left;
                        const int curH  = curWinRc.bottom - curWinRc.top;
                        const int prevW = it->second.lastWinRc.right - it->second.lastWinRc.left;
                        const int prevH = it->second.lastWinRc.bottom - it->second.lastWinRc.top;
                        if (curW == prevW && curH == prevH && isZoomedNow == it->second.lastZoomed && !dpiChanged) {
                            driftedPureMove = true;
                        } else {
                            driftedSizeOrZoom = true;
                        }
                    }
                }
            }
            if (inSizeMove) {
                EvaluateDragSnapBarState(owner, haveRc, curWinRc.top, /*allowInlineReveal=*/true);
                return 0;
            }
            if (configChanged) {
                DWORD ex = 0;
                SafeUpdateTitlebar(owner, WM_SETTINGCHANGE, 0, &ex);
                if (ex != 0) GetHookState().RecordFaultAndTripBreaker(L"Titlebar::WatchdogConfig", ex);
                return 0;
            }
            if (dpiChanged || driftedSizeOrZoom) {
                EnterNativeHandoff(owner, false, HandoffSettleMode::QuickFrame);
                return 0;
            }
            if (driftedPureMove) {
                // Pure translation outside WM_ENTERSIZEMOVE (e.g. custom drag via MoveWindow/SetWindowPos):
                // sync overlay position seamlessly without hiding it or flashing native DWM caption!
                DWORD ex = 0;
                SafeUpdateTitlebar(owner, WM_MOVE, 0, &ex);
                if (ex != 0) GetHookState().RecordFaultAndTripBreaker(L"Titlebar::WatchdogMove", ex);
                return 0;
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
        g_pGetSystemMetricsForDpi = reinterpret_cast<FnGetSystemMetricsForDpi>(
            GetProcAddress(hUser, "GetSystemMetricsForDpi"));
        g_pSystemParametersInfoForDpi = reinterpret_cast<FnSystemParametersInfoForDpi>(
            GetProcAddress(hUser, "SystemParametersInfoForDpi"));
        g_pGetThreadDpiAwarenessContext = reinterpret_cast<FnGetThreadDpiAwarenessContext>(
            GetProcAddress(hUser, "GetThreadDpiAwarenessContext"));
        g_pGetWindowDpiAwarenessContext = reinterpret_cast<FnGetWindowDpiAwarenessContext>(
            GetProcAddress(hUser, "GetWindowDpiAwarenessContext"));
        g_pSetThreadDpiAwarenessContext = reinterpret_cast<FnSetThreadDpiAwarenessContext>(
            GetProcAddress(hUser, "SetThreadDpiAwarenessContext"));
        g_pAreDpiAwarenessContextsEqual = reinterpret_cast<FnAreDpiAwarenessContextsEqual>(
            GetProcAddress(hUser, "AreDpiAwarenessContextsEqual"));
        g_pGetAwarenessFromDpiAwarenessCtx = reinterpret_cast<FnGetAwarenessFromDpiAwarenessCtx>(
            GetProcAddress(hUser, "GetAwarenessFromDpiAwarenessContext"));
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

    HMODULE hShcore = GetModuleHandleW(L"shcore.dll");
    if (!hShcore) hShcore = LoadLibraryW(L"shcore.dll");
    if (hShcore) {
        g_pGetDpiForMonitor = reinterpret_cast<FnGetDpiForMonitor>(GetProcAddress(hShcore, "GetDpiForMonitor"));
    }
}

void RefreshDwmThemeCache(bool force) {
    std::lock_guard<std::mutex> lock(g_themeMutex);
    if (g_dwmTheme.loaded && !force) return;
    if (force) {
        g_captionMetricsCache.clear();
        g_customCaptionFaceCache.clear();
    }

    g_dwmTheme.loaded                  = true;
    g_dwmTheme.colorPrevalence         = false;
    g_dwmTheme.hasInactiveAccent       = false;
    g_dwmTheme.appsLightTheme          = true;
    g_dwmTheme.enableSnapBar           = true;
    g_dwmTheme.windowArrangementActive = true;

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

    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced", 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        DWORD val = 1, sz = sizeof(val);
        if (RegQueryValueExW(hKey, L"EnableSnapBar", nullptr, nullptr, reinterpret_cast<LPBYTE>(&val), &sz) == ERROR_SUCCESS) {
            g_dwmTheme.enableSnapBar = (val != 0);
        }
        RegCloseKey(hKey);
    }

    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        wchar_t buf[16]{};
        DWORD type = 0, sz = sizeof(buf);
        if (RegQueryValueExW(hKey, L"WindowArrangementActive", nullptr, &type, reinterpret_cast<LPBYTE>(buf), &sz) == ERROR_SUCCESS &&
            type == REG_SZ && buf[0] == L'0') {
            g_dwmTheme.windowArrangementActive = false;
        }
        RegCloseKey(hKey);
    }
}

bool IsWin11TopSnapBarSettingEnabled() noexcept {
    RefreshDwmThemeCache(false);
    std::lock_guard<std::mutex> lock(g_themeMutex);
    return g_dwmTheme.enableSnapBar && g_dwmTheme.windowArrangementActive;
}

bool IsWindowArrangementEnabled() noexcept {
    RefreshDwmThemeCache(false);
    std::lock_guard<std::mutex> lock(g_themeMutex);
    return g_dwmTheme.windowArrangementActive;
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

    HINSTANCE hInst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = OverlayWndProc;
    wc.hInstance     = hInst;
    wc.lpszClassName = kOverlayClassName;

    if (RegisterClassExW(&wc) != 0) {
        g_overlayClassRegistered.store(true, std::memory_order_release);
        return true;
    }
    if (GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
        // Guard against a stale class left over from an earlier unload/re-injection of saeot_hook
        // at a different ASLR base address (which would leave lpfnWndProc pointing to unmapped code!).
        WNDCLASSEXW existing{};
        existing.cbSize = sizeof(existing);
        if (GetClassInfoExW(hInst, kOverlayClassName, &existing) && existing.lpfnWndProc == OverlayWndProc) {
            g_overlayClassRegistered.store(true, std::memory_order_release);
            return true;
        }
        UnregisterClassW(kOverlayClassName, hInst);
        if (RegisterClassExW(&wc) != 0) {
            g_overlayClassRegistered.store(true, std::memory_order_release);
            return true;
        }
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
    ScopedOverlayDpiContext dpiScope(hwnd);
    outDpi = ResolveWindowPhysicalMonitorDpi(hwnd);
    if (outDpi == 0) outDpi = 96u;

    if (!g_pDwmGetWindowAttribute) return false;
    if (IsWindowCloaked(hwnd)) return false;

    // Never attach a titlebar overlay to click-through, color-key, or per-pixel UpdateLayeredWindow
    // surfaces (GPU overlays, WPF AllowsTransparency=True, custom CEF transparent chrome), while
    // ALLOWING standard WS_CAPTION windows that use LWA_ALPHA opacity (e.g. Windows 11 conhost.exe!).
    const LONG winExStyle = GetWindowLongW(hwnd, GWL_EXSTYLE);
    if (IsUnsupportedLayeredWindow(hwnd, winExStyle)) {
        return false;
    }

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

    POINT clientOrigin{ 0, 0 };
    if (!ClientToScreen(hwnd, &clientOrigin)) return false;

    const int winW = winRc.right - winRc.left;
    const int extW = extRc.right - extRc.left;
    bool convertedViaWin32 = false;
    DPI_AWARENESS curThreadAwareness = DPI_AWARENESS_INVALID;
    if (g_pGetThreadDpiAwarenessContext && g_pGetAwarenessFromDpiAwarenessCtx) {
        curThreadAwareness = g_pGetAwarenessFromDpiAwarenessCtx(g_pGetThreadDpiAwarenessContext());
    }
    // Only invoke PhysicalToLogicalPointForPerMonitorDPI when the thread is NOT already in
    // PER_MONITOR_AWARE_V2 (pre-1703 fallback). In PMv2, winRc and extRc are ALREADY physical pixels;
    // running P2L on System-Aware apps (e.g. Notepad++) on mixed-DPI displays shifts extRc into wrong logical coords!
    if (g_pPhysicalToLogicalPointPMDpi && ShouldConvertDwmExtRectWithP2L(curThreadAwareness)) {
        POINT tl{ extRc.left, extRc.top };
        POINT br{ extRc.right, extRc.bottom };
        if (g_pPhysicalToLogicalPointPMDpi(hwnd, &tl) && g_pPhysicalToLogicalPointPMDpi(hwnd, &br)) {
            const int convW = br.x - tl.x;
            if (convW > 0 && winW > 0 && std::abs(convW - winW) <= std::max(32, winW / 6)) {
                if (extW > 0 && std::abs(convW - extW) > 4) {
                    if (capBtnRc.right > winW + 16) {
                        capBtnRc.left  = MulDiv(capBtnRc.left,  convW, extW);
                        capBtnRc.right = MulDiv(capBtnRc.right, convW, extW);
                    } else if ((capBtnRc.bottom - capBtnRc.top) > MulDiv(44, static_cast<int>(outDpi), 96)) {
                        int scaledBtnW = MulDiv(capBtnRc.right - capBtnRc.left, convW, extW);
                        capBtnRc.left = std::max<int>(0, capBtnRc.right - scaledBtnW);
                    }
                    if ((capBtnRc.bottom - capBtnRc.top) > MulDiv(44, static_cast<int>(outDpi), 96)) {
                        capBtnRc.top    = MulDiv(capBtnRc.top,    convW, extW);
                        capBtnRc.bottom = MulDiv(capBtnRc.bottom, convW, extW);
                    }
                }
                extRc.left   = tl.x;
                extRc.top    = tl.y;
                extRc.right  = br.x;
                extRc.bottom = br.y;
                convertedViaWin32 = true;
            }
        }
    }

    const bool isMaximized = (IsZoomed(hwnd) != FALSE);
    const int inL = extRc.left - winRc.left;
    const int inR = winRc.right - extRc.right;
    const int inT = extRc.top - winRc.top;
    const int maxFrameTol = MulDiv(24, static_cast<int>(outDpi), 96);
    // Tight symmetry & vertical lag check: DWMWA_EXTENDED_FRAME_BOUNDS updates asynchronously in dwm.exe
    // and can lag 1~2 frames behind GetWindowRect during drags/resizes! Left/right shadow insets are always
    // symmetric (|inL - inR| <= 3) and non-maximized top inset is ~0 (|inT| <= 3).
    const bool extHorizAsym = (std::abs(inL - inR) > 3) || (inL < -2) || (inL > maxFrameTol);
    const bool extVertDesync = isMaximized
        ? (inT < 0 || inT > maxFrameTol || std::abs(inT - inL) > 4)
        : (std::abs(inT) > 3);
    const bool extDesyncedFromWin = extHorizAsym || extVertDesync ||
        (std::abs((extRc.right - extRc.left) - winW) > maxFrameTol * 2);
    if (winW > 0 && extW > 0 && extDesyncedFromWin) {
        if (!convertedViaWin32) {
            UINT monDpiX = outDpi, monDpiY = outDpi;
            if (g_pGetDpiForMonitor) {
                HMONITOR hMon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
                if (hMon) g_pGetDpiForMonitor(hMon, 0 /*MDT_EFFECTIVE_DPI*/, &monDpiX, &monDpiY);
            }
            if (monDpiX != outDpi && monDpiX > 0) {
                if (capBtnRc.right > winW + 16) {
                    capBtnRc.left  = MulDiv(capBtnRc.left,  static_cast<int>(outDpi), static_cast<int>(monDpiX));
                    capBtnRc.right = MulDiv(capBtnRc.right, static_cast<int>(outDpi), static_cast<int>(monDpiX));
                }
                if ((capBtnRc.bottom - capBtnRc.top) > MulDiv(44, static_cast<int>(outDpi), 96)) {
                    capBtnRc.top    = MulDiv(capBtnRc.top,    static_cast<int>(outDpi), static_cast<int>(monDpiX));
                    capBtnRc.bottom = MulDiv(capBtnRc.bottom, static_cast<int>(outDpi), static_cast<int>(monDpiX));
                }
            }
        }
        // Safe synchronous anchor relative to winRc + clientOrigin (immune to 1~2 frame DWM drag/unmaximize lag
        // and secondary/negative-coordinate monitors!).
        const LONG st = GetWindowLongW(hwnd, GWL_STYLE);
        const int rawBorderX = clientOrigin.x - winRc.left;
        if (isMaximized) {
            bool anchoredToWork = false;
            HMONITOR hMon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi{};
            mi.cbSize = sizeof(mi);
            if (hMon && GetMonitorInfoW(hMon, &mi) &&
                winRc.left <= mi.rcWork.left && winRc.top <= mi.rcWork.top &&
                winRc.right >= mi.rcWork.right && winRc.bottom >= mi.rcWork.bottom &&
                (mi.rcWork.left - winRc.left) <= maxFrameTol &&
                (mi.rcWork.top  - winRc.top)  <= maxFrameTol) {
                extRc = mi.rcWork;
                anchoredToWork = true;
            }
            if (!anchoredToWork) {
                const int maxFrame = std::clamp<int>(rawBorderX, 0, maxFrameTol);
                extRc.left   = winRc.left   + maxFrame;
                extRc.top    = winRc.top    + maxFrame;
                extRc.right  = winRc.right  - maxFrame;
                extRc.bottom = winRc.bottom - maxFrame;
            }
        } else {
            const int borderX = (rawBorderX >= 2 && rawBorderX <= MulDiv(16, static_cast<int>(outDpi), 96))
                ? std::max(0, rawBorderX - MulDiv(1, static_cast<int>(outDpi), 96))
                : ((st & WS_THICKFRAME) ? MulDiv(7, static_cast<int>(outDpi), 96) : MulDiv(5, static_cast<int>(outDpi), 96));
            extRc.left   = winRc.left + borderX;
            extRc.top    = winRc.top;
            extRc.right  = winRc.right - borderX;
            extRc.bottom = winRc.bottom - borderX;
        }
    }

    // Re-anchor lagged DWMWA_CAPTION_BUTTON_BOUNDS during tear-off unmaximize or fast width resize
    // (when DWM still reports the old maximized right edge on a freshly restored narrower window!).
    {
        const int rawCapBtnW = capBtnRc.right - capBtnRc.left;
        const int expectedRight = extRc.right - winRc.left;
        if (rawCapBtnW >= 24 && expectedRight > rawCapBtnW &&
            std::abs(capBtnRc.right - expectedRight) > MulDiv(16, static_cast<int>(outDpi), 96))
        {
            capBtnRc.right = expectedRight;
            capBtnRc.left  = std::max<int>(0, expectedRight - rawCapBtnW);
        }
    }

    const int capBtnW = capBtnRc.right - capBtnRc.left;
    const int capBtnH = capBtnRc.bottom - capBtnRc.top;
    if (capBtnW < 24 || capBtnH < 16 || capBtnH > MulDiv(96, static_cast<int>(outDpi), 96)) {
        return false;
    }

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
    // Check BOTH per-instance icon (WM_GETICON ICON_SMALL/ICON_BIG — used by #32770 dialogs such as
    // Windows Run 'Win+R' which have WS_EX_DLGMODALFRAME + no class icon) AND class icon!
    // Short-circuit for normal non-DLGMODALFRAME windows so we avoid redundant WM_GETICON messages.
    // Intentionally exclude ICON_SMALL2 so iconless WS_EX_DLGMODALFRAME dialogs stay at 9dp.
    bool hasIcon = false;
    if (!isToolWindow && (style & WS_SYSMENU) != 0) {
        if ((exStyle & WS_EX_DLGMODALFRAME) == 0) {
            hasIcon = true;
        } else {
            hasIcon =
                (GetClassLongPtrW(hwnd, GCLP_HICONSM) != 0) ||
                (GetClassLongPtrW(hwnd, GCLP_HICON) != 0) ||
                (SendMessageW(hwnd, WM_GETICON, ICON_SMALL, 0) != 0) ||
                (SendMessageW(hwnd, WM_GETICON, ICON_BIG, 0) != 0);
        }
    }

    // Empirically verified Windows 11 native DWM caption text origins across ALL window border styles
    // (Sizable WS_THICKFRAME, FixedSingle, FixedDialog, Fixed3D, ToolWindow, Maximized) & DPIs:
    //   - Maximized uses a constant 2px inner margin from extRc.left.
    //   - Non-maximized windows place caption content at extRc.left + extOff + 2*borderPx
    //     (where extOff = extRc.left - winRc.left and borderPx = clientOrigin.x - extRc.left,
    //      matching Sizable, FixedSingle/FixedDialog/FixedTool, and Fixed3D to 0px!).
    //   - When a small caption icon is present, text shifts right by SM_CXSMICON(dpi) + MulDiv(5, dpi, 96)
    //     (96 DPI: 16+5=21; 168 DPI: 28+9=37).
    const int iconW = g_pGetSystemMetricsForDpi
        ? g_pGetSystemMetricsForDpi(SM_CXSMICON, outDpi)
        : MulDiv(16, static_cast<int>(outDpi), 96);
    const int leftPad  = ComputeCaptionLeftPad(
        isMaximized, hasIcon, extRc.left - winRc.left, clientOrigin.x - extRc.left, iconW, outDpi);
    const int rightPad = MulDiv(3, static_cast<int>(outDpi), 96);

    outRect.left   = extRc.left + leftPad;
    outRect.top    = extRc.top;
    outRect.right  = winRc.left + capBtnRc.left - rightPad;
    outRect.bottom = ComputeMaximizedAwareCaptionBottom(
        winRc.top, extRc.top, clientOrigin.y, capBtnRc.bottom, capBtnH);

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
    SetInSizeMoveLocked(st, false);
    st.snapBarEngaged = false;
    st.hasDragCursorY = false;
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

uint64_t EnsureCustomCaptionFontFace(HDC memDC, const std::wstring& faceName, int reqWeight, bool isToolWindow) {
    if (faceName.empty() || !memDC) return 0;
    const int normReqWeight = (reqWeight >= 100 && reqWeight <= 1000) ? reqWeight : FW_NORMAL;
    const std::wstring cacheKey = faceName + L"#" + std::to_wstring(normReqWeight);
    {
        std::lock_guard<std::mutex> lock(g_themeMutex);
        auto it = g_customCaptionFaceCache.find(cacheKey);
        if (it != g_customCaptionFaceCache.end() && it->second.faceKey != 0 && GetGlobalEngine().HasFace(it->second.faceKey)) {
            g_lastLoadedCaptionFace   = it->second.actualFace;
            g_lastLoadedCaptionWeight = it->second.effWeight;
            return it->second.faceKey;
        }
    }

    LOGFONTW lf{};
    lf.lfHeight  = -16;
    lf.lfWeight  = normReqWeight;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = CLEARTYPE_QUALITY;
    wcsncpy_s(lf.lfFaceName, faceName.c_str(), _TRUNCATE);
    (void)isToolWindow;

    // Hold ReentrancyGuard across ALL GDI calls so Hook_CreateFontIndirectW NEVER double-substitutes
    // a Tier-1/Tier-2 Caption font (e.g. WinUI Caption "Noto Sans KR Medium") into a Tier-3 Common Style
    // font (e.g. SansSerif "NanumSquare Bold"), and Hook_GetFontData returns the clean native SFNT!
    uint64_t resolvedKey = 0;
    std::wstring actualFace;
    int resolvedWeight = normReqWeight;
    {
        ReentrancyGuard gdiGuard;
        HFONT hf = CreateFontIndirectW(&lf);
        if (!hf) return 0;
        HGDIOBJ oldF = SelectObject(memDC, hf);

        wchar_t actualBuf[LF_FACESIZE]{};
        if (GetTextFaceW(memDC, _countof(actualBuf), actualBuf) > 0) {
            actualFace.assign(actualBuf);
        }

        TEXTMETRICW tm{};
        const bool haveTm = (GetTextMetricsW(memDC, &tm) != FALSE);
        const int effWeight = (haveTm && tm.tmWeight >= 100 && tm.tmWeight <= 1000) ? tm.tmWeight : normReqWeight;
        resolvedWeight = effWeight;
        const bool wantBold = (effWeight >= FW_SEMIBOLD);

        // Try TTC collection tag ('ttcf') first so TrueType Collections load cleanly, else whole SFNT (0).
        constexpr DWORD kTagTtcf = 0x66637474u;
        DWORD tableTag = kTagTtcf;
        DWORD byteCount = GetFontData(memDC, tableTag, 0, nullptr, 0);
        if (byteCount == GDI_ERROR || byteCount == 0 || byteCount > 64u * 1024u * 1024u) {
            tableTag = 0;
            byteCount = GetFontData(memDC, 0, 0, nullptr, 0);
        }
        if (byteCount != GDI_ERROR && byteCount >= 128u && byteCount <= 64u * 1024u * 1024u) {
            std::vector<uint8_t> bytes(byteCount);
            if (GetFontData(memDC, tableTag, 0, bytes.data(), byteCount) == byteCount) {
                uint8_t head54[54]{};
                bool hasHead = (GetFontData(memDC, 0x64616568u /*'head'*/, 0, head54, sizeof(head54)) == sizeof(head54));
                const uint64_t salt = 0xCA971055ULL ^ (static_cast<uint64_t>(effWeight) * 0x9E3779B97F4A7C15ULL);
                uint64_t key = ComputeFontKeyHash(cacheKey.c_str(), cacheKey.size() * sizeof(wchar_t), salt);
                if (GetGlobalEngine().RegisterOrGetFaceFromMemory(
                        key, bytes.data(), bytes.size(), (tableTag == kTagTtcf) ? -1 : 0,
                        faceName.c_str(), wantBold, false, hasHead ? head54 : nullptr)) {
                    // Apply Variable Font axes (wdth/wght/opsz — e.g. "Noto Sans KR Medium", "Bahnschrift Condensed")
                    const std::wstring& varHint = !faceName.empty() ? faceName : actualFace;
                    GetGlobalEngine().ApplyVariableFontAxesForGdi(key, varHint.c_str(), effWeight, 16.0f);
                    resolvedKey = key;
                }
            }
        }

        SelectObject(memDC, oldF);
        DeleteObject(hf);
    }

    if (resolvedKey != 0) {
        std::lock_guard<std::mutex> lock(g_themeMutex);
        CachedCustomCaptionFace cached{};
        cached.faceKey    = resolvedKey;
        cached.actualFace = actualFace.empty() ? faceName : actualFace;
        cached.effWeight  = resolvedWeight;
        g_lastLoadedCaptionFace   = cached.actualFace;
        g_lastLoadedCaptionWeight = cached.effWeight;
        g_customCaptionFaceCache[cacheKey] = std::move(cached);
    }
    return resolvedKey;
}

CachedCaptionFontMetrics GetNativeCaptionFontMetrics(UINT dpi, HDC memDC, bool isToolWindow, const std::wstring& overrideFace, int overrideSizePt = 0) {
    const std::wstring cacheKey = std::to_wstring(dpi) + (isToolWindow ? L"|S|" : L"|N|") +
                                  std::to_wstring(overrideSizePt) + L"|" + overrideFace;
    {
        std::lock_guard<std::mutex> lock(g_themeMutex);
        auto it = g_captionMetricsCache.find(cacheKey);
        if (it != g_captionMetricsCache.end()) {
            return it->second;
        }
    }

    CachedCaptionFontMetrics out{};
    out.ppem      = std::clamp(static_cast<float>(MulDiv(12, static_cast<int>(dpi), 96)), 10.0f, 128.0f);
    out.tmAscent  = static_cast<int>(std::lround(out.ppem * 1.10f));
    out.tmDescent = static_cast<int>(std::lround(out.ppem * 0.28f));
    out.tmHeight  = out.tmAscent + out.tmDescent;
    out.reqWeight = FW_NORMAL;
    out.tmWeight  = FW_NORMAL;

    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    bool haveNcm = false;
    {
        ReentrancyGuard spiGuard;
        if (g_pSystemParametersInfoForDpi) {
            haveNcm = (g_pSystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, dpi) != FALSE);
        }
        if (!haveNcm) {
            if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0) != FALSE) {
                ncm.lfCaptionFont.lfHeight   = -MulDiv(12, static_cast<int>(dpi), 96);
                ncm.lfSmCaptionFont.lfHeight = -MulDiv(12, static_cast<int>(dpi), 96);
                haveNcm = true;
            }
        }
    }

    if (haveNcm && memDC) {
        LOGFONTW capLf = isToolWindow ? ncm.lfSmCaptionFont : ncm.lfCaptionFont;
        capLf.lfWidth = 0;
        if (!overrideFace.empty() && overrideFace.size() < LF_FACESIZE) {
            wcsncpy_s(capLf.lfFaceName, overrideFace.c_str(), _TRUNCATE);
            capLf.lfCharSet = DEFAULT_CHARSET;
        }
        if (overrideSizePt > 0) {
            capLf.lfHeight = -MulDiv(overrideSizePt, static_cast<int>(dpi), 72);
        }
        if (capLf.lfHeight != 0) {
            out.ppem = std::clamp(static_cast<float>(std::abs(capLf.lfHeight)), 10.0f, 128.0f);
        }
        if (capLf.lfWeight >= 100 && capLf.lfWeight <= 1000) {
            out.reqWeight = capLf.lfWeight;
            out.tmWeight  = capLf.lfWeight;
        }
        // Hold ReentrancyGuard so Hook_CreateFontIndirectW NEVER double-substitutes caption metrics!
        ReentrancyGuard gdiGuard;
        HFONT hf = CreateFontIndirectW(&capLf);
        if (hf) {
            HGDIOBJ oldF = SelectObject(memDC, hf);
            TEXTMETRICW tm{};
            if (GetTextMetricsW(memDC, &tm) && tm.tmHeight > 0 && tm.tmAscent > 0) {
                out.tmHeight  = tm.tmHeight;
                out.tmAscent  = tm.tmAscent;
                out.tmDescent = tm.tmDescent;
                // Positive LOGFONT.lfHeight specifies cell height (including internal leading),
                // whereas FreeType ppem expects character em height (tmHeight - tmInternalLeading).
                if (capLf.lfHeight > 0 && tm.tmHeight > tm.tmInternalLeading) {
                    out.ppem = std::clamp(static_cast<float>(tm.tmHeight - tm.tmInternalLeading), 10.0f, 128.0f);
                }
                if (tm.tmWeight >= 100 && tm.tmWeight <= 1000) {
                    out.tmWeight = tm.tmWeight;
                }
            }
            SelectObject(memDC, oldF);
            DeleteObject(hf);
        }
    }

    {
        std::lock_guard<std::mutex> lock(g_themeMutex);
        g_captionMetricsCache[cacheKey] = out;
    }
    return out;
}

bool RenderOverlayBitmap(HWND overlayHwnd, const RECT& rc, UINT dpi, const std::wstring& title, COLORREF fgColor, bool isToolWindow, BYTE ownerAlpha) {
    const int availW = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (availW <= 0 || h <= 0 || availW > 16384 || h > 384) return false;

    // On 6K/8K maximized windows (availW = 5700..7600px), size the layered DIB tightly to the
    // generous upper bound of the title text width (never clipping, up to availW / 16384px) so
    // UpdateLayeredWindow succeeds cleanly with minimal memory & 0% visual clipping.
    const int effDpi = (dpi >= 96u && dpi <= 576u) ? static_cast<int>(dpi) : 96;
    const int maxTextUpperW = std::clamp<int>(
        static_cast<int>(title.size()) * MulDiv(32, effDpi, 96) + MulDiv(96, effDpi, 96),
        MulDiv(256, effDpi, 96),
        16384);
    const int w = std::max(1, std::min(availW, maxTextUpperW));

    HDC screenDC = GetDC(nullptr);
    HDC memDC = CreateCompatibleDC(screenDC);
    if (!memDC) {
        if (screenDC) ReleaseDC(nullptr, screenDC);
        return false;
    }

    // Resolve per-component Windows UI Titlebar font (Caption / SmallCaption) honoring the 3-tier priority chain:
    //   1. Custom Font Group Rules > 2. Windows UI System Font Replacement > 3. Common Style
    std::wstring subCaptionFace;
    int subCaptionSizePt = 0;
    RuntimeFontSubPolicy captionSubPolicy{};
    {
        ReentrancyGuard subGuard;
        auto& hookSt = GetHookState();
        const LONG gen = hookSt.GetCurrentGeneration();
        {
            std::lock_guard<std::mutex> lock(g_themeMutex);
            if (g_lastCaptionCacheGen != gen) {
                g_lastCaptionCacheGen = gen;
                g_captionMetricsCache.clear();
                g_customCaptionFaceCache.clear();
            }
        }
        if (HasActiveRuntimeWinUiFontSubstitution(gen)) {
            const WinUiFontComponent comp = isToolWindow
                ? WinUiFontComponent::SmallCaption
                : WinUiFontComponent::Caption;
            subCaptionSizePt = ResolveRuntimeWinUiComponentFontSizePt(comp, gen);
            std::wstring nativeFonts[kWinUiFontComponentCount];
            QueryNativeWinUiComponentFonts(nativeFonts);
            const std::wstring& nativeFace = nativeFonts[static_cast<size_t>(comp)];
            if (ResolveRuntimeWinUiComponentFontWithPolicy(comp, nativeFace.c_str(), gen, captionSubPolicy) &&
                !captionSubPolicy.targetFont.empty()) {
                subCaptionFace = captionSubPolicy.targetFont;
            } else if (ResolveRuntimeWinUiComponentFont(comp, nativeFace.c_str(), gen, subCaptionFace) &&
                       !subCaptionFace.empty()) {
                if (!LookupRuntimeFontSubPolicyForBaseFamily(nativeFace.c_str(), gen, captionSubPolicy)) {
                    LookupRuntimeFontSubPolicyForBaseFamily(subCaptionFace.c_str(), gen, captionSubPolicy);
                }
            } else {
                LookupRuntimeFontSubPolicyForBaseFamily(nativeFace.c_str(), gen, captionSubPolicy);
            }
        }
    }

    CachedCaptionFontMetrics capMet = GetNativeCaptionFontMetrics(static_cast<UINT>(effDpi), memDC, isToolWindow, subCaptionFace, subCaptionSizePt);

    uint64_t faceKey = 0;
    if (!subCaptionFace.empty()) {
        faceKey = EnsureCustomCaptionFontFace(memDC, subCaptionFace, capMet.reqWeight, isToolWindow);
    }
    if (faceKey == 0) {
        if (!subCaptionFace.empty()) {
            subCaptionFace.clear();
            capMet = GetNativeCaptionFontMetrics(static_cast<UINT>(effDpi), memDC, isToolWindow, subCaptionFace, subCaptionSizePt);
        }
        faceKey = EnsureCaptionFontFace();
    }
    if (faceKey == 0) {
        DeleteDC(memDC);
        if (screenDC) ReleaseDC(nullptr, screenDC);
        return false;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = w;
    bmi.bmiHeader.biHeight      = -h;
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    bool updated = false;
    uint8_t* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(memDC, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits), nullptr, 0);
    if (bmp && bits) {
        HGDIOBJ oldBmp = SelectObject(memDC, bmp);
        std::memset(bits, 0, static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);

        auto& engine = GetGlobalEngine();
        GetHookState().SyncEngineConfig();

        const float ppem = capMet.ppem;
        // Match Windows 11 native DWM DrawThemeTextEx(DT_VCENTER) vertical centering to 0px across ALL DPIs:
        //   top = (h - tmHeight) / 2, baselineY = top + tmAscent
        //   (96 DPI: Normal 31 -> 8+12=20, Max 23 -> 4+12=16;
        //   168 DPI: Normal 52 -> 11+24=35, Max 40 -> 5+24=29)
        const float baselineY = static_cast<float>(((h - capMet.tmHeight) / 2) + capMet.tmAscent);

        {
            ReentrancyGuard renderGuard;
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
                w * 4,
                captionSubPolicy.hasPolicy ? &captionSubPolicy : nullptr);
        }

        POINT ptSrc{ 0, 0 };
        POINT ptDst{ rc.left, rc.top };
        SIZE  szWnd{ w, h };
        BLENDFUNCTION bf{};
        bf.BlendOp             = AC_SRC_OVER;
        bf.BlendFlags          = 0;
        bf.SourceConstantAlpha = ownerAlpha;
        bf.AlphaFormat         = AC_SRC_ALPHA;

        updated = (UpdateLayeredWindow(overlayHwnd, screenDC, &ptDst, &szWnd, memDC, &ptSrc, 0, &bf, ULW_ALPHA) != FALSE);

        SelectObject(memDC, oldBmp);
        DeleteObject(bmp);
    }

    DeleteDC(memDC);
    if (screenDC) ReleaseDC(nullptr, screenDC);
    return updated;
}

void UpdateTitlebarForWindow(HWND hwnd, UINT triggerMsg, WPARAM wParam) {
    if (!hwnd || !IsWindow(hwnd)) return;
    ScopedOverlayDpiContext dpiScope(hwnd);

    LONG style = GetWindowLongW(hwnd, GWL_STYLE);
    if ((style & WS_CHILD) != 0 || (style & WS_CAPTION) != WS_CAPTION) {
        return;
    }
    const LONG exStyle = GetWindowLongW(hwnd, GWL_EXSTYLE);
    BYTE ownerAlpha = 255u;
    if (IsUnsupportedLayeredWindow(hwnd, exStyle, &ownerAlpha)) {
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
        // Preserve inSizeMove across WM_DPICHANGED so dragging a window from a 2K monitor to a 4K
        // monitor keeps synchronous 1:1 tracking active after the 1-frame QuickFrame settle!
        EnterNativeHandoff(hwnd, /*keepInSizeMove=*/(triggerMsg == WM_DPICHANGED), HandoffSettleMode::QuickFrame);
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

    const uint32_t cfgGen = static_cast<uint32_t>(state.GetCurrentGeneration());

    RECT ownerWinRc{};
    GetWindowRect(hwnd, &ownerWinRc);
    const int winW = ownerWinRc.right - ownerWinRc.left;
    const int winH = ownerWinRc.bottom - ownerWinRc.top;
    const bool isZoomed = (IsZoomed(hwnd) != FALSE);
    const UINT effLiveDpi = ResolveWindowPhysicalMonitorDpi(hwnd);

    // Pure-move interactive drag fast path:
    // During a normal 1:1 drag (size, zoom, DPI, and config generation unchanged), NEVER query
    // asynchronous DWMWA_EXTENDED_FRAME_BOUNDS or risk ComputeCaptionTextRect lag/oscillation/detach!
    if (triggerMsg == WM_WINDOWPOSCHANGED || triggerMsg == WM_MOVE || triggerMsg == WM_NCPAINT) {
        HWND fastOverlay = nullptr;
        int  fastNewX = 0, fastNewY = 0;
        bool needFastPos = false;
        bool hitFastPath = false;
        {
            std::lock_guard<std::mutex> lock(g_overlayMutex);
            auto it = g_overlays.find(hwnd);
            if (it != g_overlays.end()) {
                auto& st = it->second;
                const int prevW = st.lastWinRc.right - st.lastWinRc.left;
                const int prevH = st.lastWinRc.bottom - st.lastWinRc.top;
                if (st.inSizeMove && st.visible && st.captionHidden &&
                    !st.inHandoff && !st.snapBarEngaged && st.hasBaselineGeom &&
                    st.overlayHwnd && IsWindow(st.overlayHwnd) &&
                    winW == prevW && winH == prevH &&
                    isZoomed == st.lastZoomed &&
                    effLiveDpi == st.lastDpi &&
                    cfgGen == st.lastConfigGen)
                {
                    hitFastPath = true;
                    fastOverlay = st.overlayHwnd;
                    fastNewX    = ownerWinRc.left + st.relOffsetX;
                    fastNewY    = ownerWinRc.top  + st.relOffsetY;
                    st.lastWinRc = ownerWinRc;
                    if (st.lastX != fastNewX || st.lastY != fastNewY) {
                        st.lastX = fastNewX;
                        st.lastY = fastNewY;
                        needFastPos = true;
                    }
                }
            }
        }
        if (hitFastPath) {
            if (!EvaluateDragSnapBarState(hwnd, true, ownerWinRc.top, /*allowInlineReveal=*/false) && needFastPos) {
                SetWindowPos(fastOverlay, nullptr, fastNewX, fastNewY, 0, 0,
                             SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSENDCHANGING);
            }
            return;
        }
    }

    RECT capRc{};
    UINT dpi = 96;
    if (!ComputeCaptionTextRect(hwnd, capRc, dpi)) {
        // Never destroy the overlay or unhook drag tracking on a transient DWM geometry failure mid-drag!
        bool keepDuringDrag = false;
        {
            std::lock_guard<std::mutex> lock(g_overlayMutex);
            auto it = g_overlays.find(hwnd);
            if (it != g_overlays.end() && it->second.inSizeMove) {
                keepDuringDrag = true;
            }
        }
        if (!keepDuringDrag) {
            DetachWindowAndCleanup(hwnd);
        }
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
    const ULONGLONG nowTick = GetTickCount64();

    const bool ownerTopmost = ((GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0);

    // Evaluate Snap Bar once cleanly before acquiring g_overlayMutex (avoids duplicate cursorDy mutation).
    bool inDragTracked = false;
    bool needRefreshDragAnchor = false;
    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        auto it = g_overlays.find(hwnd);
        if (it != g_overlays.end() && it->second.inSizeMove) {
            inDragTracked = true;
            if (it->second.dragMonPhysDpi != dpi || triggerMsg == kMsgOverlayReveal) {
                needRefreshDragAnchor = true;
            }
        }
    }
    RECT freshDragLogRc{};
    UINT freshDragWinLogDpi = 96u;
    if (needRefreshDragAnchor) {
        ScopedWindowDpiContext winScope(hwnd);
        GetWindowRect(hwnd, &freshDragLogRc);
        freshDragWinLogDpi = g_pGetDpiForWindow ? g_pGetDpiForWindow(hwnd) : 96u;
        if (freshDragWinLogDpi == 0u) freshDragWinLogDpi = 96u;
    }
    if (inDragTracked && triggerMsg != kMsgOverlayReveal &&
        EvaluateDragSnapBarState(hwnd, true, ownerWinRc.top, /*allowInlineReveal=*/false))
    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        auto it = g_overlays.find(hwnd);
        if (it != g_overlays.end()) {
            it->second.lastWinRc  = ownerWinRc;
            it->second.lastZoomed = isZoomed;
        }
        return;
    }

    HWND overlayHwnd = nullptr;
    DWORD ensureHookTid = 0;
    bool needRender = false;
    bool needMoveOnly = false;
    bool needShow = false;
    bool needHideNativeCaption = false;
    bool needSyncTopmost = false;
    bool triggerHandoff = false;
    bool triggerHandoffResetTimer = false;
    bool triggerSnapBarHandoff = false;

    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        auto& st = g_overlays[hwnd];

        // Ensure overlayHwnd always runs in PER_MONITOR_AWARE_V2 (physical screen pixels) so even
        // DPI-Unaware / mixed-DPI System-Aware windows render at crisp native monitor DPI without blur!
        if (st.overlayHwnd && IsWindow(st.overlayHwnd) &&
            g_pGetWindowDpiAwarenessContext && g_pAreDpiAwarenessContextsEqual)
        {
            DPI_AWARENESS_CONTEXT targetCtx = ResolveOverlayTargetDpiContext(hwnd);
            DPI_AWARENESS_CONTEXT ovCtx     = g_pGetWindowDpiAwarenessContext(st.overlayHwnd);
            if (targetCtx && ovCtx && !g_pAreDpiAwarenessContextsEqual(targetCtx, ovCtx)) {
                KillTimer(st.overlayHwnd, kSettleTimerId);
                KillTimer(st.overlayHwnd, kWatchdogTimerId);
                DestroyWindow(st.overlayHwnd);
                st.overlayHwnd = nullptr;
                st.visible = false;
            }
        }

        if (!st.overlayHwnd || !IsWindow(st.overlayHwnd)) {
            if (!EnsureOverlayClassRegistered()) {
                g_overlays.erase(hwnd);
                g_activeOverlayCount.store(g_overlays.size(), std::memory_order_release);
                return;
            }
            const DWORD ovExStyle =
                WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW |
                (ownerTopmost ? WS_EX_TOPMOST : 0u);
            st.overlayHwnd = CreateWindowExW(
                ovExStyle,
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
                if (IsWindows11OrNewer()) {
                    DWORD corner = kDwmWcpDoNotRound;
                    g_pDwmSetWindowAttribute(st.overlayHwnd, kDwmwaWindowCornerPreference, &corner, sizeof(corner));
                }
            }
            st.visible = false;
            needRender = true;
            needShow = true;
        } else if (st.ownerTid == 0) {
            st.ownerTid = GetCurrentThreadId();
            ensureHookTid = st.ownerTid;
        }

        if (st.inSizeMove && st.snapBarEngaged) {
            st.lastWinRc  = ownerWinRc;
            st.lastZoomed = isZoomed;
            triggerSnapBarHandoff = true;
            overlayHwnd = nullptr;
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
                triggerHandoffResetTimer = isZoomOrRestore;
                overlayHwnd = nullptr;
            } else if (triggerMsg != kMsgOverlayReveal &&
                       st.settleUntilTick != 0 && nowTick < st.settleUntilTick) {
                // Active animation/display settle deadline has not yet elapsed -> stay in native DWM
                st.settleCheckRc = ownerWinRc;
                overlayHwnd = nullptr;
            } else {
                st.inHandoff       = false;
                st.settleUntilTick = 0;

                // During an active border resize, avoid unnecessary DIB/FreeType re-rasterization
                // when only width increased and the previous width already comfortably held the title;
                // final exact width is always synced on WM_EXITSIZEMOVE!
                const bool widthChanged = (st.lastW != w);
                const bool skipGrowRerender =
                    st.inSizeMove && triggerMsg != WM_EXITSIZEMOVE &&
                    w > st.lastW && st.lastW > 0 &&
                    st.lastW >= static_cast<int>(title.size()) * MulDiv(14, static_cast<int>(dpi), 96) + MulDiv(24, static_cast<int>(dpi), 96);

                const bool contentChanged =
                    needRender ||
                    triggerMsg == kMsgOverlayReveal ||
                    triggerMsg == WM_THEMECHANGED ||
                    triggerMsg == WM_SETTINGCHANGE ||
                    triggerMsg == WM_STYLECHANGED ||
                    triggerMsg == WM_SETICON ||
                    (widthChanged && !skipGrowRerender) ||
                    st.lastH != h ||
                    st.lastDpi != dpi ||
                    st.lastFgColor != fgColor ||
                    st.lastOwnerAlpha != ownerAlpha ||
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
                if (needRender) {
                    st.lastW     = w;
                    st.lastH     = h;
                }
                st.relOffsetX    = capRc.left - ownerWinRc.left;
                st.relOffsetY    = capRc.top  - ownerWinRc.top;
                st.lastDpi       = dpi;
                if (st.inSizeMove && needRefreshDragAnchor) {
                    st.dragAnchorLogX     = freshDragLogRc.left;
                    st.dragAnchorLogY     = freshDragLogRc.top;
                    st.dragAnchorLogW     = freshDragLogRc.right - freshDragLogRc.left;
                    st.dragAnchorLogH     = freshDragLogRc.bottom - freshDragLogRc.top;
                    st.dragAnchorPhysX    = ownerWinRc.left;
                    st.dragAnchorPhysY    = ownerWinRc.top;
                    st.dragWinLogDpi      = freshDragWinLogDpi;
                    st.dragMonPhysDpi     = dpi;
                    st.dragScaleLogToPhys = (freshDragWinLogDpi != dpi) ||
                        (std::abs((ownerWinRc.right - ownerWinRc.left) - st.dragAnchorLogW) > 4);
                }
                st.lastFgColor   = fgColor;
                st.lastOwnerAlpha = ownerAlpha;
                st.lastConfigGen = cfgGen;
                st.lastTitle     = title;
                overlayHwnd      = st.overlayHwnd;
                if (overlayHwnd && !IsOverlayZOrderAlignedWithOwner(hwnd, overlayHwnd)) {
                    needSyncTopmost = true;
                }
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
        EnterNativeHandoff(hwnd, /*keepInSizeMove=*/false, HandoffSettleMode::MinMaxAnimation, false, triggerHandoffResetTimer);
        return;
    }

    if (!overlayHwnd) {
        return;
    }

    if (needRender) {
        const bool isToolWindow = ((exStyle & WS_EX_TOOLWINDOW) != 0);
        if (!RenderOverlayBitmap(overlayHwnd, capRc, dpi, title, fgColor, isToolWindow, ownerAlpha)) {
            // Never hide the native DWM caption if layered surface rendering failed!
            {
                std::lock_guard<std::mutex> lock(g_overlayMutex);
                auto it = g_overlays.find(hwnd);
                if (it != g_overlays.end()) {
                    it->second.visible       = false;
                    it->second.captionHidden = false;
                }
            }
            SetNativeCaptionHidden(hwnd, false);
            HideOverlayWindowNow(overlayHwnd);
            return;
        }
    } else if (needMoveOnly) {
        SetWindowPos(overlayHwnd, nullptr, capRc.left, capRc.top, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSENDCHANGING);
    }

    // Atomically anchor overlayHwnd strictly immediately above hwnd (below every window that covers
    // hwnd!) AND reveal it via SetWindowPos(SWP_SHOWWINDOW) instead of ShowWindow(SW_SHOWNOACTIVATE),
    // which would pop a background window's overlay to HWND_TOP right on top of foreground apps!
    if (needShow || needSyncTopmost) {
        SyncOverlayZOrderImmediatelyAboveOwner(hwnd, overlayHwnd, needShow);
        if (needShow) {
            SetTimer(overlayHwnd, kWatchdogTimerId, kWatchdogIntervalMs, nullptr);
        }
    }

    if (needHideNativeCaption) {
        SetNativeCaptionHidden(hwnd, true);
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
        case WM_SETICON:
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
        EnterNativeHandoff(hwnd, /*keepInSizeMove=*/(msg == WM_DPICHANGED), HandoffSettleMode::QuickFrame);
        return;
    }
    if (msg != WM_NCPAINT && msg != WM_NCACTIVATE && msg != WM_SETTEXT && msg != WM_THEMECHANGED) return;
    if (!g_pSetWindowThemeAttribute || !GetHookState().IsTitlebarOverlayActive()) return;

    bool shouldReassertHidden = false;
    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        auto it = g_overlays.find(hwnd);
        if (it != g_overlays.end() && it->second.captionHidden && !it->second.inHandoff && !it->second.snapBarEngaged &&
            (msg != WM_NCPAINT || !it->second.inSizeMove)) {
            shouldReassertHidden = true;
        }
    }
    if (shouldReassertHidden) {
        TitlebarGuard guard;
        SetNativeCaptionHidden(hwnd, true);
    }
}

LRESULT WINAPI Hook_DefWindowProcW(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (IsHookProcessTerminating()) return g_origDefWindowProcW(hwnd, msg, wParam, lParam);
    if (HandleTsfSubwordQueryMessage(msg, wParam)) {
        return 1;
    }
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
    if (IsHookProcessTerminating()) return g_origDefWindowProcA(hwnd, msg, wParam, lParam);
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
    if (IsHookProcessTerminating()) return g_origDefDlgProcW(hwnd, msg, wParam, lParam);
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

LRESULT WINAPI Hook_DefDlgProcA(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (IsHookProcessTerminating()) return g_origDefDlgProcA(hwnd, msg, wParam, lParam);
    const bool tracked = IsTrackedTitlebarMessage(msg) && GetTitlebarReentrancyDepth() == 0 && !ReentrancyGuard::IsInsideHook();
    if (tracked) {
        LastErrorGuard preErr;
        PreHandleDefProcTransition(hwnd, msg, wParam);
    }
    LRESULT res = g_origDefDlgProcA(hwnd, msg, wParam, lParam);
    if (tracked && msg != WM_SYSCOMMAND && msg != WM_ENTERSIZEMOVE) {
        LastErrorGuard postErr;
        if (msg == WM_EXITSIZEMOVE) {
            HandleExitSizeMove(hwnd);
        } else {
            DWORD ex = 0;
            SafeUpdateTitlebar(hwnd, msg, wParam, &ex);
            if (ex != 0) GetHookState().RecordFaultAndTripBreaker(L"Titlebar::DefDlgProcA", ex);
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
    if (!isSameThread && !IsWindowOwnedByCurrentThread(hwnd, curTid)) {
        // Console hosts (conhost.exe) may call SetWindowTextW from the console IO server thread
        // before the GUI window thread has attached an overlay: nudge the GUI thread to repaint!
        if (msg == WM_SETTEXT && IsConsoleWindowClassHwnd(hwnd) && IsWindowVisible(hwnd)) {
            RedrawWindow(hwnd, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE);
        }
        return;
    }
    DWORD ex = 0;
    SafeUpdateTitlebar(hwnd, msg, wParam, &ex);
    if (ex != 0) GetHookState().RecordFaultAndTripBreaker(site, ex);
}

BOOL WINAPI Hook_ShowWindow(HWND hwnd, int nCmdShow) {
    if (IsHookProcessTerminating()) return g_origShowWindow(hwnd, nCmdShow);
    const bool track = (GetTitlebarReentrancyDepth() == 0 && !ReentrancyGuard::IsInsideHook());
    if (track && hwnd && IsWindow(hwnd)) {
        LastErrorGuard preErr;
        bool sameThread = IsWindowOwnedByCurrentThread(hwnd, GetCurrentThreadId());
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
    if (IsHookProcessTerminating()) return g_origSetWindowTextW(hwnd, lpString);
    BOOL res = g_origSetWindowTextW(hwnd, lpString);
    if (res && GetTitlebarReentrancyDepth() == 0 && !ReentrancyGuard::IsInsideHook()) {
        LastErrorGuard postErr;
        UpdateOrDispatchFromExternalApi(hwnd, WM_SETTEXT, 0, L"Titlebar::SetWindowTextW");
    }
    return res;
}

BOOL WINAPI Hook_SetWindowTextA(HWND hwnd, LPCSTR lpString) {
    if (IsHookProcessTerminating()) return g_origSetWindowTextA(hwnd, lpString);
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
    ok |= hookOne("DefDlgProcA",    reinterpret_cast<void*>(&Hook_DefDlgProcA),    reinterpret_cast<void**>(&g_origDefDlgProcA),    g_targetDefDlgProcA);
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

bool GetLastLoadedCaptionFaceForTest(wchar_t* outFace, size_t cap, int* outWeight) noexcept {
    std::lock_guard<std::mutex> lock(g_themeMutex);
    if (outWeight) *outWeight = g_lastLoadedCaptionWeight;
    if (outFace && cap > 0) {
        wcsncpy_s(outFace, cap, g_lastLoadedCaptionFace.c_str(), _TRUNCATE);
    }
    return !g_lastLoadedCaptionFace.empty();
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
    rem(g_targetDefDlgProcA);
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

    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        for (auto& kv : g_overlays) {
            DetachOverlayLocked(kv.first, kv.second);
        }
        g_overlays.clear();
        g_activeOverlayCount.store(0, std::memory_order_release);
    }
    if (g_overlayClassRegistered.exchange(false, std::memory_order_acq_rel)) {
        UnregisterClassW(kOverlayClassName, GetModuleHandleW(nullptr));
    }
}

} // namespace saeot::hook
