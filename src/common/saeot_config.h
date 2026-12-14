#pragma once

#include "saeot_shared.h"
#include <string>
#include <vector>

namespace saeot {

struct SaeotGeneralSettings {
    bool         enabled        = true;
    std::wstring language       = L"auto"; // "auto", "ko", "en", or any lang/*.lang code
    bool         applyToTray    = true;    // true = apply macOS font rendering to saeot Settings & tray UI itself
    bool         enableTraceLog = false;   // false = errors-only log (default); true = also record full attempt/info trace
    std::wstring uiTheme        = L"auto"; // "auto" (follow system), "light", or "dark"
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

// Convenience helpers for persisting active toggle, language & UI theme across restarts
bool SaveEnabledStateToIni(bool enabled);
bool SaveLanguageToIni(const std::wstring& langPref);
std::wstring LoadLanguageFromIni();
bool SaveUiThemeToIni(const std::wstring& themePref);
std::wstring LoadUiThemeFromIni();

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
bool IsMandatoryExcludedProcess(const std::wstring& procNameLower);
bool IsProcessExcluded(const std::wstring& procNameLower, const std::vector<std::wstring>& userExclusions);

// Returns true for Windows Console Host processes ("conhost.exe" / "openconsole.exe"),
// which should only be injected when hosting a visible ConsoleWindowClass window (never headless ConPTY).
bool IsConsoleHostProcessName(const std::wstring& procNameLower) noexcept;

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

// Ensures an EBDT-stripped mirror copy of srcFontPath exists in saeot's cache directory
// (without ever modifying C:\Windows\Fonts!) with AppContainer/LPAC read ACLs so Chromium/Edge
// DWriteFontProxyImpl / FontDataServiceImpl can pass it safely to CIG-protected renderers.
// Set forceRebuild=true to regenerate the mirror file & re-apply AppContainer/LPAC ACLs cleanly.
bool EnsureEbdtStrippedFontCopy(const std::wstring& srcFontPath, std::wstring& outStrippedPath, bool forceRebuild = false);

// Clears TrueType grid-fitting flags in the 'gasp' table (version 1, all ranges -> 0x000A:
// GASP_DOGRAY | GASP_SYMMETRIC_SMOOTHING) in-place inside a TrueType TTF/TTC buffer while
// preserving all vector outlines. Refuses color emoji fonts and OTF/CFF fonts.
bool StripGaspGridfitFromSfntBuffer(std::vector<uint8_t>& fontBytes);

// Verifies that mirrorPath is a readable, structurally valid non-color TrueType TTF/TTC whose
// 'gasp' table has version == 1 and every range behavior == 0x000A (unhinted symmetric grayscale).
bool VerifyUnhintedGaspMirrorFile(const std::wstring& mirrorPath);

// Lazily creates/verifies an unhinted 'gasp' mirror copy of a hinted TrueType font inside
// %ProgramData%\saeot\unhint_cache\ (fallback %LOCALAPPDATA%\saeot\unhint_cache\) with
// AppContainer/LPAC read ACLs so CIG-protected Chromium/Edge DirectWrite renderers draw smooth
// macOS-like unhinted curves without ever touching C:\Windows\Fonts or disabling CIG.
bool EnsureUnhintedGaspFontCopy(const std::wstring& srcFontPath, std::wstring& outMirrorPath, bool forceRebuild = false);

// Best-effort cleanup of cached font mirror files (used on cache rebuild & uninstall).
void ClearUnhintedGaspCache();
void ClearEbdtMirrorCache();

// Inspects (and optionally caches) every installed system/user EBDT font and validates each mirror file.
EbdtMirrorSummary InspectSystemEbdtMirrorStatus(bool ensureCached = false);

// Re-scans all installed system/user EBDT fonts, purges orphaned stale mirrors, rebuilds/re-verifies
// every mirror copy with fresh AppContainer/LPAC ACLs, and returns the updated summary.
EbdtMirrorSummary RebuildSystemEbdtCache();

// Pre-warms EBDT-stripped mirror copies for all installed system/user EBDT fonts.
// Returns the number of verified EBDT-stripped mirror files ready on disk.
size_t WarmupSystemEbdtCache();

} // namespace saeot
