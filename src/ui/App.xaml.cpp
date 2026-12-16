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
    cbs.onThemeChanged = [this](bool isDark) {
        if (!m_dispatcher) return;
        m_dispatcher.TryEnqueue([this, isDark]() {
            if (m_exiting || !m_mainWindow) return;
            m_mainWindow->ApplyTheme(isDark);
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

    // Create MainWindow up front (hidden until --preview or user opens Settings)
    // so WinUI 3's DispatcherQueue stays live in the background tray cleanly.
    EnsureMainWindowCreated();
    if (cfg.standalonePreview && m_mainWindow) {
        m_mainWindow->AllowRealClose();
    }
    if (cfg.openPreview) {
        ShowMainWindowOnPage(UiNavPage::Rendering);
    }

    if (!cfg.standalonePreview) {
        CheckAndDispatchPendingUpgradeReport();
    }
}

} // namespace winrt::SaeotWinUI::implementation
