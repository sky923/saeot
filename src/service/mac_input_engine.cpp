#include "mac_input_engine.h"
#include "../common/saeot_config.h"
#include "../common/saeot_ide_bridge.h"
#include "../common/saeot_process_probe.h"
#include "../common/saeot_safety.h"
#include "../common/saeot_symbols_font.h"

#include <ole2.h>
#include <UIAutomation.h>
#include <combaseapi.h>
#include <oleauto.h>
#include <shellapi.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cwctype>
#include <functional>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>

namespace saeot::svc {

namespace {

constexpr ULONG_PTR kSaeotInjectedExtraInfo = 0x5AE07100u;
constexpr WORD      kMenuMaskVk             = 0xE8u; // Unassigned VK used by AHK/PowerToys to suppress Alt menu activation
constexpr DWORD     kEditTimeoutMs          = 80u;

constexpr UINT WM_MACINPUT_WORK             = WM_APP + 201;
constexpr UINT WM_MACINPUT_REFRESH_FOCUS    = WM_APP + 202;
constexpr UINT WM_MACINPUT_REHOOK           = WM_APP + 203;

enum class WorkKind : uint8_t {
    SendUnicodeChar     = 0,
    SubwordNavigate     = 1,
    SubwordFallbackCtrl = 2,
    TapCapsLock         = 3,
    SendIdeBridgeKey    = 4,
    HoldCapsLockDown    = 5,
    ReleaseCapsLockUp   = 6,
};

enum class SubwordAction : uint8_t {
    MoveLeft       = 0, // Trigger + (Shift?) + Left
    MoveRight      = 1, // Trigger + (Shift?) + Right
    DeleteBackward = 2, // Trigger + Backspace
    DeleteForward  = 3, // Trigger + Delete
};

inline bool IsSubwordDeleteAction(SubwordAction act) noexcept {
    return act == SubwordAction::DeleteBackward || act == SubwordAction::DeleteForward;
}

inline bool IsSubwordForwardAction(SubwordAction act) noexcept {
    return act == SubwordAction::MoveRight || act == SubwordAction::DeleteForward;
}

struct InputWorkItem {
    WorkKind                kind                = WorkKind::SendUnicodeChar;
    SubwordAction           subwordAction       = SubwordAction::MoveLeft;
    wchar_t                 unicodeChar         = 0;
    wchar_t                 unicodeChar2        = 0;
    bool                    replayOrigKeyAfterUnicode = false;
    bool                    googleDocsPngPaste  = false;
    uint32_t                googleDocsPngSize   = kDefaultGoogleDocsPngSizePx;
    bool                    allowTsfRead        = false;
    bool                    verifyLiveFocus     = false;
    WORD                    origVk              = 0;
    WORD                    origScan            = 0;
    bool                    origIsExt           = false;
    bool                    shiftHeld           = false;
    bool                    lShiftHeld          = false;
    bool                    rShiftHeld          = false;
    bool                    releaseLAlt             = false;
    bool                    releaseRAlt             = false;
    bool                    releaseRCtrl            = false;
    bool                    releaseLCtrl            = false;
    bool                    revertPromotedCapsLock  = false;
    bool                    hadSuppressedLAlt       = false;
    bool                    hadSuppressedRAlt       = false;
    bool                    hadSuppressedLCtrl      = false;
    bool                    hadSuppressedRCtrl      = false;
    MacSubwordFallbackMode  fallbackMode            = MacSubwordFallbackMode::FallbackCtrlWord;
    MacInputTriggerKey      effectiveTrigger        = MacInputTriggerKey::LeftAlt;

    bool NeedsTriggerRelease() const noexcept {
        return releaseLAlt || releaseRAlt || releaseLCtrl || releaseRCtrl || revertPromotedCapsLock;
    }
};

struct CachedFocusState {
    HWND         fgHwnd               = nullptr;
    DWORD        fgPid                = 0;
    std::wstring fgProcLower;
    bool         fgIsGameOrAntiCheat  = false;
    bool         fgExcludedChars      = false;
    bool         fgExcludedSubword    = false;
    bool         fgIsVsCodeFamily        = false;
    bool         fgVsCodeBridgeLinked    = false;
    bool         fgIsElectronMonaco      = false;
    bool         fgIsJetBrainsIde        = false;
    bool         fgJetBrainsBridgeLinked = false;
    bool         focusKnownNonEdit       = false;
    bool         focusSupportsSubword = false;
    bool         focusIsPassword      = false;
};

struct FastRuntimeConfig {
    bool                    specialCharsEnabled     = false;
    MacInputTriggerKey      effCharsTrigger         = MacInputTriggerKey::CapsLock;
    MacDeadKeyMode          specialCharsDeadKeyMode = MacDeadKeyMode::NoCombine;
    bool                    googleDocsPngPaste      = false;
    uint32_t                googleDocsPngSize       = kDefaultGoogleDocsPngSizePx;
    bool                    subwordNavEnabled    = false;
    MacInputTriggerKey      effSubwordTrigger    = MacInputTriggerKey::CapsLock;
    MacSubwordFallbackMode  subwordFallbackMode  = MacSubwordFallbackMode::FallbackCtrlWord;
    MacSubwordVsCodeMode    subwordVsCodeMode    = MacSubwordVsCodeMode::AutoHybrid;
    MacSubwordJetBrainsMode subwordJetBrainsMode = MacSubwordJetBrainsMode::KeymapBridge;
    // Fast lookup tables indexed by scanCode [0..127] -> Unicode BMP char (0 = disabled/unmapped)
    std::array<wchar_t, 128> layerNormal{};
    std::array<wchar_t, 128> layerShift{};
    std::vector<std::wstring> charsExcluded;
    std::vector<std::wstring> subwordExcluded;
};

FastRuntimeConfig CompileRuntimeConfig(const MacInputSettings& s, bool isKr103106) {
    FastRuntimeConfig r{};
    r.specialCharsEnabled     = s.specialCharsEnabled;
    r.effCharsTrigger         = ResolveEffectiveTriggerKey(s.specialCharsTrigger, isKr103106);
    r.specialCharsDeadKeyMode = s.specialCharsDeadKeyMode;
    r.googleDocsPngPaste      = s.googleDocsPngPaste;
    r.googleDocsPngSize    = NormalizeGoogleDocsPngSizePx(s.googleDocsPngSize);
    r.subwordNavEnabled    = s.subwordNavEnabled;
    r.effSubwordTrigger    = ResolveEffectiveTriggerKey(s.subwordTrigger, isKr103106);
    r.subwordFallbackMode  = s.subwordFallbackMode;
    r.subwordVsCodeMode    = s.subwordVsCodeMode;
    r.subwordJetBrainsMode = s.subwordJetBrainsMode;
    r.charsExcluded        = s.specialCharsExcludedApps;
    r.subwordExcluded      = s.subwordExcludedApps;

    if (s.specialCharsEnabled) {
        for (const auto& def : GetAllMacOptionShortcuts()) {
            if (def.scanCode < 128u && s.IsShortcutEnabled(def.id)) {
                if (def.shift) {
                    r.layerShift[def.scanCode] = static_cast<wchar_t>(def.codePoint);
                } else {
                    r.layerNormal[def.scanCode] = static_cast<wchar_t>(def.codePoint);
                }
            }
        }
    }
    return r;
}

bool ContainsProcName(const std::vector<std::wstring>& list, const std::wstring& procLower) {
    if (procLower.empty() || list.empty()) return false;
    const std::wstring norm = NormalizeExcludedAppName(procLower);
    for (const auto& item : list) {
        if (item == procLower || item == norm) return true;
    }
    return false;
}

bool IsKnownNonGameProductivityProcess(const std::wstring& procLower) noexcept {
    if (procLower.empty()) return false;
    static constexpr const wchar_t* kProductivityProcs[] = {
        L"explorer.exe",
        L"chrome.exe", L"msedge.exe", L"firefox.exe", L"brave.exe",
        L"vivaldi.exe", L"opera.exe", L"whale.exe", L"arc.exe", L"waterfox.exe",
        L"code.exe", L"code - insiders.exe", L"cursor.exe", L"windsurf.exe", L"vscodium.exe",
        L"devenv.exe", L"rider64.exe", L"idea64.exe", L"pycharm64.exe",
        L"webstorm64.exe", L"clion64.exe", L"goland64.exe", L"studio64.exe",
        L"notepad.exe", L"notepad++.exe", L"sublime_text.exe",
        L"windowsterminal.exe", L"conhost.exe", L"openconsole.exe", L"wt.exe",
        L"winword.exe", L"excel.exe", L"powerpnt.exe", L"onenote.exe", L"outlook.exe", L"olk.exe",
        L"notion.exe", L"obsidian.exe", L"slack.exe", L"discord.exe", L"teams.exe", L"ms-teams.exe",
        L"kakaotalk.exe", L"telegram.exe", L"line.exe", L"saeot_tray.exe", L"p4v.exe", L"p4merge.exe"
    };
    for (const wchar_t* name : kProductivityProcs) {
        if (procLower == name) return true;
    }
    return false;
}

bool IsFullscreenD3DGameActive(HWND fg, const std::wstring& fgProcLower) noexcept {
    if (!fg || !IsWindow(fg) || !IsWindowVisible(fg)) return false;
    if (IsKnownNonGameProductivityProcess(fgProcLower)) return false;

    QUERY_USER_NOTIFICATION_STATE quns = QUNS_ACCEPTS_NOTIFICATIONS;
    if (FAILED(SHQueryUserNotificationState(&quns)) || quns != QUNS_RUNNING_D3D_FULL_SCREEN) {
        return false;
    }

    // Scope strictly to the actual foreground window so Wallpaper Engine, multi-monitor fullscreen
    // video, or background D3D surfaces never block typing in Notepad/Chrome/IDEs!
    wchar_t cls[64]{};
    if (GetClassNameW(fg, cls, _countof(cls)) > 0) {
        if (_wcsicmp(cls, L"Progman") == 0 ||
            _wcsicmp(cls, L"WorkerW") == 0 ||
            _wcsicmp(cls, L"Shell_TrayWnd") == 0 ||
            _wcsicmp(cls, L"Shell_SecondaryTrayWnd") == 0) {
            return false;
        }
    }

    RECT rc{};
    if (!GetWindowRect(fg, &rc)) return false;
    HMONITOR hMon = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
    if (!hMon) return false;
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hMon, &mi)) return false;

    const bool coversMonitor =
        rc.left   <= mi.rcMonitor.left   + 2 &&
        rc.top    <= mi.rcMonitor.top    + 2 &&
        rc.right  >= mi.rcMonitor.right  - 2 &&
        rc.bottom >= mi.rcMonitor.bottom - 2;
    if (!coversMonitor) return false;

    const LONG_PTR style = GetWindowLongPtrW(fg, GWL_STYLE);
    return (style & WS_CAPTION) != WS_CAPTION;
}

void AppendKeyInput(std::vector<INPUT>& inputs, WORD vk, bool keyUp, bool extended = false) {
    INPUT in{};
    in.type           = INPUT_KEYBOARD;
    in.ki.wVk         = vk;
    in.ki.wScan       = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
    in.ki.dwFlags     = (keyUp ? KEYEVENTF_KEYUP : 0u) | (extended ? KEYEVENTF_EXTENDEDKEY : 0u);
    in.ki.dwExtraInfo = kSaeotInjectedExtraInfo;
    inputs.push_back(in);
}

void AppendUnicodeInput(std::vector<INPUT>& inputs, wchar_t ch) {
    INPUT down{};
    down.type           = INPUT_KEYBOARD;
    down.ki.wVk         = 0;
    down.ki.wScan       = static_cast<WORD>(ch);
    down.ki.dwFlags     = KEYEVENTF_UNICODE;
    down.ki.dwExtraInfo = kSaeotInjectedExtraInfo;
    inputs.push_back(down);

    INPUT up = down;
    up.ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
    inputs.push_back(up);
}

void AppendReleaseTriggerModifiers(std::vector<INPUT>& inputs, const InputWorkItem& item) {
    // Mask Alt menu-bar focus before lifting Alt so the app's menu bar never steals focus!
    if (item.releaseLAlt || item.releaseRAlt) {
        AppendKeyInput(inputs, kMenuMaskVk, false);
        AppendKeyInput(inputs, kMenuMaskVk, true);
    }
    if (item.releaseLAlt)  AppendKeyInput(inputs, VK_LMENU, true, false);
    if (item.releaseRAlt)  AppendKeyInput(inputs, VK_RMENU, true, true);
    if (item.releaseLCtrl) AppendKeyInput(inputs, VK_LCONTROL, true, false);
    if (item.releaseRCtrl) AppendKeyInput(inputs, VK_RCONTROL, true, true);
    if (item.revertPromotedCapsLock) {
        // CapsLock was promoted to OS-held after holding without a chord, and a late chord just arrived:
        // release the held VK_CAPITAL (UP) and toggle once (DOWN+UP) to restore its exact pre-press LED/state!
        AppendKeyInput(inputs, VK_CAPITAL, true,  false);
        AppendKeyInput(inputs, VK_CAPITAL, false, false);
        AppendKeyInput(inputs, VK_CAPITAL, true,  false);
    }
}

void FlushTriggerReleaseIfNeeded(const InputWorkItem& item) {
    if (!item.NeedsTriggerRelease()) return;
    std::vector<INPUT> inputs;
    inputs.reserve(8);
    AppendReleaseTriggerModifiers(inputs, item);
    if (!inputs.empty()) {
        SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
    }
}

void SendUnicodeCharWork(const InputWorkItem& item) {
    if (item.unicodeChar == 0 && item.unicodeChar2 == 0 && !item.replayOrigKeyAfterUnicode) {
        FlushTriggerReleaseIfNeeded(item);
        return;
    }
    std::vector<INPUT> inputs;
    inputs.reserve(18);
    AppendReleaseTriggerModifiers(inputs, item);
    if (item.unicodeChar != 0) {
        AppendUnicodeInput(inputs, item.unicodeChar);
    }
    if (item.unicodeChar2 != 0) {
        AppendUnicodeInput(inputs, item.unicodeChar2);
    }
    if (item.replayOrigKeyAfterUnicode && item.origVk != 0) {
        AppendKeyInput(inputs, item.origVk, false, item.origIsExt);
        AppendKeyInput(inputs, item.origVk, true,  item.origIsExt);
    }
    if (!inputs.empty()) {
        SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
    }
}

void SendTapCapsLockWork() {
    std::vector<INPUT> inputs;
    inputs.reserve(2);
    AppendKeyInput(inputs, VK_CAPITAL, false, false);
    AppendKeyInput(inputs, VK_CAPITAL, true, false);
    SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
}

void SendHoldCapsLockDownWork() {
    std::vector<INPUT> inputs;
    inputs.reserve(1);
    AppendKeyInput(inputs, VK_CAPITAL, false, false);
    SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
}

void SendReleaseCapsLockUpWork() {
    std::vector<INPUT> inputs;
    inputs.reserve(1);
    AppendKeyInput(inputs, VK_CAPITAL, true, false);
    SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
}

// Translates CapsLock/RightCtrl + (Shift?) + Left/Right/BS/Del into zero-conflict F13..F16 for linked VS Code & JetBrains IDEs.
// Physical Shift stays untouched so Shift+F13 / Shift+F14 natively drives multi-cursor selection!
void SendIdeBridgeKeyWork(const InputWorkItem& item) {
    std::vector<INPUT> inputs;
    inputs.reserve(10);
    AppendReleaseTriggerModifiers(inputs, item);

    WORD fVk = VK_F13;
    switch (item.subwordAction) {
        case SubwordAction::MoveLeft:       fVk = VK_F13; break;
        case SubwordAction::MoveRight:      fVk = VK_F14; break;
        case SubwordAction::DeleteBackward: fVk = VK_F15; break;
        case SubwordAction::DeleteForward:  fVk = VK_F16; break;
        default:                            fVk = VK_F13; break;
    }
    AppendKeyInput(inputs, fVk, false, false);
    AppendKeyInput(inputs, fVk, true, false);
    SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
}

// Captures a top-down 0x00RRGGBB screen rectangle safely clamped to the virtual desktop.
bool CaptureScreenRect32(int srcX, int srcY, int w, int h, std::vector<uint32_t>& outPixels) noexcept {
    outPixels.clear();
    if (w <= 0 || h <= 0 || w > 512 || h > 512) return false;
    const int vsX = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vsY = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int vsW = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int vsH = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (vsW < w || vsH < h) return false;

    const int cx = std::clamp<int>(srcX, vsX, vsX + vsW - w);
    const int cy = std::clamp<int>(srcY, vsY, vsY + vsH - h);

    HDC hdcScreen = GetDC(nullptr);
    if (!hdcScreen) return false;
    HDC hdcMem = CreateCompatibleDC(hdcScreen);
    if (!hdcMem) {
        ReleaseDC(nullptr, hdcScreen);
        return false;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = w;
    bmi.bmiHeader.biHeight      = -h; // top-down
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    uint32_t* bits = nullptr;
    HBITMAP hBmp = CreateDIBSection(hdcScreen, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits), nullptr, 0);
    bool ok = false;
    if (hBmp && bits) {
        HGDIOBJ oldBmp = SelectObject(hdcMem, hBmp);
        if (BitBlt(hdcMem, 0, 0, w, h, hdcScreen, cx, cy, SRCCOPY)) {
            outPixels.resize(static_cast<size_t>(w) * static_cast<size_t>(h));
            for (size_t i = 0; i < outPixels.size(); ++i) {
                outPixels[i] = bits[i] & 0x00FFFFFFu;
            }
            ok = true;
        }
        SelectObject(hdcMem, oldBmp);
        DeleteObject(hBmp);
    }
    DeleteDC(hdcMem);
    ReleaseDC(nullptr, hdcScreen);
    return ok;
}

uint32_t ComputeDominantBgRgbFromPatch(
    const uint32_t* pixels,
    int w,
    int h,
    int excludeCenterX,
    int excludeHalfW) noexcept
{
    if (!pixels || w <= 0 || h <= 0) return 0xFFFFFFu;
    struct ColorBin { uint16_t key; uint32_t count; uint32_t sumR, sumG, sumB; };
    std::vector<ColorBin> bins;
    bins.reserve(64u);

    for (int y = 0; y < h; ++y) {
        const uint32_t* row = pixels + static_cast<size_t>(y) * static_cast<size_t>(w);
        for (int x = 0; x < w; ++x) {
            if (excludeHalfW >= 0 && std::abs(x - excludeCenterX) <= excludeHalfW) continue;
            const uint32_t px = row[x];
            const uint32_t r  = (px >> 16) & 0xFFu;
            const uint32_t g  = (px >> 8)  & 0xFFu;
            const uint32_t b  = px & 0xFFu;
            const uint16_t k  = static_cast<uint16_t>(((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3));

            bool found = false;
            for (auto& bin : bins) {
                if (bin.key == k) {
                    ++bin.count;
                    bin.sumR += r;
                    bin.sumG += g;
                    bin.sumB += b;
                    found = true;
                    break;
                }
            }
            if (!found) {
                bins.push_back(ColorBin{ k, 1u, r, g, b });
            }
        }
    }
    if (bins.empty()) return 0xFFFFFFu;
    const auto best = std::max_element(bins.begin(), bins.end(),
        [](const ColorBin& a, const ColorBin& b) { return a.count < b.count; });
    if (best == bins.end() || best->count == 0u) return 0xFFFFFFu;
    const uint32_t avgR = best->sumR / best->count;
    const uint32_t avgG = best->sumG / best->count;
    const uint32_t avgB = best->sumB / best->count;
    return (avgR << 16) | (avgG << 8) | avgB;
}

std::wstring GetUiaElementName(IUIAutomationElement* elem) {
    if (!elem) return {};
    BSTR b = nullptr;
    if (FAILED(elem->get_CurrentName(&b)) || !b) return {};
    std::wstring s(b, SysStringLen(b));
    SysFreeString(b);
    return s;
}

std::wstring GetUiaElementClassName(IUIAutomationElement* elem) {
    if (!elem) return {};
    BSTR b = nullptr;
    if (FAILED(elem->get_CurrentClassName(&b)) || !b) return {};
    std::wstring s(b, SysStringLen(b));
    SysFreeString(b);
    return s;
}

std::wstring GetUiaElementAutomationId(IUIAutomationElement* elem) {
    if (!elem) return {};
    BSTR b = nullptr;
    if (FAILED(elem->get_CurrentAutomationId(&b)) || !b) return {};
    std::wstring s(b, SysStringLen(b));
    SysFreeString(b);
    return s;
}

// Fallback window-surface capture via PrintWindow(PW_RENDERFULLCONTENT) cropped to a physical screen rect,
// used only if desktop BitBlt is momentarily occluded by a hover tooltip or virtualized RDP frame.
bool CaptureWindowRect32(
    HWND fg,
    const RECT& fgRect,
    int screenX,
    int screenY,
    int w,
    int h,
    std::vector<uint32_t>& outPixels) noexcept
{
    outPixels.clear();
    if (!fg || !IsWindow(fg) || w <= 0 || h <= 0 || w > 512 || h > 512) return false;
    const int fgW  = fgRect.right - fgRect.left;
    const int fgH  = fgRect.bottom - fgRect.top;
    const int relX = screenX - fgRect.left;
    const int relY = screenY - fgRect.top;
    if (fgW <= 0 || fgH <= 0 || relX < 0 || relY < 0 || relX + w > fgW || relY + h > fgH) return false;

    const int capW = std::min<int>(fgW, 4096);
    const int capH = std::min<int>(fgH, std::max<int>(relY + h + 16, 128));
    if (relX + w > capW || relY + h > capH) return false;

    HDC hdcScreen = GetDC(nullptr);
    if (!hdcScreen) return false;
    HDC hdcMem = CreateCompatibleDC(hdcScreen);
    if (!hdcMem) {
        ReleaseDC(nullptr, hdcScreen);
        return false;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = capW;
    bmi.bmiHeader.biHeight      = -capH;
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    uint32_t* bits = nullptr;
    HBITMAP hBmp = CreateDIBSection(hdcScreen, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits), nullptr, 0);
    bool ok = false;
    if (hBmp && bits) {
        HGDIOBJ oldBmp = SelectObject(hdcMem, hBmp);
        if (PrintWindow(fg, hdcMem, PW_RENDERFULLCONTENT)) {
            outPixels.resize(static_cast<size_t>(w) * static_cast<size_t>(h));
            for (int y = 0; y < h; ++y) {
                const uint32_t* src = bits + static_cast<size_t>(relY + y) * static_cast<size_t>(capW) + relX;
                uint32_t* dst       = outPixels.data() + static_cast<size_t>(y) * static_cast<size_t>(w);
                for (int x = 0; x < w; ++x) {
                    dst[x] = src[x] & 0x00FFFFFFu;
                }
            }
            ok = true;
        }
        SelectObject(hdcMem, oldBmp);
        DeleteObject(hBmp);
    }
    DeleteDC(hdcMem);
    ReleaseDC(nullptr, hdcScreen);
    return ok;
}

bool GetUiaElementRect(IUIAutomationElement* elem, RECT& outRc) noexcept;

// Samples the exact current Google Docs text color directly from `#textColorButton`:
// prefers its inner `.goog-color-menu-button-indicator` child (`border-bottom: 4px solid <color>`),
// falls back to the outer button rect, and tries fast desktop BitBlt -> PrintWindow fallback!
bool SampleTextColorButtonElement(
    IUIAutomation* uia,
    HWND fg,
    const RECT& fgRect,
    IUIAutomationElement* tcBtn,
    uint32_t& outRgb)
{
    if (!tcBtn) return false;
    auto insideFg = [&](LONG x, LONG y) noexcept -> bool {
        return x >= fgRect.left + 2 && x < fgRect.right - 2 &&
               y >= fgRect.top + 2  && y < fgRect.bottom - 2;
    };

    auto trySampleRect = [&](const RECT& rc, bool isIndicatorChild) -> bool {
        const int bw = rc.right - rc.left;
        const int bh = rc.bottom - rc.top;
        if (bw < 12 || bh < 12 || bw > 256 || bh > 256) return false;
        if (!insideFg(rc.left + bw / 2, rc.top + bh / 2)) return false;

        std::vector<uint32_t> patch;
        if (CaptureScreenRect32(rc.left, rc.top, bw, bh, patch) &&
            ExtractToolbarSwatchColorFromPatch(patch.data(), bw, bh, outRgb, isIndicatorChild))
        {
            return true;
        }
        if (CaptureWindowRect32(fg, fgRect, rc.left, rc.top, bw, bh, patch) &&
            ExtractToolbarSwatchColorFromPatch(patch.data(), bw, bh, outRgb, isIndicatorChild))
        {
            return true;
        }
        return false;
    };

    // 1. Prefer Google Docs' inner `.goog-color-menu-button-indicator` child (exact CSS border-bottom swatch!)
    if (uia) {
        IUIAutomationCondition* condTrue = nullptr;
        if (SUCCEEDED(uia->CreateTrueCondition(&condTrue)) && condTrue) {
            IUIAutomationElementArray* kids = nullptr;
            if (SUCCEEDED(tcBtn->FindAll(TreeScope_Descendants, condTrue, &kids)) && kids) {
                int kn = 0;
                kids->get_Length(&kn);
                for (int k = 0; k < kn && k < 16; ++k) {
                    IUIAutomationElement* kid = nullptr;
                    if (FAILED(kids->GetElement(k, &kid)) || !kid) continue;
                    const std::wstring cls = GetUiaElementClassName(kid);
                    if (cls.find(L"goog-color-menu-button-indicator") != std::wstring::npos) {
                        RECT krc{};
                        if (GetUiaElementRect(kid, krc) && trySampleRect(krc, true)) {
                            kid->Release();
                            kids->Release();
                            condTrue->Release();
                            return true;
                        }
                    }
                    kid->Release();
                }
                kids->Release();
            }
            condTrue->Release();
        }
    }

    // 2. Fallback: outer `#textColorButton` rect
    RECT btnRc{};
    if (GetUiaElementRect(tcBtn, btnRc) && trySampleRect(btnRc, false)) {
        return true;
    }
    return false;
}

std::wstring GetUiaElementHelpText(IUIAutomationElement* elem) {
    if (!elem) return {};
    BSTR b = nullptr;
    if (FAILED(elem->get_CurrentHelpText(&b)) || !b) return {};
    std::wstring s(b, SysStringLen(b));
    SysFreeString(b);
    return s;
}

std::wstring GetUiaElementValue(IUIAutomationElement* elem) {
    if (!elem) return {};
    IUIAutomationValuePattern* vp = nullptr;
    if (FAILED(elem->GetCurrentPatternAs(UIA_ValuePatternId, IID_PPV_ARGS(&vp))) || !vp) {
        return {};
    }
    BSTR b = nullptr;
    std::wstring s;
    if (SUCCEEDED(vp->get_CurrentValue(&b)) && b) {
        s.assign(b, SysStringLen(b));
        SysFreeString(b);
    }
    vp->Release();
    return s;
}

bool GetUiaElementRect(IUIAutomationElement* elem, RECT& outRc) noexcept {
    outRc = RECT{};
    if (!elem) return false;
    if (FAILED(elem->get_CurrentBoundingRectangle(&outRc))) return false;
    return (outRc.right > outRc.left) && (outRc.bottom > outRc.top);
}

bool IsUiaElementEnabledAndVisible(IUIAutomationElement* elem) noexcept {
    if (!elem) return false;
    BOOL enabled = TRUE;
    if (SUCCEEDED(elem->get_CurrentIsEnabled(&enabled)) && !enabled) return false;
    BOOL offscreen = FALSE;
    if (SUCCEEDED(elem->get_CurrentIsOffscreen(&offscreen)) && offscreen) return false;
    RECT rc{};
    return GetUiaElementRect(elem, rc);
}

// Finds the active Google Docs webpage root Document inside `fg` in O(depth) (< 1ms) by climbing
// from `focusedElem` to the outermost visible UIA_DocumentControlTypeId, falling back to largest Document.
IUIAutomationElement* FindGoogleDocsDocumentRoot(
    IUIAutomation* uia,
    HWND fg,
    IUIAutomationElement* focusedElem)
{
    if (!uia || !fg) return nullptr;

    IUIAutomationElement* bestDoc = nullptr;
    if (focusedElem) {
        IUIAutomationTreeWalker* walker = nullptr;
        if (SUCCEEDED(uia->get_RawViewWalker(&walker)) && walker) {
            IUIAutomationElement* cur = focusedElem;
            cur->AddRef();
            for (int depth = 0; depth < 32 && cur; ++depth) {
                CONTROLTYPEID ct = 0;
                if (SUCCEEDED(cur->get_CurrentControlType(&ct))) {
                    if (ct == UIA_DocumentControlTypeId) {
                        RECT rc{};
                        if (GetUiaElementRect(cur, rc) && (rc.right - rc.left) >= 200 && (rc.bottom - rc.top) >= 150) {
                            if (bestDoc) bestDoc->Release();
                            bestDoc = cur;
                            bestDoc->AddRef();
                        }
                    } else if (ct == UIA_WindowControlTypeId) {
                        UIA_HWND natHwnd = nullptr;
                        if (SUCCEEDED(cur->get_CurrentNativeWindowHandle(&natHwnd)) &&
                            reinterpret_cast<HWND>(natHwnd) == fg) {
                            cur->Release();
                            cur = nullptr;
                            break;
                        }
                    }
                }
                IUIAutomationElement* parent = nullptr;
                if (FAILED(walker->GetParentElement(cur, &parent)) || !parent) {
                    cur->Release();
                    cur = nullptr;
                    break;
                }
                cur->Release();
                cur = parent;
            }
            if (cur) cur->Release();
            walker->Release();
        }
    }
    if (bestDoc) return bestDoc;

    IUIAutomationElement* fgElem = nullptr;
    if (FAILED(uia->ElementFromHandle(fg, &fgElem)) || !fgElem) return nullptr;

    VARIANT vDoc{};
    vDoc.vt   = VT_I4;
    vDoc.lVal = UIA_DocumentControlTypeId;
    IUIAutomationCondition* condDoc = nullptr;
    if (SUCCEEDED(uia->CreatePropertyCondition(UIA_ControlTypePropertyId, vDoc, &condDoc)) && condDoc) {
        IUIAutomationElementArray* docs = nullptr;
        if (SUCCEEDED(fgElem->FindAll(TreeScope_Descendants, condDoc, &docs)) && docs) {
            int len = 0;
            docs->get_Length(&len);
            int64_t bestArea = 0;
            for (int i = 0; i < len && i < 16; ++i) {
                IUIAutomationElement* d = nullptr;
                if (SUCCEEDED(docs->GetElement(i, &d)) && d) {
                    RECT rc{};
                    if (GetUiaElementRect(d, rc)) {
                        const int64_t w = rc.right - rc.left;
                        const int64_t h = rc.bottom - rc.top;
                        if (w >= 200 && h >= 150 && (w * h) > bestArea) {
                            bestArea = w * h;
                            if (bestDoc) bestDoc->Release();
                            bestDoc = d;
                            bestDoc->AddRef();
                        }
                    }
                    d->Release();
                }
            }
            docs->Release();
        }
        condDoc->Release();
    }
    if (bestDoc) {
        fgElem->Release();
        return bestDoc;
    }
    return fgElem;
}

struct GoogleDocsTextStyle {
    uint32_t textRgb      = 0x000000u;
    uint32_t bgRgb        = 0xFFFFFFu;
    double   fontSizePt   = 11.0;
    bool     hasTextColor = false;
    bool     hasFontSize  = false;
};

// Detects the exact current Google Docs text color (RGB) and current font size (pt) right at the caret!
// Priority:
//   Text Color: (1) Google Docs Toolbar 'Text color' ('A') live swatch bar -> (2) UIA ForegroundColorAttribute
//               -> (3) Caret-adjacent text-stroke pixel sampling -> (4) Background-adaptive ink fallback.
//   Font Size:  (1) Google Docs Toolbar 'Font size' input value -> (2) UIA FontSizeAttribute
//               -> (3) Caret bounding height / DPI / Zoom estimation -> (4) 11.0pt Google Docs default.
GoogleDocsTextStyle DetectGoogleDocsTextStyle(
    IUIAutomation* uia,
    HWND fg,
    IUIAutomationElement** outDocFocusElem)
{
    GoogleDocsTextStyle style{};
    if (outDocFocusElem) *outDocFocusElem = nullptr;
    if (!fg || !IsWindow(fg)) return style;

    RECT fgRect{};
    if (!GetWindowRect(fg, &fgRect) || fgRect.right <= fgRect.left || fgRect.bottom <= fgRect.top) {
        return style;
    }

    auto insideFg = [&](LONG x, LONG y) noexcept -> bool {
        return x >= fgRect.left + 4 && x < fgRect.right - 4 &&
               y >= fgRect.top + 4  && y < fgRect.bottom - 4;
    };

    double zoomScale = 0.0;
    POINT  caretPt{ 0, 0 };
    double caretHeightPx = 0.0;
    bool   hasCaretRect  = false;
    const wchar_t* colorSrc = L"bg_adaptive";
    const wchar_t* sizeSrc  = L"default_11pt";

    IUIAutomationElement* focusedElem = nullptr;
    if (uia && SUCCEEDED(uia->GetFocusedElement(&focusedElem)) && focusedElem) {
        if (outDocFocusElem) {
            *outDocFocusElem = focusedElem;
            (*outDocFocusElem)->AddRef();
        }

        // 1. Inspect Google Docs top Toolbar via UIA (exact even on blank lines!)
        IUIAutomationElement* docsRoot = FindGoogleDocsDocumentRoot(uia, fg, focusedElem);
        if (docsRoot) {
            VARIANT vTb{};
            vTb.vt   = VT_I4;
            vTb.lVal = UIA_ToolBarControlTypeId;
            IUIAutomationCondition* condTb = nullptr;
            if (SUCCEEDED(uia->CreatePropertyCondition(UIA_ControlTypePropertyId, vTb, &condTb)) && condTb) {
                IUIAutomationElementArray* toolbars = nullptr;
                if (SUCCEEDED(docsRoot->FindAll(TreeScope_Descendants, condTb, &toolbars)) && toolbars) {
                    int tbCount = 0;
                    toolbars->get_Length(&tbCount);

                    // Build OR condition for Edit / Spinner / ComboBox / Button / SplitButton / MenuItem inside toolbar
                    auto makeCtCond = [&](CONTROLTYPEID ct) -> IUIAutomationCondition* {
                        VARIANT v{};
                        v.vt   = VT_I4;
                        v.lVal = ct;
                        IUIAutomationCondition* c = nullptr;
                        uia->CreatePropertyCondition(UIA_ControlTypePropertyId, v, &c);
                        return c;
                    };
                    IUIAutomationCondition* cEdit   = makeCtCond(UIA_EditControlTypeId);
                    IUIAutomationCondition* cSpin   = makeCtCond(UIA_SpinnerControlTypeId);
                    IUIAutomationCondition* cCombo  = makeCtCond(UIA_ComboBoxControlTypeId);
                    IUIAutomationCondition* cBtn    = makeCtCond(UIA_ButtonControlTypeId);
                    IUIAutomationCondition* cSplit  = makeCtCond(UIA_SplitButtonControlTypeId);
                    IUIAutomationCondition* cMenu   = makeCtCond(UIA_MenuItemControlTypeId);
                    std::vector<IUIAutomationCondition*> condList;
                    for (auto* c : { cEdit, cSpin, cCombo, cBtn, cSplit, cMenu }) {
                        if (c) condList.push_back(c);
                    }
                    IUIAutomationCondition* condControls = nullptr;
                    if (!condList.empty()) {
                        SAFEARRAY* saCond = SafeArrayCreateVector(VT_UNKNOWN, 0, static_cast<ULONG>(condList.size()));
                        if (saCond) {
                            for (LONG idx = 0; idx < static_cast<LONG>(condList.size()); ++idx) {
                                IUnknown* pUnk = condList[static_cast<size_t>(idx)];
                                SafeArrayPutElement(saCond, &idx, pUnk);
                            }
                            uia->CreateOrConditionFromArray(saCond, &condControls);
                            SafeArrayDestroy(saCond);
                        }
                    }
                    for (auto* c : condList) c->Release();

                    if (condControls) {
                        IUIAutomationElement* moreOverflowBtn = nullptr;

                        auto scanControlArray = [&](IUIAutomationElementArray* ctrls) {
                            int n = 0;
                            ctrls->get_Length(&n);
                            for (int i = 0; i < n && i < 200; ++i) {
                                IUIAutomationElement* ctrl = nullptr;
                                if (FAILED(ctrls->GetElement(i, &ctrl)) || !ctrl) continue;
                                CONTROLTYPEID ct = 0;
                                ctrl->get_CurrentControlType(&ct);
                                const std::wstring name   = GetUiaElementName(ctrl);
                                const std::wstring autoId = GetUiaElementAutomationId(ctrl);

                                if (!style.hasFontSize &&
                                    (ct == UIA_EditControlTypeId || ct == UIA_SpinnerControlTypeId || ct == UIA_ComboBoxControlTypeId) &&
                                    IsGoogleDocsFontSizeControlName(name))
                                {
                                    std::wstring val = GetUiaElementValue(ctrl);
                                    double pt = ParseGoogleDocsFontSizePt(val);
                                    if (pt <= 0.0) pt = ParseGoogleDocsFontSizePt(name);
                                    if (pt > 0.0) {
                                        style.fontSizePt  = pt;
                                        style.hasFontSize = true;
                                        sizeSrc           = L"toolbar_font_size";
                                    }
                                } else if (zoomScale <= 0.0 &&
                                           (ct == UIA_EditControlTypeId || ct == UIA_ComboBoxControlTypeId || ct == UIA_ButtonControlTypeId) &&
                                           IsGoogleDocsZoomControlName(name))
                                {
                                    std::wstring val = GetUiaElementValue(ctrl);
                                    double z = ParseGoogleDocsZoomScale(val);
                                    if (z <= 0.0) z = ParseGoogleDocsZoomScale(name);
                                    if (z > 0.0) zoomScale = z;
                                } else if (!style.hasTextColor &&
                                           (ct == UIA_ButtonControlTypeId || ct == UIA_SplitButtonControlTypeId || ct == UIA_MenuItemControlTypeId) &&
                                           (autoId == L"textColorButton" || IsGoogleDocsTextColorButtonName(name)))
                                {
                                    uint32_t swatchRgb = 0;
                                    if (SampleTextColorButtonElement(uia, fg, fgRect, ctrl, swatchRgb)) {
                                        style.textRgb      = swatchRgb;
                                        style.hasTextColor = true;
                                        colorSrc           = L"toolbar_swatch";
                                    }
                                } else if (!moreOverflowBtn && ct == UIA_ButtonControlTypeId &&
                                           (autoId == L"moreButton" || name == L"더보기" || _wcsicmp(name.c_str(), L"More") == 0))
                                {
                                    moreOverflowBtn = ctrl;
                                    moreOverflowBtn->AddRef();
                                }
                                ctrl->Release();
                                if (style.hasFontSize && style.hasTextColor) break;
                            }
                        };

                        for (int t = 0; t < tbCount && t < 8 && (!style.hasFontSize || !style.hasTextColor); ++t) {
                            IUIAutomationElement* tb = nullptr;
                            if (FAILED(toolbars->GetElement(t, &tb)) || !tb) continue;
                            IUIAutomationElementArray* ctrls = nullptr;
                            if (SUCCEEDED(tb->FindAll(TreeScope_Descendants, condControls, &ctrls)) && ctrls) {
                                scanControlArray(ctrls);
                                ctrls->Release();
                            }
                            tb->Release();
                        }

                        // Narrow/tiled window fallback: if Text Color or Font Size was collapsed under `moreButton` (⋮),
                        // briefly expand it, directly query `#textColorButton` and font-size inputs (no count cap!),
                        // and restore `moreButton` immediately!
                        if ((!style.hasFontSize || !style.hasTextColor) && moreOverflowBtn) {
                            IUIAutomationTogglePattern* moreTog = nullptr;
                            if (SUCCEEDED(moreOverflowBtn->GetCurrentPatternAs(UIA_TogglePatternId, IID_PPV_ARGS(&moreTog))) && moreTog) {
                                ToggleState st = ToggleState_Off;
                                if (SUCCEEDED(moreTog->get_CurrentToggleState(&st)) && st == ToggleState_Off) {
                                    if (SUCCEEDED(moreTog->Toggle())) {
                                        Sleep(120);
                                        if (!style.hasTextColor) {
                                            VARIANT vTcId{};
                                            vTcId.vt      = VT_BSTR;
                                            vTcId.bstrVal = SysAllocString(L"textColorButton");
                                            IUIAutomationCondition* condTcId = nullptr;
                                            if (SUCCEEDED(uia->CreatePropertyCondition(UIA_AutomationIdPropertyId, vTcId, &condTcId)) && condTcId) {
                                                IUIAutomationElement* tcElem = nullptr;
                                                if (SUCCEEDED(docsRoot->FindFirst(TreeScope_Descendants, condTcId, &tcElem)) && tcElem) {
                                                    uint32_t swatchRgb = 0;
                                                    if (SampleTextColorButtonElement(uia, fg, fgRect, tcElem, swatchRgb)) {
                                                        style.textRgb      = swatchRgb;
                                                        style.hasTextColor = true;
                                                        colorSrc           = L"toolbar_overflow_swatch";
                                                    }
                                                    tcElem->Release();
                                                }
                                                condTcId->Release();
                                            }
                                            VariantClear(&vTcId);
                                        }
                                        if (!style.hasFontSize) {
                                            IUIAutomationCondition* cOvEdit  = makeCtCond(UIA_EditControlTypeId);
                                            IUIAutomationCondition* cOvCombo = makeCtCond(UIA_ComboBoxControlTypeId);
                                            IUIAutomationCondition* cOvInput = nullptr;
                                            if (cOvEdit && cOvCombo) {
                                                uia->CreateOrCondition(cOvEdit, cOvCombo, &cOvInput);
                                            }
                                            if (cOvEdit)  cOvEdit->Release();
                                            if (cOvCombo) cOvCombo->Release();
                                            if (cOvInput) {
                                                IUIAutomationElementArray* ovInputs = nullptr;
                                                if (SUCCEEDED(docsRoot->FindAll(TreeScope_Descendants, cOvInput, &ovInputs)) && ovInputs) {
                                                    scanControlArray(ovInputs);
                                                    ovInputs->Release();
                                                }
                                                cOvInput->Release();
                                            }
                                        }
                                        moreTog->Toggle();
                                        // Restore focus straight back to Google Docs editor before Ctrl+V!
                                        if (focusedElem) {
                                            focusedElem->SetFocus();
                                            Sleep(20);
                                        }
                                    }
                                }
                                moreTog->Release();
                            }
                        }

                        if (moreOverflowBtn) moreOverflowBtn->Release();
                        condControls->Release();
                    }
                    toolbars->Release();
                }
                condTb->Release();
            }
            docsRoot->Release();
        }

        // 2. UIA Caret Range fallback (foreground color attr, font size attr, and exact caret bounding box)
        if (!style.hasTextColor || !style.hasFontSize) {
            IUIAutomationTextRange* range = nullptr;
            IUIAutomationTextPattern2* tp2 = nullptr;
            if (SUCCEEDED(focusedElem->GetCurrentPatternAs(UIA_TextPattern2Id, IID_PPV_ARGS(&tp2))) && tp2) {
                BOOL isActive = FALSE;
                tp2->GetCaretRange(&isActive, &range);
                tp2->Release();
            }
            if (!range) {
                IUIAutomationTextPattern* tp = nullptr;
                if (SUCCEEDED(focusedElem->GetCurrentPatternAs(UIA_TextPatternId, IID_PPV_ARGS(&tp))) && tp) {
                    IUIAutomationTextRangeArray* arr = nullptr;
                    if (SUCCEEDED(tp->GetSelection(&arr)) && arr) {
                        int len = 0;
                        if (SUCCEEDED(arr->get_Length(&len)) && len > 0) {
                            arr->GetElement(0, &range);
                        }
                        arr->Release();
                    }
                    tp->Release();
                }
            }
            if (range) {
                if (!style.hasTextColor) {
                    VARIANT vFg{};
                    VariantInit(&vFg);
                    if (SUCCEEDED(range->GetAttributeValue(UIA_ForegroundColorAttributeId, &vFg))) {
                        if (vFg.vt == VT_I4) {
                            const uint32_t cr = static_cast<uint32_t>(vFg.lVal);
                            style.textRgb = ((cr & 0xFFu) << 16) | (cr & 0xFF00u) | ((cr >> 16) & 0xFFu);
                            style.hasTextColor = true;
                            colorSrc = L"uia_fg_attr";
                        }
                        VariantClear(&vFg);
                    }
                }
                if (!style.hasFontSize) {
                    VARIANT vFs{};
                    VariantInit(&vFs);
                    if (SUCCEEDED(range->GetAttributeValue(UIA_FontSizeAttributeId, &vFs))) {
                        double pt = 0.0;
                        if (vFs.vt == VT_R8) pt = vFs.dblVal;
                        else if (vFs.vt == VT_R4) pt = static_cast<double>(vFs.fltVal);
                        else if (vFs.vt == VT_I4) pt = static_cast<double>(vFs.lVal);
                        if (pt >= 4.0 && pt <= 400.0) {
                            style.fontSizePt  = pt;
                            style.hasFontSize = true;
                            sizeSrc           = L"uia_font_size_attr";
                        }
                        VariantClear(&vFs);
                    }
                }
                SAFEARRAY* sa = nullptr;
                if (SUCCEEDED(range->GetBoundingRectangles(&sa)) && sa) {
                    LONG lb = 0, ub = -1;
                    if (SUCCEEDED(SafeArrayGetLBound(sa, 1, &lb)) &&
                        SUCCEEDED(SafeArrayGetUBound(sa, 1, &ub)) &&
                        (ub - lb + 1) >= 4)
                    {
                        double* vals = nullptr;
                        if (SUCCEEDED(SafeArrayAccessData(sa, reinterpret_cast<void**>(&vals))) && vals) {
                            const LONG cx = static_cast<LONG>(std::lround(vals[0] + vals[2] * 0.5));
                            const LONG cy = static_cast<LONG>(std::lround(vals[1] + vals[3] * 0.5));
                            if ((vals[2] > 0.0 || vals[3] > 0.0) && insideFg(cx, cy)) {
                                caretPt.x     = cx;
                                caretPt.y     = cy;
                                caretHeightPx = vals[3];
                                hasCaretRect  = true;
                            }
                            SafeArrayUnaccessData(sa);
                        }
                    }
                    SafeArrayDestroy(sa);
                }
                range->Release();
            }
        }
        focusedElem->Release();
    }

    // 3. Fallback: Win32 GUITHREADINFO caret rect if UIA didn't supply caret rect
    if ((!style.hasTextColor || !style.hasFontSize) && !hasCaretRect) {
        const DWORD fgTid = GetWindowThreadProcessId(fg, nullptr);
        GUITHREADINFO gti{};
        gti.cbSize = sizeof(gti);
        if (fgTid && GetGUIThreadInfo(fgTid, &gti) && gti.hwndCaret && !IsRectEmpty(&gti.rcCaret)) {
            POINT pt{
                (gti.rcCaret.left + gti.rcCaret.right) / 2,
                (gti.rcCaret.top  + gti.rcCaret.bottom) / 2
            };
            if (ClientToScreen(gti.hwndCaret, &pt) && insideFg(pt.x, pt.y)) {
                caretPt       = pt;
                caretHeightPx = static_cast<double>(gti.rcCaret.bottom - gti.rcCaret.top);
                hasCaretRect  = true;
            }
        }
    }

    // 4. Live pixel fallback for text color (caret-adjacent strokes -> background-adaptive ink)
    if (!style.hasTextColor) {
        if (hasCaretRect) {
            constexpr int kStripW   = 96;
            constexpr int kCaretOff = 60; // sample more to the left of caret where user just typed!
            const int stripH = std::clamp<int>(static_cast<int>(std::lround(caretHeightPx)), 18, 72);
            std::vector<uint32_t> strip;
            if (CaptureScreenRect32(caretPt.x - kCaretOff, caretPt.y - stripH / 2, kStripW, stripH, strip)) {
                style.bgRgb = ComputeDominantBgRgbFromPatch(strip.data(), kStripW, stripH, kCaretOff, 2);
                uint32_t fgRgb = 0;
                if (ExtractForegroundTextColorFromPatch(strip.data(), kStripW, stripH, style.bgRgb, kCaretOff, 2, fgRgb)) {
                    style.textRgb      = fgRgb;
                    style.hasTextColor = true;
                    colorSrc           = L"caret_stroke_sample";
                }
            }
        } else {
            const LONG w = fgRect.right - fgRect.left;
            const LONG h = fgRect.bottom - fgRect.top;
            const int sampleX = static_cast<int>(fgRect.left + w * 0.62);
            const int sampleY = static_cast<int>(fgRect.top  + h * 0.45);
            std::vector<uint32_t> patch;
            if (CaptureScreenRect32(sampleX - 16, sampleY - 16, 33, 33, patch)) {
                style.bgRgb = ComputeDominantBgRgbFromPatch(patch.data(), 33, 33, -1, -1);
            }
        }
        if (!style.hasTextColor) {
            style.textRgb = ComputeAdaptiveGlyphInkRgbForBackground(style.bgRgb);
            colorSrc = L"bg_adaptive";
        }
    }

    // 5. Font-size fallback from caret pixel height / DPI / Zoom
    if (!style.hasFontSize) {
        if (hasCaretRect && caretHeightPx >= 8.0 && caretHeightPx <= 400.0) {
            double dpiScale = 1.0;
            if (const UINT dpi = GetDpiForWindow(fg); dpi >= 96u && dpi <= 480u) {
                dpiScale = static_cast<double>(dpi) / 96.0;
            }
            const double zoom  = (zoomScale > 0.0) ? zoomScale : 1.0;
            const double estPt = caretHeightPx / (dpiScale * zoom * (96.0 / 72.0) * 1.18);
            style.fontSizePt   = std::clamp(std::round(estPt * 2.0) / 2.0, 6.0, 400.0);
            sizeSrc            = L"caret_height_est";
        } else {
            style.fontSizePt = 11.0;
            sizeSrc          = L"default_11pt";
        }
    }

    LogMessage(L"MacInput",
        L"Google Docs style detected: textRgb=#%06X (%s), fontSize=%.1fpt (%s).",
        style.textRgb, colorSrc, style.fontSizePt, sizeSrc);
    return style;
}

// Checks whether Google Docs' image-context toolbar appeared (confirming the pasted PNG is selected!).
bool ProbeGoogleDocsImageSelected(
    IUIAutomation* uia,
    IUIAutomationElement* docsRoot,
    IUIAutomationElement** outImageOptionsBtn)
{
    if (outImageOptionsBtn) *outImageOptionsBtn = nullptr;
    if (!uia || !docsRoot) return false;

    bool foundSelected = false;
    VARIANT vTb{};
    vTb.vt   = VT_I4;
    vTb.lVal = UIA_ToolBarControlTypeId;
    IUIAutomationCondition* condTb = nullptr;
    if (FAILED(uia->CreatePropertyCondition(UIA_ControlTypePropertyId, vTb, &condTb)) || !condTb) {
        return false;
    }

    VARIANT vBtn{};
    vBtn.vt   = VT_I4;
    vBtn.lVal = UIA_ButtonControlTypeId;
    IUIAutomationCondition* condBtn = nullptr;
    if (SUCCEEDED(uia->CreatePropertyCondition(UIA_ControlTypePropertyId, vBtn, &condBtn)) && condBtn) {
        IUIAutomationElementArray* toolbars = nullptr;
        if (SUCCEEDED(docsRoot->FindAll(TreeScope_Descendants, condTb, &toolbars)) && toolbars) {
            int tbCount = 0;
            toolbars->get_Length(&tbCount);
            for (int t = 0; t < tbCount && t < 10; ++t) {
                IUIAutomationElement* tb = nullptr;
                if (FAILED(toolbars->GetElement(t, &tb)) || !tb) continue;
                IUIAutomationElementArray* btns = nullptr;
                if (SUCCEEDED(tb->FindAll(TreeScope_Descendants, condBtn, &btns)) && btns) {
                    int n = 0;
                    btns->get_Length(&n);
                    for (int i = 0; i < n && i < 120; ++i) {
                        IUIAutomationElement* b = nullptr;
                        if (FAILED(btns->GetElement(i, &b)) || !b) continue;
                        if (IsUiaElementEnabledAndVisible(b)) {
                            const std::wstring name = GetUiaElementName(b);
                            if (IsGoogleDocsImageSelectedToolbarButtonName(name)) {
                                foundSelected = true;
                                if (outImageOptionsBtn && !*outImageOptionsBtn && IsGoogleDocsImageOptionsButtonName(name)) {
                                    *outImageOptionsBtn = b;
                                    (*outImageOptionsBtn)->AddRef();
                                }
                            }
                        }
                        b->Release();
                        if (foundSelected && (!outImageOptionsBtn || *outImageOptionsBtn)) break;
                    }
                    btns->Release();
                }
                tb->Release();
                if (foundSelected && (!outImageOptionsBtn || *outImageOptionsBtn)) break;
            }
            toolbars->Release();
        }
        condBtn->Release();
    }
    condTb->Release();
    return foundSelected;
}

struct GoogleDocsImageSidebarControls {
    IUIAutomationElement* heightElem       = nullptr;
    IUIAutomationElement* sizeHeaderElem   = nullptr;
    IUIAutomationElement* lockAspectElem   = nullptr;
    IUIAutomationElement* sidebarCloseElem = nullptr;
    std::wstring          heightUnitHint;

    void ReleaseAll() noexcept {
        if (heightElem)       { heightElem->Release();       heightElem = nullptr; }
        if (sizeHeaderElem)   { sizeHeaderElem->Release();   sizeHeaderElem = nullptr; }
        if (lockAspectElem)   { lockAspectElem->Release();   lockAspectElem = nullptr; }
        if (sidebarCloseElem) { sidebarCloseElem->Release(); sidebarCloseElem = nullptr; }
        heightUnitHint.clear();
    }
    ~GoogleDocsImageSidebarControls() { ReleaseAll(); }
};

void FindGoogleDocsImageSidebarControls(
    IUIAutomation* uia,
    IUIAutomationElement* docsRoot,
    const RECT& fgRect,
    GoogleDocsImageSidebarControls& out)
{
    out.ReleaseAll();
    if (!uia || !docsRoot) return;

    const LONG fgW       = fgRect.right - fgRect.left;
    const LONG minRightX = fgRect.left + (fgW * 45) / 100;
    const LONG minTopY   = fgRect.top + 80;

    auto makeCtCond = [&](CONTROLTYPEID ct) -> IUIAutomationCondition* {
        VARIANT v{};
        v.vt   = VT_I4;
        v.lVal = ct;
        IUIAutomationCondition* c = nullptr;
        uia->CreatePropertyCondition(UIA_ControlTypePropertyId, v, &c);
        return c;
    };

    std::vector<IUIAutomationCondition*> condList;
    for (CONTROLTYPEID ct : {
            UIA_EditControlTypeId, UIA_SpinnerControlTypeId,
            UIA_ButtonControlTypeId, UIA_TabItemControlTypeId,
            UIA_TreeItemControlTypeId, UIA_CheckBoxControlTypeId }) {
        if (auto* c = makeCtCond(ct)) condList.push_back(c);
    }
    IUIAutomationCondition* condAll = nullptr;
    if (!condList.empty()) {
        SAFEARRAY* sa = SafeArrayCreateVector(VT_UNKNOWN, 0, static_cast<ULONG>(condList.size()));
        if (sa) {
            for (LONG idx = 0; idx < static_cast<LONG>(condList.size()); ++idx) {
                IUnknown* pUnk = condList[static_cast<size_t>(idx)];
                SafeArrayPutElement(sa, &idx, pUnk);
            }
            uia->CreateOrConditionFromArray(sa, &condAll);
            SafeArrayDestroy(sa);
        }
    }
    for (auto* c : condList) c->Release();
    if (!condAll) return;

    struct CloseCandidate {
        IUIAutomationElement* elem = nullptr;
        RECT                  rc{};
    };
    std::vector<CloseCandidate> closeCandidates;
    RECT anchorRc{};
    bool hasAnchor = false;
    RECT heightRc{};
    bool hasHeightRc = false;

    IUIAutomationElementArray* elems = nullptr;
    if (SUCCEEDED(docsRoot->FindAll(TreeScope_Descendants, condAll, &elems)) && elems) {
        int n = 0;
        elems->get_Length(&n);
        for (int i = 0; i < n && i < 600; ++i) {
            IUIAutomationElement* el = nullptr;
            if (FAILED(elems->GetElement(i, &el)) || !el) continue;
            RECT rc{};
            if (!IsUiaElementEnabledAndVisible(el) || !GetUiaElementRect(el, rc) ||
                rc.left < minRightX || rc.top < minTopY) {
                el->Release();
                continue;
            }

            CONTROLTYPEID ct = 0;
            el->get_CurrentControlType(&ct);
            const std::wstring name = GetUiaElementName(el);

            if (!out.heightElem &&
                (ct == UIA_EditControlTypeId || ct == UIA_SpinnerControlTypeId) &&
                IsGoogleDocsImageHeightInputName(name))
            {
                out.heightElem = el;
                out.heightElem->AddRef();
                heightRc    = rc;
                hasHeightRc = true;
                if (!hasAnchor) { anchorRc = rc; hasAnchor = true; }
            } else if (!out.sizeHeaderElem &&
                       (ct == UIA_ButtonControlTypeId || ct == UIA_TabItemControlTypeId || ct == UIA_TreeItemControlTypeId) &&
                       IsGoogleDocsSizeAndRotationHeaderName(name))
            {
                out.sizeHeaderElem = el;
                out.sizeHeaderElem->AddRef();
                anchorRc  = rc;
                hasAnchor = true;
            } else if (!out.lockAspectElem &&
                       ct == UIA_CheckBoxControlTypeId &&
                       IsGoogleDocsLockAspectRatioName(name))
            {
                out.lockAspectElem = el;
                out.lockAspectElem->AddRef();
            } else if (ct == UIA_ButtonControlTypeId && IsGoogleDocsSidebarCloseButtonName(name)) {
                el->AddRef();
                closeCandidates.push_back(CloseCandidate{ el, rc });
            }
            el->Release();
        }
        elems->Release();
    }
    condAll->Release();

    // Only pick a Close button strictly inside the Image Options sidebar header directly above `anchorRc`!
    if (hasAnchor) {
        LONG bestDist = 1000000;
        for (auto& cand : closeCandidates) {
            const LONG dy = anchorRc.top - cand.rc.top;
            if (cand.rc.left >= anchorRc.left - 48 && dy >= -48 && dy <= 480) {
                const LONG score = std::abs(dy);
                if (score < bestDist) {
                    bestDist = score;
                    if (out.sidebarCloseElem) out.sidebarCloseElem->Release();
                    out.sidebarCloseElem = cand.elem;
                    out.sidebarCloseElem->AddRef();
                }
            }
        }
    }
    for (auto& cand : closeCandidates) cand.elem->Release();

    // Look for adjacent unit label ("cm" / "in") right next to `heightElem` inside its parent container.
    if (out.heightElem && hasHeightRc) {
        IUIAutomationTreeWalker* walker = nullptr;
        if (SUCCEEDED(uia->get_ControlViewWalker(&walker)) && walker) {
            IUIAutomationElement* parent = nullptr;
            if (SUCCEEDED(walker->GetParentElement(out.heightElem, &parent)) && parent) {
                VARIANT vTxt{};
                vTxt.vt   = VT_I4;
                vTxt.lVal = UIA_TextControlTypeId;
                IUIAutomationCondition* condTxt = nullptr;
                if (SUCCEEDED(uia->CreatePropertyCondition(UIA_ControlTypePropertyId, vTxt, &condTxt)) && condTxt) {
                    IUIAutomationElementArray* txts = nullptr;
                    if (SUCCEEDED(parent->FindAll(TreeScope_Descendants, condTxt, &txts)) && txts) {
                        int tn = 0;
                        txts->get_Length(&tn);
                        for (int ti = 0; ti < tn && ti < 24; ++ti) {
                            IUIAutomationElement* te = nullptr;
                            if (FAILED(txts->GetElement(ti, &te)) || !te) continue;
                            RECT trc{};
                            if (GetUiaElementRect(te, trc) &&
                                trc.left >= heightRc.left - 48 && trc.left <= heightRc.right + 180 &&
                                std::abs(((trc.top + trc.bottom) / 2) - ((heightRc.top + heightRc.bottom) / 2)) <= 64)
                            {
                                const std::wstring tnStr = GetUiaElementName(te);
                                if (!tnStr.empty()) {
                                    out.heightUnitHint += L" ";
                                    out.heightUnitHint += tnStr;
                                }
                            }
                            te->Release();
                        }
                        txts->Release();
                    }
                    condTxt->Release();
                }
                parent->Release();
            }
            walker->Release();
        }
    }
}

void SendSingleChord(WORD mod1, WORD mod2, WORD vk, bool vkExtended = false) {
    std::vector<INPUT> ins;
    ins.reserve(6);
    if (mod1) AppendKeyInput(ins, mod1, false, false);
    if (mod2) AppendKeyInput(ins, mod2, false, false);
    AppendKeyInput(ins, vk, false, vkExtended);
    AppendKeyInput(ins, vk, true,  vkExtended);
    if (mod2) AppendKeyInput(ins, mod2, true, false);
    if (mod1) AppendKeyInput(ins, mod1, true, false);
    SendInput(static_cast<UINT>(ins.size()), ins.data(), sizeof(INPUT));
}

void InvokeOrExpandUiaElement(IUIAutomationElement* elem) {
    if (!elem) return;
    IUIAutomationExpandCollapsePattern* ecp = nullptr;
    if (SUCCEEDED(elem->GetCurrentPatternAs(UIA_ExpandCollapsePatternId, IID_PPV_ARGS(&ecp))) && ecp) {
        ExpandCollapseState st = ExpandCollapseState_Collapsed;
        if (SUCCEEDED(ecp->get_CurrentExpandCollapseState(&st)) && st == ExpandCollapseState_Collapsed) {
            ecp->Expand();
            ecp->Release();
            return;
        }
        ecp->Release();
    }
    IUIAutomationInvokePattern* inv = nullptr;
    if (SUCCEEDED(elem->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&inv))) && inv) {
        inv->Invoke();
        inv->Release();
        return;
    }
    IUIAutomationTogglePattern* tog = nullptr;
    if (SUCCEEDED(elem->GetCurrentPatternAs(UIA_TogglePatternId, IID_PPV_ARGS(&tog))) && tog) {
        tog->Toggle();
        tog->Release();
    }
}

bool VerifyFocusInsideHeightInput(IUIAutomation* uia, IUIAutomationElement* heightElem) {
    if (!uia || !heightElem) return false;
    IUIAutomationElement* cur = nullptr;
    if (FAILED(uia->GetFocusedElement(&cur)) || !cur) return false;
    BOOL same = FALSE;
    bool ok = (SUCCEEDED(uia->CompareElements(cur, heightElem, &same)) && same);
    if (!ok) {
        CONTROLTYPEID ct = 0;
        cur->get_CurrentControlType(&ct);
        if (ct == UIA_EditControlTypeId || ct == UIA_SpinnerControlTypeId) {
            ok = IsGoogleDocsImageHeightInputName(GetUiaElementName(cur));
        }
    }
    cur->Release();
    return ok;
}

// Automatically resizes the freshly pasted full-resolution 2^n PNG inside Google Docs to exact
// `displayHeightPt` (current font size) via Google Docs' Image Options -> Size & rotation -> Height,
// preserving 100% of the underlying high-resolution pixel asset!
bool AutoResizeJustPastedGoogleDocsImage(
    IUIAutomation* uia,
    HWND fg,
    IUIAutomationElement* docFocusElem,
    uint32_t pngWidthPx,
    uint32_t pngHeightPx,
    double displayHeightPt,
    const std::function<void()>& ensureClipboardRestored)
{
    if (!uia || !fg || !IsWindow(fg) || !(displayHeightPt > 0.0)) return false;

    auto stillInDocs = [&]() noexcept -> bool {
        return IsWindow(fg) && GetForegroundWindow() == fg;
    };

    RECT fgRect{};
    if (!GetWindowRect(fg, &fgRect)) return false;

    IUIAutomationElement* docsRoot = FindGoogleDocsDocumentRoot(uia, fg, docFocusElem);
    if (!docsRoot) return false;

    // 1. Check whether Image Options sidebar was already open before we touch it
    GoogleDocsImageSidebarControls preSidebar;
    FindGoogleDocsImageSidebarControls(uia, docsRoot, fgRect, preSidebar);
    const bool sidebarWasOpen = (preSidebar.heightElem != nullptr || preSidebar.sizeHeaderElem != nullptr);
    preSidebar.ReleaseAll();

    // 2. Wait for Google Docs to finish inserting the pasted PNG, then select it via Shift+Left and
    //    verify via UIA that the image-context toolbar actually appeared (never selects plain text!).
    Sleep(220);
    IUIAutomationElement* imgOptBtn = nullptr;
    bool imageSelected = false;

    for (int attempt = 0; attempt < 7; ++attempt) {
        if (!stillInDocs()) {
            ensureClipboardRestored();
            docsRoot->Release();
            return false;
        }
        SendSingleChord(VK_LSHIFT, 0, VK_LEFT, true);
        Sleep(65);
        if (ProbeGoogleDocsImageSelected(uia, docsRoot, &imgOptBtn)) {
            imageSelected = true;
            break;
        }
        // Not inserted yet -> immediately restore caret to the right so text is never left selected!
        SendSingleChord(0, 0, VK_RIGHT, true);
        if (attempt == 1) {
            ensureClipboardRestored();
        }
        Sleep(130);
    }

    ensureClipboardRestored();
    if (!imageSelected) {
        if (imgOptBtn) imgOptBtn->Release();
        docsRoot->Release();
        return false;
    }

    // 3. Open the Image Options sidebar (prefer zero-keystroke UIA Invoke on 'Image options', fallback Ctrl+Alt+Y)
    GoogleDocsImageSidebarControls sb;
    FindGoogleDocsImageSidebarControls(uia, docsRoot, fgRect, sb);
    if (!sb.heightElem && !sb.sizeHeaderElem && stillInDocs()) {
        if (imgOptBtn) {
            InvokeOrExpandUiaElement(imgOptBtn);
            Sleep(130);
            FindGoogleDocsImageSidebarControls(uia, docsRoot, fgRect, sb);
        }
        if (!sb.heightElem && !sb.sizeHeaderElem && stillInDocs()) {
            // Ctrl+Alt+Y universally opens Google Docs' right-hand Image Options sidebar at any window width/locale!
            SendSingleChord(VK_LCONTROL, VK_LMENU, static_cast<WORD>('Y'), false);
            for (int w = 0; w < 9; ++w) {
                Sleep(50);
                if (!stillInDocs()) break;
                FindGoogleDocsImageSidebarControls(uia, docsRoot, fgRect, sb);
                if (sb.heightElem || sb.sizeHeaderElem) break;
            }
        }
    }
    if (imgOptBtn) {
        imgOptBtn->Release();
        imgOptBtn = nullptr;
    }

    // 4. Expand 'Size & rotation' accordion if Height input is currently collapsed
    if (!sb.heightElem && sb.sizeHeaderElem && stillInDocs()) {
        InvokeOrExpandUiaElement(sb.sizeHeaderElem);
        for (int w = 0; w < 8; ++w) {
            Sleep(45);
            if (!stillInDocs()) break;
            FindGoogleDocsImageSidebarControls(uia, docsRoot, fgRect, sb);
            if (sb.heightElem) break;
        }
    }

    bool resized = false;
    if (sb.heightElem && stillInDocs()) {
        // Ensure 'Lock aspect ratio' is ON so width scales proportionally with exact height!
        if (sb.lockAspectElem) {
            IUIAutomationTogglePattern* tog = nullptr;
            if (SUCCEEDED(sb.lockAspectElem->GetCurrentPatternAs(UIA_TogglePatternId, IID_PPV_ARGS(&tog))) && tog) {
                ToggleState st = ToggleState_On;
                if (SUCCEEDED(tog->get_CurrentToggleState(&st)) && st == ToggleState_Off) {
                    tog->Toggle();
                    Sleep(25);
                }
                tog->Release();
            }
        }

        const std::wstring curValStr = GetUiaElementValue(sb.heightElem);
        const std::wstring hintText  =
            GetUiaElementName(sb.heightElem) + L" " +
            GetUiaElementHelpText(sb.heightElem) + L" " +
            curValStr + L" " + sb.heightUnitHint;
        // Parse positive decimal value from the Height box (accepts values like "0.33", "2.67", "6.50", "16.51", "16,51")
        double existingVal = 0.0;
        {
            size_t pi = 0;
            while (pi < curValStr.size() && !(curValStr[pi] >= L'0' && curValStr[pi] <= L'9')) ++pi;
            if (pi < curValStr.size()) {
                double v = 0.0;
                while (pi < curValStr.size() && curValStr[pi] >= L'0' && curValStr[pi] <= L'9') {
                    v = v * 10.0 + static_cast<double>(curValStr[pi] - L'0');
                    ++pi;
                }
                if (pi < curValStr.size() && (curValStr[pi] == L'.' || curValStr[pi] == L',')) {
                    ++pi;
                    double frac = 0.1;
                    while (pi < curValStr.size() && curValStr[pi] >= L'0' && curValStr[pi] <= L'9') {
                        v += static_cast<double>(curValStr[pi] - L'0') * frac;
                        frac *= 0.1;
                        ++pi;
                    }
                }
                existingVal = v;
            }
        }
        const GoogleDocsSizeUnit unit =
            DetectGoogleDocsImageHeightUnit(hintText, existingVal, pngWidthPx, pngHeightPx);
        const bool useComma =
            (curValStr.find(L',') != std::wstring::npos && curValStr.find(L'.') == std::wstring::npos);
        const std::wstring targetStr = FormatGoogleDocsTargetHeightValue(displayHeightPt, unit, useComma);

        // Verify focus actually landed inside the numeric Height input BEFORE sending Ctrl+A + digits + Enter!
        bool focusedHeight = false;
        for (int f = 0; f < 2 && stillInDocs(); ++f) {
            sb.heightElem->SetFocus();
            Sleep(30);
            if (VerifyFocusInsideHeightInput(uia, sb.heightElem)) {
                focusedHeight = true;
                break;
            }
        }

        if (focusedHeight && stillInDocs()) {
            std::vector<INPUT> ins;
            ins.reserve(8 + targetStr.size() * 2u);
            AppendKeyInput(ins, VK_LCONTROL, false, false);
            AppendKeyInput(ins, static_cast<WORD>('A'), false, false);
            AppendKeyInput(ins, static_cast<WORD>('A'), true,  false);
            AppendKeyInput(ins, VK_LCONTROL, true,  false);
            for (wchar_t ch : targetStr) {
                AppendUnicodeInput(ins, ch);
            }
            AppendKeyInput(ins, VK_RETURN, false, false);
            AppendKeyInput(ins, VK_RETURN, true,  false);
            SendInput(static_cast<UINT>(ins.size()), ins.data(), sizeof(INPUT));
            Sleep(75);
            resized = true;
            LogMessage(L"MacInput",
                L"Google Docs inline image resized to %s (%s) matching %.1fpt while preserving %ux%upx PNG.",
                targetStr.c_str(),
                (unit == GoogleDocsSizeUnit::Inches) ? L"in" : L"cm",
                displayHeightPt, pngWidthPx, pngHeightPx);
        }
    }

    // 5. Close Image Options sidebar ONLY if it was closed before, restore focus to Google Docs editor,
    //    and deselect image with Right so the blinking text caret sits cleanly right after the inline symbol!
    if (!sidebarWasOpen && sb.sidebarCloseElem && stillInDocs()) {
        InvokeOrExpandUiaElement(sb.sidebarCloseElem);
        Sleep(35);
    }
    if (stillInDocs()) {
        if (docFocusElem) {
            docFocusElem->SetFocus();
            Sleep(25);
        } else if (sidebarWasOpen && resized) {
            SendSingleChord(0, 0, VK_ESCAPE, false);
            Sleep(25);
        }
        SendSingleChord(0, 0, VK_RIGHT, true);
    }

    sb.ReleaseAll();
    docsRoot->Release();
    return resized;
}

// ============================================================================
// Google Docs Transparent PNG Paste Fallback
// Rasterizes BuildAppleLogoGlyph() / special symbol at 256px -> 16px body-height
// transparent PNG, loads into Windows clipboard WITH Windows 11 Clipboard History &
// Cloud Clipboard exclusion formats, sends Ctrl+V, and restores the original clipboard!
// ============================================================================
struct SavedClipboardSlot {
    UINT                 format = 0;
    std::vector<uint8_t> bytes;
};

bool IsSafeHGlobalClipboardFormat(UINT fmt) noexcept {
    // Skip GDI/handle-backed formats (HBITMAP/HPALETTE/HENHMETAFILE/HMETAFILEPICT) and owner-display formats
    switch (fmt) {
        case CF_BITMAP:
        case CF_PALETTE:
        case CF_METAFILEPICT:
        case CF_ENHMETAFILE:
        case CF_OWNERDISPLAY:
        case CF_DSPBITMAP:
        case CF_DSPMETAFILEPICT:
        case CF_DSPENHMETAFILE:
            return false;
        default:
            return true;
    }
}

bool OpenClipboardWithRetry() noexcept {
    for (int i = 0; i < 6; ++i) {
        if (OpenClipboard(nullptr)) return true;
        Sleep(12);
    }
    return false;
}

void SetClipboardDwordFormat(UINT fmt, DWORD val) noexcept {
    if (fmt == 0) return;
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD));
    if (!hMem) return;
    if (void* p = GlobalLock(hMem)) {
        std::memcpy(p, &val, sizeof(DWORD));
        GlobalUnlock(hMem);
        if (!SetClipboardData(fmt, hMem)) {
            GlobalFree(hMem);
        }
    } else {
        GlobalFree(hMem);
    }
}

void SetClipboardBytesFormat(UINT fmt, const uint8_t* data, size_t len) noexcept {
    if (fmt == 0 || !data || len == 0) return;
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, len);
    if (!hMem) return;
    if (void* p = GlobalLock(hMem)) {
        std::memcpy(p, data, len);
        GlobalUnlock(hMem);
        if (!SetClipboardData(fmt, hMem)) {
            GlobalFree(hMem);
        }
    } else {
        GlobalFree(hMem);
    }
}

void ApplyWin11ClipboardHistoryExclusion() noexcept {
    static const UINT cfExcludeMonitor = RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
    static const UINT cfCanHistory     = RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");
    static const UINT cfCanCloud       = RegisterClipboardFormatW(L"CanUploadToCloudClipboard");
    SetClipboardDwordFormat(cfExcludeMonitor, 1u);
    SetClipboardDwordFormat(cfCanHistory,     0u);
    SetClipboardDwordFormat(cfCanCloud,       0u);
}

bool TryPasteTransparentPngInGoogleDocs(
    IUIAutomation* uia,
    const InputWorkItem& item,
    const std::wstring& fgProcLower,
    const std::atomic<bool>& physLShiftDown,
    const std::atomic<bool>& physRShiftDown)
{
    if (!item.googleDocsPngPaste || !IsGoogleDocsPngFallbackCodepoint(static_cast<uint32_t>(item.unicodeChar))) {
        return false;
    }

    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    wchar_t titleBuf[512]{};
    const int titleLen = GetWindowTextW(fg, titleBuf, _countof(titleBuf));
    if (titleLen <= 0) return false;

    std::wstring procLower = fgProcLower;
    if (procLower.empty()) {
        DWORD fgPid = 0;
        GetWindowThreadProcessId(fg, &fgPid);
        if (fgPid > 4) {
            std::wstring fullPath;
            GetProcessFullImagePath(fgPid, fullPath, &procLower);
        }
    }
    if (!IsGoogleDocsWindowTitleAndProc(procLower, std::wstring(titleBuf, static_cast<size_t>(titleLen)))) {
        return false;
    }

    // 1. Detect exact current text color (Toolbar swatch / UIA / caret-adjacent strokes / adaptive bg)
    //    and exact current font size in pt (Toolbar Font size / UIA / caret height / 11pt default),
    //    then rasterize a full 2^n resolution transparent PNG (default 2048px) with matching ink & pHYs DPI!
    IUIAutomationElement* docFocusElem = nullptr;
    const GoogleDocsTextStyle style = DetectGoogleDocsTextStyle(uia, fg, &docFocusElem);
    const uint32_t pngSizePx = NormalizeGoogleDocsPngSizePx(item.googleDocsPngSize);

    std::vector<uint8_t> pngBytes;
    uint32_t pngW = 0, pngH = 0;
    if (!RenderMacSpecialCharToTransparentPng(
            static_cast<uint32_t>(item.unicodeChar),
            pngSizePx,
            style.textRgb,
            pngBytes,
            &pngW,
            &pngH,
            style.fontSizePt) ||
        pngBytes.empty())
    {
        if (docFocusElem) docFocusElem->Release();
        return false;
    }

    // 2. Snapshot current clipboard formats safely (excluding our own Win11 exclusion markers & GDI handles)
    static const UINT cfPng            = RegisterClipboardFormatW(L"PNG");
    static const UINT cfExcludeMonitor = RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
    static const UINT cfCanHistory     = RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");
    static const UINT cfCanCloud       = RegisterClipboardFormatW(L"CanUploadToCloudClipboard");
    if (cfPng == 0) {
        if (docFocusElem) docFocusElem->Release();
        return false;
    }

    std::vector<SavedClipboardSlot> saved;
    if (!OpenClipboardWithRetry()) {
        if (docFocusElem) docFocusElem->Release();
        return false;
    }

    UINT fmt = 0;
    size_t totalSavedBytes = 0;
    constexpr size_t kMaxRestoreBudget = 8u * 1024u * 1024u;
    while ((fmt = EnumClipboardFormats(fmt)) != 0) {
        if (!IsSafeHGlobalClipboardFormat(fmt)) continue;
        if (fmt == cfExcludeMonitor || fmt == cfCanHistory || fmt == cfCanCloud) continue;
        // Skip private/registered delayed-render or overly large slots safely
        HANDLE hData = GetClipboardData(fmt);
        if (!hData) continue;
        SIZE_T sz = GlobalSize(hData);
        if (sz == 0 || sz > 4u * 1024u * 1024u || (totalSavedBytes + sz) > kMaxRestoreBudget) continue;
        if (const void* ptr = GlobalLock(hData)) {
            SavedClipboardSlot slot{};
            slot.format = fmt;
            slot.bytes.resize(sz);
            std::memcpy(slot.bytes.data(), ptr, sz);
            GlobalUnlock(hData);
            totalSavedBytes += sz;
            saved.push_back(std::move(slot));
        }
    }

    // 3. Load transparent PNG + Windows 11 Clipboard History & Cloud Sync exclusion flags
    EmptyClipboard();
    SetClipboardBytesFormat(cfPng, pngBytes.data(), pngBytes.size());
    ApplyWin11ClipboardHistoryExclusion();
    CloseClipboard();

    const DWORD seqAfterLoad = GetClipboardSequenceNumber();
    bool clipboardRestored = false;
    auto ensureClipboardRestored = [&]() {
        if (clipboardRestored) return;
        clipboardRestored = true;
        if (GetClipboardSequenceNumber() == seqAfterLoad) {
            if (OpenClipboardWithRetry()) {
                EmptyClipboard();
                for (const auto& slot : saved) {
                    SetClipboardBytesFormat(slot.format, slot.bytes.data(), slot.bytes.size());
                }
                // Mark restoration with Win11 history exclusion so restoring previous text never duplicates Win+V entries
                ApplyWin11ClipboardHistoryExclusion();
                CloseClipboard();
            }
        }
    };

    // 4. Release held trigger modifier (and Shift if held so Ctrl+Shift+V plain-text paste isn't triggered!) -> Ctrl+V
    //    Keep Shift logically released until post-paste resize completes so Ctrl+A / Enter / Right stay unpolluted!
    std::vector<INPUT> inputs;
    inputs.reserve(16);
    AppendReleaseTriggerModifiers(inputs, item);
    if (item.lShiftHeld) AppendKeyInput(inputs, VK_LSHIFT, true, false);
    if (item.rShiftHeld) AppendKeyInput(inputs, VK_RSHIFT, true, true);
    AppendKeyInput(inputs, VK_LCONTROL, false, false);
    AppendKeyInput(inputs, static_cast<WORD>('V'), false, false);
    AppendKeyInput(inputs, static_cast<WORD>('V'), true, false);
    AppendKeyInput(inputs, VK_LCONTROL, true, false);
    SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));

    // 5. Resize the just-pasted full-resolution 2^n PNG inline to exact current font size (`style.fontSizePt`)
    //    while preserving 100% of its pixel resolution, and restore original clipboard cleanly!
    if (uia) {
        AutoResizeJustPastedGoogleDocsImage(
            uia, fg, docFocusElem, pngW, pngH, style.fontSizePt, ensureClipboardRestored);
    } else {
        Sleep(220);
    }
    ensureClipboardRestored();
    if (docFocusElem) {
        docFocusElem->Release();
        docFocusElem = nullptr;
    }

    // 6. Race-free Shift state restore for seamless consecutive Trigger+Shift+K () while user holds Shift!
    auto restoreShiftIfStillHeld = [](bool wasHeld, const std::atomic<bool>& physDown, WORD vk, bool ext) {
        if (!wasHeld || !physDown.load(std::memory_order_acquire)) return;
        std::vector<INPUT> down;
        AppendKeyInput(down, vk, false, ext);
        SendInput(static_cast<UINT>(down.size()), down.data(), sizeof(INPUT));
        if (!physDown.load(std::memory_order_acquire)) {
            std::vector<INPUT> up;
            AppendKeyInput(up, vk, true, ext);
            SendInput(static_cast<UINT>(up.size()), up.data(), sizeof(INPUT));
        }
    };
    restoreShiftIfStillHeld(item.lShiftHeld, physLShiftDown, VK_LSHIFT, false);
    restoreShiftIfStillHeld(item.rShiftHeld, physRShiftDown, VK_RSHIFT, true);
    return true;
}

void GetSubwordKeyVk(SubwordAction act, WORD& outVk, bool& outExtended) noexcept {
    switch (act) {
        case SubwordAction::MoveLeft:       outVk = VK_LEFT;   outExtended = true;  break;
        case SubwordAction::MoveRight:      outVk = VK_RIGHT;  outExtended = true;  break;
        case SubwordAction::DeleteBackward: outVk = VK_BACK;   outExtended = false; break;
        case SubwordAction::DeleteForward:  outVk = VK_DELETE; outExtended = true;  break;
        default:                            outVk = VK_LEFT;   outExtended = true;  break;
    }
}

void SendCtrlWordFallback(const InputWorkItem& item) {
    std::vector<INPUT> inputs;
    inputs.reserve(14);
    AppendReleaseTriggerModifiers(inputs, item);

    WORD vk = VK_LEFT;
    bool ext = true;
    GetSubwordKeyVk(item.subwordAction, vk, ext);
    AppendKeyInput(inputs, VK_LCONTROL, false, false);
    AppendKeyInput(inputs, vk, false, ext);
    AppendKeyInput(inputs, vk, true, ext);
    AppendKeyInput(inputs, VK_LCONTROL, true, false);

    SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
}

void SendOriginalPassthroughReplay(const InputWorkItem& item) {
    std::vector<INPUT> inputs;
    inputs.reserve(16);
    if (item.revertPromotedCapsLock) {
        AppendKeyInput(inputs, VK_CAPITAL, true,  false);
        AppendKeyInput(inputs, VK_CAPITAL, false, false);
        AppendKeyInput(inputs, VK_CAPITAL, true,  false);
    }
    WORD vk = VK_LEFT;
    bool ext = true;
    GetSubwordKeyVk(item.subwordAction, vk, ext);
    const bool rePressLAlt  = item.hadSuppressedLAlt  || item.releaseLAlt;
    const bool rePressRAlt  = item.hadSuppressedRAlt  || item.releaseRAlt;
    const bool rePressLCtrl = item.hadSuppressedLCtrl || item.releaseLCtrl;
    const bool rePressRCtrl = item.hadSuppressedRCtrl || item.releaseRCtrl;

    if (rePressLAlt)  AppendKeyInput(inputs, VK_LMENU, false, false);
    if (rePressRAlt)  AppendKeyInput(inputs, VK_RMENU, false, true);
    if (rePressLCtrl) AppendKeyInput(inputs, VK_LCONTROL, false, false);
    if (rePressRCtrl) AppendKeyInput(inputs, VK_RCONTROL, false, true);

    AppendKeyInput(inputs, vk, false, ext);
    AppendKeyInput(inputs, vk, true, ext);

    if (rePressLAlt || rePressRAlt) {
        AppendKeyInput(inputs, kMenuMaskVk, false);
        AppendKeyInput(inputs, kMenuMaskVk, true);
    }
    if (rePressLAlt)  AppendKeyInput(inputs, VK_LMENU, true, false);
    if (rePressRAlt)  AppendKeyInput(inputs, VK_RMENU, true, true);
    if (rePressLCtrl) AppendKeyInput(inputs, VK_LCONTROL, true, false);
    if (rePressRCtrl) AppendKeyInput(inputs, VK_RCONTROL, true, true);

    SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
}

void SendArrowSteps(const InputWorkItem& item, size_t steps) {
    if (steps == 0) {
        FlushTriggerReleaseIfNeeded(item);
        return;
    }
    if (steps > 128u) steps = 128u;
    std::vector<INPUT> inputs;
    inputs.reserve(12 + steps * 2u);
    AppendReleaseTriggerModifiers(inputs, item);

    const WORD arrowVk = IsSubwordForwardAction(item.subwordAction) ? VK_RIGHT : VK_LEFT;
    for (size_t i = 0; i < steps; ++i) {
        AppendKeyInput(inputs, arrowVk, false, true);
        AppendKeyInput(inputs, arrowVk, true, true);
    }
    SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
}

void SendDirectDeleteKey(const InputWorkItem& item) {
    std::vector<INPUT> inputs;
    inputs.reserve(12);
    AppendReleaseTriggerModifiers(inputs, item);
    const bool forward = (item.subwordAction == SubwordAction::DeleteForward);
    const WORD delVk   = forward ? VK_DELETE : VK_BACK;
    AppendKeyInput(inputs, delVk, false, forward);
    AppendKeyInput(inputs, delVk, true, forward);
    SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
}

// Deletes `steps` characters directly with repeated VK_BACK (backward) or VK_DELETE (forward).
// Essential for console/terminal hosts (conhost.exe, Windows Terminal + cmd.exe, WSL/bash) where
// Shift+Arrow triggers terminal mark-mode selection or is ignored by ReadConsoleW cooked line edit!
void SendDirectDeleteSteps(const InputWorkItem& item, size_t steps) {
    if (steps == 0) {
        FlushTriggerReleaseIfNeeded(item);
        return;
    }
    if (steps > 128u) steps = 128u;
    std::vector<INPUT> inputs;
    inputs.reserve(12 + steps * 2u);
    AppendReleaseTriggerModifiers(inputs, item);

    const bool forward = (item.subwordAction == SubwordAction::DeleteForward);
    const WORD delVk   = forward ? VK_DELETE : VK_BACK;
    for (size_t i = 0; i < steps; ++i) {
        AppendKeyInput(inputs, delVk, false, forward);
        AppendKeyInput(inputs, delVk, true, forward);
    }
    SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
}

// Selects `steps` characters toward the subword boundary with Shift+Arrow, releases Shift,
// and deletes the selection atomically with VK_BACK (preserves native Undo & never triggers Shift+Del Cut!).
void SendSelectAndDeleteSubword(const InputWorkItem& item, size_t steps) {
    if (steps == 0) {
        FlushTriggerReleaseIfNeeded(item);
        return;
    }
    if (steps > 128u) steps = 128u;
    std::vector<INPUT> inputs;
    inputs.reserve(16 + steps * 2u);
    AppendReleaseTriggerModifiers(inputs, item);

    const WORD arrowVk = (item.subwordAction == SubwordAction::DeleteForward) ? VK_RIGHT : VK_LEFT;
    AppendKeyInput(inputs, VK_LSHIFT, false, false);
    for (size_t i = 0; i < steps; ++i) {
        AppendKeyInput(inputs, arrowVk, false, true);
        AppendKeyInput(inputs, arrowVk, true, true);
    }
    AppendKeyInput(inputs, VK_LSHIFT, true, false);
    AppendKeyInput(inputs, VK_BACK, false, false);
    AppendKeyInput(inputs, VK_BACK, true, false);

    SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
}

// Counts Unicode code points (arrow key steps) between two UTF-16 code unit indices.
size_t CountArrowStepsBetween(std::wstring_view text, size_t fromIdx, size_t toIdx) noexcept {
    if (fromIdx == toIdx) return 0;
    const size_t lo = std::min(fromIdx, toIdx);
    const size_t hi = std::min(std::max(fromIdx, toIdx), text.size());
    size_t steps = 0;
    size_t i = lo;
    while (i < hi) {
        const wchar_t w0 = text[i];
        if (w0 >= 0xD800u && w0 <= 0xDBFFu && (i + 1u) < hi) {
            const wchar_t w1 = text[i + 1u];
            if (w1 >= 0xDC00u && w1 <= 0xDFFFu) {
                i += 2u;
                ++steps;
                continue;
            }
        }
        ++i;
        ++steps;
    }
    return steps;
}

bool IsClassicWin32EditClass(HWND hwnd) noexcept {
    if (!hwnd || !IsWindow(hwnd)) return false;
    wchar_t cls[64]{};
    if (GetClassNameW(hwnd, cls, _countof(cls)) <= 0) return false;
    return _wcsicmp(cls, L"Edit") == 0;
}

bool IsScintillaClass(HWND hwnd) noexcept {
    if (!hwnd || !IsWindow(hwnd)) return false;
    wchar_t cls[64]{};
    const int n = GetClassNameW(hwnd, cls, _countof(cls));
    return n > 0 && IsScintillaWindowClassName(std::wstring_view(cls, static_cast<size_t>(n)));
}

// Pointer-free native Scintilla subword engine (Notepad++, SciTE, TortoiseGit, etc.):
// Works across x64/x86/ARM64 without VirtualAllocEx or DLL injection, supporting CamelCase,
// Acronyms, symbols, UTF-8 Korean/CJK/Emoji, Shift-selection, Backspace/Delete with native Undo,
// line-boundary crossing, ReadOnly guards, and multi-cursor editing!
bool TrySubwordViaScintilla(const InputWorkItem& item) {
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD fgTid = GetWindowThreadProcessId(fg, nullptr);
    if (!fgTid) return false;

    GUITHREADINFO gti{};
    gti.cbSize = sizeof(gti);
    if (!GetGUIThreadInfo(fgTid, &gti) || !gti.hwndFocus) return false;

    HWND hwndSci = gti.hwndFocus;
    if (!IsScintillaClass(hwndSci)) return false;

    constexpr UINT kSciGetCharAt          = 2007u;
    constexpr UINT kSciGetCurrentPos      = 2008u;
    constexpr UINT kSciGetAnchor          = 2009u;
    constexpr UINT kSciGotoPos            = 2025u;
    constexpr UINT kSciBeginUndoAction    = 2078u;
    constexpr UINT kSciEndUndoAction      = 2079u;
    constexpr UINT kSciGetLineEndPosition = 2136u;
    constexpr UINT kSciGetCodePage        = 2137u;
    constexpr UINT kSciGetReadOnly        = 2140u;
    constexpr UINT kSciLineFromPosition   = 2166u;
    constexpr UINT kSciPositionFromLine   = 2167u;
    constexpr UINT kSciScrollCaret        = 2169u;
    constexpr UINT kSciClear              = 2180u;
    constexpr UINT kSciGetTextLength      = 2183u;
    constexpr UINT kSciWordPartLeft       = 2390u;
    constexpr UINT kSciWordPartLeftExt    = 2391u;
    constexpr UINT kSciWordPartRight      = 2392u;
    constexpr UINT kSciWordPartRightExt   = 2393u;
    constexpr UINT kSciChooseCaretX       = 2399u;
    constexpr UINT kSciPositionBefore     = 2417u;
    constexpr UINT kSciPositionAfter      = 2418u;
    constexpr UINT kSciGetSelections      = 2570u;
    constexpr UINT kSciSetSelection       = 2572u;
    constexpr UINT kSciDeleteRange        = 2645u;
    constexpr UINT kSciGetSelectionEmpty  = 2650u;

    auto sendSci = [&](UINT msg, WPARAM wp, LPARAM lp, DWORD_PTR& out) noexcept -> bool {
        out = 0;
        return SendMessageTimeoutW(hwndSci, msg, wp, lp,
                                   SMTO_ABORTIFHUNG | SMTO_BLOCK, kEditTimeoutMs, &out) != 0;
    };

    DWORD_PTR caretRes = 0, anchorRes = 0, docLenRes = 0, selCountRes = 0;
    if (!sendSci(kSciGetCurrentPos, 0, 0, caretRes) ||
        !sendSci(kSciGetAnchor, 0, 0, anchorRes) ||
        !sendSci(kSciGetTextLength, 0, 0, docLenRes)) {
        return false;
    }

    FlushTriggerReleaseIfNeeded(item);

    const bool isDelete  = IsSubwordDeleteAction(item.subwordAction);
    const bool moveRight = IsSubwordForwardAction(item.subwordAction);
    const size_t caretByte  = static_cast<size_t>(caretRes);
    const size_t anchorByte = static_cast<size_t>(anchorRes);
    const size_t docLen     = static_cast<size_t>(docLenRes);

    // Multi-cursor / rectangular selection path: delegate cleanly to Scintilla's built-in multi-caret WORDPART commands
    if (sendSci(kSciGetSelections, 0, 0, selCountRes) && selCountRes > 1u) {
        DWORD_PTR dummy = 0;
        if (isDelete) {
            DWORD_PTR ro = 0;
            if (sendSci(kSciGetReadOnly, 0, 0, ro) && ro != 0) return true;
            DWORD_PTR selEmpty = 1;
            sendSci(kSciGetSelectionEmpty, 0, 0, selEmpty);
            sendSci(kSciBeginUndoAction, 0, 0, dummy);
            if (selEmpty != 0) {
                sendSci(moveRight ? kSciWordPartRightExt : kSciWordPartLeftExt, 0, 0, dummy);
            }
            sendSci(kSciClear, 0, 0, dummy);
            sendSci(kSciEndUndoAction, 0, 0, dummy);
            sendSci(kSciScrollCaret, 0, 0, dummy);
        } else {
            const UINT cmd = moveRight
                ? (item.shiftHeld ? kSciWordPartRightExt : kSciWordPartRight)
                : (item.shiftHeld ? kSciWordPartLeftExt  : kSciWordPartLeft);
            sendSci(cmd, 0, 0, dummy);
        }
        return true;
    }

    if (isDelete) {
        DWORD_PTR ro = 0;
        if (sendSci(kSciGetReadOnly, 0, 0, ro) && ro != 0) return true;
        if (caretByte != anchorByte) {
            DWORD_PTR dummy = 0;
            sendSci(kSciClear, 0, 0, dummy);
            sendSci(kSciScrollCaret, 0, 0, dummy);
            return true;
        }
    }

    DWORD_PTR lineRes = 0, lineStartRes = 0, lineEndRes = 0, cpRes = 0;
    if (!sendSci(kSciLineFromPosition, static_cast<WPARAM>(caretByte), 0, lineRes) ||
        !sendSci(kSciPositionFromLine, static_cast<WPARAM>(lineRes), 0, lineStartRes) ||
        !sendSci(kSciGetLineEndPosition, static_cast<WPARAM>(lineRes), 0, lineEndRes)) {
        return false;
    }
    sendSci(kSciGetCodePage, 0, 0, cpRes);
    const UINT cp = (cpRes == 0u) ? CP_ACP : static_cast<UINT>(cpRes);

    const size_t lineStart = static_cast<size_t>(lineStartRes);
    const size_t lineEnd   = std::min<size_t>(static_cast<size_t>(lineEndRes), docLen);

    auto applyTargetPos = [&](size_t targetByte) {
        DWORD_PTR dummy = 0;
        if (isDelete) {
            const size_t delStart = std::min(caretByte, targetByte);
            const size_t delLen   = (caretByte > targetByte) ? (caretByte - targetByte) : (targetByte - caretByte);
            if (delLen > 0u) {
                sendSci(kSciDeleteRange, static_cast<WPARAM>(delStart), static_cast<LPARAM>(delLen), dummy);
                sendSci(kSciScrollCaret, 0, 0, dummy);
            }
        } else if (item.shiftHeld) {
            sendSci(kSciSetSelection, static_cast<WPARAM>(targetByte), static_cast<LPARAM>(anchorByte), dummy);
            sendSci(kSciChooseCaretX, 0, 0, dummy);
            sendSci(kSciScrollCaret, 0, 0, dummy);
        } else {
            sendSci(kSciGotoPos, static_cast<WPARAM>(targetByte), 0, dummy);
        }
    };

    // Cross line boundaries cleanly (handles both CRLF and LF via SCI_POSITIONBEFORE/AFTER!)
    if (!moveRight && caretByte <= lineStart) {
        if (caretByte > 0u) {
            DWORD_PTR prevRes = 0;
            if (sendSci(kSciPositionBefore, static_cast<WPARAM>(caretByte), 0, prevRes)) {
                applyTargetPos(static_cast<size_t>(prevRes));
            }
        }
        return true;
    }
    if (moveRight && caretByte >= lineEnd) {
        if (caretByte < docLen) {
            DWORD_PTR nextRes = 0;
            if (sendSci(kSciPositionAfter, static_cast<WPARAM>(caretByte), 0, nextRes)) {
                applyTargetPos(static_cast<size_t>(nextRes));
            }
        }
        return true;
    }

    // Read a compact window strictly within [lineStart, lineEnd] using pointer-free SCI_GETCHARAT
    constexpr size_t kHalfWin = 192u;
    size_t winStart = (caretByte > lineStart + kHalfWin) ? (caretByte - kHalfWin) : lineStart;
    size_t winEnd   = std::min<size_t>(lineEnd, caretByte + kHalfWin);

    std::string raw;
    raw.reserve(winEnd - winStart);
    for (size_t pos = winStart; pos < winEnd; ++pos) {
        DWORD_PTR chRes = 0;
        if (!sendSci(kSciGetCharAt, static_cast<WPARAM>(pos), 0, chRes)) {
            return false;
        }
        raw.push_back(static_cast<char>(chRes & 0xFFu));
    }

    // Align UTF-8 window edges strictly to lead-byte boundaries so MultiByteToWideChar never splits a glyph
    size_t trimLead = 0u;
    size_t trimTail = raw.size();
    const size_t relCaretOrig = caretByte - winStart;
    if (cp == CP_UTF8) {
        while (trimLead < relCaretOrig && (static_cast<uint8_t>(raw[trimLead]) & 0xC0u) == 0x80u) {
            ++trimLead;
        }
        if (trimTail > relCaretOrig && trimTail < (lineEnd - winStart)) {
            while (trimTail > relCaretOrig && (static_cast<uint8_t>(raw[trimTail - 1u]) & 0xC0u) == 0x80u) {
                --trimTail;
            }
            if (trimTail > relCaretOrig && (static_cast<uint8_t>(raw[trimTail - 1u]) & 0x80u) != 0u) {
                --trimTail;
            }
        }
    }

    const std::string_view winView(raw.data() + trimLead, trimTail - trimLead);
    const size_t caretInWin = relCaretOrig - trimLead;
    const size_t targetInWin = ComputeEncodedSubwordByteTarget(winView, caretInWin, cp, moveRight);
    const size_t targetByte  = winStart + trimLead + targetInWin;
    applyTargetPos(targetByte);
    return true;
}

bool IsClassicEditPassword(HWND hwnd) noexcept {
    if ((GetWindowLongW(hwnd, GWL_STYLE) & ES_PASSWORD) != 0) return true;
    DWORD_PTR pwChar = 0;
    if (SendMessageTimeoutW(hwnd, EM_GETPASSWORDCHAR, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, kEditTimeoutMs, &pwChar) != 0) {
        if (pwChar != 0) return true;
    }
    return false;
}

// Classic Win32 Edit fast path (non-shift direct EM_SETSEL; shift uses arrow steps so anchor stays exact!).
bool TrySubwordViaWin32Edit(const InputWorkItem& item) {
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD fgTid = GetWindowThreadProcessId(fg, nullptr);
    if (!fgTid) return false;

    GUITHREADINFO gti{};
    gti.cbSize = sizeof(gti);
    if (!GetGUIThreadInfo(fgTid, &gti) || !gti.hwndFocus) return false;

    HWND hwndEdit = gti.hwndFocus;
    if (!IsClassicWin32EditClass(hwndEdit)) return false;
    if (IsClassicEditPassword(hwndEdit)) return false;

    DWORD selStart = 0, selEnd = 0;
    DWORD_PTR res = 0;
    if (!SendMessageTimeoutW(hwndEdit, EM_GETSEL,
                             reinterpret_cast<WPARAM>(&selStart),
                             reinterpret_cast<LPARAM>(&selEnd),
                             SMTO_ABORTIFHUNG | SMTO_BLOCK, kEditTimeoutMs, &res)) {
        return false;
    }

    DWORD_PTR lenRes = 0;
    if (!SendMessageTimeoutW(hwndEdit, WM_GETTEXTLENGTH, 0, 0,
                             SMTO_ABORTIFHUNG | SMTO_BLOCK, kEditTimeoutMs, &lenRes)) {
        return false;
    }
    const size_t textLen = static_cast<size_t>(lenRes);
    if (textLen > 262144u) return false; // Cap to 256K chars for instant latency

    std::wstring text(textLen + 1u, L'\0');
    DWORD_PTR copied = 0;
    if (textLen > 0) {
        if (!SendMessageTimeoutW(hwndEdit, WM_GETTEXT,
                                 static_cast<WPARAM>(text.size()),
                                 reinterpret_cast<LPARAM>(text.data()),
                                 SMTO_ABORTIFHUNG | SMTO_BLOCK, kEditTimeoutMs, &copied)) {
            return false;
        }
        text.resize(static_cast<size_t>(copied));
    } else {
        text.clear();
    }

    const bool isDelete  = IsSubwordDeleteAction(item.subwordAction);
    const bool moveRight = IsSubwordForwardAction(item.subwordAction);

    if (isDelete) {
        FlushTriggerReleaseIfNeeded(item);
        if ((GetWindowLongW(hwndEdit, GWL_STYLE) & ES_READONLY) != 0) {
            return true;
        }
        const SubwordRange del = ComputeSubwordDeleteRange(text, selStart, selEnd, moveRight);
        if (!del.empty()) {
            SendMessageTimeoutW(hwndEdit, EM_SETSEL, del.start, del.end, SMTO_ABORTIFHUNG, kEditTimeoutMs, &res);
            SendMessageTimeoutW(hwndEdit, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L""),
                                SMTO_ABORTIFHUNG, kEditTimeoutMs, &res);
            SendMessageTimeoutW(hwndEdit, EM_SCROLLCARET, 0, 0, SMTO_ABORTIFHUNG, kEditTimeoutMs, &res);
        }
        return true;
    }

    const size_t caret = moveRight
        ? std::min<size_t>(selEnd, text.size())
        : std::min<size_t>(selStart, text.size());
    const size_t target = ComputeSubwordBoundary(text, caret, moveRight);

    if (!item.shiftHeld) {
        // Mask Alt / revert promoted CapsLock cleanly, then move selection directly via EM_SETSEL
        FlushTriggerReleaseIfNeeded(item);
        SendMessageTimeoutW(hwndEdit, EM_SETSEL, target, target, SMTO_ABORTIFHUNG, kEditTimeoutMs, &res);
        SendMessageTimeoutW(hwndEdit, EM_SCROLLCARET, 0, 0, SMTO_ABORTIFHUNG, kEditTimeoutMs, &res);
        return true;
    }

    // Shift-selection in classic Edit: step via arrow keys so Windows' internal selection anchor stays intact!
    const size_t steps = CountArrowStepsBetween(text, caret, target);
    SendArrowSteps(item, steps);
    return true;
}

// In-process TSF (EditContext / ITfContext) reader path via saeot_hook64.dll for Electron/Monaco/Chromium.
bool TrySubwordViaInProcessTsf(
    SaeotTsfReadIpc* tsfIpc,
    UINT wmTsfQuery,
    const InputWorkItem& item,
    bool& outWasPassword)
{
    outWasPassword = false;
    if (!tsfIpc || wmTsfQuery == 0) return false;

    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD fgPid = 0;
    GetWindowThreadProcessId(fg, &fgPid);
    if (fgPid <= 4) return false;

    const LONG seq = InterlockedIncrement(&tsfIpc->requestSeq);
    tsfIpc->targetPid  = static_cast<LONG>(fgPid);
    tsfIpc->resultOk   = 0;
    tsfIpc->isPassword = 0;

    DWORD_PTR msgRes = 0;
    if (!SendMessageTimeoutW(fg, wmTsfQuery, static_cast<WPARAM>(seq), 0,
                             SMTO_ABORTIFHUNG | SMTO_BLOCK, 60u, &msgRes)) {
        return false;
    }

    if (InterlockedCompareExchange(&tsfIpc->responseSeq, 0, 0) != seq) {
        return false;
    }
    if (tsfIpc->isPassword != 0) {
        outWasPassword = true;
        return false;
    }
    if (tsfIpc->resultOk == 0) {
        return false;
    }

    const size_t textLen  = std::min<size_t>(tsfIpc->textLen, _countof(tsfIpc->text) - 1u);
    const std::wstring lineText(tsfIpc->text, textLen);
    const size_t selStart = std::min<size_t>(tsfIpc->selStart, textLen);
    const size_t selEnd   = std::min<size_t>(std::max<size_t>(tsfIpc->selEnd, selStart), textLen);

    const bool isDelete  = IsSubwordDeleteAction(item.subwordAction);
    const bool moveRight = IsSubwordForwardAction(item.subwordAction);

    if (isDelete && selStart != selEnd) {
        SendDirectDeleteKey(item);
        return true;
    }

    const size_t caret = moveRight ? selEnd : selStart;
    if (moveRight && caret >= lineText.size()) {
        if (isDelete) SendDirectDeleteKey(item);
        else          SendArrowSteps(item, 1);
        return true;
    }
    if (!moveRight && caret == 0) {
        if (isDelete) SendDirectDeleteKey(item);
        else          SendArrowSteps(item, 1);
        return true;
    }

    const size_t target = ComputeSubwordBoundary(lineText, caret, moveRight);
    const size_t steps  = CountArrowStepsBetween(lineText, caret, target);
    if (steps > 0) {
        if (isDelete) SendSelectAndDeleteSubword(item, steps);
        else          SendArrowSteps(item, steps);
    } else {
        FlushTriggerReleaseIfNeeded(item);
    }
    return true;
}

// UI Automation STA path: works across Chrome, Edge, Firefox, Win11 Notepad, WinUI 3, WPF, Word, Electron, conhost, wt.exe, etc.
bool TrySubwordViaUia(IUIAutomation* uia, const InputWorkItem& item, const std::wstring& fgProcLower, bool& outWasPassword) {
    outWasPassword = false;
    if (!uia) return false;

    HWND fg = GetForegroundWindow();
    wchar_t fgClsBuf[96]{};
    const int fgClsLen = fg ? GetClassNameW(fg, fgClsBuf, _countof(fgClsBuf)) : 0;
    const std::wstring_view fgCls(fgClsBuf, fgClsLen > 0 ? static_cast<size_t>(fgClsLen) : 0u);

    IUIAutomationElement* elem = nullptr;
    if (FAILED(uia->GetFocusedElement(&elem)) || !elem) {
        return false;
    }

    // Never inspect password inputs!
    BOOL isPw = FALSE;
    if (SUCCEEDED(elem->get_CurrentIsPassword(&isPw)) && isPw) {
        outWasPassword = true;
        elem->Release();
        return false;
    }

    const std::wstring elemCls = GetUiaElementClassName(elem);
    const bool isConsoleSurface = IsConsoleOrTerminalFocus(fgCls, fgProcLower, elemCls);

    const bool isDelete  = IsSubwordDeleteAction(item.subwordAction);
    const bool moveRight = IsSubwordForwardAction(item.subwordAction);

    // For Backspace / Delete: if the user currently has a non-empty text selection, delete that
    // selection directly (matches native macOS Option+Backspace / Option+Delete behavior!).
    if (isDelete) {
        IUIAutomationTextPattern* tpSel = nullptr;
        if (SUCCEEDED(elem->GetCurrentPatternAs(UIA_TextPatternId, IID_PPV_ARGS(&tpSel))) && tpSel) {
            IUIAutomationTextRangeArray* selArr = nullptr;
            if (SUCCEEDED(tpSel->GetSelection(&selArr)) && selArr) {
                int len = 0;
                if (SUCCEEDED(selArr->get_Length(&len)) && len > 0) {
                    IUIAutomationTextRange* selR = nullptr;
                    if (SUCCEEDED(selArr->GetElement(0, &selR)) && selR) {
                        BSTR bSel = nullptr;
                        if (SUCCEEDED(selR->GetText(2, &bSel)) && bSel) {
                            const UINT selLen = SysStringLen(bSel);
                            SysFreeString(bSel);
                            if (selLen > 0) {
                                selR->Release();
                                selArr->Release();
                                tpSel->Release();
                                elem->Release();
                                SendDirectDeleteKey(item);
                                return true;
                            }
                        }
                        selR->Release();
                    }
                }
                selArr->Release();
            }
            tpSel->Release();
        }
    }

    IUIAutomationTextRange* caretRange = nullptr;
    IUIAutomationTextPattern* tpKeep = nullptr;

    // Prefer TextPattern2::GetCaretRange (exact caret even when text is already selected!)
    IUIAutomationTextPattern2* tp2 = nullptr;
    if (SUCCEEDED(elem->GetCurrentPatternAs(UIA_TextPattern2Id, IID_PPV_ARGS(&tp2))) && tp2) {
        BOOL isActive = FALSE;
        IUIAutomationTextRange* r = nullptr;
        if (SUCCEEDED(tp2->GetCaretRange(&isActive, &r)) && r) {
            caretRange = r;
        }
        tp2->Release();
    }

    // Grab TextPattern for selection fallback & DocumentRange fallback (WinUI 3 / RichEdit single-line TextBox!)
    if (SUCCEEDED(elem->GetCurrentPatternAs(UIA_TextPatternId, IID_PPV_ARGS(&tpKeep))) && tpKeep) {
        if (!caretRange) {
            IUIAutomationTextRangeArray* selArr = nullptr;
            if (SUCCEEDED(tpKeep->GetSelection(&selArr)) && selArr) {
                int len = 0;
                if (SUCCEEDED(selArr->get_Length(&len)) && len > 0) {
                    IUIAutomationTextRange* r = nullptr;
                    if (SUCCEEDED(selArr->GetElement(0, &r)) && r) {
                        caretRange = r;
                    }
                }
                selArr->Release();
            }
        }
    }

    elem->Release();
    if (!caretRange) {
        if (tpKeep) tpKeep->Release();
        return false;
    }

    // Expand a clone to enclosing line (with Paragraph & DocumentRange fallback for WinUI 3 TextBox at end-of-text!)
    IUIAutomationTextRange* lineRange = nullptr;
    IUIAutomationTextRange* prefixRange = nullptr;
    bool handled = false;

    if (SUCCEEDED(caretRange->Clone(&lineRange)) && lineRange &&
        SUCCEEDED(caretRange->Clone(&prefixRange)) && prefixRange)
    {
        std::wstring lineText;
        bool gotLine = false;
        if (SUCCEEDED(lineRange->ExpandToEnclosingUnit(TextUnit_Line))) {
            BSTR bLine = nullptr;
            if (SUCCEEDED(lineRange->GetText(4096, &bLine)) && bLine) {
                lineText.assign(bLine, SysStringLen(bLine));
                SysFreeString(bLine);
                if (!lineText.empty()) gotLine = true;
            }
        }
        if (!gotLine && tpKeep) {
            IUIAutomationTextRange* docRange = nullptr;
            if (SUCCEEDED(tpKeep->get_DocumentRange(&docRange)) && docRange) {
                BSTR bDoc = nullptr;
                if (SUCCEEDED(docRange->GetText(8192, &bDoc)) && bDoc) {
                    lineText.assign(bDoc, SysStringLen(bDoc));
                    SysFreeString(bDoc);
                    if (!lineText.empty()) {
                        lineRange->Release();
                        lineRange = docRange;
                        docRange = nullptr;
                        gotLine = true;
                    }
                }
                if (docRange) docRange->Release();
            }
        }

        if (gotLine) {
            // Measure exact caret position inside `lineText` by aligning prefix start -> line start
            // and collapsing prefix end to caret's active endpoint.
            if (moveRight) {
                prefixRange->MoveEndpointByRange(TextPatternRangeEndpoint_End, caretRange, TextPatternRangeEndpoint_End);
                prefixRange->MoveEndpointByRange(TextPatternRangeEndpoint_Start, lineRange, TextPatternRangeEndpoint_Start);
            } else {
                prefixRange->MoveEndpointByRange(TextPatternRangeEndpoint_End, caretRange, TextPatternRangeEndpoint_Start);
                prefixRange->MoveEndpointByRange(TextPatternRangeEndpoint_Start, lineRange, TextPatternRangeEndpoint_Start);
            }

            BSTR bPrefix = nullptr;
            if (SUCCEEDED(prefixRange->GetText(8192, &bPrefix))) {
                std::wstring prefixText = bPrefix ? std::wstring(bPrefix, SysStringLen(bPrefix)) : L"";
                if (bPrefix) SysFreeString(bPrefix);

                // If DocumentRange fallback returned multi-line text, slice strictly to the enclosing line around caret
                size_t sliceStart = 0;
                size_t sliceEnd   = lineText.size();
                size_t caretInSlice = std::min(prefixText.size(), lineText.size());
                if (lineText.find_first_of(L"\r\n") != std::wstring::npos) {
                    for (size_t i = caretInSlice; i > 0; --i) {
                        if (lineText[i - 1u] == L'\r' || lineText[i - 1u] == L'\n') {
                            sliceStart = i;
                            break;
                        }
                    }
                    for (size_t i = caretInSlice; i < lineText.size(); ++i) {
                        if (lineText[i] == L'\r' || lineText[i] == L'\n') {
                            sliceEnd = i;
                            break;
                        }
                    }
                    caretInSlice -= sliceStart;
                } else {
                    while (sliceEnd > sliceStart &&
                           (lineText[sliceEnd - 1u] == L'\r' || lineText[sliceEnd - 1u] == L'\n')) {
                        --sliceEnd;
                    }
                    caretInSlice = std::min(caretInSlice, sliceEnd - sliceStart);
                }

                std::wstring_view lineView(lineText.data() + sliceStart, sliceEnd - sliceStart);
                const size_t caretOffset = std::min(caretInSlice, lineView.size());
                if (isConsoleSurface) {
                    lineView = TrimConsoleTrailingPadding(lineView, caretOffset);
                }

                if (moveRight && caretOffset >= lineView.size()) {
                    if (isConsoleSurface) FlushTriggerReleaseIfNeeded(item);
                    else if (isDelete)    SendDirectDeleteKey(item);
                    else                  SendArrowSteps(item, 1);
                    handled = true;
                } else if (!moveRight && caretOffset == 0) {
                    if (isConsoleSurface) FlushTriggerReleaseIfNeeded(item);
                    else if (isDelete)    SendDirectDeleteKey(item);
                    else                  SendArrowSteps(item, 1);
                    handled = true;
                } else {
                    const size_t targetOffset = ComputeSubwordBoundary(lineView, caretOffset, moveRight);
                    const size_t steps = CountArrowStepsBetween(lineView, caretOffset, targetOffset);
                    if (steps > 0) {
                        if (isDelete) {
                            if (isConsoleSurface) SendDirectDeleteSteps(item, steps);
                            else                  SendSelectAndDeleteSubword(item, steps);
                        } else {
                            SendArrowSteps(item, steps);
                        }
                    } else {
                        FlushTriggerReleaseIfNeeded(item);
                    }
                    handled = true;
                }
            }
        }
    }

    if (prefixRange) prefixRange->Release();
    if (lineRange)   lineRange->Release();
    if (tpKeep)      tpKeep->Release();
    caretRange->Release();
    return handled;
}

} // namespace

// ============================================================================
// MacInputEngine::Impl
// ============================================================================
struct MacInputEngine::Impl {
    std::mutex        cfgMutex;
    FastRuntimeConfig rtCfg{};
    bool              isKr103106 = false;

    std::mutex        focusMutex;
    CachedFocusState  focusCache{};

    std::mutex               workMutex;
    std::queue<InputWorkItem> workQueue;

    std::atomic<bool> running{ false };
    std::atomic<bool> hookInitDone{ false };
    std::atomic<bool> hookActive{ false };
    std::atomic<bool> suspendedAntiCheat{ false };
    std::atomic<bool> physLShiftDown{ false };
    std::atomic<bool> physRShiftDown{ false };
    std::atomic<DWORD> hookThreadId{ 0 };
    std::atomic<DWORD> workerThreadId{ 0 };
    std::atomic<DWORD> lastHookError{ 0 };
    std::atomic<int>   runtimeState{ static_cast<int>(kMacInputStateOff) };
    mutable std::mutex statusMutex;
    std::wstring       lastBlockerProc;

    std::thread hookThread;
    std::thread workerThread;

    // Physical vs logically-suppressed modifier, dead-key & swallowed-key tracking (accessed strictly on hookThread!)
    MacInputModifierTracker modTracker{};
    MacDeadKeyStateMachine  deadKeySm{};
    UINT_PTR                capsHoldTimerId = 0;
    HHOOK                   activeHookHandle = nullptr;
    std::array<bool, 256> swallowedScanNormal{};
    std::array<bool, 256> swallowedScanExt{};
    ULONGLONG lastSyntheticArrowTick = 0;

    static Impl* s_activeInstance;

    void SetRuntimeStatus(SaeotMacInputRuntimeState st, DWORD err = 0u, const std::wstring& blocker = L"") {
        runtimeState.store(static_cast<int>(st), std::memory_order_release);
        if (st == kMacInputStateHookFailed) {
            lastHookError.store(err, std::memory_order_release);
        } else if (st == kMacInputStateActive || st == kMacInputStateOff) {
            lastHookError.store(0u, std::memory_order_release);
        }
        std::lock_guard<std::mutex> lock(statusMutex);
        lastBlockerProc = blocker;
    }

    void ReinstallKeyboardHookOnHookThread(bool forceIfActive, const wchar_t* reason) {
        if (!forceIfActive && activeHookHandle != nullptr && hookActive.load(std::memory_order_acquire)) {
            return;
        }
        // Never tear down and reset modifiers mid-chord while the user is physically holding a trigger!
        if (activeHookHandle != nullptr && modTracker.HasAnyTriggerModifierDown()) {
            return;
        }
        if (activeHookHandle != nullptr) {
            UnhookWindowsHookEx(activeHookHandle);
            activeHookHandle = nullptr;
        }
        ResetHookModifierState();
        SetLastError(ERROR_SUCCESS);
        activeHookHandle = SetWindowsHookExW(WH_KEYBOARD_LL, LowLevelKeyboardProc, GetModuleHandleW(nullptr), 0);
        if (activeHookHandle) {
            hookActive.store(true, std::memory_order_release);
            lastHookError.store(0u, std::memory_order_release);
            runtimeState.store(static_cast<int>(kMacInputStateActive), std::memory_order_release);
            bool cOn = false, sOn = false;
            {
                std::lock_guard<std::mutex> lock(cfgMutex);
                cOn = rtCfg.specialCharsEnabled;
                sOn = rtCfg.subwordNavEnabled;
            }
            LogMessage(L"MacInput", L"WH_KEYBOARD_LL hook installed (%s; chars=%d, subword=%d).",
                reason ? reason : L"init", cOn ? 1 : 0, sOn ? 1 : 0);
        } else {
            const DWORD err = GetLastError();
            hookActive.store(false, std::memory_order_release);
            lastHookError.store(err, std::memory_order_release);
            runtimeState.store(static_cast<int>(kMacInputStateHookFailed), std::memory_order_release);
            LogMessage(L"MacInput", L"SetWindowsHookExW(WH_KEYBOARD_LL) failed (%s; err=%lu).",
                reason ? reason : L"init", err);
        }
    }

    static LRESULT CALLBACK SessionWatcherWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        if (msg == WM_WTSSESSION_CHANGE) {
            if (wParam == WTS_SESSION_UNLOCK || wParam == WTS_CONSOLE_CONNECT ||
                wParam == WTS_REMOTE_CONNECT || wParam == WTS_SESSION_LOGON) {
                if (Impl* self = s_activeInstance) {
                    self->ReinstallKeyboardHookOnHookThread(true, L"session_resume");
                    if (const DWORD wtid = self->workerThreadId.load(std::memory_order_acquire)) {
                        PostThreadMessageW(wtid, WM_MACINPUT_REFRESH_FOCUS, 0, 0);
                    }
                }
            }
            return 0;
        }
        if (msg == WM_POWERBROADCAST) {
            if (wParam == PBT_APMRESUMEAUTOMATIC || wParam == PBT_APMRESUMESUSPEND) {
                if (Impl* self = s_activeInstance) {
                    self->ReinstallKeyboardHookOnHookThread(true, L"power_resume");
                    if (const DWORD wtid = self->workerThreadId.load(std::memory_order_acquire)) {
                        PostThreadMessageW(wtid, WM_MACINPUT_REFRESH_FOCUS, 0, 0);
                    }
                }
            }
            return TRUE;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    void CancelCapsHoldTimer() noexcept {
        if (capsHoldTimerId != 0) {
            KillTimer(nullptr, capsHoldTimerId);
            capsHoldTimerId = 0;
        }
    }

    void ArmCapsHoldTimer() noexcept {
        CancelCapsHoldTimer();
        capsHoldTimerId = SetTimer(nullptr, 0, MacInputModifierTracker::kCapsLockHoldPromoteMs, nullptr);
    }

    void ResetHookModifierState() noexcept {
        CancelCapsHoldTimer();
        modTracker.Reset(
            (GetAsyncKeyState(VK_LMENU)    & 0x8000) != 0,
            (GetAsyncKeyState(VK_RMENU)    & 0x8000) != 0,
            (GetAsyncKeyState(VK_LSHIFT)   & 0x8000) != 0,
            (GetAsyncKeyState(VK_RSHIFT)   & 0x8000) != 0,
            (GetAsyncKeyState(VK_LCONTROL) & 0x8000) != 0,
            (GetAsyncKeyState(VK_RCONTROL) & 0x8000) != 0,
            (GetAsyncKeyState(VK_LWIN)     & 0x8000) != 0,
            (GetAsyncKeyState(VK_RWIN)     & 0x8000) != 0);
        physLShiftDown.store(modTracker.lShiftDown, std::memory_order_release);
        physRShiftDown.store(modTracker.rShiftDown, std::memory_order_release);
        deadKeySm.Clear();
        swallowedScanNormal.fill(false);
        swallowedScanExt.fill(false);
    }

    void EnqueueWork(const InputWorkItem& item) {
        {
            std::lock_guard<std::mutex> lock(workMutex);
            if (workQueue.size() < 64u) {
                workQueue.push(item);
            }
        }
        const DWORD wtid = workerThreadId.load(std::memory_order_acquire);
        if (wtid != 0) {
            PostThreadMessageW(wtid, WM_MACINPUT_WORK, 0, 0);
        }
    }

    void RefreshFocusCacheOnWorker(IUIAutomation* uia) {
        CachedFocusState next{};
        HWND fg = GetForegroundWindow();
        next.fgHwnd = fg;
        if (fg) {
            GetWindowThreadProcessId(fg, &next.fgPid);
            if (next.fgPid > 4) {
                std::wstring fullPath;
                GetProcessFullImagePath(next.fgPid, fullPath, &next.fgProcLower);
                next.fgIsGameOrAntiCheat =
                    IsGameOrAntiCheatProcess(next.fgProcLower, fullPath) ||
                    IsFullscreenD3DGameActive(fg, next.fgProcLower);
            }
        }

        bool subwordEnabled = false;
        MacInputTriggerKey subwordTrig = MacInputTriggerKey::CapsLock;
        MacSubwordVsCodeMode curVsCodeMode = MacSubwordVsCodeMode::AutoHybrid;
        {
            std::lock_guard<std::mutex> lock(cfgMutex);
            next.fgExcludedChars   = ContainsProcName(rtCfg.charsExcluded, next.fgProcLower);
            next.fgExcludedSubword = ContainsProcName(rtCfg.subwordExcluded, next.fgProcLower);
            subwordEnabled         = rtCfg.subwordNavEnabled;
            subwordTrig            = rtCfg.effSubwordTrigger;
            curVsCodeMode          = rtCfg.subwordVsCodeMode;
        }

        next.fgIsVsCodeFamily   = IsVsCodeFamilyProcessName(next.fgProcLower);
        next.fgIsElectronMonaco = IsElectronOrMonacoProcessName(next.fgProcLower);
        next.fgIsJetBrainsIde   = IsJetBrainsIdeProcessName(next.fgProcLower);
        if (next.fgIsVsCodeFamily) {
            next.fgVsCodeBridgeLinked = IsVsCodeProcessBridgeRegistered(next.fgProcLower);
        }
        if (next.fgIsJetBrainsIde) {
            next.fgJetBrainsBridgeLinked = IsJetBrainsProcessBridgeRegistered(next.fgProcLower);
        }

        // Probe editable / text-pattern capability for subword navigation.
        // CRITICAL PERFORMANCE FIX:
        // Never invoke cross-process UIA GetFocusedElement() passively on every focus change when:
        //  1) Subword navigation is disabled, OR
        //  2) The active trigger is CapsLock / RightCtrl (which NEVER conflict with browser Alt+Left/Right
        //     and ALWAYS probe live focus on the actual subword keypress!), OR
        //  3) The foreground app is a Windows 11 XAML Settings/Shell host (SystemSettings.exe,
        //     ApplicationFrameHost.exe, ShellHost.exe, etc.), where passive UIA queries force
        //     heavy accessibility tree construction during Settings/Display page transitions!
        const bool needPassiveUiaNonEditProbe =
            subwordEnabled &&
            (subwordTrig == MacInputTriggerKey::LeftAlt || subwordTrig == MacInputTriggerKey::RightAlt) &&
            !IsWindowsShellXamlSystemAppName(next.fgProcLower);

        if (subwordEnabled && !next.fgIsGameOrAntiCheat && !next.fgExcludedSubword && !next.fgIsJetBrainsIde && fg) {
            DWORD fgTid = GetWindowThreadProcessId(fg, nullptr);
            GUITHREADINFO gti{};
            gti.cbSize = sizeof(gti);
            if (fgTid && GetGUIThreadInfo(fgTid, &gti) && gti.hwndFocus &&
                (IsClassicWin32EditClass(gti.hwndFocus) || IsScintillaClass(gti.hwndFocus))) {
                next.focusIsPassword      = IsClassicWin32EditClass(gti.hwndFocus) && IsClassicEditPassword(gti.hwndFocus);
                next.focusSupportsSubword = !next.focusIsPassword;
                next.focusKnownNonEdit    = false;
            } else if (uia && needPassiveUiaNonEditProbe) {
                IUIAutomationElement* elem = nullptr;
                if (SUCCEEDED(uia->GetFocusedElement(&elem)) && elem) {
                    BOOL isPw = FALSE;
                    if (SUCCEEDED(elem->get_CurrentIsPassword(&isPw)) && isPw) {
                        next.focusIsPassword = true;
                        next.focusSupportsSubword = false;
                    } else {
                        CONTROLTYPEID ctrlType = 0;
                        elem->get_CurrentControlType(&ctrlType);

                        BOOL hasTp2 = FALSE, hasTp = FALSE;
                        IUnknown* pUnk = nullptr;
                        if (SUCCEEDED(elem->GetCurrentPattern(UIA_TextPattern2Id, &pUnk)) && pUnk) {
                            hasTp2 = TRUE;
                            pUnk->Release();
                        }
                        if (!hasTp2 && SUCCEEDED(elem->GetCurrentPattern(UIA_TextPatternId, &pUnk)) && pUnk) {
                            hasTp = TRUE;
                            pUnk->Release();
                        }

                        const bool isEditType =
                            (ctrlType == UIA_EditControlTypeId ||
                             ctrlType == UIA_DocumentControlTypeId ||
                             ctrlType == UIA_ComboBoxControlTypeId);

                        // Check read-only ValuePattern (e.g., static document / webpage body)
                        bool isReadOnly = false;
                        if (ctrlType == UIA_DocumentControlTypeId) {
                            IUIAutomationValuePattern* vp = nullptr;
                            if (SUCCEEDED(elem->GetCurrentPatternAs(UIA_ValuePatternId, IID_PPV_ARGS(&vp))) && vp) {
                                BOOL ro = FALSE;
                                if (SUCCEEDED(vp->get_CurrentIsReadOnly(&ro)) && ro) {
                                    isReadOnly = true;
                                }
                                vp->Release();
                            }
                            // Also check IsContentEditable / non-editable browser root document
                            VARIANT vEdit{};
                            VariantInit(&vEdit);
                            if (SUCCEEDED(elem->GetCurrentPropertyValue(UIA_IsContentElementPropertyId, &vEdit))) {
                                VariantClear(&vEdit);
                            }
                        }

                        if ((hasTp2 || hasTp) && !isReadOnly) {
                            next.focusSupportsSubword = true;
                            next.focusKnownNonEdit    = false;
                        } else if (!isEditType || isReadOnly) {
                            // Clearly non-editable UI (buttons, menus, browser page, Explorer file list):
                            // always pass through Alt+Left/Right so browser Back/Forward works naturally!
                            // Exception: Electron/Monaco editors (VS Code/Cursor/Windsurf/Notion/Obsidian) often report
                            // Document/Custom without UIA TextPattern even while Monaco's EditContext/TSF is editable.
                            const bool tsfEligibleElectron =
                                next.fgIsElectronMonaco &&
                                (curVsCodeMode == MacSubwordVsCodeMode::AutoHybrid ||
                                 curVsCodeMode == MacSubwordVsCodeMode::TsfInProcess) &&
                                (ctrlType == UIA_DocumentControlTypeId || ctrlType == UIA_CustomControlTypeId || ctrlType == UIA_EditControlTypeId);
                            if (tsfEligibleElectron && !isReadOnly) {
                                next.focusSupportsSubword = true;
                                next.focusKnownNonEdit    = false;
                            } else {
                                next.focusSupportsSubword = false;
                                next.focusKnownNonEdit    = true;
                            }
                        } else {
                            // Edit control without TextPattern (e.g., custom owner-drawn input):
                            // honor user's UIA-unavailable fallback policy!
                            next.focusSupportsSubword = false;
                            next.focusKnownNonEdit    = false;
                        }
                    }
                    elem->Release();
                }
            }
        }

        std::lock_guard<std::mutex> lock(focusMutex);
        focusCache = std::move(next);
    }

    static void CALLBACK OnFocusWinEvent(
        HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD)
    {
        Impl* self = s_activeInstance;
        if (!self) return;
        const DWORD wtid = self->workerThreadId.load(std::memory_order_acquire);
        if (wtid != 0) {
            PostThreadMessageW(wtid, WM_MACINPUT_REFRESH_FOCUS, 0, 0);
        }
    }

    static LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
        Impl* self = s_activeInstance;
        if (nCode != HC_ACTION || !self || !lParam) {
            return CallNextHookEx(nullptr, nCode, wParam, lParam);
        }

        const auto* kb = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
        // Never intercept our own synthetic SendInput bursts or other injected events!
        if ((kb->flags & LLKHF_INJECTED) != 0 || kb->dwExtraInfo == kSaeotInjectedExtraInfo) {
            return CallNextHookEx(nullptr, nCode, wParam, lParam);
        }

        const bool isKeyDown = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);
        const bool isKeyUp   = (wParam == WM_KEYUP   || wParam == WM_SYSKEYUP);
        const bool isExt     = (kb->flags & LLKHF_EXTENDED) != 0;
        WORD sc = 0;
        const WORD vk = NormalizeMacInputVkAndScan(
            static_cast<WORD>(kb->vkCode),
            static_cast<WORD>(kb->scanCode & 0xFFu),
            isExt,
            sc);

        // 1. Update physical vs logically-suppressed modifier states
        if (vk == VK_LSHIFT) self->physLShiftDown.store(isKeyDown, std::memory_order_release);
        else if (vk == VK_RSHIFT) self->physRShiftDown.store(isKeyDown, std::memory_order_release);
        bool swallowMod = false;
        if (self->modTracker.HandlePhysicalModifierEvent(vk, isKeyDown, swallowMod)) {
            return swallowMod ? 1 : CallNextHookEx(nullptr, nCode, wParam, lParam);
        }

        // 1b. Dual-role CapsLock trigger handling:
        //     - Fast chord (<200ms): zero OS VK_CAPITAL emitted (zero LED flicker!).
        //     - Quick solitary tap (<200ms): toggles CapsLock normally on release.
        //     - Sustained hold (>=200ms) with no chord: promotes to continuous native OS-held VK_CAPITAL
        //       KEYDOWN (hardware repeats pass through) until released or reverted on a late chord!
        if (vk == VK_CAPITAL) {
            bool capsTriggerActive = false;
            {
                const HWND liveFg = GetForegroundWindow();
                CachedFocusState f{};
                {
                    std::lock_guard<std::mutex> lock(self->focusMutex);
                    f = self->focusCache;
                }
                const bool fgStale = (liveFg != nullptr && liveFg != f.fgHwnd);
                if (fgStale) {
                    if (const DWORD wtid = self->workerThreadId.load(std::memory_order_acquire)) {
                        PostThreadMessageW(wtid, WM_MACINPUT_REFRESH_FOCUS, 0, 0);
                    }
                }
                if (fgStale || !f.fgIsGameOrAntiCheat) {
                    std::lock_guard<std::mutex> lock(self->cfgMutex);
                    const bool charsCaps = self->rtCfg.specialCharsEnabled && (fgStale || !f.fgExcludedChars) &&
                                           (self->rtCfg.effCharsTrigger == MacInputTriggerKey::CapsLock);
                    const bool subCaps   = self->rtCfg.subwordNavEnabled && (fgStale || !f.fgExcludedSubword) &&
                                           (self->rtCfg.effSubwordTrigger == MacInputTriggerKey::CapsLock);
                    capsTriggerActive = charsCaps || subCaps;
                }
            }
            bool swallowCaps = false;
            MacInputModifierTracker::CapsLockAction capsAct = MacInputModifierTracker::CapsLockAction::None;
            self->modTracker.HandleCapsLockEvent(isKeyDown, capsTriggerActive, swallowCaps, capsAct);
            switch (capsAct) {
                case MacInputModifierTracker::CapsLockAction::ArmHoldTimer:
                    self->ArmCapsHoldTimer();
                    break;
                case MacInputModifierTracker::CapsLockAction::CancelTimerAndTap: {
                    self->CancelCapsHoldTimer();
                    InputWorkItem tap{};
                    tap.kind = WorkKind::TapCapsLock;
                    self->EnqueueWork(tap);
                    break;
                }
                case MacInputModifierTracker::CapsLockAction::CancelTimerOnly:
                    self->CancelCapsHoldTimer();
                    break;
                case MacInputModifierTracker::CapsLockAction::ReleasePromotedHold: {
                    self->CancelCapsHoldTimer();
                    InputWorkItem rel{};
                    rel.kind = WorkKind::ReleaseCapsLockUp;
                    self->EnqueueWork(rel);
                    break;
                }
                case MacInputModifierTracker::CapsLockAction::None:
                default:
                    break;
            }
            return swallowCaps ? 1 : CallNextHookEx(nullptr, nCode, wParam, lParam);
        }

        // 2. Swallow matching key-ups for any key-down we intercepted
        auto& swArr = isExt ? self->swallowedScanExt : self->swallowedScanNormal;
        if (isKeyUp) {
            if (sc < 256u && swArr[sc]) {
                swArr[sc] = false;
                return 1;
            }
            return CallNextHookEx(nullptr, nCode, wParam, lParam);
        }

        if (!isKeyDown) {
            return CallNextHookEx(nullptr, nCode, wParam, lParam);
        }

        // Self-heal physical modifier flags ONLY for modifiers NOT logically suppressed by our own SendInput KEYUP!
        // (Fixes continuous input where synthetic Alt/Ctrl KEYUP cleared GetAsyncKeyState on the 1st keypress!)
        self->modTracker.SelfHealUnsuppressed(
            (GetAsyncKeyState(VK_LMENU)    & 0x8000) != 0,
            (GetAsyncKeyState(VK_RMENU)    & 0x8000) != 0,
            (GetAsyncKeyState(VK_LSHIFT)   & 0x8000) != 0,
            (GetAsyncKeyState(VK_RSHIFT)   & 0x8000) != 0,
            (GetAsyncKeyState(VK_LCONTROL) & 0x8000) != 0,
            (GetAsyncKeyState(VK_RCONTROL) & 0x8000) != 0,
            (GetAsyncKeyState(VK_LWIN)     & 0x8000) != 0,
            (GetAsyncKeyState(VK_RWIN)     & 0x8000) != 0);

        const bool deadKeyPending = self->deadKeySm.IsPending();

        // Fast early exit when neither a trigger modifier is down nor a dead-key accent is pending
        if (!self->modTracker.HasAnyTriggerModifierDown() && !deadKeyPending) {
            return CallNextHookEx(nullptr, nCode, wParam, lParam);
        }

        // Never intercept Windows Secure Attention Sequence (Ctrl + Alt + Delete)!
        if (vk == VK_DELETE &&
            (self->modTracker.lCtrlDown || self->modTracker.rCtrlDown) &&
            (self->modTracker.lAltDown  || self->modTracker.rAltDown)) {
            self->deadKeySm.Clear();
            return CallNextHookEx(nullptr, nCode, wParam, lParam);
        }

        const bool shiftHeld = self->modTracker.IsShiftHeld();

        // Snapshot cached focus state (< 30ns, never blocks on UIA!) and detect stale foreground transitions
        const HWND liveFg = GetForegroundWindow();
        CachedFocusState focus{};
        {
            std::lock_guard<std::mutex> lock(self->focusMutex);
            focus = self->focusCache;
        }
        const bool fgStale = (liveFg != nullptr && liveFg != focus.fgHwnd);
        if (fgStale) {
            if (const DWORD wtid = self->workerThreadId.load(std::memory_order_acquire)) {
                PostThreadMessageW(wtid, WM_MACINPUT_REFRESH_FOCUS, 0, 0);
            }
        }
        if (!fgStale && focus.fgIsGameOrAntiCheat) {
            self->deadKeySm.Clear();
            return CallNextHookEx(nullptr, nCode, wParam, lParam);
        }

        // Snapshot compiled config (< 30ns)
        bool                    charsOn       = false;
        MacInputTriggerKey      charsTrig     = MacInputTriggerKey::CapsLock;
        MacDeadKeyMode          deadKeyMode   = MacDeadKeyMode::NoCombine;
        bool                    gdocsPng      = false;
        uint32_t                gdocsPngSize  = kDefaultGoogleDocsPngSizePx;
        wchar_t                 mappedCh      = 0;
        bool                    subOn         = false;
        MacInputTriggerKey      subTrig       = MacInputTriggerKey::CapsLock;
        MacSubwordFallbackMode  subFb         = MacSubwordFallbackMode::FallbackCtrlWord;
        MacSubwordVsCodeMode    subVsCodeMode = MacSubwordVsCodeMode::AutoHybrid;
        MacSubwordJetBrainsMode subJbMode     = MacSubwordJetBrainsMode::KeymapBridge;
        {
            std::lock_guard<std::mutex> lock(self->cfgMutex);
            charsOn      = self->rtCfg.specialCharsEnabled;
            charsTrig    = self->rtCfg.effCharsTrigger;
            deadKeyMode  = self->rtCfg.specialCharsDeadKeyMode;
            gdocsPng     = self->rtCfg.googleDocsPngPaste;
            gdocsPngSize = self->rtCfg.googleDocsPngSize;
            if (charsOn && !isExt && sc < 128u) {
                mappedCh = shiftHeld ? self->rtCfg.layerShift[sc] : self->rtCfg.layerNormal[sc];
            }
            subOn         = self->rtCfg.subwordNavEnabled;
            subTrig       = self->rtCfg.effSubwordTrigger;
            subFb         = self->rtCfg.subwordFallbackMode;
            subVsCodeMode = self->rtCfg.subwordVsCodeMode;
            subJbMode     = self->rtCfg.subwordJetBrainsMode;
        }

        // 2b. Complete or cancel an armed 2-step macOS combining dead key before normal shortcut routing
        if (deadKeyPending) {
            const bool combineStillValid =
                charsOn && deadKeyMode == MacDeadKeyMode::CombineActive && (fgStale || !focus.fgExcludedChars);
            if (!combineStillValid) {
                self->deadKeySm.Clear();
            } else {
                const bool isNextMatchedShortcut =
                    (mappedCh != 0) && self->modTracker.MatchesTrigger(charsTrig);
                const bool isSubwordChord =
                    subOn && (fgStale || !focus.fgExcludedSubword) &&
                    self->modTracker.MatchesTrigger(subTrig) &&
                    (vk == VK_LEFT || vk == VK_RIGHT || vk == VK_BACK || vk == VK_DELETE);

                if (isSubwordChord) {
                    self->deadKeySm.Clear();
                } else if (!isNextMatchedShortcut) {
                    const bool capsOn   = (GetKeyState(VK_CAPITAL) & 0x0001) != 0;
                    const bool upper    = shiftHeld ^ capsOn;
                    const bool ctrlHeld = self->modTracker.lCtrlDown || self->modTracker.rCtrlDown;
                    const bool altHeld  = self->modTracker.lAltDown  || self->modTracker.rAltDown;
                    const bool winHeld  = self->modTracker.lWinDown  || self->modTracker.rWinDown;
                    const auto step = self->deadKeySm.OnFollowUpKeyDown(
                        vk, sc, isExt, upper, ctrlHeld, altHeld, winHeld,
                        reinterpret_cast<uintptr_t>(liveFg), GetTickCount64());

                    if (step.action == MacDeadKeyAction::CancelSwallow) {
                        if (sc < 256u) swArr[sc] = true;
                        return 1;
                    }
                    if (step.action == MacDeadKeyAction::EmitSingle ||
                        step.action == MacDeadKeyAction::EmitAndReplayOrigKey)
                    {
                        if (sc < 256u) swArr[sc] = true;
                        InputWorkItem item{};
                        item.kind                      = WorkKind::SendUnicodeChar;
                        item.unicodeChar               = step.outChar1;
                        item.replayOrigKeyAfterUnicode = (step.action == MacDeadKeyAction::EmitAndReplayOrigKey);
                        item.googleDocsPngPaste        = gdocsPng;
                        item.googleDocsPngSize         = gdocsPngSize;
                        item.verifyLiveFocus           = fgStale;
                        item.origVk                    = vk;
                        item.origScan                  = sc;
                        item.origIsExt                 = isExt;
                        item.shiftHeld                 = shiftHeld;
                        item.lShiftHeld                = self->modTracker.lShiftDown;
                        item.rShiftHeld                = self->modTracker.rShiftDown;
                        item.effectiveTrigger          = charsTrig;
                        self->EnqueueWork(item);
                        return 1;
                    }
                    // CancelPassthrough / None: fall through to normal handling
                }
            }
        }

        // 3. Always pass through critical OS / Saeot system shortcuts untouched!
        if (vk == VK_TAB || vk == VK_F4 || vk == VK_ESCAPE || vk == VK_SPACE ||
            vk == VK_RETURN || vk == VK_F12) {
            return CallNextHookEx(nullptr, nCode, wParam, lParam);
        }

        if (!self->modTracker.HasAnyTriggerModifierDown()) {
            return CallNextHookEx(nullptr, nCode, wParam, lParam);
        }

        auto fillSuppressionIntoItem = [&](InputWorkItem& item) {
            self->CancelCapsHoldTimer();
            item.hadSuppressedLAlt  = self->modTracker.lAltSuppressed;
            item.hadSuppressedRAlt  = self->modTracker.rAltSuppressed;
            item.hadSuppressedLCtrl = self->modTracker.lCtrlSuppressed;
            item.hadSuppressedRCtrl = self->modTracker.rCtrlSuppressed;
            const auto plan = self->modTracker.BeginTriggerSuppression();
            item.releaseLAlt            = plan.releaseLAlt;
            item.releaseRAlt            = plan.releaseRAlt;
            item.releaseLCtrl           = plan.releaseLCtrl;
            item.releaseRCtrl           = plan.releaseRCtrl;
            item.revertPromotedCapsLock = plan.revertPromotedCapsLock;
        };

        // 4. Feature A: macOS Special Character Shortcuts (physical scanCode; optional 2-step dead-key combining)
        //    If a shortcut checkbox is disabled, mappedCh == 0 -> passes original Trigger + Key through untouched!
        if (charsOn && mappedCh != 0 && (fgStale || !focus.fgExcludedChars) &&
            self->modTracker.MatchesTrigger(charsTrig))
        {
            const auto step = self->deadKeySm.OnMatchedShortcut(
                sc, shiftHeld, mappedCh,
                deadKeyMode == MacDeadKeyMode::CombineActive,
                reinterpret_cast<uintptr_t>(liveFg),
                GetTickCount64());

            if (sc < 256u) swArr[sc] = true;
            InputWorkItem item{};
            item.kind               = WorkKind::SendUnicodeChar;
            item.unicodeChar        = (step.action == MacDeadKeyAction::ArmedSwallow) ? 0 : step.outChar1;
            item.unicodeChar2       = (step.action == MacDeadKeyAction::EmitPair) ? step.outChar2 : 0;
            item.googleDocsPngPaste = gdocsPng;
            item.googleDocsPngSize  = gdocsPngSize;
            item.verifyLiveFocus    = fgStale;
            item.origVk             = vk;
            item.origScan           = sc;
            item.origIsExt          = isExt;
            item.shiftHeld          = shiftHeld;
            item.lShiftHeld         = self->modTracker.lShiftDown;
            item.rShiftHeld         = self->modTracker.rShiftDown;
            item.effectiveTrigger   = charsTrig;
            fillSuppressionIntoItem(item);
            self->EnqueueWork(item);
            return 1;
        }

        // 5. Feature B: macOS-Style Subword (CamelCase + Symbol) Cursor Navigation & Deletion
        //    Trigger + (Shift?) + Left/Right moves/selects; Trigger + Backspace/Delete erases one subword!
        const bool isSubwordMove   = (vk == VK_LEFT || vk == VK_RIGHT);
        const bool isSubwordDelete = (vk == VK_BACK || vk == VK_DELETE) && !shiftHeld &&
                                     !(vk == VK_DELETE && subTrig == MacInputTriggerKey::CtrlAlt);
        if (subOn && (isSubwordMove || isSubwordDelete) && (fgStale || !focus.fgExcludedSubword) &&
            self->modTracker.MatchesTrigger(subTrig))
        {
            auto markCapsNonInterceptedChord = [&]() {
                if (subTrig == MacInputTriggerKey::CapsLock && !self->modTracker.capsLockPromotedToHold) {
                    self->CancelCapsHoldTimer();
                    self->modTracker.capsLockUsedAsChord = true;
                }
            };

            SubwordAction action = SubwordAction::MoveLeft;
            if (vk == VK_RIGHT)       action = SubwordAction::MoveRight;
            else if (vk == VK_BACK)   action = SubwordAction::DeleteBackward;
            else if (vk == VK_DELETE) action = SubwordAction::DeleteForward;

            const bool useFKeyIdeBridge = DoesIdeBridgeUseFunctionKeyTranslation(subTrig);

            // JetBrains IDE policy (when foreground is confirmed, not stale):
            if (!fgStale && focus.fgIsJetBrainsIde) {
                if (subJbMode == MacSubwordJetBrainsMode::KeymapBridge &&
                    useFKeyIdeBridge && focus.fgJetBrainsBridgeLinked) {
                    if (sc < 256u) swArr[sc] = true;
                    InputWorkItem item{};
                    item.kind             = WorkKind::SendIdeBridgeKey;
                    item.subwordAction    = action;
                    item.shiftHeld        = shiftHeld;
                    item.effectiveTrigger = subTrig;
                    fillSuppressionIntoItem(item);
                    self->EnqueueWork(item);
                    return 1;
                }
                return CallNextHookEx(nullptr, nCode, wParam, lParam);
            }

            // VS Code family & Electron/Monaco policy (when foreground is confirmed, not stale):
            bool allowTsfRead = false;
            if (!fgStale && focus.fgIsVsCodeFamily) {
                if (subVsCodeMode == MacSubwordVsCodeMode::None) {
                    return CallNextHookEx(nullptr, nCode, wParam, lParam);
                }
                if ((subVsCodeMode == MacSubwordVsCodeMode::AutoHybrid ||
                     subVsCodeMode == MacSubwordVsCodeMode::KeybindingsBridge) &&
                    focus.fgVsCodeBridgeLinked) {
                    if (useFKeyIdeBridge) {
                        if (sc < 256u) swArr[sc] = true;
                        InputWorkItem item{};
                        item.kind             = WorkKind::SendIdeBridgeKey;
                        item.subwordAction    = action;
                        item.shiftHeld        = shiftHeld;
                        item.effectiveTrigger = subTrig;
                        fillSuppressionIntoItem(item);
                        self->EnqueueWork(item);
                        return 1;
                    }
                    return CallNextHookEx(nullptr, nCode, wParam, lParam);
                }
                if (subVsCodeMode == MacSubwordVsCodeMode::AutoHybrid ||
                    subVsCodeMode == MacSubwordVsCodeMode::TsfInProcess) {
                    allowTsfRead = true;
                }
            } else if (!fgStale && focus.fgIsElectronMonaco) {
                if (subVsCodeMode == MacSubwordVsCodeMode::AutoHybrid ||
                    subVsCodeMode == MacSubwordVsCodeMode::TsfInProcess) {
                    allowTsfRead = true;
                }
            }

            // Preserve native Browser / Explorer Back & Forward strictly for Alt + Left/Right on confirmed non-edit surfaces.
            // CapsLock / RightCtrl and Backspace/Delete are NEVER browser Back/Forward and always probe live focus!
            if (ShouldBlockSubwordForNonEditSurface(subTrig, isSubwordMove, focus.focusKnownNonEdit, allowTsfRead, fgStale)) {
                markCapsNonInterceptedChord();
                return CallNextHookEx(nullptr, nCode, wParam, lParam);
            }

            // Password fields are never inspected by UIA/TSF: immediately apply fallback or passthrough.
            if (!fgStale && focus.focusIsPassword) {
                if (subFb == MacSubwordFallbackMode::PassthroughOriginal) {
                    markCapsNonInterceptedChord();
                    return CallNextHookEx(nullptr, nCode, wParam, lParam);
                }
                if (sc < 256u) swArr[sc] = true;
                InputWorkItem item{};
                item.kind             = WorkKind::SubwordFallbackCtrl;
                item.subwordAction    = action;
                item.shiftHeld        = shiftHeld;
                item.fallbackMode     = subFb;
                item.effectiveTrigger = subTrig;
                fillSuppressionIntoItem(item);
                self->EnqueueWork(item);
                return 1;
            }

            // Route to worker so live Win32 Edit / TSF / UIA probing always runs (even when Chromium/Firefox/WinUI
            // hadn't activated lazy UIA before the first keystroke!), cleanly falling back if unavailable.
            if (sc < 256u) swArr[sc] = true;
            InputWorkItem item{};
            item.kind             = WorkKind::SubwordNavigate;
            item.subwordAction    = action;
            item.allowTsfRead     = allowTsfRead;
            item.verifyLiveFocus  = fgStale;
            item.shiftHeld        = shiftHeld;
            item.fallbackMode     = subFb;
            item.effectiveTrigger = subTrig;
            fillSuppressionIntoItem(item);
            self->EnqueueWork(item);
            return 1;
        }

        return CallNextHookEx(nullptr, nCode, wParam, lParam);
    }

    void WorkerThreadMain() {
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        workerThreadId.store(GetCurrentThreadId(), std::memory_order_release);
        // Ensure a Win32 message queue exists before returning control
        MSG initMsg{};
        PeekMessageW(&initMsg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);

        HRESULT hrCom = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        IUIAutomation* uia = nullptr;
        auto ensureUiaInitialized = [&]() -> IUIAutomation* {
            if (!uia && (SUCCEEDED(hrCom) || hrCom == RPC_E_CHANGED_MODE)) {
                CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&uia));
            }
            return uia;
        };

        // CRITICAL WINDOWS 11 PERFORMANCE FIX:
        // NEVER register global IUIAutomation::AddFocusChangedEventHandler()! A single out-of-process
        // global UIA FocusChanged subscriber forces Windows 11 XAML (SystemSettings.exe, explorer.exe,
        // ShellHost.exe) and Chromium/Electron across the ENTIRE desktop to permanently spin up their
        // full accessibility trees on every click and page transition!
        // Instead, rely on lightweight Win32 EVENT_SYSTEM_FOREGROUND + EVENT_OBJECT_FOCUS (zero UIA
        // activation!) and initialize IUIAutomation strictly on demand when a shortcut is actually used.
        HWINEVENTHOOK hEvFg = SetWinEventHook(
            EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
            nullptr, OnFocusWinEvent, 0, 0,
            WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        HWINEVENTHOOK hEvFocus = SetWinEventHook(
            EVENT_OBJECT_FOCUS, EVENT_OBJECT_FOCUS,
            nullptr, OnFocusWinEvent, 0, 0,
            WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);

        SaeotTsfReadIpc* tsfIpc = nullptr;
        HANDLE hTsfMap = CreateOrOpenTsfReadIpcMapping(/*createIfMissing=*/true, &tsfIpc);
        const UINT wmTsfQuery = RegisterWindowMessageW(kTsfReadQueryMessageName);

        // Populate initial focus cache immediately (zero UIA unless Alt-trigger subword needs it)
        RefreshFocusCacheOnWorker(nullptr);

        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (msg.message == WM_MACINPUT_REFRESH_FOCUS) {
                // Coalesce rapid focus bursts
                MSG peek{};
                while (PeekMessageW(&peek, nullptr, WM_MACINPUT_REFRESH_FOCUS, WM_MACINPUT_REFRESH_FOCUS, PM_REMOVE)) {}
                bool wantPassiveUia = false;
                {
                    std::lock_guard<std::mutex> lock(cfgMutex);
                    wantPassiveUia = rtCfg.subwordNavEnabled &&
                                     (rtCfg.effSubwordTrigger == MacInputTriggerKey::LeftAlt ||
                                      rtCfg.effSubwordTrigger == MacInputTriggerKey::RightAlt);
                }
                RefreshFocusCacheOnWorker(wantPassiveUia ? ensureUiaInitialized() : nullptr);
            } else if (msg.message == WM_MACINPUT_WORK) {
                for (;;) {
                    InputWorkItem item{};
                    {
                        std::lock_guard<std::mutex> lock(workMutex);
                        if (workQueue.empty()) break;
                        item = workQueue.front();
                        workQueue.pop();
                    }

                    if (item.kind == WorkKind::TapCapsLock) {
                        SendTapCapsLockWork();
                    } else if (item.kind == WorkKind::HoldCapsLockDown) {
                        SendHoldCapsLockDownWork();
                    } else if (item.kind == WorkKind::ReleaseCapsLockUp) {
                        SendReleaseCapsLockUpWork();
                    } else if (item.kind == WorkKind::SendIdeBridgeKey) {
                        SendIdeBridgeKeyWork(item);
                    } else if (item.kind == WorkKind::SendUnicodeChar) {
                        if (item.verifyLiveFocus) {
                            RefreshFocusCacheOnWorker(nullptr);
                        }
                        CachedFocusState liveFocus{};
                        {
                            std::lock_guard<std::mutex> lock(focusMutex);
                            liveFocus = focusCache;
                        }
                        if (liveFocus.fgIsGameOrAntiCheat || liveFocus.fgExcludedChars) {
                            FlushTriggerReleaseIfNeeded(item);
                            if (item.origVk != 0) {
                                std::vector<INPUT> replay;
                                AppendKeyInput(replay, item.origVk, false, item.origIsExt);
                                AppendKeyInput(replay, item.origVk, true,  item.origIsExt);
                                SendInput(static_cast<UINT>(replay.size()), replay.data(), sizeof(INPUT));
                            }
                        } else if (item.unicodeChar != 0 && item.unicodeChar2 != 0 && item.googleDocsPngPaste) {
                            // Flush preceding standalone dead-key accent first, then allow Google Docs PNG fallback on char 2
                            InputWorkItem first = item;
                            first.unicodeChar2 = 0;
                            first.replayOrigKeyAfterUnicode = false;
                            SendUnicodeCharWork(first);

                            InputWorkItem second{};
                            second.kind               = WorkKind::SendUnicodeChar;
                            second.unicodeChar        = item.unicodeChar2;
                            second.googleDocsPngPaste = item.googleDocsPngPaste;
                            second.googleDocsPngSize  = item.googleDocsPngSize;
                            second.shiftHeld          = item.shiftHeld;
                            second.lShiftHeld         = item.lShiftHeld;
                            second.rShiftHeld         = item.rShiftHeld;
                            if (!TryPasteTransparentPngInGoogleDocs(
                                    ensureUiaInitialized(), second, liveFocus.fgProcLower, physLShiftDown, physRShiftDown)) {
                                SendUnicodeCharWork(second);
                            }
                        } else if (item.unicodeChar != 0 && item.unicodeChar2 == 0 && !item.replayOrigKeyAfterUnicode &&
                                   TryPasteTransparentPngInGoogleDocs(
                                       item.googleDocsPngPaste ? ensureUiaInitialized() : nullptr,
                                       item, liveFocus.fgProcLower, physLShiftDown, physRShiftDown)) {
                            // Handled by Google Docs high-res transparent PNG paste fallback
                        } else {
                            SendUnicodeCharWork(item);
                        }
                    } else if (item.kind == WorkKind::SubwordFallbackCtrl) {
                        SendCtrlWordFallback(item);
                        lastSyntheticArrowTick = GetTickCount64();
                    } else if (item.kind == WorkKind::SubwordNavigate) {
                        if (item.verifyLiveFocus) {
                            RefreshFocusCacheOnWorker(nullptr);
                            CachedFocusState lf{};
                            {
                                std::lock_guard<std::mutex> lock(focusMutex);
                                lf = focusCache;
                            }
                            MacSubwordVsCodeMode vscMode = MacSubwordVsCodeMode::AutoHybrid;
                            MacSubwordJetBrainsMode jbMode = MacSubwordJetBrainsMode::KeymapBridge;
                            {
                                std::lock_guard<std::mutex> lock(cfgMutex);
                                vscMode = rtCfg.subwordVsCodeMode;
                                jbMode  = rtCfg.subwordJetBrainsMode;
                            }
                            if (lf.fgIsGameOrAntiCheat || lf.fgExcludedSubword) {
                                SendOriginalPassthroughReplay(item);
                                lastSyntheticArrowTick = GetTickCount64();
                                continue;
                            }
                            const bool useFKeyIdeBridge = DoesIdeBridgeUseFunctionKeyTranslation(item.effectiveTrigger);
                            if (lf.fgIsJetBrainsIde) {
                                if (jbMode == MacSubwordJetBrainsMode::KeymapBridge && useFKeyIdeBridge && lf.fgJetBrainsBridgeLinked) {
                                    SendIdeBridgeKeyWork(item);
                                } else {
                                    SendOriginalPassthroughReplay(item);
                                }
                                lastSyntheticArrowTick = GetTickCount64();
                                continue;
                            }
                            if (lf.fgIsVsCodeFamily) {
                                if (vscMode == MacSubwordVsCodeMode::None) {
                                    SendOriginalPassthroughReplay(item);
                                    lastSyntheticArrowTick = GetTickCount64();
                                    continue;
                                }
                                if ((vscMode == MacSubwordVsCodeMode::AutoHybrid || vscMode == MacSubwordVsCodeMode::KeybindingsBridge) &&
                                    lf.fgVsCodeBridgeLinked) {
                                    if (useFKeyIdeBridge) SendIdeBridgeKeyWork(item);
                                    else                  SendOriginalPassthroughReplay(item);
                                    lastSyntheticArrowTick = GetTickCount64();
                                    continue;
                                }
                                if (vscMode == MacSubwordVsCodeMode::AutoHybrid || vscMode == MacSubwordVsCodeMode::TsfInProcess) {
                                    item.allowTsfRead = true;
                                }
                            } else if (lf.fgIsElectronMonaco &&
                                       (vscMode == MacSubwordVsCodeMode::AutoHybrid || vscMode == MacSubwordVsCodeMode::TsfInProcess)) {
                                item.allowTsfRead = true;
                            }
                            if (lf.focusIsPassword) {
                                if (item.fallbackMode == MacSubwordFallbackMode::FallbackCtrlWord) SendCtrlWordFallback(item);
                                else SendOriginalPassthroughReplay(item);
                                lastSyntheticArrowTick = GetTickCount64();
                                continue;
                            }
                        }
                        // On rapid consecutive subword presses / key-repeat, give the target app's
                        // message queue one frame (~18-22ms) to finish processing the previous synthetic
                        // SendInput batch so UIA/TSF reads the updated caret & post-delete text!
                        if (lastSyntheticArrowTick != 0) {
                            const ULONGLONG pacingMs = IsSubwordDeleteAction(item.subwordAction) ? 22ULL : 18ULL;
                            const ULONGLONG elapsed  = GetTickCount64() - lastSyntheticArrowTick;
                            if (elapsed < pacingMs) {
                                Sleep(static_cast<DWORD>(pacingMs - elapsed));
                            }
                        }
                        bool wasPassword = false;
                        bool done = TrySubwordViaWin32Edit(item);
                        if (done && item.shiftHeld) {
                            lastSyntheticArrowTick = GetTickCount64();
                        } else if (!done) {
                            done = TrySubwordViaScintilla(item);
                            if (!done) {
                                if (item.allowTsfRead && tsfIpc) {
                                    done = TrySubwordViaInProcessTsf(tsfIpc, wmTsfQuery, item, wasPassword);
                                }
                                if (!done && !wasPassword) {
                                    std::wstring liveFgProc;
                                    {
                                        std::lock_guard<std::mutex> lock(focusMutex);
                                        liveFgProc = focusCache.fgProcLower;
                                    }
                                    done = TrySubwordViaUia(ensureUiaInitialized(), item, liveFgProc, wasPassword);
                                }
                                if (done) {
                                    lastSyntheticArrowTick = GetTickCount64();
                                }
                            }
                        }
                        if (!done) {
                            if (item.fallbackMode == MacSubwordFallbackMode::FallbackCtrlWord) {
                                SendCtrlWordFallback(item);
                                lastSyntheticArrowTick = GetTickCount64();
                            } else {
                                SendOriginalPassthroughReplay(item);
                                lastSyntheticArrowTick = GetTickCount64();
                            }
                        }
                    }
                }
            } else {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }

        CloseTsfReadIpcMapping(hTsfMap, tsfIpc);

        if (hEvFocus) UnhookWinEvent(hEvFocus);
        if (hEvFg)    UnhookWinEvent(hEvFg);
        if (uia)      uia->Release();
        if (SUCCEEDED(hrCom)) CoUninitialize();
        workerThreadId.store(0, std::memory_order_release);
    }

    void HookThreadMain() {
        hookThreadId.store(GetCurrentThreadId(), std::memory_order_release);
        MSG initMsg{};
        PeekMessageW(&initMsg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);

        // Hidden top-level window (NOT HWND_MESSAGE) so we receive WM_WTSSESSION_CHANGE (Win+L unlock / RDP)
        // and WM_POWERBROADCAST (Sleep/Hibernate resume) to automatically refresh WH_KEYBOARD_LL!
        WNDCLASSEXW wc{ sizeof(wc) };
        wc.lpfnWndProc   = SessionWatcherWndProc;
        wc.hInstance     = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"SaeotMacInputSessionWatcher";
        RegisterClassExW(&wc);
        HWND hWatchWnd = CreateWindowExW(
            0, wc.lpszClassName, L"saeot MacInput Watcher", 0,
            0, 0, 0, 0, nullptr, nullptr, wc.hInstance, nullptr);

        using FnWtsReg   = BOOL(WINAPI*)(HWND, DWORD);
        using FnWtsUnreg = BOOL(WINAPI*)(HWND);
        HMODULE hWts = nullptr;
        FnWtsUnreg pWtsUnreg = nullptr;
        bool wtsRegistered = false;
        if (hWatchWnd) {
            hWts = LoadLibraryW(L"wtsapi32.dll");
            if (hWts) {
                auto pWtsReg = reinterpret_cast<FnWtsReg>(GetProcAddress(hWts, "WTSRegisterSessionNotification"));
                pWtsUnreg    = reinterpret_cast<FnWtsUnreg>(GetProcAddress(hWts, "WTSUnRegisterSessionNotification"));
                if (pWtsReg && pWtsReg(hWatchWnd, 0u /*NOTIFY_FOR_THIS_SESSION*/)) {
                    wtsRegistered = true;
                }
            }
        }

        ReinstallKeyboardHookOnHookThread(true, L"startup");
        hookInitDone.store(true, std::memory_order_release);

        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (msg.message == WM_MACINPUT_REHOOK) {
                const bool force = (msg.wParam != 0);
                ReinstallKeyboardHookOnHookThread(force, force ? L"explicit_sync" : L"retry");
                continue;
            }
            if (msg.message == WM_TIMER && msg.hwnd == nullptr &&
                capsHoldTimerId != 0 && msg.wParam == capsHoldTimerId)
            {
                CancelCapsHoldTimer();
                if (modTracker.PromoteCapsLockHold()) {
                    InputWorkItem hold{};
                    hold.kind = WorkKind::HoldCapsLockDown;
                    EnqueueWork(hold);
                }
                continue;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        CancelCapsHoldTimer();
        if (activeHookHandle) {
            UnhookWindowsHookEx(activeHookHandle);
            activeHookHandle = nullptr;
            LogMessage(L"MacInput", L"WH_KEYBOARD_LL hook removed cleanly.");
        }
        if (wtsRegistered && hWatchWnd && pWtsUnreg) {
            pWtsUnreg(hWatchWnd);
        }
        if (hWts) {
            FreeLibrary(hWts);
        }
        if (hWatchWnd) {
            DestroyWindow(hWatchWnd);
        }
        hookActive.store(false, std::memory_order_release);
        hookThreadId.store(0, std::memory_order_release);
    }

    void StartThreads() {
        if (running.load(std::memory_order_acquire)) return;
        s_activeInstance = this;
        hookInitDone.store(false, std::memory_order_release);
        running.store(true, std::memory_order_release);
        workerThread = std::thread([this]() { WorkerThreadMain(); });
        hookThread   = std::thread([this]() { HookThreadMain(); });
        for (int i = 0; i < 40 && !hookInitDone.load(std::memory_order_acquire); ++i) {
            Sleep(5);
        }
    }

    void StopThreads() {
        if (!running.load(std::memory_order_acquire)) return;
        running.store(false, std::memory_order_release);

        // Wait briefly for threads to register IDs if stop happened immediately after start
        for (int i = 0; i < 40 && (hookThreadId.load() == 0 || workerThreadId.load() == 0); ++i) {
            Sleep(5);
        }
        if (const DWORD htid = hookThreadId.load(std::memory_order_acquire)) {
            PostThreadMessageW(htid, WM_QUIT, 0, 0);
        }
        if (const DWORD wtid = workerThreadId.load(std::memory_order_acquire)) {
            PostThreadMessageW(wtid, WM_QUIT, 0, 0);
        }
        if (hookThread.joinable())   hookThread.join();
        if (workerThread.joinable()) workerThread.join();

        {
            std::lock_guard<std::mutex> lock(workMutex);
            while (!workQueue.empty()) workQueue.pop();
        }
        if (s_activeInstance == this) {
            s_activeInstance = nullptr;
        }
    }
};

MacInputEngine::Impl* MacInputEngine::Impl::s_activeInstance = nullptr;

// ============================================================================
// MacInputEngine Public API
// ============================================================================
MacInputEngine::MacInputEngine() : m_impl(new Impl()) {
    m_impl->isKr103106 = IsKorean103106Keyboard();
}

MacInputEngine::~MacInputEngine() {
    Stop();
    delete m_impl;
    m_impl = nullptr;
}

void MacInputEngine::ReloadAndSync(bool saeotEnabled, bool interactiveDesktopMode) {
    if (!m_impl) return;

    MacInputSettings settings{};
    LoadMacInputSettings(settings);

    const bool isKr = IsKorean103106Keyboard();
    {
        std::lock_guard<std::mutex> lock(m_impl->cfgMutex);
        m_impl->isKr103106 = isKr;
        m_impl->rtCfg      = CompileRuntimeConfig(settings, isKr);
    }

    if (!settings.IsAnyFeatureEnabled()) {
        m_impl->suspendedAntiCheat.store(false, std::memory_order_release);
        m_impl->StopThreads();
        m_impl->SetRuntimeStatus(kMacInputStateOff);
        return;
    }
    if (!interactiveDesktopMode) {
        m_impl->suspendedAntiCheat.store(false, std::memory_order_release);
        m_impl->StopThreads();
        m_impl->SetRuntimeStatus(kMacInputStateNonInteractive);
        LogMessage(L"MacInput", L"macOS input enabled in config, but saeot_svc is running in non-interactive Session 0 (cannot install desktop hook).");
        return;
    }
    if (!saeotEnabled) {
        m_impl->suspendedAntiCheat.store(false, std::memory_order_release);
        m_impl->StopThreads();
        m_impl->SetRuntimeStatus(kMacInputStateServicePaused);
        return;
    }

    std::wstring matchedAc;
    const bool acActive = IsAnyActiveAntiCheatOrGameRunning(&matchedAc);
    const bool prevAc   = m_impl->suspendedAntiCheat.exchange(acActive, std::memory_order_acq_rel);
    if (acActive) {
        std::wstring prevBlocker;
        {
            std::lock_guard<std::mutex> lock(m_impl->statusMutex);
            prevBlocker = m_impl->lastBlockerProc;
        }
        if (m_impl->running.load(std::memory_order_acquire) || !prevAc || prevBlocker != matchedAc) {
            LogMessage(L"MacInput", L"Active game/anti-cheat detected (%s) — pausing WH_KEYBOARD_LL hook until it exits.", matchedAc.c_str());
        }
        m_impl->StopThreads();
        m_impl->SetRuntimeStatus(kMacInputStateSuspendedAc, 0u, matchedAc);
        return;
    }

    if (!m_impl->running.load(std::memory_order_acquire)) {
        m_impl->StartThreads();
    } else {
        // Explicit reload/apply: re-verify hook health (and cleanly re-install if Windows silently dropped it!)
        if (const DWORD htid = m_impl->hookThreadId.load(std::memory_order_acquire)) {
            PostThreadMessageW(htid, WM_MACINPUT_REHOOK, 1, 0);
        }
        if (const DWORD wtid = m_impl->workerThreadId.load(std::memory_order_acquire)) {
            PostThreadMessageW(wtid, WM_MACINPUT_REFRESH_FOCUS, 0, 0);
        }
    }
}

void MacInputEngine::PeriodicSafetyCheck(bool saeotEnabled, bool interactiveDesktopMode) {
    if (!m_impl) return;

    bool anyEnabled = false;
    {
        std::lock_guard<std::mutex> lock(m_impl->cfgMutex);
        anyEnabled = m_impl->rtCfg.specialCharsEnabled || m_impl->rtCfg.subwordNavEnabled;
    }
    if (!anyEnabled) {
        if (m_impl->running.load(std::memory_order_acquire)) {
            m_impl->StopThreads();
        }
        m_impl->suspendedAntiCheat.store(false, std::memory_order_release);
        m_impl->SetRuntimeStatus(kMacInputStateOff);
        return;
    }
    if (!interactiveDesktopMode) {
        if (m_impl->running.load(std::memory_order_acquire)) {
            m_impl->StopThreads();
        }
        m_impl->suspendedAntiCheat.store(false, std::memory_order_release);
        m_impl->SetRuntimeStatus(kMacInputStateNonInteractive);
        return;
    }
    if (!saeotEnabled) {
        if (m_impl->running.load(std::memory_order_acquire)) {
            m_impl->StopThreads();
        }
        m_impl->suspendedAntiCheat.store(false, std::memory_order_release);
        m_impl->SetRuntimeStatus(kMacInputStateServicePaused);
        return;
    }

    std::wstring matchedAc;
    const bool acActive = IsAnyActiveAntiCheatOrGameRunning(&matchedAc);
    const bool prevAc   = m_impl->suspendedAntiCheat.exchange(acActive, std::memory_order_acq_rel);

    if (acActive) {
        std::wstring prevBlocker;
        {
            std::lock_guard<std::mutex> lock(m_impl->statusMutex);
            prevBlocker = m_impl->lastBlockerProc;
        }
        if (m_impl->running.load(std::memory_order_acquire) || !prevAc || prevBlocker != matchedAc) {
            LogMessage(L"MacInput", L"Active game/anti-cheat detected (%s) — removing WH_KEYBOARD_LL hook.", matchedAc.c_str());
        }
        if (m_impl->running.load(std::memory_order_acquire)) {
            m_impl->StopThreads();
        }
        m_impl->SetRuntimeStatus(kMacInputStateSuspendedAc, 0u, matchedAc);
    } else {
        if (prevAc) {
            LogMessage(L"MacInput", L"Active game/anti-cheat exited — restoring macOS input hook.");
        }
        if (!m_impl->running.load(std::memory_order_acquire)) {
            m_impl->StartThreads();
        } else if (!m_impl->hookActive.load(std::memory_order_acquire)) {
            // Self-heal if early-logon SetWindowsHookExW failed before the interactive desktop became ready!
            if (const DWORD htid = m_impl->hookThreadId.load(std::memory_order_acquire)) {
                PostThreadMessageW(htid, WM_MACINPUT_REHOOK, 0, 0);
            }
        }
    }
}

void MacInputEngine::Stop() {
    if (!m_impl) return;
    m_impl->suspendedAntiCheat.store(false, std::memory_order_release);
    m_impl->StopThreads();
    m_impl->SetRuntimeStatus(kMacInputStateOff);
}

bool MacInputEngine::IsHookActive() const noexcept {
    return m_impl && m_impl->hookActive.load(std::memory_order_acquire);
}

bool MacInputEngine::IsSuspendedForAntiCheat() const noexcept {
    return m_impl && m_impl->suspendedAntiCheat.load(std::memory_order_acquire);
}

void MacInputEngine::GetRuntimeStatus(
    SaeotMacInputRuntimeState& outState,
    DWORD& outLastError,
    std::wstring& outBlockerProc) const
{
    outState     = kMacInputStateOff;
    outLastError = 0u;
    outBlockerProc.clear();
    if (!m_impl) return;

    const int raw = m_impl->runtimeState.load(std::memory_order_acquire);
    if (raw >= kMacInputStateOff && raw <= kMacInputStateNonInteractive) {
        outState = static_cast<SaeotMacInputRuntimeState>(raw);
    }
    outLastError = m_impl->lastHookError.load(std::memory_order_acquire);
    std::lock_guard<std::mutex> lock(m_impl->statusMutex);
    outBlockerProc = m_impl->lastBlockerProc;
}

} // namespace saeot::svc
