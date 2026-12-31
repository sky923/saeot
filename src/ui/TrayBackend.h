#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

#include "../common/saeot_shared.h"
#include "../common/saeot_config.h"
#include "../common/saeot_font_sub.h"
#include "../common/saeot_mac_input.h"
#include "../common/saeot_system_icons.h"
#include "../common/saeot_safety.h"
#include "../common/saeot_i18n.h"
#include "../common/saeot_diag.h"
#include "../common/saeot_updater.h"
#include "../common/saeot_task_broker.h"
#include "../engine/macos_freetype_engine.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>

namespace saeot::ui {

enum class UiNavPage : int {
    Rendering = 0,
    FontSubstitution = 1,
    MacInput = 2,
    SystemSettings = 3,
    EbdtMirrors = 4,
    Diagnostics = 5,
    Updates = 6,
    General = 7
};

enum TrayVisualState {
    kVisualStopped  = 0,
    kVisualInactive = 1,
    kVisualActive   = 2
};

enum class RevertNotifyMode {
    kPause,
    kEmergency,
    kStopAll
};

struct TrayUiCallbacks {
    std::function<void(UiNavPage page)>                      onOpenPage;
    std::function<void()>                                    onStateChanged;
    std::function<void(bool isDark)>                         onThemeChanged;
    std::function<void()>                                    onLanguageChanged;
    std::function<void(const PendingUpgradeReport& report)>  onShowPostUpgradeReport;
    std::function<void()>                                    onRequestAppExit;
};

struct TrayBackendState {
    HINSTANCE         hInst = nullptr;
    HWND              hwndTray = nullptr;
    HWND              hwndMainWindow = nullptr;
    NOTIFYICONDATAW   nid{};
    bool              trayIconAdded = false;

    HICON             iconActive        = nullptr;
    HICON             iconInactive      = nullptr;
    HICON             iconStopped       = nullptr;
    HICON             iconActiveError   = nullptr;
    HICON             iconInactiveError = nullptr;
    HICON             iconStoppedError  = nullptr;
    HICON             appIconSmall      = nullptr;
    HICON             appIconBig        = nullptr;
    HICON             balloonIconInfo   = nullptr;
    HICON             balloonIconWarn   = nullptr;
    bool              trayIconDarkMode = true;
    int               trayIconSizePx   = 16;

    SharedControlHandle      shared;
    SaeotConfig              editingCfg{};
    std::vector<std::wstring> userExclusions;
    std::vector<UserExclusionEntry> userExclusionEntries;
    uint64_t                 exclusionsRevision = 0;
    SaeotGeneralSettings     generalSettings{};
    FontSubstitutionSettings fontSubSettings{};
    uint64_t                 fontSubRevision = 0;
    MacInputSettings         macInputSettings{};
    uint64_t                 macInputRevision = 0;
    SystemIconSettings       systemIconSettings{};
    uint64_t                 systemIconRevision = 0;
    std::vector<i18n::LanguageDescriptor> langList;

    MacOSFreeTypeEngine previewEngine;
    uint64_t            previewFaceKey = 0;

    LONG              lastObservedGen  = -1;
    TrayVisualState   lastVisualState  = kVisualStopped;
    LONG              lastHookedProcs  = -1;
    LONG              lastEbdtCached   = -1;
    LONG64            lastEbdtHits     = -1;

    EbdtMirrorSummary ebdtSummary{};
    bool              ebdtSummaryLoaded = false;

    HMODULE           hSelfHookDll  = nullptr;
    bool              selfHookReady = false;

    LONG              lastObservedDiagEpoch  = 0;
    uint64_t          lastObservedDiagLogSig = 0;
    size_t            diagFailureCount       = 0;
    std::wstring      lastDiagProc;
    std::wstring      lastDiagEvent;
    std::vector<DiagFailureRecord> recentDiagFailures;
    bool              diagStatusLoaded       = false;
    bool              hasUnreadDiagAlert     = false;
    std::wstring      lastDiagTopWatermark;
    std::unordered_set<std::wstring> notifiedDiagKeys;

    std::mutex        updateMutex;
    UpdateCheckResult cachedUpdate{};
    bool              hasCachedUpdate           = false;
    bool              bgUpdateChecked           = false;
    bool              updateCheckInFlight       = false;
    bool              pendingForceUpdateCheck   = false;
    bool              pendingForceUpdateBalloon = false;
    ULONGLONG         lastUpdateCheckTick       = 0;
    uint32_t          updateCheckSeq            = 0;
    PendingUpgradeReport pendingUpgradeReport{};

    std::atomic<bool> upgradeOpInFlight{ false };
    ULONGLONG         upgradeLaunchedTick = 0;

    std::atomic<bool> toggleOpInFlight{ false };
    std::atomic<int>  toggleTargetState{ 0 }; // 0 = idle, +1 = enabling, -1 = disabling

    bool              uiActionBusy     = false;
    bool              shuttingDownTray = false;
    bool              osSessionEnding  = false;
    int               lastSymbolSyncState = -1; // -1=unknown, 0=inactive, 1=active
    int               lastActionId     = 0;
    ULONGLONG         lastActionTick   = 0;
    ULONGLONG         lastDisplayChangeTick = 0;

    bool              uiDarkMode       = false;
    bool              trayMenuDarkMode = false;

    // Clipboard NFD detection & one-click/auto NFC normalization state
    bool              clipboardListenerAdded       = false;
    DWORD             lastSelfClipboardSeq         = 0;
    bool              clipboardHasNfd              = false;
    size_t            clipboardNfdComposedCount    = 0;
    std::wstring      clipboardNfdPreview;
    uint64_t          lastNotifiedClipboardNfdHash = 0;
    bool              lastBalloonIsNfdClipboard    = false;

    TrayUiCallbacks   callbacks{};
};

TrayBackendState& Backend() noexcept;

// Lifecycle
bool InitializeTrayBackend(HINSTANCE hInst, bool forceStartService, const TrayUiCallbacks& callbacks, bool standaloneMode = false);
void ShutdownTrayBackend();
void SetMainWindowHwnd(HWND hwnd) noexcept;
void CheckAndDispatchPendingUpgradeReport();

// Brand icon & notifications
std::wstring EnsureCachedBrandIconFile();
bool LoadEmbeddedAppIconPremulBGRA(int& outWidth, int& outHeight, std::vector<uint8_t>& outPremulBgra, int targetSizePx = 0);
void RebuildTrayStatusIconsIfNeeded(bool force = false);
void RegisterProductNotificationIdentity(bool setProcessAumid);
void ShowTrayBalloon(const std::wstring& title, const std::wstring& msg, DWORD flags = NIIF_INFO);
void UpdateTrayIconAndTitle();

// Theme helpers
bool QuerySystemAppsDarkMode() noexcept;
bool QuerySystemTaskbarDarkMode() noexcept;
bool ResolveEffectiveUiDarkMode(const std::wstring& uiTheme) noexcept;
bool SyncUiThemeState(bool forceNotify);
void ApplyUxThemeProcessAppMode(bool isDark) noexcept;
void ApplyTitlebarDarkMode(HWND hwnd, bool isDark) noexcept;

// Visual state & service control
bool IsServiceRunning();
bool IsServiceElevated();
bool IsToggleOpInFlight() noexcept;
int  GetToggleTargetState() noexcept; // 0=idle, +1=enabling, -1=disabling
TrayVisualState QueryVisualState();
bool IsTrayUpgradeRecentlyLaunched() noexcept;
void LaunchBackgroundServiceIfNeeded();
void StopBackgroundServiceCleanly();

// Combo <-> Enum mapping
int PresetToComboIndex(uint32_t preset) noexcept;
SaeotPreset ComboIndexToPreset(int idx) noexcept;
int PixelModeToComboIndex(uint32_t renderMode) noexcept;
uint32_t ComboIndexToPixelMode(int idx) noexcept;
int SubpixelPhasesToComboIndex(uint32_t phases) noexcept;
uint32_t ComboIndexToSubpixelPhases(int idx) noexcept;
int ThemeKeyToComboIndex(const std::wstring& key) noexcept;
std::wstring ComboIndexToThemeKey(int idx);

// Actions (all serialized with ScopedNamedMutex(kMutexControlName) & anti-bounce)
void PersistCurrentSettings();
void SyncSelfTrayHook(bool wantEnabled);
void ShutdownSelfTrayHook();

bool ActionToggleActive();
bool ActionApplySettings();
bool ActionResetDefaults();
bool ActionEmergencyRevert();
void ActionStopAllAndExit();
bool ActionRefreshEbdtMirrors(bool forceRebuild, bool showBalloon);
bool ActionClearDiagLogs();
bool ActionSaveFontSubstitution(
    const FontSubstitutionSettings& settings,
    LegacySystemFontSyncResult* outSyncResult = nullptr);
void ReloadFontSubstitutionFromDisk(bool notifyUi = false);

bool ActionSaveUserExclusions(const std::vector<UserExclusionEntry>& entries);
void ReloadUserExclusionsFromDisk(bool notifyUi = false);

bool ActionSaveMacInput(const MacInputSettings& settings, bool showBalloon = true);
bool ActionSaveMacInputExclusions(const std::vector<MacExcludedAppEntry>& charsEntries,
                                  const std::vector<MacExcludedAppEntry>& subwordEntries);
bool ActionToggleMacInputSpecialChars();
bool ActionToggleMacInputSubword();
void ReloadMacInputFromDisk(bool notifyUi = false);

ShellIconApplyResult ActionSaveSystemIcons(const SystemIconSettings& settings, bool restartExplorer = false, bool showBalloon = true);
ShellIconApplyResult ActionResetSystemIcons(bool restartExplorer = false, bool showBalloon = true);
void ReloadSystemIconsFromDisk(bool notifyUi = false);

void ActionChangeLanguage(const std::wstring& langCode);
void ActionChangeUiTheme(const std::wstring& themeKey);
void ActionChangeChromiumBoost(SaeotChromiumBoostMode mode);
void ActionChangeAutoGdiScaling(bool enabled);
void ActionChangeNfdRenderMode(SaeotNfdRenderMode mode);
void ActionChangeNfdIndicatorConfig(const SaeotNfdIndicatorConfig& cfg, bool broadcastRefresh = true);
void ActionChangeClipboardNfdMode(SaeotClipboardNfdMode mode);
bool ActionNormalizeClipboardNfdNow(bool showFeedbackBalloon = true);
void ActionChangeApplyToTray(bool enabled);
void ActionChangeTraceLog(bool enabled);
void ActionChangeErrorNotifications(bool enabled);
void ActionChangeDiagPaneLayout(float detailRatio, bool sideBySide);
void ActionChangeUpdateChannel(SaeotUpdateChannel channel, bool triggerAsyncCheck = true);

struct DiagQuickExcludeResult {
    bool         ok                  = false;
    bool         addedRendering      = false;
    bool         addedMacInput       = false;
    bool         alreadyExcludedBoth = false;
    std::wstring normProcessName;
};

bool IsProcessExcludedFromBothLists(const std::wstring& rawProcName);
DiagQuickExcludeResult ActionQuickExcludeProcessFromDiag(
    const std::wstring& rawProcName,
    const std::wstring& diagEventName);

// Generic disk cache inspector for Diagnostics sub-tabs (Unhinted, Symbol Fonts, Icons & Other)
enum class SaeotCacheKind : uint32_t {
    EbdtMirror    = 0,
    UnhintMirror  = 1,
    SymbolFonts   = 2,
    IconsAndOther = 3,
};

struct SaeotCacheFileEntry {
    std::wstring name;
    std::wstring category;
    std::wstring fullPath;
    uint64_t     sizeBytes = 0;
    std::wstring modifiedTime;
    bool         isUserScope = false;
};

struct SaeotCacheSummary {
    SaeotCacheKind kind = SaeotCacheKind::UnhintMirror;
    std::wstring   primaryDir;
    std::wstring   secondaryDir;
    size_t         fileCount  = 0;
    uint64_t       totalBytes = 0;
    std::vector<SaeotCacheFileEntry> entries;
};

// Editable live preview attributes
struct LivePreviewOptions {
    std::wstring text;
    std::wstring fontFamily;      // empty = default preview font (Malgun Gothic / Segoe UI)
    float        fontSizePt = 14.0f;
    bool         bold          = false;
    bool         italic        = false;
    bool         underline     = false;
    bool         strikethrough = false;
};

std::wstring GetDefaultLivePreviewText();

// Data queries & utilities
void RefreshEbdtMirrorStatus(bool ensureCached, bool forceRebuild = false);
SaeotCacheSummary InspectSaeotCache(SaeotCacheKind kind);
void OpenSaeotCacheDirectoryInExplorer(SaeotCacheKind kind);
size_t ActionClearSaeotCache(SaeotCacheKind kind);
bool RefreshDiagFailureStatus(bool notifyBalloonIfNew);
void AcknowledgeDiagAlert();
std::wstring ResolveActiveErrorLogPath();
void OpenErrorLogFileInExplorer();
void OpenDiagLogsDirectoryInExplorer();
void OpenEbdtCacheDirectoryInExplorer();
bool CopyWideTextToClipboard(HWND owner, const std::wstring& text);
void TriggerAsyncUpdateCheck(bool notifyBalloon, bool forceCheck);

// Live FreeType preview renderers (opaque premultiplied BGRA, alpha=255 for WinUI 3 WriteableBitmap)
void RenderSplitPreviewBGRA(int panelW, int panelH, float dpiScale, std::vector<uint8_t>& outBgra);
void RenderSplitPreviewBGRA(
    int panelW,
    int panelH,
    float dpiScale,
    const LivePreviewOptions& opts,
    std::vector<uint8_t>& outBgra);
void RenderNfdIndicatorPreviewBGRA(
    int panelW,
    int panelH,
    float dpiScale,
    const std::wstring& nfdSampleText,
    std::vector<uint8_t>& outBgra);

// Helper for WinUI 3 main window title
std::wstring BuildMainWindowTitle();

} // namespace saeot::ui
