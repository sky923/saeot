#include "mac_input_engine.h"
#include "../common/saeot_config.h"
#include "../common/saeot_process_probe.h"
#include "../common/saeot_safety.h"

#include <ole2.h>
#include <UIAutomation.h>
#include <combaseapi.h>
#include <oleauto.h>
#include <shellapi.h>
#include <algorithm>
#include <array>
#include <atomic>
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
    SendUnicodeChar = 0,
    SubwordNavigate = 1,
    SubwordFallbackCtrl = 2,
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
    WorkKind               kind                = WorkKind::SendUnicodeChar;
    SubwordAction          subwordAction       = SubwordAction::MoveLeft;
    wchar_t                unicodeChar         = 0;
    bool                   shiftHeld           = false;
    bool                   releaseLAlt         = false;
    bool                   releaseRAlt         = false;
    bool                   releaseRCtrl        = false;
    bool                   releaseLCtrl        = false;
    bool                   hadSuppressedLAlt   = false;
    bool                   hadSuppressedRAlt   = false;
    bool                   hadSuppressedLCtrl  = false;
    bool                   hadSuppressedRCtrl  = false;
    MacSubwordFallbackMode fallbackMode        = MacSubwordFallbackMode::FallbackCtrlWord;
    MacInputTriggerKey     effectiveTrigger    = MacInputTriggerKey::LeftAlt;
};

struct CachedFocusState {
    HWND         fgHwnd               = nullptr;
    DWORD        fgPid                = 0;
    std::wstring fgProcLower;
    bool         fgIsGameOrAntiCheat  = false;
    bool         fgExcludedChars      = false;
    bool         fgExcludedSubword    = false;
    bool         focusKnownNonEdit    = false;
    bool         focusSupportsSubword = false;
    bool         focusIsPassword      = false;
};

struct FastRuntimeConfig {
    bool                   specialCharsEnabled = false;
    MacInputTriggerKey     effCharsTrigger     = MacInputTriggerKey::LeftAlt;
    bool                   subwordNavEnabled   = false;
    MacInputTriggerKey     effSubwordTrigger   = MacInputTriggerKey::LeftAlt;
    MacSubwordFallbackMode subwordFallbackMode = MacSubwordFallbackMode::FallbackCtrlWord;
    // Fast lookup tables indexed by scanCode [0..127] -> Unicode BMP char (0 = disabled/unmapped)
    std::array<wchar_t, 128> layerNormal{};
    std::array<wchar_t, 128> layerShift{};
    std::vector<std::wstring> charsExcluded;
    std::vector<std::wstring> subwordExcluded;
};

FastRuntimeConfig CompileRuntimeConfig(const MacInputSettings& s, bool isKr103106) {
    FastRuntimeConfig r{};
    r.specialCharsEnabled = s.specialCharsEnabled;
    r.effCharsTrigger     = ResolveEffectiveTriggerKey(s.specialCharsTrigger, isKr103106);
    r.subwordNavEnabled   = s.subwordNavEnabled;
    r.effSubwordTrigger   = ResolveEffectiveTriggerKey(s.subwordTrigger, isKr103106);
    r.subwordFallbackMode = s.subwordFallbackMode;
    r.charsExcluded       = s.specialCharsExcludedApps;
    r.subwordExcluded     = s.subwordExcludedApps;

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

    // Fallback to TextPattern::GetSelection
    if (!caretRange) {
        IUIAutomationTextPattern* tp = nullptr;
        if (SUCCEEDED(elem->GetCurrentPatternAs(UIA_TextPatternId, IID_PPV_ARGS(&tp))) && tp) {
            IUIAutomationTextRangeArray* selArr = nullptr;
            if (SUCCEEDED(tp->GetSelection(&selArr)) && selArr) {
                int len = 0;
                if (SUCCEEDED(selArr->get_Length(&len)) && len > 0) {
                    IUIAutomationTextRange* r = nullptr;
                    if (SUCCEEDED(selArr->GetElement(0, &r)) && r) {
                        caretRange = r;
                    }
                }
                selArr->Release();
            }
            tp->Release();
        }
    }

    elem->Release();
    if (!caretRange) return false;

    // Expand a clone to enclosing line so we only ever copy the current line (fast even in huge documents!)
    IUIAutomationTextRange* lineRange = nullptr;
    IUIAutomationTextRange* prefixRange = nullptr;
    bool handled = false;

    if (SUCCEEDED(caretRange->Clone(&lineRange)) && lineRange &&
        SUCCEEDED(caretRange->Clone(&prefixRange)) && prefixRange)
    {
        if (SUCCEEDED(lineRange->ExpandToEnclosingUnit(TextUnit_Line))) {
            BSTR bLine = nullptr;
            if (SUCCEEDED(lineRange->GetText(4096, &bLine)) && bLine) {
                std::wstring lineText(bLine, SysStringLen(bLine));
                SysFreeString(bLine);

                // Measure exact caret position inside `lineText` by aligning prefix start -> line start
                // and collapsing prefix end to caret's active endpoint.
                if (moveRight) {
                    prefixRange->MoveEndpointByRange(TextPatternRangeEndpoint_Start, lineRange, TextPatternRangeEndpoint_Start);
                } else {
                    prefixRange->MoveEndpointByRange(TextPatternRangeEndpoint_End, caretRange, TextPatternRangeEndpoint_Start);
                    prefixRange->MoveEndpointByRange(TextPatternRangeEndpoint_Start, lineRange, TextPatternRangeEndpoint_Start);
                }

                BSTR bPrefix = nullptr;
                if (SUCCEEDED(prefixRange->GetText(4096, &bPrefix))) {
                    std::wstring prefixText = bPrefix ? std::wstring(bPrefix, SysStringLen(bPrefix)) : L"";
                    if (bPrefix) SysFreeString(bPrefix);

                    // Strip trailing CR/LF from lineText when checking line-end edge
                    size_t visibleLineLen = lineText.size();
                    while (visibleLineLen > 0 &&
                           (lineText[visibleLineLen - 1u] == L'\r' || lineText[visibleLineLen - 1u] == L'\n')) {
                        --visibleLineLen;
                    }
                    const std::wstring_view lineView(lineText.data(), visibleLineLen);
                    const size_t caretOffset = std::min(prefixText.size(), lineView.size());

                    if (moveRight && caretOffset >= lineView.size()) {
                        // Already at end of current line -> step 1 right or delete trailing line break cleanly
                        if (isDelete) SendDirectDeleteKey(item);
                        else          SendArrowSteps(item, 1);
                        handled = true;
                    } else if (!moveRight && caretOffset == 0) {
                        // Already at start of current line -> step 1 left or delete preceding line break cleanly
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
    }

    if (prefixRange) prefixRange->Release();
    if (lineRange)   lineRange->Release();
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
    std::atomic<bool> hookActive{ false };
    std::atomic<bool> suspendedAntiCheat{ false };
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

        {
            std::lock_guard<std::mutex> lock(cfgMutex);
            next.fgExcludedChars   = ContainsProcName(rtCfg.charsExcluded, next.fgProcLower);
            next.fgExcludedSubword = ContainsProcName(rtCfg.subwordExcluded, next.fgProcLower);
        }

        // Probe editable / text-pattern capability for subword navigation
        if (!next.fgIsGameOrAntiCheat && !next.fgExcludedSubword && fg) {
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
                            next.focusSupportsSubword = false;
                            next.focusKnownNonEdit    = true;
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
        bool swallowMod = false;
        if (self->modTracker.HandlePhysicalModifierEvent(vk, isKeyDown, swallowMod)) {
            return swallowMod ? 1 : CallNextHookEx(nullptr, nCode, wParam, lParam);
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
        bool                   charsOn   = false;
        MacInputTriggerKey     charsTrig = MacInputTriggerKey::LeftAlt;
        wchar_t                mappedCh  = 0;
        bool                   subOn     = false;
        MacInputTriggerKey     subTrig   = MacInputTriggerKey::LeftAlt;
        MacSubwordFallbackMode subFb     = MacSubwordFallbackMode::FallbackCtrlWord;
        {
            std::lock_guard<std::mutex> lock(self->cfgMutex);
            charsOn   = self->rtCfg.specialCharsEnabled;
            charsTrig = self->rtCfg.effCharsTrigger;
            if (charsOn && !isExt && sc < 128u) {
                mappedCh = shiftHeld ? self->rtCfg.layerShift[sc] : self->rtCfg.layerNormal[sc];
            }
            subOn   = self->rtCfg.subwordNavEnabled;
            subTrig = self->rtCfg.effSubwordTrigger;
            subFb   = self->rtCfg.subwordFallbackMode;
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
            if (sc < 256u) swArr[sc] = true;
            InputWorkItem item{};
            item.kind        = WorkKind::SendUnicodeChar;
            item.unicodeChar = mappedCh;
            item.shiftHeld   = shiftHeld;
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
            // Never hijack Alt+Left/Right/Backspace/Delete on clearly non-editable surfaces (browser Back/Forward, Explorer, etc.)!
            if (focus.focusKnownNonEdit) {
                return CallNextHookEx(nullptr, nCode, wParam, lParam);
            }

            SubwordAction action = SubwordAction::MoveLeft;
            if (vk == VK_RIGHT)       action = SubwordAction::MoveRight;
            else if (vk == VK_BACK)   action = SubwordAction::DeleteBackward;
            else if (vk == VK_DELETE) action = SubwordAction::DeleteForward;

            // If UIA cannot inspect the focused control (or it is a password box):
            //   - PassthroughOriginal -> return CallNextHookEx immediately so original input arrives untouched!
            //   - FallbackCtrlWord    -> swallow and emit Windows native Ctrl + Left/Right/Backspace/Delete!
            if (!focus.focusSupportsSubword || focus.focusIsPassword) {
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
        if (SUCCEEDED(hrCom) || hrCom == RPC_E_CHANGED_MODE) {
            CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER,
                             IID_PPV_ARGS(&uia));
        }

        HWINEVENTHOOK hEvFg = SetWinEventHook(
            EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
            nullptr, OnFocusWinEvent, 0, 0,
            WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        HWINEVENTHOOK hEvFocus = SetWinEventHook(
            EVENT_OBJECT_FOCUS, EVENT_OBJECT_FOCUS,
            nullptr, OnFocusWinEvent, 0, 0,
            WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);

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

                    if (item.kind == WorkKind::SendUnicodeChar) {
                        SendUnicodeCharWork(item);
                    } else if (item.kind == WorkKind::SubwordFallbackCtrl) {
                        SendCtrlWordFallback(item);
                        lastSyntheticArrowTick = GetTickCount64();
                    } else if (item.kind == WorkKind::SubwordNavigate) {
                        // On rapid consecutive subword presses / key-repeat, give the target app's
                        // message queue one frame (~18-22ms) to finish processing the previous synthetic
                        // SendInput batch so UIA reads the updated caret & post-delete text!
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
                            done = TrySubwordViaUia(uia, item, wasPassword);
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
