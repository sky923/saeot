#include "pch.h"
#include <winrt/Microsoft.UI.Xaml.Media.Animation.h>
#include "MainWindow.xaml.h"
#include "App.xaml.h"
#if __has_include("MainWindow.g.cpp")
#include "MainWindow.g.cpp"
#endif
#include "../common/saeot_diag_layout.h"
#include "../common/saeot_ide_bridge.h"
#include "../common/saeot_nfd.h"
#include "../common/saeot_symbols_font.h"
#include "../common/saeot_system_icons.h"
#include "../common/saeot_theme_palette.h"
#include "../setup/setup_core.h"

#include <commdlg.h>
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "dwmapi.lib")

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <limits>
#include <unordered_map>

using namespace winrt;
using namespace winrt::Microsoft::UI;
using namespace winrt::Microsoft::UI::Dispatching;
using namespace winrt::Microsoft::UI::Windowing;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Controls::Primitives;
using namespace winrt::Microsoft::UI::Xaml::Input;
using namespace winrt::Microsoft::UI::Xaml::Media;
using namespace winrt::Microsoft::UI::Xaml::Media::Imaging;
using winrt::Windows::System::VirtualKey;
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

inline Color ToUiColor(ThemeRgb c, uint8_t a = 255) noexcept {
    return Color{ a, c.r, c.g, c.b };
}

inline SolidColorBrush MakeBrushRgb(ThemeRgb c, uint8_t a = 255) {
    return SolidColorBrush(Color{ a, c.r, c.g, c.b });
}

inline Color QueryWindowsSystemAccentColor() {
    try {
        winrt::Windows::UI::ViewManagement::UISettings uis;
        return uis.GetColorValue(winrt::Windows::UI::ViewManagement::UIColorType::Accent);
    } catch (...) {}
    DWORD argb = 0;
    BOOL opaque = FALSE;
    if (SUCCEEDED(DwmGetColorizationColor(&argb, &opaque))) {
        return Color{
            255,
            static_cast<uint8_t>((argb >> 16) & 0xFFu),
            static_cast<uint8_t>((argb >> 8) & 0xFFu),
            static_cast<uint8_t>(argb & 0xFFu)
        };
    }
    return Color{ 255, 0, 120, 212 }; // Windows default blue fallback
}

inline bool QueryDwmAccentOnBordersEnabled() noexcept {
    DWORD val = 0;
    DWORD sz = sizeof(val);
    if (RegGetValueW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\DWM",
            L"ColorPrevalence",
            RRF_RT_REG_DWORD,
            nullptr,
            &val,
            &sz) == ERROR_SUCCESS) {
        return val != 0;
    }
    return false;
}

inline COLORREF QueryDwmAccentColorRef(Color fallbackAccent) noexcept {
    DWORD abgr = 0;
    DWORD sz = sizeof(abgr);
    if (RegGetValueW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\DWM",
            L"AccentColor",
            RRF_RT_REG_DWORD,
            nullptr,
            &abgr,
            &sz) == ERROR_SUCCESS) {
        // HKCU\...\DWM\AccentColor is stored in 0xAABBGGRR order; lower 24 bits are Win32 COLORREF (0x00BBGGRR).
        return static_cast<COLORREF>(abgr & 0x00FFFFFFu);
    }
    return RGB(fallbackAccent.R, fallbackAccent.G, fallbackAccent.B);
}

inline Color BlendRgb(Color base, Color tint, double t) {
    auto ch = [&](uint8_t a, uint8_t b) -> uint8_t {
        const double v = static_cast<double>(a) * (1.0 - t) + static_cast<double>(b) * t;
        return static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(v)), 0, 255));
    };
    return Color{ 255, ch(base.R, tint.R), ch(base.G, tint.G), ch(base.B, tint.B) };
}

inline Color ShiftRgb(Color c, int delta) {
    auto ch = [&](uint8_t v) -> uint8_t {
        return static_cast<uint8_t>(std::clamp(static_cast<int>(v) + delta, 0, 255));
    };
    return Color{ c.A, ch(c.R), ch(c.G), ch(c.B) };
}

inline int ColorLuma(Color c) {
    return (299 * static_cast<int>(c.R) + 587 * static_cast<int>(c.G) + 114 * static_cast<int>(c.B)) / 1000;
}

inline uint32_t QueryMonitorDpiSafe(HMONITOR hMon) noexcept {
    if (hMon) {
        using GetDpiForMonitorFn = HRESULT (WINAPI*)(HMONITOR, int, UINT*, UINT*);
        static GetDpiForMonitorFn pGetDpiForMonitor = []() noexcept -> GetDpiForMonitorFn {
            HMODULE hShcore = GetModuleHandleW(L"shcore.dll");
            if (!hShcore) hShcore = LoadLibraryW(L"shcore.dll");
            return hShcore ? reinterpret_cast<GetDpiForMonitorFn>(GetProcAddress(hShcore, "GetDpiForMonitor")) : nullptr;
        }();
        if (pGetDpiForMonitor) {
            UINT dpiX = 96, dpiY = 96;
            if (SUCCEEDED(pGetDpiForMonitor(hMon, /*MDT_EFFECTIVE_DPI=*/0, &dpiX, &dpiY)) && dpiX >= 96 && dpiX <= 576) {
                return dpiX;
            }
        }
    }
    const UINT sysDpi = GetDpiForSystem();
    return (sysDpi >= 96 && sysDpi <= 576) ? sysDpi : 96u;
}

inline std::vector<saeot::DisplayWorkAreaInfo> EnumCurrentDisplayWorkAreas() {
    std::vector<saeot::DisplayWorkAreaInfo> out;
    auto enumProc = [](HMONITOR hMon, HDC, LPRECT, LPARAM lp) -> BOOL {
        auto* vec = reinterpret_cast<std::vector<saeot::DisplayWorkAreaInfo>*>(lp);
        MONITORINFO mi{ sizeof(mi) };
        if (GetMonitorInfoW(hMon, &mi) && mi.rcWork.right > mi.rcWork.left && mi.rcWork.bottom > mi.rcWork.top) {
            saeot::DisplayWorkAreaInfo info{};
            info.left      = mi.rcWork.left;
            info.top       = mi.rcWork.top;
            info.right     = mi.rcWork.right;
            info.bottom    = mi.rcWork.bottom;
            info.dpi       = QueryMonitorDpiSafe(hMon);
            info.isPrimary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
            vec->push_back(info);
        }
        return TRUE;
    };
    EnumDisplayMonitors(nullptr, nullptr, enumProc, reinterpret_cast<LPARAM>(&out));
    return out;
}

inline Color QueryWindowsSystemAccentForSurface(bool isDark) {
    const Color base = QueryWindowsSystemAccentColor();
    try {
        winrt::Windows::UI::ViewManagement::UISettings uis;
        if (isDark && ColorLuma(base) < 130) {
            return uis.GetColorValue(winrt::Windows::UI::ViewManagement::UIColorType::AccentLight2);
        }
        if (!isDark && ColorLuma(base) > 185) {
            return uis.GetColorValue(winrt::Windows::UI::ViewManagement::UIColorType::AccentDark1);
        }
        return base;
    } catch (...) {}
    if (isDark && ColorLuma(base) < 130) {
        return BlendRgb(base, Color{ 255, 255, 255, 255 }, 0.35);
    }
    if (!isDark && ColorLuma(base) > 185) {
        return BlendRgb(base, Color{ 255, 0, 0, 0 }, 0.30);
    }
    return base;
}

inline LinearGradientBrush MakeVerticalGradient(std::initializer_list<std::pair<double, Color>> stops) {
    LinearGradientBrush br;
    br.StartPoint({ 0.0, 0.0 });
    br.EndPoint({ 0.0, 1.0 });
    for (const auto& s : stops) {
        GradientStop gs;
        gs.Offset(s.first);
        gs.Color(s.second);
        br.GradientStops().Append(gs);
    }
    return br;
}

inline LinearGradientBrush MakeHorizontalGradient(std::initializer_list<std::pair<double, Color>> stops) {
    LinearGradientBrush br;
    br.StartPoint({ 0.0, 0.0 });
    br.EndPoint({ 1.0, 0.0 });
    for (const auto& s : stops) {
        GradientStop gs;
        gs.Offset(s.first);
        gs.Color(s.second);
        br.GradientStops().Append(gs);
    }
    return br;
}

// WinUI 3 AutoSuggestBox delegates keyboard focus to its internal template TextBox, so
// AutoSuggestBox::FocusState() stays Unfocused even while the user is actively typing inside it.
// Walk up VisualTreeHelper from FocusManager::GetFocusedElement(XamlRoot) for ground truth.
bool IsElementOrDescendantFocused(FrameworkElement const& elem) {
    if (!elem) return false;
    try {
        if (elem.FocusState() != FocusState::Unfocused) return true;
        auto xr = elem.XamlRoot();
        if (!xr) return false;
        auto cur = FocusManager::GetFocusedElement(xr).try_as<DependencyObject>();
        while (cur) {
            if (cur == elem) return true;
            cur = VisualTreeHelper::GetParent(cur);
        }
    } catch (...) {}
    return false;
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

void SetIconTextButtonLabel(Button const& btn, const wchar_t* glyph, const std::wstring& text, const std::wstring& tooltip) {
    if (!btn) return;
    StackPanel sp;
    sp.Orientation(Orientation::Horizontal);
    sp.Spacing(6);
    sp.VerticalAlignment(VerticalAlignment::Center);

    FontIcon ic;
    ic.Glyph(glyph);
    ic.FontSize(12);
    ic.VerticalAlignment(VerticalAlignment::Center);

    TextBlock tb;
    tb.Text(W2H(text));
    tb.FontSize(12);
    tb.TextWrapping(TextWrapping::NoWrap);
    tb.VerticalAlignment(VerticalAlignment::Center);

    sp.Children().Append(ic);
    sp.Children().Append(tb);
    btn.Content(sp);
    if (!tooltip.empty()) {
        ToolTipService::SetToolTip(btn, box_value(W2H(tooltip)));
    }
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

std::wstring ToLowerFontKey(const std::wstring& s) {
    std::wstring out = s;
    std::transform(out.begin(), out.end(), out.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
    return out;
}

std::wstring ExtractSuggestionFontName(winrt::Windows::Foundation::IInspectable const& obj) {
    if (!obj) return {};
    if (auto item = obj.try_as<winrt::SaeotWinUI::FontSuggestionItem>()) {
        return item.Name().c_str();
    }
    return winrt::unbox_value_or<winrt::hstring>(obj, L"").c_str();
}

struct ToneBrushes {
    SolidColorBrush bg;
    SolidColorBrush border;
    SolidColorBrush title;
    SolidColorBrush dot;
};

struct CachedSystemThemePalettes {
    bool              valid = false;
    uint32_t          accentKey = 0;
    SaeotThemePalette darkPal{};
    SaeotThemePalette lightPal{};
};

CachedSystemThemePalettes g_cachedThemePalettes{};

const SaeotThemePalette& GetCurrentThemePalette(bool dark, bool forceRefresh = false) {
    if (forceRefresh || !g_cachedThemePalettes.valid) {
        const Color accent = QueryWindowsSystemAccentColor();
        const uint32_t key = (static_cast<uint32_t>(accent.R) << 16) |
                             (static_cast<uint32_t>(accent.G) << 8)  |
                             static_cast<uint32_t>(accent.B);
        if (!g_cachedThemePalettes.valid || g_cachedThemePalettes.accentKey != key) {
            const ThemeRgb rgb{ accent.R, accent.G, accent.B };
            g_cachedThemePalettes.darkPal   = ComputeHarmonizedThemePalette(rgb, true);
            g_cachedThemePalettes.lightPal  = ComputeHarmonizedThemePalette(rgb, false);
            g_cachedThemePalettes.accentKey = key;
            g_cachedThemePalettes.valid     = true;
        }
    }
    return dark ? g_cachedThemePalettes.darkPal : g_cachedThemePalettes.lightPal;
}

ToneBrushes GetToneBrushes(const wchar_t* tone, bool dark) {
    const auto& pal = GetCurrentThemePalette(dark);
    const ThemeToneColors* t = &pal.slate;
    if (tone) {
        if (wcscmp(tone, L"Emerald") == 0)    t = &pal.active;
        else if (wcscmp(tone, L"Amber") == 0) t = &pal.warn;
        else if (wcscmp(tone, L"Red") == 0)   t = &pal.danger;
        else if (wcscmp(tone, L"Blue") == 0)  t = &pal.info;
    }
    return ToneBrushes{
        MakeBrushRgb(t->bg),
        MakeBrushRgb(t->border),
        MakeBrushRgb(t->title),
        MakeBrushRgb(t->dot)
    };
}

static void ConstrainElementPopupsToRootBounds(DependencyObject const& root) {
    if (!root) return;
    try {
        if (auto popup = root.try_as<winrt::Microsoft::UI::Xaml::Controls::Primitives::Popup>()) {
            popup.ShouldConstrainToRootBounds(true);
        }
        const int count = VisualTreeHelper::GetChildrenCount(root);
        for (int i = 0; i < count; ++i) {
            if (auto child = VisualTreeHelper::GetChild(root, i)) {
                ConstrainElementPopupsToRootBounds(child);
            }
        }
    } catch (...) {}
}

static winrt::Microsoft::UI::Xaml::Controls::Primitives::Popup FindDescendantPopup(DependencyObject const& root) {
    if (!root) return nullptr;
    try {
        if (auto p = root.try_as<winrt::Microsoft::UI::Xaml::Controls::Primitives::Popup>()) {
            return p;
        }
        const int count = VisualTreeHelper::GetChildrenCount(root);
        for (int i = 0; i < count; ++i) {
            if (auto found = FindDescendantPopup(VisualTreeHelper::GetChild(root, i))) {
                return found;
            }
        }
    } catch (...) {}
    return nullptr;
}

static ListView FindDescendantListView(DependencyObject const& root) {
    if (!root) return nullptr;
    try {
        if (auto lv = root.try_as<ListView>()) {
            return lv;
        }
        const int count = VisualTreeHelper::GetChildrenCount(root);
        for (int i = 0; i < count; ++i) {
            if (auto found = FindDescendantListView(VisualTreeHelper::GetChild(root, i))) {
                return found;
            }
        }
    } catch (...) {}
    return nullptr;
}

static ScrollViewer FindDescendantScrollViewer(DependencyObject const& root) {
    if (!root) return nullptr;
    try {
        if (auto sv = root.try_as<ScrollViewer>()) {
            return sv;
        }
        const int count = VisualTreeHelper::GetChildrenCount(root);
        for (int i = 0; i < count; ++i) {
            if (auto found = FindDescendantScrollViewer(VisualTreeHelper::GetChild(root, i))) {
                return found;
            }
        }
    } catch (...) {}
    return nullptr;
}

static ListView FindAutoSuggestListView(AutoSuggestBox const& box) {
    if (!box) return nullptr;
    try {
        if (auto popup = FindDescendantPopup(box)) {
            if (auto lv = FindDescendantListView(popup.Child())) {
                return lv;
            }
        }
        if (auto xr = box.XamlRoot()) {
            auto popups = VisualTreeHelper::GetOpenPopupsForXamlRoot(xr);
            for (auto const& popup : popups) {
                if (auto lv = FindDescendantListView(popup.Child())) {
                    if (lv.ItemsSource() == box.ItemsSource()) {
                        return lv;
                    }
                }
            }
        }
    } catch (...) {}
    return nullptr;
}

static void ApplyFontPasteButtonState(Button const& btn, const std::wstring& copiedFontName) {
    if (!btn) return;
    const bool hasCopied = !copiedFontName.empty();
    btn.IsEnabled(hasCopied);
    if (hasCopied) {
        ToolTipService::SetToolTip(btn, box_value(W2H(i18n::TrFmt("gui.fontsub.btn.paste_font_tip", copiedFontName.c_str()))));
    } else {
        ToolTipService::SetToolTip(btn, box_value(W2H(i18n::Tr("gui.fontsub.btn.paste_font_empty_tip"))));
    }
}

std::wstring FormatDiagDetailText(const DiagFailureRecord& r) {
    DiagUserExplanation ex = ExplainDiagFailureForUser(r, i18n::GetActiveLanguageCode());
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

    // Setup real-time Saeot-scoped Performance Monitor timer (1000ms; active strictly while Perf tab is visible)
    m_perfTimer = DispatcherTimer();
    m_perfTimer.Interval(std::chrono::milliseconds(1000));
    m_perfTimer.Tick([this](auto&&, auto&&) {
        if (m_perfClosing.load() || m_perfPaused ||
            m_currentPage != UiNavPage::Diagnostics || m_diagActiveTab != 1) {
            StopPerfMonitorTimer();
            return;
        }
        TriggerPerfSampleAsync(/*forceRefreshProcesses=*/false, /*forceRefreshSpecs=*/false);
    });

    // Debounced window placement & menu collapse state persistence timer (400ms)
    m_winStateSaveTimer = DispatcherTimer();
    m_winStateSaveTimer.Interval(std::chrono::milliseconds(400));
    m_winStateSaveTimer.Tick([this](auto&&, auto&&) {
        m_winStateSaveTimer.Stop();
        FlushPendingWindowStateSave();
    });

    // Shared 30 FPS marquee timer for 2-tier font suggestion dropdowns (auto-stops when closed -> 0% idle CPU)
    m_fontMarqueeTimer = DispatcherTimer();
    m_fontMarqueeTimer.Interval(std::chrono::milliseconds(33));
    m_fontMarqueeTimer.Tick([this](auto&&, auto&&) {
        TickFontSuggestionMarquees();
    });

    // 60 FPS Snake game animation & step timer (active strictly while a Snake session is open)
    m_snakeTimer = DispatcherTimer();
    m_snakeTimer.Interval(std::chrono::milliseconds(16));
    m_snakeTimer.Tick([this](auto&&, auto&&) {
        OnSnakeLoopTick();
    });

    // Hide instead of closing when user clicks 'X', keeping tray resident!
    AppWindow().Closing([this](winrt::Microsoft::UI::Windowing::AppWindow const&, AppWindowClosingEventArgs const& args) {
        if (m_snakeSessionActive) {
            EndSnakeChallengeSession(/*navigateToGeneral=*/true);
        }
        if (AppWindow().IsVisible()) {
            RecordCurrentNormalWindowBounds();
            m_pendingMaximizeOnShow = m_trackedWinState.maximized;
            m_winStateDirty = true;
            FlushPendingWindowStateSave();
        }
        if (m_allowRealClose || Backend().shuttingDownTray) {
            return;
        }
        if (m_updPhase == UpdateDialogPhase::Downloading) {
            args.Cancel(true);
            return;
        }
        args.Cancel(true);
        // Stop background perf sampling timer while Settings window is hidden (0% idle CPU)
        StopPerfMonitorTimer();
        // Always re-lock & collapse Fine-Tuning when Settings closes so reopening starts clean!
        SetOpticalTuningEditUnlocked(false);
        if (BodyTuning()) {
            BodyTuning().Visibility(Visibility::Collapsed);
            if (ChevronTuning()) ChevronTuning().Glyph(L"\xE70D");
            for (auto& c : m_collapsibleCards) {
                if (c.body == BodyTuning()) { c.expanded = false; break; }
            }
        }
        DismissAllOpenDropdowns();
        CancelOrFlushActiveInlineEditor(/*commitIfNewSource=*/false);
        RevertUncommittedPersistentFontBoxes();
        AppWindow().Hide();
    });

    // Wire backend window handle
    SetMainWindowHwnd(m_hwnd);

    // Build the 7 Microsoft Windows UI System Font setting cards & wire sub-tab switcher
    InitializeWinUiFontCards();
    InitializeWinUiPreviewInteractions();
    RegisterCollapsibleCards();
    InitLivePreviewControls();
    InstallDropdownDismissGuards();
    SelectFontSubSubTab(GetLaunchConfig().fontSubSubTab);
    SelectMacInputSubTab(GetLaunchConfig().macInputSubTab);

    // Wire all 3 Common Style replacement font pickers with in-app Copy/Paste, Cancel ("입력 취소"),
    // No Replacement ("대체 폰트 지정 안함"), and focus-safe original-value preservation.
    WirePersistentTargetFontPicker(
        AsbCommonSans(), BtnCopyCommonSans(), BtnPasteCommonSans(), BtnCancelCommonSans(), BtnNoneCommonSans(),
        [this]() { return m_fontSubDraft.sansSerifFont; },
        [this](const std::wstring& v) { HandleCommonStyleCommit(0, v); },
        m_commonSyncButtons[0]);
    WirePersistentTargetFontPicker(
        AsbCommonSerif(), BtnCopyCommonSerif(), BtnPasteCommonSerif(), BtnCancelCommonSerif(), BtnNoneCommonSerif(),
        [this]() { return m_fontSubDraft.serifFont; },
        [this](const std::wstring& v) { HandleCommonStyleCommit(1, v); },
        m_commonSyncButtons[1]);
    WirePersistentTargetFontPicker(
        AsbCommonMono(), BtnCopyCommonMono(), BtnPasteCommonMono(), BtnCancelCommonMono(), BtnNoneCommonMono(),
        [this]() { return m_fontSubDraft.fixedWidthFont; },
        [this](const std::wstring& v) { HandleCommonStyleCommit(2, v); },
        m_commonSyncButtons[2]);

    // Keep sidebar version footer, admin shield, toggle switch, FontSub reboot badge & inner responsive layout
    // synchronized INSTANTLY on PaneOpening / PaneClosing / IsPaneOpenProperty (zero 1-beat animation lag!)
    if (auto nav = NavView()) {
        nav.IsPaneOpen(m_desiredNavPaneOpen);
        nav.PaneOpening([this](NavigationView const& sender, IInspectable const&) {
            if (!m_navPaneStateRestored && !m_desiredNavPaneOpen) {
                sender.IsPaneOpen(false);
                OnNavPaneOpenStateTransition(false, /*isSettled=*/true);
                return;
            }
            OnNavPaneOpenStateTransition(true);
            if (m_navPaneStateRestored && sender.DisplayMode() == NavigationViewDisplayMode::Expanded) {
                if (!m_desiredNavPaneOpen) {
                    m_desiredNavPaneOpen = true;
                    m_trackedWinState.navPaneOpen = true;
                    ScheduleSaveWindowState();
                }
            }
        });
        nav.PaneClosing([this](NavigationView const& sender, NavigationViewPaneClosingEventArgs const&) {
            OnNavPaneOpenStateTransition(false);
            if (m_navPaneStateRestored && sender.DisplayMode() == NavigationViewDisplayMode::Expanded) {
                if (m_desiredNavPaneOpen) {
                    m_desiredNavPaneOpen = false;
                    m_trackedWinState.navPaneOpen = false;
                    ScheduleSaveWindowState();
                }
            }
        });
        m_navIsPaneOpenPropToken = nav.RegisterPropertyChangedCallback(
            NavigationView::IsPaneOpenProperty(),
            [weak = get_weak()](DependencyObject const& sender, DependencyProperty const&) {
                if (auto self = weak.get()) {
                    if (auto n = sender.try_as<NavigationView>()) {
                        if (!self->m_navPaneStateRestored && !self->m_desiredNavPaneOpen && n.IsPaneOpen()) {
                            n.IsPaneOpen(false);
                            self->OnNavPaneOpenStateTransition(false, /*isSettled=*/true);
                            return;
                        }
                        self->OnNavPaneOpenStateTransition(n.IsPaneOpen());
                    }
                }
            });
        m_hasNavIsPaneOpenPropToken = true;
        nav.PaneOpened([this](NavigationView const& sender, IInspectable const&) {
            if (!m_navPaneStateRestored && !m_desiredNavPaneOpen) {
                sender.IsPaneOpen(false);
                OnNavPaneOpenStateTransition(false, /*isSettled=*/true);
                return;
            }
            OnNavPaneOpenStateTransition(true, /*isSettled=*/true);
            if (m_navPaneStateRestored && sender.DisplayMode() == NavigationViewDisplayMode::Expanded) {
                if (!m_desiredNavPaneOpen) {
                    m_desiredNavPaneOpen = true;
                    m_trackedWinState.navPaneOpen = true;
                    ScheduleSaveWindowState();
                }
            }
        });
        nav.PaneClosed([this](NavigationView const& sender, IInspectable const&) {
            OnNavPaneOpenStateTransition(false, /*isSettled=*/true);
            if (m_navPaneStateRestored && sender.DisplayMode() == NavigationViewDisplayMode::Expanded) {
                if (m_desiredNavPaneOpen) {
                    m_desiredNavPaneOpen = false;
                    m_trackedWinState.navPaneOpen = false;
                    ScheduleSaveWindowState();
                }
            }
        });
        nav.DisplayModeChanged([this](NavigationView const& n, NavigationViewDisplayModeChangedEventArgs const&) {
            if (!m_navPaneStateRestored) {
                ApplyRestoredNavPaneState();
            } else if (!m_desiredNavPaneOpen && n.DisplayMode() == NavigationViewDisplayMode::Expanded && n.IsPaneOpen()) {
                // Keep user's explicit collapsed preference when widening back from Compact -> Expanded
                n.IsPaneOpen(false);
            }
            OnNavPaneOpenStateTransition(n.IsPaneOpen(), /*isSettled=*/true);
        });
    }

    InstallScrollDepthShadowWatchers();

    // Live-track Windows System Theme / Accent Color changes
    try {
        m_uiColorValuesChangedToken = m_uiSettings.ColorValuesChanged(
            [this](winrt::Windows::UI::ViewManagement::UISettings const&, IInspectable const&) {
                if (m_dispatcher) {
                    m_dispatcher.TryEnqueue([this]() {
                        ApplyTheme(Backend().uiDarkMode);
                    });
                }
            });
        m_hasUiColorToken = true;
    } catch (...) {}

    // Populate localized strings, theme, controls, and initial state
    RootGrid().Loaded([this](IInspectable const&, RoutedEventArgs const&) {
        UpdateTitleBarBrandIconForCurrentDpi();
        UpdateTitleBarResponsiveLayout(RootGrid().ActualWidth());
        UpdateTitleBarPassthroughRegions();
        UpdateViewportChromeForNavDisplayMode();
        ScheduleScrollDepthShadowUpdate();
        if (!GetLaunchConfig().scrollToSection.empty() && m_dispatcher) {
            const std::wstring targetSec = GetLaunchConfig().scrollToSection;
            m_dispatcher.TryEnqueue(DispatcherQueuePriority::Low, [this, targetSec]() {
                if (!ScrollRendering()) return;
                ScrollRendering().UpdateLayout();
                FrameworkElement target{ nullptr };
                if (_wcsicmp(targetSec.c_str(), L"nfd") == 0)        target = CardNfdSettings();
                else if (_wcsicmp(targetSec.c_str(), L"appaa") == 0) target = CardAppAaSettings();
                if (target) {
                    auto pt = target.TransformToVisual(RenderingContainer()).TransformPoint({ 0.0f, 0.0f });
                    ScrollRendering().ChangeView(nullptr, std::max(0.0, static_cast<double>(pt.Y) - 12.0), nullptr, true);
                }
            });
        }
        if (auto xr = RootGrid().XamlRoot()) {
            xr.Changed([this](XamlRoot const&, XamlRootChangedEventArgs const&) {
                UpdateTitleBarBrandIconForCurrentDpi();
                UpdateMinWindowSizeForCurrentDpi();
                UpdateTitleBarResponsiveLayout(RootGrid().ActualWidth());
                ScheduleTitleBarPassthroughUpdate();
                ScheduleScrollDepthShadowUpdate();
                RefreshLivePreviewBitmap(false);
                if (m_currentPage == UiNavPage::Diagnostics && m_diagActiveTab == 1) {
                    RedrawPerfCharts();
                }
            });
        }
    });
    RefreshLocalization();
    ApplyTheme(Backend().uiDarkMode);
    if (GetLaunchConfig().demoUnlockTuning) {
        m_tuningEditUnlocked = true;
    }
    SelectPage(UiNavPage::Rendering);
    RefreshFromBackend();
}

MainWindow::~MainWindow() {
    m_updClosing.store(true);
    m_perfClosing.store(true);
    if (m_hasUiColorToken) {
        try { m_uiSettings.ColorValuesChanged(m_uiColorValuesChangedToken); } catch (...) {}
        m_hasUiColorToken = false;
    }
    if (m_hasNavIsPaneOpenPropToken) {
        try {
            if (auto nav = NavView()) {
                nav.UnregisterPropertyChangedCallback(NavigationView::IsPaneOpenProperty(), m_navIsPaneOpenPropToken);
            }
        } catch (...) {}
        m_hasNavIsPaneOpenPropToken = false;
    }
    if (m_updateCooldownTimer) m_updateCooldownTimer.Stop();
    if (m_copyFlashTimer) m_copyFlashTimer.Stop();
    if (m_winStateSaveTimer) m_winStateSaveTimer.Stop();
    if (m_fontMarqueeTimer) m_fontMarqueeTimer.Stop();
    if (m_snakeTimer) m_snakeTimer.Stop();
    if (m_snakeSessionActive) {
        RecordSnakeScoreIfEligible();
        m_snakeSessionActive = false;
    }
    FlushPendingWindowStateSave();
    if (m_perfTimer) m_perfTimer.Stop();
    if (m_perfWorker.joinable()) m_perfWorker.join();
    if (m_updWorker.joinable()) m_updWorker.join();
    ReleaseUpgradeOpSlot();
}

HWND MainWindow::GetHwnd() const noexcept {
    return m_hwnd;
}

void MainWindow::ConfigureWindowChrome() {
    auto appWin = AppWindow();
    if (AppWindowTitleBar::IsCustomizationSupported()) {
        appWin.TitleBar().ExtendsContentIntoTitleBar(true);
    } else {
        // Windows 10 (1809-22H2): AppWindowTitleBar customization is not supported.
        // Keep native Windows 10 titlebar for reliable window dragging & caption buttons,
        // and let AppTitleBar act as a clean full-width status/action header strip.
        if (auto reserveCol = ColTitleBarCaptionReserve()) {
            reserveCol.Width(GridLength{ 0.0, GridUnitType::Pixel });
        }
        if (auto barContent = AppTitleBarContent()) {
            barContent.Padding(Thickness{ 14.0, 0.0, 14.0, 0.0 });
        }
    }
    const std::wstring icoPath = EnsureCachedBrandIconFile();
    if (!icoPath.empty()) {
        appWin.SetIcon(W2H(icoPath));
    }
    UpdateTitleBarBrandIconForCurrentDpi();

    // Restore saved window position, size, maximized flag & sidebar collapse state cleanly.
    // If display topology/resolution/DPI changed so saved geometry can no longer be restored smoothly,
    // ResolveSettingsWindowPlacement preserves navPaneOpen while fitting the window safely on screen.
    m_trackedWinState = Backend().generalSettings.settingsWin;
    if (GetLaunchConfig().demoShowcase) {
        m_trackedWinState = SettingsWindowSavedState{};
    }
    m_desiredNavPaneOpen = m_trackedWinState.navPaneOpen;

    const auto monitors = EnumCurrentDisplayWorkAreas();
    const ResolvedWindowPlacement resolved = ResolveSettingsWindowPlacement(m_trackedWinState, monitors);
    ApplyResolvedWindowGeometry(resolved, /*allowImmediateMaximize=*/false);

    // Transparent caption buttons blending cleanly into Mica titlebar
    if (AppWindowTitleBar::IsCustomizationSupported()) {
        auto tb = appWin.TitleBar();
        tb.ButtonBackgroundColor(winrt::Microsoft::UI::Colors::Transparent());
        tb.ButtonInactiveBackgroundColor(winrt::Microsoft::UI::Colors::Transparent());
    }
}

void MainWindow::ApplyResolvedWindowGeometry(const ResolvedWindowPlacement& placement, bool allowImmediateMaximize) {
    auto appWin = AppWindow();
    if (!appWin) return;

    m_restoringWindowPlacement = true;
    try {
        if (auto presenter = appWin.Presenter().try_as<OverlappedPresenter>()) {
            if (presenter.State() == OverlappedPresenterState::Maximized ||
                presenter.State() == OverlappedPresenterState::Minimized) {
                presenter.Restore();
            }
        }

        const winrt::Windows::Graphics::RectInt32 targetRect{
            placement.x, placement.y, placement.width, placement.height
        };
        appWin.MoveAndResize(targetRect);

        // Cross-monitor DPI guard: if crossing a DPI boundary triggered WM_DPICHANGED scaling,
        // re-apply exact target physical rect once on the destination monitor's DPI context.
        const auto curPos = appWin.Position();
        const auto curSz  = appWin.Size();
        if (std::abs(curPos.X - placement.x) > 2 || std::abs(curPos.Y - placement.y) > 2 ||
            std::abs(curSz.Width - placement.width) > 2 || std::abs(curSz.Height - placement.height) > 2) {
            appWin.MoveAndResize(targetRect);
        }

        UpdateMinWindowSizeForCurrentDpi();

        HMONITOR mon = m_hwnd ? MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST) : nullptr;
        const uint32_t monDpi = QueryMonitorDpiSafe(mon);

        m_trackedWinState.hasGeometry = true;
        m_trackedWinState.x           = placement.x;
        m_trackedWinState.y           = placement.y;
        m_trackedWinState.width       = placement.width;
        m_trackedWinState.height      = placement.height;
        m_trackedWinState.dpi         = monDpi;
        m_trackedWinState.maximized   = placement.maximized;
        m_trackedWinState.navPaneOpen = placement.navPaneOpen;

        if (placement.maximized) {
            if (allowImmediateMaximize) {
                if (auto presenter = appWin.Presenter().try_as<OverlappedPresenter>()) {
                    presenter.Maximize();
                }
                m_pendingMaximizeOnShow = false;
            } else {
                // Defer Maximize() until ShowAndNavigate() so a hidden tray startup never flashes visible
                m_pendingMaximizeOnShow = true;
            }
        } else {
            m_pendingMaximizeOnShow = false;
        }
    } catch (...) {}
    m_restoringWindowPlacement = false;
}

void MainWindow::ApplyRestoredNavPaneState() {
    auto nav = NavView();
    if (!nav) return;
    const auto dm = nav.DisplayMode();
    if (!m_desiredNavPaneOpen) {
        if (nav.IsPaneOpen()) {
            nav.IsPaneOpen(false);
        }
        OnNavPaneOpenStateTransition(false, /*isSettled=*/true);
    } else if (dm == NavigationViewDisplayMode::Expanded) {
        if (!nav.IsPaneOpen()) {
            nav.IsPaneOpen(true);
        }
        OnNavPaneOpenStateTransition(true, /*isSettled=*/true);
    } else {
        // In Compact/Minimal mode keep pane closed (do not block content with an overlay drawer on launch)
        OnNavPaneOpenStateTransition(nav.IsPaneOpen(), /*isSettled=*/true);
    }
}

void MainWindow::EnsureWindowVisibleOnCurrentDisplays() {
    if (GetLaunchConfig().demoShowcase) return;
    const auto monitors = EnumCurrentDisplayWorkAreas();
    const ResolvedWindowPlacement resolved = ResolveSettingsWindowPlacement(m_trackedWinState, monitors);
    if (resolved.usedSafeFallback) {
        ApplyResolvedWindowGeometry(resolved, /*allowImmediateMaximize=*/false);
        m_winStateDirty = true;
        ScheduleSaveWindowState();
    } else if (auto appWin = AppWindow()) {
        // Ensure hidden window hasn't drifted from saved normal rect while displays changed
        if (!m_pendingMaximizeOnShow) {
            const auto pos = appWin.Position();
            const auto sz  = appWin.Size();
            if (std::abs(pos.X - resolved.x) > 2 || std::abs(pos.Y - resolved.y) > 2 ||
                std::abs(sz.Width - resolved.width) > 2 || std::abs(sz.Height - resolved.height) > 2) {
                ApplyResolvedWindowGeometry(resolved, /*allowImmediateMaximize=*/false);
            }
        }
    }
}

void MainWindow::RecordCurrentNormalWindowBounds() {
    if (m_restoringWindowPlacement || GetLaunchConfig().standalonePreview) return;
    auto appWin = AppWindow();
    if (!appWin) return;

    auto presenter = appWin.Presenter().try_as<OverlappedPresenter>();
    if (!presenter) return;
    const auto st = presenter.State();
    if (st == OverlappedPresenterState::Minimized) {
        // Never overwrite saved normal bounds or maximized state with minimized off-screen coords
        return;
    }

    HMONITOR curMon = m_hwnd ? MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST) : nullptr;
    const uint32_t curDpi = QueryMonitorDpiSafe(curMon);

    if (st == OverlappedPresenterState::Maximized) {
        m_trackedWinState.maximized = true;
        // If user moved a maximized window to another monitor (e.g. Win+Shift+Arrow), re-anchor normal rect there
        MONITORINFO mi{ sizeof(mi) };
        if (curMon && GetMonitorInfoW(curMon, &mi)) {
            const int32_t cx = m_trackedWinState.x + m_trackedWinState.width / 2;
            const int32_t cy = m_trackedWinState.y + m_trackedWinState.height / 2;
            const bool insideCurMon = m_trackedWinState.hasGeometry &&
                cx >= mi.rcWork.left && cx <= mi.rcWork.right &&
                cy >= mi.rcWork.top  && cy <= mi.rcWork.bottom;
            if (!insideCurMon) {
                DisplayWorkAreaInfo monInfo{
                    mi.rcWork.left, mi.rcWork.top, mi.rcWork.right, mi.rcWork.bottom,
                    curDpi, (mi.dwFlags & MONITORINFOF_PRIMARY) != 0
                };
                const ResolvedWindowPlacement safe = detail::MakeSafeCenteredPlacement(
                    monInfo, m_desiredNavPaneOpen, /*isFallback=*/false);
                m_trackedWinState.hasGeometry = true;
                m_trackedWinState.x           = safe.x;
                m_trackedWinState.y           = safe.y;
                m_trackedWinState.width       = safe.width;
                m_trackedWinState.height      = safe.height;
                m_trackedWinState.dpi         = curDpi;
            }
        }
        return;
    }

    // Restored (normal) window state: capture exact virtual-screen physical pixels
    const auto pos = appWin.Position();
    const auto sz  = appWin.Size();
    if (sz.Width >= 320 && sz.Height >= 240 && pos.X > -30000 && pos.Y > -30000) {
        m_trackedWinState.hasGeometry = true;
        m_trackedWinState.x           = pos.X;
        m_trackedWinState.y           = pos.Y;
        m_trackedWinState.width       = sz.Width;
        m_trackedWinState.height      = sz.Height;
        m_trackedWinState.dpi         = curDpi;
        m_trackedWinState.maximized   = false;
    }
}

void MainWindow::ScheduleSaveWindowState() {
    if (GetLaunchConfig().standalonePreview || m_restoringWindowPlacement) return;
    m_winStateDirty = true;
    if (m_winStateSaveTimer) {
        m_winStateSaveTimer.Stop();
        m_winStateSaveTimer.Start();
    }
}

void MainWindow::FlushPendingWindowStateSave() {
    if (GetLaunchConfig().standalonePreview) return;
    m_trackedWinState.navPaneOpen = m_desiredNavPaneOpen;
    const auto& prev = Backend().generalSettings.settingsWin;
    const bool changed =
        prev.hasGeometry != m_trackedWinState.hasGeometry ||
        prev.x           != m_trackedWinState.x ||
        prev.y           != m_trackedWinState.y ||
        prev.width       != m_trackedWinState.width ||
        prev.height      != m_trackedWinState.height ||
        prev.dpi         != m_trackedWinState.dpi ||
        prev.maximized   != m_trackedWinState.maximized ||
        prev.navPaneOpen != m_trackedWinState.navPaneOpen;
    if (m_winStateDirty || changed) {
        m_winStateDirty = false;
        ActionSaveSettingsWindowState(m_trackedWinState);
    }
}

void MainWindow::UpdateMinWindowSizeForCurrentDpi() {
    auto appWin = AppWindow();
    if (!appWin) return;
    UINT dpi = 96u;
    if (auto xr = RootGrid().XamlRoot()) {
        const double rs = xr.RasterizationScale();
        if (rs > 0.0) dpi = static_cast<UINT>(std::lround(rs * 96.0));
    } else if (m_hwnd) {
        dpi = GetDpiForWindow(m_hwnd);
    } else {
        dpi = GetDpiForSystem();
    }
    if (dpi < 96u || dpi > 576u) dpi = 96u;
    if (auto presenter = appWin.Presenter().try_as<OverlappedPresenter>()) {
        presenter.PreferredMinimumWidth(MulDiv(460, static_cast<int>(dpi), 96));
        presenter.PreferredMinimumHeight(MulDiv(420, static_cast<int>(dpi), 96));
    }
}

void MainWindow::UpdateTitleBarBrandIconForCurrentDpi() {
    auto brandImg = TitleBarBrandIcon();
    if (!brandImg) return;
    double scale = 1.0;
    if (auto xr = RootGrid().XamlRoot()) {
        const double rs = xr.RasterizationScale();
        if (rs > 0.0) scale = rs;
    } else {
        UINT dpi = m_hwnd ? GetDpiForWindow(m_hwnd) : GetDpiForSystem();
        if (dpi > 0) scale = static_cast<double>(dpi) / 96.0;
    }
    const int targetPx = std::clamp(static_cast<int>(std::lround(24.0 * scale)), 16, 256);
    if (targetPx == m_lastBrandIconPx) return;

    int bw = 0, bh = 0;
    std::vector<uint8_t> bgra;
    if (LoadEmbeddedAppIconPremulBGRA(bw, bh, bgra, targetPx) && bw > 0 && bh > 0) {
        WriteableBitmap bmp(bw, bh);
        auto pixelBuf = bmp.PixelBuffer();
        if (auto byteAccess = pixelBuf.try_as<::Windows::Storage::Streams::IBufferByteAccess>()) {
            uint8_t* dst = nullptr;
            if (SUCCEEDED(byteAccess->Buffer(&dst)) && dst &&
                bgra.size() == static_cast<size_t>(bw) * static_cast<size_t>(bh) * 4u) {
                std::memcpy(dst, bgra.data(), bgra.size());
            }
        }
        bmp.Invalidate();
        brandImg.Source(bmp);
        m_lastBrandIconPx = targetPx;
    }
}

void MainWindow::UpdateTitleBarPassthroughRegions() {
    try {
        auto appWin = AppWindow();
        auto bar = AppTitleBar();
        if (!appWin || !bar || !AppWindowTitleBar::IsCustomizationSupported()) return;

        auto xr = RootGrid().XamlRoot();
        if (!xr) return;
        const double scale = xr.RasterizationScale();
        if (scale <= 0.0) return;

        const int32_t barW = static_cast<int32_t>(std::ceil(bar.ActualWidth() * scale));
        const int32_t barH = static_cast<int32_t>(std::ceil(bar.ActualHeight() * scale));
        if (barW <= 0 || barH <= 0) return;

        auto tb = appWin.TitleBar();
        const int32_t rightInset = std::max<int32_t>(0, tb.RightInset());
        const int32_t usableRight = std::max<int32_t>(0, barW - rightInset);

        // Titlebar is clean brand icon + title only; full width left of caption buttons is draggable
        std::vector<winrt::Windows::Graphics::RectInt32> dragRects;
        if (usableRight > 0) {
            dragRects.push_back({ 0, 0, usableRight, barH });
        }

        if (!dragRects.empty()) {
            tb.SetDragRectangles(dragRects);
        }
    } catch (...) {}
}

void MainWindow::ScheduleTitleBarPassthroughUpdate() {
    if (m_dispatcher) {
        m_dispatcher.TryEnqueue(DispatcherQueuePriority::Low, [this]() {
            UpdateTitleBarPassthroughRegions();
        });
    } else {
        UpdateTitleBarPassthroughRegions();
    }
}

void MainWindow::RefreshTitleBarToggleSwitch() {
    auto btn   = BtnToggleActive();
    auto track = TitleToggleTrack();
    auto thumb = TitleToggleThumb();
    if (!btn || !track || !thumb) return;

    const bool dark = Backend().uiDarkMode;
    const TrayVisualState st = QueryVisualState();
    const bool toggleBusy = IsToggleOpInFlight();

    std::wstring tipText;
    if (toggleBusy) {
        const ToneBrushes blueTb = GetToneBrushes(L"Blue", dark);
        track.Fill(blueTb.bg);
        thumb.Visibility(Visibility::Collapsed);
        if (TitleToggleOnGlyph())  TitleToggleOnGlyph().Visibility(Visibility::Collapsed);
        if (TitleToggleOffRing())  TitleToggleOffRing().Visibility(Visibility::Collapsed);
        if (TitleToggleBusyRing()) {
            TitleToggleBusyRing().Visibility(Visibility::Visible);
            TitleToggleBusyRing().IsActive(true);
        }
        btn.IsEnabled(false);
        tipText = i18n::Tr("gui.toggle.switch_busy_tip");
    } else {
        if (TitleToggleBusyRing()) {
            TitleToggleBusyRing().IsActive(false);
            TitleToggleBusyRing().Visibility(Visibility::Collapsed);
        }
        thumb.Visibility(Visibility::Visible);
        btn.IsEnabled(true);

        const auto& pal = GetCurrentThemePalette(dark);
        if (st == kVisualActive) {
            // Eye-comfortable system-complementary ON track, thumb docked right, crisp vector checkmark on left
            track.Fill(MakeBrushRgb(pal.active.toggleTrack));
            thumb.HorizontalAlignment(HorizontalAlignment::Right);
            if (TitleToggleOnGlyph()) TitleToggleOnGlyph().Visibility(Visibility::Visible);
            if (TitleToggleOffRing()) TitleToggleOffRing().Visibility(Visibility::Collapsed);
            tipText = i18n::Tr("gui.toggle.switch_active_tip");
        } else if (st == kVisualInactive) {
            // Clean system-harmonized neutral OFF track, thumb docked left, subtle ring indicator on right
            track.Fill(MakeBrushRgb(pal.slate.toggleTrack));
            thumb.HorizontalAlignment(HorizontalAlignment::Left);
            if (TitleToggleOnGlyph()) TitleToggleOnGlyph().Visibility(Visibility::Collapsed);
            if (TitleToggleOffRing()) {
                TitleToggleOffRing().Stroke(dark ? MakeBrush(226, 232, 240, 210) : MakeBrush(255, 255, 255, 225));
                TitleToggleOffRing().Visibility(Visibility::Visible);
            }
            tipText = i18n::Tr("gui.toggle.switch_paused_tip");
        } else {
            // Engine stopped: calm warm-amber OFF track, thumb docked left
            track.Fill(MakeBrushRgb(pal.warn.toggleTrack));
            thumb.HorizontalAlignment(HorizontalAlignment::Left);
            if (TitleToggleOnGlyph()) TitleToggleOnGlyph().Visibility(Visibility::Collapsed);
            if (TitleToggleOffRing()) {
                TitleToggleOffRing().Stroke(MakeBrush(255, 255, 255, 225));
                TitleToggleOffRing().Visibility(Visibility::Visible);
            }
            tipText = i18n::Tr("gui.toggle.switch_stopped_tip");
        }
    }

    ToolTipService::SetToolTip(btn, box_value(W2H(tipText)));
    winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(btn, W2H(tipText));
}

void MainWindow::DisableNavFooterScrollbars() {
    auto disableSv = [](ScrollViewer const& sv) {
        if (!sv) return;
        sv.VerticalScrollBarVisibility(ScrollBarVisibility::Disabled);
        sv.HorizontalScrollBarVisibility(ScrollBarVisibility::Disabled);
        sv.VerticalScrollMode(ScrollMode::Disabled);
        sv.HorizontalScrollMode(ScrollMode::Disabled);
    };
    try {
        // 1. Walk UP from NavItemSnake, NavItemGeneral & NavVersionFooterBorder to disable their enclosing ScrollViewer directly
        for (DependencyObject start : { DependencyObject(NavItemSnake()), DependencyObject(NavItemGeneral()), DependencyObject(NavVersionFooterBorder()) }) {
            DependencyObject cur = start;
            for (int depth = 0; cur && depth < 12; ++depth) {
                if (auto sv = cur.try_as<ScrollViewer>()) {
                    disableSv(sv);
                }
                cur = VisualTreeHelper::GetParent(cur);
            }
        }
        // 2. Also scan NavigationView visual tree for any named Footer ScrollViewer
        if (auto nav = NavView()) {
            std::vector<DependencyObject> stack;
            stack.push_back(nav);
            while (!stack.empty()) {
                DependencyObject cur = stack.back();
                stack.pop_back();
                if (!cur) continue;
                if (auto sv = cur.try_as<ScrollViewer>()) {
                    const std::wstring name(sv.Name().c_str());
                    if (name.find(L"Footer") != std::wstring::npos ||
                        name.find(L"footer") != std::wstring::npos) {
                        disableSv(sv);
                    }
                }
                const int32_t count = VisualTreeHelper::GetChildrenCount(cur);
                for (int32_t i = 0; i < count; ++i) {
                    if (auto child = VisualTreeHelper::GetChild(cur, i)) {
                        if (auto fe = child.try_as<FrameworkElement>()) {
                            if (fe.Name() == L"PageViewportFrame") continue;
                        }
                        stack.push_back(child);
                    }
                }
            }
        }
    } catch (...) {}
}

void MainWindow::WireNavSplitViewInstantSnap() {
    if (m_navSplitViewSnapWired) return;
    try {
        if (auto nav = NavView()) {
            std::vector<DependencyObject> stack;
            stack.push_back(nav);
            while (!stack.empty()) {
                DependencyObject cur = stack.back();
                stack.pop_back();
                if (!cur) continue;
                if (auto sv = cur.try_as<SplitView>()) {
                    if (VisualTreeHelper::GetChildrenCount(sv) > 0) {
                        if (auto rootFe = VisualTreeHelper::GetChild(sv, 0).try_as<FrameworkElement>()) {
                            if (auto groups = VisualStateManager::GetVisualStateGroups(rootFe)) {
                                for (auto const& g : groups) {
                                    if (g.Name() == L"DisplayModeStates") {
                                        m_navSplitViewSnapWired = true;
                                        g.CurrentStateChanging(
                                            [weak = get_weak(), svWeak = make_weak(sv)](
                                                IInspectable const&, VisualStateChangedEventArgs const& args) {
                                                auto self = weak.get();
                                                auto s = svWeak.get();
                                                if (!self || !s || self->m_inSnapNavSplitView) return;
                                                auto ns = args.NewState();
                                                if (!ns) return;
                                                const hstring targetName = ns.Name();
                                                if (self->m_dispatcher) {
                                                    self->m_dispatcher.TryEnqueue(
                                                        DispatcherQueuePriority::High,
                                                        [weak, svWeak, targetName]() {
                                                            auto self2 = weak.get();
                                                            auto s2 = svWeak.get();
                                                            if (!self2 || !s2 || self2->m_inSnapNavSplitView) return;
                                                            self2->m_inSnapNavSplitView = true;
                                                            try {
                                                                VisualStateManager::GoToState(s2, targetName, /*useTransitions=*/false);
                                                            } catch (...) {}
                                                            self2->m_inSnapNavSplitView = false;
                                                        });
                                                }
                                            });
                                        return;
                                    }
                                }
                            }
                        }
                    }
                    break;
                }
                if (auto fe = cur.try_as<FrameworkElement>()) {
                    if (fe.Name() == L"PageViewportFrame") continue;
                }
                const int32_t count = VisualTreeHelper::GetChildrenCount(cur);
                for (int32_t i = 0; i < count; ++i) {
                    if (auto child = VisualTreeHelper::GetChild(cur, i)) {
                        stack.push_back(child);
                    }
                }
            }
        }
    } catch (...) {}
}

void MainWindow::SnapNavSplitViewVisualState(bool targetOpen, bool allowHighDefer) {
    try {
        if (auto nav = NavView()) {
            // Find NavigationView's internal RootSplitView and re-apply its target VisualState
            // with useTransitions=false ONLY once DisplayModeStates::CurrentState matches targetOpen
            // (PaneOpening fires right before SplitView updates CurrentState, so defer 1 High-priority
            // dispatch within the same frame to snap immediately once CurrentState enters Open*/Closed*!).
            std::vector<DependencyObject> stack;
            stack.push_back(nav);
            while (!stack.empty()) {
                DependencyObject cur = stack.back();
                stack.pop_back();
                if (!cur) continue;
                if (auto sv = cur.try_as<SplitView>()) {
                    if (VisualTreeHelper::GetChildrenCount(sv) > 0) {
                        if (auto rootFe = VisualTreeHelper::GetChild(sv, 0).try_as<FrameworkElement>()) {
                            if (auto groups = VisualStateManager::GetVisualStateGroups(rootFe)) {
                                for (auto const& g : groups) {
                                    if (g.Name() == L"DisplayModeStates") {
                                        if (auto st = g.CurrentState()) {
                                            const std::wstring stName(st.Name().c_str());
                                            const bool isStateOpen = (stName.rfind(L"Open", 0) == 0);
                                            const bool isStateClosed = (stName.rfind(L"Closed", 0) == 0);
                                            if ((targetOpen && isStateOpen) || (!targetOpen && isStateClosed)) {
                                                VisualStateManager::GoToState(sv, st.Name(), /*useTransitions=*/false);
                                            } else if (allowHighDefer && m_dispatcher) {
                                                m_dispatcher.TryEnqueue(DispatcherQueuePriority::High, [weak = get_weak(), targetOpen]() {
                                                    if (auto self = weak.get()) {
                                                        self->SnapNavSplitViewVisualState(targetOpen, /*allowHighDefer=*/false);
                                                    }
                                                });
                                            }
                                        }
                                        break;
                                    }
                                }
                            }
                        }
                    }
                    break;
                }
                if (auto fe = cur.try_as<FrameworkElement>()) {
                    if (fe.Name() == L"PageViewportFrame") continue;
                }
                const int32_t count = VisualTreeHelper::GetChildrenCount(cur);
                for (int32_t i = 0; i < count; ++i) {
                    if (auto child = VisualTreeHelper::GetChild(cur, i)) {
                        stack.push_back(child);
                    }
                }
            }
        }
    } catch (...) {}
}

void MainWindow::OnNavViewLoaded(IInspectable const&, RoutedEventArgs const&) {
    DisableNavFooterScrollbars();
    WireNavSplitViewInstantSnap();
    if (!m_navPaneStateRestored) {
        ApplyRestoredNavPaneState();
    } else {
        UpdateNavPaneFooterAndBadges();
    }
    if (m_dispatcher) {
        m_dispatcher.TryEnqueue(DispatcherQueuePriority::Low, [this]() {
            DisableNavFooterScrollbars();
            WireNavSplitViewInstantSnap();
            if (!m_navPaneStateRestored) {
                ApplyRestoredNavPaneState();
                if (AppWindow() && AppWindow().IsVisible()) {
                    m_navPaneStateRestored = true;
                }
            }
        });
    }
}

void MainWindow::RegisterCollapsibleCards() {
    m_collapsibleCards.clear();
    auto reg = [&](Button const& btn, FontIcon const& chevron, UIElement const& body, bool initialExpanded) {
        if (!btn || !chevron || !body) return;
        CollapsibleCardBinding b{};
        b.btn      = btn;
        b.chevron  = chevron;
        b.body     = body;
        b.expanded = initialExpanded;
        body.Visibility(initialExpanded ? Visibility::Visible : Visibility::Collapsed);
        chevron.Glyph(initialExpanded ? L"\xE70E" : L"\xE70D");
        m_collapsibleCards.push_back(std::move(b));
    };

    // Page 1: Font Rendering (Fine-Tuning always collapsed by default!)
    reg(BtnCollapsePreview(),         ChevronPreview(),         BodyPreviewCard(),         true);
    reg(BtnCollapseRendProfile(),     ChevronRendProfile(),     BodyRendProfile(),         true);
    reg(BtnCollapseTuning(),          ChevronTuning(),          BodyTuning(),              false);
    reg(BtnCollapseFeatureToggles(),  ChevronFeatureToggles(),  GridFeatureToggles(),      true);
    reg(BtnCollapseNfd(),             ChevronNfd(),             BodyNfdSettings(),         true);
    reg(BtnCollapseAppAa(),           ChevronAppAa(),           BodyAppAaSettings(),       true);

    // Page 1B: Font Substitution
    reg(BtnCollapseFontSubPriority(), ChevronFontSubPriority(), BodyFontSubPriority(),     true);
    reg(BtnCollapseWinUiPreview(),    ChevronWinUiPreview(),    BodyWinUiPreview(),        true);

    // Page 1C: macOS Keyboard Input
    reg(BtnCollapseMacCharsTrigger(), ChevronMacCharsTrigger(), GridMacCharsTriggerRow(),  true);
    reg(BtnCollapseMacShortcutList(), ChevronMacShortcutList(), BodyMacShortcutList(),     true);
    reg(BtnCollapseMacSubwordTrigger(), ChevronMacSubwordTrigger(), BodyMacSubwordTrigger(), true);
    reg(BtnCollapseMacVsCode(),       ChevronMacVsCode(),       BodyMacVsCode(),           true);
    reg(BtnCollapseMacJetBrains(),    ChevronMacJetBrains(),    BodyMacJetBrains(),        true);
    reg(BtnCollapseMacSubwordTest(),  ChevronMacSubwordTest(),  BodyMacSubwordTest(),      true);

    // Page 1D: System Design Settings
    reg(BtnCollapseSysShortcut(),     ChevronSysShortcut(),     BodySysShortcut(),         true);
    reg(BtnCollapseSysShield(),       ChevronSysShield(),       BodySysShield(),           true);

    // Page 3: Diagnostics -> Performance
    reg(BtnCollapsePerfSpecs(),       ChevronPerfSpecs(),       GridPerfSpecs(),           true);
    reg(BtnCollapsePerfMem(),         ChevronPerfMem(),         BodyPerfMemChart(),        true);
    reg(BtnCollapsePerfIo(),          ChevronPerfIo(),          BodyPerfIoChart(),         true);
    reg(BtnCollapsePerfCpuGpu(),      ChevronPerfCpuGpu(),      BodyPerfCpuGpuChart(),     true);
    reg(BtnCollapsePerfProcs(),       ChevronPerfProcs(),       BodyPerfProcs(),           true);

    // Page 5: General
    reg(BtnCollapseGenAppearance(),   ChevronGenAppearance(),   GridGenLangTheme(),        true);
    reg(BtnCollapseGenSnake(),        ChevronGenSnake(),        BodyGenSnake(),            true);
    reg(BtnCollapseUpdHero(),         ChevronUpdHero(),         BodyUpdHero(),             true);
    reg(BtnCollapseUpdChannel(),      ChevronUpdChannel(),      GridUpdChannelRow(),       true);
    reg(BtnCollapseGenDevInfo(),      ChevronGenDevInfo(),      BodyGenDevInfo(),          true);
    reg(BtnCollapseGenTerms(),        ChevronGenTerms(),        BodyGenTerms(),            true);
}

void MainWindow::OnCardCollapseClick(IInspectable const& sender, RoutedEventArgs const&) {
    auto btn = sender.try_as<Button>();
    if (!btn) return;
    for (auto& c : m_collapsibleCards) {
        if (c.btn == btn) {
            c.expanded = !c.expanded;
            if (c.body) {
                c.body.Visibility(c.expanded ? Visibility::Visible : Visibility::Collapsed);
            }
            if (c.chevron) {
                c.chevron.Glyph(c.expanded ? L"\xE70E" : L"\xE70D");
            }
            if (c.expanded && c.body == BodyPreviewCard()) {
                RefreshLivePreviewBitmap(true);
            } else if (c.expanded && (c.body == BodyPerfMemChart() || c.body == BodyPerfIoChart() || c.body == BodyPerfCpuGpuChart())) {
                RedrawPerfCharts();
            }
            ScheduleScrollDepthShadowUpdate();
            break;
        }
    }
}

void MainWindow::InitLivePreviewControls() {
    if (m_previewControlsInited) return;
    m_previewControlsInited = true;

    m_previewOpts.text          = GetDefaultLivePreviewText();
    m_previewOpts.fontFamily.clear();
    m_previewOpts.fontSizePt    = 14.0f;
    m_previewOpts.bold          = false;
    m_previewOpts.italic        = false;
    m_previewOpts.underline     = false;
    m_previewOpts.strikethrough = false;

    const bool prevSync = m_syncingUi;
    m_syncingUi = true;

    if (ComboPreviewFont()) {
        m_previewFontChoices.clear();
        m_previewFontChoices.push_back(L""); // index 0 = system default preview font
        auto installed = EnumerateInstalledSystemFonts(false);
        for (const auto& f : installed) {
            if (!f.empty()) m_previewFontChoices.push_back(f);
        }
        ComboPreviewFont().Items().Clear();
        ComboPreviewFont().Items().Append(box_value(W2H(i18n::Tr("gui.preview.font_default"))));
        for (size_t i = 1; i < m_previewFontChoices.size(); ++i) {
            ComboPreviewFont().Items().Append(box_value(W2H(m_previewFontChoices[i])));
        }
        ComboPreviewFont().SelectedIndex(0);
    }

    static constexpr int kPreviewSizePts[] = { 10, 11, 12, 13, 14, 16, 18, 20, 24, 28 };
    if (ComboPreviewSize()) {
        ComboPreviewSize().Items().Clear();
        for (int pt : kPreviewSizePts) {
            ComboPreviewSize().Items().Append(box_value(W2H(std::to_wstring(pt) + L" pt")));
        }
        ComboPreviewSize().SelectedIndex(4); // 14 pt
    }

    if (TogglePreviewBold())      TogglePreviewBold().IsChecked(false);
    if (TogglePreviewItalic())    TogglePreviewItalic().IsChecked(false);
    if (TogglePreviewUnderline()) TogglePreviewUnderline().IsChecked(false);
    if (TogglePreviewStrike())    TogglePreviewStrike().IsChecked(false);
    if (TxtPreviewText())         TxtPreviewText().Text(W2H(m_previewOpts.text));

    m_syncingUi = prevSync;
}

void MainWindow::OnPreviewOptionsChanged(IInspectable const&, SelectionChangedEventArgs const&) {
    if (m_syncingUi) return;
    if (ComboPreviewFont()) {
        const int idx = ComboPreviewFont().SelectedIndex();
        if (idx >= 0 && static_cast<size_t>(idx) < m_previewFontChoices.size()) {
            m_previewOpts.fontFamily = m_previewFontChoices[static_cast<size_t>(idx)];
        }
    }
    static constexpr float kPreviewSizePts[] = { 10.f, 11.f, 12.f, 13.f, 14.f, 16.f, 18.f, 20.f, 24.f, 28.f };
    if (ComboPreviewSize()) {
        const int idx = ComboPreviewSize().SelectedIndex();
        if (idx >= 0 && idx < static_cast<int>(std::size(kPreviewSizePts))) {
            m_previewOpts.fontSizePt = kPreviewSizePts[idx];
        }
    }
    RefreshLivePreviewBitmap(true);
}

void MainWindow::OnPreviewStyleToggled(IInspectable const&, RoutedEventArgs const&) {
    if (m_syncingUi) return;
    if (TogglePreviewBold())      m_previewOpts.bold          = TogglePreviewBold().IsChecked().Value();
    if (TogglePreviewItalic())    m_previewOpts.italic        = TogglePreviewItalic().IsChecked().Value();
    if (TogglePreviewUnderline()) m_previewOpts.underline     = TogglePreviewUnderline().IsChecked().Value();
    if (TogglePreviewStrike())    m_previewOpts.strikethrough = TogglePreviewStrike().IsChecked().Value();
    RefreshLivePreviewBitmap(true);
}

void MainWindow::OnPreviewTextChanged(IInspectable const&, TextChangedEventArgs const&) {
    if (m_syncingUi || !TxtPreviewText()) return;
    m_previewOpts.text = TxtPreviewText().Text().c_str();
    RefreshLivePreviewBitmap(true);
}

void MainWindow::OnPreviewResetTextClick(IInspectable const&, RoutedEventArgs const&) {
    m_previewOpts.text          = GetDefaultLivePreviewText();
    m_previewOpts.fontFamily.clear();
    m_previewOpts.fontSizePt    = 14.0f;
    m_previewOpts.bold          = false;
    m_previewOpts.italic        = false;
    m_previewOpts.underline     = false;
    m_previewOpts.strikethrough = false;

    const bool prevSync = m_syncingUi;
    m_syncingUi = true;
    if (ComboPreviewFont() && ComboPreviewFont().Items().Size() > 0) ComboPreviewFont().SelectedIndex(0);
    if (ComboPreviewSize() && ComboPreviewSize().Items().Size() > 4) ComboPreviewSize().SelectedIndex(4);
    if (TogglePreviewBold())      TogglePreviewBold().IsChecked(false);
    if (TogglePreviewItalic())    TogglePreviewItalic().IsChecked(false);
    if (TogglePreviewUnderline()) TogglePreviewUnderline().IsChecked(false);
    if (TogglePreviewStrike())    TogglePreviewStrike().IsChecked(false);
    if (TxtPreviewText())         TxtPreviewText().Text(W2H(m_previewOpts.text));
    m_syncingUi = prevSync;

    RefreshLivePreviewBitmap(true);
}

void MainWindow::OnNavPaneOpenStateTransition(bool targetOpen, bool isSettled) {
    const double rootW = (RootGrid() && RootGrid().ActualWidth() > 1.0)
        ? RootGrid().ActualWidth() : m_lastRootWinW;
    if (isSettled) {
        m_navPaneTransitionLockUntilTick = 0;
    } else {
        m_navPaneTransitionLockUntilTick = GetTickCount64() + 360ULL;
        m_navPaneLockRootW = rootW;
    }

    UpdateNavPaneFooterAndBadges(targetOpen);
    DisableNavFooterScrollbars();
    UpdateViewportChromeForNavDisplayMode();

    if (auto nav = NavView()) {
        if (rootW > 1.0) {
            double targetContentW = rootW;
            const auto dm = nav.DisplayMode();
            if (dm == NavigationViewDisplayMode::Expanded) {
                targetContentW = std::max(1.0, rootW - (targetOpen ? nav.OpenPaneLength() : nav.CompactPaneLength()));
            } else if (dm == NavigationViewDisplayMode::Compact) {
                targetContentW = std::max(1.0, rootW - nav.CompactPaneLength());
            }
            ApplyResponsiveLayout(targetContentW);
        }
    }

    if (m_currentPage == UiNavPage::Diagnostics) {
        UpdateDiagEmbeddedPaneHeights();
    }

    if (!isSettled) {
        SnapNavSplitViewVisualState(targetOpen);
    }

    try {
        if (auto bdr = NavVersionFooterBorder()) bdr.UpdateLayout();
        if (auto host = PageHostGrid()) host.UpdateLayout();
    } catch (...) {}
}

void MainWindow::UpdateNavPaneFooterAndBadges(std::optional<bool> overrideOpen) {
    bool isOpen = true;
    if (overrideOpen.has_value()) {
        isOpen = *overrideOpen;
    } else if (auto nav = NavView()) {
        isOpen = nav.IsPaneOpen();
    }

    const std::wstring fullVerPill = kAppIsBetaBuild
        ? i18n::TrFmt("gui.banner.version_beta", kAppVersionW)
        : i18n::TrFmt("gui.banner.version", kAppVersionW);
    const std::wstring shortVerPill = std::wstring(L"v") + kAppVersionW;

    const GridLength autoLen{ 1.0, GridUnitType::Auto };
    const GridLength zeroLen{ 0.0, GridUnitType::Pixel };

    if (auto bdr = NavVersionFooterBorder()) {
        if (isOpen) {
            bdr.Margin({ 10, 4, 10, 10 });
            bdr.Padding({ 10, 8, 10, 8 });
            bdr.CornerRadius({ 10, 10, 10, 10 });
        } else {
            // Exact 4px left/right margins inside 48px compact pane -> 40px wide, aligned pixel-for-pixel with NavItemGeneral!
            bdr.Margin({ 4, 2, 4, 8 });
            bdr.Padding({ 2, 6, 2, 6 });
            bdr.CornerRadius({ 8, 8, 8, 8 });
        }
        ToolTipService::SetToolTip(bdr, box_value(W2H(fullVerPill)));
    }
    if (auto st = NavFooterGroupStack()) {
        st.Spacing(isOpen ? 7.0 : 5.0);
    }
    if (auto col = ColNavFooterToggle()) {
        col.Width(isOpen ? autoLen : zeroLen);
    }
    if (auto grid = GridNavFooterStatusRow()) {
        grid.ColumnSpacing(isOpen ? 8.0 : 0.0);
        grid.RowSpacing(isOpen ? 0.0 : 6.0);
    }
    if (auto priv = PanelNavPriv()) {
        priv.HorizontalAlignment(isOpen ? HorizontalAlignment::Left : HorizontalAlignment::Center);
    }
    if (auto lbl = LblNavPrivState()) {
        lbl.Visibility(isOpen ? Visibility::Visible : Visibility::Collapsed);
    }
    if (auto btn = BtnToggleActive()) {
        if (isOpen) {
            Grid::SetRow(btn, 0);
            Grid::SetColumn(btn, 1);
            btn.HorizontalAlignment(HorizontalAlignment::Right);
        } else {
            Grid::SetRow(btn, 1);
            Grid::SetColumn(btn, 0);
            btn.HorizontalAlignment(HorizontalAlignment::Center);
        }
    }
    if (NavToggleVisualRoot() && TitleToggleTrack()) {
        const double tw = isOpen ? 40.0 : 30.0;
        const double th = isOpen ? 22.0 : 17.0;
        NavToggleVisualRoot().Width(tw);
        NavToggleVisualRoot().Height(th);
        TitleToggleTrack().Width(tw);
        TitleToggleTrack().Height(th);
        TitleToggleTrack().RadiusX(th * 0.5);
        TitleToggleTrack().RadiusY(th * 0.5);
        if (TitleToggleThumb()) {
            const double thumbSz = isOpen ? 14.0 : 11.0;
            const double thumbPad = isOpen ? 4.0 : 3.0;
            TitleToggleThumb().Width(thumbSz);
            TitleToggleThumb().Height(thumbSz);
            TitleToggleThumb().Margin({ thumbPad, 0.0, thumbPad, 0.0 });
        }
        if (TitleToggleOnGlyph()) {
            TitleToggleOnGlyph().Width(isOpen ? 10.0 : 8.0);
            TitleToggleOnGlyph().Height(isOpen ? 9.0 : 7.0);
            TitleToggleOnGlyph().Margin({ isOpen ? 6.0 : 4.0, 0.0, 0.0, 0.0 });
        }
        if (TitleToggleOffRing()) {
            const double ringSz = isOpen ? 7.0 : 5.5;
            TitleToggleOffRing().Width(ringSz);
            TitleToggleOffRing().Height(ringSz);
            TitleToggleOffRing().Margin({ 0.0, 0.0, isOpen ? 7.0 : 4.5, 0.0 });
        }
        if (TitleToggleBusyRing()) {
            const double busySz = isOpen ? 13.0 : 11.0;
            TitleToggleBusyRing().Width(busySz);
            TitleToggleBusyRing().Height(busySz);
        }
    }
    if (auto sep = SepNavFooterStatusVer()) {
        sep.Margin(isOpen ? Thickness{ 0, 0, 0, 0 } : Thickness{ 2, 0, 2, 0 });
    }
    if (auto txt = NavVersionFooterText()) {
        txt.Text(W2H(isOpen ? fullVerPill : shortVerPill));
        txt.FontSize(isOpen ? 11.0 : 9.0);
    }

    // Font Substitution nav tab restart-recommended badges: inline amber pill when expanded, Caution InfoBadge when compact
    if (BadgeNavFontSubReboot()) {
        BadgeNavFontSubReboot().Visibility(m_fontSubRebootPending ? Visibility::Visible : Visibility::Collapsed);
    }
    if (NavFontSubRebootBadge()) {
        NavFontSubRebootBadge().Visibility((m_fontSubRebootPending && !isOpen) ? Visibility::Visible : Visibility::Collapsed);
    }

    // General nav tab update-available badges: inline amber pill when expanded, Attention InfoBadge when compact
    if (BadgeNavGeneralUpdate()) {
        const ToneBrushes amberTb = GetToneBrushes(L"Amber", Backend().uiDarkMode);
        BadgeNavGeneralUpdate().Background(amberTb.bg);
        BadgeNavGeneralUpdate().BorderBrush(amberTb.border);
        if (LblNavGeneralUpdate()) {
            LblNavGeneralUpdate().Foreground(amberTb.title);
        }
        BadgeNavGeneralUpdate().Visibility(m_generalUpdateAvail ? Visibility::Visible : Visibility::Collapsed);
    }
    if (NavGeneralUpdateBadge()) {
        NavGeneralUpdateBadge().Value(1);
        NavGeneralUpdateBadge().Visibility((m_generalUpdateAvail && !isOpen) ? Visibility::Visible : Visibility::Collapsed);
    }
}

void MainWindow::UpdateTitleBarResponsiveLayout(double winW) {
    if (winW > 1.0) {
        m_lastRootWinW = winW;
    } else if (m_lastRootWinW > 1.0) {
        winW = m_lastRootWinW;
    } else if (RootGrid()) {
        winW = RootGrid().ActualWidth();
    }
    if (winW <= 1.0) return;

    double rightReserveDip = 0.0;
    if (AppWindowTitleBar::IsCustomizationSupported()) {
        double scale = 1.0;
        if (auto xr = RootGrid().XamlRoot()) {
            if (xr.RasterizationScale() > 0.0) scale = xr.RasterizationScale();
        }
        int32_t insetPx = 0;
        try {
            if (auto appWin = AppWindow()) {
                insetPx = std::max<int32_t>(0, appWin.TitleBar().RightInset());
            }
        } catch (...) {}
        rightReserveDip = std::max(144.0, std::ceil(static_cast<double>(insetPx) / scale) + 6.0);
    }
    if (auto reserveCol = ColTitleBarCaptionReserve()) {
        reserveCol.Width(GridLength{ rightReserveDip, GridUnitType::Pixel });
    }

    // Hard clip AppTitleBarContent to its own bounds so no pixel can EVER bleed over Windows - [] X caption controls.
    if (auto barContent = AppTitleBarContent()) {
        const double cw = barContent.ActualWidth();
        const double ch = barContent.ActualHeight();
        if (cw > 0.0 && ch > 0.0) {
            RectangleGeometry clipGeo;
            clipGeo.Rect(winrt::Windows::Foundation::Rect{ 0.0f, 0.0f, static_cast<float>(cw), static_cast<float>(ch) });
            barContent.Clip(clipGeo);
        }
    }

    // 3 progressive tiers based on usable width strictly left of system caption controls (- [] X):
    //   tier 2 (>= 370dp): icon + full app name + admin shield icon + toggle switch
    //   tier 1 (270..369dp): icon + app name (max 104dp) + admin shield icon + toggle switch
    //   tier 0 (< 270dp): icon + admin shield icon + toggle switch
    const double usableW = std::max(0.0, winW - rightReserveDip);
    const int newTier = (usableW >= 370.0) ? 2 : (usableW >= 270.0 ? 1 : 0);

    if (newTier == m_titleBarTier) {
        ScheduleTitleBarPassthroughUpdate();
        return;
    }
    m_titleBarTier = newTier;

    if (auto barContent = AppTitleBarContent()) {
        const double padL = (newTier == 0) ? 10.0 : 14.0;
        const double padR = AppWindowTitleBar::IsCustomizationSupported() ? 6.0 : 14.0;
        barContent.Padding({ padL, 0.0, padR, 0.0 });
        barContent.ColumnSpacing((newTier >= 2) ? 8.0 : 6.0);
    }
    if (TitleBarAppName()) {
        TitleBarAppName().Visibility((newTier >= 1) ? Visibility::Visible : Visibility::Collapsed);
        TitleBarAppName().MaxWidth((newTier == 1) ? 104.0 : std::numeric_limits<double>::infinity());
    }

    ScheduleTitleBarPassthroughUpdate();
}

void MainWindow::OnTitleBarInteractiveSizeChanged(IInspectable const&, SizeChangedEventArgs const&) {
    if (auto barContent = AppTitleBarContent()) {
        const double cw = barContent.ActualWidth();
        const double ch = barContent.ActualHeight();
        if (cw > 0.0 && ch > 0.0) {
            RectangleGeometry clipGeo;
            clipGeo.Rect(winrt::Windows::Foundation::Rect{ 0.0f, 0.0f, static_cast<float>(cw), static_cast<float>(ch) });
            barContent.Clip(clipGeo);
        }
    }
    UpdateTitleBarPassthroughRegions();
}

void MainWindow::OnRootGridSizeChanged(IInspectable const&, SizeChangedEventArgs const& args) {
    UpdateTitleBarResponsiveLayout(args.NewSize().Width);
}

void MainWindow::OnContentHostSizeChanged(IInspectable const&, SizeChangedEventArgs const& args) {
    if (m_navPaneTransitionLockUntilTick != 0 && GetTickCount64() < m_navPaneTransitionLockUntilTick) {
        const double curRootW = (RootGrid() && RootGrid().ActualWidth() > 1.0) ? RootGrid().ActualWidth() : m_lastRootWinW;
        if (std::fabs(curRootW - m_navPaneLockRootW) < 2.0) {
            // Skip intermediate SplitView pane-animation width so inner layout never bounces!
            return;
        }
        m_navPaneTransitionLockUntilTick = 0;
    }
    ApplyResponsiveLayout(args.NewSize().Width);
}

void MainWindow::ApplyWinUiCardsGridLayout(int cols) {
    if (!m_winUiCardsBuilt || !PanelWinUiComponentList() || !ColWinUiCardRight()) return;
    const GridLength starLen{ 1.0, GridUnitType::Star };
    const GridLength zeroLen{ 0.0, GridUnitType::Pixel };
    if (cols >= 3 && ColWinUiCardThird()) {
        ColWinUiCardRight().Width(starLen);
        ColWinUiCardThird().Width(starLen);
        PanelWinUiComponentList().ColumnSpacing(12);
        // Card 0 (SystemUi) spans all 3 columns cleanly; remaining 6 form 2 balanced rows of 3 (1+2x3 = 7)
        if (m_winUiCards[0].wrapper) {
            Grid::SetRow(m_winUiCards[0].wrapper, 0);
            Grid::SetColumn(m_winUiCards[0].wrapper, 0);
            Grid::SetColumnSpan(m_winUiCards[0].wrapper, 3);
        }
        for (size_t i = 1; i < kWinUiFontComponentCount; ++i) {
            if (!m_winUiCards[i].wrapper) continue;
            const int row = static_cast<int>((i - 1) / 3) + 1;
            const int col = static_cast<int>((i - 1) % 3);
            Grid::SetRow(m_winUiCards[i].wrapper, row);
            Grid::SetColumn(m_winUiCards[i].wrapper, col);
            Grid::SetColumnSpan(m_winUiCards[i].wrapper, 1);
        }
    } else if (cols >= 2) {
        ColWinUiCardRight().Width(starLen);
        if (ColWinUiCardThird()) ColWinUiCardThird().Width(zeroLen);
        PanelWinUiComponentList().ColumnSpacing(12);
        // Card 0 (SystemUi) spans both columns cleanly; remaining 6 form 3 balanced pairs (1+3x2 = 7)
        if (m_winUiCards[0].wrapper) {
            Grid::SetRow(m_winUiCards[0].wrapper, 0);
            Grid::SetColumn(m_winUiCards[0].wrapper, 0);
            Grid::SetColumnSpan(m_winUiCards[0].wrapper, 2);
        }
        for (size_t i = 1; i < kWinUiFontComponentCount; ++i) {
            if (!m_winUiCards[i].wrapper) continue;
            const int row = static_cast<int>((i - 1) / 2) + 1;
            const int col = static_cast<int>((i - 1) % 2);
            Grid::SetRow(m_winUiCards[i].wrapper, row);
            Grid::SetColumn(m_winUiCards[i].wrapper, col);
            Grid::SetColumnSpan(m_winUiCards[i].wrapper, 1);
        }
    } else {
        ColWinUiCardRight().Width(zeroLen);
        if (ColWinUiCardThird()) ColWinUiCardThird().Width(zeroLen);
        PanelWinUiComponentList().ColumnSpacing(0);
        for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
            if (!m_winUiCards[i].wrapper) continue;
            Grid::SetRow(m_winUiCards[i].wrapper, static_cast<int>(i));
            Grid::SetColumn(m_winUiCards[i].wrapper, 0);
            Grid::SetColumnSpan(m_winUiCards[i].wrapper, 1);
        }
    }
}

void MainWindow::ApplyResponsiveLayout(double contentWidth) {
    if (contentWidth <= 1.0) return;

    // 5 fluid adaptive tiers across compact, standard, wide & ultrawide windows:
    //   tier 4 (>= 1360dp): 4-col optical tuning, 3-col rendering & common style, 2-col WinUI/IDE/Updates/General, 32dp padding
    //   tier 3 (1040..1359dp): 3-col rendering & common style, 2-col tuning/WinUI/IDE/Updates/General, 28dp padding
    //   tier 2 (680..1039dp): 2-col options/tuning/toggles/WinUI preview, 1-col WinUI & common cards, 24dp padding
    //   tier 1 (560..679dp): 1-col tuning & WinUI preview, 2-col options/toggles, 18dp padding
    //   tier 0 (< 560dp): 1-col everywhere, stacked headers/buttons & vertical FreeType preview, 14dp padding
    const int tier = (contentWidth >= 1360.0) ? 4
                   : (contentWidth >= 1040.0) ? 3
                   : (contentWidth >= 680.0)  ? 2
                   : (contentWidth >= 560.0)  ? 1 : 0;
    if (tier == m_lastCompactTier) return;
    const int prevTier = m_lastCompactTier;
    m_lastCompactTier = tier;

    const double padX = (tier >= 4) ? 32.0
                      : (tier == 3) ? 28.0
                      : (tier == 2) ? 24.0
                      : (tier == 1) ? 18.0 : 14.0;
    if (RenderingContainer()) RenderingContainer().Padding({ padX, 16, padX, 16 });
    if (BottomActionBar())    BottomActionBar().Padding({ padX, 12, padX, 12 });
    if (FontSubContainer())   FontSubContainer().Padding({ padX, 16, padX, 16 });
    if (FontSubBottomBar())   FontSubBottomBar().Padding({ padX, 12, padX, 12 });
    if (MacInputContainer())  MacInputContainer().Padding({ padX, 16, padX, 16 });
    if (MacInputBottomBar())  MacInputBottomBar().Padding({ padX, 12, padX, 12 });
    if (DiagContainer())      DiagContainer().Padding({ padX, 16, padX, 18 });
    if (GeneralContainer())   GeneralContainer().Padding({ padX, 16, padX, 24 });

    // Live editable FreeType preview: side-by-side Light|Dark (186dp) on normal/wide windows, stacked Top/Bottom (280dp) when compact
    if (PreviewFrame()) {
        PreviewFrame().Height((tier == 0) ? 280.0 : 186.0);
    }

    const GridLength starLen{ 1.0, GridUnitType::Star };
    const GridLength zeroLen{ 0.0, GridUnitType::Pixel };
    const GridLength autoLen{ 1.0, GridUnitType::Auto };

    // Proportional Windows 11 Live Preview: keep authentic ~16:10 monitor layout on >= 680dp,
    // cleanly stacked vertically on narrow (< 680dp) viewports without clipping or stretching.
    if (tier < 2) {
        if (ColWinUiMockIcons() && GridWinUiMockup()) {
            ColWinUiMockIcons().Width(zeroLen);
            GridWinUiMockup().ColumnSpacing(0);
            GridWinUiMockup().MinHeight(0.0);
            GridWinUiMockup().Padding((tier == 0) ? Thickness{ 10, 10, 10, 8 } : Thickness{ 12, 12, 12, 10 });
            Grid::SetRow(MockMainWindow(), 0);        Grid::SetColumn(MockMainWindow(), 1);
            Grid::SetRow(MockDesktopIconsPanel(), 1); Grid::SetColumn(MockDesktopIconsPanel(), 1);
        }
        if (ColWinUiMockInnerLeft() && ColWinUiMockInnerRight()) {
            ColWinUiMockInnerLeft().Width(starLen);
            ColWinUiMockInnerRight().Width(zeroLen);
            GridWinUiMockInner().ColumnSpacing(0);
            Grid::SetRow(MockMenuPopup(), 0);  Grid::SetColumn(MockMenuPopup(), 0);
            Grid::SetRow(MockToolWindow(), 1); Grid::SetColumn(MockToolWindow(), 0);
            Grid::SetRow(MockSysUiPane(), 2);  Grid::SetColumn(MockSysUiPane(), 0);
            Grid::SetRow(MockMessageBox(), 3); Grid::SetColumn(MockMessageBox(), 0);
        }
        if (GridWinUiMockInner()) GridWinUiMockInner().Padding((tier == 0) ? Thickness{ 8, 8, 8, 8 } : Thickness{ 10, 10, 10, 10 });
        if (MockDesktopStage()) MockDesktopStage().Padding((tier == 0) ? Thickness{ 6, 6, 6, 6 } : Thickness{ 10, 8, 10, 8 });
    } else {
        if (ColWinUiMockIcons() && GridWinUiMockup()) {
            ColWinUiMockIcons().Width(GridLength{ 148.0, GridUnitType::Pixel });
            GridWinUiMockup().ColumnSpacing(14);
            GridWinUiMockup().MinHeight(380.0);
            GridWinUiMockup().Padding({ 14, 14, 14, 14 });
            Grid::SetRow(MockDesktopIconsPanel(), 0); Grid::SetColumn(MockDesktopIconsPanel(), 0);
            Grid::SetRow(MockMainWindow(), 0);        Grid::SetColumn(MockMainWindow(), 1);
        }
        if (ColWinUiMockInnerLeft() && ColWinUiMockInnerRight()) {
            ColWinUiMockInnerLeft().Width(GridLength{ 0.92, GridUnitType::Star });
            ColWinUiMockInnerRight().Width(GridLength{ 1.08, GridUnitType::Star });
            GridWinUiMockInner().ColumnSpacing(10);
            Grid::SetRow(MockMenuPopup(), 0);  Grid::SetColumn(MockMenuPopup(), 0);
            Grid::SetRow(MockToolWindow(), 0); Grid::SetColumn(MockToolWindow(), 1);
            Grid::SetRow(MockSysUiPane(), 1);  Grid::SetColumn(MockSysUiPane(), 0);
            Grid::SetRow(MockMessageBox(), 1); Grid::SetColumn(MockMessageBox(), 1);
        }
        if (GridWinUiMockInner()) GridWinUiMockInner().Padding({ 10, 10, 10, 10 });
        if (MockDesktopStage()) MockDesktopStage().Padding({ 14, 12, 14, 12 });
    }

    // 1. Hero status shortcut button, preview header metadata & stacked narrow headers
    if (tier == 0) {
        HeroColRight().Width(zeroLen);
        Grid::SetRow(BtnHeroUpdateShortcut(), 1);
        Grid::SetColumn(BtnHeroUpdateShortcut(), 0);

        PreviewMetaCol().Width(zeroLen);
        Grid::SetRow(LblPreviewMeta(), 1);
        Grid::SetColumn(LblPreviewMeta(), 0);

        if (ColGenDevRight() && PanelGenDevRight()) {
            ColGenDevRight().Width(zeroLen);
            GridGenDevDetails().ColumnSpacing(0);
            Grid::SetRow(PanelGenDevRight(), 1);
            Grid::SetColumn(PanelGenDevRight(), 0);
        }

        ColFontSubRulesHdrRight().Width(zeroLen);
        GridFontSubRulesHdr().ColumnSpacing(0);
        Grid::SetRow(BtnAddFontSubRule(), 1);
        Grid::SetColumn(BtnAddFontSubRule(), 0);

        ColFontSubBottomRight().Width(zeroLen);
        GridFontSubBottomActions().ColumnSpacing(0);
        Grid::SetRow(BtnFontSubSaveApply(), 1);
        Grid::SetColumn(BtnFontSubSaveApply(), 0);

        if (GridFontSubChromeTabs()) GridFontSubChromeTabs().Margin({ 4, 6, 4, 0 });
        if (FontSubConnectedPageFrame()) FontSubConnectedPageFrame().Padding({ 12, 14, 12, 14 });
        for (auto const& inner : { InnerTabRules(), InnerTabWinUi(), InnerTabCommon() }) {
            if (inner) { inner.Padding({ 5, 8, 5, 8 }); inner.ColumnSpacing(4); }
        }
        for (auto const& lbl : { LblFontSubTabRules(), LblFontSubTabWinUi(), LblFontSubTabCommon() }) {
            if (lbl) { lbl.FontSize(11.0); lbl.MaxLines(3); }
        }
        for (auto const& inner : { InnerTabMacChars(), InnerTabMacSubword(), InnerTabMacCompat() }) {
            if (inner) { inner.Padding({ 5, 8, 5, 8 }); inner.ColumnSpacing(4); }
        }
        for (auto const& lbl : { LblMacInputTabChars(), LblMacInputTabSubword(), LblMacInputTabCompat() }) {
            if (lbl) { lbl.FontSize(11.0); lbl.MaxLines(3); }
        }
        for (auto const& inner : { InnerTabDiagLogs(), InnerTabDiagPerf(), InnerTabDiagEbdt(),
                                   InnerTabDiagUnhint(), InnerTabDiagSymbols(), InnerTabDiagOtherCache() }) {
            if (inner) { inner.Padding({ 4, 8, 4, 8 }); inner.ColumnSpacing(3); }
        }
        for (auto const& lbl : { LblDiagTabLogs(), LblDiagTabPerf(), LblDiagTabEbdt(),
                                 LblDiagTabUnhint(), LblDiagTabSymbols(), LblDiagTabOtherCache() }) {
            if (lbl) { lbl.FontSize(10.5); lbl.MaxLines(3); }
        }

        if (ColMacCharsTriggerRight() && FieldMacCharsDeadKeyMode()) {
            ColMacCharsTriggerRight().Width(zeroLen);
            GridMacCharsTriggerRow().ColumnSpacing(0);
            Grid::SetRow(FieldMacCharsDeadKeyMode(), 1);
            Grid::SetColumn(FieldMacCharsDeadKeyMode(), 0);
        }
        if (ColMacGoogleDocsSizeLeft() && ColMacGoogleDocsSizeRight()) {
            ColMacGoogleDocsSizeLeft().Width(starLen);
            ColMacGoogleDocsSizeRight().Width(zeroLen);
            GridMacGoogleDocsSizeRow().ColumnSpacing(0);
            Grid::SetRow(ComboMacGoogleDocsPngSize(), 1);
            Grid::SetColumn(ComboMacGoogleDocsPngSize(), 0);
        }
        if (ColMacShortcutBtns()) {
            ColMacShortcutBtns().Width(zeroLen);
            GridMacShortcutToolbar().ColumnSpacing(0);
            Grid::SetRow(PanelMacShortcutBulkBtns(), 1);
            Grid::SetColumn(PanelMacShortcutBulkBtns(), 0);
        }
        if (ColMacSubwordRight()) {
            ColMacSubwordRight().Width(zeroLen);
            GridMacSubwordOptions().ColumnSpacing(0);
            Grid::SetRow(FieldMacSubwordFallback(), 1);
            Grid::SetColumn(FieldMacSubwordFallback(), 0);
        }
        if (ColMacInputBottomRight()) {
            ColMacInputBottomRight().Width(zeroLen);
            GridMacInputBottomActions().ColumnSpacing(0);
            Grid::SetRow(BtnMacInputSaveApply(), 1);
            Grid::SetColumn(BtnMacInputSaveApply(), 0);
        }
        if (ColDiagDetailHdrRight() && PanelDiagDetailHdrBtns()) {
            ColDiagDetailHdrRight().Width(zeroLen);
            GridDiagDetailHdr().ColumnSpacing(0);
            Grid::SetRow(PanelDiagDetailHdrBtns(), 1);
            Grid::SetColumn(PanelDiagDetailHdrBtns(), 0);
        }
        if (ColMacCompatAddRight() && PanelMacCompatAddBtns()) {
            ColMacCompatAddRight().Width(zeroLen);
            GridMacCompatAddRow().ColumnSpacing(0);
            Grid::SetRow(PanelMacCompatAddBtns(), 1);
            Grid::SetColumn(PanelMacCompatAddBtns(), 0);
        }
        if (ColMacCompatTargetLeft() && ColMacCompatTargetRight() && ComboMacCompatAddTarget()) {
            ColMacCompatTargetLeft().Width(starLen);
            ColMacCompatTargetRight().Width(zeroLen);
            GridMacCompatTargetRow().ColumnSpacing(0);
            Grid::SetRow(ComboMacCompatAddTarget(), 1);
            Grid::SetColumn(ComboMacCompatAddTarget(), 0);
        }
        if (ColMacCompatFilterRight() && LblMacCompatCountSummary()) {
            ColMacCompatFilterRight().Width(zeroLen);
            GridMacCompatFilterRow().ColumnSpacing(0);
            Grid::SetRow(LblMacCompatCountSummary(), 1);
            Grid::SetColumn(LblMacCompatCountSummary(), 0);
        }
        if (GridMacInputChromeTabs()) GridMacInputChromeTabs().Margin({ 4, 6, 4, 0 });
        if (MacInputConnectedPageFrame()) MacInputConnectedPageFrame().Padding({ 12, 14, 12, 14 });
        if (GridRenderingChromeTabs()) GridRenderingChromeTabs().Margin({ 4, 6, 4, 0 });
        if (RenderingConnectedPageFrame()) RenderingConnectedPageFrame().Padding({ 12, 14, 12, 14 });
        if (GridDiagChromeTabs()) GridDiagChromeTabs().Margin({ 4, 6, 4, 0 });
        if (DiagConnectedPageFrame()) DiagConnectedPageFrame().Padding({ 10, 12, 10, 12 });
        if (ColPerfBannerRight() && PanelPerfBannerControls()) {
            ColPerfBannerRight().Width(zeroLen);
            GridPerfBanner().ColumnSpacing(0);
            Grid::SetRow(PanelPerfBannerControls(), 1);
            Grid::SetColumn(PanelPerfBannerControls(), 0);
        }
        if (ColCompatAddRight() && PanelCompatAddBtns()) {
            ColCompatAddRight().Width(zeroLen);
            GridCompatAddRow().ColumnSpacing(0);
            Grid::SetRow(PanelCompatAddBtns(), 1);
            Grid::SetColumn(PanelCompatAddBtns(), 0);
        }
        if (ColCompatFilterRight() && LblCompatCountSummary()) {
            ColCompatFilterRight().Width(zeroLen);
            GridCompatFilterRow().ColumnSpacing(0);
            Grid::SetRow(LblCompatCountSummary(), 1);
            Grid::SetColumn(LblCompatCountSummary(), 0);
        }
    } else {
        HeroColRight().Width(autoLen);
        Grid::SetRow(BtnHeroUpdateShortcut(), 0);
        Grid::SetColumn(BtnHeroUpdateShortcut(), 1);

        PreviewMetaCol().Width(autoLen);
        Grid::SetRow(LblPreviewMeta(), 0);
        Grid::SetColumn(LblPreviewMeta(), 1);

        if (ColGenDevRight() && PanelGenDevRight()) {
            ColGenDevRight().Width(starLen);
            GridGenDevDetails().ColumnSpacing(14);
            Grid::SetRow(PanelGenDevRight(), 0);
            Grid::SetColumn(PanelGenDevRight(), 1);
        }

        ColFontSubRulesHdrRight().Width(autoLen);
        GridFontSubRulesHdr().ColumnSpacing(12);
        Grid::SetRow(BtnAddFontSubRule(), 0);
        Grid::SetColumn(BtnAddFontSubRule(), 1);

        ColFontSubBottomRight().Width(autoLen);
        GridFontSubBottomActions().ColumnSpacing(14);
        Grid::SetRow(BtnFontSubSaveApply(), 0);
        Grid::SetColumn(BtnFontSubSaveApply(), 1);

        if (GridFontSubChromeTabs()) GridFontSubChromeTabs().Margin({ 8, 8, 8, 0 });
        if (FontSubConnectedPageFrame()) FontSubConnectedPageFrame().Padding({ 18, 16, 18, 18 });
        for (auto const& inner : { InnerTabRules(), InnerTabWinUi(), InnerTabCommon() }) {
            if (inner) { inner.Padding({ 10, 9, 10, 9 }); inner.ColumnSpacing(7); }
        }
        for (auto const& lbl : { LblFontSubTabRules(), LblFontSubTabWinUi(), LblFontSubTabCommon() }) {
            if (lbl) { lbl.FontSize(12.5); lbl.MaxLines(2); }
        }
        for (auto const& inner : { InnerTabMacChars(), InnerTabMacSubword(), InnerTabMacCompat() }) {
            if (inner) { inner.Padding({ 10, 9, 10, 9 }); inner.ColumnSpacing(7); }
        }
        for (auto const& lbl : { LblMacInputTabChars(), LblMacInputTabSubword(), LblMacInputTabCompat() }) {
            if (lbl) { lbl.FontSize(12.5); lbl.MaxLines(2); }
        }
        for (auto const& inner : { InnerTabDiagLogs(), InnerTabDiagPerf(), InnerTabDiagEbdt(),
                                   InnerTabDiagUnhint(), InnerTabDiagSymbols(), InnerTabDiagOtherCache() }) {
            if (inner) { inner.Padding({ 6, 9, 6, 9 }); inner.ColumnSpacing(4); }
        }
        for (auto const& lbl : { LblDiagTabLogs(), LblDiagTabPerf(), LblDiagTabEbdt(),
                                 LblDiagTabUnhint(), LblDiagTabSymbols(), LblDiagTabOtherCache() }) {
            if (lbl) { lbl.FontSize(11.5); lbl.MaxLines(2); }
        }

        if (ColMacCharsTriggerRight() && FieldMacCharsDeadKeyMode()) {
            ColMacCharsTriggerRight().Width(starLen);
            GridMacCharsTriggerRow().ColumnSpacing(14);
            Grid::SetRow(FieldMacCharsDeadKeyMode(), 0);
            Grid::SetColumn(FieldMacCharsDeadKeyMode(), 1);
        }
        if (ColMacGoogleDocsSizeLeft() && ColMacGoogleDocsSizeRight()) {
            ColMacGoogleDocsSizeLeft().Width(autoLen);
            ColMacGoogleDocsSizeRight().Width(starLen);
            GridMacGoogleDocsSizeRow().ColumnSpacing(10);
            Grid::SetRow(ComboMacGoogleDocsPngSize(), 0);
            Grid::SetColumn(ComboMacGoogleDocsPngSize(), 1);
        }
        if (ColMacShortcutBtns()) {
            ColMacShortcutBtns().Width(autoLen);
            GridMacShortcutToolbar().ColumnSpacing(8);
            Grid::SetRow(PanelMacShortcutBulkBtns(), 0);
            Grid::SetColumn(PanelMacShortcutBulkBtns(), 1);
        }
        if (ColMacSubwordRight()) {
            ColMacSubwordRight().Width(starLen);
            GridMacSubwordOptions().ColumnSpacing(16);
            Grid::SetRow(FieldMacSubwordFallback(), 0);
            Grid::SetColumn(FieldMacSubwordFallback(), 1);
        }
        if (ColMacInputBottomRight()) {
            ColMacInputBottomRight().Width(autoLen);
            GridMacInputBottomActions().ColumnSpacing(14);
            Grid::SetRow(BtnMacInputSaveApply(), 0);
            Grid::SetColumn(BtnMacInputSaveApply(), 1);
        }
        if (ColDiagDetailHdrRight() && PanelDiagDetailHdrBtns()) {
            ColDiagDetailHdrRight().Width(autoLen);
            GridDiagDetailHdr().ColumnSpacing(8);
            Grid::SetRow(PanelDiagDetailHdrBtns(), 0);
            Grid::SetColumn(PanelDiagDetailHdrBtns(), 1);
        }
        if (ColMacCompatAddRight() && PanelMacCompatAddBtns()) {
            ColMacCompatAddRight().Width(autoLen);
            GridMacCompatAddRow().ColumnSpacing(8);
            Grid::SetRow(PanelMacCompatAddBtns(), 0);
            Grid::SetColumn(PanelMacCompatAddBtns(), 1);
        }
        if (ColMacCompatTargetLeft() && ColMacCompatTargetRight() && ComboMacCompatAddTarget()) {
            ColMacCompatTargetLeft().Width(autoLen);
            ColMacCompatTargetRight().Width(starLen);
            GridMacCompatTargetRow().ColumnSpacing(10);
            Grid::SetRow(ComboMacCompatAddTarget(), 0);
            Grid::SetColumn(ComboMacCompatAddTarget(), 1);
        }
        if (ColMacCompatFilterRight() && LblMacCompatCountSummary()) {
            ColMacCompatFilterRight().Width(autoLen);
            GridMacCompatFilterRow().ColumnSpacing(12);
            Grid::SetRow(LblMacCompatCountSummary(), 0);
            Grid::SetColumn(LblMacCompatCountSummary(), 1);
        }
        if (GridMacInputChromeTabs()) GridMacInputChromeTabs().Margin({ 8, 8, 8, 0 });
        if (MacInputConnectedPageFrame()) MacInputConnectedPageFrame().Padding({ 18, 16, 18, 18 });
        if (GridRenderingChromeTabs()) GridRenderingChromeTabs().Margin({ 8, 8, 8, 0 });
        if (RenderingConnectedPageFrame()) RenderingConnectedPageFrame().Padding({ 18, 16, 18, 18 });
        if (GridDiagChromeTabs()) GridDiagChromeTabs().Margin({ 8, 8, 8, 0 });
        if (DiagConnectedPageFrame()) DiagConnectedPageFrame().Padding({ 16, 14, 16, 14 });
        if (ColPerfBannerRight() && PanelPerfBannerControls()) {
            ColPerfBannerRight().Width(autoLen);
            GridPerfBanner().ColumnSpacing(12);
            Grid::SetRow(PanelPerfBannerControls(), 0);
            Grid::SetColumn(PanelPerfBannerControls(), 1);
        }
        if (ColCompatAddRight() && PanelCompatAddBtns()) {
            ColCompatAddRight().Width(autoLen);
            GridCompatAddRow().ColumnSpacing(8);
            Grid::SetRow(PanelCompatAddBtns(), 0);
            Grid::SetColumn(PanelCompatAddBtns(), 1);
        }
        if (ColCompatFilterRight() && LblCompatCountSummary()) {
            ColCompatFilterRight().Width(autoLen);
            GridCompatFilterRow().ColumnSpacing(12);
            Grid::SetRow(LblCompatCountSummary(), 0);
            Grid::SetColumn(LblCompatCountSummary(), 1);
        }
    }

    // Adaptive 1 / 2 / 3 column grid for BOTH Windows UI System Fonts & Common Style Fonts:
    //   - tier <= 1 (< 680dp): 1 column
    //   - tier 2..3 (680..1359dp): 2 columns
    //   - tier >= 4 (>= 1360dp): 3 columns
    const int fontSubMultiCols = (tier >= 4) ? 3 : ((tier >= 2) ? 2 : 1);
    ApplyFontSubInputRowsResponsiveLayout(tier <= 1 || fontSubMultiCols >= 2, tier <= 1 || fontSubMultiCols >= 2, tier <= 1);
    ApplyWinUiCardsGridLayout(fontSubMultiCols);

    if (ColCommonCol1() && ColCommonCol2() && GridCommonStyleCards()) {
        if (fontSubMultiCols >= 3) {
            ColCommonCol1().Width(starLen);
            ColCommonCol2().Width(starLen);
            GridCommonStyleCards().ColumnSpacing(12);
            Grid::SetRow(WrapCommonSans(),  0); Grid::SetColumn(WrapCommonSans(),  0);
            Grid::SetRow(WrapCommonSerif(), 0); Grid::SetColumn(WrapCommonSerif(), 1);
            Grid::SetRow(WrapCommonMono(),  0); Grid::SetColumn(WrapCommonMono(),  2);
        } else if (fontSubMultiCols == 2) {
            ColCommonCol1().Width(starLen);
            ColCommonCol2().Width(zeroLen);
            GridCommonStyleCards().ColumnSpacing(12);
            Grid::SetRow(WrapCommonSans(),  0); Grid::SetColumn(WrapCommonSans(),  0);
            Grid::SetRow(WrapCommonSerif(), 0); Grid::SetColumn(WrapCommonSerif(), 1);
            Grid::SetRow(WrapCommonMono(),  1); Grid::SetColumn(WrapCommonMono(),  0);
        } else {
            ColCommonCol1().Width(zeroLen);
            ColCommonCol2().Width(zeroLen);
            GridCommonStyleCards().ColumnSpacing(0);
            Grid::SetRow(WrapCommonSans(),  0); Grid::SetColumn(WrapCommonSans(),  0);
            Grid::SetRow(WrapCommonSerif(), 1); Grid::SetColumn(WrapCommonSerif(), 0);
            Grid::SetRow(WrapCommonMono(),  2); Grid::SetColumn(WrapCommonMono(),  0);
        }
    }
    if (ColMacIdeRight() && GridMacIdeCards()) {
        if (tier >= 3) {
            ColMacIdeRight().Width(starLen);
            GridMacIdeCards().ColumnSpacing(14);
            Grid::SetRow(CardMacSubwordVsCode(),    0); Grid::SetColumn(CardMacSubwordVsCode(),    0);
            Grid::SetRow(CardMacSubwordJetBrains(), 0); Grid::SetColumn(CardMacSubwordJetBrains(), 1);
        } else {
            ColMacIdeRight().Width(zeroLen);
            GridMacIdeCards().ColumnSpacing(0);
            Grid::SetRow(CardMacSubwordVsCode(),    0); Grid::SetColumn(CardMacSubwordVsCode(),    0);
            Grid::SetRow(CardMacSubwordJetBrains(), 1); Grid::SetColumn(CardMacSubwordJetBrains(), 0);
        }
    }
    if (ColGenTopRight() && GridGenTopCards()) {
        if (tier >= 3) {
            ColGenTopRight().Width(starLen);
            GridGenTopCards().ColumnSpacing(14);
            Grid::SetRow(PanelGenLeftCol(), 0); Grid::SetColumn(PanelGenLeftCol(), 0);
            Grid::SetRow(PanelGenUpdates(), 0); Grid::SetColumn(PanelGenUpdates(), 1);
        } else {
            ColGenTopRight().Width(zeroLen);
            GridGenTopCards().ColumnSpacing(0);
            Grid::SetRow(PanelGenLeftCol(), 0); Grid::SetColumn(PanelGenLeftCol(), 0);
            Grid::SetRow(PanelGenUpdates(), 1); Grid::SetColumn(PanelGenUpdates(), 0);
        }
    }
    if (ColUpdChannelRight() && GridUpdChannelRow() && ComboUpdateChannel()) {
        // Stack channel ComboBox below description on compact windows OR when PanelGenUpdates sits in 2-col half-width (tier == 3)
        if (tier == 0 || tier == 3) {
            ColUpdChannelRight().Width(zeroLen);
            GridUpdChannelRow().ColumnSpacing(0);
            Grid::SetRow(ComboUpdateChannel(), 1);
            Grid::SetColumn(ComboUpdateChannel(), 0);
            ComboUpdateChannel().MinWidth(0.0);
        } else {
            ColUpdChannelRight().Width(autoLen);
            GridUpdChannelRow().ColumnSpacing(16);
            Grid::SetRow(ComboUpdateChannel(), 0);
            Grid::SetColumn(ComboUpdateChannel(), 1);
            ComboUpdateChannel().MinWidth(220.0);
        }
    }
    if (ColSysCardsRight() && GridSysOverlayCards()) {
        if (tier >= 3) {
            ColSysCardsRight().Width(starLen);
            GridSysOverlayCards().ColumnSpacing(14);
            Grid::SetRow(CardSysShortcut(), 0); Grid::SetColumn(CardSysShortcut(), 0);
            Grid::SetRow(CardSysShield(),   0); Grid::SetColumn(CardSysShield(),   1);
        } else {
            ColSysCardsRight().Width(zeroLen);
            GridSysOverlayCards().ColumnSpacing(0);
            Grid::SetRow(CardSysShortcut(), 0); Grid::SetColumn(CardSysShortcut(), 0);
            Grid::SetRow(CardSysShield(),   1); Grid::SetColumn(CardSysShield(),   0);
        }
    }

    // Diagnostics -> Performance tab responsive specs (1-col < 680dp, 2-col >= 680dp) & charts (2-col >= 1040dp)
    if (ColPerfSpecRight() && GridPerfSpecs()) {
        if (tier >= 2) {
            ColPerfSpecRight().Width(starLen);
            GridPerfSpecs().ColumnSpacing(10);
            Grid::SetRow(TilePerfSpecCpu(),   0); Grid::SetColumn(TilePerfSpecCpu(),   0);
            Grid::SetRow(TilePerfSpecGpu(),   0); Grid::SetColumn(TilePerfSpecGpu(),   1);
            Grid::SetRow(TilePerfSpecRam(),   1); Grid::SetColumn(TilePerfSpecRam(),   0);
            Grid::SetRow(TilePerfSpecOs(),    1); Grid::SetColumn(TilePerfSpecOs(),    1);
            Grid::SetRow(TilePerfSpecDisp(),  2); Grid::SetColumn(TilePerfSpecDisp(),  0);
            Grid::SetRow(TilePerfSpecSaeot(), 2); Grid::SetColumn(TilePerfSpecSaeot(), 1);
        } else {
            ColPerfSpecRight().Width(zeroLen);
            GridPerfSpecs().ColumnSpacing(0);
            Grid::SetRow(TilePerfSpecCpu(),   0); Grid::SetColumn(TilePerfSpecCpu(),   0);
            Grid::SetRow(TilePerfSpecGpu(),   1); Grid::SetColumn(TilePerfSpecGpu(),   0);
            Grid::SetRow(TilePerfSpecRam(),   2); Grid::SetColumn(TilePerfSpecRam(),   0);
            Grid::SetRow(TilePerfSpecOs(),    3); Grid::SetColumn(TilePerfSpecOs(),    0);
            Grid::SetRow(TilePerfSpecDisp(),  4); Grid::SetColumn(TilePerfSpecDisp(),  0);
            Grid::SetRow(TilePerfSpecSaeot(), 5); Grid::SetColumn(TilePerfSpecSaeot(), 0);
        }
    }
    if (ColPerfChartRight() && GridPerfCharts()) {
        if (tier >= 3) {
            ColPerfChartRight().Width(starLen);
            GridPerfCharts().ColumnSpacing(12);
            Grid::SetRow(CardPerfMemChart(),    0); Grid::SetColumn(CardPerfMemChart(),    0); Grid::SetColumnSpan(CardPerfMemChart(),    1);
            Grid::SetRow(CardPerfIoChart(),     0); Grid::SetColumn(CardPerfIoChart(),     1); Grid::SetColumnSpan(CardPerfIoChart(),     1);
            Grid::SetRow(CardPerfCpuGpuChart(), 1); Grid::SetColumn(CardPerfCpuGpuChart(), 0); Grid::SetColumnSpan(CardPerfCpuGpuChart(), 2);
        } else {
            ColPerfChartRight().Width(zeroLen);
            GridPerfCharts().ColumnSpacing(0);
            Grid::SetRow(CardPerfMemChart(),    0); Grid::SetColumn(CardPerfMemChart(),    0); Grid::SetColumnSpan(CardPerfMemChart(),    1);
            Grid::SetRow(CardPerfIoChart(),     1); Grid::SetColumn(CardPerfIoChart(),     0); Grid::SetColumnSpan(CardPerfIoChart(),     1);
            Grid::SetRow(CardPerfCpuGpuChart(), 2); Grid::SetColumn(CardPerfCpuGpuChart(), 0); Grid::SetColumnSpan(CardPerfCpuGpuChart(), 1);
        }
    }
    if (ColSysShortcutRight() && ColSysShieldRight()) {
        if (tier == 0) {
            ColSysShortcutRight().Width(zeroLen);
            GridSysShortcutSizes().ColumnSpacing(0);
            Grid::SetRow(FieldSysShortcut16(), 0); Grid::SetColumn(FieldSysShortcut16(), 0);
            Grid::SetRow(FieldSysShortcut32(), 1); Grid::SetColumn(FieldSysShortcut32(), 0);
            Grid::SetRow(FieldSysShortcut48(), 2); Grid::SetColumn(FieldSysShortcut48(), 0);
            Grid::SetRow(FieldSysShortcut96(), 3); Grid::SetColumn(FieldSysShortcut96(), 0);

            ColSysShieldRight().Width(zeroLen);
            GridSysShieldSizes().ColumnSpacing(0);
            Grid::SetRow(FieldSysShield16(), 0); Grid::SetColumn(FieldSysShield16(), 0);
            Grid::SetRow(FieldSysShield32(), 1); Grid::SetColumn(FieldSysShield32(), 0);
            Grid::SetRow(FieldSysShield48(), 2); Grid::SetColumn(FieldSysShield48(), 0);
            Grid::SetRow(FieldSysShield96(), 3); Grid::SetColumn(FieldSysShield96(), 0);
        } else {
            ColSysShortcutRight().Width(starLen);
            GridSysShortcutSizes().ColumnSpacing(14);
            Grid::SetRow(FieldSysShortcut16(), 0); Grid::SetColumn(FieldSysShortcut16(), 0);
            Grid::SetRow(FieldSysShortcut32(), 0); Grid::SetColumn(FieldSysShortcut32(), 1);
            Grid::SetRow(FieldSysShortcut48(), 1); Grid::SetColumn(FieldSysShortcut48(), 0);
            Grid::SetRow(FieldSysShortcut96(), 1); Grid::SetColumn(FieldSysShortcut96(), 1);

            ColSysShieldRight().Width(starLen);
            GridSysShieldSizes().ColumnSpacing(14);
            Grid::SetRow(FieldSysShield16(), 0); Grid::SetColumn(FieldSysShield16(), 0);
            Grid::SetRow(FieldSysShield32(), 0); Grid::SetColumn(FieldSysShield32(), 1);
            Grid::SetRow(FieldSysShield48(), 1); Grid::SetColumn(FieldSysShield48(), 0);
            Grid::SetRow(FieldSysShield96(), 1); Grid::SetColumn(FieldSysShield96(), 1);
        }
    }

    // 2. Rendering 6 ComboBoxes (1x6 compact -> 2x3 standard -> 3x2 wide)
    if (tier == 0) {
        ColRendRight().Width(zeroLen);
        if (ColRendThird()) ColRendThird().Width(zeroLen);
        GridRenderingOptions().ColumnSpacing(0);
        Grid::SetRow(FieldPreset(), 0);        Grid::SetColumn(FieldPreset(), 0);
        Grid::SetRow(FieldPixelMode(), 1);     Grid::SetColumn(FieldPixelMode(), 0);
        Grid::SetRow(FieldHinting(), 2);       Grid::SetColumn(FieldHinting(), 0);
        Grid::SetRow(FieldSubpixel(), 3);      Grid::SetColumn(FieldSubpixel(), 0);
        Grid::SetRow(FieldLcdFilter(), 4);     Grid::SetColumn(FieldLcdFilter(), 0);
        Grid::SetRow(FieldChromiumBoost(), 5); Grid::SetColumn(FieldChromiumBoost(), 0);
    } else if (tier >= 3 && ColRendThird()) {
        ColRendRight().Width(starLen);
        ColRendThird().Width(starLen);
        GridRenderingOptions().ColumnSpacing(18);
        Grid::SetRow(FieldPreset(), 0);        Grid::SetColumn(FieldPreset(), 0);
        Grid::SetRow(FieldPixelMode(), 0);     Grid::SetColumn(FieldPixelMode(), 1);
        Grid::SetRow(FieldHinting(), 0);       Grid::SetColumn(FieldHinting(), 2);
        Grid::SetRow(FieldSubpixel(), 1);      Grid::SetColumn(FieldSubpixel(), 0);
        Grid::SetRow(FieldLcdFilter(), 1);     Grid::SetColumn(FieldLcdFilter(), 1);
        Grid::SetRow(FieldChromiumBoost(), 1); Grid::SetColumn(FieldChromiumBoost(), 2);
    } else {
        ColRendRight().Width(starLen);
        if (ColRendThird()) ColRendThird().Width(zeroLen);
        GridRenderingOptions().ColumnSpacing(20);
        Grid::SetRow(FieldPreset(), 0);        Grid::SetColumn(FieldPreset(), 0);
        Grid::SetRow(FieldPixelMode(), 0);     Grid::SetColumn(FieldPixelMode(), 1);
        Grid::SetRow(FieldHinting(), 1);       Grid::SetColumn(FieldHinting(), 0);
        Grid::SetRow(FieldSubpixel(), 1);      Grid::SetColumn(FieldSubpixel(), 1);
        Grid::SetRow(FieldLcdFilter(), 2);     Grid::SetColumn(FieldLcdFilter(), 0);
        Grid::SetRow(FieldChromiumBoost(), 2); Grid::SetColumn(FieldChromiumBoost(), 1);
    }

    // 3. Optical Fine-Tuning 4 Cards (1x4 below 680dp -> 2x2 standard/wide -> 4x1 ultrawide >= 1360dp)
    if (tier < 2) {
        ColTuningRight().Width(zeroLen);
        if (ColTuningCol2()) ColTuningCol2().Width(zeroLen);
        if (ColTuningCol3()) ColTuningCol3().Width(zeroLen);
        GridTuningSliders().ColumnSpacing(0);
        Grid::SetRow(CardTuningStem(), 0);         Grid::SetColumn(CardTuningStem(), 0);
        Grid::SetRow(CardTuningGamma(), 1);        Grid::SetColumn(CardTuningGamma(), 0);
        Grid::SetRow(CardTuningContrast(), 2);     Grid::SetColumn(CardTuningContrast(), 0);
        Grid::SetRow(CardTuningDarkContrast(), 3); Grid::SetColumn(CardTuningDarkContrast(), 0);
    } else if (tier >= 4 && ColTuningCol2() && ColTuningCol3()) {
        ColTuningRight().Width(starLen);
        ColTuningCol2().Width(starLen);
        ColTuningCol3().Width(starLen);
        GridTuningSliders().ColumnSpacing(12);
        Grid::SetRow(CardTuningStem(), 0);         Grid::SetColumn(CardTuningStem(), 0);
        Grid::SetRow(CardTuningGamma(), 0);        Grid::SetColumn(CardTuningGamma(), 1);
        Grid::SetRow(CardTuningContrast(), 0);     Grid::SetColumn(CardTuningContrast(), 2);
        Grid::SetRow(CardTuningDarkContrast(), 0); Grid::SetColumn(CardTuningDarkContrast(), 3);
    } else {
        ColTuningRight().Width(starLen);
        if (ColTuningCol2()) ColTuningCol2().Width(zeroLen);
        if (ColTuningCol3()) ColTuningCol3().Width(zeroLen);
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
        Grid::SetRow(PanelAutoGdiScaling(), 4); Grid::SetColumn(PanelAutoGdiScaling(), 0); Grid::SetColumnSpan(PanelAutoGdiScaling(), 1);
        if (PanelApplyToTray()) {
            Grid::SetRow(PanelApplyToTray(), 5); Grid::SetColumn(PanelApplyToTray(), 0); Grid::SetColumnSpan(PanelApplyToTray(), 1);
        }

        if (ColNfdRight() && GridNfdOptions()) {
            ColNfdRight().Width(zeroLen);
            GridNfdOptions().ColumnSpacing(0);
            Grid::SetRow(FieldNfdRenderMode(), 0);    Grid::SetColumn(FieldNfdRenderMode(), 0);
            Grid::SetRow(FieldClipboardNfdMode(), 1); Grid::SetColumn(FieldClipboardNfdMode(), 0);
        }
        if (ColNfdTestRight() && GridNfdTestEditors()) {
            ColNfdTestRight().Width(zeroLen);
            GridNfdTestEditors().ColumnSpacing(0);
            Grid::SetRow(PanelNfdTestNfc(), 0); Grid::SetColumn(PanelNfdTestNfc(), 0);
            Grid::SetRow(PanelNfdTestNfd(), 1); Grid::SetColumn(PanelNfdTestNfd(), 0);
        }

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
        Grid::SetRow(PanelAutoGdiScaling(), 2); Grid::SetColumn(PanelAutoGdiScaling(), 0); Grid::SetColumnSpan(PanelAutoGdiScaling(), 2);
        if (PanelApplyToTray()) {
            Grid::SetRow(PanelApplyToTray(), 3); Grid::SetColumn(PanelApplyToTray(), 0); Grid::SetColumnSpan(PanelApplyToTray(), 2);
        }

        if (ColNfdRight() && GridNfdOptions()) {
            ColNfdRight().Width(starLen);
            GridNfdOptions().ColumnSpacing(20);
            Grid::SetRow(FieldNfdRenderMode(), 0);    Grid::SetColumn(FieldNfdRenderMode(), 0);
            Grid::SetRow(FieldClipboardNfdMode(), 0); Grid::SetColumn(FieldClipboardNfdMode(), 1);
        }
        if (ColNfdTestRight() && GridNfdTestEditors()) {
            ColNfdTestRight().Width(starLen);
            GridNfdTestEditors().ColumnSpacing(14);
            Grid::SetRow(PanelNfdTestNfc(), 0); Grid::SetColumn(PanelNfdTestNfc(), 0);
            Grid::SetRow(PanelNfdTestNfd(), 0); Grid::SetColumn(PanelNfdTestNfd(), 1);
        }

        ColGenRight().Width(starLen);
        GridGenLangTheme().ColumnSpacing(20);
        Grid::SetRow(FieldLang(), 0);  Grid::SetColumn(FieldLang(), 0);
        Grid::SetRow(FieldTheme(), 0); Grid::SetColumn(FieldTheme(), 1);
    }

    if (m_currentPage == UiNavPage::FontSubstitution) {
        // Only rebuild custom rule cards when stacked mode (tier < 2 vs tier >= 2) actually changes;
        // avoids clearing & re-realizing ListFontSubRules unnecessarily on 2<->3<->4 pane toggles!
        if (prevTier < 0 || (prevTier < 2) != (tier < 2)) {
            RebuildFontSubRuleList();
        }
        RefreshFontSubPriorityAndPreviews();
    }
}

void MainWindow::ShowAndNavigate(UiNavPage page) {
    // Re-lock & collapse Fine-Tuning whenever the Settings window is freshly opened/re-shown!
    if (!AppWindow().IsVisible() && !GetLaunchConfig().demoUnlockTuning) {
        SetOpticalTuningEditUnlocked(false);
        if (BodyTuning()) {
            BodyTuning().Visibility(Visibility::Collapsed);
            if (ChevronTuning()) ChevronTuning().Glyph(L"\xE70D");
            for (auto& c : m_collapsibleCards) {
                if (c.body == BodyTuning()) { c.expanded = false; break; }
            }
        }
    }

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

    // Always kick off a non-blocking background update check whenever Settings opens;
    // when a newer release exists, the General nav tab highlights automatically!
    // Avoid firing a duplicate concurrent GitHub API call when opening straight onto
    // an uncached General page (SelectPage(General) will run StartUpdateCheck immediately).
    bool hasChannelCache = false;
    {
        std::lock_guard<std::mutex> lock(Backend().updateMutex);
        hasChannelCache = Backend().hasCachedUpdate &&
                          Backend().cachedUpdate.channel == Backend().generalSettings.updateChannel;
    }
    const bool openingGeneralUncached =
        ((page == UiNavPage::General || page == UiNavPage::Updates) &&
         m_updPhase == UpdateDialogPhase::Idle && !hasChannelCache);
    if (!GetLaunchConfig().standalonePreview && !openingGeneralUncached) {
        TriggerAsyncUpdateCheck(/*notifyBalloon=*/false, chChanged);
    }

    if (page == UiNavPage::Diagnostics) {
        m_diagActiveTab = 0;
    } else if (page == UiNavPage::EbdtMirrors) {
        m_diagActiveTab = 2;
        page = UiNavPage::Diagnostics;
    } else if (page == UiNavPage::Updates) {
        page = UiNavPage::General;
    }
    SelectPage(page);
    RefreshFromBackend();

    auto appWin = AppWindow();
    const bool wasHidden = !appWin.IsVisible();
    if (wasHidden) {
        EnsureWindowVisibleOnCurrentDisplays();
    }
    if (auto presenter = appWin.Presenter().try_as<OverlappedPresenter>()) {
        if (presenter.State() == OverlappedPresenterState::Minimized) {
            presenter.Restore();
        }
    }
    appWin.Show();
    if (m_pendingMaximizeOnShow) {
        m_restoringWindowPlacement = true;
        try {
            if (auto presenter = appWin.Presenter().try_as<OverlappedPresenter>()) {
                presenter.Maximize();
            }
        } catch (...) {}
        m_pendingMaximizeOnShow = false;
        m_restoringWindowPlacement = false;
    }
    if (!m_navPaneStateRestored) {
        ApplyRestoredNavPaneState();
        if (m_dispatcher) {
            m_dispatcher.TryEnqueue(DispatcherQueuePriority::Low, [this]() {
                if (!m_navPaneStateRestored) {
                    ApplyRestoredNavPaneState();
                    m_navPaneStateRestored = true;
                }
            });
        }
    }
    Activate();
    ApplyTheme(Backend().uiDarkMode);
    if (m_hwnd && IsWindow(m_hwnd)) {
        SetForegroundWindow(m_hwnd);
    }
}

void MainWindow::RegisterManagedComboBox(ComboBox const& cb) {
    if (!cb) return;
    m_managedComboBoxes.push_back(cb);
    try {
        if (cb.MaxDropDownHeight() > 300.0 || std::isnan(cb.MaxDropDownHeight())) {
            cb.MaxDropDownHeight(300.0);
        }
        cb.Loaded([cb](IInspectable const&, RoutedEventArgs const&) {
            ConstrainElementPopupsToRootBounds(cb);
        });
        cb.DropDownOpened([cb](IInspectable const&, IInspectable const&) {
            ConstrainElementPopupsToRootBounds(cb);
        });
    } catch (...) {}
}

void MainWindow::DismissAllOpenDropdowns() {
    try {
        for (auto const& cb : m_managedComboBoxes) {
            if (cb && cb.IsDropDownOpen()) {
                cb.IsDropDownOpen(false);
            }
        }
    } catch (...) {}
    CloseAllFontSubSuggestionLists();
}

void MainWindow::InstallDropdownDismissGuards() {
    // 1. Register every static XAML ComboBox so its popup stays strictly inside Settings window
    //    bounds (ShouldConstrainToRootBounds) and auto-closes whenever the user scrolls or moves/resizes.
    RegisterManagedComboBox(ComboPreviewFont());
    RegisterManagedComboBox(ComboPreviewSize());
    RegisterManagedComboBox(ComboPreset());
    RegisterManagedComboBox(ComboPixelMode());
    RegisterManagedComboBox(ComboHinting());
    RegisterManagedComboBox(ComboSubpixel());
    RegisterManagedComboBox(ComboLcdFilter());
    RegisterManagedComboBox(ComboChromiumBoost());
    RegisterManagedComboBox(ComboNfdRenderMode());
    RegisterManagedComboBox(ComboClipboardNfdMode());
    RegisterManagedComboBox(ComboMacCharsTrigger());
    RegisterManagedComboBox(ComboMacCharsDeadKeyMode());
    RegisterManagedComboBox(ComboMacGoogleDocsPngSize());
    RegisterManagedComboBox(ComboMacSubwordTrigger());
    RegisterManagedComboBox(ComboMacSubwordFallback());
    RegisterManagedComboBox(ComboMacSubwordVsCode());
    RegisterManagedComboBox(ComboMacSubwordJetBrains());
    RegisterManagedComboBox(ComboMacCompatAddTarget());
    RegisterManagedComboBox(ComboSysShortcut16());
    RegisterManagedComboBox(ComboSysShortcut32());
    RegisterManagedComboBox(ComboSysShortcut48());
    RegisterManagedComboBox(ComboSysShortcut96());
    RegisterManagedComboBox(ComboSysShield16());
    RegisterManagedComboBox(ComboSysShield32());
    RegisterManagedComboBox(ComboSysShield48());
    RegisterManagedComboBox(ComboSysShield96());
    RegisterManagedComboBox(ComboUpdateChannel());
    RegisterManagedComboBox(ComboLang());
    RegisterManagedComboBox(ComboTheme());

    // Constrain persistent AutoSuggestBox suggestion popups to Settings window bounds as well.
    for (auto const& asb : { AsbCommonSans(), AsbCommonSerif(), AsbCommonMono() }) {
        if (asb) {
            asb.Loaded([asb](IInspectable const&, RoutedEventArgs const&) {
                ConstrainElementPopupsToRootBounds(asb);
            });
        }
    }

    // 2. Dismiss open ComboBoxes & AutoSuggestBoxes immediately whenever any page ScrollViewer scrolls
    //    (mouse wheel outside the popup, scrollbar drag, touch/touchpad, or PageUp/PageDown).
    //    Note: scrolling *inside* an open dropdown popup occurs in PopupRoot, outside the page ScrollViewer's
    //    visual tree, so wheel scrolling long dropdown lists continues to work seamlessly!
    auto guardScrollViewer = [this](ScrollViewer const& sv) {
        if (!sv) return;
        sv.ViewChanging([this](IInspectable const&, ScrollViewerViewChangingEventArgs const&) {
            DismissAllOpenDropdowns();
        });
        sv.ViewChanged([this](IInspectable const&, ScrollViewerViewChangedEventArgs const&) {
            DismissAllOpenDropdowns();
        });
        sv.AddHandler(
            UIElement::PointerWheelChangedEvent(),
            box_value(PointerEventHandler([this](IInspectable const&, PointerRoutedEventArgs const&) {
                DismissAllOpenDropdowns();
            })),
            /*handledEventsToo=*/true);
    };
    guardScrollViewer(ScrollRendering());
    guardScrollViewer(ScrollFontSub());
    guardScrollViewer(ScrollMacInput());
    guardScrollViewer(ScrollSystem());
    guardScrollViewer(PageDiag());
    guardScrollViewer(PageGeneral());

    // 3. Dismiss open dropdowns whenever the Settings window moves, resizes, or loses activation
    //    so no popup can ever remain stranded outside the window frame, and persist window geometry.
    AppWindow().Changed([this](winrt::Microsoft::UI::Windowing::AppWindow const&, AppWindowChangedEventArgs const& args) {
        if (args.DidPositionChange() || args.DidSizeChange()) {
            DismissAllOpenDropdowns();
        }
        if (!m_restoringWindowPlacement && AppWindow().IsVisible() &&
            (args.DidPositionChange() || args.DidSizeChange() || args.DidPresenterChange())) {
            RecordCurrentNormalWindowBounds();
            ScheduleSaveWindowState();
        }
    });
    this->Activated([this](IInspectable const&, WindowActivatedEventArgs const& args) {
        const bool isActive = (args.WindowActivationState() != WindowActivationState::Deactivated);
        m_windowActive = isActive;
        if (!isActive) {
            DismissAllOpenDropdowns();
            if (m_snakeSessionActive && m_snakeEngine.state() == SnakeGameState::Playing) {
                m_snakeEngine.Pause();
                UpdateSnakeHudAndOverlayUi();
            }
        }
        UpdateWindowBorderColor(m_lastViewportBorder);
    });
}

void MainWindow::SelectPage(UiNavPage page) {
    DismissAllOpenDropdowns();
    // Normalize legacy standalone routes into their consolidated host pages
    if (page == UiNavPage::EbdtMirrors) {
        m_diagActiveTab = 2;
        page = UiNavPage::Diagnostics;
    } else if (page == UiNavPage::Updates) {
        page = UiNavPage::General;
    }
    m_currentPage = page;
    m_syncingUi = true;
    switch (page) {
        case UiNavPage::Rendering:        NavView().SelectedItem(NavItemRendering()); break;
        case UiNavPage::FontSubstitution: NavView().SelectedItem(NavItemFontSub());   break;
        case UiNavPage::MacInput:         NavView().SelectedItem(NavItemMacInput());  break;
        case UiNavPage::SystemSettings:   NavView().SelectedItem(NavItemSystem());    break;
        case UiNavPage::Diagnostics:      NavView().SelectedItem(NavItemDiag());      break;
        case UiNavPage::General:          NavView().SelectedItem(NavItemGeneral());   break;
        case UiNavPage::Snake:            NavView().SelectedItem(NavItemSnake());     break;
        default:                          NavView().SelectedItem(NavItemRendering()); break;
    }
    m_syncingUi = false;

    if (page != UiNavPage::FontSubstitution) {
        CancelOrFlushActiveInlineEditor(false);
        CloseAllFontSubSuggestionLists();
        RevertUncommittedPersistentFontBoxes();
    }

    if (page != UiNavPage::Diagnostics) {
        StopPerfMonitorTimer();
    }

    if (page != UiNavPage::Snake && m_snakeSessionActive &&
        m_snakeEngine.state() == SnakeGameState::Playing) {
        m_snakeEngine.Pause();
        UpdateSnakeHudAndOverlayUi();
    }

    PageRendering().Visibility(page == UiNavPage::Rendering        ? Visibility::Visible : Visibility::Collapsed);
    PageFontSub().Visibility  (page == UiNavPage::FontSubstitution ? Visibility::Visible : Visibility::Collapsed);
    PageMacInput().Visibility (page == UiNavPage::MacInput         ? Visibility::Visible : Visibility::Collapsed);
    PageSystem().Visibility   (page == UiNavPage::SystemSettings   ? Visibility::Visible : Visibility::Collapsed);
    PageDiag().Visibility     (page == UiNavPage::Diagnostics      ? Visibility::Visible : Visibility::Collapsed);
    PageGeneral().Visibility  (page == UiNavPage::General          ? Visibility::Visible : Visibility::Collapsed);
    if (PageSnake()) {
        PageSnake().Visibility(page == UiNavPage::Snake            ? Visibility::Visible : Visibility::Collapsed);
    }

    if (page == UiNavPage::Rendering) {
        ToneBrushes infoTb = GetToneBrushes(L"Blue", Backend().uiDarkMode);
        if (RenderingRestartNotice() && LblRenderingRestartNotice()) {
            RenderingRestartNotice().Background(infoTb.bg);
            RenderingRestartNotice().BorderBrush(infoTb.border);
            LblRenderingRestartNotice().Foreground(infoTb.title);
            if (IconRenderingRestartNotice()) IconRenderingRestartNotice().Foreground(infoTb.title);
        }
        UpdateRenderingTabChrome();
        if (m_renderingActiveTab == 0) {
            UpdateOpticalTuningLockUi();
            RefreshLivePreviewBitmap(false);
            RefreshAppAaStatusList(false);
        } else {
            ReloadUserExclusionsFromDisk(false);
            SyncCompatExclusionsFromBackend(false);
            EnsureCompatBuiltInListBuilt(false);
            ApplyCompatSearchFilter();
        }
    } else if (page == UiNavPage::FontSubstitution) {
        ToneBrushes infoTb = GetToneBrushes(L"Blue", Backend().uiDarkMode);
        {
            ToneBrushes warnTb = GetToneBrushes(L"Amber", Backend().uiDarkMode);
            if (BorderWinUiCsdNotice()) {
                BorderWinUiCsdNotice().Background(warnTb.bg);
                BorderWinUiCsdNotice().BorderBrush(warnTb.border);
                if (IconWinUiCsdNotice())     IconWinUiCsdNotice().Foreground(warnTb.title);
                if (LblWinUiCsdNoticeTitle()) LblWinUiCsdNoticeTitle().Foreground(warnTb.title);
                if (LblWinUiCsdNoticeBody())  LblWinUiCsdNoticeBody().Foreground(warnTb.title);
            }
        }
        if (SysIconsFootnoteBanner() && LblSysIconsFootnote()) {
            SysIconsFootnoteBanner().Background(infoTb.bg);
            SysIconsFootnoteBanner().BorderBrush(infoTb.border);
            LblSysIconsFootnote().Foreground(infoTb.title);
            if (IconSysIconsFootnote()) IconSysIconsFootnote().Foreground(infoTb.title);
        }
        UpdateFontSubTabChrome();
        UpdateFontSubRebootBanner();
        if (!GetLaunchConfig().demoShowcase) {
            ReloadFontSubstitutionFromDisk(false);
        }
        SyncFontSubFromBackend(GetLaunchConfig().demoShowcase);
        RefreshFontSubPriorityAndPreviews();
        RebuildFontSubRuleList();
        UpdateFontSubSaveStatusLine();
    } else if (page == UiNavPage::MacInput) {
        if (!GetLaunchConfig().demoShowcase) {
            ReloadMacInputFromDisk(false);
        }
        EnsureMacShortcutTilesBuilt();
        SyncMacInputFromBackend(GetLaunchConfig().demoShowcase);
        if (PanelMacInputCharsTab())   PanelMacInputCharsTab().Visibility  (m_macInputActiveTab == 0 ? Visibility::Visible : Visibility::Collapsed);
        if (PanelMacInputSubwordTab()) PanelMacInputSubwordTab().Visibility(m_macInputActiveTab == 1 ? Visibility::Visible : Visibility::Collapsed);
        if (PanelMacInputCompatTab())  PanelMacInputCompatTab().Visibility (m_macInputActiveTab == 2 ? Visibility::Visible : Visibility::Collapsed);
        if (MacInputBottomBar())       MacInputBottomBar().Visibility      (m_macInputActiveTab != 2 ? Visibility::Visible : Visibility::Collapsed);
        if (LblMacInputKeyLegend())    LblMacInputKeyLegend().Visibility   (m_macInputActiveTab == 0 ? Visibility::Visible : Visibility::Collapsed);
        UpdateMacInputTabChrome();
        RefreshMacIdeBridgeStatusPanels();
        RefreshMacInputShortcutTilesUi();
        UpdateMacCompatSummaryAndBadge();
        if (m_macInputActiveTab == 2) {
            RebuildMacCompatUserLists();
            EnsureMacCompatBuiltInListBuilt(false);
            ApplyMacCompatSearchFilter();
        }
        UpdateMacInputSaveStatusLine();
    } else if (page == UiNavPage::SystemSettings) {
        ToneBrushes infoTb = GetToneBrushes(L"Blue", Backend().uiDarkMode);
        if (SysIconsFootnoteBanner() && LblSysIconsFootnote()) {
            SysIconsFootnoteBanner().Background(infoTb.bg);
            SysIconsFootnoteBanner().BorderBrush(infoTb.border);
            LblSysIconsFootnote().Foreground(infoTb.title);
            if (IconSysIconsFootnote()) IconSysIconsFootnote().Foreground(infoTb.title);
        }
        ReloadSystemIconsFromDisk(false);
        SyncSystemIconsFromBackend(false);
        RefreshSystemIconPreviews();
        UpdateSystemIconsStatusLine();
    } else if (page == UiNavPage::Diagnostics) {
        if (m_diagActiveTab == 0) {
            AcknowledgeDiagAlert();
        }
        RefreshDiagFailureStatus(false);
        UpdateDiagTabChrome();
        if (PanelDiagLogsTab())  PanelDiagLogsTab().Visibility (m_diagActiveTab == 0 ? Visibility::Visible : Visibility::Collapsed);
        if (PanelDiagPerfTab())  PanelDiagPerfTab().Visibility (m_diagActiveTab == 1 ? Visibility::Visible : Visibility::Collapsed);
        if (PanelDiagEbdtTab())  PanelDiagEbdtTab().Visibility (m_diagActiveTab == 2 ? Visibility::Visible : Visibility::Collapsed);
        if (PanelDiagCacheTab()) PanelDiagCacheTab().Visibility(m_diagActiveTab >= 3 ? Visibility::Visible : Visibility::Collapsed);
        UpdateDiagEmbeddedPaneHeights();
        PopulateDiagList();
        if (m_diagActiveTab == 0) {
            StopPerfMonitorTimer();
            ApplyDiagSplitLayout();
        } else if (m_diagActiveTab == 1) {
            StartPerfMonitorIfVisible();
        } else if (m_diagActiveTab == 2) {
            StopPerfMonitorTimer();
            if (!Backend().ebdtSummaryLoaded) {
                RefreshEbdtMirrorStatus(true, false);
            }
            PopulateEbdtList();
        } else {
            StopPerfMonitorTimer();
            const SaeotCacheKind kind = (m_diagActiveTab == 3) ? SaeotCacheKind::UnhintMirror
                                      : (m_diagActiveTab == 4) ? SaeotCacheKind::SymbolFonts
                                                               : SaeotCacheKind::IconsAndOther;
            PopulateGenericCacheTab(kind);
        }
    } else if (page == UiNavPage::General) {
        ReloadAndRenderSnakeHighScores();
        RefreshTermsAndAbout();
        SyncCachedUpdateFromBackend();
        bool bgInFlight = false;
        {
            std::lock_guard<std::mutex> lock(Backend().updateMutex);
            bgInFlight = Backend().updateCheckInFlight;
        }
        if (m_updPhase == UpdateDialogPhase::Idle && !bgInFlight && !GetLaunchConfig().standalonePreview) {
            StartUpdateCheck(/*isInitial=*/true);
        } else {
            SyncUpdatePageUi();
        }
    } else if (page == UiNavPage::Snake) {
        UpdateSnakeHudAndOverlayUi();
        RenderSnakeFrameToCanvas();
        if (m_snakeSessionActive && m_snakeTimer && !m_snakeTimer.IsEnabled()) {
            m_snakeStepAccumMs   = 0;
            m_snakeLastFrameTick = GetTickCount64();
            m_snakeTimer.Start();
        }
    }
    ScheduleScrollDepthShadowUpdate();
}

void MainWindow::OnNavSelectionChanged(NavigationView const&, NavigationViewSelectionChangedEventArgs const& args) {
    if (m_syncingUi) return;
    auto item = args.SelectedItem().try_as<NavigationViewItem>();
    if (!item) return;
    auto tag = unbox_value_or<hstring>(item.Tag(), L"");
    if (tag == L"rendering")      SelectPage(UiNavPage::Rendering);
    else if (tag == L"fontsub")   SelectPage(UiNavPage::FontSubstitution);
    else if (tag == L"macinput")  SelectPage(UiNavPage::MacInput);
    else if (tag == L"system")    SelectPage(UiNavPage::SystemSettings);
    else if (tag == L"diag")      SelectPage(UiNavPage::Diagnostics);
    else if (tag == L"general")   SelectPage(UiNavPage::General);
    else if (tag == L"snake")     SelectPage(UiNavPage::Snake);
}

void MainWindow::ApplyTheme(bool isDark) {
    auto themeKey = Backend().generalSettings.uiTheme;
    ElementTheme elemTheme = ElementTheme::Default;
    if (_wcsicmp(themeKey.c_str(), L"light") == 0) {
        elemTheme = ElementTheme::Light;
        isDark = false;
    } else if (_wcsicmp(themeKey.c_str(), L"dark") == 0) {
        elemTheme = ElementTheme::Dark;
        isDark = true;
    }

    RootGrid().RequestedTheme(elemTheme);
    ApplyTitlebarDarkMode(m_hwnd, isDark);
    ApplySystemThemeShellSurfaces(isDark);

    if (AppWindowTitleBar::IsCustomizationSupported()) {
        auto tb = AppWindow().TitleBar();
        tb.ButtonBackgroundColor(winrt::Microsoft::UI::Colors::Transparent());
        tb.ButtonInactiveBackgroundColor(winrt::Microsoft::UI::Colors::Transparent());
        if (isDark) {
            tb.ButtonForegroundColor(Color{ 255, 240, 242, 245 });
            tb.ButtonHoverForegroundColor(winrt::Microsoft::UI::Colors::White());
            tb.ButtonPressedForegroundColor(winrt::Microsoft::UI::Colors::White());
            tb.ButtonHoverBackgroundColor(Color{ 30, 255, 255, 255 });
            tb.ButtonPressedBackgroundColor(Color{ 50, 255, 255, 255 });
            tb.ButtonInactiveForegroundColor(Color{ 255, 148, 163, 184 });
        } else {
            tb.ButtonForegroundColor(Color{ 255, 24, 24, 27 });
            tb.ButtonHoverForegroundColor(winrt::Microsoft::UI::Colors::Black());
            tb.ButtonPressedForegroundColor(winrt::Microsoft::UI::Colors::Black());
            tb.ButtonHoverBackgroundColor(Color{ 18, 0, 0, 0 });
            tb.ButtonPressedBackgroundColor(Color{ 32, 0, 0, 0 });
            tb.ButtonInactiveForegroundColor(Color{ 255, 100, 116, 139 });
        }
    }

    RefreshHeroAndBadges();
    RefreshTitleBarToggleSwitch();
    UpdateFontSubRebootBanner();
    {
        ToneBrushes infoTb = GetToneBrushes(L"Blue", isDark);
        if (RenderingRestartNotice() && LblRenderingRestartNotice()) {
            RenderingRestartNotice().Background(infoTb.bg);
            RenderingRestartNotice().BorderBrush(infoTb.border);
            LblRenderingRestartNotice().Foreground(infoTb.title);
            if (IconRenderingRestartNotice()) IconRenderingRestartNotice().Foreground(infoTb.title);
        }
        if (SysIconsFootnoteBanner() && LblSysIconsFootnote()) {
            SysIconsFootnoteBanner().Background(infoTb.bg);
            SysIconsFootnoteBanner().BorderBrush(infoTb.border);
            LblSysIconsFootnote().Foreground(infoTb.title);
            if (IconSysIconsFootnote()) IconSysIconsFootnote().Foreground(infoTb.title);
        }
        ToneBrushes amberTb = GetToneBrushes(L"Amber", isDark);
        if (BorderWinUiCsdNotice()) {
            BorderWinUiCsdNotice().Background(amberTb.bg);
            BorderWinUiCsdNotice().BorderBrush(amberTb.border);
            if (IconWinUiCsdNotice())     IconWinUiCsdNotice().Foreground(amberTb.title);
            if (LblWinUiCsdNoticeTitle()) LblWinUiCsdNoticeTitle().Foreground(amberTb.title);
            if (LblWinUiCsdNoticeBody())  LblWinUiCsdNoticeBody().Foreground(amberTb.title);
        }
        if (BadgeMacGoogleDocsExp() && LblMacGoogleDocsExpBadge()) {
            BadgeMacGoogleDocsExp().Background(amberTb.bg);
            BadgeMacGoogleDocsExp().BorderBrush(amberTb.border);
            LblMacGoogleDocsExpBadge().Foreground(amberTb.title);
            if (DotMacGoogleDocsExp()) DotMacGoogleDocsExp().Fill(amberTb.dot);
        }
    }
    UpdateOpticalTuningLockUi();
    UpdateNfdTestMetaUi();
    if (m_currentPage == UiNavPage::Rendering && m_renderingActiveTab == 0) {
        RefreshAppAaStatusList(false);
    }
    UpdateRenderingTabChrome();
    UpdateDiagTabChrome();
    UpdateDiagSplitterVisual();
    if (m_currentPage == UiNavPage::Diagnostics && m_diagActiveTab == 1) {
        UpdatePerfControlUi();
        RedrawPerfCharts();
        RebuildPerfProcessListUi();
    }
    if (m_currentPage == UiNavPage::Rendering && m_renderingActiveTab == 1) {
        RebuildCompatUserList();
        EnsureCompatBuiltInListBuilt(true);
        ApplyCompatSearchFilter();
    } else if (m_compatBuiltInBuilt) {
        m_compatBuiltInBuilt = false;
    }
    if (m_currentPage == UiNavPage::FontSubstitution) {
        UpdateFontSubTabChrome();
        UpdateFontSubRebootBanner();
        RefreshFontSubPriorityAndPreviews();
        RebuildFontSubRuleList();
    }
    if (m_currentPage == UiNavPage::MacInput) {
        UpdateMacInputTabChrome();
        RefreshMacIdeBridgeStatusPanels();
        RefreshMacInputShortcutTilesUi();
        if (m_macInputActiveTab == 2) {
            RebuildMacCompatUserLists();
            EnsureMacCompatBuiltInListBuilt(true);
            ApplyMacCompatSearchFilter();
        } else {
            m_macCompatBuiltInBuilt = false;
        }
    } else if (m_macCompatBuiltInBuilt) {
        m_macCompatBuiltInBuilt = false;
    }
    if (m_currentPage == UiNavPage::SystemSettings) {
        RefreshSystemIconPreviews();
    }
    if (m_currentPage == UiNavPage::Diagnostics) {
        UpdateDiagTabChrome();
        PopulateDiagList();
        if (m_diagActiveTab == 0) {
            ApplyDiagSplitLayout();
        } else if (m_diagActiveTab == 1) {
            if (m_perfSpecsLoaded) ApplyPerfSpecsToUi();
            if (m_perfHasSnapshot) ApplyPerfSnapshotToUi();
        } else if (m_diagActiveTab == 2) {
            PopulateEbdtList();
        } else {
            PopulateGenericCacheTab(m_genericCacheKind);
        }
    }
    if (m_currentPage == UiNavPage::General) {
        RenderSnakeHighScoresListUi();
        RefreshTermsAndAbout();
        SyncUpdatePageUi();
    }
    if (m_currentPage == UiNavPage::Snake || m_snakeSessionActive) {
        UpdateSnakeHudAndOverlayUi();
        RenderSnakeFrameToCanvas();
    }
    UpdateNavPaneFooterAndBadges();
}

void MainWindow::ApplySystemThemeShellSurfaces(bool isDark) {
    const Color accent = QueryWindowsSystemAccentColor();
    // Refresh cached OKLCH harmonized complementary palettes for both Dark & Light modes
    const auto& activePal = GetCurrentThemePalette(isDark, /*forceRefresh=*/true);
    const auto& darkPal   = GetCurrentThemePalette(true);
    const auto& lightPal  = GetCurrentThemePalette(false);

    // Live-update App.xaml ThemeDictionary brushes so every {ThemeResource Saeot*} element
    // stays harmonized with the Windows System Accent Color and its calm complementary status tones.
    try {
        auto themeDicts = Application::Current().Resources().ThemeDictionaries();
        auto syncThemeDict = [&](const wchar_t* themeKey, const SaeotThemePalette& p) {
            if (auto dict = themeDicts.TryLookup(box_value(themeKey)).try_as<ResourceDictionary>()) {
                auto setResColor = [&](const wchar_t* resKey, ThemeRgb c) {
                    if (auto br = dict.TryLookup(box_value(resKey)).try_as<SolidColorBrush>()) {
                        br.Color(ToUiColor(c));
                    }
                };
                setResColor(L"SaeotCardBackground",   p.surface.cardBg);
                setResColor(L"SaeotCardBorder",       p.surface.cardBorder);
                setResColor(L"SaeotSubtleSurface",    p.surface.subtleSurface);
                setResColor(L"SaeotTabStripBg",       p.surface.tabStripBg);
                setResColor(L"SaeotTabHoverBg",       p.surface.tabHoverBg);
                setResColor(L"SaeotMutedText",        p.surface.mutedText);
                setResColor(L"SaeotBrandBrush",       p.active.dot);
                setResColor(L"SaeotBrandSoftBg",      p.active.bg);
                setResColor(L"SaeotBrandSoftBorder",  p.active.border);
                setResColor(L"SaeotBrandTitle",       p.active.title);
                setResColor(L"SaeotWarnSoftBg",       p.warn.bg);
                setResColor(L"SaeotWarnSoftBorder",   p.warn.border);
                setResColor(L"SaeotWarnTitle",        p.warn.title);
                setResColor(L"SaeotDangerSoftBg",     p.danger.bg);
                setResColor(L"SaeotDangerSoftBorder", p.danger.border);
                setResColor(L"SaeotDangerTitle",      p.danger.title);
                setResColor(L"SaeotInfoSoftBg",       p.info.bg);
                setResColor(L"SaeotInfoSoftBorder",   p.info.border);
                setResColor(L"SaeotInfoTitle",        p.info.title);
            }
        };
        syncThemeDict(L"Dark",  darkPal);
        syncThemeDict(L"Light", lightPal);
    } catch (...) {}

    // Keep Performance Monitor legend dots in lockstep with RedrawPerfCharts() Windows-accent series colors
    if (DotPerfMemPrimary())   DotPerfMemPrimary().Fill(MakeBrushRgb(activePal.charts.memPrimary));
    if (DotPerfMemSecondary()) DotPerfMemSecondary().Fill(MakeBrushRgb(activePal.charts.memSecondary));
    if (DotPerfIoPrimary())    DotPerfIoPrimary().Fill(MakeBrushRgb(activePal.charts.ioPrimary));
    if (DotPerfIoSecondary())  DotPerfIoSecondary().Fill(MakeBrushRgb(activePal.charts.ioSecondary));
    if (DotPerfCpuTop())       DotPerfCpuTop().Fill(MakeBrushRgb(activePal.charts.cpuPrimary));
    if (DotPerfGpuTop())       DotPerfGpuTop().Fill(MakeBrushRgb(activePal.charts.gpuSecondary));
    if (DotPerfCpuPrimary())   DotPerfCpuPrimary().Fill(MakeBrushRgb(activePal.charts.cpuPrimary));
    if (DotPerfGpuSecondary()) DotPerfGpuSecondary().Fill(MakeBrushRgb(activePal.charts.gpuSecondary));

    // Unify NavigationView collapsed-pane InfoBadges into the Windows System Accent luminance hierarchy
    const SolidColorBrush navBadgeFg(winrt::Microsoft::UI::Colors::White());
    if (NavFontSubRebootBadge()) {
        NavFontSubRebootBadge().Background(MakeBrushRgb(activePal.warn.toggleTrack));
        NavFontSubRebootBadge().Foreground(navBadgeFg);
    }
    if (NavDiagBadge()) {
        NavDiagBadge().Background(MakeBrushRgb(activePal.danger.toggleTrack));
        NavDiagBadge().Foreground(navBadgeFg);
    }
    if (NavGeneralUpdateBadge()) {
        NavGeneralUpdateBadge().Background(MakeBrushRgb(activePal.active.toggleTrack));
        NavGeneralUpdateBadge().Foreground(navBadgeFg);
    }

    Color shellBg{}, viewportBg{}, viewportBorder{}, footerBg{};
    if (isDark) {
        shellBg        = BlendRgb(Color{ 255, 17, 19, 24 }, accent, 0.17);
        viewportBg     = BlendRgb(Color{ 255, 27, 30, 37 }, accent, 0.07);
        if (std::abs(ColorLuma(viewportBg) - ColorLuma(shellBg)) < 9) {
            viewportBg = ShiftRgb(viewportBg, (ColorLuma(shellBg) > ColorLuma(viewportBg)) ? -8 : 8);
        }
        viewportBorder = BlendRgb(Color{ 255, 50, 56, 68 }, accent, 0.24);
        footerBg       = BlendRgb(Color{ 255, 20, 22, 28 }, accent, 0.14);
    } else {
        shellBg        = BlendRgb(Color{ 255, 232, 237, 244 }, accent, 0.14);
        viewportBg     = BlendRgb(Color{ 255, 249, 251, 253 }, accent, 0.03);
        if (std::abs(ColorLuma(viewportBg) - ColorLuma(shellBg)) < 9) {
            shellBg = ShiftRgb(shellBg, -8);
        }
        viewportBorder = BlendRgb(Color{ 255, 202, 212, 226 }, accent, 0.22);
        footerBg       = BlendRgb(Color{ 255, 238, 243, 249 }, accent, 0.10);
    }

    const SolidColorBrush shellBrush(shellBg);
    const SolidColorBrush viewportBrush(viewportBg);
    const SolidColorBrush borderBrush(viewportBorder);
    const SolidColorBrush footerBrush(footerBg);
    const SolidColorBrush transparentBrush(winrt::Microsoft::UI::Colors::Transparent());

    if (RootGrid())    RootGrid().Background(shellBrush);
    if (AppTitleBar()) AppTitleBar().Background(shellBrush);

    if (auto nav = NavView()) {
        auto res = nav.Resources();
        auto updateBrush = [&](const wchar_t* key, Color col) {
            if (auto existing = res.TryLookup(box_value(key)).try_as<SolidColorBrush>()) {
                existing.Color(col);
            } else {
                res.Insert(box_value(key), SolidColorBrush(col));
            }
        };
        updateBrush(L"NavigationViewExpandedPaneBackground", winrt::Microsoft::UI::Colors::Transparent());
        updateBrush(L"NavigationViewDefaultPaneBackground", shellBg);
        updateBrush(L"NavigationViewTopPaneBackground", winrt::Microsoft::UI::Colors::Transparent());
        updateBrush(L"NavigationViewContentBackground", winrt::Microsoft::UI::Colors::Transparent());
        updateBrush(L"NavigationViewContentGridBorderBrush", winrt::Microsoft::UI::Colors::Transparent());
        nav.Background(transparentBrush);
    }

    m_lastViewportBorder = viewportBorder;
    if (m_hwnd && IsWindow(m_hwnd)) {
        const COLORREF capRef = RGB(shellBg.R, shellBg.G, shellBg.B);
        constexpr DWORD kDwmwaCaptionColor = 35;
        DwmSetWindowAttribute(m_hwnd, kDwmwaCaptionColor, &capRef, sizeof(capRef));
        UpdateWindowBorderColor(viewportBorder);
    }

    if (PageViewportFrame()) {
        PageViewportFrame().Background(viewportBrush);
        PageViewportFrame().BorderBrush(borderBrush);
    }
    UpdateViewportChromeForNavDisplayMode();

    for (auto const& bar : { BottomActionBar(), FontSubBottomBar(), MacInputBottomBar(), SysBottomBar() }) {
        if (bar) {
            bar.Background(footerBrush);
            bar.BorderBrush(borderBrush);
        }
    }

    // Antigravity-style uniform edge depth shadows (single layer per edge — never stacked on scroll)
    const Color shadowInk = isDark ? Color{ 255, 4, 6, 10 } : Color{ 255, 15, 23, 42 };

    if (ViewportTopScrollShadow()) {
        ViewportTopScrollShadow().Opacity(0.0);
        ViewportTopScrollShadow().Visibility(Visibility::Collapsed);
    }

    auto makeBottomBrush = [&]() {
        return MakeVerticalGradient({
            { 0.00, Color{ 0, shadowInk.R, shadowInk.G, shadowInk.B } },
            { 0.58, Color{ static_cast<uint8_t>(isDark ? 44  : 14), shadowInk.R, shadowInk.G, shadowInk.B } },
            { 1.00, Color{ static_cast<uint8_t>(isDark ? 116 : 36), shadowInk.R, shadowInk.G, shadowInk.B } },
        });
    };
    for (auto const& bs : {
             RenderingBottomScrollShadow(),
             FontSubBottomScrollShadow(),
             MacInputBottomScrollShadow(),
             SystemBottomScrollShadow(),
             ViewportBottomScrollShadow() }) {
        if (bs) bs.Background(makeBottomBrush());
    }

    if (ViewportTopDepthShadow()) {
        ViewportTopDepthShadow().Background(MakeVerticalGradient({
            { 0.00, Color{ static_cast<uint8_t>(isDark ? 116 : 36), shadowInk.R, shadowInk.G, shadowInk.B } },
            { 0.42, Color{ static_cast<uint8_t>(isDark ? 44  : 14), shadowInk.R, shadowInk.G, shadowInk.B } },
            { 1.00, Color{ 0, shadowInk.R, shadowInk.G, shadowInk.B } },
        }));
    }

    if (ViewportLeftDepthShadow()) {
        ViewportLeftDepthShadow().Background(MakeHorizontalGradient({
            { 0.00, Color{ static_cast<uint8_t>(isDark ? 96 : 30), shadowInk.R, shadowInk.G, shadowInk.B } },
            { 0.40, Color{ static_cast<uint8_t>(isDark ? 36 : 12), shadowInk.R, shadowInk.G, shadowInk.B } },
            { 1.00, Color{ 0, shadowInk.R, shadowInk.G, shadowInk.B } },
        }));
    }

    ScheduleScrollDepthShadowUpdate();
}

void MainWindow::UpdateWindowBorderColor(Color fallbackBorder) {
    if (!m_hwnd || !IsWindow(m_hwnd)) return;
    constexpr DWORD    kDwmwaBorderColor   = 34;
    constexpr COLORREF kDwmwaColorDefault  = 0xFFFFFFFFu;
    if (QueryDwmAccentOnBordersEnabled()) {
        // When "Show accent color on title bars and window borders" (DWM\ColorPrevalence == 1)
        // is enabled, apply the Windows Accent Color to the active window border and restore
        // OS-managed inactive border styling when deactivated (matching Windows 11 Settings).
        if (m_windowActive) {
            const COLORREF accentRef = QueryDwmAccentColorRef(QueryWindowsSystemAccentColor());
            DwmSetWindowAttribute(m_hwnd, kDwmwaBorderColor, &accentRef, sizeof(accentRef));
        } else {
            DwmSetWindowAttribute(m_hwnd, kDwmwaBorderColor, &kDwmwaColorDefault, sizeof(kDwmwaColorDefault));
        }
    } else {
        const COLORREF bdRef = RGB(fallbackBorder.R, fallbackBorder.G, fallbackBorder.B);
        DwmSetWindowAttribute(m_hwnd, kDwmwaBorderColor, &bdRef, sizeof(bdRef));
    }
}

void MainWindow::UpdateViewportChromeForNavDisplayMode() {
    const bool minimal = NavView() && (NavView().DisplayMode() == NavigationViewDisplayMode::Minimal);
    if (PageViewportFrame()) {
        if (minimal) {
            PageViewportFrame().CornerRadius({ 0, 0, 0, 0 });
            PageViewportFrame().BorderThickness({ 0, 1, 0, 0 });
        } else {
            PageViewportFrame().CornerRadius({ 12, 0, 0, 0 });
            PageViewportFrame().BorderThickness({ 1, 1, 0, 0 });
        }
    }
    const CornerRadius vpRadius = minimal ? CornerRadius{ 0, 0, 0, 0 } : CornerRadius{ 12, 0, 0, 0 };
    if (ViewportTopDepthShadow())  ViewportTopDepthShadow().CornerRadius(vpRadius);
    if (ViewportTopScrollShadow()) ViewportTopScrollShadow().CornerRadius(vpRadius);
    if (ViewportLeftDepthShadow()) {
        ViewportLeftDepthShadow().CornerRadius(vpRadius);
        ViewportLeftDepthShadow().Visibility(minimal ? Visibility::Collapsed : Visibility::Visible);
    }
}

void MainWindow::InstallScrollDepthShadowWatchers() {
    auto hookSv = [this](ScrollViewer const& sv) {
        if (!sv) return;
        sv.ViewChanged([this](IInspectable const&, ScrollViewerViewChangedEventArgs const&) {
            UpdateActivePageScrollDepthShadows();
        });
        sv.SizeChanged([this](IInspectable const&, SizeChangedEventArgs const&) {
            UpdateActivePageScrollDepthShadows();
        });
    };
    hookSv(ScrollRendering());
    hookSv(ScrollFontSub());
    hookSv(ScrollMacInput());
    hookSv(ScrollSystem());
    hookSv(PageDiag());
    hookSv(PageGeneral());
    if (PageDiag()) {
        PageDiag().SizeChanged([this](IInspectable const&, SizeChangedEventArgs const&) {
            UpdateDiagEmbeddedPaneHeights();
        });
    }
}

void MainWindow::UpdateActivePageScrollDepthShadows() {
    ScrollViewer activeSv{ nullptr };
    Border activeBottom{ nullptr };
    switch (m_currentPage) {
        case UiNavPage::Rendering:
            activeSv     = ScrollRendering();
            activeBottom = RenderingBottomScrollShadow();
            break;
        case UiNavPage::FontSubstitution:
            activeSv     = ScrollFontSub();
            activeBottom = FontSubBottomScrollShadow();
            break;
        case UiNavPage::MacInput:
            activeSv     = ScrollMacInput();
            activeBottom = MacInputBottomScrollShadow();
            break;
        case UiNavPage::SystemSettings:
            activeSv     = ScrollSystem();
            activeBottom = SystemBottomScrollShadow();
            break;
        case UiNavPage::Diagnostics:
            activeSv     = PageDiag();
            activeBottom = ViewportBottomScrollShadow();
            break;
        case UiNavPage::General:
            activeSv     = PageGeneral();
            activeBottom = ViewportBottomScrollShadow();
            break;
        default:
            activeBottom = ViewportBottomScrollShadow();
            break;
    }

    for (auto const& bs : {
             RenderingBottomScrollShadow(),
             FontSubBottomScrollShadow(),
             MacInputBottomScrollShadow(),
             SystemBottomScrollShadow(),
             ViewportBottomScrollShadow() }) {
        if (bs && bs != activeBottom) bs.Opacity(0.0);
    }

    // Keep content viewport edge shadows cleanly uniform at all scroll offsets — never stack
    // a second darkening overlay over ViewportTopDepthShadow or jump bottom opacity on scroll.
    constexpr double kAlwaysOnBottomShadowOpacity = 1.0;
    if (ViewportTopScrollShadow()) {
        ViewportTopScrollShadow().Opacity(0.0);
        ViewportTopScrollShadow().Visibility(Visibility::Collapsed);
    }
    if (activeBottom) {
        activeBottom.Opacity(kAlwaysOnBottomShadowOpacity);
    }
    (void)activeSv;
}

void MainWindow::ScheduleScrollDepthShadowUpdate() {
    UpdateActivePageScrollDepthShadows();
    if (m_dispatcher) {
        m_dispatcher.TryEnqueue(DispatcherQueuePriority::Low, [this]() {
            UpdateActivePageScrollDepthShadows();
        });
    }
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
    const std::wstring brandName = (i18n::GetActiveLanguageCode() == L"ko") ? L"새옷" : L"Saeot";
    TitleBarAppName().Text(W2H(brandName));
    ToolTipService::SetToolTip(TitleBarBrandIcon(), box_value(W2H(brandName)));
    ToolTipService::SetToolTip(TitleBarAppName(),   box_value(W2H(brandName)));

    // Nav items
    NavItemRendering().Content(box_value(W2H(i18n::Tr("gui.nav.rendering"))));
    if (LblNavFontSub())       LblNavFontSub().Text(W2H(i18n::Tr("gui.nav.fontsub")));
    if (LblNavFontSubReboot()) LblNavFontSubReboot().Text(W2H(i18n::Tr("gui.reboot.nav_pill")));
    if (LblNavMacInput())    LblNavMacInput().Text(W2H(i18n::Tr("gui.nav.macinput")));
    ToolTipService::SetToolTip(NavItemMacInput(), box_value(W2H(i18n::Tr("gui.nav.macinput.tip"))));
    winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(
        NavItemMacInput(), W2H(i18n::Tr("gui.nav.macinput.tip")));
    NavItemSystem().Content   (box_value(W2H(i18n::Tr("gui.nav.system"))));
    NavItemDiag().Content     (box_value(W2H(i18n::Tr("gui.nav.diag"))));
    if (LblNavGeneral())       LblNavGeneral().Text(W2H(i18n::Tr("gui.nav.general")));
    if (LblNavGeneralUpdate()) LblNavGeneralUpdate().Text(W2H(i18n::Tr("gui.nav.updates")));
    UpdateNavPaneFooterAndBadges();

    // Page 1 labels (Rendering | Compatibility sub-tabs)
    if (LblRendTabMain())   LblRendTabMain().Text  (W2H(i18n::Tr("gui.rend.tab.rendering")));
    if (LblRendTabCompat()) LblRendTabCompat().Text(W2H(i18n::Tr("gui.rend.tab.compat")));
    if (LblCompatTitle())   LblCompatTitle().Text  (W2H(i18n::Tr("gui.compat.title")));
    if (LblCompatDesc())    LblCompatDesc().Text   (W2H(i18n::Tr("gui.compat.desc")));
    if (TxtCompatAddProc())    TxtCompatAddProc().PlaceholderText(W2H(i18n::Tr("gui.compat.add_placeholder")));
    if (TxtCompatAddComment()) TxtCompatAddComment().PlaceholderText(W2H(i18n::Tr("gui.compat.comment_placeholder")));
    if (BtnCompatBrowseExe()) SetButtonLabel(BtnCompatBrowseExe(), i18n::Tr("gui.compat.btn.browse"));
    if (BtnCompatAdd())     SetButtonLabel(BtnCompatAdd(), i18n::Tr("gui.compat.btn.add"));
    if (TxtCompatSearch())  TxtCompatSearch().PlaceholderText(W2H(i18n::Tr("gui.compat.search_placeholder")));
    if (LblCompatUserSectionHdr())    LblCompatUserSectionHdr().Text   (W2H(i18n::Tr("gui.compat.sec.user")));
    if (LblCompatUserEmpty())         LblCompatUserEmpty().Text        (W2H(i18n::Tr("gui.compat.user_empty")));
    if (LblCompatBuiltInSectionHdr()) LblCompatBuiltInSectionHdr().Text(W2H(i18n::Tr("gui.compat.sec.builtin")));
    if (LblCompatBuiltInReadOnly())   LblCompatBuiltInReadOnly().Text  (W2H(i18n::Tr("gui.compat.builtin_badge")));
    if (LblCompatBuiltInNote())       LblCompatBuiltInNote().Text      (W2H(i18n::Tr("gui.compat.builtin_note")));
    if (LblCompatNoSearchMatch())     LblCompatNoSearchMatch().Text    (W2H(i18n::Tr("gui.compat.no_match")));
    if (m_compatBuiltInBuilt) {
        m_compatBuiltInBuilt = false;
        if (m_currentPage == UiNavPage::Rendering && m_renderingActiveTab == 1) {
            EnsureCompatBuiltInListBuilt(true);
            RebuildCompatUserList();
            ApplyCompatSearchFilter();
        }
    } else if (m_currentPage == UiNavPage::Rendering && m_renderingActiveTab == 1) {
        RebuildCompatUserList();
        ApplyCompatSearchFilter();
    }
    UpdateCompatSummaryAndBadge();

    // Unified page titles & descriptions (macOS Keyboard Input typography)
    if (LblRendPageTitle())    LblRendPageTitle().Text   (W2H(i18n::Tr("gui.nav.rendering")));
    if (LblRendPageDesc())     LblRendPageDesc().Text    (W2H(i18n::Tr("gui.page.rendering.desc")));
    if (LblFontSubPageTitle()) LblFontSubPageTitle().Text(W2H(i18n::Tr("gui.nav.fontsub")));
    if (LblFontSubPageDesc())  LblFontSubPageDesc().Text (W2H(i18n::Tr("gui.page.fontsub.desc")));
    if (LblDiagPageTitle())    LblDiagPageTitle().Text   (W2H(i18n::Tr("gui.nav.diag")));
    if (LblDiagPageDesc())     LblDiagPageDesc().Text    (W2H(i18n::Tr("gui.page.diag.desc")));
    if (LblGenPageTitle())     LblGenPageTitle().Text    (W2H(i18n::Tr("gui.nav.general")));
    if (LblGenPageDesc())      LblGenPageDesc().Text     (W2H(i18n::Tr("gui.page.general.desc")));

    // Collapsible card header tooltips
    const std::wstring collapseTip = i18n::Tr("gui.card.toggle_tip");
    for (auto const& c : m_collapsibleCards) {
        if (c.btn) ToolTipService::SetToolTip(c.btn, box_value(W2H(collapseTip)));
    }

    // Editable Live Preview controls localization
    if (ComboPreviewFont() && ComboPreviewFont().Items().Size() > 0) {
        const int savedSel = ComboPreviewFont().SelectedIndex();
        ComboPreviewFont().Items().SetAt(0, box_value(W2H(i18n::Tr("gui.preview.font_default"))));
        ComboPreviewFont().SelectedIndex(savedSel >= 0 ? savedSel : 0);
        ToolTipService::SetToolTip(ComboPreviewFont(), box_value(W2H(i18n::Tr("gui.preview.font_lbl"))));
    }
    if (ComboPreviewSize()) {
        ToolTipService::SetToolTip(ComboPreviewSize(), box_value(W2H(i18n::Tr("gui.preview.size_lbl"))));
    }
    if (TogglePreviewBold())      ToolTipService::SetToolTip(TogglePreviewBold(),      box_value(W2H(i18n::Tr("gui.preview.bold_tip"))));
    if (TogglePreviewItalic())    ToolTipService::SetToolTip(TogglePreviewItalic(),    box_value(W2H(i18n::Tr("gui.preview.italic_tip"))));
    if (TogglePreviewUnderline()) ToolTipService::SetToolTip(TogglePreviewUnderline(), box_value(W2H(i18n::Tr("gui.preview.underline_tip"))));
    if (TogglePreviewStrike())    ToolTipService::SetToolTip(TogglePreviewStrike(),    box_value(W2H(i18n::Tr("gui.preview.strike_tip"))));
    if (BtnPreviewResetText())    SetButtonLabel(BtnPreviewResetText(), i18n::Tr("gui.preview.reset_text"));
    if (TxtPreviewText())         TxtPreviewText().PlaceholderText(W2H(i18n::Tr("gui.preview.edit_ph")));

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
    if (LblFootnoteChromiumBoost()) LblFootnoteChromiumBoost().Text(W2H(i18n::Tr("gui.footnote.chromium_boost")));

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
    SetToggleHeader(ToggleAutoGdiScaling(), i18n::Tr("gui.chk.auto_gdi_scaling"));
    LblAutoGdiScalingDesc().Text(W2H(i18n::Tr("gui.chk.auto_gdi_scaling.desc")));
    if (LblFootnoteAutoGdiScaling()) LblFootnoteAutoGdiScaling().Text(W2H(i18n::Tr("gui.footnote.auto_gdi_scaling")));
    SetHyperlinkLabel(LinkOpenEbdt(),      i18n::Tr("gui.ebdt.btn_status"));

    if (LblSectionNfd())           LblSectionNfd().Text(W2H(i18n::Tr("gui.sec.nfd")));
    if (LblNfdDesc())              LblNfdDesc().Text(W2H(i18n::Tr("gui.nfd.desc")));
    if (LblNfdRenderMode())        LblNfdRenderMode().Text(W2H(i18n::Tr("gui.lbl.nfd_render")));
    if (LblFootnoteNfdRender())    LblFootnoteNfdRender().Text(W2H(i18n::Tr("gui.footnote.nfd_render")));
    if (LblClipboardNfdMode())     LblClipboardNfdMode().Text(W2H(i18n::Tr("gui.lbl.nfd_clip")));
    if (LblFootnoteClipboardNfd()) LblFootnoteClipboardNfd().Text(W2H(i18n::Tr("gui.footnote.nfd_clip")));
    if (LblNfdTestHeader())        LblNfdTestHeader().Text(W2H(i18n::Tr("gui.nfd.test.header")));
    if (LblNfdTestDesc())          LblNfdTestDesc().Text(W2H(i18n::Tr("gui.nfd.test.desc")));
    if (LblNfdTestNfcLabel())      LblNfdTestNfcLabel().Text(W2H(i18n::Tr("gui.nfd.test.nfc_label")));
    if (LblNfdTestNfdLabel())      LblNfdTestNfdLabel().Text(W2H(i18n::Tr("gui.nfd.test.nfd_label")));
    if (TxtNfdTestNfc())           TxtNfdTestNfc().PlaceholderText(W2H(i18n::Tr("gui.nfd.test.nfc_ph")));
    if (TxtNfdTestNfd())           TxtNfdTestNfd().PlaceholderText(W2H(i18n::Tr("gui.nfd.test.nfd_ph")));
    if (BtnNfdSampleKo())          SetButtonLabel(BtnNfdSampleKo(), i18n::Tr("gui.nfd.test.sample_ko"));
    if (BtnNfdSampleJa())          SetButtonLabel(BtnNfdSampleJa(), i18n::Tr("gui.nfd.test.sample_ja"));
    if (BtnNfdSampleEu())          SetButtonLabel(BtnNfdSampleEu(), i18n::Tr("gui.nfd.test.sample_eu"));
    if (BtnNfdSampleMix())         SetButtonLabel(BtnNfdSampleMix(), i18n::Tr("gui.nfd.test.sample_mix"));

    // Per-App Antialiasing (Grayscale) section localization
    if (LblSectionAppAa())         LblSectionAppAa().Text(W2H(i18n::Tr("gui.sec.app_aa")));
    if (LblAppAaDesc())            LblAppAaDesc().Text(W2H(i18n::Tr("gui.app_aa.desc")));
    if (BtnAppAaSwitchAll())       SetButtonLabel(BtnAppAaSwitchAll(), i18n::Tr("gui.app_aa.btn_all_gray"));
    if (BtnAppAaRevertAll())       SetButtonLabel(BtnAppAaRevertAll(), i18n::Tr("gui.app_aa.btn_all_revert"));
    if (BtnAppAaRefresh())         SetButtonLabel(BtnAppAaRefresh(),   i18n::Tr("gui.app_aa.btn_refresh"));
    if (LblAppAaEmpty())           LblAppAaEmpty().Text(W2H(i18n::Tr("gui.app_aa.empty")));
    if (LblAppAaFootnote())        LblAppAaFootnote().Text(W2H(i18n::Tr("gui.app_aa.footnote")));
    if (m_appAaScanned)            RefreshAppAaStatusList(false);

    SetButtonLabel(BtnApply(),     i18n::Tr("gui.btn.apply"));
    SetButtonLabel(BtnReset(),     i18n::Tr("gui.btn.reset"));
    SetButtonLabel(BtnEmergency(), i18n::Tr("gui.btn.revert"));
    LblFooterNote().Text(W2H(i18n::Tr("gui.footer")));
    LblRenderingRestartNotice().Text(W2H(i18n::Tr("gui.rendering.restart_notice")));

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
    if (ComboNfdRenderMode()) {
        refillCombo(ComboNfdRenderMode(), {
            i18n::Tr("nfd.render.off"),
            i18n::Tr("nfd.render.nfc_only")
        });
    }
    if (ComboClipboardNfdMode()) {
        refillCombo(ComboClipboardNfdMode(), {
            i18n::Tr("nfd.clip.off"),
            i18n::Tr("nfd.clip.notify"),
            i18n::Tr("nfd.clip.auto")
        });
    }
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

    // Page 1B Font Substitution labels
    LblFontSubPriorityTitle().Text(W2H(i18n::Tr("gui.fontsub.priority.title")));
    LblPriorityTier1().Text       (W2H(i18n::Tr("gui.fontsub.priority.tier1")));
    LblPriorityTier2().Text       (W2H(i18n::Tr("gui.fontsub.priority.tier2")));
    LblPriorityTier3().Text       (W2H(i18n::Tr("gui.fontsub.priority.tier3")));
    LblFontSubPriorityDesc().Text (W2H(i18n::Tr("gui.fontsub.priority.desc")));
    LblFontSubTabRules().Text     (W2H(i18n::Tr("gui.fontsub.tab.rules")));
    LblFontSubTabWinUi().Text     (W2H(i18n::Tr("gui.fontsub.tab.winui")));
    LblFontSubTabCommon().Text    (W2H(i18n::Tr("gui.fontsub.tab.common")));
    ToolTipService::SetToolTip(BtnFontSubTabRules(),  box_value(W2H(i18n::Tr("gui.fontsub.tab.rules"))));
    ToolTipService::SetToolTip(BtnFontSubTabWinUi(),  box_value(W2H(i18n::Tr("gui.fontsub.tab.winui"))));
    ToolTipService::SetToolTip(BtnFontSubTabCommon(), box_value(W2H(i18n::Tr("gui.fontsub.tab.common"))));
    ToolTipService::SetToolTip(ChkRulesFontEnable(),   box_value(W2H(i18n::Tr("gui.fontsub.rules.enable"))));
    ToolTipService::SetToolTip(ChkWinUiFontEnable(),   box_value(W2H(i18n::Tr("gui.fontsub.winui.enable"))));
    ToolTipService::SetToolTip(ChkCommonStyleEnable(), box_value(W2H(i18n::Tr("gui.fontsub.common.enable"))));
    winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(ChkRulesFontEnable(),   W2H(i18n::Tr("gui.fontsub.rules.enable")));
    winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(ChkWinUiFontEnable(),   W2H(i18n::Tr("gui.fontsub.winui.enable")));
    winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(ChkCommonStyleEnable(), W2H(i18n::Tr("gui.fontsub.common.enable")));

    // Live Windows UI component preview labels
    LblWinUiPreviewTitle().Text(W2H(i18n::Tr("gui.fontsub.winui.preview.title")));
    LblWinUiPreviewDesc().Text (W2H(i18n::Tr("gui.fontsub.winui.preview.desc")));
    if (LblWinUiPreviewHint()) {
        const winrt::hstring hintStr = W2H(i18n::Tr("gui.fontsub.winui.preview.click_hint"));
        LblWinUiPreviewHint().Text(hintStr);
        if (GridWinUiPreviewStatusBar()) {
            ToolTipService::SetToolTip(GridWinUiPreviewStatusBar(), box_value(hintStr));
        }
    }
    PreviewWinUiCaption().Text   (W2H(i18n::Tr("gui.fontsub.winui.preview.caption")));
    PreviewWinUiMenuBar().Text   (W2H(i18n::Tr("gui.fontsub.winui.preview.menu_bar")));
    PreviewWinUiMenuItem1().Text (W2H(i18n::Tr("gui.fontsub.winui.preview.menu_item1")));
    PreviewWinUiMenuItem2().Text (W2H(i18n::Tr("gui.fontsub.winui.preview.menu_item2")));
    PreviewWinUiMenuItem3().Text (W2H(i18n::Tr("gui.fontsub.winui.preview.menu_item3")));
    PreviewWinUiSysUiHdr().Text  (W2H(i18n::Tr("gui.fontsub.winui.preview.sysui_hdr")));
    PreviewWinUiSysUiBody().Text (W2H(i18n::Tr("gui.fontsub.winui.preview.sysui_body")));
    PreviewWinUiSysUiBtn().Text  (W2H(i18n::Tr("gui.fontsub.winui.preview.sysui_btn")));
    PreviewWinUiSmCap().Text     (W2H(i18n::Tr("gui.fontsub.winui.preview.smcap")));
    PreviewWinUiSmCapBody().Text (W2H(i18n::Tr("gui.fontsub.winui.preview.smcap_body")));
    PreviewWinUiMsgTitle().Text  (W2H(i18n::Tr("gui.fontsub.winui.preview.msg_title")));
    PreviewWinUiMsgBody().Text   (W2H(i18n::Tr("gui.fontsub.winui.preview.msg_body")));
    PreviewWinUiMsgOk().Text     (W2H(i18n::Tr("gui.fontsub.winui.preview.msg_ok")));
    PreviewWinUiMsgCancel().Text (W2H(i18n::Tr("gui.fontsub.winui.preview.msg_cancel")));
    PreviewWinUiStatus().Text    (W2H(i18n::Tr("gui.fontsub.winui.preview.status")));
    PreviewWinUiTooltip().Text   (W2H(i18n::Tr("gui.fontsub.winui.preview.tooltip")));
    PreviewWinUiDesktopHdr().Text(W2H(i18n::Tr("gui.fontsub.winui.preview.desktop_hdr")));
    PreviewWinUiIcon1().Text     (W2H(i18n::Tr("gui.fontsub.winui.preview.icon1")));
    PreviewWinUiIcon2().Text     (W2H(i18n::Tr("gui.fontsub.winui.preview.icon2")));
    PreviewWinUiIcon3().Text     (W2H(i18n::Tr("gui.fontsub.winui.preview.icon3")));
    RefreshWinUiPreviewRegionHighlights();

    LblWinUiSectionTitle().Text(W2H(i18n::Tr("gui.fontsub.winui.title")));
    LblWinUiSectionDesc().Text (W2H(i18n::Tr("gui.fontsub.winui.desc")));

    const std::wstring inputPh   = i18n::Tr("gui.fontsub.input_placeholder");
    const std::wstring cancelLbl = i18n::Tr("gui.fontsub.btn.cancel_edit");
    const std::wstring cancelTip = i18n::Tr("gui.fontsub.btn.cancel_edit_tip");
    const std::wstring noneLbl   = i18n::Tr("gui.fontsub.btn.no_replacement");
    const std::wstring noneTip   = i18n::Tr("gui.fontsub.btn.no_replacement_tip");
    static constexpr const char* kWinUiTitleKeys[kWinUiFontComponentCount] = {
        "gui.fontsub.winui.comp.system",
        "gui.fontsub.winui.comp.caption",
        "gui.fontsub.winui.comp.smcaption",
        "gui.fontsub.winui.comp.menu",
        "gui.fontsub.winui.comp.message",
        "gui.fontsub.winui.comp.status",
        "gui.fontsub.winui.comp.icon"
    };
    static constexpr const char* kWinUiSubKeys[kWinUiFontComponentCount] = {
        "gui.fontsub.winui.comp.system.sub",
        "gui.fontsub.winui.comp.caption.sub",
        "gui.fontsub.winui.comp.smcaption.sub",
        "gui.fontsub.winui.comp.menu.sub",
        "gui.fontsub.winui.comp.message.sub",
        "gui.fontsub.winui.comp.status.sub",
        "gui.fontsub.winui.comp.icon.sub"
    };
    if (m_winUiCardsBuilt) {
        const std::wstring sizeLbl   = i18n::Tr("gui.fontsub.winui.size.label");
        const std::wstring resetLbl  = i18n::Tr("gui.fontsub.winui.size.reset_btn");
        for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
            if (m_winUiCards[i].title)     m_winUiCards[i].title.Text(W2H(i18n::Tr(kWinUiTitleKeys[i])));
            if (m_winUiCards[i].sub)       m_winUiCards[i].sub.Text(W2H(i18n::Tr(kWinUiSubKeys[i])));
            if (m_winUiCards[i].box)       m_winUiCards[i].box.PlaceholderText(W2H(inputPh));
            if (m_winUiCards[i].sizeLabel) m_winUiCards[i].sizeLabel.Text(W2H(sizeLbl));
            if (m_winUiCards[i].sizeResetBtn) SetButtonLabel(m_winUiCards[i].sizeResetBtn, resetLbl);
            if (m_winUiCards[i].cancelBtn) {
                SetButtonLabel(m_winUiCards[i].cancelBtn, cancelLbl);
                ToolTipService::SetToolTip(m_winUiCards[i].cancelBtn, box_value(W2H(cancelTip)));
            }
            if (m_winUiCards[i].noneBtn) {
                SetButtonLabel(m_winUiCards[i].noneBtn, noneLbl);
                ToolTipService::SetToolTip(m_winUiCards[i].noneBtn, box_value(W2H(noneTip)));
            }
        }
        PopulateWinUiSizeComboItems();
    }

    LblCommonStyleTitle().Text(W2H(i18n::Tr("gui.fontsub.common.title")));
    LblCommonStyleDesc().Text (W2H(i18n::Tr("gui.fontsub.common.desc")));
    if (LblWinUiCsdNoticeTitle())   LblWinUiCsdNoticeTitle().Text(W2H(i18n::Tr("gui.fontsub.winui.csd.title")));
    if (LblWinUiCsdNoticeBody())    LblWinUiCsdNoticeBody().Text(W2H(i18n::Tr("gui.fontsub.winui.csd.body")));
    LblCommonSans().Text      (W2H(i18n::Tr("gui.fontsub.common.sans")));
    LblCommonSerif().Text     (W2H(i18n::Tr("gui.fontsub.common.serif")));
    LblCommonMono().Text      (W2H(i18n::Tr("gui.fontsub.common.mono")));
    AsbCommonSans().PlaceholderText (W2H(inputPh));
    AsbCommonSerif().PlaceholderText(W2H(inputPh));
    AsbCommonMono().PlaceholderText (W2H(inputPh));
    SetButtonLabel(BtnCancelCommonSans(),  cancelLbl);
    SetButtonLabel(BtnCancelCommonSerif(), cancelLbl);
    SetButtonLabel(BtnCancelCommonMono(),  cancelLbl);
    ToolTipService::SetToolTip(BtnCancelCommonSans(),  box_value(W2H(cancelTip)));
    ToolTipService::SetToolTip(BtnCancelCommonSerif(), box_value(W2H(cancelTip)));
    ToolTipService::SetToolTip(BtnCancelCommonMono(),  box_value(W2H(cancelTip)));
    SetButtonLabel(BtnNoneCommonSans(),  noneLbl);
    SetButtonLabel(BtnNoneCommonSerif(), noneLbl);
    SetButtonLabel(BtnNoneCommonMono(),  noneLbl);
    ToolTipService::SetToolTip(BtnNoneCommonSans(),  box_value(W2H(noneTip)));
    ToolTipService::SetToolTip(BtnNoneCommonSerif(), box_value(W2H(noneTip)));
    ToolTipService::SetToolTip(BtnNoneCommonMono(),  box_value(W2H(noneTip)));

    LblFontSubRulesTitle().Text(W2H(i18n::Tr("gui.fontsub.rules.title")));
    LblFontSubRulesDesc().Text (W2H(i18n::Tr("gui.fontsub.rules.desc")));
    SetButtonLabel(BtnAddFontSubRule(), i18n::Tr("gui.fontsub.rules.add_row"));
    LblFontSubRulesEmpty().Text(W2H(i18n::Tr("gui.fontsub.rules.empty")));

    SetButtonLabel(BtnFontSubSaveApply(), i18n::Tr("gui.fontsub.btn_save_apply"));
    SyncAllFontSubCopyPasteButtons();
    UpdateFontSubTabChrome();
    RefreshFontSubPriorityAndPreviews();

    // Page 1C macOS Keyboard Input labels (Top Tabs: Special Chars | Subword | Compatibility)
    if (LblMacInputPageTitle()) LblMacInputPageTitle().Text(W2H(i18n::Tr("gui.macinput.page_title")));
    if (LblMacInputExpDesc())   LblMacInputExpDesc().Text(W2H(i18n::Tr("gui.macinput.exp_desc")));
    if (LblMacInputTabCompat()) LblMacInputTabCompat().Text(W2H(i18n::Tr("gui.macinput.top.compat")));
    if (BtnMacInputTabCompat()) ToolTipService::SetToolTip(BtnMacInputTabCompat(), box_value(W2H(i18n::Tr("gui.macinput.top.compat"))));
    if (LblMacCompatTitle())    LblMacCompatTitle().Text(W2H(i18n::Tr("gui.macinput.compat.title")));
    if (LblMacCompatDesc())     LblMacCompatDesc().Text(W2H(i18n::Tr("gui.macinput.compat.desc")));
    if (TxtMacCompatAddProc())    TxtMacCompatAddProc().PlaceholderText(W2H(i18n::Tr("gui.compat.add_placeholder")));
    if (TxtMacCompatAddComment()) TxtMacCompatAddComment().PlaceholderText(W2H(i18n::Tr("gui.macinput.compat.comment_placeholder")));
    if (BtnMacCompatBrowseExe())  SetButtonLabel(BtnMacCompatBrowseExe(), i18n::Tr("gui.compat.btn.browse"));
    if (BtnMacCompatAdd())        SetButtonLabel(BtnMacCompatAdd(), i18n::Tr("gui.compat.btn.add"));
    if (LblMacCompatTarget())     LblMacCompatTarget().Text(W2H(i18n::Tr("gui.macinput.compat.target_lbl")));
    if (ComboMacCompatAddTarget()) {
        int prevTarget = ComboMacCompatAddTarget().SelectedIndex();
        refillCombo(ComboMacCompatAddTarget(), {
            i18n::Tr("gui.macinput.compat.target.both"),
            i18n::Tr("gui.macinput.compat.target.chars"),
            i18n::Tr("gui.macinput.compat.target.subword"),
        });
        ComboMacCompatAddTarget().SelectedIndex((prevTarget >= 0 && prevTarget <= 2) ? prevTarget : 0);
    }
    if (TxtMacCompatSearch())         TxtMacCompatSearch().PlaceholderText(W2H(i18n::Tr("gui.compat.search_placeholder")));
    if (LblMacCompatCharsSecHdr())    LblMacCompatCharsSecHdr().Text(W2H(i18n::Tr("gui.macinput.compat.sec.chars")));
    if (LblMacCompatCharsEmpty())     LblMacCompatCharsEmpty().Text(W2H(i18n::Tr("gui.macinput.compat.chars_empty")));
    if (LblMacCompatSubwordSecHdr())  LblMacCompatSubwordSecHdr().Text(W2H(i18n::Tr("gui.macinput.compat.sec.subword")));
    if (LblMacCompatSubwordEmpty())   LblMacCompatSubwordEmpty().Text(W2H(i18n::Tr("gui.macinput.compat.subword_empty")));
    if (LblMacCompatBuiltInSecHdr())  LblMacCompatBuiltInSecHdr().Text(W2H(i18n::Tr("gui.compat.sec.builtin")));
    if (LblMacCompatBuiltInReadOnly())LblMacCompatBuiltInReadOnly().Text(W2H(i18n::Tr("gui.compat.builtin_badge")));
    if (LblMacCompatBuiltInNote())    LblMacCompatBuiltInNote().Text(W2H(i18n::Tr("gui.macinput.compat.builtin_note")));
    if (LblMacCompatNoSearchMatch())  LblMacCompatNoSearchMatch().Text(W2H(i18n::Tr("gui.compat.no_match")));
    if (m_macCompatBuiltInBuilt) {
        m_macCompatBuiltInBuilt = false;
        if (m_currentPage == UiNavPage::MacInput && m_macInputActiveTab == 2) {
            EnsureMacCompatBuiltInListBuilt(true);
            RebuildMacCompatUserLists();
            ApplyMacCompatSearchFilter();
        }
    } else if (m_currentPage == UiNavPage::MacInput && m_macInputActiveTab == 2) {
        RebuildMacCompatUserLists();
        ApplyMacCompatSearchFilter();
    }
    UpdateMacCompatSummaryAndBadge();

    LblMacInputSafetyTitle().Text(W2H(i18n::Tr("gui.macinput.safety_title")));
    LblMacInputSafetyDesc().Text (W2H(i18n::Tr("gui.macinput.safety_desc")));
    LblMacInputTabChars().Text   (W2H(i18n::Tr("gui.macinput.tab.chars")));
    LblMacInputTabSubword().Text (W2H(i18n::Tr("gui.macinput.tab.subword")));
    ToolTipService::SetToolTip(BtnMacInputTabChars(),   box_value(W2H(i18n::Tr("gui.macinput.tab.chars"))));
    ToolTipService::SetToolTip(BtnMacInputTabSubword(), box_value(W2H(i18n::Tr("gui.macinput.tab.subword"))));
    ToolTipService::SetToolTip(ChkMacCharsEnable(),   box_value(W2H(i18n::Tr("gui.macinput.tab.chars"))));
    ToolTipService::SetToolTip(ChkMacSubwordEnable(), box_value(W2H(i18n::Tr("gui.macinput.tab.subword"))));
    winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(ChkMacCharsEnable(),   W2H(i18n::Tr("gui.macinput.tab.chars")));
    winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(ChkMacSubwordEnable(), W2H(i18n::Tr("gui.macinput.tab.subword")));

    LblMacCharsTitle().Text      (W2H(i18n::Tr("gui.macinput.chars.title")));
    LblMacCharsDesc().Text       (W2H(i18n::Tr("gui.macinput.chars.desc")));
    LblMacCharsTrigger().Text    (W2H(i18n::Tr("gui.macinput.chars.trigger_lbl")));
    if (LblMacCharsDeadKeyMode()) LblMacCharsDeadKeyMode().Text(W2H(i18n::Tr("gui.macinput.chars.deadkey_lbl")));
    if (LblMacCharsCapsAdvantage()) LblMacCharsCapsAdvantage().Text(W2H(i18n::Tr("gui.macinput.chars.capslock_note")));
    LblMacGoogleDocsPngTitle().Text(W2H(i18n::Tr("gui.macinput.chars.gdocs_title")));
    if (LblMacGoogleDocsExpBadge()) LblMacGoogleDocsExpBadge().Text(W2H(i18n::Tr("gui.macinput.chars.gdocs_exp_badge")));
    if (ChkMacGoogleDocsPng()) {
        ToolTipService::SetToolTip(ChkMacGoogleDocsPng(), box_value(W2H(i18n::Tr("gui.macinput.chars.gdocs_chk"))));
        winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(
            ChkMacGoogleDocsPng(), W2H(i18n::Tr("gui.macinput.chars.gdocs_title")));
    }
    if (LblMacGoogleDocsPngSize()) LblMacGoogleDocsPngSize().Text(W2H(i18n::Tr("gui.macinput.chars.gdocs_size_lbl")));
    LblMacGoogleDocsPngDesc().Text (W2H(i18n::Tr("gui.macinput.chars.gdocs_desc")));
    if (LblMacInputKeyLegend()) LblMacInputKeyLegend().Text(W2H(i18n::Tr("gui.macinput.key_legend")));

    LblMacShortcutListTitle().Text(W2H(i18n::Tr("gui.macinput.list.title")));
    TxtMacShortcutSearch().PlaceholderText(W2H(i18n::Tr("gui.macinput.list.search_placeholder")));
    SetButtonLabel(BtnMacShortcutsEnableAll(),  i18n::Tr("gui.macinput.list.enable_all"));
    SetButtonLabel(BtnMacShortcutsDisableAll(), i18n::Tr("gui.macinput.list.disable_all"));
    LblMacShortcutNoMatch().Text(W2H(i18n::Tr("gui.macinput.list.no_match")));
    LblMacLayer1Hdr().Text(W2H(i18n::Tr("gui.macinput.list.layer1")));
    LblMacLayer2Hdr().Text(W2H(i18n::Tr("gui.macinput.list.layer2")));

    LblMacSubwordTitle().Text       (W2H(i18n::Tr("gui.macinput.subword.title")));
    LblMacSubwordDesc().Text        (W2H(i18n::Tr("gui.macinput.subword.desc")));
    LblMacSubwordTrigger().Text     (W2H(i18n::Tr("gui.macinput.subword.trigger_lbl")));
    if (LblMacSubwordCapsAdvantage()) LblMacSubwordCapsAdvantage().Text(W2H(i18n::Tr("gui.macinput.capslock_advantage")));
    if (LblMacSubwordIdeSyncNote())   LblMacSubwordIdeSyncNote().Text(W2H(i18n::Tr("gui.macinput.subword.ide_sync_note")));
    LblMacSubwordFallback().Text    (W2H(i18n::Tr("gui.macinput.subword.fallback_lbl")));
    LblMacSubwordFallbackDesc().Text(W2H(i18n::Tr("gui.macinput.subword.fallback_desc")));
    LblMacSubwordVsCodeTitle().Text (W2H(i18n::Tr("gui.macinput.subword.vscode_title")));
    LblMacVsCodeStatusHdr().Text    (W2H(i18n::Tr("gui.macinput.subword.vscode_status_hdr")));
    SetButtonLabel(BtnMacVsCodeInstall(), i18n::Tr("gui.macinput.subword.vscode_btn_install"));
    SetButtonLabel(BtnMacVsCodeRemove(),  i18n::Tr("gui.macinput.subword.vscode_btn_remove"));
    SetButtonLabel(BtnMacVsCodeRefresh(), i18n::Tr("gui.macinput.subword.btn_refresh"));
    LblMacSubwordJetBrainsTitle().Text(W2H(i18n::Tr("gui.macinput.subword.jb_title")));
    LblMacJetBrainsStatusHdr().Text   (W2H(i18n::Tr("gui.macinput.subword.jb_status_hdr")));
    SetButtonLabel(BtnMacJetBrainsInstall(), i18n::Tr("gui.macinput.subword.jb_btn_install"));
    SetButtonLabel(BtnMacJetBrainsRemove(),  i18n::Tr("gui.macinput.subword.jb_btn_remove"));
    SetButtonLabel(BtnMacJetBrainsRefresh(), i18n::Tr("gui.macinput.subword.btn_refresh"));
    LblMacSubwordExampleTitle().Text(W2H(i18n::Tr("gui.macinput.subword.example_title")));
    LblMacSubwordExampleStops().Text(W2H(i18n::Tr("gui.macinput.subword.example_stops")));
    if (TxtMacSubwordSandbox().Text().empty()) {
        TxtMacSubwordSandbox().Text(W2H(i18n::Tr("gui.macinput.subword.test_default")));
    }
    SetButtonLabel(BtnMacInputSaveApply(), i18n::Tr("gui.macinput.btn_save_apply"));

    refillCombo(ComboMacCharsTrigger(), {
        MacInputTriggerKeyToSymbolDisplayName(MacInputTriggerKey::CapsLock),
        MacInputTriggerKeyToSymbolDisplayName(MacInputTriggerKey::LeftAlt),
        MacInputTriggerKeyToSymbolDisplayName(MacInputTriggerKey::RightAlt),
        MacInputTriggerKeyToSymbolDisplayName(MacInputTriggerKey::BothAlt),
        MacInputTriggerKeyToSymbolDisplayName(MacInputTriggerKey::RightCtrl),
    });
    if (ComboMacCharsDeadKeyMode()) {
        refillCombo(ComboMacCharsDeadKeyMode(), {
            MacDeadKeyModeToDisplayName(MacDeadKeyMode::NoCombine),
            MacDeadKeyModeToDisplayName(MacDeadKeyMode::CombineActive),
        });
    }
    if (ComboMacGoogleDocsPngSize()) {
        refillCombo(ComboMacGoogleDocsPngSize(), {
            L"32 px (2\u2075)",
            L"64 px (2\u2076)",
            L"128 px (2\u2077)",
            L"256 px (2\u2078)",
            L"512 px (2\u2079)",
            L"1024 px (2\u00B9\u2070)",
            i18n::PickActive5(
                L"2048 px (2\u00B9\u00B9 \u00B7 \uAE30\uBCF8 \u00B7 A4 \uC804\uCCB4 \uD3ED \uC120\uBA85)",
                L"2048 px (2\u00B9\u00B9 \u00B7 Default \u00B7 Full A4 Width)",
                L"2048 px (2\u00B9\u00B9 \u00B7 \u65E2\u5B9A \u00B7 A4 \u5168\u5E45\u5BFE\u5FDC)",
                L"2048 px (2\u00B9\u00B9 \u00B7 \u9ED8\u8BA4 \u00B7 A4 \u5168\u5BBD\u6E05\u6670)",
                L"2048 px (2\u00B9\u00B9 \u00B7 \u9810\u8A2D \u00B7 A4 \u5168\u5BEC\u6E05\u6670)"),
            i18n::PickActive5(
                L"4096 px (2\u00B9\u00B2 \u00B7 \uCD08\uACE0\uD574\uC0C1\uB3C4)",
                L"4096 px (2\u00B9\u00B2 \u00B7 Ultra HD)",
                L"4096 px (2\u00B9\u00B2 \u00B7 \u8D85\u9AD8\u89E3\u50CF\u5EA6)",
                L"4096 px (2\u00B9\u00B2 \u00B7 \u8D85\u9AD8\u6E05)",
                L"4096 px (2\u00B9\u00B2 \u00B7 \u8D85\u9AD8\u89E3\u6790\u5EA6)"),
        });
    }
    refillCombo(ComboMacSubwordTrigger(), {
        MacInputTriggerKeyToDisplayName(MacInputTriggerKey::CapsLock),
        MacInputTriggerKeyToDisplayName(MacInputTriggerKey::LeftAlt),
        MacInputTriggerKeyToDisplayName(MacInputTriggerKey::RightAlt),
        MacInputTriggerKeyToDisplayName(MacInputTriggerKey::BothAlt),
        MacInputTriggerKeyToDisplayName(MacInputTriggerKey::RightCtrl),
        MacInputTriggerKeyToDisplayName(MacInputTriggerKey::CtrlAlt),
    });
    refillCombo(ComboMacSubwordFallback(), {
        MacSubwordFallbackModeToDisplayName(MacSubwordFallbackMode::FallbackCtrlWord),
        MacSubwordFallbackModeToDisplayName(MacSubwordFallbackMode::PassthroughOriginal),
    });
    refillCombo(ComboMacSubwordVsCode(), {
        MacSubwordVsCodeModeToDisplayName(MacSubwordVsCodeMode::AutoHybrid),
        MacSubwordVsCodeModeToDisplayName(MacSubwordVsCodeMode::KeybindingsBridge),
        MacSubwordVsCodeModeToDisplayName(MacSubwordVsCodeMode::TsfInProcess),
        MacSubwordVsCodeModeToDisplayName(MacSubwordVsCodeMode::None),
    });
    refillCombo(ComboMacSubwordJetBrains(), {
        MacSubwordJetBrainsModeToDisplayName(MacSubwordJetBrainsMode::KeymapBridge),
        MacSubwordJetBrainsModeToDisplayName(MacSubwordJetBrainsMode::None),
    });

    if (LblFootnoteMacVsCode())    LblFootnoteMacVsCode().Text(W2H(i18n::Tr("gui.footnote.mac.ide_restart")));
    if (LblFootnoteMacJetBrains()) LblFootnoteMacJetBrains().Text(W2H(i18n::Tr("gui.footnote.mac.ide_restart")));
    if (LblFootnoteApplyToTray())  LblFootnoteApplyToTray().Text(W2H(i18n::Tr("gui.footnote.apply_to_tray")));
    if (LblFootnoteErrorNotifications())    LblFootnoteErrorNotifications().Text(W2H(i18n::Tr("gui.footnote.error_notifications")));

    // Page 1D System Settings (Shell Icon Overlays) labels
    if (LblSysBannerTitle())       LblSysBannerTitle().Text(W2H(i18n::Tr("gui.sys.banner.title")));
    if (LblSysBannerDesc())        LblSysBannerDesc().Text(W2H(i18n::Tr("gui.sys.banner.desc")));
    if (LblSysShortcutTitle())     LblSysShortcutTitle().Text(W2H(i18n::Tr("gui.sys.shortcut.title")));
    if (LblSysShortcutDesc())      LblSysShortcutDesc().Text(W2H(i18n::Tr("gui.sys.shortcut.desc")));
    if (LblSysShortcutPrevTitle()) LblSysShortcutPrevTitle().Text(W2H(i18n::Tr("gui.sys.preview.title")));
    if (LblSysShortcutQuickAll())  LblSysShortcutQuickAll().Text(W2H(i18n::Tr("gui.sys.quick_all")));
    if (LblSysPrevShortcut16())    LblSysPrevShortcut16().Text(W2H(i18n::Tr("gui.sys.size.16_short")));
    if (LblSysPrevShortcut32())    LblSysPrevShortcut32().Text(W2H(i18n::Tr("gui.sys.size.32_short")));
    if (LblSysPrevShortcut48())    LblSysPrevShortcut48().Text(W2H(i18n::Tr("gui.sys.size.48_short")));
    if (LblSysPrevShortcut96())    LblSysPrevShortcut96().Text(W2H(i18n::Tr("gui.sys.size.96_short")));
    if (LblSysShortcut16())        LblSysShortcut16().Text(W2H(i18n::Tr("gui.sys.size.16")));
    if (LblSysShortcut32())        LblSysShortcut32().Text(W2H(i18n::Tr("gui.sys.size.32")));
    if (LblSysShortcut48())        LblSysShortcut48().Text(W2H(i18n::Tr("gui.sys.size.48")));
    if (LblSysShortcut96())        LblSysShortcut96().Text(W2H(i18n::Tr("gui.sys.size.96")));
    if (BtnSysShortcutAllDefault()) SetButtonLabel(BtnSysShortcutAllDefault(), i18n::Tr("gui.sys.style.default"));
    if (BtnSysShortcutAllHidden())  SetButtonLabel(BtnSysShortcutAllHidden(),  i18n::Tr("gui.sys.style.hidden"));
    if (BtnSysShortcutAllMinimal()) SetButtonLabel(BtnSysShortcutAllMinimal(), i18n::Tr("gui.sys.style.shortcut.minimal"));
    if (BtnSysShortcutAllBadge())   SetButtonLabel(BtnSysShortcutAllBadge(),   i18n::Tr("gui.sys.style.shortcut.badge"));
    if (BtnSysShortcutAllDot())     SetButtonLabel(BtnSysShortcutAllDot(),     i18n::Tr("gui.sys.style.shortcut.dot"));
    if (LblSysShortcutCustomIco())  LblSysShortcutCustomIco().Text(W2H(i18n::Tr("gui.sys.custom_ico.lbl")));
    if (TxtSysShortcutCustomIco())  TxtSysShortcutCustomIco().PlaceholderText(W2H(i18n::Tr("gui.sys.custom_ico.placeholder")));
    if (BtnSysShortcutBrowseIco())  SetButtonLabel(BtnSysShortcutBrowseIco(),  i18n::Tr("gui.sys.custom_ico.browse"));

    if (LblSysShieldTitle())       LblSysShieldTitle().Text(W2H(i18n::Tr("gui.sys.shield.title")));
    if (LblSysShieldDesc())        LblSysShieldDesc().Text(W2H(i18n::Tr("gui.sys.shield.desc")));
    if (LblSysShieldPrevTitle())   LblSysShieldPrevTitle().Text(W2H(i18n::Tr("gui.sys.preview.title")));
    if (LblSysShieldQuickAll())    LblSysShieldQuickAll().Text(W2H(i18n::Tr("gui.sys.quick_all")));
    if (LblSysPrevShield16())      LblSysPrevShield16().Text(W2H(i18n::Tr("gui.sys.size.16_short")));
    if (LblSysPrevShield32())      LblSysPrevShield32().Text(W2H(i18n::Tr("gui.sys.size.32_short")));
    if (LblSysPrevShield48())      LblSysPrevShield48().Text(W2H(i18n::Tr("gui.sys.size.48_short")));
    if (LblSysPrevShield96())      LblSysPrevShield96().Text(W2H(i18n::Tr("gui.sys.size.96_short")));
    if (LblSysShield16())          LblSysShield16().Text(W2H(i18n::Tr("gui.sys.size.16")));
    if (LblSysShield32())          LblSysShield32().Text(W2H(i18n::Tr("gui.sys.size.32")));
    if (LblSysShield48())          LblSysShield48().Text(W2H(i18n::Tr("gui.sys.size.48")));
    if (LblSysShield96())          LblSysShield96().Text(W2H(i18n::Tr("gui.sys.size.96")));
    if (BtnSysShieldAllDefault())  SetButtonLabel(BtnSysShieldAllDefault(),  i18n::Tr("gui.sys.style.default"));
    if (BtnSysShieldAllHidden())   SetButtonLabel(BtnSysShieldAllHidden(),   i18n::Tr("gui.sys.style.hidden"));
    if (BtnSysShieldAllMinimal())  SetButtonLabel(BtnSysShieldAllMinimal(),  i18n::Tr("gui.sys.style.shield.minimal"));
    if (BtnSysShieldAllBadge())    SetButtonLabel(BtnSysShieldAllBadge(),    i18n::Tr("gui.sys.style.shield.badge"));
    if (BtnSysShieldAllDot())      SetButtonLabel(BtnSysShieldAllDot(),      i18n::Tr("gui.sys.style.shield.dot"));
    if (LblSysShieldCustomIco())   LblSysShieldCustomIco().Text(W2H(i18n::Tr("gui.sys.custom_ico.lbl")));
    if (TxtSysShieldCustomIco())   TxtSysShieldCustomIco().PlaceholderText(W2H(i18n::Tr("gui.sys.custom_ico.placeholder")));
    if (BtnSysShieldBrowseIco())   SetButtonLabel(BtnSysShieldBrowseIco(),   i18n::Tr("gui.sys.custom_ico.browse"));

    if (LblSysIconsFootnote())     LblSysIconsFootnote().Text(W2H(i18n::Tr("gui.sys.footnote")));
    if (BtnSysSaveApply())         SetButtonLabel(BtnSysSaveApply(),         i18n::Tr("gui.sys.btn.save_apply"));
    if (BtnSysApplyRestartExp())   SetButtonLabel(BtnSysApplyRestartExp(),   i18n::Tr("gui.sys.btn.apply_restart_exp"));
    if (BtnSysResetDefault())      SetButtonLabel(BtnSysResetDefault(),      i18n::Tr("gui.sys.btn.reset_default"));
    PopulateSystemIconCombos();
    UpdateSystemIconsStatusLine();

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

    // Page 3 Diag labels (Connected Sub-Tabs: Logs | Performance | EBDT | Unhinted | Symbol Fonts | Other Caches)
    if (LblDiagTabLogs())       LblDiagTabLogs().Text      (W2H(i18n::Tr("gui.diag.tab.logs")));
    if (LblDiagTabPerf())       LblDiagTabPerf().Text      (W2H(i18n::Tr("gui.diag.tab.perf")));
    if (LblDiagTabEbdt())       LblDiagTabEbdt().Text      (W2H(i18n::Tr("gui.nav.ebdt")));
    if (LblDiagTabUnhint())     LblDiagTabUnhint().Text    (W2H(i18n::Tr("gui.diag.tab.unhint")));
    if (LblDiagTabSymbols())    LblDiagTabSymbols().Text   (W2H(i18n::Tr("gui.diag.tab.symbols")));
    if (LblDiagTabOtherCache()) LblDiagTabOtherCache().Text(W2H(i18n::Tr("gui.diag.tab.other_cache")));
    if (BtnDiagTabLogs())       ToolTipService::SetToolTip(BtnDiagTabLogs(),       box_value(W2H(i18n::Tr("gui.diag.tab.logs"))));
    if (BtnDiagTabPerf())       ToolTipService::SetToolTip(BtnDiagTabPerf(),       box_value(W2H(i18n::Tr("gui.diag.tab.perf"))));
    if (BtnDiagTabEbdt())       ToolTipService::SetToolTip(BtnDiagTabEbdt(),       box_value(W2H(i18n::Tr("gui.nav.ebdt"))));
    if (BtnDiagTabUnhint())     ToolTipService::SetToolTip(BtnDiagTabUnhint(),     box_value(W2H(i18n::Tr("gui.diag.tab.unhint"))));
    if (BtnDiagTabSymbols())    ToolTipService::SetToolTip(BtnDiagTabSymbols(),    box_value(W2H(i18n::Tr("gui.diag.tab.symbols"))));
    if (BtnDiagTabOtherCache()) ToolTipService::SetToolTip(BtnDiagTabOtherCache(), box_value(W2H(i18n::Tr("gui.diag.tab.other_cache"))));
    if (BtnCacheRefresh())      SetButtonLabel(BtnCacheRefresh(), i18n::Tr("gui.cache.btn.refresh"));
    if (BtnCacheOpenDir())      SetButtonLabel(BtnCacheOpenDir(), i18n::Tr("gui.cache.btn.open_dir"));
    if (BtnCacheClear())        SetButtonLabel(BtnCacheClear(),   i18n::Tr("gui.cache.btn.clear"));
    if (ColCacheCategory())     ColCacheCategory().Text   (W2H(i18n::Tr("gui.cache.col.category")));
    if (ColCacheName())         ColCacheName().Text       (W2H(i18n::Tr("gui.cache.col.name")));
    if (ColCacheSize())         ColCacheSize().Text       (W2H(i18n::Tr("gui.cache.col.size")));
    if (ColCacheModified())     ColCacheModified().Text   (W2H(i18n::Tr("gui.cache.col.modified")));
    if (ColCachePath())         ColCachePath().Text       (W2H(i18n::Tr("gui.cache.col.path")));
    if (LblGenericCacheEmpty()) LblGenericCacheEmpty().Text(W2H(i18n::Tr("gui.cache.empty")));
    if (LblCacheDetailHdr())    LblCacheDetailHdr().Text  (W2H(i18n::Tr("gui.ebdt.detail_hdr")));
    if (LblPerfBannerTitle()) LblPerfBannerTitle().Text(W2H(i18n::Tr("gui.perf.banner.title")));
    if (LblPerfBannerSub())   LblPerfBannerSub().Text  (W2H(i18n::Tr("gui.perf.banner.sub")));
    if (BtnPerfRefreshNow())  SetButtonLabel(BtnPerfRefreshNow(), i18n::Tr("gui.perf.btn.refresh"));
    if (LblPerfSpecsTitle())  LblPerfSpecsTitle().Text (W2H(i18n::Tr("gui.perf.specs.title")));
    if (LblPerfSpecCpuKey())  LblPerfSpecCpuKey().Text (W2H(i18n::Tr("gui.perf.specs.cpu")));
    if (LblPerfSpecGpuKey())  LblPerfSpecGpuKey().Text (W2H(i18n::Tr("gui.perf.specs.gpu")));
    if (LblPerfSpecRamKey())  LblPerfSpecRamKey().Text (W2H(i18n::Tr("gui.perf.specs.ram")));
    if (LblPerfSpecOsKey())   LblPerfSpecOsKey().Text  (W2H(i18n::Tr("gui.perf.specs.os")));
    if (LblPerfSpecDispKey()) LblPerfSpecDispKey().Text(W2H(i18n::Tr("gui.perf.specs.disp")));
    if (LblPerfSpecSaeotKey()) LblPerfSpecSaeotKey().Text(W2H(i18n::Tr("gui.perf.specs.saeot")));

    if (LblPerfMemChartTitle())   LblPerfMemChartTitle().Text  (W2H(i18n::Tr("gui.perf.chart.mem_title")));
    if (LblPerfMemLegPrimary())   LblPerfMemLegPrimary().Text  (W2H(i18n::Tr("gui.perf.chart.mem_leg_share")));
    if (LblPerfMemLegSecondary()) LblPerfMemLegSecondary().Text(W2H(i18n::Tr("gui.perf.chart.mem_leg_delta")));
    if (LblPerfMemWindow())       LblPerfMemWindow().Text      (W2H(i18n::Tr("gui.perf.chart.window_60s")));

    if (LblPerfIoChartTitle())    LblPerfIoChartTitle().Text   (W2H(i18n::Tr("gui.perf.chart.io_title")));
    if (LblPerfIoLegPrimary())    LblPerfIoLegPrimary().Text   (W2H(i18n::Tr("gui.perf.chart.io_leg_rate")));
    if (LblPerfIoLegSecondary())  LblPerfIoLegSecondary().Text (W2H(i18n::Tr("gui.perf.chart.io_leg_delta")));
    if (LblPerfIoWindow())        LblPerfIoWindow().Text       (W2H(i18n::Tr("gui.perf.chart.window_60s")));

    if (LblPerfCpuGpuChartTitle()) LblPerfCpuGpuChartTitle().Text(W2H(i18n::Tr("gui.perf.chart.cpugpu_title")));
    if (LblPerfCpuLegPrimary())    LblPerfCpuLegPrimary().Text   (W2H(i18n::Tr("gui.perf.chart.cpu_leg")));
    if (LblPerfGpuLegSecondary())  LblPerfGpuLegSecondary().Text (W2H(i18n::Tr("gui.perf.chart.gpu_leg")));
    if (LblPerfCpuGpuWindow())     LblPerfCpuGpuWindow().Text    (W2H(i18n::Tr("gui.perf.chart.window_60s")));

    if (LblPerfProcsTitle())  LblPerfProcsTitle().Text (W2H(i18n::Tr("gui.perf.procs.title")));
    if (LblPerfProcsSub())    LblPerfProcsSub().Text   (W2H(i18n::Tr("gui.perf.procs.sub")));
    if (TxtPerfProcSearch())  TxtPerfProcSearch().PlaceholderText(W2H(i18n::Tr("gui.perf.procs.search_placeholder")));
    if (ColPerfProcName())    ColPerfProcName().Text   (W2H(i18n::Tr("gui.perf.procs.col_proc")));
    if (ColPerfProcPid())     ColPerfProcPid().Text    (W2H(i18n::Tr("gui.perf.procs.col_pid")));
    if (ColPerfProcArch())    ColPerfProcArch().Text   (W2H(i18n::Tr("gui.perf.procs.col_arch")));
    if (ColPerfProcMode())    ColPerfProcMode().Text   (W2H(i18n::Tr("gui.perf.procs.col_mode")));
    if (ColPerfProcCpu())     ColPerfProcCpu().Text    (W2H(i18n::Tr("gui.perf.procs.col_cpu")));
    if (ColPerfProcGpu())     ColPerfProcGpu().Text    (W2H(i18n::Tr("gui.perf.procs.col_gpu")));
    if (ColPerfProcMem())     ColPerfProcMem().Text    (W2H(i18n::Tr("gui.perf.procs.col_mem")));
    if (ColPerfProcIo())      ColPerfProcIo().Text     (W2H(i18n::Tr("gui.perf.procs.col_io")));
    if (ColPerfProcTitle())   ColPerfProcTitle().Text  (W2H(i18n::Tr("gui.perf.procs.col_title")));
    UpdatePerfControlUi();

    SetButtonLabel(BtnDiagOpenErr(), i18n::Tr("gui.diag.btn_open_err"));
    SetButtonLabel(BtnDiagOpenDir(), i18n::Tr("gui.diag.btn_open_dir"));
    SetButtonLabel(BtnDiagCopy(),    i18n::Tr("gui.diag.btn_copy"));
    SetButtonLabel(BtnDiagRefresh(), i18n::Tr("gui.diag.btn_refresh"));
    SetButtonLabel(BtnDiagClear(),   i18n::Tr("gui.diag.btn_clear"));
    SetToggleHeader(ToggleTraceLog(), i18n::Tr("gui.chk.trace_log"));
    if (ToggleErrorNotifications()) SetToggleHeader(ToggleErrorNotifications(), i18n::Tr("gui.chk.error_notifications"));
    ColDiagTime().Text      (W2H(i18n::Tr("gui.diag.col_time")));
    ColDiagLevel().Text     (W2H(i18n::Tr("gui.diag.col_level")));
    ColDiagProc().Text      (W2H(i18n::Tr("gui.diag.col_proc")));
    ColDiagStage().Text     (W2H(i18n::Tr("gui.diag.col_event")));
    ColDiagCode().Text      (W2H(i18n::Tr("gui.diag.col_code")));
    ColDiagSummary().Text   (W2H(i18n::Tr("gui.diag.col_summary")));
    LblDiagDetailHdr().Text (W2H(i18n::Tr("gui.diag.detail_hdr")));
    if (DiagSplitter()) {
        ToolTipService::SetToolTip(DiagSplitter(), box_value(W2H(i18n::Tr("gui.diag.tip_splitter"))));
    }
    UpdateDiagPaneButtonsUi(m_diagCanSideBySide);

    // Page 5 General (Updates + Appearance + Developer Info + User Terms) labels
    LblUpdChannelHdr().Text(W2H(i18n::Tr("gui.lbl.update_channel")));
    LblUpdChannelDesc().Text(W2H(i18n::Tr("gui.upd.channel_desc")));
    SetButtonLabel(BtnUpgradeNow(),      i18n::Tr("gui.upd.btn_upgrade"));
    SetButtonLabel(BtnRecheckUpdates(),  i18n::Tr("gui.upd.btn_recheck"));
    SetButtonLabel(BtnOpenReleasePage(), i18n::Tr("gui.upd.btn_release"));

    LblGenAppearanceHdr().Text(W2H(i18n::Tr("gui.sec.appearance")));
    LblLang().Text            (W2H(i18n::Tr("gui.lbl.language")));
    LblTheme().Text           (W2H(i18n::Tr("gui.lbl.theme")));
    SetToggleHeader(ToggleApplyToTray(), i18n::Tr("gui.chk.apply_to_tray"));

    if (LblNavSnake())           LblNavSnake().Text(W2H(i18n::Tr("gui.nav.snake")));
    if (LblGenSnakeTitle())      LblGenSnakeTitle().Text(W2H(i18n::Tr("gui.snake.highscores.title")));
    if (BtnGenSnakeChallenge())  SetButtonLabel(BtnGenSnakeChallenge(), i18n::Tr("gui.snake.btn.challenge"));
    if (LblGenSnakeEmpty())      LblGenSnakeEmpty().Text(W2H(i18n::Tr("gui.snake.highscores.empty")));
    if (LblSnakePageTitle())     LblSnakePageTitle().Text(W2H(i18n::Tr("gui.snake.page.title")));
    if (LblSnakePageDesc())      LblSnakePageDesc().Text(W2H(i18n::Tr("gui.snake.page.desc")));
    if (LblSnakeControlsHint())  LblSnakeControlsHint().Text(W2H(i18n::Tr("gui.snake.controls_hint")));
    if (BtnSnakeRestart())       SetButtonLabel(BtnSnakeRestart(), i18n::Tr("gui.snake.btn.restart"));
    if (BtnSnakeQuit())          SetButtonLabel(BtnSnakeQuit(), i18n::Tr("gui.snake.btn.quit"));
    if (BtnSnakeOverlayQuit())   SetButtonLabel(BtnSnakeOverlayQuit(), i18n::Tr("gui.snake.btn.quit"));
    if (LblSnakeOverlayRecord()) LblSnakeOverlayRecord().Text(W2H(i18n::Tr("gui.snake.overlay.new_record")));
    RenderSnakeHighScoresListUi();
    UpdateSnakeHudAndOverlayUi();

    if (LblGenDevTitle())        LblGenDevTitle().Text       (W2H(i18n::Tr("gui.gen.dev.title")));
    if (LblGenDevSubtitle())     LblGenDevSubtitle().Text    (W2H(i18n::Tr("gui.gen.dev.subtitle")));
    if (LblGenDevAuthorKey())    LblGenDevAuthorKey().Text   (W2H(i18n::Tr("gui.gen.dev.lbl_author")));
    if (LblGenDevCopyrightKey()) LblGenDevCopyrightKey().Text(W2H(i18n::Tr("gui.gen.dev.lbl_copyright")));
    if (LblGenDevCopyrightVal()) LblGenDevCopyrightVal().Text(W2H(kAppCopyrightDisplayW));
    if (LblGenDevLicenseKey())   LblGenDevLicenseKey().Text  (W2H(i18n::Tr("gui.gen.dev.lbl_license")));
    if (LblGenDevLicenseVal())   LblGenDevLicenseVal().Text  (W2H(i18n::Tr("gui.gen.dev.val_license")));
    if (LblGenDevRepoKey())      LblGenDevRepoKey().Text     (W2H(i18n::Tr("gui.gen.dev.lbl_repo")));
    if (LblGenDevWebKey())       LblGenDevWebKey().Text      (W2H(i18n::Tr("gui.gen.dev.lbl_website")));
    if (LblGenDevBuildKey())     LblGenDevBuildKey().Text    (W2H(i18n::Tr("gui.gen.dev.lbl_build")));
    if (LblGenDevUiKey())        LblGenDevUiKey().Text       (W2H(i18n::Tr("gui.gen.dev.lbl_ui_stack")));
    if (LblGenDevEngineKey())    LblGenDevEngineKey().Text   (W2H(i18n::Tr("gui.gen.dev.lbl_engine")));
    if (LblGenDevPipeKey())      LblGenDevPipeKey().Text     (W2H(i18n::Tr("gui.gen.dev.lbl_pipeline")));
    if (LblGenFooterCopyright()) LblGenFooterCopyright().Text(W2H(std::wstring(kAppCopyrightDisplayW) + L" · MIT License · Portions © 2024 The FreeType Project"));
    if (BtnGenOpenGithub())    SetButtonLabel(BtnGenOpenGithub(),  i18n::Tr("gui.gen.dev.btn_github"));
    if (BtnGenOpenWebsite())   SetButtonLabel(BtnGenOpenWebsite(), i18n::Tr("gui.gen.dev.btn_website"));
    if (BtnGenOpenIssues())    SetButtonLabel(BtnGenOpenIssues(),  i18n::Tr("gui.gen.dev.btn_issues"));
    if (BtnGenCopyDevInfo())   SetButtonLabel(BtnGenCopyDevInfo(), i18n::Tr("gui.gen.dev.btn_copy"));

    SetButtonLabel(BtnCopyTerms(), i18n::Tr("gui.terms.btn_copy"));

    m_syncingUi = false;

    SyncControlsFromEditingConfig();
    SyncCompatExclusionsFromBackend(false);
    SyncFontSubFromBackend(false);
    SyncMacInputFromBackend(false);
    SyncCachedUpdateFromBackend();
    RefreshHeroAndBadges();
    RefreshLivePreviewBitmap(true);
    if (m_currentPage == UiNavPage::FontSubstitution) {
        UpdateFontSubTabChrome();
        UpdateFontSubRebootBanner();
        RefreshFontSubPriorityAndPreviews();
        RebuildFontSubRuleList();
    }
    if (m_currentPage == UiNavPage::MacInput) {
        UpdateMacInputTabChrome();
        RefreshMacIdeBridgeStatusPanels();
        RefreshMacInputShortcutTilesUi();
        UpdateMacCompatSummaryAndBadge();
        if (m_macInputActiveTab == 2) {
            RebuildMacCompatUserLists();
            ApplyMacCompatSearchFilter();
        }
        UpdateMacInputSaveStatusLine();
    }
    if (m_currentPage == UiNavPage::Diagnostics) {
        UpdateDiagTabChrome();
        PopulateDiagList();
        if (m_diagActiveTab == 0) {
            ApplyDiagSplitLayout();
        } else if (m_diagActiveTab == 1) {
            if (m_perfSpecsLoaded) ApplyPerfSpecsToUi();
            if (m_perfHasSnapshot) ApplyPerfSnapshotToUi();
        } else if (m_diagActiveTab == 2) {
            PopulateEbdtList();
        } else {
            PopulateGenericCacheTab(m_genericCacheKind);
        }
    }
    if (m_currentPage == UiNavPage::General) {
        RefreshTermsAndAbout();
        SyncUpdatePageUi();
    }
}

void MainWindow::RefreshFromBackend() {
    Title(W2H(BuildMainWindowTitle()));
    SyncControlsFromEditingConfig();
    SyncCompatExclusionsFromBackend(false);
    SyncFontSubFromBackend(false);
    SyncMacInputFromBackend(false);
    SyncSystemIconsFromBackend(false);
    SyncCachedUpdateFromBackend();
    RefreshHeroAndBadges();
    RefreshLivePreviewBitmap(true);
    if (m_currentPage == UiNavPage::FontSubstitution) {
        UpdateFontSubRebootBanner();
        UpdateAllCommonStylePreviews();
        UpdateFontSubSaveStatusLine();
    }
    if (m_currentPage == UiNavPage::MacInput) {
        UpdateMacInputTabChrome();
        RefreshMacIdeBridgeStatusPanels();
        RefreshMacInputShortcutTilesUi();
        UpdateMacCompatSummaryAndBadge();
        if (m_macInputActiveTab == 2) {
            RebuildMacCompatUserLists();
            ApplyMacCompatSearchFilter();
        }
        UpdateMacInputSaveStatusLine();
    }
    if (m_currentPage == UiNavPage::SystemSettings) {
        RefreshSystemIconPreviews();
        UpdateSystemIconsStatusLine();
    }
    if (m_currentPage == UiNavPage::Diagnostics) {
        UpdateDiagTabChrome();
        PopulateDiagList();
        if (m_diagActiveTab == 0) {
            ApplyDiagSplitLayout();
        } else if (m_diagActiveTab == 1) {
            if (m_perfSpecsLoaded) ApplyPerfSpecsToUi();
            if (m_perfHasSnapshot) ApplyPerfSnapshotToUi();
        } else if (m_diagActiveTab == 2) {
            PopulateEbdtList();
        } else {
            PopulateGenericCacheTab(m_genericCacheKind);
        }
    }
    if (m_currentPage == UiNavPage::General) {
        RefreshTermsAndAbout();
        SyncUpdatePageUi();
    }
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
    if (ComboNfdRenderMode()) {
        ComboNfdRenderMode().SelectedIndex(gen.nfdRenderMode == kNfdRenderOff ? 0 : 1);
    }
    if (ComboClipboardNfdMode()) {
        ComboClipboardNfdMode().SelectedIndex(static_cast<int>(std::min<uint32_t>(static_cast<uint32_t>(gen.clipboardNfdMode), 2u)));
    }
    InitNfdBidirectionalTestIfNeeded();
    ComboUpdateChannel().SelectedIndex(gen.updateChannel == kUpdateChannelBeta ? 1 : 0);

    if (!m_diagLayoutLoadedFromBe) {
        m_diagDetailRatio        = NormalizeDiagDetailRatio(gen.diagDetailRatio);
        m_diagSideBySide         = gen.diagSideBySide;
        m_diagLayoutLoadedFromBe = true;
    }

    const bool isLcd     = IsLcdRenderMode(cfg.renderMode);
    const bool isAliased = (cfg.renderMode == kRenderModeAliasedMono);
    ComboLcdFilter().IsEnabled(isLcd);
    ComboSubpixel().IsEnabled(!isAliased);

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

    UpdateOpticalTuningLockUi();
    UpdateNfdTestMetaUi();

    ToggleColorEmoji().IsOn(cfg.enableColorEmoji != 0);
    ToggleTitlebarEmoji().IsOn(cfg.enableTitlebarEmoji != 0);
    ToggleIgnoreEbdt().IsOn(cfg.ignoreEmbeddedBitmaps != 0);
    ToggleAutoGdiScaling().IsOn(gen.autoGdiScaling);
    ToggleApplyToTray().IsOn(gen.applyToTray);
    ToggleTraceLog().IsOn(gen.enableTraceLog);
    if (ToggleErrorNotifications()) ToggleErrorNotifications().IsOn(gen.enableErrorNotifications);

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

    // Intuitive iOS/Android toggle switch in TitleBar
    RefreshTitleBarToggleSwitch();
    ScheduleTitleBarPassthroughUpdate();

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

    // Titlebar Outline-Only Administrator Shield Indicator (colored with Windows system Accent Color)
    {
        const bool isAdmin = IsCurrentProcessElevated() || GetLaunchConfig().demoShowcase;
        if (isAdmin) {
            const Color accent = QueryWindowsSystemAccentForSurface(dark);
            if (TitlePrivShieldOutline()) {
                TitlePrivShieldOutline().Stroke(SolidColorBrush(accent));
                TitlePrivShieldOutline().Visibility(Visibility::Visible);
            }
            if (TitlePrivUserWarnIcon()) {
                TitlePrivUserWarnIcon().Visibility(Visibility::Collapsed);
            }
        } else {
            ToneBrushes privTb = GetToneBrushes(L"Amber", dark);
            if (TitlePrivShieldOutline()) {
                TitlePrivShieldOutline().Visibility(Visibility::Collapsed);
            }
            if (TitlePrivUserWarnIcon()) {
                TitlePrivUserWarnIcon().Foreground(privTb.title);
                TitlePrivUserWarnIcon().Visibility(Visibility::Visible);
            }
        }
        const std::wstring privTip = i18n::Tr(isAdmin ? "gui.priv.admin_tip" : "gui.priv.user_tip");
        if (LblNavPrivState()) {
            LblNavPrivState().Text(W2H(i18n::Tr(isAdmin ? "tray.priv.admin" : "tray.priv.user")));
        }
        ToolTipService::SetToolTip(TitlePrivPill(), box_value(W2H(privTip)));
        winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(TitlePrivPill(), W2H(privTip));
    }

    RefreshTitleBarToggleSwitch();
    UpdateFontSubRebootBanner();
    ScheduleTitleBarPassthroughUpdate();

    // Official install status line
    DWORD svcPid = (Backend().shared.IsValid() && Backend().shared.Get()->servicePid > 0)
        ? static_cast<DWORD>(Backend().shared.Get()->servicePid) : 0;
    const SaeotInstallStatus instSt = QuerySaeotInstallStatus(svcPid);
    std::wstring instLine;
    if (GetLaunchConfig().demoShowcase) {
        instLine = i18n::TrFmt("gui.install.verified", GetDefaultOfficialInstallDir().c_str());
    } else if (instSt.runningFromInstalledPath && instSt.serviceFromInstalledPath) {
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
    bool updSwitch = false;
    std::wstring updVer, updTag;
    {
        std::lock_guard<std::mutex> lock(Backend().updateMutex);
        if (Backend().hasCachedUpdate && Backend().cachedUpdate.ok &&
            Backend().cachedUpdate.channel == Backend().generalSettings.updateChannel &&
            Backend().cachedUpdate.updateAvailable) {
            updAvail = true;
            updSwitch = Backend().cachedUpdate.isChannelSwitch;
            updVer = Backend().cachedUpdate.latestVersion;
            updTag = Backend().cachedUpdate.latestTag;
        }
    }
    m_generalUpdateAvail = updAvail;
    if (updAvail) {
        const std::wstring tipTag = !updTag.empty() ? updTag : (L"v" + updVer);
        const std::wstring tipTxt = i18n::TrFmt("gui.nav.updates_tip_avail", tipTag.c_str());
        if (NavItemGeneral()) {
            ToolTipService::SetToolTip(NavItemGeneral(), box_value(W2H(tipTxt)));
            winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(
                NavItemGeneral(), W2H(i18n::Tr("gui.nav.general") + L" — " + tipTxt));
        }
        SetButtonLabel(BtnHeroUpdateShortcut(), i18n::TrFmt(updSwitch ? "gui.upd.btn_switch_short" : "gui.upd.btn_avail", updVer.c_str()));
        BtnHeroUpdateShortcut().Visibility(Visibility::Visible);
    } else {
        if (NavItemGeneral()) {
            const std::wstring genName = i18n::Tr("gui.nav.general");
            ToolTipService::SetToolTip(NavItemGeneral(), box_value(W2H(genName)));
            winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(NavItemGeneral(), W2H(genName));
        }
        BtnHeroUpdateShortcut().Visibility(Visibility::Collapsed);
    }
    UpdateNavPaneFooterAndBadges();
}

void MainWindow::RefreshLivePreviewBitmap(bool forceRedraw) {
    double logicalW = PreviewFrame().ActualWidth();
    double logicalH = PreviewFrame().ActualHeight();
    if (logicalW < 200.0) logicalW = 760.0;
    if (logicalH < 80.0)  logicalH = 186.0;

    float scale = 1.0f;
    if (auto xr = RootGrid().XamlRoot()) {
        scale = static_cast<float>(xr.RasterizationScale());
    } else if (m_hwnd) {
        UINT dpi = GetDpiForWindow(m_hwnd);
        if (dpi > 0) scale = static_cast<float>(dpi) / 96.0f;
    }
    if (scale < 0.75f) scale = 1.0f;

    const int pxW = std::clamp(static_cast<int>(std::lround(logicalW * scale)), 320, 3840);
    const int pxH = std::clamp(static_cast<int>(std::lround(logicalH * scale)), 120, 900);

    if (!forceRedraw && pxW == m_lastPrevW && pxH == m_lastPrevH && std::fabs(scale - m_lastPrevScale) < 0.01f) {
        return;
    }

    m_lastPrevW = pxW;
    m_lastPrevH = pxH;
    m_lastPrevScale = scale;

    if (!m_previewControlsInited) {
        m_previewOpts.text = GetDefaultLivePreviewText();
    }
    RenderSplitPreviewBGRA(pxW, pxH, scale, m_previewOpts, m_previewBgra);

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

void MainWindow::SetOpticalTuningEditUnlocked(bool unlocked) {
    m_tuningEditUnlocked = unlocked;
    UpdateOpticalTuningLockUi();
}

void MainWindow::UpdateOpticalTuningLockUi() {
    if (!SliderStem() || !SliderGamma() || !SliderContrast() || !SliderDarkContrast()) return;

    const bool unlocked  = m_tuningEditUnlocked;
    const bool isAliased = (Backend().editingCfg.renderMode == kRenderModeAliasedMono);
    const bool dark      = Backend().uiDarkMode;

    SliderStem().IsEnabled(unlocked && !isAliased);
    SliderGamma().IsEnabled(unlocked);
    SliderContrast().IsEnabled(unlocked);
    SliderDarkContrast().IsEnabled(unlocked);

    if (CardTuningStem())         CardTuningStem().Opacity((unlocked && !isAliased) ? 1.0 : 0.60);
    if (CardTuningGamma())        CardTuningGamma().Opacity(unlocked ? 1.0 : 0.60);
    if (CardTuningContrast())     CardTuningContrast().Opacity(unlocked ? 1.0 : 0.60);
    if (CardTuningDarkContrast()) CardTuningDarkContrast().Opacity(unlocked ? 1.0 : 0.60);

    const ToneBrushes noticeTb = GetToneBrushes(unlocked ? L"Emerald" : L"Amber", dark);
    if (BorderTuningLockNotice() && LblTuningLockNotice()) {
        BorderTuningLockNotice().Background(noticeTb.bg);
        BorderTuningLockNotice().BorderBrush(noticeTb.border);
        LblTuningLockNotice().Foreground(noticeTb.title);
        LblTuningLockNotice().Text(W2H(i18n::Tr(
            unlocked ? "gui.tuning.lock_notice_unlocked" : "gui.tuning.lock_notice_locked")));
    }
    if (IconTuningLockNotice()) {
        IconTuningLockNotice().Glyph(unlocked ? L"\xE785" : L"\xE72E");
        IconTuningLockNotice().Foreground(noticeTb.title);
    }
    if (BtnTuningEdit()) {
        SetButtonLabel(BtnTuningEdit(), i18n::Tr(unlocked ? "gui.tuning.btn_lock" : "gui.tuning.btn_edit"));
        const ToneBrushes btnTb = GetToneBrushes(unlocked ? L"Slate" : L"Blue", dark);
        BtnTuningEdit().Background(btnTb.bg);
        BtnTuningEdit().BorderBrush(btnTb.border);
        BtnTuningEdit().Foreground(btnTb.title);
    }
}

void MainWindow::OnTuningEditClick(IInspectable const&, RoutedEventArgs const&) {
    SetOpticalTuningEditUnlocked(!m_tuningEditUnlocked);
}

void MainWindow::OnSliderValueChanged(IInspectable const&, RangeBaseValueChangedEventArgs const&) {
    if (m_syncingUi || !m_tuningEditUnlocked || !SliderStem() || !SliderGamma() || !SliderContrast() || !SliderDarkContrast()) return;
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

void MainWindow::OnAutoGdiScalingToggled(IInspectable const&, RoutedEventArgs const&) {
    if (m_syncingUi) return;
    ActionChangeAutoGdiScaling(ToggleAutoGdiScaling().IsOn());
}

void MainWindow::InitNfdBidirectionalTestIfNeeded() {
    if (m_nfdTestInitialized || !TxtNfdTestNfc() || !TxtNfdTestNfd()) return;
    m_nfdTestInitialized = true;
    const std::wstring defaultNfc = L"\xD55C\xAE00 \x00B7 \x304C \x00B7 \x00E9 \x00B7 \x1EAD";
    std::wstring defaultNfd;
    if (!DecomposeNfcToNfd(defaultNfc, defaultNfd)) {
        defaultNfd = L"\x1112\x1161\x11AB\x1100\x1173\x11AF \x00B7 \x304B\x3099 \x00B7 e\x0301 \x00B7 a\x0302\x0323";
    }
    m_syncingNfdTest = true;
    TxtNfdTestNfc().Text(W2H(defaultNfc));
    TxtNfdTestNfd().Text(W2H(defaultNfd));
    m_syncingNfdTest = false;
    UpdateNfdTestMetadata(defaultNfc, defaultNfd);
}

void MainWindow::UpdateNfdTestMetadata(const std::wstring& nfcText, const std::wstring& nfdText) {
    size_t nfdClusters = 0;
    if (!nfdText.empty()) {
        std::wstring tmpNfc;
        NormalizeStringNfdToNfc(nfdText, tmpNfc, &nfdClusters);
    }

    if (LblNfdTestNfcMeta()) {
        LblNfdTestNfcMeta().Text(W2H(i18n::TrFmt("gui.nfd.test.meta_nfc", nfcText.size())));
    }
    if (LblNfdTestNfdMeta()) {
        LblNfdTestNfdMeta().Text(W2H(i18n::TrFmt("gui.nfd.test.meta_nfd", nfdText.size(), nfdClusters)));
    }
    if (LblNfdTestNfcHex()) {
        LblNfdTestNfcHex().Text(W2H(FormatCodepointsHex(nfcText, 22u)));
    }
    if (LblNfdTestNfdHex()) {
        LblNfdTestNfdHex().Text(W2H(FormatCodepointsHex(nfdText, 26u)));
    }
}

void MainWindow::UpdateNfdTestMetaUi() {
    if (m_nfdTestInitialized && TxtNfdTestNfc() && TxtNfdTestNfd()) {
        const std::wstring curNfc(TxtNfdTestNfc().Text().c_str());
        const std::wstring curNfd(TxtNfdTestNfd().Text().c_str());
        UpdateNfdTestMetadata(curNfc, curNfd);
    }
}

void MainWindow::OnNfdRenderModeChanged(IInspectable const&, SelectionChangedEventArgs const&) {
    if (m_syncingUi) return;
    int idx = ComboNfdRenderMode().SelectedIndex();
    if (idx < 0 || idx > 1) return;
    ActionChangeNfdRenderMode(idx == 0 ? kNfdRenderOff : kNfdRenderNfcOnly);
}

void MainWindow::OnClipboardNfdModeChanged(IInspectable const&, SelectionChangedEventArgs const&) {
    if (m_syncingUi) return;
    int idx = ComboClipboardNfdMode().SelectedIndex();
    if (idx < 0 || idx > 2) return;
    ActionChangeClipboardNfdMode(static_cast<SaeotClipboardNfdMode>(idx));
}

void MainWindow::OnNfdTestNfcTextChanged(IInspectable const&, TextChangedEventArgs const&) {
    if (m_syncingNfdTest || !TxtNfdTestNfc() || !TxtNfdTestNfd()) return;
    const std::wstring nfcText(TxtNfdTestNfc().Text().c_str());
    std::wstring nfdText;
    if (!DecomposeNfcToNfd(nfcText, nfdText)) {
        nfdText = nfcText;
    }
    m_syncingNfdTest = true;
    TxtNfdTestNfd().Text(W2H(nfdText));
    m_syncingNfdTest = false;
    UpdateNfdTestMetadata(nfcText, nfdText);
}

void MainWindow::OnNfdTestNfdTextChanged(IInspectable const&, TextChangedEventArgs const&) {
    if (m_syncingNfdTest || !TxtNfdTestNfc() || !TxtNfdTestNfd()) return;
    const std::wstring nfdText(TxtNfdTestNfd().Text().c_str());
    std::wstring nfcText;
    if (!NormalizeStringNfdToNfc(nfdText, nfcText)) {
        nfcText = nfdText;
    }
    m_syncingNfdTest = true;
    TxtNfdTestNfc().Text(W2H(nfcText));
    m_syncingNfdTest = false;
    UpdateNfdTestMetadata(nfcText, nfdText);
}

void MainWindow::OnNfdSamplePresetClick(IInspectable const& sender, RoutedEventArgs const&) {
    if (!TxtNfdTestNfc() || !TxtNfdTestNfd()) return;
    std::wstring tag;
    if (auto fe = sender.try_as<FrameworkElement>()) {
        if (auto tv = fe.Tag()) {
            tag = unbox_value_or<hstring>(tv, L"").c_str();
        }
    }

    std::wstring nfcText;
    std::wstring nfdText;
    if (tag == L"ko") {
        nfcText = L"\xD55C\xAE00 \xC0C8\xC637 \xD14C\xC2A4\xD2B8";
        if (!DecomposeNfcToNfd(nfcText, nfdText)) nfdText = nfcText;
    } else if (tag == L"ja") {
        nfcText = L"\x304C\x304E\x3050\x3052\x3054 \x00B7 \x3071\x3074\x3077\x307A\x307D";
        if (!DecomposeNfcToNfd(nfcText, nfdText)) nfdText = nfcText;
    } else if (tag == L"eu") {
        nfcText = L"Ti\u1EBFng Vi\u1EC7t \u00B7 Caf\u00E9 \u00B7 \u00DCber";
        if (!DecomposeNfcToNfd(nfcText, nfdText)) nfdText = nfcText;
    } else if (tag == L"mix") {
        // Deliberate mix of native NFC + genuine NFD so users see indicators ONLY on NFD characters!
        nfdText = L"NFC \xD55C\xAE00  |  NFD \x1112\x1161\x11AB\x1100\x1173\x11AF \x304B\x3099 e\x0301";
        if (!NormalizeStringNfdToNfc(nfdText, nfcText)) nfcText = nfdText;
    } else {
        nfcText = L"\xD55C\xAE00 \x00B7 \x304C \x00B7 \x00E9 \x00B7 \x1EAD";
        if (!DecomposeNfcToNfd(nfcText, nfdText)) nfdText = nfcText;
    }

    m_syncingNfdTest = true;
    TxtNfdTestNfc().Text(W2H(nfcText));
    TxtNfdTestNfd().Text(W2H(nfdText));
    m_syncingNfdTest = false;
    UpdateNfdTestMetadata(nfcText, nfdText);
}

void MainWindow::ShowAppAaFeedback(const std::wstring& msg, const wchar_t* tone) {
    if (!BorderAppAaFeedback() || !LblAppAaFeedback()) return;
    if (msg.empty()) {
        BorderAppAaFeedback().Visibility(Visibility::Collapsed);
        return;
    }
    const ToneBrushes tb = GetToneBrushes(tone, Backend().uiDarkMode);
    BorderAppAaFeedback().Background(tb.bg);
    BorderAppAaFeedback().BorderBrush(tb.border);
    LblAppAaFeedback().Foreground(tb.title);
    LblAppAaFeedback().Text(W2H(msg));
    BorderAppAaFeedback().Visibility(Visibility::Visible);
}

void MainWindow::RefreshAppAaStatusList(bool rescan) {
    if (!PanelAppAaRows()) return;
    if (rescan || !m_appAaScanned) {
        m_appAaEntries = DiscoverAppAaStatuses();
        m_appAaScanned = true;
    }

    const bool dark = Backend().uiDarkMode;
    const ToneBrushes emeraldTb = GetToneBrushes(L"Emerald", dark);
    const ToneBrushes amberTb   = GetToneBrushes(L"Amber", dark);
    const ToneBrushes blueTb    = GetToneBrushes(L"Blue", dark);
    const ToneBrushes slateTb   = GetToneBrushes(L"Slate", dark);
    const SolidColorBrush rowBg     = dark ? MakeBrush(32, 34, 40)     : MakeBrush(248, 250, 252);
    const SolidColorBrush rowBorder = dark ? MakeBrush(56, 60, 70)     : MakeBrush(226, 232, 240);
    const SolidColorBrush mutedFg   = dark ? MakeBrush(148, 163, 184)  : MakeBrush(100, 116, 139);

    size_t grayCount = 0;
    size_t nonGrayCount = 0;
    size_t modifiedCount = 0;
    for (const auto& e : m_appAaEntries) {
        if (e.currentMode == AppAaMode::Grayscale) ++grayCount;
        else ++nonGrayCount;
        if (!(e.currentMode == AppAaMode::Subpixel && e.isImplicitDefault)) ++modifiedCount;
    }

    if (BadgeAppAaSummary() && LblAppAaSummary()) {
        const ToneBrushes& sumTb = m_appAaEntries.empty()
            ? slateTb
            : ((grayCount == m_appAaEntries.size()) ? emeraldTb : amberTb);
        BadgeAppAaSummary().Background(sumTb.bg);
        BadgeAppAaSummary().BorderBrush(sumTb.border);
        LblAppAaSummary().Foreground(sumTb.title);
        LblAppAaSummary().Text(W2H(i18n::TrFmt("gui.app_aa.summary_fmt",
            m_appAaEntries.size(), grayCount, m_appAaEntries.size())));
    }
    if (BtnAppAaSwitchAll()) BtnAppAaSwitchAll().IsEnabled(nonGrayCount > 0);
    if (BtnAppAaRevertAll()) BtnAppAaRevertAll().IsEnabled(modifiedCount > 0);

    PanelAppAaRows().Children().Clear();
    if (m_appAaEntries.empty()) {
        if (BorderAppAaEmpty()) BorderAppAaEmpty().Visibility(Visibility::Visible);
        return;
    }
    if (BorderAppAaEmpty()) BorderAppAaEmpty().Visibility(Visibility::Collapsed);

    for (size_t idx = 0; idx < m_appAaEntries.size(); ++idx) {
        const AppAaEntry entry = m_appAaEntries[idx];

        Border rowCard;
        rowCard.CornerRadius({ 8, 8, 8, 8 });
        rowCard.BorderThickness({ 1, 1, 1, 1 });
        rowCard.Padding({ 12, 9, 12, 9 });
        rowCard.Background(rowBg);
        rowCard.BorderBrush(rowBorder);

        Grid g;
        g.ColumnSpacing(12);
        ColumnDefinition c0; c0.Width(GridLength{ 1.0, GridUnitType::Star });
        ColumnDefinition c1; c1.Width(GridLength{ 1.0, GridUnitType::Auto });
        g.ColumnDefinitions().Append(c0);
        g.ColumnDefinitions().Append(c1);

        StackPanel left;
        left.Spacing(3);
        left.VerticalAlignment(VerticalAlignment::Center);

        winrt::SaeotWinUI::WrapPanel titleWrap;
        titleWrap.HorizontalSpacing(8);
        titleWrap.VerticalSpacing(4);

        TextBlock nameTb;
        nameTb.Text(W2H(entry.displayName));
        nameTb.FontSize(12.5);
        nameTb.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        nameTb.VerticalAlignment(VerticalAlignment::Center);
        titleWrap.Children().Append(nameTb);

        // Mode pill badge
        const ToneBrushes* modeTb = &amberTb;
        std::wstring modeLabel;
        switch (entry.currentMode) {
            case AppAaMode::Grayscale:
                modeTb    = &emeraldTb;
                modeLabel = i18n::Tr("gui.app_aa.mode_gray");
                break;
            case AppAaMode::Aliased:
                modeTb    = &slateTb;
                modeLabel = i18n::Tr("gui.app_aa.mode_aliased");
                break;
            case AppAaMode::Mixed:
                modeTb    = &blueTb;
                modeLabel = i18n::Tr("gui.app_aa.mode_mixed");
                break;
            case AppAaMode::Subpixel:
            default:
                modeTb    = &amberTb;
                modeLabel = i18n::Tr(entry.isImplicitDefault ? "gui.app_aa.mode_subpixel_def" : "gui.app_aa.mode_subpixel");
                break;
        }
        Border modeBadge;
        modeBadge.CornerRadius({ 6, 6, 6, 6 });
        modeBadge.BorderThickness({ 1, 1, 1, 1 });
        modeBadge.Padding({ 7, 1, 7, 1 });
        modeBadge.Background(modeTb->bg);
        modeBadge.BorderBrush(modeTb->border);
        modeBadge.VerticalAlignment(VerticalAlignment::Center);
        TextBlock modeTbText;
        modeTbText.Text(W2H(modeLabel));
        modeTbText.FontSize(10.5);
        modeTbText.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        modeTbText.Foreground(modeTb->title);
        modeBadge.Child(modeTbText);
        titleWrap.Children().Append(modeBadge);

        // Apply timing tag (Instant vs App restart)
        TextBlock timingTb;
        timingTb.Text(W2H(i18n::Tr(entry.requiresAppRestart ? "gui.app_aa.hint_restart" : "gui.app_aa.hint_instant")));
        timingTb.FontSize(10.5);
        timingTb.Foreground(mutedFg);
        timingTb.VerticalAlignment(VerticalAlignment::Center);
        titleWrap.Children().Append(timingTb);

        left.Children().Append(titleWrap);

        TextBlock detailTb;
        detailTb.Text(W2H(entry.rawDetail + L"  ·  " + entry.configPath));
        detailTb.FontSize(11.0);
        detailTb.FontFamily(Media::FontFamily(L"Consolas"));
        detailTb.Foreground(mutedFg);
        detailTb.TextTrimming(TextTrimming::CharacterEllipsis);
        detailTb.MaxLines(1);
        ToolTipService::SetToolTip(detailTb, box_value(W2H(entry.configPath)));
        left.Children().Append(detailTb);

        Grid::SetColumn(left, 0);
        g.Children().Append(left);

        Button actBtn;
        actBtn.Padding({ 11, 5, 11, 5 });
        actBtn.MinHeight(30);
        actBtn.VerticalAlignment(VerticalAlignment::Center);
        if (entry.currentMode != AppAaMode::Grayscale) {
            SetButtonLabel(actBtn, i18n::Tr("gui.app_aa.btn_to_gray"));
            actBtn.Click([this, entry](IInspectable const&, RoutedEventArgs const&) {
                std::wstring err;
                if (SetAppAaEntryToGrayscale(entry, &err)) {
                    RefreshAppAaStatusList(true);
                    ShowAppAaFeedback(i18n::TrFmt("gui.app_aa.fb_switched_one", entry.displayName.c_str()), L"Emerald");
                } else {
                    ShowAppAaFeedback(i18n::TrFmt("gui.app_aa.fb_err", err.c_str()), L"Red");
                }
            });
        } else {
            SetButtonLabel(actBtn, i18n::Tr("gui.app_aa.btn_revert"));
            actBtn.Click([this, entry](IInspectable const&, RoutedEventArgs const&) {
                std::wstring err;
                if (RevertAppAaEntryToDefault(entry, &err)) {
                    RefreshAppAaStatusList(true);
                    ShowAppAaFeedback(i18n::TrFmt("gui.app_aa.fb_reverted_one", entry.displayName.c_str()), L"Blue");
                } else {
                    ShowAppAaFeedback(i18n::TrFmt("gui.app_aa.fb_err", err.c_str()), L"Red");
                }
            });
        }
        Grid::SetColumn(actBtn, 1);
        g.Children().Append(actBtn);

        rowCard.Child(g);
        PanelAppAaRows().Children().Append(rowCard);
    }
}

void MainWindow::OnAppAaSwitchAllClick(IInspectable const&, RoutedEventArgs const&) {
    std::wstring summary;
    const int n = SetAllDetectedAppsToGrayscale(&m_appAaEntries, &summary);
    m_appAaScanned = true;
    RefreshAppAaStatusList(false);
    if (n > 0) {
        ShowAppAaFeedback(i18n::TrFmt("gui.app_aa.fb_switched_all", n, summary.c_str()), L"Emerald");
    } else {
        ShowAppAaFeedback(i18n::Tr("gui.app_aa.fb_none_needed"), L"Slate");
    }
}

void MainWindow::OnAppAaRevertAllClick(IInspectable const&, RoutedEventArgs const&) {
    std::wstring summary;
    const int n = RevertAllDetectedAppsToDefault(&m_appAaEntries, &summary);
    m_appAaScanned = true;
    RefreshAppAaStatusList(false);
    if (n > 0) {
        ShowAppAaFeedback(i18n::TrFmt("gui.app_aa.fb_reverted_all", n, summary.c_str()), L"Blue");
    } else {
        ShowAppAaFeedback(i18n::Tr("gui.app_aa.fb_none_needed"), L"Slate");
    }
}

void MainWindow::OnAppAaRefreshClick(IInspectable const&, RoutedEventArgs const&) {
    ShowAppAaFeedback({}, L"Slate");
    RefreshAppAaStatusList(true);
}

void MainWindow::OnToggleActiveClick(IInspectable const&, RoutedEventArgs const&) {
    if (IsToggleOpInFlight()) return;
    BtnToggleActive().IsEnabled(false);
    ActionToggleActive();
    RefreshHeroAndBadges();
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

        const auto& pal = GetCurrentThemePalette(dark);
        std::wstring stTxt, verifyTxt;
        SolidColorBrush stBrush = MakeBrushRgb(pal.surface.mutedText);
        if (!f.mirrorCached || !f.mirrorValid) {
            stTxt     = i18n::Tr("gui.ebdt.st_invalid");
            verifyTxt = i18n::Tr("gui.ebdt.ver_fail");
            stBrush   = MakeBrushRgb(pal.warn.title);
        } else if (ebdtActive) {
            stTxt     = i18n::Tr("gui.ebdt.st_active");
            verifyTxt = i18n::Tr("gui.ebdt.ver_ok");
            stBrush   = MakeBrushRgb(pal.active.title);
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
void MainWindow::ShowDiagActionFeedback(const std::wstring& msg, const wchar_t* tone) {
    if (!BorderDiagActionFeedback() || !LblDiagActionFeedback()) return;
    if (msg.empty()) {
        BorderDiagActionFeedback().Visibility(Visibility::Collapsed);
        return;
    }
    const ToneBrushes tb = GetToneBrushes(tone ? tone : L"Emerald", Backend().uiDarkMode);
    BorderDiagActionFeedback().Background(tb.bg);
    BorderDiagActionFeedback().BorderBrush(tb.border);
    LblDiagActionFeedback().Foreground(tb.title);
    LblDiagActionFeedback().Text(W2H(msg));
    BorderDiagActionFeedback().Visibility(Visibility::Visible);
}

void MainWindow::UpdateDiagDetailQuickExcludeButton() {
    if (!BorderDiagQuickActionBar()) return;
    const int idx = ListDiag() ? ListDiag().SelectedIndex() : -1;
    if (idx < 0 || static_cast<size_t>(idx) >= m_diagRows.size()) {
        BorderDiagQuickActionBar().Visibility(Visibility::Collapsed);
        return;
    }
    const auto& r = m_diagRows[static_cast<size_t>(idx)];
    if (!IsActionableProcessExclusionDiagError(r)) {
        BorderDiagQuickActionBar().Visibility(Visibility::Collapsed);
        return;
    }
    const std::wstring normProc = NormalizeExclusionProcessName(r.proc);
    if (normProc.empty()) {
        BorderDiagQuickActionBar().Visibility(Visibility::Collapsed);
        return;
    }

    const bool dark         = Backend().uiDarkMode;
    const bool excludedBoth = IsProcessExcludedFromBothLists(normProc);
    const ToneBrushes tb    = GetToneBrushes(excludedBoth ? L"Emerald" : L"Blue", dark);

    BorderDiagQuickActionBar().Background(tb.bg);
    BorderDiagQuickActionBar().BorderBrush(tb.border);
    BorderDiagQuickActionBar().Visibility(Visibility::Visible);

    if (IconDiagQuickAction()) {
        IconDiagQuickAction().Glyph(excludedBoth ? L"\uE73E" : L"\uE945");
        IconDiagQuickAction().Foreground(tb.title);
    }
    if (LblDiagQuickActionTitle()) {
        LblDiagQuickActionTitle().Text(W2H(i18n::Tr("gui.diag.col_action")));
        LblDiagQuickActionTitle().Foreground(tb.title);
    }
    if (LblDiagQuickActionDesc()) {
        LblDiagQuickActionDesc().Text(W2H(i18n::TrFmt(
            excludedBoth ? "gui.diag.tip_excluded_done" : "gui.diag.tip_quick_exclude",
            normProc.c_str())));
    }

    if (excludedBoth) {
        if (BtnDiagQuickExclude()) {
            BtnDiagQuickExclude().Visibility(Visibility::Collapsed);
        }
        if (BadgeDiagActionTaken()) {
            BadgeDiagActionTaken().Background(tb.bg);
            BadgeDiagActionTaken().BorderBrush(tb.border);
            BadgeDiagActionTaken().Visibility(Visibility::Visible);
        }
        if (IconDiagActionTaken()) IconDiagActionTaken().Foreground(tb.title);
        if (LblDiagActionTaken()) {
            LblDiagActionTaken().Text(W2H(i18n::Tr("gui.diag.action_taken")));
            LblDiagActionTaken().Foreground(tb.title);
        }
    } else {
        if (BadgeDiagActionTaken()) {
            BadgeDiagActionTaken().Visibility(Visibility::Collapsed);
        }
        if (BtnDiagQuickExclude()) {
            BtnDiagQuickExclude().Visibility(Visibility::Visible);
            BtnDiagQuickExclude().IsEnabled(true);
            SetIconTextButtonLabel(
                BtnDiagQuickExclude(), L"\uE710",
                i18n::Tr("gui.diag.btn_quick_exclude"),
                i18n::TrFmt("gui.diag.tip_quick_exclude", normProc.c_str()));
        }
    }
}

void MainWindow::ExecuteDiagQuickExclude(const std::wstring& procName, const std::wstring& eventName) {
    const DiagQuickExcludeResult res = ActionQuickExcludeProcessFromDiag(procName, eventName);
    if (!res.ok) {
        ShowDiagActionFeedback(i18n::Tr("gui.diag.msg_exclude_failed"), L"Red");
        return;
    }

    // Keep Compatibility tabs & badges 100% synchronized immediately
    SyncCompatExclusionsFromBackend(true);
    SyncMacInputFromBackend(true);
    UpdateCompatSummaryAndBadge();
    UpdateMacCompatSummaryAndBadge();

    UpdateDiagDetailQuickExcludeButton();
    RefreshHeroAndBadges();

    if (res.alreadyExcludedBoth) {
        ShowDiagActionFeedback(
            i18n::TrFmt("gui.diag.msg_already_excluded", res.normProcessName.c_str()),
            L"Slate");
    } else {
        ShowDiagActionFeedback(
            i18n::TrFmt("gui.diag.msg_excluded_both", res.normProcessName.c_str()),
            L"Emerald");
    }
}

void MainWindow::PopulateDiagList() {
    const int prevSelIdx = ListDiag() ? ListDiag().SelectedIndex() : -1;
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

        const auto& diagPal = GetCurrentThemePalette(dark);
        SolidColorBrush lvlBrush = MakeBrushRgb(diagPal.warn.title);
        if (_wcsicmp(r.level.c_str(), L"FAULT") == 0 || _wcsicmp(r.level.c_str(), L"ERROR") == 0) {
            lvlBrush = MakeBrushRgb(diagPal.danger.title);
        }
        SolidColorBrush codeBrush = MakeBrushRgb(diagPal.info.title);

        DiagUserExplanation ex = ExplainDiagFailureForUser(r, i18n::GetActiveLanguageCode());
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
        const int targetSel = (prevSelIdx >= 0 && static_cast<size_t>(prevSelIdx) < m_diagRows.size()) ? prevSelIdx : 0;
        ListDiag().SelectedIndex(targetSel);
    } else {
        m_currentDiagDetail.clear();
        TxtDiagDetail().Text(W2H(i18n::Tr("gui.diag.detail_empty")));
        BtnDiagCopy().IsEnabled(false);
    }
    UpdateDiagDetailQuickExcludeButton();
    if (BadgeDiagLogCount() && LblDiagLogCount()) {
        if (!m_diagRows.empty()) {
            LblDiagLogCount().Text(W2H(std::to_wstring(m_diagRows.size())));
            BadgeDiagLogCount().Visibility(Visibility::Visible);
        } else {
            BadgeDiagLogCount().Visibility(Visibility::Collapsed);
        }
    }
}

void MainWindow::OnDiagSelectionChanged(IInspectable const&, SelectionChangedEventArgs const&) {
    int idx = ListDiag().SelectedIndex();
    if (idx < 0 || static_cast<size_t>(idx) >= m_diagRows.size()) {
        m_currentDiagDetail.clear();
        TxtDiagDetail().Text(W2H(i18n::Tr("gui.diag.detail_empty")));
        BtnDiagCopy().IsEnabled(false);
        UpdateDiagDetailQuickExcludeButton();
        return;
    }
    m_currentDiagDetail = FormatDiagDetailText(m_diagRows[static_cast<size_t>(idx)]);
    TxtDiagDetail().Text(W2H(m_currentDiagDetail));
    BtnDiagCopy().IsEnabled(true);
    UpdateDiagDetailQuickExcludeButton();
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
    AcknowledgeDiagAlert();
    PopulateDiagList();
    RefreshHeroAndBadges();
}

void MainWindow::OnDiagClearClick(IInspectable const&, RoutedEventArgs const&) {
    ShowDiagActionFeedback(L"", L"Slate");
    ActionClearDiagLogs();
    PopulateDiagList();
    RefreshHeroAndBadges();
}

void MainWindow::OnTraceLogToggled(IInspectable const&, RoutedEventArgs const&) {
    if (m_syncingUi) return;
    ActionChangeTraceLog(ToggleTraceLog().IsOn());
}

void MainWindow::OnErrorNotificationsToggled(IInspectable const&, RoutedEventArgs const&) {
    if (m_syncingUi) return;
    ActionChangeErrorNotifications(ToggleErrorNotifications().IsOn());
}

void MainWindow::OnDiagDetailQuickExcludeClick(IInspectable const&, RoutedEventArgs const&) {
    const int idx = ListDiag() ? ListDiag().SelectedIndex() : -1;
    if (idx < 0 || static_cast<size_t>(idx) >= m_diagRows.size()) return;
    const auto& r = m_diagRows[static_cast<size_t>(idx)];
    if (!IsActionableProcessExclusionDiagError(r)) return;
    ExecuteDiagQuickExclude(r.proc, r.event);
}

void MainWindow::UpdateDiagSplitterVisual() {
    if (!DiagSplitterTrack() || !DiagSplitterPill()) return;
    const bool dark   = Backend().uiDarkMode;
    const bool active = m_diagSplitterDragging;
    const bool hover  = m_diagSplitterHovered;

    const auto& pal = GetCurrentThemePalette(dark);
    if (active) {
        DiagSplitterTrack().Background(MakeBrushRgb(pal.active.dot, dark ? 36 : 28));
        DiagSplitterPill().Background(MakeBrushRgb(pal.active.dot));
    } else if (hover) {
        DiagSplitterTrack().Background(dark ? MakeBrush(255, 255, 255, 18) : MakeBrush(15, 23, 42, 16));
        DiagSplitterPill().Background(MakeBrushRgb(pal.active.dot));
    } else {
        DiagSplitterTrack().Background(SolidColorBrush(winrt::Microsoft::UI::Colors::Transparent()));
        DiagSplitterPill().Background(MakeBrushRgb(pal.slate.dot));
    }

    const double longLen  = (active || hover) ? 68.0 : 52.0;
    const double shortLen = 4.0;
    if (m_diagEffectiveSideBySide) {
        DiagSplitterPill().Width(shortLen);
        DiagSplitterPill().Height(longLen);
    } else {
        DiagSplitterPill().Width(longLen);
        DiagSplitterPill().Height(shortLen);
    }
}

void MainWindow::UpdateDiagPaneButtonsUi(bool canSideBySide) {
    m_diagCanSideBySide = canSideBySide;
    if (BtnDiagSplitOrientation()) {
        const bool showToggle = !m_diagDetailExpanded && canSideBySide;
        BtnDiagSplitOrientation().Visibility(showToggle ? Visibility::Visible : Visibility::Collapsed);
        if (m_diagSideBySide) {
            SetIconTextButtonLabel(
                BtnDiagSplitOrientation(), L"\uE90E",
                i18n::Tr("gui.diag.btn_layout_stack"),
                i18n::Tr("gui.diag.tip_layout_stack"));
        } else {
            SetIconTextButtonLabel(
                BtnDiagSplitOrientation(), L"\uE90D",
                i18n::Tr("gui.diag.btn_layout_side"),
                i18n::Tr("gui.diag.tip_layout_side"));
        }
    }
    if (BtnDiagDetailExpand()) {
        if (m_diagDetailExpanded) {
            SetIconTextButtonLabel(
                BtnDiagDetailExpand(), L"\uE73F",
                i18n::Tr("gui.diag.btn_restore"),
                i18n::Tr("gui.diag.tip_restore"));
        } else {
            SetIconTextButtonLabel(
                BtnDiagDetailExpand(), L"\uE740",
                i18n::Tr("gui.diag.btn_expand"),
                i18n::Tr("gui.diag.tip_expand"));
        }
    }
}

void MainWindow::ApplyDiagSplitLayout() {
    if (!DiagSplitGrid() || !DiagListCard() || !DiagSplitter() || !DiagDetailCard()) return;

    const double w = DiagSplitGrid().ActualWidth();
    const double h = DiagSplitGrid().ActualHeight();
    const DiagSplitLayout lay = ComputeDiagSplitLayout(
        w, h, m_diagSideBySide, m_diagDetailExpanded, m_diagDetailRatio);

    m_diagEffectiveSideBySide = lay.effectiveSideBySide;
    DiagSplitter().IsSideBySide(lay.effectiveSideBySide);

    const GridLength starLen{ 1.0, GridUnitType::Star };
    const GridLength zeroLen{ 0.0, GridUnitType::Pixel };

    if (lay.detailExpanded) {
        DiagListCard().Visibility(Visibility::Collapsed);
        DiagSplitter().Visibility(Visibility::Collapsed);
        DiagDetailCard().Visibility(Visibility::Visible);

        DiagRowList().Height(zeroLen);
        DiagRowSplit().Height(zeroLen);
        DiagRowDetail().Height(starLen);
        DiagColList().Width(starLen);
        DiagColSplit().Width(zeroLen);
        DiagColDetail().Width(zeroLen);

        Grid::SetRow(DiagListCard(), 0);   Grid::SetColumn(DiagListCard(), 0);
        Grid::SetRow(DiagSplitter(), 1);   Grid::SetColumn(DiagSplitter(), 0);
        Grid::SetRow(DiagDetailCard(), 2); Grid::SetColumn(DiagDetailCard(), 0);
    } else if (lay.effectiveSideBySide) {
        DiagListCard().Visibility(Visibility::Visible);
        DiagSplitter().Visibility(Visibility::Visible);
        DiagDetailCard().Visibility(Visibility::Visible);

        DiagRowList().Height(starLen);
        DiagRowSplit().Height(zeroLen);
        DiagRowDetail().Height(zeroLen);
        DiagColList().Width(starLen);
        DiagColSplit().Width(GridLength{ lay.splitterExtent, GridUnitType::Pixel });
        DiagColDetail().Width(GridLength{ lay.detailExtent, GridUnitType::Pixel });

        Grid::SetRow(DiagListCard(), 0);   Grid::SetColumn(DiagListCard(), 0);
        Grid::SetRow(DiagSplitter(), 0);   Grid::SetColumn(DiagSplitter(), 1);
        Grid::SetRow(DiagDetailCard(), 0); Grid::SetColumn(DiagDetailCard(), 2);
    } else {
        DiagListCard().Visibility(Visibility::Visible);
        DiagSplitter().Visibility(Visibility::Visible);
        DiagDetailCard().Visibility(Visibility::Visible);

        const double detailH = (h > kDiagSplitterThickness + 1.0 && lay.detailExtent > 0.0)
            ? lay.detailExtent
            : 240.0;
        DiagRowList().Height(starLen);
        DiagRowSplit().Height(GridLength{ kDiagSplitterThickness, GridUnitType::Pixel });
        DiagRowDetail().Height(GridLength{ detailH, GridUnitType::Pixel });
        DiagColList().Width(starLen);
        DiagColSplit().Width(zeroLen);
        DiagColDetail().Width(zeroLen);

        Grid::SetRow(DiagListCard(), 0);   Grid::SetColumn(DiagListCard(), 0);
        Grid::SetRow(DiagSplitter(), 1);   Grid::SetColumn(DiagSplitter(), 0);
        Grid::SetRow(DiagDetailCard(), 2); Grid::SetColumn(DiagDetailCard(), 0);
    }

    UpdateDiagSplitterVisual();
    UpdateDiagPaneButtonsUi(lay.canSideBySide);
}

void MainWindow::UpdateDiagEmbeddedPaneHeights() {
    if (!PageDiag()) return;
    const double vpH = PageDiag().ActualHeight();
    if (vpH < 120.0) return;

    if (DiagSplitGrid()) {
        const double targetH = std::clamp(vpH - 96.0, 460.0, 960.0);
        if (std::fabs(DiagSplitGrid().Height() - targetH) > 1.0) {
            DiagSplitGrid().Height(targetH);
        }
    }
    if (EbdtListCard()) {
        const double targetEbdtH = std::clamp(vpH - 310.0, 240.0, 520.0);
        if (std::fabs(EbdtListCard().Height() - targetEbdtH) > 1.0) {
            EbdtListCard().Height(targetEbdtH);
        }
    }
    if (CacheListCard()) {
        const double targetCacheH = std::clamp(vpH - 310.0, 240.0, 520.0);
        if (std::fabs(CacheListCard().Height() - targetCacheH) > 1.0) {
            CacheListCard().Height(targetCacheH);
        }
    }
}

void MainWindow::FinishDiagSplitterDrag(bool persist) {
    if (!m_diagSplitterDragging) return;
    m_diagSplitterDragging = false;
    m_diagDragPointerId    = 0;
    if (DiagSplitter()) {
        DiagSplitter().ReleasePointerCaptures();
    }
    UpdateDiagSplitterVisual();
    if (persist) {
        ActionChangeDiagPaneLayout(static_cast<float>(m_diagDetailRatio), m_diagSideBySide);
    }
}

void MainWindow::OnDiagSplitGridSizeChanged(IInspectable const&, SizeChangedEventArgs const&) {
    ApplyDiagSplitLayout();
}

void MainWindow::OnDiagSplitterPointerEntered(IInspectable const&, PointerRoutedEventArgs const&) {
    m_diagSplitterHovered = true;
    UpdateDiagSplitterVisual();
}

void MainWindow::OnDiagSplitterPointerExited(IInspectable const&, PointerRoutedEventArgs const&) {
    m_diagSplitterHovered = false;
    UpdateDiagSplitterVisual();
}

void MainWindow::OnDiagSplitterPointerPressed(IInspectable const&, PointerRoutedEventArgs const& args) {
    if (!DiagSplitGrid() || !DiagSplitter() || !DiagDetailCard() || m_diagDetailExpanded) return;

    auto pt = args.GetCurrentPoint(DiagSplitGrid());
    if (args.Pointer().PointerDeviceType() == winrt::Microsoft::UI::Input::PointerDeviceType::Mouse &&
        !pt.Properties().IsLeftButtonPressed()) {
        return;
    }

    m_diagDragStartCoord    = m_diagEffectiveSideBySide ? pt.Position().X : pt.Position().Y;
    m_diagDragStartDetailPx = m_diagEffectiveSideBySide ? DiagDetailCard().ActualWidth() : DiagDetailCard().ActualHeight();
    m_diagSplitterDragging  = DiagSplitter().CapturePointer(args.Pointer());
    if (m_diagSplitterDragging) {
        m_diagDragPointerId = args.Pointer().PointerId();
        args.Handled(true);
    }
    UpdateDiagSplitterVisual();
}

void MainWindow::OnDiagSplitterPointerMoved(IInspectable const&, PointerRoutedEventArgs const& args) {
    if (!m_diagSplitterDragging || args.Pointer().PointerId() != m_diagDragPointerId) return;
    if (!DiagSplitGrid()) return;

    auto pt = args.GetCurrentPoint(DiagSplitGrid());
    const double curCoord        = m_diagEffectiveSideBySide ? pt.Position().X : pt.Position().Y;
    const double containerExtent = m_diagEffectiveSideBySide ? DiagSplitGrid().ActualWidth() : DiagSplitGrid().ActualHeight();

    m_diagDetailRatio = ComputeDiagRatioFromDrag(
        m_diagDragStartDetailPx,
        curCoord - m_diagDragStartCoord,
        containerExtent,
        m_diagEffectiveSideBySide);
    ApplyDiagSplitLayout();
    args.Handled(true);
}

void MainWindow::OnDiagSplitterPointerReleased(IInspectable const&, PointerRoutedEventArgs const& args) {
    if (!m_diagSplitterDragging || args.Pointer().PointerId() != m_diagDragPointerId) return;
    FinishDiagSplitterDrag(/*persist=*/true);
    args.Handled(true);
}

void MainWindow::OnDiagSplitterPointerCaptureLost(IInspectable const&, PointerRoutedEventArgs const&) {
    FinishDiagSplitterDrag(/*persist=*/true);
}

void MainWindow::OnDiagSplitterDoubleTapped(IInspectable const&, DoubleTappedRoutedEventArgs const& args) {
    if (m_diagDetailExpanded) return;
    FinishDiagSplitterDrag(/*persist=*/false);
    m_diagDetailRatio = kDiagDefaultDetailRatio;
    ApplyDiagSplitLayout();
    ActionChangeDiagPaneLayout(static_cast<float>(m_diagDetailRatio), m_diagSideBySide);
    args.Handled(true);
}

void MainWindow::OnDiagSplitOrientationClick(IInspectable const&, RoutedEventArgs const&) {
    if (m_diagDetailExpanded) return;
    FinishDiagSplitterDrag(/*persist=*/false);
    m_diagSideBySide = !m_diagSideBySide;
    ApplyDiagSplitLayout();
    ActionChangeDiagPaneLayout(static_cast<float>(m_diagDetailRatio), m_diagSideBySide);
}

void MainWindow::OnDiagDetailExpandClick(IInspectable const&, RoutedEventArgs const&) {
    FinishDiagSplitterDrag(/*persist=*/false);
    m_diagDetailExpanded = !m_diagDetailExpanded;
    ApplyDiagSplitLayout();
}

// ============================================================================
// PAGE 3B: Diagnostics Connected Sub-Tabs
//   0 = Logs | 1 = Performance | 2 = EBDT Mirror | 3 = Unhinted | 4 = Symbol Fonts | 5 = Other Caches
// ============================================================================
void MainWindow::SelectDiagSubTab(int tabIdx) {
    m_diagActiveTab = (tabIdx >= 0 && tabIdx <= 5) ? tabIdx : 0;
    if (PanelDiagLogsTab())  PanelDiagLogsTab().Visibility (m_diagActiveTab == 0 ? Visibility::Visible : Visibility::Collapsed);
    if (PanelDiagPerfTab())  PanelDiagPerfTab().Visibility (m_diagActiveTab == 1 ? Visibility::Visible : Visibility::Collapsed);
    if (PanelDiagEbdtTab())  PanelDiagEbdtTab().Visibility (m_diagActiveTab == 2 ? Visibility::Visible : Visibility::Collapsed);
    if (PanelDiagCacheTab()) PanelDiagCacheTab().Visibility(m_diagActiveTab >= 3 ? Visibility::Visible : Visibility::Collapsed);
    UpdateDiagTabChrome();
    if (PageDiag()) {
        PageDiag().ChangeView(nullptr, 0.0, nullptr, true);
    }
    UpdateDiagEmbeddedPaneHeights();
    if (m_diagActiveTab == 0) {
        AcknowledgeDiagAlert();
        StopPerfMonitorTimer();
        ApplyDiagSplitLayout();
    } else if (m_diagActiveTab == 1) {
        StartPerfMonitorIfVisible();
    } else if (m_diagActiveTab == 2) {
        StopPerfMonitorTimer();
        if (!Backend().ebdtSummaryLoaded) {
            RefreshEbdtMirrorStatus(true, false);
        }
        PopulateEbdtList();
    } else {
        StopPerfMonitorTimer();
        const SaeotCacheKind kind = (m_diagActiveTab == 3) ? SaeotCacheKind::UnhintMirror
                                  : (m_diagActiveTab == 4) ? SaeotCacheKind::SymbolFonts
                                                           : SaeotCacheKind::IconsAndOther;
        if (LblCacheActionStatus()) LblCacheActionStatus().Visibility(Visibility::Collapsed);
        PopulateGenericCacheTab(kind);
    }
    ScheduleScrollDepthShadowUpdate();
}

void MainWindow::UpdateDiagTabChrome() {
    const bool dark = Backend().uiDarkMode;
    const auto& pal = GetCurrentThemePalette(dark);
    const ToneBrushes blueTb    = GetToneBrushes(L"Blue", dark);
    const ToneBrushes emeraldTb = GetToneBrushes(L"Emerald", dark);
    const ToneBrushes amberTb   = GetToneBrushes(L"Amber", dark);
    const ToneBrushes slateTb   = GetToneBrushes(L"Slate", dark);
    const ToneBrushes redTb     = GetToneBrushes(L"Red", dark);
    const SolidColorBrush pageBg        = MakeBrushRgb(pal.surface.cardBg);
    const SolidColorBrush pageBorder    = MakeBrushRgb(pal.surface.cardBorder);
    const SolidColorBrush stripBg       = MakeBrushRgb(pal.surface.tabStripBg);
    const SolidColorBrush hoverBg       = MakeBrushRgb(pal.surface.tabHoverBg);
    const SolidColorBrush activeFg      = dark ? MakeBrush(248, 250, 252)  : MakeBrush(15, 23, 42);
    const SolidColorBrush hoverFg       = dark ? MakeBrush(226, 232, 240)  : MakeBrush(51, 65, 85);
    const SolidColorBrush mutedFg       = MakeBrushRgb(pal.surface.mutedText);
    const SolidColorBrush sepBrush      = MakeBrushRgb(pal.surface.cardBorder);
    const SolidColorBrush transparentBr = SolidColorBrush(winrt::Microsoft::UI::Colors::Transparent());

    if (DiagTabStripBg()) {
        DiagTabStripBg().Background(stripBg);
        DiagTabStripBg().BorderBrush(pageBorder);
    }
    if (DiagTabStripHairline()) {
        DiagTabStripHairline().Background(pageBorder);
    }
    if (DiagConnectedPageFrame()) {
        DiagConnectedPageFrame().Background(pageBg);
        DiagConnectedPageFrame().BorderBrush(pageBorder);
    }

    auto styleTab = [&](Border const& tab, FontIcon const& icon,
                        TextBlock const& lbl, int idx, const ToneBrushes& tone) {
        if (!tab) return;
        const bool active  = (m_diagActiveTab == idx);
        const bool hovered = (!active && m_diagHoveredTab == idx);
        if (active) {
            tab.Background(pageBg);
            tab.BorderBrush(pageBorder);
            tab.CornerRadius({ 9, 9, 0, 0 });
            tab.Margin({ 0, 0, 0, 0 });
            Canvas::SetZIndex(tab, 3);
            if (icon) icon.Foreground(tone.title);
            if (lbl) {
                lbl.Foreground(activeFg);
                lbl.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
            }
        } else {
            tab.Background(hovered ? hoverBg : transparentBr);
            tab.BorderBrush(transparentBr);
            tab.CornerRadius({ 8, 8, 0, 0 });
            tab.Margin({ 2, 3, 2, 1 });
            Canvas::SetZIndex(tab, 0);
            if (icon) icon.Foreground(hovered ? hoverFg : mutedFg);
            if (lbl) {
                lbl.Foreground(hovered ? hoverFg : mutedFg);
                lbl.FontWeight(winrt::Windows::UI::Text::FontWeights::Normal());
            }
        }
    };

    styleTab(TabDiagLogs(),       IconTabDiagLogs(),       LblDiagTabLogs(),       0, blueTb);
    styleTab(TabDiagPerf(),       IconTabDiagPerf(),       LblDiagTabPerf(),       1, emeraldTb);
    styleTab(TabDiagEbdt(),       IconTabDiagEbdt(),       LblDiagTabEbdt(),       2, amberTb);
    styleTab(TabDiagUnhint(),     IconTabDiagUnhint(),     LblDiagTabUnhint(),     3, blueTb);
    styleTab(TabDiagSymbols(),    IconTabDiagSymbols(),    LblDiagTabSymbols(),    4, emeraldTb);
    styleTab(TabDiagOtherCache(), IconTabDiagOtherCache(), LblDiagTabOtherCache(), 5, slateTb);

    auto styleSep = [&](Border const& sep, int leftIdx, int rightIdx) {
        if (!sep) return;
        sep.Background(sepBrush);
        const bool show = (m_diagActiveTab != leftIdx && m_diagActiveTab != rightIdx &&
                           m_diagHoveredTab != leftIdx && m_diagHoveredTab != rightIdx);
        sep.Opacity(show ? 1.0 : 0.0);
    };
    styleSep(SepDiagTab01(), 0, 1);
    styleSep(SepDiagTab12(), 1, 2);
    styleSep(SepDiagTab23(), 2, 3);
    styleSep(SepDiagTab34(), 3, 4);
    styleSep(SepDiagTab45(), 4, 5);

    if (BadgeDiagLogCount() && LblDiagLogCount()) {
        BadgeDiagLogCount().Background(redTb.bg);
        BadgeDiagLogCount().BorderBrush(redTb.border);
        LblDiagLogCount().Foreground(redTb.title);
    }
}

void MainWindow::OnDiagTabLogsClick(IInspectable const&, RoutedEventArgs const&) {
    if (m_diagActiveTab != 0) SelectDiagSubTab(0);
}

void MainWindow::OnDiagTabPerfClick(IInspectable const&, RoutedEventArgs const&) {
    if (m_diagActiveTab != 1) SelectDiagSubTab(1);
}

void MainWindow::OnDiagTabEbdtClick(IInspectable const&, RoutedEventArgs const&) {
    if (m_diagActiveTab != 2) SelectDiagSubTab(2);
}

void MainWindow::OnDiagTabUnhintClick(IInspectable const&, RoutedEventArgs const&) {
    if (m_diagActiveTab != 3) SelectDiagSubTab(3);
}

void MainWindow::OnDiagTabSymbolsClick(IInspectable const&, RoutedEventArgs const&) {
    if (m_diagActiveTab != 4) SelectDiagSubTab(4);
}

void MainWindow::OnDiagTabOtherCacheClick(IInspectable const&, RoutedEventArgs const&) {
    if (m_diagActiveTab != 5) SelectDiagSubTab(5);
}

static std::wstring FormatCacheSizeShort(uint64_t bytes) {
    wchar_t buf[64]{};
    if (bytes >= 1024ull * 1024ull) {
        swprintf_s(buf, L"%.2f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    } else if (bytes >= 1024ull) {
        swprintf_s(buf, L"%.1f KB", static_cast<double>(bytes) / 1024.0);
    } else {
        swprintf_s(buf, L"%llu B", static_cast<unsigned long long>(bytes));
    }
    return buf;
}

void MainWindow::PopulateGenericCacheTab(SaeotCacheKind kind) {
    m_genericCacheKind    = kind;
    m_genericCacheSummary = InspectSaeotCache(kind);

    const char* titleKey = "gui.cache.banner.unhint_title";
    const char* descKey  = "gui.cache.banner.unhint_desc";
    const wchar_t* tone  = L"Blue";
    if (kind == SaeotCacheKind::SymbolFonts) {
        titleKey = "gui.cache.banner.symbols_title";
        descKey  = "gui.cache.banner.symbols_desc";
        tone     = L"Emerald";
    } else if (kind == SaeotCacheKind::IconsAndOther) {
        titleKey = "gui.cache.banner.other_title";
        descKey  = "gui.cache.banner.other_desc";
        tone     = L"Slate";
    }
    if (m_genericCacheSummary.fileCount == 0) tone = L"Slate";

    if (CacheBannerCard() && LblCacheBannerTitle()) {
        ApplySemanticCardStyle(CacheBannerCard(), LblCacheBannerTitle(), tone);
        LblCacheBannerTitle().Text(W2H(i18n::Tr(titleKey)));
    }
    if (LblCacheBannerDesc()) {
        LblCacheBannerDesc().Text(W2H(i18n::Tr(descKey)));
    }
    if (LblCacheBannerSummary()) {
        const std::wstring sizeStr = FormatCacheSizeShort(m_genericCacheSummary.totalBytes);
        std::wstring pathInfo = m_genericCacheSummary.primaryDir;
        if (!m_genericCacheSummary.secondaryDir.empty()) {
            pathInfo += L"  |  " + m_genericCacheSummary.secondaryDir;
        }
        LblCacheBannerSummary().Text(W2H(i18n::TrFmt(
            "gui.cache.summary_fmt",
            m_genericCacheSummary.fileCount,
            sizeStr.c_str(),
            pathInfo.c_str())));
    }
    if (BtnCacheClear()) {
        BtnCacheClear().IsEnabled(m_genericCacheSummary.fileCount > 0);
    }

    if (!ListGenericCache()) return;
    ListGenericCache().Items().Clear();

    const bool dark = Backend().uiDarkMode;
    const auto& pal = GetCurrentThemePalette(dark);
    const SolidColorBrush mutedFg = MakeBrushRgb(pal.surface.mutedText);
    const SolidColorBrush catFg   = MakeBrushRgb(pal.info.title);

    auto makeColDef = [](double w, bool star) {
        ColumnDefinition cd;
        cd.Width(star ? GridLength{ 1.0, GridUnitType::Star } : GridLength{ w, GridUnitType::Pixel });
        return cd;
    };

    for (const auto& entry : m_genericCacheSummary.entries) {
        Grid row;
        row.ColumnSpacing(8);
        row.Padding({ 4, 6, 4, 6 });
        row.ColumnDefinitions().Append(makeColDef(120, false));
        row.ColumnDefinitions().Append(makeColDef(210, false));
        row.ColumnDefinitions().Append(makeColDef(86, false));
        row.ColumnDefinitions().Append(makeColDef(148, false));
        row.ColumnDefinitions().Append(makeColDef(0, true));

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

        addCell(0, entry.category, catFg, false, true);
        addCell(1, entry.name);
        addCell(2, FormatCacheSizeShort(entry.sizeBytes), nullptr, true);
        addCell(3, entry.modifiedTime, mutedFg);
        addCell(4, entry.fullPath, mutedFg);

        ListGenericCache().Items().Append(row);
    }

    const bool hasItems = !m_genericCacheSummary.entries.empty();
    if (LblGenericCacheEmpty()) {
        LblGenericCacheEmpty().Visibility(hasItems ? Visibility::Collapsed : Visibility::Visible);
    }
    if (hasItems) {
        ListGenericCache().SelectedIndex(0);
    } else if (TxtCacheDetail()) {
        TxtCacheDetail().Text(W2H(i18n::Tr("gui.cache.empty")));
    }
}

void MainWindow::OnGenericCacheRefreshClick(IInspectable const&, RoutedEventArgs const&) {
    if (LblCacheActionStatus()) LblCacheActionStatus().Visibility(Visibility::Collapsed);
    PopulateGenericCacheTab(m_genericCacheKind);
}

void MainWindow::OnGenericCacheOpenDirClick(IInspectable const&, RoutedEventArgs const&) {
    OpenSaeotCacheDirectoryInExplorer(m_genericCacheKind);
}

void MainWindow::OnGenericCacheClearClick(IInspectable const&, RoutedEventArgs const&) {
    const size_t removed = ActionClearSaeotCache(m_genericCacheKind);
    PopulateGenericCacheTab(m_genericCacheKind);
    if (LblCacheActionStatus()) {
        LblCacheActionStatus().Text(W2H(i18n::TrFmt("gui.cache.cleared_fmt", removed)));
        LblCacheActionStatus().Visibility(Visibility::Visible);
    }
}

void MainWindow::OnGenericCacheSelectionChanged(IInspectable const&, SelectionChangedEventArgs const&) {
    if (!ListGenericCache() || !TxtCacheDetail()) return;
    const int idx = ListGenericCache().SelectedIndex();
    if (idx < 0 || static_cast<size_t>(idx) >= m_genericCacheSummary.entries.size()) {
        TxtCacheDetail().Text(W2H(i18n::Tr("gui.cache.empty")));
        return;
    }
    const auto& e = m_genericCacheSummary.entries[static_cast<size_t>(idx)];
    std::wstring detail;
    detail += e.name + L"  [" + e.category + L"]\r\n";
    detail += FormatCacheSizeShort(e.sizeBytes) + L"  (" + std::to_wstring(e.sizeBytes) + L" bytes)  ·  " + e.modifiedTime + L"\r\n";
    detail += e.fullPath;
    TxtCacheDetail().Text(W2H(detail));
}

void MainWindow::OnDiagTabBorderTapped(IInspectable const& sender, TappedRoutedEventArgs const& e) {
    if (e.Handled()) return;
    if (auto b = sender.try_as<FrameworkElement>()) {
        if (auto tag = b.Tag().try_as<hstring>()) {
            SelectDiagSubTab(_wtoi(tag->c_str()));
        }
    }
}

void MainWindow::OnDiagTabPointerEntered(IInspectable const& sender, PointerRoutedEventArgs const&) {
    if (auto b = sender.try_as<FrameworkElement>()) {
        if (auto tag = b.Tag().try_as<hstring>()) {
            const int idx = _wtoi(tag->c_str());
            if (m_diagHoveredTab != idx) {
                m_diagHoveredTab = idx;
                UpdateDiagTabChrome();
            }
        }
    }
}

void MainWindow::OnDiagTabPointerExited(IInspectable const& sender, PointerRoutedEventArgs const&) {
    if (auto b = sender.try_as<FrameworkElement>()) {
        if (auto tag = b.Tag().try_as<hstring>()) {
            if (m_diagHoveredTab == _wtoi(tag->c_str())) {
                m_diagHoveredTab = -1;
                UpdateDiagTabChrome();
            }
        }
    }
}

void MainWindow::UpdatePerfControlUi() {
    const bool dark = Backend().uiDarkMode;
    const ToneBrushes tb = GetToneBrushes(m_perfPaused ? L"Amber" : L"Emerald", dark);
    if (BadgePerfLive() && LblPerfLiveState() && DotPerfLive()) {
        BadgePerfLive().Background(tb.bg);
        BadgePerfLive().BorderBrush(tb.border);
        DotPerfLive().Fill(tb.dot);
        LblPerfLiveState().Foreground(tb.title);
        LblPerfLiveState().Text(W2H(i18n::Tr(m_perfPaused ? "gui.perf.state.paused" : "gui.perf.state.live")));
    }
    if (BtnPerfPauseResume()) {
        SetButtonLabel(BtnPerfPauseResume(), i18n::Tr(m_perfPaused ? "gui.perf.btn.resume" : "gui.perf.btn.pause"));
    }
    if (PerfBannerCard() && LblPerfBannerTitle()) {
        ApplySemanticCardStyle(PerfBannerCard(), LblPerfBannerTitle(), L"Blue");
    }
}

void MainWindow::StartPerfMonitorIfVisible() {
    UpdatePerfControlUi();
    if (m_perfClosing.load()) return;
    if (m_currentPage != UiNavPage::Diagnostics || m_diagActiveTab != 1) return;
    TriggerPerfSampleAsync(/*forceRefreshProcesses=*/true, /*forceRefreshSpecs=*/!m_perfSpecsLoaded);
    if (m_perfTimer && !m_perfPaused && !m_perfTimer.IsEnabled()) {
        m_perfTimer.Start();
    }
}

void MainWindow::StopPerfMonitorTimer() {
    if (m_perfTimer && m_perfTimer.IsEnabled()) {
        m_perfTimer.Stop();
    }
}

void MainWindow::TriggerPerfSampleAsync(bool forceRefreshProcesses, bool forceRefreshSpecs) {
    if (m_perfClosing.load()) return;
    if (m_perfSampleInFlight.exchange(true, std::memory_order_acq_rel)) return;

    if (m_perfWorker.joinable()) {
        m_perfWorker.join();
    }
    auto disp = m_dispatcher;
    m_perfWorker = std::thread([this, disp, forceRefreshProcesses, forceRefreshSpecs]() {
        SaeotSystemSpecs specs{};
        bool gotSpecs = false;
        SaeotPerfSnapshot snap{};
        try {
            if (forceRefreshSpecs) {
                specs = QuerySaeotSystemSpecs();
                gotSpecs = true;
            }
            {
                std::lock_guard<std::mutex> lock(m_perfMonitorMutex);
                if (!m_perfMonitor) {
                    m_perfMonitor = std::make_unique<SaeotPerfMonitor>();
                }
                snap = m_perfMonitor->SampleNow(forceRefreshProcesses);
            }
        } catch (...) {}

        m_perfSampleInFlight.store(false, std::memory_order_release);
        if (m_perfClosing.load() || !disp) return;

        disp.TryEnqueue([this, gotSpecs, specs = std::move(specs), snap = std::move(snap)]() mutable {
            if (m_perfClosing.load()) return;
            if (gotSpecs) {
                m_perfSpecs = std::move(specs);
                m_perfSpecsLoaded = true;
            }
            m_perfSnapshot = std::move(snap);
            m_perfHasSnapshot = true;

            if (m_perfSpecsLoaded) ApplyPerfSpecsToUi();
            if (m_currentPage == UiNavPage::Diagnostics && m_diagActiveTab == 1) {
                ApplyPerfSnapshotToUi();
            }
        });
    });
}

void MainWindow::OnPerfPauseResumeClick(IInspectable const&, RoutedEventArgs const&) {
    m_perfPaused = !m_perfPaused;
    UpdatePerfControlUi();
    if (m_perfPaused) {
        StopPerfMonitorTimer();
    } else {
        StartPerfMonitorIfVisible();
    }
}

void MainWindow::OnPerfRefreshNowClick(IInspectable const&, RoutedEventArgs const&) {
    TriggerPerfSampleAsync(/*forceRefreshProcesses=*/true, /*forceRefreshSpecs=*/true);
}

void MainWindow::OnPerfChartFrameSizeChanged(IInspectable const&, SizeChangedEventArgs const&) {
    if (m_currentPage == UiNavPage::Diagnostics && m_diagActiveTab == 1) {
        RedrawPerfCharts();
    }
}

void MainWindow::OnPerfProcSearchChanged(IInspectable const&, TextChangedEventArgs const&) {
    if (m_perfHasSnapshot) {
        RebuildPerfProcessListUi();
    }
}

void MainWindow::ApplyPerfSpecsToUi() {
    if (!m_perfSpecsLoaded) return;
    const auto& sp = m_perfSpecs;

    // CPU
    {
        std::wstring cpuStr = sp.cpuName.empty() ? L"Unknown CPU" : sp.cpuName;
        wchar_t coreBuf[128]{};
        if (sp.cpuPCores > 0 && sp.cpuECores > 0) {
            swprintf_s(coreBuf, L" · %dC / %dT (%dP + %dE)", sp.cpuPhysicalCores, sp.cpuLogicalCores, sp.cpuPCores, sp.cpuECores);
        } else {
            swprintf_s(coreBuf, L" · %dC / %dT", sp.cpuPhysicalCores, sp.cpuLogicalCores);
        }
        cpuStr += coreBuf;
        if (sp.cpuBaseMhz > 0) {
            wchar_t ghzBuf[48]{};
            swprintf_s(ghzBuf, L" · %.2f GHz", static_cast<double>(sp.cpuBaseMhz) / 1000.0);
            cpuStr += ghzBuf;
        }
        if (LblPerfSpecCpuVal()) LblPerfSpecCpuVal().Text(W2H(cpuStr));
    }

    // GPU
    {
        std::wstring gpuStr;
        for (size_t i = 0; i < sp.gpus.size(); ++i) {
            if (i > 0) gpuStr += L" / ";
            gpuStr += sp.gpus[i].name;
            if (sp.gpus[i].dedicatedVramMB >= 1024) {
                wchar_t vb[48]{};
                swprintf_s(vb, L" (%.1f GB VRAM)", static_cast<double>(sp.gpus[i].dedicatedVramMB) / 1024.0);
                gpuStr += vb;
            } else if (sp.gpus[i].dedicatedVramMB > 0) {
                gpuStr += L" (" + std::to_wstring(sp.gpus[i].dedicatedVramMB) + L" MB VRAM)";
            }
        }
        if (gpuStr.empty()) gpuStr = L"-";
        if (LblPerfSpecGpuVal()) LblPerfSpecGpuVal().Text(W2H(gpuStr));
    }

    // RAM
    {
        wchar_t ramBuf[128]{};
        const double totGB = static_cast<double>(sp.ramTotalMB) / 1024.0;
        const double avlGB = static_cast<double>(sp.ramAvailableMB) / 1024.0;
        swprintf_s(ramBuf, L"%.1f GB (%s %.1f GB)", totGB, i18n::Tr("gui.perf.specs.ram_avail").c_str(), avlGB);
        if (LblPerfSpecRamVal()) LblPerfSpecRamVal().Text(W2H(ramBuf));
    }

    // OS
    if (LblPerfSpecOsVal()) {
        std::wstring osStr = sp.osDisplayName;
        if (!sp.osArch.empty()) osStr += L" · " + sp.osArch;
        LblPerfSpecOsVal().Text(W2H(osStr));
    }

    // Displays
    {
        std::wstring dispStr = i18n::TrFmt("gui.perf.specs.disp_count", sp.monitors.size());
        for (size_t i = 0; i < sp.monitors.size(); ++i) {
            const auto& m = sp.monitors[i];
            wchar_t mb[96]{};
            swprintf_s(mb, L" · #%zu %dx%d %dHz (%d%%%s)",
                i + 1, m.widthPx, m.heightPx, m.refreshHz, m.scalePct,
                m.isPrimary ? i18n::Tr("gui.perf.specs.disp_primary").c_str() : L"");
            dispStr += mb;
        }
        if (LblPerfSpecDispVal()) LblPerfSpecDispVal().Text(W2H(dispStr));
    }

    // Saeot Engine Specs
    if (LblPerfSpecSaeotVal()) {
        std::wstring sStr = L"v" + sp.saeotVersion + L" (" + sp.saeotChannel + L") · " +
            i18n::TrFmt("gui.perf.specs.cache_cap", sp.glyphCacheCapPerProc);
        if (m_perfHasSnapshot) {
            sStr += L" · " + i18n::TrFmt("gui.perf.procs.summary_short",
                m_perfSnapshot.coreProcessCount, m_perfSnapshot.hookedProcessCount);
        }
        LblPerfSpecSaeotVal().Text(W2H(sStr));
    }
}

void MainWindow::ApplyPerfSnapshotToUi() {
    if (!m_perfHasSnapshot) return;
    const auto& s = m_perfSnapshot;
    const bool dark = Backend().uiDarkMode;

    // Memory KPI
    {
        wchar_t buf[96]{};
        swprintf_s(buf, L"%.2f%%  (%.1f MB)", s.memSharePct, s.totalMemMB);
        if (LblPerfMemPrimary()) LblPerfMemPrimary().Text(W2H(buf));

        wchar_t dbuf[64]{};
        swprintf_s(dbuf, L"\u0394 %+.1f KB/s", s.memDeltaKBs);
        if (LblPerfMemDelta()) LblPerfMemDelta().Text(W2H(dbuf));
        if (BadgePerfMemDelta() && LblPerfMemDelta()) {
            const wchar_t* tone = (std::fabs(s.memDeltaKBs) < 16.0) ? L"Slate" : (s.memDeltaKBs > 0 ? L"Amber" : L"Emerald");
            const ToneBrushes tb = GetToneBrushes(tone, dark);
            BadgePerfMemDelta().Background(tb.bg);
            BadgePerfMemDelta().BorderBrush(tb.border);
            LblPerfMemDelta().Foreground(tb.title);
        }
        if (LblPerfMemSub()) {
            LblPerfMemSub().Text(W2H(i18n::TrFmt("gui.perf.mem_sub", s.coreMemMB, s.hookCacheMemMB)));
        }
    }

    // I/O KPI
    {
        wchar_t buf[96]{};
        if (s.totalIoKBs >= 1024.0) {
            swprintf_s(buf, L"%.2f MB/s", s.totalIoKBs / 1024.0);
        } else {
            swprintf_s(buf, L"%.1f KB/s", s.totalIoKBs);
        }
        if (LblPerfIoPrimary()) LblPerfIoPrimary().Text(W2H(buf));

        wchar_t dbuf[64]{};
        swprintf_s(dbuf, L"\u0394 %+.1f KB/s", s.ioDeltaKBs);
        if (LblPerfIoDelta()) LblPerfIoDelta().Text(W2H(dbuf));
        if (BadgePerfIoDelta() && LblPerfIoDelta()) {
            const wchar_t* tone = (std::fabs(s.ioDeltaKBs) < 8.0) ? L"Slate" : (s.ioDeltaKBs > 0 ? L"Amber" : L"Blue");
            const ToneBrushes tb = GetToneBrushes(tone, dark);
            BadgePerfIoDelta().Background(tb.bg);
            BadgePerfIoDelta().BorderBrush(tb.border);
            LblPerfIoDelta().Foreground(tb.title);
        }
        if (LblPerfIoSub()) {
            LblPerfIoSub().Text(W2H(i18n::TrFmt("gui.perf.io_sub", s.coreIoKBs, s.hookIoKBs)));
        }
    }

    // CPU & GPU KPI
    {
        wchar_t cbuf[64]{};
        swprintf_s(cbuf, L"CPU %.2f%%", s.totalCpuPct);
        if (LblPerfCpuPrimary()) LblPerfCpuPrimary().Text(W2H(cbuf));

        wchar_t gbuf[64]{};
        swprintf_s(gbuf, L"GPU %.2f%%", s.totalGpuPct);
        if (LblPerfGpuPrimary()) LblPerfGpuPrimary().Text(W2H(gbuf));

        if (LblPerfCpuGpuSub()) {
            LblPerfCpuGpuSub().Text(W2H(i18n::TrFmt(
                "gui.perf.cpugpu_sub",
                s.coreCpuPct, s.hookCpuPct,
                s.coreGpuPct, s.hookGpuPct,
                s.coreVramMB,
                s.glyphHitRatePct,
                s.renderCallsPerSec)));
        }
    }

    // Refresh Saeot Engine spec line with live process counts
    if (m_perfSpecsLoaded && LblPerfSpecSaeotVal()) {
        std::wstring sStr = L"v" + m_perfSpecs.saeotVersion + L" (" + m_perfSpecs.saeotChannel + L") · " +
            i18n::TrFmt("gui.perf.specs.cache_cap", m_perfSpecs.glyphCacheCapPerProc) + L" · " +
            i18n::TrFmt("gui.perf.procs.summary_short", s.coreProcessCount, s.hookedProcessCount);
        LblPerfSpecSaeotVal().Text(W2H(sStr));
    }

    RedrawPerfCharts();
    RebuildPerfProcessListUi();
}

void MainWindow::RedrawPerfCharts() {
    if (!m_perfHasSnapshot) return;
    const auto& s = m_perfSnapshot;
    const bool dark = Backend().uiDarkMode;

    double dpiScale = 1.0;
    if (auto xr = RootGrid().XamlRoot()) {
        if (xr.RasterizationScale() > 0.0) dpiScale = xr.RasterizationScale();
    } else if (m_hwnd) {
        UINT dpi = GetDpiForWindow(m_hwnd);
        if (dpi > 0) dpiScale = static_cast<double>(dpi) / 96.0;
    }

    auto renderToImage = [&](Border const& frame, Image const& img,
                             const PerfChartSeriesSpec& primary, const PerfChartSeriesSpec* secondary) {
        if (!frame || !img) return;
        const double fw = (frame.ActualWidth()  > 40.0) ? frame.ActualWidth()  : 420.0;
        const double fh = (frame.ActualHeight() > 30.0) ? frame.ActualHeight() : 132.0;
        const int pxW = std::clamp(static_cast<int>(std::lround(fw * dpiScale)), 64, 2400);
        const int pxH = std::clamp(static_cast<int>(std::lround(fh * dpiScale)), 48, 800);

        std::vector<uint8_t> bgra;
        RenderPerfChartBGRA(pxW, pxH, dpiScale, dark, primary, secondary, bgra);

        WriteableBitmap bmp(pxW, pxH);
        auto pixelBuf = bmp.PixelBuffer();
        if (auto byteAccess = pixelBuf.try_as<::Windows::Storage::Streams::IBufferByteAccess>()) {
            uint8_t* dst = nullptr;
            if (SUCCEEDED(byteAccess->Buffer(&dst)) && dst &&
                bgra.size() == static_cast<size_t>(pxW) * static_cast<size_t>(pxH) * 4u) {
                std::memcpy(dst, bgra.data(), bgra.size());
            }
        }
        bmp.Invalidate();
        img.Source(bmp);
    };

    auto maxAbsOf = [](const std::vector<double>& v, double floorVal) {
        double m = floorVal;
        for (double x : v) m = std::max(m, std::fabs(x));
        return m;
    };
    auto maxOf = [](const std::vector<double>& v, double floorVal) {
        double m = floorVal;
        for (double x : v) m = std::max(m, x);
        return m;
    };

    const auto& chartPal = GetCurrentThemePalette(dark).charts;

    // Chart 1: Memory Share % (Info, primary) + Signed Memory Δ KB/s (Active complementary, secondary)
    {
        const double maxShare = std::max(0.5, maxOf(s.histMemSharePct, 0.25) * 1.25);
        const double maxDelta = maxAbsOf(s.histMemDeltaKBs, 64.0) * 1.20;
        PerfChartSeriesSpec pSpec{ &s.histMemSharePct, chartPal.memPrimary.r, chartPal.memPrimary.g, chartPal.memPrimary.b, true, false, 0.0, maxShare };
        PerfChartSeriesSpec sSpec{ &s.histMemDeltaKBs, chartPal.memSecondary.r, chartPal.memSecondary.g, chartPal.memSecondary.b, false, true, -maxDelta, maxDelta };
        renderToImage(PerfMemChartFrame(), ImgPerfMemChart(), pSpec, &sSpec);
        wchar_t t[64]{}, m[64]{}, b[64]{};
        swprintf_s(t, L"%.2f%% | +%.0f KB/s", maxShare, maxDelta);
        swprintf_s(m, L"%.2f%% | \u0394 0", maxShare * 0.5);
        swprintf_s(b, L"0.00%% | -%.0f KB/s", maxDelta);
        if (LblPerfMemAxisTop()) LblPerfMemAxisTop().Text(W2H(t));
        if (LblPerfMemAxisMid()) LblPerfMemAxisMid().Text(W2H(m));
        if (LblPerfMemAxisBot()) LblPerfMemAxisBot().Text(W2H(b));
    }

    // Chart 2: I/O Throughput KB/s (Warm honey, primary) + Signed I/O Change Rate Δ KB/s (System-analogous, secondary)
    {
        const double maxIo    = std::max(32.0, maxOf(s.histIoTotalKBs, 16.0) * 1.25);
        const double maxDelta = maxAbsOf(s.histIoDeltaKBs, 32.0) * 1.20;
        PerfChartSeriesSpec pSpec{ &s.histIoTotalKBs, chartPal.ioPrimary.r, chartPal.ioPrimary.g, chartPal.ioPrimary.b, true, false, 0.0, maxIo };
        PerfChartSeriesSpec sSpec{ &s.histIoDeltaKBs, chartPal.ioSecondary.r, chartPal.ioSecondary.g, chartPal.ioSecondary.b, false, true, -maxDelta, maxDelta };
        renderToImage(PerfIoChartFrame(), ImgPerfIoChart(), pSpec, &sSpec);
        wchar_t t[64]{}, m[64]{}, b[64]{};
        swprintf_s(t, L"%.0f KB/s | \u0394+%.0f", maxIo, maxDelta);
        swprintf_s(m, L"%.0f KB/s | \u0394 0", maxIo * 0.5);
        swprintf_s(b, L"0 KB/s | \u0394-%.0f", maxDelta);
        if (LblPerfIoAxisTop()) LblPerfIoAxisTop().Text(W2H(t));
        if (LblPerfIoAxisMid()) LblPerfIoAxisMid().Text(W2H(m));
        if (LblPerfIoAxisBot()) LblPerfIoAxisBot().Text(W2H(b));
    }

    // Chart 3: Saeot CPU % (Cool-system, primary) + Saeot GPU % (Dusty rose, secondary) on unified % scale
    {
        const double peak = std::max(maxOf(s.histCpuTotalPct, 1.0), maxOf(s.histGpuTotalPct, 1.0));
        const double maxPct = std::clamp(std::ceil(peak * 1.25), 5.0, 100.0);
        PerfChartSeriesSpec pSpec{ &s.histCpuTotalPct, chartPal.cpuPrimary.r, chartPal.cpuPrimary.g, chartPal.cpuPrimary.b, true, false, 0.0, maxPct };
        PerfChartSeriesSpec sSpec{ &s.histGpuTotalPct, chartPal.gpuSecondary.r, chartPal.gpuSecondary.g, chartPal.gpuSecondary.b, true, false, 0.0, maxPct };
        renderToImage(PerfCpuGpuChartFrame(), ImgPerfCpuGpuChart(), pSpec, &sSpec);
        wchar_t t[32]{}, m[32]{};
        swprintf_s(t, L"%.0f%%", maxPct);
        swprintf_s(m, L"%.1f%%", maxPct * 0.5);
        if (LblPerfCpuGpuAxisTop()) LblPerfCpuGpuAxisTop().Text(W2H(t));
        if (LblPerfCpuGpuAxisMid()) LblPerfCpuGpuAxisMid().Text(W2H(m));
        if (LblPerfCpuGpuAxisBot()) LblPerfCpuGpuAxisBot().Text(L"0%");
    }
}

void MainWindow::RebuildPerfProcessListUi() {
    if (!ListPerfProcs() || !m_perfHasSnapshot) return;
    const auto& s = m_perfSnapshot;
    const bool dark = Backend().uiDarkMode;
    const std::wstring curLang = i18n::GetActiveLanguageCode();

    std::wstring query;
    if (TxtPerfProcSearch()) {
        query = ToLowerFontKey(std::wstring(TxtPerfProcSearch().Text().c_str()));
    }

    auto roleLabelAndTone = [](const SaeotAffectedProcessInfo& p, const wchar_t*& outTone) -> std::wstring {
        const std::wstring low = ToLowerFontKey(p.procName);
        if (low == L"saeot_svc.exe") {
            outTone = L"Blue";
            return i18n::Tr("gui.perf.role.svc");
        }
        if (low == L"saeot_tray.exe") {
            outTone = L"Emerald";
            return i18n::Tr("gui.perf.role.tray");
        }
        if (low == L"saeot_helper32.exe") {
            outTone = L"Slate";
            return i18n::Tr("gui.perf.role.helper32");
        }
        if (low == L"saeot_cli.exe") {
            outTone = L"Slate";
            return i18n::Tr("gui.perf.role.cli");
        }
        if (low == L"saeot_setup.exe") {
            outTone = L"Amber";
            return i18n::Tr("gui.perf.role.setup");
        }
        outTone = L"Blue";
        return i18n::Tr("gui.perf.mode.core");
    };

    struct FilteredEntry {
        const SaeotAffectedProcessInfo* proc = nullptr;
        std::wstring procLower;
        std::wstring modeText;
        const wchar_t* modeTone = L"Blue";
        std::wstring cpuStr;
        std::wstring gpuStr;
        std::wstring memStr;
        std::wstring ioStr;
        std::wstring titleStr;
        std::wstring tipStr;
    };

    std::vector<FilteredEntry> filtered;
    filtered.reserve(s.processes.size());
    size_t saeotTotalCount = 0;

    for (const auto& p : s.processes) {
        if (!p.isCoreProcess) continue;
        ++saeotTotalCount;

        const wchar_t* modeTone = L"Blue";
        const std::wstring modeText = roleLabelAndTone(p, modeTone);
        if (!query.empty()) {
            const std::wstring hay = ToLowerFontKey(
                p.procName + L" " + std::to_wstring(p.pid) + L" " + p.arch + L" " + modeText + L" " + p.windowTitle);
            if (hay.find(query) == std::wstring::npos) continue;
        }

        wchar_t cBuf[32]{}, gBuf[32]{}, mBuf[32]{}, iBuf[32]{};
        swprintf_s(cBuf, L"%.2f%%", p.saeotCpuPct);
        swprintf_s(gBuf, L"%.2f%%", p.saeotGpuPct);
        if (p.saeotMemKB >= 1024.0) swprintf_s(mBuf, L"%.1f MB", p.saeotMemKB / 1024.0);
        else                        swprintf_s(mBuf, L"%.0f KB", p.saeotMemKB);
        if (p.saeotIoKBs >= 1024.0) swprintf_s(iBuf, L"%.1f MB/s", p.saeotIoKBs / 1024.0);
        else                        swprintf_s(iBuf, L"%.1f KB/s", p.saeotIoKBs);

        std::wstring tip = p.procName + L" (PID " + std::to_wstring(p.pid) + L", " + p.arch + L")";
        if (!p.imagePath.empty()) tip += L"\n" + p.imagePath;
        if (p.glyphHitRatePct >= 0.0) {
            wchar_t kbuf[96]{};
            swprintf_s(kbuf, L"\n%s: %.1f%%", i18n::Tr("gui.perf.procs.tip_hit_rate").c_str(), p.glyphHitRatePct);
            tip += kbuf;
        }

        FilteredEntry fe{};
        fe.proc      = &p;
        fe.procLower = ToLowerFontKey(p.procName);
        fe.modeText  = modeText;
        fe.modeTone  = modeTone;
        fe.cpuStr    = cBuf;
        fe.gpuStr    = gBuf;
        fe.memStr    = mBuf;
        fe.ioStr     = iBuf;
        fe.titleStr  = p.windowTitle.empty() ? L"-" : p.windowTitle;
        fe.tipStr    = std::move(tip);
        filtered.push_back(std::move(fe));
    }

    if (LblPerfProcCountSummary()) {
        LblPerfProcCountSummary().Text(W2H(i18n::TrFmt("gui.perf.procs.summary", saeotTotalCount)));
    }

    // Flicker-free fast path: when the exact list of PIDs, theme, and language match existing rows,
    // update ONLY changed TextBlock cells in-place without clearing or recreating any ListViewItem!
    bool canUpdateInPlace = (m_perfProcRows.size() == filtered.size()) &&
                            (m_perfProcRowsDark == dark) &&
                            (m_perfProcRowsLang == curLang);
    if (canUpdateInPlace) {
        for (size_t i = 0; i < filtered.size(); ++i) {
            if (m_perfProcRows[i].pid != filtered[i].proc->pid ||
                m_perfProcRows[i].procLower != filtered[i].procLower ||
                m_perfProcRows[i].lastMode != filtered[i].modeText) {
                canUpdateInPlace = false;
                break;
            }
        }
    }

    if (canUpdateInPlace) {
        for (size_t i = 0; i < filtered.size(); ++i) {
            auto& ui = m_perfProcRows[i];
            const auto& fe = filtered[i];
            if (ui.lastCpu != fe.cpuStr && ui.tbCpu) {
                ui.tbCpu.Text(W2H(fe.cpuStr));
                ui.lastCpu = fe.cpuStr;
            }
            if (ui.lastGpu != fe.gpuStr && ui.tbGpu) {
                ui.tbGpu.Text(W2H(fe.gpuStr));
                ui.lastGpu = fe.gpuStr;
            }
            if (ui.lastMem != fe.memStr && ui.tbMem) {
                ui.tbMem.Text(W2H(fe.memStr));
                ui.lastMem = fe.memStr;
            }
            if (ui.lastIo != fe.ioStr && ui.tbIo) {
                ui.tbIo.Text(W2H(fe.ioStr));
                ui.lastIo = fe.ioStr;
            }
            if (ui.lastTitle != fe.titleStr && ui.tbTitle) {
                ui.tbTitle.Text(W2H(fe.titleStr));
                ui.lastTitle = fe.titleStr;
            }
            if (ui.lastTip != fe.tipStr && ui.row) {
                ToolTipService::SetToolTip(ui.row, box_value(W2H(fe.tipStr)));
                ui.lastTip = fe.tipStr;
            }
        }
    } else {
        auto makeColDef = [](double w, bool star) {
            ColumnDefinition cd;
            cd.Width(star ? GridLength{ 1.0, GridUnitType::Star } : GridLength{ w, GridUnitType::Pixel });
            return cd;
        };

        ListPerfProcs().Items().Clear();
        m_perfProcRows.clear();
        m_perfProcRows.reserve(filtered.size());
        m_perfProcRowsDark = dark;
        m_perfProcRowsLang = curLang;

        for (const auto& fe : filtered) {
            const auto& p = *fe.proc;
            Grid row;
            row.ColumnSpacing(8);
            row.Padding({ 4, 5, 4, 5 });
            row.ColumnDefinitions().Append(makeColDef(150, false));
            row.ColumnDefinitions().Append(makeColDef(62,  false));
            row.ColumnDefinitions().Append(makeColDef(56,  false));
            row.ColumnDefinitions().Append(makeColDef(134, false));
            row.ColumnDefinitions().Append(makeColDef(72,  false));
            row.ColumnDefinitions().Append(makeColDef(72,  false));
            row.ColumnDefinitions().Append(makeColDef(86,  false));
            row.ColumnDefinitions().Append(makeColDef(84,  false));
            row.ColumnDefinitions().Append(makeColDef(0,   true));

            auto addCell = [&](int col, const std::wstring& txt, bool rightAlign = false, bool bold = false, bool mono = false) -> TextBlock {
                TextBlock tb;
                tb.Text(W2H(txt));
                tb.FontSize(11.5);
                tb.TextTrimming(TextTrimming::CharacterEllipsis);
                tb.VerticalAlignment(VerticalAlignment::Center);
                if (rightAlign) tb.HorizontalAlignment(HorizontalAlignment::Right);
                if (bold)       tb.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
                if (mono)       tb.FontFamily(FontFamily(L"Consolas"));
                Grid::SetColumn(tb, col);
                row.Children().Append(tb);
                return tb;
            };

            addCell(0, p.procName, false, true, false);
            addCell(1, std::to_wstring(p.pid), true, false, true);
            addCell(2, p.arch, false, false, true);

            {
                const ToneBrushes tb = GetToneBrushes(fe.modeTone, dark);
                Border pill;
                pill.CornerRadius({ 6, 6, 6, 6 });
                pill.Padding({ 7, 2, 7, 2 });
                pill.BorderThickness({ 1, 1, 1, 1 });
                pill.Background(tb.bg);
                pill.BorderBrush(tb.border);
                pill.HorizontalAlignment(HorizontalAlignment::Left);
                pill.VerticalAlignment(VerticalAlignment::Center);
                TextBlock ptb;
                ptb.Text(W2H(fe.modeText));
                ptb.FontSize(10.5);
                ptb.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
                ptb.Foreground(tb.title);
                ptb.TextTrimming(TextTrimming::CharacterEllipsis);
                pill.Child(ptb);
                Grid::SetColumn(pill, 3);
                row.Children().Append(pill);
            }

            PerfProcRowUi ui{};
            ui.pid       = p.pid;
            ui.procLower = fe.procLower;
            ui.lastMode  = fe.modeText;
            ui.lastCpu   = fe.cpuStr;
            ui.lastGpu   = fe.gpuStr;
            ui.lastMem   = fe.memStr;
            ui.lastIo    = fe.ioStr;
            ui.lastTitle = fe.titleStr;
            ui.lastTip   = fe.tipStr;
            ui.row       = row;
            ui.tbCpu     = addCell(4, fe.cpuStr,   true,  false, true);
            ui.tbGpu     = addCell(5, fe.gpuStr,   true,  false, true);
            ui.tbMem     = addCell(6, fe.memStr,   true,  false, true);
            ui.tbIo      = addCell(7, fe.ioStr,    true,  false, true);
            ui.tbTitle   = addCell(8, fe.titleStr, false, false, false);

            ToolTipService::SetToolTip(row, box_value(W2H(fe.tipStr)));
            ListPerfProcs().Items().Append(row);
            m_perfProcRows.push_back(std::move(ui));
        }
    }

    if (LblPerfProcsEmpty()) {
        LblPerfProcsEmpty().Text(W2H(i18n::Tr(query.empty() ? "gui.perf.procs.empty" : "gui.perf.procs.no_match")));
        LblPerfProcsEmpty().Visibility(filtered.empty() ? Visibility::Visible : Visibility::Collapsed);
    }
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
        hdr = i18n::TrFmt(m_updResult.isChannelSwitch ? "gui.upd.switch_hdr" : "gui.upd.avail_hdr",
                          chShort.c_str(), m_updResult.latestTag.c_str());
        double mb = static_cast<double>(m_updResult.setupSizeBytes) / (1024.0 * 1024.0);
        sub = i18n::TrFmt(m_updResult.isChannelSwitch ? "gui.upd.switch_sub" : "gui.upd.avail_sub",
                          kAppVersionW, m_updResult.latestTag.c_str(), m_updResult.publishedAt.c_str(), mb);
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

    // Strictly hide "Upgrade Now" unless a downloadable release exists on the active channel!
    const Visibility wantUpgradeVis = pol.showUpgradeBtn ? Visibility::Visible : Visibility::Collapsed;
    const bool visChanged = (BtnUpgradeNow().Visibility() != wantUpgradeVis);
    SetButtonLabel(BtnUpgradeNow(), i18n::Tr(m_updResult.isChannelSwitch ? "gui.upd.btn_install_release" : "gui.upd.btn_upgrade"));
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

    ActionChangeUpdateChannel(ch, /*triggerAsyncCheck=*/false);
    // Reset phase/cooldown & immediately recheck ONCE on the newly selected channel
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
// PAGE 5: General (Appearance, Updates, Developer Info & User Terms)
// ============================================================================
void MainWindow::RefreshTermsAndAbout() {
    if (LblGenDevBuildVal()) {
        const std::wstring chLabel = kAppIsBetaBuild ? L"Beta" : L"Release";
        std::wstring buildLine = std::wstring(L"v") + kAppVersionW + L" · " + chLabel +
                                 L" · " + GetUpdaterArchTagW() + L" · MSVC C++20";
        LblGenDevBuildVal().Text(W2H(buildLine));
    }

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

void MainWindow::OnGenOpenAuthorClick(IInspectable const&, RoutedEventArgs const&) {
    ShellExecuteW(nullptr, L"open", L"https://github.com/sky923", nullptr, nullptr, SW_SHOWNORMAL);
}

void MainWindow::OnGenOpenGithubClick(IInspectable const&, RoutedEventArgs const&) {
    ShellExecuteW(nullptr, L"open", L"https://github.com/sky923/saeot", nullptr, nullptr, SW_SHOWNORMAL);
}

void MainWindow::OnGenOpenWebsiteClick(IInspectable const&, RoutedEventArgs const&) {
    ShellExecuteW(nullptr, L"open", L"https://sky923.github.io/saeot/", nullptr, nullptr, SW_SHOWNORMAL);
}

void MainWindow::OnGenOpenIssuesClick(IInspectable const&, RoutedEventArgs const&) {
    ShellExecuteW(nullptr, L"open", L"https://github.com/sky923/saeot/issues", nullptr, nullptr, SW_SHOWNORMAL);
}

void MainWindow::OnGenCopyDevInfoClick(IInspectable const&, RoutedEventArgs const&) {
    const std::wstring chLabel = kAppIsBetaBuild ? L"Beta" : L"Release";
    std::wstring info;
    info += L"saeot (새옷) v" + std::wstring(kAppVersionW) + L" (" + chLabel + L", " + GetUpdaterArchTagW() + L")\n";
    info += L"Developer: sky923 (https://github.com/sky923)\n";
    info += L"Copyright: " + std::wstring(kAppCopyrightW) + L"\n";
    info += L"License: MIT License\n";
    info += L"Repository: https://github.com/sky923/saeot\n";
    info += L"Website: https://sky923.github.io/saeot/\n";
    info += L"UI & Language: C++20 · WinUI 3 · Windows App SDK (C++/WinRT)\n";
    info += L"Core Engines: FreeType 2.13.3 · MinHook 1.3.4\n";
    info += L"Rendering Pipeline: DirectWrite · DWriteCore · GDI · GDI+ · Uniscribe · UxTheme · Direct2D\n";
    if (CopyWideTextToClipboard(m_hwnd, info)) {
        FlashButtonCopied(BtnGenCopyDevInfo(), L"gui.gen.dev.btn_copy");
    }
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

    Border recommendCard;
    recommendCard.CornerRadius({ 8, 8, 8, 8 });
    recommendCard.Padding({ 12, 10, 12, 10 });
    recommendCard.BorderThickness({ 1, 1, 1, 1 });
    StackPanel recSp;
    recSp.Spacing(4);
    TextBlock recTitle;
    recTitle.FontSize(12.5);
    recTitle.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    recTitle.TextWrapping(TextWrapping::Wrap);
    recTitle.Text(W2H(i18n::Tr("gui.rst.recommend_title")));
    TextBlock recBody;
    recBody.FontSize(12);
    recBody.TextWrapping(TextWrapping::Wrap);
    recBody.Text(W2H(i18n::Tr("gui.rst.recommend_msg") + L"\n" + i18n::Tr("gui.rst.explorer_hint")));
    recSp.Children().Append(recTitle);
    recSp.Children().Append(recBody);
    recommendCard.Child(recSp);
    ApplySemanticCardStyle(recommendCard, recTitle, L"Blue");
    root.Children().Append(recommendCard);

    ListView lv;
    lv.MaxHeight(200);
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
        lv.Visibility(need ? Visibility::Visible : Visibility::Collapsed);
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
    dlg.RequestedTheme(Backend().uiDarkMode ? ElementTheme::Dark : ElementTheme::Light);
    dlg.Title(box_value(W2H(i18n::Tr("gui.rst.dlg_title"))));
    dlg.Content(root);
    dlg.PrimaryButtonText(W2H(i18n::Tr("gui.rst.btn_restart_sys")));
    dlg.SecondaryButtonText(W2H(i18n::Tr("gui.rst.btn_restart_exp")));
    dlg.CloseButtonText(W2H(i18n::Tr("gui.rst.btn_later")));
    dlg.DefaultButton(ContentDialogButton::Close);
    dlg.Closed([this](auto&&, auto&&) { m_postUpgradeDialogOpen = false; });

    auto asyncOp = dlg.ShowAsync();
    auto disp = m_dispatcher;
    asyncOp.Completed([this, disp](winrt::Windows::Foundation::IAsyncOperation<ContentDialogResult> const& op,
                                   winrt::Windows::Foundation::AsyncStatus status) {
        ContentDialogResult res = ContentDialogResult::None;
        if (status == winrt::Windows::Foundation::AsyncStatus::Completed) {
            try { res = op.GetResults(); } catch (...) {}
        }
        if (res == ContentDialogResult::Primary) {
            saeot::setup::InitiateSystemRestart();
        } else if (res == ContentDialogResult::Secondary) {
            std::thread([]() {
                saeot::setup::RestartExplorerShellGracefully();
            }).detach();
        }
        if (disp) {
            disp.TryEnqueue([this]() { m_postUpgradeDialogOpen = false; });
        }
    });
}

// ============================================================================
// Page 1B: Font Substitution (Windows UI System Fonts + Other: Common & Rules)
// ============================================================================

static std::wstring FormatWinUiComponentShortName(WinUiFontComponent c) {
    switch (c) {
        case WinUiFontComponent::SystemUi:     return i18n::Tr("gui.fontsub.winui.comp.system");
        case WinUiFontComponent::Caption:      return i18n::Tr("gui.fontsub.winui.comp.caption");
        case WinUiFontComponent::SmallCaption: return i18n::Tr("gui.fontsub.winui.comp.smcaption");
        case WinUiFontComponent::Menu:         return i18n::Tr("gui.fontsub.winui.comp.menu");
        case WinUiFontComponent::Message:      return i18n::Tr("gui.fontsub.winui.comp.message");
        case WinUiFontComponent::Status:       return i18n::Tr("gui.fontsub.winui.comp.status");
        case WinUiFontComponent::Icon:         return i18n::Tr("gui.fontsub.winui.comp.icon");
        default:                               return L"";
    }
}

static std::wstring LocalizeWinUiConflictSummary(const std::wstring& rawSummary) {
    // Raw summary from AnalyzeFontSubstitutionPriorities has "IniKey:Font, IniKey2:Font2".
    std::wstring out;
    size_t pos = 0;
    while (pos <= rawSummary.size()) {
        size_t comma = rawSummary.find(L',', pos);
        std::wstring part = TrimFontName((comma == std::wstring::npos) ? rawSummary.substr(pos) : rawSummary.substr(pos, comma - pos));
        if (!part.empty()) {
            size_t colon = part.find(L':');
            std::wstring formatted = part;
            if (colon != std::wstring::npos) {
                std::wstring key  = TrimFontName(part.substr(0, colon));
                std::wstring font = TrimFontName(part.substr(colon + 1));
                WinUiFontComponent comp = WinUiFontComponent::SystemUi;
                if (ParseWinUiComponentKey(key, comp)) {
                    std::wstring compTitle = FormatWinUiComponentShortName(comp);
                    // Keep the concise part before '(' for readability
                    size_t paren = compTitle.find(L'(');
                    if (paren != std::wstring::npos && paren > 1) {
                        compTitle = TrimFontName(compTitle.substr(0, paren));
                    }
                    formatted = compTitle + L" → " + font;
                }
            }
            if (!out.empty()) out += L", ";
            out += formatted;
        }
        if (comma == std::wstring::npos) break;
        pos = comma + 1;
    }
    return out;
}

static std::wstring FormatRuleIndexListHuman(const std::vector<size_t>& indices) {
    std::wstring out;
    for (size_t i = 0; i < indices.size(); ++i) {
        if (i > 0) out += L" \u2192 ";
        out += L"#" + std::to_wstring(indices[i] + 1u);
    }
    return out;
}

static std::wstring FormatCycleIssueText(const FontSubCycleIssue& iss) {
    const std::wstring rulesStr = FormatRuleIndexListHuman(iss.involvedRuleIndices);
    switch (iss.kind) {
        case FontSubCycleKind::SelfCycle:
            return i18n::TrFmt("gui.fontsub.cycle.self_warn",
                iss.offendingFont.c_str(), iss.cycleChainText.c_str());
        case FontSubCycleKind::RuleCycle:
            return i18n::TrFmt("gui.fontsub.cycle.rule_warn",
                rulesStr.c_str(), iss.offendingFont.c_str(), iss.cycleChainText.c_str());
        case FontSubCycleKind::LeadsIntoCycle:
            if (iss.involvedRuleIndices.empty()) {
                return i18n::TrFmt("gui.fontsub.cycle.cross_tier_warn",
                    iss.offendingFont.c_str(), iss.cycleChainText.c_str());
            }
            return i18n::TrFmt("gui.fontsub.cycle.leads_warn",
                rulesStr.c_str(), iss.offendingFont.c_str(), iss.cycleChainText.c_str());
        case FontSubCycleKind::CrossTierCycle:
            return i18n::TrFmt("gui.fontsub.cycle.cross_tier_warn",
                iss.offendingFont.c_str(), iss.cycleChainText.c_str());
        case FontSubCycleKind::ChainedTargetNotice:
            return i18n::TrFmt("gui.fontsub.cycle.chain_notice",
                rulesStr.c_str(), iss.offendingFont.c_str(), iss.cycleChainText.c_str());
        case FontSubCycleKind::RegionFallbackSelf:
            return i18n::TrFmt("gui.fontsub.cycle.region_self_warn",
                iss.offendingFont.c_str(), iss.cycleChainText.c_str());
        case FontSubCycleKind::RegionFallbackSource:
            return i18n::TrFmt("gui.fontsub.cycle.region_source_warn",
                iss.offendingFont.c_str(), iss.cycleChainText.c_str());
        case FontSubCycleKind::RegionFallbackCycle:
            if (iss.involvedRuleIndices.empty()) {
                return i18n::TrFmt("gui.fontsub.cycle.region_cycle_cross_warn",
                    iss.offendingFont.c_str(), iss.cycleChainText.c_str());
            }
            return i18n::TrFmt("gui.fontsub.cycle.region_cycle_warn",
                rulesStr.c_str(), iss.offendingFont.c_str(), iss.cycleChainText.c_str());
        default:
            return {};
    }
}

static std::wstring FormatPriorityAdjustmentsText(const std::vector<FontPriorityAdjustment>& adjustments) {
    std::wstring out;
    const std::wstring sysDefLabel = i18n::Tr("gui.fontsub.winui.preview.badge_default");
    for (const auto& adj : adjustments) {
        std::wstring line;
        const size_t ruleNo = adj.ruleIndex + 1u;
        switch (adj.kind) {
            case PriorityAdjustmentKind::TargetRedirectedByCustomRule:
                line = i18n::TrFmt("gui.fontsub.adj.target_redirected",
                    adj.configuredFont.c_str(),
                    ruleNo,
                    adj.effectiveFont.c_str(),
                    adj.effectiveFont.c_str());
                break;
            case PriorityAdjustmentKind::TargetClearedByCustomRule:
                line = i18n::TrFmt("gui.fontsub.adj.target_cleared",
                    adj.configuredFont.c_str(),
                    ruleNo);
                break;
            case PriorityAdjustmentKind::TargetBlockedByCycle:
                line = i18n::TrFmt("gui.fontsub.adj.target_blocked_cycle",
                    adj.configuredFont.c_str(),
                    ruleNo,
                    adj.conflictingSource.c_str());
                break;
            case PriorityAdjustmentKind::SystemSourceOverriddenByCustom: {
                const std::wstring ruleTgt = adj.ruleTargetFont.empty() ? sysDefLabel : adj.ruleTargetFont;
                line = i18n::TrFmt("gui.fontsub.adj.sys_source_override",
                    adj.conflictingSource.c_str(),
                    ruleNo,
                    ruleTgt.c_str(),
                    adj.configuredFont.c_str());
                break;
            }
            case PriorityAdjustmentKind::StylePartiallyOverriddenByCustom: {
                const std::wstring ruleTgt = adj.ruleTargetFont.empty() ? sysDefLabel : adj.ruleTargetFont;
                line = i18n::TrFmt("gui.fontsub.adj.style_partial_custom",
                    adj.conflictingSource.c_str(),
                    ruleNo,
                    ruleTgt.c_str());
                break;
            }
            case PriorityAdjustmentKind::StyleOverriddenByWinUi: {
                const std::wstring localizedWinUi = LocalizeWinUiConflictSummary(adj.conflictingSource);
                line = i18n::TrFmt("gui.fontsub.adj.style_overridden_winui",
                    localizedWinUi.c_str());
                break;
            }
            default:
                break;
        }
        if (!line.empty()) {
            if (!out.empty()) out += L"\n";
            out += L"⚠ " + line;
        }
    }
    return out;
}

static std::wstring FormatFontGaspWarningText(const std::wstring& fontName) {
    if (fontName.empty()) return {};
    switch (GetInstalledFontGdiStandardGaspSupport(fontName)) {
        case FontGdiStandardGaspSupport::MissingGaspTable:
            return i18n::Tr("gui.fontsub.gasp.missing_warn");
        case FontGdiStandardGaspSupport::NoGrayscaleAtUiSizes:
            return i18n::Tr("gui.fontsub.gasp.no_ui_gray_warn");
        default:
            return {};
    }
}

static std::wstring FormatSlotCycleAndAdjustmentsText(
    const std::vector<FontSubCycleIssue>& slotCycleIssues,
    const std::vector<FontPriorityAdjustment>& adjustments,
    bool& outHasCycleBlock)
{
    outHasCycleBlock = false;
    std::wstring out;
    for (const auto& iss : slotCycleIssues) {
        if (iss.isRegionFallback) continue;
        const std::wstring msg = FormatCycleIssueText(iss);
        if (msg.empty()) continue;
        if (iss.blocksAtRuntime) outHasCycleBlock = true;
        if (!out.empty()) out += L"\n";
        out += std::wstring(iss.blocksAtRuntime ? L"\u26A0 " : L"\u24D8 ") + msg;
    }
    const bool hasExplicitSlotCycle = outHasCycleBlock;
    std::vector<FontPriorityAdjustment> filtered;
    filtered.reserve(adjustments.size());
    for (const auto& a : adjustments) {
        if (a.kind == PriorityAdjustmentKind::TargetBlockedByCycle) {
            outHasCycleBlock = true;
            if (hasExplicitSlotCycle) continue; // Already explained with full chain above
        }
        filtered.push_back(a);
    }
    const std::wstring adjText = FormatPriorityAdjustmentsText(filtered);
    if (!adjText.empty()) {
        if (!out.empty()) out += L"\n";
        out += adjText;
    }
    return out;
}

void MainWindow::SelectFontSubSubTab(int tabIdx) {
    DismissAllOpenDropdowns();
    CancelOrFlushActiveInlineEditor(/*commitIfNewSource=*/false);
    RevertUncommittedPersistentFontBoxes();
    m_fontSubActiveTab = (tabIdx >= 0 && tabIdx <= 2) ? tabIdx : 0;
    if (PanelFontSubRulesTab())  PanelFontSubRulesTab().Visibility (m_fontSubActiveTab == 0 ? Visibility::Visible : Visibility::Collapsed);
    if (PanelFontSubWinUiTab())  PanelFontSubWinUiTab().Visibility (m_fontSubActiveTab == 1 ? Visibility::Visible : Visibility::Collapsed);
    if (PanelFontSubCommonTab()) PanelFontSubCommonTab().Visibility(m_fontSubActiveTab == 2 ? Visibility::Visible : Visibility::Collapsed);
    UpdateFontSubTabChrome();
    ScheduleScrollDepthShadowUpdate();
}

void MainWindow::UpdateFontSubTabChrome() {
    const bool dark = Backend().uiDarkMode;
    const auto& pal = GetCurrentThemePalette(dark);
    const ToneBrushes emeraldTb = GetToneBrushes(L"Emerald", dark);
    const ToneBrushes blueTb    = GetToneBrushes(L"Blue", dark);
    const ToneBrushes amberTb   = GetToneBrushes(L"Amber", dark);
    const ToneBrushes redTb     = GetToneBrushes(L"Red", dark);
    const FontSubCycleReport tabCycleRep = AnalyzeFontSubstitutionCycles(m_fontSubDraft);
    const bool rulesHasCycle  = tabCycleRep.HasBlockingCycleInTier(FontSubOwnerTier::CustomRule);
    const bool winUiHasCycle  = tabCycleRep.HasBlockingCycleInTier(FontSubOwnerTier::WinUiComponent);
    const bool commonHasCycle = tabCycleRep.HasBlockingCycleInTier(FontSubOwnerTier::CommonStyle);
    const SolidColorBrush pageBg        = MakeBrushRgb(pal.surface.cardBg);
    const SolidColorBrush pageBorder    = MakeBrushRgb(pal.surface.cardBorder);
    const SolidColorBrush stripBg       = MakeBrushRgb(pal.surface.tabStripBg);
    const SolidColorBrush hoverBg       = MakeBrushRgb(pal.surface.tabHoverBg);
    const SolidColorBrush activeFg      = dark ? MakeBrush(248, 250, 252)  : MakeBrush(15, 23, 42);
    const SolidColorBrush hoverFg       = dark ? MakeBrush(226, 232, 240)  : MakeBrush(51, 65, 85);
    const SolidColorBrush mutedFg       = MakeBrushRgb(pal.surface.mutedText);
    const SolidColorBrush sepBrush      = MakeBrushRgb(pal.surface.cardBorder);
    const SolidColorBrush transparentBr = SolidColorBrush(winrt::Microsoft::UI::Colors::Transparent());

    if (PillPriorityTier1() && LblPriorityTier1()) {
        PillPriorityTier1().Background(emeraldTb.bg);
        PillPriorityTier1().BorderBrush(emeraldTb.border);
        LblPriorityTier1().Foreground(emeraldTb.title);
    }
    if (PillPriorityTier2() && LblPriorityTier2()) {
        PillPriorityTier2().Background(blueTb.bg);
        PillPriorityTier2().BorderBrush(blueTb.border);
        LblPriorityTier2().Foreground(blueTb.title);
    }
    if (PillPriorityTier3() && LblPriorityTier3()) {
        PillPriorityTier3().Background(amberTb.bg);
        PillPriorityTier3().BorderBrush(amberTb.border);
        LblPriorityTier3().Foreground(amberTb.title);
    }
    if (IconFontSubPriority()) {
        IconFontSubPriority().Foreground(emeraldTb.dot);
    }

    if (FontSubTabStripBg()) {
        FontSubTabStripBg().Background(stripBg);
        FontSubTabStripBg().BorderBrush(pageBorder);
    }
    if (TabStripBottomHairline()) {
        TabStripBottomHairline().Background(pageBorder);
    }
    if (FontSubConnectedPageFrame()) {
        FontSubConnectedPageFrame().Background(pageBg);
        FontSubConnectedPageFrame().BorderBrush(pageBorder);
    }

    auto styleChromeTab = [&](Border const& tab, TextBlock const& lbl,
                              int idx, bool hasCycleWarn,
                              const std::wstring& baseTitle)
    {
        if (!tab) return;
        const bool active  = (m_fontSubActiveTab == idx);
        const bool hovered = (!active && m_fontSubHoveredTab == idx);
        if (lbl) {
            lbl.Text(W2H(hasCycleWarn ? (L"\u26A0 " + baseTitle) : baseTitle));
        }
        if (active) {
            tab.Background(pageBg);
            tab.BorderBrush(pageBorder);
            tab.CornerRadius({ 9, 9, 0, 0 });
            tab.Margin({ 0, 0, 0, 0 }); // Covers TabStripBottomHairline directly for a 0px seamless Chrome weld!
            Canvas::SetZIndex(tab, 3);
            if (lbl) {
                lbl.Foreground(hasCycleWarn ? redTb.title : activeFg);
                lbl.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
            }
        } else {
            tab.Background(hovered ? hoverBg : transparentBr);
            tab.BorderBrush(transparentBr);
            tab.CornerRadius({ 8, 8, 0, 0 });
            tab.Margin({ 2, 3, 2, 1 });
            Canvas::SetZIndex(tab, 0);
            if (lbl) {
                lbl.Foreground(hasCycleWarn ? redTb.title : (hovered ? hoverFg : mutedFg));
                lbl.FontWeight(hasCycleWarn ? winrt::Windows::UI::Text::FontWeights::SemiBold()
                                            : winrt::Windows::UI::Text::FontWeights::Normal());
            }
        }
    };

    styleChromeTab(TabFontSubRules(),  LblFontSubTabRules(),  0, rulesHasCycle,  i18n::Tr("gui.fontsub.tab.rules"));
    styleChromeTab(TabFontSubWinUi(),  LblFontSubTabWinUi(),  1, winUiHasCycle,  i18n::Tr("gui.fontsub.tab.winui"));
    styleChromeTab(TabFontSubCommon(), LblFontSubTabCommon(), 2, commonHasCycle, i18n::Tr("gui.fontsub.tab.common"));

    size_t nRulesActive = 0, nWinUiActive = 0, nCommonActive = 0;
    CountActiveFontSubReplacements(&nRulesActive, &nWinUiActive, &nCommonActive);
    const std::wstring tabAsteriskTip = i18n::Tr("gui.fontsub.replaced_badge_tip");
    StyleFontSubAsteriskBadge(BadgeTabRulesReplaced(),  IconTabRulesReplaced(),  nRulesActive  > 0, dark, tabAsteriskTip);
    StyleFontSubAsteriskBadge(BadgeTabWinUiReplaced(),  IconTabWinUiReplaced(),  nWinUiActive  > 0, dark, tabAsteriskTip);
    StyleFontSubAsteriskBadge(BadgeTabCommonReplaced(), IconTabCommonReplaced(), nCommonActive > 0, dark, tabAsteriskTip);

    // Chrome-style vertical dividers appear ONLY between two adjacent inactive & non-hovered tabs
    if (SepFontSubTab01()) {
        SepFontSubTab01().Background(sepBrush);
        const bool show01 = (m_fontSubActiveTab == 2 && m_fontSubHoveredTab != 0 && m_fontSubHoveredTab != 1);
        SepFontSubTab01().Opacity(show01 ? 1.0 : 0.0);
    }
    if (SepFontSubTab12()) {
        SepFontSubTab12().Background(sepBrush);
        const bool show12 = (m_fontSubActiveTab == 0 && m_fontSubHoveredTab != 1 && m_fontSubHoveredTab != 2);
        SepFontSubTab12().Opacity(show12 ? 1.0 : 0.0);
    }
}

void MainWindow::OnFontSubTabRulesClick(IInspectable const&, RoutedEventArgs const&) {
    if (m_fontSubActiveTab == 0) return;
    SelectFontSubSubTab(0);
    RefreshFontSubPriorityAndPreviews();
    RebuildFontSubRuleList();
}

void MainWindow::OnFontSubTabWinUiClick(IInspectable const&, RoutedEventArgs const&) {
    if (m_fontSubActiveTab == 1) return;
    SelectFontSubSubTab(1);
    RefreshFontSubPriorityAndPreviews();
}

void MainWindow::OnFontSubTabCommonClick(IInspectable const&, RoutedEventArgs const&) {
    if (m_fontSubActiveTab == 2) return;
    SelectFontSubSubTab(2);
    RefreshFontSubPriorityAndPreviews();
}

void MainWindow::OnFontSubTabBorderTapped(IInspectable const& sender, TappedRoutedEventArgs const& e) {
    if (e.Handled()) return;
    if (auto b = sender.try_as<FrameworkElement>()) {
        if (auto tag = b.Tag().try_as<hstring>()) {
            const int idx = _wtoi(tag->c_str());
            if (idx == m_fontSubActiveTab) return;
            if (idx == 0) {
                SelectFontSubSubTab(0);
                RefreshFontSubPriorityAndPreviews();
                RebuildFontSubRuleList();
            } else if (idx == 1) {
                SelectFontSubSubTab(1);
                RefreshFontSubPriorityAndPreviews();
            } else if (idx == 2) {
                SelectFontSubSubTab(2);
                RefreshFontSubPriorityAndPreviews();
            }
        }
    }
}

void MainWindow::OnFontSubTabCheckBoxTapped(IInspectable const&, TappedRoutedEventArgs const& e) {
    // Keep toggling a tab's enable checkbox independent from switching tabs
    e.Handled(true);
}

void MainWindow::OnFontSubTabPointerEntered(IInspectable const& sender, PointerRoutedEventArgs const&) {
    if (auto b = sender.try_as<FrameworkElement>()) {
        if (auto tag = b.Tag().try_as<hstring>()) {
            const int idx = _wtoi(tag->c_str());
            if (m_fontSubHoveredTab != idx) {
                m_fontSubHoveredTab = idx;
                UpdateFontSubTabChrome();
            }
        }
    }
}

void MainWindow::OnFontSubTabPointerExited(IInspectable const& sender, PointerRoutedEventArgs const&) {
    if (auto b = sender.try_as<FrameworkElement>()) {
        if (auto tag = b.Tag().try_as<hstring>()) {
            const int idx = _wtoi(tag->c_str());
            if (m_fontSubHoveredTab == idx) {
                m_fontSubHoveredTab = -1;
                UpdateFontSubTabChrome();
            }
        }
    }
}

void MainWindow::OnRulesFontEnableChanged(IInspectable const&, RoutedEventArgs const&) {
    if (m_syncingUi) return;
    const bool checked = ChkRulesFontEnable().IsChecked().Value();
    if (m_fontSubDraft.rulesEnabled != checked || m_fontSubDraft.enabled != (checked || m_fontSubDraft.winUi.enabled || m_fontSubDraft.commonStyleEnabled)) {
        m_fontSubDraft.rulesEnabled = checked;
        m_fontSubDraft.enabled = m_fontSubDraft.HasAnyCategoryEnabled();
        m_fontSubDirty = true;
        UpdateFontSubTabChrome();
        RefreshFontSubPriorityAndPreviews();
        if (m_currentPage == UiNavPage::FontSubstitution) {
            RebuildFontSubRuleList();
        }
        UpdateFontSubSaveStatusLine();
    }
}

void MainWindow::OnWinUiFontEnableChanged(IInspectable const&, RoutedEventArgs const&) {
    if (m_syncingUi) return;
    const bool checked = ChkWinUiFontEnable().IsChecked().Value();
    if (m_fontSubDraft.winUi.enabled != checked || m_fontSubDraft.enabled != (m_fontSubDraft.rulesEnabled || checked || m_fontSubDraft.commonStyleEnabled)) {
        m_fontSubDraft.winUi.enabled = checked;
        m_fontSubDraft.enabled = m_fontSubDraft.HasAnyCategoryEnabled();
        m_fontSubDirty = true;
        UpdateFontSubTabChrome();
        RefreshFontSubPriorityAndPreviews();
        UpdateFontSubSaveStatusLine();
    }
}

void MainWindow::ParkFontSubFocusNeutrally() {
    try {
        if (auto sink = FontSubFocusSink()) {
            sink.IsTabStop(true);
            sink.Focus(FocusState::Programmatic);
            sink.IsTabStop(false);
        }
    } catch (...) {}
}

void MainWindow::CloseAllFontSubSuggestionLists(AutoSuggestBox const& except) {
    try {
        if (m_winUiCardsBuilt) {
            for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
                if (m_winUiCards[i].box && m_winUiCards[i].box != except && m_winUiCards[i].box.IsSuggestionListOpen()) {
                    m_winUiCards[i].box.IsSuggestionListOpen(false);
                }
            }
        }
        if (AsbCommonSans()  && AsbCommonSans()  != except && AsbCommonSans().IsSuggestionListOpen())  AsbCommonSans().IsSuggestionListOpen(false);
        if (AsbCommonSerif() && AsbCommonSerif() != except && AsbCommonSerif().IsSuggestionListOpen()) AsbCommonSerif().IsSuggestionListOpen(false);
        if (AsbCommonMono()  && AsbCommonMono()  != except && AsbCommonMono().IsSuggestionListOpen())  AsbCommonMono().IsSuggestionListOpen(false);
        if (m_activeInlineEditorBox && m_activeInlineEditorBox != except && m_activeInlineEditorBox.IsSuggestionListOpen()) {
            m_activeInlineEditorBox.IsSuggestionListOpen(false);
        }
    } catch (...) {}
}

void MainWindow::CancelOrFlushActiveInlineEditor(bool commitIfNewSource) {
    if (!m_activeFontEditor.active) {
        m_activeInlineEditorBox = nullptr;
        m_activeInlineSyncCopyPaste = nullptr;
        return;
    }
    const ActiveFontChipEditor ed = m_activeFontEditor;
    AutoSuggestBox box = m_activeInlineEditorBox;
    if (box) {
        try { box.IsSuggestionListOpen(false); } catch (...) {}
    }
    if (commitIfNewSource && box && !ed.isTarget && !ed.isRegionFallback && ed.isAdd) {
        const std::wstring trimmed = TrimFontName(box.Text().c_str());
        if (!trimmed.empty()) {
            CommitActiveChipEditorValue(ed, trimmed);
            return;
        }
    }
    m_activeFontEditor = {};
    m_activeInlineEditorBox = nullptr;
    m_activeInlineSyncCopyPaste = nullptr;
}

void MainWindow::RevertUncommittedPersistentFontBoxes() {
    const bool prevSync = m_syncingUi;
    m_syncingUi = true;
    try {
        if (m_winUiCardsBuilt) {
            for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
                if (m_winUiCards[i].box) {
                    m_winUiCards[i].box.Text(W2H(m_fontSubDraft.winUi.fonts[i]));
                }
            }
        }
        if (AsbCommonSans())  AsbCommonSans().Text (W2H(m_fontSubDraft.sansSerifFont));
        if (AsbCommonSerif()) AsbCommonSerif().Text(W2H(m_fontSubDraft.serifFont));
        if (AsbCommonMono())  AsbCommonMono().Text (W2H(m_fontSubDraft.fixedWidthFont));
    } catch (...) {}
    m_syncingUi = prevSync;

    if (m_winUiCardsBuilt) {
        for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
            if (m_winUiCards[i].syncButtons) m_winUiCards[i].syncButtons();
        }
    }
    for (int i = 0; i < 3; ++i) {
        if (m_commonSyncButtons[i]) m_commonSyncButtons[i]();
    }
}

void MainWindow::ApplyFontSubInputRowsResponsiveLayout(bool stackWinUi, bool stackCommon, bool stackWinUiSystemUi) {
    const GridLength autoLen{ 1.0, GridUnitType::Auto };
    const GridLength zeroLen{ 0.0, GridUnitType::Pixel };
    auto applyRow = [&](Grid const& g, ColumnDefinition const& actionsCol, winrt::SaeotWinUI::WrapPanel const& actionsPanel, bool stacked) {
        if (!g || !actionsCol || !actionsPanel) return;
        if (stacked) {
            actionsCol.Width(zeroLen);
            g.ColumnSpacing(0);
            Grid::SetRow(actionsPanel, 1);
            Grid::SetColumn(actionsPanel, 0);
            actionsPanel.HorizontalAlignment(HorizontalAlignment::Stretch);
        } else {
            actionsCol.Width(autoLen);
            g.ColumnSpacing(6);
            Grid::SetRow(actionsPanel, 0);
            Grid::SetColumn(actionsPanel, 1);
            actionsPanel.HorizontalAlignment(HorizontalAlignment::Left);
        }
    };
    if (m_winUiCardsBuilt) {
        for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
            const bool cardStacked = (i == 0) ? stackWinUiSystemUi : stackWinUi;
            applyRow(m_winUiCards[i].inputGrid, m_winUiCards[i].actionsCol, m_winUiCards[i].actionsPanel, cardStacked);
            if (m_winUiCards[i].headerGrid && m_winUiCards[i].headerBadgeCol && m_winUiCards[i].sizeBadge) {
                if (cardStacked) {
                    m_winUiCards[i].headerBadgeCol.Width(zeroLen);
                    m_winUiCards[i].headerGrid.ColumnSpacing(0);
                    Grid::SetRow(m_winUiCards[i].sizeBadge, 1);
                    Grid::SetColumn(m_winUiCards[i].sizeBadge, 0);
                    m_winUiCards[i].sizeBadge.HorizontalAlignment(HorizontalAlignment::Left);
                } else {
                    m_winUiCards[i].headerBadgeCol.Width(autoLen);
                    m_winUiCards[i].headerGrid.ColumnSpacing(10);
                    Grid::SetRow(m_winUiCards[i].sizeBadge, 0);
                    Grid::SetColumn(m_winUiCards[i].sizeBadge, 1);
                    m_winUiCards[i].sizeBadge.HorizontalAlignment(HorizontalAlignment::Right);
                }
            }
        }
    }
    applyRow(GridCommonSansInput(),  ColCommonSansActions(),  PanelCommonSansActions(),  stackCommon);
    applyRow(GridCommonSerifInput(), ColCommonSerifActions(), PanelCommonSerifActions(), stackCommon);
    applyRow(GridCommonMonoInput(),  ColCommonMonoActions(),  PanelCommonMonoActions(),  stackCommon);
}

void MainWindow::ScrollAutoSuggestListToFont(
    AutoSuggestBox const& box,
    const std::wstring& anchorFontName)
{
    if (!box) return;
    auto disp = m_dispatcher;
    if (!disp) return;

    const uint64_t seq = ++m_fontSuggestScrollSeq;
    const std::wstring trimmed = TrimFontName(anchorFontName);

    auto applyScroll = [this, box, trimmed, seq](bool allowSelect) {
        try {
            if (seq != m_fontSuggestScrollSeq || !box || !box.IsSuggestionListOpen()) return;
            auto src = box.ItemsSource().try_as<winrt::Windows::Foundation::Collections::IVector<IInspectable>>();
            if (!src || src.Size() == 0) return;

            ListView lv = FindAutoSuggestListView(box);
            if (!lv) return;

            if (trimmed.empty()) {
                if (allowSelect) {
                    const bool prevSync = m_syncingUi;
                    m_syncingUi = true;
                    lv.SelectedIndex(-1);
                    m_syncingUi = prevSync;
                }
                lv.UpdateLayout();
                lv.ScrollIntoView(src.GetAt(0), ScrollIntoViewAlignment::Leading);
                if (auto sv = FindDescendantScrollViewer(lv)) {
                    sv.ChangeView(nullptr, 0.0, nullptr, true);
                }
                return;
            }

            const std::wstring anchorLower = ToLowerFontKey(trimmed);
            const std::wstring canonName   = ResolveCanonicalInstalledFontName(trimmed);
            const std::wstring canonLower  = canonName.empty() ? std::wstring{} : ToLowerFontKey(canonName);

            int exactIdx      = -1;
            int prefixIdx     = -1;
            int substrIdx     = -1;
            int lowerBoundIdx = -1;
            const uint32_t n = src.Size();
            for (uint32_t i = 0; i < n; ++i) {
                const std::wstring itemLower = ToLowerFontKey(ExtractSuggestionFontName(src.GetAt(i)));
                if (exactIdx < 0 && (itemLower == anchorLower || (!canonLower.empty() && itemLower == canonLower))) {
                    exactIdx = static_cast<int>(i);
                    break;
                }
                if (prefixIdx < 0 && itemLower.rfind(anchorLower, 0) == 0) {
                    prefixIdx = static_cast<int>(i);
                }
                if (substrIdx < 0 && itemLower.find(anchorLower) != std::wstring::npos) {
                    substrIdx = static_cast<int>(i);
                }
                if (lowerBoundIdx < 0 && itemLower >= anchorLower) {
                    lowerBoundIdx = static_cast<int>(i);
                }
            }

            int bestIdx = exactIdx;
            if (bestIdx < 0) bestIdx = prefixIdx;
            if (bestIdx < 0) bestIdx = substrIdx;
            if (bestIdx < 0) bestIdx = lowerBoundIdx;
            if (bestIdx < 0) bestIdx = static_cast<int>(n) - 1;

            IInspectable targetItem = src.GetAt(static_cast<uint32_t>(bestIdx));
            lv.UpdateLayout();
            if (allowSelect) {
                const bool prevSync = m_syncingUi;
                m_syncingUi = true;
                lv.SelectedIndex(exactIdx >= 0 ? exactIdx : -1);
                m_syncingUi = prevSync;
            }
            lv.ScrollIntoView(targetItem, ScrollIntoViewAlignment::Leading);
            lv.UpdateLayout();

            // Fine-tune exact top alignment inside the popup ScrollViewer so mixed-height
            // font preview rows always place the anchored font at the very top of the viewport.
            if (auto sv = FindDescendantScrollViewer(lv)) {
                if (auto container = lv.ContainerFromIndex(bestIdx).try_as<UIElement>()) {
                    const auto pt = container.TransformToVisual(sv).TransformPoint({ 0.0f, 0.0f });
                    if (std::fabs(pt.Y) > 1.5f) {
                        const double targetOff = std::clamp(
                            sv.VerticalOffset() + static_cast<double>(pt.Y),
                            0.0,
                            std::max(0.0, sv.ScrollableHeight()));
                        sv.ChangeView(nullptr, targetOff, nullptr, true);
                    }
                }
            }
        } catch (...) {}
    };

    // Pass 1 (Normal): runs right after Popup opens; Pass 2 (Low): settles exact offset once
    // virtualized ItemsStackPanel measures the varied-typeface font rows.
    disp.TryEnqueue(DispatcherQueuePriority::Normal, [applyScroll]() { applyScroll(true); });
    disp.TryEnqueue(DispatcherQueuePriority::Low,    [applyScroll]() { applyScroll(false); });
}

void MainWindow::CopyFontNameInternally(const std::wstring& fontName, Button const& sourceBtn) {
    const std::wstring trimmed = TrimFontName(fontName);
    if (trimmed.empty()) return;

    // Strictly stored in an in-app member variable — NEVER touches Windows system clipboard!
    m_internalCopiedFontName = trimmed;

    // Restore any previously flashed copy button immediately
    if (auto prevBtn = m_fontCopyFlashedBtn.get()) {
        try {
            FontIcon ic;
            ic.Glyph(L"\xE8C8");
            ic.FontSize(prevBtn.Width() >= 30.0 ? 13.0 : 12.0);
            prevBtn.Content(ic);
            ToolTipService::SetToolTip(prevBtn, box_value(W2H(i18n::Tr("gui.fontsub.btn.copy_font_tip"))));
        } catch (...) {}
    }
    m_fontCopyFlashedBtn = nullptr;

    if (sourceBtn) {
        try {
            const bool dark = Backend().uiDarkMode;
            const ToneBrushes em = GetToneBrushes(L"Emerald", dark);
            FontIcon okIc;
            okIc.Glyph(L"\xE73E");
            okIc.FontSize(sourceBtn.Width() >= 30.0 ? 13.0 : 12.0);
            okIc.Foreground(em.title);
            sourceBtn.Content(okIc);
            ToolTipService::SetToolTip(sourceBtn, box_value(W2H(
                i18n::TrFmt("gui.fontsub.btn.copied_font_tip", trimmed.c_str()))));
            m_fontCopyFlashedBtn = winrt::make_weak(sourceBtn);

            if (!m_fontCopyFlashTimer) {
                m_fontCopyFlashTimer = DispatcherTimer();
                m_fontCopyFlashTimer.Interval(std::chrono::milliseconds(1100));
                m_fontCopyFlashTimer.Tick([this](auto&&, auto&&) {
                    m_fontCopyFlashTimer.Stop();
                    if (auto b = m_fontCopyFlashedBtn.get()) {
                        try {
                            FontIcon ic;
                            ic.Glyph(L"\xE8C8");
                            ic.FontSize(b.Width() >= 30.0 ? 13.0 : 12.0);
                            b.Content(ic);
                            ToolTipService::SetToolTip(b, box_value(W2H(i18n::Tr("gui.fontsub.btn.copy_font_tip"))));
                        } catch (...) {}
                    }
                    m_fontCopyFlashedBtn = nullptr;
                });
            }
            m_fontCopyFlashTimer.Stop();
            m_fontCopyFlashTimer.Start();
        } catch (...) {}
    }

    SyncAllFontSubCopyPasteButtons();
}

void MainWindow::SyncAllFontSubCopyPasteButtons() {
    if (m_winUiCardsBuilt) {
        for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
            if (m_winUiCards[i].syncButtons) m_winUiCards[i].syncButtons();
        }
    }
    for (int i = 0; i < 3; ++i) {
        if (m_commonSyncButtons[i]) m_commonSyncButtons[i]();
    }
    if (m_activeInlineSyncCopyPaste) {
        m_activeInlineSyncCopyPaste();
    }

    // Update all live dynamic Paste buttons (Rules tab targets & missing-script fallbacks) and prune dead refs
    auto it = m_fontSubDynamicPasteButtons.begin();
    while (it != m_fontSubDynamicPasteButtons.end()) {
        if (auto btn = it->get()) {
            try {
                ApplyFontPasteButtonState(btn, m_internalCopiedFontName);
            } catch (...) {}
            ++it;
        } else {
            it = m_fontSubDynamicPasteButtons.erase(it);
        }
    }
}

Button MainWindow::MakeFontCopyIconButton(const std::wstring& fontName, double sizePx) {
    Button btn;
    FontIcon ic;
    ic.Glyph(L"\xE8C8");
    ic.FontSize(sizePx >= 30.0 ? 13.0 : 12.0);
    btn.Content(ic);
    btn.Width(sizePx);
    btn.Height(sizePx);
    btn.MinWidth(sizePx);
    btn.MinHeight(sizePx);
    btn.Padding({ 0, 0, 0, 0 });
    btn.CornerRadius({ 6, 6, 6, 6 });
    btn.VerticalAlignment(VerticalAlignment::Center);
    btn.IsTabStop(false);
    btn.AllowFocusOnInteraction(false);
    btn.IsEnabled(!TrimFontName(fontName).empty());
    ToolTipService::SetToolTip(btn, box_value(W2H(i18n::Tr("gui.fontsub.btn.copy_font_tip"))));
    btn.Click([this, fontName, btn](IInspectable const&, RoutedEventArgs const&) {
        CopyFontNameInternally(fontName, btn);
    });
    return btn;
}

Button MainWindow::MakeFontPasteIconButton(double sizePx, std::function<void(const std::wstring&)> onPaste) {
    Button btn;
    FontIcon ic;
    ic.Glyph(L"\xE77F");
    ic.FontSize(sizePx >= 30.0 ? 13.0 : 12.0);
    btn.Content(ic);
    btn.Width(sizePx);
    btn.Height(sizePx);
    btn.MinWidth(sizePx);
    btn.MinHeight(sizePx);
    btn.Padding({ 0, 0, 0, 0 });
    btn.CornerRadius({ 6, 6, 6, 6 });
    btn.VerticalAlignment(VerticalAlignment::Center);
    btn.IsTabStop(false);
    btn.AllowFocusOnInteraction(false);
    ApplyFontPasteButtonState(btn, m_internalCopiedFontName);
    if (m_fontSubDynamicPasteButtons.size() > 64) {
        m_fontSubDynamicPasteButtons.erase(
            std::remove_if(m_fontSubDynamicPasteButtons.begin(), m_fontSubDynamicPasteButtons.end(),
                [](auto const& wr) { return !wr.get(); }),
            m_fontSubDynamicPasteButtons.end());
    }
    m_fontSubDynamicPasteButtons.push_back(winrt::make_weak(btn));
    btn.Click([this, onPaste = std::move(onPaste)](IInspectable const&, RoutedEventArgs const&) {
        if (m_internalCopiedFontName.empty()) return;
        CancelOrFlushActiveInlineEditor(/*commitIfNewSource=*/false);
        CloseAllFontSubSuggestionLists();
        m_suppressFontAutoOpenUntilTick = GetTickCount64() + 300;
        ParkFontSubFocusNeutrally();
        onPaste(m_internalCopiedFontName);
    });
    return btn;
}

void MainWindow::WirePersistentTargetFontPicker(
    AutoSuggestBox const& box,
    Button const& copyBtn,
    Button const& pasteBtn,
    Button const& cancelBtn,
    Button const& noneBtn,
    std::function<std::wstring()> getCommitted,
    std::function<void(const std::wstring&)> onCommit,
    std::function<void()>& outSyncButtons)
{
    if (!box || !copyBtn || !pasteBtn || !cancelBtn || !noneBtn) return;

    struct PickerState {
        bool editing = false;
        bool actionBtnPressed = false;
        ULONGLONG actionBtnPressedTick = 0;
        bool lostFocusTimerRunning = false;
    };
    auto st = std::make_shared<PickerState>();

    copyBtn.AllowFocusOnInteraction(false);
    pasteBtn.AllowFocusOnInteraction(false);
    cancelBtn.AllowFocusOnInteraction(false);
    noneBtn.AllowFocusOnInteraction(false);

    auto syncButtons = [this, box, copyBtn, pasteBtn, cancelBtn, noneBtn, getCommitted, st]() {
        const std::wstring committed = TrimFontName(getCommitted());
        const std::wstring curText   = TrimFontName(box.Text().c_str());
        const bool isFocused = IsElementOrDescendantFocused(box);
        const bool isOpen    = box.IsSuggestionListOpen();
        const bool textDiff  = (curText != committed);
        copyBtn.IsEnabled(!curText.empty() || !committed.empty());
        if (m_fontCopyFlashedBtn.get() != copyBtn) {
            ToolTipService::SetToolTip(copyBtn, box_value(W2H(i18n::Tr("gui.fontsub.btn.copy_font_tip"))));
        }
        ApplyFontPasteButtonState(pasteBtn, m_internalCopiedFontName);
        cancelBtn.IsEnabled(st->editing || isFocused || isOpen || textDiff);
        noneBtn.IsEnabled(!committed.empty() || !curText.empty() || isOpen || isFocused);
    };
    outSyncButtons = syncButtons;

    auto openDropdownForPicker = [this, box, getCommitted, st, syncButtons](bool showAllIfUnchanged) {
        if (GetTickCount64() < m_suppressFontAutoOpenUntilTick) return;
        const std::wstring committed = TrimFontName(getCommitted());
        const std::wstring curText   = TrimFontName(box.Text().c_str());
        const std::wstring query     = (showAllIfUnchanged && curText == committed) ? std::wstring{} : curText;
        PopulateAutoSuggestItems(box, query, false);
        if (auto src = box.ItemsSource().try_as<winrt::Windows::Foundation::Collections::IVector<IInspectable>>()) {
            if (src.Size() > 0) {
                box.IsSuggestionListOpen(true);
                ScrollAutoSuggestListToFont(box, !curText.empty() ? curText : committed);
            }
        }
        st->editing = true;
        syncButtons();
    };

    // Open suggestion list ONLY on explicit user click on this input box (NEVER on programmatic GotFocus!)
    box.AddHandler(
        UIElement::PointerPressedEvent(),
        box_value(PointerEventHandler([this, box, openDropdownForPicker, st, syncButtons](IInspectable const&, PointerRoutedEventArgs const&) {
            CloseAllFontSubSuggestionLists(box);
            if (m_activeFontEditor.active) {
                CancelOrFlushActiveInlineEditor(/*commitIfNewSource=*/false);
                ScheduleRefreshFontSubPriorityAndPreviews();
            }
            st->editing = true;
            syncButtons();
            if (box.IsSuggestionListOpen()) return;
            auto disp = m_dispatcher;
            if (!disp) return;
            disp.TryEnqueue([this, box, openDropdownForPicker]() {
                try {
                    if (box && !box.IsSuggestionListOpen() && IsElementOrDescendantFocused(box)) {
                        openDropdownForPicker(/*showAllIfUnchanged=*/true);
                    }
                } catch (...) {}
            });
        })),
        true);

    // NEVER auto-open the suggestion list inside GotFocus so sibling boxes never pop open unexpectedly
    // when another edit cancels, clears, or closes.
    box.GotFocus([st, syncButtons](IInspectable const&, RoutedEventArgs const&) {
        st->actionBtnPressed = false;
        syncButtons();
    });

    // TextChanged ONLY filters suggestions and refreshes button states — never mutates m_fontSubDraft,
    // so abandoning an edit always preserves the previously applied replacement font.
    box.TextChanged([this, st, syncButtons](AutoSuggestBox const& sender, AutoSuggestBoxTextChangedEventArgs const& args) {
        if (m_syncingUi) {
            syncButtons();
            return;
        }
        if (args.Reason() == AutoSuggestionBoxTextChangeReason::UserInput) {
            ++m_fontSuggestScrollSeq; // Cancel any pending open-anchor scroll while user is actively typing
            st->editing = true;
            if (GetTickCount64() >= m_suppressFontAutoOpenUntilTick) {
                const std::wstring txt = sender.Text().c_str();
                PopulateAutoSuggestItems(sender, txt, false);
                if (auto src = sender.ItemsSource().try_as<winrt::Windows::Foundation::Collections::IVector<IInspectable>>()) {
                    if (src.Size() > 0 && IsElementOrDescendantFocused(sender)) {
                        sender.IsSuggestionListOpen(true);
                    }
                }
            }
        }
        syncButtons();
    });

    // SuggestionChosen ONLY previews the highlighted item while navigating with arrow keys.
    // Final confirmation occurs strictly in QuerySubmitted (suggestion click or Enter key).
    box.SuggestionChosen([this, box, st, syncButtons](AutoSuggestBox const&, AutoSuggestBoxSuggestionChosenEventArgs const& args) {
        if (m_syncingUi) return;
        const std::wstring chosen = ExtractSuggestionFontName(args.SelectedItem());
        if (!chosen.empty()) {
            st->editing = true;
            const bool prevSync = m_syncingUi;
            m_syncingUi = true;
            box.Text(W2H(chosen));
            m_syncingUi = prevSync;
        }
        syncButtons();
    });

    box.QuerySubmitted([this, box, st, onCommit, syncButtons](AutoSuggestBox const&, AutoSuggestBoxQuerySubmittedEventArgs const& args) {
        if (m_syncingUi) return;
        const std::wstring raw = args.ChosenSuggestion()
            ? ExtractSuggestionFontName(args.ChosenSuggestion())
            : std::wstring(args.QueryText().c_str());
        const std::wstring trimmed = TrimFontName(raw);
        st->editing = false;
        st->actionBtnPressed = false;
        box.IsSuggestionListOpen(false);
        const bool prevSync = m_syncingUi;
        m_syncingUi = true;
        box.Text(W2H(trimmed));
        m_syncingUi = prevSync;
        m_suppressFontAutoOpenUntilTick = GetTickCount64() + 300;
        ParkFontSubFocusNeutrally();
        onCommit(trimmed);
        syncButtons();
    });

    auto doCancel = [this, box, getCommitted, st, syncButtons]() {
        st->actionBtnPressed = false;
        st->editing = false;
        const std::wstring committed = TrimFontName(getCommitted());
        box.IsSuggestionListOpen(false);
        const bool prevSync = m_syncingUi;
        m_syncingUi = true;
        box.Text(W2H(committed));
        m_syncingUi = prevSync;
        m_suppressFontAutoOpenUntilTick = GetTickCount64() + 300;
        ParkFontSubFocusNeutrally();
        syncButtons();
    };

    auto doNoReplacement = [this, box, st, onCommit, syncButtons]() {
        st->actionBtnPressed = false;
        st->editing = false;
        box.IsSuggestionListOpen(false);
        const bool prevSync = m_syncingUi;
        m_syncingUi = true;
        box.Text(L"");
        m_syncingUi = prevSync;
        m_suppressFontAutoOpenUntilTick = GetTickCount64() + 300;
        ParkFontSubFocusNeutrally();
        onCommit(L"");
        syncButtons();
    };

    auto doPasteInternal = [this, box, st, onCommit, syncButtons]() {
        if (m_internalCopiedFontName.empty()) return;
        const std::wstring pasted = m_internalCopiedFontName;
        st->actionBtnPressed = false;
        st->editing = false;
        box.IsSuggestionListOpen(false);
        const bool prevSync = m_syncingUi;
        m_syncingUi = true;
        box.Text(W2H(pasted));
        m_syncingUi = prevSync;
        m_suppressFontAutoOpenUntilTick = GetTickCount64() + 300;
        ParkFontSubFocusNeutrally();
        onCommit(pasted);
        syncButtons();
    };

    // Intercept Escape in PreviewKeyDown BEFORE WinUI 3 AutoSuggestBox's internal TextBox handler
    // swallows Escape and clears box.Text to empty!
    box.PreviewKeyDown([box, doCancel, openDropdownForPicker](IInspectable const&, KeyRoutedEventArgs const& args) {
        if (args.Key() == VirtualKey::Escape) {
            args.Handled(true);
            doCancel();
        } else if (args.Key() == VirtualKey::Down && !box.IsSuggestionListOpen()) {
            openDropdownForPicker(/*showAllIfUnchanged=*/true);
        }
    });

    auto markBtnPress = [st](Button const& btn) {
        btn.AddHandler(
            UIElement::PointerPressedEvent(),
            box_value(PointerEventHandler([st](IInspectable const&, PointerRoutedEventArgs const&) {
                st->actionBtnPressed = true;
                st->actionBtnPressedTick = GetTickCount64();
            })),
            true);
        btn.PointerCaptureLost([st](IInspectable const&, PointerRoutedEventArgs const&) {
            st->actionBtnPressed = false;
        });
    };
    markBtnPress(copyBtn);
    markBtnPress(pasteBtn);
    markBtnPress(cancelBtn);
    markBtnPress(noneBtn);

    copyBtn.Click([this, box, copyBtn, getCommitted, st](IInspectable const&, RoutedEventArgs const&) {
        st->actionBtnPressed = false;
        const std::wstring curText   = TrimFontName(box.Text().c_str());
        const std::wstring committed = TrimFontName(getCommitted());
        const std::wstring toCopy    = !curText.empty() ? curText : committed;
        if (!toCopy.empty()) {
            CopyFontNameInternally(toCopy, copyBtn);
        }
    });
    pasteBtn.Click([doPasteInternal](IInspectable const&, RoutedEventArgs const&) {
        doPasteInternal();
    });
    cancelBtn.Click([doCancel](IInspectable const&, RoutedEventArgs const&) {
        doCancel();
    });
    noneBtn.Click([doNoReplacement](IInspectable const&, RoutedEventArgs const&) {
        doNoReplacement();
    });

    // Abandoning an edit via LostFocus preserves the original committed value without stealing focus
    // from whatever element the user intentionally clicked next.
    box.LostFocus([this, box, getCommitted, st, syncButtons](IInspectable const&, RoutedEventArgs const&) {
        if (st->lostFocusTimerRunning) return;
        st->lostFocusTimerRunning = true;
        DispatcherTimer t;
        t.Interval(std::chrono::milliseconds(115));
        t.Tick([this, t, box, getCommitted, st, syncButtons](auto&&, auto&&) {
            if (IsElementOrDescendantFocused(box)) {
                t.Stop();
                st->lostFocusTimerRunning = false;
                syncButtons();
                return;
            }
            if (st->actionBtnPressed && (GetTickCount64() - st->actionBtnPressedTick) < 350) {
                return;
            }
            if (box.IsSuggestionListOpen()) {
                return;
            }
            t.Stop();
            st->lostFocusTimerRunning = false;
            st->actionBtnPressed = false;
            st->editing = false;
            const std::wstring committed = TrimFontName(getCommitted());
            const std::wstring curText   = TrimFontName(box.Text().c_str());
            if (curText != committed) {
                const bool prevSync = m_syncingUi;
                m_syncingUi = true;
                box.Text(W2H(committed));
                m_syncingUi = prevSync;
            }
            syncButtons();
        });
        t.Start();
    });

    syncButtons();
}

void MainWindow::InitializeWinUiFontCards() {
    if (m_winUiCardsBuilt || !PanelWinUiComponentList()) return;
    PanelWinUiComponentList().Children().Clear();
    QueryNativeWinUiComponentFontSizesPt(m_winUiNativeSizesPt);

    DataTemplate itemTmpl{ nullptr };
    if (auto found = RootGrid().Resources().TryLookup(box_value(L"FontSuggestionItemTemplate")).try_as<DataTemplate>()) {
        itemTmpl = found;
    }

    for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
        const auto comp = static_cast<WinUiFontComponent>(i);
        auto& ui = m_winUiCards[i];

        Border card;
        card.CornerRadius({ 8, 8, 8, 8 });
        card.Padding({ 14, 12, 14, 12 });
        card.BorderThickness({ 1, 1, 1, 1 });

        StackPanel sp;
        sp.Spacing(8);

        // Header row: Component Title/Subtitle on left + Current Font Size badge (stacks to row 1 when narrow)
        Grid headerGrid;
        headerGrid.ColumnSpacing(10);
        headerGrid.RowSpacing(6);
        ColumnDefinition hc0; hc0.Width(GridLength{ 1.0, GridUnitType::Star });
        ColumnDefinition hc1; hc1.Width(GridLength{ 1.0, GridUnitType::Auto });
        headerGrid.ColumnDefinitions().Append(hc0);
        headerGrid.ColumnDefinitions().Append(hc1);
        RowDefinition hr0; hr0.Height(GridLength{ 1.0, GridUnitType::Auto });
        RowDefinition hr1; hr1.Height(GridLength{ 1.0, GridUnitType::Auto });
        headerGrid.RowDefinitions().Append(hr0);
        headerGrid.RowDefinitions().Append(hr1);

        StackPanel titleStack;
        titleStack.Spacing(2);
        StackPanel titleRow;
        titleRow.Orientation(Orientation::Horizontal);
        titleRow.Spacing(5);
        titleRow.VerticalAlignment(VerticalAlignment::Center);
        TextBlock titleTb;
        titleTb.FontSize(13);
        titleTb.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        titleTb.TextWrapping(TextWrapping::Wrap);
        titleTb.VerticalAlignment(VerticalAlignment::Center);
        winrt::Microsoft::UI::Xaml::Shapes::Path replacedIcon{ nullptr };
        Border replacedBadge = MakeFontSubAsteriskBadge(
            12.0, 9.0, Backend().uiDarkMode,
            i18n::Tr("gui.fontsub.replaced_badge_tip"), &replacedIcon);
        replacedBadge.Visibility(Visibility::Collapsed);
        titleRow.Children().Append(titleTb);
        titleRow.Children().Append(replacedBadge);
        TextBlock subTb;
        subTb.FontSize(11);
        subTb.TextWrapping(TextWrapping::Wrap);
        titleStack.Children().Append(titleRow);
        titleStack.Children().Append(subTb);
        Grid::SetRow(titleStack, 0);
        Grid::SetColumn(titleStack, 0);
        headerGrid.Children().Append(titleStack);

        Border sizeBadge;
        sizeBadge.CornerRadius({ 6, 6, 6, 6 });
        sizeBadge.Padding({ 9, 3, 9, 3 });
        sizeBadge.BorderThickness({ 1, 1, 1, 1 });
        sizeBadge.VerticalAlignment(VerticalAlignment::Top);
        TextBlock sizeBadgeTb;
        sizeBadgeTb.FontSize(11.5);
        sizeBadgeTb.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        sizeBadgeTb.TextTrimming(TextTrimming::None);
        sizeBadgeTb.TextWrapping(TextWrapping::NoWrap);
        sizeBadge.Child(sizeBadgeTb);
        Grid::SetRow(sizeBadge, 0);
        Grid::SetColumn(sizeBadge, 1);
        headerGrid.Children().Append(sizeBadge);
        sp.Children().Append(headerGrid);

        Grid inputGrid;
        inputGrid.ColumnSpacing(6);
        inputGrid.RowSpacing(6);
        ColumnDefinition ic0; ic0.Width(GridLength{ 1.0, GridUnitType::Star });
        ColumnDefinition ic1; ic1.Width(GridLength{ 1.0, GridUnitType::Auto });
        inputGrid.ColumnDefinitions().Append(ic0);
        inputGrid.ColumnDefinitions().Append(ic1);
        RowDefinition ir0; ir0.Height(GridLength{ 1.0, GridUnitType::Auto });
        RowDefinition ir1; ir1.Height(GridLength{ 1.0, GridUnitType::Auto });
        inputGrid.RowDefinitions().Append(ir0);
        inputGrid.RowDefinitions().Append(ir1);

        AutoSuggestBox box;
        box.HorizontalAlignment(HorizontalAlignment::Stretch);
        box.VerticalAlignment(VerticalAlignment::Center);
        box.TextMemberPath(L"Name");
        box.MaxSuggestionListHeight(300);
        if (itemTmpl) box.ItemTemplate(itemTmpl);
        box.Loaded([box](IInspectable const&, RoutedEventArgs const&) {
            ConstrainElementPopupsToRootBounds(box);
        });
        Grid::SetRow(box, 0);
        Grid::SetColumn(box, 0);
        inputGrid.Children().Append(box);

        winrt::SaeotWinUI::WrapPanel actionsPanel;
        actionsPanel.HorizontalSpacing(4);
        actionsPanel.VerticalSpacing(4);
        actionsPanel.VerticalAlignment(VerticalAlignment::Center);

        Button copyBtn;
        FontIcon copyIc;
        copyIc.Glyph(L"\xE8C8");
        copyIc.FontSize(13);
        copyBtn.Content(copyIc);
        copyBtn.Width(32);
        copyBtn.Height(32);
        copyBtn.MinWidth(32);
        copyBtn.MinHeight(32);
        copyBtn.Padding({ 0, 0, 0, 0 });
        copyBtn.IsTabStop(false);
        copyBtn.IsEnabled(false);

        Button pasteBtn;
        FontIcon pasteIc;
        pasteIc.Glyph(L"\xE77F");
        pasteIc.FontSize(13);
        pasteBtn.Content(pasteIc);
        pasteBtn.Width(32);
        pasteBtn.Height(32);
        pasteBtn.MinWidth(32);
        pasteBtn.MinHeight(32);
        pasteBtn.Padding({ 0, 0, 0, 0 });
        pasteBtn.IsTabStop(false);
        pasteBtn.IsEnabled(false);

        Button cancelBtn;
        cancelBtn.Padding({ 10, 4, 10, 4 });
        cancelBtn.MinWidth(0);
        cancelBtn.MinHeight(32);
        cancelBtn.FontSize(12);
        cancelBtn.IsTabStop(false);
        cancelBtn.IsEnabled(false);

        Button noneBtn;
        noneBtn.Padding({ 10, 4, 10, 4 });
        noneBtn.MinWidth(0);
        noneBtn.MinHeight(32);
        noneBtn.FontSize(12);
        noneBtn.IsTabStop(false);
        noneBtn.IsEnabled(false);

        actionsPanel.Children().Append(copyBtn);
        actionsPanel.Children().Append(pasteBtn);
        actionsPanel.Children().Append(cancelBtn);
        actionsPanel.Children().Append(noneBtn);
        Grid::SetRow(actionsPanel, 0);
        Grid::SetColumn(actionsPanel, 1);
        inputGrid.Children().Append(actionsPanel);
        sp.Children().Append(inputGrid);

        // Font Size selection row (responsive WrapPanel so nothing clips at narrow widths)
        winrt::SaeotWinUI::WrapPanel sizeRow;
        sizeRow.HorizontalSpacing(8);
        sizeRow.VerticalSpacing(6);

        TextBlock sizeLabel;
        sizeLabel.FontSize(12);
        sizeLabel.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        sizeLabel.VerticalAlignment(VerticalAlignment::Center);

        ComboBox sizeCombo;
        sizeCombo.MinWidth(136);
        sizeCombo.VerticalAlignment(VerticalAlignment::Center);
        RegisterManagedComboBox(sizeCombo);

        Button sizeResetBtn;
        sizeResetBtn.Padding({ 10, 4, 10, 4 });
        sizeResetBtn.MinWidth(0);
        sizeResetBtn.MinHeight(30);
        sizeResetBtn.FontSize(12);
        sizeResetBtn.IsTabStop(false);
        sizeResetBtn.IsEnabled(false);
        sizeResetBtn.VerticalAlignment(VerticalAlignment::Center);

        TextBlock sizeStatusTb;
        sizeStatusTb.FontSize(11.5);
        sizeStatusTb.TextWrapping(TextWrapping::Wrap);
        sizeStatusTb.VerticalAlignment(VerticalAlignment::Center);

        sizeRow.Children().Append(sizeLabel);
        sizeRow.Children().Append(sizeCombo);
        sizeRow.Children().Append(sizeResetBtn);
        sizeRow.Children().Append(sizeStatusTb);
        sp.Children().Append(sizeRow);

        Border prevBorder;
        prevBorder.CornerRadius({ 6, 6, 6, 6 });
        prevBorder.Padding({ 12, 8, 12, 8 });
        prevBorder.BorderThickness({ 1, 1, 1, 1 });
        TextBlock prevTb;
        prevTb.FontSize(12.0);
        prevTb.TextWrapping(TextWrapping::Wrap);
        prevBorder.Child(prevTb);
        sp.Children().Append(prevBorder);

        Border adjBorder;
        adjBorder.CornerRadius({ 6, 6, 6, 6 });
        adjBorder.Padding({ 10, 7, 10, 7 });
        adjBorder.BorderThickness({ 1, 1, 1, 1 });
        adjBorder.Visibility(Visibility::Collapsed);
        TextBlock adjTb;
        adjTb.FontSize(11.5);
        adjTb.TextWrapping(TextWrapping::Wrap);
        adjBorder.Child(adjTb);
        sp.Children().Append(adjBorder);

        StackPanel fallbackHost;
        fallbackHost.Spacing(8);
        fallbackHost.Visibility(Visibility::Collapsed);
        sp.Children().Append(fallbackHost);

        card.Child(sp);

        Grid cardWrap;
        cardWrap.Children().Append(card);
        PanelWinUiComponentList().Children().Append(cardWrap);

        ui.wrapper        = cardWrap;
        ui.card           = card;
        ui.replacedBadge  = replacedBadge;
        ui.replacedIcon   = replacedIcon;
        ui.headerGrid     = headerGrid;
        ui.headerBadgeCol = hc1;
        ui.title          = titleTb;
        ui.sub            = subTb;
        ui.sizeBadge      = sizeBadge;
        ui.sizeBadgeText  = sizeBadgeTb;
        ui.inputGrid      = inputGrid;
        ui.actionsCol     = ic1;
        ui.box            = box;
        ui.actionsPanel   = actionsPanel;
        ui.copyBtn        = copyBtn;
        ui.pasteBtn       = pasteBtn;
        ui.cancelBtn      = cancelBtn;
        ui.noneBtn        = noneBtn;
        ui.sizeLabel      = sizeLabel;
        ui.sizeCombo      = sizeCombo;
        ui.sizeResetBtn   = sizeResetBtn;
        ui.sizeStatusText = sizeStatusTb;
        ui.previewBorder  = prevBorder;
        ui.previewText    = prevTb;
        ui.adjBorder      = adjBorder;
        ui.adjText        = adjTb;
        ui.fallbackHost   = fallbackHost;

        WirePersistentTargetFontPicker(
            box, copyBtn, pasteBtn, cancelBtn, noneBtn,
            [this, comp]() { return m_fontSubDraft.winUi.At(comp); },
            [this, comp](const std::wstring& v) { HandleWinUiFontCommit(comp, v); },
            ui.syncButtons);

        sizeCombo.SelectionChanged([this, comp](IInspectable const& sender, SelectionChangedEventArgs const&) {
            if (m_syncingUi) return;
            if (auto cb = sender.try_as<ComboBox>()) {
                const int idx = cb.SelectedIndex();
                if (idx < 0) return;
                const int newPt = (idx == 0) ? 0 : (kWinUiFontSizeMinPt + idx - 1);
                HandleWinUiFontSizeChange(comp, ClampWinUiFontSizePt(newPt));
            }
        });
        sizeResetBtn.Click([this, comp](IInspectable const&, RoutedEventArgs const&) {
            HandleWinUiFontSizeChange(comp, 0);
        });

        // Bidirectional sync: focusing a WinUI setting card below highlights its region in the preview above!
        auto syncPreviewSelection = [this, comp]() {
            const int idx = static_cast<int>(comp);
            if (m_selectedWinUiPreviewComp != idx) {
                m_selectedWinUiPreviewComp = idx;
                RefreshWinUiPreviewRegionHighlights();
            }
        };
        box.GotFocus([syncPreviewSelection](IInspectable const&, RoutedEventArgs const&) {
            syncPreviewSelection();
        });
        sizeCombo.GotFocus([syncPreviewSelection](IInspectable const&, RoutedEventArgs const&) {
            syncPreviewSelection();
        });
    }

    m_winUiCardsBuilt = true;
    PopulateWinUiSizeComboItems();
    const int initCols = (m_lastCompactTier >= 4) ? 3 : ((m_lastCompactTier >= 2) ? 2 : 1);
    ApplyWinUiCardsGridLayout(initCols);
    ApplyFontSubInputRowsResponsiveLayout(
        m_lastCompactTier <= 1 || initCols >= 2,
        m_lastCompactTier <= 1 || initCols >= 2,
        m_lastCompactTier <= 1);
}

void MainWindow::PopulateWinUiSizeComboItems() {
    if (!m_winUiCardsBuilt) return;
    QueryNativeWinUiComponentFontSizesPt(m_winUiNativeSizesPt);
    const bool prevSync = m_syncingUi;
    m_syncingUi = true;
    for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
        auto& cb = m_winUiCards[i].sizeCombo;
        if (!cb) continue;
        cb.Items().Clear();
        cb.Items().Append(box_value(W2H(i18n::TrFmt("gui.fontsub.winui.size.default_opt", m_winUiNativeSizesPt[i]))));
        for (int pt = kWinUiFontSizeMinPt; pt <= kWinUiFontSizeMaxPt; ++pt) {
            cb.Items().Append(box_value(W2H(std::to_wstring(pt) + L" pt")));
        }
    }
    m_syncingUi = prevSync;
    SyncWinUiSizeComboSelections();
}

void MainWindow::SyncWinUiSizeComboSelections() {
    if (!m_winUiCardsBuilt) return;
    const bool prevSync = m_syncingUi;
    m_syncingUi = true;
    for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
        auto& cb = m_winUiCards[i].sizeCombo;
        if (!cb) continue;
        const int sz = ClampWinUiFontSizePt(m_fontSubDraft.winUi.fontSizesPt[i]);
        const int idx = (sz <= 0) ? 0 : (sz - kWinUiFontSizeMinPt + 1);
        if (idx >= 0 && idx < static_cast<int>(cb.Items().Size())) {
            cb.SelectedIndex(idx);
        } else if (cb.Items().Size() > 0) {
            cb.SelectedIndex(0);
        }
    }
    m_syncingUi = prevSync;
}

void MainWindow::HandleWinUiFontSizeChange(WinUiFontComponent comp, int sizePt) {
    const int clamped = ClampWinUiFontSizePt(sizePt);
    int& slot = m_fontSubDraft.winUi.SizePtAt(comp);
    if (slot != clamped) {
        slot = clamped;
        m_fontSubDirty = true;
    }
    SyncWinUiSizeComboSelections();
    RefreshFontSubPriorityAndPreviews();
    UpdateFontSubSaveStatusLine();
}

void MainWindow::HandleWinUiFontCommit(WinUiFontComponent comp, const std::wstring& value) {
    const std::wstring trimmed = TrimFontName(value);
    std::wstring& slot = m_fontSubDraft.winUi.At(comp);
    if (slot != trimmed) {
        slot = trimmed;
        m_fontSubDirty = true;
    }
    RefreshFontSubPriorityAndPreviews();
    UpdateFontSubSaveStatusLine();
}

static bool QueryWindowsDesktopSolidColor(Color& outColor) noexcept {
    wchar_t buf[64]{};
    DWORD sz = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Control Panel\\Colors", L"Background",
                     RRF_RT_REG_SZ, nullptr, buf, &sz) == ERROR_SUCCESS) {
        int r = 0, g = 0, b = 0;
        if (swscanf_s(buf, L"%d %d %d", &r, &g, &b) == 3) {
            outColor = Color{
                255,
                static_cast<uint8_t>(std::clamp(r, 0, 255)),
                static_cast<uint8_t>(std::clamp(g, 0, 255)),
                static_cast<uint8_t>(std::clamp(b, 0, 255))
            };
            return true;
        }
    }
    return false;
}

static std::wstring QueryWindowsDesktopWallpaperFile(uint64_t& outMtime, bool& outExplicitSolidColor) {
    outMtime = 0;
    outExplicitSolidColor = false;
    auto probeFile = [&](const std::wstring& p) -> bool {
        if (p.empty()) return false;
        WIN32_FILE_ATTRIBUTE_DATA fad{};
        if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &fad)) return false;
        if ((fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) return false;
        const uint64_t sz = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
        if (sz < 128u || sz > 24u * 1024u * 1024u) return false;
        outMtime = (static_cast<uint64_t>(fad.ftLastWriteTime.dwHighDateTime) << 32) |
                    fad.ftLastWriteTime.dwLowDateTime;
        return true;
    };

    wchar_t wpBuf[MAX_PATH * 2]{};
    const BOOL gotSpi = SystemParametersInfoW(SPI_GETDESKWALLPAPER, _countof(wpBuf), wpBuf, 0);
    if (gotSpi) {
        if (wpBuf[0] == L'\0') {
            // Empty wallpaper path in Windows Personalization means Solid Color background!
            outExplicitSolidColor = true;
            return {};
        }
        std::wstring p(wpBuf);
        if (probeFile(p)) return p;
    }

    // Fallback for Windows Spotlight / Slideshow when SPI path points to a recycled cache file
    wchar_t appData[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"APPDATA", appData, _countof(appData)) > 0) {
        std::wstring tc = std::wstring(appData) + L"\\Microsoft\\Windows\\Themes\\TranscodedWallpaper";
        if (probeFile(tc)) return tc;
    }
    return {};
}

void MainWindow::InitializeWinUiPreviewInteractions() {
    if (m_winUiPreviewWired) return;
    m_winUiPreviewWired = true;

    auto wireRegion = [&](Border const& elem, WinUiFontComponent comp) {
        if (!elem) return;
        const int idx = static_cast<int>(comp);
        elem.PointerEntered([this, idx](IInspectable const&, PointerRoutedEventArgs const&) {
            if (m_hoveredWinUiPreviewComp != idx) {
                m_hoveredWinUiPreviewComp = idx;
                RefreshWinUiPreviewRegionHighlights();
            }
        });
        elem.PointerExited([this, idx](IInspectable const&, PointerRoutedEventArgs const&) {
            if (m_hoveredWinUiPreviewComp == idx) {
                m_hoveredWinUiPreviewComp = -1;
                RefreshWinUiPreviewRegionHighlights();
            }
        });
        elem.PointerPressed([this, comp](IInspectable const&, PointerRoutedEventArgs const& e) {
            e.Handled(true);
            FocusWinUiComponentSetting(comp);
        });
    };

    wireRegion(MockDesktopIconsPanel(), WinUiFontComponent::Icon);
    wireRegion(MockTitleBar(),          WinUiFontComponent::Caption);
    wireRegion(MockMenuBar(),           WinUiFontComponent::Menu);
    wireRegion(MockMenuPopup(),         WinUiFontComponent::Menu);
    wireRegion(MockToolWindow(),        WinUiFontComponent::SmallCaption);
    wireRegion(MockSysUiPane(),         WinUiFontComponent::SystemUi);
    wireRegion(MockMessageBox(),        WinUiFontComponent::Message);
    wireRegion(MockStatusBar(),         WinUiFontComponent::Status);

    RefreshWinUiPreviewRegionHighlights();
}

void MainWindow::RefreshWinUiPreviewRegionHighlights() {
    const bool dark = Backend().uiDarkMode;
    const Color winAccentSurf = QueryWindowsSystemAccentForSurface(dark);
    const SolidColorBrush highlightBdr(winAccentSurf);
    const SolidColorBrush transparentBr(winrt::Microsoft::UI::Colors::Transparent());
    const SolidColorBrush idlePaneBdr   = dark ? MakeBrush(62, 62, 68)       : MakeBrush(208, 208, 214);
    const SolidColorBrush idleGlassBdr  = dark ? MakeBrush(255, 255, 255, 44) : MakeBrush(0, 0, 0, 32);

    const int activeComp = (m_hoveredWinUiPreviewComp >= 0)
        ? m_hoveredWinUiPreviewComp
        : m_selectedWinUiPreviewComp;

    auto styleRegion = [&](Border const& elem, WinUiFontComponent comp, SolidColorBrush const& idleBdr) {
        if (!elem) return;
        const bool isActive = (activeComp == static_cast<int>(comp));
        elem.BorderBrush(isActive ? highlightBdr : idleBdr);
        const std::wstring compName = FormatWinUiComponentShortName(comp);
        const winrt::hstring tipH = W2H(i18n::TrFmt("gui.fontsub.winui.preview.click_region_tip", compName.c_str()));
        const auto curTip = ToolTipService::GetToolTip(elem).try_as<winrt::hstring>();
        if (!curTip || *curTip != tipH) {
            ToolTipService::SetToolTip(elem, box_value(tipH));
            winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(elem, tipH);
        }
    };

    styleRegion(MockDesktopIconsPanel(), WinUiFontComponent::Icon,         idleGlassBdr);
    styleRegion(MockTitleBar(),          WinUiFontComponent::Caption,      transparentBr);
    styleRegion(MockMenuBar(),           WinUiFontComponent::Menu,         transparentBr);
    styleRegion(MockMenuPopup(),         WinUiFontComponent::Menu,         idlePaneBdr);
    styleRegion(MockToolWindow(),        WinUiFontComponent::SmallCaption, idlePaneBdr);
    styleRegion(MockSysUiPane(),         WinUiFontComponent::SystemUi,     idlePaneBdr);
    styleRegion(MockMessageBox(),        WinUiFontComponent::Message,      idlePaneBdr);
    styleRegion(MockStatusBar(),         WinUiFontComponent::Status,       transparentBr);

    if (BadgeWinUiPreviewHover() && LblWinUiPreviewHover()) {
        if (activeComp >= 0 && activeComp < static_cast<int>(kWinUiFontComponentCount)) {
            const auto comp = static_cast<WinUiFontComponent>(activeComp);
            const std::wstring compName = FormatWinUiComponentShortName(comp);
            const ToneBrushes tb = GetToneBrushes((m_hoveredWinUiPreviewComp >= 0) ? L"Emerald" : L"Blue", dark);
            BadgeWinUiPreviewHover().Background(tb.bg);
            BadgeWinUiPreviewHover().BorderBrush(tb.border);
            LblWinUiPreviewHover().Foreground(tb.title);
            const winrt::hstring hoverText = W2H(
                (m_hoveredWinUiPreviewComp >= 0)
                    ? i18n::TrFmt("gui.fontsub.winui.preview.click_region_tip", compName.c_str())
                    : compName);
            if (LblWinUiPreviewHover().Text() != hoverText) {
                LblWinUiPreviewHover().Text(hoverText);
            }
            BadgeWinUiPreviewHover().Opacity(1.0);
            if (PanelWinUiPreviewIdleHint()) PanelWinUiPreviewIdleHint().Opacity(0.0);
        } else {
            BadgeWinUiPreviewHover().Opacity(0.0);
            if (PanelWinUiPreviewIdleHint()) PanelWinUiPreviewIdleHint().Opacity(1.0);
        }
    }
}

void MainWindow::FocusWinUiComponentSetting(WinUiFontComponent comp) {
    const int idx = static_cast<int>(comp);
    if (!m_winUiCardsBuilt || idx < 0 || idx >= static_cast<int>(kWinUiFontComponentCount)) return;

    m_selectedWinUiPreviewComp = idx;
    m_highlightedWinUiCardIdx  = idx;
    RefreshWinUiPreviewRegionHighlights();

    // Ensure the Windows UI System Fonts tab is active if triggered from elsewhere
    if (m_fontSubActiveTab != 1) {
        SelectFontSubSubTab(1);
    }

    auto& ui = m_winUiCards[idx];
    if (!ui.card) return;

    // Reset all cards' borders, then apply a crisp 2px focus highlight ring to the target card
    const bool dark = Backend().uiDarkMode;
    const SolidColorBrush focusBrush(QueryWindowsSystemAccentForSurface(dark));
    for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
        if (m_winUiCards[i].card) {
            m_winUiCards[i].card.BorderThickness(
                (static_cast<int>(i) == idx) ? Thickness{ 2, 2, 2, 2 } : Thickness{ 1, 1, 1, 1 });
        }
    }
    ui.card.BorderBrush(focusBrush);

    // Smoothly scroll ScrollFontSub() directly to the target card
    if (auto sv = ScrollFontSub()) {
        bool scrolled = false;
        if (auto content = sv.Content().try_as<UIElement>()) {
            try {
                auto tf = ui.card.TransformToVisual(content);
                auto pt = tf.TransformPoint(winrt::Windows::Foundation::Point{ 0.0f, 0.0f });
                double targetY = std::max(0.0, static_cast<double>(pt.Y) - 24.0);
                const double maxY = sv.ScrollableHeight();
                if (maxY > 0.0) targetY = std::min(targetY, maxY);
                sv.ChangeView(nullptr, targetY, nullptr, false);
                scrolled = true;
            } catch (...) {}
        }
        if (!scrolled) {
            try {
                BringIntoViewOptions opts;
                opts.AnimationDesired(true);
                opts.VerticalAlignmentRatio(0.22);
                ui.card.StartBringIntoView(opts);
            } catch (...) {}
        }
    }

    // Programmatically focus the card's font input box without popping open a huge suggestion list
    m_suppressFontAutoOpenUntilTick = GetTickCount64() + 500ULL;
    CloseAllFontSubSuggestionLists();
    if (ui.box) {
        auto boxWeak = winrt::make_weak(ui.box);
        if (m_dispatcher) {
            m_dispatcher.TryEnqueue(DispatcherQueuePriority::Normal, [boxWeak]() {
                if (auto b = boxWeak.get()) {
                    b.Focus(FocusState::Programmatic);
                }
            });
        } else {
            ui.box.Focus(FocusState::Programmatic);
        }
    }

    // Gently clear the 2px highlight pulse after 1.5s so normal semantic card styling returns cleanly
    if (!m_winUiFocusFlashTimer) {
        m_winUiFocusFlashTimer = DispatcherTimer();
        m_winUiFocusFlashTimer.Interval(std::chrono::milliseconds(1500));
        m_winUiFocusFlashTimer.Tick([this](IInspectable const&, IInspectable const&) {
            if (m_winUiFocusFlashTimer) m_winUiFocusFlashTimer.Stop();
            const int prevIdx = m_highlightedWinUiCardIdx;
            m_highlightedWinUiCardIdx = -1;
            if (prevIdx >= 0 && prevIdx < static_cast<int>(kWinUiFontComponentCount) && m_winUiCards[prevIdx].card) {
                m_winUiCards[prevIdx].card.BorderThickness({ 1, 1, 1, 1 });
            }
            RefreshFontSubPriorityAndPreviews();
        });
    }
    m_winUiFocusFlashTimer.Stop();
    m_winUiFocusFlashTimer.Start();
}

void MainWindow::UpdateWinUiLivePreview(const FontSubPriorityReport& report) {
    if (!MockDesktopSurface()) return;
    const bool dark = Backend().uiDarkMode;

    // 1. Real Windows 11 System Accent, DWM Accent-on-Titlebars (ColorPrevalence), and Desktop Wallpaper!
    const Color winAccent     = QueryWindowsSystemAccentColor();
    const Color winAccentSurf = QueryWindowsSystemAccentForSurface(dark);
    const bool  accentTitlebar = QueryDwmAccentOnBordersEnabled();
    const COLORREF dwmRef     = QueryDwmAccentColorRef(winAccent);
    const Color dwmAccent{ 255, GetRValue(dwmRef), GetGValue(dwmRef), GetBValue(dwmRef) };

    const Color accentContrastFg = (ColorLuma(winAccentSurf) > 155)
        ? Color{ 255, 18, 18, 22 } : Color{ 255, 255, 255, 255 };
    const Color dwmContrastFg = (ColorLuma(dwmAccent) > 155)
        ? Color{ 255, 18, 18, 22 } : Color{ 255, 255, 255, 255 };

    // Resolve authentic Windows desktop background: real wallpaper image -> solid color -> Win11 Bloom accent gradient
    bool usedRealWallpaper = false;
    bool usedSolidColor    = false;
    Color solidDesktopColor{};
    if (!GetLaunchConfig().standalonePreview && !GetLaunchConfig().demoShowcase) {
        uint64_t wpMtime = 0;
        bool explicitSolid = false;
        const std::wstring wpPath = QueryWindowsDesktopWallpaperFile(wpMtime, explicitSolid);
        if (!wpPath.empty()) {
            if (wpPath != m_cachedWallpaperPath || wpMtime != m_cachedWallpaperMtime || !m_cachedWallpaperBrush) {
                m_cachedWallpaperPath  = wpPath;
                m_cachedWallpaperMtime = wpMtime;
                m_cachedWallpaperBrush = nullptr;
                HANDLE hFile = CreateFileW(
                    wpPath.c_str(), GENERIC_READ,
                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (hFile != INVALID_HANDLE_VALUE) {
                    LARGE_INTEGER fsz{};
                    if (GetFileSizeEx(hFile, &fsz) && fsz.QuadPart >= 128 && fsz.QuadPart <= 24LL * 1024LL * 1024LL) {
                        std::vector<uint8_t> bytes(static_cast<size_t>(fsz.QuadPart));
                        DWORD readBytes = 0;
                        if (ReadFile(hFile, bytes.data(), static_cast<DWORD>(bytes.size()), &readBytes, nullptr) &&
                            readBytes == static_cast<DWORD>(bytes.size())) {
                            try {
                                winrt::Windows::Storage::Streams::InMemoryRandomAccessStream stream;
                                winrt::Windows::Storage::Streams::DataWriter writer(stream);
                                writer.WriteBytes(bytes);
                                writer.StoreAsync().get();
                                writer.DetachStream();
                                stream.Seek(0);
                                BitmapImage bmp;
                                bmp.DecodePixelWidth(960);
                                bmp.SetSource(stream);
                                ImageBrush imgBrush;
                                imgBrush.ImageSource(bmp);
                                imgBrush.Stretch(Stretch::UniformToFill);
                                imgBrush.AlignmentX(AlignmentX::Center);
                                imgBrush.AlignmentY(AlignmentY::Center);
                                m_cachedWallpaperBrush = imgBrush;
                            } catch (...) {}
                        }
                    }
                    CloseHandle(hFile);
                }
            }
            if (m_cachedWallpaperBrush) {
                MockDesktopSurface().Background(m_cachedWallpaperBrush);
                usedRealWallpaper = true;
            }
        } else if (explicitSolid && QueryWindowsDesktopSolidColor(solidDesktopColor)) {
            MockDesktopSurface().Background(SolidColorBrush(solidDesktopColor));
            usedSolidColor = true;
        }
    }

    if (!usedRealWallpaper && !usedSolidColor) {
        // Authentic Windows 11 Bloom gradient harmonized with the user's real Windows System Accent Color!
        LinearGradientBrush bloomBrush;
        bloomBrush.StartPoint(winrt::Windows::Foundation::Point{ 0.0f, 0.0f });
        bloomBrush.EndPoint(winrt::Windows::Foundation::Point{ 1.0f, 1.0f });
        GradientStop s0, s1, s2;
        if (dark) {
            s0.Color(BlendRgb(Color{ 255, 16, 17, 22 }, winAccent, 0.24)); s0.Offset(0.0);
            s1.Color(BlendRgb(Color{ 255, 30, 32, 42 }, winAccent, 0.44)); s1.Offset(0.50);
            s2.Color(BlendRgb(Color{ 255, 14, 15, 20 }, winAccent, 0.18)); s2.Offset(1.0);
        } else {
            s0.Color(BlendRgb(Color{ 255, 232, 238, 246 }, winAccent, 0.22)); s0.Offset(0.0);
            s1.Color(BlendRgb(Color{ 255, 244, 247, 252 }, winAccent, 0.12)); s1.Offset(0.52);
            s2.Color(BlendRgb(Color{ 255, 218, 228, 242 }, winAccent, 0.28)); s2.Offset(1.0);
        }
        bloomBrush.GradientStops().Append(s0);
        bloomBrush.GradientStops().Append(s1);
        bloomBrush.GradientStops().Append(s2);
        MockDesktopSurface().Background(bloomBrush);
    }

    if (MockWallpaperScrim()) {
        MockWallpaperScrim().Background(usedRealWallpaper
            ? (dark ? MakeBrush(0, 0, 0, 46) : MakeBrush(255, 255, 255, 24))
            : SolidColorBrush(winrt::Microsoft::UI::Colors::Transparent()));
    }

    // 2. Authentic Windows 11 Mica / Fluent Window Chrome Colors (matching actual Windows theme!)
    const Color winMicaBase   = dark ? BlendRgb(Color{ 255, 32, 32, 34 }, winAccent, 0.06)
                                     : BlendRgb(Color{ 255, 243, 243, 245 }, winAccent, 0.04);
    const Color winTitleColor = accentTitlebar
        ? dwmAccent
        : (dark ? BlendRgb(Color{ 255, 32, 32, 34 }, winAccent, 0.09)
                : BlendRgb(Color{ 255, 243, 243, 245 }, winAccent, 0.06));
    const Color winBorderCol  = accentTitlebar
        ? dwmAccent
        : (dark ? Color{ 255, 64, 64, 70 } : Color{ 255, 206, 206, 212 });

    const SolidColorBrush desktopBdr    = SolidColorBrush(dark ? BlendRgb(Color{ 255, 58, 58, 66 }, winAccent, 0.25)
                                                               : BlendRgb(Color{ 255, 198, 204, 214 }, winAccent, 0.22));
    const SolidColorBrush winBg         = SolidColorBrush(Color{ 248, winMicaBase.R, winMicaBase.G, winMicaBase.B });
    const SolidColorBrush winBdr        = SolidColorBrush(winBorderCol);
    const SolidColorBrush sepBdr        = dark ? MakeBrush(56, 56, 62)       : MakeBrush(222, 222, 226);
    const SolidColorBrush titleBg       = SolidColorBrush(winTitleColor);
    const SolidColorBrush titleFgBr     = SolidColorBrush(accentTitlebar ? dwmContrastFg : (dark ? Color{ 255, 243, 243, 245 } : Color{ 255, 24, 24, 27 }));
    const SolidColorBrush menuBg        = SolidColorBrush(dark ? BlendRgb(Color{ 255, 36, 36, 39 }, winAccent, 0.04)
                                                               : BlendRgb(Color{ 255, 248, 248, 250 }, winAccent, 0.03));
    const SolidColorBrush menuHoverBg   = dark ? MakeBrush(255, 255, 255, 18) : MakeBrush(0, 0, 0, 14);
    const SolidColorBrush popupBg       = dark ? MakeBrush(44, 44, 47)       : MakeBrush(249, 249, 251);
    const SolidColorBrush paneBg        = dark ? MakeBrush(42, 42, 45)       : MakeBrush(255, 255, 255);
    const SolidColorBrush toolHeaderBg  = dark ? MakeBrush(36, 36, 39)       : MakeBrush(241, 241, 244);
    const SolidColorBrush dlgFooterBg   = dark ? MakeBrush(32, 32, 35)       : MakeBrush(243, 243, 245);
    const SolidColorBrush desktopGlass  = dark ? MakeBrush(20, 20, 24, 152)  : MakeBrush(250, 250, 252, 184);
    const SolidColorBrush taskbarBg     = SolidColorBrush(dark ? Color{ 230, 30, 30, 34 } : Color{ 232, 242, 244, 248 });
    const SolidColorBrush taskbarBdr    = dark ? MakeBrush(255, 255, 255, 26) : MakeBrush(0, 0, 0, 22);
    const SolidColorBrush searchPillBg  = dark ? MakeBrush(255, 255, 255, 18) : MakeBrush(255, 255, 255, 210);
    const SolidColorBrush tipBg         = dark ? MakeBrush(44, 44, 48)       : MakeBrush(255, 255, 255);
    const SolidColorBrush tipBdr        = dark ? MakeBrush(74, 74, 82)       : MakeBrush(212, 212, 218);
    const SolidColorBrush closeBg       = accentTitlebar
        ? MakeBrush(196, 43, 28, 175)
        : (dark ? MakeBrush(196, 43, 28, 72) : MakeBrush(196, 43, 28, 32));
    const SolidColorBrush closeFg       = accentTitlebar
        ? MakeBrush(255, 255, 255)
        : (dark ? MakeBrush(255, 196, 196) : MakeBrush(196, 43, 28));
    const SolidColorBrush accentBrush   = SolidColorBrush(winAccentSurf);
    const SolidColorBrush accentFgBrush = SolidColorBrush(accentContrastFg);
    const SolidColorBrush appTileBrush  = SolidColorBrush(
        (ColorLuma(winAccent) > 155) ? BlendRgb(winAccent, Color{ 255, 24, 24, 30 }, 0.38) : winAccent);
    const SolidColorBrush accentSoftBg  = SolidColorBrush(Color{ static_cast<uint8_t>(dark ? 42 : 28), winAccentSurf.R, winAccentSurf.G, winAccentSurf.B });
    const SolidColorBrush accentSoftBdr = SolidColorBrush(Color{ static_cast<uint8_t>(dark ? 110 : 88), winAccentSurf.R, winAccentSurf.G, winAccentSurf.B });
    const SolidColorBrush fgNormal      = dark ? MakeBrush(241, 245, 249)    : MakeBrush(24, 24, 27);
    const SolidColorBrush fgMuted       = dark ? MakeBrush(160, 168, 182)    : MakeBrush(100, 110, 126);
    const auto& winUiPal                = GetCurrentThemePalette(dark);
    const ToneBrushes emeraldTb         = GetToneBrushes(L"Emerald", dark);
    const ToneBrushes amberTb           = GetToneBrushes(L"Amber", dark);
    const ToneBrushes redTb             = GetToneBrushes(L"Red", dark);
    const ToneBrushes blueTb            = GetToneBrushes(L"Blue", dark);

    MockDesktopSurface().BorderBrush(desktopBdr);
    MockMainWindow().Background(winBg);
    MockMainWindow().BorderBrush(winBdr);
    MockTitleBar().Background(titleBg);
    if (PreviewWinUiCaption()) PreviewWinUiCaption().Foreground(titleFgBr);
    if (MockMinBtnGlyph())     MockMinBtnGlyph().Foreground(titleFgBr);
    if (MockMaxBtnGlyph())     MockMaxBtnGlyph().Foreground(titleFgBr);
    if (MockCloseBtnPlate())   MockCloseBtnPlate().Background(closeBg);
    if (MockCloseBtnGlyph())   MockCloseBtnGlyph().Foreground(closeFg);
    if (MockTitleBarSep())     MockTitleBarSep().Background(sepBdr);
    if (MockTitleAppTile())    MockTitleAppTile().Background(appTileBrush);
    if (MockIconAppTile())     MockIconAppTile().Background(appTileBrush);

    MockMenuBar().Background(menuBg);
    if (MockMenuBarSep())  MockMenuBarSep().Background(sepBdr);
    if (MockMenuBarPill()) MockMenuBarPill().Background(menuHoverBg);
    MockMenuPopup().Background(popupBg);
    if (MockMenuRow1())          MockMenuRow1().Background(menuHoverBg);
    if (MockMenuRow1AccentBar()) MockMenuRow1AccentBar().Background(accentBrush);

    MockToolWindow().Background(popupBg);
    MockToolHeader().Background(toolHeaderBg);
    MockToolHeader().BorderBrush(sepBdr);
    if (MockToolSliderTrack()) MockToolSliderTrack().Background(dark ? MakeBrush(82, 82, 90) : MakeBrush(204, 204, 212));
    if (MockToolSliderFill())  MockToolSliderFill().Background(accentBrush);
    if (MockToolSliderThumb()) {
        MockToolSliderThumb().Background(accentBrush);
        MockToolSliderThumb().BorderBrush(dark ? MakeBrush(44, 44, 47) : MakeBrush(255, 255, 255));
    }
    if (MockToolSwatch1()) MockToolSwatch1().Fill(accentBrush);
    if (MockToolSwatch2()) MockToolSwatch2().Fill(MakeBrushRgb(winUiPal.active.dot));
    if (MockToolSwatch3()) MockToolSwatch3().Fill(MakeBrushRgb(winUiPal.warn.dot));

    MockSysUiPane().Background(paneBg);
    if (MockSysUiIconBox()) {
        MockSysUiIconBox().Background(accentSoftBg);
        MockSysUiIconBox().BorderBrush(accentSoftBdr);
    }
    if (MockSysUiIconGlyph()) MockSysUiIconGlyph().Foreground(accentBrush);
    if (MockSysUiApplyBtn())  MockSysUiApplyBtn().Background(accentBrush);
    if (PreviewWinUiSysUiBtn()) PreviewWinUiSysUiBtn().Foreground(accentFgBrush);
    if (MockSysUiToggleTrack()) MockSysUiToggleTrack().Background(accentBrush);
    if (MockSysUiToggleThumb()) MockSysUiToggleThumb().Fill(accentFgBrush);

    MockMessageBox().Background(paneBg);
    if (MockMsgInfoIcon()) MockMsgInfoIcon().Foreground(accentBrush);
    if (MockMsgHeader()) {
        MockMsgHeader().Background(toolHeaderBg);
        MockMsgHeader().BorderBrush(sepBdr);
    }
    if (MockMsgFooter()) {
        MockMsgFooter().Background(dlgFooterBg);
        MockMsgFooter().BorderBrush(sepBdr);
    }
    MockMsgOkBtn().Background(accentBrush);
    MockMsgOkBtn().BorderBrush(accentBrush);
    if (PreviewWinUiMsgOk()) PreviewWinUiMsgOk().Foreground(accentFgBrush);
    MockMsgCancelBtn().Background(popupBg);
    MockMsgCancelBtn().BorderBrush(sepBdr);

    if (MockStatusBarSep()) MockStatusBarSep().Background(sepBdr);
    MockStatusBar().Background(menuBg);
    if (MockStatusDot()) MockStatusDot().Fill(accentBrush);
    MockTooltipPill().Background(tipBg);
    MockTooltipPill().BorderBrush(tipBdr);
    MockDesktopIconsPanel().Background(desktopGlass);

    if (MockTaskbar()) {
        MockTaskbar().Background(taskbarBg);
        MockTaskbar().BorderBrush(taskbarBdr);
    }
    if (MockTaskbarSearch()) {
        MockTaskbarSearch().Background(searchPillBg);
        MockTaskbarSearch().BorderBrush(taskbarBdr);
    }
    if (MockTaskbarAppTile()) MockTaskbarAppTile().Background(appTileBrush);
    if (MockTaskbarAppPill()) MockTaskbarAppPill().Background(accentBrush);
    {
        const Color startTop = BlendRgb(Color{ 255, 56, 189, 248 }, winAccentSurf, 0.25);
        const Color startBot = BlendRgb(Color{ 255, 2, 132, 199 }, winAccent, 0.25);
        if (MockTaskbarStart0()) MockTaskbarStart0().Background(SolidColorBrush(startTop));
        if (MockTaskbarStart1()) MockTaskbarStart1().Background(SolidColorBrush(startTop));
        if (MockTaskbarStart2()) MockTaskbarStart2().Background(SolidColorBrush(startBot));
        if (MockTaskbarStart3()) MockTaskbarStart3().Background(SolidColorBrush(startBot));
    }
    if (MockTaskbarClock()) {
        SYSTEMTIME st{};
        GetLocalTime(&st);
        wchar_t clkBuf[16]{};
        swprintf_s(clkBuf, L"%02u:%02u", st.wHour, st.wMinute);
        MockTaskbarClock().Text(W2H(clkBuf));
    }

    // Apply interactive hover/selection highlight borders & localized tooltips across all 7 regions
    RefreshWinUiPreviewRegionHighlights();

    const std::wstring commonSansEff = m_fontSubDraft.commonStyleEnabled
        ? report.common[0].effectiveFont
        : std::wstring{};

    auto applyComponentMock = [&](WinUiFontComponent comp,
                                  Border const& badge,
                                  TextBlock const& badgeLbl,
                                  TextBlock const& badgeSizeLbl,
                                  std::initializer_list<TextBlock> targets)
    {
        const auto& r = report.winUi[static_cast<size_t>(comp)];
        std::wstring renderFont;
        std::wstring badgeText;
        SolidColorBrush bBg = toolHeaderBg;
        SolidColorBrush bBdr = sepBdr;
        SolidColorBrush bFg = fgMuted;

        const bool hasPriorityAdj = !r.adjustments.empty();
        const bool hasCustomSize  = (r.configuredSizePt > 0);
        if (hasPriorityAdj) {
            renderFont = r.effectiveFont;
            const std::wstring effLabel = r.effectiveFont.empty()
                ? i18n::Tr("gui.fontsub.winui.preview.badge_default")
                : r.effectiveFont;
            badgeText = i18n::TrFmt("gui.fontsub.winui.preview.badge_adjusted", effLabel.c_str());
            bBg = amberTb.bg; bBdr = amberTb.border; bFg = amberTb.title;
        } else if (r.isUninstalled) {
            renderFont.clear();
            badgeText = i18n::Tr("gui.fontsub.winui.preview.badge_uninstalled");
            bBg = redTb.bg; bBdr = redTb.border; bFg = redTb.title;
        } else if (!r.effectiveFont.empty()) {
            renderFont = r.effectiveFont;
            badgeText  = r.effectiveFont;
            bBg = emeraldTb.bg; bBdr = emeraldTb.border; bFg = emeraldTb.title;
        } else if (!commonSansEff.empty()) {
            renderFont = commonSansEff;
            badgeText = i18n::TrFmt("gui.fontsub.winui.preview.badge_common", commonSansEff.c_str());
            bBg = blueTb.bg; bBdr = blueTb.border; bFg = blueTb.title;
        } else {
            renderFont.clear();
            badgeText = i18n::Tr("gui.fontsub.winui.preview.badge_default");
            if (hasCustomSize) {
                bBg = emeraldTb.bg; bBdr = emeraldTb.border; bFg = emeraldTb.title;
            }
        }

        // Keep font size in its own non-truncating Auto column so long font names only trim the family portion
        // and the effective size ("· 11 pt") is NEVER ellipsized or dropped at any window width!
        const int effPt = (r.effectiveSizePt > 0) ? r.effectiveSizePt : 9;
        const std::wstring sizeSuffix = L"\u00B7 " + std::to_wstring(effPt) + L" pt";
        const std::wstring fullTooltip = badgeText + L" " + sizeSuffix;
        const double previewDip = std::clamp(static_cast<double>(effPt) * (96.0 / 72.0), 8.0, 26.0);

        const FontFamily ff = renderFont.empty() ? FontFamily::XamlAutoFontFamily() : FontFamily(W2H(renderFont));
        for (const auto& tb : targets) {
            if (tb) {
                tb.FontFamily(ff);
                tb.FontSize(previewDip);
            }
        }
        if (badge && badgeLbl) {
            badge.Background(bBg);
            badge.BorderBrush(bBdr);
            badgeLbl.Foreground(bFg);
            badgeLbl.Text(W2H(badgeText));
            if (badgeSizeLbl) {
                badgeSizeLbl.Foreground(bFg);
                badgeSizeLbl.Text(W2H(sizeSuffix));
            }
            ToolTipService::SetToolTip(badge, box_value(W2H(fullTooltip)));
        }
    };

    applyComponentMock(WinUiFontComponent::Caption,      BadgePrevCaption(), LblPrevCaptionBadge(), LblPrevCaptionSize(), { PreviewWinUiCaption() });
    applyComponentMock(WinUiFontComponent::Menu,         BadgePrevMenu(),    LblPrevMenuBadge(),    LblPrevMenuSize(),    { PreviewWinUiMenuBar(), PreviewWinUiMenuItem1(), PreviewWinUiMenuItem2(), PreviewWinUiMenuItem3() });
    applyComponentMock(WinUiFontComponent::SmallCaption, BadgePrevSmCap(),   LblPrevSmCapBadge(),   LblPrevSmCapSize(),   { PreviewWinUiSmCap(), PreviewWinUiSmCapBody() });
    applyComponentMock(WinUiFontComponent::SystemUi,     BadgePrevSysUi(),   LblPrevSysUiBadge(),   LblPrevSysUiSize(),   { PreviewWinUiSysUiHdr(), PreviewWinUiSysUiBody(), PreviewWinUiSysUiBtn() });
    applyComponentMock(WinUiFontComponent::Message,      BadgePrevMsg(),     LblPrevMsgBadge(),     LblPrevMsgSize(),     { PreviewWinUiMsgTitle(), PreviewWinUiMsgBody(), PreviewWinUiMsgOk(), PreviewWinUiMsgCancel() });
    applyComponentMock(WinUiFontComponent::Status,       BadgePrevStatus(),  LblPrevStatusBadge(),  LblPrevStatusSize(),  { PreviewWinUiStatus(), PreviewWinUiTooltip() });
    applyComponentMock(WinUiFontComponent::Icon,         BadgePrevIcon(),    LblPrevIconBadge(),    LblPrevIconSize(),    { PreviewWinUiIcon1(), PreviewWinUiIcon2(), PreviewWinUiIcon3() });
    (void)fgNormal;
}

void MainWindow::RefreshFontSubPriorityAndPreviews() {
    const FontSubPriorityReport report = AnalyzeFontSubstitutionPriorities(m_fontSubDraft);
    const FontSubCycleReport& cycleReport = report.cycles;
    if (m_activeFontEditor.active && m_activeFontEditor.ownerTier != FontSubOwnerTier::CustomRule) {
        m_activeInlineEditorBox = nullptr;
    }

    // 0. Global circular substitution warning banner across ALL 3 tabs + Chrome tab red warning badges
    const bool dark = Backend().uiDarkMode;
    const ToneBrushes redTb   = GetToneBrushes(L"Red", dark);
    if (BannerFontSubGlobalCycle() && LblFontSubGlobalCycleTitle() && LblFontSubGlobalCycleDesc()) {
        size_t blockingCycleCount = 0;
        for (const auto& iss : cycleReport.issues) {
            if (iss.blocksAtRuntime) ++blockingCycleCount;
        }
        if (blockingCycleCount > 0) {
            BannerFontSubGlobalCycle().Background(redTb.bg);
            BannerFontSubGlobalCycle().BorderBrush(redTb.border);
            LblFontSubGlobalCycleTitle().Foreground(redTb.title);
            LblFontSubGlobalCycleDesc().Foreground(redTb.title);
            LblFontSubGlobalCycleTitle().Text(W2H(L"\u26A0 " + i18n::TrFmt("gui.fontsub.cycle.banner_title", blockingCycleCount)));
            LblFontSubGlobalCycleDesc().Text(W2H(i18n::Tr("gui.fontsub.cycle.banner_desc")));
            BannerFontSubGlobalCycle().Visibility(Visibility::Visible);
        } else {
            BannerFontSubGlobalCycle().Visibility(Visibility::Collapsed);
        }
    }
    UpdateFontSubTabChrome();

    // 1. Top live miniature Windows UI component preview
    UpdateWinUiLivePreview(report);

    // 2. All 7 Windows UI System Font setting cards + explicit priority adjustment & cycle warning boxes
    const auto& winUiSurf = GetCurrentThemePalette(dark).surface;
    const SolidColorBrush neutralCardBg = MakeBrushRgb(winUiSurf.subtleSurface);
    const SolidColorBrush neutralPrevBg = MakeBrushRgb(winUiSurf.cardBg);
    const SolidColorBrush neutralBorder = MakeBrushRgb(winUiSurf.cardBorder);
    const SolidColorBrush mutedBrush    = MakeBrushRgb(winUiSurf.mutedText);
    const SolidColorBrush normalBrush   = dark ? MakeBrush(241, 245, 249) : MakeBrush(24, 24, 27);
    const ToneBrushes greenTb = GetToneBrushes(L"Emerald", dark);
    const ToneBrushes amberTb = GetToneBrushes(L"Amber", dark);
    const std::wstring sample = i18n::Tr("gui.fontsub.preview_sample");

    if (m_winUiCardsBuilt) {
        for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
            auto& ui = m_winUiCards[i];
            const auto& r = report.winUi[i];
            const auto comp = static_cast<WinUiFontComponent>(i);
            const auto slotCycleIssues = cycleReport.IssuesForWinUiSlot(comp);
            bool hasCycleBlock = cycleReport.IsWinUiSlotBlocked(comp);
            std::wstring adjMsg = FormatSlotCycleAndAdjustmentsText(slotCycleIssues, r.adjustments, hasCycleBlock);
            if (cycleReport.IsWinUiSlotBlocked(comp)) hasCycleBlock = true;
            if (!r.configuredFont.empty() && !r.isUninstalled && !hasCycleBlock) {
                const std::wstring gaspTarget = r.effectiveFont.empty() ? r.configuredFont : r.effectiveFont;
                const std::wstring gaspWarn   = FormatFontGaspWarningText(gaspTarget);
                if (!gaspWarn.empty()) {
                    if (!adjMsg.empty()) adjMsg += L"\n";
                    adjMsg += L"\u26A0 " + gaspWarn;
                }
            }
            if (ui.sub) ui.sub.Foreground(mutedBrush);
            if (ui.syncButtons) ui.syncButtons();

            const int effPt = (r.effectiveSizePt > 0) ? r.effectiveSizePt : 9;
            const int natPt = (r.nativeSizePt > 0) ? r.nativeSizePt : 9;
            const bool hasCustomSize = (r.configuredSizePt > 0);
            const double cardPrevDip = std::clamp(static_cast<double>(effPt) * (96.0 / 72.0), 8.0, 32.0);

            if (ui.sizeBadge && ui.sizeBadgeText) {
                if (hasCustomSize) {
                    ui.sizeBadge.Background(greenTb.bg);
                    ui.sizeBadge.BorderBrush(greenTb.border);
                    ui.sizeBadgeText.Foreground(greenTb.title);
                    ui.sizeBadgeText.Text(W2H(i18n::TrFmt("gui.fontsub.winui.size.badge_custom", r.configuredSizePt)));
                } else {
                    ui.sizeBadge.Background(neutralPrevBg);
                    ui.sizeBadge.BorderBrush(neutralBorder);
                    ui.sizeBadgeText.Foreground(mutedBrush);
                    ui.sizeBadgeText.Text(W2H(i18n::TrFmt("gui.fontsub.winui.size.badge_default", natPt)));
                }
            }
            if (ui.sizeResetBtn) {
                ui.sizeResetBtn.IsEnabled(hasCustomSize);
            }
            if (ui.sizeStatusText) {
                ui.sizeStatusText.Foreground(hasCustomSize ? greenTb.title : mutedBrush);
                ui.sizeStatusText.Text(W2H(hasCustomSize
                    ? i18n::TrFmt("gui.fontsub.winui.size.current_custom", r.configuredSizePt, natPt)
                    : i18n::TrFmt("gui.fontsub.winui.size.current_default", natPt)));
            }

            if (r.configuredFont.empty()) {
                if (hasCycleBlock) {
                    if (ui.card)          { ui.card.Background(redTb.bg); ui.card.BorderBrush(redTb.border); }
                    if (ui.previewBorder) { ui.previewBorder.Background(redTb.bg); ui.previewBorder.BorderBrush(redTb.border); }
                } else if (hasCustomSize) {
                    if (ui.card)          { ui.card.Background(greenTb.bg); ui.card.BorderBrush(greenTb.border); }
                    if (ui.previewBorder) { ui.previewBorder.Background(greenTb.bg); ui.previewBorder.BorderBrush(greenTb.border); }
                } else {
                    if (ui.card)          { ui.card.Background(neutralCardBg); ui.card.BorderBrush(neutralBorder); }
                    if (ui.previewBorder) { ui.previewBorder.Background(neutralPrevBg); ui.previewBorder.BorderBrush(neutralBorder); }
                }
                if (ui.previewText) {
                    ui.previewText.FontFamily(FontFamily::XamlAutoFontFamily());
                    ui.previewText.FontSize(cardPrevDip);
                    ui.previewText.FontStyle(winrt::Windows::UI::Text::FontStyle::Normal);
                    ui.previewText.Foreground(hasCustomSize ? normalBrush : mutedBrush);
                    ui.previewText.Text(W2H(i18n::Tr("gui.fontsub.system_default") + L" (" + std::to_wstring(effPt) + L" pt)  —  " + sample));
                }
            } else if (hasCycleBlock) {
                if (ui.card)          { ui.card.Background(redTb.bg); ui.card.BorderBrush(redTb.border); }
                if (ui.previewBorder) { ui.previewBorder.Background(redTb.bg); ui.previewBorder.BorderBrush(redTb.border); }
                if (ui.previewText) {
                    ui.previewText.FontFamily(FontFamily::XamlAutoFontFamily());
                    ui.previewText.FontSize(12.5);
                    ui.previewText.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
                    ui.previewText.FontStyle(winrt::Windows::UI::Text::FontStyle::Normal);
                    ui.previewText.Foreground(redTb.title);
                    ui.previewText.Text(W2H(L"\u26A0 " + i18n::Tr("gui.fontsub.cycle.slot_blocked_hint")));
                }
            } else if (r.isUninstalled && r.effectiveFont.empty()) {
                if (ui.card)          { ui.card.Background(redTb.bg); ui.card.BorderBrush(redTb.border); }
                if (ui.previewBorder) { ui.previewBorder.Background(redTb.bg); ui.previewBorder.BorderBrush(redTb.border); }
                if (ui.previewText) {
                    ui.previewText.FontFamily(FontFamily::XamlAutoFontFamily());
                    ui.previewText.FontSize(13.0);
                    ui.previewText.FontWeight(winrt::Windows::UI::Text::FontWeights::Normal());
                    ui.previewText.FontStyle(winrt::Windows::UI::Text::FontStyle::Italic);
                    ui.previewText.Foreground(redTb.title);
                    ui.previewText.Text(W2H(i18n::Tr("gui.fontsub.preview_missing")));
                }
            } else {
                const bool registeredSelf = !r.isUninstalled;
                const ToneBrushes& cardTone = registeredSelf ? greenTb : redTb;
                if (ui.card)          { ui.card.Background(cardTone.bg); ui.card.BorderBrush(cardTone.border); }
                if (ui.previewBorder) { ui.previewBorder.Background(cardTone.bg); ui.previewBorder.BorderBrush(cardTone.border); }
                if (ui.previewText) {
                    ui.previewText.FontWeight(winrt::Windows::UI::Text::FontWeights::Normal());
                    if (!r.effectiveFont.empty()) {
                        ui.previewText.FontFamily(FontFamily(W2H(r.effectiveFont)));
                        ui.previewText.FontSize(cardPrevDip);
                        ui.previewText.FontStyle(winrt::Windows::UI::Text::FontStyle::Normal);
                        ui.previewText.Foreground(normalBrush);
                        ui.previewText.Text(W2H(sample));
                    } else {
                        ui.previewText.FontFamily(FontFamily::XamlAutoFontFamily());
                        ui.previewText.FontSize(cardPrevDip);
                        ui.previewText.FontStyle(winrt::Windows::UI::Text::FontStyle::Normal);
                        ui.previewText.Foreground(mutedBrush);
                        ui.previewText.Text(W2H(i18n::Tr("gui.fontsub.system_default") + L" (" + std::to_wstring(effPt) + L" pt)  —  " + sample));
                    }
                }
            }

            if (ui.card && static_cast<int>(i) == m_highlightedWinUiCardIdx) {
                ui.card.BorderThickness({ 2, 2, 2, 2 });
                ui.card.BorderBrush(SolidColorBrush(QueryWindowsSystemAccentForSurface(dark)));
            } else if (ui.card) {
                ui.card.BorderThickness({ 1, 1, 1, 1 });
            }

            if (ui.adjBorder && ui.adjText) {
                if (adjMsg.empty()) {
                    ui.adjBorder.Visibility(Visibility::Collapsed);
                } else {
                    const ToneBrushes& aTone = hasCycleBlock ? redTb : amberTb;
                    ui.adjBorder.Background(aTone.bg);
                    ui.adjBorder.BorderBrush(aTone.border);
                    ui.adjText.Foreground(aTone.title);
                    ui.adjText.Text(W2H(adjMsg));
                    ui.adjBorder.Visibility(Visibility::Visible);
                }
            }

            const bool winUiReplaced = m_fontSubDraft.winUi.enabled &&
                ((!r.configuredFont.empty() && !r.isUninstalled && !hasCycleBlock) || hasCustomSize);
            StyleFontSubAsteriskBadge(
                ui.replacedBadge, ui.replacedIcon, winUiReplaced, dark,
                i18n::Tr("gui.fontsub.replaced_badge_tip"));

            if (ui.fallbackHost) {
                PopulateSlotFallbackPanel(
                    ui.fallbackHost,
                    FontSubOwnerTier::WinUiComponent,
                    comp,
                    0,
                    r.effectiveFont,
                    cycleReport);
            }
        }
    }

    // 3. All 3 Common Style setting cards + explicit priority adjustment reason boxes + major-region fallbacks
    UpdateCommonStylePreview(0, CardCommonSans(),  BadgeReplacedCommonSans(),  IconReplacedCommonSans(),  BorderPreviewCommonSans(),  LblPreviewCommonSans(),  BorderAdjCommonSans(),  LblAdjCommonSans(),  PanelFallbackCommonSans(),  report.common[0], cycleReport, false);
    UpdateCommonStylePreview(1, CardCommonSerif(), BadgeReplacedCommonSerif(), IconReplacedCommonSerif(), BorderPreviewCommonSerif(), LblPreviewCommonSerif(), BorderAdjCommonSerif(), LblAdjCommonSerif(), PanelFallbackCommonSerif(), report.common[1], cycleReport, false);
    UpdateCommonStylePreview(2, CardCommonMono(),  BadgeReplacedCommonMono(),  IconReplacedCommonMono(),  BorderPreviewCommonMono(),  LblPreviewCommonMono(),  BorderAdjCommonMono(),  LblAdjCommonMono(),  PanelFallbackCommonMono(),  report.common[2], cycleReport, true);
    UpdateFontSubSaveStatusLine();
}

void MainWindow::ScheduleRefreshFontSubPriorityAndPreviews() {
    if (m_fontSubSlotRefreshQueued) return;
    m_fontSubSlotRefreshQueued = true;
    auto disp = m_dispatcher;
    if (disp) {
        disp.TryEnqueue([this]() {
            m_fontSubSlotRefreshQueued = false;
            RefreshFontSubPriorityAndPreviews();
        });
    } else {
        m_fontSubSlotRefreshQueued = false;
        RefreshFontSubPriorityAndPreviews();
    }
}

void MainWindow::SyncFontSubFromBackend(bool forceResetDraft) {
    const uint64_t beRev = Backend().fontSubRevision;
    if (!forceResetDraft && m_fontSubDirty && beRev == m_fontSubSyncedRev) {
        UpdateFontSubSaveStatusLine();
        return;
    }
    if (!forceResetDraft && m_fontSubSyncedRev != 0 && beRev == m_fontSubSyncedRev) {
        UpdateFontSubSaveStatusLine();
        return;
    }

    m_fontSubDraft      = Backend().fontSubSettings;
    m_ruleExtraAddedRegions.assign(m_fontSubDraft.rules.size(), 0u);
    m_fontSubSyncedRev  = beRev;
    m_fontSubDirty      = false;
    CancelOrFlushActiveInlineEditor(/*commitIfNewSource=*/false);
    CloseAllFontSubSuggestionLists();

    // Sync effective per-tab enable flags cleanly (if legacy INI had master Enabled=0, all 3 tabs start unchecked)
    const bool effRules  = m_fontSubDraft.IsRulesEffective();
    const bool effWinUi  = m_fontSubDraft.IsWinUiEffective();
    const bool effCommon = m_fontSubDraft.IsCommonStyleEffective();
    m_fontSubDraft.rulesEnabled       = effRules;
    m_fontSubDraft.winUi.enabled      = effWinUi;
    m_fontSubDraft.commonStyleEnabled = effCommon;
    m_fontSubDraft.enabled            = m_fontSubDraft.HasAnyCategoryEnabled();

    m_syncingUi = true;
    ChkRulesFontEnable().IsChecked(effRules);
    ChkWinUiFontEnable().IsChecked(effWinUi);
    if (m_winUiCardsBuilt) {
        for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
            if (m_winUiCards[i].box) {
                m_winUiCards[i].box.Text(W2H(m_fontSubDraft.winUi.fonts[i]));
            }
        }
        SyncWinUiSizeComboSelections();
    }
    ChkCommonStyleEnable().IsChecked(effCommon);
    AsbCommonSans().Text (W2H(m_fontSubDraft.sansSerifFont));
    AsbCommonSerif().Text(W2H(m_fontSubDraft.serifFont));
    AsbCommonMono().Text (W2H(m_fontSubDraft.fixedWidthFont));
    m_syncingUi = false;

    UpdateFontSubTabChrome();
    RefreshFontSubPriorityAndPreviews();
    UpdateFontSubSaveStatusLine();
    if (m_currentPage == UiNavPage::FontSubstitution) {
        RebuildFontSubRuleList();
    }
}

void MainWindow::UpdateFontSubRebootBanner() {
    std::wstring summary;
    bool restored = false;
    bool pending = !(GetLaunchConfig().standalonePreview && GetLaunchConfig().demoShowcase) &&
                   IsLegacyRebootPendingInCurrentBoot(&summary, &restored);
    if (GetLaunchConfig().demoRebootNotice) {
        pending = true;
        restored = false;
        summary = L"WindowMetrics (Caption, Menu, Status, Icon) · FontSubstitutes (MS Shell Dlg, MS Shell Dlg 2, Segoe UI)";
    }
    m_fontSubRebootPending = pending;

    const ToneBrushes amberTb = GetToneBrushes(L"Amber", Backend().uiDarkMode);

    // Left Navigation "Font Replacement" tab pill + compact InfoBadge + tooltip
    if (BadgeNavFontSubReboot()) {
        BadgeNavFontSubReboot().Background(amberTb.bg);
        BadgeNavFontSubReboot().BorderBrush(amberTb.border);
        if (LblNavFontSubReboot()) {
            LblNavFontSubReboot().Foreground(amberTb.title);
            LblNavFontSubReboot().Text(W2H(i18n::Tr("gui.reboot.nav_pill")));
        }
    }
    if (NavItemFontSub()) {
        const std::wstring navTip = pending
            ? (i18n::Tr("gui.nav.fontsub") + L" — " + i18n::Tr("gui.reboot.title_badge"))
            : i18n::Tr("gui.nav.fontsub");
        ToolTipService::SetToolTip(NavItemFontSub(), box_value(W2H(navTip)));
        winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(NavItemFontSub(), W2H(navTip));
    }
    UpdateNavPaneFooterAndBadges();
    ScheduleTitleBarPassthroughUpdate();
}

size_t MainWindow::CountActiveFontSubReplacements(size_t* outRules, size_t* outWinUi, size_t* outCommon) const {
    const FontSubPriorityReport report = AnalyzeFontSubstitutionPriorities(m_fontSubDraft);
    const FontSubCycleReport& cyc = report.cycles;

    size_t nRules = 0;
    if (m_fontSubDraft.rulesEnabled) {
        for (size_t i = 0; i < m_fontSubDraft.rules.size(); ++i) {
            const auto& rule = m_fontSubDraft.rules[i];
            if (rule.sources.empty() || rule.target.empty()) continue;
            if (!IsFontInstalledOnSystem(rule.target)) continue;
            if (cyc.IsRuleTargetBlocked(i)) continue;
            bool anyValidSrc = false;
            for (const auto& s : rule.sources) {
                if (!s.empty() && !cyc.IsRuleSourceBlocked(i, s)) {
                    anyValidSrc = true;
                    break;
                }
            }
            if (anyValidSrc) ++nRules;
        }
    }

    size_t nWinUi = 0;
    if (m_fontSubDraft.winUi.enabled) {
        for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
            const auto comp = static_cast<WinUiFontComponent>(i);
            const auto& r = report.winUi[i];
            const bool blocked = cyc.IsWinUiSlotBlocked(comp);
            if ((!r.configuredFont.empty() && !r.isUninstalled && !blocked) || r.configuredSizePt > 0) {
                ++nWinUi;
            }
        }
    }

    size_t nCommon = 0;
    if (m_fontSubDraft.commonStyleEnabled) {
        for (int i = 0; i < 3; ++i) {
            const auto& r = report.common[i];
            if (!r.configuredFont.empty() && !r.isUninstalled && !cyc.IsCommonSlotBlocked(i)) {
                ++nCommon;
            }
        }
    }

    if (outRules)  *outRules  = nRules;
    if (outWinUi)  *outWinUi  = nWinUi;
    if (outCommon) *outCommon = nCommon;
    return nRules + nWinUi + nCommon;
}

void MainWindow::StyleFontSubAsteriskBadge(
    Border const& badge,
    winrt::Microsoft::UI::Xaml::Shapes::Path const& icon,
    bool visible,
    bool dark,
    const std::wstring& tooltipText)
{
    if (!badge) return;
    if (!visible) {
        badge.Visibility(Visibility::Collapsed);
        return;
    }
    // Clean bare '*' indicator (no surrounding circle or border) matching the bottom footnote asterisk.
    badge.Background(SolidColorBrush(winrt::Microsoft::UI::Colors::Transparent()));
    badge.BorderBrush(SolidColorBrush(winrt::Microsoft::UI::Colors::Transparent()));
    badge.BorderThickness({ 0, 0, 0, 0 });
    badge.CornerRadius({ 0, 0, 0, 0 });
    if (icon) {
        icon.Stroke(MakeBrushRgb(GetCurrentThemePalette(dark).warn.title));
    }
    if (!tooltipText.empty()) {
        ToolTipService::SetToolTip(badge, box_value(W2H(tooltipText)));
    }
    badge.Visibility(Visibility::Visible);
}

Border MainWindow::MakeFontSubAsteriskBadge(
    double badgeSize,
    double glyphSize,
    bool dark,
    const std::wstring& tooltipText,
    winrt::Microsoft::UI::Xaml::Shapes::Path* outIcon)
{
    Border badge;
    badge.Width(badgeSize);
    badge.Height(std::max(badgeSize, 16.0));
    badge.CornerRadius({ 0, 0, 0, 0 });
    badge.BorderThickness({ 0, 0, 0, 0 });
    badge.Background(SolidColorBrush(winrt::Microsoft::UI::Colors::Transparent()));
    badge.BorderBrush(SolidColorBrush(winrt::Microsoft::UI::Colors::Transparent()));
    badge.HorizontalAlignment(HorizontalAlignment::Left);
    badge.VerticalAlignment(VerticalAlignment::Center);

    // Crisp 6-ray rounded geometric asterisk (identical to XAML Data="M 5,0.8 L 5,9.2 M 1.36,2.9 L 8.64,7.1 M 8.64,2.9 L 1.36,7.1").
    // NOTE: Use XamlReader (or PathFigure::IsFilled(true)) because WinUI 3 Path::Stretch=Uniform
    // computes degenerate 0x0 bounds when PathFigure::IsFilled is false, collapsing the asterisk into a single dot.
    winrt::Microsoft::UI::Xaml::Shapes::Path icon{ nullptr };
    try {
        icon = winrt::Microsoft::UI::Xaml::Markup::XamlReader::Load(
            L"<Path xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation'"
            L" Data='M 5,0.8 L 5,9.2 M 1.36,2.9 L 8.64,7.1 M 8.64,2.9 L 1.36,7.1'"
            L" Stretch='Uniform' StrokeThickness='1.8'"
            L" StrokeStartLineCap='Round' StrokeEndLineCap='Round'"
            L" HorizontalAlignment='Center' VerticalAlignment='Center' />"
        ).try_as<winrt::Microsoft::UI::Xaml::Shapes::Path>();
    } catch (...) {}
    if (!icon) {
        PathGeometry geom;
        auto addRay = [&](float x0, float y0, float x1, float y1) {
            PathFigure fig;
            fig.StartPoint(winrt::Windows::Foundation::Point{ x0, y0 });
            fig.IsClosed(false);
            fig.IsFilled(true);
            LineSegment seg;
            seg.Point(winrt::Windows::Foundation::Point{ x1, y1 });
            fig.Segments().Append(seg);
            geom.Figures().Append(fig);
        };
        addRay(5.0f, 0.8f, 5.0f, 9.2f);
        addRay(1.36f, 2.9f, 8.64f, 7.1f);
        addRay(8.64f, 2.9f, 1.36f, 7.1f);
        icon = winrt::Microsoft::UI::Xaml::Shapes::Path();
        icon.Data(geom);
        icon.Stretch(Stretch::Uniform);
        icon.StrokeThickness(1.8);
        icon.StrokeStartLineCap(PenLineCap::Round);
        icon.StrokeEndLineCap(PenLineCap::Round);
        icon.HorizontalAlignment(HorizontalAlignment::Center);
        icon.VerticalAlignment(VerticalAlignment::Center);
    }
    icon.Width(glyphSize);
    icon.Height(glyphSize);

    badge.Child(icon);
    StyleFontSubAsteriskBadge(badge, icon, true, dark, tooltipText);
    if (outIcon) *outIcon = icon;
    return badge;
}

void MainWindow::UpdateFontSubSaveStatusLine() {
    if (!LblFontSubSaveStatus()) return;
    const bool dark = Backend().uiDarkMode;
    const size_t activeCount = CountActiveFontSubReplacements();
    const bool rebootPending =
        (!(GetLaunchConfig().standalonePreview && GetLaunchConfig().demoShowcase) && IsLegacyRebootPendingInCurrentBoot()) ||
        GetLaunchConfig().demoRebootNotice;

    const auto& savePal = GetCurrentThemePalette(dark);
    const bool showAsterisk = (activeCount > 0) || rebootPending;
    // Footnote uses a clean bare '*' (no surrounding circle) so it reads naturally alongside the restart notice.
    if (BadgeFontSubFootnoteAsterisk()) {
        BadgeFontSubFootnoteAsterisk().Background(SolidColorBrush(winrt::Microsoft::UI::Colors::Transparent()));
        BadgeFontSubFootnoteAsterisk().BorderBrush(SolidColorBrush(winrt::Microsoft::UI::Colors::Transparent()));
        if (IconFontSubFootnoteAsterisk()) {
            IconFontSubFootnoteAsterisk().Stroke(MakeBrushRgb(savePal.warn.title));
        }
        ToolTipService::SetToolTip(BadgeFontSubFootnoteAsterisk(), box_value(W2H(i18n::Tr("gui.fontsub.replaced_badge_tip"))));
        BadgeFontSubFootnoteAsterisk().Visibility(showAsterisk ? Visibility::Visible : Visibility::Collapsed);
    }

    if (m_fontSubDirty) {
        LblFontSubSaveStatus().Text(W2H(i18n::Tr("gui.fontsub.footnote.dirty")));
        LblFontSubSaveStatus().Foreground(MakeBrushRgb(savePal.warn.title));
    } else if (rebootPending) {
        LblFontSubSaveStatus().Text(W2H(activeCount > 0
            ? i18n::TrFmt("gui.fontsub.footnote.reboot_rec", activeCount)
            : i18n::Tr("gui.fontsub.footnote.reboot_rec_restore")));
        LblFontSubSaveStatus().Foreground(MakeBrushRgb(savePal.warn.title));
    } else if (activeCount > 0) {
        LblFontSubSaveStatus().Text(W2H(i18n::TrFmt("gui.fontsub.footnote.active", activeCount)));
        LblFontSubSaveStatus().Foreground(MakeBrushRgb(savePal.active.title));
    } else {
        LblFontSubSaveStatus().Text(W2H(i18n::Tr("gui.fontsub.footnote.none")));
        LblFontSubSaveStatus().Foreground(MakeBrushRgb(savePal.surface.mutedText));
    }
}

void MainWindow::EnsureFontSuggestionCache() {
    auto allFonts = EnumerateInstalledSystemFonts(false);
    if (!m_allFontSuggestionItems.empty() && allFonts.size() == m_cachedSystemFontCount) {
        return;
    }
    m_allFontSuggestionItems.clear();
    m_fontSuggestionIndexByLower.clear();
    m_allFontSuggestionItems.reserve(allFonts.size());
    m_fontSuggestionIndexByLower.reserve(allFonts.size());

    for (const auto& name : allFonts) {
        std::wstring previewName = ResolveCanonicalInstalledFontName(name);
        if (previewName.empty()) previewName = name;
        const size_t idx = m_allFontSuggestionItems.size();
        m_allFontSuggestionItems.emplace_back(W2H(name), W2H(previewName));
        m_fontSuggestionIndexByLower.emplace(ToLowerFontKey(name), idx);
    }
    m_cachedSystemFontCount = allFonts.size();
}

void MainWindow::PopulateAutoSuggestItems(AutoSuggestBox const& box, const std::wstring& query, bool openWhenEmpty) {
    if (!box) return;
    EnsureFontSuggestionCache();

    const std::wstring trimmed = TrimFontName(query);
    auto vec = winrt::single_threaded_observable_vector<IInspectable>();

    if (trimmed.empty()) {
        // When nothing is typed, show ALL fonts registered on the system!
        for (const auto& item : m_allFontSuggestionItems) {
            vec.Append(item);
        }
    } else {
        auto matches = SearchInstalledSystemFonts(trimmed, 0);
        for (const auto& name : matches) {
            auto it = m_fontSuggestionIndexByLower.find(ToLowerFontKey(name));
            if (it != m_fontSuggestionIndexByLower.end() && it->second < m_allFontSuggestionItems.size()) {
                vec.Append(m_allFontSuggestionItems[it->second]);
            } else {
                std::wstring previewName = ResolveCanonicalInstalledFontName(name);
                if (previewName.empty()) previewName = name;
                vec.Append(winrt::SaeotWinUI::FontSuggestionItem(W2H(name), W2H(previewName)));
            }
        }
    }

    box.ItemsSource(vec);
    if (openWhenEmpty && trimmed.empty() && vec.Size() > 0) {
        box.IsSuggestionListOpen(true);
    }
}

void MainWindow::PopulateAutoSuggestItemsForRegion(
    AutoSuggestBox const& box,
    FontUnicodeRegion region,
    const std::wstring& query,
    bool openWhenEmpty)
{
    if (!box) return;
    EnsureFontSuggestionCache();

    const std::wstring trimmed = TrimFontName(query);
    auto matches = SearchInstalledSystemFontsForRegion(region, trimmed, 0);
    auto vec = winrt::single_threaded_observable_vector<IInspectable>();

    for (const auto& name : matches) {
        auto it = m_fontSuggestionIndexByLower.find(ToLowerFontKey(name));
        if (it != m_fontSuggestionIndexByLower.end() && it->second < m_allFontSuggestionItems.size()) {
            vec.Append(m_allFontSuggestionItems[it->second]);
        } else {
            std::wstring previewName = ResolveCanonicalInstalledFontName(name);
            if (previewName.empty()) previewName = name;
            vec.Append(winrt::SaeotWinUI::FontSuggestionItem(W2H(name), W2H(previewName)));
        }
    }

    box.ItemsSource(vec);
    if (openWhenEmpty && trimmed.empty() && vec.Size() > 0) {
        box.IsSuggestionListOpen(true);
    }
}

void MainWindow::AttachAutoSuggestOpenOnPointer(AutoSuggestBox const& box) {
    if (!box) return;
    box.AddHandler(
        UIElement::PointerPressedEvent(),
        box_value(PointerEventHandler([this, box](IInspectable const&, PointerRoutedEventArgs const&) {
            if (box.IsSuggestionListOpen()) return;
            auto disp = m_dispatcher;
            if (!disp) return;
            disp.TryEnqueue([this, box]() {
                try {
                    if (GetTickCount64() < m_suppressFontAutoOpenUntilTick) return;
                    if (box && !box.IsSuggestionListOpen() && IsElementOrDescendantFocused(box)) {
                        PopulateAutoSuggestItems(box, box.Text().c_str(), false);
                        if (auto src = box.ItemsSource().try_as<winrt::Windows::Foundation::Collections::IVector<IInspectable>>()) {
                            if (src.Size() > 0) {
                                box.IsSuggestionListOpen(true);
                            }
                        }
                    }
                } catch (...) {}
            });
        })),
        true);
}

void MainWindow::AttachAutoSuggestOpenOnPointerForRegion(AutoSuggestBox const& box, FontUnicodeRegion region) {
    if (!box) return;
    box.AddHandler(
        UIElement::PointerPressedEvent(),
        box_value(PointerEventHandler([this, box, region](IInspectable const&, PointerRoutedEventArgs const&) {
            if (box.IsSuggestionListOpen()) return;
            auto disp = m_dispatcher;
            if (!disp) return;
            disp.TryEnqueue([this, box, region]() {
                try {
                    if (GetTickCount64() < m_suppressFontAutoOpenUntilTick) return;
                    if (box && !box.IsSuggestionListOpen() && IsElementOrDescendantFocused(box)) {
                        PopulateAutoSuggestItemsForRegion(box, region, box.Text().c_str(), false);
                        if (auto src = box.ItemsSource().try_as<winrt::Windows::Foundation::Collections::IVector<IInspectable>>()) {
                            if (src.Size() > 0) {
                                box.IsSuggestionListOpen(true);
                            }
                        }
                    }
                } catch (...) {}
            });
        })),
        true);
}

void MainWindow::UpdateCommonStylePreview(
    int commonIdx,
    Border const& cardBorder,
    Border const& replacedBadge,
    winrt::Microsoft::UI::Xaml::Shapes::Path const& replacedIcon,
    Border const& previewBorder,
    TextBlock const& previewTb,
    Border const& adjBorder,
    TextBlock const& adjTb,
    StackPanel const& fallbackHost,
    const CommonStyleResolution& res,
    const FontSubCycleReport& cycleReport,
    bool isMono)
{
    if (!previewTb) return;
    const std::wstring& trimmed = res.configuredFont;
    if (commonIdx >= 0 && commonIdx < 3 && m_commonSyncButtons[commonIdx]) {
        m_commonSyncButtons[commonIdx]();
    }

    const bool dark = Backend().uiDarkMode;
    const auto& commonSurf = GetCurrentThemePalette(dark).surface;
    const SolidColorBrush neutralCardBg = MakeBrushRgb(commonSurf.subtleSurface);
    const SolidColorBrush neutralPrevBg = MakeBrushRgb(commonSurf.cardBg);
    const SolidColorBrush neutralBorder = MakeBrushRgb(commonSurf.cardBorder);
    const SolidColorBrush mutedBrush    = MakeBrushRgb(commonSurf.mutedText);
    const SolidColorBrush normalBrush   = dark ? MakeBrush(241, 245, 249) : MakeBrush(24, 24, 27);
    const ToneBrushes greenTb = GetToneBrushes(L"Emerald", dark);
    const ToneBrushes redTb   = GetToneBrushes(L"Red", dark);
    const ToneBrushes amberTb = GetToneBrushes(L"Amber", dark);

    const auto slotCycleIssues = cycleReport.IssuesForCommonSlot(commonIdx);
    bool hasCycleBlock = cycleReport.IsCommonSlotBlocked(commonIdx);
    std::wstring adjMsg = FormatSlotCycleAndAdjustmentsText(slotCycleIssues, res.adjustments, hasCycleBlock);
    if (cycleReport.IsCommonSlotBlocked(commonIdx)) hasCycleBlock = true;
    if (!trimmed.empty() && !res.isUninstalled && !hasCycleBlock) {
        const std::wstring gaspTarget = res.effectiveFont.empty() ? trimmed : res.effectiveFont;
        const std::wstring gaspWarn   = FormatFontGaspWarningText(gaspTarget);
        if (!gaspWarn.empty()) {
            if (!adjMsg.empty()) adjMsg += L"\n";
            adjMsg += L"\u26A0 " + gaspWarn;
        }
    }

    const std::wstring sample = isMono
        ? i18n::Tr("gui.fontsub.preview_sample_mono")
        : i18n::Tr("gui.fontsub.preview_sample");

    if (trimmed.empty()) {
        if (cardBorder)    { cardBorder.Background(neutralCardBg); cardBorder.BorderBrush(neutralBorder); }
        if (previewBorder) { previewBorder.Background(neutralPrevBg); previewBorder.BorderBrush(neutralBorder); }
        previewTb.FontFamily(FontFamily::XamlAutoFontFamily());
        previewTb.FontWeight(winrt::Windows::UI::Text::FontWeights::Normal());
        previewTb.FontStyle(winrt::Windows::UI::Text::FontStyle::Normal);
        previewTb.Foreground(mutedBrush);
        previewTb.Text(W2H(i18n::Tr("gui.fontsub.system_default") + L"  —  " + sample));
    } else if (hasCycleBlock) {
        if (cardBorder)    { cardBorder.Background(redTb.bg); cardBorder.BorderBrush(redTb.border); }
        if (previewBorder) { previewBorder.Background(redTb.bg); previewBorder.BorderBrush(redTb.border); }
        previewTb.FontFamily(FontFamily::XamlAutoFontFamily());
        previewTb.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        previewTb.FontStyle(winrt::Windows::UI::Text::FontStyle::Normal);
        previewTb.Foreground(redTb.title);
        previewTb.Text(W2H(L"\u26A0 " + i18n::Tr("gui.fontsub.cycle.slot_blocked_hint")));
    } else if (res.isUninstalled && res.effectiveFont.empty()) {
        if (cardBorder)    { cardBorder.Background(redTb.bg); cardBorder.BorderBrush(redTb.border); }
        if (previewBorder) { previewBorder.Background(redTb.bg); previewBorder.BorderBrush(redTb.border); }
        previewTb.FontFamily(FontFamily::XamlAutoFontFamily());
        previewTb.FontWeight(winrt::Windows::UI::Text::FontWeights::Normal());
        previewTb.FontStyle(winrt::Windows::UI::Text::FontStyle::Italic);
        previewTb.Foreground(redTb.title);
        previewTb.Text(W2H(i18n::Tr("gui.fontsub.preview_missing")));
    } else {
        const ToneBrushes& cardTone = res.isUninstalled ? redTb : greenTb;
        if (cardBorder)    { cardBorder.Background(cardTone.bg); cardBorder.BorderBrush(cardTone.border); }
        if (previewBorder) { previewBorder.Background(cardTone.bg); previewBorder.BorderBrush(cardTone.border); }
        previewTb.FontWeight(winrt::Windows::UI::Text::FontWeights::Normal());
        if (!res.effectiveFont.empty()) {
            previewTb.FontFamily(FontFamily(W2H(res.effectiveFont)));
            previewTb.FontStyle(winrt::Windows::UI::Text::FontStyle::Normal);
            previewTb.Foreground(normalBrush);
            previewTb.Text(W2H(sample));
        } else {
            previewTb.FontFamily(FontFamily::XamlAutoFontFamily());
            previewTb.FontStyle(winrt::Windows::UI::Text::FontStyle::Normal);
            previewTb.Foreground(mutedBrush);
            previewTb.Text(W2H(i18n::Tr("gui.fontsub.system_default") + L"  —  " + sample));
        }
    }

    if (adjBorder && adjTb) {
        if (adjMsg.empty()) {
            adjBorder.Visibility(Visibility::Collapsed);
        } else {
            const ToneBrushes& aTone = hasCycleBlock ? redTb : amberTb;
            adjBorder.Background(aTone.bg);
            adjBorder.BorderBrush(aTone.border);
            adjTb.Foreground(aTone.title);
            adjTb.Text(W2H(adjMsg));
            adjBorder.Visibility(Visibility::Visible);
        }
    }

    const bool commonReplaced = m_fontSubDraft.commonStyleEnabled &&
        !trimmed.empty() && !res.isUninstalled && !hasCycleBlock;
    StyleFontSubAsteriskBadge(
        replacedBadge, replacedIcon, commonReplaced, dark,
        i18n::Tr("gui.fontsub.replaced_badge_tip"));

    if (fallbackHost) {
        PopulateSlotFallbackPanel(
            fallbackHost,
            FontSubOwnerTier::CommonStyle,
            WinUiFontComponent::SystemUi,
            commonIdx,
            res.effectiveFont,
            cycleReport);
    }
}

UIElement MainWindow::BuildSlotRegionFallbackChipControl(
    const std::wstring& fontName,
    FontSubOwnerTier ownerTier,
    WinUiFontComponent winUiComp,
    int commonIdx,
    FontUnicodeRegion region,
    bool cycleBlocked)
{
    const bool dark = Backend().uiDarkMode;
    const bool installed = IsFontInstalledOnSystem(fontName);
    const bool covers    = installed && DoesInstalledFontCoverRegion(fontName, region);
    const wchar_t* toneName = (!installed || cycleBlocked) ? L"Red" : (covers ? L"Emerald" : L"Amber");
    const ToneBrushes chipTone = GetToneBrushes(toneName, dark);

    Grid chipGrid;
    chipGrid.CornerRadius({ 6, 6, 6, 6 });
    chipGrid.BorderThickness({ 1, 1, 1, 1 });
    chipGrid.Background(chipTone.bg);
    chipGrid.BorderBrush(chipTone.border);
    chipGrid.MinHeight(28);
    chipGrid.VerticalAlignment(VerticalAlignment::Center);

    TextBlock lbl;
    lbl.Text(W2H(cycleBlocked ? (L"\u26A0 " + fontName) : fontName));
    lbl.FontSize(12);
    lbl.Foreground(chipTone.title);
    lbl.FontWeight(winrt::Windows::UI::Text::FontWeights::Medium());
    lbl.VerticalAlignment(VerticalAlignment::Center);

    Button mainBtn;
    mainBtn.Content(lbl);
    mainBtn.Padding({ 9, 4, 22, 4 });
    mainBtn.MinWidth(0);
    mainBtn.MinHeight(26);
    mainBtn.Background(SolidColorBrush(winrt::Microsoft::UI::Colors::Transparent()));
    mainBtn.BorderThickness({ 0, 0, 0, 0 });
    mainBtn.CornerRadius({ 5, 5, 5, 5 });
    mainBtn.IsTabStop(true);
    ToolTipService::SetToolTip(mainBtn, box_value(W2H(i18n::Tr("gui.fontsub.chip.edit_tip"))));

    mainBtn.Click([this, ownerTier, winUiComp, commonIdx, region](IInspectable const&, RoutedEventArgs const&) {
        CancelOrFlushActiveInlineEditor(/*commitIfNewSource=*/false);
        CloseAllFontSubSuggestionLists();
        RevertUncommittedPersistentFontBoxes();
        ActiveFontChipEditor ed{};
        ed.active           = true;
        ed.ownerTier        = ownerTier;
        ed.winUiComp        = winUiComp;
        ed.commonIdx        = commonIdx;
        ed.isRegionFallback = true;
        ed.region           = region;
        ed.isAdd            = false;
        m_activeFontEditor  = ed;
        ScheduleRefreshFontSubPriorityAndPreviews();
    });

    auto clearThisFallback = [this, ownerTier, winUiComp, commonIdx, region]() {
        FontSlotFallbackPolicy& slotFb = (ownerTier == FontSubOwnerTier::WinUiComponent)
            ? m_fontSubDraft.winUi.FallbackAt(winUiComp)
            : m_fontSubDraft.CommonFallbackAt(commonIdx);
        slotFb.ClearRegionFallbackFont(region);
        m_fontSubDirty = true;
        CancelOrFlushActiveInlineEditor(/*commitIfNewSource=*/false);
        m_suppressFontAutoOpenUntilTick = GetTickCount64() + 300;
        ParkFontSubFocusNeutrally();
        UpdateFontSubSaveStatusLine();
        ScheduleRefreshFontSubPriorityAndPreviews();
    };

    mainBtn.KeyDown([clearThisFallback](IInspectable const&, KeyRoutedEventArgs const& args) {
        if (args.Key() == VirtualKey::Delete) {
            args.Handled(true);
            clearThisFallback();
        }
    });

    Button removeBtn;
    removeBtn.Content(box_value(L"×"));
    removeBtn.HorizontalAlignment(HorizontalAlignment::Right);
    removeBtn.VerticalAlignment(VerticalAlignment::Top);
    removeBtn.Width(17);
    removeBtn.Height(17);
    removeBtn.MinWidth(17);
    removeBtn.MinHeight(17);
    removeBtn.Padding({ 0, 0, 0, 0 });
    removeBtn.Margin({ 0, 1, 1, 0 });
    removeBtn.FontSize(10);
    removeBtn.Foreground(chipTone.title);
    removeBtn.Background(SolidColorBrush(winrt::Microsoft::UI::Colors::Transparent()));
    removeBtn.BorderThickness({ 0, 0, 0, 0 });
    removeBtn.CornerRadius({ 4, 4, 4, 4 });
    removeBtn.IsTabStop(false);
    ToolTipService::SetToolTip(removeBtn, box_value(W2H(i18n::Tr("gui.fontsub.chip.remove_tip"))));
    removeBtn.Click([clearThisFallback](IInspectable const&, RoutedEventArgs const&) {
        clearThisFallback();
    });

    chipGrid.Children().Append(mainBtn);
    chipGrid.Children().Append(removeBtn);
    return chipGrid;
}

void MainWindow::PopulateSlotFallbackPanel(
    StackPanel const& host,
    FontSubOwnerTier ownerTier,
    WinUiFontComponent winUiComp,
    int commonIdx,
    const std::wstring& effectiveFont,
    const FontSubCycleReport& cycleReport)
{
    if (!host) return;
    host.Children().Clear();

    if (effectiveFont.empty() || !IsFontInstalledOnSystem(effectiveFont)) {
        host.Visibility(Visibility::Collapsed);
        return;
    }

    const FontSlotFallbackPolicy& slotFb = (ownerTier == FontSubOwnerTier::WinUiComponent)
        ? m_fontSubDraft.winUi.FallbackAt(winUiComp)
        : m_fontSubDraft.CommonFallbackAt(commonIdx);

    const bool dark = Backend().uiDarkMode;
    const SolidColorBrush rowBg       = dark ? MakeBrush(31, 33, 38)    : MakeBrush(241, 245, 249);
    const SolidColorBrush rowBorder   = dark ? MakeBrush(58, 62, 71)    : MakeBrush(226, 232, 240);
    const SolidColorBrush prevBg      = dark ? MakeBrush(38, 40, 46)    : MakeBrush(251, 251, 253);
    const SolidColorBrush mutedBrush  = dark ? MakeBrush(148, 163, 184) : MakeBrush(100, 116, 139);
    const SolidColorBrush normalBrush = dark ? MakeBrush(241, 245, 249) : MakeBrush(24, 24, 27);
    const ToneBrushes greenTb         = GetToneBrushes(L"Emerald", dark);
    const ToneBrushes redTb           = GetToneBrushes(L"Red", dark);
    const ToneBrushes amberTb         = GetToneBrushes(L"Amber", dark);

    // Option 1 (default true): Render unassigned / unsupported regions with system UI default font
    CheckBox chkFallbackSys;
    chkFallbackSys.IsChecked(slotFb.fallbackToSystemDefault);
    chkFallbackSys.MinWidth(0);
    chkFallbackSys.VerticalContentAlignment(VerticalAlignment::Center);
    chkFallbackSys.Padding({ 8, 2, 0, 2 });
    TextBlock chkFbLabel;
    chkFbLabel.Text(W2H(i18n::Tr("gui.fontsub.slot.fallback_sys_default")));
    chkFbLabel.FontSize(12.5);
    chkFbLabel.Foreground(normalBrush);
    chkFbLabel.TextWrapping(TextWrapping::Wrap);
    chkFbLabel.VerticalAlignment(VerticalAlignment::Center);
    chkFallbackSys.Content(chkFbLabel);
    ToolTipService::SetToolTip(chkFallbackSys, box_value(W2H(i18n::Tr("gui.fontsub.slot.fallback_sys_default_tip"))));
    auto onFallbackToggle = [this, ownerTier, winUiComp, commonIdx](bool checked) {
        FontSlotFallbackPolicy& fb = (ownerTier == FontSubOwnerTier::WinUiComponent)
            ? m_fontSubDraft.winUi.FallbackAt(winUiComp)
            : m_fontSubDraft.CommonFallbackAt(commonIdx);
        if (fb.fallbackToSystemDefault != checked) {
            fb.fallbackToSystemDefault = checked;
            m_fontSubDirty = true;
            UpdateFontSubSaveStatusLine();
            ScheduleRefreshFontSubPriorityAndPreviews();
        }
    };
    chkFallbackSys.Checked([onFallbackToggle](IInspectable const&, RoutedEventArgs const&) { onFallbackToggle(true); });
    chkFallbackSys.Unchecked([onFallbackToggle](IInspectable const&, RoutedEventArgs const&) { onFallbackToggle(false); });
    host.Children().Append(chkFallbackSys);

    // Option 2: Analyze major character regions (C, J, K, Latin, Extended Latin, Symbols...)
    // that the active font cannot render, plus any extra region the user explicitly configured.
    const FontUnicodeRegionMask missingMask = ComputeMajorMissingRegionsForFont(effectiveFont);
    std::vector<FontUnicodeRegion> displayedRegions;
    for (size_t ri = 0; ri < kFontUnicodeRegionCount; ++ri) {
        const auto reg = static_cast<FontUnicodeRegion>(ri);
        if ((missingMask & FontRegionBit(reg)) != 0u || !slotFb.GetRegionFallbackFont(reg).empty()) {
            displayedRegions.push_back(reg);
        }
    }

    if (displayedRegions.empty()) {
        Border okStrip;
        okStrip.CornerRadius({ 6, 6, 6, 6 });
        okStrip.Padding({ 10, 6, 10, 6 });
        okStrip.BorderThickness({ 1, 1, 1, 1 });
        okStrip.Background(greenTb.bg);
        okStrip.BorderBrush(greenTb.border);
        TextBlock okTb;
        okTb.Text(W2H(i18n::Tr("gui.fontsub.slot.missing_regions_none")));
        okTb.FontSize(11.5);
        okTb.Foreground(greenTb.title);
        okTb.TextWrapping(TextWrapping::Wrap);
        okStrip.Child(okTb);
        host.Children().Append(okStrip);
        host.Visibility(Visibility::Visible);
        return;
    }

    auto makeSlotRegionPlusBtn = [&](FontUnicodeRegion reg) -> Button {
        Button b;
        b.Content(box_value(L"+"));
        b.Width(28);
        b.Height(28);
        b.MinWidth(28);
        b.MinHeight(28);
        b.Padding({ 0, 0, 0, 0 });
        b.FontSize(13.5);
        b.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        b.CornerRadius({ 6, 6, 6, 6 });
        b.VerticalAlignment(VerticalAlignment::Center);
        ToolTipService::SetToolTip(b, box_value(W2H(i18n::Tr("gui.fontsub.rule.region_fallback_add_tip"))));
        b.Click([this, ownerTier, winUiComp, commonIdx, reg](IInspectable const&, RoutedEventArgs const&) {
            CancelOrFlushActiveInlineEditor(/*commitIfNewSource=*/false);
            CloseAllFontSubSuggestionLists();
            RevertUncommittedPersistentFontBoxes();
            ActiveFontChipEditor ed{};
            ed.active           = true;
            ed.ownerTier        = ownerTier;
            ed.winUiComp        = winUiComp;
            ed.commonIdx        = commonIdx;
            ed.isRegionFallback = true;
            ed.region           = reg;
            ed.isAdd            = true;
            m_activeFontEditor  = ed;
            ScheduleRefreshFontSubPriorityAndPreviews();
        });
        return b;
    };

    Border missBox;
    missBox.CornerRadius({ 6, 6, 6, 6 });
    missBox.Padding({ 10, 8, 10, 8 });
    missBox.BorderThickness({ 1, 1, 1, 1 });
    missBox.Background(prevBg);
    missBox.BorderBrush(amberTb.border);

    StackPanel missStack;
    missStack.Spacing(6);

    StackPanel missHdrStack;
    missHdrStack.Spacing(2);

    TextBlock missHdr;
    missHdr.Text(W2H(i18n::TrFmt("gui.fontsub.slot.missing_regions_hdr", displayedRegions.size())));
    missHdr.FontSize(12);
    missHdr.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    missHdr.Foreground(amberTb.title);
    missHdr.TextWrapping(TextWrapping::Wrap);
    missHdrStack.Children().Append(missHdr);

    TextBlock missDesc;
    missDesc.Text(W2H(i18n::Tr("gui.fontsub.slot.missing_regions_desc")));
    missDesc.FontSize(11);
    missDesc.Foreground(mutedBrush);
    missDesc.TextWrapping(TextWrapping::Wrap);
    missHdrStack.Children().Append(missDesc);
    missStack.Children().Append(missHdrStack);

    for (const FontUnicodeRegion reg : displayedRegions) {
        const std::wstring regName   = i18n::Tr(GetFontUnicodeRegionI18nKey(reg));
        const std::wstring regSample = GetFontUnicodeRegionSample(reg);
        const std::wstring curFb     = slotFb.GetRegionFallbackFont(reg);
        const bool editingRegHere = m_activeFontEditor.active &&
            m_activeFontEditor.isRegionFallback &&
            m_activeFontEditor.ownerTier == ownerTier &&
            m_activeFontEditor.region == reg &&
            ((ownerTier == FontSubOwnerTier::WinUiComponent && m_activeFontEditor.winUiComp == winUiComp) ||
             (ownerTier == FontSubOwnerTier::CommonStyle    && m_activeFontEditor.commonIdx == commonIdx));

        Border regCard;
        regCard.CornerRadius({ 5, 5, 5, 5 });
        regCard.Padding({ 9, 6, 9, 6 });
        regCard.BorderThickness({ 1, 1, 1, 1 });
        regCard.Background(rowBg);
        regCard.BorderBrush(rowBorder);

        winrt::SaeotWinUI::WrapPanel regTitleWrap;
        regTitleWrap.HorizontalSpacing(6);
        regTitleWrap.VerticalSpacing(3);
        regTitleWrap.VerticalAlignment(VerticalAlignment::Center);

        TextBlock regNameTb;
        regNameTb.Text(W2H(regName));
        regNameTb.FontSize(12);
        regNameTb.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        regNameTb.Foreground(normalBrush);
        regNameTb.TextWrapping(TextWrapping::Wrap);
        regNameTb.VerticalAlignment(VerticalAlignment::Center);
        regTitleWrap.Children().Append(regNameTb);

        if (!regSample.empty()) {
            Border sampBadge;
            sampBadge.CornerRadius({ 4, 4, 4, 4 });
            sampBadge.Padding({ 6, 1, 6, 1 });
            sampBadge.Background(prevBg);
            sampBadge.BorderThickness({ 1, 1, 1, 1 });
            sampBadge.BorderBrush(rowBorder);
            TextBlock sampTb;
            sampTb.Text(W2H(regSample));
            sampTb.FontSize(11.5);
            sampTb.Foreground(mutedBrush);
            sampTb.TextWrapping(TextWrapping::Wrap);
            sampBadge.Child(sampTb);
            regTitleWrap.Children().Append(sampBadge);
        }

        winrt::SaeotWinUI::WrapPanel regPickerWrap;
        regPickerWrap.HorizontalSpacing(6);
        regPickerWrap.VerticalSpacing(4);
        regPickerWrap.VerticalAlignment(VerticalAlignment::Center);

        auto applySlotRegionPaste = [this, ownerTier, winUiComp, commonIdx, reg](const std::wstring& pasted) {
            FontSlotFallbackPolicy& fb = (ownerTier == FontSubOwnerTier::WinUiComponent)
                ? m_fontSubDraft.winUi.FallbackAt(winUiComp)
                : m_fontSubDraft.CommonFallbackAt(commonIdx);
            if (fb.GetRegionFallbackFont(reg) != pasted) {
                fb.SetRegionFallbackFont(reg, pasted);
                m_fontSubDirty = true;
                UpdateFontSubSaveStatusLine();
                ScheduleRefreshFontSubPriorityAndPreviews();
            }
        };

        if (editingRegHere) {
            regPickerWrap.Children().Append(BuildInlineFontEditorControl(m_activeFontEditor, curFb));
        } else if (!curFb.empty()) {
            const bool regCycleBlocked = (ownerTier == FontSubOwnerTier::WinUiComponent)
                ? cycleReport.IsWinUiRegionFallbackBlocked(winUiComp, reg)
                : cycleReport.IsCommonRegionFallbackBlocked(commonIdx, reg);
            regPickerWrap.Children().Append(
                BuildSlotRegionFallbackChipControl(curFb, ownerTier, winUiComp, commonIdx, reg, regCycleBlocked));
            regPickerWrap.Children().Append(MakeFontCopyIconButton(curFb, 28.0));
            regPickerWrap.Children().Append(MakeFontPasteIconButton(28.0, applySlotRegionPaste));
            const bool fbInstalled = IsFontInstalledOnSystem(curFb);
            const bool fbCovers    = fbInstalled && DoesInstalledFontCoverRegion(curFb, reg);
            TextBlock fbStatusTb;
            fbStatusTb.VerticalAlignment(VerticalAlignment::Center);
            fbStatusTb.TextWrapping(TextWrapping::Wrap);
            if (regCycleBlocked) {
                fbStatusTb.FontSize(11);
                fbStatusTb.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
                fbStatusTb.Foreground(redTb.title);
                const auto regIssues = (ownerTier == FontSubOwnerTier::WinUiComponent)
                    ? cycleReport.IssuesForWinUiRegionFallback(winUiComp, reg)
                    : cycleReport.IssuesForCommonRegionFallback(commonIdx, reg);
                fbStatusTb.Text(W2H(L"\u26A0 " + (regIssues.empty()
                    ? i18n::Tr("gui.fontsub.cycle.target_blocked_hint")
                    : FormatCycleIssueText(regIssues.front()))));
            } else if (fbCovers && !regSample.empty()) {
                const std::wstring canonFb = ResolveCanonicalInstalledFontName(curFb);
                fbStatusTb.FontFamily(FontFamily(W2H(canonFb)));
                fbStatusTb.FontSize(13);
                fbStatusTb.Foreground(normalBrush);
                fbStatusTb.Text(W2H(regSample));
            } else if (!fbInstalled) {
                fbStatusTb.FontSize(11);
                fbStatusTb.FontStyle(winrt::Windows::UI::Text::FontStyle::Italic);
                fbStatusTb.Foreground(redTb.title);
                fbStatusTb.Text(W2H(i18n::Tr("gui.fontsub.preview_missing")));
            } else {
                fbStatusTb.FontSize(11);
                fbStatusTb.Foreground(amberTb.title);
                fbStatusTb.Text(W2H(i18n::Tr("gui.fontsub.rule.region_not_covered_warn")));
            }
            regPickerWrap.Children().Append(fbStatusTb);
        } else {
            regPickerWrap.Children().Append(makeSlotRegionPlusBtn(reg));
            regPickerWrap.Children().Append(MakeFontPasteIconButton(28.0, applySlotRegionPaste));
            const auto avail = EnumerateInstalledSystemFontsForRegion(reg, false);
            TextBlock emptyHint;
            emptyHint.FontSize(11.5);
            emptyHint.VerticalAlignment(VerticalAlignment::Center);
            emptyHint.TextWrapping(TextWrapping::Wrap);
            if (avail.empty()) {
                emptyHint.Foreground(redTb.title);
                emptyHint.Text(W2H(i18n::Tr("gui.fontsub.rule.region_no_installed_fonts")));
            } else if (slotFb.fallbackToSystemDefault) {
                emptyHint.Foreground(mutedBrush);
                emptyHint.Text(W2H(i18n::Tr("gui.fontsub.slot.region_fallback_sys_hint")));
            } else {
                emptyHint.Foreground(amberTb.title);
                emptyHint.Text(W2H(i18n::Tr("gui.fontsub.rule.region_fallback_allow_missing")));
            }
            regPickerWrap.Children().Append(emptyHint);
        }

        // Always stack Region header above the companion font picker/preview at 100% card width
        // (matching Tier-1 custom rules): eliminates hardcoded left-column squeezing into 1-char vertical columns
        // inside 2-column WinUI cards, 3-column Common Style cards, or compact windows!
        StackPanel regRowStack;
        regRowStack.Spacing(6);
        regRowStack.Children().Append(regTitleWrap);
        regRowStack.Children().Append(regPickerWrap);
        regCard.Child(regRowStack);
        missStack.Children().Append(regCard);
    }

    missBox.Child(missStack);
    host.Children().Append(missBox);
    host.Visibility(Visibility::Visible);
}

void MainWindow::UpdateAllCommonStylePreviews() {
    RefreshFontSubPriorityAndPreviews();
}

void MainWindow::HandleCommonStyleCommit(int which, const std::wstring& value) {
    const std::wstring trimmed = TrimFontName(value);
    std::wstring* slot = (which == 0) ? &m_fontSubDraft.sansSerifFont
                       : (which == 1) ? &m_fontSubDraft.serifFont
                                      : &m_fontSubDraft.fixedWidthFont;
    if (*slot != trimmed) {
        *slot = trimmed;
        m_fontSubDirty = true;
    }
    RefreshFontSubPriorityAndPreviews();
    UpdateFontSubSaveStatusLine();
}

void MainWindow::OnCommonStyleEnableChanged(IInspectable const&, RoutedEventArgs const&) {
    if (m_syncingUi) return;
    const bool checked = ChkCommonStyleEnable().IsChecked().Value();
    if (m_fontSubDraft.commonStyleEnabled != checked || m_fontSubDraft.enabled != (m_fontSubDraft.rulesEnabled || m_fontSubDraft.winUi.enabled || checked)) {
        m_fontSubDraft.commonStyleEnabled = checked;
        m_fontSubDraft.enabled = m_fontSubDraft.HasAnyCategoryEnabled();
        m_fontSubDirty = true;
        UpdateFontSubTabChrome();
        RefreshFontSubPriorityAndPreviews();
        UpdateFontSubSaveStatusLine();
    }
}

void MainWindow::CommitActiveChipEditorValue(const ActiveFontChipEditor& ed, const std::wstring& rawText) {
    m_activeFontEditor = {};
    m_activeInlineEditorBox = nullptr;
    m_activeInlineSyncCopyPaste = nullptr;
    if (!ed.active) return;

    const std::wstring trimmed = TrimFontName(rawText);

    if (ed.ownerTier == FontSubOwnerTier::WinUiComponent || ed.ownerTier == FontSubOwnerTier::CommonStyle) {
        FontSlotFallbackPolicy& slotFb = (ed.ownerTier == FontSubOwnerTier::WinUiComponent)
            ? m_fontSubDraft.winUi.FallbackAt(ed.winUiComp)
            : m_fontSubDraft.CommonFallbackAt(ed.commonIdx);
        const std::wstring prev = slotFb.GetRegionFallbackFont(ed.region);
        if (prev != trimmed) {
            if (trimmed.empty()) {
                slotFb.ClearRegionFallbackFont(ed.region);
            } else {
                slotFb.SetRegionFallbackFont(ed.region, trimmed);
            }
            m_fontSubDirty = true;
        }
        RefreshFontSubPriorityAndPreviews();
        UpdateFontSubSaveStatusLine();
        return;
    }

    if (ed.ruleIdx >= m_fontSubDraft.rules.size()) return;
    auto& rule = m_fontSubDraft.rules[ed.ruleIdx];

    if (ed.isRegionFallback) {
        const std::wstring prev = rule.GetRegionFallbackFont(ed.region);
        if (prev != trimmed) {
            if (trimmed.empty()) {
                rule.ClearRegionFallbackFont(ed.region);
            } else {
                rule.SetRegionFallbackFont(ed.region, trimmed);
            }
            m_fontSubDirty = true;
        }
    } else if (ed.isTarget) {
        if (rule.target != trimmed) {
            rule.target = trimmed;
            m_fontSubDirty = true;
        }
    } else if (ed.isAdd) {
        if (!trimmed.empty()) {
            bool dup = false;
            for (const auto& s : rule.sources) {
                if (_wcsicmp(s.c_str(), trimmed.c_str()) == 0) {
                    dup = true;
                    break;
                }
            }
            if (!dup) {
                rule.sources.push_back(trimmed);
                m_fontSubDirty = true;
            }
        }
    } else {
        if (ed.srcIdx < rule.sources.size()) {
            if (trimmed.empty()) {
                rule.sources.erase(rule.sources.begin() + static_cast<ptrdiff_t>(ed.srcIdx));
                m_fontSubDirty = true;
            } else if (rule.sources[ed.srcIdx] != trimmed) {
                // Remove any duplicate at another index if user renamed onto an existing entry
                bool dupOther = false;
                for (size_t i = 0; i < rule.sources.size(); ++i) {
                    if (i != ed.srcIdx && _wcsicmp(rule.sources[i].c_str(), trimmed.c_str()) == 0) {
                        dupOther = true;
                        break;
                    }
                }
                if (dupOther) {
                    rule.sources.erase(rule.sources.begin() + static_cast<ptrdiff_t>(ed.srcIdx));
                } else {
                    rule.sources[ed.srcIdx] = trimmed;
                }
                m_fontSubDirty = true;
            }
        }
    }
    RefreshFontSubPriorityAndPreviews();
    UpdateFontSubSaveStatusLine();
}

void MainWindow::ScheduleRebuildFontSubRuleList() {
    if (m_fontSubRebuildQueued) return;
    m_fontSubRebuildQueued = true;
    auto disp = m_dispatcher;
    if (disp) {
        disp.TryEnqueue([this]() {
            m_fontSubRebuildQueued = false;
            RebuildFontSubRuleList();
        });
    } else {
        m_fontSubRebuildQueued = false;
        RebuildFontSubRuleList();
    }
}

UIElement MainWindow::BuildFontChipControl(
    const std::wstring& fontName,
    const std::wstring& displayLabel,
    size_t ruleIdx,
    bool isTarget,
    size_t srcIdx,
    bool cycleBlocked)
{
    const bool dark = Backend().uiDarkMode;
    const bool installed = IsFontInstalledOnSystem(fontName);
    const ToneBrushes chipTone = GetToneBrushes((installed && !cycleBlocked) ? L"Emerald" : L"Red", dark);
    SolidColorBrush chipBg     = chipTone.bg;
    SolidColorBrush chipBorder = chipTone.border;
    SolidColorBrush chipFg     = chipTone.title;

    Grid chipGrid;
    chipGrid.CornerRadius({ 6, 6, 6, 6 });
    chipGrid.BorderThickness({ 1, 1, 1, 1 });
    chipGrid.Background(chipBg);
    chipGrid.BorderBrush(chipBorder);
    chipGrid.MinHeight(30);
    chipGrid.VerticalAlignment(VerticalAlignment::Center);

    TextBlock lbl;
    lbl.Text(W2H(cycleBlocked ? (L"\u26A0 " + displayLabel) : displayLabel));
    lbl.FontSize(12.5);
    lbl.Foreground(chipFg);
    lbl.FontWeight(winrt::Windows::UI::Text::FontWeights::Medium());
    lbl.VerticalAlignment(VerticalAlignment::Center);

    Button mainBtn;
    mainBtn.Content(lbl);
    mainBtn.Padding({ 10, 5, 24, 5 });
    mainBtn.MinWidth(0);
    mainBtn.MinHeight(28);
    mainBtn.Background(SolidColorBrush(winrt::Microsoft::UI::Colors::Transparent()));
    mainBtn.BorderThickness({ 0, 0, 0, 0 });
    mainBtn.CornerRadius({ 5, 5, 5, 5 });
    mainBtn.IsTabStop(true);
    ToolTipService::SetToolTip(mainBtn, box_value(W2H(i18n::Tr("gui.fontsub.chip.edit_tip"))));

    // Clicking chip OR pressing Enter while focused switches into inline edit mode!
    mainBtn.Click([this, ruleIdx, isTarget, srcIdx](IInspectable const&, RoutedEventArgs const&) {
        CancelOrFlushActiveInlineEditor(/*commitIfNewSource=*/false);
        ActiveFontChipEditor ed{};
        ed.active   = true;
        ed.ruleIdx  = ruleIdx;
        ed.isTarget = isTarget;
        ed.isAdd    = false;
        ed.srcIdx   = srcIdx;
        m_activeFontEditor = ed;
        ScheduleRebuildFontSubRuleList();
    });

    // Pressing Delete while chip is focused removes this font!
    mainBtn.KeyDown([this, ruleIdx, isTarget, srcIdx](IInspectable const&, KeyRoutedEventArgs const& args) {
        if (args.Key() == VirtualKey::Delete) {
            args.Handled(true);
            if (ruleIdx < m_fontSubDraft.rules.size()) {
                auto& r = m_fontSubDraft.rules[ruleIdx];
                if (isTarget) {
                    if (!r.target.empty()) {
                        r.target.clear();
                        m_fontSubDirty = true;
                    }
                } else if (srcIdx < r.sources.size()) {
                    r.sources.erase(r.sources.begin() + static_cast<ptrdiff_t>(srcIdx));
                    m_fontSubDirty = true;
                }
                CancelOrFlushActiveInlineEditor(/*commitIfNewSource=*/false);
                m_suppressFontAutoOpenUntilTick = GetTickCount64() + 300;
                ParkFontSubFocusNeutrally();
                RefreshFontSubPriorityAndPreviews();
                UpdateFontSubSaveStatusLine();
                ScheduleRebuildFontSubRuleList();
            }
        }
    });

    // Small '×' button tucked cleanly in the top-right corner of the chip
    Button removeBtn;
    removeBtn.Content(box_value(L"×"));
    removeBtn.HorizontalAlignment(HorizontalAlignment::Right);
    removeBtn.VerticalAlignment(VerticalAlignment::Top);
    removeBtn.Width(18);
    removeBtn.Height(18);
    removeBtn.MinWidth(18);
    removeBtn.MinHeight(18);
    removeBtn.Padding({ 0, 0, 0, 0 });
    removeBtn.Margin({ 0, 1, 1, 0 });
    removeBtn.FontSize(10.5);
    removeBtn.Foreground(chipFg);
    removeBtn.Background(SolidColorBrush(winrt::Microsoft::UI::Colors::Transparent()));
    removeBtn.BorderThickness({ 0, 0, 0, 0 });
    removeBtn.CornerRadius({ 4, 4, 4, 4 });
    removeBtn.IsTabStop(false);
    ToolTipService::SetToolTip(removeBtn, box_value(W2H(i18n::Tr("gui.fontsub.chip.remove_tip"))));

    removeBtn.Click([this, ruleIdx, isTarget, srcIdx](IInspectable const&, RoutedEventArgs const&) {
        if (ruleIdx < m_fontSubDraft.rules.size()) {
            auto& r = m_fontSubDraft.rules[ruleIdx];
            if (isTarget) {
                if (!r.target.empty()) {
                    r.target.clear();
                    m_fontSubDirty = true;
                }
            } else if (srcIdx < r.sources.size()) {
                r.sources.erase(r.sources.begin() + static_cast<ptrdiff_t>(srcIdx));
                m_fontSubDirty = true;
            }
            CancelOrFlushActiveInlineEditor(/*commitIfNewSource=*/false);
            m_suppressFontAutoOpenUntilTick = GetTickCount64() + 300;
            ParkFontSubFocusNeutrally();
            RefreshFontSubPriorityAndPreviews();
            UpdateFontSubSaveStatusLine();
            ScheduleRebuildFontSubRuleList();
        }
    });

    chipGrid.Children().Append(mainBtn);
    chipGrid.Children().Append(removeBtn);
    return chipGrid;
}

UIElement MainWindow::BuildRegionFallbackChipControl(
    const std::wstring& fontName,
    size_t ruleIdx,
    FontUnicodeRegion region,
    bool cycleBlocked)
{
    const bool dark = Backend().uiDarkMode;
    const bool installed = IsFontInstalledOnSystem(fontName);
    const bool covers    = installed && DoesInstalledFontCoverRegion(fontName, region);
    const wchar_t* toneName = (!installed || cycleBlocked) ? L"Red" : (covers ? L"Emerald" : L"Amber");
    const ToneBrushes chipTone = GetToneBrushes(toneName, dark);

    Grid chipGrid;
    chipGrid.CornerRadius({ 6, 6, 6, 6 });
    chipGrid.BorderThickness({ 1, 1, 1, 1 });
    chipGrid.Background(chipTone.bg);
    chipGrid.BorderBrush(chipTone.border);
    chipGrid.MinHeight(28);
    chipGrid.VerticalAlignment(VerticalAlignment::Center);

    TextBlock lbl;
    lbl.Text(W2H(cycleBlocked ? (L"\u26A0 " + fontName) : fontName));
    lbl.FontSize(12);
    lbl.Foreground(chipTone.title);
    lbl.FontWeight(winrt::Windows::UI::Text::FontWeights::Medium());
    lbl.VerticalAlignment(VerticalAlignment::Center);

    Button mainBtn;
    mainBtn.Content(lbl);
    mainBtn.Padding({ 9, 4, 22, 4 });
    mainBtn.MinWidth(0);
    mainBtn.MinHeight(26);
    mainBtn.Background(SolidColorBrush(winrt::Microsoft::UI::Colors::Transparent()));
    mainBtn.BorderThickness({ 0, 0, 0, 0 });
    mainBtn.CornerRadius({ 5, 5, 5, 5 });
    mainBtn.IsTabStop(true);
    ToolTipService::SetToolTip(mainBtn, box_value(W2H(i18n::Tr("gui.fontsub.chip.edit_tip"))));

    mainBtn.Click([this, ruleIdx, region](IInspectable const&, RoutedEventArgs const&) {
        CancelOrFlushActiveInlineEditor(/*commitIfNewSource=*/false);
        ActiveFontChipEditor ed{};
        ed.active           = true;
        ed.ruleIdx          = ruleIdx;
        ed.isRegionFallback = true;
        ed.region           = region;
        ed.isAdd            = false;
        m_activeFontEditor  = ed;
        ScheduleRebuildFontSubRuleList();
    });

    mainBtn.KeyDown([this, ruleIdx, region](IInspectable const&, KeyRoutedEventArgs const& args) {
        if (args.Key() == VirtualKey::Delete) {
            args.Handled(true);
            if (ruleIdx < m_fontSubDraft.rules.size()) {
                if (ruleIdx < m_ruleExtraAddedRegions.size()) {
                    m_ruleExtraAddedRegions[ruleIdx] |= FontRegionBit(region);
                }
                m_fontSubDraft.rules[ruleIdx].ClearRegionFallbackFont(region);
                m_fontSubDirty = true;
                CancelOrFlushActiveInlineEditor(/*commitIfNewSource=*/false);
                m_suppressFontAutoOpenUntilTick = GetTickCount64() + 300;
                ParkFontSubFocusNeutrally();
                RefreshFontSubPriorityAndPreviews();
                UpdateFontSubSaveStatusLine();
                ScheduleRebuildFontSubRuleList();
            }
        }
    });

    Button removeBtn;
    removeBtn.Content(box_value(L"×"));
    removeBtn.HorizontalAlignment(HorizontalAlignment::Right);
    removeBtn.VerticalAlignment(VerticalAlignment::Top);
    removeBtn.Width(17);
    removeBtn.Height(17);
    removeBtn.MinWidth(17);
    removeBtn.MinHeight(17);
    removeBtn.Padding({ 0, 0, 0, 0 });
    removeBtn.Margin({ 0, 1, 1, 0 });
    removeBtn.FontSize(10);
    removeBtn.Foreground(chipTone.title);
    removeBtn.Background(SolidColorBrush(winrt::Microsoft::UI::Colors::Transparent()));
    removeBtn.BorderThickness({ 0, 0, 0, 0 });
    removeBtn.CornerRadius({ 4, 4, 4, 4 });
    removeBtn.IsTabStop(false);
    ToolTipService::SetToolTip(removeBtn, box_value(W2H(i18n::Tr("gui.fontsub.chip.remove_tip"))));

    removeBtn.Click([this, ruleIdx, region](IInspectable const&, RoutedEventArgs const&) {
        if (ruleIdx < m_fontSubDraft.rules.size()) {
            if (ruleIdx < m_ruleExtraAddedRegions.size()) {
                m_ruleExtraAddedRegions[ruleIdx] |= FontRegionBit(region);
            }
            m_fontSubDraft.rules[ruleIdx].ClearRegionFallbackFont(region);
            m_fontSubDirty = true;
            CancelOrFlushActiveInlineEditor(/*commitIfNewSource=*/false);
            m_suppressFontAutoOpenUntilTick = GetTickCount64() + 300;
            ParkFontSubFocusNeutrally();
            RefreshFontSubPriorityAndPreviews();
            UpdateFontSubSaveStatusLine();
            ScheduleRebuildFontSubRuleList();
        }
    });

    chipGrid.Children().Append(mainBtn);
    chipGrid.Children().Append(removeBtn);
    return chipGrid;
}

UIElement MainWindow::BuildInlineFontEditorControl(
    const ActiveFontChipEditor& ed,
    const std::wstring& initialText)
{
    const bool isReplacementTarget = (ed.isTarget || ed.isRegionFallback);

    winrt::SaeotWinUI::WrapPanel editorWrap;
    editorWrap.HorizontalSpacing(6);
    editorWrap.VerticalSpacing(6);
    editorWrap.VerticalAlignment(VerticalAlignment::Center);

    AutoSuggestBox box;
    box.MinWidth(isReplacementTarget ? 136 : 168);
    box.MaxWidth(isReplacementTarget ? 220 : 260);
    box.TextMemberPath(L"Name");
    box.MaxSuggestionListHeight(300);
    box.Loaded([box](IInspectable const&, RoutedEventArgs const&) {
        ConstrainElementPopupsToRootBounds(box);
    });
    if (auto tmpl = RootGrid().Resources().TryLookup(box_value(L"FontSuggestionItemTemplate")).try_as<DataTemplate>()) {
        box.ItemTemplate(tmpl);
    }
    box.PlaceholderText(W2H(i18n::Tr(ed.isRegionFallback
        ? "gui.fontsub.rule.region_fallback_placeholder"
        : "gui.fontsub.input_placeholder")));
    box.Text(W2H(initialText));
    box.VerticalAlignment(VerticalAlignment::Center);

    Button copyBtn{ nullptr };
    Button pasteBtn{ nullptr };
    if (isReplacementTarget) {
        copyBtn = Button();
        FontIcon copyIc;
        copyIc.Glyph(L"\xE8C8");
        copyIc.FontSize(13);
        copyBtn.Content(copyIc);
        copyBtn.Width(32);
        copyBtn.Height(32);
        copyBtn.MinWidth(32);
        copyBtn.MinHeight(32);
        copyBtn.Padding({ 0, 0, 0, 0 });
        copyBtn.VerticalAlignment(VerticalAlignment::Center);
        copyBtn.IsTabStop(false);
        copyBtn.AllowFocusOnInteraction(false);

        pasteBtn = Button();
        FontIcon pasteIc;
        pasteIc.Glyph(L"\xE77F");
        pasteIc.FontSize(13);
        pasteBtn.Content(pasteIc);
        pasteBtn.Width(32);
        pasteBtn.Height(32);
        pasteBtn.MinWidth(32);
        pasteBtn.MinHeight(32);
        pasteBtn.Padding({ 0, 0, 0, 0 });
        pasteBtn.VerticalAlignment(VerticalAlignment::Center);
        pasteBtn.IsTabStop(false);
        pasteBtn.AllowFocusOnInteraction(false);
    }

    Button cancelBtn;
    SetButtonLabel(cancelBtn, i18n::Tr("gui.fontsub.btn.cancel_edit"));
    ToolTipService::SetToolTip(cancelBtn, box_value(W2H(i18n::Tr("gui.fontsub.btn.cancel_edit_tip"))));
    cancelBtn.Padding({ 9, 4, 9, 4 });
    cancelBtn.MinWidth(0);
    cancelBtn.MinHeight(32);
    cancelBtn.FontSize(12);
    cancelBtn.VerticalAlignment(VerticalAlignment::Center);
    cancelBtn.IsTabStop(false);
    cancelBtn.AllowFocusOnInteraction(false);

    Button noneBtn{ nullptr };
    if (isReplacementTarget) {
        noneBtn = Button();
        SetButtonLabel(noneBtn, i18n::Tr("gui.fontsub.btn.no_replacement"));
        ToolTipService::SetToolTip(noneBtn, box_value(W2H(i18n::Tr("gui.fontsub.btn.no_replacement_tip"))));
        noneBtn.Padding({ 9, 4, 9, 4 });
        noneBtn.MinWidth(0);
        noneBtn.MinHeight(32);
        noneBtn.FontSize(12);
        noneBtn.VerticalAlignment(VerticalAlignment::Center);
        noneBtn.IsTabStop(false);
        noneBtn.AllowFocusOnInteraction(false);
    }

    winrt::SaeotWinUI::WrapPanel actionsPanel;
    actionsPanel.HorizontalSpacing(4);
    actionsPanel.VerticalSpacing(4);
    actionsPanel.VerticalAlignment(VerticalAlignment::Center);
    if (copyBtn)  actionsPanel.Children().Append(copyBtn);
    if (pasteBtn) actionsPanel.Children().Append(pasteBtn);
    actionsPanel.Children().Append(cancelBtn);
    if (noneBtn) {
        actionsPanel.Children().Append(noneBtn);
    }

    editorWrap.Children().Append(box);
    editorWrap.Children().Append(actionsPanel);

    m_activeInlineEditorBox = box;

    struct InlineState {
        bool committed = false;
        bool lostFocusTimerRunning = false;
        bool actionBtnPressed = false;
        ULONGLONG actionBtnPressedTick = 0;
    };
    auto st = std::make_shared<InlineState>();
    const std::wstring originalTrimmed = TrimFontName(initialText);

    auto syncInlineCopyPaste = [this, box, copyBtn, pasteBtn, originalTrimmed, st]() {
        if (st->committed) return;
        if (copyBtn) {
            const std::wstring cur = TrimFontName(box.Text().c_str());
            copyBtn.IsEnabled(!cur.empty() || !originalTrimmed.empty());
            if (m_fontCopyFlashedBtn.get() != copyBtn) {
                ToolTipService::SetToolTip(copyBtn, box_value(W2H(i18n::Tr("gui.fontsub.btn.copy_font_tip"))));
            }
        }
        if (pasteBtn) {
            ApplyFontPasteButtonState(pasteBtn, m_internalCopiedFontName);
        }
    };
    if (isReplacementTarget) {
        m_activeInlineSyncCopyPaste = syncInlineCopyPaste;
        syncInlineCopyPaste();
    } else {
        m_activeInlineSyncCopyPaste = nullptr;
    }

    // Populate ALL available (or region-covering) fonts initially so clicking an already-filled
    // chip immediately lists every candidate font, then scroll right to the currently entered font!
    if (ed.isRegionFallback) {
        PopulateAutoSuggestItemsForRegion(box, ed.region, L"", false);
    } else {
        PopulateAutoSuggestItems(box, L"", false);
    }

    // Re-open suggestion list when user explicitly clicks back into the inline input box
    box.AddHandler(
        UIElement::PointerPressedEvent(),
        box_value(PointerEventHandler([this, box, ed, originalTrimmed, st](IInspectable const&, PointerRoutedEventArgs const&) {
            if (st->committed || box.IsSuggestionListOpen()) return;
            auto disp = m_dispatcher;
            if (!disp) return;
            disp.TryEnqueue([this, box, ed, originalTrimmed, st]() {
                try {
                    if (st->committed || m_activeInlineEditorBox != box) return;
                    if (GetTickCount64() < m_suppressFontAutoOpenUntilTick) return;
                    if (box && !box.IsSuggestionListOpen() && IsElementOrDescendantFocused(box)) {
                        const std::wstring cur = TrimFontName(box.Text().c_str());
                        const std::wstring q = (cur == originalTrimmed) ? std::wstring{} : cur;
                        if (ed.isRegionFallback) {
                            PopulateAutoSuggestItemsForRegion(box, ed.region, q, false);
                        } else {
                            PopulateAutoSuggestItems(box, q, false);
                        }
                        if (auto src = box.ItemsSource().try_as<winrt::Windows::Foundation::Collections::IVector<IInspectable>>()) {
                            if (src.Size() > 0) {
                                box.IsSuggestionListOpen(true);
                                ScrollAutoSuggestListToFont(box, !cur.empty() ? cur : originalTrimmed);
                            }
                        }
                    }
                } catch (...) {}
            });
        })),
        true);

    box.TextChanged([this, ed, st, syncInlineCopyPaste](AutoSuggestBox const& sender, AutoSuggestBoxTextChangedEventArgs const& args) {
        if (st->committed) return;
        if (args.Reason() == AutoSuggestionBoxTextChangeReason::UserInput) {
            ++m_fontSuggestScrollSeq;
            if (ed.isRegionFallback) {
                PopulateAutoSuggestItemsForRegion(sender, ed.region, sender.Text().c_str(), false);
            } else {
                PopulateAutoSuggestItems(sender, sender.Text().c_str(), false);
            }
            if (auto src = sender.ItemsSource().try_as<winrt::Windows::Foundation::Collections::IVector<IInspectable>>()) {
                if (src.Size() > 0 && IsElementOrDescendantFocused(sender)) {
                    sender.IsSuggestionListOpen(true);
                }
            }
        }
        syncInlineCopyPaste();
    });

    // SuggestionChosen only updates the inline text preview during arrow-key browsing;
    // final confirmation occurs strictly in QuerySubmitted (mouse click or Enter).
    box.SuggestionChosen([this, box, st, syncInlineCopyPaste](AutoSuggestBox const&, AutoSuggestBoxSuggestionChosenEventArgs const& args) {
        if (st->committed || m_syncingUi) return;
        const std::wstring chosen = ExtractSuggestionFontName(args.SelectedItem());
        if (!chosen.empty()) {
            const bool prevSync = m_syncingUi;
            m_syncingUi = true;
            box.Text(W2H(chosen));
            m_syncingUi = prevSync;
        }
        syncInlineCopyPaste();
    });

    auto triggerOwnerRefresh = [this, ownerTier = ed.ownerTier]() {
        if (ownerTier == FontSubOwnerTier::CustomRule) {
            ScheduleRebuildFontSubRuleList();
        } else {
            ScheduleRefreshFontSubPriorityAndPreviews();
        }
    };

    auto doCancelInline = [this, box, st, triggerOwnerRefresh](bool parkFocus) {
        if (st->committed) return;
        st->committed = true;
        st->actionBtnPressed = false;
        try { box.IsSuggestionListOpen(false); } catch (...) {}
        m_activeFontEditor = {};
        m_activeInlineEditorBox = nullptr;
        m_activeInlineSyncCopyPaste = nullptr;
        if (parkFocus) {
            m_suppressFontAutoOpenUntilTick = GetTickCount64() + 300;
            ParkFontSubFocusNeutrally();
        }
        triggerOwnerRefresh();
    };

    auto doClearInline = [this, box, ed, st, triggerOwnerRefresh]() {
        if (st->committed) return;
        st->committed = true;
        st->actionBtnPressed = false;
        try { box.IsSuggestionListOpen(false); } catch (...) {}
        m_suppressFontAutoOpenUntilTick = GetTickCount64() + 300;
        ParkFontSubFocusNeutrally();
        CommitActiveChipEditorValue(ed, L"");
        triggerOwnerRefresh();
    };

    auto doPasteInline = [this, box, ed, st, triggerOwnerRefresh]() {
        if (st->committed || m_internalCopiedFontName.empty()) return;
        const std::wstring pasted = m_internalCopiedFontName;
        st->committed = true;
        st->actionBtnPressed = false;
        try { box.IsSuggestionListOpen(false); } catch (...) {}
        m_suppressFontAutoOpenUntilTick = GetTickCount64() + 300;
        ParkFontSubFocusNeutrally();
        CommitActiveChipEditorValue(ed, pasted);
        triggerOwnerRefresh();
    };

    box.QuerySubmitted([this, box, ed, st, triggerOwnerRefresh](AutoSuggestBox const&, AutoSuggestBoxQuerySubmittedEventArgs const& args) {
        if (st->committed) return;
        st->committed = true;
        st->actionBtnPressed = false;
        const std::wstring txt = args.ChosenSuggestion()
            ? ExtractSuggestionFontName(args.ChosenSuggestion())
            : std::wstring(args.QueryText().c_str());
        try { box.IsSuggestionListOpen(false); } catch (...) {}
        m_suppressFontAutoOpenUntilTick = GetTickCount64() + 300;
        ParkFontSubFocusNeutrally();
        CommitActiveChipEditorValue(ed, txt);
        triggerOwnerRefresh();
    });

    // Intercept Escape in PreviewKeyDown BEFORE AutoSuggestBox clears box.Text internally
    box.PreviewKeyDown([this, box, ed, originalTrimmed, doCancelInline](IInspectable const&, KeyRoutedEventArgs const& args) {
        if (args.Key() == VirtualKey::Escape) {
            args.Handled(true);
            doCancelInline(/*parkFocus=*/true);
        } else if (args.Key() == VirtualKey::Down && !box.IsSuggestionListOpen()) {
            const std::wstring cur = TrimFontName(box.Text().c_str());
            const std::wstring q   = (cur == originalTrimmed) ? std::wstring{} : cur;
            if (ed.isRegionFallback) {
                PopulateAutoSuggestItemsForRegion(box, ed.region, q, false);
            } else {
                PopulateAutoSuggestItems(box, q, false);
            }
            if (auto src = box.ItemsSource().try_as<winrt::Windows::Foundation::Collections::IVector<IInspectable>>()) {
                if (src.Size() > 0) {
                    box.IsSuggestionListOpen(true);
                    ScrollAutoSuggestListToFont(box, !cur.empty() ? cur : originalTrimmed);
                }
            }
        }
    });

    auto markBtnPress = [st](Button const& btn) {
        btn.AddHandler(
            UIElement::PointerPressedEvent(),
            box_value(PointerEventHandler([st](IInspectable const&, PointerRoutedEventArgs const&) {
                st->actionBtnPressed = true;
                st->actionBtnPressedTick = GetTickCount64();
            })),
            true);
        btn.PointerCaptureLost([st](IInspectable const&, PointerRoutedEventArgs const&) {
            st->actionBtnPressed = false;
        });
    };
    if (copyBtn) {
        markBtnPress(copyBtn);
        copyBtn.Click([this, box, copyBtn, originalTrimmed, st](IInspectable const&, RoutedEventArgs const&) {
            st->actionBtnPressed = false;
            const std::wstring cur = TrimFontName(box.Text().c_str());
            const std::wstring toCopy = !cur.empty() ? cur : originalTrimmed;
            if (!toCopy.empty()) {
                CopyFontNameInternally(toCopy, copyBtn);
            }
        });
    }
    if (pasteBtn) {
        markBtnPress(pasteBtn);
        pasteBtn.Click([doPasteInline](IInspectable const&, RoutedEventArgs const&) {
            doPasteInline();
        });
    }
    markBtnPress(cancelBtn);
    cancelBtn.Click([doCancelInline](IInspectable const&, RoutedEventArgs const&) {
        doCancelInline(/*parkFocus=*/true);
    });
    if (noneBtn) {
        markBtnPress(noneBtn);
        noneBtn.Click([doClearInline](IInspectable const&, RoutedEventArgs const&) {
            doClearInline();
        });
    }

    // Abandoning an inline edit preserves the original value on all target/fallback/existing items
    // (only committing a brand-new non-empty source font added via '+').
    box.LostFocus([this, box, ed, st, triggerOwnerRefresh, doCancelInline](IInspectable const&, RoutedEventArgs const&) {
        if (st->committed || st->lostFocusTimerRunning) return;
        st->lostFocusTimerRunning = true;
        DispatcherTimer t;
        t.Interval(std::chrono::milliseconds(115));
        t.Tick([this, t, box, ed, st, triggerOwnerRefresh, doCancelInline](auto&&, auto&&) {
            if (st->committed || m_activeInlineEditorBox != box) {
                t.Stop();
                st->lostFocusTimerRunning = false;
                return;
            }
            if (IsElementOrDescendantFocused(box)) {
                t.Stop();
                st->lostFocusTimerRunning = false;
                return;
            }
            if (st->actionBtnPressed && (GetTickCount64() - st->actionBtnPressedTick) < 350) {
                return;
            }
            if (box.IsSuggestionListOpen()) {
                return;
            }
            t.Stop();
            st->lostFocusTimerRunning = false;
            if (!ed.isTarget && !ed.isRegionFallback && ed.isAdd) {
                const std::wstring trimmed = TrimFontName(box.Text().c_str());
                if (!trimmed.empty()) {
                    st->committed = true;
                    CommitActiveChipEditorValue(ed, trimmed);
                    triggerOwnerRefresh();
                    return;
                }
            }
            doCancelInline(/*parkFocus=*/false);
        });
        t.Start();
    });

    // Wait for Loaded so ListView item realization & AutoSuggestBox::ApplyTemplate() finish
    // before focusing the inner TextBox and opening the suggestion list popup anchored to initialText!
    box.Loaded([this, box, originalTrimmed, st](IInspectable const&, RoutedEventArgs const&) {
        auto disp = m_dispatcher;
        if (!disp) return;
        disp.TryEnqueue(DispatcherQueuePriority::Low, [this, box, originalTrimmed, st]() {
            try {
                if (st->committed || m_activeInlineEditorBox != box) return;
                box.Focus(FocusState::Programmatic);
                if (auto src = box.ItemsSource().try_as<winrt::Windows::Foundation::Collections::IVector<IInspectable>>()) {
                    if (src.Size() > 0) {
                        box.IsSuggestionListOpen(true);
                        ScrollAutoSuggestListToFont(box, originalTrimmed);
                    }
                }
            } catch (...) {}
        });
    });
    return editorWrap;
}

void MainWindow::RebuildFontSubRuleList() {
    if (!ListFontSubRules() || !FontSubEmptyBorder()) return;

    if (!m_activeFontEditor.active || m_activeFontEditor.ownerTier == FontSubOwnerTier::CustomRule) {
        m_activeInlineEditorBox = nullptr;
    }
    ListFontSubRules().Items().Clear();

    const bool hasRules = !m_fontSubDraft.rules.empty();
    FontSubEmptyBorder().Visibility(hasRules ? Visibility::Collapsed : Visibility::Visible);
    ListFontSubRules().Visibility  (hasRules ? Visibility::Visible   : Visibility::Collapsed);
    if (!hasRules) {
        UpdateFontSubSaveStatusLine();
        return;
    }

    const bool dark = Backend().uiDarkMode;
    const bool stacked = (m_lastCompactTier < 2);
    const SolidColorBrush rowBg       = dark ? MakeBrush(31, 33, 38)    : MakeBrush(241, 245, 249);
    const SolidColorBrush rowBorder   = dark ? MakeBrush(58, 62, 71)    : MakeBrush(226, 232, 240);
    const SolidColorBrush prevBg      = dark ? MakeBrush(38, 40, 46)    : MakeBrush(251, 251, 253);
    const SolidColorBrush mutedBrush  = dark ? MakeBrush(148, 163, 184) : MakeBrush(100, 116, 139);
    const SolidColorBrush normalBrush = dark ? MakeBrush(241, 245, 249) : MakeBrush(24, 24, 27);
    const ToneBrushes greenTb         = GetToneBrushes(L"Emerald", dark);
    const ToneBrushes redTb           = GetToneBrushes(L"Red", dark);
    const ToneBrushes amberTb         = GetToneBrushes(L"Amber", dark);
    const std::wstring sampleText     = i18n::Tr("gui.fontsub.preview_sample");
    const std::wstring missingText    = i18n::Tr("gui.fontsub.source_missing");
    const FontSubCycleReport cycleReport = AnalyzeFontSubstitutionCycles(m_fontSubDraft);

    auto makePlusBtn = [&](size_t ruleIdx, bool isTarget) -> Button {
        Button b;
        b.Content(box_value(L"+"));
        b.Width(30);
        b.Height(30);
        b.MinWidth(30);
        b.MinHeight(30);
        b.Padding({ 0, 0, 0, 0 });
        b.FontSize(14);
        b.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        b.CornerRadius({ 6, 6, 6, 6 });
        b.VerticalAlignment(VerticalAlignment::Center);
        ToolTipService::SetToolTip(b, box_value(W2H(i18n::Tr("gui.fontsub.chip.add_tip"))));
        b.Click([this, ruleIdx, isTarget](IInspectable const&, RoutedEventArgs const&) {
            CancelOrFlushActiveInlineEditor(/*commitIfNewSource=*/false);
            ActiveFontChipEditor ed{};
            ed.active   = true;
            ed.ruleIdx  = ruleIdx;
            ed.isTarget = isTarget;
            ed.isAdd    = true;
            m_activeFontEditor = ed;
            ScheduleRebuildFontSubRuleList();
        });
        return b;
    };

    auto makeRegionPlusBtn = [&](size_t ruleIdx, FontUnicodeRegion region) -> Button {
        Button b;
        b.Content(box_value(L"+"));
        b.Width(28);
        b.Height(28);
        b.MinWidth(28);
        b.MinHeight(28);
        b.Padding({ 0, 0, 0, 0 });
        b.FontSize(13.5);
        b.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        b.CornerRadius({ 6, 6, 6, 6 });
        b.VerticalAlignment(VerticalAlignment::Center);
        ToolTipService::SetToolTip(b, box_value(W2H(i18n::Tr("gui.fontsub.rule.region_fallback_add_tip"))));
        b.Click([this, ruleIdx, region](IInspectable const&, RoutedEventArgs const&) {
            CancelOrFlushActiveInlineEditor(/*commitIfNewSource=*/false);
            ActiveFontChipEditor ed{};
            ed.active           = true;
            ed.ruleIdx          = ruleIdx;
            ed.isRegionFallback = true;
            ed.region           = region;
            ed.isAdd            = true;
            m_activeFontEditor  = ed;
            ScheduleRebuildFontSubRuleList();
        });
        return b;
    };

    for (size_t rIdx = 0; rIdx < m_fontSubDraft.rules.size(); ++rIdx) {
        const auto& rule = m_fontSubDraft.rules[rIdx];
        const bool multiSrc = (rule.sources.size() > 1);

        // --- Source Fonts column ---
        StackPanel srcCol;
        srcCol.Spacing(8);

        StackPanel srcHdrRow;
        srcHdrRow.Orientation(Orientation::Horizontal);
        srcHdrRow.Spacing(5);
        srcHdrRow.VerticalAlignment(VerticalAlignment::Center);

        TextBlock srcHdr;
        srcHdr.Text(W2H(i18n::Tr("gui.fontsub.row.sources")));
        srcHdr.FontSize(12);
        srcHdr.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        srcHdr.Foreground(mutedBrush);
        srcHdr.VerticalAlignment(VerticalAlignment::Center);
        srcHdrRow.Children().Append(srcHdr);
        srcCol.Children().Append(srcHdrRow);

        winrt::SaeotWinUI::WrapPanel srcChips;
        srcChips.HorizontalSpacing(6);
        srcChips.VerticalSpacing(6);

        for (size_t sIdx = 0; sIdx < rule.sources.size(); ++sIdx) {
            const bool editingThis = m_activeFontEditor.active &&
                                     !m_activeFontEditor.isTarget &&
                                     !m_activeFontEditor.isRegionFallback &&
                                     !m_activeFontEditor.isAdd &&
                                     m_activeFontEditor.ruleIdx == rIdx &&
                                     m_activeFontEditor.srcIdx == sIdx;
            if (editingThis) {
                srcChips.Children().Append(BuildInlineFontEditorControl(m_activeFontEditor, rule.sources[sIdx]));
            } else {
                const bool srcCycleBlocked = cycleReport.IsRuleSourceBlocked(rIdx, rule.sources[sIdx]);
                std::wstring label = multiSrc
                    ? (L"[" + std::to_wstring(sIdx) + L"] " + rule.sources[sIdx])
                    : rule.sources[sIdx];
                srcChips.Children().Append(BuildFontChipControl(rule.sources[sIdx], label, rIdx, false, sIdx, srcCycleBlocked));
            }
        }

        const bool addingSrcHere = m_activeFontEditor.active &&
                                   !m_activeFontEditor.isTarget &&
                                   !m_activeFontEditor.isRegionFallback &&
                                   m_activeFontEditor.isAdd &&
                                   m_activeFontEditor.ruleIdx == rIdx;
        if (addingSrcHere) {
            srcChips.Children().Append(BuildInlineFontEditorControl(m_activeFontEditor, L""));
        } else {
            srcChips.Children().Append(makePlusBtn(rIdx, false));
        }
        srcCol.Children().Append(srcChips);

        // Source vertical preview block
        Border srcPrevBorder;
        srcPrevBorder.CornerRadius({ 6, 6, 6, 6 });
        srcPrevBorder.Padding({ 10, 8, 10, 8 });
        srcPrevBorder.BorderThickness({ 1, 1, 1, 1 });
        srcPrevBorder.Background(prevBg);
        srcPrevBorder.BorderBrush(rowBorder);

        StackPanel srcPrevList;
        srcPrevList.Spacing(6);
        if (rule.sources.empty()) {
            TextBlock hint;
            hint.Text(W2H(i18n::Tr("gui.fontsub.row.sources_empty")));
            hint.FontSize(12);
            hint.Foreground(mutedBrush);
            hint.TextWrapping(TextWrapping::Wrap);
            srcPrevList.Children().Append(hint);
        } else {
            for (size_t sIdx = 0; sIdx < rule.sources.size(); ++sIdx) {
                const auto& srcName = rule.sources[sIdx];
                const bool inst = IsFontInstalledOnSystem(srcName);
                const bool srcCycleBlocked = cycleReport.IsRuleSourceBlocked(rIdx, srcName);

                Grid lineGrid;
                lineGrid.ColumnSpacing(8);
                ColumnDefinition c0; c0.Width(GridLength{ 1.0, GridUnitType::Auto });
                ColumnDefinition c1; c1.Width(GridLength{ 1.0, GridUnitType::Star });
                lineGrid.ColumnDefinitions().Append(c0);
                lineGrid.ColumnDefinitions().Append(c1);

                if (multiSrc) {
                    TextBlock idxTb;
                    idxTb.Text(W2H(L"[" + std::to_wstring(sIdx) + L"]"));
                    idxTb.FontFamily(FontFamily(L"Consolas"));
                    idxTb.FontSize(12);
                    idxTb.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
                    idxTb.Foreground((inst && !srcCycleBlocked) ? greenTb.title : redTb.title);
                    idxTb.VerticalAlignment(VerticalAlignment::Center);
                    Grid::SetColumn(idxTb, 0);
                    lineGrid.Children().Append(idxTb);
                }

                StackPanel prevCol;
                prevCol.Spacing(3);
                prevCol.VerticalAlignment(VerticalAlignment::Center);

                TextBlock prevTb;
                prevTb.TextWrapping(TextWrapping::Wrap);
                prevTb.VerticalAlignment(VerticalAlignment::Center);
                if (inst) {
                    const std::wstring canonical = ResolveCanonicalInstalledFontName(srcName);
                    prevTb.FontFamily(FontFamily(W2H(canonical)));
                    prevTb.FontSize(13.5);
                    prevTb.Foreground(normalBrush);
                    prevTb.Text(W2H(sampleText));
                } else {
                    prevTb.FontFamily(FontFamily::XamlAutoFontFamily());
                    prevTb.FontSize(12);
                    prevTb.FontStyle(winrt::Windows::UI::Text::FontStyle::Italic);
                    prevTb.Foreground(redTb.title);
                    prevTb.Text(W2H(missingText));
                }
                prevCol.Children().Append(prevTb);

                if (srcCycleBlocked) {
                    TextBlock cycSrcTb;
                    cycSrcTb.Text(W2H(L"\u26A0 " + i18n::Tr("gui.fontsub.cycle.source_blocked_hint")));
                    cycSrcTb.FontSize(11.5);
                    cycSrcTb.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
                    cycSrcTb.Foreground(redTb.title);
                    cycSrcTb.TextWrapping(TextWrapping::Wrap);
                    prevCol.Children().Append(cycSrcTb);
                }
                Grid::SetColumn(prevCol, 1);
                lineGrid.Children().Append(prevCol);

                Border lineCard;
                lineCard.CornerRadius({ 5, 5, 5, 5 });
                lineCard.Padding({ 8, 5, 8, 5 });
                lineCard.BorderThickness({ 1, 1, 1, 1 });
                lineCard.Background((inst && !srcCycleBlocked) ? greenTb.bg : redTb.bg);
                lineCard.BorderBrush((inst && !srcCycleBlocked) ? greenTb.border : redTb.border);
                lineCard.Child(lineGrid);
                srcPrevList.Children().Append(lineCard);
            }
        }
        srcPrevBorder.Child(srcPrevList);
        srcCol.Children().Append(srcPrevBorder);

        // --- Target Font column (max 1 font, no array index) ---
        StackPanel tgtCol;
        tgtCol.Spacing(8);

        TextBlock tgtHdr;
        tgtHdr.Text(W2H(i18n::Tr("gui.fontsub.row.target")));
        tgtHdr.FontSize(12);
        tgtHdr.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        tgtHdr.Foreground(mutedBrush);
        tgtCol.Children().Append(tgtHdr);

        winrt::SaeotWinUI::WrapPanel tgtChips;
        tgtChips.HorizontalSpacing(6);
        tgtChips.VerticalSpacing(6);

        const bool ruleTargetCycleBlocked = cycleReport.IsRuleTargetBlocked(rIdx);
        const auto ruleCycleIssues = cycleReport.IssuesForRule(rIdx);
        const bool editingTgtHere = m_activeFontEditor.active &&
                                    m_activeFontEditor.isTarget &&
                                    !m_activeFontEditor.isRegionFallback &&
                                    m_activeFontEditor.ruleIdx == rIdx;
        auto applyRuleTargetPaste = [this, rIdx](const std::wstring& pasted) {
            if (rIdx < m_fontSubDraft.rules.size() && m_fontSubDraft.rules[rIdx].target != pasted) {
                m_fontSubDraft.rules[rIdx].target = pasted;
                m_fontSubDirty = true;
                RefreshFontSubPriorityAndPreviews();
                UpdateFontSubSaveStatusLine();
                ScheduleRebuildFontSubRuleList();
            }
        };

        if (editingTgtHere) {
            tgtChips.Children().Append(BuildInlineFontEditorControl(m_activeFontEditor, rule.target));
        } else if (!rule.target.empty()) {
            tgtChips.Children().Append(BuildFontChipControl(rule.target, rule.target, rIdx, true, 0, ruleTargetCycleBlocked));
            tgtChips.Children().Append(MakeFontCopyIconButton(rule.target, 30.0));
            tgtChips.Children().Append(MakeFontPasteIconButton(30.0, applyRuleTargetPaste));
        } else {
            tgtChips.Children().Append(makePlusBtn(rIdx, true));
            tgtChips.Children().Append(MakeFontPasteIconButton(30.0, applyRuleTargetPaste));
            TextBlock addHint;
            addHint.Text(W2H(i18n::Tr("gui.fontsub.row.target_empty")));
            addHint.FontSize(12);
            addHint.Foreground(mutedBrush);
            addHint.VerticalAlignment(VerticalAlignment::Center);
            addHint.TextWrapping(TextWrapping::Wrap);
            tgtChips.Children().Append(addHint);
        }
        tgtCol.Children().Append(tgtChips);

        // Target preview block
        Border tgtPrevBorder;
        tgtPrevBorder.CornerRadius({ 6, 6, 6, 6 });
        tgtPrevBorder.Padding({ 10, 8, 10, 8 });
        tgtPrevBorder.BorderThickness({ 1, 1, 1, 1 });
        tgtPrevBorder.Background(prevBg);
        tgtPrevBorder.BorderBrush(rowBorder);

        TextBlock tgtPrevTb;
        tgtPrevTb.TextWrapping(TextWrapping::Wrap);
        if (rule.target.empty()) {
            tgtPrevTb.FontFamily(FontFamily::XamlAutoFontFamily());
            tgtPrevTb.FontSize(12);
            tgtPrevTb.Foreground(mutedBrush);
            tgtPrevTb.Text(W2H(i18n::Tr("gui.fontsub.target_empty_hint")));
        } else if (ruleTargetCycleBlocked) {
            tgtPrevBorder.Background(redTb.bg);
            tgtPrevBorder.BorderBrush(redTb.border);
            tgtPrevTb.FontFamily(FontFamily::XamlAutoFontFamily());
            tgtPrevTb.FontSize(12);
            tgtPrevTb.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
            tgtPrevTb.Foreground(redTb.title);
            tgtPrevTb.Text(W2H(L"\u26A0 " + i18n::Tr("gui.fontsub.cycle.target_blocked_hint")));
        } else if (!IsFontInstalledOnSystem(rule.target)) {
            tgtPrevBorder.Background(redTb.bg);
            tgtPrevBorder.BorderBrush(redTb.border);
            tgtPrevTb.FontFamily(FontFamily::XamlAutoFontFamily());
            tgtPrevTb.FontSize(12);
            tgtPrevTb.FontStyle(winrt::Windows::UI::Text::FontStyle::Italic);
            tgtPrevTb.Foreground(redTb.title);
            tgtPrevTb.Text(W2H(i18n::Tr("gui.fontsub.target_missing_hint")));
        } else {
            tgtPrevBorder.Background(greenTb.bg);
            tgtPrevBorder.BorderBrush(greenTb.border);
            const std::wstring canonical = ResolveCanonicalInstalledFontName(rule.target);
            tgtPrevTb.FontFamily(FontFamily(W2H(canonical)));
            tgtPrevTb.FontSize(13.5);
            tgtPrevTb.Foreground(normalBrush);
            tgtPrevTb.Text(W2H(sampleText));
        }
        tgtPrevBorder.Child(tgtPrevTb);
        tgtCol.Children().Append(tgtPrevBorder);

        // Rule-level circular reference / chained substitution warnings directly beneath target preview
        for (const auto& iss : ruleCycleIssues) {
            if (iss.isRegionFallback) continue;
            const std::wstring msg = FormatCycleIssueText(iss);
            if (msg.empty()) continue;
            const ToneBrushes& wTone = iss.blocksAtRuntime ? redTb : amberTb;
            Border warnBox;
            warnBox.CornerRadius({ 6, 6, 6, 6 });
            warnBox.Padding({ 10, 7, 10, 7 });
            warnBox.BorderThickness({ 1, 1, 1, 1 });
            warnBox.Background(wTone.bg);
            warnBox.BorderBrush(wTone.border);
            TextBlock warnTb;
            warnTb.Text(W2H(std::wstring(iss.blocksAtRuntime ? L"\u26A0 " : L"\u24D8 ") + msg));
            warnTb.FontSize(11.5);
            warnTb.Foreground(wTone.title);
            warnTb.TextWrapping(TextWrapping::Wrap);
            warnBox.Child(warnTb);
            tgtCol.Children().Append(warnBox);
        }

        // GDI Standard 'gasp' table warning for unhooked/excluded/sandboxed GDI windows
        if (!rule.target.empty() && !ruleTargetCycleBlocked && IsFontInstalledOnSystem(rule.target)) {
            const std::wstring gaspWarn = FormatFontGaspWarningText(ResolveCanonicalInstalledFontName(rule.target));
            if (!gaspWarn.empty()) {
                Border gaspBox;
                gaspBox.CornerRadius({ 6, 6, 6, 6 });
                gaspBox.Padding({ 10, 7, 10, 7 });
                gaspBox.BorderThickness({ 1, 1, 1, 1 });
                gaspBox.Background(amberTb.bg);
                gaspBox.BorderBrush(amberTb.border);
                TextBlock gaspTb;
                gaspTb.Text(W2H(L"\u26A0 " + gaspWarn));
                gaspTb.FontSize(11.5);
                gaspTb.Foreground(amberTb.title);
                gaspTb.TextWrapping(TextWrapping::Wrap);
                gaspBox.Child(gaspTb);
                tgtCol.Children().Append(gaspBox);
            }
        }

        // Per-rule Option 1: Render regions absent from source fonts (and unassigned missing regions) using system default font
        CheckBox chkFallbackSys;
        chkFallbackSys.IsChecked(rule.fallbackToSystemDefault);
        chkFallbackSys.MinWidth(0);
        chkFallbackSys.VerticalContentAlignment(VerticalAlignment::Center);
        chkFallbackSys.Padding({ 8, 4, 0, 4 });
        TextBlock chkFbLabel;
        chkFbLabel.Text(W2H(i18n::Tr("gui.fontsub.rule.fallback_sys_default")));
        chkFbLabel.FontSize(12.5);
        chkFbLabel.Foreground(normalBrush);
        chkFbLabel.TextWrapping(TextWrapping::Wrap);
        chkFbLabel.VerticalAlignment(VerticalAlignment::Center);
        chkFallbackSys.Content(chkFbLabel);
        ToolTipService::SetToolTip(chkFallbackSys, box_value(W2H(i18n::Tr("gui.fontsub.rule.fallback_sys_default_tip"))));
        auto onFallbackToggle = [this, rIdx](bool checked) {
            if (rIdx < m_fontSubDraft.rules.size() && m_fontSubDraft.rules[rIdx].fallbackToSystemDefault != checked) {
                m_fontSubDraft.rules[rIdx].fallbackToSystemDefault = checked;
                m_fontSubDirty = true;
                UpdateFontSubSaveStatusLine();
                ScheduleRebuildFontSubRuleList();
            }
        };
        chkFallbackSys.Checked([onFallbackToggle](IInspectable const&, RoutedEventArgs const&) { onFallbackToggle(true); });
        chkFallbackSys.Unchecked([onFallbackToggle](IInspectable const&, RoutedEventArgs const&) { onFallbackToggle(false); });
        tgtCol.Children().Append(chkFallbackSys);

        // Per-rule Option 2 & 2-1: Major character region support directly below the target font!
        // - When `fallbackToSystemDefault` is UNCHECKED: global major character region support —
        //   all major regions supported by the source font group are listed by default, and any
        //   remaining global major regions can be added via `+ 문자 영역 지원 추가`.
        // - When `fallbackToSystemDefault` is CHECKED: source regions missing in target are listed
        //   by default, and `+ 문자 영역 지원 추가` also allows adding any major region (e.g. to
        //   assign a differing region font on a self-same rule like NanumMyeongjo -> NanumMyeongjo!).
        if (m_ruleExtraAddedRegions.size() != m_fontSubDraft.rules.size()) {
            m_ruleExtraAddedRegions.resize(m_fontSubDraft.rules.size(), 0u);
        }
        const bool targetInstalled = !rule.target.empty() && IsFontInstalledOnSystem(rule.target);
        if (!rule.sources.empty() && targetInstalled) {
            const bool globalMode = !rule.fallbackToSystemDefault;
            const FontUnicodeRegionMask sourceUnionMask = ComputeRuleSourceUnionRegions(rule);
            const FontUnicodeRegionMask missingMask     = ComputeRuleMissingRegions(rule);
            const FontUnicodeRegionMask targetMask      = GetInstalledFontUnicodeRegions(ResolveCanonicalInstalledFontName(rule.target));
            const FontUnicodeRegionMask baseMask        = globalMode ? sourceUnionMask : missingMask;
            const FontUnicodeRegionMask extraMask       = m_ruleExtraAddedRegions[rIdx];

            FontUnicodeRegionMask displayedMask = 0u;
            std::vector<FontUnicodeRegion> displayedRegions;
            std::vector<FontUnicodeRegion> addableRegions;
            for (size_t ri = 0; ri < kFontUnicodeRegionCount; ++ri) {
                const auto reg = static_cast<FontUnicodeRegion>(ri);
                const FontUnicodeRegionMask bit = FontRegionBit(reg);
                if ((baseMask & bit) != 0u || (extraMask & bit) != 0u || !rule.GetRegionFallbackFont(reg).empty()) {
                    displayedMask |= bit;
                    displayedRegions.push_back(reg);
                } else {
                    addableRegions.push_back(reg);
                }
            }

            auto makeAddGlobalRegionButton = [&]() -> Button {
                Button addRegBtn;
                addRegBtn.Content(box_value(W2H(i18n::Tr("gui.fontsub.rule.add_region_btn"))));
                addRegBtn.FontSize(12);
                addRegBtn.Padding({ 10, 5, 10, 5 });
                addRegBtn.CornerRadius({ 6, 6, 6, 6 });
                addRegBtn.HorizontalAlignment(HorizontalAlignment::Left);
                ToolTipService::SetToolTip(addRegBtn, box_value(W2H(i18n::Tr("gui.fontsub.rule.add_region_tip"))));

                MenuFlyout flyout;
                for (const FontUnicodeRegion addReg : addableRegions) {
                    const std::wstring addName   = i18n::Tr(GetFontUnicodeRegionI18nKey(addReg));
                    const std::wstring addSample = GetFontUnicodeRegionSample(addReg);
                    MenuFlyoutItem item;
                    item.Text(W2H(addSample.empty() ? addName : (addName + L"  (" + addSample + L")")));
                    item.Click([this, rIdx, addReg](IInspectable const&, RoutedEventArgs const&) {
                        if (rIdx >= m_fontSubDraft.rules.size()) return;
                        if (m_ruleExtraAddedRegions.size() != m_fontSubDraft.rules.size()) {
                            m_ruleExtraAddedRegions.resize(m_fontSubDraft.rules.size(), 0u);
                        }
                        m_ruleExtraAddedRegions[rIdx] |= FontRegionBit(addReg);
                        CancelOrFlushActiveInlineEditor(/*commitIfNewSource=*/false);
                        ActiveFontChipEditor ed{};
                        ed.active           = true;
                        ed.ownerTier        = FontSubOwnerTier::CustomRule;
                        ed.ruleIdx          = rIdx;
                        ed.isRegionFallback = true;
                        ed.region           = addReg;
                        ed.isAdd            = true;
                        m_activeFontEditor  = ed;
                        ScheduleRebuildFontSubRuleList();
                    });
                    flyout.Items().Append(item);
                }
                addRegBtn.Flyout(flyout);
                return addRegBtn;
            };

            if (!globalMode && displayedRegions.empty()) {
                StackPanel okAndAddStack;
                okAndAddStack.Spacing(6);

                Border okStrip;
                okStrip.CornerRadius({ 6, 6, 6, 6 });
                okStrip.Padding({ 10, 6, 10, 6 });
                okStrip.BorderThickness({ 1, 1, 1, 1 });
                okStrip.Background(greenTb.bg);
                okStrip.BorderBrush(greenTb.border);
                TextBlock okTb;
                okTb.Text(W2H(i18n::Tr("gui.fontsub.rule.missing_regions_none")));
                okTb.FontSize(11.5);
                okTb.Foreground(greenTb.title);
                okTb.TextWrapping(TextWrapping::Wrap);
                okStrip.Child(okTb);
                okAndAddStack.Children().Append(okStrip);

                if (!addableRegions.empty()) {
                    okAndAddStack.Children().Append(makeAddGlobalRegionButton());
                }
                tgtCol.Children().Append(okAndAddStack);
            } else {
                Border missBox;
                missBox.CornerRadius({ 6, 6, 6, 6 });
                missBox.Padding({ 10, 8, 10, 8 });
                missBox.BorderThickness({ 1, 1, 1, 1 });
                missBox.Background(prevBg);
                missBox.BorderBrush(globalMode ? rowBorder : amberTb.border);

                StackPanel missStack;
                missStack.Spacing(8);

                StackPanel missHdrStack;
                missHdrStack.Spacing(2);

                TextBlock missHdr;
                if (globalMode) {
                    missHdr.Text(W2H(i18n::TrFmt("gui.fontsub.rule.global_regions_hdr", displayedRegions.size())));
                    missHdr.Foreground(normalBrush);
                } else {
                    missHdr.Text(W2H(i18n::TrFmt("gui.fontsub.rule.missing_regions_hdr", displayedRegions.size())));
                    missHdr.Foreground(amberTb.title);
                }
                missHdr.FontSize(12);
                missHdr.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
                missHdr.TextWrapping(TextWrapping::Wrap);
                missHdrStack.Children().Append(missHdr);

                TextBlock missDesc;
                missDesc.Text(W2H(i18n::Tr(globalMode ? "gui.fontsub.rule.global_regions_desc"
                                                      : "gui.fontsub.rule.missing_regions_desc")));
                missDesc.FontSize(11);
                missDesc.Foreground(mutedBrush);
                missDesc.TextWrapping(TextWrapping::Wrap);
                missHdrStack.Children().Append(missDesc);
                missStack.Children().Append(missHdrStack);

                for (const FontUnicodeRegion reg : displayedRegions) {
                    const FontUnicodeRegionMask regBit = FontRegionBit(reg);
                    const bool isExtraAddedRow = ((baseMask & regBit) == 0u);
                    const bool targetCoversReg = ((targetMask & regBit) != 0u);
                    const std::wstring regName   = i18n::Tr(GetFontUnicodeRegionI18nKey(reg));
                    const std::wstring regSample = GetFontUnicodeRegionSample(reg);
                    const std::wstring curFb     = rule.GetRegionFallbackFont(reg);
                    const bool editingRegHere = m_activeFontEditor.active &&
                                                m_activeFontEditor.ownerTier == FontSubOwnerTier::CustomRule &&
                                                m_activeFontEditor.isRegionFallback &&
                                                m_activeFontEditor.ruleIdx == rIdx &&
                                                m_activeFontEditor.region == reg;

                    Border regCard;
                    regCard.CornerRadius({ 5, 5, 5, 5 });
                    regCard.Padding({ 9, 6, 9, 6 });
                    regCard.BorderThickness({ 1, 1, 1, 1 });
                    regCard.Background(rowBg);
                    regCard.BorderBrush(rowBorder);

                    StackPanel regRowStack;
                    regRowStack.Spacing(5);

                    // Header line: Region display name + representative sample glyph badge (+ remove button on extra-added global rows)
                    winrt::SaeotWinUI::WrapPanel regTitleWrap;
                    regTitleWrap.HorizontalSpacing(6);
                    regTitleWrap.VerticalSpacing(3);

                    TextBlock regNameTb;
                    regNameTb.Text(W2H(regName));
                    regNameTb.FontSize(12);
                    regNameTb.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
                    regNameTb.Foreground(normalBrush);
                    regNameTb.TextWrapping(TextWrapping::Wrap);
                    regNameTb.VerticalAlignment(VerticalAlignment::Center);
                    regTitleWrap.Children().Append(regNameTb);

                    if (!regSample.empty()) {
                        Border sampBadge;
                        sampBadge.CornerRadius({ 4, 4, 4, 4 });
                        sampBadge.Padding({ 6, 1, 6, 1 });
                        sampBadge.Background(prevBg);
                        sampBadge.BorderThickness({ 1, 1, 1, 1 });
                        sampBadge.BorderBrush(rowBorder);
                        TextBlock sampTb;
                        sampTb.Text(W2H(regSample));
                        sampTb.FontSize(11.5);
                        sampTb.Foreground(mutedBrush);
                        sampTb.TextWrapping(TextWrapping::Wrap);
                        sampBadge.Child(sampTb);
                        regTitleWrap.Children().Append(sampBadge);
                    }

                    if (isExtraAddedRow) {
                        Grid regHdrGrid;
                        ColumnDefinition rc0; rc0.Width(GridLength{ 1.0, GridUnitType::Star });
                        ColumnDefinition rc1; rc1.Width(GridLength{ 1.0, GridUnitType::Auto });
                        regHdrGrid.ColumnDefinitions().Append(rc0);
                        regHdrGrid.ColumnDefinitions().Append(rc1);
                        regHdrGrid.ColumnSpacing(6);
                        Grid::SetColumn(regTitleWrap, 0);
                        regHdrGrid.Children().Append(regTitleWrap);

                        Button remRegBtn;
                        remRegBtn.Content(box_value(L"×"));
                        remRegBtn.Width(22);
                        remRegBtn.Height(22);
                        remRegBtn.MinWidth(22);
                        remRegBtn.MinHeight(22);
                        remRegBtn.Padding({ 0, 0, 0, 0 });
                        remRegBtn.FontSize(11);
                        remRegBtn.CornerRadius({ 4, 4, 4, 4 });
                        remRegBtn.Foreground(mutedBrush);
                        remRegBtn.Background(SolidColorBrush(winrt::Microsoft::UI::Colors::Transparent()));
                        remRegBtn.BorderThickness({ 0, 0, 0, 0 });
                        remRegBtn.VerticalAlignment(VerticalAlignment::Top);
                        ToolTipService::SetToolTip(remRegBtn, box_value(W2H(i18n::Tr("gui.fontsub.rule.remove_region_tip"))));
                        remRegBtn.Click([this, rIdx, reg](IInspectable const&, RoutedEventArgs const&) {
                            if (rIdx >= m_fontSubDraft.rules.size()) return;
                            if (rIdx < m_ruleExtraAddedRegions.size()) {
                                m_ruleExtraAddedRegions[rIdx] &= ~FontRegionBit(reg);
                            }
                            if (!m_fontSubDraft.rules[rIdx].GetRegionFallbackFont(reg).empty()) {
                                m_fontSubDraft.rules[rIdx].ClearRegionFallbackFont(reg);
                                m_fontSubDirty = true;
                                RefreshFontSubPriorityAndPreviews();
                                UpdateFontSubSaveStatusLine();
                            }
                            CancelOrFlushActiveInlineEditor(/*commitIfNewSource=*/false);
                            m_suppressFontAutoOpenUntilTick = GetTickCount64() + 300;
                            ParkFontSubFocusNeutrally();
                            ScheduleRebuildFontSubRuleList();
                        });
                        Grid::SetColumn(remRegBtn, 1);
                        regHdrGrid.Children().Append(remRegBtn);
                        regRowStack.Children().Append(regHdrGrid);
                    } else {
                        regRowStack.Children().Append(regTitleWrap);
                    }

                    // Paired companion font picker line (same chip + '+' / inline AutoSuggestBox UX,
                    // strictly filtered to installed fonts covering `reg`!)
                    winrt::SaeotWinUI::WrapPanel regPickerWrap;
                    regPickerWrap.HorizontalSpacing(6);
                    regPickerWrap.VerticalSpacing(4);

                    auto applyRuleRegionPaste = [this, rIdx, reg](const std::wstring& pasted) {
                        if (rIdx < m_fontSubDraft.rules.size() &&
                            m_fontSubDraft.rules[rIdx].GetRegionFallbackFont(reg) != pasted) {
                            m_fontSubDraft.rules[rIdx].SetRegionFallbackFont(reg, pasted);
                            m_fontSubDirty = true;
                            RefreshFontSubPriorityAndPreviews();
                            UpdateFontSubSaveStatusLine();
                            ScheduleRebuildFontSubRuleList();
                        }
                    };

                    if (editingRegHere) {
                        regPickerWrap.Children().Append(BuildInlineFontEditorControl(m_activeFontEditor, curFb));
                    } else if (!curFb.empty()) {
                        const bool regCycleBlocked = cycleReport.IsRegionFallbackBlocked(rIdx, reg);
                        regPickerWrap.Children().Append(BuildRegionFallbackChipControl(curFb, rIdx, reg, regCycleBlocked));
                        regPickerWrap.Children().Append(MakeFontCopyIconButton(curFb, 28.0));
                        regPickerWrap.Children().Append(MakeFontPasteIconButton(28.0, applyRuleRegionPaste));
                        const bool fbInstalled = IsFontInstalledOnSystem(curFb);
                        const bool fbCovers    = fbInstalled && DoesInstalledFontCoverRegion(curFb, reg);
                        TextBlock fbStatusTb;
                        fbStatusTb.VerticalAlignment(VerticalAlignment::Center);
                        fbStatusTb.TextWrapping(TextWrapping::Wrap);
                        if (regCycleBlocked) {
                            fbStatusTb.FontSize(11);
                            fbStatusTb.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
                            fbStatusTb.Foreground(redTb.title);
                            const auto regIssues = cycleReport.IssuesForRegionFallback(rIdx, reg);
                            fbStatusTb.Text(W2H(L"\u26A0 " + (regIssues.empty()
                                ? i18n::Tr("gui.fontsub.cycle.target_blocked_hint")
                                : FormatCycleIssueText(regIssues.front()))));
                        } else if (fbCovers && !regSample.empty()) {
                            const std::wstring canonFb = ResolveCanonicalInstalledFontName(curFb);
                            fbStatusTb.FontFamily(FontFamily(W2H(canonFb)));
                            fbStatusTb.FontSize(13);
                            fbStatusTb.Foreground(normalBrush);
                            fbStatusTb.Text(W2H(regSample));
                        } else if (!fbInstalled) {
                            fbStatusTb.FontSize(11);
                            fbStatusTb.FontStyle(winrt::Windows::UI::Text::FontStyle::Italic);
                            fbStatusTb.Foreground(redTb.title);
                            fbStatusTb.Text(W2H(i18n::Tr("gui.fontsub.preview_missing")));
                        } else {
                            fbStatusTb.FontSize(11);
                            fbStatusTb.Foreground(amberTb.title);
                            fbStatusTb.Text(W2H(i18n::Tr("gui.fontsub.rule.region_not_covered_warn")));
                        }
                        regPickerWrap.Children().Append(fbStatusTb);
                    } else {
                        regPickerWrap.Children().Append(makeRegionPlusBtn(rIdx, reg));
                        regPickerWrap.Children().Append(MakeFontPasteIconButton(28.0, applyRuleRegionPaste));
                        const auto avail = EnumerateInstalledSystemFontsForRegion(reg, false);
                        TextBlock emptyHint;
                        emptyHint.FontSize(11.5);
                        emptyHint.VerticalAlignment(VerticalAlignment::Center);
                        emptyHint.TextWrapping(TextWrapping::Wrap);
                        if (targetCoversReg) {
                            emptyHint.Foreground(mutedBrush);
                            emptyHint.Text(W2H(i18n::Tr("gui.fontsub.rule.region_fallback_keep_target_hint")));
                        } else if (avail.empty()) {
                            emptyHint.Foreground(redTb.title);
                            emptyHint.Text(W2H(i18n::Tr("gui.fontsub.rule.region_no_installed_fonts")));
                        } else if (rule.fallbackToSystemDefault) {
                            emptyHint.Foreground(mutedBrush);
                            emptyHint.Text(W2H(i18n::Tr("gui.fontsub.rule.region_fallback_sys_hint")));
                        } else {
                            emptyHint.Foreground(amberTb.title);
                            emptyHint.Text(W2H(i18n::Tr("gui.fontsub.rule.region_fallback_allow_missing")));
                        }
                        regPickerWrap.Children().Append(emptyHint);
                    }

                    regRowStack.Children().Append(regPickerWrap);
                    regCard.Child(regRowStack);
                    missStack.Children().Append(regCard);
                }

                if (!addableRegions.empty()) {
                    missStack.Children().Append(makeAddGlobalRegionButton());
                }

                missBox.Child(missStack);
                tgtCol.Children().Append(missBox);
            }
        }

        // Delete Row button
        Button delRowBtn;
        FontIcon trashIcon;
        trashIcon.Glyph(L"\xE74D");
        trashIcon.FontSize(13);
        delRowBtn.Content(trashIcon);
        delRowBtn.Width(32);
        delRowBtn.Height(32);
        delRowBtn.MinWidth(32);
        delRowBtn.MinHeight(32);
        delRowBtn.Padding({ 0, 0, 0, 0 });
        delRowBtn.CornerRadius({ 6, 6, 6, 6 });
        delRowBtn.VerticalAlignment(VerticalAlignment::Top);
        delRowBtn.HorizontalAlignment(HorizontalAlignment::Right);
        ToolTipService::SetToolTip(delRowBtn, box_value(W2H(i18n::Tr("gui.fontsub.row.delete_tip"))));
        delRowBtn.Click([this, rIdx](IInspectable const&, RoutedEventArgs const&) {
            if (rIdx < m_fontSubDraft.rules.size()) {
                m_fontSubDraft.rules.erase(m_fontSubDraft.rules.begin() + static_cast<ptrdiff_t>(rIdx));
                if (rIdx < m_ruleExtraAddedRegions.size()) {
                    m_ruleExtraAddedRegions.erase(m_ruleExtraAddedRegions.begin() + static_cast<ptrdiff_t>(rIdx));
                }
                CancelOrFlushActiveInlineEditor(/*commitIfNewSource=*/false);
                m_suppressFontAutoOpenUntilTick = GetTickCount64() + 300;
                ParkFontSubFocusNeutrally();
                m_fontSubDirty = true;
                RefreshFontSubPriorityAndPreviews();
                UpdateFontSubSaveStatusLine();
                ScheduleRebuildFontSubRuleList();
            }
        });

        // Assemble responsive row card
        Border rowCard;
        rowCard.CornerRadius({ 8, 8, 8, 8 });
        rowCard.Padding({ 14, 12, 14, 12 });
        rowCard.BorderThickness({ 1, 1, 1, 1 });
        rowCard.Background(rowBg);
        rowCard.BorderBrush(ruleTargetCycleBlocked ? redTb.border : rowBorder);

        if (stacked) {
            StackPanel sp;
            sp.Spacing(10);

            Grid topWrap;
            ColumnDefinition tc0; tc0.Width(GridLength{ 1.0, GridUnitType::Star });
            ColumnDefinition tc1; tc1.Width(GridLength{ 1.0, GridUnitType::Auto });
            topWrap.ColumnDefinitions().Append(tc0);
            topWrap.ColumnDefinitions().Append(tc1);
            topWrap.ColumnSpacing(8);
            Grid::SetColumn(srcCol, 0);
            Grid::SetColumn(delRowBtn, 1);
            topWrap.Children().Append(srcCol);
            topWrap.Children().Append(delRowBtn);
            sp.Children().Append(topWrap);

            TextBlock arrowDown;
            arrowDown.Text(L"↓");
            arrowDown.FontSize(16);
            arrowDown.FontWeight(winrt::Windows::UI::Text::FontWeights::Bold());
            arrowDown.Foreground(mutedBrush);
            arrowDown.HorizontalAlignment(HorizontalAlignment::Center);
            sp.Children().Append(arrowDown);

            sp.Children().Append(tgtCol);
            rowCard.Child(sp);
        } else {
            Grid rowGrid;
            rowGrid.ColumnSpacing(12);
            ColumnDefinition c0; c0.Width(GridLength{ 1.0,  GridUnitType::Star });
            ColumnDefinition c1; c1.Width(GridLength{ 1.0,  GridUnitType::Auto });
            ColumnDefinition c2; c2.Width(GridLength{ 1.25, GridUnitType::Star });
            ColumnDefinition c3; c3.Width(GridLength{ 1.0,  GridUnitType::Auto });
            rowGrid.ColumnDefinitions().Append(c0);
            rowGrid.ColumnDefinitions().Append(c1);
            rowGrid.ColumnDefinitions().Append(c2);
            rowGrid.ColumnDefinitions().Append(c3);

            TextBlock arrowRight;
            arrowRight.Text(L"→");
            arrowRight.FontSize(18);
            arrowRight.FontWeight(winrt::Windows::UI::Text::FontWeights::Bold());
            arrowRight.Foreground(mutedBrush);
            arrowRight.VerticalAlignment(VerticalAlignment::Top);
            arrowRight.Margin({ 2, 26, 2, 0 });

            Grid::SetColumn(srcCol, 0);
            Grid::SetColumn(arrowRight, 1);
            Grid::SetColumn(tgtCol, 2);
            Grid::SetColumn(delRowBtn, 3);
            rowGrid.Children().Append(srcCol);
            rowGrid.Children().Append(arrowRight);
            rowGrid.Children().Append(tgtCol);
            rowGrid.Children().Append(delRowBtn);
            rowCard.Child(rowGrid);
        }

        bool anyValidSrc = false;
        for (const auto& s : rule.sources) {
            if (!s.empty() && !cycleReport.IsRuleSourceBlocked(rIdx, s)) {
                anyValidSrc = true;
                break;
            }
        }
        const bool ruleReplaced = m_fontSubDraft.rulesEnabled && anyValidSrc &&
            !rule.target.empty() && IsFontInstalledOnSystem(rule.target) && !ruleTargetCycleBlocked;

        if (ruleReplaced) {
            srcHdrRow.Children().Append(MakeFontSubAsteriskBadge(
                12.0, 9.0, dark, i18n::Tr("gui.fontsub.replaced_badge_tip")));
        }

        Grid rowWrap;
        rowWrap.Children().Append(rowCard);

        ListFontSubRules().Items().Append(rowWrap);
    }

    UpdateFontSubSaveStatusLine();
}

void MainWindow::OnAddFontSubRuleClick(IInspectable const&, RoutedEventArgs const&) {
    CancelOrFlushActiveInlineEditor(/*commitIfNewSource=*/false);
    CloseAllFontSubSuggestionLists();
    m_fontSubDraft.rules.emplace_back();
    m_ruleExtraAddedRegions.push_back(0u);
    m_fontSubDirty = true;
    RebuildFontSubRuleList();
}

void MainWindow::OnFontSubSaveApplyClick(IInspectable const&, RoutedEventArgs const&) {
    // Discard any abandoned partial edits on target/fallback pickers while flushing new source entries
    CancelOrFlushActiveInlineEditor(/*commitIfNewSource=*/true);
    CloseAllFontSubSuggestionLists();
    RevertUncommittedPersistentFontBoxes();
    m_fontSubDraft.rulesEnabled       = ChkRulesFontEnable().IsChecked().Value();
    m_fontSubDraft.winUi.enabled      = ChkWinUiFontEnable().IsChecked().Value();
    m_fontSubDraft.commonStyleEnabled = ChkCommonStyleEnable().IsChecked().Value();
    m_fontSubDraft.enabled            = m_fontSubDraft.HasAnyCategoryEnabled();

    LegacySystemFontSyncResult syncRes{};
    if (ActionSaveFontSubstitution(m_fontSubDraft, &syncRes)) {
        m_fontSubDirty = false;
        m_fontSubSyncedRev = Backend().fontSubRevision;
        UpdateFontSubRebootBanner();
        RefreshFontSubPriorityAndPreviews();
        RebuildFontSubRuleList();
        UpdateFontSubSaveStatusLine();
        if (syncRes.windowMetricsChanged && !m_fontSubRebootPending && LblFontSubSaveStatus()) {
            const size_t activeCount = CountActiveFontSubReplacements();
            LblFontSubSaveStatus().Text(W2H(i18n::TrFmt("gui.fontsub.footnote.saved_instant", activeCount)));
        }
    }
}

// ============================================================================
// Page 1C: macOS Keyboard Input Support (Special Characters + Subword Nav)
// ============================================================================
static int TriggerKeyToCharsComboIdx(MacInputTriggerKey k) noexcept {
    if (k == MacInputTriggerKey::Auto) {
        k = ResolveEffectiveTriggerKey(k);
    }
    switch (k) {
        case MacInputTriggerKey::CapsLock:  return 0;
        case MacInputTriggerKey::LeftAlt:   return 1;
        case MacInputTriggerKey::RightAlt:  return 2;
        case MacInputTriggerKey::BothAlt:   return 3;
        case MacInputTriggerKey::RightCtrl: return 4;
        default:                            return 0;
    }
}

static MacInputTriggerKey CharsComboIdxToTriggerKey(int idx) noexcept {
    switch (idx) {
        case 0: return MacInputTriggerKey::CapsLock;
        case 1: return MacInputTriggerKey::LeftAlt;
        case 2: return MacInputTriggerKey::RightAlt;
        case 3: return MacInputTriggerKey::BothAlt;
        case 4: return MacInputTriggerKey::RightCtrl;
        default: return MacInputTriggerKey::CapsLock;
    }
}

static int TriggerKeyToSubwordComboIdx(MacInputTriggerKey k) noexcept {
    if (k == MacInputTriggerKey::Auto) {
        k = ResolveEffectiveTriggerKey(k);
    }
    switch (k) {
        case MacInputTriggerKey::CapsLock:  return 0;
        case MacInputTriggerKey::LeftAlt:   return 1;
        case MacInputTriggerKey::RightAlt:  return 2;
        case MacInputTriggerKey::BothAlt:   return 3;
        case MacInputTriggerKey::RightCtrl: return 4;
        case MacInputTriggerKey::CtrlAlt:   return 5;
        default:                            return 0;
    }
}

static MacInputTriggerKey SubwordComboIdxToTriggerKey(int idx) noexcept {
    switch (idx) {
        case 0: return MacInputTriggerKey::CapsLock;
        case 1: return MacInputTriggerKey::LeftAlt;
        case 2: return MacInputTriggerKey::RightAlt;
        case 3: return MacInputTriggerKey::BothAlt;
        case 4: return MacInputTriggerKey::RightCtrl;
        case 5: return MacInputTriggerKey::CtrlAlt;
        default: return MacInputTriggerKey::CapsLock;
    }
}

static constexpr uint32_t kGoogleDocsPngSizeChoices[8] = { 32u, 64u, 128u, 256u, 512u, 1024u, 2048u, 4096u };

static int GoogleDocsPngSizeToComboIdx(uint32_t sizePx) noexcept {
    const uint32_t norm = NormalizeGoogleDocsPngSizePx(sizePx);
    for (int i = 0; i < 8; ++i) {
        if (kGoogleDocsPngSizeChoices[i] == norm) return i;
    }
    return 6; // 2048px default
}

static uint32_t ComboIdxToGoogleDocsPngSize(int idx) noexcept {
    if (idx >= 0 && idx < 8) return kGoogleDocsPngSizeChoices[idx];
    return kDefaultGoogleDocsPngSizePx;
}

void MainWindow::SelectMacInputSubTab(int tabIdx) {
    DismissAllOpenDropdowns();
    m_macInputActiveTab = (tabIdx >= 0 && tabIdx <= 2) ? tabIdx : 0;
    if (PanelMacInputCharsTab())   PanelMacInputCharsTab().Visibility  (m_macInputActiveTab == 0 ? Visibility::Visible : Visibility::Collapsed);
    if (PanelMacInputSubwordTab()) PanelMacInputSubwordTab().Visibility(m_macInputActiveTab == 1 ? Visibility::Visible : Visibility::Collapsed);
    if (PanelMacInputCompatTab())  PanelMacInputCompatTab().Visibility (m_macInputActiveTab == 2 ? Visibility::Visible : Visibility::Collapsed);
    if (MacInputBottomBar())       MacInputBottomBar().Visibility      (m_macInputActiveTab != 2 ? Visibility::Visible : Visibility::Collapsed);
    if (LblMacInputKeyLegend())    LblMacInputKeyLegend().Visibility   (m_macInputActiveTab == 0 ? Visibility::Visible : Visibility::Collapsed);
    UpdateMacInputTabChrome();
    if (m_macInputActiveTab == 2) {
        UpdateMacCompatSummaryAndBadge();
        RebuildMacCompatUserLists();
        EnsureMacCompatBuiltInListBuilt(false);
        ApplyMacCompatSearchFilter();
    }
    ScheduleScrollDepthShadowUpdate();
}

void MainWindow::UpdateMacInputTabChrome() {
    const bool dark = Backend().uiDarkMode;
    const auto& pal = GetCurrentThemePalette(dark);
    const ToneBrushes emeraldTb = GetToneBrushes(L"Emerald", dark);
    const ToneBrushes blueTb    = GetToneBrushes(L"Blue", dark);
    const ToneBrushes amberTb   = GetToneBrushes(L"Amber", dark);
    const ToneBrushes slateTb   = GetToneBrushes(L"Slate", dark);
    const SolidColorBrush pageBg        = MakeBrushRgb(pal.surface.cardBg);
    const SolidColorBrush pageBorder    = MakeBrushRgb(pal.surface.cardBorder);
    const SolidColorBrush stripBg       = MakeBrushRgb(pal.surface.tabStripBg);
    const SolidColorBrush hoverBg       = MakeBrushRgb(pal.surface.tabHoverBg);
    const SolidColorBrush activeFg      = dark ? MakeBrush(248, 250, 252)  : MakeBrush(15, 23, 42);
    const SolidColorBrush hoverFg       = dark ? MakeBrush(226, 232, 240)  : MakeBrush(51, 65, 85);
    const SolidColorBrush mutedFg       = MakeBrushRgb(pal.surface.mutedText);
    const SolidColorBrush sepBrush      = MakeBrushRgb(pal.surface.cardBorder);
    const SolidColorBrush transparentBr = SolidColorBrush(winrt::Microsoft::UI::Colors::Transparent());

    if (BadgeMacGoogleDocsExp() && LblMacGoogleDocsExpBadge()) {
        BadgeMacGoogleDocsExp().Background(amberTb.bg);
        BadgeMacGoogleDocsExp().BorderBrush(amberTb.border);
        LblMacGoogleDocsExpBadge().Foreground(amberTb.title);
        if (DotMacGoogleDocsExp()) DotMacGoogleDocsExp().Fill(amberTb.dot);
    }
    if (MacInputSafetyBanner() && LblMacInputSafetyTitle()) {
        MacInputSafetyBanner().Background(blueTb.bg);
        MacInputSafetyBanner().BorderBrush(blueTb.border);
        LblMacInputSafetyTitle().Foreground(blueTb.title);
        if (LblMacInputSafetyDesc()) LblMacInputSafetyDesc().Foreground(blueTb.title);
        if (IconMacInputSafety())    IconMacInputSafety().Foreground(blueTb.title);
    }
    if (BadgeMacCharsCapsAdvantage() && LblMacCharsCapsAdvantage()) {
        BadgeMacCharsCapsAdvantage().Background(emeraldTb.bg);
        BadgeMacCharsCapsAdvantage().BorderBrush(emeraldTb.border);
        LblMacCharsCapsAdvantage().Foreground(emeraldTb.title);
    }
    if (BadgeMacSubwordCapsAdvantage() && LblMacSubwordCapsAdvantage()) {
        BadgeMacSubwordCapsAdvantage().Background(emeraldTb.bg);
        BadgeMacSubwordCapsAdvantage().BorderBrush(emeraldTb.border);
        LblMacSubwordCapsAdvantage().Foreground(emeraldTb.title);
    }

    if (MacInputTabStripBg()) {
        MacInputTabStripBg().Background(stripBg);
        MacInputTabStripBg().BorderBrush(pageBorder);
    }
    if (MacInputTabStripHairline()) {
        MacInputTabStripHairline().Background(pageBorder);
    }
    if (MacInputConnectedPageFrame()) {
        MacInputConnectedPageFrame().Background(pageBg);
        MacInputConnectedPageFrame().BorderBrush(pageBorder);
    }

    auto styleTab = [&](Border const& tab, FontIcon const& icon, TextBlock const& lbl,
                        int idx, const ToneBrushes& tone) {
        if (!tab) return;
        const bool active  = (m_macInputActiveTab == idx);
        const bool hovered = (!active && m_macInputHoveredTab == idx);
        if (active) {
            tab.Background(pageBg);
            tab.BorderBrush(pageBorder);
            tab.CornerRadius({ 9, 9, 0, 0 });
            tab.Margin({ 0, 0, 0, 0 });
            Canvas::SetZIndex(tab, 3);
            if (icon) icon.Foreground(tone.title);
            if (lbl) {
                lbl.Foreground(activeFg);
                lbl.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
            }
        } else {
            tab.Background(hovered ? hoverBg : transparentBr);
            tab.BorderBrush(transparentBr);
            tab.CornerRadius({ 8, 8, 0, 0 });
            tab.Margin({ 2, 3, 2, 1 });
            Canvas::SetZIndex(tab, 0);
            if (icon) icon.Foreground(hovered ? hoverFg : mutedFg);
            if (lbl) {
                lbl.Foreground(hovered ? hoverFg : mutedFg);
                lbl.FontWeight(winrt::Windows::UI::Text::FontWeights::Normal());
            }
        }
    };

    styleTab(TabMacInputChars(),   FontIcon{ nullptr }, LblMacInputTabChars(),   0, emeraldTb);
    styleTab(TabMacInputSubword(), FontIcon{ nullptr }, LblMacInputTabSubword(), 1, blueTb);
    styleTab(TabMacInputCompat(),  IconTabMacCompat(),  LblMacInputTabCompat(),  2, amberTb);

    auto styleSep = [&](Border const& sep, int leftIdx, int rightIdx) {
        if (!sep) return;
        sep.Background(sepBrush);
        const bool hide = (m_macInputActiveTab == leftIdx || m_macInputActiveTab == rightIdx ||
                           m_macInputHoveredTab == leftIdx || m_macInputHoveredTab == rightIdx);
        sep.Opacity(hide ? 0.0 : 0.75);
    };
    styleSep(SepMacInputTab01(), 0, 1);
    styleSep(SepMacInputTab12(), 1, 2);

    if (BadgeMacCompatCount() && LblMacCompatCount()) {
        BadgeMacCompatCount().Background(amberTb.bg);
        BadgeMacCompatCount().BorderBrush(amberTb.border);
        LblMacCompatCount().Foreground(amberTb.title);
    }
    if (BadgeMacCompatBuiltInReadOnly() && LblMacCompatBuiltInReadOnly()) {
        BadgeMacCompatBuiltInReadOnly().Background(slateTb.bg);
        BadgeMacCompatBuiltInReadOnly().BorderBrush(slateTb.border);
        LblMacCompatBuiltInReadOnly().Foreground(slateTb.title);
    }
}

void MainWindow::EnsureMacShortcutTilesBuilt() {
    if (m_macTilesBuilt) return;
    if (!WrapMacShortcutsLayer1() || !WrapMacShortcutsLayer2()) return;
    m_macTilesBuilt = true;

    const auto& shortcuts = GetAllMacOptionShortcuts();
    m_macShortcutTiles.clear();
    m_macShortcutTiles.reserve(shortcuts.size());

    for (const auto& def : shortcuts) {
        MacShortcutTileUi tile{};
        tile.def = &def;

        Border card;
        card.Width(206.0);
        card.CornerRadius({ 8, 8, 8, 8 });
        card.BorderThickness({ 1, 1, 1, 1 });
        card.Padding({ 9, 7, 9, 7 });

        Grid g;
        g.ColumnSpacing(7);
        ColumnDefinition c0; c0.Width(GridLength{ 1.0, GridUnitType::Auto });
        ColumnDefinition c1; c1.Width(GridLength{ 1.0, GridUnitType::Star });
        ColumnDefinition c2; c2.Width(GridLength{ 1.0, GridUnitType::Auto });
        g.ColumnDefinitions().Append(c0);
        g.ColumnDefinitions().Append(c1);
        g.ColumnDefinitions().Append(c2);

        CheckBox chk;
        chk.MinWidth(20);
        chk.MinHeight(22);
        chk.Width(22);
        chk.Padding({ 0, 0, 0, 0 });
        chk.Margin({ 0, 0, 0, 0 });
        chk.VerticalAlignment(VerticalAlignment::Center);
        const char* shortcutId = def.id;
        chk.Checked([this, shortcutId](IInspectable const&, RoutedEventArgs const&) {
            if (m_syncingUi) return;
            m_macInputDraft.SetShortcutEnabled(shortcutId, true);
            m_macInputDirty = true;
            RefreshMacInputShortcutTilesUi();
            UpdateMacInputSaveStatusLine();
        });
        chk.Unchecked([this, shortcutId](IInspectable const&, RoutedEventArgs const&) {
            if (m_syncingUi) return;
            m_macInputDraft.SetShortcutEnabled(shortcutId, false);
            m_macInputDirty = true;
            RefreshMacInputShortcutTilesUi();
            UpdateMacInputSaveStatusLine();
        });
        Grid::SetColumn(chk, 0);

        StackPanel mid;
        mid.Spacing(2);
        mid.VerticalAlignment(VerticalAlignment::Center);

        StackPanel keyRow;
        keyRow.Orientation(Orientation::Horizontal);
        keyRow.Spacing(4);

        TextBlock keycap;
        keycap.FontFamily(Media::FontFamily(L"Segoe UI, SaeotSymbols, Segoe UI Symbol, Consolas"));
        keycap.FontSize(12.0);
        keycap.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        keycap.VerticalAlignment(VerticalAlignment::Center);
        keyRow.Children().Append(keycap);

        Border deadPill;
        TextBlock deadLbl;
        if (def.isDeadKeyDirect) {
            deadPill.CornerRadius({ 4, 4, 4, 4 });
            deadPill.Padding({ 4, 1, 4, 1 });
            deadPill.BorderThickness({ 1, 1, 1, 1 });
            deadPill.VerticalAlignment(VerticalAlignment::Center);
            deadLbl.FontSize(9.5);
            deadLbl.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
            deadPill.Child(deadLbl);
            keyRow.Children().Append(deadPill);
        }

        TextBlock nameTb;
        nameTb.FontSize(11.0);
        nameTb.TextTrimming(TextTrimming::CharacterEllipsis);
        nameTb.MaxLines(1);

        mid.Children().Append(keyRow);
        mid.Children().Append(nameTb);
        Grid::SetColumn(mid, 1);

        Border symBox;
        symBox.Width(34);
        symBox.Height(34);
        symBox.CornerRadius({ 7, 7, 7, 7 });
        symBox.BorderThickness({ 1, 1, 1, 1 });
        symBox.VerticalAlignment(VerticalAlignment::Center);

        TextBlock symTb;
        wchar_t chBuf[2]{ static_cast<wchar_t>(def.codePoint), L'\0' };
        symTb.Text(W2H(chBuf));
        symTb.FontSize(17.0);
        symTb.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        symTb.HorizontalAlignment(HorizontalAlignment::Center);
        symTb.VerticalAlignment(VerticalAlignment::Center);
        if (def.codePoint == 0xF8FFu) {
            symTb.FontFamily(Media::FontFamily(L"SaeotSymbols, Segoe UI"));
        }
        symBox.Child(symTb);
        Grid::SetColumn(symBox, 2);

        g.Children().Append(chk);
        g.Children().Append(mid);
        g.Children().Append(symBox);
        card.Child(g);

        if (def.shift) {
            WrapMacShortcutsLayer2().Children().Append(card);
        } else {
            WrapMacShortcutsLayer1().Children().Append(card);
        }

        tile.card     = card;
        tile.chk      = chk;
        tile.keycap   = keycap;
        tile.nameTb   = nameTb;
        tile.deadPill = deadPill;
        tile.deadLbl  = deadLbl;
        tile.symBox   = symBox;
        m_macShortcutTiles.push_back(std::move(tile));
    }
}

void MainWindow::SyncMacInputFromBackend(bool forceResetDraft) {
    if (!forceResetDraft && m_macInputDirty && m_macInputSyncedRev == Backend().macInputRevision) {
        return;
    }
    m_macInputDraft     = Backend().macInputSettings;
    m_macInputSyncedRev = Backend().macInputRevision;
    m_macInputDirty     = false;

    m_syncingUi = true;
    if (ChkMacCharsEnable())        ChkMacCharsEnable().IsChecked(m_macInputDraft.specialCharsEnabled);
    if (ChkMacSubwordEnable())      ChkMacSubwordEnable().IsChecked(m_macInputDraft.subwordNavEnabled);
    if (ChkMacGoogleDocsPng())      ChkMacGoogleDocsPng().IsChecked(m_macInputDraft.googleDocsPngPaste);
    if (PanelMacGoogleDocsBody()) {
        PanelMacGoogleDocsBody().Visibility(m_macInputDraft.googleDocsPngPaste ? Visibility::Visible : Visibility::Collapsed);
    }
    if (ComboMacGoogleDocsPngSize()) {
        ComboMacGoogleDocsPngSize().SelectedIndex(GoogleDocsPngSizeToComboIdx(m_macInputDraft.googleDocsPngSize));
        ComboMacGoogleDocsPngSize().IsEnabled(m_macInputDraft.googleDocsPngPaste);
    }
    if (ComboMacCharsTrigger())     ComboMacCharsTrigger().SelectedIndex(TriggerKeyToCharsComboIdx(m_macInputDraft.specialCharsTrigger));
    if (ComboMacCharsDeadKeyMode()) {
        ComboMacCharsDeadKeyMode().SelectedIndex(
            m_macInputDraft.specialCharsDeadKeyMode == MacDeadKeyMode::CombineActive ? 1 : 0);
    }
    if (ComboMacSubwordTrigger())   ComboMacSubwordTrigger().SelectedIndex(TriggerKeyToSubwordComboIdx(m_macInputDraft.subwordTrigger));
    if (ComboMacSubwordFallback())  ComboMacSubwordFallback().SelectedIndex(
        m_macInputDraft.subwordFallbackMode == MacSubwordFallbackMode::PassthroughOriginal ? 1 : 0);
    if (ComboMacSubwordVsCode())    ComboMacSubwordVsCode().SelectedIndex(static_cast<int>(m_macInputDraft.subwordVsCodeMode));
    if (ComboMacSubwordJetBrains()) ComboMacSubwordJetBrains().SelectedIndex(
        m_macInputDraft.subwordJetBrainsMode == MacSubwordJetBrainsMode::None ? 1 : 0);
    m_syncingUi = false;

    UpdateMacInputTabChrome();
    RefreshMacIdeBridgeStatusPanels();
    RefreshMacInputShortcutTilesUi();
    UpdateMacCompatSummaryAndBadge();
    if (m_currentPage == UiNavPage::MacInput && m_macInputActiveTab == 2) {
        RebuildMacCompatUserLists();
        ApplyMacCompatSearchFilter();
    }
    UpdateMacInputSaveStatusLine();
}

void MainWindow::RefreshMacInputShortcutTilesUi() {
    if (!m_macTilesBuilt) return;
    const bool dark = Backend().uiDarkMode;
    const bool ko   = (i18n::GetActiveLanguageCode() == L"ko");
    const SolidColorBrush cardBg     = dark ? MakeBrush(38, 40, 46)     : MakeBrush(255, 255, 255);
    const SolidColorBrush cardOffBg  = dark ? MakeBrush(30, 32, 37)     : MakeBrush(244, 246, 250);
    const SolidColorBrush cardBorder = dark ? MakeBrush(58, 62, 71)     : MakeBrush(226, 232, 240);
    const SolidColorBrush symBg      = dark ? MakeBrush(28, 30, 36)     : MakeBrush(241, 245, 249);
    const SolidColorBrush mutedFg    = dark ? MakeBrush(148, 163, 184)  : MakeBrush(100, 116, 139);
    const ToneBrushes amberTb        = GetToneBrushes(L"Amber", dark);
    const ToneBrushes blueTb         = GetToneBrushes(L"Blue", dark);

    const MacInputTriggerKey effTrig = ResolveEffectiveTriggerKey(m_macInputDraft.specialCharsTrigger);
    const std::wstring trigLbl = MacInputTriggerKeyShortLabel(effTrig);
    const bool combineOn = (m_macInputDraft.specialCharsDeadKeyMode == MacDeadKeyMode::CombineActive);
    const std::wstring deadTxt = i18n::Tr(combineOn ? "gui.macinput.list.deadkey_combine_badge" : "gui.macinput.list.deadkey_badge");
    const ToneBrushes& deadTone = combineOn ? blueTb : amberTb;

    if (LblMacLayer1Hdr()) {
        LblMacLayer1Hdr().Text(W2H(i18n::TrFmt("gui.macinput.list.layer1_fmt", trigLbl.c_str())));
    }
    if (LblMacLayer2Hdr()) {
        LblMacLayer2Hdr().Text(W2H(i18n::TrFmt("gui.macinput.list.layer2_fmt", trigLbl.c_str())));
    }
    if (LblMacCharsDeadKeyNote()) {
        if (combineOn) {
            LblMacCharsDeadKeyNote().Text(W2H(i18n::TrFmt(
                "gui.macinput.deadkey_note_combine",
                trigLbl.c_str(), trigLbl.c_str(), trigLbl.c_str(),
                trigLbl.c_str(), trigLbl.c_str(), trigLbl.c_str())));
        } else {
            LblMacCharsDeadKeyNote().Text(W2H(i18n::TrFmt(
                "gui.macinput.deadkey_note",
                trigLbl.c_str(), trigLbl.c_str(), trigLbl.c_str(),
                trigLbl.c_str(), trigLbl.c_str())));
        }
    }

    m_syncingUi = true;
    for (auto& t : m_macShortcutTiles) {
        if (!t.def) continue;
        const bool on = m_macInputDraft.IsShortcutEnabled(t.def->id);
        t.chk.IsChecked(on);
        t.card.Background(on ? cardBg : cardOffBg);
        t.card.BorderBrush(cardBorder);
        t.card.Opacity(on ? 1.0 : 0.58);
        t.symBox.Background(symBg);
        t.symBox.BorderBrush(cardBorder);

        std::wstring combo = trigLbl + (t.def->shift ? L"+⇧+" : L"+") + t.def->keyLabel;
        t.keycap.Text(W2H(combo));

        const wchar_t* desc = ko ? t.def->nameKo : t.def->nameEn;
        t.nameTb.Text(W2H(desc));
        t.nameTb.Foreground(mutedFg);

        wchar_t tipBuf[192]{};
        swprintf_s(tipBuf, L"%s → %lc (U+%04X)\n%s",
            combo.c_str(), static_cast<wchar_t>(t.def->codePoint),
            static_cast<unsigned>(t.def->codePoint), desc);
        ToolTipService::SetToolTip(t.card, box_value(W2H(tipBuf)));

        if (t.deadPill && t.deadLbl) {
            t.deadPill.Background(deadTone.bg);
            t.deadPill.BorderBrush(deadTone.border);
            t.deadLbl.Foreground(deadTone.title);
            t.deadLbl.Text(W2H(deadTxt));
        }
    }
    m_syncingUi = false;

    if (LblMacShortcutListCount()) {
        const size_t total = GetAllMacOptionShortcuts().size();
        const size_t enabledCnt = m_macInputDraft.EnabledShortcutCount();
        LblMacShortcutListCount().Text(W2H(i18n::TrFmt("gui.macinput.list.count", enabledCnt, total)));
    }
    ApplyMacShortcutSearchFilter();
}

void MainWindow::ApplyMacShortcutSearchFilter() {
    if (!m_macTilesBuilt) return;
    std::wstring q = TxtMacShortcutSearch() ? std::wstring(TxtMacShortcutSearch().Text().c_str()) : L"";
    std::transform(q.begin(), q.end(), q.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });

    size_t l1Shown = 0, l2Shown = 0;
    for (auto& t : m_macShortcutTiles) {
        if (!t.def) continue;
        bool match = q.empty();
        if (!match) {
            wchar_t sym[2]{ static_cast<wchar_t>(t.def->codePoint), L'\0' };
            std::wstring hay = std::wstring(sym) + L" " + t.def->keyLabel + L" " + t.def->nameKo + L" " + t.def->nameEn;
            for (const char* p = t.def->id; *p; ++p) hay.push_back(static_cast<wchar_t>(*p));
            std::transform(hay.begin(), hay.end(), hay.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
            match = (hay.find(q) != std::wstring::npos);
        }
        t.card.Visibility(match ? Visibility::Visible : Visibility::Collapsed);
        if (match) {
            if (t.def->shift) ++l2Shown;
            else ++l1Shown;
        }
    }
    if (PanelMacLayer1()) PanelMacLayer1().Visibility(l1Shown > 0 ? Visibility::Visible : Visibility::Collapsed);
    if (PanelMacLayer2()) PanelMacLayer2().Visibility(l2Shown > 0 ? Visibility::Visible : Visibility::Collapsed);
    if (SepMacLayers())   SepMacLayers().Visibility((l1Shown > 0 && l2Shown > 0) ? Visibility::Visible : Visibility::Collapsed);
    if (LblMacShortcutNoMatch()) LblMacShortcutNoMatch().Visibility((l1Shown == 0 && l2Shown == 0) ? Visibility::Visible : Visibility::Collapsed);
}

static std::wstring MacBuiltInExclusionCategoryText(MacBuiltInExclusionCategory cat) {
    switch (cat) {
        case MacBuiltInExclusionCategory::ActiveAntiCheat:      return i18n::Tr("gui.macinput.compat.cat.active_ac");
        case MacBuiltInExclusionCategory::IdleAntiCheatService: return i18n::Tr("gui.macinput.compat.cat.idle_ac");
        case MacBuiltInExclusionCategory::GameAutoDetect:       return i18n::Tr("gui.macinput.compat.cat.game_auto");
        default:                                                return i18n::Tr("gui.macinput.compat.cat.active_ac");
    }
}

static const wchar_t* MacBuiltInExclusionCategoryTone(MacBuiltInExclusionCategory cat) noexcept {
    switch (cat) {
        case MacBuiltInExclusionCategory::ActiveAntiCheat:      return L"Red";
        case MacBuiltInExclusionCategory::IdleAntiCheatService: return L"Amber";
        case MacBuiltInExclusionCategory::GameAutoDetect:       return L"Blue";
        default:                                                return L"Slate";
    }
}

static std::wstring ToLowerMacCompat(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
    return s;
}

void MainWindow::UpdateMacCompatSummaryAndBadge() {
    size_t charsActive = 0, subActive = 0;
    for (const auto& e : m_macInputDraft.specialCharsExclusionEntries) {
        if (e.enabled) ++charsActive;
    }
    for (const auto& e : m_macInputDraft.subwordExclusionEntries) {
        if (e.enabled) ++subActive;
    }
    const size_t totalActive = charsActive + subActive;
    const size_t totalBuiltIn = GetBuiltInMacInputExclusionEntries().size();

    if (BadgeMacCompatCount() && LblMacCompatCount()) {
        if (totalActive > 0) {
            LblMacCompatCount().Text(W2H(std::to_wstring(totalActive)));
            BadgeMacCompatCount().Visibility(Visibility::Visible);
        } else {
            BadgeMacCompatCount().Visibility(Visibility::Collapsed);
        }
    }
    if (LblMacCompatCountSummary()) {
        LblMacCompatCountSummary().Text(W2H(i18n::TrFmt(
            "gui.macinput.compat.summary_fmt",
            m_macInputDraft.specialCharsExclusionEntries.size(), charsActive,
            m_macInputDraft.subwordExclusionEntries.size(), subActive,
            totalBuiltIn)));
    }
}

void MainWindow::ShowMacCompatFeedback(const std::wstring& msg, const wchar_t* tone) {
    if (!BorderMacCompatFeedback() || !LblMacCompatFeedback()) return;
    if (msg.empty()) {
        BorderMacCompatFeedback().Visibility(Visibility::Collapsed);
        return;
    }
    const ToneBrushes tb = GetToneBrushes(tone ? tone : L"Blue", Backend().uiDarkMode);
    BorderMacCompatFeedback().Background(tb.bg);
    BorderMacCompatFeedback().BorderBrush(tb.border);
    LblMacCompatFeedback().Foreground(tb.title);
    LblMacCompatFeedback().Text(W2H(msg));
    BorderMacCompatFeedback().Visibility(Visibility::Visible);
}

void MainWindow::RebuildMacCompatUserLists() {
    const bool dark = Backend().uiDarkMode;
    const ToneBrushes emeraldTb = GetToneBrushes(L"Emerald", dark);
    const ToneBrushes slateTb   = GetToneBrushes(L"Slate", dark);
    const SolidColorBrush rowBg      = dark ? MakeBrush(42, 45, 52)      : MakeBrush(255, 255, 255);
    const SolidColorBrush rowOffBg   = dark ? MakeBrush(32, 34, 40)      : MakeBrush(245, 247, 250);
    const SolidColorBrush rowBorder  = dark ? MakeBrush(62, 66, 76)      : MakeBrush(226, 232, 240);
    const SolidColorBrush fgActive   = dark ? MakeBrush(244, 246, 250)   : MakeBrush(15, 23, 42);
    const SolidColorBrush fgMuted    = dark ? MakeBrush(148, 163, 184)   : MakeBrush(100, 116, 139);
    const auto& macPal = GetCurrentThemePalette(dark);
    const SolidColorBrush noteBgOn   = MakeBrushRgb(macPal.commentBg);
    const SolidColorBrush noteBdOn   = MakeBrushRgb(macPal.commentBorder);
    const SolidColorBrush noteIconOn = MakeBrushRgb(macPal.commentIcon);
    const SolidColorBrush noteTextOn = dark ? MakeBrush(235, 238, 245) : MakeBrush(51, 65, 85);
    const SolidColorBrush noteBgOff  = dark ? MakeBrush(42, 46, 56, 180)   : MakeBrush(241, 245, 249);
    const SolidColorBrush noteBdOff  = dark ? MakeBrush(71, 78, 94, 150)   : MakeBrush(203, 213, 225);

    const std::wstring query = TxtMacCompatSearch()
        ? ToLowerMacCompat(std::wstring(TxtMacCompatSearch().Text().c_str()))
        : std::wstring{};

    auto buildList = [&](bool forSubword, StackPanel const& panel, Border const& emptyCard) {
        if (!panel) return;
        panel.Children().Clear();

        const auto& entries = forSubword
            ? m_macInputDraft.subwordExclusionEntries
            : m_macInputDraft.specialCharsExclusionEntries;

        size_t visibleRows = 0;
        for (const auto& entry : entries) {
            if (!query.empty()) {
                const bool matchName = (entry.processName.find(query) != std::wstring::npos);
                const bool matchNote = (!entry.comment.empty() && ToLowerMacCompat(entry.comment).find(query) != std::wstring::npos);
                if (!matchName && !matchNote) continue;
            }
            ++visibleRows;

            Border row;
            row.CornerRadius({ 7, 7, 7, 7 });
            row.Padding({ 10, 7, 10, 7 });
            row.BorderThickness({ 1, 1, 1, 1 });
            row.Background(entry.enabled ? rowBg : rowOffBg);
            row.BorderBrush(rowBorder);

            Grid g;
            g.ColumnSpacing(10);
            ColumnDefinition c0, c1, c2;
            c0.Width(GridLength{ 1.0, GridUnitType::Auto });
            c1.Width(GridLength{ 1.0, GridUnitType::Star });
            c2.Width(GridLength{ 1.0, GridUnitType::Auto });
            g.ColumnDefinitions().Append(c0);
            g.ColumnDefinitions().Append(c1);
            g.ColumnDefinitions().Append(c2);

            // Far left: Enable/Disable ToggleSwitch (keeps item in list while toggling exclusion)
            ToggleSwitch ts;
            ts.IsOn(entry.enabled);
            ts.MinWidth(0);
            ts.Padding({ 0, 0, 0, 0 });
            ts.OnContent(box_value(hstring(L"")));
            ts.OffContent(box_value(hstring(L"")));
            ts.VerticalAlignment(VerticalAlignment::Center);
            ToolTipService::SetToolTip(ts, box_value(W2H(i18n::Tr("gui.compat.toggle_tip"))));
            const std::wstring procCopy = entry.processName;
            ts.Toggled([this, forSubword, procCopy](IInspectable const& s, RoutedEventArgs const&) {
                if (m_syncingUi) return;
                auto sw = s.try_as<ToggleSwitch>();
                if (!sw) return;
                const bool newVal = sw.IsOn();
                if (m_macInputDraft.SetExcludedAppEnabled(forSubword, procCopy, newVal)) {
                    ActionSaveMacInputExclusions(
                        m_macInputDraft.specialCharsExclusionEntries,
                        m_macInputDraft.subwordExclusionEntries);
                    m_macInputSyncedRev = Backend().macInputRevision;
                    UpdateMacCompatSummaryAndBadge();
                    RebuildMacCompatUserLists();
                    ApplyMacCompatSearchFilter();
                    ShowMacCompatFeedback(
                        i18n::TrFmt(newVal ? "gui.macinput.compat.msg.enabled" : "gui.macinput.compat.msg.disabled", procCopy.c_str()),
                        newVal ? L"Emerald" : L"Slate");
                }
            });
            Grid::SetColumn(ts, 0);
            g.Children().Append(ts);

            // Center: Process name + status pill + optional styled comment chip
            StackPanel centerStack;
            centerStack.Spacing(5);
            centerStack.VerticalAlignment(VerticalAlignment::Center);

            winrt::SaeotWinUI::WrapPanel mid;
            mid.HorizontalSpacing(8);
            mid.VerticalSpacing(4);
            mid.VerticalAlignment(VerticalAlignment::Center);

            TextBlock tbName;
            tbName.Text(W2H(entry.processName));
            tbName.FontFamily(winrt::Microsoft::UI::Xaml::Media::FontFamily(L"Consolas"));
            tbName.FontSize(13);
            tbName.FontWeight(entry.enabled ? winrt::Windows::UI::Text::FontWeights::SemiBold()
                                            : winrt::Windows::UI::Text::FontWeights::Normal());
            tbName.Foreground(entry.enabled ? fgActive : fgMuted);
            tbName.VerticalAlignment(VerticalAlignment::Center);
            tbName.TextTrimming(TextTrimming::CharacterEllipsis);
            mid.Children().Append(tbName);

            Border statusPill;
            statusPill.CornerRadius({ 5, 5, 5, 5 });
            statusPill.Padding({ 7, 2, 7, 2 });
            statusPill.BorderThickness({ 1, 1, 1, 1 });
            const ToneBrushes& stTb = entry.enabled ? emeraldTb : slateTb;
            statusPill.Background(stTb.bg);
            statusPill.BorderBrush(stTb.border);
            statusPill.VerticalAlignment(VerticalAlignment::Center);
            TextBlock tbSt;
            tbSt.Text(W2H(i18n::Tr(entry.enabled ? "gui.compat.state.active" : "gui.compat.state.inactive")));
            tbSt.FontSize(10.5);
            tbSt.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
            tbSt.Foreground(stTb.title);
            statusPill.Child(tbSt);
            mid.Children().Append(statusPill);

            centerStack.Children().Append(mid);

            if (!entry.comment.empty()) {
                Border notePill;
                notePill.CornerRadius({ 6, 6, 6, 6 });
                notePill.Padding({ 8, 3, 9, 4 });
                notePill.BorderThickness({ 1, 1, 1, 1 });
                notePill.Background(entry.enabled ? noteBgOn : noteBgOff);
                notePill.BorderBrush(entry.enabled ? noteBdOn : noteBdOff);
                notePill.HorizontalAlignment(HorizontalAlignment::Left);
                ToolTipService::SetToolTip(notePill, box_value(W2H(entry.comment)));

                Grid noteGrid;
                noteGrid.ColumnSpacing(6);
                ColumnDefinition nc0, nc1;
                nc0.Width(GridLength{ 1.0, GridUnitType::Auto });
                nc1.Width(GridLength{ 1.0, GridUnitType::Star });
                noteGrid.ColumnDefinitions().Append(nc0);
                noteGrid.ColumnDefinitions().Append(nc1);

                FontIcon noteIcon;
                noteIcon.Glyph(L"\uE90A");
                noteIcon.FontSize(11);
                noteIcon.Foreground(entry.enabled ? noteIconOn : fgMuted);
                noteIcon.VerticalAlignment(VerticalAlignment::Top);
                noteIcon.Margin({ 0, 2, 0, 0 });
                Grid::SetColumn(noteIcon, 0);
                noteGrid.Children().Append(noteIcon);

                TextBlock tbNote;
                tbNote.Text(W2H(entry.comment));
                tbNote.FontSize(11.5);
                tbNote.TextWrapping(TextWrapping::Wrap);
                tbNote.Foreground(entry.enabled ? noteTextOn : fgMuted);
                tbNote.VerticalAlignment(VerticalAlignment::Center);
                Grid::SetColumn(tbNote, 1);
                noteGrid.Children().Append(tbNote);

                notePill.Child(noteGrid);
                centerStack.Children().Append(notePill);
            }

            Grid::SetColumn(centerStack, 1);
            g.Children().Append(centerStack);

            // Far right: Remove button
            Button btnRem;
            btnRem.Content(box_value(W2H(i18n::Tr("gui.compat.btn.remove"))));
            btnRem.Padding({ 11, 4, 11, 4 });
            btnRem.MinHeight(28);
            btnRem.FontSize(12);
            btnRem.VerticalAlignment(VerticalAlignment::Center);
            btnRem.Click([this, forSubword, procCopy](IInspectable const&, RoutedEventArgs const&) {
                if (m_macInputDraft.RemoveExcludedApp(forSubword, procCopy)) {
                    ActionSaveMacInputExclusions(
                        m_macInputDraft.specialCharsExclusionEntries,
                        m_macInputDraft.subwordExclusionEntries);
                    m_macInputSyncedRev = Backend().macInputRevision;
                    UpdateMacCompatSummaryAndBadge();
                    RebuildMacCompatUserLists();
                    ApplyMacCompatSearchFilter();
                    ShowMacCompatFeedback(
                        i18n::TrFmt("gui.macinput.compat.msg.removed", procCopy.c_str()),
                        L"Slate");
                }
            });
            Grid::SetColumn(btnRem, 2);
            g.Children().Append(btnRem);

            row.Child(g);
            panel.Children().Append(row);
        }

        if (emptyCard) {
            emptyCard.Visibility(entries.empty() ? Visibility::Visible : Visibility::Collapsed);
        }
        panel.Visibility(visibleRows > 0 ? Visibility::Visible : Visibility::Collapsed);
    };

    buildList(false, PanelMacCompatCharsList(),   BorderMacCompatCharsEmpty());
    buildList(true,  PanelMacCompatSubwordList(), BorderMacCompatSubwordEmpty());
}

void MainWindow::EnsureMacCompatBuiltInListBuilt(bool forceRebuild) {
    if (!PanelMacCompatBuiltInList()) return;
    if (m_macCompatBuiltInBuilt && !forceRebuild) return;

    PanelMacCompatBuiltInList().Children().Clear();
    m_macCompatBuiltInRows.clear();

    const bool dark = Backend().uiDarkMode;
    const SolidColorBrush rowBg     = dark ? MakeBrush(34, 36, 42)    : MakeBrush(248, 250, 252);
    const SolidColorBrush rowBorder = dark ? MakeBrush(54, 58, 68)    : MakeBrush(226, 232, 240);
    const SolidColorBrush fgName    = dark ? MakeBrush(214, 222, 235) : MakeBrush(51, 65, 85);
    const SolidColorBrush fgMuted   = dark ? MakeBrush(148, 163, 184) : MakeBrush(100, 116, 139);
    const std::wstring lockedLabel  = i18n::Tr("gui.compat.locked_label");
    const std::wstring lockedTip    = i18n::Tr("gui.compat.locked_tip");

    const auto& catalog = GetBuiltInMacInputExclusionEntries();
    m_macCompatBuiltInRows.reserve(catalog.size());

    for (const auto& entry : catalog) {
        const std::wstring catText = MacBuiltInExclusionCategoryText(entry.category);
        const ToneBrushes catTb = GetToneBrushes(MacBuiltInExclusionCategoryTone(entry.category), dark);

        Border row;
        row.CornerRadius({ 7, 7, 7, 7 });
        row.Padding({ 10, 6, 10, 6 });
        row.BorderThickness({ 1, 1, 1, 1 });
        row.Background(rowBg);
        row.BorderBrush(rowBorder);

        Grid g;
        g.ColumnSpacing(10);
        ColumnDefinition c0, c1, c2;
        c0.Width(GridLength{ 1.0, GridUnitType::Auto });
        c1.Width(GridLength{ 1.0, GridUnitType::Star });
        c2.Width(GridLength{ 1.0, GridUnitType::Auto });
        g.ColumnDefinitions().Append(c0);
        g.ColumnDefinitions().Append(c1);
        g.ColumnDefinitions().Append(c2);

        ToggleSwitch ts;
        ts.IsOn(true);
        ts.IsEnabled(false);
        ts.MinWidth(0);
        ts.Padding({ 0, 0, 0, 0 });
        ts.OnContent(box_value(hstring(L"")));
        ts.OffContent(box_value(hstring(L"")));
        ts.Opacity(0.65);
        ts.VerticalAlignment(VerticalAlignment::Center);
        ToolTipService::SetToolTip(ts, box_value(W2H(lockedTip)));
        Grid::SetColumn(ts, 0);
        g.Children().Append(ts);

        winrt::SaeotWinUI::WrapPanel mid;
        mid.HorizontalSpacing(8);
        mid.VerticalSpacing(4);
        mid.VerticalAlignment(VerticalAlignment::Center);

        TextBlock tbName;
        tbName.Text(W2H(entry.pattern));
        tbName.FontFamily(winrt::Microsoft::UI::Xaml::Media::FontFamily(L"Consolas"));
        tbName.FontSize(12.5);
        tbName.Foreground(fgName);
        tbName.VerticalAlignment(VerticalAlignment::Center);
        tbName.TextTrimming(TextTrimming::CharacterEllipsis);
        mid.Children().Append(tbName);

        Border catPill;
        catPill.CornerRadius({ 5, 5, 5, 5 });
        catPill.Padding({ 6, 1, 6, 1 });
        catPill.BorderThickness({ 1, 1, 1, 1 });
        catPill.Background(catTb.bg);
        catPill.BorderBrush(catTb.border);
        catPill.VerticalAlignment(VerticalAlignment::Center);
        TextBlock tbCat;
        tbCat.Text(W2H(catText));
        tbCat.FontSize(10.5);
        tbCat.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        tbCat.Foreground(catTb.title);
        catPill.Child(tbCat);
        mid.Children().Append(catPill);

        Grid::SetColumn(mid, 1);
        g.Children().Append(mid);

        StackPanel rightLock;
        rightLock.Orientation(Orientation::Horizontal);
        rightLock.Spacing(5);
        rightLock.VerticalAlignment(VerticalAlignment::Center);
        ToolTipService::SetToolTip(rightLock, box_value(W2H(lockedTip)));

        FontIcon lockIcon;
        lockIcon.Glyph(L"\uE72E");
        lockIcon.FontSize(11);
        lockIcon.Foreground(fgMuted);
        lockIcon.VerticalAlignment(VerticalAlignment::Center);
        rightLock.Children().Append(lockIcon);

        TextBlock tbLock;
        tbLock.Text(W2H(lockedLabel));
        tbLock.FontSize(11);
        tbLock.Foreground(fgMuted);
        tbLock.VerticalAlignment(VerticalAlignment::Center);
        rightLock.Children().Append(tbLock);

        Grid::SetColumn(rightLock, 2);
        g.Children().Append(rightLock);

        row.Child(g);
        PanelMacCompatBuiltInList().Children().Append(row);
        m_macCompatBuiltInRows.push_back({ row, ToLowerMacCompat(entry.pattern), ToLowerMacCompat(catText) });
    }

    m_macCompatBuiltInBuilt = true;
}

void MainWindow::ApplyMacCompatSearchFilter() {
    const std::wstring query = TxtMacCompatSearch()
        ? ToLowerMacCompat(std::wstring(TxtMacCompatSearch().Text().c_str()))
        : std::wstring{};

    size_t builtInMatches = 0;
    for (auto& r : m_macCompatBuiltInRows) {
        const bool match = query.empty() ||
            r.procLower.find(query) != std::wstring::npos ||
            r.catLower.find(query) != std::wstring::npos;
        if (r.row) {
            r.row.Visibility(match ? Visibility::Visible : Visibility::Collapsed);
        }
        if (match) ++builtInMatches;
    }

    auto countMatches = [&](const std::vector<MacExcludedAppEntry>& vec) {
        size_t n = 0;
        for (const auto& e : vec) {
            if (query.empty() ||
                e.processName.find(query) != std::wstring::npos ||
                (!e.comment.empty() && ToLowerMacCompat(e.comment).find(query) != std::wstring::npos)) {
                ++n;
            }
        }
        return n;
    };
    const size_t userMatches =
        countMatches(m_macInputDraft.specialCharsExclusionEntries) +
        countMatches(m_macInputDraft.subwordExclusionEntries);

    if (LblMacCompatNoSearchMatch()) {
        const bool emptySearch = !query.empty() && userMatches == 0 && builtInMatches == 0;
        LblMacCompatNoSearchMatch().Visibility(emptySearch ? Visibility::Visible : Visibility::Collapsed);
    }
}

void MainWindow::AddMacCompatExclusionFromInput() {
    if (!TxtMacCompatAddProc()) return;
    const std::wstring raw(TxtMacCompatAddProc().Text().c_str());
    const std::wstring norm = NormalizeExcludedAppName(raw);
    if (norm.empty()) {
        ShowMacCompatFeedback(i18n::Tr("gui.compat.msg.invalid"), L"Amber");
        return;
    }

    if (IsGameOrAntiCheatProcess(norm, L"")) {
        ShowMacCompatFeedback(i18n::TrFmt("gui.macinput.compat.msg.already_builtin", norm.c_str()), L"Amber");
        return;
    }

    const std::wstring comment = TxtMacCompatAddComment()
        ? NormalizeMacExcludedAppComment(std::wstring(TxtMacCompatAddComment().Text().c_str()))
        : std::wstring{};

    const int scopeIdx = ComboMacCompatAddTarget() ? ComboMacCompatAddTarget().SelectedIndex() : 0;
    const bool addChars   = (scopeIdx == 0 || scopeIdx == 1);
    const bool addSubword = (scopeIdx == 0 || scopeIdx == 2);

    bool addedNew = false, reEnabled = false, commentUpdated = false;
    auto applyOne = [&](bool forSubword) {
        auto& entries = forSubword
            ? m_macInputDraft.subwordExclusionEntries
            : m_macInputDraft.specialCharsExclusionEntries;
        for (auto& item : entries) {
            if (item.processName == norm) {
                if (!item.enabled) {
                    item.enabled = true;
                    if (!comment.empty()) item.comment = comment;
                    reEnabled = true;
                } else if (!comment.empty() && item.comment != comment) {
                    item.comment = comment;
                    commentUpdated = true;
                }
                return;
            }
        }
        entries.insert(entries.begin(), { norm, true, comment });
        addedNew = true;
    };

    if (addChars)   applyOne(false);
    if (addSubword) applyOne(true);

    if (!addedNew && !reEnabled && !commentUpdated) {
        ShowMacCompatFeedback(i18n::TrFmt("gui.macinput.compat.msg.duplicate", norm.c_str()), L"Amber");
        return;
    }

    m_macInputDraft.SyncActiveExcludedAppLists();
    ActionSaveMacInputExclusions(
        m_macInputDraft.specialCharsExclusionEntries,
        m_macInputDraft.subwordExclusionEntries);
    m_macInputSyncedRev = Backend().macInputRevision;

    TxtMacCompatAddProc().Text(L"");
    if (TxtMacCompatAddComment()) TxtMacCompatAddComment().Text(L"");
    UpdateMacCompatSummaryAndBadge();
    RebuildMacCompatUserLists();
    ApplyMacCompatSearchFilter();

    if (addedNew) {
        ShowMacCompatFeedback(i18n::TrFmt("gui.macinput.compat.msg.added", norm.c_str()), L"Emerald");
    } else if (reEnabled) {
        ShowMacCompatFeedback(i18n::TrFmt("gui.macinput.compat.msg.enabled", norm.c_str()), L"Emerald");
    } else {
        ShowMacCompatFeedback(i18n::TrFmt("gui.macinput.compat.msg.comment_updated", norm.c_str()), L"Emerald");
    }
}

void MainWindow::OnMacCompatAddClick(IInspectable const&, RoutedEventArgs const&) {
    AddMacCompatExclusionFromInput();
}

void MainWindow::OnMacCompatAddKeyDown(IInspectable const&, KeyRoutedEventArgs const& e) {
    if (e.Key() == winrt::Windows::System::VirtualKey::Enter) {
        e.Handled(true);
        AddMacCompatExclusionFromInput();
    }
}

void MainWindow::OnMacCompatBrowseExeClick(IInspectable const&, RoutedEventArgs const&) {
    const std::wstring picked = BrowseForExeFilePath();
    if (!picked.empty() && TxtMacCompatAddProc()) {
        const std::wstring norm = NormalizeExcludedAppName(picked);
        TxtMacCompatAddProc().Text(W2H(norm.empty() ? picked : norm));
        const bool hasComment = TxtMacCompatAddComment() &&
            !NormalizeMacExcludedAppComment(std::wstring(TxtMacCompatAddComment().Text().c_str())).empty();
        if (hasComment) {
            AddMacCompatExclusionFromInput();
        } else if (TxtMacCompatAddComment()) {
            TxtMacCompatAddComment().Focus(FocusState::Programmatic);
        }
    }
}

void MainWindow::OnMacCompatSearchChanged(IInspectable const&, TextChangedEventArgs const&) {
    if (m_syncingUi) return;
    RebuildMacCompatUserLists();
    ApplyMacCompatSearchFilter();
}

void MainWindow::UpdateMacInputSaveStatusLine() {
    if (!LblMacInputSaveStatus()) return;
    if (m_macInputDirty) {
        LblMacInputSaveStatus().Text(W2H(i18n::Tr("gui.macinput.dirty_hint")));
        return;
    }
    const std::wstring charsSt = m_macInputDraft.specialCharsEnabled ? i18n::Tr("gui.toggle.on") : i18n::Tr("gui.toggle.off");
    const std::wstring subSt   = m_macInputDraft.subwordNavEnabled   ? i18n::Tr("gui.toggle.on") : i18n::Tr("gui.toggle.off");
    std::wstring summary = i18n::TrFmt("gui.macinput.status_summary",
        charsSt.c_str(), m_macInputDraft.EnabledShortcutCount(), subSt.c_str());

    if (m_macInputDraft.IsAnyFeatureEnabled()) {
        if (!IsServiceRunning() || !Backend().shared.IsValid()) {
            summary += i18n::PickActive5(
                L" · ⚠ 새옷 엔진 중지됨",
                L" · ⚠ Engine stopped",
                L" · ⚠ エンジン停止中",
                L" · ⚠ 引擎已停止",
                L" · ⚠ 引擎已停止");
        } else {
            const auto* sc = Backend().shared.Get();
            const SaeotMacInputRuntimeState mst = Backend().shared.GetMacInputRuntimeState();
            if (mst == kMacInputStateActive) {
                summary += i18n::PickActive5(
                    L" · ● 키보드 훅 활성",
                    L" · ● Hook active",
                    L" · ● キーボードフック有効",
                    L" · ● 键盘钩子已激活",
                    L" · ● 鍵盤掛鉤運作中");
            } else if (mst == kMacInputStateSuspendedAc) {
                const std::wstring blk = (sc && sc->macInputBlocker[0]) ? std::wstring(sc->macInputBlocker) : L"game";
                summary += std::wstring(i18n::PickActive5(
                    L" · ⚠ 게임/안티치트 감지로 일시 정지 (",
                    L" · ⚠ Paused for active game/anti-cheat (",
                    L" · ⚠ ゲーム／アンチチート検出のため一時停止 (",
                    L" · ⚠ 检测到游戏/反作弊，已暂停 (",
                    L" · ⚠ 偵測到遊戲／反作弊，已暫停 (")) + blk + L")";
            } else if (mst == kMacInputStateHookFailed) {
                const LONG err = sc ? sc->macInputLastError : 0;
                summary += std::wstring(i18n::PickActive5(
                    L" · ✗ 키보드 훅 설치 실패 (err=",
                    L" · ✗ Keyboard hook failed (err=",
                    L" · ✗ キーボードフック設定失敗 (err=",
                    L" · ✗ 键盘钩子安装失败 (err=",
                    L" · ✗ 鍵盤掛鉤安裝失敗 (err=")) + std::to_wstring(err) + L")";
            } else if (mst == kMacInputStateServicePaused) {
                summary += i18n::PickActive5(
                    L" · ○ 새옷 꺼짐 (대기 중)",
                    L" · ○ saeot paused",
                    L" · ○ saeot 一時停止中",
                    L" · ○ saeot 已暂停",
                    L" · ○ saeot 已暫停");
            } else if (mst == kMacInputStateNonInteractive) {
                summary += i18n::PickActive5(
                    L" · ⚠ 비대화형 세션",
                    L" · ⚠ Non-interactive session",
                    L" · ⚠ 非対話セッション",
                    L" · ⚠ 非交互式会话",
                    L" · ⚠ 非互動式工作階段");
            }
        }
    }
    LblMacInputSaveStatus().Text(W2H(summary));
}

void MainWindow::OnMacCharsEnableChanged(IInspectable const&, RoutedEventArgs const&) {
    if (m_syncingUi) return;
    m_macInputDraft.specialCharsEnabled = ChkMacCharsEnable().IsChecked().Value();
    m_macInputDirty = true;
    UpdateMacInputTabChrome();
    UpdateMacInputSaveStatusLine();
}

void MainWindow::OnMacSubwordEnableChanged(IInspectable const&, RoutedEventArgs const&) {
    if (m_syncingUi) return;
    m_macInputDraft.subwordNavEnabled = ChkMacSubwordEnable().IsChecked().Value();
    m_macInputDirty = true;
    UpdateMacInputTabChrome();
    UpdateMacInputSaveStatusLine();
}

void MainWindow::OnMacInputTabCharsClick(IInspectable const&, RoutedEventArgs const&) {
    if (m_macInputActiveTab != 0) SelectMacInputSubTab(0);
}

void MainWindow::OnMacInputTabSubwordClick(IInspectable const&, RoutedEventArgs const&) {
    if (m_macInputActiveTab != 1) SelectMacInputSubTab(1);
}

void MainWindow::OnMacInputTabCompatClick(IInspectable const&, RoutedEventArgs const&) {
    if (m_macInputActiveTab != 2) SelectMacInputSubTab(2);
}

void MainWindow::OnMacInputTabBorderTapped(IInspectable const& sender, TappedRoutedEventArgs const& e) {
    if (e.Handled()) return;
    if (auto b = sender.try_as<FrameworkElement>()) {
        if (auto tag = b.Tag().try_as<hstring>()) {
            SelectMacInputSubTab(_wtoi(tag->c_str()));
        }
    }
}

void MainWindow::OnMacInputTabCheckBoxTapped(IInspectable const&, TappedRoutedEventArgs const& e) {
    e.Handled(true);
}

void MainWindow::OnMacInputTabPointerEntered(IInspectable const& sender, PointerRoutedEventArgs const&) {
    if (auto b = sender.try_as<FrameworkElement>()) {
        if (auto tag = b.Tag().try_as<hstring>()) {
            const int idx = _wtoi(tag->c_str());
            if (m_macInputHoveredTab != idx) {
                m_macInputHoveredTab = idx;
                UpdateMacInputTabChrome();
            }
        }
    }
}

void MainWindow::OnMacInputTabPointerExited(IInspectable const& sender, PointerRoutedEventArgs const&) {
    if (auto b = sender.try_as<FrameworkElement>()) {
        if (auto tag = b.Tag().try_as<hstring>()) {
            if (m_macInputHoveredTab == _wtoi(tag->c_str())) {
                m_macInputHoveredTab = -1;
                UpdateMacInputTabChrome();
            }
        }
    }
}

void MainWindow::OnMacCharsTriggerChanged(IInspectable const&, SelectionChangedEventArgs const&) {
    if (m_syncingUi) return;
    const int idx = ComboMacCharsTrigger().SelectedIndex();
    if (idx < 0) return;
    m_macInputDraft.specialCharsTrigger = CharsComboIdxToTriggerKey(idx);
    m_macInputDirty = true;
    RefreshMacInputShortcutTilesUi();
    UpdateMacInputSaveStatusLine();
}

void MainWindow::OnMacCharsDeadKeyModeChanged(IInspectable const&, SelectionChangedEventArgs const&) {
    if (m_syncingUi) return;
    if (!ComboMacCharsDeadKeyMode()) return;
    const int idx = ComboMacCharsDeadKeyMode().SelectedIndex();
    if (idx < 0) return;
    m_macInputDraft.specialCharsDeadKeyMode = (idx == 1)
        ? MacDeadKeyMode::CombineActive
        : MacDeadKeyMode::NoCombine;
    m_macInputDirty = true;
    RefreshMacInputShortcutTilesUi();
    UpdateMacInputSaveStatusLine();
}

void MainWindow::OnMacGoogleDocsHeaderTapped(IInspectable const&, TappedRoutedEventArgs const&) {
    if (m_syncingUi || !ChkMacGoogleDocsPng()) return;
    ChkMacGoogleDocsPng().IsChecked(!ChkMacGoogleDocsPng().IsChecked().Value());
}

void MainWindow::OnMacGoogleDocsPngChanged(IInspectable const&, RoutedEventArgs const&) {
    if (m_syncingUi) return;
    m_macInputDraft.googleDocsPngPaste = ChkMacGoogleDocsPng().IsChecked().Value();
    if (PanelMacGoogleDocsBody()) {
        PanelMacGoogleDocsBody().Visibility(m_macInputDraft.googleDocsPngPaste ? Visibility::Visible : Visibility::Collapsed);
    }
    if (ComboMacGoogleDocsPngSize()) {
        ComboMacGoogleDocsPngSize().IsEnabled(m_macInputDraft.googleDocsPngPaste);
    }
    m_macInputDirty = true;
    UpdateMacInputSaveStatusLine();
    ScheduleScrollDepthShadowUpdate();
}

void MainWindow::OnMacGoogleDocsPngSizeChanged(IInspectable const&, SelectionChangedEventArgs const&) {
    if (m_syncingUi) return;
    if (!ComboMacGoogleDocsPngSize()) return;
    const int idx = ComboMacGoogleDocsPngSize().SelectedIndex();
    if (idx < 0) return;
    m_macInputDraft.googleDocsPngSize = ComboIdxToGoogleDocsPngSize(idx);
    m_macInputDirty = true;
    UpdateMacInputSaveStatusLine();
}

void MainWindow::RefreshMacIdeBridgeStatusPanels() {
    const bool dark = Backend().uiDarkMode;
    auto L5 = [](const wchar_t* ko, const wchar_t* en, const wchar_t* ja, const wchar_t* zhCn, const wchar_t* zhTw) {
        return i18n::PickActive5(ko, en, ja, zhCn, zhTw);
    };
    const ToneBrushes emeraldTb = GetToneBrushes(L"Emerald", dark);
    const ToneBrushes amberTb   = GetToneBrushes(L"Amber", dark);
    const ToneBrushes slateTb   = GetToneBrushes(L"Slate", dark);
    const SolidColorBrush mutedFg = dark ? MakeBrush(148, 163, 184) : MakeBrush(100, 116, 139);

    // 1. VS Code family mode description & keybindings.json registration status
    if (LblMacSubwordVsCodeDesc()) {
        const char* descKey = "gui.macinput.subword.vscode_desc_auto";
        switch (m_macInputDraft.subwordVsCodeMode) {
            case MacSubwordVsCodeMode::AutoHybrid:        descKey = "gui.macinput.subword.vscode_desc_auto"; break;
            case MacSubwordVsCodeMode::KeybindingsBridge: descKey = "gui.macinput.subword.vscode_desc_kb";   break;
            case MacSubwordVsCodeMode::TsfInProcess:      descKey = "gui.macinput.subword.vscode_desc_tsf";  break;
            case MacSubwordVsCodeMode::None:              descKey = "gui.macinput.subword.vscode_desc_none"; break;
        }
        LblMacSubwordVsCodeDesc().Text(W2H(i18n::Tr(descKey)));
    }

    const bool showVsCodeKbStatus =
        (m_macInputDraft.subwordVsCodeMode == MacSubwordVsCodeMode::AutoHybrid ||
         m_macInputDraft.subwordVsCodeMode == MacSubwordVsCodeMode::KeybindingsBridge);
    if (PanelMacVsCodeBridgeStatus()) {
        PanelMacVsCodeBridgeStatus().Visibility(showVsCodeKbStatus ? Visibility::Visible : Visibility::Collapsed);
    }
    if (showVsCodeKbStatus && PanelMacVsCodeStatusRows()) {
        PanelMacVsCodeStatusRows().Children().Clear();
        const auto statuses = InspectVsCodeKeybindingsBridgeStatuses();
        bool anyDetected = !statuses.empty();
        bool anyHasBlock = false;
        if (!anyDetected) {
            TextBlock emptyTb;
            emptyTb.Text(W2H(i18n::Tr("gui.macinput.subword.vscode_none_found")));
            emptyTb.FontSize(11.5);
            emptyTb.TextWrapping(TextWrapping::Wrap);
            emptyTb.Foreground(mutedFg);
            PanelMacVsCodeStatusRows().Children().Append(emptyTb);
        } else {
            for (const auto& st : statuses) {
                if (st.hasSaeotBlock) anyHasBlock = true;
                const bool full = (st.registeredCount >= 6);
                const ToneBrushes& tb = full ? emeraldTb : (st.registeredCount > 0 ? amberTb : slateTb);

                Border row;
                row.CornerRadius({ 6, 6, 6, 6 });
                row.Padding({ 9, 6, 9, 6 });
                row.BorderThickness({ 1, 1, 1, 1 });
                row.Background(tb.bg);
                row.BorderBrush(tb.border);

                StackPanel sp;
                sp.Spacing(2);

                std::wstring badgeText;
                if (full) {
                    badgeText = st.displayName + L5(L"  ·  등록됨 (6/6)", L"  ·  Registered (6/6)", L"  ·  登録済み (6/6)", L"  ·  已注册 (6/6)", L"  ·  已登錄 (6/6)") +
                                (st.boundTriggerPrefix.empty() ? L"" : (L" [" + st.boundTriggerPrefix + L"]"));
                } else if (st.registeredCount > 0) {
                    badgeText = st.displayName + L5(L"  ·  일부 등록 (", L"  ·  Partial (", L"  ·  一部登録 (", L"  ·  部分注册 (", L"  ·  部分登錄 (") +
                                std::to_wstring(st.registeredCount) + L"/6)";
                } else {
                    badgeText = st.displayName + L5(L"  ·  미등록 (0/6)", L"  ·  Not Registered (0/6)", L"  ·  未登録 (0/6)", L"  ·  未注册 (0/6)", L"  ·  未登錄 (0/6)");
                }

                TextBlock hdr;
                hdr.Text(W2H(badgeText));
                hdr.FontSize(12.0);
                hdr.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
                hdr.Foreground(tb.title);
                hdr.TextWrapping(TextWrapping::Wrap);

                TextBlock pathTb;
                pathTb.Text(W2H(st.keybindingsPath));
                pathTb.FontSize(10.5);
                pathTb.FontFamily(Media::FontFamily(L"Consolas"));
                pathTb.Foreground(mutedFg);
                pathTb.TextWrapping(TextWrapping::Wrap);

                sp.Children().Append(hdr);
                sp.Children().Append(pathTb);
                row.Child(sp);
                PanelMacVsCodeStatusRows().Children().Append(row);
            }
        }
        if (BtnMacVsCodeInstall()) BtnMacVsCodeInstall().IsEnabled(anyDetected);
        if (BtnMacVsCodeRemove())  BtnMacVsCodeRemove().IsEnabled(anyHasBlock);
    }

    // 2. JetBrains IDE mode description & InDifferentHumpsMode keymap registration status
    if (LblMacSubwordJetBrainsDesc()) {
        LblMacSubwordJetBrainsDesc().Text(W2H(i18n::Tr(
            m_macInputDraft.subwordJetBrainsMode == MacSubwordJetBrainsMode::None
                ? "gui.macinput.subword.jb_desc_none"
                : "gui.macinput.subword.jb_desc_keymap")));
    }
    const bool jbOptIn = (m_macInputDraft.subwordJetBrainsMode == MacSubwordJetBrainsMode::KeymapBridge);
    if (PanelMacJetBrainsActionBtns()) {
        PanelMacJetBrainsActionBtns().Visibility(jbOptIn ? Visibility::Visible : Visibility::Collapsed);
    }
    if (PanelMacJetBrainsStatusRows()) {
        PanelMacJetBrainsStatusRows().Children().Clear();
        const auto jbStatuses = InspectJetBrainsKeymapBridgeStatuses();
        bool anyJb = !jbStatuses.empty();
        bool anyJbInstalled = false;
        if (!anyJb) {
            TextBlock emptyTb;
            emptyTb.Text(W2H(i18n::Tr("gui.macinput.subword.jb_none_found")));
            emptyTb.FontSize(11.5);
            emptyTb.TextWrapping(TextWrapping::Wrap);
            emptyTb.Foreground(mutedFg);
            PanelMacJetBrainsStatusRows().Children().Append(emptyTb);
        } else {
            for (const auto& st : jbStatuses) {
                if (st.keymapFileExists || st.isActiveKeymap) anyJbInstalled = true;
                const bool activeFull = (st.isActiveKeymap && st.registeredActionCount >= 6);
                const ToneBrushes& tb = activeFull ? emeraldTb : (st.keymapFileExists ? amberTb : slateTb);

                Border row;
                row.CornerRadius({ 6, 6, 6, 6 });
                row.Padding({ 9, 6, 9, 6 });
                row.BorderThickness({ 1, 1, 1, 1 });
                row.Background(tb.bg);
                row.BorderBrush(tb.border);

                StackPanel sp;
                sp.Spacing(2);

                std::wstring badgeText;
                const std::wstring trigTag = st.boundTriggerPrefix.empty() ? L"" : (L" [" + st.boundTriggerPrefix + L"]");
                if (activeFull) {
                    badgeText = st.ideName + L5(L"  ·  등록 및 활성화됨 (6/6)", L"  ·  Registered & Active (6/6)", L"  ·  登録・有効化済み (6/6)", L"  ·  已注册并激活 (6/6)", L"  ·  已登錄並啟用 (6/6)") +
                                trigTag + L5(L" · 원본 부모: ", L" · Parent: ", L" · 元の親キーマップ: ", L" · 原父级键位: ", L" · 原始父層按鍵配置: ") + st.originalParentKeymap;
                } else if (st.keymapFileExists) {
                    badgeText = st.ideName + L5(L"  ·  키맵 파일 존재 (", L"  ·  Keymap Present (", L"  ·  キーマップ存在 (", L"  ·  键位文件存在 (", L"  ·  按鍵配置檔存在 (") +
                                std::to_wstring(st.registeredActionCount) + L"/6)" + trigTag +
                                L5(L" · 현재 활성 키맵: ", L" · Active: ", L" · 現在のキーマップ: ", L" · 当前激活键位: ", L" · 目前使用中按鍵配置: ") + st.activeKeymapName;
                } else {
                    badgeText = st.ideName + L5(L"  ·  미등록 · 현재 활성 키맵: ", L"  ·  Not Registered · Active Keymap: ", L"  ·  未登録 · 現在のキーマップ: ", L"  ·  未注册 · 当前激活键位: ", L"  ·  未登錄 · 目前使用中按鍵配置: ") + st.activeKeymapName;
                }

                TextBlock hdr;
                hdr.Text(W2H(badgeText));
                hdr.FontSize(12.0);
                hdr.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
                hdr.Foreground(tb.title);
                hdr.TextWrapping(TextWrapping::Wrap);

                TextBlock pathTb;
                pathTb.Text(W2H(st.configDir));
                pathTb.FontSize(10.5);
                pathTb.FontFamily(Media::FontFamily(L"Consolas"));
                pathTb.Foreground(mutedFg);
                pathTb.TextWrapping(TextWrapping::Wrap);

                sp.Children().Append(hdr);
                sp.Children().Append(pathTb);
                row.Child(sp);
                PanelMacJetBrainsStatusRows().Children().Append(row);
            }
        }
        if (BtnMacJetBrainsInstall()) BtnMacJetBrainsInstall().IsEnabled(jbOptIn && anyJb);
        if (BtnMacJetBrainsRemove())  BtnMacJetBrainsRemove().IsEnabled(jbOptIn && anyJbInstalled);
    }
}

void MainWindow::OnMacShortcutSearchChanged(IInspectable const&, TextChangedEventArgs const&) {
    ApplyMacShortcutSearchFilter();
}

void MainWindow::OnMacShortcutsEnableAllClick(IInspectable const&, RoutedEventArgs const&) {
    m_macInputDraft.SetAllShortcutsEnabled(true);
    m_macInputDirty = true;
    RefreshMacInputShortcutTilesUi();
    UpdateMacInputSaveStatusLine();
}

void MainWindow::OnMacShortcutsDisableAllClick(IInspectable const&, RoutedEventArgs const&) {
    m_macInputDraft.SetAllShortcutsEnabled(false);
    m_macInputDirty = true;
    RefreshMacInputShortcutTilesUi();
    UpdateMacInputSaveStatusLine();
}

void MainWindow::OnMacSubwordTriggerChanged(IInspectable const&, SelectionChangedEventArgs const&) {
    if (m_syncingUi) return;
    const int idx = ComboMacSubwordTrigger().SelectedIndex();
    if (idx < 0) return;
    m_macInputDraft.subwordTrigger = SubwordComboIdxToTriggerKey(idx);
    m_macInputDirty = true;
    UpdateMacInputSaveStatusLine();
}

void MainWindow::OnMacSubwordFallbackChanged(IInspectable const&, SelectionChangedEventArgs const&) {
    if (m_syncingUi) return;
    const int idx = ComboMacSubwordFallback().SelectedIndex();
    if (idx < 0) return;
    m_macInputDraft.subwordFallbackMode = (idx == 1)
        ? MacSubwordFallbackMode::PassthroughOriginal
        : MacSubwordFallbackMode::FallbackCtrlWord;
    m_macInputDirty = true;
    UpdateMacInputSaveStatusLine();
}

void MainWindow::OnMacSubwordVsCodeChanged(IInspectable const&, SelectionChangedEventArgs const&) {
    if (m_syncingUi) return;
    const int idx = ComboMacSubwordVsCode().SelectedIndex();
    if (idx < 0 || idx > 3) return;
    m_macInputDraft.subwordVsCodeMode = static_cast<MacSubwordVsCodeMode>(idx);
    m_macInputDirty = true;
    RefreshMacIdeBridgeStatusPanels();
    UpdateMacInputSaveStatusLine();
}

void MainWindow::OnMacVsCodeInstallClick(IInspectable const&, RoutedEventArgs const&) {
    const MacInputTriggerKey effTrig = ResolveEffectiveTriggerKey(m_macInputDraft.subwordTrigger);
    std::wstring summary;
    const int n = InstallAllDetectedVsCodeBridges(effTrig, &summary);
    if (LblMacVsCodeActionFeedback()) {
        std::wstring msg = (n > 0)
            ? (std::wstring(i18n::PickActive5(L"✓ ", L"✓ Registered 6-command keybindings.json bridge in ", L"✓ ", L"✓ 已在 ", L"✓ 已於 ")) +
               std::to_wstring(n) +
               i18n::PickActive5(
                   L"개 편집기에 keybindings.json 6명령 브리지를 등록했습니다: ",
                   L" editor(s): ",
                   L" 個のエディターに keybindings.json 6コマンドブリッジを登録しました: ",
                   L" 个编辑器中注册 keybindings.json 6 命令桥接: ",
                   L" 個編輯器中登錄 keybindings.json 6 命令橋接: ") + summary)
            : std::wstring(i18n::PickActive5(
                  L"등록할 수 있는 VS Code 계열 편집기를 찾지 못했습니다.",
                  L"No VS Code family editors found to register.",
                  L"登録可能な VS Code 系エディターが見つかりませんでした。",
                  L"未找到可注册的 VS Code 系列编辑器。",
                  L"找不到可登錄的 VS Code 系列編輯器。"));
        LblMacVsCodeActionFeedback().Text(W2H(msg));
        LblMacVsCodeActionFeedback().Visibility(Visibility::Visible);
    }
    SignalConfigSyncEvent();
    RefreshMacIdeBridgeStatusPanels();
}

void MainWindow::OnMacVsCodeRemoveClick(IInspectable const&, RoutedEventArgs const&) {
    std::wstring summary;
    const int n = RemoveAllDetectedVsCodeBridges(&summary);
    if (LblMacVsCodeActionFeedback()) {
        std::wstring msg = (n > 0)
            ? (std::wstring(i18n::PickActive5(L"✓ ", L"✓ Removed saeot keybindings.json block from ", L"✓ ", L"✓ 已从 ", L"✓ 已從 ")) +
               std::to_wstring(n) +
               i18n::PickActive5(
                   L"개 편집기에서 새옷 keybindings.json 블록을 해제했습니다: ",
                   L" editor(s): ",
                   L" 個のエディターから saeot の keybindings.json ブロックを削除しました: ",
                   L" 个编辑器中移除 saeot 的 keybindings.json 区块: ",
                   L" 個編輯器移除 saeot 的 keybindings.json 區塊: ") + summary)
            : std::wstring(i18n::PickActive5(
                  L"해제할 새옷 keybindings.json 블록이 없습니다.",
                  L"No saeot keybindings.json block found to remove.",
                  L"削除する saeot の keybindings.json ブロックがありません。",
                  L"未找到可移除的 saeot keybindings.json 区块。",
                  L"找不到可移除的 saeot keybindings.json 區塊。"));
        LblMacVsCodeActionFeedback().Text(W2H(msg));
        LblMacVsCodeActionFeedback().Visibility(Visibility::Visible);
    }
    SignalConfigSyncEvent();
    RefreshMacIdeBridgeStatusPanels();
}

void MainWindow::OnMacVsCodeRefreshClick(IInspectable const&, RoutedEventArgs const&) {
    if (LblMacVsCodeActionFeedback()) LblMacVsCodeActionFeedback().Visibility(Visibility::Collapsed);
    RefreshMacIdeBridgeStatusPanels();
}

void MainWindow::OnMacSubwordJetBrainsChanged(IInspectable const&, SelectionChangedEventArgs const&) {
    if (m_syncingUi) return;
    const int idx = ComboMacSubwordJetBrains().SelectedIndex();
    if (idx < 0 || idx > 1) return;
    m_macInputDraft.subwordJetBrainsMode = (idx == 1)
        ? MacSubwordJetBrainsMode::None
        : MacSubwordJetBrainsMode::KeymapBridge;
    m_macInputDirty = true;
    RefreshMacIdeBridgeStatusPanels();
    UpdateMacInputSaveStatusLine();
}

void MainWindow::OnMacJetBrainsInstallClick(IInspectable const&, RoutedEventArgs const&) {
    const MacInputTriggerKey effTrig = ResolveEffectiveTriggerKey(m_macInputDraft.subwordTrigger);
    std::wstring summary;
    const int n = InstallAllDetectedJetBrainsBridges(effTrig, &summary);
    if (LblMacJetBrainsActionFeedback()) {
        std::wstring msg = (n > 0)
            ? (std::wstring(i18n::PickActive5(L"✓ ", L"✓ Registered InDifferentHumpsMode keymap in ", L"✓ ", L"✓ 已在 ", L"✓ 已於 ")) +
               std::to_wstring(n) +
               i18n::PickActive5(
                   L"개 JetBrains IDE에 InDifferentHumpsMode 키맵을 등록했습니다(IDE 재시작 필요): ",
                   L" IDE(s) (restart IDE to apply): ",
                   L" 個の JetBrains IDE に InDifferentHumpsMode キーマップを登録しました（IDE の再起動が必要）: ",
                   L" 个 JetBrains IDE 中注册 InDifferentHumpsMode 键位（需重启 IDE 生效）: ",
                   L" 個 JetBrains IDE 登錄 InDifferentHumpsMode 按鍵配置（需重新啟動 IDE 生效）: ") + summary)
            : std::wstring(i18n::PickActive5(
                  L"등록할 수 있는 JetBrains IDE 설정 폴더를 찾지 못했습니다.",
                  L"No JetBrains IDE config directories found.",
                  L"登録可能な JetBrains IDE 設定フォルダーが見つかりませんでした。",
                  L"未找到可注册的 JetBrains IDE 配置目录。",
                  L"找不到可登錄的 JetBrains IDE 設定資料夾。"));
        LblMacJetBrainsActionFeedback().Text(W2H(msg));
        LblMacJetBrainsActionFeedback().Visibility(Visibility::Visible);
    }
    RefreshMacIdeBridgeStatusPanels();
}

void MainWindow::OnMacJetBrainsRemoveClick(IInspectable const&, RoutedEventArgs const&) {
    std::wstring summary;
    const int n = RemoveAllDetectedJetBrainsBridges(&summary);
    if (LblMacJetBrainsActionFeedback()) {
        std::wstring msg = (n > 0)
            ? (std::wstring(i18n::PickActive5(L"✓ ", L"✓ Removed saeot keymap & restored original keymap in ", L"✓ ", L"✓ 已从 ", L"✓ 已從 ")) +
               std::to_wstring(n) +
               i18n::PickActive5(
                   L"개 JetBrains IDE에서 새옷 키맵을 해제하고 원본 키맵을 복원했습니다: ",
                   L" IDE(s): ",
                   L" 個の JetBrains IDE から saeot キーマップを削除し元のキーマップを復元しました: ",
                   L" 个 JetBrains IDE 移除 saeot 键位并恢复原始键位: ",
                   L" 個 JetBrains IDE 移除 saeot 按鍵配置並還原原始配置: ") + summary)
            : std::wstring(i18n::PickActive5(
                  L"해제할 새옷 JetBrains 키맵이 없습니다.",
                  L"No saeot JetBrains keymap found to remove.",
                  L"削除する saeot の JetBrains キーマップがありません。",
                  L"未找到可移除的 saeot JetBrains 键位。",
                  L"找不到可移除的 saeot JetBrains 按鍵配置。"));
        LblMacJetBrainsActionFeedback().Text(W2H(msg));
        LblMacJetBrainsActionFeedback().Visibility(Visibility::Visible);
    }
    RefreshMacIdeBridgeStatusPanels();
}

void MainWindow::OnMacJetBrainsRefreshClick(IInspectable const&, RoutedEventArgs const&) {
    if (LblMacJetBrainsActionFeedback()) LblMacJetBrainsActionFeedback().Visibility(Visibility::Collapsed);
    RefreshMacIdeBridgeStatusPanels();
}

void MainWindow::OnMacSubwordSandboxPreviewKeyDown(IInspectable const&, KeyRoutedEventArgs const& e) {
    using winrt::Windows::System::VirtualKey;
    const VirtualKey key = e.Key();
    const bool isMove   = (key == VirtualKey::Left || key == VirtualKey::Right);
    const bool isDelete = (key == VirtualKey::Back || key == VirtualKey::Delete);
    if (!isMove && !isDelete) return;

    const bool lAlt     = (GetKeyState(VK_LMENU)    & 0x8000) != 0;
    const bool rAlt     = (GetKeyState(VK_RMENU)    & 0x8000) != 0;
    const bool lCtrl    = (GetKeyState(VK_LCONTROL) & 0x8000) != 0;
    const bool rCtrl    = (GetKeyState(VK_RCONTROL) & 0x8000) != 0;
    const bool capsDown = (GetKeyState(VK_CAPITAL)  & 0x8000) != 0;
    const bool win      = ((GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000) != 0;
    const bool shift    = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    if (win) return;

    const MacInputTriggerKey effTrig = ResolveEffectiveTriggerKey(m_macInputDraft.subwordTrigger);
    bool trigMatches = false;
    switch (effTrig) {
        case MacInputTriggerKey::CapsLock:  trigMatches = (capsDown && !lAlt && !rAlt && !lCtrl && !rCtrl); break;
        case MacInputTriggerKey::LeftAlt:   trigMatches = (lAlt && !rAlt && !lCtrl && !rCtrl && !capsDown); break;
        case MacInputTriggerKey::BothAlt:   trigMatches = ((lAlt || rAlt) && !lCtrl && !rCtrl && !capsDown); break;
        case MacInputTriggerKey::RightAlt:  trigMatches = (rAlt && !lAlt && !lCtrl && !rCtrl && !capsDown); break;
        case MacInputTriggerKey::RightCtrl: trigMatches = (rCtrl && !lCtrl && !lAlt && !rAlt && !capsDown); break;
        case MacInputTriggerKey::CtrlAlt:   trigMatches = ((lCtrl || rCtrl) && (lAlt || rAlt) && !capsDown); break;
        default:                            trigMatches = (capsDown && !lAlt && !rAlt && !lCtrl && !rCtrl); break;
    }
    if (!trigMatches) return;
    if (isDelete && (shift || (key == VirtualKey::Delete && effTrig == MacInputTriggerKey::CtrlAlt))) return;

    auto tb = TxtMacSubwordSandbox();
    if (!tb) return;
    std::wstring text(tb.Text().c_str());
    const size_t selStart = std::min<size_t>(static_cast<size_t>(std::max(0, tb.SelectionStart())), text.size());
    const size_t selLen   = std::min<size_t>(static_cast<size_t>(std::max(0, tb.SelectionLength())), text.size() - selStart);
    const size_t selEnd   = selStart + selLen;

    if (isDelete) {
        const bool forward = (key == VirtualKey::Delete);
        const auto del = ComputeSubwordDeleteRange(text, selStart, selEnd, forward);
        if (del.end > del.start && del.end <= text.size()) {
            text.erase(del.start, del.end - del.start);
            tb.Text(W2H(text));
            tb.SelectionStart(static_cast<int32_t>(del.start));
            tb.SelectionLength(0);
        }
        m_macSandboxAnchor = -1;
        e.Handled(true);
        return;
    }

    const bool moveRight = (key == VirtualKey::Right);
    if (!shift) {
        const size_t caret  = moveRight ? selEnd : selStart;
        const size_t target = ComputeSubwordBoundary(text, caret, moveRight);
        tb.SelectionStart(static_cast<int32_t>(target));
        tb.SelectionLength(0);
        m_macSandboxAnchor = -1;
    } else {
        size_t anchor = selStart;
        if (selLen == 0 || m_macSandboxAnchor < 0 ||
            (static_cast<size_t>(m_macSandboxAnchor) != selStart && static_cast<size_t>(m_macSandboxAnchor) != selEnd)) {
            anchor = selStart;
            m_macSandboxAnchor = static_cast<int>(anchor);
        } else {
            anchor = static_cast<size_t>(m_macSandboxAnchor);
        }
        const size_t activeEnd = (anchor == selStart) ? selEnd : selStart;
        const size_t target    = ComputeSubwordBoundary(text, activeEnd, moveRight);
        const size_t newStart  = std::min(anchor, target);
        const size_t newEnd    = std::max(anchor, target);
        tb.SelectionStart(static_cast<int32_t>(newStart));
        tb.SelectionLength(static_cast<int32_t>(newEnd - newStart));
    }
    e.Handled(true);
}

void MainWindow::OnMacInputSaveApplyClick(IInspectable const&, RoutedEventArgs const&) {
    m_macInputDraft.specialCharsEnabled = ChkMacCharsEnable().IsChecked().Value();
    m_macInputDraft.subwordNavEnabled   = ChkMacSubwordEnable().IsChecked().Value();
    if (ChkMacGoogleDocsPng())       m_macInputDraft.googleDocsPngPaste = ChkMacGoogleDocsPng().IsChecked().Value();
    if (ComboMacGoogleDocsPngSize()) m_macInputDraft.googleDocsPngSize  = ComboIdxToGoogleDocsPngSize(ComboMacGoogleDocsPngSize().SelectedIndex());
    if (ComboMacCharsDeadKeyMode()) {
        m_macInputDraft.specialCharsDeadKeyMode =
            (ComboMacCharsDeadKeyMode().SelectedIndex() == 1)
                ? MacDeadKeyMode::CombineActive
                : MacDeadKeyMode::NoCombine;
    }
    if (ActionSaveMacInput(m_macInputDraft, true)) {
        // Automatically update already-registered VS Code & JetBrains IDE keybindings whenever trigger key changed!
        const MacInputTriggerKey effSubTrig = ResolveEffectiveTriggerKey(m_macInputDraft.subwordTrigger);
        int vscSynced = 0, jbSynced = 0;
        std::wstring vscNames, jbNames;
        if (m_macInputDraft.subwordVsCodeMode == MacSubwordVsCodeMode::AutoHybrid ||
            m_macInputDraft.subwordVsCodeMode == MacSubwordVsCodeMode::KeybindingsBridge) {
            vscSynced = SyncRegisteredVsCodeBridgesForTrigger(effSubTrig, &vscNames);
        }
        if (m_macInputDraft.subwordJetBrainsMode == MacSubwordJetBrainsMode::KeymapBridge) {
            jbSynced = SyncRegisteredJetBrainsBridgesForTrigger(effSubTrig, &jbNames);
        }
        if (vscSynced > 0 && LblMacVsCodeActionFeedback()) {
            LblMacVsCodeActionFeedback().Text(W2H(
                std::wstring(i18n::PickActive5(L"✓ 트리거 키 변경에 맞춰 ", L"✓ Auto-synced keybindings.json in ", L"✓ トリガーキー変更に合わせて ", L"✓ 已根据新触发键自动同步 ", L"✓ 已依據新觸發鍵自動同步 ")) +
                std::to_wstring(vscSynced) +
                i18n::PickActive5(
                    L"개 편집기의 keybindings.json을 자동 동기화했습니다: ",
                    L" editor(s) for new trigger key: ",
                    L" 個のエディターの keybindings.json を自動同期しました: ",
                    L" 个编辑器的 keybindings.json: ",
                    L" 個編輯器的 keybindings.json: ") + vscNames));
            LblMacVsCodeActionFeedback().Visibility(Visibility::Visible);
        }
        if (jbSynced > 0 && LblMacJetBrainsActionFeedback()) {
            LblMacJetBrainsActionFeedback().Text(W2H(
                std::wstring(i18n::PickActive5(L"✓ 트리거 키 변경에 맞춰 ", L"✓ Auto-synced keymap in ", L"✓ トリガーキー変更に合わせて ", L"✓ 已根据新触发键自动同步 ", L"✓ 已依據新觸發鍵自動同步 ")) +
                std::to_wstring(jbSynced) +
                i18n::PickActive5(
                    L"개 JetBrains IDE 키맵을 자동 동기화했습니다(IDE 재시작 필요): ",
                    L" JetBrains IDE(s) for new trigger key (restart IDE): ",
                    L" 個の JetBrains IDE キーマップを自動同期しました（IDE 再起動が必要）: ",
                    L" 个 JetBrains IDE 键位（需重启 IDE）: ",
                    L" 個 JetBrains IDE 按鍵配置（需重新啟動 IDE）: ") + jbNames));
            LblMacJetBrainsActionFeedback().Visibility(Visibility::Visible);
        }
        if (vscSynced > 0 || jbSynced > 0) {
            SignalConfigSyncEvent();
        }

        m_macInputDirty = false;
        m_macInputSyncedRev = Backend().macInputRevision;
        UpdateMacInputTabChrome();
        RefreshMacIdeBridgeStatusPanels();
        RefreshMacInputShortcutTilesUi();
        UpdateMacInputSaveStatusLine();
    }
}

// ============================================================================
// Page 1D: System Settings (Shortcut Arrow & UAC Admin Shield Overlays)
// ============================================================================
void MainWindow::PopulateSystemIconCombos() {
    const bool prevSync = m_syncingUi;
    m_syncingUi = true;

    const std::vector<std::wstring> shortcutItems = {
        i18n::Tr("gui.sys.style.default"),
        i18n::Tr("gui.sys.style.hidden"),
        i18n::Tr("gui.sys.style.shortcut.minimal"),
        i18n::Tr("gui.sys.style.shortcut.badge"),
        i18n::Tr("gui.sys.style.shortcut.dot"),
        i18n::Tr("gui.sys.style.custom")
    };
    const std::vector<std::wstring> shieldItems = {
        i18n::Tr("gui.sys.style.default"),
        i18n::Tr("gui.sys.style.hidden"),
        i18n::Tr("gui.sys.style.shield.minimal"),
        i18n::Tr("gui.sys.style.shield.badge"),
        i18n::Tr("gui.sys.style.shield.dot"),
        i18n::Tr("gui.sys.style.custom")
    };

    auto refill = [](ComboBox const& cb, const std::vector<std::wstring>& items, ShellOverlayStyle sel) {
        if (!cb) return;
        cb.Items().Clear();
        for (const auto& s : items) cb.Items().Append(box_value(W2H(s)));
        const int idx = std::clamp(static_cast<int>(sel), 0, static_cast<int>(items.size()) - 1);
        cb.SelectedIndex(idx);
    };

    refill(ComboSysShortcut16(), shortcutItems, m_sysIconsDraft.shortcut.At(ShellIconSizeTier::Small16));
    refill(ComboSysShortcut32(), shortcutItems, m_sysIconsDraft.shortcut.At(ShellIconSizeTier::Medium32));
    refill(ComboSysShortcut48(), shortcutItems, m_sysIconsDraft.shortcut.At(ShellIconSizeTier::Large48));
    refill(ComboSysShortcut96(), shortcutItems, m_sysIconsDraft.shortcut.At(ShellIconSizeTier::ExtraLarge96));

    refill(ComboSysShield16(), shieldItems, m_sysIconsDraft.shield.At(ShellIconSizeTier::Small16));
    refill(ComboSysShield32(), shieldItems, m_sysIconsDraft.shield.At(ShellIconSizeTier::Medium32));
    refill(ComboSysShield48(), shieldItems, m_sysIconsDraft.shield.At(ShellIconSizeTier::Large48));
    refill(ComboSysShield96(), shieldItems, m_sysIconsDraft.shield.At(ShellIconSizeTier::ExtraLarge96));

    m_syncingUi = prevSync;
}

void MainWindow::SyncSystemIconsFromBackend(bool forceResetDraft) {
    if (!forceResetDraft && m_sysIconsDirty && m_sysIconsSyncedRev == Backend().systemIconRevision) {
        return;
    }
    m_sysIconsDraft = Backend().systemIconSettings;
    m_sysIconsSyncedRev = Backend().systemIconRevision;
    m_sysIconsDirty = false;

    const bool prevSync = m_syncingUi;
    m_syncingUi = true;
    auto setIdx = [](ComboBox const& cb, ShellOverlayStyle st) {
        if (!cb || cb.Items().Size() == 0) return;
        const int idx = std::clamp(static_cast<int>(st), 0, static_cast<int>(cb.Items().Size()) - 1);
        cb.SelectedIndex(idx);
    };
    setIdx(ComboSysShortcut16(), m_sysIconsDraft.shortcut.At(ShellIconSizeTier::Small16));
    setIdx(ComboSysShortcut32(), m_sysIconsDraft.shortcut.At(ShellIconSizeTier::Medium32));
    setIdx(ComboSysShortcut48(), m_sysIconsDraft.shortcut.At(ShellIconSizeTier::Large48));
    setIdx(ComboSysShortcut96(), m_sysIconsDraft.shortcut.At(ShellIconSizeTier::ExtraLarge96));
    if (TxtSysShortcutCustomIco()) TxtSysShortcutCustomIco().Text(W2H(m_sysIconsDraft.shortcut.customIcoPath));
    if (PanelSysShortcutCustomIco()) {
        PanelSysShortcutCustomIco().Visibility(m_sysIconsDraft.shortcut.HasAnyCustomIco() ? Visibility::Visible : Visibility::Collapsed);
    }

    setIdx(ComboSysShield16(), m_sysIconsDraft.shield.At(ShellIconSizeTier::Small16));
    setIdx(ComboSysShield32(), m_sysIconsDraft.shield.At(ShellIconSizeTier::Medium32));
    setIdx(ComboSysShield48(), m_sysIconsDraft.shield.At(ShellIconSizeTier::Large48));
    setIdx(ComboSysShield96(), m_sysIconsDraft.shield.At(ShellIconSizeTier::ExtraLarge96));
    if (TxtSysShieldCustomIco()) TxtSysShieldCustomIco().Text(W2H(m_sysIconsDraft.shield.customIcoPath));
    if (PanelSysShieldCustomIco()) {
        PanelSysShieldCustomIco().Visibility(m_sysIconsDraft.shield.HasAnyCustomIco() ? Visibility::Visible : Visibility::Collapsed);
    }
    m_syncingUi = prevSync;
}

void MainWindow::RefreshSystemIconPreviews() {
    const bool dark = Backend().uiDarkMode;
    auto paintPreview = [&](Image const& img, ShellOverlayKind kind, ShellOverlayStyle style,
                            int iconPx, int canvasPx, const std::wstring& customIco) {
        if (!img) return;
        std::vector<uint8_t> bgra;
        RenderShellOverlayPreviewBGRA(kind, style, iconPx, canvasPx, dark, bgra, customIco);
        if (bgra.size() != static_cast<size_t>(canvasPx) * static_cast<size_t>(canvasPx) * 4u) return;

        WriteableBitmap bmp(canvasPx, canvasPx);
        auto buf = bmp.PixelBuffer();
        if (auto access = buf.try_as<::Windows::Storage::Streams::IBufferByteAccess>()) {
            uint8_t* dst = nullptr;
            if (SUCCEEDED(access->Buffer(&dst)) && dst) {
                std::memcpy(dst, bgra.data(), bgra.size());
                bmp.Invalidate();
                img.Source(bmp);
            }
        }
    };

    paintPreview(ImgSysPrevShortcut16(), ShellOverlayKind::ShortcutArrow, m_sysIconsDraft.shortcut.At(ShellIconSizeTier::Small16),      16, 40, m_sysIconsDraft.shortcut.customIcoPath);
    paintPreview(ImgSysPrevShortcut32(), ShellOverlayKind::ShortcutArrow, m_sysIconsDraft.shortcut.At(ShellIconSizeTier::Medium32),     32, 64, m_sysIconsDraft.shortcut.customIcoPath);
    paintPreview(ImgSysPrevShortcut48(), ShellOverlayKind::ShortcutArrow, m_sysIconsDraft.shortcut.At(ShellIconSizeTier::Large48),      48, 96, m_sysIconsDraft.shortcut.customIcoPath);
    paintPreview(ImgSysPrevShortcut96(), ShellOverlayKind::ShortcutArrow, m_sysIconsDraft.shortcut.At(ShellIconSizeTier::ExtraLarge96), 96, 128, m_sysIconsDraft.shortcut.customIcoPath);

    paintPreview(ImgSysPrevShield16(), ShellOverlayKind::UacShield, m_sysIconsDraft.shield.At(ShellIconSizeTier::Small16),      16, 40, m_sysIconsDraft.shield.customIcoPath);
    paintPreview(ImgSysPrevShield32(), ShellOverlayKind::UacShield, m_sysIconsDraft.shield.At(ShellIconSizeTier::Medium32),     32, 64, m_sysIconsDraft.shield.customIcoPath);
    paintPreview(ImgSysPrevShield48(), ShellOverlayKind::UacShield, m_sysIconsDraft.shield.At(ShellIconSizeTier::Large48),      48, 96, m_sysIconsDraft.shield.customIcoPath);
    paintPreview(ImgSysPrevShield96(), ShellOverlayKind::UacShield, m_sysIconsDraft.shield.At(ShellIconSizeTier::ExtraLarge96), 96, 128, m_sysIconsDraft.shield.customIcoPath);
}

void MainWindow::UpdateSystemIconsStatusLine(const std::wstring& customMsg) {
    if (!LblSysSaveStatus()) return;
    if (!customMsg.empty()) {
        LblSysSaveStatus().Text(W2H(customMsg));
        return;
    }
    LblSysSaveStatus().Text(W2H(i18n::Tr(m_sysIconsDirty ? "gui.sys.status.dirty" : "gui.sys.status.clean")));
}

std::wstring MainWindow::BrowseForIcoFilePath() {
    wchar_t fileBuf[MAX_PATH * 2]{};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = m_hwnd;
    ofn.lpstrFilter = L"Icon Files (*.ico)\0*.ico\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile   = fileBuf;
    ofn.nMaxFile    = static_cast<DWORD>(_countof(fileBuf));
    ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&ofn)) {
        return std::wstring(fileBuf);
    }
    return {};
}

void MainWindow::OnSysShortcutQuickPresetClick(IInspectable const& sender, RoutedEventArgs const&) {
    auto btn = sender.try_as<Button>();
    if (!btn) return;
    auto tagStr = unbox_value_or<hstring>(btn.Tag(), L"0");
    const ShellOverlayStyle st = ClampShellOverlayStyle(static_cast<uint32_t>(wcstoul(tagStr.c_str(), nullptr, 10)));
    m_sysIconsDraft.shortcut.SetAll(st);
    m_sysIconsDirty = true;

    const bool prevSync = m_syncingUi;
    m_syncingUi = true;
    const int idx = static_cast<int>(st);
    if (ComboSysShortcut16()) ComboSysShortcut16().SelectedIndex(idx);
    if (ComboSysShortcut32()) ComboSysShortcut32().SelectedIndex(idx);
    if (ComboSysShortcut48()) ComboSysShortcut48().SelectedIndex(idx);
    if (ComboSysShortcut96()) ComboSysShortcut96().SelectedIndex(idx);
    if (PanelSysShortcutCustomIco()) {
        PanelSysShortcutCustomIco().Visibility(m_sysIconsDraft.shortcut.HasAnyCustomIco() ? Visibility::Visible : Visibility::Collapsed);
    }
    m_syncingUi = prevSync;

    RefreshSystemIconPreviews();
    UpdateSystemIconsStatusLine();
}

void MainWindow::OnSysShortcutSizeChanged(IInspectable const& sender, SelectionChangedEventArgs const&) {
    if (m_syncingUi) return;
    auto cb = sender.try_as<ComboBox>();
    if (!cb || cb.SelectedIndex() < 0) return;
    auto tagStr = unbox_value_or<hstring>(cb.Tag(), L"0");
    const uint32_t tierIdx = std::min<uint32_t>(static_cast<uint32_t>(wcstoul(tagStr.c_str(), nullptr, 10)), 3u);
    m_sysIconsDraft.shortcut.styles[tierIdx] = ClampShellOverlayStyle(static_cast<uint32_t>(cb.SelectedIndex()));
    m_sysIconsDirty = true;
    if (PanelSysShortcutCustomIco()) {
        PanelSysShortcutCustomIco().Visibility(m_sysIconsDraft.shortcut.HasAnyCustomIco() ? Visibility::Visible : Visibility::Collapsed);
    }
    RefreshSystemIconPreviews();
    UpdateSystemIconsStatusLine();
}

void MainWindow::OnSysShortcutCustomIcoChanged(IInspectable const&, TextChangedEventArgs const&) {
    if (m_syncingUi || !TxtSysShortcutCustomIco()) return;
    m_sysIconsDraft.shortcut.customIcoPath = std::wstring(TxtSysShortcutCustomIco().Text().c_str());
    m_sysIconsDirty = true;
    RefreshSystemIconPreviews();
    UpdateSystemIconsStatusLine();
}

void MainWindow::OnSysShortcutBrowseIcoClick(IInspectable const&, RoutedEventArgs const&) {
    const std::wstring picked = BrowseForIcoFilePath();
    if (!picked.empty() && TxtSysShortcutCustomIco()) {
        TxtSysShortcutCustomIco().Text(W2H(picked));
    }
}

void MainWindow::OnSysShieldQuickPresetClick(IInspectable const& sender, RoutedEventArgs const&) {
    auto btn = sender.try_as<Button>();
    if (!btn) return;
    auto tagStr = unbox_value_or<hstring>(btn.Tag(), L"0");
    const ShellOverlayStyle st = ClampShellOverlayStyle(static_cast<uint32_t>(wcstoul(tagStr.c_str(), nullptr, 10)));
    m_sysIconsDraft.shield.SetAll(st);
    m_sysIconsDirty = true;

    const bool prevSync = m_syncingUi;
    m_syncingUi = true;
    const int idx = static_cast<int>(st);
    if (ComboSysShield16()) ComboSysShield16().SelectedIndex(idx);
    if (ComboSysShield32()) ComboSysShield32().SelectedIndex(idx);
    if (ComboSysShield48()) ComboSysShield48().SelectedIndex(idx);
    if (ComboSysShield96()) ComboSysShield96().SelectedIndex(idx);
    if (PanelSysShieldCustomIco()) {
        PanelSysShieldCustomIco().Visibility(m_sysIconsDraft.shield.HasAnyCustomIco() ? Visibility::Visible : Visibility::Collapsed);
    }
    m_syncingUi = prevSync;

    RefreshSystemIconPreviews();
    UpdateSystemIconsStatusLine();
}

void MainWindow::OnSysShieldSizeChanged(IInspectable const& sender, SelectionChangedEventArgs const&) {
    if (m_syncingUi) return;
    auto cb = sender.try_as<ComboBox>();
    if (!cb || cb.SelectedIndex() < 0) return;
    auto tagStr = unbox_value_or<hstring>(cb.Tag(), L"0");
    const uint32_t tierIdx = std::min<uint32_t>(static_cast<uint32_t>(wcstoul(tagStr.c_str(), nullptr, 10)), 3u);
    m_sysIconsDraft.shield.styles[tierIdx] = ClampShellOverlayStyle(static_cast<uint32_t>(cb.SelectedIndex()));
    m_sysIconsDirty = true;
    if (PanelSysShieldCustomIco()) {
        PanelSysShieldCustomIco().Visibility(m_sysIconsDraft.shield.HasAnyCustomIco() ? Visibility::Visible : Visibility::Collapsed);
    }
    RefreshSystemIconPreviews();
    UpdateSystemIconsStatusLine();
}

void MainWindow::OnSysShieldCustomIcoChanged(IInspectable const&, TextChangedEventArgs const&) {
    if (m_syncingUi || !TxtSysShieldCustomIco()) return;
    m_sysIconsDraft.shield.customIcoPath = std::wstring(TxtSysShieldCustomIco().Text().c_str());
    m_sysIconsDirty = true;
    RefreshSystemIconPreviews();
    UpdateSystemIconsStatusLine();
}

void MainWindow::OnSysShieldBrowseIcoClick(IInspectable const&, RoutedEventArgs const&) {
    const std::wstring picked = BrowseForIcoFilePath();
    if (!picked.empty() && TxtSysShieldCustomIco()) {
        TxtSysShieldCustomIco().Text(W2H(picked));
    }
}

void MainWindow::ExecuteSystemIconsApply(bool restartExplorer, bool resetToDefault) {
    if (m_sysIconsBusy) return;
    m_sysIconsBusy = true;

    if (BtnSysSaveApply())       BtnSysSaveApply().IsEnabled(false);
    if (BtnSysApplyRestartExp()) BtnSysApplyRestartExp().IsEnabled(false);
    if (BtnSysResetDefault())    BtnSysResetDefault().IsEnabled(false);

    if (restartExplorer) {
        UpdateSystemIconsStatusLine(i18n::Tr("gui.sys.status.restarting"));
    }

    const SystemIconSettings toApply = resetToDefault ? SystemIconSettings{} : m_sysIconsDraft;
    auto dq = m_dispatcher;
    std::thread([this, dq, toApply, restartExplorer, resetToDefault]() {
        const ShellIconApplyResult ar = resetToDefault
            ? ActionResetSystemIcons(restartExplorer, true)
            : ActionSaveSystemIcons(toApply, restartExplorer, true);

        if (dq) {
            dq.TryEnqueue([this, ar, resetToDefault]() {
                m_sysIconsBusy = false;
                if (BtnSysSaveApply())       BtnSysSaveApply().IsEnabled(true);
                if (BtnSysApplyRestartExp()) BtnSysApplyRestartExp().IsEnabled(true);
                if (BtnSysResetDefault())    BtnSysResetDefault().IsEnabled(true);

                if (ar.needsAdmin) {
                    UpdateSystemIconsStatusLine(i18n::Tr("gui.sys.status.need_admin"));
                } else if (ar.icoWriteFailed) {
                    UpdateSystemIconsStatusLine(i18n::Tr("gui.sys.status.failed"));
                } else {
                    m_sysIconsDirty = false;
                    m_sysIconsSyncedRev = Backend().systemIconRevision;
                    if (resetToDefault) {
                        SyncSystemIconsFromBackend(true);
                        RefreshSystemIconPreviews();
                    }
                    if (ar.explorerRestarted) {
                        UpdateSystemIconsStatusLine(i18n::Tr("gui.sys.status.applied_restarted"));
                    } else if (resetToDefault) {
                        UpdateSystemIconsStatusLine(i18n::Tr("gui.sys.status.reset"));
                    } else {
                        UpdateSystemIconsStatusLine(i18n::Tr("gui.sys.status.applied"));
                    }
                }
            });
        }
    }).detach();
}

void MainWindow::OnSysSaveApplyClick(IInspectable const&, RoutedEventArgs const&) {
    ExecuteSystemIconsApply(/*restartExplorer=*/false, /*resetToDefault=*/false);
}

void MainWindow::OnSysApplyRestartExpClick(IInspectable const&, RoutedEventArgs const&) {
    ExecuteSystemIconsApply(/*restartExplorer=*/true, /*resetToDefault=*/false);
}

void MainWindow::OnSysResetDefaultClick(IInspectable const&, RoutedEventArgs const&) {
    ExecuteSystemIconsApply(/*restartExplorer=*/false, /*resetToDefault=*/true);
}

// ============================================================================
// Rendering / Compatibility Sub-Tabs & Rendering Exclusion List Manager
// ============================================================================

static std::wstring BuiltInExclusionCategoryText(BuiltInExclusionCategory cat) {
    switch (cat) {
        case BuiltInExclusionCategory::SystemCore:           return i18n::Tr("gui.compat.cat.system");
        case BuiltInExclusionCategory::SecurityAndAntiCheat: return i18n::Tr("gui.compat.cat.security");
        case BuiltInExclusionCategory::GpuDaemon:            return i18n::Tr("gui.compat.cat.gpu");
        case BuiltInExclusionCategory::CliAndBackground:     return i18n::Tr("gui.compat.cat.cli");
        case BuiltInExclusionCategory::SaeotInternal:        return i18n::Tr("gui.compat.cat.saeot");
        default:                                             return i18n::Tr("gui.compat.cat.system");
    }
}

static const wchar_t* BuiltInExclusionCategoryTone(BuiltInExclusionCategory cat) noexcept {
    switch (cat) {
        case BuiltInExclusionCategory::SecurityAndAntiCheat: return L"Amber";
        case BuiltInExclusionCategory::GpuDaemon:            return L"Blue";
        case BuiltInExclusionCategory::SaeotInternal:        return L"Emerald";
        default:                                             return L"Slate";
    }
}

static std::wstring ToLowerCompat(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
    return s;
}

void MainWindow::SelectRenderingSubTab(int tabIdx) {
    DismissAllOpenDropdowns();
    m_renderingActiveTab = (tabIdx == 1) ? 1 : 0;
    if (PanelRendMainTab())   PanelRendMainTab().Visibility  (m_renderingActiveTab == 0 ? Visibility::Visible : Visibility::Collapsed);
    if (PanelRendCompatTab()) PanelRendCompatTab().Visibility(m_renderingActiveTab == 1 ? Visibility::Visible : Visibility::Collapsed);
    if (BottomActionBar())    BottomActionBar().Visibility   (m_renderingActiveTab == 0 ? Visibility::Visible : Visibility::Collapsed);
    UpdateRenderingTabChrome();
    if (m_renderingActiveTab == 0) {
        RefreshLivePreviewBitmap(false);
    } else {
        ReloadUserExclusionsFromDisk(false);
        SyncCompatExclusionsFromBackend(false);
        EnsureCompatBuiltInListBuilt(false);
        ApplyCompatSearchFilter();
    }
    ScheduleScrollDepthShadowUpdate();
}

void MainWindow::UpdateRenderingTabChrome() {
    const bool dark = Backend().uiDarkMode;
    const auto& pal = GetCurrentThemePalette(dark);
    const ToneBrushes blueTb  = GetToneBrushes(L"Blue", dark);
    const ToneBrushes amberTb = GetToneBrushes(L"Amber", dark);
    const ToneBrushes slateTb = GetToneBrushes(L"Slate", dark);
    const SolidColorBrush pageBg        = MakeBrushRgb(pal.surface.cardBg);
    const SolidColorBrush pageBorder    = MakeBrushRgb(pal.surface.cardBorder);
    const SolidColorBrush stripBg       = MakeBrushRgb(pal.surface.tabStripBg);
    const SolidColorBrush hoverBg       = MakeBrushRgb(pal.surface.tabHoverBg);
    const SolidColorBrush activeFg      = dark ? MakeBrush(248, 250, 252)  : MakeBrush(15, 23, 42);
    const SolidColorBrush hoverFg       = dark ? MakeBrush(226, 232, 240)  : MakeBrush(51, 65, 85);
    const SolidColorBrush mutedFg       = MakeBrushRgb(pal.surface.mutedText);
    const SolidColorBrush sepBrush      = MakeBrushRgb(pal.surface.cardBorder);
    const SolidColorBrush transparentBr = SolidColorBrush(winrt::Microsoft::UI::Colors::Transparent());

    if (RenderingTabStripBg()) {
        RenderingTabStripBg().Background(stripBg);
        RenderingTabStripBg().BorderBrush(pageBorder);
    }
    if (RenderingTabStripHairline()) {
        RenderingTabStripHairline().Background(pageBorder);
    }
    if (RenderingConnectedPageFrame()) {
        RenderingConnectedPageFrame().Background(pageBg);
        RenderingConnectedPageFrame().BorderBrush(pageBorder);
    }

    auto styleTab = [&](Border const& tab, FontIcon const& icon,
                        TextBlock const& lbl, int idx, const ToneBrushes& tone) {
        if (!tab) return;
        const bool active  = (m_renderingActiveTab == idx);
        const bool hovered = (!active && m_renderingHoveredTab == idx);
        if (active) {
            tab.Background(pageBg);
            tab.BorderBrush(pageBorder);
            tab.CornerRadius({ 9, 9, 0, 0 });
            tab.Margin({ 0, 0, 0, 0 });
            Canvas::SetZIndex(tab, 3);
            if (icon) icon.Foreground(tone.title);
            if (lbl) {
                lbl.Foreground(activeFg);
                lbl.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
            }
        } else {
            tab.Background(hovered ? hoverBg : transparentBr);
            tab.BorderBrush(transparentBr);
            tab.CornerRadius({ 8, 8, 0, 0 });
            tab.Margin({ 2, 3, 2, 1 });
            Canvas::SetZIndex(tab, 0);
            if (icon) icon.Foreground(hovered ? hoverFg : mutedFg);
            if (lbl) {
                lbl.Foreground(hovered ? hoverFg : mutedFg);
                lbl.FontWeight(winrt::Windows::UI::Text::FontWeights::Normal());
            }
        }
    };

    styleTab(TabRendMain(),   IconTabRendMain(),   LblRendTabMain(),   0, blueTb);
    styleTab(TabRendCompat(), IconTabRendCompat(), LblRendTabCompat(), 1, amberTb);

    if (SepRendTab01()) {
        SepRendTab01().Background(sepBrush);
        SepRendTab01().Opacity(0.0); // Two tabs: one of them is always active
    }
    if (BadgeRendCompatCount() && LblRendCompatCount()) {
        BadgeRendCompatCount().Background(amberTb.bg);
        BadgeRendCompatCount().BorderBrush(amberTb.border);
        LblRendCompatCount().Foreground(amberTb.title);
    }
    if (BadgeCompatBuiltInReadOnly() && LblCompatBuiltInReadOnly()) {
        BadgeCompatBuiltInReadOnly().Background(slateTb.bg);
        BadgeCompatBuiltInReadOnly().BorderBrush(slateTb.border);
        LblCompatBuiltInReadOnly().Foreground(slateTb.title);
    }
}

void MainWindow::OnRendTabMainClick(IInspectable const&, RoutedEventArgs const&) {
    if (m_renderingActiveTab != 0) SelectRenderingSubTab(0);
}

void MainWindow::OnRendTabCompatClick(IInspectable const&, RoutedEventArgs const&) {
    if (m_renderingActiveTab != 1) SelectRenderingSubTab(1);
}

void MainWindow::OnRendTabBorderTapped(IInspectable const& sender, TappedRoutedEventArgs const& e) {
    if (e.Handled()) return;
    if (auto b = sender.try_as<FrameworkElement>()) {
        if (auto tag = b.Tag().try_as<hstring>()) {
            SelectRenderingSubTab(_wtoi(tag->c_str()));
        }
    }
}

void MainWindow::OnRendTabPointerEntered(IInspectable const& sender, PointerRoutedEventArgs const&) {
    if (auto b = sender.try_as<FrameworkElement>()) {
        if (auto tag = b.Tag().try_as<hstring>()) {
            const int idx = _wtoi(tag->c_str());
            if (m_renderingHoveredTab != idx) {
                m_renderingHoveredTab = idx;
                UpdateRenderingTabChrome();
            }
        }
    }
}

void MainWindow::OnRendTabPointerExited(IInspectable const& sender, PointerRoutedEventArgs const&) {
    if (auto b = sender.try_as<FrameworkElement>()) {
        if (auto tag = b.Tag().try_as<hstring>()) {
            if (m_renderingHoveredTab == _wtoi(tag->c_str())) {
                m_renderingHoveredTab = -1;
                UpdateRenderingTabChrome();
            }
        }
    }
}

void MainWindow::SyncCompatExclusionsFromBackend(bool forceRebuild) {
    const uint64_t rev = Backend().exclusionsRevision;
    if (!forceRebuild && rev == m_compatSyncedRev) {
        return;
    }
    m_compatSyncedRev = rev;
    m_compatUserEntries = Backend().userExclusionEntries;
    UpdateCompatSummaryAndBadge();
    if (m_currentPage == UiNavPage::Rendering && m_renderingActiveTab == 1) {
        RebuildCompatUserList();
        ApplyCompatSearchFilter();
    }
}

void MainWindow::UpdateCompatSummaryAndBadge() {
    size_t activeUserCount = 0;
    for (const auto& e : m_compatUserEntries) {
        if (e.enabled) ++activeUserCount;
    }
    const size_t totalUser = m_compatUserEntries.size();
    const size_t totalBuiltIn = GetBuiltInExclusionEntries().size();

    if (BadgeRendCompatCount() && LblRendCompatCount()) {
        if (activeUserCount > 0) {
            LblRendCompatCount().Text(W2H(std::to_wstring(activeUserCount)));
            BadgeRendCompatCount().Visibility(Visibility::Visible);
        } else {
            BadgeRendCompatCount().Visibility(Visibility::Collapsed);
        }
    }
    if (LblCompatCountSummary()) {
        LblCompatCountSummary().Text(W2H(i18n::TrFmt(
            "gui.compat.summary_fmt", totalUser, activeUserCount, totalBuiltIn)));
    }
}

void MainWindow::ShowCompatFeedback(const std::wstring& msg, const wchar_t* tone) {
    if (!BorderCompatFeedback() || !LblCompatFeedback()) return;
    if (msg.empty()) {
        BorderCompatFeedback().Visibility(Visibility::Collapsed);
        return;
    }
    const ToneBrushes tb = GetToneBrushes(tone ? tone : L"Blue", Backend().uiDarkMode);
    BorderCompatFeedback().Background(tb.bg);
    BorderCompatFeedback().BorderBrush(tb.border);
    LblCompatFeedback().Foreground(tb.title);
    LblCompatFeedback().Text(W2H(msg));
    BorderCompatFeedback().Visibility(Visibility::Visible);
}

void MainWindow::RebuildCompatUserList() {
    if (!PanelCompatUserList()) return;
    PanelCompatUserList().Children().Clear();

    const bool dark = Backend().uiDarkMode;
    const ToneBrushes emeraldTb = GetToneBrushes(L"Emerald", dark);
    const ToneBrushes slateTb   = GetToneBrushes(L"Slate", dark);
    const SolidColorBrush rowBg      = dark ? MakeBrush(42, 45, 52)    : MakeBrush(255, 255, 255);
    const SolidColorBrush rowOffBg   = dark ? MakeBrush(32, 34, 40)    : MakeBrush(245, 247, 250);
    const SolidColorBrush rowBorder  = dark ? MakeBrush(62, 66, 76)    : MakeBrush(226, 232, 240);
    const SolidColorBrush fgActive   = dark ? MakeBrush(244, 246, 250) : MakeBrush(15, 23, 42);
    const SolidColorBrush fgMuted    = dark ? MakeBrush(148, 163, 184) : MakeBrush(100, 116, 139);

    const auto& compatPal = GetCurrentThemePalette(dark);
    const SolidColorBrush noteBgOn     = MakeBrushRgb(compatPal.commentBg);
    const SolidColorBrush noteBdOn     = MakeBrushRgb(compatPal.commentBorder);
    const SolidColorBrush noteIconOn   = MakeBrushRgb(compatPal.commentIcon);
    const SolidColorBrush noteTextOn   = dark ? MakeBrush(235, 238, 245) : MakeBrush(51, 65, 85);
    const SolidColorBrush noteBgOff    = dark ? MakeBrush(42, 46, 56, 180)   : MakeBrush(241, 245, 249);
    const SolidColorBrush noteBdOff    = dark ? MakeBrush(71, 78, 94, 150)   : MakeBrush(203, 213, 225);

    const std::wstring query = TxtCompatSearch()
        ? ToLowerCompat(std::wstring(TxtCompatSearch().Text().c_str()))
        : std::wstring{};

    size_t visibleUserRows = 0;
    for (size_t i = 0; i < m_compatUserEntries.size(); ++i) {
        const auto& entry = m_compatUserEntries[i];
        if (!query.empty()) {
            const bool matchName = (entry.processName.find(query) != std::wstring::npos);
            const bool matchNote = (!entry.comment.empty() && ToLowerCompat(entry.comment).find(query) != std::wstring::npos);
            if (!matchName && !matchNote) {
                continue;
            }
        }
        ++visibleUserRows;

        Border row;
        row.CornerRadius({ 7, 7, 7, 7 });
        row.Padding({ 10, 7, 10, 7 });
        row.BorderThickness({ 1, 1, 1, 1 });
        row.Background(entry.enabled ? rowBg : rowOffBg);
        row.BorderBrush(rowBorder);

        Grid g;
        g.ColumnSpacing(10);
        ColumnDefinition c0, c1, c2;
        c0.Width(GridLength{ 1.0, GridUnitType::Auto });
        c1.Width(GridLength{ 1.0, GridUnitType::Star });
        c2.Width(GridLength{ 1.0, GridUnitType::Auto });
        g.ColumnDefinitions().Append(c0);
        g.ColumnDefinitions().Append(c1);
        g.ColumnDefinitions().Append(c2);

        // Far left: Enable/Disable ToggleSwitch (keeps item in list while toggling exclusion!)
        ToggleSwitch ts;
        ts.IsOn(entry.enabled);
        ts.MinWidth(0);
        ts.Padding({ 0, 0, 0, 0 });
        ts.OnContent(box_value(hstring(L"")));
        ts.OffContent(box_value(hstring(L"")));
        ts.VerticalAlignment(VerticalAlignment::Center);
        ToolTipService::SetToolTip(ts, box_value(W2H(i18n::Tr("gui.compat.toggle_tip"))));
        const std::wstring procCopy = entry.processName;
        ts.Toggled([this, procCopy](IInspectable const& s, RoutedEventArgs const&) {
            if (m_syncingUi) return;
            auto sw = s.try_as<ToggleSwitch>();
            if (!sw) return;
            const bool newVal = sw.IsOn();
            bool changed = false;
            for (auto& item : m_compatUserEntries) {
                if (item.processName == procCopy) {
                    if (item.enabled != newVal) {
                        item.enabled = newVal;
                        changed = true;
                    }
                    break;
                }
            }
            if (changed) {
                ActionSaveUserExclusions(m_compatUserEntries);
                m_compatSyncedRev = Backend().exclusionsRevision;
                UpdateCompatSummaryAndBadge();
                RebuildCompatUserList();
                ApplyCompatSearchFilter();
                ShowCompatFeedback(
                    i18n::TrFmt(newVal ? "gui.compat.msg.enabled" : "gui.compat.msg.disabled", procCopy.c_str()),
                    newVal ? L"Emerald" : L"Slate");
            }
        });
        Grid::SetColumn(ts, 0);
        g.Children().Append(ts);

        // Center: Process name + Active/Inactive status badge (+ optional styled comment chip)
        StackPanel centerStack;
        centerStack.Spacing(5);
        centerStack.VerticalAlignment(VerticalAlignment::Center);

        winrt::SaeotWinUI::WrapPanel mid;
        mid.HorizontalSpacing(8);
        mid.VerticalSpacing(4);
        mid.VerticalAlignment(VerticalAlignment::Center);

        TextBlock tbName;
        tbName.Text(W2H(entry.processName));
        tbName.FontFamily(winrt::Microsoft::UI::Xaml::Media::FontFamily(L"Consolas"));
        tbName.FontSize(13);
        tbName.FontWeight(entry.enabled ? winrt::Windows::UI::Text::FontWeights::SemiBold()
                                        : winrt::Windows::UI::Text::FontWeights::Normal());
        tbName.Foreground(entry.enabled ? fgActive : fgMuted);
        tbName.VerticalAlignment(VerticalAlignment::Center);
        tbName.TextTrimming(TextTrimming::CharacterEllipsis);
        mid.Children().Append(tbName);

        Border statusPill;
        statusPill.CornerRadius({ 5, 5, 5, 5 });
        statusPill.Padding({ 7, 2, 7, 2 });
        statusPill.BorderThickness({ 1, 1, 1, 1 });
        const ToneBrushes& stTb = entry.enabled ? emeraldTb : slateTb;
        statusPill.Background(stTb.bg);
        statusPill.BorderBrush(stTb.border);
        statusPill.VerticalAlignment(VerticalAlignment::Center);
        TextBlock tbSt;
        tbSt.Text(W2H(i18n::Tr(entry.enabled ? "gui.compat.state.active" : "gui.compat.state.inactive")));
        tbSt.FontSize(10.5);
        tbSt.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        tbSt.Foreground(stTb.title);
        statusPill.Child(tbSt);
        mid.Children().Append(statusPill);

        centerStack.Children().Append(mid);

        if (!entry.comment.empty()) {
            Border notePill;
            notePill.CornerRadius({ 6, 6, 6, 6 });
            notePill.Padding({ 8, 3, 9, 4 });
            notePill.BorderThickness({ 1, 1, 1, 1 });
            notePill.Background(entry.enabled ? noteBgOn : noteBgOff);
            notePill.BorderBrush(entry.enabled ? noteBdOn : noteBdOff);
            notePill.HorizontalAlignment(HorizontalAlignment::Left);
            ToolTipService::SetToolTip(notePill, box_value(W2H(entry.comment)));

            Grid noteGrid;
            noteGrid.ColumnSpacing(6);
            ColumnDefinition nc0, nc1;
            nc0.Width(GridLength{ 1.0, GridUnitType::Auto });
            nc1.Width(GridLength{ 1.0, GridUnitType::Star });
            noteGrid.ColumnDefinitions().Append(nc0);
            noteGrid.ColumnDefinitions().Append(nc1);

            FontIcon noteIcon;
            noteIcon.Glyph(L"\uE90A");
            noteIcon.FontSize(11);
            noteIcon.Foreground(entry.enabled ? noteIconOn : fgMuted);
            noteIcon.VerticalAlignment(VerticalAlignment::Top);
            noteIcon.Margin({ 0, 2, 0, 0 });
            Grid::SetColumn(noteIcon, 0);
            noteGrid.Children().Append(noteIcon);

            TextBlock tbNote;
            tbNote.Text(W2H(entry.comment));
            tbNote.FontSize(11.5);
            tbNote.TextWrapping(TextWrapping::Wrap);
            tbNote.Foreground(entry.enabled ? noteTextOn : fgMuted);
            tbNote.VerticalAlignment(VerticalAlignment::Center);
            Grid::SetColumn(tbNote, 1);
            noteGrid.Children().Append(tbNote);

            notePill.Child(noteGrid);
            centerStack.Children().Append(notePill);
        }

        Grid::SetColumn(centerStack, 1);
        g.Children().Append(centerStack);

        // Far right: Remove button
        Button btnRem;
        btnRem.Content(box_value(W2H(i18n::Tr("gui.compat.btn.remove"))));
        btnRem.Padding({ 11, 4, 11, 4 });
        btnRem.MinHeight(28);
        btnRem.FontSize(12);
        btnRem.VerticalAlignment(VerticalAlignment::Center);
        btnRem.Click([this, procCopy](IInspectable const&, RoutedEventArgs const&) {
            auto it = std::remove_if(m_compatUserEntries.begin(), m_compatUserEntries.end(),
                [&](const UserExclusionEntry& e) { return e.processName == procCopy; });
            if (it != m_compatUserEntries.end()) {
                m_compatUserEntries.erase(it, m_compatUserEntries.end());
                ActionSaveUserExclusions(m_compatUserEntries);
                m_compatSyncedRev = Backend().exclusionsRevision;
                UpdateCompatSummaryAndBadge();
                RebuildCompatUserList();
                ApplyCompatSearchFilter();
                ShowCompatFeedback(
                    i18n::TrFmt("gui.compat.msg.removed", procCopy.c_str()),
                    L"Slate");
            }
        });
        Grid::SetColumn(btnRem, 2);
        g.Children().Append(btnRem);

        row.Child(g);
        PanelCompatUserList().Children().Append(row);
    }

    if (BorderCompatUserEmpty()) {
        const bool showEmpty = m_compatUserEntries.empty();
        BorderCompatUserEmpty().Visibility(showEmpty ? Visibility::Visible : Visibility::Collapsed);
    }
    if (PanelCompatUserList()) {
        PanelCompatUserList().Visibility(visibleUserRows > 0 ? Visibility::Visible : Visibility::Collapsed);
    }
}

void MainWindow::EnsureCompatBuiltInListBuilt(bool forceRebuild) {
    if (!PanelCompatBuiltInList()) return;
    if (m_compatBuiltInBuilt && !forceRebuild) return;

    PanelCompatBuiltInList().Children().Clear();
    m_compatBuiltInRows.clear();

    const bool dark = Backend().uiDarkMode;
    const SolidColorBrush rowBg      = dark ? MakeBrush(34, 36, 42)    : MakeBrush(248, 250, 252);
    const SolidColorBrush rowBorder  = dark ? MakeBrush(54, 58, 68)    : MakeBrush(226, 232, 240);
    const SolidColorBrush fgName     = dark ? MakeBrush(214, 222, 235) : MakeBrush(51, 65, 85);
    const SolidColorBrush fgMuted    = dark ? MakeBrush(148, 163, 184) : MakeBrush(100, 116, 139);
    const std::wstring lockedLabel   = i18n::Tr("gui.compat.locked_label");
    const std::wstring lockedTip     = i18n::Tr("gui.compat.locked_tip");

    const auto& catalog = GetBuiltInExclusionEntries();
    m_compatBuiltInRows.reserve(catalog.size());

    for (const auto& entry : catalog) {
        const std::wstring catText = BuiltInExclusionCategoryText(entry.category);
        const ToneBrushes catTb = GetToneBrushes(BuiltInExclusionCategoryTone(entry.category), dark);

        Border row;
        row.CornerRadius({ 7, 7, 7, 7 });
        row.Padding({ 10, 6, 10, 6 });
        row.BorderThickness({ 1, 1, 1, 1 });
        row.Background(rowBg);
        row.BorderBrush(rowBorder);

        Grid g;
        g.ColumnSpacing(10);
        ColumnDefinition c0, c1, c2;
        c0.Width(GridLength{ 1.0, GridUnitType::Auto });
        c1.Width(GridLength{ 1.0, GridUnitType::Star });
        c2.Width(GridLength{ 1.0, GridUnitType::Auto });
        g.ColumnDefinitions().Append(c0);
        g.ColumnDefinitions().Append(c1);
        g.ColumnDefinitions().Append(c2);

        // Far left: Non-editable locked-ON toggle switch
        ToggleSwitch ts;
        ts.IsOn(true);
        ts.IsEnabled(false);
        ts.MinWidth(0);
        ts.Padding({ 0, 0, 0, 0 });
        ts.OnContent(box_value(hstring(L"")));
        ts.OffContent(box_value(hstring(L"")));
        ts.Opacity(0.65);
        ts.VerticalAlignment(VerticalAlignment::Center);
        ToolTipService::SetToolTip(ts, box_value(W2H(lockedTip)));
        Grid::SetColumn(ts, 0);
        g.Children().Append(ts);

        // Center: Process name + Category pill
        winrt::SaeotWinUI::WrapPanel mid;
        mid.HorizontalSpacing(8);
        mid.VerticalSpacing(4);
        mid.VerticalAlignment(VerticalAlignment::Center);

        TextBlock tbName;
        tbName.Text(W2H(entry.processName));
        tbName.FontFamily(winrt::Microsoft::UI::Xaml::Media::FontFamily(L"Consolas"));
        tbName.FontSize(12.5);
        tbName.Foreground(fgName);
        tbName.VerticalAlignment(VerticalAlignment::Center);
        tbName.TextTrimming(TextTrimming::CharacterEllipsis);
        mid.Children().Append(tbName);

        Border catPill;
        catPill.CornerRadius({ 5, 5, 5, 5 });
        catPill.Padding({ 6, 1, 6, 1 });
        catPill.BorderThickness({ 1, 1, 1, 1 });
        catPill.Background(catTb.bg);
        catPill.BorderBrush(catTb.border);
        catPill.VerticalAlignment(VerticalAlignment::Center);
        TextBlock tbCat;
        tbCat.Text(W2H(catText));
        tbCat.FontSize(10.5);
        tbCat.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        tbCat.Foreground(catTb.title);
        catPill.Child(tbCat);
        mid.Children().Append(catPill);

        Grid::SetColumn(mid, 1);
        g.Children().Append(mid);

        // Far right: Locked / Read-Only badge (non-editable, no remove button)
        StackPanel rightLock;
        rightLock.Orientation(Orientation::Horizontal);
        rightLock.Spacing(5);
        rightLock.VerticalAlignment(VerticalAlignment::Center);
        ToolTipService::SetToolTip(rightLock, box_value(W2H(lockedTip)));

        FontIcon lockIcon;
        lockIcon.Glyph(L"\uE72E");
        lockIcon.FontSize(11);
        lockIcon.Foreground(fgMuted);
        lockIcon.VerticalAlignment(VerticalAlignment::Center);
        rightLock.Children().Append(lockIcon);

        TextBlock tbLock;
        tbLock.Text(W2H(lockedLabel));
        tbLock.FontSize(11);
        tbLock.Foreground(fgMuted);
        tbLock.VerticalAlignment(VerticalAlignment::Center);
        rightLock.Children().Append(tbLock);

        Grid::SetColumn(rightLock, 2);
        g.Children().Append(rightLock);

        row.Child(g);
        PanelCompatBuiltInList().Children().Append(row);
        m_compatBuiltInRows.push_back({ row, entry.processName, ToLowerCompat(catText) });
    }

    m_compatBuiltInBuilt = true;
}

void MainWindow::ApplyCompatSearchFilter() {
    const std::wstring query = TxtCompatSearch()
        ? ToLowerCompat(std::wstring(TxtCompatSearch().Text().c_str()))
        : std::wstring{};

    size_t builtInMatches = 0;
    for (auto& r : m_compatBuiltInRows) {
        const bool match = query.empty() ||
            r.procLower.find(query) != std::wstring::npos ||
            r.catLower.find(query) != std::wstring::npos;
        if (r.row) {
            r.row.Visibility(match ? Visibility::Visible : Visibility::Collapsed);
        }
        if (match) ++builtInMatches;
    }

    size_t userMatches = 0;
    for (const auto& e : m_compatUserEntries) {
        if (query.empty() ||
            e.processName.find(query) != std::wstring::npos ||
            (!e.comment.empty() && ToLowerCompat(e.comment).find(query) != std::wstring::npos)) {
            ++userMatches;
        }
    }

    if (LblCompatNoSearchMatch()) {
        const bool emptySearch = !query.empty() && userMatches == 0 && builtInMatches == 0;
        LblCompatNoSearchMatch().Visibility(emptySearch ? Visibility::Visible : Visibility::Collapsed);
    }
}

void MainWindow::AddCompatExclusionFromInput() {
    if (!TxtCompatAddProc()) return;
    const std::wstring raw(TxtCompatAddProc().Text().c_str());
    const std::wstring norm = NormalizeExclusionProcessName(raw);
    if (norm.empty()) {
        ShowCompatFeedback(i18n::Tr("gui.compat.msg.invalid"), L"Amber");
        return;
    }

    if (IsMandatoryExcludedProcess(norm)) {
        ShowCompatFeedback(i18n::TrFmt("gui.compat.msg.already_builtin", norm.c_str()), L"Amber");
        return;
    }

    const std::wstring comment = TxtCompatAddComment()
        ? NormalizeExclusionComment(std::wstring(TxtCompatAddComment().Text().c_str()))
        : std::wstring{};

    for (auto& item : m_compatUserEntries) {
        if (item.processName == norm) {
            if (!item.enabled) {
                item.enabled = true;
                if (!comment.empty()) {
                    item.comment = comment;
                }
                ActionSaveUserExclusions(m_compatUserEntries);
                m_compatSyncedRev = Backend().exclusionsRevision;
                UpdateCompatSummaryAndBadge();
                RebuildCompatUserList();
                ApplyCompatSearchFilter();
                TxtCompatAddProc().Text(L"");
                if (TxtCompatAddComment()) TxtCompatAddComment().Text(L"");
                ShowCompatFeedback(i18n::TrFmt("gui.compat.msg.enabled", norm.c_str()), L"Emerald");
            } else if (!comment.empty() && item.comment != comment) {
                item.comment = comment;
                ActionSaveUserExclusions(m_compatUserEntries);
                m_compatSyncedRev = Backend().exclusionsRevision;
                UpdateCompatSummaryAndBadge();
                RebuildCompatUserList();
                ApplyCompatSearchFilter();
                TxtCompatAddProc().Text(L"");
                if (TxtCompatAddComment()) TxtCompatAddComment().Text(L"");
                ShowCompatFeedback(i18n::TrFmt("gui.compat.msg.comment_updated", norm.c_str()), L"Emerald");
            } else {
                ShowCompatFeedback(i18n::TrFmt("gui.compat.msg.duplicate", norm.c_str()), L"Amber");
            }
            return;
        }
    }

    m_compatUserEntries.insert(m_compatUserEntries.begin(), { norm, true, comment });
    ActionSaveUserExclusions(m_compatUserEntries);
    m_compatSyncedRev = Backend().exclusionsRevision;
    TxtCompatAddProc().Text(L"");
    if (TxtCompatAddComment()) TxtCompatAddComment().Text(L"");
    UpdateCompatSummaryAndBadge();
    RebuildCompatUserList();
    ApplyCompatSearchFilter();
    ShowCompatFeedback(i18n::TrFmt("gui.compat.msg.added", norm.c_str()), L"Emerald");
}

std::wstring MainWindow::BrowseForExeFilePath() {
    wchar_t fileBuf[MAX_PATH * 2]{};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = m_hwnd;
    ofn.lpstrFilter = L"Programs (*.exe)\0*.exe\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile   = fileBuf;
    ofn.nMaxFile    = static_cast<DWORD>(_countof(fileBuf));
    ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&ofn)) {
        return std::wstring(fileBuf);
    }
    return {};
}

void MainWindow::OnCompatAddClick(IInspectable const&, RoutedEventArgs const&) {
    AddCompatExclusionFromInput();
}

void MainWindow::OnCompatAddKeyDown(IInspectable const&, KeyRoutedEventArgs const& e) {
    if (e.Key() == winrt::Windows::System::VirtualKey::Enter) {
        e.Handled(true);
        AddCompatExclusionFromInput();
    }
}

void MainWindow::OnCompatBrowseExeClick(IInspectable const&, RoutedEventArgs const&) {
    const std::wstring picked = BrowseForExeFilePath();
    if (!picked.empty() && TxtCompatAddProc()) {
        const std::wstring norm = NormalizeExclusionProcessName(picked);
        TxtCompatAddProc().Text(W2H(norm.empty() ? picked : norm));
        const bool hasComment = TxtCompatAddComment() &&
            !NormalizeExclusionComment(std::wstring(TxtCompatAddComment().Text().c_str())).empty();
        if (hasComment) {
            AddCompatExclusionFromInput();
        } else if (TxtCompatAddComment()) {
            TxtCompatAddComment().Focus(FocusState::Programmatic);
        }
    }
}

void MainWindow::OnCompatSearchChanged(IInspectable const&, TextChangedEventArgs const&) {
    if (m_syncingUi) return;
    RebuildCompatUserList();
    ApplyCompatSearchFilter();
}

// ============================================================================
// 2-Tier Font Picker List: Full Readable Name + Smooth Auto-Scroll Marquee
// ============================================================================
void MainWindow::RegisterOrUpdateFontMarquee(IInspectable const& sender) {
    auto sp = sender.try_as<StackPanel>();
    if (!sp) return;

    // Ensure the hosting ListViewItem stretches across the entire AutoSuggestBox dropdown width
    // so narrow symbol font previews (e.g. "□□□") still get full width for the readable font name below.
    try {
        DependencyObject cur = VisualTreeHelper::GetParent(sp);
        for (int depth = 0; cur && depth < 6; ++depth) {
            if (auto lvi = cur.try_as<ListViewItem>()) {
                lvi.HorizontalContentAlignment(HorizontalAlignment::Stretch);
                break;
            }
            cur = VisualTreeHelper::GetParent(cur);
        }
    } catch (...) {}

    if (sp.Children().Size() < 2u) return;
    auto viewport = sp.Children().GetAt(1).try_as<Grid>();
    if (!viewport || viewport.Children().Size() < 1u) return;
    auto canvas = viewport.Children().GetAt(0).try_as<Canvas>();
    if (!canvas || canvas.Children().Size() < 1u) return;
    auto subText = canvas.Children().GetAt(0).try_as<TextBlock>();
    if (!subText) return;
    auto xform = subText.RenderTransform().try_as<TranslateTransform>();
    if (!xform) {
        xform = TranslateTransform();
        subText.RenderTransform(xform);
    }

    const double vw = viewport.ActualWidth();
    const double vh = viewport.ActualHeight();
    if (vw > 4.0 && vh > 2.0) {
        RectangleGeometry clip;
        clip.Rect({ 0.0f, 0.0f, static_cast<float>(vw), static_cast<float>(vh) });
        viewport.Clip(clip);
    }

    const ULONGLONG now = GetTickCount64();
    const std::wstring curStr(subText.Text().c_str());
    for (auto& e : m_fontMarquees) {
        if (auto vp = e.viewport.get()) {
            if (vp == viewport) {
                if (e.lastText != curStr) {
                    e.lastText  = curStr;
                    e.startTick = now;
                    xform.X(0.0);
                }
                e.lastClipW = (vw > 4.0) ? vw : -1.0;
                if (m_fontMarqueeTimer && !m_fontMarqueeTimer.IsEnabled()) {
                    m_fontMarqueeTimer.Start();
                }
                return;
            }
        }
    }

    FontMarqueeEntry entry{};
    entry.viewport  = winrt::make_weak(viewport);
    entry.textBlock = winrt::make_weak(subText);
    entry.xform     = winrt::make_weak(xform);
    entry.lastText  = curStr;
    entry.lastClipW = (vw > 4.0) ? vw : -1.0;
    entry.startTick = now;
    m_fontMarquees.push_back(std::move(entry));

    if (m_fontMarqueeTimer && !m_fontMarqueeTimer.IsEnabled()) {
        m_fontMarqueeTimer.Start();
    }
}

void MainWindow::OnFontSuggestionItemLoaded(IInspectable const& sender, RoutedEventArgs const&) {
    RegisterOrUpdateFontMarquee(sender);
}

void MainWindow::OnFontSuggestionItemSizeChanged(IInspectable const& sender, SizeChangedEventArgs const&) {
    RegisterOrUpdateFontMarquee(sender);
}

void MainWindow::OnFontSuggestionItemUnloaded(IInspectable const& sender, RoutedEventArgs const&) {
    auto sp = sender.try_as<StackPanel>();
    Grid targetVp{ nullptr };
    if (sp && sp.Children().Size() >= 2u) {
        targetVp = sp.Children().GetAt(1).try_as<Grid>();
    }
    m_fontMarquees.erase(
        std::remove_if(m_fontMarquees.begin(), m_fontMarquees.end(), [&](const FontMarqueeEntry& e) {
            auto vp = e.viewport.get();
            return !vp || (targetVp && vp == targetVp) || !vp.IsLoaded();
        }),
        m_fontMarquees.end());
    if (m_fontMarquees.empty() && m_fontMarqueeTimer) {
        m_fontMarqueeTimer.Stop();
    }
}

void MainWindow::TickFontSuggestionMarquees() {
    if (m_fontMarquees.empty()) {
        if (m_fontMarqueeTimer) m_fontMarqueeTimer.Stop();
        return;
    }

    const ULONGLONG now = GetTickCount64();
    size_t writeIdx = 0;
    for (size_t i = 0; i < m_fontMarquees.size(); ++i) {
        auto& e = m_fontMarquees[i];
        auto vp = e.viewport.get();
        auto tb = e.textBlock.get();
        auto xf = e.xform.get();
        if (!vp || !tb || !xf || !vp.IsLoaded()) {
            continue;
        }

        const double viewW = vp.ActualWidth();
        const double viewH = vp.ActualHeight();
        if (viewW > 8.0 && viewH > 4.0) {
            if (std::fabs(viewW - e.lastClipW) > 0.5) {
                RectangleGeometry clip;
                clip.Rect({ 0.0f, 0.0f, static_cast<float>(viewW), static_cast<float>(viewH) });
                vp.Clip(clip);
                e.lastClipW = viewW;
            }

            const std::wstring curStr(tb.Text().c_str());
            if (curStr != e.lastText) {
                e.lastText  = curStr;
                e.startTick = now;
                xf.X(0.0);
            }

            double textW = tb.ActualWidth();
            if (textW < 1.0) {
                tb.Measure({ 10000.0f, static_cast<float>(viewH) });
                textW = tb.DesiredSize().Width;
            }

            const double overflow = textW - viewW + 6.0;
            if (overflow <= 4.0) {
                if (std::fabs(xf.X()) > 0.1) xf.X(0.0);
            } else {
                const double elapsedSec = static_cast<double>(now - e.startTick) / 1000.0;
                constexpr double kStartPause = 0.70;
                const double panSec          = std::clamp(overflow / 36.0, 1.0, 6.0);
                constexpr double kEndPause   = 0.90;
                const double returnSec       = std::clamp(overflow / 90.0, 0.35, 1.2);
                constexpr double kResetPause = 0.35;
                const double cycle = kStartPause + panSec + kEndPause + returnSec + kResetPause;
                const double t = std::fmod(elapsedSec, cycle);

                double offsetX = 0.0;
                if (t < kStartPause) {
                    offsetX = 0.0;
                } else if (t < kStartPause + panSec) {
                    const double p = (t - kStartPause) / panSec;
                    offsetX = -overflow * p;
                } else if (t < kStartPause + panSec + kEndPause) {
                    offsetX = -overflow;
                } else if (t < kStartPause + panSec + kEndPause + returnSec) {
                    const double p = (t - kStartPause - panSec - kEndPause) / returnSec;
                    offsetX = -overflow * (1.0 - p);
                } else {
                    offsetX = 0.0;
                }
                xf.X(offsetX);
            }
        }

        if (writeIdx != i) {
            m_fontMarquees[writeIdx] = std::move(e);
        }
        ++writeIdx;
    }
    m_fontMarquees.resize(writeIdx);
    if (m_fontMarquees.empty() && m_fontMarqueeTimer) {
        m_fontMarqueeTimer.Stop();
    }
}

// ============================================================================
// 500-Stage Snake Game & Top-10 Sortable High Scores (General Tab + Hidden Nav)
// ============================================================================
void MainWindow::OnGenSnakeChevronClick(IInspectable const&, RoutedEventArgs const&) {
    OnCardCollapseClick(BtnCollapseGenSnake(), RoutedEventArgs{ nullptr });
}

void MainWindow::ReloadAndRenderSnakeHighScores() {
    m_snakeHighScores = LoadSnakeHighScores();
    RenderSnakeHighScoresListUi();
}

void MainWindow::SetSnakeScoreSortColumn(SnakeScoreSortColumn col) {
    if (m_snakeSortCol == col) {
        m_snakeSortDesc = !m_snakeSortDesc;
    } else {
        m_snakeSortCol  = col;
        m_snakeSortDesc = true;
    }
    RenderSnakeHighScoresListUi();
}

void MainWindow::OnSnakeSortScoreClick(IInspectable const&, RoutedEventArgs const&) {
    SetSnakeScoreSortColumn(SnakeScoreSortColumn::Score);
}

void MainWindow::OnSnakeSortStageClick(IInspectable const&, RoutedEventArgs const&) {
    SetSnakeScoreSortColumn(SnakeScoreSortColumn::Stage);
}

void MainWindow::OnSnakeSortDateClick(IInspectable const&, RoutedEventArgs const&) {
    SetSnakeScoreSortColumn(SnakeScoreSortColumn::Date);
}

void MainWindow::RenderSnakeHighScoresListUi() {
    const bool dark = Backend().uiDarkMode;
    const auto& pal = GetCurrentThemePalette(dark);
    const ToneBrushes activeTb = GetToneBrushes(L"Emerald", dark);
    const SolidColorBrush mutedBr = MakeBrushRgb(pal.surface.mutedText);
    const SolidColorBrush normalFg = dark ? MakeBrush(241, 245, 249) : MakeBrush(24, 24, 27);
    const SolidColorBrush rowBg    = MakeBrushRgb(pal.surface.subtleSurface);
    const SolidColorBrush rowBd    = MakeBrushRgb(pal.surface.cardBorder);

    const std::wstring arrow = m_snakeSortDesc ? L" \u25BC" : L" \u25B2";
    auto setColHdr = [&](TextBlock const& lbl, const char* key, SnakeScoreSortColumn col) {
        if (!lbl) return;
        const bool isActive = (m_snakeSortCol == col);
        lbl.Text(W2H(i18n::Tr(key) + (isActive ? arrow : L"")));
        lbl.Foreground(isActive ? activeTb.title : mutedBr);
    };
    setColHdr(LblSnakeSortScore(), "gui.snake.col.score", SnakeScoreSortColumn::Score);
    setColHdr(LblSnakeSortStage(), "gui.snake.col.stage", SnakeScoreSortColumn::Stage);
    setColHdr(LblSnakeSortDate(),  "gui.snake.col.date",  SnakeScoreSortColumn::Date);

    if (!ListGenSnakeScores()) return;
    ListGenSnakeScores().Children().Clear();

    if (m_snakeHighScores.empty()) {
        if (LblGenSnakeEmpty()) LblGenSnakeEmpty().Visibility(Visibility::Visible);
        return;
    }
    if (LblGenSnakeEmpty()) LblGenSnakeEmpty().Visibility(Visibility::Collapsed);

    std::vector<SnakeHighScoreEntry> sorted = m_snakeHighScores;
    SortSnakeHighScores(sorted, m_snakeSortCol, m_snakeSortDesc);
    const size_t limit = std::min<size_t>(sorted.size(), static_cast<size_t>(kSnakeMaxHighScores));

    for (size_t i = 0; i < limit; ++i) {
        const auto& e = sorted[i];
        Border row;
        row.CornerRadius({ 6, 6, 6, 6 });
        row.Padding({ 10, 6, 10, 6 });
        row.BorderThickness({ 1, 1, 1, 1 });
        row.Background((i == 0) ? activeTb.bg : rowBg);
        row.BorderBrush((i == 0) ? activeTb.border : rowBd);

        Grid g;
        g.ColumnSpacing(8.0);
        ColumnDefinition c0; c0.Width({ 32.0, GridUnitType::Pixel });
        ColumnDefinition c1; c1.Width({ 1.0,  GridUnitType::Star  });
        ColumnDefinition c2; c2.Width({ 1.1,  GridUnitType::Star  });
        ColumnDefinition c3; c3.Width({ 1.2,  GridUnitType::Star  });
        g.ColumnDefinitions().Append(c0);
        g.ColumnDefinitions().Append(c1);
        g.ColumnDefinitions().Append(c2);
        g.ColumnDefinitions().Append(c3);

        TextBlock tbRank;
        tbRank.Text(W2H(std::to_wstring(i + 1)));
        tbRank.FontSize(12.0);
        tbRank.FontWeight((i == 0) ? winrt::Windows::UI::Text::FontWeights::SemiBold()
                                   : winrt::Windows::UI::Text::FontWeights::Normal());
        tbRank.Foreground((i == 0) ? activeTb.title : mutedBr);
        tbRank.VerticalAlignment(VerticalAlignment::Center);
        Grid::SetColumn(tbRank, 0);

        TextBlock tbScore;
        tbScore.Text(W2H(std::to_wstring(e.score)));
        tbScore.FontSize(12.5);
        tbScore.FontFamily(FontFamily(L"Consolas"));
        tbScore.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        tbScore.Foreground((i == 0) ? activeTb.title : normalFg);
        tbScore.VerticalAlignment(VerticalAlignment::Center);
        Grid::SetColumn(tbScore, 1);

        TextBlock tbStage;
        std::wstring stageStr = std::to_wstring(e.stageReached) + L" / " + std::to_wstring(kSnakeMaxStage);
        if (e.clearedAll) stageStr += L" \u2605";
        tbStage.Text(W2H(stageStr));
        tbStage.FontSize(12.0);
        tbStage.FontFamily(FontFamily(L"Consolas"));
        tbStage.Foreground(e.clearedAll ? activeTb.title : normalFg);
        tbStage.VerticalAlignment(VerticalAlignment::Center);
        Grid::SetColumn(tbStage, 2);

        TextBlock tbDate;
        tbDate.Text(W2H(e.dateIso));
        tbDate.FontSize(11.5);
        tbDate.FontFamily(FontFamily(L"Consolas"));
        tbDate.Foreground(mutedBr);
        tbDate.HorizontalAlignment(HorizontalAlignment::Right);
        tbDate.VerticalAlignment(VerticalAlignment::Center);
        Grid::SetColumn(tbDate, 3);

        g.Children().Append(tbRank);
        g.Children().Append(tbScore);
        g.Children().Append(tbStage);
        g.Children().Append(tbDate);
        row.Child(g);
        ListGenSnakeScores().Children().Append(row);
    }
}

void MainWindow::OnGenSnakeChallengeClick(IInspectable const&, RoutedEventArgs const&) {
    StartSnakeChallengeSession();
}

void MainWindow::StartSnakeChallengeSession() {
    m_snakeSessionActive    = true;
    m_snakeLastRunMadeTop10 = false;
    m_snakeEngine.StartNewGame();
    m_snakeStepAccumMs   = 0;
    m_snakeLastFrameTick = GetTickCount64();

    if (NavItemSnake()) {
        NavItemSnake().Visibility(Visibility::Visible);
    }
    SelectPage(UiNavPage::Snake);
    UpdateSnakeHudAndOverlayUi();
    RenderSnakeFrameToCanvas();
    if (m_snakeTimer && !m_snakeTimer.IsEnabled()) {
        m_snakeTimer.Start();
    }
}

void MainWindow::RecordSnakeScoreIfEligible() {
    if (m_snakeEngine.scoreRecorded() || m_snakeEngine.score() <= 0) return;
    m_snakeEngine.markScoreRecorded();
    bool madeTop10 = false;
    std::vector<SnakeHighScoreEntry> updated;
    const bool clearedAll = (m_snakeEngine.state() == SnakeGameState::Victory);
    RecordSnakeHighScore(
        m_snakeEngine.score(),
        m_snakeEngine.stage(),
        clearedAll,
        &updated,
        &madeTop10);
    m_snakeLastRunMadeTop10 = madeTop10;
    m_snakeHighScores = std::move(updated);
    RenderSnakeHighScoresListUi();
}

void MainWindow::EndSnakeChallengeSession(bool navigateToGeneral) {
    if (m_snakeTimer) m_snakeTimer.Stop();
    RecordSnakeScoreIfEligible();
    m_snakeSessionActive = false;

    if (NavItemSnake()) {
        NavItemSnake().Visibility(Visibility::Collapsed);
    }
    if (navigateToGeneral && m_currentPage == UiNavPage::Snake) {
        SelectPage(UiNavPage::General);
    } else if (m_currentPage == UiNavPage::General) {
        ReloadAndRenderSnakeHighScores();
    }
}

void MainWindow::OnSnakePauseClick(IInspectable const&, RoutedEventArgs const&) {
    if (!m_snakeSessionActive) return;
    if (m_snakeEngine.state() == SnakeGameState::Ready) {
        m_snakeEngine.StartOrResume();
        m_snakeStepAccumMs   = 0;
        m_snakeLastFrameTick = GetTickCount64();
    } else {
        m_snakeEngine.TogglePause();
        if (m_snakeEngine.state() == SnakeGameState::Playing) {
            m_snakeStepAccumMs   = 0;
            m_snakeLastFrameTick = GetTickCount64();
        }
    }
    UpdateSnakeHudAndOverlayUi();
    RenderSnakeFrameToCanvas();
}

void MainWindow::OnSnakeRestartClick(IInspectable const&, RoutedEventArgs const&) {
    if (!m_snakeSessionActive) return;
    RecordSnakeScoreIfEligible();
    m_snakeLastRunMadeTop10 = false;
    m_snakeEngine.StartNewGame();
    m_snakeEngine.StartOrResume();
    m_snakeStepAccumMs   = 0;
    m_snakeLastFrameTick = GetTickCount64();
    UpdateSnakeHudAndOverlayUi();
    RenderSnakeFrameToCanvas();
    if (m_snakeTimer && !m_snakeTimer.IsEnabled()) {
        m_snakeTimer.Start();
    }
}

void MainWindow::OnSnakeQuitClick(IInspectable const&, RoutedEventArgs const&) {
    EndSnakeChallengeSession(/*navigateToGeneral=*/true);
}

void MainWindow::OnSnakeOverlayPrimaryClick(IInspectable const&, RoutedEventArgs const&) {
    if (!m_snakeSessionActive) return;
    const auto st = m_snakeEngine.state();
    if (st == SnakeGameState::GameOver || st == SnakeGameState::Victory) {
        OnSnakeRestartClick(IInspectable{ nullptr }, RoutedEventArgs{ nullptr });
    } else {
        m_snakeEngine.StartOrResume();
        m_snakeStepAccumMs   = 0;
        m_snakeLastFrameTick = GetTickCount64();
        UpdateSnakeHudAndOverlayUi();
        RenderSnakeFrameToCanvas();
    }
}

void MainWindow::OnRootGridPreviewKeyDown(IInspectable const&, KeyRoutedEventArgs const& e) {
    if (!m_snakeSessionActive || m_currentPage != UiNavPage::Snake) return;

    using VK = winrt::Windows::System::VirtualKey;
    const VK key = e.Key();
    bool handled = false;
    switch (key) {
        case VK::Up:
        case VK::W:
            m_snakeEngine.QueueDirection(SnakeDir::Up);
            handled = true;
            break;
        case VK::Down:
        case VK::S:
            m_snakeEngine.QueueDirection(SnakeDir::Down);
            handled = true;
            break;
        case VK::Left:
        case VK::A:
            m_snakeEngine.QueueDirection(SnakeDir::Left);
            handled = true;
            break;
        case VK::Right:
        case VK::D:
            m_snakeEngine.QueueDirection(SnakeDir::Right);
            handled = true;
            break;
        case VK::Space:
        case VK::P:
            if (m_snakeEngine.state() == SnakeGameState::Ready) {
                m_snakeEngine.StartOrResume();
                m_snakeStepAccumMs   = 0;
                m_snakeLastFrameTick = GetTickCount64();
            } else if (m_snakeEngine.state() == SnakeGameState::Playing ||
                       m_snakeEngine.state() == SnakeGameState::Paused) {
                m_snakeEngine.TogglePause();
                if (m_snakeEngine.state() == SnakeGameState::Playing) {
                    m_snakeStepAccumMs   = 0;
                    m_snakeLastFrameTick = GetTickCount64();
                }
            }
            handled = true;
            break;
        case VK::Escape:
            if (m_snakeEngine.state() == SnakeGameState::Playing) {
                m_snakeEngine.Pause();
                handled = true;
            }
            break;
        case VK::Enter:
        case VK::R:
            if (m_snakeEngine.state() == SnakeGameState::Ready) {
                m_snakeEngine.StartOrResume();
                m_snakeStepAccumMs   = 0;
                m_snakeLastFrameTick = GetTickCount64();
                handled = true;
            } else if (m_snakeEngine.state() == SnakeGameState::GameOver ||
                       m_snakeEngine.state() == SnakeGameState::Victory) {
                OnSnakeRestartClick(IInspectable{ nullptr }, RoutedEventArgs{ nullptr });
                handled = true;
            }
            break;
        default:
            break;
    }

    if (handled) {
        e.Handled(true);
        UpdateSnakeHudAndOverlayUi();
        RenderSnakeFrameToCanvas();
    }
}

void MainWindow::OnSnakeLoopTick() {
    if (!m_snakeSessionActive || m_currentPage != UiNavPage::Snake) return;

    const ULONGLONG now = GetTickCount64();
    const int frameDeltaMs = static_cast<int>(std::min<ULONGLONG>(80ULL, now - m_snakeLastFrameTick));
    m_snakeLastFrameTick = now;

    const auto st = m_snakeEngine.state();
    if (st == SnakeGameState::Playing) {
        m_snakeEngine.advanceAnimFrame();
        m_snakeEngine.AdvanceEffectsMs(frameDeltaMs);

        m_snakeStepAccumMs += frameDeltaMs;
        const int tickMs = m_snakeEngine.currentTickMs();
        bool stateChanged = false;
        // Sub-frame accumulator keeps blistering 32ms..50ms high-stage speeds rock-steady without teleporting
        int stepsThisFrame = 0;
        while (m_snakeStepAccumMs >= tickMs && stepsThisFrame < 2 &&
               m_snakeEngine.state() == SnakeGameState::Playing) {
            m_snakeStepAccumMs -= tickMs;
            ++stepsThisFrame;
            const SnakeStepOutcome outcome = m_snakeEngine.StepTick();
            if (outcome != SnakeStepOutcome::None) {
                stateChanged = true;
            }
            if (outcome == SnakeStepOutcome::GameOver || outcome == SnakeStepOutcome::VictoryAll1000) {
                RecordSnakeScoreIfEligible();
                break;
            }
        }
        if (m_snakeStepAccumMs > tickMs * 2) {
            m_snakeStepAccumMs = 0;
        }
        if (stateChanged) {
            UpdateSnakeHudAndOverlayUi();
        } else {
            UpdateSnakeStageBannerUi();
        }
        RenderSnakeFrameToCanvas();
    } else if (st == SnakeGameState::Ready) {
        m_snakeEngine.advanceAnimFrame();
        if ((m_snakeEngine.animFrame() % 2u) == 0u) {
            RenderSnakeFrameToCanvas();
        }
    }
}

void MainWindow::UpdateSnakeStageBannerUi() {
    if (!SnakeStageBanner()) return;
    if (m_snakeEngine.state() == SnakeGameState::Playing && m_snakeEngine.isStageClearFxActive()) {
        const float p = m_snakeEngine.stageClearFxProgress();
        // Fast pop-in (0..0.12), crisp hold (0.12..0.68), silky fade-out (0.68..1.0)
        double alpha = 1.0;
        if (p < 0.12f) {
            alpha = static_cast<double>(p) / 0.12;
        } else if (p > 0.68f) {
            alpha = std::max(0.0, 1.0 - static_cast<double>(p - 0.68f) / 0.32);
        }
        std::wstring msg = L"\u2605 " + i18n::TrFmt("gui.snake.overlay.clear_title", m_snakeEngine.lastClearedStage());
        if (m_snakeEngine.lastStageExpandedGrid()) {
            msg += L"  \u00B7  " + i18n::TrFmt("gui.snake.banner.grid_up",
                                               m_snakeEngine.gridCols(), m_snakeEngine.gridRows());
        }
        if (LblSnakeStageBanner()) LblSnakeStageBanner().Text(W2H(msg));
        SnakeStageBanner().Visibility(Visibility::Visible);
        SnakeStageBanner().Opacity(std::clamp(alpha, 0.0, 1.0));
    } else {
        SnakeStageBanner().Opacity(0.0);
        SnakeStageBanner().Visibility(Visibility::Collapsed);
    }
}

void MainWindow::UpdateSnakeHudAndOverlayUi() {
    if (LblSnakeStage()) {
        LblSnakeStage().Text(W2H(i18n::TrFmt("gui.snake.hud.stage", m_snakeEngine.stage(), kSnakeMaxStage)));
    }
    if (LblSnakeScore()) {
        LblSnakeScore().Text(W2H(i18n::TrFmt("gui.snake.hud.score", m_snakeEngine.score())));
    }
    if (LblSnakeFood()) {
        LblSnakeFood().Text(W2H(i18n::TrFmt("gui.snake.hud.food", m_snakeEngine.foodEatenInStage(), m_snakeEngine.stageTargetFood())));
    }
    if (LblSnakeGrid()) {
        LblSnakeGrid().Text(W2H(i18n::TrFmt("gui.snake.hud.grid", m_snakeEngine.gridCols(), m_snakeEngine.gridRows())));
    }
    if (LblSnakeLives()) {
        LblSnakeLives().Text(W2H(i18n::TrFmt("gui.snake.hud.lives", m_snakeEngine.lives())));
    }
    const int blendPct = std::clamp(static_cast<int>(std::lround(m_snakeEngine.saeotVisualBlend() * 100.0f)), 0, 100);
    if (LblSnakeStyleBlend()) {
        LblSnakeStyleBlend().Text(W2H(i18n::TrFmt("gui.snake.hud.style", blendPct)));
    }
    if (ProgSnakeStyleBlend()) {
        ProgSnakeStyleBlend().Value(static_cast<double>(blendPct));
    }

    UpdateSnakeStageBannerUi();

    const auto st = m_snakeEngine.state();
    if (BtnSnakePause()) {
        const bool canPauseToggle = (st == SnakeGameState::Ready || st == SnakeGameState::Playing || st == SnakeGameState::Paused);
        BtnSnakePause().IsEnabled(canPauseToggle);
        SetButtonLabel(BtnSnakePause(),
            (st == SnakeGameState::Paused) ? i18n::Tr("gui.snake.btn.resume")
                                           : (st == SnakeGameState::Ready ? i18n::Tr("gui.snake.btn.start")
                                                                          : i18n::Tr("gui.snake.btn.pause")));
    }

    if (!SnakeOverlayPanel()) return;
    if (st == SnakeGameState::Playing) {
        SnakeOverlayPanel().Visibility(Visibility::Collapsed);
        return;
    }

    SnakeOverlayPanel().Visibility(Visibility::Visible);
    const bool showRecord = (m_snakeLastRunMadeTop10 && (st == SnakeGameState::GameOver || st == SnakeGameState::Victory));
    if (BadgeSnakeOverlayRecord()) {
        BadgeSnakeOverlayRecord().Visibility(showRecord ? Visibility::Visible : Visibility::Collapsed);
    }

    if (st == SnakeGameState::Ready) {
        if (LblSnakeOverlayTitle()) LblSnakeOverlayTitle().Text(W2H(i18n::Tr("gui.snake.overlay.ready_title")));
        if (LblSnakeOverlaySub())   LblSnakeOverlaySub().Text(W2H(i18n::Tr("gui.snake.overlay.ready_sub")));
        if (BtnSnakeOverlayPrimary()) {
            BtnSnakeOverlayPrimary().Visibility(Visibility::Visible);
            SetButtonLabel(BtnSnakeOverlayPrimary(), i18n::Tr("gui.snake.btn.start"));
        }
        if (BtnSnakeOverlayQuit()) BtnSnakeOverlayQuit().Visibility(Visibility::Visible);
    } else if (st == SnakeGameState::Paused) {
        if (LblSnakeOverlayTitle()) LblSnakeOverlayTitle().Text(W2H(i18n::Tr("gui.snake.overlay.paused_title")));
        if (LblSnakeOverlaySub())   LblSnakeOverlaySub().Text(W2H(i18n::Tr("gui.snake.overlay.paused_sub")));
        if (BtnSnakeOverlayPrimary()) {
            BtnSnakeOverlayPrimary().Visibility(Visibility::Visible);
            SetButtonLabel(BtnSnakeOverlayPrimary(), i18n::Tr("gui.snake.btn.resume"));
        }
        if (BtnSnakeOverlayQuit()) BtnSnakeOverlayQuit().Visibility(Visibility::Visible);
    } else if (st == SnakeGameState::GameOver) {
        if (LblSnakeOverlayTitle()) LblSnakeOverlayTitle().Text(W2H(i18n::Tr("gui.snake.overlay.gameover_title")));
        if (LblSnakeOverlaySub())   LblSnakeOverlaySub().Text(W2H(i18n::TrFmt("gui.snake.overlay.gameover_sub", m_snakeEngine.score(), m_snakeEngine.stage())));
        if (BtnSnakeOverlayPrimary()) {
            BtnSnakeOverlayPrimary().Visibility(Visibility::Visible);
            SetButtonLabel(BtnSnakeOverlayPrimary(), i18n::Tr("gui.snake.btn.restart"));
        }
        if (BtnSnakeOverlayQuit()) BtnSnakeOverlayQuit().Visibility(Visibility::Visible);
    } else if (st == SnakeGameState::Victory) {
        if (LblSnakeOverlayTitle()) LblSnakeOverlayTitle().Text(W2H(i18n::Tr("gui.snake.overlay.victory_title")));
        if (LblSnakeOverlaySub())   LblSnakeOverlaySub().Text(W2H(i18n::TrFmt("gui.snake.overlay.victory_sub", m_snakeEngine.score())));
        if (BtnSnakeOverlayPrimary()) {
            BtnSnakeOverlayPrimary().Visibility(Visibility::Visible);
            SetButtonLabel(BtnSnakeOverlayPrimary(), i18n::Tr("gui.snake.btn.restart"));
        }
        if (BtnSnakeOverlayQuit()) BtnSnakeOverlayQuit().Visibility(Visibility::Visible);
    }
}

void MainWindow::RenderSnakeFrameToCanvas() {
    if (!ImgSnakeCanvas()) return;
    const Color acc = QueryWindowsSystemAccentColor();
    const ThemeRgb rgb{ acc.R, acc.G, acc.B };
    RenderSnakeGameBGRA(m_snakeEngine, rgb, Backend().uiDarkMode, m_snakeBgra);

    if (!m_snakeBitmap) {
        m_snakeBitmap = WriteableBitmap(kSnakeCanvasW, kSnakeCanvasH);
        ImgSnakeCanvas().Source(m_snakeBitmap);
    }
    auto pixelBuf = m_snakeBitmap.PixelBuffer();
    if (auto byteAccess = pixelBuf.try_as<::Windows::Storage::Streams::IBufferByteAccess>()) {
        uint8_t* dst = nullptr;
        if (SUCCEEDED(byteAccess->Buffer(&dst)) && dst &&
            m_snakeBgra.size() == static_cast<size_t>(kSnakeCanvasW) * static_cast<size_t>(kSnakeCanvasH) * 4u) {
            std::memcpy(dst, m_snakeBgra.data(), m_snakeBgra.size());
        }
    }
    m_snakeBitmap.Invalidate();
}

} // namespace winrt::SaeotWinUI::implementation
