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

constexpr wchar_t kOverlayClassName[] = L"SaeotTitlebarEmojiOverlay_v1";
constexpr UINT_PTR kRevealTimerId     = 0x5A301u;
constexpr UINT_PTR kFadeTimerId       = 0x5A302u;
constexpr UINT     kMsgOverlayReveal  = WM_APP + 0x5A1;
constexpr UINT     kMsgOverlaySync    = WM_APP + 0x5A2;
constexpr ULONGLONG kDwmAnimSuppressMs = 260ULL;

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

using FnSetWindowThemeAttribute = HRESULT(WINAPI*)(HWND, int, LPCVOID, DWORD);
using FnDwmGetWindowAttribute   = HRESULT(WINAPI*)(HWND, DWORD, PVOID, DWORD);
using FnDwmSetWindowAttribute   = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
using FnDwmGetColorizationColor = HRESULT(WINAPI*)(DWORD*, BOOL*);
using FnGetDpiForWindow              = UINT(WINAPI*)(HWND);
using FnGetDpiForMonitor             = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
using FnPhysicalToLogicalPointPMDpi  = BOOL(WINAPI*)(HWND, LPPOINT);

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

std::atomic<bool> g_overlayClassRegistered{false};
std::atomic<uint64_t> g_captionFaceKey{0};

// Cached DWM accent theme settings (refreshed only on WM_THEMECHANGED / WM_SETTINGCHANGE)
struct CachedDwmTheme {
    bool  loaded = false;
    bool  colorPrevalence = false;
    bool  hasInactiveAccent = false;
    bool  appsLightTheme  = true;
    DWORD accentAbgr      = 0xFF0078D4u;
    DWORD accentInactiveAbgr = 0xFF0078D4u;
};
std::mutex     g_themeMutex;
CachedDwmTheme g_dwmTheme;

struct TitlebarOverlayState {
    HWND         overlayHwnd           = nullptr;
    DWORD        ownerTid              = 0;
    bool         captionHidden         = false;
    bool         visible               = false;
    bool         isActive              = true;
    bool         inSizeMove            = false;
    bool         hasBaselineGeom       = false;
    bool         lastZoomed            = false;
    bool         wasIconic             = false;
    int          lastX                 = 0;
    int          lastY                 = 0;
    int          lastW                 = 0;
    int          lastH                 = 0;
    int          lastWinW              = 0;
    int          lastWinH              = 0;
    UINT         lastDpi               = 96;
    COLORREF     lastFgColor           = 0;
    uint32_t     lastConfigGen         = 0;
    ULONGLONG    animSuppressUntilTick = 0;
    int          fadeStep              = 0;
    std::wstring lastTitle;
};

std::mutex g_overlayMutex;
std::unordered_map<HWND, TitlebarOverlayState> g_overlays;
std::unordered_map<DWORD, HHOOK> g_threadCwpRetHooks;
std::atomic<size_t> g_activeOverlayCount{0};

struct TitlebarGuard {
    TitlebarGuard() noexcept { AdjustTitlebarReentrancyDepth(+1); }
    ~TitlebarGuard() noexcept { AdjustTitlebarReentrancyDepth(-1); }
};

bool AreWindowAnimationsEnabled() noexcept {
    ANIMATIONINFO ai{};
    ai.cbSize = sizeof(ai);
    if (SystemParametersInfoW(SPI_GETANIMATION, sizeof(ai), &ai, 0)) {
        return ai.iMinAnimate != 0;
    }
    return true;
}

void SafeUpdateTitlebar(HWND hwnd, UINT msg, WPARAM wParam, DWORD* outExCode);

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
        case WM_ENTERSIZEMOVE:
        case WM_EXITSIZEMOVE:
            return true;
        default:
            return false;
    }
}

bool IsOverlayTrackedWindow(HWND hwnd) noexcept {
    if (!hwnd || g_activeOverlayCount.load(std::memory_order_acquire) == 0) {
        return false;
    }
    std::lock_guard<std::mutex> lock(g_overlayMutex);
    return g_overlays.find(hwnd) != g_overlays.end();
}

// Per-thread WH_CALLWNDPROCRET hook installed lazily ONLY on UI threads that own an active
// titlebar overlay. Catches WM_WINDOWPOSCHANGED / WM_ENTERSIZEMOVE / WM_EXITSIZEMOVE / WM_DESTROY
// AFTER custom WndProcs (e.g. conhost.exe ConsoleWindowProc::_HandleWindowPosChanged) handle
// them and return 0 without forwarding to DefWindowProcW!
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
                DWORD ex = 0;
                SafeUpdateTitlebar(cw->hwnd, cw->message, cw->wParam, &ex);
                if (ex != 0) GetHookState().RecordFaultAndTripBreaker(L"Titlebar::CallWndRet", ex);
            }
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

void EnsureThreadCallWndRetHookInstalled(DWORD tid) {
    if (tid == 0) return;
    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        if (g_threadCwpRetHooks.find(tid) != g_threadCwpRetHooks.end()) {
            return;
        }
    }
    HHOOK hHook = SetWindowsHookExW(WH_CALLWNDPROCRET, TitlebarCallWndRetProc, nullptr, tid);
    if (!hHook) return;

    bool keep = false;
    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        if (g_threadCwpRetHooks.find(tid) == g_threadCwpRetHooks.end()) {
            g_threadCwpRetHooks[tid] = hHook;
            keep = true;
        }
    }
    if (!keep) {
        UnhookWindowsHookEx(hHook);
    }
}

HHOOK PopUnusedThreadHookLocked(DWORD tid) {
    if (tid == 0) return nullptr;
    for (const auto& kv : g_overlays) {
        if (kv.second.ownerTid == tid) {
            return nullptr;
        }
    }
    auto hit = g_threadCwpRetHooks.find(tid);
    if (hit == g_threadCwpRetHooks.end()) {
        return nullptr;
    }
    HHOOK h = hit->second;
    g_threadCwpRetHooks.erase(hit);
    return h;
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
        if (wParam == kRevealTimerId) {
            KillTimer(hwndOverlay, kRevealTimerId);
            HWND owner = GetWindow(hwndOverlay, GW_OWNER);
            if (owner && IsWindow(owner)) {
                {
                    std::lock_guard<std::mutex> lock(g_overlayMutex);
                    auto it = g_overlays.find(owner);
                    if (it != g_overlays.end()) {
                        it->second.animSuppressUntilTick = 0;
                        it->second.fadeStep = 1;
                    }
                }
                DWORD ex = 0;
                SafeUpdateTitlebar(owner, kMsgOverlayReveal, 0, &ex);
                if (ex != 0) GetHookState().RecordFaultAndTripBreaker(L"Titlebar::OverlayReveal", ex);
            }
            return 0;
        }
        if (wParam == kFadeTimerId) {
            HWND owner = GetWindow(hwndOverlay, GW_OWNER);
            BYTE nextAlpha = 255;
            bool done = true;
            if (owner) {
                std::lock_guard<std::mutex> lock(g_overlayMutex);
                auto it = g_overlays.find(owner);
                if (it != g_overlays.end() && it->second.visible && it->second.overlayHwnd == hwndOverlay) {
                    ++it->second.fadeStep;
                    if (it->second.fadeStep == 2) {
                        nextAlpha = 185;
                        done = false;
                    } else {
                        nextAlpha = 255;
                        it->second.fadeStep = 0;
                        done = true;
                    }
                }
            }
            BLENDFUNCTION bf{};
            bf.BlendOp             = AC_SRC_OVER;
            bf.BlendFlags          = 0;
            bf.SourceConstantAlpha = nextAlpha;
            bf.AlphaFormat         = AC_SRC_ALPHA;
            UpdateLayeredWindow(hwndOverlay, nullptr, nullptr, nullptr, nullptr, nullptr, 0, &bf, ULW_ALPHA);
            if (done) {
                KillTimer(hwndOverlay, kFadeTimerId);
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

    g_dwmTheme.loaded = true;
    g_dwmTheme.colorPrevalence = false;
    g_dwmTheme.hasInactiveAccent = false;
    g_dwmTheme.appsLightTheme  = true;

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
        // Sandboxed / AppContainer fallback: read active DWM colorization directly via dwmapi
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

    // Use Windows 11 system UI caption font (zero-copy file mapped -> 0 private RAM!)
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
        L"SaeotPreviewWindowClass",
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

    DWORD cloaked = 0;
    if (SUCCEEDED(g_pDwmGetWindowAttribute(hwnd, kDwmwaCloaked, &cloaked, sizeof(cloaked))) && cloaked != 0) {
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

    // Handle DPI virtualization & dynamic DPI/resolution changes cleanly in BOTH directions (100%<->150%/200%):
    // DWMWA_EXTENDED_FRAME_BOUNDS returns physical pixels while GetWindowRect/UpdateLayeredWindow
    // use the window's logical coordinate space! PhysicalToLogicalPointForPerMonitorDPI maps
    // physical screen coordinates accurately across multi-monitor mixed-DPI and resolution transitions.
    const int winW = winRc.right - winRc.left;
    const int extW = extRc.right - extRc.left;
    bool convertedViaWin32 = false;
    if (g_pPhysicalToLogicalPointPMDpi) {
        POINT tl{ extRc.left, extRc.top };
        POINT br{ extRc.right, extRc.bottom };
        if (g_pPhysicalToLogicalPointPMDpi(hwnd, &tl) && g_pPhysicalToLogicalPointPMDpi(hwnd, &br)) {
            const int convW = br.x - tl.x;
            if (convW > 0 && winW > 0 && std::abs(convW - winW) <= std::max(32, winW / 6)) {
                // Scale caption button bounds by the exact physical->logical ratio if they differ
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

    // Verify genuine legacy DWM caption: client area MUST begin below the caption bar!
    // Custom-chrome apps (Chrome, VS Code, Explorer, WinUI 3, Terminal) extend client area to top (delta <= 8px).
    POINT clientOrigin{ 0, 0 };
    if (!ClientToScreen(hwnd, &clientOrigin)) return false;
    const int topChromeH = clientOrigin.y - extRc.top;
    const int minExpectedCaptionH = MulDiv(20, static_cast<int>(outDpi), 96);
    if (topChromeH < minExpectedCaptionH) {
        return false;
    }

    LONG style   = GetWindowLongW(hwnd, GWL_STYLE);
    LONG exStyle = GetWindowLongW(hwnd, GWL_EXSTYLE);
    bool isToolWindow = (exStyle & WS_EX_TOOLWINDOW) != 0;
    bool hasClassIcon = (GetClassLongPtrW(hwnd, GCLP_HICONSM) != 0) || (GetClassLongPtrW(hwnd, GCLP_HICON) != 0);
    // Windows 11 draws a 16x16 caption icon for standard WS_SYSMENU windows unless tool/iconless modal-frame dialog
    bool hasIcon = !isToolWindow && ((style & WS_SYSMENU) != 0) &&
                   (((exStyle & WS_EX_DLGMODALFRAME) == 0) || hasClassIcon);

    const int leftPad = hasIcon
        ? MulDiv(34, static_cast<int>(outDpi), 96)
        : MulDiv(12, static_cast<int>(outDpi), 96);
    const int rightPad = MulDiv(8, static_cast<int>(outDpi), 96);

    outRect.left   = extRc.left + leftPad;
    outRect.top    = extRc.top + 2; // Strictly below 1px DWM top border line
    outRect.right  = winRc.left + capBtnRc.left - rightPad;
    outRect.bottom = extRc.top + std::min<int>(topChromeH - 1, capBtnH + 1);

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

void SetNativeCaptionHidden(HWND hwnd, bool hide) {
    if (!g_pSetWindowThemeAttribute || !IsWindow(hwnd)) return;
    SaeotWtaOptions opt{};
    opt.dwFlags = hide ? kWtncaNoDrawCaption : 0u;
    opt.dwMask  = kWtncaNoDrawCaption;
    g_pSetWindowThemeAttribute(hwnd, kWtaNonClient, &opt, sizeof(opt));
}

void DetachOverlayLocked(HWND hwnd, TitlebarOverlayState& st) {
    if (st.overlayHwnd && IsWindow(st.overlayHwnd)) {
        if (!DestroyWindow(st.overlayHwnd)) {
            ShowWindowAsync(st.overlayHwnd, SW_HIDE);
            PostMessageW(st.overlayHwnd, WM_CLOSE, 0, 0);
        }
    }
    st.overlayHwnd = nullptr;
    st.visible = false;
    if (st.captionHidden) {
        SetNativeCaptionHidden(hwnd, false);
        st.captionHidden = false;
        if (IsWindow(hwnd)) {
            SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        }
    }
}

void RenderOverlayBitmap(HWND overlayHwnd, const RECT& rc, UINT dpi, const std::wstring& title, COLORREF fgColor, BYTE constantAlpha = 255) {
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
        const float baselineY = std::floor((static_cast<float>(h) + asc - desc) * 0.5f + 0.5f);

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
        bf.SourceConstantAlpha = constantAlpha;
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

    // Fast style gate before acquiring any lock
    LONG style = GetWindowLongW(hwnd, GWL_STYLE);
    if ((style & WS_CHILD) != 0 || (style & WS_CAPTION) != WS_CAPTION) {
        return;
    }

    TitlebarGuard guard;

    if (triggerMsg == WM_DESTROY) {
        HHOOK unhookHandle = nullptr;
        {
            std::lock_guard<std::mutex> lock(g_overlayMutex);
            auto it = g_overlays.find(hwnd);
            if (it != g_overlays.end()) {
                const DWORD tid = it->second.ownerTid;
                if (it->second.overlayHwnd && IsWindow(it->second.overlayHwnd)) {
                    DestroyWindow(it->second.overlayHwnd);
                }
                g_overlays.erase(it);
                g_activeOverlayCount.store(g_overlays.size(), std::memory_order_release);
                unhookHandle = PopUnusedThreadHookLocked(tid);
            }
        }
        if (unhookHandle) {
            UnhookWindowsHookEx(unhookHandle);
        }
        return;
    }

    if (triggerMsg == WM_THEMECHANGED || triggerMsg == WM_SETTINGCHANGE) {
        RefreshDwmThemeCache(true);
    }

    auto& state = GetHookState();
    const bool enabled = state.IsTitlebarOverlayActive();
    if (!enabled) {
        HHOOK unhookHandle = nullptr;
        {
            std::lock_guard<std::mutex> lock(g_overlayMutex);
            auto it = g_overlays.find(hwnd);
            if (it != g_overlays.end()) {
                const DWORD tid = it->second.ownerTid;
                DetachOverlayLocked(hwnd, it->second);
                g_overlays.erase(it);
                g_activeOverlayCount.store(g_overlays.size(), std::memory_order_release);
                unhookHandle = PopUnusedThreadHookLocked(tid);
            }
        }
        if (unhookHandle) {
            UnhookWindowsHookEx(unhookHandle);
        }
        return;
    }

    if (IsExcludedCustomChromeClass(hwnd)) return;

    if (triggerMsg == WM_ENTERSIZEMOVE) {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        auto it = g_overlays.find(hwnd);
        if (it != g_overlays.end()) {
            it->second.inSizeMove = true;
        }
        return;
    }
    bool exitingSizeMove = false;
    if (triggerMsg == WM_EXITSIZEMOVE) {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        auto it = g_overlays.find(hwnd);
        if (it == g_overlays.end()) {
            return;
        }
        it->second.inSizeMove = false;
        exitingSizeMove = true;
        // Fall through to perform one final geometry sync after interactive drag/resize completes!
    }

    if (triggerMsg == WM_SHOWWINDOW && wParam == FALSE) {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        auto it = g_overlays.find(hwnd);
        if (it != g_overlays.end() && it->second.overlayHwnd) {
            KillTimer(it->second.overlayHwnd, kRevealTimerId);
            KillTimer(it->second.overlayHwnd, kFadeTimerId);
            it->second.animSuppressUntilTick = 0;
            it->second.fadeStep = 0;
            if (it->second.visible) {
                if (g_origShowWindow) g_origShowWindow(it->second.overlayHwnd, SW_HIDE);
                else ShowWindow(it->second.overlayHwnd, SW_HIDE);
                it->second.visible = false;
            }
        }
        return;
    }

    // Handle hide / minimize cleanly without destroying state
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        auto it = g_overlays.find(hwnd);
        if (it != g_overlays.end()) {
            if (IsIconic(hwnd)) it->second.wasIconic = true;
            if (it->second.overlayHwnd) {
                KillTimer(it->second.overlayHwnd, kRevealTimerId);
                KillTimer(it->second.overlayHwnd, kFadeTimerId);
                it->second.animSuppressUntilTick = 0;
                it->second.fadeStep = 0;
                if (it->second.visible) {
                    if (g_origShowWindow) g_origShowWindow(it->second.overlayHwnd, SW_HIDE);
                    else ShowWindow(it->second.overlayHwnd, SW_HIDE);
                    it->second.visible = false;
                }
            }
        }
        return;
    }

    ResolveDynamicApisOnce();
    if (!g_pSetWindowThemeAttribute || !g_pDwmGetWindowAttribute) return;

    RECT capRc{};
    UINT dpi = 96;
    if (!ComputeCaptionTextRect(hwnd, capRc, dpi)) {
        HHOOK unhookHandle = nullptr;
        {
            std::lock_guard<std::mutex> lock(g_overlayMutex);
            auto it = g_overlays.find(hwnd);
            if (it != g_overlays.end()) {
                const DWORD tid = it->second.ownerTid;
                DetachOverlayLocked(hwnd, it->second);
                g_overlays.erase(it);
                g_activeOverlayCount.store(g_overlays.size(), std::memory_order_release);
                unhookHandle = PopUnusedThreadHookLocked(tid);
            }
        }
        if (unhookHandle) {
            UnhookWindowsHookEx(unhookHandle);
        }
        return;
    }

    wchar_t titleBuf[512]{};
    int tlen = GetWindowTextW(hwnd, titleBuf, _countof(titleBuf));
    if (tlen <= 0) {
        HHOOK unhookHandle = nullptr;
        {
            std::lock_guard<std::mutex> lock(g_overlayMutex);
            auto it = g_overlays.find(hwnd);
            if (it != g_overlays.end()) {
                const DWORD tid = it->second.ownerTid;
                DetachOverlayLocked(hwnd, it->second);
                g_overlays.erase(it);
                g_activeOverlayCount.store(g_overlays.size(), std::memory_order_release);
                unhookHandle = PopUnusedThreadHookLocked(tid);
            }
        }
        if (unhookHandle) {
            UnhookWindowsHookEx(unhookHandle);
        }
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
    bool startFade = false;
    BYTE renderAlpha = 255;

    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        auto& st = g_overlays[hwnd];

        if (!st.overlayHwnd || !IsWindow(st.overlayHwnd)) {
            if (!EnsureOverlayClassRegistered()) {
                g_overlays.erase(hwnd);
                g_activeOverlayCount.store(g_overlays.size(), std::memory_order_release);
                return;
            }
            // Same-process owned click-through per-pixel-alpha layered window:
            // OS automatically manages Z-order, minimize/restore, and destruction!
            st.overlayHwnd = CreateWindowExW(
                WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                kOverlayClassName,
                L"",
                WS_POPUP,
                capRc.left, capRc.top, w, h,
                hwnd, // Owner = target legacy window (same thread & process!)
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
            // Prevent Windows 11 DWM from adding ANY 1px border, rounded corner, or drop shadow to the overlay!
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

        // Re-assert WTNCA_NODRAWCAPTION on initial attach AND after theme/style/DPI/display changes so DWM never ghosts monochrome text!
        if (!st.captionHidden ||
            triggerMsg == WM_THEMECHANGED ||
            triggerMsg == WM_STYLECHANGED ||
            triggerMsg == WM_DPICHANGED ||
            triggerMsg == WM_DISPLAYCHANGE) {
            SetNativeCaptionHidden(hwnd, true);
            if (!st.captionHidden) {
                st.captionHidden = true;
                SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                    SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
            }
        }

        // Detect DWM window resize/maximize/restore/snap transition animations (excluding interactive border drag!):
        // Windows snaps the logical RECT to the final target immediately while DWM interpolates the window
        // visually over ~220-260ms. Hide the separate layered overlay during DWM's transition so color emojis
        // never teleport prematurely to the destination before the window finishes animating!
        const bool interactiveMoveOrResize = st.inSizeMove || exitingSizeMove;
        const bool isSizeJump = st.hasBaselineGeom && !interactiveMoveOrResize &&
            (std::abs(winW - st.lastWinW) >= 48 || std::abs(winH - st.lastWinH) >= 48);
        const bool isZoomOrRestoreTransition = st.hasBaselineGeom && !interactiveMoveOrResize &&
            (st.lastZoomed != isZoomed || st.wasIconic);

        st.hasBaselineGeom = true;
        st.lastZoomed      = isZoomed;
        st.wasIconic       = false;
        st.lastWinW        = winW;
        st.lastWinH        = winH;

        if (triggerMsg != kMsgOverlayReveal && (isZoomOrRestoreTransition || isSizeJump) && AreWindowAnimationsEnabled()) {
            st.animSuppressUntilTick = nowTick + kDwmAnimSuppressMs;
            st.fadeStep = 0;
            KillTimer(st.overlayHwnd, kFadeTimerId);
            if (st.visible) {
                if (g_origShowWindow) g_origShowWindow(st.overlayHwnd, SW_HIDE);
                else ShowWindow(st.overlayHwnd, SW_HIDE);
                st.visible = false;
            }
            SetTimer(st.overlayHwnd, kRevealTimerId, static_cast<UINT>(kDwmAnimSuppressMs), nullptr);
            overlayHwnd = nullptr;
        } else if (st.animSuppressUntilTick != 0 && nowTick < st.animSuppressUntilTick) {
            if (st.visible) {
                if (g_origShowWindow) g_origShowWindow(st.overlayHwnd, SW_HIDE);
                else ShowWindow(st.overlayHwnd, SW_HIDE);
                st.visible = false;
            }
            overlayHwnd = nullptr;
        } else {
            st.animSuppressUntilTick = 0;

            const bool contentChanged =
                needRender ||
                triggerMsg == kMsgOverlayReveal ||
                triggerMsg == WM_DPICHANGED ||
                triggerMsg == WM_DISPLAYCHANGE ||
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
                if (triggerMsg == kMsgOverlayReveal && st.fadeStep == 1) {
                    renderAlpha = 105;
                    startFade = true;
                }
            }

            st.isActive      = isActive;
            st.lastX         = capRc.left;
            st.lastY         = capRc.top;
            st.lastW         = w;
            st.lastH         = h;
            st.lastDpi       = dpi;
            st.lastFgColor   = fgColor;
            st.lastConfigGen = cfgGen;
            st.lastTitle     = title;
            overlayHwnd      = st.overlayHwnd;
        }
    }

    if (ensureHookTid != 0) {
        EnsureThreadCallWndRetHookInstalled(ensureHookTid);
    }

    if (!overlayHwnd) {
        return;
    }

    if (needRender) {
        RenderOverlayBitmap(overlayHwnd, capRc, dpi, title, fgColor, renderAlpha);
    } else if (needMoveOnly) {
        // Pure move (dragging window): zero rasterization!
        SetWindowPos(overlayHwnd, nullptr, capRc.left, capRc.top, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    if (needShow) {
        if (g_origShowWindow) g_origShowWindow(overlayHwnd, SW_SHOWNOACTIVATE);
        else ShowWindow(overlayHwnd, SW_SHOWNOACTIVATE);
        if (startFade) {
            SetTimer(overlayHwnd, kFadeTimerId, 16, nullptr);
        }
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

void PreSuppressOverlayForTransition(HWND hwnd, bool scheduleReveal) noexcept {
    if (!hwnd || !AreWindowAnimationsEnabled()) return;
    std::lock_guard<std::mutex> lock(g_overlayMutex);
    auto it = g_overlays.find(hwnd);
    if (it == g_overlays.end() || !it->second.overlayHwnd) return;
    TitlebarGuard guard;
    KillTimer(it->second.overlayHwnd, kFadeTimerId);
    it->second.fadeStep = 0;
    if (it->second.visible) {
        if (g_origShowWindow) g_origShowWindow(it->second.overlayHwnd, SW_HIDE);
        else ShowWindow(it->second.overlayHwnd, SW_HIDE);
        it->second.visible = false;
    }
    if (scheduleReveal) {
        it->second.animSuppressUntilTick = GetTickCount64() + kDwmAnimSuppressMs;
        SetTimer(it->second.overlayHwnd, kRevealTimerId, static_cast<UINT>(kDwmAnimSuppressMs), nullptr);
    } else {
        KillTimer(it->second.overlayHwnd, kRevealTimerId);
        it->second.animSuppressUntilTick = 0;
    }
}

inline void PreHideNativeCaptionIfTracked(HWND hwnd, UINT msg, WPARAM wParam) noexcept {
    if (msg == WM_SYSCOMMAND) {
        const UINT sc = static_cast<UINT>(wParam & 0xFFF0u);
        if (sc == SC_MINIMIZE) {
            PreSuppressOverlayForTransition(hwnd, false);
        } else if (sc == SC_MAXIMIZE || sc == SC_RESTORE) {
            PreSuppressOverlayForTransition(hwnd, true);
        }
        return;
    }
    if (msg != WM_NCPAINT && msg != WM_NCACTIVATE && msg != WM_SETTEXT &&
        msg != WM_THEMECHANGED && msg != WM_DPICHANGED && msg != WM_DISPLAYCHANGE) return;
    if (!g_pSetWindowThemeAttribute || !GetHookState().IsTitlebarOverlayActive()) return;
    std::lock_guard<std::mutex> lock(g_overlayMutex);
    auto it = g_overlays.find(hwnd);
    if (it != g_overlays.end() && it->second.captionHidden) {
        TitlebarGuard guard;
        SetNativeCaptionHidden(hwnd, true);
    }
}

LRESULT WINAPI Hook_DefWindowProcW(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    const bool tracked = IsTrackedTitlebarMessage(msg) && GetTitlebarReentrancyDepth() == 0 && !ReentrancyGuard::IsInsideHook();
    if (tracked) {
        LastErrorGuard preErr;
        PreHideNativeCaptionIfTracked(hwnd, msg, wParam);
    }
    LRESULT res = g_origDefWindowProcW(hwnd, msg, wParam, lParam);
    if (tracked && msg != WM_SYSCOMMAND) {
        LastErrorGuard postErr;
        DWORD ex = 0;
        SafeUpdateTitlebar(hwnd, msg, wParam, &ex);
        if (ex != 0) GetHookState().RecordFaultAndTripBreaker(L"Titlebar::DefWindowProcW", ex);
    }
    return res;
}

LRESULT WINAPI Hook_DefWindowProcA(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    const bool tracked = IsTrackedTitlebarMessage(msg) && GetTitlebarReentrancyDepth() == 0 && !ReentrancyGuard::IsInsideHook();
    if (tracked) {
        LastErrorGuard preErr;
        PreHideNativeCaptionIfTracked(hwnd, msg, wParam);
    }
    LRESULT res = g_origDefWindowProcA(hwnd, msg, wParam, lParam);
    if (tracked && msg != WM_SYSCOMMAND) {
        LastErrorGuard postErr;
        DWORD ex = 0;
        SafeUpdateTitlebar(hwnd, msg, wParam, &ex);
        if (ex != 0) GetHookState().RecordFaultAndTripBreaker(L"Titlebar::DefWindowProcA", ex);
    }
    return res;
}

LRESULT WINAPI Hook_DefDlgProcW(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    const bool tracked = IsTrackedTitlebarMessage(msg) && GetTitlebarReentrancyDepth() == 0 && !ReentrancyGuard::IsInsideHook();
    if (tracked) {
        LastErrorGuard preErr;
        PreHideNativeCaptionIfTracked(hwnd, msg, wParam);
    }
    LRESULT res = g_origDefDlgProcW(hwnd, msg, wParam, lParam);
    if (tracked && msg != WM_SYSCOMMAND) {
        LastErrorGuard postErr;
        DWORD ex = 0;
        SafeUpdateTitlebar(hwnd, msg, wParam, &ex);
        if (ex != 0) GetHookState().RecordFaultAndTripBreaker(L"Titlebar::DefDlgProcW", ex);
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
        // Never create/mutate overlays from a non-UI thread (e.g. conhost I/O worker calling SetWindowTextW);
        // the target UI thread already handles WM_SETTEXT / WM_SHOWWINDOW / WM_NCPAINT on its own thread!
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
            if (nCmdShow == SW_MINIMIZE || nCmdShow == SW_SHOWMINIMIZED || nCmdShow == SW_FORCEMINIMIZE) {
                PreSuppressOverlayForTransition(hwnd, false);
            } else if (nCmdShow == SW_MAXIMIZE || nCmdShow == SW_SHOWMAXIMIZED || nCmdShow == SW_RESTORE ||
                       (nCmdShow == SW_SHOWNORMAL && (IsIconic(hwnd) || IsZoomed(hwnd)))) {
                PreSuppressOverlayForTransition(hwnd, true);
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
        // On 32-bit WoW64 Windows 11, user32!DefWindowProcW/A and DefDlgProcW forward to
        // ntdll!NtdllDefWindowProc_* which is `FF 25 <imm32>` (jmp dword ptr [pRealFn]).
        // win32k dispatches directly to *pRealFn (user32!RealDefWindowProc*), so follow the
        // indirect jump to hook the actual implementation for both direct and SendMessageW paths!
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

    // Unhook all per-thread WH_CALLWNDPROCRET hooks outside g_overlayMutex first
    std::vector<HHOOK> hooksToRemove;
    {
        std::lock_guard<std::mutex> lock(g_overlayMutex);
        hooksToRemove.reserve(g_threadCwpRetHooks.size());
        for (const auto& kv : g_threadCwpRetHooks) {
            if (kv.second) hooksToRemove.push_back(kv.second);
        }
        g_threadCwpRetHooks.clear();
    }
    for (HHOOK h : hooksToRemove) {
        UnhookWindowsHookEx(h);
    }

    // Cleanly restore native DWM caption text and destroy any active overlays
    std::lock_guard<std::mutex> lock(g_overlayMutex);
    for (auto& kv : g_overlays) {
        DetachOverlayLocked(kv.first, kv.second);
    }
    g_overlays.clear();
    g_activeOverlayCount.store(0, std::memory_order_release);
}

} // namespace saeot::hook
