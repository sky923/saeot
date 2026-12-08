#pragma once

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

// Safely backs up and restores Windows native ClearType / FontSmoothing registry settings.
class NativeRegistryGuard {
public:
    // Saves current Windows ClearType settings if no backup exists yet.
    static bool BackupNativeSettingsIfNeeded();

    // Configures Windows desktop FontSmoothing to standard (non-ClearType) while Saeot is active.
    static bool ApplyMacOSFriendlyDesktopSmoothing();

    // Restores the exact backed-up Windows native ClearType settings (or Windows 11 defaults if no backup).
    static bool RestoreNativeWindowsSettings();
};

// Returns true if the current process is running with elevated Administrator privileges.
bool IsCurrentProcessElevated();

// Returns true if a process with the given PID is currently alive.
bool IsProcessAlive(DWORD pid);

// Grants ALL APPLICATION PACKAGES (S-1-15-2-1) Read & Execute ACL to hook DLLs for Windows 11 AppContainer/WinUI3 apps.
bool GrantAppContainerReadExecuteAcl(const std::wstring& filePath);

// Broadcasts WM_SETTINGCHANGE / WM_FONTCHANGE and triggers top-level windows to repaint immediately.
void BroadcastSystemFontRefresh();

// Appends a timestamped diagnostic message to %ProgramData%\Saeot\logs\saeot.log.
void LogMessage(const wchar_t* component, const wchar_t* fmt, ...);

} // namespace saeot
