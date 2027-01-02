#pragma once
#include "MainWindow.g.h"
#include "FontSuggestionItem.h"
#include "TrayBackend.h"
#include "../common/saeot_app_aa.h"
#include "../common/saeot_perf_monitor.h"
#include "../common/saeot_snake_game.h"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>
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
    void OnRootGridPreviewKeyDown(winrt::Windows::Foundation::IInspectable const&,
                                  winrt::Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const&);
    void OnFontSuggestionItemLoaded(winrt::Windows::Foundation::IInspectable const&,
                                    winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnFontSuggestionItemUnloaded(winrt::Windows::Foundation::IInspectable const&,
                                      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnFontSuggestionItemSizeChanged(winrt::Windows::Foundation::IInspectable const&,
                                         winrt::Microsoft::UI::Xaml::SizeChangedEventArgs const&);
    void OnGenSnakeChevronClick(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnGenSnakeChallengeClick(winrt::Windows::Foundation::IInspectable const&,
                                  winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnSnakeSortScoreClick(winrt::Windows::Foundation::IInspectable const&,
                               winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnSnakeSortStageClick(winrt::Windows::Foundation::IInspectable const&,
                               winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnSnakeSortDateClick(winrt::Windows::Foundation::IInspectable const&,
                              winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnSnakePauseClick(winrt::Windows::Foundation::IInspectable const&,
                           winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnSnakeRestartClick(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnSnakeQuitClick(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnSnakeOverlayPrimaryClick(winrt::Windows::Foundation::IInspectable const&,
                                    winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnTitleBarInteractiveSizeChanged(winrt::Windows::Foundation::IInspectable const&,
                                          winrt::Microsoft::UI::Xaml::SizeChangedEventArgs const&);
    void OnContentHostSizeChanged(winrt::Windows::Foundation::IInspectable const&,
                                  winrt::Microsoft::UI::Xaml::SizeChangedEventArgs const&);
    void OnNavSelectionChanged(winrt::Microsoft::UI::Xaml::Controls::NavigationView const&,
                               winrt::Microsoft::UI::Xaml::Controls::NavigationViewSelectionChangedEventArgs const& args);
    void OnPreviewFrameSizeChanged(winrt::Windows::Foundation::IInspectable const&,
                                   winrt::Microsoft::UI::Xaml::SizeChangedEventArgs const&);
    void OnOpenUpdatesShortcutClick(winrt::Windows::Foundation::IInspectable const&,
                                    winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnNavViewLoaded(winrt::Windows::Foundation::IInspectable const&,
                         winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnCardCollapseClick(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnPreviewOptionsChanged(winrt::Windows::Foundation::IInspectable const&,
                                 winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
    void OnPreviewStyleToggled(winrt::Windows::Foundation::IInspectable const&,
                               winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnPreviewTextChanged(winrt::Windows::Foundation::IInspectable const&,
                              winrt::Microsoft::UI::Xaml::Controls::TextChangedEventArgs const&);
    void OnPreviewResetTextClick(winrt::Windows::Foundation::IInspectable const&,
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
    void OnTuningEditClick(winrt::Windows::Foundation::IInspectable const&,
                           winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

    void OnColorEmojiToggled(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnTitlebarEmojiToggled(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnIgnoreEbdtToggled(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnAutoGdiScalingToggled(winrt::Windows::Foundation::IInspectable const&,
                                 winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnNfdRenderModeChanged(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
    void OnClipboardNfdModeChanged(winrt::Windows::Foundation::IInspectable const&,
                                   winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
    void OnNfdTestNfcTextChanged(winrt::Windows::Foundation::IInspectable const&,
                                 winrt::Microsoft::UI::Xaml::Controls::TextChangedEventArgs const&);
    void OnNfdTestNfdTextChanged(winrt::Windows::Foundation::IInspectable const&,
                                 winrt::Microsoft::UI::Xaml::Controls::TextChangedEventArgs const&);
    void OnNfdSamplePresetClick(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnAppAaSwitchAllClick(winrt::Windows::Foundation::IInspectable const&,
                               winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnAppAaRevertAllClick(winrt::Windows::Foundation::IInspectable const&,
                               winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnAppAaRefreshClick(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

    void OnToggleActiveClick(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnApplyClick(winrt::Windows::Foundation::IInspectable const&,
                      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnResetClick(winrt::Windows::Foundation::IInspectable const&,
                      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnEmergencyClick(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

    // Rendering / Compatibility sub-tabs events
    void OnRendTabMainClick(winrt::Windows::Foundation::IInspectable const&,
                            winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnRendTabCompatClick(winrt::Windows::Foundation::IInspectable const&,
                              winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnRendTabBorderTapped(winrt::Windows::Foundation::IInspectable const&,
                               winrt::Microsoft::UI::Xaml::Input::TappedRoutedEventArgs const&);
    void OnRendTabPointerEntered(winrt::Windows::Foundation::IInspectable const&,
                                 winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
    void OnRendTabPointerExited(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
    void OnCompatAddClick(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnCompatAddKeyDown(winrt::Windows::Foundation::IInspectable const&,
                            winrt::Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const&);
    void OnCompatBrowseExeClick(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnCompatSearchChanged(winrt::Windows::Foundation::IInspectable const&,
                               winrt::Microsoft::UI::Xaml::Controls::TextChangedEventArgs const&);

    // Font Substitution Page events
    void OnRulesFontEnableChanged(winrt::Windows::Foundation::IInspectable const&,
                                  winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnCommonStyleEnableChanged(winrt::Windows::Foundation::IInspectable const&,
                                    winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

    void OnFontSubTabRulesClick(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnFontSubTabWinUiClick(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnFontSubTabCommonClick(winrt::Windows::Foundation::IInspectable const&,
                                 winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnFontSubTabBorderTapped(winrt::Windows::Foundation::IInspectable const&,
                                  winrt::Microsoft::UI::Xaml::Input::TappedRoutedEventArgs const&);
    void OnFontSubTabCheckBoxTapped(winrt::Windows::Foundation::IInspectable const&,
                                    winrt::Microsoft::UI::Xaml::Input::TappedRoutedEventArgs const&);
    void OnFontSubTabPointerEntered(winrt::Windows::Foundation::IInspectable const&,
                                    winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
    void OnFontSubTabPointerExited(winrt::Windows::Foundation::IInspectable const&,
                                   winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
    void OnWinUiFontEnableChanged(winrt::Windows::Foundation::IInspectable const&,
                                  winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

    void OnAddFontSubRuleClick(winrt::Windows::Foundation::IInspectable const&,
                               winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnFontSubSaveApplyClick(winrt::Windows::Foundation::IInspectable const&,
                                 winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

    // macOS Keyboard Input Page events
    void OnMacCharsEnableChanged(winrt::Windows::Foundation::IInspectable const&,
                                 winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnMacSubwordEnableChanged(winrt::Windows::Foundation::IInspectable const&,
                                   winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnMacInputTabCharsClick(winrt::Windows::Foundation::IInspectable const&,
                                 winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnMacInputTabSubwordClick(winrt::Windows::Foundation::IInspectable const&,
                                   winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnMacInputTabCompatClick(winrt::Windows::Foundation::IInspectable const&,
                                  winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnMacInputTabBorderTapped(winrt::Windows::Foundation::IInspectable const&,
                                   winrt::Microsoft::UI::Xaml::Input::TappedRoutedEventArgs const&);
    void OnMacInputTabCheckBoxTapped(winrt::Windows::Foundation::IInspectable const&,
                                     winrt::Microsoft::UI::Xaml::Input::TappedRoutedEventArgs const&);
    void OnMacInputTabPointerEntered(winrt::Windows::Foundation::IInspectable const&,
                                     winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
    void OnMacInputTabPointerExited(winrt::Windows::Foundation::IInspectable const&,
                                    winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
    void OnMacCharsTriggerChanged(winrt::Windows::Foundation::IInspectable const&,
                                  winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
    void OnMacCharsDeadKeyModeChanged(winrt::Windows::Foundation::IInspectable const&,
                                      winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
    void OnMacGoogleDocsHeaderTapped(winrt::Windows::Foundation::IInspectable const&,
                                     winrt::Microsoft::UI::Xaml::Input::TappedRoutedEventArgs const&);
    void OnMacGoogleDocsPngChanged(winrt::Windows::Foundation::IInspectable const&,
                                   winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnMacGoogleDocsPngSizeChanged(winrt::Windows::Foundation::IInspectable const&,
                                       winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
    void OnMacCompatAddClick(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnMacCompatAddKeyDown(winrt::Windows::Foundation::IInspectable const&,
                               winrt::Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const&);
    void OnMacCompatBrowseExeClick(winrt::Windows::Foundation::IInspectable const&,
                                   winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnMacCompatSearchChanged(winrt::Windows::Foundation::IInspectable const&,
                                  winrt::Microsoft::UI::Xaml::Controls::TextChangedEventArgs const&);
    void OnMacShortcutSearchChanged(winrt::Windows::Foundation::IInspectable const&,
                                    winrt::Microsoft::UI::Xaml::Controls::TextChangedEventArgs const&);
    void OnMacShortcutsEnableAllClick(winrt::Windows::Foundation::IInspectable const&,
                                      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnMacShortcutsDisableAllClick(winrt::Windows::Foundation::IInspectable const&,
                                       winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnMacSubwordTriggerChanged(winrt::Windows::Foundation::IInspectable const&,
                                    winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
    void OnMacSubwordFallbackChanged(winrt::Windows::Foundation::IInspectable const&,
                                     winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
    void OnMacSubwordVsCodeChanged(winrt::Windows::Foundation::IInspectable const&,
                                   winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
    void OnMacVsCodeInstallClick(winrt::Windows::Foundation::IInspectable const&,
                                 winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnMacVsCodeRemoveClick(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnMacVsCodeRefreshClick(winrt::Windows::Foundation::IInspectable const&,
                                 winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnMacSubwordJetBrainsChanged(winrt::Windows::Foundation::IInspectable const&,
                                      winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
    void OnMacJetBrainsInstallClick(winrt::Windows::Foundation::IInspectable const&,
                                    winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnMacJetBrainsRemoveClick(winrt::Windows::Foundation::IInspectable const&,
                                   winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnMacJetBrainsRefreshClick(winrt::Windows::Foundation::IInspectable const&,
                                    winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnMacSubwordSandboxPreviewKeyDown(winrt::Windows::Foundation::IInspectable const&,
                                           winrt::Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const&);
    void OnMacInputSaveApplyClick(winrt::Windows::Foundation::IInspectable const&,
                                  winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

    // System Settings Page events (Shortcut Arrow & UAC Admin Shield Overlays)
    void OnSysShortcutQuickPresetClick(winrt::Windows::Foundation::IInspectable const&,
                                       winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnSysShortcutSizeChanged(winrt::Windows::Foundation::IInspectable const&,
                                  winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
    void OnSysShortcutCustomIcoChanged(winrt::Windows::Foundation::IInspectable const&,
                                       winrt::Microsoft::UI::Xaml::Controls::TextChangedEventArgs const&);
    void OnSysShortcutBrowseIcoClick(winrt::Windows::Foundation::IInspectable const&,
                                     winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnSysShieldQuickPresetClick(winrt::Windows::Foundation::IInspectable const&,
                                     winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnSysShieldSizeChanged(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
    void OnSysShieldCustomIcoChanged(winrt::Windows::Foundation::IInspectable const&,
                                     winrt::Microsoft::UI::Xaml::Controls::TextChangedEventArgs const&);
    void OnSysShieldBrowseIcoClick(winrt::Windows::Foundation::IInspectable const&,
                                   winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnSysSaveApplyClick(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnSysApplyRestartExpClick(winrt::Windows::Foundation::IInspectable const&,
                                   winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnSysResetDefaultClick(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

    // EBDT Page events
    void OnEbdtRebuildClick(winrt::Windows::Foundation::IInspectable const&,
                            winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnEbdtOpenDirClick(winrt::Windows::Foundation::IInspectable const&,
                            winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnEbdtSelectionChanged(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);

    // Diagnostics Page events (Connected Sub-Tabs: Logs | Performance | EBDT Mirror Cache)
    void OnDiagTabLogsClick(winrt::Windows::Foundation::IInspectable const&,
                            winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnDiagTabPerfClick(winrt::Windows::Foundation::IInspectable const&,
                            winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnDiagTabEbdtClick(winrt::Windows::Foundation::IInspectable const&,
                            winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnDiagTabUnhintClick(winrt::Windows::Foundation::IInspectable const&,
                              winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnDiagTabSymbolsClick(winrt::Windows::Foundation::IInspectable const&,
                               winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnDiagTabOtherCacheClick(winrt::Windows::Foundation::IInspectable const&,
                                  winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnGenericCacheRefreshClick(winrt::Windows::Foundation::IInspectable const&,
                                    winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnGenericCacheOpenDirClick(winrt::Windows::Foundation::IInspectable const&,
                                    winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnGenericCacheClearClick(winrt::Windows::Foundation::IInspectable const&,
                                  winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnGenericCacheSelectionChanged(winrt::Windows::Foundation::IInspectable const&,
                                        winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
    void OnDiagTabBorderTapped(winrt::Windows::Foundation::IInspectable const&,
                               winrt::Microsoft::UI::Xaml::Input::TappedRoutedEventArgs const&);
    void OnDiagTabPointerEntered(winrt::Windows::Foundation::IInspectable const&,
                                 winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
    void OnDiagTabPointerExited(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
    void OnPerfPauseResumeClick(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnPerfRefreshNowClick(winrt::Windows::Foundation::IInspectable const&,
                               winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnPerfChartFrameSizeChanged(winrt::Windows::Foundation::IInspectable const&,
                                     winrt::Microsoft::UI::Xaml::SizeChangedEventArgs const&);
    void OnPerfProcSearchChanged(winrt::Windows::Foundation::IInspectable const&,
                                 winrt::Microsoft::UI::Xaml::Controls::TextChangedEventArgs const&);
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
    void OnErrorNotificationsToggled(winrt::Windows::Foundation::IInspectable const&,
                                     winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnDiagDetailQuickExcludeClick(winrt::Windows::Foundation::IInspectable const&,
                                       winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnDiagSelectionChanged(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
    void OnDiagSplitGridSizeChanged(winrt::Windows::Foundation::IInspectable const&,
                                    winrt::Microsoft::UI::Xaml::SizeChangedEventArgs const&);
    void OnDiagSplitterPointerEntered(winrt::Windows::Foundation::IInspectable const&,
                                      winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
    void OnDiagSplitterPointerExited(winrt::Windows::Foundation::IInspectable const&,
                                     winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
    void OnDiagSplitterPointerPressed(winrt::Windows::Foundation::IInspectable const&,
                                      winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
    void OnDiagSplitterPointerMoved(winrt::Windows::Foundation::IInspectable const&,
                                    winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
    void OnDiagSplitterPointerReleased(winrt::Windows::Foundation::IInspectable const&,
                                       winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
    void OnDiagSplitterPointerCaptureLost(winrt::Windows::Foundation::IInspectable const&,
                                          winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
    void OnDiagSplitterDoubleTapped(winrt::Windows::Foundation::IInspectable const&,
                                    winrt::Microsoft::UI::Xaml::Input::DoubleTappedRoutedEventArgs const&);
    void OnDiagSplitOrientationClick(winrt::Windows::Foundation::IInspectable const&,
                                     winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnDiagDetailExpandClick(winrt::Windows::Foundation::IInspectable const&,
                                 winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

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
    void OnGenOpenAuthorClick(winrt::Windows::Foundation::IInspectable const&,
                              winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnGenOpenGithubClick(winrt::Windows::Foundation::IInspectable const&,
                              winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnGenOpenWebsiteClick(winrt::Windows::Foundation::IInspectable const&,
                               winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnGenOpenIssuesClick(winrt::Windows::Foundation::IInspectable const&,
                              winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnGenCopyDevInfoClick(winrt::Windows::Foundation::IInspectable const&,
                               winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnCopyTermsClick(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

private:
    HWND GetHwnd() const noexcept;
    void ConfigureWindowChrome();
    void UpdateTitleBarResponsiveLayout(double winW);
    void RefreshTitleBarToggleSwitch();
    void UpdateNavPaneFooterAndBadges(std::optional<bool> overrideOpen = std::nullopt);
    void OnNavPaneOpenStateTransition(bool targetOpen, bool isSettled = false);
    void DisableNavFooterScrollbars();
    void WireNavSplitViewInstantSnap();
    void SnapNavSplitViewVisualState(bool targetOpen, bool allowHighDefer = true);
    void RegisterCollapsibleCards();
    void InitLivePreviewControls();
    void ApplyWinUiCardsGridLayout(int cols);
    void PopulateGenericCacheTab(saeot::ui::SaeotCacheKind kind);
    void UpdateTitleBarPassthroughRegions();
    void ScheduleTitleBarPassthroughUpdate();
    void ApplyResponsiveLayout(double contentWidth);
    void SelectPage(saeot::ui::UiNavPage page);
    void SyncControlsFromEditingConfig();
    void UpdateNfdTestMetaUi();
    void InitNfdBidirectionalTestIfNeeded();
    void UpdateNfdTestMetadata(const std::wstring& nfcText, const std::wstring& nfdText);
    void RefreshAppAaStatusList(bool rescan);
    void ShowAppAaFeedback(const std::wstring& msg, const wchar_t* tone);
    void SetOpticalTuningEditUnlocked(bool unlocked);
    void UpdateOpticalTuningLockUi();
    void SelectRenderingSubTab(int tabIdx);
    void UpdateRenderingTabChrome();
    void SyncCompatExclusionsFromBackend(bool forceRebuild);
    void RebuildCompatUserList();
    void EnsureCompatBuiltInListBuilt(bool forceRebuild);
    void ApplyCompatSearchFilter();
    void UpdateCompatSummaryAndBadge();
    void ShowCompatFeedback(const std::wstring& msg, const wchar_t* tone);
    void AddCompatExclusionFromInput();
    std::wstring BrowseForExeFilePath();
    void RefreshHeroAndBadges();
    void RefreshLivePreviewBitmap(bool forceRedraw);
    void PopulateEbdtList();
    void PopulateDiagList();
    void ShowDiagActionFeedback(const std::wstring& msg, const wchar_t* tone);
    void UpdateDiagDetailQuickExcludeButton();
    void ExecuteDiagQuickExclude(const std::wstring& procName, const std::wstring& eventName);
    void SelectDiagSubTab(int tabIdx);
    void UpdateDiagTabChrome();
    void StartPerfMonitorIfVisible();
    void StopPerfMonitorTimer();
    void TriggerPerfSampleAsync(bool forceRefreshProcesses, bool forceRefreshSpecs = false);
    void ApplyPerfSpecsToUi();
    void ApplyPerfSnapshotToUi();
    void RedrawPerfCharts();
    void RebuildPerfProcessListUi();
    void UpdatePerfControlUi();
    void ApplyDiagSplitLayout();
    void UpdateDiagEmbeddedPaneHeights();
    void UpdateDiagSplitterVisual();
    void UpdateDiagPaneButtonsUi(bool canSideBySide);
    void FinishDiagSplitterDrag(bool persist);
    void RefreshTermsAndAbout();

    // Font Substitution page helpers
    struct ActiveFontChipEditor {
        bool                      active           = false;
        saeot::FontSubOwnerTier   ownerTier        = saeot::FontSubOwnerTier::CustomRule;
        size_t                    ruleIdx          = 0;
        saeot::WinUiFontComponent winUiComp        = saeot::WinUiFontComponent::SystemUi;
        int                       commonIdx        = 0;
        bool                      isTarget         = false;
        bool                      isRegionFallback = false;
        saeot::FontUnicodeRegion  region           = saeot::FontUnicodeRegion::LatinBasic;
        bool                      isAdd            = false;
        size_t                    srcIdx           = 0;
    };
    struct WinUiComponentCardUi {
        winrt::Microsoft::UI::Xaml::Controls::Grid             wrapper{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Border           card{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Border           replacedBadge{ nullptr };
        winrt::Microsoft::UI::Xaml::Shapes::Path               replacedIcon{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Grid             headerGrid{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ColumnDefinition headerBadgeCol{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock        title{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock        sub{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Border           sizeBadge{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock        sizeBadgeText{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Grid             inputGrid{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ColumnDefinition actionsCol{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBox   box{ nullptr };
        winrt::SaeotWinUI::WrapPanel                           actionsPanel{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Button           copyBtn{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Button           pasteBtn{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Button           cancelBtn{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Button           noneBtn{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock        sizeLabel{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ComboBox         sizeCombo{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Button           sizeResetBtn{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock        sizeStatusText{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Border           previewBorder{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock        previewText{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Border           adjBorder{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock        adjText{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::StackPanel       fallbackHost{ nullptr };
        std::function<void()>                                  syncButtons;
    };
    void RegisterManagedComboBox(winrt::Microsoft::UI::Xaml::Controls::ComboBox const& cb);
    void InstallDropdownDismissGuards();
    void DismissAllOpenDropdowns();
    void SelectFontSubSubTab(int tabIdx);
    void UpdateFontSubTabChrome();
    void InitializeWinUiFontCards();
    void PopulateWinUiSizeComboItems();
    void SyncWinUiSizeComboSelections();
    void HandleWinUiFontSizeChange(saeot::WinUiFontComponent comp, int sizePt);
    void ParkFontSubFocusNeutrally();
    void CloseAllFontSubSuggestionLists(
        winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBox const& except = nullptr);
    void CancelOrFlushActiveInlineEditor(bool commitIfNewSource);
    void RevertUncommittedPersistentFontBoxes();
    void WirePersistentTargetFontPicker(
        winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBox const& box,
        winrt::Microsoft::UI::Xaml::Controls::Button const& copyBtn,
        winrt::Microsoft::UI::Xaml::Controls::Button const& pasteBtn,
        winrt::Microsoft::UI::Xaml::Controls::Button const& cancelBtn,
        winrt::Microsoft::UI::Xaml::Controls::Button const& noneBtn,
        std::function<std::wstring()> getCommitted,
        std::function<void(const std::wstring&)> onCommit,
        std::function<void()>& outSyncButtons);
    void ScrollAutoSuggestListToFont(
        winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBox const& box,
        const std::wstring& anchorFontName);
    void CopyFontNameInternally(
        const std::wstring& fontName,
        winrt::Microsoft::UI::Xaml::Controls::Button const& sourceBtn);
    void SyncAllFontSubCopyPasteButtons();
    winrt::Microsoft::UI::Xaml::Controls::Button MakeFontCopyIconButton(
        const std::wstring& fontName,
        double sizePx);
    winrt::Microsoft::UI::Xaml::Controls::Button MakeFontPasteIconButton(
        double sizePx,
        std::function<void(const std::wstring&)> onPaste);
    void ApplyFontSubInputRowsResponsiveLayout(bool stackWinUi, bool stackCommon, bool stackWinUiSystemUi = false);
    void HandleWinUiFontCommit(saeot::WinUiFontComponent comp, const std::wstring& value);
    void RefreshFontSubPriorityAndPreviews();
    void ScheduleRefreshFontSubPriorityAndPreviews();
    void InitializeWinUiPreviewInteractions();
    void RefreshWinUiPreviewRegionHighlights();
    void FocusWinUiComponentSetting(saeot::WinUiFontComponent comp);
    void UpdateWinUiLivePreview(const saeot::FontSubPriorityReport& report);
    void SyncFontSubFromBackend(bool forceResetDraft);
    void UpdateCommonStylePreview(int commonIdx,
                                  winrt::Microsoft::UI::Xaml::Controls::Border const& cardBorder,
                                  winrt::Microsoft::UI::Xaml::Controls::Border const& replacedBadge,
                                  winrt::Microsoft::UI::Xaml::Shapes::Path const& replacedIcon,
                                  winrt::Microsoft::UI::Xaml::Controls::Border const& previewBorder,
                                  winrt::Microsoft::UI::Xaml::Controls::TextBlock const& previewTb,
                                  winrt::Microsoft::UI::Xaml::Controls::Border const& adjBorder,
                                  winrt::Microsoft::UI::Xaml::Controls::TextBlock const& adjTb,
                                  winrt::Microsoft::UI::Xaml::Controls::StackPanel const& fallbackHost,
                                  const saeot::CommonStyleResolution& res,
                                  const saeot::FontSubCycleReport& cycleReport,
                                  bool isMono);
    size_t CountActiveFontSubReplacements(size_t* outRules = nullptr,
                                          size_t* outWinUi = nullptr,
                                          size_t* outCommon = nullptr) const;
    void StyleFontSubAsteriskBadge(winrt::Microsoft::UI::Xaml::Controls::Border const& badge,
                                   winrt::Microsoft::UI::Xaml::Shapes::Path const& icon,
                                   bool visible,
                                   bool dark,
                                   const std::wstring& tooltipText);
    winrt::Microsoft::UI::Xaml::Controls::Border MakeFontSubAsteriskBadge(
        double badgeSize,
        double glyphSize,
        bool dark,
        const std::wstring& tooltipText,
        winrt::Microsoft::UI::Xaml::Shapes::Path* outIcon = nullptr);
    void PopulateSlotFallbackPanel(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& host,
                                   saeot::FontSubOwnerTier ownerTier,
                                   saeot::WinUiFontComponent winUiComp,
                                   int commonIdx,
                                   const std::wstring& effectiveFont,
                                   const saeot::FontSubCycleReport& cycleReport);
    winrt::Microsoft::UI::Xaml::UIElement BuildSlotRegionFallbackChipControl(
        const std::wstring& fontName,
        saeot::FontSubOwnerTier ownerTier,
        saeot::WinUiFontComponent winUiComp,
        int commonIdx,
        saeot::FontUnicodeRegion region,
        bool cycleBlocked = false);
    void UpdateAllCommonStylePreviews();
    void EnsureFontSuggestionCache();
    void PopulateAutoSuggestItems(winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBox const& box,
                                  const std::wstring& query,
                                  bool openWhenEmpty = false);
    void PopulateAutoSuggestItemsForRegion(winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBox const& box,
                                           saeot::FontUnicodeRegion region,
                                           const std::wstring& query,
                                           bool openWhenEmpty = false);
    void AttachAutoSuggestOpenOnPointer(winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBox const& box);
    void AttachAutoSuggestOpenOnPointerForRegion(winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBox const& box,
                                                 saeot::FontUnicodeRegion region);
    void HandleCommonStyleCommit(int which, const std::wstring& value);
    void RebuildFontSubRuleList();
    void ScheduleRebuildFontSubRuleList();
    void UpdateFontSubSaveStatusLine();
    void UpdateFontSubRebootBanner();
    bool m_fontSubRebootPending    = false;
    void CommitActiveChipEditorValue(const ActiveFontChipEditor& ed, const std::wstring& rawText);
    winrt::Microsoft::UI::Xaml::UIElement BuildFontChipControl(
        const std::wstring& fontName,
        const std::wstring& displayLabel,
        size_t ruleIdx,
        bool isTarget,
        size_t srcIdx,
        bool cycleBlocked = false);
    winrt::Microsoft::UI::Xaml::UIElement BuildRegionFallbackChipControl(
        const std::wstring& fontName,
        size_t ruleIdx,
        saeot::FontUnicodeRegion region,
        bool cycleBlocked = false);
    winrt::Microsoft::UI::Xaml::UIElement BuildInlineFontEditorControl(
        const ActiveFontChipEditor& ed,
        const std::wstring& initialText);

    // macOS Keyboard Input page helpers
    struct MacShortcutTileUi {
        const saeot::MacOptionShortcutDef*                 def = nullptr;
        winrt::Microsoft::UI::Xaml::Controls::Border       card{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::CheckBox     chk{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock    keycap{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock    nameTb{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Border       deadPill{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock    deadLbl{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Border       symBox{ nullptr };
    };
    // System Theme Color Shell & Antigravity-Style Scroll Depth Shadows
    void ApplySystemThemeShellSurfaces(bool isDark);
    void UpdateWindowBorderColor(winrt::Windows::UI::Color fallbackBorder);
    void UpdateViewportChromeForNavDisplayMode();
    void InstallScrollDepthShadowWatchers();
    void UpdateActivePageScrollDepthShadows();
    void ScheduleScrollDepthShadowUpdate();

    void SelectMacInputSubTab(int tabIdx);
    void UpdateMacInputTabChrome();
    void RefreshMacIdeBridgeStatusPanels();
    void EnsureMacShortcutTilesBuilt();
    void SyncMacInputFromBackend(bool forceResetDraft);
    void RefreshMacInputShortcutTilesUi();
    void ApplyMacShortcutSearchFilter();
    void UpdateMacCompatSummaryAndBadge();
    void ShowMacCompatFeedback(const std::wstring& msg, const wchar_t* tone);
    void RebuildMacCompatUserLists();
    void EnsureMacCompatBuiltInListBuilt(bool forceRebuild);
    void ApplyMacCompatSearchFilter();
    void AddMacCompatExclusionFromInput();
    void UpdateMacInputSaveStatusLine();

    // Update page state machine (single-source-of-truth via EvaluateUpdateDialogPolicy)
    saeot::UpdateDialogPolicy BuildUpdatePolicy() const;
    void SyncCachedUpdateFromBackend();
    void UpdateTitleBarBrandIconForCurrentDpi();
    void UpdateMinWindowSizeForCurrentDpi();
    void ApplyResolvedWindowGeometry(const saeot::ResolvedWindowPlacement& placement, bool allowImmediateMaximize);
    void ApplyRestoredNavPaneState();
    void EnsureWindowVisibleOnCurrentDisplays();
    void RecordCurrentNormalWindowBounds();
    void ScheduleSaveWindowState();
    void FlushPendingWindowStateSave();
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
    winrt::Microsoft::UI::Xaml::DispatcherTimer m_winStateSaveTimer{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_flashedBtn{ nullptr };
    std::wstring m_flashedRestoreKey;

    HWND m_hwnd = nullptr;
    bool m_windowActive = true;
    winrt::Windows::UI::Color m_lastViewportBorder{ 255, 50, 56, 68 };
    bool m_allowRealClose = false;
    bool m_restoringWindowPlacement = false;
    bool m_pendingMaximizeOnShow = false;
    bool m_desiredNavPaneOpen = true;
    bool m_navPaneStateRestored = false;
    bool m_winStateDirty = false;
    saeot::SettingsWindowSavedState m_trackedWinState{};
    bool m_syncingUi = true; // Stay true during InitializeComponent() so early Slider/Combo events never read unconstructed siblings!
    bool m_tuningEditUnlocked = false; // Locked by default every time Settings opens; unlocks only when user clicks Edit
    saeot::ui::UiNavPage m_currentPage = saeot::ui::UiNavPage::Rendering;

    // Responsive layout breakpoint tracking
    int    m_lastCompactTier = -1;
    int    m_titleBarTier    = -1;
    double m_lastRootWinW    = 0.0;
    int    m_lastBrandIconPx = 0;

    // Collapsible cards registry
    struct CollapsibleCardBinding {
        winrt::Microsoft::UI::Xaml::Controls::Button   btn{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::FontIcon chevron{ nullptr };
        winrt::Microsoft::UI::Xaml::UIElement          body{ nullptr };
        bool                                           expanded = true;
    };
    std::vector<CollapsibleCardBinding> m_collapsibleCards;

    // Live preview cache & editable attributes
    int   m_lastPrevW = 0;
    int   m_lastPrevH = 0;
    float m_lastPrevScale = 0.0f;
    std::vector<uint8_t> m_previewBgra;
    saeot::ui::LivePreviewOptions m_previewOpts{};
    std::vector<std::wstring> m_previewFontChoices;
    bool  m_previewControlsInited = false;

    // Live bidirectional NFC <-> NFD test state
    bool  m_nfdTestInitialized = false;
    bool  m_syncingNfdTest     = false;

    // Per-app independent Subpixel/Grayscale antialiasing entries
    std::vector<saeot::AppAaEntry> m_appAaEntries;
    bool  m_appAaScanned = false;

    // EBDT, Generic Caches & Diag cached rows
    std::vector<saeot::EbdtFontInfo> m_ebdtRows;
    saeot::ui::SaeotCacheSummary m_genericCacheSummary{};
    saeot::ui::SaeotCacheKind    m_genericCacheKind = saeot::ui::SaeotCacheKind::UnhintMirror;
    std::vector<saeot::DiagFailureRecord> m_diagRows;
    std::wstring m_currentDiagDetail;
    bool m_ebdtRebuilding = false;

    // Diagnostics sub-tab & real-time Saeot-scoped Performance Monitor state
    struct PerfProcRowUi {
        DWORD        pid = 0;
        std::wstring procLower;
        std::wstring lastCpu;
        std::wstring lastGpu;
        std::wstring lastMem;
        std::wstring lastIo;
        std::wstring lastTitle;
        std::wstring lastMode;
        std::wstring lastTip;
        winrt::Microsoft::UI::Xaml::Controls::Grid      row{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock tbCpu{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock tbGpu{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock tbMem{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock tbIo{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock tbTitle{ nullptr };
    };
    int      m_diagActiveTab  = 0;  // 0 = Logs, 1 = Performance, 2 = EBDT Mirror Cache
    int      m_diagHoveredTab = -1;
    bool     m_generalUpdateAvail = false;
    bool     m_perfPaused     = false;
    bool     m_perfSpecsLoaded = false;
    bool     m_perfHasSnapshot = false;
    bool     m_perfProcRowsDark = false;
    std::wstring m_perfProcRowsLang;
    std::vector<PerfProcRowUi> m_perfProcRows;
    winrt::Microsoft::UI::Xaml::DispatcherTimer m_perfTimer{ nullptr };
    std::atomic<bool> m_perfSampleInFlight{ false };
    std::atomic<bool> m_perfClosing{ false };
    std::mutex m_perfMonitorMutex;
    std::unique_ptr<saeot::SaeotPerfMonitor> m_perfMonitor;
    saeot::SaeotSystemSpecs  m_perfSpecs{};
    saeot::SaeotPerfSnapshot m_perfSnapshot{};
    std::thread m_perfWorker;

    // Diagnostics split-pane resize state
    double   m_diagDetailRatio         = 0.44;
    bool     m_diagSideBySide          = false;
    bool     m_diagDetailExpanded      = false;
    bool     m_diagEffectiveSideBySide = false;
    bool     m_diagCanSideBySide       = false;
    bool     m_diagSplitterHovered     = false;
    bool     m_diagSplitterDragging    = false;
    uint32_t m_diagDragPointerId       = 0;
    double   m_diagDragStartCoord      = 0.0;
    double   m_diagDragStartDetailPx   = 0.0;
    bool     m_diagLayoutLoadedFromBe  = false;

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

    // Post-upgrade dialog guard & managed ComboBox popups (scroll/bounds dismissal)
    bool m_postUpgradeDialogOpen = false;
    std::vector<winrt::Microsoft::UI::Xaml::Controls::ComboBox> m_managedComboBoxes;
    int m_winUiNativeSizesPt[saeot::kWinUiFontComponentCount]{ 9, 9, 9, 9, 9, 9, 9 };

    // Font Substitution page state
    saeot::FontSubstitutionSettings m_fontSubDraft{};
    std::vector<saeot::FontUnicodeRegionMask> m_ruleExtraAddedRegions;
    int      m_fontSubActiveTab = 0;  // 0 = Font Group Rules (1st), 1 = Windows UI System Fonts (2nd), 2 = Common Style Fonts (3rd)
    int      m_fontSubHoveredTab = -1; // -1 = none, 0..2 = hovered Chrome tab index
    WinUiComponentCardUi m_winUiCards[saeot::kWinUiFontComponentCount];
    std::function<void()> m_commonSyncButtons[3];
    bool     m_winUiCardsBuilt = false;
    bool     m_winUiPreviewWired = false;
    int      m_hoveredWinUiPreviewComp = -1;
    int      m_selectedWinUiPreviewComp = -1;
    int      m_highlightedWinUiCardIdx = -1;
    winrt::Microsoft::UI::Xaml::DispatcherTimer m_winUiFocusFlashTimer{ nullptr };
    std::wstring m_cachedWallpaperPath;
    uint64_t m_cachedWallpaperMtime = 0;
    winrt::Microsoft::UI::Xaml::Media::ImageBrush m_cachedWallpaperBrush{ nullptr };
    uint64_t m_fontSubSyncedRev = 0;
    bool     m_fontSubDirty = false;
    bool     m_fontSubRebuildQueued = false;
    bool     m_fontSubSlotRefreshQueued = false;
    ULONGLONG m_suppressFontAutoOpenUntilTick = 0;
    ActiveFontChipEditor m_activeFontEditor{};
    winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBox m_activeInlineEditorBox{ nullptr };
    std::function<void()> m_activeInlineSyncCopyPaste;
    std::wstring m_internalCopiedFontName; // Strictly in-app memory buffer (NEVER uses Windows system clipboard!)
    winrt::Microsoft::UI::Xaml::DispatcherTimer m_fontCopyFlashTimer{ nullptr };
    winrt::weak_ref<winrt::Microsoft::UI::Xaml::Controls::Button> m_fontCopyFlashedBtn;
    std::vector<winrt::weak_ref<winrt::Microsoft::UI::Xaml::Controls::Button>> m_fontSubDynamicPasteButtons;
    uint64_t m_fontSuggestScrollSeq = 0;
    std::vector<winrt::SaeotWinUI::FontSuggestionItem> m_allFontSuggestionItems;
    std::unordered_map<std::wstring, size_t> m_fontSuggestionIndexByLower;
    size_t m_cachedSystemFontCount = 0;

    // macOS Keyboard Input page state
    saeot::MacInputSettings m_macInputDraft{};
    int      m_macInputActiveTab      = 0;  // 0 = Special Chars, 1 = Subword Nav, 2 = Compatibility (Exclusions)
    int      m_macInputHoveredTab     = -1;

    // Live Windows system accent/theme color listener
    winrt::Windows::UI::ViewManagement::UISettings m_uiSettings{};
    winrt::event_token m_uiColorValuesChangedToken{};
    bool     m_hasUiColorToken = false;
    int64_t  m_navIsPaneOpenPropToken = 0;
    bool     m_hasNavIsPaneOpenPropToken = false;
    ULONGLONG m_navPaneTransitionLockUntilTick = 0;
    double   m_navPaneLockRootW = 0.0;
    bool     m_navSplitViewSnapWired = false;
    bool     m_inSnapNavSplitView = false;
    uint64_t m_macInputSyncedRev      = 0;
    bool     m_macInputDirty          = false;
    bool     m_macTilesBuilt          = false;
    bool     m_macCompatBuiltInBuilt  = false;
    int      m_macSandboxAnchor       = -1;
    std::vector<MacShortcutTileUi> m_macShortcutTiles;
    struct CompatBuiltInRowUi {
        winrt::Microsoft::UI::Xaml::Controls::Border row{ nullptr };
        std::wstring procLower;
        std::wstring catLower;
    };
    std::vector<CompatBuiltInRowUi> m_macCompatBuiltInRows;

    // System Settings page helpers & state (Shell Icon Overlays)
    void PopulateSystemIconCombos();
    void SyncSystemIconsFromBackend(bool forceResetDraft);
    void RefreshSystemIconPreviews();
    void UpdateSystemIconsStatusLine(const std::wstring& customMsg = {});
    void ExecuteSystemIconsApply(bool restartExplorer, bool resetToDefault);
    std::wstring BrowseForIcoFilePath();

    saeot::SystemIconSettings m_sysIconsDraft{};
    uint64_t m_sysIconsSyncedRev = 0;
    bool     m_sysIconsDirty     = false;
    bool     m_sysIconsBusy      = false;

    // Rendering / Compatibility sub-tab state
    int      m_renderingActiveTab  = 0;  // 0 = Rendering, 1 = Compatibility (Exclusions)
    int      m_renderingHoveredTab = -1;
    std::vector<saeot::UserExclusionEntry> m_compatUserEntries;
    uint64_t m_compatSyncedRev     = 0;
    bool     m_compatBuiltInBuilt  = false;
    std::vector<CompatBuiltInRowUi> m_compatBuiltInRows;

    // 2-tier Font Suggestion Marquee auto-scroll state (0% CPU when no font dropdown is open)
    struct FontMarqueeEntry {
        winrt::weak_ref<winrt::Microsoft::UI::Xaml::Controls::Grid>             viewport;
        winrt::weak_ref<winrt::Microsoft::UI::Xaml::Controls::TextBlock>        textBlock;
        winrt::weak_ref<winrt::Microsoft::UI::Xaml::Media::TranslateTransform>  xform;
        std::wstring lastText;
        double       lastClipW = -1.0;
        ULONGLONG    startTick = 0;
    };
    void RegisterOrUpdateFontMarquee(winrt::Windows::Foundation::IInspectable const& sender);
    void TickFontSuggestionMarquees();
    winrt::Microsoft::UI::Xaml::DispatcherTimer m_fontMarqueeTimer{ nullptr };
    std::vector<FontMarqueeEntry> m_fontMarquees;

    // 1000-Stage Continuous Snake Game & High Score Table helpers & state
    void ReloadAndRenderSnakeHighScores();
    void RenderSnakeHighScoresListUi();
    void SetSnakeScoreSortColumn(saeot::SnakeScoreSortColumn col);
    void StartSnakeChallengeSession();
    void EndSnakeChallengeSession(bool navigateToGeneral);
    void UpdateSnakeHudAndOverlayUi();
    void UpdateSnakeStageBannerUi();
    void RenderSnakeFrameToCanvas();
    void OnSnakeLoopTick();
    void RecordSnakeScoreIfEligible();

    saeot::SnakeGameEngine m_snakeEngine{};
    std::vector<saeot::SnakeHighScoreEntry> m_snakeHighScores;
    saeot::SnakeScoreSortColumn m_snakeSortCol  = saeot::SnakeScoreSortColumn::Score;
    bool m_snakeSortDesc                        = true;
    bool m_snakeSessionActive                   = false;
    bool m_snakeLastRunMadeTop10                = false;
    int m_snakeStepAccumMs                      = 0;
    ULONGLONG m_snakeLastFrameTick              = 0;
    winrt::Microsoft::UI::Xaml::DispatcherTimer m_snakeTimer{ nullptr };
    winrt::Microsoft::UI::Xaml::Media::Imaging::WriteableBitmap m_snakeBitmap{ nullptr };
    std::vector<uint8_t> m_snakeBgra;
};

} // namespace winrt::SaeotWinUI::implementation

namespace winrt::SaeotWinUI::factory_implementation {
struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow> {};
}
