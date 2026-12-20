#pragma once
#include "MainWindow.g.h"
#include "FontSuggestionItem.h"
#include "TrayBackend.h"

#include <atomic>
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

    void OnToggleActiveClick(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnApplyClick(winrt::Windows::Foundation::IInspectable const&,
                      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnResetClick(winrt::Windows::Foundation::IInspectable const&,
                      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnEmergencyClick(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

    // Font Substitution Page events
    void OnCommonStyleEnableChanged(winrt::Windows::Foundation::IInspectable const&,
                                    winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnCommonSansTextChanged(winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBox const&,
                                 winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBoxTextChangedEventArgs const&);
    void OnCommonSansSuggestionChosen(winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBox const&,
                                      winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBoxSuggestionChosenEventArgs const&);
    void OnCommonSansQuerySubmitted(winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBox const&,
                                    winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBoxQuerySubmittedEventArgs const&);
    void OnCommonSansGotFocus(winrt::Windows::Foundation::IInspectable const&,
                              winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnCommonSansLostFocus(winrt::Windows::Foundation::IInspectable const&,
                               winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnClearCommonSansClick(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

    void OnCommonSerifTextChanged(winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBox const&,
                                  winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBoxTextChangedEventArgs const&);
    void OnCommonSerifSuggestionChosen(winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBox const&,
                                       winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBoxSuggestionChosenEventArgs const&);
    void OnCommonSerifQuerySubmitted(winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBox const&,
                                     winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBoxQuerySubmittedEventArgs const&);
    void OnCommonSerifGotFocus(winrt::Windows::Foundation::IInspectable const&,
                               winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnCommonSerifLostFocus(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnClearCommonSerifClick(winrt::Windows::Foundation::IInspectable const&,
                                 winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

    void OnCommonMonoTextChanged(winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBox const&,
                                 winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBoxTextChangedEventArgs const&);
    void OnCommonMonoSuggestionChosen(winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBox const&,
                                      winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBoxSuggestionChosenEventArgs const&);
    void OnCommonMonoQuerySubmitted(winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBox const&,
                                    winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBoxQuerySubmittedEventArgs const&);
    void OnCommonMonoGotFocus(winrt::Windows::Foundation::IInspectable const&,
                              winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnCommonMonoLostFocus(winrt::Windows::Foundation::IInspectable const&,
                               winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnClearCommonMonoClick(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

    void OnFontSubTabRulesClick(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnFontSubTabWinUiClick(winrt::Windows::Foundation::IInspectable const&,
                                winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnFontSubTabCommonClick(winrt::Windows::Foundation::IInspectable const&,
                                 winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnWinUiFontEnableChanged(winrt::Windows::Foundation::IInspectable const&,
                                  winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

    void OnAddFontSubRuleClick(winrt::Windows::Foundation::IInspectable const&,
                               winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnFontSubMasterEnableChanged(winrt::Windows::Foundation::IInspectable const&,
                                      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
    void OnFontSubSaveApplyClick(winrt::Windows::Foundation::IInspectable const&,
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
    void UpdateTitleBarPassthroughRegions();
    void ScheduleTitleBarPassthroughUpdate();
    void ApplyResponsiveLayout(double contentWidth);
    void SelectPage(saeot::ui::UiNavPage page);
    void SyncControlsFromEditingConfig();
    void SetOpticalTuningEditUnlocked(bool unlocked);
    void UpdateOpticalTuningLockUi();
    void RefreshHeroAndBadges();
    void RefreshLivePreviewBitmap(bool forceRedraw);
    void PopulateEbdtList();
    void PopulateDiagList();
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
        winrt::Microsoft::UI::Xaml::Controls::Border         card{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock      title{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock      sub{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Button         clearBtn{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBox box{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Border         previewBorder{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock      previewText{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Border         adjBorder{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock      adjText{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::StackPanel     fallbackHost{ nullptr };
    };
    void SelectFontSubSubTab(int tabIdx);
    void UpdateFontSubTabChrome();
    void InitializeWinUiFontCards();
    void HandleWinUiFontCommit(saeot::WinUiFontComponent comp, const std::wstring& value);
    void RefreshFontSubPriorityAndPreviews();
    void ScheduleRefreshFontSubPriorityAndPreviews();
    void UpdateWinUiLivePreview(const saeot::FontSubPriorityReport& report);
    void SyncFontSubFromBackend(bool forceResetDraft);
    void UpdateCommonStylePreview(int commonIdx,
                                  winrt::Microsoft::UI::Xaml::Controls::Border const& cardBorder,
                                  winrt::Microsoft::UI::Xaml::Controls::Border const& previewBorder,
                                  winrt::Microsoft::UI::Xaml::Controls::TextBlock const& previewTb,
                                  winrt::Microsoft::UI::Xaml::Controls::Button const& clearBtn,
                                  winrt::Microsoft::UI::Xaml::Controls::Border const& adjBorder,
                                  winrt::Microsoft::UI::Xaml::Controls::TextBlock const& adjTb,
                                  winrt::Microsoft::UI::Xaml::Controls::StackPanel const& fallbackHost,
                                  const saeot::CommonStyleResolution& res,
                                  const saeot::FontSubCycleReport& cycleReport,
                                  bool isMono);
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
    void ShowFontSubRebootRequiredDialog(const saeot::LegacySystemFontSyncResult& syncRes);
    bool m_fontSubRebootDialogOpen = false;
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
    bool m_tuningEditUnlocked = false; // Locked by default every time Settings opens; unlocks only when user clicks Edit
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

    // Font Substitution page state
    saeot::FontSubstitutionSettings m_fontSubDraft{};
    int      m_fontSubActiveTab = 0; // 0 = Font Group Rules (1st), 1 = Windows UI System Fonts (2nd), 2 = Common Style Fonts (3rd)
    WinUiComponentCardUi m_winUiCards[saeot::kWinUiFontComponentCount];
    bool     m_winUiCardsBuilt = false;
    uint64_t m_fontSubSyncedRev = 0;
    bool     m_fontSubDirty = false;
    bool     m_fontSubRebuildQueued = false;
    bool     m_fontSubSlotRefreshQueued = false;
    ActiveFontChipEditor m_activeFontEditor{};
    winrt::Microsoft::UI::Xaml::Controls::AutoSuggestBox m_activeInlineEditorBox{ nullptr };
    std::vector<winrt::SaeotWinUI::FontSuggestionItem> m_allFontSuggestionItems;
    std::unordered_map<std::wstring, size_t> m_fontSuggestionIndexByLower;
    size_t m_cachedSystemFontCount = 0;
};

} // namespace winrt::SaeotWinUI::implementation

namespace winrt::SaeotWinUI::factory_implementation {
struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow> {};
}
