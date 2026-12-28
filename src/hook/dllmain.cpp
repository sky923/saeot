#include "hook_state.h"
#include "gdi_hook.h"
#include "dwrite_hook.h"
#include "chromium_pua_hook.h"
#include "d2d_gdiplus_hook.h"
#include "titlebar_hook.h"
#include "tsf_subword_hook.h"
#include "process_hook.h"
#include "../common/saeot_diag.h"
#include "../common/saeot_font_sub.h"
#include "../common/saeot_process_probe.h"

#include "saeot_hook_api.h"
#include <oaidl.h>
#include <atomic>
#include <cstring>
#include <mutex>
#include <vector>

namespace saeot::hook {

using FnLoadLibraryExW = HMODULE(WINAPI*)(LPCWSTR, HANDLE, DWORD);
static FnLoadLibraryExW g_origLoadLibraryExW = nullptr;
static void* g_targetLoadLibraryExW = nullptr;
static std::mutex g_lazyHookMutex;
static std::atomic<bool> g_ldrWorkItemQueued{false};
static std::mutex g_retainedModulesMutex;
static std::vector<HMODULE> g_retainedHookedModules;

// Holds an explicit OS reference count on any dynamically hooked system rendering DLL
// (dwrite.dll, DWriteCore.dll, d2d1.dll, gdiplus.dll, usp10.dll, uxtheme.dll) for the lifetime
// of our active hooks so host apps (e.g. OfficeClickToRun / plugin hosts) cannot FreeLibrary()
// a hooked DLL out from under active MinHook trampolines or cached COM factories!
static void RetainHookedModuleRef(const wchar_t* moduleName) noexcept {
    if (!moduleName || !moduleName[0]) return;
    HMODULE hRef = nullptr;
    if (!GetModuleHandleExW(0, moduleName, &hRef) || !hRef) return;
    std::lock_guard<std::mutex> lock(g_retainedModulesMutex);
    for (HMODULE existing : g_retainedHookedModules) {
        if (existing == hRef) {
            FreeLibrary(hRef);
            return;
        }
    }
    g_retainedHookedModules.push_back(hRef);
}

static void ReleaseRetainedHookedModuleRefs() noexcept {
    std::vector<HMODULE> refs;
    {
        std::lock_guard<std::mutex> lock(g_retainedModulesMutex);
        refs.swap(g_retainedHookedModules);
    }
    for (HMODULE h : refs) {
        if (h) FreeLibrary(h);
    }
}

// Minimal NT LdrRegisterDllNotification ABI definitions (avoids winternl/ntddk header conflicts)
struct SaeotUnicodeString {
    USHORT Length;
    USHORT MaximumLength;
    PWSTR  Buffer;
};
struct SaeotLdrDllLoadedData {
    ULONG Flags;
    const SaeotUnicodeString* FullDllName;
    const SaeotUnicodeString* BaseDllName;
    PVOID DllBase;
    ULONG SizeOfImage;
};
union SaeotLdrDllNotificationData {
    SaeotLdrDllLoadedData Loaded;
};
using FnLdrDllNotification = VOID(CALLBACK*)(ULONG NotificationReason, const SaeotLdrDllNotificationData* NotificationData, PVOID Context);
using FnLdrRegisterDllNotification   = LONG(NTAPI*)(ULONG Flags, FnLdrDllNotification NotificationFunction, PVOID Context, PVOID* Cookie);
using FnLdrUnregisterDllNotification = LONG(NTAPI*)(PVOID Cookie);
using FnLdrLockLoaderLock            = LONG(NTAPI*)(ULONG Flags, ULONG* Disposition, PVOID* Cookie);
using FnLdrUnlockLoaderLock          = LONG(NTAPI*)(ULONG Flags, PVOID Cookie);

static constexpr ULONG kLdrDllReasonLoaded = 1u;
static constexpr ULONG kLdrLockDispositionAcquired = 1u;
static PVOID g_ldrNotifyCookie = nullptr;
static FnLdrUnregisterDllNotification g_pLdrUnregister = nullptr;
static FnLdrLockLoaderLock            g_pLdrLockLoaderLock = nullptr;
static FnLdrUnlockLoaderLock          g_pLdrUnlockLoaderLock = nullptr;

static void WaitForLoaderLockDrain() noexcept {
    // Acquire and immediately release the OS loader lock WITHOUT holding g_lazyHookMutex.
    // This guarantees any in-progress LdrLoadDll + DllMain routines have completely finished
    // and released LdrpLoaderLock before we call GetProcAddress / MinHook MH_ApplyQueued!
    if (g_pLdrLockLoaderLock && g_pLdrUnlockLoaderLock) {
        ULONG disposition = 0;
        PVOID cookie = nullptr;
        if (g_pLdrLockLoaderLock(0, &disposition, &cookie) == 0 && disposition == kLdrLockDispositionAcquired) {
            g_pLdrUnlockLoaderLock(0, cookie);
        }
    }
}

static void QueueDeferredLazyHookWorker() noexcept;

static bool AnyLazyFontModuleNeedsHook() noexcept {
    const bool allowD2D = !IsCurrentProcessSafeFontOnlyUi() && !IsCurrentProcessOfficeClickToRun();
    return
        (!IsDirectWriteHookInstalled()     && GetModuleHandleW(L"dwrite.dll")     != nullptr) ||
        (!IsDirectWriteCoreHookInstalled() && GetModuleHandleW(L"DWriteCore.dll") != nullptr) ||
        (allowD2D && !IsDirect2DHookInstalled() && GetModuleHandleW(L"d2d1.dll")  != nullptr) ||
        (!IsGdiPlusHookInstalled()         && GetModuleHandleW(L"gdiplus.dll")    != nullptr) ||
        (!IsScriptTextOutHookInstalled()   && GetModuleHandleW(L"usp10.dll")      != nullptr) ||
        (!IsThemeSysFontHookInstalled()    && GetModuleHandleW(L"uxtheme.dll")    != nullptr) ||
        (!IsChromiumRenderTextPuaHookInstalled() && IsChromiumRenderTextHostModuleLoaded());
}

static void RefreshCurrentProcessFontCachesIfNeeded();

static void TryInstallLazyModuleHooks(bool nonBlocking) {
    if (GetHookTlsFlag(HookTlsFlag::InLazyModuleHook)) return;
    auto& state = GetHookState();
    if (!state.initialized.load(std::memory_order_acquire) || state.shuttingDown.load(std::memory_order_acquire)) {
        return;
    }

    std::unique_lock<std::mutex> lock(g_lazyHookMutex, std::defer_lock);
    if (nonBlocking) {
        if (!lock.try_lock()) {
            // Another thread is actively installing lazy hooks right now; queue a deferred pass
            // rather than blocking the caller (prevents any possible AB-BA deadlock with OS locks).
            QueueDeferredLazyHookWorker();
            return;
        }
    } else {
        lock.lock();
    }

    if (state.shuttingDown.load(std::memory_order_acquire)) {
        return;
    }

    SetHookTlsFlag(HookTlsFlag::InLazyModuleHook, true);
    bool queuedAny = false;
    if ((!IsScriptTextOutHookInstalled() && GetModuleHandleW(L"usp10.dll")) ||
        (!IsThemeSysFontHookInstalled()  && GetModuleHandleW(L"uxtheme.dll"))) {
        RetainHookedModuleRef(L"usp10.dll");
        RetainHookedModuleRef(L"uxtheme.dll");
        InstallGdiHooks();
        queuedAny = true;
    }
    if ((!IsDirectWriteHookInstalled() && GetModuleHandleW(L"dwrite.dll")) ||
        (!IsDirectWriteCoreHookInstalled() && GetModuleHandleW(L"DWriteCore.dll"))) {
        RetainHookedModuleRef(L"dwrite.dll");
        RetainHookedModuleRef(L"DWriteCore.dll");
        InstallDirectWriteHooks();
        queuedAny = true;
    }
    if (!IsCurrentProcessSafeFontOnlyUi() && !IsCurrentProcessOfficeClickToRun() &&
        !IsDirect2DHookInstalled() && GetModuleHandleW(L"d2d1.dll")) {
        RetainHookedModuleRef(L"d2d1.dll");
        InstallDirect2DHooks();
        queuedAny = true;
    }
    if (!IsGdiPlusHookInstalled() && GetModuleHandleW(L"gdiplus.dll")) {
        RetainHookedModuleRef(L"gdiplus.dll");
        InstallGdiPlusHooks();
        queuedAny = true;
    }
    if (queuedAny) {
        MH_ApplyQueued();
    }
    if (!IsChromiumRenderTextPuaHookInstalled() && IsChromiumRenderTextHostModuleLoaded()) {
        InstallChromiumRenderTextPuaHook();
    }
    InvalidateRuntimeEngineCache();
    SetHookTlsFlag(HookTlsFlag::InLazyModuleHook, false);

    // When DirectWrite / Direct2D / GDI+ / Uniscribe hooks attach lazily AFTER startup
    // (e.g. Office Click-to-Run delay-loading dwrite.dll/d2d1.dll), flush stale pre-hook
    // glyph caches so visible windows repaint immediately with FreeType rendering!
    if (queuedAny && !state.isStandaloneMode.load(std::memory_order_acquire)) {
        RefreshCurrentProcessFontCachesIfNeeded();
    }
}

static DWORD WINAPI LdrDeferredLazyHookWorker(LPVOID) {
    auto& state = GetHookState();
    if (!state.initialized.load(std::memory_order_acquire) || state.shuttingDown.load(std::memory_order_acquire)) {
        g_ldrWorkItemQueued.store(false, std::memory_order_release);
        return 0;
    }

    // Strictly enforce lock ordering: wait for LdrpLoaderLock to drain BEFORE acquiring g_lazyHookMutex!
    WaitForLoaderLockDrain();
    g_ldrWorkItemQueued.store(false, std::memory_order_release);

    if (state.shuttingDown.load(std::memory_order_acquire)) {
        return 0;
    }
    if (AnyLazyFontModuleNeedsHook()) {
        TryInstallLazyModuleHooks(/*nonBlocking=*/false);
    }
    return 0;
}

static void QueueDeferredLazyHookWorker() noexcept {
    if (!g_ldrWorkItemQueued.exchange(true, std::memory_order_acq_rel)) {
        if (!QueueUserWorkItem(LdrDeferredLazyHookWorker, nullptr, WT_EXECUTEDEFAULT)) {
            g_ldrWorkItemQueued.store(false, std::memory_order_release);
        }
    }
}

// Official Windows ntdll!LdrRegisterDllNotification callback.
// Fires for EVERY DLL load path (LoadLibraryW/ExW, LdrLoadDll, delay-load, COM/WinRT, Qt plugins, CLR/Java).
// Runs inside the OS loader lock -> NEVER call MinHook or allocate heavily here; defer via QueueUserWorkItem!
static VOID CALLBACK OnLdrDllNotification(
    ULONG reason,
    const SaeotLdrDllNotificationData* data,
    PVOID)
{
    LastErrorGuard errGuard;
    if (reason != kLdrDllReasonLoaded || !data || !data->Loaded.BaseDllName || !data->Loaded.BaseDllName->Buffer) {
        return;
    }
    auto& state = GetHookState();
    if (!state.initialized.load(std::memory_order_relaxed) || state.shuttingDown.load(std::memory_order_relaxed)) {
        return;
    }

    const wchar_t* buf = data->Loaded.BaseDllName->Buffer;
    const size_t chars = data->Loaded.BaseDllName->Length / sizeof(wchar_t);
    if (chars == 0 || chars > 128) return;

    auto eqI = [&](const wchar_t* lit) -> bool {
        size_t n = wcslen(lit);
        return chars == n && _wcsnicmp(buf, lit, n) == 0;
    };

    // Invalidate cached Chromium/Skia, WPF, and Safe Font-Only (CEF/GPU overlay) runtime detection
    const bool isChromiumBrowserDll =
        eqI(L"chrome.dll") || eqI(L"msedge.dll") || eqI(L"vivaldi.dll") ||
        eqI(L"opera_browser.dll") || eqI(L"whale.dll") || eqI(L"brave.dll") ||
        eqI(L"chromium.dll");
    if (isChromiumBrowserDll || eqI(L"libcef.dll") ||
        eqI(L"qt6webenginecore.dll") || eqI(L"qt5webenginecore.dll") ||
        eqI(L"nw.dll") || eqI(L"skia.dll") ||
        eqI(L"wpfgfx_cor3.dll") || eqI(L"wpfgfx_v0400.dll") || eqI(L"wpfgfx_v0300.dll") ||
        eqI(L"presentationnative_cor3.dll") || eqI(L"presentationnative_v0400.dll") ||
        eqI(L"directwriteforwarder.dll") ||
        eqI(L"nvspcap64.dll") || eqI(L"nvspcap.dll") ||
        eqI(L"rtsshooks64.dll") || eqI(L"rtsshooks.dll") ||
        eqI(L"gameoverlayrenderer64.dll") || eqI(L"gameoverlayrenderer.dll") ||
        eqI(L"appvisvsubsystems64.dll") || eqI(L"appvisvsubsystems32.dll") ||
        eqI(L"c2r64.dll") || eqI(L"c2r32.dll") ||
        eqI(L"mso20win32client.dll") || eqI(L"mso30win32client.dll") ||
        eqI(L"mso.dll")) {
        InvalidateRuntimeEngineCache();
    }

    if (isChromiumBrowserDll || eqI(L"dwrite.dll") || eqI(L"dwritecore.dll") ||
        eqI(L"d2d1.dll") || eqI(L"gdiplus.dll") || eqI(L"usp10.dll") || eqI(L"uxtheme.dll")) {
        // If the current thread is already inside Hook_LoadLibraryExW, the outermost LoadLibraryExW
        // call will install hooks synchronously the instant LdrLoadDll releases the loader lock —
        // skip spawning a racing worker thread! Only defer when loaded via direct LdrLoadDll/delay-load.
        if (GetLoadLibraryDepth() == 0) {
            QueueDeferredLazyHookWorker();
        }
    }
}

static HMODULE WINAPI Hook_LoadLibraryExW(LPCWSTR lpLibFileName, HANDLE hFile, DWORD dwFlags) {
    AdjustLoadLibraryDepth(+1);
    HMODULE hMod = g_origLoadLibraryExW(lpLibFileName, hFile, dwFlags);
    // CRITICAL: Capture the exact LastError returned by real LoadLibraryExW BEFORE any
    // TLS/GetModuleHandleW/hook work! Windows system modules (e.g. SystemSettings.DataModel.dll
    // probing optional SettingsEnvironment.dll -> fallback to shell32.dll) strictly check
    // GetLastError() == ERROR_MOD_NOT_FOUND (126) and crash with a NULL dereference if clobbered!
    const DWORD savedErr = GetLastError();
    AdjustLoadLibraryDepth(-1);

    // CRITICAL DEADLOCK PREVENTION:
    // Only install lazy hooks at the OUTERMOST LoadLibraryExW exit (GetLoadLibraryDepth() == 0),
    // AFTER ntdll!LdrLoadDll + all transitive DllMain routines have released the OS loader lock!
    // Nested LoadLibraryExW calls inside DllMain (e.g. Windows Defender shellext.dll -> gdiplus.dll
    // on Open-Shell context menu right-click) MUST NEVER invoke MinHook / g_lazyHookMutex under loader lock.
    // Also defer if a direct LdrLoadDll notification work item is already queued on this process.
    if (hMod &&
        GetLoadLibraryDepth() == 0 &&
        !GetHookTlsFlag(HookTlsFlag::InLazyModuleHook) &&
        !(dwFlags & (LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE)) &&
        !g_ldrWorkItemQueued.load(std::memory_order_acquire))
    {
        if (AnyLazyFontModuleNeedsHook()) {
            TryInstallLazyModuleHooks(/*nonBlocking=*/true);
        }
    }
    SetLastError(savedErr);
    return hMod;
}

static BOOL CALLBACK NotifyOfficeChildFontCacheFlush(HWND child, LPARAM) {
    if (IsWindowVisible(child)) {
        PostMessageW(child, WM_THEMECHANGED, 0, 0);
        PostMessageW(child, WM_SYSCOLORCHANGE, 0, 0);
        RedrawWindow(child, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME);
    }
    return TRUE;
}

static BOOL CALLBACK NotifyOwnProcessWindowFontRefresh(HWND hwnd, LPARAM lParam) {
    DWORD targetPid = static_cast<DWORD>(lParam);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == targetPid) {
        if (IsCurrentProcessOfficeClickToRun()) {
            // In Office Click-to-Run (Word/PowerPoint/Outlook/OneNote/etc., v2.11.8 flow), skip
            // hidden/splash/border-effect windows so startup IPC is untouched. On already-visible
            // Office UI frames (OpusApp, PPTFrameClass, rctrl_renwnd32, etc.), posting
            // WM_THEMECHANGED + WM_SYSCOLORCHANGE to the frame & visible UI children immediately
            // flushes cached NetUI Ribbon/Canvas offscreen text bitmaps across the whole UI!
            if (!IsWindowVisible(hwnd)) return TRUE;
            wchar_t cls[64]{};
            if (GetClassNameW(hwnd, cls, _countof(cls)) > 0 &&
                (_wcsicmp(cls, L"MsoSplash") == 0 ||
                 _wcsicmp(cls, L"MSO_BORDEREFFECT_WINDOW_CLASS") == 0)) {
                return TRUE;
            }
            PostMessageW(hwnd, WM_SETTINGCHANGE, SPI_SETFONTSMOOTHING, 0);
            PostMessageW(hwnd, WM_SETTINGCHANGE, SPI_SETFONTSMOOTHINGTYPE, 0);
            PostMessageW(hwnd, WM_FONTCHANGE, 0, 0);
            PostMessageW(hwnd, WM_THEMECHANGED, 0, 0);
            PostMessageW(hwnd, WM_SYSCOLORCHANGE, 0, 0);
            EnumChildWindows(hwnd, NotifyOfficeChildFontCacheFlush, 0);
            RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
            return TRUE;
        }
        PostMessageW(hwnd, WM_SETTINGCHANGE, SPI_SETFONTSMOOTHING, 0);
        PostMessageW(hwnd, WM_SETTINGCHANGE, SPI_SETFONTSMOOTHINGTYPE, 0);
        PostMessageW(hwnd, WM_FONTCHANGE, 0, 0);
        if (IsWindowVisible(hwnd)) {
            RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
        }
    }
    return TRUE;
}

static void RefreshCurrentProcessFontCachesIfNeeded() {
    // When attaching lazily to an already-running Qt/WPF/Chromium/Electron/conhost/desktop process,
    // notify this process's own top-level & hidden message-only windows (e.g., Chromium's
    // gfx::SingletonHwnd & Qt's QWindowsContext) so stale pre-hook glyph caches flush immediately!
    const DWORD selfPid = GetCurrentProcessId();
    const bool isOfficeC2r = IsCurrentProcessOfficeClickToRun();
    if (IsConsoleHostProcessName(GetCurrentProcessNameLower())) {
        // ConsoleWindowClass spoofs GetWindowThreadProcessId() to cmd.exe/pwsh.exe;
        // enumerate our own threads' windows so existing conhost windows repaint immediately!
        std::vector<HWND> ownWins;
        EnumOwnProcessTopWindows(ownWins);
        for (HWND hwnd : ownWins) {
            PostMessageW(hwnd, WM_SETTINGCHANGE, SPI_SETFONTSMOOTHING, 0);
            PostMessageW(hwnd, WM_SETTINGCHANGE, SPI_SETFONTSMOOTHINGTYPE, 0);
            PostMessageW(hwnd, WM_FONTCHANGE, 0, 0);
            if (IsWindowVisible(hwnd)) {
                RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
            }
        }
    } else {
        EnumWindows(NotifyOwnProcessWindowFontRefresh, static_cast<LPARAM>(selfPid));
    }
    if (!isOfficeC2r) {
        HWND msgWnd = nullptr;
        while ((msgWnd = FindWindowExW(HWND_MESSAGE, msgWnd, nullptr, nullptr)) != nullptr) {
            DWORD pid = 0;
            GetWindowThreadProcessId(msgWnd, &pid);
            if (pid == selfPid) {
                PostMessageW(msgWnd, WM_SETTINGCHANGE, SPI_SETFONTSMOOTHING, 0);
                PostMessageW(msgWnd, WM_SETTINGCHANGE, SPI_SETFONTSMOOTHINGTYPE, 0);
                PostMessageW(msgWnd, WM_FONTCHANGE, 0, 0);
            }
        }
    }
}

static bool InitializeAllHooksInternal(bool standaloneMode, bool fromOfficialExcelAddin = false) {
    auto& state = GetHookState();
    if (state.initialized.exchange(true)) {
        return true;
    }
    state.isStandaloneMode.store(standaloneMode, std::memory_order_release);
    state.userExcludedLive.store(false, std::memory_order_release);
    state.lastExclusionSyncGen.store(-1, std::memory_order_release);

    // Safety Check 1: Never activate in Windows Safe Mode!
    if (IsWindowsSafeMode()) {
        state.initialized.store(false);
        return false;
    }

    // Safety Check 1b: Respect OS Arbitrary Code Guard (ProcessDynamicCodePolicy::ProhibitDynamicCode).
    // Processes enforcing ACG (e.g. Windows 11 AIXHost.exe / hardened SystemApps) block executable
    // trampolines in the kernel (ERROR_DYNAMIC_CODE_BLOCKED / MH_ERROR_MEMORY_ALLOC). Skip cleanly!
    if (!standaloneMode && HasDynamicCodeProhibition(GetCurrentProcess())) {
        DiagEvent acgEv{};
        acgEv.level    = DiagLevel::Info;
        acgEv.category = L"HOOK_INIT";
        acgEv.event    = L"hook_init_skipped_acg";
        acgEv.site     = L"InitializeAllHooksInternal";
        acgEv.detail   = L"Process enforces Arbitrary Code Guard (ACG / ProhibitDynamicCode); skipping dynamic hook trampolines cleanly";
        LogDiagEventOnce(acgEv);
        state.initialized.store(false);
        return false;
    }

    // Safety Check 2: Never hook mandatory excluded processes (unless explicitly called in standalone test mode,
    // saeot_tray.exe opting into self-rendering via General.ApplyToTray, OR Microsoft Excel loading us cleanly
    // through its official in-process COM Add-in IDTExtensibility2 on its own UI thread!).
    std::vector<std::wstring> userExclusions;
    std::wstring procName = GetCurrentProcessNameLower();
    const bool isSelfTray = (procName == L"saeot_tray.exe");
    const bool isExcelProc = IsExcelProcessName(procName);
    SaeotConfig diskCfg{};
    SaeotGeneralSettings diskGeneral{};
    if (!standaloneMode) {
        LoadConfigFromIni(GetDefaultConfigPath(), diskCfg, &userExclusions, &diskGeneral);
        if (isSelfTray) {
            if (!diskGeneral.applyToTray) {
                state.initialized.store(false);
                return false;
            }
        } else {
            wchar_t selfExeBuf[MAX_PATH * 2]{};
            DWORD exeLen = GetModuleFileNameW(nullptr, selfExeBuf, _countof(selfExeBuf));
            std::wstring selfExePath = (exeLen > 0 && exeLen < _countof(selfExeBuf))
                ? std::wstring(selfExeBuf, exeLen) : std::wstring{};
            const wchar_t* selfCmd = GetCommandLineW();
            bool userExcluded = false;
            for (const auto& ex : userExclusions) {
                if (procName == ex) {
                    userExcluded = true;
                    break;
                }
            }
            bool blockedByExcelMode = false;
            if (isExcelProc) {
                SaeotExcelRenderMode effExcelMode = diskGeneral.excelRenderMode;
                SharedControlHandle probeSh;
                if (probeSh.OpenExisting(true) && probeSh.IsValid()) {
                    effExcelMode = probeSh.GetExcelRenderMode();
                }
                if (effExcelMode == kExcelRenderExclude) {
                    blockedByExcelMode = true;
                } else if (effExcelMode == kExcelRenderComAddin && !fromOfficialExcelAddin) {
                    blockedByExcelMode = true;
                } else if (effExcelMode == kExcelRenderV2118 && fromOfficialExcelAddin) {
                    blockedByExcelMode = true;
                }
            }
            if (userExcluded || IsMandatoryExcludedProcess(procName) || blockedByExcelMode ||
                IsAntiCheatProtectedImagePath(selfExePath) ||
                (selfCmd && IsNonRenderingChromiumSubprocessCommandLine(selfCmd))) {
                state.initialized.store(false);
                return false;
            }
        }
    }

    if (!state.shared.OpenExisting(false)) {
        if (standaloneMode) {
            state.standaloneConfig = MakePresetConfig(kDefaultPreset);
            state.standaloneEnabled.store(true);
        }
    } else if (state.shared.IsValid() && !state.shared.IsReadOnly()) {
        if (!state.registeredInShared.exchange(true)) {
            InterlockedIncrement(&state.shared.Get()->activeHookedProcesses);
        }
    }

    // Safe Font-Only Mode for GPU companion/overlay & CEF hosts (NVIDIA App/Overlay/Web Helper,
    // AMD Adrenalin, Intel Arc, RTSS, MSI Afterburner, libcef.dll):
    // Keeps GDI + DirectWrite + GDI+ macOS FreeType font rendering 100% ACTIVE while skipping ONLY
    // the 3 non-font hook layers (Direct2D DXGI surface hooks, CreateProcessW APC, Titlebar overlay)
    // that race with DXGI/Vulkan present chains, CEF sandbox brokers, or frameless overlay windows!
    const bool safeFontOnly = !standaloneMode && IsCurrentProcessSafeFontOnlyUi();
    // Office Click-to-Run / App-V / Microsoft Detours compatibility profile (Excel, Word, PowerPoint,
    // Outlook, OneNote, Access, Publisher, Visio, Project):
    // AppVIsvSubsystems*.dll detours CreateProcessW/A, LoadLibraryExW, and CreateWindowExW/A via
    // Microsoft Detours (.detourc) and Office draws its own CSD ribbon titlebar. Keeping GDI +
    // DirectWrite + Direct2D + GDI+ font hooks 100% ACTIVE while skipping CreateProcess, LoadLibraryExW
    // (relying cleanly on official ntdll!LdrRegisterDllNotification), CreateWindowEx/AutoGdiScaling,
    // and Titlebar hooks eliminates crashes & Safe Mode prompts while delivering full macOS rendering!
    const bool officeClickToRun = !standaloneMode && IsCurrentProcessOfficeClickToRun();

    // IMPORTANT COMPATIBILITY RULE:
    // NEVER call SetProcessDpiAwarenessContext(UNAWARE_GDISCALED) at process level inside DllMain
    // or DeferredInitThread! Modern apps (Chrome, Edge, Firefox, Electron, Qt, Java, WPF, games)
    // omit <dpiAwareness> from their PE manifests and call SetProcessDpiAwarenessContext(PMv2)
    // dynamically inside wWinMain() AFTER loading their runtime DLLs (chrome.dll / xul.dll / etc.).
    // Locking process DPI awareness early causes their PMv2 call to fail with ERROR_ACCESS_DENIED,
    // producing half-size (50%x50%) viewports when browser (UNAWARE_GDISCALED) mismatches GPU (PMv2).
    // Instead, InstallGdiHooks() promotes ONLY genuine legacy DPI-Unaware Win32 windows/dialogs
    // via thread-scoped SetThreadDpiAwarenessContext(UNAWARE_GDISCALED) at CreateWindowEx/Dialog time!

    if (!GetGlobalEngine().Initialize()) {
        LogRenderFailure(DiagLevel::Error, L"ENGINE", L"freetype_init_failed", L"InitializeAllHooksInternal",
            L"FT_Init_FreeType failed inside hooked process; aborting hook activation",
            GetLastError(), 0, 0, nullptr, state.shared.IsValid() ? &state.shared : nullptr, true);
        if (state.shared.IsValid() && !state.shared.IsReadOnly() && state.registeredInShared.exchange(false)) {
            InterlockedDecrement(&state.shared.Get()->activeHookedProcesses);
        }
        state.shared.Close();
        state.initialized.store(false);
        return false;
    }

    LogRenderAttempt(L"HOOK_INIT", L"hook_init_attempt", L"InitializeAllHooksInternal",
        std::wstring(L"Initializing rendering hooks (standalone=") + (standaloneMode ? L"1" : L"0") +
        L", sharedValid=" + (state.shared.IsValid() ? L"1" : L"0") +
        L", sharedRO=" + (state.shared.IsReadOnly() ? L"1" : L"0") + L")",
        nullptr, state.shared.IsValid() ? &state.shared : nullptr);

    MH_STATUS mhInit = MH_Initialize();
    if (mhInit != MH_OK) {
        LogRenderFailure(DiagLevel::Error, L"HOOK_INIT", L"minhook_init_failed", L"InitializeAllHooksInternal",
            L"MH_Initialize failed with status " + std::to_wstring(static_cast<int>(mhInit)),
            static_cast<DWORD>(mhInit), 0, 0, nullptr, state.shared.IsValid() ? &state.shared : nullptr, true);
        state.initialized.store(false);
        return false;
    }

    // Batch-queue all initial hooks across GDI, DirectWrite, Direct2D, GDI+, Titlebar,
    // Child-Process Early Injection, and LoadLibraryExW, then activate in ONE single thread freeze (~1-2ms)!
    // Note: In Office Click-to-Run (officeClickToRun), Direct2D text ALREADY routes through
    // DirectWrite CreateGlyphRunAnalysis, so skipping Direct2D render-target hooks eliminates
    // mid-frame MH_ApplyQueued() thread freezes across 150+ Excel threads with zero visual loss!
    RetainHookedModuleRef(L"usp10.dll");
    RetainHookedModuleRef(L"uxtheme.dll");
    RetainHookedModuleRef(L"dwrite.dll");
    RetainHookedModuleRef(L"DWriteCore.dll");
    if (!safeFontOnly && !officeClickToRun) RetainHookedModuleRef(L"d2d1.dll");
    RetainHookedModuleRef(L"gdiplus.dll");
    bool gdiOk = InstallGdiHooks();
    bool dwOk  = InstallDirectWriteHooks();
    bool d2dOk = (safeFontOnly || officeClickToRun) ? false : InstallDirect2DHooks();
    bool gpOk  = InstallGdiPlusHooks();
    bool tbOk  = (safeFontOnly || officeClickToRun) ? false : InstallTitlebarHooks();
    bool tsfOk = standaloneMode ? false : InstallTsfSubwordHook(tbOk);
    bool prOk  = (isSelfTray || safeFontOnly || officeClickToRun) ? false : InstallProcessHooks(userExclusions);

    // Hook LoadLibraryExW in kernelbase.dll / kernel32.dll to catch late-loaded dwrite/dwritecore/d2d1/gdiplus.
    // Skip in Office Click-to-Run / App-V processes where AppVIsvSubsystems*.dll already detours
    // LoadLibraryExW; ntdll!LdrRegisterDllNotification catches every delay-loaded DLL with zero conflict!
    if (!officeClickToRun) {
        HMODULE hKernelBase = GetModuleHandleW(L"kernelbase.dll");
        if (!hKernelBase) hKernelBase = GetModuleHandleW(L"kernel32.dll");
        if (hKernelBase) {
            g_targetLoadLibraryExW = reinterpret_cast<void*>(GetProcAddress(hKernelBase, "LoadLibraryExW"));
            if (g_targetLoadLibraryExW) {
                if (MH_CreateHook(g_targetLoadLibraryExW, reinterpret_cast<void*>(&Hook_LoadLibraryExW),
                                  reinterpret_cast<void**>(&g_origLoadLibraryExW)) == MH_OK) {
                    MH_QueueEnableHook(g_targetLoadLibraryExW);
                }
            }
        }
    }

    MH_STATUS mhApply = MH_ApplyQueued();
    if (mhApply != MH_OK) {
        LogRenderFailure(DiagLevel::Error, L"HOOK_INIT", L"minhook_apply_failed", L"InitializeAllHooksInternal",
            L"MH_ApplyQueued failed with status " + std::to_wstring(static_cast<int>(mhApply)),
            static_cast<DWORD>(mhApply), 0, 0, nullptr, state.shared.IsValid() ? &state.shared : nullptr, true);
    } else {
        DiagEvent okEv{};
        okEv.level    = DiagLevel::Info;
        okEv.category = L"HOOK_INIT";
        okEv.event    = L"hook_init_ok";
        okEv.site     = L"InitializeAllHooksInternal";
        okEv.detail   = std::wstring(L"Hooks active: gdi=") + (gdiOk ? L"1" : L"0") +
                        L", dwrite=" + (dwOk ? L"1" : L"0") +
                        L", d2d=" + (d2dOk ? L"1" : L"0") +
                        L", gdiplus=" + (gpOk ? L"1" : L"0") +
                        L", titlebar=" + (tbOk ? L"1" : L"0") +
                        L", tsf=" + (tsfOk ? L"1" : L"0") +
                        L", proc=" + (prOk ? L"1" : L"0") +
                        L", safeFontOnly=" + (safeFontOnly ? L"1" : L"0") +
                        L", officeC2r=" + (officeClickToRun ? L"1" : L"0");
        LogDiagEvent(okEv, state.shared.IsValid() ? &state.shared : nullptr);
    }

    // Register ntdll!LdrRegisterDllNotification to catch LdrLoadDll / delay-load / COM / Qt plugin loads
    if (HMODULE hNtdll = GetModuleHandleW(L"ntdll.dll")) {
        g_pLdrLockLoaderLock   = reinterpret_cast<FnLdrLockLoaderLock>(GetProcAddress(hNtdll, "LdrLockLoaderLock"));
        g_pLdrUnlockLoaderLock = reinterpret_cast<FnLdrUnlockLoaderLock>(GetProcAddress(hNtdll, "LdrUnlockLoaderLock"));
        auto pReg = reinterpret_cast<FnLdrRegisterDllNotification>(GetProcAddress(hNtdll, "LdrRegisterDllNotification"));
        g_pLdrUnregister = reinterpret_cast<FnLdrUnregisterDllNotification>(GetProcAddress(hNtdll, "LdrUnregisterDllNotification"));
        if (pReg && !g_ldrNotifyCookie) {
            pReg(0, OnLdrDllNotification, nullptr, &g_ldrNotifyCookie);
        }
    }

    // Close the ~1-2ms startup window where a concurrent app thread (e.g. Firefox launching
    // xul.dll -> dwrite.dll) could finish loading dwrite/d2d1/gdiplus AFTER our initial check
    // above and BEFORE LoadLibraryExW / LdrRegisterDllNotification became active!
    if (AnyLazyFontModuleNeedsHook()) {
        TryInstallLazyModuleHooks(/*nonBlocking=*/false);
    }
    if (!standaloneMode) {
        InstallChromiumRenderTextPuaHook();
    }

    state.SyncEngineConfig();
    if (!standaloneMode && !fromOfficialExcelAddin) {
        if (!safeFontOnly && !officeClickToRun) {
            RefreshCurrentProcessTitlebars();
        }
        RefreshCurrentProcessFontCachesIfNeeded();
    }
    return true;
}

static void ShutdownAllHooksInternal() {
    auto& state = GetHookState();
    state.shuttingDown.store(true, std::memory_order_release);

    if (!state.initialized.exchange(false)) {
        return;
    }

    if (g_ldrNotifyCookie && g_pLdrUnregister) {
        g_pLdrUnregister(g_ldrNotifyCookie);
        g_ldrNotifyCookie = nullptr;
    }

    if (g_targetLoadLibraryExW) {
        MH_DisableHook(g_targetLoadLibraryExW);
        MH_RemoveHook(g_targetLoadLibraryExW);
        g_targetLoadLibraryExW = nullptr;
    }

    UninstallProcessHooks();
    UninstallTsfSubwordHook();
    UninstallTitlebarHooks();
    UninstallGdiPlusHooks();
    UninstallChromiumRenderTextPuaHook();
    UninstallDirect2DHooks();
    UninstallDirectWriteHooks();
    UninstallGdiHooks();

    MH_Uninitialize();
    ReleaseRetainedHookedModuleRefs();

    state.FlushTelemetryNow();
    if (state.shared.IsValid() && !state.shared.IsReadOnly() && state.registeredInShared.exchange(false)) {
        InterlockedDecrement(&state.shared.Get()->activeHookedProcesses);
    }
    state.shared.Close();
    GetGlobalEngine().Shutdown();
}

static void SafeInitializeAllHooks(bool standaloneMode, bool fromOfficialExcelAddin = false) noexcept {
    __try {
        InitializeAllHooksInternal(standaloneMode, fromOfficialExcelAddin);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        GetHookState().RecordFaultAndTripBreaker(
            fromOfficialExcelAddin ? L"ExcelComAddinInit" : L"DeferredInitThread",
            GetExceptionCode());
    }
}

static DWORD WINAPI DeferredInitThread(LPVOID) {
    // Runs outside DllMain loader lock to avoid deadlocks; SEH barrier prevents any unexpected
    // early-startup exception from terminating the host application.
    SafeInitializeAllHooks(false, false);
    return 0;
}

// ============================================================================
// Official Microsoft Excel In-Process COM Add-in (IDTExtensibility2)
// Loaded directly by EXCEL.EXE on its own main UI thread AFTER App-V / Click-to-Run /
// MsoSplash finish and BEFORE XLMAIN becomes visible & paints Frame #1!
// Zero CreateRemoteThread, zero ole32.dll import, zero static PE .tls!
// ============================================================================
static constexpr GUID kClsidSaeotExcelAddin =
    { 0x8E4A9D3F, 0x6B2C, 0x4F18, { 0x9A, 0x7D, 0x3C, 0x5E, 0x1B, 0x82, 0xF4, 0x01 } };
static constexpr GUID kIidIUnknown =
    { 0x00000000, 0x0000, 0x0000, { 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };
static constexpr GUID kIidIDispatch =
    { 0x00020400, 0x0000, 0x0000, { 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };
static constexpr GUID kIidIClassFactory =
    { 0x00000001, 0x0000, 0x0000, { 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };
static constexpr GUID kIidIDTExtensibility2 =
    { 0xB65AD801, 0xABAF, 0x11D0, { 0xBB, 0x8B, 0x00, 0xA0, 0xC9, 0x0F, 0x27, 0x44 } };

static bool ComGuidEqual(const GUID& a, const GUID& b) noexcept {
    return std::memcmp(&a, &b, sizeof(GUID)) == 0;
}

static std::atomic<LONG> g_excelComObjCount{ 0 };

static BOOL CALLBACK GentlyInvalidateVisibleExcelWindowProc(HWND hwnd, LPARAM lParam) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == static_cast<DWORD>(lParam) && IsWindowVisible(hwnd)) {
        RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
    }
    return TRUE;
}

static void AttachFromExcelComAddin(bool alreadyVisible) noexcept {
    if (IsWindowsSafeMode()) {
        return;
    }
    const std::wstring procName = GetCurrentProcessNameLower();
    if (procName != L"excel.exe") {
        return;
    }

    // Only activate via COM Add-in when saeot is running, enabled, and ExcelRenderMode == ComAddin.
    SharedControlHandle sh;
    if (!sh.OpenExisting(true) || !sh.IsValid() ||
        sh.Get()->emergencyKill != 0 || sh.Get()->enabled == 0 ||
        sh.GetExcelRenderMode() != kExcelRenderComAddin) {
        return;
    }
    sh.Close();

    auto& state = GetHookState();
    if (!state.initialized.load(std::memory_order_acquire)) {
        SafeInitializeAllHooks(/*standaloneMode=*/false, /*fromOfficialExcelAddin=*/true);
    }
    if (alreadyVisible && state.initialized.load(std::memory_order_acquire)) {
        EnumWindows(GentlyInvalidateVisibleExcelWindowProc, static_cast<LPARAM>(GetCurrentProcessId()));
    }
}

static BOOL CALLBACK RefreshExcelRibbonMetricsOwnThreadProc(HWND hwnd, LPARAM lParam) {
    DWORD pid = 0;
    const DWORD tid = GetWindowThreadProcessId(hwnd, &pid);
    if (pid == static_cast<DWORD>(lParam) && tid == GetCurrentThreadId()) {
        wchar_t cls[32]{};
        if (GetClassNameW(hwnd, cls, _countof(cls)) > 0 && _wcsicmp(cls, L"XLMAIN") == 0) {
            SendMessageW(hwnd, WM_SETTINGCHANGE, SPI_SETNONCLIENTMETRICS,
                reinterpret_cast<LPARAM>(L"WindowMetrics"));
            return FALSE;
        }
    }
    return TRUE;
}

static void SafeRefreshExcelRibbonMetricsOwnThread() noexcept {
    __try {
        EnumWindows(RefreshExcelRibbonMetricsOwnThreadProc, static_cast<LPARAM>(GetCurrentProcessId()));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

struct SaeotIDTExtensibility2 : public IDispatch {
    virtual HRESULT STDMETHODCALLTYPE OnConnection(
        IDispatch* Application, int ConnectMode, IDispatch* AddInInst, SAFEARRAY** custom) = 0;
    virtual HRESULT STDMETHODCALLTYPE OnDisconnection(int RemoveMode, SAFEARRAY** custom) = 0;
    virtual HRESULT STDMETHODCALLTYPE OnAddInsUpdate(SAFEARRAY** custom) = 0;
    virtual HRESULT STDMETHODCALLTYPE OnStartupComplete(SAFEARRAY** custom) = 0;
    virtual HRESULT STDMETHODCALLTYPE OnBeginShutdown(SAFEARRAY** custom) = 0;
};

class SaeotExcelComAddin final : public SaeotIDTExtensibility2 {
    LONG m_ref = 1;
public:
    SaeotExcelComAddin() noexcept { g_excelComObjCount.fetch_add(1, std::memory_order_acq_rel); }
    ~SaeotExcelComAddin() noexcept { g_excelComObjCount.fetch_sub(1, std::memory_order_acq_rel); }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (ComGuidEqual(riid, kIidIUnknown) ||
            ComGuidEqual(riid, kIidIDispatch) ||
            ComGuidEqual(riid, kIidIDTExtensibility2)) {
            *ppv = static_cast<SaeotIDTExtensibility2*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_ref)); }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG r = static_cast<ULONG>(InterlockedDecrement(&m_ref));
        if (r == 0) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE GetTypeInfoCount(UINT* pctinfo) override {
        if (pctinfo) *pctinfo = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetTypeInfo(UINT, LCID, ITypeInfo**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetIDsOfNames(REFIID, LPOLESTR*, UINT, LCID, DISPID*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Invoke(DISPID, REFIID, LCID, WORD, DISPPARAMS*, VARIANT*, EXCEPINFO*, UINT*) override { return E_NOTIMPL; }

    HRESULT STDMETHODCALLTYPE OnConnection(IDispatch*, int ConnectMode, IDispatch*, SAFEARRAY**) override {
        // ConnectMode == 0 (ext_cm_AfterStartup): user manually enabled add-in while Excel is open.
        // ConnectMode == 1 (ext_cm_Startup): App-V / C2R / MsoSplash are already complete and XLMAIN
        // is still hidden (xlVis == 0), so attaching here hooks Excel's own UI thread before Frame #1!
        AttachFromExcelComAddin(/*alreadyVisible=*/(ConnectMode == 0));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDisconnection(int RemoveMode, SAFEARRAY**) override {
        // RemoveMode == 1 (ext_dm_UserClosed): user manually unchecked add-in while Excel stays open.
        // On host shutdown (RemoveMode == 0), let Excel exit cleanly without unhooking live render threads.
        if (RemoveMode == 1 && GetCurrentProcessNameLower() == L"excel.exe") {
            ShutdownAllHooksInternal();
            EnumWindows(GentlyInvalidateVisibleExcelWindowProc, static_cast<LPARAM>(GetCurrentProcessId()));
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnAddInsUpdate(SAFEARRAY**) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnStartupComplete(SAFEARRAY**) override {
        AttachFromExcelComAddin(/*alreadyVisible=*/false);
        // When font substitution is active (e.g. Noto Sans KR Medium wider than Segoe UI),
        // let Excel's own UI thread re-measure NetUI Ribbon tab widths once before XLMAIN shows
        // so labels like "Page Layout" and "Comments" never clip by even 1px!
        auto& state = GetHookState();
        const LONG curGen = state.shared.IsValid() ? state.shared.Get()->generation : 0;
        if (GetCurrentProcessNameLower() == L"excel.exe" &&
            state.initialized.load(std::memory_order_acquire) &&
            !state.processCircuitBroken.load(std::memory_order_acquire) &&
            HasActiveRuntimeFontSubstitution(curGen)) {
            SafeRefreshExcelRibbonMetricsOwnThread();
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnBeginShutdown(SAFEARRAY**) override { return S_OK; }
};

class SaeotExcelComClassFactory final : public IClassFactory {
    LONG m_ref = 1;
public:
    SaeotExcelComClassFactory() noexcept { g_excelComObjCount.fetch_add(1, std::memory_order_acq_rel); }
    ~SaeotExcelComClassFactory() noexcept { g_excelComObjCount.fetch_sub(1, std::memory_order_acq_rel); }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (ComGuidEqual(riid, kIidIUnknown) || ComGuidEqual(riid, kIidIClassFactory)) {
            *ppv = static_cast<IClassFactory*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_ref)); }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG r = static_cast<ULONG>(InterlockedDecrement(&m_ref));
        if (r == 0) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* pOuter, REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (pOuter) return CLASS_E_NOAGGREGATION;
        auto* obj = new (std::nothrow) SaeotExcelComAddin();
        if (!obj) return E_OUTOFMEMORY;
        const HRESULT hr = obj->QueryInterface(riid, ppv);
        obj->Release();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL fLock) override {
        if (fLock) g_excelComObjCount.fetch_add(1, std::memory_order_acq_rel);
        else       g_excelComObjCount.fetch_sub(1, std::memory_order_acq_rel);
        return S_OK;
    }
};

} // namespace saeot::hook

// ============================================================================
// Exported C API for Service Injection, WH_CBT Hooking, and Automated Tests
// ============================================================================
extern "C" {

#if defined(_WIN64)
#pragma comment(linker, "/export:DllGetClassObject,PRIVATE")
#pragma comment(linker, "/export:DllCanUnloadNow,PRIVATE")
#else
#pragma comment(linker, "/export:DllGetClassObject=_DllGetClassObject@12,PRIVATE")
#pragma comment(linker, "/export:DllCanUnloadNow=_DllCanUnloadNow@0,PRIVATE")
#pragma comment(linker, "/export:SaeotHookInit=_SaeotHookInit@4")
#pragma comment(linker, "/export:SaeotHookShutdown=_SaeotHookShutdown@0")
#pragma comment(linker, "/export:SaeotSetStandaloneActive=_SaeotSetStandaloneActive@4")
#pragma comment(linker, "/export:SaeotSetProcessEnabled=_SaeotSetProcessEnabled@4")
#pragma comment(linker, "/export:SaeotIsCircuitBroken=_SaeotIsCircuitBroken@0")
#pragma comment(linker, "/export:SaeotTestChromiumPuaScanCode=_SaeotTestChromiumPuaScanCode@24")
#pragma comment(linker, "/export:SaeotTestChromiumPuaScanPe=_SaeotTestChromiumPuaScanPe@16")
#pragma comment(linker, "/export:SaeotTestChromiumPuaInstallSite=_SaeotTestChromiumPuaInstallSite@8")
#pragma comment(linker, "/export:SaeotTestChromiumPuaUninstall=_SaeotTestChromiumPuaUninstall@0")
#pragma comment(linker, "/export:SaeotReloadFontSubstitution=_SaeotReloadFontSubstitution@0")
#pragma comment(linker, "/export:SaeotTestLoadFontSubFile=_SaeotTestLoadFontSubFile@4")
#pragma comment(linker, "/export:SaeotTestClearFontSubOverride=_SaeotTestClearFontSubOverride@0")
#pragma comment(linker, "/export:SaeotTestGetLastCaptionFace=_SaeotTestGetLastCaptionFace@12")
#endif

__declspec(dllexport) BOOL WINAPI SaeotHookInit(BOOL standaloneMode) {
    return saeot::hook::InitializeAllHooksInternal(standaloneMode != FALSE) ? TRUE : FALSE;
}

__declspec(dllexport) void WINAPI SaeotHookShutdown() {
    saeot::hook::ShutdownAllHooksInternal();
}

__declspec(dllexport) void WINAPI SaeotSetStandaloneActive(BOOL active) {
    saeot::hook::GetHookState().standaloneEnabled.store(active != FALSE, std::memory_order_release);
}

__declspec(dllexport) void WINAPI SaeotSetProcessEnabled(BOOL enabled) {
    saeot::hook::GetHookState().localEnabled.store(enabled != FALSE, std::memory_order_release);
    saeot::hook::RefreshCurrentProcessTitlebars();
}

__declspec(dllexport) BOOL WINAPI SaeotIsCircuitBroken() {
    return saeot::hook::GetHookState().processCircuitBroken.load(std::memory_order_acquire) ? TRUE : FALSE;
}

__declspec(dllexport) BOOL WINAPI SaeotTestChromiumPuaScanCode(
    const BYTE* textBytes, UINT32 textSize, UINT32 textRva,
    UINT32* outCallRva, UINT32* outTargetRva, UINT32* outMatches)
{
    auto res = saeot::hook::FindChromiumRenderTextCharTypeCallSiteInCode(textBytes, textSize, textRva);
    if (outCallRva)   *outCallRva   = res.callSiteRva;
    if (outTargetRva) *outTargetRva = res.targetRva;
    if (outMatches)   *outMatches   = res.matchCount;
    return res.found ? TRUE : FALSE;
}

__declspec(dllexport) BOOL WINAPI SaeotTestChromiumPuaScanPe(
    LPCWSTR pePath, UINT32* outCallRva, UINT32* outTargetRva, UINT32* outMatches)
{
    if (!pePath) return FALSE;
    auto res = saeot::hook::FindChromiumRenderTextCharTypeCallSiteInPeFile(pePath);
    if (outCallRva)   *outCallRva   = res.callSiteRva;
    if (outTargetRva) *outTargetRva = res.targetRva;
    if (outMatches)   *outMatches   = res.matchCount;
    return res.found ? TRUE : FALSE;
}

__declspec(dllexport) BOOL WINAPI SaeotTestChromiumPuaInstallSite(BYTE* callSite, void* origCharType) {
    return saeot::hook::InstallChromiumRenderTextPuaHookForTestSite(callSite, origCharType) ? TRUE : FALSE;
}

__declspec(dllexport) void WINAPI SaeotTestChromiumPuaUninstall() {
    saeot::hook::UninstallChromiumRenderTextPuaHook();
}

__declspec(dllexport) void WINAPI SaeotReloadFontSubstitution() {
    saeot::InvalidateInstalledFontCatalog();
    saeot::InvalidateRuntimeFontSubstitutionCache();
    saeot::hook::GetHookState().standaloneGen.fetch_add(1, std::memory_order_acq_rel);
}

__declspec(dllexport) BOOL WINAPI SaeotTestLoadFontSubFile(LPCWSTR iniPath) {
    if (!iniPath || iniPath[0] == L'\0') return FALSE;
    saeot::FontSubstitutionSettings settings;
    std::wstring path(iniPath);
    if (!saeot::LoadFontSubstitutionSettings(settings, &path)) {
        return FALSE;
    }
    saeot::SetRuntimeFontSubstitutionOverride(&settings);
    saeot::hook::GetHookState().standaloneGen.fetch_add(1, std::memory_order_acq_rel);
    return TRUE;
}

__declspec(dllexport) void WINAPI SaeotTestClearFontSubOverride() {
    saeot::SetRuntimeFontSubstitutionOverride(nullptr);
    saeot::hook::GetHookState().standaloneGen.fetch_add(1, std::memory_order_acq_rel);
}

__declspec(dllexport) BOOL WINAPI SaeotTestGetLastCaptionFace(LPWSTR outFace, UINT32 cap, int* outWeight) {
    return saeot::hook::GetLastLoadedCaptionFaceForTest(outFace, static_cast<size_t>(cap), outWeight) ? TRUE : FALSE;
}

// Exported CBT hook callback for clean desktop GUI injection via SetWindowsHookExW(WH_CBT, ...)
__declspec(dllexport) LRESULT CALLBACK SaeotCbtHookProc(int nCode, WPARAM wParam, LPARAM lParam) {
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

// Official COM in-process server exports for Microsoft Excel (Saeot.ExcelFontAddin)
HRESULT STDAPICALLTYPE DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID* ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (!saeot::hook::ComGuidEqual(rclsid, saeot::hook::kClsidSaeotExcelAddin)) {
        return CLASS_E_CLASSNOTAVAILABLE;
    }
    auto* factory = new (std::nothrow) saeot::hook::SaeotExcelComClassFactory();
    if (!factory) return E_OUTOFMEMORY;
    const HRESULT hr = factory->QueryInterface(riid, ppv);
    factory->Release();
    return hr;
}

HRESULT STDAPICALLTYPE DllCanUnloadNow() {
    if (saeot::hook::g_excelComObjCount.load(std::memory_order_acquire) > 0) {
        return S_FALSE;
    }
    if (saeot::hook::GetHookState().initialized.load(std::memory_order_acquire)) {
        return S_FALSE;
    }
    return S_OK;
}

} // extern "C"

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved) {
    switch (ul_reason_for_call) {
        case DLL_PROCESS_ATTACH: {
            DisableThreadLibraryCalls(hModule);
            saeot::hook::InitHookTlsSlot();

            // Capture our own hook DLL path once for generalized CreateProcess early child injection
            wchar_t selfDllBuf[MAX_PATH * 2]{};
            DWORD selfLen = GetModuleFileNameW(hModule, selfDllBuf, _countof(selfDllBuf));
            if (selfLen > 0 && selfLen < _countof(selfDllBuf)) {
                saeot::hook::SetSelfHookDllPath(std::wstring(selfDllBuf, selfLen));
            }

            // Fast safety gate before spawning init thread
            if (saeot::IsWindowsSafeMode()) {
                return TRUE;
            }

            // If this is our own test runner or CLI loading the DLL explicitly, let it call SaeotHookInit directly.
            std::wstring proc = saeot::GetCurrentProcessNameLower();
            if (proc == L"saeot_tests.exe" || proc == L"saeot_svc.exe" ||
                proc == L"saeot_helper32.exe" || proc == L"saeot_tray.exe" ||
                proc == L"saeot_cli.exe") {
                return TRUE;
            }

            if (saeot::IsMandatoryExcludedProcess(proc)) {
                return TRUE;
            }

            // For Microsoft Excel (excel.exe / excelcnv.exe), only spawn DeferredInitThread when
            // explicitly configured to v2.11.8 remote-injection mode; in Exclude or COM Add-in
            // (default) modes, DllMain returns immediately with zero background threads!
            if (saeot::IsExcelProcessName(proc)) {
                saeot::SharedControlHandle sh;
                const bool allowV2118 = sh.OpenExisting(true) && sh.IsValid() &&
                    (sh.GetExcelRenderMode() == saeot::kExcelRenderV2118);
                if (!allowV2118) {
                    return TRUE;
                }
            }

            // Fast command-line gate for non-rendering Chromium/CEF subprocesses (--type=gpu-process,
            // --type=utility, --type=crashpad-handler) so they never spawn an init thread!
            // Renderer (--type=renderer) and main GPU/CEF UI processes DO proceed and render in Safe Font-Only Mode.
            const wchar_t* cmdLine = GetCommandLineW();
            if (cmdLine && saeot::IsNonRenderingChromiumSubprocessCommandLine(cmdLine)) {
                return TRUE;
            }

            // NOTE: Never promote process-level DPI awareness inside DllMain (before wWinMain);
            // Chrome/Edge/Firefox/Electron/Qt set PerMonitorV2 dynamically in wWinMain().
            // Legacy GDI windows/dialogs are safely promoted per-window via thread-scoped hooks.

            HANDLE hThread = CreateThread(nullptr, 0, saeot::hook::DeferredInitThread, nullptr, 0, nullptr);
            if (hThread) {
                // Boost init thread priority so batched hook installation finishes (~2ms)
                // BEFORE fast-starting GUI apps (e.g. P4Merge/Qt/Win32 tools) paint their first frame!
                // Keep normal priority in Office Click-to-Run so App-V startup threads are never starved.
                if (!saeot::IsOfficeClickToRunAppProcessName(proc)) {
                    SetThreadPriority(hThread, THREAD_PRIORITY_HIGHEST);
                }
                CloseHandle(hThread);
            }
            break;
        }
        case DLL_PROCESS_DETACH: {
            if (lpReserved == nullptr) {
                // Dynamic FreeLibrary unload: cleanly remove hooks
                saeot::hook::ShutdownAllHooksInternal();
                saeot::hook::FreeHookTlsSlot();
            } else {
                // Process termination: only decrement telemetry safely (never write to read-only mapping!)
                auto& state = saeot::hook::GetHookState();
                state.shuttingDown.store(true);
                state.FlushTelemetryNow();
                if (state.shared.IsValid() && !state.shared.IsReadOnly() && state.registeredInShared.exchange(false)) {
                    InterlockedDecrement(&state.shared.Get()->activeHookedProcesses);
                }
            }
            break;
        }
    }
    return TRUE;
}
