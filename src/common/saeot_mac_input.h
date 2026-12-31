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

// Behavior for the 5 macOS US combining-accent dead keys (` e u i n).
enum class MacDeadKeyMode : uint8_t {
    NoCombine     = 0, // Do not combine: output standalone accent immediately in 1 stroke (Default)
    CombineActive = 1, // Enable 2-step macOS combining accents (e.g. Trigger+E then e -> é, Space -> ´)
};

// The 5 standard macOS US dead-key accent states.
enum class MacDeadKeyKind : uint8_t {
    None       = 0,
    Grave      = 1, // Option+`  -> ` (U+0060): à è ì ò ù À È Ì Ò Ù
    Acute      = 2, // Option+E  -> ´ (U+00B4): á é í ó ú Á É Í Ó Ú
    Diaeresis  = 3, // Option+U  -> ¨ (U+00A8): ä ë ï ö ü ÿ Ä Ë Ï Ö Ü Ÿ
    Circumflex = 4, // Option+I  -> ˆ (U+02C6): â ê î ô û Â Ê Î Ô Û
    Tilde      = 5, // Option+N  -> ˜ (U+02DC): ã ñ õ Ã Ñ Õ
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

// One user-configured exclusion entry for macOS Keyboard Input (persisted with toggle state & optional comment).
struct MacExcludedAppEntry {
    std::wstring processName; // Lowercase executable basename (e.g. "code.exe")
    bool         enabled = true;
    std::wstring comment;     // Optional single-line user memo (trimmed, max 160 chars)

    bool operator==(const MacExcludedAppEntry& o) const noexcept {
        return processName == o.processName && enabled == o.enabled && comment == o.comment;
    }
};

enum class MacBuiltInExclusionCategory : uint32_t {
    ActiveAntiCheat      = 0, // Active anti-cheat runtime / game client (immediately unhooks WH_KEYBOARD_LL)
    IdleAntiCheatService = 1, // Resident anti-cheat service/tray (bypassed while focused)
    GameAutoDetect       = 2, // Shipping game binary patterns & game install directories
};

struct MacBuiltInExclusionEntry {
    std::wstring                pattern;
    MacBuiltInExclusionCategory category = MacBuiltInExclusionCategory::ActiveAntiCheat;
};

// Persistent user settings stored in mac_input.ini (both features default to OFF; default trigger = CapsLock).
struct MacInputSettings {
    // 1. macOS Special Character Shortcuts (Trigger+Key / Trigger+Shift+Key)
    bool                             specialCharsEnabled     = false;
    MacInputTriggerKey               specialCharsTrigger     = MacInputTriggerKey::CapsLock;
    MacDeadKeyMode                   specialCharsDeadKeyMode = MacDeadKeyMode::NoCombine;
    bool                             googleDocsPngPaste      = false; // High-res transparent PNG clipboard paste fallback in Google Docs (experimental, default OFF)
    uint32_t                         googleDocsPngSize       = 2048u; // Power-of-2 PNG height in px (32..4096; default 2048px stays sharp across full A4 width)
    std::vector<std::wstring>        specialCharsExcludedApps;     // Active (enabled) lowercase process basenames (e.g. "code.exe")
    std::vector<MacExcludedAppEntry> specialCharsExclusionEntries; // Complete list including disabled toggles & optional comments
    std::vector<std::string>         disabledShortcutIds;          // Sorted unique ASCII IDs; empty = all 94 enabled

    // 2. macOS-style Subword (CamelCase + Symbol) Cursor Navigation (Trigger+Left/Right/BS/Del)
    bool                             subwordNavEnabled     = false;
    MacInputTriggerKey               subwordTrigger        = MacInputTriggerKey::CapsLock;
    MacSubwordFallbackMode           subwordFallbackMode   = MacSubwordFallbackMode::FallbackCtrlWord;
    MacSubwordVsCodeMode             subwordVsCodeMode     = MacSubwordVsCodeMode::AutoHybrid;
    MacSubwordJetBrainsMode          subwordJetBrainsMode  = MacSubwordJetBrainsMode::KeymapBridge;
    std::vector<std::wstring>        subwordExcludedApps;          // Active (enabled) lowercase process basenames
    std::vector<MacExcludedAppEntry> subwordExclusionEntries;      // Complete list including disabled toggles & optional comments

    bool IsAnyFeatureEnabled() const noexcept {
        return specialCharsEnabled || subwordNavEnabled;
    }

    bool IsShortcutEnabled(const char* id) const;
    void SetShortcutEnabled(const char* id, bool enabled);
    void SetAllShortcutsEnabled(bool enabled);
    size_t EnabledShortcutCount() const;

    void SyncActiveExcludedAppLists();
    bool IsSpecialCharsAppExcluded(const std::wstring& procNameLower) const;
    bool IsSubwordAppExcluded(const std::wstring& procNameLower) const;
    bool AddExcludedApp(bool forSubword, const std::wstring& appName, const std::wstring& comment = L"");
    bool SetExcludedAppEnabled(bool forSubword, const std::wstring& appName, bool enabled);
    bool SetExcludedAppComment(bool forSubword, const std::wstring& appName, const std::wstring& comment);
    bool RemoveExcludedApp(bool forSubword, const std::wstring& appName);
    void ClearExcludedApps(bool forSubword);

    bool operator==(const MacInputSettings& o) const noexcept {
        return specialCharsEnabled == o.specialCharsEnabled &&
               specialCharsTrigger == o.specialCharsTrigger &&
               specialCharsDeadKeyMode == o.specialCharsDeadKeyMode &&
               googleDocsPngPaste == o.googleDocsPngPaste &&
               googleDocsPngSize == o.googleDocsPngSize &&
               specialCharsExcludedApps == o.specialCharsExcludedApps &&
               specialCharsExclusionEntries == o.specialCharsExclusionEntries &&
               disabledShortcutIds == o.disabledShortcutIds &&
               subwordNavEnabled == o.subwordNavEnabled &&
               subwordTrigger == o.subwordTrigger &&
               subwordFallbackMode == o.subwordFallbackMode &&
               subwordVsCodeMode == o.subwordVsCodeMode &&
               subwordJetBrainsMode == o.subwordJetBrainsMode &&
               subwordExcludedApps == o.subwordExcludedApps &&
               subwordExclusionEntries == o.subwordExclusionEntries;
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
std::wstring MacInputTriggerKeyToSymbolDisplayName(MacInputTriggerKey key);
std::wstring MacInputTriggerKeyShortLabel(MacInputTriggerKey effectiveKey);

const wchar_t* MacDeadKeyModeToIniKey(MacDeadKeyMode mode) noexcept;
bool ParseMacDeadKeyMode(const std::wstring& raw, MacDeadKeyMode& outMode) noexcept;
std::wstring MacDeadKeyModeToDisplayName(MacDeadKeyMode mode);
MacDeadKeyKind ScanCodeToMacDeadKeyKind(uint16_t scanCode) noexcept;
wchar_t MacDeadKeyStandaloneChar(MacDeadKeyKind kind) noexcept;
wchar_t ComposeMacDeadKeyByScan(MacDeadKeyKind kind, uint16_t baseScanCode, bool upper) noexcept;

enum class MacDeadKeyAction : uint8_t {
    None                 = 0,
    ArmedSwallow         = 1, // Armed dead key; swallow 1st keystroke & emit nothing yet
    EmitSingle           = 2, // Swallow key & emit outChar1 (composed NFC char or standalone accent)
    EmitPair             = 3, // Swallow key & emit outChar1 then outChar2 (flushed accent + next shortcut)
    EmitAndReplayOrigKey = 4, // Swallow key & atomically emit outChar1 then replay original physical key
    CancelSwallow        = 5, // Cancel pending dead key silently & swallow Esc / Backspace
    CancelPassthrough    = 6, // Cancel pending dead key silently & pass key through untouched
};

struct MacDeadKeyStepResult {
    MacDeadKeyAction action   = MacDeadKeyAction::None;
    wchar_t          outChar1 = 0;
    wchar_t          outChar2 = 0;
};

struct MacDeadKeyStateMachine {
    static constexpr ULONGLONG kPendingTimeoutMs = 10000u;

    MacDeadKeyKind pending     = MacDeadKeyKind::None;
    uintptr_t      pendingHwnd = 0;
    ULONGLONG      armedTick   = 0;

    bool IsPending() const noexcept { return pending != MacDeadKeyKind::None; }
    void Clear() noexcept { pending = MacDeadKeyKind::None; pendingHwnd = 0; armedTick = 0; }

    MacDeadKeyStepResult OnMatchedShortcut(
        uint16_t scanCode,
        bool shiftLayer,
        wchar_t mappedChar,
        bool combineEnabled,
        uintptr_t liveHwnd,
        ULONGLONG nowTick) noexcept;

    MacDeadKeyStepResult OnFollowUpKeyDown(
        WORD vk,
        uint16_t scanCode,
        bool isExt,
        bool upper,
        bool ctrlHeld,
        bool altHeld,
        bool winHeld,
        uintptr_t liveHwnd,
        ULONGLONG nowTick) noexcept;
};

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

// Normalizes optional macOS input exclusion comment to a clean single-line string (max 160 chars).
std::wstring NormalizeMacExcludedAppComment(const std::wstring& rawComment);

// Returns the categorized read-only catalog of built-in anti-cheat & game compatibility exclusions
// automatically respected by macOS Keyboard Input (WH_KEYBOARD_LL unhook / focus bypass).
const std::vector<MacBuiltInExclusionEntry>& GetBuiltInMacInputExclusionEntries();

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

    // Hold-promotion grace window (ms) for dual-role CapsLock trigger:
    // - Chord within 200ms -> zero OS VK_CAPITAL emitted (zero LED flicker / OEM OSD).
    // - Solitary tap released within 200ms -> emits synthetic CapsLock toggle on release.
    // - Held >= 200ms with no other key combination -> promotes to native OS-held VK_CAPITAL
    //   KEYDOWN so Windows/apps see CapsLock continuously held down until physical release;
    //   if a late chord still arrives afterward, reverts cleanly (UP+DOWN+UP) before the chord.
    static constexpr UINT kCapsLockHoldPromoteMs = 200u;

    // Dual-role CapsLock hold/tap tracking
    bool capsLockDown           = false;
    bool capsLockUsedAsChord    = false;
    bool capsLockPromotedToHold = false;
    bool capsLockSuppressed     = false;

    struct ModReleasePlan {
        bool releaseLAlt            = false;
        bool releaseRAlt            = false;
        bool releaseLCtrl           = false;
        bool releaseRCtrl           = false;
        bool revertPromotedCapsLock = false;
        bool anyAltWasSuppressed() const noexcept { return releaseLAlt || releaseRAlt; }
        bool anyModifierAction() const noexcept {
            return releaseLAlt || releaseRAlt || releaseLCtrl || releaseRCtrl || revertPromotedCapsLock;
        }
    };

    enum class CapsLockAction : uint8_t {
        None                = 0,
        ArmHoldTimer        = 1, // Fresh press while trigger active -> arm hold-promotion timer
        CancelTimerAndTap   = 2, // Quick solitary release before promotion -> cancel timer & tap CapsLock
        CancelTimerOnly     = 3, // Release after chord (before or after promotion) -> cancel timer only
        ReleasePromotedHold = 4, // Release while promoted to OS-held (no chord) -> cancel timer & emit VK_CAPITAL KEYUP FIFO
    };

    void Reset(bool osLAlt, bool osRAlt, bool osLShift, bool osRShift,
               bool osLCtrl, bool osRCtrl, bool osLWin, bool osRWin) noexcept;

    // Handles a physical (non-injected) modifier key event.
    // Returns true if the event is a modifier key; sets `outSwallow = true` when the hook
    // should swallow hardware auto-repeat or the redundant final keyup of a suppressed modifier.
    // While no chord has fired (suppressed == false), initial DOWN, repeats & UP all pass through natively.
    bool HandlePhysicalModifierEvent(WORD vk, bool isKeyDown, bool& outSwallow) noexcept;

    // Dual-role VK_CAPITAL handler when CapsLock is active as a trigger (or already held).
    // Fast chords (<200ms) never touch OS CapsLock; sustained holds (>=200ms) with no chord
    // promote to continuous native VK_CAPITAL KEYDOWN (passing hardware repeats through) until
    // released via ReleasePromotedHold or cleanly reverted on a late chord.
    bool HandleCapsLockEvent(bool isKeyDown, bool capsTriggerActive,
                             bool& outSwallow, CapsLockAction& outAction) noexcept;

    // Called when the hold-promotion timer fires on the hook thread.
    // Returns true iff CapsLock is still physically held with no chord and just transitioned
    // to OS-held state (caller must enqueue synthetic VK_CAPITAL KEYDOWN).
    bool PromoteCapsLockHold() noexcept;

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
// Idle resident boot services & trays (vgc.exe, vgtray.exe, beservice*.exe, eaanticheat.gameservice.exe,
// faceitservice.exe, sguardsvc64.exe, ace-tray.exe, ngm.exe, zksvc.exe, ucsvc.exe) stay running 24/7
// even when NO game is active; they remain excluded from DLL injection and bypassed if focused,
// without permanently killing macOS keyboard input across Notepad/Chrome/IDEs.
bool IsIdleBackgroundAntiCheatProcessName(const std::wstring& procNameLower);
bool IsActiveAntiCheatRuntimeProcessName(const std::wstring& procNameLower);
bool IsGameOrAntiCheatProcess(const std::wstring& procNameLower, const std::wstring& fullExePath);
bool IsAnyActiveAntiCheatOrGameRunning(std::wstring* outMatchedProc = nullptr);

// Pure dual-location newest-file selector for mac_input.ini (testable with custom paths).
std::wstring ResolveNewestMacInputConfigPath(const std::wstring& userPath, const std::wstring& sysPath);

// Normalizes generic modifier VKs (VK_MENU/VK_CONTROL/VK_SHIFT) to sided VKs and falls back
// to MapVirtualKeyW(vk, MAPVK_VK_TO_VSC) when virtual/RDP/Bluetooth keyboard drivers send scanCode == 0.
WORD NormalizeMacInputVkAndScan(WORD rawVk, WORD rawScan, bool isExt, WORD& outScan) noexcept;

// Returns true ONLY when the shortcut should be immediately passed through to preserve native
// Browser/Explorer Back/Forward (Alt + Left/Right on a confirmed non-editable surface).
// Never blocks CapsLock/RightCtrl triggers, Backspace/Delete, TSF-eligible editors, or stale focus!
bool ShouldBlockSubwordForNonEditSurface(
    MacInputTriggerKey effTrigger,
    bool isArrowMove,
    bool focusKnownNonEdit,
    bool allowTsfRead,
    bool fgStale) noexcept;

// Returns true when the foreground window/element is a console host or terminal emulator
// (conhost.exe / OpenConsole.exe / Windows Terminal wt.exe / TermControl / mintty / etc.)
// where Shift+Arrow enters terminal selection/mark mode instead of editable text selection,
// so subword deletion must emit direct VK_BACK/VK_DELETE steps rather than Shift+Arrow+VK_BACK.
bool IsConsoleOrTerminalFocus(
    std::wstring_view fgClass,
    std::wstring_view fgProcLower,
    std::wstring_view elemClass) noexcept;

// Trims trailing blank screen-buffer padding spaces strictly past `caretOffset` in console UIA lines
// so forward subword move/delete stops cleanly at the end of typed text instead of stepping across
// 80+ empty terminal columns.
std::wstring_view TrimConsoleTrailingPadding(std::wstring_view lineView, size_t caretOffset) noexcept;

// Returns true when `cls` is a Scintilla editor window class (e.g. Notepad++, SciTE).
bool IsScintillaWindowClassName(std::wstring_view cls) noexcept;

// Computes the exact next subword target byte offset inside an encoded byte window
// (`CP_UTF8` or ANSI `codePage`) around `caretByteInWindow` using `ComputeSubwordBoundary`.
size_t ComputeEncodedSubwordByteTarget(
    std::string_view encodedWindow,
    size_t caretByteInWindow,
    UINT codePage,
    bool moveRight) noexcept;

} // namespace saeot
