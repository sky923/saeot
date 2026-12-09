// saeot (새옷) System Tray Controller & Live macOS Font Control Panel
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#include <dwmapi.h>

#include "../common/saeot_shared.h"
#include "../common/saeot_config.h"
#include "../common/saeot_safety.h"
#include "../common/saeot_i18n.h"
#include "../engine/macos_freetype_engine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "dwmapi.lib")

using namespace saeot;

namespace {

constexpr UINT WM_TRAYICON          = WM_APP + 100;
constexpr UINT kTrayIconId          = 1;
constexpr UINT_PTR kSyncTimerId     = 10;
constexpr UINT_PTR kTrayRetryTimerId = 11;
constexpr int  kHotkeyEmergency     = 9001; // Ctrl + Alt + Shift + F12

UINT g_wmTaskbarCreated = 0;

enum TrayVisualState {
    kVisualStopped  = 0, // Service not running or emergency stopped (Amber)
    kVisualInactive = 1, // Service running, bypassed to Windows native (Gray)
    kVisualActive   = 2  // Service running, macOS FreeType active (Green)
};

enum MenuCmd : UINT {
    kCmdToggleActive     = 1001,
    kCmdOpenPreview      = 1002,
    kCmdPresetSequoia    = 1010,
    kCmdPresetLight      = 1011,
    kCmdPresetStrong     = 1012,
    kCmdPresetClassic    = 1013,
    kCmdPixelGrayscale   = 1030,
    kCmdPixelLcdRgb      = 1031,
    kCmdPixelLcdBgr      = 1032,
    kCmdPixelAliased     = 1033,
    kCmdResetDefaults    = 1040,
    kCmdEmergencyStop    = 1020,
    kCmdStopAll          = 1021,
    kCmdExitTrayOnly     = 1099
};

enum CtrlId : int {
    kCtrlPresetLabel        = 2000,
    kCtrlPresetCombo        = 2001,
    kCtrlPixelModeLabel     = 2012,
    kCtrlPixelModeCombo     = 2013,
    kCtrlHintingLabel       = 2014,
    kCtrlHintingCombo       = 2015,
    kCtrlSubpixelLabel      = 2016,
    kCtrlSubpixelCombo      = 2017,
    kCtrlLcdFilterLabel     = 2018,
    kCtrlLcdFilterCombo     = 2019,
    kCtrlLangLabel          = 2023,
    kCtrlLangCombo          = 2024,
    kCtrlColorEmojiChk      = 2020,
    kCtrlTitlebarEmojiChk   = 2008,
    kCtrlIgnoreEbdtChk      = 2026,
    kCtrlEbdtStatusBtn      = 2027,
    kCtrlEbdtRefreshBtn     = 2028,
    kCtrlStemSlider         = 2002,
    kCtrlGammaSlider        = 2003,
    kCtrlContrastSlider     = 2004,
    kCtrlDarkContrastSlider = 2021,
    kCtrlStemLabel          = 2005,
    kCtrlGammaLabel         = 2006,
    kCtrlContrastLabel      = 2007,
    kCtrlDarkContrastLabel  = 2022,
    kCtrlApplyBtn           = 2009,
    kCtrlToggleBtn          = 2010,
    kCtrlResetBtn           = 2025,
    kCtrlRevertBtn          = 2011
};

struct TrayAppState {
    HINSTANCE hInst = nullptr;
    HWND hwndTray = nullptr;
    HWND hwndPreview = nullptr;
    HFONT uiFont = nullptr;
    HFONT uiBoldFont = nullptr;
    UINT currentDpi = 96;
    HICON iconActive = nullptr;
    HICON iconInactive = nullptr;
    HICON iconStopped = nullptr;
    NOTIFYICONDATAW nid{};
    SharedControlHandle shared;
    SaeotConfig editingCfg{};
    SaeotGeneralSettings generalSettings{};
    std::vector<std::wstring> userExclusions;
    std::vector<i18n::LanguageDescriptor> langList;
    MacOSFreeTypeEngine previewEngine;
    uint64_t previewFaceKey = 0;

    // Cached preview DIB so idle repaints cost 0% CPU!
    std::vector<uint8_t> cachedPreviewBgra;
    int cachedPreviewW = 0;
    int cachedPreviewH = 0;
    UINT cachedPreviewDpi = 96;
    bool previewDirty = true;

    TrayVisualState lastVisualState = kVisualStopped;
    bool trayIconAdded = false;
    uint32_t lastObservedGen = 0;
    LONG lastObservedProcs = -1;
    LONG lastObservedEbdtCached = -1;
    LONG64 lastObservedEbdtHits = -1;
    EbdtMirrorSummary ebdtSummary{};
    bool ebdtSummaryLoaded = false;
};

TrayAppState g_app;

inline int ScaleDpi(int px, UINT dpi) noexcept {
    return MulDiv(px, static_cast<int>(dpi > 0 ? dpi : 96u), 96);
}

void RecreateUiFontsForDpi(UINT dpi) {
    if (dpi == 0) dpi = 96;
    g_app.currentDpi = dpi;
    if (g_app.uiFont) { DeleteObject(g_app.uiFont); g_app.uiFont = nullptr; }
    if (g_app.uiBoldFont) { DeleteObject(g_app.uiBoldFont); g_app.uiBoldFont = nullptr; }

    g_app.uiFont = CreateFontW(-ScaleDpi(13, dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    g_app.uiBoldFont = CreateFontW(-ScaleDpi(15, dpi), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

int PixelModeToComboIndex(uint32_t renderMode) noexcept {
    switch (renderMode) {
        case kRenderModeMacOSGrayscale:     return 0;
        case kRenderModeMacOSClassicLCD:    return 1;
        case kRenderModeMacOSClassicLCDBGR: return 2;
        case kRenderModeAliasedMono:        return 3;
        default:                            return 0;
    }
}

uint32_t ComboIndexToPixelMode(int idx) noexcept {
    switch (idx) {
        case 0: return kRenderModeMacOSGrayscale;
        case 1: return kRenderModeMacOSClassicLCD;
        case 2: return kRenderModeMacOSClassicLCDBGR;
        case 3: return kRenderModeAliasedMono;
        default: return kRenderModeMacOSGrayscale;
    }
}

int SubpixelPhasesToComboIndex(uint32_t phases) noexcept {
    switch (phases) {
        case 1: return 0;
        case 2: return 1;
        case 4: return 2;
        case 8: return 3;
        default: return 2;
    }
}

uint32_t ComboIndexToSubpixelPhases(int idx) noexcept {
    static constexpr uint32_t kMap[4] = { 1, 2, 4, 8 };
    return (idx >= 0 && idx < 4) ? kMap[idx] : 4u;
}

void PersistCurrentSettings() {
    SaveConfigToIni(GetDefaultConfigPath(), g_app.editingCfg, g_app.userExclusions, &g_app.generalSettings);
}

void RefreshEbdtMirrorStatus(bool ensureCached, bool forceRebuild = false) {
    g_app.ebdtSummary = forceRebuild
        ? RebuildSystemEbdtCache()
        : InspectSystemEbdtMirrorStatus(ensureCached);
    g_app.ebdtSummaryLoaded = true;
    if (g_app.shared.IsValid() && !g_app.shared.IsReadOnly()) {
        InterlockedExchange(&g_app.shared.Get()->ebdtTotalFonts, static_cast<LONG>(g_app.ebdtSummary.totalFonts));
        InterlockedExchange(&g_app.shared.Get()->ebdtCachedMirrors, static_cast<LONG>(g_app.ebdtSummary.validCount));
        if (forceRebuild) {
            g_app.shared.NotifyDisplayChanged();
        }
    }
}

TrayVisualState QueryVisualState();

void ShowEbdtMirrorStatusDialog(HWND owner) {
    RefreshEbdtMirrorStatus(true);
    if (owner && IsWindow(owner)) {
        InvalidateRect(owner, nullptr, FALSE);
    }

    const bool engineActive = (QueryVisualState() == kVisualActive);
    const bool ebdtActive   = engineActive && (g_app.editingCfg.ignoreEmbeddedBitmaps != 0);
    const LONG64 hits       = g_app.shared.IsValid() ? g_app.shared.Get()->totalEbdtMirrorRedirects : 0LL;

    std::wstring body;
    if (g_app.ebdtSummary.totalFonts == 0) {
        body += i18n::Tr("gui.ebdt.ind_empty") + L"\n";
    } else if (ebdtActive && g_app.ebdtSummary.AllValid()) {
        body += i18n::Tr("gui.ebdt.dlg_hdr_active");
    } else if (!g_app.ebdtSummary.AllValid()) {
        body += i18n::Tr("gui.ebdt.dlg_hdr_warn");
    } else {
        body += i18n::Tr("gui.ebdt.dlg_hdr_standby");
    }

    body += i18n::TrFmt("gui.ebdt.dlg_meta",
        g_app.ebdtSummary.totalFonts, g_app.ebdtSummary.validCount, g_app.ebdtSummary.totalFonts, hits);

    for (const auto& f : g_app.ebdtSummary.fonts) {
        std::wstring badge;
        if (!f.mirrorValid) {
            badge = i18n::Tr("gui.ebdt.row_invalid");
        } else if (ebdtActive) {
            badge = i18n::Tr("gui.ebdt.row_active");
        } else {
            badge = i18n::Tr("gui.ebdt.row_standby");
        }
        std::wstring mirrorLeaf = f.mirrorPath;
        size_t sl = mirrorLeaf.find_last_of(L"\\/");
        if (sl != std::wstring::npos) mirrorLeaf = mirrorLeaf.substr(sl + 1);

        wchar_t line[512]{};
        swprintf_s(line, L"%s  %s (%uf)  ->  %s\n",
            badge.c_str(), f.fileName.c_str(), f.subFaceCount,
            mirrorLeaf.empty() ? L"-" : mirrorLeaf.c_str());
        body += line;
    }

    MessageBoxW(owner, body.c_str(), i18n::Tr("gui.ebdt.dlg_title").c_str(), MB_OK | MB_ICONINFORMATION);
}

// Creates a crisp 32x32 32-bit ARGB antialiased status badge icon for the tray & window
HICON CreateStatusBadgeIcon(COLORREF bgColor, bool isWarning, bool isActive) {
    constexpr int S = 32;
    HDC screenDC = GetDC(nullptr);
    HDC memDC = CreateCompatibleDC(screenDC);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = S;
    bmi.bmiHeader.biHeight      = -S;
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    uint8_t* bits = nullptr;
    HBITMAP hColor = CreateDIBSection(memDC, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits), nullptr, 0);
    HBITMAP hMask  = CreateBitmap(S, S, 1, 1, nullptr);

    HICON result = nullptr;
    if (hColor && bits && hMask) {
        std::memset(bits, 0, S * S * 4);
        const uint8_t bgR = GetRValue(bgColor);
        const uint8_t bgG = GetGValue(bgColor);
        const uint8_t bgB = GetBValue(bgColor);

        const float half = 13.5f;
        const float rad  = 7.0f;
        const float cx   = 15.5f;
        const float cy   = 15.5f;

        for (int y = 0; y < S; ++y) {
            for (int x = 0; x < S; ++x) {
                float dx = std::fabs(static_cast<float>(x) - cx) - (half - rad);
                float dy = std::fabs(static_cast<float>(y) - cy) - (half - rad);
                float dist = std::sqrt(std::max(dx, 0.0f) * std::max(dx, 0.0f) +
                                       std::max(dy, 0.0f) * std::max(dy, 0.0f)) +
                             std::min(std::max(dx, dy), 0.0f) - rad;
                float alpha = std::clamp(0.5f - dist, 0.0f, 1.0f);
                if (alpha <= 0.0f) continue;

                float shade = 1.05f - 0.12f * (static_cast<float>(y) / static_cast<float>(S));
                uint8_t r = static_cast<uint8_t>(std::clamp(static_cast<int>(bgR * shade), 0, 255));
                uint8_t g = static_cast<uint8_t>(std::clamp(static_cast<int>(bgG * shade), 0, 255));
                uint8_t b = static_cast<uint8_t>(std::clamp(static_cast<int>(bgB * shade), 0, 255));
                uint8_t a = static_cast<uint8_t>(std::lround(alpha * 255.0f));

                uint8_t* p = bits + (y * S + x) * 4;
                p[0] = b; p[1] = g; p[2] = r; p[3] = a;
            }
        }

        auto setWhitePx = [&](int x, int y, uint8_t a = 255) {
            if (x < 0 || x >= S || y < 0 || y >= S) return;
            uint8_t* p = bits + (y * S + x) * 4;
            uint32_t fg = isActive ? 255u : (isWarning ? 255u : 230u);
            uint32_t inv = 255u - a;
            p[0] = static_cast<uint8_t>((fg * a + p[0] * inv) / 255u);
            p[1] = static_cast<uint8_t>((fg * a + p[1] * inv) / 255u);
            p[2] = static_cast<uint8_t>((fg * a + p[2] * inv) / 255u);
            p[3] = std::max(p[3], a);
        };

        if (isWarning) {
            for (int y = 7; y <= 18; ++y)
                for (int x = 14; x <= 17; ++x) setWhitePx(x, y);
            for (int y = 21; y <= 24; ++y)
                for (int x = 14; x <= 17; ++x) setWhitePx(x, y);
        } else {
            // Bold geometric "A" symbol
            for (int y = 7; y <= 23; ++y) {
                float t = static_cast<float>(y - 7) / 16.0f;
                float leftX  = 15.5f - t * 6.8f;
                float rightX = 15.5f + t * 6.8f;
                for (int x = 6; x <= 25; ++x) {
                    float dL = std::fabs(static_cast<float>(x) - leftX);
                    float dR = std::fabs(static_cast<float>(x) - rightX);
                    float d  = std::min(dL, dR);
                    bool bar = (y >= 17 && y <= 19 && x >= static_cast<int>(leftX) && x <= static_cast<int>(rightX));
                    if (bar) {
                        setWhitePx(x, y, 255);
                    } else if (d < 1.9f) {
                        float cov = std::clamp((1.9f - d) / 0.9f, 0.0f, 1.0f);
                        setWhitePx(x, y, static_cast<uint8_t>(cov * 255.0f));
                    }
                }
            }
        }

        ICONINFO ii{};
        ii.fIcon    = TRUE;
        ii.hbmMask  = hMask;
        ii.hbmColor = hColor;
        result = CreateIconIndirect(&ii);
    }

    if (hMask)  DeleteObject(hMask);
    if (hColor) DeleteObject(hColor);
    if (memDC)  DeleteDC(memDC);
    if (screenDC) ReleaseDC(nullptr, screenDC);
    return result ? result : LoadIconW(nullptr, IDI_APPLICATION);
}

bool IsServiceRunning() {
    if (!g_app.shared.IsValid()) {
        g_app.shared.OpenExisting(false);
    }
    if (!g_app.shared.IsValid()) return false;
    LONG pid = g_app.shared.Get()->servicePid;
    return pid > 0 && IsProcessAlive(static_cast<DWORD>(pid));
}

bool IsServiceElevated() {
    if (!g_app.shared.IsValid()) return IsCurrentProcessElevated();
    return g_app.shared.Get()->serviceElevated != 0;
}

TrayVisualState QueryVisualState() {
    if (!IsServiceRunning()) return kVisualStopped;
    if (g_app.shared.Get()->emergencyKill != 0) return kVisualStopped;
    return g_app.shared.IsRenderingActive() ? kVisualActive : kVisualInactive;
}

HICON GetIconForState(TrayVisualState st) {
    switch (st) {
        case kVisualActive:   return g_app.iconActive;
        case kVisualInactive: return g_app.iconInactive;
        default:              return g_app.iconStopped;
    }
}

void LaunchBackgroundServiceIfNeeded() {
    if (IsServiceRunning()) return;
    std::wstring svcPath = GetExecutableDirectory() + L"\\saeot_svc.exe";
    if (GetFileAttributesW(svcPath.c_str()) == INVALID_FILE_ATTRIBUTES) return;

    std::wstring cmd = L"\"" + svcPath + L"\" --daemon";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, DETACHED_PROCESS, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        for (int i = 0; i < 15; ++i) {
            Sleep(60);
            if (!g_app.shared.IsValid()) g_app.shared.OpenExisting(false);
            if (IsServiceRunning()) break;
        }
    }
}

void StopBackgroundServiceCleanly() {
    HANDLE ev = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Local\\SaeotDaemonStopEvent");
    if (ev) {
        SetEvent(ev);
        CloseHandle(ev);
        Sleep(300);
    }
}

void ShowTrayBalloon(const std::wstring& title, const std::wstring& msg, DWORD flags = NIIF_INFO) {
    NOTIFYICONDATAW nid = g_app.nid;
    nid.uFlags = NIF_INFO;
    wcsncpy_s(nid.szInfoTitle, title.c_str(), _TRUNCATE);
    wcsncpy_s(nid.szInfo, msg.c_str(), _TRUNCATE);
    nid.dwInfoFlags = flags;
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

std::wstring BuildTrayTooltip(TrayVisualState st) {
    if (st == kVisualActive) {
        std::wstring pName = PresetToName(static_cast<SaeotPreset>(g_app.editingCfg.preset));
        std::wstring priv  = IsServiceElevated() ? i18n::Tr("tray.priv.admin") : i18n::Tr("tray.priv.user");
        return i18n::TrFmt("tray.tip.active", pName.c_str(), priv.c_str());
    }
    if (st == kVisualInactive) {
        return i18n::Tr("tray.tip.inactive");
    }
    return i18n::Tr("tray.tip.stopped");
}

bool EnsureTrayIconAdded() {
    if (!g_app.hwndTray || !IsWindow(g_app.hwndTray)) return false;

    TrayVisualState st = QueryVisualState();
    g_app.lastVisualState = st;

    g_app.nid = {};
    g_app.nid.cbSize           = sizeof(g_app.nid);
    g_app.nid.hWnd             = g_app.hwndTray;
    g_app.nid.uID              = kTrayIconId;
    g_app.nid.uFlags           = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_app.nid.uCallbackMessage = WM_TRAYICON;
    g_app.nid.hIcon            = GetIconForState(st);
    wcsncpy_s(g_app.nid.szTip, BuildTrayTooltip(st).c_str(), _TRUNCATE);

    if (Shell_NotifyIconW(NIM_ADD, &g_app.nid)) {
        g_app.trayIconAdded = true;
        KillTimer(g_app.hwndTray, kTrayRetryTimerId);
        return true;
    }

    // At Windows logon via Task Scheduler, explorer.exe's taskbar (Shell_TrayWnd) may not exist yet.
    // Keep retrying every 500ms (and also listen for WM_TASKBARCREATED) until registration succeeds!
    g_app.trayIconAdded = false;
    SetTimer(g_app.hwndTray, kTrayRetryTimerId, 500, nullptr);
    return false;
}

void UpdateTrayIconAndTitle() {
    TrayVisualState st = QueryVisualState();
    g_app.lastVisualState = st;

    std::wstring tip = BuildTrayTooltip(st);
    g_app.nid.hIcon = GetIconForState(st);
    wcsncpy_s(g_app.nid.szTip, tip.c_str(), _TRUNCATE);

    if (!g_app.trayIconAdded) {
        EnsureTrayIconAdded();
    } else {
        NOTIFYICONDATAW nid = g_app.nid;
        nid.uFlags = NIF_ICON | NIF_TIP;
        if (!Shell_NotifyIconW(NIM_MODIFY, &nid)) {
            g_app.trayIconAdded = false;
            EnsureTrayIconAdded();
        }
    }

    if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
        HICON wIcon = GetIconForState(st);
        SendMessageW(g_app.hwndPreview, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(wIcon));
        SendMessageW(g_app.hwndPreview, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(wIcon));

        std::wstring winTitle;
        if (st == kVisualActive) {
            std::wstring pName = PresetToName(static_cast<SaeotPreset>(g_app.editingCfg.preset));
            winTitle = i18n::TrFmt("app.title.active", pName.c_str());
        } else if (st == kVisualInactive) {
            winTitle = i18n::Tr("app.title.inactive");
        } else {
            winTitle = i18n::Tr("app.title.stopped");
        }
        SetWindowTextW(g_app.hwndPreview, winTitle.c_str());
    }
}

void PopulateLocalizedControlStrings(HWND hwnd);
void SyncPreviewControls(HWND hwnd);

void TriggerInstantRevertToNative(bool isEmergency) {
    g_app.generalSettings.enabled = false;
    SaveEnabledStateToIni(false);
    if (g_app.shared.IsValid()) {
        if (isEmergency) g_app.shared.TriggerEmergencyKill();
        else             g_app.shared.SetEnabled(false);
    }
    NativeRegistryGuard::RestoreNativeWindowsSettings();
    BroadcastSystemFontRefresh();
    UpdateTrayIconAndTitle();

    if (isEmergency) {
        LogMessage(L"Tray", L"Emergency Kill triggered. Reverted to native Windows rendering.");
        ShowTrayBalloon(i18n::Tr("balloon.kill.title"), i18n::Tr("balloon.kill.msg"), NIIF_WARNING);
    } else {
        ShowTrayBalloon(i18n::Tr("balloon.off.title"), i18n::Tr("balloon.off.msg"), NIIF_INFO);
    }
    if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
        SyncPreviewControls(g_app.hwndPreview);
        InvalidateRect(g_app.hwndPreview, nullptr, TRUE);
    }
}

void EnableMacOSRendering() {
    g_app.generalSettings.enabled = true;
    PersistCurrentSettings();
    LaunchBackgroundServiceIfNeeded();
    if (!g_app.shared.IsValid()) {
        g_app.shared.CreateOrOpen(false);
    }
    if (g_app.shared.IsValid()) {
        g_app.shared.UpdateConfig(g_app.editingCfg);
        g_app.shared.SetEnabled(true);
    }
    if (g_app.editingCfg.forceDisableClearType) {
        NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(g_app.editingCfg);
    }
    BroadcastSystemFontRefresh();
    UpdateTrayIconAndTitle();

    ShowTrayBalloon(
        i18n::Tr("balloon.active.title"),
        IsServiceElevated() ? i18n::Tr("balloon.active.admin") : i18n::Tr("balloon.active.user"),
        NIIF_INFO);

    if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
        SyncPreviewControls(g_app.hwndPreview);
        InvalidateRect(g_app.hwndPreview, nullptr, TRUE);
    }
}

void ApplyPreset(SaeotPreset preset) {
    uint32_t keepTb   = g_app.editingCfg.enableTitlebarEmoji;
    uint32_t keepEm   = g_app.editingCfg.enableColorEmoji;
    uint32_t keepEbdt = g_app.editingCfg.ignoreEmbeddedBitmaps;
    g_app.editingCfg = MakePresetConfig(preset);
    g_app.editingCfg.enableTitlebarEmoji   = keepTb;
    g_app.editingCfg.enableColorEmoji      = keepEm;
    g_app.editingCfg.ignoreEmbeddedBitmaps = keepEbdt;
    g_app.previewDirty = true;
    if (g_app.shared.IsValid()) {
        g_app.shared.UpdateConfig(g_app.editingCfg);
    }
    PersistCurrentSettings();
    if (QueryVisualState() == kVisualActive && g_app.editingCfg.forceDisableClearType) {
        NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(g_app.editingCfg);
    }
    BroadcastSystemFontRefresh();
    UpdateTrayIconAndTitle();
    if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
        SyncPreviewControls(g_app.hwndPreview);
        InvalidateRect(g_app.hwndPreview, nullptr, FALSE);
    }
}

void ApplyPixelModeQuick(SaeotRenderMode mode) {
    g_app.editingCfg.renderMode = mode;
    g_app.editingCfg.preset = kPresetCustom;
    g_app.previewDirty = true;
    if (g_app.shared.IsValid()) {
        g_app.shared.UpdateConfig(g_app.editingCfg);
    }
    PersistCurrentSettings();
    if (QueryVisualState() == kVisualActive && g_app.editingCfg.forceDisableClearType) {
        NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(g_app.editingCfg);
    }
    BroadcastSystemFontRefresh();
    UpdateTrayIconAndTitle();
    if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
        SyncPreviewControls(g_app.hwndPreview);
        InvalidateRect(g_app.hwndPreview, nullptr, FALSE);
    }
}

void PerformResetToDefaults(bool showNotification) {
    g_app.editingCfg = ResetConfigToDefaults(true);
    g_app.previewDirty = true;
    if (g_app.shared.IsValid()) {
        g_app.shared.UpdateConfig(g_app.editingCfg);
    }
    if (QueryVisualState() == kVisualActive && g_app.editingCfg.forceDisableClearType) {
        NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(g_app.editingCfg);
    }
    BroadcastSystemFontRefresh();
    UpdateTrayIconAndTitle();
    if (showNotification) {
        ShowTrayBalloon(i18n::Tr("balloon.reset.title"), i18n::Tr("balloon.reset.msg"), NIIF_INFO);
    }
    if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
        SyncPreviewControls(g_app.hwndPreview);
        InvalidateRect(g_app.hwndPreview, nullptr, TRUE);
    }
}

bool LoadPreviewFont() {
    if (g_app.previewFaceKey != 0) return true;
    g_app.previewEngine.Initialize();

    const wchar_t* candidates[] = {
        L"C:\\Windows\\Fonts\\malgun.ttf",
        L"C:\\Windows\\Fonts\\segoeui.ttf",
        L"C:\\Windows\\Fonts\\arial.ttf"
    };
    for (const wchar_t* p : candidates) {
        if (GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES) {
            uint64_t key = ComputeFontKeyHash(p, wcslen(p) * sizeof(wchar_t), 0xA11CE01ULL);
            if (g_app.previewEngine.LoadFaceFromFile(key, p, 0)) {
                g_app.previewFaceKey = key;
                return true;
            }
        }
    }
    return false;
}

void RebuildPreviewBitmapIfNeeded(int panelW, int panelH, UINT dpi) {
    if (!g_app.previewDirty && g_app.cachedPreviewW == panelW && g_app.cachedPreviewH == panelH &&
        g_app.cachedPreviewDpi == dpi && !g_app.cachedPreviewBgra.empty()) {
        return;
    }

    g_app.cachedPreviewW = panelW;
    g_app.cachedPreviewH = panelH;
    g_app.cachedPreviewDpi = dpi;
    g_app.cachedPreviewBgra.assign(static_cast<size_t>(panelW) * static_cast<size_t>(panelH) * 4u, 255);
    const int halfW = panelW / 2;
    const float dpiScale = static_cast<float>(dpi > 0 ? dpi : 96u) / 96.0f;

    for (int y = 0; y < panelH; ++y) {
        uint8_t* row = g_app.cachedPreviewBgra.data() + static_cast<size_t>(y) * static_cast<size_t>(panelW) * 4u;
        for (int x = 0; x < panelW; ++x) {
            uint8_t* p = row + static_cast<size_t>(x) * 4u;
            if (x < halfW) {
                p[0] = 255; p[1] = 255; p[2] = 255; p[3] = 255;
            } else {
                p[0] = 30;  p[1] = 28;  p[2] = 28;  p[3] = 255;
            }
        }
    }

    if (LoadPreviewFont()) {
        g_app.previewEngine.UpdateConfig(g_app.editingCfg, 0);

        std::wstring title = i18n::Tr("gui.preview.title");
        const wchar_t* line1 = L"새옷 (saeot) 다람쥐 헌 쳇바퀴에 타고파 \U0001F600\U0001F680\U0001F34E\u2728\u2764\uFE0F";
        const wchar_t* line2 = L"The quick brown fox jumps over the lazy dog 0123456789";
        const wchar_t* line3 = L"const auto font = saeot::macOS(FreeType, /*ClearType=*/false); \U0001F389";

        auto drawSide = [&](float offsetX, uint8_t r, uint8_t g, uint8_t b) {
            g_app.previewEngine.RenderStringToBGRA(g_app.previewFaceKey, title.c_str(), title.size(), 12.0f * dpiScale, kSynthBold,
                offsetX + 14.0f * dpiScale, 25.0f * dpiScale, r, g, b, g_app.cachedPreviewBgra.data(), panelW, panelH, panelW * 4);
            g_app.previewEngine.RenderStringToBGRA(g_app.previewFaceKey, line1, wcslen(line1), 16.5f * dpiScale, kSynthNone,
                offsetX + 14.0f * dpiScale, 62.0f * dpiScale, r, g, b, g_app.cachedPreviewBgra.data(), panelW, panelH, panelW * 4);
            g_app.previewEngine.RenderStringToBGRA(g_app.previewFaceKey, line2, wcslen(line2), 13.5f * dpiScale, kSynthNone,
                offsetX + 14.0f * dpiScale, 99.0f * dpiScale, r, g, b, g_app.cachedPreviewBgra.data(), panelW, panelH, panelW * 4);
            g_app.previewEngine.RenderStringToBGRA(g_app.previewFaceKey, line3, wcslen(line3), 12.0f * dpiScale, kSynthNone,
                offsetX + 14.0f * dpiScale, 134.0f * dpiScale, r, g, b, g_app.cachedPreviewBgra.data(), panelW, panelH, panelW * 4);
        };

        drawSide(0.0f, 24, 24, 28);
        drawSide(static_cast<float>(halfW), 242, 242, 247);
    }

    g_app.previewDirty = false;
}

void PopulateLocalizedControlStrings(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) return;

    SetDlgItemTextW(hwnd, kCtrlPresetLabel,      i18n::Tr("gui.lbl.style").c_str());
    SetDlgItemTextW(hwnd, kCtrlPixelModeLabel,   i18n::Tr("gui.lbl.pixel").c_str());
    SetDlgItemTextW(hwnd, kCtrlHintingLabel,     i18n::Tr("gui.lbl.hinting").c_str());
    SetDlgItemTextW(hwnd, kCtrlSubpixelLabel,    i18n::Tr("gui.lbl.subpixel").c_str());
    SetDlgItemTextW(hwnd, kCtrlLcdFilterLabel,   i18n::Tr("gui.lbl.lcdfilter").c_str());
    SetDlgItemTextW(hwnd, kCtrlLangLabel,        i18n::Tr("gui.lbl.language").c_str());
    SetDlgItemTextW(hwnd, kCtrlColorEmojiChk,    i18n::Tr("gui.chk.color_emoji").c_str());
    SetDlgItemTextW(hwnd, kCtrlTitlebarEmojiChk, i18n::Tr("gui.chk.titlebar_emoji").c_str());
    SetDlgItemTextW(hwnd, kCtrlIgnoreEbdtChk,    i18n::Tr("gui.chk.ignore_ebdt").c_str());
    SetDlgItemTextW(hwnd, kCtrlEbdtRefreshBtn,   i18n::Tr("gui.ebdt.btn_refresh").c_str());
    SetDlgItemTextW(hwnd, kCtrlEbdtStatusBtn,    i18n::Tr("gui.ebdt.btn_status").c_str());
    SetDlgItemTextW(hwnd, kCtrlApplyBtn,         i18n::Tr("gui.btn.apply").c_str());
    SetDlgItemTextW(hwnd, kCtrlResetBtn,         i18n::Tr("gui.btn.reset").c_str());
    SetDlgItemTextW(hwnd, kCtrlRevertBtn,        i18n::Tr("gui.btn.revert").c_str());

    auto refillCombo = [&](int id, const std::vector<std::wstring>& items) {
        HWND c = GetDlgItem(hwnd, id);
        if (!c) return;
        SendMessageW(c, CB_RESETCONTENT, 0, 0);
        for (const auto& s : items) {
            SendMessageW(c, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s.c_str()));
        }
    };

    refillCombo(kCtrlPresetCombo, {
        i18n::Tr("preset.sequoia"), i18n::Tr("preset.light"),
        i18n::Tr("preset.strong"),  i18n::Tr("preset.classic"),
        i18n::Tr("preset.custom")
    });
    refillCombo(kCtrlPixelModeCombo, {
        i18n::Tr("pixel.grayscale"), i18n::Tr("pixel.rgb"),
        i18n::Tr("pixel.bgr"),       i18n::Tr("pixel.aliased")
    });
    refillCombo(kCtrlHintingCombo, {
        i18n::Tr("hinting.none"), i18n::Tr("hinting.light"), i18n::Tr("hinting.normal")
    });
    refillCombo(kCtrlSubpixelCombo, {
        i18n::Tr("subpixel.1"), i18n::Tr("subpixel.2"),
        i18n::Tr("subpixel.4"), i18n::Tr("subpixel.8")
    });
    refillCombo(kCtrlLcdFilterCombo, {
        i18n::Tr("lcdfilter.light"), i18n::Tr("lcdfilter.default"), i18n::Tr("lcdfilter.none")
    });

    g_app.langList = i18n::GetAvailableLanguages();
    std::vector<std::wstring> langItems;
    langItems.push_back(i18n::Tr("lang.auto"));
    for (const auto& l : g_app.langList) {
        langItems.push_back(l.displayName);
    }
    refillCombo(kCtrlLangCombo, langItems);
}

void SyncPreviewControls(HWND hwnd) {
    SendDlgItemMessageW(hwnd, kCtrlPresetCombo, CB_SETCURSEL, static_cast<WPARAM>(g_app.editingCfg.preset), 0);
    SendDlgItemMessageW(hwnd, kCtrlPixelModeCombo, CB_SETCURSEL, static_cast<WPARAM>(PixelModeToComboIndex(g_app.editingCfg.renderMode)), 0);
    SendDlgItemMessageW(hwnd, kCtrlHintingCombo, CB_SETCURSEL, static_cast<WPARAM>(g_app.editingCfg.hintingMode), 0);
    SendDlgItemMessageW(hwnd, kCtrlSubpixelCombo, CB_SETCURSEL, static_cast<WPARAM>(SubpixelPhasesToComboIndex(g_app.editingCfg.subpixelPhases)), 0);
    SendDlgItemMessageW(hwnd, kCtrlLcdFilterCombo, CB_SETCURSEL, static_cast<WPARAM>(g_app.editingCfg.lcdFilterMode), 0);

    // Language combo selection (0 = auto, 1..N = g_app.langList)
    int langSel = 0;
    std::wstring pref = i18n::GetLanguagePreference();
    if (pref != L"auto") {
        for (size_t i = 0; i < g_app.langList.size(); ++i) {
            if (_wcsicmp(g_app.langList[i].code.c_str(), pref.c_str()) == 0) {
                langSel = static_cast<int>(i + 1);
                break;
            }
        }
    }
    SendDlgItemMessageW(hwnd, kCtrlLangCombo, CB_SETCURSEL, static_cast<WPARAM>(langSel), 0);

    const bool lcdActive = IsLcdRenderMode(g_app.editingCfg.renderMode);
    EnableWindow(GetDlgItem(hwnd, kCtrlLcdFilterCombo), lcdActive ? TRUE : FALSE);
    EnableWindow(GetDlgItem(hwnd, kCtrlSubpixelCombo), g_app.editingCfg.renderMode != kRenderModeAliasedMono ? TRUE : FALSE);
    EnableWindow(GetDlgItem(hwnd, kCtrlStemSlider), g_app.editingCfg.renderMode != kRenderModeAliasedMono ? TRUE : FALSE);

    SendDlgItemMessageW(hwnd, kCtrlColorEmojiChk, BM_SETCHECK, g_app.editingCfg.enableColorEmoji ? BST_CHECKED : BST_UNCHECKED, 0);
    SendDlgItemMessageW(hwnd, kCtrlTitlebarEmojiChk, BM_SETCHECK, g_app.editingCfg.enableTitlebarEmoji ? BST_CHECKED : BST_UNCHECKED, 0);
    SendDlgItemMessageW(hwnd, kCtrlIgnoreEbdtChk, BM_SETCHECK, g_app.editingCfg.ignoreEmbeddedBitmaps ? BST_CHECKED : BST_UNCHECKED, 0);

    SendDlgItemMessageW(hwnd, kCtrlStemSlider, TBM_SETPOS, TRUE, static_cast<LPARAM>(std::lround(g_app.editingCfg.stemDarkeningStrength * 100.0f)));
    SendDlgItemMessageW(hwnd, kCtrlGammaSlider, TBM_SETPOS, TRUE, static_cast<LPARAM>(std::lround(g_app.editingCfg.gamma * 100.0f)));
    SendDlgItemMessageW(hwnd, kCtrlContrastSlider, TBM_SETPOS, TRUE, static_cast<LPARAM>(std::lround(g_app.editingCfg.darkTextContrast * 100.0f)));
    SendDlgItemMessageW(hwnd, kCtrlDarkContrastSlider, TBM_SETPOS, TRUE, static_cast<LPARAM>(std::lround(g_app.editingCfg.lightTextContrast * 100.0f)));

    SetDlgItemTextW(hwnd, kCtrlStemLabel,         i18n::TrFmt("gui.sld.stem", g_app.editingCfg.stemDarkeningStrength).c_str());
    SetDlgItemTextW(hwnd, kCtrlGammaLabel,        i18n::TrFmt("gui.sld.gamma", g_app.editingCfg.gamma).c_str());
    SetDlgItemTextW(hwnd, kCtrlContrastLabel,     i18n::TrFmt("gui.sld.contrast", g_app.editingCfg.darkTextContrast).c_str());
    SetDlgItemTextW(hwnd, kCtrlDarkContrastLabel, i18n::TrFmt("gui.sld.dark_contrast", g_app.editingCfg.lightTextContrast).c_str());

    TrayVisualState st = QueryVisualState();
    if (st == kVisualActive) {
        SetDlgItemTextW(hwnd, kCtrlToggleBtn, i18n::Tr("gui.btn.turn_off").c_str());
    } else if (st == kVisualInactive) {
        SetDlgItemTextW(hwnd, kCtrlToggleBtn, i18n::Tr("gui.btn.turn_on").c_str());
    } else {
        SetDlgItemTextW(hwnd, kCtrlToggleBtn, i18n::Tr("gui.btn.start_on").c_str());
    }
}

void PaintControlWindow(HWND hwnd, HDC hdc) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const UINT dpi = GetDpiForWindow(hwnd);
    const int margin = ScaleDpi(18, dpi);
    const int contentW = std::max<int>(ScaleDpi(480, dpi), static_cast<int>(rc.right - rc.left) - margin * 2);

    TrayVisualState st = QueryVisualState();
    COLORREF bannerBg = RGB(255, 251, 235);
    COLORREF bannerBorder = RGB(245, 158, 11);
    COLORREF dotColor = RGB(217, 119, 6);
    COLORREF titleCol = RGB(146, 64, 14);
    std::wstring statusHeadline = i18n::Tr("gui.banner.stopped");

    if (st == kVisualActive) {
        bannerBg     = RGB(236, 253, 245);
        bannerBorder = RGB(16, 185, 129);
        dotColor     = RGB(5, 150, 105);
        titleCol     = RGB(6, 95, 70);
        statusHeadline = i18n::Tr("gui.banner.active");
    } else if (st == kVisualInactive) {
        bannerBg     = RGB(241, 245, 249);
        bannerBorder = RGB(148, 163, 184);
        dotColor     = RGB(100, 116, 139);
        titleCol     = RGB(51, 65, 85);
        statusHeadline = i18n::Tr("gui.banner.inactive");
    }

    const int bannerTop = ScaleDpi(14, dpi);
    const int bannerH   = ScaleDpi(58, dpi);
    HBRUSH bBrush = CreateSolidBrush(bannerBg);
    HPEN   bPen   = CreatePen(PS_SOLID, 1, bannerBorder);
    HGDIOBJ oldBr = SelectObject(hdc, bBrush);
    HGDIOBJ oldPn = SelectObject(hdc, bPen);
    RoundRect(hdc, margin, bannerTop, margin + contentW, bannerTop + bannerH, ScaleDpi(10, dpi), ScaleDpi(10, dpi));
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPn);
    DeleteObject(bBrush);
    DeleteObject(bPen);

    HBRUSH dotBrush = CreateSolidBrush(dotColor);
    HPEN   dotPen   = CreatePen(PS_SOLID, 1, dotColor);
    oldBr = SelectObject(hdc, dotBrush);
    oldPn = SelectObject(hdc, dotPen);
    Ellipse(hdc, margin + ScaleDpi(16, dpi), bannerTop + ScaleDpi(14, dpi), margin + ScaleDpi(28, dpi), bannerTop + ScaleDpi(26, dpi));
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPn);
    DeleteObject(dotBrush);
    DeleteObject(dotPen);

    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ oldFont = SelectObject(hdc, g_app.uiBoldFont ? g_app.uiBoldFont : GetStockObject(DEFAULT_GUI_FONT));
    SetTextColor(hdc, titleCol);
    RECT headRc{ margin + ScaleDpi(36, dpi), bannerTop + ScaleDpi(8, dpi), margin + contentW - ScaleDpi(14, dpi), bannerTop + ScaleDpi(32, dpi) };
    DrawTextW(hdc, statusHeadline.c_str(), -1, &headRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    SelectObject(hdc, g_app.uiFont ? g_app.uiFont : GetStockObject(DEFAULT_GUI_FONT));
    SetTextColor(hdc, RGB(71, 85, 105));
    std::wstring subLine;
    if (st == kVisualActive && g_app.shared.IsValid()) {
        auto* s = g_app.shared.Get();
        std::wstring mName = RenderModeToName(static_cast<SaeotRenderMode>(s->config.renderMode));
        std::wstring pStr  = IsServiceElevated() ? i18n::Tr("tray.priv.admin_full") : i18n::Tr("tray.priv.user_short");
        subLine = i18n::TrFmt("gui.sub.active", mName.c_str(), pStr.c_str(), s->activeHookedProcesses);
    } else if (st == kVisualInactive) {
        std::wstring pStr = IsServiceElevated() ? i18n::Tr("tray.priv.admin") : i18n::Tr("tray.priv.user");
        subLine = i18n::TrFmt("gui.sub.inactive", pStr.c_str());
    } else {
        subLine = i18n::Tr("gui.sub.stopped");
    }
    RECT subRc{ margin + ScaleDpi(36, dpi), bannerTop + ScaleDpi(32, dpi), margin + contentW - ScaleDpi(14, dpi), bannerTop + ScaleDpi(52, dpi) };
    DrawTextW(hdc, subLine.c_str(), -1, &subRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    const int previewTop = bannerTop + bannerH + ScaleDpi(12, dpi);
    const int previewH   = ScaleDpi(156, dpi);
    RebuildPreviewBitmapIfNeeded(contentW, previewH, dpi);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = contentW;
    bmi.bmiHeader.biHeight      = -previewH;
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    StretchDIBits(hdc, margin, previewTop, contentW, previewH, 0, 0, contentW, previewH,
                  g_app.cachedPreviewBgra.data(), &bmi, DIB_RGB_COLORS, SRCCOPY);

    HPEN borderPen = CreatePen(PS_SOLID, 1, RGB(203, 213, 225));
    oldPn = SelectObject(hdc, borderPen);
    oldBr = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, margin, previewTop, margin + contentW, previewTop + previewH);
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPn);
    DeleteObject(borderPen);

    // EBDT Per-Font Mirror Status Confirmation Indicator Bar (Row 4.5, below checkboxes)
    if (!g_app.ebdtSummaryLoaded) {
        RefreshEbdtMirrorStatus(true);
    }
    const size_t ebdtTotal  = g_app.ebdtSummary.totalFonts;
    const size_t ebdtValid  = g_app.ebdtSummary.validCount;
    const bool ebdtOptionOn = (g_app.editingCfg.ignoreEmbeddedBitmaps != 0);
    const bool ebdtEffective = (st == kVisualActive) && ebdtOptionOn;
    const LONG64 ebdtHits   = g_app.shared.IsValid() ? g_app.shared.Get()->totalEbdtMirrorRedirects : 0LL;

    COLORREF indBg     = RGB(241, 245, 249);
    COLORREF indBorder = RGB(148, 163, 184);
    COLORREF indDot    = RGB(100, 116, 139);
    COLORREF indText   = RGB(51, 65, 85);
    std::wstring indMsg;

    if (ebdtTotal == 0) {
        indMsg = i18n::Tr("gui.ebdt.ind_empty");
    } else if (ebdtValid < ebdtTotal) {
        indBg     = RGB(255, 251, 235);
        indBorder = RGB(245, 158, 11);
        indDot    = RGB(217, 119, 6);
        indText   = RGB(146, 64, 14);
        indMsg    = i18n::TrFmt("gui.ebdt.ind_warn", ebdtValid, ebdtTotal);
    } else if (ebdtEffective) {
        indBg     = RGB(236, 253, 245);
        indBorder = RGB(16, 185, 129);
        indDot    = RGB(5, 150, 105);
        indText   = RGB(6, 95, 70);
        indMsg    = (ebdtHits > 0)
            ? i18n::TrFmt("gui.ebdt.ind_valid_hits", ebdtValid, ebdtTotal, ebdtHits)
            : i18n::TrFmt("gui.ebdt.ind_valid_active", ebdtValid, ebdtTotal);
    } else {
        indMsg = i18n::TrFmt("gui.ebdt.ind_standby", ebdtValid, ebdtTotal);
    }

    const int indTop = ScaleDpi(252 + 136, dpi);
    const int indH   = ScaleDpi(32, dpi);
    const int indLeft = ScaleDpi(20, dpi);
    const int indRight = ScaleDpi(600, dpi);

    HBRUSH iBrush = CreateSolidBrush(indBg);
    HPEN   iPen   = CreatePen(PS_SOLID, 1, indBorder);
    oldBr = SelectObject(hdc, iBrush);
    oldPn = SelectObject(hdc, iPen);
    RoundRect(hdc, indLeft, indTop, indRight, indTop + indH, ScaleDpi(8, dpi), ScaleDpi(8, dpi));
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPn);
    DeleteObject(iBrush);
    DeleteObject(iPen);

    HBRUSH iDotBr = CreateSolidBrush(indDot);
    HPEN   iDotPn = CreatePen(PS_SOLID, 1, indDot);
    oldBr = SelectObject(hdc, iDotBr);
    oldPn = SelectObject(hdc, iDotPn);
    Ellipse(hdc, indLeft + ScaleDpi(11, dpi), indTop + ScaleDpi(11, dpi), indLeft + ScaleDpi(21, dpi), indTop + ScaleDpi(21, dpi));
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPn);
    DeleteObject(iDotBr);
    DeleteObject(iDotPn);

    SelectObject(hdc, g_app.uiFont ? g_app.uiFont : GetStockObject(DEFAULT_GUI_FONT));
    SetTextColor(hdc, indText);
    RECT indRc{ indLeft + ScaleDpi(28, dpi), indTop + ScaleDpi(2, dpi), indRight - ScaleDpi(8, dpi), indTop + indH - ScaleDpi(2, dpi) };
    DrawTextW(hdc, indMsg.c_str(), -1, &indRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    SetTextColor(hdc, RGB(100, 116, 139));
    RECT footRc{ margin, rc.bottom - ScaleDpi(28, dpi), margin + contentW, rc.bottom - ScaleDpi(8, dpi) };
    std::wstring footer = i18n::Tr("gui.footer");
    DrawTextW(hdc, footer.c_str(), -1, &footRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    SelectObject(hdc, oldFont);
}

void ApplyFontToChild(HWND hChild) {
    if (hChild && g_app.uiFont) {
        SendMessageW(hChild, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.uiFont), TRUE);
    }
}

void LayoutControlWindowChildren(HWND hwnd, UINT dpi) {
    auto S = [&](int px) { return ScaleDpi(px, dpi); };
    auto place = [&](int id, int x, int y, int w, int h) {
        if (HWND c = GetDlgItem(hwnd, id)) {
            SetWindowPos(c, nullptr, S(x), S(y), S(w), S(h), SWP_NOZORDER | SWP_NOACTIVATE);
            ApplyFontToChild(c);
        }
    };

    const int yBase = 252;
    // Row 1: Preset | Pixel Mode
    place(kCtrlPresetLabel,      20, yBase + 4, 118, 22);
    place(kCtrlPresetCombo,     142, yBase,     280, 180);
    place(kCtrlPixelModeLabel,  446, yBase + 4, 112, 22);
    place(kCtrlPixelModeCombo,  562, yBase,     300, 180);

    // Row 2: Hinting | Subpixel Positioning
    place(kCtrlHintingLabel,     20, yBase + 38, 118, 22);
    place(kCtrlHintingCombo,    142, yBase + 34, 280, 180);
    place(kCtrlSubpixelLabel,   446, yBase + 38, 112, 22);
    place(kCtrlSubpixelCombo,   562, yBase + 34, 300, 180);

    // Row 3: LCD Filter | Language Selector
    place(kCtrlLcdFilterLabel,   20, yBase + 72, 118, 22);
    place(kCtrlLcdFilterCombo,  142, yBase + 68, 280, 180);
    place(kCtrlLangLabel,       446, yBase + 72, 112, 22);
    place(kCtrlLangCombo,       562, yBase + 68, 300, 180);

    // Row 4: Checkboxes
    place(kCtrlColorEmojiChk,     20, yBase + 106, 200, 24);
    place(kCtrlTitlebarEmojiChk, 230, yBase + 106, 280, 24);
    place(kCtrlIgnoreEbdtChk,    520, yBase + 106, 342, 24);

    // Row 4.5: EBDT Mirror Status Indicator Bar (painted 20..600) + Refresh & Per-Font Check Buttons
    place(kCtrlEbdtRefreshBtn,   608, yBase + 138, 104, 28);
    place(kCtrlEbdtStatusBtn,    718, yBase + 138, 144, 28);

    // Row 5 & 6: Sliders (2x2 clean grid)
    place(kCtrlStemLabel,           20, yBase + 180, 155, 22);
    place(kCtrlStemSlider,         178, yBase + 176, 244, 28);
    place(kCtrlGammaLabel,         446, yBase + 180, 148, 22);
    place(kCtrlGammaSlider,        598, yBase + 176, 264, 28);

    place(kCtrlContrastLabel,       20, yBase + 216, 155, 22);
    place(kCtrlContrastSlider,     178, yBase + 212, 244, 28);
    place(kCtrlDarkContrastLabel,  446, yBase + 216, 148, 22);
    place(kCtrlDarkContrastSlider, 598, yBase + 212, 264, 28);

    // Action buttons (4 crisp buttons: Toggle | Save & Apply | Reset Defaults | Emergency Revert)
    place(kCtrlToggleBtn,  20, yBase + 258, 250, 36);
    place(kCtrlApplyBtn,  284, yBase + 258, 186, 36);
    place(kCtrlResetBtn,  484, yBase + 258, 176, 36);
    place(kCtrlRevertBtn, 674, yBase + 258, 188, 36);
}

LRESULT CALLBACK PreviewWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            UINT dpi = GetDpiForWindow(hwnd);
            if (dpi != g_app.currentDpi) RecreateUiFontsForDpi(dpi);

            auto mkStatic = [&](int id) {
                CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, hwnd,
                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g_app.hInst, nullptr);
            };
            auto mkCombo = [&](int id) {
                CreateWindowW(L"COMBOBOX", nullptr, WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                    0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g_app.hInst, nullptr);
            };
            auto mkSlider = [&](int lblId, int sldId, int minV, int maxV) {
                mkStatic(lblId);
                HWND sld = CreateWindowW(TRACKBAR_CLASSW, nullptr, WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_AUTOTICKS,
                    0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(sldId)), g_app.hInst, nullptr);
                SendMessageW(sld, TBM_SETRANGE, TRUE, MAKELPARAM(minV, maxV));
                SendMessageW(sld, TBM_SETTICFREQ, 10, 0);
            };

            mkStatic(kCtrlPresetLabel);    mkCombo(kCtrlPresetCombo);
            mkStatic(kCtrlPixelModeLabel); mkCombo(kCtrlPixelModeCombo);
            mkStatic(kCtrlHintingLabel);   mkCombo(kCtrlHintingCombo);
            mkStatic(kCtrlSubpixelLabel);  mkCombo(kCtrlSubpixelCombo);
            mkStatic(kCtrlLcdFilterLabel); mkCombo(kCtrlLcdFilterCombo);
            mkStatic(kCtrlLangLabel);      mkCombo(kCtrlLangCombo);

            CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlColorEmojiChk)), g_app.hInst, nullptr);
            CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlTitlebarEmojiChk)), g_app.hInst, nullptr);
            CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlIgnoreEbdtChk)), g_app.hInst, nullptr);
            CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlEbdtRefreshBtn)), g_app.hInst, nullptr);
            CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlEbdtStatusBtn)), g_app.hInst, nullptr);

            mkSlider(kCtrlStemLabel,         kCtrlStemSlider,         0,   150);
            mkSlider(kCtrlGammaLabel,        kCtrlGammaSlider,        120, 240);
            mkSlider(kCtrlContrastLabel,     kCtrlContrastSlider,     100, 200);
            mkSlider(kCtrlDarkContrastLabel, kCtrlDarkContrastSlider, 70,  160);

            CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlToggleBtn)), g_app.hInst, nullptr);
            CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlApplyBtn)), g_app.hInst, nullptr);
            CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlResetBtn)), g_app.hInst, nullptr);
            CreateWindowW(L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                0, 0, 10, 10, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCtrlRevertBtn)), g_app.hInst, nullptr);

            PopulateLocalizedControlStrings(hwnd);
            LayoutControlWindowChildren(hwnd, dpi);
            SyncPreviewControls(hwnd);
            return 0;
        }
        case WM_DPICHANGED: {
            UINT newDpi = HIWORD(wParam);
            RecreateUiFontsForDpi(newDpi);
            if (const RECT* suggested = reinterpret_cast<const RECT*>(lParam)) {
                SetWindowPos(hwnd, nullptr,
                    suggested->left, suggested->top,
                    suggested->right - suggested->left, suggested->bottom - suggested->top,
                    SWP_NOZORDER | SWP_NOACTIVATE);
            }
            LayoutControlWindowChildren(hwnd, newDpi);
            g_app.previewDirty = true;
            InvalidateRect(hwnd, nullptr, TRUE);
            return 0;
        }
        case WM_DISPLAYCHANGE: {
            UINT dpi = GetDpiForWindow(hwnd);
            if (dpi != g_app.currentDpi) {
                RecreateUiFontsForDpi(dpi);
                LayoutControlWindowChildren(hwnd, dpi);
            }
            g_app.previewDirty = true;
            InvalidateRect(hwnd, nullptr, TRUE);
            return 0;
        }
        case WM_HSCROLL: {
            g_app.editingCfg.preset = kPresetCustom;
            g_app.editingCfg.stemDarkeningStrength = static_cast<float>(SendDlgItemMessageW(hwnd, kCtrlStemSlider, TBM_GETPOS, 0, 0)) / 100.0f;
            g_app.editingCfg.gamma                 = static_cast<float>(SendDlgItemMessageW(hwnd, kCtrlGammaSlider, TBM_GETPOS, 0, 0)) / 100.0f;
            g_app.editingCfg.darkTextContrast      = static_cast<float>(SendDlgItemMessageW(hwnd, kCtrlContrastSlider, TBM_GETPOS, 0, 0)) / 100.0f;
            g_app.editingCfg.lightTextContrast     = static_cast<float>(SendDlgItemMessageW(hwnd, kCtrlDarkContrastSlider, TBM_GETPOS, 0, 0)) / 100.0f;
            g_app.previewDirty = true;
            SyncPreviewControls(hwnd);
            UINT dpi = GetDpiForWindow(hwnd);
            RECT inv{ 0, ScaleDpi(78, dpi), ScaleDpi(1200, dpi), ScaleDpi(248, dpi) };
            InvalidateRect(hwnd, &inv, FALSE);
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            auto invalidatePreview = [&]() {
                g_app.previewDirty = true;
                SyncPreviewControls(hwnd);
                UINT dpi = GetDpiForWindow(hwnd);
                RECT inv{ 0, ScaleDpi(78, dpi), ScaleDpi(1200, dpi), ScaleDpi(248, dpi) };
                InvalidateRect(hwnd, &inv, FALSE);
            };
            if (id == kCtrlPresetCombo && code == CBN_SELCHANGE) {
                LRESULT sel = SendDlgItemMessageW(hwnd, kCtrlPresetCombo, CB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel <= kPresetMacOSClassic) {
                    uint32_t keepTb   = g_app.editingCfg.enableTitlebarEmoji;
                    uint32_t keepEm   = g_app.editingCfg.enableColorEmoji;
                    uint32_t keepEbdt = g_app.editingCfg.ignoreEmbeddedBitmaps;
                    g_app.editingCfg = MakePresetConfig(static_cast<SaeotPreset>(sel));
                    g_app.editingCfg.enableTitlebarEmoji   = keepTb;
                    g_app.editingCfg.enableColorEmoji      = keepEm;
                    g_app.editingCfg.ignoreEmbeddedBitmaps = keepEbdt;
                    invalidatePreview();
                }
            } else if (id == kCtrlPixelModeCombo && code == CBN_SELCHANGE) {
                LRESULT sel = SendDlgItemMessageW(hwnd, kCtrlPixelModeCombo, CB_GETCURSEL, 0, 0);
                g_app.editingCfg.renderMode = ComboIndexToPixelMode(static_cast<int>(sel));
                g_app.editingCfg.preset = kPresetCustom;
                invalidatePreview();
            } else if (id == kCtrlHintingCombo && code == CBN_SELCHANGE) {
                LRESULT sel = SendDlgItemMessageW(hwnd, kCtrlHintingCombo, CB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel <= kHintingNormal) {
                    g_app.editingCfg.hintingMode = static_cast<uint32_t>(sel);
                    g_app.editingCfg.preset = kPresetCustom;
                    invalidatePreview();
                }
            } else if (id == kCtrlSubpixelCombo && code == CBN_SELCHANGE) {
                LRESULT sel = SendDlgItemMessageW(hwnd, kCtrlSubpixelCombo, CB_GETCURSEL, 0, 0);
                g_app.editingCfg.subpixelPhases = ComboIndexToSubpixelPhases(static_cast<int>(sel));
                g_app.editingCfg.preset = kPresetCustom;
                invalidatePreview();
            } else if (id == kCtrlLcdFilterCombo && code == CBN_SELCHANGE) {
                LRESULT sel = SendDlgItemMessageW(hwnd, kCtrlLcdFilterCombo, CB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel <= kLcdFilterNone) {
                    g_app.editingCfg.lcdFilterMode = static_cast<uint32_t>(sel);
                    g_app.editingCfg.preset = kPresetCustom;
                    invalidatePreview();
                }
            } else if (id == kCtrlLangCombo && code == CBN_SELCHANGE) {
                LRESULT sel = SendDlgItemMessageW(hwnd, kCtrlLangCombo, CB_GETCURSEL, 0, 0);
                std::wstring newPref = L"auto";
                if (sel > 0 && static_cast<size_t>(sel - 1) < g_app.langList.size()) {
                    newPref = g_app.langList[static_cast<size_t>(sel - 1)].code;
                }
                i18n::SetLanguage(newPref);
                g_app.generalSettings.language = i18n::GetLanguagePreference();
                SaveLanguageToIni(g_app.generalSettings.language);
                PopulateLocalizedControlStrings(hwnd);
                SyncPreviewControls(hwnd);
                UpdateTrayIconAndTitle();
                g_app.previewDirty = true;
                InvalidateRect(hwnd, nullptr, TRUE);
            } else if (id == kCtrlColorEmojiChk && code == BN_CLICKED) {
                LRESULT chk = SendDlgItemMessageW(hwnd, kCtrlColorEmojiChk, BM_GETCHECK, 0, 0);
                g_app.editingCfg.enableColorEmoji = (chk == BST_CHECKED) ? 1u : 0u;
                invalidatePreview();
            } else if (id == kCtrlTitlebarEmojiChk && code == BN_CLICKED) {
                LRESULT chk = SendDlgItemMessageW(hwnd, kCtrlTitlebarEmojiChk, BM_GETCHECK, 0, 0);
                g_app.editingCfg.enableTitlebarEmoji = (chk == BST_CHECKED) ? 1u : 0u;
            } else if (id == kCtrlIgnoreEbdtChk && code == BN_CLICKED) {
                LRESULT chk = SendDlgItemMessageW(hwnd, kCtrlIgnoreEbdtChk, BM_GETCHECK, 0, 0);
                g_app.editingCfg.ignoreEmbeddedBitmaps = (chk == BST_CHECKED) ? 1u : 0u;
                if (g_app.editingCfg.ignoreEmbeddedBitmaps != 0 && !g_app.ebdtSummary.AllValid()) {
                    RefreshEbdtMirrorStatus(true);
                }
                invalidatePreview();
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (id == kCtrlEbdtRefreshBtn) {
                RefreshEbdtMirrorStatus(true, /*forceRebuild=*/true);
                BroadcastSystemFontRefresh();
                InvalidateRect(hwnd, nullptr, FALSE);
                ShowTrayBalloon(
                    i18n::Tr("balloon.ebdt_refreshed.title"),
                    i18n::TrFmt("balloon.ebdt_refreshed.msg", g_app.ebdtSummary.validCount, g_app.ebdtSummary.totalFonts),
                    NIIF_INFO);
            } else if (id == kCtrlEbdtStatusBtn) {
                ShowEbdtMirrorStatusDialog(hwnd);
            } else if (id == kCtrlApplyBtn) {
                g_app.generalSettings.enabled = true;
                RefreshEbdtMirrorStatus(true);
                PersistCurrentSettings();
                LaunchBackgroundServiceIfNeeded();
                if (g_app.shared.IsValid()) {
                    g_app.shared.UpdateConfig(g_app.editingCfg);
                    g_app.shared.SetEnabled(true);
                }
                if (g_app.editingCfg.forceDisableClearType) {
                    NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(g_app.editingCfg);
                }
                BroadcastSystemFontRefresh();
                UpdateTrayIconAndTitle();
                SyncPreviewControls(hwnd);
                ShowTrayBalloon(i18n::Tr("balloon.saved.title"), i18n::Tr("balloon.saved.msg"), NIIF_INFO);
                InvalidateRect(hwnd, nullptr, TRUE);
            } else if (id == kCtrlResetBtn) {
                PerformResetToDefaults(true);
            } else if (id == kCtrlToggleBtn) {
                if (QueryVisualState() == kVisualActive) {
                    TriggerInstantRevertToNative(false);
                } else {
                    EnableMacOSRendering();
                }
            } else if (id == kCtrlRevertBtn) {
                TriggerInstantRevertToNative(true);
            }
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            PaintControlWindow(hwnd, hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_CLOSE:
            ShowWindow(hwnd, SW_HIDE);
            return 0;
        case WM_DESTROY:
            g_app.hwndPreview = nullptr;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void OpenOrFocusPreviewWindow() {
    if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
        PopulateLocalizedControlStrings(g_app.hwndPreview);
        SyncPreviewControls(g_app.hwndPreview);
        UpdateTrayIconAndTitle();
        ShowWindow(g_app.hwndPreview, SW_SHOWNORMAL);
        SetForegroundWindow(g_app.hwndPreview);
        InvalidateRect(g_app.hwndPreview, nullptr, TRUE);
        return;
    }

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = PreviewWndProc;
    wc.hInstance     = g_app.hInst;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = L"SaeotPreviewWindowClass";
    RegisterClassExW(&wc);

    UINT sysDpi = GetDpiForSystem();
    std::wstring title = i18n::Tr("app.title");
    g_app.hwndPreview = CreateWindowExW(
        0, wc.lpszClassName,
        title.c_str(),
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, ScaleDpi(900, sysDpi), ScaleDpi(628, sysDpi),
        nullptr, nullptr, g_app.hInst, nullptr);

    if (g_app.hwndPreview) {
        UINT wndDpi = GetDpiForWindow(g_app.hwndPreview);
        if (wndDpi != sysDpi) {
            SetWindowPos(g_app.hwndPreview, nullptr, 0, 0, ScaleDpi(900, wndDpi), ScaleDpi(628, wndDpi),
                         SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            RecreateUiFontsForDpi(wndDpi);
            LayoutControlWindowChildren(g_app.hwndPreview, wndDpi);
        }
    }

    UpdateTrayIconAndTitle();
    ShowWindow(g_app.hwndPreview, SW_SHOWNORMAL);
    UpdateWindow(g_app.hwndPreview);
}

void ShowContextMenu(HWND hwnd) {
    HMENU menu = CreatePopupMenu();
    TrayVisualState st = QueryVisualState();

    std::wstring statusHdr;
    if (st == kVisualActive) {
        std::wstring pName = PresetToName(static_cast<SaeotPreset>(g_app.editingCfg.preset));
        statusHdr = i18n::TrFmt("menu.status.active", pName.c_str());
    } else if (st == kVisualInactive) {
        statusHdr = i18n::Tr("menu.status.inactive");
    } else {
        statusHdr = i18n::Tr("menu.status.stopped");
    }

    AppendMenuW(menu, MF_STRING | MF_DISABLED, 0, statusHdr.c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    std::wstring toggleStr = (st == kVisualActive) ? i18n::Tr("menu.toggle.off") : i18n::Tr("menu.toggle.on");
    AppendMenuW(menu, MF_STRING, kCmdToggleActive, toggleStr.c_str());
    AppendMenuW(menu, MF_STRING, kCmdOpenPreview, i18n::Tr("menu.open_settings").c_str());

    HMENU styleMenu = CreatePopupMenu();
    AppendMenuW(styleMenu, MF_STRING | (g_app.editingCfg.preset == kPresetMacOSSequoia ? MF_CHECKED : 0),
                kCmdPresetSequoia, i18n::Tr("preset.sequoia").c_str());
    AppendMenuW(styleMenu, MF_STRING | (g_app.editingCfg.preset == kPresetMacOSLight ? MF_CHECKED : 0),
                kCmdPresetLight, i18n::Tr("preset.light").c_str());
    AppendMenuW(styleMenu, MF_STRING | (g_app.editingCfg.preset == kPresetMacOSStrong ? MF_CHECKED : 0),
                kCmdPresetStrong, i18n::Tr("preset.strong").c_str());
    AppendMenuW(styleMenu, MF_STRING | (g_app.editingCfg.preset == kPresetMacOSClassic ? MF_CHECKED : 0),
                kCmdPresetClassic, i18n::Tr("preset.classic").c_str());
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(styleMenu), i18n::Tr("menu.style").c_str());

    HMENU pixelMenu = CreatePopupMenu();
    AppendMenuW(pixelMenu, MF_STRING | (g_app.editingCfg.renderMode == kRenderModeMacOSGrayscale ? MF_CHECKED : 0),
                kCmdPixelGrayscale, i18n::Tr("pixel.grayscale").c_str());
    AppendMenuW(pixelMenu, MF_STRING | (g_app.editingCfg.renderMode == kRenderModeMacOSClassicLCD ? MF_CHECKED : 0),
                kCmdPixelLcdRgb, i18n::Tr("pixel.rgb").c_str());
    AppendMenuW(pixelMenu, MF_STRING | (g_app.editingCfg.renderMode == kRenderModeMacOSClassicLCDBGR ? MF_CHECKED : 0),
                kCmdPixelLcdBgr, i18n::Tr("pixel.bgr").c_str());
    AppendMenuW(pixelMenu, MF_STRING | (g_app.editingCfg.renderMode == kRenderModeAliasedMono ? MF_CHECKED : 0),
                kCmdPixelAliased, i18n::Tr("pixel.aliased").c_str());
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(pixelMenu), i18n::Tr("menu.pixel").c_str());

    AppendMenuW(menu, MF_STRING, kCmdResetDefaults, i18n::Tr("menu.reset").c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kCmdEmergencyStop, i18n::Tr("menu.emergency").c_str());
    AppendMenuW(menu, MF_STRING, kCmdStopAll,       i18n::Tr("menu.stop_all").c_str());
    AppendMenuW(menu, MF_STRING, kCmdExitTrayOnly,  i18n::Tr("menu.exit_tray").c_str());

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
    DestroyMenu(menu);
}

LRESULT CALLBACK TrayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (g_wmTaskbarCreated != 0 && msg == g_wmTaskbarCreated) {
        g_app.trayIconAdded = false;
        EnsureTrayIconAdded();
        UpdateTrayIconAndTitle();
        return 0;
    }

    switch (msg) {
        case WM_TIMER:
            if (wParam == kTrayRetryTimerId) {
                if (EnsureTrayIconAdded()) {
                    UpdateTrayIconAndTitle();
                }
                return 0;
            }
            if (wParam == kSyncTimerId) {
                if (!g_app.trayIconAdded) {
                    EnsureTrayIconAdded();
                }
                TrayVisualState cur = QueryVisualState();
                if (g_app.shared.IsValid() && !g_app.shared.IsReadOnly() && g_app.shared.Get()->trayPid == 0) {
                    InterlockedExchange(&g_app.shared.Get()->trayPid, static_cast<LONG>(GetCurrentProcessId()));
                }
                uint32_t gen = g_app.shared.IsValid() ? static_cast<uint32_t>(g_app.shared.Get()->generation) : 0u;
                LONG procs = g_app.shared.IsValid() ? g_app.shared.Get()->activeHookedProcesses : 0;
                LONG ebdtCached = g_app.shared.IsValid() ? g_app.shared.Get()->ebdtCachedMirrors : -1;
                LONG64 ebdtHits = g_app.shared.IsValid() ? g_app.shared.Get()->totalEbdtMirrorRedirects : 0LL;

                if (cur != g_app.lastVisualState || gen != g_app.lastObservedGen) {
                    if (g_app.shared.IsValid()) {
                        g_app.editingCfg = g_app.shared.Get()->config;
                        g_app.previewDirty = true;
                    }
                    // Also check if CLI updated language preference on disk
                    std::wstring diskLang = LoadLanguageFromIni();
                    if (_wcsicmp(diskLang.c_str(), i18n::GetLanguagePreference().c_str()) != 0) {
                        i18n::SetLanguage(diskLang);
                        g_app.generalSettings.language = i18n::GetLanguagePreference();
                        if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
                            PopulateLocalizedControlStrings(g_app.hwndPreview);
                        }
                    }
                    g_app.lastObservedGen = gen;
                    g_app.lastObservedEbdtCached = ebdtCached;
                    g_app.lastObservedEbdtHits = ebdtHits;
                    UpdateTrayIconAndTitle();
                    if (g_app.hwndPreview && IsWindowVisible(g_app.hwndPreview)) {
                        SyncPreviewControls(g_app.hwndPreview);
                        InvalidateRect(g_app.hwndPreview, nullptr, TRUE);
                    }
                } else if ((procs != g_app.lastObservedProcs ||
                            ebdtCached != g_app.lastObservedEbdtCached ||
                            ebdtHits != g_app.lastObservedEbdtHits) &&
                           g_app.hwndPreview && IsWindowVisible(g_app.hwndPreview)) {
                    g_app.lastObservedProcs = procs;
                    g_app.lastObservedEbdtCached = ebdtCached;
                    g_app.lastObservedEbdtHits = ebdtHits;
                    InvalidateRect(g_app.hwndPreview, nullptr, FALSE);
                }
            }
            return 0;
        case WM_DISPLAYCHANGE:
            if (g_app.shared.IsValid() && g_app.shared.IsRenderingActive()) {
                g_app.shared.NotifyDisplayChanged();
                BroadcastSystemFontRefresh();
            }
            if (g_app.hwndPreview && IsWindow(g_app.hwndPreview)) {
                PostMessageW(g_app.hwndPreview, WM_DISPLAYCHANGE, wParam, lParam);
            }
            return 0;
        case WM_HOTKEY:
            if (wParam == kHotkeyEmergency) {
                TriggerInstantRevertToNative(true);
            }
            return 0;
        case WM_TRAYICON:
            if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
                ShowContextMenu(hwnd);
            } else if (lParam == WM_LBUTTONDBLCLK) {
                OpenOrFocusPreviewWindow();
            }
            return 0;
        case WM_COMMAND:
            switch (LOWORD(wParam)) {
                case kCmdToggleActive:
                    if (QueryVisualState() == kVisualActive) TriggerInstantRevertToNative(false);
                    else EnableMacOSRendering();
                    break;
                case kCmdOpenPreview:    OpenOrFocusPreviewWindow(); break;
                case kCmdPresetSequoia:  ApplyPreset(kPresetMacOSSequoia); break;
                case kCmdPresetLight:    ApplyPreset(kPresetMacOSLight); break;
                case kCmdPresetStrong:   ApplyPreset(kPresetMacOSStrong); break;
                case kCmdPresetClassic:  ApplyPreset(kPresetMacOSClassic); break;
                case kCmdPixelGrayscale: ApplyPixelModeQuick(kRenderModeMacOSGrayscale); break;
                case kCmdPixelLcdRgb:    ApplyPixelModeQuick(kRenderModeMacOSClassicLCD); break;
                case kCmdPixelLcdBgr:    ApplyPixelModeQuick(kRenderModeMacOSClassicLCDBGR); break;
                case kCmdPixelAliased:   ApplyPixelModeQuick(kRenderModeAliasedMono); break;
                case kCmdResetDefaults:  PerformResetToDefaults(true); break;
                case kCmdEmergencyStop:  TriggerInstantRevertToNative(true); break;
                case kCmdStopAll:
                    TriggerInstantRevertToNative(true);
                    StopBackgroundServiceCleanly();
                    PostQuitMessage(0);
                    break;
                case kCmdExitTrayOnly:
                    PostQuitMessage(0);
                    break;
            }
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd, kTrayRetryTimerId);
            KillTimer(hwnd, kSyncTimerId);
            UnregisterHotKey(hwnd, kHotkeyEmergency);
            if (g_app.trayIconAdded) {
                Shell_NotifyIconW(NIM_DELETE, &g_app.nid);
                g_app.trayIconAdded = false;
            }
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR lpCmdLine, int) {
    if (IsWindowsSafeMode()) {
        return 0;
    }

    HANDLE hSingle = CreateMutexW(nullptr, TRUE, L"Local\\SaeotTraySingleInstance");
    if (hSingle && GetLastError() == ERROR_ALREADY_EXISTS) {
        if (lpCmdLine && wcsstr(lpCmdLine, L"--preview")) {
            HWND existing = FindWindowW(kTrayWindowClass, nullptr);
            if (existing) PostMessageW(existing, WM_COMMAND, kCmdOpenPreview, 0);
        }
        CloseHandle(hSingle);
        return 0;
    }

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_BAR_CLASSES };
    InitCommonControlsEx(&icc);

    i18n::Initialize();
    LoadConfigFromIni(GetDefaultConfigPath(), g_app.editingCfg, &g_app.userExclusions, &g_app.generalSettings);
    i18n::SetLanguage(g_app.generalSettings.language);

    g_app.hInst = hInstance;
    RecreateUiFontsForDpi(GetDpiForSystem());

    g_app.iconActive   = CreateStatusBadgeIcon(RGB(16, 185, 129), false, true);
    g_app.iconInactive = CreateStatusBadgeIcon(RGB(100, 116, 139), false, false);
    g_app.iconStopped  = CreateStatusBadgeIcon(RGB(245, 158, 11), true, false);

    g_app.shared.OpenExisting(false);
    if (g_app.shared.IsValid()) {
        if (!g_app.shared.IsReadOnly()) {
            InterlockedExchange(&g_app.shared.Get()->trayPid, static_cast<LONG>(GetCurrentProcessId()));
        }
        g_app.editingCfg = g_app.shared.Get()->config;
        g_app.lastObservedGen = static_cast<uint32_t>(g_app.shared.Get()->generation);
    }

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = TrayWndProc;
    wc.hInstance     = hInstance;
    wc.lpszClassName = kTrayWindowClass;
    RegisterClassExW(&wc);

    g_wmTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    g_app.hwndTray = CreateWindowExW(0, kTrayWindowClass, L"saeot Tray", 0, 0, 0, 0, 0, nullptr, nullptr, hInstance, nullptr);
    if (g_app.hwndTray && g_wmTaskbarCreated != 0) {
        // Allow TaskbarCreated broadcast from medium-IL explorer.exe even if tray is launched elevated
        ChangeWindowMessageFilterEx(g_app.hwndTray, g_wmTaskbarCreated, MSGFLT_ALLOW, nullptr);
    }

    RegisterHotKey(g_app.hwndTray, kHotkeyEmergency, MOD_CONTROL | MOD_ALT | MOD_SHIFT | MOD_NOREPEAT, VK_F12);
    SetTimer(g_app.hwndTray, kSyncTimerId, 1500, nullptr);

    EnsureTrayIconAdded();
    UpdateTrayIconAndTitle();

    if (lpCmdLine && wcsstr(lpCmdLine, L"--preview")) {
        OpenOrFocusPreviewWindow();
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (g_app.shared.IsValid() && !g_app.shared.IsReadOnly()) {
        InterlockedExchange(&g_app.shared.Get()->trayPid, 0);
    }
    g_app.previewEngine.Shutdown();
    if (g_app.uiFont) DeleteObject(g_app.uiFont);
    if (g_app.uiBoldFont) DeleteObject(g_app.uiBoldFont);
    if (g_app.iconActive) DestroyIcon(g_app.iconActive);
    if (g_app.iconInactive) DestroyIcon(g_app.iconInactive);
    if (g_app.iconStopped) DestroyIcon(g_app.iconStopped);
    if (hSingle) CloseHandle(hSingle);
    return 0;
}
