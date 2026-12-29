#pragma once
#include "SetupWindow.g.h"
#include "../setup/setup_core.h"

#include <atomic>
#include <functional>
#include <string>
#include <thread>

namespace winrt::SaeotWinUI::implementation {

struct SetupWindow : SetupWindowT<SetupWindow> {
    SetupWindow();
    ~SetupWindow();

    void ConfigureAndStart(const saeot::setup::SetupOptions& opts, std::function<void(int)> onExitCode);

    void OnAgreeChanged(winrt::Windows::Foundation::IInspectable const&,
                        winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnBrowseDirClick(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnBackClick(winrt::Windows::Foundation::IInspectable const&,
                     winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnNextClick(winrt::Windows::Foundation::IInspectable const&,
                     winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnCancelClick(winrt::Windows::Foundation::IInspectable const&,
                       winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

private:
    void ConfigureChrome();
    void UpdateBrandIconsForCurrentDpi();
    void UpdateMinWindowSizeForCurrentDpi();
    void UpdateStepUi();
    void StartSetupWorker();
    void ShowPostInstallRestartDialog(const saeot::setup::InstallOutcomeInfo& info);
    void FinishAndClose(int exitCode);

    winrt::Microsoft::UI::Dispatching::DispatcherQueue m_dispatcher{ nullptr };
    winrt::Microsoft::UI::Xaml::DispatcherTimer m_silentCloseTimer{ nullptr };
    HWND m_hwnd = nullptr;
    int  m_lastTitleIconPx  = 0;
    int  m_lastBannerIconPx = 0;

    saeot::setup::SetupOptions m_opts{};
    std::function<void(int)>   m_onExitCode;
    bool m_korean    = true;
    int  m_step      = 0; // 0=Terms, 1=Location, 2=Progress/Done, 3=UninstallConfirm
    bool m_working   = false;
    bool m_completed = false;
    bool m_succeeded = false;
    bool m_browsing  = false;
    bool m_restartDialogOpen = false;
    bool m_restartingExplorer = false;
    ULONGLONG m_silentStartTick = 0;
    std::atomic<bool> m_closing{ false };
    std::thread m_worker;
    std::thread m_explorerWorker;
};

} // namespace winrt::SaeotWinUI::implementation

namespace winrt::SaeotWinUI::factory_implementation {
struct SetupWindow : SetupWindowT<SetupWindow, implementation::SetupWindow> {};
}
