#pragma once

#include "saeot_shared.h"
#include "saeot_window_placement.h"
#include <string>
#include <vector>

namespace saeot {

struct SaeotGeneralSettings {
    bool                   enabled           = true;
    std::wstring           language          = L"auto"; // "auto", "ko", "en", or any lang/*.lang code
    bool                   applyToTray       = true;    // true = apply macOS font rendering to saeot Settings & tray UI itself
    bool                   enableTraceLog    = false;   // false = errors-only log (default); true = also record full attempt/info trace
    bool                   enableErrorNotifications = true; // true = show OS balloon/toast on new error (deduplicated per error type + process); false = silent (red '!' tray overlay only)
    std::wstring           uiTheme           = L"auto"; // "auto" (follow system), "light", or "dark"
    SaeotChromiumBoostMode chromiumBoostMode = kChromiumBoostOff;     // Chromium CIG boost scope: off (default) | hanja | all
    SaeotUpdateChannel     updateChannel     = kUpdateChannelRelease; // Update channel: release (default) | beta
    bool                   autoGdiScaling    = true;                  // Auto-promote DPI-Unaware legacy GDI apps/installers to UNAWARE_GDISCALED (default true)
    SaeotNfdRenderMode     nfdRenderMode     = kNfdRenderNfcOnly;     // Transparent NFD->NFC rendering: off | nfc (default)
    SaeotClipboardNfdMode  clipboardNfdMode  = kClipboardNfdNotify;   // Clipboard NFD detection/conversion: off | notify (default) | auto
    float                  diagDetailRatio   = 0.44f;                 // Diagnostic log explanation pane size ratio [0.15..0.88]
    bool                   diagSideBySide    = false;                 // Diagnostic log split orientation: false=top/bottom, true=side-by-side
    SettingsWindowSavedState settingsWin{};                           // Persisted Settings window geometry, maximized state & sidebar collapse state
};

struct UserExclusionEntry {
    std::wstring processName; // Lowercase executable basename (e.g. "app.exe")
    bool         enabled = true;
    std::wstring comment;     // Optional single-line user comment/memo (trimmed, max 160 chars)

    bool operator==(const UserExclusionEntry& o) const noexcept {
        return processName == o.processName && enabled == o.enabled && comment == o.comment;
    }
};

enum class BuiltInExclusionCategory : uint32_t {
    SystemCore           = 0,
    SecurityAndAntiCheat = 1,
    GpuDaemon            = 2,
    CliAndBackground     = 3,
    SaeotInternal        = 4
};

struct BuiltInExclusionEntry {
    std::wstring             processName;
    BuiltInExclusionCategory category = BuiltInExclusionCategory::SystemCore;
};

// System shared data dir (%ProgramData%\saeot) and user-writable data dir (%LOCALAPPDATA%\saeot)
std::wstring GetSaeotDataDir();
std::wstring GetSaeotUserDataDir();
std::wstring GetDefaultConfigPath();
std::wstring GetCurrentProcessNameLower();
std::wstring GetExecutableDirectory();

// Loads/saves rendering config + general settings (enabled, language) with dual-location
// persistence so standard users and elevated services always preserve settings across restarts!
bool LoadConfigFromIni(
    const std::wstring& iniPath,
    SaeotConfig& outConfig,
    std::vector<std::wstring>* outUserExclusions = nullptr,
    SaeotGeneralSettings* outGeneral = nullptr);

bool SaveConfigToIni(
    const std::wstring& iniPath,
    const SaeotConfig& config,
    const std::vector<std::wstring>& userExclusions = {},
    const SaeotGeneralSettings* general = nullptr);

// Convenience helpers for persisting active toggle, language, UI theme & Chromium boost mode across restarts
bool SaveEnabledStateToIni(bool enabled);
bool SaveLanguageToIni(const std::wstring& langPref);
std::wstring LoadLanguageFromIni();
bool SaveUiThemeToIni(const std::wstring& themePref);
std::wstring LoadUiThemeFromIni();
bool ParseChromiumBoostMode(const std::wstring& raw, SaeotChromiumBoostMode& outMode);
std::wstring ChromiumBoostModeToKey(SaeotChromiumBoostMode mode);
std::wstring ChromiumBoostModeToName(SaeotChromiumBoostMode mode);
bool SaveChromiumBoostModeToIni(SaeotChromiumBoostMode mode);
SaeotChromiumBoostMode LoadChromiumBoostModeFromIni();
bool ParseUpdateChannel(const std::wstring& raw, SaeotUpdateChannel& outChannel);
std::wstring UpdateChannelToKey(SaeotUpdateChannel ch);
std::wstring UpdateChannelToName(SaeotUpdateChannel ch);
bool SaveUpdateChannelToIni(SaeotUpdateChannel ch);
SaeotUpdateChannel LoadUpdateChannelFromIni();
bool SaveAutoGdiScalingToIni(bool enabled);
bool ParseNfdRenderMode(const std::wstring& raw, SaeotNfdRenderMode& outMode);
std::wstring NfdRenderModeToKey(SaeotNfdRenderMode mode);
std::wstring NfdRenderModeToName(SaeotNfdRenderMode mode);
bool SaveNfdRenderModeToIni(SaeotNfdRenderMode mode);
SaeotNfdRenderMode LoadNfdRenderModeFromIni();
bool ParseClipboardNfdMode(const std::wstring& raw, SaeotClipboardNfdMode& outMode);
std::wstring ClipboardNfdModeToKey(SaeotClipboardNfdMode mode);
std::wstring ClipboardNfdModeToName(SaeotClipboardNfdMode mode);
bool SaveClipboardNfdModeToIni(SaeotClipboardNfdMode mode);
SaeotClipboardNfdMode LoadClipboardNfdModeFromIni();
bool SaveDiagPaneLayoutToIni(float detailRatio, bool sideBySide);
bool SaveSettingsWindowStateToIni(const SettingsWindowSavedState& state);
bool SaveErrorNotificationsToIni(bool enabled);
bool LoadErrorNotificationsFromIni();

// Normalizes user input ("auto"/"system"/"default" -> "auto", "light" -> "light", "dark" -> "dark", invalid -> "")
std::wstring NormalizeUiThemePreference(const std::wstring& rawPref);
// Queries Windows 11 Personalize\AppsUseLightTheme (true = System Dark Mode for apps)
bool IsSystemAppsDarkTheme();
// Queries Windows 11 Personalize\SystemUsesLightTheme (true = System Dark Mode for taskbar/tray menus)
bool IsSystemTaskbarDarkTheme();
// Resolves effective dark mode (true = dark, false = light) for Settings panel or Tray menu
bool ResolveEffectiveUiDarkMode(const std::wstring& themePref, bool forTrayMenu = false);
std::wstring UiThemeToName(const std::wstring& themePref);

// Resets all font/pixel/rendering parameters to factory defaults (macOS Sequoia · Grayscale)
// while preserving the user's selected UI language and exclusions.
SaeotConfig ResetConfigToDefaults(bool saveToDisk = true);

// Returns true if the process name (case-insensitive, basename like "dwm.exe") must never be hooked/injected.
bool IsAntiCheatProcessName(const std::wstring& procNameLower);
bool IsAntiCheatProtectedImagePath(const std::wstring& fullExePath);
// Pure headless GPU driver containers/telemetry/hook-loaders with ZERO UI text (excluded from injection).
bool IsHeadlessGpuDriverDaemonName(const std::wstring& procNameLower);
// Returns true if a Chromium Embedded Framework (CEF) `libcef.dll` sits alongside `fullExePath`
// (cached per directory). Never matches Chrome/Edge/WebView2/Firefox/Electron/Win32/Office apps.
bool HasCefRuntimeSiblingFile(const std::wstring& fullExePath);
// Interactive GPU companion/overlay/CEF GUI apps (NVIDIA App, NVIDIA Overlay, AMD Adrenalin,
// Intel Arc Control, RTSS, MSI Afterburner, Wallpaper Engine, CefViewWing, and any CEF host
// shipping libcef.dll): NOT excluded — injected in Safe Font-Only Mode after startup settles.
bool IsGpuOverlayOrCefUiProcessName(const std::wstring& procNameLower);
bool IsGpuOverlayOrCefUiImagePath(const std::wstring& fullExePath);
bool IsMandatoryExcludedProcess(const std::wstring& procNameLower);
bool IsProcessExcluded(const std::wstring& procNameLower, const std::vector<std::wstring>& userExclusions);

// Normalizes user input (full path, quoted path, or filename) to a valid lowercase executable
// basename suitable for [ExcludeProcesses] INI storage. Returns empty string if invalid.
std::wstring NormalizeExclusionProcessName(const std::wstring& rawInput);

// Normalizes an optional exclusion comment to a clean single-line string (trimmed, max 160 chars).
std::wstring NormalizeExclusionComment(const std::wstring& rawComment);

// Loads all user rendering exclusion entries (both enabled "=1" and disabled "=0") from [ExcludeProcesses].
bool LoadUserExclusionEntries(const std::wstring& iniPath, std::vector<UserExclusionEntry>& outEntries);

// Persists the complete user rendering exclusion list to [ExcludeProcesses] (clearing removed items
// and writing "=1" for enabled, "=0" for disabled) with dual-location mirroring.
bool SaveUserExclusionEntries(const std::wstring& iniPath, const std::vector<UserExclusionEntry>& entries);

// Extracts only active (enabled == true) lowercase process names from UserExclusionEntry list.
std::vector<std::wstring> ExtractActiveUserExclusions(const std::vector<UserExclusionEntry>& entries);

// Returns the complete deduplicated, categorized catalog of built-in compatibility exclusions
// (OS core, security/anti-cheat, headless GPU daemons, CLI/background workers, saeot internal).
const std::vector<BuiltInExclusionEntry>& GetBuiltInExclusionEntries();

// Returns true for Windows Console Host processes ("conhost.exe" / "openconsole.exe"),
// which should only be injected when hosting a visible ConsoleWindowClass window (never headless ConPTY).
bool IsConsoleHostProcessName(const std::wstring& procNameLower) noexcept;

// Returns true for Windows COM Surrogate hosts ("dllhost.exe"), which should only be injected
// when hosting a visible GUI dialog (e.g. font installation progress dialog, elevated file operation
// progress dialog, Photo Viewer, shell property/security dialogs) or a known interactive UI AppID —
// never headless background COM surrogates!
bool IsComSurrogateProcessName(const std::wstring& procNameLower) noexcept;

// Returns true for Windows Installer client/service host ("msiexec.exe"), which should only be
// injected in interactive user sessions (session > 0) when hosting a visible installer UI dialog
// (e.g. MsiDialogCloseClass / MsiDialogNoCloseClass progress/wizard windows) or launched with an
// interactive MSI command line — never Session-0 Windows Installer Service (/V), silent installs
// (/qn, /quiet), or headless custom-action / -Embedding background workers!
bool IsMsiInstallerProcessName(const std::wstring& procNameLower) noexcept;

// Returns true for the Windows CUI Java launcher ("java.exe"), which is used by JetBrains IDE
// Patch Updater (com.intellij.updater.Runner / SwingUpdaterUI) and Swing desktop apps.
// Must only be early-injected when its command line or runtime path indicates an interactive GUI
// launch (never headless CLI tools like gradle, maven, javac, or java -version).
bool IsJavaConsoleLauncherProcessName(const std::wstring& procNameLower) noexcept;

// Returns true for Windows PowerShell 5.1 ("powershell.exe", never PowerShell 7 "pwsh.exe").
// Interactive sessions receive lightweight console-only PSReadLine 2.0.0 cursor-width parity hooks
// (zero GDI/DirectWrite/FreeType hooks) to fix Windows 11's U+2189..U+FFE6 2-cell caret drift bug.
bool IsWinPowerShellProcessName(const std::wstring& procNameLower) noexcept;

// Returns true for interactive PowerShell console hosts ("powershell.exe" or "pwsh.exe") eligible
// for ultra-lightweight Console-Only Mode (zero FreeType/GDI/DWrite hooks — fixes PSReadLine 2.0.0
// symbol drift and PSReadLine 2.x NFD caret drift in Windows Terminal).
bool IsPowerShellConsoleCompatProcessName(const std::wstring& procNameLower) noexcept;

// Returns true for Windows Terminal ("windowsterminal.exe").
bool IsWindowsTerminalProcessName(const std::wstring& procNameLower) noexcept;

// Returns true for Cygwin/MSYS2 terminal emulators ("mintty.exe", e.g. standalone Git Bash)
// whose startup /etc/profile + git.exe ConPTY DSR handshake requires post-settle injection and
// lightweight GDI/DirectWrite-only hooking without CreateProcess/WM_FONTCHANGE interference.
bool IsCygwinMsysTerminalProcessName(const std::wstring& procNameLower) noexcept;

// Returns true for Microsoft Office Click-to-Run user applications (Excel, Word, PowerPoint,
// Outlook, OneNote, Access, Publisher, Visio, Project) that load AppVIsvSubsystems*.dll /
// Microsoft Detours (.c2r / .detourc). These stay 100% ENABLED for GDI + DirectWrite + D2D + GDI+
// macOS font rendering, while skipping pre-entry APC, premature ETW startup injection, and
// conflicting CreateProcess/LoadLibraryExW/CreateWindowEx/Titlebar hooks!
bool IsOfficeClickToRunAppProcessName(const std::wstring& procNameLower) noexcept;

// Localized display names (powered by saeot::i18n)
std::wstring PresetToName(SaeotPreset preset);
std::wstring RenderModeToName(SaeotRenderMode mode);
std::wstring HintingModeToName(SaeotHintingMode mode);
std::wstring LcdFilterModeToName(SaeotLcdFilterMode mode);

// Descriptor for an installed system/user font file containing an embedded bitmap (EBDT/EBLC/bdat) table.
struct EbdtFontInfo {
    std::wstring fileName;
    std::wstring fullPath;
    std::wstring mirrorPath;
    uint32_t     subFaceCount = 1;
    bool         hasEbdt      = false;
    bool         hasEblc      = false;
    bool         mirrorCached = false;
    bool         mirrorValid  = false;
};

// Aggregated EBDT mirror cache & per-font validity snapshot across all installed system/user fonts.
struct EbdtMirrorSummary {
    size_t totalFonts  = 0;
    size_t cachedCount = 0;
    size_t validCount  = 0;
    std::vector<EbdtFontInfo> fonts;

    bool AllValid() const noexcept {
        return totalFonts == 0 || validCount == totalFonts;
    }
};

// Fast header-only inspection of a TTF/OTF/TTC file for non-color embedded bitmap tables (EBDT/EBLC/bdat).
bool InspectFontFileForEbdt(const std::wstring& filePath, EbdtFontInfo* outInfo = nullptr);

// Scans installed system (C:\Windows\Fonts) and user (%LOCALAPPDATA%\Microsoft\Windows\Fonts) fonts
// and returns all fonts containing EBDT/EBLC/bdat embedded bitmap tables (excluding color emoji fonts).
std::vector<EbdtFontInfo> EnumerateSystemEbdtFonts();

// Strips non-color embedded bitmap tables (EBDT/EBLC/EBSC/bdat/bloc) and clears 'gasp'
// TrueType grid-fitting flags (setting 0x000A: GASP_DOGRAY | GASP_SYMMETRIC_SMOOTHING)
// in-place inside a TTF/OTF/TTC binary buffer.
// Preserves all vector outlines and refuses to modify color emoji or bitmap-only fonts.
bool StripEbdtFromSfntBuffer(std::vector<uint8_t>& fontBytes);

// Verifies that mirrorPath is a readable, structurally valid TTF/OTF/TTC file containing
// ZERO non-color embedded bitmap tables (EBDT/EBLC/EBSC/bdat/bloc).
bool VerifyStrippedEbdtMirrorFile(const std::wstring& mirrorPath);

// Applies subtle macOS-like optical 'glyf' stem darkening ONLY to CJK Ideograph (Hanja/Kanji)
// simple glyphs (U+3400..U+4DBF, U+4E00..U+9FFF, U+F900..U+FAFF, U+20000..U+2FA1F, excluding any
// GID also mapped to non-Hanja), leaving Hangul, Kana, Latin, digits, and Bold faces untouched.
// Optionally strips EBDT/EBLC tables and/or clears 'gasp' grid-fitting (0x000A) in the same rebuild.
// Returns true iff at least one Hanja glyph was safely emboldened and the SFNT buffer was rebuilt.
bool ApplyHanjaGlyfBoostToSfntBuffer(
    std::vector<uint8_t>& fontBytes,
    uint32_t hanjaBoostTier,
    bool stripEbdt,
    bool stripGaspGridfit,
    uint32_t* outBoostedGlyphs = nullptr);

// Ensures an EBDT-stripped mirror copy of srcFontPath exists in saeot's cache directory
// (without ever modifying C:\Windows\Fonts!) with AppContainer/LPAC read ACLs so Chromium/Edge
// DWriteFontProxyImpl / FontDataServiceImpl can pass it safely to CIG-protected renderers.
// Set forceRebuild=true to regenerate the mirror file & re-apply AppContainer/LPAC ACLs cleanly.
// When hanjaBoostTier (1..3) is non-zero, also applies Hanja-only optical 'glyf' stem darkening.
bool EnsureEbdtStrippedFontCopy(
    const std::wstring& srcFontPath,
    std::wstring& outStrippedPath,
    bool forceRebuild = false,
    uint32_t hanjaBoostTier = 0);

// Clears TrueType grid-fitting flags in the 'gasp' table (version 1, all ranges -> 0x000A:
// GASP_DOGRAY | GASP_SYMMETRIC_SMOOTHING) in-place inside a TrueType TTF/TTC buffer while
// preserving all vector outlines. Refuses color emoji fonts and OTF/CFF fonts.
bool StripGaspGridfitFromSfntBuffer(std::vector<uint8_t>& fontBytes);

// Verifies that mirrorPath is a readable, structurally valid non-color TrueType TTF/TTC whose
// 'gasp' table has version == 1 and every range behavior == 0x000A (unhinted symmetric grayscale).
bool VerifyUnhintedGaspMirrorFile(const std::wstring& mirrorPath);

// Lazily creates/verifies a mirror copy of a non-EBDT TrueType font inside
// %ProgramData%\saeot\unhint_cache\ (fallback %LOCALAPPDATA%\saeot\unhint_cache\) with
// AppContainer/LPAC read ACLs so CIG-protected Chromium/Edge DirectWrite renderers draw smooth
// macOS-like unhinted curves and/or Hanja-only optical stem darkening without ever touching
// C:\Windows\Fonts or disabling CIG.
bool EnsureUnhintedGaspFontCopy(
    const std::wstring& srcFontPath,
    std::wstring& outMirrorPath,
    bool forceRebuild = false,
    uint32_t hanjaBoostTier = 0,
    bool stripGaspGridfit = true);

// Best-effort cleanup of cached font mirror files (used on cache rebuild & uninstall).
void ClearUnhintedGaspCache();
void ClearEbdtMirrorCache();

// Inspects (and optionally caches) every installed system/user EBDT font and validates each mirror file.
EbdtMirrorSummary InspectSystemEbdtMirrorStatus(bool ensureCached = false, uint32_t hanjaBoostTier = 0);

// Re-scans all installed system/user EBDT fonts, purges orphaned stale mirrors, rebuilds/re-verifies
// every mirror copy with fresh AppContainer/LPAC ACLs, and returns the updated summary.
EbdtMirrorSummary RebuildSystemEbdtCache(uint32_t hanjaBoostTier = 0);

// Pre-warms EBDT-stripped mirror copies for all installed system/user EBDT fonts.
// Returns the number of verified EBDT-stripped mirror files ready on disk.
size_t WarmupSystemEbdtCache(uint32_t hanjaBoostTier = 0);

} // namespace saeot
