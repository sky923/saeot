#include "pch.h"
#include "SetupWindow.xaml.h"
#if __has_include("SetupWindow.g.cpp")
#include "SetupWindow.g.cpp"
#endif

#include "TrayBackend.h"
#include "../common/saeot_shared.h"
#include "../common/saeot_config.h"
#include "../common/saeot_i18n.h"
#include "../common/saeot_theme_palette.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

using namespace winrt;
using namespace winrt::Microsoft::UI;
using namespace winrt::Microsoft::UI::Dispatching;
using namespace winrt::Microsoft::UI::Windowing;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Windows::UI;
using namespace saeot;
using namespace saeot::setup;
using namespace saeot::ui;

namespace {

inline hstring W2H(const std::wstring& s) {
    return hstring(s);
}

inline Color QuerySetupWindowsAccentColor() {
    try {
        winrt::Windows::UI::ViewManagement::UISettings uis;
        return uis.GetColorValue(winrt::Windows::UI::ViewManagement::UIColorType::Accent);
    } catch (...) {}
    return Color{ 255, 0, 120, 212 };
}

inline void SyncSetupThemeDictionaries() {
    try {
        const Color acc = QuerySetupWindowsAccentColor();
        const ThemeRgb rgb{ acc.R, acc.G, acc.B };
        const SaeotThemePalette darkPal  = ComputeHarmonizedThemePalette(rgb, true);
        const SaeotThemePalette lightPal = ComputeHarmonizedThemePalette(rgb, false);
        auto themeDicts = Application::Current().Resources().ThemeDictionaries();
        auto syncDict = [&](const wchar_t* key, const SaeotThemePalette& p) {
            if (auto dict = themeDicts.TryLookup(box_value(key)).try_as<ResourceDictionary>()) {
                auto setRes = [&](const wchar_t* rk, ThemeRgb c) {
                    if (auto br = dict.TryLookup(box_value(rk)).try_as<winrt::Microsoft::UI::Xaml::Media::SolidColorBrush>()) {
                        br.Color(Color{ 255, c.r, c.g, c.b });
                    }
                };
                setRes(L"SaeotCardBackground",   p.surface.cardBg);
                setRes(L"SaeotCardBorder",       p.surface.cardBorder);
                setRes(L"SaeotSubtleSurface",    p.surface.subtleSurface);
                setRes(L"SaeotTabStripBg",       p.surface.tabStripBg);
                setRes(L"SaeotTabHoverBg",       p.surface.tabHoverBg);
                setRes(L"SaeotMutedText",        p.surface.mutedText);
                setRes(L"SaeotBrandBrush",       p.active.dot);
                setRes(L"SaeotBrandSoftBg",      p.active.bg);
                setRes(L"SaeotBrandSoftBorder",  p.active.border);
                setRes(L"SaeotBrandTitle",       p.active.title);
                setRes(L"SaeotWarnSoftBg",       p.warn.bg);
                setRes(L"SaeotWarnSoftBorder",   p.warn.border);
                setRes(L"SaeotWarnTitle",        p.warn.title);
                setRes(L"SaeotDangerSoftBg",     p.danger.bg);
                setRes(L"SaeotDangerSoftBorder", p.danger.border);
                setRes(L"SaeotDangerTitle",      p.danger.title);
                setRes(L"SaeotInfoSoftBg",       p.info.bg);
                setRes(L"SaeotInfoSoftBorder",   p.info.border);
                setRes(L"SaeotInfoTitle",        p.info.title);
            }
        };
        syncDict(L"Dark",  darkPal);
        syncDict(L"Light", lightPal);
    } catch (...) {}
}

void SetSetupButtonLabel(Button const& btn, const std::wstring& text) {
    if (!btn) return;
    TextBlock tb;
    tb.Text(W2H(text));
    tb.TextWrapping(TextWrapping::Wrap);
    tb.TextAlignment(TextAlignment::Center);
    tb.HorizontalAlignment(HorizontalAlignment::Center);
    tb.VerticalAlignment(VerticalAlignment::Center);
    btn.Content(tb);
}

void SetCheckBoxLabel(CheckBox const& cb, const std::wstring& text) {
    if (!cb) return;
    TextBlock tb;
    tb.Text(W2H(text));
    tb.TextWrapping(TextWrapping::Wrap);
    cb.Content(tb);
}

} // namespace

namespace winrt::SaeotWinUI::implementation {

SetupWindow::SetupWindow() {
    InitializeComponent();
    m_dispatcher = DispatcherQueue::GetForCurrentThread();

    if (auto winNative = this->try_as<::IWindowNative>()) {
        winNative->get_WindowHandle(&m_hwnd);
    }

    m_silentCloseTimer = DispatcherTimer();
    m_silentCloseTimer.Tick([this](auto&&, auto&&) {
        m_silentCloseTimer.Stop();
        FinishAndClose(m_succeeded ? 0 : 1);
    });

    AppWindow().Closing([this](winrt::Microsoft::UI::Windowing::AppWindow const&, AppWindowClosingEventArgs const& args) {
        if (m_working) {
            args.Cancel(true);
            return;
        }
        m_closing.store(true);
        if (m_onExitCode) {
            m_onExitCode(m_completed ? (m_succeeded ? 0 : 1) : 1);
        }
    });
}

SetupWindow::~SetupWindow() {
    m_closing.store(true);
    if (m_silentCloseTimer) m_silentCloseTimer.Stop();
    if (m_worker.joinable()) m_worker.join();
    if (m_explorerWorker.joinable()) m_explorerWorker.join();
}

void SetupWindow::ConfigureChrome() {
    auto appWin = AppWindow();
    const bool customTitleBarSupported = AppWindowTitleBar::IsCustomizationSupported();
    if (customTitleBarSupported) {
        ExtendsContentIntoTitleBar(true);
        SetTitleBar(SetupTitleBar());
    } else {
        // Windows 10 (1809-22H2): keep native Windows 10 titlebar & collapse custom bar row
        SetupTitleBar().Visibility(Visibility::Collapsed);
        if (SetupRootGrid().RowDefinitions().Size() > 0) {
            SetupRootGrid().RowDefinitions().GetAt(0).Height(GridLength{ 0.0, GridUnitType::Pixel });
        }
        BrandHeaderBanner().Margin(Thickness{ 20.0, 14.0, 20.0, 0.0 });
    }

    const std::wstring icoPath = EnsureCachedBrandIconFile();
    if (!icoPath.empty()) {
        appWin.SetIcon(W2H(icoPath));
    }
    UpdateBrandIconsForCurrentDpi();
    SetupRootGrid().Loaded([this](IInspectable const&, RoutedEventArgs const&) {
        UpdateBrandIconsForCurrentDpi();
        if (auto xr = SetupRootGrid().XamlRoot()) {
            xr.Changed([this](XamlRoot const&, XamlRootChangedEventArgs const&) {
                UpdateBrandIconsForCurrentDpi();
                UpdateMinWindowSizeForCurrentDpi();
            });
        }
    });

    const bool dark = QuerySystemAppsDarkMode();
    SyncSetupThemeDictionaries();
    ApplyTitlebarDarkMode(m_hwnd, dark);
    if (customTitleBarSupported) {
        auto tb = appWin.TitleBar();
        tb.ButtonBackgroundColor(winrt::Microsoft::UI::Colors::Transparent());
        tb.ButtonInactiveBackgroundColor(winrt::Microsoft::UI::Colors::Transparent());
        if (dark) {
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

    const int logicalW = 720;
    const int logicalH = m_opts.silent ? 520 : 560;
    UINT dpi = m_hwnd ? GetDpiForWindow(m_hwnd) : GetDpiForSystem();
    if (dpi == 0) dpi = 96;
    const int physW = MulDiv(logicalW, static_cast<int>(dpi), 96);
    const int physH = MulDiv(logicalH, static_cast<int>(dpi), 96);

    appWin.Resize({ physW, physH });
    if (auto presenter = appWin.Presenter().try_as<OverlappedPresenter>()) {
        presenter.IsResizable(true);
        presenter.IsMaximizable(false);
    }
    UpdateMinWindowSizeForCurrentDpi();

    HMONITOR mon = m_hwnd ? MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST)
                          : MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{ sizeof(mi) };
    if (GetMonitorInfoW(mon, &mi)) {
        int cx = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - physW) / 2;
        int cy = mi.rcWork.top  + ((mi.rcWork.bottom - mi.rcWork.top) - physH) / 2;
        appWin.Move({ cx, cy });
    }
}

void SetupWindow::UpdateMinWindowSizeForCurrentDpi() {
    auto appWin = AppWindow();
    if (!appWin) return;
    UINT dpi = 96u;
    if (auto xr = SetupRootGrid().XamlRoot()) {
        const double rs = xr.RasterizationScale();
        if (rs > 0.0) dpi = static_cast<UINT>(std::lround(rs * 96.0));
    } else if (m_hwnd) {
        dpi = GetDpiForWindow(m_hwnd);
    } else {
        dpi = GetDpiForSystem();
    }
    if (dpi < 96u || dpi > 576u) dpi = 96u;
    if (auto presenter = appWin.Presenter().try_as<OverlappedPresenter>()) {
        presenter.PreferredMinimumWidth(MulDiv(520, static_cast<int>(dpi), 96));
        presenter.PreferredMinimumHeight(MulDiv(440, static_cast<int>(dpi), 96));
    }
}

void SetupWindow::UpdateBrandIconsForCurrentDpi() {
    double scale = 1.0;
    if (auto xr = SetupRootGrid().XamlRoot()) {
        const double rs = xr.RasterizationScale();
        if (rs > 0.0) scale = rs;
    } else {
        UINT dpi = m_hwnd ? GetDpiForWindow(m_hwnd) : GetDpiForSystem();
        if (dpi > 0) scale = static_cast<double>(dpi) / 96.0;
    }

    auto assignIcon = [&](Image const& img, double dipSz, int& lastPx) {
        if (!img) return;
        const int targetPx = std::clamp(static_cast<int>(std::lround(dipSz * scale)), 16, 256);
        if (targetPx == lastPx) return;
        int bw = 0, bh = 0;
        std::vector<uint8_t> bgra;
        if (LoadEmbeddedAppIconPremulBGRA(bw, bh, bgra, targetPx) && bw > 0 && bh > 0) {
            winrt::Microsoft::UI::Xaml::Media::Imaging::WriteableBitmap bmp(bw, bh);
            auto pixelBuf = bmp.PixelBuffer();
            if (auto byteAccess = pixelBuf.try_as<::Windows::Storage::Streams::IBufferByteAccess>()) {
                uint8_t* dst = nullptr;
                if (SUCCEEDED(byteAccess->Buffer(&dst)) && dst &&
                    bgra.size() == static_cast<size_t>(bw) * static_cast<size_t>(bh) * 4u) {
                    std::memcpy(dst, bgra.data(), bgra.size());
                }
            }
            bmp.Invalidate();
            img.Source(bmp);
            lastPx = targetPx;
        }
    };

    assignIcon(SetupTitleBrandIcon(),  22.0, m_lastTitleIconPx);
    assignIcon(SetupBannerBrandIcon(), 44.0, m_lastBannerIconPx);
}

void SetupWindow::ConfigureAndStart(const SetupOptions& opts, std::function<void(int)> onExitCode) {
    m_opts       = opts;
    m_onExitCode = std::move(onExitCode);
    m_korean     = (i18n::GetActiveLanguageCode() == L"ko");
    auto L5 = [](const wchar_t* ko, const wchar_t* en, const wchar_t* ja, const wchar_t* zhCn, const wchar_t* zhTw) {
        return i18n::PickActive5(ko, en, ja, zhCn, zhTw);
    };

    ConfigureChrome();

    const std::wstring winTitle = m_opts.uninstall
        ? (std::wstring(L5(L"새옷 v", L"Uninstall Saeot v", L"Saeot v", L"卸载 Saeot v", L"解除安裝 Saeot v")) + kAppVersionW +
           L5(L" 제거", L"", L" アンインストール", L"", L""))
        : (std::wstring(L5(L"새옷 v", L"Saeot v", L"Saeot v", L"Saeot v", L"Saeot v")) + kAppVersionW +
           L5(L" 설치 마법사", L" Setup", L" セットアップ", L" 安装向导", L" 安裝精靈"));
    Title(W2H(winTitle));
    LblWindowTitle().Text(W2H(winTitle));

    LblHeaderTitle().Text(W2H(m_opts.uninstall
        ? std::wstring(L5(L"새옷 시스템 제거", L"Uninstall Saeot from Windows", L"Windows から Saeot をアンインストール", L"从 Windows 卸载 Saeot", L"從 Windows 解除安裝 Saeot"))
        : (std::wstring(L5(L"새옷 v", L"Install Saeot v", L"Saeot v", L"安装 Saeot v", L"安裝 Saeot v")) + kAppVersionW +
           L5(L" 설치", L"", L" インストール", L"", L""))));

    LblSetupFooterMeta().Text(W2H(std::wstring(L"v") + kAppVersionW + L" · " + GetArchTagW() +
                                  (kAppIsBetaBuild ? L" · Beta" : L" · Release") +
                                  L" · © " + SAEOT_COPYRIGHT_YEAR_W + L" sky923"));

    TxtSetupTerms().Text(W2H(i18n::Tr("terms.body")));
    SetCheckBoxLabel(ChkAgreeTerms(),
        m_opts.silent
            ? L5(L"[조용한 설치] 위 사용자 약관에 자동 동의하여 설치를 진행합니다.",
                 L"[Silent Install] User Terms automatically accepted.",
                 L"[サイレントインストール] 上記の利用規約に自動同意してインストールを続行します。",
                 L"[静默安装] 已自动同意上述用户条款并继续安装。",
                 L"[靜默安裝] 已自動同意上述使用者條款並繼續安裝。")
            : (kAppIsBetaBuild
                ? L5(L"위 베타 버전 사용자 약관을 모두 읽었으며 이에 동의합니다.",
                     L"I have read and agree to the Beta Version User Terms above.",
                     L"上記のベータ版利用規約をすべて読み、内容に同意します。",
                     L"我已阅读并同意上述测试版用户条款。",
                     L"我已閱讀並同意上述測試版使用者條款。")
                : L5(L"위 정식 버전 사용자 약관을 모두 읽었으며 이에 동의합니다.",
                     L"I have read and agree to the Release Version User Terms above.",
                     L"上記の正式版利用規約をすべて読み、内容に同意します。",
                     L"我已阅读并同意上述正式版用户条款。",
                     L"我已閱讀並同意上述正式版使用者條款。")));

    LblPathHeading().Text(W2H(L5(
        L"설치 위치 (기본 경로 권장):",
        L"Install Location (default recommended):",
        L"インストール先（既定パス推奨）:",
        L"安装目录（推荐使用默认路径）：",
        L"安裝位置（建議使用預設路徑）：")));
    TxtInstallDir().Text(W2H(m_opts.installDir));
    SetSetupButtonLabel(BtnBrowseDir(), L5(L"찾아보기...", L"Browse...", L"参照...", L"浏览...", L"瀏覽..."));
    LblPathNote().Text(W2H(L5(
        L"• 관리자 권한으로 시스템 폴더에 설치하며 AppContainer/LPAC 읽기·실행 권한(ACL)을 자동 구성합니다.\n"
        L"• 시스템 PATH, 시작 메뉴 바로가기, Windows 설정 > 설치된 앱 제거 항목을 자동 등록합니다.\n"
        L"• 작업 스케줄러 브로커를 등록해 일상 실행 시 UAC 팝업 없이 백그라운드 엔진을 시작합니다.",
        L"• Installs with Administrator privileges and configures AppContainer/LPAC Read+Execute ACLs.\n"
        L"• Registers system PATH, Start Menu shortcut, and Windows Settings > Installed Apps uninstaller.\n"
        L"• Registers the Task Scheduler broker so everyday launches require zero UAC prompts.",
        L"• 管理者権限でインストールし、AppContainer/LPAC の読み取り・実行権限（ACL）を自動設定します。\n"
        L"• システム PATH、スタートメニューショートカット、Windows 設定 > インストールされているアプリのアンインストーラーを自動登録します。\n"
        L"• タスクスケジューラブローカーを登録し、通常起動時は UAC 確認なしでバックグラウンドエンジンを起動します。",
        L"• 以管理员权限安装并自动配置 AppContainer/LPAC 读取和执行 ACL 权限。\n"
        L"• 自动注册系统 PATH、开始菜单快捷方式以及 Windows 设置 > 已安装的应用卸载项。\n"
        L"• 注册任务计划程序代理，使日常启动无需再次弹出 UAC 提示。",
        L"• 以系統管理員權限安裝並自動設定 AppContainer/LPAC 讀取與執行 ACL 權限。\n"
        L"• 自動登錄系統 PATH、開始功能表捷徑與 Windows 設定 > 已安裝的應用程式解除安裝項目。\n"
        L"• 登錄工作排程器代理，讓日常啟動無須再次彈出 UAC 提示。")));

    LblUninstTitle().Text(W2H(L5(
        L"새옷 (saeot)을 시스템에서 제거하시겠습니까?",
        L"Uninstall saeot from this PC?",
        L"この PC から saeot をアンインストールしますか？",
        L"确定要从此电脑卸载 saeot 吗？",
        L"確定要從這部電腦解除安裝 saeot 嗎？")));
    LblUninstBody().Text(W2H(
        std::wstring(L5(L"설치 위치: ", L"Install Location: ", L"インストール先: ", L"安装位置: ", L"安裝位置: ")) + m_opts.installDir +
        L5(L"\n\n제거를 진행하면 백그라운드 엔진을 종료하고 Windows 순정 ClearType/폰트 설정으로 완전히 복원한 뒤 "
           L"프로그램 파일, 캐시, PATH, 시작 메뉴 바로가기 및 등록 정보를 정리합니다.",
           L"\n\nUninstalling stops the background engine, restores native Windows ClearType/font settings, "
           L"and removes installed files, caches, PATH entry, shortcuts, and registry metadata.",
           L"\n\nアンインストールを実行するとバックグラウンドエンジンを停止し、Windows 標準の ClearType／フォント設定を完全に復元した上で、"
           L"プログラムファイル・キャッシュ・PATH・ショートカット・レジストリ情報を削除します。",
           L"\n\n卸载将停止后台引擎、完全恢复 Windows 原生 ClearType/字体设置，并清理程序文件、缓存、PATH、快捷方式及注册表信息。",
           L"\n\n解除安裝將停止背景引擎、完整還原 Windows 預設 ClearType／字型設定，並清理程式檔案、快取、PATH、捷徑與登錄檔資訊。")));
    SetCheckBoxLabel(ChkUninstallDeleteSettings(), L5(
        L"사용자 설정 및 로그 파일도 함께 삭제 (saeot.ini, font_sub.ini, logs)",
        L"Also delete user settings and logs (saeot.ini, font_sub.ini, logs)",
        L"ユーザー設定とログファイルも一緒に削除する（saeot.ini, font_sub.ini, logs）",
        L"同时删除用户设置和日志文件（saeot.ini、font_sub.ini、logs）",
        L"同時刪除使用者設定與記錄檔（saeot.ini、font_sub.ini、logs）"));
    LblUninstDataNote().Text(W2H(L5(
        L"체크 해제 시 개인 설정 파일(saeot.ini, font_sub.ini)만 남겨두고 프로그램·캐시·레지스트리는 모두 삭제합니다.",
        L"Uncheck to keep your settings (saeot.ini, font_sub.ini) for future reinstall while removing all program files, caches, and registry entries.",
        L"チェックを外すと個人設定ファイル（saeot.ini, font_sub.ini）のみを残し、プログラム・キャッシュ・レジストリをすべて削除します。",
        L"取消勾选将保留个人配置文件（saeot.ini、font_sub.ini），同时删除所有程序文件、缓存和注册表项。",
        L"取消勾選將保留個人設定檔（saeot.ini、font_sub.ini），同時刪除所有程式檔案、快取與登錄檔項目。")));

    SetSetupButtonLabel(BtnBack(),   L5(L"< 이전", L"< Back", L"< 戻る", L"< 上一步", L"< 上一步"));
    SetSetupButtonLabel(BtnCancel(), L5(L"취소", L"Cancel", L"キャンセル", L"取消", L"取消"));

    if (m_opts.silent) {
        m_silentStartTick = GetTickCount64();
        m_step = m_opts.uninstall ? 2 : 0;
        ChkAgreeTerms().IsChecked(true);
        ChkAgreeTerms().IsEnabled(false);
        PanelSilentProgress().Visibility(Visibility::Visible);
        LblSilentDir().Text(W2H(std::wstring(L5(L"설치 위치: ", L"Install Location: ", L"インストール先: ", L"安装目录: ", L"安裝位置: ")) + m_opts.installDir));
        FooterBar().Visibility(Visibility::Collapsed);
        UpdateStepUi();
        StartSetupWorker();
    } else if (m_opts.uninstall) {
        if (ShouldSkipUninstallConfirmPrompt(m_opts)) {
            // /DELETE-SETTINGS or /KEEP-SETTINGS decided policy upfront -> bypass confirmation step immediately!
            m_step = 2;
            UpdateStepUi();
            StartSetupWorker();
        } else {
            ChkUninstallDeleteSettings().IsChecked(true);
            m_step = 3;
            UpdateStepUi();
        }
    } else {
        m_step = 0;
        ChkAgreeTerms().IsChecked(false);
        UpdateStepUi();
    }
}

void SetupWindow::UpdateStepUi() {
    auto L5 = [](const wchar_t* ko, const wchar_t* en, const wchar_t* ja, const wchar_t* zhCn, const wchar_t* zhTw) {
        return i18n::PickActive5(ko, en, ja, zhCn, zhTw);
    };
    if (m_opts.silent) {
        if (m_opts.uninstall) {
            PanelTerms().Visibility(Visibility::Collapsed);
            PanelLocation().Visibility(Visibility::Collapsed);
            PanelUninstallConfirm().Visibility(Visibility::Collapsed);
            PanelProgress().Visibility(Visibility::Visible);
            LblHeaderSub().Text(W2H(L5(L"조용한 제거 진행 중...", L"Running silent uninstall...", L"サイレントアンインストールを実行中...", L"正在执行静默卸载...", L"正在執行靜默解除安裝...")));
        } else {
            PanelTerms().Visibility(Visibility::Visible);
            PanelLocation().Visibility(Visibility::Collapsed);
            PanelUninstallConfirm().Visibility(Visibility::Collapsed);
            PanelProgress().Visibility(Visibility::Collapsed);
            LblHeaderSub().Text(W2H(L5(
                L"조용한 설치 모드 — 사용자 약관 자동 동의 확인 및 설치 진행 중",
                L"Silent Install — User Terms auto-accepted, installing...",
                L"サイレントインストール — 利用規約自動同意でインストール中...",
                L"静默安装模式 — 已自动同意用户条款，正在安装...",
                L"靜默安裝模式 — 已自動同意使用者條款，正在安裝...")));
        }
        return;
    }

    PanelTerms().Visibility           (m_step == 0 ? Visibility::Visible : Visibility::Collapsed);
    PanelLocation().Visibility        (m_step == 1 ? Visibility::Visible : Visibility::Collapsed);
    PanelProgress().Visibility        (m_step == 2 ? Visibility::Visible : Visibility::Collapsed);
    PanelUninstallConfirm().Visibility(m_step == 3 ? Visibility::Visible : Visibility::Collapsed);

    if (m_step == 0) {
        LblHeaderSub().Text(W2H(L5(L"1 / 3 단계 — 사용자 약관 동의", L"Step 1 of 3 — User Terms Agreement", L"ステップ 1 / 3 — 利用規約への同意", L"第 1 / 3 步 — 同意用户条款", L"步驟 1 / 3 — 同意使用者條款")));
        BtnBack().Visibility(Visibility::Collapsed);
        SetSetupButtonLabel(BtnNext(), L5(L"다음 >", L"Next >", L"次へ >", L"下一步 >", L"下一步 >"));
        bool agreed = ChkAgreeTerms().IsChecked() && ChkAgreeTerms().IsChecked().GetBoolean();
        BtnNext().IsEnabled(agreed);
        BtnCancel().Visibility(Visibility::Visible);
        BtnCancel().IsEnabled(true);
    } else if (m_step == 1) {
        LblHeaderSub().Text(W2H(L5(L"2 / 3 단계 — 설치 위치 선택", L"Step 2 of 3 — Choose Install Location", L"ステップ 2 / 3 — インストール先の選択", L"第 2 / 3 步 — 选择安装位置", L"步驟 2 / 3 — 選擇安裝位置")));
        BtnBack().Visibility(Visibility::Visible);
        BtnBack().IsEnabled(true);
        SetSetupButtonLabel(BtnNext(), L5(L"설치", L"Install", L"インストール", L"安装", L"安裝"));
        BtnNext().IsEnabled(true);
        BtnCancel().Visibility(Visibility::Visible);
        BtnCancel().IsEnabled(true);
    } else if (m_step == 3) {
        LblHeaderSub().Text(W2H(L5(L"시스템 제거 확인", L"Confirm System Uninstall", L"アンインストールの確認", L"确认卸载", L"確認解除安裝")));
        BtnBack().Visibility(Visibility::Collapsed);
        SetSetupButtonLabel(BtnNext(), L5(L"제거", L"Uninstall", L"アンインストール", L"卸载", L"解除安裝"));
        BtnNext().IsEnabled(true);
        BtnCancel().Visibility(Visibility::Visible);
        BtnCancel().IsEnabled(true);
    } else {
        LblHeaderSub().Text(W2H(m_opts.uninstall
            ? L5(L"제거 진행 중...", L"Uninstalling saeot...", L"saeot をアンインストール中...", L"正在卸载 saeot...", L"正在解除安裝 saeot...")
            : L5(L"3 / 3 단계 — 설치 진행", L"Step 3 of 3 — Installing", L"ステップ 3 / 3 — インストール実行中", L"第 3 / 3 步 — 正在安装", L"步驟 3 / 3 — 正在安裝")));
        BtnBack().Visibility(Visibility::Collapsed);
        SetSetupButtonLabel(BtnNext(), L5(L"완료", L"Finish", L"完了", L"完成", L"完成"));
        BtnNext().IsEnabled(m_completed);
        BtnCancel().Visibility(m_completed ? Visibility::Collapsed : Visibility::Visible);
        BtnCancel().IsEnabled(!m_working);
    }
}

void SetupWindow::OnAgreeChanged(IInspectable const&, RoutedEventArgs const&) {
    if (!m_opts.silent && m_step == 0) {
        bool agreed = ChkAgreeTerms().IsChecked() && ChkAgreeTerms().IsChecked().GetBoolean();
        BtnNext().IsEnabled(agreed);
    }
}

void SetupWindow::OnBrowseDirClick(IInspectable const&, RoutedEventArgs const&) {
    if (m_browsing || m_working) return;
    m_browsing = true;
    BtnBrowseDir().IsEnabled(false);

    std::wstring cur(TxtInstallDir().Text());
    std::wstring picked = BrowseForFolder(m_hwnd, cur);
    if (!picked.empty()) {
        std::wstring norm = NormalizeDirectoryPathW(picked);
        size_t sl = norm.find_last_of(L"\\/");
        std::wstring leaf = (sl != std::wstring::npos) ? norm.substr(sl + 1) : norm;
        if (_wcsicmp(leaf.c_str(), L"saeot") != 0) {
            norm += L"\\saeot";
        }
        TxtInstallDir().Text(W2H(norm));
        PathErrorBar().IsOpen(false);
    }

    BtnBrowseDir().IsEnabled(true);
    m_browsing = false;
}

void SetupWindow::OnBackClick(IInspectable const&, RoutedEventArgs const&) {
    if (m_working) return;
    if (m_step == 1) {
        m_step = 0;
        UpdateStepUi();
    }
}

void SetupWindow::OnNextClick(IInspectable const&, RoutedEventArgs const&) {
    if (m_working) return;

    if (m_step == 0) {
        bool agreed = ChkAgreeTerms().IsChecked() && ChkAgreeTerms().IsChecked().GetBoolean();
        if (!agreed) return;
        m_step = 1;
        UpdateStepUi();
        return;
    }

    if (m_step == 1) {
        std::wstring chosen = NormalizeDirectoryPathW(std::wstring(TxtInstallDir().Text()));
        if (chosen.size() < 4 || chosen[1] != L':') {
            PathErrorBar().Title(W2H(i18n::PickActive5(
                L"올바르지 않은 설치 경로", L"Invalid Install Path", L"無効なインストールパス", L"无效的安装路径", L"無效的安裝路徑")));
            PathErrorBar().Message(W2H(i18n::PickActive5(
                L"드라이브 문자를 포함한 전체 경로(예: C:\\Program Files\\saeot)를 입력해 주세요.",
                L"Please enter a full path including drive letter (e.g. C:\\Program Files\\saeot).",
                L"ドライブ文字を含む完全なパス（例: C:\\Program Files\\saeot）を入力してください。",
                L"请输入包含盘符的完整路径（例如 C:\\Program Files\\saeot）。",
                L"請輸入包含磁碟機代號的完整路徑（例如 C:\\Program Files\\saeot）。")));
            PathErrorBar().IsOpen(true);
            return;
        }
        PathErrorBar().IsOpen(false);
        m_opts.installDir = chosen;
        m_step = 2;
        UpdateStepUi();
        StartSetupWorker();
        return;
    }

    if (m_step == 3) {
        const bool deleteSettings = ChkUninstallDeleteSettings().IsChecked() &&
                                    ChkUninstallDeleteSettings().IsChecked().GetBoolean();
        m_opts.userDataPolicy = deleteSettings
            ? UninstallUserDataPolicy::Delete
            : UninstallUserDataPolicy::Keep;
        m_step = 2;
        UpdateStepUi();
        StartSetupWorker();
        return;
    }

    if (m_step == 2 && m_completed) {
        FinishAndClose(m_succeeded ? 0 : 1);
    }
}

void SetupWindow::OnCancelClick(IInspectable const&, RoutedEventArgs const&) {
    if (m_working) return;
    FinishAndClose(1);
}

void SetupWindow::StartSetupWorker() {
    if (m_working) return;
    m_working   = true;
    m_completed = false;
    m_succeeded = false;
    UpdateStepUi();

    if (m_worker.joinable()) m_worker.join();

    const SetupOptions optsCopy = m_opts;
    const bool korean = m_korean;
    auto disp = m_dispatcher;

    m_worker = std::thread([this, disp, optsCopy, korean]() {
        auto onProgress = [this, disp](int pct, const std::wstring& msg) {
            if (m_closing.load() || !disp) return;
            disp.TryEnqueue([this, pct, msg]() {
                if (m_closing.load()) return;
                if (m_opts.silent && !m_opts.uninstall) {
                    ProgSilent().Value(pct);
                    LblSilentStatus().Text(W2H(msg));
                } else {
                    ProgMain().Value(pct);
                    LblProgStatus().Text(W2H(msg));
                }
            });
        };

        std::wstring err;
        UninstallCleanupReport cleanupRpt{};
        InstallOutcomeInfo installInfo{};
        bool ok = optsCopy.uninstall
            ? PerformSystemUninstall(optsCopy, korean, onProgress, err, &cleanupRpt)
            : PerformSystemInstall(optsCopy, korean, onProgress, err, &installInfo);

        if (!m_closing.load() && disp) {
            disp.TryEnqueue([this, ok, err = std::move(err), cleanupRpt, installInfo = std::move(installInfo)]() {
                if (m_closing.load()) return;
                m_working   = false;
                m_completed = true;
                m_succeeded = ok;

                if (m_opts.silent) {
                    if (!ok && !err.empty()) {
                        if (!m_opts.uninstall) LblSilentStatus().Text(W2H(err));
                        else                   LblProgStatus().Text(W2H(err));
                    }
                    const ULONGLONG elapsed = GetTickCount64() - m_silentStartTick;
                    const ULONGLONG waitMs  = (elapsed < 1800ULL) ? (1800ULL - elapsed) : 250ULL;
                    m_silentCloseTimer.Interval(std::chrono::milliseconds(waitMs));
                    m_silentCloseTimer.Start();
                    return;
                }

                auto L5 = [](const wchar_t* ko, const wchar_t* en, const wchar_t* ja, const wchar_t* zhCn, const wchar_t* zhTw) {
                    return i18n::PickActive5(ko, en, ja, zhCn, zhTw);
                };
                if (ok) {
                    SetupResultBar().Severity(InfoBarSeverity::Success);
                    SetupResultBar().Title(W2H(m_opts.uninstall
                        ? L5(L"제거 완료", L"Uninstall Complete", L"アンインストール完了", L"卸载完成", L"解除安裝完成")
                        : L5(L"설치 완료", L"Installation Complete", L"インストール完了", L"安装完成", L"安裝完成")));
                    if (m_opts.uninstall) {
                        std::wstring doneMsg = cleanupRpt.deletedUserSettings
                            ? L5(L"새옷 (saeot)과 사용자 설정·로그가 모두 깔끔하게 제거되었으며 Windows 순정 폰트 설정으로 복원되었습니다.",
                                 L"saeot and all user settings/logs were uninstalled cleanly and native Windows rendering has been restored.",
                                 L"saeot およびすべてのユーザー設定・ログを完全に削除し、Windows 標準レンダリングへ復元しました。",
                                 L"已彻底卸载 saeot 及所有用户设置与日志，并恢复 Windows 原生字体渲染。",
                                 L"已徹底解除安裝 saeot 與所有使用者設定及記錄檔，並還原 Windows 預設字型算繪。")
                            : L5(L"새옷 (saeot)이 깔끔하게 제거되었으며 Windows 순정 폰트 설정으로 복원되었습니다. (사용자 설정 파일 saeot.ini / font_sub.ini 보존)",
                                 L"saeot was uninstalled cleanly and native Windows rendering has been restored. (User settings saeot.ini / font_sub.ini kept)",
                                 L"saeot をアンインストールし、Windows 標準レンダリングへ復元しました。（ユーザー設定 saeot.ini / font_sub.ini は保持）",
                                 L"已卸载 saeot 并恢复 Windows 原生字体渲染。（已保留用户配置 saeot.ini / font_sub.ini）",
                                 L"已解除安裝 saeot 並還原 Windows 預設字型算繪。（已保留使用者設定檔 saeot.ini / font_sub.ini）");
                        if (cleanupRpt.rebootRecommended) {
                            doneMsg += L5(
                                L"\n일부 실행 중인 앱이 사용하던 훅 파일은 다음 Windows 재부팅 시 자동으로 완전 삭제됩니다.",
                                L"\nSome hook files in use by open apps are scheduled for automatic removal on the next Windows reboot.",
                                L"\n実行中のアプリが使用していた一部のフックファイルは、次回の Windows 再起動時に自動削除されます。",
                                L"\n部分正在运行的应用占用的钩子文件将在下次重启 Windows 时自动彻底删除。",
                                L"\n部分執行中應用程式佔用的掛鉤檔案已排程於下次重新開機時自動徹底刪除。");
                        }
                        SetupResultBar().Message(W2H(doneMsg));
                    } else {
                        SetupResultBar().Message(W2H(std::wstring(L5(
                            L"새옷 (saeot)이 성공적으로 설치되었습니다: ",
                            L"saeot has been installed cleanly to: ",
                            L"saeot のインストールが完了しました: ",
                            L"saeot 已成功安装至: ",
                            L"saeot 已成功安裝至: ")) + m_opts.installDir));
                    }
                } else {
                    SetupResultBar().Severity(InfoBarSeverity::Error);
                    SetupResultBar().Title(W2H(L5(L"오류가 발생했습니다", L"Setup Failed", L"エラーが発生しました", L"安装失败", L"安裝失敗")));
                    SetupResultBar().Message(W2H(err));
                }
                SetupResultBar().IsOpen(true);
                UpdateStepUi();

                if (ok && !m_opts.uninstall && !m_opts.silent) {
                    ShowPostInstallRestartDialog(installInfo);
                }
            });
        }
    });
}

void SetupWindow::ShowPostInstallRestartDialog(const InstallOutcomeInfo& info) {
    if (m_restartDialogOpen || m_closing.load()) return;
    auto xr = SetupRootGrid().XamlRoot();
    if (!xr) {
        if (m_dispatcher) {
            m_dispatcher.TryEnqueue(DispatcherQueuePriority::Low, [this, info]() {
                if (!m_closing.load() && SetupRootGrid().XamlRoot()) {
                    ShowPostInstallRestartDialog(info);
                }
            });
        }
        return;
    }
    m_restartDialogOpen = true;

    const bool dark = QuerySystemAppsDarkMode();
    const std::wstring targetVer = info.toVersion.empty() ? std::wstring(kAppVersionW) : info.toVersion;
    const auto aliveHooked = info.isUpgrade
        ? FilterStillRunningHookedProcesses(info.preUpgradeHooked)
        : std::vector<HookedProcessEntry>{};

    StackPanel root;
    root.Spacing(12);
    root.HorizontalAlignment(HorizontalAlignment::Stretch);

    const Color setupAccent = QuerySetupWindowsAccentColor();
    const SaeotThemePalette dlgPal = ComputeHarmonizedThemePalette(
        ThemeRgb{ setupAccent.R, setupAccent.G, setupAccent.B }, dark);
    Border banner;
    banner.CornerRadius({ 8, 8, 8, 8 });
    banner.Padding({ 14, 12, 14, 12 });
    banner.BorderThickness({ 1, 1, 1, 1 });
    banner.Background(winrt::Microsoft::UI::Xaml::Media::SolidColorBrush(
        Color{ 255, dlgPal.active.bg.r, dlgPal.active.bg.g, dlgPal.active.bg.b }));
    banner.BorderBrush(winrt::Microsoft::UI::Xaml::Media::SolidColorBrush(
        Color{ 255, dlgPal.active.border.r, dlgPal.active.border.g, dlgPal.active.border.b }));

    StackPanel bannerSp;
    bannerSp.Spacing(6);
    TextBlock hdrTb;
    hdrTb.FontSize(14);
    hdrTb.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    hdrTb.TextWrapping(TextWrapping::Wrap);
    hdrTb.Foreground(winrt::Microsoft::UI::Xaml::Media::SolidColorBrush(
        Color{ 255, dlgPal.active.title.r, dlgPal.active.title.g, dlgPal.active.title.b }));
    hdrTb.Text(W2H(info.isUpgrade
        ? i18n::TrFmt("gui.rst.setup_hdr_upgrade", targetVer.c_str())
        : i18n::TrFmt("gui.rst.setup_hdr_install", targetVer.c_str())));

    TextBlock bodyTb;
    bodyTb.FontSize(12.5);
    bodyTb.TextWrapping(TextWrapping::Wrap);
    bodyTb.Text(W2H(i18n::Tr("gui.rst.recommend_msg")));
    bannerSp.Children().Append(hdrTb);
    bannerSp.Children().Append(bodyTb);
    banner.Child(bannerSp);
    root.Children().Append(banner);

    if (!aliveHooked.empty()) {
        TextBlock listHdr;
        listHdr.FontSize(12);
        listHdr.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        listHdr.TextWrapping(TextWrapping::Wrap);
        listHdr.Text(W2H(i18n::TrFmt("gui.rst.setup_hooked_hdr", aliveHooked.size())));
        root.Children().Append(listHdr);

        ListView lv;
        lv.MaxHeight(150);
        lv.SelectionMode(ListViewSelectionMode::None);
        for (const auto& p : aliveHooked) {
            std::wstring line = p.procName + L"  (PID " + std::to_wstring(p.pid) + L", " + p.arch + L")";
            if (!p.windowTitle.empty()) line += L"  —  " + p.windowTitle;
            TextBlock tb;
            tb.Text(W2H(line));
            tb.FontSize(11.5);
            tb.TextTrimming(TextTrimming::CharacterEllipsis);
            lv.Items().Append(tb);
        }
        root.Children().Append(lv);
    }

    TextBlock hintTb;
    hintTb.FontSize(11.5);
    hintTb.Opacity(0.8);
    hintTb.TextWrapping(TextWrapping::Wrap);
    hintTb.Text(W2H(i18n::Tr("gui.rst.explorer_hint")));
    root.Children().Append(hintTb);

    ContentDialog dlg;
    dlg.XamlRoot(xr);
    dlg.RequestedTheme(dark ? ElementTheme::Dark : ElementTheme::Light);
    dlg.Title(box_value(W2H(info.isUpgrade
        ? i18n::Tr("gui.rst.setup_title_upgrade")
        : i18n::Tr("gui.rst.setup_title_install"))));
    dlg.Content(root);
    dlg.PrimaryButtonText(W2H(i18n::Tr("gui.rst.btn_restart_sys")));
    dlg.SecondaryButtonText(W2H(i18n::Tr("gui.rst.btn_restart_exp")));
    dlg.CloseButtonText(W2H(i18n::Tr("gui.rst.btn_later")));
    dlg.DefaultButton(ContentDialogButton::Close);

    auto asyncOp = dlg.ShowAsync();
    auto disp = m_dispatcher;
    asyncOp.Completed([this, disp](winrt::Windows::Foundation::IAsyncOperation<ContentDialogResult> const& op,
                                   winrt::Windows::Foundation::AsyncStatus status) {
        ContentDialogResult res = ContentDialogResult::None;
        if (status == winrt::Windows::Foundation::AsyncStatus::Completed) {
            try { res = op.GetResults(); } catch (...) {}
        }
        if (!disp || m_closing.load()) return;
        disp.TryEnqueue([this, res]() {
            m_restartDialogOpen = false;
            if (m_closing.load()) return;

            if (res == ContentDialogResult::Primary) {
                if (InitiateSystemRestart()) {
                    FinishAndClose(0);
                } else {
                    SetupResultBar().Severity(InfoBarSeverity::Warning);
                    SetupResultBar().Message(W2H(i18n::Tr("gui.rst.err_restart_sys")));
                    SetupResultBar().IsOpen(true);
                }
            } else if (res == ContentDialogResult::Secondary) {
                if (m_restartingExplorer) return;
                m_restartingExplorer = true;
                BtnNext().IsEnabled(false);
                SetupResultBar().Severity(InfoBarSeverity::Informational);
                SetupResultBar().Message(W2H(i18n::Tr("gui.rst.msg_restarting_exp")));
                SetupResultBar().IsOpen(true);

                if (m_explorerWorker.joinable()) m_explorerWorker.join();
                auto d = m_dispatcher;
                m_explorerWorker = std::thread([this, d]() {
                    const bool okExp = RestartExplorerShellGracefully();
                    if (!d || m_closing.load()) return;
                    d.TryEnqueue([this, okExp]() {
                        m_restartingExplorer = false;
                        if (m_closing.load()) return;
                        BtnNext().IsEnabled(true);
                        SetupResultBar().Severity(okExp ? InfoBarSeverity::Success : InfoBarSeverity::Warning);
                        SetupResultBar().Message(W2H(i18n::Tr(okExp ? "gui.rst.msg_restarted_exp" : "gui.rst.err_restart_exp")));
                        SetupResultBar().IsOpen(true);
                    });
                });
            }
        });
    });
}

void SetupWindow::FinishAndClose(int exitCode) {
    m_closing.store(true);
    if (m_onExitCode) {
        m_onExitCode(exitCode);
    }
    Close();
    Application::Current().Exit();
}

} // namespace winrt::SaeotWinUI::implementation
