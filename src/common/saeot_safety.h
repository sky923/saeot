#pragma once

#include "saeot_shared.h"
#include <windows.h>
#include <string>

namespace saeot {

// Returns true if Windows booted into Safe Mode or Safe Mode with Networking.
bool IsWindowsSafeMode();

// Returns true if the user is holding Left Ctrl + Left Shift during startup to bypass Saeot.
bool IsBootBypassKeyHeld();

// Crash-loop watchdog: tracks unclean restarts within a 60-second window.
class StartupWatchdog {
public:
    StartupWatchdog();

    // Call at service startup. Returns false if crash-loop threshold (>=3 unclean starts in 60s) is tripped!
    bool RecordStartAndCheckHealthy();

    // Call during clean shutdown to clear the active unclean flag.
    void RecordCleanShutdown();

    // Manually resets crash history (e.g. after user explicitly re-enables).
    void Reset();

private:
    std::wstring m_statePath;
};

// DirectWrite / Chromium (Chrome 132+) per-display Avalon.Graphics parameters mapped from SaeotConfig.
struct AvalonDisplayParams {
    DWORD gammaLevel = 1421;                    // 1000..2200 (lower = darker/richer macOS weight in unhooked DWrite/Skia)
    DWORD enhancedContrastLevel = 185;          // 0..400 (100 = 1.0)
    DWORD grayscaleEnhancedContrastLevel = 230; // 0..400
    DWORD clearTypeLevel = 0;                   // 0..100 (0 = pure grayscale)
    DWORD pixelStructure = 0;                   // 0 = Flat, 1 = RGB, 2 = BGR
    DWORD textContrastLevel = 3;                // 0..6
    BOOL  enableFontSmoothing = TRUE;           // FALSE only for Aliased 1-bit Mono mode
    DWORD fontSmoothingType = 1;                // FE_FONTSMOOTHINGSTANDARD (1) or FE_FONTSMOOTHINGCLEARTYPE (2)
    DWORD fontSmoothingOrientation = 1;         // FE_FONTSMOOTHINGORIENTATIONRGB (1) or BGR (0)
};

// Safely backs up and restores Windows native ClearType / FontSmoothing / Avalon.Graphics registry settings.
class NativeRegistryGuard {
public:
    static constexpr DWORD kMinFontSmoothingContrast     = 1000u;
    static constexpr DWORD kMaxFontSmoothingContrast     = 2200u;
    static constexpr DWORD kDefaultFontSmoothingContrast = 1200u;

    // Sanitizes FontSmoothingGamma / SPI_SETFONTSMOOTHINGCONTRAST into Windows' valid [1000, 2200] range
    // (100..220 in OpenJDK/JetBrains RenderingHints.KEY_TEXT_LCD_CONTRAST) so invalid OS values like 0
    // can never be backed up, written, or restored and crash Java/Swing/JetBrains IDEs.
    static DWORD SanitizeFontSmoothingContrast(DWORD raw) noexcept;
    static DWORD SanitizeFontSmoothingType(DWORD raw) noexcept;
    static DWORD SanitizeFontSmoothingOrientation(DWORD raw) noexcept;

    // Computes macOS-calibrated Windows DirectWrite / Chrome Avalon.Graphics parameters for a SaeotConfig.
    static AvalonDisplayParams ComputeAvalonParamsForConfig(
        const SaeotConfig& cfg,
        SaeotChromiumBoostMode boostMode = kChromiumBoostHanjaOnly) noexcept;

    // Saves current Windows ClearType & Avalon.Graphics settings if no backup exists yet
    // (and self-heals any previously backed-up invalid FontSmoothingGamma such as 0).
    static bool BackupNativeSettingsIfNeeded();

    // Checks live SPI_GETFONTSMOOTHINGCONTRAST & HKCU\Control Panel\Desktop\FontSmoothingGamma;
    // if either is invalid (e.g. 0 on fresh Windows 11), repairs it to 1200 so Java/JetBrains apps never crash.
    // Returns true if a repair was performed.
    static bool RepairInvalidSystemContrastIfNeeded();

    // Configures Windows desktop FontSmoothing + Avalon.Graphics (GammaLevel, EnhancedContrastLevel,
    // GrayscaleEnhancedContrastLevel, ClearTypeLevel, PixelStructure) for macOS-consistent Chrome/DirectWrite rendering.
    static bool ApplyMacOSFriendlyDesktopSmoothing(
        const SaeotConfig& cfg,
        SaeotChromiumBoostMode boostMode = kChromiumBoostHanjaOnly);
    static bool ApplyMacOSFriendlyDesktopSmoothing();

    // Restores the exact backed-up Windows native ClearType & Avalon.Graphics settings cleanly.
    static bool RestoreNativeWindowsSettings();
};

// Returns true if the current process is running with elevated Administrator privileges.
bool IsCurrentProcessElevated();

// Returns true if a process with the given PID is currently alive.
bool IsProcessAlive(DWORD pid);

// Grants ALL APPLICATION PACKAGES (S-1-15-2-1) Read & Execute ACL to hook DLLs for Windows 11 AppContainer/WinUI3 apps.
bool GrantAppContainerReadExecuteAcl(const std::wstring& filePath);

// Official system installation verification metadata (HKLM\SOFTWARE\saeot).
struct SaeotInstallStatus {
    bool hasOfficialInstallRecord = false;
    bool runningFromInstalledPath = false;
    bool serviceFromInstalledPath = true;
    std::wstring registeredInstallDir;
    std::wstring registeredVersion;
    std::wstring currentExecDir;
    std::wstring serviceExecDir;
};

// Returns the default Windows system installation directory (e.g. C:\Program Files\saeot).
std::wstring GetDefaultOfficialInstallDir();

// Normalizes a directory path (full path, no trailing backslash) for reliable case-insensitive comparison.
std::wstring NormalizeDirectoryPathW(const std::wstring& path);

// Checks HKLM\SOFTWARE\saeot and verifies whether the current executable (and optional servicePid)
// are running from the officially installed system directory.
SaeotInstallStatus QuerySaeotInstallStatus(DWORD servicePid = 0);

// Broadcasts WM_SETTINGCHANGE / WM_FONTCHANGE and triggers top-level windows to repaint immediately.
void BroadcastSystemFontRefresh();

// Appends a timestamped diagnostic message to %ProgramData%\Saeot\logs\saeot.log.
void LogMessage(const wchar_t* component, const wchar_t* fmt, ...);

} // namespace saeot
