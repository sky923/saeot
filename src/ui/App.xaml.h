#pragma once
#include "App.xaml.g.h"
#include "WrapPanel.h"
#include "FontSuggestionItem.h"
#include "TrayBackend.h"
#include "../setup/setup_core.h"

namespace saeot::ui {
struct LaunchModeConfig {
    bool                isSetupWizard     = false;
    bool                openPreview       = false;
    bool                standalonePreview = false;
    bool                forceStartSvc     = false;
    bool                demoShowcase      = false;
    bool                demoRebootNotice  = false;
    std::wstring        previewLang;       // Optional standalone-preview-only override ("ko" | "en")
    int                 previewTheme      = -1; // Optional standalone-preview-only override (0=light, 1=dark)
    int                 fontSubSubTab     = 0;  // 0=Windows UI System Fonts, 1=Other Font Replacement
    UiNavPage           initialPage       = UiNavPage::Rendering;
    HINSTANCE           hInst             = nullptr;
    setup::SetupOptions setupOpts{};
    int                 exitCode          = 0;
};
LaunchModeConfig& GetLaunchConfig() noexcept;
} // namespace saeot::ui

namespace winrt::SaeotWinUI::implementation {

struct MainWindow;
struct SetupWindow;

struct App : AppT<App> {
    App();
    ~App();
    void OnLaunched(Microsoft::UI::Xaml::LaunchActivatedEventArgs const&);

private:
    void EnsureMainWindowCreated();
    void ShowMainWindowOnPage(saeot::ui::UiNavPage page);

    winrt::Microsoft::UI::Dispatching::DispatcherQueue m_dispatcher{ nullptr };
    winrt::com_ptr<MainWindow>  m_mainWindow;
    winrt::com_ptr<SetupWindow> m_setupWindow;
    bool m_exiting = false;
};

} // namespace winrt::SaeotWinUI::implementation
