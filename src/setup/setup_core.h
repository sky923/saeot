#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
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

struct SetupOptions {
    bool         silent            = false;
    bool         uninstall         = false;
    bool         noStart           = false;
    bool         testVerifyPayload = false;
    bool         upgradeUi         = false;
    bool         upgradeCli        = false;
    std::wstring installDir;
    std::wstring stageDir;      // Pre-extracted staging directory passed from saeot_setup.exe bootstrapper
    std::wstring setupExePath;  // Path to the original elevated saeot_setup.exe to copy into installDir
};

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

// Parses setup CLI arguments (supporting both direct saeot_setup.exe and forwarded --setup-wizard flags).
SetupOptions ParseSetupCommandLine(int argc, wchar_t** argv);

// Loads & validates embedded LZMS RCDATA #101 ("SAEZ" -> "SAEO") from `hModule` (nullptr = current EXE).
bool LoadEmbeddedPayload(HMODULE hModule, bool korean, std::vector<PayloadFile>& outFiles, std::wstring& outError);

// Extracts embedded LZMS RCDATA #101 payload directly into `stageDir`.
bool ExtractEmbeddedPayloadToDir(HMODULE hModule, const std::wstring& stageDir, bool korean, std::wstring& outError);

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
    std::wstring& outErr);

// Full System Uninstall (runs saeot_cli uninstall, removes metadata/PATH/shortcuts, removes installDir).
bool PerformSystemUninstall(
    const SetupOptions& opts,
    bool korean,
    const SetupProgressCallback& onProgress,
    std::wstring& outErr);

// Modern Windows 11 folder picker (IFileOpenDialog, FOS_PICKFOLDERS).
std::wstring BrowseForFolder(HWND owner, const std::wstring& initialDir);

} // namespace saeot::setup
