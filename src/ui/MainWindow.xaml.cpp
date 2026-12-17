#include "pch.h"
#include "MainWindow.xaml.h"
#if __has_include("MainWindow.g.cpp")
#include "MainWindow.g.cpp"
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace winrt;
using namespace winrt::Microsoft::UI;
using namespace winrt::Microsoft::UI::Dispatching;
using namespace winrt::Microsoft::UI::Windowing;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Controls::Primitives;
using namespace winrt::Microsoft::UI::Xaml::Media;
using namespace winrt::Microsoft::UI::Xaml::Media::Imaging;
using namespace winrt::Windows::UI;
using namespace saeot;
using namespace saeot::ui;

namespace {

inline hstring W2H(const std::wstring& s) {
    return hstring(s);
}

inline SolidColorBrush MakeBrush(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
    return SolidColorBrush(Color{ a, r, g, b });
}

// Wrap-safe button label helper: guarantees button strings NEVER clip in any language or window width.
void SetButtonLabel(Button const& btn, const std::wstring& text) {
    if (!btn) return;
    TextBlock tb;
    tb.Text(W2H(text));
    tb.TextWrapping(TextWrapping::Wrap);
    tb.TextAlignment(TextAlignment::Center);
    tb.HorizontalAlignment(HorizontalAlignment::Center);
    tb.VerticalAlignment(VerticalAlignment::Center);
    btn.Content(tb);
}

void SetHyperlinkLabel(HyperlinkButton const& btn, const std::wstring& text) {
    if (!btn) return;
    TextBlock tb;
    tb.Text(W2H(text));
    tb.TextWrapping(TextWrapping::Wrap);
    btn.Content(tb);
}

void SetToggleHeader(ToggleSwitch const& ts, const std::wstring& text) {
    if (!ts) return;
    TextBlock tb;
    tb.Text(W2H(text));
    tb.TextWrapping(TextWrapping::Wrap);
    ts.Header(tb);
    ts.OnContent(box_value(W2H(i18n::Tr("gui.toggle.on"))));
    ts.OffContent(box_value(W2H(i18n::Tr("gui.toggle.off"))));
}

std::wstring FormatTwoDecimals(float v) {
    wchar_t buf[32]{};
    swprintf_s(buf, L"%.2f", static_cast<double>(v));
    return buf;
}

struct ToneBrushes {
    SolidColorBrush bg;
    SolidColorBrush border;
    SolidColorBrush title;
    SolidColorBrush dot;
};

ToneBrushes GetToneBrushes(const wchar_t* tone, bool dark) {
    if (wcscmp(tone, L"Emerald") == 0) {
        return dark
            ? ToneBrushes{ MakeBrush(17, 42, 34),  MakeBrush(31, 89, 71),  MakeBrush(110, 231, 183), MakeBrush(16, 185, 129) }
            : ToneBrushes{ MakeBrush(236, 253, 245), MakeBrush(167, 243, 208), MakeBrush(6, 95, 70), MakeBrush(16, 185, 129) };
    }
    if (wcscmp(tone, L"Amber") == 0) {
        return dark
            ? ToneBrushes{ MakeBrush(46, 35, 18),  MakeBrush(110, 78, 27), MakeBrush(252, 211, 77),  MakeBrush(245, 158, 11) }
            : ToneBrushes{ MakeBrush(255, 251, 235), MakeBrush(253, 230, 138), MakeBrush(146, 64, 14), MakeBrush(245, 158, 11) };
    }
    if (wcscmp(tone, L"Red") == 0) {
        return dark
            ? ToneBrushes{ MakeBrush(46, 22, 24),  MakeBrush(110, 40, 46), MakeBrush(252, 165, 165), MakeBrush(239, 68, 68) }
            : ToneBrushes{ MakeBrush(254, 242, 242), MakeBrush(254, 202, 202), MakeBrush(153, 27, 27), MakeBrush(239, 68, 68) };
    }
    if (wcscmp(tone, L"Blue") == 0) {
        return dark
            ? ToneBrushes{ MakeBrush(20, 34, 56),  MakeBrush(39, 71, 117), MakeBrush(147, 197, 253), MakeBrush(59, 130, 246) }
            : ToneBrushes{ MakeBrush(239, 246, 255), MakeBrush(191, 219, 254), MakeBrush(30, 64, 175), MakeBrush(59, 130, 246) };
    }
    // Slate / Neutral
    return dark
        ? ToneBrushes{ MakeBrush(38, 40, 46),  MakeBrush(66, 71, 82),  MakeBrush(226, 232, 240), MakeBrush(148, 163, 184) }
        : ToneBrushes{ MakeBrush(248, 250, 252), MakeBrush(203, 213, 225), MakeBrush(51, 65, 85), MakeBrush(100, 116, 139) };
}

std::wstring FormatDiagDetailText(const DiagFailureRecord& r) {
    const bool ko = (i18n::GetActiveLanguageCode() == L"ko");
    DiagUserExplanation ex = ExplainDiagFailureForUser(r, ko);
    std::wstring txt;
    txt += i18n::Tr("gui.diag.sec_cause") + L"\n  " + ex.causeExplain + L"\n\n";
    txt += i18n::Tr("gui.diag.sec_code") + L"\n  " + ex.codeLabel +
           (ex.codeExplain.empty() ? L"" : (L" — " + ex.codeExplain)) + L"\n\n";
    txt += i18n::Tr("gui.diag.sec_action") + L"\n  " + ex.actionHint + L"\n\n";
    txt += i18n::Tr("gui.diag.sec_tech") + L"\n";
    txt += L"  Process:  " + r.proc + L" (PID " + std::to_wstring(r.pid) + L", " + r.arch + L")\n";
    if (!r.path.empty()) txt += L"  Path:     " + r.path + L"\n";
    txt += L"  Time:     " + r.ts + L"\n";
    txt += L"  Event:    " + r.category + L" / " + r.event + (r.site.empty() ? L"" : (L" @ " + r.site)) + L"\n";
    if (!r.detail.empty()) txt += L"  Detail:   " + r.detail + L"\n";
    txt += L"  Log File: " + ResolveActiveErrorLogPath();
    return txt;
}

} // namespace

namespace winrt::SaeotWinUI::implementation {

MainWindow::MainWindow() {
    InitializeComponent();
    m_dispatcher = DispatcherQueue::GetForCurrentThread();

    if (auto winNative = this->try_as<::IWindowNative>()) {
        winNative->get_WindowHandle(&m_hwnd);
    }

    ConfigureWindowChrome();

    // Setup update cooldown timer (250ms tick while any update/recheck cooldown or installer launch watch is active)
    m_updateCooldownTimer = DispatcherTimer();
    m_updateCooldownTimer.Interval(std::chrono::milliseconds(250));
    m_updateCooldownTimer.Tick([this](auto&&, auto&&) {
        if (m_updPhase == UpdateDialogPhase::Launching &&
            !m_updWorkerRunning.load() &&
            !IsTrayUpgradeRecentlyLaunched() &&
            !IsSaeotUpgradeOrSetupActive() &&
            !Backend().upgradeOpInFlight.load()) {
            m_updPhase = UpdateDialogPhase::Available;
            m_updStatusDetail = !m_updResult.setupAssetName.empty() ? m_updResult.setupAssetName : m_updResult.releaseUrl;
        }
        SyncUpdatePageUi();
    });

    // Setup copy-flash feedback timer (1600ms)
    m_copyFlashTimer = DispatcherTimer();
    m_copyFlashTimer.Interval(std::chrono::milliseconds(1600));
    m_copyFlashTimer.Tick([this](auto&&, auto&&) {
        m_copyFlashTimer.Stop();
        if (m_flashedBtn && !m_flashedRestoreKey.empty()) {
            std::string keyUtf8;
            for (wchar_t c : m_flashedRestoreKey) keyUtf8.push_back(static_cast<char>(c));
            SetButtonLabel(m_flashedBtn, i18n::Tr(keyUtf8.c_str()));
        }
        m_flashedBtn = nullptr;
        m_flashedRestoreKey.clear();
    });

    // Hide instead of closing when user clicks 'X', keeping tray resident!
    AppWindow().Closing([this](winrt::Microsoft::UI::Windowing::AppWindow const&, AppWindowClosingEventArgs const& args) {
        if (m_allowRealClose || Backend().shuttingDownTray) {
            return;
        }
        if (m_updPhase == UpdateDialogPhase::Downloading) {
            args.Cancel(true);
            return;
        }
        args.Cancel(true);
        AppWindow().Hide();
    });

    // Wire backend window handle
    SetMainWindowHwnd(m_hwnd);

    // Populate localized strings, theme, controls, and initial state
    RefreshLocalization();
    ApplyTheme(Backend().uiDarkMode);
    SelectPage(UiNavPage::Rendering);
    RefreshFromBackend();
}

MainWindow::~MainWindow() {
    m_updClosing.store(true);
    if (m_updateCooldownTimer) m_updateCooldownTimer.Stop();
    if (m_copyFlashTimer) m_copyFlashTimer.Stop();
    if (m_updWorker.joinable()) m_updWorker.join();
    ReleaseUpgradeOpSlot();
}

HWND MainWindow::GetHwnd() const noexcept {
    return m_hwnd;
}

void MainWindow::ConfigureWindowChrome() {
    ExtendsContentIntoTitleBar(true);
    SetTitleBar(AppTitleBar());

    auto appWin = AppWindow();
    const std::wstring icoPath = EnsureCachedBrandIconFile();
    if (!icoPath.empty()) {
        appWin.SetIcon(W2H(icoPath));
    }

    // Responsive initial size clamped cleanly to current monitor work area
    int targetW = 1060;
    int targetH = 840;
    UINT dpi = m_hwnd ? GetDpiForWindow(m_hwnd) : GetDpiForSystem();
    if (dpi == 0) dpi = 96;
    int physW = MulDiv(targetW, static_cast<int>(dpi), 96);
    int physH = MulDiv(targetH, static_cast<int>(dpi), 96);

    if (auto presenter = appWin.Presenter().try_as<OverlappedPresenter>()) {
        presenter.PreferredMinimumWidth(MulDiv(460, static_cast<int>(dpi), 96));
        presenter.PreferredMinimumHeight(MulDiv(420, static_cast<int>(dpi), 96));
    }

    HMONITOR mon = m_hwnd ? MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST)
                          : MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{ sizeof(mi) };
    if (GetMonitorInfoW(mon, &mi)) {
        const int workW = (mi.rcWork.right - mi.rcWork.left) - 48;
        const int workH = (mi.rcWork.bottom - mi.rcWork.top) - 48;
        physW = std::min(physW, std::max(560, workW));
        physH = std::min(physH, std::max(460, workH));
        appWin.Resize({ physW, physH });
        int cx = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - physW) / 2;
        int cy = mi.rcWork.top  + ((mi.rcWork.bottom - mi.rcWork.top) - physH) / 2;
        appWin.Move({ cx, cy });
    } else {
        appWin.Resize({ physW, physH });
    }

    // Transparent caption buttons blending cleanly into Mica titlebar
    if (AppWindowTitleBar::IsCustomizationSupported()) {
        auto tb = appWin.TitleBar();
        tb.ButtonBackgroundColor(winrt::Microsoft::UI::Colors::Transparent());
        tb.ButtonInactiveBackgroundColor(winrt::Microsoft::UI::Colors::Transparent());
    }
}

void MainWindow::OnRootGridSizeChanged(IInspectable const&, SizeChangedEventArgs const& args) {
    const double winW = args.NewSize().Width;
    if (TitleVersionPill()) {
        TitleVersionPill().Visibility(winW >= 540.0 ? Visibility::Visible : Visibility::Collapsed);
    }
}

void MainWindow::OnContentHostSizeChanged(IInspectable const&, SizeChangedEventArgs const& args) {
    ApplyResponsiveLayout(args.NewSize().Width);
}

void MainWindow::ApplyResponsiveLayout(double contentWidth) {
    if (contentWidth <= 1.0) return;

    // 3 adaptive tiers:
    //   tier 2 (>= 680dp): 2-col optical tuning cards, 2-col options/toggles/lang, side-by-side headers, 24dp padding
    //   tier 1 (560..679dp): 1-col optical tuning cards (comfortable description width), 2-col options/toggles, 18dp padding
    //   tier 0 (< 560dp): 1-col everywhere, stacked hero/preview/about action buttons, 14dp padding
    const int tier = (contentWidth >= 680.0) ? 2 : (contentWidth >= 560.0 ? 1 : 0);
    if (tier == m_lastCompactTier) return;
    m_lastCompactTier = tier;

    const double padX = (tier == 2) ? 24.0 : (tier == 1 ? 18.0 : 14.0);
    if (RenderingContainer()) RenderingContainer().Padding({ padX, 16, padX, 16 });
    if (BottomActionBar())    BottomActionBar().Padding({ padX, 12, padX, 12 });
    if (PageEbdt())           PageEbdt().Padding({ padX, 16, padX, 18 });
    if (PageDiag())           PageDiag().Padding({ padX, 16, padX, 18 });
    if (UpdatesContainer())   UpdatesContainer().Padding({ padX, 16, padX, 24 });
    if (GeneralContainer())   GeneralContainer().Padding({ padX, 16, padX, 24 });

    const GridLength starLen{ 1.0, GridUnitType::Star };
    const GridLength zeroLen{ 0.0, GridUnitType::Pixel };
    const GridLength autoLen{ 1.0, GridUnitType::Auto };

    // 1. Hero status shortcut button, preview header metadata, Updates channel row & General StopAll button
    if (tier == 0) {
        HeroColRight().Width(zeroLen);
        Grid::SetRow(BtnHeroUpdateShortcut(), 1);
        Grid::SetColumn(BtnHeroUpdateShortcut(), 0);

        PreviewMetaCol().Width(zeroLen);
        Grid::SetRow(LblPreviewMeta(), 1);
        Grid::SetColumn(LblPreviewMeta(), 0);

        ColUpdChannelRight().Width(zeroLen);
        GridUpdChannelRow().ColumnSpacing(0);
        Grid::SetRow(ComboUpdateChannel(), 1);
        Grid::SetColumn(ComboUpdateChannel(), 0);

        ColAboutRight().Width(zeroLen);
        Grid::SetRow(BtnStopAll(), 1);
        Grid::SetColumn(BtnStopAll(), 0);
    } else {
        HeroColRight().Width(autoLen);
        Grid::SetRow(BtnHeroUpdateShortcut(), 0);
        Grid::SetColumn(BtnHeroUpdateShortcut(), 1);

        PreviewMetaCol().Width(autoLen);
        Grid::SetRow(LblPreviewMeta(), 0);
        Grid::SetColumn(LblPreviewMeta(), 1);

        ColUpdChannelRight().Width(autoLen);
        GridUpdChannelRow().ColumnSpacing(16);
        Grid::SetRow(ComboUpdateChannel(), 0);
        Grid::SetColumn(ComboUpdateChannel(), 1);

        ColAboutRight().Width(autoLen);
        Grid::SetRow(BtnStopAll(), 0);
        Grid::SetColumn(BtnStopAll(), 1);
    }

    // 2. Rendering 6 ComboBoxes (2x3 vs 1x6)
    if (tier == 0) {
        ColRendRight().Width(zeroLen);
        GridRenderingOptions().ColumnSpacing(0);
        Grid::SetRow(FieldPreset(), 0);        Grid::SetColumn(FieldPreset(), 0);
        Grid::SetRow(FieldPixelMode(), 1);     Grid::SetColumn(FieldPixelMode(), 0);
        Grid::SetRow(FieldHinting(), 2);       Grid::SetColumn(FieldHinting(), 0);
        Grid::SetRow(FieldSubpixel(), 3);      Grid::SetColumn(FieldSubpixel(), 0);
        Grid::SetRow(FieldLcdFilter(), 4);     Grid::SetColumn(FieldLcdFilter(), 0);
        Grid::SetRow(FieldChromiumBoost(), 5); Grid::SetColumn(FieldChromiumBoost(), 0);
    } else {
        ColRendRight().Width(starLen);
        GridRenderingOptions().ColumnSpacing(20);
        Grid::SetRow(FieldPreset(), 0);        Grid::SetColumn(FieldPreset(), 0);
        Grid::SetRow(FieldPixelMode(), 0);     Grid::SetColumn(FieldPixelMode(), 1);
        Grid::SetRow(FieldHinting(), 1);       Grid::SetColumn(FieldHinting(), 0);
        Grid::SetRow(FieldSubpixel(), 1);      Grid::SetColumn(FieldSubpixel(), 1);
        Grid::SetRow(FieldLcdFilter(), 2);     Grid::SetColumn(FieldLcdFilter(), 0);
        Grid::SetRow(FieldChromiumBoost(), 2); Grid::SetColumn(FieldChromiumBoost(), 1);
    }

    // 3. Optical Fine-Tuning 4 Cards (2x2 when >= 680dp, 1x4 below 680dp for generous description readability)
    if (tier < 2) {
        ColTuningRight().Width(zeroLen);
        GridTuningSliders().ColumnSpacing(0);
        Grid::SetRow(CardTuningStem(), 0);         Grid::SetColumn(CardTuningStem(), 0);
        Grid::SetRow(CardTuningGamma(), 1);        Grid::SetColumn(CardTuningGamma(), 0);
        Grid::SetRow(CardTuningContrast(), 2);     Grid::SetColumn(CardTuningContrast(), 0);
        Grid::SetRow(CardTuningDarkContrast(), 3); Grid::SetColumn(CardTuningDarkContrast(), 0);
    } else {
        ColTuningRight().Width(starLen);
        GridTuningSliders().ColumnSpacing(14);
        Grid::SetRow(CardTuningStem(), 0);         Grid::SetColumn(CardTuningStem(), 0);
        Grid::SetRow(CardTuningGamma(), 0);        Grid::SetColumn(CardTuningGamma(), 1);
        Grid::SetRow(CardTuningContrast(), 1);     Grid::SetColumn(CardTuningContrast(), 0);
        Grid::SetRow(CardTuningDarkContrast(), 1); Grid::SetColumn(CardTuningDarkContrast(), 1);
    }

    // 4. Feature Toggles (2x2 vs 1x4) & General Lang/Theme (2x1 vs 1x2)
    if (tier == 0) {
        ColFeatRight().Width(zeroLen);
        GridFeatureToggles().ColumnSpacing(0);
        Grid::SetRow(ToggleColorEmoji(), 0);    Grid::SetColumn(ToggleColorEmoji(), 0);
        Grid::SetRow(ToggleTitlebarEmoji(), 1); Grid::SetColumn(ToggleTitlebarEmoji(), 0);
        Grid::SetRow(ToggleIgnoreEbdt(), 2);    Grid::SetColumn(ToggleIgnoreEbdt(), 0);
        Grid::SetRow(PanelQuickEbdt(), 3);      Grid::SetColumn(PanelQuickEbdt(), 0);

        ColGenRight().Width(zeroLen);
        GridGenLangTheme().ColumnSpacing(0);
        Grid::SetRow(FieldLang(), 0);  Grid::SetColumn(FieldLang(), 0);
        Grid::SetRow(FieldTheme(), 1); Grid::SetColumn(FieldTheme(), 0);
    } else {
        ColFeatRight().Width(starLen);
        GridFeatureToggles().ColumnSpacing(16);
        Grid::SetRow(ToggleColorEmoji(), 0);    Grid::SetColumn(ToggleColorEmoji(), 0);
        Grid::SetRow(ToggleTitlebarEmoji(), 0); Grid::SetColumn(ToggleTitlebarEmoji(), 1);
        Grid::SetRow(ToggleIgnoreEbdt(), 1);    Grid::SetColumn(ToggleIgnoreEbdt(), 0);
        Grid::SetRow(PanelQuickEbdt(), 1);      Grid::SetColumn(PanelQuickEbdt(), 1);

        ColGenRight().Width(starLen);
        GridGenLangTheme().ColumnSpacing(20);
        Grid::SetRow(FieldLang(), 0);  Grid::SetColumn(FieldLang(), 0);
        Grid::SetRow(FieldTheme(), 0); Grid::SetColumn(FieldTheme(), 1);
    }
}

void MainWindow::ShowAndNavigate(UiNavPage page) {
    RefreshDiagFailureStatus(false);
    const SaeotUpdateChannel diskCh = LoadUpdateChannelFromIni();
    const bool chChanged = (diskCh != Backend().generalSettings.updateChannel);
    if (chChanged) {
        Backend().generalSettings.updateChannel = diskCh;
        if (m_updPhase != UpdateDialogPhase::Downloading && m_updPhase != UpdateDialogPhase::Launching) {
            m_updPhase = UpdateDialogPhase::Idle;
            m_updResult = {};
        }
    }

    // Always kick off a non-blocking background update check when Settings opens;
    // when a newer release exists, NavUpdateBadge + Updates tab notify automatically!
    // Avoid firing a duplicate concurrent GitHub API call when opening straight onto
    // an uncached Updates page (SelectPage(Updates) will run StartUpdateCheck immediately).
    bool hasChannelCache = false;
    {
        std::lock_guard<std::mutex> lock(Backend().updateMutex);
        hasChannelCache = Backend().hasCachedUpdate &&
                          Backend().cachedUpdate.channel == Backend().generalSettings.updateChannel;
    }
    const bool willRunPageCheck = (page == UiNavPage::Updates && m_updPhase == UpdateDialogPhase::Idle && !hasChannelCache);
    if (!willRunPageCheck) {
        TriggerAsyncUpdateCheck(/*notifyBalloon=*/false, chChanged);
    }

    SelectPage(page);
    RefreshFromBackend();

    auto appWin = AppWindow();
    if (auto presenter = appWin.Presenter().try_as<OverlappedPresenter>()) {
        if (presenter.State() == OverlappedPresenterState::Minimized) {
            presenter.Restore();
        }
    }
    appWin.Show();
    Activate();
    if (m_hwnd && IsWindow(m_hwnd)) {
        SetForegroundWindow(m_hwnd);
    }
}

void MainWindow::SelectPage(UiNavPage page) {
    m_currentPage = page;
    m_syncingUi = true;
    switch (page) {
        case UiNavPage::Rendering:   NavView().SelectedItem(NavItemRendering()); break;
        case UiNavPage::EbdtMirrors: NavView().SelectedItem(NavItemEbdt());      break;
        case UiNavPage::Diagnostics: NavView().SelectedItem(NavItemDiag());      break;
        case UiNavPage::Updates:     NavView().SelectedItem(NavItemUpdates());   break;
        case UiNavPage::General:     NavView().SelectedItem(NavItemGeneral());   break;
    }
    m_syncingUi = false;

    PageRendering().Visibility(page == UiNavPage::Rendering   ? Visibility::Visible : Visibility::Collapsed);
    PageEbdt().Visibility     (page == UiNavPage::EbdtMirrors ? Visibility::Visible : Visibility::Collapsed);
    PageDiag().Visibility     (page == UiNavPage::Diagnostics ? Visibility::Visible : Visibility::Collapsed);
    PageUpdates().Visibility  (page == UiNavPage::Updates     ? Visibility::Visible : Visibility::Collapsed);
    PageGeneral().Visibility  (page == UiNavPage::General     ? Visibility::Visible : Visibility::Collapsed);

    if (page == UiNavPage::Rendering) {
        RefreshLivePreviewBitmap(false);
    } else if (page == UiNavPage::EbdtMirrors) {
        if (!Backend().ebdtSummaryLoaded) {
            RefreshEbdtMirrorStatus(true, false);
        }
        PopulateEbdtList();
    } else if (page == UiNavPage::Diagnostics) {
        AcknowledgeDiagAlert();
        RefreshDiagFailureStatus(false);
        PopulateDiagList();
    } else if (page == UiNavPage::Updates) {
        SyncCachedUpdateFromBackend();
        SyncUpdatePageUi();
        if (m_updPhase == UpdateDialogPhase::Idle) {
            StartUpdateCheck(/*isInitial=*/true);
        }
    } else if (page == UiNavPage::General) {
        RefreshTermsAndAbout();
    }
}

void MainWindow::OnNavSelectionChanged(NavigationView const&, NavigationViewSelectionChangedEventArgs const& args) {
    if (m_syncingUi) return;
    auto item = args.SelectedItem().try_as<NavigationViewItem>();
    if (!item) return;
    auto tag = unbox_value_or<hstring>(item.Tag(), L"");
    if (tag == L"rendering")    SelectPage(UiNavPage::Rendering);
    else if (tag == L"ebdt")    SelectPage(UiNavPage::EbdtMirrors);
    else if (tag == L"diag")    SelectPage(UiNavPage::Diagnostics);
    else if (tag == L"updates") SelectPage(UiNavPage::Updates);
    else if (tag == L"general") SelectPage(UiNavPage::General);
}

void MainWindow::ApplyTheme(bool isDark) {
    auto themeKey = Backend().generalSettings.uiTheme;
    ElementTheme elemTheme = ElementTheme::Default;
    if (_wcsicmp(themeKey.c_str(), L"light") == 0) elemTheme = ElementTheme::Light;
    else if (_wcsicmp(themeKey.c_str(), L"dark") == 0) elemTheme = ElementTheme::Dark;

    RootGrid().RequestedTheme(elemTheme);
    ApplyTitlebarDarkMode(m_hwnd, isDark);

    if (AppWindowTitleBar::IsCustomizationSupported()) {
        auto tb = AppWindow().TitleBar();
        if (isDark) {
            tb.ButtonForegroundColor(Color{ 255, 240, 242, 245 });
            tb.ButtonHoverForegroundColor(winrt::Microsoft::UI::Colors::White());
            tb.ButtonHoverBackgroundColor(Color{ 30, 255, 255, 255 });
            tb.ButtonPressedBackgroundColor(Color{ 50, 255, 255, 255 });
            tb.ButtonInactiveForegroundColor(Color{ 255, 148, 163, 184 });
        } else {
            tb.ButtonForegroundColor(Color{ 255, 24, 24, 27 });
            tb.ButtonHoverForegroundColor(winrt::Microsoft::UI::Colors::Black());
            tb.ButtonHoverBackgroundColor(Color{ 18, 0, 0, 0 });
            tb.ButtonPressedBackgroundColor(Color{ 32, 0, 0, 0 });
            tb.ButtonInactiveForegroundColor(Color{ 255, 100, 116, 139 });
        }
    }

    RefreshHeroAndBadges();
    if (m_currentPage == UiNavPage::EbdtMirrors) PopulateEbdtList();
    if (m_currentPage == UiNavPage::Diagnostics) PopulateDiagList();
    if (m_currentPage == UiNavPage::Updates)     SyncUpdatePageUi();
    if (m_currentPage == UiNavPage::General)     RefreshTermsAndAbout();
}

void MainWindow::ApplySemanticCardStyle(Border const& card, TextBlock const& title, const wchar_t* tonePrefix) {
    ToneBrushes tb = GetToneBrushes(tonePrefix, Backend().uiDarkMode);
    card.Background(tb.bg);
    card.BorderBrush(tb.border);
    title.Foreground(tb.title);
}

void MainWindow::RefreshLocalization() {
    m_syncingUi = true;

    Title(W2H(BuildMainWindowTitle()));
    TitleBarAppName().Text(W2H(i18n::Tr("app.toast.brand")));
    const std::wstring verPill = kAppIsBetaBuild
        ? i18n::TrFmt("gui.banner.version_beta", kAppVersionW)
        : i18n::TrFmt("gui.banner.version", kAppVersionW);
    TitleVersionText().Text(W2H(verPill));

    // Nav items
    NavItemRendering().Content(box_value(W2H(i18n::Tr("gui.nav.rendering"))));
    NavItemEbdt().Content     (box_value(W2H(i18n::Tr("gui.nav.ebdt"))));
    NavItemDiag().Content     (box_value(W2H(i18n::Tr("gui.nav.diag"))));
    NavItemUpdates().Content  (box_value(W2H(i18n::Tr("gui.nav.updates"))));
    NavItemGeneral().Content  (box_value(W2H(i18n::Tr("gui.nav.general"))));

    // Page 1 labels
    LblPreviewHeading().Text  (W2H(i18n::Tr("gui.sec.preview")));
    LblSectionRendering().Text(W2H(i18n::Tr("gui.sec.rendering")));
    LblSectionTuning().Text   (W2H(i18n::Tr("gui.sec.tuning")));
    LblTuningSubtitle().Text  (W2H(i18n::Tr("gui.tuning.subtitle")));
    LblSectionFeatures().Text (W2H(i18n::Tr("gui.sec.features")));

    LblPreset().Text       (W2H(i18n::Tr("gui.lbl.style")));
    LblPixelMode().Text    (W2H(i18n::Tr("gui.lbl.pixel")));
    LblHinting().Text      (W2H(i18n::Tr("gui.lbl.hinting")));
    LblSubpixel().Text     (W2H(i18n::Tr("gui.lbl.subpixel")));
    LblLcdFilter().Text    (W2H(i18n::Tr("gui.lbl.lcdfilter")));
    LblChromiumBoost().Text(W2H(i18n::Tr("gui.lbl.chromium_boost")));

    // Optical Fine-Tuning user-friendly titles & detailed descriptions
    LblStemTitle().Text        (W2H(i18n::Tr("gui.tuning.stem.title")));
    LblStemDesc().Text         (W2H(i18n::Tr("gui.tuning.stem.desc")));
    LblGammaTitle().Text       (W2H(i18n::Tr("gui.tuning.gamma.title")));
    LblGammaDesc().Text        (W2H(i18n::Tr("gui.tuning.gamma.desc")));
    LblContrastTitle().Text    (W2H(i18n::Tr("gui.tuning.contrast.title")));
    LblContrastDesc().Text     (W2H(i18n::Tr("gui.tuning.contrast.desc")));
    LblDarkContrastTitle().Text(W2H(i18n::Tr("gui.tuning.dark_contrast.title")));
    LblDarkContrastDesc().Text (W2H(i18n::Tr("gui.tuning.dark_contrast.desc")));

    SetToggleHeader(ToggleColorEmoji(),    i18n::Tr("gui.chk.color_emoji"));
    SetToggleHeader(ToggleTitlebarEmoji(), i18n::Tr("gui.chk.titlebar_emoji"));
    SetToggleHeader(ToggleIgnoreEbdt(),    i18n::Tr("gui.chk.ignore_ebdt"));
    SetHyperlinkLabel(LinkOpenEbdt(),      i18n::Tr("gui.ebdt.btn_status"));

    SetButtonLabel(BtnApply(),     i18n::Tr("gui.btn.apply"));
    SetButtonLabel(BtnReset(),     i18n::Tr("gui.btn.reset"));
    SetButtonLabel(BtnEmergency(), i18n::Tr("gui.btn.revert"));
    LblFooterNote().Text(W2H(i18n::Tr("gui.footer")));

    // Refill ComboBoxes cleanly
    auto refillCombo = [](ComboBox const& cb, const std::vector<std::wstring>& items) {
        cb.Items().Clear();
        for (const auto& s : items) cb.Items().Append(box_value(W2H(s)));
    };

    refillCombo(ComboPreset(), {
        i18n::Tr("preset.classic_grayscale"),
        i18n::Tr("preset.sequoia"),
        i18n::Tr("preset.light"),
        i18n::Tr("preset.strong"),
        i18n::Tr("preset.classic"),
        i18n::Tr("preset.custom")
    });
    refillCombo(ComboPixelMode(), {
        i18n::Tr("pixel.grayscale"),
        i18n::Tr("pixel.rgb"),
        i18n::Tr("pixel.bgr"),
        i18n::Tr("pixel.aliased")
    });
    refillCombo(ComboHinting(), {
        i18n::Tr("hinting.none"),
        i18n::Tr("hinting.light"),
        i18n::Tr("hinting.normal")
    });
    refillCombo(ComboSubpixel(), {
        i18n::Tr("subpixel.1"),
        i18n::Tr("subpixel.2"),
        i18n::Tr("subpixel.4"),
        i18n::Tr("subpixel.8")
    });
    refillCombo(ComboLcdFilter(), {
        i18n::Tr("lcdfilter.light"),
        i18n::Tr("lcdfilter.default"),
        i18n::Tr("lcdfilter.none")
    });
    refillCombo(ComboChromiumBoost(), {
        i18n::Tr("chromium_boost.off"),
        i18n::Tr("chromium_boost.hanja"),
        i18n::Tr("chromium_boost.all")
    });
    refillCombo(ComboUpdateChannel(), {
        i18n::Tr("channel.release"),
        i18n::Tr("channel.beta")
    });

    Backend().langList = i18n::GetAvailableLanguages();
    std::vector<std::wstring> langItems;
    langItems.push_back(i18n::Tr("lang.auto"));
    for (const auto& l : Backend().langList) langItems.push_back(l.displayName);
    refillCombo(ComboLang(), langItems);

    refillCombo(ComboTheme(), {
        i18n::Tr("theme.auto"),
        i18n::Tr("theme.light"),
        i18n::Tr("theme.dark")
    });

    // Page 2 EBDT labels
    SetButtonLabel(BtnEbdtRebuild(), i18n::Tr("gui.ebdt.btn_refresh"));
    SetButtonLabel(BtnEbdtOpenDir(), i18n::Tr("gui.ebdt.btn_open_dir"));
    ColEbdtStatus().Text    (W2H(i18n::Tr("gui.ebdt.col_status")));
    ColEbdtFont().Text      (W2H(i18n::Tr("gui.ebdt.col_font")));
    ColEbdtFaces().Text     (W2H(i18n::Tr("gui.ebdt.col_faces")));
    ColEbdtTables().Text    (W2H(i18n::Tr("gui.ebdt.col_tables")));
    ColEbdtMirror().Text    (W2H(i18n::Tr("gui.ebdt.col_mirror")));
    ColEbdtVerify().Text    (W2H(i18n::Tr("gui.ebdt.col_verify")));
    LblEbdtDetailHdr().Text (W2H(i18n::Tr("gui.ebdt.detail_hdr")));

    // Page 3 Diag labels
    SetButtonLabel(BtnDiagOpenErr(), i18n::Tr("gui.diag.btn_open_err"));
    SetButtonLabel(BtnDiagOpenDir(), i18n::Tr("gui.diag.btn_open_dir"));
    SetButtonLabel(BtnDiagCopy(),    i18n::Tr("gui.diag.btn_copy"));
    SetButtonLabel(BtnDiagRefresh(), i18n::Tr("gui.diag.btn_refresh"));
    SetButtonLabel(BtnDiagClear(),   i18n::Tr("gui.diag.btn_clear"));
    SetToggleHeader(ToggleTraceLog(), i18n::Tr("gui.chk.trace_log"));
    ColDiagTime().Text      (W2H(i18n::Tr("gui.diag.col_time")));
    ColDiagLevel().Text     (W2H(i18n::Tr("gui.diag.col_level")));
    ColDiagProc().Text      (W2H(i18n::Tr("gui.diag.col_proc")));
    ColDiagStage().Text     (W2H(i18n::Tr("gui.diag.col_event")));
    ColDiagCode().Text      (W2H(i18n::Tr("gui.diag.col_code")));
    ColDiagSummary().Text   (W2H(i18n::Tr("gui.diag.col_summary")));
    LblDiagDetailHdr().Text (W2H(i18n::Tr("gui.diag.detail_hdr")));

    // Page 4 Updates labels
    LblUpdChannelHdr().Text(W2H(i18n::Tr("gui.lbl.update_channel")));
    LblUpdChannelDesc().Text(W2H(i18n::Tr("gui.upd.channel_desc")));
    SetButtonLabel(BtnUpgradeNow(),      i18n::Tr("gui.upd.btn_upgrade"));
    SetButtonLabel(BtnRecheckUpdates(),  i18n::Tr("gui.upd.btn_recheck"));
    SetButtonLabel(BtnOpenReleasePage(), i18n::Tr("gui.upd.btn_release"));

    // Page 5 General & Terms labels
    LblGenAppearanceHdr().Text(W2H(i18n::Tr("gui.sec.appearance")));
    LblLang().Text            (W2H(i18n::Tr("gui.lbl.language")));
    LblTheme().Text           (W2H(i18n::Tr("gui.lbl.theme")));
    SetToggleHeader(ToggleApplyToTray(), i18n::Tr("gui.chk.apply_to_tray"));
    SetButtonLabel(BtnStopAll(),   i18n::Tr("menu.stop_all"));
    SetButtonLabel(BtnCopyTerms(), i18n::Tr("gui.terms.btn_copy"));

    m_syncingUi = false;

    SyncControlsFromEditingConfig();
    SyncCachedUpdateFromBackend();
    RefreshHeroAndBadges();
    RefreshLivePreviewBitmap(true);
    if (m_currentPage == UiNavPage::EbdtMirrors) PopulateEbdtList();
    if (m_currentPage == UiNavPage::Diagnostics) PopulateDiagList();
    if (m_currentPage == UiNavPage::Updates)     SyncUpdatePageUi();
    if (m_currentPage == UiNavPage::General)     RefreshTermsAndAbout();
}

void MainWindow::RefreshFromBackend() {
    Title(W2H(BuildMainWindowTitle()));
    SyncControlsFromEditingConfig();
    SyncCachedUpdateFromBackend();
    RefreshHeroAndBadges();
    RefreshLivePreviewBitmap(true);
    if (m_currentPage == UiNavPage::EbdtMirrors) PopulateEbdtList();
    if (m_currentPage == UiNavPage::Diagnostics) PopulateDiagList();
    if (m_currentPage == UiNavPage::Updates)     SyncUpdatePageUi();
    if (m_currentPage == UiNavPage::General)     RefreshTermsAndAbout();
}

void MainWindow::SyncControlsFromEditingConfig() {
    m_syncingUi = true;
    const auto& cfg = Backend().editingCfg;
    const auto& gen = Backend().generalSettings;

    ComboPreset().SelectedIndex(PresetToComboIndex(cfg.preset));
    ComboPixelMode().SelectedIndex(PixelModeToComboIndex(cfg.renderMode));
    ComboHinting().SelectedIndex(static_cast<int>(std::min<uint32_t>(cfg.hintingMode, 2u)));
    ComboSubpixel().SelectedIndex(SubpixelPhasesToComboIndex(cfg.subpixelPhases));
    ComboLcdFilter().SelectedIndex(static_cast<int>(std::min<uint32_t>(cfg.lcdFilterMode, 2u)));
    ComboChromiumBoost().SelectedIndex(static_cast<int>(std::min<uint32_t>(static_cast<uint32_t>(gen.chromiumBoostMode), 2u)));
    ComboUpdateChannel().SelectedIndex(gen.updateChannel == kUpdateChannelBeta ? 1 : 0);

    const bool isLcd     = IsLcdRenderMode(cfg.renderMode);
    const bool isAliased = (cfg.renderMode == kRenderModeAliasedMono);
    ComboLcdFilter().IsEnabled(isLcd);
    ComboSubpixel().IsEnabled(!isAliased);
    SliderStem().IsEnabled(!isAliased);
    CardTuningStem().Opacity(isAliased ? 0.55 : 1.0);

    const int stemInt  = std::clamp(static_cast<int>(std::lround(cfg.stemDarkeningStrength * 100.0f)), 0, 150);
    const int gammaInt = std::clamp(static_cast<int>(std::lround(cfg.gamma * 100.0f)), 120, 240);
    const int darkInt  = std::clamp(static_cast<int>(std::lround(cfg.darkTextContrast * 100.0f)), 100, 200);
    const int lightInt = std::clamp(static_cast<int>(std::lround(cfg.lightTextContrast * 100.0f)), 70, 160);

    SliderStem().Value(stemInt);
    SliderGamma().Value(gammaInt);
    SliderContrast().Value(darkInt);
    SliderDarkContrast().Value(lightInt);

    LblStemVal().Text        (W2H(FormatTwoDecimals(cfg.stemDarkeningStrength)));
    LblGammaVal().Text       (W2H(FormatTwoDecimals(cfg.gamma)));
    LblContrastVal().Text    (W2H(FormatTwoDecimals(cfg.darkTextContrast)));
    LblDarkContrastVal().Text(W2H(FormatTwoDecimals(cfg.lightTextContrast)));

    ToggleColorEmoji().IsOn(cfg.enableColorEmoji != 0);
    ToggleTitlebarEmoji().IsOn(cfg.enableTitlebarEmoji != 0);
    ToggleIgnoreEbdt().IsOn(cfg.ignoreEmbeddedBitmaps != 0);
    ToggleApplyToTray().IsOn(gen.applyToTray);
    ToggleTraceLog().IsOn(gen.enableTraceLog);

    int langSel = 0;
    if (!gen.language.empty() && _wcsicmp(gen.language.c_str(), L"auto") != 0) {
        for (size_t i = 0; i < Backend().langList.size(); ++i) {
            if (_wcsicmp(Backend().langList[i].code.c_str(), gen.language.c_str()) == 0) {
                langSel = static_cast<int>(i + 1);
                break;
            }
        }
    }
    ComboLang().SelectedIndex(langSel);
    ComboTheme().SelectedIndex(ThemeKeyToComboIndex(gen.uiTheme));

    // Dynamic Toggle button text (wrap-safe)
    TrayVisualState st = QueryVisualState();
    if (st == kVisualActive)        SetButtonLabel(BtnToggleActive(), i18n::Tr("gui.btn.turn_off"));
    else if (st == kVisualInactive) SetButtonLabel(BtnToggleActive(), i18n::Tr("gui.btn.turn_on"));
    else                            SetButtonLabel(BtnToggleActive(), i18n::Tr("gui.btn.start_on"));

    // Preview metadata pill
    LblPreviewMeta().Text(W2H(RenderModeToName(static_cast<SaeotRenderMode>(cfg.renderMode)) +
                              L" · " + HintingModeToName(static_cast<SaeotHintingMode>(cfg.hintingMode))));

    m_syncingUi = false;
}

void MainWindow::SyncCachedUpdateFromBackend() {
    // Do not clobber an active user-initiated check, download, or installer launch.
    if (m_updPhase == UpdateDialogPhase::Checking ||
        m_updPhase == UpdateDialogPhase::Downloading ||
        m_updPhase == UpdateDialogPhase::Launching) {
        return;
    }

    bool hasCached = false;
    UpdateCheckResult cached{};
    {
        std::lock_guard<std::mutex> lock(Backend().updateMutex);
        if (Backend().hasCachedUpdate &&
            Backend().cachedUpdate.channel == Backend().generalSettings.updateChannel) {
            hasCached = true;
            cached = Backend().cachedUpdate;
        }
    }
    if (!hasCached) return;

    m_updResult = cached;
    if (!cached.ok) {
        m_updPhase = UpdateDialogPhase::Error;
        m_updStatusDetail = cached.errorMessage;
    } else if (cached.updateAvailable) {
        m_updPhase = UpdateDialogPhase::Available;
        m_updStatusDetail = !cached.setupAssetName.empty() ? cached.setupAssetName : cached.releaseUrl;
    } else {
        m_updPhase = UpdateDialogPhase::UpToDate;
        m_updStatusDetail = cached.releaseUrl;
    }
}

void MainWindow::RefreshHeroAndBadges() {
    TrayVisualState st = QueryVisualState();
    const bool dark = Backend().uiDarkMode;

    const wchar_t* tone = L"Amber";
    std::wstring hdr, sub;
    if (st == kVisualActive) {
        tone = L"Emerald";
        hdr = i18n::Tr("gui.banner.active");
        std::wstring modeStr = RenderModeToName(static_cast<SaeotRenderMode>(Backend().editingCfg.renderMode));
        std::wstring privStr = IsServiceElevated() ? i18n::Tr("tray.priv.admin") : i18n::Tr("tray.priv.user");
        LONG procs = Backend().shared.IsValid() ? Backend().shared.Get()->activeHookedProcesses : 0;
        sub = i18n::TrFmt("gui.sub.active", modeStr.c_str(), privStr.c_str(), static_cast<int>(procs));
    } else if (st == kVisualInactive) {
        tone = L"Slate";
        hdr = i18n::Tr("gui.banner.inactive");
        std::wstring privStr = IsServiceElevated() ? i18n::Tr("tray.priv.admin") : i18n::Tr("tray.priv.user");
        sub = i18n::TrFmt("gui.sub.inactive", privStr.c_str());
    } else {
        tone = L"Amber";
        hdr = i18n::Tr("gui.banner.stopped");
        sub = i18n::Tr("gui.sub.stopped");
    }

    ToneBrushes tb = GetToneBrushes(tone, dark);
    HeroStatusCard().Background(tb.bg);
    HeroStatusCard().BorderBrush(tb.border);
    HeroStatusTitle().Foreground(tb.title);
    HeroStatusDot().Fill(tb.dot);
    HeroStatusTitle().Text(W2H(hdr));
    HeroStatusSub().Text(W2H(sub));

    TitleStatusPill().Background(tb.bg);
    TitleStatusPill().BorderBrush(tb.border);
    TitleStatusDot().Fill(tb.dot);
    TitleStatusText().Foreground(tb.title);
    TitleStatusText().Text(W2H(st == kVisualActive   ? i18n::Tr("gui.status.active_short")
                             : (st == kVisualInactive ? i18n::Tr("gui.status.paused_short")
                                                      : i18n::Tr("gui.status.stopped_short"))));

    // Official install status line
    DWORD svcPid = (Backend().shared.IsValid() && Backend().shared.Get()->servicePid > 0)
        ? static_cast<DWORD>(Backend().shared.Get()->servicePid) : 0;
    const SaeotInstallStatus instSt = QuerySaeotInstallStatus(svcPid);
    std::wstring instLine;
    if (instSt.runningFromInstalledPath && instSt.serviceFromInstalledPath) {
        instLine = i18n::TrFmt("gui.install.verified", instSt.registeredInstallDir.c_str());
    } else if (instSt.runningFromInstalledPath && !instSt.serviceFromInstalledPath) {
        instLine = i18n::TrFmt("gui.install.svc_mismatch",
            instSt.serviceExecDir.empty() ? instSt.currentExecDir.c_str() : instSt.serviceExecDir.c_str(),
            instSt.registeredInstallDir.c_str());
    } else if (instSt.hasOfficialInstallRecord) {
        instLine = i18n::TrFmt("gui.install.mismatch", instSt.currentExecDir.c_str(), instSt.registeredInstallDir.c_str());
    } else {
        instLine = i18n::TrFmt("gui.install.portable", instSt.currentExecDir.c_str());
    }
    HeroInstallLine().Text(W2H(instLine));

    // Quick EBDT indicator summary
    if (!Backend().ebdtSummaryLoaded) {
        RefreshEbdtMirrorStatus(false, false);
    }
    const auto& eb = Backend().ebdtSummary;
    const bool ebdtActive = (st == kVisualActive && Backend().editingCfg.ignoreEmbeddedBitmaps != 0);
    const LONG64 ebdtHits = Backend().shared.IsValid() ? Backend().shared.Get()->totalEbdtMirrorRedirects : 0;
    std::wstring ebLine;
    if (eb.totalFonts == 0)                 ebLine = i18n::Tr("gui.ebdt.ind_empty");
    else if (eb.validCount < eb.totalFonts) ebLine = i18n::TrFmt("gui.ebdt.ind_warn", eb.validCount, eb.totalFonts);
    else if (ebdtActive && ebdtHits > 0)    ebLine = i18n::TrFmt("gui.ebdt.ind_valid_hits", eb.validCount, eb.totalFonts, static_cast<long long>(ebdtHits));
    else if (ebdtActive)                    ebLine = i18n::TrFmt("gui.ebdt.ind_valid_active", eb.validCount, eb.totalFonts);
    else                                    ebLine = i18n::TrFmt("gui.ebdt.ind_standby", eb.validCount, eb.totalFonts);
    LblQuickEbdtStatus().Text(W2H(ebLine));

    // Nav InfoBadges (Diagnostic failure count & Update available notification)
    if (Backend().diagFailureCount > 0) {
        NavDiagBadge().Value(static_cast<int>(std::min<size_t>(Backend().diagFailureCount, 99)));
        NavDiagBadge().Visibility(Visibility::Visible);
    } else {
        NavDiagBadge().Visibility(Visibility::Collapsed);
    }

    bool updAvail = false;
    std::wstring updVer, updTag;
    {
        std::lock_guard<std::mutex> lock(Backend().updateMutex);
        if (Backend().hasCachedUpdate && Backend().cachedUpdate.ok &&
            Backend().cachedUpdate.channel == Backend().generalSettings.updateChannel &&
            Backend().cachedUpdate.updateAvailable) {
            updAvail = true;
            updVer = Backend().cachedUpdate.latestVersion;
            updTag = Backend().cachedUpdate.latestTag;
        }
    }
    if (updAvail) {
        NavUpdateBadge().Value(1);
        NavUpdateBadge().Visibility(Visibility::Visible);
        const std::wstring tipTag = !updTag.empty() ? updTag : (L"v" + updVer);
        ToolTipService::SetToolTip(NavItemUpdates(), box_value(W2H(i18n::TrFmt("gui.nav.updates_tip_avail", tipTag.c_str()))));
        SetButtonLabel(BtnHeroUpdateShortcut(), i18n::TrFmt("gui.upd.btn_avail", updVer.c_str()));
        BtnHeroUpdateShortcut().Visibility(Visibility::Visible);
    } else {
        NavUpdateBadge().Visibility(Visibility::Collapsed);
        ToolTipService::SetToolTip(NavItemUpdates(), nullptr);
        BtnHeroUpdateShortcut().Visibility(Visibility::Collapsed);
    }
}

void MainWindow::RefreshLivePreviewBitmap(bool forceRedraw) {
    double logicalW = PreviewFrame().ActualWidth();
    double logicalH = PreviewFrame().ActualHeight();
    if (logicalW < 200.0) logicalW = 760.0;
    if (logicalH < 80.0)  logicalH = 162.0;

    float scale = 1.0f;
    if (auto xr = RootGrid().XamlRoot()) {
        scale = static_cast<float>(xr.RasterizationScale());
    } else if (m_hwnd) {
        UINT dpi = GetDpiForWindow(m_hwnd);
        if (dpi > 0) scale = static_cast<float>(dpi) / 96.0f;
    }
    if (scale < 0.75f) scale = 1.0f;

    const int pxW = std::clamp(static_cast<int>(std::lround(logicalW * scale)), 320, 3840);
    const int pxH = std::clamp(static_cast<int>(std::lround(logicalH * scale)), 120, 800);

    if (!forceRedraw && pxW == m_lastPrevW && pxH == m_lastPrevH && std::fabs(scale - m_lastPrevScale) < 0.01f) {
        return;
    }

    m_lastPrevW = pxW;
    m_lastPrevH = pxH;
    m_lastPrevScale = scale;

    RenderSplitPreviewBGRA(pxW, pxH, scale, m_previewBgra);

    WriteableBitmap bmp(pxW, pxH);
    auto pixelBuf = bmp.PixelBuffer();
    if (auto byteAccess = pixelBuf.try_as<::Windows::Storage::Streams::IBufferByteAccess>()) {
        uint8_t* dst = nullptr;
        if (SUCCEEDED(byteAccess->Buffer(&dst)) && dst && m_previewBgra.size() == static_cast<size_t>(pxW) * static_cast<size_t>(pxH) * 4u) {
            std::memcpy(dst, m_previewBgra.data(), m_previewBgra.size());
        }
    }
    bmp.Invalidate();
    PreviewImage().Source(bmp);
}

void MainWindow::OnPreviewFrameSizeChanged(IInspectable const&, SizeChangedEventArgs const&) {
    RefreshLivePreviewBitmap(false);
}

void MainWindow::OnOpenUpdatesShortcutClick(IInspectable const&, RoutedEventArgs const&) {
    SelectPage(UiNavPage::Updates);
}

void MainWindow::OnOpenEbdtShortcutClick(IInspectable const&, RoutedEventArgs const&) {
    SelectPage(UiNavPage::EbdtMirrors);
}

void MainWindow::OnPresetChanged(IInspectable const&, SelectionChangedEventArgs const&) {
    if (m_syncingUi) return;
    int idx = ComboPreset().SelectedIndex();
    if (idx < 0 || idx > 4) return;

    const uint32_t keepTb   = Backend().editingCfg.enableTitlebarEmoji;
    const uint32_t keepCe   = Backend().editingCfg.enableColorEmoji;
    const uint32_t keepEbdt = Backend().editingCfg.ignoreEmbeddedBitmaps;
    Backend().editingCfg = MakePresetConfig(ComboIndexToPreset(idx));
    Backend().editingCfg.enableTitlebarEmoji   = keepTb;
    Backend().editingCfg.enableColorEmoji      = keepCe;
    Backend().editingCfg.ignoreEmbeddedBitmaps = keepEbdt;

    SyncControlsFromEditingConfig();
    RefreshLivePreviewBitmap(true);
}

void MainWindow::OnPixelModeChanged(IInspectable const&, SelectionChangedEventArgs const&) {
    if (m_syncingUi) return;
    int idx = ComboPixelMode().SelectedIndex();
    if (idx < 0) return;
    Backend().editingCfg.renderMode = ComboIndexToPixelMode(idx);
    Backend().editingCfg.preset     = kPresetCustom;
    SyncControlsFromEditingConfig();
    RefreshLivePreviewBitmap(true);
}

void MainWindow::OnHintingChanged(IInspectable const&, SelectionChangedEventArgs const&) {
    if (m_syncingUi) return;
    int idx = ComboHinting().SelectedIndex();
    if (idx < 0) return;
    Backend().editingCfg.hintingMode = static_cast<uint32_t>(std::clamp(idx, 0, 2));
    Backend().editingCfg.preset      = kPresetCustom;
    SyncControlsFromEditingConfig();
    RefreshLivePreviewBitmap(true);
}

void MainWindow::OnSubpixelChanged(IInspectable const&, SelectionChangedEventArgs const&) {
    if (m_syncingUi) return;
    int idx = ComboSubpixel().SelectedIndex();
    if (idx < 0) return;
    Backend().editingCfg.subpixelPhases = ComboIndexToSubpixelPhases(idx);
    Backend().editingCfg.preset         = kPresetCustom;
    SyncControlsFromEditingConfig();
    RefreshLivePreviewBitmap(true);
}

void MainWindow::OnLcdFilterChanged(IInspectable const&, SelectionChangedEventArgs const&) {
    if (m_syncingUi) return;
    int idx = ComboLcdFilter().SelectedIndex();
    if (idx < 0) return;
    Backend().editingCfg.lcdFilterMode = static_cast<uint32_t>(std::clamp(idx, 0, 2));
    Backend().editingCfg.preset        = kPresetCustom;
    SyncControlsFromEditingConfig();
    RefreshLivePreviewBitmap(true);
}

void MainWindow::OnChromiumBoostChanged(IInspectable const&, SelectionChangedEventArgs const&) {
    if (m_syncingUi) return;
    int idx = ComboChromiumBoost().SelectedIndex();
    if (idx < 0 || idx > 2) return;
    ActionChangeChromiumBoost(static_cast<SaeotChromiumBoostMode>(idx));
}

void MainWindow::OnSliderValueChanged(IInspectable const&, RangeBaseValueChangedEventArgs const&) {
    if (m_syncingUi || !SliderStem() || !SliderGamma() || !SliderContrast() || !SliderDarkContrast()) return;
    Backend().editingCfg.stemDarkeningStrength = static_cast<float>(SliderStem().Value()) / 100.0f;
    Backend().editingCfg.gamma                 = static_cast<float>(SliderGamma().Value()) / 100.0f;
    Backend().editingCfg.darkTextContrast      = static_cast<float>(SliderContrast().Value()) / 100.0f;
    Backend().editingCfg.lightTextContrast     = static_cast<float>(SliderDarkContrast().Value()) / 100.0f;
    Backend().editingCfg.preset                = kPresetCustom;

    m_syncingUi = true;
    ComboPreset().SelectedIndex(PresetToComboIndex(kPresetCustom));
    LblStemVal().Text        (W2H(FormatTwoDecimals(Backend().editingCfg.stemDarkeningStrength)));
    LblGammaVal().Text       (W2H(FormatTwoDecimals(Backend().editingCfg.gamma)));
    LblContrastVal().Text    (W2H(FormatTwoDecimals(Backend().editingCfg.darkTextContrast)));
    LblDarkContrastVal().Text(W2H(FormatTwoDecimals(Backend().editingCfg.lightTextContrast)));
    m_syncingUi = false;

    RefreshLivePreviewBitmap(true);
}

void MainWindow::OnColorEmojiToggled(IInspectable const&, RoutedEventArgs const&) {
    if (m_syncingUi) return;
    Backend().editingCfg.enableColorEmoji = ToggleColorEmoji().IsOn() ? 1u : 0u;
    RefreshLivePreviewBitmap(true);
}

void MainWindow::OnTitlebarEmojiToggled(IInspectable const&, RoutedEventArgs const&) {
    if (m_syncingUi) return;
    Backend().editingCfg.enableTitlebarEmoji = ToggleTitlebarEmoji().IsOn() ? 1u : 0u;
}

void MainWindow::OnIgnoreEbdtToggled(IInspectable const&, RoutedEventArgs const&) {
    if (m_syncingUi) return;
    const bool on = ToggleIgnoreEbdt().IsOn();
    Backend().editingCfg.ignoreEmbeddedBitmaps = on ? 1u : 0u;
    if (on && !Backend().ebdtSummary.AllValid()) {
        ActionRefreshEbdtMirrors(false, false);
    }
    RefreshHeroAndBadges();
    RefreshLivePreviewBitmap(true);
}

void MainWindow::OnToggleActiveClick(IInspectable const&, RoutedEventArgs const&) {
    ActionToggleActive();
}

void MainWindow::OnApplyClick(IInspectable const&, RoutedEventArgs const&) {
    ActionApplySettings();
}

void MainWindow::OnResetClick(IInspectable const&, RoutedEventArgs const&) {
    ActionResetDefaults();
}

void MainWindow::OnEmergencyClick(IInspectable const&, RoutedEventArgs const&) {
    ActionEmergencyRevert();
}

// ============================================================================
// PAGE 2: EBDT Mirror Cache Inspector
// ============================================================================
void MainWindow::PopulateEbdtList() {
    const auto& eb = Backend().ebdtSummary;
    const bool ebdtActive = (QueryVisualState() == kVisualActive && Backend().editingCfg.ignoreEmbeddedBitmaps != 0);
    const LONG64 ebdtHits = Backend().shared.IsValid() ? Backend().shared.Get()->totalEbdtMirrorRedirects : 0;

    const wchar_t* tone = L"Slate";
    std::wstring hdr;
    if (eb.totalFonts == 0) {
        tone = L"Slate";
        hdr = i18n::Tr("gui.ebdt.dlg_hdr_empty");
    } else if (eb.validCount < eb.totalFonts) {
        tone = L"Amber";
        hdr = i18n::Tr("gui.ebdt.dlg_hdr_warn");
    } else if (ebdtActive) {
        tone = L"Emerald";
        hdr = i18n::Tr("gui.ebdt.dlg_hdr_active");
    } else {
        tone = L"Slate";
        hdr = i18n::Tr("gui.ebdt.dlg_hdr_standby");
    }
    ApplySemanticCardStyle(EbdtBannerCard(), LblEbdtBannerTitle(), tone);
    LblEbdtBannerTitle().Text(W2H(hdr));
    LblEbdtBannerMeta().Text(W2H(i18n::TrFmt("gui.ebdt.dlg_meta",
        eb.totalFonts, eb.validCount, eb.totalFonts, static_cast<long long>(ebdtHits))));
    LblEbdtBannerSubnote().Text(W2H(i18n::Tr("gui.ebdt.dlg_subnote")));

    m_ebdtRows = eb.fonts;
    ListEbdt().Items().Clear();

    const bool dark = Backend().uiDarkMode;
    auto makeColDef = [](double w, bool star) {
        ColumnDefinition cd;
        cd.Width(star ? GridLength{ 1.0, GridUnitType::Star } : GridLength{ w, GridUnitType::Pixel });
        return cd;
    };

    for (const auto& f : m_ebdtRows) {
        Grid row;
        row.ColumnSpacing(8);
        row.Padding({ 4, 6, 4, 6 });
        row.ColumnDefinitions().Append(makeColDef(92, false));
        row.ColumnDefinitions().Append(makeColDef(150, false));
        row.ColumnDefinitions().Append(makeColDef(56, false));
        row.ColumnDefinitions().Append(makeColDef(106, false));
        row.ColumnDefinitions().Append(makeColDef(0, true));
        row.ColumnDefinitions().Append(makeColDef(140, false));

        std::wstring stTxt, verifyTxt;
        SolidColorBrush stBrush = dark ? MakeBrush(148, 163, 184) : MakeBrush(100, 116, 139);
        if (!f.mirrorCached || !f.mirrorValid) {
            stTxt     = i18n::Tr("gui.ebdt.st_invalid");
            verifyTxt = i18n::Tr("gui.ebdt.ver_fail");
            stBrush   = dark ? MakeBrush(251, 191, 36) : MakeBrush(217, 119, 6);
        } else if (ebdtActive) {
            stTxt     = i18n::Tr("gui.ebdt.st_active");
            verifyTxt = i18n::Tr("gui.ebdt.ver_ok");
            stBrush   = dark ? MakeBrush(52, 211, 153) : MakeBrush(5, 150, 105);
        } else {
            stTxt     = i18n::Tr("gui.ebdt.st_standby");
            verifyTxt = i18n::Tr("gui.ebdt.ver_ok");
        }

        std::wstring tables = (f.hasEbdt && f.hasEblc) ? L"EBDT + EBLC"
                            : (f.hasEbdt ? L"EBDT" : (f.hasEblc ? L"EBLC" : L"-"));
        std::wstring mirrorName = f.mirrorPath;
        size_t sl = mirrorName.find_last_of(L"\\/");
        if (sl != std::wstring::npos) mirrorName = mirrorName.substr(sl + 1);
        if (mirrorName.empty()) mirrorName = L"-";

        auto addCell = [&](int col, const std::wstring& txt, SolidColorBrush fg = nullptr, bool right = false, bool bold = false) {
            TextBlock tb;
            tb.Text(W2H(txt));
            tb.FontSize(12);
            tb.TextTrimming(TextTrimming::CharacterEllipsis);
            tb.VerticalAlignment(VerticalAlignment::Center);
            if (right) tb.HorizontalAlignment(HorizontalAlignment::Right);
            if (bold)  tb.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
            if (fg)    tb.Foreground(fg);
            Grid::SetColumn(tb, col);
            row.Children().Append(tb);
        };

        addCell(0, stTxt, stBrush, false, true);
        addCell(1, f.fileName);
        addCell(2, std::to_wstring(f.subFaceCount), nullptr, true);
        addCell(3, tables);
        addCell(4, mirrorName);
        addCell(5, verifyTxt, (!f.mirrorValid) ? stBrush : nullptr);

        ListEbdt().Items().Append(row);
    }

    if (!m_ebdtRows.empty()) {
        ListEbdt().SelectedIndex(0);
    } else {
        TxtEbdtDetail().Text(W2H(i18n::Tr("gui.ebdt.detail_empty")));
    }
}

void MainWindow::OnEbdtSelectionChanged(IInspectable const&, SelectionChangedEventArgs const&) {
    int idx = ListEbdt().SelectedIndex();
    if (idx < 0 || static_cast<size_t>(idx) >= m_ebdtRows.size()) {
        TxtEbdtDetail().Text(W2H(i18n::Tr("gui.ebdt.detail_empty")));
        return;
    }
    const auto& f = m_ebdtRows[static_cast<size_t>(idx)];
    std::wstring txt = i18n::TrFmt("gui.ebdt.detail_fmt",
        f.fullPath.c_str(),
        f.mirrorPath.empty() ? L"-" : f.mirrorPath.c_str());
    TxtEbdtDetail().Text(W2H(txt));
}

void MainWindow::OnEbdtRebuildClick(IInspectable const&, RoutedEventArgs const&) {
    if (m_ebdtRebuilding) return;
    m_ebdtRebuilding = true;
    BtnEbdtRebuild().IsEnabled(false);
    EbdtBusyRing().IsActive(true);
    EbdtBusyRing().Visibility(Visibility::Visible);

    auto disp = m_dispatcher;
    std::thread([this, disp]() {
        ActionRefreshEbdtMirrors(/*forceRebuild=*/true, /*showBalloon=*/true);
        if (disp) {
            disp.TryEnqueue([this]() {
                m_ebdtRebuilding = false;
                BtnEbdtRebuild().IsEnabled(true);
                EbdtBusyRing().IsActive(false);
                EbdtBusyRing().Visibility(Visibility::Collapsed);
                PopulateEbdtList();
                RefreshHeroAndBadges();
            });
        }
    }).detach();
}

void MainWindow::OnEbdtOpenDirClick(IInspectable const&, RoutedEventArgs const&) {
    OpenEbdtCacheDirectoryInExplorer();
}

// ============================================================================
// PAGE 3: Diagnostic & Error Log Viewer
// ============================================================================
void MainWindow::PopulateDiagList() {
    m_diagRows = Backend().recentDiagFailures;
    const std::wstring errPath = ResolveActiveErrorLogPath();

    if (!m_diagRows.empty()) {
        ApplySemanticCardStyle(DiagBannerCard(), LblDiagBannerTitle(), L"Red");
        LblDiagBannerTitle().Text(W2H(i18n::TrFmt("gui.diag.dlg_banner_alert", m_diagRows.size(), m_diagRows.size())));
        LblDiagBannerSub().Text  (W2H(i18n::TrFmt("gui.diag.dlg_sub_alert", errPath.c_str())));
    } else {
        ApplySemanticCardStyle(DiagBannerCard(), LblDiagBannerTitle(), L"Emerald");
        LblDiagBannerTitle().Text(W2H(i18n::Tr("gui.diag.dlg_banner_ok")));
        LblDiagBannerSub().Text  (W2H(i18n::TrFmt("gui.diag.dlg_sub_ok", errPath.c_str())));
    }

    ListDiag().Items().Clear();
    const bool dark = Backend().uiDarkMode;
    auto makeColDef = [](double w, bool star) {
        ColumnDefinition cd;
        cd.Width(star ? GridLength{ 1.0, GridUnitType::Star } : GridLength{ w, GridUnitType::Pixel });
        return cd;
    };

    for (const auto& r : m_diagRows) {
        Grid row;
        row.ColumnSpacing(8);
        row.Padding({ 4, 6, 4, 6 });
        row.ColumnDefinitions().Append(makeColDef(112, false));
        row.ColumnDefinitions().Append(makeColDef(64, false));
        row.ColumnDefinitions().Append(makeColDef(150, false));
        row.ColumnDefinitions().Append(makeColDef(156, false));
        row.ColumnDefinitions().Append(makeColDef(140, false));
        row.ColumnDefinitions().Append(makeColDef(0, true));

        std::wstring shortTime = r.ts;
        if (shortTime.size() >= 19) shortTime = shortTime.substr(5, 14);
        for (wchar_t& c : shortTime) if (c == L'T') c = L' ';

        SolidColorBrush lvlBrush = dark ? MakeBrush(251, 191, 36) : MakeBrush(180, 83, 9);
        if (_wcsicmp(r.level.c_str(), L"FAULT") == 0) {
            lvlBrush = dark ? MakeBrush(248, 113, 113) : MakeBrush(185, 28, 28);
        } else if (_wcsicmp(r.level.c_str(), L"ERROR") == 0) {
            lvlBrush = dark ? MakeBrush(252, 165, 165) : MakeBrush(220, 38, 38);
        }
        SolidColorBrush codeBrush = dark ? MakeBrush(147, 197, 253) : MakeBrush(29, 78, 216);

        const bool ko = (i18n::GetActiveLanguageCode() == L"ko");
        DiagUserExplanation ex = ExplainDiagFailureForUser(r, ko);
        std::wstring procStr = r.proc + L" (" + std::to_wstring(r.pid) + L")";
        std::wstring stageStr = r.category + L"/" + r.event;

        auto addCell = [&](int col, const std::wstring& txt, SolidColorBrush fg = nullptr, bool bold = false) {
            TextBlock tb;
            tb.Text(W2H(txt));
            tb.FontSize(12);
            tb.TextTrimming(TextTrimming::CharacterEllipsis);
            tb.VerticalAlignment(VerticalAlignment::Center);
            if (bold) tb.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
            if (fg)   tb.Foreground(fg);
            Grid::SetColumn(tb, col);
            row.Children().Append(tb);
        };

        addCell(0, shortTime);
        addCell(1, r.level, lvlBrush, true);
        addCell(2, procStr);
        addCell(3, stageStr);
        addCell(4, ex.codeLabel, codeBrush);
        addCell(5, ex.summary);

        ListDiag().Items().Append(row);
    }

    if (!m_diagRows.empty()) {
        ListDiag().SelectedIndex(0);
    } else {
        m_currentDiagDetail.clear();
        TxtDiagDetail().Text(W2H(i18n::Tr("gui.diag.detail_empty")));
        BtnDiagCopy().IsEnabled(false);
    }
}

void MainWindow::OnDiagSelectionChanged(IInspectable const&, SelectionChangedEventArgs const&) {
    int idx = ListDiag().SelectedIndex();
    if (idx < 0 || static_cast<size_t>(idx) >= m_diagRows.size()) {
        m_currentDiagDetail.clear();
        TxtDiagDetail().Text(W2H(i18n::Tr("gui.diag.detail_empty")));
        BtnDiagCopy().IsEnabled(false);
        return;
    }
    m_currentDiagDetail = FormatDiagDetailText(m_diagRows[static_cast<size_t>(idx)]);
    TxtDiagDetail().Text(W2H(m_currentDiagDetail));
    BtnDiagCopy().IsEnabled(true);
}

void MainWindow::OnDiagOpenErrClick(IInspectable const&, RoutedEventArgs const&) {
    OpenErrorLogFileInExplorer();
}

void MainWindow::OnDiagOpenDirClick(IInspectable const&, RoutedEventArgs const&) {
    OpenDiagLogsDirectoryInExplorer();
}

void MainWindow::FlashButtonCopied(Button const& btn, const std::wstring& restoreKey) {
    m_copyFlashTimer.Stop();
    if (m_flashedBtn && !m_flashedRestoreKey.empty()) {
        std::string prevKey;
        for (wchar_t c : m_flashedRestoreKey) prevKey.push_back(static_cast<char>(c));
        SetButtonLabel(m_flashedBtn, i18n::Tr(prevKey.c_str()));
    }
    m_flashedBtn = btn;
    m_flashedRestoreKey = restoreKey;
    SetButtonLabel(btn, i18n::Tr("gui.diag.btn_copied"));
    m_copyFlashTimer.Start();
}

void MainWindow::OnDiagCopyClick(IInspectable const&, RoutedEventArgs const&) {
    if (!m_currentDiagDetail.empty() && CopyWideTextToClipboard(m_hwnd, m_currentDiagDetail)) {
        FlashButtonCopied(BtnDiagCopy(), L"gui.diag.btn_copy");
    }
}

void MainWindow::OnDiagRefreshClick(IInspectable const&, RoutedEventArgs const&) {
    Backend().diagStatusLoaded = false;
    RefreshDiagFailureStatus(false);
    PopulateDiagList();
    RefreshHeroAndBadges();
}

void MainWindow::OnDiagClearClick(IInspectable const&, RoutedEventArgs const&) {
    ActionClearDiagLogs();
    PopulateDiagList();
    RefreshHeroAndBadges();
}

void MainWindow::OnTraceLogToggled(IInspectable const&, RoutedEventArgs const&) {
    if (m_syncingUi) return;
    ActionChangeTraceLog(ToggleTraceLog().IsOn());
}

// ============================================================================
// PAGE 4: Updates & One-Click Upgrade (EvaluateUpdateDialogPolicy)
// ============================================================================
void MainWindow::ReleaseUpgradeOpSlot() noexcept {
    if (m_updOwnsUpgradeOp) {
        Backend().upgradeOpInFlight.store(false);
        m_updOwnsUpgradeOp = false;
    }
}

UpdateDialogPolicy MainWindow::BuildUpdatePolicy() const {
    UpdateDialogPolicyInput in{};
    in.phase                 = m_updPhase;
    in.workerRunning         = m_updWorkerRunning.load();
    in.closing               = m_updClosing.load();
    in.resultOk              = m_updResult.ok;
    in.updateAvailable       = m_updResult.updateAvailable;
    in.hasSetupDownloadUrl   = !m_updResult.setupDownloadUrl.empty();
    in.hasReleaseUrl         = !m_updResult.releaseUrl.empty();
    in.externalUpgradeActive = (!m_updOwnsUpgradeOp && Backend().upgradeOpInFlight.load()) ||
                               IsTrayUpgradeRecentlyLaunched() ||
                               IsSaeotUpgradeOrSetupActive();
    in.nowTickMs             = GetTickCount64();
    in.lastCheckDoneTickMs   = m_updLastCheckDoneTick;
    in.lastUpgradeFailTickMs = m_updLastUpgradeFailTick;
    return EvaluateUpdateDialogPolicy(in);
}

void MainWindow::SyncUpdatePageUi() {
    const UpdateDialogPolicy pol = BuildUpdatePolicy();

    const std::wstring chShort = (Backend().generalSettings.updateChannel == kUpdateChannelBeta)
        ? i18n::Tr("channel.short.beta")
        : i18n::Tr("channel.short.release");

    const wchar_t* tone  = L"Blue";
    const wchar_t* glyph = L"\uE895"; // Sync
    std::wstring hdr = i18n::Tr("gui.upd.checking");
    std::wstring sub = std::wstring(L"v") + kAppVersionW + L" (" + GetUpdaterArchTagW() + L")";
    std::wstring detailLine;

    if (m_updPhase == UpdateDialogPhase::UpToDate) {
        tone  = L"Emerald";
        glyph = L"\uE73E"; // CheckMark
        hdr = i18n::TrFmt("gui.upd.uptodate_hdr", chShort.c_str());
        sub = m_updResult.latestTag.empty()
            ? i18n::TrFmt("gui.upd.uptodate_none_sub", kAppVersionW)
            : i18n::TrFmt("gui.upd.uptodate_sub", kAppVersionW, m_updResult.latestTag.c_str(), m_updResult.publishedAt.c_str());
        if (!m_updStatusDetail.empty() && m_updStatusDetail != m_updResult.releaseUrl) {
            detailLine = m_updStatusDetail;
        }
    } else if (m_updPhase == UpdateDialogPhase::Available ||
               m_updPhase == UpdateDialogPhase::Downloading ||
               m_updPhase == UpdateDialogPhase::Launching) {
        tone  = L"Amber";
        glyph = L"\uE896"; // Download
        hdr = i18n::TrFmt("gui.upd.avail_hdr", chShort.c_str(), m_updResult.latestTag.c_str());
        double mb = static_cast<double>(m_updResult.setupSizeBytes) / (1024.0 * 1024.0);
        sub = i18n::TrFmt("gui.upd.avail_sub", kAppVersionW, m_updResult.latestTag.c_str(), m_updResult.publishedAt.c_str(), mb);
        detailLine = m_updStatusDetail;
    } else if (m_updPhase == UpdateDialogPhase::Error) {
        tone  = L"Red";
        glyph = L"\uE783"; // ErrorBadge
        hdr = i18n::Tr("gui.upd.err_hdr");
        sub = m_updStatusDetail;
    } else {
        detailLine = m_updStatusDetail;
    }

    ToneBrushes tb = GetToneBrushes(tone, Backend().uiDarkMode);
    ApplySemanticCardStyle(UpdateHeroCard(), LblUpdHeroTitle(), tone);
    UpdHeroIcon().Glyph(glyph);
    UpdHeroIcon().Foreground(tb.title);
    LblUpdHeroTitle().Text(W2H(hdr));
    LblUpdHeroSub().Text(W2H(sub));
    LblUpdDetail().Text(W2H(detailLine));
    LblUpdDetail().Visibility(detailLine.empty() ? Visibility::Collapsed : Visibility::Visible);

    // Strictly hide "Upgrade Now" unless a downloadable newer release exists!
    const Visibility wantUpgradeVis = pol.showUpgradeBtn ? Visibility::Visible : Visibility::Collapsed;
    const bool visChanged = (BtnUpgradeNow().Visibility() != wantUpgradeVis);
    BtnUpgradeNow().Visibility(wantUpgradeVis);
    BtnUpgradeNow().IsEnabled(pol.enableUpgradeBtn);
    if (visChanged && UpdActionWrap()) {
        UpdActionWrap().InvalidateMeasure();
        UpdActionWrap().InvalidateArrange();
    }
    BtnRecheckUpdates().IsEnabled(pol.enableRecheckBtn);
    BtnOpenReleasePage().IsEnabled(pol.enableReleaseBtn);
    ComboUpdateChannel().IsEnabled(!pol.busy);
    UpdProgressBar().Visibility(pol.showProgress ? Visibility::Visible : Visibility::Collapsed);

    const bool watchLaunching = (m_updPhase == UpdateDialogPhase::Launching && !m_updWorkerRunning.load());
    if (pol.needCooldownTimer || watchLaunching) {
        if (!m_updateCooldownTimer.IsEnabled()) m_updateCooldownTimer.Start();
    } else {
        if (m_updateCooldownTimer.IsEnabled()) m_updateCooldownTimer.Stop();
    }
}

void MainWindow::StartUpdateCheck(bool isInitial) {
    const UpdateDialogPolicy pol = BuildUpdatePolicy();
    const bool allowed = isInitial ? pol.canStartInitialCheck : pol.canStartRecheck;
    if (!allowed) {
        if (!isInitial && !pol.busy && pol.recheckCooldownActive) {
            m_updStatusDetail = i18n::Tr("gui.upd.cooldown");
        }
        SyncUpdatePageUi();
        return;
    }
    if (m_updWorker.joinable()) m_updWorker.join();

    m_updPhase = UpdateDialogPhase::Checking;
    m_updResult = {};
    m_updWorkerRunning.store(true);
    const uint64_t seq = ++m_updOpSeq;
    m_updStatusDetail = i18n::Tr("gui.upd.checking");
    SyncUpdatePageUi();

    const SaeotUpdateChannel ch = Backend().generalSettings.updateChannel;
    auto disp = m_dispatcher;
    m_updWorker = std::thread([this, disp, ch, seq]() {
        UpdateCheckResult res = CheckForLatestRelease(ch);
        m_updWorkerRunning.store(false);
        if (!m_updClosing.load() && disp) {
            disp.TryEnqueue([this, res = std::move(res), seq]() mutable {
                if (m_updClosing.load() || seq != m_updOpSeq || m_updPhase != UpdateDialogPhase::Checking) return;
                m_updResult = res;
                m_updLastCheckDoneTick = GetTickCount64();
                {
                    std::lock_guard<std::mutex> lock(Backend().updateMutex);
                    Backend().cachedUpdate        = res;
                    Backend().hasCachedUpdate     = true;
                    Backend().lastUpdateCheckTick = GetTickCount64();
                    ++Backend().updateCheckSeq;
                }
                if (!res.ok) {
                    m_updPhase = UpdateDialogPhase::Error;
                    m_updStatusDetail = res.errorMessage;
                } else if (res.updateAvailable) {
                    m_updPhase = UpdateDialogPhase::Available;
                    m_updStatusDetail = !res.setupAssetName.empty() ? res.setupAssetName : res.releaseUrl;
                } else {
                    m_updPhase = UpdateDialogPhase::UpToDate;
                    m_updStatusDetail = res.releaseUrl;
                }
                SyncUpdatePageUi();
                RefreshHeroAndBadges();
            });
        }
    });
}

void MainWindow::StartUpgradeFlow() {
    const UpdateDialogPolicy pol = BuildUpdatePolicy();
    if (!pol.canStartUpgrade) {
        if (!pol.busy && m_updPhase == UpdateDialogPhase::Available &&
            m_updResult.ok && m_updResult.updateAvailable && !m_updResult.setupDownloadUrl.empty() &&
            (IsSaeotUpgradeOrSetupActive() || IsTrayUpgradeRecentlyLaunched() || Backend().upgradeOpInFlight.load())) {
            m_updStatusDetail = i18n::Tr("gui.upd.already_running");
        }
        SyncUpdatePageUi();
        return;
    }

    if (Backend().upgradeOpInFlight.exchange(true)) {
        m_updStatusDetail = i18n::Tr("gui.upd.already_running");
        SyncUpdatePageUi();
        return;
    }
    m_updOwnsUpgradeOp = true;

    if (IsSaeotUpgradeOrSetupActive() || IsTrayUpgradeRecentlyLaunched()) {
        ReleaseUpgradeOpSlot();
        m_updStatusDetail = i18n::Tr("gui.upd.already_running");
        SyncUpdatePageUi();
        return;
    }
    if (m_updWorker.joinable()) m_updWorker.join();

    m_updPhase = UpdateDialogPhase::Downloading;
    m_updWorkerRunning.store(true);
    const uint64_t seq = ++m_updOpSeq;
    m_updStatusDetail = i18n::TrFmt("gui.upd.downloading", 0);
    UpdProgressBar().Value(0);
    SyncUpdatePageUi();

    const UpdateCheckResult infoCopy = m_updResult;
    auto disp = m_dispatcher;
    m_updWorker = std::thread([this, disp, infoCopy, seq]() {
        std::wstring localPath, dlErr;
        int lastPct = -1;
        bool ok = DownloadAndVerifyUpgradeInstaller(infoCopy, localPath, dlErr,
            [this, disp, &lastPct, infoCopy, seq](uint64_t got, uint64_t total) {
                if (m_updClosing.load() || !disp) return;
                uint64_t denom = (total > 0) ? total : infoCopy.setupSizeBytes;
                int pct = (denom > 0) ? static_cast<int>(std::min<uint64_t>(100ULL, (got * 100ULL) / denom)) : 0;
                if (pct != lastPct) {
                    lastPct = pct;
                    disp.TryEnqueue([this, pct, seq]() {
                        if (m_updClosing.load() || seq != m_updOpSeq || m_updPhase != UpdateDialogPhase::Downloading) return;
                        UpdProgressBar().Value(pct);
                        m_updStatusDetail = (pct >= 100) ? i18n::Tr("gui.upd.verifying") : i18n::TrFmt("gui.upd.downloading", pct);
                        LblUpdDetail().Text(W2H(m_updStatusDetail));
                    });
                }
            });
        m_updWorkerRunning.store(false);

        if (!m_updClosing.load() && disp) {
            disp.TryEnqueue([this, ok, localPath = std::move(localPath), dlErr = std::move(dlErr), seq]() mutable {
                if (m_updClosing.load() || seq != m_updOpSeq || m_updPhase != UpdateDialogPhase::Downloading) return;
                if (!ok) {
                    ReleaseUpgradeOpSlot();
                    m_updLastUpgradeFailTick = GetTickCount64();
                    // Keep the Upgrade button available for retry (after 2s cooldown) while
                    // showing the exact download/verification failure reason in detail text.
                    m_updPhase = (m_updResult.ok && m_updResult.updateAvailable && !m_updResult.setupDownloadUrl.empty())
                        ? UpdateDialogPhase::Available
                        : UpdateDialogPhase::Error;
                    m_updStatusDetail = dlErr;
                    SyncUpdatePageUi();
                    return;
                }

                m_updPhase = UpdateDialogPhase::Launching;
                UpdProgressBar().Value(100);
                m_updStatusDetail = i18n::Tr("gui.upd.verifying");
                SyncUpdatePageUi();

                ScopedNamedMutex launchLock;
                if (!launchLock.TryAcquire(kMutexUpgradeOpName) || IsNamedMutexPresent(kMutexSetupInstanceName)) {
                    ReleaseUpgradeOpSlot();
                    m_updLastUpgradeFailTick = GetTickCount64();
                    m_updPhase = UpdateDialogPhase::Available;
                    m_updStatusDetail = i18n::Tr("gui.upd.already_running");
                    SyncUpdatePageUi();
                    return;
                }

                const SaeotInstallStatus instSt = QuerySaeotInstallStatus(0);
                const std::wstring targetDir = instSt.hasOfficialInstallRecord
                    ? instSt.registeredInstallDir
                    : GetDefaultOfficialInstallDir();

                PendingUpgradeReport preRpt{};
                FILETIME ftNow{}; GetSystemTimeAsFileTime(&ftNow);
                ULARGE_INTEGER uNow{}; uNow.LowPart = ftNow.dwLowDateTime; uNow.HighPart = ftNow.dwHighDateTime;
                preRpt.valid                 = true;
                preRpt.fromVersion           = kAppVersionW;
                preRpt.toVersion             = m_updResult.latestVersion;
                preRpt.upgradeStartTime100ns = uNow.QuadPart;
                preRpt.preUpgradeHooked      = EnumerateHookedProcesses();
                SavePendingUpgradeReport(preRpt);

                std::wstring launchErr;
                DWORD dummyExit = 0;
                if (!LaunchUpgradeInstallerElevated(localPath, targetDir, /*cliMode=*/false, /*waitForExit=*/false, &dummyExit, launchErr)) {
                    DeleteFileW(GetPendingUpgradeReportPath().c_str());
                    ReleaseUpgradeOpSlot();
                    m_updLastUpgradeFailTick = GetTickCount64();
                    m_updPhase = UpdateDialogPhase::Available;
                    m_updStatusDetail = launchErr;
                    SyncUpdatePageUi();
                } else {
                    Backend().upgradeLaunchedTick = GetTickCount64();
                    ReleaseUpgradeOpSlot();
                    m_updPhase = UpdateDialogPhase::Launching;
                    m_updStatusDetail = i18n::Tr("gui.upd.launching");
                    SyncUpdatePageUi();
                }
            });
        }
    });
}

void MainWindow::OnUpdateChannelChanged(IInspectable const&, SelectionChangedEventArgs const&) {
    if (m_syncingUi) return;
    int idx = ComboUpdateChannel().SelectedIndex();
    if (idx < 0 || idx > 1) return;
    const SaeotUpdateChannel ch = (idx == 1) ? kUpdateChannelBeta : kUpdateChannelRelease;
    if (ch == Backend().generalSettings.updateChannel) return;

    ActionChangeUpdateChannel(ch);
    // Reset phase/cooldown & immediately recheck on the newly selected channel
    m_updPhase = UpdateDialogPhase::Idle;
    m_updLastCheckDoneTick = 0;
    StartUpdateCheck(/*isInitial=*/true);
}

void MainWindow::OnUpgradeNowClick(IInspectable const&, RoutedEventArgs const&) {
    if (BtnUpgradeNow().Visibility() != Visibility::Visible || !BtnUpgradeNow().IsEnabled()) return;
    StartUpgradeFlow();
}

void MainWindow::OnRecheckUpdatesClick(IInspectable const&, RoutedEventArgs const&) {
    if (!BtnRecheckUpdates().IsEnabled()) return;
    StartUpdateCheck(/*isInitial=*/false);
}

void MainWindow::OnOpenReleasePageClick(IInspectable const&, RoutedEventArgs const&) {
    if (!m_updResult.releaseUrl.empty()) {
        ShellExecuteW(nullptr, L"open", m_updResult.releaseUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
}

// ============================================================================
// PAGE 5: General, Appearance & User Terms
// ============================================================================
void MainWindow::RefreshTermsAndAbout() {
    const bool ko = (i18n::GetActiveLanguageCode() == L"ko");
    const std::wstring verStr = kAppIsBetaBuild
        ? i18n::TrFmt("gui.banner.version_beta", kAppVersionW)
        : i18n::TrFmt("gui.banner.version", kAppVersionW);
    LblGenAboutTitle().Text(W2H(std::wstring(L"새옷 (saeot) ") + verStr + L" (" + GetUpdaterArchTagW() + L")"));

    DWORD svcPid = (Backend().shared.IsValid() && Backend().shared.Get()->servicePid > 0)
        ? static_cast<DWORD>(Backend().shared.Get()->servicePid) : 0;
    const SaeotInstallStatus instSt = QuerySaeotInstallStatus(svcPid);
    std::wstring aboutDetail = ko
        ? (L"긴급 복구 단축키: Ctrl + Alt + Shift + F12\n실행 경로: " + instSt.currentExecDir)
        : (L"Emergency Revert Hotkey: Ctrl + Alt + Shift + F12\nExecutable Path: " + instSt.currentExecDir);
    if (instSt.hasOfficialInstallRecord) {
        aboutDetail += (ko ? L"\n공식 설치 경로: " : L"\nOfficial Install Path: ") + instSt.registeredInstallDir;
    }
    LblGenAboutDetail().Text(W2H(aboutDetail));

    if (kAppIsBetaBuild) {
        ApplySemanticCardStyle(TermsBadgeCard(), LblTermsBadge(), L"Amber");
        LblTermsBadge().Text(W2H(i18n::TrFmt("gui.terms.badge_beta", kAppVersionW)));
        LblTermsSub().Text  (W2H(i18n::Tr("gui.terms.sub_beta")));
    } else {
        ApplySemanticCardStyle(TermsBadgeCard(), LblTermsBadge(), L"Emerald");
        LblTermsBadge().Text(W2H(i18n::TrFmt("gui.terms.badge_release", kAppVersionW)));
        LblTermsSub().Text  (W2H(i18n::Tr("gui.terms.sub_release")));
    }
    TxtTermsBody().Text(W2H(i18n::Tr("terms.body")));
}

void MainWindow::OnLangChanged(IInspectable const&, SelectionChangedEventArgs const&) {
    if (m_syncingUi) return;
    int idx = ComboLang().SelectedIndex();
    if (idx < 0) return;
    std::wstring code = L"auto";
    if (idx > 0 && static_cast<size_t>(idx - 1) < Backend().langList.size()) {
        code = Backend().langList[static_cast<size_t>(idx - 1)].code;
    }
    ActionChangeLanguage(code);
}

void MainWindow::OnThemeChanged(IInspectable const&, SelectionChangedEventArgs const&) {
    if (m_syncingUi) return;
    int idx = ComboTheme().SelectedIndex();
    if (idx < 0) return;
    ActionChangeUiTheme(ComboIndexToThemeKey(idx));
}

void MainWindow::OnApplyToTrayToggled(IInspectable const&, RoutedEventArgs const&) {
    if (m_syncingUi) return;
    ActionChangeApplyToTray(ToggleApplyToTray().IsOn());
}

void MainWindow::OnStopAllClick(IInspectable const&, RoutedEventArgs const&) {
    ActionStopAllAndExit();
}

void MainWindow::OnCopyTermsClick(IInspectable const&, RoutedEventArgs const&) {
    if (CopyWideTextToClipboard(m_hwnd, i18n::Tr("terms.body"))) {
        FlashButtonCopied(BtnCopyTerms(), L"gui.terms.btn_copy");
    }
}

// ============================================================================
// Post-Upgrade Restart-Required Processes Dialog (WinUI 3 ContentDialog)
// ============================================================================
void MainWindow::ShowPostUpgradeReport(const PendingUpgradeReport& report) {
    ShowAndNavigate(UiNavPage::Updates);
    if (m_postUpgradeDialogOpen) return;
    auto xr = RootGrid().XamlRoot();
    if (!xr) {
        auto disp = m_dispatcher;
        if (disp) {
            disp.TryEnqueue(DispatcherQueuePriority::Low, [this, report]() {
                if (RootGrid().XamlRoot()) ShowPostUpgradeReport(report);
            });
        }
        return;
    }
    m_postUpgradeDialogOpen = true;

    const std::wstring targetVer = report.toVersion.empty() ? std::wstring(kAppVersionW) : report.toVersion;
    auto snapshot = std::make_shared<std::vector<HookedProcessEntry>>(report.preUpgradeHooked);
    auto alivePtr = std::make_shared<std::vector<HookedProcessEntry>>();

    StackPanel root;
    root.Spacing(12);
    root.HorizontalAlignment(HorizontalAlignment::Stretch);

    Border banner;
    banner.CornerRadius({ 8, 8, 8, 8 });
    banner.Padding({ 14, 10, 14, 10 });
    banner.BorderThickness({ 1, 1, 1, 1 });
    StackPanel bannerSp;
    bannerSp.Spacing(4);
    TextBlock hdrTb;
    hdrTb.FontSize(14);
    hdrTb.TextWrapping(TextWrapping::Wrap);
    hdrTb.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    TextBlock subTb;
    subTb.FontSize(12);
    subTb.TextWrapping(TextWrapping::Wrap);
    bannerSp.Children().Append(hdrTb);
    bannerSp.Children().Append(subTb);
    banner.Child(bannerSp);
    root.Children().Append(banner);

    ListView lv;
    lv.MaxHeight(260);
    lv.SelectionMode(ListViewSelectionMode::None);
    root.Children().Append(lv);

    winrt::SaeotWinUI::WrapPanel btnRow;
    btnRow.HorizontalSpacing(8);
    btnRow.VerticalSpacing(8);
    Button btnRefresh;
    btnRefresh.Padding({ 12, 6, 12, 6 });
    SetButtonLabel(btnRefresh, i18n::Tr("gui.rst.btn_refresh"));
    Button btnCopy;
    btnCopy.Padding({ 12, 6, 12, 6 });
    SetButtonLabel(btnCopy, i18n::Tr("gui.rst.btn_copy"));
    btnRow.Children().Append(btnRefresh);
    btnRow.Children().Append(btnCopy);
    root.Children().Append(btnRow);

    auto populate = [this, snapshot, alivePtr, banner, hdrTb, subTb, lv, btnCopy, targetVer]() {
        *alivePtr = FilterStillRunningHookedProcesses(*snapshot);
        const bool need = !alivePtr->empty();
        ApplySemanticCardStyle(banner, hdrTb, need ? L"Amber" : L"Emerald");
        hdrTb.Text(W2H(need
            ? i18n::TrFmt("gui.rst.hdr_need", targetVer.c_str(), alivePtr->size())
            : i18n::TrFmt("gui.rst.hdr_none", targetVer.c_str())));
        subTb.Text(W2H(need ? i18n::Tr("gui.rst.sub_need") : i18n::Tr("gui.rst.sub_none")));

        lv.Items().Clear();
        for (const auto& p : *alivePtr) {
            std::wstring line = p.procName + L"  (PID " + std::to_wstring(p.pid) + L", " + p.arch + L")";
            if (!p.windowTitle.empty()) line += L"  —  " + p.windowTitle;
            TextBlock tb;
            tb.Text(W2H(line));
            tb.FontSize(12);
            tb.TextTrimming(TextTrimming::CharacterEllipsis);
            lv.Items().Append(tb);
        }
        btnCopy.IsEnabled(need);
        SetButtonLabel(btnCopy, i18n::Tr("gui.rst.btn_copy"));
    };
    populate();

    btnRefresh.Click([populate](auto&&, auto&&) { populate(); });
    btnCopy.Click([this, alivePtr, btnCopy](auto&&, auto&&) {
        std::wstring text;
        for (const auto& p : *alivePtr) {
            text += p.procName + L" (PID " + std::to_wstring(p.pid) + L", " + p.arch + L")";
            if (!p.windowTitle.empty()) text += L" - " + p.windowTitle;
            text += L"\r\n";
        }
        if (!text.empty() && CopyWideTextToClipboard(m_hwnd, text)) {
            SetButtonLabel(btnCopy, i18n::Tr("gui.diag.btn_copied"));
        }
    });

    ContentDialog dlg;
    dlg.XamlRoot(xr);
    dlg.Title(box_value(W2H(i18n::Tr("gui.rst.dlg_title"))));
    dlg.Content(root);
    dlg.CloseButtonText(W2H(i18n::Tr("gui.rst.btn_close")));
    dlg.DefaultButton(ContentDialogButton::Close);
    dlg.Closed([this](auto&&, auto&&) { m_postUpgradeDialogOpen = false; });
    dlg.ShowAsync();
}

} // namespace winrt::SaeotWinUI::implementation
