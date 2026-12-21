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

enum class WorkKind : uint8_t {
    SendUnicodeChar     = 0,
    SubwordNavigate     = 1,
    SubwordFallbackCtrl = 2,
    TapCapsLock         = 3,
    SendIdeBridgeKey    = 4,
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
    bool                    googleDocsPngPaste  = true;
    uint32_t                googleDocsPngSize   = kDefaultGoogleDocsPngSizePx;
    bool                    allowTsfRead        = false;
    bool                    shiftHeld           = false;
    bool                    lShiftHeld          = false;
    bool                    rShiftHeld          = false;
    bool                    releaseLAlt         = false;
    bool                    releaseRAlt         = false;
    bool                    releaseRCtrl        = false;
    bool                    releaseLCtrl        = false;
    bool                    hadSuppressedLAlt   = false;
    bool                    hadSuppressedRAlt   = false;
    bool                    hadSuppressedLCtrl  = false;
    bool                    hadSuppressedRCtrl  = false;
    MacSubwordFallbackMode  fallbackMode        = MacSubwordFallbackMode::FallbackCtrlWord;
    MacInputTriggerKey      effectiveTrigger    = MacInputTriggerKey::LeftAlt;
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
    bool                    specialCharsEnabled  = false;
    MacInputTriggerKey      effCharsTrigger      = MacInputTriggerKey::CapsLock;
    bool                    googleDocsPngPaste   = true;
    uint32_t                googleDocsPngSize    = kDefaultGoogleDocsPngSizePx;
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
    r.specialCharsEnabled  = s.specialCharsEnabled;
    r.effCharsTrigger      = ResolveEffectiveTriggerKey(s.specialCharsTrigger, isKr103106);
    r.googleDocsPngPaste   = s.googleDocsPngPaste;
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

bool IsFullscreenD3DGameActive() noexcept {
    QUERY_USER_NOTIFICATION_STATE quns = QUNS_ACCEPTS_NOTIFICATIONS;
    if (SUCCEEDED(SHQueryUserNotificationState(&quns))) {
        if (quns == QUNS_RUNNING_D3D_FULL_SCREEN) {
            return true;
        }
    }
    return false;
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
}

void SendUnicodeCharWork(const InputWorkItem& item) {
    if (item.unicodeChar == 0) return;
    std::vector<INPUT> inputs;
    inputs.reserve(12);
    AppendReleaseTriggerModifiers(inputs, item);
    AppendUnicodeInput(inputs, item.unicodeChar);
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

// Samples the dominant page background RGB around the current caret (or Google Docs canvas center)
// so inserted transparent PNG glyphs automatically match light, dark, or colored document backgrounds!
uint32_t SampleDocumentBackgroundRgbAtCaret(IUIAutomation* uia, HWND fg) noexcept {
    if (!fg || !IsWindow(fg)) return 0xFFFFFFu;

    RECT fgRect{};
    if (!GetWindowRect(fg, &fgRect) || fgRect.right <= fgRect.left || fgRect.bottom <= fgRect.top) {
        return 0xFFFFFFu;
    }

    auto insideFg = [&](LONG x, LONG y) noexcept -> bool {
        return x >= fgRect.left + 4 && x < fgRect.right - 4 &&
               y >= fgRect.top + 4  && y < fgRect.bottom - 4;
    };

    POINT samplePt{ 0, 0 };
    bool fromCaret = false;

    // 1. Try exact UIA caret bounding rectangle
    if (uia) {
        IUIAutomationElement* elem = nullptr;
        if (SUCCEEDED(uia->GetFocusedElement(&elem)) && elem) {
            IUIAutomationTextRange* range = nullptr;
            IUIAutomationTextPattern2* tp2 = nullptr;
            if (SUCCEEDED(elem->GetCurrentPatternAs(UIA_TextPattern2Id, IID_PPV_ARGS(&tp2))) && tp2) {
                BOOL isActive = FALSE;
                tp2->GetCaretRange(&isActive, &range);
                tp2->Release();
            }
            if (!range) {
                IUIAutomationTextPattern* tp = nullptr;
                if (SUCCEEDED(elem->GetCurrentPatternAs(UIA_TextPatternId, IID_PPV_ARGS(&tp))) && tp) {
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
                SAFEARRAY* sa = nullptr;
                if (SUCCEEDED(range->GetBoundingRectangles(&sa)) && sa) {
                    LONG lb = 0, ub = -1;
                    if (SUCCEEDED(SafeArrayGetLBound(sa, 1, &lb)) &&
                        SUCCEEDED(SafeArrayGetUBound(sa, 1, &ub)) &&
                        (ub - lb + 1) >= 4) {
                        double* vals = nullptr;
                        if (SUCCEEDED(SafeArrayAccessData(sa, reinterpret_cast<void**>(&vals))) && vals) {
                            const LONG cx = static_cast<LONG>(std::lround(vals[0] + vals[2] * 0.5));
                            const LONG cy = static_cast<LONG>(std::lround(vals[1] + vals[3] * 0.5));
                            if ((vals[2] > 0.0 || vals[3] > 0.0) && insideFg(cx, cy)) {
                                samplePt.x = cx;
                                samplePt.y = cy;
                                fromCaret  = true;
                            }
                            SafeArrayUnaccessData(sa);
                        }
                    }
                    SafeArrayDestroy(sa);
                }
                range->Release();
            }
            elem->Release();
        }
    }

    // 2. Fallback: Win32 GUITHREADINFO caret rect
    if (!fromCaret) {
        const DWORD fgTid = GetWindowThreadProcessId(fg, nullptr);
        GUITHREADINFO gti{};
        gti.cbSize = sizeof(gti);
        if (fgTid && GetGUIThreadInfo(fgTid, &gti) && gti.hwndCaret && !IsRectEmpty(&gti.rcCaret)) {
            POINT pt{
                (gti.rcCaret.left + gti.rcCaret.right) / 2,
                (gti.rcCaret.top  + gti.rcCaret.bottom) / 2
            };
            if (ClientToScreen(gti.hwndCaret, &pt) && insideFg(pt.x, pt.y)) {
                samplePt  = pt;
                fromCaret = true;
            }
        }
    }

    // 3. Fallback: Google Docs A4 document canvas center (avoids top toolbar & optional left outline sidebar)
    if (!fromCaret) {
        const LONG w = fgRect.right - fgRect.left;
        const LONG h = fgRect.bottom - fgRect.top;
        samplePt.x = fgRect.left + static_cast<LONG>(w * 0.62);
        samplePt.y = fgRect.top  + static_cast<LONG>(h * 0.45);
    }

    constexpr int kPatch = 33;
    constexpr int kHalf  = kPatch / 2;
    const int vsX = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vsY = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int vsW = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int vsH = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (vsW < kPatch || vsH < kPatch) return 0xFFFFFFu;

    const int srcX = std::clamp<int>(static_cast<int>(samplePt.x) - kHalf, vsX, vsX + vsW - kPatch);
    const int srcY = std::clamp<int>(static_cast<int>(samplePt.y) - kHalf, vsY, vsY + vsH - kPatch);

    HDC hdcScreen = GetDC(nullptr);
    if (!hdcScreen) return 0xFFFFFFu;
    HDC hdcMem = CreateCompatibleDC(hdcScreen);
    if (!hdcMem) {
        ReleaseDC(nullptr, hdcScreen);
        return 0xFFFFFFu;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = kPatch;
    bmi.bmiHeader.biHeight      = -kPatch; // top-down
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    uint32_t* bits = nullptr;
    HBITMAP hBmp = CreateDIBSection(hdcScreen, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits), nullptr, 0);
    uint32_t resultRgb = 0xFFFFFFu;

    if (hBmp && bits) {
        HGDIOBJ oldBmp = SelectObject(hdcMem, hBmp);
        if (BitBlt(hdcMem, 0, 0, kPatch, kPatch, hdcScreen, srcX, srcY, SRCCOPY)) {
            // Find the dominant (mode) color quantized to 5 bits/channel so text strokes & borders are ignored!
            struct ColorBin { uint16_t key; uint32_t count; uint32_t sumR, sumG, sumB; };
            std::vector<ColorBin> bins;
            bins.reserve(64u);

            for (int y = 0; y < kPatch; ++y) {
                for (int x = 0; x < kPatch; ++x) {
                    // Exclude the 3px vertical blinking caret column when sampling directly at the caret
                    if (fromCaret && std::abs(x - kHalf) <= 1) continue;
                    const uint32_t px = bits[y * kPatch + x]; // 0x00RRGGBB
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

            if (!bins.empty()) {
                const auto best = std::max_element(bins.begin(), bins.end(),
                    [](const ColorBin& a, const ColorBin& b) { return a.count < b.count; });
                if (best != bins.end() && best->count > 0) {
                    const uint32_t avgR = best->sumR / best->count;
                    const uint32_t avgG = best->sumG / best->count;
                    const uint32_t avgB = best->sumB / best->count;
                    resultRgb = (avgR << 16) | (avgG << 8) | avgB;
                }
            }
        }
        SelectObject(hdcMem, oldBmp);
        DeleteObject(hBmp);
    }

    DeleteDC(hdcMem);
    ReleaseDC(nullptr, hdcScreen);
    return resultRgb;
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

    // 1. Sample document background around current caret -> choose adaptive high-contrast ink color,
    //    then rasterize a razor-sharp power-of-2 transparent RGBA PNG (default 2048px, RFC 1951 compressed!)
    const uint32_t bgRgb     = SampleDocumentBackgroundRgbAtCaret(uia, fg);
    const uint32_t inkRgb    = ComputeAdaptiveGlyphInkRgbForBackground(bgRgb);
    const uint32_t pngSizePx = NormalizeGoogleDocsPngSizePx(item.googleDocsPngSize);

    std::vector<uint8_t> pngBytes;
    if (!RenderMacSpecialCharToTransparentPng(static_cast<uint32_t>(item.unicodeChar), pngSizePx, inkRgb, pngBytes) ||
        pngBytes.empty()) {
        return false;
    }

    // 2. Snapshot current clipboard formats safely (excluding our own Win11 exclusion markers & GDI handles)
    static const UINT cfPng            = RegisterClipboardFormatW(L"PNG");
    static const UINT cfExcludeMonitor = RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
    static const UINT cfCanHistory     = RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");
    static const UINT cfCanCloud       = RegisterClipboardFormatW(L"CanUploadToCloudClipboard");
    if (cfPng == 0) return false;

    std::vector<SavedClipboardSlot> saved;
    if (!OpenClipboardWithRetry()) return false;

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

    // 4. Release held trigger modifier (and Shift if held so Ctrl+Shift+V plain-text paste isn't triggered!) -> Ctrl+V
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

    // Race-free Shift state restore for seamless consecutive Option+Shift+K () while user holds Shift!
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

    // 5. Give browser ~200ms to consume the PNG DataTransfer item, then restore original clipboard!
    Sleep(200);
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
    inputs.reserve(12);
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
    if (steps == 0) return;
    if (steps > 128u) steps = 128u;
    std::vector<INPUT> inputs;
    inputs.reserve(8 + steps * 2u);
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
    inputs.reserve(10);
    AppendReleaseTriggerModifiers(inputs, item);
    const bool forward = (item.subwordAction == SubwordAction::DeleteForward);
    const WORD delVk   = forward ? VK_DELETE : VK_BACK;
    AppendKeyInput(inputs, delVk, false, forward);
    AppendKeyInput(inputs, delVk, true, forward);
    SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
}

// Selects `steps` characters toward the subword boundary with Shift+Arrow, releases Shift,
// and deletes the selection atomically with VK_BACK (preserves native Undo & never triggers Shift+Del Cut!).
void SendSelectAndDeleteSubword(const InputWorkItem& item, size_t steps) {
    if (steps == 0) return;
    if (steps > 128u) steps = 128u;
    std::vector<INPUT> inputs;
    inputs.reserve(14 + steps * 2u);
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
        if ((GetWindowLongW(hwndEdit, GWL_STYLE) & ES_READONLY) != 0) {
            return true;
        }
        if (item.releaseLAlt || item.releaseRAlt || item.releaseRCtrl || item.releaseLCtrl) {
            std::vector<INPUT> mask;
            AppendReleaseTriggerModifiers(mask, item);
            if (!mask.empty()) {
                SendInput(static_cast<UINT>(mask.size()), mask.data(), sizeof(INPUT));
            }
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
        // Mask Alt so menu bar doesn't open, then move selection directly via EM_SETSEL
        if (item.releaseLAlt || item.releaseRAlt || item.releaseRCtrl || item.releaseLCtrl) {
            std::vector<INPUT> mask;
            AppendReleaseTriggerModifiers(mask, item);
            if (!mask.empty()) {
                SendInput(static_cast<UINT>(mask.size()), mask.data(), sizeof(INPUT));
            }
        }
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
    }
    return true;
}

// UI Automation STA path: works across Chrome, Edge, Firefox, Win11 Notepad, WinUI 3, WPF, Word, Electron, etc.
bool TrySubwordViaUia(IUIAutomation* uia, const InputWorkItem& item, bool& outWasPassword) {
    outWasPassword = false;
    if (!uia) return false;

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

                const std::wstring_view lineView(lineText.data() + sliceStart, sliceEnd - sliceStart);
                const size_t caretOffset = std::min(caretInSlice, lineView.size());

                if (moveRight && caretOffset >= lineView.size()) {
                    if (isDelete) SendDirectDeleteKey(item);
                    else          SendArrowSteps(item, 1);
                    handled = true;
                } else if (!moveRight && caretOffset == 0) {
                    if (isDelete) SendDirectDeleteKey(item);
                    else          SendArrowSteps(item, 1);
                    handled = true;
                } else {
                    const size_t targetOffset = ComputeSubwordBoundary(lineView, caretOffset, moveRight);
                    const size_t steps = CountArrowStepsBetween(lineView, caretOffset, targetOffset);
                    if (steps > 0) {
                        if (isDelete) SendSelectAndDeleteSubword(item, steps);
                        else          SendArrowSteps(item, steps);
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

// Native UIA FocusChanged handler so windowless WinUI 3 / XAML Islands / UWP / WPF controls
// (which do NOT emit Win32 EVENT_OBJECT_FOCUS!) immediately refresh focusCache!
class MacInputUiaFocusHandler final : public IUIAutomationFocusChangedEventHandler {
public:
    explicit MacInputUiaFocusHandler(DWORD workerTid) noexcept : m_workerTid(workerTid) {}

    void Deactivate() noexcept { m_active.store(false, std::memory_order_release); }

    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_INVALIDARG;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, __uuidof(IUIAutomationFocusChangedEventHandler))) {
            *ppv = static_cast<IUIAutomationFocusChangedEventHandler*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override  { return static_cast<ULONG>(InterlockedIncrement(&m_ref)); }
    STDMETHODIMP_(ULONG) Release() override {
        const ULONG r = static_cast<ULONG>(InterlockedDecrement(&m_ref));
        if (r == 0) delete this;
        return r;
    }
    STDMETHODIMP HandleFocusChangedEvent(IUIAutomationElement*) override {
        if (m_active.load(std::memory_order_acquire) && m_workerTid != 0) {
            PostThreadMessageW(m_workerTid, WM_MACINPUT_REFRESH_FOCUS, 0, 0);
        }
        return S_OK;
    }

private:
    volatile LONG     m_ref = 1;
    DWORD             m_workerTid = 0;
    std::atomic<bool> m_active{ true };
};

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
    std::atomic<bool> hookActive{ false };
    std::atomic<bool> suspendedAntiCheat{ false };
    std::atomic<bool> physLShiftDown{ false };
    std::atomic<bool> physRShiftDown{ false };
    std::atomic<DWORD> hookThreadId{ 0 };
    std::atomic<DWORD> workerThreadId{ 0 };

    std::thread hookThread;
    std::thread workerThread;

    // Physical vs logically-suppressed modifier & swallowed-key tracking (accessed strictly on hookThread!)
    MacInputModifierTracker modTracker{};
    std::array<bool, 256> swallowedScanNormal{};
    std::array<bool, 256> swallowedScanExt{};
    ULONGLONG lastSyntheticArrowTick = 0;

    static Impl* s_activeInstance;

    void ResetHookModifierState() noexcept {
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
                    IsFullscreenD3DGameActive();
            }
        }

        MacSubwordVsCodeMode curVsCodeMode = MacSubwordVsCodeMode::AutoHybrid;
        {
            std::lock_guard<std::mutex> lock(cfgMutex);
            next.fgExcludedChars   = ContainsProcName(rtCfg.charsExcluded, next.fgProcLower);
            next.fgExcludedSubword = ContainsProcName(rtCfg.subwordExcluded, next.fgProcLower);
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

        // Probe editable / text-pattern capability for subword navigation
        if (!next.fgIsGameOrAntiCheat && !next.fgExcludedSubword && !next.fgIsJetBrainsIde && fg) {
            DWORD fgTid = GetWindowThreadProcessId(fg, nullptr);
            GUITHREADINFO gti{};
            gti.cbSize = sizeof(gti);
            if (fgTid && GetGUIThreadInfo(fgTid, &gti) && gti.hwndFocus && IsClassicWin32EditClass(gti.hwndFocus)) {
                next.focusIsPassword      = IsClassicEditPassword(gti.hwndFocus);
                next.focusSupportsSubword = !next.focusIsPassword;
                next.focusKnownNonEdit    = false;
            } else if (uia) {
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
        const WORD vk        = static_cast<WORD>(kb->vkCode);
        const WORD sc        = static_cast<WORD>(kb->scanCode & 0xFFu);

        // 1. Update physical vs logically-suppressed modifier states
        if (vk == VK_LSHIFT) self->physLShiftDown.store(isKeyDown, std::memory_order_release);
        else if (vk == VK_RSHIFT) self->physRShiftDown.store(isKeyDown, std::memory_order_release);
        bool swallowMod = false;
        if (self->modTracker.HandlePhysicalModifierEvent(vk, isKeyDown, swallowMod)) {
            return swallowMod ? 1 : CallNextHookEx(nullptr, nCode, wParam, lParam);
        }

        // 1b. Dual-role CapsLock trigger handling (hold + chord never toggles LED; solitary tap toggles CapsLock!)
        if (vk == VK_CAPITAL) {
            bool capsTriggerActive = false;
            {
                CachedFocusState f{};
                {
                    std::lock_guard<std::mutex> lock(self->focusMutex);
                    f = self->focusCache;
                }
                if (!f.fgIsGameOrAntiCheat) {
                    std::lock_guard<std::mutex> lock(self->cfgMutex);
                    const bool charsCaps = self->rtCfg.specialCharsEnabled && !f.fgExcludedChars &&
                                           (self->rtCfg.effCharsTrigger == MacInputTriggerKey::CapsLock);
                    const bool subCaps   = self->rtCfg.subwordNavEnabled && !f.fgExcludedSubword &&
                                           (self->rtCfg.effSubwordTrigger == MacInputTriggerKey::CapsLock);
                    capsTriggerActive = charsCaps || subCaps;
                }
            }
            bool swallowCaps = false;
            bool emitTapCaps = false;
            self->modTracker.HandleCapsLockEvent(isKeyDown, capsTriggerActive, swallowCaps, emitTapCaps);
            if (emitTapCaps) {
                InputWorkItem tap{};
                tap.kind = WorkKind::TapCapsLock;
                self->EnqueueWork(tap);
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

        // 3. Always pass through critical OS / Saeot system shortcuts untouched!
        if (vk == VK_TAB || vk == VK_F4 || vk == VK_ESCAPE || vk == VK_SPACE ||
            vk == VK_RETURN || vk == VK_F12) {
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

        // Fast early exit when no relevant modifier is pressed
        if (!self->modTracker.HasAnyTriggerModifierDown()) {
            return CallNextHookEx(nullptr, nCode, wParam, lParam);
        }

        // Never intercept Windows Secure Attention Sequence (Ctrl + Alt + Delete)!
        if (vk == VK_DELETE &&
            (self->modTracker.lCtrlDown || self->modTracker.rCtrlDown) &&
            (self->modTracker.lAltDown  || self->modTracker.rAltDown)) {
            return CallNextHookEx(nullptr, nCode, wParam, lParam);
        }

        const bool shiftHeld = self->modTracker.IsShiftHeld();

        // Snapshot cached focus state (< 30ns, never blocks on UIA!)
        CachedFocusState focus{};
        {
            std::lock_guard<std::mutex> lock(self->focusMutex);
            focus = self->focusCache;
        }
        if (focus.fgIsGameOrAntiCheat) {
            return CallNextHookEx(nullptr, nCode, wParam, lParam);
        }

        // Snapshot compiled config (< 30ns)
        bool                    charsOn       = false;
        MacInputTriggerKey      charsTrig     = MacInputTriggerKey::CapsLock;
        bool                    gdocsPng      = true;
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

        auto fillSuppressionIntoItem = [&](InputWorkItem& item) {
            item.hadSuppressedLAlt  = self->modTracker.lAltSuppressed;
            item.hadSuppressedRAlt  = self->modTracker.rAltSuppressed;
            item.hadSuppressedLCtrl = self->modTracker.lCtrlSuppressed;
            item.hadSuppressedRCtrl = self->modTracker.rCtrlSuppressed;
            const auto plan = self->modTracker.BeginTriggerSuppression();
            item.releaseLAlt  = plan.releaseLAlt;
            item.releaseRAlt  = plan.releaseRAlt;
            item.releaseLCtrl = plan.releaseLCtrl;
            item.releaseRCtrl = plan.releaseRCtrl;
        };

        // 4. Feature A: macOS Special Character Shortcuts (physical scanCode, dead keys direct 1-tap)
        //    If a shortcut checkbox is disabled, mappedCh == 0 -> passes original Trigger + Key through untouched!
        if (charsOn && mappedCh != 0 && !focus.fgExcludedChars &&
            self->modTracker.MatchesTrigger(charsTrig))
        {
            if (charsTrig == MacInputTriggerKey::CapsLock) {
                self->modTracker.capsLockUsedAsChord = true;
            }
            if (sc < 256u) swArr[sc] = true;
            InputWorkItem item{};
            item.kind               = WorkKind::SendUnicodeChar;
            item.unicodeChar        = mappedCh;
            item.googleDocsPngPaste = gdocsPng;
            item.googleDocsPngSize  = gdocsPngSize;
            item.shiftHeld          = shiftHeld;
            item.lShiftHeld         = self->modTracker.lShiftDown;
            item.rShiftHeld         = self->modTracker.rShiftDown;
            fillSuppressionIntoItem(item);
            self->EnqueueWork(item);
            return 1;
        }

        // 5. Feature B: macOS-Style Subword (CamelCase + Symbol) Cursor Navigation & Deletion
        //    Trigger + (Shift?) + Left/Right moves/selects; Trigger + Backspace/Delete erases one subword!
        const bool isSubwordMove   = (vk == VK_LEFT || vk == VK_RIGHT);
        const bool isSubwordDelete = (vk == VK_BACK || vk == VK_DELETE) && !shiftHeld &&
                                     !(vk == VK_DELETE && subTrig == MacInputTriggerKey::CtrlAlt);
        if (subOn && (isSubwordMove || isSubwordDelete) && !focus.fgExcludedSubword &&
            self->modTracker.MatchesTrigger(subTrig))
        {
            if (subTrig == MacInputTriggerKey::CapsLock) {
                self->modTracker.capsLockUsedAsChord = true;
            }

            SubwordAction action = SubwordAction::MoveLeft;
            if (vk == VK_RIGHT)       action = SubwordAction::MoveRight;
            else if (vk == VK_BACK)   action = SubwordAction::DeleteBackward;
            else if (vk == VK_DELETE) action = SubwordAction::DeleteForward;

            const bool useFKeyIdeBridge = DoesIdeBridgeUseFunctionKeyTranslation(subTrig);

            // JetBrains IDE policy:
            //   - KeymapBridge (Opt-in InDifferentHumpsMode):
            //       * CapsLock/RightCtrl -> translate to zero-conflict F13..F16 when keymap is registered!
            //       * Alt/CtrlAlt        -> pass raw key straight through to native keymap!
            //   - None: always pass through untouched.
            if (focus.fgIsJetBrainsIde) {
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

            // VS Code family & Electron/Monaco policy:
            bool allowTsfRead = false;
            if (focus.fgIsVsCodeFamily) {
                if (subVsCodeMode == MacSubwordVsCodeMode::None) {
                    return CallNextHookEx(nullptr, nCode, wParam, lParam);
                }
                if ((subVsCodeMode == MacSubwordVsCodeMode::AutoHybrid ||
                     subVsCodeMode == MacSubwordVsCodeMode::KeybindingsBridge) &&
                    focus.fgVsCodeBridgeLinked) {
                    if (useFKeyIdeBridge) {
                        // Linked VS Code family editor under CapsLock/RightCtrl: translate to zero-conflict F13..F16!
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
                    // Linked VS Code family editor under Alt/CtrlAlt: pass straight through to native multi-cursor 6-command bridge!
                    return CallNextHookEx(nullptr, nCode, wParam, lParam);
                }
                if (subVsCodeMode == MacSubwordVsCodeMode::AutoHybrid ||
                    subVsCodeMode == MacSubwordVsCodeMode::TsfInProcess) {
                    allowTsfRead = true;
                }
            } else if (focus.fgIsElectronMonaco) {
                if (subVsCodeMode == MacSubwordVsCodeMode::AutoHybrid ||
                    subVsCodeMode == MacSubwordVsCodeMode::TsfInProcess) {
                    allowTsfRead = true;
                }
            }

            // Never hijack Alt+Left/Right/Backspace/Delete on clearly non-editable surfaces (browser Back/Forward, Explorer, etc.)!
            if (focus.focusKnownNonEdit && !allowTsfRead) {
                return CallNextHookEx(nullptr, nCode, wParam, lParam);
            }

            // If UIA cannot inspect the focused control (or it is a password box) AND TSF in-process read is not enabled:
            //   - PassthroughOriginal -> return CallNextHookEx immediately so original input arrives untouched!
            //   - FallbackCtrlWord    -> swallow and emit Windows native Ctrl + Left/Right/Backspace/Delete!
            if ((!focus.focusSupportsSubword && !allowTsfRead) || focus.focusIsPassword) {
                if (subFb == MacSubwordFallbackMode::PassthroughOriginal) {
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

            if (sc < 256u) swArr[sc] = true;
            InputWorkItem item{};
            item.kind             = WorkKind::SubwordNavigate;
            item.subwordAction    = action;
            item.allowTsfRead     = allowTsfRead;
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
        workerThreadId.store(GetCurrentThreadId(), std::memory_order_release);
        // Ensure a Win32 message queue exists before returning control
        MSG initMsg{};
        PeekMessageW(&initMsg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);

        HRESULT hrCom = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        IUIAutomation* uia = nullptr;
        MacInputUiaFocusHandler* uiaFocusHandler = nullptr;
        if (SUCCEEDED(hrCom) || hrCom == RPC_E_CHANGED_MODE) {
            if (SUCCEEDED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER,
                                           IID_PPV_ARGS(&uia))) && uia) {
                uiaFocusHandler = new MacInputUiaFocusHandler(GetCurrentThreadId());
                if (FAILED(uia->AddFocusChangedEventHandler(nullptr, uiaFocusHandler))) {
                    uiaFocusHandler->Release();
                    uiaFocusHandler = nullptr;
                }
            }
        }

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

        // Populate initial focus cache immediately
        RefreshFocusCacheOnWorker(uia);

        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (msg.message == WM_MACINPUT_REFRESH_FOCUS) {
                // Coalesce rapid focus bursts
                MSG peek{};
                while (PeekMessageW(&peek, nullptr, WM_MACINPUT_REFRESH_FOCUS, WM_MACINPUT_REFRESH_FOCUS, PM_REMOVE)) {}
                RefreshFocusCacheOnWorker(uia);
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
                    } else if (item.kind == WorkKind::SendIdeBridgeKey) {
                        SendIdeBridgeKeyWork(item);
                    } else if (item.kind == WorkKind::SendUnicodeChar) {
                        std::wstring curProc;
                        {
                            std::lock_guard<std::mutex> lock(focusMutex);
                            curProc = focusCache.fgProcLower;
                        }
                        if (!TryPasteTransparentPngInGoogleDocs(uia, item, curProc, physLShiftDown, physRShiftDown)) {
                            SendUnicodeCharWork(item);
                        }
                    } else if (item.kind == WorkKind::SubwordFallbackCtrl) {
                        SendCtrlWordFallback(item);
                        lastSyntheticArrowTick = GetTickCount64();
                    } else if (item.kind == WorkKind::SubwordNavigate) {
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
                            if (item.allowTsfRead && tsfIpc) {
                                done = TrySubwordViaInProcessTsf(tsfIpc, wmTsfQuery, item, wasPassword);
                            }
                            if (!done && !wasPassword) {
                                done = TrySubwordViaUia(uia, item, wasPassword);
                            }
                            if (done) {
                                lastSyntheticArrowTick = GetTickCount64();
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
        if (uiaFocusHandler) {
            uiaFocusHandler->Deactivate();
            if (uia) uia->RemoveFocusChangedEventHandler(uiaFocusHandler);
            uiaFocusHandler->Release();
            uiaFocusHandler = nullptr;
        }
        if (uia)      uia->Release();
        if (SUCCEEDED(hrCom)) CoUninitialize();
        workerThreadId.store(0, std::memory_order_release);
    }

    void HookThreadMain() {
        hookThreadId.store(GetCurrentThreadId(), std::memory_order_release);
        MSG initMsg{};
        PeekMessageW(&initMsg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);

        ResetHookModifierState();
        HHOOK hHook = SetWindowsHookExW(WH_KEYBOARD_LL, LowLevelKeyboardProc, GetModuleHandleW(nullptr), 0);
        if (hHook) {
            hookActive.store(true, std::memory_order_release);
            LogMessage(L"MacInput", L"WH_KEYBOARD_LL hook installed (chars=%d, subword=%d).",
                rtCfg.specialCharsEnabled ? 1 : 0, rtCfg.subwordNavEnabled ? 1 : 0);
        } else {
            LogMessage(L"MacInput", L"SetWindowsHookExW(WH_KEYBOARD_LL) failed (err=%lu).", GetLastError());
        }

        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        if (hHook) {
            UnhookWindowsHookEx(hHook);
            LogMessage(L"MacInput", L"WH_KEYBOARD_LL hook removed cleanly.");
        }
        hookActive.store(false, std::memory_order_release);
        hookThreadId.store(0, std::memory_order_release);
    }

    void StartThreads() {
        if (running.load(std::memory_order_acquire)) return;
        s_activeInstance = this;
        running.store(true, std::memory_order_release);
        workerThread = std::thread([this]() { WorkerThreadMain(); });
        hookThread   = std::thread([this]() { HookThreadMain(); });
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

    const bool wantFeature = saeotEnabled && interactiveDesktopMode && settings.IsAnyFeatureEnabled();
    if (!wantFeature) {
        m_impl->suspendedAntiCheat.store(false, std::memory_order_release);
        m_impl->StopThreads();
        return;
    }

    std::wstring matchedAc;
    const bool acActive = IsAnyActiveAntiCheatOrGameRunning(&matchedAc);
    m_impl->suspendedAntiCheat.store(acActive, std::memory_order_release);
    if (acActive) {
        if (m_impl->running.load(std::memory_order_acquire)) {
            LogMessage(L"MacInput", L"Anti-cheat/protected game detected (%s) — removing WH_KEYBOARD_LL hook.", matchedAc.c_str());
            m_impl->StopThreads();
        }
        return;
    }

    if (!m_impl->running.load(std::memory_order_acquire)) {
        m_impl->StartThreads();
    } else if (const DWORD wtid = m_impl->workerThreadId.load(std::memory_order_acquire)) {
        // Refresh cached exclusion flags for the currently focused window immediately
        PostThreadMessageW(wtid, WM_MACINPUT_REFRESH_FOCUS, 0, 0);
    }
}

void MacInputEngine::PeriodicSafetyCheck(bool saeotEnabled, bool interactiveDesktopMode) {
    if (!m_impl) return;

    bool anyEnabled = false;
    {
        std::lock_guard<std::mutex> lock(m_impl->cfgMutex);
        anyEnabled = m_impl->rtCfg.specialCharsEnabled || m_impl->rtCfg.subwordNavEnabled;
    }
    const bool wantFeature = saeotEnabled && interactiveDesktopMode && anyEnabled;
    if (!wantFeature) {
        if (m_impl->running.load(std::memory_order_acquire)) {
            m_impl->StopThreads();
        }
        m_impl->suspendedAntiCheat.store(false, std::memory_order_release);
        return;
    }

    std::wstring matchedAc;
    const bool acActive = IsAnyActiveAntiCheatOrGameRunning(&matchedAc);
    const bool prevAc   = m_impl->suspendedAntiCheat.exchange(acActive, std::memory_order_acq_rel);

    if (acActive) {
        if (m_impl->running.load(std::memory_order_acquire)) {
            LogMessage(L"MacInput", L"Anti-cheat/protected game detected (%s) — removing WH_KEYBOARD_LL hook.", matchedAc.c_str());
            m_impl->StopThreads();
        }
    } else {
        if (prevAc) {
            LogMessage(L"MacInput", L"Anti-cheat/protected game exited — restoring macOS input hook.");
        }
        if (!m_impl->running.load(std::memory_order_acquire)) {
            m_impl->StartThreads();
        }
    }
}

void MacInputEngine::Stop() {
    if (!m_impl) return;
    m_impl->suspendedAntiCheat.store(false, std::memory_order_release);
    m_impl->StopThreads();
}

bool MacInputEngine::IsHookActive() const noexcept {
    return m_impl && m_impl->hookActive.load(std::memory_order_acquire);
}

bool MacInputEngine::IsSuspendedForAntiCheat() const noexcept {
    return m_impl && m_impl->suspendedAntiCheat.load(std::memory_order_acquire);
}

} // namespace saeot::svc
