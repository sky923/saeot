#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include "../common/saeot_updater.h"
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace saeot::setup {

inline constexpr WORD kPayloadResourceId = 101;

struct PayloadFile {
    std::wstring         relPath;
    std::vector<uint8_t> data;
};

enum class UninstallUserDataPolicy : uint8_t {
    Ask    = 0, // Interactive GUI/CLI prompts user whether to delete settings & logs
    Delete = 1, // Immediately delete user settings & logs (saeot.ini, font_sub.ini, logs) and skip prompt
    Keep   = 2, // Immediately keep user settings (saeot.ini, font_sub.ini) and skip prompt
};

struct SetupOptions {
    bool                    silent            = false;
    bool                    uninstall         = false;
    bool                    noStart           = false;
    bool                    testVerifyPayload = false;
    bool                    upgradeUi         = false;
    bool                    upgradeCli        = false;
    UninstallUserDataPolicy userDataPolicy    = UninstallUserDataPolicy::Ask;
    std::wstring            installDir;
    std::wstring            stageDir;      // Pre-extracted staging directory passed from saeot_setup.exe bootstrapper
    std::wstring            setupExePath;  // Path to the original elevated saeot_setup.exe to copy into installDir
};

struct UninstallCleanupReport {
    bool deletedUserSettings = true;
    bool anyFileLocked       = false;
    bool rebootRecommended   = false;
};

enum class PostInstallRestartChoice : uint8_t {
    Later           = 0, // Default choice (ContentDialogButton::Close)
    RestartExplorer = 1, // ContentDialogButton::Secondary
    RestartSystem   = 2, // ContentDialogButton::Primary
};

struct InstallOutcomeInfo {
    bool                            isUpgrade = false;
    std::wstring                    fromVersion;
    std::wstring                    toVersion;
    std::vector<HookedProcessEntry> preUpgradeHooked;
};

// Returns true when an uninstall invocation should bypass the interactive confirmation prompt
// (silent mode OR explicit /DELETE-SETTINGS / /KEEP-SETTINGS CLI flag).
inline bool ShouldSkipUninstallConfirmPrompt(const SetupOptions& opts) noexcept {
    return opts.silent || opts.userDataPolicy != UninstallUserDataPolicy::Ask;
}

// Resolves whether user settings & logs (saeot.ini, font_sub.ini, logs) should be deleted.
// Silent uninstall defaults to full zero-leftover deletion unless /KEEP-SETTINGS was passed.
inline bool ResolveDeleteUserSettingsOnUninstall(const SetupOptions& opts) noexcept {
    if (opts.userDataPolicy == UninstallUserDataPolicy::Keep)   return false;
    if (opts.userDataPolicy == UninstallUserDataPolicy::Delete) return true;
    return true;
}

using SetupProgressCallback = std::function<void(int pct, const std::wstring& message)>;

// Shared helpers
const wchar_t* GetArchTagW() noexcept;
bool CreateDirectoriesRecursive(const std::wstring& dirPath);
bool IsSafeRelativePath(const std::wstring& rel);
bool RunHiddenProcess(const std::wstring& cmdLine, DWORD timeoutMs = 20000, DWORD* outExit = nullptr);
bool WriteFileHotSwapSafe(const std::wstring& dstPath, const uint8_t* data, size_t size);
bool CopyFileHotSwapSafe(const std::wstring& srcPath, const std::wstring& dstPath);
bool CopyDirectoryRecursive(const std::wstring& srcDir, const std::wstring& dstDir, std::wstring& outErr);
void DeleteDirectoryRecursiveBestEffort(const std::wstring& dirPath);

// Cleans saeot caches, temp upgrade directory, and (when deleteUserSettings=true) entire data directories.
// When deleteUserSettings=false, preserves ONLY saeot.ini and font_sub.ini while removing all caches, logs,
// symbol font mirrors, and runtime state files (and removes now-empty data directories cleanly).
void CleanupSaeotUserDataDirectories(
    const std::wstring& progDataDir,
    const std::wstring& localDataDir,
    const std::wstring& tempUpgradeDir,
    bool deleteUserSettings,
    bool* outAnyLocked = nullptr);

// Spawns a detached cmd.exe self-cleanup worker running with CWD=%TEMP% right before saeot_setup.exe exits,
// removing saeot_setup.exe (only if inside installDir) and empty installDir without handle lock races.
void SchedulePostExitUninstallCleanup(const std::wstring& selfExePath, const std::wstring& installDir);

// Parses setup CLI arguments (supporting both direct saeot_setup.exe and forwarded --setup-wizard flags).
SetupOptions ParseSetupCommandLine(int argc, wchar_t** argv);

// Loads & validates embedded LZMS RCDATA #101 ("SAEZ" -> "SAEO") from `hModule` (nullptr = current EXE).
bool LoadEmbeddedPayload(HMODULE hModule, bool korean, std::vector<PayloadFile>& outFiles, std::wstring& outError);

// Loads & validates embedded LZMS RCDATA #101 directly from an external setup executable path as a datafile.
bool LoadEmbeddedPayloadFromExePath(const std::wstring& exePath, bool korean, std::vector<PayloadFile>& outFiles, std::wstring& outError);

// Returns true for hook/helper/service binaries that must NEVER be dropped into %TEMP% for WinUI 3 wizard staging.
bool IsSetupTempExcludedBinary(const std::wstring& relPath) noexcept;

// Returns true for files in installDir that should be skipped when staging the WinUI 3 uninstall UI
// (hook/helper/service binaries, saeot_setup.exe itself, and transient *.old.* / *.bak.* hot-swap files).
bool IsSetupUninstallTempExcludedFile(const std::wstring& relPath) noexcept;

// Returns true if a running process command line belongs to an active WinUI 3 Setup/Uninstall wizard
// (`saeot_tray.exe --setup-wizard ...`), which MUST NEVER be terminated by daemon stop/uninstall routines!
bool IsSetupWizardCommandLine(const std::wstring& cmdLine) noexcept;

// Returns install priority tier: 0 = core paired UI/XBF/service/primary hook, 1 = runtime/lang/docs, 2 = optional WoW64 helper.
int InstallFilePriority(const std::wstring& relPath) noexcept;

// Returns true on 64-bit builds for optional 32-bit WoW64 companions (saeot_helper32.exe / saeot_hook32.dll).
bool IsOptionalWow64CompanionFile(const std::wstring& relPath) noexcept;

// Extracts embedded LZMS RCDATA #101 payload directly into `stageDir`.
bool ExtractEmbeddedPayloadToDir(HMODULE hModule, const std::wstring& stageDir, bool korean, std::wstring& outError);

// Extracts ONLY WinUI 3 UI runtime files needed by saeot_tray.exe --setup-wizard into `stageDir`
// (never drops saeot_helper32.exe, saeot_hook*.dll, saeot_svc.exe, or saeot_cli.exe into %TEMP%).
bool ExtractWinUiRuntimePayloadToDir(HMODULE hModule, const std::wstring& stageDir, bool korean, std::wstring& outError);

// Copies ONLY WinUI 3 UI runtime files from an existing installation into `stageDir` for uninstall wizard UI.
bool CopyWinUiRuntimeForUninstallToDir(const std::wstring& srcDir, const std::wstring& stageDir, std::wstring& outErr);

// Stops existing saeot processes cleanly WITHOUT ever killing the current process (GetCurrentProcessId()).
void StopExistingSaeotProcessesExceptSelf();

// Registry / PATH / Start Menu registration & cleanup
void UpdateMachinePath(const std::wstring& dir, bool add);
std::wstring GetStartMenuShortcutPath();
void CreateStartMenuShortcut(const std::wstring& installDir);
void RegisterSystemInstallMetadata(const std::wstring& installDir, uint64_t totalBytes);
void RemoveSystemInstallMetadata(const std::wstring& installDir);

// Full System Install (from pre-extracted stageDir when provided, or directly from current EXE's RCDATA #101).
bool PerformSystemInstall(
    const SetupOptions& opts,
    bool korean,
    const SetupProgressCallback& onProgress,
    std::wstring& outErr,
    InstallOutcomeInfo* outInfo = nullptr);

// Enables SE_SHUTDOWN_NAME and initiates a planned Windows system restart cleanly.
bool InitiateSystemRestart();

// Gracefully restarts explorer.exe at the user's non-elevated Medium-IL token while flushing Shell icon cache.
bool RestartExplorerShellGracefully();

// Full System Uninstall (in-process engine stop, task/registry/PATH/shortcut/cache/data & installDir cleanup).
bool PerformSystemUninstall(
    const SetupOptions& opts,
    bool korean,
    const SetupProgressCallback& onProgress,
    std::wstring& outErr,
    UninstallCleanupReport* outReport = nullptr);

// Modern Windows 11 folder picker (IFileOpenDialog, FOS_PICKFOLDERS).
std::wstring BrowseForFolder(HWND owner, const std::wstring& initialDir);

} // namespace saeot::setup
