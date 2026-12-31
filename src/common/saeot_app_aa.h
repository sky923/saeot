#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace saeot {

// ============================================================================
// Per-Application Font Antialiasing Detector & Grayscale Switcher
//
// Detects installed Windows applications that maintain their own Subpixel vs.
// Grayscale font antialiasing configuration (JetBrains IDEs, Android Studio,
// Windows Terminal, Sublime Text, Mozilla Firefox, Thunderbird, PuTTY), reads
// their current active antialiasing mode, and safely switches them to Grayscale
// (or cleanly reverts them back to stock defaults) with atomic file replacement.
// ============================================================================

enum class AppAaFamily : uint32_t {
    JetBrains       = 0, // Rider, IntelliJ IDEA, PyCharm, WebStorm, CLion, GoLand, Android Studio, etc.
    WindowsTerminal = 1, // Microsoft Windows Terminal (Stable / Preview / Unpackaged)
    SublimeText     = 2, // Sublime Text 4 / 3
    Firefox         = 3, // Mozilla Firefox
    Thunderbird     = 4, // Mozilla Thunderbird
    PuTTY           = 5, // PuTTY Default Settings (HKCU registry)
};

enum class AppAaMode : uint32_t {
    Subpixel  = 0, // Subpixel / ClearType (default on Windows for these apps)
    Grayscale = 1, // Pure Grayscale antialiasing (recommended for saeot)
    Aliased   = 2, // Antialiasing disabled / aliased
    Mixed     = 3, // Partially Grayscale (e.g. JetBrains IDE vs Editor differ, or WT profile override)
};

struct AppAaEntry {
    std::wstring id;                 // Stable unique key (e.g. L"jb:Rider2026.3", L"wt:stable", L"st:4", L"ff:default-release")
    AppAaFamily  family              = AppAaFamily::JetBrains;
    std::wstring displayName;        // Human-readable name (e.g. L"JetBrains Rider2026.3", L"Windows Terminal")
    std::wstring configPath;         // Config file path or registry key path
    AppAaMode    currentMode         = AppAaMode::Subpixel;
    bool         isImplicitDefault   = true;  // True when key is omitted (relying on app's Subpixel default)
    bool         requiresAppRestart  = true;  // False for apps that hot-reload config (Windows Terminal, Sublime Text)
    std::wstring rawDetail;          // Concise technical detail (e.g. L"IDE: Subpixel · Editor: Subpixel", L"antialiasingMode: cleartype")
    std::wstring secondaryPath;      // Optional companion file (e.g. Firefox prefs.js alongside user.js)
};

// Optional path overrides for deterministic sandbox testing (empty = real user profile paths)
struct AppAaDiscoveryRoots {
    std::wstring appDataRoaming; // overrides %APPDATA%
    std::wstring appDataLocal;   // overrides %LOCALAPPDATA%
    std::wstring puttyRegSubKey; // overrides Software\SimonTatham\PuTTY\Sessions\Default%20Settings (empty = default; L"-" = skip)
};

// Discovers all installed supported apps and inspects their current antialiasing configuration.
std::vector<AppAaEntry> DiscoverAppAaStatuses(const AppAaDiscoveryRoots* rootsOverride = nullptr);

// Switches a single detected app entry to Grayscale antialiasing (atomic write, preserves user settings/comments).
bool SetAppAaEntryToGrayscale(const AppAaEntry& entry, std::wstring* outError = nullptr);

// Reverts a single detected app entry back to its stock default (Subpixel / ClearType).
bool RevertAppAaEntryToDefault(const AppAaEntry& entry, std::wstring* outError = nullptr);

// Batch helpers for switching all detected non-Grayscale apps to Grayscale or reverting all Grayscale apps.
int SetAllDetectedAppsToGrayscale(
    std::vector<AppAaEntry>* outUpdatedEntries = nullptr,
    std::wstring* outSummary = nullptr,
    const AppAaDiscoveryRoots* rootsOverride = nullptr);

int RevertAllDetectedAppsToDefault(
    std::vector<AppAaEntry>* outUpdatedEntries = nullptr,
    std::wstring* outSummary = nullptr,
    const AppAaDiscoveryRoots* rootsOverride = nullptr);

// Pure file-level helpers (also directly unit-testable)
AppAaEntry InspectJetBrainsUiLnfFile(const std::wstring& ideDisplayName, const std::wstring& uiLnfPath);
bool       ApplyJetBrainsUiLnfGrayscale(const std::wstring& uiLnfPath, bool toGrayscale, std::wstring* outError = nullptr);

AppAaEntry InspectWindowsTerminalSettingsFile(const std::wstring& id, const std::wstring& displayName, const std::wstring& settingsPath);
bool       ApplyWindowsTerminalGrayscale(const std::wstring& settingsPath, bool toGrayscale, std::wstring* outError = nullptr);

AppAaEntry InspectSublimePreferencesFile(const std::wstring& id, const std::wstring& displayName, const std::wstring& prefsPath);
bool       ApplySublimeGrayscale(const std::wstring& prefsPath, bool toGrayscale, std::wstring* outError = nullptr);

AppAaEntry InspectGeckoProfileFiles(AppAaFamily family, const std::wstring& id, const std::wstring& displayName, const std::wstring& profileDir);
bool       ApplyGeckoProfileGrayscale(const std::wstring& userJsPath, const std::wstring& prefsJsPath, bool toGrayscale, std::wstring* outError = nullptr);

} // namespace saeot
