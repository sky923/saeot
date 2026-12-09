#include "hook_state.h"
#include "gdi_hook.h"
#include "dwrite_hook.h"
#include "d2d_gdiplus_hook.h"
#include "titlebar_hook.h"

#include "saeot_hook_api.h"
#include <atomic>
#include <mutex>

namespace saeot::hook {

using FnLoadLibraryExW = HMODULE(WINAPI*)(LPCWSTR, HANDLE, DWORD);
static FnLoadLibraryExW g_origLoadLibraryExW = nullptr;
static void* g_targetLoadLibraryExW = nullptr;
static std::mutex g_lazyHookMutex;
static thread_local bool t_inLazyModuleHook = false;

static void TryInstallLazyModuleHooks() {
    if (t_inLazyModuleHook) return;
    t_inLazyModuleHook = true;
    {
        std::lock_guard<std::mutex> lock(g_lazyHookMutex);
        if (!IsScriptTextOutHookInstalled() && GetModuleHandleW(L"usp10.dll")) {
            InstallGdiHooks();
        }
        if (!IsDirectWriteHookInstalled() && GetModuleHandleW(L"dwrite.dll")) {
            InstallDirectWriteHooks();
        }
        if (!IsDirect2DHookInstalled() && GetModuleHandleW(L"d2d1.dll")) {
            InstallDirect2DHooks();
        }
        if (!IsGdiPlusHookInstalled() && GetModuleHandleW(L"gdiplus.dll")) {
            InstallGdiPlusHooks();
        }
    }
    t_inLazyModuleHook = false;
}

static HMODULE WINAPI Hook_LoadLibraryExW(LPCWSTR lpLibFileName, HANDLE hFile, DWORD dwFlags) {
    HMODULE hMod = g_origLoadLibraryExW(lpLibFileName, hFile, dwFlags);
    if (hMod && !t_inLazyModuleHook && !(dwFlags & (LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE))) {
        // Catch BOTH direct loads (LoadLibrary("dwrite.dll")) AND transitive dependency loads
        // (e.g., Qt platforms\qwindows.dll -> dwrite.dll, WPF wpfgfx -> dwrite.dll, WinForms -> gdiplus.dll)!
        // Fast path: once all 4 font modules are hooked, this is just 4 relaxed boolean checks (~2ns).
        const bool needHook =
            (!IsDirectWriteHookInstalled() && GetModuleHandleW(L"dwrite.dll") != nullptr) ||
            (!IsDirect2DHookInstalled()    && GetModuleHandleW(L"d2d1.dll")   != nullptr) ||
            (!IsGdiPlusHookInstalled()     && GetModuleHandleW(L"gdiplus.dll")!= nullptr) ||
            (!IsScriptTextOutHookInstalled() && GetModuleHandleW(L"usp10.dll")!= nullptr);
        if (needHook) {
            TryInstallLazyModuleHooks();
        }
    }
    return hMod;
}

static BOOL CALLBACK NotifyOwnProcessWindowFontRefresh(HWND hwnd, LPARAM lParam) {
    DWORD targetPid = static_cast<DWORD>(lParam);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == targetPid) {
        PostMessageW(hwnd, WM_SETTINGCHANGE, SPI_SETFONTSMOOTHING, 0);
        PostMessageW(hwnd, WM_SETTINGCHANGE, SPI_SETFONTSMOOTHINGTYPE, 0);
        PostMessageW(hwnd, WM_FONTCHANGE, 0, 0);
        if (IsWindowVisible(hwnd)) {
            RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME);
        }
    }
    return TRUE;
}

static void RefreshCurrentProcessFontCachesIfNeeded() {
    // When attaching lazily to an already-running Qt/WPF/Chromium/Electron/desktop process,
    // notify this process's own top-level & hidden message-only windows (e.g., Chromium's
    // gfx::SingletonHwnd & Qt's QWindowsContext) so stale pre-hook glyph caches flush immediately!
    const DWORD selfPid = GetCurrentProcessId();
    EnumWindows(NotifyOwnProcessWindowFontRefresh, static_cast<LPARAM>(selfPid));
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

static bool InitializeAllHooksInternal(bool standaloneMode) {
    auto& state = GetHookState();
    if (state.initialized.exchange(true)) {
        return true;
    }

    // Safety Check 1: Never activate in Windows Safe Mode!
    if (IsWindowsSafeMode()) {
        state.initialized.store(false);
        return false;
    }

    // Safety Check 2: Never hook mandatory excluded processes (unless explicitly called in standalone test mode)
    if (!standaloneMode) {
        std::wstring procName = GetCurrentProcessNameLower();
        SaeotConfig diskCfg{};
        std::vector<std::wstring> userExclusions;
        LoadConfigFromIni(GetDefaultConfigPath(), diskCfg, &userExclusions);
        if (IsProcessExcluded(procName, userExclusions)) {
            state.initialized.store(false);
            return false;
        }
    }

    if (!GetGlobalEngine().Initialize()) {
        state.initialized.store(false);
        return false;
    }

    if (!state.shared.OpenExisting(false)) {
        if (standaloneMode) {
            state.standaloneConfig = MakePresetConfig(kPresetMacOSSequoia);
            state.standaloneEnabled.store(true);
        }
    } else if (state.shared.IsValid() && !state.shared.IsReadOnly()) {
        if (!state.registeredInShared.exchange(true)) {
            InterlockedIncrement(&state.shared.Get()->activeHookedProcesses);
        }
    }

    if (MH_Initialize() != MH_OK) {
        state.initialized.store(false);
        return false;
    }

    InstallGdiHooks();
    InstallDirectWriteHooks();
    InstallDirect2DHooks();
    InstallGdiPlusHooks();
    InstallTitlebarHooks();

    // Hook LoadLibraryExW in kernelbase.dll / kernel32.dll to catch late-loaded dwrite/d2d1/gdiplus
    HMODULE hKernelBase = GetModuleHandleW(L"kernelbase.dll");
    if (!hKernelBase) hKernelBase = GetModuleHandleW(L"kernel32.dll");
    if (hKernelBase) {
        g_targetLoadLibraryExW = reinterpret_cast<void*>(GetProcAddress(hKernelBase, "LoadLibraryExW"));
        if (g_targetLoadLibraryExW) {
            if (MH_CreateHook(g_targetLoadLibraryExW, reinterpret_cast<void*>(&Hook_LoadLibraryExW),
                              reinterpret_cast<void**>(&g_origLoadLibraryExW)) == MH_OK) {
                MH_EnableHook(g_targetLoadLibraryExW);
            }
        }
    }

    state.SyncEngineConfig();
    if (!standaloneMode) {
        RefreshCurrentProcessTitlebars();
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

    if (g_targetLoadLibraryExW) {
        MH_DisableHook(g_targetLoadLibraryExW);
        MH_RemoveHook(g_targetLoadLibraryExW);
        g_targetLoadLibraryExW = nullptr;
    }

    UninstallTitlebarHooks();
    UninstallGdiPlusHooks();
    UninstallDirect2DHooks();
    UninstallDirectWriteHooks();
    UninstallGdiHooks();

    MH_Uninitialize();

    state.FlushTelemetryNow();
    if (state.shared.IsValid() && !state.shared.IsReadOnly() && state.registeredInShared.exchange(false)) {
        InterlockedDecrement(&state.shared.Get()->activeHookedProcesses);
    }
    state.shared.Close();
    GetGlobalEngine().Shutdown();
}

static DWORD WINAPI DeferredInitThread(LPVOID) {
    // Runs outside DllMain loader lock to avoid deadlocks
    InitializeAllHooksInternal(false);
    return 0;
}

} // namespace saeot::hook

// ============================================================================
// Exported C API for Service Injection, WH_CBT Hooking, and Automated Tests
// ============================================================================
extern "C" {

__declspec(dllexport) BOOL WINAPI SaeotHookInit(BOOL standaloneMode) {
    return saeot::hook::InitializeAllHooksInternal(standaloneMode != FALSE) ? TRUE : FALSE;
}

__declspec(dllexport) void WINAPI SaeotHookShutdown() {
    saeot::hook::ShutdownAllHooksInternal();
}

__declspec(dllexport) void WINAPI SaeotSetStandaloneActive(BOOL active) {
    saeot::hook::GetHookState().standaloneEnabled.store(active != FALSE, std::memory_order_release);
}

__declspec(dllexport) BOOL WINAPI SaeotIsCircuitBroken() {
    return saeot::hook::GetHookState().processCircuitBroken.load(std::memory_order_acquire) ? TRUE : FALSE;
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

            HANDLE hThread = CreateThread(nullptr, 0, saeot::hook::DeferredInitThread, nullptr, 0, nullptr);
            if (hThread) {
                CloseHandle(hThread);
            }
            break;
        }
        case DLL_PROCESS_DETACH: {
            if (lpReserved == nullptr) {
                // Dynamic FreeLibrary unload: cleanly remove hooks
                saeot::hook::ShutdownAllHooksInternal();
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
