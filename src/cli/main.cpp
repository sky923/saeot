// saeot (새옷) Command-Line Controller & Emergency Recovery Utility
#include "../common/saeot_shared.h"
#include "../common/saeot_config.h"
#include "../common/saeot_font_sub.h"
#include "../common/saeot_process_probe.h"
#include "../common/saeot_safety.h"
#include "../common/saeot_i18n.h"
#include "../common/saeot_diag.h"
#include "../common/saeot_updater.h"
#include "../common/saeot_task_broker.h"
#include "../setup/setup_core.h"

#include <windows.h>
#include <shellapi.h>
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

void PrintCliUpdateBannerIfAvailable(bool forceLive = false) {
    const SaeotUpdateChannel ch = LoadUpdateChannelFromIni();
    UpdateCheckResult res = forceLive
        ? CheckForLatestRelease(ch, 2500)
        : CheckForUpdateCachedOrQuick(ch, 900, 1500);
    if (res.ok && res.updateAvailable && !res.latestTag.empty()) {
        std::wstring chShort = i18n::Tr(ch == kUpdateChannelBeta ? "channel.short.beta" : "channel.short.release");
        std::wstring relKind = i18n::Tr(res.latestIsPreRelease ? "channel.kind.beta" : "channel.kind.release");
        if (res.isChannelSwitch) {
            const bool ko = (i18n::GetActiveLanguageCode() == L"ko");
            PrintW(ko ? L"  ★ [%s 채널] 최신 정식 버전 %s (%s)로 전환 가능 (현재 베타 v%s) — 'saeot_cli upgrade'로 설치\n"
                      : L"  ★ [%s] Switch to latest Release %s (%s) available (installed Beta v%s) — run 'saeot_cli upgrade'\n",
                   chShort.c_str(), res.latestTag.c_str(), relKind.c_str(), kAppVersionW);
        } else {
            PrintRawW(i18n::TrFmt("cli.msg.update_banner",
                chShort.c_str(), res.latestTag.c_str(), relKind.c_str(), kAppVersionW));
        }
    }
}

void PrintUsage() {
    PrintRawW(L"\n========================================================================\n");
    PrintRawW(i18n::TrFmt("cli.banner", kAppVersionW, kAppIsBetaBuild ? L"Beta" : L"Release") + L"\n");
    PrintRawW(L"========================================================================\n");
    PrintPrivilegeBanner();
    PrintCliUpdateBannerIfAvailable(false);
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

bool AnyProcessNameRunning(const wchar_t* const* names, size_t count) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return true; // Conservative fallback
    bool found = false;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            for (size_t i = 0; i < count; ++i) {
                if (_wcsicmp(pe.szExeFile, names[i]) == 0) {
                    found = true;
                    break;
                }
            }
        } while (!found && Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return found;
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

    static constexpr const wchar_t* kSaeotProcs[] = {
        L"saeot_helper32.exe", L"saeot_svc.exe", L"saeot_tray.exe",
        L"winfont_helper32.exe", L"winfont_svc.exe", L"winfont_tray.exe"
    };
    if (!AnyProcessNameRunning(kSaeotProcs, _countof(kSaeotProcs))) {
        return; // Already stopped cleanly — avoid spawning 6 redundant taskkill processes under rapid CLI loops!
    }

    for (const wchar_t* proc : kSaeotProcs) {
        if (AnyProcessNameRunning(&proc, 1)) {
            RunHiddenCommand(std::wstring(L"taskkill /F /IM ") + proc);
        }
    }
}

void StartDaemons(bool openPreview = false, int openPageIdx = 0) {
    std::wstring dir = GetExecutableDirectory();
    std::wstring svcPath  = dir + L"\\saeot_svc.exe";
    std::wstring trayPath = dir + L"\\saeot_tray.exe";
    const bool hasSvc  = (GetFileAttributesW(svcPath.c_str()) != INVALID_FILE_ATTRIBUTES);
    const bool hasTray = (GetFileAttributesW(trayPath.c_str()) != INVALID_FILE_ATTRIBUTES);

    auto launchElevated = [](const std::wstring& exePath, const std::wstring& params, int nShow) -> bool {
        SHELLEXECUTEINFOW sei{};
        sei.cbSize       = sizeof(sei);
        sei.lpVerb       = L"runas";
        sei.lpFile       = exePath.c_str();
        sei.lpParameters = params.empty() ? nullptr : params.c_str();
        sei.nShow        = nShow;
        return ShellExecuteExW(&sei) != FALSE;
    };

    auto launchDetached = [&](const std::wstring& exePath, const std::wstring& params, int nShow) -> bool {
        std::wstring cmd = L"\"" + exePath + L"\"" + (params.empty() ? L"" : (L" " + params));
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, DETACHED_PROCESS, nullptr, nullptr, &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            return true;
        }
        if (GetLastError() == ERROR_ELEVATION_REQUIRED) {
            return launchElevated(exePath, params, nShow);
        }
        return false;
    };

    // 1. Start elevated saeot_svc.exe via pre-registered Task Scheduler broker (\saeot\SaeotService)
    //    with ZERO UAC prompt when officially installed; fall back to CreateProcessW / runas for portable runs.
    if (hasSvc) {
        SharedControlHandle sh;
        const bool svcAlreadyAlive =
            (sh.OpenExisting(true) && sh.IsValid() &&
             sh.Get()->servicePid > 0 && IsProcessAlive(static_cast<DWORD>(sh.Get()->servicePid))) ||
            IsNamedMutexPresent(kMutexSvcInstanceName);
        if (!svcAlreadyAlive) {
            if (!StartRegisteredSaeotServiceTask(svcPath)) {
                launchDetached(svcPath, L"--daemon", SW_HIDE);
            }
            Sleep(250);
        }
    }

    // 2. Start or focus non-elevated saeot_tray.exe (asInvoker -> ZERO UAC prompt!)
    if (hasTray) {
        HWND existingTray = FindWindowW(kTrayWindowClass, nullptr);
        if (!existingTray && IsNamedMutexPresent(kMutexTrayInstanceName)) {
            for (int i = 0; i < 12; ++i) {
                Sleep(50);
                existingTray = FindWindowW(kTrayWindowClass, nullptr);
                if (existingTray) break;
            }
        }
        if (existingTray) {
            if (openPreview) {
                constexpr UINT kWmOpenPreviewFromCli = WM_APP + 117;
                PostMessageW(existingTray, kWmOpenPreviewFromCli, static_cast<WPARAM>(openPageIdx), 0);
            }
        } else if (!IsNamedMutexPresent(kMutexTrayInstanceName)) {
            if (IsCurrentProcessElevated() && !openPreview && StartRegisteredSaeotTrayTask(trayPath)) {
                // Launched cleanly at Medium IL via \saeot\SaeotTray right after elevated install/upgrade!
            } else {
                std::wstring params;
                if (openPreview) {
                    params = (openPageIdx == 1) ? L"--preview --page=fontsub" : L"--preview";
                }
                launchDetached(trayPath, params, SW_SHOWNORMAL);
            }
        }
    }
}

bool IsDaemonAlive(SharedControlHandle& sh) {
    if (!sh.IsValid()) return false;
    LONG pid = sh.Get()->servicePid;
    return pid > 0 && IsProcessAlive(static_cast<DWORD>(pid));
}

bool IsMutatingCliCommand(const std::wstring& cmd, int argc, wchar_t** argv) {
    if (cmd == L"on" || cmd == L"enable" || cmd == L"start" ||
        cmd == L"off" || cmd == L"disable" ||
        cmd == L"stop" || cmd == L"emergency-stop" ||
        cmd == L"reset" || cmd == L"defaults" ||
        cmd == L"ebdt" || cmd == L"bitmap" ||
        cmd == L"gui" || cmd == L"preview" ||
        cmd == L"install" || cmd == L"uninstall") {
        return true;
    }
    if (argc >= 3) {
        if (cmd == L"lang" || cmd == L"language" ||
            cmd == L"theme" || cmd == L"darkmode" || cmd == L"ui-theme" ||
            cmd == L"style" || cmd == L"preset" ||
            cmd == L"pixel" || cmd == L"hinting" || cmd == L"subpixel" || cmd == L"lcdfilter" ||
            cmd == L"chromium-boost" || cmd == L"cjk-boost" || cmd == L"hanja-boost" || cmd == L"hanja" ||
            cmd == L"channel" || cmd == L"update-channel" || cmd == L"ch") {
            return true;
        }
        if ((cmd == L"logs" || cmd == L"diag" || cmd == L"issues" || cmd == L"errors") &&
            (_wcsicmp(argv[2], L"clear") == 0 || _wcsicmp(argv[2], L"reset") == 0)) {
            return true;
        }
        if (cmd == L"fontsub" || cmd == L"font-sub" || cmd == L"font-replace" || cmd == L"replace") {
            const wchar_t* sub = argv[2];
            if (_wcsicmp(sub, L"status") == 0 || _wcsicmp(sub, L"list") == 0 || _wcsicmp(sub, L"show") == 0 ||
                _wcsicmp(sub, L"help") == 0 || _wcsicmp(sub, L"-h") == 0 || _wcsicmp(sub, L"--help") == 0 ||
                _wcsicmp(sub, L"installed") == 0 || _wcsicmp(sub, L"fonts") == 0) {
                return false;
            }
            if (_wcsicmp(sub, L"common") == 0 && argc < 4) {
                return false;
            }
            return true;
        }
    }
    return false;
}

std::vector<std::wstring> SplitFontListArg(const std::wstring& raw) {
    std::vector<std::wstring> out;
    size_t start = 0;
    while (start <= raw.size()) {
        size_t pos = raw.find_first_of(L",;|", start);
        std::wstring tok = (pos == std::wstring::npos)
            ? raw.substr(start)
            : raw.substr(start, pos - start);
        tok = TrimFontName(tok);
        if (!tok.empty()) {
            bool dup = false;
            for (const auto& existing : out) {
                if (_wcsicmp(existing.c_str(), tok.c_str()) == 0) {
                    dup = true;
                    break;
                }
            }
            if (!dup) out.push_back(std::move(tok));
        }
        if (pos == std::wstring::npos) break;
        start = pos + 1;
    }
    return out;
}

bool ParseStrictIndex(const wchar_t* s, size_t& outIdx) {
    if (!s || !*s) return false;
    size_t val = 0;
    for (const wchar_t* p = s; *p; ++p) {
        if (*p < L'0' || *p > L'9') return false;
        val = val * 10u + static_cast<size_t>(*p - L'0');
        if (val > 100000u) return false;
    }
    outIdx = val;
    return true;
}

bool IsClearToken(const wchar_t* s) {
    if (!s || !*s) return true;
    return _wcsicmp(s, L"clear") == 0 || _wcsicmp(s, L"none") == 0 ||
           _wcsicmp(s, L"default") == 0 || _wcsicmp(s, L"reset") == 0 ||
           _wcsicmp(s, L"-") == 0;
}

bool ApplyAndBroadcastFontSub(const FontSubstitutionSettings& fs) {
    if (!SaveFontSubstitutionSettings(fs)) return false;

    SharedControlHandle sh;
    const bool haveShared = sh.OpenExisting(false);
    SaeotConfig cfg = MakePresetConfig(kDefaultPreset);
    SaeotGeneralSettings gen{};
    LoadConfigFromIni(GetDefaultConfigPath(), cfg, nullptr, &gen);
    const bool isSaeotActive = (haveShared && sh.IsRenderingActive()) || gen.enabled;

    LegacySystemFontSyncResult syncRes =
        NativeRegistryGuard::ApplyLegacySystemFontSubstitution(fs, isSaeotActive);

    std::vector<std::wstring> pendingHklmKeys;
    const bool needElevatedHklmSync =
        syncRes.needsAdminForSubstitutes &&
        NativeRegistryGuard::CheckLegacyFontSubstitutesPendingAdmin(fs, isSaeotActive, &pendingHklmKeys);

    if (haveShared && !sh.IsReadOnly()) {
        InterlockedIncrement(&sh.Get()->generation);
    }
    SignalConfigSyncEvent();
    InvalidateRuntimeFontSubstitutionCache();

    if (needElevatedHklmSync && haveShared && sh.Get()->serviceElevated != 0) {
        for (int attempt = 0; attempt < 35; ++attempt) {
            Sleep(40);
            if (!NativeRegistryGuard::CheckLegacyFontSubstitutesPendingAdmin(fs, isSaeotActive, nullptr)) {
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
        wprintf(L"%s", i18n::TrFmt(
            syncRes.restoredToNative ? "cli.fontsub.reboot_restore" : "cli.fontsub.reboot_required",
            areaText.c_str()).c_str());
    }
    if (syncRes.needsAdminForSubstitutes) {
        wprintf(L"%s", i18n::Tr("cli.fontsub.reboot_admin_note").c_str());
    }
    return true;
}

void PrintCliPriorityAdjustments(const std::vector<FontPriorityAdjustment>& adjustments) {
    const std::wstring sysDefLabel = i18n::Tr("gui.fontsub.winui.preview.badge_default");
    for (const auto& adj : adjustments) {
        const size_t ruleNo = adj.ruleIndex + 1u;
        std::wstring line;
        switch (adj.kind) {
            case PriorityAdjustmentKind::TargetRedirectedByCustomRule:
                line = i18n::TrFmt("gui.fontsub.adj.target_redirected",
                    adj.configuredFont.c_str(), ruleNo, adj.effectiveFont.c_str(), adj.effectiveFont.c_str());
                break;
            case PriorityAdjustmentKind::TargetClearedByCustomRule:
                line = i18n::TrFmt("gui.fontsub.adj.target_cleared",
                    adj.configuredFont.c_str(), ruleNo);
                break;
            case PriorityAdjustmentKind::SystemSourceOverriddenByCustom: {
                const std::wstring rt = adj.ruleTargetFont.empty() ? sysDefLabel : adj.ruleTargetFont;
                line = i18n::TrFmt("gui.fontsub.adj.sys_source_override",
                    adj.conflictingSource.c_str(), ruleNo, rt.c_str(), adj.configuredFont.c_str());
                break;
            }
            case PriorityAdjustmentKind::StylePartiallyOverriddenByCustom: {
                const std::wstring rt = adj.ruleTargetFont.empty() ? sysDefLabel : adj.ruleTargetFont;
                line = i18n::TrFmt("gui.fontsub.adj.style_partial_custom",
                    adj.conflictingSource.c_str(), ruleNo, rt.c_str());
                break;
            }
            case PriorityAdjustmentKind::StyleOverriddenByWinUi:
                line = i18n::TrFmt("gui.fontsub.adj.style_overridden_winui",
                    adj.conflictingSource.c_str());
                break;
            default:
                break;
        }
        if (!line.empty()) {
            PrintW(L"      [!] %s\n", line.c_str());
        }
    }
}

void PrintFontSubStatusReport(const FontSubstitutionSettings& fs) {
    const std::wstring onLbl  = i18n::Tr("cli.fontsub.on_label");
    const std::wstring offLbl = i18n::Tr("cli.fontsub.off_label");
    const std::wstring sysDef = i18n::Tr("cli.fontsub.sys_default");
    const std::wstring notInstTarget = i18n::Tr("cli.fontsub.not_installed");
    const std::wstring notInstSrc    = i18n::Tr("cli.fontsub.not_inst_src");
    const FontSubPriorityReport pr   = AnalyzeFontSubstitutionPriorities(fs);

    auto fmtSlotFont = [&](const std::wstring& f) -> std::wstring {
        if (f.empty()) return sysDef;
        return IsFontInstalledOnSystem(f) ? f : (f + notInstTarget);
    };

    PrintRawW(i18n::Tr("cli.fontsub.hdr"));
    PrintRawW(i18n::TrFmt("cli.fontsub.config_path", GetFontSubConfigPath().c_str()));
    PrintRawW(i18n::Tr("cli.fontsub.priority_line"));
    PrintRawW(i18n::TrFmt("cli.fontsub.master_state", fs.enabled ? onLbl.c_str() : offLbl.c_str()));

    PrintRawW(i18n::TrFmt("cli.fontsub.winui_state", fs.winUi.enabled ? onLbl.c_str() : offLbl.c_str()));
    for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
        const auto c = static_cast<WinUiFontComponent>(i);
        PrintW(L"    %-12s: %s\n", WinUiComponentToCliKey(c), fmtSlotFont(fs.winUi.fonts[i]).c_str());
        PrintCliPriorityAdjustments(pr.winUi[i].adjustments);
    }

    PrintRawW(i18n::TrFmt("cli.fontsub.common_state", fs.commonStyleEnabled ? onLbl.c_str() : offLbl.c_str()));
    PrintW(L"    %-12s: %s\n", L"Sans-serif",  fmtSlotFont(fs.sansSerifFont).c_str());
    PrintCliPriorityAdjustments(pr.common[0].adjustments);
    PrintW(L"    %-12s: %s\n", L"Serif",       fmtSlotFont(fs.serifFont).c_str());
    PrintCliPriorityAdjustments(pr.common[1].adjustments);
    PrintW(L"    %-12s: %s\n", L"Fixed-width", fmtSlotFont(fs.fixedWidthFont).c_str());
    PrintCliPriorityAdjustments(pr.common[2].adjustments);

    PrintRawW(i18n::TrFmt("cli.fontsub.rules_hdr", fs.rules.size()));
    if (fs.rules.empty()) {
        PrintRawW(i18n::Tr("cli.fontsub.rules_empty"));
    } else {
        for (size_t i = 0; i < fs.rules.size(); ++i) {
            const auto& r = fs.rules[i];
            std::wstring srcStr;
            if (r.sources.empty()) {
                srcStr = L"(empty)";
            } else {
                const bool multi = (r.sources.size() > 1);
                for (size_t j = 0; j < r.sources.size(); ++j) {
                    if (j > 0) srcStr += L", ";
                    if (multi) srcStr += L"[" + std::to_wstring(j) + L"] ";
                    srcStr += r.sources[j];
                    if (!IsFontInstalledOnSystem(r.sources[j])) srcStr += notInstSrc;
                }
            }
            std::wstring tgtStr = r.target.empty()
                ? sysDef
                : (IsFontInstalledOnSystem(r.target) ? r.target : (r.target + notInstTarget));
            PrintW(L"    #%zu:  %s  ->  %s\n", i, srcStr.c_str(), tgtStr.c_str());
        }
    }
    PrintRawW(L"\n");
}

} // namespace

int RunCliCommand(int argc, wchar_t** argv, bool& outSkipUpdateBanner) {
    outSkipUpdateBanner = false;
    if (argc < 2) {
        PrintUsage();
        outSkipUpdateBanner = true;
        return 0;
    }

    std::wstring cmd = argv[1];
    std::transform(cmd.begin(), cmd.end(), cmd.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
    const bool elevated = IsCurrentProcessElevated();

    // Serialize all mutating CLI commands across concurrent invocations & Tray GUI actions so
    // rapid loops or parallel CLI calls never corrupt saeot.ini, ClearType backup, or daemon state!
    ScopedNamedMutex cliControlLock;
    if (IsMutatingCliCommand(cmd, argc, argv)) {
        if (!cliControlLock.Acquire(kMutexControlName, 15000)) {
            PrintRawW(i18n::Tr("cli.msg.busy"));
            outSkipUpdateBanner = true;
            return 1;
        }
    }

    if (cmd == L"help" || cmd == L"-h" || cmd == L"--help") {
        PrintUsage();
        outSkipUpdateBanner = true;
        return 0;
    }

    if (cmd == L"terms" || cmd == L"eula" || cmd == L"notice" || cmd == L"agreement") {
        const char* titleKey = "terms.title";
        const char* bodyKey  = "terms.body";
        if (argc >= 3) {
            const wchar_t* sub = argv[2];
            if (_wcsicmp(sub, L"release") == 0 || _wcsicmp(sub, L"stable") == 0) {
                titleKey = "terms.release.title";
                bodyKey  = "terms.release.body";
            } else if (_wcsicmp(sub, L"beta") == 0 || _wcsicmp(sub, L"unstable") == 0 ||
                       _wcsicmp(sub, L"dev") == 0 || _wcsicmp(sub, L"develop") == 0) {
                titleKey = "terms.beta.title";
                bodyKey  = "terms.beta.body";
            }
        }
        PrintRawW(L"\n========================================================================\n");
        PrintRawW(L"  " + i18n::Tr(titleKey) + L"\n");
        PrintRawW(L"========================================================================\n\n");
        PrintRawW(i18n::Tr(bodyKey) + L"\n\n");
        return 0;
    }

    if (cmd == L"update" || cmd == L"check-update" || cmd == L"check") {
        outSkipUpdateBanner = true;
        const bool ko = (i18n::GetActiveLanguageCode() == L"ko");
        const SaeotUpdateChannel ch = LoadUpdateChannelFromIni();
        const std::wstring chName = UpdateChannelToName(ch);
        const std::wstring chKey  = UpdateChannelToKey(ch);
        PrintW(ko ? L"\n[새옷 (saeot) 업데이트 확인 · %s (%s)]\n  GitHub Releases에서 최신 버전을 조회하는 중...\n"
                  : L"\n[saeot Update Check · %s (%s)]\n  Checking GitHub Releases for the latest version...\n",
               chName.c_str(), chKey.c_str());

        UpdateCheckResult info = CheckForLatestRelease(ch);
        if (!info.ok) {
            PrintRawW((ko ? L"  [오류] 업데이트 확인 실패: " : L"  [ERROR] Update check failed: ") + info.errorMessage + L"\n\n");
            return 1;
        }

        PrintW(ko ? L"  업데이트 채널: %s (%s)\n" : L"  Channel:      %s (%s)\n",
               chName.c_str(), chKey.c_str());
        PrintW(ko ? L"  현재 버전:    v%s (%s)\n" : L"  Installed:    v%s (%s)\n",
               info.currentVersion.c_str(), GetUpdaterArchTagW());
        if (info.latestTag.empty()) {
            PrintRawW(ko ? L"  최신 버전:    없음 (선택한 채널에 배포된 릴리스가 없습니다)\n"
                         : L"  Latest:       None (no release published on this channel yet)\n");
        } else {
            const std::wstring relKind = i18n::Tr(info.latestIsPreRelease ? "channel.kind.beta" : "channel.kind.release");
            PrintW(ko ? L"  최신 버전:    %s [%s] (%s)\n" : L"  Latest:       %s [%s] (%s)\n",
                   info.latestTag.c_str(), relKind.c_str(), info.publishedAt.c_str());
        }
        if (!info.setupAssetName.empty()) {
            double mb = static_cast<double>(info.setupSizeBytes) / (1024.0 * 1024.0);
            PrintW(ko ? L"  설치 패키지:  %s (%.2f MB)\n" : L"  Package:      %s (%.2f MB)\n",
                   info.setupAssetName.c_str(), mb);
        }
        if (info.updateAvailable) {
            if (info.isChannelSwitch) {
                PrintW(ko ? L"\n  ★ 현재 베타 버전(v%s)을 사용 중입니다. 'saeot_cli upgrade' 명령으로 릴리스 채널의 최신 정식 버전(%s)으로 전환 설치할 수 있습니다.\n"
                          : L"\n  ★ You are running a Beta build (v%s). Run 'saeot_cli upgrade' to install the latest Release (%s).\n",
                       info.currentVersion.c_str(), info.latestTag.c_str());
            } else {
                PrintRawW(ko ? L"\n  ★ 새 버전이 있습니다! 'saeot_cli upgrade' 명령으로 바로 업그레이드할 수 있습니다.\n"
                             : L"\n  ★ A newer version is available! Run 'saeot_cli upgrade' to upgrade now.\n");
            }
            if (!info.releaseUrl.empty()) {
                PrintW(L"  URL: %s\n", info.releaseUrl.c_str());
            }
            PrintRawW(L"\n");
        } else {
            PrintRawW(ko ? L"\n  ✓ 선택한 채널의 최신 버전을 사용 중입니다.\n\n"
                         : L"\n  ✓ You are already running the latest version on this channel.\n\n");
        }
        return 0;
    }

    if (cmd == L"upgrade") {
        outSkipUpdateBanner = true;
        const bool ko = (i18n::GetActiveLanguageCode() == L"ko");
        const SaeotUpdateChannel ch = LoadUpdateChannelFromIni();
        const std::wstring chName = UpdateChannelToName(ch);
        const std::wstring chKey  = UpdateChannelToKey(ch);
        bool autoYes = false;
        bool checkOnly = false;
        for (int i = 2; i < argc; ++i) {
            std::wstring a = argv[i];
            if (_wcsicmp(a.c_str(), L"-y") == 0 || _wcsicmp(a.c_str(), L"--yes") == 0 ||
                _wcsicmp(a.c_str(), L"/s") == 0 || _wcsicmp(a.c_str(), L"--silent") == 0) {
                autoYes = true;
            } else if (_wcsicmp(a.c_str(), L"--check") == 0 || _wcsicmp(a.c_str(), L"--check-only") == 0) {
                checkOnly = true;
            }
        }

        // Reject duplicate concurrent upgrades (e.g. repeated CLI upgrade or Tray + CLI upgrade simultaneously)
        ScopedNamedMutex upgradeLock;
        if (!checkOnly) {
            if (!upgradeLock.TryAcquire(kMutexUpgradeOpName) || IsNamedMutexPresent(kMutexSetupInstanceName)) {
                PrintRawW(i18n::Tr("cli.msg.upgrade_busy"));
                return 1;
            }
        }

        PrintW(ko ? L"\n[새옷 (saeot) 업그레이드 · %s (%s)]\n  GitHub Releases에서 최신 버전을 확인하는 중...\n"
                  : L"\n[saeot Upgrade · %s (%s)]\n  Checking GitHub Releases for a newer version...\n",
               chName.c_str(), chKey.c_str());

        UpdateCheckResult info = CheckForLatestRelease(ch);
        if (!info.ok) {
            PrintRawW((ko ? L"  [오류] 업데이트 확인 실패: " : L"  [ERROR] Update check failed: ") + info.errorMessage + L"\n\n");
            return 1;
        }

        PrintW(ko ? L"  업데이트 채널: %s (%s)\n" : L"  Channel:      %s (%s)\n",
               chName.c_str(), chKey.c_str());
        PrintW(ko ? L"  현재 버전:    v%s (%s)\n" : L"  Installed:    v%s (%s)\n",
               info.currentVersion.c_str(), GetUpdaterArchTagW());
        if (info.latestTag.empty()) {
            PrintRawW(ko ? L"  최신 버전:    없음 (선택한 채널에 배포된 릴리스가 없습니다)\n"
                         : L"  Latest:       None (no release published on this channel yet)\n");
        } else {
            const std::wstring relKind = i18n::Tr(info.latestIsPreRelease ? "channel.kind.beta" : "channel.kind.release");
            PrintW(ko ? L"  최신 버전:    %s [%s] (%s)\n" : L"  Latest:       %s [%s] (%s)\n",
                   info.latestTag.c_str(), relKind.c_str(), info.publishedAt.c_str());
        }

        if (!info.updateAvailable) {
            PrintRawW(ko ? L"\n  ✓ 이미 선택한 채널의 최신 버전을 사용 중입니다.\n\n"
                         : L"\n  ✓ Already running the latest version on this channel.\n\n");
            return 0;
        }
        if (info.setupDownloadUrl.empty()) {
            PrintRawW(ko ? L"\n  [오류] 현재 아키텍처에 맞는 설치 패키지(*-setup.exe)를 찾을 수 없습니다.\n\n"
                         : L"\n  [ERROR] No matching installer package (*-setup.exe) found for this architecture.\n\n");
            return 1;
        }

        double mb = static_cast<double>(info.setupSizeBytes) / (1024.0 * 1024.0);
        PrintW(ko ? L"  패키지:       %s (%.2f MB)\n" : L"  Package:      %s (%.2f MB)\n",
               info.setupAssetName.c_str(), mb);

        if (checkOnly) {
            PrintRawW(ko ? L"\n  (--check-only 모드: 다운로드를 건너뜁니다.)\n\n"
                         : L"\n  (--check-only mode: skipping download.)\n\n");
            return 0;
        }

        if (!autoYes) {
            if (info.isChannelSwitch) {
                PrintW(ko ? L"\n  현재 베타 버전(v%s)에서 최신 정식 버전(%s)으로 전환 설치하시겠습니까? (정식 버전 사용자 약관 자동 동의) [Y/n]: "
                          : L"\n  Switch from Beta (v%s) to the latest Release (%s)? (Release Version User Terms auto-accepted) [Y/n]: ",
                       info.currentVersion.c_str(), info.latestTag.c_str());
            } else if (info.latestIsPreRelease) {
                PrintRawW(ko ? L"\n  업그레이드를 진행하시겠습니까? (베타 버전 사용자 약관 자동 동의) [Y/n]: "
                             : L"\n  Proceed with upgrade? (Beta Version User Terms auto-accepted) [Y/n]: ");
            } else {
                PrintRawW(ko ? L"\n  업그레이드를 진행하시겠습니까? (정식 버전 사용자 약관 자동 동의) [Y/n]: "
                             : L"\n  Proceed with upgrade? (Release Version User Terms auto-accepted) [Y/n]: ");
            }
            wchar_t ansBuf[16]{};
            if (fgetws(ansBuf, _countof(ansBuf), stdin)) {
                wchar_t c = towlower(ansBuf[0]);
                if (c == L'n') {
                    PrintRawW(ko ? L"  업그레이드가 취소되었습니다.\n\n" : L"  Upgrade cancelled.\n\n");
                    return 0;
                }
            }
        }

        // Snapshot all currently hooked non-saeot processes BEFORE upgrading
        const auto preHooked = EnumerateHookedProcesses();

        int lastPct = -1;
        std::wstring localSetupPath, dlErr;
        PrintRawW(ko ? L"  설치 패키지 다운로드 및 SHA-256 무결성 검증 중...\n"
                     : L"  Downloading installer package & verifying SHA-256 checksum...\n");
        bool dlOk = DownloadAndVerifyUpgradeInstaller(info, localSetupPath, dlErr,
            [&](uint64_t got, uint64_t total) {
                uint64_t denom = (total > 0) ? total : info.setupSizeBytes;
                int pct = (denom > 0) ? static_cast<int>(std::min<uint64_t>(100ULL, (got * 100ULL) / denom)) : 0;
                if (pct != lastPct && (pct == 100 || pct - lastPct >= 10)) {
                    lastPct = pct;
                    PrintW(L"\r  Progress: %3d%% (%llu KB)", pct, static_cast<unsigned long long>(got / 1024ULL));
                }
            });
        PrintRawW(L"\n");
        if (!dlOk) {
            PrintRawW((ko ? L"  [오류] 다운로드/검증 실패: " : L"  [ERROR] Download/verification failed: ") + dlErr + L"\n\n");
            return 1;
        }
        PrintRawW(ko ? L"  ✓ 다운로드 및 SHA-256 검증 완료. 관리자 설치기를 실행합니다...\n"
                     : L"  ✓ Download & SHA-256 verification passed. Launching administrator installer...\n");

        const SaeotInstallStatus instSt = QuerySaeotInstallStatus(0);
        const std::wstring targetDir = instSt.hasOfficialInstallRecord
            ? instSt.registeredInstallDir
            : GetDefaultOfficialInstallDir();

        DWORD setupExit = 1;
        std::wstring launchErr;
        if (!LaunchUpgradeInstallerElevated(localSetupPath, targetDir, /*cliMode=*/true, /*waitForExit=*/true, &setupExit, launchErr)) {
            PrintRawW((ko ? L"  [오류] 설치기 실행 실패: " : L"  [ERROR] Failed to launch installer: ") + launchErr + L"\n\n");
            return 1;
        }
        if (setupExit != 0) {
            PrintW(ko ? L"  [오류] 설치기가 오류 코드 %lu로 종료되었습니다.\n\n"
                      : L"  [ERROR] Installer exited with code %lu.\n\n", setupExit);
            return 1;
        }

        ClearCachedUpdateCheck();
        PrintW(ko ? L"\n  ✓ 새옷 (saeot) %s 업그레이드가 완료되었습니다! (%s)\n"
                  : L"\n  ✓ saeot upgraded cleanly to %s! (%s)\n",
               info.latestTag.c_str(), targetDir.c_str());

        const auto needRestart = FilterStillRunningHookedProcesses(preHooked);
        if (needRestart.empty()) {
            PrintRawW(ko ? L"\n  [재시작 필요 프로세스] 없음 — 모든 구성 요소가 즉시 최신 버전으로 동작 중입니다.\n\n"
                         : L"\n  [Processes Requiring Restart] None — all components are running the latest version.\n\n");
        } else {
            PrintW(ko ? L"\n  [재시작이 필요한 프로세스 목록 (%zu개)]\n"
                      : L"\n  [Processes Requiring Restart (%zu)]\n", needRestart.size());
            PrintRawW(ko ? L"  아래 실행 중인 앱들은 업그레이드 이전 훅 DLL을 사용 중입니다. 재시작 시 새 버전이 적용됩니다.\n"
                         : L"  The running apps below still use the previous hook DLL. Restart them to load the new version.\n");
            PrintRawW(L"  ------------------------------------------------------------------------------------\n");
            PrintW(L"  %-7s %-28s %-6s %s\n", L"PID", L"Process", L"Arch", L"Window Title");
            PrintRawW(L"  ------------------------------------------------------------------------------------\n");
            for (const auto& p : needRestart) {
                PrintW(L"  %-7lu %-28.28s %-6s %s\n",
                       p.pid, p.procName.c_str(), p.arch.c_str(),
                       p.windowTitle.empty() ? L"-" : p.windowTitle.c_str());
            }
            PrintRawW(L"  ------------------------------------------------------------------------------------\n\n");
        }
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
        {
            std::wstring themePref = LoadUiThemeFromIni();
            std::wstring themeName = UiThemeToName(themePref);
            bool effDark = ResolveEffectiveUiDarkMode(themePref, false);
            std::wstring activeLabel = effDark ? i18n::Tr("theme.short.dark") : i18n::Tr("theme.short.light");
            PrintRawW(i18n::TrFmt("cli.status.theme", themeName.c_str(), activeLabel.c_str()));
        }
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
                const SaeotChromiumBoostMode savedBoost = LoadChromiumBoostModeFromIni();
                PrintRawW(i18n::TrFmt("cli.status.chromium_boost",
                    ChromiumBoostModeToName(savedBoost).c_str(),
                    ChromiumBoostModeToKey(savedBoost).c_str()));
            }
            {
                const SaeotUpdateChannel savedCh = LoadUpdateChannelFromIni();
                PrintRawW(i18n::TrFmt("cli.status.channel",
                    UpdateChannelToName(savedCh).c_str(),
                    UpdateChannelToKey(savedCh).c_str()));
            }
            {
                FontSubstitutionSettings fs{};
                LoadFontSubstitutionSettings(fs);
                if (fs.enabled) {
                    const std::wstring cStr = fs.commonStyleEnabled ? i18n::Tr("gui.toggle.on") : i18n::Tr("gui.toggle.off");
                    PrintRawW(i18n::TrFmt("cli.status.fontsub_on", cStr.c_str(), fs.rules.size()));
                } else {
                    PrintRawW(i18n::TrFmt("cli.status.fontsub_off", fs.rules.size()));
                }
            }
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
            const SaeotChromiumBoostMode curBoost = sh.GetChromiumBoostMode();
            PrintRawW(i18n::TrFmt("cli.status.chromium_boost",
                ChromiumBoostModeToName(curBoost).c_str(),
                ChromiumBoostModeToKey(curBoost).c_str()));
            const SaeotUpdateChannel curCh = LoadUpdateChannelFromIni();
            PrintRawW(i18n::TrFmt("cli.status.channel",
                UpdateChannelToName(curCh).c_str(),
                UpdateChannelToKey(curCh).c_str()));
            {
                FontSubstitutionSettings fs{};
                LoadFontSubstitutionSettings(fs);
                if (fs.enabled) {
                    const std::wstring cStr = fs.commonStyleEnabled ? i18n::Tr("gui.toggle.on") : i18n::Tr("gui.toggle.off");
                    PrintRawW(i18n::TrFmt("cli.status.fontsub_on", cStr.c_str(), fs.rules.size()));
                } else {
                    PrintRawW(i18n::TrFmt("cli.status.fontsub_off", fs.rules.size()));
                }
            }
            const uint32_t curTier = ComputeHanjaBoostTier(s->config, curBoost);
            EbdtMirrorSummary ms = InspectSystemEbdtMirrorStatus(false, curTier);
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
            for (int i = 0; i < 25; ++i) {
                Sleep(100);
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
            NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(sh.Get()->config, sh.GetChromiumBoostMode());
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
        outSkipUpdateBanner = true;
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
            sh.SetChromiumBoostMode(kChromiumBoostOff);
            if (sh.IsRenderingActive() && def.forceDisableClearType) {
                NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(def, kChromiumBoostOff);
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

    if (cmd == L"theme" || cmd == L"darkmode" || cmd == L"ui-theme") {
        if (argc < 3) {
            std::wstring curPref = LoadUiThemeFromIni();
            std::wstring curName = UiThemeToName(curPref);
            bool effDark = ResolveEffectiveUiDarkMode(curPref, false);
            std::wstring activeLabel = effDark ? i18n::Tr("theme.short.dark") : i18n::Tr("theme.short.light");
            PrintRawW(i18n::TrFmt("cli.status.theme", curName.c_str(), activeLabel.c_str()));
            PrintW(L"  Available: auto (system) | light | dark\n");
            return 0;
        }
        std::wstring req = argv[2];
        std::wstring norm = NormalizeUiThemePreference(req);
        if (norm.empty()) {
            PrintRawW(i18n::TrFmt("cli.msg.theme_err", req.c_str()));
            return 1;
        }
        SaveUiThemeToIni(norm);
        SharedControlHandle sh;
        if (sh.OpenExisting(false) && !sh.IsReadOnly()) {
            InterlockedIncrement(&sh.Get()->generation);
        }
        if (HWND trayWnd = FindWindowW(kTrayWindowClass, nullptr)) {
            constexpr UINT kWmSyncUiTheme = WM_APP + 115;
            PostMessageW(trayWnd, kWmSyncUiTheme, 0, 0);
        }
        bool effDark = ResolveEffectiveUiDarkMode(norm, false);
        std::wstring activeLabel = effDark ? i18n::Tr("theme.short.dark") : i18n::Tr("theme.short.light");
        PrintRawW(i18n::TrFmt("cli.msg.theme_ok", UiThemeToName(norm).c_str(), activeLabel.c_str()));
        return 0;
    }

    if ((cmd == L"style" || cmd == L"preset") && argc >= 3) {
        std::wstring p = argv[2];
        std::transform(p.begin(), p.end(), p.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
        SaeotPreset preset = kDefaultPreset;
        if (p == L"classic-grayscale" || p == L"classic-gray" || p == L"classic_grayscale" || p == L"classicgray") {
            preset = kPresetMacOSClassicGrayscale;
        } else if (p == L"sequoia") preset = kPresetMacOSSequoia;
        else if (p == L"light")     preset = kPresetMacOSLight;
        else if (p == L"strong")    preset = kPresetMacOSStrong;
        else if (p == L"classic")   preset = kPresetMacOSClassic;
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
                NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(cfg, sh.GetChromiumBoostMode());
            }
        }
        BroadcastSystemFontRefresh();
        PrintRawW(i18n::TrFmt("cli.msg.style_ok", PresetToName(preset).c_str()));
        return 0;
    }

    if ((cmd == L"pixel" || cmd == L"hinting" || cmd == L"subpixel" || cmd == L"lcdfilter") && argc >= 3) {
        std::wstring val = argv[2];
        SaeotConfig cfg = MakePresetConfig(kDefaultPreset);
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
                NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(cfg, sh.GetChromiumBoostMode());
            }
        }
        BroadcastSystemFontRefresh();
        return 0;
    }

    if (cmd == L"chromium-boost" || cmd == L"cjk-boost" || cmd == L"hanja-boost" || cmd == L"hanja") {
        if (argc < 3) {
            SaeotChromiumBoostMode curMode = LoadChromiumBoostModeFromIni();
            SharedControlHandle sh;
            if (sh.OpenExisting(true) && sh.IsValid()) {
                curMode = sh.GetChromiumBoostMode();
            }
            PrintRawW(i18n::TrFmt("cli.status.chromium_boost",
                ChromiumBoostModeToName(curMode).c_str(),
                ChromiumBoostModeToKey(curMode).c_str()));
            PrintW(L"  Available: off (balanced default) | hanja (Hanja only) | all (global Chromium gamma)\n");
            return 0;
        }
        std::wstring req = argv[2];
        SaeotChromiumBoostMode mode = kChromiumBoostOff;
        if (!ParseChromiumBoostMode(req, mode)) {
            PrintRawW(i18n::TrFmt("cli.msg.chromium_boost_err", req.c_str()));
            return 1;
        }
        SaveChromiumBoostModeToIni(mode);
        SharedControlHandle sh;
        if (sh.OpenExisting(false) && !sh.IsReadOnly()) {
            sh.SetChromiumBoostMode(mode);
            if (sh.IsRenderingActive() && sh.Get()->config.forceDisableClearType) {
                NativeRegistryGuard::ApplyMacOSFriendlyDesktopSmoothing(sh.Get()->config, mode);
            }
        }
        BroadcastSystemFontRefresh();
        PrintRawW(i18n::TrFmt("cli.msg.chromium_boost_ok",
            ChromiumBoostModeToName(mode).c_str(),
            ChromiumBoostModeToKey(mode).c_str()));
        return 0;
    }

    if (cmd == L"channel" || cmd == L"update-channel" || cmd == L"ch") {
        if (argc < 3) {
            const SaeotUpdateChannel curCh = LoadUpdateChannelFromIni();
            PrintRawW(i18n::TrFmt("cli.status.channel",
                UpdateChannelToName(curCh).c_str(),
                UpdateChannelToKey(curCh).c_str()));
            {
                FontSubstitutionSettings fs{};
                LoadFontSubstitutionSettings(fs);
                if (fs.enabled) {
                    const std::wstring cStr = fs.commonStyleEnabled ? i18n::Tr("gui.toggle.on") : i18n::Tr("gui.toggle.off");
                    PrintRawW(i18n::TrFmt("cli.status.fontsub_on", cStr.c_str(), fs.rules.size()));
                } else {
                    PrintRawW(i18n::TrFmt("cli.status.fontsub_off", fs.rules.size()));
                }
            }
            PrintW(L"  Available: release (stable only, default) | beta (latest across release & beta)\n");
            return 0;
        }
        std::wstring req = argv[2];
        SaeotUpdateChannel ch = kUpdateChannelRelease;
        if (!ParseUpdateChannel(req, ch)) {
            PrintRawW(i18n::TrFmt("cli.msg.channel_err", req.c_str()));
            return 1;
        }
        SaveUpdateChannelToIni(ch);
        ClearCachedUpdateCheck();
        SharedControlHandle sh;
        if (sh.OpenExisting(false) && !sh.IsReadOnly()) {
            InterlockedIncrement(&sh.Get()->generation);
        }
        if (HWND trayWnd = FindWindowW(kTrayWindowClass, nullptr)) {
            constexpr UINT kWmSyncUpdateChannel = WM_APP + 116;
            PostMessageW(trayWnd, kWmSyncUpdateChannel, 0, 0);
        }
        PrintRawW(i18n::TrFmt("cli.msg.channel_ok",
            UpdateChannelToName(ch).c_str(),
            UpdateChannelToKey(ch).c_str()));
        PrintCliUpdateBannerIfAvailable(true);
        outSkipUpdateBanner = true;
        return 0;
    }

    if (cmd == L"ebdt" || cmd == L"bitmap") {
        std::wstring sub = (argc >= 3) ? std::wstring(argv[2]) : L"list";
        if (sub == L"list" || sub == L"scan" || sub == L"status" ||
            sub == L"cache" || sub == L"verify" || sub == L"sync" ||
            sub == L"refresh" || sub == L"rebuild") {
            SaeotConfig cur = MakePresetConfig(kDefaultPreset);
            SaeotGeneralSettings genEbdt{};
            LoadConfigFromIni(GetDefaultConfigPath(), cur, nullptr, &genEbdt);
            SaeotChromiumBoostMode curBoost = genEbdt.chromiumBoostMode;
            bool daemonActive = false;
            LONG64 mirrorHits = 0;
            SharedControlHandle sh;
            if (sh.OpenExisting(false) && sh.IsValid()) {
                cur = sh.Get()->config;
                curBoost = sh.GetChromiumBoostMode();
                daemonActive = sh.IsRenderingActive();
                mirrorHits = sh.Get()->totalEbdtMirrorRedirects;
            } else if (sh.OpenExisting(true) && sh.IsValid()) {
                cur = sh.Get()->config;
                curBoost = sh.GetChromiumBoostMode();
                daemonActive = sh.IsRenderingActive();
                mirrorHits = sh.Get()->totalEbdtMirrorRedirects;
            }

            const uint32_t curTier = ComputeHanjaBoostTier(cur, curBoost);
            const bool forceRebuild = (sub == L"refresh" || sub == L"rebuild");
            const bool forceCache   = (sub == L"cache" || sub == L"verify" || sub == L"sync" || forceRebuild);
            EbdtMirrorSummary ms = forceRebuild
                ? RebuildSystemEbdtCache(curTier)
                : InspectSystemEbdtMirrorStatus(true, curTier);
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
        SaeotConfig cfg = MakePresetConfig(kDefaultPreset);
        SaeotGeneralSettings gen{};
        std::vector<std::wstring> excl;
        LoadConfigFromIni(GetDefaultConfigPath(), cfg, &excl, &gen);
        SharedControlHandle sh;
        if (sh.OpenExisting(false) && sh.IsValid()) {
            cfg = sh.Get()->config;
        }

        if (val == L"on" || val == L"ignore" || val == L"1" || val == L"true") {
            cfg.ignoreEmbeddedBitmaps = 1u;
            const uint32_t curTier = ComputeHanjaBoostTier(cfg, sh.IsValid() ? sh.GetChromiumBoostMode() : gen.chromiumBoostMode);
            EbdtMirrorSummary ms = InspectSystemEbdtMirrorStatus(true, curTier);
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
            const uint32_t curTier = ComputeHanjaBoostTier(cfg, sh.IsValid() ? sh.GetChromiumBoostMode() : gen.chromiumBoostMode);
            EbdtMirrorSummary ms = InspectSystemEbdtMirrorStatus(false, curTier);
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

    if (cmd == L"fontsub" || cmd == L"font-sub" || cmd == L"font-replace" || cmd == L"replace") {
        FontSubstitutionSettings fs{};
        LoadFontSubstitutionSettings(fs);

        if (argc < 3) {
            PrintFontSubStatusReport(fs);
            return 0;
        }
        std::wstring sub = argv[2];
        std::transform(sub.begin(), sub.end(), sub.begin(), [](wchar_t c) {
            return static_cast<wchar_t>(std::towlower(c));
        });

        if (sub == L"status" || sub == L"list" || sub == L"show") {
            PrintFontSubStatusReport(fs);
            return 0;
        }
        if (sub == L"help" || sub == L"-h" || sub == L"--help") {
            PrintRawW(i18n::Tr("cli.fontsub.usage"));
            outSkipUpdateBanner = true;
            return 0;
        }
        if (sub == L"installed" || sub == L"fonts") {
            std::wstring filter = (argc >= 4) ? TrimFontName(argv[3]) : L"";
            auto list = filter.empty()
                ? EnumerateInstalledSystemFonts(false)
                : SearchInstalledSystemFonts(filter, 500);
            PrintRawW(i18n::TrFmt("cli.fontsub.installed_hdr", list.size()));
            for (const auto& name : list) {
                PrintW(L"  %s\n", name.c_str());
            }
            PrintRawW(L"\n");
            return 0;
        }
        if (sub == L"on" || sub == L"enable" || sub == L"1" || sub == L"true") {
            fs.enabled = true;
            ApplyAndBroadcastFontSub(fs);
            PrintRawW(i18n::Tr("cli.fontsub.saved_on"));
            return 0;
        }
        if (sub == L"off" || sub == L"disable" || sub == L"0" || sub == L"false") {
            fs.enabled = false;
            ApplyAndBroadcastFontSub(fs);
            PrintRawW(i18n::Tr("cli.fontsub.saved_off"));
            return 0;
        }
        if (sub == L"winui" || sub == L"windows-ui" || sub == L"sysui" || sub == L"system-ui") {
            if (argc < 4) {
                PrintFontSubStatusReport(fs);
                return 0;
            }
            std::wstring wsub = argv[3];
            std::transform(wsub.begin(), wsub.end(), wsub.begin(), [](wchar_t c) {
                return static_cast<wchar_t>(std::towlower(c));
            });
            if (wsub == L"on" || wsub == L"enable" || wsub == L"1" || wsub == L"true") {
                fs.winUi.enabled = true;
                ApplyAndBroadcastFontSub(fs);
                PrintRawW(i18n::TrFmt("cli.fontsub.winui_toggled", i18n::Tr("cli.fontsub.on_label").c_str()));
                return 0;
            }
            if (wsub == L"off" || wsub == L"disable" || wsub == L"0" || wsub == L"false") {
                fs.winUi.enabled = false;
                ApplyAndBroadcastFontSub(fs);
                PrintRawW(i18n::TrFmt("cli.fontsub.winui_toggled", i18n::Tr("cli.fontsub.off_label").c_str()));
                return 0;
            }
            WinUiFontComponent comp = WinUiFontComponent::SystemUi;
            if (!ParseWinUiComponentKey(wsub, comp) || argc < 5) {
                PrintRawW(i18n::Tr("cli.fontsub.err_args"));
                return 1;
            }
            const std::wstring val = IsClearToken(argv[4]) ? L"" : TrimFontName(argv[4]);
            fs.winUi.At(comp) = val;
            ApplyAndBroadcastFontSub(fs);
            const std::wstring disp = val.empty() ? i18n::Tr("cli.fontsub.sys_default") : val;
            PrintRawW(i18n::TrFmt("cli.fontsub.winui_set", WinUiComponentToCliKey(comp), disp.c_str()));
            if (!val.empty() && !IsFontInstalledOnSystem(val)) {
                PrintRawW(i18n::TrFmt("cli.fontsub.common_warn_missing", val.c_str()));
            }
            const auto pr = AnalyzeFontSubstitutionPriorities(fs);
            PrintCliPriorityAdjustments(pr.winUi[static_cast<size_t>(comp)].adjustments);
            return 0;
        }
        if (sub == L"common") {
            if (argc < 4) {
                PrintFontSubStatusReport(fs);
                return 0;
            }
            std::wstring csub = argv[3];
            std::transform(csub.begin(), csub.end(), csub.begin(), [](wchar_t c) {
                return static_cast<wchar_t>(std::towlower(c));
            });
            if (csub == L"on" || csub == L"enable" || csub == L"1" || csub == L"true") {
                fs.commonStyleEnabled = true;
                ApplyAndBroadcastFontSub(fs);
                PrintRawW(i18n::TrFmt("cli.fontsub.common_toggled", i18n::Tr("cli.fontsub.on_label").c_str()));
                return 0;
            }
            if (csub == L"off" || csub == L"disable" || csub == L"0" || csub == L"false") {
                fs.commonStyleEnabled = false;
                ApplyAndBroadcastFontSub(fs);
                PrintRawW(i18n::TrFmt("cli.fontsub.common_toggled", i18n::Tr("cli.fontsub.off_label").c_str()));
                return 0;
            }
            std::wstring* slot = nullptr;
            const wchar_t* label = nullptr;
            if (csub == L"sans" || csub == L"sans-serif" || csub == L"sansserif") {
                slot = &fs.sansSerifFont;
                label = L"Sans-serif";
            } else if (csub == L"serif") {
                slot = &fs.serifFont;
                label = L"Serif";
            } else if (csub == L"mono" || csub == L"fixed" || csub == L"fixed-width" || csub == L"monospace") {
                slot = &fs.fixedWidthFont;
                label = L"Fixed-width";
            }
            if (!slot || argc < 5) {
                PrintRawW(i18n::Tr("cli.fontsub.err_args"));
                return 1;
            }
            const std::wstring val = IsClearToken(argv[4]) ? L"" : TrimFontName(argv[4]);
            *slot = val;
            ApplyAndBroadcastFontSub(fs);
            const std::wstring disp = val.empty() ? i18n::Tr("cli.fontsub.sys_default") : val;
            PrintRawW(i18n::TrFmt("cli.fontsub.common_set", label, disp.c_str()));
            if (!val.empty() && !IsFontInstalledOnSystem(val)) {
                PrintRawW(i18n::TrFmt("cli.fontsub.common_warn_missing", val.c_str()));
            }
            return 0;
        }
        if (sub == L"add") {
            if (argc < 4) {
                PrintRawW(i18n::Tr("cli.fontsub.err_args"));
                return 1;
            }
            FontSubstitutionRule r{};
            r.sources = SplitFontListArg(argv[3]);
            r.target  = (argc >= 5 && !IsClearToken(argv[4])) ? TrimFontName(argv[4]) : L"";
            if (r.sources.empty()) {
                PrintRawW(i18n::Tr("cli.fontsub.err_args"));
                return 1;
            }
            const size_t newIdx = fs.rules.size();
            fs.rules.push_back(std::move(r));
            ApplyAndBroadcastFontSub(fs);
            PrintRawW(i18n::TrFmt("cli.fontsub.rule_added", newIdx));
            if (!fs.rules[newIdx].target.empty() && !IsFontInstalledOnSystem(fs.rules[newIdx].target)) {
                PrintRawW(i18n::TrFmt("cli.fontsub.common_warn_missing", fs.rules[newIdx].target.c_str()));
            }
            return 0;
        }
        if (sub == L"edit") {
            size_t idx = 0;
            if (argc < 5 || !ParseStrictIndex(argv[3], idx) || idx >= fs.rules.size()) {
                if (fs.rules.empty()) PrintRawW(i18n::Tr("cli.fontsub.err_args"));
                else PrintRawW(i18n::TrFmt("cli.fontsub.err_index", (argc >= 4 ? argv[3] : L""), fs.rules.size() - 1));
                return 1;
            }
            auto srcs = SplitFontListArg(argv[4]);
            std::wstring tgt = (argc >= 6 && !IsClearToken(argv[5])) ? TrimFontName(argv[5]) : L"";
            if (srcs.empty()) {
                PrintRawW(i18n::Tr("cli.fontsub.err_args"));
                return 1;
            }
            fs.rules[idx].sources = std::move(srcs);
            fs.rules[idx].target  = std::move(tgt);
            ApplyAndBroadcastFontSub(fs);
            PrintRawW(i18n::TrFmt("cli.fontsub.rule_updated", idx));
            if (!fs.rules[idx].target.empty() && !IsFontInstalledOnSystem(fs.rules[idx].target)) {
                PrintRawW(i18n::TrFmt("cli.fontsub.common_warn_missing", fs.rules[idx].target.c_str()));
            }
            return 0;
        }
        if (sub == L"add-source") {
            size_t idx = 0;
            if (argc < 5 || !ParseStrictIndex(argv[3], idx) || idx >= fs.rules.size()) {
                if (fs.rules.empty()) PrintRawW(i18n::Tr("cli.fontsub.err_args"));
                else PrintRawW(i18n::TrFmt("cli.fontsub.err_index", (argc >= 4 ? argv[3] : L""), fs.rules.size() - 1));
                return 1;
            }
            auto addList = SplitFontListArg(argv[4]);
            if (addList.empty()) {
                PrintRawW(i18n::Tr("cli.fontsub.err_args"));
                return 1;
            }
            for (const auto& f : addList) {
                bool dup = false;
                for (const auto& s : fs.rules[idx].sources) {
                    if (_wcsicmp(s.c_str(), f.c_str()) == 0) { dup = true; break; }
                }
                if (!dup) fs.rules[idx].sources.push_back(f);
            }
            ApplyAndBroadcastFontSub(fs);
            PrintRawW(i18n::TrFmt("cli.fontsub.rule_updated", idx));
            return 0;
        }
        if (sub == L"remove-source" || sub == L"rm-source" || sub == L"del-source") {
            size_t idx = 0;
            if (argc < 5 || !ParseStrictIndex(argv[3], idx) || idx >= fs.rules.size()) {
                if (fs.rules.empty()) PrintRawW(i18n::Tr("cli.fontsub.err_args"));
                else PrintRawW(i18n::TrFmt("cli.fontsub.err_index", (argc >= 4 ? argv[3] : L""), fs.rules.size() - 1));
                return 1;
            }
            auto& srcs = fs.rules[idx].sources;
            size_t sIdx = 0;
            bool removed = false;
            if (ParseStrictIndex(argv[4], sIdx) && sIdx < srcs.size()) {
                srcs.erase(srcs.begin() + static_cast<ptrdiff_t>(sIdx));
                removed = true;
            } else {
                const std::wstring targetName = TrimFontName(argv[4]);
                for (auto it = srcs.begin(); it != srcs.end(); ++it) {
                    if (_wcsicmp(it->c_str(), targetName.c_str()) == 0) {
                        srcs.erase(it);
                        removed = true;
                        break;
                    }
                }
            }
            if (!removed) {
                PrintRawW(i18n::TrFmt("cli.fontsub.err_src_index", argv[4], idx));
                return 1;
            }
            ApplyAndBroadcastFontSub(fs);
            PrintRawW(i18n::TrFmt("cli.fontsub.rule_updated", idx));
            return 0;
        }
        if (sub == L"set-target") {
            size_t idx = 0;
            if (argc < 5 || !ParseStrictIndex(argv[3], idx) || idx >= fs.rules.size()) {
                if (fs.rules.empty()) PrintRawW(i18n::Tr("cli.fontsub.err_args"));
                else PrintRawW(i18n::TrFmt("cli.fontsub.err_index", (argc >= 4 ? argv[3] : L""), fs.rules.size() - 1));
                return 1;
            }
            const std::wstring val = IsClearToken(argv[4]) ? L"" : TrimFontName(argv[4]);
            fs.rules[idx].target = val;
            ApplyAndBroadcastFontSub(fs);
            PrintRawW(i18n::TrFmt("cli.fontsub.rule_updated", idx));
            if (!val.empty() && !IsFontInstalledOnSystem(val)) {
                PrintRawW(i18n::TrFmt("cli.fontsub.common_warn_missing", val.c_str()));
            }
            return 0;
        }
        if (sub == L"remove" || sub == L"rm" || sub == L"del" || sub == L"delete") {
            size_t idx = 0;
            if (argc < 4 || !ParseStrictIndex(argv[3], idx) || idx >= fs.rules.size()) {
                if (fs.rules.empty()) PrintRawW(i18n::Tr("cli.fontsub.err_args"));
                else PrintRawW(i18n::TrFmt("cli.fontsub.err_index", (argc >= 4 ? argv[3] : L""), fs.rules.size() - 1));
                return 1;
            }
            fs.rules.erase(fs.rules.begin() + static_cast<ptrdiff_t>(idx));
            ApplyAndBroadcastFontSub(fs);
            PrintRawW(i18n::TrFmt("cli.fontsub.rule_removed", idx));
            return 0;
        }
        if (sub == L"clear") {
            const size_t n = fs.rules.size();
            fs.rules.clear();
            ApplyAndBroadcastFontSub(fs);
            PrintRawW(i18n::TrFmt("cli.fontsub.rules_cleared", n));
            return 0;
        }

        PrintRawW(i18n::Tr("cli.fontsub.err_args"));
        return 1;
    }

    if (cmd == L"gui" || cmd == L"preview") {
        int pageIdx = 0;
        if (argc >= 3 && (_wcsicmp(argv[2], L"fontsub") == 0 || _wcsicmp(argv[2], L"font-sub") == 0)) {
            pageIdx = 1;
        }
        StartDaemons(true, pageIdx);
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

        // Preserve any existing user settings; only write defaults on first install!
        SaeotConfig cfg = MakePresetConfig(kDefaultPreset);
        SaeotGeneralSettings gen{};
        std::vector<std::wstring> excl;
        if (!LoadConfigFromIni(GetDefaultConfigPath(), cfg, &excl, &gen)) {
            SaveConfigToIni(GetDefaultConfigPath(), cfg, excl, &gen);
        }
        WarmupSystemEbdtCache(ComputeHanjaBoostTier(cfg, gen.chromiumBoostMode));

        // Register battery-safe, unlimited-uptime Task Scheduler entries via COM ITaskService:
        //  - \saeot\SaeotService : TASK_RUNLEVEL_HIGHEST + per-user GRGX SDDL (zero-UAC broker!)
        //  - \saeot\SaeotTray    : TASK_RUNLEVEL_LUA (asInvoker -> zero UAC prompt!)
        bool okSvc  = false;
        bool okTray = false;
        if (elevated) {
            RegisterSaeotScheduledTasks(svc, tray, &okSvc, &okTray);
        }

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

                uint16_t runtimeMachine = peInfo.machine;
                KernelSandboxBlockReason sbReason = KernelSandboxBlockReason::None;
                if (HANDLE hQ = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
                    uint16_t queriedMachine = IMAGE_FILE_MACHINE_UNKNOWN;
                    if (QueryProcessRuntimeMachine(hQ, fullPath, queriedMachine) && queriedMachine != IMAGE_FILE_MACHINE_UNKNOWN) {
                        runtimeMachine = queriedMachine;
                    }
                    sbReason = QueryProcessKernelSandboxBlock(hQ);
                    CloseHandle(hQ);
                }

                const wchar_t* archStr = L"?";
                if (runtimeMachine == IMAGE_FILE_MACHINE_AMD64) archStr = L"x64";
                else if (runtimeMachine == IMAGE_FILE_MACHINE_I386) archStr = L"x86";
                else if (runtimeMachine == IMAGE_FILE_MACHINE_ARM64) archStr = L"ARM64";
                else if (runtimeMachine == 0xA641u) archStr = L"ARM64EC";

                const wchar_t* subStr = peInfo.IsGuiSubsystem() ? L"GUI" : (peInfo.IsConsoleSubsystem() ? L"CUI" : L"-");
                const TargetHookStrategy strat = ClassifyTargetHookStrategy(GetCurrentBinaryMachine(), runtimeMachine);

                const wchar_t* statusStr = L"UNHOOKED";
                if ((mods & kFontModSaeotHook) != 0) {
                    statusStr = L"HOOKED";
                    ++hooked;
                } else if (sbReason == KernelSandboxBlockReason::CodeIntegrity) {
                    statusStr = L"CIG (Avalon)";
                    ++cigCount;
                } else if (sbReason == KernelSandboxBlockReason::DynamicCodeProhibited) {
                    statusStr = L"ACG (Avalon)";
                    ++cigCount;
                } else if (sbReason != KernelSandboxBlockReason::None) {
                    statusStr = L"SANDBOX (Lock)";
                } else if (strat == TargetHookStrategy::UnsupportedCrossArch) {
                    statusStr = L"CROSS-ARCH";
                } else if (IsProcessExcluded(nameLow, userExclusions)) {
                    statusStr = L"EXCLUDED";
                } else if (IsConsoleHostProcessName(nameLow) && !HasVisibleConsoleWindow(pid)) {
                    statusStr = L"HEADLESS";
                } else if (IsComSurrogateProcessName(nameLow) &&
                           !HasVisibleTopLevelWindowForPid(pid) &&
                           !IsInteractiveUiComSurrogatePid(pid)) {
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
        outSkipUpdateBanner = true;
        bool fromSetup = false;
        bool autoYes = false;
        setup::UninstallUserDataPolicy dataPolicy = setup::UninstallUserDataPolicy::Ask;

        for (int i = 2; i < argc; ++i) {
            std::wstring a = argv[i] ? argv[i] : L"";
            std::transform(a.begin(), a.end(), a.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
            if (a == L"--from-setup") {
                fromSetup = true;
            } else if (a == L"-y" || a == L"--yes" || a == L"/y" || a == L"/s" || a == L"/silent" || a == L"--silent") {
                autoYes = true;
            } else if (a == L"--delete-settings" || a == L"/delete-settings" ||
                       a == L"--purge" || a == L"/purge" ||
                       a == L"--purge-data" || a == L"/purge-data" ||
                       a == L"/delsettings") {
                dataPolicy = setup::UninstallUserDataPolicy::Delete;
            } else if (a == L"--keep-settings" || a == L"/keep-settings" ||
                       a == L"--keep-data" || a == L"/keep-data" ||
                       a == L"/keepsettings") {
                dataPolicy = setup::UninstallUserDataPolicy::Keep;
            }
        }

        if (!elevated) {
            PrintRawW(i18n::Tr("cli.msg.uninstall_user"));
        }

        const bool ko = (i18n::GetActiveLanguageCode() == L"ko");
        bool deleteUserSettings = true;
        if (!fromSetup) {
            if (dataPolicy == setup::UninstallUserDataPolicy::Delete) {
                deleteUserSettings = true;
            } else if (dataPolicy == setup::UninstallUserDataPolicy::Keep) {
                deleteUserSettings = false;
            } else if (autoYes) {
                deleteUserSettings = true;
            } else {
                DWORD inMode = 0;
                HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
                if (hIn && hIn != INVALID_HANDLE_VALUE && GetConsoleMode(hIn, &inMode)) {
                    PrintRawW(ko
                        ? L"  사용자 설정 및 로그 파일(saeot.ini, font_sub.ini, logs)도 함께 삭제하시겠습니까? [Y/n]: "
                        : L"  Also delete user settings and logs (saeot.ini, font_sub.ini, logs)? [Y/n]: ");
                    wchar_t ansBuf[16]{};
                    if (fgetws(ansBuf, _countof(ansBuf), stdin)) {
                        wchar_t c = static_cast<wchar_t>(std::towlower(ansBuf[0]));
                        if (c == L'n') {
                            deleteUserSettings = false;
                        }
                    }
                }
            }
        }

        SharedControlHandle sh;
        if (sh.OpenExisting(false) && !sh.IsReadOnly()) {
            sh.TriggerEmergencyKill();
        }
        StopRunningDaemons();

        UnregisterSaeotScheduledTasks();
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
        RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\saeot");
        RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\AppUserModelId\\saeot.Desktop");

        ClearEbdtMirrorCache();
        ClearUnhintedGaspCache();
        NativeRegistryGuard::RestoreNativeWindowsSettings();
        BroadcastSystemFontRefresh();

        if (!fromSetup) {
            wchar_t tmpBuf[MAX_PATH]{};
            DWORD tn = GetTempPathW(_countof(tmpBuf), tmpBuf);
            std::wstring tempUpgradeDir = (tn > 0 && tn < _countof(tmpBuf))
                ? (NormalizeDirectoryPathW(tmpBuf) + L"\\saeot-upgrade")
                : L"";
            setup::CleanupSaeotUserDataDirectories(
                GetSaeotDataDir(),
                GetSaeotUserDataDir(),
                tempUpgradeDir,
                deleteUserSettings,
                nullptr);
            if (deleteUserSettings) {
                PrintRawW(ko
                    ? L"[saeot] ✓ 사용자 설정·로그 및 캐시 폴더까지 모두 삭제되었습니다.\n"
                    : L"[saeot] ✓ Removed all caches, logs, and user settings folders.\n");
            } else {
                PrintRawW(ko
                    ? L"[saeot] ✓ 캐시·임시 파일을 정리했습니다. (사용자 설정 saeot.ini / font_sub.ini 보존)\n"
                    : L"[saeot] ✓ Cleaned caches and temp files. (Preserved saeot.ini / font_sub.ini)\n");
            }
        }

        PrintRawW(i18n::Tr("cli.msg.uninstall_done"));
        return 0;
    }

    PrintRawW(i18n::TrFmt("cli.msg.unknown_cmd", cmd.c_str()));
    outSkipUpdateBanner = true;
    return 1;
}

int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);
    i18n::Initialize();
    i18n::SetLanguage(LoadLanguageFromIni());

    bool skipUpdateBanner = false;
    int rc = RunCliCommand(argc, argv, skipUpdateBanner);
    if (rc == 0 && !skipUpdateBanner) {
        PrintCliUpdateBannerIfAvailable(false);
    }
    return rc;
}
