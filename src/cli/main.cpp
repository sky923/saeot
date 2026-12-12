// saeot (새옷) Command-Line Controller & Emergency Recovery Utility
#include "../common/saeot_shared.h"
#include "../common/saeot_config.h"
#include "../common/saeot_process_probe.h"
#include "../common/saeot_safety.h"
#include "../common/saeot_i18n.h"
#include "../common/saeot_diag.h"

#include <windows.h>
#include <tlhelp32.h>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <string>
#include <vector>

using namespace saeot;

namespace {

// Clean Unicode console/pipe writer (never truncates Korean/UTF-16 under C locale!)
void PrintRawW(const std::wstring& text) {
    if (text.empty()) return;
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!hOut || hOut == INVALID_HANDLE_VALUE) return;

    DWORD mode = 0;
    if (GetConsoleMode(hOut, &mode)) {
        DWORD written = 0;
        WriteConsoleW(hOut, text.c_str(), static_cast<DWORD>(text.size()), &written, nullptr);
    } else {
        int u8len = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
        if (u8len > 0) {
            std::string u8(static_cast<size_t>(u8len), '\0');
            WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), u8.data(), u8len, nullptr, nullptr);
            DWORD written = 0;
            WriteFile(hOut, u8.data(), static_cast<DWORD>(u8.size()), &written, nullptr);
        }
    }
}

void PrintW(const wchar_t* fmt, ...) {
    wchar_t wbuf[4096]{};
    va_list args;
    va_start(args, fmt);
    int wlen = _vsnwprintf_s(wbuf, _countof(wbuf), _TRUNCATE, fmt, args);
    va_end(args);
    if (wlen > 0) PrintRawW(std::wstring(wbuf, static_cast<size_t>(wlen)));
}

void PrintPrivilegeBanner() {
    bool elevated = IsCurrentProcessElevated();
    std::wstring privText = elevated ? i18n::Tr("cli.priv.admin") : i18n::Tr("cli.priv.user");
    PrintRawW(i18n::TrFmt("cli.priv.line", privText.c_str()));
}

void PrintUsage() {
    PrintRawW(L"\n========================================================================\n");
    PrintRawW(i18n::TrFmt("cli.banner", kAppVersionW) + L"\n");
    PrintRawW(L"========================================================================\n");
    PrintPrivilegeBanner();
    PrintRawW(i18n::Tr("cli.usage.cmds"));
}

bool RunHiddenCommand(const std::wstring& cmdLine, DWORD* outExitCode = nullptr) {
    std::wstring cmd = cmdLine;
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return false;
    }
    WaitForSingleObject(pi.hProcess, 15000);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    if (outExitCode) *outExitCode = code;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
}

void StopRunningDaemons() {
    HANDLE ev = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Local\\SaeotDaemonStopEvent");
    if (ev) {
        SetEvent(ev);
        CloseHandle(ev);
        Sleep(350);
    }

    HWND trayWnd = FindWindowW(kTrayWindowClass, nullptr);
    if (trayWnd) {
        PostMessageW(trayWnd, WM_CLOSE, 0, 0);
        Sleep(200);
    }

    RunHiddenCommand(L"taskkill /F /IM saeot_helper32.exe");
    RunHiddenCommand(L"taskkill /F /IM saeot_svc.exe");
    RunHiddenCommand(L"taskkill /F /IM saeot_tray.exe");
    // Also clean up any legacy WinFont processes from earlier builds
    RunHiddenCommand(L"taskkill /F /IM winfont_helper32.exe");
    RunHiddenCommand(L"taskkill /F /IM winfont_svc.exe");
    RunHiddenCommand(L"taskkill /F /IM winfont_tray.exe");
}

void StartDaemons(bool openPreview = false) {
    std::wstring dir = GetExecutableDirectory();
    std::wstring svcPath  = dir + L"\\saeot_svc.exe";
    std::wstring trayPath = dir + L"\\saeot_tray.exe";

    auto launchDetached = [](const std::wstring& cmdLine) {
        std::wstring cmd = cmdLine;
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, DETACHED_PROCESS, nullptr, nullptr, &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    };

    if (GetFileAttributesW(svcPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        launchDetached(L"\"" + svcPath + L"\" --daemon");
    }
    Sleep(250);
    if (GetFileAttributesW(trayPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        std::wstring args = openPreview ? L" --preview" : L"";
        launchDetached(L"\"" + trayPath + L"\"" + args);
    }
}

bool IsDaemonAlive(SharedControlHandle& sh) {
    if (!sh.IsValid()) return false;
    LONG pid = sh.Get()->servicePid;
    return pid > 0 && IsProcessAlive(static_cast<DWORD>(pid));
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);
    i18n::Initialize();
    i18n::SetLanguage(LoadLanguageFromIni());

    if (argc < 2) {
        PrintUsage();
        return 0;
    }

    std::wstring cmd = argv[1];
    const bool elevated = IsCurrentProcessElevated();

    if (cmd == L"help" || cmd == L"-h" || cmd == L"--help") {
        PrintUsage();
        return 0;
    }

    if (cmd == L"terms" || cmd == L"eula" || cmd == L"notice" || cmd == L"agreement") {
        PrintRawW(L"\n========================================================================\n");
        PrintRawW(L"  " + i18n::Tr("terms.title") + L"\n");
        PrintRawW(L"========================================================================\n\n");
        PrintRawW(i18n::Tr("terms.body") + L"\n\n");
        return 0;
    }

    if (cmd == L"logs" || cmd == L"diag" || cmd == L"issues" || cmd == L"errors") {
        if (argc >= 3 && (_wcsicmp(argv[2], L"clear") == 0 || _wcsicmp(argv[2], L"reset") == 0)) {
            ClearDiagLogs();
            SharedControlHandle sh;
            if (sh.OpenExisting(false) && !sh.IsReadOnly()) {
                auto* s = sh.Get();
                InterlockedExchange64(&s->totalDiagFailures, 0);
                InterlockedExchange(&s->diagAlertEpoch, 0);
                InterlockedExchange(&s->diagAckEpoch, 0);
                s->lastDiagProcess[0] = L'\0';
                s->lastDiagEvent[0] = L'\0';
                s->lastDiagSummary[0] = L'\0';
            }
            PrintRawW(i18n::Tr("cli.logs.cleared"));
            return 0;
        }

        std::vector<DiagFailureRecord> records;
        size_t totalFailures = 0;
        ReadRecentDiagFailures(20, records, &totalFailures);
        std::wstring logPath = GetSaeotErrorLogPath();
        if (GetFileAttributesW(logPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
            std::wstring fb = GetSaeotUserFallbackErrorLogPath();
            if (GetFileAttributesW(fb.c_str()) != INVALID_FILE_ATTRIBUTES) {
                logPath = fb;
            }
        }
        PrintRawW(i18n::TrFmt("cli.logs.hdr", logPath.c_str(), totalFailures, records.size()));
        if (records.empty()) {
            PrintRawW(i18n::Tr("cli.logs.empty"));
        } else {
            const bool isKorean = (i18n::GetActiveLanguageCode() == L"ko");
            PrintW(L"  ----------------------------------------------------------------------------------------------------\n");
            for (size_t i = 0; i < records.size(); ++i) {
                const auto& r = records[i];
                DiagUserExplanation ex = ExplainDiagFailureForUser(r, isKorean);
                PrintW(L"  %2zu) [%s] %-5s %s/%s | %s (PID %lu, %s)",
                    i + 1, r.ts.c_str(), r.level.c_str(), r.category.c_str(), r.event.c_str(),
                    r.proc.empty() ? L"?" : r.proc.c_str(), r.pid, r.arch.empty() ? L"?" : r.arch.c_str());
                if (r.win32Error != 0) PrintW(L" | win32=%lu", r.win32Error);
                if (!r.hresultHex.empty()) PrintW(L" | hr=%s", r.hresultHex.c_str());
                if (!r.exceptionHex.empty()) PrintW(L" | exc=%s", r.exceptionHex.c_str());
                PrintW(L"\n");
                PrintW(isKorean ? L"      [요약] %s\n" : L"      [Summary] %s\n", ex.summary.c_str());
                if (!ex.codeLabel.empty() && !ex.codeExplain.empty()) {
                    PrintW(isKorean ? L"      [오류 코드] %s — %s\n" : L"      [Error Code] %s — %s\n",
                        ex.codeLabel.c_str(), ex.codeExplain.c_str());
                }
                if (!ex.actionHint.empty()) {
                    PrintW(isKorean ? L"      [권장 조치] %s\n" : L"      [Action] %s\n", ex.actionHint.c_str());
                }
                if (!r.site.empty() || !r.detail.empty()) {
                    PrintW(L"      site=%s | %s\n", r.site.c_str(), r.detail.c_str());
                }
            }
            PrintW(L"  ----------------------------------------------------------------------------------------------------\n\n");
        }
        return 0;
    }

    if (cmd == L"status") {
        SharedControlHandle sh;
        PrintRawW(i18n::Tr("cli.status.hdr"));
        PrintPrivilegeBanner();
        PrintRawW(i18n::TrFmt("cli.status.lang", i18n::GetLanguagePreference().c_str(), i18n::GetActiveLanguageCode().c_str()));
        if (!sh.OpenExisting(true) || !IsDaemonAlive(sh)) {
            PrintRawW(i18n::Tr("cli.status.stopped"));
            {
                const SaeotInstallStatus inst = QuerySaeotInstallStatus(0);
                if (inst.hasOfficialInstallRecord && inst.runningFromInstalledPath) {
                    PrintRawW(i18n::TrFmt("cli.status.install_verified", inst.registeredInstallDir.c_str()));
                } else if (inst.hasOfficialInstallRecord) {
                    PrintRawW(i18n::TrFmt("cli.status.install_mismatch", inst.currentExecDir.c_str(), inst.registeredInstallDir.c_str()));
                } else {
                    PrintRawW(i18n::TrFmt("cli.status.install_portable", inst.currentExecDir.c_str()));
                }
            }
            PrintRawW(i18n::TrFmt("cli.status.cfg", GetDefaultConfigPath().c_str()));
            {
                std::vector<DiagFailureRecord> recs;
                size_t totalFail = 0;
                ReadRecentDiagFailures(1, recs, &totalFail);
                if (totalFail > 0 && !recs.empty()) {
                    PrintRawW(i18n::TrFmt("cli.status.diag_alert", totalFail, recs.front().proc.c_str(), recs.front().event.c_str()));
                } else {
                    PrintRawW(i18n::TrFmt("cli.status.diag_ok", GetSaeotErrorLogPath().c_str()));
                }
            }
            PrintRawW(i18n::Tr("cli.status.hint_on"));
            return 0;
        }
        auto* s = sh.Get();
        bool active = sh.IsRenderingActive();
        std::wstring stateStr = active ? i18n::Tr("cli.status.active_val") : i18n::Tr("cli.status.inactive_val");
        std::wstring privStr  = s->serviceElevated ? i18n::Tr("cli.status.priv_admin") : i18n::Tr("cli.status.priv_user");
        std::wstring pName    = PresetToName(static_cast<SaeotPreset>(s->config.preset));
        std::wstring mName    = RenderModeToName(static_cast<SaeotRenderMode>(s->config.renderMode));
        std::wstring hName    = HintingModeToName(static_cast<SaeotHintingMode>(s->config.hintingMode));
        std::wstring lName    = LcdFilterModeToName(static_cast<SaeotLcdFilterMode>(s->config.lcdFilterMode));
        std::wstring tbStr    = s->config.enableTitlebarEmoji ? i18n::Tr("cli.status.tb_on") : i18n::Tr("cli.status.tb_off");
        std::wstring ebdtStr  = s->config.ignoreEmbeddedBitmaps ? i18n::Tr("cli.status.ebdt_on") : i18n::Tr("cli.status.ebdt_off");

        PrintRawW(i18n::TrFmt("cli.status.state", stateStr.c_str()));
        PrintRawW(i18n::TrFmt("cli.status.priv", privStr.c_str(), sh.IsGlobalNamespace() ? L"Global" : L"Local"));
        {
            const DWORD svcPid = (s->servicePid > 0) ? static_cast<DWORD>(s->servicePid) : 0u;
            const SaeotInstallStatus inst = QuerySaeotInstallStatus(svcPid);
            if (inst.hasOfficialInstallRecord && inst.runningFromInstalledPath && (svcPid == 0 || inst.serviceFromInstalledPath)) {
                PrintRawW(i18n::TrFmt("cli.status.install_verified", inst.registeredInstallDir.c_str()));
            } else if (inst.hasOfficialInstallRecord) {
                PrintRawW(i18n::TrFmt("cli.status.install_mismatch", inst.currentExecDir.c_str(), inst.registeredInstallDir.c_str()));
            } else {
                PrintRawW(i18n::TrFmt("cli.status.install_portable", inst.currentExecDir.c_str()));
            }
        }
        PrintRawW(i18n::TrFmt("cli.status.cfg", GetDefaultConfigPath().c_str()));
        PrintRawW(i18n::TrFmt("cli.status.style", pName.c_str()));
        PrintRawW(i18n::TrFmt("cli.status.pixel", mName.c_str(), hName.c_str(), s->config.subpixelPhases, lName.c_str()));
        PrintRawW(i18n::TrFmt("cli.status.titlebar", tbStr.c_str()));
        PrintRawW(i18n::TrFmt("cli.status.ebdt", ebdtStr.c_str()));
        {
            EbdtMirrorSummary ms = InspectSystemEbdtMirrorStatus(false);
            if (ms.totalFonts == 0) {
                PrintRawW(i18n::Tr("cli.status.ebdt_mirror_empty"));
            } else if (active && s->config.ignoreEmbeddedBitmaps != 0) {
                if (ms.AllValid()) {
                    PrintRawW(i18n::TrFmt("cli.status.ebdt_mirror_valid", ms.validCount, ms.totalFonts, s->totalEbdtMirrorRedirects));
                } else {
                    PrintRawW(i18n::TrFmt("cli.status.ebdt_mirror_warn", ms.validCount, ms.totalFonts));
                }
            } else {
                PrintRawW(i18n::TrFmt("cli.status.ebdt_mirror_standby", ms.validCount, ms.totalFonts));
            }
        }
        PrintRawW(i18n::TrFmt("cli.status.procs", s->activeHookedProcesses, s->servicePid, s->trayPid));
        if (s->cigProtectedProcesses > 0) {
            PrintRawW(i18n::TrFmt("cli.status.cig", s->cigProtectedProcesses));
        }
        PrintRawW(i18n::TrFmt("cli.status.stats", s->totalGlyphsRendered, s->totalGdiCalls, s->totalDWriteCalls, s->totalFaultFallbacks));
        PrintRawW(i18n::TrFmt("cli.status.tuning", s->config.stemDarkeningStrength, s->config.gamma, s->config.darkTextContrast, s->config.lightTextContrast));
        {
            std::vector<DiagFailureRecord> recs;
            size_t diskTotal = 0;
            ReadRecentDiagFailures(1, recs, &diskTotal);
            size_t sharedTotal = (s->totalDiagFailures > 0) ? static_cast<size_t>(s->totalDiagFailures) : 0u;
            size_t effectiveTotal = std::max(diskTotal, sharedTotal);
            if (effectiveTotal > 0) {
                std::wstring dProc = !recs.empty() ? recs.front().proc : std::wstring(s->lastDiagProcess);
                std::wstring dEvt  = !recs.empty() ? recs.front().event : std::wstring(s->lastDiagEvent);
                PrintRawW(i18n::TrFmt("cli.status.diag_alert", effectiveTotal,
                    dProc.empty() ? L"unknown" : dProc.c_str(),
                    dEvt.empty() ? L"failure" : dEvt.c_str()));
            } else {
                PrintRawW(i18n::TrFmt("cli.status.diag_ok", GetSaeotDiagLogPath().c_str()));
            }
        }
        return 0;
    }

    if (cmd == L"on" || cmd == L"enable" || cmd == L"start") {
        SaveEnabledStateToIni(true);
        SharedControlHandle sh;
        bool running = sh.OpenExisting(false) && IsDaemonAlive(sh);
        if (!running) {
            StartDaemons(false);
            for (int i = 0; i < 15; ++i) {
                Sleep(80);
                if (sh.OpenExisting(false) && IsDaemonAlive(sh)) {
                    running = true;
                    break;
                }
            }
        }
        if (sh.IsValid() && !sh.IsReadOnly()) {
            StartupWatchdog wd;
            wd.Reset();
            sh.SetEnabled(true);
            NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(sh.Get()->config);
        } else {
            NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing();
        }
        BroadcastSystemFontRefresh();

        PrintRawW(i18n::Tr("cli.msg.on"));
        PrintRawW(i18n::Tr("cli.msg.terms_hint"));
        if (!elevated && (!sh.IsValid() || sh.Get()->serviceElevated == 0)) {
            PrintRawW(i18n::Tr("cli.msg.on_user_warn"));
        }
        return 0;
    }

    if (cmd == L"off" || cmd == L"disable") {
        SaveEnabledStateToIni(false);
        SharedControlHandle sh;
        if (sh.OpenExisting(false) && !sh.IsReadOnly()) {
            sh.SetEnabled(false);
        }
        NativeRegistryGuard::RestoreNativeWindowsSettings();
        BroadcastSystemFontRefresh();
        PrintRawW(i18n::Tr("cli.msg.off"));
        return 0;
    }

    if (cmd == L"stop" || cmd == L"emergency-stop") {
        SaveEnabledStateToIni(false);
        SharedControlHandle sh;
        if (sh.OpenExisting(false) && !sh.IsReadOnly()) {
            sh.TriggerEmergencyKill();
        }
        StopRunningDaemons();
        NativeRegistryGuard::RestoreNativeWindowsSettings();
        BroadcastSystemFontRefresh();
        PrintRawW(i18n::Tr("cli.msg.stop"));
        return 0;
    }

    if (cmd == L"reset" || cmd == L"defaults") {
        SaeotConfig def = ResetConfigToDefaults(true);
        SharedControlHandle sh;
        if (sh.OpenExisting(false) && !sh.IsReadOnly()) {
            sh.UpdateConfig(def);
            if (sh.IsRenderingActive() && def.forceDisableClearType) {
                NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(def);
            }
        }
        BroadcastSystemFontRefresh();
        PrintRawW(i18n::Tr("cli.msg.reset"));
        return 0;
    }

    if (cmd == L"lang" || cmd == L"language") {
        if (argc < 3) {
            PrintRawW(i18n::TrFmt("cli.status.lang", i18n::GetLanguagePreference().c_str(), i18n::GetActiveLanguageCode().c_str()));
            PrintW(L"  Available: auto");
            for (const auto& l : i18n::GetAvailableLanguages()) {
                PrintW(L" | %s (%s)", l.code.c_str(), l.displayName.c_str());
            }
            PrintW(L"\n");
            return 0;
        }
        std::wstring req = argv[2];
        std::wstring active = i18n::SetLanguage(req);
        SaveLanguageToIni(i18n::GetLanguagePreference());
        SharedControlHandle sh;
        if (sh.OpenExisting(false) && !sh.IsReadOnly()) {
            // Bump generation so open Tray GUI reloads language immediately!
            InterlockedIncrement(&sh.Get()->generation);
        }
        PrintRawW(i18n::TrFmt("cli.msg.lang_ok", i18n::GetLanguagePreference().c_str(), active.c_str()));
        return 0;
    }

    if ((cmd == L"style" || cmd == L"preset") && argc >= 3) {
        std::wstring p = argv[2];
        SaeotPreset preset = kPresetMacOSSequoia;
        if (p == L"sequoia")      preset = kPresetMacOSSequoia;
        else if (p == L"light")   preset = kPresetMacOSLight;
        else if (p == L"strong")  preset = kPresetMacOSStrong;
        else if (p == L"classic") preset = kPresetMacOSClassic;
        else {
            PrintRawW(i18n::TrFmt("cli.msg.style_err", p.c_str()));
            return 1;
        }

        SaeotConfig cur{};
        SaeotGeneralSettings gen{};
        std::vector<std::wstring> excl;
        LoadConfigFromIni(GetDefaultConfigPath(), cur, &excl, &gen);

        SaeotConfig cfg = MakePresetConfig(preset);
        cfg.enableColorEmoji      = cur.enableColorEmoji;
        cfg.enableTitlebarEmoji   = cur.enableTitlebarEmoji;
        cfg.ignoreEmbeddedBitmaps = cur.ignoreEmbeddedBitmaps;
        SaveConfigToIni(GetDefaultConfigPath(), cfg, excl, &gen);
        SharedControlHandle sh;
        if (sh.OpenExisting(false) && !sh.IsReadOnly()) {
            sh.UpdateConfig(cfg);
            if (sh.IsRenderingActive() && cfg.forceDisableClearType) {
                NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(cfg);
            }
        }
        BroadcastSystemFontRefresh();
        PrintRawW(i18n::TrFmt("cli.msg.style_ok", PresetToName(preset).c_str()));
        return 0;
    }

    if ((cmd == L"pixel" || cmd == L"hinting" || cmd == L"subpixel" || cmd == L"lcdfilter") && argc >= 3) {
        std::wstring val = argv[2];
        SaeotConfig cfg = MakePresetConfig(kPresetMacOSSequoia);
        SaeotGeneralSettings gen{};
        std::vector<std::wstring> excl;
        LoadConfigFromIni(GetDefaultConfigPath(), cfg, &excl, &gen);
        SharedControlHandle sh;
        if (sh.OpenExisting(false) && sh.IsValid()) {
            cfg = sh.Get()->config;
        }

        if (cmd == L"pixel") {
            if (val == L"grayscale" || val == L"gray")      cfg.renderMode = kRenderModeMacOSGrayscale;
            else if (val == L"rgb" || val == L"lcd")        cfg.renderMode = kRenderModeMacOSClassicLCD;
            else if (val == L"bgr")                         cfg.renderMode = kRenderModeMacOSClassicLCDBGR;
            else if (val == L"aliased" || val == L"mono")   cfg.renderMode = kRenderModeAliasedMono;
            else {
                PrintRawW(i18n::TrFmt("cli.msg.pixel_err", val.c_str()));
                return 1;
            }
            cfg.preset = kPresetCustom;
            PrintRawW(i18n::TrFmt("cli.msg.pixel_ok", RenderModeToName(static_cast<SaeotRenderMode>(cfg.renderMode)).c_str()));
        } else if (cmd == L"hinting") {
            if (val == L"none" || val == L"off")            cfg.hintingMode = kHintingNone;
            else if (val == L"light")                       cfg.hintingMode = kHintingLight;
            else if (val == L"normal" || val == L"full")    cfg.hintingMode = kHintingNormal;
            else {
                PrintRawW(i18n::TrFmt("cli.msg.hint_err", val.c_str()));
                return 1;
            }
            cfg.preset = kPresetCustom;
            PrintRawW(i18n::TrFmt("cli.msg.hint_ok", HintingModeToName(static_cast<SaeotHintingMode>(cfg.hintingMode)).c_str()));
        } else if (cmd == L"subpixel") {
            if (val == L"1")      cfg.subpixelPhases = 1;
            else if (val == L"2") cfg.subpixelPhases = 2;
            else if (val == L"4") cfg.subpixelPhases = 4;
            else if (val == L"8") cfg.subpixelPhases = 8;
            else {
                PrintRawW(i18n::TrFmt("cli.msg.sub_err", val.c_str()));
                return 1;
            }
            cfg.preset = kPresetCustom;
            PrintRawW(i18n::TrFmt("cli.msg.sub_ok", cfg.subpixelPhases));
        } else if (cmd == L"lcdfilter") {
            if (val == L"light")        cfg.lcdFilterMode = kLcdFilterLight;
            else if (val == L"default") cfg.lcdFilterMode = kLcdFilterDefault;
            else if (val == L"none")    cfg.lcdFilterMode = kLcdFilterNone;
            else {
                PrintRawW(i18n::TrFmt("cli.msg.lcd_err", val.c_str()));
                return 1;
            }
            cfg.preset = kPresetCustom;
            PrintRawW(i18n::TrFmt("cli.msg.lcd_ok", LcdFilterModeToName(static_cast<SaeotLcdFilterMode>(cfg.lcdFilterMode)).c_str()));
        }

        SaveConfigToIni(GetDefaultConfigPath(), cfg, excl, &gen);
        if (sh.IsValid() && !sh.IsReadOnly()) {
            sh.UpdateConfig(cfg);
            if (sh.IsRenderingActive() && cfg.forceDisableClearType) {
                NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(cfg);
            }
        }
        BroadcastSystemFontRefresh();
        return 0;
    }

    if (cmd == L"ebdt" || cmd == L"bitmap") {
        std::wstring sub = (argc >= 3) ? std::wstring(argv[2]) : L"list";
        if (sub == L"list" || sub == L"scan" || sub == L"status" ||
            sub == L"cache" || sub == L"verify" || sub == L"sync" ||
            sub == L"refresh" || sub == L"rebuild") {
            SaeotConfig cur = MakePresetConfig(kPresetMacOSSequoia);
            LoadConfigFromIni(GetDefaultConfigPath(), cur);
            bool daemonActive = false;
            LONG64 mirrorHits = 0;
            SharedControlHandle sh;
            if (sh.OpenExisting(false) && sh.IsValid()) {
                cur = sh.Get()->config;
                daemonActive = sh.IsRenderingActive();
                mirrorHits = sh.Get()->totalEbdtMirrorRedirects;
            } else if (sh.OpenExisting(true) && sh.IsValid()) {
                cur = sh.Get()->config;
                daemonActive = sh.IsRenderingActive();
                mirrorHits = sh.Get()->totalEbdtMirrorRedirects;
            }

            const bool forceRebuild = (sub == L"refresh" || sub == L"rebuild");
            const bool forceCache   = (sub == L"cache" || sub == L"verify" || sub == L"sync" || forceRebuild);
            EbdtMirrorSummary ms = forceRebuild
                ? RebuildSystemEbdtCache()
                : InspectSystemEbdtMirrorStatus(true);
            if (sh.IsValid() && !sh.IsReadOnly()) {
                InterlockedExchange(&sh.Get()->ebdtTotalFonts, static_cast<LONG>(ms.totalFonts));
                InterlockedExchange(&sh.Get()->ebdtCachedMirrors, static_cast<LONG>(ms.validCount));
                if (forceRebuild) {
                    sh.NotifyDisplayChanged();
                }
            }
            if (forceRebuild) {
                BroadcastSystemFontRefresh();
            }

            if (forceCache) {
                PrintRawW(i18n::TrFmt("cli.msg.ebdt_cache_ok", ms.validCount, ms.totalFonts));
            }

            const bool mirrorActive = (cur.ignoreEmbeddedBitmaps != 0);
            std::wstring ebdtStr = mirrorActive ? i18n::Tr("cli.status.ebdt_on") : i18n::Tr("cli.status.ebdt_off");
            PrintRawW(i18n::TrFmt("cli.status.ebdt", ebdtStr.c_str()));

            if (ms.totalFonts == 0) {
                PrintRawW(i18n::Tr("cli.status.ebdt_mirror_empty"));
            } else if (mirrorActive) {
                if (ms.AllValid()) {
                    PrintRawW(i18n::TrFmt("cli.status.ebdt_mirror_valid", ms.validCount, ms.totalFonts, mirrorHits));
                } else {
                    PrintRawW(i18n::TrFmt("cli.status.ebdt_mirror_warn", ms.validCount, ms.totalFonts));
                }
            } else {
                PrintRawW(i18n::TrFmt("cli.status.ebdt_mirror_standby", ms.validCount, ms.totalFonts));
            }
            (void)daemonActive;

            PrintRawW(i18n::TrFmt("cli.msg.ebdt_list_hdr", ms.totalFonts, ms.validCount, ms.totalFonts));
            if (ms.fonts.empty()) {
                PrintRawW(i18n::Tr("cli.msg.ebdt_list_empty"));
            } else {
                for (const auto& f : ms.fonts) {
                    std::wstring badge;
                    if (!f.mirrorValid) {
                        badge = i18n::Tr("gui.ebdt.row_invalid");
                    } else if (mirrorActive) {
                        badge = i18n::Tr("gui.ebdt.row_active");
                    } else {
                        badge = i18n::Tr("gui.ebdt.row_standby");
                    }
                    std::wstring mirrorLeaf = f.mirrorPath;
                    size_t sl = mirrorLeaf.find_last_of(L"\\/");
                    if (sl != std::wstring::npos) mirrorLeaf = mirrorLeaf.substr(sl + 1);

                    PrintW(L"  %s %-18s (%u face%s, %s%s) -> %s\n",
                        badge.c_str(),
                        f.fileName.c_str(),
                        f.subFaceCount,
                        f.subFaceCount > 1 ? L"s" : L"",
                        f.hasEbdt ? L"EBDT" : L"",
                        (f.hasEbdt && f.hasEblc) ? L"+EBLC" : (f.hasEblc ? L"EBLC" : L""),
                        mirrorLeaf.empty() ? L"-" : mirrorLeaf.c_str());
                }
                PrintRawW(L"\n");
            }
            return 0;
        }

        std::wstring val = sub;
        SaeotConfig cfg = MakePresetConfig(kPresetMacOSSequoia);
        SaeotGeneralSettings gen{};
        std::vector<std::wstring> excl;
        LoadConfigFromIni(GetDefaultConfigPath(), cfg, &excl, &gen);
        SharedControlHandle sh;
        if (sh.OpenExisting(false) && sh.IsValid()) {
            cfg = sh.Get()->config;
        }

        if (val == L"on" || val == L"ignore" || val == L"1" || val == L"true") {
            cfg.ignoreEmbeddedBitmaps = 1u;
            EbdtMirrorSummary ms = InspectSystemEbdtMirrorStatus(true);
            if (sh.IsValid() && !sh.IsReadOnly()) {
                InterlockedExchange(&sh.Get()->ebdtTotalFonts, static_cast<LONG>(ms.totalFonts));
                InterlockedExchange(&sh.Get()->ebdtCachedMirrors, static_cast<LONG>(ms.validCount));
            }
            PrintRawW(i18n::Tr("cli.msg.ebdt_ok_on"));
            if (ms.totalFonts > 0) {
                LONG64 hits = sh.IsValid() ? sh.Get()->totalEbdtMirrorRedirects : 0LL;
                PrintRawW(ms.AllValid()
                    ? i18n::TrFmt("cli.status.ebdt_mirror_valid", ms.validCount, ms.totalFonts, hits)
                    : i18n::TrFmt("cli.status.ebdt_mirror_warn", ms.validCount, ms.totalFonts));
            }
        } else if (val == L"off" || val == L"use" || val == L"0" || val == L"false") {
            cfg.ignoreEmbeddedBitmaps = 0u;
            EbdtMirrorSummary ms = InspectSystemEbdtMirrorStatus(false);
            PrintRawW(i18n::Tr("cli.msg.ebdt_ok_off"));
            if (ms.totalFonts > 0) {
                PrintRawW(i18n::TrFmt("cli.status.ebdt_mirror_standby", ms.validCount, ms.totalFonts));
            }
        } else {
            PrintRawW(i18n::TrFmt("cli.msg.ebdt_err", val.c_str()));
            return 1;
        }

        SaveConfigToIni(GetDefaultConfigPath(), cfg, excl, &gen);
        if (sh.IsValid() && !sh.IsReadOnly()) {
            sh.UpdateConfig(cfg);
        }
        BroadcastSystemFontRefresh();
        return 0;
    }

    if (cmd == L"gui" || cmd == L"preview") {
        StartDaemons(true);
        return 0;
    }

    if (cmd == L"install") {
        if (!elevated) {
            PrintRawW(i18n::Tr("cli.msg.install_user"));
        }

        std::wstring dir = GetExecutableDirectory();
        const wchar_t* hookDlls[] = { L"\\saeot_hook64.dll", L"\\saeot_hook32.dll", L"\\saeot_hookarm64.dll" };
        for (const wchar_t* d : hookDlls) {
            std::wstring p = dir + d;
            if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) {
                GrantAppContainerReadExecuteAcl(p);
            }
        }
        std::wstring svc  = dir + L"\\saeot_svc.exe";
        std::wstring tray = dir + L"\\saeot_tray.exe";

        NativeRegistryGuard::BackupNativeSettingsIfNeeded();
        WarmupSystemEbdtCache();

        // Preserve any existing user settings; only write defaults on first install!
        SaeotConfig cfg = MakePresetConfig(kPresetMacOSSequoia);
        SaeotGeneralSettings gen{};
        std::vector<std::wstring> excl;
        if (!LoadConfigFromIni(GetDefaultConfigPath(), cfg, &excl, &gen)) {
            SaveConfigToIni(GetDefaultConfigPath(), cfg, excl, &gen);
        }

        // Remove any legacy WinFont scheduled tasks/Run keys cleanly
        RunHiddenCommand(L"schtasks /Delete /F /TN \"WinFont\\WinFontService\"");
        RunHiddenCommand(L"schtasks /Delete /F /TN \"WinFont\\WinFontTray\"");

        std::wstring taskSvcCmd  = L"schtasks /Create /F /TN \"saeot\\SaeotService\" /TR \"\\\"" + svc + L"\\\" --daemon\" /SC ONLOGON /RL HIGHEST";
        std::wstring taskTrayCmd = L"schtasks /Create /F /TN \"saeot\\SaeotTray\" /TR \"\\\"" + tray + L"\\\"\" /SC ONLOGON";

        bool okSvc  = elevated && RunHiddenCommand(taskSvcCmd);
        bool okTray = elevated && RunHiddenCommand(taskTrayCmd);

        if (okSvc) {
            HKEY hRun = nullptr;
            if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_WRITE, &hRun) == ERROR_SUCCESS) {
                RegDeleteValueW(hRun, L"WinFontService");
                RegDeleteValueW(hRun, L"WinFontTray");
                RegDeleteValueW(hRun, L"SaeotService");
                RegDeleteValueW(hRun, L"SaeotTray");
                RegCloseKey(hRun);
            }
            PrintRawW(i18n::TrFmt("cli.msg.install_admin", okSvc ? 1 : 0, okTray ? 1 : 0));
        } else {
            HKEY hRun = nullptr;
            if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_WRITE, &hRun) == ERROR_SUCCESS) {
                RegDeleteValueW(hRun, L"WinFontService");
                RegDeleteValueW(hRun, L"WinFontTray");
                std::wstring svcVal  = L"\"" + svc + L"\" --daemon";
                std::wstring trayVal = L"\"" + tray + L"\"";
                RegSetValueExW(hRun, L"SaeotService", 0, REG_SZ,
                    reinterpret_cast<const BYTE*>(svcVal.c_str()), static_cast<DWORD>((svcVal.size() + 1) * sizeof(wchar_t)));
                RegSetValueExW(hRun, L"SaeotTray", 0, REG_SZ,
                    reinterpret_cast<const BYTE*>(trayVal.c_str()), static_cast<DWORD>((trayVal.size() + 1) * sizeof(wchar_t)));
                RegCloseKey(hRun);
                PrintRawW(i18n::Tr("cli.msg.install_hkcu"));
            }
        }

        StopRunningDaemons();
        StartDaemons(false);
        PrintRawW(i18n::Tr("cli.msg.install_done"));
        PrintRawW(i18n::Tr("cli.msg.terms_hint"));
        return 0;
    }

    if (cmd == L"diagnose" || cmd == L"inspect" || cmd == L"apps") {
        std::wstring filterLower;
        if (argc >= 3) {
            filterLower = argv[2];
            std::transform(filterLower.begin(), filterLower.end(), filterLower.begin(), [](wchar_t c) {
                return static_cast<wchar_t>(std::towlower(c));
            });
        }

        SaeotConfig cfg{};
        std::vector<std::wstring> userExclusions;
        LoadConfigFromIni(GetDefaultConfigPath(), cfg, &userExclusions);

        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap == INVALID_HANDLE_VALUE) {
            PrintW(L"[ERROR] Failed to enumerate processes.\n");
            return 1;
        }

        PrintW(L"\n[saeot Process & Font-Engine Diagnostics]\n");
        PrintW(L"  %-7s %-26s %-6s %-5s %-15s %s\n", L"PID", L"Process", L"Arch", L"Sub", L"Hook Status", L"Detected Font / UI Engines");
        PrintW(L"  ----------------------------------------------------------------------------------------------------\n");

        int shown = 0, hooked = 0, cigCount = 0;
        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(pe);
        if (Process32FirstW(snap, &pe)) {
            do {
                DWORD pid = pe.th32ProcessID;
                if (pid <= 4) continue;
                DWORD sess = 0;
                if (!ProcessIdToSessionId(pid, &sess) || sess == 0) continue;

                std::wstring name(pe.szExeFile);
                std::wstring nameLow = name;
                std::transform(nameLow.begin(), nameLow.end(), nameLow.begin(), [](wchar_t c) {
                    return static_cast<wchar_t>(std::towlower(c));
                });
                if (!filterLower.empty() && nameLow.find(filterLower) == std::wstring::npos &&
                    std::to_wstring(pid) != filterLower) {
                    continue;
                }

                std::wstring fullPath;
                if (!GetProcessFullImagePath(pid, fullPath)) continue;

                PeExecInfo peInfo{};
                QueryExecutablePeInfo(fullPath, peInfo);
                uint32_t mods = ClassifyProcessRenderingModules(pid);

                // When unfiltered, show GUI subsystem processes or processes with active font frameworks / saeot hook
                if (filterLower.empty() && !peInfo.IsGuiSubsystem() && !HasGuiOrFontFrameworkFlags(mods) &&
                    (mods & kFontModSaeotHook) == 0) {
                    continue;
                }

                const wchar_t* archStr = L"?";
                if (peInfo.machine == IMAGE_FILE_MACHINE_AMD64) archStr = L"x64";
                else if (peInfo.machine == IMAGE_FILE_MACHINE_I386) archStr = L"x86";
                else if (peInfo.machine == IMAGE_FILE_MACHINE_ARM64) archStr = L"ARM64";

                const wchar_t* subStr = peInfo.IsGuiSubsystem() ? L"GUI" : (peInfo.IsConsoleSubsystem() ? L"CUI" : L"-");

                KernelSandboxBlockReason sbReason = KernelSandboxBlockReason::None;
                if (HANDLE hQ = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
                    sbReason = QueryProcessKernelSandboxBlock(hQ);
                    CloseHandle(hQ);
                }

                const wchar_t* statusStr = L"UNHOOKED";
                if ((mods & kFontModSaeotHook) != 0) {
                    statusStr = L"HOOKED";
                    ++hooked;
                } else if (sbReason == KernelSandboxBlockReason::CodeIntegrity) {
                    statusStr = L"CIG (Avalon)";
                    ++cigCount;
                } else if (sbReason != KernelSandboxBlockReason::None) {
                    statusStr = L"SANDBOX (Lock)";
                } else if (IsProcessExcluded(nameLow, userExclusions)) {
                    statusStr = L"EXCLUDED";
                } else if (IsConsoleHostProcessName(nameLow) && !HasVisibleConsoleWindow(pid)) {
                    statusStr = L"HEADLESS";
                }

                std::wstring engSummary = FormatRenderingModulesSummary(mods);
                PrintW(L"  %-7lu %-26.26s %-6s %-5s %-15s %s\n",
                    pid, name.c_str(), archStr, subStr, statusStr, engSummary.c_str());
                ++shown;
            } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
        PrintW(L"  ----------------------------------------------------------------------------------------------------\n");
        PrintW(L"  Total: %d GUI/font processes shown | %d hooked | %d CIG-protected (Avalon.Graphics)\n\n",
            shown, hooked, cigCount);
        return 0;
    }

    if (cmd == L"uninstall") {
        if (!elevated) {
            PrintRawW(i18n::Tr("cli.msg.uninstall_user"));
        }

        SharedControlHandle sh;
        if (sh.OpenExisting(false) && !sh.IsReadOnly()) {
            sh.TriggerEmergencyKill();
        }
        StopRunningDaemons();

        RunHiddenCommand(L"schtasks /Delete /F /TN \"saeot\\SaeotService\"");
        RunHiddenCommand(L"schtasks /Delete /F /TN \"saeot\\SaeotTray\"");
        RunHiddenCommand(L"schtasks /Delete /F /TN \"WinFont\\WinFontService\"");
        RunHiddenCommand(L"schtasks /Delete /F /TN \"WinFont\\WinFontTray\"");

        HKEY hRun = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_WRITE, &hRun) == ERROR_SUCCESS) {
            RegDeleteValueW(hRun, L"SaeotService");
            RegDeleteValueW(hRun, L"SaeotTray");
            RegDeleteValueW(hRun, L"WinFontService");
            RegDeleteValueW(hRun, L"WinFontTray");
            RegCloseKey(hRun);
        }

        NativeRegistryGuard::RestoreNativeWindowsSettings();
        BroadcastSystemFontRefresh();
        PrintRawW(i18n::Tr("cli.msg.uninstall_done"));
        return 0;
    }

    PrintRawW(i18n::TrFmt("cli.msg.unknown_cmd", cmd.c_str()));
    return 1;
}
