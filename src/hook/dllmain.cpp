#include "hook_state.h"
#include "gdi_hook.h"
#include "dwrite_hook.h"
#include "chromium_pua_hook.h"
#include "d2d_gdiplus_hook.h"
#include "freetype_hook.h"
#include "titlebar_hook.h"
#include "tsf_subword_hook.h"
#include "process_hook.h"
#include "psreadline_hook.h"
#include "../common/saeot_diag.h"
#include "../common/saeot_font_sub.h"
#include "../common/saeot_perf_ipc.h"
#include "../common/saeot_process_probe.h"

#include "saeot_hook_api.h"
#include <atomic>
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

static void ResolveNtdllLoaderLockApisOnce() noexcept {
    if (g_pLdrLockLoaderLock && g_pLdrUnlockLoaderLock) return;
    if (HMODULE hNtdll = GetModuleHandleW(L"ntdll.dll")) {
        if (!g_pLdrLockLoaderLock) {
            g_pLdrLockLoaderLock = reinterpret_cast<FnLdrLockLoaderLock>(GetProcAddress(hNtdll, "LdrLockLoaderLock"));
        }
        if (!g_pLdrUnlockLoaderLock) {
            g_pLdrUnlockLoaderLock = reinterpret_cast<FnLdrUnlockLoaderLock>(GetProcAddress(hNtdll, "LdrUnlockLoaderLock"));
        }
    }
}

static void WaitForLoaderLockDrain() noexcept {
    WaitForOsLoaderLockDrain();
}

static uint64_t QueryCurrentProcessUptimeMs() noexcept {
    FILETIME ftCreate{}, ftExit{}, ftKernel{}, ftUser{};
    if (!GetProcessTimes(GetCurrentProcess(), &ftCreate, &ftExit, &ftKernel, &ftUser)) {
        return 0ULL;
    }
    FILETIME ftNow{};
    GetSystemTimeAsFileTime(&ftNow);
    ULARGE_INTEGER c{}, n{};
    c.LowPart = ftCreate.dwLowDateTime;
    c.HighPart = ftCreate.dwHighDateTime;
    n.LowPart = ftNow.dwLowDateTime;
    n.HighPart = ftNow.dwHighDateTime;
    return (n.QuadPart >= c.QuadPart) ? ((n.QuadPart - c.QuadPart) / 10000ULL) : 0ULL;
}

static void QueueDeferredLazyHookWorker() noexcept;

static bool IsCurrentProcessCygwinMsysTerminal() noexcept {
    return IsCygwinMsysTerminalProcessName(GetCurrentProcessNameLower()) ||
           GetModuleHandleW(L"msys-2.0.dll") != nullptr ||
           GetModuleHandleW(L"cygwin1.dll") != nullptr;
}

static bool AnyLazyFontModuleNeedsHook() noexcept {
    const bool cygwinMsysTerm = IsCurrentProcessCygwinMsysTerminal();
    const bool allowD2D = !IsCurrentProcessSafeFontOnlyUi() &&
                          !IsCurrentProcessOfficeClickToRun() &&
                          !IsCurrentProcessWindowsShellXamlHost() &&
                          !cygwinMsysTerm;
    return
        (!IsDirectWriteHookInstalled()     && GetModuleHandleW(L"dwrite.dll")     != nullptr) ||
        (!IsDirectWriteCoreHookInstalled() && GetModuleHandleW(L"DWriteCore.dll") != nullptr) ||
        (allowD2D && !IsDirect2DHookInstalled() && GetModuleHandleW(L"d2d1.dll")  != nullptr) ||
        (!cygwinMsysTerm && !IsGdiPlusHookInstalled() && GetModuleHandleW(L"gdiplus.dll") != nullptr) ||
        (!IsExternalFreeTypeHookInstalled() && IsExternalFreeTypeModuleLoaded()) ||
        (!IsScriptTextOutHookInstalled()   && GetModuleHandleW(L"usp10.dll")      != nullptr) ||
        (!IsThemeSysFontHookInstalled()    && GetModuleHandleW(L"uxtheme.dll")    != nullptr) ||
        (!IsChromiumRenderTextPuaHookInstalled() && IsChromiumRenderTextHostModuleLoaded());
}

static void RefreshCurrentProcessFontCachesIfNeeded();

static void TryInstallLazyModuleHooks(bool nonBlocking) {
    if (IsHookProcessTerminating()) return;
    if (GetHookTlsFlag(HookTlsFlag::InLazyModuleHook)) return;
    auto& state = GetHookState();
    if (!state.initialized.load(std::memory_order_acquire) || state.shuttingDown.load(std::memory_order_acquire)) {
        return;
    }

    struct ScopedLazyFlagGuard {
        ScopedLazyFlagGuard() noexcept { SetHookTlsFlag(HookTlsFlag::InLazyModuleHook, true); }
        ~ScopedLazyFlagGuard() noexcept { SetHookTlsFlag(HookTlsFlag::InLazyModuleHook, false); }
    } lazyFlagGuard;

    bool queuedAny = false;
    {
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

        if (state.shuttingDown.load(std::memory_order_acquire) || IsHookProcessTerminating()) {
            return;
        }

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
        const bool cygwinMsysTerm = IsCurrentProcessCygwinMsysTerminal();
        if (!IsCurrentProcessSafeFontOnlyUi() &&
            !IsCurrentProcessOfficeClickToRun() &&
            !IsCurrentProcessWindowsShellXamlHost() &&
            !cygwinMsysTerm &&
            !IsDirect2DHookInstalled() && GetModuleHandleW(L"d2d1.dll")) {
            RetainHookedModuleRef(L"d2d1.dll");
            InstallDirect2DHooks();
            queuedAny = true;
        }
        if (!cygwinMsysTerm && !IsGdiPlusHookInstalled() && GetModuleHandleW(L"gdiplus.dll")) {
            RetainHookedModuleRef(L"gdiplus.dll");
            InstallGdiPlusHooks();
            queuedAny = true;
        }
        if (!IsExternalFreeTypeHookInstalled()) {
            if (const wchar_t* extFtMod = FindLoadedExternalFreeTypeModuleName()) {
                RetainHookedModuleRef(extFtMod);
                if (InstallExternalFreeTypeHooks()) {
                    queuedAny = true;
                }
            }
        }
        InvalidateRuntimeEngineCache();
    } // Strictly release g_lazyHookMutex BEFORE WaitForLoaderLockDrain() & MH_ApplyQueued() (SuspendThread)!

    if (queuedAny && !IsHookProcessTerminating() && !state.shuttingDown.load(std::memory_order_acquire)) {
        WaitForLoaderLockDrain();
        if (!IsHookProcessTerminating() && !state.shuttingDown.load(std::memory_order_acquire)) {
            MH_ApplyQueued();
        }
    }
    if (!IsHookProcessTerminating() && !state.shuttingDown.load(std::memory_order_acquire) &&
        !IsChromiumRenderTextPuaHookInstalled() && IsChromiumRenderTextHostModuleLoaded()) {
        InstallChromiumRenderTextPuaHook();
    }

    // When DirectWrite / Direct2D / GDI+ / Uniscribe hooks attach lazily AFTER startup
    // (e.g. Office Click-to-Run delay-loading dwrite.dll/d2d1.dll), flush stale pre-hook
    // glyph caches so visible windows repaint immediately with FreeType rendering!
    if (queuedAny && !IsHookProcessTerminating() && !state.shuttingDown.load(std::memory_order_acquire) &&
        !state.isStandaloneMode.load(std::memory_order_acquire)) {
        RefreshCurrentProcessFontCachesIfNeeded();
    }
}

static DWORD WINAPI LdrDeferredLazyHookWorker(LPVOID) {
    if (IsHookProcessTerminating()) {
        g_ldrWorkItemQueued.store(false, std::memory_order_release);
        return 0;
    }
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
    if (IsHookProcessTerminating()) return;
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

    // Only queue a deferred worker when the newly-loaded DLL actually still needs hooking!
    // Prevents spurious worker spawns under loader lock when e.g. usp10.dll loads at t~570ms
    // in Excel while ScriptTextOut is ALREADY hooked via gdi32full.dll, or d2d1.dll loads in
    // Office Click-to-Run / Safe Font-Only processes where Direct2D hooks are intentionally skipped.
    bool needLazyHook = false;
    if (isChromiumBrowserDll) {
        needLazyHook = !IsCurrentProcessInteractiveUiChromiumUtility() && !IsChromiumRenderTextPuaHookInstalled();
    } else if (eqI(L"dwrite.dll")) {
        needLazyHook = !IsDirectWriteHookInstalled();
    } else if (eqI(L"dwritecore.dll")) {
        needLazyHook = !IsDirectWriteCoreHookInstalled();
    } else if (eqI(L"d2d1.dll")) {
        needLazyHook = !IsCurrentProcessSafeFontOnlyUi() &&
                       !IsCurrentProcessOfficeClickToRun() &&
                       !IsCurrentProcessWindowsShellXamlHost() &&
                       !IsDirect2DHookInstalled();
    } else if (eqI(L"gdiplus.dll")) {
        needLazyHook = !IsGdiPlusHookInstalled();
    } else if (eqI(L"freetype.dll") || eqI(L"freetype6.dll") ||
               eqI(L"libfreetype-6.dll") || eqI(L"libfreetype.dll")) {
        needLazyHook = !IsExternalFreeTypeHookInstalled();
    } else if (eqI(L"usp10.dll")) {
        needLazyHook = !IsScriptTextOutHookInstalled();
    } else if (eqI(L"uxtheme.dll")) {
        needLazyHook = !IsThemeSysFontHookInstalled();
    }
    if (needLazyHook && GetLoadLibraryDepth() == 0) {
        QueueDeferredLazyHookWorker();
    }
}

static HMODULE WINAPI Hook_LoadLibraryExW(LPCWSTR lpLibFileName, HANDLE hFile, DWORD dwFlags) {
    if (IsHookProcessTerminating()) {
        return g_origLoadLibraryExW(lpLibFileName, hFile, dwFlags);
    }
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
        !IsHookProcessTerminating() &&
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
        // Purely asynchronous PostMessageW flush (ZERO synchronous SendMessageTimeoutW re-entrancy!):
        // evicts cached NetUI Ribbon, Formula Bar, Document Recovery & EXCEL7 Grid offscreen bitmaps.
        PostMessageW(child, WM_FONTCHANGE, 0, 0);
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
            // In Office Click-to-Run, we attach strictly AFTER the genuine Office main frame
            // (XLMAIN/OpusApp/PPTFrameClass/etc.) is visible, WM_NULL-responsive (idle pump),
            // and settled (>= 450ms post-visible & >= 1000ms uptime). Performing a 100%
            // asynchronous PostMessageW cache flush on genuine visible Office frames immediately
            // repaints 100% of Titlebar, Ribbon, Formula Bar, Headers, Cells & Status Bar in
            // uniform macOS FreeType — eliminating v2.11.7's partial-update tiles with ZERO
            // synchronous SendMessageTimeoutW re-entrancy risk!
            if (!IsWindowVisible(hwnd)) return TRUE;
            wchar_t cls[64]{};
            if (GetClassNameW(hwnd, cls, _countof(cls)) <= 0) {
                return TRUE;
            }
            if (_wcsicmp(cls, L"MsoSplash") == 0 ||
                _wcsicmp(cls, L"MSO_BORDEREFFECT_WINDOW_CLASS") == 0 ||
                _wcsicmp(cls, L"NUIDialog") == 0) {
                return TRUE;
            }
            if (IsOfficeMainFrameWindowClass(cls)) {
                PostMessageW(hwnd, WM_FONTCHANGE, 0, 0);
                PostMessageW(hwnd, WM_THEMECHANGED, 0, 0);
                PostMessageW(hwnd, WM_SYSCOLORCHANGE, 0, 0);
                EnumChildWindows(hwnd, NotifyOfficeChildFontCacheFlush, 0);
                SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                    SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                    SWP_FRAMECHANGED | SWP_ASYNCWINDOWPOS);
                RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
            } else {
                RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
            }
            return TRUE;
        }
        if (IsCurrentProcessCygwinMsysTerminal()) {
            // Cygwin/MSYS2 terminals (mintty.exe): never post WM_SETTINGCHANGE/WM_FONTCHANGE
            // (which triggers win_reconfig() font rebuilds / SIGWINCH stalls); a pure async
            // client invalidate repaints terminal cells with FreeType immediately and safely.
            if (IsWindowVisible(hwnd)) {
                RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE);
            }
            return TRUE;
        }
        PostMessageW(hwnd, WM_SETTINGCHANGE, SPI_SETFONTSMOOTHING, 0);
        PostMessageW(hwnd, WM_SETTINGCHANGE, SPI_SETFONTSMOOTHINGTYPE, 0);
        PostMessageW(hwnd, WM_FONTCHANGE, 0, 0);
        if (IsWindowVisible(hwnd)) {
            const UINT rdwFlags = IsCurrentProcessSafeFontOnlyUi()
                ? (RDW_INVALIDATE | RDW_ALLCHILDREN)
                : (RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
            RedrawWindow(hwnd, nullptr, nullptr, rdwFlags);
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
    if (!isOfficeC2r && !IsCurrentProcessCygwinMsysTerminal()) {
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

static bool InitializeAllHooksInternal(bool standaloneMode) {
    if (IsHookProcessTerminating()) {
        return false;
    }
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
    // or saeot_tray.exe explicitly opting into self-rendering via General.ApplyToTray)
    std::vector<std::wstring> userExclusions;
    std::wstring procName = GetCurrentProcessNameLower();
    const bool isSelfTray = (procName == L"saeot_tray.exe");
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
            if (IsProcessExcluded(procName, userExclusions) ||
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
    // Windows 11 modern XAML/UWP system shell & Settings hosts (SystemSettings.exe, ApplicationFrameHost.exe,
    // ShellHost.exe, ShellExperienceHost.exe, StartMenuExperienceHost.exe, SearchHost.exe, TextInputHost.exe):
    // XAML text already flows through DirectWrite (CreateGlyphRunAnalysis + CreateRenderingParams + dlig guard).
    // Skipping Direct2D DXGI runtime hooks, inline LoadLibraryExW (relying cleanly on LdrRegisterDllNotification),
    // CreateProcess APC, and Win32 Titlebar overlays eliminates Display Settings / SettingsHandlers_Display.dll
    // hangs across dual/triple/quad+ mixed-DPI monitors while keeping macOS DirectWrite/GDI/GDI+ rendering 100% active!
    const bool winShellXamlHost  = !standaloneMode && IsCurrentProcessWindowsShellXamlHost();
    const bool officeClickToRun  = !standaloneMode && IsCurrentProcessOfficeClickToRun();
    const bool cygwinMsysTerm    = !standaloneMode && IsCurrentProcessCygwinMsysTerminal();
    const bool isWindowsTerm     = !standaloneMode && IsWindowsTerminalProcessName(procName);
    const bool chromiumUiUtility = !standaloneMode && IsCurrentProcessInteractiveUiChromiumUtility();

    // Ultra-lightweight Console-Only Mode for interactive PowerShell sessions (`powershell.exe` & `pwsh.exe`):
    // Skips FreeType engine and all GDI/DirectWrite/D2D/GDI+/Titlebar/TSF/Process/LoadLibraryExW
    // hooks; installs ONLY the 5 tiny kernelbase console hooks fixing PSReadLine 2.0.0 symbol drift
    // and PSReadLine 2.0.0 / 2.4.5+ NFD caret drift in Windows Terminal (0ms impact, auto no-op when inactive).
    const bool psConsoleOnly = !standaloneMode && IsPowerShellConsoleCompatProcessName(procName);
    if (psConsoleOnly) {
        const wchar_t* psCmd = GetCommandLineW();
        if (!psCmd || !IsInteractiveWinPowerShellCommandLine(psCmd)) {
            if (state.shared.IsValid() && !state.shared.IsReadOnly() && state.registeredInShared.exchange(false)) {
                InterlockedDecrement(&state.shared.Get()->activeHookedProcesses);
            }
            state.shared.Close();
            state.initialized.store(false);
            return false;
        }
        WaitForLoaderLockDrain();
        if (IsHookProcessTerminating()) {
            state.initialized.store(false);
            return false;
        }
        MH_STATUS mhInit = MH_Initialize();
        if (mhInit != MH_OK) {
            if (state.shared.IsValid() && !state.shared.IsReadOnly() && state.registeredInShared.exchange(false)) {
                InterlockedDecrement(&state.shared.Get()->activeHookedProcesses);
            }
            state.shared.Close();
            state.initialized.store(false);
            return false;
        }
        const bool psrlOk = InstallPsReadLineConsoleHooks();
        MH_STATUS mhApply = psrlOk ? MH_ApplyQueued() : MH_ERROR_NOT_CREATED;
        if (mhApply != MH_OK) {
            UninstallWindowsTerminalNfdInputHook();
    UninstallPsReadLineConsoleHooks();
            MH_Uninitialize();
            if (state.shared.IsValid() && !state.shared.IsReadOnly() && state.registeredInShared.exchange(false)) {
                InterlockedDecrement(&state.shared.Get()->activeHookedProcesses);
            }
            state.shared.Close();
            state.initialized.store(false);
            return false;
        }
        DiagEvent okEv{};
        okEv.level    = DiagLevel::Info;
        okEv.category = L"HOOK_INIT";
        okEv.event    = L"hook_init_ok";
        okEv.site     = L"InitializeAllHooksInternal";
        okEv.detail   = L"Hooks active: psConsoleOnly=1, psreadline=1";
        LogDiagEvent(okEv, state.shared.IsValid() ? &state.shared : nullptr);
        PerfTelemetryEnsureRegistered(kPerfModeConsoleOnly);
        return true;
    }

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

    // Ensure our own LoadLibraryW("saeot_hook*.dll") thread and any concurrent Office App-V/C2R
    // delay-loads have completely exited ntdll!LdrpLoaderLock BEFORE we probe DirectWrite factories
    // or freeze host threads inside MinHook MH_ApplyQueued()!
    if (!standaloneMode) {
        WaitForLoaderLockDrain();
        if (IsHookProcessTerminating()) {
            state.initialized.store(false);
            return false;
        }
    }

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
    if (!safeFontOnly && !officeClickToRun && !winShellXamlHost && !cygwinMsysTerm) RetainHookedModuleRef(L"d2d1.dll");
    if (!cygwinMsysTerm) RetainHookedModuleRef(L"gdiplus.dll");
    if (const wchar_t* extFtMod = FindLoadedExternalFreeTypeModuleName()) {
        RetainHookedModuleRef(extFtMod);
    }
    bool gdiOk = InstallGdiHooks();
    bool dwOk  = InstallDirectWriteHooks();
    bool d2dOk = (safeFontOnly || officeClickToRun || winShellXamlHost || cygwinMsysTerm) ? false : InstallDirect2DHooks();
    bool gpOk  = cygwinMsysTerm ? false : InstallGdiPlusHooks();
    bool ftOk  = InstallExternalFreeTypeHooks();
    bool tbOk  = (safeFontOnly || officeClickToRun || winShellXamlHost) ? false : InstallTitlebarHooks();
    bool tsfOk = standaloneMode ? false : InstallTsfSubwordHook(tbOk);
    bool prOk  = (isSelfTray || safeFontOnly || officeClickToRun || winShellXamlHost || cygwinMsysTerm || chromiumUiUtility) ? false : InstallProcessHooks(userExclusions);
    bool wtOk  = isWindowsTerm ? InstallWindowsTerminalNfdInputHook() : false;

    // Hook LoadLibraryExW in kernelbase.dll / kernel32.dll to catch late-loaded dwrite/dwritecore/d2d1/gdiplus.
    // Skip in Safe Font-Only GPU/CEF suites (NVIDIA App loads 19+ plugins concurrently during startup),
    // Office Click-to-Run / App-V, Cygwin/MSYS2 terminals (mintty.exe), and Windows 11 XAML Settings/Shell hosts;
    // ntdll!LdrRegisterDllNotification catches every delay-loaded DLL outside LdrpLoaderLock with zero contention!
    if (!safeFontOnly && !officeClickToRun && !winShellXamlHost && !cygwinMsysTerm) {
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

    // Drain ntdll!LdrpLoaderLock once more right before MinHook freezes host threads so no thread
    // is suspended mid-LdrLoadDll / mid-DllMain!
    if (!standaloneMode) {
        WaitForLoaderLockDrain();
        if (IsHookProcessTerminating()) {
            return false;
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
                        L", extft=" + (ftOk ? L"1" : L"0") +
                        L", titlebar=" + (tbOk ? L"1" : L"0") +
                        L", tsf=" + (tsfOk ? L"1" : L"0") +
                        L", proc=" + (prOk ? L"1" : L"0") +
                        L", wtNfd=" + (wtOk ? L"1" : L"0") +
                        L", msysTerm=" + (cygwinMsysTerm ? L"1" : L"0") +
                        L", safeFontOnly=" + (safeFontOnly ? L"1" : L"0") +
                        L", winShellXaml=" + (winShellXamlHost ? L"1" : L"0") +
                        L", officeC2r=" + (officeClickToRun ? L"1" : L"0") +
                        L", chromiumUiUtil=" + (chromiumUiUtility ? L"1" : L"0");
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
    if (!standaloneMode && !chromiumUiUtility) {
        InstallChromiumRenderTextPuaHook();
    }

    state.SyncEngineConfig();
    if (!standaloneMode) {
        PerfHookModeTag perfMode = kPerfModeFull;
        if (isSelfTray)            perfMode = kPerfModeSelfTray;
        else if (winShellXamlHost) perfMode = kPerfModeShellXamlSafe;
        else if (officeClickToRun) perfMode = kPerfModeOfficeC2R;
        else if (safeFontOnly)     perfMode = kPerfModeSafeFontOnly;
        else if (ftOk)             perfMode = kPerfModeExternalFreeType;
        PerfTelemetryEnsureRegistered(perfMode);
    }
    if (!standaloneMode) {
        if (!safeFontOnly && !officeClickToRun && !winShellXamlHost) {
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

    UninstallWindowsTerminalNfdInputHook();
    UninstallPsReadLineConsoleHooks();
    UninstallProcessHooks();
    UninstallTsfSubwordHook();
    UninstallTitlebarHooks();
    UninstallExternalFreeTypeHooks();
    UninstallGdiPlusHooks();
    UninstallChromiumRenderTextPuaHook();
    UninstallDirect2DHooks();
    UninstallDirectWriteHooks();
    UninstallGdiHooks();

    MH_Uninitialize();
    ReleaseRetainedHookedModuleRefs();

    state.FlushTelemetryNow();
    PerfTelemetryUnregisterCurrentProcess();
    if (state.shared.IsValid() && !state.shared.IsReadOnly() && state.registeredInShared.exchange(false)) {
        InterlockedDecrement(&state.shared.Get()->activeHookedProcesses);
    }
    state.shared.Close();
    GetGlobalEngine().Shutdown();
}

static void SafeInitializeAllHooks(bool standaloneMode) noexcept {
    __try {
        InitializeAllHooksInternal(standaloneMode);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        GetHookState().RecordFaultAndTripBreaker(L"DeferredInitThread", GetExceptionCode());
    }
}

static void SafeRefreshCurrentProcessFontCaches() noexcept {
    __try {
        RefreshCurrentProcessFontCachesIfNeeded();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

static bool HasVisibleOfficeMainFrameInCurrentProcess() noexcept {
    struct Ctx { DWORD pid; bool found; };
    Ctx ctx{ GetCurrentProcessId(), false };
    EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        auto* c = reinterpret_cast<Ctx*>(lp);
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid != c->pid || !IsWindowVisible(hwnd)) return TRUE;
        wchar_t cls[64]{};
        if (GetClassNameW(hwnd, cls, _countof(cls)) > 0 && IsOfficeMainFrameWindowClass(cls)) {
            c->found = true;
            return FALSE;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));
    return ctx.found;
}

static DWORD WINAPI DeferredInitThread(LPVOID) {
    // Runs outside DllMain loader lock to avoid deadlocks; SEH barrier prevents any unexpected
    // early-startup exception from terminating the host application.
    const bool officeC2r = IsCurrentProcessOfficeClickToRun();
    const bool hadVisibleOfficeFrameBeforeInit = officeC2r && HasVisibleOfficeMainFrameInCurrentProcess();
    SafeInitializeAllHooks(false);

    // In Office Click-to-Run apps:
    // 1. Self-heal any poisoned %APPDATA%\Microsoft\Office\fbc*.tmp AFTER hooks & initial repaint
    //    have already fired (0ms impact on Frame #1 / visible font transition).
    // 2. When we attached AFTER a visible Office frame already existed (Post-Visible fallback /
    //    woken Startup Boost / already-open document), perform one gentle 180ms follow-up async
    //    PostMessageW flush so any late-arriving task pane / recovery pane / chart also repaints
    //    uniformly. When we attached Pre-Frame-1 (hidden XLMAIN), Frame #1 ALREADY renders 100%
    //    natively through our active FreeType hooks with 0ms delay and zero redundant flicker!
    auto& state = GetHookState();
    if (!IsHookProcessTerminating() &&
        officeC2r &&
        state.initialized.load(std::memory_order_acquire) &&
        !state.shuttingDown.load(std::memory_order_acquire) &&
        !state.processCircuitBroken.load(std::memory_order_acquire))
    {
        PurgeCorruptedOfficeFontBitmapCaches();
        const bool hadVisibleOfficeFrame =
            hadVisibleOfficeFrameBeforeInit || HasVisibleOfficeMainFrameInCurrentProcess();
        if (hadVisibleOfficeFrame) {
            Sleep(180);
            if (!IsHookProcessTerminating() &&
                state.initialized.load(std::memory_order_acquire) &&
                !state.shuttingDown.load(std::memory_order_acquire) &&
                !state.processCircuitBroken.load(std::memory_order_acquire))
            {
                SafeRefreshCurrentProcessFontCaches();
            }
        }
    }
    return 0;
}

} // namespace saeot::hook

// ============================================================================
// Exported C API for Service Injection, WH_CBT Hooking, and Automated Tests
// ============================================================================
extern "C" {

#if !defined(_WIN64)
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

            // Fast command-line gate for non-rendering Chromium/CEF subprocesses (--type=gpu-process,
            // --type=utility, --type=crashpad-handler) so they never spawn an init thread!
            // Renderer (--type=renderer) and main GPU/CEF UI processes DO proceed and render in Safe Font-Only Mode.
            const wchar_t* cmdLine = GetCommandLineW();
            if (cmdLine && saeot::IsNonRenderingChromiumSubprocessCommandLine(cmdLine)) {
                return TRUE;
            }
            if (saeot::IsPowerShellConsoleCompatProcessName(proc) &&
                (!cmdLine || !saeot::IsInteractiveWinPowerShellCommandLine(cmdLine))) {
                return TRUE;
            }

            // NOTE: Never promote process-level DPI awareness inside DllMain (before wWinMain);
            // Chrome/Edge/Firefox/Electron/Qt set PerMonitorV2 dynamically in wWinMain().
            // Legacy GDI windows/dialogs are safely promoted per-window via thread-scoped hooks.

            HANDLE hThread = CreateThread(nullptr, 0, saeot::hook::DeferredInitThread, nullptr, 0, nullptr);
            if (hThread) {
                // Boost init thread priority so batched hook installation finishes (~2-4ms)
                // immediately on attach. In Office Click-to-Run we attach strictly post-visible
                // after WM_NULL idle, so ABOVE_NORMAL snaps fonts on the very next frame cleanly.
                SetThreadPriority(hThread,
                    (saeot::IsOfficeClickToRunAppProcessName(proc) || saeot::IsGpuOverlayOrCefUiProcessName(proc))
                        ? THREAD_PRIORITY_ABOVE_NORMAL : THREAD_PRIORITY_HIGHEST);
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
                // CRITICAL SHUTDOWN SAFETY (Excel / Office LdrShutdownProcess UAF fix):
                // Set the trivially-destructible termination sentinel FIRST so every still-patched
                // hook immediately passes straight through to the original OS API with ZERO mutex,
                // unordered_map, TLS, or HookRuntimeState access even AFTER MSVC CRT _cexit() runs
                // and destroys this DLL's C++ globals ahead of mso.dll / oart.dll / gdiplus.dll!
                saeot::hook::MarkHookProcessTerminating();
                auto& state = saeot::hook::GetHookState();
                state.shuttingDown.store(true, std::memory_order_release);
                state.FlushTelemetryNow();
                saeot::PerfTelemetryUnregisterCurrentProcess();
                if (state.shared.IsValid() && !state.shared.IsReadOnly() && state.registeredInShared.exchange(false)) {
                    InterlockedDecrement(&state.shared.Get()->activeHookedProcesses);
                }
            }
            break;
        }
    }
    return TRUE;
}
