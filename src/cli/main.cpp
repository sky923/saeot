// saeot (새옷) Command-Line Controller & Emergency Recovery Utility
#include "../common/saeot_shared.h"
#include "../common/saeot_config.h"
#include "../common/saeot_font_sub.h"
#include "../common/saeot_mac_input.h"
#include "../common/saeot_ide_bridge.h"
#include "../common/saeot_symbols_font.h"
#include "../common/saeot_process_probe.h"
#include "../common/saeot_safety.h"
#include "../common/saeot_system_icons.h"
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
        ? CheckForLatestRelease(ch, 4000)
        : CheckForUpdateCachedOrQuick(ch, 900, 3000);
    if (res.ok && res.updateAvailable && !res.latestTag.empty()) {
        std::wstring chShort = i18n::Tr(ch == kUpdateChannelBeta ? "channel.short.beta" : "channel.short.release");
        std::wstring relKind = i18n::Tr(res.latestIsPreRelease ? "channel.kind.beta" : "channel.kind.release");
        if (res.isChannelSwitch) {
            PrintW(i18n::PickActive5(
                L"  ★ [%s 채널] 최신 정식 버전 %s (%s)로 전환 가능 (현재 베타 v%s) — 'saeot_cli upgrade'로 설치\n",
                L"  ★ [%s] Switch to latest Release %s (%s) available (installed Beta v%s) — run 'saeot_cli upgrade'\n",
                L"  ★ [%s] 最新正式版 %s (%s) へ切替可能（現在ベータ v%s）— 'saeot_cli upgrade' でインストール\n",
                L"  ★ [%s] 可切换至最新正式版 %s (%s)（当前测试版 v%s）— 运行 'saeot_cli upgrade' 安装\n",
                L"  ★ [%s] 可切換至最新正式版 %s (%s)（目前測試版 v%s）— 執行 'saeot_cli upgrade' 安裝\n"),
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

void StopRunningDaemons() {
    // Use wizard-safe PID-aware shutdown (NEVER blind `taskkill /F /IM saeot_tray.exe`, which
    // would kill an active WinUI 3 `saeot_tray.exe --setup-wizard` installer/uninstaller!).
    setup::StopExistingSaeotProcessesExceptSelf();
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
                    if (openPageIdx == 1) params = L"--preview --page=fontsub";
                    else if (openPageIdx == 2) params = L"--preview --page=macinput";
                    else params = L"--preview";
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
            cmd == L"nfd-render" || cmd == L"nfd" || cmd == L"nfd-clipboard" || cmd == L"clipboard-nfd" ||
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
                _wcsicmp(sub, L"installed") == 0 || _wcsicmp(sub, L"fonts") == 0 ||
                _wcsicmp(sub, L"regions") == 0 || _wcsicmp(sub, L"missing-regions") == 0) {
                return false;
            }
            if (_wcsicmp(sub, L"common") == 0 && argc < 4) {
                return false;
            }
            return true;
        }
        if (cmd == L"macinput" || cmd == L"mac-input" || cmd == L"macos-input") {
            const wchar_t* sub = argv[2];
            if (_wcsicmp(sub, L"status") == 0 || _wcsicmp(sub, L"show") == 0 ||
                _wcsicmp(sub, L"help") == 0 || _wcsicmp(sub, L"-h") == 0 || _wcsicmp(sub, L"--help") == 0) {
                return false;
            }
            if ((_wcsicmp(sub, L"chars") == 0 || _wcsicmp(sub, L"subword") == 0) && argc < 4) {
                return false;
            }
            if (_wcsicmp(sub, L"subword") == 0 && argc >= 4 &&
                (_wcsicmp(argv[3], L"vscode") == 0 || _wcsicmp(argv[3], L"vs-code") == 0 ||
                 _wcsicmp(argv[3], L"jetbrains") == 0 || _wcsicmp(argv[3], L"jb") == 0)) {
                if (argc == 4 || _wcsicmp(argv[4], L"status") == 0 || _wcsicmp(argv[4], L"show") == 0) {
                    return false;
                }
            }
            return true;
        }
        if (cmd == L"system" || cmd == L"sys" || cmd == L"shell-icons") {
            const wchar_t* sub = argv[2];
            if (_wcsicmp(sub, L"status") == 0 || _wcsicmp(sub, L"show") == 0 ||
                _wcsicmp(sub, L"help") == 0 || _wcsicmp(sub, L"-h") == 0 || _wcsicmp(sub, L"--help") == 0) {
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

std::wstring FormatCliRuleIndexList(const std::vector<size_t>& indices) {
    std::wstring out;
    for (size_t i = 0; i < indices.size(); ++i) {
        if (i > 0) out += L" -> ";
        out += L"#" + std::to_wstring(indices[i] + 1u);
    }
    return out;
}

std::wstring FormatCliCycleIssue(const FontSubCycleIssue& iss) {
    const std::wstring rulesStr = FormatCliRuleIndexList(iss.involvedRuleIndices);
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

void PrintCliCycleWarningsIfAny(const FontSubstitutionSettings& fs) {
    const FontSubCycleReport rep = AnalyzeFontSubstitutionCycles(fs);
    if (!rep.HasAnyIssue()) return;
    static constexpr const wchar_t* kCommonLabels[3] = { L"Sans-serif", L"Serif", L"Fixed-width" };
    for (const auto& iss : rep.issues) {
        const std::wstring msg = FormatCliCycleIssue(iss);
        if (msg.empty()) continue;
        std::wstring ownerTag;
        if (iss.ownerTier == FontSubOwnerTier::WinUiComponent) {
            ownerTag = std::wstring(L"WinUI:") + WinUiComponentToCliKey(iss.winUiComponent);
        } else if (iss.ownerTier == FontSubOwnerTier::CommonStyle) {
            const int ci = (iss.commonStyleIndex >= 0 && iss.commonStyleIndex < 3) ? iss.commonStyleIndex : 0;
            ownerTag = std::wstring(L"Common:") + kCommonLabels[ci];
        } else {
            ownerTag = L"Rule #" + std::to_wstring(iss.ruleIndex);
        }
        PrintW(L"  %s [%s] %s\n",
            iss.blocksAtRuntime ? L"[!]" : L"[i]",
            ownerTag.c_str(),
            msg.c_str());
    }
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
            case PriorityAdjustmentKind::TargetBlockedByCycle:
                line = i18n::TrFmt("gui.fontsub.adj.target_blocked_cycle",
                    adj.configuredFont.c_str(), ruleNo, adj.conflictingSource.c_str());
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

void PrintFontSubStatusReport(const FontSubstitutionSettings& fs, bool includeHeader = true) {
    const std::wstring onLbl  = i18n::Tr("cli.fontsub.on_label");
    const std::wstring offLbl = i18n::Tr("cli.fontsub.off_label");
    const std::wstring sysDef = i18n::Tr("cli.fontsub.sys_default");
    const std::wstring notInstTarget = i18n::Tr("cli.fontsub.not_installed");
    const std::wstring notInstSrc    = i18n::Tr("cli.fontsub.not_inst_src");
    const std::wstring cycleBlkTag   = i18n::Tr("cli.fontsub.cycle_blocked_tag");
    const FontSubPriorityReport pr   = AnalyzeFontSubstitutionPriorities(fs);

    auto fmtSlotFont = [&](const std::wstring& f) -> std::wstring {
        if (f.empty()) return sysDef;
        return IsFontInstalledOnSystem(f) ? f : (f + notInstTarget);
    };

    if (includeHeader) {
        PrintRawW(i18n::Tr("cli.fontsub.hdr"));
    }
    PrintRawW(i18n::TrFmt("cli.fontsub.config_path", GetFontSubConfigPath().c_str()));
    PrintRawW(i18n::Tr("cli.fontsub.priority_line"));
    PrintRawW(i18n::TrFmt("cli.fontsub.master_state", fs.enabled ? onLbl.c_str() : offLbl.c_str()));

    size_t blockingCycles = 0;
    for (const auto& iss : pr.cycles.issues) {
        if (iss.blocksAtRuntime) ++blockingCycles;
    }
    if (blockingCycles > 0) {
        PrintRawW(i18n::TrFmt("cli.fontsub.cycle_found", blockingCycles));
    } else {
        PrintRawW(i18n::Tr("cli.fontsub.cycle_ok"));
    }

    PrintRawW(i18n::TrFmt("cli.fontsub.rules_hdr", (fs.enabled && fs.rulesEnabled) ? onLbl.c_str() : offLbl.c_str(), fs.rules.size()));
    if (fs.rules.empty()) {
        PrintRawW(i18n::Tr("cli.fontsub.rules_empty"));
    } else {
        for (size_t i = 0; i < fs.rules.size(); ++i) {
            const auto& r = fs.rules[i];
            const bool tgtBlocked = pr.cycles.IsRuleTargetBlocked(i);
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
            std::wstring tgtStr;
            if (r.target.empty()) {
                tgtStr = sysDef;
            } else if (tgtBlocked) {
                tgtStr = r.target + cycleBlkTag;
            } else {
                tgtStr = IsFontInstalledOnSystem(r.target) ? r.target : (r.target + notInstTarget);
            }
            PrintW(L"    #%zu:  %s  ->  %s\n", i, srcStr.c_str(), tgtStr.c_str());

            // Print rule-level cycle/chain warnings right under the rule
            for (const auto& iss : pr.cycles.IssuesForRule(i)) {
                if (iss.isRegionFallback) continue;
                const std::wstring msg = FormatCliCycleIssue(iss);
                if (!msg.empty()) {
                    PrintW(L"      %s %s\n", iss.blocksAtRuntime ? L"[!]" : L"[i]", msg.c_str());
                }
            }

            PrintRawW(i18n::TrFmt("cli.fontsub.rule_fallback_line",
                (r.fallbackToSystemDefault ? onLbl : offLbl).c_str()));

            const FontUnicodeRegionMask missMask = ComputeRuleMissingRegions(r);
            if (missMask != 0u) {
                std::wstring missList;
                for (size_t ri = 0; ri < kFontUnicodeRegionCount; ++ri) {
                    const auto reg = static_cast<FontUnicodeRegion>(ri);
                    if ((missMask & FontRegionBit(reg)) != 0u) {
                        if (!missList.empty()) missList += L", ";
                        missList += std::wstring(FontUnicodeRegionToCliKey(reg)) + L" (" +
                                    i18n::Tr(GetFontUnicodeRegionI18nKey(reg)) + L")";
                    }
                }
                PrintRawW(i18n::TrFmt("cli.fontsub.rule_missing_line", missList.c_str()));
            }
            if (!r.regionFallbacks.empty()) {
                std::wstring fbList;
                for (const auto& rf : r.regionFallbacks) {
                    if (rf.font.empty()) continue;
                    if (!fbList.empty()) fbList += L", ";
                    fbList += std::wstring(FontUnicodeRegionToCliKey(rf.region)) + L"=" + rf.font;
                    if (pr.cycles.IsRegionFallbackBlocked(i, rf.region)) {
                        fbList += cycleBlkTag;
                    } else if (!IsFontInstalledOnSystem(rf.font)) {
                        fbList += notInstSrc;
                    }
                }
                if (!fbList.empty()) {
                    PrintRawW(i18n::TrFmt("cli.fontsub.rule_region_fb_line", fbList.c_str()));
                }
                for (const auto& iss : pr.cycles.IssuesForRule(i)) {
                    if (!iss.isRegionFallback) continue;
                    const std::wstring msg = FormatCliCycleIssue(iss);
                    if (!msg.empty()) {
                        PrintW(L"      [!] [%s] %s\n", FontUnicodeRegionToCliKey(iss.region), msg.c_str());
                    }
                }
            }
        }
    }

    auto printSlotFallbackDetails = [&](const std::wstring& effFont,
                                        const FontSlotFallbackPolicy& slotFb,
                                        FontSubOwnerTier ownerTier,
                                        WinUiFontComponent winUiComp,
                                        int commonIdx)
    {
        if (effFont.empty() || !IsFontInstalledOnSystem(effFont)) return;
        PrintRawW(i18n::TrFmt("cli.fontsub.slot_fallback_line",
            (slotFb.fallbackToSystemDefault ? onLbl : offLbl).c_str()));
        const FontUnicodeRegionMask missMask = ComputeMajorMissingRegionsForFont(effFont);
        if (missMask != 0u) {
            std::wstring missList;
            for (size_t ri = 0; ri < kFontUnicodeRegionCount; ++ri) {
                const auto reg = static_cast<FontUnicodeRegion>(ri);
                if ((missMask & FontRegionBit(reg)) != 0u) {
                    if (!missList.empty()) missList += L", ";
                    missList += std::wstring(FontUnicodeRegionToCliKey(reg)) + L" (" +
                                i18n::Tr(GetFontUnicodeRegionI18nKey(reg)) + L")";
                }
            }
            PrintRawW(i18n::TrFmt("cli.fontsub.slot_missing_line", missList.c_str()));
        }
        if (!slotFb.regionFallbacks.empty()) {
            std::wstring fbList;
            for (const auto& rf : slotFb.regionFallbacks) {
                if (rf.font.empty()) continue;
                if (!fbList.empty()) fbList += L", ";
                fbList += std::wstring(FontUnicodeRegionToCliKey(rf.region)) + L"=" + rf.font;
                const bool blocked = (ownerTier == FontSubOwnerTier::WinUiComponent)
                    ? pr.cycles.IsWinUiRegionFallbackBlocked(winUiComp, rf.region)
                    : pr.cycles.IsCommonRegionFallbackBlocked(commonIdx, rf.region);
                if (blocked) {
                    fbList += cycleBlkTag;
                } else if (!IsFontInstalledOnSystem(rf.font)) {
                    fbList += notInstSrc;
                }
            }
            if (!fbList.empty()) {
                PrintRawW(i18n::TrFmt("cli.fontsub.slot_region_fb_line", fbList.c_str()));
            }
            for (const auto& rf : slotFb.regionFallbacks) {
                if (rf.font.empty()) continue;
                const auto issues = (ownerTier == FontSubOwnerTier::WinUiComponent)
                    ? pr.cycles.IssuesForWinUiRegionFallback(winUiComp, rf.region)
                    : pr.cycles.IssuesForCommonRegionFallback(commonIdx, rf.region);
                for (const auto& iss : issues) {
                    const std::wstring msg = FormatCliCycleIssue(iss);
                    if (!msg.empty()) {
                        PrintW(L"      [!] [%s] %s\n", FontUnicodeRegionToCliKey(iss.region), msg.c_str());
                    }
                }
            }
        }
    };

    PrintRawW(L"\n");
    PrintRawW(i18n::TrFmt("cli.fontsub.winui_state", fs.winUi.enabled ? onLbl.c_str() : offLbl.c_str()));
    for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
        const auto c = static_cast<WinUiFontComponent>(i);
        const int cfgSz = pr.winUi[i].configuredSizePt;
        const int natSz = pr.winUi[i].nativeSizePt;
        const std::wstring szInfo = (cfgSz > 0)
            ? i18n::TrFmt("gui.fontsub.winui.size.current_custom", cfgSz, natSz)
            : i18n::TrFmt("gui.fontsub.winui.size.current_default", natSz);
        std::wstring slotDisp = fmtSlotFont(fs.winUi.fonts[i]);
        if (pr.cycles.IsWinUiSlotBlocked(c) && !fs.winUi.fonts[i].empty()) {
            slotDisp += cycleBlkTag;
        }
        PrintW(L"    %-12s: %s  [%s]\n", WinUiComponentToCliKey(c), slotDisp.c_str(), szInfo.c_str());
        const auto slotIssues = pr.cycles.IssuesForWinUiSlot(c);
        for (const auto& iss : slotIssues) {
            const std::wstring msg = FormatCliCycleIssue(iss);
            if (!msg.empty()) PrintW(L"      [!] %s\n", msg.c_str());
        }
        if (slotIssues.empty()) {
            PrintCliPriorityAdjustments(pr.winUi[i].adjustments);
        } else {
            std::vector<FontPriorityAdjustment> nonCyc;
            for (const auto& a : pr.winUi[i].adjustments) {
                if (a.kind != PriorityAdjustmentKind::TargetBlockedByCycle) nonCyc.push_back(a);
            }
            PrintCliPriorityAdjustments(nonCyc);
        }
        printSlotFallbackDetails(pr.winUi[i].effectiveFont, fs.winUi.fallbacks[i], FontSubOwnerTier::WinUiComponent, c, 0);
    }

    PrintRawW(i18n::TrFmt("cli.fontsub.common_state", fs.commonStyleEnabled ? onLbl.c_str() : offLbl.c_str()));
    static constexpr const wchar_t* kCommonDispLabels[3] = { L"Sans-serif", L"Serif", L"Fixed-width" };
    const std::wstring* commonSlotFonts[3] = { &fs.sansSerifFont, &fs.serifFont, &fs.fixedWidthFont };
    const FontSlotFallbackPolicy* commonSlotFbs[3] = { &fs.sansFallback, &fs.serifFallback, &fs.fixedFallback };
    for (int ci = 0; ci < 3; ++ci) {
        std::wstring slotDisp = fmtSlotFont(*commonSlotFonts[ci]);
        if (pr.cycles.IsCommonSlotBlocked(ci) && !commonSlotFonts[ci]->empty()) {
            slotDisp += cycleBlkTag;
        }
        PrintW(L"    %-12s: %s\n", kCommonDispLabels[ci], slotDisp.c_str());
        const auto slotIssues = pr.cycles.IssuesForCommonSlot(ci);
        for (const auto& iss : slotIssues) {
            const std::wstring msg = FormatCliCycleIssue(iss);
            if (!msg.empty()) PrintW(L"      [!] %s\n", msg.c_str());
        }
        if (slotIssues.empty()) {
            PrintCliPriorityAdjustments(pr.common[ci].adjustments);
        } else {
            std::vector<FontPriorityAdjustment> nonCyc;
            for (const auto& a : pr.common[ci].adjustments) {
                if (a.kind != PriorityAdjustmentKind::TargetBlockedByCycle) nonCyc.push_back(a);
            }
            PrintCliPriorityAdjustments(nonCyc);
        }
        printSlotFallbackDetails(pr.common[ci].effectiveFont, *commonSlotFbs[ci], FontSubOwnerTier::CommonStyle, WinUiFontComponent::SystemUi, ci);
    }
    if (includeHeader) {
        PrintRawW(L"\n");
    }
}

struct SessionProcessRollup {
    int totalGuiOrFont = 0;
    int hooked = 0;
    int cigAvalon = 0;
    int sandboxLocked = 0;
    int excluded = 0;
    int headless = 0;
    int unhooked = 0;
};

SessionProcessRollup CollectSessionProcessRollup(const std::vector<std::wstring>& userExclusions) {
    SessionProcessRollup r{};
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return r;

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            const DWORD pid = pe.th32ProcessID;
            if (pid <= 4) continue;
            DWORD sess = 0;
            if (!ProcessIdToSessionId(pid, &sess) || sess == 0) continue;

            std::wstring fullPath;
            if (!GetProcessFullImagePath(pid, fullPath)) continue;

            PeExecInfo peInfo{};
            QueryExecutablePeInfo(fullPath, peInfo);
            const uint32_t mods = ClassifyProcessRenderingModules(pid);
            if (!peInfo.IsGuiSubsystem() && !HasGuiOrFontFrameworkFlags(mods) && (mods & kFontModSaeotHook) == 0) {
                continue;
            }
            ++r.totalGuiOrFont;

            std::wstring nameLow(pe.szExeFile);
            std::transform(nameLow.begin(), nameLow.end(), nameLow.begin(), [](wchar_t c) {
                return static_cast<wchar_t>(std::towlower(c));
            });

            if ((mods & kFontModSaeotHook) != 0) {
                ++r.hooked;
                continue;
            }

            KernelSandboxBlockReason sbReason = KernelSandboxBlockReason::None;
            if (HANDLE hQ = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
                sbReason = QueryProcessKernelSandboxBlock(hQ);
                CloseHandle(hQ);
            }
            if (sbReason == KernelSandboxBlockReason::CodeIntegrity ||
                sbReason == KernelSandboxBlockReason::DynamicCodeProhibited) {
                ++r.cigAvalon;
            } else if (sbReason != KernelSandboxBlockReason::None) {
                ++r.sandboxLocked;
            } else if (IsProcessExcluded(nameLow, userExclusions)) {
                ++r.excluded;
            } else if ((IsConsoleHostProcessName(nameLow) && !HasVisibleConsoleWindow(pid)) ||
                       (IsComSurrogateProcessName(nameLow) && !HasVisibleTopLevelWindowForPid(pid) && !IsInteractiveUiComSurrogatePid(pid)) ||
                       (IsMsiInstallerProcessName(nameLow) && !HasVisibleTopLevelWindowForPid(pid) && !IsInteractiveMsiInstallerPid(pid))) {
                ++r.headless;
            } else {
                ++r.unhooked;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return r;
}

size_t CountFontFilesInDir(const std::wstring& dirPath) {
    size_t count = 0;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((dirPath + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) continue;
        std::wstring nm(fd.cFileName);
        std::transform(nm.begin(), nm.end(), nm.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
        if (nm.size() >= 4) {
            const std::wstring ext = nm.substr(nm.size() - 4);
            if (ext == L".ttf" || ext == L".ttc" || ext == L".otf") ++count;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return count;
}

void PrintLiveDesktopRegistrySummary(bool ko) {
    BOOL smoothing = FALSE;
    UINT smoothType = 0;
    UINT smoothContrast = 0;
    SystemParametersInfoW(SPI_GETFONTSMOOTHING, 0, &smoothing, 0);
    SystemParametersInfoW(SPI_GETFONTSMOOTHINGTYPE, 0, &smoothType, 0);
    SystemParametersInfoW(SPI_GETFONTSMOOTHINGCONTRAST, 0, &smoothContrast, 0);

    const wchar_t* typeStr = (smoothType == FE_FONTSMOOTHINGCLEARTYPE)
        ? L"ClearType (2)"
        : (smoothType == FE_FONTSMOOTHINGSTANDARD ? L"Standard/Grayscale (1)" : L"Other");

    DWORD avGamma = 0, avCt = 0, avEnh = 0, avGrayEnh = 0;
    bool hasAvalon = false;
    HKEY hAv = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"SOFTWARE\\Microsoft\\Avalon.Graphics\\DISPLAY1", 0, KEY_READ, &hAv) == ERROR_SUCCESS) {
        auto readDw = [&](const wchar_t* name, DWORD& dst) -> bool {
            DWORD t = 0, sz = sizeof(DWORD);
            return RegQueryValueExW(hAv, name, nullptr, &t, reinterpret_cast<LPBYTE>(&dst), &sz) == ERROR_SUCCESS && t == REG_DWORD;
        };
        hasAvalon = readDw(L"GammaLevel", avGamma) | readDw(L"ClearTypeLevel", avCt) |
                    readDw(L"EnhancedContrastLevel", avEnh) | readDw(L"GrayscaleEnhancedContrastLevel", avGrayEnh);
        RegCloseKey(hAv);
    }

    PrintW(ko ? L"  Windows 평활화: %s | 방식: %s | 대비 감마: %u\n"
              : L"  Desktop Smooth: %s | Type: %s | Contrast Gamma: %u\n",
           smoothing ? (ko ? L"켜짐" : L"Enabled") : (ko ? L"꺼짐" : L"Disabled"),
           typeStr, smoothContrast);
    if (hasAvalon) {
        PrintW(ko ? L"  Avalon.Graphics: Gamma=%lu | ClearType=%lu | EnhContrast=%lu | GrayContrast=%lu\n"
                  : L"  Avalon.Graphics: Gamma=%lu | ClearType=%lu | EnhContrast=%lu | GrayContrast=%lu\n",
               avGamma, avCt, avEnh, avGrayEnh);
    } else {
        PrintW(ko ? L"  Avalon.Graphics: (DISPLAY1 사용자 지정 값 없음 — OS 기본값)\n"
                  : L"  Avalon.Graphics: (No DISPLAY1 override — OS defaults)\n");
    }
}

void PrintSingleFontTraceReport(const std::wstring& fontQuery, bool ko) {
    FontSubstitutionSettings fs{};
    LoadFontSubstitutionSettings(fs);
    const FontSubTraceResult tr = TraceFontSubstitutionFromSettings(fs, fontQuery, 0);

    PrintW(ko ? L"\n[새옷 (saeot) 개별 폰트 렌더링 추적: '%s']\n"
              : L"\n[saeot Single-Font Rendering Trace: '%s']\n", tr.requestedFont.c_str());
    PrintW(ko ? L"  시스템 설치 여부: %s\n" : L"  Installed:        %s\n",
           tr.isInstalled
               ? (std::wstring(ko ? L"● 등록됨 (" : L"● Registered (") + tr.canonicalRequested + L")").c_str()
               : (ko ? L"○ 미설치 (시스템에 등록되지 않은 폰트 이름)" : L"○ Not installed on this system"));

    const wchar_t* styleStr =
        tr.genericStyle == SaeotFontGenericStyle::SansSerif  ? L"Sans-serif" :
        tr.genericStyle == SaeotFontGenericStyle::Serif      ? L"Serif" :
        tr.genericStyle == SaeotFontGenericStyle::FixedWidth ? L"Fixed-width" :
        (ko ? L"미분류 / 전용" : L"Unclassified / Dedicated");
    PrintW(ko ? L"  일반 스타일 분류: %s%s\n" : L"  Generic Style:    %s%s\n",
           styleStr,
           tr.isExcluded ? (ko ? L" [교체 제외: 아이콘/심볼/이모지 보호]" : L" [Excluded: icon/symbol/emoji guard]") : L"");

    std::wstring regList;
    for (size_t ri = 0; ri < kFontUnicodeRegionCount; ++ri) {
        const auto reg = static_cast<FontUnicodeRegion>(ri);
        if ((tr.coveredRegions & FontRegionBit(reg)) != 0u) {
            if (!regList.empty()) regList += L", ";
            regList += FontUnicodeRegionToCliKey(reg);
        }
    }
    PrintW(ko ? L"  지원 문자 영역:   %s\n" : L"  Unicode Regions:  %s\n",
           regList.empty() ? (ko ? L"(없음 / 알 수 없음)" : L"(none / unknown)") : regList.c_str());

    if (!fs.enabled) {
        PrintW(ko ? L"  폰트 교체 결과:   ○ 폰트 교체 마스터 스위치 꺼짐 -> 원본 유지 (%s)\n\n"
                  : L"  Substitution:     ○ Master switch OFF -> original kept (%s)\n\n",
               tr.effectiveFont.c_str());
        return;
    }

    if (tr.blockedByCycle) {
        if (tr.matchedTier == 1) {
            PrintW(ko ? L"  폰트 교체 결과:   ⚠ [무한 순환 차단] 1순위 규칙 #%zu (%s) -> 렌더링 시 미적용 (시스템 기본 '%s' 유지)\n\n"
                      : L"  Substitution:     ⚠ [BLOCKED: Circular Loop] 1st-priority Rule #%zu (%s) -> ignored at runtime (keeps '%s')\n\n",
                   tr.matchedRuleIndex, tr.cycleChainText.c_str(), tr.effectiveFont.c_str());
        } else {
            const wchar_t* tierName = (tr.matchedTier == 2)
                ? (ko ? L"2순위 윈도우 UI 시스템 폰트" : L"2nd-priority Windows UI Font")
                : (ko ? L"3순위 공통 스타일 대표 폰트" : L"3rd-priority Common Style");
            PrintW(ko ? L"  폰트 교체 결과:   ⚠ [무한 순환 차단] %s (%s) -> 렌더링 시 미적용 (시스템 기본 '%s' 유지)\n\n"
                      : L"  Substitution:     ⚠ [BLOCKED: Circular Loop] %s (%s) -> ignored at runtime (keeps '%s')\n\n",
                   tierName, tr.cycleChainText.c_str(), tr.effectiveFont.c_str());
        }
        return;
    }

    if (tr.substituted) {
        const wchar_t* tierName =
            tr.matchedTier == 1 ? (ko ? L"1순위 폰트군 별 대체 규칙" : L"1st-priority Custom Rule") :
            tr.matchedTier == 2 ? (ko ? L"2순위 윈도우 UI 시스템 폰트" : L"2nd-priority Windows UI Font") :
                                  (ko ? L"3순위 공통 스타일 대표 폰트" : L"3rd-priority Common Style");
        if (tr.matchedTier == 1) {
            PrintW(ko ? L"  폰트 교체 결과:   ● '%s' -> '%s' (%s #%zu)\n"
                      : L"  Substitution:     ● '%s' -> '%s' (%s #%zu)\n",
                   tr.requestedFont.c_str(), tr.effectiveFont.c_str(), tierName, tr.matchedRuleIndex);
        } else {
            PrintW(ko ? L"  폰트 교체 결과:   ● '%s' -> '%s' (%s)\n"
                      : L"  Substitution:     ● '%s' -> '%s' (%s)\n",
                   tr.requestedFont.c_str(), tr.effectiveFont.c_str(), tierName);
        }
        if (tr.policy.hasPolicy) {
            PrintW(ko ? L"  미커버 영역 폴백: %s\n" : L"  System Fallback:  %s\n",
                   tr.policy.fallbackToSystemDefault
                       ? (ko ? L"● 켜짐 (시스템 기본 폰트로 안전 보완)" : L"● ON (falls back to system default font)")
                       : (ko ? L"○ 꺼짐 (미지정 누락 영역은 □ 허용)" : L"○ OFF (missing glyphs allowed for unmapped regions)"));
            std::wstring fbStr;
            for (size_t ri = 0; ri < kFontUnicodeRegionCount; ++ri) {
                if (!tr.policy.regionFallbackFont[ri].empty()) {
                    if (!fbStr.empty()) fbStr += L", ";
                    fbStr += std::wstring(FontUnicodeRegionToCliKey(static_cast<FontUnicodeRegion>(ri))) +
                             L"=" + tr.policy.regionFallbackFont[ri];
                }
            }
            if (!fbStr.empty()) {
                PrintW(ko ? L"  영역별 보완 폰트: %s\n" : L"  Region Fallbacks: %s\n", fbStr.c_str());
            }
        }
        PrintRawW(L"\n");
    } else {
        PrintW(ko ? L"  폰트 교체 결과:   — 교체 규칙 해당 없음 -> 원본 유지 (%s)\n\n"
                  : L"  Substitution:     — No matching replacement rule -> original kept (%s)\n\n",
               tr.effectiveFont.c_str());
    }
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

    // Enforce strict non-overlapping ON/OFF transitions across CLI & Settings UI:
    // consecutive on/off/stop invocations are rejected immediately until the current transition finishes!
    const bool isToggleCmd =
        (cmd == L"on" || cmd == L"enable" || cmd == L"start" ||
         cmd == L"off" || cmd == L"disable" ||
         cmd == L"stop" || cmd == L"emergency-stop");
    ScopedNamedMutex cliToggleLock;
    if (isToggleCmd) {
        if (!cliToggleLock.TryAcquire(kMutexToggleOpName)) {
            PrintRawW(i18n::PickActive5(
                L"[새옷] 현재 새옷 켜기/끄기 전환 작업이 진행 중입니다. 완료된 후 다시 실행해 주세요.\n",
                L"[saeot] A start/stop transition is currently in progress. Please wait until it completes.\n",
                L"[saeot] 現在 saeot のオン／オフ切替処理を実行中です。完了後にもう一度実行してください。\n",
                L"[saeot] 当前正在执行开启/关闭切换，请等待完成后再试。\n",
                L"[saeot] 目前正在執行開啟／關閉切換，請等待完成後再試。\n"));
            outSkipUpdateBanner = true;
            return 2;
        }
    }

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
        auto L5 = [](const wchar_t* ko, const wchar_t* en, const wchar_t* ja, const wchar_t* zhCn, const wchar_t* zhTw) {
            return i18n::PickActive5(ko, en, ja, zhCn, zhTw);
        };
        const SaeotUpdateChannel ch = LoadUpdateChannelFromIni();
        const std::wstring chName = UpdateChannelToName(ch);
        const std::wstring chKey  = UpdateChannelToKey(ch);
        PrintW(L5(
            L"\n[새옷 (saeot) 업데이트 확인 · %s (%s)]\n  GitHub Releases에서 최신 버전을 조회하는 중...\n",
            L"\n[saeot Update Check · %s (%s)]\n  Checking GitHub Releases for the latest version...\n",
            L"\n[saeot アップデート確認 · %s (%s)]\n  GitHub Releases で最新バージョンを確認中...\n",
            L"\n[saeot 更新检查 · %s (%s)]\n  正在从 GitHub Releases 检查最新版本...\n",
            L"\n[saeot 更新檢查 · %s (%s)]\n  正在從 GitHub Releases 檢查最新版本...\n"),
            chName.c_str(), chKey.c_str());

        UpdateCheckResult info = CheckForLatestRelease(ch);
        if (!info.ok) {
            PrintRawW(std::wstring(L5(L"  [오류] 업데이트 확인 실패: ", L"  [ERROR] Update check failed: ", L"  [エラー] アップデート確認失敗: ", L"  [错误] 检查更新失败: ", L"  [錯誤] 檢查更新失敗: ")) + info.errorMessage + L"\n\n");
            return 1;
        }

        PrintW(L5(L"  업데이트 채널: %s (%s)\n", L"  Channel:      %s (%s)\n", L"  チャンネル:    %s (%s)\n", L"  更新通道:      %s (%s)\n", L"  更新頻道:      %s (%s)\n"),
               chName.c_str(), chKey.c_str());
        PrintW(L5(L"  현재 버전:    v%s (%s)\n", L"  Installed:    v%s (%s)\n", L"  現在の版:      v%s (%s)\n", L"  当前版本:      v%s (%s)\n", L"  目前版本:      v%s (%s)\n"),
               info.currentVersion.c_str(), GetUpdaterArchTagW());
        if (info.latestTag.empty()) {
            PrintRawW(L5(
                L"  최신 버전:    없음 (선택한 채널에 배포된 릴리스가 없습니다)\n",
                L"  Latest:       None (no release published on this channel yet)\n",
                L"  最新版:        なし（選択したチャンネルに公開されたリリースがありません）\n",
                L"  最新版本:      无（所选通道暂无已发布的版本）\n",
                L"  最新版本:      無（所選頻道尚無已發佈的版本）\n"));
        } else {
            const std::wstring relKind = i18n::Tr(info.latestIsPreRelease ? "channel.kind.beta" : "channel.kind.release");
            PrintW(L5(L"  최신 버전:    %s [%s] (%s)\n", L"  Latest:       %s [%s] (%s)\n", L"  最新版:        %s [%s] (%s)\n", L"  最新版本:      %s [%s] (%s)\n", L"  最新版本:      %s [%s] (%s)\n"),
                   info.latestTag.c_str(), relKind.c_str(), info.publishedAt.c_str());
        }
        if (!info.setupAssetName.empty()) {
            double mb = static_cast<double>(info.setupSizeBytes) / (1024.0 * 1024.0);
            PrintW(L5(L"  설치 패키지:  %s (%.2f MB)\n", L"  Package:      %s (%.2f MB)\n", L"  パッケージ:    %s (%.2f MB)\n", L"  安装包:        %s (%.2f MB)\n", L"  安裝套件:      %s (%.2f MB)\n"),
                   info.setupAssetName.c_str(), mb);
        }
        if (info.updateAvailable) {
            if (info.isChannelSwitch) {
                PrintW(L5(
                    L"\n  ★ 현재 베타 버전(v%s)을 사용 중입니다. 'saeot_cli upgrade' 명령으로 릴리스 채널의 최신 정식 버전(%s)으로 전환 설치할 수 있습니다.\n",
                    L"\n  ★ You are running a Beta build (v%s). Run 'saeot_cli upgrade' to install the latest Release (%s).\n",
                    L"\n  ★ 現在ベータ版（v%s）を使用中です。'saeot_cli upgrade' で最新正式版（%s）へ切り替えできます。\n",
                    L"\n  ★ 您当前正在使用测试版（v%s）。运行 'saeot_cli upgrade' 即可切换到最新正式版（%s）。\n",
                    L"\n  ★ 您目前正在使用測試版（v%s）。執行 'saeot_cli upgrade' 即可切換安裝最新正式版（%s）。\n"),
                    info.currentVersion.c_str(), info.latestTag.c_str());
            } else {
                PrintRawW(L5(
                    L"\n  ★ 새 버전이 있습니다! 'saeot_cli upgrade' 명령으로 바로 업그레이드할 수 있습니다.\n",
                    L"\n  ★ A newer version is available! Run 'saeot_cli upgrade' to upgrade now.\n",
                    L"\n  ★ 新しいバージョンがあります！'saeot_cli upgrade' ですぐにアップグレードできます。\n",
                    L"\n  ★ 发现新版本！运行 'saeot_cli upgrade' 即可立即升级。\n",
                    L"\n  ★ 發現新版本！執行 'saeot_cli upgrade' 即可立即升級。\n"));
            }
            if (!info.releaseUrl.empty()) {
                PrintW(L"  URL: %s\n", info.releaseUrl.c_str());
            }
            PrintRawW(L"\n");
        } else {
            PrintRawW(L5(
                L"\n  ✓ 선택한 채널의 최신 버전을 사용 중입니다.\n\n",
                L"\n  ✓ You are already running the latest version on this channel.\n\n",
                L"\n  ✓ 選択中のチャンネルの最新バージョンを使用中です。\n\n",
                L"\n  ✓ 当前已是所选通道的最新版本。\n\n",
                L"\n  ✓ 目前已是所選頻道的最新版本。\n\n"));
        }
        return 0;
    }

    if (cmd == L"upgrade") {
        outSkipUpdateBanner = true;
        auto L5 = [](const wchar_t* ko, const wchar_t* en, const wchar_t* ja, const wchar_t* zhCn, const wchar_t* zhTw) {
            return i18n::PickActive5(ko, en, ja, zhCn, zhTw);
        };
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

        PrintW(L5(
            L"\n[새옷 (saeot) 업그레이드 · %s (%s)]\n  GitHub Releases에서 최신 버전을 확인하는 중...\n",
            L"\n[saeot Upgrade · %s (%s)]\n  Checking GitHub Releases for a newer version...\n",
            L"\n[saeot アップグレード · %s (%s)]\n  GitHub Releases で新しいバージョンを確認中...\n",
            L"\n[saeot 升级 · %s (%s)]\n  正在从 GitHub Releases 检查新版本...\n",
            L"\n[saeot 升級 · %s (%s)]\n  正在從 GitHub Releases 檢查新版本...\n"),
            chName.c_str(), chKey.c_str());

        UpdateCheckResult info = CheckForLatestRelease(ch);
        if (!info.ok) {
            PrintRawW(std::wstring(L5(L"  [오류] 업데이트 확인 실패: ", L"  [ERROR] Update check failed: ", L"  [エラー] アップデート確認失敗: ", L"  [错误] 检查更新失败: ", L"  [錯誤] 檢查更新失敗: ")) + info.errorMessage + L"\n\n");
            return 1;
        }

        PrintW(L5(L"  업데이트 채널: %s (%s)\n", L"  Channel:      %s (%s)\n", L"  チャンネル:    %s (%s)\n", L"  更新通道:      %s (%s)\n", L"  更新頻道:      %s (%s)\n"),
               chName.c_str(), chKey.c_str());
        PrintW(L5(L"  현재 버전:    v%s (%s)\n", L"  Installed:    v%s (%s)\n", L"  現在の版:      v%s (%s)\n", L"  当前版本:      v%s (%s)\n", L"  目前版本:      v%s (%s)\n"),
               info.currentVersion.c_str(), GetUpdaterArchTagW());
        if (info.latestTag.empty()) {
            PrintRawW(L5(
                L"  최신 버전:    없음 (선택한 채널에 배포된 릴리스가 없습니다)\n",
                L"  Latest:       None (no release published on this channel yet)\n",
                L"  最新版:        なし（選択したチャンネルに公開されたリリースがありません）\n",
                L"  最新版本:      无（所选通道暂无已发布的版本）\n",
                L"  最新版本:      無（所選頻道尚無已發佈的版本）\n"));
        } else {
            const std::wstring relKind = i18n::Tr(info.latestIsPreRelease ? "channel.kind.beta" : "channel.kind.release");
            PrintW(L5(L"  최신 버전:    %s [%s] (%s)\n", L"  Latest:       %s [%s] (%s)\n", L"  最新版:        %s [%s] (%s)\n", L"  最新版本:      %s [%s] (%s)\n", L"  最新版本:      %s [%s] (%s)\n"),
                   info.latestTag.c_str(), relKind.c_str(), info.publishedAt.c_str());
        }

        if (!info.updateAvailable) {
            PrintRawW(L5(
                L"\n  ✓ 이미 선택한 채널의 최신 버전을 사용 중입니다.\n\n",
                L"\n  ✓ Already running the latest version on this channel.\n\n",
                L"\n  ✓ すでに選択中のチャンネルの最新バージョンです。\n\n",
                L"\n  ✓ 当前已是所选通道的最新版本。\n\n",
                L"\n  ✓ 目前已是所選頻道的最新版本。\n\n"));
            return 0;
        }
        if (info.setupDownloadUrl.empty()) {
            PrintRawW(L5(
                L"\n  [오류] 현재 아키텍처에 맞는 설치 패키지(*-setup.exe)를 찾을 수 없습니다.\n\n",
                L"\n  [ERROR] No matching installer package (*-setup.exe) found for this architecture.\n\n",
                L"\n  [エラー] このアーキテクチャ向けのインストーラー（*-setup.exe）が見つかりません。\n\n",
                L"\n  [错误] 未找到适用于当前架构的安装包（*-setup.exe）。\n\n",
                L"\n  [錯誤] 找不到適用於目前架構的安裝程式（*-setup.exe）。\n\n"));
            return 1;
        }

        double mb = static_cast<double>(info.setupSizeBytes) / (1024.0 * 1024.0);
        PrintW(L5(L"  패키지:       %s (%.2f MB)\n", L"  Package:      %s (%.2f MB)\n", L"  パッケージ:    %s (%.2f MB)\n", L"  安装包:        %s (%.2f MB)\n", L"  安裝套件:      %s (%.2f MB)\n"),
               info.setupAssetName.c_str(), mb);

        if (checkOnly) {
            PrintRawW(L5(
                L"\n  (--check-only 모드: 다운로드를 건너뜁니다.)\n\n",
                L"\n  (--check-only mode: skipping download.)\n\n",
                L"\n  (--check-only モード: ダウンロードをスキップします。)\n\n",
                L"\n  （--check-only 模式：跳过下载。）\n\n",
                L"\n  （--check-only 模式：略過下載。）\n\n"));
            return 0;
        }

        if (!autoYes) {
            if (info.isChannelSwitch) {
                PrintW(L5(
                    L"\n  현재 베타 버전(v%s)에서 최신 정식 버전(%s)으로 전환 설치하시겠습니까? (정식 버전 사용자 약관 자동 동의) [Y/n]: ",
                    L"\n  Switch from Beta (v%s) to the latest Release (%s)? (Release Version User Terms auto-accepted) [Y/n]: ",
                    L"\n  ベータ版（v%s）から最新正式版（%s）へ切り替えますか？（正式版利用規約に自動同意） [Y/n]: ",
                    L"\n  要从测试版（v%s）切换安装最新正式版（%s）吗？（自动同意正式版用户条款）[Y/n]: ",
                    L"\n  要從測試版（v%s）切換安裝最新正式版（%s）嗎？（自動同意正式版使用者條款）[Y/n]: "),
                    info.currentVersion.c_str(), info.latestTag.c_str());
            } else if (info.latestIsPreRelease) {
                PrintRawW(L5(
                    L"\n  업그레이드를 진행하시겠습니까? (베타 버전 사용자 약관 자동 동의) [Y/n]: ",
                    L"\n  Proceed with upgrade? (Beta Version User Terms auto-accepted) [Y/n]: ",
                    L"\n  アップグレードを続行しますか？（ベータ版利用規約に自動同意） [Y/n]: ",
                    L"\n  是否继续升级？（自动同意测试版用户条款）[Y/n]: ",
                    L"\n  是否繼續升級？（自動同意測試版使用者條款）[Y/n]: "));
            } else {
                PrintRawW(L5(
                    L"\n  업그레이드를 진행하시겠습니까? (정식 버전 사용자 약관 자동 동의) [Y/n]: ",
                    L"\n  Proceed with upgrade? (Release Version User Terms auto-accepted) [Y/n]: ",
                    L"\n  アップグレードを続行しますか？（正式版利用規約に自動同意） [Y/n]: ",
                    L"\n  是否继续升级？（自动同意正式版用户条款）[Y/n]: ",
                    L"\n  是否繼續升級？（自動同意正式版使用者條款）[Y/n]: "));
            }
            wchar_t ansBuf[16]{};
            if (fgetws(ansBuf, _countof(ansBuf), stdin)) {
                wchar_t c = towlower(ansBuf[0]);
                if (c == L'n') {
                    PrintRawW(L5(L"  업그레이드가 취소되었습니다.\n\n", L"  Upgrade cancelled.\n\n", L"  アップグレードをキャンセルしました。\n\n", L"  已取消升级。\n\n", L"  已取消升級。\n\n"));
                    return 0;
                }
            }
        }

        // Snapshot all currently hooked non-saeot processes BEFORE upgrading
        const auto preHooked = EnumerateHookedProcesses();

        int lastPct = -1;
        std::wstring localSetupPath, dlErr;
        PrintRawW(L5(
            L"  설치 패키지 다운로드 및 SHA-256 무결성 검증 중...\n",
            L"  Downloading installer package & verifying SHA-256 checksum...\n",
            L"  インストーラーをダウンロードして SHA-256 を検証中...\n",
            L"  正在下载安装包并校验 SHA-256 完整性...\n",
            L"  正在下載安裝套件並驗證 SHA-256 檢查碼...\n"));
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
            PrintRawW(std::wstring(L5(L"  [오류] 다운로드/검증 실패: ", L"  [ERROR] Download/verification failed: ", L"  [エラー] ダウンロード／検証失敗: ", L"  [错误] 下载或校验失败: ", L"  [錯誤] 下載或驗證失敗: ")) + dlErr + L"\n\n");
            return 1;
        }
        PrintRawW(L5(
            L"  ✓ 다운로드 및 SHA-256 검증 완료. 관리자 설치기를 실행합니다...\n",
            L"  ✓ Download & SHA-256 verification passed. Launching administrator installer...\n",
            L"  ✓ ダウンロードと SHA-256 検証が完了しました。管理者インストーラーを起動します...\n",
            L"  ✓ 下载与 SHA-256 校验通过，正在启动管理员安装程序...\n",
            L"  ✓ 下載與 SHA-256 驗證通過，正在啟動系統管理員安裝程式...\n"));

        const SaeotInstallStatus instSt = QuerySaeotInstallStatus(0);
        const std::wstring targetDir = instSt.hasOfficialInstallRecord
            ? instSt.registeredInstallDir
            : GetDefaultOfficialInstallDir();

        DWORD setupExit = 1;
        std::wstring launchErr;
        if (!LaunchUpgradeInstallerElevated(localSetupPath, targetDir, /*cliMode=*/true, /*waitForExit=*/true, &setupExit, launchErr)) {
            PrintRawW(std::wstring(L5(L"  [오류] 설치기 실행 실패: ", L"  [ERROR] Failed to launch installer: ", L"  [エラー] インストーラー起動失敗: ", L"  [错误] 启动安装程序失败: ", L"  [錯誤] 啟動安裝程式失敗: ")) + launchErr + L"\n\n");
            return 1;
        }
        if (setupExit != 0) {
            PrintW(L5(
                L"  [오류] 설치기가 오류 코드 %lu로 종료되었습니다.\n\n",
                L"  [ERROR] Installer exited with code %lu.\n\n",
                L"  [エラー] インストーラーがエラーコード %lu で終了しました。\n\n",
                L"  [错误] 安装程序以错误代码 %lu 退出。\n\n",
                L"  [錯誤] 安裝程式以錯誤碼 %lu 結束。\n\n"), setupExit);
            return 1;
        }

        ClearCachedUpdateCheck();
        PrintW(L5(
            L"\n  ✓ 새옷 (saeot) %s 업그레이드가 완료되었습니다! (%s)\n",
            L"\n  ✓ saeot upgraded cleanly to %s! (%s)\n",
            L"\n  ✓ saeot を %s へ正常にアップグレードしました！ (%s)\n",
            L"\n  ✓ saeot 已成功升级至 %s！（%s）\n",
            L"\n  ✓ saeot 已成功升級至 %s！（%s）\n"),
            info.latestTag.c_str(), targetDir.c_str());

        const auto needRestart = FilterStillRunningHookedProcesses(preHooked);
        if (needRestart.empty()) {
            PrintRawW(L5(
                L"\n  [재시작 필요 프로세스] 없음 — 모든 구성 요소가 즉시 최신 버전으로 동작 중입니다.\n\n",
                L"\n  [Processes Requiring Restart] None — all components are running the latest version.\n\n",
                L"\n  [再起動が必要なプロセス] なし — すべてのコンポーネントが最新バージョンで動作中です。\n\n",
                L"\n  [需要重启的进程] 无 — 所有组件均已运行最新版本。\n\n",
                L"\n  [需要重新啟動的處理程序] 無 — 所有元件皆已執行最新版本。\n\n"));
        } else {
            PrintW(L5(
                L"\n  [재시작이 필요한 프로세스 목록 (%zu개)]\n",
                L"\n  [Processes Requiring Restart (%zu)]\n",
                L"\n  [再起動が必要なプロセス一覧 (%zu 件)]\n",
                L"\n  [需要重启的进程列表 (%zu 个)]\n",
                L"\n  [需要重新啟動的處理程序清單 (%zu 個)]\n"), needRestart.size());
            PrintRawW(L5(
                L"  아래 실행 중인 앱들은 업그레이드 이전 훅 DLL을 사용 중입니다. 재시작 시 새 버전이 적용됩니다.\n",
                L"  The running apps below still use the previous hook DLL. Restart them to load the new version.\n",
                L"  以下の実行中アプリは旧フック DLL を使用中です。再起動すると新バージョンが適用されます。\n",
                L"  以下正在运行的应用仍在使用旧版钩子 DLL，重启后即可加载新版本。\n",
                L"  以下執行中的應用程式仍在使用舊版掛鉤 DLL，重新啟動後即可載入新版本。\n"));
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
            const std::wstring activeLang = i18n::GetActiveLanguageCode();
            PrintW(L"  ----------------------------------------------------------------------------------------------------\n");
            for (size_t i = 0; i < records.size(); ++i) {
                const auto& r = records[i];
                DiagUserExplanation ex = ExplainDiagFailureForUser(r, activeLang);
                PrintW(L"  %2zu) [%s] %-5s %s/%s | %s (PID %lu, %s)",
                    i + 1, r.ts.c_str(), r.level.c_str(), r.category.c_str(), r.event.c_str(),
                    r.proc.empty() ? L"?" : r.proc.c_str(), r.pid, r.arch.empty() ? L"?" : r.arch.c_str());
                if (r.win32Error != 0) PrintW(L" | win32=%lu", r.win32Error);
                if (!r.hresultHex.empty()) PrintW(L" | hr=%s", r.hresultHex.c_str());
                if (!r.exceptionHex.empty()) PrintW(L" | exc=%s", r.exceptionHex.c_str());
                PrintW(L"\n");
                PrintW(i18n::Pick5(activeLang, L"      [요약] %s\n", L"      [Summary] %s\n", L"      [概要] %s\n", L"      [摘要] %s\n", L"      [摘要] %s\n"), ex.summary.c_str());
                if (!ex.codeLabel.empty() && !ex.codeExplain.empty()) {
                    PrintW(i18n::Pick5(activeLang, L"      [오류 코드] %s — %s\n", L"      [Error Code] %s — %s\n", L"      [エラーコード] %s — %s\n", L"      [错误代码] %s — %s\n", L"      [錯誤碼] %s — %s\n"),
                        ex.codeLabel.c_str(), ex.codeExplain.c_str());
                }
                if (!ex.actionHint.empty()) {
                    PrintW(i18n::Pick5(activeLang, L"      [권장 조치] %s\n", L"      [Action] %s\n", L"      [推奨対処] %s\n", L"      [建议操作] %s\n", L"      [建議處置] %s\n"), ex.actionHint.c_str());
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
        const bool ko = (i18n::GetActiveLanguageCode() == L"ko");
        bool briefMode = false;
        std::wstring traceFontQuery;
        for (int i = 2; i < argc; ++i) {
            std::wstring a = argv[i] ? argv[i] : L"";
            std::wstring low = a;
            std::transform(low.begin(), low.end(), low.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
            if (low == L"--brief" || low == L"-b" || low == L"brief" || low == L"short") {
                briefMode = true;
            } else if ((low == L"--font" || low == L"-f" || low == L"font" || low == L"trace") && i + 1 < argc) {
                traceFontQuery = argv[++i];
            } else if (low.rfind(L"--font=", 0) == 0) {
                traceFontQuery = a.substr(7);
            }
        }

        if (!traceFontQuery.empty()) {
            PrintSingleFontTraceReport(traceFontQuery, ko);
            return 0;
        }

        SaeotConfig savedCfg = MakePresetConfig(kDefaultPreset);
        SaeotGeneralSettings savedGen{};
        std::vector<std::wstring> userExclusions;
        LoadConfigFromIni(GetDefaultConfigPath(), savedCfg, &userExclusions, &savedGen);

        FontSubstitutionSettings fs{};
        LoadFontSubstitutionSettings(fs);

        SharedControlHandle sh;
        const bool daemonRunning = sh.OpenExisting(true) && IsDaemonAlive(sh);
        auto* s = daemonRunning ? sh.Get() : nullptr;
        const bool renderingActive = daemonRunning && sh.IsRenderingActive();
        const SaeotConfig& effCfg = daemonRunning ? s->config : savedCfg;
        const SaeotChromiumBoostMode effBoost = daemonRunning ? sh.GetChromiumBoostMode() : savedGen.chromiumBoostMode;

        PrintRawW(L"\n========================================================================\n");
        PrintW(ko ? L"  새옷 (saeot) v%s [%s · %s] — 종합 폰트 렌더링 상태 리포트\n"
                  : L"  saeot (새옷) v%s [%s · %s] — Full Font Rendering Status Report\n",
               kAppVersionW, kAppIsBetaBuild ? L"Beta" : L"Release", GetUpdaterArchTagW());
        PrintRawW(L"========================================================================\n");

        // --- [1/6] Engine, Service & Install State ---
        PrintW(ko ? L"\n[1/6] 엔진 · 서비스 · 설치 상태\n" : L"\n[1/6] Engine, Service & Install State\n");
        PrintPrivilegeBanner();
        PrintRawW(i18n::TrFmt("cli.status.lang", i18n::GetLanguagePreference().c_str(), i18n::GetActiveLanguageCode().c_str()));
        {
            const std::wstring themePref = LoadUiThemeFromIni();
            const std::wstring themeName = UiThemeToName(themePref);
            const bool effDark = ResolveEffectiveUiDarkMode(themePref, false);
            const std::wstring activeLabel = effDark ? i18n::Tr("theme.short.dark") : i18n::Tr("theme.short.light");
            PrintRawW(i18n::TrFmt("cli.status.theme", themeName.c_str(), activeLabel.c_str()));
        }
        if (!daemonRunning) {
            PrintRawW(i18n::Tr("cli.status.stopped"));
        } else {
            const std::wstring stateStr = renderingActive ? i18n::Tr("cli.status.active_val") : i18n::Tr("cli.status.inactive_val");
            const std::wstring privStr  = s->serviceElevated ? i18n::Tr("cli.status.priv_admin") : i18n::Tr("cli.status.priv_user");
            PrintRawW(i18n::TrFmt("cli.status.state", stateStr.c_str()));
            PrintRawW(i18n::TrFmt("cli.status.priv", privStr.c_str(), sh.IsGlobalNamespace() ? L"Global" : L"Local"));
            PrintW(ko ? L"  공유 IPC 세대:  gen=%ld (서비스 PID %ld / 트레이 PID %ld)\n"
                      : L"  Shared IPC:     gen=%ld (Service PID %ld / Tray PID %ld)\n",
                   s->generation, s->servicePid, s->trayPid);
        }
        {
            const DWORD svcPid = (s && s->servicePid > 0) ? static_cast<DWORD>(s->servicePid) : 0u;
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
        {
            const SaeotUpdateChannel curCh = LoadUpdateChannelFromIni();
            PrintRawW(i18n::TrFmt("cli.status.channel",
                UpdateChannelToName(curCh).c_str(),
                UpdateChannelToKey(curCh).c_str()));
        }

        // --- [2/6] Rendering Pipeline, Optical Tuning & OS Registry Sync ---
        PrintW(ko ? L"\n[2/6] 렌더링 파이프라인 · 광학 · OS 레지스트리\n"
                  : L"\n[2/6] Rendering Pipeline, Optical Tuning & OS Registry\n");
        {
            const std::wstring pName   = PresetToName(static_cast<SaeotPreset>(effCfg.preset));
            const std::wstring mName   = RenderModeToName(static_cast<SaeotRenderMode>(effCfg.renderMode));
            const std::wstring hName   = HintingModeToName(static_cast<SaeotHintingMode>(effCfg.hintingMode));
            const std::wstring lName   = LcdFilterModeToName(static_cast<SaeotLcdFilterMode>(effCfg.lcdFilterMode));
            const std::wstring tbStr   = effCfg.enableTitlebarEmoji ? i18n::Tr("cli.status.tb_on") : i18n::Tr("cli.status.tb_off");
            const std::wstring ebdtStr = effCfg.ignoreEmbeddedBitmaps ? i18n::Tr("cli.status.ebdt_on") : i18n::Tr("cli.status.ebdt_off");
            PrintRawW(i18n::TrFmt("cli.status.style", pName.c_str()));
            PrintRawW(i18n::TrFmt("cli.status.pixel", mName.c_str(), hName.c_str(), effCfg.subpixelPhases, lName.c_str()));
            PrintRawW(i18n::TrFmt("cli.status.tuning", effCfg.stemDarkeningStrength, effCfg.gamma, effCfg.darkTextContrast, effCfg.lightTextContrast));
            PrintW(ko ? L"  컬러 이모지:    %s\n" : L"  Color Emoji:    %s\n",
                   effCfg.enableColorEmoji ? (ko ? L"● 켜짐 (COLRv1/COLRv0/sbix/CBDT)" : L"● Enabled (COLRv1/COLRv0/sbix/CBDT)")
                                           : (ko ? L"○ 꺼짐" : L"○ Disabled"));
            PrintRawW(i18n::TrFmt("cli.status.titlebar", tbStr.c_str()));
            PrintRawW(i18n::TrFmt("cli.status.ebdt", ebdtStr.c_str()));
            PrintRawW(i18n::TrFmt("cli.status.chromium_boost",
                ChromiumBoostModeToName(effBoost).c_str(),
                ChromiumBoostModeToKey(effBoost).c_str()));
            {
                const SaeotNfdRenderMode effNfd = (s && daemonRunning) ? sh.GetNfdRenderMode() : savedGen.nfdRenderMode;
                PrintW(ko ? L"  NFD→NFC 표시:   %s (%s)\n" : L"  NFD->NFC Render:%s (%s)\n",
                       NfdRenderModeToName(effNfd).c_str(),
                       NfdRenderModeToKey(effNfd).c_str());
                PrintW(ko ? L"  클립보드 NFD:   %s (%s)\n" : L"  Clipboard NFD:  %s (%s)\n",
                       ClipboardNfdModeToName(savedGen.clipboardNfdMode).c_str(),
                       ClipboardNfdModeToKey(savedGen.clipboardNfdMode).c_str());
            }
            if (!briefMode) {
                PrintLiveDesktopRegistrySummary(ko);
                std::wstring rebootReason;
                bool rebootRestored = false;
                if (IsLegacyRebootPendingInCurrentBoot(&rebootReason, &rebootRestored)) {
                    PrintW(ko ? L"  레거시 UI 동기화: ⚠ 시스템 재시작 권장 (%s — %s)\n"
                              : L"  Legacy UI Sync: ⚠ System restart recommended (%s — %s)\n",
                           rebootRestored ? (ko ? L"기본값 복원 대기" : L"native restore pending")
                                          : (ko ? L"변경 적용 대기" : L"changes pending"),
                           rebootReason.empty() ? L"WindowMetrics / FontSubstitutes" : rebootReason.c_str());
                } else {
                    std::vector<std::wstring> pendingHklm;
                    if (NativeRegistryGuard::CheckLegacyFontSubstitutesPendingAdmin(fs, renderingActive || savedGen.enabled, &pendingHklm)) {
                        PrintW(ko ? L"  레거시 UI 동기화: ▲ HKLM FontSubstitutes 관리자 동기화 대기 중 (%zu개 키)\n"
                                  : L"  Legacy UI Sync: ▲ HKLM FontSubstitutes awaiting elevated sync (%zu key(s))\n",
                               pendingHklm.size());
                    } else {
                        PrintW(ko ? L"  레거시 UI 동기화: ✓ 정상 (재부팅 대기 없음)\n"
                                  : L"  Legacy UI Sync: ✓ Synced (no reboot pending)\n");
                    }
                }
            }
        }

        // --- [3/6] Mirror Caches & Built-in Symbols Font ---
        PrintW(ko ? L"\n[3/6] 미러 캐시 · 내장 심볼 폰트\n"
                  : L"\n[3/6] Mirror Caches & Built-in Symbols Font\n");
        {
            const uint32_t curTier = ComputeHanjaBoostTier(effCfg, effBoost);
            const EbdtMirrorSummary ms = InspectSystemEbdtMirrorStatus(false, curTier);
            if (ms.totalFonts == 0) {
                PrintRawW(i18n::Tr("cli.status.ebdt_mirror_empty"));
            } else if (renderingActive && effCfg.ignoreEmbeddedBitmaps != 0) {
                if (ms.AllValid()) {
                    PrintRawW(i18n::TrFmt("cli.status.ebdt_mirror_valid", ms.validCount, ms.totalFonts, s ? s->totalEbdtMirrorRedirects : 0LL));
                } else {
                    PrintRawW(i18n::TrFmt("cli.status.ebdt_mirror_warn", ms.validCount, ms.totalFonts));
                }
            } else {
                PrintRawW(i18n::TrFmt("cli.status.ebdt_mirror_standby", ms.validCount, ms.totalFonts));
            }

            if (!briefMode) {
                const std::wstring unhintProg = GetSaeotDataDir() + L"\\unhint_cache";
                const std::wstring unhintUser = GetSaeotUserDataDir() + L"\\unhint_cache";
                const size_t unhintCount = std::max(CountFontFilesInDir(unhintProg), CountFontFilesInDir(unhintUser));
                PrintW(ko ? L"  무힌팅 미러:    %zu개 폰트 캐시됨 (Chromium/Edge gasp 0x000A · 한자 보강 단계 %u)\n"
                          : L"  Unhint Cache:   %zu mirrored font(s) cached (Chromium/Edge gasp 0x000A · Hanja tier %u)\n",
                       unhintCount, curTier);

                const bool symReg = IsSaeotSymbolsFontRegistered();
                const std::wstring symPath = ResolveExistingSaeotSymbolsFontPath();
                PrintW(ko ? L"  플랫폼 심볼:    %s (애플 로고/키보드 · 닌텐도 · 리눅스 펭귄%s%s)\n"
                          : L"  Platform Syms:  %s (Apple Logo/Keys · Nintendo · Linux Tux%s%s)\n",
                       symReg ? (ko ? L"● 등록·활성" : L"● Registered & Active") : (ko ? L"○ 비활성" : L"○ Inactive"),
                       symPath.empty() ? L"" : L" | ",
                       symPath.empty() ? L"" : symPath.c_str());
            }
        }

        // --- [4/6] Font Substitution (3-Tier Priority, Missing Regions & Circular-Loop Diagnostics) ---
        PrintW(ko ? L"\n[4/6] 폰트 교체 (3단계 우선순위 · 누락 영역 · 무한 순환 검사)\n"
                  : L"\n[4/6] Font Substitution (3-Tier Priority · Missing Regions · Cycle Check)\n");
        if (briefMode) {
            const FontSubCycleReport cyc = AnalyzeFontSubstitutionCycles(fs);
            size_t blkCnt = 0;
            for (const auto& iss : cyc.issues) if (iss.blocksAtRuntime) ++blkCnt;
            if (fs.enabled) {
                const std::wstring cStr = fs.commonStyleEnabled ? i18n::Tr("gui.toggle.on") : i18n::Tr("gui.toggle.off");
                PrintRawW(i18n::TrFmt("cli.status.fontsub_on", cStr.c_str(), fs.rules.size()));
            } else {
                PrintRawW(i18n::TrFmt("cli.status.fontsub_off", fs.rules.size()));
            }
            if (blkCnt > 0) PrintRawW(i18n::TrFmt("cli.fontsub.cycle_found", blkCnt));
            else PrintRawW(i18n::Tr("cli.fontsub.cycle_ok"));
        } else {
            PrintFontSubStatusReport(fs, /*includeHeader=*/false);
        }

        // --- [5/6] Process Hooking & Rendering Telemetry ---
        PrintW(ko ? L"\n[5/6] 프로세스 후킹 · 렌더링 통계\n"
                  : L"\n[5/6] Process Hooking & Rendering Telemetry\n");
        if (daemonRunning) {
            PrintRawW(i18n::TrFmt("cli.status.procs", s->activeHookedProcesses, s->servicePid, s->trayPid));
            if (s->cigProtectedProcesses > 0) {
                PrintRawW(i18n::TrFmt("cli.status.cig", s->cigProtectedProcesses));
            }
            PrintRawW(i18n::TrFmt("cli.status.stats", s->totalGlyphsRendered, s->totalGdiCalls, s->totalDWriteCalls, s->totalFaultFallbacks));
        } else {
            PrintW(ko ? L"  실행 중인 엔진 없음 — 실시간 후킹·글리프 카운터가 비활성 상태입니다.\n"
                      : L"  Engine not running — live hooking & glyph telemetry inactive.\n");
        }
        if (!briefMode) {
            const SessionProcessRollup rollup = CollectSessionProcessRollup(userExclusions);
            PrintW(ko ? L"  세션 앱 분포:   전체 GUI/폰트 앱 %d개 (후킹됨 %d | CIG/ACG %d | 샌드박스 %d | 제외 %d | 미후킹 %d)\n"
                      : L"  Session Apps:   %d GUI/font app(s) (Hooked %d | CIG/ACG %d | Sandbox %d | Excluded %d | Unhooked %d)\n",
                   rollup.totalGuiOrFont, rollup.hooked, rollup.cigAvalon,
                   rollup.sandboxLocked, rollup.excluded, rollup.unhooked);
            PrintW(ko ? L"  사용자 제외 앱: %zu개 ('saeot_cli diagnose'로 프로세스별 상세 확인)\n"
                      : L"  User Exclusions: %zu app(s) (run 'saeot_cli diagnose' for per-process details)\n",
                   userExclusions.size());
        }

        // --- [6/6] Compatibility Diagnostics & Error Logs ---
        {
            SystemIconSettings sysIcons{};
            LoadSystemIconSettings(sysIcons);
            const LiveShellIconsRegistryState liveIcons = QueryLiveShellIconsRegistryState();
            PrintW(ko ? L"  시스템 아이콘:  바로가기 [16:%s / 32:%s / 48:%s / 96+:%s] · 관리자 방패 [16:%s / 32:%s / 48:%s / 96+:%s] (Shell Icons 29=%s, 77=%s)\n"
                      : L"  System Icons:   Shortcut [16:%s / 32:%s / 48:%s / 96+:%s] | UAC Shield [16:%s / 32:%s / 48:%s / 96+:%s] (Shell Icons 29=%s, 77=%s)\n",
                   ShellOverlayStyleToToken(sysIcons.shortcut.At(ShellIconSizeTier::Small16)),
                   ShellOverlayStyleToToken(sysIcons.shortcut.At(ShellIconSizeTier::Medium32)),
                   ShellOverlayStyleToToken(sysIcons.shortcut.At(ShellIconSizeTier::Large48)),
                   ShellOverlayStyleToToken(sysIcons.shortcut.At(ShellIconSizeTier::ExtraLarge96)),
                   ShellOverlayStyleToToken(sysIcons.shield.At(ShellIconSizeTier::Small16)),
                   ShellOverlayStyleToToken(sysIcons.shield.At(ShellIconSizeTier::Medium32)),
                   ShellOverlayStyleToToken(sysIcons.shield.At(ShellIconSizeTier::Large48)),
                   ShellOverlayStyleToToken(sysIcons.shield.At(ShellIconSizeTier::ExtraLarge96)),
                   liveIcons.hasShortcutOverride ? L"custom" : L"default",
                   liveIcons.hasShieldOverride   ? L"custom" : L"default");
        }
        {
            MacInputSettings mi{};
            LoadMacInputSettings(mi);
            const bool isKr106 = IsKorean103106Keyboard();
            const std::wstring charsTrig = MacInputTriggerKeyToDisplayName(mi.specialCharsTrigger, isKr106);
            const std::wstring subTrig   = MacInputTriggerKeyToDisplayName(mi.subwordTrigger, isKr106);
            const std::wstring subFb     = MacSubwordFallbackModeToDisplayName(mi.subwordFallbackMode);
            PrintW(ko ? L"\n[macOS 키 입력 지원 · 실험적 기능]\n" : L"\n[macOS Keyboard Input · Experimental]\n");
            PrintW(ko ? L"  특수문자 단축키: %s | 트리거: %s | 활성 단축키: %zu/94 | 예외 앱: %zu개\n"
                      : L"  Special Chars:  %s | Trigger: %s | Enabled: %zu/94 | Excluded: %zu\n",
                   mi.specialCharsEnabled ? (ko ? L"● 켜짐" : L"● Enabled") : (ko ? L"○ 꺼짐" : L"○ Disabled"),
                   charsTrig.c_str(), mi.EnabledShortcutCount(), mi.specialCharsExcludedApps.size());
            PrintW(ko ? L"  서브워드 이동:  %s | 트리거: %s | UIA 불가 시: %s | 예외 앱: %zu개\n"
                      : L"  Subword Nav:    %s | Trigger: %s | UIA Fallback: %s | Excluded: %zu\n",
                   mi.subwordNavEnabled ? (ko ? L"● 켜짐" : L"● Enabled") : (ko ? L"○ 꺼짐" : L"○ Disabled"),
                   subTrig.c_str(), subFb.c_str(), mi.subwordExcludedApps.size());
            if (mi.IsAnyFeatureEnabled()) {
                if (!daemonRunning || !s) {
                    PrintW(ko ? L"  키보드 훅 상태: ⚠ 백그라운드 엔진(saeot_svc)이 실행 중이지 않음 ('saeot_cli on' 필요)\n"
                              : L"  Keyboard Hook:  ⚠ Background service (saeot_svc) not running (run 'saeot_cli on')\n");
                } else {
                    const SaeotMacInputRuntimeState mst = sh.GetMacInputRuntimeState();
                    if (mst == kMacInputStateActive) {
                        PrintW(ko ? L"  키보드 훅 상태: ● 활성 (WH_KEYBOARD_LL 정상 동작 중)\n"
                                  : L"  Keyboard Hook:  ● Active (WH_KEYBOARD_LL running)\n");
                    } else if (mst == kMacInputStateSuspendedAc) {
                        const std::wstring blk = s->macInputBlocker[0] ? std::wstring(s->macInputBlocker) : L"game/anti-cheat";
                        PrintW(ko ? L"  키보드 훅 상태: ⚠ 실행 중인 게임/안티치트 감지로 일시 정지됨 (%s)\n"
                                  : L"  Keyboard Hook:  ⚠ Paused while active game/anti-cheat runs (%s)\n",
                               blk.c_str());
                    } else if (mst == kMacInputStateHookFailed) {
                        PrintW(ko ? L"  키보드 훅 상태: ✗ WH_KEYBOARD_LL 설치 실패 (Win32 err=%ld)\n"
                                  : L"  Keyboard Hook:  ✗ SetWindowsHookExW(WH_KEYBOARD_LL) failed (Win32 err=%ld)\n",
                               s->macInputLastError);
                    } else if (mst == kMacInputStateServicePaused) {
                        PrintW(ko ? L"  키보드 훅 상태: ○ 대기 중 (새옷 주 엔진이 꺼져 있음)\n"
                                  : L"  Keyboard Hook:  ○ Standby (saeot main engine is paused)\n");
                    } else if (mst == kMacInputStateNonInteractive) {
                        PrintW(ko ? L"  키보드 훅 상태: ✗ 비대화형 Session 0에서 실행 중 — 데스크톱 훅 설치 불가\n"
                                  : L"  Keyboard Hook:  ✗ Running in non-interactive Session 0 — desktop hook unavailable\n");
                    } else {
                        PrintW(ko ? L"  키보드 훅 상태: ○ 동기화 대기 중\n"
                                  : L"  Keyboard Hook:  ○ Pending sync\n");
                    }
                }
            }
        }

        PrintW(ko ? L"\n[6/6] 호환성 진단 · 오류 로그\n"
                  : L"\n[6/6] Compatibility Diagnostics & Error Logs\n");
        {
            std::vector<DiagFailureRecord> recs;
            size_t diskTotal = 0;
            ReadRecentDiagFailures(1, recs, &diskTotal);
            const size_t sharedTotal = (s && s->totalDiagFailures > 0) ? static_cast<size_t>(s->totalDiagFailures) : 0u;
            const size_t effectiveTotal = std::max(diskTotal, sharedTotal);
            PrintW(ko ? L"  추적 로그(전체): %s\n" : L"  Trace Log:      %s\n",
                   savedGen.enableTraceLog ? (ko ? L"켜짐 (saeot_diag.jsonl)" : L"Enabled (saeot_diag.jsonl)")
                                           : (ko ? L"꺼짐 (기본값 · 오류 전용 saeot_errors.jsonl만 기록)" : L"Off (default · errors-only saeot_errors.jsonl)"));
            if (effectiveTotal > 0) {
                const std::wstring dProc = !recs.empty() ? recs.front().proc : (s ? std::wstring(s->lastDiagProcess) : L"unknown");
                const std::wstring dEvt  = !recs.empty() ? recs.front().event : (s ? std::wstring(s->lastDiagEvent) : L"failure");
                PrintRawW(i18n::TrFmt("cli.status.diag_alert", effectiveTotal,
                    dProc.empty() ? L"unknown" : dProc.c_str(),
                    dEvt.empty() ? L"failure" : dEvt.c_str()));
            } else {
                PrintRawW(i18n::TrFmt("cli.status.diag_ok", GetSaeotErrorLogPath().c_str()));
            }
        }
        if (!daemonRunning) {
            PrintRawW(i18n::Tr("cli.status.hint_on"));
        } else if (!briefMode) {
            PrintW(ko ? L"  팁: 특정 폰트 적용 추적은 'saeot_cli status --font \"폰트명\"', 요약 보기는 'saeot_cli status --brief'\n\n"
                      : L"  Tip: Trace a specific font via 'saeot_cli status --font \"Font Name\"' or run 'saeot_cli status --brief'\n\n");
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
        // Ensure service is confirmed alive and active before releasing toggle lock
        for (int i = 0; i < 20; ++i) {
            if (sh.IsValid() && IsDaemonAlive(sh) && sh.IsRenderingActive()) break;
            Sleep(50);
            sh.OpenExisting(false);
        }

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
        // Ensure shared active flag is settled before releasing toggle lock
        for (int i = 0; i < 20; ++i) {
            if (!sh.IsValid() || !sh.IsRenderingActive()) break;
            Sleep(25);
        }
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
            sh.SetAutoGdiScalingEnabled(true);
            sh.SetNfdRenderMode(kNfdRenderNfcDotted);
            sh.SetNfdIndicatorConfig(SaeotNfdIndicatorConfig{});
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

    if (cmd == L"nfd-render" || cmd == L"nfd") {
        const bool ko = (i18n::GetActiveLanguageCode() == L"ko");
        if (argc < 3) {
            SaeotNfdRenderMode cur = LoadNfdRenderModeFromIni();
            SharedControlHandle sh;
            if (sh.OpenExisting(true) && sh.IsValid()) {
                cur = sh.GetNfdRenderMode();
            }
            PrintW(ko ? L"  NFD→NFC 표시 방식: %s (%s)\n" : L"  NFD->NFC Rendering: %s (%s)\n",
                   NfdRenderModeToName(cur).c_str(), NfdRenderModeToKey(cur).c_str());
            PrintW(L"  Available: off | nfc | nfc_dotted (default)\n");
            return 0;
        }
        std::wstring req = argv[2];
        SaeotNfdRenderMode mode = kNfdRenderNfcDotted;
        if (!ParseNfdRenderMode(req, mode)) {
            PrintW(ko ? L"[오류] 지원하지 않는 NFD 표시 모드: '%s' (off | nfc | nfc_dotted)\n"
                      : L"[Error] Unsupported NFD render mode: '%s' (off | nfc | nfc_dotted)\n", req.c_str());
            return 1;
        }
        SaveNfdRenderModeToIni(mode);
        SharedControlHandle sh;
        if (sh.OpenExisting(false) && !sh.IsReadOnly()) {
            sh.SetNfdRenderMode(mode);
        }
        BroadcastSystemFontRefresh();
        PrintW(ko ? L"[saeot] NFD→NFC 표시 방식을 변경했습니다: %s (%s)\n"
                  : L"[saeot] Updated NFD->NFC rendering mode: %s (%s)\n",
               NfdRenderModeToName(mode).c_str(), NfdRenderModeToKey(mode).c_str());
        return 0;
    }

    if (cmd == L"nfd-clipboard" || cmd == L"clipboard-nfd") {
        const bool ko = (i18n::GetActiveLanguageCode() == L"ko");
        if (argc < 3) {
            const SaeotClipboardNfdMode cur = LoadClipboardNfdModeFromIni();
            PrintW(ko ? L"  클립보드 NFD 감지: %s (%s)\n" : L"  Clipboard NFD Detection: %s (%s)\n",
                   ClipboardNfdModeToName(cur).c_str(), ClipboardNfdModeToKey(cur).c_str());
            PrintW(L"  Available: off | notify (default) | auto\n");
            return 0;
        }
        std::wstring req = argv[2];
        SaeotClipboardNfdMode mode = kClipboardNfdNotify;
        if (!ParseClipboardNfdMode(req, mode)) {
            PrintW(ko ? L"[오류] 지원하지 않는 클립보드 NFD 모드: '%s' (off | notify | auto)\n"
                      : L"[Error] Unsupported clipboard NFD mode: '%s' (off | notify | auto)\n", req.c_str());
            return 1;
        }
        SaveClipboardNfdModeToIni(mode);
        SharedControlHandle sh;
        if (sh.OpenExisting(false) && !sh.IsReadOnly()) {
            InterlockedIncrement(&sh.Get()->generation);
        }
        PrintW(ko ? L"[saeot] 클립보드 NFD 감지 모드를 변경했습니다: %s (%s)\n"
                  : L"[saeot] Updated clipboard NFD detection mode: %s (%s)\n",
               ClipboardNfdModeToName(mode).c_str(), ClipboardNfdModeToKey(mode).c_str());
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
            if (!fs.HasAnyCategoryEnabled()) {
                fs.rulesEnabled = true;
            }
            ApplyAndBroadcastFontSub(fs);
            PrintRawW(i18n::Tr("cli.fontsub.saved_on"));
            return 0;
        }
        if (sub == L"off" || sub == L"disable" || sub == L"0" || sub == L"false") {
            fs.enabled = false;
            fs.rulesEnabled = false;
            fs.winUi.enabled = false;
            fs.commonStyleEnabled = false;
            ApplyAndBroadcastFontSub(fs);
            PrintRawW(i18n::Tr("cli.fontsub.saved_off"));
            return 0;
        }
        if (sub == L"rules" || sub == L"rule") {
            if (argc < 4) {
                PrintFontSubStatusReport(fs);
                return 0;
            }
            std::wstring rsub = argv[3];
            std::transform(rsub.begin(), rsub.end(), rsub.begin(), [](wchar_t c) {
                return static_cast<wchar_t>(std::towlower(c));
            });
            if (rsub == L"on" || rsub == L"enable" || rsub == L"1" || rsub == L"true") {
                fs.rulesEnabled = true;
                fs.enabled = fs.HasAnyCategoryEnabled();
                ApplyAndBroadcastFontSub(fs);
                PrintRawW(i18n::TrFmt("cli.fontsub.rules_toggled", i18n::Tr("cli.fontsub.on_label").c_str()));
                return 0;
            }
            if (rsub == L"off" || rsub == L"disable" || rsub == L"0" || rsub == L"false") {
                fs.rulesEnabled = false;
                fs.enabled = fs.HasAnyCategoryEnabled();
                ApplyAndBroadcastFontSub(fs);
                PrintRawW(i18n::TrFmt("cli.fontsub.rules_toggled", i18n::Tr("cli.fontsub.off_label").c_str()));
                return 0;
            }
            PrintRawW(i18n::Tr("cli.fontsub.err_args"));
            return 1;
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
                fs.enabled = fs.HasAnyCategoryEnabled();
                ApplyAndBroadcastFontSub(fs);
                PrintRawW(i18n::TrFmt("cli.fontsub.winui_toggled", i18n::Tr("cli.fontsub.on_label").c_str()));
                return 0;
            }
            if (wsub == L"off" || wsub == L"disable" || wsub == L"0" || wsub == L"false") {
                fs.winUi.enabled = false;
                fs.enabled = fs.HasAnyCategoryEnabled();
                ApplyAndBroadcastFontSub(fs);
                PrintRawW(i18n::TrFmt("cli.fontsub.winui_toggled", i18n::Tr("cli.fontsub.off_label").c_str()));
                return 0;
            }
            if (wsub == L"fallback" || wsub == L"sys-fallback" || wsub == L"system-fallback") {
                WinUiFontComponent comp = WinUiFontComponent::SystemUi;
                if (argc < 6 || !ParseWinUiComponentKey(argv[4], comp)) {
                    PrintRawW(i18n::Tr("cli.fontsub.err_args"));
                    return 1;
                }
                std::wstring v = argv[5];
                std::transform(v.begin(), v.end(), v.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
                if (v == L"on" || v == L"1" || v == L"true" || v == L"enable") {
                    fs.winUi.FallbackAt(comp).fallbackToSystemDefault = true;
                } else if (v == L"off" || v == L"0" || v == L"false" || v == L"disable") {
                    fs.winUi.FallbackAt(comp).fallbackToSystemDefault = false;
                } else {
                    PrintRawW(i18n::Tr("cli.fontsub.err_args"));
                    return 1;
                }
                ApplyAndBroadcastFontSub(fs);
                PrintRawW(i18n::TrFmt("cli.fontsub.winui_fallback_toggled",
                    WinUiComponentToCliKey(comp),
                    i18n::Tr(fs.winUi.FallbackAt(comp).fallbackToSystemDefault ? "cli.fontsub.on_label" : "cli.fontsub.off_label").c_str()));
                return 0;
            }
            if (wsub == L"region" || wsub == L"region-fallback") {
                WinUiFontComponent comp = WinUiFontComponent::SystemUi;
                if (argc < 7 || !ParseWinUiComponentKey(argv[4], comp)) {
                    PrintRawW(i18n::Tr("cli.fontsub.err_args"));
                    return 1;
                }
                FontUnicodeRegion reg = FontUnicodeRegion::LatinBasic;
                if (!ParseFontUnicodeRegionKey(argv[5], reg)) {
                    PrintRawW(i18n::TrFmt("cli.fontsub.err_region", argv[5]));
                    return 1;
                }
                const std::wstring val = IsClearToken(argv[6]) ? L"" : TrimFontName(argv[6]);
                if (val.empty()) {
                    fs.winUi.FallbackAt(comp).ClearRegionFallbackFont(reg);
                    ApplyAndBroadcastFontSub(fs);
                    PrintRawW(i18n::TrFmt("cli.fontsub.winui_region_cleared",
                        WinUiComponentToCliKey(comp), FontUnicodeRegionToCliKey(reg)));
                } else {
                    fs.winUi.FallbackAt(comp).SetRegionFallbackFont(reg, val);
                    ApplyAndBroadcastFontSub(fs);
                    PrintRawW(i18n::TrFmt("cli.fontsub.winui_region_set",
                        WinUiComponentToCliKey(comp), FontUnicodeRegionToCliKey(reg), val.c_str()));
                    if (!IsFontInstalledOnSystem(val)) {
                        PrintRawW(i18n::TrFmt("cli.fontsub.common_warn_missing", val.c_str()));
                    } else if (!DoesInstalledFontCoverRegion(val, reg)) {
                        PrintRawW(i18n::TrFmt("cli.fontsub.region_warn_uncovered", val.c_str(), FontUnicodeRegionToCliKey(reg)));
                    }
                    PrintCliCycleWarningsIfAny(fs);
                }
                return 0;
            }
            auto handleWinUiSizeArg = [&](WinUiFontComponent comp, const wchar_t* sizeRaw) -> int {
                int nativeSizes[kWinUiFontComponentCount];
                QueryNativeWinUiComponentFontSizesPt(nativeSizes);
                const int natPt = nativeSizes[static_cast<size_t>(comp)];
                if (IsClearToken(sizeRaw)) {
                    fs.winUi.SizePtAt(comp) = 0;
                    ApplyAndBroadcastFontSub(fs);
                    PrintRawW(i18n::TrFmt("cli.fontsub.winui_size_cleared", WinUiComponentToCliKey(comp), natPt));
                    return 0;
                }
                std::wstring sv = TrimFontName(sizeRaw);
                if (sv.size() >= 2 && (_wcsicmp(sv.c_str() + sv.size() - 2, L"pt") == 0)) {
                    sv = TrimFontName(sv.substr(0, sv.size() - 2));
                }
                wchar_t* endPtr = nullptr;
                long parsed = wcstol(sv.c_str(), &endPtr, 10);
                if (!endPtr || *endPtr != L'\0' || parsed < kWinUiFontSizeMinPt || parsed > kWinUiFontSizeMaxPt) {
                    PrintRawW(i18n::TrFmt("cli.fontsub.err_size", kWinUiFontSizeMinPt, kWinUiFontSizeMaxPt));
                    return 1;
                }
                fs.winUi.SizePtAt(comp) = static_cast<int>(parsed);
                ApplyAndBroadcastFontSub(fs);
                PrintRawW(i18n::TrFmt("cli.fontsub.winui_size_set", WinUiComponentToCliKey(comp), static_cast<int>(parsed)));
                return 0;
            };
            if (wsub == L"size" || wsub == L"fontsize" || wsub == L"font-size") {
                WinUiFontComponent comp = WinUiFontComponent::SystemUi;
                if (argc < 6 || !ParseWinUiComponentKey(argv[4], comp)) {
                    PrintRawW(i18n::Tr("cli.fontsub.err_args"));
                    return 1;
                }
                return handleWinUiSizeArg(comp, argv[5]);
            }
            WinUiFontComponent comp = WinUiFontComponent::SystemUi;
            if (!ParseWinUiComponentKey(wsub, comp) || argc < 5) {
                PrintRawW(i18n::Tr("cli.fontsub.err_args"));
                return 1;
            }
            if (argc >= 6 && (_wcsicmp(argv[4], L"size") == 0 || _wcsicmp(argv[4], L"fontsize") == 0)) {
                return handleWinUiSizeArg(comp, argv[5]);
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
                fs.enabled = fs.HasAnyCategoryEnabled();
                ApplyAndBroadcastFontSub(fs);
                PrintRawW(i18n::TrFmt("cli.fontsub.common_toggled", i18n::Tr("cli.fontsub.on_label").c_str()));
                return 0;
            }
            if (csub == L"off" || csub == L"disable" || csub == L"0" || csub == L"false") {
                fs.commonStyleEnabled = false;
                fs.enabled = fs.HasAnyCategoryEnabled();
                ApplyAndBroadcastFontSub(fs);
                PrintRawW(i18n::TrFmt("cli.fontsub.common_toggled", i18n::Tr("cli.fontsub.off_label").c_str()));
                return 0;
            }
            auto parseCommonIdx = [](const wchar_t* raw, int& outIdx, const wchar_t*& outLabel) -> bool {
                if (!raw) return false;
                std::wstring k = raw;
                std::transform(k.begin(), k.end(), k.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
                if (k == L"sans" || k == L"sans-serif" || k == L"sansserif") { outIdx = 0; outLabel = L"Sans-serif"; return true; }
                if (k == L"serif") { outIdx = 1; outLabel = L"Serif"; return true; }
                if (k == L"mono" || k == L"fixed" || k == L"fixed-width" || k == L"monospace") { outIdx = 2; outLabel = L"Fixed-width"; return true; }
                return false;
            };
            if (csub == L"fallback" || csub == L"sys-fallback" || csub == L"system-fallback") {
                int cIdx = 0;
                const wchar_t* cLbl = nullptr;
                if (argc < 6 || !parseCommonIdx(argv[4], cIdx, cLbl)) {
                    PrintRawW(i18n::Tr("cli.fontsub.err_args"));
                    return 1;
                }
                std::wstring v = argv[5];
                std::transform(v.begin(), v.end(), v.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
                if (v == L"on" || v == L"1" || v == L"true" || v == L"enable") {
                    fs.CommonFallbackAt(cIdx).fallbackToSystemDefault = true;
                } else if (v == L"off" || v == L"0" || v == L"false" || v == L"disable") {
                    fs.CommonFallbackAt(cIdx).fallbackToSystemDefault = false;
                } else {
                    PrintRawW(i18n::Tr("cli.fontsub.err_args"));
                    return 1;
                }
                ApplyAndBroadcastFontSub(fs);
                PrintRawW(i18n::TrFmt("cli.fontsub.common_fallback_toggled",
                    cLbl,
                    i18n::Tr(fs.CommonFallbackAt(cIdx).fallbackToSystemDefault ? "cli.fontsub.on_label" : "cli.fontsub.off_label").c_str()));
                return 0;
            }
            if (csub == L"region" || csub == L"region-fallback") {
                int cIdx = 0;
                const wchar_t* cLbl = nullptr;
                if (argc < 7 || !parseCommonIdx(argv[4], cIdx, cLbl)) {
                    PrintRawW(i18n::Tr("cli.fontsub.err_args"));
                    return 1;
                }
                FontUnicodeRegion reg = FontUnicodeRegion::LatinBasic;
                if (!ParseFontUnicodeRegionKey(argv[5], reg)) {
                    PrintRawW(i18n::TrFmt("cli.fontsub.err_region", argv[5]));
                    return 1;
                }
                const std::wstring val = IsClearToken(argv[6]) ? L"" : TrimFontName(argv[6]);
                if (val.empty()) {
                    fs.CommonFallbackAt(cIdx).ClearRegionFallbackFont(reg);
                    ApplyAndBroadcastFontSub(fs);
                    PrintRawW(i18n::TrFmt("cli.fontsub.common_region_cleared", cLbl, FontUnicodeRegionToCliKey(reg)));
                } else {
                    fs.CommonFallbackAt(cIdx).SetRegionFallbackFont(reg, val);
                    ApplyAndBroadcastFontSub(fs);
                    PrintRawW(i18n::TrFmt("cli.fontsub.common_region_set", cLbl, FontUnicodeRegionToCliKey(reg), val.c_str()));
                    if (!IsFontInstalledOnSystem(val)) {
                        PrintRawW(i18n::TrFmt("cli.fontsub.common_warn_missing", val.c_str()));
                    } else if (!DoesInstalledFontCoverRegion(val, reg)) {
                        PrintRawW(i18n::TrFmt("cli.fontsub.region_warn_uncovered", val.c_str(), FontUnicodeRegionToCliKey(reg)));
                    }
                    PrintCliCycleWarningsIfAny(fs);
                }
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
            PrintCliCycleWarningsIfAny(fs);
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
            PrintCliCycleWarningsIfAny(fs);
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
            PrintCliCycleWarningsIfAny(fs);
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
            PrintCliCycleWarningsIfAny(fs);
            return 0;
        }
        if (sub == L"fallback" || sub == L"sys-fallback" || sub == L"system-fallback") {
            size_t idx = 0;
            if (argc < 5 || !ParseStrictIndex(argv[3], idx) || idx >= fs.rules.size()) {
                if (fs.rules.empty()) PrintRawW(i18n::Tr("cli.fontsub.err_args"));
                else PrintRawW(i18n::TrFmt("cli.fontsub.err_index", (argc >= 4 ? argv[3] : L""), fs.rules.size() - 1));
                return 1;
            }
            std::wstring v = argv[4];
            std::transform(v.begin(), v.end(), v.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
            if (v == L"on" || v == L"1" || v == L"true" || v == L"enable") {
                fs.rules[idx].fallbackToSystemDefault = true;
            } else if (v == L"off" || v == L"0" || v == L"false" || v == L"disable") {
                fs.rules[idx].fallbackToSystemDefault = false;
            } else {
                PrintRawW(i18n::Tr("cli.fontsub.err_args"));
                return 1;
            }
            ApplyAndBroadcastFontSub(fs);
            PrintRawW(i18n::TrFmt("cli.fontsub.fallback_toggled", idx,
                i18n::Tr(fs.rules[idx].fallbackToSystemDefault ? "cli.fontsub.on_label" : "cli.fontsub.off_label").c_str()));
            return 0;
        }
        if (sub == L"region" || sub == L"region-fallback") {
            size_t idx = 0;
            if (argc < 6 || !ParseStrictIndex(argv[3], idx) || idx >= fs.rules.size()) {
                if (fs.rules.empty()) PrintRawW(i18n::Tr("cli.fontsub.err_args"));
                else PrintRawW(i18n::TrFmt("cli.fontsub.err_index", (argc >= 4 ? argv[3] : L""), fs.rules.size() - 1));
                return 1;
            }
            FontUnicodeRegion reg = FontUnicodeRegion::LatinBasic;
            if (!ParseFontUnicodeRegionKey(argv[4], reg)) {
                PrintRawW(i18n::TrFmt("cli.fontsub.err_region", argv[4]));
                return 1;
            }
            const std::wstring val = IsClearToken(argv[5]) ? L"" : TrimFontName(argv[5]);
            if (val.empty()) {
                fs.rules[idx].ClearRegionFallbackFont(reg);
                ApplyAndBroadcastFontSub(fs);
                PrintRawW(i18n::TrFmt("cli.fontsub.region_cleared", idx, FontUnicodeRegionToCliKey(reg)));
            } else {
                fs.rules[idx].SetRegionFallbackFont(reg, val);
                ApplyAndBroadcastFontSub(fs);
                PrintRawW(i18n::TrFmt("cli.fontsub.region_set", idx, FontUnicodeRegionToCliKey(reg), val.c_str()));
                if (!IsFontInstalledOnSystem(val)) {
                    PrintRawW(i18n::TrFmt("cli.fontsub.common_warn_missing", val.c_str()));
                } else if (!DoesInstalledFontCoverRegion(val, reg)) {
                    PrintRawW(i18n::TrFmt("cli.fontsub.region_warn_uncovered", val.c_str(), FontUnicodeRegionToCliKey(reg)));
                }
                PrintCliCycleWarningsIfAny(fs);
            }
            return 0;
        }
        if (sub == L"regions" || sub == L"missing-regions") {
            if (argc >= 4) {
                FontUnicodeRegion reg = FontUnicodeRegion::LatinBasic;
                size_t ruleIdx = 0;
                if (ParseFontUnicodeRegionKey(argv[3], reg)) {
                    auto fonts = EnumerateInstalledSystemFontsForRegion(reg, false);
                    PrintW(L"\n[%s — %s (%s): %zu font(s)]\n",
                        FontUnicodeRegionToCliKey(reg),
                        i18n::Tr(GetFontUnicodeRegionI18nKey(reg)).c_str(),
                        GetFontUnicodeRegionSample(reg),
                        fonts.size());
                    for (const auto& f : fonts) {
                        PrintW(L"  %s\n", f.c_str());
                    }
                    PrintRawW(L"\n");
                    return 0;
                }
                if (ParseStrictIndex(argv[3], ruleIdx) && ruleIdx < fs.rules.size()) {
                    const auto& r = fs.rules[ruleIdx];
                    const FontUnicodeRegionMask miss = ComputeRuleMissingRegions(r);
                    PrintW(L"\n[Rule #%zu Missing Source Regions]\n", ruleIdx);
                    if (miss == 0u) {
                        PrintW(L"  %s\n\n", i18n::Tr("gui.fontsub.rule.missing_regions_none").c_str());
                    } else {
                        for (size_t ri = 0; ri < kFontUnicodeRegionCount; ++ri) {
                            const auto rg = static_cast<FontUnicodeRegion>(ri);
                            if ((miss & FontRegionBit(rg)) == 0u) continue;
                            const std::wstring cur = r.GetRegionFallbackFont(rg);
                            PrintW(L"  %-12s %-28s [%s]  ->  %s\n",
                                FontUnicodeRegionToCliKey(rg),
                                i18n::Tr(GetFontUnicodeRegionI18nKey(rg)).c_str(),
                                GetFontUnicodeRegionSample(rg),
                                cur.empty()
                                    ? (r.fallbackToSystemDefault
                                        ? i18n::Tr("gui.fontsub.rule.region_fallback_sys_hint").c_str()
                                        : i18n::Tr("gui.fontsub.rule.region_fallback_allow_missing").c_str())
                                    : cur.c_str());
                        }
                        PrintRawW(L"\n");
                    }
                    return 0;
                }
                PrintRawW(i18n::TrFmt("cli.fontsub.err_region", argv[3]));
                return 1;
            }
            PrintRawW(i18n::TrFmt("cli.fontsub.regions_hdr", kFontUnicodeRegionCount));
            for (size_t ri = 0; ri < kFontUnicodeRegionCount; ++ri) {
                const auto rg = static_cast<FontUnicodeRegion>(ri);
                auto fonts = EnumerateInstalledSystemFontsForRegion(rg, false);
                PrintW(L"  %-12s  %-30s  %-18s  (%zu fonts)\n",
                    FontUnicodeRegionToCliKey(rg),
                    i18n::Tr(GetFontUnicodeRegionI18nKey(rg)).c_str(),
                    GetFontUnicodeRegionSample(rg),
                    fonts.size());
            }
            PrintRawW(L"\n");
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

    if (cmd == L"macinput" || cmd == L"mac-input" || cmd == L"macos-input") {
        const bool ko = (i18n::GetActiveLanguageCode() == L"ko");
        std::wstring sub = (argc >= 3) ? std::wstring(argv[2]) : L"status";
        std::transform(sub.begin(), sub.end(), sub.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });

        auto printMacInputUsage = [&]() {
            if (ko) {
                PrintRawW(
                    L"\n[saeot_cli macinput 사용법]\n"
                    L"  saeot_cli macinput [status]                             현재 macOS 키 입력 설정 및 키보드 감지 상태 표시\n"
                    L"  saeot_cli macinput chars on | off                       macOS 특수문자 단축키 활성화 / 비활성화\n"
                    L"  saeot_cli macinput chars trigger <capslock|lalt|ralt|bothalt|rctrl>\n"
                    L"                                                          특수문자 단축키 기본 트리거 키 선택 (기본: capslock)\n"
                    L"  saeot_cli macinput chars deadkey <none|combine>         결합 부호 입력 방식 (결합 안함 / 결합 부호 입력 활성화)\n"
                    L"  saeot_cli macinput chars gdocs-png on | off             [실험적] Google Docs 거부 문자 고해상도 투명 PNG 붙여넣기 켜기/끄기\n"
                    L"  saeot_cli macinput chars gdocs-png-size <32|64|128|256|512|1024|2048|4096>\n"
                    L"                                                          Google Docs PNG 출력 해상도(2^n px) 지정 (기본: 2048)\n"
                    L"  saeot_cli macinput chars exclude list|add|remove|clear [exe]\n"
                    L"                                                          특수문자 단축키 예외 프로그램 관리\n"
                    L"  saeot_cli macinput chars shortcut list [검색어]          94종 특수문자 단축키 목록 및 활성 상태 조회\n"
                    L"  saeot_cli macinput chars shortcut enable|disable <id>   개별 특수문자 단축키 활성화 / 비활성화\n"
                    L"  saeot_cli macinput chars shortcut enable-all|disable-all 모든 특수문자 단축키 일괄 활성화 / 비활성화\n"
                    L"  saeot_cli macinput subword on | off                     macOS식 서브워드(CamelCase+기호) 이동·삭제(←/→/BS/Del) 켜기/끄기\n"
                    L"  saeot_cli macinput subword trigger <capslock|auto|lalt|ralt|bothalt|rctrl|ctrlalt>\n"
                    L"                                                          서브워드 트리거 키 변경 (등록된 VS Code·JetBrains 키바인딩 자동 동기화)\n"
                    L"  saeot_cli macinput subword fallback <ctrl|passthrough>  UIA 조회 불가 시 폴백(Ctrl+←/→/BS/Del) 또는 원본 입력 수용\n"
                    L"  saeot_cli macinput subword vscode <auto|keybindings|tsf|none|status|install|remove>\n"
                    L"                                                          VS Code(Cursor·Windsurf·VSCodium) 지원 방식 및 keybindings.json 6명령 관리\n"
                    L"  saeot_cli macinput subword jetbrains <keymap|none|status|install|remove>\n"
                    L"                                                          JetBrains IDE 지원 방식 및 InDifferentHumpsMode 키맵 관리\n"
                    L"  saeot_cli macinput subword exclude list|add|remove|clear [exe]\n"
                    L"                                                          서브워드 이동 예외 프로그램 관리\n\n");
            } else {
                PrintRawW(
                    L"\n[saeot_cli macinput Usage]\n"
                    L"  saeot_cli macinput [status]                             Show macOS input settings & detected keyboard\n"
                    L"  saeot_cli macinput chars on | off                       Enable or disable macOS special character shortcuts\n"
                    L"  saeot_cli macinput chars trigger <capslock|lalt|ralt|bothalt|rctrl>\n"
                    L"                                                          Set trigger key for special character shortcuts (default: capslock)\n"
                    L"  saeot_cli macinput chars deadkey <none|combine>         Set combining accent mode (none = no combine / combine = dead-key combining)\n"
                    L"  saeot_cli macinput chars gdocs-png on | off             [Experimental] Enable/disable Google Docs high-res transparent PNG paste fallback\n"
                    L"  saeot_cli macinput chars gdocs-png-size <32|64|128|256|512|1024|2048|4096>\n"
                    L"                                                          Set Google Docs PNG resolution in power-of-2 px (default: 2048)\n"
                    L"  saeot_cli macinput chars exclude list|add|remove|clear [exe]\n"
                    L"                                                          Manage excluded programs for special characters\n"
                    L"  saeot_cli macinput chars shortcut list [filter]         List all 94 shortcuts and enabled states\n"
                    L"  saeot_cli macinput chars shortcut enable|disable <id>   Enable or disable a single shortcut (disabled = passthrough)\n"
                    L"  saeot_cli macinput chars shortcut enable-all|disable-all Enable or disable all 94 shortcuts\n"
                    L"  saeot_cli macinput subword on | off                     Enable or disable macOS subword (CamelCase+symbol) nav & delete\n"
                    L"  saeot_cli macinput subword trigger <capslock|auto|lalt|ralt|bothalt|rctrl|ctrlalt>\n"
                    L"                                                          Set subword trigger key (auto-syncs registered VS Code & JetBrains IDEs)\n"
                    L"  saeot_cli macinput subword fallback <ctrl|passthrough>  Set UIA-unavailable policy (Ctrl+Arrow/BS/Del fallback vs passthrough)\n"
                    L"  saeot_cli macinput subword vscode <auto|keybindings|tsf|none|status|install|remove>\n"
                    L"                                                          Configure VS Code/Electron subword mode & keybindings.json 6-cmd bridge\n"
                    L"  saeot_cli macinput subword jetbrains <keymap|none|status|install|remove>\n"
                    L"                                                          Configure JetBrains IDE subword mode & InDifferentHumpsMode keymap\n"
                    L"  saeot_cli macinput subword exclude list|add|remove|clear [exe]\n"
                    L"                                                          Manage excluded programs for subword navigation\n\n");
            }
        };

        auto saveAndSyncMacInput = [](const MacInputSettings& mi) -> bool {
            if (!SaveMacInputSettings(mi)) return false;
            SharedControlHandle sh;
            if (sh.OpenExisting(false) && !sh.IsReadOnly()) {
                InterlockedIncrement(&sh.Get()->generation);
            }
            SignalConfigSyncEvent();
            return true;
        };

        if (sub == L"help" || sub == L"-h" || sub == L"--help") {
            printMacInputUsage();
            return 0;
        }

        MacInputSettings mi{};
        LoadMacInputSettings(mi);
        const bool isKr106 = IsKorean103106Keyboard();

        auto joinApps = [](const std::vector<std::wstring>& apps, bool isKo) -> std::wstring {
            if (apps.empty()) return isKo ? L"(없음)" : L"(none)";
            std::wstring out;
            for (size_t i = 0; i < apps.size(); ++i) {
                if (i > 0) out += L", ";
                out += apps[i];
            }
            return out;
        };

        if (sub == L"status" || sub == L"show" || sub == L"list") {
            std::wstring acProc;
            const bool acRunning = IsAnyActiveAntiCheatOrGameRunning(&acProc);
            PrintW(ko ? L"\n[새옷 (saeot) macOS 키 입력 지원 (실험적 기능)]\n" : L"\n[saeot macOS Keyboard Input Settings (Experimental)]\n");
            PrintW(ko ? L"  설정 파일:       %s\n" : L"  Config File:     %s\n", GetDefaultMacInputConfigPath().c_str());
            PrintW(ko ? L"  감지된 키보드:   %s\n" : L"  Keyboard Type:   %s\n",
                   isKr106 ? (ko ? L"한국어 103/106키 (자동 기본값: 왼쪽 Alt)" : L"Korean 103/106-key (Auto default: Left Alt)")
                           : (ko ? L"표준 키보드 (자동 기본값: 양쪽 Alt)" : L"Standard Keyboard (Auto default: Both Alt)"));
            PrintW(ko ? L"  안티치트 보호:   %s\n" : L"  Anti-Cheat Guard:%s\n",
                   acRunning ? ((ko ? L"⚠ 감지됨 (" : L" ⚠ Active (") + acProc + (ko ? L") — 키보드 훅 자동 해제됨" : L") — hook suspended")).c_str()
                             : (ko ? L"● 대기 (안티치트·보호 게임 미실행)" : L" ● Ready (no anti-cheat/game running)"));

            PrintW(ko ? L"\n  [1] macOS 특수문자 단축키\n"
                      : L"\n  [1] macOS Special Character Shortcuts\n");
            PrintW(ko ? L"      상태:        %s\n" : L"      State:       %s\n",
                   mi.specialCharsEnabled ? (ko ? L"● 켜짐" : L"● Enabled") : (ko ? L"○ 꺼짐" : L"○ Disabled"));
            PrintW(ko ? L"      트리거 키:   %s (%s)\n" : L"      Trigger Key: %s (%s)\n",
                   MacInputTriggerKeyToDisplayName(mi.specialCharsTrigger, isKr106).c_str(),
                   MacInputTriggerKeyToIniKey(mi.specialCharsTrigger));
            PrintW(ko ? L"      결합 부호:   %s (%s)\n" : L"      Combining:   %s (%s)\n",
                   MacDeadKeyModeToDisplayName(mi.specialCharsDeadKeyMode).c_str(),
                   MacDeadKeyModeToIniKey(mi.specialCharsDeadKeyMode));
            PrintW(ko ? L"      Google Docs: %s [실험적] (%upx · 현재 글자색·글자 크기 자동 맞춤 · Win11 클립보드 히스토리 제외)\n"
                      : L"      Google Docs: %s [Experimental] (%upx · matches current text color & font size · Win11 history excluded)\n",
                   mi.googleDocsPngPaste ? (ko ? L"● 켜짐" : L"● Enabled") : (ko ? L"○ 꺼짐" : L"○ Disabled"),
                   NormalizeGoogleDocsPngSizePx(mi.googleDocsPngSize));
            PrintW(ko ? L"      단축키 활성: %zu / %zu개 (비활성 항목은 원본 트리거 키 + 문자 유지)\n"
                      : L"      Shortcuts:   %zu / %zu enabled (disabled items pass through)\n",
                   mi.EnabledShortcutCount(), GetAllMacOptionShortcuts().size());
            PrintW(ko ? L"      예외 앱:     %s\n" : L"      Excluded:    %s\n",
                   joinApps(mi.specialCharsExcludedApps, ko).c_str());

            PrintW(ko ? L"\n  [2] macOS식 서브워드(CamelCase + 기호) 커서 이동 · 삭제 (←/→/BS/Del)\n"
                      : L"\n  [2] macOS-Style Subword (CamelCase + Symbol) Navigation & Delete (←/→/BS/Del)\n");
            PrintW(ko ? L"      상태:        %s\n" : L"      State:       %s\n",
                   mi.subwordNavEnabled ? (ko ? L"● 켜짐" : L"● Enabled") : (ko ? L"○ 꺼짐" : L"○ Disabled"));
            PrintW(ko ? L"      트리거 키:   %s (%s)\n" : L"      Trigger Key: %s (%s)\n",
                   MacInputTriggerKeyToDisplayName(mi.subwordTrigger, isKr106).c_str(),
                   MacInputTriggerKeyToIniKey(mi.subwordTrigger));
            PrintW(ko ? L"      UIA 불가 시: %s (%s)\n" : L"      UIA Fallback:%s (%s)\n",
                   MacSubwordFallbackModeToDisplayName(mi.subwordFallbackMode).c_str(),
                   MacSubwordFallbackModeToIniKey(mi.subwordFallbackMode));
            PrintW(ko ? L"      VS Code 계열: %s (%s)\n" : L"      VS Code Mode: %s (%s)\n",
                   MacSubwordVsCodeModeToDisplayName(mi.subwordVsCodeMode).c_str(),
                   MacSubwordVsCodeModeToIniKey(mi.subwordVsCodeMode));
            if (mi.subwordVsCodeMode == MacSubwordVsCodeMode::AutoHybrid ||
                mi.subwordVsCodeMode == MacSubwordVsCodeMode::KeybindingsBridge) {
                const auto vscList = InspectVsCodeKeybindingsBridgeStatuses();
                if (vscList.empty()) {
                    PrintRawW(ko ? L"        └ keybindings.json: 감지된 VS Code 계열 편집기 없음\n"
                                 : L"        └ keybindings.json: no VS Code family editors detected\n");
                } else {
                    for (const auto& s : vscList) {
                        PrintW(L"        └ %-16s %s (%d/6%s)  [%s]\n",
                               s.displayName.c_str(),
                               s.registeredCount >= 6 ? (ko ? L"등록됨" : L"Registered") : (ko ? L"미등록" : L"Not registered"),
                               s.registeredCount,
                               s.boundTriggerPrefix.empty() ? L"" : (L" · " + s.boundTriggerPrefix).c_str(),
                               s.keybindingsPath.c_str());
                    }
                }
            }
            PrintW(ko ? L"      JetBrains:   %s (%s)\n" : L"      JetBrains:   %s (%s)\n",
                   MacSubwordJetBrainsModeToDisplayName(mi.subwordJetBrainsMode).c_str(),
                   MacSubwordJetBrainsModeToIniKey(mi.subwordJetBrainsMode));
            {
                const auto jbList = InspectJetBrainsKeymapBridgeStatuses();
                if (jbList.empty()) {
                    PrintRawW(ko ? L"        └ InDifferentHumpsMode: 감지된 JetBrains IDE 없음\n"
                                 : L"        └ InDifferentHumpsMode: no JetBrains IDEs detected\n");
                } else {
                    for (const auto& s : jbList) {
                        PrintW(ko ? L"        └ %-20s %s (%d/6%s, 활성 키맵: %s)\n"
                                  : L"        └ %-20s %s (%d/6%s, active keymap: %s)\n",
                               s.ideName.c_str(),
                               (s.isActiveKeymap && s.registeredActionCount >= 6) ? (ko ? L"등록·활성" : L"Active") : (ko ? L"미등록" : L"Not active"),
                               s.registeredActionCount,
                               s.boundTriggerPrefix.empty() ? L"" : (L" · " + s.boundTriggerPrefix).c_str(),
                               s.activeKeymapName.c_str());
                    }
                }
            }
            PrintW(ko ? L"      예외 앱:     %s\n\n" : L"      Excluded:    %s\n\n",
                   joinApps(mi.subwordExcludedApps, ko).c_str());
            return 0;
        }

        if (sub == L"chars" || sub == L"char" || sub == L"special" || sub == L"shortcuts") {
            if (argc < 4) {
                printMacInputUsage();
                return 1;
            }
            std::wstring act = argv[3];
            std::transform(act.begin(), act.end(), act.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });

            if (act == L"on" || act == L"1" || act == L"true" || act == L"enable") {
                mi.specialCharsEnabled = true;
                saveAndSyncMacInput(mi);
                PrintRawW(ko ? L"[saeot] ● macOS 특수문자 단축키가 활성화되어 저장 및 적용되었습니다.\n"
                             : L"[saeot] ● macOS special character shortcuts enabled and applied.\n");
                return 0;
            }
            if (act == L"off" || act == L"0" || act == L"false" || act == L"disable") {
                mi.specialCharsEnabled = false;
                saveAndSyncMacInput(mi);
                PrintRawW(ko ? L"[saeot] ○ macOS 특수문자 단축키가 비활성화되어 저장 및 적용되었습니다.\n"
                             : L"[saeot] ○ macOS special character shortcuts disabled and applied.\n");
                return 0;
            }
            if (act == L"gdocs-png-size" || act == L"png-size" || act == L"gdocs-size") {
                if (argc < 5) {
                    PrintW(ko ? L"  Google Docs PNG 출력 해상도: %upx (사용 가능: 32 | 64 | 128 | 256 | 512 | 1024 | 2048 | 4096)\n"
                              : L"  Google Docs PNG Resolution: %upx (available: 32 | 64 | 128 | 256 | 512 | 1024 | 2048 | 4096)\n",
                           NormalizeGoogleDocsPngSizePx(mi.googleDocsPngSize));
                    return 0;
                }
                wchar_t* endp = nullptr;
                const unsigned long reqSz = wcstoul(argv[4], &endp, 10);
                const bool isExactPow2 =
                    (endp && *endp == L'\0') &&
                    (reqSz == 32ul || reqSz == 64ul || reqSz == 128ul || reqSz == 256ul ||
                     reqSz == 512ul || reqSz == 1024ul || reqSz == 2048ul || reqSz == 4096ul);
                if (!isExactPow2) {
                    PrintW(ko ? L"[오류] 지원하지 않는 PNG 크기 '%s' (2^n 픽셀 지정: 32 | 64 | 128 | 256 | 512 | 1024 | 2048 | 4096)\n"
                              : L"[Error] Unsupported PNG size '%s' (specify power-of-2 px: 32 | 64 | 128 | 256 | 512 | 1024 | 2048 | 4096)\n", argv[4]);
                    return 1;
                }
                mi.googleDocsPngSize = static_cast<uint32_t>(reqSz);
                saveAndSyncMacInput(mi);
                PrintW(ko ? L"[saeot] Google Docs 투명 PNG 해상도 저장 및 적용 완료: %upx\n"
                          : L"[saeot] Google Docs transparent PNG resolution saved & applied: %upx\n", mi.googleDocsPngSize);
                return 0;
            }
            if (act == L"gdocs-png" || act == L"gdocs" || act == L"googledocs" || act == L"png") {
                if (argc < 5) {
                    PrintW(ko ? L"  Google Docs 투명 PNG 자동 붙여넣기: %s (%upx)\n"
                              : L"  Google Docs Transparent PNG Auto-Paste: %s (%upx)\n",
                           mi.googleDocsPngPaste ? (ko ? L"켜짐 (on)" : L"enabled (on)") : (ko ? L"꺼짐 (off)" : L"disabled (off)"),
                           NormalizeGoogleDocsPngSizePx(mi.googleDocsPngSize));
                    return 0;
                }
                std::wstring v = argv[4];
                std::transform(v.begin(), v.end(), v.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
                if (v == L"size" && argc >= 6) {
                    wchar_t* endp = nullptr;
                    const unsigned long reqSz = wcstoul(argv[5], &endp, 10);
                    const bool isExactPow2 =
                        (endp && *endp == L'\0') &&
                        (reqSz == 32ul || reqSz == 64ul || reqSz == 128ul || reqSz == 256ul ||
                         reqSz == 512ul || reqSz == 1024ul || reqSz == 2048ul || reqSz == 4096ul);
                    if (!isExactPow2) {
                        PrintW(ko ? L"[오류] 지원하지 않는 PNG 크기 '%s' (32 | 64 | 128 | 256 | 512 | 1024 | 2048 | 4096)\n"
                                  : L"[Error] Unsupported PNG size '%s' (32 | 64 | 128 | 256 | 512 | 1024 | 2048 | 4096)\n", argv[5]);
                        return 1;
                    }
                    mi.googleDocsPngSize = static_cast<uint32_t>(reqSz);
                    saveAndSyncMacInput(mi);
                    PrintW(ko ? L"[saeot] Google Docs 투명 PNG 해상도 저장 및 적용 완료: %upx\n"
                              : L"[saeot] Google Docs transparent PNG resolution saved & applied: %upx\n", mi.googleDocsPngSize);
                    return 0;
                }
                if (v == L"on" || v == L"1" || v == L"true" || v == L"enable") {
                    mi.googleDocsPngPaste = true;
                } else if (v == L"off" || v == L"0" || v == L"false" || v == L"disable") {
                    mi.googleDocsPngPaste = false;
                } else {
                    PrintRawW(ko ? L"[오류] on, off 또는 size <32..4096>을 지정하세요.\n" : L"[Error] Specify on, off, or size <32..4096>.\n");
                    return 1;
                }
                saveAndSyncMacInput(mi);
                PrintW(ko ? L"[saeot] Google Docs 투명 PNG 자동 붙여넣기 저장 및 적용 완료: %s\n"
                          : L"[saeot] Google Docs transparent PNG auto-paste saved & applied: %s\n",
                       mi.googleDocsPngPaste ? (ko ? L"켜짐" : L"enabled") : (ko ? L"꺼짐" : L"disabled"));
                return 0;
            }
            if (act == L"trigger") {
                if (argc < 5) {
                    PrintRawW(ko ? L"[오류] 트리거 키를 지정하세요: capslock | lalt | ralt | bothalt | rctrl\n"
                                 : L"[Error] Specify trigger key: capslock | lalt | ralt | bothalt | rctrl\n");
                    return 1;
                }
                MacInputTriggerKey tk = MacInputTriggerKey::CapsLock;
                if (!ParseMacInputTriggerKey(argv[4], tk) || tk == MacInputTriggerKey::CtrlAlt) {
                    PrintW(ko ? L"[오류] 지원하지 않는 트리거 키 '%s' (capslock | lalt | ralt | bothalt | rctrl)\n"
                              : L"[Error] Unsupported trigger key '%s' (capslock | lalt | ralt | bothalt | rctrl)\n", argv[4]);
                    return 1;
                }
                mi.specialCharsTrigger = tk;
                saveAndSyncMacInput(mi);
                PrintW(ko ? L"[saeot] 특수문자 단축키 트리거 키 저장 및 적용 완료: %s\n"
                          : L"[saeot] Special character trigger key saved & applied: %s\n",
                       MacInputTriggerKeyToSymbolDisplayName(tk).c_str());
                return 0;
            }
            if (act == L"deadkey" || act == L"dead-key" || act == L"combine") {
                if (argc < 5) {
                    PrintW(ko ? L"[오류] 결합 부호 모드를 지정하세요 (none | combine)\n"
                              : L"[Error] Specify combining accent mode (none | combine)\n");
                    return 1;
                }
                MacDeadKeyMode dm = MacDeadKeyMode::NoCombine;
                if (!ParseMacDeadKeyMode(argv[4], dm)) {
                    PrintW(ko ? L"[오류] 지원하지 않는 결합 부호 모드 '%s' (none | combine)\n"
                              : L"[Error] Unsupported combining accent mode '%s' (none | combine)\n", argv[4]);
                    return 1;
                }
                mi.specialCharsDeadKeyMode = dm;
                saveAndSyncMacInput(mi);
                PrintW(ko ? L"[saeot] 특수문자 결합 부호 입력 방식 저장 및 적용 완료: %s\n"
                          : L"[saeot] Special character combining accent mode saved & applied: %s\n",
                       MacDeadKeyModeToDisplayName(dm).c_str());
                return 0;
            }
            if (act == L"vscode" || act == L"code") {
                std::wstring op = (argc >= 5) ? std::wstring(argv[4]) : L"status";
                std::transform(op.begin(), op.end(), op.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
                if (op == L"status" || op == L"list") {
                    PrintW(ko ? L"\n[VS Code 계열 서브워드 지원 현황 · 모드: %s]\n"
                              : L"\n[VS Code Family Subword Bridge Status · Mode: %s]\n",
                           MacSubwordVsCodeModeToDisplayName(mi.subwordVsCodeMode).c_str());
                    const auto list = InspectVsCodeKeybindingsBridgeStatuses();
                    if (list.empty()) {
                        PrintRawW(ko ? L"  감지된 VS Code 계열 편집기가 없습니다.\n\n" : L"  No VS Code family editors detected.\n\n");
                    } else {
                        for (const auto& s : list) {
                            PrintW(L"  %-16s [%s %d/6]  %s\n", s.displayName.c_str(),
                                   s.registeredCount >= 6 ? (ko ? L"등록됨" : L"Registered") : (ko ? L"미등록" : L"Unregistered"),
                                   s.registeredCount, s.keybindingsPath.c_str());
                        }
                        PrintRawW(L"\n");
                    }
                    return 0;
                }
                if (op == L"install" || op == L"register") {
                    const MacInputTriggerKey eff = ResolveEffectiveTriggerKey(mi.subwordTrigger, isKr106);
                    std::wstring names;
                    const int n = InstallAllDetectedVsCodeBridges(eff, &names);
                    SignalConfigSyncEvent();
                    PrintW(ko ? L"[saeot] %d개 VS Code 계열 편집기에 keybindings.json 6명령 브리지를 등록했습니다: %s\n"
                              : L"[saeot] Registered keybindings.json 6-command bridge in %d editor(s): %s\n",
                           n, names.empty() ? (ko ? L"(없음)" : L"(none)") : names.c_str());
                    return 0;
                }
                if (op == L"remove" || op == L"unregister" || op == L"uninstall") {
                    std::wstring names;
                    const int n = RemoveAllDetectedVsCodeBridges(&names);
                    SignalConfigSyncEvent();
                    PrintW(ko ? L"[saeot] %d개 VS Code 계열 편집기에서 keybindings.json 브리지를 해제했습니다: %s\n"
                              : L"[saeot] Removed keybindings.json bridge from %d editor(s): %s\n",
                           n, names.empty() ? (ko ? L"(없음)" : L"(none)") : names.c_str());
                    return 0;
                }
                MacSubwordVsCodeMode vm = MacSubwordVsCodeMode::AutoHybrid;
                if (!ParseMacSubwordVsCodeMode(op, vm)) {
                    PrintW(ko ? L"[오류] 지원하지 않는 VS Code 모드 '%s' (auto | keybindings | tsf | none | status | install | remove)\n"
                              : L"[Error] Unsupported VS Code mode '%s' (auto | keybindings | tsf | none | status | install | remove)\n", argv[4]);
                    return 1;
                }
                mi.subwordVsCodeMode = vm;
                saveAndSyncMacInput(mi);
                PrintW(ko ? L"[saeot] VS Code 서브워드 지원 모드 저장 및 적용 완료: %s\n"
                          : L"[saeot] VS Code subword mode saved & applied: %s\n",
                       MacSubwordVsCodeModeToDisplayName(vm).c_str());
                return 0;
            }
            if (act == L"jetbrains" || act == L"jb" || act == L"rider" || act == L"idea") {
                std::wstring op = (argc >= 5) ? std::wstring(argv[4]) : L"status";
                std::transform(op.begin(), op.end(), op.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
                if (op == L"status" || op == L"list") {
                    PrintW(ko ? L"\n[JetBrains IDE 서브워드 지원 현황 · 모드: %s]\n"
                              : L"\n[JetBrains IDE Subword Bridge Status · Mode: %s]\n",
                           MacSubwordJetBrainsModeToDisplayName(mi.subwordJetBrainsMode).c_str());
                    const auto list = InspectJetBrainsKeymapBridgeStatuses();
                    if (list.empty()) {
                        PrintRawW(ko ? L"  감지된 JetBrains IDE / Android Studio가 없습니다.\n\n"
                                     : L"  No JetBrains IDEs or Android Studio detected.\n\n");
                    } else {
                        for (const auto& s : list) {
                            PrintW(L"  %-20s [%s %d/6 · %s]  %s\n", s.ideName.c_str(),
                                   (s.isActiveKeymap && s.registeredActionCount >= 6) ? (ko ? L"등록·활성" : L"Active") : (ko ? L"미등록" : L"Inactive"),
                                   s.registeredActionCount, s.activeKeymapName.c_str(), s.configDir.c_str());
                        }
                        PrintRawW(L"\n");
                    }
                    return 0;
                }
                if (op == L"install" || op == L"register") {
                    const MacInputTriggerKey eff = ResolveEffectiveTriggerKey(mi.subwordTrigger, isKr106);
                    std::wstring names;
                    const int n = InstallAllDetectedJetBrainsBridges(eff, &names);
                    PrintW(ko ? L"[saeot] %d개 JetBrains IDE에 InDifferentHumpsMode 키맵을 등록했습니다 (IDE 재시작 필요): %s\n"
                              : L"[saeot] Registered InDifferentHumpsMode keymap in %d IDE(s) (restart IDE): %s\n",
                           n, names.empty() ? (ko ? L"(없음)" : L"(none)") : names.c_str());
                    return 0;
                }
                if (op == L"remove" || op == L"unregister" || op == L"uninstall") {
                    std::wstring names;
                    const int n = RemoveAllDetectedJetBrainsBridges(&names);
                    PrintW(ko ? L"[saeot] %d개 JetBrains IDE에서 키맵을 해제하고 원본 키맵을 복원했습니다: %s\n"
                              : L"[saeot] Removed keymap & restored original keymap in %d IDE(s): %s\n",
                           n, names.empty() ? (ko ? L"(없음)" : L"(none)") : names.c_str());
                    return 0;
                }
                MacSubwordJetBrainsMode jm = MacSubwordJetBrainsMode::KeymapBridge;
                if (!ParseMacSubwordJetBrainsMode(op, jm)) {
                    PrintW(ko ? L"[오류] 지원하지 않는 JetBrains 모드 '%s' (keymap | none | status | install | remove)\n"
                              : L"[Error] Unsupported JetBrains mode '%s' (keymap | none | status | install | remove)\n", argv[4]);
                    return 1;
                }
                mi.subwordJetBrainsMode = jm;
                saveAndSyncMacInput(mi);
                PrintW(ko ? L"[saeot] JetBrains IDE 서브워드 지원 모드 저장 및 적용 완료: %s\n"
                          : L"[saeot] JetBrains IDE subword mode saved & applied: %s\n",
                       MacSubwordJetBrainsModeToDisplayName(jm).c_str());
                return 0;
            }
            if (act == L"exclude" || act == L"excl") {
                std::wstring op = (argc >= 5) ? std::wstring(argv[4]) : L"list";
                std::transform(op.begin(), op.end(), op.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
                if (op == L"list") {
                    PrintW(ko ? L"  특수문자 예외 앱 (%zu개): %s\n" : L"  Special Chars Excluded Apps (%zu): %s\n",
                           mi.specialCharsExcludedApps.size(), joinApps(mi.specialCharsExcludedApps, ko).c_str());
                    return 0;
                }
                if (op == L"clear") {
                    const size_t n = mi.specialCharsExclusionEntries.size();
                    mi.ClearExcludedApps(false);
                    saveAndSyncMacInput(mi);
                    PrintW(ko ? L"[saeot] 특수문자 예외 앱 %zu개를 모두 삭제했습니다.\n"
                              : L"[saeot] Cleared all %zu excluded app(s) for special characters.\n", n);
                    return 0;
                }
                if ((op == L"add" || op == L"remove" || op == L"del") && argc >= 6) {
                    const std::wstring norm = NormalizeExcludedAppName(argv[5]);
                    if (op == L"add") {
                        mi.AddExcludedApp(false, norm);
                        saveAndSyncMacInput(mi);
                        PrintW(ko ? L"[saeot] 특수문자 예외 앱 추가 완료: %s\n"
                                  : L"[saeot] Added special-char excluded app: %s\n", norm.c_str());
                    } else {
                        if (!mi.RemoveExcludedApp(false, norm)) {
                            PrintW(ko ? L"[오류] 목록에 없는 앱입니다: %s\n" : L"[Error] App not in list: %s\n", norm.c_str());
                            return 1;
                        }
                        saveAndSyncMacInput(mi);
                        PrintW(ko ? L"[saeot] 특수문자 예외 앱 제거 완료: %s\n"
                                  : L"[saeot] Removed special-char excluded app: %s\n", norm.c_str());
                    }
                    return 0;
                }
                printMacInputUsage();
                return 1;
            }
            if (act == L"shortcut" || act == L"item") {
                std::wstring op = (argc >= 5) ? std::wstring(argv[4]) : L"list";
                std::transform(op.begin(), op.end(), op.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
                if (op == L"list") {
                    std::wstring filter = (argc >= 6) ? std::wstring(argv[5]) : L"";
                    std::transform(filter.begin(), filter.end(), filter.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
                    const auto& tbl = GetAllMacOptionShortcuts();
                    const std::wstring trigShort = MacInputTriggerKeyShortLabel(ResolveEffectiveTriggerKey(mi.specialCharsTrigger, isKr106));
                    PrintW(ko ? L"\n[macOS 특수문자 단축키 목록 (%zu/%zu 활성)]\n"
                              : L"\n[macOS Special Character Shortcuts (%zu/%zu enabled)]\n",
                           mi.EnabledShortcutCount(), tbl.size());
                    for (const auto& def : tbl) {
                        std::wstring idW;
                        for (const char* p = def.id; *p; ++p) idW.push_back(static_cast<wchar_t>(*p));
                        const wchar_t* desc = ko ? def.nameKo : def.nameEn;
                        if (!filter.empty()) {
                            wchar_t sym[2]{ static_cast<wchar_t>(def.codePoint), L'\0' };
                            std::wstring hay = idW + L" " + def.keyLabel + L" " + sym + L" " + def.nameKo + L" " + def.nameEn;
                            std::transform(hay.begin(), hay.end(), hay.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
                            if (hay.find(filter) == std::wstring::npos) continue;
                        }
                        const bool on = mi.IsShortcutEnabled(def.id);
                        std::wstring combo = trigShort + (def.shift ? L"+Shift+" : L"+") + def.keyLabel;
                        PrintW(L"  [%s] %-20s %-14s -> %lc (U+%04X)  %s\n",
                               on ? L"ON " : L"OFF",
                               idW.c_str(),
                               combo.c_str(),
                               static_cast<wchar_t>(def.codePoint),
                               static_cast<unsigned>(def.codePoint),
                               desc);
                    }
                    PrintRawW(L"\n");
                    return 0;
                }
                if (op == L"enable-all" || op == L"all-on") {
                    mi.SetAllShortcutsEnabled(true);
                    saveAndSyncMacInput(mi);
                    PrintRawW(ko ? L"[saeot] 모든 특수문자 단축키(94개)를 활성화했습니다.\n"
                                 : L"[saeot] Enabled all 94 special character shortcuts.\n");
                    return 0;
                }
                if (op == L"disable-all" || op == L"all-off") {
                    mi.SetAllShortcutsEnabled(false);
                    saveAndSyncMacInput(mi);
                    PrintRawW(ko ? L"[saeot] 모든 특수문자 단축키(94개)를 비활성화했습니다.\n"
                                 : L"[saeot] Disabled all 94 special character shortcuts.\n");
                    return 0;
                }
                if ((op == L"enable" || op == L"disable" || op == L"on" || op == L"off") && argc >= 6) {
                    const auto* def = FindMacOptionShortcutByIdW(argv[5]);
                    if (!def) {
                        PrintW(ko ? L"[오류] 알 수 없는 단축키 ID '%s'. 'saeot_cli macinput chars shortcut list'로 확인하세요.\n"
                                  : L"[Error] Unknown shortcut ID '%s'. Run 'saeot_cli macinput chars shortcut list'.\n", argv[5]);
                        return 1;
                    }
                    const bool wantOn = (op == L"enable" || op == L"on");
                    mi.SetShortcutEnabled(def->id, wantOn);
                    saveAndSyncMacInput(mi);
                    PrintW(ko ? L"[saeot] 단축키 '%s' (%lc) %s 저장 및 적용 완료.\n"
                              : L"[saeot] Shortcut '%s' (%lc) %s and applied.\n",
                           argv[5], static_cast<wchar_t>(def->codePoint),
                           wantOn ? (ko ? L"활성화" : L"enabled") : (ko ? L"비활성화 (원본 입력 유지)" : L"disabled (passthrough)"));
                    return 0;
                }
                printMacInputUsage();
                return 1;
            }
            printMacInputUsage();
            return 1;
        }

        if (sub == L"subword" || sub == L"camel" || sub == L"nav") {
            if (argc < 4) {
                printMacInputUsage();
                return 1;
            }
            std::wstring act = argv[3];
            std::transform(act.begin(), act.end(), act.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });

            if (act == L"on" || act == L"1" || act == L"true" || act == L"enable") {
                mi.subwordNavEnabled = true;
                saveAndSyncMacInput(mi);
                PrintRawW(ko ? L"[saeot] ● macOS식 서브워드 커서 이동이 활성화되어 저장 및 적용되었습니다.\n"
                             : L"[saeot] ● macOS-style subword cursor navigation enabled and applied.\n");
                return 0;
            }
            if (act == L"off" || act == L"0" || act == L"false" || act == L"disable") {
                mi.subwordNavEnabled = false;
                saveAndSyncMacInput(mi);
                PrintRawW(ko ? L"[saeot] ○ macOS식 서브워드 커서 이동이 비활성화되어 저장 및 적용되었습니다.\n"
                             : L"[saeot] ○ macOS-style subword cursor navigation disabled and applied.\n");
                return 0;
            }
            if (act == L"gdocs-png" || act == L"gdocs" || act == L"googledocs" || act == L"png") {
                if (argc < 5) {
                    PrintW(ko ? L"  Google Docs 투명 PNG 자동 붙여넣기: %s\n"
                              : L"  Google Docs Transparent PNG Auto-Paste: %s\n",
                           mi.googleDocsPngPaste ? (ko ? L"켜짐 (on)" : L"enabled (on)") : (ko ? L"꺼짐 (off)" : L"disabled (off)"));
                    return 0;
                }
                std::wstring v = argv[4];
                std::transform(v.begin(), v.end(), v.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
                if (v == L"on" || v == L"1" || v == L"true" || v == L"enable") {
                    mi.googleDocsPngPaste = true;
                } else if (v == L"off" || v == L"0" || v == L"false" || v == L"disable") {
                    mi.googleDocsPngPaste = false;
                } else {
                    PrintRawW(ko ? L"[오류] on 또는 off를 지정하세요.\n" : L"[Error] Specify on or off.\n");
                    return 1;
                }
                saveAndSyncMacInput(mi);
                PrintW(ko ? L"[saeot] Google Docs 투명 PNG 자동 붙여넣기 저장 및 적용 완료: %s\n"
                          : L"[saeot] Google Docs transparent PNG auto-paste saved & applied: %s\n",
                       mi.googleDocsPngPaste ? (ko ? L"켜짐" : L"enabled") : (ko ? L"꺼짐" : L"disabled"));
                return 0;
            }
            if (act == L"trigger") {
                if (argc < 5) {
                    PrintRawW(ko ? L"[오류] 트리거 키를 지정하세요: capslock | auto | lalt | ralt | bothalt | rctrl | ctrlalt\n"
                                 : L"[Error] Specify trigger key: capslock | auto | lalt | ralt | bothalt | rctrl | ctrlalt\n");
                    return 1;
                }
                MacInputTriggerKey tk = MacInputTriggerKey::CapsLock;
                if (!ParseMacInputTriggerKey(argv[4], tk)) {
                    PrintW(ko ? L"[오류] 지원하지 않는 트리거 키 '%s' (capslock | auto | lalt | ralt | bothalt | rctrl | ctrlalt)\n"
                              : L"[Error] Unsupported trigger key '%s' (capslock | auto | lalt | ralt | bothalt | rctrl | ctrlalt)\n", argv[4]);
                    return 1;
                }
                mi.subwordTrigger = tk;
                saveAndSyncMacInput(mi);
                PrintW(ko ? L"[saeot] 서브워드 이동 트리거 키 저장 및 적용 완료: %s\n"
                          : L"[saeot] Subword navigation trigger key saved & applied: %s\n",
                       MacInputTriggerKeyToDisplayName(tk, isKr106).c_str());

                // Auto-sync already-registered VS Code & JetBrains IDE bridges to match the new trigger key!
                const MacInputTriggerKey eff = ResolveEffectiveTriggerKey(tk, isKr106);
                std::wstring vscNames, jbNames;
                const int nVsc = (mi.subwordVsCodeMode == MacSubwordVsCodeMode::AutoHybrid ||
                                  mi.subwordVsCodeMode == MacSubwordVsCodeMode::KeybindingsBridge)
                    ? SyncRegisteredVsCodeBridgesForTrigger(eff, &vscNames) : 0;
                const int nJb = (mi.subwordJetBrainsMode == MacSubwordJetBrainsMode::KeymapBridge)
                    ? SyncRegisteredJetBrainsBridgesForTrigger(eff, &jbNames) : 0;
                if (nVsc > 0) {
                    PrintW(ko ? L"  └ VS Code 계열 keybindings.json %d개 자동 동기화됨: %s\n"
                              : L"  └ Auto-synced keybindings.json in %d VS Code editor(s): %s\n", nVsc, vscNames.c_str());
                }
                if (nJb > 0) {
                    PrintW(ko ? L"  └ JetBrains IDE 키맵 %d개 자동 동기화됨 (IDE 재시작 필요): %s\n"
                              : L"  └ Auto-synced keymap in %d JetBrains IDE(s) (restart IDE): %s\n", nJb, jbNames.c_str());
                }
                if (nVsc > 0 || nJb > 0) {
                    SignalConfigSyncEvent();
                }
                return 0;
            }
            if (act == L"fallback") {
                if (argc < 5) {
                    PrintRawW(ko ? L"[오류] 폴백 모드를 지정하세요: ctrl | passthrough\n"
                                 : L"[Error] Specify fallback mode: ctrl | passthrough\n");
                    return 1;
                }
                MacSubwordFallbackMode fb = MacSubwordFallbackMode::FallbackCtrlWord;
                if (!ParseMacSubwordFallbackMode(argv[4], fb)) {
                    PrintW(ko ? L"[오류] 지원하지 않는 폴백 모드 '%s' (ctrl | passthrough)\n"
                              : L"[Error] Unsupported fallback mode '%s' (ctrl | passthrough)\n", argv[4]);
                    return 1;
                }
                mi.subwordFallbackMode = fb;
                saveAndSyncMacInput(mi);
                PrintW(ko ? L"[saeot] UIA 불가 시 처리 방식 저장 및 적용 완료: %s\n"
                          : L"[saeot] UIA-unavailable policy saved & applied: %s\n",
                       MacSubwordFallbackModeToDisplayName(fb).c_str());
                return 0;
            }
            if (act == L"vscode" || act == L"code") {
                std::wstring op = (argc >= 5) ? std::wstring(argv[4]) : L"status";
                std::transform(op.begin(), op.end(), op.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
                if (op == L"status" || op == L"list") {
                    PrintW(ko ? L"\n[VS Code 계열 서브워드 지원 현황 · 모드: %s]\n"
                              : L"\n[VS Code Family Subword Bridge Status · Mode: %s]\n",
                           MacSubwordVsCodeModeToDisplayName(mi.subwordVsCodeMode).c_str());
                    const auto list = InspectVsCodeKeybindingsBridgeStatuses();
                    if (list.empty()) {
                        PrintRawW(ko ? L"  감지된 VS Code 계열 편집기가 없습니다.\n\n" : L"  No VS Code family editors detected.\n\n");
                    } else {
                        for (const auto& s : list) {
                            PrintW(L"  %-16s [%s %d/6]  %s\n", s.displayName.c_str(),
                                   s.registeredCount >= 6 ? (ko ? L"등록됨" : L"Registered") : (ko ? L"미등록" : L"Unregistered"),
                                   s.registeredCount, s.keybindingsPath.c_str());
                        }
                        PrintRawW(L"\n");
                    }
                    return 0;
                }
                if (op == L"install" || op == L"register") {
                    const MacInputTriggerKey eff = ResolveEffectiveTriggerKey(mi.subwordTrigger, isKr106);
                    std::wstring names;
                    const int n = InstallAllDetectedVsCodeBridges(eff, &names);
                    SignalConfigSyncEvent();
                    PrintW(ko ? L"[saeot] %d개 VS Code 계열 편집기에 keybindings.json 6명령 브리지를 등록했습니다: %s\n"
                              : L"[saeot] Registered keybindings.json 6-command bridge in %d editor(s): %s\n",
                           n, names.empty() ? (ko ? L"(없음)" : L"(none)") : names.c_str());
                    return 0;
                }
                if (op == L"remove" || op == L"unregister" || op == L"uninstall") {
                    std::wstring names;
                    const int n = RemoveAllDetectedVsCodeBridges(&names);
                    SignalConfigSyncEvent();
                    PrintW(ko ? L"[saeot] %d개 VS Code 계열 편집기에서 keybindings.json 브리지를 해제했습니다: %s\n"
                              : L"[saeot] Removed keybindings.json bridge from %d editor(s): %s\n",
                           n, names.empty() ? (ko ? L"(없음)" : L"(none)") : names.c_str());
                    return 0;
                }
                MacSubwordVsCodeMode vm = MacSubwordVsCodeMode::AutoHybrid;
                if (!ParseMacSubwordVsCodeMode(op, vm)) {
                    PrintW(ko ? L"[오류] 지원하지 않는 VS Code 모드 '%s' (auto | keybindings | tsf | none | status | install | remove)\n"
                              : L"[Error] Unsupported VS Code mode '%s' (auto | keybindings | tsf | none | status | install | remove)\n", argv[4]);
                    return 1;
                }
                mi.subwordVsCodeMode = vm;
                saveAndSyncMacInput(mi);
                PrintW(ko ? L"[saeot] VS Code 서브워드 지원 모드 저장 및 적용 완료: %s\n"
                          : L"[saeot] VS Code subword mode saved & applied: %s\n",
                       MacSubwordVsCodeModeToDisplayName(vm).c_str());
                return 0;
            }
            if (act == L"jetbrains" || act == L"jb" || act == L"rider" || act == L"idea") {
                std::wstring op = (argc >= 5) ? std::wstring(argv[4]) : L"status";
                std::transform(op.begin(), op.end(), op.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
                if (op == L"status" || op == L"list") {
                    PrintW(ko ? L"\n[JetBrains IDE 서브워드 지원 현황 · 모드: %s]\n"
                              : L"\n[JetBrains IDE Subword Bridge Status · Mode: %s]\n",
                           MacSubwordJetBrainsModeToDisplayName(mi.subwordJetBrainsMode).c_str());
                    const auto list = InspectJetBrainsKeymapBridgeStatuses();
                    if (list.empty()) {
                        PrintRawW(ko ? L"  감지된 JetBrains IDE / Android Studio가 없습니다.\n\n"
                                     : L"  No JetBrains IDEs or Android Studio detected.\n\n");
                    } else {
                        for (const auto& s : list) {
                            PrintW(L"  %-20s [%s %d/6 · %s]  %s\n", s.ideName.c_str(),
                                   (s.isActiveKeymap && s.registeredActionCount >= 6) ? (ko ? L"등록·활성" : L"Active") : (ko ? L"미등록" : L"Inactive"),
                                   s.registeredActionCount, s.activeKeymapName.c_str(), s.configDir.c_str());
                        }
                        PrintRawW(L"\n");
                    }
                    return 0;
                }
                if (op == L"install" || op == L"register") {
                    const MacInputTriggerKey eff = ResolveEffectiveTriggerKey(mi.subwordTrigger, isKr106);
                    std::wstring names;
                    const int n = InstallAllDetectedJetBrainsBridges(eff, &names);
                    PrintW(ko ? L"[saeot] %d개 JetBrains IDE에 InDifferentHumpsMode 키맵을 등록했습니다 (IDE 재시작 필요): %s\n"
                              : L"[saeot] Registered InDifferentHumpsMode keymap in %d IDE(s) (restart IDE): %s\n",
                           n, names.empty() ? (ko ? L"(없음)" : L"(none)") : names.c_str());
                    return 0;
                }
                if (op == L"remove" || op == L"unregister" || op == L"uninstall") {
                    std::wstring names;
                    const int n = RemoveAllDetectedJetBrainsBridges(&names);
                    PrintW(ko ? L"[saeot] %d개 JetBrains IDE에서 키맵을 해제하고 원본 키맵을 복원했습니다: %s\n"
                              : L"[saeot] Removed keymap & restored original keymap in %d IDE(s): %s\n",
                           n, names.empty() ? (ko ? L"(없음)" : L"(none)") : names.c_str());
                    return 0;
                }
                MacSubwordJetBrainsMode jm = MacSubwordJetBrainsMode::KeymapBridge;
                if (!ParseMacSubwordJetBrainsMode(op, jm)) {
                    PrintW(ko ? L"[오류] 지원하지 않는 JetBrains 모드 '%s' (keymap | none | status | install | remove)\n"
                              : L"[Error] Unsupported JetBrains mode '%s' (keymap | none | status | install | remove)\n", argv[4]);
                    return 1;
                }
                mi.subwordJetBrainsMode = jm;
                saveAndSyncMacInput(mi);
                PrintW(ko ? L"[saeot] JetBrains IDE 서브워드 지원 모드 저장 및 적용 완료: %s\n"
                          : L"[saeot] JetBrains IDE subword mode saved & applied: %s\n",
                       MacSubwordJetBrainsModeToDisplayName(jm).c_str());
                return 0;
            }
            if (act == L"exclude" || act == L"excl") {
                std::wstring op = (argc >= 5) ? std::wstring(argv[4]) : L"list";
                std::transform(op.begin(), op.end(), op.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
                if (op == L"list") {
                    PrintW(ko ? L"  서브워드 이동 예외 앱 (%zu개): %s\n" : L"  Subword Nav Excluded Apps (%zu): %s\n",
                           mi.subwordExcludedApps.size(), joinApps(mi.subwordExcludedApps, ko).c_str());
                    return 0;
                }
                if (op == L"clear") {
                    const size_t n = mi.subwordExclusionEntries.size();
                    mi.ClearExcludedApps(true);
                    saveAndSyncMacInput(mi);
                    PrintW(ko ? L"[saeot] 서브워드 이동 예외 앱 %zu개를 모두 삭제했습니다.\n"
                              : L"[saeot] Cleared all %zu excluded app(s) for subword navigation.\n", n);
                    return 0;
                }
                if ((op == L"add" || op == L"remove" || op == L"del") && argc >= 6) {
                    const std::wstring norm = NormalizeExcludedAppName(argv[5]);
                    if (op == L"add") {
                        mi.AddExcludedApp(true, norm);
                        saveAndSyncMacInput(mi);
                        PrintW(ko ? L"[saeot] 서브워드 이동 예외 앱 추가 완료: %s\n"
                                  : L"[saeot] Added subword excluded app: %s\n", norm.c_str());
                    } else {
                        if (!mi.RemoveExcludedApp(true, norm)) {
                            PrintW(ko ? L"[오류] 목록에 없는 앱입니다: %s\n" : L"[Error] App not in list: %s\n", norm.c_str());
                            return 1;
                        }
                        saveAndSyncMacInput(mi);
                        PrintW(ko ? L"[saeot] 서브워드 이동 예외 앱 제거 완료: %s\n"
                                  : L"[saeot] Removed subword excluded app: %s\n", norm.c_str());
                    }
                    return 0;
                }
                printMacInputUsage();
                return 1;
            }
            printMacInputUsage();
            return 1;
        }

        printMacInputUsage();
        return 1;
    }

    if (cmd == L"gui" || cmd == L"preview") {
        int pageIdx = 0;
        if (argc >= 3 && (_wcsicmp(argv[2], L"fontsub") == 0 || _wcsicmp(argv[2], L"font-sub") == 0)) {
            pageIdx = 1;
        } else if (argc >= 3 && (_wcsicmp(argv[2], L"macinput") == 0 || _wcsicmp(argv[2], L"mac-input") == 0)) {
            pageIdx = 2;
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
        const bool firstCliInstall = !LoadConfigFromIni(GetDefaultConfigPath(), cfg, &excl, &gen);
        if (firstCliInstall) {
            SaveConfigToIni(GetDefaultConfigPath(), cfg, excl, &gen);
        }
        if (firstCliInstall && !HasSavedSystemIconSettings()) {
            InitializeFirstInstallSystemIconsIfNeeded(/*applyToRegistry=*/elevated);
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
                } else if (IsMsiInstallerProcessName(nameLow) &&
                           !HasVisibleTopLevelWindowForPid(pid) &&
                           !IsInteractiveMsiInstallerPid(pid)) {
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

    if (cmd == L"system" || cmd == L"sys" || cmd == L"shell-icons") {
        const bool ko = (i18n::GetActiveLanguageCode() == L"ko");
        std::wstring sub = (argc >= 3 && argv[2]) ? argv[2] : L"status";
        std::transform(sub.begin(), sub.end(), sub.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });

        if (sub == L"help" || sub == L"-h" || sub == L"--help") {
            PrintRawW(ko
                ? L"\n[saeot_cli system 사용법 · 시스템 아이콘 오버레이]\n"
                  L"  saeot_cli system [status]                                       현재 바로가기 화살표·관리자 방패 설정 확인\n"
                  L"  saeot_cli system shortcut <default|hidden|minimal|badge|dot|custom> [--size 16|32|48|96|all] [--ico <경로>] [--restart-explorer]\n"
                  L"  saeot_cli system shield   <default|hidden|minimal|badge|dot|custom> [--size 16|32|48|96|all] [--ico <경로>] [--restart-explorer]\n"
                  L"  saeot_cli system apply [--restart-explorer]                     저장된 설정으로 다중 해상도 .ico 재생성 및 적용\n"
                  L"  saeot_cli system reset [--restart-explorer]                     바로가기·방패 아이콘을 Windows 순정 상태로 복원\n"
                  L"  saeot_cli system refresh-explorer                               아이콘 캐시 삭제 및 탐색기(Explorer) 재시작\n\n"
                : L"\n[saeot_cli system Usage · System Shell Icon Overlays]\n"
                  L"  saeot_cli system [status]                                       Show current Shortcut Arrow & UAC Shield settings\n"
                  L"  saeot_cli system shortcut <default|hidden|minimal|badge|dot|custom> [--size 16|32|48|96|all] [--ico <path>] [--restart-explorer]\n"
                  L"  saeot_cli system shield   <default|hidden|minimal|badge|dot|custom> [--size 16|32|48|96|all] [--ico <path>] [--restart-explorer]\n"
                  L"  saeot_cli system apply [--restart-explorer]                     Regenerate multi-resolution .ico files and apply\n"
                  L"  saeot_cli system reset [--restart-explorer]                     Restore stock Windows Shortcut Arrow & UAC Shield\n"
                  L"  saeot_cli system refresh-explorer                               Purge iconcache_*.db and restart Explorer cleanly\n\n");
            return 0;
        }

        if (sub == L"status" || sub == L"show") {
            SystemIconSettings si{};
            LoadSystemIconSettings(si);
            const LiveShellIconsRegistryState live = QueryLiveShellIconsRegistryState();
            PrintW(ko ? L"\n[시스템 디자인 설정 · 셸 아이콘 오버레이]\n" : L"\n[System Design Settings · Shell Icon Overlays]\n");
            PrintW(ko ? L"  바로가기 화살표 (Shell Icons\\29):\n" : L"  Shortcut Arrow (Shell Icons\\29):\n");
            PrintW(L"    16px(Small): %s | 32px(Medium): %s | 48px(Large): %s | 96px+(XL): %s\n",
                   ShellOverlayStyleToToken(si.shortcut.At(ShellIconSizeTier::Small16)),
                   ShellOverlayStyleToToken(si.shortcut.At(ShellIconSizeTier::Medium32)),
                   ShellOverlayStyleToToken(si.shortcut.At(ShellIconSizeTier::Large48)),
                   ShellOverlayStyleToToken(si.shortcut.At(ShellIconSizeTier::ExtraLarge96)));
            if (!si.shortcut.customIcoPath.empty()) {
                PrintW(L"    Custom .ico: %s\n", si.shortcut.customIcoPath.c_str());
            }
            PrintW(L"    Registry 29: %s\n", live.hasShortcutOverride ? live.shortcutValue.c_str() : L"(Windows Default)");

            PrintW(ko ? L"  관리자 권한 방패 (Shell Icons\\77):\n" : L"  UAC Admin Shield (Shell Icons\\77):\n");
            PrintW(L"    16px(Small): %s | 32px(Medium): %s | 48px(Large): %s | 96px+(XL): %s\n",
                   ShellOverlayStyleToToken(si.shield.At(ShellIconSizeTier::Small16)),
                   ShellOverlayStyleToToken(si.shield.At(ShellIconSizeTier::Medium32)),
                   ShellOverlayStyleToToken(si.shield.At(ShellIconSizeTier::Large48)),
                   ShellOverlayStyleToToken(si.shield.At(ShellIconSizeTier::ExtraLarge96)));
            if (!si.shield.customIcoPath.empty()) {
                PrintW(L"    Custom .ico: %s\n", si.shield.customIcoPath.c_str());
            }
            PrintW(L"    Registry 77: %s\n\n", live.hasShieldOverride ? live.shieldValue.c_str() : L"(Windows Default)");
            return 0;
        }

        if (sub == L"refresh-explorer" || sub == L"restart-explorer") {
            bool purged = false;
            const bool ok = RefreshShellIconCache(/*restartExplorer=*/true, &purged);
            PrintW(ko ? L"[saeot] %s 탐색기를 재시작하고 아이콘 캐시를 새로고침했습니다%s.\n"
                      : L"[saeot] %s Restarted Explorer and refreshed icon cache%s.\n",
                   ok ? L"✓" : L"!", purged ? (ko ? L" (iconcache 삭제됨)" : L" (iconcache purged)") : L"");
            return ok ? 0 : 1;
        }

        bool restartExplorer = false;
        for (int i = 2; i < argc; ++i) {
            if (argv[i] && (_wcsicmp(argv[i], L"--restart-explorer") == 0 || _wcsicmp(argv[i], L"--refresh-explorer") == 0)) {
                restartExplorer = true;
            }
        }

        if (sub == L"reset" || sub == L"restore") {
            SystemIconSettings defaults{};
            SaveSystemIconSettings(defaults);
            const ShellIconApplyResult ar = RestoreNativeShellIcons();
            if (ar.needsAdmin) {
                PrintRawW(ko ? L"[saeot] ✗ HKLM Shell Icons 복원에는 관리자 권한이 필요합니다.\n"
                             : L"[saeot] ✗ Administrator privileges are required to restore HKLM Shell Icons.\n");
                return 1;
            }
            if (restartExplorer) {
                RefreshShellIconCache(true, nullptr);
            }
            PrintRawW(ko ? L"[saeot] ✓ 바로가기 화살표와 관리자 방패 아이콘을 Windows 순정 상태로 복원했습니다.\n"
                         : L"[saeot] ✓ Restored Shortcut Arrow and UAC Shield overlays to stock Windows defaults.\n");
            if (!restartExplorer) {
                PrintRawW(ko ? L"  ※ 즉시 반영하려면 'saeot_cli system refresh-explorer'를 실행하거나 재로그인하세요.\n"
                             : L"  * Run 'saeot_cli system refresh-explorer' or sign out/in to apply immediately.\n");
            }
            return 0;
        }

        if (sub == L"apply") {
            SystemIconSettings si{};
            LoadSystemIconSettings(si);
            const ShellIconApplyResult ar = ApplySystemIconSettings(si);
            if (ar.needsAdmin) {
                PrintRawW(ko ? L"[saeot] ✗ HKLM Shell Icons 적용에는 관리자 권한이 필요합니다.\n"
                             : L"[saeot] ✗ Administrator privileges are required to apply HKLM Shell Icons.\n");
                return 1;
            }
            if (ar.icoWriteFailed) {
                PrintW(L"[saeot] ✗ %s\n", ar.errorDetail.c_str());
                return 1;
            }
            if (restartExplorer) RefreshShellIconCache(true, nullptr);
            PrintRawW(ko ? L"[saeot] ✓ 시스템 아이콘 오버레이 설정을 적용했습니다.\n"
                         : L"[saeot] ✓ Applied system shell icon overlay settings.\n");
            return 0;
        }

        if (sub == L"shortcut" || sub == L"arrow" || sub == L"shield" || sub == L"uac") {
            if (argc < 4 || !argv[3]) {
                PrintRawW(ko ? L"[saeot] 스타일을 지정하세요: default | hidden | minimal | badge | dot | custom\n"
                             : L"[saeot] Specify style: default | hidden | minimal | badge | dot | custom\n");
                return 1;
            }
            ShellOverlayStyle st = ShellOverlayStyle::Default;
            if (!ParseShellOverlayStyleToken(argv[3], st)) {
                PrintW(ko ? L"[saeot] 알 수 없는 스타일: %s (default|hidden|minimal|badge|dot|custom)\n"
                          : L"[saeot] Unknown style: %s (default|hidden|minimal|badge|dot|custom)\n", argv[3]);
                return 1;
            }
            bool applyAllSizes = true;
            ShellIconSizeTier targetTier = ShellIconSizeTier::Medium32;
            std::wstring customIco;
            for (int i = 4; i < argc; ++i) {
                if (!argv[i]) continue;
                if ((_wcsicmp(argv[i], L"--size") == 0 || _wcsicmp(argv[i], L"-s") == 0) && i + 1 < argc && argv[i + 1]) {
                    std::wstring szArg = argv[++i];
                    if (_wcsicmp(szArg.c_str(), L"all") == 0) {
                        applyAllSizes = true;
                    } else if (ParseShellIconSizeTierToken(szArg, targetTier)) {
                        applyAllSizes = false;
                    } else {
                        PrintW(ko ? L"[saeot] 알 수 없는 아이콘 크기: %s (16|32|48|96|all)\n"
                                  : L"[saeot] Unknown icon size: %s (16|32|48|96|all)\n", szArg.c_str());
                        return 1;
                    }
                } else if (_wcsicmp(argv[i], L"--ico") == 0 && i + 1 < argc && argv[i + 1]) {
                    customIco = argv[++i];
                }
            }

            SystemIconSettings si{};
            LoadSystemIconSettings(si);
            ShellOverlayConfig& targetCfg = (sub == L"shortcut" || sub == L"arrow") ? si.shortcut : si.shield;
            if (applyAllSizes) {
                targetCfg.SetAll(st);
            } else {
                targetCfg.At(targetTier) = st;
            }
            if (!customIco.empty()) {
                targetCfg.customIcoPath = customIco;
            }
            if (!SaveSystemIconSettings(si)) {
                PrintRawW(ko ? L"[saeot] ✗ system_settings.ini 저장에 실패했습니다.\n"
                             : L"[saeot] ✗ Failed to save system_settings.ini.\n");
                return 1;
            }
            const ShellIconApplyResult ar = ApplySystemIconSettings(si);
            if (ar.needsAdmin) {
                PrintRawW(ko ? L"[saeot] ✗ HKLM Shell Icons 변경에는 관리자 권한이 필요합니다.\n"
                             : L"[saeot] ✗ Administrator privileges are required to update HKLM Shell Icons.\n");
                return 1;
            }
            if (ar.icoWriteFailed) {
                PrintW(L"[saeot] ✗ %s\n", ar.errorDetail.c_str());
                return 1;
            }
            if (restartExplorer) {
                RefreshShellIconCache(true, nullptr);
            }
            PrintW(ko ? L"[saeot] ✓ %s 오버레이를 '%s'(%s)로 적용했습니다.\n"
                      : L"[saeot] ✓ Applied %s overlay -> '%s' (%s).\n",
                   (sub == L"shortcut" || sub == L"arrow") ? (ko ? L"바로가기 화살표" : L"Shortcut Arrow")
                                                           : (ko ? L"관리자 권한 방패" : L"UAC Admin Shield"),
                   ShellOverlayStyleToToken(st),
                   applyAllSizes ? L"all sizes" : ShellIconSizeTierToToken(targetTier));
            if (!restartExplorer) {
                PrintRawW(ko ? L"  ※ 즉시 반영하려면 'saeot_cli system refresh-explorer'를 실행하거나 탐색기를 재시작하세요.\n"
                             : L"  * Run 'saeot_cli system refresh-explorer' or restart Explorer to see changes immediately.\n");
            }
            return 0;
        }

        PrintW(ko ? L"[saeot] 알 수 없는 system 하위 명령: %s ('saeot_cli system help' 참조)\n"
                  : L"[saeot] Unknown system subcommand: %s (see 'saeot_cli system help')\n", sub.c_str());
        return 1;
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
                    PrintRawW(i18n::PickActive5(
                        L"  사용자 설정 및 로그 파일(saeot.ini, font_sub.ini, logs)도 함께 삭제하시겠습니까? [Y/n]: ",
                        L"  Also delete user settings and logs (saeot.ini, font_sub.ini, logs)? [Y/n]: ",
                        L"  ユーザー設定とログファイル（saeot.ini, font_sub.ini, logs）も削除しますか？ [Y/n]: ",
                        L"  是否同时删除用户设置和日志文件（saeot.ini、font_sub.ini、logs）？[Y/n]: ",
                        L"  是否同時刪除使用者設定與記錄檔（saeot.ini、font_sub.ini、logs）？[Y/n]: "));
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
        RestoreNativeShellIcons();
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
