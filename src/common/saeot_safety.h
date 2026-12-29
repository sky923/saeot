#pragma once

#include "saeot_shared.h"
#include <windows.h>
#include <string>
#include <vector>

namespace saeot {

struct FontSubstitutionSettings;

// Well-known session-scoped named mutexes shared cleanly across elevated (saeot_svc/saeot_setup/admin CLI)
// and standard-user (saeot_tray/user CLI) processes in strict lock order (Control -> Subsystem -> Broadcast).
inline constexpr const wchar_t* kMutexControlName       = L"Local\\SaeotControlMutex";
inline constexpr const wchar_t* kMutexConfigIniName     = L"Local\\SaeotConfigIniMutex";
inline constexpr const wchar_t* kMutexRegistryGuardName = L"Local\\SaeotRegistryGuardMutex";
inline constexpr const wchar_t* kMutexEbdtCacheName     = L"Local\\SaeotEbdtCacheMutex";
inline constexpr const wchar_t* kMutexUpdateCacheName   = L"Local\\SaeotUpdateCacheMutex";
inline constexpr const wchar_t* kMutexUpgradeReportName = L"Local\\SaeotUpgradeReportMutex";
inline constexpr const wchar_t* kMutexUpgradeOpName     = L"Local\\SaeotUpgradeOpMutex";
inline constexpr const wchar_t* kMutexToggleOpName      = L"Local\\SaeotToggleOpMutex";
inline constexpr const wchar_t* kMutexSetupInstanceName = L"Local\\SaeotSetupSingleInstance";
inline constexpr const wchar_t* kMutexBroadcastName     = L"Local\\SaeotBroadcastMutex";
inline constexpr const wchar_t* kMutexSvcInstanceName   = L"Local\\SaeotServiceSingleInstance";
inline constexpr const wchar_t* kMutexTrayInstanceName  = L"Local\\SaeotTraySingleInstance";
inline constexpr const wchar_t* kEventConfigSyncName    = L"Local\\SaeotConfigSyncEvent";

// Creates or opens a named mutex with a Medium-IL compatible SDDL so elevated and non-elevated
// processes in the same user session can synchronize safely without ACCESS_DENIED.
HANDLE CreateMediumIlMutex(const wchar_t* name, BOOL initialOwner, bool* outAlreadyExisted = nullptr);

// Creates or opens a named auto-reset event with a Medium-IL compatible SDDL so non-elevated tray/CLI
// can immediately wake elevated saeot_svc to sync HKLM legacy font substitutes without UAC.
HANDLE CreateMediumIlEvent(const wchar_t* name, BOOL manualReset, BOOL initialState);
void   SignalConfigSyncEvent() noexcept;

// Returns true if a named mutex currently exists (even if owned by an elevated process).
bool IsNamedMutexPresent(const wchar_t* name);

// Returns true if another process/thread currently owns the named mutex (non-blocking probe).
bool IsNamedMutexLockedByOther(const wchar_t* name);

// Returns true if an upgrade download/launch or saeot_setup.exe instance is currently active.
bool IsSaeotUpgradeOrSetupActive();

// Returns true if a saeot ON/OFF state transition is currently executing in any process (UI/Tray/CLI).
bool IsSaeotToggleOpActive();

// RAII cross-process named mutex guard with WAIT_ABANDONED recovery and bounded timeout.
class ScopedNamedMutex {
public:
    ScopedNamedMutex() = default;
    ScopedNamedMutex(const wchar_t* name, DWORD timeoutMs = 5000);
    ~ScopedNamedMutex();

    ScopedNamedMutex(const ScopedNamedMutex&) = delete;
    ScopedNamedMutex& operator=(const ScopedNamedMutex&) = delete;
    ScopedNamedMutex(ScopedNamedMutex&& other) noexcept;
    ScopedNamedMutex& operator=(ScopedNamedMutex&& other) noexcept;

    bool Acquire(const wchar_t* name, DWORD timeoutMs = 5000);
    bool TryAcquire(const wchar_t* name) { return Acquire(name, 0); }
    void Unlock() noexcept;
    bool IsLocked() const noexcept { return m_locked; }

private:
    HANDLE m_handle = nullptr;
    bool   m_locked = false;
};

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

// Result of synchronizing OS-level Legacy Windows UI font settings (WindowMetrics + HKLM FontSubstitutes).
struct LegacySystemFontSyncResult {
    bool windowMetricsChanged     = false; // HKCU\Control Panel\Desktop\WindowMetrics (SPI_SETNONCLIENTMETRICS / SPI_SETICONTITLELOGFONT)
    bool fontSubstitutesChanged   = false; // HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\FontSubstitutes
    bool needsAdminForSubstitutes = false; // HKLM FontSubstitutes requires elevation (e.g. non-admin portable run without elevated service)
    bool rebootRequired           = false; // True whenever a Windows reboot is strictly required for full legacy UI effect/revert
    bool restoredToNative         = false; // True when the change reverted OS legacy fonts back to backed-up native Windows defaults
    std::vector<std::wstring> changedAreas; // Concise summary items (e.g. "FontSubstitutes: MS Shell Dlg, Segoe UI", "WindowMetrics: Caption, Menu")
};

// Returns the exact 64-bit Windows boot timestamp (constant within a boot session, changes on every reboot).
uint64_t GetCurrentOsBootId() noexcept;

// Persists/queries a boot-session-scoped reboot-pending notice (auto-clears after an actual Windows reboot).
void MarkLegacyRebootPendingForCurrentBoot(const std::wstring& reasonSummary, bool restoredToNative = false);
bool IsLegacyRebootPendingInCurrentBoot(std::wstring* outReasonSummary = nullptr, bool* outRestoredToNative = nullptr);
void ClearLegacyRebootPendingMarker();

// Safely backs up and restores Windows native ClearType / FontSmoothing / Avalon.Graphics / Legacy UI Font settings.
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
        SaeotChromiumBoostMode boostMode = kChromiumBoostOff) noexcept;

    // Saves current Windows ClearType, Avalon.Graphics, WindowMetrics, & FontSubstitutes settings if no backup exists yet
    // (and self-heals any previously backed-up invalid FontSmoothingGamma such as 0).
    static bool BackupNativeSettingsIfNeeded();

    // Backs up original Windows native WindowMetrics & HKLM FontSubstitutes (only once; never overwrites valid backup).
    static bool BackupNativeLegacyFontsIfNeeded();

    // Reads true original backed-up OS native font face names for the 7 WinUiFontComponent slots (if backed up).
    // Also optionally returns the backed-up original MS Shell Dlg / MS Shell Dlg 2 face names.
    static bool TryLoadBackedUpNativeWinUiFonts(
        std::wstring outNativeFonts[7],
        std::wstring* outShellDlg = nullptr,
        std::wstring* outShellDlg2 = nullptr);

    // Reads true original backed-up OS native font sizes (in typographic points, e.g. 9 pt) for all 7 WinUI slots.
    static bool TryLoadBackedUpNativeWinUiFontSizesPt(int outNativeSizesPt[7]);

    // Checks live SPI_GETFONTSMOOTHINGCONTRAST & HKCU\Control Panel\Desktop\FontSmoothingGamma;
    // if either is invalid (e.g. 0 on fresh Windows 11), repairs it to 1200 so Java/JetBrains apps never crash.
    // Returns true if a repair was performed.
    static bool RepairInvalidSystemContrastIfNeeded();

    // Configures Windows desktop FontSmoothing + Avalon.Graphics (GammaLevel, EnhancedContrastLevel,
    // GrayscaleEnhancedContrastLevel, ClearTypeLevel, PixelStructure) for macOS-consistent Chrome/DirectWrite rendering.
    static bool ApplyMacOSFriendlyDesktopSmoothing(
        const SaeotConfig& cfg,
        SaeotChromiumBoostMode boostMode = kChromiumBoostOff);
    static bool ApplyMacOSFriendlyDesktopSmoothing();

    // Lightweight hot-plug sync for multi-monitor (dual/triple/quad/N-monitor) WM_DISPLAYCHANGE:
    // backs up and updates ONLY HKCU\Software\Microsoft\Avalon.Graphics\<DISPLAY*> for currently
    // attached monitors without firing SPIF_SENDCHANGE or HWND_BROADCAST storms.
    static bool SyncAvalonDisplaysForTopologyChange(
        const SaeotConfig& cfg,
        SaeotChromiumBoostMode boostMode = kChromiumBoostOff);

    // Pure exact comma-delimited token check for [Avalon] Displays CSV lists (prevents
    // substring collisions such as "DISPLAY10" matching "DISPLAY1" on multi-monitor rigs).
    static bool ContainsDisplayTokenInCsv(const std::wstring& csv, const std::wstring& token) noexcept;

    // Applies (or restores when disabled) OS-level Legacy Windows UI font substitution:
    //   1. HKCU\Control Panel\Desktop\WindowMetrics via SPI_SETNONCLIENTMETRICS / SPI_SETICONTITLELOGFONT
    //   2. HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\FontSubstitutes (MS Shell Dlg, MS Shell Dlg 2, Segoe UI, etc.)
    // Strictly honors the 3-tier priority chain (1st Custom Rules > 2nd Windows UI > 3rd Common Styles) and never modifies HKLM\Fonts.
    static LegacySystemFontSyncResult ApplyLegacySystemFontSubstitution(
        const FontSubstitutionSettings& settings,
        bool isSaeotEnabled);
    static LegacySystemFontSyncResult ApplyLegacySystemFontSubstitutionFromDisk(bool isSaeotEnabled);

    // Restores backed-up native WindowMetrics & HKLM FontSubstitutes cleanly.
    static LegacySystemFontSyncResult RestoreNativeLegacySystemFonts();

    // Read-only probe: returns true if HKLM\...\FontSubstitutes still differs from the desired plan (needs elevated sync).
    static bool CheckLegacyFontSubstitutesPendingAdmin(
        const FontSubstitutionSettings& settings,
        bool isSaeotEnabled,
        std::vector<std::wstring>* outPendingKeys = nullptr);

    // Isolated test entrypoint (operates strictly on caller-provided HKEY/subKey + temp backup INI; never touches OS state).
    static LegacySystemFontSyncResult SyncLegacyFontSubstitutesForTest(
        const FontSubstitutionSettings& settings,
        bool isSaeotEnabled,
        HKEY testRootKey,
        const wchar_t* testSubstitutesSubKey,
        const std::wstring& testBackupIniPath,
        const std::wstring nativeFontsOverride[7]);

    // Restores the exact backed-up Windows native ClearType, Avalon.Graphics, WindowMetrics & FontSubstitutes settings cleanly.
    static bool RestoreNativeWindowsSettings();
};

// Returns true if the current process is running with elevated Administrator privileges.
bool IsCurrentProcessElevated();

// Returns true if a process with the given PID is currently alive.
bool IsProcessAlive(DWORD pid);

// Grants AppContainer (S-1-15-2-1), LPAC (S-1-15-2-2), LOCAL SERVICE / FontCache (S-1-5-19),
// and Everyone (S-1-1-0) Read & Execute ACL (inheritable on directories) to hook DLLs & font caches.
bool GrantAppContainerReadExecuteAcl(const std::wstring& filePath);

// Ensures %ProgramData%\saeot and its cache/font subdirectories carry BUILTIN\Users:(OI)(CI)M
// plus AppContainer/LPAC/LOCAL SERVICE/Everyone:(OI)(CI)RX so Medium-IL browsers and FontCache
// never hit ACCESS_DENIED even on portable/non-setup runs.
void EnsureSaeotDataDirectoryAcls();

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

// Detects poisoned Microsoft Office Font Bitmap Cache (`%APPDATA%\Microsoft\Office\fbc*.tmp`) payloads
// whose 1-bit monochrome entries were turned into solid black bars (>= 85% 0x00 bytes) by pre-v2.12.2-beta.4
// 32bpp->1bpp BitBlt conversion, and deletes ONLY corrupted `fbc*.tmp` files (preserving healthy caches).
bool IsCorruptedOfficeFontBitmapCacheBytes(const uint8_t* data, size_t size) noexcept;
uint32_t PurgeCorruptedOfficeFontBitmapCaches(const std::wstring* explicitDir = nullptr) noexcept;

// Evaluates a stack-frame module sequence (innermost -> outermost) to detect Microsoft Office's
// Font Dropdown 1bpp monochrome FontBitmapCache (`fbc*.tmp`) initialization inside `mso98win32client.dll`
// painted by `mso40uiwin32client.dll` NetUI. Returning true allows Office to use its built-in 32-bit
// direct-draw Font Dropdown path so every font preview renders with full anti-aliased FreeType text
// instead of jagged 1-bit bi-level monochrome bitmaps.
bool ShouldBypassOfficeFontBitmapCacheFromStack(
    const void* const* frameModules,
    size_t count,
    const void* mso98Mod,
    const void* mso40Mod) noexcept;

// Preserves originally requested GDI charset & font-family metadata inside GetTextMetricsW() for
// substituted HFONTs in Microsoft Office apps (Excel/Word/PowerPoint/etc.). Excel's GdiFontInit
// stores realized tm.tmCharSet (+0x52) and tm.tmPitchAndFamily>>4 (+0x51) into its font table while
// FindFontComparator compares them strictly against the requested XLFONT; a mismatch (e.g. 0xFE vs
// ANSI_CHARSET/HANGEUL_CHARSET or FF_DONTCARE vs FF_SWISS) causes Formula Bar RICHED20::TxNotify to
// recurse ~620x until the 1020 KB main-thread stack overflows. Preserves all geometric metrics and
// lower 4 TMPF_* pitch/format bits untouched from the physical substituted font.
void ApplyOfficeSubFontTextMetricsParity(
    BYTE& tmCharSet,
    BYTE& tmPitchAndFamily,
    BYTE origCharSet,
    BYTE origPitchAndFamily) noexcept;

// Appends a timestamped diagnostic message to %ProgramData%\Saeot\logs\saeot.log.
void LogMessage(const wchar_t* component, const wchar_t* fmt, ...);

} // namespace saeot
