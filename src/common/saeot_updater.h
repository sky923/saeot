#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include "saeot_shared.h"
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace saeot {

struct SaeotSemVer {
    int          major        = 0;
    int          minor        = 0;
    int          patch        = 0;
    bool         valid        = false;
    bool         isPreRelease = false;
    std::wstring preRelease; // Dot-separated prerelease identifiers (e.g. "beta.1", "experimental")
};

struct UpdateCheckResult {
    bool               ok                 = false;
    bool               updateAvailable    = false;
    bool               isChannelSwitch    = false; // True when on Release channel switching from a higher Beta build back to latest Release
    SaeotUpdateChannel channel            = kUpdateChannelRelease;
    bool               latestIsPreRelease = false;
    std::wstring       currentVersion;
    std::wstring       latestTag;
    std::wstring       latestVersion;
    std::wstring       publishedAt;
    std::wstring       releaseUrl;
    std::wstring       setupAssetName;
    std::wstring       setupDownloadUrl;
    uint64_t           setupSizeBytes     = 0;
    std::wstring       sha256SumsUrl;
    std::wstring       errorMessage;
};

struct HookedProcessEntry {
    DWORD        pid            = 0;
    uint64_t     createTime100ns = 0; // FILETIME::QuadPart to prevent PID-reuse false positives
    std::wstring procName;
    std::wstring imagePath;
    std::wstring arch;                // L"x64", L"x86", L"arm64"
    std::wstring windowTitle;         // Visible top-level window title if any
};

struct PendingUpgradeReport {
    bool                            valid = false;
    std::wstring                    fromVersion;
    std::wstring                    toVersion;
    uint64_t                        upgradeStartTime100ns = 0;
    std::vector<HookedProcessEntry> preUpgradeHooked;
};

using DownloadProgressCallback = std::function<void(uint64_t downloadedBytes, uint64_t totalBytes)>;

// Architecture tag matching GitHub Release installer filenames ("x64", "arm64", "x86").
const wchar_t* GetUpdaterArchTagW() noexcept;

// Parses "v1.4.19-experimental", "1.4.19", etc. into numeric (major, minor, patch) + prerelease flag.
SaeotSemVer ParseSemVer(const std::wstring& verStr) noexcept;

// Returns <0 if a < b, 0 if equal, >0 if a > b.
// For identical (major, minor, patch), stable release > prerelease.
int CompareSemVer(const SaeotSemVer& a, const SaeotSemVer& b) noexcept;

// Pure helper: extracts release tag from a GitHub release URL or redirect Location
// (e.g. "https://github.com/sky923/saeot/releases/tag/v2.0.1" -> "v2.0.1").
std::wstring ExtractReleaseTagFromUrl(const std::wstring& url);

// Pure helper: finds the installer asset filename matching "-win11-<arch>-setup.exe" in SHA256SUMS.txt.
std::wstring FindSetupAssetInSha256Sums(const std::string& shaSumsText, const std::wstring& archTag);

// Pure offline parser for GitHub `/repos/sky923/saeot/releases` JSON array.
// Channel filtering & comparison rules:
//  - kUpdateChannelRelease: ONLY non-draft, stable (non-prerelease) releases are candidates.
//      * If `currentVersion` is a stable release, `updateAvailable = (latest > current)`.
//      * If `currentVersion` is a Beta/pre-release build (`isPreRelease` or `currentIsPreReleaseOverride`),
//        ALWAYS sets `updateAvailable = true` whenever any stable release exists — even if the latest
//        stable Release has a lower numeric version than the installed Beta (sets `isChannelSwitch = true`),
//        so Beta users switching to the Release channel can always install the latest stable Release.
//  - kUpdateChannelBeta:    ALL non-draft releases (both Release & Beta combined), picking the single
//        highest SemVer across both channels; sets `updateAvailable = (latest > current)`.
bool ParseGitHubReleasesJson(
    const std::string& jsonUtf8,
    const std::wstring& currentVersion,
    const std::wstring& archTag,
    UpdateCheckResult& outResult,
    SaeotUpdateChannel channel = kUpdateChannelRelease,
    bool currentIsPreReleaseOverride = false);

// Pure offline parser for GitHub's zero-rate-limit Atom feed (`https://github.com/sky923/saeot/releases.atom`)
// combined with an optional authoritative stable tag hint from `https://github.com/sky923/saeot/releases/latest`.
bool ParseGitHubReleasesAtomXml(
    const std::string& atomXmlUtf8,
    const std::wstring& latestStableTagHint,
    const std::wstring& currentVersion,
    const std::wstring& archTag,
    UpdateCheckResult& outResult,
    SaeotUpdateChannel channel = kUpdateChannelRelease,
    bool currentIsPreReleaseOverride = false);

// Queries GitHub Releases over HTTPS (WinHTTP, system proxy aware) for a newer saeot release
// on the specified update channel and persists the result to the local per-channel cache.
UpdateCheckResult CheckForLatestRelease(
    SaeotUpdateChannel channel = kUpdateChannelRelease,
    DWORD timeoutMs = 10000);

// Local per-channel update check cache (%LOCALAPPDATA%\saeot\update_cache.ini) so CLI invocations
// and Settings Panel open smoothly while still showing exact available updates per channel.
bool LoadCachedUpdateCheck(
    SaeotUpdateChannel channel,
    uint64_t maxAgeSeconds,
    UpdateCheckResult& outResult);
void SaveCachedUpdateCheck(const UpdateCheckResult& result);
void ClearCachedUpdateCheck();

// Returns a fresh cached result if available; otherwise performs a fast timeout-bounded live check
// on `channel` and caches the result.
UpdateCheckResult CheckForUpdateCachedOrQuick(
    SaeotUpdateChannel channel,
    uint64_t maxAgeSeconds = 900,
    DWORD quickTimeoutMs = 3000);

// Pure helper: extracts lowercase 64-hex SHA-256 digest for `assetFileName` from SHA256SUMS.txt text.
std::wstring ExtractSha256ForAsset(const std::string& shaSumsText, const std::wstring& assetFileName);

// Computes lowercase 64-hex SHA-256 digest of a local file using Windows BCrypt (zero external deps).
bool ComputeFileSha256Hex(const std::wstring& filePath, std::wstring& outHex);

// Downloads `info.setupDownloadUrl` to `%TEMP%\saeot-upgrade\<assetName>` and verifies SHA-256
// against `info.sha256SumsUrl` when present.
bool DownloadAndVerifyUpgradeInstaller(
    const UpdateCheckResult& info,
    std::wstring& outLocalInstallerPath,
    std::wstring& outError,
    const DownloadProgressCallback& onProgress = nullptr);

// Enumerates all running non-saeot processes currently hosting saeot_hook64/32/arm64.dll (including .old.*).
std::vector<HookedProcessEntry> EnumerateHookedProcesses();

// Filters a pre-upgrade snapshot down to processes still alive with the exact same PID + creation time,
// and refreshes their current top-level window titles.
std::vector<HookedProcessEntry> FilterStillRunningHookedProcesses(
    const std::vector<HookedProcessEntry>& preSnapshot);

// Persists/consumes a one-shot post-upgrade report so the newly started saeot_tray.exe can display
// the exact list of running processes that still hold the old hook DLL and need a restart.
std::wstring GetPendingUpgradeReportPath();
bool SavePendingUpgradeReport(const PendingUpgradeReport& report);
bool LoadAndConsumePendingUpgradeReport(PendingUpgradeReport& outReport);

// Launches the downloaded setup installer elevated via UAC (`runas`).
// If `waitForExit` is true (used by saeot_cli upgrade), waits until setup finishes and sets `outExitCode`.
bool LaunchUpgradeInstallerElevated(
    const std::wstring& installerPath,
    const std::wstring& installDir,
    bool cliMode,
    bool waitForExit,
    DWORD* outExitCode,
    std::wstring& outError);

// Shared state-machine policy for the Update Check & One-Click Upgrade dialog so button visibility
// (hiding "Upgrade Now" whenever no downloadable update is available) and duplicate-request guards
// ("Upgrade Now" & "Check Again" single-flight + cooldown) are single-source-of-truth and unit-tested.
enum class UpdateDialogPhase : uint32_t {
    Idle = 0,
    Checking,
    UpToDate,
    Available,
    Error,
    Downloading,
    Launching
};

inline constexpr uint64_t kUpdateRecheckCooldownMs = 3000ULL;
inline constexpr uint64_t kUpdateUpgradeCooldownMs = 2000ULL;
inline constexpr uint64_t kUpdateLaunchGraceMs     = 10000ULL;

struct UpdateDialogPolicyInput {
    UpdateDialogPhase phase                 = UpdateDialogPhase::Idle;
    bool              workerRunning         = false;
    bool              closing               = false;
    bool              resultOk              = false;
    bool              updateAvailable       = false;
    bool              hasSetupDownloadUrl   = false;
    bool              hasReleaseUrl         = false;
    bool              externalUpgradeActive = false;
    uint64_t          nowTickMs             = 0;
    uint64_t          lastCheckDoneTickMs   = 0;
    uint64_t          lastUpgradeFailTickMs = 0;
};

struct UpdateDialogPolicy {
    bool busy                  = false;
    bool recheckCooldownActive = false;
    bool upgradeCooldownActive = false;
    bool showUpgradeBtn        = false;
    bool enableUpgradeBtn      = false;
    bool enableRecheckBtn      = false;
    bool enableReleaseBtn      = false;
    bool enableCloseBtn        = true;
    bool showProgress          = false;
    bool canStartInitialCheck  = false;
    bool canStartRecheck       = false;
    bool canStartUpgrade       = false;
    bool needCooldownTimer     = false;
};

inline UpdateDialogPolicy EvaluateUpdateDialogPolicy(const UpdateDialogPolicyInput& in) noexcept {
    UpdateDialogPolicy p{};
    p.busy = in.workerRunning ||
             in.phase == UpdateDialogPhase::Checking ||
             in.phase == UpdateDialogPhase::Downloading ||
             in.phase == UpdateDialogPhase::Launching;
    p.recheckCooldownActive =
        (in.lastCheckDoneTickMs != 0 && in.nowTickMs >= in.lastCheckDoneTickMs &&
         (in.nowTickMs - in.lastCheckDoneTickMs) < kUpdateRecheckCooldownMs);
    p.upgradeCooldownActive =
        (in.lastUpgradeFailTickMs != 0 && in.nowTickMs >= in.lastUpgradeFailTickMs &&
         (in.nowTickMs - in.lastUpgradeFailTickMs) < kUpdateUpgradeCooldownMs);

    const bool hasDownloadableUpdate =
        in.resultOk && in.updateAvailable && in.hasSetupDownloadUrl;

    // Never show "Upgrade Now" while checking, on latest version, on error, or without a downloadable installer.
    p.showUpgradeBtn =
        hasDownloadableUpdate &&
        (in.phase == UpdateDialogPhase::Available ||
         in.phase == UpdateDialogPhase::Downloading ||
         in.phase == UpdateDialogPhase::Launching);

    p.canStartInitialCheck = !in.closing && !p.busy;
    p.canStartRecheck      = !in.closing && !p.busy && !p.recheckCooldownActive;
    p.canStartUpgrade      = !in.closing && !p.busy &&
                             in.phase == UpdateDialogPhase::Available &&
                             hasDownloadableUpdate &&
                             !p.upgradeCooldownActive &&
                             !in.externalUpgradeActive;

    p.enableUpgradeBtn = p.showUpgradeBtn && p.canStartUpgrade;
    p.enableRecheckBtn = p.canStartRecheck;
    p.enableReleaseBtn = !p.busy && in.hasReleaseUrl;
    p.enableCloseBtn   = (in.phase != UpdateDialogPhase::Downloading);
    p.showProgress     = (in.phase == UpdateDialogPhase::Downloading ||
                          in.phase == UpdateDialogPhase::Launching);
    p.needCooldownTimer = !in.closing && !p.busy &&
                          (p.recheckCooldownActive ||
                           (p.showUpgradeBtn && in.phase == UpdateDialogPhase::Available &&
                            (p.upgradeCooldownActive || in.externalUpgradeActive)));
    return p;
}

} // namespace saeot
