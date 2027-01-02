#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>

namespace saeot {

// Bitmask of detected GUI / font rendering subsystems inside a target process.
// Used for generalized, app-name-agnostic process discovery, runtime hook tuning,
// and live diagnostics (`saeot_cli diagnose`).
enum FontModuleFlags : uint32_t {
    kFontModNone             = 0u,
    kFontModGdi              = 1u << 0,
    kFontModDirectWrite      = 1u << 1,
    kFontModDirect2D         = 1u << 2,
    kFontModGdiPlus          = 1u << 3,
    kFontModQt               = 1u << 4,
    kFontModChromiumSkia     = 1u << 5,
    kFontModWpf              = 1u << 6,
    kFontModJava             = 1u << 7,
    kFontModExternalFreeType = 1u << 8,
    kFontModShellUi          = 1u << 9,
    kFontModSaeotHook        = 1u << 10,
    kFontModToolkitOther     = 1u << 11, // GTK/Cairo/Pango/wxWidgets/Flutter/SDL
};

struct PeExecInfo {
    bool     valid             = false;
    uint16_t machine           = IMAGE_FILE_MACHINE_UNKNOWN;
    uint16_t subsystem         = IMAGE_SUBSYSTEM_UNKNOWN;
    bool     hasC2rSection     = false; // PE contains ".c2r" section (Microsoft Office Click-to-Run)
    bool     hasDetoursSection = false; // PE contains ".detourc"/".detourd" section (Microsoft Detours)

    bool IsGuiSubsystem() const noexcept {
        return valid && subsystem == IMAGE_SUBSYSTEM_WINDOWS_GUI;
    }
    bool IsConsoleSubsystem() const noexcept {
        return valid && subsystem == IMAGE_SUBSYSTEM_WINDOWS_CUI;
    }
    bool IsClickToRunOrDetoursInstrumented() const noexcept {
        return valid && (hasC2rSection || hasDetoursSection);
    }
};

// Pure in-memory PE header & section parser (extracts machine, subsystem, and .c2r/.detourc/.detourd sections).
bool ParsePeExecInfoFromBytes(const uint8_t* data, size_t size, PeExecInfo& outInfo) noexcept;

// Returns the IMAGE_FILE_MACHINE_* constant for the current compiled binary.
uint16_t GetCurrentBinaryMachine() noexcept;

// Maps an IMAGE_FILE_MACHINE_* constant to a lowercase diagnostic label ("x64", "x86", "arm64", "arm32", "unknown").
const wchar_t* MachineTypeToArchName(uint16_t machine) noexcept;

// Queries the LIVE runtime CPU machine architecture of `hProcess` using Windows 11
// GetProcessInformation(ProcessMachineTypeInfo) with fallback to IsWow64Process2 + PE headers.
// Unlike IsWow64Process2 alone (which reports IMAGE_FILE_MACHINE_UNKNOWN for x64 Prism & ARM64EC
// processes on Windows 11 ARM64!), this accurately distinguishes native ARM64 (0xAA64),
// x64/ARM64EC (0x8664), and 32-bit x86 WoW64 (0x014C).
bool QueryProcessRuntimeMachine(HANDLE hProcess, const std::wstring& exePath, uint16_t& outMachine) noexcept;

// Injection strategy selected for a (hostMachine, targetMachine) pair.
enum class TargetHookStrategy : uint32_t {
    SameArch             = 0, // Target matches current binary machine -> direct same-arch DLL injection
    Wow64Helper32        = 1, // Target is 32-bit x86 WoW64 on 64-bit host (x64 or ARM64) -> saeot_helper32.exe
    UnsupportedCrossArch = 2, // Incompatible cross-arch (e.g. x64 Prism / ARM64EC on ARM64 host) -> skip cleanly
};

TargetHookStrategy ClassifyTargetHookStrategy(uint16_t hostMachine, uint16_t targetMachine) noexcept;

// Reads DOS/PE headers (cached by lowercase path) to identify CPU architecture and Windows GUI vs CUI subsystem.
bool QueryExecutablePeInfo(const std::wstring& exePath, PeExecInfo& outInfo);

// Retrieves a process's full image path (and optional lowercase base filename).
bool GetProcessFullImagePath(DWORD pid, std::wstring& outFullPath, std::wstring* outBaseNameLower = nullptr);

// Returns true if the process enforces Code Integrity Guard (MicrosoftSignedOnly / StoreSignedOnly / MitigationOptIn).
bool HasCodeIntegrityGuard(HANDLE hProcess) noexcept;

// Returns true if the process enforces Arbitrary Code Guard (ProcessDynamicCodePolicy::ProhibitDynamicCode),
// which blocks VirtualAlloc/VirtualProtect executable trampolines in the OS kernel (ERROR_DYNAMIC_CODE_BLOCKED).
bool HasDynamicCodeProhibition(HANDLE hProcess) noexcept;

// Queries whether `hProcess` runs inside an AppContainer or Less Privileged AppContainer (LPAC).
bool QueryProcessTokenContainerFlags(HANDLE hProcess, bool& outIsAppContainer, bool& outIsLpac) noexcept;

// Builds a compact diagnostic summary of a process's mitigation & container flags for failure logs.
std::wstring FormatProcessMitigationDiagSummary(HANDLE hProcess, uint16_t targetMachine);

// Kernel-enforced sandbox / security protection policies that make remote unsigned DLL injection
// or executable trampoline creation impossible by OS/driver design (zero hardcoded app names).
enum class KernelSandboxBlockReason : uint32_t {
    None                   = 0,
    CodeIntegrity          = 1, // ProcessSignaturePolicy (MicrosoftSignedOnly / StoreSignedOnly / MitigationOptIn)
    Win32kLockdown         = 2, // ProcessSystemCallDisablePolicy (DisallowWin32kSystemCalls)
    UntrustedToken         = 3, // TokenIntegrityLevel == SECURITY_MANDATORY_UNTRUSTED_RID (0x0 / USER_LOCKDOWN)
    ProtectedProcess       = 4, // PS_PROTECTION != 0 (PPL / Protected Process)
    KernelHandleProtection = 5, // ObRegisterCallbacks handle-access stripping or kernel anti-cheat/EDR memory block
    DynamicCodeProhibited  = 6, // ProcessDynamicCodePolicy (ACG / ProhibitDynamicCode — blocks executable trampolines)
};

KernelSandboxBlockReason QueryProcessKernelSandboxBlock(HANDLE hProcess) noexcept;
const wchar_t* KernelSandboxBlockReasonName(KernelSandboxBlockReason reason) noexcept;

// Queries actual GrantedAccess on an already-opened handle via NtQueryObject(ObjectBasicInformation).
// Returns false if a kernel driver (e.g. anti-cheat/EDR ObRegisterCallbacks) stripped any bit in `requiredRights`.
bool HasHandleAccessRights(HANDLE hObject, ACCESS_MASK requiredRights, ACCESS_MASK* outGranted = nullptr) noexcept;

// Queries a process's parent PID via NtQueryInformationProcess(ProcessBasicInformation). Returns 0 on failure.
DWORD GetParentProcessId(DWORD pid) noexcept;

// Returns true if every thread of `pid` is currently Suspended (CREATE_SUSPENDED / frozen UWP / AppCompat hold)
// OR if the target's OS loader has not yet mapped kernel32.dll (PEB.Ldr uninitialized).
// Injecting a remote LoadLibraryW thread in this state would deadlock/timeout behind the loader lock.
bool IsProcessSuspendedOrUninitialized(DWORD pid) noexcept;

// Returns true if the current process runs inside an AppContainer / LPAC / Low-IL sandbox.
bool IsCurrentProcessSandboxed() noexcept;

// Pure classifier mapping a lowercase module basename (e.g. "qt6gui.dll") to FontModuleFlags.
uint32_t ClassifyModuleName(const std::wstring& modLower) noexcept;

// Enumerates loaded modules of `pid` (including 32-bit WoW64 modules) and returns combined FontModuleFlags.
uint32_t ClassifyProcessRenderingModules(DWORD pid);

// Returns true if `flags` indicates an active GUI/font rendering framework (excluding bare GDI alone).
inline bool HasGuiOrFontFrameworkFlags(uint32_t flags) noexcept {
    constexpr uint32_t kFrameworks =
        kFontModDirectWrite | kFontModDirect2D | kFontModGdiPlus |
        kFontModQt | kFontModChromiumSkia | kFontModWpf |
        kFontModJava | kFontModExternalFreeType | kFontModToolkitOther;
    return (flags & kFrameworks) != 0;
}

// Human-readable summary of detected font/UI engines (e.g. "GDI, DirectWrite, Qt").
std::wstring FormatRenderingModulesSummary(uint32_t flags);

// Generalized runtime check (zero hardcoded app-name list!) for Chromium / Electron / CEF /
// QtWebEngine / WebView2 / Skia / WPF processes inside the current process.
bool IsCurrentProcessWpfRuntime() noexcept;
bool IsCurrentProcessGeckoBrowser() noexcept;
bool IsCurrentProcessSkiaChromiumRuntime() noexcept;
bool IsCurrentProcessChromiumBrowserForEbdtRedirect() noexcept;
// Pure decision helper for CIG Chromium browser classification (Chrome/Edge/Brave/Vivaldi/Opera/Whale/WebView2).
// Strictly excludes Non-CIG CEF apps (libcef.dll: NVIDIA App, Steam, Spotify) that statically import chrome_elf.dll,
// while preserving Chrome/Edge/etc. even when GPU overlays (nvspcap64.dll / rtsshooks64.dll) are injected!
bool IsCigChromiumBrowserContext(
    bool isSandboxed,
    bool isGecko,
    bool isWpf,
    bool isInteractiveUiUtil,
    bool hasLibcef,
    bool isGpuOverlayOrCefUi,
    bool hasCigBrowserMod) noexcept;
bool IsCurrentProcessCigChromiumBrowser() noexcept;
// Returns true when the current process is an interactive GPU companion/overlay or CEF UI host
// (NVIDIA App/Overlay/Web Helper, AMD Adrenalin, Intel Arc, RTSS, MSI Afterburner, or any process
// loading libcef.dll / nvspcap* / rtsshooks* / gameoverlayrenderer*). In Safe Font-Only Mode,
// GDI + DirectWrite + GDI+ macOS font rendering remain 100% ACTIVE while conflicting D2D/DXGI,
// CreateProcess APC, and Titlebar overlay hooks are skipped cleanly.
bool IsCurrentProcessSafeFontOnlyUi() noexcept;
// Returns true for Windows 11 modern XAML/UWP system shell & Settings hosts (SystemSettings.exe,
// ApplicationFrameHost.exe, ShellHost.exe, ShellExperienceHost.exe, StartMenuExperienceHost.exe,
// SearchHost.exe, TextInputHost.exe, Widgets.exe) or AppContainer processes hosting Windows.UI.Xaml /
// Microsoft.UI.Xaml. Keeps GDI + DirectWrite + GDI+ macOS FreeType font rendering 100% ACTIVE while
// skipping Direct2D DXGI runtime hooks, LoadLibraryExW inline hook (using LdrRegisterDllNotification),
// CreateProcess APC, and Win32 Titlebar overlays to prevent multi-monitor Display Settings / XAML hangs.
bool IsWindowsShellXamlSystemAppName(const std::wstring& procNameLower) noexcept;
bool IsCurrentProcessWindowsShellXamlHost() noexcept;
// Returns true when the current process is a Microsoft Office Click-to-Run / App-V / Microsoft
// Detours-instrumented desktop application (loading AppVIsvSubsystems*.dll / C2R*.dll / mso*.dll,
// carrying .c2r/.detourc PE sections, or matching Office desktop apps like excel.exe/winword.exe).
// Keeps GDI + DirectWrite + Direct2D + GDI+ macOS font rendering 100% ACTIVE while skipping
// CreateProcessW/A, LoadLibraryExW, CreateWindowExW/A (AutoGdiScaling), and Titlebar hooks that
// collide with AppVIsvSubsystems*.dll's Microsoft Detours hooks and custom Office CSD chrome.
bool IsCurrentProcessOfficeClickToRun() noexcept;
// Returns true when `cls` is a genuine Microsoft Office document main frame window class
// (XLMAIN, XLMAINPV, OpusApp, PPTFrameClass, rctrl_renwnd32, Framework::CFrame, OMain, MSWinPub,
// VISIOA, JWinProjMainClass) — strictly excludes MsoSplash, NUIDialog, and modal startup dialogs!
bool IsOfficeMainFrameWindowClass(const wchar_t* cls) noexcept;

// Snapshot of window & module readiness state for Microsoft Office Click-to-Run / Detours apps.
struct ClickToRunReadinessSnapshot {
    bool     hasVisibleSplash           = false;
    bool     hasMainFrameWindow         = false; // Office main frame exists (hidden OR visible: XLMAIN/OpusApp/PPTFrameClass/...)
    bool     hasVisibleMainFrame        = false; // Genuine non-splash Office main frame is visible (excludes NUIDialog / Safe Mode / modal popups)
    bool     mainFrameResponsive        = false; // Visible main frame responded to WM_NULL (UI thread exited startup & entered idle message pump!)
    bool     hasProtectedViewFrame      = false; // XLMAINPV AppContainer Protected View child frame
    bool     isAppContainer             = false;
    bool     isEmbeddingChild           = false; // /Embedding or -Embedding child process
    bool     isStartupBoost             = false; // Office Startup Boost pre-warmed/background prelaunch process (v25xx-v2612+)
    bool     isExplicitNewInstance      = false; // Explicit 2nd instance switch (e.g. `EXCEL.EXE /x`)
    bool     hasOtherMainSameAppProcess = false; // Another live active non-/Embedding/non-Boost process with same exe name in same session
    bool     otherMainHasVisibleWindow  = false; // True if the other live same-app process is actively visible (not mid-WM_CLOSE linger)
    bool     expectsOart                = true;  // True for Office apps that preload oart.dll
    bool     hasDWrite                  = false;
    bool     hasMso                     = false; // Full core mso.dll loaded
    bool     hasGdiPlus                 = false; // gdiplus.dll loaded
    bool     hasOart                    = false; // oart.dll loaded
    bool     hasUiAutomationOrGfx       = false; // uiautomationcore.dll OR gfx.dll loaded
    uint64_t visibleSettledMs           = 0ULL;  // Continuous ms that (visible main frame && responsive && no splash) has held
    uint64_t uptimeMs                   = 0ULL;
};

// Pure decision function for Click-to-Run post-visible settled readiness (unit-testable across all states).
bool EvaluateClickToRunReadiness(const ClickToRunReadinessSnapshot& snap) noexcept;

// Returns true if `cmdLine` contains a standalone /Embedding or -Embedding switch.
bool IsOfficeEmbeddingCommandLine(const std::wstring& cmdLine) noexcept;

// Returns true if `cmdLine` indicates an Office Startup Boost / background prelaunch or automation
// warm-up invocation (/startupboost, /boost, /prelaunch, /preload, /warmup, /b, /automation).
bool IsOfficeStartupBoostCommandLine(const std::wstring& cmdLine) noexcept;

// Returns true if `cmdLine` explicitly requests an independent 2nd Office instance (/x or -x).
bool IsOfficeExplicitNewInstanceCommandLine(const std::wstring& cmdLine) noexcept;

// Returns true if `pid` appears to be a background Office Startup Boost prelaunch process
// (matching Startup Boost switches or spawned by sdxhelper.exe / OfficeClickToRun.exe / taskeng.exe)
// with no visible window yet.
bool IsOfficeStartupBoostPid(DWORD pid) noexcept;

// Returns true once a Click-to-Run / Detours target process (`pid`) is safe to inject:
// - Primary 0ms Pre-Frame-1 Golden Window: MsoSplash is gone, hidden genuine main frame (XLMAIN /
//   OpusApp / PPTFrameClass, never NUIDialog) exists, NOT a sleeping Startup Boost or transient
//   single-instance handoff stub, and the full core rendering stack (dwrite + mso + gdiplus +
//   [oart when expected] + uiautomationcore/gfx) is loaded -> attaches ~200-350ms BEFORE Frame #1
//   paints for 0ms zero-flicker macOS FreeType rendering!
// - Fast Post-Visible Fallback: if a genuine main frame is already visible & WM_NULL-responsive
//   (woken Startup Boost, already-open document, or splash kept until ShowWindow), unlocks after
//   >= 50ms settled (>= 2 WM_NULL idle probes & >= 250ms uptime, or immediately when >= 5000ms).
bool IsProcessReadyForClickToRunInjection(DWORD pid) noexcept;
// Returns true for Chromium interactive Windows shell UI utility subprocesses
// (--type=utility with --utility-sub-type=chrome.mojom.UtilWin or chrome.mojom.ShellHandler)
// that host out-of-process Windows common file/folder dialogs (IFileOpenDialog / IFileSaveDialog)
// without sandbox lockdown and therefore need native Win32 GDI/DirectWrite/Titlebar hooking.
bool IsInteractiveUiChromiumUtilityCommandLine(const std::wstring& cmdLine) noexcept;
bool IsCurrentProcessInteractiveUiChromiumUtility() noexcept;
// Returns true for Chromium/CEF/Electron non-rendering subprocess command lines
// (--type=gpu-process, --type=utility, --type=crashpad-handler, --type=broker, --type=ppapi,
// --type=zygote, --type=storage-service, --type=audio, --type=network).
// Returns false for --type=renderer, main browser UI processes, and interactive Windows shell UI
// utility dialogs (chrome.mojom.UtilWin / chrome.mojom.ShellHandler) so their text stays hooked!
bool IsNonRenderingChromiumSubprocessCommandLine(const std::wstring& cmdLine) noexcept;
bool IsNonRenderingChromiumSubprocessPid(DWORD pid);
// Returns true for Chromium/CEF renderer subprocess command lines (`--type=renderer`).
bool IsChromiumRendererSubprocessCommandLine(const std::wstring& cmdLine) noexcept;
// Pure startup-settling policy for GPU companion / overlay / CEF UI processes (NVIDIA App, NVIDIA Overlay,
// AMD Adrenalin, Intel Arc, RTSS, MSI Afterburner, CefViewWing, Wallpaper Engine, libcef.dll hosts):
// - Renderer subprocess (`--type=renderer`): waits >= 1500ms so sandbox::TargetServices::LowerToken(),
//   initial SPA/JS bootstrap, and GPU compositor IPC settle cleanly before hook attachment.
// - Main UI/overlay process: waits >= 1500ms (past chrome_elf + CefInitialize + multi-plugin LoadLibraryExW storm)
//   and, if a visible top-level window exists, verifies it responds to WM_NULL without hanging!
bool EvaluateGpuOverlayCefStartupSettled(
    uint64_t uptimeMs,
    bool isRendererSubprocess,
    bool hasVisibleWindow,
    bool visibleWindowResponsive) noexcept;
// Pure policy for passive cross-process UIA focus probing (used only when LeftAlt/RightAlt is the
// macOS subword trigger to preserve browser Alt+Left/Right Back/Forward). Always returns false for
// Windows 11 XAML Settings/Shell hosts and GPU companion/overlay/CEF hosts (e.g. NVIDIA App.exe,
// which links OLEACC + UIAutomationCore) so passive UIA RPCs never stall startup even when unhooked!
bool ShouldRunPassiveUiaNonEditProbe(
    bool subwordEnabled,
    bool isAltTrigger,
    const std::wstring& procNameLower,
    const std::wstring& fullExePath) noexcept;
// Checks whether `pid` owns any visible top-level window and, if so, whether at least one responds to WM_NULL.
bool HasResponsiveVisibleTopLevelWindowForPid(DWORD pid, bool& outHasVisibleWindow) noexcept;
// Queries the full command line of another process via NtQueryInformationProcess(ProcessCommandLineInformation)
// requiring only PROCESS_QUERY_LIMITED_INFORMATION (zero VM read).
bool QueryProcessCommandLineW(DWORD pid, std::wstring& outCmdLine);
// Returns true for COM Surrogate (dllhost.exe) command lines hosting known interactive Windows shell UI
// dialogs (e.g. Font Installer progress dialog {642ef9d6-...}, Font Folder {50d69d24-...}, elevated
// File Operation progress {3ad05575-...}, Shell Security/Chkdsk/Property sheets, Photo Viewer).
bool IsInteractiveUiComSurrogateCommandLine(const std::wstring& cmdLine) noexcept;
bool IsInteractiveUiComSurrogatePid(DWORD pid);
// Returns true for interactive Windows Installer (msiexec.exe) client command lines (/i, /x, /f, /p,
// /a, /j, /package, /uninstall, /update, /qb, /qr, /qf, /passive, or .msi/.msp target) while strictly
// rejecting Windows Installer Service (/V), silent headless installs (/qn, /quiet), registration tools
// (/regserver, /unregserver, /y, /z), and background COM servers (/Embedding).
bool IsInteractiveMsiInstallerCommandLine(const std::wstring& cmdLine) noexcept;
bool IsInteractiveMsiInstallerPid(DWORD pid);
// Returns true for CUI Java ("java.exe") launches that host an interactive Swing/AWT desktop UI
// (such as JetBrains IDE Patch Updater com.intellij.updater.Runner / -Dswing.defaultlaf=... /
// patch-update\jre\bin\java.exe) while strictly rejecting headless/CLI invocations (-Djava.awt.headless=true,
// -version, gradle, maven, javac, jps, compiler daemons).
bool IsInteractiveJavaUiCommandLine(const std::wstring& cmdLine, const std::wstring& exePath = {}) noexcept;
bool IsInteractiveJavaUiPid(DWORD pid, const std::wstring& exePath = {});
// Returns true for interactive Windows PowerShell 5.1 (`powershell.exe`) sessions while strictly
// rejecting non-interactive/script/automation invocations (-Command, -File, -EncodedCommand,
// -NonInteractive, -WindowStyle Hidden, -Version, -Help, bare script args) unless -NoExit is set.
// Allows attaching ultra-lightweight Console-Only PSReadLine 2.0.0 caret-drift correction.
bool IsInteractiveWinPowerShellCommandLine(const std::wstring& cmdLine) noexcept;
bool IsInteractiveWinPowerShellPid(DWORD pid);
// Returns true if `pid` owns at least one visible top-level window with non-zero bounds or WS_CAPTION.
bool HasVisibleTopLevelWindowForPid(DWORD pid) noexcept;
void InvalidateRuntimeEngineCache() noexcept;

// Console Host (conhost.exe / OpenConsole.exe) visible-window discovery.
// Windows win32k spoofs GetWindowThreadProcessId() on ConsoleWindowClass HWNDs to the attached
// console client (cmd.exe/pwsh.exe), so EnumThreadWindows on the real console host's threads is
// required to distinguish visible interactive conhost windows from headless ConPTY hosts!
bool HasVisibleConsoleWindow(DWORD pid);
DWORD ResolveConsoleHostPidForWindow(HWND consoleHwnd);
void CollectVisibleConsoleHostPids(std::vector<DWORD>& outPids);

// Enumerates all top-level windows belonging to threads of the current process (including
// ConsoleWindowClass windows whose GetWindowThreadProcessId is spoofed to a child client).
void EnumOwnProcessTopWindows(std::vector<HWND>& outWindows);

} // namespace saeot
