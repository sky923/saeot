// 32-bit (x86 / WoW64) companion helper for saeot_svc.exe
// Handles injecting saeot_hook32.dll into 32-bit Windows apps and installing 32-bit WH_CBT hook.
#include "injector.h"
#include "../common/saeot_shared.h"
#include "../common/saeot_safety.h"

#include <windows.h>
#include <shellapi.h>
#include <string>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    if (saeot::IsWindowsSafeMode()) return 0;

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv || argc < 3) {
        if (argv) LocalFree(argv);
        return 1;
    }

    int rc = 0;
    std::wstring mode = argv[1];

    if (mode == L"--inject" && argc >= 4) {
        DWORD pid = static_cast<DWORD>(_wtoi(argv[2]));
        std::wstring dllPath = argv[3];
        saeot::svc::InjectOutcome outcome = saeot::svc::InjectOutcome::Failed;
        bool ok = saeot::svc::InjectDllSameArch(pid, dllPath, nullptr, &outcome);
        if (ok || outcome == saeot::svc::InjectOutcome::Succeeded) {
            rc = static_cast<int>(saeot::svc::kHelper32ExitOk);
        } else if (outcome == saeot::svc::InjectOutcome::TargetExited) {
            rc = static_cast<int>(saeot::svc::kHelper32ExitTargetExited);
        } else if (outcome == saeot::svc::InjectOutcome::SandboxProtected) {
            rc = static_cast<int>(saeot::svc::kHelper32ExitSandboxProtected);
        } else if (outcome == saeot::svc::InjectOutcome::LoaderLockTimeout) {
            rc = static_cast<int>(saeot::svc::kHelper32ExitLoaderLockTimeout);
        } else if (outcome == saeot::svc::InjectOutcome::Deferred) {
            rc = static_cast<int>(saeot::svc::kHelper32ExitDeferred);
        } else if (outcome == saeot::svc::InjectOutcome::LoadLibraryRejected) {
            rc = static_cast<int>(saeot::svc::kHelper32ExitLoadLibraryRejected);
        } else {
            rc = static_cast<int>(saeot::svc::kHelper32ExitFailed);
        }
    } else if (mode == L"--cbt-daemon" && argc >= 3) {
        std::wstring dllPath = argv[2];
        HMODULE hMod = LoadLibraryW(dllPath.c_str());
        if (!hMod) {
            LocalFree(argv);
            return 3;
        }
        auto pCbt = reinterpret_cast<HOOKPROC>(GetProcAddress(hMod, "SaeotCbtHookProc"));
        HHOOK hHook = pCbt ? SetWindowsHookExW(WH_CBT, pCbt, hMod, 0) : nullptr;
        if (!hHook) {
            FreeLibrary(hMod);
            LocalFree(argv);
            return 4;
        }

        saeot::SharedControlHandle shared;
        shared.OpenExisting(true);

        MSG msg{};
        while (true) {
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) goto done;
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            if (shared.IsValid() && !shared.IsRenderingActive()) {
                break;
            }
            Sleep(150);
        }
    done:
        UnhookWindowsHookEx(hHook);
        FreeLibrary(hMod);
    }

    LocalFree(argv);
    return rc;
}
