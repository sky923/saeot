#include "pch.h"
#include "App.xaml.h"
#include "TrayBackend.h"
#include "../setup/setup_core.h"
#include "../common/saeot_shared.h"
#include "../common/saeot_safety.h"
#include "../common/saeot_config.h"
#include "../common/saeot_i18n.h"

#include <cstring>
#include <cwchar>

namespace saeot::ui {

static LaunchModeConfig g_launchCfg{};

LaunchModeConfig& GetLaunchConfig() noexcept {
    return g_launchCfg;
}

} // namespace saeot::ui

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR lpCmdLine, int) {
    using namespace saeot;
    using namespace saeot::ui;

    g_launchCfg = {};
    g_launchCfg.hInst = hInstance;

    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; i < argc; ++i) {
        if (!argv[i]) continue;
        if (_wcsicmp(argv[i], L"--setup-wizard") == 0) {
            g_launchCfg.isSetupWizard = true;
        } else if (_wcsicmp(argv[i], L"--preview") == 0) {
            g_launchCfg.openPreview = true;
        } else if (_wcsicmp(argv[i], L"--standalone-preview") == 0) {
            g_launchCfg.openPreview = true;
            g_launchCfg.standalonePreview = true;
        } else if (_wcsicmp(argv[i], L"--fontsub") == 0 || _wcsicmp(argv[i], L"--page=fontsub") == 0) {
            g_launchCfg.openPreview = true;
            g_launchCfg.initialPage = UiNavPage::FontSubstitution;
        } else if (_wcsicmp(argv[i], L"--macinput") == 0 || _wcsicmp(argv[i], L"--page=macinput") == 0) {
            g_launchCfg.openPreview = true;
            g_launchCfg.initialPage = UiNavPage::MacInput;
        } else if (_wcsicmp(argv[i], L"--system") == 0 || _wcsicmp(argv[i], L"--page=system") == 0) {
            g_launchCfg.openPreview = true;
            g_launchCfg.initialPage = UiNavPage::SystemSettings;
        } else if (_wcsicmp(argv[i], L"--page=rendering") == 0) {
            g_launchCfg.openPreview = true;
            g_launchCfg.initialPage = UiNavPage::Rendering;
        } else if (_wcsicmp(argv[i], L"--page=ebdt") == 0) {
            g_launchCfg.openPreview = true;
            g_launchCfg.initialPage = UiNavPage::EbdtMirrors;
        } else if (_wcsicmp(argv[i], L"--page=diagnostics") == 0) {
            g_launchCfg.openPreview = true;
            g_launchCfg.initialPage = UiNavPage::Diagnostics;
        } else if (_wcsicmp(argv[i], L"--page=updates") == 0) {
            g_launchCfg.openPreview = true;
            g_launchCfg.initialPage = UiNavPage::Updates;
        } else if (_wcsicmp(argv[i], L"--page=general") == 0) {
            g_launchCfg.openPreview = true;
            g_launchCfg.initialPage = UiNavPage::General;
        } else if (_wcsnicmp(argv[i], L"--lang=", 7) == 0) {
            g_launchCfg.previewLang = argv[i] + 7;
        } else if (_wcsicmp(argv[i], L"--theme=light") == 0) {
            g_launchCfg.previewTheme = 0;
        } else if (_wcsicmp(argv[i], L"--theme=dark") == 0) {
            g_launchCfg.previewTheme = 1;
        } else if (_wcsicmp(argv[i], L"--demo-showcase") == 0) {
            g_launchCfg.demoShowcase = true;
        } else if (_wcsicmp(argv[i], L"--demo-reboot") == 0) {
            g_launchCfg.demoRebootNotice = true;
        } else if (_wcsicmp(argv[i], L"--demo-unlock-tuning") == 0) {
            g_launchCfg.demoUnlockTuning = true;
        } else if (_wcsicmp(argv[i], L"--demo-cycle") == 0) {
            g_launchCfg.demoCycle = true;
        } else if (_wcsicmp(argv[i], L"--subtab=rules") == 0) {
            g_launchCfg.fontSubSubTab = 0;
        } else if (_wcsicmp(argv[i], L"--subtab=winui") == 0) {
            g_launchCfg.fontSubSubTab = 1;
        } else if (_wcsicmp(argv[i], L"--subtab=common") == 0 || _wcsicmp(argv[i], L"--subtab=other") == 0) {
            g_launchCfg.fontSubSubTab = 2;
        } else if (_wcsicmp(argv[i], L"--subtab=chars") == 0) {
            g_launchCfg.macInputSubTab = 0;
        } else if (_wcsicmp(argv[i], L"--subtab=subword") == 0) {
            g_launchCfg.macInputSubTab = 1;
        } else if (_wcsnicmp(argv[i], L"--scroll-to=", 12) == 0) {
            g_launchCfg.scrollToSection = argv[i] + 12;
        } else if (_wcsicmp(argv[i], L"--start-svc") == 0) {
            g_launchCfg.forceStartSvc = true;
        }
    }

    if (g_launchCfg.isSetupWizard) {
        // Default non-zero so an abnormal exit/crash never tricks saeot_setup.exe into treating it as success.
        g_launchCfg.exitCode = 1;
        g_launchCfg.setupOpts = setup::ParseSetupCommandLine(argc, argv);
        if (argv) LocalFree(argv);

        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        winrt::init_apartment(winrt::apartment_type::single_threaded);

        i18n::Initialize();
        i18n::SetLanguage(LoadLanguageFromIni());

        winrt::Microsoft::UI::Xaml::Application::Start(
            [](auto&&) {
                winrt::make<winrt::SaeotWinUI::implementation::App>();
            });

        winrt::uninit_apartment();
        return g_launchCfg.exitCode;
    }

    if (argv) LocalFree(argv);

    if (IsWindowsSafeMode()) {
        return 0;
    }

    bool alreadyRunning = false;
    HANDLE hSingle = nullptr;
    if (!g_launchCfg.standalonePreview) {
        hSingle = CreateMediumIlMutex(kMutexTrayInstanceName, TRUE, &alreadyRunning);
        if (hSingle && alreadyRunning) {
            if (g_launchCfg.openPreview || (lpCmdLine && wcsstr(lpCmdLine, L"--preview"))) {
                HWND existing = FindWindowW(kTrayWindowClass, nullptr);
                if (existing) {
                    constexpr UINT kWmOpenPreviewFromCli = WM_APP + 117;
                    PostMessageW(existing, kWmOpenPreviewFromCli, static_cast<WPARAM>(g_launchCfg.initialPage), 0);
                }
            }
            CloseHandle(hSingle);
            return 0;
        }
    }

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    winrt::init_apartment(winrt::apartment_type::single_threaded);

    winrt::Microsoft::UI::Xaml::Application::Start(
        [](auto&&) {
            winrt::make<winrt::SaeotWinUI::implementation::App>();
        });

    ShutdownTrayBackend();
    winrt::uninit_apartment();
    if (hSingle) CloseHandle(hSingle);
    return g_launchCfg.exitCode;
}
