#pragma once
#include "MainWindow.g.h"
#include "TrayBackend.h"

#include <atomic>
#include <thread>
#include <vector>

namespace winrt::SaeotWinUI::implementation {

struct MainWindow : MainWindowT<MainWindow> {
    MainWindow();
    ~MainWindow();

    void ShowAndNavigate(saeot::ui::UiNavPage page);
    void RefreshFromBackend();
    void RefreshLocalization();
    void ApplyTheme(bool isDark);
    void ShowPostUpgradeReport(const saeot::PendingUpgradeReport& report);
    void AllowRealClose() noexcept { m_allowRealClose = true; }

    // Responsive resize & Navigation events
    void OnRootGridSizeChanged(winrt::Windows::Foundation::IInspectable const&,
                               winrt::Microsoft::UI::Xaml::SizeChangedEventArgs const&);
    void OnContentHostSizeChanged(winrt::Windows::Foundation::IInspectable const&,
                                  winrt::Microsoft::UI::Xaml::SizeChangedEventArgs const&);
    void OnNavSelectionChanged(winrt::Microsoft::UI::Xaml::Controls::NavigationView const&,
                               winrt::Microsoft::UI::Xaml::Controls::NavigationViewSelectionChangedEventArgs const& args);
    void OnPreviewFrameSizeChanged(winrt::Windows::Foundation::IInspectable const&,
                                   winrt::Microsoft::UI::Xaml::SizeChangedEventArgs const&);
    void OnOpenUpdatesShortcutClick(winrt::Windows::Foundation::IInspectable const&,
                                    winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnOpenEbdtShortcutClick(winrt::Windows::Foundation::IInspectable const&,
                                 winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

    void OnPresetChanged(winrt::Windows::Foundation::IInspectable const&,
                         winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
    void OnPixelModeChanged(winrt::Windows::Foundation::IInspectable const&,
                            winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
    void OnHintingChanged(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
    void OnSubpixelChanged(winrt::Windows::Foundation::IInspectable const&,
                           winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
    void OnLcdFilterChanged(winrt::Windows::Foundation::IInspectable const&,
                            winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
    void OnChromiumBoostChanged(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
    void OnSliderValueChanged(winrt::Windows::Foundation::IInspectable const&,
                              winrt::Microsoft::UI::Xaml::Controls::Primitives::RangeBaseValueChangedEventArgs const&);

    void OnColorEmojiToggled(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnTitlebarEmojiToggled(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnIgnoreEbdtToggled(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

    void OnToggleActiveClick(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnApplyClick(winrt::Windows::Foundation::IInspectable const&,
                      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnResetClick(winrt::Windows::Foundation::IInspectable const&,
                      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnEmergencyClick(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

    // EBDT Page events
    void OnEbdtRebuildClick(winrt::Windows::Foundation::IInspectable const&,
                            winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnEbdtOpenDirClick(winrt::Windows::Foundation::IInspectable const&,
                            winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnEbdtSelectionChanged(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);

    // Diagnostics Page events
    void OnDiagOpenErrClick(winrt::Windows::Foundation::IInspectable const&,
                            winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnDiagOpenDirClick(winrt::Windows::Foundation::IInspectable const&,
                            winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnDiagCopyClick(winrt::Windows::Foundation::IInspectable const&,
                         winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnDiagRefreshClick(winrt::Windows::Foundation::IInspectable const&,
                            winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnDiagClearClick(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnTraceLogToggled(winrt::Windows::Foundation::IInspectable const&,
                           winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnDiagSelectionChanged(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);

    // Updates Page events
    void OnUpdateChannelChanged(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
    void OnUpgradeNowClick(winrt::Windows::Foundation::IInspectable const&,
                           winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnRecheckUpdatesClick(winrt::Windows::Foundation::IInspectable const&,
                               winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnOpenReleasePageClick(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

    // General & Terms Page events
    void OnLangChanged(winrt::Windows::Foundation::IInspectable const&,
                       winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
    void OnThemeChanged(winrt::Windows::Foundation::IInspectable const&,
                        winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
    void OnApplyToTrayToggled(winrt::Windows::Foundation::IInspectable const&,
                              winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnStopAllClick(winrt::Windows::Foundation::IInspectable const&,
                        winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnCopyTermsClick(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

private:
    HWND GetHwnd() const noexcept;
    void ConfigureWindowChrome();
    void ApplyResponsiveLayout(double contentWidth);
    void SelectPage(saeot::ui::UiNavPage page);
    void SyncControlsFromEditingConfig();
    void RefreshHeroAndBadges();
    void RefreshLivePreviewBitmap(bool forceRedraw);
    void PopulateEbdtList();
    void PopulateDiagList();
    void RefreshTermsAndAbout();

    // Update page state machine (single-source-of-truth via EvaluateUpdateDialogPolicy)
    saeot::UpdateDialogPolicy BuildUpdatePolicy() const;
    void SyncCachedUpdateFromBackend();
    void SyncUpdatePageUi();
    void StartUpdateCheck(bool isInitial);
    void StartUpgradeFlow();
    void ReleaseUpgradeOpSlot() noexcept;

    void ApplySemanticCardStyle(winrt::Microsoft::UI::Xaml::Controls::Border const& card,
                                winrt::Microsoft::UI::Xaml::Controls::TextBlock const& title,
                                const wchar_t* tonePrefix);
    void FlashButtonCopied(winrt::Microsoft::UI::Xaml::Controls::Button const& btn,
                           const std::wstring& restoreKey);

    winrt::Microsoft::UI::Dispatching::DispatcherQueue m_dispatcher{ nullptr };
    winrt::Microsoft::UI::Xaml::DispatcherTimer m_updateCooldownTimer{ nullptr };
    winrt::Microsoft::UI::Xaml::DispatcherTimer m_copyFlashTimer{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_flashedBtn{ nullptr };
    std::wstring m_flashedRestoreKey;

    HWND m_hwnd = nullptr;
    bool m_allowRealClose = false;
    bool m_syncingUi = true; // Stay true during InitializeComponent() so early Slider/Combo events never read unconstructed siblings!
    saeot::ui::UiNavPage m_currentPage = saeot::ui::UiNavPage::Rendering;

    // Responsive layout breakpoint tracking
    int m_lastCompactTier = -1;

    // Live preview cache
    int   m_lastPrevW = 0;
    int   m_lastPrevH = 0;
    float m_lastPrevScale = 0.0f;
    std::vector<uint8_t> m_previewBgra;

    // EBDT & Diag cached rows
    std::vector<saeot::EbdtFontInfo> m_ebdtRows;
    std::vector<saeot::DiagFailureRecord> m_diagRows;
    std::wstring m_currentDiagDetail;
    bool m_ebdtRebuilding = false;

    // Update page worker & state machine
    saeot::UpdateDialogPhase m_updPhase = saeot::UpdateDialogPhase::Idle;
    saeot::UpdateCheckResult m_updResult{};
    std::wstring             m_updStatusDetail;
    std::atomic<bool>        m_updClosing{ false };
    std::atomic<bool>        m_updWorkerRunning{ false };
    uint64_t                 m_updOpSeq = 0;
    ULONGLONG                m_updLastCheckDoneTick = 0;
    ULONGLONG                m_updLastUpgradeFailTick = 0;
    bool                     m_updOwnsUpgradeOp = false;
    std::thread              m_updWorker;

    // Post-upgrade dialog guard
    bool m_postUpgradeDialogOpen = false;
};

} // namespace winrt::SaeotWinUI::implementation

namespace winrt::SaeotWinUI::factory_implementation {
struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow> {};
}
