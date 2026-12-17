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
    bool     valid     = false;
    uint16_t machine   = IMAGE_FILE_MACHINE_UNKNOWN;
    uint16_t subsystem = IMAGE_SUBSYSTEM_UNKNOWN;

    bool IsGuiSubsystem() const noexcept {
        return valid && subsystem == IMAGE_SUBSYSTEM_WINDOWS_GUI;
    }
    bool IsConsoleSubsystem() const noexcept {
        return valid && subsystem == IMAGE_SUBSYSTEM_WINDOWS_CUI;
    }
};

// Returns the IMAGE_FILE_MACHINE_* constant for the current compiled binary.
uint16_t GetCurrentBinaryMachine() noexcept;

// Reads DOS/PE headers (cached by lowercase path) to identify CPU architecture and Windows GUI vs CUI subsystem.
bool QueryExecutablePeInfo(const std::wstring& exePath, PeExecInfo& outInfo);

// Retrieves a process's full image path (and optional lowercase base filename).
bool GetProcessFullImagePath(DWORD pid, std::wstring& outFullPath, std::wstring* outBaseNameLower = nullptr);

// Returns true if the process enforces Code Integrity Guard (MicrosoftSignedOnly / StoreSignedOnly).
bool HasCodeIntegrityGuard(HANDLE hProcess) noexcept;

// Kernel-enforced sandbox / security protection policies that make remote unsigned DLL injection
// or user32+gdi32 initialization impossible by OS/driver design (zero hardcoded app names).
enum class KernelSandboxBlockReason : uint32_t {
    None                   = 0,
    CodeIntegrity          = 1, // ProcessSignaturePolicy (MicrosoftSignedOnly / StoreSignedOnly)
    Win32kLockdown         = 2, // ProcessSystemCallDisablePolicy (DisallowWin32kSystemCalls)
    UntrustedToken         = 3, // TokenIntegrityLevel == SECURITY_MANDATORY_UNTRUSTED_RID (0x0 / USER_LOCKDOWN)
    ProtectedProcess       = 4, // PS_PROTECTION != 0 (PPL / Protected Process)
    KernelHandleProtection = 5, // ObRegisterCallbacks handle-access stripping or kernel anti-cheat/EDR memory block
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
bool IsCurrentProcessCigChromiumBrowser() noexcept;
// Returns true when the current process is an interactive GPU companion/overlay or CEF UI host
// (NVIDIA App/Overlay/Web Helper, AMD Adrenalin, Intel Arc, RTSS, MSI Afterburner, or any process
// loading libcef.dll / nvspcap* / rtsshooks* / gameoverlayrenderer*). In Safe Font-Only Mode,
// GDI + DirectWrite + GDI+ macOS font rendering remain 100% ACTIVE while conflicting D2D/DXGI,
// CreateProcess APC, and Titlebar overlay hooks are skipped cleanly.
bool IsCurrentProcessSafeFontOnlyUi() noexcept;
// Returns true for Chromium/CEF/Electron non-rendering subprocess command lines
// (--type=gpu-process, --type=utility, --type=crashpad-handler, --type=broker, --type=ppapi,
// --type=zygote, --type=storage-service, --type=audio, --type=network).
// Returns false for --type=renderer and main browser UI processes so their text stays hooked!
bool IsNonRenderingChromiumSubprocessCommandLine(const std::wstring& cmdLine) noexcept;
bool IsNonRenderingChromiumSubprocessPid(DWORD pid);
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
