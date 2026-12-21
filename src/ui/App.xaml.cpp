#include "pch.h"
#include "App.xaml.h"
#include "MainWindow.xaml.h"
#include "SetupWindow.xaml.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Dispatching;
using namespace saeot::ui;

namespace winrt::SaeotWinUI::implementation {

App::App() {}
App::~App() = default;

void App::EnsureMainWindowCreated() {
    if (!m_mainWindow) {
        m_mainWindow = winrt::make_self<MainWindow>();
    }
}

void App::ShowMainWindowOnPage(UiNavPage page) {
    EnsureMainWindowCreated();
    if (m_mainWindow) {
        m_mainWindow->ShowAndNavigate(page);
    }
}

void App::OnLaunched(LaunchActivatedEventArgs const&) {
    m_dispatcher = DispatcherQueue::GetForCurrentThread();
    auto& cfg = GetLaunchConfig();

    if (cfg.isSetupWizard) {
        m_setupWindow = winrt::make_self<SetupWindow>();
        m_setupWindow->ConfigureAndStart(cfg.setupOpts, [&cfg](int exitCode) {
            cfg.exitCode = exitCode;
        });
        m_setupWindow->Activate();
        return;
    }

    TrayUiCallbacks cbs{};
    cbs.onOpenPage = [this](UiNavPage page) {
        if (!m_dispatcher) return;
        m_dispatcher.TryEnqueue([this, page]() {
            if (m_exiting) return;
            ShowMainWindowOnPage(page);
        });
    };
    cbs.onStateChanged = [this]() {
        if (!m_dispatcher) return;
        m_dispatcher.TryEnqueue([this]() {
            if (m_exiting || !m_mainWindow) return;
            m_mainWindow->RefreshFromBackend();
        });
    };
    cbs.onThemeChanged = [this](bool /*isDark*/) {
        if (!m_dispatcher) return;
        m_dispatcher.TryEnqueue([this]() {
            if (m_exiting || !m_mainWindow) return;
            m_mainWindow->ApplyTheme(Backend().uiDarkMode);
        });
    };
    cbs.onLanguageChanged = [this]() {
        if (!m_dispatcher) return;
        m_dispatcher.TryEnqueue([this]() {
            if (m_exiting || !m_mainWindow) return;
            m_mainWindow->RefreshLocalization();
        });
    };
    cbs.onShowPostUpgradeReport = [this](const saeot::PendingUpgradeReport& rpt) {
        if (!m_dispatcher) return;
        m_dispatcher.TryEnqueue([this, rpt]() {
            if (m_exiting) return;
            EnsureMainWindowCreated();
            m_mainWindow->ShowPostUpgradeReport(rpt);
        });
    };
    cbs.onRequestAppExit = [this]() {
        if (!m_dispatcher) return;
        m_dispatcher.TryEnqueue([this]() {
            if (m_exiting) return;
            m_exiting = true;
            if (m_mainWindow) {
                m_mainWindow->AllowRealClose();
                m_mainWindow->Close();
                m_mainWindow = nullptr;
            }
            Exit();
        });
    };

    if (!InitializeTrayBackend(cfg.hInst, cfg.forceStartSvc, cbs, cfg.standalonePreview)) {
        Exit();
        return;
    }

    // Standalone preview-only in-memory overrides (never persisted to INI or live service)
    if (cfg.standalonePreview) {
        if (!cfg.previewLang.empty()) {
            saeot::i18n::SetLanguage(cfg.previewLang);
        }
        if (cfg.previewTheme == 0 || cfg.previewTheme == 1) {
            Backend().uiDarkMode = (cfg.previewTheme == 1);
            Backend().generalSettings.uiTheme = (cfg.previewTheme == 1) ? L"dark" : L"light";
        }
        if (cfg.demoShowcase) {
            Backend().editingCfg = saeot::MakePresetConfig(saeot::kPresetMacOSClassicGrayscale);
            Backend().editingCfg.ignoreEmbeddedBitmaps = 1;
            Backend().editingCfg.enableColorEmoji = 1;
            Backend().editingCfg.enableTitlebarEmoji = 1;
            Backend().generalSettings.chromiumBoostMode = saeot::kChromiumBoostOff;
            Backend().generalSettings.updateChannel = saeot::kUpdateChannelRelease;

            saeot::FontSubstitutionSettings demoFs{};
            demoFs.enabled = true;
            demoFs.rulesEnabled = true;
            demoFs.winUi.enabled = true;
            demoFs.winUi.At(saeot::WinUiFontComponent::SystemUi)     = L"Malgun Gothic";
            demoFs.winUi.At(saeot::WinUiFontComponent::Caption)      = L"Arial"; // Demonstrates priority redirect by Rule #1 (Arial -> Segoe UI)!
            demoFs.winUi.At(saeot::WinUiFontComponent::SmallCaption) = L"Cascadia Mono";
            demoFs.winUi.At(saeot::WinUiFontComponent::Menu)         = L"Georgia";
            demoFs.winUi.At(saeot::WinUiFontComponent::Message)      = L"UnregisteredDemoFont";
            demoFs.winUi.At(saeot::WinUiFontComponent::Status)       = L"Consolas";
            demoFs.winUi.At(saeot::WinUiFontComponent::Icon)         = L"Batang";
            if (saeot::IsFontInstalledOnSystem(L"Yu Gothic")) {
                demoFs.winUi.FallbackAt(saeot::WinUiFontComponent::SystemUi)
                    .SetRegionFallbackFont(saeot::FontUnicodeRegion::CjkKanjiJp, L"Yu Gothic");
            }
            if (saeot::IsFontInstalledOnSystem(L"Malgun Gothic")) {
                demoFs.winUi.FallbackAt(saeot::WinUiFontComponent::Caption)
                    .SetRegionFallbackFont(saeot::FontUnicodeRegion::Hangul, L"Malgun Gothic");
            }
            demoFs.commonStyleEnabled = true;
            demoFs.sansSerifFont = L"Malgun Gothic";
            demoFs.serifFont = L"Batang";
            demoFs.fixedWidthFont = L"Cascadia Code";
            if (saeot::IsFontInstalledOnSystem(L"Yu Gothic")) {
                demoFs.sansFallback.SetRegionFallbackFont(saeot::FontUnicodeRegion::CjkKanjiJp, L"Yu Gothic");
            }
            if (saeot::IsFontInstalledOnSystem(L"Malgun Gothic")) {
                demoFs.fixedFallback.SetRegionFallbackFont(saeot::FontUnicodeRegion::Hangul, L"Malgun Gothic");
            }
            saeot::FontSubstitutionRule rule1{};
            rule1.sources = { L"Helvetica", L"Arial" };
            rule1.target = L"Segoe UI";
            rule1.fallbackToSystemDefault = true;
            demoFs.rules.push_back(std::move(rule1));

            saeot::FontSubstitutionRule rule2{};
            rule2.sources = { L"Yu Gothic", L"Microsoft YaHei" };
            rule2.target = saeot::IsFontInstalledOnSystem(L"Noto Sans KR") ? L"Noto Sans KR" : L"Malgun Gothic";
            rule2.fallbackToSystemDefault = true;
            if (saeot::IsFontInstalledOnSystem(L"Yu Gothic")) {
                rule2.SetRegionFallbackFont(saeot::FontUnicodeRegion::CjkKanjiJp, L"Yu Gothic");
            }
            demoFs.rules.push_back(std::move(rule2));
            if (cfg.demoCycle) {
                saeot::FontSubstitutionRule rule3{};
                rule3.sources = { L"Segoe UI" };
                rule3.target  = L"Arial"; // Loops with Rule #1 (Arial -> Segoe UI -> Arial)!
                rule3.fallbackToSystemDefault = true;
                demoFs.rules.push_back(std::move(rule3));
            }
            Backend().fontSubSettings = std::move(demoFs);
            ++Backend().fontSubRevision;

            saeot::MacInputSettings demoMac{};
            demoMac.specialCharsEnabled = true;
            demoMac.specialCharsTrigger = saeot::MacInputTriggerKey::Auto;
            demoMac.AddExcludedApp(false, L"code.exe");
            demoMac.AddExcludedApp(false, L"idea64.exe");
            demoMac.SetShortcutEnabled("opt_1", false); // Demonstrate per-item disable
            demoMac.subwordNavEnabled = false;          // Default false
            demoMac.subwordTrigger = saeot::MacInputTriggerKey::Auto;
            demoMac.subwordFallbackMode = saeot::MacSubwordFallbackMode::FallbackCtrlWord;
            demoMac.AddExcludedApp(true, L"windowsterminal.exe");
            demoMac.AddExcludedApp(true, L"conhost.exe");
            Backend().macInputSettings = std::move(demoMac);
            ++Backend().macInputRevision;
        }
    }

    // Create MainWindow up front (hidden until --preview or user opens Settings)
    // so WinUI 3's DispatcherQueue stays live in the background tray cleanly.
    EnsureMainWindowCreated();
    if (cfg.standalonePreview && m_mainWindow) {
        m_mainWindow->AllowRealClose();
        if (cfg.previewTheme == 0 || cfg.previewTheme == 1) {
            m_mainWindow->ApplyTheme(cfg.previewTheme == 1);
        }
        if (!cfg.previewLang.empty() || cfg.demoShowcase) {
            m_mainWindow->RefreshLocalization();
            m_mainWindow->RefreshFromBackend();
        }
    }
    if (cfg.openPreview) {
        ShowMainWindowOnPage(cfg.initialPage);
    }

    if (!cfg.standalonePreview) {
        CheckAndDispatchPendingUpgradeReport();
    }
}

} // namespace winrt::SaeotWinUI::implementation
