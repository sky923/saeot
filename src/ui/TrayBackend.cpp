#include "pch.h"
#include "TrayBackend.h"
#include "../common/saeot_nfd.h"
#include "../common/saeot_symbols_font.h"
#include "../common/saeot_tray_icon.h"

#include <dwmapi.h>
#include <shobjidl.h>
#include <uxtheme.h>
#include <wincodec.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <thread>

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "windowscodecs.lib")

namespace saeot::ui {

namespace {

constexpr UINT WM_TRAYICON              = WM_APP + 100;
constexpr UINT WM_UPD_BG_RESULT         = WM_APP + 110;
constexpr UINT WM_SHOW_POST_UPGRADE_RPT = WM_APP + 114;
constexpr UINT WM_SYNC_UI_THEME         = WM_APP + 115;
constexpr UINT WM_SYNC_UPDATE_CHANNEL   = WM_APP + 116;
constexpr UINT WM_OPEN_PREVIEW_FROM_CLI = WM_APP + 117;
constexpr UINT WM_TOGGLE_OP_DONE        = WM_APP + 118;

constexpr UINT     kTrayIconId       = 1;
constexpr UINT_PTR kSyncTimerId          = 10;
constexpr UINT_PTR kTrayRetryTimerId     = 11;
constexpr UINT_PTR kBgUpdateTimerId      = 12;
constexpr UINT_PTR kDisplayChangeTimerId = 13;
constexpr UINT     kDisplayChangeDebounceMs = 1500u;
std::atomic<bool>  g_avalonDisplaySyncInFlight{ false };
constexpr int      kHotkeyEmergency  = 9001;
constexpr wchar_t  kAppUserModelId[] = L"saeot.Desktop";

enum MenuCmd : UINT {
    kCmdOpenPreview      = 1002,
    kCmdStopAll          = 1021,
    kCmdCheckUpdate      = 1047,
    kCmdOpenDiagLogs     = 1048,
    kCmdToggleMacChars   = 1051,
    kCmdToggleMacSubword = 1052,
    kCmdNormalizeClipNfd = 1053
};

enum class PreferredAppMode : int {
    Default    = 0,
    AllowDark  = 1,
    ForceDark  = 2,
    ForceLight = 3
};

struct BgUpdatePayload {
    uint32_t          seq           = 0;
    bool              notifyBalloon = false;
    UpdateCheckResult result{};
};

struct BgToggleDonePayload {
    bool wantEnable    = false;
    bool svcRunning    = false;
    bool svcElevated   = false;
};

TrayBackendState g_be;
UINT g_wmTaskbarCreated = 0;

void SetUxThemePreferredAppMode(PreferredAppMode mode) noexcept {
    HMODULE hUx = GetModuleHandleW(L"uxtheme.dll");
    if (!hUx) hUx = LoadLibraryW(L"uxtheme.dll");
    if (!hUx) return;
    using FnSetPreferredAppMode = int(WINAPI*)(int);
    using FnFlushMenuThemes     = void(WINAPI*)();
    auto pSet   = reinterpret_cast<FnSetPreferredAppMode>(GetProcAddress(hUx, MAKEINTRESOURCEA(135)));
    auto pFlush = reinterpret_cast<FnFlushMenuThemes>(GetProcAddress(hUx, MAKEINTRESOURCEA(136)));
    if (pSet) pSet(static_cast<int>(mode));
    if (pFlush) pFlush();
}

// Anti-bounce + cross-process control lock guard
class ScopedBackendActionGuard {
public:
    ScopedBackendActionGuard(int actionId, ULONGLONG cooldownMs, bool acquireControlLock = true)
        : m_actionId(actionId)
    {
        if (g_be.uiActionBusy || g_be.shuttingDownTray || g_be.toggleOpInFlight.load(std::memory_order_acquire)) return;
        const ULONGLONG now = GetTickCount64();
        if (actionId != 0 && cooldownMs > 0 &&
            g_be.lastActionId == actionId &&
            now >= g_be.lastActionTick &&
            (now - g_be.lastActionTick) < cooldownMs) {
            return;
        }
        g_be.uiActionBusy = true;
        m_active = true;
        if (acquireControlLock) {
            m_controlLock.Acquire(kMutexControlName, 5000);
        }
    }

    ~ScopedBackendActionGuard() {
        if (!m_active) return;
        m_controlLock.Unlock();
        g_be.lastActionId   = m_actionId;
        g_be.lastActionTick = GetTickCount64();
        g_be.uiActionBusy   = false;
    }

    bool IsEntered() const noexcept { return m_active; }

private:
    int              m_actionId = 0;
    bool             m_active   = false;
    ScopedNamedMutex m_controlLock;
};

int QueryTaskbarTrayIconSizePx() noexcept {
    UINT dpi = 0;
    if (HWND hTray = FindWindowW(L"Shell_TrayWnd", nullptr)) {
        dpi = GetDpiForWindow(hTray);
    }
    if (dpi == 0) {
        dpi = GetDpiForSystem();
    }
    if (dpi == 0) {
        dpi = 96u;
    }
    int sz = GetSystemMetricsForDpi(SM_CXSMICON, dpi);
    if (sz <= 0) {
        sz = MulDiv(16, static_cast<int>(dpi), 96);
    }
    return std::clamp(sz, 16, 64);
}

// Creates a 32-bit transparent HICON using the redesigned Candidate 7 ("정자체 산세리프 옷")
// monochrome/ClearType/warning bitmap renderer matched to the taskbar's exact DPI & Dark/Light theme.
HICON CreateTrayStatusIcon(TrayVisualState state, bool darkTaskbar, int sizePx, bool errorBadge = false) {
    const int S = std::clamp(sizePx, 16, 64);
    TrayIconRenderMode mode = TrayIconRenderMode::Stopped;
    if (state == kVisualActive)        mode = TrayIconRenderMode::Active;
    else if (state == kVisualInactive) mode = TrayIconRenderMode::Paused;

    std::vector<uint8_t> bgra;
    if (!RenderSaeotTrayIconBGRA(S, darkTaskbar, mode, bgra, errorBadge) ||
        bgra.size() != static_cast<size_t>(S) * static_cast<size_t>(S) * 4u)
    {
        return LoadIconW(nullptr, IDI_APPLICATION);
    }

    HDC screenDC = GetDC(nullptr);
    HDC memDC = CreateCompatibleDC(screenDC);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = S;
    bmi.bmiHeader.biHeight      = -S; // top-down DIB
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    uint8_t* bits = nullptr;
    HBITMAP hColor = CreateDIBSection(memDC, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits), nullptr, 0);
    // Explicitly zeroed 1bpp AND mask so Windows uses the 32-bit alpha channel cleanly
    const size_t maskStride = static_cast<size_t>(((S + 15) / 16) * 2);
    std::vector<uint8_t> zeroMask(maskStride * static_cast<size_t>(S), 0u);
    HBITMAP hMask = CreateBitmap(S, S, 1, 1, zeroMask.data());

    HICON result = nullptr;
    if (hColor && bits && hMask) {
        std::memcpy(bits, bgra.data(), bgra.size());
        ICONINFO ii{};
        ii.fIcon    = TRUE;
        ii.hbmMask  = hMask;
        ii.hbmColor = hColor;
        result = CreateIconIndirect(&ii);
    }

    if (hMask)    DeleteObject(hMask);
    if (hColor)   DeleteObject(hColor);
    if (memDC)    DeleteDC(memDC);
    if (screenDC) ReleaseDC(nullptr, screenDC);
    return result ? result : LoadIconW(nullptr, IDI_APPLICATION);
}

HICON GetIconForState(TrayVisualState st) noexcept {
    const bool showErr = g_be.hasUnreadDiagAlert;
    switch (st) {
        case kVisualActive:   return (showErr && g_be.iconActiveError)   ? g_be.iconActiveError   : g_be.iconActive;
        case kVisualInactive: return (showErr && g_be.iconInactiveError) ? g_be.iconInactiveError : g_be.iconInactive;
        default:              return (showErr && g_be.iconStoppedError)  ? g_be.iconStoppedError  : g_be.iconStopped;
    }
}

std::wstring BuildTrayTooltip(TrayVisualState st) {
    std::wstring base;
    if (st == kVisualActive) {
        std::wstring pName = PresetToName(static_cast<SaeotPreset>(g_be.editingCfg.preset));
        std::wstring priv  = IsServiceElevated() ? i18n::Tr("tray.priv.admin") : i18n::Tr("tray.priv.user");
        base = i18n::TrFmt("tray.tip.active", pName.c_str(), priv.c_str());
    } else if (st == kVisualInactive) {
        base = i18n::Tr("tray.tip.inactive");
    } else {
        base = i18n::Tr("tray.tip.stopped");
    }
    if (g_be.hasUnreadDiagAlert && g_be.diagFailureCount > 0) {
        base += L" · " + i18n::TrFmt("tray.tip.error_suffix", g_be.diagFailureCount);
    }
    return base;
}

bool EnsureTrayIconAdded() {
    if (!g_be.hwndTray || !IsWindow(g_be.hwndTray)) return false;

    TrayVisualState st = QueryVisualState();
    g_be.lastVisualState = st;

    g_be.nid = {};
    g_be.nid.cbSize           = sizeof(g_be.nid);
    g_be.nid.hWnd             = g_be.hwndTray;
    g_be.nid.uID              = kTrayIconId;
    g_be.nid.uFlags           = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_be.nid.uCallbackMessage = WM_TRAYICON;
    g_be.nid.hIcon            = GetIconForState(st);
    wcsncpy_s(g_be.nid.szTip, BuildTrayTooltip(st).c_str(), _TRUNCATE);

    if (Shell_NotifyIconW(NIM_ADD, &g_be.nid)) {
        g_be.trayIconAdded = true;
        KillTimer(g_be.hwndTray, kTrayRetryTimerId);
        return true;
    }

    g_be.trayIconAdded = false;
    SetTimer(g_be.hwndTray, kTrayRetryTimerId, 500, nullptr);
    return false;
}

void HandleAsyncUpdateResult(LPARAM lParam) {
    auto* payload = reinterpret_cast<BgUpdatePayload*>(lParam);
    if (!payload) return;

    bool accepted      = false;
    bool notify        = false;
    bool runFollowUp   = false;
    bool followBalloon = false;
    std::wstring latestTag;
    {
        std::lock_guard<std::mutex> lock(g_be.updateMutex);
        g_be.updateCheckInFlight = false;
        if (g_be.pendingForceUpdateCheck) {
            runFollowUp = true;
            followBalloon = g_be.pendingForceUpdateBalloon;
            g_be.pendingForceUpdateCheck   = false;
            g_be.pendingForceUpdateBalloon = false;
        } else if (payload->seq == g_be.updateCheckSeq) {
            g_be.lastUpdateCheckTick = GetTickCount64();
            g_be.cachedUpdate        = payload->result;
            g_be.hasCachedUpdate     = true;
            accepted = true;
            if (payload->notifyBalloon && payload->result.ok && payload->result.updateAvailable) {
                notify = true;
                latestTag = payload->result.latestTag;
            }
        }
    }
    if (accepted) {
        if (g_be.callbacks.onStateChanged) g_be.callbacks.onStateChanged();
        if (notify) {
            ShowTrayBalloon(
                i18n::Tr("balloon.upd_avail.title"),
                i18n::TrFmt("balloon.upd_avail.msg", latestTag.c_str()),
                NIIF_INFO);
        }
    }
    delete payload;
    if (runFollowUp && !g_be.shuttingDownTray) {
        TriggerAsyncUpdateCheck(followBalloon, /*forceCheck=*/true);
    }
}

void TriggerInstantRevertInternal(RevertNotifyMode mode) {
    const bool isEmergency = (mode == RevertNotifyMode::kEmergency || mode == RevertNotifyMode::kStopAll);
    g_be.generalSettings.enabled = false;
    SaveEnabledStateToIni(false);
    if (g_be.shared.IsValid()) {
        if (isEmergency) g_be.shared.TriggerEmergencyKill();
        else             g_be.shared.SetEnabled(false);
    }
    NativeRegistryGuard::RestoreNativeWindowsSettings();
    g_be.lastSymbolSyncState = 0;
    BroadcastSystemFontRefresh();
    UpdateTrayIconAndTitle();

    if (mode == RevertNotifyMode::kEmergency) {
        LogMessage(L"Tray", L"Emergency Kill triggered. Reverted to native Windows rendering.");
        ShowTrayBalloon(i18n::Tr("balloon.kill.title"), i18n::Tr("balloon.kill.msg"), NIIF_WARNING);
    } else if (mode == RevertNotifyMode::kStopAll) {
        LogMessage(L"Tray", L"Full shutdown requested. Stopping background engine and tray.");
        ShowTrayBalloon(i18n::Tr("balloon.stop_all.title"), i18n::Tr("balloon.stop_all.msg"), NIIF_INFO);
    } else {
        ShowTrayBalloon(i18n::Tr("balloon.off.title"), i18n::Tr("balloon.off.msg"), NIIF_INFO);
    }
    if (g_be.callbacks.onStateChanged) g_be.callbacks.onStateChanged();
}

void EnableMacOSRenderingInternal() {
    g_be.generalSettings.enabled = true;
    PersistCurrentSettings();
    LaunchBackgroundServiceIfNeeded();
    if (!g_be.shared.IsValid()) {
        g_be.shared.CreateOrOpen(false);
    }
    if (g_be.shared.IsValid()) {
        g_be.shared.UpdateConfig(g_be.editingCfg);
        g_be.shared.SetTraceLogEnabled(g_be.generalSettings.enableTraceLog);
        g_be.shared.SetChromiumBoostMode(g_be.generalSettings.chromiumBoostMode);
        g_be.shared.SetAutoGdiScalingEnabled(g_be.generalSettings.autoGdiScaling);
        g_be.shared.SetNfdRenderMode(g_be.generalSettings.nfdRenderMode);
        g_be.shared.SetNfdIndicatorConfig(g_be.generalSettings.nfdIndicator);
        g_be.shared.SetEnabled(true);
    }
    if (g_be.editingCfg.forceDisableClearType) {
        NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(g_be.editingCfg, g_be.generalSettings.chromiumBoostMode);
    } else {
        ActivateSaeotSymbolsFont();
    }
    g_be.lastSymbolSyncState = 1;
    BroadcastSystemFontRefresh();
    UpdateTrayIconAndTitle();

    if (IsServiceRunning()) {
        ShowTrayBalloon(
            i18n::Tr("balloon.active.title"),
            IsServiceElevated() ? i18n::Tr("balloon.active.admin") : i18n::Tr("balloon.active.user"),
            NIIF_INFO);
    } else {
        ShowTrayBalloon(
            i18n::Tr("balloon.svc_fail.title"),
            i18n::Tr("balloon.svc_fail.msg"),
            NIIF_WARNING);
    }
    if (g_be.callbacks.onStateChanged) g_be.callbacks.onStateChanged();
}

void ShowContextMenu(HWND hwnd) {
    if (g_be.shuttingDownTray || g_be.uiActionBusy) return;
    SyncUiThemeState(false);
    SetUxThemePreferredAppMode(g_be.trayMenuDarkMode ? PreferredAppMode::ForceDark : PreferredAppMode::ForceLight);

    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    TrayVisualState st = QueryVisualState();
    std::wstring statusHdr;
    if (st == kVisualActive) {
        std::wstring pName = PresetToName(static_cast<SaeotPreset>(g_be.editingCfg.preset));
        statusHdr = i18n::TrFmt("menu.status.active", pName.c_str());
    } else if (st == kVisualInactive) {
        statusHdr = i18n::Tr("menu.status.inactive");
    } else {
        statusHdr = i18n::Tr("menu.status.stopped");
    }

    AppendMenuW(menu, MF_STRING | MF_DISABLED, 0, statusHdr.c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    AppendMenuW(menu, MF_STRING, kCmdOpenPreview, i18n::Tr("menu.open_settings").c_str());
    if (g_be.clipboardHasNfd && g_be.clipboardNfdComposedCount > 0) {
        std::wstring clipMenuStr = i18n::TrFmt("menu.nfd_clip_normalize",
            g_be.clipboardNfdComposedCount, g_be.clipboardNfdPreview.c_str());
        AppendMenuW(menu, MF_STRING, kCmdNormalizeClipNfd, clipMenuStr.c_str());
    }
    if (g_be.diagFailureCount > 0) {
        std::wstring errMenuStr = i18n::TrFmt("menu.diag_errors", g_be.diagFailureCount);
        AppendMenuW(menu, MF_STRING, kCmdOpenDiagLogs, errMenuStr.c_str());
    }
    {
        std::lock_guard<std::mutex> lock(g_be.updateMutex);
        if (g_be.hasCachedUpdate && g_be.cachedUpdate.ok &&
            g_be.cachedUpdate.channel == g_be.generalSettings.updateChannel &&
            g_be.cachedUpdate.updateAvailable) {
            std::wstring updMenuStr = i18n::TrFmt(
                g_be.cachedUpdate.isChannelSwitch ? "menu.install_release" : "menu.update_avail",
                g_be.cachedUpdate.latestVersion.c_str());
            AppendMenuW(menu, MF_STRING, kCmdCheckUpdate, updMenuStr.c_str());
        }
    }
    ReloadMacInputFromDisk(false);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu,
        MF_STRING | (g_be.macInputSettings.specialCharsEnabled ? MF_CHECKED : MF_UNCHECKED),
        kCmdToggleMacChars,
        i18n::Tr("menu.macinput.chars").c_str());
    AppendMenuW(menu,
        MF_STRING | (g_be.macInputSettings.subwordNavEnabled ? MF_CHECKED : MF_UNCHECKED),
        kCmdToggleMacSubword,
        i18n::Tr("menu.macinput.subword").c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kCmdStopAll, i18n::Tr("menu.stop_all").c_str());

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
    DestroyMenu(menu);

    if (g_be.trayMenuDarkMode != g_be.uiDarkMode) {
        SetUxThemePreferredAppMode(g_be.uiDarkMode ? PreferredAppMode::ForceDark : PreferredAppMode::ForceLight);
    }
}

bool LoadPreviewFont() {
    if (g_be.previewFaceKey != 0) return true;
    g_be.previewEngine.Initialize();
    const wchar_t* candidates[] = {
        L"C:\\Windows\\Fonts\\malgun.ttf",
        L"C:\\Windows\\Fonts\\segoeui.ttf",
        L"C:\\Windows\\Fonts\\arial.ttf"
    };
    for (const wchar_t* p : candidates) {
        if (GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES) {
            uint64_t key = ComputeFontKeyHash(p, wcslen(p) * sizeof(wchar_t), 0xA11CE01ULL);
            if (g_be.previewEngine.LoadFaceFromFile(key, p, 0)) {
                g_be.previewFaceKey = key;
                return true;
            }
        }
    }
    return false;
}

uint64_t HashWideTextFnv1a(const std::wstring& s) noexcept {
    uint64_t h = 14695981039346656037ULL;
    for (wchar_t ch : s) {
        h ^= static_cast<uint64_t>(static_cast<uint16_t>(ch));
        h *= 1099511628211ULL;
    }
    return h ? h : 1ULL;
}

void ClearClipboardNfdPendingState() noexcept {
    g_be.clipboardHasNfd           = false;
    g_be.clipboardNfdComposedCount = 0;
    g_be.clipboardNfdPreview.clear();
    g_be.lastBalloonIsNfdClipboard = false;
}

bool ReadClipboardUnicodeTextSafe(HWND owner, std::wstring& outText, bool& outIsFileDrop) {
    outText.clear();
    outIsFileDrop = false;

    // Strictly never inspect or normalize Explorer file copies (CF_HDROP)!
    if (IsClipboardFormatAvailable(CF_HDROP)) {
        outIsFileDrop = true;
        return false;
    }
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) {
        return false;
    }

    bool opened = false;
    for (int attempt = 0; attempt < 4; ++attempt) {
        if (OpenClipboard(owner)) {
            opened = true;
            break;
        }
        Sleep(15);
    }
    if (!opened) return false;

    bool ok = false;
    if (!IsClipboardFormatAvailable(CF_HDROP)) {
        HANDLE hData = GetClipboardData(CF_UNICODETEXT);
        if (hData) {
            const SIZE_T maxBytes = GlobalSize(hData);
            const size_t maxWchars = std::min<size_t>(maxBytes / sizeof(wchar_t), 262144u);
            if (maxWchars > 0) {
                const wchar_t* ptr = static_cast<const wchar_t*>(GlobalLock(hData));
                if (ptr) {
                    const size_t len = wcsnlen(ptr, maxWchars);
                    if (len > 0 && len < 262144u) {
                        outText.assign(ptr, len);
                        ok = true;
                    }
                    GlobalUnlock(hData);
                }
            }
        }
    } else {
        outIsFileDrop = true;
    }
    CloseClipboard();
    return ok;
}

bool WriteClipboardUnicodeTextSelfSafe(HWND owner, const std::wstring& text) {
    if (text.empty()) return false;
    bool opened = false;
    for (int attempt = 0; attempt < 4; ++attempt) {
        if (OpenClipboard(owner)) {
            opened = true;
            break;
        }
        Sleep(15);
    }
    if (!opened) return false;

    bool ok = false;
    if (EmptyClipboard()) {
        const size_t bytes = (text.size() + 1u) * sizeof(wchar_t);
        HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (hMem) {
            void* p = GlobalLock(hMem);
            if (p) {
                std::memcpy(p, text.c_str(), bytes);
                GlobalUnlock(hMem);
                if (SetClipboardData(CF_UNICODETEXT, hMem)) {
                    ok = true;
                } else {
                    GlobalFree(hMem);
                }
            } else {
                GlobalFree(hMem);
            }
        }
    }
    CloseClipboard();
    if (ok) {
        g_be.lastSelfClipboardSeq = GetClipboardSequenceNumber();
    }
    return ok;
}

void HandleClipboardUpdateForNfd(HWND hwnd, bool fromUserModeChange) {
    if (g_be.shuttingDownTray || g_be.osSessionEnding) return;

    const SaeotClipboardNfdMode mode = g_be.generalSettings.clipboardNfdMode;
    if (mode == kClipboardNfdOff) {
        ClearClipboardNfdPendingState();
        return;
    }
    if (QueryVisualState() != kVisualActive) {
        ClearClipboardNfdPendingState();
        return;
    }

    const DWORD seq = GetClipboardSequenceNumber();
    if (!fromUserModeChange && g_be.lastSelfClipboardSeq != 0 && seq == g_be.lastSelfClipboardSeq) {
        return;
    }

    std::wstring clipText;
    bool isFileDrop = false;
    if (!ReadClipboardUnicodeTextSafe(hwnd, clipText, isFileDrop) || isFileDrop ||
        !MightContainNfdSequence(clipText.c_str(), clipText.size())) {
        ClearClipboardNfdPendingState();
        return;
    }

    std::wstring nfcText;
    size_t composedCount = 0;
    if (!NormalizeStringNfdToNfc(clipText, nfcText, &composedCount) || composedCount == 0) {
        ClearClipboardNfdPendingState();
        return;
    }

    const uint64_t hash = HashWideTextFnv1a(clipText);
    const std::wstring preview = FormatNfdPreviewSnippet(nfcText, 34u);

    if (mode == kClipboardNfdAuto) {
        if (WriteClipboardUnicodeTextSelfSafe(hwnd, nfcText)) {
            ClearClipboardNfdPendingState();
            if (hash != g_be.lastNotifiedClipboardNfdHash || fromUserModeChange) {
                g_be.lastNotifiedClipboardNfdHash = hash;
                ShowTrayBalloon(
                    i18n::Tr("balloon.nfd_clip_auto.title"),
                    i18n::TrFmt("balloon.nfd_clip_auto.msg", composedCount, preview.c_str()),
                    NIIF_INFO);
            }
        }
        return;
    }

    // kClipboardNfdNotify (default): expose 1-click tray menu action + clickable notification balloon
    g_be.clipboardHasNfd           = true;
    g_be.clipboardNfdComposedCount = composedCount;
    g_be.clipboardNfdPreview       = preview;
    if (hash != g_be.lastNotifiedClipboardNfdHash || fromUserModeChange) {
        g_be.lastNotifiedClipboardNfdHash = hash;
        ShowTrayBalloon(
            i18n::Tr("balloon.nfd_clip.title"),
            i18n::TrFmt("balloon.nfd_clip.msg", composedCount, preview.c_str()),
            NIIF_INFO);
        g_be.lastBalloonIsNfdClipboard = true;
    }
}

LRESULT CALLBACK TrayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (g_wmTaskbarCreated != 0 && msg == g_wmTaskbarCreated) {
        g_be.trayIconAdded = false;
        RebuildTrayStatusIconsIfNeeded(true);
        EnsureTrayIconAdded();
        UpdateTrayIconAndTitle();
        return 0;
    }

    switch (msg) {
        case WM_TIMER: {
            if (wParam == kTrayRetryTimerId) {
                EnsureTrayIconAdded();
                return 0;
            }
            if (wParam == kDisplayChangeTimerId) {
                KillTimer(hwnd, kDisplayChangeTimerId);
                RebuildTrayStatusIconsIfNeeded(false);
                if (g_be.shared.IsValid() && g_be.shared.IsRenderingActive()) {
                    // Signal active hooked processes to adapt their multi-monitor glyph cache capacity
                    // for the live monitor count (dual/triple/quad/N-monitor) WITHOUT wiping warm glyphs
                    // and WITHOUT triggering a 7x synchronous HWND_BROADCAST storm (Windows already
                    // delivers WM_DISPLAYCHANGE & WM_DPICHANGED natively to every window!).
                    g_be.shared.NotifyDisplayChanged();
                    const SaeotConfig cfgCopy = g_be.shared.Get()->config;
                    const SaeotChromiumBoostMode boostCopy = g_be.shared.GetChromiumBoostMode();
                    if (cfgCopy.forceDisableClearType &&
                        !g_avalonDisplaySyncInFlight.exchange(true, std::memory_order_acq_rel)) {
                        std::thread([cfgCopy, boostCopy]() {
                            NativeRegistryGuard::SyncAvalonDisplaysForTopologyChange(cfgCopy, boostCopy);
                            g_avalonDisplaySyncInFlight.store(false, std::memory_order_release);
                        }).detach();
                    }
                }
                if (g_be.callbacks.onStateChanged) g_be.callbacks.onStateChanged();
                return 0;
            }
            if (wParam == kBgUpdateTimerId) {
                KillTimer(hwnd, kBgUpdateTimerId);
                if (!g_be.bgUpdateChecked) {
                    g_be.bgUpdateChecked = true;
                    TriggerAsyncUpdateCheck(/*notifyBalloon=*/true, /*forceCheck=*/false);
                }
                return 0;
            }
            if (wParam == kSyncTimerId) {
                if (!g_be.trayIconAdded) EnsureTrayIconAdded();
                if (!g_be.shared.IsValid()) g_be.shared.OpenExisting(false);

                LONG curGen = g_be.shared.IsValid() ? g_be.shared.Get()->generation : -1;
                if (g_be.shared.IsValid() && g_be.shared.Get()->trayPid == 0) {
                    InterlockedExchange(&g_be.shared.Get()->trayPid, static_cast<LONG>(GetCurrentProcessId()));
                }

                TrayVisualState curSt = QueryVisualState();
                LONG curProcs = g_be.shared.IsValid() ? g_be.shared.Get()->activeHookedProcesses : 0;
                LONG curEbdtCached = g_be.shared.IsValid() ? g_be.shared.Get()->ebdtCachedMirrors : 0;
                LONG64 curEbdtHits = g_be.shared.IsValid() ? g_be.shared.Get()->totalEbdtMirrorRedirects : 0;
                bool stateOrGenChanged = (curGen != g_be.lastObservedGen) || (curSt != g_be.lastVisualState);
                bool countersChanged = (curProcs != g_be.lastHookedProcs) ||
                                       (curEbdtCached != g_be.lastEbdtCached) ||
                                       (curEbdtHits != g_be.lastEbdtHits);
                bool notifyUi = false;

                if (stateOrGenChanged) {
                    g_be.lastObservedGen = curGen;
                    g_be.lastHookedProcs = curProcs;
                    g_be.lastEbdtCached  = curEbdtCached;
                    g_be.lastEbdtHits    = curEbdtHits;

                    // Keep the logged-in interactive desktop user's HKCU symbol shadows synced
                    // even when saeot_svc.exe runs under a separate elevated admin account (over-the-shoulder UAC).
                    if (!g_be.shuttingDownTray && !g_be.osSessionEnding && !IsTrayUpgradeRecentlyLaunched()) {
                        if (curSt == kVisualActive && g_be.lastSymbolSyncState != 1) {
                            ActivateSaeotSymbolsFont();
                            BroadcastSystemFontRefresh();
                            g_be.lastSymbolSyncState = 1;
                        } else if (curSt != kVisualActive && g_be.lastSymbolSyncState == 1) {
                            DeactivateSaeotSymbolsFont();
                            BroadcastSystemFontRefresh();
                            g_be.lastSymbolSyncState = 0;
                        }
                    }

                    if (g_be.shared.IsValid()) {
                        const uint32_t oldTier = ComputeHanjaBoostTier(g_be.editingCfg, g_be.generalSettings.chromiumBoostMode);
                        g_be.editingCfg = g_be.shared.Get()->config;
                        g_be.generalSettings.chromiumBoostMode = g_be.shared.GetChromiumBoostMode();
                        g_be.generalSettings.autoGdiScaling    = g_be.shared.IsAutoGdiScalingEnabled();
                        g_be.generalSettings.nfdRenderMode     = g_be.shared.GetNfdRenderMode();
                        g_be.generalSettings.nfdIndicator      = g_be.shared.GetNfdIndicatorConfig();
                        const uint32_t newTier = ComputeHanjaBoostTier(g_be.editingCfg, g_be.generalSettings.chromiumBoostMode);
                        if (newTier != oldTier) g_be.ebdtSummaryLoaded = false;
                    }

                    std::wstring diskLang = LoadLanguageFromIni();
                    if (diskLang != g_be.generalSettings.language) {
                        g_be.generalSettings.language = diskLang;
                        i18n::SetLanguage(diskLang);
                        RegisterProductNotificationIdentity(false);
                        if (g_be.callbacks.onLanguageChanged) g_be.callbacks.onLanguageChanged();
                    }
                    std::wstring diskTheme = LoadUiThemeFromIni();
                    if (diskTheme != g_be.generalSettings.uiTheme) {
                        g_be.generalSettings.uiTheme = diskTheme;
                        SyncUiThemeState(true);
                    }
                    FontSubstitutionSettings diskSub{};
                    if (LoadFontSubstitutionSettings(diskSub) && !(diskSub == g_be.fontSubSettings)) {
                        g_be.fontSubSettings = std::move(diskSub);
                        ++g_be.fontSubRevision;
                    }
                    MacInputSettings diskMac{};
                    LoadMacInputSettings(diskMac);
                    if (!(diskMac == g_be.macInputSettings)) {
                        g_be.macInputSettings = std::move(diskMac);
                        ++g_be.macInputRevision;
                    }
                    ReloadUserExclusionsFromDisk(false);
                    UpdateTrayIconAndTitle();
                    notifyUi = true;
                } else if (countersChanged) {
                    g_be.lastHookedProcs = curProcs;
                    g_be.lastEbdtCached  = curEbdtCached;
                    g_be.lastEbdtHits    = curEbdtHits;
                    notifyUi = true;
                }

                if (RefreshDiagFailureStatus(true)) {
                    notifyUi = true;
                }

                const bool diskErrNotif = LoadErrorNotificationsFromIni();
                if (diskErrNotif != g_be.generalSettings.enableErrorNotifications) {
                    g_be.generalSettings.enableErrorNotifications = diskErrNotif;
                    notifyUi = true;
                }
                const SaeotClipboardNfdMode diskClipNfd = LoadClipboardNfdModeFromIni();
                if (diskClipNfd != g_be.generalSettings.clipboardNfdMode) {
                    g_be.generalSettings.clipboardNfdMode = diskClipNfd;
                    if (diskClipNfd == kClipboardNfdOff) {
                        ClearClipboardNfdPendingState();
                    }
                    notifyUi = true;
                }

                const std::wstring diskThemeNow = LoadUiThemeFromIni();
                if (diskThemeNow != g_be.generalSettings.uiTheme) {
                    g_be.generalSettings.uiTheme = diskThemeNow;
                    SyncUiThemeState(true);
                } else if (g_be.generalSettings.uiTheme == L"auto") {
                    SyncUiThemeState(false);
                }
                // Always keep taskbar tray icons synchronized to SystemUsesLightTheme & taskbar DPI
                RebuildTrayStatusIconsIfNeeded(false);

                const SaeotUpdateChannel diskChNow = LoadUpdateChannelFromIni();
                if (diskChNow != g_be.generalSettings.updateChannel) {
                    g_be.generalSettings.updateChannel = diskChNow;
                    TriggerAsyncUpdateCheck(/*notifyBalloon=*/false, /*forceCheck=*/true);
                    notifyUi = true;
                }

                if (notifyUi && g_be.callbacks.onStateChanged) {
                    g_be.callbacks.onStateChanged();
                }
            }
            return 0;
        }
        case WM_UPD_BG_RESULT:
            HandleAsyncUpdateResult(lParam);
            return 0;
        case WM_TOGGLE_OP_DONE: {
            auto* done = reinterpret_cast<BgToggleDonePayload*>(lParam);
            g_be.toggleTargetState.store(0, std::memory_order_release);
            g_be.toggleOpInFlight.store(false, std::memory_order_release);
            if (done) {
                g_be.generalSettings.enabled = done->wantEnable;
                g_be.lastSymbolSyncState     = done->wantEnable ? 1 : 0;
                if (!g_be.shared.IsValid()) {
                    g_be.shared.OpenExisting(false);
                }
            }
            UpdateTrayIconAndTitle();
            if (done) {
                if (done->wantEnable) {
                    if (done->svcRunning) {
                        ShowTrayBalloon(
                            i18n::Tr("balloon.active.title"),
                            done->svcElevated ? i18n::Tr("balloon.active.admin") : i18n::Tr("balloon.active.user"),
                            NIIF_INFO);
                    } else {
                        ShowTrayBalloon(
                            i18n::Tr("balloon.svc_fail.title"),
                            i18n::Tr("balloon.svc_fail.msg"),
                            NIIF_WARNING);
                    }
                } else {
                    ShowTrayBalloon(i18n::Tr("balloon.off.title"), i18n::Tr("balloon.off.msg"), NIIF_INFO);
                }
                delete done;
            }
            if (g_be.callbacks.onStateChanged) g_be.callbacks.onStateChanged();
            return 0;
        }
        case WM_SYNC_UI_THEME:
            g_be.generalSettings.uiTheme = LoadUiThemeFromIni();
            SyncUiThemeState(true);
            return 0;
        case WM_SYNC_UPDATE_CHANNEL: {
            const SaeotUpdateChannel diskCh = LoadUpdateChannelFromIni();
            g_be.generalSettings.updateChannel = diskCh;
            TriggerAsyncUpdateCheck(/*notifyBalloon=*/false, /*forceCheck=*/true);
            if (g_be.callbacks.onStateChanged) g_be.callbacks.onStateChanged();
            return 0;
        }
        case WM_SETTINGCHANGE: {
            const wchar_t* area = reinterpret_cast<const wchar_t*>(lParam);
            if (!area || _wcsicmp(area, L"ImmersiveColorSet") == 0) {
                SyncUiThemeState(true);
                RebuildTrayStatusIconsIfNeeded(false);
            }
            return 0;
        }
        case WM_DWMCOLORIZATIONCOLORCHANGED: {
            SyncUiThemeState(true);
            return 0;
        }
        case WM_DPICHANGED:
            RebuildTrayStatusIconsIfNeeded(false);
            return 0;
        case WM_FONTCHANGE:
            InvalidateInstalledFontCatalog();
            return 0;
        case WM_OPEN_PREVIEW_FROM_CLI: {
            UiNavPage targetPage = UiNavPage::Rendering;
            if (wParam >= static_cast<WPARAM>(UiNavPage::Rendering) &&
                wParam <= static_cast<WPARAM>(UiNavPage::General)) {
                targetPage = static_cast<UiNavPage>(wParam);
            }
            if (g_be.callbacks.onOpenPage) g_be.callbacks.onOpenPage(targetPage);
            return 0;
        }
        case WM_SHOW_POST_UPGRADE_RPT: {
            if (g_be.pendingUpgradeReport.valid) {
                PendingUpgradeReport rpt = g_be.pendingUpgradeReport;
                g_be.pendingUpgradeReport.valid = false;
                const auto stillAlive = FilterStillRunningHookedProcesses(rpt.preUpgradeHooked);
                const std::wstring verStr = rpt.toVersion.empty() ? std::wstring(kAppVersionW) : rpt.toVersion;
                if (stillAlive.empty()) {
                    ShowTrayBalloon(
                        i18n::Tr("balloon.upd_done.title"),
                        i18n::TrFmt("balloon.upd_done.msg_none", verStr.c_str()),
                        NIIF_INFO);
                } else {
                    ShowTrayBalloon(
                        i18n::Tr("balloon.upd_done.title"),
                        i18n::TrFmt("balloon.upd_done.msg_restart", verStr.c_str(), stillAlive.size()),
                        NIIF_INFO);
                }
                if (g_be.callbacks.onShowPostUpgradeReport) {
                    g_be.callbacks.onShowPostUpgradeReport(rpt);
                }
            }
            return 0;
        }
        case WM_DISPLAYCHANGE: {
            // Coalesce multi-monitor (dual/triple/quad+) Display Settings / HDR / VRR / hot-plug
            // WM_DISPLAYCHANGE bursts into a single trailing 1.5s non-blocking update!
            g_be.lastDisplayChangeTick = GetTickCount64();
            SetTimer(hwnd, kDisplayChangeTimerId, kDisplayChangeDebounceMs, nullptr);
            return 0;
        }
        case WM_CLIPBOARDUPDATE:
            HandleClipboardUpdateForNfd(hwnd, false);
            return 0;
        case WM_HOTKEY:
            if (wParam == kHotkeyEmergency) {
                ActionEmergencyRevert();
            }
            return 0;
        case WM_TRAYICON:
            if (g_be.shuttingDownTray) return 0;
            if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
                ShowContextMenu(hwnd);
            } else if (lParam == WM_LBUTTONDBLCLK) {
                if (g_be.callbacks.onOpenPage) g_be.callbacks.onOpenPage(UiNavPage::Rendering);
            } else if (lParam == NIN_BALLOONUSERCLICK) {
                if (g_be.lastBalloonIsNfdClipboard && g_be.clipboardHasNfd) {
                    g_be.lastBalloonIsNfdClipboard = false;
                    ActionNormalizeClipboardNfdNow(true);
                }
            }
            return 0;
        case WM_COMMAND:
            if (g_be.shuttingDownTray) return 0;
            switch (LOWORD(wParam)) {
                case kCmdOpenPreview:
                    if (g_be.callbacks.onOpenPage) g_be.callbacks.onOpenPage(UiNavPage::Rendering);
                    break;
                case kCmdNormalizeClipNfd:
                    ActionNormalizeClipboardNfdNow(true);
                    break;
                case kCmdCheckUpdate:
                    if (g_be.callbacks.onOpenPage) g_be.callbacks.onOpenPage(UiNavPage::Updates);
                    break;
                case kCmdOpenDiagLogs:
                    if (g_be.callbacks.onOpenPage) g_be.callbacks.onOpenPage(UiNavPage::Diagnostics);
                    break;
                case kCmdToggleMacChars:
                    ActionToggleMacInputSpecialChars();
                    break;
                case kCmdToggleMacSubword:
                    ActionToggleMacInputSubword();
                    break;
                case kCmdStopAll:
                    ActionStopAllAndExit();
                    break;
            }
            return 0;
        case WM_QUERYENDSESSION:
            g_be.osSessionEnding = true;
            return TRUE;
        case WM_ENDSESSION:
            if (wParam != 0) {
                g_be.osSessionEnding = true;
                g_be.shuttingDownTray = true;
            }
            return 0;
        case WM_CLOSE:
            // External stop signal (e.g. from saeot_cli stop / saeot_setup.exe)
            g_be.shuttingDownTray = true;
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            if (g_be.clipboardListenerAdded) {
                RemoveClipboardFormatListener(hwnd);
                g_be.clipboardListenerAdded = false;
            }
            UnregisterHotKey(hwnd, kHotkeyEmergency);
            KillTimer(hwnd, kSyncTimerId);
            KillTimer(hwnd, kTrayRetryTimerId);
            KillTimer(hwnd, kBgUpdateTimerId);
            KillTimer(hwnd, kDisplayChangeTimerId);
            if (g_be.trayIconAdded) {
                Shell_NotifyIconW(NIM_DELETE, &g_be.nid);
                g_be.trayIconAdded = false;
            }
            g_be.hwndTray = nullptr;
            if (g_be.callbacks.onRequestAppExit) {
                g_be.callbacks.onRequestAppExit();
            }
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

TrayBackendState& Backend() noexcept { return g_be; }

std::wstring EnsureCachedBrandIconFile() {
    wchar_t localApp[MAX_PATH]{};
    DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", localApp, _countof(localApp));
    if (len == 0 || len >= _countof(localApp)) return L"";

    std::wstring dir = std::wstring(localApp, len) + L"\\saeot";
    CreateDirectoryW(dir.c_str(), nullptr);
    std::wstring icoPath = dir + L"\\saeot.ico";

    HRSRC hRes = FindResourceW(nullptr, MAKEINTRESOURCEW(2), RT_RCDATA);
    if (!hRes) return L"";
    DWORD resSize = SizeofResource(nullptr, hRes);
    HGLOBAL hMem = LoadResource(nullptr, hRes);
    const void* resData = hMem ? LockResource(hMem) : nullptr;
    if (!resData || resSize == 0) return L"";

    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (GetFileAttributesExW(icoPath.c_str(), GetFileExInfoStandard, &fad) &&
        fad.nFileSizeHigh == 0 && fad.nFileSizeLow == resSize) {
        // Verify exact byte equality so icon updates of identical byte length still overwrite cleanly
        HANDLE hExisting = CreateFileW(icoPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                       nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hExisting != INVALID_HANDLE_VALUE) {
            std::vector<uint8_t> existing(resSize);
            DWORD rd = 0;
            const bool same = ReadFile(hExisting, existing.data(), resSize, &rd, nullptr) &&
                              rd == resSize &&
                              std::memcmp(existing.data(), resData, resSize) == 0;
            CloseHandle(hExisting);
            if (same) return icoPath;
        }
    }

    HANDLE hFile = CreateFileW(icoPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(hFile, resData, resSize, &written, nullptr);
        CloseHandle(hFile);
        if (written == resSize) return icoPath;
    }
    return L"";
}

bool LoadEmbeddedAppIconPremulBGRA(int& outWidth, int& outHeight, std::vector<uint8_t>& outPremulBgra, int targetSizePx) {
    outWidth = 0;
    outHeight = 0;
    outPremulBgra.clear();

    // Decode & cache the 256x256 straight-BGRA master once so per-DPI 1:1 downscales stay <0.2ms.
    static std::mutex s_masterMutex;
    static int s_masterW = 0;
    static int s_masterH = 0;
    static std::vector<uint8_t> s_masterStraightBgra;

    int srcW = 0;
    int srcH = 0;
    std::vector<uint8_t> masterCopy;
    {
        std::lock_guard<std::mutex> lock(s_masterMutex);
        if (s_masterW > 0 && s_masterH > 0 && !s_masterStraightBgra.empty()) {
            srcW = s_masterW;
            srcH = s_masterH;
            masterCopy = s_masterStraightBgra;
        }
    }

    if (masterCopy.empty()) {
        HRSRC hRes = FindResourceW(nullptr, MAKEINTRESOURCEW(2), RT_RCDATA);
        if (!hRes) return false;
        const DWORD resSize = SizeofResource(nullptr, hRes);
        HGLOBAL hMem = LoadResource(nullptr, hRes);
        const auto* resData = hMem ? static_cast<const uint8_t*>(LockResource(hMem)) : nullptr;
        if (!resData || resSize == 0) return false;

        std::vector<uint8_t> pngBytes;
        if (!ExtractLargestPngFromIcoBytes(resData, resSize, pngBytes) || pngBytes.empty()) {
            return false;
        }

        IWICImagingFactory* wic = nullptr;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) || !wic) {
            return false;
        }
        IWICStream* stream = nullptr;
        if (SUCCEEDED(wic->CreateStream(&stream)) && stream) {
            if (SUCCEEDED(stream->InitializeFromMemory(pngBytes.data(), static_cast<DWORD>(pngBytes.size())))) {
                IWICBitmapDecoder* dec = nullptr;
                if (SUCCEEDED(wic->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnLoad, &dec)) && dec) {
                    IWICBitmapFrameDecode* frame = nullptr;
                    if (SUCCEEDED(dec->GetFrame(0, &frame)) && frame) {
                        UINT w = 0, h = 0;
                        if (SUCCEEDED(frame->GetSize(&w, &h)) && w > 0 && h > 0 && w <= 1024 && h <= 1024) {
                            IWICFormatConverter* conv = nullptr;
                            if (SUCCEEDED(wic->CreateFormatConverter(&conv)) && conv) {
                                if (SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat32bppBGRA,
                                        WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
                                    masterCopy.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
                                    if (SUCCEEDED(conv->CopyPixels(nullptr, w * 4u,
                                            static_cast<UINT>(masterCopy.size()), masterCopy.data()))) {
                                        srcW = static_cast<int>(w);
                                        srcH = static_cast<int>(h);
                                    } else {
                                        masterCopy.clear();
                                    }
                                }
                                conv->Release();
                            }
                        }
                        frame->Release();
                    }
                    dec->Release();
                }
            }
            stream->Release();
        }
        wic->Release();

        if (masterCopy.empty() || srcW <= 0 || srcH <= 0) {
            return false;
        }
        std::lock_guard<std::mutex> lock(s_masterMutex);
        if (s_masterStraightBgra.empty()) {
            s_masterW = srcW;
            s_masterH = srcH;
            s_masterStraightBgra = masterCopy;
        }
    }

    const int dstW = (targetSizePx > 0) ? std::clamp(targetSizePx, 16, 512) : srcW;
    const int dstH = dstW;

    if (dstW == srcW && dstH == srcH) {
        outPremulBgra.resize(masterCopy.size());
        for (size_t i = 0; i < masterCopy.size(); i += 4u) {
            const uint32_t a = masterCopy[i + 3u];
            outPremulBgra[i + 0u] = static_cast<uint8_t>((static_cast<uint32_t>(masterCopy[i + 0u]) * a + 127u) / 255u);
            outPremulBgra[i + 1u] = static_cast<uint8_t>((static_cast<uint32_t>(masterCopy[i + 1u]) * a + 127u) / 255u);
            outPremulBgra[i + 2u] = static_cast<uint8_t>((static_cast<uint32_t>(masterCopy[i + 2u]) * a + 127u) / 255u);
            outPremulBgra[i + 3u] = static_cast<uint8_t>(a);
        }
        outWidth = srcW;
        outHeight = srcH;
        return true;
    }

    // Linear-light (gamma 2.2) premultiplied area-box downsampling to exact 1:1 physical pixels:
    // Eliminates WinUI WriteableBitmap's single-pass GPU bilinear undersampling (which breaks thin
    // squircle glass rims into stepped corners) while keeping zero bicubic ringing around the white glyph!
    double toLin[256]{};
    for (int i = 0; i < 256; ++i) {
        toLin[i] = std::pow(static_cast<double>(i) / 255.0, 2.2);
    }

    outPremulBgra.resize(static_cast<size_t>(dstW) * static_cast<size_t>(dstH) * 4u, 0u);
    const double scaleX = static_cast<double>(srcW) / static_cast<double>(dstW);
    const double scaleY = static_cast<double>(srcH) / static_cast<double>(dstH);

    for (int dy = 0; dy < dstH; ++dy) {
        const double sy0 = static_cast<double>(dy) * scaleY;
        const double sy1 = static_cast<double>(dy + 1) * scaleY;
        const int iy0 = std::clamp(static_cast<int>(std::floor(sy0)), 0, srcH - 1);
        const int iy1 = std::clamp(static_cast<int>(std::ceil(sy1)) - 1, iy0, srcH - 1);

        for (int dx = 0; dx < dstW; ++dx) {
            const double sx0 = static_cast<double>(dx) * scaleX;
            const double sx1 = static_cast<double>(dx + 1) * scaleX;
            const int ix0 = std::clamp(static_cast<int>(std::floor(sx0)), 0, srcW - 1);
            const int ix1 = std::clamp(static_cast<int>(std::ceil(sx1)) - 1, ix0, srcW - 1);

            double sumA = 0.0, sumR = 0.0, sumG = 0.0, sumB = 0.0, sumW = 0.0;
            for (int y = iy0; y <= iy1; ++y) {
                const double wy = std::min(static_cast<double>(y + 1), sy1) - std::max(static_cast<double>(y), sy0);
                if (wy <= 0.0) continue;
                const uint8_t* row = masterCopy.data() + static_cast<size_t>(y) * static_cast<size_t>(srcW) * 4u;
                for (int x = ix0; x <= ix1; ++x) {
                    const double wx = std::min(static_cast<double>(x + 1), sx1) - std::max(static_cast<double>(x), sx0);
                    if (wx <= 0.0) continue;
                    const double w = wx * wy;
                    const uint8_t* p = row + static_cast<size_t>(x) * 4u;
                    const double a = static_cast<double>(p[3]) / 255.0;
                    const double wa = w * a;
                    sumA += wa;
                    sumB += wa * toLin[p[0]];
                    sumG += wa * toLin[p[1]];
                    sumR += wa * toLin[p[2]];
                    sumW += w;
                }
            }

            const double outA = (sumW > 0.0) ? std::clamp(sumA / sumW, 0.0, 1.0) : 0.0;
            const uint8_t aByte = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(outA * 255.0)), 0, 255));
            uint8_t* dst = outPremulBgra.data() + (static_cast<size_t>(dy) * static_cast<size_t>(dstW) + static_cast<size_t>(dx)) * 4u;
            if (aByte == 0u || sumA <= 1e-9) {
                dst[0] = dst[1] = dst[2] = dst[3] = 0u;
            } else {
                const double sB = std::pow(std::clamp(sumB / sumA, 0.0, 1.0), 1.0 / 2.2);
                const double sG = std::pow(std::clamp(sumG / sumA, 0.0, 1.0), 1.0 / 2.2);
                const double sR = std::pow(std::clamp(sumR / sumA, 0.0, 1.0), 1.0 / 2.2);
                dst[0] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(sB * outA * 255.0)), 0, static_cast<int>(aByte)));
                dst[1] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(sG * outA * 255.0)), 0, static_cast<int>(aByte)));
                dst[2] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(sR * outA * 255.0)), 0, static_cast<int>(aByte)));
                dst[3] = aByte;
            }
        }
    }

    outWidth = dstW;
    outHeight = dstH;
    return true;
}

void RebuildTrayStatusIconsIfNeeded(bool force) {
    const bool wantDark = QuerySystemTaskbarDarkMode();
    const int  wantSize = QueryTaskbarTrayIconSizePx();
    if (!force &&
        g_be.iconActive && g_be.iconInactive && g_be.iconStopped &&
        g_be.iconActiveError && g_be.iconInactiveError && g_be.iconStoppedError &&
        wantDark == g_be.trayIconDarkMode &&
        wantSize == g_be.trayIconSizePx)
    {
        return;
    }

    HICON newActive      = CreateTrayStatusIcon(kVisualActive,   wantDark, wantSize, false);
    HICON newInactive    = CreateTrayStatusIcon(kVisualInactive, wantDark, wantSize, false);
    HICON newStopped     = CreateTrayStatusIcon(kVisualStopped,  wantDark, wantSize, false);
    HICON newActiveErr   = CreateTrayStatusIcon(kVisualActive,   wantDark, wantSize, true);
    HICON newInactiveErr = CreateTrayStatusIcon(kVisualInactive, wantDark, wantSize, true);
    HICON newStoppedErr  = CreateTrayStatusIcon(kVisualStopped,  wantDark, wantSize, true);
    HICON newWarnBal     = CreateTrayStatusIcon(kVisualActive,   wantDark, 48, true);

    HICON oldActive      = g_be.iconActive;
    HICON oldInactive    = g_be.iconInactive;
    HICON oldStopped     = g_be.iconStopped;
    HICON oldActiveErr   = g_be.iconActiveError;
    HICON oldInactiveErr = g_be.iconInactiveError;
    HICON oldStoppedErr  = g_be.iconStoppedError;
    HICON oldWarnBal     = g_be.balloonIconWarn;

    g_be.iconActive        = newActive;
    g_be.iconInactive      = newInactive;
    g_be.iconStopped       = newStopped;
    g_be.iconActiveError   = newActiveErr;
    g_be.iconInactiveError = newInactiveErr;
    g_be.iconStoppedError  = newStoppedErr;
    g_be.balloonIconWarn   = newWarnBal;
    g_be.trayIconDarkMode  = wantDark;
    g_be.trayIconSizePx    = wantSize;

    // Push updated HICON to Windows Shell before destroying previous handles!
    if (g_be.trayIconAdded && g_be.hwndTray && IsWindow(g_be.hwndTray)) {
        const TrayVisualState st = QueryVisualState();
        g_be.nid.hIcon = GetIconForState(st);
        NOTIFYICONDATAW nid = g_be.nid;
        nid.uFlags = NIF_ICON;
        Shell_NotifyIconW(NIM_MODIFY, &nid);
    }

    if (oldActive)      DestroyIcon(oldActive);
    if (oldInactive)    DestroyIcon(oldInactive);
    if (oldStopped)     DestroyIcon(oldStopped);
    if (oldActiveErr)   DestroyIcon(oldActiveErr);
    if (oldInactiveErr) DestroyIcon(oldInactiveErr);
    if (oldStoppedErr)  DestroyIcon(oldStoppedErr);
    if (oldWarnBal)     DestroyIcon(oldWarnBal);
}

void RegisterProductNotificationIdentity(bool setProcessAumid) {
    if (setProcessAumid) {
        SetCurrentProcessExplicitAppUserModelID(kAppUserModelId);
    }

    std::wstring displayName = i18n::Tr("app.toast.brand");
    if (displayName.empty()) displayName = (i18n::GetActiveLanguageCode() == L"ko") ? L"새옷" : L"Saeot";
    std::wstring iconUri = EnsureCachedBrandIconFile();

    HKEY hKey = nullptr;
    std::wstring subKey = std::wstring(L"Software\\Classes\\AppUserModelId\\") + kAppUserModelId;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, subKey.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) == ERROR_SUCCESS) {
        RegSetValueExW(hKey, L"DisplayName", 0, REG_SZ,
            reinterpret_cast<const BYTE*>(displayName.c_str()),
            static_cast<DWORD>((displayName.size() + 1) * sizeof(wchar_t)));
        if (!iconUri.empty()) {
            RegSetValueExW(hKey, L"IconUri", 0, REG_SZ,
                reinterpret_cast<const BYTE*>(iconUri.c_str()),
                static_cast<DWORD>((iconUri.size() + 1) * sizeof(wchar_t)));
        }
        const wchar_t bgTransparent[] = L"0";
        RegSetValueExW(hKey, L"IconBackgroundColor", 0, REG_SZ,
            reinterpret_cast<const BYTE*>(bgTransparent),
            static_cast<DWORD>(sizeof(bgTransparent)));
        RegCloseKey(hKey);
    }
}

bool QuerySystemAppsDarkMode() noexcept {
    DWORD val = 1;
    DWORD sz = sizeof(val);
    if (RegGetValueW(HKEY_CURRENT_USER,
                     L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &val, &sz) == ERROR_SUCCESS) {
        return val == 0;
    }
    return false;
}

bool QuerySystemTaskbarDarkMode() noexcept {
    DWORD val = 1;
    DWORD sz = sizeof(val);
    if (RegGetValueW(HKEY_CURRENT_USER,
                     L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &val, &sz) == ERROR_SUCCESS) {
        return val == 0;
    }
    return QuerySystemAppsDarkMode();
}

bool ResolveEffectiveUiDarkMode(const std::wstring& uiTheme) noexcept {
    if (_wcsicmp(uiTheme.c_str(), L"dark") == 0)  return true;
    if (_wcsicmp(uiTheme.c_str(), L"light") == 0) return false;
    return QuerySystemAppsDarkMode();
}

void ApplyUxThemeProcessAppMode(bool isDark) noexcept {
    SetUxThemePreferredAppMode(isDark ? PreferredAppMode::ForceDark : PreferredAppMode::ForceLight);
}

void ApplyTitlebarDarkMode(HWND hwnd, bool isDark) noexcept {
    if (!hwnd || !IsWindow(hwnd)) return;
    BOOL useDark = isDark ? TRUE : FALSE;
    if (FAILED(DwmSetWindowAttribute(hwnd, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &useDark, sizeof(useDark)))) {
        DwmSetWindowAttribute(hwnd, 19, &useDark, sizeof(useDark));
    }
}

bool SyncUiThemeState(bool forceNotify) {
    const bool wantUiDark = ResolveEffectiveUiDarkMode(g_be.generalSettings.uiTheme);
    const bool wantTrayDark = (_wcsicmp(g_be.generalSettings.uiTheme.c_str(), L"auto") == 0)
        ? QuerySystemTaskbarDarkMode()
        : wantUiDark;

    const bool changed = forceNotify ||
                         (wantUiDark != g_be.uiDarkMode) ||
                         (wantTrayDark != g_be.trayMenuDarkMode);
    if (!changed) return false;

    g_be.uiDarkMode       = wantUiDark;
    g_be.trayMenuDarkMode = wantTrayDark;
    ApplyUxThemeProcessAppMode(wantUiDark);
    if (g_be.hwndMainWindow && IsWindow(g_be.hwndMainWindow)) {
        ApplyTitlebarDarkMode(g_be.hwndMainWindow, wantUiDark);
    }
    RebuildTrayStatusIconsIfNeeded(false);
    if (g_be.callbacks.onThemeChanged) {
        g_be.callbacks.onThemeChanged(wantUiDark);
    }
    return true;
}

bool InitializeTrayBackend(HINSTANCE hInst, bool forceStartService, const TrayUiCallbacks& callbacks, bool standaloneMode) {
    g_be.hInst = hInst;
    g_be.callbacks = callbacks;

    i18n::Initialize();
    NativeRegistryGuard::RepairInvalidSystemContrastIfNeeded();

    g_be.editingCfg = MakePresetConfig(kDefaultPreset);
    LoadConfigFromIni(GetDefaultConfigPath(), g_be.editingCfg, &g_be.userExclusions, &g_be.generalSettings);
    LoadUserExclusionEntries(GetDefaultConfigPath(), g_be.userExclusionEntries);
    g_be.userExclusions = ExtractActiveUserExclusions(g_be.userExclusionEntries);
    ++g_be.exclusionsRevision;
    LoadFontSubstitutionSettings(g_be.fontSubSettings);
    ++g_be.fontSubRevision;
    LoadMacInputSettings(g_be.macInputSettings);
    ++g_be.macInputRevision;
    LoadSystemIconSettings(g_be.systemIconSettings);
    ++g_be.systemIconRevision;
    g_be.langList = i18n::GetAvailableLanguages();
    i18n::SetLanguage(g_be.generalSettings.language);
    RegisterProductNotificationIdentity(true);
    SyncUiThemeState(true);

    RebuildTrayStatusIconsIfNeeded(true);
    const int smPx = QueryTaskbarTrayIconSizePx();
    const int bgPx = std::max(32, smPx * 2);
    g_be.appIconSmall    = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, smPx, smPx, LR_DEFAULTCOLOR));
    g_be.appIconBig      = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, bgPx, bgPx, LR_DEFAULTCOLOR));
    g_be.balloonIconInfo = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR));
    if (!g_be.balloonIconInfo) {
        g_be.balloonIconInfo = CreateTrayStatusIcon(kVisualActive, QuerySystemTaskbarDarkMode(), 48);
    }

    g_be.shared.OpenExisting(false);
    if (!standaloneMode && (forceStartService || (g_be.generalSettings.enabled && !IsServiceRunning()))) {
        LaunchBackgroundServiceIfNeeded();
    }
    if (g_be.shared.IsValid()) {
        if (!standaloneMode) {
            InterlockedExchange(&g_be.shared.Get()->trayPid, static_cast<LONG>(GetCurrentProcessId()));
            g_be.shared.SetTraceLogEnabled(g_be.generalSettings.enableTraceLog);
        }
        g_be.editingCfg = g_be.shared.Get()->config;
        g_be.generalSettings.chromiumBoostMode = g_be.shared.GetChromiumBoostMode();
        g_be.generalSettings.autoGdiScaling    = g_be.shared.IsAutoGdiScalingEnabled();
        g_be.generalSettings.nfdRenderMode     = g_be.shared.GetNfdRenderMode();
        g_be.generalSettings.nfdIndicator      = g_be.shared.GetNfdIndicatorConfig();
        g_be.lastObservedGen = g_be.shared.Get()->generation;
    }

    // Seed update cache from 15-min disk cache so UI immediately reflects known updates
    {
        UpdateCheckResult diskCached{};
        if (LoadCachedUpdateCheck(g_be.generalSettings.updateChannel, 900, diskCached)) {
            std::lock_guard<std::mutex> lock(g_be.updateMutex);
            g_be.cachedUpdate    = diskCached;
            g_be.hasCachedUpdate = true;
        }
    }

    WNDCLASSEXW wc{ sizeof(wc) };
    wc.lpfnWndProc   = TrayWndProc;
    wc.hInstance     = hInst;
    wc.lpszClassName = kTrayWindowClass;
    RegisterClassExW(&wc);

    g_wmTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    g_be.hwndTray = CreateWindowExW(0, kTrayWindowClass, L"saeot Tray Controller",
        0, 0, 0, 0, 0, nullptr, nullptr, hInst, nullptr);
    if (!g_be.hwndTray) return false;

    if (g_wmTaskbarCreated != 0) {
        ChangeWindowMessageFilterEx(g_be.hwndTray, g_wmTaskbarCreated, MSGFLT_ALLOW, nullptr);
    }
    ChangeWindowMessageFilterEx(g_be.hwndTray, WM_SYNC_UI_THEME,         MSGFLT_ALLOW, nullptr);
    ChangeWindowMessageFilterEx(g_be.hwndTray, WM_SYNC_UPDATE_CHANNEL,   MSGFLT_ALLOW, nullptr);
    ChangeWindowMessageFilterEx(g_be.hwndTray, WM_OPEN_PREVIEW_FROM_CLI, MSGFLT_ALLOW, nullptr);

    if (!standaloneMode) {
        if (AddClipboardFormatListener(g_be.hwndTray)) {
            g_be.clipboardListenerAdded = true;
        }
        RegisterHotKey(g_be.hwndTray, kHotkeyEmergency, MOD_CONTROL | MOD_ALT | MOD_SHIFT | MOD_NOREPEAT, VK_F12);
        SetTimer(g_be.hwndTray, kSyncTimerId, 1500, nullptr);
        SetTimer(g_be.hwndTray, kBgUpdateTimerId, 4000, nullptr);
        EnsureTrayIconAdded();
        UpdateTrayIconAndTitle();
        if (QueryVisualState() == kVisualActive) {
            ActivateSaeotSymbolsFont();
            BroadcastSystemFontRefresh();
            g_be.lastSymbolSyncState = 1;
        } else {
            g_be.lastSymbolSyncState = 0;
        }
    }
    RefreshDiagFailureStatus(false);
    SyncSelfTrayHook(g_be.generalSettings.applyToTray);

    return true;
}

void CheckAndDispatchPendingUpgradeReport() {
    if (LoadAndConsumePendingUpgradeReport(g_be.pendingUpgradeReport) && g_be.hwndTray) {
        PostMessageW(g_be.hwndTray, WM_SHOW_POST_UPGRADE_RPT, 0, 0);
    }
}

void SetMainWindowHwnd(HWND hwnd) noexcept {
    g_be.hwndMainWindow = hwnd;
    if (hwnd && IsWindow(hwnd)) {
        ApplyTitlebarDarkMode(hwnd, g_be.uiDarkMode);
        if (g_be.appIconSmall) {
            SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(g_be.appIconSmall));
        }
        if (g_be.appIconBig) {
            SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(g_be.appIconBig));
        }
    }
}

void ShutdownTrayBackend() {
    g_be.shuttingDownTray = true;
    if (g_be.hwndTray && IsWindow(g_be.hwndTray)) {
        DestroyWindow(g_be.hwndTray);
        g_be.hwndTray = nullptr;
    }
    ShutdownSelfTrayHook();
    if (g_be.shared.IsValid()) {
        if (g_be.shared.Get()->trayPid == static_cast<LONG>(GetCurrentProcessId())) {
            InterlockedExchange(&g_be.shared.Get()->trayPid, 0);
        }
    }
    g_be.previewEngine.Shutdown();
    if (g_be.iconActive)        { DestroyIcon(g_be.iconActive);        g_be.iconActive = nullptr; }
    if (g_be.iconInactive)      { DestroyIcon(g_be.iconInactive);      g_be.iconInactive = nullptr; }
    if (g_be.iconStopped)       { DestroyIcon(g_be.iconStopped);       g_be.iconStopped = nullptr; }
    if (g_be.iconActiveError)   { DestroyIcon(g_be.iconActiveError);   g_be.iconActiveError = nullptr; }
    if (g_be.iconInactiveError) { DestroyIcon(g_be.iconInactiveError); g_be.iconInactiveError = nullptr; }
    if (g_be.iconStoppedError)  { DestroyIcon(g_be.iconStoppedError);  g_be.iconStoppedError = nullptr; }
    if (g_be.appIconSmall)    { DestroyIcon(g_be.appIconSmall);    g_be.appIconSmall = nullptr; }
    if (g_be.appIconBig)      { DestroyIcon(g_be.appIconBig);      g_be.appIconBig = nullptr; }
    if (g_be.balloonIconInfo) { DestroyIcon(g_be.balloonIconInfo); g_be.balloonIconInfo = nullptr; }
    if (g_be.balloonIconWarn) { DestroyIcon(g_be.balloonIconWarn); g_be.balloonIconWarn = nullptr; }
}

bool IsServiceRunning() {
    if (!g_be.shared.IsValid()) g_be.shared.OpenExisting(false);
    if (!g_be.shared.IsValid()) return false;
    LONG pid = g_be.shared.Get()->servicePid;
    return pid > 0 && IsProcessAlive(static_cast<DWORD>(pid));
}

bool IsServiceElevated() {
    if (!g_be.shared.IsValid()) return IsCurrentProcessElevated();
    return g_be.shared.Get()->serviceElevated != 0;
}

bool IsToggleOpInFlight() noexcept {
    return g_be.toggleOpInFlight.load(std::memory_order_acquire) || IsSaeotToggleOpActive();
}

int GetToggleTargetState() noexcept {
    return g_be.toggleTargetState.load(std::memory_order_acquire);
}

TrayVisualState QueryVisualState() {
    if (!IsServiceRunning()) return kVisualStopped;
    if (g_be.shared.Get()->emergencyKill != 0) return kVisualStopped;
    return g_be.shared.IsRenderingActive() ? kVisualActive : kVisualInactive;
}

bool IsTrayUpgradeRecentlyLaunched() noexcept {
    const ULONGLONG t = g_be.upgradeLaunchedTick;
    if (t == 0) return false;
    const ULONGLONG now = GetTickCount64();
    return now >= t && (now - t) < kUpdateLaunchGraceMs;
}

void LaunchBackgroundServiceIfNeeded() {
    if (IsServiceRunning()) return;
    if (IsNamedMutexPresent(kMutexSvcInstanceName)) {
        for (int i = 0; i < 25; ++i) {
            Sleep(60);
            if (!g_be.shared.IsValid()) g_be.shared.OpenExisting(false);
            if (IsServiceRunning()) return;
        }
    }
    std::wstring svcPath = GetExecutableDirectory() + L"\\saeot_svc.exe";
    if (GetFileAttributesW(svcPath.c_str()) == INVALID_FILE_ATTRIBUTES) return;

    bool launched = false;
    if (StartRegisteredSaeotServiceTask(svcPath)) {
        launched = true;
    } else {
        std::wstring cmd = L"\"" + svcPath + L"\" --daemon";
        STARTUPINFOW si{ sizeof(si) };
        PROCESS_INFORMATION pi{};
        if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, DETACHED_PROCESS, nullptr, nullptr, &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            launched = true;
        } else if (GetLastError() == ERROR_ELEVATION_REQUIRED) {
            SHELLEXECUTEINFOW sei{ sizeof(sei) };
            sei.lpVerb       = L"runas";
            sei.lpFile       = svcPath.c_str();
            sei.lpParameters = L"--daemon";
            sei.nShow        = SW_HIDE;
            launched = (ShellExecuteExW(&sei) != FALSE);
        }
    }
    if (launched) {
        for (int i = 0; i < 30; ++i) {
            Sleep(60);
            if (!g_be.shared.IsValid()) g_be.shared.OpenExisting(false);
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

void ShowTrayBalloon(const std::wstring& title, const std::wstring& msg, DWORD flags) {
    if (!g_be.hwndTray || !IsWindow(g_be.hwndTray)) return;
    g_be.lastBalloonIsNfdClipboard = false;
    NOTIFYICONDATAW nid = g_be.nid;
    nid.uFlags = NIF_INFO;
    wcsncpy_s(nid.szInfoTitle, title.c_str(), _TRUNCATE);
    wcsncpy_s(nid.szInfo, msg.c_str(), _TRUNCATE);
    HICON customIcon = ((flags & NIIF_ICON_MASK) == NIIF_WARNING || (flags & NIIF_ICON_MASK) == NIIF_ERROR)
        ? g_be.balloonIconWarn
        : g_be.balloonIconInfo;
    if (customIcon) {
        nid.hBalloonIcon = customIcon;
        nid.dwInfoFlags  = NIIF_USER | NIIF_LARGE_ICON;
    } else {
        nid.dwInfoFlags  = flags;
    }
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

std::wstring BuildMainWindowTitle() {
    TrayVisualState st = QueryVisualState();
    std::wstring base;
    if (st == kVisualActive) {
        std::wstring pName = PresetToName(static_cast<SaeotPreset>(g_be.editingCfg.preset));
        base = i18n::TrFmt("app.title.active", pName.c_str());
    } else if (st == kVisualInactive) {
        base = i18n::Tr("app.title.inactive");
    } else {
        base = i18n::Tr("app.title.stopped");
    }
    const bool elevated = IsCurrentProcessElevated();
    const std::wstring privLabel = elevated ? i18n::Tr("tray.priv.admin") : i18n::Tr("tray.priv.user");
    return base + L" [" + privLabel + L"]";
}

void UpdateTrayIconAndTitle() {
    RebuildTrayStatusIconsIfNeeded(false);
    TrayVisualState st = QueryVisualState();
    g_be.lastVisualState = st;

    std::wstring tip = BuildTrayTooltip(st);
    g_be.nid.hIcon = GetIconForState(st);
    wcsncpy_s(g_be.nid.szTip, tip.c_str(), _TRUNCATE);

    if (!g_be.trayIconAdded) {
        EnsureTrayIconAdded();
    } else {
        NOTIFYICONDATAW nid = g_be.nid;
        nid.uFlags = NIF_ICON | NIF_TIP;
        if (!Shell_NotifyIconW(NIM_MODIFY, &nid)) {
            g_be.trayIconAdded = false;
            EnsureTrayIconAdded();
        }
    }
}

int PresetToComboIndex(uint32_t preset) noexcept {
    switch (preset) {
        case kPresetMacOSClassicGrayscale: return 0;
        case kPresetMacOSSequoia:          return 1;
        case kPresetMacOSLight:            return 2;
        case kPresetMacOSStrong:           return 3;
        case kPresetMacOSClassic:          return 4;
        case kPresetCustom:                return 5;
        default:                           return 5;
    }
}

SaeotPreset ComboIndexToPreset(int idx) noexcept {
    switch (idx) {
        case 0: return kPresetMacOSClassicGrayscale;
        case 1: return kPresetMacOSSequoia;
        case 2: return kPresetMacOSLight;
        case 3: return kPresetMacOSStrong;
        case 4: return kPresetMacOSClassic;
        default: return kPresetCustom;
    }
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

int ThemeKeyToComboIndex(const std::wstring& key) noexcept {
    if (_wcsicmp(key.c_str(), L"light") == 0) return 1;
    if (_wcsicmp(key.c_str(), L"dark") == 0)  return 2;
    return 0;
}

std::wstring ComboIndexToThemeKey(int idx) {
    if (idx == 1) return L"light";
    if (idx == 2) return L"dark";
    return L"auto";
}

void PersistCurrentSettings() {
    SaveConfigToIni(GetDefaultConfigPath(), g_be.editingCfg, g_be.userExclusions, &g_be.generalSettings);
}

void SyncSelfTrayHook(bool wantEnabled) {
    using FnHookInit       = BOOL(WINAPI*)(BOOL);
    using FnSetProcEnabled = void(WINAPI*)(BOOL);

    if (wantEnabled && !g_be.selfHookReady) {
        if (!g_be.hSelfHookDll) {
#if defined(_M_ARM64)
            const wchar_t* dllName = L"saeot_hookarm64.dll";
#elif defined(_WIN64)
            const wchar_t* dllName = L"saeot_hook64.dll";
#else
            const wchar_t* dllName = L"saeot_hook32.dll";
#endif
            std::wstring dllPath = GetExecutableDirectory() + L"\\" + dllName;
            g_be.hSelfHookDll = LoadLibraryW(dllPath.c_str());
        }
        if (g_be.hSelfHookDll) {
            auto pInit = reinterpret_cast<FnHookInit>(GetProcAddress(g_be.hSelfHookDll, "SaeotHookInit"));
            if (pInit && pInit(FALSE)) {
                g_be.selfHookReady = true;
            }
        }
    }

    if (g_be.selfHookReady && g_be.hSelfHookDll) {
        auto pSetEnabled = reinterpret_cast<FnSetProcEnabled>(GetProcAddress(g_be.hSelfHookDll, "SaeotSetProcessEnabled"));
        if (pSetEnabled) {
            pSetEnabled(wantEnabled ? TRUE : FALSE);
        }
    }
}

void ShutdownSelfTrayHook() {
    if (g_be.hSelfHookDll) {
        if (g_be.selfHookReady) {
            using FnHookShutdown = void(WINAPI*)();
            auto pShut = reinterpret_cast<FnHookShutdown>(GetProcAddress(g_be.hSelfHookDll, "SaeotHookShutdown"));
            if (pShut) pShut();
            g_be.selfHookReady = false;
        }
        FreeLibrary(g_be.hSelfHookDll);
        g_be.hSelfHookDll = nullptr;
    }
}

void RefreshEbdtMirrorStatus(bool ensureCached, bool forceRebuild) {
    const uint32_t hanjaTier = ComputeHanjaBoostTier(g_be.editingCfg, g_be.generalSettings.chromiumBoostMode);
    g_be.ebdtSummary = forceRebuild
        ? RebuildSystemEbdtCache(hanjaTier)
        : InspectSystemEbdtMirrorStatus(ensureCached, hanjaTier);
    g_be.ebdtSummaryLoaded = true;
    if (g_be.shared.IsValid() && !g_be.shared.IsReadOnly()) {
        InterlockedExchange(&g_be.shared.Get()->ebdtTotalFonts, static_cast<LONG>(g_be.ebdtSummary.totalFonts));
        InterlockedExchange(&g_be.shared.Get()->ebdtCachedMirrors, static_cast<LONG>(g_be.ebdtSummary.validCount));
        if (forceRebuild) {
            g_be.shared.NotifyDisplayChanged();
        }
    }
}

static std::wstring BuildDiagRecordWatermark(const DiagFailureRecord& r) {
    return r.ts + L"|" + r.category + L"|" + r.event + L"|" + r.proc + L"|" + std::to_wstring(r.pid);
}

bool RefreshDiagFailureStatus(bool notifyBalloonIfNew) {
    LONG curEpoch = g_be.shared.IsValid() ? g_be.shared.Get()->diagAlertEpoch : 0;
    uint64_t curSig = GetDiagLogsChangeSignature();
    if (g_be.diagStatusLoaded && curEpoch == g_be.lastObservedDiagEpoch && curSig == g_be.lastObservedDiagLogSig) {
        return false;
    }

    const size_t       prevCount     = g_be.diagFailureCount;
    const LONG         prevEpoch     = g_be.lastObservedDiagEpoch;
    const bool         wasLoaded     = g_be.diagStatusLoaded;
    const std::wstring prevWatermark = g_be.lastDiagTopWatermark;

    g_be.lastObservedDiagEpoch  = curEpoch;
    g_be.lastObservedDiagLogSig = curSig;
    g_be.diagStatusLoaded       = true;

    std::vector<DiagFailureRecord> recs;
    ReadRecentDiagFailures(100, recs);
    g_be.recentDiagFailures = recs;
    g_be.diagFailureCount   = recs.size();
    if (!recs.empty()) {
        g_be.lastDiagProc         = recs[0].proc;
        g_be.lastDiagEvent        = recs[0].event;
        g_be.lastDiagTopWatermark = BuildDiagRecordWatermark(recs[0]);
    } else {
        g_be.lastDiagProc.clear();
        g_be.lastDiagEvent.clear();
        g_be.lastDiagTopWatermark.clear();
    }

    if (!wasLoaded) {
        // Initial load: seed dedup set with existing log entries so historical errors never re-toast,
        // and show the red '!' tray overlay if unacknowledged failures already exist in shared memory.
        g_be.notifiedDiagKeys.clear();
        for (const auto& r : recs) {
            g_be.notifiedDiagKeys.insert(BuildDiagNotificationDedupKey(r.category, r.event, r.proc));
        }
        const bool unacked = !recs.empty() && g_be.shared.IsValid() && g_be.shared.HasUnacknowledgedDiagFailure();
        if (unacked != g_be.hasUnreadDiagAlert) {
            g_be.hasUnreadDiagAlert = unacked;
            UpdateTrayIconAndTitle();
        }
        return true;
    }

    if (recs.empty()) {
        if (g_be.hasUnreadDiagAlert) {
            g_be.hasUnreadDiagAlert = false;
            UpdateTrayIconAndTitle();
        }
        return true;
    }

    // Collect newly arrived records (newest first) up to the previous top watermark
    std::vector<const DiagFailureRecord*> newlyArrived;
    const bool topChanged = (g_be.lastDiagTopWatermark != prevWatermark);
    if (topChanged) {
        for (const auto& r : recs) {
            if (!prevWatermark.empty() && BuildDiagRecordWatermark(r) == prevWatermark) {
                break;
            }
            newlyArrived.push_back(&r);
        }
    } else if (curEpoch > prevEpoch || g_be.diagFailureCount > prevCount) {
        newlyArrived.push_back(&recs[0]);
    }

    if (!newlyArrived.empty()) {
        // Always illuminate the crisp red '!' overlay badge on the tray icon (even if OS toasts are disabled!)
        const bool badgeChanged = !g_be.hasUnreadDiagAlert;
        g_be.hasUnreadDiagAlert = true;
        if (badgeChanged || g_be.diagFailureCount != prevCount) {
            UpdateTrayIconAndTitle();
        }

        // Deduplicate OS system notifications strictly once per (error type, process kind)
        const DiagFailureRecord* firstUnnotified = nullptr;
        for (const DiagFailureRecord* rec : newlyArrived) {
            const std::wstring dedupKey = BuildDiagNotificationDedupKey(rec->category, rec->event, rec->proc);
            if (g_be.notifiedDiagKeys.find(dedupKey) == g_be.notifiedDiagKeys.end()) {
                g_be.notifiedDiagKeys.insert(dedupKey);
                if (!firstUnnotified) {
                    firstUnnotified = rec;
                }
            }
        }

        if (notifyBalloonIfNew && g_be.generalSettings.enableErrorNotifications && firstUnnotified != nullptr) {
            ShowTrayBalloon(
                i18n::Tr("balloon.diag.title"),
                i18n::TrFmt("balloon.diag.msg", firstUnnotified->proc.c_str(), firstUnnotified->event.c_str(), g_be.diagFailureCount),
                NIIF_WARNING);
        }
    }
    return true;
}

void AcknowledgeDiagAlert() {
    if (g_be.shared.IsValid() && !g_be.shared.IsReadOnly()) {
        g_be.shared.AcknowledgeDiagAlert();
    }
    if (g_be.hasUnreadDiagAlert) {
        g_be.hasUnreadDiagAlert = false;
        UpdateTrayIconAndTitle();
    }
}

std::wstring ResolveActiveErrorLogPath() {
    std::wstring primary = GetSaeotErrorLogPath();
    if (GetFileAttributesW(primary.c_str()) != INVALID_FILE_ATTRIBUTES) return primary;
    std::wstring fb = GetSaeotUserFallbackErrorLogPath();
    if (!fb.empty() && GetFileAttributesW(fb.c_str()) != INVALID_FILE_ATTRIBUTES) return fb;
    return primary;
}

void OpenErrorLogFileInExplorer() {
    std::wstring path = ResolveActiveErrorLogPath();
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
        std::wstring params = L"/select,\"" + path + L"\"";
        ShellExecuteW(nullptr, L"open", L"explorer.exe", params.c_str(), nullptr, SW_SHOWNORMAL);
    } else {
        OpenDiagLogsDirectoryInExplorer();
    }
}

void OpenDiagLogsDirectoryInExplorer() {
    std::wstring dir = GetSaeotDiagLogDir();
    CreateDirectoryW(dir.c_str(), nullptr);
    ShellExecuteW(nullptr, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void OpenEbdtCacheDirectoryInExplorer() {
    std::wstring cacheDir = GetSaeotDataDir() + L"\\ebdt_cache";
    CreateDirectoryW(cacheDir.c_str(), nullptr);
    ShellExecuteW(nullptr, L"open", cacheDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

bool CopyWideTextToClipboard(HWND owner, const std::wstring& text) {
    if (text.empty()) return false;
    if (!OpenClipboard(owner)) return false;
    EmptyClipboard();
    const size_t bytes = (text.size() + 1u) * sizeof(wchar_t);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (hMem) {
        void* p = GlobalLock(hMem);
        if (p) {
            std::memcpy(p, text.c_str(), bytes);
            GlobalUnlock(hMem);
            SetClipboardData(CF_UNICODETEXT, hMem);
        } else {
            GlobalFree(hMem);
        }
    }
    CloseClipboard();
    return hMem != nullptr;
}

void TriggerAsyncUpdateCheck(bool notifyBalloon, bool forceCheck) {
    const SaeotUpdateChannel ch = g_be.generalSettings.updateChannel;
    uint32_t seq = 0;
    {
        std::lock_guard<std::mutex> lock(g_be.updateMutex);
        const ULONGLONG now = GetTickCount64();
        if (g_be.updateCheckInFlight) {
            if (forceCheck) {
                g_be.pendingForceUpdateCheck   = true;
                g_be.pendingForceUpdateBalloon = g_be.pendingForceUpdateBalloon || notifyBalloon;
                g_be.hasCachedUpdate           = false;
                ++g_be.updateCheckSeq;
            }
            return;
        }
        if (!forceCheck) {
            if (g_be.hasCachedUpdate && g_be.cachedUpdate.ok &&
                g_be.cachedUpdate.channel == ch &&
                g_be.lastUpdateCheckTick != 0 &&
                now >= g_be.lastUpdateCheckTick &&
                (now - g_be.lastUpdateCheckTick) < 15000ULL) {
                return;
            }
        }
        g_be.updateCheckInFlight       = true;
        g_be.pendingForceUpdateCheck   = false;
        g_be.pendingForceUpdateBalloon = false;
        seq = ++g_be.updateCheckSeq;
        if (forceCheck) g_be.hasCachedUpdate = false;
    }

    HWND targetHwnd = g_be.hwndTray;
    if (!targetHwnd || !IsWindow(targetHwnd)) {
        std::lock_guard<std::mutex> lock(g_be.updateMutex);
        g_be.updateCheckInFlight = false;
        return;
    }

    std::thread([targetHwnd, ch, seq, notifyBalloon]() {
        auto* payload = new BgUpdatePayload();
        payload->seq           = seq;
        payload->notifyBalloon = notifyBalloon;
        payload->result        = CheckForLatestRelease(ch);
        if (IsWindow(targetHwnd)) {
            PostMessageW(targetHwnd, WM_UPD_BG_RESULT, 0, reinterpret_cast<LPARAM>(payload));
        } else {
            delete payload;
        }
    }).detach();
}

bool ActionToggleActive() {
    if (g_be.shuttingDownTray || g_be.uiActionBusy) return false;
    // Reject consecutive ON/OFF toggle requests strictly until the current transition completes!
    if (g_be.toggleOpInFlight.exchange(true, std::memory_order_acq_rel)) {
        return false;
    }
    if (IsSaeotToggleOpActive()) {
        g_be.toggleOpInFlight.store(false, std::memory_order_release);
        return false;
    }

    const bool wantEnable = (QueryVisualState() != kVisualActive);
    g_be.toggleTargetState.store(wantEnable ? 1 : -1, std::memory_order_release);
    if (g_be.callbacks.onStateChanged) g_be.callbacks.onStateChanged();

    const SaeotConfig cfgCopy = g_be.editingCfg;
    const SaeotGeneralSettings genCopy = g_be.generalSettings;
    const std::vector<std::wstring> exclCopy = g_be.userExclusions;
    HWND notifyHwnd = g_be.hwndTray;

    std::thread([wantEnable, cfgCopy, genCopy, exclCopy, notifyHwnd]() {
        ScopedNamedMutex toggleLock;
        if (!toggleLock.TryAcquire(kMutexToggleOpName)) {
            g_be.toggleTargetState.store(0, std::memory_order_release);
            g_be.toggleOpInFlight.store(false, std::memory_order_release);
            if (notifyHwnd && IsWindow(notifyHwnd)) {
                PostMessageW(notifyHwnd, WM_TOGGLE_OP_DONE, 0, 0);
            }
            return;
        }
        ScopedNamedMutex ctrlLock(kMutexControlName, 10000);
        SharedControlHandle localShared;

        bool svcRunning  = false;
        bool svcElevated = IsCurrentProcessElevated();
        if (!wantEnable) {
            SaveEnabledStateToIni(false);
            localShared.OpenExisting(false);
            if (localShared.IsValid() && !localShared.IsReadOnly()) {
                localShared.SetEnabled(false);
            }
            NativeRegistryGuard::RestoreNativeWindowsSettings();
            BroadcastSystemFontRefresh();
            // Confirm shared active flag is settled to 0 before completing transition
            for (int i = 0; i < 20; ++i) {
                if (!localShared.IsValid() || !localShared.IsRenderingActive()) break;
                Sleep(25);
            }
        } else {
            SaeotGeneralSettings genEnabled = genCopy;
            genEnabled.enabled = true;
            SaveConfigToIni(GetDefaultConfigPath(), cfgCopy, exclCopy, &genEnabled);
            LaunchBackgroundServiceIfNeeded();
            localShared.CreateOrOpen(false);
            if (localShared.IsValid() && !localShared.IsReadOnly()) {
                localShared.UpdateConfig(cfgCopy);
                localShared.SetTraceLogEnabled(genEnabled.enableTraceLog);
                localShared.SetChromiumBoostMode(genEnabled.chromiumBoostMode);
                localShared.SetAutoGdiScalingEnabled(genEnabled.autoGdiScaling);
                localShared.SetNfdRenderMode(genEnabled.nfdRenderMode);
                localShared.SetNfdIndicatorConfig(genEnabled.nfdIndicator);
                localShared.SetEnabled(true);
            }
            if (cfgCopy.forceDisableClearType) {
                NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(cfgCopy, genEnabled.chromiumBoostMode);
            } else {
                ActivateSaeotSymbolsFont();
            }
            BroadcastSystemFontRefresh();
            // Wait until service is confirmed alive and rendering active (up to 2.5s)
            for (int i = 0; i < 40; ++i) {
                if (!localShared.IsValid()) localShared.OpenExisting(false);
                if (localShared.IsValid() && localShared.IsRenderingActive() &&
                    localShared.Get()->servicePid > 0 &&
                    IsProcessAlive(static_cast<DWORD>(localShared.Get()->servicePid))) {
                    svcRunning  = true;
                    svcElevated = (localShared.Get()->serviceElevated != 0);
                    break;
                }
                Sleep(50);
            }
        }

        auto* payload = new BgToggleDonePayload{};
        payload->wantEnable  = wantEnable;
        payload->svcRunning  = svcRunning;
        payload->svcElevated = svcElevated;
        if (notifyHwnd && IsWindow(notifyHwnd)) {
            if (!PostMessageW(notifyHwnd, WM_TOGGLE_OP_DONE, 0, reinterpret_cast<LPARAM>(payload))) {
                delete payload;
                g_be.toggleTargetState.store(0, std::memory_order_release);
                g_be.toggleOpInFlight.store(false, std::memory_order_release);
            }
        } else {
            delete payload;
            g_be.toggleTargetState.store(0, std::memory_order_release);
            g_be.toggleOpInFlight.store(false, std::memory_order_release);
        }
    }).detach();
    return true;
}

bool ActionApplySettings() {
    ScopedBackendActionGuard guard(102, 450, true);
    if (!guard.IsEntered()) return false;

    g_be.generalSettings.enabled = true;
    if (g_be.editingCfg.ignoreEmbeddedBitmaps) {
        RefreshEbdtMirrorStatus(true, false);
    }
    PersistCurrentSettings();
    LaunchBackgroundServiceIfNeeded();
    if (!g_be.shared.IsValid()) g_be.shared.CreateOrOpen(false);
    if (g_be.shared.IsValid()) {
        g_be.shared.UpdateConfig(g_be.editingCfg);
        g_be.shared.SetTraceLogEnabled(g_be.generalSettings.enableTraceLog);
        g_be.shared.SetChromiumBoostMode(g_be.generalSettings.chromiumBoostMode);
        g_be.shared.SetAutoGdiScalingEnabled(g_be.generalSettings.autoGdiScaling);
        g_be.shared.SetNfdRenderMode(g_be.generalSettings.nfdRenderMode);
        g_be.shared.SetNfdIndicatorConfig(g_be.generalSettings.nfdIndicator);
        g_be.shared.SetEnabled(true);
    }
    if (g_be.editingCfg.forceDisableClearType) {
        NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(g_be.editingCfg, g_be.generalSettings.chromiumBoostMode);
    } else {
        ActivateSaeotSymbolsFont();
    }
    g_be.lastSymbolSyncState = 1;
    BroadcastSystemFontRefresh();
    UpdateTrayIconAndTitle();
    ShowTrayBalloon(i18n::Tr("balloon.saved.title"), i18n::Tr("balloon.saved.msg"), NIIF_INFO);
    if (g_be.callbacks.onStateChanged) g_be.callbacks.onStateChanged();
    return true;
}

bool ActionResetDefaults() {
    ScopedBackendActionGuard guard(103, 450, true);
    if (!guard.IsEntered()) return false;

    g_be.editingCfg = ResetConfigToDefaults(true);
    g_be.generalSettings.chromiumBoostMode = kChromiumBoostOff;
    g_be.generalSettings.autoGdiScaling    = true;
    g_be.generalSettings.nfdRenderMode     = kNfdRenderNfcDotted;
    g_be.generalSettings.clipboardNfdMode  = kClipboardNfdNotify;
    g_be.generalSettings.nfdIndicator      = SaeotNfdIndicatorConfig{};
    if (g_be.shared.IsValid()) {
        g_be.shared.UpdateConfig(g_be.editingCfg);
        g_be.shared.SetChromiumBoostMode(g_be.generalSettings.chromiumBoostMode);
        g_be.shared.SetAutoGdiScalingEnabled(true);
        g_be.shared.SetNfdRenderMode(kNfdRenderNfcDotted);
        g_be.shared.SetNfdIndicatorConfig(SaeotNfdIndicatorConfig{});
    }
    if (QueryVisualState() == kVisualActive && g_be.editingCfg.forceDisableClearType) {
        NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(g_be.editingCfg, g_be.generalSettings.chromiumBoostMode);
    }
    BroadcastSystemFontRefresh();
    UpdateTrayIconAndTitle();
    ShowTrayBalloon(i18n::Tr("balloon.reset.title"), i18n::Tr("balloon.reset.msg"), NIIF_INFO);
    if (g_be.callbacks.onStateChanged) g_be.callbacks.onStateChanged();
    return true;
}

bool ActionEmergencyRevert() {
    ScopedBackendActionGuard guard(104, 450, true);
    if (!guard.IsEntered()) return false;
    TriggerInstantRevertInternal(RevertNotifyMode::kEmergency);
    return true;
}

void ActionStopAllAndExit() {
    if (g_be.shuttingDownTray || g_be.uiActionBusy || g_be.upgradeOpInFlight.load() || g_be.toggleOpInFlight.load()) return;
    g_be.shuttingDownTray = true;
    {
        ScopedNamedMutex ctrlLock(kMutexControlName, 5000);
        TriggerInstantRevertInternal(RevertNotifyMode::kStopAll);
        StopBackgroundServiceCleanly();
    }
    if (g_be.hwndTray && IsWindow(g_be.hwndTray)) {
        DestroyWindow(g_be.hwndTray);
    } else if (g_be.callbacks.onRequestAppExit) {
        g_be.callbacks.onRequestAppExit();
    }
}

bool ActionRefreshEbdtMirrors(bool forceRebuild, bool showBalloon) {
    ScopedBackendActionGuard guard(105, 600, true);
    if (!guard.IsEntered()) return false;
    RefreshEbdtMirrorStatus(true, forceRebuild);
    BroadcastSystemFontRefresh();
    if (showBalloon) {
        ShowTrayBalloon(
            i18n::Tr("balloon.ebdt_refreshed.title"),
            i18n::TrFmt("balloon.ebdt_refreshed.msg", g_be.ebdtSummary.validCount, g_be.ebdtSummary.totalFonts),
            NIIF_INFO);
    }
    if (g_be.callbacks.onStateChanged) g_be.callbacks.onStateChanged();
    return true;
}

bool ActionClearDiagLogs() {
    ScopedBackendActionGuard guard(106, 350, true);
    if (!guard.IsEntered()) return false;

    ClearDiagLogs();
    if (g_be.shared.IsValid() && !g_be.shared.IsReadOnly()) {
        auto* s = g_be.shared.Get();
        InterlockedExchange64(&s->totalDiagFailures, 0);
        InterlockedExchange(&s->diagAlertEpoch, 0);
        InterlockedExchange(&s->diagAckEpoch, 0);
        s->lastDiagProcess[0] = L'\0';
        s->lastDiagEvent[0]   = L'\0';
        s->lastDiagSummary[0] = L'\0';
    }
    g_be.notifiedDiagKeys.clear();
    g_be.lastDiagTopWatermark.clear();
    g_be.hasUnreadDiagAlert = false;
    g_be.diagStatusLoaded = false;
    RefreshDiagFailureStatus(false);
    UpdateTrayIconAndTitle();
    if (g_be.callbacks.onStateChanged) g_be.callbacks.onStateChanged();
    return true;
}

void ReloadFontSubstitutionFromDisk(bool notifyUi) {
    FontSubstitutionSettings diskSub{};
    if (LoadFontSubstitutionSettings(diskSub) && !(diskSub == g_be.fontSubSettings)) {
        g_be.fontSubSettings = std::move(diskSub);
        ++g_be.fontSubRevision;
        if (notifyUi && g_be.callbacks.onStateChanged) {
            g_be.callbacks.onStateChanged();
        }
    }
}

void ReloadUserExclusionsFromDisk(bool notifyUi) {
    std::vector<UserExclusionEntry> diskEntries;
    LoadUserExclusionEntries(GetDefaultConfigPath(), diskEntries);
    if (!(diskEntries == g_be.userExclusionEntries)) {
        g_be.userExclusionEntries = std::move(diskEntries);
        g_be.userExclusions = ExtractActiveUserExclusions(g_be.userExclusionEntries);
        ++g_be.exclusionsRevision;
        if (notifyUi && g_be.callbacks.onStateChanged) {
            g_be.callbacks.onStateChanged();
        }
    }
}

bool ActionSaveUserExclusions(const std::vector<UserExclusionEntry>& entries) {
    ScopedBackendActionGuard guard(111, 0, true);
    if (!guard.IsEntered()) return false;

    if (!SaveUserExclusionEntries(GetDefaultConfigPath(), entries)) {
        return false;
    }
    g_be.userExclusionEntries = entries;
    g_be.userExclusions = ExtractActiveUserExclusions(entries);
    ++g_be.exclusionsRevision;

    if (!g_be.shared.IsValid()) {
        g_be.shared.OpenExisting(false);
    }
    if (g_be.shared.IsValid() && !g_be.shared.IsReadOnly()) {
        InterlockedIncrement(&g_be.shared.Get()->generation);
    }
    SignalConfigSyncEvent();
    BroadcastSystemFontRefresh();

    if (g_be.callbacks.onStateChanged) g_be.callbacks.onStateChanged();
    return true;
}

bool ActionSaveFontSubstitution(
    const FontSubstitutionSettings& settings,
    LegacySystemFontSyncResult* outSyncResult)
{
    ScopedBackendActionGuard guard(108, 300, true);
    if (!guard.IsEntered()) return false;

    if (!SaveFontSubstitutionSettings(settings)) {
        return false;
    }
    g_be.fontSubSettings = settings;
    ++g_be.fontSubRevision;

    if (!g_be.shared.IsValid()) {
        g_be.shared.OpenExisting(false);
    }
    const bool isSaeotActive =
        (g_be.shared.IsValid() && g_be.shared.IsRenderingActive()) ||
        g_be.generalSettings.enabled;

    // 1. Sync HKCU\WindowMetrics directly (and HKLM\FontSubstitutes if elevated).
    LegacySystemFontSyncResult syncRes =
        NativeRegistryGuard::ApplyLegacySystemFontSubstitution(settings, isSaeotActive);

    std::vector<std::wstring> pendingHklmKeys;
    const bool needElevatedHklmSync =
        syncRes.needsAdminForSubstitutes &&
        NativeRegistryGuard::CheckLegacyFontSubstitutesPendingAdmin(settings, isSaeotActive, &pendingHklmKeys);

    // 2. Increment shared generation & immediately wake elevated saeot_svc.exe (<5ms) to sync HKLM\FontSubstitutes!
    if (g_be.shared.IsValid() && !g_be.shared.IsReadOnly()) {
        InterlockedIncrement(&g_be.shared.Get()->generation);
    }
    SignalConfigSyncEvent();
    InvalidateRuntimeFontSubstitutionCache();

    // 3. If elevated saeot_svc is running, wait briefly (up to 1.5s) for it to apply HKLM\FontSubstitutes
    //    so we report exact ground-truth rebootRequired & changedAreas synchronously to the user!
    if (needElevatedHklmSync && g_be.shared.IsValid() && g_be.shared.Get()->serviceElevated != 0) {
        for (int attempt = 0; attempt < 35; ++attempt) {
            Sleep(40);
            if (!NativeRegistryGuard::CheckLegacyFontSubstitutesPendingAdmin(settings, isSaeotActive, nullptr)) {
                syncRes.fontSubstitutesChanged   = true;
                syncRes.needsAdminForSubstitutes = false;
                syncRes.rebootRequired           = true;
                std::wstring keyList;
                for (const auto& k : pendingHklmKeys) {
                    if (!keyList.empty()) keyList += L", ";
                    keyList += k;
                }
                if (!keyList.empty()) {
                    syncRes.changedAreas.push_back(L"FontSubstitutes (" + keyList + L")");
                }
                break;
            }
        }
    }

    BroadcastSystemFontRefresh();

    std::wstring joinedAreas;
    for (const auto& a : syncRes.changedAreas) {
        if (!joinedAreas.empty()) joinedAreas += L" · ";
        joinedAreas += a;
    }

    if (syncRes.rebootRequired) {
        MarkLegacyRebootPendingForCurrentBoot(joinedAreas, syncRes.restoredToNative);
        const std::wstring areaText = joinedAreas.empty() ? L"WindowMetrics / FontSubstitutes" : joinedAreas;
        ShowTrayBalloon(
            i18n::Tr("balloon.fontsub_reboot.title"),
            i18n::TrFmt(syncRes.restoredToNative ? "balloon.fontsub_reboot.msg_restore" : "balloon.fontsub_reboot.msg",
                        areaText.c_str()),
            NIIF_WARNING);
    } else if (settings.enabled) {
        const std::wstring rulesStr = settings.rulesEnabled
            ? i18n::Tr("gui.toggle.on")
            : i18n::Tr("gui.toggle.off");
        const std::wstring winUiStr = settings.winUi.enabled
            ? i18n::Tr("gui.toggle.on")
            : i18n::Tr("gui.toggle.off");
        const std::wstring commonStr = settings.commonStyleEnabled
            ? i18n::Tr("gui.toggle.on")
            : i18n::Tr("gui.toggle.off");
        ShowTrayBalloon(
            i18n::Tr("balloon.fontsub_saved.title"),
            i18n::TrFmt("balloon.fontsub_saved.msg_on_v3",
                        rulesStr.c_str(), settings.rules.size(), winUiStr.c_str(), commonStr.c_str()),
            NIIF_INFO);
    } else {
        ShowTrayBalloon(
            i18n::Tr("balloon.fontsub_saved.title"),
            i18n::Tr("balloon.fontsub_saved.msg_off"),
            NIIF_INFO);
    }
    if (outSyncResult) {
        *outSyncResult = syncRes;
    }
    if (g_be.callbacks.onStateChanged) g_be.callbacks.onStateChanged();
    return true;
}

void ReloadMacInputFromDisk(bool notifyUi) {
    MacInputSettings disk{};
    LoadMacInputSettings(disk);
    if (!(disk == g_be.macInputSettings)) {
        g_be.macInputSettings = std::move(disk);
        ++g_be.macInputRevision;
        if (notifyUi && g_be.callbacks.onStateChanged) {
            g_be.callbacks.onStateChanged();
        }
    }
}

bool ActionSaveMacInput(const MacInputSettings& settings, bool showBalloon) {
    ScopedBackendActionGuard guard(109, 250, true);
    if (!guard.IsEntered()) return false;

    if (!SaveMacInputSettings(settings)) {
        return false;
    }
    g_be.macInputSettings = settings;
    ++g_be.macInputRevision;

    if (settings.IsAnyFeatureEnabled() && g_be.generalSettings.enabled && !IsServiceRunning()) {
        LaunchBackgroundServiceIfNeeded();
    }
    if (!g_be.shared.IsValid()) {
        g_be.shared.OpenExisting(false);
    }
    if (g_be.shared.IsValid() && !g_be.shared.IsReadOnly()) {
        InterlockedIncrement(&g_be.shared.Get()->generation);
    }
    SignalConfigSyncEvent();

    if (showBalloon) {
        const std::wstring charsSt = settings.specialCharsEnabled ? i18n::Tr("gui.toggle.on") : i18n::Tr("gui.toggle.off");
        const std::wstring subSt   = settings.subwordNavEnabled   ? i18n::Tr("gui.toggle.on") : i18n::Tr("gui.toggle.off");
        ShowTrayBalloon(
            i18n::Tr("balloon.macinput_saved.title"),
            i18n::TrFmt("balloon.macinput_saved.msg", charsSt.c_str(), subSt.c_str()),
            NIIF_INFO);
    }
    if (g_be.callbacks.onStateChanged) g_be.callbacks.onStateChanged();
    return true;
}

bool ActionSaveMacInputExclusions(
    const std::vector<MacExcludedAppEntry>& charsEntries,
    const std::vector<MacExcludedAppEntry>& subwordEntries)
{
    ScopedBackendActionGuard guard(112, 0, true);
    if (!guard.IsEntered()) return false;

    MacInputSettings next = g_be.macInputSettings;
    next.specialCharsExclusionEntries = charsEntries;
    next.subwordExclusionEntries      = subwordEntries;
    next.SyncActiveExcludedAppLists();

    if (!SaveMacInputSettings(next)) {
        return false;
    }
    g_be.macInputSettings = next;
    // Keep g_be.macInputRevision unchanged so unsaved edits on the main
    // "macOS Keyboard Input" tab are not overwritten when toggling exclusions.

    if (!g_be.shared.IsValid()) {
        g_be.shared.OpenExisting(false);
    }
    if (g_be.shared.IsValid() && !g_be.shared.IsReadOnly()) {
        InterlockedIncrement(&g_be.shared.Get()->generation);
    }
    SignalConfigSyncEvent();
    if (g_be.callbacks.onStateChanged) g_be.callbacks.onStateChanged();
    return true;
}

bool ActionToggleMacInputSpecialChars() {
    ReloadMacInputFromDisk(false);
    MacInputSettings next = g_be.macInputSettings;
    next.specialCharsEnabled = !next.specialCharsEnabled;
    return ActionSaveMacInput(next, true);
}

bool ActionToggleMacInputSubword() {
    ReloadMacInputFromDisk(false);
    MacInputSettings next = g_be.macInputSettings;
    next.subwordNavEnabled = !next.subwordNavEnabled;
    return ActionSaveMacInput(next, true);
}

void ReloadSystemIconsFromDisk(bool notifyUi) {
    SystemIconSettings disk{};
    LoadSystemIconSettings(disk);
    if (!(disk == g_be.systemIconSettings)) {
        g_be.systemIconSettings = std::move(disk);
        ++g_be.systemIconRevision;
        if (notifyUi && g_be.callbacks.onStateChanged) {
            g_be.callbacks.onStateChanged();
        }
    }
}

ShellIconApplyResult ActionSaveSystemIcons(const SystemIconSettings& settings, bool restartExplorer, bool showBalloon) {
    ShellIconApplyResult res{};
    ScopedBackendActionGuard guard(110, 350, true);
    if (!guard.IsEntered()) return res;

    if (!SaveSystemIconSettings(settings)) {
        res.icoWriteFailed = true;
        res.errorDetail = L"Failed to save system_settings.ini";
        return res;
    }
    g_be.systemIconSettings = settings;
    ++g_be.systemIconRevision;

    res = ApplySystemIconSettings(settings);
    if (!res.needsAdmin && !res.icoWriteFailed && restartExplorer) {
        bool purged = false;
        res.explorerRestarted = RefreshShellIconCache(/*restartExplorer=*/true, &purged);
        res.iconCachePurged   = purged;
    }
    if (showBalloon && !res.needsAdmin && !res.icoWriteFailed) {
        ShowTrayBalloon(
            i18n::Tr("balloon.sysicons_saved.title"),
            i18n::Tr(res.explorerRestarted ? "balloon.sysicons_saved.msg_restarted" : "balloon.sysicons_saved.msg"),
            NIIF_INFO);
    }
    if (g_be.callbacks.onStateChanged) g_be.callbacks.onStateChanged();
    return res;
}

ShellIconApplyResult ActionResetSystemIcons(bool restartExplorer, bool showBalloon) {
    SystemIconSettings defaults{};
    return ActionSaveSystemIcons(defaults, restartExplorer, showBalloon);
}

void ActionChangeLanguage(const std::wstring& langCode) {
    g_be.generalSettings.language = langCode;
    i18n::SetLanguage(langCode);
    RegisterProductNotificationIdentity(false);
    SaveLanguageToIni(langCode);
    UpdateTrayIconAndTitle();
    if (g_be.callbacks.onLanguageChanged) g_be.callbacks.onLanguageChanged();
    if (g_be.callbacks.onStateChanged)    g_be.callbacks.onStateChanged();
}

void ActionChangeUiTheme(const std::wstring& themeKey) {
    g_be.generalSettings.uiTheme = themeKey;
    SaveUiThemeToIni(themeKey);
    SyncUiThemeState(true);
}

void ActionChangeChromiumBoost(SaeotChromiumBoostMode mode) {
    ScopedBackendActionGuard guard(107, 200, true);
    if (!guard.IsEntered()) return;

    g_be.generalSettings.chromiumBoostMode = mode;
    SaveChromiumBoostModeToIni(mode);
    if (g_be.shared.IsValid() && !g_be.shared.IsReadOnly()) {
        g_be.shared.SetChromiumBoostMode(mode);
    }
    RefreshEbdtMirrorStatus(true, false);
    if (QueryVisualState() == kVisualActive && g_be.editingCfg.forceDisableClearType) {
        NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(g_be.editingCfg, mode);
        BroadcastSystemFontRefresh();
    }
    if (g_be.callbacks.onStateChanged) g_be.callbacks.onStateChanged();
}

void ActionChangeAutoGdiScaling(bool enabled) {
    g_be.generalSettings.autoGdiScaling = enabled;
    SaveAutoGdiScalingToIni(enabled);
    if (g_be.shared.IsValid() && !g_be.shared.IsReadOnly()) {
        g_be.shared.SetAutoGdiScalingEnabled(enabled);
    }
    if (g_be.callbacks.onStateChanged) g_be.callbacks.onStateChanged();
}

void ActionChangeNfdRenderMode(SaeotNfdRenderMode mode) {
    g_be.generalSettings.nfdRenderMode = mode;
    SaveNfdRenderModeToIni(mode);
    if (g_be.shared.IsValid() && !g_be.shared.IsReadOnly()) {
        g_be.shared.SetNfdRenderMode(mode);
    }
    BroadcastSystemFontRefresh();
    if (g_be.callbacks.onStateChanged) g_be.callbacks.onStateChanged();
}

void ActionChangeNfdIndicatorConfig(const SaeotNfdIndicatorConfig& cfg, bool broadcastRefresh) {
    const SaeotNfdIndicatorConfig clamped = ClampNfdIndicatorConfig(cfg);
    g_be.generalSettings.nfdIndicator = clamped;
    SaveNfdIndicatorConfigToIni(clamped);
    if (g_be.shared.IsValid() && !g_be.shared.IsReadOnly()) {
        g_be.shared.SetNfdIndicatorConfig(clamped);
    }
    if (broadcastRefresh) {
        BroadcastSystemFontRefresh();
    }
    if (g_be.callbacks.onStateChanged) g_be.callbacks.onStateChanged();
}

void ActionChangeClipboardNfdMode(SaeotClipboardNfdMode mode) {
    g_be.generalSettings.clipboardNfdMode = mode;
    SaveClipboardNfdModeToIni(mode);
    if (mode == kClipboardNfdOff) {
        ClearClipboardNfdPendingState();
    } else if (g_be.hwndTray && IsWindow(g_be.hwndTray)) {
        g_be.lastNotifiedClipboardNfdHash = 0;
        HandleClipboardUpdateForNfd(g_be.hwndTray, /*fromUserModeChange=*/true);
    }
    if (g_be.callbacks.onStateChanged) g_be.callbacks.onStateChanged();
}

bool ActionNormalizeClipboardNfdNow(bool showFeedbackBalloon) {
    HWND owner = g_be.hwndTray;
    std::wstring clipText;
    bool isFileDrop = false;
    if (!ReadClipboardUnicodeTextSafe(owner, clipText, isFileDrop) || isFileDrop) {
        ClearClipboardNfdPendingState();
        return false;
    }

    std::wstring nfcText;
    size_t composedCount = 0;
    if (!NormalizeStringNfdToNfc(clipText, nfcText, &composedCount) || composedCount == 0) {
        ClearClipboardNfdPendingState();
        return false;
    }

    if (!WriteClipboardUnicodeTextSelfSafe(owner, nfcText)) {
        return false;
    }

    const std::wstring preview = FormatNfdPreviewSnippet(nfcText, 34u);
    ClearClipboardNfdPendingState();
    g_be.lastNotifiedClipboardNfdHash = 0;
    if (showFeedbackBalloon) {
        ShowTrayBalloon(
            i18n::Tr("balloon.nfd_clip_done.title"),
            i18n::TrFmt("balloon.nfd_clip_done.msg", composedCount, preview.c_str()),
            NIIF_INFO);
    }
    return true;
}

void ActionChangeApplyToTray(bool enabled) {
    g_be.generalSettings.applyToTray = enabled;
    PersistCurrentSettings();
    SyncSelfTrayHook(enabled);
}

void ActionChangeTraceLog(bool enabled) {
    g_be.generalSettings.enableTraceLog = enabled;
    PersistCurrentSettings();
    if (g_be.shared.IsValid() && !g_be.shared.IsReadOnly()) {
        g_be.shared.SetTraceLogEnabled(enabled);
    }
}

void ActionChangeErrorNotifications(bool enabled) {
    g_be.generalSettings.enableErrorNotifications = enabled;
    SaveErrorNotificationsToIni(enabled);
    if (g_be.callbacks.onStateChanged) g_be.callbacks.onStateChanged();
}

bool IsProcessExcludedFromBothLists(const std::wstring& rawProcName) {
    const std::wstring norm = NormalizeExclusionProcessName(rawProcName);
    if (norm.empty()) return false;

    const bool rendExcluded =
        IsMandatoryExcludedProcess(norm) ||
        IsProcessExcluded(norm, g_be.userExclusions);

    const std::wstring normMac = NormalizeExcludedAppName(norm);
    const bool macExcluded =
        IsAntiCheatProcessName(norm) ||
        (!normMac.empty() &&
         g_be.macInputSettings.IsSpecialCharsAppExcluded(normMac) &&
         g_be.macInputSettings.IsSubwordAppExcluded(normMac));

    return rendExcluded && macExcluded;
}

DiagQuickExcludeResult ActionQuickExcludeProcessFromDiag(
    const std::wstring& rawProcName,
    const std::wstring& diagEventName)
{
    DiagQuickExcludeResult res{};
    const std::wstring norm = NormalizeExclusionProcessName(rawProcName);
    if (norm.empty()) return res;
    res.normProcessName = norm;

    ScopedBackendActionGuard guard(113, 0, true);
    if (!guard.IsEntered()) return res;

    // 1. Refresh latest state from disk before mutating
    ReloadUserExclusionsFromDisk(false);
    ReloadMacInputFromDisk(false);

    const std::wstring note = !diagEventName.empty()
        ? i18n::TrFmt("gui.diag.exclude_comment_fmt", diagEventName.c_str())
        : i18n::Tr("gui.diag.exclude_comment_default");

    bool rendChanged = false;
    if (!IsMandatoryExcludedProcess(norm)) {
        auto entries = g_be.userExclusionEntries;
        bool found = false;
        for (auto& e : entries) {
            if (NormalizeExclusionProcessName(e.processName) == norm) {
                found = true;
                if (!e.enabled) {
                    e.enabled = true;
                    rendChanged = true;
                }
                if (e.comment.empty() && !note.empty()) {
                    e.comment = note;
                    rendChanged = true;
                }
                break;
            }
        }
        if (!found) {
            entries.insert(entries.begin(), { norm, true, note });
            rendChanged = true;
        }
        if (rendChanged) {
            if (SaveUserExclusionEntries(GetDefaultConfigPath(), entries)) {
                g_be.userExclusionEntries = std::move(entries);
                g_be.userExclusions = ExtractActiveUserExclusions(g_be.userExclusionEntries);
                ++g_be.exclusionsRevision;
                res.addedRendering = true;
            } else {
                return res;
            }
        }
    }

    bool macChanged = false;
    const std::wstring normMac = NormalizeExcludedAppName(norm);
    if (!IsAntiCheatProcessName(norm) && !normMac.empty()) {
        MacInputSettings nextMac = g_be.macInputSettings;
        auto ensureMacEntry = [&](bool forSubword) {
            auto& vec = forSubword ? nextMac.subwordExclusionEntries : nextMac.specialCharsExclusionEntries;
            bool found = false;
            for (auto& e : vec) {
                if (NormalizeExcludedAppName(e.processName) == normMac) {
                    found = true;
                    if (!e.enabled) {
                        e.enabled = true;
                        macChanged = true;
                    }
                    if (e.comment.empty() && !note.empty()) {
                        e.comment = note;
                        macChanged = true;
                    }
                    break;
                }
            }
            if (!found) {
                vec.insert(vec.begin(), { normMac, true, note });
                macChanged = true;
            }
        };
        ensureMacEntry(false);
        ensureMacEntry(true);
        nextMac.SyncActiveExcludedAppLists();

        if (macChanged) {
            if (SaveMacInputSettings(nextMac)) {
                g_be.macInputSettings = std::move(nextMac);
                ++g_be.macInputRevision;
                res.addedMacInput = true;
            } else {
                return res;
            }
        }
    }

    res.ok = true;
    res.alreadyExcludedBoth = (!res.addedRendering && !res.addedMacInput);

    if (rendChanged || macChanged) {
        if (!g_be.shared.IsValid()) {
            g_be.shared.OpenExisting(false);
        }
        if (g_be.shared.IsValid() && !g_be.shared.IsReadOnly()) {
            InterlockedIncrement(&g_be.shared.Get()->generation);
        }
        SignalConfigSyncEvent();
        if (rendChanged) {
            BroadcastSystemFontRefresh();
        }
    }

    if (g_be.callbacks.onStateChanged) g_be.callbacks.onStateChanged();
    return res;
}

void ActionChangeDiagPaneLayout(float detailRatio, bool sideBySide) {
    g_be.generalSettings.diagDetailRatio = detailRatio;
    g_be.generalSettings.diagSideBySide  = sideBySide;
    SaveDiagPaneLayoutToIni(detailRatio, sideBySide);
}

void ActionChangeUpdateChannel(SaeotUpdateChannel channel, bool triggerAsyncCheck) {
    g_be.generalSettings.updateChannel = channel;
    SaveUpdateChannelToIni(channel);
    {
        std::lock_guard<std::mutex> lock(g_be.updateMutex);
        g_be.hasCachedUpdate = false;
    }
    if (g_be.shared.IsValid() && !g_be.shared.IsReadOnly()) {
        InterlockedIncrement(&g_be.shared.Get()->generation);
    }
    if (triggerAsyncCheck) {
        TriggerAsyncUpdateCheck(/*notifyBalloon=*/false, /*forceCheck=*/true);
    }
    if (g_be.callbacks.onStateChanged) g_be.callbacks.onStateChanged();
}

std::wstring GetDefaultLivePreviewText() {
    return L"\uC0C8\uC637 (Saeot) \uB2E4\uB78C\uC950 \uD5CC \uCCBF\uBC14\uD034\uC5D0 \uD0C0\uACE0\uD30C \U0001F600\U0001F680\U0001F34E\u2728\n"
           L"The quick brown fox 0123456789 \uF8FF \u2318\u2325\u2303\u21E7\n"
           L"\u4E2D\u6587\u6C49\u5B57 \u00B7 \u65E5\u672C\u8A9E\u8868\u793A \u00B7 \u0645\u0639\u0627\u064A\u0646\u0629 \u0627\u0644\u062E\u0637 \u0627\u0644\u0639\u0631\u0628\u064A\n"
           L"const font = saeot::macOS(/*ClearType=*/false);";
}

namespace {

static std::wstring FormatFileTimeLocal(const FILETIME& ft) {
    FILETIME localFt{};
    SYSTEMTIME st{};
    if (!FileTimeToLocalFileTime(&ft, &localFt) || !FileTimeToSystemTime(&localFt, &st)) {
        return L"-";
    }
    wchar_t buf[32]{};
    swprintf_s(buf, L"%04u-%02u-%02u %02u:%02u:%02u",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    return buf;
}

static void ScanCacheDirectoryFiles(
    const std::wstring& dir,
    const std::wstring& category,
    bool isUserScope,
    std::vector<SaeotCacheFileEntry>& outEntries,
    uint64_t& totalBytes)
{
    if (dir.empty()) return;
    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) continue;
        SaeotCacheFileEntry e{};
        e.name         = fd.cFileName;
        e.category     = category;
        e.fullPath     = dir + L"\\" + fd.cFileName;
        e.sizeBytes    = (static_cast<uint64_t>(fd.nFileSizeHigh) << 32) | static_cast<uint64_t>(fd.nFileSizeLow);
        e.modifiedTime = FormatFileTimeLocal(fd.ftLastWriteTime);
        e.isUserScope  = isUserScope;
        totalBytes    += e.sizeBytes;
        outEntries.push_back(std::move(e));
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);
}

static void ScanSingleCacheFile(
    const std::wstring& path,
    const std::wstring& category,
    bool isUserScope,
    std::vector<SaeotCacheFileEntry>& outEntries,
    uint64_t& totalBytes)
{
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) return;
    if ((fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) return;
    const size_t sl = path.find_last_of(L"\\/");
    SaeotCacheFileEntry e{};
    e.name         = (sl != std::wstring::npos) ? path.substr(sl + 1) : path;
    e.category     = category;
    e.fullPath     = path;
    e.sizeBytes    = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | static_cast<uint64_t>(fad.nFileSizeLow);
    e.modifiedTime = FormatFileTimeLocal(fad.ftLastWriteTime);
    e.isUserScope  = isUserScope;
    totalBytes    += e.sizeBytes;
    outEntries.push_back(std::move(e));
}

// Arabic Presentation Forms-B contextual shaping + RTL run visual reordering so Arabic previews
// render authentically connected right-to-left via FreeType RenderStringToBGRA.
struct ArabicFormRow {
    wchar_t base;
    wchar_t iso;
    wchar_t fin;
    wchar_t ini; // 0 if right-joining only
    wchar_t med; // 0 if right-joining only
};

static const ArabicFormRow* LookupArabicForm(wchar_t ch) noexcept {
    static constexpr ArabicFormRow kTbl[] = {
        { 0x0621, 0xFE80, 0xFE80, 0,      0      }, // Hamza
        { 0x0622, 0xFE81, 0xFE82, 0,      0      }, // Alef Madda
        { 0x0623, 0xFE83, 0xFE84, 0,      0      }, // Alef Hamza Above
        { 0x0624, 0xFE85, 0xFE86, 0,      0      }, // Waw Hamza
        { 0x0625, 0xFE87, 0xFE88, 0,      0      }, // Alef Hamza Below
        { 0x0626, 0xFE89, 0xFE8A, 0xFE8B, 0xFE8C }, // Yeh Hamza
        { 0x0627, 0xFE8D, 0xFE8E, 0,      0      }, // Alef
        { 0x0628, 0xFE8F, 0xFE90, 0xFE91, 0xFE92 }, // Beh
        { 0x0629, 0xFE93, 0xFE94, 0,      0      }, // Teh Marbuta
        { 0x062A, 0xFE95, 0xFE96, 0xFE97, 0xFE98 }, // Teh
        { 0x062B, 0xFE99, 0xFE9A, 0xFE9B, 0xFE9C }, // Theh
        { 0x062C, 0xFE9D, 0xFE9E, 0xFE9F, 0xFEA0 }, // Jeem
        { 0x062D, 0xFEA1, 0xFEA2, 0xFEA3, 0xFEA4 }, // Hah
        { 0x062E, 0xFEA5, 0xFEA6, 0xFEA7, 0xFEA8 }, // Khah
        { 0x062F, 0xFEA9, 0xFEAA, 0,      0      }, // Dal
        { 0x0630, 0xFEAB, 0xFEAC, 0,      0      }, // Thal
        { 0x0631, 0xFEAD, 0xFEAE, 0,      0      }, // Reh
        { 0x0632, 0xFEAF, 0xFEB0, 0,      0      }, // Zain
        { 0x0633, 0xFEB1, 0xFEB2, 0xFEB3, 0xFEB4 }, // Seen
        { 0x0634, 0xFEB5, 0xFEB6, 0xFEB7, 0xFEB8 }, // Sheen
        { 0x0635, 0xFEB9, 0xFEBA, 0xFEBB, 0xFEBC }, // Sad
        { 0x0636, 0xFEBD, 0xFEBE, 0xFEBF, 0xFEC0 }, // Dad
        { 0x0637, 0xFEC1, 0xFEC2, 0xFEC3, 0xFEC4 }, // Tah
        { 0x0638, 0xFEC5, 0xFEC6, 0xFEC7, 0xFEC8 }, // Zah
        { 0x0639, 0xFEC9, 0xFECA, 0xFECB, 0xFECC }, // Ain
        { 0x063A, 0xFECD, 0xFECE, 0xFECF, 0xFED0 }, // Ghain
        { 0x0640, 0x0640, 0x0640, 0x0640, 0x0640 }, // Tatweel
        { 0x0641, 0xFED1, 0xFED2, 0xFED3, 0xFED4 }, // Feh
        { 0x0642, 0xFED5, 0xFED6, 0xFED7, 0xFED8 }, // Qaf
        { 0x0643, 0xFED9, 0xFEDA, 0xFEDB, 0xFEDC }, // Kaf
        { 0x0644, 0xFEDD, 0xFEDE, 0xFEDF, 0xFEE0 }, // Lam
        { 0x0645, 0xFEE1, 0xFEE2, 0xFEE3, 0xFEE4 }, // Meem
        { 0x0646, 0xFEE5, 0xFEE6, 0xFEE7, 0xFEE8 }, // Noon
        { 0x0647, 0xFEE9, 0xFEEA, 0xFEEB, 0xFEEC }, // Heh
        { 0x0648, 0xFEED, 0xFEEE, 0,      0      }, // Waw
        { 0x0649, 0xFEEF, 0xFEF0, 0,      0      }, // Alef Maksura
        { 0x064A, 0xFEF1, 0xFEF2, 0xFEF3, 0xFEF4 }, // Yeh
    };
    for (const auto& r : kTbl) {
        if (r.base == ch) return &r;
    }
    return nullptr;
}

static bool IsArabicCodepoint(wchar_t ch) noexcept {
    return (ch >= 0x0600 && ch <= 0x06FF) || (ch >= 0x0750 && ch <= 0x077F) || (ch >= 0xFB50 && ch <= 0xFEFF);
}

static std::wstring ShapeArabicRunsForPreview(const std::wstring& line) {
    bool hasArabic = false;
    for (wchar_t ch : line) {
        if (IsArabicCodepoint(ch)) { hasArabic = true; break; }
    }
    if (!hasArabic) return line;

    std::wstring out;
    out.reserve(line.size());
    size_t i = 0;
    while (i < line.size()) {
        if (!IsArabicCodepoint(line[i])) {
            out.push_back(line[i++]);
            continue;
        }
        // Gather contiguous Arabic RTL segment (including interior spaces between Arabic words)
        const size_t segStart = i;
        size_t segEnd = i;
        while (i < line.size()) {
            if (IsArabicCodepoint(line[i])) {
                segEnd = i + 1;
                ++i;
            } else if (line[i] == L' ' || line[i] == 0x060C || line[i] == 0x061B || line[i] == 0x061F) {
                ++i;
            } else {
                break;
            }
        }
        i = segEnd;

        std::wstring shaped;
        shaped.reserve(segEnd - segStart);
        for (size_t k = segStart; k < segEnd; ++k) {
            const wchar_t cur = line[k];
            const ArabicFormRow* rf = LookupArabicForm(cur);
            if (!rf) {
                shaped.push_back(cur);
                continue;
            }
            const ArabicFormRow* prevF = (k > segStart) ? LookupArabicForm(line[k - 1]) : nullptr;
            const bool prevJoinsLeft = (prevF && prevF->ini != 0);

            // Lam-Alef ligature (U+0644 + U+0622/0623/0625/0627)
            if (cur == 0x0644 && (k + 1) < segEnd) {
                const wchar_t nxt = line[k + 1];
                wchar_t ligIso = 0, ligFin = 0;
                if (nxt == 0x0622)      { ligIso = 0xFEF5; ligFin = 0xFEF6; }
                else if (nxt == 0x0623) { ligIso = 0xFEF7; ligFin = 0xFEF8; }
                else if (nxt == 0x0625) { ligIso = 0xFEF9; ligFin = 0xFEFA; }
                else if (nxt == 0x0627) { ligIso = 0xFEFB; ligFin = 0xFEFC; }
                if (ligIso != 0) {
                    shaped.push_back(prevJoinsLeft ? ligFin : ligIso);
                    ++k;
                    continue;
                }
            }

            const ArabicFormRow* nextF = ((k + 1) < segEnd) ? LookupArabicForm(line[k + 1]) : nullptr;
            const bool nextJoinsRight = (nextF != nullptr && nextF->base != 0x0621);
            const bool canJoinLeft = (rf->ini != 0);

            if (prevJoinsLeft && canJoinLeft && nextJoinsRight)      shaped.push_back(rf->med);
            else if (prevJoinsLeft)                                   shaped.push_back(rf->fin);
            else if (canJoinLeft && nextJoinsRight)                   shaped.push_back(rf->ini);
            else                                                      shaped.push_back(rf->iso);
        }
        std::reverse(shaped.begin(), shaped.end());
        out += shaped;
    }
    return out;
}

struct CustomPreviewFaceCacheEntry {
    std::wstring key;
    uint64_t     faceKey       = 0;
    uint32_t     fallbackSynth = kSynthNone;
};
static std::vector<CustomPreviewFaceCacheEntry> g_previewFaceCache;

static bool ResolvePreviewFaceForOptions(
    const LivePreviewOptions& opts,
    uint64_t& outFaceKey,
    uint32_t& outSynthFlags)
{
    if (!LoadPreviewFont()) return false;
    outFaceKey    = g_be.previewFaceKey;
    outSynthFlags = (opts.bold ? kSynthBold : kSynthNone) | (opts.italic ? kSynthOblique : kSynthNone);

    if (opts.fontFamily.empty()) {
        return true;
    }

    std::wstring normKey = opts.fontFamily + (opts.bold ? L"|B" : L"|R") + (opts.italic ? L"|I" : L"|N");
    for (const auto& c : g_previewFaceCache) {
        if (c.key == normKey) {
            outFaceKey    = c.faceKey;
            outSynthFlags = c.fallbackSynth;
            return true;
        }
    }

    HDC hdc = CreateCompatibleDC(nullptr);
    if (!hdc) return true;
    LOGFONTW lf{};
    lf.lfHeight  = -32;
    lf.lfWeight  = opts.bold ? FW_BOLD : FW_NORMAL;
    lf.lfItalic  = opts.italic ? TRUE : FALSE;
    lf.lfCharSet = DEFAULT_CHARSET;
    wcsncpy_s(lf.lfFaceName, opts.fontFamily.c_str(), _TRUNCATE);
    HFONT hFont = CreateFontIndirectW(&lf);
    uint64_t loadedKey = 0;
    uint32_t synth = outSynthFlags;
    if (hFont) {
        HGDIOBJ old = SelectObject(hdc, hFont);
        TEXTMETRICW tm{};
        GetTextMetricsW(hdc, &tm);
        // Only apply synthetic bold/oblique if the resolved GDI face isn't natively bold/italic
        synth = kSynthNone;
        if (opts.bold && tm.tmWeight < 600) synth |= kSynthBold;
        if (opts.italic && !tm.tmItalic)    synth |= kSynthOblique;

        DWORD tag = 0;
        DWORD sz = GetFontData(hdc, 0, 0, nullptr, 0);
        if (sz == GDI_ERROR || sz < 64u) {
            tag = 0x66637474u; // 'ttcf'
            sz = GetFontData(hdc, tag, 0, nullptr, 0);
        }
        if (sz != GDI_ERROR && sz >= 64u && sz <= 48u * 1024u * 1024u) {
            std::vector<uint8_t> fontBytes(sz);
            if (GetFontData(hdc, tag, 0, fontBytes.data(), sz) == sz) {
                uint64_t fk = ComputeFontKeyHash(normKey.c_str(), normKey.size() * sizeof(wchar_t), 0xB77C0DE1ULL);
                if (g_be.previewEngine.RegisterOrGetFaceFromMemory(
                        fk, fontBytes.data(), fontBytes.size(),
                        (tag == 0x66637474u) ? -1 : 0, opts.fontFamily.c_str())) {
                    loadedKey = fk;
                }
            }
        }
        SelectObject(hdc, old);
        DeleteObject(hFont);
    }
    DeleteDC(hdc);

    if (loadedKey != 0) {
        if (g_previewFaceCache.size() > 32u) g_previewFaceCache.erase(g_previewFaceCache.begin());
        g_previewFaceCache.push_back(CustomPreviewFaceCacheEntry{ normKey, loadedKey, synth });
        outFaceKey    = loadedKey;
        outSynthFlags = synth;
    }
    return true;
}

} // namespace

SaeotCacheSummary InspectSaeotCache(SaeotCacheKind kind) {
    SaeotCacheSummary s{};
    s.kind = kind;
    const std::wstring sysRoot  = GetSaeotDataDir();
    const std::wstring userRoot = GetSaeotUserDataDir();
    const bool sameRoot = (_wcsicmp(sysRoot.c_str(), userRoot.c_str()) == 0);

    if (kind == SaeotCacheKind::UnhintMirror) {
        s.primaryDir   = sysRoot + L"\\unhint_cache";
        s.secondaryDir = sameRoot ? L"" : (userRoot + L"\\unhint_cache");
        ScanCacheDirectoryFiles(s.primaryDir, L"Unhinted", false, s.entries, s.totalBytes);
        if (!sameRoot) ScanCacheDirectoryFiles(s.secondaryDir, L"Unhinted (User)", true, s.entries, s.totalBytes);
    } else if (kind == SaeotCacheKind::SymbolFonts) {
        s.primaryDir   = sysRoot + L"\\sym_fonts";
        s.secondaryDir = sameRoot ? L"" : (userRoot + L"\\sym_fonts");
        ScanCacheDirectoryFiles(s.primaryDir, L"Symbol Mirror", false, s.entries, s.totalBytes);
        if (!sameRoot) ScanCacheDirectoryFiles(s.secondaryDir, L"Symbol Mirror (User)", true, s.entries, s.totalBytes);
    } else if (kind == SaeotCacheKind::IconsAndOther) {
        s.primaryDir   = sysRoot + L"\\icons";
        s.secondaryDir = userRoot;
        ScanCacheDirectoryFiles(sysRoot + L"\\icons", L"Shell Icons", false, s.entries, s.totalBytes);
        ScanCacheDirectoryFiles(sysRoot + L"\\fonts", L"Runtime Fonts", false, s.entries, s.totalBytes);
        if (!sameRoot) {
            ScanCacheDirectoryFiles(userRoot + L"\\icons", L"Shell Icons (User)", true, s.entries, s.totalBytes);
            ScanCacheDirectoryFiles(userRoot + L"\\fonts", L"Runtime Fonts (User)", true, s.entries, s.totalBytes);
        }
        ScanSingleCacheFile(userRoot + L"\\update_cache.ini", L"Update Metadata", true, s.entries, s.totalBytes);
        ScanSingleCacheFile(userRoot + L"\\saeot.ico", L"Brand Icon", true, s.entries, s.totalBytes);
        if (!sameRoot) {
            ScanSingleCacheFile(sysRoot + L"\\update_cache.ini", L"Update Metadata", false, s.entries, s.totalBytes);
        }
    } else {
        s.primaryDir   = sysRoot + L"\\ebdt_cache";
        s.secondaryDir = sameRoot ? L"" : (userRoot + L"\\ebdt_cache");
        ScanCacheDirectoryFiles(s.primaryDir, L"EBDT Mirror", false, s.entries, s.totalBytes);
        if (!sameRoot) ScanCacheDirectoryFiles(s.secondaryDir, L"EBDT Mirror (User)", true, s.entries, s.totalBytes);
    }

    std::sort(s.entries.begin(), s.entries.end(), [](const SaeotCacheFileEntry& a, const SaeotCacheFileEntry& b) {
        if (a.sizeBytes != b.sizeBytes) return a.sizeBytes > b.sizeBytes;
        return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0;
    });
    s.fileCount = s.entries.size();
    return s;
}

void OpenSaeotCacheDirectoryInExplorer(SaeotCacheKind kind) {
    const SaeotCacheSummary s = InspectSaeotCache(kind);
    std::wstring dir = s.primaryDir;
    if (dir.empty()) dir = GetSaeotDataDir();
    CreateDirectoryW(dir.c_str(), nullptr);
    ShellExecuteW(nullptr, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

size_t ActionClearSaeotCache(SaeotCacheKind kind) {
    const SaeotCacheSummary s = InspectSaeotCache(kind);
    size_t removed = 0;
    for (const auto& e : s.entries) {
        if (DeleteFileW(e.fullPath.c_str())) {
            ++removed;
        }
    }
    return removed;
}

void RenderSplitPreviewBGRA(int panelW, int panelH, float dpiScale, std::vector<uint8_t>& outBgra) {
    LivePreviewOptions def{};
    def.text = GetDefaultLivePreviewText();
    RenderSplitPreviewBGRA(panelW, panelH, dpiScale, def, outBgra);
}

void RenderSplitPreviewBGRA(
    int panelW,
    int panelH,
    float dpiScale,
    const LivePreviewOptions& opts,
    std::vector<uint8_t>& outBgra)
{
    if (panelW < 32) panelW = 32;
    if (panelH < 32) panelH = 32;
    if (dpiScale < 0.75f) dpiScale = 1.0f;

    outBgra.assign(static_cast<size_t>(panelW) * static_cast<size_t>(panelH) * 4u, 255u);
    const float logicalW = static_cast<float>(panelW) / dpiScale;
    const bool verticalSplit = (logicalW < 540.0f && panelH >= 160);
    const int halfW = panelW / 2;
    const int halfH = panelH / 2;

    for (int y = 0; y < panelH; ++y) {
        uint8_t* row = outBgra.data() + static_cast<size_t>(y) * static_cast<size_t>(panelW) * 4u;
        for (int x = 0; x < panelW; ++x) {
            uint8_t* p = row + static_cast<size_t>(x) * 4u;
            const bool isLight = verticalSplit ? (y < halfH) : (x < halfW);
            if (isLight) {
                p[0] = 255; p[1] = 255; p[2] = 255; p[3] = 255;
            } else {
                p[0] = 30;  p[1] = 28;  p[2] = 28;  p[3] = 255;
            }
        }
    }

    uint64_t faceKey = 0;
    uint32_t synthFlags = kSynthNone;
    if (ResolvePreviewFaceForOptions(opts, faceKey, synthFlags)) {
        g_be.previewEngine.UpdateConfig(g_be.editingCfg, 0);

        const std::wstring rawText = opts.text.empty() ? GetDefaultLivePreviewText() : opts.text;
        std::vector<std::wstring> lines;
        {
            std::wstring cur;
            for (wchar_t ch : rawText) {
                if (ch == L'\r') continue;
                if (ch == L'\n') {
                    lines.push_back(ShapeArabicRunsForPreview(cur));
                    cur.clear();
                    if (lines.size() >= 8u) break;
                } else {
                    cur.push_back(ch);
                }
            }
            if (!cur.empty() || lines.empty()) {
                lines.push_back(ShapeArabicRunsForPreview(cur));
            }
        }

        const int regionW = verticalSplit ? panelW : halfW;
        const float textScale = std::clamp(std::min(dpiScale, static_cast<float>(regionW) / 440.0f), 0.58f, dpiScale);
        const float padX = std::max(10.0f, 14.0f * textScale);
        const float basePpem = std::clamp(opts.fontSizePt, 8.0f, 36.0f) * (96.0f / 72.0f) * textScale;
        const float lineHeight = std::max(basePpem * 1.42f, 14.0f * textScale);

        auto renderRegion = [&](int xStart, int yStart, int rWidth, int rHeight,
                                uint8_t bgB, uint8_t bgG, uint8_t bgR,
                                uint8_t fgR, uint8_t fgG, uint8_t fgB) {
            if (rWidth <= 0 || rHeight <= 0) return;
            std::vector<uint8_t> regBuf(static_cast<size_t>(rWidth) * static_cast<size_t>(rHeight) * 4u, 255u);
            const size_t nPx = static_cast<size_t>(rWidth) * static_cast<size_t>(rHeight);
            for (size_t i = 0; i < nPx; ++i) {
                regBuf[i * 4u + 0u] = bgB;
                regBuf[i * 4u + 1u] = bgG;
                regBuf[i * 4u + 2u] = bgR;
                regBuf[i * 4u + 3u] = 255u;
            }
            const int stride = rWidth * 4;
            const float totalBlockH = static_cast<float>(lines.size()) * lineHeight;
            float yTop = std::max(10.0f * textScale, (static_cast<float>(rHeight) - totalBlockH) * 0.5f);

            const int lineThick = std::max(1, static_cast<int>(std::lround(dpiScale)));
            for (size_t li = 0; li < lines.size(); ++li) {
                const float baselineY = yTop + static_cast<float>(li) * lineHeight + basePpem * 0.88f;
                if (baselineY - basePpem > static_cast<float>(rHeight)) break;
                const std::wstring& ln = lines[li];
                if (!ln.empty()) {
                    g_be.previewEngine.RenderStringToBGRA(
                        faceKey, ln.c_str(), ln.size(), basePpem, synthFlags,
                        padX, baselineY, fgR, fgG, fgB, regBuf.data(), rWidth, rHeight, stride);

                    if (opts.underline || opts.strikethrough) {
                        const int x0 = static_cast<int>(std::lround(padX));
                        const int estW = std::min(rWidth - x0 - static_cast<int>(padX),
                            static_cast<int>(std::lround(static_cast<float>(ln.size()) * basePpem * 0.62f)));
                        const int x1 = std::min(rWidth - 4, x0 + std::max(16, estW));
                        auto drawRule = [&](int cy) {
                            for (int dy = 0; dy < lineThick; ++dy) {
                                const int py = cy + dy;
                                if (py < 0 || py >= rHeight) continue;
                                uint8_t* dstRow = regBuf.data() + static_cast<size_t>(py) * static_cast<size_t>(stride);
                                for (int px = x0; px < x1; ++px) {
                                    if (px < 0 || px >= rWidth) continue;
                                    dstRow[px * 4 + 0] = fgB;
                                    dstRow[px * 4 + 1] = fgG;
                                    dstRow[px * 4 + 2] = fgR;
                                    dstRow[px * 4 + 3] = 255u;
                                }
                            }
                        };
                        if (opts.underline) {
                            drawRule(static_cast<int>(std::lround(baselineY + std::max(2.0f, basePpem * 0.14f))));
                        }
                        if (opts.strikethrough) {
                            drawRule(static_cast<int>(std::lround(baselineY - basePpem * 0.30f)));
                        }
                    }
                }
            }

            for (int y = 0; y < rHeight; ++y) {
                uint8_t* dstRow = outBgra.data() + (static_cast<size_t>(yStart + y) * static_cast<size_t>(panelW) + static_cast<size_t>(xStart)) * 4u;
                const uint8_t* srcRow = regBuf.data() + static_cast<size_t>(y) * static_cast<size_t>(rWidth) * 4u;
                std::memcpy(dstRow, srcRow, static_cast<size_t>(rWidth) * 4u);
            }
        };

        if (verticalSplit) {
            renderRegion(0, 0,     panelW, halfH,           255, 255, 255,  24,  24,  28);
            renderRegion(0, halfH, panelW, panelH - halfH,   30,  28,  28, 242, 242, 247);
        } else {
            renderRegion(0,     0, halfW,          panelH, 255, 255, 255,  24,  24,  28);
            renderRegion(halfW, 0, panelW - halfW, panelH,  30,  28,  28, 242, 242, 247);
        }

        // Crisp 1px seam divider + opaque alpha=255 for WinUI 3 WriteableBitmap
        const size_t totalPx = static_cast<size_t>(panelW) * static_cast<size_t>(panelH);
        for (size_t i = 0; i < totalPx; ++i) {
            outBgra[i * 4u + 3u] = 255u;
        }
        if (verticalSplit) {
            if (halfH > 0 && halfH < panelH) {
                uint8_t* row = outBgra.data() + static_cast<size_t>(halfH) * static_cast<size_t>(panelW) * 4u;
                for (int x = 0; x < panelW; ++x) {
                    uint8_t* p = row + static_cast<size_t>(x) * 4u;
                    p[0] = 90; p[1] = 86; p[2] = 82; p[3] = 255;
                }
            }
        } else if (halfW > 0 && halfW < panelW) {
            for (int y = 0; y < panelH; ++y) {
                uint8_t* p = outBgra.data() + (static_cast<size_t>(y) * static_cast<size_t>(panelW) + static_cast<size_t>(halfW)) * 4u;
                p[0] = 90; p[1] = 86; p[2] = 82; p[3] = 255;
            }
        }
    }
}

void RenderNfdIndicatorPreviewBGRA(
    int panelW,
    int panelH,
    float dpiScale,
    const std::wstring& nfdSampleText,
    std::vector<uint8_t>& outBgra)
{
    if (panelW < 64) panelW = 64;
    if (panelH < 48) panelH = 48;
    if (dpiScale < 0.75f) dpiScale = 1.0f;

    outBgra.assign(static_cast<size_t>(panelW) * static_cast<size_t>(panelH) * 4u, 255u);
    const float logicalW = static_cast<float>(panelW) / dpiScale;
    const bool verticalSplit = (logicalW < 500.0f && panelH >= 140);
    const int halfW = panelW / 2;
    const int halfH = panelH / 2;

    for (int y = 0; y < panelH; ++y) {
        uint8_t* row = outBgra.data() + static_cast<size_t>(y) * static_cast<size_t>(panelW) * 4u;
        for (int x = 0; x < panelW; ++x) {
            uint8_t* p = row + static_cast<size_t>(x) * 4u;
            const bool isLight = verticalSplit ? (y < halfH) : (x < halfW);
            if (isLight) {
                p[0] = 255; p[1] = 255; p[2] = 255; p[3] = 255;
            } else {
                p[0] = 30;  p[1] = 28;  p[2] = 28;  p[3] = 255;
            }
        }
    }

    if (!LoadPreviewFont()) {
        return;
    }

    g_be.previewEngine.UpdateConfig(g_be.editingCfg, 0);
    auto blender = g_be.previewEngine.GetBlender();
    if (!blender) {
        return;
    }

    static const wchar_t* kDefaultNfdSample =
        L"\x1112\x1161\x11AB\x1100\x1173\x11AF \x00B7 \x304B\x3099 \x00B7 e\x0301 \x00B7 a\x0302\x0323";
    const std::wstring rawSample = nfdSampleText.empty() ? std::wstring(kDefaultNfdSample) : nfdSampleText;

    const SaeotNfdRenderMode renderMode = g_be.generalSettings.nfdRenderMode;
    const SaeotNfdIndicatorConfig indCfg = ClampNfdIndicatorConfig(g_be.generalSettings.nfdIndicator);

    std::wstring displayText = rawSample;
    std::vector<uint8_t> isNfdChar;
    if (renderMode != kNfdRenderOff) {
        NfdComposeResult nfdRes{};
        if (ComposeNfdToNfcWithClusters(rawSample.c_str(), rawSample.size(), nfdRes) &&
            nfdRes.changed && !nfdRes.nfcText.empty()) {
            displayText = std::move(nfdRes.nfcText);
            isNfdChar   = std::move(nfdRes.nfcWasComposedFromNfd);
        }
    }
    if (isNfdChar.size() < displayText.size()) {
        isNfdChar.resize(displayText.size(), 0u);
    }

    const std::wstring rowOpaqueLbl = i18n::Tr("gui.nfd.preview.row_opaque");
    const std::wstring rowAlphaLbl  = i18n::Tr("gui.nfd.preview.row_alpha");

    const int regionW = verticalSplit ? panelW : halfW;
    const int regionH = verticalSplit ? halfH : panelH;
    const float textScale = std::clamp(
        std::min(dpiScale, static_cast<float>(regionW) / 360.0f),
        0.65f, dpiScale);
    const float padX       = std::max(10.0f, 12.0f * textScale);
    const float tagPpem    = std::max(9.0f, 10.5f * textScale);
    const float samplePpem = std::clamp(18.0f * textScale, 12.0f, static_cast<float>(regionH) * 0.25f);
    const float tagColW    = std::clamp(74.0f * textScale, 58.0f, static_cast<float>(regionW) * 0.30f);

    float ascentPx = samplePpem * 0.80f;
    float descentPx = samplePpem * 0.22f;
    float lineHeightPx = samplePpem * 1.15f;
    g_be.previewEngine.GetFaceMetricsPixels(g_be.previewFaceKey, samplePpem, ascentPx, descentPx, lineHeightPx);
    if (ascentPx < 4.0f) ascentPx = samplePpem * 0.80f;
    if (descentPx < 2.0f) descentPx = samplePpem * 0.22f;

    auto drawSampleRow = [&](uint8_t* regBuf, int rW, int rH, int stride,
                             float startX, float baselineY,
                             uint8_t bgR, uint8_t bgG, uint8_t bgB,
                             uint8_t baseFgR, uint8_t baseFgG, uint8_t baseFgB,
                             uint8_t textAlpha)
    {
        // Blend foreground text color with background according to textAlpha (100% or 45%)
        const uint32_t ta = textAlpha;
        const uint32_t invTa = 255u - ta;
        const uint8_t textR = static_cast<uint8_t>((static_cast<uint32_t>(baseFgR) * ta + static_cast<uint32_t>(bgR) * invTa + 127u) / 255u);
        const uint8_t textG = static_cast<uint8_t>((static_cast<uint32_t>(baseFgG) * ta + static_cast<uint32_t>(bgG) * invTa + 127u) / 255u);
        const uint8_t textB = static_cast<uint8_t>((static_cast<uint32_t>(baseFgB) * ta + static_cast<uint32_t>(bgB) * invTa + 127u) / 255u);
        const float textLuma = MacOSGammaBlender::ComputeLuma(textR, textG, textB);

        const uint8_t indAlpha = (renderMode == kNfdRenderNfcDotted)
            ? ComputeNfdIndicatorEffectiveAlpha(indCfg, textAlpha)
            : 0u;

        float penX = startX;
        const float maxX = static_cast<float>(rW) - padX;
        uint32_t prevGlyph = 0;
        uint64_t prevFace  = g_be.previewFaceKey;

        for (size_t i = 0; i < displayText.size(); ++i) {
            if (penX >= maxX - 4.0f) break;

            const size_t charStartIdx = i;
            uint32_t cp = static_cast<uint32_t>(displayText[i]);
            if (cp >= 0xD800u && cp <= 0xDBFFu && (i + 1u) < displayText.size()) {
                const uint32_t lo = static_cast<uint32_t>(displayText[i + 1u]);
                if (lo >= 0xDC00u && lo <= 0xDFFFu) {
                    cp = 0x10000u + (((cp - 0xD800u) << 10) | (lo - 0xDC00u));
                    ++i;
                }
            }

            uint64_t activeFace = g_be.previewFaceKey;
            uint32_t gidx = g_be.previewEngine.GetGlyphIndex(activeFace, cp);
            if (gidx == 0 && cp >= 0x80u) {
                uint64_t fbFace = 0;
                uint32_t fbGidx = 0;
                if (g_be.previewEngine.ResolveSystemFallbackGlyph(cp, DEFAULT_CHARSET, g_be.previewFaceKey, fbFace, fbGidx)) {
                    activeFace = fbFace;
                    gidx = fbGidx;
                }
            }
            if (gidx == 0) continue;

            if (prevFace == activeFace && prevGlyph != 0) {
                const int32_t kern26_6 = g_be.previewEngine.GetKerning26_6(activeFace, prevGlyph, gidx, samplePpem, samplePpem);
                penX += static_cast<float>(kern26_6) / 64.0f;
            }

            const float cellStartX = penX;
            auto glyph = g_be.previewEngine.RasterizeGlyph(
                activeFace, gidx, samplePpem, samplePpem, penX, kSynthNone, false, textR, textG, textB);
            float advX = samplePpem * 0.5f;
            if (glyph) {
                const int32_t baseX = static_cast<int32_t>(std::floor(penX)) + glyph->bearingX;
                const int32_t baseY = static_cast<int32_t>(std::lround(baselineY)) - glyph->bearingY;

                for (int32_t row = 0; row < glyph->height; ++row) {
                    const int32_t py = baseY + row;
                    if (py < 0 || py >= rH) continue;
                    uint8_t* dstRow = regBuf + static_cast<size_t>(py) * static_cast<size_t>(stride);
                    const uint8_t* srcRow = glyph->pixels.data() + static_cast<size_t>(row) * static_cast<size_t>(glyph->pitch);
                    for (int32_t col = 0; col < glyph->width; ++col) {
                        const int32_t px = baseX + col;
                        if (px < 0 || px >= rW) continue;
                        uint8_t* dstPx = dstRow + static_cast<size_t>(px) * 4u;
                        if (glyph->isLcd) {
                            const uint8_t* rgb = srcRow + static_cast<size_t>(col) * 3u;
                            blender->BlendLcdBGRA(dstPx, textR, textG, textB, rgb[0], rgb[1], rgb[2]);
                        } else {
                            blender->BlendGrayscaleBGRAWithLuma(dstPx, textR, textG, textB, textLuma, srcRow[col]);
                        }
                    }
                }
                advX = static_cast<float>(glyph->advanceX26_6) / 64.0f;
            }
            penX += advX;

            if (indAlpha > 0u && charStartIdx < isNfdChar.size() && isNfdChar[charStartIdx] != 0u) {
                const int32_t cellL = static_cast<int32_t>(std::lround(cellStartX));
                const int32_t cellR = std::max<int32_t>(cellL + 1, static_cast<int32_t>(std::lround(penX)));
                const int32_t baseI = static_cast<int32_t>(std::lround(baselineY));
                const int32_t cellT = baseI - static_cast<int32_t>(std::ceil(ascentPx));
                const int32_t cellB = baseI + static_cast<int32_t>(std::ceil(descentPx));
                ForEachNfdIndicatorRect(indCfg, cellL, cellT, cellR, cellB,
                    [&](int32_t rx0, int32_t ry0, int32_t rx1, int32_t ry1) {
                        const int32_t cx0 = std::max<int32_t>(0, rx0);
                        const int32_t cy0 = std::max<int32_t>(0, ry0);
                        const int32_t cx1 = std::min<int32_t>(rW, rx1);
                        const int32_t cy1 = std::min<int32_t>(rH, ry1);
                        for (int32_t py = cy0; py < cy1; ++py) {
                            uint8_t* dstRow = regBuf + static_cast<size_t>(py) * static_cast<size_t>(stride);
                            for (int32_t px = cx0; px < cx1; ++px) {
                                BlendNfdIndicatorPixelOpaqueBGRA(
                                    dstRow + static_cast<size_t>(px) * 4u,
                                    baseFgR, baseFgG, baseFgB, indAlpha);
                            }
                        }
                    });
            }

            prevGlyph = gidx;
            prevFace  = activeFace;
        }
    };

    auto renderRegion = [&](int xStart, int yStart, int rW, int rH,
                            uint8_t bgR, uint8_t bgG, uint8_t bgB,
                            uint8_t fgR, uint8_t fgG, uint8_t fgB,
                            uint8_t tagR, uint8_t tagG, uint8_t tagB)
    {
        if (rW <= 0 || rH <= 0) return;
        std::vector<uint8_t> regBuf(static_cast<size_t>(rW) * static_cast<size_t>(rH) * 4u, 255u);
        const size_t nPx = static_cast<size_t>(rW) * static_cast<size_t>(rH);
        for (size_t i = 0; i < nPx; ++i) {
            regBuf[i * 4u + 0u] = bgB;
            regBuf[i * 4u + 1u] = bgG;
            regBuf[i * 4u + 2u] = bgR;
            regBuf[i * 4u + 3u] = 255u;
        }
        const int stride = rW * 4;
        const float yRow1 = static_cast<float>(rH) * 0.37f;
        const float yRow2 = static_cast<float>(rH) * 0.78f;

        // Subtle horizontal divider between Row 1 (100% opaque) and Row 2 (45% alpha)
        const int divY = rH / 2;
        if (divY > 4 && divY < rH - 4) {
            const uint8_t divR = static_cast<uint8_t>((static_cast<uint32_t>(bgR) * 88u + static_cast<uint32_t>(fgR) * 12u) / 100u);
            const uint8_t divG = static_cast<uint8_t>((static_cast<uint32_t>(bgG) * 88u + static_cast<uint32_t>(fgG) * 12u) / 100u);
            const uint8_t divB = static_cast<uint8_t>((static_cast<uint32_t>(bgB) * 88u + static_cast<uint32_t>(fgB) * 12u) / 100u);
            uint8_t* divRow = regBuf.data() + static_cast<size_t>(divY) * static_cast<size_t>(stride);
            const int xPadI = static_cast<int>(padX);
            for (int x = xPadI; x < rW - xPadI; ++x) {
                divRow[x * 4 + 0] = divB;
                divRow[x * 4 + 1] = divG;
                divRow[x * 4 + 2] = divR;
            }
        }

        // Row labels on the left column
        g_be.previewEngine.RenderStringToBGRA(
            g_be.previewFaceKey, rowOpaqueLbl.c_str(), rowOpaqueLbl.size(), tagPpem, kSynthBold,
            padX, yRow1 - 1.0f, tagR, tagG, tagB, regBuf.data(), rW, rH, stride);
        g_be.previewEngine.RenderStringToBGRA(
            g_be.previewFaceKey, rowAlphaLbl.c_str(), rowAlphaLbl.size(), tagPpem, kSynthBold,
            padX, yRow2 - 1.0f, tagR, tagG, tagB, regBuf.data(), rW, rH, stride);

        // Live NFD text rows (100% opaque vs 45% alpha for instant Inherit-Alpha feedback)
        const float textStartX = padX + tagColW;
        drawSampleRow(regBuf.data(), rW, rH, stride, textStartX, yRow1, bgR, bgG, bgB, fgR, fgG, fgB, 255u);
        drawSampleRow(regBuf.data(), rW, rH, stride, textStartX, yRow2, bgR, bgG, bgB, fgR, fgG, fgB, 115u);

        for (int y = 0; y < rH; ++y) {
            uint8_t* dstRow = outBgra.data() + (static_cast<size_t>(yStart + y) * static_cast<size_t>(panelW) + static_cast<size_t>(xStart)) * 4u;
            const uint8_t* srcRow = regBuf.data() + static_cast<size_t>(y) * static_cast<size_t>(rW) * 4u;
            std::memcpy(dstRow, srcRow, static_cast<size_t>(rW) * 4u);
        }
    };

    if (verticalSplit) {
        renderRegion(0, 0,     panelW, halfH,          255, 255, 255,  24,  24,  28, 110, 114, 124);
        renderRegion(0, halfH, panelW, panelH - halfH,  28,  28,  30, 242, 242, 247, 152, 156, 166);
    } else {
        renderRegion(0,     0, halfW,          panelH, 255, 255, 255,  24,  24,  28, 110, 114, 124);
        renderRegion(halfW, 0, panelW - halfW, panelH,  28,  28,  30, 242, 242, 247, 152, 156, 166);
    }

    const size_t totalPx = static_cast<size_t>(panelW) * static_cast<size_t>(panelH);
    for (size_t i = 0; i < totalPx; ++i) {
        outBgra[i * 4u + 3u] = 255u;
    }
    if (verticalSplit) {
        if (halfH > 0 && halfH < panelH) {
            uint8_t* row = outBgra.data() + static_cast<size_t>(halfH) * static_cast<size_t>(panelW) * 4u;
            for (int x = 0; x < panelW; ++x) {
                uint8_t* p = row + static_cast<size_t>(x) * 4u;
                p[0] = 90; p[1] = 86; p[2] = 82; p[3] = 255;
            }
        }
    } else if (halfW > 0 && halfW < panelW) {
        for (int y = 0; y < panelH; ++y) {
            uint8_t* p = outBgra.data() + (static_cast<size_t>(y) * static_cast<size_t>(panelW) + static_cast<size_t>(halfW)) * 4u;
            p[0] = 90; p[1] = 86; p[2] = 82; p[3] = 255;
        }
    }
}

} // namespace saeot::ui
