#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace saeot {

// Trigger key selection for macOS Special Character shortcuts and Subword cursor navigation.
enum class MacInputTriggerKey : uint8_t {
    Auto      = 0, // Korean 103/106-key keyboard -> LeftAlt; otherwise -> BothAlt
    LeftAlt   = 1, // Left Alt (VK_LMENU) only
    RightAlt  = 2, // Right Alt (VK_RMENU) only
    BothAlt   = 3, // Either Left Alt or Right Alt
    RightCtrl = 4, // Right Ctrl (VK_RCONTROL) only
    CtrlAlt   = 5, // Ctrl + Alt chord (mainly for Subword navigation)
    CapsLock  = 6, // CapsLock dual-role hold trigger (Default! Tap alone toggles CapsLock normally)
};

// Behavior when UI Automation / Win32 text inspection cannot query the focused edit control
// during macOS-style Subword (CamelCase + symbol) navigation & deletion.
enum class MacSubwordFallbackMode : uint8_t {
    FallbackCtrlWord    = 0, // Fall back to Windows native word move/delete (Ctrl + Left/Right/BS/Del)
    PassthroughOriginal = 1, // Pass original Trigger + Left/Right/BS/Del input through untouched
};

// VS Code family (VS Code / Insiders / Cursor / Windsurf / VSCodium) & Electron/Monaco subword strategy.
enum class MacSubwordVsCodeMode : uint8_t {
    AutoHybrid        = 0, // Linked VS Code -> native multi-cursor keybindings bridge; unlinked & Electron/Monaco -> TSF in-process read
    KeybindingsBridge = 1, // Opt-in keybindings.json native 6-command bridge only
    TsfInProcess      = 2, // saeot_hook64.dll in-process TSF (EditContext) read
    None              = 3, // Do not intervene in VS Code family editors
};

// JetBrains IDE (Rider / IntelliJ IDEA / PyCharm / WebStorm / CLion / Android Studio, etc.) subword strategy.
enum class MacSubwordJetBrainsMode : uint8_t {
    KeymapBridge = 0, // Opt-in InDifferentHumpsMode keymap bridge
    None         = 1, // Do not intervene in JetBrains IDEs
};

// One entry in the complete 94-shortcut macOS US Option / Option+Shift special character table.
struct MacOptionShortcutDef {
    const char*    id;              // Stable ASCII key, e.g. "opt_2", "opt_shift_k"
    uint16_t       scanCode;        // Physical AT Set-1 scan code (non-extended)
    bool           shift;           // false = Trigger+Key, true = Trigger+Shift+Key
    bool           isDeadKeyDirect; // true for the 5 macOS dead keys (` e u i n): immediate 1-tap output
    uint32_t       codePoint;       // Output Unicode code point (BMP)
    const wchar_t* keyLabel;        // Display keycap label (e.g. L"`", L"1", L"K")
    const wchar_t* nameKo;          // Concise Korean description
    const wchar_t* nameEn;          // Concise English description
    int            rowGroup;        // 0 = Top/Number row, 1 = QWERTY, 2 = ASDF, 3 = ZXCV
};

// Persistent user settings stored in mac_input.ini (both features default to OFF; default trigger = CapsLock).
struct MacInputSettings {
    // 1. macOS Special Character Shortcuts (Trigger+Key / Trigger+Shift+Key, dead keys 1-tap direct)
    bool                      specialCharsEnabled  = false;
    MacInputTriggerKey        specialCharsTrigger  = MacInputTriggerKey::CapsLock;
    bool                      googleDocsPngPaste   = true;  // High-res transparent PNG clipboard paste fallback in Google Docs (adaptive bg ink + Win11 history excluded + auto-restore)
    uint32_t                  googleDocsPngSize    = 2048u; // Power-of-2 PNG height in px (32..4096; default 2048px stays sharp across full A4 width)
    std::vector<std::wstring> specialCharsExcludedApps; // Lowercase process basenames (e.g. "code.exe")
    std::vector<std::string>  disabledShortcutIds;      // Sorted unique ASCII IDs; empty = all 94 enabled

    // 2. macOS-style Subword (CamelCase + Symbol) Cursor Navigation (Trigger+Left/Right/BS/Del)
    bool                      subwordNavEnabled     = false;
    MacInputTriggerKey        subwordTrigger        = MacInputTriggerKey::CapsLock;
    MacSubwordFallbackMode    subwordFallbackMode   = MacSubwordFallbackMode::FallbackCtrlWord;
    MacSubwordVsCodeMode      subwordVsCodeMode     = MacSubwordVsCodeMode::AutoHybrid;
    MacSubwordJetBrainsMode   subwordJetBrainsMode  = MacSubwordJetBrainsMode::KeymapBridge;
    std::vector<std::wstring> subwordExcludedApps;      // Lowercase process basenames

    bool IsAnyFeatureEnabled() const noexcept {
        return specialCharsEnabled || subwordNavEnabled;
    }

    bool IsShortcutEnabled(const char* id) const;
    void SetShortcutEnabled(const char* id, bool enabled);
    void SetAllShortcutsEnabled(bool enabled);
    size_t EnabledShortcutCount() const;

    bool IsSpecialCharsAppExcluded(const std::wstring& procNameLower) const;
    bool IsSubwordAppExcluded(const std::wstring& procNameLower) const;
    bool AddExcludedApp(bool forSubword, const std::wstring& appName);
    bool RemoveExcludedApp(bool forSubword, const std::wstring& appName);

    bool operator==(const MacInputSettings& o) const noexcept {
        return specialCharsEnabled == o.specialCharsEnabled &&
               specialCharsTrigger == o.specialCharsTrigger &&
               googleDocsPngPaste == o.googleDocsPngPaste &&
               googleDocsPngSize == o.googleDocsPngSize &&
               specialCharsExcludedApps == o.specialCharsExcludedApps &&
               disabledShortcutIds == o.disabledShortcutIds &&
               subwordNavEnabled == o.subwordNavEnabled &&
               subwordTrigger == o.subwordTrigger &&
               subwordFallbackMode == o.subwordFallbackMode &&
               subwordVsCodeMode == o.subwordVsCodeMode &&
               subwordJetBrainsMode == o.subwordJetBrainsMode &&
               subwordExcludedApps == o.subwordExcludedApps;
    }
};

// Complete static catalog of all 94 macOS Option (47) + Option+Shift (47) shortcuts.
const std::vector<MacOptionShortcutDef>& GetAllMacOptionShortcuts();
const MacOptionShortcutDef* FindMacOptionShortcutByScan(uint16_t scanCode, bool shift) noexcept;
const MacOptionShortcutDef* FindMacOptionShortcutById(const char* id) noexcept;
const MacOptionShortcutDef* FindMacOptionShortcutByIdW(const std::wstring& id) noexcept;

// Detects whether the current Windows system uses a Korean 103/106-key keyboard layout.
bool IsKorean103106Keyboard() noexcept;

// Resolves MacInputTriggerKey::Auto -> LeftAlt (Korean 103/106) or BothAlt (all other keyboards).
MacInputTriggerKey ResolveEffectiveTriggerKey(MacInputTriggerKey configured, bool isKorean103106) noexcept;

// String conversion helpers for INI / CLI / UI.
const wchar_t* MacInputTriggerKeyToIniKey(MacInputTriggerKey key) noexcept;
bool ParseMacInputTriggerKey(const std::wstring& raw, MacInputTriggerKey& outKey) noexcept;
std::wstring MacInputTriggerKeyToDisplayName(MacInputTriggerKey key, bool isKorean103106);
std::wstring MacInputTriggerKeyShortLabel(MacInputTriggerKey effectiveKey);

const wchar_t* MacSubwordFallbackModeToIniKey(MacSubwordFallbackMode mode) noexcept;
bool ParseMacSubwordFallbackMode(const std::wstring& raw, MacSubwordFallbackMode& outMode) noexcept;
std::wstring MacSubwordFallbackModeToDisplayName(MacSubwordFallbackMode mode);

const wchar_t* MacSubwordVsCodeModeToIniKey(MacSubwordVsCodeMode mode) noexcept;
bool ParseMacSubwordVsCodeMode(const std::wstring& raw, MacSubwordVsCodeMode& outMode) noexcept;
std::wstring MacSubwordVsCodeModeToDisplayName(MacSubwordVsCodeMode mode);

const wchar_t* MacSubwordJetBrainsModeToIniKey(MacSubwordJetBrainsMode mode) noexcept;
bool ParseMacSubwordJetBrainsMode(const std::wstring& raw, MacSubwordJetBrainsMode& outMode) noexcept;
std::wstring MacSubwordJetBrainsModeToDisplayName(MacSubwordJetBrainsMode mode);

// Pure classifier: returns true when `procNameLower` is a browser and `windowTitle` is a Google Docs editor tab.
bool IsGoogleDocsWindowTitleAndProc(const std::wstring& procNameLower, const std::wstring& windowTitle) noexcept;

// Normalizes user-entered process basename (strips path/quotes, lowercases, appends ".exe" if no dot).
std::wstring NormalizeExcludedAppName(const std::wstring& raw);

// Persistence (dual-location %LOCALAPPDATA%\saeot\mac_input.ini + %ProgramData%\saeot\mac_input.ini).
std::wstring GetDefaultMacInputConfigPath();
bool LoadMacInputSettingsFromPath(const std::wstring& iniPath, MacInputSettings& outSettings);
bool SaveMacInputSettingsToPath(const std::wstring& iniPath, const MacInputSettings& settings);
bool LoadMacInputSettings(MacInputSettings& outSettings);
bool SaveMacInputSettings(const MacInputSettings& settings);

// Pure CamelCase + Acronym + Digit + Whitespace + Symbol + CJK subword boundary calculator.
// Returns the next UTF-16 code-unit caret position (never splits UTF-16 surrogate pairs).
size_t ComputeSubwordBoundary(std::wstring_view text, size_t caretPos, bool moveRight) noexcept;

struct SubwordRange {
    size_t start = 0;
    size_t end   = 0;
    bool   empty() const noexcept { return start == end; }
};

// Computes the UTF-16 code-unit range [start, end) to erase on Trigger+Backspace (deleteForward=false)
// or Trigger+Delete (deleteForward=true). Deletes an existing non-empty selection as-is; otherwise
// deletes from the collapsed caret to the adjacent CamelCase/symbol subword boundary.
SubwordRange ComputeSubwordDeleteRange(std::wstring_view text, size_t selStart, size_t selEnd, bool deleteForward) noexcept;

// Pure modifier state tracker for WH_KEYBOARD_LL that distinguishes physical hardware holds
// from synthetically suppressed modifiers (sent via SendInput KEYUP before UNICODE/Arrow bursts).
// Prevents GetAsyncKeyState() self-heal from falsely clearing held trigger keys on the 2nd+
// consecutive keypress, suppresses hardware modifier auto-repeat while logically released,
// and cleanly swallows the redundant final hardware key-up.
struct MacInputModifierTracker {
    bool lAltDown       = false;
    bool rAltDown       = false;
    bool lShiftDown     = false;
    bool rShiftDown     = false;
    bool lCtrlDown      = false;
    bool rCtrlDown      = false;
    bool lWinDown       = false;
    bool rWinDown       = false;

    bool lAltSuppressed  = false;
    bool rAltSuppressed  = false;
    bool lCtrlSuppressed = false;
    bool rCtrlSuppressed = false;

    // Dual-role CapsLock hold/tap tracking (swallowed from OS while held so LED never toggles mid-chord!)
    bool capsLockDown        = false;
    bool capsLockUsedAsChord = false;

    struct ModReleasePlan {
        bool releaseLAlt  = false;
        bool releaseRAlt  = false;
        bool releaseLCtrl = false;
        bool releaseRCtrl = false;
        bool anyAltWasSuppressed() const noexcept { return releaseLAlt || releaseRAlt; }
    };

    void Reset(bool osLAlt, bool osRAlt, bool osLShift, bool osRShift,
               bool osLCtrl, bool osRCtrl, bool osLWin, bool osRWin) noexcept;

    // Handles a physical (non-injected) modifier key event.
    // Returns true if the event is a modifier key; sets `outSwallow = true` when the hook
    // should swallow hardware auto-repeat or the redundant final keyup of a suppressed modifier.
    bool HandlePhysicalModifierEvent(WORD vk, bool isKeyDown, bool& outSwallow) noexcept;

    // Dual-role VK_CAPITAL handler when CapsLock is active as a trigger (or already held).
    // Swallows down/repeat/up from the OS while held; sets `outEmitTapCapsLock = true` on release
    // ONLY when CapsLock was tapped alone with no chord key pressed in between.
    bool HandleCapsLockEvent(bool isKeyDown, bool capsTriggerActive,
                             bool& outSwallow, bool& outEmitTapCapsLock) noexcept;

    // Self-heals stuck modifier flags from OS async state ONLY for modifiers NOT currently
    // logically suppressed by our own synthetic SendInput KEYUP!
    void SelfHealUnsuppressed(bool osLAlt, bool osRAlt, bool osLShift, bool osRShift,
                              bool osLCtrl, bool osRCtrl, bool osLWin, bool osRWin) noexcept;

    bool HasAnyTriggerModifierDown() const noexcept {
        return lAltDown || rAltDown || lCtrlDown || rCtrlDown || capsLockDown;
    }

    bool IsShiftHeld() const noexcept {
        return lShiftDown || rShiftDown;
    }

    bool MatchesTrigger(MacInputTriggerKey effTrigger) const noexcept;

    // Computes which currently-held trigger modifiers still need a synthetic KEYUP emitted
    // before SendInput (only those not already suppressed in this physical hold!) and marks
    // them suppressed so 2nd/3rd/Nth consecutive presses keep working seamlessly.
    ModReleasePlan BeginTriggerSuppression() noexcept;
};

// Anti-cheat & game safety classifiers for WH_KEYBOARD_LL protection.
// Active anti-cheat runtime services or protected games trigger full hook removal (UnhookWindowsHookEx).
bool IsActiveAntiCheatRuntimeProcessName(const std::wstring& procNameLower);
bool IsGameOrAntiCheatProcess(const std::wstring& procNameLower, const std::wstring& fullExePath);
bool IsAnyActiveAntiCheatOrGameRunning(std::wstring* outMatchedProc = nullptr);

} // namespace saeot
