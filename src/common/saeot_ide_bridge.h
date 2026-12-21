#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include "saeot_mac_input.h"
#include <cstdint>
#include <string>
#include <vector>

namespace saeot {

// ============================================================================
// Cross-Process In-Process TSF (EditContext / ITfContext) Read IPC Mailbox
// Shared cleanly between elevated saeot_svc.exe and hooked Electron/Monaco/Chromium
// processes via Medium-IL SDDL file mapping + registered window message.
// ============================================================================
inline constexpr uint32_t        kTsfReadIpcMagic          = 0x54534631u; // "TSF1"
inline constexpr uint32_t        kTsfReadIpcVersion        = 1u;
inline constexpr const wchar_t*  kTsfReadIpcMapName        = L"Local\\SaeotTsfReadIpc_v1";
inline constexpr const wchar_t*  kTsfReadQueryMessageName  = L"SaeotTsfReadQuery_v1";

#pragma pack(push, 8)
struct SaeotTsfReadIpc {
    uint32_t      magic;
    uint32_t      version;
    volatile LONG requestSeq;
    volatile LONG responseSeq;
    volatile LONG targetPid;
    volatile LONG resultOk;     // 1 = text/selection populated cleanly
    volatile LONG isPassword;   // 1 = focused control is password/protected
    uint32_t      selStart;     // UTF-16 offset inside `text`
    uint32_t      selEnd;       // UTF-16 offset inside `text`
    uint32_t      textLen;      // UTF-16 code-unit count (<= 4095)
    wchar_t       text[4096];
};
#pragma pack(pop)

// Opens or creates the Medium-IL accessible cross-process TSF read IPC file mapping.
HANDLE CreateOrOpenTsfReadIpcMapping(bool createIfMissing, SaeotTsfReadIpc** outView) noexcept;
void   CloseTsfReadIpcMapping(HANDLE& hMap, SaeotTsfReadIpc*& view) noexcept;

// ============================================================================
// Process Family Classifiers (VS Code family, Electron/Monaco, JetBrains IDE)
// ============================================================================
bool IsVsCodeFamilyProcessName(const std::wstring& procNameLower) noexcept;
bool IsElectronOrMonacoProcessName(const std::wstring& procNameLower) noexcept;
bool IsJetBrainsIdeProcessName(const std::wstring& procNameLower) noexcept;

// Returns true when VS Code / JetBrains bridges should bind zero-conflict F13..F16 keys
// translated from the configured trigger key by MacInputEngine (true for CapsLock & RightCtrl).
bool DoesIdeBridgeUseFunctionKeyTranslation(MacInputTriggerKey effectiveTrigger) noexcept;

// ============================================================================
// VS Code Family (VS Code / Insiders / Cursor / Windsurf / VSCodium / etc.)
// Opt-In `keybindings.json` Native 6-Command Multi-Cursor Bridge
// ============================================================================
struct VsCodeBridgeEditorStatus {
    std::wstring editorId;           // e.g. L"vscode", L"cursor", L"windsurf", L"vscodium"
    std::wstring displayName;        // e.g. L"VS Code", L"Cursor", L"Windsurf", L"VSCodium"
    std::wstring processNameLower;   // e.g. L"code.exe", L"cursor.exe"
    std::wstring userDir;            // %APPDATA%\<Editor>\User
    std::wstring keybindingsPath;    // %APPDATA%\<Editor>\User\keybindings.json
    bool         userDirExists     = false;
    bool         keybindingsExists = false;
    bool         hasSaeotBlock     = false;
    int          registeredCount   = 0; // 0..6 native commands found
    std::wstring boundTriggerPrefix; // L"f13..f16", L"alt", or L"ctrl+alt"
};

// Pure file-level helpers (unit-testable against sandbox paths)
VsCodeBridgeEditorStatus InspectVsCodeKeybindingsFile(
    const std::wstring& editorId,
    const std::wstring& displayName,
    const std::wstring& processNameLower,
    const std::wstring& userDir);

bool InstallVsCodeKeybindingsFile(
    const std::wstring& keybindingsPath,
    MacInputTriggerKey effectiveTrigger,
    std::wstring* outError = nullptr);

bool RemoveVsCodeKeybindingsFile(
    const std::wstring& keybindingsPath,
    std::wstring* outError = nullptr);

// System-wide discovery & bulk management under %APPDATA% (or `appDataOverride` for tests)
std::vector<VsCodeBridgeEditorStatus> InspectVsCodeKeybindingsBridgeStatuses(
    const std::wstring& appDataOverride = L"");

int InstallAllDetectedVsCodeBridges(
    MacInputTriggerKey effectiveTrigger,
    std::wstring* outSummary = nullptr,
    const std::wstring& appDataOverride = L"");

int RemoveAllDetectedVsCodeBridges(
    std::wstring* outSummary = nullptr,
    const std::wstring& appDataOverride = L"");

// Re-syncs ONLY VS Code-family editors that already have the saeot bridge block registered
// whenever the user changes the subword trigger key (never touches unlinked editors).
int SyncRegisteredVsCodeBridgesForTrigger(
    MacInputTriggerKey effectiveTrigger,
    std::wstring* outSummary = nullptr,
    const std::wstring& appDataOverride = L"");

// Fast check used by MacInputEngine: returns true if `procNameLower` is a VS Code-family editor
// whose `keybindings.json` currently has all 6 native subword commands registered.
bool IsVsCodeProcessBridgeRegistered(
    const std::wstring& procNameLower,
    const std::wstring& appDataOverride = L"");

// ============================================================================
// JetBrains IDE (Rider / IntelliJ IDEA / PyCharm / WebStorm / CLion / Android Studio)
// Opt-In `InDifferentHumpsMode` Native Keymap Bridge
// ============================================================================
struct JetBrainsBridgeIdeStatus {
    std::wstring ideName;               // e.g. L"Rider2025.3", L"IntelliJIdea2025.2", L"AndroidStudio2025.1"
    std::wstring configDir;             // %APPDATA%\JetBrains\Rider2025.3
    std::wstring keymapXmlPath;         // <configDir>\keymaps\saeot macOS Subword.xml
    std::wstring optionsKeymapXmlPath;  // <configDir>\options\windows\keymap.xml
    std::wstring activeKeymapName;      // Active keymap name from options/windows/keymap.xml (e.g. L"Windows" or L"saeot macOS Subword")
    std::wstring originalParentKeymap;  // Parent keymap preserved inside saeot keymap XML
    std::wstring boundTriggerPrefix;    // L"F13..F16", L"alt", or L"control alt"
    bool         keymapFileExists      = false;
    bool         isActiveKeymap        = false;
    int          registeredActionCount = 0; // 0..6 InDifferentHumpsMode actions found
};

JetBrainsBridgeIdeStatus InspectJetBrainsConfigDir(
    const std::wstring& ideName,
    const std::wstring& configDir);

bool InstallJetBrainsConfigDir(
    const std::wstring& configDir,
    MacInputTriggerKey effectiveTrigger,
    std::wstring* outError = nullptr);

bool RemoveJetBrainsConfigDir(
    const std::wstring& configDir,
    std::wstring* outError = nullptr);

std::vector<JetBrainsBridgeIdeStatus> InspectJetBrainsKeymapBridgeStatuses(
    const std::wstring& appDataOverride = L"");

int InstallAllDetectedJetBrainsBridges(
    MacInputTriggerKey effectiveTrigger,
    std::wstring* outSummary = nullptr,
    const std::wstring& appDataOverride = L"");

int RemoveAllDetectedJetBrainsBridges(
    std::wstring* outSummary = nullptr,
    const std::wstring& appDataOverride = L"");

// Re-syncs ONLY JetBrains IDEs that already have the saeot keymap registered/active
// whenever the user changes the subword trigger key (never touches unlinked IDEs).
int SyncRegisteredJetBrainsBridgesForTrigger(
    MacInputTriggerKey effectiveTrigger,
    std::wstring* outSummary = nullptr,
    const std::wstring& appDataOverride = L"");

// Fast check used by MacInputEngine: returns true if `procNameLower` is a JetBrains IDE
// whose `saeot macOS Subword` keymap is currently active with all 6 actions registered.
bool IsJetBrainsProcessBridgeRegistered(
    const std::wstring& procNameLower,
    const std::wstring& appDataOverride = L"");

} // namespace saeot
