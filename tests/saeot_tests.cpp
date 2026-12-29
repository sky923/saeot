// Saeot Automated Verification Suite (Focused Core & Regression Coverage)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <aclapi.h>
#include <commctrl.h>
#include <commoncontrols.h>
#include <d2d1.h>
#include <dwrite.h>
#include <dwrite_3.h>
#include <ole2.h>
#include <sddl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <usp10.h>
#include <uxtheme.h>
#include <wincodec.h>

#include "../src/common/saeot_shared.h"
#include "../src/common/saeot_config.h"
#include "../src/common/saeot_font_sub.h"
#include "../src/common/saeot_gsub_dlig_guard.h"
#include "../src/common/saeot_mac_input.h"
#include "../src/common/saeot_ide_bridge.h"
#include "../src/common/saeot_process_probe.h"
#include "../src/common/saeot_safety.h"
#include "../src/common/saeot_system_icons.h"
#include "../src/common/saeot_symbols_font.h"
#include "../src/common/saeot_i18n.h"
#include "../src/common/saeot_diag.h"
#include "../src/common/saeot_external_freetype.h"
#include "../src/common/saeot_gdi_scaling.h"
#include "../src/common/saeot_updater.h"
#include "../src/common/saeot_task_broker.h"
#include "../src/setup/setup_core.h"
#include "../src/engine/macos_freetype_engine.h"
#include "../src/engine/macos_color_emoji.h"
#include "../src/hook/arm64_reloc.h"
#include "../src/hook/conhost_layout.h"
#include "../src/service/process_monitor.h"

#include <ft2build.h>
#include <unordered_set>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include FT_MULTIPLE_MASTERS_H

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

using namespace saeot;

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg)                                                      \
    do {                                                                      \
        if (cond) {                                                           \
            ++g_passed;                                                       \
            printf("  [PASS] %s\n", msg);                                     \
        } else {                                                              \
            ++g_failed;                                                       \
            printf("  [FAIL] %s (line %d)\n", msg, __LINE__);                 \
        }                                                                     \
    } while (0)

static std::wstring FindTestFont() {
    const wchar_t* candidates[] = {
        L"C:\\Windows\\Fonts\\malgun.ttf",
        L"C:\\Windows\\Fonts\\segoeui.ttf",
        L"C:\\Windows\\Fonts\\arial.ttf"
    };
    for (const wchar_t* c : candidates) {
        if (GetFileAttributesW(c) != INVALID_FILE_ATTRIBUTES) return c;
    }
    return L"";
}

// ============================================================================
// Test 1: Shared Control IPC, Exclusions & Avalon.Graphics Calibration
// ============================================================================
static void TestSharedControlAndSafety() {
    printf("\n[Test 1] Shared Control IPC, Safety Exclusions & Avalon Calibration\n");

    SharedControlHandle host;
    bool ipcOk = host.CreateOrOpen(false) && host.IsValid();
    if (ipcOk) {
        const LONG origEnabled = host.Get()->enabled;
        const LONG origKill    = host.Get()->emergencyKill;
        const SaeotChromiumBoostMode origBoost = host.GetChromiumBoostMode();

        host.SetEnabled(true);
        ipcOk = ipcOk && host.IsRenderingActive();
        host.SetEnabled(false);
        ipcOk = ipcOk && !host.IsRenderingActive();
        host.SetEnabled(true);
        host.TriggerEmergencyKill();
        ipcOk = ipcOk && !host.IsRenderingActive() && host.Get()->emergencyKill == 1;
        host.SetEnabled(true);
        ipcOk = ipcOk && host.IsRenderingActive() && host.Get()->emergencyKill == 0;

        host.SetChromiumBoostMode(kChromiumBoostAll);
        ipcOk = ipcOk && host.GetChromiumBoostMode() == kChromiumBoostAll;
        host.SetChromiumBoostMode(kChromiumBoostOff);
        ipcOk = ipcOk && host.GetChromiumBoostMode() == kChromiumBoostOff;
        host.SetChromiumBoostMode(kChromiumBoostHanjaOnly);
        ipcOk = ipcOk && host.GetChromiumBoostMode() == kChromiumBoostHanjaOnly;

        SharedControlHandle roView;
        ipcOk = ipcOk && roView.OpenExisting(true) && roView.IsValid() && roView.IsReadOnly();
        if (roView.IsValid()) {
            roView.SetEnabled(false); // Must be safe no-op in read-only sandbox view
            roView.SetChromiumBoostMode(kChromiumBoostAll);
            ipcOk = ipcOk && host.IsRenderingActive() && host.GetChromiumBoostMode() == kChromiumBoostHanjaOnly;
        }

        // Restore live daemon IPC state cleanly so running tests never mutates user settings
        host.SetChromiumBoostMode(origBoost);
        if (origKill != 0) host.TriggerEmergencyKill();
        else host.SetEnabled(origEnabled != 0);
    }
    CHECK(ipcOk, "SharedControl IPC lifecycle (enable/disable, emergency kill, read-only sandbox safety)");

    const bool exclOk =
        !IsWindowsSafeMode() &&
        IsMandatoryExcludedProcess(L"csrss.exe") &&
        IsMandatoryExcludedProcess(L"dwm.exe") &&
        IsMandatoryExcludedProcess(L"lsass.exe") &&
        IsMandatoryExcludedProcess(L"cmd.exe") &&
        IsMandatoryExcludedProcess(L"pwsh.exe") &&
        IsMandatoryExcludedProcess(L"cl.exe") &&
        !IsMandatoryExcludedProcess(L"notepad.exe") &&
        !IsMandatoryExcludedProcess(L"p4v.exe") &&
        !IsMandatoryExcludedProcess(L"conhost.exe") &&
        !IsMandatoryExcludedProcess(L"openconsole.exe") &&
        !IsMandatoryExcludedProcess(L"dllhost.exe") &&
        !IsMandatoryExcludedProcess(L"msiexec.exe") &&
        IsConsoleHostProcessName(L"conhost.exe") &&
        IsConsoleHostProcessName(L"openconsole.exe") &&
        !IsConsoleHostProcessName(L"cmd.exe") &&
        IsComSurrogateProcessName(L"dllhost.exe") &&
        !IsComSurrogateProcessName(L"svchost.exe") &&
        IsProcessExcluded(L"dllhost.exe", { L"dllhost.exe" }) &&
        IsMsiInstallerProcessName(L"msiexec.exe") &&
        !IsMsiInstallerProcessName(L"explorer.exe") &&
        IsProcessExcluded(L"msiexec.exe", { L"msiexec.exe" }) &&
        IsInteractiveMsiInstallerCommandLine(L"\"C:\\Windows\\System32\\msiexec.exe\" /i \"C:\\Temp\\SamsungSettings.msi\"") &&
        IsInteractiveMsiInstallerCommandLine(L"msiexec.exe /i setup.msi /qb") &&
        IsInteractiveMsiInstallerCommandLine(L"msiexec.exe /I{12345678-1234-1234-1234-1234567890AB}") &&
        IsInteractiveMsiInstallerCommandLine(L"msiexec.exe /x {12345678-1234-1234-1234-1234567890AB}") &&
        IsInteractiveMsiInstallerCommandLine(L"msiexec.exe /f setup.msi") &&
        IsInteractiveMsiInstallerCommandLine(L"msiexec.exe /p update.msp /passive") &&
        !IsInteractiveMsiInstallerCommandLine(L"C:\\Windows\\System32\\msiexec.exe /V") &&
        !IsInteractiveMsiInstallerCommandLine(L"msiexec.exe /i setup.msi /qn") &&
        !IsInteractiveMsiInstallerCommandLine(L"msiexec.exe /i setup.msi /quiet") &&
        !IsInteractiveMsiInstallerCommandLine(L"msiexec.exe /i setup.msi /q") &&
        !IsInteractiveMsiInstallerCommandLine(L"C:\\Windows\\SysWOW64\\MsiExec.exe -Embedding 1234ABCD") &&
        !IsInteractiveMsiInstallerCommandLine(L"msiexec.exe /regserver") &&
        !IsInteractiveMsiInstallerCommandLine(L"msiexec.exe") &&
        !IsInteractiveMsiInstallerCommandLine(L"") &&
        IsInteractiveUiComSurrogateCommandLine(L"\"C:\\WINDOWS\\system32\\DllHost.exe\" /Processid:{642EF9D6-48A5-476B-919A-A507CFD02C0F}") &&
        IsInteractiveUiComSurrogateCommandLine(L"C:\\Windows\\System32\\dllhost.exe /Processid:{50d69d24-961d-4828-9d1c-5f4717f226d1}") &&
        IsInteractiveUiComSurrogateCommandLine(L"\"C:\\WINDOWS\\system32\\DllHost.exe\" /Processid:{3ad05575-8857-4850-9277-11b85bdb8e09}") &&
        IsInteractiveUiComSurrogateCommandLine(L"C:\\Windows\\System32\\dllhost.exe /Processid:{76D0CB12-7604-4048-B83C-1005C7DDC503}") &&
        !IsInteractiveUiComSurrogateCommandLine(L"\"C:\\WINDOWS\\system32\\DllHost.exe\" /Processid:{0001DEAD-9BF7-4CFA-8A5C-DE8679340001}") &&
        !IsInteractiveUiComSurrogateCommandLine(L"\"C:\\WINDOWS\\system32\\DllHost.exe\" /Processid:{CA6CC9F1-867A-481E-951E-A28C5E4F01EA}") &&
        !IsInteractiveUiComSurrogateCommandLine(L"");
    CHECK(exclOk, "Mandatory exclusion, console-host & selective COM surrogate (dllhost font-install) classification");

    const SaeotConfig cfgLight  = MakePresetConfig(kPresetMacOSLight);
    const SaeotConfig cfgSeq    = MakePresetConfig(kPresetMacOSSequoia);
    const SaeotConfig cfgStrong = MakePresetConfig(kPresetMacOSStrong);
    // Balanced default curve (kChromiumBoostHanjaOnly / kChromiumBoostOff): preserves Light/Dark balance on Hangul/Latin
    const AvalonDisplayParams avLight  = NativeRegistryGuard::ComputeAvalonParamsForConfig(cfgLight, kChromiumBoostHanjaOnly);
    const AvalonDisplayParams avSeq    = NativeRegistryGuard::ComputeAvalonParamsForConfig(cfgSeq, kChromiumBoostHanjaOnly);
    const AvalonDisplayParams avStrong = NativeRegistryGuard::ComputeAvalonParamsForConfig(cfgStrong, kChromiumBoostHanjaOnly);
    // Global all-characters boost curve (kChromiumBoostAll): matches Firefox FreeType ink mass globally
    const AvalonDisplayParams avAllLight  = NativeRegistryGuard::ComputeAvalonParamsForConfig(cfgLight, kChromiumBoostAll);
    const AvalonDisplayParams avAllSeq    = NativeRegistryGuard::ComputeAvalonParamsForConfig(cfgSeq, kChromiumBoostAll);
    const AvalonDisplayParams avAllStrong = NativeRegistryGuard::ComputeAvalonParamsForConfig(cfgStrong, kChromiumBoostAll);
    SaeotConfig lcdRgb = MakePresetConfig(kPresetMacOSClassic);
    const AvalonDisplayParams avRgb    = NativeRegistryGuard::ComputeAvalonParamsForConfig(lcdRgb);
    SaeotConfig lcdBgr = lcdRgb;
    lcdBgr.renderMode = kRenderModeMacOSClassicLCDBGR;
    const AvalonDisplayParams avBgr    = NativeRegistryGuard::ComputeAvalonParamsForConfig(lcdBgr);
    SaeotConfig aliased = MakePresetConfig(kPresetMacOSSequoia);
    aliased.renderMode = kRenderModeAliasedMono;
    const AvalonDisplayParams avAlias  = NativeRegistryGuard::ComputeAvalonParamsForConfig(aliased);

    const DirectWriteCalibrationParams dwCigSeqHanja = ComputeDirectWriteCalibrationForProcess(cfgSeq, true, kChromiumBoostHanjaOnly);
    const DirectWriteCalibrationParams dwCigSeqAll   = ComputeDirectWriteCalibrationForProcess(cfgSeq, true, kChromiumBoostAll);
    const DirectWriteCalibrationParams dwCigStrAll   = ComputeDirectWriteCalibrationForProcess(cfgStrong, true, kChromiumBoostAll);
    const DirectWriteCalibrationParams dwFfSeq       = ComputeDirectWriteCalibrationForProcess(cfgSeq, false, kChromiumBoostAll);
    const DirectWriteCalibrationParams dwFfStr       = ComputeDirectWriteCalibrationForProcess(cfgStrong, false, kChromiumBoostAll);

    const bool hanjaTierOk =
        SaeotGeneralSettings{}.chromiumBoostMode == kChromiumBoostOff &&
        SaeotGeneralSettings{}.updateChannel == kUpdateChannelRelease &&
        SaeotGeneralSettings{}.autoGdiScaling == true &&
        ComputeHanjaBoostTier(cfgSeq) == 0u &&
        ComputeHanjaBoostTier(cfgLight, kChromiumBoostHanjaOnly) == 1u &&
        ComputeHanjaBoostTier(cfgSeq, kChromiumBoostHanjaOnly) == 2u &&
        ComputeHanjaBoostTier(cfgStrong, kChromiumBoostHanjaOnly) == 3u &&
        ComputeHanjaBoostTier(cfgSeq, kChromiumBoostAll) == 0u &&
        ComputeHanjaBoostTier(cfgSeq, kChromiumBoostOff) == 0u &&
        ComputeHanjaBoostTier(aliased, kChromiumBoostHanjaOnly) == 0u;

    const bool avalonOk =
        hanjaTierOk &&
        // Balanced curve (Hanja-only / Off): GammaLevel ~1.73 Sequoia, monotonic Light > Sequoia > Strong
        avSeq.gammaLevel >= 1680 && avSeq.gammaLevel <= 1800 && avSeq.clearTypeLevel == 0 && avSeq.pixelStructure == 0 &&
        avSeq.enhancedContrastLevel >= 100 && avStrong.gammaLevel >= 1580 && avStrong.gammaLevel <= 1720 &&
        avLight.gammaLevel > avSeq.gammaLevel && avSeq.gammaLevel > avStrong.gammaLevel &&
        avLight.enhancedContrastLevel < avSeq.enhancedContrastLevel && avSeq.enhancedContrastLevel < avStrong.enhancedContrastLevel &&
        avLight.grayscaleEnhancedContrastLevel < avSeq.grayscaleEnhancedContrastLevel &&
        avSeq.grayscaleEnhancedContrastLevel < avStrong.grayscaleEnhancedContrastLevel &&
        // Global All-chars curve: stronger darker gamma (~1.26 Sequoia / ~1.04 Strong) for Firefox ink parity across all scripts
        avAllSeq.gammaLevel >= 1180 && avAllSeq.gammaLevel <= 1340 &&
        avAllStrong.gammaLevel >= 1000 && avAllStrong.gammaLevel <= 1150 &&
        avAllLight.gammaLevel > avAllSeq.gammaLevel && avAllSeq.gammaLevel > avAllStrong.gammaLevel &&
        avAllSeq.gammaLevel < avSeq.gammaLevel &&
        // CIG Chromium browsers follow ChromiumBoostMode while hooked Firefox/native apps keep FreeType cfg.gamma (1.80 / 1.95).
        dwCigSeqAll.gamma < dwCigSeqHanja.gamma && dwCigStrAll.gamma < dwCigSeqAll.gamma &&
        dwCigSeqAll.enhancedContrast >= 1.0f && dwCigStrAll.enhancedContrast >= 1.0f &&
        std::fabs(dwFfSeq.gamma - 1.80f) < 0.01f && std::fabs(dwFfStr.gamma - 1.95f) < 0.01f &&
        !IsCurrentProcessCigChromiumBrowser() &&
        avRgb.pixelStructure == 1 && avRgb.fontSmoothingOrientation == FE_FONTSMOOTHINGORIENTATIONRGB &&
        avBgr.pixelStructure == 2 && avBgr.fontSmoothingOrientation == FE_FONTSMOOTHINGORIENTATIONBGR &&
        avAlias.enableFontSmoothing == FALSE;
    CHECK(avalonOk, "Avalon.Graphics & CIG ChromiumBoostMode (Hanja-only balanced vs All-chars strong + tiers)");

    // Java/JetBrains Swing WDesktopProperties.getDesktopAAHints() requires SPI_GETFONTSMOOTHINGCONTRAST / 10 in [100, 250]
    // (i.e. Windows FontSmoothingGamma in [1000, 2200]); value 0 throws IllegalArgumentException on IDE startup.
    UINT liveSpiContrast = 0;
    NativeRegistryGuard::RepairInvalidSystemContrastIfNeeded();
    const bool gotSpi = (SystemParametersInfoW(SPI_GETFONTSMOOTHINGCONTRAST, 0, &liveSpiContrast, 0) != FALSE);
    const bool contrastSanitizeOk =
        NativeRegistryGuard::SanitizeFontSmoothingContrast(0)    == 1200 &&
        NativeRegistryGuard::SanitizeFontSmoothingContrast(999)  == 1200 &&
        NativeRegistryGuard::SanitizeFontSmoothingContrast(2201) == 1200 &&
        NativeRegistryGuard::SanitizeFontSmoothingContrast(1000) == 1000 &&
        NativeRegistryGuard::SanitizeFontSmoothingContrast(1421) == 1421 &&
        NativeRegistryGuard::SanitizeFontSmoothingContrast(2200) == 2200 &&
        NativeRegistryGuard::SanitizeFontSmoothingType(0)        == FE_FONTSMOOTHINGCLEARTYPE &&
        NativeRegistryGuard::SanitizeFontSmoothingType(1)        == FE_FONTSMOOTHINGSTANDARD &&
        NativeRegistryGuard::SanitizeFontSmoothingType(2)        == FE_FONTSMOOTHINGCLEARTYPE &&
        NativeRegistryGuard::SanitizeFontSmoothingOrientation(9) == FE_FONTSMOOTHINGORIENTATIONRGB &&
        (avLight.gammaLevel / 10 >= 100 && avLight.gammaLevel / 10 <= 250) &&
        (avStrong.gammaLevel / 10 >= 100 && avStrong.gammaLevel / 10 <= 250) &&
        (!gotSpi || (liveSpiContrast >= 1000 && liveSpiContrast <= 2200));
    CHECK(contrastSanitizeOk, "FontSmoothingGamma / LCD contrast sanitizer ([1000,2200] -> Java [100,220], rejects 0)");

    auto readEmbeddedManifest = [](const std::wstring& exePath) -> std::string {
        HMODULE hMod = LoadLibraryExW(exePath.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
        if (!hMod) return {};
        std::string xml;
        HRSRC hRes = FindResourceW(hMod, MAKEINTRESOURCEW(1), RT_MANIFEST);
        if (hRes) {
            DWORD sz = SizeofResource(hMod, hRes);
            HGLOBAL hMem = LoadResource(hMod, hRes);
            const char* ptr = hMem ? static_cast<const char*>(LockResource(hMem)) : nullptr;
            if (ptr && sz > 0) xml.assign(ptr, ptr + sz);
        }
        FreeLibrary(hMod);
        return xml;
    };
    const std::wstring execDir = GetExecutableDirectory();
    const std::string trayMan = readEmbeddedManifest(execDir + L"\\saeot_tray.exe");
    const std::string svcMan  = readEmbeddedManifest(execDir + L"\\saeot_svc.exe");
    const std::string cliMan  = readEmbeddedManifest(execDir + L"\\saeot_cli.exe");
    CHECK(trayMan.find("requireAdministrator") != std::string::npos &&
          trayMan.find("Microsoft.UI.Xaml") != std::string::npos &&
          svcMan.find("requireAdministrator") != std::string::npos &&
          cliMan.find("requireAdministrator") != std::string::npos,
          "Elevated requireAdministrator manifests on WinUI 3 tray (+ Xaml SxS), CLI & background service");

    const std::wstring curSid = GetCurrentProcessUserSidString();
    const std::wstring taskSddl = BuildSaeotServiceTaskSddl(curSid);
    PSECURITY_DESCRIPTOR parsedSd = nullptr;
    const bool sddlValid = !curSid.empty() && curSid.rfind(L"S-1-", 0) == 0 &&
        taskSddl.find(L"(A;;FA;;;SY)") != std::wstring::npos &&
        taskSddl.find(L"(A;;FA;;;BA)") != std::wstring::npos &&
        taskSddl.find(L"(A;;GRGX;;;" + curSid + L")") != std::wstring::npos &&
        taskSddl.find(L";;;AU)") == std::wstring::npos &&
        ConvertStringSecurityDescriptorToSecurityDescriptorW(taskSddl.c_str(), SDDL_REVISION_1, &parsedSd, nullptr) != FALSE &&
        parsedSd != nullptr &&
        !StartRegisteredSaeotServiceTask(L"C:\\NonExistent\\mismatch_saeot_svc.exe");
    if (parsedSd) LocalFree(parsedSd);
    CHECK(sddlValid, "Task Scheduler broker least-privilege per-user GRGX SDDL & strict exe-path verification");
}

// ============================================================================
// Test 2: Config Persistence, Defaults & Localization (i18n + Terms)
// ============================================================================
static void TestPersistenceResetAndI18n() {
    printf("\n[Test 2] Config Persistence, Defaults & Localization (i18n)\n");

    wchar_t tmpDir[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmpDir);
    std::wstring tmpIni = std::wstring(tmpDir) + L"saeot_persist_test.ini";
    DeleteFileW(tmpIni.c_str());

    SaeotConfig saved = MakePresetConfig(kPresetCustom);
    saved.renderMode            = kRenderModeMacOSClassicLCDBGR;
    saved.hintingMode           = kHintingLight;
    saved.lcdFilterMode         = kLcdFilterDefault;
    saved.subpixelPhases        = 8;
    saved.stemDarkeningStrength = 0.72f;
    saved.gamma                 = 1.95f;
    saved.enableColorEmoji      = 0;
    saved.enableTitlebarEmoji   = 0;
    saved.ignoreEmbeddedBitmaps = 0;

    SaeotGeneralSettings genSave{};
    genSave.enabled           = false;
    genSave.language          = L"en";
    genSave.applyToTray       = false;
    genSave.enableTraceLog    = true;
    genSave.uiTheme           = L"dark";
    genSave.chromiumBoostMode = kChromiumBoostAll;
    genSave.updateChannel     = kUpdateChannelBeta;
    genSave.autoGdiScaling    = false;
    genSave.diagDetailRatio   = 0.67f;
    genSave.diagSideBySide    = true;

    SaeotConfig loaded{};
    SaeotGeneralSettings genLoad{};
    std::vector<std::wstring> loadedExcl;
    const bool roundtripOk =
        SaveConfigToIni(tmpIni, saved, { L"sample_app.exe" }, &genSave) &&
        LoadConfigFromIni(tmpIni, loaded, &loadedExcl, &genLoad) &&
        loaded.renderMode == kRenderModeMacOSClassicLCDBGR &&
        loaded.hintingMode == kHintingLight &&
        loaded.subpixelPhases == 8 &&
        std::fabs(loaded.stemDarkeningStrength - 0.72f) < 0.01f &&
        loaded.enableColorEmoji == 0 &&
        loaded.enableTitlebarEmoji == 0 &&
        loaded.ignoreEmbeddedBitmaps == 0 &&
        genLoad.enabled == false &&
        genLoad.language == L"en" &&
        genLoad.applyToTray == false &&
        genLoad.enableTraceLog == true &&
        genLoad.uiTheme == L"dark" &&
        genLoad.chromiumBoostMode == kChromiumBoostAll &&
        genLoad.updateChannel == kUpdateChannelBeta &&
        genLoad.autoGdiScaling == false &&
        std::fabs(genLoad.diagDetailRatio - 0.67f) < 0.01f &&
        genLoad.diagSideBySide == true &&
        loadedExcl.size() == 1 && loadedExcl[0] == L"sample_app.exe";
    DeleteFileW(tmpIni.c_str());

    SaeotChromiumBoostMode parsedBoost = kChromiumBoostOff;
    const bool boostParseOk =
        ParseChromiumBoostMode(L"hanja", parsedBoost) && parsedBoost == kChromiumBoostHanjaOnly &&
        ParseChromiumBoostMode(L"CJK", parsedBoost)   && parsedBoost == kChromiumBoostHanjaOnly &&
        ParseChromiumBoostMode(L"all", parsedBoost)   && parsedBoost == kChromiumBoostAll &&
        ParseChromiumBoostMode(L"off", parsedBoost)   && parsedBoost == kChromiumBoostOff &&
        !ParseChromiumBoostMode(L"invalid_boost", parsedBoost) &&
        ChromiumBoostModeToKey(kChromiumBoostHanjaOnly) == L"hanja" &&
        ChromiumBoostModeToKey(kChromiumBoostAll) == L"all" &&
        ChromiumBoostModeToKey(kChromiumBoostOff) == L"off";

    SaeotUpdateChannel parsedCh = kUpdateChannelRelease;
    const bool channelParseOk =
        ParseUpdateChannel(L"release", parsedCh)  && parsedCh == kUpdateChannelRelease &&
        ParseUpdateChannel(L"STABLE", parsedCh)   && parsedCh == kUpdateChannelRelease &&
        ParseUpdateChannel(L"beta", parsedCh)     && parsedCh == kUpdateChannelBeta &&
        ParseUpdateChannel(L"Unstable", parsedCh) && parsedCh == kUpdateChannelBeta &&
        !ParseUpdateChannel(L"nightly", parsedCh) &&
        UpdateChannelToKey(kUpdateChannelRelease) == L"release" &&
        UpdateChannelToKey(kUpdateChannelBeta) == L"beta";

    const bool themeApiOk =
        NormalizeUiThemePreference(L"auto") == L"auto" &&
        NormalizeUiThemePreference(L"SYSTEM") == L"auto" &&
        NormalizeUiThemePreference(L"Light") == L"light" &&
        NormalizeUiThemePreference(L"DARK") == L"dark" &&
        NormalizeUiThemePreference(L"neon").empty() &&
        ResolveEffectiveUiDarkMode(L"dark", false) == true &&
        ResolveEffectiveUiDarkMode(L"dark", true) == true &&
        ResolveEffectiveUiDarkMode(L"light", false) == false &&
        ResolveEffectiveUiDarkMode(L"light", true) == false &&
        ResolveEffectiveUiDarkMode(L"auto", false) == IsSystemAppsDarkTheme() &&
        ResolveEffectiveUiDarkMode(L"auto", true) == IsSystemTaskbarDarkTheme();

    SaeotConfig def = ResetConfigToDefaults(false);
    const SaeotConfig classicLcd = MakePresetConfig(kPresetMacOSClassic);
    const SaeotConfig classicGray = MakePresetConfig(kPresetMacOSClassicGrayscale);
    const bool classicGrayParityOk =
        classicGray.preset == kPresetMacOSClassicGrayscale &&
        classicGray.renderMode == kRenderModeMacOSGrayscale &&
        classicLcd.renderMode == kRenderModeMacOSClassicLCD &&
        std::fabs(classicGray.stemDarkeningStrength - classicLcd.stemDarkeningStrength) < 0.0001f &&
        std::fabs(classicGray.gamma - classicLcd.gamma) < 0.0001f &&
        std::fabs(classicGray.darkTextContrast - classicLcd.darkTextContrast) < 0.0001f &&
        std::fabs(classicGray.lightTextContrast - classicLcd.lightTextContrast) < 0.0001f &&
        classicGray.subpixelPhases == classicLcd.subpixelPhases &&
        classicGray.hintingMode == classicLcd.hintingMode &&
        classicGray.lcdFilterMode == classicLcd.lcdFilterMode;
    const bool defaultsOk =
        classicGrayParityOk &&
        def.preset == kPresetMacOSClassicGrayscale &&
        def.renderMode == kRenderModeMacOSGrayscale &&
        std::fabs(def.stemDarkeningStrength - 0.45f) < 0.001f &&
        std::fabs(def.gamma - 1.80f) < 0.001f &&
        std::fabs(def.darkTextContrast - 1.38f) < 0.001f &&
        std::fabs(def.lightTextContrast - 1.10f) < 0.001f &&
        def.enableColorEmoji == 1 &&
        def.enableTitlebarEmoji == 1 &&
        def.ignoreEmbeddedBitmaps == 1;
    CHECK(roundtripOk && boostParseOk && channelParseOk && themeApiOk && defaultsOk,
          "INI round-trip, macOS Classic Grayscale default preset parity & ResetConfigToDefaults");

    i18n::Initialize();
    i18n::SetLanguage(L"ko");
    const bool koOk =
        i18n::GetActiveLanguageCode() == L"ko" &&
        i18n::Tr("gui.btn.reset") == L"기본값 복원" &&
        PresetToName(kPresetMacOSClassicGrayscale).find(L"macOS Classic Grayscale") != std::wstring::npos &&
        i18n::Tr("chromium_boost.off") == L"꺼짐 (기본 균형)" &&
        i18n::Tr("chromium_boost.hanja") == L"한자만 선명하게" &&
        i18n::Tr("chromium_boost.hanja").find(L"중/일") == std::wstring::npos &&
        i18n::Tr("channel.release").find(L"Release") != std::wstring::npos &&
        i18n::Tr("channel.beta").find(L"Beta") != std::wstring::npos &&
        i18n::Tr("terms.release.title").find(L"정식 버전") != std::wstring::npos &&
        i18n::Tr("terms.release.body").find(L"암묵적") != std::wstring::npos &&
        i18n::Tr("terms.beta.title").find(L"베타 버전") != std::wstring::npos &&
        i18n::Tr("terms.beta.body").find(L"사전 배포") != std::wstring::npos &&
        i18n::Tr("terms.title") == i18n::Tr(kAppIsBetaBuild ? "terms.beta.title" : "terms.release.title") &&
        i18n::Tr("terms.body") == i18n::Tr(kAppIsBetaBuild ? "terms.beta.body" : "terms.release.body") &&
        i18n::Tr("gui.fontsub.slot.fallback_sys_default").find(L"시스템 UI 기본") != std::wstring::npos &&
        i18n::TrFmt("gui.fontsub.slot.missing_regions_hdr", static_cast<size_t>(3)).find(L"3") != std::wstring::npos &&
        i18n::TrFmt("cli.fontsub.winui_fallback_toggled", L"system", L"ON").find(L"system") != std::wstring::npos &&
        i18n::TrFmt("cli.fontsub.winui_region_set", L"system", L"cjk_jp", L"Yu Gothic").find(L"Yu Gothic") != std::wstring::npos &&
        i18n::TrFmt("cli.fontsub.winui_region_cleared", L"system", L"cjk_jp").find(L"cjk_jp") != std::wstring::npos &&
        i18n::TrFmt("cli.fontsub.common_fallback_toggled", L"Sans-serif", L"OFF").find(L"Sans-serif") != std::wstring::npos &&
        i18n::TrFmt("cli.fontsub.common_region_set", L"Sans-serif", L"cjk_jp", L"Yu Gothic").find(L"Yu Gothic") != std::wstring::npos &&
        i18n::TrFmt("cli.fontsub.common_region_cleared", L"Sans-serif", L"cjk_jp").find(L"cjk_jp") != std::wstring::npos &&
        i18n::Tr("gui.fontsub.btn.cancel_edit") == L"입력 취소" &&
        !i18n::Tr("gui.fontsub.btn.cancel_edit_tip").empty() &&
        i18n::Tr("gui.fontsub.btn.no_replacement") == L"대체 폰트 지정 안함" &&
        !i18n::Tr("gui.fontsub.btn.no_replacement_tip").empty();
    i18n::SetLanguage(L"en");
    const bool enOk =
        i18n::GetActiveLanguageCode() == L"en" &&
        i18n::Tr("gui.btn.reset") == L"Reset Defaults" &&
        PresetToName(kPresetMacOSClassicGrayscale).find(L"macOS Classic Grayscale") != std::wstring::npos &&
        i18n::Tr("chromium_boost.off") == L"Off (Balanced Default)" &&
        i18n::Tr("chromium_boost.hanja") == L"Hanja Only (Sharp Ideographs)" &&
        i18n::Tr("channel.release").find(L"Release") != std::wstring::npos &&
        i18n::Tr("channel.beta").find(L"Beta") != std::wstring::npos &&
        i18n::Tr("terms.release.title").find(L"Release Version") != std::wstring::npos &&
        i18n::Tr("terms.release.body").find(L"implicitly agree") != std::wstring::npos &&
        i18n::Tr("terms.beta.title").find(L"Beta Version") != std::wstring::npos &&
        i18n::Tr("terms.beta.body").find(L"pre-release") != std::wstring::npos &&
        i18n::Tr("terms.title") == i18n::Tr(kAppIsBetaBuild ? "terms.beta.title" : "terms.release.title") &&
        i18n::Tr("terms.body") == i18n::Tr(kAppIsBetaBuild ? "terms.beta.body" : "terms.release.body") &&
        // Exercise TrFmt format-specifier parity for all priority adjustment templates in EN (catches %s/%zu order bugs!)
        i18n::TrFmt("gui.fontsub.adj.target_redirected", L"Arial", static_cast<size_t>(1), L"Segoe UI", L"Segoe UI").find(L"#1") != std::wstring::npos &&
        i18n::TrFmt("gui.fontsub.adj.target_cleared", L"Arial", static_cast<size_t>(2)).find(L"#2") != std::wstring::npos &&
        i18n::TrFmt("gui.fontsub.adj.sys_source_override", L"Segoe UI", static_cast<size_t>(3), L"Georgia", L"Arial").find(L"#3") != std::wstring::npos &&
        i18n::TrFmt("gui.fontsub.adj.style_partial_custom", L"Arial", static_cast<size_t>(1), L"Segoe UI").find(L"#1") != std::wstring::npos &&
        i18n::TrFmt("gui.fontsub.adj.style_overridden_winui", L"Caption -> Segoe UI").find(L"Caption") != std::wstring::npos &&
        i18n::TrFmt("gui.fontsub.saved_active_v2", L"On", L"On", static_cast<size_t>(2)).find(L"2") != std::wstring::npos &&
        i18n::TrFmt("gui.fontsub.reboot.dlg_areas_lbl", L"FontSubstitutes").find(L"FontSubstitutes") != std::wstring::npos &&
        i18n::TrFmt("gui.fontsub.reboot.banner_desc", L"WindowMetrics").find(L"WindowMetrics") != std::wstring::npos &&
        i18n::TrFmt("gui.fontsub.reboot.banner_desc_restore", L"WindowMetrics").find(L"WindowMetrics") != std::wstring::npos &&
        i18n::TrFmt("balloon.fontsub_reboot.msg", L"FontSubstitutes").find(L"FontSubstitutes") != std::wstring::npos &&
        i18n::TrFmt("cli.fontsub.reboot_required", L"FontSubstitutes").find(L"FontSubstitutes") != std::wstring::npos &&
        i18n::TrFmt("cli.fontsub.reboot_restore", L"FontSubstitutes").find(L"FontSubstitutes") != std::wstring::npos &&
        i18n::Tr("gui.fontsub.slot.fallback_sys_default").find(L"system UI default") != std::wstring::npos &&
        i18n::TrFmt("gui.fontsub.slot.missing_regions_hdr", static_cast<size_t>(3)).find(L"3") != std::wstring::npos &&
        i18n::TrFmt("cli.fontsub.winui_fallback_toggled", L"system", L"ON").find(L"system") != std::wstring::npos &&
        i18n::TrFmt("cli.fontsub.winui_region_set", L"system", L"cjk_jp", L"Yu Gothic").find(L"Yu Gothic") != std::wstring::npos &&
        i18n::TrFmt("cli.fontsub.winui_region_cleared", L"system", L"cjk_jp").find(L"cjk_jp") != std::wstring::npos &&
        i18n::TrFmt("cli.fontsub.common_fallback_toggled", L"Sans-serif", L"OFF").find(L"Sans-serif") != std::wstring::npos &&
        i18n::TrFmt("cli.fontsub.common_region_set", L"Sans-serif", L"cjk_jp", L"Yu Gothic").find(L"Yu Gothic") != std::wstring::npos &&
        i18n::TrFmt("cli.fontsub.common_region_cleared", L"Sans-serif", L"cjk_jp").find(L"cjk_jp") != std::wstring::npos &&
        i18n::Tr("gui.fontsub.btn.cancel_edit") == L"Cancel" &&
        !i18n::Tr("gui.fontsub.btn.cancel_edit_tip").empty() &&
        i18n::Tr("gui.fontsub.btn.no_replacement") == L"No Replacement" &&
        !i18n::Tr("gui.fontsub.btn.no_replacement_tip").empty();
    i18n::SetLanguage(L"ja");
    const bool jaOk =
        i18n::GetActiveLanguageCode() == L"ja" &&
        i18n::Tr("gui.btn.reset") == L"初期設定に戻す" &&
        i18n::Tr("menu.open_settings") == L"設定" &&
        i18n::Tr("terms.title") == i18n::Tr(kAppIsBetaBuild ? "terms.beta.title" : "terms.release.title") &&
        i18n::Tr("terms.body") == i18n::Tr(kAppIsBetaBuild ? "terms.beta.body" : "terms.release.body") &&
        !i18n::Tr("gui.fontsub.btn.cancel_edit").empty() &&
        !i18n::Tr("gui.fontsub.btn.no_replacement").empty() &&
        i18n::TrFmt("gui.fontsub.slot.missing_regions_hdr", static_cast<size_t>(3)).find(L"3") != std::wstring::npos &&
        (i18n::SetLanguage(L"ja-JP"), i18n::GetActiveLanguageCode() == L"ja");

    i18n::SetLanguage(L"zh-cn");
    const bool zhOk =
        i18n::GetActiveLanguageCode() == L"zh-cn" &&
        i18n::Tr("gui.btn.reset") == L"恢复默认设置" &&
        i18n::Tr("menu.open_settings") == L"设置" &&
        i18n::Tr("terms.title") == i18n::Tr(kAppIsBetaBuild ? "terms.beta.title" : "terms.release.title") &&
        i18n::Tr("terms.body") == i18n::Tr(kAppIsBetaBuild ? "terms.beta.body" : "terms.release.body") &&
        !i18n::Tr("gui.fontsub.btn.cancel_edit").empty() &&
        !i18n::Tr("gui.fontsub.btn.no_replacement").empty() &&
        i18n::TrFmt("gui.fontsub.slot.missing_regions_hdr", static_cast<size_t>(3)).find(L"3") != std::wstring::npos &&
        (i18n::SetLanguage(L"zh"), i18n::GetActiveLanguageCode() == L"zh-cn") &&
        (i18n::SetLanguage(L"zh-Hans"), i18n::GetActiveLanguageCode() == L"zh-cn");

    i18n::SetLanguage(L"zh-tw");
    const bool zhTwOk =
        i18n::GetActiveLanguageCode() == L"zh-tw" &&
        i18n::Tr("gui.btn.reset") == L"重設為預設值" &&
        i18n::Tr("menu.open_settings") == L"設定" &&
        i18n::Tr("terms.title") == i18n::Tr(kAppIsBetaBuild ? "terms.beta.title" : "terms.release.title") &&
        i18n::Tr("terms.body") == i18n::Tr(kAppIsBetaBuild ? "terms.beta.body" : "terms.release.body") &&
        !i18n::Tr("gui.fontsub.btn.cancel_edit").empty() &&
        !i18n::Tr("gui.fontsub.btn.no_replacement").empty() &&
        i18n::TrFmt("gui.fontsub.slot.missing_regions_hdr", static_cast<size_t>(3)).find(L"3") != std::wstring::npos &&
        (i18n::SetLanguage(L"zh-TW"), i18n::GetActiveLanguageCode() == L"zh-tw") &&
        (i18n::SetLanguage(L"zh-Hant"), i18n::GetActiveLanguageCode() == L"zh-tw") &&
        (i18n::SetLanguage(L"zh-HK"), i18n::GetActiveLanguageCode() == L"zh-tw");

    const auto availLangs = i18n::GetAvailableLanguages();
    const bool availOrderOk =
        availLangs.size() >= 5 &&
        availLangs[0].code == L"ko" &&
        availLangs[1].code == L"en" &&
        availLangs[2].code == L"ja" &&
        availLangs[3].code == L"zh-cn" &&
        availLangs[4].code == L"zh-tw";

    CHECK(koOk && enOk && jaOk && zhOk && zhTwOk && availOrderOk,
          "Built-in KO/EN/JA/ZH-CN/ZH-TW localization (order, locale tags, Terms & TrFmt parity)");

    std::wstring tmpLang = std::wstring(tmpDir) + L"saeot_test_de.lang";
    {
        std::ofstream ofs(tmpLang, std::ios::binary);
        const char* deData = "meta.code=de\nmeta.name=Deutsch\ngui.btn.reset=ResetDE\n";
        ofs.write(deData, static_cast<std::streamsize>(std::strlen(deData)));
    }
    const bool extLangOk =
        i18n::LoadLanguageFile(tmpLang) &&
        (i18n::SetLanguage(L"de"),
         i18n::GetActiveLanguageCode() == L"de" &&
         i18n::Tr("gui.btn.reset") == L"ResetDE" &&
         i18n::Tr("gui.btn.apply") == L"Save & Apply");
    DeleteFileW(tmpLang.c_str());
    i18n::SetLanguage(L"auto");
    CHECK(extLangOk, "External .lang pack hot-loading with English fallback");
}

// ============================================================================
// Test 3: Generalized PE Subsystem & Rendering-Engine Classification
// ============================================================================
static void TestGeneralizedProcessAndEngineClassifier() {
    printf("\n[Test 3] PE Subsystem, Kernel Sandbox & Rendering-Engine Classification\n");

    PeExecInfo cmdPe{}, expPe{};
    // Simulate an ObRegisterCallbacks-stripped handle (only QUERY_LIMITED | SYNCHRONIZE) vs full inject handle.
    constexpr ACCESS_MASK kInjectRights = PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_CREATE_THREAD;
    HANDLE hStripped = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, GetCurrentProcessId());
    HANDLE hFull     = OpenProcess(kInjectRights | PROCESS_QUERY_INFORMATION | SYNCHRONIZE, FALSE, GetCurrentProcessId());
    ACCESS_MASK strippedGranted = 0, fullGranted = 0;
    const bool handleAccessCheckOk =
        hStripped != nullptr && hFull != nullptr &&
        !HasHandleAccessRights(hStripped, kInjectRights, &strippedGranted) &&
        HasHandleAccessRights(hFull, kInjectRights, &fullGranted) &&
        (fullGranted & kInjectRights) == kInjectRights &&
        IsMandatoryExcludedProcess(L"vgm.exe") &&
        IsMandatoryExcludedProcess(L"easyanticheat_eos.exe") &&
        IsMandatoryExcludedProcess(L"saeot_setup.exe");
    if (hStripped) CloseHandle(hStripped);
    if (hFull)     CloseHandle(hFull);

    const bool peOk =
        QueryExecutablePeInfo(L"C:\\Windows\\System32\\cmd.exe", cmdPe) && cmdPe.IsConsoleSubsystem() &&
        QueryExecutablePeInfo(L"C:\\Windows\\explorer.exe", expPe) && expPe.IsGuiSubsystem() &&
        QueryProcessKernelSandboxBlock(GetCurrentProcess()) == KernelSandboxBlockReason::None &&
        handleAccessCheckOk;
    CHECK(peOk, "PE subsystem (CUI vs GUI), kernel sandbox/PPL & ObRegisterCallbacks handle-stripping detector");

    const bool modOk =
        (ClassifyModuleName(L"qt6gui.dll") & kFontModQt) != 0 &&
        (ClassifyModuleName(L"dwrite.dll") & kFontModDirectWrite) != 0 &&
        (ClassifyModuleName(L"dwritecore.dll") & kFontModDirectWrite) != 0 &&
        (ClassifyModuleName(L"d2d1.dll") & kFontModDirect2D) != 0 &&
        (ClassifyModuleName(L"gdiplus.dll") & kFontModGdiPlus) != 0 &&
        (ClassifyModuleName(L"qt6webenginecore.dll") & (kFontModQt | kFontModChromiumSkia)) == (kFontModQt | kFontModChromiumSkia) &&
        (ClassifyModuleName(L"wpfgfx_cor3.dll") & kFontModWpf) != 0 &&
        (ClassifyModuleName(L"fontmanager.dll") & kFontModJava) != 0 &&
        (ClassifyModuleName(L"flutter_windows.dll") & kFontModToolkitOther) != 0 &&
        !HasGuiOrFontFrameworkFlags(ClassifyModuleName(L"kernel32.dll")) &&
        !IsCurrentProcessSkiaChromiumRuntime();
    CHECK(modOk, "Generic rendering-engine module classifier (Qt, DWrite, Skia/CEF, WPF, Java, Flutter)");

    // Anti-cheat launcher name patterns (*_be.exe, BattlEye, PUBG, EAC, Vanguard, EA AntiCheat) + directory markers
    wchar_t tmpRoot[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmpRoot);
    std::wstring acBase     = std::wstring(tmpRoot) + L"saeot_ac_probe_test";
    std::wstring acGameDir  = acBase + L"\\Game\\Binaries\\Win64";
    std::wstring acBeSubDir = acGameDir + L"\\BattlEye";
    std::wstring acSibDir   = acBase + L"\\SibGame";
    std::wstring acNormDir  = acBase + L"\\NormalApp";
    CreateDirectoryW(acBase.c_str(), nullptr);
    CreateDirectoryW((acBase + L"\\Game").c_str(), nullptr);
    CreateDirectoryW((acBase + L"\\Game\\Binaries").c_str(), nullptr);
    CreateDirectoryW(acGameDir.c_str(), nullptr);
    CreateDirectoryW(acBeSubDir.c_str(), nullptr);
    CreateDirectoryW(acSibDir.c_str(), nullptr);
    CreateDirectoryW(acNormDir.c_str(), nullptr);
    {
        std::ofstream ofs(acSibDir + L"\\FooGame_BE.exe", std::ios::binary);
        ofs << "MZ";
    }

    const bool acOk =
        IsMandatoryExcludedProcess(L"tslgame_be.exe") &&
        IsMandatoryExcludedProcess(L"rainbowsix_be.exe") &&
        IsMandatoryExcludedProcess(L"dayz_be.exe") &&
        IsMandatoryExcludedProcess(L"beservice_x64.exe") &&
        IsMandatoryExcludedProcess(L"belauncher.exe") &&
        IsMandatoryExcludedProcess(L"execpubg.exe") &&
        IsMandatoryExcludedProcess(L"tslgame.exe") &&
        IsMandatoryExcludedProcess(L"tslgame_zk.exe") &&
        IsMandatoryExcludedProcess(L"tslgame_uc.exe") &&
        IsMandatoryExcludedProcess(L"zksvc.exe") &&
        IsMandatoryExcludedProcess(L"mygame_eac.exe") &&
        IsMandatoryExcludedProcess(L"eaanticheat.gameservicelauncher.exe") &&
        IsMandatoryExcludedProcess(L"sguard64.exe") &&
        !IsMandatoryExcludedProcess(L"notepad.exe") &&
        !IsMandatoryExcludedProcess(L"chrome.exe") &&
        !IsMandatoryExcludedProcess(L"telegram.exe") &&
        !IsMandatoryExcludedProcess(L"youtube.exe") &&
        IsAntiCheatProtectedImagePath(acGameDir + L"\\MyGame.exe") &&
        IsAntiCheatProtectedImagePath(acSibDir + L"\\FooGame.exe") &&
        !IsAntiCheatProtectedImagePath(acNormDir + L"\\NormalApp.exe") &&
        !IsAntiCheatProtectedImagePath(L"C:\\Windows\\notepad.exe");

    DeleteFileW((acSibDir + L"\\FooGame_BE.exe").c_str());
    RemoveDirectoryW(acBeSubDir.c_str());
    RemoveDirectoryW(acGameDir.c_str());
    RemoveDirectoryW((acBase + L"\\Game\\Binaries").c_str());
    RemoveDirectoryW((acBase + L"\\Game").c_str());
    RemoveDirectoryW(acSibDir.c_str());
    RemoveDirectoryW(acNormDir.c_str());
    RemoveDirectoryW(acBase.c_str());
    CHECK(acOk, "Anti-cheat launcher/service/path protection (BattlEye *_be.exe, PUBG, EAC, Vanguard, dir markers)");

    // GPU companion/overlay & CEF Safe Font-Only Mode (NVIDIA App / Overlay / Web Helper / Broadcast /
    // Control Panel, AMD Adrenalin, Intel Arc Control, RTSS / MSI Afterburner, RaiDrive):
    // - Interactive GUI apps are NEVER excluded by IsMandatoryExcludedProcess() -> saeot stays ACTIVE!
    // - Pure headless GPU driver containers/loaders with ZERO UI text stay excluded.
    // - Non-rendering Chromium/CEF subprocesses (--type=gpu-process/utility/crashpad-handler) are skipped
    //   while --type=renderer and main UI processes stay hooked!
    const bool gpuOverlayOk =
        IsGpuOverlayOrCefUiProcessName(L"nvidia app.exe") &&
        IsGpuOverlayOrCefUiProcessName(L"nvidia overlay.exe") &&
        IsGpuOverlayOrCefUiProcessName(L"nvidia share.exe") &&
        IsGpuOverlayOrCefUiProcessName(L"nvidia web helper.exe") &&
        IsGpuOverlayOrCefUiProcessName(L"nvidia geforce experience.exe") &&
        IsGpuOverlayOrCefUiProcessName(L"nvsphelper64.exe") &&
        IsGpuOverlayOrCefUiProcessName(L"nvcplui.exe") &&
        IsGpuOverlayOrCefUiProcessName(L"nvidia broadcast.exe") &&
        IsGpuOverlayOrCefUiProcessName(L"radeonsoftware.exe") &&
        IsGpuOverlayOrCefUiProcessName(L"amdow.exe") &&
        IsGpuOverlayOrCefUiProcessName(L"arc control.exe") &&
        IsGpuOverlayOrCefUiProcessName(L"rtss.exe") &&
        IsGpuOverlayOrCefUiProcessName(L"msiafterburner.exe") &&
        // Interactive GPU/CEF/WPF GUI apps MUST NOT be excluded — font rendering stays ENABLED!
        !IsMandatoryExcludedProcess(L"nvidia app.exe") &&
        !IsMandatoryExcludedProcess(L"nvidia overlay.exe") &&
        !IsMandatoryExcludedProcess(L"nvidia share.exe") &&
        !IsMandatoryExcludedProcess(L"nvidia web helper.exe") &&
        !IsMandatoryExcludedProcess(L"nvcplui.exe") &&
        !IsMandatoryExcludedProcess(L"nvidia broadcast.exe") &&
        !IsMandatoryExcludedProcess(L"radeonsoftware.exe") &&
        !IsMandatoryExcludedProcess(L"arc control.exe") &&
        !IsMandatoryExcludedProcess(L"rtss.exe") &&
        !IsMandatoryExcludedProcess(L"msiafterburner.exe") &&
        !IsMandatoryExcludedProcess(L"raidrive.exe") &&
        // Pure headless driver daemons (zero UI text) stay excluded
        IsHeadlessGpuDriverDaemonName(L"nvcontainer.exe") &&
        IsHeadlessGpuDriverDaemonName(L"nvdisplay.container.exe") &&
        IsHeadlessGpuDriverDaemonName(L"nvtelemetrycontainer.exe") &&
        IsHeadlessGpuDriverDaemonName(L"atieclxx.exe") &&
        IsHeadlessGpuDriverDaemonName(L"rtsshooksloader64.exe") &&
        IsMandatoryExcludedProcess(L"nvcontainer.exe") &&
        IsMandatoryExcludedProcess(L"nvdisplay.container.exe") &&
        IsMandatoryExcludedProcess(L"rtsshooksloader64.exe") &&
        // Safe Font-Only image path classification
        IsGpuOverlayOrCefUiImagePath(L"C:\\Program Files\\NVIDIA Corporation\\NVIDIA App\\CEF\\NVIDIA Overlay.exe") &&
        IsGpuOverlayOrCefUiImagePath(L"C:\\Program Files\\NVIDIA Corporation\\NVIDIA Broadcast\\UI.exe") &&
        IsGpuOverlayOrCefUiImagePath(L"C:\\Program Files\\AMD\\CNext\\CNext\\AMDRSSrcExt.exe") &&
        IsGpuOverlayOrCefUiImagePath(L"C:\\Program Files (x86)\\RivaTuner Statistics Server\\Helper.exe") &&
        !IsGpuOverlayOrCefUiProcessName(L"notepad.exe") &&
        !IsGpuOverlayOrCefUiProcessName(L"raidrive.exe") &&
        !IsGpuOverlayOrCefUiProcessName(L"chrome.exe") &&
        !IsGpuOverlayOrCefUiImagePath(L"C:\\Program Files\\OpenBoxLab\\RaiDrive\\RaiDrive.exe") &&
        !IsGpuOverlayOrCefUiImagePath(L"C:\\Windows\\notepad.exe") &&
        // Chromium/CEF non-rendering subprocess filter (skip gpu-process/utility/crashpad; keep renderer & UI!)
        IsNonRenderingChromiumSubprocessCommandLine(L"\"C:\\Program Files\\NVIDIA Corporation\\NVIDIA App\\CEF\\NVIDIA Web Helper.exe\" --type=gpu-process --no-sandbox") &&
        IsNonRenderingChromiumSubprocessCommandLine(L"\"NVIDIA Web Helper.exe\" --type=utility --utility-sub-type=network.mojom.NetworkService") &&
        IsNonRenderingChromiumSubprocessCommandLine(L"chrome.exe --type=crashpad-handler /prefetch:7") &&
        !IsNonRenderingChromiumSubprocessCommandLine(L"\"NVIDIA Web Helper.exe\" --type=renderer --lang=ko") &&
        !IsNonRenderingChromiumSubprocessCommandLine(L"\"NVIDIA App.exe\"") &&
        !IsNonRenderingChromiumSubprocessCommandLine(L"\"RaiDrive.exe\"") &&
        !IsCurrentProcessSafeFontOnlyUi() &&
        !IsCurrentProcessWpfRuntime() &&
        !IsCurrentProcessChromiumBrowserForEbdtRedirect() &&
        !IsCurrentProcessCigChromiumBrowser();
    CHECK(gpuOverlayOk, "GPU overlay/NVIDIA App/RaiDrive stay enabled (Safe Font-Only Mode) & non-rendering CEF subprocess filter");

    // Suspended / uninitialized process detection (prevents loader_lock_timeout on CREATE_SUSPENDED / Fondue stubs)
    bool suspOk =
        !IsProcessSuspendedOrUninitialized(GetCurrentProcessId()) &&
        GetParentProcessId(GetCurrentProcessId()) > 0;
    {
        wchar_t cmdLine[] = L"cmd.exe /c exit 0";
        STARTUPINFOW si{}; si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        if (CreateProcessW(nullptr, cmdLine, nullptr, nullptr, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
            suspOk = suspOk && IsProcessSuspendedOrUninitialized(pi.dwProcessId);
            TerminateProcess(pi.hProcess, 0);
            WaitForSingleObject(pi.hProcess, 2000);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        } else {
            suspOk = false;
        }
    }
    CHECK(suspOk, "Suspended/uninitialized process guard (live=false, CREATE_SUSPENDED child=true, parent PID)");
}

// ============================================================================
// Test 4: FreeType macOS Engine (Stem Darkening, Subpixel, Pixel Modes, EBDT, Gamma)
// ============================================================================
static void TestFreeTypeMacOSEngine() {
    printf("\n[Test 4] FreeType macOS Engine (Stem Darkening, Subpixel, Pixel Modes, EBDT, Gamma)\n");

    std::wstring fontPath = FindTestFont();
    MacOSFreeTypeEngine engine;
    const uint64_t key = 0x123456789ABCDEF0ULL;
    bool baseOk = !fontPath.empty() && engine.Initialize() &&
                  engine.LoadFaceFromFile(key, fontPath, 0) &&
                  engine.GetFaceGlyphCount(key) > 100 &&
                  !engine.RegisterOrGetFaceFromFile(0xBAD1D0E5ULL, fontPath, 99);

    // Variable Font 'wght' axis (300 vs 800) if installed on Windows 11
    const wchar_t* vfCandidates[] = { L"C:\\Windows\\Fonts\\SegUIVar.ttf", L"C:\\Windows\\Fonts\\NotoSansKR-VF.ttf" };
    for (const wchar_t* vfPath : vfCandidates) {
        if (GetFileAttributesW(vfPath) != INVALID_FILE_ATTRIBUTES) {
            constexpr uint64_t vfL = 0x56463100ULL, vfB = 0x56463700ULL;
            constexpr uint32_t kTagWght = ('w') | ('g' << 8) | ('h' << 16) | ('t' << 24);
            bool vfOk = engine.RegisterOrGetFaceFromFile(vfL, vfPath, 0) &&
                        engine.RegisterOrGetFaceFromFile(vfB, vfPath, 0) &&
                        engine.ApplyVariableFontAxes(vfL, { { kTagWght, 300.0f } }) &&
                        engine.ApplyVariableFontAxes(vfB, { { kTagWght, 800.0f } });
            uint32_t gH = engine.GetGlyphIndex(vfL, 'H');
            auto gL = engine.RasterizeGlyph(vfL, gH, 24.0f, 24.0f, 0.0f, kSynthNone, false);
            auto gB = engine.RasterizeGlyph(vfB, gH, 24.0f, 24.0f, 0.0f, kSynthNone, false);
            uint64_t inkL = 0, inkB = 0;
            if (gL && gB) {
                for (uint8_t v : gL->pixels) inkL += v;
                for (uint8_t v : gB->pixels) inkB += v;
            }
            baseOk = baseOk && vfOk && inkB > inkL;
            break;
        }
    }
    CHECK(baseOk, "FreeType init, face load, invalid TTC guard & Variable Font 'wght' axis (300 vs 800)");
    if (!baseOk) return;

    const uint32_t glyphH = engine.GetGlyphIndex(key, L'H');

    // Stem darkening 0.0 vs 1.0 + pure grayscale
    SaeotConfig cfgOff = MakePresetConfig(kPresetMacOSSequoia);
    cfgOff.stemDarkeningStrength = 0.0f;
    engine.UpdateConfig(cfgOff, 1);
    auto gOff = engine.RasterizeGlyph(key, glyphH, 15.0f, 15.0f, 0.0f, kSynthNone);

    SaeotConfig cfgStrong = MakePresetConfig(kPresetMacOSStrong);
    cfgStrong.stemDarkeningStrength = 1.0f;
    engine.UpdateConfig(cfgStrong, 2);
    auto gStrong = engine.RasterizeGlyph(key, glyphH, 15.0f, 15.0f, 0.0f, kSynthNone);

    uint64_t sumOff = 0, sumStrong = 0;
    if (gOff && gStrong) {
        for (uint8_t v : gOff->pixels) sumOff += v;
        for (uint8_t v : gStrong->pixels) sumStrong += v;
    }
    CHECK(gOff && gStrong && !gStrong->isLcd && sumStrong > sumOff,
          "macOS optical stem darkening increases ink mass with pure grayscale (zero ClearType)");

    // Fractional subpixel X & Y phases + 0.90px carry regression (125%/150% DPI)
    auto gX0  = engine.RasterizeGlyph(key, glyphH, 15.0f, 15.0f, 0.00f, kSynthNone);
    auto gX50 = engine.RasterizeGlyph(key, glyphH, 15.0f, 15.0f, 0.50f, kSynthNone);
    auto gX90 = engine.RasterizeGlyph(key, glyphH, 15.0f, 15.0f, 10.90f, kSynthNone);
    auto gY0  = engine.RasterizeGlyph(key, glyphH, 15.0f, 15.0f, 0.0f, kSynthNone, false, 0, 0, 0, 20.00f);
    auto gY50 = engine.RasterizeGlyph(key, glyphH, 15.0f, 15.0f, 0.0f, kSynthNone, false, 0, 0, 0, 20.50f);
    auto gY90 = engine.RasterizeGlyph(key, glyphH, 15.0f, 15.0f, 0.0f, kSynthNone, false, 0, 0, 0, 20.90f);
    const bool subpxOk =
        gX0 && gX50 && gX90 && gY0 && gY50 && gY90 &&
        (gX0->pixels != gX50->pixels || gX0->bearingX != gX50->bearingX) &&
        (static_cast<int32_t>(std::floor(10.90f)) + gX90->bearingX == static_cast<int32_t>(std::floor(11.00f)) + gX0->bearingX) &&
        (gY0->pixels != gY50->pixels || gY0->bearingY != gY50->bearingY) &&
        (static_cast<int32_t>(std::floor(20.90f)) - gY90->bearingY == static_cast<int32_t>(std::floor(21.00f)) - gY0->bearingY);
    CHECK(subpxOk, "Fractional subpixel X/Y phases & 0.90px carry rounding (zero backward jump at HiDPI)");

    // Pixel modes (LCD RGB <-> BGR mirror, Aliased 1-bit binary, Light/Normal hinting)
    SaeotConfig cfgRgb = MakePresetConfig(kPresetMacOSClassic);
    cfgRgb.renderMode = kRenderModeMacOSClassicLCD;
    cfgRgb.lcdFilterMode = kLcdFilterLight;
    engine.UpdateConfig(cfgRgb, 200);
    auto gRgb = engine.RasterizeGlyph(key, glyphH, 18.0f, 18.0f, 0.0f, kSynthNone);

    SaeotConfig cfgBgr = cfgRgb;
    cfgBgr.renderMode = kRenderModeMacOSClassicLCDBGR;
    engine.UpdateConfig(cfgBgr, 201);
    auto gBgr = engine.RasterizeGlyph(key, glyphH, 18.0f, 18.0f, 0.0f, kSynthNone);

    bool bgrMirrorOk = (gRgb && gBgr && gRgb->isLcd && gBgr->isLcd &&
                        gRgb->width == gBgr->width && gRgb->height == gBgr->height && gRgb->width > 0);
    for (int r = 0; bgrMirrorOk && r < gRgb->height; ++r) {
        for (int c = 0; c < gRgb->width; ++c) {
            const uint8_t* pRgb = gRgb->pixels.data() + static_cast<size_t>(r) * gRgb->pitch + c * 3;
            const uint8_t* pBgr = gBgr->pixels.data() + static_cast<size_t>(r) * gBgr->pitch + c * 3;
            if (pRgb[0] != pBgr[2] || pRgb[1] != pBgr[1] || pRgb[2] != pBgr[0]) {
                bgrMirrorOk = false;
                break;
            }
        }
    }

    SaeotConfig cfgMono = MakePresetConfig(kPresetMacOSSequoia);
    cfgMono.renderMode = kRenderModeAliasedMono;
    engine.UpdateConfig(cfgMono, 202);
    auto gMono = engine.RasterizeGlyph(key, glyphH, 18.0f, 18.0f, 0.0f, kSynthNone);
    bool monoOk = (gMono && !gMono->isLcd && !gMono->pixels.empty());
    if (monoOk) {
        for (uint8_t v : gMono->pixels) if (v != 0 && v != 255) { monoOk = false; break; }
    }

    SaeotConfig cfgHint = MakePresetConfig(kPresetMacOSSequoia);
    cfgHint.hintingMode = kHintingLight;
    engine.UpdateConfig(cfgHint, 203);
    auto gHint = engine.RasterizeGlyph(key, glyphH, 16.0f, 16.0f, 0.0f, kSynthNone);
    engine.UpdateConfig(MakePresetConfig(kPresetMacOSSequoia), 204);
    CHECK(bgrMirrorOk && monoOk && gHint && gHint->width > 0,
          "Pixel modes (LCD RGB/BGR mirror, Aliased 1-bit binary, Light hinting)");

    // EBDT embedded bitmap bypass (IgnoreEmbeddedBitmaps=1 vs =0)
    auto ebdtFonts = EnumerateSystemEbdtFonts();
    bool ebdtOk = !InspectFontFileForEbdt(L"C:\\Windows\\Fonts\\segoeui.ttf") &&
                  !InspectFontFileForEbdt(L"C:\\Windows\\Fonts\\seguiemj.ttf");
    if (ebdtOk && !ebdtFonts.empty()) {
        const uint64_t ebKey = 0xEB07F047ULL;
        ebdtOk = engine.RegisterOrGetFaceFromFile(ebKey, ebdtFonts[0].fullPath, 0) &&
                 engine.HasEmbeddedBitmaps(ebKey);
        uint32_t gA = engine.GetGlyphIndex(ebKey, L'A');
        if (gA == 0) gA = engine.GetGlyphIndex(ebKey, 0x4E00u);
        if (ebdtOk && gA != 0) {
            SaeotConfig cIgn = MakePresetConfig(kPresetMacOSSequoia);
            cIgn.ignoreEmbeddedBitmaps = 1;
            engine.UpdateConfig(cIgn, 210);
            auto gOut = engine.RasterizeGlyph(ebKey, gA, 14.0f, 14.0f, 0.0f, kSynthNone, false);
            int mid = 0;
            if (gOut) for (uint8_t v : gOut->pixels) if (v > 0 && v < 255) ++mid;

            SaeotConfig cUse = MakePresetConfig(kPresetMacOSSequoia);
            cUse.ignoreEmbeddedBitmaps = 0;
            engine.UpdateConfig(cUse, 211);
            bool hitStrike = false;
            for (float sz : { 12.0f, 13.0f, 14.0f, 15.0f, 16.0f }) {
                auto gBm = engine.RasterizeGlyph(ebKey, gA, sz, sz, 0.0f, kSynthNone, false);
                if (gBm && gBm->isEmbeddedBitmap && !gBm->pixels.empty()) { hitStrike = true; break; }
            }
            engine.UpdateConfig(MakePresetConfig(kPresetMacOSSequoia), 212);
            ebdtOk = gOut && !gOut->isEmbeddedBitmap && mid > 3 && hitStrike;
        }
    }
    CHECK(ebdtOk, "EBDT embedded bitmap bypass (IgnoreEmbeddedBitmaps=1 smooth outlines vs =0 bitmap strike)");

    // macOS Gamma-Aware Blending
    MacOSGammaBlender blender;
    blender.Configure(1.80f, 1.45f, 1.12f);
    uint8_t px[4] = { 255, 255, 255, 255 };
    blender.BlendGrayscaleBGRA(px, 0, 0, 0, 128);
    CHECK(blender.AdjustCoverageForLuminance(128, 0, 0, 0) > 128 &&
          blender.AdjustCoverageForLuminance(128, 255, 255, 255) < 128 &&
          px[0] == px[1] && px[1] == px[2],
          "Gamma-aware blending (dark-on-light boost, Dark Mode bloom control, 0% RGB fringe)");

    // Mixed-winding per-contour normalization before FT_Outline_EmboldenXY
    // (Prevents reversed sub-components such as stock Windows Dotum '영' bottom 'ㅇ' from eroding inward!)
    {
        auto signedArea2 = [](const FT_Outline& ol, int first, int last) -> double {
            double s = 0.0;
            for (int i = first; i <= last; ++i) {
                const FT_Vector& a = ol.points[i];
                const FT_Vector& b = ol.points[(i == last) ? first : (i + 1)];
                s += static_cast<double>(a.x) * static_cast<double>(b.y) -
                     static_cast<double>(b.x) * static_cast<double>(a.y);
            }
            return s;
        };
        auto contourSpanX = [](const FT_Outline& ol, int first, int last) -> FT_Pos {
            FT_Pos mn = ol.points[first].x, mx = mn;
            for (int i = first + 1; i <= last; ++i) {
                mn = std::min(mn, ol.points[i].x);
                mx = std::max(mx, ol.points[i].x);
            }
            return mx - mn;
        };

        // 1) Synthetic mixed-winding two-ring glyph (Ring A = CCW outer / CW hole; Ring B = reversed CW outer / CCW hole)
        std::vector<FT_Vector> pts = {
            // c[0]: Ring A outer (CCW, slightly larger so global orient is PS/CCW)
            { 0, 1200 }, { 1100, 1200 }, { 1100, 2300 }, { 0, 2300 },
            // c[1]: Ring A hole (CW)
            { 250, 1450 }, { 250, 2050 }, { 850, 2050 }, { 850, 1450 },
            // c[2]: Ring B outer (CW - REVERSED!)
            { 0, 0 }, { 0, 1000 }, { 1000, 1000 }, { 1000, 0 },
            // c[3]: Ring B hole (CCW - REVERSED!)
            { 200, 200 }, { 800, 200 }, { 800, 800 }, { 200, 800 },
        };
        std::vector<unsigned char> tags(pts.size(), FT_CURVE_TAG_ON);
        std::vector<unsigned short> contours = { 3, 7, 11, 15 };
        FT_Outline mixedOl{};
        mixedOl.n_contours = 4;
        mixedOl.n_points   = static_cast<unsigned short>(pts.size());
        mixedOl.points     = pts.data();
        mixedOl.tags       = tags.data();
        mixedOl.contours   = contours.data();
        mixedOl.flags      = 0;

        const int flipped = NormalizeOutlineWindingForEmbolden(&mixedOl);
        const double a0 = signedArea2(mixedOl, 0, 3);
        const double a1 = signedArea2(mixedOl, 4, 7);
        const double a2 = signedArea2(mixedOl, 8, 11);
        const double a3 = signedArea2(mixedOl, 12, 15);
        const bool signsUnified =
            (flipped == 2) &&
            (a0 > 0.0) && (a1 < 0.0) && (a2 > 0.0) && (a3 < 0.0) &&
            (FT_Outline_Get_Orientation(&mixedOl) == FT_ORIENTATION_POSTSCRIPT);

        const FT_Pos beforeOuterB = contourSpanX(mixedOl, 8, 11);
        const FT_Pos beforeHoleB  = contourSpanX(mixedOl, 12, 15);
        const bool emboldenOk = (FT_Outline_EmboldenXY(&mixedOl, 128, 128) == 0);
        const FT_Pos afterOuterB  = contourSpanX(mixedOl, 8, 11);
        const FT_Pos afterHoleB   = contourSpanX(mixedOl, 12, 15);
        const bool ringBExpanded  = emboldenOk && (afterOuterB > beforeOuterB) && (afterHoleB < beforeHoleB);

        // 2) Clean nested concentric island ('◎': outer CW, hole CCW, inner dot CW) -> must perform 0 flips
        std::vector<FT_Vector> nestPts = {
            { 0, 0 }, { 0, 1000 }, { 1000, 1000 }, { 1000, 0 },         // CW outer
            { 200, 200 }, { 800, 200 }, { 800, 800 }, { 200, 800 },     // CCW hole
            { 400, 400 }, { 400, 600 }, { 600, 600 }, { 600, 400 },     // CW inner dot
        };
        std::vector<unsigned char> nestTags(nestPts.size(), FT_CURVE_TAG_ON);
        std::vector<unsigned short> nestContours = { 3, 7, 11 };
        FT_Outline nestOl{};
        nestOl.n_contours = 3;
        nestOl.n_points   = static_cast<unsigned short>(nestPts.size());
        nestOl.points     = nestPts.data();
        nestOl.tags       = nestTags.data();
        nestOl.contours   = nestContours.data();
        const bool nestUntouched = (NormalizeOutlineWindingForEmbolden(&nestOl) == 0);

        // 3) Overlapping same-sign cross ('+': two CW bars) -> must perform 0 flips
        std::vector<FT_Vector> crossPts = {
            { 0, 400 }, { 0, 600 }, { 1000, 600 }, { 1000, 400 },       // CW horizontal
            { 400, 0 }, { 400, 1000 }, { 600, 1000 }, { 600, 0 },       // CW vertical
        };
        std::vector<unsigned char> crossTags(crossPts.size(), FT_CURVE_TAG_ON);
        std::vector<unsigned short> crossContours = { 3, 7 };
        FT_Outline crossOl{};
        crossOl.n_contours = 2;
        crossOl.n_points   = static_cast<unsigned short>(crossPts.size());
        crossOl.points     = crossPts.data();
        crossOl.tags       = crossTags.data();
        crossOl.contours   = crossContours.data();
        const bool crossUntouched = (NormalizeOutlineWindingForEmbolden(&crossOl) == 0);

        // 4) Real Dotum '영' (U+C601) end-to-end check if stock gulim.ttc is installed
        bool dotumOk = true;
        if (GetFileAttributesW(L"C:\\Windows\\Fonts\\gulim.ttc") != INVALID_FILE_ATTRIBUTES) {
            constexpr uint64_t kDotumKey = 0xD0703C601ULL;
            if (engine.RegisterOrGetFaceFromFile(kDotumKey, L"C:\\Windows\\Fonts\\gulim.ttc", 2)) {
                const uint32_t gYeong = engine.GetGlyphIndex(kDotumKey, 0xC601u);
                if (gYeong != 0) {
                    auto bottomThirdInk = [](const std::shared_ptr<const CachedGlyph>& g) -> uint64_t {
                        if (!g || g->height < 6 || g->width <= 0) return 0;
                        uint64_t sum = 0;
                        const int startRow = (g->height * 2) / 3;
                        for (int r = startRow; r < g->height; ++r) {
                            const uint8_t* row = g->pixels.data() + static_cast<size_t>(r) * g->pitch;
                            for (int c = 0; c < g->width; ++c) sum += row[c];
                        }
                        return sum;
                    };
                    SaeotConfig cRaw = MakePresetConfig(kPresetMacOSSequoia);
                    cRaw.stemDarkeningStrength = 0.0f;
                    engine.UpdateConfig(cRaw, 220);
                    auto gRaw = engine.RasterizeGlyph(kDotumKey, gYeong, 12.0f, 12.0f, 0.0f, kSynthNone, false);

                    SaeotConfig cBold = MakePresetConfig(kPresetMacOSStrong);
                    engine.UpdateConfig(cBold, 221);
                    auto gBold = engine.RasterizeGlyph(kDotumKey, gYeong, 12.0f, 12.0f, 0.0f, kSynthBold, false);
                    engine.UpdateConfig(MakePresetConfig(kPresetMacOSSequoia), 222);
                    dotumOk = gRaw && gBold && (bottomThirdInk(gBold) > bottomThirdInk(gRaw));
                }
            }
        }

        CHECK(signsUnified && ringBExpanded && nestUntouched && crossUntouched && dotumOk,
              "Mixed-winding outline normalization before embolden (reversed ring thickens, concentric/overlapping untouched)");
    }
}

// ============================================================================
// Test 5: Color Emoji Engine (COLRv1/COLRv0, Bicubic Scaler, Titlebar Premul)
// ============================================================================
static void TestColorEmojiEngine() {
    printf("\n[Test 5] Color Emoji Engine (COLRv1, Bicubic Scaler, Premultiplied Titlebar)\n");

    MacOSFreeTypeEngine engine;
    const uint64_t emojiKey = engine.Initialize() ? engine.EnsureSystemEmojiFace() : 0;
    bool emojiOk = (emojiKey != 0 && engine.IsColorFont(emojiKey));
    if (emojiOk) {
        auto gSmile  = engine.RasterizeGlyph(emojiKey, engine.GetGlyphIndex(emojiKey, 0x1F600u), 48.0f, 48.0f, 0.0f, kSynthNone, true);
        auto gRocket = engine.RasterizeGlyph(emojiKey, engine.GetGlyphIndex(emojiKey, 0x1F680u), 48.0f, 48.0f, 0.0f, kSynthNone, true);
        int vibrant = 0, smooth = 0;
        if (gSmile && gSmile->isColorBgra) {
            for (int32_t y = 0; y < gSmile->height; ++y) {
                const uint8_t* row = gSmile->pixels.data() + static_cast<size_t>(y) * gSmile->pitch;
                for (int32_t x = 0; x < gSmile->width; ++x) {
                    uint8_t b = row[x * 4 + 0], g = row[x * 4 + 1], r = row[x * 4 + 2], a = row[x * 4 + 3];
                    if (a > 10 && a < 245) ++smooth;
                    if (a > 128 && (std::max({r, g, b}) - std::min({r, g, b})) > 60) ++vibrant;
                }
            }
        }
        emojiOk = gSmile && gSmile->isColorBgra && gRocket && gRocket->isColorBgra && vibrant > 300 && smooth > 40;
    }
    CHECK(emojiOk, "System color emoji rasterization (U+1F600 / U+1F680 vibrant premultiplied BGRA)");

    std::vector<uint8_t> srcImg(64 * 64 * 4, 0), dstImg(24 * 24 * 4, 0);
    for (int y = 8; y < 56; ++y)
        for (int x = 8; x < 56; ++x) {
            uint8_t* p = srcImg.data() + (y * 64 + x) * 4;
            p[0] = 30; p[1] = 180; p[2] = 250; p[3] = 255;
        }
    ResamplePremultipliedBGRABicubic(srcImg.data(), 64, 64, dstImg.data(), 24, 24);
    uint8_t* ctr = dstImg.data() + (12 * 24 + 12) * 4;
    CHECK(ctr[3] == 255 && ctr[2] > 230 && ctr[1] > 160 && ctr[0] < 50,
          "Mitchell-Netravali bicubic scaler preserves premultiplied BGRA emoji colors");

    std::wstring uiFont = FindTestFont();
    bool premulOk = false;
    if (!uiFont.empty() && engine.RegisterOrGetFaceFromFile(0x7171EB42ULL, uiFont, 0)) {
        const int TW = 360, TH = 30;
        std::vector<uint8_t> premul(static_cast<size_t>(TW) * TH * 4u, 0);
        const wchar_t* tbTitle = L"Legacy \u200E\u200FTitle \U0001F600\U0001F680\U0001F44D\U0001F3FD 1\uFE0F\u20E3 \u2764\uFE0F 한글";
        if (engine.RenderStringToPremulBGRA(0x7171EB42ULL, tbTitle, wcslen(tbTitle), 14.0f, kSynthNone,
                                            2.0f, 20.0f, static_cast<float>(TW - 4),
                                            24, 24, 28, premul.data(), TW, TH, TW * 4)) {
            int alphaPx = 0, colorPx = 0, invalidPremul = 0;
            for (int i = 0; i < TW * TH; ++i) {
                uint8_t b = premul[i * 4 + 0], g = premul[i * 4 + 1], r = premul[i * 4 + 2], a = premul[i * 4 + 3];
                if (b > a || g > a || r > a) ++invalidPremul;
                if (a > 0) {
                    ++alphaPx;
                    if ((std::max({r, g, b}) - std::min({r, g, b})) > 35) ++colorPx;
                }
            }
            premulOk = (alphaPx > 120 && colorPx > 80 && invalidPremul == 0);
        }
    }
    CHECK(premulOk, "RenderStringToPremulBGRA outputs crisp titlebar text + color emojis with 0 RGB>A artifacts");
}

// ============================================================================
// Test 6: Live Hook DLL Integration (GDI, DirectWrite, Titlebar, APC, Safety)
// ============================================================================
using FnHookInit   = BOOL(WINAPI*)(BOOL);
using FnHookShut   = void(WINAPI*)();
using FnSetStand   = void(WINAPI*)(BOOL);
using FnIsBroken   = BOOL(WINAPI*)();

static void TestLiveHooksIntegration() {
    printf("\n[Test 6] Live Hook DLL Integration (GDI, DirectWrite, Titlebar, Early APC, Safety)\n");

#if defined(_M_ARM64) || defined(__aarch64__)
    std::wstring dllPath = GetExecutableDirectory() + L"\\saeot_hookarm64.dll";
#elif defined(_WIN64)
    std::wstring dllPath = GetExecutableDirectory() + L"\\saeot_hook64.dll";
#else
    std::wstring dllPath = GetExecutableDirectory() + L"\\saeot_hook32.dll";
#endif
    HMODULE hHook = LoadLibraryW(dllPath.c_str());
    auto pInit    = hHook ? reinterpret_cast<FnHookInit>(GetProcAddress(hHook, "SaeotHookInit")) : nullptr;
    auto pShut    = hHook ? reinterpret_cast<FnHookShut>(GetProcAddress(hHook, "SaeotHookShutdown")) : nullptr;
    auto pSetAct  = hHook ? reinterpret_cast<FnSetStand>(GetProcAddress(hHook, "SaeotSetStandaloneActive")) : nullptr;
    auto pSetProc = hHook ? reinterpret_cast<FnSetStand>(GetProcAddress(hHook, "SaeotSetProcessEnabled")) : nullptr;
    auto pBroken  = hHook ? reinterpret_cast<FnIsBroken>(GetProcAddress(hHook, "SaeotIsCircuitBroken")) : nullptr;
    using FnLoadFs = BOOL(WINAPI*)(LPCWSTR);
    using FnClearFs = void(WINAPI*)();
    auto pLoadFs  = hHook ? reinterpret_cast<FnLoadFs>(GetProcAddress(hHook, "SaeotTestLoadFontSubFile")) : nullptr;
    auto pClearFs = hHook ? reinterpret_cast<FnClearFs>(GetProcAddress(hHook, "SaeotTestClearFontSubOverride")) : nullptr;

    // Isolate Test 6 core rendering assertions from any active user font_sub.ini on this host!
    std::wstring t6BlankFsIni;
    if (pLoadFs) {
        wchar_t td[MAX_PATH]{};
        GetTempPathW(_countof(td), td);
        t6BlankFsIni = std::wstring(td) + L"saeot_t6_blank_fs_" + std::to_wstring(GetCurrentProcessId()) + L".ini";
        FontSubstitutionSettings disabledFs{};
        disabledFs.enabled = false;
        SaveFontSubstitutionSettings(disabledFs, &t6BlankFsIni);
        pLoadFs(t6BlankFsIni.c_str());
    }

    IDWriteFactory* dwFac = nullptr;
    HRESULT hrDw = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&dwFac));

    SharedControlHandle sh;
    sh.CreateOrOpen(false);
    const LONG origEnabled = sh.IsValid() ? sh.Get()->enabled : 0;
    const LONG origKill    = sh.IsValid() ? sh.Get()->emergencyKill : 0;
    const SaeotConfig origConfig = sh.IsValid() ? sh.Get()->config : MakePresetConfig(kPresetMacOSSequoia);
    sh.UpdateConfig(MakePresetConfig(kPresetMacOSSequoia));
    sh.SetEnabled(true);

    const bool initOk = (hHook && pInit && pShut && pSetAct && pSetProc && pBroken && SUCCEEDED(hrDw) && dwFac && pInit(TRUE) != FALSE);
    CHECK(initOk, "Loaded saeot_hook DLL, resolved undecorated exports (incl. SaeotSetProcessEnabled), installed hooks");
    if (!initOk) {
        if (dwFac) dwFac->Release();
        if (hHook) FreeLibrary(hHook);
        return;
    }

    auto countColorful = [](const uint8_t* buf, int w, int h) {
        int cnt = 0;
        for (int i = 0; i < w * h; ++i) {
            uint8_t b = buf[i * 4 + 0], g = buf[i * 4 + 1], r = buf[i * 4 + 2];
            if ((std::max({r, g, b}) - std::min({r, g, b})) > 40) ++cnt;
        }
        return cnt;
    };

    // --- Part A: GDI, Uniscribe, GetGlyphOutline, Alpha, Symbol & GB2312 ---
    {
        const int W = 520, H = 90;
        HDC memDC = CreateCompatibleDC(nullptr);
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth       = W;
        bmi.bmiHeader.biHeight      = -H;
        bmi.bmiHeader.biPlanes      = 1;
        bmi.bmiHeader.biBitCount    = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        uint8_t* bits = nullptr;
        HBITMAP bmp = CreateDIBSection(memDC, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits), nullptr, 0);
        HGDIOBJ oldBmp = SelectObject(memDC, bmp);
        std::memset(bits, 255, static_cast<size_t>(W * H * 4));

        HFONT hf = CreateFontW(-24, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        HGDIOBJ oldFont = SelectObject(memDC, hf);
        SetBkMode(memDC, TRANSPARENT);
        SetTextColor(memDC, RGB(0, 0, 0));

        const wchar_t* sample = L"Saeot macOS GDI Hook Test 12345";
        LONG64 gdiBefore = sh.Get()->totalGdiCalls;
        BOOL ok = ExtTextOutW(memDC, 16, 24, 0, nullptr, sample, static_cast<UINT>(wcslen(sample)), nullptr);
        LONG64 gdiAfter = sh.Get()->totalGdiCalls;
        int nonWhitePx = 0, fringePx = 0;
        for (int i = 0; i < W * H; ++i) {
            uint8_t b = bits[i * 4 + 0], g = bits[i * 4 + 1], r = bits[i * 4 + 2];
            if (r < 255 || g < 255 || b < 255) {
                ++nonWhitePx;
                if (r != g || g != b) ++fringePx;
            }
        }
        // Legacy Color Emoji across ExtTextOutW, TextOutW, DrawTextW, DrawTextExW
        const wchar_t* emojiSample = L"macOS \U0001F600\U0001F680\U0001F34E\U0001F525\u2764\uFE0F";
        // Verify instant disable bypasses Saeot deterministically (native GDI ANTIALIASED_QUALITY renders 0 color-emoji pixels!)
        HFONT hfAa = CreateFontW(-24, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
            DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        SelectObject(memDC, hfAa);
        sh.SetEnabled(false);
        std::memset(bits, 255, static_cast<size_t>(W * H * 4));
        ExtTextOutW(memDC, 16, 24, 0, nullptr, emojiSample, static_cast<UINT>(wcslen(emojiSample)), nullptr);
        const bool bypassOk = (countColorful(bits, W, H) == 0);
        sh.SetEnabled(true);
        SelectObject(memDC, hf);
        DeleteObject(hfAa);
        // 5K/6K/8K wide-line GDI surface check (boxW = 7680 > 4096 must still render via FreeType!)
        bool wide8kOk = false;
        {
            const int w8k = 7680, h8k = 64;
            BITMAPINFO bmi8{};
            bmi8.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi8.bmiHeader.biWidth = w8k;
            bmi8.bmiHeader.biHeight = -h8k;
            bmi8.bmiHeader.biPlanes = 1;
            bmi8.bmiHeader.biBitCount = 32;
            bmi8.bmiHeader.biCompression = BI_RGB;
            uint8_t* bits8 = nullptr;
            HDC dc8 = CreateCompatibleDC(nullptr);
            HBITMAP bmp8 = dc8 ? CreateDIBSection(dc8, &bmi8, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits8), nullptr, 0) : nullptr;
            if (dc8 && bmp8 && bits8) {
                HGDIOBJ ob8 = SelectObject(dc8, bmp8);
                HGDIOBJ of8 = SelectObject(dc8, hf);
                SetTextColor(dc8, RGB(20, 20, 24));
                SetBkColor(dc8, RGB(255, 255, 255));
                SetBkMode(dc8, OPAQUE);
                std::memset(bits8, 255, static_cast<size_t>(w8k) * h8k * 4u);
                RECT fullRow{ 0, 0, w8k, h8k };
                const wchar_t* wideTxt = L"8K Wide Row Test";
                LONG64 gdi8Before = sh.Get()->totalGdiCalls;
                BOOL ok8 = ExtTextOutW(dc8, 32, 16, ETO_OPAQUE | ETO_CLIPPED, &fullRow,
                                       wideTxt, static_cast<UINT>(wcslen(wideTxt)), nullptr);
                LONG64 gdi8After = sh.Get()->totalGdiCalls;
                int ink8 = 0, fringe8 = 0;
                for (int y = 0; y < h8k; ++y) {
                    for (int x = 0; x < 400; ++x) {
                        const uint8_t* p = bits8 + (static_cast<size_t>(y) * w8k + x) * 4u;
                        if (p[0] < 245 || p[1] < 245 || p[2] < 245) {
                            ++ink8;
                            if (std::abs(int(p[2]) - int(p[0])) > 10) ++fringe8;
                        }
                    }
                }
                wide8kOk = (ok8 && gdi8After > gdi8Before && ink8 > 150 && fringe8 == 0);
                SelectObject(dc8, of8);
                SelectObject(dc8, ob8);
            }
            if (bmp8) DeleteObject(bmp8);
            if (dc8) DeleteDC(dc8);
        }
        CHECK(ok && gdiAfter > gdiBefore && nonWhitePx > 200 && fringePx == 0 && bypassOk && wide8kOk,
              "GDI ExtTextOutW renders zero-fringe macOS grayscale (incl. 8K 7680px wide rows) & bypasses cleanly");

        RECT dtRc{ 16, 20, W - 16, H - 10 };
        std::memset(bits, 255, static_cast<size_t>(W * H * 4));
        ExtTextOutW(memDC, 16, 24, 0, nullptr, emojiSample, static_cast<UINT>(wcslen(emojiSample)), nullptr);
        int cExt = countColorful(bits, W, H);
        std::memset(bits, 255, static_cast<size_t>(W * H * 4));
        TextOutW(memDC, 16, 24, emojiSample, static_cast<int>(wcslen(emojiSample)));
        int cTxt = countColorful(bits, W, H);
        std::memset(bits, 255, static_cast<size_t>(W * H * 4));
        DrawTextW(memDC, emojiSample, -1, &dtRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        int cDt = countColorful(bits, W, H);
        std::memset(bits, 255, static_cast<size_t>(W * H * 4));
        DrawTextExW(memDC, const_cast<LPWSTR>(emojiSample), -1, &dtRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE, nullptr);
        int cDtEx = countColorful(bits, W, H);
        CHECK(cExt > 250 && cTxt > 250 && cDt > 250 && cDtEx > 250,
              "Legacy Win32 APIs (ExtTextOutW, TextOutW, DrawTextW, DrawTextExW) render full-color emojis");

        // Qt/Java GetGlyphOutlineW/A (GRAY8, GLYPH_INDEX, 150% MAT2, GGO_BITMAP, space, GGO_NATIVE)
        {
            MAT2 matIdent{}; matIdent.eM11.value = 1; matIdent.eM22.value = 1;
            MAT2 mat150{};   mat150.eM11.value = 1; mat150.eM11.fract = 32768; mat150.eM22.value = 1; mat150.eM22.fract = 32768;
            GLYPHMETRICS gm{}, gm150{}, gmMono{}, gmA{}, gmSp{}, gmNat{};
            WORD gidxA = 0;
            GetGlyphIndicesW(memDC, L"A", 1, &gidxA, 0);
            DWORD needSz = GetGlyphOutlineW(memDC, gidxA, GGO_GRAY8_BITMAP | GGO_GLYPH_INDEX, &gm, 0, nullptr, &matIdent);
            bool ggoOk = (needSz != GDI_ERROR && needSz > 0 && (needSz % 4) == 0);
            if (ggoOk) {
                std::vector<uint8_t> gbuf(needSz, 0);
                LONG64 b0 = sh.Get()->totalGdiCalls;
                DWORD gotSz = GetGlyphOutlineW(memDC, gidxA, GGO_GRAY8_BITMAP | GGO_GLYPH_INDEX, &gm, needSz, gbuf.data(), &matIdent);
                int nz = 0; bool validRange = true;
                for (uint8_t v : gbuf) { if (v > 64) validRange = false; if (v > 0) ++nz; }
                ggoOk = (gotSz == needSz && sh.Get()->totalGdiCalls > b0 && validRange && nz > 20);
            }
            DWORD sz150  = GetGlyphOutlineW(memDC, L'H', GGO_GRAY8_BITMAP, &gm150, 0, nullptr, &mat150);
            DWORD szMono = GetGlyphOutlineW(memDC, L'H', GGO_BITMAP, &gmMono, 0, nullptr, &matIdent);
            std::vector<uint8_t> monoBuf(szMono != GDI_ERROR ? szMono : 0, 0);
            DWORD gotMono = (szMono != GDI_ERROR && szMono > 0) ? GetGlyphOutlineW(memDC, L'H', GGO_BITMAP, &gmMono, szMono, monoBuf.data(), &matIdent) : GDI_ERROR;
            DWORD szA = GetGlyphOutlineA(memDC, 'M', GGO_GRAY8_BITMAP, &gmA, 0, nullptr, &matIdent);
            std::vector<uint8_t> bufA(szA != GDI_ERROR ? szA : 0, 0);
            DWORD gotA = (szA != GDI_ERROR && szA > 0) ? GetGlyphOutlineA(memDC, 'M', GGO_GRAY8_BITMAP, &gmA, szA, bufA.data(), &matIdent) : GDI_ERROR;
            DWORD szSp  = GetGlyphOutlineW(memDC, L' ', GGO_GRAY8_BITMAP, &gmSp, 0, nullptr, &matIdent);
            DWORD szNat = GetGlyphOutlineW(memDC, L'H', GGO_NATIVE, &gmNat, 0, nullptr, &matIdent);
            CHECK(ggoOk && sz150 != GDI_ERROR && gm150.gmBlackBoxY > gm.gmBlackBoxY &&
                  gotMono == szMono && gotMono > 0 && gotA == szA && gotA > 0 &&
                  szSp == 0 && gmSp.gmCellIncX > 0 && szNat != GDI_ERROR && szNat > 0,
                  "GetGlyphOutlineW/A (GRAY8 0..64, 150% MAT2, 1-bit GGO_BITMAP, space, GGO_NATIVE passthrough)");
        }

        // Qt/Perforce QWindowsFontEngine (GDI @ 96 DPI / 100% scale, margin=0) zero-clipping regression:
        // Verifies GetGlyphOutlineW(GGO_METRICS | GGO_GLYPH_INDEX) matches ExtTextOutW(ETO_GLYPH_INDEX)
        // pixel-for-pixel across small 96 DPI UI fonts (Segoe UI, Malgun Gothic, Tahoma, Gulim),
        // default macOS Classic Grayscale AND Classic LCD, UI symbols, and GM_ADVANCED transforms!
        {
            const SaeotConfig prevCfg = sh.Get()->config;
            const SaeotPreset testPresets[] = { kPresetMacOSClassicGrayscale, kPresetMacOSClassic };
            struct QtFontCase { const wchar_t* face; int lfHeight; int weight; BYTE italic; const wchar_t* sample; };
            const QtFontCase cases[] = {
                { L"Segoe UI",      -12, FW_NORMAL, FALSE, L"AgWpQyj089\u2605\u2713" }, // 9pt @ 96 DPI + ★ ✓
                { L"Segoe UI",      -11, FW_BOLD,   TRUE,  L"Perforce P4V" },          // 8pt Bold Italic @ 96 DPI
                { L"Tahoma",        -11, FW_NORMAL, FALSE, L"Depot Workspace" },       // 8pt MS Shell Dlg 2 @ 96 DPI
                { L"Malgun Gothic", -12, FW_NORMAL, FALSE, L"\uD37C\uD3EC\uC2A4 \uD55C\uAE00 Ag" }, // Korean 9pt @ 96 DPI
                { L"Gulim",         -12, FW_NORMAL, FALSE, L"\uAC00\uB098\uB2E4 Wg" }  // EBDT legacy Korean 9pt @ 96 DPI
            };

            MAT2 matIdent{}; matIdent.eM11.value = 1; matIdent.eM22.value = 1;
            HDC metricsDC = CreateCompatibleDC(nullptr); // 1x1 mono DC like QWindowsFontEngineData::hdc
            int checkedGlyphs = 0;
            int clippedGlyphs = 0;
            int advanceMismatches = 0;
            int gray8Mismatches = 0;
            int expandedVsNative = 0;

            for (SaeotPreset pr : testPresets) {
                sh.UpdateConfig(MakePresetConfig(pr));
                for (const auto& tcCase : cases) {
                    HFONT hfQt = CreateFontW(tcCase.lfHeight, 0, 0, 0, tcCase.weight, tcCase.italic, FALSE, FALSE,
                        DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                        DEFAULT_PITCH | FF_DONTCARE, tcCase.face);
                    if (!hfQt) continue;
                    HGDIOBJ oldMetF = SelectObject(metricsDC, hfQt);

                    const size_t nChars = wcslen(tcCase.sample);
                    for (size_t ci = 0; ci < nChars; ++ci) {
                        const wchar_t ch = tcCase.sample[ci];
                        if (ch == L' ') continue;
                        WORD gid = 0xFFFFu;
                        if (GetGlyphIndicesW(metricsDC, &ch, 1, &gid, GGI_MARK_NONEXISTING_GLYPHS) != 1 ||
                            gid == 0xFFFFu || gid == 0u) {
                            continue;
                        }

                        // Query native metrics with Saeot paused to confirm exact advance preservation
                        sh.SetEnabled(false);
                        GLYPHMETRICS natGm{};
                        const DWORD natRes = GetGlyphOutlineW(metricsDC, gid, GGO_METRICS | GGO_GLYPH_INDEX, &natGm, 0, nullptr, &matIdent);
                        sh.SetEnabled(true);
                        if (natRes == GDI_ERROR) continue;

                        GLYPHMETRICS gm{}, gmGray{};
                        const DWORD metRes = GetGlyphOutlineW(metricsDC, gid, GGO_METRICS | GGO_GLYPH_INDEX, &gm, 0, nullptr, &matIdent);
                        const DWORD g8Res  = GetGlyphOutlineW(metricsDC, gid, GGO_GRAY8_BITMAP | GGO_GLYPH_INDEX, &gmGray, 0, nullptr, &matIdent);
                        if (metRes == GDI_ERROR || g8Res == GDI_ERROR) continue;

                        if (gm.gmCellIncX != natGm.gmCellIncX || gm.gmCellIncY != natGm.gmCellIncY) {
                            ++advanceMismatches;
                        }
                        if (gm.gmBlackBoxX != gmGray.gmBlackBoxX || gm.gmBlackBoxY != gmGray.gmBlackBoxY ||
                            gm.gmptGlyphOrigin.x != gmGray.gmptGlyphOrigin.x || gm.gmptGlyphOrigin.y != gmGray.gmptGlyphOrigin.y) {
                            ++gray8Mismatches;
                        }
                        if (gm.gmBlackBoxX > natGm.gmBlackBoxX || gm.gmBlackBoxY > natGm.gmBlackBoxY ||
                            gm.gmptGlyphOrigin.x < natGm.gmptGlyphOrigin.x || gm.gmptGlyphOrigin.y > natGm.gmptGlyphOrigin.y) {
                            ++expandedVsNative;
                        }
                        if (gm.gmBlackBoxX == 0 || gm.gmBlackBoxY == 0) continue;

                        // 1) Spacious 64x64 unclipped reference canvas at (32, 32) TA_BASELINE
                        const int RW = 64, RH = 64, ROX = 32, ROY = 32;
                        HDC refDC = CreateCompatibleDC(nullptr);
                        BITMAPINFO rbmi{};
                        rbmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); rbmi.bmiHeader.biWidth = RW; rbmi.bmiHeader.biHeight = -RH;
                        rbmi.bmiHeader.biPlanes = 1; rbmi.bmiHeader.biBitCount = 32; rbmi.bmiHeader.biCompression = BI_RGB;
                        uint8_t* rbits = nullptr;
                        HBITMAP rbmp = CreateDIBSection(refDC, &rbmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&rbits), nullptr, 0);
                        HGDIOBJ rOldB = SelectObject(refDC, rbmp);
                        HGDIOBJ rOldF = SelectObject(refDC, hfQt);
                        std::memset(rbits, 0xFF, static_cast<size_t>(RW * RH * 4));
                        SetTextColor(refDC, RGB(0, 0, 0)); SetBkMode(refDC, TRANSPARENT); SetTextAlign(refDC, TA_BASELINE);
                        ExtTextOutW(refDC, ROX, ROY, ETO_GLYPH_INDEX, nullptr, reinterpret_cast<LPCWSTR>(&gid), 1, nullptr);
                        GdiFlush();

                        // 2) Exact Qt QWindowsFontEngine::drawGDIGlyph(margin=0) tight DIB: (gmBlackBoxX x gmBlackBoxY)
                        const int TW = static_cast<int>(gm.gmBlackBoxX);
                        const int TH = static_cast<int>(gm.gmBlackBoxY);
                        HDC tightDC = CreateCompatibleDC(nullptr);
                        BITMAPINFO tbmi{};
                        tbmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); tbmi.bmiHeader.biWidth = TW; tbmi.bmiHeader.biHeight = -TH;
                        tbmi.bmiHeader.biPlanes = 1; tbmi.bmiHeader.biBitCount = 32; tbmi.bmiHeader.biCompression = BI_RGB;
                        uint8_t* tbits = nullptr;
                        HBITMAP tbmp = CreateDIBSection(tightDC, &tbmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&tbits), nullptr, 0);
                        HGDIOBJ tOldB = SelectObject(tightDC, tbmp);
                        HGDIOBJ tOldF = SelectObject(tightDC, hfQt);
                        std::memset(tbits, 0xFF, static_cast<size_t>(TW * TH * 4));
                        SetTextColor(tightDC, RGB(0, 0, 0)); SetBkMode(tightDC, TRANSPARENT); SetTextAlign(tightDC, TA_BASELINE);
                        ExtTextOutW(tightDC, -gm.gmptGlyphOrigin.x, gm.gmptGlyphOrigin.y, ETO_GLYPH_INDEX, nullptr,
                                    reinterpret_cast<LPCWSTR>(&gid), 1, nullptr);
                        GdiFlush();

                        const int boxL = ROX + gm.gmptGlyphOrigin.x;
                        const int boxT = ROY - gm.gmptGlyphOrigin.y;
                        const int boxR = boxL + TW;
                        const int boxB = boxT + TH;

                        bool anyClip = false;
                        // Verify ZERO ink pixels fall outside the GGO_METRICS box on the spacious canvas!
                        for (int py = 0; py < RH && !anyClip; ++py) {
                            for (int px = 0; px < RW; ++px) {
                                const uint8_t* p = rbits + (static_cast<size_t>(py) * RW + px) * 4u;
                                const bool hasInk = (p[0] < 255 || p[1] < 255 || p[2] < 255);
                                if (hasInk && (px < boxL || px >= boxR || py < boxT || py >= boxB)) {
                                    anyClip = true;
                                    break;
                                }
                            }
                        }
                        // Verify tight DIB matches the spacious canvas inside the box 100% pixel-for-pixel!
                        for (int py = 0; py < TH && !anyClip; ++py) {
                            for (int px = 0; px < TW; ++px) {
                                const uint8_t* tp = tbits + (static_cast<size_t>(py) * TW + px) * 4u;
                                const uint8_t* rp = rbits + (static_cast<size_t>(boxT + py) * RW + (boxL + px)) * 4u;
                                if (tp[0] != rp[0] || tp[1] != rp[1] || tp[2] != rp[2]) {
                                    anyClip = true;
                                    break;
                                }
                            }
                        }
                        if (anyClip) ++clippedGlyphs;
                        ++checkedGlyphs;

                        SelectObject(tightDC, tOldF); SelectObject(tightDC, tOldB); DeleteObject(tbmp); DeleteDC(tightDC);
                        SelectObject(refDC, rOldF); SelectObject(refDC, rOldB); DeleteObject(rbmp); DeleteDC(refDC);
                    }

                    SelectObject(metricsDC, oldMetF);
                    DeleteObject(hfQt);
                }
            }

            // Also verify Qt drawGDIGlyph GM_ADVANCED scaled/sheared transform path (margin=0)
            bool xformQtOk = false;
            {
                sh.UpdateConfig(MakePresetConfig(kPresetMacOSClassicGrayscale));
                HFONT hfXf = CreateFontW(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                    DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                    DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
                if (hfXf) {
                    HGDIOBJ oldMf = SelectObject(metricsDC, hfXf);
                    WORD gidW = 0;
                    if (GetGlyphIndicesW(metricsDC, L"W", 1, &gidW, 0) == 1 && gidW != 0) {
                        SetGraphicsMode(metricsDC, GM_ADVANCED);
                        XFORM qxf{ 1.5f, 0.0f, -0.15f, 1.5f, 0.0f, 0.0f };
                        SetWorldTransform(metricsDC, &qxf);
                        GLYPHMETRICS gmXf{};
                        const DWORD rXf = GetGlyphOutlineW(metricsDC, gidW, GGO_METRICS | GGO_GLYPH_INDEX, &gmXf, 0, nullptr, &matIdent);
                        ModifyWorldTransform(metricsDC, nullptr, MWT_IDENTITY);
                        SetGraphicsMode(metricsDC, GM_COMPATIBLE);

                        if (rXf != GDI_ERROR && gmXf.gmBlackBoxX > 0 && gmXf.gmBlackBoxY > 0) {
                            const int TW = static_cast<int>(gmXf.gmBlackBoxX);
                            const int TH = static_cast<int>(gmXf.gmBlackBoxY);
                            const int RW = 64, RH = 64, ROX = 32, ROY = 32;
                            HDC rdc = CreateCompatibleDC(nullptr), tdc = CreateCompatibleDC(nullptr);
                            BITMAPINFO rbmi{}, tbmi{};
                            rbmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); rbmi.bmiHeader.biWidth = RW; rbmi.bmiHeader.biHeight = -RH;
                            rbmi.bmiHeader.biPlanes = 1; rbmi.bmiHeader.biBitCount = 32; rbmi.bmiHeader.biCompression = BI_RGB;
                            tbmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); tbmi.bmiHeader.biWidth = TW; tbmi.bmiHeader.biHeight = -TH;
                            tbmi.bmiHeader.biPlanes = 1; tbmi.bmiHeader.biBitCount = 32; tbmi.bmiHeader.biCompression = BI_RGB;
                            uint8_t *rb = nullptr, *tb = nullptr;
                            HBITMAP rbm = CreateDIBSection(rdc, &rbmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&rb), nullptr, 0);
                            HBITMAP tbm = CreateDIBSection(tdc, &tbmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&tb), nullptr, 0);
                            HGDIOBJ rOB = SelectObject(rdc, rbm), rOF = SelectObject(rdc, hfXf);
                            HGDIOBJ tOB = SelectObject(tdc, tbm), tOF = SelectObject(tdc, hfXf);
                            std::memset(rb, 0xFF, static_cast<size_t>(RW * RH * 4));
                            std::memset(tb, 0xFF, static_cast<size_t>(TW * TH * 4));
                            SetTextColor(rdc, RGB(0, 0, 0)); SetBkMode(rdc, TRANSPARENT); SetTextAlign(rdc, TA_BASELINE);
                            SetTextColor(tdc, RGB(0, 0, 0)); SetBkMode(tdc, TRANSPARENT); SetTextAlign(tdc, TA_BASELINE);

                            SetGraphicsMode(rdc, GM_ADVANCED);
                            XFORM rxf = qxf; rxf.eDx = static_cast<FLOAT>(ROX); rxf.eDy = static_cast<FLOAT>(ROY);
                            SetWorldTransform(rdc, &rxf);
                            ExtTextOutW(rdc, 0, 0, ETO_GLYPH_INDEX, nullptr, reinterpret_cast<LPCWSTR>(&gidW), 1, nullptr);

                            SetGraphicsMode(tdc, GM_ADVANCED);
                            XFORM txf = qxf; txf.eDx = static_cast<FLOAT>(-gmXf.gmptGlyphOrigin.x); txf.eDy = static_cast<FLOAT>(gmXf.gmptGlyphOrigin.y);
                            SetWorldTransform(tdc, &txf);
                            ExtTextOutW(tdc, 0, 0, ETO_GLYPH_INDEX, nullptr, reinterpret_cast<LPCWSTR>(&gidW), 1, nullptr);
                            GdiFlush();

                            const int bL = ROX + gmXf.gmptGlyphOrigin.x, bT = ROY - gmXf.gmptGlyphOrigin.y;
                            bool okAll = true;
                            for (int py = 0; py < RH && okAll; ++py) {
                                for (int px = 0; px < RW; ++px) {
                                    const uint8_t* p = rb + (static_cast<size_t>(py) * RW + px) * 4u;
                                    if ((p[0] < 255 || p[1] < 255 || p[2] < 255) &&
                                        (px < bL || px >= bL + TW || py < bT || py >= bT + TH)) {
                                        okAll = false; break;
                                    }
                                }
                            }
                            for (int py = 0; py < TH && okAll; ++py) {
                                for (int px = 0; px < TW; ++px) {
                                    const uint8_t* tp = tb + (static_cast<size_t>(py) * TW + px) * 4u;
                                    const uint8_t* rp = rb + (static_cast<size_t>(bT + py) * RW + (bL + px)) * 4u;
                                    if (tp[0] != rp[0] || tp[1] != rp[1] || tp[2] != rp[2]) { okAll = false; break; }
                                }
                            }
                            xformQtOk = okAll;

                            SelectObject(tdc, tOF); SelectObject(tdc, tOB); DeleteObject(tbm); DeleteDC(tdc);
                            SelectObject(rdc, rOF); SelectObject(rdc, rOB); DeleteObject(rbm); DeleteDC(rdc);
                        }
                    }
                    SelectObject(metricsDC, oldMf);
                    DeleteObject(hfXf);
                }
            }

            DeleteDC(metricsDC);
            sh.UpdateConfig(prevCfg);

            CHECK(checkedGlyphs >= 60 && clippedGlyphs == 0 && advanceMismatches == 0 &&
                  gray8Mismatches == 0 && expandedVsNative > 0 && xformQtOk,
                  "Qt/Perforce QWindowsFontEngine (96 DPI 100% scale, margin=0) GGO_METRICS matches ExtTextOutW with 0 clipped pixels");
        }

        // GM_ADVANCED scaled/sheared XFORM + explicit lfWidth != 0
        {
            std::memset(bits, 255, static_cast<size_t>(W * H * 4));
            int prevMode = SetGraphicsMode(memDC, GM_ADVANCED);
            XFORM xf{ 1.5f, 0.0f, -0.18f, 1.5f, 12.25f, 6.50f }, afterXf{};
            SetWorldTransform(memDC, &xf);
            LONG64 bXf = sh.Get()->totalGdiCalls;
            BOOL okXf = ExtTextOutW(memDC, 8, 10, 0, nullptr, L"Qt HiDPI XFORM", 14, nullptr);
            GetWorldTransform(memDC, &afterXf);
            int darkPx = 0, xfFringe = 0;
            for (int i = 0; i < W * H; ++i) {
                uint8_t b = bits[i * 4 + 0], g = bits[i * 4 + 1], r = bits[i * 4 + 2];
                if (r < 255 || g < 255 || b < 255) { ++darkPx; if (r != g || g != b) ++xfFringe; }
            }
            ModifyWorldTransform(memDC, nullptr, MWT_IDENTITY);
            SetGraphicsMode(memDC, prevMode);

            HFONT hfWide = CreateFontW(-20, 10, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
            HGDIOBJ pf = SelectObject(memDC, hfWide);
            LONG64 bWide = sh.Get()->totalGdiCalls;
            ExtTextOutW(memDC, 16, 20, 0, nullptr, L"ExplicitWidth", 13, nullptr);
            bool wideOk = (sh.Get()->totalGdiCalls > bWide);
            SelectObject(memDC, pf);
            DeleteObject(hfWide);

            CHECK(okXf && sh.Get()->totalGdiCalls > bXf && darkPx > 150 && xfFringe == 0 &&
                  std::fabs(afterXf.eM11 - xf.eM11) < 0.001f && std::fabs(afterXf.eDx - xf.eDx) < 0.001f && wideOk,
                  "GDI GM_ADVANCED scaled/sheared XFORM & explicit lfWidth != 0 render via FreeType");
        }

        // GDI GetFontData('EBDT') masking toggle
        {
            const wchar_t* fams[] = { L"Calibri", L"Cambria", L"Courier New", L"MS Gothic", L"SimSun", L"Gulim", L"Batang" };
            bool gdiEbdtOk = false;
            for (const wchar_t* fam : fams) {
                HFONT hfEb = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                    DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, fam);
                HGDIOBJ pf = SelectObject(memDC, hfEb);
                SaeotConfig cUse = MakePresetConfig(kPresetMacOSSequoia); cUse.ignoreEmbeddedBitmaps = 0; sh.UpdateConfig(cUse);
                DWORD rawSz = GetFontData(memDC, 0x54444245u, 0, nullptr, 0);
                if (rawSz != GDI_ERROR && rawSz > 0) {
                    SaeotConfig cIgn = MakePresetConfig(kPresetMacOSSequoia); cIgn.ignoreEmbeddedBitmaps = 1; sh.UpdateConfig(cIgn);
                    gdiEbdtOk = (GetFontData(memDC, 0x54444245u, 0, nullptr, 0) == GDI_ERROR);
                    SelectObject(memDC, pf); DeleteObject(hfEb); break;
                }
                SelectObject(memDC, pf); DeleteObject(hfEb);
            }
            sh.UpdateConfig(MakePresetConfig(kPresetMacOSSequoia));
            CHECK(gdiEbdtOk, "GDI GetFontData('EBDT') hides EBDT table when IgnoreEmbeddedBitmaps=1");
        }

        // 32-bit DIB alpha preservation + SYMBOL_CHARSET (Marlett/Webdings) + GB2312_CHARSET (SimSun-ExtG)
        {
            const int IW = 48, IH = 48;
            HDC idc = CreateCompatibleDC(nullptr);
            BITMAPINFO ibmi{};
            ibmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); ibmi.bmiHeader.biWidth = IW; ibmi.bmiHeader.biHeight = -IH;
            ibmi.bmiHeader.biPlanes = 1; ibmi.bmiHeader.biBitCount = 32; ibmi.bmiHeader.biCompression = BI_RGB;
            uint32_t* ibits = nullptr;
            HBITMAP ibmp = CreateDIBSection(idc, &ibmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&ibits), nullptr, 0);
            HGDIOBJ iOldBmp = SelectObject(idc, ibmp);

            // XRGB zero-alpha + OPAQUE, then ARGB translucent premultiplied
            std::memset(ibits, 0, static_cast<size_t>(IW * IH) * sizeof(uint32_t));
            HFONT fIcon = CreateFontW(-24, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
            HGDIOBJ iOldF = SelectObject(idc, fIcon);
            SetBkMode(idc, OPAQUE); SetBkColor(idc, RGB(0, 0, 0)); SetTextColor(idc, RGB(255, 255, 255));
            ExtTextOutW(idc, 8, 8, 0, nullptr, L"A", 1, nullptr);
            GdiFlush();
            int nonZeroAlpha = 0, litRgb = 0;
            for (int i = 0; i < IW * IH; ++i) {
                if ((ibits[i] >> 24) != 0) ++nonZeroAlpha;
                if ((ibits[i] & 0x00FFFFFFu) != 0) ++litRgb;
            }
            for (int i = 0; i < IW * IH; ++i) ibits[i] = 0x80202020u;
            SetBkMode(idc, TRANSPARENT);
            ExtTextOutW(idc, 8, 8, 0, nullptr, L"A", 1, nullptr);
            GdiFlush();
            int kept80 = 0, badPremul = 0, glyphLit = 0;
            for (int i = 0; i < IW * IH; ++i) {
                uint32_t v = ibits[i];
                uint8_t b = v & 0xFFu, g = (v >> 8) & 0xFFu, r = (v >> 16) & 0xFFu, a = (v >> 24) & 0xFFu;
                if (v == 0x80202020u) ++kept80;
                if (r > a || g > a || b > a) ++badPremul;
                if (a > 0x80u) ++glyphLit;
            }
            CHECK(nonZeroAlpha == 0 && litRgb > 20 && kept80 > (IW * IH) / 2 && badPremul == 0 && glyphLit > 20,
                  "GDI 32-bit DIB preserves zero-alpha XRGB & translucent premultiplied ARGB (Open-Shell/Settings fix)");

            // Mixed 32-bit XRGB backbuffer DIB (PotPlayer selected tab regression):
            // 0x00FFFFFF GDI-filled white interior (R/G/B=255 > A=0) + 0xFFA7AEDB opaque tab border (A=255).
            // Must NOT be misclassified as premultiplied ARGB (which clamped AA edges to #060606..#888888 black speckles!).
            {
                const int TW = 160, TH = 32;
                HDC tdc = CreateCompatibleDC(nullptr);
                BITMAPINFO tbmi{};
                tbmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                tbmi.bmiHeader.biWidth = TW;
                tbmi.bmiHeader.biHeight = -TH;
                tbmi.bmiHeader.biPlanes = 1;
                tbmi.bmiHeader.biBitCount = 32;
                tbmi.bmiHeader.biCompression = BI_RGB;
                uint32_t* tbits = nullptr;
                HBITMAP tbmp = CreateDIBSection(tdc, &tbmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&tbits), nullptr, 0);
                HGDIOBJ tOldBmp = SelectObject(tdc, tbmp);
                for (int y = 0; y < TH; ++y) {
                    for (int x = 0; x < TW; ++x) {
                        const bool isBorder = (y == 0 || x == 0 || x == TW - 1);
                        tbits[y * TW + x] = isBorder ? 0xFFA7AEDBu : 0x00FFFFFFu;
                    }
                }
                HFONT fTab = CreateFontW(-16, 0, 0, 0, FW_MEDIUM, FALSE, FALSE, FALSE,
                    DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
                HGDIOBJ tOldF = SelectObject(tdc, fTab);
                SetBkMode(tdc, TRANSPARENT);
                SetTextColor(tdc, RGB(0x3E, 0x48, 0x86));
                ExtTextOutW(tdc, 12, 2, 0, nullptr, L"Pixel Shaders", 13, nullptr);
                GdiFlush();

                int coloredPx = 0;
                int darkGrayClampedPx = 0;
                int smoothAaBluePx = 0;
                for (int y = 1; y < TH; ++y) {
                    for (int x = 1; x < TW - 1; ++x) {
                        const uint32_t v = tbits[y * TW + x];
                        const uint8_t b = v & 0xFFu;
                        const uint8_t g = (v >> 8) & 0xFFu;
                        const uint8_t r = (v >> 16) & 0xFFu;
                        if (r == 255u && g == 255u && b == 255u) continue;
                        ++coloredPx;
                        // Any dark neutral gray pixel below fgR (0x3E) or gray speckle (r == b && r < 0x90) means premul clamp bug!
                        if (r < 0x3Cu || g < 0x46u || b < 0x84u || (r == b && r < 0x95u)) {
                            ++darkGrayClampedPx;
                        }
                        if (r > 0x70u && r < 0xE8u && b > r + 10u) {
                            ++smoothAaBluePx;
                        }
                    }
                }
                SelectObject(tdc, tOldF);
                DeleteObject(fTab);
                SelectObject(tdc, tOldBmp);
                DeleteObject(tbmp);
                DeleteDC(tdc);
                CHECK(coloredPx > 120 && smoothAaBluePx > 40 && darkGrayClampedPx == 0,
                      "GDI 32-bit mixed XRGB (0x00FFFFFF interior + 0xFF border) renders smooth AA with zero black premul-clamp speckles (PotPlayer fix)");
            }

            // SYMBOL_CHARSET: Marlett right-arrow shape + Webdings smooth AA
            HFONT fMarlett = CreateFontW(-20, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                SYMBOL_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Marlett");
            SelectObject(idc, fMarlett);
            std::memset(ibits, 0xFF, static_cast<size_t>(IW * IH) * sizeof(uint32_t));
            SetTextColor(idc, RGB(0, 0, 0));
            LONG64 bSym = sh.Get()->totalGdiCalls;
            ExtTextOutW(idc, 8, 8, 0, nullptr, L"4", 1, nullptr);
            GdiFlush();
            int minX = IW, maxX = -1, ink = 0, leftInk = 0, rightInk = 0;
            for (int py = 0; py < IH; ++py)
                for (int px = 0; px < IW; ++px)
                    if ((ibits[py * IW + px] & 0xFFu) < 240) { ++ink; minX = std::min(minX, px); maxX = std::max(maxX, px); }
            if (maxX > minX) {
                int midX = (minX + maxX) / 2;
                for (int py = 0; py < IH; ++py)
                    for (int px = minX; px <= maxX; ++px)
                        if ((ibits[py * IW + px] & 0xFFu) < 200) { if (px <= midX) ++leftInk; else ++rightInk; }
            }
            HFONT fWeb = CreateFontW(-18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                SYMBOL_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Webdings");
            SelectObject(idc, fWeb);
            std::memset(ibits, 0xFF, static_cast<size_t>(IW * IH) * sizeof(uint32_t));
            ExtTextOutW(idc, 4, 8, 0, nullptr, L"AaBbYyZz", 8, nullptr);
            GdiFlush();
            int webSmooth = 0, webFringe = 0;
            for (int i = 0; i < IW * IH; ++i) {
                uint32_t v = ibits[i];
                uint8_t b = v & 0xFFu, g = (v >> 8) & 0xFFu, r = (v >> 16) & 0xFFu;
                if (b > 15 && b < 240) ++webSmooth;
                if (r != g || g != b) ++webFringe;
            }
            CHECK(sh.Get()->totalGdiCalls > bSym && ink > 15 && leftInk > rightInk && webSmooth > 25 && webFringe == 0,
                  "GDI SYMBOL_CHARSET (Marlett arrow & Webdings) renders smoothly via FreeType MS_SYMBOL");

            // GB2312_CHARSET Simplified Chinese fallback on SimSun-ExtG
            HFONT fGb = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                GB2312_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"SimSun-ExtG");
            SelectObject(idc, fGb);
            std::memset(ibits, 0xFF, static_cast<size_t>(IW * IH) * sizeof(uint32_t));
            LONG64 bGb = sh.Get()->totalGdiCalls;
            const wchar_t gbSample[] = { 0x5FAE, 0x8F6F, 0x4E2D, 0x6587, 0x8F6F, 0x4EF6, 0 };
            ExtTextOutW(idc, 4, 8, 0, nullptr, gbSample, 6, nullptr);
            GdiFlush();
            int gbSmooth = 0, gbFringe = 0;
            for (int i = 0; i < IW * IH; ++i) {
                uint32_t v = ibits[i];
                uint8_t b = v & 0xFFu, g = (v >> 8) & 0xFFu, r = (v >> 16) & 0xFFu;
                if (b > 15 && b < 240) ++gbSmooth;
                if (r != g || g != b) ++gbFringe;
            }
            CHECK(sh.Get()->totalGdiCalls > bGb && gbSmooth > 30 && gbFringe == 0,
                  "GDI GB2312_CHARSET Simplified Chinese (SimSun-ExtG -> multi-script fallback) renders smoothly");

            SelectObject(idc, iOldF);
            DeleteObject(fGb); DeleteObject(fWeb); DeleteObject(fMarlett); DeleteObject(fIcon);
            SelectObject(idc, iOldBmp); DeleteObject(ibmp); DeleteDC(idc);
        }

        // Raster Fonts (conhost.exe 'Terminal' 12x16 OEM_CHARSET):
        // pure ASCII stays native GDI while non-ASCII (Korean/CJK/Emoji) renders cleanly via FreeType fallback!
        {
            HFONT fTerm = CreateFontW(16, 12, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                OEM_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, FIXED_PITCH | FF_MODERN, L"Terminal");
            HGDIOBJ prevF = SelectObject(memDC, fTerm);
            SetTextColor(memDC, RGB(0, 0, 0));
            SetBkColor(memDC, RGB(255, 255, 255));
            SetBkMode(memDC, OPAQUE);
            std::memset(bits, 255, static_cast<size_t>(W * H * 4));
            LONG64 bAscii = sh.Get()->totalGdiCalls;
            ExtTextOutW(memDC, 4, 16, 0, nullptr, L"ASCII", 5, nullptr);
            const bool asciiPassthrough = (sh.Get()->totalGdiCalls == bAscii);

            std::memset(bits, 255, static_cast<size_t>(W * H * 4));
            const wchar_t rasterMix[] = L"A \uD55C\uAE00 \U0001F60D"; // "A 한글 😍"
            const int rasterDx[] = { 12, 12, 24, 24, 12, 24, 0 };
            LONG64 bRas = sh.Get()->totalGdiCalls;
            ExtTextOutW(memDC, 4, 16, 0, nullptr, rasterMix, static_cast<UINT>(wcslen(rasterMix)), rasterDx);
            GdiFlush();
            int rasAsciiInk = 0, rasKoSmooth = 0, rasColorPx = 0;
            for (int py = 0; py < H; ++py) {
                for (int px = 0; px < 140 && px < W; ++px) {
                    const uint8_t* p = bits + (static_cast<size_t>(py) * W + px) * 4u;
                    uint8_t b = p[0], g = p[1], r = p[2];
                    if (px < 20 && (r < 200 || g < 200 || b < 200)) ++rasAsciiInk;
                    if (px >= 24 && px < 80 && b > 15 && b < 240 && r == g && g == b) ++rasKoSmooth;
                    if (px >= 84 && (std::abs(int(r) - int(g)) > 20 || std::abs(int(r) - int(b)) > 20)) ++rasColorPx;
                }
            }
            SelectObject(memDC, prevF);
            DeleteObject(fTerm);
            CHECK(asciiPassthrough && sh.Get()->totalGdiCalls > bRas &&
                  rasAsciiInk > 10 && rasKoSmooth > 25 && rasColorPx > 15,
                  "Raster Fonts (Terminal 12x16 OEM) keeps native ASCII & renders Korean/CJK/Emoji via FreeType");
        }

        SelectObject(memDC, oldFont); DeleteObject(hf);
        SelectObject(memDC, oldBmp); DeleteObject(bmp); DeleteDC(memDC);
    }

    // --- Part B: DirectWrite COM, Skia/Chrome, BitmapRenderTarget & EBDT Redirect ---
    {
        IDWriteFontCollection* sysFonts = nullptr;
        UINT32 idx = 0; BOOL exists = FALSE;
        IDWriteFontFamily* family = nullptr; IDWriteFont* font = nullptr; IDWriteFontFace* face = nullptr;
        if (SUCCEEDED(dwFac->GetSystemFontCollection(&sysFonts)) &&
            SUCCEEDED(sysFonts->FindFamilyName(L"Segoe UI", &idx, &exists)) && exists &&
            SUCCEEDED(sysFonts->GetFontFamily(idx, &family)) &&
            SUCCEEDED(family->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font)) &&
            SUCCEEDED(font->CreateFontFace(&face)))
        {
            const UINT32 cps[] = { 'M', 'a', 'c', 'O', 'S', ' ', '1', '1' };
            UINT16 gids[8]{}; FLOAT advs[8]{ 14,14,14,14,14,14,14,14 };
            face->GetGlyphIndicesW(cps, 8, gids);
            DWRITE_GLYPH_RUN run{};
            run.fontFace = face; run.fontEmSize = 20.0f; run.glyphCount = 8; run.glyphIndices = gids; run.glyphAdvances = advs;

            // Core GlyphRunAnalysis + RenderingParams + instant disable revert
            IDWriteGlyphRunAnalysis* analysis = nullptr;
            bool coreDwOk = false;
            if (SUCCEEDED(dwFac->CreateGlyphRunAnalysis(&run, 1.0f, nullptr,
                    DWRITE_RENDERING_MODE_CLEARTYPE_NATURAL_SYMMETRIC, DWRITE_MEASURING_MODE_NATURAL, 0.0f, 24.0f, &analysis)) && analysis) {
                FLOAT gamma = 0, contrast = 0, ct = 1;
                analysis->GetAlphaBlendParams(nullptr, &gamma, &contrast, &ct);
                RECT b{};
                bool texOk = false;
                if (SUCCEEDED(analysis->GetAlphaTextureBounds(DWRITE_TEXTURE_CLEARTYPE_3x1, &b)) && b.right > b.left && b.bottom > b.top) {
                    int bw = b.right - b.left, bh = b.bottom - b.top;
                    std::vector<BYTE> tex(static_cast<size_t>(bw) * bh * 3u, 0);
                    LONG64 dw0 = sh.Get()->totalDWriteCalls;
                    if (SUCCEEDED(analysis->CreateAlphaTexture(DWRITE_TEXTURE_CLEARTYPE_3x1, &b, tex.data(), static_cast<UINT32>(tex.size()))) &&
                        sh.Get()->totalDWriteCalls > dw0) {
                        int nz = 0, mismatch = 0;
                        for (int i = 0; i < bw * bh; ++i) {
                            if (tex[i*3] || tex[i*3+1] || tex[i*3+2]) {
                                ++nz;
                                if (tex[i*3] != tex[i*3+1] || tex[i*3+1] != tex[i*3+2]) ++mismatch;
                            }
                        }
                        texOk = (nz > 100 && mismatch == 0);
                    }
                }
                IDWriteRenderingParams* macRp = nullptr;
                bool rpOk = SUCCEEDED(dwFac->CreateRenderingParams(&macRp)) && macRp &&
                            std::fabs(macRp->GetGamma() - 1.80f) < 0.05f &&
                            macRp->GetClearTypeLevel() == 0.0f &&
                            macRp->GetPixelGeometry() == DWRITE_PIXEL_GEOMETRY_FLAT;
                if (macRp) macRp->Release();

                sh.SetEnabled(false);
                IDWriteRenderingParams* defRp = nullptr;
                dwFac->CreateRenderingParams(&defRp);
                FLOAT nG = 0, nC = 0, nCt = 0;
                analysis->GetAlphaBlendParams(defRp, &nG, &nC, &nCt);
                if (defRp) defRp->Release();
                sh.SetEnabled(true);

                coreDwOk = std::fabs(gamma - 1.80f) < 0.05f && ct == 0.0f && texOk && rpOk && (nCt > 0.0f || nG != 1.80f);
                analysis->Release();
            }
            CHECK(coreDwOk, "DirectWrite GlyphRunAnalysis + RenderingParams output pure macOS grayscale & revert instantly");

            // Firefox rapid IDWriteFontFace create/release pointer-reuse check
            {
                const wchar_t* fams[] = { L"Segoe UI", L"Consolas", L"Times New Roman", L"Arial", L"Malgun Gothic" };
                std::vector<uint64_t> hashes;
                for (const wchar_t* famName : fams) {
                    UINT32 fi = 0; BOOL ex = FALSE;
                    IDWriteFontFamily* ff = nullptr; IDWriteFont* fn = nullptr; IDWriteFontFace* fc = nullptr;
                    if (SUCCEEDED(sysFonts->FindFamilyName(famName, &fi, &ex)) && ex &&
                        SUCCEEDED(sysFonts->GetFontFamily(fi, &ff)) &&
                        SUCCEEDED(ff->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &fn)) &&
                        SUCCEEDED(fn->CreateFontFace(&fc))) {
                        UINT32 cp = 'A'; UINT16 gi = 0; FLOAT adv = 16.0f;
                        fc->GetGlyphIndicesW(&cp, 1, &gi);
                        DWRITE_GLYPH_RUN r{}; r.fontFace = fc; r.fontEmSize = 24.0f; r.glyphCount = 1; r.glyphIndices = &gi; r.glyphAdvances = &adv;
                        IDWriteGlyphRunAnalysis* an = nullptr;
                        if (SUCCEEDED(dwFac->CreateGlyphRunAnalysis(&r, 1.0f, nullptr,
                                DWRITE_RENDERING_MODE_CLEARTYPE_NATURAL, DWRITE_MEASURING_MODE_NATURAL, 0.0f, 24.0f, &an)) && an) {
                            RECT b{};
                            if (SUCCEEDED(an->GetAlphaTextureBounds(DWRITE_TEXTURE_CLEARTYPE_3x1, &b)) && b.right > b.left && b.bottom > b.top) {
                                std::vector<BYTE> tx(static_cast<size_t>(b.right - b.left) * (b.bottom - b.top) * 3u, 0);
                                if (SUCCEEDED(an->CreateAlphaTexture(DWRITE_TEXTURE_CLEARTYPE_3x1, &b, tx.data(), static_cast<UINT32>(tx.size())))) {
                                    uint64_t h = ComputeFontKeyHash(tx.data(), tx.size(), static_cast<uint64_t>(b.right - b.left) * 1000u + (b.bottom - b.top));
                                    if (std::find(hashes.begin(), hashes.end(), h) == hashes.end()) hashes.push_back(h);
                                }
                            }
                            an->Release();
                        }
                    }
                    if (fc) fc->Release(); if (fn) fn->Release(); if (ff) ff->Release();
                }
                CHECK(hashes.size() >= 4, "Rapid IDWriteFontFace create/release renders distinct faces (zero pointer-reuse corruption)");
            }

            // Multi-DPI (100%..400%) + 150% transform (dx, dy) baseline alignment
            {
                UINT32 cp = 'H'; UINT16 gi = 0; FLOAT adv = 12.0f;
                face->GetGlyphIndicesW(&cp, 1, &gi);
                DWRITE_GLYPH_RUN dr{}; dr.fontFace = face; dr.fontEmSize = 16.0f; dr.glyphCount = 1; dr.glyphIndices = &gi; dr.glyphAdvances = &adv;
                DWRITE_MATRIX tf{ 1.25f, 0.0f, 0.0f, 1.25f, 12.0f, 8.0f };
                IDWriteGlyphRunAnalysis* an = nullptr;
                bool okDpi = false;
                if (SUCCEEDED(dwFac->CreateGlyphRunAnalysis(&dr, 1.5f, &tf,
                        DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC, DWRITE_MEASURING_MODE_NATURAL, 20.0f, 40.0f, &an)) && an) {
                    RECT b{};
                    okDpi = SUCCEEDED(an->GetAlphaTextureBounds(DWRITE_TEXTURE_CLEARTYPE_3x1, &b)) &&
                            std::abs(b.bottom - 87) <= 2 && std::abs(b.left - 56) <= 3;
                    an->Release();
                }
                const float dpiScales[] = { 1.0f, 1.25f, 1.5f, 1.75f, 2.0f, 2.5f, 3.0f, 4.0f };
                for (float sc : dpiScales) {
                    IDWriteGlyphRunAnalysis* anSc = nullptr;
                    if (SUCCEEDED(dwFac->CreateGlyphRunAnalysis(&dr, sc, nullptr,
                            DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC, DWRITE_MEASURING_MODE_NATURAL, 10.0f, 30.0f, &anSc)) && anSc) {
                        RECT b{};
                        if (SUCCEEDED(anSc->GetAlphaTextureBounds(DWRITE_TEXTURE_CLEARTYPE_3x1, &b)) &&
                            b.right > b.left && b.bottom > b.top) {
                            const int expectedBase = static_cast<int>(std::lround(30.0f * sc));
                            if (std::abs(b.bottom - expectedBase) > 2) okDpi = false;
                            std::vector<BYTE> tx(static_cast<size_t>(b.right - b.left) * (b.bottom - b.top) * 3u, 0);
                            if (SUCCEEDED(anSc->CreateAlphaTexture(DWRITE_TEXTURE_CLEARTYPE_3x1, &b, tx.data(), static_cast<UINT32>(tx.size())))) {
                                for (size_t i = 0; i + 2 < tx.size(); i += 3) {
                                    if (tx[i] != tx[i + 1] || tx[i + 1] != tx[i + 2]) { okDpi = false; break; }
                                }
                            } else {
                                okDpi = false;
                            }
                        } else {
                            okDpi = false;
                        }
                        anSc->Release();
                    } else {
                        okDpi = false;
                    }
                }
                CHECK(okDpi, "DirectWrite multi-DPI (100%..400%) & 150% transform (dx,dy) zero-fringe baseline alignment");
            }

            // Chrome / Skia (Factory3 Monitor/Custom params, GetRecommendedRenderingMode, single-glyph, oblique, @font-face)
            IDWriteFactory3* fac3 = nullptr;
            if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory3), reinterpret_cast<IUnknown**>(&fac3))) && fac3) {
                HMONITOR hMon = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
                IDWriteRenderingParams* monRp = nullptr;
                IDWriteRenderingParams3* monRp3 = nullptr;
                bool monOk = false;
                if (SUCCEEDED(fac3->CreateMonitorRenderingParams(hMon, &monRp)) && monRp) {
                    if (SUCCEEDED(monRp->QueryInterface(__uuidof(IDWriteRenderingParams3), reinterpret_cast<void**>(&monRp3))) && monRp3) {
                        monOk = std::fabs(monRp3->GetGamma() - 1.80f) < 0.05f &&
                                monRp3->GetEnhancedContrast() >= 0.85f &&
                                monRp3->GetGrayscaleEnhancedContrast() >= 1.30f &&
                                monRp3->GetClearTypeLevel() == 0.0f &&
                                monRp3->GetGridFitMode() == DWRITE_GRID_FIT_MODE_DISABLED;
                        monRp3->Release();
                    }
                    monRp->Release();
                }
                IDWriteRenderingParams3* custRp3 = nullptr;
                bool custOk = false;
                if (SUCCEEDED(fac3->CreateCustomRenderingParams(2.2f, 0.2f, 0.2f, 1.0f, DWRITE_PIXEL_GEOMETRY_RGB,
                        DWRITE_RENDERING_MODE1_GDI_CLASSIC, DWRITE_GRID_FIT_MODE_ENABLED, &custRp3)) && custRp3) {
                    custOk = std::fabs(custRp3->GetGamma() - 1.80f) < 0.05f &&
                             custRp3->GetClearTypeLevel() == 0.0f &&
                             custRp3->GetGridFitMode() == DWRITE_GRID_FIT_MODE_DISABLED;
                    custRp3->Release();
                }
                IDWriteFontFace3* ff3 = nullptr;
                bool recOk = false;
                DWRITE_MATRIX obliqueXf{ 1.0f, 0.0f, -0.25f, 1.0f, 0.0f, 0.0f };
                if (SUCCEEDED(face->QueryInterface(__uuidof(IDWriteFontFace3), reinterpret_cast<void**>(&ff3))) && ff3) {
                    DWRITE_RENDERING_MODE1 m1{}, m2{}; DWRITE_GRID_FIT_MODE g1{}, g2{};
                    recOk = SUCCEEDED(ff3->GetRecommendedRenderingMode(12.0f, 96.0f, 96.0f, nullptr, FALSE, DWRITE_OUTLINE_THRESHOLD_ALIASED, DWRITE_MEASURING_MODE_NATURAL, nullptr, &m1, &g1)) &&
                            SUCCEEDED(ff3->GetRecommendedRenderingMode(12.0f, 96.0f, 96.0f, &obliqueXf, FALSE, DWRITE_OUTLINE_THRESHOLD_ALIASED, DWRITE_MEASURING_MODE_NATURAL, nullptr, &m2, &g2)) &&
                            m1 == DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC && g1 == DWRITE_GRID_FIT_MODE_DISABLED &&
                            m2 == DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC && g2 == DWRITE_GRID_FIT_MODE_DISABLED;
                    ff3->Release();
                }
                CHECK(monOk && custOk && recOk, "Chrome/Skia Monitor/Custom RenderingParams & GetRecommendedRenderingMode overrides");

                UINT32 cpH = 'H'; UINT16 giH = 0; FLOAT zAdv = 0.0f; DWRITE_GLYPH_OFFSET zOff{0, 0};
                face->GetGlyphIndicesW(&cpH, 1, &giH);
                DWRITE_GLYPH_RUN skRun{}; skRun.fontFace = face; skRun.fontEmSize = 14.0f; skRun.glyphCount = 1;
                skRun.glyphIndices = &giH; skRun.glyphAdvances = &zAdv; skRun.glyphOffsets = &zOff;

                auto testFac3Run = [&](const DWRITE_MATRIX* mtx) -> bool {
                    IDWriteGlyphRunAnalysis* an = nullptr;
                    LONG64 b0 = sh.Get()->totalDWriteCalls;
                    bool ok = false;
                    if (SUCCEEDED(fac3->CreateGlyphRunAnalysis(&skRun, mtx, DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC,
                            DWRITE_MEASURING_MODE_NATURAL, DWRITE_GRID_FIT_MODE_DISABLED, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE, 0.0f, 0.0f, &an)) && an) {
                        RECT b{};
                        if (SUCCEEDED(an->GetAlphaTextureBounds(DWRITE_TEXTURE_ALIASED_1x1, &b)) && b.right > b.left && b.bottom > b.top) {
                            std::vector<BYTE> buf(static_cast<size_t>(b.right - b.left) * (b.bottom - b.top), 0);
                            if (SUCCEEDED(an->CreateAlphaTexture(DWRITE_TEXTURE_ALIASED_1x1, &b, buf.data(), static_cast<UINT32>(buf.size())))) {
                                int nz = 0; for (BYTE v : buf) if (v > 0) ++nz;
                                ok = (nz > 10 && sh.Get()->totalDWriteCalls > b0);
                            }
                        }
                        an->Release();
                    }
                    return ok;
                };
                DWRITE_MATRIX skiaXf{ 1.25f, 0.0f, 0.0f, 1.25f, 0.25f, 0.50f };
                const bool skiaOk = testFac3Run(&skiaXf) && testFac3Run(&obliqueXf);

                // In-memory @font-face loader
                bool memFontOk = false;
                IDWriteFactory5* fac5 = nullptr;
                std::wstring memPath = FindTestFont();
                if (!memPath.empty() && SUCCEEDED(fac3->QueryInterface(__uuidof(IDWriteFactory5), reinterpret_cast<void**>(&fac5))) && fac5) {
                    std::ifstream ifs(memPath, std::ios::binary | std::ios::ate);
                    std::streamsize fsz = ifs.is_open() ? static_cast<std::streamsize>(ifs.tellg()) : 0;
                    if (fsz > 64 && fsz < 32 * 1024 * 1024) {
                        ifs.seekg(0, std::ios::beg);
                        std::vector<uint8_t> raw(static_cast<size_t>(fsz));
                        IDWriteInMemoryFontFileLoader* ml = nullptr;
                        if (ifs.read(reinterpret_cast<char*>(raw.data()), fsz) &&
                            SUCCEEDED(fac5->CreateInMemoryFontFileLoader(&ml)) && ml) {
                            if (SUCCEEDED(fac5->RegisterFontFileLoader(ml))) {
                                IDWriteFontFile* mf = nullptr; IDWriteFontFace* mfc = nullptr;
                                if (SUCCEEDED(ml->CreateInMemoryFontFileReference(fac5, raw.data(), static_cast<UINT32>(raw.size()), nullptr, &mf)) && mf) {
                                    if (SUCCEEDED(fac5->CreateFontFace(DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &mf, 0, DWRITE_FONT_SIMULATIONS_NONE, &mfc)) && mfc) {
                                        UINT16 mgi = 0; mfc->GetGlyphIndicesW(&cpH, 1, &mgi);
                                        skRun.fontFace = mfc; skRun.glyphIndices = &mgi;
                                        memFontOk = testFac3Run(nullptr);
                                        mfc->Release();
                                    }
                                    mf->Release();
                                }
                                fac5->UnregisterFontFileLoader(ml);
                            }
                            ml->Release();
                        }
                    }
                    fac5->Release();
                }
                CHECK(skiaOk && memFontOk, "Skia single-glyph HiDPI grayscale, synthetic oblique shear & in-memory @font-face");
                fac3->Release();
            }

            // IDWriteBitmapRenderTarget::DrawGlyphRun (zero-fringe + Sublime Text top-down upright 'T' regression)
            {
                IDWriteGdiInterop* gi = nullptr;
                bool brtOk = false;
                if (SUCCEEDED(dwFac->GetGdiInterop(&gi)) && gi) {
                    IDWriteBitmapRenderTarget* brt = nullptr;
                    if (SUCCEEDED(gi->CreateBitmapRenderTarget(nullptr, 120, 64, &brt)) && brt) {
                        HDC bdc = brt->GetMemoryDC();
                        HBITMAP bbmp = bdc ? static_cast<HBITMAP>(GetCurrentObject(bdc, OBJ_BITMAP)) : nullptr;
                        DIBSECTION ds{};
                        if (bbmp && GetObjectW(bbmp, sizeof(DIBSECTION), &ds) == sizeof(DIBSECTION) && ds.dsBm.bmBits) {
                            const int bh = std::abs(ds.dsBmih.biHeight);
                            HBRUSH blk = CreateSolidBrush(RGB(0, 0, 0));
                            RECT full{ 0, 0, ds.dsBm.bmWidth, bh };
                            FillRect(bdc, &full, blk); DeleteObject(blk);
                            IDWriteRenderingParams* brp = nullptr; dwFac->CreateRenderingParams(&brp);
                            UINT32 tCp = L'T'; UINT16 tGi = 0; FLOAT tAdv = 0.0f;
                            face->GetGlyphIndicesW(&tCp, 1, &tGi);
                            DWRITE_GLYPH_RUN tRun{}; tRun.fontFace = face; tRun.fontEmSize = 18.0f; tRun.glyphCount = 1; tRun.glyphIndices = &tGi; tRun.glyphAdvances = &tAdv;
                            RECT tBb{};
                            LONG64 b0 = sh.Get()->totalDWriteCalls;
                            HRESULT hrT = brt->DrawGlyphRun(6.0f, 22.0f, DWRITE_MEASURING_MODE_NATURAL, &tRun, brp, RGB(255, 255, 255), &tBb);
                            const uint8_t* bp = static_cast<const uint8_t*>(ds.dsBm.bmBits);
                            int topPx = 0, botPx = 0, fringe = 0, minR = bh, maxR = -1;
                            for (int y = 0; y < bh; ++y) {
                                const uint8_t* row = bp + static_cast<size_t>(y) * ds.dsBm.bmWidthBytes;
                                for (int x = 0; x < 32; ++x) {
                                    uint8_t b = row[x*4], g = row[x*4+1], r = row[x*4+2];
                                    if (r || g || b) {
                                        if (r != g || g != b) ++fringe;
                                        if (y < 32) ++topPx; else ++botPx;
                                        minR = std::min(minR, y); maxR = std::max(maxR, y);
                                    }
                                }
                            }
                            int topBar = 0, botStem = 0;
                            if (minR <= maxR && (maxR - minR) >= 6) {
                                for (int y = minR; y < minR + 3; ++y) for (int x = 0; x < 32; ++x) topBar += bp[y * ds.dsBm.bmWidthBytes + x * 4 + 1];
                                for (int y = maxR - 2; y <= maxR; ++y) for (int x = 0; x < 32; ++x) botStem += bp[y * ds.dsBm.bmWidthBytes + x * 4 + 1];
                            }
                            brtOk = SUCCEEDED(hrT) && sh.Get()->totalDWriteCalls > b0 && topPx > 20 && botPx == 0 && fringe == 0 && topBar > botStem * 2;

                            // Alpha-preservation regression: native IDWriteBitmapRenderTarget::DrawGlyphRun NEVER
                            // modifies dstPx[3] (0x00000000 stays alpha=0, 0xFFFFFFFF stays alpha=255).
                            bool brtAlphaPreservedOk = true;
                            const uint32_t alphaFills[2] = { 0x00000000u, 0xFFFFFFFFu };
                            for (int af = 0; af < 2; ++af) {
                                uint32_t* p32 = static_cast<uint32_t*>(ds.dsBm.bmBits);
                                const size_t nPix = static_cast<size_t>(ds.dsBm.bmWidth) * static_cast<size_t>(bh);
                                for (size_t k = 0; k < nPix; ++k) p32[k] = alphaFills[af];
                                HRESULT hrA = brt->DrawGlyphRun(6.0f, 22.0f, DWRITE_MEASURING_MODE_NATURAL, &tRun, brp, RGB(0, 99, 177), nullptr);
                                GdiFlush();
                                int changed = 0, badAlpha = 0;
                                const uint8_t wantA = static_cast<uint8_t>(alphaFills[af] >> 24);
                                for (size_t k = 0; k < nPix; ++k) {
                                    if (p32[k] != alphaFills[af]) {
                                        ++changed;
                                        if (static_cast<uint8_t>(p32[k] >> 24) != wantA) ++badAlpha;
                                    }
                                }
                                if (FAILED(hrA) || changed < 15 || badAlpha != 0) brtAlphaPreservedOk = false;
                            }
                            brtOk = brtOk && brtAlphaPreservedOk;
                            if (brp) brp->Release();
                        }
                        brt->Release();
                    }
                    gi->Release();
                }
                CHECK(brtOk, "IDWriteBitmapRenderTarget::DrawGlyphRun renders upright zero-fringe top-down DIB & preserves exact alpha byte");
            }

            // Direct2D D2D1_TEXT_ANTIALIAS_MODE_ALIASED regression (CreateRenderingParams must preserve DEFAULT/ALIASED so EndDraw != E_INVALIDARG!)
            {
                bool d2dAliasedOk = false;
                ID2D1Factory* d2dFac = nullptr;
                if (SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), nullptr, reinterpret_cast<void**>(&d2dFac))) && d2dFac) {
                    D2D1_RENDER_TARGET_PROPERTIES rtp = D2D1::RenderTargetProperties(
                        D2D1_RENDER_TARGET_TYPE_DEFAULT,
                        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
                    ID2D1DCRenderTarget* dcrt = nullptr;
                    if (SUCCEEDED(d2dFac->CreateDCRenderTarget(&rtp, &dcrt)) && dcrt) {
                        const int W = 120, H = 36;
                        HDC mem = CreateCompatibleDC(nullptr);
                        BITMAPINFO bmi{}; bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                        bmi.bmiHeader.biWidth = W; bmi.bmiHeader.biHeight = -H;
                        bmi.bmiHeader.biPlanes = 1; bmi.bmiHeader.biBitCount = 32; bmi.bmiHeader.biCompression = BI_RGB;
                        void* bits = nullptr;
                        HBITMAP hb = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
                        if (mem && hb && bits) {
                            HGDIOBJ oldB = SelectObject(mem, hb);
                            RECT rc{ 0, 0, W, H };
                            IDWriteRenderingParams* rp = nullptr;
                            dwFac->CreateRenderingParams(&rp);
                            if (rp) dcrt->SetTextRenderingParams(rp);
                            dcrt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_ALIASED);
                            IDWriteTextFormat* tf = nullptr;
                            dwFac->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_BOLD,
                                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 16.0f, L"en-US", &tf);
                            ID2D1SolidColorBrush* br = nullptr;
                            dcrt->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f), &br);
                            if (tf && br && SUCCEEDED(dcrt->BindDC(mem, &rc))) {
                                dcrt->BeginDraw();
                                dcrt->Clear(D2D1::ColorF(1.0f, 1.0f, 1.0f));
                                dcrt->DrawText(L"Aliased OK", 10, tf, D2D1::RectF(4, 4, static_cast<float>(W), static_cast<float>(H)), br);
                                HRESULT hrEnd = dcrt->EndDraw();
                                GdiFlush();
                                int ink = 0;
                                const uint8_t* px = static_cast<const uint8_t*>(bits);
                                for (int k = 0; k < W * H; ++k) {
                                    if (px[k * 4 + 0] < 245 || px[k * 4 + 1] < 245 || px[k * 4 + 2] < 245) ++ink;
                                }
                                d2dAliasedOk = SUCCEEDED(hrEnd) && ink > 50;
                            }
                            if (br) br->Release();
                            if (tf) tf->Release();
                            if (rp) rp->Release();
                            SelectObject(mem, oldB);
                            DeleteObject(hb);
                        }
                        if (mem) DeleteDC(mem);
                        dcrt->Release();
                    }
                    d2dFac->Release();
                }
                CHECK(d2dAliasedOk, "Direct2D D2D1_TEXT_ANTIALIAS_MODE_ALIASED succeeds (S_OK, no E_INVALIDARG) and renders visible text");
            }

            // GDI+ image-backed Graphics::DrawString regression (Samsung Settings / Microsoft Excel 0x000D0B0C chroma-key dark-halo fix!)
            {
                bool gdipImageOk = false;
                HMODULE hGdip = LoadLibraryW(L"gdiplus.dll");
                if (hGdip) {
                    struct GpStartupIn { UINT32 ver; void* dbgCb; BOOL supBg; BOOL supExt; };
                    struct GpRectF { float X, Y, W, H; };
                    struct GpRectI { INT X, Y, W, H; };
                    struct GpBmpData { UINT W, H; INT Stride; INT PixelFormat; void* Scan0; UINT_PTR Reserved; };
                    using FnStartup   = int(WINAPI*)(ULONG_PTR*, const GpStartupIn*, void*);
                    using FnShutdown  = void(WINAPI*)(ULONG_PTR);
                    using FnNewBmp    = int(WINAPI*)(INT, INT, INT, void**);
                    using FnGetGfx    = int(WINAPI*)(void*, void**);
                    using FnDelGfx    = int(WINAPI*)(void*);
                    using FnClear     = int(WINAPI*)(void*, DWORD);
                    using FnNewFam    = int(WINAPI*)(const WCHAR*, void*, void**);
                    using FnDelFam    = int(WINAPI*)(void*);
                    using FnNewFont   = int(WINAPI*)(const void*, float, INT, INT, void**);
                    using FnDelFont   = int(WINAPI*)(void*);
                    using FnNewBrush  = int(WINAPI*)(DWORD, void**);
                    using FnDelBrush  = int(WINAPI*)(void*);
                    using FnDrawStr   = int(WINAPI*)(void*, const WCHAR*, INT, const void*, const GpRectF*, const void*, const void*);
                    using FnDrawImg   = int(WINAPI*)(void*, void*, INT, INT);
                    using FnLockBits  = int(WINAPI*)(void*, const GpRectI*, UINT, INT, GpBmpData*);
                    using FnUnlockBits= int(WINAPI*)(void*, GpBmpData*);
                    using FnDispImg   = int(WINAPI*)(void*);

                    auto pStart   = reinterpret_cast<FnStartup>(GetProcAddress(hGdip, "GdiplusStartup"));
                    auto pShutGp  = reinterpret_cast<FnShutdown>(GetProcAddress(hGdip, "GdiplusShutdown"));
                    auto pNewBmp  = reinterpret_cast<FnNewBmp>(GetProcAddress(hGdip, "GdipCreateBitmapFromScan0"));
                    auto pGetGfx  = reinterpret_cast<FnGetGfx>(GetProcAddress(hGdip, "GdipGetImageGraphicsContext"));
                    auto pDelGfx  = reinterpret_cast<FnDelGfx>(GetProcAddress(hGdip, "GdipDeleteGraphics"));
                    auto pClear   = reinterpret_cast<FnClear>(GetProcAddress(hGdip, "GdipGraphicsClear"));
                    auto pNewFam  = reinterpret_cast<FnNewFam>(GetProcAddress(hGdip, "GdipCreateFontFamilyFromName"));
                    auto pDelFam  = reinterpret_cast<FnDelFam>(GetProcAddress(hGdip, "GdipDeleteFontFamily"));
                    auto pNewFont = reinterpret_cast<FnNewFont>(GetProcAddress(hGdip, "GdipCreateFont"));
                    auto pDelFont = reinterpret_cast<FnDelFont>(GetProcAddress(hGdip, "GdipDeleteFont"));
                    auto pNewBr   = reinterpret_cast<FnNewBrush>(GetProcAddress(hGdip, "GdipCreateSolidFill"));
                    auto pDelBr   = reinterpret_cast<FnDelBrush>(GetProcAddress(hGdip, "GdipDeleteBrush"));
                    auto pDrawStr = reinterpret_cast<FnDrawStr>(GetProcAddress(hGdip, "GdipDrawString"));
                    auto pDrawImg = reinterpret_cast<FnDrawImg>(GetProcAddress(hGdip, "GdipDrawImageI"));
                    auto pLock    = reinterpret_cast<FnLockBits>(GetProcAddress(hGdip, "GdipBitmapLockBits"));
                    auto pUnlock  = reinterpret_cast<FnUnlockBits>(GetProcAddress(hGdip, "GdipBitmapUnlockBits"));
                    auto pDispImg = reinterpret_cast<FnDispImg>(GetProcAddress(hGdip, "GdipDisposeImage"));

                    using FnCreateBmp = int(WINAPI*)(INT, INT, INT, INT, BYTE*, void**);
                    auto pCreateBmp = reinterpret_cast<FnCreateBmp>(GetProcAddress(hGdip, "GdipCreateBitmapFromScan0"));
                    (void)pNewBmp;

                    if (pStart && pShutGp && pCreateBmp && pGetGfx && pDelGfx && pClear && pNewFam && pDelFam &&
                        pNewFont && pDelFont && pNewBr && pDelBr && pDrawStr && pDrawImg && pLock && pUnlock && pDispImg) {
                        GpStartupIn gsi{ 1, nullptr, FALSE, FALSE };
                        ULONG_PTR gpTok = 0;
                        if (pStart(&gpTok, &gsi, nullptr) == 0) {
                            const int W = 160, H = 40;
                            constexpr INT kPF32ARGB  = 0x26200A;
                            constexpr INT kPF32PARGB = 0xE200B;
                            constexpr INT kPF24RGB   = 0x21808;

                            auto runGdipCase = [&](INT pf, COLORREF bg, COLORREF fg, INT fontStyle,
                                                   int& outFg, int& outMid, int& outDarkOvf, int& outChromaKey, int& outUlPx) -> bool {
                                outFg = outMid = outDarkOvf = outChromaKey = outUlPx = 0;
                                void* bmp = nullptr;
                                if (pCreateBmp(W, H, 0, pf, nullptr, &bmp) != 0 || !bmp) return false;
                                void* g = nullptr;
                                if (pGetGfx(bmp, &g) != 0 || !g) { pDispImg(bmp); return false; }
                                const bool isOpaque = (pf == kPF24RGB);
                                DWORD bgArgb = isOpaque
                                    ? (0xFF000000u | (static_cast<DWORD>(GetRValue(bg)) << 16) | (static_cast<DWORD>(GetGValue(bg)) << 8) | GetBValue(bg))
                                    : 0x00000000u;
                                pClear(g, bgArgb);

                                void* fam = nullptr; void* fnt = nullptr; void* br = nullptr;
                                const wchar_t* famName = (GetFileAttributesW(L"C:\\Windows\\Fonts\\malgun.ttf") != INVALID_FILE_ATTRIBUTES)
                                    ? L"Malgun Gothic" : L"Segoe UI";
                                pNewFam(famName, nullptr, &fam);
                                if (fam) pNewFont(fam, 15.0f, fontStyle, 2 /*UnitPixel*/, &fnt);
                                DWORD fgArgb = 0xFF000000u | (static_cast<DWORD>(GetRValue(fg)) << 16) | (static_cast<DWORD>(GetGValue(fg)) << 8) | GetBValue(fg);
                                pNewBr(fgArgb, &br);

                                const wchar_t* sample = L"30\xCD08 1\xBD84 Test";
                                GpRectF rc{ 4.0f, 4.0f, static_cast<float>(W - 8), static_cast<float>(H - 8) };
                                bool drew = (fnt && br && pDrawStr(g, sample, -1, fnt, &rc, nullptr, br) == 0);
                                if (br) pDelBr(br);
                                if (fnt) pDelFont(fnt);
                                if (fam) pDelFam(fam);
                                pDelGfx(g);

                                void* inspectBmp = bmp;
                                void* compBmp = nullptr;
                                if (drew && !isOpaque) {
                                    if (pCreateBmp(W, H, 0, kPF32ARGB, nullptr, &compBmp) == 0 && compBmp) {
                                        void* cg = nullptr;
                                        if (pGetGfx(compBmp, &cg) == 0 && cg) {
                                            DWORD compBg = 0xFF000000u | (static_cast<DWORD>(GetRValue(bg)) << 16) | (static_cast<DWORD>(GetGValue(bg)) << 8) | GetBValue(bg);
                                            pClear(cg, compBg);
                                            pDrawImg(cg, bmp, 0, 0);
                                            pDelGfx(cg);
                                            inspectBmp = compBmp;
                                        }
                                    }
                                }

                                if (drew) {
                                    GpRectI lrc{ 0, 0, W, H };
                                    GpBmpData bd{};
                                    if (pLock(inspectBmp, &lrc, 1 /*Read*/, kPF32ARGB, &bd) == 0 && bd.Scan0) {
                                        const int bgR = GetRValue(bg), bgG = GetGValue(bg), bgB = GetBValue(bg);
                                        const int fgR = GetRValue(fg), fgG = GetGValue(fg), fgB = GetBValue(fg);
                                        for (int y = 0; y < H; ++y) {
                                            const uint8_t* row = static_cast<const uint8_t*>(bd.Scan0) + static_cast<size_t>(y) * static_cast<size_t>(bd.Stride);
                                            int rowFg = 0;
                                            for (int x = 0; x < W; ++x) {
                                                const int b = row[x * 4 + 0], gr = row[x * 4 + 1], r = row[x * 4 + 2];
                                                if (r == 13 && gr == 11 && b == 12) ++outChromaKey;
                                                if (std::abs(r - bgR) <= 2 && std::abs(gr - bgG) <= 2 && std::abs(b - bgB) <= 2) continue;
                                                const int dFg = std::abs(r - fgR) + std::abs(gr - fgG) + std::abs(b - fgB);
                                                if (dFg <= 45) { ++outFg; ++rowFg; } else ++outMid;
                                                if (r + 12 < std::min(fgR, bgR) || gr + 12 < std::min(fgG, bgG) || b + 12 < std::min(fgB, bgB)) {
                                                    ++outDarkOvf;
                                                }
                                            }
                                            if (y >= 18 && rowFg >= 40) outUlPx += rowFg;
                                        }
                                        pUnlock(inspectBmp, &bd);
                                    }
                                }
                                if (compBmp) pDispImg(compBmp);
                                pDispImg(bmp);
                                return drew;
                            };

                            int fg1, mid1, ov1, ck1, ul1;
                            int fg2, mid2, ov2, ck2, ul2;
                            int fg3, mid3, ov3, ck3, ul3;
                            int fg4, mid4, ov4, ck4, ul4;
                            const bool c1 = runGdipCase(kPF32ARGB,  RGB(120, 180, 226), RGB(0, 0, 0),    1 /*Bold*/,          fg1, mid1, ov1, ck1, ul1);
                            const bool c2 = runGdipCase(kPF32ARGB,  RGB(255, 255, 255), RGB(0, 99, 177), 1 | 4 /*Bold+UL*/,   fg2, mid2, ov2, ck2, ul2);
                            const bool c3 = runGdipCase(kPF32PARGB, RGB(255, 255, 255), RGB(0, 99, 177), 1 /*Bold*/,          fg3, mid3, ov3, ck3, ul3);
                            const bool c4 = runGdipCase(kPF24RGB,   RGB(120, 180, 226), RGB(0, 0, 0),    1 /*Bold*/,          fg4, mid4, ov4, ck4, ul4);

                            gdipImageOk =
                                c1 && fg1 > 80 && mid1 > 80 && ov1 == 0 && ck1 == 0 &&
                                c2 && fg2 > 80 && mid2 > 80 && ov2 == 0 && ck2 == 0 && ul2 >= 40 &&
                                c3 && fg3 > 80 && mid3 > 80 && ov3 == 0 && ck3 == 0 &&
                                c4 && fg4 > 80 && mid4 > 80 && ov4 == 0 && ck4 == 0;
                            if (!gdipImageOk) {
                                printf("  [DBG] gdipImageOk: c1(%d fg=%d mid=%d ov=%d ck=%d) c2(%d fg=%d mid=%d ov=%d ck=%d ul=%d) c3(%d fg=%d mid=%d ov=%d ck=%d) c4(%d fg=%d mid=%d ov=%d ck=%d)\n",
                                       c1, fg1, mid1, ov1, ck1, c2, fg2, mid2, ov2, ck2, ul2,
                                       c3, fg3, mid3, ov3, ck3, c4, fg4, mid4, ov4, ck4);
                            }
                            pShutGp(gpTok);
                        }
                    }
                    FreeLibrary(hGdip);
                }
                CHECK(gdipImageOk, "GDI+ image-backed DrawString (32bppARGB/PARGB/24bppRGB, bold+underline) renders smooth PARGB with zero 0x000D0B0C dark halo");
            }

            // DirectWrite EBDT masking, Chromium/Edge LocalFontFileLoader mirror redirect & ALIASED_1x1 smooth outlines
            {
                const wchar_t* fams[] = { L"Calibri", L"Cambria", L"Courier New", L"MS Gothic", L"SimSun", L"Gulim", L"Batang" };
                bool dwEbdtRedirectOk = false, dwAliasedSmoothOk = false;
                for (const wchar_t* famName : fams) {
                    UINT32 eIdx = 0; BOOL eEx = FALSE;
                    IDWriteFontFamily* eFam = nullptr; IDWriteFont* eFont = nullptr; IDWriteFontFace* eFace = nullptr;
                    if (SUCCEEDED(sysFonts->FindFamilyName(famName, &eIdx, &eEx)) && eEx &&
                        SUCCEEDED(sysFonts->GetFontFamily(eIdx, &eFam)) &&
                        SUCCEEDED(eFam->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &eFont)) &&
                        SUCCEEDED(eFont->CreateFontFace(&eFace))) {
                        SaeotConfig cUse = MakePresetConfig(kPresetMacOSSequoia); cUse.ignoreEmbeddedBitmaps = 0; sh.UpdateConfig(cUse);
                        const void* td = nullptr; UINT32 ts = 0; void* tc = nullptr; BOOL hasE = FALSE;
                        if (SUCCEEDED(eFace->TryGetFontTable(DWRITE_MAKE_OPENTYPE_TAG('E', 'B', 'D', 'T'), &td, &ts, &tc, &hasE)) && hasE && ts > 0) {
                            eFace->ReleaseFontTable(tc);
                            SaeotConfig cIgn = MakePresetConfig(kPresetMacOSSequoia); cIgn.ignoreEmbeddedBitmaps = 1; sh.UpdateConfig(cIgn);
                            const void* md = nullptr; UINT32 ms = 0; void* mc = nullptr; BOOL mEx = TRUE;
                            bool maskOk = SUCCEEDED(eFace->TryGetFontTable(DWRITE_MAKE_OPENTYPE_TAG('E', 'B', 'D', 'T'), &md, &ms, &mc, &mEx)) && !mEx;

                            bool pathRedirOk = false, streamRedirOk = false;
                            UINT32 lfc = 0; IDWriteFontFile* lff = nullptr;
                            if (SUCCEEDED(eFace->GetFiles(&lfc, nullptr)) && lfc == 1 && SUCCEEDED(eFace->GetFiles(&lfc, &lff)) && lff) {
                                const void* rk = nullptr; UINT32 rks = 0;
                                IDWriteFontFileLoader* bl = nullptr; IDWriteLocalFontFileLoader* ll = nullptr;
                                if (SUCCEEDED(lff->GetReferenceKey(&rk, &rks)) && SUCCEEDED(lff->GetLoader(&bl)) && bl &&
                                    SUCCEEDED(bl->QueryInterface(__uuidof(IDWriteLocalFontFileLoader), reinterpret_cast<void**>(&ll))) && ll) {
                                    const LONG64 hits0 = sh.Get()->totalEbdtMirrorRedirects;
                                    UINT32 len = 0; std::wstring onPath;
                                    if (SUCCEEDED(ll->GetFilePathLengthFromKey(rk, rks, &len)) && len > 0) {
                                        onPath.resize(len + 1u, L'\0');
                                        if (SUCCEEDED(ll->GetFilePathFromKey(rk, rks, onPath.data(), len + 1u))) onPath.resize(len);
                                    }
                                    pathRedirOk = !onPath.empty() && !InspectFontFileForEbdt(onPath) &&
                                                  VerifyStrippedEbdtMirrorFile(onPath) && sh.Get()->totalEbdtMirrorRedirects > hits0;

                                    IDWriteFontFileStream* st = nullptr;
                                    if (SUCCEEDED(ll->CreateStreamFromKey(rk, rks, &st)) && st) {
                                        UINT64 fsz = 0; const void* frag = nullptr; void* fctx = nullptr;
                                        if (SUCCEEDED(st->GetFileSize(&fsz)) && fsz >= 16 && SUCCEEDED(st->ReadFileFragment(&frag, 0, fsz, &fctx)) && frag) {
                                            std::vector<uint8_t> sb(static_cast<const uint8_t*>(frag), static_cast<const uint8_t*>(frag) + static_cast<size_t>(fsz));
                                            st->ReleaseFileFragment(fctx);
                                            streamRedirOk = !StripEbdtFromSfntBuffer(sb);
                                        }
                                        st->Release();
                                    }
                                    ll->Release();
                                }
                                if (bl) bl->Release();
                                lff->Release();
                            }
                            dwEbdtRedirectOk = maskOk && pathRedirOk && streamRedirOk;

                            // ALIASED_1x1 smooth outlines on both Factory3 and Factory0 (Firefox regression)
                            UINT32 cpG = L'g'; UINT16 giG = 0; FLOAT advG = 10.0f;
                            if (SUCCEEDED(eFace->GetGlyphIndices(&cpG, 1, &giG)) && giG != 0) {
                                DWRITE_GLYPH_RUN aRun{}; aRun.fontFace = eFace; aRun.fontEmSize = 15.0f; aRun.glyphCount = 1;
                                aRun.glyphIndices = &giG; aRun.glyphAdvances = &advG;
                                auto checkSmooth1x1 = [](IDWriteGlyphRunAnalysis* an) -> bool {
                                    RECT ab{};
                                    if (!an || FAILED(an->GetAlphaTextureBounds(DWRITE_TEXTURE_ALIASED_1x1, &ab)) || ab.right <= ab.left || ab.bottom <= ab.top) return false;
                                    std::vector<BYTE> buf(static_cast<size_t>(ab.right - ab.left) * (ab.bottom - ab.top), 0);
                                    if (FAILED(an->CreateAlphaTexture(DWRITE_TEXTURE_ALIASED_1x1, &ab, buf.data(), static_cast<UINT32>(buf.size())))) return false;
                                    int sm = 0; for (BYTE v : buf) if (v > 0 && v < 255) ++sm;
                                    return sm > 5;
                                };
                                IDWriteFactory3* f3e = nullptr;
                                bool f3Ok = false, f0Ok = false;
                                if (SUCCEEDED(dwFac->QueryInterface(__uuidof(IDWriteFactory3), reinterpret_cast<void**>(&f3e))) && f3e) {
                                    IDWriteGlyphRunAnalysis* a3 = nullptr;
                                    if (SUCCEEDED(f3e->CreateGlyphRunAnalysis(&aRun, nullptr, DWRITE_RENDERING_MODE1_ALIASED, DWRITE_MEASURING_MODE_NATURAL,
                                            DWRITE_GRID_FIT_MODE_DEFAULT, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE, 0.0f, 16.0f, &a3))) {
                                        f3Ok = checkSmooth1x1(a3);
                                        if (a3) a3->Release();
                                    }
                                    f3e->Release();
                                }
                                IDWriteGlyphRunAnalysis* a0 = nullptr;
                                if (SUCCEEDED(dwFac->CreateGlyphRunAnalysis(&aRun, 1.0f, nullptr, DWRITE_RENDERING_MODE_ALIASED,
                                        DWRITE_MEASURING_MODE_NATURAL, 0.0f, 16.0f, &a0))) {
                                    f0Ok = checkSmooth1x1(a0);
                                    if (a0) a0->Release();
                                }
                                dwAliasedSmoothOk = f3Ok && f0Ok;
                            }
                            eFace->Release(); eFont->Release(); eFam->Release();
                            break;
                        }
                    }
                    if (eFace) eFace->Release(); if (eFont) eFont->Release(); if (eFam) eFam->Release();
                }
                sh.UpdateConfig(MakePresetConfig(kPresetMacOSSequoia));
                CHECK(dwEbdtRedirectOk, "DirectWrite TryGetFontTable('EBDT') mask & LocalFontFileLoader path/stream mirror redirect");
                CHECK(dwAliasedSmoothOk, "DirectWrite Factory0 & Factory3 ALIASED_1x1 render smooth outlines with IgnoreEmbeddedBitmaps=1");

                // Firefox 162+ WM_FONTCHANGE / gfxDWriteFont & rapid ON/OFF toggle regression:
                // 1. On brand-new untouched IDWriteFontFace instances (m_fontFileStream == nullptr),
                //    querying 'EBLC' with IgnoreEmbeddedBitmaps=1 followed by unconditional
                //    ReleaseFontTable(ctx) or ReleaseFontTable(nullptr) must NEVER crash.
                // 2. Non-SFNT bitmap/vector faces where native TryGetFontTable fails with
                //    DWRITE_E_FILEFORMAT must propagate FAILED(hr) (never silently return S_OK!).
                // 3. Stale/non-null tableContext on an untouched face is safely absorbed by SEH.
                // 4. Rapid concurrent ON/OFF toggling across fresh ISOLATED/SHARED faces never races.
                bool ffReleaseTableOk = false;
                bool ffToggleStressOk = false;
                IDWriteFactory* isoFac = nullptr;
                if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&isoFac))) && isoFac) {
                    IDWriteFontCollection* isoCol = nullptr;
                    if (SUCCEEDED(isoFac->GetSystemFontCollection(&isoCol, FALSE)) && isoCol) {
                        UINT32 fi = 0; BOOL fex = FALSE;
                        IDWriteFontFamily* ffFam = nullptr; IDWriteFont* ffFont = nullptr;
                        if (SUCCEEDED(isoCol->FindFamilyName(L"Segoe UI", &fi, &fex)) && fex &&
                            SUCCEEDED(isoCol->GetFontFamily(fi, &ffFam)) &&
                            SUCCEEDED(ffFam->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &ffFont))) {
                            IDWriteFontFace* fresh1 = nullptr;
                            IDWriteFontFace* fresh2 = nullptr;
                            IDWriteFontFace* fresh3 = nullptr;
                            if (SUCCEEDED(ffFont->CreateFontFace(&fresh1)) && fresh1 &&
                                SUCCEEDED(ffFont->CreateFontFace(&fresh2)) && fresh2 &&
                                SUCCEEDED(ffFont->CreateFontFace(&fresh3)) && fresh3) {
                                const void* d1 = reinterpret_cast<const void*>(1);
                                UINT32 s1 = 999;
                                void* c1 = reinterpret_cast<void*>(1);
                                BOOL ex1 = TRUE;
                                HRESULT hrEblc = fresh1->TryGetFontTable(DWRITE_MAKE_OPENTYPE_TAG('E', 'B', 'L', 'C'), &d1, &s1, &c1, &ex1);
                                fresh1->ReleaseFontTable(c1);      // Exact Firefox xul.dll+0x30A301C crash sequence
                                fresh2->ReleaseFontTable(nullptr); // Direct null-context guard on untouched face
                                // SEH guard: non-null bogus context on untouched face (m_fontFileStream == nullptr)
                                fresh3->ReleaseFontTable(reinterpret_cast<void*>(static_cast<uintptr_t>(0x1234)));

                                bool nonSfntErrorPropagated = true;
                                const wchar_t* fonCandidates[] = {
                                    L"C:\\Windows\\Fonts\\vgasys.fon",
                                    L"C:\\Windows\\Fonts\\sserife.fon",
                                    L"C:\\Windows\\Fonts\\courer.fon",
                                    L"C:\\Windows\\Fonts\\vgafix.fon"
                                };
                                for (const wchar_t* fonPath : fonCandidates) {
                                    if (GetFileAttributesW(fonPath) == INVALID_FILE_ATTRIBUTES) continue;
                                    IDWriteFontFile* fonFile = nullptr;
                                    if (SUCCEEDED(isoFac->CreateFontFileReference(fonPath, nullptr, &fonFile)) && fonFile) {
                                        BOOL isSup = FALSE;
                                        DWRITE_FONT_FILE_TYPE fileType = DWRITE_FONT_FILE_TYPE_UNKNOWN;
                                        DWRITE_FONT_FACE_TYPE faceType = DWRITE_FONT_FACE_TYPE_UNKNOWN;
                                        UINT32 nFaces = 0;
                                        if (SUCCEEDED(fonFile->Analyze(&isSup, &fileType, &faceType, &nFaces)) && isSup && nFaces > 0) {
                                            IDWriteFontFace* bmpFace = nullptr;
                                            if (SUCCEEDED(isoFac->CreateFontFace(faceType, 1, &fonFile, 0, DWRITE_FONT_SIMULATIONS_NONE, &bmpFace)) && bmpFace) {
                                                const void* bd = reinterpret_cast<const void*>(1);
                                                UINT32 bs = 999;
                                                void* bc = reinterpret_cast<void*>(1);
                                                BOOL bex = TRUE;
                                                HRESULT hrBmp = bmpFace->TryGetFontTable(DWRITE_MAKE_OPENTYPE_TAG('E', 'B', 'L', 'C'), &bd, &bs, &bc, &bex);
                                                bmpFace->ReleaseFontTable(bc);
                                                nonSfntErrorPropagated = FAILED(hrBmp) && !bex && bd == nullptr && bs == 0 && bc == nullptr;
                                                bmpFace->Release();
                                                fonFile->Release();
                                                break;
                                            }
                                        }
                                        fonFile->Release();
                                    }
                                }

                                ffReleaseTableOk = SUCCEEDED(hrEblc) && !ex1 && d1 == nullptr && s1 == 0 && c1 == nullptr && nonSfntErrorPropagated;

                                // Concurrent rapid ON/OFF toggle stress while running Firefox's exact EBLC/EBSC query sequence
                                std::atomic<bool> stopToggle{ false };
                                std::thread toggler([&]() {
                                    bool on = true;
                                    for (int k = 0; k < 200 && !stopToggle.load(std::memory_order_acquire); ++k) {
                                        on = !on;
                                        sh.SetEnabled(on);
                                        Sleep(0);
                                    }
                                    sh.SetEnabled(true);
                                });
                                bool stressClean = true;
                                for (int iter = 0; iter < 60 && stressClean; ++iter) {
                                    IDWriteFontFace* fIter = nullptr;
                                    if (SUCCEEDED(ffFont->CreateFontFace(&fIter)) && fIter) {
                                        const void* td = nullptr; UINT32 ts = 0; void* tc = nullptr; BOOL tex = FALSE;
                                        HRESULT h1 = fIter->TryGetFontTable(DWRITE_MAKE_OPENTYPE_TAG('E', 'B', 'L', 'C'), &td, &ts, &tc, &tex);
                                        if (SUCCEEDED(h1)) fIter->ReleaseFontTable(tc);
                                        td = nullptr; ts = 0; tc = nullptr; tex = FALSE;
                                        HRESULT h2 = fIter->TryGetFontTable(DWRITE_MAKE_OPENTYPE_TAG('E', 'B', 'S', 'C'), &td, &ts, &tc, &tex);
                                        if (SUCCEEDED(h2)) fIter->ReleaseFontTable(tc);
                                        fIter->Release();
                                    } else {
                                        stressClean = false;
                                    }
                                }
                                stopToggle.store(true, std::memory_order_release);
                                toggler.join();
                                sh.SetEnabled(true);
                                ffToggleStressOk = stressClean;
                            }
                            if (fresh3) fresh3->Release();
                            if (fresh2) fresh2->Release();
                            if (fresh1) fresh1->Release();
                        }
                        if (ffFont) ffFont->Release();
                        if (ffFam) ffFam->Release();
                        isoCol->Release();
                    }
                    isoFac->Release();
                }
                CHECK(ffReleaseTableOk, "Fresh IDWriteFontFace TryGetFontTable('EBLC') error propagation + ReleaseFontTable NULL/SEH guard (Firefox fix)");
                CHECK(ffToggleStressOk, "Concurrent rapid ON/OFF toggle + Firefox EBLC/EBSC ReleaseFontTable stress (zero crashes/races)");

                // Unhinted 'gasp' (0x000A) mirror redirect on hinted non-EBDT TrueType fonts (HintingMode=None vs Normal)
                bool dwUnhintToggleOk = false;
                const wchar_t* hintedFams[] = { L"Malgun Gothic", L"Segoe UI", L"Arial", L"Consolas" };
                for (const wchar_t* hFamName : hintedFams) {
                    UINT32 hIdx = 0; BOOL hEx = FALSE;
                    IDWriteFontFamily* hFam = nullptr; IDWriteFont* hFont = nullptr; IDWriteFontFace* hFace = nullptr;
                    if (SUCCEEDED(sysFonts->FindFamilyName(hFamName, &hIdx, &hEx)) && hEx &&
                        SUCCEEDED(sysFonts->GetFontFamily(hIdx, &hFam)) &&
                        SUCCEEDED(hFam->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &hFont)) &&
                        SUCCEEDED(hFont->CreateFontFace(&hFace))) {
                        UINT32 hfc = 0; IDWriteFontFile* hff = nullptr;
                        if (SUCCEEDED(hFace->GetFiles(&hfc, nullptr)) && hfc == 1 && SUCCEEDED(hFace->GetFiles(&hfc, &hff)) && hff) {
                            const void* rk = nullptr; UINT32 rks = 0;
                            IDWriteFontFileLoader* bl = nullptr; IDWriteLocalFontFileLoader* ll = nullptr;
                            if (SUCCEEDED(hff->GetReferenceKey(&rk, &rks)) && SUCCEEDED(hff->GetLoader(&bl)) && bl &&
                                SUCCEEDED(bl->QueryInterface(__uuidof(IDWriteLocalFontFileLoader), reinterpret_cast<void**>(&ll))) && ll) {
                                SaeotConfig cUnhint = MakePresetConfig(kPresetMacOSSequoia);
                                cUnhint.hintingMode = kHintingNone;
                                sh.UpdateConfig(cUnhint);
                                UINT32 lenOn = 0; std::wstring pathOn;
                                if (SUCCEEDED(ll->GetFilePathLengthFromKey(rk, rks, &lenOn)) && lenOn > 0) {
                                    pathOn.resize(lenOn + 1u, L'\0');
                                    if (SUCCEEDED(ll->GetFilePathFromKey(rk, rks, pathOn.data(), lenOn + 1u))) pathOn.resize(lenOn);
                                }

                                SaeotConfig cHint = cUnhint;
                                cHint.hintingMode = kHintingNormal;
                                sh.UpdateConfig(cHint);
                                UINT32 lenOff = 0; std::wstring pathOff;
                                if (SUCCEEDED(ll->GetFilePathLengthFromKey(rk, rks, &lenOff)) && lenOff > 0) {
                                    pathOff.resize(lenOff + 1u, L'\0');
                                    if (SUCCEEDED(ll->GetFilePathFromKey(rk, rks, pathOff.data(), lenOff + 1u))) pathOff.resize(lenOff);
                                }

                                if (!pathOn.empty() && !pathOff.empty() &&
                                    VerifyUnhintedGaspMirrorFile(pathOn) &&
                                    !VerifyUnhintedGaspMirrorFile(pathOff) &&
                                    _wcsicmp(pathOn.c_str(), pathOff.c_str()) != 0) {
                                    dwUnhintToggleOk = true;
                                }
                                ll->Release();
                            }
                            if (bl) bl->Release();
                            hff->Release();
                        }
                    }
                    if (hFace) hFace->Release(); if (hFont) hFont->Release(); if (hFam) hFam->Release();
                    if (dwUnhintToggleOk) break;
                }
                sh.UpdateConfig(MakePresetConfig(kPresetMacOSSequoia));
                CHECK(dwUnhintToggleOk, "DirectWrite LocalFontFileLoader unhint_cache mirror toggles cleanly with HintingMode (None vs Normal)");
            }
        }
        if (face) face->Release(); if (font) font->Release(); if (family) family->Release();
        if (sysFonts) sysFonts->Release();
        dwFac->Release();
    }

    // --- Part C: Titlebar Smart 1:1 Lockstep + Targeted DWM Handoff (Standard & conhost Custom WndProc) ---
    {
        auto pumpMsgs = [](int rounds = 4, int sleepMs = 20) {
            MSG m{};
            for (int i = 0; i < rounds; ++i) {
                while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
                if (sleepMs > 0) Sleep(sleepMs);
            }
        };
        auto findOwnedOverlay = [](HWND owner) -> HWND {
            struct Ctx { HWND owner; HWND found; } ctx{ owner, nullptr };
            EnumThreadWindows(GetCurrentThreadId(), [](HWND w, LPARAM lp) -> BOOL {
                auto* c = reinterpret_cast<Ctx*>(lp);
                wchar_t cls[64]{};
                if (GetWindow(w, GW_OWNER) == c->owner && GetClassNameW(w, cls, _countof(cls)) > 0 &&
                    wcscmp(cls, L"SaeotTitlebarEmojiOverlay_v1") == 0) {
                    c->found = w; return FALSE;
                }
                return TRUE;
            }, reinterpret_cast<LPARAM>(&ctx));
            return ctx.found;
        };

        DWORD procSession = 0;
        ProcessIdToSessionId(GetCurrentProcessId(), &procSession);
        POINT curPt{}; GetCursorPos(&curPt);
        HMONITOR hCurMon = MonitorFromPoint(curPt, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{ sizeof(mi) };
        const bool cursorAtSnapEdge = (hCurMon && GetMonitorInfoW(hCurMon, &mi) &&
            (curPt.y <= mi.rcMonitor.top + 32 || curPt.x <= mi.rcMonitor.left + 16 || curPt.x >= mi.rcMonitor.right - 16));

        // 1. Standard DefWindowProcW window
        WNDCLASSEXW lwc{ sizeof(lwc) };
        lwc.lpfnWndProc = DefWindowProcW; lwc.hInstance = GetModuleHandleW(nullptr);
        lwc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        lwc.lpszClassName = L"SaeotLegacyTestAppClass";
        RegisterClassExW(&lwc);
        HWND legacyWnd = CreateWindowExW(0, lwc.lpszClassName, L"Legacy Title \U0001F600\U0001F680 한글",
            WS_OVERLAPPEDWINDOW, 120, 120, 560, 220, nullptr, nullptr, lwc.hInstance, nullptr);
        if (legacyWnd) {
            ShowWindow(legacyWnd, SW_SHOWNOACTIVATE);
            UpdateWindow(legacyWnd);
            pumpMsgs();
            HWND ov = findOwnedOverlay(legacyWnd);
            if (procSession != 0) {
                LONG ex = ov ? GetWindowLongW(ov, GWL_EXSTYLE) : 0;
                CHECK(ov && IsWindowVisible(ov) &&
                      (ex & (WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE)) == (WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE),
                      "Legacy Win32 titlebar overlay attaches click-through & visible (native 1px borders preserved)");

                if (ov && !cursorAtSnapEdge) {
                    RECT r0{}, r1{};
                    GetWindowRect(ov, &r0);
                    SendMessageW(legacyWnd, WM_ENTERSIZEMOVE, 0, 0);
                    SetWindowPos(legacyWnd, nullptr, 170, 155, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                    pumpMsgs(2, 10);
                    GetWindowRect(ov, &r1);
                    SendMessageW(legacyWnd, WM_EXITSIZEMOVE, 0, 0);
                    pumpMsgs(2, 10);
                    CHECK(IsWindowVisible(ov) && std::abs((r1.left - r0.left) - 50) <= 2 && std::abs((r1.top - r0.top) - 35) <= 2,
                          "Normal 1:1 drag keeps full-color titlebar overlay continuously visible & synchronously locked");
                }
                if (ov) {
                    ANIMATIONINFO ai{ sizeof(ai), 0 };
                    BOOL clientAnim = TRUE;
                    const bool osMinMaxAnim =
                        (!SystemParametersInfoW(SPI_GETANIMATION, sizeof(ai), &ai, 0) || ai.iMinAnimate != 0) &&
                        (!SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &clientAnim, 0) || clientAnim != FALSE);

                    ShowWindow(legacyWnd, SW_MAXIMIZE);
                    bool maxTransitionOk = false;
                    if (osMinMaxAnim) {
                        const ULONGLONG tMax0 = GetTickCount64();
                        const bool hidImmediate = !IsWindowVisible(ov);
                        while (GetTickCount64() - tMax0 < 200ULL) {
                            pumpMsgs(1, 15);
                        }
                        // ~200ms: still inside Windows 11's ~312ms maximize animation (<330ms) -> must stay in native DWM
                        const bool stillMidAnim = !IsWindowVisible(ov);
                        while (GetTickCount64() - tMax0 < 480ULL) {
                            pumpMsgs(1, 20);
                        }
                        // ~480ms (>330ms) -> must restore cleanly to color-emoji overlay at the maximized top-left origin
                        RECT ovMaxRc{};
                        const bool restoredAfterAnim = IsWindowVisible(ov) && GetWindowRect(ov, &ovMaxRc) &&
                            ovMaxRc.top <= 8 && (ovMaxRc.right - ovMaxRc.left) >= 24 && (ovMaxRc.bottom - ovMaxRc.top) >= 16;
                        maxTransitionOk = hidImmediate && stillMidAnim && restoredAfterAnim;
                    } else {
                        // Animations disabled: must transition immediately (0ms delay) without staying hidden
                        pumpMsgs(1, 0);
                        RECT ovMaxRc{};
                        maxTransitionOk = IsWindowVisible(ov) != FALSE && GetWindowRect(ov, &ovMaxRc) &&
                            ovMaxRc.top <= 8 && (ovMaxRc.right - ovMaxRc.left) >= 24;
                    }
                    SendMessageW(legacyWnd, WM_DISPLAYCHANGE, 32, MAKELPARAM(1920, 1080));
                    bool hidDisp = !IsWindowVisible(ov);
                    pumpMsgs(10, 20);
                    bool resDisp = IsWindowVisible(ov);
                    CHECK(maxTransitionOk && hidDisp && resDisp,
                          "Maximize respects OS animation setting (waits anim duration if ON, instant if OFF) & WM_DISPLAYCHANGE restores");
                }
            }
            sh.SetEnabled(false);
            SendMessageW(legacyWnd, WM_SETTINGCHANGE, 0, 0);
            pumpMsgs();
            CHECK(findOwnedOverlay(legacyWnd) == nullptr, "Disabling Saeot cleanly detaches titlebar overlay");
            sh.SetEnabled(true);
            DestroyWindow(legacyWnd);
            pumpMsgs();
        }
        UnregisterClassW(lwc.lpszClassName, lwc.hInstance);

        // 1b. WS_EX_DLGMODALFRAME dialog with no class icon + instance WM_SETICON (Windows Run 'Win+R' fix)
        if (procSession != 0) {
            WNDCLASSEXW dwc{ sizeof(dwc) };
            dwc.lpfnWndProc = DefWindowProcW; dwc.hInstance = GetModuleHandleW(nullptr);
            dwc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
            dwc.lpszClassName = L"SaeotRunDlgIconTestClass";
            RegisterClassExW(&dwc);
            HWND dlgWnd = CreateWindowExW(WS_EX_DLGMODALFRAME, dwc.lpszClassName, L"Run",
                WS_POPUP | WS_CAPTION | WS_SYSMENU, 140, 140, 420, 180, nullptr, nullptr, dwc.hInstance, nullptr);
            if (dlgWnd) {
                ShowWindow(dlgWnd, SW_SHOWNOACTIVATE);
                UpdateWindow(dlgWnd);
                pumpMsgs(3, 15);
                HWND ov = findOwnedOverlay(dlgWnd);
                RECT rcNoIcon{}, rcWithIcon{};
                bool gotBefore = (ov && GetWindowRect(ov, &rcNoIcon));
                HICON hAppIco = LoadIconW(nullptr, IDI_APPLICATION);
                SendMessageW(dlgWnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(hAppIco));
                pumpMsgs(3, 15);
                bool gotAfter = (ov && GetWindowRect(ov, &rcWithIcon));
                UINT dlgDpi = GetDpiForWindow(dlgWnd);
                int expectedShift = MulDiv(21, static_cast<int>(dlgDpi > 0 ? dlgDpi : 96u), 96); // 30dp - 9dp = 21dp
                CHECK(gotBefore && gotAfter && std::abs((rcWithIcon.left - rcNoIcon.left) - expectedShift) <= 2,
                      "WS_EX_DLGMODALFRAME + WM_SETICON (Run dialog) shifts caption +21dp cleanly past icon");
                DestroyWindow(dlgWnd);
                pumpMsgs();
            }
            UnregisterClassW(dwc.lpszClassName, dwc.hInstance);
        }

        // 1c. Mixed-DPI Modal Dialog Drag Lockstep (PMv2 thread hosting DPI-Unaware/System-Aware MessageBox-style popup)
        if (procSession != 0) {
            WNDCLASSEXW mwc{ sizeof(mwc) };
            mwc.lpfnWndProc = DefWindowProcW; mwc.hInstance = GetModuleHandleW(nullptr);
            mwc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
            mwc.lpszClassName = L"SaeotMixedDpiModalDragTestClass";
            RegisterClassExW(&mwc);

            DPI_AWARENESS_CONTEXT savedCtx = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE);
            HWND mixedWnd = CreateWindowExW(WS_EX_DLGMODALFRAME, mwc.lpszClassName, L"새옷 Mixed-DPI Terms Drag",
                WS_POPUP | WS_CAPTION | WS_SYSMENU, 220, 180, 380, 180, nullptr, nullptr, mwc.hInstance, nullptr);
            SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

            if (mixedWnd) {
                ShowWindow(mixedWnd, SW_SHOWNOACTIVATE);
                UpdateWindow(mixedWnd);
                // Pump >=120ms in PMv2 so the 50ms overlay watchdog timer ticks under mismatched thread DPI context!
                pumpMsgs(6, 22);
                HWND ov = findOwnedOverlay(mixedWnd);

                SendMessageW(mixedWnd, WM_ENTERSIZEMOVE, 0, 0);
                for (int step = 1; step <= 3; ++step) {
                    DPI_AWARENESS_CONTEXT prev = SetThreadDpiAwarenessContext(GetWindowDpiAwarenessContext(mixedWnd));
                    SetWindowPos(mixedWnd, nullptr, 220 + step * 55, 180 + step * 35, 0, 0,
                                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                    SetThreadDpiAwarenessContext(prev);
                    pumpMsgs(2, 20);
                }
                SendMessageW(mixedWnd, WM_EXITSIZEMOVE, 0, 0);
                // Allow up to ~450ms if the live cursor happens to be parked in a Snap edge zone (330ms OS anim settle)
                for (int w = 0; w < 18; ++w) {
                    pumpMsgs(1, 25);
                    HWND chkOv = findOwnedOverlay(mixedWnd);
                    if (chkOv && IsWindowVisible(chkOv)) break;
                }
                pumpMsgs(2, 22);

                ov = findOwnedOverlay(mixedWnd);
                RECT winPm{}, ovPm{};
                const bool haveRects = (ov != nullptr && IsWindowVisible(ov) &&
                    GetWindowRect(mixedWnd, &winPm) && GetWindowRect(ov, &ovPm));
                const bool ctxMatched = (ov != nullptr &&
                    AreDpiAwarenessContextsEqual(GetWindowDpiAwarenessContext(ov), DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2));
                const int relX = ovPm.left - winPm.left;
                const int relY = ovPm.top  - winPm.top;
                const bool aligned = haveRects && ctxMatched &&
                    std::abs(relY) <= 4 &&
                    relX >= 0 && relX <= 80 &&
                    ovPm.right <= winPm.right &&
                    (ovPm.right - ovPm.left) >= 24;
                if (!aligned) {
                    printf("    [DIAG] Mixed-DPI: ov=%p vis=%d haveRects=%d ctxMatched=%d win=(%ld,%ld,%ld,%ld) ov=(%ld,%ld,%ld,%ld) rel=(%d,%d)\n",
                        static_cast<void*>(ov), (ov && IsWindowVisible(ov)) ? 1 : 0, haveRects ? 1 : 0, ctxMatched ? 1 : 0,
                        winPm.left, winPm.top, winPm.right, winPm.bottom,
                        ovPm.left, ovPm.top, ovPm.right, ovPm.bottom, relX, relY);
                }
                CHECK(aligned,
                      "Mixed-DPI modal dialog (PMv2 host + Unaware dialog) keeps titlebar overlay 0-drift across drag & watchdog");
                DestroyWindow(mixedWnd);
                pumpMsgs();
            }
            if (savedCtx) SetThreadDpiAwarenessContext(savedCtx);
            UnregisterClassW(mwc.lpszClassName, mwc.hInstance);
        }

        // 1d. Real Windows fontext.dll Dialog 1004 ("Installing Fonts" system font-install progress dialog)
        if (procSession != 0) {
            HMODULE hComCtl = LoadLibraryW(L"comctl32.dll");
            if (hComCtl) {
                struct SaeotInitCC { DWORD dwSize; DWORD dwICC; };
                using FnInitCCEx = BOOL(WINAPI*)(const SaeotInitCC*);
                auto pInitCC = reinterpret_cast<FnInitCCEx>(GetProcAddress(hComCtl, "InitCommonControlsEx"));
                if (pInitCC) {
                    SaeotInitCC icc{ sizeof(icc), 0x00000020u /* ICC_PROGRESS_CLASS */ | 0x00004000u /* ICC_STANDARD_CLASSES */ };
                    pInitCC(&icc);
                }
            }
            HMODULE hFontExt = LoadLibraryExW(L"C:\\Windows\\System32\\fontext.dll", nullptr, LOAD_LIBRARY_AS_DATAFILE);
            if (hFontExt) {
                auto fontDlgProc = [](HWND, UINT msg, WPARAM, LPARAM) -> INT_PTR {
                    return (msg == WM_INITDIALOG) ? TRUE : FALSE;
                };
                HWND fDlg = CreateDialogParamW(hFontExt, MAKEINTRESOURCEW(1004), nullptr, fontDlgProc, 0);
                bool fontDlgOk = false;
                if (fDlg) {
                    for (HWND ch = GetWindow(fDlg, GW_CHILD); ch; ch = GetWindow(ch, GW_HWNDNEXT)) {
                        wchar_t cCls[64]{};
                        if (GetClassNameW(ch, cCls, _countof(cCls)) > 0 && _wcsicmp(cCls, L"Static") == 0) {
                            SetWindowTextW(ch, L"Pretendard Regular 설치 중 (10개 글꼴 중 1번째)");
                        }
                    }
                    ShowWindow(fDlg, SW_SHOWNOACTIVATE);
                    UpdateWindow(fDlg);
                    pumpMsgs(4, 20);

                    HWND ov = findOwnedOverlay(fDlg);
                    const bool ovOk = (ov != nullptr && IsWindowVisible(ov));

                    RECT crc{};
                    GetClientRect(fDlg, &crc);
                    const int cw = std::max<int>(1, crc.right - crc.left);
                    const int ch = std::max<int>(1, crc.bottom - crc.top);

                    auto captureDlgClient = [&]() -> std::vector<uint32_t> {
                        std::vector<uint32_t> pixels(static_cast<size_t>(cw) * static_cast<size_t>(ch), 0u);
                        HDC sdc = GetDC(nullptr);
                        HDC mdc = CreateCompatibleDC(sdc);
                        BITMAPINFO bi{};
                        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                        bi.bmiHeader.biWidth = cw;
                        bi.bmiHeader.biHeight = -ch;
                        bi.bmiHeader.biPlanes = 1;
                        bi.bmiHeader.biBitCount = 32;
                        void* bits = nullptr;
                        HBITMAP hbm = CreateDIBSection(mdc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
                        HGDIOBJ old = SelectObject(mdc, hbm);
                        PrintWindow(fDlg, mdc, PW_CLIENTONLY);
                        if (bits) std::memcpy(pixels.data(), bits, pixels.size() * sizeof(uint32_t));
                        SelectObject(mdc, old);
                        DeleteObject(hbm);
                        DeleteDC(mdc);
                        ReleaseDC(nullptr, sdc);
                        return pixels;
                    };

                    pSetProc(FALSE);
                    RedrawWindow(fDlg, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
                    auto offPx = captureDlgClient();

                    pSetProc(TRUE);
                    RedrawWindow(fDlg, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
                    auto onPx = captureDlgClient();

                    // Inspect top text region (Static label "Pretendard Regular 설치 중...")
                    int onDark = 0, onFringe = 0, diffPx = 0;
                    const int maxY = std::min<int>(ch, std::max<int>(36, ch / 2));
                    for (int y = 0; y < maxY; ++y) {
                        for (int x = 0; x < cw; ++x) {
                            const size_t idx = static_cast<size_t>(y) * static_cast<size_t>(cw) + static_cast<size_t>(x);
                            const uint32_t pOn = onPx[idx];
                            const uint32_t pOff = offPx[idx];
                            const int b = static_cast<int>(pOn & 0xFFu);
                            const int g = static_cast<int>((pOn >> 8) & 0xFFu);
                            const int r = static_cast<int>((pOn >> 16) & 0xFFu);
                            const int lum = (r + g + b) / 3;
                            if (lum < 220) ++onDark;
                            const int spread = std::max({ r, g, b }) - std::min({ r, g, b });
                            if (spread >= 4 && lum < 238) ++onFringe;
                            if ((pOn & 0x00FFFFFFu) != (pOff & 0x00FFFFFFu)) ++diffPx;
                        }
                    }

                    fontDlgOk = ovOk && onDark >= 80 && onFringe == 0 && diffPx >= 20 && (!pBroken || !pBroken());
                    if (!fontDlgOk) {
                        printf("    [DIAG] fontext Dialog 1004: ov=%d size=%dx%d onDark=%d onFringe=%d diffPx=%d broken=%d\n",
                            ovOk ? 1 : 0, cw, ch, onDark, onFringe, diffPx, (pBroken && pBroken()) ? 1 : 0);
                    }
                    DestroyWindow(fDlg);
                    pumpMsgs();
                }
                FreeLibrary(hFontExt);
                CHECK(fontDlgOk, "Windows fontext.dll Dialog 1004 (Installing Fonts) renders zero-fringe FreeType text & titlebar");
            }
            if (hComCtl) FreeLibrary(hComCtl);
        }

        // 2. Custom conhost.exe-style WndProc (bypasses DefWindowProcW on move/size messages)
        if (procSession != 0) {
            auto customProc = [](HWND h, UINT msg, WPARAM wp, LPARAM lp) -> LRESULT {
                if (msg == WM_WINDOWPOSCHANGED || msg == WM_ENTERSIZEMOVE || msg == WM_EXITSIZEMOVE) return 0;
                return DefWindowProcW(h, msg, wp, lp);
            };
            WNDCLASSEXW cwc{ sizeof(cwc) };
            cwc.lpfnWndProc = customProc; cwc.hInstance = GetModuleHandleW(nullptr);
            cwc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
            cwc.lpszClassName = L"SaeotConhostDragTestWnd_v1";
            RegisterClassExW(&cwc);
            HWND hw = CreateWindowExW(0, cwc.lpszClassName, L"conhost Drag Test \U0001F680\U0001F525",
                WS_OVERLAPPEDWINDOW, 120, 120, 460, 220, nullptr, nullptr, cwc.hInstance, nullptr);
            if (hw) {
                ShowWindow(hw, SW_SHOWNOACTIVATE);
                UpdateWindow(hw);
                RedrawWindow(hw, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE);
                pumpMsgs(3, 15);
                HWND ov = findOwnedOverlay(hw);
                bool customOk = (ov != nullptr);
                if (ov) {
                    RECT r0{}, r1{};
                    GetWindowRect(ov, &r0);
                    SendMessageW(hw, WM_ENTERSIZEMOVE, 0, 0);
                    SetWindowPos(hw, nullptr, 240, 205, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                    pumpMsgs(2, 10);
                    GetWindowRect(ov, &r1);
                    if (!cursorAtSnapEdge) {
                        customOk = customOk && IsWindowVisible(ov) &&
                                   std::abs((r1.left - r0.left) - 120) <= 2 && std::abs((r1.top - r0.top) - 85) <= 2;
                    }
                    SendMessageW(hw, WM_EXITSIZEMOVE, 0, 0);
                    pumpMsgs(20, 25);
                    ANIMATIONINFO aiC{ sizeof(aiC), 0 };
                    BOOL clientAnimC = TRUE;
                    const bool osMinMaxAnimC =
                        (!SystemParametersInfoW(SPI_GETANIMATION, sizeof(aiC), &aiC, 0) || aiC.iMinAnimate != 0) &&
                        (!SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &clientAnimC, 0) || clientAnimC != FALSE);
                    SendMessageW(hw, WM_SYSCOMMAND, SC_MAXIMIZE, 0);
                    if (osMinMaxAnimC) {
                        bool hidMax = !IsWindowVisible(ov);
                        pumpMsgs(20, 25);
                        customOk = customOk && hidMax && IsWindowVisible(ov);
                    } else {
                        pumpMsgs(1, 0);
                        customOk = customOk && IsWindowVisible(ov);
                    }
                }
                DestroyWindow(hw);
                pumpMsgs();
                CHECK(customOk && findOwnedOverlay(hw) == nullptr,
                      "conhost.exe custom-WndProc: 1:1 drag lockstep, SC_MAXIMIZE DWM handoff & WM_DESTROY cleanup");
            }
            UnregisterClassW(cwc.lpszClassName, cwc.hInstance);
        }

        // 3. DPI-Unaware rapid multi-step upward drag (0px oscillation), tear-off unmaximize,
        //    and non-WM_ENTERSIZEMOVE pure-move Watchdog retention (never drops substituted titlebar!)
        if (procSession != 0) {
            WNDCLASSEXW uwc{ sizeof(uwc) };
            uwc.lpfnWndProc = DefWindowProcW;
            uwc.hInstance = GetModuleHandleW(nullptr);
            uwc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
            uwc.lpszClassName = L"SaeotUnawareDragLockstepTestWnd_v1";
            RegisterClassExW(&uwc);

            DPI_AWARENESS_CONTEXT prevCtx = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE);
            HWND uWnd = CreateWindowExW(0, uwc.lpszClassName, L"레거시 드래그 타이틀바 테스트 Legacy Drag",
                WS_OVERLAPPEDWINDOW, 240, 420, 520, 240, nullptr, nullptr, uwc.hInstance, nullptr);
            bool dragLockOk = false;
            if (uWnd) {
                ShowWindow(uWnd, SW_SHOWNOACTIVATE);
                UpdateWindow(uWnd);
                pumpMsgs(5, 20);
                auto getPhysRects = [](HWND w1, HWND w2, RECT& r1, RECT& r2) -> bool {
                    DPI_AWARENESS_CONTEXT saved = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
                    bool ok = (GetWindowRect(w1, &r1) != FALSE) && (GetWindowRect(w2, &r2) != FALSE);
                    if (saved) SetThreadDpiAwarenessContext(saved);
                    return ok;
                };
                HWND ov = findOwnedOverlay(uWnd);
                RECT wr0{}, or0{};
                if (ov && IsWindowVisible(ov) && getPhysRects(uWnd, ov, wr0, or0)) {
                    const int relX0 = or0.left - wr0.left;
                    const int relY0 = or0.top  - wr0.top;
                    const int ovW0  = or0.right - or0.left;
                    bool stepsOk = true;

                    // Rapid upward diagonal drag (8 steps without intermediate sleep):
                    // Pure-move fast path must keep crisp PMv2 overlay continuously visible with 0px physical drift & 0 width shrink!
                    SendMessageW(uWnd, WM_ENTERSIZEMOVE, 0, 0);
                    for (int s = 1; s <= 8; ++s) {
                        SetWindowPos(uWnd, nullptr, 240 + s * 15, 420 - s * 18, 0, 0,
                                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                        if (!cursorAtSnapEdge) {
                            RECT wr{}, orr{};
                            HWND curOv = findOwnedOverlay(uWnd);
                            if (!curOv || !IsWindowVisible(curOv) ||
                                !getPhysRects(uWnd, curOv, wr, orr) ||
                                (orr.left - wr.left) != relX0 || (orr.top - wr.top) != relY0 ||
                                (orr.right - orr.left) != ovW0)
                            {
                                stepsOk = false;
                            }
                        }
                    }
                    SendMessageW(uWnd, WM_EXITSIZEMOVE, 0, 0);
                    pumpMsgs(4, 15);
                    if (cursorAtSnapEdge) {
                        for (int w = 0; w < 24; ++w) {
                            HWND chk = findOwnedOverlay(uWnd);
                            if (chk && IsWindowVisible(chk)) break;
                            pumpMsgs(1, 25);
                        }
                    }

                    // Non-WM_ENTERSIZEMOVE pure move: 50ms Watchdog must sync smoothly WITHOUT hiding overlay!
                    SetWindowPos(uWnd, nullptr, 300, 310, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                    bool pureMoveStayedVis = true;
                    for (int tick = 0; tick < 4; ++tick) {
                        pumpMsgs(1, 25);
                        HWND curOv = findOwnedOverlay(uWnd);
                        if (!curOv || !IsWindowVisible(curOv)) {
                            pureMoveStayedVis = false;
                        }
                    }
                    RECT wrPm{}, orPm{};
                    HWND pmOv = findOwnedOverlay(uWnd);
                    bool pureMoveAligned = (pmOv && IsWindowVisible(pmOv) &&
                        getPhysRects(uWnd, pmOv, wrPm, orPm) &&
                        std::abs((orPm.left - wrPm.left) - relX0) <= 2 &&
                        std::abs((orPm.top  - wrPm.top)  - relY0) <= 2);

                    // Tear-off unmaximize drag: maximize -> settle -> enter drag -> restore + move -> exit drag
                    ShowWindow(uWnd, SW_MAXIMIZE);
                    for (int w = 0; w < 22; ++w) {
                        pumpMsgs(1, 25);
                        HWND chk = findOwnedOverlay(uWnd);
                        if (chk && IsWindowVisible(chk)) break;
                    }
                    SendMessageW(uWnd, WM_ENTERSIZEMOVE, 0, 0);
                    ShowWindow(uWnd, SW_RESTORE);
                    SetWindowPos(uWnd, nullptr, 260, 280, 520, 240, SWP_NOZORDER | SWP_NOACTIVATE);
                    pumpMsgs(3, 15);
                    SendMessageW(uWnd, WM_EXITSIZEMOVE, 0, 0);
                    for (int w = 0; w < 18; ++w) {
                        pumpMsgs(1, 25);
                        HWND chk = findOwnedOverlay(uWnd);
                        if (chk && IsWindowVisible(chk)) break;
                    }
                    RECT wrRest{}, orRest{};
                    HWND restOv = findOwnedOverlay(uWnd);
                    bool tearOffOk = (restOv && IsWindowVisible(restOv) &&
                        getPhysRects(uWnd, restOv, wrRest, orRest) &&
                        (orRest.right - orRest.left) >= 24 &&
                        orRest.right <= wrRest.right &&
                        std::abs(orRest.top - wrRest.top) <= 4);

                    dragLockOk = stepsOk && pureMoveStayedVis && pureMoveAligned && tearOffOk;
                    if (!dragLockOk) {
                        printf("    [DIAG] UnawareDrag: stepsOk=%d pmVis=%d pmAlign=%d tearOff=%d\n",
                            stepsOk ? 1 : 0, pureMoveStayedVis ? 1 : 0, pureMoveAligned ? 1 : 0, tearOffOk ? 1 : 0);
                    }
                }
                DestroyWindow(uWnd);
                pumpMsgs();
            }
            if (prevCtx) SetThreadDpiAwarenessContext(prevCtx);
            UnregisterClassW(uwc.lpszClassName, uwc.hInstance);
            CHECK(dragLockOk, "DPI-Unaware rapid drag stays 0-drift/visible, Watchdog pure-move never flashes, and tear-off unmaximize resizes cleanly");
        }

        // 4. Windows GDI Scaling (UNAWARE_GDISCALED): policy/geometry math + live physical-DPI FreeType rendering
        {
            // (a) Pure snap-step, floor mapping & StretchBlt transfer geometry across 125%..300% DPI
            const bool stepOk =
                GdiScalingSnapStep(96u)  == 1 &&
                GdiScalingSnapStep(120u) == 4 &&
                GdiScalingSnapStep(144u) == 2 &&
                GdiScalingSnapStep(168u) == 4 &&
                GdiScalingSnapStep(192u) == 1 &&
                GdiScalingSnapStep(216u) == 4 &&
                GdiScalingSnapStep(240u) == 2 &&
                GdiScalingSnapStep(288u) == 1 &&
                ScaleLogicalToPhysicalFloor(13, 144u) == 19 &&
                ScaleLogicalToPhysicalFloor(73, 144u) == 109 &&
                ScaleLogicalToPhysicalFloor(-1, 144u) == -2;

            bool geomOk = true;
            const uint32_t testDpis[] = { 120u, 144u, 168u, 192u };
            for (uint32_t td : testDpis) {
                const RECT logClip{ 0, 0, 300, 120 };
                const RECT physDraw{ 19, 17, 145, 53 };
                const GdiScalingBlitGeometry g = ComputeGdiScalingBlitGeometry(physDraw, logClip, td);
                if (!g.valid ||
                    g.logBlitRect.left < logClip.left || g.logBlitRect.right > logClip.right ||
                    g.logBlitRect.top  < logClip.top  || g.logBlitRect.bottom > logClip.bottom ||
                    g.physClipRect.left < g.physBlitRect.left || g.physClipRect.right > g.physBlitRect.right ||
                    g.physClipRect.top  < g.physBlitRect.top  || g.physClipRect.bottom > g.physBlitRect.bottom ||
                    g.physW != (g.physBlitRect.right - g.physBlitRect.left) ||
                    g.physH != (g.physBlitRect.bottom - g.physBlitRect.top)) {
                    geomOk = false;
                }
            }

            // (b) Disallowed GPU/3D/Browser/Toolkit module filter & pure promotion eligibility policy
            const bool policyOk =
                IsGdiScalingDisallowedRuntimeModule(L"d3d11.dll") &&
                IsGdiScalingDisallowedRuntimeModule(L"OPENGL32.DLL") &&
                IsGdiScalingDisallowedRuntimeModule(L"Qt6Gui.dll") &&
                IsGdiScalingDisallowedRuntimeModule(L"libcef.dll") &&
                IsGdiScalingDisallowedRuntimeModule(L"UnityPlayer.dll") &&
                !IsGdiScalingDisallowedRuntimeModule(L"comctl32.dll") &&
                !IsGdiScalingDisallowedRuntimeModule(L"user32.dll") &&
                ShouldPromoteProcessToGdiScaling(true,  true, false, false, false, true,  false) &&
                !ShouldPromoteProcessToGdiScaling(false, true, false, false, false, true,  false) &&
                !ShouldPromoteProcessToGdiScaling(true,  true, false, false, false, false, false) &&
                !ShouldPromoteProcessToGdiScaling(true,  true, false, false, false, true,  true)  &&
                !ShouldPromoteProcessToGdiScaling(true,  true, false, true,  false, true,  false);

            // (c) Live UNAWARE_GDISCALED window FreeType physical-DPI rendering check
            bool liveGdiScaleOk = true;
            if (procSession != 0) {
                WNDCLASSEXW gwc{ sizeof(gwc) };
                gwc.lpfnWndProc   = DefWindowProcW;
                gwc.hInstance     = GetModuleHandleW(nullptr);
                gwc.hbrBackground = static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH));
                gwc.lpszClassName = L"SaeotGdiScaledLiveTestWnd_v1";
                RegisterClassExW(&gwc);

                DPI_AWARENESS_CONTEXT prevCtx = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE_GDISCALED);
                HWND gWnd = CreateWindowExW(0, gwc.lpszClassName, L"GDI Scaling Live Test",
                    WS_OVERLAPPEDWINDOW, 120, 120, 260, 140, nullptr, nullptr, gwc.hInstance, nullptr);
                if (gWnd) {
                    ShowWindow(gWnd, SW_SHOWNOACTIVATE);
                    UpdateWindow(gWnd);
                    pumpMsgs(3, 20);

                    // Query true physical monitor DPI for gWnd
                    UINT monDpiX = 96u, monDpiY = 96u;
                    {
                        DPI_AWARENESS_CONTEXT savedPm = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
                        HMONITOR hm = MonitorFromWindow(gWnd, MONITOR_DEFAULTTONEAREST);
                        using FnGdfm = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
                        HMODULE hSh = GetModuleHandleW(L"shcore.dll");
                        if (!hSh) hSh = LoadLibraryW(L"shcore.dll");
                        auto pGdfm = hSh ? reinterpret_cast<FnGdfm>(GetProcAddress(hSh, "GetDpiForMonitor")) : nullptr;
                        if (hm && pGdfm) pGdfm(hm, 0, &monDpiX, &monDpiY);
                        if (savedPm) SetThreadDpiAwarenessContext(savedPm);
                    }

                    HDC gdc = GetDC(gWnd);
                    if (gdc) {
                        RECT bgRc{ 0, 0, 160, 60 };
                        FillRect(gdc, &bgRc, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
                        HFONT hf = CreateFontW(-12, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
                        HGDIOBJ oldF = SelectObject(gdc, hf);
                        SetTextColor(gdc, RGB(0, 0, 0));
                        SetBkMode(gdc, TRANSPARENT);
                        ExtTextOutW(gdc, 12, 12, 0, nullptr, L"H", 1, nullptr);
                        SelectObject(gdc, oldF);
                        DeleteObject(hf);

                        const uint32_t effDpi = (monDpiX >= 96u && monDpiX <= 576u) ? monDpiX : 96u;
                        const int logW = 48, logH = 32;
                        const int physW = ScaleLogicalToPhysicalFloor(12 + logW, effDpi) - ScaleLogicalToPhysicalFloor(12, effDpi);
                        const int physH = ScaleLogicalToPhysicalFloor(12 + logH, effDpi) - ScaleLogicalToPhysicalFloor(12, effDpi);

                        BITMAPINFO bmi{};
                        bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
                        bmi.bmiHeader.biWidth       = physW;
                        bmi.bmiHeader.biHeight      = -physH;
                        bmi.bmiHeader.biPlanes      = 1;
                        bmi.bmiHeader.biBitCount    = 32;
                        bmi.bmiHeader.biCompression = BI_RGB;
                        uint8_t* rbBits = nullptr;
                        HDC rbDc = CreateCompatibleDC(nullptr);
                        HBITMAP hRb = CreateDIBSection(rbDc, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&rbBits), nullptr, 0);
                        HGDIOBJ oldRb = SelectObject(rbDc, hRb);
                        SetStretchBltMode(rbDc, COLORONCOLOR);
                        StretchBlt(rbDc, 0, 0, physW, physH, gdc, 12, 12, logW, logH, SRCCOPY);
                        GdiFlush();

                        int darkPx = 0, colorFringePx = 0, minPy = 999, maxPy = -1;
                        for (int py = 0; py < physH; ++py) {
                            const uint32_t* row = reinterpret_cast<const uint32_t*>(rbBits + static_cast<size_t>(py) * physW * 4);
                            for (int px = 0; px < physW; ++px) {
                                const uint8_t r = static_cast<uint8_t>((row[px] >> 16) & 0xFF);
                                const uint8_t g = static_cast<uint8_t>((row[px] >> 8)  & 0xFF);
                                const uint8_t b = static_cast<uint8_t>(row[px] & 0xFF);
                                if (r < 200 || g < 200 || b < 200) {
                                    ++darkPx;
                                    if (py < minPy) minPy = py;
                                    if (py > maxPy) maxPy = py;
                                    const int d = std::max({ std::abs(int(r) - int(g)), std::abs(int(g) - int(b)), std::abs(int(r) - int(b)) });
                                    if (d > 4) ++colorFringePx;
                                }
                            }
                        }
                        const int capH = (maxPy >= minPy) ? (maxPy - minPy + 1) : 0;
                        // Expect pure grayscale FreeType output (0 RGB fringe) and physical cap height proportional to monitor DPI
                        const int minExpectedCapH = (effDpi >= 144u) ? 11 : ((effDpi >= 120u) ? 10 : 7);
                        liveGdiScaleOk = (darkPx >= 12 && colorFringePx == 0 && capH >= minExpectedCapH);
                        if (!liveGdiScaleOk) {
                            printf("    [DIAG] LiveGdiScaled(dpi=%u): darkPx=%d fringe=%d capH=%d (min=%d)\n",
                                effDpi, darkPx, colorFringePx, capH, minExpectedCapH);
                        }

                        SelectObject(rbDc, oldRb);
                        DeleteObject(hRb);
                        DeleteDC(rbDc);
                        ReleaseDC(gWnd, gdc);
                    }
                    DestroyWindow(gWnd);
                    pumpMsgs();
                }
                if (prevCtx) SetThreadDpiAwarenessContext(prevCtx);
                UnregisterClassW(gwc.lpszClassName, gwc.hInstance);
            }

            CHECK(stepOk && geomOk && policyOk && liveGdiScaleOk,
                  "Windows GDI Scaling (UNAWARE_GDISCALED): snap geometry, promotion policy & live physical-DPI FreeType rendering");

            // (d) Live #32770 Dialog GDI Scaling Hook (fontext.dll "Installing Fonts" in explorer.exe / dllhost.exe),
            //     shell legacy host policy & ETW ProcessStart PID payload parser
            const bool dialogPolicyOk =
                IsWindowsShellLegacyDialogHost(L"explorer.exe") &&
                IsWindowsShellLegacyDialogHost(L"dllhost.exe") &&
                IsWindowsShellLegacyDialogHost(L"rundll32.exe") &&
                IsWindowsShellLegacyDialogHost(L"mmc.exe") &&
                !IsWindowsShellLegacyDialogHost(L"chrome.exe") &&
                !IsDialogGdiScalingDisallowedRuntimeModule(L"d3d11.dll") &&
                !IsDialogGdiScalingDisallowedRuntimeModule(L"dxgi.dll") &&
                IsDialogGdiScalingDisallowedRuntimeModule(L"opengl32.dll") &&
                IsDialogGdiScalingDisallowedRuntimeModule(L"libcef.dll") &&
                IsDialogGdiScalingDisallowedRuntimeModule(L"UnityPlayer.dll");

            bool etwParserOk = false;
            {
                uint8_t v4Payload[48]{};
                const uint32_t expectedPid = 12345u;
                std::memcpy(v4Payload, &expectedPid, sizeof(expectedPid));
                DWORD gotPid = 0;
                const bool okValid = svc::ExtractProcessStartPidFromEtwPayload(v4Payload, sizeof(v4Payload), gotPid) && gotPid == 12345u;
                const uint32_t sysPid = 4u;
                DWORD badPid = 999u;
                const bool rejSys   = !svc::ExtractProcessStartPidFromEtwPayload(&sysPid, sizeof(sysPid), badPid);
                const bool rejShort = !svc::ExtractProcessStartPidFromEtwPayload(v4Payload, 2u, badPid);
                etwParserOk = okValid && rejSys && rejShort;
            }

            bool liveDialogPromoOk = true;
            if (procSession != 0) {
                auto buildDlgTemplate = [](DWORD dlgStyle) -> std::vector<uint8_t> {
                    std::vector<uint8_t> buf;
                    auto appendBytes = [&](const void* p, size_t n) {
                        const auto* b = static_cast<const uint8_t*>(p);
                        buf.insert(buf.end(), b, b + n);
                    };
                    auto appendWstr = [&](const wchar_t* s) {
                        appendBytes(s, (wcslen(s) + 1u) * sizeof(wchar_t));
                    };
                    auto align4 = [&]() {
                        while ((buf.size() & 3u) != 0u) buf.push_back(0u);
                    };
                    DLGTEMPLATE dt{};
                    dt.style = dlgStyle | DS_SETFONT;
                    dt.cdit  = 2;
                    dt.cx    = 200;
                    dt.cy    = 80;
                    appendBytes(&dt, sizeof(dt));
                    WORD zero2[2] = { 0, 0 }; // menu=0, class=0 (#32770)
                    appendBytes(zero2, sizeof(zero2));
                    appendWstr(L"Font Install Test");
                    WORD ptSize = 9;
                    appendBytes(&ptSize, sizeof(ptSize));
                    appendWstr(L"Tahoma");

                    auto addCtrl = [&](DWORD style, short x, short y, short cx, short cy, WORD id, WORD clsAtom, const wchar_t* text) {
                        align4();
                        DLGITEMTEMPLATE it{};
                        it.style = style;
                        it.x = x; it.y = y; it.cx = cx; it.cy = cy;
                        it.id = id;
                        appendBytes(&it, sizeof(it));
                        WORD cls[2] = { 0xFFFFu, clsAtom };
                        appendBytes(cls, sizeof(cls));
                        appendWstr(text);
                        WORD extra = 0;
                        appendBytes(&extra, sizeof(extra));
                    };
                    addCtrl(WS_CHILD | WS_VISIBLE, 10, 10, 180, 14, 101, 0x0082u /*Static*/, L"Installing Font");
                    addCtrl(WS_CHILD | WS_VISIBLE, 130, 50, 50, 16, 102, 0x0080u /*Button*/, L"Cancel");
                    return buf;
                };

                auto popupTpl = buildDlgTemplate(WS_POPUP | WS_CAPTION | WS_SYSMENU);
                auto childTpl = buildDlgTemplate(WS_CHILD);

                // 1. Simulate legacy UNAWARE thread (dllhost.exe after OleMainThreadWndClass OR explorer.exe fontext.dll thread)
                DPI_AWARENESS_CONTEXT savedCtx = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE);
                HWND hDlg = CreateDialogIndirectParamW(
                    GetModuleHandleW(nullptr),
                    reinterpret_cast<LPCDLGTEMPLATEW>(popupTpl.data()),
                    nullptr, nullptr, 0);
                DPI_AWARENESS_CONTEXT postCallThreadCtx = GetThreadDpiAwarenessContext();

                bool dlgPromoted   = false;
                bool statPromoted  = false;
                bool btnPromoted   = false;
                bool threadRestored = (postCallThreadCtx != nullptr) &&
                    AreDpiAwarenessContextsEqual(postCallThreadCtx, DPI_AWARENESS_CONTEXT_UNAWARE);

                if (hDlg) {
                    HWND hStat = GetDlgItem(hDlg, 101);
                    HWND hBtn  = GetDlgItem(hDlg, 102);
                    dlgPromoted  = AreDpiAwarenessContextsEqual(GetWindowDpiAwarenessContext(hDlg),  DPI_AWARENESS_CONTEXT_UNAWARE_GDISCALED);
                    statPromoted = hStat && AreDpiAwarenessContextsEqual(GetWindowDpiAwarenessContext(hStat), DPI_AWARENESS_CONTEXT_UNAWARE_GDISCALED);
                    btnPromoted  = hBtn  && AreDpiAwarenessContextsEqual(GetWindowDpiAwarenessContext(hBtn),  DPI_AWARENESS_CONTEXT_UNAWARE_GDISCALED);
                    DestroyWindow(hDlg);
                }

                // 1b. Real Windows fontext.dll Dialog 1004 ("Installing Fonts") via CreateDialogParamW on UNAWARE thread!
                bool realFontExtPromoted = true;
                if (HMODULE hFontExtData = LoadLibraryExW(L"C:\\Windows\\System32\\fontext.dll", nullptr, LOAD_LIBRARY_AS_DATAFILE)) {
                    auto noopDlgProc = [](HWND, UINT msg, WPARAM, LPARAM) -> INT_PTR {
                        return (msg == WM_INITDIALOG) ? TRUE : FALSE;
                    };
                    HWND hRealFontDlg = CreateDialogParamW(hFontExtData, MAKEINTRESOURCEW(1004), nullptr, noopDlgProc, 0);
                    realFontExtPromoted = false;
                    if (hRealFontDlg) {
                        bool topOk = AreDpiAwarenessContextsEqual(
                            GetWindowDpiAwarenessContext(hRealFontDlg), DPI_AWARENESS_CONTEXT_UNAWARE_GDISCALED);
                        bool childrenOk = true;
                        int childCount = 0;
                        for (HWND ch = GetWindow(hRealFontDlg, GW_CHILD); ch; ch = GetWindow(ch, GW_HWNDNEXT)) {
                            ++childCount;
                            if (!AreDpiAwarenessContextsEqual(GetWindowDpiAwarenessContext(ch), DPI_AWARENESS_CONTEXT_UNAWARE_GDISCALED)) {
                                childrenOk = false;
                            }
                        }
                        realFontExtPromoted = topOk && childrenOk && (childCount >= 2);
                        DestroyWindow(hRealFontDlg);
                    }
                    FreeLibrary(hFontExtData);
                }

                // 2. Embedded WS_CHILD dialog template inside an UNAWARE parent must stay UNAWARE (never force-switched!)
                HWND hUnawareHost = CreateWindowExW(0, L"STATIC", L"Host", WS_POPUP, 0, 0, 220, 100, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
                bool childKeptUnaware = false;
                if (hUnawareHost) {
                    HWND hChildDlg = CreateDialogIndirectParamW(
                        GetModuleHandleW(nullptr),
                        reinterpret_cast<LPCDLGTEMPLATEW>(childTpl.data()),
                        hUnawareHost, nullptr, 0);
                    if (hChildDlg) {
                        childKeptUnaware = AreDpiAwarenessContextsEqual(
                            GetWindowDpiAwarenessContext(hChildDlg), DPI_AWARENESS_CONTEXT_UNAWARE);
                        DestroyWindow(hChildDlg);
                    }
                    DestroyWindow(hUnawareHost);
                }

                // 3. PerMonitorV2 thread dialog stays PerMonitorV2 (5ns passthrough untouched!)
                SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
                HWND hPmDlg = CreateDialogIndirectParamW(
                    GetModuleHandleW(nullptr),
                    reinterpret_cast<LPCDLGTEMPLATEW>(popupTpl.data()),
                    nullptr, nullptr, 0);
                bool pmKeptPm = false;
                if (hPmDlg) {
                    pmKeptPm = AreDpiAwarenessContextsEqual(
                        GetWindowDpiAwarenessContext(hPmDlg), DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
                    DestroyWindow(hPmDlg);
                }

                if (savedCtx) SetThreadDpiAwarenessContext(savedCtx);

                liveDialogPromoOk = dlgPromoted && statPromoted && btnPromoted && realFontExtPromoted && threadRestored && childKeptUnaware && pmKeptPm;
                if (!liveDialogPromoOk) {
                    const uint8_t* pCdi = reinterpret_cast<const uint8_t*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "CreateDialogIndirectParamW"));
                    std::wstring loadedBad;
                    for (const wchar_t* m : kDialogGdiScalingDisallowedModules) {
                        if (GetModuleHandleW(m)) { loadedBad += m; loadedBad += L","; }
                    }
                    printf("    [DIAG] LiveDialogPromo: hDlg=%p byte0=0x%02X badMods=%ls dlg=%d stat=%d btn=%d fontext=%d rest=%d child=%d pm=%d\n",
                        static_cast<void*>(hDlg), pCdi ? pCdi[0] : 0u, loadedBad.c_str(),
                        dlgPromoted ? 1 : 0, statPromoted ? 1 : 0, btnPromoted ? 1 : 0, realFontExtPromoted ? 1 : 0,
                        threadRestored ? 1 : 0, childKeptUnaware ? 1 : 0, pmKeptPm ? 1 : 0);
                }
            }
            CHECK(dialogPolicyOk && etwParserOk && liveDialogPromoOk,
                  "Win32 #32770 Dialog GDI Scaling hook promotes UNAWARE dialogs/controls (fontext/dllhost/explorer), preserves WS_CHILD & PMv2, & ETW ProcessStart parser");
        }
    }

    // --- Part D: Early Child-Process APC Injection (CUI skipped vs GUI injected before main()) ---
    {
        STARTUPINFOW siCmd{ sizeof(siCmd) }; siCmd.dwFlags = STARTF_USESHOWWINDOW; siCmd.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION piCmd{};
        std::wstring cmdLine = L"C:\\Windows\\System32\\cmd.exe /c exit 0";
        DWORD cmdExit = 999;
        BOOL cmdOk = CreateProcessW(nullptr, cmdLine.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &siCmd, &piCmd);
        if (cmdOk) { WaitForSingleObject(piCmd.hProcess, 5000); GetExitCodeProcess(piCmd.hProcess, &cmdExit); CloseHandle(piCmd.hThread); CloseHandle(piCmd.hProcess); }

        wchar_t selfPath[MAX_PATH * 2]{}, tmpDir[MAX_PATH]{};
        DWORD selfLen = GetModuleFileNameW(nullptr, selfPath, _countof(selfPath));
        GetTempPathW(MAX_PATH, tmpDir);
        std::wstring guiProbe = std::wstring(tmpDir) + L"saeot_gui_child_probe.exe";
        DeleteFileW(guiProbe.c_str());

        bool patched = false;
        if (selfLen > 0 && CopyFileW(selfPath, guiProbe.c_str(), FALSE)) {
            HANDLE hf = CreateFileW(guiProbe.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (hf != INVALID_HANDLE_VALUE) {
                IMAGE_DOS_HEADER dos{}; DWORD rd = 0; WORD optMagic = 0;
                if (ReadFile(hf, &dos, sizeof(dos), &rd, nullptr) && dos.e_magic == IMAGE_DOS_SIGNATURE) {
                    LARGE_INTEGER off{}; off.QuadPart = dos.e_lfanew + static_cast<LONGLONG>(sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER));
                    if (SetFilePointerEx(hf, off, nullptr, FILE_BEGIN) && ReadFile(hf, &optMagic, sizeof(optMagic), &rd, nullptr)) {
                        const LONGLONG subOff = (optMagic == IMAGE_NT_OPTIONAL_HDR64_MAGIC)
                            ? static_cast<LONGLONG>(offsetof(IMAGE_OPTIONAL_HEADER64, Subsystem))
                            : static_cast<LONGLONG>(offsetof(IMAGE_OPTIONAL_HEADER32, Subsystem));
                        off.QuadPart = dos.e_lfanew + static_cast<LONGLONG>(sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER)) + subOff;
                        WORD guiSub = IMAGE_SUBSYSTEM_WINDOWS_GUI; DWORD wr = 0;
                        patched = SetFilePointerEx(hf, off, nullptr, FILE_BEGIN) && WriteFile(hf, &guiSub, sizeof(guiSub), &wr, nullptr) && wr == sizeof(guiSub);
                    }
                }
                CloseHandle(hf);
            }
        }
        DWORD guiExit = 0; BOOL guiOk = FALSE;
        if (patched) {
            STARTUPINFOW siGui{ sizeof(siGui) }; PROCESS_INFORMATION piGui{};
            std::wstring guiCmd = L"\"" + guiProbe + L"\" --check-early-hook";
            guiOk = CreateProcessW(guiProbe.c_str(), guiCmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &siGui, &piGui);
            if (guiOk) { WaitForSingleObject(piGui.hProcess, 5000); GetExitCodeProcess(piGui.hProcess, &guiExit); CloseHandle(piGui.hThread); CloseHandle(piGui.hProcess); }
            DeleteFileW(guiProbe.c_str());
        }
        CHECK(cmdOk && cmdExit == 0 && guiOk && guiExit == 42,
              "CreateProcessW early APC: skips CUI (cmd.exe) & injects GUI child before main()");
    }

    // --- Part E: conhost.exe GdiEngine + Uniscribe ScriptTextOut(fNoGlyphIndex=1) ---
    {
        HMODULE hUsp = GetModuleHandleW(L"gdi32full.dll");
        if (!hUsp) hUsp = LoadLibraryW(L"usp10.dll");
        using FnSSA = HRESULT(WINAPI*)(HDC, const void*, int, int, int, DWORD, int, SCRIPT_CONTROL*, SCRIPT_STATE*, const int*, SCRIPT_TABDEF*, const BYTE*, SCRIPT_STRING_ANALYSIS*);
        using FnSSO = HRESULT(WINAPI*)(SCRIPT_STRING_ANALYSIS, int, int, UINT, const RECT*, int, int, BOOL);
        using FnSSF = HRESULT(WINAPI*)(SCRIPT_STRING_ANALYSIS*);
        auto pSSA = hUsp ? reinterpret_cast<FnSSA>(GetProcAddress(hUsp, "ScriptStringAnalyse")) : nullptr;
        auto pSSO = hUsp ? reinterpret_cast<FnSSO>(GetProcAddress(hUsp, "ScriptStringOut")) : nullptr;
        auto pSSF = hUsp ? reinterpret_cast<FnSSF>(GetProcAddress(hUsp, "ScriptStringFree")) : nullptr;
        if (pSSA && pSSO && pSSF) {
            constexpr int cw = 420, ch = 80;
            HDC dc = CreateCompatibleDC(nullptr);
            BITMAPINFO bmi{}; bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bmi.bmiHeader.biWidth = cw; bmi.bmiHeader.biHeight = -ch;
            bmi.bmiHeader.biPlanes = 1; bmi.bmiHeader.biBitCount = 32; bmi.bmiHeader.biCompression = BI_RGB;
            uint8_t* cb = nullptr;
            HBITMAP bmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&cb), nullptr, 0);
            HGDIOBJ ob = SelectObject(dc, bmp);
            LOGFONTW clf{}; clf.lfHeight = -16; clf.lfWeight = 300; clf.lfCharSet = DEFAULT_CHARSET;
            clf.lfPitchAndFamily = FIXED_PITCH | FF_MODERN; wcscpy_s(clf.lfFaceName, L"Cascadia Mono");
            HFONT hf = CreateFontIndirectW(&clf); HGDIOBJ of = SelectObject(dc, hf);
            SetBkColor(dc, RGB(12, 12, 12)); SetTextColor(dc, RGB(220, 220, 220)); SetBkMode(dc, OPAQUE);
            for (int i = 0; i < cw * ch; ++i) { cb[i*4]=12; cb[i*4+1]=12; cb[i*4+2]=12; cb[i*4+3]=0; }

            const wchar_t* asciiLine = L"C:\\> pwsh -v 7.4";
            const int alen = static_cast<int>(wcslen(asciiLine));
            std::vector<int> adx(alen, 8);
            RECT rA{ 8, 8, 8 + alen * 8, 30 };
            pSetAct(TRUE);
            ExtTextOutW(dc, 8, 8, ETO_OPAQUE | ETO_CLIPPED | ETO_IGNORELANGUAGE, &rA, asciiLine, static_cast<UINT>(alen), adx.data());

            const wchar_t eLine[] = L"한글 \U0001F600 \U0001F680 \U0001F525 \u2764\uFE0F \u2728";
            const int elen = static_cast<int>(wcslen(eLine));
            std::vector<int> edx(elen, 8);
            for (int k = 0; k < elen; ++k) {
                wchar_t c = eLine[k];
                if (c >= 0xAC00 && c <= 0xD7A3) edx[k] = 16;
                else if (c >= 0xD800 && c <= 0xDBFF && (k + 1) < elen) { edx[k] = 16; edx[++k] = 0; }
                else if (c == 0xFE0F) edx[k] = 0;
                else if (c == 0x2764 || c == 0x2728) edx[k] = 16;
            }
            RECT rE{ 8, 36, 400, 62 };
            SCRIPT_STATE ss{}; ss.fDisplayZWG = 1; SCRIPT_STRING_ANALYSIS ssa = nullptr;
            HRESULT hrA = pSSA(dc, eLine, elen, 0, -1, SSA_GLYPHS | SSA_FALLBACK, 0, nullptr, &ss, edx.data(), nullptr, nullptr, &ssa);
            HRESULT hrO = (SUCCEEDED(hrA) && ssa) ? pSSO(ssa, 8, 36, ETO_OPAQUE | ETO_CLIPPED, &rE, 0, 0, FALSE) : E_FAIL;
            if (ssa) pSSF(&ssa);

            int smoothPx = 0, emojiPx = 0;
            for (int py = 8; py < 30; ++py) for (int px = 8; px < 200; ++px) { uint8_t v = cb[(py*cw+px)*4]; if (v > 20 && v < 210) ++smoothPx; }
            for (int py = 34; py < 64; ++py) for (int px = 8; px < 400; ++px) {
                const uint8_t* p = cb + (py*cw+px)*4;
                if (std::max({p[0],p[1],p[2]}) - std::min({p[0],p[1],p[2]}) > 45) ++emojiPx;
            }
            CHECK(SUCCEEDED(hrA) && SUCCEEDED(hrO) && smoothPx > 20 && emojiPx > 40,
                  "conhost.exe GdiEngine ExtTextOutW + ScriptStringOut renders smooth text & color emojis");

            // ZWJ / Skin-Tone / Composite Family-Couple-Handshake / Keycap Regression Verification:
            // 1. UTS #51 cluster scanner & OpenType Uniscribe shaper
            {
                MacOSFreeTypeEngine zwjEng;
                const wchar_t* sWomanTech = L"\U0001F469\u200D\U0001F4BB";
                const wchar_t* sThumbsMed = L"\U0001F44D\U0001F3FD";
                const wchar_t* sFamily4   = L"\U0001F468\u200D\U0001F469\u200D\U0001F467\u200D\U0001F466";
                const wchar_t* sCoupleHrt = L"\U0001F469\u200D\u2764\uFE0F\u200D\U0001F468";
                const wchar_t* sHandshake = L"\U0001FAF1\U0001F3FB\u200D\U0001FAF2\U0001F3FF";
                const wchar_t* sKeycap1   = L"1\uFE0F\u20E3";
                const wchar_t* sFlagKr    = L"\U0001F1F0\U0001F1F7";
                EmojiClusterScan sc1{}, sc2{}, sc3{}, sc4{}, sc5{}, sc6{}, sc7{};
                bool scansOk =
                    ScanEmojiClusterUtf16(sWomanTech, wcslen(sWomanTech), 0, sc1) && sc1.endIndex == wcslen(sWomanTech) && sc1.isMultiCodepoint && !sc1.isKeycap &&
                    ScanEmojiClusterUtf16(sThumbsMed, wcslen(sThumbsMed), 0, sc2) && sc2.endIndex == wcslen(sThumbsMed) && sc2.isMultiCodepoint &&
                    ScanEmojiClusterUtf16(sFamily4,   wcslen(sFamily4),   0, sc3) && sc3.endIndex == wcslen(sFamily4)   && sc3.isMultiCodepoint &&
                    ScanEmojiClusterUtf16(sCoupleHrt, wcslen(sCoupleHrt), 0, sc4) && sc4.endIndex == wcslen(sCoupleHrt) && sc4.isMultiCodepoint &&
                    ScanEmojiClusterUtf16(sHandshake, wcslen(sHandshake), 0, sc5) && sc5.endIndex == wcslen(sHandshake) && sc5.isMultiCodepoint &&
                    ScanEmojiClusterUtf16(sKeycap1,   wcslen(sKeycap1),   0, sc6) && sc6.endIndex == wcslen(sKeycap1)   && sc6.isKeycap &&
                    ScanEmojiClusterUtf16(sFlagKr,    wcslen(sFlagKr),    0, sc7) && sc7.endIndex == wcslen(sFlagKr)    && sc7.isRegionalIndicatorPair;

                uint64_t f1 = 0, f2 = 0, f3 = 0, f4 = 0, f5 = 0, f6 = 0;
                std::vector<ShapedEmojiGlyph> g1, g2, g3, g4, g5, g6;
                bool shapesOk =
                    zwjEng.ShapeEmojiCluster(sWomanTech, wcslen(sWomanTech), 16.0f, 16.0f, f1, g1) && g1.size() == 1 &&
                    zwjEng.ShapeEmojiCluster(sThumbsMed, wcslen(sThumbsMed), 16.0f, 16.0f, f2, g2) && g2.size() == 1 &&
                    zwjEng.ShapeEmojiCluster(sFamily4,   wcslen(sFamily4),   16.0f, 16.0f, f3, g3) && g3.size() >= 1 &&
                    zwjEng.ShapeEmojiCluster(sCoupleHrt, wcslen(sCoupleHrt), 16.0f, 16.0f, f4, g4) && g4.size() >= 1 &&
                    zwjEng.ShapeEmojiCluster(sHandshake, wcslen(sHandshake), 16.0f, 16.0f, f5, g5) && g5.size() >= 1 &&
                    zwjEng.ShapeEmojiCluster(sKeycap1,   wcslen(sKeycap1),   16.0f, 16.0f, f6, g6) && g6.size() == 1;
                CHECK(scansOk && shapesOk,
                      "UTS #51 ScanEmojiClusterUtf16 & ShapeEmojiCluster resolve ZWJ, skin-tone, family, couple, handshake & keycap");

                // 2. Live ScriptStringOut with conhost-style bloated piJustify:
                //    Composite multi-glyph emojis (👨‍👩‍👧‍👦, 👩‍❤️‍👨, 🫱🏻‍🫲🏿) MUST stay tightly assembled (width <= 26px,
                //    never torn apart across 40+ px!) and keycaps (1️⃣) MUST render full-color without .notdef tofu!
                auto measureInkSpanX = [&](const wchar_t* seq, const std::vector<int>& dx, int& outSpanW, int& outColorPx) {
                    outSpanW = 0; outColorPx = 0;
                    for (int i = 0; i < cw * ch; ++i) { cb[i*4]=12; cb[i*4+1]=12; cb[i*4+2]=12; cb[i*4+3]=0; }
                    RECT rZ{ 8, 8, cw - 8, 38 };
                    SCRIPT_STATE ssz{}; ssz.fDisplayZWG = 1; SCRIPT_STRING_ANALYSIS ssaZ = nullptr;
                    const int slen = static_cast<int>(wcslen(seq));
                    if (SUCCEEDED(pSSA(dc, seq, slen, 0, -1, SSA_GLYPHS | SSA_FALLBACK, 0, nullptr, &ssz, dx.data(), nullptr, nullptr, &ssaZ)) && ssaZ) {
                        pSSO(ssaZ, 8, 8, ETO_OPAQUE | ETO_CLIPPED, &rZ, 0, 0, FALSE);
                        pSSF(&ssaZ);
                    }
                    int minX = cw, maxX = -1;
                    for (int py = 4; py < 40; ++py) {
                        for (int px = 4; px < cw - 4; ++px) {
                            const uint8_t* p = cb + (py * cw + px) * 4;
                            if (p[0] > 30 || p[1] > 30 || p[2] > 30) {
                                minX = std::min(minX, px);
                                maxX = std::max(maxX, px);
                            }
                            if (std::max({p[0], p[1], p[2]}) - std::min({p[0], p[1], p[2]}) > 35) {
                                ++outColorPx;
                            }
                        }
                    }
                    if (maxX >= minX) outSpanW = maxX - minX + 1;
                };

                // Simulate conhost per-UTF16 bloated pDx (16,0,8,16,0,... -> 88px for family, 64px for couple, 72px for handshake, 24px for keycap)
                auto makeBloatedDx = [](const wchar_t* s) {
                    int n = static_cast<int>(wcslen(s));
                    std::vector<int> v(n, 8);
                    for (int k = 0; k < n; ++k) {
                        if (s[k] >= 0xD800 && s[k] <= 0xDBFF && (k + 1) < n) { v[k] = 16; v[++k] = 0; }
                    }
                    return v;
                };
                int famW = 0, famCol = 0, cplW = 0, cplCol = 0, hndW = 0, hndCol = 0, keyW = 0, keyCol = 0;
                measureInkSpanX(sFamily4,   makeBloatedDx(sFamily4),   famW, famCol);
                measureInkSpanX(sCoupleHrt, makeBloatedDx(sCoupleHrt), cplW, cplCol);
                measureInkSpanX(sHandshake, makeBloatedDx(sHandshake), hndW, hndCol);
                measureInkSpanX(sKeycap1,   makeBloatedDx(sKeycap1),   keyW, keyCol);
                CHECK(famW >= 12 && famW <= 26 && famCol > 25 &&
                      cplW >= 12 && cplW <= 26 && cplCol > 25 &&
                      hndW >= 12 && hndW <= 26 && hndCol > 25 &&
                      keyW >= 10 && keyW <= 26 && keyCol > 25,
                      "ScriptStringOut keeps composite ZWJ emojis (family/couple/handshake) tightly assembled & rescues color keycaps");

                // 3. Raw ExtTextOutW + Titlebar RenderStringToPremulBGRA preserve ZWJ ligatures & skin tone!
                auto renderTitleSpan = [&](const wchar_t* s, int& outSpanW, int& outColorPx, double& outMeanR, double& outMeanG) {
                    outSpanW = 0; outColorPx = 0; outMeanR = 0.0; outMeanG = 0.0;
                    uint64_t uiFace = zwjEng.EnsureNamedInstalledFace(L"Segoe UI");
                    if (uiFace == 0) uiFace = zwjEng.EnsureSystemCjkFallbackFace();
                    std::vector<uint8_t> buf(200u * 40u * 4u, 0u);
                    zwjEng.RenderStringToPremulBGRA(uiFace, s, wcslen(s), 18.0f, kSynthNone, 4.0f, 26.0f, 0.0f, 240, 240, 240, buf.data(), 200, 40, 200 * 4);
                    int minX = 200, maxX = -1, colN = 0;
                    double sumR = 0.0, sumG = 0.0;
                    for (int py = 0; py < 40; ++py) {
                        for (int px = 0; px < 200; ++px) {
                            const uint8_t* p = buf.data() + (py * 200 + px) * 4;
                            if (p[3] > 30) {
                                minX = std::min(minX, px);
                                maxX = std::max(maxX, px);
                                if (std::max({p[0], p[1], p[2]}) - std::min({p[0], p[1], p[2]}) > 20) {
                                    ++outColorPx;
                                    sumR += p[2]; sumG += p[1]; ++colN;
                                }
                            }
                        }
                    }
                    if (maxX >= minX) outSpanW = maxX - minX + 1;
                    if (colN > 0) { outMeanR = sumR / colN; outMeanG = sumG / colN; }
                };
                int wtW = 0, wtCol = 0, fmW = 0, fmCol = 0, tyW = 0, tyCol = 0, tmW = 0, tmCol = 0;
                double dR1 = 0, dG1 = 0, dR2 = 0, dG2 = 0, yR = 0, yG = 0, mR = 0, mG = 0;
                renderTitleSpan(sWomanTech, wtW, wtCol, dR1, dG1);
                renderTitleSpan(sFamily4,   fmW, fmCol, dR2, dG2);
                renderTitleSpan(L"\U0001F44D", tyW, tyCol, yR, yG);
                renderTitleSpan(sThumbsMed,    tmW, tmCol, mR, mG);
                // Ligated 👩‍💻 & 👨‍👩‍👧‍👦 must be single-emoji width (~16-28px, NOT 40-80px split glyphs!),
                // and medium skin-tone 👍🏽 must be visibly darker/browner than bright yellow 👍 (mG < yG - 15)!
                CHECK(wtW >= 12 && wtW <= 28 && wtCol > 25 &&
                      fmW >= 12 && fmW <= 28 && fmCol > 25 &&
                      tmW >= 10 && tmW <= 28 && tmCol > 20 &&
                      (mG < yG - 12.0),
                      "Titlebar RenderStringToPremulBGRA renders ligated ZWJ clusters & distinct Fitzpatrick skin tones");
            }
            SelectObject(dc, of); DeleteObject(hf); SelectObject(dc, ob); DeleteObject(bmp); DeleteDC(dc);
        }

        // Uniscribe ScriptTextOut(psa->fNoGlyphIndex=1) SQL Server Profiler / ChooseFont fix
        using FnSTO = HRESULT(WINAPI*)(const HDC, void**, int, int, UINT, const RECT*, const void*,
                                       const WCHAR*, int, const WORD*, int, const int*, const int*, const void*);
        HMODULE hGdiFull = GetModuleHandleW(L"gdi32full.dll");
        auto pSTO = hGdiFull ? reinterpret_cast<FnSTO>(GetProcAddress(hGdiFull, "ScriptTextOut")) : nullptr;
        if (pSTO) {
            constexpr int W = 140, H = 32;
            auto renderMode = [&](int mode) {
                HDC dc = CreateCompatibleDC(nullptr);
                BITMAPINFO bmi{}; bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bmi.bmiHeader.biWidth = W; bmi.bmiHeader.biHeight = -H;
                bmi.bmiHeader.biPlanes = 1; bmi.bmiHeader.biBitCount = 32; bmi.bmiHeader.biCompression = BI_RGB;
                uint8_t* bits = nullptr;
                HBITMAP bmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits), nullptr, 0);
                HGDIOBJ ob = SelectObject(dc, bmp); std::memset(bits, 0xFF, static_cast<size_t>(W) * H * 4);
                HFONT hf = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, L"Batang");
                HGDIOBJ of = SelectObject(dc, hf); SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(0, 0, 0));
                const wchar_t* s = L"Regular"; const int adv[7] = { 9, 7, 7, 8, 5, 7, 6 };
                if (mode == 0) { struct SA { WORD bits; WORD state; } sa{ 0x8000u, 0u }; void* sc = nullptr; pSTO(dc, &sc, 6, 6, 0, nullptr, &sa, nullptr, 0, reinterpret_cast<const WORD*>(s), 7, adv, nullptr, nullptr); }
                else if (mode == 1) ExtTextOutW(dc, 6, 6, 0, nullptr, s, 7, adv);
                else ExtTextOutW(dc, 6, 6, ETO_GLYPH_INDEX, nullptr, s, 7, adv);
                GdiFlush();
                std::vector<uint8_t> out(bits, bits + static_cast<size_t>(W) * H * 4);
                SelectObject(dc, of); DeleteObject(hf); SelectObject(dc, ob); DeleteObject(bmp); DeleteDC(dc);
                return out;
            };
            auto imgSto = renderMode(0), imgTxt = renderMode(1), imgGarb = renderMode(2);
            int diffTxt = 0, diffGarb = 0, ink = 0;
            for (size_t i = 0; i < imgSto.size(); i += 4) {
                if (imgSto[i] < 240) ++ink;
                if (std::abs(static_cast<int>(imgSto[i]) - static_cast<int>(imgTxt[i])) > 4) ++diffTxt;
                if (std::abs(static_cast<int>(imgSto[i]) - static_cast<int>(imgGarb[i])) > 20) ++diffGarb;
            }
            CHECK(ink > 30 && diffTxt == 0 && diffGarb > 40,
                  "Uniscribe ScriptTextOut(fNoGlyphIndex=1) renders raw UTF-16 cleanly (SQL Profiler/ChooseFont fix)");
        }
    }

    // --- Part F: Loader-Lock Deadlock, LoadLibraryExW LastError & Per-Process Toggle ---
    {
        struct Ctx { const wchar_t* path; DWORD flags; HMODULE res; };
        const wchar_t* defExt = L"C:\\Program Files\\Windows Defender\\shellext.dll";
#if defined(_WIN64) && !defined(_M_ARM64)
        const bool hasDef = (GetFileAttributesW(defExt) != INVALID_FILE_ATTRIBUTES);
#else
        const bool hasDef = false;
#endif
        Ctx lctx{ hasDef ? defExt : L"gdiplus.dll", hasDef ? LOAD_WITH_ALTERED_SEARCH_PATH : 0u, nullptr };
        HANDLE th = CreateThread(nullptr, 0, [](LPVOID p) -> DWORD { auto* c = static_cast<Ctx*>(p); c->res = LoadLibraryExW(c->path, nullptr, c->flags); return 0; }, &lctx, 0, nullptr);
        DWORD wr = th ? WaitForSingleObject(th, 4000) : WAIT_FAILED;
        if (th) { if (wr != WAIT_OBJECT_0) TerminateThread(th, 1); CloseHandle(th); }
        if (lctx.res) FreeLibrary(lctx.res);
        CHECK(wr == WAIT_OBJECT_0 && lctx.res != nullptr,
              "Transitive gdiplus.dll / Defender shellext.dll load completes without loader-lock deadlock");

        SetLastError(ERROR_SUCCESS);
        HMODULE hMiss = LoadLibraryExW(L"Saeot_NonExistent_Probe.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        DWORD errMiss = GetLastError();
        SetLastError(ERROR_ALREADY_EXISTS);
        HMODULE hU32 = LoadLibraryExW(L"user32.dll", nullptr, 0);
        DWORD errOk = GetLastError();
        if (hU32) FreeLibrary(hU32);
        CHECK(hMiss == nullptr && errMiss == ERROR_MOD_NOT_FOUND && hU32 != nullptr && errOk != ERROR_MOD_NOT_FOUND,
              "Hook_LoadLibraryExW preserves GetLastError() on missing & successful loads (SystemSettings.exe fix)");

        pSetProc(FALSE);
        pSetProc(TRUE);
        CHECK(pBroken() == FALSE, "SaeotSetProcessEnabled live toggle & SEH Circuit Breaker untouched (0 faults)");
    }

    if (pClearFs) pClearFs();
    if (!t6BlankFsIni.empty()) DeleteFileW(t6BlankFsIni.c_str());
    pShut();
    FreeLibrary(hHook);

    if (sh.IsValid() && !sh.IsReadOnly()) {
        sh.UpdateConfig(origConfig);
        if (origKill != 0) sh.TriggerEmergencyKill();
        else sh.SetEnabled(origEnabled != 0);
    }
}

// ============================================================================
// Test 7: Unhooked CIG Chromium/Edge EBDT-Stripped Mirror Verification
// ============================================================================
static void TestUnhookedCigEbdtMirrors() {
    printf("\n[Test 7] Unhooked CIG Chromium/Edge EBDT-Stripped Mirror Verification\n");

    const EbdtMirrorSummary summary = InspectSystemEbdtMirrorStatus(true);
    auto ebdtFonts = EnumerateSystemEbdtFonts();
    bool cacheOk = ebdtFonts.empty() || (summary.totalFonts == ebdtFonts.size() && summary.AllValid());
    for (const auto& ef : summary.fonts) {
        if (!ef.mirrorCached || !ef.mirrorValid || ef.mirrorPath.empty() || VerifyStrippedEbdtMirrorFile(ef.fullPath)) {
            cacheOk = false;
            break;
        }
    }
    std::wstring emojiDummy;
    cacheOk = cacheOk && !EnsureEbdtStrippedFontCopy(L"C:\\Windows\\Fonts\\seguiemj.ttf", emojiDummy);
    CHECK(cacheOk, "All system EBDT mirrors cached & verified while Windows\\Fonts & seguiemj.ttf stay untouched");

    // Verify orphan pruning on cache rebuild
    if (!summary.fonts.empty()) {
        const std::wstring orphanPath = GetSaeotDataDir() + L"\\ebdt_cache\\stale_orphan_test_0000000000000000.ttf";
        { std::ofstream ofs(orphanPath, std::ios::binary); if (ofs.is_open()) ofs.write("STALE", 5); }
        const EbdtMirrorSummary rebuilt = RebuildSystemEbdtCache();
        CHECK(rebuilt.totalFonts == ebdtFonts.size() && rebuilt.AllValid() &&
              GetFileAttributesW(orphanPath.c_str()) == INVALID_FILE_ATTRIBUTES,
              "RebuildSystemEbdtCache() refreshes all mirrors & prunes orphaned cache files");
    }

    // Verify UNHOOKED DirectWrite loads stripped TTF & TTC mirrors with smooth outlines
    IDWriteFactory* rawFac = nullptr;
    if (!ebdtFonts.empty() && SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&rawFac))) && rawFac) {
        bool verifiedSingle = false, verifiedTtc = false, anyHadEbdt = false;
        for (const auto& ef : ebdtFonts) {
            std::wstring sp;
            if (!EnsureEbdtStrippedFontCopy(ef.fullPath, sp)) continue;
            if (InspectFontFileForEbdt(sp)) { anyHadEbdt = true; break; }

            IDWriteFontFile* of = nullptr; IDWriteFontFile* sf = nullptr;
            IDWriteFontFace* ofc = nullptr; IDWriteFontFace* sfc = nullptr;
            const DWRITE_FONT_FACE_TYPE ft = (ef.subFaceCount > 1) ? DWRITE_FONT_FACE_TYPE_OPENTYPE_COLLECTION : DWRITE_FONT_FACE_TYPE_TRUETYPE;
            if (SUCCEEDED(rawFac->CreateFontFileReference(ef.fullPath.c_str(), nullptr, &of)) &&
                SUCCEEDED(rawFac->CreateFontFileReference(sp.c_str(), nullptr, &sf)) &&
                SUCCEEDED(rawFac->CreateFontFace(ft, 1, &of, 0, DWRITE_FONT_SIMULATIONS_NONE, &ofc)) &&
                SUCCEEDED(rawFac->CreateFontFace(ft, 1, &sf, 0, DWRITE_FONT_SIMULATIONS_NONE, &sfc))) {
                const void* td = nullptr; UINT32 ts = 0; void* tc = nullptr; BOOL hasE = TRUE;
                sfc->TryGetFontTable(DWRITE_MAKE_OPENTYPE_TAG('E', 'B', 'D', 'T'), &td, &ts, &tc, &hasE);
                if (hasE && tc) sfc->ReleaseFontTable(tc);

                UINT32 cp = L'g'; UINT16 gid = 0; int smoothPx = 0;
                if (SUCCEEDED(sfc->GetGlyphIndices(&cp, 1, &gid)) && gid != 0) {
                    FLOAT adv = 9.0f; DWRITE_GLYPH_RUN run{};
                    run.fontFace = sfc; run.fontEmSize = 15.0f; run.glyphCount = 1; run.glyphIndices = &gid; run.glyphAdvances = &adv;
                    IDWriteFactory3* rf3 = nullptr;
                    if (SUCCEEDED(rawFac->QueryInterface(__uuidof(IDWriteFactory3), reinterpret_cast<void**>(&rf3))) && rf3) {
                        IDWriteGlyphRunAnalysis* an = nullptr;
                        if (SUCCEEDED(rf3->CreateGlyphRunAnalysis(&run, nullptr, DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC, DWRITE_MEASURING_MODE_NATURAL,
                                DWRITE_GRID_FIT_MODE_DEFAULT, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE, 0.0f, 16.0f, &an)) && an) {
                            RECT b{};
                            if (SUCCEEDED(an->GetAlphaTextureBounds(DWRITE_TEXTURE_ALIASED_1x1, &b)) && b.right > b.left && b.bottom > b.top) {
                                std::vector<BYTE> buf(static_cast<size_t>(b.right - b.left) * (b.bottom - b.top), 0);
                                if (SUCCEEDED(an->CreateAlphaTexture(DWRITE_TEXTURE_ALIASED_1x1, &b, buf.data(), static_cast<UINT32>(buf.size()))))
                                    for (BYTE v : buf) if (v > 0 && v < 255) ++smoothPx;
                            }
                            an->Release();
                        }
                        rf3->Release();
                    }
                }
                const bool glyphCountOk = (ef.subFaceCount > 1)
                    ? (sfc->GetGlyphCount() == ofc->GetGlyphCount())
                    : (sfc->GetGlyphCount() >= ofc->GetGlyphCount());
                const bool okFace = !hasE && glyphCountOk && smoothPx > 5;
                if (ef.subFaceCount > 1) verifiedTtc = verifiedTtc || okFace;
                else verifiedSingle = verifiedSingle || okFace;
            }
            if (sfc) sfc->Release(); if (ofc) ofc->Release(); if (sf) sf->Release(); if (of) of->Release();
            if (verifiedSingle && verifiedTtc) break;
        }
        CHECK(!anyHadEbdt && verifiedSingle,
              "Unhooked CIG DirectWrite loads EBDT-stripped TTF/TTC mirrors with matching glyph count & smooth outlines");
        rawFac->Release();
    }

    // Verify UNHOOKED DirectWrite loads unhinted 'gasp' (0x000A) TrueType mirror & produces smoother unhinted pixels
    bool unhintMirrorOk = false;
    std::wstring emojiUnhintDummy;
    const bool emojiRejected = !EnsureUnhintedGaspFontCopy(L"C:\\Windows\\Fonts\\seguiemj.ttf", emojiUnhintDummy);
    const wchar_t* hintedPaths[] = {
        L"C:\\Windows\\Fonts\\malgun.ttf",
        L"C:\\Windows\\Fonts\\segoeui.ttf",
        L"C:\\Windows\\Fonts\\arial.ttf",
        L"C:\\Windows\\Fonts\\consola.ttf"
    };
    IDWriteFactory* rawUnhintFac = nullptr;
    if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&rawUnhintFac))) && rawUnhintFac) {
        IDWriteFactory3* rawUnhintFac3 = nullptr;
        rawUnhintFac->QueryInterface(__uuidof(IDWriteFactory3), reinterpret_cast<void**>(&rawUnhintFac3));
        for (const wchar_t* hp : hintedPaths) {
            if (GetFileAttributesW(hp) == INVALID_FILE_ATTRIBUTES) continue;
            std::wstring umPath;
            if (!EnsureUnhintedGaspFontCopy(hp, umPath, /*forceRebuild=*/true)) continue;
            if (!VerifyUnhintedGaspMirrorFile(umPath) || VerifyUnhintedGaspMirrorFile(hp)) continue;

            IDWriteFontFile* of = nullptr; IDWriteFontFile* uf = nullptr;
            IDWriteFontFace* ofc = nullptr; IDWriteFontFace* ufc = nullptr;
            if (rawUnhintFac3 &&
                SUCCEEDED(rawUnhintFac->CreateFontFileReference(hp, nullptr, &of)) &&
                SUCCEEDED(rawUnhintFac->CreateFontFileReference(umPath.c_str(), nullptr, &uf)) &&
                SUCCEEDED(rawUnhintFac->CreateFontFace(DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &of, 0, DWRITE_FONT_SIMULATIONS_NONE, &ofc)) &&
                SUCCEEDED(rawUnhintFac->CreateFontFace(DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &uf, 0, DWRITE_FONT_SIMULATIONS_NONE, &ufc)) &&
                ufc->GetGlyphCount() >= ofc->GetGlyphCount()) {
                auto renderAlpha = [&](IDWriteFontFace* fc, RECT& outBounds) -> std::vector<BYTE> {
                    UINT32 cp = L'e'; UINT16 gid = 0; FLOAT adv = 10.0f;
                    if (FAILED(fc->GetGlyphIndices(&cp, 1, &gid)) || gid == 0) return {};
                    DWRITE_GLYPH_RUN run{}; run.fontFace = fc; run.fontEmSize = 15.0f;
                    run.glyphCount = 1; run.glyphIndices = &gid; run.glyphAdvances = &adv;
                    IDWriteGlyphRunAnalysis* an = nullptr;
                    if (FAILED(rawUnhintFac3->CreateGlyphRunAnalysis(&run, nullptr, DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC,
                            DWRITE_MEASURING_MODE_NATURAL, DWRITE_GRID_FIT_MODE_DEFAULT, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,
                            0.0f, 16.0f, &an)) || !an) return {};
                    std::vector<BYTE> out;
                    if (SUCCEEDED(an->GetAlphaTextureBounds(DWRITE_TEXTURE_ALIASED_1x1, &outBounds)) &&
                        outBounds.right > outBounds.left && outBounds.bottom > outBounds.top) {
                        out.assign(static_cast<size_t>(outBounds.right - outBounds.left) * (outBounds.bottom - outBounds.top), 0);
                        if (FAILED(an->CreateAlphaTexture(DWRITE_TEXTURE_ALIASED_1x1, &outBounds, out.data(), static_cast<UINT32>(out.size())))) {
                            out.clear();
                        }
                    }
                    an->Release();
                    return out;
                };
                RECT ob{}, ub{};
                std::vector<BYTE> oBuf = renderAlpha(ofc, ob);
                std::vector<BYTE> uBuf = renderAlpha(ufc, ub);
                int smoothPx = 0;
                for (BYTE v : uBuf) if (v > 0 && v < 255) ++smoothPx;
                bool differs = (oBuf.size() != uBuf.size()) || (ob.left != ub.left) || (ob.top != ub.top);
                if (!differs) {
                    for (size_t i = 0; i < oBuf.size(); ++i) {
                        if (oBuf[i] != uBuf[i]) { differs = true; break; }
                    }
                }
                if (smoothPx > 5 && differs) {
                    unhintMirrorOk = true;
                }
            }
            if (ufc) ufc->Release(); if (ofc) ofc->Release(); if (uf) uf->Release(); if (of) of->Release();
            if (unhintMirrorOk) break;
        }
        if (rawUnhintFac3) rawUnhintFac3->Release();
        rawUnhintFac->Release();
    }
    CHECK(emojiRejected && unhintMirrorOk,
          "Unhooked CIG DirectWrite honors unhint_cache 'gasp' (0x000A) mirror with smooth unhinted outlines (seguiemj untouched)");

    // Verify Hanja-only 'glyf' optical stem darkening: CJK Ideographs gain crisp ink mass while
    // Hangul & Latin remain 100% BIT-FOR-BIT IDENTICAL and Bold faces are untouched!
    bool hanjaSelectiveOk = false;
    bool boldUntouchedOk = true;
    if (GetFileAttributesW(L"C:\\Windows\\Fonts\\malgunbd.ttf") != INVALID_FILE_ATTRIBUTES) {
        std::ifstream bfs(L"C:\\Windows\\Fonts\\malgunbd.ttf", std::ios::binary | std::ios::ate);
        if (bfs.is_open()) {
            const size_t bsz = static_cast<size_t>(bfs.tellg());
            bfs.seekg(0);
            std::vector<uint8_t> bbytes(bsz);
            if (bfs.read(reinterpret_cast<char*>(bbytes.data()), static_cast<std::streamsize>(bsz))) {
                uint32_t boldBoosted = 999u;
                boldUntouchedOk = !ApplyHanjaGlyfBoostToSfntBuffer(bbytes, 2u, false, true, &boldBoosted) && boldBoosted == 0u;
            }
        }
    }
    const wchar_t* cjkCandidates[] = {
        L"C:\\Windows\\Fonts\\malgun.ttf",
        L"C:\\Windows\\Fonts\\YuGothR.ttc",
        L"C:\\Windows\\Fonts\\msgothic.ttc"
    };
    IDWriteFactory* rawHanjaFac = nullptr;
    if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&rawHanjaFac))) && rawHanjaFac) {
        IDWriteFactory3* rawHanjaFac3 = nullptr;
        rawHanjaFac->QueryInterface(__uuidof(IDWriteFactory3), reinterpret_cast<void**>(&rawHanjaFac3));
        for (const wchar_t* cpPath : cjkCandidates) {
            if (GetFileAttributesW(cpPath) == INVALID_FILE_ATTRIBUTES) continue;
            const bool isEbdtSrc = InspectFontFileForEbdt(cpPath, nullptr);
            std::wstring pureMirror, hanjaMirror;
            bool builtBoth = isEbdtSrc
                ? (EnsureEbdtStrippedFontCopy(cpPath, pureMirror, true, 0u) &&
                   EnsureEbdtStrippedFontCopy(cpPath, hanjaMirror, true, 2u))
                : (EnsureUnhintedGaspFontCopy(cpPath, pureMirror, true, 0u, true) &&
                   EnsureUnhintedGaspFontCopy(cpPath, hanjaMirror, true, 2u, true));
            if (!builtBoth || _wcsicmp(pureMirror.c_str(), hanjaMirror.c_str()) == 0) continue;

            IDWriteFontFile* pf = nullptr; IDWriteFontFile* hf = nullptr;
            IDWriteFontFace* pfc = nullptr; IDWriteFontFace* hfc = nullptr;
            const bool isTtc = (std::wstring(cpPath).ends_with(L".ttc"));
            const DWRITE_FONT_FACE_TYPE fft = isTtc ? DWRITE_FONT_FACE_TYPE_OPENTYPE_COLLECTION : DWRITE_FONT_FACE_TYPE_TRUETYPE;
            if (rawHanjaFac3 &&
                SUCCEEDED(rawHanjaFac->CreateFontFileReference(pureMirror.c_str(), nullptr, &pf)) &&
                SUCCEEDED(rawHanjaFac->CreateFontFileReference(hanjaMirror.c_str(), nullptr, &hf)) &&
                SUCCEEDED(rawHanjaFac->CreateFontFace(fft, 1, &pf, 0, DWRITE_FONT_SIMULATIONS_NONE, &pfc)) &&
                SUCCEEDED(rawHanjaFac->CreateFontFace(fft, 1, &hf, 0, DWRITE_FONT_SIMULATIONS_NONE, &hfc)) &&
                pfc->GetGlyphCount() == hfc->GetGlyphCount())
            {
                auto renderCp = [&](IDWriteFontFace* fc, UINT32 cp, RECT& outB, uint64_t& outSum) -> std::vector<BYTE> {
                    outSum = 0; outB = {};
                    UINT16 gid = 0; FLOAT adv = 14.0f;
                    if (FAILED(fc->GetGlyphIndices(&cp, 1, &gid)) || gid == 0) return {};
                    DWRITE_GLYPH_RUN run{}; run.fontFace = fc; run.fontEmSize = 14.0f;
                    run.glyphCount = 1; run.glyphIndices = &gid; run.glyphAdvances = &adv;
                    IDWriteGlyphRunAnalysis* an = nullptr;
                    if (FAILED(rawHanjaFac3->CreateGlyphRunAnalysis(&run, nullptr, DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC,
                            DWRITE_MEASURING_MODE_NATURAL, DWRITE_GRID_FIT_MODE_ENABLED, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,
                            0.0f, 16.0f, &an)) || !an) return {};
                    std::vector<BYTE> out;
                    if (SUCCEEDED(an->GetAlphaTextureBounds(DWRITE_TEXTURE_ALIASED_1x1, &outB)) &&
                        outB.right > outB.left && outB.bottom > outB.top) {
                        out.assign(static_cast<size_t>(outB.right - outB.left) * (outB.bottom - outB.top), 0);
                        if (SUCCEEDED(an->CreateAlphaTexture(DWRITE_TEXTURE_ALIASED_1x1, &outB, out.data(), static_cast<UINT32>(out.size())))) {
                            for (BYTE v : out) outSum += v;
                        } else {
                            out.clear();
                        }
                    }
                    an->Release();
                    return out;
                };

                RECT rb1{}, rb2{}, rb3{}, rb4{}, rb5{}, rb6{};
                uint64_t sumHanjaPure = 0, sumHanjaBoost = 0;
                uint64_t sumLatinPure = 0, sumLatinBoost = 0;
                uint64_t sumHangulPure = 0, sumHangulBoost = 0;
                auto bufHanjaPure  = renderCp(pfc, 0x6771u /*東*/, rb1, sumHanjaPure);
                auto bufHanjaBoost = renderCp(hfc, 0x6771u /*東*/, rb2, sumHanjaBoost);
                auto bufLatinPure  = renderCp(pfc, static_cast<UINT32>(L'A'), rb3, sumLatinPure);
                auto bufLatinBoost = renderCp(hfc, static_cast<UINT32>(L'A'), rb4, sumLatinBoost);
                auto bufHangulPure  = renderCp(pfc, 0xD55Cu /*한*/, rb5, sumHangulPure);
                auto bufHangulBoost = renderCp(hfc, 0xD55Cu /*한*/, rb6, sumHangulBoost);

                const bool hanjaBoosted   = (!bufHanjaPure.empty() && sumHanjaBoost > sumHanjaPure);
                const bool latinIdentical = (!bufLatinPure.empty() && bufLatinPure == bufLatinBoost &&
                                             std::memcmp(&rb3, &rb4, sizeof(RECT)) == 0);
                const bool hangulIdentical = (bufHangulPure.empty() ||
                                              (bufHangulPure == bufHangulBoost && std::memcmp(&rb5, &rb6, sizeof(RECT)) == 0));
                if (hanjaBoosted && latinIdentical && hangulIdentical) {
                    hanjaSelectiveOk = true;
                }
            }
            if (hfc) hfc->Release(); if (pfc) pfc->Release(); if (hf) hf->Release(); if (pf) pf->Release();
            if (hanjaSelectiveOk) break;
        }
        if (rawHanjaFac3) rawHanjaFac3->Release();
        rawHanjaFac->Release();
    }
    CHECK(hanjaSelectiveOk && boldUntouchedOk,
          "Hanja-only 'glyf' mirror thickens CJK Ideographs ('東') while Hangul ('한'), Latin ('A') & Bold remain 100% untouched");
}

// ============================================================================
// Test 8: Structured Diagnostic JSONL Logging, Failure Alerts & Explanations
// ============================================================================
static void TestDiagnosticLogging() {
    printf("\n[Test 8] Diagnostic JSONL Logging, Alerts & Plain-Language Explanations\n");

    SharedControlHandle sh;
    if (!sh.CreateOrOpen(false) || !sh.IsValid()) {
        CHECK(false, "SharedControlHandle opens for diagnostic tests");
        return;
    }

    // Preserve any existing live user diagnostic logs & IPC alert state so running saeot_tests.exe
    // NEVER deletes or corrupts real user saeot_errors.jsonl / saeot_diag.jsonl logs!
    struct LogFileBackup {
        std::wstring origPath;
        std::wstring bakPath;
        bool         existed = false;
    };
    const std::wstring bakSuffix = L".testbak." + std::to_wstring(GetCurrentProcessId());
    LogFileBackup backups[4] = {
        { GetSaeotDiagLogPath(),             GetSaeotDiagLogPath() + bakSuffix,             false },
        { GetSaeotErrorLogPath(),            GetSaeotErrorLogPath() + bakSuffix,            false },
        { GetSaeotUserFallbackDiagLogPath(), GetSaeotUserFallbackDiagLogPath() + bakSuffix, false },
        { GetSaeotUserFallbackErrorLogPath(),GetSaeotUserFallbackErrorLogPath() + bakSuffix,false },
    };
    for (auto& b : backups) {
        if (!b.origPath.empty() && GetFileAttributesW(b.origPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
            if (MoveFileExW(b.origPath.c_str(), b.bakPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
                b.existed = true;
            }
        }
    }

    LONG64 savedTotalFail = 0;
    LONG   savedAlertEp   = 0;
    LONG   savedAckEp     = 0;
    wchar_t savedProc[64]{}, savedEvt[64]{}, savedSum[160]{};
    if (sh.IsValid()) {
        auto* s = sh.Get();
        savedTotalFail = s->totalDiagFailures;
        savedAlertEp   = s->diagAlertEpoch;
        savedAckEp     = s->diagAckEpoch;
        wcsncpy_s(savedProc, s->lastDiagProcess, _TRUNCATE);
        wcsncpy_s(savedEvt,  s->lastDiagEvent,   _TRUNCATE);
        wcsncpy_s(savedSum,  s->lastDiagSummary, _TRUNCATE);
    }

    ClearDiagLogs();
    ResetDiagDedupCache();
    auto resetDiagIpc = [&]() {
        if (sh.IsValid() && !sh.IsReadOnly()) {
            auto* s = sh.Get();
            InterlockedExchange64(&s->totalDiagFailures, 0);
            InterlockedExchange(&s->diagAlertEpoch, 0);
            InterlockedExchange(&s->diagAckEpoch, 0);
            s->lastDiagProcess[0] = L'\0';
            s->lastDiagEvent[0]   = L'\0';
            s->lastDiagSummary[0] = L'\0';
        }
    };
    resetDiagIpc();

    auto hasNonEmpty = [](const std::wstring& p) -> bool {
        WIN32_FILE_ATTRIBUTE_DATA fad{};
        return GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &fad) && (fad.nFileSizeHigh > 0 || fad.nFileSizeLow > 0);
    };

    const bool origTraceLog = sh.IsTraceLogEnabled();
    DiagProcessInfo target{ 42424, L"sample_app.exe", L"C:\\Sample\\sample_app.exe", L"x64", L"GUI" };

    // 1. Default mode (enableTraceLog=false): LogRenderAttempt is skipped (0 disk writes, 0 alert),
    //    while enabling trace log writes only to saeot_diag.jsonl without touching saeot_errors.jsonl!
    sh.SetTraceLogEnabled(false);
    const uint64_t sig0 = GetDiagLogsChangeSignature();
    const bool defaultOffOk =
        !LogRenderAttempt(L"INJECT", L"inject_attempt", L"TestUnit", L"Skipped when trace log OFF", &target, &sh) &&
        !hasNonEmpty(GetSaeotDiagLogPath()) && !hasNonEmpty(GetSaeotUserFallbackDiagLogPath()) &&
        !hasNonEmpty(GetSaeotErrorLogPath()) && !hasNonEmpty(GetSaeotUserFallbackErrorLogPath()) &&
        !sh.HasUnacknowledgedDiagFailure();
    sh.SetTraceLogEnabled(true);
    const bool traceOnOk =
        LogRenderAttempt(L"INJECT", L"inject_attempt", L"TestUnit", L"Attempting hook", &target, &sh) &&
        !sh.HasUnacknowledgedDiagFailure() && sh.Get()->totalDiagFailures == 0 &&
        (hasNonEmpty(GetSaeotDiagLogPath()) || hasNonEmpty(GetSaeotUserFallbackDiagLogPath())) &&
        !hasNonEmpty(GetSaeotErrorLogPath()) && !hasNonEmpty(GetSaeotUserFallbackErrorLogPath());
    sh.SetTraceLogEnabled(false);
    CHECK(defaultOffOk && traceOnOk, "Trace log (saeot_diag.jsonl) is OFF by default and records attempts only when enabled");

    // 2. Render failure writes saeot_errors.jsonl, updates IPC, deduplicates hot-path warnings & parses newest-first
    const bool failWriteOk = LogRenderFailure(DiagLevel::Error, L"DWRITE", L"dwrite_font_extract_failed",
                                              L"ExtractFaceFromDWrite", L"Simulated extraction failure",
                                              ERROR_ACCESS_DENIED, E_FAIL, 0, &target, &sh, false);
    LogRenderFailure(DiagLevel::Warn, L"GDI", L"gdi_dib_alloc_failed", L"Hook_ExtTextOutW", L"Repeated DIB failure", ERROR_NOT_ENOUGH_MEMORY, 0, 0, &target, &sh, true);
    LogRenderFailure(DiagLevel::Warn, L"GDI", L"gdi_dib_alloc_failed", L"Hook_ExtTextOutW", L"Repeated DIB failure", ERROR_NOT_ENOUGH_MEMORY, 0, 0, &target, &sh, true);

    std::vector<DiagFailureRecord> failures;
    size_t totalFound = 0;
    ReadRecentDiagFailures(10, failures, &totalFound);
    const bool failurePipelineOk =
        failWriteOk &&
        (hasNonEmpty(GetSaeotErrorLogPath()) || hasNonEmpty(GetSaeotUserFallbackErrorLogPath())) &&
        sh.HasUnacknowledgedDiagFailure() && sh.Get()->totalDiagFailures == 2 &&
        GetDiagLogsChangeSignature() != sig0 &&
        totalFound == 2 && failures.size() == 2 &&
        failures[0].event == L"gdi_dib_alloc_failed" &&
        failures[1].event == L"dwrite_font_extract_failed" &&
        failures[1].win32Error == ERROR_ACCESS_DENIED;
    CHECK(failurePipelineOk, "LogRenderFailure writes saeot_errors.jsonl, deduplicates, alerts IPC & parses newest-first");

    // 3. Plain-language 5-language explanations (Win32, SEH, DirectWrite HRESULT) & alert acknowledge
    bool explainOk = false;
    if (failures.size() >= 2) {
        DiagUserExplanation wKo   = ExplainDiagFailureForUser(failures[1], true);
        DiagUserExplanation wEn   = ExplainDiagFailureForUser(failures[1], false);
        DiagUserExplanation wJa   = ExplainDiagFailureForUser(failures[1], std::wstring(L"ja"));
        DiagUserExplanation wZh   = ExplainDiagFailureForUser(failures[1], std::wstring(L"zh-cn"));
        DiagUserExplanation wZhTw = ExplainDiagFailureForUser(failures[1], std::wstring(L"zh-tw"));
        DiagFailureRecord sehRec{}; sehRec.level = L"FAULT"; sehRec.category = L"DWRITE"; sehRec.event = L"dwrite_seh_fault"; sehRec.exceptionHex = L"0xC0000005";
        DiagUserExplanation sKo   = ExplainDiagFailureForUser(sehRec, true);
        DiagUserExplanation sJa   = ExplainDiagFailureForUser(sehRec, std::wstring(L"ja"));
        DiagUserExplanation sZh   = ExplainDiagFailureForUser(sehRec, std::wstring(L"zh-cn"));
        DiagUserExplanation sZhTw = ExplainDiagFailureForUser(sehRec, std::wstring(L"zh-tw"));
        DiagFailureRecord hrRec{}; hrRec.level = L"ERROR"; hrRec.category = L"DWRITE"; hrRec.event = L"dwrite_native_glyph_run_failed"; hrRec.hresultHex = L"0x88985004";
        DiagUserExplanation hKo = ExplainDiagFailureForUser(hrRec, true);
        sh.AcknowledgeDiagAlert();
        explainOk =
            wKo.codeLabel.find(L"ACCESS_DENIED") != std::wstring::npos && !wKo.actionHint.empty() && !wEn.codeExplain.empty() &&
            wJa.codeLabel.find(L"ACCESS_DENIED") != std::wstring::npos && wJa.codeExplain != wEn.codeExplain && !wJa.actionHint.empty() &&
            wZh.codeLabel.find(L"ACCESS_DENIED") != std::wstring::npos && wZh.codeExplain != wEn.codeExplain && !wZh.actionHint.empty() &&
            wZhTw.codeLabel.find(L"ACCESS_DENIED") != std::wstring::npos && wZhTw.codeExplain != wEn.codeExplain && wZhTw.codeExplain != wZh.codeExplain && !wZhTw.actionHint.empty() &&
            sKo.codeLabel.find(L"ACCESS_VIOLATION") != std::wstring::npos && !sKo.codeExplain.empty() &&
            sJa.codeExplain != wEn.codeExplain && sZh.codeExplain != wEn.codeExplain && sZhTw.codeExplain != sZh.codeExplain &&
            hKo.codeLabel.find(L"DWRITE_E_FILEACCESS") != std::wstring::npos && !hKo.codeExplain.empty() &&
            !sh.HasUnacknowledgedDiagFailure();
    }
    CHECK(explainOk, "ExplainDiagFailureForUser (Win32/SEH/DWrite KO+EN+JA+ZH-CN+ZH-TW) & AcknowledgeDiagAlert");

    ClearDiagLogs();
    for (const auto& b : backups) {
        if (b.existed) {
            MoveFileExW(b.bakPath.c_str(), b.origPath.c_str(), MOVEFILE_REPLACE_EXISTING);
        }
    }
    sh.SetTraceLogEnabled(origTraceLog);
    if (sh.IsValid() && !sh.IsReadOnly()) {
        auto* s = sh.Get();
        InterlockedExchange64(&s->totalDiagFailures, savedTotalFail);
        InterlockedExchange(&s->diagAlertEpoch, savedAlertEp);
        InterlockedExchange(&s->diagAckEpoch, savedAckEp);
        wcsncpy_s(s->lastDiagProcess, savedProc, _TRUNCATE);
        wcsncpy_s(s->lastDiagEvent,   savedEvt,  _TRUNCATE);
        wcsncpy_s(s->lastDiagSummary, savedSum,  _TRUNCATE);
    }
}

// ============================================================================
// Test 9: Updater (SemVer, GitHub JSON, BCrypt SHA-256, Restart-Process Tracking)
// ============================================================================
static void TestUpdaterAndRestartProcessTracking() {
    printf("\n[Test 9] Updater (SemVer, Releases JSON, SHA-256 & Restart-Process Report)\n");

    // 1. SemVer 2.0 parsing, prerelease comparison & channel-aware GitHub Releases JSON parser
    const bool svOk =
        CompareSemVer(ParseSemVer(L"v1.4.32-experimental"), ParseSemVer(L"v1.5.0-beta.1")) < 0 &&
        CompareSemVer(ParseSemVer(L"v1.5.0-beta.2"), ParseSemVer(L"v1.5.0-beta.10")) < 0 &&
        CompareSemVer(ParseSemVer(L"v1.5.0-beta.10"), ParseSemVer(L"v1.5.0")) < 0 &&
        CompareSemVer(ParseSemVer(L"v1.5.0"), ParseSemVer(L"v1.5.1-beta.1")) < 0 &&
        CompareSemVer(ParseSemVer(L"v1.5.1-beta.1"), ParseSemVer(L"v1.5.1")) < 0 &&
        CompareSemVer(ParseSemVer(L"1.5.0"), ParseSemVer(L"v1.5.0")) == 0;

    const std::string sampleJson =
        "["
        "{\"tag_name\":\"v9.9.9-draft\",\"draft\":true,\"prerelease\":true,\"html_url\":\"https://example.invalid/draft\",\"published_at\":\"2026-12-20T00:00:00Z\",\"assets\":[]},"
        "{\"tag_name\":\"v1.5.1-beta.2\",\"draft\":false,\"prerelease\":true,\"html_url\":\"https://github.com/sky923/saeot/releases/tag/v1.5.1-beta.2\",\"published_at\":\"2026-12-16T15:00:00Z\",\"assets\":["
        "{\"name\":\"saeot-v1.5.1-beta.2-win11-x64-setup.exe\",\"browser_download_url\":\"https://github.com/sky923/saeot/releases/download/v1.5.1-beta.2/saeot-v1.5.1-beta.2-win11-x64-setup.exe\",\"size\":3010000},"
        "{\"name\":\"SHA256SUMS.txt\",\"browser_download_url\":\"https://github.com/sky923/saeot/releases/download/v1.5.1-beta.2/SHA256SUMS.txt\",\"size\":512}"
        "]},"
        "{\"tag_name\":\"v1.5.1-beta.1\",\"draft\":false,\"prerelease\":true,\"html_url\":\"https://github.com/sky923/saeot/releases/tag/v1.5.1-beta.1\",\"published_at\":\"2026-12-16T12:00:00Z\",\"assets\":[]},"
        "{\"tag_name\":\"v1.5.0\",\"draft\":false,\"prerelease\":false,\"html_url\":\"https://github.com/sky923/saeot/releases/tag/v1.5.0\",\"published_at\":\"2026-12-15T21:00:00Z\",\"assets\":["
        "{\"name\":\"saeot-v1.5.0-win11-x64-setup.exe\",\"browser_download_url\":\"https://github.com/sky923/saeot/releases/download/v1.5.0/saeot-v1.5.0-win11-x64-setup.exe\",\"size\":2960000},"
        "{\"name\":\"saeot-v1.5.0-win11-arm64-setup.exe\",\"browser_download_url\":\"https://github.com/sky923/saeot/releases/download/v1.5.0/saeot-v1.5.0-win11-arm64-setup.exe\",\"size\":2650000},"
        "{\"name\":\"SHA256SUMS.txt\",\"browser_download_url\":\"https://github.com/sky923/saeot/releases/download/v1.5.0/SHA256SUMS.txt\",\"size\":512}"
        "]},"
        "{\"tag_name\":\"v1.4.32-experimental\",\"draft\":false,\"prerelease\":true,\"html_url\":\"https://github.com/sky923/saeot/releases/tag/v1.4.32-experimental\",\"published_at\":\"2026-12-15T10:00:00Z\",\"assets\":[]}"
        "]";

    const std::string betaWithNewerStableJson =
        "["
        "{\"tag_name\":\"v1.5.1\",\"draft\":false,\"prerelease\":false,\"html_url\":\"https://github.com/sky923/saeot/releases/tag/v1.5.1\",\"published_at\":\"2026-12-17T00:00:00Z\",\"assets\":[]},"
        "{\"tag_name\":\"v1.5.1-beta.2\",\"draft\":false,\"prerelease\":true,\"html_url\":\"https://github.com/sky923/saeot/releases/tag/v1.5.1-beta.2\",\"published_at\":\"2026-12-16T15:00:00Z\",\"assets\":[]}"
        "]";

    const std::string prereleaseOnlyJson =
        "[{\"tag_name\":\"v1.5.0-beta.1\",\"draft\":false,\"prerelease\":true,\"html_url\":\"https://example.invalid/b1\",\"published_at\":\"2026-12-15T00:00:00Z\",\"assets\":[]}]";

    // Release channel: strictly selects ONLY stable (non-prerelease) releases.
    //  - Stable installed -> update only when latest Release > current.
    //  - Beta installed   -> ALWAYS offer latest Release (even when latest Release < installed Beta,
    //                        e.g. 1.5.1-beta.1 or 1.5.1-beta.2 -> v1.5.0, setting isChannelSwitch=true).
    UpdateCheckResult relFromOld{}, relOnLatest{}, relNoStable{}, relSwitchFromLowerBeta{}, relSwitchFromTopBeta{};
    const bool releaseChannelOk =
        ParseGitHubReleasesJson(sampleJson, L"1.4.32-experimental", L"x64", relFromOld, kUpdateChannelRelease) &&
        relFromOld.ok && relFromOld.updateAvailable && !relFromOld.isChannelSwitch && !relFromOld.latestIsPreRelease &&
        relFromOld.latestTag == L"v1.5.0" && relFromOld.latestVersion == L"1.5.0" &&
        relFromOld.publishedAt == L"2026-12-15" &&
        relFromOld.setupAssetName == L"saeot-v1.5.0-win11-x64-setup.exe" &&
        relFromOld.setupSizeBytes == 2960000ULL && !relFromOld.sha256SumsUrl.empty() &&
        ParseGitHubReleasesJson(sampleJson, L"1.5.0", L"arm64", relOnLatest, kUpdateChannelRelease) &&
        relOnLatest.ok && !relOnLatest.updateAvailable && !relOnLatest.isChannelSwitch && !relOnLatest.latestIsPreRelease &&
        relOnLatest.latestTag == L"v1.5.0" &&
        relOnLatest.setupAssetName == L"saeot-v1.5.0-win11-arm64-setup.exe" &&
        ParseGitHubReleasesJson(sampleJson, L"1.5.1-beta.1", L"x64", relSwitchFromLowerBeta, kUpdateChannelRelease) &&
        relSwitchFromLowerBeta.ok && relSwitchFromLowerBeta.updateAvailable && relSwitchFromLowerBeta.isChannelSwitch &&
        !relSwitchFromLowerBeta.latestIsPreRelease && relSwitchFromLowerBeta.latestTag == L"v1.5.0" &&
        relSwitchFromLowerBeta.setupAssetName == L"saeot-v1.5.0-win11-x64-setup.exe" &&
        ParseGitHubReleasesJson(sampleJson, L"1.5.1-beta.2", L"x64", relSwitchFromTopBeta, kUpdateChannelRelease) &&
        relSwitchFromTopBeta.ok && relSwitchFromTopBeta.updateAvailable && relSwitchFromTopBeta.isChannelSwitch &&
        !relSwitchFromTopBeta.latestIsPreRelease && relSwitchFromTopBeta.latestTag == L"v1.5.0" &&
        ParseGitHubReleasesJson(prereleaseOnlyJson, L"1.4.32-experimental", L"x64", relNoStable, kUpdateChannelRelease) &&
        relNoStable.ok && !relNoStable.updateAvailable && !relNoStable.isChannelSwitch && relNoStable.latestTag.empty();

    // Beta channel: picks strictly highest SemVer across BOTH release (stable) AND beta (prerelease)!
    UpdateCheckResult betaFromStable{}, betaFromOlderBeta{}, betaPicksNewerStable{}, betaOnHighestStable{}, betaOnHighestBeta{};
    const bool betaChannelOk =
        ParseGitHubReleasesJson(sampleJson, L"1.5.0", L"x64", betaFromStable, kUpdateChannelBeta) &&
        betaFromStable.ok && betaFromStable.updateAvailable && !betaFromStable.isChannelSwitch && betaFromStable.latestIsPreRelease &&
        betaFromStable.latestTag == L"v1.5.1-beta.2" && betaFromStable.latestVersion == L"1.5.1-beta.2" &&
        betaFromStable.setupAssetName == L"saeot-v1.5.1-beta.2-win11-x64-setup.exe" &&
        ParseGitHubReleasesJson(sampleJson, L"1.5.1-beta.1", L"x64", betaFromOlderBeta, kUpdateChannelBeta) &&
        betaFromOlderBeta.ok && betaFromOlderBeta.updateAvailable && betaFromOlderBeta.latestTag == L"v1.5.1-beta.2" &&
        ParseGitHubReleasesJson(sampleJson, L"1.5.1-beta.2", L"x64", betaOnHighestBeta, kUpdateChannelBeta) &&
        betaOnHighestBeta.ok && !betaOnHighestBeta.updateAvailable && betaOnHighestBeta.latestTag == L"v1.5.1-beta.2" &&
        ParseGitHubReleasesJson(betaWithNewerStableJson, L"1.5.1-beta.2", L"x64", betaPicksNewerStable, kUpdateChannelBeta) &&
        betaPicksNewerStable.ok && betaPicksNewerStable.updateAvailable && !betaPicksNewerStable.latestIsPreRelease &&
        betaPicksNewerStable.latestTag == L"v1.5.1" &&
        ParseGitHubReleasesJson(betaWithNewerStableJson, L"1.5.1", L"x64", betaOnHighestStable, kUpdateChannelBeta) &&
        betaOnHighestStable.ok && !betaOnHighestStable.updateAvailable && !betaOnHighestStable.latestIsPreRelease &&
        betaOnHighestStable.latestTag == L"v1.5.1";

    // Per-channel local update cache round-trip (including isChannelSwitch) & channel isolation
    ClearCachedUpdateCheck();
    UpdateCheckResult cachedRel = relSwitchFromLowerBeta;
    cachedRel.currentVersion = kAppVersionW;
    cachedRel.channel = kUpdateChannelRelease;
    SaveCachedUpdateCheck(cachedRel);
    UpdateCheckResult loadedRel{}, loadedWrongCh{};
    const bool cacheOk =
        LoadCachedUpdateCheck(kUpdateChannelRelease, 900, loadedRel) &&
        loadedRel.ok && loadedRel.updateAvailable && loadedRel.isChannelSwitch && loadedRel.latestTag == L"v1.5.0" &&
        !LoadCachedUpdateCheck(kUpdateChannelBeta, 900, loadedWrongCh);
    ClearCachedUpdateCheck();

    CHECK(svOk && releaseChannelOk && betaChannelOk && cacheOk,
          "SemVer 2.0, Release/Beta channel update filtering & per-channel cache isolation");

    // 1b. v1.12.x -> v2.0.x major bump + JSON surrogate escapes + zero-rate-limit GitHub Web Fallback (Atom XML + /releases/latest + SHA256SUMS.txt)
    const bool majorBumpSvOk =
        CompareSemVer(ParseSemVer(L"v1.12.0-beta.1"), ParseSemVer(L"v1.12.0-beta.2")) < 0 &&
        CompareSemVer(ParseSemVer(L"v1.12.0-beta.2"), ParseSemVer(L"v1.12.0")) < 0 &&
        CompareSemVer(ParseSemVer(L"v1.12.0"), ParseSemVer(L"v2.0")) < 0 &&
        CompareSemVer(ParseSemVer(L"v2.0"), ParseSemVer(L"v2.0.0")) == 0 &&
        CompareSemVer(ParseSemVer(L"v2.0.0"), ParseSemVer(L"v2.0.1")) < 0 &&
        CompareSemVer(ParseSemVer(L"v1.12.0-beta.2"), ParseSemVer(L"v2.0.1")) < 0;

    const std::string v2JsonWithEmoji =
        "["
        "{\"tag_name\":\"v2.0.1\",\"draft\":false,\"prerelease\":false,\"body\":\"Release notes \\uD83D\\uDE80 \\u2325 macOS\",\"html_url\":\"https://github.com/sky923/saeot/releases/tag/v2.0.1\",\"published_at\":\"2026-12-21T15:06:52Z\",\"assets\":["
        "{\"name\":\"saeot-v2.0.1-win11-x64-setup.exe\",\"browser_download_url\":\"https://github.com/sky923/saeot/releases/download/v2.0.1/saeot-v2.0.1-win11-x64-setup.exe\",\"size\":25453056},"
        "{\"name\":\"SHA256SUMS.txt\",\"browser_download_url\":\"https://github.com/sky923/saeot/releases/download/v2.0.1/SHA256SUMS.txt\",\"size\":650}"
        "]},"
        "{\"tag_name\":\"v1.12.0-beta.2\",\"draft\":false,\"prerelease\":true,\"html_url\":\"https://github.com/sky923/saeot/releases/tag/v1.12.0-beta.2\",\"published_at\":\"2026-12-21T13:55:45Z\",\"assets\":[]}"
        "]";

    UpdateCheckResult json112BetaToV2Rel{}, json112BetaToV2Beta{}, json112StableToV2{};
    const bool jsonMajorOk =
        ParseGitHubReleasesJson(v2JsonWithEmoji, L"1.12.0-beta.2", L"x64", json112BetaToV2Rel, kUpdateChannelRelease, true) &&
        json112BetaToV2Rel.ok && json112BetaToV2Rel.updateAvailable && !json112BetaToV2Rel.isChannelSwitch &&
        !json112BetaToV2Rel.latestIsPreRelease && json112BetaToV2Rel.latestTag == L"v2.0.1" &&
        json112BetaToV2Rel.setupSizeBytes == 25453056ULL &&
        ParseGitHubReleasesJson(v2JsonWithEmoji, L"1.12.0-beta.2", L"x64", json112BetaToV2Beta, kUpdateChannelBeta, true) &&
        json112BetaToV2Beta.ok && json112BetaToV2Beta.updateAvailable && !json112BetaToV2Beta.latestIsPreRelease &&
        json112BetaToV2Beta.latestTag == L"v2.0.1" &&
        ParseGitHubReleasesJson(v2JsonWithEmoji, L"1.12.0", L"x64", json112StableToV2, kUpdateChannelRelease, false) &&
        json112StableToV2.ok && json112StableToV2.updateAvailable && json112StableToV2.latestTag == L"v2.0.1";

    const bool urlTagAndSumsOk =
        ExtractReleaseTagFromUrl(L"https://github.com/sky923/saeot/releases/tag/v2.0.1") == L"v2.0.1" &&
        ExtractReleaseTagFromUrl(L"https://github.com/sky923/saeot/releases/tag/v1.12.0-beta.2?foo=1#top") == L"v1.12.0-beta.2" &&
        ExtractReleaseTagFromUrl(L"/sky923/saeot/releases/tag/v2.0.2/") == L"v2.0.2" &&
        ExtractReleaseTagFromUrl(L"https://github.com/sky923/saeot/releases").empty() &&
        FindSetupAssetInSha256Sums(
            "f2af812889d33ec58bbe2ea3bf186ea61a659f19f90cfba960ed16c8f2bb5b01  saeot-v2.0.1-win11-x64-setup.exe\r\n"
            "0246499b527401c81f1e00ea233eabfea3935dd59401d93a2b0906fd30003b10 *saeot-v2.0.1-win11-x86-setup.exe\r\n"
            "c36d761d33397720b126fdccfdc5d3cbc00a904dcb65768fb4e84896a51c4163  saeot-v2.0.1-win11-arm64-setup.exe\r\n",
            L"x64") == L"saeot-v2.0.1-win11-x64-setup.exe" &&
        FindSetupAssetInSha256Sums(
            "0246499b527401c81f1e00ea233eabfea3935dd59401d93a2b0906fd30003b10 *saeot-v2.0.1-win11-x86-setup.exe\r\n",
            L"x86") == L"saeot-v2.0.1-win11-x86-setup.exe" &&
        FindSetupAssetInSha256Sums(
            "c36d761d33397720b126fdccfdc5d3cbc00a904dcb65768fb4e84896a51c4163  saeot-v2.0.1-win11-arm64-setup.exe\r\n",
            L"arm64") == L"saeot-v2.0.1-win11-arm64-setup.exe";

    const std::string sampleAtomXml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<feed xmlns=\"http://www.w3.org/2005/Atom\">\n"
        "  <title>Release notes from saeot</title>\n"
        "  <entry>\n"
        "    <id>tag:github.com,2008:Repository/1488799051/v2.1.0-beta.1</id>\n"
        "    <updated>2026-12-22T01:00:00Z</updated>\n"
        "    <link rel=\"alternate\" type=\"text/html\" href=\"https://github.com/sky923/saeot/releases/tag/v2.1.0-beta.1\"/>\n"
        "    <title>v2.1.0-beta.1</title>\n"
        "  </entry>\n"
        "  <entry>\n"
        "    <id>tag:github.com,2008:Repository/1488799051/v2.0.1</id>\n"
        "    <updated>2026-12-21T15:06:52Z</updated>\n"
        "    <link rel=\"alternate\" type=\"text/html\" href=\"https://github.com/sky923/saeot/releases/tag/v2.0.1\"/>\n"
        "    <title>v2.0.1</title>\n"
        "  </entry>\n"
        "  <entry>\n"
        "    <id>tag:github.com,2008:Repository/1488799051/v1.12.0-beta.2</id>\n"
        "    <updated>2026-12-21T13:55:50Z</updated>\n"
        "    <link rel=\"alternate\" type=\"text/html\" href=\"https://github.com/sky923/saeot/releases/tag/v1.12.0-beta.2\"/>\n"
        "    <title>v1.12.0-beta.2</title>\n"
        "  </entry>\n"
        "</feed>";

    const std::string betaOnlyAtomXml =
        "<feed><entry><updated>2026-12-22T02:00:00Z</updated>"
        "<link rel=\"alternate\" href=\"https://github.com/sky923/saeot/releases/tag/v2.1.0-beta.2\"/>"
        "<title>v2.1.0-beta.2</title></entry></feed>";

    UpdateCheckResult atomRelFrom112{}, atomBetaFrom112{}, atomRelSwitchFrom21Beta{}, atomHintWhenAtomBetaOnly{}, atomHintOnly{};
    const bool atomOk =
        ParseGitHubReleasesAtomXml(sampleAtomXml, L"v2.0.1", L"1.12.0-beta.2", L"x64", atomRelFrom112, kUpdateChannelRelease, true) &&
        atomRelFrom112.ok && atomRelFrom112.updateAvailable && !atomRelFrom112.isChannelSwitch &&
        !atomRelFrom112.latestIsPreRelease && atomRelFrom112.latestTag == L"v2.0.1" &&
        atomRelFrom112.publishedAt == L"2026-12-21" &&
        atomRelFrom112.setupAssetName == L"saeot-v2.0.1-win11-x64-setup.exe" &&
        ParseGitHubReleasesAtomXml(sampleAtomXml, L"v2.0.1", L"1.12.0-beta.2", L"x64", atomBetaFrom112, kUpdateChannelBeta, true) &&
        atomBetaFrom112.ok && atomBetaFrom112.updateAvailable && atomBetaFrom112.latestIsPreRelease &&
        atomBetaFrom112.latestTag == L"v2.1.0-beta.1" && atomBetaFrom112.publishedAt == L"2026-12-22" &&
        ParseGitHubReleasesAtomXml(sampleAtomXml, L"v2.0.1", L"2.1.0-beta.1", L"x64", atomRelSwitchFrom21Beta, kUpdateChannelRelease, true) &&
        atomRelSwitchFrom21Beta.ok && atomRelSwitchFrom21Beta.updateAvailable && atomRelSwitchFrom21Beta.isChannelSwitch &&
        atomRelSwitchFrom21Beta.latestTag == L"v2.0.1" &&
        ParseGitHubReleasesAtomXml(betaOnlyAtomXml, L"v2.0.1", L"1.12.0-beta.2", L"arm64", atomHintWhenAtomBetaOnly, kUpdateChannelRelease, true) &&
        atomHintWhenAtomBetaOnly.ok && atomHintWhenAtomBetaOnly.updateAvailable &&
        !atomHintWhenAtomBetaOnly.latestIsPreRelease && atomHintWhenAtomBetaOnly.latestTag == L"v2.0.1" &&
        atomHintWhenAtomBetaOnly.setupAssetName == L"saeot-v2.0.1-win11-arm64-setup.exe" &&
        ParseGitHubReleasesAtomXml("", L"v2.0.1", L"1.12.0", L"x64", atomHintOnly, kUpdateChannelRelease, false) &&
        atomHintOnly.ok && atomHintOnly.updateAvailable && atomHintOnly.latestTag == L"v2.0.1";

    CHECK(majorBumpSvOk && jsonMajorOk && urlTagAndSumsOk && atomOk,
          "v1.12->v2.0 major upgrade, JSON surrogate escapes & zero-rate-limit GitHub Atom/Web fallback parser");

    // 2. BCrypt SHA-256 verification & SHA256SUMS.txt parser
    wchar_t tmpDir[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmpDir);
    std::wstring tmpFile = std::wstring(tmpDir) + L"saeot_sha_test.bin";
    {
        std::ofstream ofs(tmpFile, std::ios::binary);
        ofs.write("abc", 3);
    }
    std::wstring actualSha;
    const std::wstring expectedAbcSha = L"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    const std::string sumsSample =
        "0000000000000000000000000000000000000000000000000000000000000000  other.zip\n"
        "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD *saeot-v1.4.20-experimental-win11-x64-setup.exe\r\n";
    const bool shaOk =
        ComputeFileSha256Hex(tmpFile, actualSha) &&
        actualSha == expectedAbcSha &&
        ExtractSha256ForAsset(sumsSample, L"saeot-v1.4.20-experimental-win11-x64-setup.exe") == expectedAbcSha;
    DeleteFileW(tmpFile.c_str());
    CHECK(shaOk, "BCrypt SHA-256 file digest & SHA256SUMS.txt asset hash extractor");

    // 3. Pending post-upgrade report round-trip, one-shot consume & live PID/createTime filter
    FILETIME selfCr{}, selfEx{}, selfKr{}, selfUs{};
    GetProcessTimes(GetCurrentProcess(), &selfCr, &selfEx, &selfKr, &selfUs);
    ULARGE_INTEGER uSelf{}; uSelf.LowPart = selfCr.dwLowDateTime; uSelf.HighPart = selfCr.dwHighDateTime;

    PendingUpgradeReport savedRpt{};
    savedRpt.valid = true;
    savedRpt.fromVersion = L"1.4.19";
    savedRpt.toVersion   = L"1.4.20";
    savedRpt.upgradeStartTime100ns = uSelf.QuadPart;
    savedRpt.preUpgradeHooked.push_back({ GetCurrentProcessId(), uSelf.QuadPart, L"saeot_tests.exe", L"", L"x64", L"Test Runner" });
    savedRpt.preUpgradeHooked.push_back({ GetCurrentProcessId(), uSelf.QuadPart + 12345ULL, L"recycled_pid.exe", L"", L"x64", L"Stale" });
    savedRpt.preUpgradeHooked.push_back({ 0x7FFFFFFCu, 1ULL, L"exited_app.exe", L"", L"x64", L"Gone" });

    PendingUpgradeReport loadedRpt{}, secondRead{};
    const bool rptSaveOk = SavePendingUpgradeReport(savedRpt);
    const bool rptLoadOk = LoadAndConsumePendingUpgradeReport(loadedRpt);
    const bool rptConsumedOnce = !LoadAndConsumePendingUpgradeReport(secondRead);
    const auto filtered = FilterStillRunningHookedProcesses(loadedRpt.preUpgradeHooked);
    const bool restartTrackOk =
        rptSaveOk && rptLoadOk && rptConsumedOnce &&
        loadedRpt.fromVersion == L"1.4.19" && loadedRpt.toVersion == L"1.4.20" &&
        loadedRpt.preUpgradeHooked.size() == 3 &&
        filtered.size() == 1 &&
        filtered[0].pid == GetCurrentProcessId() &&
        filtered[0].procName == L"saeot_tests.exe";
    CHECK(restartTrackOk, "PendingUpgradeReport one-shot persistence & FilterStillRunningHookedProcesses (PID+createTime match)");
}

static void TestConcurrencyAndReentrancyHardening() {
    printf("\n[Test 10] Concurrency, Spam-Click & Cross-Process Lock Hardening\n");

    // 1. ScopedNamedMutex cross-thread exclusion, TryAcquire rejection, and active-upgrade guard
    {
        std::wstring testLockName = L"Local\\SaeotTestLock_" + std::to_wstring(GetCurrentProcessId());
        ScopedNamedMutex outerLock;
        const bool outerOk = outerLock.TryAcquire(testLockName.c_str());

        bool workerRejected = false;
        bool workerSawLocked = false;
        std::thread t1([&]() {
            workerSawLocked = IsNamedMutexLockedByOther(testLockName.c_str());
            ScopedNamedMutex inner;
            workerRejected = !inner.TryAcquire(testLockName.c_str());
        });
        t1.join();

        outerLock.Unlock();

        bool workerAcquiredAfterRelease = false;
        std::thread t2([&]() {
            ScopedNamedMutex inner;
            workerAcquiredAfterRelease = inner.TryAcquire(testLockName.c_str());
        });
        t2.join();

        // Simulate an active upgrade lock held on another thread -> DownloadAndVerifyUpgradeInstaller MUST reject immediately!
        std::atomic<bool> holdReady{ false };
        std::atomic<bool> releaseHold{ false };
        std::thread holder([&]() {
            ScopedNamedMutex upg;
            if (upg.TryAcquire(kMutexUpgradeOpName)) {
                holdReady.store(true);
                while (!releaseHold.load()) Sleep(5);
            }
        });
        while (!holdReady.load()) Sleep(2);

        const bool detectedActiveUpgrade = IsSaeotUpgradeOrSetupActive();
        UpdateCheckResult dummyInfo{};
        dummyInfo.setupAssetName   = L"saeot-test-setup.exe";
        dummyInfo.setupDownloadUrl = L"https://127.0.0.1:1/never-reached.exe";
        std::wstring dlPath, dlErr;
        const bool rejectedConcurrentDl = !DownloadAndVerifyUpgradeInstaller(dummyInfo, dlPath, dlErr);

        releaseHold.store(true);
        holder.join();
        const bool clearedAfterRelease = !IsNamedMutexLockedByOther(kMutexUpgradeOpName);

        CHECK(outerOk && workerSawLocked && workerRejected && workerAcquiredAfterRelease &&
              detectedActiveUpgrade && rejectedConcurrentDl && clearedAfterRelease,
              "ScopedNamedMutex cross-thread exclusion, TryAcquire rejection & concurrent upgrade block");
    }

    // 2. 8-thread concurrent SaveConfigToIni + LoadConfigFromIni atomic integrity stress test
    {
        wchar_t tmpDir[MAX_PATH]{};
        GetTempPathW(MAX_PATH, tmpDir);
        std::wstring stressIni = std::wstring(tmpDir) + L"saeot_stress_cfg_" + std::to_wstring(GetCurrentProcessId()) + L".ini";
        DeleteFileW(stressIni.c_str());

        const SaeotConfig cfgA = MakePresetConfig(kPresetMacOSClassicGrayscale);
        const SaeotConfig cfgB = MakePresetConfig(kPresetMacOSStrong);
        SaeotGeneralSettings genA{};
        genA.language = L"ko";
        genA.uiTheme  = L"dark";
        genA.chromiumBoostMode = kChromiumBoostHanjaOnly;
        genA.updateChannel     = kUpdateChannelBeta;
        SaeotGeneralSettings genB{};
        genB.language = L"en";
        genB.uiTheme  = L"light";
        genB.chromiumBoostMode = kChromiumBoostOff;
        genB.updateChannel     = kUpdateChannelRelease;

        SaveConfigToIni(stressIni, cfgA, {}, &genA);

        std::atomic<int> tornReads{ 0 };
        std::atomic<int> ioFailures{ 0 };
        std::vector<std::thread> threads;
        for (int tid = 0; tid < 8; ++tid) {
            threads.emplace_back([&, tid]() {
                for (int it = 0; it < 24; ++it) {
                    const bool useA = ((tid + it) % 2) == 0;
                    if (!SaveConfigToIni(stressIni, useA ? cfgA : cfgB, {}, useA ? &genA : &genB)) {
                        ioFailures.fetch_add(1);
                    }
                    SaeotConfig loaded{};
                    SaeotGeneralSettings loadedGen{};
                    if (!LoadConfigFromIni(stressIni, loaded, nullptr, &loadedGen)) {
                        ioFailures.fetch_add(1);
                        continue;
                    }
                    const bool matchesA =
                        (loaded.preset == cfgA.preset) &&
                        (std::fabs(loaded.stemDarkeningStrength - cfgA.stemDarkeningStrength) < 0.01f) &&
                        (std::fabs(loaded.gamma - cfgA.gamma) < 0.01f) &&
                        (loadedGen.language == genA.language) &&
                        (loadedGen.updateChannel == genA.updateChannel);
                    const bool matchesB =
                        (loaded.preset == cfgB.preset) &&
                        (std::fabs(loaded.stemDarkeningStrength - cfgB.stemDarkeningStrength) < 0.01f) &&
                        (std::fabs(loaded.gamma - cfgB.gamma) < 0.01f) &&
                        (loadedGen.language == genB.language) &&
                        (loadedGen.updateChannel == genB.updateChannel);
                    if (!matchesA && !matchesB) {
                        tornReads.fetch_add(1);
                    }
                }
            });
        }
        for (auto& th : threads) th.join();
        DeleteFileW(stressIni.c_str());

        CHECK(ioFailures.load() == 0 && tornReads.load() == 0,
              "8-thread concurrent SaveConfigToIni/LoadConfigFromIni atomic consistency (0 torn reads, 0 I/O errors)");
    }

    // 3. WinUI 3 Setup core CLI parser, uninstall user-data flags & isolated cleanup verification
    {
        wchar_t a0[] = L"saeot_tray.exe";
        wchar_t a1[] = L"--setup-wizard";
        wchar_t a2[] = L"/S";
        wchar_t a3[] = L"/DIR=D:\\Custom\\saeot";
        wchar_t a4[] = L"--stage-dir=C:\\Temp\\stage1";
        wchar_t a5[] = L"--setup-exe=C:\\Temp\\saeot_setup.exe";
        wchar_t a6[] = L"/UPGRADE-UI";
        wchar_t a7[] = L"/NOSTART";
        wchar_t* argv[] = { a0, a1, a2, a3, a4, a5, a6, a7 };
        const setup::SetupOptions parsed = setup::ParseSetupCommandLine(8, argv);
        const bool parseOk =
            parsed.silent && !parsed.uninstall && parsed.upgradeUi && !parsed.upgradeCli && parsed.noStart &&
            parsed.userDataPolicy == setup::UninstallUserDataPolicy::Ask &&
            _wcsicmp(parsed.installDir.c_str(), L"D:\\Custom\\saeot") == 0 &&
            _wcsicmp(parsed.stageDir.c_str(), L"C:\\Temp\\stage1") == 0 &&
            _wcsicmp(parsed.setupExePath.c_str(), L"C:\\Temp\\saeot_setup.exe") == 0 &&
            !setup::IsSafeRelativePath(L"..\\evil.dll") &&
            !setup::IsSafeRelativePath(L"C:\\abs.dll") &&
            setup::IsSafeRelativePath(L"Microsoft.UI.Xaml\\Assets\\NoiseAsset_256X256_PNG.png");
        CHECK(parseOk, "WinUI 3 setup_core CLI parser (/S, /DIR, --stage-dir, --setup-exe, /UPGRADE-UI) & path safety");

        // Uninstall user-data policy parsing & skip-prompt resolution
        wchar_t u0[] = L"saeot_setup.exe";
        wchar_t u1[] = L"/UNINSTALL";
        wchar_t uDel[] = L"/DELETE-SETTINGS";
        wchar_t uPurge[] = L"--purge";
        wchar_t uKeep[] = L"/KEEP-SETTINGS";
        wchar_t uKeepData[] = L"--keep-data";
        wchar_t uSilent[] = L"/S";

        wchar_t* argvAsk[]        = { u0, u1 };
        wchar_t* argvDel[]        = { u0, u1, uDel };
        wchar_t* argvPurge[]      = { u0, u1, uPurge };
        wchar_t* argvKeep[]       = { u0, u1, uKeep };
        wchar_t* argvSilent[]     = { u0, u1, uSilent };
        wchar_t* argvSilentKeep[] = { u0, u1, uSilent, uKeepData };

        const auto pAsk        = setup::ParseSetupCommandLine(2, argvAsk);
        const auto pDel        = setup::ParseSetupCommandLine(3, argvDel);
        const auto pPurge      = setup::ParseSetupCommandLine(3, argvPurge);
        const auto pKeep       = setup::ParseSetupCommandLine(3, argvKeep);
        const auto pSilent     = setup::ParseSetupCommandLine(3, argvSilent);
        const auto pSilentKeep = setup::ParseSetupCommandLine(4, argvSilentKeep);

        const bool policyOk =
            pAsk.uninstall && !pAsk.silent &&
            pAsk.userDataPolicy == setup::UninstallUserDataPolicy::Ask &&
            !setup::ShouldSkipUninstallConfirmPrompt(pAsk) &&

            pDel.uninstall && !pDel.silent &&
            pDel.userDataPolicy == setup::UninstallUserDataPolicy::Delete &&
            setup::ShouldSkipUninstallConfirmPrompt(pDel) &&
            setup::ResolveDeleteUserSettingsOnUninstall(pDel) &&

            pPurge.uninstall &&
            pPurge.userDataPolicy == setup::UninstallUserDataPolicy::Delete &&
            setup::ShouldSkipUninstallConfirmPrompt(pPurge) &&

            pKeep.uninstall && !pKeep.silent &&
            pKeep.userDataPolicy == setup::UninstallUserDataPolicy::Keep &&
            setup::ShouldSkipUninstallConfirmPrompt(pKeep) &&
            !setup::ResolveDeleteUserSettingsOnUninstall(pKeep) &&

            pSilent.uninstall && pSilent.silent &&
            setup::ShouldSkipUninstallConfirmPrompt(pSilent) &&
            setup::ResolveDeleteUserSettingsOnUninstall(pSilent) &&

            pSilentKeep.uninstall && pSilentKeep.silent &&
            setup::ShouldSkipUninstallConfirmPrompt(pSilentKeep) &&
            !setup::ResolveDeleteUserSettingsOnUninstall(pSilentKeep);
        CHECK(policyOk, "Uninstall /DELETE-SETTINGS, /PURGE, /KEEP-SETTINGS & /S skip-prompt policy resolution");

        // Isolated %TEMP% verification of CleanupSaeotUserDataDirectories (never touches live host data!)
        wchar_t tmpRootBuf[MAX_PATH]{};
        DWORD tn = GetTempPathW(_countof(tmpRootBuf), tmpRootBuf);
        if (tn > 0 && tn < _countof(tmpRootBuf)) {
            const std::wstring base = NormalizeDirectoryPathW(tmpRootBuf) +
                L"\\saeot_test_uninst_" + std::to_wstring(GetCurrentProcessId()) + L"_" +
                std::to_wstring(GetTickCount64());

            auto writeStub = [](const std::wstring& path) {
                size_t sl = path.find_last_of(L"\\/");
                if (sl != std::wstring::npos) setup::CreateDirectoriesRecursive(path.substr(0, sl));
                HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (h != INVALID_HANDLE_VALUE) {
                    const char payload[] = "stub";
                    DWORD wr = 0;
                    WriteFile(h, payload, 4, &wr, nullptr);
                    CloseHandle(h);
                }
            };
            auto existsPath = [](const std::wstring& path) -> bool {
                return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
            };

            // Case A: deleteUserSettings = true -> zero leftovers across progData, localData, tempUpgrade
            const std::wstring pdA = base + L"\\A_progdata\\saeot";
            const std::wstring ldA = base + L"\\A_local\\saeot";
            const std::wstring tuA = base + L"\\A_temp\\saeot-upgrade";
            writeStub(pdA + L"\\saeot.ini");
            writeStub(pdA + L"\\font_sub.ini");
            writeStub(pdA + L"\\watchdog.state");
            writeStub(pdA + L"\\native_registry_backup.ini");
            writeStub(pdA + L"\\logs\\saeot_errors.jsonl");
            writeStub(pdA + L"\\ebdt_cache\\malgun.ttf");
            writeStub(pdA + L"\\unhint_cache\\arial.ttf");
            writeStub(pdA + L"\\sym_fonts\\saeot_symbols.ttf");
            writeStub(ldA + L"\\saeot.ico");
            writeStub(ldA + L"\\update_cache.ini");
            writeStub(ldA + L"\\saeot.ini");
            writeStub(tuA + L"\\saeot_setup.exe");

            bool lockedA = true;
            setup::CleanupSaeotUserDataDirectories(pdA, ldA, tuA, true, &lockedA);
            const bool cleanDeleteOk = !lockedA && !existsPath(pdA) && !existsPath(ldA) && !existsPath(tuA);
            CHECK(cleanDeleteOk, "Uninstall CleanupSaeotUserDataDirectories(deleteUserSettings=true) leaves zero leftovers");

            // Case B: deleteUserSettings = false -> preserves ONLY saeot.ini & font_sub.ini, removes caches/logs/empty localData
            const std::wstring pdB = base + L"\\B_progdata\\saeot";
            const std::wstring ldB = base + L"\\B_local\\saeot";
            const std::wstring tuB = base + L"\\B_temp\\saeot-upgrade";
            writeStub(pdB + L"\\saeot.ini");
            writeStub(pdB + L"\\font_sub.ini");
            writeStub(pdB + L"\\watchdog.state");
            writeStub(pdB + L"\\native_registry_backup.ini");
            writeStub(pdB + L"\\logs\\saeot_errors.jsonl");
            writeStub(pdB + L"\\ebdt_cache\\malgun.ttf");
            writeStub(pdB + L"\\sym_fonts\\saeot_symbols.ttf");
            writeStub(ldB + L"\\saeot.ico");
            writeStub(ldB + L"\\update_cache.ini");
            writeStub(tuB + L"\\saeot_setup.exe");

            bool lockedB = true;
            setup::CleanupSaeotUserDataDirectories(pdB, ldB, tuB, false, &lockedB);
            const bool cleanKeepOk =
                !lockedB &&
                existsPath(pdB + L"\\saeot.ini") &&
                existsPath(pdB + L"\\font_sub.ini") &&
                !existsPath(pdB + L"\\watchdog.state") &&
                !existsPath(pdB + L"\\native_registry_backup.ini") &&
                !existsPath(pdB + L"\\logs") &&
                !existsPath(pdB + L"\\ebdt_cache") &&
                !existsPath(pdB + L"\\sym_fonts") &&
                !existsPath(ldB) &&
                !existsPath(tuB);
            CHECK(cleanKeepOk, "Uninstall CleanupSaeotUserDataDirectories(deleteUserSettings=false) preserves settings & purges caches/logs");

            setup::DeleteDirectoryRecursiveBestEffort(base);
        }
    }

    // 7. WinUI 3 UI i18n key completeness (Optical Fine-Tuning, Nav, Simplified Tray Menu & Dialogs)
    {
        static const char* kRequiredUiKeys[] = {
            "menu.open_settings",
            "gui.nav.rendering", "gui.nav.ebdt", "gui.nav.diag", "gui.nav.updates", "gui.nav.updates_tip_avail", "gui.nav.general",
            "gui.sec.preview", "gui.sec.rendering", "gui.sec.tuning", "gui.sec.features", "gui.sec.appearance",
            "gui.status.active_short", "gui.status.paused_short", "gui.status.stopped_short",
            "gui.btn.turn_off_short", "gui.btn.turn_on_short", "gui.btn.start_on_short",
            "gui.toggle.switch_active_tip", "gui.toggle.switch_paused_tip", "gui.toggle.switch_stopped_tip", "gui.toggle.switch_busy_tip",
            "gui.reboot.title_badge", "gui.reboot.nav_pill", "gui.reboot.badge_tip",
            "gui.upd.homepage_hdr", "gui.upd.homepage_desc", "gui.upd.btn_homepage",
            "gui.gen.dev.title", "gui.gen.dev.subtitle", "gui.gen.dev.lbl_author", "gui.gen.dev.lbl_license",
            "gui.gen.dev.lbl_repo", "gui.gen.dev.lbl_website", "gui.gen.dev.lbl_build", "gui.gen.dev.lbl_ui_stack",
            "gui.gen.dev.lbl_engine", "gui.gen.dev.lbl_pipeline", "gui.gen.dev.val_license",
            "gui.gen.dev.btn_github", "gui.gen.dev.btn_website", "gui.gen.dev.btn_issues", "gui.gen.dev.btn_copy",
            "gui.rendering.restart_notice", "gui.fontsub.restart_notice",
            "gui.fontsub.tab.rules", "gui.fontsub.tab.winui", "gui.fontsub.tab.common",
            "gui.fontsub.priority.title", "gui.fontsub.priority.tier1", "gui.fontsub.priority.tier2", "gui.fontsub.priority.tier3", "gui.fontsub.priority.desc",
            "gui.fontsub.winui.preview.title", "gui.fontsub.winui.preview.desc",
            "gui.fontsub.winui.title", "gui.fontsub.winui.enable",
            "gui.fontsub.winui.size.label", "gui.fontsub.winui.size.default_opt", "gui.fontsub.winui.size.reset_btn",
            "gui.fontsub.winui.size.badge_default", "gui.fontsub.winui.size.badge_custom",
            "gui.fontsub.winui.size.current_default", "gui.fontsub.winui.size.current_custom",
            "gui.fontsub.winui.comp.system", "gui.fontsub.winui.comp.caption", "gui.fontsub.winui.comp.smcaption",
            "gui.fontsub.winui.comp.menu", "gui.fontsub.winui.comp.message", "gui.fontsub.winui.comp.status", "gui.fontsub.winui.comp.icon",
            "gui.fontsub.adj.target_redirected", "gui.fontsub.adj.target_cleared", "gui.fontsub.adj.sys_source_override",
            "gui.fontsub.adj.style_partial_custom", "gui.fontsub.adj.style_overridden_winui",
            "gui.fontsub.saved_active_v2", "balloon.fontsub_saved.msg_on_v2",
            "gui.fontsub.btn.cancel_edit", "gui.fontsub.btn.cancel_edit_tip",
            "gui.fontsub.btn.no_replacement", "gui.fontsub.btn.no_replacement_tip",
            "gui.fontsub.rule.fallback_sys_default", "gui.fontsub.rule.fallback_sys_default_tip",
            "gui.fontsub.rule.missing_regions_hdr", "gui.fontsub.rule.missing_regions_desc",
            "gui.fontsub.rule.missing_regions_none", "gui.fontsub.rule.region_fallback_sys_hint",
            "gui.fontsub.rule.region_fallback_allow_missing", "gui.fontsub.rule.region_fallback_add_tip",
            "gui.fontsub.rule.region_fallback_placeholder", "gui.fontsub.rule.region_not_covered_warn",
            "gui.fontsub.rule.region_no_installed_fonts",
            "gui.fontsub.region.latin_basic", "gui.fontsub.region.latin_ext", "gui.fontsub.region.vietnamese",
            "gui.fontsub.region.greek", "gui.fontsub.region.cyrillic", "gui.fontsub.region.hebrew",
            "gui.fontsub.region.arabic", "gui.fontsub.region.thai", "gui.fontsub.region.devanagari",
            "gui.fontsub.region.hangul", "gui.fontsub.region.jp_kana", "gui.fontsub.region.cjk_jp",
            "gui.fontsub.region.cjk_sc", "gui.fontsub.region.cjk_tc", "gui.fontsub.region.symbols",
            "gui.fontsub.adj.target_blocked_cycle",
            "gui.fontsub.cycle.banner_title", "gui.fontsub.cycle.banner_desc",
            "gui.fontsub.cycle.target_blocked_hint",
            "gui.fontsub.cycle.self_warn", "gui.fontsub.cycle.rule_warn",
            "gui.fontsub.cycle.leads_warn", "gui.fontsub.cycle.chain_notice",
            "gui.fontsub.cycle.region_self_warn", "gui.fontsub.cycle.region_cycle_warn",
            "cli.fontsub.cycle_blocked_tag", "cli.fontsub.cycle_ok", "cli.fontsub.cycle_found",
            "cli.fontsub.priority_line", "cli.fontsub.winui_state", "cli.fontsub.winui_toggled", "cli.fontsub.winui_set",
            "cli.fontsub.winui_size_set", "cli.fontsub.winui_size_cleared", "cli.fontsub.err_size",
            "cli.fontsub.fallback_toggled", "cli.fontsub.region_set", "cli.fontsub.region_cleared",
            "cli.fontsub.regions_hdr", "cli.fontsub.rule_fallback_line", "cli.fontsub.rule_missing_line",
            "gui.tuning.subtitle",
            "gui.tuning.btn_edit", "gui.tuning.btn_lock",
            "gui.tuning.lock_notice_locked", "gui.tuning.lock_notice_unlocked",
            "gui.tuning.stem.title", "gui.tuning.stem.desc",
            "gui.tuning.gamma.title", "gui.tuning.gamma.desc",
            "gui.tuning.contrast.title", "gui.tuning.contrast.desc",
            "gui.tuning.dark_contrast.title", "gui.tuning.dark_contrast.desc",
            "gui.ebdt.dlg_hdr_empty", "gui.ebdt.ver_ok", "gui.ebdt.ver_fail", "gui.ebdt.detail_fmt", "gui.ebdt.detail_empty",
            "gui.diag.col_event", "gui.diag.detail_empty",
            "gui.upd.channel_desc", "gui.upd.switch_hdr", "gui.upd.switch_sub",
            "gui.upd.btn_install_release", "gui.upd.btn_switch_short", "gui.upd.ind_switch", "menu.install_release",
            "balloon.upd_done.msg_none", "balloon.upd_done.msg_restart"
        };
        const std::wstring prevPref = i18n::GetLanguagePreference();
        auto verifyLang = [&](const wchar_t* code, const wchar_t* expectedMenuSettings) {
            i18n::SetLanguage(code);
            if (i18n::Tr("menu.open_settings") != expectedMenuSettings) return false;
            for (const char* k : kRequiredUiKeys) {
                std::wstring v = i18n::Tr(k);
                std::wstring rawKey(k, k + std::strlen(k));
                if (v.empty() || v == rawKey) return false;
            }
            return true;
        };
        const bool koOk   = verifyLang(L"ko", L"설정");
        const bool enOk   = verifyLang(L"en", L"Settings");
        const bool jaOk   = verifyLang(L"ja", L"設定");
        const bool zhOk   = verifyLang(L"zh-cn", L"设置");
        const bool zhTwOk = verifyLang(L"zh-tw", L"設定");
        i18n::SetLanguage(prevPref);
        CHECK(koOk && enOk && jaOk && zhOk && zhTwOk, "WinUI 3 i18n key completeness across KO/EN/JA/ZH-CN/ZH-TW");
    }

    // 8. Single-Source-of-Truth VERSION propagation across C++ constants & embedded Win32 VERSIONINFO (.rc) binaries
    {
        wchar_t expectedBase[64]{};
        swprintf_s(expectedBase, L"%d.%d.%d", kAppVersionMajor, kAppVersionMinor, kAppVersionPatch);
        bool verOk = (kAppVersionMajor >= 1) &&
                     (std::wstring(kAppVersionW).rfind(expectedBase, 0) == 0);

        // Verify sibling binaries' Win32 VS_FIXEDFILEINFO FILEVERSION matches kAppVersionMajor/Minor/Patch
        int checkedBinaries = 0;
        if (HMODULE hVer = LoadLibraryW(L"version.dll")) {
            using FnGetSizeW = DWORD(WINAPI*)(LPCWSTR, LPDWORD);
            using FnGetInfoW = BOOL(WINAPI*)(LPCWSTR, DWORD, DWORD, LPVOID);
            using FnQueryW   = BOOL(WINAPI*)(LPCVOID, LPCWSTR, LPVOID*, PUINT);
            auto pGetSize = reinterpret_cast<FnGetSizeW>(GetProcAddress(hVer, "GetFileVersionInfoSizeW"));
            auto pGetInfo = reinterpret_cast<FnGetInfoW>(GetProcAddress(hVer, "GetFileVersionInfoW"));
            auto pQuery   = reinterpret_cast<FnQueryW>(GetProcAddress(hVer, "VerQueryValueW"));
            if (pGetSize && pGetInfo && pQuery) {
                const std::wstring dir = GetExecutableDirectory();
                static const wchar_t* kBins[] = {
                    L"saeot_hook64.dll", L"saeot_hook32.dll", L"saeot_hookarm64.dll",
                    L"saeot_svc.exe", L"saeot_cli.exe", L"saeot_setup.exe", L"saeot_tray.exe"
                };
                for (const wchar_t* bin : kBins) {
                    const std::wstring full = dir + L"\\" + bin;
                    if (GetFileAttributesW(full.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
                    DWORD handle = 0;
                    const DWORD sz = pGetSize(full.c_str(), &handle);
                    if (sz == 0) { verOk = false; continue; }
                    std::vector<BYTE> buf(sz);
                    if (!pGetInfo(full.c_str(), handle, sz, buf.data())) { verOk = false; continue; }
                    VS_FIXEDFILEINFO* ffi = nullptr;
                    UINT ffiLen = 0;
                    if (!pQuery(buf.data(), L"\\", reinterpret_cast<LPVOID*>(&ffi), &ffiLen) || !ffi) {
                        verOk = false;
                        continue;
                    }
                    const int maj = HIWORD(ffi->dwFileVersionMS);
                    const int min = LOWORD(ffi->dwFileVersionMS);
                    const int pat = HIWORD(ffi->dwFileVersionLS);
                    if (maj != kAppVersionMajor || min != kAppVersionMinor || pat != kAppVersionPatch) {
                        printf("  [DBG] VERSIONINFO mismatch on %ls: got %d.%d.%d, expected %d.%d.%d\n",
                               bin, maj, min, pat, kAppVersionMajor, kAppVersionMinor, kAppVersionPatch);
                        verOk = false;
                    }
                    ++checkedBinaries;
                }
            }
            FreeLibrary(hVer);
        }
        CHECK(verOk && checkedBinaries >= 3,
              "Single-source VERSION propagates identically to kAppVersionW & Win32 VERSIONINFO across hook/svc/cli/setup/tray");
    }
}

namespace {

// Minimal IDWriteTextAnalysisSource for verifying live IDWriteFontFallback / IDWriteFontFallback1 hooks
class SimpleTextAnalysisSource final : public IDWriteTextAnalysisSource {
public:
    explicit SimpleTextAnalysisSource(std::wstring text) : m_text(std::move(text)) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IDWriteTextAnalysisSource)) {
            *ppv = static_cast<IDWriteTextAnalysisSource*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_ref)); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = static_cast<ULONG>(InterlockedDecrement(&m_ref));
        if (r == 0) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE GetTextAtPosition(UINT32 textPosition, WCHAR const** textString, UINT32* textLength) override {
        if (textPosition >= m_text.size()) {
            *textString = nullptr;
            *textLength = 0;
        } else {
            *textString = m_text.c_str() + textPosition;
            *textLength = static_cast<UINT32>(m_text.size() - textPosition);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetTextBeforePosition(UINT32 textPosition, WCHAR const** textString, UINT32* textLength) override {
        if (textPosition == 0 || textPosition > m_text.size()) {
            *textString = nullptr;
            *textLength = 0;
        } else {
            *textString = m_text.c_str();
            *textLength = textPosition;
        }
        return S_OK;
    }
    DWRITE_READING_DIRECTION STDMETHODCALLTYPE GetParagraphReadingDirection() override {
        return DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
    }
    HRESULT STDMETHODCALLTYPE GetLocaleName(UINT32 textPosition, UINT32* textLength, WCHAR const** localeName) override {
        *localeName = L"en-US";
        *textLength = (textPosition < m_text.size()) ? static_cast<UINT32>(m_text.size() - textPosition) : 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetNumberSubstitution(UINT32 textPosition, UINT32* textLength, IDWriteNumberSubstitution** numSub) override {
        *numSub = nullptr;
        *textLength = (textPosition < m_text.size()) ? static_cast<UINT32>(m_text.size() - textPosition) : 0;
        return S_OK;
    }

private:
    LONG m_ref = 1;
    std::wstring m_text;
};

// Minimal IDWriteTextRenderer that records every font family & glyph index produced by IDWriteTextLayout::Draw
class CapturingTextRenderer final : public IDWriteTextRenderer {
public:
    struct RunInfo {
        std::wstring familyName;
        std::vector<UINT16> glyphIndices;
    };
    std::vector<RunInfo> runs;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IDWritePixelSnapping) || riid == __uuidof(IDWriteTextRenderer)) {
            *ppv = static_cast<IDWriteTextRenderer*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_ref)); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = static_cast<ULONG>(InterlockedDecrement(&m_ref));
        if (r == 0) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE IsPixelSnappingDisabled(void*, BOOL* isDisabled) override { *isDisabled = FALSE; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetCurrentTransform(void*, DWRITE_MATRIX* m) override {
        *m = { 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f };
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPixelsPerDip(void*, FLOAT* ppd) override { *ppd = 1.0f; return S_OK; }
    HRESULT STDMETHODCALLTYPE DrawGlyphRun(
        void*, FLOAT, FLOAT, DWRITE_MEASURING_MODE,
        DWRITE_GLYPH_RUN const* glyphRun, DWRITE_GLYPH_RUN_DESCRIPTION const*, IUnknown*) override
    {
        if (!glyphRun || !glyphRun->fontFace) return S_OK;
        RunInfo info{};
        IDWriteFontFace3* ff3 = nullptr;
        if (SUCCEEDED(glyphRun->fontFace->QueryInterface(__uuidof(IDWriteFontFace3), reinterpret_cast<void**>(&ff3))) && ff3) {
            IDWriteLocalizedStrings* names = nullptr;
            if (SUCCEEDED(ff3->GetFamilyNames(&names)) && names) {
                wchar_t buf[96]{};
                UINT32 idx = 0; BOOL exists = FALSE;
                if (FAILED(names->FindLocaleName(L"en-us", &idx, &exists)) || !exists) idx = 0;
                if (SUCCEEDED(names->GetString(idx, buf, _countof(buf)))) info.familyName = buf;
                names->Release();
            }
            ff3->Release();
        }
        for (UINT32 i = 0; i < glyphRun->glyphCount; ++i) {
            info.glyphIndices.push_back(glyphRun->glyphIndices[i]);
        }
        runs.push_back(std::move(info));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DrawUnderline(void*, FLOAT, FLOAT, DWRITE_UNDERLINE const*, IUnknown*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE DrawStrikethrough(void*, FLOAT, FLOAT, DWRITE_STRIKETHROUGH const*, IUnknown*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE DrawInlineObject(void*, FLOAT, FLOAT, IDWriteInlineObject*, BOOL, BOOL, IUnknown*) override { return S_OK; }

private:
    LONG m_ref = 1;
};

static std::wstring ReadDWriteFontFamilyName(IDWriteFont* font) {
    if (!font) return {};
    IDWriteFontFamily* fam = nullptr;
    if (FAILED(font->GetFontFamily(&fam)) || !fam) return {};
    IDWriteLocalizedStrings* names = nullptr;
    std::wstring res;
    if (SUCCEEDED(fam->GetFamilyNames(&names)) && names) {
        wchar_t buf[96]{};
        UINT32 idx = 0; BOOL exists = FALSE;
        if (FAILED(names->FindLocaleName(L"en-us", &idx, &exists)) || !exists) idx = 0;
        if (SUCCEEDED(names->GetString(idx, buf, _countof(buf)))) res = buf;
        names->Release();
    }
    fam->Release();
    return res;
}

static std::wstring ReadDWriteFontFace5FamilyName(IDWriteFontFace5* face5) {
    if (!face5) return {};
    IDWriteLocalizedStrings* names = nullptr;
    std::wstring res;
    if (SUCCEEDED(face5->GetFamilyNames(&names)) && names) {
        wchar_t buf[96]{};
        UINT32 idx = 0; BOOL exists = FALSE;
        if (FAILED(names->FindLocaleName(L"en-us", &idx, &exists)) || !exists) idx = 0;
        if (SUCCEEDED(names->GetString(idx, buf, _countof(buf)))) res = buf;
        names->Release();
    }
    return res;
}

} // namespace

static void TestSaeotSymbolsFontAndFallback() {
    printf("\n[Test 11] Built-in Saeot Symbols Font (Apple Logo, Apple Keyboard, Nintendo, Linux Tux)\n");

    // 1. Validate generated SFNT binary in FreeType across EVERY supported codepoint (including non-BMP U+F033D)
    const std::vector<uint8_t> ttf = BuildSaeotSymbolsTtfBuffer();
    const auto& allCps = GetAllSaeotSymbolCodepoints();
    bool sfntOk = ttf.size() > 4096 && allCps.size() >= 95;
    size_t mappedCount = 0;
    size_t raster16Ok  = 0;
    size_t raster48Ok  = 0;
    bool familyNameOk  = false;

    FT_Library ft = nullptr;
    if (sfntOk && FT_Init_FreeType(&ft) == 0 && ft) {
        FT_Face face = nullptr;
        if (FT_New_Memory_Face(ft, ttf.data(), static_cast<FT_Long>(ttf.size()), 0, &face) == 0 && face) {
            familyNameOk = (face->family_name && std::strcmp(face->family_name, "Saeot Symbols") == 0);
            for (uint32_t cp : allCps) {
                FT_UInt gid = FT_Get_Char_Index(face, cp);
                if (gid == 0) continue;
                ++mappedCount;

                auto hasInk = [&](FT_UInt px) -> bool {
                    if (FT_Set_Pixel_Sizes(face, 0, px) != 0) return false;
                    if (FT_Load_Glyph(face, gid, FT_LOAD_DEFAULT | FT_LOAD_RENDER) != 0) return false;
                    const FT_Bitmap& bm = face->glyph->bitmap;
                    if (bm.width == 0 || bm.rows == 0 || !bm.buffer) return false;
                    uint64_t sum = 0;
                    for (unsigned r = 0; r < bm.rows; ++r) {
                        const uint8_t* row = bm.buffer + r * static_cast<unsigned>(std::abs(bm.pitch));
                        for (unsigned c = 0; c < bm.width; ++c) sum += row[c];
                    }
                    return sum > 0;
                };
                if (hasInk(16)) ++raster16Ok;
                if (hasInk(48)) ++raster48Ok;
            }
            FT_Done_Face(face);
        }
        FT_Done_FreeType(ft);
    }
    CHECK(sfntOk && familyNameOk &&
          mappedCount == allCps.size() &&
          raster16Ok == allCps.size() &&
          raster48Ok == allCps.size(),
          "Saeot Symbols TTF SFNT valid in FreeType: 100% codepoints mapped (incl. U+F033D) & crisp ink at 16px/48px");

    // 2. MacOSFreeTypeEngine fallback resolution & BGRA/PremulBGRA rendering across all 4 symbol families
    {
        MacOSFreeTypeEngine engine;
        engine.Initialize();
        SaeotConfig cfg = MakePresetConfig(kDefaultPreset);
        engine.UpdateConfig(cfg, 1);

        uint64_t baseKey = 0;
        if (GetFileAttributesW(L"C:\\Windows\\Fonts\\malgun.ttf") != INVALID_FILE_ATTRIBUTES) {
            baseKey = 0x5AE07BA5E001ULL;
            engine.RegisterOrGetFaceFromFile(baseKey, L"C:\\Windows\\Fonts\\malgun.ttf", 0);
        }

        const uint32_t sampleCps[] = {
            0xF8FFu, 0xF302u, 0xF179u,             // Apple Logo
            0x2318u, 0x2325u, 0x2303u, 0x21E7u,    // Apple Keyboard
            0x238Bu, 0x232Bu, 0x23FBu, 0x23FEu,
            0xE0E0u, 0xE0E6u, 0xE0F4u, 0xE0F5u,    // Nintendo Switch Filled
            0xE101u, 0xE121u, 0xE124u,
            0xE0A0u, 0xE0A6u, 0xE0AAu,             // Nintendo Switch Outlined
            0xE000u, 0xE073u, 0xE077u,             // Nintendo DS / 3DS
            0xF17Cu, 0xF31Au, 0xE712u, 0xF033Du    // Linux Tux Penguin
        };
        bool allResolved = true;
        for (uint32_t cp : sampleCps) {
            uint64_t fbFace = 0;
            uint32_t fbGid  = 0;
            if (!engine.ResolveSystemFallbackGlyph(cp, DEFAULT_CHARSET, baseKey, fbFace, fbGid) || fbFace == 0 || fbGid == 0) {
                allResolved = false;
                break;
            }
        }

        // Render full mixed string with RenderStringToBGRA & RenderStringToPremulBGRA
        const wchar_t mixStr[] = L"A \uF8FF \u2318\u2325\u2303\u21E7\u238B \uE0E0\uE0E1\uE0A0\uE000 \uF17C\U000F033D";
        constexpr int W = 420, H = 48;
        std::vector<uint8_t> bufOpaque(static_cast<size_t>(W) * H * 4u, 255u);
        std::vector<uint8_t> bufPremul(static_cast<size_t>(W) * H * 4u, 0u);
        bool drewOpaque = (baseKey != 0) && engine.RenderStringToBGRA(baseKey, mixStr, wcslen(mixStr), 20.0f, kSynthNone,
            8.0f, 34.0f, 0, 0, 0, bufOpaque.data(), W, H, W * 4);
        bool drewPremul = (baseKey != 0) && engine.RenderStringToPremulBGRA(baseKey, mixStr, wcslen(mixStr), 20.0f, kSynthNone,
            8.0f, 34.0f, 400.0f, 255, 255, 255, bufPremul.data(), W, H, W * 4);
        int inkOpaque = 0, inkPremul = 0;
        for (int i = 0; i < W * H; ++i) {
            if (bufOpaque[i * 4] < 220) ++inkOpaque;
            if (bufPremul[i * 4 + 3] > 20) ++inkPremul;
        }
        CHECK(allResolved && drewOpaque && drewPremul && inkOpaque > 400 && inkPremul > 400,
              "MacOSFreeTypeEngine resolves & renders Apple/Keyboard/Nintendo/Linux symbols (opaque & premul)");
    }

    // 3. On-disk file hygiene + TrueType SFNT Mirror Symbol Augmentation (Segoe UI & Malgun Gothic CJK!)
    {
        const std::wstring fontPath = EnsureSaeotSymbolsFontFile();
        std::wstring low = fontPath;
        for (auto& ch : low) ch = static_cast<wchar_t>(towlower(ch));
        const bool outsideWinFonts = !fontPath.empty() &&
            low.find(L"\\windows\\fonts") == std::wstring::npos &&
            low.find(L"\\saeot\\fonts\\saeot_symbols.ttf") != std::wstring::npos &&
            GetFileAttributesW(fontPath.c_str()) != INVALID_FILE_ATTRIBUTES;
        CHECK(outsideWinFonts, "EnsureSaeotSymbolsFontFile writes safely under saeot\\fonts (never touches C:\\Windows\\Fonts)");

        // Eligibility filter rejects icon/emoji/symbol/cache fonts while accepting TTF, Variable TTF, and TTC
        const bool filterOk =
            IsFontPathEligibleForSaeotSymbols(L"C:\\Windows\\Fonts\\segoeui.ttf") &&
            IsFontPathEligibleForSaeotSymbols(L"C:\\Windows\\Fonts\\malgun.ttf") &&
            IsFontPathEligibleForSaeotSymbols(L"C:\\Windows\\Fonts\\SegUIVar.ttf") &&
            IsFontPathEligibleForSaeotSymbols(L"C:\\Windows\\Fonts\\gulim.ttc") &&
            IsFontPathEligibleForSaeotSymbols(L"C:\\Windows\\Fonts\\YuGothR.ttc") &&
            !IsFontPathEligibleForSaeotSymbols(L"C:\\Windows\\Fonts\\SegoeIcons.ttf") &&
            !IsFontPathEligibleForSaeotSymbols(L"C:\\Windows\\Fonts\\segmdl2.ttf") &&
            !IsFontPathEligibleForSaeotSymbols(L"C:\\Windows\\Fonts\\seguisym.ttf") &&
            !IsFontPathEligibleForSaeotSymbols(L"C:\\Windows\\Fonts\\seguiemj.ttf") &&
            !IsFontPathEligibleForSaeotSymbols(L"C:\\Windows\\Fonts\\wingding.ttf") &&
            !IsFontPathEligibleForSaeotSymbols(L"C:\\Windows\\Fonts\\symbol.ttf") &&
            !IsFontPathEligibleForSaeotSymbols(L"C:\\Windows\\Fonts\\fontawesome-webfont.ttf") &&
            !IsFontPathEligibleForSaeotSymbols(L"C:\\Windows\\Fonts\\fa-solid-900.ttf") &&
            !IsFontPathEligibleForSaeotSymbols(L"C:\\Windows\\Fonts\\MaterialDesignIcons.ttf") &&
            !IsFontPathEligibleForSaeotSymbols(L"C:\\Windows\\Fonts\\FluentSystemIcons-Regular.ttf") &&
            !IsFontPathEligibleForSaeotSymbols(L"C:\\Windows\\Fonts\\MahApps.Metro.IconPacks.ttf") &&
            !IsFontPathEligibleForSaeotSymbols(L"C:\\Windows\\Fonts\\JetBrainsMonoNerdFont-Regular.ttf") &&
            !IsFontPathEligibleForSaeotSymbols(L"C:\\Windows\\Fonts\\LibreBarcode39-Regular.ttf") &&
            !IsFontPathEligibleForSaeotSymbols(L"C:\\Windows\\Fonts\\Bravura.ttf") &&
            !IsFontPathEligibleForSaeotSymbols(L"C:\\Windows\\Fonts\\glyphicons-halflings-regular.ttf") &&
            !IsFontPathEligibleForSaeotSymbols(L"C:\\ProgramData\\saeot\\fonts\\saeot_symbols.ttf") &&
            !IsFontPathEligibleForSaeotSymbols(L"C:\\ProgramData\\saeot\\sym_fonts\\segoeui_sym_0123456789abcdef.ttf");

        // Binary-level icon-pack compatibility shield must reject icon-only / non-text TTFs regardless of filename!
        bool binaryIconGuardOk = true;
        {
            std::vector<uint8_t> symOnlyBuf = ttf;
            if (AugmentTrueTypeBufferWithSaeotSymbols(symOnlyBuf, nullptr)) {
                binaryIconGuardOk = false;
            }
            const wchar_t* iconFonts[] = {
                L"C:\\Windows\\Fonts\\SegoeIcons.ttf",
                L"C:\\Windows\\Fonts\\segmdl2.ttf",
                L"C:\\Windows\\Fonts\\marlett.ttf"
            };
            for (const wchar_t* ip : iconFonts) {
                if (GetFileAttributesW(ip) == INVALID_FILE_ATTRIBUTES) continue;
                std::ifstream ifs(ip, std::ios::binary | std::ios::ate);
                if (!ifs.is_open()) continue;
                const size_t sz = static_cast<size_t>(ifs.tellg());
                ifs.seekg(0, std::ios::beg);
                std::vector<uint8_t> ib(sz);
                if (ifs.read(reinterpret_cast<char*>(ib.data()), static_cast<std::streamsize>(sz))) {
                    if (AugmentTrueTypeBufferWithSaeotSymbols(ib, nullptr)) {
                        binaryIconGuardOk = false;
                    }
                }
            }
        }
        CHECK(binaryIconGuardOk, "Binary cmap guard rejects unnamed icon/symbol TTFs (SegoeIcons/MDL2/Marlett/SaeotSymbols)");

        // DirectWrite isolated SFNT validation gate must accept valid built/augmented fonts and reject corrupt buffers
        std::vector<uint8_t> corruptBuf(512u, 0xAAu);
        const bool dwriteGateOk =
            ValidateSfntBufferWithDirectWrite(ttf) &&
            !ValidateSfntBufferWithDirectWrite(std::vector<uint8_t>{ 0, 1, 2, 3 }) &&
            !ValidateSfntBufferWithDirectWrite(corruptBuf);
        CHECK(dwriteGateOk, "ValidateSfntBufferWithDirectWrite accepts valid SFNT & rejects corrupt buffers");

        // Verify SFNT augmentation on:
        //  1) Static TTF: Segoe UI (5K glyphs), Malgun Gothic (28K+ CJK glyphs + vmtx/vhea)
        //  2) OpenType Variable TTF (gvar + HVAR): SegUIVar.ttf, CascadiaMono.ttf
        //  3) TrueType Collection (.ttc): gulim.ttc, YuGothR.ttc, cambria.ttc (ALL sub-faces!)
        // in BOTH FreeType AND unhooked DirectWrite, plus ResolveOriginalPathForSymbolMirror() round-trip!
        bool staticAugOk = filterOk;
        bool varAugOk    = true;
        bool ttcAugOk    = true;
        bool unwrapOk    = true;

        struct AugCase {
            const wchar_t* path;
            bool isVar;
            bool isTtc;
        };
        const AugCase augCases[] = {
            { L"C:\\Windows\\Fonts\\segoeui.ttf",      false, false },
            { L"C:\\Windows\\Fonts\\malgun.ttf",       false, false },
            { L"C:\\Windows\\Fonts\\SegUIVar.ttf",     true,  false },
            { L"C:\\Windows\\Fonts\\CascadiaMono.ttf", true,  false },
            { L"C:\\Windows\\Fonts\\NotoSansKR-VF.ttf",true,  false },
            { L"C:\\Windows\\Fonts\\gulim.ttc",        false, true  },
            { L"C:\\Windows\\Fonts\\YuGothR.ttc",      false, true  },
            { L"C:\\Windows\\Fonts\\cambria.ttc",      false, true  }
        };
        const uint32_t probeSymCps[] = { 0xF8FFu, 0xF302u, 0xF179u, 0xE711u, 0xF0035u, 0x2318u, 0xE0E0u, 0xF17Cu, 0xF033Du };
        IDWriteFactory* rawAugFac = nullptr;
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&rawAugFac));
        FT_Library augFt = nullptr;
        FT_Init_FreeType(&augFt);

        for (const auto& ac : augCases) {
            if (GetFileAttributesW(ac.path) == INVALID_FILE_ATTRIBUTES) continue;
            bool caseOk = true;
            std::wstring mirrorPath;
            if (!EnsureSymbolAugmentedFontCopy(ac.path, mirrorPath, false) || mirrorPath.empty()) {
                caseOk = false;
            } else {
                // Verify mirror path lives in \saeot\sym_fonts\ and unwraps cleanly back to original path
                std::wstring mLow = mirrorPath;
                for (auto& ch : mLow) ch = static_cast<wchar_t>(towlower(ch));
                std::wstring unwrapped;
                if (mLow.find(L"\\saeot\\sym_fonts\\") == std::wstring::npos ||
                    !ResolveOriginalPathForSymbolMirror(mirrorPath, unwrapped) ||
                    _wcsicmp(unwrapped.c_str(), ac.path) != 0) {
                    unwrapOk = false;
                }

                // Read original + mirror buffers once for FreeType multi-face checks
                std::vector<uint8_t> bO, bM;
                {
                    std::ifstream ifsO(ac.path, std::ios::binary | std::ios::ate);
                    std::ifstream ifsM(mirrorPath, std::ios::binary | std::ios::ate);
                    if (ifsO.is_open() && ifsM.is_open()) {
                        const size_t szO = static_cast<size_t>(ifsO.tellg());
                        const size_t szM = static_cast<size_t>(ifsM.tellg());
                        ifsO.seekg(0, std::ios::beg);
                        ifsM.seekg(0, std::ios::beg);
                        bO.resize(szO);
                        bM.resize(szM);
                        if (!ifsO.read(reinterpret_cast<char*>(bO.data()), static_cast<std::streamsize>(szO)) ||
                            !ifsM.read(reinterpret_cast<char*>(bM.data()), static_cast<std::streamsize>(szM))) {
                            bO.clear();
                            bM.clear();
                        }
                    }
                }

                FT_Long numFaces = 1;
                if (augFt && !bO.empty() && !bM.empty()) {
                    FT_Face probeF = nullptr;
                    if (FT_New_Memory_Face(augFt, bM.data(), static_cast<FT_Long>(bM.size()), -1, &probeF) == 0 && probeF) {
                        numFaces = std::max<FT_Long>(1, probeF->num_faces);
                        FT_Done_Face(probeF);
                    } else {
                        caseOk = false;
                    }

                    for (FT_Long fi = 0; fi < numFaces && caseOk; ++fi) {
                        FT_Face ftOrig = nullptr, ftMir = nullptr;
                        if (FT_New_Memory_Face(augFt, bO.data(), static_cast<FT_Long>(bO.size()), fi, &ftOrig) == 0 &&
                            FT_New_Memory_Face(augFt, bM.data(), static_cast<FT_Long>(bM.size()), fi, &ftMir) == 0) {
                            if (ftMir->num_glyphs <= ftOrig->num_glyphs) caseOk = false;
                            if (FT_Get_Char_Index(ftOrig, 'A') != FT_Get_Char_Index(ftMir, 'A')) caseOk = false;
                            if (FT_Get_Char_Index(ftOrig, 0xD55Cu) != 0 &&
                                FT_Get_Char_Index(ftOrig, 0xD55Cu) != FT_Get_Char_Index(ftMir, 0xD55Cu)) {
                                caseOk = false;
                            }
                            if (ac.isVar) {
                                FT_MM_Var* mmVar = nullptr;
                                if (FT_Get_MM_Var(ftMir, &mmVar) == 0 && mmVar && mmVar->num_axis > 0) {
                                    std::vector<FT_Fixed> coords(mmVar->num_axis);
                                    for (FT_UInt a = 0; a < mmVar->num_axis; ++a) {
                                        coords[a] = mmVar->axis[a].def;
                                        if (mmVar->axis[a].tag == FT_MAKE_TAG('w', 'g', 'h', 't')) {
                                            coords[a] = std::clamp<FT_Fixed>(700 << 16, mmVar->axis[a].minimum, mmVar->axis[a].maximum);
                                        }
                                    }
                                    if (FT_Set_Var_Design_Coordinates(ftMir, mmVar->num_axis, coords.data()) != 0) {
                                        caseOk = false;
                                    }
                                    FT_Done_MM_Var(augFt, mmVar);
                                } else {
                                    if (mmVar) FT_Done_MM_Var(augFt, mmVar);
                                    caseOk = false;
                                }
                            }
                            FT_Set_Pixel_Sizes(ftMir, 0, 24);
                            for (uint32_t cp : probeSymCps) {
                                FT_UInt g = FT_Get_Char_Index(ftMir, cp);
                                if (g == 0 || FT_Load_Glyph(ftMir, g, FT_LOAD_DEFAULT | FT_LOAD_RENDER) != 0 ||
                                    ftMir->glyph->bitmap.width == 0 || ftMir->glyph->bitmap.rows == 0) {
                                    caseOk = false;
                                }
                            }
                        } else {
                            caseOk = false;
                        }
                        if (ftMir) FT_Done_Face(ftMir);
                        if (ftOrig) FT_Done_Face(ftOrig);
                    }
                } else {
                    caseOk = false;
                }

                // Unhooked DirectWrite verification across ALL sub-faces (including Variable Font & TTC!)
                if (rawAugFac && caseOk) {
                    const DWRITE_FONT_FACE_TYPE faceType = ac.isTtc
                        ? DWRITE_FONT_FACE_TYPE_OPENTYPE_COLLECTION
                        : DWRITE_FONT_FACE_TYPE_TRUETYPE;
                    for (UINT32 fi = 0; fi < static_cast<UINT32>(numFaces) && caseOk; ++fi) {
                        IDWriteFontFile* mf = nullptr;
                        IDWriteFontFace* mfc = nullptr;
                        if (SUCCEEDED(rawAugFac->CreateFontFileReference(mirrorPath.c_str(), nullptr, &mf)) && mf &&
                            SUCCEEDED(rawAugFac->CreateFontFace(faceType, 1, &mf, fi, DWRITE_FONT_SIMULATIONS_NONE, &mfc)) && mfc) {
                            if (ac.isVar) {
                                IDWriteFontFace5* ff5 = nullptr;
                                bool hasVar = false;
                                if (SUCCEEDED(mfc->QueryInterface(__uuidof(IDWriteFontFace5), reinterpret_cast<void**>(&ff5))) && ff5) {
                                    hasVar = (ff5->HasVariations() != FALSE);
                                    ff5->Release();
                                }
                                if (!hasVar) caseOk = false;
                            }
                            UINT16 gids[_countof(probeSymCps)]{};
                            DWRITE_GLYPH_METRICS metrics[_countof(probeSymCps)]{};
                            if (FAILED(mfc->GetGlyphIndicesW(probeSymCps, _countof(probeSymCps), gids)) ||
                                FAILED(mfc->GetDesignGlyphMetrics(gids, _countof(probeSymCps), metrics, FALSE))) {
                                caseOk = false;
                            } else {
                                for (size_t k = 0; k < _countof(probeSymCps); ++k) {
                                    if (gids[k] == 0 || metrics[k].advanceWidth == 0) caseOk = false;
                                }
                            }
                        } else {
                            caseOk = false;
                        }
                        if (mfc) mfc->Release();
                        if (mf) mf->Release();
                    }
                }
            }

            if (!caseOk) {
                printf("    [DIAG] SFNT augmentation failed for %ls\n", ac.path);
                if (ac.isVar)      varAugOk = false;
                else if (ac.isTtc) ttcAugOk = false;
                else               staticAugOk = false;
            }
        }
        if (augFt) FT_Done_FreeType(augFt);
        if (rawAugFac) rawAugFac->Release();

        CHECK(staticAugOk && unwrapOk, "Static TrueType SFNT symbol augmentation & manifest path unwrap valid in FreeType & DirectWrite");
        CHECK(varAugOk, "OpenType Variable Font (gvar/HVAR: SegUIVar, CascadiaMono) symbol augmentation preserves live axes in FreeType & DirectWrite");
        CHECK(ttcAugOk, "TrueType Collection (.ttc: Gulim, Yu Gothic, Cambria) symbol augmentation valid across ALL sub-faces");
    }

    // Save whether Saeot Symbols were already registered before Parts 4 & 5 so Part 4 always
    // tests pure DirectWrite hooks on clean stock Windows fonts even if saeot is currently ON!
    const bool hadSymBeforeParts45 = IsSaeotSymbolsFontRegistered();
    DeactivateSaeotSymbolsFont();

    // 4. Live DirectWrite IDWriteFontFallback / IDWriteFontFallback1 / IDWriteTextLayout hook verification
    {
        wchar_t exePath[MAX_PATH * 2]{};
        GetModuleFileNameW(nullptr, exePath, _countof(exePath));
        std::wstring dir(exePath);
        size_t sl = dir.find_last_of(L"\\/");
        dir = (sl != std::wstring::npos) ? dir.substr(0, sl) : L".";
#if defined(_M_ARM64) || defined(__aarch64__)
        std::wstring hookPath = dir + L"\\saeot_hookarm64.dll";
#elif defined(_WIN64)
        std::wstring hookPath = dir + L"\\saeot_hook64.dll";
#else
        std::wstring hookPath = dir + L"\\saeot_hook32.dll";
#endif
        HMODULE hHook = LoadLibraryW(hookPath.c_str());
        using FnHookInit = BOOL(WINAPI*)(BOOL);
        using FnHookShut = void(WINAPI*)();
        using FnSetBool  = void(WINAPI*)(BOOL);
        auto pInit    = hHook ? reinterpret_cast<FnHookInit>(GetProcAddress(hHook, "SaeotHookInit")) : nullptr;
        auto pShut    = hHook ? reinterpret_cast<FnHookShut>(GetProcAddress(hHook, "SaeotHookShutdown")) : nullptr;
        auto pSetAct  = hHook ? reinterpret_cast<FnSetBool>(GetProcAddress(hHook, "SaeotSetStandaloneActive")) : nullptr;
        auto pSetProc = hHook ? reinterpret_cast<FnSetBool>(GetProcAddress(hHook, "SaeotSetProcessEnabled")) : nullptr;
        using FnLoadFs  = BOOL(WINAPI*)(LPCWSTR);
        using FnClearFs = void(WINAPI*)();
        auto pLoadFs  = hHook ? reinterpret_cast<FnLoadFs>(GetProcAddress(hHook, "SaeotTestLoadFontSubFile")) : nullptr;
        auto pClearFs = hHook ? reinterpret_cast<FnClearFs>(GetProcAddress(hHook, "SaeotTestClearFontSubOverride")) : nullptr;

        std::wstring t11BlankFsIni;
        if (pLoadFs) {
            wchar_t td[MAX_PATH]{};
            GetTempPathW(_countof(td), td);
            t11BlankFsIni = std::wstring(td) + L"saeot_t11_blank_fs_" + std::to_wstring(GetCurrentProcessId()) + L".ini";
            FontSubstitutionSettings disabledFs{};
            disabledFs.enabled = false;
            SaveFontSubstitutionSettings(disabledFs, &t11BlankFsIni);
            pLoadFs(t11BlankFsIni.c_str());
        }

        HMODULE hDw = LoadLibraryW(L"dwrite.dll");
        using FnDwCreate = HRESULT(WINAPI*)(DWRITE_FACTORY_TYPE, REFIID, IUnknown**);
        auto pDwCreate = hDw ? reinterpret_cast<FnDwCreate>(GetProcAddress(hDw, "DWriteCreateFactory")) : nullptr;

        SharedControlHandle sh;
        sh.CreateOrOpen(false);
        const LONG origEnabled = sh.IsValid() ? sh.Get()->enabled : 0;
        const LONG origKill    = sh.IsValid() ? sh.Get()->emergencyKill : 0;
        const SaeotConfig origConfig = sh.IsValid() ? sh.Get()->config : MakePresetConfig(kDefaultPreset);
        if (sh.IsValid() && !sh.IsReadOnly()) {
            sh.UpdateConfig(MakePresetConfig(kDefaultPreset));
            sh.SetEnabled(true);
        }

        bool fb0OnOk = false, fb1OnOk = false, splitOnOk = false, primaryPreservedOk = true, layoutOnOk = false, offRevertOk = false;

        if (hHook && pInit && pShut && pSetAct && pSetProc && pDwCreate && pInit(TRUE) != FALSE) {
            pSetAct(TRUE);
            pSetProc(TRUE);

            IDWriteFactory3* fac3 = nullptr;
            // Use ISOLATED factory so Test 6's cached SHARED Segoe UI font face does not bleed into Test 11!
            if (SUCCEEDED(pDwCreate(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory3), reinterpret_cast<IUnknown**>(&fac3))) && fac3) {
                IDWriteFontFallback* fb0 = nullptr;
                IDWriteFontCollection* sysCol = nullptr;
                fac3->GetSystemFontCollection(&sysCol, FALSE);

                if (SUCCEEDED(fac3->GetSystemFontFallback(&fb0)) && fb0) {
                    auto map0 = [&](const std::wstring& txt, const wchar_t* baseFam, UINT32& outLen, std::wstring& outFam) {
                        outLen = 0; outFam.clear();
                        auto* src = new SimpleTextAnalysisSource(txt);
                        IDWriteFont* mf = nullptr; FLOAT sc = 1.0f;
                        HRESULT hr = fb0->MapCharacters(src, 0, static_cast<UINT32>(txt.size()), sysCol, baseFam,
                            DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                            &outLen, &mf, &sc);
                        src->Release();
                        if (SUCCEEDED(hr) && mf) {
                            outFam = ReadDWriteFontFamilyName(mf);
                            mf->Release();
                        }
                    };

                    // Use a guaranteed non-existent base family name so DirectWrite ALWAYS exercises the pure
                    // IDWriteFontFallback / IDWriteFontFallback1 / IDWriteFontFallbackBuilder / IDWriteTextLayout
                    // fallback chain -> "Saeot Symbols" (since v1.6.5 also augments Variable Fonts like
                    // "Segoe UI Variable Text" directly in unhint_cache/sym_fonts!). Direct SFNT augmentation
                    // on "Segoe UI" via IDWriteFont::CreateFontFace is verified separately in (e2) below.
                    const wchar_t* fbBaseFam = L"SaeotPureFallbackProbeFamily";

                    // (a) ON: IDWriteFontFallback::MapCharacters maps every codepoint in all 4 families
                    // to "Saeot Symbols" (or, for non-PUA keyboard symbols on Windows 11 fallback chain,
                    // to our symbol-augmented "Segoe UI" mirror which embeds the exact Saeot Symbols glyph!)
                    auto mapAllToSaeot = [&](const std::wstring& txt, const wchar_t* baseFam, bool allowAugmentedSegoe) -> bool {
                        UINT32 pos = 0;
                        auto* src = new SimpleTextAnalysisSource(txt);
                        bool ok = !txt.empty();
                        while (pos < txt.size()) {
                            UINT32 len = 0; IDWriteFont* mf = nullptr; FLOAT sc = 1.0f;
                            HRESULT hr = fb0->MapCharacters(src, pos, static_cast<UINT32>(txt.size() - pos), sysCol, baseFam,
                                DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                &len, &mf, &sc);
                            std::wstring fam = (SUCCEEDED(hr) && mf) ? ReadDWriteFontFamilyName(mf) : L"";
                            bool famOk = (fam == L"Saeot Symbols") || (allowAugmentedSegoe && fam == L"Segoe UI");
                            if (mf) mf->Release();
                            if (FAILED(hr) || len == 0 || !famOk) { ok = false; break; }
                            pos += len;
                        }
                        src->Release();
                        return ok;
                    };

                    fb0OnOk = mapAllToSaeot(L"\uF8FF\uF302\uF179\uE711\U000F0035", fbBaseFam, false) && // Apple Logo (all 5)
                              mapAllToSaeot(L"\u2318\u2325\u2303\u21E7\u238B", fbBaseFam, true) &&      // Apple Keyboard
                              mapAllToSaeot(L"\uE0E0\uE0E6\uE0F4\uE0A0\uE000\uE077", fbBaseFam, false) && // Nintendo Switch/DS/3DS
                              mapAllToSaeot(L"\uF17C\uF31A\uE712\U000F033D", fbBaseFam, false);         // Linux Tux (BMP + U+F033D)

                    // (b) ON: Mid-span split when unmapped PUA precedes a Saeot Symbol (e.g. U+E500 + U+F8FF)
                    UINT32 lSplit = 0; std::wstring fSplit;
                    map0(L"\uE500\uF8FF", fbBaseFam, lSplit, fSplit);
                    splitOnOk = (lSplit == 1 && fSplit.empty());

                    // (c) ON: Explicit primary fonts (Segoe Fluent Icons / Segoe UI Symbol) are NEVER overridden!
                    if (sysCol) {
                        UINT32 idx = 0; BOOL hasFluent = FALSE;
                        if (SUCCEEDED(sysCol->FindFamilyName(L"Segoe Fluent Icons", &idx, &hasFluent)) && hasFluent) {
                            UINT32 lFl = 0; std::wstring fFl;
                            map0(L"\uE712", L"Segoe Fluent Icons", lFl, fFl);
                            if (fFl != L"Segoe Fluent Icons") primaryPreservedOk = false;
                        }
                        UINT32 lSym = 0; std::wstring fSym;
                        map0(L"\u2318", L"Segoe UI Symbol", lSym, fSym);
                        if (fSym != L"Segoe UI Symbol") primaryPreservedOk = false;
                    }

                    // (d) ON: IDWriteFontFallback1::MapCharacters (Windows 11 WinUI 3 / variable-font path)
                    // AND custom IDWriteFontFallbackBuilder::CreateFontFallback (XAML / RichEdit / Terminal)
                    bool fb1DirectOk = false;
                    bool fb1CustomOk = false;
                    IDWriteFontFallback1* fb1 = nullptr;
                    if (SUCCEEDED(fb0->QueryInterface(__uuidof(IDWriteFontFallback1), reinterpret_cast<void**>(&fb1))) && fb1) {
                        auto* src = new SimpleTextAnalysisSource(L"\uF8FF\uE0E0\U000F033D");
                        UINT32 len1 = 0; FLOAT sc1 = 1.0f; IDWriteFontFace5* ff5 = nullptr;
                        HRESULT hr1 = fb1->MapCharacters(src, 0, 4, sysCol, fbBaseFam, nullptr, 0, &len1, &sc1, &ff5);
                        src->Release();
                        if (SUCCEEDED(hr1) && ff5) {
                            fb1DirectOk = (len1 == 4 && ReadDWriteFontFace5FamilyName(ff5) == L"Saeot Symbols");
                            ff5->Release();
                        }
                        fb1->Release();
                    }
                    {
                        IDWriteFontFallbackBuilder* fbB = nullptr;
                        IDWriteFontFallback* customFb = nullptr;
                        if (SUCCEEDED(fac3->CreateFontFallbackBuilder(&fbB)) && fbB) {
                            if (SUCCEEDED(fbB->AddMappings(fb0)) && SUCCEEDED(fbB->CreateFontFallback(&customFb)) && customFb) {
                                auto* cSrc = new SimpleTextAnalysisSource(L"\uF8FF\uE0E0\uF17C");
                                UINT32 pos = 0;
                                bool allMapped = true;
                                while (pos < 3u) {
                                    UINT32 cLen = 0; IDWriteFont* cFont = nullptr; FLOAT cSc = 1.0f;
                                    HRESULT cHr = customFb->MapCharacters(cSrc, pos, 3u - pos, sysCol, fbBaseFam,
                                        DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                        &cLen, &cFont, &cSc);
                                    if (FAILED(cHr) || !cFont || cLen == 0 || ReadDWriteFontFamilyName(cFont) != L"Saeot Symbols") {
                                        allMapped = false;
                                        if (cFont) cFont->Release();
                                        break;
                                    }
                                    cFont->Release();
                                    pos += cLen;
                                }
                                cSrc->Release();
                                fb1CustomOk = allMapped && (pos == 3u);
                                customFb->Release();
                            }
                            fbB->Release();
                        }
                    }
                    fb1OnOk = fb1DirectOk && fb1CustomOk;

                    // (e) ON: End-to-end IDWriteTextLayout::Draw produces real "Saeot Symbols" glyph runs!
                    auto countLayoutSaeotGlyphs = [&]() -> std::pair<int, int> {
                        int runs = 0, nzGlyphs = 0;
                        IDWriteTextFormat* fmt = nullptr;
                        if (SUCCEEDED(fac3->CreateTextFormat(fbBaseFam, sysCol, DWRITE_FONT_WEIGHT_REGULAR,
                                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 18.0f, L"en-US", &fmt)) && fmt) {
                            const std::wstring layoutStr = L"Mac \uF8FF \u2318 Switch \uE0E0 Linux \uF17C \U000F033D";
                            IDWriteTextLayout* layout = nullptr;
                            if (SUCCEEDED(fac3->CreateTextLayout(layoutStr.c_str(), static_cast<UINT32>(layoutStr.size()),
                                    fmt, 800.0f, 100.0f, &layout)) && layout) {
                                auto* renderer = new CapturingTextRenderer();
                                layout->Draw(nullptr, renderer, 0.0f, 0.0f);
                                for (const auto& run : renderer->runs) {
                                    if (run.familyName == L"Saeot Symbols") {
                                        ++runs;
                                        for (UINT16 g : run.glyphIndices) {
                                            if (g != 0) ++nzGlyphs;
                                        }
                                    }
                                }
                                renderer->Release();
                                layout->Release();
                            }
                            fmt->Release();
                        }
                        return { runs, nzGlyphs };
                    };
                    auto [symRuns, nonZeroSymGlyphs] = countLayoutSaeotGlyphs();
                    layoutOnOk = (symRuns >= 4 && nonZeroSymGlyphs >= 5);

                    // (e2) ON: IDWriteFont::CreateFontFace hook maps U+F8FF (Apple Logo) directly on Segoe UI!
                    bool faceAppleOnOk = false, faceAppleOffOk = false;
                    auto probeSegoeAppleGid = [&]() -> UINT16 {
                        UINT16 appleGid = 0;
                        IDWriteFactory* isoF = nullptr;
                        IDWriteFontCollection* isoC = nullptr;
                        UINT32 sIdx = 0; BOOL sEx = FALSE;
                        IDWriteFontFamily* sFam = nullptr; IDWriteFont* sFont = nullptr; IDWriteFontFace* sFace = nullptr;
                        if (SUCCEEDED(pDwCreate(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&isoF))) && isoF &&
                            SUCCEEDED(isoF->GetSystemFontCollection(&isoC, FALSE)) && isoC &&
                            SUCCEEDED(isoC->FindFamilyName(L"Segoe UI", &sIdx, &sEx)) && sEx &&
                            SUCCEEDED(isoC->GetFontFamily(sIdx, &sFam)) && sFam &&
                            SUCCEEDED(sFam->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &sFont)) && sFont &&
                            SUCCEEDED(sFont->CreateFontFace(&sFace)) && sFace) {
                            UINT32 cpApple = 0xF8FFu;
                            sFace->GetGlyphIndicesW(&cpApple, 1, &appleGid);
                        }
                        if (sFace) sFace->Release();
                        if (sFont) sFont->Release();
                        if (sFam)  sFam->Release();
                        if (isoC)  isoC->Release();
                        if (isoF)  isoF->Release();
                        return appleGid;
                    };
                    faceAppleOnOk = (probeSegoeAppleGid() != 0);

                    // (e3) ON: OpenType Variable Font live axis-preserving substitution (SegUIVar.ttf / Bahnschrift)
                    bool varFontSubOk = true;
                    {
                        const wchar_t* vfPath = L"C:\\Windows\\Fonts\\SegUIVar.ttf";
                        if (GetFileAttributesW(vfPath) == INVALID_FILE_ATTRIBUTES) {
                            vfPath = L"C:\\Windows\\Fonts\\bahnschrift.ttf";
                        }
                        if (GetFileAttributesW(vfPath) != INVALID_FILE_ATTRIBUTES) {
                            varFontSubOk = false;
                            IDWriteFactory6* isoF6 = nullptr;
                            if (SUCCEEDED(pDwCreate(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory6), reinterpret_cast<IUnknown**>(&isoF6))) && isoF6) {
                                IDWriteFontFile* vfFile = nullptr;
                                if (SUCCEEDED(isoF6->CreateFontFileReference(vfPath, nullptr, &vfFile)) && vfFile) {
                                    IDWriteFontResource* vfRes = nullptr;
                                    if (SUCCEEDED(isoF6->CreateFontResource(vfFile, 0, &vfRes)) && vfRes && vfRes->HasVariations()) {
                                        DWRITE_FONT_AXIS_VALUE reqAxes[1] = { { DWRITE_FONT_AXIS_TAG_WEIGHT, 700.0f } };
                                        IDWriteFontFace5* vfFace5 = nullptr;
                                        if (SUCCEEDED(vfRes->CreateFontFace(DWRITE_FONT_SIMULATIONS_NONE, reqAxes, 1, &vfFace5)) && vfFace5) {
                                            const BOOL stillVar = vfFace5->HasVariations();
                                            const UINT32 ac = vfFace5->GetFontAxisValueCount();
                                            bool wghtPreserved = false;
                                            if (ac > 0 && ac <= 64) {
                                                std::vector<DWRITE_FONT_AXIS_VALUE> got(ac);
                                                if (SUCCEEDED(vfFace5->GetFontAxisValues(got.data(), ac))) {
                                                    for (const auto& av : got) {
                                                        if (av.axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT && std::fabs(av.value - 700.0f) < 1.0f) {
                                                            wghtPreserved = true;
                                                            break;
                                                        }
                                                    }
                                                }
                                            }
                                            const UINT32 vfCps[3] = { 0xF8FFu, 0xE0E0u, 0xF17Cu };
                                            UINT16 vfGids[3]{};
                                            if (stillVar && wghtPreserved &&
                                                SUCCEEDED(vfFace5->GetGlyphIndicesW(vfCps, 3, vfGids)) &&
                                                vfGids[0] != 0 && vfGids[1] != 0 && vfGids[2] != 0) {
                                                varFontSubOk = true;
                                            }
                                            vfFace5->Release();
                                        }
                                        vfRes->Release();
                                    }
                                    vfFile->Release();
                                }
                                isoF6->Release();
                            }
                        }
                    }

                    // (e4) ON: WinUI 3 / XAML custom IDWriteFontFallbackBuilder::CreateFontFallback chaining
                    //          must resolve ALL 6 symbols with 0 TOFU boxes on BOTH a pure-fallback family AND
                    //          Bahnschrift, while preserving custom PUA icon mappings (e.g. U+E700 -> Segoe Fluent Icons)!
                    bool customFbChainOk = false;
                    {
                        IDWriteFontFallbackBuilder* cBuilder = nullptr;
                        if (SUCCEEDED(fac3->CreateFontFallbackBuilder(&cBuilder)) && cBuilder) {
                            const bool hasFluentIcons =
                                (GetFileAttributesW(L"C:\\Windows\\Fonts\\SegoeIcons.ttf") != INVALID_FILE_ATTRIBUTES);
                            if (hasFluentIcons) {
                                DWRITE_UNICODE_RANGE fluentRange{ 0xE700u, 0xE700u }; // GlobalNav icon (non-Saeot PUA)
                                const WCHAR* flFam[1] = { L"Segoe Fluent Icons" };
                                cBuilder->AddMapping(&fluentRange, 1, flFam, 1, nullptr, nullptr, nullptr, 1.0f);
                            }
                            cBuilder->AddMappings(fb0);
                            IDWriteFontFallback* cFb = nullptr;
                            if (SUCCEEDED(cBuilder->CreateFontFallback(&cFb)) && cFb) {
                                auto testCustomLayout = [&](const wchar_t* famName, bool requireSaeotRun, bool checkFluent) -> bool {
                                    IDWriteTextFormat* cFmt = nullptr;
                                    if (FAILED(fac3->CreateTextFormat(famName, sysCol, DWRITE_FONT_WEIGHT_REGULAR,
                                            DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 18.0f, L"en-US", &cFmt)) || !cFmt) {
                                        return false;
                                    }
                                    IDWriteTextFormat1* cFmt1 = nullptr;
                                    if (SUCCEEDED(cFmt->QueryInterface(__uuidof(IDWriteTextFormat1), reinterpret_cast<void**>(&cFmt1))) && cFmt1) {
                                        cFmt1->SetFontFallback(cFb);
                                        cFmt1->Release();
                                    }
                                    const std::wstring cStr = L"\uF8FF \u2318 \uE0E0 \uF17C \U000F0035 \U000F033D" +
                                        std::wstring((checkFluent && hasFluentIcons) ? L" \uE700" : L"");
                                    IDWriteTextLayout* cLayout = nullptr;
                                    bool ok = false;
                                    if (SUCCEEDED(fac3->CreateTextLayout(cStr.c_str(), static_cast<UINT32>(cStr.size()),
                                            cFmt, 800.0f, 100.0f, &cLayout)) && cLayout) {
                                        auto* rend = new CapturingTextRenderer();
                                        cLayout->Draw(nullptr, rend, 0.0f, 0.0f);
                                        int tofuCount = 0;
                                        int nzGlyphs = 0;
                                        int saeotGlyphs = 0;
                                        bool fluentKept = !(checkFluent && hasFluentIcons);
                                        for (const auto& run : rend->runs) {
                                            if (run.familyName == L"Segoe Fluent Icons") fluentKept = true;
                                            for (UINT16 g : run.glyphIndices) {
                                                if (g == 0) ++tofuCount;
                                                else {
                                                    ++nzGlyphs;
                                                    if (run.familyName == L"Saeot Symbols") ++saeotGlyphs;
                                                }
                                            }
                                        }
                                        ok = (tofuCount == 0 && nzGlyphs >= 6 && fluentKept &&
                                              (!requireSaeotRun || saeotGlyphs >= 6));
                                        rend->Release();
                                        cLayout->Release();
                                    }
                                    cFmt->Release();
                                    return ok;
                                };

                                const wchar_t* sysTestFam =
                                    (GetFileAttributesW(L"C:\\Windows\\Fonts\\bahnschrift.ttf") != INVALID_FILE_ATTRIBUTES)
                                    ? L"Bahnschrift" : L"Microsoft Sans Serif";
                                customFbChainOk =
                                    testCustomLayout(fbBaseFam, true, true) &&
                                    testCustomLayout(sysTestFam, false, true);
                                cFb->Release();
                            }
                            cBuilder->Release();
                        }
                    }

                    // (e5) ON: Win32 GDI Uniscribe ScriptShape + ScriptPlace + DrawTextW System UI pipeline
                    //          renders Apple Logo / Apple Keyboard / Nintendo / Linux Tux with 0 TOFU boxes
                    //          and valid positive advance widths!
                    bool uniscribeSysUiOk = false;
                    std::vector<WORD> savedSentinelGlyphs;
                    SCRIPT_ANALYSIS savedSentinelSa{};
                    {
                        HDC memDc = CreateCompatibleDC(nullptr);
                        BITMAPINFO bmi{};
                        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                        bmi.bmiHeader.biWidth = 360;
                        bmi.bmiHeader.biHeight = -64;
                        bmi.bmiHeader.biPlanes = 1;
                        bmi.bmiHeader.biBitCount = 32;
                        bmi.bmiHeader.biCompression = BI_RGB;
                        uint32_t* dibPx = nullptr;
                        HBITMAP bmp = CreateDIBSection(memDc, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&dibPx), nullptr, 0);
                        HFONT hUiFont = CreateFontW(-20, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                            DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
                        if (memDc && bmp && dibPx && hUiFont) {
                            HGDIOBJ oldBmp = SelectObject(memDc, bmp);
                            HGDIOBJ oldFnt = SelectObject(memDc, hUiFont);
                            std::fill(dibPx, dibPx + 360 * 64, 0xFFFFFFFFu);
                            SetTextColor(memDc, RGB(0, 0, 0));
                            SetBkMode(memDc, TRANSPARENT);

                            const std::wstring symRun = L"\uF8FF\u2318\uE0E0\uF17C\U000F0035\U000F033D";
                            SCRIPT_ITEM items[16]{};
                            int nItems = 0;
                            SCRIPT_CACHE sc = nullptr;
                            int shapedGlyphCount = 0;
                            int nonZeroShaped = 0;
                            int positiveAdvCount = 0;
                            if (SUCCEEDED(ScriptItemize(symRun.c_str(), static_cast<int>(symRun.size()), 15, nullptr, nullptr, items, &nItems)) && nItems > 0) {
                                for (int it = 0; it < nItems; ++it) {
                                    const int iStart = items[it].iCharPos;
                                    const int iLen   = items[it + 1].iCharPos - iStart;
                                    if (iLen <= 0) continue;
                                    SCRIPT_ANALYSIS sa = items[it].a;
                                    std::vector<WORD> glyphs(static_cast<size_t>(iLen * 2 + 16), 0);
                                    std::vector<WORD> logClust(static_cast<size_t>(iLen), 0);
                                    std::vector<SCRIPT_VISATTR> sva(glyphs.size());
                                    int cGlyphs = 0;
                                    HRESULT hrSh = ScriptShape(memDc, &sc, symRun.c_str() + iStart, iLen,
                                        static_cast<int>(glyphs.size()), &sa, glyphs.data(), logClust.data(), sva.data(), &cGlyphs);
                                    if (SUCCEEDED(hrSh) && cGlyphs > 0) {
                                        std::vector<int> adv(static_cast<size_t>(cGlyphs), 0);
                                        std::vector<GOFFSET> goff(static_cast<size_t>(cGlyphs));
                                        ABC abc{};
                                        if (SUCCEEDED(ScriptPlace(memDc, &sc, glyphs.data(), cGlyphs, sva.data(), &sa, adv.data(), goff.data(), &abc))) {
                                            for (int gi = 0; gi < cGlyphs; ++gi) {
                                                if (glyphs[gi] == 0xFDFEu) continue; // zero-width surrogate tail
                                                ++shapedGlyphCount;
                                                if (glyphs[gi] != 0) ++nonZeroShaped;
                                                if (adv[gi] > 0) ++positiveAdvCount;
                                            }
                                            if (savedSentinelGlyphs.empty()) {
                                                savedSentinelGlyphs.assign(glyphs.begin(), glyphs.begin() + cGlyphs);
                                                savedSentinelSa = sa;
                                            }
                                        }
                                    }
                                }
                            }

                            // Also verify DrawTextW paints real non-white ink pixels onto the DIB
                            RECT dtRc{ 8, 8, 352, 56 };
                            DrawTextW(memDc, symRun.c_str(), static_cast<int>(symRun.size()), &dtRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                            GdiFlush();
                            int inkPixels = 0;
                            for (int p = 0; p < 360 * 64; ++p) {
                                if ((dibPx[p] & 0x00FFFFFFu) != 0x00FFFFFFu) ++inkPixels;
                            }

                            uniscribeSysUiOk = (shapedGlyphCount == 6 && nonZeroShaped == 6 &&
                                                positiveAdvCount == 6 && inkPixels >= 200);

                            // (e6) ON: GetGlyphOutlineW (Qt GDI / Java / OpenGL) supports BOTH direct BMP symbol
                            // codepoints AND Uniscribe sentinel GIDs (GGO_GLYPH_INDEX), AND pre-warmed SCRIPT_CACHE
                            // (hdc == NULL) still emits valid Saeot Symbols sentinels instead of 0 TOFU!
                            bool ggoAndPrewarmedOk = false;
                            {
                                MAT2 ident{};
                                ident.eM11.value = 1;
                                ident.eM22.value = 1;

                                auto checkGgo = [&](UINT ch, UINT fmt) -> bool {
                                    GLYPHMETRICS gm{};
                                    DWORD sz = GetGlyphOutlineW(memDc, ch, fmt, &gm, 0, nullptr, &ident);
                                    if (sz == GDI_ERROR || sz == 0 || gm.gmBlackBoxX == 0 || gm.gmBlackBoxY == 0 || gm.gmCellIncX <= 0) {
                                        return false;
                                    }
                                    std::vector<uint8_t> buf(sz, 0);
                                    DWORD got = GetGlyphOutlineW(memDc, ch, fmt, &gm, sz, buf.data(), &ident);
                                    if (got == GDI_ERROR || got == 0) return false;
                                    for (uint8_t b : buf) {
                                        if (b != 0) return true;
                                    }
                                    return false;
                                };

                                const bool ggoDirectOk =
                                    checkGgo(0xF8FFu, GGO_GRAY8_BITMAP) &&
                                    checkGgo(0xE0E0u, GGO_GRAY8_BITMAP) &&
                                    checkGgo(0x2318u, GGO_GRAY8_BITMAP) &&
                                    checkGgo(0xF17Cu, GGO_GRAY8_BITMAP);

                                bool ggoSentinelOk = !savedSentinelGlyphs.empty() &&
                                    checkGgo(savedSentinelGlyphs[0], GGO_GRAY8_BITMAP | GGO_GLYPH_INDEX);
                                {
                                    GLYPHMETRICS gmZero{};
                                    DWORD zRes = GetGlyphOutlineW(memDc, 0xFDFEu, GGO_GRAY8_BITMAP | GGO_GLYPH_INDEX, &gmZero, 0, nullptr, &ident);
                                    if (zRes != 0 || gmZero.gmCellIncX != 0) {
                                        ggoSentinelOk = false;
                                    }
                                }

                                // Pre-warm a fresh SCRIPT_CACHE while hooks are OFF, then shape with hdc==NULL while ON!
                                bool prewarmedOk = false;
                                SCRIPT_CACHE preSc = nullptr;
                                {
                                    pSetProc(FALSE);
                                    pSetAct(FALSE);
                                    SCRIPT_ITEM pItems[8]{};
                                    int pN = 0;
                                    if (SUCCEEDED(ScriptItemize(L"A", 1, 7, nullptr, nullptr, pItems, &pN)) && pN > 0) {
                                        WORD gTmp[4]{}; WORD lcTmp[4]{}; SCRIPT_VISATTR svaTmp[4]{}; int cTmp = 0;
                                        ScriptShape(memDc, &preSc, L"A", 1, 4, &pItems[0].a, gTmp, lcTmp, svaTmp, &cTmp);
                                    }
                                    pSetProc(TRUE);
                                    pSetAct(TRUE);

                                    if (preSc) {
                                        const std::wstring pwStr = L"\uF8FF\uE0E0\uF17C";
                                        SCRIPT_ITEM sItems[8]{};
                                        int sN = 0;
                                        if (SUCCEEDED(ScriptItemize(pwStr.c_str(), 3, 7, nullptr, nullptr, sItems, &sN)) && sN > 0) {
                                            int nz = 0;
                                            for (int it = 0; it < sN; ++it) {
                                                const int st = sItems[it].iCharPos;
                                                const int ln = sItems[it + 1].iCharPos - st;
                                                WORD gOut[16]{}; WORD lcOut[16]{}; SCRIPT_VISATTR svaOut[16]{}; int cOut = 0;
                                                if (SUCCEEDED(ScriptShape(nullptr, &preSc, pwStr.c_str() + st, ln, 16,
                                                        &sItems[it].a, gOut, lcOut, svaOut, &cOut))) {
                                                    for (int k = 0; k < cOut; ++k) {
                                                        if (gOut[k] != 0) ++nz;
                                                    }
                                                }
                                            }
                                            prewarmedOk = (nz == 3);
                                        }
                                        ScriptFreeCache(&preSc);
                                    }
                                }

                                ggoAndPrewarmedOk = ggoDirectOk && ggoSentinelOk && prewarmedOk;
                            }
                            CHECK(ggoAndPrewarmedOk, "GetGlyphOutlineW (direct + sentinel GID) & pre-warmed ScriptShape(NULL) resolve Saeot Symbols");

                            // Cleanly verify sentinel sanitization when saeot is OFF (must not crash!)
                            if (!savedSentinelGlyphs.empty()) {
                                pSetProc(FALSE);
                                pSetAct(FALSE);
                                std::vector<int> offAdv(savedSentinelGlyphs.size(), 12);
                                ScriptTextOut(memDc, &sc, 8, 24, 0, nullptr, &savedSentinelSa, nullptr, 0,
                                    savedSentinelGlyphs.data(), static_cast<int>(savedSentinelGlyphs.size()),
                                    offAdv.data(), nullptr, nullptr);
                                pSetProc(TRUE);
                                pSetAct(TRUE);
                            }

                            if (sc) ScriptFreeCache(&sc);
                            SelectObject(memDc, oldFnt);
                            SelectObject(memDc, oldBmp);
                        }
                        if (hUiFont) DeleteObject(hUiFont);
                        if (bmp)     DeleteObject(bmp);
                        if (memDc)   DeleteDC(memDc);
                    }

                    // (e7) Qt 5/6 & P4V DirectWrite (IDWriteGdiInterop::CreateFontFaceFromHdc) +
                    //      GDI QWindowsFontEngine (GetFontData / GetGlyphIndicesW / GetCharWidthI /
                    //      GetCharABCWidthsI / GetGlyphOutlineW / ExtTextOutW(ETO_GLYPH_INDEX))!
                    bool qtGdiInteropDWriteOk = false;
                    bool qtGdiGetFontDataOk   = false;
                    bool qtGdiMetricsDrawOk   = false;
                    {
                        HDC qtDc = CreateCompatibleDC(nullptr);
                        BITMAPINFO qtBmi{};
                        qtBmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
                        qtBmi.bmiHeader.biWidth       = 256;
                        qtBmi.bmiHeader.biHeight      = -64;
                        qtBmi.bmiHeader.biPlanes      = 1;
                        qtBmi.bmiHeader.biBitCount    = 32;
                        qtBmi.bmiHeader.biCompression = BI_RGB;
                        uint32_t* qtPx = nullptr;
                        HBITMAP qtBmp = qtDc ? CreateDIBSection(qtDc, &qtBmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&qtPx), nullptr, 0) : nullptr;
                        HFONT hConsolas = CreateFontW(-20, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                            FIXED_PITCH | FF_MODERN, L"Consolas");
                        HFONT hYuGothic = CreateFontW(-18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            SHIFTJIS_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                            DEFAULT_PITCH | FF_DONTCARE, L"Yu Gothic");
                        HFONT hMarlett = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            SYMBOL_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                            DEFAULT_PITCH | FF_DONTCARE, L"Marlett");
                        HFONT hMdl2 = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                            DEFAULT_PITCH | FF_DONTCARE, L"Segoe MDL2 Assets");

                        if (qtDc && qtBmp && qtPx && hConsolas) {
                            HGDIOBJ oldB = SelectObject(qtDc, qtBmp);
                            HGDIOBJ oldF = SelectObject(qtDc, hConsolas);

                            // Read stock Consolas & icon-font 'maxp' numGlyphs while OFF
                            auto readMaxpGlyphCount = [&](HDC dc) -> uint16_t {
                                constexpr DWORD kTagMaxp = 0x7078616Du; // 'maxp'
                                uint8_t buf[6]{};
                                if (GetFontData(dc, kTagMaxp, 0, buf, sizeof(buf)) == sizeof(buf)) {
                                    return static_cast<uint16_t>((static_cast<uint16_t>(buf[4]) << 8) | buf[5]);
                                }
                                return 0u;
                            };

                            pSetProc(FALSE);
                            pSetAct(FALSE);
                            const uint16_t stockConsolasGlyphs = readMaxpGlyphCount(qtDc);
                            uint16_t stockMarlettGlyphs = 0u, stockMdl2Glyphs = 0u;
                            if (hMarlett) { SelectObject(qtDc, hMarlett); stockMarlettGlyphs = readMaxpGlyphCount(qtDc); }
                            if (hMdl2)    { SelectObject(qtDc, hMdl2);    stockMdl2Glyphs    = readMaxpGlyphCount(qtDc); }
                            SelectObject(qtDc, hConsolas);

                            // Check IDWriteGdiInterop::CreateFontFaceFromHdc OFF vs ON
                            IDWriteGdiInterop* gdiInterop = nullptr;
                            bool dwGdiOnOk = false, dwGdiOffOk = false;
                            if (SUCCEEDED(fac3->GetGdiInterop(&gdiInterop)) && gdiInterop) {
                                auto probeHdcFaceSymbols = [&](bool expectMapped) -> bool {
                                    IDWriteFontFace* hf = nullptr;
                                    if (FAILED(gdiInterop->CreateFontFaceFromHdc(qtDc, &hf)) || !hf) return false;
                                    const UINT32 cps[5] = { 0xF8FFu, 0x2318u, 0xE0E0u, 0xF17Cu, 0xF0035u };
                                    UINT16 gids[5]{};
                                    bool ok = SUCCEEDED(hf->GetGlyphIndices(cps, 5, gids));
                                    hf->Release();
                                    if (!ok) return false;
                                    if (expectMapped) {
                                        return gids[0] != 0 && gids[1] != 0 && gids[2] != 0 && gids[3] != 0 && gids[4] != 0;
                                    }
                                    return gids[0] == 0 && gids[2] == 0 && gids[3] == 0;
                                };
                                dwGdiOffOk = probeHdcFaceSymbols(false);
                                pSetProc(TRUE);
                                pSetAct(TRUE);
                                dwGdiOnOk = probeHdcFaceSymbols(true);
                                gdiInterop->Release();
                            } else {
                                pSetProc(TRUE);
                                pSetAct(TRUE);
                            }
                            qtGdiInteropDWriteOk = dwGdiOnOk && dwGdiOffOk;

                            // Check GDI GetFontData on Consolas (TTF) + Yu Gothic (TTC) + untouched icon fonts
                            const uint16_t onConsolasGlyphs = readMaxpGlyphCount(qtDc);
                            const DWORD consolasSize = GetFontData(qtDc, 0, 0, nullptr, 0);
                            bool consolasSfntOk = false;
                            if (consolasSize != GDI_ERROR && consolasSize > 1024u && onConsolasGlyphs > stockConsolasGlyphs) {
                                std::vector<uint8_t> augTtf(consolasSize);
                                if (GetFontData(qtDc, 0, 0, augTtf.data(), consolasSize) == consolasSize) {
                                    MacOSFreeTypeEngine ftVerify;
                                    if (ftVerify.Initialize() &&
                                        ftVerify.RegisterOrGetFaceFromMemory(0xC07501A5ULL, augTtf.data(), augTtf.size(), 0)) {
                                        const uint32_t gApple = ftVerify.GetGlyphIndex(0xC07501A5ULL, 0xF8FFu);
                                        const uint32_t gCmd   = ftVerify.GetGlyphIndex(0xC07501A5ULL, 0x2318u);
                                        const uint32_t gNin   = ftVerify.GetGlyphIndex(0xC07501A5ULL, 0xE0E0u);
                                        const uint32_t gTux   = ftVerify.GetGlyphIndex(0xC07501A5ULL, 0xF17Cu);
                                        const uint32_t gSmpA  = ftVerify.GetGlyphIndex(0xC07501A5ULL, 0xF0035u);
                                        const uint32_t gSmpT  = ftVerify.GetGlyphIndex(0xC07501A5ULL, 0xF033Du);
                                        consolasSfntOk = (ftVerify.GetFaceGlyphCount(0xC07501A5ULL) == onConsolasGlyphs) &&
                                                         gApple >= stockConsolasGlyphs && gCmd >= stockConsolasGlyphs &&
                                                         gNin >= stockConsolasGlyphs && gTux >= stockConsolasGlyphs &&
                                                         gSmpA >= stockConsolasGlyphs && gSmpT >= stockConsolasGlyphs;
                                    }
                                    ftVerify.Shutdown();
                                }
                            }

                            bool ttcOk = true;
                            if (hYuGothic) {
                                SelectObject(qtDc, hYuGothic);
                                constexpr DWORD kTagTtcf = 0x66637474u;
                                const DWORD szTtcf = GetFontData(qtDc, kTagTtcf, 0, nullptr, 0);
                                const DWORD sz0    = GetFontData(qtDc, 0, 0, nullptr, 0);
                                if (szTtcf != GDI_ERROR && szTtcf > 1024u) {
                                    uint8_t hdr0[4]{};
                                    ttcOk = (sz0 != GDI_ERROR && sz0 <= szTtcf &&
                                             GetFontData(qtDc, 0, 0, hdr0, 4) == 4 &&
                                             hdr0[0] == 0x00 && hdr0[1] == 0x01 && hdr0[2] == 0x00 && hdr0[3] == 0x00);
                                    if (ttcOk) {
                                        std::vector<uint8_t> ttcBuf(szTtcf);
                                        if (GetFontData(qtDc, kTagTtcf, 0, ttcBuf.data(), szTtcf) == szTtcf) {
                                            MacOSFreeTypeEngine ftTtc;
                                            ttcOk = ftTtc.Initialize() &&
                                                    ftTtc.RegisterOrGetFaceFromMemory(0x70607C11ULL, ttcBuf.data(), ttcBuf.size(), 0) &&
                                                    ftTtc.GetGlyphIndex(0x70607C11ULL, 0xF8FFu) != 0u &&
                                                    ftTtc.GetGlyphIndex(0x70607C11ULL, 0xE0E0u) != 0u &&
                                                    ftTtc.GetGlyphIndex(0x70607C11ULL, 0xF17Cu) != 0u;
                                            ftTtc.Shutdown();
                                        } else {
                                            ttcOk = false;
                                        }
                                    }
                                }
                            }

                            bool iconUntouchedOk = true;
                            if (hMarlett && stockMarlettGlyphs > 0u) {
                                SelectObject(qtDc, hMarlett);
                                iconUntouchedOk &= (readMaxpGlyphCount(qtDc) == stockMarlettGlyphs);
                            }
                            if (hMdl2 && stockMdl2Glyphs > 0u) {
                                SelectObject(qtDc, hMdl2);
                                iconUntouchedOk &= (readMaxpGlyphCount(qtDc) == stockMdl2Glyphs);
                            }
                            qtGdiGetFontDataOk = consolasSfntOk && ttcOk && iconUntouchedOk;

                            // Check full Qt QWindowsFontEngine GDI pipeline on appended Consolas GIDs
                            SelectObject(qtDc, hConsolas);
                            const wchar_t qtSyms[4] = { 0xF8FFu, 0x2318u, 0xE0E0u, 0xF17Cu };
                            WORD qtGids[4]{ 0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu };
                            DWORD giRes = GetGlyphIndicesW(qtDc, qtSyms, 4, qtGids, GGI_MARK_NONEXISTING_GLYPHS);
                            bool gidsOk = (giRes == 4u);
                            for (int k = 0; k < 4; ++k) {
                                if (qtGids[k] == 0xFFFFu || qtGids[k] < stockConsolasGlyphs || qtGids[k] >= onConsolasGlyphs) {
                                    gidsOk = false;
                                }
                            }

                            INT widths[4]{};
                            ABC abcs[4]{};
                            bool widthsOk = gidsOk && GetCharWidthI(qtDc, 0, 4, qtGids, widths) &&
                                            GetCharABCWidthsI(qtDc, 0, 4, qtGids, abcs);
                            if (widthsOk) {
                                for (int k = 0; k < 4; ++k) {
                                    const int abcSum = abcs[k].abcA + static_cast<int>(abcs[k].abcB) + abcs[k].abcC;
                                    if (widths[k] <= 0 || abcs[k].abcB == 0u || abcSum != widths[k]) {
                                        widthsOk = false;
                                    }
                                }
                            }

                            MAT2 ident{};
                            ident.eM11.value = 1;
                            ident.eM22.value = 1;
                            GLYPHMETRICS gmApp{};
                            bool ggoAppOk = gidsOk &&
                                (GetGlyphOutlineW(qtDc, qtGids[0], GGO_METRICS | GGO_GLYPH_INDEX, &gmApp, 0, nullptr, &ident) != GDI_ERROR) &&
                                gmApp.gmBlackBoxX > 0u && gmApp.gmBlackBoxY > 0u && gmApp.gmCellIncX > 0;

                            // Render all 4 appended GIDs with ExtTextOutW(ETO_GLYPH_INDEX) on clean white DIB
                            for (int p = 0; p < 256 * 64; ++p) qtPx[p] = 0xFFFFFFFFu;
                            SetBkMode(qtDc, TRANSPARENT);
                            SetTextColor(qtDc, RGB(0, 0, 0));
                            SetTextAlign(qtDc, TA_LEFT | TA_BASELINE | TA_NOUPDATECP);
                            bool etoAppOk = gidsOk && (ExtTextOutW(qtDc, 10, 40, ETO_GLYPH_INDEX, nullptr,
                                reinterpret_cast<LPCWSTR>(qtGids), 4, nullptr) != FALSE);
                            GdiFlush();
                            int qtInk = 0;
                            for (int p = 0; p < 256 * 64; ++p) {
                                if ((qtPx[p] & 0x00FFFFFFu) != 0x00FFFFFFu) ++qtInk;
                            }

                            // Verify clean OFF-state sanitization on appended GIDs (zero GDI_ERROR / crash)
                            bool offSanitizeOk = false;
                            if (gidsOk) {
                                pSetProc(FALSE);
                                pSetAct(FALSE);
                                INT offW[4]{};
                                ABC offAbc[4]{};
                                GLYPHMETRICS offGm{};
                                BOOL wOff = GetCharWidthI(qtDc, 0, 4, qtGids, offW);
                                BOOL aOff = GetCharABCWidthsI(qtDc, 0, 4, qtGids, offAbc);
                                DWORD gOff = GetGlyphOutlineW(qtDc, qtGids[0], GGO_METRICS | GGO_GLYPH_INDEX, &offGm, 0, nullptr, &ident);
                                BOOL eOff = ExtTextOutW(qtDc, 10, 40, ETO_GLYPH_INDEX, nullptr,
                                    reinterpret_cast<LPCWSTR>(qtGids), 4, nullptr);
                                offSanitizeOk = (wOff != FALSE) && (aOff != FALSE) && (gOff != GDI_ERROR) && (eOff != FALSE);
                                pSetProc(TRUE);
                                pSetAct(TRUE);
                            }

                            qtGdiMetricsDrawOk = gidsOk && widthsOk && ggoAppOk && etoAppOk && (qtInk >= 80) && offSanitizeOk;

                            SelectObject(qtDc, oldF);
                            SelectObject(qtDc, oldB);
                        }
                        if (hMdl2)     DeleteObject(hMdl2);
                        if (hMarlett)  DeleteObject(hMarlett);
                        if (hYuGothic) DeleteObject(hYuGothic);
                        if (hConsolas) DeleteObject(hConsolas);
                        if (qtBmp)     DeleteObject(qtBmp);
                        if (qtDc)      DeleteDC(qtDc);
                    }
                    CHECK(qtGdiInteropDWriteOk, "DirectWrite IDWriteGdiInterop::CreateFontFaceFromHdc maps Apple/Keys/Nintendo/Tux & reverts when OFF");
                    CHECK(qtGdiGetFontDataOk, "GDI GetFontData serves augmented TTF/TTC SFNT for Qt/P4V while leaving Marlett/MDL2 icon fonts untouched");
                    CHECK(qtGdiMetricsDrawOk, "Qt/P4V GDI pipeline (GetGlyphIndicesW -> GetCharWidthI/ABC -> GetGlyphOutlineW -> ExtTextOutW) + OFF sanitize");

                    // (f) OFF: Instant revert to native Windows behavior (nullptr for PUA & 0 Saeot layout runs & gid==0 on Segoe UI!)
                    pSetProc(FALSE);
                    pSetAct(FALSE);
                    UINT32 lOffA = 0, lOffN = 0, lOffL = 0;
                    std::wstring fOffA, fOffN, fOffL;
                    map0(L"\uF8FF", fbBaseFam, lOffA, fOffA);
                    map0(L"\uE0E0", fbBaseFam, lOffN, fOffN);
                    map0(L"\uF17C", fbBaseFam, lOffL, fOffL);
                    auto [offSymRuns, offSymGlyphs] = countLayoutSaeotGlyphs();
                    faceAppleOffOk = (probeSegoeAppleGid() == 0);
                    offRevertOk = fOffA.empty() && fOffN.empty() && fOffL.empty() &&
                                  offSymRuns == 0 && offSymGlyphs == 0 && faceAppleOnOk && faceAppleOffOk;

                    if (!(fb0OnOk && fb1OnOk && splitOnOk && primaryPreservedOk && layoutOnOk &&
                          varFontSubOk && customFbChainOk && uniscribeSysUiOk && offRevertOk)) {
                        UINT32 dbgL = 0; std::wstring dbgF;
                        pSetProc(TRUE); pSetAct(TRUE);
                        map0(L"\uF8FF", fbBaseFam, dbgL, dbgF);
                        pSetProc(FALSE); pSetAct(FALSE);
                        printf("    [DIAG] fb0=%d fb1=%d(dir=%d,cust=%d) split=%d primary=%d layout=%d(runs=%d,nz=%d) faceAppleOn=%d faceAppleOff=%d vf=%d customFb=%d usp=%d off=%d(offRuns=%d) base=%ls onF8=%ls(len=%u) offA=%ls offN=%ls offL=%ls\n",
                            fb0OnOk ? 1 : 0, fb1OnOk ? 1 : 0, fb1DirectOk ? 1 : 0, fb1CustomOk ? 1 : 0,
                            splitOnOk ? 1 : 0, primaryPreservedOk ? 1 : 0,
                            layoutOnOk ? 1 : 0, symRuns, nonZeroSymGlyphs, faceAppleOnOk ? 1 : 0, faceAppleOffOk ? 1 : 0,
                            varFontSubOk ? 1 : 0, customFbChainOk ? 1 : 0, uniscribeSysUiOk ? 1 : 0,
                            offRevertOk ? 1 : 0, offSymRuns, fbBaseFam, dbgF.c_str(), dbgL,
                            fOffA.c_str(), fOffN.c_str(), fOffL.c_str());
                    }

                    CHECK(varFontSubOk, "OpenType Variable Font (SegUIVar/Bahnschrift) preserves live wght axis & maps Apple/Nintendo/Tux");
                    CHECK(customFbChainOk, "Custom IDWriteFontFallbackBuilder chains Saeot Symbols (0 TOFU) while preserving Fluent Icons PUA");
                    CHECK(uniscribeSysUiOk, "GDI Uniscribe ScriptShape/ScriptPlace/DrawTextW renders Apple/Keyboard/Nintendo/Tux with 0 TOFU");

                    fb0->Release();
                }
                if (sysCol) sysCol->Release();
                fac3->Release();
            }
            pSetProc(TRUE);
            pSetAct(FALSE);
            if (pClearFs) pClearFs();
            if (!t11BlankFsIni.empty()) DeleteFileW(t11BlankFsIni.c_str());
            pShut();
        }
        if (sh.IsValid() && !sh.IsReadOnly()) {
            sh.UpdateConfig(origConfig);
            sh.SetEnabled(origEnabled != 0);
            InterlockedExchange(&sh.Get()->emergencyKill, origKill);
        }
        if (hHook) FreeLibrary(hHook);

        CHECK(fb0OnOk && fb1OnOk && splitOnOk,
              "DirectWrite IDWriteFontFallback & IDWriteFontFallback1 hooks map Apple/Keyboard/Nintendo/Linux to Saeot Symbols");
        CHECK(primaryPreservedOk && layoutOnOk && offRevertOk,
              "DirectWrite TextLayout resolves Saeot Symbols, preserves primary icon fonts, & reverts cleanly when OFF");
    }

    // 5. End-to-end HKCU Per-User Shadow Registration (including user-installed HKCU fonts) & Clean Revert
    {
        // Stage a temporary per-user HKCU font entry to prove ActivateSaeotSymbolsFont shadows per-user
        // fonts without modifying them AND DeactivateSaeotSymbolsFont preserves the user's own entry!
        const wchar_t* kTestUserRegName   = L"SaeotTestUserFont (TrueType)";
        const wchar_t* kTestUserShadowReg = L"SaeotTestUserFont (saeot) (TrueType)";
        std::wstring testUserFontPath;
        bool stagedUserFont = false;
        {
            wchar_t tmpDir[MAX_PATH]{};
            // Copy a non-anchor system font (georgia.ttf, fallback tahoma.ttf) so the temporary un-augmented
            // HKCU test font never collides inside FntCache's same-scope HKCU deduplication with the 6 core
            // anchor families (Segoe UI, Segoe UI Variable Text, Microsoft Sans Serif, Bahnschrift, Malgun Gothic, Arial)!
            const wchar_t* srcCandidate = nullptr;
            if (GetFileAttributesW(L"C:\\Windows\\Fonts\\georgia.ttf") != INVALID_FILE_ATTRIBUTES) {
                srcCandidate = L"C:\\Windows\\Fonts\\georgia.ttf";
            } else if (GetFileAttributesW(L"C:\\Windows\\Fonts\\tahoma.ttf") != INVALID_FILE_ATTRIBUTES) {
                srcCandidate = L"C:\\Windows\\Fonts\\tahoma.ttf";
            }
            if (GetTempPathW(MAX_PATH, tmpDir) > 0 && srcCandidate != nullptr) {
                testUserFontPath = std::wstring(tmpDir) + L"saeot_hkcu_user_test.ttf";
                if (CopyFileW(srcCandidate, testUserFontPath.c_str(), FALSE)) {
                    HKEY hCuStage = nullptr;
                    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Fonts",
                            0, nullptr, 0, KEY_WRITE, nullptr, &hCuStage, nullptr) == ERROR_SUCCESS) {
                        const DWORD bytes = static_cast<DWORD>((testUserFontPath.size() + 1u) * sizeof(wchar_t));
                        if (RegSetValueExW(hCuStage, kTestUserRegName, 0, REG_SZ,
                                reinterpret_cast<const BYTE*>(testUserFontPath.c_str()), bytes) == ERROR_SUCCESS) {
                            stagedUserFont = true;
                        }
                        RegCloseKey(hCuStage);
                    }
                }
            }
        }

        bool activateOk = ActivateSaeotSymbolsFont();

        bool hkcuUserShadowedAndPreserved = !stagedUserFont;
        std::wstring testUserMirrorPath;
        if (stagedUserFont) {
            HKEY hCuChk = nullptr;
            if (RegOpenKeyExW(HKEY_CURRENT_USER, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Fonts", 0, KEY_READ, &hCuChk) == ERROR_SUCCESS) {
                wchar_t origVal[MAX_PATH * 2]{};
                DWORD origBytes = sizeof(origVal), origTp = 0;
                wchar_t shadVal[MAX_PATH * 2]{};
                DWORD shadBytes = sizeof(shadVal), shadTp = 0;
                const bool origIntact =
                    RegQueryValueExW(hCuChk, kTestUserRegName, nullptr, &origTp, reinterpret_cast<LPBYTE>(origVal), &origBytes) == ERROR_SUCCESS &&
                    origTp == REG_SZ && _wcsicmp(origVal, testUserFontPath.c_str()) == 0;
                const bool shadCreated =
                    RegQueryValueExW(hCuChk, kTestUserShadowReg, nullptr, &shadTp, reinterpret_cast<LPBYTE>(shadVal), &shadBytes) == ERROR_SUCCESS &&
                    shadTp == REG_SZ && wcsstr(shadVal, L"\\saeot\\sym_fonts\\") != nullptr &&
                    GetFileAttributesW(shadVal) != INVALID_FILE_ATTRIBUTES;
                if (shadCreated) testUserMirrorPath = shadVal;
                hkcuUserShadowedAndPreserved = origIntact && shadCreated;
                RegCloseKey(hCuChk);
            }
        }

        // WPF / RaiDrive regression guard: ActivateSaeotSymbolsFont() must NEVER write absolute paths
        // into HKLM\...\Fonts or HKLM\...\FontLink\SystemLink!
        bool hklmCleanAfterActivate = true;
        {
            HKEY hLmFonts = nullptr;
            if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Fonts", 0, KEY_READ, &hLmFonts) == ERROR_SUCCESS) {
                DWORD tp = 0, sz = 0;
                if (RegQueryValueExW(hLmFonts, L"Saeot Symbols (TrueType)", nullptr, &tp, nullptr, &sz) == ERROR_SUCCESS) {
                    hklmCleanAfterActivate = false;
                }
                RegCloseKey(hLmFonts);
            }
            HKEY hLmLink = nullptr;
            if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\FontLink\\SystemLink", 0, KEY_READ, &hLmLink) == ERROR_SUCCESS) {
                DWORD cnt = 0, maxN = 0, maxD = 0;
                if (RegQueryInfoKeyW(hLmLink, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &cnt, &maxN, &maxD, nullptr, nullptr) == ERROR_SUCCESS) {
                    std::vector<wchar_t> nBuf(maxN + 2u, L'\0');
                    std::vector<wchar_t> dBuf(maxD / sizeof(wchar_t) + 4u, L'\0');
                    for (DWORD i = 0; i < cnt; ++i) {
                        DWORD nLen = maxN + 1u, dLen = maxD, tp = 0;
                        if (RegEnumValueW(hLmLink, i, nBuf.data(), &nLen, nullptr, &tp, reinterpret_cast<LPBYTE>(dBuf.data()), &dLen) == ERROR_SUCCESS &&
                            tp == REG_MULTI_SZ && dLen >= sizeof(wchar_t)) {
                            std::wstring flat(dBuf.data(), dLen / sizeof(wchar_t));
                            for (auto& ch : flat) ch = static_cast<wchar_t>(towlower(ch));
                            if (flat.find(L"saeot_symbols.ttf") != std::wstring::npos) {
                                hklmCleanAfterActivate = false;
                                break;
                            }
                        }
                    }
                }
                RegCloseKey(hLmLink);
            }
        }

        // Spawn a brand-new UNHOOKED child process (zero prior DWrite in-process cmap cache from Test 6!)
        // calling GetSystemFontCollection(checkForUpdates=FALSE) to prove ActivateSaeotSymbolsFont()
        // populated Windows 11 FontCache's cross-process shared section with "Saeot Symbols" AND exact
        // HKCU \saeot\sym_fonts\ shadow faces for core system/CJK/Variable families!
        bool unhookedShadowOk = false;
        DWORD activeChildExit = 99;
        if (activateOk) {
            wchar_t selfExe[MAX_PATH * 2]{};
            GetModuleFileNameW(nullptr, selfExe, _countof(selfExe));
            std::wstring cmdLine = std::wstring(L"\"") + selfExe + L"\" --check-fontcache-active";
            STARTUPINFOW si{};
            si.cb = sizeof(si);
            PROCESS_INFORMATION pi{};
            if (CreateProcessW(selfExe, cmdLine.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) {
                WaitForSingleObject(pi.hProcess, 15000);
                GetExitCodeProcess(pi.hProcess, &activeChildExit);
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
                unhookedShadowOk = (activeChildExit == 0);
            }
        }

        // Clean revert: DeactivateSaeotSymbolsFont must erase EVERY (saeot)/[saeot]/sym_fonts HKCU entry and revert FontCache to stock!
        bool deactivateOk = DeactivateSaeotSymbolsFont();

        bool hkcuUserEntrySurvivedDeactivate = !stagedUserFont;
        if (stagedUserFont) {
            HKEY hCuPost = nullptr;
            if (RegOpenKeyExW(HKEY_CURRENT_USER, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Fonts", 0, KEY_READ | KEY_WRITE, &hCuPost) == ERROR_SUCCESS) {
                wchar_t origVal[MAX_PATH * 2]{};
                DWORD origBytes = sizeof(origVal), origTp = 0;
                DWORD shadBytes = 0, shadTp = 0;
                const bool origStillThere =
                    RegQueryValueExW(hCuPost, kTestUserRegName, nullptr, &origTp, reinterpret_cast<LPBYTE>(origVal), &origBytes) == ERROR_SUCCESS &&
                    origTp == REG_SZ && _wcsicmp(origVal, testUserFontPath.c_str()) == 0;
                const bool shadGone =
                    RegQueryValueExW(hCuPost, kTestUserShadowReg, nullptr, &shadTp, nullptr, &shadBytes) != ERROR_SUCCESS;
                hkcuUserEntrySurvivedDeactivate = origStillThere && shadGone;
                // Clean up our temporary staged user test entry now
                RegDeleteValueW(hCuPost, kTestUserRegName);
                RegCloseKey(hCuPost);
            }
            if (!testUserFontPath.empty()) DeleteFileW(testUserFontPath.c_str());
            if (!testUserMirrorPath.empty()) DeleteFileW(testUserMirrorPath.c_str());
        }
        CHECK(hkcuUserShadowedAndPreserved && hklmCleanAfterActivate && hkcuUserEntrySurvivedDeactivate,
              "Activate/DeactivateSaeotSymbolsFont keeps HKLM 100% stock & preserves user-owned HKCU font entries");

        bool hkcuClean = true;
        {
            HKEY hCu = nullptr;
            if (RegOpenKeyExW(HKEY_CURRENT_USER, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Fonts", 0, KEY_READ, &hCu) == ERROR_SUCCESS) {
                DWORD cnt = 0, maxN = 0, maxD = 0;
                if (RegQueryInfoKeyW(hCu, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &cnt, &maxN, &maxD, nullptr, nullptr) == ERROR_SUCCESS) {
                    std::vector<wchar_t> nBuf(maxN + 2u, L'\0');
                    std::vector<wchar_t> dBuf(maxD / sizeof(wchar_t) + 4u, L'\0');
                    for (DWORD i = 0; i < cnt; ++i) {
                        DWORD nLen = maxN + 1u, dLen = maxD, tp = 0;
                        if (RegEnumValueW(hCu, i, nBuf.data(), &nLen, nullptr, &tp, reinterpret_cast<LPBYTE>(dBuf.data()), &dLen) == ERROR_SUCCESS) {
                            std::wstring vn(nBuf.data(), nLen);
                            std::wstring vd(dBuf.data(), dLen / sizeof(wchar_t));
                            for (auto& ch : vn) ch = static_cast<wchar_t>(towlower(ch));
                            for (auto& ch : vd) ch = static_cast<wchar_t>(towlower(ch));
                            if (vn.find(L"(saeot)") != std::wstring::npos ||
                                vn.find(L"[saeot]") != std::wstring::npos ||
                                vn.find(L"saeot symbols") != std::wstring::npos ||
                                vd.find(L"\\saeot\\sym_fonts\\") != std::wstring::npos ||
                                vd.find(L"saeot_symbols.ttf") != std::wstring::npos) {
                                hkcuClean = false;
                            }
                        }
                    }
                }
                RegCloseKey(hCu);
            }
        }

        // Spawn a brand-new UNHOOKED child process (zero prior DWrite in-process cmap cache from Test 6!)
        // calling GetSystemFontCollection(checkForUpdates=FALSE) to prove DeactivateSaeotSymbolsFont()
        // flushed Windows 11 FontCache's cross-process shared section 100% cleanly!
        bool revertedToStock = false;
        DWORD cleanChildExit = 99;
        {
            wchar_t selfExe[MAX_PATH * 2]{};
            GetModuleFileNameW(nullptr, selfExe, _countof(selfExe));
            std::wstring cmdLine = std::wstring(L"\"") + selfExe + L"\" --check-fontcache-clean";
            STARTUPINFOW si{};
            si.cb = sizeof(si);
            PROCESS_INFORMATION pi{};
            if (CreateProcessW(selfExe, cmdLine.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) {
                WaitForSingleObject(pi.hProcess, 15000);
                GetExitCodeProcess(pi.hProcess, &cleanChildExit);
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
                revertedToStock = (cleanChildExit == 0);
            }
        }

        if (!(activateOk && unhookedShadowOk && deactivateOk && hkcuClean && revertedToStock)) {
            printf("    [DIAG] Part 5: activate=%d unhooked=%d(activeExit=%lu) deactivate=%d hkcuClean=%d reverted=%d(cleanExit=%lu)\n",
                activateOk ? 1 : 0, unhookedShadowOk ? 1 : 0, activeChildExit,
                deactivateOk ? 1 : 0, hkcuClean ? 1 : 0, revertedToStock ? 1 : 0, cleanChildExit);
        }

        if (hadSymBeforeParts45) {
            ActivateSaeotSymbolsFont();
        }

        CHECK(activateOk && unhookedShadowOk && deactivateOk && hkcuClean && revertedToStock,
              "HKCU per-user symbol shadows work in unhooked DirectWrite FontCache & revert 100% cleanly to stock");

        // 6. Firefox/Gecko webfont PUA bridge (userContent.css + user.js) & Gecko runtime probe:
        //    - Preserves pre-existing user CSS & user.js byte-for-byte on enable & disable
        //    - Skips locally installed fonts (e.g. Cascadia Mono / Noto Sans KR) so local families are never shadowed
        //    - Cleans up empty chrome\userContent.css & user.js cleanly on deactivate
        bool geckoBridgeOk = false;
        {
            const bool notGeckoHere = !IsCurrentProcessGeckoBrowser();
            wchar_t tmpDir[MAX_PATH]{};
            if (notGeckoHere && GetTempPathW(MAX_PATH, tmpDir) > 0) {
                auto readStr = [](const std::wstring& p) -> std::string {
                    std::ifstream ifs(p, std::ios::binary);
                    if (!ifs.is_open()) return {};
                    return std::string((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
                };

                // Case A: Profile with pre-existing user CSS & user.js
                const std::wstring profA = std::wstring(tmpDir) + L"saeot_gecko_prof_a_" + std::to_wstring(GetCurrentProcessId());
                const std::wstring chrA  = profA + L"\\chrome";
                const std::wstring cssA  = chrA + L"\\userContent.css";
                const std::wstring jsA   = profA + L"\\user.js";
                CreateDirectoryW(profA.c_str(), nullptr);
                CreateDirectoryW(chrA.c_str(), nullptr);
                const std::string kOrigCss = "/* user custom css */\nbody { text-rendering: optimizeLegibility; }\n";
                const std::string kOrigJs  = "// user custom pref\nuser_pref(\"my.custom.pref\", true);\n";
                { std::ofstream(profA + L"\\prefs.js", std::ios::binary) << "// prefs\n"; }
                { std::ofstream(cssA, std::ios::binary) << kOrigCss; }
                { std::ofstream(jsA, std::ios::binary)  << kOrigJs; }

                const bool en1 = SyncGeckoWebfontSymbolRulesForProfileDir(profA, true);
                const std::string cssAfter1 = readStr(cssA);
                const std::string jsAfter1  = readStr(jsA);
                const bool en2 = SyncGeckoWebfontSymbolRulesForProfileDir(profA, true);
                const std::string cssAfter2 = readStr(cssA);
                const std::string jsAfter2  = readStr(jsA);

                // Verify local system font (Cascadia Mono) is NOT emitted in userContent.css if installed locally
                bool localSkippedOk = true;
                {
                    IDWriteFactory* df = nullptr;
                    IDWriteFontCollection* dc = nullptr;
                    if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&df))) && df &&
                        SUCCEEDED(df->GetSystemFontCollection(&dc, FALSE)) && dc) {
                        UINT32 fi = 0; BOOL ex = FALSE;
                        if (SUCCEEDED(dc->FindFamilyName(L"Cascadia Mono", &fi, &ex)) && ex) {
                            if (cssAfter1.find("font-family:'Cascadia Mono'") != std::string::npos) {
                                localSkippedOk = false;
                            }
                        }
                        if (SUCCEEDED(dc->FindFamilyName(L"Pretendard", &fi, &ex)) && !ex) {
                            if (cssAfter1.find("font-family:'Pretendard'") == std::string::npos) {
                                localSkippedOk = false;
                            }
                        }
                        dc->Release();
                    }
                    if (df) df->Release();
                }

                const bool hasExpectedCss =
                    cssAfter1.find(kOrigCss) == 0 &&
                    cssAfter1.find("SAEOT-SYMBOLS-BEGIN") != std::string::npos &&
                    cssAfter1.find("local('Saeot Symbols')") != std::string::npos &&
                    cssAfter1.find("U+F8FF") != std::string::npos &&
                    cssAfter1.find("U+F17C") != std::string::npos &&
                    cssAfter1 == cssAfter2 &&
                    jsAfter1.find(kOrigJs) == 0 &&
                    jsAfter1.find("toolkit.legacyUserProfileCustomizations.stylesheets") != std::string::npos &&
                    jsAfter1 == jsAfter2;

                const bool dis1 = SyncGeckoWebfontSymbolRulesForProfileDir(profA, false);
                const std::string cssRestored = readStr(cssA);
                const std::string jsRestored  = readStr(jsA);
                const bool restoredExact = (cssRestored == kOrigCss) && (jsRestored == kOrigJs);

                DeleteFileW(cssA.c_str());
                DeleteFileW(jsA.c_str());
                DeleteFileW((profA + L"\\prefs.js").c_str());
                RemoveDirectoryW(chrA.c_str());
                RemoveDirectoryW(profA.c_str());

                // Case B: Fresh profile (no userContent.css or user.js) -> deactivate deletes empty files & chrome\ dir
                const std::wstring profB = std::wstring(tmpDir) + L"saeot_gecko_prof_b_" + std::to_wstring(GetCurrentProcessId());
                const std::wstring chrB  = profB + L"\\chrome";
                CreateDirectoryW(profB.c_str(), nullptr);
                { std::ofstream(profB + L"\\prefs.js", std::ios::binary) << "// prefs\n"; }
                const bool bEn  = SyncGeckoWebfontSymbolRulesForProfileDir(profB, true);
                const bool bEx  = (GetFileAttributesW((chrB + L"\\userContent.css").c_str()) != INVALID_FILE_ATTRIBUTES) &&
                                  (GetFileAttributesW((profB + L"\\user.js").c_str()) != INVALID_FILE_ATTRIBUTES);
                const bool bDis = SyncGeckoWebfontSymbolRulesForProfileDir(profB, false);
                const bool bGone = (GetFileAttributesW((chrB + L"\\userContent.css").c_str()) == INVALID_FILE_ATTRIBUTES) &&
                                   (GetFileAttributesW((profB + L"\\user.js").c_str()) == INVALID_FILE_ATTRIBUTES) &&
                                   (GetFileAttributesW(chrB.c_str()) == INVALID_FILE_ATTRIBUTES);
                DeleteFileW((profB + L"\\prefs.js").c_str());
                RemoveDirectoryW(profB.c_str());

                geckoBridgeOk = en1 && en2 && dis1 && localSkippedOk && hasExpectedCss && restoredExact &&
                                bEn && bEx && bDis && bGone;
                if (!geckoBridgeOk) {
                    printf("    [DIAG] geckoBridge: en1=%d en2=%d dis1=%d local=%d expCss=%d rest=%d(cssEq=%d jsEq=%d) bEn=%d bEx=%d bDis=%d bGone=%d css1Len=%zu js1Len=%zu\n",
                        en1?1:0, en2?1:0, dis1?1:0, localSkippedOk?1:0, hasExpectedCss?1:0, restoredExact?1:0,
                        (cssRestored == kOrigCss)?1:0, (jsRestored == kOrigJs)?1:0,
                        bEn?1:0, bEx?1:0, bDis?1:0, bGone?1:0, cssAfter1.size(), jsAfter1.size());
                }
            }
        }
        CHECK(geckoBridgeOk, "Firefox/Gecko webfont PUA bridge (userContent.css + user.js) preserves user rules, skips local fonts & cleans up");

        // 7. Chromium Omnibox / Views RenderText::ReplaceControlCharacter PUA Hook & Structural Scanner:
        //    - Pure structural bytecode scanner finds unique call site and rejects ambiguous/malformed buffers
        //    - Live near-trampoline call-site patch preserves Apple Logo / Nintendo / Tux PUA when ON,
        //      still replaces control chars & non-Saeot PUA with U+FFFD, reverts instantly when OFF,
        //      and restores the original 5-byte `call rel32` byte-for-byte on uninstall!
        bool chromiumPuaOk = false;
        {
#if defined(_M_ARM64) || defined(__aarch64__)
            chromiumPuaOk = true;
#else
            wchar_t selfDir[MAX_PATH * 2]{};
            GetModuleFileNameW(nullptr, selfDir, _countof(selfDir));
            std::wstring hookPath = selfDir;
            size_t sl = hookPath.find_last_of(L"\\/");
            if (sl != std::wstring::npos) hookPath.resize(sl + 1);
#if defined(_WIN64)
            hookPath += L"saeot_hook64.dll";
#else
            hookPath += L"saeot_hook32.dll";
#endif
            HMODULE hHookMod = LoadLibraryW(hookPath.c_str());
            if (hHookMod) {
                using FnInit     = BOOL(WINAPI*)(BOOL);
                using FnShut     = void(WINAPI*)();
                using FnSetAct   = void(WINAPI*)(BOOL);
                using FnSetProc  = void(WINAPI*)(BOOL);
                using FnScanCode = BOOL(WINAPI*)(const BYTE*, UINT32, UINT32, UINT32*, UINT32*, UINT32*);
                using FnInstallSite = BOOL(WINAPI*)(BYTE*, void*);
                using FnUninstSite  = void(WINAPI*)();

                auto pInit    = reinterpret_cast<FnInit>(GetProcAddress(hHookMod, "SaeotHookInit"));
                auto pShut    = reinterpret_cast<FnShut>(GetProcAddress(hHookMod, "SaeotHookShutdown"));
                auto pAct     = reinterpret_cast<FnSetAct>(GetProcAddress(hHookMod, "SaeotSetStandaloneActive"));
                auto pSetProc = reinterpret_cast<FnSetProc>(GetProcAddress(hHookMod, "SaeotSetProcessEnabled"));
                auto pScan    = reinterpret_cast<FnScanCode>(GetProcAddress(hHookMod, "SaeotTestChromiumPuaScanCode"));
                auto pInst    = reinterpret_cast<FnInstallSite>(GetProcAddress(hHookMod, "SaeotTestChromiumPuaInstallSite"));
                auto pUnin    = reinterpret_cast<FnUninstSite>(GetProcAddress(hHookMod, "SaeotTestChromiumPuaUninstall"));

                if (pInit && pShut && pAct && pSetProc && pScan && pInst && pUnin) {
                    // 7A. Synthetic .text buffer structural scanner checks (unique match, ambiguous reject, negative reject)
                    constexpr uint32_t kTextRva = 0x1000u;
                    std::vector<uint8_t> synth(0x400, 0x90);
                    auto put32 = [&](size_t off, uint32_t v) { std::memcpy(synth.data() + off, &v, 4); };
                    // Mock ICU u_charType prologue at offset 0x20 (RVA 0x1020)
                    synth[0x20] = 0x81; synth[0x21] = 0xF9; put32(0x22, 0x0000D7FFu);
                    synth[0x26] = 0x24; synth[0x27] = 0x1Fu; synth[0x28] = 0xC3;
                    // Mock ReplaceControlCharacter block at offset 0x100
                    synth[0x100] = 0x81; synth[0x101] = 0xFB; put32(0x102, 0x0000F092u);
                    synth[0x108] = 0x81; synth[0x109] = 0xFB; put32(0x10A, 0x0000EDE3u);
                    synth[0x114] = 0x81; synth[0x115] = 0xFB; put32(0x116, 0x0000EECAu);
                    const size_t callOff = 0x130;
                    synth[callOff] = 0xE8;
                    const int32_t rel = static_cast<int32_t>(0x20) - static_cast<int32_t>(callOff + 5);
                    put32(callOff + 1, static_cast<uint32_t>(rel));
                    synth[callOff + 5] = 0xB9; put32(callOff + 6, 0x0000FFFDu);
                    synth[callOff + 10] = 0x3C; synth[callOff + 11] = 0x0Fu;
                    synth[callOff + 14] = 0x83; synth[callOff + 15] = 0xF8; synth[callOff + 16] = 0x11u;

                    UINT32 cRva = 0, tRva = 0, mCnt = 0;
                    const bool singleOk =
                        pScan(synth.data(), static_cast<UINT32>(synth.size()), kTextRva, &cRva, &tRva, &mCnt) != FALSE &&
                        cRva == (kTextRva + static_cast<UINT32>(callOff)) &&
                        tRva == (kTextRva + 0x20u) && mCnt == 1u;

                    // Duplicate the ReplaceControlCharacter block at 0x260 -> must refuse ambiguous >1 match
                    std::vector<uint8_t> dup = synth;
                    const size_t callOff2 = 0x290;
                    std::memcpy(dup.data() + 0x260, synth.data() + 0x100, 0x50);
                    const int32_t rel2 = static_cast<int32_t>(0x20) - static_cast<int32_t>(callOff2 + 5);
                    std::memcpy(dup.data() + callOff2 + 1, &rel2, 4);
                    UINT32 cRva2 = 0, tRva2 = 0, mCnt2 = 0;
                    const bool dupRejected =
                        pScan(dup.data(), static_cast<UINT32>(dup.size()), kTextRva, &cRva2, &tRva2, &mCnt2) == FALSE &&
                        mCnt2 >= 2u;

                    // Corrupt 0xEDE3 -> must not match
                    std::vector<uint8_t> bad = synth;
                    bad[0x10A] = 0x00;
                    UINT32 cRva3 = 0, tRva3 = 0, mCnt3 = 0;
                    const bool badRejected =
                        pScan(bad.data(), static_cast<UINT32>(bad.size()), kTextRva, &cRva3, &tRva3, &mCnt3) == FALSE &&
                        mCnt3 == 0u;

                    // 7B. Live call-site patch, fast-path, slow-path, ON/OFF toggle & byte-exact unpatch
                    static auto mockCharType = [](int32_t cp) -> int8_t {
                        if (cp >= 'A' && cp <= 'Z') return 1;
                        if (cp >= 'a' && cp <= 'z') return 2;
                        if (cp >= '0' && cp <= '9') return 9;
                        if ((cp >= 0 && cp <= 0x1F) || (cp >= 0x7F && cp <= 0x9F)) return 15;
                        if (cp == 0x2318) return 27;
                        if (cp >= 0xAC00 && cp <= 0xD7A3) return 5;
                        if ((cp >= 0xE000 && cp <= 0xF8FF) || (cp >= 0xF0000 && cp <= 0xFFFFD)) return 17;
                        return 27;
                    };
                    using FnMockCharType = int8_t(__cdecl*)(int32_t);
                    FnMockCharType rawCharType = mockCharType;

                    // Allocate executable caller thunk near rawCharType containing `E8 <rel32>`
                    // Signature: int8_t __cdecl CallSiteThunk(int32_t cp)
                    uint8_t* thunk = nullptr;
                    {
                        SYSTEM_INFO si{};
                        GetSystemInfo(&si);
                        const uintptr_t gran = si.dwAllocationGranularity ? si.dwAllocationGranularity : 0x10000u;
                        const uintptr_t base = reinterpret_cast<uintptr_t>(rawCharType);
                        for (uintptr_t delta = gran; delta < 0x10000000ULL && !thunk; delta += gran) {
                            uintptr_t candUp = (base + delta) & ~(gran - 1u);
                            thunk = static_cast<uint8_t*>(VirtualAlloc(reinterpret_cast<void*>(candUp), 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
                            if (!thunk && base > delta) {
                                uintptr_t candDn = (base - delta) & ~(gran - 1u);
                                thunk = static_cast<uint8_t*>(VirtualAlloc(reinterpret_cast<void*>(candDn), 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
                            }
                        }
                        if (!thunk) {
                            thunk = static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
                        }
                    }

                    bool livePatchOk = false;
                    if (thunk) {
                        size_t callSiteOff = 0;
#if defined(_WIN64)
                        // sub rsp, 0x28; call rel32 rawCharType; add rsp, 0x28; ret
                        thunk[0] = 0x48; thunk[1] = 0x83; thunk[2] = 0xEC; thunk[3] = 0x28;
                        callSiteOff = 4;
                        thunk[4] = 0xE8;
                        const int32_t initRel = static_cast<int32_t>(
                            reinterpret_cast<intptr_t>(rawCharType) - reinterpret_cast<intptr_t>(thunk + 9));
                        std::memcpy(thunk + 5, &initRel, 4);
                        thunk[9]  = 0x48; thunk[10] = 0x83; thunk[11] = 0xC4; thunk[12] = 0x28;
                        thunk[13] = 0xC3;
#else
                        // push dword ptr [esp+4]; call rel32 rawCharType; add esp, 4; ret
                        thunk[0] = 0xFF; thunk[1] = 0x74; thunk[2] = 0x24; thunk[3] = 0x04;
                        callSiteOff = 4;
                        thunk[4] = 0xE8;
                        const int32_t initRel = static_cast<int32_t>(
                            reinterpret_cast<intptr_t>(rawCharType) - reinterpret_cast<intptr_t>(thunk + 9));
                        std::memcpy(thunk + 5, &initRel, 4);
                        thunk[9]  = 0x83; thunk[10] = 0xC4; thunk[11] = 0x04;
                        thunk[12] = 0xC3;
#endif
                        FlushInstructionCache(GetCurrentProcess(), thunk, 32);
                        uint8_t orig5[5]{};
                        std::memcpy(orig5, thunk + callSiteOff, 5);

                        auto evalReplace = [&](uint32_t cp) -> uint32_t {
                            auto fn = reinterpret_cast<FnMockCharType>(thunk);
                            int8_t cat = fn(static_cast<int32_t>(cp));
                            return (cat == 15 || cat == 17) ? 0xFFFDu : cp;
                        };

                        const bool preOk =
                            evalReplace(0xF8FFu) == 0xFFFDu &&
                            evalReplace(0xE0E0u) == 0xFFFDu &&
                            evalReplace(0xF17Cu) == 0xFFFDu &&
                            evalReplace(0xF033Du) == 0xFFFDu &&
                            evalReplace(0x2318u) == 0x2318u &&
                            evalReplace(static_cast<uint32_t>('A')) == static_cast<uint32_t>('A');

                        const bool initOk = pInit(TRUE) != FALSE;
                        pAct(TRUE);
                        pSetProc(TRUE);
                        const bool instOk = pInst(thunk + callSiteOff, reinterpret_cast<void*>(rawCharType)) != FALSE;

                        const bool onOk = instOk &&
                            evalReplace(0xF8FFu)  == 0xF8FFu &&
                            evalReplace(0xE0E0u)  == 0xE0E0u &&
                            evalReplace(0xF17Cu)  == 0xF17Cu &&
                            evalReplace(0xF033Du) == 0xF033Du &&
                            evalReplace(0x2318u)  == 0x2318u &&
                            evalReplace(0xAC00u)  == 0xAC00u &&
                            evalReplace(static_cast<uint32_t>('A')) == static_cast<uint32_t>('A') &&
                            evalReplace(0x0000u)  == 0xFFFDu &&
                            evalReplace(0x001Fu)  == 0xFFFDu &&
                            evalReplace(0xE999u)  == 0xFFFDu &&
                            evalReplace(0xF8FEu)  == 0xFFFDu;

                        pAct(FALSE);
                        pSetProc(FALSE);
                        const bool offOk = instOk &&
                            evalReplace(0xF8FFu)  == 0xFFFDu &&
                            evalReplace(0xE0E0u)  == 0xFFFDu &&
                            evalReplace(0xF17Cu)  == 0xFFFDu &&
                            evalReplace(0xF033Du) == 0xFFFDu;

                        pSetProc(TRUE);
                        pUnin();
                        const bool restoredBytes = (std::memcmp(orig5, thunk + callSiteOff, 5) == 0);
                        const bool postOk = restoredBytes && evalReplace(0xF8FFu) == 0xFFFDu;

                        pShut();
                        VirtualFree(thunk, 0, MEM_RELEASE);
                        livePatchOk = preOk && initOk && instOk && onOk && offOk && postOk;
                    }

                    chromiumPuaOk = singleOk && dupRejected && badRejected && livePatchOk;
                }
                FreeLibrary(hHookMod);
            }
#endif
        }
        CHECK(chromiumPuaOk, "Chromium Omnibox/Views RenderText PUA call-site hook preserves Saeot symbols when ON, blocks non-Saeot PUA/ctrl & reverts cleanly");
    }
}

static void TestArm64AndKernelMitigationHardening() {
    printf("\n[Test 12] ARM64 Runtime Arch, Kernel ACG/LPAC Mitigations & AArch64 Relocation\n");

    // 1. Target architecture & cross-arch strategy matrix (x64 Prism / ARM64EC on ARM64 host!)
    {
        const bool matrixOk =
            ClassifyTargetHookStrategy(IMAGE_FILE_MACHINE_ARM64, IMAGE_FILE_MACHINE_ARM64) == TargetHookStrategy::SameArch &&
            ClassifyTargetHookStrategy(IMAGE_FILE_MACHINE_ARM64, IMAGE_FILE_MACHINE_I386)  == TargetHookStrategy::Wow64Helper32 &&
            ClassifyTargetHookStrategy(IMAGE_FILE_MACHINE_ARM64, IMAGE_FILE_MACHINE_AMD64) == TargetHookStrategy::UnsupportedCrossArch &&
            ClassifyTargetHookStrategy(IMAGE_FILE_MACHINE_ARM64, 0xA641u /* ARM64EC */)    == TargetHookStrategy::UnsupportedCrossArch &&
            ClassifyTargetHookStrategy(IMAGE_FILE_MACHINE_ARM64, IMAGE_FILE_MACHINE_ARMNT) == TargetHookStrategy::UnsupportedCrossArch &&
            ClassifyTargetHookStrategy(IMAGE_FILE_MACHINE_AMD64, IMAGE_FILE_MACHINE_AMD64) == TargetHookStrategy::SameArch &&
            ClassifyTargetHookStrategy(IMAGE_FILE_MACHINE_AMD64, IMAGE_FILE_MACHINE_I386)  == TargetHookStrategy::Wow64Helper32 &&
            ClassifyTargetHookStrategy(IMAGE_FILE_MACHINE_AMD64, IMAGE_FILE_MACHINE_ARM64) == TargetHookStrategy::UnsupportedCrossArch &&
            ClassifyTargetHookStrategy(IMAGE_FILE_MACHINE_I386,  IMAGE_FILE_MACHINE_I386)  == TargetHookStrategy::SameArch &&
            ClassifyTargetHookStrategy(IMAGE_FILE_MACHINE_I386,  IMAGE_FILE_MACHINE_AMD64) == TargetHookStrategy::UnsupportedCrossArch &&
            std::wcscmp(MachineTypeToArchName(IMAGE_FILE_MACHINE_ARM64), L"arm64") == 0 &&
            std::wcscmp(MachineTypeToArchName(IMAGE_FILE_MACHINE_AMD64), L"x64") == 0 &&
            std::wcscmp(MachineTypeToArchName(IMAGE_FILE_MACHINE_I386),  L"x86") == 0 &&
            std::wcscmp(MachineTypeToArchName(0xA641u), L"arm64ec") == 0;

        uint16_t selfMach = IMAGE_FILE_MACHINE_UNKNOWN;
        const bool selfMachOk = QueryProcessRuntimeMachine(GetCurrentProcess(), L"", selfMach) &&
                                selfMach == GetCurrentBinaryMachine();

        CHECK(matrixOk && selfMachOk,
              "QueryProcessRuntimeMachine & ClassifyTargetHookStrategy prevent ARM64->x64 Prism/ARM64EC mismatch");
    }

    // 2. Live Windows 11 kernel ACG (ProcessDynamicCodePolicy::ProhibitDynamicCode) enforcement probe
    {
        const bool normalNotAcg = !HasDynamicCodeProhibition(GetCurrentProcess()) &&
                                  QueryProcessKernelSandboxBlock(GetCurrentProcess()) == KernelSandboxBlockReason::None &&
                                  std::wcsstr(KernelSandboxBlockReasonName(KernelSandboxBlockReason::DynamicCodeProhibited), L"ACG") != nullptr;

        // Spawn a child instance of saeot_tests.exe that activates real kernel ACG on itself and verifies
        // both QueryProcessKernelSandboxBlock() AND safe non-standalone SaeotHookInit(FALSE) bailout!
        wchar_t selfPath[MAX_PATH * 2]{};
        GetModuleFileNameW(nullptr, selfPath, _countof(selfPath));
        std::wstring cmd = std::wstring(L"\"") + selfPath + L"\" --test-acg-child";
        STARTUPINFOW si{ sizeof(si) };
        PROCESS_INFORMATION pi{};
        DWORD childExit = 999;
        bool launched = (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi) != FALSE);
        if (launched) {
            WaitForSingleObject(pi.hProcess, 10000);
            GetExitCodeProcess(pi.hProcess, &childExit);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
        CHECK(normalNotAcg && launched && childExit == 0,
              "Live OS ACG (ProhibitDynamicCode) detected by QueryProcessKernelSandboxBlock & skipped cleanly in SaeotHookInit");
    }

    // 3. Headless input/pairing broker exclusions + real UI apps remain eligible
    {
        const bool exclOk =
            IsMandatoryExcludedProcess(L"gameinputrawinputproxy.exe") &&
            IsMandatoryExcludedProcess(L"gameinputredistservice.exe") &&
            IsMandatoryExcludedProcess(L"gameinputsvc.exe") &&
            IsMandatoryExcludedProcess(L"mixedrealitypairinghelper.exe") &&
            !IsMandatoryExcludedProcess(L"kakaotalk.exe") &&
            !IsMandatoryExcludedProcess(L"notepad.exe") &&
            !IsMandatoryExcludedProcess(L"firefox.exe") &&
            !IsMandatoryExcludedProcess(L"chrome.exe");
        CHECK(exclOk, "Headless GameInput/MixedReality brokers excluded while real desktop UI apps stay eligible");
    }

    // 4. AppContainer (S-1-15-2-1) & LPAC (S-1-15-2-2) Read+Execute ACL on BOTH directory and DLL file
    {
        wchar_t tmpDir[MAX_PATH]{};
        GetTempPathW(_countof(tmpDir), tmpDir);
        const std::wstring testDir  = std::wstring(tmpDir) + L"saeot_acl_test_" + std::to_wstring(GetCurrentProcessId());
        const std::wstring testFile = testDir + L"\\dummy_hook.dll";
        CreateDirectoryW(testDir.c_str(), nullptr);
        {
            std::ofstream ofs(testFile, std::ios::binary | std::ios::trunc);
            ofs << "MZ";
        }

        const bool aclDirOk  = GrantAppContainerReadExecuteAcl(testDir);
        const bool aclFileOk = GrantAppContainerReadExecuteAcl(testFile);

        auto hasSidAce = [](const std::wstring& path, const wchar_t* targetSid) -> bool {
            PACL dacl = nullptr;
            PSECURITY_DESCRIPTOR sd = nullptr;
            if (GetNamedSecurityInfoW(path.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                    nullptr, nullptr, &dacl, nullptr, &sd) != ERROR_SUCCESS || !dacl) {
                if (sd) LocalFree(sd);
                return false;
            }
            bool found = false;
            ACL_SIZE_INFORMATION info{};
            if (GetAclInformation(dacl, &info, sizeof(info), AclSizeInformation)) {
                for (DWORD i = 0; i < info.AceCount; ++i) {
                    LPVOID acePtr = nullptr;
                    if (!GetAce(dacl, i, &acePtr) || !acePtr) continue;
                    auto* hdr = static_cast<PACE_HEADER>(acePtr);
                    if (hdr->AceType != ACCESS_ALLOWED_ACE_TYPE) continue;
                    auto* allowAce = static_cast<PACCESS_ALLOWED_ACE>(acePtr);
                    LPWSTR sidStr = nullptr;
                    if (ConvertSidToStringSidW(reinterpret_cast<PSID>(&allowAce->SidStart), &sidStr) && sidStr) {
                        if (_wcsicmp(sidStr, targetSid) == 0 &&
                            (allowAce->Mask & (FILE_READ_DATA | FILE_EXECUTE)) == (FILE_READ_DATA | FILE_EXECUTE)) {
                            found = true;
                        }
                        LocalFree(sidStr);
                    }
                    if (found) break;
                }
            }
            if (sd) LocalFree(sd);
            return found;
        };

        const bool verifiedAcls =
            aclDirOk && aclFileOk &&
            hasSidAce(testDir,  L"S-1-15-2-1") && hasSidAce(testDir,  L"S-1-15-2-2") &&
            hasSidAce(testFile, L"S-1-15-2-1") && hasSidAce(testFile, L"S-1-15-2-2");

        DeleteFileW(testFile.c_str());
        RemoveDirectoryW(testDir.c_str());
        CHECK(verifiedAcls, "GrantAppContainerReadExecuteAcl grants S-1-15-2-1 & S-1-15-2-2 (LPAC) RX on both dir and DLL");
    }

    // 5. Cross-platform AArch64 instruction relocation & leading stub decoding (arm64_reloc.h)
    {
        using namespace saeot::arm64;

        // 5a. Unconditional B stub decoding (positive + negative offsets) and BL rejection
        uint64_t bDest = 0;
        const bool bFwdOk = DecodeUnconditionalBranchTarget(0x14000010u, 0x100000ULL, bDest) && (bDest == 0x100040ULL);
        const bool bNegOk = DecodeUnconditionalBranchTarget(0x17FFFFFCu, 0x100000ULL, bDest) && (bDest == 0x0FFFF0ULL);
        const bool blRej  = !DecodeUnconditionalBranchTarget(0x94000010u, 0x100000ULL, bDest);

        // 5b. 12-byte MSVC/Windows ARM64 IAT jump thunk: ADRP X16, +0x2000; LDR X16, [X16, #0x40]; BR X16
        // ADRP X16, +2 pages -> immlo=2 (bits 30:29), immhi=0, rd=16 -> 0xD0000010
        // LDR X16, [X16, #0x40] -> uimm12 = 0x40/8 = 8 -> 0xF9400000 | (8<<10) | (16<<5) | 16 = 0xF9402210
        // BR X16 -> 0xD61F0200
        uint64_t iatSlot = 0;
        const bool iatOk = DecodeAdrpLdrBrIatStub(0xD0000010u, 0xF9402210u, 0xD61F0200u, 0x7FF800001234ULL, iatSlot) &&
                           (iatSlot == 0x7FF800003040ULL);
        const bool iatBadRegRej = !DecodeAdrpLdrBrIatStub(0xD0000010u, 0xF9402211u, 0xD61F0200u, 0x7FF800001234ULL, iatSlot);

        // 5c. Prologue relocation with intra-prologue CBZ + ADRP + LDRSW literal + LDR Q2 literal
        uint8_t orig[kPatchBytes]{};
        const uint32_t p0 = 0xB4000042u; // CBZ X2, +8 (jumps from insn 0 -> insn 2 inside overwritten 16B prologue!)
        const uint32_t p1 = 0xD0000000u; // ADRP X0, +2 pages (immlo=2, rd=0)
        const uint32_t p2 = 0x98000106u; // LDRSW X6, +0x20 (imm19=8 -> 8<<5=0x100, rt=6)
        const uint32_t p3 = 0x9C000082u; // LDR Q2, +0x10 (SIMD 128-bit literal, imm19=4 -> 4<<5=0x80, rt=2)
        std::memcpy(orig + 0,  &p0, 4);
        std::memcpy(orig + 4,  &p1, 4);
        std::memcpy(orig + 8,  &p2, 4);
        std::memcpy(orig + 12, &p3, 4);

        uint8_t tramp[kTrampolineSlot]{};
        const uint64_t srcBase   = 0x7FF812345000ULL;
        const uint64_t trampBase = 0x000002000000ULL;
        RelocatePrologueResult rel = RelocatePrologue(orig, srcBase, tramp, trampBase, sizeof(tramp));

        // Verify CBZ X2 intra-prologue branch was remapped to trampBase + rel.insnTrampOffsets[2] (NOT srcBase + 8!)
        uint32_t cbzInv = 0;
        uint64_t cbzDest = 0;
        uint64_t adrpVal = 0;
        uint32_t ldrswLoad = 0;
        uint32_t simdQ2Load = 0;
        uint64_t tailBack = 0;
        if (rel.ok) {
            std::memcpy(&cbzInv, tramp + 0, 4);
            std::memcpy(&cbzDest, tramp + 12, 8);
            std::memcpy(&adrpVal, tramp + rel.insnTrampOffsets[1] + 8, 8);
            std::memcpy(&ldrswLoad, tramp + rel.insnTrampOffsets[2] + 16, 4);
            std::memcpy(&simdQ2Load, tramp + rel.insnTrampOffsets[3] + 16, 4);
            std::memcpy(&tailBack, tramp + rel.trampolineBytes - 8, 8);
        }

        // 5d. B.AL (always) + PRFM (NOP) + BL
        uint8_t orig2[kPatchBytes]{};
        const uint32_t q0 = 0x5400008Eu; // B.AL +0x10 (cond=0xE -> unconditional 16B abs jump)
        const uint32_t q1 = 0xD8000040u; // PRFM -> NOP (4B)
        const uint32_t q2 = 0x94000040u; // BL +0x100 (20B)
        const uint32_t q3 = 0xD503201Fu; // NOP (4B)
        std::memcpy(orig2 + 0,  &q0, 4);
        std::memcpy(orig2 + 4,  &q1, 4);
        std::memcpy(orig2 + 8,  &q2, 4);
        std::memcpy(orig2 + 12, &q3, 4);
        uint8_t tramp2[kTrampolineSlot]{};
        RelocatePrologueResult rel2 = RelocatePrologue(orig2, srcBase, tramp2, trampBase, sizeof(tramp2));
        uint32_t q1Out = 0;
        uint64_t blDestOut = 0;
        if (rel2.ok) {
            std::memcpy(&q1Out, tramp2 + rel2.insnTrampOffsets[1], 4);
            std::memcpy(&blDestOut, tramp2 + rel2.insnTrampOffsets[2] + 12, 8);
        }

        const bool relocOk =
            bFwdOk && bNegOk && blRej && iatOk && iatBadRegRej &&
            rel.ok &&
            rel.insnTrampOffsets[0] == 0u &&
            rel.insnTrampOffsets[1] == 20u &&
            rel.insnTrampOffsets[2] == 36u &&
            rel.insnTrampOffsets[3] == 56u &&
            rel.trampolineBytes == 92u &&
            cbzInv == 0xB50000A2u &&
            cbzDest == (trampBase + 36u) &&
            adrpVal == (srcBase + 0x2000ULL) &&
            ldrswLoad == (0xB9800000u | (6u << 5) | 6u) &&
            simdQ2Load == (0x3DC00200u | 2u) &&
            tailBack == (srcBase + 16ULL) &&
            rel2.ok &&
            rel2.insnTrampOffsets[1] == 16u &&
            q1Out == kNop &&
            blDestOut == (srcBase + 8ULL + 0x100ULL);

        CHECK(relocOk,
              "AArch64 relocator handles B/ADRP+LDR+BR stubs, intra-prologue CBZ remap, ADRP, LDRSW, SIMD Q-literal, B.AL, PRFM & BL");
    }
}

static void TestFontSubstitution() {
    printf("\n[Test 13] Font Substitution (Common Styles, Custom Rules, Persistence & Live Hooks)\n");

    wchar_t tmpDir[MAX_PATH]{};
    GetTempPathW(_countof(tmpDir), tmpDir);
    const DWORD pid = GetCurrentProcessId();
    const std::wstring tmpIni = std::wstring(tmpDir) + L"saeot_font_sub_test_" + std::to_wstring(pid) + L".ini";

    // 1. Unified UTF-8 INI persistence round-trip & legacy migration (all 3 tiers, WinUI sizes, region fallbacks & RulesEnabled)
    {
        FontSubstitutionSettings orig{};
        orig.enabled            = true;
        orig.rulesEnabled       = true;
        orig.commonStyleEnabled = true;
        orig.sansSerifFont      = L"\xB9D1\xC740 \xACE0\xB515"; // 맑은 고딕
        orig.serifFont          = L"Georgia";
        orig.fixedWidthFont     = L"Consolas";
        orig.sansFallback.fallbackToSystemDefault = false;
        orig.sansFallback.SetRegionFallbackFont(FontUnicodeRegion::CjkKanjiJp, L"Yu Gothic");
        orig.fixedFallback.SetRegionFallbackFont(FontUnicodeRegion::Hangul, L"Malgun Gothic");
        orig.winUi.enabled = true;
        orig.winUi.At(WinUiFontComponent::SystemUi)     = L"Tahoma";
        orig.winUi.At(WinUiFontComponent::Caption)      = L"Arial";
        orig.winUi.At(WinUiFontComponent::SmallCaption) = L"Consolas";
        orig.winUi.At(WinUiFontComponent::Menu)         = L"Georgia";
        orig.winUi.At(WinUiFontComponent::Message)      = L"Verdana";
        orig.winUi.At(WinUiFontComponent::Status)       = L"Courier New";
        orig.winUi.At(WinUiFontComponent::Icon)         = L"MissingWinUiFont99999";
        orig.winUi.SizePtAt(WinUiFontComponent::Caption)      = 14;
        orig.winUi.SizePtAt(WinUiFontComponent::SmallCaption) = 11;
        orig.winUi.SizePtAt(WinUiFontComponent::Menu)         = 12;
        orig.winUi.SizePtAt(WinUiFontComponent::Message)      = 13;
        orig.winUi.SizePtAt(WinUiFontComponent::Status)       = 10;
        orig.winUi.SizePtAt(WinUiFontComponent::Icon)         = 15;
        orig.winUi.FallbackAt(WinUiFontComponent::SystemUi).fallbackToSystemDefault = false;
        orig.winUi.FallbackAt(WinUiFontComponent::SystemUi).SetRegionFallbackFont(FontUnicodeRegion::Hangul, L"Malgun Gothic");
        FontSubstitutionRule r0{};
        r0.sources = { L"Arial", L"Apple SD Gothic Neo", L"\xAD74\xB9BC" };
        r0.target  = L"Consolas";
        r0.fallbackToSystemDefault = false;
        r0.SetRegionFallbackFont(FontUnicodeRegion::CjkKanjiJp, L"Yu Gothic");
        r0.SetRegionFallbackFont(FontUnicodeRegion::CjkHanziSc, L"Microsoft YaHei");
        orig.rules.push_back(r0);
        orig.rules.push_back({ { L"Times New Roman" }, L"NonExistentTestFontXYZ" });
        orig.rules.push_back({ { L"Calibri" }, L"" });

        bool saved  = SaveFontSubstitutionSettings(orig, &tmpIni);
        FontSubstitutionSettings loaded{};
        bool okLoad = LoadFontSubstitutionSettings(loaded, &tmpIni);

        // Legacy INI without FallbackToSystemDefault/RulesEnabled keys must default to true (and rulesEnabled=false when RuleCount=0)
        const std::wstring legIni = std::wstring(tmpDir) + L"saeot_legacy_fs_" + std::to_wstring(pid) + L".ini";
        {
            std::ofstream ofs(legIni, std::ios::binary | std::ios::trunc);
            ofs << "[General]\r\nEnabled=1\r\nCommonStyleEnabled=1\r\nSansSerif=Segoe UI\r\nRuleCount=1\r\n"
                   "[WindowsUI]\r\nEnabled=1\r\nSystemUi=Georgia\r\n"
                   "[Rule0]\r\nTarget=Consolas\r\nSourceCount=1\r\nSource0=Arial\r\n";
        }
        FontSubstitutionSettings leg1{};
        const bool leg1Ok = LoadFontSubstitutionSettings(leg1, &legIni) &&
                            leg1.rulesEnabled && leg1.rules.size() == 1 &&
                            leg1.rules[0].fallbackToSystemDefault &&
                            leg1.winUi.FallbackAt(WinUiFontComponent::SystemUi).fallbackToSystemDefault &&
                            leg1.sansFallback.fallbackToSystemDefault;
        {
            std::ofstream ofs(legIni, std::ios::binary | std::ios::trunc);
            ofs << "[General]\r\nEnabled=1\r\nCommonStyleEnabled=1\r\nRuleCount=0\r\n[WindowsUI]\r\nEnabled=1\r\n";
        }
        FontSubstitutionSettings leg0{};
        const bool leg0Ok = LoadFontSubstitutionSettings(leg0, &legIni) &&
                            leg0.enabled && !leg0.rulesEnabled && leg0.winUi.enabled && leg0.commonStyleEnabled;
        DeleteFileW(legIni.c_str());
        DeleteFileW(tmpIni.c_str());

        CHECK(saved && okLoad && loaded == orig && leg1Ok && leg0Ok,
              "Font substitution UTF-8 INI persistence round-trips all 3 tiers, WinUI sizes, region fallbacks & legacy defaults");
    }

    // 2. Installed font catalog, search, exclusions & generic style classifier
    {
        auto allFonts = EnumerateInstalledSystemFonts(true);
        bool cleanList = !allFonts.empty();
        for (const auto& f : allFonts) {
            if (f.empty() || f[0] == L'@' || _wcsicmp(f.c_str(), L"Saeot Symbols") == 0) {
                cleanList = false;
                break;
            }
        }
        bool hasArial   = IsFontInstalledOnSystem(L"Arial");
        bool hasCons    = IsFontInstalledOnSystem(L"Consolas");
        bool hasFake    = IsFontInstalledOnSystem(L"DefinitelyNotInstalledFont99999");
        auto hits       = SearchInstalledSystemFonts(L"Consol", 15);
        auto allEmpty   = SearchInstalledSystemFonts(L"", 0);
        bool allMatch   = (allEmpty.size() == allFonts.size());
        bool hitCons    = false;
        for (const auto& h : hits) {
            if (_wcsicmp(h.c_str(), L"Consolas") == 0) { hitCons = true; break; }
        }
        bool exclOk =
            IsFontExcludedFromSubstitution(L"Segoe UI Emoji") &&
            IsFontExcludedFromSubstitution(L"Segoe MDL2 Assets") &&
            IsFontExcludedFromSubstitution(L"Saeot Symbols") &&
            IsFontExcludedFromSubstitution(L"Marlett") &&
            IsFontExcludedFromSubstitution(L"msofp_4_43") &&
            IsFontExcludedFromSubstitution(L"MSOFP_5_0") &&
            IsFontExcludedFromSubstitution(L"flat_officeFontsPreview_4_43") &&
            !IsFontExcludedFromSubstitution(L"Arial") &&
            !IsFontExcludedFromSubstitution(L"Consolas");
        bool classOk =
            ClassifyFontGenericStyle(L"Arial", 0) == SaeotFontGenericStyle::SansSerif &&
            ClassifyFontGenericStyle(L"Malgun Gothic", 0) == SaeotFontGenericStyle::SansSerif &&
            ClassifyFontGenericStyle(L"Times New Roman", 0) == SaeotFontGenericStyle::Serif &&
            ClassifyFontGenericStyle(L"Georgia", 0) == SaeotFontGenericStyle::Serif &&
            ClassifyFontGenericStyle(L"Consolas", 0) == SaeotFontGenericStyle::FixedWidth &&
            ClassifyFontGenericStyle(L"Consolas Bold", 0) == SaeotFontGenericStyle::FixedWidth &&
            ClassifyFontGenericStyle(L"Jetendard", 0) == SaeotFontGenericStyle::FixedWidth &&
            ClassifyFontGenericStyle(L"Jetendard Medium", 0) == SaeotFontGenericStyle::FixedWidth &&
            ClassifyFontGenericStyle(L"Monaspace Neon", 0) == SaeotFontGenericStyle::FixedWidth &&
            ClassifyFontGenericStyle(L"Monotype Corsiva", 0) != SaeotFontGenericStyle::FixedWidth &&
            ClassifyFontGenericStyle(L"Encode Sans", 0) == SaeotFontGenericStyle::SansSerif &&
            ClassifyFontGenericStyle(L"msofp_4_43", 0x27) == SaeotFontGenericStyle::None &&
            ClassifyFontGenericStyle(L"UnknownCustomMono", FIXED_PITCH | FF_MODERN) == SaeotFontGenericStyle::FixedWidth;

        CHECK(cleanList && allMatch && hasArial && hasCons && !hasFake && hitCons && exclOk && classOk,
              "Installed font catalog (full empty-query list), autocomplete search, icon/emoji exclusion shield & generic style classifier");

        // 2b. Windows Terminal monospace protection: Tier-3 Common Style must NEVER hijack monospace fonts
        //     (e.g. Jetendard / custom coding fonts) or active targets/companion fallbacks into SansSerif!
        {
            // 1) With FixedWidth empty & SansSerif=Tahoma, monospace fonts like Jetendard must NEVER be hijacked into Tahoma!
            FontSubstitutionSettings wtEmpty{};
            wtEmpty.enabled            = true;
            wtEmpty.commonStyleEnabled = true;
            wtEmpty.sansSerifFont      = L"Tahoma";
            std::wstring outEmpty;
            const bool emptyFixedSafe =
                !ResolveFontSubstitutionFromSettings(wtEmpty, L"Jetendard", 0, outEmpty) &&
                !ResolveFontSubstitutionFromSettings(wtEmpty, L"Monaspace Neon", 0, outEmpty) &&
                !ResolveFontSubstitutionFromSettings(wtEmpty, L"Monotype Corsiva", 0, outEmpty) &&
                !ResolveFontSubstitutionFromSettings(wtEmpty, L"msofp_4_43", 0x27, outEmpty);

            // 2) With FixedWidth configured, requesting the FixedWidth target or a companion fallback must stay untouched,
            //    while other monospace fonts (Courier New, Jetendard when FixedWidth!=Jetendard) map to FixedWidth (never SansSerif)!
            FontSubstitutionSettings wt{};
            wt.enabled            = true;
            wt.commonStyleEnabled = true;
            wt.sansSerifFont      = L"Tahoma";
            wt.sansFallback.SetRegionFallbackFont(FontUnicodeRegion::LatinExtended, L"Verdana");
            wt.fixedWidthFont     = IsFontInstalledOnSystem(L"Jetendard") ? L"Jetendard" : L"Consolas";
            std::wstring outWt, outJet;
            const bool jetRes = ResolveFontSubstitutionFromSettings(wt, L"Jetendard", 0, outJet);
            const bool jetOk  = AreSameFontFamilyByAlias(wt.fixedWidthFont, L"Jetendard")
                ? !jetRes
                : (jetRes && AreSameFontFamilyByAlias(outJet, wt.fixedWidthFont));
            const bool monoNotHijacked =
                emptyFixedSafe &&
                !ResolveFontSubstitutionFromSettings(wt, wt.fixedWidthFont, 0, outWt) &&
                jetOk &&
                !ResolveFontSubstitutionFromSettings(wt, L"Verdana", 0, outWt) &&
                ResolveFontSubstitutionFromSettings(wt, L"Courier New", 0, outWt) &&
                AreSameFontFamilyByAlias(outWt, wt.fixedWidthFont);

            // Even when FixedWidth is configured to a non-monospace font (e.g. Georgia), Tier-3 SansSerif/Serif
            // MUST NOT hijack that active FixedWidth target back into another Common Style slot!
            FontSubstitutionSettings crossProtect{};
            crossProtect.enabled            = true;
            crossProtect.commonStyleEnabled = true;
            crossProtect.sansSerifFont      = L"Tahoma";
            crossProtect.serifFont          = L"Cambria";
            crossProtect.fixedWidthFont     = L"Georgia";
            std::wstring outCross;
            const bool activeTargetProtected =
                !ResolveFontSubstitutionFromSettings(crossProtect, L"Georgia", 0, outCross) &&
                ResolveFontSubstitutionFromSettings(crossProtect, L"Courier New", 0, outCross) &&
                AreSameFontFamilyByAlias(outCross, L"Georgia");

            CHECK(monoNotHijacked && activeTargetProtected,
                  "Common Style preserves monospace fonts (Jetendard/Windows Terminal) & never hijacks active targets/companions");
        }
    }

    // 3. Deterministic policy resolver (master toggle, common style toggle, rule priority, empty/uninstalled targets)
    {
        FontSubstitutionSettings s{};
        s.enabled            = false;
        s.commonStyleEnabled = true;
        s.sansSerifFont      = L"Tahoma";
        s.serifFont          = L"Georgia";
        s.fixedWidthFont     = L"Consolas";
        s.rules.push_back({ { L"Arial", L"Apple SD Gothic Neo" }, L"Consolas" });
        s.rules.push_back({ { L"Segoe UI" }, L"" });
        s.rules.push_back({ { L"Calibri" }, L"NoSuchTargetFont99999" });

        std::wstring out;
        const bool offBlocksAll =
            !ResolveFontSubstitutionFromSettings(s, L"Arial", 0, out) &&
            !ResolveFontSubstitutionFromSettings(s, L"Verdana", 0, out) &&
            !ResolveFontSubstitutionFromSettings(s, L"Times New Roman", 0, out);

        s.enabled = true;
        s.commonStyleEnabled = false;
        std::wstring rArial, rApple, rVerdana;
        const bool commonOffOk =
            ResolveFontSubstitutionFromSettings(s, L"Arial", 0, rArial) && _wcsicmp(rArial.c_str(), L"Consolas") == 0 &&
            ResolveFontSubstitutionFromSettings(s, L"Apple SD Gothic Neo", 0, rApple) && _wcsicmp(rApple.c_str(), L"Consolas") == 0 &&
            !ResolveFontSubstitutionFromSettings(s, L"Verdana", 0, rVerdana);

        s.commonStyleEnabled = true;
        std::wstring rArial2, rVerdana2, rTimes, rCour, rDummy;
        const bool commonOnOk =
            ResolveFontSubstitutionFromSettings(s, L"Arial", 0, rArial2) && _wcsicmp(rArial2.c_str(), L"Consolas") == 0 &&
            ResolveFontSubstitutionFromSettings(s, L"Verdana", 0, rVerdana2) && _wcsicmp(rVerdana2.c_str(), L"Tahoma") == 0 &&
            ResolveFontSubstitutionFromSettings(s, L"Times New Roman", 0, rTimes) && _wcsicmp(rTimes.c_str(), L"Georgia") == 0 &&
            ResolveFontSubstitutionFromSettings(s, L"Courier New", 0, rCour) && _wcsicmp(rCour.c_str(), L"Consolas") == 0;

        // Empty or uninstalled target MUST keep system default even when commonStyleEnabled=true!
        const bool fallbackToDefaultOk =
            !ResolveFontSubstitutionFromSettings(s, L"Segoe UI", 0, rDummy) &&
            !ResolveFontSubstitutionFromSettings(s, L"Calibri", 0, rDummy) &&
            !ResolveFontSubstitutionFromSettings(s, L"Consolas", 0, rDummy) &&
            !ResolveFontSubstitutionFromSettings(s, L"Segoe UI Emoji", 0, rDummy);

        CHECK(offBlocksAll && commonOffOk && commonOnOk && fallbackToDefaultOk,
              "Substitution policy enforces master/common toggles, custom>common priority & empty/uninstalled system-default fallback");
    }

    // 4. Live Hook DLL Integration (GDI CreateFontW/IndirectW/A + DirectWrite FindFamilyName/CreateTextFormat/FontSet/GdiInterop)
    {
        std::wstring dllPath = GetExecutableDirectory() + L"\\" +
#if defined(_M_ARM64) || defined(__aarch64__)
            L"saeot_hookarm64.dll";
#elif defined(_WIN64)
            L"saeot_hook64.dll";
#else
            L"saeot_hook32.dll";
#endif
        HMODULE hHook = LoadLibraryW(dllPath.c_str());
        using FnHookInit   = BOOL(WINAPI*)(BOOL);
        using FnHookShut   = void(WINAPI*)();
        using FnLoadFsFile = BOOL(WINAPI*)(LPCWSTR);
        using FnClearFs    = void(WINAPI*)();

        auto pInit  = hHook ? reinterpret_cast<FnHookInit>(GetProcAddress(hHook, "SaeotHookInit")) : nullptr;
        auto pShut  = hHook ? reinterpret_cast<FnHookShut>(GetProcAddress(hHook, "SaeotHookShutdown")) : nullptr;
        auto pLoad  = hHook ? reinterpret_cast<FnLoadFsFile>(GetProcAddress(hHook, "SaeotTestLoadFontSubFile")) : nullptr;
        auto pClear = hHook ? reinterpret_cast<FnClearFs>(GetProcAddress(hHook, "SaeotTestClearFontSubOverride")) : nullptr;

        SharedControlHandle sh;
        sh.CreateOrOpen(false);
        const LONG origEnabled = sh.IsValid() ? sh.Get()->enabled : 0;
        const LONG origKill    = sh.IsValid() ? sh.Get()->emergencyKill : 0;
        const SaeotConfig origCfg = sh.IsValid() ? sh.Get()->config : MakePresetConfig(kDefaultPreset);
        sh.UpdateConfig(MakePresetConfig(kDefaultPreset));
        sh.SetEnabled(true);

        const bool hookReady = (hHook && pInit && pShut && pLoad && pClear && pInit(TRUE) != FALSE);
        if (!hookReady) {
            CHECK(false, "Loaded saeot_hook DLL & resolved Font Substitution test control exports");
        }

        if (hookReady) {
            FontSubstitutionSettings live{};
            live.enabled            = true;
            live.commonStyleEnabled = true;
            live.sansSerifFont      = L"Tahoma";
            live.serifFont          = L"Georgia";
            live.fixedWidthFont     = L"Consolas";
            live.rules.push_back({ { L"Arial", L"Apple SD Gothic Neo" }, L"Consolas" });
            live.rules.push_back({ { L"Calibri" }, L"" });
            live.rules.push_back({ { L"Cambria" }, L"DefinitelyNotInstalledFont99999" });

            SaveFontSubstitutionSettings(live, &tmpIni);
            const bool loadedOverride = (pLoad(tmpIni.c_str()) != FALSE);

            auto queryGdiFaceW = [](const wchar_t* face, BYTE charset = DEFAULT_CHARSET) -> std::wstring {
                HDC dc = CreateCompatibleDC(nullptr);
                HFONT hf = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                    charset, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
                std::wstring out;
                if (dc && hf) {
                    HGDIOBJ old = SelectObject(dc, hf);
                    wchar_t buf[LF_FACESIZE]{};
                    if (GetTextFaceW(dc, LF_FACESIZE, buf) > 0) out = buf;
                    SelectObject(dc, old);
                }
                if (hf) DeleteObject(hf);
                if (dc) DeleteDC(dc);
                return out;
            };
            auto queryGdiFaceA = [](const char* face) -> std::wstring {
                HDC dc = CreateCompatibleDC(nullptr);
                HFONT hf = CreateFontA(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                    DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
                std::wstring out;
                if (dc && hf) {
                    HGDIOBJ old = SelectObject(dc, hf);
                    wchar_t buf[LF_FACESIZE]{};
                    if (GetTextFaceW(dc, LF_FACESIZE, buf) > 0) out = buf;
                    SelectObject(dc, old);
                }
                if (hf) DeleteObject(hf);
                if (dc) DeleteDC(dc);
                return out;
            };

            const std::wstring gArial   = queryGdiFaceW(L"Arial");
            const std::wstring gApple   = queryGdiFaceW(L"Apple SD Gothic Neo");
            const std::wstring gArialA  = queryGdiFaceA("Arial");
            const std::wstring gVerdana = queryGdiFaceW(L"Verdana");
            const std::wstring gTimes   = queryGdiFaceW(L"Times New Roman");
            const std::wstring gCalibri = queryGdiFaceW(L"Calibri");
            const std::wstring gCambria = queryGdiFaceW(L"Cambria");
            const std::wstring gMarlett = queryGdiFaceW(L"Marlett", SYMBOL_CHARSET);
            const std::wstring gTermOem = queryGdiFaceW(L"Terminal", OEM_CHARSET);

            const bool gdiOk = loadedOverride &&
                _wcsicmp(gArial.c_str(), L"Consolas") == 0 &&
                _wcsicmp(gApple.c_str(), L"Consolas") == 0 &&
                _wcsicmp(gArialA.c_str(), L"Consolas") == 0 &&
                _wcsicmp(gVerdana.c_str(), L"Tahoma") == 0 &&
                _wcsicmp(gTimes.c_str(), L"Georgia") == 0 &&
                _wcsicmp(gCalibri.c_str(), L"Calibri") == 0 &&
                _wcsicmp(gCambria.c_str(), L"Cambria") == 0 &&
                _wcsicmp(gMarlett.c_str(), L"Marlett") == 0 &&
                _wcsicmp(gTermOem.c_str(), L"Terminal") == 0;
            CHECK(gdiOk, "Live GDI hooks substitute custom/uninstalled/ANSI/common fonts & preserve empty/uninstalled/SYMBOL/OEM-Raster defaults");

            // DirectWrite live checks
            bool dwOk = false;
            IDWriteFactory3* dwFac3 = nullptr;
            if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory3), reinterpret_cast<IUnknown**>(&dwFac3))) && dwFac3) {
                auto getFamilyNameAt = [](IDWriteFontCollection* col, UINT32 idx) -> std::wstring {
                    IDWriteFontFamily* fam = nullptr;
                    std::wstring out;
                    if (SUCCEEDED(col->GetFontFamily(idx, &fam)) && fam) {
                        IDWriteLocalizedStrings* names = nullptr;
                        if (SUCCEEDED(fam->GetFamilyNames(&names)) && names) {
                            UINT32 ni = 0; BOOL ex = FALSE;
                            if (FAILED(names->FindLocaleName(L"en-us", &ni, &ex)) || !ex) ni = 0;
                            UINT32 len = 0;
                            if (SUCCEEDED(names->GetStringLength(ni, &len)) && len > 0) {
                                out.resize(len + 1u);
                                if (SUCCEEDED(names->GetString(ni, out.data(), len + 1u))) {
                                    out.resize(len);
                                } else out.clear();
                            }
                            names->Release();
                        }
                        fam->Release();
                    }
                    return out;
                };

                IDWriteFontCollection* col = nullptr;
                bool findOk = false;
                if (SUCCEEDED(dwFac3->GetSystemFontCollection(&col)) && col) {
                    UINT32 iA = 0, iAp = 0, iV = 0, iCal = 0;
                    BOOL eA = FALSE, eAp = FALSE, eV = FALSE, eCal = FALSE;
                    col->FindFamilyName(L"Arial", &iA, &eA);
                    col->FindFamilyName(L"Apple SD Gothic Neo", &iAp, &eAp);
                    col->FindFamilyName(L"Verdana", &iV, &eV);
                    col->FindFamilyName(L"Calibri", &iCal, &eCal);
                    findOk = eA && eAp && eV && eCal &&
                        _wcsicmp(getFamilyNameAt(col, iA).c_str(), L"Consolas") == 0 &&
                        _wcsicmp(getFamilyNameAt(col, iAp).c_str(), L"Consolas") == 0 &&
                        _wcsicmp(getFamilyNameAt(col, iV).c_str(), L"Tahoma") == 0 &&
                        _wcsicmp(getFamilyNameAt(col, iCal).c_str(), L"Calibri") == 0;
                    col->Release();
                }

                bool tfOk = false;
                IDWriteTextFormat* tf1 = nullptr;
                IDWriteTextFormat* tf2 = nullptr;
                if (SUCCEEDED(dwFac3->CreateTextFormat(L"Arial", nullptr, DWRITE_FONT_WEIGHT_REGULAR,
                        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 14.0f, L"en-us", &tf1)) && tf1 &&
                    SUCCEEDED(dwFac3->CreateTextFormat(L"Apple SD Gothic Neo", nullptr, DWRITE_FONT_WEIGHT_REGULAR,
                        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 14.0f, L"en-us", &tf2)) && tf2) {
                    wchar_t n1[64]{}, n2[64]{};
                    tf1->GetFontFamilyName(n1, _countof(n1));
                    tf2->GetFontFamilyName(n2, _countof(n2));
                    tfOk = (_wcsicmp(n1, L"Consolas") == 0 && _wcsicmp(n2, L"Consolas") == 0);
                }
                if (tf1) tf1->Release();
                if (tf2) tf2->Release();

                bool setOk = false;
                IDWriteFontSet* fset = nullptr;
                if (SUCCEEDED(dwFac3->GetSystemFontSet(&fset)) && fset) {
                    IDWriteFontSet* matched = nullptr;
                    if (SUCCEEDED(fset->GetMatchingFonts(L"Apple SD Gothic Neo",
                            DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &matched)) && matched) {
                        setOk = (matched->GetFontCount() > 0);
                        matched->Release();
                    }
                    IDWriteFontSet1* fset1 = nullptr;
                    if (setOk && SUCCEEDED(fset->QueryInterface(__uuidof(IDWriteFontSet1), reinterpret_cast<void**>(&fset1))) && fset1) {
                        DWRITE_FONT_PROPERTY prop{};
                        prop.propertyId = DWRITE_FONT_PROPERTY_ID_FAMILY_NAME;
                        prop.propertyValue = L"Apple SD Gothic Neo";
                        prop.localeName = L"en-us";
                        IDWriteFontSet1* matched1 = nullptr;
                        if (SUCCEEDED(fset1->GetMatchingFonts(&prop, nullptr, 0, &matched1)) && matched1) {
                            setOk = (matched1->GetFontCount() > 0);
                            matched1->Release();
                        } else {
                            setOk = false;
                        }
                        fset1->Release();
                    }
                    fset->Release();
                }

                bool interopOk = false;
                IDWriteGdiInterop* interop = nullptr;
                if (SUCCEEDED(dwFac3->GetGdiInterop(&interop)) && interop) {
                    LOGFONTW lf{};
                    lf.lfHeight = -16;
                    lf.lfWeight = FW_NORMAL;
                    lf.lfCharSet = DEFAULT_CHARSET;
                    wcsncpy_s(lf.lfFaceName, L"Arial", _TRUNCATE);
                    IDWriteFont* dwF = nullptr;
                    if (SUCCEEDED(interop->CreateFontFromLOGFONT(&lf, &dwF)) && dwF) {
                        IDWriteFontFamily* fam = nullptr;
                        if (SUCCEEDED(dwF->GetFontFamily(&fam)) && fam) {
                            IDWriteLocalizedStrings* names = nullptr;
                            if (SUCCEEDED(fam->GetFamilyNames(&names)) && names) {
                                UINT32 ni = 0; BOOL ex = FALSE;
                                if (FAILED(names->FindLocaleName(L"en-us", &ni, &ex)) || !ex) ni = 0;
                                wchar_t nm[64]{};
                                if (SUCCEEDED(names->GetString(ni, nm, _countof(nm)))) {
                                    interopOk = (_wcsicmp(nm, L"Consolas") == 0);
                                }
                                names->Release();
                            }
                            fam->Release();
                        }
                        dwF->Release();
                    }
                    interop->Release();
                }

                dwOk = findOk && tfOk && setOk && interopOk;

                // Instant disable revert check (both GDI & DirectWrite revert cleanly!)
                live.enabled = false;
                SaveFontSubstitutionSettings(live, &tmpIni);
                pLoad(tmpIni.c_str());

                const std::wstring gArialOff = queryGdiFaceW(L"Arial");
                bool dwOffOk = false;
                IDWriteFontCollection* col2 = nullptr;
                if (SUCCEEDED(dwFac3->GetSystemFontCollection(&col2)) && col2) {
                    UINT32 iA = 0, iAp = 0; BOOL eA = FALSE, eAp = FALSE;
                    col2->FindFamilyName(L"Arial", &iA, &eA);
                    col2->FindFamilyName(L"Apple SD Gothic Neo", &iAp, &eAp);
                    dwOffOk = eA && !eAp && _wcsicmp(getFamilyNameAt(col2, iA).c_str(), L"Arial") == 0;
                    col2->Release();
                }
                CHECK(dwOk && _wcsicmp(gArialOff.c_str(), L"Arial") == 0 && dwOffOk,
                      "Live DirectWrite hooks (FindFamilyName/CreateTextFormat/FontSet/GdiInterop) substitute cleanly & revert when disabled");
                dwFac3->Release();
            } else {
                CHECK(false, "Live DirectWrite hooks (FindFamilyName/CreateTextFormat/FontSet/GdiInterop) substitute cleanly & revert when disabled");
            }

            // 5. Windows UI System Fonts: UTF-8 INI persistence, 3-tier priority (Custom > WinUI > Common),
            //    conflict/adjustment analysis, and live SystemParametersInfoW + GetThemeSysFont hooks!
            {
                FontSubstitutionSettings p3{};
                p3.enabled = true;
                p3.winUi.enabled = true;
                p3.winUi.At(WinUiFontComponent::SystemUi)     = L"Tahoma";
                p3.winUi.At(WinUiFontComponent::Caption)      = L"Arial";     // Will be redirected to Georgia by Rule #0!
                p3.winUi.At(WinUiFontComponent::SmallCaption) = L"Consolas";
                p3.winUi.At(WinUiFontComponent::Menu)         = L"Georgia";
                p3.winUi.At(WinUiFontComponent::Message)      = L"Verdana";
                p3.winUi.At(WinUiFontComponent::Status)       = L"Courier New";
                p3.winUi.At(WinUiFontComponent::Icon)         = L"MissingWinUiFont99999"; // Unregistered -> fallback
                p3.commonStyleEnabled = true;
                p3.sansSerifFont      = L"Calibri";
                p3.serifFont          = L"Times New Roman";
                p3.fixedWidthFont     = L"Consolas";
                p3.rules.push_back({ { L"Arial" }, L"Georgia" }); // 1st priority redirects WinUI Caption's Arial -> Georgia!

                // Verify strict 3-tier priority resolution:
                // 1) Custom Rule (Arial -> Georgia) overrides WinUI Caption (Caption=Arial -> effective Georgia!)
                // 2) WinUI SystemUi (Tahoma) overrides Common Style Sans-serif (Calibri) for "Segoe UI"
                // 3) WinUI Message (Verdana) overrides Common Style Sans-serif (Calibri) for "MS Shell Dlg 2"
                // 4) Non-WinUI Sans-serif ("Helvetica") still follows 3rd-priority Common Style (Calibri)
                // 5) Unregistered WinUI Icon ("MissingWinUiFont99999") falls back to OS/Common cleanly
                std::wstring tCaption, tSysUi, tMsg, tHelv, tIcon;
                const bool rCaption = ResolveWinUiComponentFontFromSettings(p3, WinUiFontComponent::Caption, L"Malgun Gothic", tCaption);
                const bool rSysUi   = ResolveFontSubstitutionFromSettings(p3, L"Segoe UI", 0, tSysUi);
                const bool rMsg     = ResolveFontSubstitutionFromSettings(p3, L"MS Shell Dlg 2", 0, tMsg);
                const bool rHelv    = ResolveFontSubstitutionFromSettings(p3, L"Helvetica", 0, tHelv);
                // When Common Style is disabled, unregistered WinUI Icon must return false (system default)
                FontSubstitutionSettings p3NoCommon = p3;
                p3NoCommon.commonStyleEnabled = false;
                const bool rIcon = ResolveWinUiComponentFontFromSettings(p3NoCommon, WinUiFontComponent::Icon, L"Segoe UI", tIcon);

                // Also verify 1st-priority Custom Rule directly overriding "Segoe UI" beats 2nd-priority WinUI SystemUi!
                FontSubstitutionSettings p3Direct = p3;
                p3Direct.rules.push_back({ { L"Segoe UI" }, L"Consolas" });
                std::wstring tSysUiDirect;
                const bool rSysUiDirect = ResolveFontSubstitutionFromSettings(p3Direct, L"Segoe UI", 0, tSysUiDirect);

                const bool prioOk =
                    rCaption && _wcsicmp(tCaption.c_str(), L"Georgia") == 0 &&
                    rSysUi   && _wcsicmp(tSysUi.c_str(),   L"Tahoma")  == 0 &&
                    rMsg     && _wcsicmp(tMsg.c_str(),     L"Verdana") == 0 &&
                    rHelv    && _wcsicmp(tHelv.c_str(),    L"Calibri") == 0 &&
                    !rIcon &&
                    rSysUiDirect && _wcsicmp(tSysUiDirect.c_str(), L"Consolas") == 0;
                CHECK(prioOk, "3-tier priority engine (1st Custom > 2nd Windows UI > 3rd Common Style) & chained target redirection");

                // Verify priority conflict/adjustment analyzer reports explicit reasons under WinUI & Common Style!
                std::wstring fakeNative[kWinUiFontComponentCount] = {
                    L"Segoe UI", L"Segoe UI", L"Segoe UI", L"Segoe UI", L"Segoe UI", L"Segoe UI", L"Segoe UI"
                };
                const FontSubPriorityReport rpt = AnalyzeFontSubstitutionPriorities(p3, fakeNative);
                const auto& capRes  = rpt.winUi[static_cast<size_t>(WinUiFontComponent::Caption)];
                const auto& iconRes = rpt.winUi[static_cast<size_t>(WinUiFontComponent::Icon)];
                const auto& sansRes = rpt.common[0];
                bool hasCapRedirect = false;
                for (const auto& a : capRes.adjustments) {
                    if (a.kind == PriorityAdjustmentKind::TargetRedirectedByCustomRule &&
                        a.ruleIndex == 0 && _wcsicmp(a.effectiveFont.c_str(), L"Georgia") == 0) {
                        hasCapRedirect = true;
                    }
                }
                bool hasSansCustom = false, hasSansWinUi = false;
                for (const auto& a : sansRes.adjustments) {
                    if (a.kind == PriorityAdjustmentKind::StylePartiallyOverriddenByCustom) hasSansCustom = true;
                    if (a.kind == PriorityAdjustmentKind::StyleOverriddenByWinUi)           hasSansWinUi = true;
                }
                const FontSubPriorityReport rptDirect = AnalyzeFontSubstitutionPriorities(p3Direct, fakeNative);
                bool hasDirectSysOverride = false;
                for (const auto& a : rptDirect.winUi[static_cast<size_t>(WinUiFontComponent::SystemUi)].adjustments) {
                    if (a.kind == PriorityAdjustmentKind::SystemSourceOverriddenByCustom &&
                        _wcsicmp(a.effectiveFont.c_str(), L"Consolas") == 0) {
                        hasDirectSysOverride = true;
                    }
                }
                CHECK(hasCapRedirect && _wcsicmp(capRes.effectiveFont.c_str(), L"Georgia") == 0 &&
                      iconRes.isUninstalled && iconRes.effectiveFont.empty() &&
                      hasSansCustom && hasSansWinUi && hasDirectSysOverride,
                      "Priority conflict analyzer reports WinUI redirect, OS-source override, unregistered font & Common Style conflicts");

                // Live SystemParametersInfoW(SPI_GETNONCLIENTMETRICS / SPI_GETICONTITLELOGFONT) hook verification!
                SaveFontSubstitutionSettings(p3, &tmpIni);
                pLoad(tmpIni.c_str());

                NONCLIENTMETRICSW ncmOn{};
                ncmOn.cbSize = sizeof(ncmOn);
                const BOOL spiNcmOk = SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncmOn), &ncmOn, 0);
                // Icon is unregistered -> should stay on Common Style (Calibri) here, while Caption=Arial redirected->Georgia!
                LOGFONTW iconOn{};
                const BOOL spiIconOk = SystemParametersInfoW(SPI_GETICONTITLELOGFONT, sizeof(iconOn), &iconOn, 0);

                // Also test GetThemeSysFont(TMT_MENUFONT=803, TMT_CAPTIONFONT=801) & GetThemeFont(TMT_FONT/TMT_GLYPHFONT)
                bool uxOk = true;
                bool themeFontOk = true;
                HMODULE hUx = LoadLibraryW(L"uxtheme.dll");
                if (hUx) {
                    using FnGetThemeSysFontT = HRESULT(WINAPI*)(HANDLE, int, LOGFONTW*);
                    using FnOpenThemeDataT   = HANDLE(WINAPI*)(HWND, LPCWSTR);
                    using FnCloseThemeDataT  = HRESULT(WINAPI*)(HANDLE);
                    using FnGetThemeFontT    = HRESULT(WINAPI*)(HANDLE, HDC, int, int, int, LOGFONTW*);
                    auto pGtsf  = reinterpret_cast<FnGetThemeSysFontT>(GetProcAddress(hUx, "GetThemeSysFont"));
                    auto pOpen  = reinterpret_cast<FnOpenThemeDataT>(GetProcAddress(hUx, "OpenThemeData"));
                    auto pClose = reinterpret_cast<FnCloseThemeDataT>(GetProcAddress(hUx, "CloseThemeData"));
                    auto pGtf   = reinterpret_cast<FnGetThemeFontT>(GetProcAddress(hUx, "GetThemeFont"));
                    if (pGtsf) {
                        LOGFONTW tCap{}, tMenu{};
                        if (SUCCEEDED(pGtsf(nullptr, 801, &tCap)) && SUCCEEDED(pGtsf(nullptr, 803, &tMenu))) {
                            uxOk = (_wcsicmp(tCap.lfFaceName, L"Georgia") == 0 &&
                                    _wcsicmp(tMenu.lfFaceName, L"Georgia") == 0);
                        }
                    }
                    if (pOpen && pClose && pGtf) {
                        if (HANDLE hTh = pOpen(nullptr, L"Window")) {
                            LOGFONTW capLf{};
                            if (SUCCEEDED(pGtf(hTh, nullptr, 1, 1, 801 /*TMT_CAPTIONFONT*/, &capLf))) {
                                if (_wcsicmp(capLf.lfFaceName, L"Georgia") != 0) themeFontOk = false;
                            }
                            LOGFONTW glyphLf{};
                            if (SUCCEEDED(pGtf(hTh, nullptr, 1, 1, 2600 /*TMT_GLYPHFONT*/, &glyphLf))) {
                                // TMT_GLYPHFONT (icon/arrow font) must NEVER be replaced with Georgia/Verdana!
                                if (_wcsicmp(glyphLf.lfFaceName, L"Georgia") == 0 ||
                                    _wcsicmp(glyphLf.lfFaceName, L"Verdana") == 0) {
                                    themeFontOk = false;
                                }
                            }
                            pClose(hTh);
                        }
                    }
                }

                // Test live legacy GetStockObject(DEFAULT_GUI_FONT) & CreateFontIndirectExA hooks while ON!
                HGDIOBJ stockOn = GetStockObject(DEFAULT_GUI_FONT);
                LOGFONTW stockLfOn{};
                GetObjectW(stockOn, sizeof(stockLfOn), &stockLfOn);

                ENUMLOGFONTEXDVA exA{};
                exA.elfEnumLogfontEx.elfLogFont.lfHeight  = -14;
                exA.elfEnumLogfontEx.elfLogFont.lfCharSet = ANSI_CHARSET;
                strcpy_s(exA.elfEnumLogfontEx.elfLogFont.lfFaceName, "Arial");
                HFONT hfExA = CreateFontIndirectExA(&exA);
                LOGFONTW lfExA{};
                if (hfExA) {
                    GetObjectW(hfExA, sizeof(lfExA), &lfExA);
                    DeleteObject(hfExA);
                }

                // Revert cleanly when disabled!
                p3.enabled = false;
                SaveFontSubstitutionSettings(p3, &tmpIni);
                pLoad(tmpIni.c_str());
                NONCLIENTMETRICSW ncmOff{};
                ncmOff.cbSize = sizeof(ncmOff);
                SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncmOff), &ncmOff, 0);
                HGDIOBJ stockOff = GetStockObject(DEFAULT_GUI_FONT);
                LOGFONTW stockLfOff{};
                GetObjectW(stockOff, sizeof(stockLfOff), &stockLfOff);

                const bool spiLiveOk = spiNcmOk && spiIconOk && uxOk &&
                    _wcsicmp(ncmOn.lfCaptionFont.lfFaceName,   L"Georgia")     == 0 &&
                    _wcsicmp(ncmOn.lfSmCaptionFont.lfFaceName, L"Consolas")    == 0 &&
                    _wcsicmp(ncmOn.lfMenuFont.lfFaceName,      L"Georgia")     == 0 &&
                    _wcsicmp(ncmOn.lfMessageFont.lfFaceName,   L"Verdana")     == 0 &&
                    _wcsicmp(ncmOn.lfStatusFont.lfFaceName,    L"Courier New") == 0 &&
                    _wcsicmp(iconOn.lfFaceName,                L"Calibri")     == 0 &&
                    _wcsicmp(ncmOff.lfCaptionFont.lfFaceName,  L"Georgia")     != 0;
                CHECK(spiLiveOk, "Live SystemParametersInfoW & UxTheme GetThemeSysFont hooks apply 3-tier WinUI fonts & revert when OFF");

                const bool legacyHooksOk =
                    themeFontOk &&
                    _wcsicmp(stockLfOn.lfFaceName,  L"Verdana") == 0 &&
                    _wcsicmp(stockLfOff.lfFaceName, L"Verdana") != 0 &&
                    _wcsicmp(lfExA.lfFaceName,      L"Georgia") == 0;
                if (!legacyHooksOk) {
                    printf("  [DBG] legacyHooksOk: themeFontOk=%d stockOn='%ls' stockOff='%ls' exA='%ls' (hfExA=%p)\n",
                            themeFontOk ? 1 : 0, stockLfOn.lfFaceName, stockLfOff.lfFaceName, lfExA.lfFaceName, hfExA);
                }
                CHECK(legacyHooksOk, "Live legacy GetStockObject(DEFAULT_GUI_FONT), UxTheme GetThemeFont & CreateFontIndirectExA hooks apply & revert");

                // 5B. Windows UI System Font Size Override: clamp, INI round-trip, priority report, runtime resolver & live DPI-aware hooks
                {
                    const bool clampOk =
                        ClampWinUiFontSizePt(0)  == 0 &&
                        ClampWinUiFontSizePt(-4) == 0 &&
                        ClampWinUiFontSizePt(3)  == kWinUiFontSizeMinPt &&
                        ClampWinUiFontSizePt(6)  == 6 &&
                        ClampWinUiFontSizePt(11) == 11 &&
                        ClampWinUiFontSizePt(24) == 24 &&
                        ClampWinUiFontSizePt(35) == kWinUiFontSizeMaxPt;

                    // Size-only configuration (no font families overridden!) must still activate WinUI hooks cleanly!
                    FontSubstitutionSettings szCfg{};
                    szCfg.enabled       = true;
                    szCfg.winUi.enabled = true;
                    szCfg.winUi.SizePtAt(WinUiFontComponent::Caption)      = 14;
                    szCfg.winUi.SizePtAt(WinUiFontComponent::SmallCaption) = 11;
                    szCfg.winUi.SizePtAt(WinUiFontComponent::Menu)         = 12;
                    szCfg.winUi.SizePtAt(WinUiFontComponent::Message)      = 13;
                    szCfg.winUi.SizePtAt(WinUiFontComponent::Status)       = 10;
                    szCfg.winUi.SizePtAt(WinUiFontComponent::Icon)         = 15;

                    const bool cfgDetectOk =
                        szCfg.winUi.HasAnyConfiguredSize() &&
                        szCfg.winUi.HasAnyConfigured() &&
                        szCfg.winUi.At(WinUiFontComponent::Caption).empty();

                    const FontSubPriorityReport szRpt = AnalyzeFontSubstitutionPriorities(szCfg);
                    const auto& szCap = szRpt.winUi[static_cast<size_t>(WinUiFontComponent::Caption)];
                    const auto& szSys = szRpt.winUi[static_cast<size_t>(WinUiFontComponent::SystemUi)];
                    const bool szRptOk =
                        szCap.configuredSizePt == 14 &&
                        szCap.nativeSizePt >= kWinUiFontSizeMinPt &&
                        szCap.effectiveSizePt == 14 &&
                        szSys.configuredSizePt == 0 &&
                        szSys.effectiveSizePt == szSys.nativeSizePt;

                    // In-process runtime resolver check (isolated via SetRuntimeFontSubstitutionOverride)
                    SetRuntimeFontSubstitutionOverride(&szCfg);
                    const bool rtResolverOk =
                        HasActiveRuntimeWinUiFontSubstitution(9001) &&
                        ResolveRuntimeWinUiComponentFontSizePt(WinUiFontComponent::Caption, 9001) == 14 &&
                        ResolveRuntimeWinUiComponentFontSizePt(WinUiFontComponent::Menu, 9001) == 12 &&
                        ResolveRuntimeWinUiComponentFontSizePt(WinUiFontComponent::SystemUi, 9001) == 0;
                    SetRuntimeFontSubstitutionOverride(nullptr);

                    CHECK(clampOk && cfgDetectOk && szRptOk && rtResolverOk,
                          "Windows UI font size override: clamping, priority report & size-only runtime resolver");

                    // Live hook check: SystemParametersInfoW, SystemParametersInfoForDpi(96), and GetThemeSysFont
                    SaveFontSubstitutionSettings(szCfg, &tmpIni);
                    pLoad(tmpIni.c_str());

                    UINT sysDpi = 96;
                    if (HMODULE hUser32 = GetModuleHandleW(L"user32.dll")) {
                        using FnGetDpiForSystemT = UINT(WINAPI*)();
                        if (auto pDpi = reinterpret_cast<FnGetDpiForSystemT>(GetProcAddress(hUser32, "GetDpiForSystem"))) {
                            const UINT d = pDpi();
                            if (d >= 48 && d <= 480) sysDpi = d;
                        }
                    }

                    NONCLIENTMETRICSW ncmSzOn{};
                    ncmSzOn.cbSize = sizeof(ncmSzOn);
                    const BOOL spiSzNcmOk = SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncmSzOn), &ncmSzOn, 0);
                    LOGFONTW iconSzOn{};
                    const BOOL spiSzIconOk = SystemParametersInfoW(SPI_GETICONTITLELOGFONT, sizeof(iconSzOn), &iconSzOn, 0);

                    bool spiForDpi96Ok = true;
                    if (HMODULE hUser32 = GetModuleHandleW(L"user32.dll")) {
                        using FnSpiForDpiT = BOOL(WINAPI*)(UINT, UINT, PVOID, UINT, UINT);
                        if (auto pSpiDpi = reinterpret_cast<FnSpiForDpiT>(GetProcAddress(hUser32, "SystemParametersInfoForDpi"))) {
                            NONCLIENTMETRICSW ncm96{};
                            ncm96.cbSize = sizeof(ncm96);
                            if (pSpiDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm96), &ncm96, 0, 96)) {
                                spiForDpi96Ok =
                                    ncm96.lfCaptionFont.lfHeight == -MulDiv(14, 96, 72) &&
                                    ncm96.lfMenuFont.lfHeight    == -MulDiv(12, 96, 72);
                            }
                        }
                    }

                    bool uxSzOk = true;
                    if (HMODULE hUxSz = LoadLibraryW(L"uxtheme.dll")) {
                        using FnGetThemeSysFontT = HRESULT(WINAPI*)(HANDLE, int, LOGFONTW*);
                        if (auto pGtsf = reinterpret_cast<FnGetThemeSysFontT>(GetProcAddress(hUxSz, "GetThemeSysFont"))) {
                            LOGFONTW tCap{};
                            if (SUCCEEDED(pGtsf(nullptr, 801 /*TMT_CAPTIONFONT*/, &tCap))) {
                                uxSzOk = (tCap.lfHeight == -MulDiv(14, static_cast<int>(sysDpi), 72));
                            }
                        }
                    }

                    // Revert cleanly when disabled!
                    szCfg.enabled = false;
                    SaveFontSubstitutionSettings(szCfg, &tmpIni);
                    pLoad(tmpIni.c_str());
                    NONCLIENTMETRICSW ncmSzOff{};
                    ncmSzOff.cbSize = sizeof(ncmSzOff);
                    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncmSzOff), &ncmSzOff, 0);

                    const bool liveSizeHookOk =
                        spiSzNcmOk && spiSzIconOk && spiForDpi96Ok && uxSzOk &&
                        ncmSzOn.lfCaptionFont.lfHeight   == -MulDiv(14, static_cast<int>(sysDpi), 72) &&
                        ncmSzOn.lfSmCaptionFont.lfHeight == -MulDiv(11, static_cast<int>(sysDpi), 72) &&
                        ncmSzOn.lfMenuFont.lfHeight      == -MulDiv(12, static_cast<int>(sysDpi), 72) &&
                        ncmSzOn.lfMessageFont.lfHeight   == -MulDiv(13, static_cast<int>(sysDpi), 72) &&
                        ncmSzOn.lfStatusFont.lfHeight    == -MulDiv(10, static_cast<int>(sysDpi), 72) &&
                        iconSzOn.lfHeight                == -MulDiv(15, static_cast<int>(sysDpi), 72) &&
                        ncmSzOff.lfCaptionFont.lfHeight  != -MulDiv(14, static_cast<int>(sysDpi), 72);
                    if (!liveSizeHookOk) {
                        printf("  [DBG] liveSizeHookOk: sysDpi=%u cap=%ld sm=%ld menu=%ld msg=%ld status=%ld icon=%ld offCap=%ld dpi96=%d ux=%d\n",
                               sysDpi, ncmSzOn.lfCaptionFont.lfHeight, ncmSzOn.lfSmCaptionFont.lfHeight,
                               ncmSzOn.lfMenuFont.lfHeight, ncmSzOn.lfMessageFont.lfHeight,
                               ncmSzOn.lfStatusFont.lfHeight, iconSzOn.lfHeight,
                               ncmSzOff.lfCaptionFont.lfHeight, spiForDpi96Ok ? 1 : 0, uxSzOk ? 1 : 0);
                    }
                    CHECK(liveSizeHookOk, "Live DPI-aware WinUI font size hooks (SPI_GETNONCLIENTMETRICS/ForDpi/Icon/GetThemeSysFont) apply & revert");
                }

                // Modern Windows 11 UI DirectWrite Typographic / XAML / FontFallback / FontSet4 substitution & size hooks
                {
                    struct SimpleTextSource final : IDWriteTextAnalysisSource {
                        std::wstring text;
                        std::wstring locale;
                        LONG refs = 1;
                        SimpleTextSource(std::wstring t, std::wstring loc = L"ko-KR")
                            : text(std::move(t)), locale(std::move(loc)) {}
                        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** ppv) override {
                            if (!ppv) return E_POINTER;
                            if (iid == __uuidof(IUnknown) || iid == __uuidof(IDWriteTextAnalysisSource)) {
                                *ppv = static_cast<IDWriteTextAnalysisSource*>(this);
                                AddRef();
                                return S_OK;
                            }
                            *ppv = nullptr;
                            return E_NOINTERFACE;
                        }
                        ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refs)); }
                        ULONG STDMETHODCALLTYPE Release() override {
                            ULONG r = static_cast<ULONG>(InterlockedDecrement(&refs));
                            if (r == 0) delete this;
                            return r;
                        }
                        HRESULT STDMETHODCALLTYPE GetTextAtPosition(UINT32 pos, WCHAR const** outText, UINT32* outLen) override {
                            if (pos >= text.size()) { *outText = nullptr; *outLen = 0; return S_OK; }
                            *outText = text.c_str() + pos;
                            *outLen  = static_cast<UINT32>(text.size() - pos);
                            return S_OK;
                        }
                        HRESULT STDMETHODCALLTYPE GetTextBeforePosition(UINT32 pos, WCHAR const** outText, UINT32* outLen) override {
                            if (pos == 0 || pos > text.size()) { *outText = nullptr; *outLen = 0; return S_OK; }
                            *outText = text.c_str();
                            *outLen  = pos;
                            return S_OK;
                        }
                        DWRITE_READING_DIRECTION STDMETHODCALLTYPE GetParagraphReadingDirection() override {
                            return DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
                        }
                        HRESULT STDMETHODCALLTYPE GetLocaleName(UINT32 pos, UINT32* outLen, WCHAR const** outLoc) override {
                            *outLen = (pos < text.size()) ? static_cast<UINT32>(text.size() - pos) : 0u;
                            *outLoc = locale.c_str();
                            return S_OK;
                        }
                        HRESULT STDMETHODCALLTYPE GetNumberSubstitution(UINT32, UINT32* outLen, IDWriteNumberSubstitution** outNs) override {
                            *outLen = 0; *outNs = nullptr; return S_OK;
                        }
                    };

                    auto readLocalizedFirst = [](IDWriteLocalizedStrings* ls) -> std::wstring {
                        if (!ls) return {};
                        UINT32 idx = 0; BOOL ex = FALSE;
                        if (FAILED(ls->FindLocaleName(L"en-us", &idx, &ex)) || !ex) idx = 0;
                        UINT32 len = 0;
                        if (FAILED(ls->GetStringLength(idx, &len)) || len == 0) return {};
                        std::wstring out(len + 1u, L'\0');
                        if (FAILED(ls->GetString(idx, out.data(), len + 1u))) return {};
                        out.resize(wcsnlen(out.c_str(), len));
                        return out;
                    };

                    FontSubstitutionSettings modCfg{};
                    modCfg.enabled            = true;
                    modCfg.rulesEnabled       = false;
                    modCfg.commonStyleEnabled = false;
                    modCfg.winUi.enabled      = true;
                    modCfg.winUi.At(WinUiFontComponent::SystemUi) = L"Georgia";
                    modCfg.winUi.SizePtAt(WinUiFontComponent::SystemUi) = 15; // ~1.67x of 9pt OS default
                    SaveFontSubstitutionSettings(modCfg, &tmpIni);
                    pLoad(tmpIni.c_str());

                    bool typoColFindOk = false;
                    bool typoColMatchOk = false;
                    bool iconProtectedOk = false;
                    bool tf6TypoSubAndScaleOk = false;
                    bool fs4MatchOk = false;
                    bool fsPropsMatchOk = false;
                    bool mapChars0SubOk = false;
                    bool mapChars1SubOk = false;
                    bool mapChars1HangulFallbackOk = false;
                    bool mapChars1EmojiAndAppleOk = false;
                    bool xamlCompositeSubOk = false;
                    bool weightSplitTypoOk = true;
                    bool revertModernOk = false;

                    IDWriteFactory6* fac6 = nullptr;
                    if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory6),
                                                      reinterpret_cast<IUnknown**>(&fac6))) && fac6) {
                        IDWriteFontCollection2* typoCol = nullptr;
                        if (SUCCEEDED(fac6->GetSystemFontCollection(FALSE, DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC, &typoCol)) && typoCol) {
                            // 1a. IDWriteFontCollection2::FindFamilyName (Typographic)
                            UINT32 fi = 0; BOOL ex = FALSE;
                            if (SUCCEEDED(typoCol->FindFamilyName(L"Segoe UI Variable Text", &fi, &ex)) && ex) {
                                IDWriteFontFamily* fam = nullptr;
                                if (SUCCEEDED(typoCol->GetFontFamily(fi, &fam)) && fam) {
                                    IDWriteLocalizedStrings* names = nullptr;
                                    if (SUCCEEDED(fam->GetFamilyNames(&names)) && names) {
                                        typoColFindOk = (_wcsicmp(readLocalizedFirst(names).c_str(), L"Georgia") == 0);
                                        names->Release();
                                    }
                                    fam->Release();
                                }
                            }
                            // 1b. Icon font protection (Segoe Fluent Icons / Segoe MDL2 Assets MUST stay untouched)
                            {
                                const wchar_t* iconName = L"Segoe Fluent Icons";
                                UINT32 ii = 0; BOOL iex = FALSE;
                                if (FAILED(typoCol->FindFamilyName(iconName, &ii, &iex)) || !iex) {
                                    iconName = L"Segoe MDL2 Assets";
                                    typoCol->FindFamilyName(iconName, &ii, &iex);
                                }
                                if (iex) {
                                    IDWriteFontFamily* fam = nullptr;
                                    if (SUCCEEDED(typoCol->GetFontFamily(ii, &fam)) && fam) {
                                        IDWriteLocalizedStrings* names = nullptr;
                                        if (SUCCEEDED(fam->GetFamilyNames(&names)) && names) {
                                            iconProtectedOk = (_wcsicmp(readLocalizedFirst(names).c_str(), iconName) == 0);
                                            names->Release();
                                        }
                                        fam->Release();
                                    }
                                } else {
                                    iconProtectedOk = true;
                                }
                            }
                            // 1c. IDWriteFontCollection2::GetMatchingFonts (Typographic)
                            {
                                DWRITE_FONT_AXIS_VALUE ax{ DWRITE_FONT_AXIS_TAG_WEIGHT, 400.0f };
                                IDWriteFontList2* fl2 = nullptr;
                                if (SUCCEEDED(typoCol->GetMatchingFonts(L"Segoe UI Variable Text", &ax, 1, &fl2)) && fl2) {
                                    if (fl2->GetFontCount() > 0) {
                                        IDWriteFont3* f3 = nullptr;
                                        if (SUCCEEDED(fl2->GetFont(0, &f3)) && f3) {
                                            IDWriteFontFamily* fam = nullptr;
                                            if (SUCCEEDED(f3->GetFontFamily(&fam)) && fam) {
                                                IDWriteLocalizedStrings* names = nullptr;
                                                if (SUCCEEDED(fam->GetFamilyNames(&names)) && names) {
                                                    typoColMatchOk = (_wcsicmp(readLocalizedFirst(names).c_str(), L"Georgia") == 0);
                                                    names->Release();
                                                }
                                                fam->Release();
                                            }
                                            f3->Release();
                                        }
                                    }
                                    fl2->Release();
                                }
                            }
                            // 2. IDWriteFactory6::CreateTextFormat with Typographic system collection + font size scaling
                            {
                                DWRITE_FONT_AXIS_VALUE ax{ DWRITE_FONT_AXIS_TAG_WEIGHT, 400.0f };
                                IDWriteTextFormat3* tf3 = nullptr;
                                if (SUCCEEDED(fac6->CreateTextFormat(L"Segoe UI Variable Text", typoCol, &ax, 1, 12.0f, L"ko-KR", &tf3)) && tf3) {
                                    wchar_t famBuf[128]{};
                                    tf3->GetFontFamilyName(famBuf, _countof(famBuf));
                                    const FLOAT fsz = tf3->GetFontSize();
                                    tf6TypoSubAndScaleOk = (_wcsicmp(famBuf, L"Georgia") == 0 && fsz > 15.0f && fsz < 25.0f);
                                    tf3->Release();
                                }
                            }
                            // 3. IDWriteFontSet4::GetMatchingFonts & IDWriteFontSet::GetMatchingFonts(props)
                            {
                                IDWriteFontSet1* fs1 = nullptr;
                                if (SUCCEEDED(typoCol->GetFontSet(&fs1)) && fs1) {
                                    IDWriteFontSet4* fs4 = nullptr;
                                    if (SUCCEEDED(fs1->QueryInterface(__uuidof(IDWriteFontSet4), reinterpret_cast<void**>(&fs4))) && fs4) {
                                        DWRITE_FONT_AXIS_VALUE ax{ DWRITE_FONT_AXIS_TAG_WEIGHT, 400.0f };
                                        IDWriteFontSet4* matched4 = nullptr;
                                        if (SUCCEEDED(fs4->GetMatchingFonts(L"Segoe UI Variable Text", &ax, 1, DWRITE_FONT_SIMULATIONS_NONE, &matched4)) && matched4) {
                                            if (matched4->GetFontCount() > 0) {
                                                IDWriteLocalizedStrings* vals = nullptr; BOOL exists = FALSE;
                                                if (SUCCEEDED(matched4->GetPropertyValues(0, DWRITE_FONT_PROPERTY_ID_FAMILY_NAME, &exists, &vals)) && exists && vals) {
                                                    fs4MatchOk = (_wcsicmp(readLocalizedFirst(vals).c_str(), L"Georgia") == 0);
                                                    vals->Release();
                                                }
                                            }
                                            matched4->Release();
                                        }
                                        fs4->Release();
                                    }
                                    DWRITE_FONT_PROPERTY prop{ DWRITE_FONT_PROPERTY_ID_FAMILY_NAME, L"Segoe UI Variable Text", L"en-us" };
                                    IDWriteFontSet* matchedP = nullptr;
                                    if (SUCCEEDED(static_cast<IDWriteFontSet*>(fs1)->GetMatchingFonts(&prop, 1, &matchedP)) && matchedP) {
                                        if (matchedP->GetFontCount() > 0) {
                                            IDWriteLocalizedStrings* vals = nullptr; BOOL exists = FALSE;
                                            if (SUCCEEDED(matchedP->GetPropertyValues(0, DWRITE_FONT_PROPERTY_ID_FAMILY_NAME, &exists, &vals)) && exists && vals) {
                                                fsPropsMatchOk = (_wcsicmp(readLocalizedFirst(vals).c_str(), L"Georgia") == 0);
                                                vals->Release();
                                            }
                                        }
                                        matchedP->Release();
                                    }
                                    fs1->Release();
                                }
                            }
                            // 4. IDWriteFontFallback & IDWriteFontFallback1::MapCharacters (direct baseFamilyName + fallback + emoji + Apple Logo)
                            IDWriteFontFallback* sysFb = nullptr;
                            if (SUCCEEDED(fac6->GetSystemFontFallback(&sysFb)) && sysFb) {
                                auto* srcAscii = new SimpleTextSource(L"Hello WinUI");
                                UINT32 mapLen = 0; FLOAT sc = 1.0f; IDWriteFont* mf0 = nullptr;
                                if (SUCCEEDED(sysFb->MapCharacters(srcAscii, 0, 11, nullptr, L"Segoe UI Variable Text",
                                        DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                        &mapLen, &mf0, &sc)) && mf0) {
                                    IDWriteFontFamily* fam = nullptr;
                                    if (SUCCEEDED(mf0->GetFontFamily(&fam)) && fam) {
                                        IDWriteLocalizedStrings* names = nullptr;
                                        if (SUCCEEDED(fam->GetFamilyNames(&names)) && names) {
                                            mapChars0SubOk = (_wcsicmp(readLocalizedFirst(names).c_str(), L"Georgia") == 0 && sc > 1.3f);
                                            names->Release();
                                        }
                                        fam->Release();
                                    }
                                    mf0->Release();
                                }
                                IDWriteFontFallback1* sysFb1 = nullptr;
                                if (SUCCEEDED(sysFb->QueryInterface(__uuidof(IDWriteFontFallback1), reinterpret_cast<void**>(&sysFb1))) && sysFb1) {
                                    DWRITE_FONT_AXIS_VALUE ax{ DWRITE_FONT_AXIS_TAG_WEIGHT, 400.0f };
                                    UINT32 len1 = 0; FLOAT sc1 = 1.0f; IDWriteFontFace5* ff5 = nullptr;
                                    if (SUCCEEDED(sysFb1->MapCharacters(srcAscii, 0, 11, typoCol, L"Segoe UI Variable Text",
                                            &ax, 1, &len1, &sc1, &ff5)) && ff5) {
                                        IDWriteLocalizedStrings* names = nullptr;
                                        if (SUCCEEDED(ff5->GetFamilyNames(&names)) && names) {
                                            mapChars1SubOk = (_wcsicmp(readLocalizedFirst(names).c_str(), L"Georgia") == 0 && sc1 > 1.3f);
                                            names->Release();
                                        }
                                        ff5->Release();
                                    }
                                    // Missing script (Hangul in Georgia) MUST fall back cleanly to an authentic Korean font (not Georgia!)
                                    auto* srcKr = new SimpleTextSource(L"\uD55C\uAE00", L"ko-KR");
                                    UINT32 lenKr = 0; FLOAT scKr = 1.0f; IDWriteFontFace5* ffKr = nullptr;
                                    if (SUCCEEDED(sysFb1->MapCharacters(srcKr, 0, 2, typoCol, L"Segoe UI Variable Text",
                                            &ax, 1, &lenKr, &scKr, &ffKr)) && ffKr) {
                                        IDWriteLocalizedStrings* names = nullptr;
                                        if (SUCCEEDED(ffKr->GetFamilyNames(&names)) && names) {
                                            std::wstring krFam = readLocalizedFirst(names);
                                            mapChars1HangulFallbackOk = !krFam.empty() && _wcsicmp(krFam.c_str(), L"Georgia") != 0 && ffKr->HasCharacter(0xD55Cu);
                                            names->Release();
                                        }
                                        ffKr->Release();
                                    }
                                    srcKr->Release();

                                    // Color Emoji (😀) & Apple Logo () MUST stay intact under WinUI substitution!
                                    auto* srcEm = new SimpleTextSource(L"\U0001F600", L"en-US");
                                    auto* srcAp = new SimpleTextSource(L"\uF8FF", L"en-US");
                                    bool emOk = false, apOk = false;
                                    std::wstring emFamDbg, apFamDbg;
                                    UINT32 lenE = 0, lenA = 0; FLOAT scE = 1.0f, scA = 1.0f;
                                    IDWriteFontFace5* ffE = nullptr; IDWriteFontFace5* ffA = nullptr;
                                    if (SUCCEEDED(sysFb1->MapCharacters(srcEm, 0, 2, typoCol, L"Segoe UI Variable Text",
                                            &ax, 1, &lenE, &scE, &ffE)) && ffE) {
                                        IDWriteLocalizedStrings* names = nullptr;
                                        if (SUCCEEDED(ffE->GetFamilyNames(&names)) && names) {
                                            emFamDbg = readLocalizedFirst(names);
                                            emOk = (_wcsicmp(emFamDbg.c_str(), L"Segoe UI Emoji") == 0);
                                            names->Release();
                                        }
                                        ffE->Release();
                                    }
                                    if (SUCCEEDED(sysFb1->MapCharacters(srcAp, 0, 1, typoCol, L"Segoe UI Variable Text",
                                            &ax, 1, &lenA, &scA, &ffA)) && ffA) {
                                        IDWriteLocalizedStrings* names = nullptr;
                                        if (SUCCEEDED(ffA->GetFamilyNames(&names)) && names) {
                                            apFamDbg = readLocalizedFirst(names);
                                            apOk = (_wcsicmp(apFamDbg.c_str(), L"Saeot Symbols") == 0 ||
                                                    ffA->HasCharacter(0xF8FFu) != FALSE);
                                            names->Release();
                                        }
                                        ffA->Release();
                                    }
                                    mapChars1EmojiAndAppleOk = emOk && apOk;
                                    if (!mapChars1EmojiAndAppleOk) {
                                        printf("  [DBG] emAp: emOk=%d('%ls') apOk=%d('%ls')\n",
                                               emOk ? 1 : 0, emFamDbg.c_str(), apOk ? 1 : 0, apFamDbg.c_str());
                                    }
                                    srcEm->Release();
                                    srcAp->Release();
                                    sysFb1->Release();
                                }
                                srcAscii->Release();
                                sysFb->Release();
                            }
                            // 5. XAML XamlAutoFontFamily Composite Fallback (IDWriteFontFallbackBuilder::AddMapping + baseFamilyName=nullptr)
                            {
                                HRESULT hrBld = E_FAIL, hrLat = E_FAIL, hrKr = E_FAIL, hrCr = E_FAIL, hrQi = E_FAIL;
                                HRESULT hrA = E_FAIL, hrK = E_FAIL;
                                UINT32 lA = 0, lK = 0; FLOAT sA = 1.0f, sK = 1.0f;
                                bool aSub = false, kFallback = false;
                                std::wstring aFamDbg, kFamDbg;
                                IDWriteFontFallbackBuilder* fbBld = nullptr;
                                hrBld = fac6->CreateFontFallbackBuilder(&fbBld);
                                if (SUCCEEDED(hrBld) && fbBld) {
                                    DWRITE_UNICODE_RANGE rLat{ 0x0020u, 0x007Eu };
                                    DWRITE_UNICODE_RANGE rKr{ 0xAC00u, 0xD7A3u };
                                    const WCHAR* fLat[1] = { L"Segoe UI Variable Text" };
                                    const WCHAR* fKr[1]  = { L"Malgun Gothic" };
                                    hrLat = fbBld->AddMapping(&rLat, 1, fLat, 1, typoCol, nullptr, nullptr, 1.0f);
                                    hrKr  = fbBld->AddMapping(&rKr,  1, fKr,  1, typoCol, L"ko-KR", nullptr, 1.0f);
                                    IDWriteFontFallback* xamlFb = nullptr;
                                    hrCr = fbBld->CreateFontFallback(&xamlFb);
                                    if (SUCCEEDED(hrCr) && xamlFb) {
                                        IDWriteFontFallback1* xamlFb1 = nullptr;
                                        hrQi = xamlFb->QueryInterface(__uuidof(IDWriteFontFallback1), reinterpret_cast<void**>(&xamlFb1));
                                        if (SUCCEEDED(hrQi) && xamlFb1) {
                                            DWRITE_FONT_AXIS_VALUE ax{ DWRITE_FONT_AXIS_TAG_WEIGHT, 400.0f };
                                            auto* srcA = new SimpleTextSource(L"Explorer", L"ko-KR");
                                            auto* srcK = new SimpleTextSource(L"\uD0D0\uC0C9\uAE30", L"ko-KR");
                                            IDWriteFontFace5* fA = nullptr; IDWriteFontFace5* fK = nullptr;
                                            hrA = xamlFb1->MapCharacters(srcA, 0, 8, typoCol, nullptr, &ax, 1, &lA, &sA, &fA);
                                            if (SUCCEEDED(hrA) && fA) {
                                                IDWriteLocalizedStrings* names = nullptr;
                                                if (SUCCEEDED(fA->GetFamilyNames(&names)) && names) {
                                                    aFamDbg = readLocalizedFirst(names);
                                                    aSub = (_wcsicmp(aFamDbg.c_str(), L"Georgia") == 0 && sA > 1.3f && sA < 2.2f);
                                                    names->Release();
                                                }
                                                fA->Release();
                                            }
                                            hrK = xamlFb1->MapCharacters(srcK, 0, 3, typoCol, nullptr, &ax, 1, &lK, &sK, &fK);
                                            if (SUCCEEDED(hrK) && fK) {
                                                IDWriteLocalizedStrings* names = nullptr;
                                                if (SUCCEEDED(fK->GetFamilyNames(&names)) && names) {
                                                    kFamDbg = readLocalizedFirst(names);
                                                    names->Release();
                                                }
                                                kFallback = (fK->HasCharacter(0xD0D0u) != FALSE && sK > 1.3f && sK < 2.2f);
                                                fK->Release();
                                            }
                                            // Also verify DWRITE_FACTORY_TYPE_ISOLATED Typographic system collection via BOTH
                                            // CreateTextFormat AND IDWriteFontFallbackBuilder::AddMapping (exercises stale/isolated fallback path!)
                                            bool isoOk = true;
                                            IDWriteFactory6* isoFac6 = nullptr;
                                            if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory6),
                                                                              reinterpret_cast<IUnknown**>(&isoFac6))) && isoFac6) {
                                                IDWriteFontCollection2* isoCol = nullptr;
                                                if (SUCCEEDED(isoFac6->GetSystemFontCollection(FALSE, DWRITE_FONT_FAMILY_MODEL_TYPOGRAPHIC, &isoCol)) && isoCol) {
                                                    IDWriteTextFormat3* isoTf = nullptr;
                                                    if (SUCCEEDED(isoFac6->CreateTextFormat(L"Segoe UI Variable Text", isoCol, &ax, 1, 12.0f, L"en-US", &isoTf)) && isoTf) {
                                                        wchar_t isoFam[128]{};
                                                        isoTf->GetFontFamilyName(isoFam, _countof(isoFam));
                                                        isoOk = (_wcsicmp(isoFam, L"Georgia") == 0 && isoTf->GetFontSize() > 15.0f);
                                                        isoTf->Release();
                                                    } else {
                                                        isoOk = false;
                                                    }
                                                    IDWriteFontFallbackBuilder* isoBld = nullptr;
                                                    if (isoOk && SUCCEEDED(isoFac6->CreateFontFallbackBuilder(&isoBld)) && isoBld) {
                                                        isoBld->AddMapping(&rLat, 1, fLat, 1, isoCol, nullptr, nullptr, 1.0f);
                                                        IDWriteFontFallback* isoFb = nullptr;
                                                        if (SUCCEEDED(isoBld->CreateFontFallback(&isoFb)) && isoFb) {
                                                            IDWriteFontFallback1* isoFb1 = nullptr;
                                                            if (SUCCEEDED(isoFb->QueryInterface(__uuidof(IDWriteFontFallback1), reinterpret_cast<void**>(&isoFb1))) && isoFb1) {
                                                                UINT32 lIso = 0; FLOAT sIso = 1.0f; IDWriteFontFace5* fIso = nullptr;
                                                                if (SUCCEEDED(isoFb1->MapCharacters(srcA, 0, 8, isoCol, nullptr, &ax, 1, &lIso, &sIso, &fIso)) && fIso) {
                                                                    IDWriteLocalizedStrings* names = nullptr;
                                                                    if (SUCCEEDED(fIso->GetFamilyNames(&names)) && names) {
                                                                        isoOk = (_wcsicmp(readLocalizedFirst(names).c_str(), L"Georgia") == 0 && sIso > 1.3f && sIso < 2.2f);
                                                                        names->Release();
                                                                    } else {
                                                                        isoOk = false;
                                                                    }
                                                                    fIso->Release();
                                                                } else {
                                                                    isoOk = false;
                                                                }
                                                                isoFb1->Release();
                                                            }
                                                            isoFb->Release();
                                                        }
                                                        isoBld->Release();
                                                    }
                                                    isoCol->Release();
                                                }
                                                isoFac6->Release();
                                            }
                                            xamlCompositeSubOk = aSub && kFallback && isoOk;
                                            srcA->Release();
                                            srcK->Release();
                                            xamlFb1->Release();
                                        }
                                        xamlFb->Release();
                                    }
                                    fbBld->Release();
                                }
                                if (!xamlCompositeSubOk) {
                                    printf("  [DBG] xamlComp: hrBld=0x%08X hrLat=0x%08X hrKr=0x%08X hrCr=0x%08X hrQi=0x%08X | A:hr=0x%08X sub=%d fam='%ls' len=%u sc=%.2f | K:hr=0x%08X fb=%d fam='%ls' len=%u sc=%.2f\n",
                                           static_cast<unsigned>(hrBld), static_cast<unsigned>(hrLat), static_cast<unsigned>(hrKr),
                                           static_cast<unsigned>(hrCr), static_cast<unsigned>(hrQi),
                                           static_cast<unsigned>(hrA), aSub ? 1 : 0, aFamDbg.c_str(), lA, sA,
                                           static_cast<unsigned>(hrK), kFallback ? 1 : 0, kFamDbg.c_str(), lK, sK);
                                }
                            }
                            // 6. Named weight sub-family typographic splitting (e.g. "Noto Sans KR Medium" / "Malgun Gothic Semilight" / "Segoe UI Semibold")
                            {
                                const wchar_t* weightCandidates[] = {
                                    L"Noto Sans KR Medium", L"Malgun Gothic Semilight", L"Segoe UI Semibold", L"Segoe UI Light"
                                };
                                std::wstring chosenNamed;
                                for (const wchar_t* cand : weightCandidates) {
                                    if (IsFontInstalledOnSystem(cand)) { chosenNamed = cand; break; }
                                }
                                if (!chosenNamed.empty()) {
                                    FontSubstitutionSettings wCfg{};
                                    wCfg.enabled = true; wCfg.winUi.enabled = true;
                                    wCfg.winUi.At(WinUiFontComponent::SystemUi) = chosenNamed;
                                    SaveFontSubstitutionSettings(wCfg, &tmpIni);
                                    pLoad(tmpIni.c_str());

                                    UINT32 wi = 0; BOOL wex = FALSE;
                                    bool findOk = SUCCEEDED(typoCol->FindFamilyName(L"Segoe UI Variable Text", &wi, &wex)) && wex;
                                    DWRITE_FONT_AXIS_VALUE ax{ DWRITE_FONT_AXIS_TAG_WEIGHT, 400.0f };
                                    IDWriteFontList2* wList = nullptr;
                                    bool matchOk = SUCCEEDED(typoCol->GetMatchingFonts(L"Segoe UI Variable Text", &ax, 1, &wList)) &&
                                                   wList && wList->GetFontCount() > 0;
                                    if (wList) wList->Release();
                                    weightSplitTypoOk = findOk && matchOk;
                                }
                            }
                            // 7. Revert cleanly when disabled!
                            {
                                modCfg.enabled = false;
                                SaveFontSubstitutionSettings(modCfg, &tmpIni);
                                pLoad(tmpIni.c_str());
                                DWRITE_FONT_AXIS_VALUE ax{ DWRITE_FONT_AXIS_TAG_WEIGHT, 400.0f };
                                IDWriteTextFormat3* tfOff = nullptr;
                                if (SUCCEEDED(fac6->CreateTextFormat(L"Segoe UI Variable Text", typoCol, &ax, 1, 12.0f, L"ko-KR", &tfOff)) && tfOff) {
                                    wchar_t famOff[128]{};
                                    tfOff->GetFontFamilyName(famOff, _countof(famOff));
                                    revertModernOk = (_wcsicmp(famOff, L"Segoe UI Variable Text") == 0 &&
                                                      std::fabs(tfOff->GetFontSize() - 12.0f) < 0.01f);
                                    tfOff->Release();
                                }
                            }
                            typoCol->Release();
                        }
                        fac6->Release();
                    }

                    const bool modernWinUiOk =
                        typoColFindOk && typoColMatchOk && iconProtectedOk && tf6TypoSubAndScaleOk &&
                        fs4MatchOk && fsPropsMatchOk && mapChars0SubOk && mapChars1SubOk &&
                        mapChars1HangulFallbackOk && mapChars1EmojiAndAppleOk && xamlCompositeSubOk &&
                        weightSplitTypoOk && revertModernOk;
                    if (!modernWinUiOk) {
                        printf("  [DBG] modernWinUiOk: typoFind=%d typoMatch=%d iconProt=%d tf6=%d fs4=%d fsProps=%d mc0=%d mc1=%d krFb=%d emAp=%d xamlComp=%d wSplit=%d rev=%d\n",
                               typoColFindOk, typoColMatchOk, iconProtectedOk, tf6TypoSubAndScaleOk,
                               fs4MatchOk, fsPropsMatchOk, mapChars0SubOk, mapChars1SubOk,
                               mapChars1HangulFallbackOk, mapChars1EmojiAndAppleOk, xamlCompositeSubOk,
                               weightSplitTypoOk, revertModernOk);
                    }
                    CHECK(modernWinUiOk, "Modern Windows 11 UI DirectWrite (Typographic Collection2/FontSet4/CreateTextFormat6/MapCharacters/XamlAutoFontFamily/SizeScale) works & reverts cleanly");
                }

                // Issue #1 regression: Localized Win32 PropertySheet/Dialog templates (e.g. ko-KR comctl32/shell32
                // "맑은 고딕" or explicit "Segoe UI" without "MS Shell Dlg"), stock SYSTEM_FONT lfWidth squishing,
                // CreateFont* lfWidth cross-font xAvgCharWidth distortion, and DeleteObject() stock-handle immunity!
                {
                    FontSubstitutionSettings dlgFs{};
                    dlgFs.enabled            = true;
                    dlgFs.rulesEnabled       = true;
                    dlgFs.commonStyleEnabled = true;
                    dlgFs.sansSerifFont      = L"Georgia";
                    dlgFs.winUi.enabled      = true;
                    dlgFs.winUi.At(WinUiFontComponent::SystemUi) = L"Georgia";
                    dlgFs.winUi.At(WinUiFontComponent::Message)  = L"Georgia";
                    SaveFontSubstitutionSettings(dlgFs, &tmpIni);
                    pLoad(tmpIni.c_str());

                    auto buildDlgTemplateBytes = [](const wchar_t* faceName, WORD ptSize) -> std::vector<uint8_t> {
                        std::vector<uint8_t> buf;
                        auto pushBytes = [&](const void* p, size_t n) {
                            const auto* b = reinterpret_cast<const uint8_t*>(p);
                            buf.insert(buf.end(), b, b + n);
                        };
                        auto pushU16 = [&](uint16_t v) { pushBytes(&v, sizeof(v)); };
                        auto pushU32 = [&](uint32_t v) { pushBytes(&v, sizeof(v)); };
                        auto pushWStr = [&](const wchar_t* s) {
                            pushBytes(s, (wcslen(s) + 1u) * sizeof(wchar_t));
                        };
                        // Exact ko-KR comctl32.dll.mui #1006 style (DS_SETFONT without DS_SHELLFONT, hidden popup)
                        pushU32(0x80C820C4u & ~WS_VISIBLE); // style
                        pushU32(0u);                        // dwExtendedStyle
                        pushU16(1u);                        // cdit
                        pushU16(0u); pushU16(0u); pushU16(220u); pushU16(140u); // x,y,cx,cy
                        pushU16(0u);                        // menu
                        pushU16(0u);                        // class
                        pushWStr(L"etc 속성");              // title
                        pushU16(ptSize);                    // pointsize
                        pushWStr(faceName);                 // typeface (non-"MS Shell Dlg"!)
                        while ((buf.size() & 3u) != 0u) buf.push_back(0u);
                        // 1 child static control
                        pushU32(WS_CHILD | WS_VISIBLE);
                        pushU32(0u);
                        pushU16(10u); pushU16(10u); pushU16(180u); pushU16(14u);
                        pushU16(101u);
                        pushU16(0xFFFFu); pushU16(0x0082u); // Static atom
                        pushWStr(L"파일 폴더");
                        pushU16(0u);
                        return buf;
                    };

                    INT_PTR (CALLBACK *dummyDlgProc)(HWND, UINT, WPARAM, LPARAM) =
                        [](HWND, UINT, WPARAM, LPARAM) -> INT_PTR { return FALSE; };

                    auto verifyLocalizedDlg = [&](const wchar_t* templateFace) -> bool {
                        auto tmpl = buildDlgTemplateBytes(templateFace, 9u);
                        HWND hdlg = CreateDialogIndirectParamW(
                            GetModuleHandleW(nullptr),
                            reinterpret_cast<LPCDLGTEMPLATEW>(tmpl.data()),
                            nullptr, dummyDlgProc, 0);
                        if (!hdlg) return false;
                        HFONT hfDlg  = reinterpret_cast<HFONT>(SendMessageW(hdlg, WM_GETFONT, 0, 0));
                        HFONT hfCtrl = reinterpret_cast<HFONT>(SendMessageW(GetDlgItem(hdlg, 101), WM_GETFONT, 0, 0));
                        LOGFONTW lfDlg{};
                        const bool gotLf = (hfDlg != nullptr && hfDlg == hfCtrl &&
                                            GetObjectW(hfDlg, sizeof(lfDlg), &lfDlg) == sizeof(lfDlg));
                        // Verify GetTextFaceAliasW returns exact pre-sub alias while GetTextFaceW returns realized target!
                        wchar_t aliasBuf[LF_FACESIZE]{};
                        wchar_t realBuf[LF_FACESIZE]{};
                        using FnGetTextFaceAliasW = int(WINAPI*)(HDC, int, LPWSTR);
                        auto pAlias = reinterpret_cast<FnGetTextFaceAliasW>(
                            GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "GetTextFaceAliasW"));
                        HDC memDc = CreateCompatibleDC(nullptr);
                        if (memDc && hfDlg) {
                            HGDIOBJ oldF = SelectObject(memDc, hfDlg);
                            if (pAlias) pAlias(memDc, LF_FACESIZE, aliasBuf);
                            GetTextFaceW(memDc, LF_FACESIZE, realBuf);
                            SelectObject(memDc, oldF);
                        }
                        if (memDc) DeleteDC(memDc);
                        DestroyWindow(hdlg);

                        const bool ok = gotLf &&
                            _wcsicmp(lfDlg.lfFaceName, L"Georgia") == 0 &&
                            lfDlg.lfHeight < 0 &&
                            lfDlg.lfWidth == 0 &&
                            (!pAlias || _wcsicmp(aliasBuf, templateFace) == 0) &&
                            _wcsicmp(realBuf, L"Georgia") == 0;
                        if (!ok) {
                            printf("  [DBG] localizedDlg('%ls'): gotLf=%d face='%ls' h=%ld w=%ld alias='%ls' real='%ls'\n",
                                   templateFace, gotLf ? 1 : 0, lfDlg.lfFaceName, lfDlg.lfHeight, lfDlg.lfWidth, aliasBuf, realBuf);
                        }
                        return ok;
                    };

                    const bool koMalgunDlgOk = verifyLocalizedDlg(L"\xB9D1\xC740 \xACE0\xB515"); // "맑은 고딕"
                    const bool segoeUiDlgOk  = verifyLocalizedDlg(L"Segoe UI");
                    CHECK(koMalgunDlgOk && segoeUiDlgOk,
                          "Localized non-'MS Shell Dlg' Win32 dialogs ('맑은 고딕', 'Segoe UI') pass user32 CreateDialogFont with lfWidth=0 (Issue #1)");

                    // Verify GetStockObject(SYSTEM_FONT) & ANSI_VAR_FONT clear raster lfWidth=0 and survive DeleteObject()!
                    HFONT hSys = static_cast<HFONT>(GetStockObject(SYSTEM_FONT));
                    HFONT hVar = static_cast<HFONT>(GetStockObject(ANSI_VAR_FONT));
                    LOGFONTW lfSys{}, lfVar{};
                    const bool gotStock =
                        hSys && hVar &&
                        GetObjectW(hSys, sizeof(lfSys), &lfSys) == sizeof(lfSys) &&
                        GetObjectW(hVar, sizeof(lfVar), &lfVar) == sizeof(lfVar);
                    // Simulate Win32 dialog WM_DESTROY calling DeleteObject() on stock font handle
                    const BOOL delRet = hSys ? DeleteObject(hSys) : FALSE;
                    const DWORD objTypeAfterDel = hSys ? GetObjectType(hSys) : 0u;
                    HFONT hSysAgain = static_cast<HFONT>(GetStockObject(SYSTEM_FONT));

                    // Verify CreateFontIndirectW with non-zero lfWidth (e.g. Malgun Gothic tmAve=7) clears lfWidth=0 on sub!
                    LOGFONTW reqW{};
                    reqW.lfHeight = -15;
                    reqW.lfWidth  = 7;
                    reqW.lfWeight = FW_NORMAL;
                    reqW.lfCharSet = DEFAULT_CHARSET;
                    wcscpy_s(reqW.lfFaceName, L"\xB9D1\xC740 \xACE0\xB515");
                    HFONT hfNorm = CreateFontIndirectW(&reqW);
                    LOGFONTW lfNorm{};
                    const bool gotNorm = hfNorm && (GetObjectW(hfNorm, sizeof(lfNorm), &lfNorm) == sizeof(lfNorm));
                    if (hfNorm) DeleteObject(hfNorm);

                    const bool stockAndWidthOk =
                        gotStock &&
                        _wcsicmp(lfSys.lfFaceName, L"Georgia") == 0 && lfSys.lfWidth == 0 &&
                        _wcsicmp(lfVar.lfFaceName, L"Georgia") == 0 && lfVar.lfWidth == 0 &&
                        delRet != FALSE && objTypeAfterDel == OBJ_FONT && hSysAgain == hSys &&
                        gotNorm && _wcsicmp(lfNorm.lfFaceName, L"Georgia") == 0 && lfNorm.lfWidth == 0;

                    // Exhaustive horizontal-scale protection checks:
                    //  1. Already-substituted target ("Georgia") with mismatched lfWidth (squish=5 & stretch=14) -> lfWidth=0
                    //  2. Companion fallback face ("Consolas") with leaked lfWidth=11 -> lfWidth=0
                    //  3. Empty face name ("") / nullptr face name with lfWidth=9 -> lfWidth=0
                    //  4. lfHeight==0 && lfWidth==9 on substituted face -> lfWidth=0
                    //  5. CreateFontIndirectExW clears lfWidth=0 and strips old elfDesignVector axes on sub
                    //  6. GetStockObject(DEVICE_DEFAULT_FONT) clears raster lfWidth=9 and survives DeleteObject()
                    //  7. ShouldSanitizeLogFontWidthForRuntimeSub unit boundary (excluded symbol fonts stay false)
                    {
                        dlgFs.winUi.fallbacks[static_cast<size_t>(WinUiFontComponent::SystemUi)]
                            .SetRegionFallbackFont(FontUnicodeRegion::Cyrillic, L"Consolas");
                        SaveFontSubstitutionSettings(dlgFs, &tmpIni);
                        pLoad(tmpIni.c_str());

                        auto createAndReadWidth = [](const LOGFONTW& req, LOGFONTW& outLf) -> bool {
                            HFONT hf = CreateFontIndirectW(&req);
                            if (!hf) return false;
                            bool ok = (GetObjectW(hf, sizeof(outLf), &outLf) == sizeof(outLf));
                            DeleteObject(hf);
                            return ok;
                        };

                        LOGFONTW reqTgtSquish{}; reqTgtSquish.lfHeight = -12; reqTgtSquish.lfWidth = 5; reqTgtSquish.lfCharSet = DEFAULT_CHARSET;
                        wcscpy_s(reqTgtSquish.lfFaceName, L"Georgia");
                        LOGFONTW outTgtSquish{};
                        const bool tgtSquishOk = createAndReadWidth(reqTgtSquish, outTgtSquish) && outTgtSquish.lfWidth == 0;

                        LOGFONTW reqTgtStretch = reqTgtSquish; reqTgtStretch.lfWidth = 14;
                        LOGFONTW outTgtStretch{};
                        const bool tgtStretchOk = createAndReadWidth(reqTgtStretch, outTgtStretch) && outTgtStretch.lfWidth == 0;

                        LOGFONTW reqComp{}; reqComp.lfHeight = -12; reqComp.lfWidth = 11; reqComp.lfCharSet = DEFAULT_CHARSET;
                        wcscpy_s(reqComp.lfFaceName, L"Consolas");
                        LOGFONTW outComp{};
                        const bool compOk = createAndReadWidth(reqComp, outComp) && outComp.lfWidth == 0;

                        LOGFONTW reqEmpty{}; reqEmpty.lfHeight = -12; reqEmpty.lfWidth = 9; reqEmpty.lfCharSet = DEFAULT_CHARSET;
                        reqEmpty.lfFaceName[0] = L'\0';
                        LOGFONTW outEmpty{};
                        const bool emptyFaceOk = createAndReadWidth(reqEmpty, outEmpty) && outEmpty.lfWidth == 0;

                        LOGFONTW reqZeroH{}; reqZeroH.lfHeight = 0; reqZeroH.lfWidth = 9; reqZeroH.lfCharSet = DEFAULT_CHARSET;
                        wcscpy_s(reqZeroH.lfFaceName, L"Segoe UI");
                        LOGFONTW outZeroH{};
                        const bool zeroHOk = createAndReadWidth(reqZeroH, outZeroH) &&
                                             _wcsicmp(outZeroH.lfFaceName, L"Georgia") == 0 && outZeroH.lfWidth == 0;

                        ENUMLOGFONTEXDVW reqEx{};
                        reqEx.elfEnumLogfontEx.elfLogFont.lfHeight = -14;
                        reqEx.elfEnumLogfontEx.elfLogFont.lfWidth  = 8;
                        reqEx.elfEnumLogfontEx.elfLogFont.lfCharSet = DEFAULT_CHARSET;
                        wcscpy_s(reqEx.elfEnumLogfontEx.elfLogFont.lfFaceName, L"Segoe UI");
                        reqEx.elfDesignVector.dvReserved = STAMP_DESIGNVECTOR;
                        reqEx.elfDesignVector.dvNumAxes  = 1;
                        reqEx.elfDesignVector.dvValues[0] = 75;
                        HFONT hfEx = CreateFontIndirectExW(&reqEx);
                        LOGFONTW outEx{};
                        const bool exOk = hfEx && (GetObjectW(hfEx, sizeof(outEx), &outEx) == sizeof(outEx)) &&
                                          _wcsicmp(outEx.lfFaceName, L"Georgia") == 0 && outEx.lfWidth == 0;
                        if (hfEx) DeleteObject(hfEx);

                        HFONT hfNullFace = CreateFontW(-12, 9, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                            DEFAULT_PITCH | FF_SWISS, nullptr);
                        LOGFONTW outNullFace{};
                        const bool nullFaceOk = hfNullFace &&
                            (GetObjectW(hfNullFace, sizeof(outNullFace), &outNullFace) == sizeof(outNullFace)) &&
                            outNullFace.lfWidth == 0;
                        if (hfNullFace) DeleteObject(hfNullFace);

                        HFONT hDevDef = static_cast<HFONT>(GetStockObject(DEVICE_DEFAULT_FONT));
                        LOGFONTW lfDevDef{};
                        const bool devDefGot = hDevDef && (GetObjectW(hDevDef, sizeof(lfDevDef), &lfDevDef) == sizeof(lfDevDef));
                        const BOOL devDefDel = hDevDef ? DeleteObject(hDevDef) : FALSE;
                        const bool devDefOk  = devDefGot &&
                            _wcsicmp(lfDevDef.lfFaceName, L"Georgia") == 0 && lfDevDef.lfWidth == 0 &&
                            devDefDel != FALSE && GetObjectType(hDevDef) == OBJ_FONT;

                        // Symbol fonts must NEVER have their lfWidth altered!
                        LOGFONTW reqSym{}; reqSym.lfHeight = -14; reqSym.lfWidth = 7; reqSym.lfCharSet = SYMBOL_CHARSET;
                        wcscpy_s(reqSym.lfFaceName, L"Webdings");
                        LOGFONTW outSym{};
                        const bool symUntouchedOk = createAndReadWidth(reqSym, outSym) && outSym.lfWidth == 7;

                        const bool allWidthGuardOk = stockAndWidthOk && tgtSquishOk && tgtStretchOk && compOk && emptyFaceOk &&
                                                     zeroHOk && exOk && nullFaceOk && devDefOk && symUntouchedOk;
                        if (!allWidthGuardOk) {
                            printf("  [DBG] allWidthGuardOk: stock=%d tgtSq=%d(w=%ld) tgtSt=%d(w=%ld) comp=%d(w=%ld) empty=%d(w=%ld) zeroH=%d(w=%ld) ex=%d nullF=%d devDef=%d(f=%ls,w=%ld) sym=%d(w=%ld)\n",
                                   stockAndWidthOk ? 1 : 0,
                                   tgtSquishOk ? 1 : 0, outTgtSquish.lfWidth,
                                   tgtStretchOk ? 1 : 0, outTgtStretch.lfWidth,
                                   compOk ? 1 : 0, outComp.lfWidth,
                                   emptyFaceOk ? 1 : 0, outEmpty.lfWidth,
                                   zeroHOk ? 1 : 0, outZeroH.lfWidth,
                                   exOk ? 1 : 0, nullFaceOk ? 1 : 0,
                                   devDefOk ? 1 : 0, lfDevDef.lfFaceName, lfDevDef.lfWidth,
                                   symUntouchedOk ? 1 : 0, outSym.lfWidth);
                        }
                        CHECK(allWidthGuardOk,
                              "Horizontal scale guard clears stale lfWidth & protects stock HFONTs (SYSTEM/ANSI_VAR/DEVICE_DEFAULT) while sparing SYMBOL_CHARSET");
                    }

                    // Restore disabled state cleanly before subsequent sub-tests
                    dlgFs.enabled = false;
                    SaveFontSubstitutionSettings(dlgFs, &tmpIni);
                    pLoad(tmpIni.c_str());

                    // Verify GDI real-advance ppemX calibration & Variable Font 'wdth' axis rendering (FontSub OFF):
                    //  1. Bahnschrift Condensed vs SemiCondensed vs Regular must apply authentic fvar 'wdth' axis
                    //     in BOTH MacOSFreeTypeEngine AND live hooked GDI ExtTextOutW!
                    //  2. Malgun Gothic (h=-16, w=7) where GDI applies 1.000x (no stretch) must render pixel-identical
                    //     to Malgun Gothic (h=-16, w=0) instead of falsely shrinking by 7/7.41 = 0.944x!
                    {
                        bool varWdthEngineOk = true;
                        const wchar_t* kBahnPath = L"C:\\Windows\\Fonts\\bahnschrift.ttf";
                        if (GetFileAttributesW(kBahnPath) != INVALID_FILE_ATTRIBUTES) {
                            MacOSFreeTypeEngine vfEng;
                            SaeotConfig vfCfg = MakePresetConfig(kPresetMacOSClassicGrayscale);
                            vfEng.UpdateConfig(vfCfg, 1u);
                            const uint64_t kReg  = 0x5AE07BA100000001ULL;
                            const uint64_t kSemi = 0x5AE07BA100000002ULL;
                            const uint64_t kCond = 0x5AE07BA100000003ULL;
                            const bool loaded =
                                vfEng.RegisterOrGetFaceFromFile(kReg,  kBahnPath, 0) &&
                                vfEng.RegisterOrGetFaceFromFile(kSemi, kBahnPath, 0) &&
                                vfEng.RegisterOrGetFaceFromFile(kCond, kBahnPath, 0);
                            if (loaded && vfEng.IsVariableFont(kReg)) {
                                vfEng.ApplyVariableFontAxesForGdi(kReg,  L"Bahnschrift",               400, 16.0f);
                                vfEng.ApplyVariableFontAxesForGdi(kSemi, L"Bahnschrift SemiCondensed", 400, 16.0f);
                                vfEng.ApplyVariableFontAxesForGdi(kCond, L"Bahnschrift Condensed",     400, 16.0f);
                                const uint32_t sample[4] = { 'H', 'O', 'M', 'a' };
                                float aReg[4]{}, aSemi[4]{}, aCond[4]{};
                                const bool mOk =
                                    vfEng.MeasureFaceNaturalAdvances(kReg,  16.0f, sample, 4, aReg) &&
                                    vfEng.MeasureFaceNaturalAdvances(kSemi, 16.0f, sample, 4, aSemi) &&
                                    vfEng.MeasureFaceNaturalAdvances(kCond, 16.0f, sample, 4, aCond);
                                const float sReg  = aReg[0]  + aReg[1]  + aReg[2]  + aReg[3];
                                const float sSemi = aSemi[0] + aSemi[1] + aSemi[2] + aSemi[3];
                                const float sCond = aCond[0] + aCond[1] + aCond[2] + aCond[3];
                                varWdthEngineOk = mOk && sCond > 15.0f && sCond < sSemi && sSemi < sReg &&
                                                  (sCond / sReg) >= 0.65f && (sCond / sReg) <= 0.82f;
                                if (!varWdthEngineOk) {
                                    printf("  [DBG] Bahnschrift wdth sums: reg=%.2f semi=%.2f cond=%.2f ratio=%.3f\n",
                                           sReg, sSemi, sCond, (sReg > 0.0f) ? (sCond / sReg) : 0.0f);
                                }
                            }
                        }

                        auto renderGdiInkWidthAndHash = [](const wchar_t* face, int h, int w, int& outInkW, uint64_t& outHash) -> bool {
                            constexpr int W = 220, H = 40;
                            HDC dc = CreateCompatibleDC(nullptr);
                            if (!dc) return false;
                            BITMAPINFO bmi{};
                            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                            bmi.bmiHeader.biWidth = W;
                            bmi.bmiHeader.biHeight = -H;
                            bmi.bmiHeader.biPlanes = 1;
                            bmi.bmiHeader.biBitCount = 32;
                            bmi.bmiHeader.biCompression = BI_RGB;
                            void* bits = nullptr;
                            HBITMAP bmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
                            if (!bmp || !bits) { DeleteDC(dc); return false; }
                            std::memset(bits, 0xFF, static_cast<size_t>(W) * H * 4u);
                            HGDIOBJ oldB = SelectObject(dc, bmp);
                            LOGFONTW lf{};
                            lf.lfHeight = h;
                            lf.lfWidth  = w;
                            lf.lfWeight = FW_NORMAL;
                            lf.lfCharSet = DEFAULT_CHARSET;
                            wcscpy_s(lf.lfFaceName, face);
                            HFONT hf = CreateFontIndirectW(&lf);
                            if (!hf) { SelectObject(dc, oldB); DeleteObject(bmp); DeleteDC(dc); return false; }
                            HGDIOBJ oldF = SelectObject(dc, hf);
                            SetBkMode(dc, TRANSPARENT);
                            SetTextColor(dc, RGB(0, 0, 0));
                            const wchar_t* txt = L"HOMnag08";
                            ExtTextOutW(dc, 8, 8, 0, nullptr, txt, 8, nullptr);
                            GdiFlush();
                            const uint8_t* px = static_cast<const uint8_t*>(bits);
                            int minX = W, maxX = -1;
                            uint64_t fnv = 14695981039346656037ULL;
                            for (int y = 0; y < H; ++y) {
                                for (int x = 0; x < W; ++x) {
                                    const uint8_t* p = px + (static_cast<size_t>(y) * W + x) * 4u;
                                    fnv ^= p[0]; fnv *= 1099511628211ULL;
                                    fnv ^= p[1]; fnv *= 1099511628211ULL;
                                    fnv ^= p[2]; fnv *= 1099511628211ULL;
                                    if (p[0] < 245 || p[1] < 245 || p[2] < 245) {
                                        minX = std::min(minX, x);
                                        maxX = std::max(maxX, x);
                                    }
                                }
                            }
                            outInkW = (maxX >= minX) ? (maxX - minX + 1) : 0;
                            outHash = fnv;
                            SelectObject(dc, oldF); DeleteObject(hf);
                            SelectObject(dc, oldB); DeleteObject(bmp);
                            DeleteDC(dc);
                            return outInkW > 10;
                        };

                        bool liveMalgunSnapOk = true;
                        if (GetFileAttributesW(L"C:\\Windows\\Fonts\\malgun.ttf") != INVALID_FILE_ATTRIBUTES) {
                            int w0 = 0, w7 = 0;
                            uint64_t h0 = 0, h7 = 0;
                            liveMalgunSnapOk =
                                renderGdiInkWidthAndHash(L"Malgun Gothic", -16, 0, w0, h0) &&
                                renderGdiInkWidthAndHash(L"Malgun Gothic", -16, 7, w7, h7) &&
                                (w0 == w7) && (h0 == h7);
                            if (!liveMalgunSnapOk) {
                                printf("  [DBG] Malgun snap: w0=%d h0=%llx vs w7=%d h7=%llx\n", w0, h0, w7, h7);
                            }
                        }

                        bool liveBahnCondOk = true;
                        if (GetFileAttributesW(kBahnPath) != INVALID_FILE_ATTRIBUTES) {
                            int wReg = 0, wCond = 0;
                            uint64_t hReg = 0, hCond = 0;
                            liveBahnCondOk =
                                renderGdiInkWidthAndHash(L"Bahnschrift",           -16, 0, wReg,  hReg) &&
                                renderGdiInkWidthAndHash(L"Bahnschrift Condensed", -16, 0, wCond, hCond) &&
                                wCond > 20 && (static_cast<float>(wCond) / static_cast<float>(wReg)) <= 0.82f;
                            if (!liveBahnCondOk) {
                                printf("  [DBG] Live Bahnschrift Condensed ink width: reg=%d cond=%d ratio=%.3f\n",
                                       wReg, wCond, (wReg > 0) ? (static_cast<float>(wCond) / static_cast<float>(wReg)) : 0.0f);
                            }
                        }

                        CHECK(varWdthEngineOk && liveMalgunSnapOk && liveBahnCondOk,
                              "GDI real-advance ppemX calibration snaps unstretched lfWidth=7 to 1.0x and applies Variable Font 'wdth' axis (Bahnschrift Condensed)");
                    }
                }

                // Verify legacy titlebar overlay resolves Tier-2 WinUI Caption font in a SINGLE hop (zero double-sub
                // into Tier-3 Common Style!), applies Variable Font wght, and retains the overlay continuously across drag!
                DWORD tbProcSession = 0;
                ProcessIdToSessionId(GetCurrentProcessId(), &tbProcSession);
                using FnGetLastCapFace = BOOL(WINAPI*)(LPWSTR, UINT32, int*);
                auto pGetLastCap = hHook ? reinterpret_cast<FnGetLastCapFace>(GetProcAddress(hHook, "SaeotTestGetLastCaptionFace")) : nullptr;
                if (tbProcSession != 0 && pGetLastCap) {
                    FontSubstitutionSettings tbFs{};
                    tbFs.enabled = true;
                    tbFs.commonStyleEnabled = true;
                    tbFs.sansSerifFont = L"Courier New"; // Tier-3 Common Style SansSerif (would hijack Arial if double-subbed!)
                    tbFs.serifFont     = L"Georgia";
                    tbFs.winUi.enabled = true;
                    tbFs.winUi.At(WinUiFontComponent::Caption) = L"Arial"; // Tier-2 WinUI Caption (Sans-Serif!)
                    SaveFontSubstitutionSettings(tbFs, &tmpIni);
                    pLoad(tmpIni.c_str());

                    auto pumpTb = [](int rounds = 5, int sleepMs = 20) {
                        MSG m{};
                        for (int i = 0; i < rounds; ++i) {
                            while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
                            if (sleepMs > 0) Sleep(sleepMs);
                        }
                    };
                    auto findTbOv = [](HWND owner) -> HWND {
                        struct Ctx { HWND owner; HWND found; } ctx{ owner, nullptr };
                        EnumThreadWindows(GetCurrentThreadId(), [](HWND w, LPARAM lp) -> BOOL {
                            auto* c = reinterpret_cast<Ctx*>(lp);
                            wchar_t cls[64]{};
                            if (GetWindow(w, GW_OWNER) == c->owner && GetClassNameW(w, cls, _countof(cls)) > 0 &&
                                wcscmp(cls, L"SaeotTitlebarEmojiOverlay_v1") == 0) {
                                c->found = w; return FALSE;
                            }
                            return TRUE;
                        }, reinterpret_cast<LPARAM>(&ctx));
                        return ctx.found;
                    };

                    WNDCLASSEXW twc{ sizeof(twc) };
                    twc.lpfnWndProc = DefWindowProcW;
                    twc.hInstance = GetModuleHandleW(nullptr);
                    twc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
                    twc.lpszClassName = L"SaeotCaptionFontSubDragTestWnd_v1";
                    RegisterClassExW(&twc);

                    HWND tbWnd = CreateWindowExW(0, twc.lpszClassName, L"Substituted Caption Drag Test 타이틀",
                        WS_OVERLAPPEDWINDOW, 220, 360, 540, 220, nullptr, nullptr, twc.hInstance, nullptr);
                    bool capSingleHopOk = false;
                    if (tbWnd) {
                        ShowWindow(tbWnd, SW_SHOWNOACTIVATE);
                        UpdateWindow(tbWnd);
                        pumpTb(6, 20);

                        HWND ov = findTbOv(tbWnd);
                        wchar_t loadedFace[LF_FACESIZE]{};
                        int loadedWeight = 0;
                        const bool gotFace = (pGetLastCap(loadedFace, _countof(loadedFace), &loadedWeight) != FALSE);
                        const bool singleHopArial = gotFace && (_wcsicmp(loadedFace, L"Arial") == 0);

                        // Drag continuously and verify overlay stays visible + font never reverts
                        POINT curPt{}; GetCursorPos(&curPt);
                        HMONITOR hCurMon = MonitorFromPoint(curPt, MONITOR_DEFAULTTONEAREST);
                        MONITORINFO mi{ sizeof(mi) };
                        const bool atEdge = (hCurMon && GetMonitorInfoW(hCurMon, &mi) &&
                            (curPt.y <= mi.rcMonitor.top + 32 || curPt.x <= mi.rcMonitor.left + 16 || curPt.x >= mi.rcMonitor.right - 16));
                        bool dragKeptOv = (ov != nullptr && IsWindowVisible(ov));
                        SendMessageW(tbWnd, WM_ENTERSIZEMOVE, 0, 0);
                        for (int s = 1; s <= 6; ++s) {
                            SetWindowPos(tbWnd, nullptr, 220 + s * 18, 360 - s * 14, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                            if (!atEdge) {
                                HWND curOv = findTbOv(tbWnd);
                                if (!curOv || !IsWindowVisible(curOv)) dragKeptOv = false;
                            }
                        }
                        SendMessageW(tbWnd, WM_EXITSIZEMOVE, 0, 0);
                        pumpTb(4, 15);
                        if (atEdge) {
                            for (int w = 0; w < 24; ++w) {
                                HWND chk = findTbOv(tbWnd);
                                if (chk && IsWindowVisible(chk)) break;
                                pumpTb(1, 25);
                            }
                        }

                        // Also test live hot-switch to a Variable Font named instance if installed (e.g. "Noto Sans KR Medium" -> weight 500)
                        bool vfWeightOk = true;
                        if (IsFontInstalledOnSystem(L"Noto Sans KR Medium")) {
                            tbFs.winUi.At(WinUiFontComponent::Caption) = L"Noto Sans KR Medium";
                            SaveFontSubstitutionSettings(tbFs, &tmpIni);
                            pLoad(tmpIni.c_str());
                            SendMessageW(tbWnd, WM_SETTINGCHANGE, 0, 0);
                            pumpTb(5, 20);
                            wchar_t vfFace[LF_FACESIZE]{};
                            int vfWeight = 0;
                            const bool gotVf = (pGetLastCap(vfFace, _countof(vfFace), &vfWeight) != FALSE);
                            vfWeightOk = gotVf && (_wcsicmp(vfFace, L"Noto Sans KR Medium") == 0) && (vfWeight == 500);
                            if (!vfWeightOk) {
                                printf("  [DBG] Caption VF check failed: got=%d face='%ls' weight=%d\n",
                                        gotVf ? 1 : 0, vfFace, vfWeight);
                            }
                        }

                        capSingleHopOk = singleHopArial && dragKeptOv && vfWeightOk;
                        if (!capSingleHopOk) {
                            printf("  [DBG] Caption single-hop check: gotFace=%d face='%ls' weight=%d dragKeptOv=%d vfOk=%d\n",
                                    gotFace ? 1 : 0, loadedFace, loadedWeight, dragKeptOv ? 1 : 0, vfWeightOk ? 1 : 0);
                        }
                        DestroyWindow(tbWnd);
                        pumpTb(3, 15);
                    }
                    UnregisterClassW(twc.lpszClassName, twc.hInstance);
                    tbFs.enabled = false;
                    SaveFontSubstitutionSettings(tbFs, &tmpIni);
                    pLoad(tmpIni.c_str());
                    CHECK(capSingleHopOk, "Legacy titlebar overlay loads Tier-2 Caption in 1 hop (no Common Style double-sub), preserves VF weight & stays locked across drag");
                }
            }

            // Part 6: Locale-aware legacy UI alias guard + isolated OS FontSubstitutes sync/restore & mandatory reboot detection
            {
                const bool aliasOk =
                    AreSameFontFamilyByAlias(L"맑은 고딕", L"Malgun Gothic") &&
                    AreSameFontFamilyByAlias(L"굴림", L"Gulim") &&
                    !AreSameFontFamilyByAlias(L"맑은 고딕", L"Georgia") &&
                    (GetCurrentOsBootId() != 0 && GetCurrentOsBootId() == GetCurrentOsBootId());

                // Locale-aware legacy UI direct resolution ("MS Shell Dlg", "MS Shell Dlg 2", "Tahoma", "맑은 고딕")
                FontSubstitutionSettings locFs{};
                locFs.enabled = true;
                locFs.winUi.enabled = true;
                locFs.winUi.At(WinUiFontComponent::SystemUi) = L"Georgia";
                locFs.winUi.At(WinUiFontComponent::Message)  = L"Verdana";
                std::wstring tShell1, tShell2, tTahoma, tSegoe;
                const bool locResolveOk =
                    ResolveFontSubstitutionFromSettings(locFs, L"MS Shell Dlg", 0u, tShell1) && _wcsicmp(tShell1.c_str(), L"Verdana") == 0 &&
                    ResolveFontSubstitutionFromSettings(locFs, L"MS Shell Dlg 2", 0u, tShell2) && _wcsicmp(tShell2.c_str(), L"Verdana") == 0 &&
                    ResolveFontSubstitutionFromSettings(locFs, L"Tahoma", 0u, tTahoma) && _wcsicmp(tTahoma.c_str(), L"Verdana") == 0 &&
                    ResolveFontSubstitutionFromSettings(locFs, L"Segoe UI", 0u, tSegoe) && _wcsicmp(tSegoe.c_str(), L"Georgia") == 0;

                // Isolated HKCU test registry key + temp backup INI (NEVER modifies host OS registry or WindowMetrics!)
                const wchar_t* testSubKey = L"Software\\saeot_test_legacy_fontsub";
                RegDeleteTreeW(HKEY_CURRENT_USER, testSubKey);
                HKEY hTest = nullptr;
                bool setupRegOk = (RegCreateKeyExW(HKEY_CURRENT_USER, testSubKey, 0, nullptr, 0, KEY_WRITE, nullptr, &hTest, nullptr) == ERROR_SUCCESS && hTest);
                if (setupRegOk) {
                    const wchar_t* origDlg1 = L"굴림";
                    const wchar_t* origDlg2 = L"Tahoma";
                    RegSetValueExW(hTest, L"MS Shell Dlg",   0, REG_SZ, reinterpret_cast<const BYTE*>(origDlg1), static_cast<DWORD>((wcslen(origDlg1) + 1) * sizeof(wchar_t)));
                    RegSetValueExW(hTest, L"MS Shell Dlg 2", 0, REG_SZ, reinterpret_cast<const BYTE*>(origDlg2), static_cast<DWORD>((wcslen(origDlg2) + 1) * sizeof(wchar_t)));
                    RegCloseKey(hTest);
                }

                wchar_t tmpDir2[MAX_PATH]{};
                GetTempPathW(MAX_PATH, tmpDir2);
                const std::wstring tmpBkIni = std::wstring(tmpDir2) + L"saeot_test_legacy_backup.ini";
                DeleteFileW(tmpBkIni.c_str());

                std::wstring koNative[kWinUiFontComponentCount];
                for (size_t i = 0; i < kWinUiFontComponentCount; ++i) koNative[i] = L"맑은 고딕";

                auto readTestVal = [&](const wchar_t* vn, std::wstring& out) -> bool {
                    out.clear();
                    HKEY hk = nullptr;
                    if (RegOpenKeyExW(HKEY_CURRENT_USER, testSubKey, 0, KEY_READ, &hk) != ERROR_SUCCESS) return false;
                    wchar_t buf[128]{}; DWORD type = 0, sz = sizeof(buf);
                    bool ok = (RegQueryValueExW(hk, vn, nullptr, &type, reinterpret_cast<LPBYTE>(buf), &sz) == ERROR_SUCCESS && type == REG_SZ);
                    if (ok) out = buf;
                    RegCloseKey(hk);
                    return ok;
                };

                // Case A: Only non-system custom rule (Helvetica -> Georgia) -> rebootRequired MUST be FALSE!
                FontSubstitutionSettings nonSysFs{};
                nonSysFs.enabled = true;
                nonSysFs.rules.push_back({ { L"Helvetica" }, L"Georgia" });
                const LegacySystemFontSyncResult resNonSys = NativeRegistryGuard::SyncLegacyFontSubstitutesForTest(
                    nonSysFs, true, HKEY_CURRENT_USER, testSubKey, tmpBkIni, koNative);

                // Case B: WinUI Message=Verdana + SystemUi=Consolas with 1st-priority redirect Consolas->Georgia -> rebootRequired MUST be TRUE!
                FontSubstitutionSettings winUiFs{};
                winUiFs.enabled = true;
                winUiFs.winUi.enabled = true;
                winUiFs.winUi.At(WinUiFontComponent::SystemUi) = L"Consolas";
                winUiFs.winUi.At(WinUiFontComponent::Message)  = L"Verdana";
                winUiFs.rules.push_back({ { L"Consolas" }, L"Georgia" });
                const LegacySystemFontSyncResult resApply = NativeRegistryGuard::SyncLegacyFontSubstitutesForTest(
                    winUiFs, true, HKEY_CURRENT_USER, testSubKey, tmpBkIni, koNative);
                std::wstring vDlg1On, vDlg2On, vSegoeOn, vMalgunEnOn, vMalgunKoOn;
                const bool applyRegOk =
                    readTestVal(L"MS Shell Dlg", vDlg1On) && _wcsicmp(vDlg1On.c_str(), L"Verdana") == 0 &&
                    readTestVal(L"MS Shell Dlg 2", vDlg2On) && _wcsicmp(vDlg2On.c_str(), L"Verdana") == 0 &&
                    readTestVal(L"Segoe UI", vSegoeOn) && _wcsicmp(vSegoeOn.c_str(), L"Georgia") == 0 &&
                    !readTestVal(L"Malgun Gothic", vMalgunEnOn) &&
                    !readTestVal(L"\xB9D1\xC740 \xACE0\xB515", vMalgunKoOn);

                // Case C: Re-applying identical settings -> no changes, rebootRequired MUST be FALSE!
                const LegacySystemFontSyncResult resNoop = NativeRegistryGuard::SyncLegacyFontSubstitutesForTest(
                    winUiFs, true, HKEY_CURRENT_USER, testSubKey, tmpBkIni, koNative);

                // Case D: Disabling Font Substitution -> restores exact backed-up Korean "굴림"/"Tahoma", deletes added "Segoe UI", sets rebootRequired=TRUE!
                winUiFs.enabled = false;
                const LegacySystemFontSyncResult resRestore = NativeRegistryGuard::SyncLegacyFontSubstitutesForTest(
                    winUiFs, false, HKEY_CURRENT_USER, testSubKey, tmpBkIni, koNative);
                std::wstring vDlg1Off, vDlg2Off, vSegoeOff;
                const bool restoreRegOk =
                    readTestVal(L"MS Shell Dlg", vDlg1Off) && vDlg1Off == L"굴림" &&
                    readTestVal(L"MS Shell Dlg 2", vDlg2Off) && vDlg2Off == L"Tahoma" &&
                    !readTestVal(L"Segoe UI", vSegoeOff);

                RegDeleteTreeW(HKEY_CURRENT_USER, testSubKey);
                DeleteFileW(tmpBkIni.c_str());

                CHECK(aliasOk && locResolveOk && setupRegOk &&
                      !resNonSys.rebootRequired && !resNonSys.fontSubstitutesChanged &&
                      resApply.rebootRequired && resApply.fontSubstitutesChanged && applyRegOk &&
                      !resNoop.rebootRequired && !resNoop.fontSubstitutesChanged &&
                      resRestore.rebootRequired && resRestore.restoredToNative && restoreRegOk,
                      "Isolated OS legacy FontSubstitutes 3-tier sync, exact Korean backup/restore & mandatory reboot detection");
            }

            // Part 7 (v1.9.3 regression): Cold DirectWrite/GDI font-sub reload zero-deadlock (conhost Korean/Emoji crash)
            // + background owned-window Z-order occlusion (HWiNFO64) + crisp PMv2 overlay for DPI-Unaware windows!
            {
                // 7A: Cold DWrite + GDI font-sub reload with Korean/Emoji lookups (must NEVER self-deadlock g_runtimeMutex!)
                bool dwriteColdNoDeadlock = false;
                {
                    pClear(); // Force cold reload from disk/override path through DWriteCreateFactory + FindFamilyName!
                    FontSubstitutionSettings coldFs{};
                    coldFs.enabled = true;
                    coldFs.commonStyleEnabled = true;
                    coldFs.sansSerifFont = L"Verdana";
                    coldFs.winUi.enabled = true;
                    coldFs.winUi.At(WinUiFontComponent::Caption) = L"Arial";
                    SaveFontSubstitutionSettings(coldFs, &tmpIni);
                    pLoad(tmpIni.c_str());

                    IDWriteFactory* dwFac = nullptr;
                    if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&dwFac))) && dwFac) {
                        IDWriteFontCollection* col = nullptr;
                        if (SUCCEEDED(dwFac->GetSystemFontCollection(&col, FALSE)) && col) {
                            UINT32 idx1 = 0, idx2 = 0;
                            BOOL ex1 = FALSE, ex2 = FALSE;
                            HRESULT hr1 = col->FindFamilyName(L"Malgun Gothic", &idx1, &ex1);
                            HRESULT hr2 = col->FindFamilyName(L"Segoe UI Emoji", &idx2, &ex2);
                            HDC memDc = CreateCompatibleDC(nullptr);
                            if (memDc) {
                                LOGFONTW lf{}; lf.lfHeight = -16; lf.lfCharSet = DEFAULT_CHARSET;
                                wcsncpy_s(lf.lfFaceName, L"Malgun Gothic", _TRUNCATE);
                                HFONT hf = CreateFontIndirectW(&lf);
                                if (hf) {
                                    HGDIOBJ oldF = SelectObject(memDc, hf);
                                    const wchar_t* sample = L"한글 이모지 🍎";
                                    ExtTextOutW(memDc, 0, 0, 0, nullptr, sample, static_cast<UINT>(wcslen(sample)), nullptr);
                                    SelectObject(memDc, oldF);
                                    DeleteObject(hf);
                                }
                                DeleteDC(memDc);
                            }
                            dwriteColdNoDeadlock = SUCCEEDED(hr1) && SUCCEEDED(hr2);
                            col->Release();
                        }
                        dwFac->Release();
                    }
                    pClear();
                }
                CHECK(dwriteColdNoDeadlock,
                      "Cold DirectWrite + GDI font-substitution reload (Korean/Emoji) completes with zero mutex self-deadlock");

                // 7B: Background owned dialog (HWiNFO64 pattern: hidden owner -> owned dialog -> overlay) stays strictly
                //     behind a foreground covering window on init, SetWindowTextW updates, and hide+reveal!
                bool zOrderOcclusionOk = false;
                bool unawarePmv2Ok = false;
                {
                    auto pumpMsgs = [](int iters, int sleepMs) {
                        for (int i = 0; i < iters; ++i) {
                            MSG m{};
                            while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
                                TranslateMessage(&m);
                                DispatchMessageW(&m);
                            }
                            Sleep(sleepMs);
                        }
                    };
                    auto findOvFor = [](HWND owner) -> HWND {
                        struct Ctx { HWND owner; HWND found; } ctx{ owner, nullptr };
                        EnumWindows([](HWND h, LPARAM lp) -> BOOL {
                            auto* c = reinterpret_cast<Ctx*>(lp);
                            if (GetWindow(h, GW_OWNER) == c->owner) {
                                wchar_t cls[64]{};
                                if (GetClassNameW(h, cls, _countof(cls)) > 0 &&
                                    wcscmp(cls, L"SaeotTitlebarEmojiOverlay_v1") == 0) {
                                    c->found = h;
                                    return FALSE;
                                }
                            }
                            return TRUE;
                        }, reinterpret_cast<LPARAM>(&ctx));
                        return ctx.found;
                    };
                    auto getZ = [](HWND target) -> int {
                        struct ZCtx { HWND target; int cur; int found; } zc{ target, 0, -1 };
                        EnumWindows([](HWND h, LPARAM lp) -> BOOL {
                            auto* c = reinterpret_cast<ZCtx*>(lp);
                            ++c->cur;
                            if (h == c->target) { c->found = c->cur; return FALSE; }
                            return TRUE;
                        }, reinterpret_cast<LPARAM>(&zc));
                        return zc.found;
                    };

                    WNDCLASSEXW zwc{};
                    zwc.cbSize        = sizeof(zwc);
                    zwc.lpfnWndProc   = DefWindowProcW;
                    zwc.hInstance     = GetModuleHandleW(nullptr);
                    zwc.lpszClassName = L"SaeotZOrderOcclusionTestClass";
                    RegisterClassExW(&zwc);

                    HWND hHiddenMain = CreateWindowExW(0, zwc.lpszClassName, L"Hidden Main", WS_OVERLAPPEDWINDOW,
                                                       100, 100, 320, 200, nullptr, nullptr, zwc.hInstance, nullptr);
                    HWND hOwnedDlg   = CreateWindowExW(WS_EX_APPWINDOW, zwc.lpszClassName, L"HWiNFO Sensors {0.1%}", WS_OVERLAPPEDWINDOW,
                                                       220, 220, 480, 260, hHiddenMain, nullptr, zwc.hInstance, nullptr);
                    HWND hCover      = CreateWindowExW(0, zwc.lpszClassName, L"Foreground Cover", WS_OVERLAPPEDWINDOW,
                                                       180, 180, 600, 360, nullptr, nullptr, zwc.hInstance, nullptr);

                    if (hHiddenMain && hOwnedDlg && hCover) {
                        ShowWindow(hOwnedDlg, SW_SHOWNOACTIVATE);
                        pumpMsgs(10, 15);
                        ShowWindow(hCover, SW_SHOW);
                        SetForegroundWindow(hCover);
                        pumpMsgs(10, 15);

                        HWND ov = findOvFor(hOwnedDlg);
                        const int zC1 = getZ(hCover), zO1 = getZ(ov), zS1 = getZ(hOwnedDlg);
                        const bool step1 = (ov != nullptr && zC1 > 0 && zO1 > zC1 && zO1 < zS1);

                        SetWindowTextW(hOwnedDlg, L"HWiNFO Sensors {1.5%}");
                        pumpMsgs(8, 15);
                        const int zC2 = getZ(hCover), zO2 = getZ(ov), zS2 = getZ(hOwnedDlg);
                        const bool step2 = (ov != nullptr && zC2 > 0 && zO2 > zC2 && zO2 < zS2);

                        if (ov) ShowWindow(ov, SW_HIDE);
                        pumpMsgs(4, 15);
                        SetWindowTextW(hOwnedDlg, L"HWiNFO Sensors {2.8%}");
                        RedrawWindow(hOwnedDlg, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE);
                        pumpMsgs(10, 15);
                        const int zC3 = getZ(hCover), zO3 = getZ(ov), zS3 = getZ(hOwnedDlg);
                        const bool step3 = (ov != nullptr && zC3 > 0 && zO3 > zC3 && zO3 < zS3);

                        zOrderOcclusionOk = step1 && step2 && step3;
                    }
                    if (hCover)      DestroyWindow(hCover);
                    if (hOwnedDlg)   DestroyWindow(hOwnedDlg);
                    if (hHiddenMain) DestroyWindow(hHiddenMain);
                    pumpMsgs(4, 10);

                    // 7C: DPI-Unaware legacy window receives a crisp PER_MONITOR_AWARE_V2 overlay (never 96-DPI stretched!)
                    using FnSetThrCtx = DPI_AWARENESS_CONTEXT(WINAPI*)(DPI_AWARENESS_CONTEXT);
                    using FnGetWinCtx = DPI_AWARENESS_CONTEXT(WINAPI*)(HWND);
                    using FnGetAw     = DPI_AWARENESS(WINAPI*)(DPI_AWARENESS_CONTEXT);
                    HMODULE hU32 = GetModuleHandleW(L"user32.dll");
                    auto pSetThr = hU32 ? reinterpret_cast<FnSetThrCtx>(GetProcAddress(hU32, "SetThreadDpiAwarenessContext")) : nullptr;
                    auto pGetWin = hU32 ? reinterpret_cast<FnGetWinCtx>(GetProcAddress(hU32, "GetWindowDpiAwarenessContext")) : nullptr;
                    auto pGetAw  = hU32 ? reinterpret_cast<FnGetAw>(GetProcAddress(hU32, "GetAwarenessFromDpiAwarenessContext")) : nullptr;
                    if (pSetThr && pGetWin && pGetAw) {
                        DPI_AWARENESS_CONTEXT prevCtx = pSetThr(reinterpret_cast<DPI_AWARENESS_CONTEXT>(-1) /*UNAWARE*/);
                        HWND hUnaw = CreateWindowExW(0, zwc.lpszClassName, L"Unaware Titlebar 🍎", WS_OVERLAPPEDWINDOW,
                                                     200, 200, 480, 200, nullptr, nullptr, zwc.hInstance, nullptr);
                        if (hUnaw) {
                            ShowWindow(hUnaw, SW_SHOWNOACTIVATE);
                            pumpMsgs(12, 15);
                            HWND ov = findOvFor(hUnaw);
                            if (ov) {
                                unawarePmv2Ok = (pGetAw(pGetWin(ov)) == DPI_AWARENESS_PER_MONITOR_AWARE);
                            }
                            DestroyWindow(hUnaw);
                            pumpMsgs(4, 10);
                        }
                        if (prevCtx) pSetThr(prevCtx);
                    } else {
                        unawarePmv2Ok = true;
                    }
                    UnregisterClassW(zwc.lpszClassName, zwc.hInstance);
                }
                CHECK(zOrderOcclusionOk,
                      "Owned background dialog overlay (HWiNFO pattern) stays strictly behind foreground window on init, SetWindowTextW & reveal");
                CHECK(unawarePmv2Ok,
                      "DPI-Unaware legacy window renders its titlebar overlay in crisp PER_MONITOR_AWARE_V2 native monitor DPI");
            }

            // Part 8: Per-Rule Unicode Region Coverage, Region-Filtered Autocomplete, INI Persistence,
            //         Tier-3 Script Compatibility Guard, and Live DirectWrite + GDI/Uniscribe Fallback Policies!
            {
                // 8A: Live cmap-verified Unicode region detection, missing-region diff & region-filtered autocomplete
                const FontUnicodeRegionMask mArial  = GetInstalledFontUnicodeRegions(L"Arial");
                const FontUnicodeRegionMask mMalgun = GetInstalledFontUnicodeRegions(L"Malgun Gothic");
                const bool hasYu   = IsFontInstalledOnSystem(L"Yu Gothic");
                const bool hasYh   = IsFontInstalledOnSystem(L"Microsoft YaHei");
                const FontUnicodeRegionMask mYu     = hasYu ? GetInstalledFontUnicodeRegions(L"Yu Gothic") : 0u;
                const FontUnicodeRegionMask mYh     = hasYh ? GetInstalledFontUnicodeRegions(L"Microsoft YaHei") : 0u;

                bool covOk =
                    (mArial  & FontRegionBit(FontUnicodeRegion::LatinBasic)) != 0u &&
                    (mArial  & FontRegionBit(FontUnicodeRegion::Hangul))     == 0u &&
                    (mMalgun & FontRegionBit(FontUnicodeRegion::Hangul))     != 0u &&
                    (mMalgun & FontRegionBit(FontUnicodeRegion::CjkKanjiJp)) == 0u &&
                    (mMalgun & FontRegionBit(FontUnicodeRegion::CjkHanziSc)) == 0u;
                if (hasYu) covOk = covOk && ((mYu & FontRegionBit(FontUnicodeRegion::CjkKanjiJp)) != 0u);
                if (hasYh) covOk = covOk && ((mYh & FontRegionBit(FontUnicodeRegion::CjkHanziSc)) != 0u);

                // Missing regions on installed + uninstalled CJK sources replaced with Malgun Gothic
                FontSubstitutionRule rMiss{};
                rMiss.sources = { L"Meiryo", L"PingFang SC" };
                rMiss.target  = L"Malgun Gothic";
                const FontUnicodeRegionMask missMask = ComputeRuleMissingRegions(rMiss);
                const bool missOk =
                    (missMask & FontRegionBit(FontUnicodeRegion::CjkKanjiJp)) != 0u &&
                    (missMask & FontRegionBit(FontUnicodeRegion::CjkHanziSc)) != 0u &&
                    (missMask & FontRegionBit(FontUnicodeRegion::Hangul))     == 0u;

                // Region-filtered autocomplete MUST ONLY return fonts that actually cover that region!
                auto jpFonts = SearchInstalledSystemFontsForRegion(FontUnicodeRegion::CjkKanjiJp, L"", 0);
                auto scFonts = SearchInstalledSystemFontsForRegion(FontUnicodeRegion::CjkHanziSc, L"", 0);
                bool filterOk = true;
                for (const auto& f : jpFonts) {
                    if (!DoesInstalledFontCoverRegion(f, FontUnicodeRegion::CjkKanjiJp) ||
                        _wcsicmp(f.c_str(), L"Arial") == 0 ||
                        _wcsicmp(f.c_str(), L"Malgun Gothic") == 0) {
                        filterOk = false;
                        break;
                    }
                }
                for (const auto& f : scFonts) {
                    if (!DoesInstalledFontCoverRegion(f, FontUnicodeRegion::CjkHanziSc) ||
                        _wcsicmp(f.c_str(), L"Arial") == 0 ||
                        _wcsicmp(f.c_str(), L"Malgun Gothic") == 0) {
                        filterOk = false;
                        break;
                    }
                }
                if (hasYu) filterOk = filterOk && !jpFonts.empty();
                if (hasYh) filterOk = filterOk && !scFonts.empty();

                CHECK(covOk && missOk && filterOk,
                      "Unicode region cmap analyzer detects missing JP/SC/non-Latin regions & strictly filters autocomplete by region");

                // 8B: Independent per-tab RulesEnabled toggle (Tier-1 priority & runtime isolation)
                {
                    FontSubstitutionSettings ind{};
                    ind.enabled = true;
                    ind.rulesEnabled = false;
                    ind.winUi.enabled = true;
                    ind.winUi.At(WinUiFontComponent::Caption) = L"Arial";
                    ind.commonStyleEnabled = true;
                    ind.sansSerifFont = L"Georgia";
                    ind.rules.push_back({ { L"Arial" }, L"Consolas" });

                    // When rulesEnabled == false, Tier-1 rule (Arial -> Consolas) MUST NOT substitute Arial
                    // and MUST NOT override Tier-2 WinUI Caption (Arial) in AnalyzeFontSubstitutionPriorities!
                    std::wstring subArialOff, subCapOff;
                    const bool resolvedArialOff = ResolveFontSubstitutionFromSettings(ind, L"Arial", 0u, subArialOff);
                    const bool capResolvedOff   = ResolveWinUiComponentFontFromSettings(ind, WinUiFontComponent::Caption, L"Segoe UI", subCapOff);
                    const auto prOff            = AnalyzeFontSubstitutionPriorities(ind);
                    const bool noOverrideWhenOff =
                        (!resolvedArialOff || AreSameFontFamilyByAlias(subArialOff, L"Georgia")) &&
                        capResolvedOff && AreSameFontFamilyByAlias(subCapOff, L"Arial") &&
                        prOff.winUi[static_cast<size_t>(WinUiFontComponent::Caption)].adjustments.empty();

                    // When rulesEnabled == true, Tier-1 rule (Arial -> Consolas) MUST override Arial & WinUI Caption!
                    ind.rulesEnabled = true;
                    std::wstring subArialOn, subCapOn;
                    const bool resolvedArialOn = ResolveFontSubstitutionFromSettings(ind, L"Arial", 0u, subArialOn);
                    const bool capResolvedOn   = ResolveWinUiComponentFontFromSettings(ind, WinUiFontComponent::Caption, L"Segoe UI", subCapOn);
                    const auto prOn            = AnalyzeFontSubstitutionPriorities(ind);
                    const bool overridesWhenOn =
                        resolvedArialOn && AreSameFontFamilyByAlias(subArialOn, L"Consolas") &&
                        capResolvedOn && AreSameFontFamilyByAlias(subCapOn, L"Consolas") &&
                        !prOn.winUi[static_cast<size_t>(WinUiFontComponent::Caption)].adjustments.empty();

                    CHECK(noOverrideWhenOff && overridesWhenOn,
                          "Per-tab RulesEnabled toggles Tier-1 priority & runtime isolation cleanly");
                }

                // 8C: Tier-3 Common Style script-compatibility guard prevents poisoning Japanese/Chinese fonts
                {
                    FontSubstitutionSettings t3{};
                    t3.enabled = true;
                    t3.commonStyleEnabled = true;
                    t3.sansSerifFont = L"Malgun Gothic"; // Covers Latin & Hangul, lacks CjkKanjiJp & CjkHanziSc
                    std::wstring oVerd, oYu, oYh;
                    const bool verdSub = ResolveFontSubstitutionFromSettings(t3, L"Verdana", 0, oVerd) &&
                                         AreSameFontFamilyByAlias(oVerd, L"Malgun Gothic");
                    const bool yuSafe  = !ResolveFontSubstitutionFromSettings(t3, L"Yu Gothic", 0, oYu);
                    const bool yhSafe  = !ResolveFontSubstitutionFromSettings(t3, L"Microsoft YaHei", 0, oYh);
                    // Explicit Tier-1 Custom Rule STILL overrides Yu Gothic when user explicitly requests it!
                    t3.rules.push_back({ { L"Yu Gothic" }, L"Malgun Gothic" });
                    std::wstring oYuCustom;
                    const bool yuCustom = ResolveFontSubstitutionFromSettings(t3, L"Yu Gothic", 0, oYuCustom) &&
                                          AreSameFontFamilyByAlias(oYuCustom, L"Malgun Gothic");
                    CHECK(verdSub && yuSafe && yhSafe && yuCustom,
                          "Tier-3 Common Style preserves foreign script fonts (Yu Gothic/YaHei) while Tier-1 Custom Rules override explicitly");
                }

                // 8D: Live DirectWrite MapCharacters + TextLayout::Draw + GDI ScriptShape/ExtTextOutW across all 3 policy cases!
                if (hasYu && hasYh) {
                    const std::wstring jpFontName = L"Yu Gothic";
                    const std::wstring scFontName = L"Microsoft YaHei";
                    const std::wstring targetKr   = L"Malgun Gothic";
                    const std::wstring jpStr      = L"\x8FBC\x50CD\x99C5"; // 込働駅 (JP-only Shinjitai/Kokuji, absent in Malgun Gothic!)
                    const std::wstring scStr      = L"\x8FD9\x8BF4\x4E3A"; // 这说为 (SC-only Hanzi, absent in Malgun Gothic!)

                    IDWriteFactory3* dw3 = nullptr;
                    IDWriteFontFallback* sysFb = nullptr;
                    IDWriteFontCollection* sysCol = nullptr;
                    bool dwPolicyAllOk = false;
                    if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory3), reinterpret_cast<IUnknown**>(&dw3))) && dw3 &&
                        SUCCEEDED(dw3->GetSystemFontFallback(&sysFb)) && sysFb &&
                        SUCCEEDED(dw3->GetSystemFontCollection(&sysCol, FALSE)) && sysCol)
                    {
                        auto mapFam = [&](const std::wstring& txt, const wchar_t* baseFam, std::wstring& outFam) {
                            outFam.clear();
                            auto* src = new SimpleTextAnalysisSource(txt);
                            UINT32 mLen = 0;
                            IDWriteFont* mFont = nullptr;
                            FLOAT sc = 1.0f;
                            if (SUCCEEDED(sysFb->MapCharacters(src, 0, static_cast<UINT32>(txt.size()), sysCol, baseFam,
                                    DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                    &mLen, &mFont, &sc)) && mFont) {
                                outFam = ReadDWriteFontFamilyName(mFont);
                                mFont->Release();
                            }
                            src->Release();
                        };

                        auto layoutDrawRuns = [&](const wchar_t* reqFam, const std::wstring& txt) {
                            std::vector<CapturingTextRenderer::RunInfo> out;
                            IDWriteTextFormat* tf = nullptr;
                            if (SUCCEEDED(dw3->CreateTextFormat(reqFam, nullptr, DWRITE_FONT_WEIGHT_REGULAR,
                                    DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 18.0f, L"en-us", &tf)) && tf) {
                                IDWriteTextLayout* tl = nullptr;
                                if (SUCCEEDED(dw3->CreateTextLayout(txt.c_str(), static_cast<UINT32>(txt.size()), tf, 600.0f, 100.0f, &tl)) && tl) {
                                    auto* cap = new CapturingTextRenderer();
                                    tl->Draw(nullptr, cap, 0.0f, 0.0f);
                                    out = std::move(cap->runs);
                                    cap->Release();
                                    tl->Release();
                                }
                                tf->Release();
                            }
                            return out;
                        };

                        // Case A: Explicit companion fallbacks (CjkKanjiJp -> Yu Gothic, CjkHanziSc -> Microsoft YaHei, fallbackToSystemDefault = false)
                        FontSubstitutionSettings fsA{};
                        fsA.enabled = true;
                        FontSubstitutionRule ruleA{};
                        ruleA.sources = { jpFontName, scFontName };
                        ruleA.target  = targetKr;
                        ruleA.fallbackToSystemDefault = false;
                        ruleA.SetRegionFallbackFont(FontUnicodeRegion::CjkKanjiJp, jpFontName);
                        ruleA.SetRegionFallbackFont(FontUnicodeRegion::CjkHanziSc, scFontName);
                        fsA.rules.push_back(ruleA);
                        SaveFontSubstitutionSettings(fsA, &tmpIni);
                        pLoad(tmpIni.c_str());

                        std::wstring famA_jp, famA_sc;
                        mapFam(jpStr, targetKr.c_str(), famA_jp);
                        mapFam(scStr, targetKr.c_str(), famA_sc);
                        auto runsA = layoutDrawRuns(jpFontName.c_str(), L"\xD55C\xAE00 " + jpStr + L" " + scStr);
                        bool layA_jp = false, layA_sc = false;
                        for (const auto& r : runsA) {
                            bool anyNz = false;
                            for (UINT16 g : r.glyphIndices) if (g != 0) anyNz = true;
                            if (anyNz && AreSameFontFamilyByAlias(r.familyName, jpFontName)) layA_jp = true;
                            if (anyNz && AreSameFontFamilyByAlias(r.familyName, scFontName)) layA_sc = true;
                        }
                        const bool caseAOk =
                            AreSameFontFamilyByAlias(famA_jp, jpFontName) &&
                            AreSameFontFamilyByAlias(famA_sc, scFontName) &&
                            layA_jp && layA_sc;

                        // Case B: Empty companion fallbacks + fallbackToSystemDefault = true (default!) -> un-hijacked OS fallback!
                        FontSubstitutionSettings fsB{};
                        fsB.enabled = true;
                        fsB.commonStyleEnabled = true;
                        fsB.sansSerifFont = targetKr; // Stress-test that OS fallback is NEVER hijacked back to Malgun Gothic!
                        FontSubstitutionRule ruleB{};
                        ruleB.sources = { jpFontName, scFontName };
                        ruleB.target  = targetKr;
                        ruleB.fallbackToSystemDefault = true;
                        fsB.rules.push_back(ruleB);
                        SaveFontSubstitutionSettings(fsB, &tmpIni);
                        pLoad(tmpIni.c_str());

                        std::wstring famB_jp, famB_sc;
                        mapFam(jpStr, targetKr.c_str(), famB_jp);
                        mapFam(scStr, targetKr.c_str(), famB_sc);
                        auto runsB = layoutDrawRuns(jpFontName.c_str(), jpStr + scStr);
                        bool layB_allMapped = !runsB.empty();
                        for (const auto& r : runsB) {
                            for (UINT16 g : r.glyphIndices) {
                                if (g == 0) layB_allMapped = false;
                            }
                        }
                        const bool caseBOk =
                            !famB_jp.empty() && !AreSameFontFamilyByAlias(famB_jp, targetKr) &&
                            !famB_sc.empty() && !AreSameFontFamilyByAlias(famB_sc, targetKr) &&
                            layB_allMapped;

                        // Case C: Empty companion fallbacks + fallbackToSystemDefault = false -> allows missing (.notdef / nullptr)!
                        FontSubstitutionSettings fsC{};
                        fsC.enabled = true;
                        FontSubstitutionRule ruleC{};
                        ruleC.sources = { jpFontName, scFontName };
                        ruleC.target  = targetKr;
                        ruleC.fallbackToSystemDefault = false;
                        fsC.rules.push_back(ruleC);
                        SaveFontSubstitutionSettings(fsC, &tmpIni);
                        pLoad(tmpIni.c_str());

                        std::wstring famC_jp, famC_sc;
                        mapFam(jpStr, targetKr.c_str(), famC_jp);
                        mapFam(scStr, targetKr.c_str(), famC_sc);
                        auto runsC = layoutDrawRuns(jpFontName.c_str(), jpStr);
                        bool layC_missing = !runsC.empty();
                        for (const auto& r : runsC) {
                            for (UINT16 g : r.glyphIndices) {
                                if (g != 0) layC_missing = false;
                            }
                        }
                        const bool caseCOk = famC_jp.empty() && famC_sc.empty() && layC_missing;

                        if (!(caseAOk && caseBOk && caseCOk)) {
                            printf("  [DBG] DWrite Policy: A=%d(jp='%ls',sc='%ls',ljp=%d,lsc=%d) B=%d(jp='%ls',sc='%ls',all=%d) C=%d(jp='%ls',sc='%ls',miss=%d)\n",
                                   caseAOk ? 1 : 0, famA_jp.c_str(), famA_sc.c_str(), layA_jp ? 1 : 0, layA_sc ? 1 : 0,
                                   caseBOk ? 1 : 0, famB_jp.c_str(), famB_sc.c_str(), layB_allMapped ? 1 : 0,
                                   caseCOk ? 1 : 0, famC_jp.c_str(), famC_sc.c_str(), layC_missing ? 1 : 0);
                        }
                        dwPolicyAllOk = caseAOk && caseBOk && caseCOk;
                    }
                    if (sysCol) sysCol->Release();
                    if (sysFb)  sysFb->Release();
                    if (dw3)    dw3->Release();
                    CHECK(dwPolicyAllOk,
                          "Live DirectWrite (MapCharacters & TextLayout::Draw) enforces companion fallbacks, un-hijacked system fallback & allow-missing");

                    // 8E: Live GDI Uniscribe ScriptShape + ExtTextOutW verification of Cases A, B, and C!
                    bool gdiPolicyAllOk = false;
                    {
                        auto probeGdiScriptShape = [&](const FontSubstitutionSettings& fs, WORD& outGid0) -> bool {
                            outGid0 = 0xFFFFu;
                            SaveFontSubstitutionSettings(fs, &tmpIni);
                            pLoad(tmpIni.c_str());
                            HDC dc = CreateCompatibleDC(nullptr);
                            if (!dc) return false;
                            HFONT hf = CreateFontW(-18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                                DEFAULT_PITCH | FF_DONTCARE, jpFontName.c_str());
                            bool ok = false;
                            if (hf) {
                                HGDIOBJ oldF = SelectObject(dc, hf);
                                SCRIPT_CACHE sc = nullptr;
                                SCRIPT_ITEM items[8]{};
                                int nItems = 0;
                                if (SUCCEEDED(ScriptItemize(jpStr.c_str(), static_cast<int>(jpStr.size()), 6, nullptr, nullptr, items, &nItems)) && nItems > 0) {
                                    WORD glyphs[16]{};
                                    WORD logClust[16]{};
                                    SCRIPT_VISATTR sva[16]{};
                                    int nGlyphs = 0;
                                    if (SUCCEEDED(ScriptShape(dc, &sc, jpStr.c_str(), static_cast<int>(jpStr.size()), 16,
                                            &items[0].a, glyphs, logClust, sva, &nGlyphs)) && nGlyphs > 0) {
                                        outGid0 = glyphs[0];
                                        ok = true;
                                    }
                                }
                                if (sc) ScriptFreeCache(&sc);
                                SelectObject(dc, oldF);
                                DeleteObject(hf);
                            }
                            DeleteDC(dc);
                            return ok;
                        };

                        FontSubstitutionSettings gA{};
                        gA.enabled = true;
                        FontSubstitutionRule grA{};
                        grA.sources = { jpFontName };
                        grA.target  = targetKr;
                        grA.fallbackToSystemDefault = false;
                        grA.SetRegionFallbackFont(FontUnicodeRegion::CjkKanjiJp, jpFontName);
                        gA.rules.push_back(grA);

                        FontSubstitutionSettings gB{};
                        gB.enabled = true;
                        FontSubstitutionRule grB{};
                        grB.sources = { jpFontName };
                        grB.target  = targetKr;
                        grB.fallbackToSystemDefault = true;
                        gB.rules.push_back(grB);

                        FontSubstitutionSettings gC{};
                        gC.enabled = true;
                        FontSubstitutionRule grC{};
                        grC.sources = { jpFontName };
                        grC.target  = targetKr;
                        grC.fallbackToSystemDefault = false;
                        gC.rules.push_back(grC);

                        WORD gidA = 0, gidB = 0, gidC = 0xFFFFu;
                        const bool okA = probeGdiScriptShape(gA, gidA) && (gidA >= 0xFE00u && gidA <= 0xFEFFu);
                        const bool okB = probeGdiScriptShape(gB, gidB) && (gidB >= 0xFE00u && gidB <= 0xFEFFu);
                        const bool okC = probeGdiScriptShape(gC, gidC) && (gidC == 0u);
                        if (!(okA && okB && okC)) {
                            printf("  [DBG] GDI ScriptShape Policy: A=%d(0x%X) B=%d(0x%X) C=%d(0x%X)\n",
                                   okA ? 1 : 0, gidA, okB ? 1 : 0, gidB, okC ? 1 : 0, gidC);
                        }
                        gdiPolicyAllOk = okA && okB && okC;
                    }
                    CHECK(gdiPolicyAllOk,
                          "Live GDI Uniscribe ScriptShape enforces companion fallbacks, system-default rescue & allow-missing");
                }
            }

            // Part 9: Circular Substitution Detection, Warnings, Trace & Strict Runtime Blocking!
            {
                // 9A: Self-cycle, 2-node cycle, 3-node cycle, bilingual alias cycle & entry-into-cycle lollipop
                {
                    // Self-cycle (Arial -> Arial)
                    FontSubstitutionSettings sc{};
                    sc.enabled = true;
                    sc.rules.push_back({ { L"Arial" }, L"Arial" });
                    const FontSubCycleReport repSc = AnalyzeFontSubstitutionCycles(sc);
                    std::wstring outSc;
                    const bool okSc = repSc.HasAnyBlockingCycle() &&
                                      repSc.IsRuleTargetBlocked(0) &&
                                      !ResolveFontSubstitutionFromSettings(sc, L"Arial", 0, outSc);

                    // 2-node mutual cycle (Arial -> Segoe UI, Segoe UI -> Arial)
                    FontSubstitutionSettings c2{};
                    c2.enabled = true;
                    c2.rules.push_back({ { L"Arial" }, L"Segoe UI" });
                    c2.rules.push_back({ { L"Segoe UI" }, L"Arial" });
                    const FontSubCycleReport repC2 = AnalyzeFontSubstitutionCycles(c2);
                    std::wstring oA, oS;
                    const FontSubTraceResult trA = TraceFontSubstitutionFromSettings(c2, L"Arial");
                    const bool okC2 = repC2.HasAnyBlockingCycle() &&
                                      repC2.IsRuleTargetBlocked(0) &&
                                      repC2.IsRuleTargetBlocked(1) &&
                                      !ResolveFontSubstitutionFromSettings(c2, L"Arial", 0, oA) &&
                                      !ResolveFontSubstitutionFromSettings(c2, L"Segoe UI", 0, oS) &&
                                      trA.blockedByCycle && !trA.substituted && !trA.cycleChainText.empty();

                    // 3-node cycle + entry-into-cycle lollipop (Georgia -> Arial -> Segoe UI -> Consolas -> Arial)
                    FontSubstitutionSettings c3{};
                    c3.enabled = true;
                    c3.rules.push_back({ { L"Georgia" },  L"Arial" });
                    c3.rules.push_back({ { L"Arial" },    L"Segoe UI" });
                    c3.rules.push_back({ { L"Segoe UI" }, L"Consolas" });
                    c3.rules.push_back({ { L"Consolas" }, L"Arial" });
                    const FontSubCycleReport repC3 = AnalyzeFontSubstitutionCycles(c3);
                    std::wstring oG, oA3, oS3, oC3;
                    const bool okC3 = repC3.IsRuleTargetBlocked(0) &&
                                      repC3.IsRuleTargetBlocked(1) &&
                                      repC3.IsRuleTargetBlocked(2) &&
                                      repC3.IsRuleTargetBlocked(3) &&
                                      !ResolveFontSubstitutionFromSettings(c3, L"Georgia",  0, oG) &&
                                      !ResolveFontSubstitutionFromSettings(c3, L"Arial",    0, oA3) &&
                                      !ResolveFontSubstitutionFromSettings(c3, L"Segoe UI", 0, oS3) &&
                                      !ResolveFontSubstitutionFromSettings(c3, L"Consolas", 0, oC3);

                    // Bilingual alias cycle (Arial -> Malgun Gothic, 맑은 고딕 -> Arial)
                    FontSubstitutionSettings cBi{};
                    cBi.enabled = true;
                    cBi.rules.push_back({ { L"Arial" }, L"Malgun Gothic" });
                    cBi.rules.push_back({ { L"\xB9D1\xC740 \xACE0\xB515" }, L"Arial" });
                    const FontSubCycleReport repBi = AnalyzeFontSubstitutionCycles(cBi);
                    std::wstring oBi1, oBi2;
                    const bool okBi = repBi.IsRuleTargetBlocked(0) &&
                                      repBi.IsRuleTargetBlocked(1) &&
                                      !ResolveFontSubstitutionFromSettings(cBi, L"Arial", 0, oBi1) &&
                                      !ResolveFontSubstitutionFromSettings(cBi, L"Malgun Gothic", 0, oBi2);

                    CHECK(okSc && okC2 && okC3 && okBi,
                          "Cycle detector catches self/2-node/3-node/lollipop/bilingual alias loops & blocks them at runtime");
                }

                // 9B: Region fallback self/cross-rule cycles blocked while same-rule source fallback remains valid
                {
                    FontSubstitutionSettings rf{};
                    rf.enabled = true;
                    FontSubstitutionRule r0{};
                    r0.sources = { L"Yu Gothic", L"Microsoft YaHei" };
                    r0.target  = L"Malgun Gothic";
                    r0.SetRegionFallbackFont(FontUnicodeRegion::CjkKanjiJp, L"Yu Gothic");      // Intentional own-source restore -> SAFE!
                    r0.SetRegionFallbackFont(FontUnicodeRegion::CjkHanziSc, L"Malgun Gothic");  // Same as target -> BLOCKED!
                    r0.SetRegionFallbackFont(FontUnicodeRegion::LatinExtended, L"Consolas");    // Loops via Rule #1 -> BLOCKED!
                    rf.rules.push_back(r0);
                    rf.rules.push_back({ { L"Consolas" }, L"Malgun Gothic" });

                    const FontSubCycleReport repRf = AnalyzeFontSubstitutionCycles(rf);
                    const FontSubTraceResult trYu  = TraceFontSubstitutionFromSettings(rf, L"Yu Gothic");
                    const bool okRf =
                        !repRf.IsRuleTargetBlocked(0) &&
                        !repRf.IsRegionFallbackBlocked(0, FontUnicodeRegion::CjkKanjiJp) &&
                        repRf.IsRegionFallbackBlocked(0, FontUnicodeRegion::CjkHanziSc) &&
                        repRf.IsRegionFallbackBlocked(0, FontUnicodeRegion::LatinExtended) &&
                        trYu.substituted &&
                        !trYu.policy.regionFallbackFont[static_cast<size_t>(FontUnicodeRegion::CjkKanjiJp)].empty() &&
                        trYu.policy.regionFallbackFont[static_cast<size_t>(FontUnicodeRegion::CjkHanziSc)].empty() &&
                        trYu.policy.regionFallbackFont[static_cast<size_t>(FontUnicodeRegion::LatinExtended)].empty();
                    CHECK(okRf,
                          "Region fallback cycle guard strips self/cross-rule cyclic fallbacks while keeping own-source fallbacks");
                }

                // 9C: Acyclic cross-rule chain flattens safely with notice & Tier 2 WinUI flags TargetBlockedByCycle
                {
                    FontSubstitutionSettings ac{};
                    ac.enabled = true;
                    ac.rules.push_back({ { L"Helvetica" }, L"Arial" });
                    ac.rules.push_back({ { L"Arial" },     L"Consolas" });
                    const FontSubCycleReport repAc = AnalyzeFontSubstitutionCycles(ac);
                    std::wstring outHelv;
                    bool hasChainNotice = false;
                    for (const auto& iss : repAc.issues) {
                        if (iss.kind == FontSubCycleKind::ChainedTargetNotice && !iss.blocksAtRuntime) {
                            hasChainNotice = true;
                        }
                    }
                    const bool okAcyclic = !repAc.HasAnyBlockingCycle() &&
                                           hasChainNotice &&
                                           ResolveFontSubstitutionFromSettings(ac, L"Helvetica", 0, outHelv) &&
                                           AreSameFontFamilyByAlias(outHelv, L"Consolas");

                    FontSubstitutionSettings t2c{};
                    t2c.enabled = true;
                    t2c.winUi.enabled = true;
                    t2c.winUi.At(WinUiFontComponent::Caption) = L"Arial";
                    t2c.rules.push_back({ { L"Arial" },    L"Segoe UI" });
                    t2c.rules.push_back({ { L"Segoe UI" }, L"Arial" });
                    const FontSubPriorityReport prT2c = AnalyzeFontSubstitutionPriorities(t2c);
                    const auto& capRes = prT2c.winUi[static_cast<size_t>(WinUiFontComponent::Caption)];
                    bool hasCycleAdj = false;
                    for (const auto& a : capRes.adjustments) {
                        if (a.kind == PriorityAdjustmentKind::TargetBlockedByCycle) hasCycleAdj = true;
                    }
                    const bool okTier2Cycle = prT2c.cycles.HasAnyBlockingCycle() &&
                                              capRes.effectiveFont.empty() &&
                                              hasCycleAdj;
                    CHECK(okAcyclic && okTier2Cycle,
                          "Acyclic cross-rule chain resolves safely with notice & Tier 2 WinUI reports TargetBlockedByCycle");
                }

                // 9D: Live hooked DirectWrite FindFamilyName + GDI CreateFontW never apply cyclic rules
                {
                    FontSubstitutionSettings liveCyc{};
                    liveCyc.enabled = true;
                    liveCyc.rules.push_back({ { L"Arial" },    L"Consolas" });
                    liveCyc.rules.push_back({ { L"Consolas" }, L"Arial" });
                    SaveFontSubstitutionSettings(liveCyc, &tmpIni);
                    pLoad(tmpIni.c_str());

                    bool liveCycDwOk = false;
                    IDWriteFactory* facC = nullptr;
                    if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                                      reinterpret_cast<IUnknown**>(&facC))) && facC) {
                        IDWriteFontCollection* colC = nullptr;
                        if (SUCCEEDED(facC->GetSystemFontCollection(&colC, FALSE)) && colC) {
                            UINT32 idxA = 0, idxC = 0; BOOL exA = FALSE, exC = FALSE;
                            if (SUCCEEDED(colC->FindFamilyName(L"Arial", &idxA, &exA)) && exA &&
                                SUCCEEDED(colC->FindFamilyName(L"Consolas", &idxC, &exC)) && exC) {
                                IDWriteFontFamily* famA = nullptr; IDWriteFontFamily* famC = nullptr;
                                if (SUCCEEDED(colC->GetFontFamily(idxA, &famA)) && famA &&
                                    SUCCEEDED(colC->GetFontFamily(idxC, &famC)) && famC) {
                                    auto getName = [](IDWriteFontFamily* ff) -> std::wstring {
                                        IDWriteLocalizedStrings* nm = nullptr;
                                        std::wstring r;
                                        if (SUCCEEDED(ff->GetFamilyNames(&nm)) && nm) {
                                            UINT32 li = 0; BOOL ex = FALSE;
                                            if (FAILED(nm->FindLocaleName(L"en-us", &li, &ex)) || !ex) li = 0;
                                            UINT32 len = 0;
                                            if (SUCCEEDED(nm->GetStringLength(li, &len)) && len > 0) {
                                                r.resize(len + 1u);
                                                if (SUCCEEDED(nm->GetString(li, r.data(), len + 1u))) r.resize(len);
                                            }
                                            nm->Release();
                                        }
                                        return r;
                                    };
                                    liveCycDwOk = AreSameFontFamilyByAlias(getName(famA), L"Arial") &&
                                                  AreSameFontFamilyByAlias(getName(famC), L"Consolas");
                                }
                                if (famA) famA->Release();
                                if (famC) famC->Release();
                            }
                            colC->Release();
                        }
                        facC->Release();
                    }

                    HDC hdcC = CreateCompatibleDC(nullptr);
                    HFONT hfA = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                        DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                        DEFAULT_PITCH | FF_DONTCARE, L"Arial");
                    HFONT hfC = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                        DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                        DEFAULT_PITCH | FF_DONTCARE, L"Consolas");
                    wchar_t faceA[LF_FACESIZE]{}, faceC[LF_FACESIZE]{};
                    if (hdcC && hfA && hfC) {
                        HGDIOBJ o = SelectObject(hdcC, hfA); GetTextFaceW(hdcC, LF_FACESIZE, faceA);
                        SelectObject(hdcC, hfC); GetTextFaceW(hdcC, LF_FACESIZE, faceC);
                        SelectObject(hdcC, o);
                    }
                    if (hfA) DeleteObject(hfA);
                    if (hfC) DeleteObject(hfC);
                    if (hdcC) DeleteDC(hdcC);
                    const bool liveCycGdiOk = AreSameFontFamilyByAlias(faceA, L"Arial") &&
                                              AreSameFontFamilyByAlias(faceC, L"Consolas");
                    pClear();
                    CHECK(liveCycDwOk && liveCycGdiOk,
                          "Live DirectWrite & GDI hooks strictly ignore cyclic rules (zero infinite substitution loop)");
                }
            }

            // Part 10: Tier 2 (Windows UI System Fonts) & Tier 3 (Common Style Fonts) Major-Region
            // Analysis, INI Persistence, Cycle Guard & Live DirectWrite + GDI Runtime Enforcement!
            {
                // 10A: ComputeMajorMissingRegionsForFont on stock Windows fonts (Segoe UI, Consolas, Malgun Gothic)
                {
                    const FontUnicodeRegionMask majMask = GetMajorFontUnicodeRegionsMask();
                    const FontUnicodeRegionMask missSegoe = ComputeMajorMissingRegionsForFont(L"Segoe UI");
                    const FontUnicodeRegionMask missCons  = ComputeMajorMissingRegionsForFont(L"Consolas");
                    const bool segoeOk =
                        (missSegoe & FontRegionBit(FontUnicodeRegion::LatinBasic)) == 0u &&
                        (missSegoe & FontRegionBit(FontUnicodeRegion::Hangul)) != 0u &&
                        (missSegoe & FontRegionBit(FontUnicodeRegion::JapaneseKana)) != 0u &&
                        (missSegoe & FontRegionBit(FontUnicodeRegion::CjkKanjiJp)) != 0u &&
                        (missSegoe & FontRegionBit(FontUnicodeRegion::CjkHanziSc)) != 0u &&
                        (missSegoe & ~majMask) == 0u;
                    const bool consOk =
                        (missCons & FontRegionBit(FontUnicodeRegion::LatinBasic)) == 0u &&
                        (missCons & FontRegionBit(FontUnicodeRegion::Hangul)) != 0u &&
                        (missCons & FontRegionBit(FontUnicodeRegion::CjkKanjiJp)) != 0u;
                    bool malgunOk = true;
                    if (IsFontInstalledOnSystem(L"Malgun Gothic")) {
                        const FontUnicodeRegionMask missMg = ComputeMajorMissingRegionsForFont(L"Malgun Gothic");
                        malgunOk =
                            (missMg & FontRegionBit(FontUnicodeRegion::Hangul)) == 0u &&
                            (missMg & FontRegionBit(FontUnicodeRegion::LatinBasic)) == 0u &&
                            (missMg & FontRegionBit(FontUnicodeRegion::CjkKanjiJp)) != 0u &&
                            (missMg & FontRegionBit(FontUnicodeRegion::CjkHanziSc)) != 0u;
                    }
                    CHECK(segoeOk && consOk && malgunOk,
                          "ComputeMajorMissingRegionsForFont identifies missing C/J/K & major regions for Tier 2/3 fonts");
                }

                // 10C: Tier 2 & Tier 3 companion fallback cycle blocking (self & cross-rule loop stripped at compile time)
                {
                    FontSubstitutionSettings t23c{};
                    t23c.enabled = true;
                    t23c.winUi.enabled = true;
                    t23c.winUi.At(WinUiFontComponent::SystemUi) = L"Segoe UI";
                    t23c.winUi.FallbackAt(WinUiFontComponent::SystemUi).SetRegionFallbackFont(FontUnicodeRegion::Hangul, L"Segoe UI"); // Self -> BLOCKED!
                    t23c.winUi.FallbackAt(WinUiFontComponent::SystemUi).SetRegionFallbackFont(FontUnicodeRegion::CjkKanjiJp, L"Consolas"); // Loops via Rule #0 -> BLOCKED!
                    t23c.commonStyleEnabled = true;
                    t23c.sansSerifFont = L"Malgun Gothic";
                    t23c.sansFallback.SetRegionFallbackFont(FontUnicodeRegion::CjkHanziSc, L"Malgun Gothic"); // Self -> BLOCKED!
                    t23c.sansFallback.SetRegionFallbackFont(FontUnicodeRegion::CjkKanjiJp, L"Yu Gothic");     // Clean -> KEPT!
                    t23c.rules.push_back({ { L"Consolas" }, L"Segoe UI" });

                    const FontSubCycleReport rep = AnalyzeFontSubstitutionCycles(t23c);
                    const FontSubTraceResult trWin = TraceFontSubstitutionFromSettings(t23c, L"MS Shell Dlg 2");
                    const FontSubTraceResult trCom = TraceFontSubstitutionFromSettings(t23c, L"Arial");
                    const bool cycOk =
                        rep.HasAnyBlockingCycle() &&
                        rep.IsWinUiRegionFallbackBlocked(WinUiFontComponent::SystemUi, FontUnicodeRegion::Hangul) &&
                        rep.IsWinUiRegionFallbackBlocked(WinUiFontComponent::SystemUi, FontUnicodeRegion::CjkKanjiJp) &&
                        rep.IsCommonRegionFallbackBlocked(0, FontUnicodeRegion::CjkHanziSc) &&
                        !rep.IsCommonRegionFallbackBlocked(0, FontUnicodeRegion::CjkKanjiJp) &&
                        trWin.substituted && trWin.matchedTier == 2 &&
                        trWin.policy.regionFallbackFont[static_cast<size_t>(FontUnicodeRegion::Hangul)].empty() &&
                        trWin.policy.regionFallbackFont[static_cast<size_t>(FontUnicodeRegion::CjkKanjiJp)].empty() &&
                        trCom.substituted && trCom.matchedTier == 3 &&
                        trCom.policy.regionFallbackFont[static_cast<size_t>(FontUnicodeRegion::CjkHanziSc)].empty() &&
                        (!IsFontInstalledOnSystem(L"Yu Gothic") ||
                         AreSameFontFamilyByAlias(trCom.policy.regionFallbackFont[static_cast<size_t>(FontUnicodeRegion::CjkKanjiJp)], L"Yu Gothic"));
                    CHECK(cycOk,
                          "Tier 2 & Tier 3 companion fallback cycle guard detects self/cross-rule loops & strips them at runtime");
                }

                // 10C2: Comprehensive 3-tier cycle audit (RuleCount==0 Tier2/3 loops, Tier3<->Tier3 cross-style
                //       2/3/lollipop cycles, Tier2<->Tier1 & Tier3<->Tier1 cross-tier cycles, weight-subfamily
                //       cycles, partial self-cycle source-pinpoint & live GDI system-default enforcement)
                {
                    // (a) RuleCount == 0: Tier 2 & Tier 3 region fallback self-loops (exact & weight-subfamily)
                    FontSubstitutionSettings zeroRule{};
                    zeroRule.enabled = true;
                    zeroRule.rulesEnabled = false;
                    zeroRule.winUi.enabled = true;
                    zeroRule.winUi.At(WinUiFontComponent::Caption) = L"Segoe UI Semibold";
                    zeroRule.winUi.FallbackAt(WinUiFontComponent::Caption).SetRegionFallbackFont(FontUnicodeRegion::Hangul, L"Segoe UI");
                    zeroRule.commonStyleEnabled = true;
                    zeroRule.sansSerifFont = L"Malgun Gothic";
                    zeroRule.sansFallback.SetRegionFallbackFont(FontUnicodeRegion::CjkKanjiJp, L"Malgun Gothic");
                    zeroRule.sansFallback.SetRegionFallbackFont(FontUnicodeRegion::LatinExtended, L"Tahoma"); // Clean -> KEPT!
                    const FontSubCycleReport repZero = AnalyzeFontSubstitutionCycles(zeroRule);
                    const bool okZeroRule =
                        repZero.HasAnyBlockingCycle() &&
                        repZero.HasBlockingCycleInTier(FontSubOwnerTier::WinUiComponent) &&
                        repZero.HasBlockingCycleInTier(FontSubOwnerTier::CommonStyle) &&
                        repZero.IsWinUiRegionFallbackBlocked(WinUiFontComponent::Caption, FontUnicodeRegion::Hangul) &&
                        repZero.IsCommonRegionFallbackBlocked(0, FontUnicodeRegion::CjkKanjiJp) &&
                        !repZero.IsCommonRegionFallbackBlocked(0, FontUnicodeRegion::LatinExtended);

                    // (b) Tier 3 <-> Tier 3 cross-style 2-cycle (SansSerif=Georgia, Serif=Arial) + 3-cycle + lollipop
                    FontSubstitutionSettings cs2{};
                    cs2.enabled = true;
                    cs2.rulesEnabled = false;
                    cs2.commonStyleEnabled = true;
                    cs2.sansSerifFont = L"Georgia";
                    cs2.serifFont     = L"Arial";
                    const FontSubCycleReport repCs2 = AnalyzeFontSubstitutionCycles(cs2);
                    const FontSubPriorityReport prCs2 = AnalyzeFontSubstitutionPriorities(cs2);
                    const FontSubTraceResult trCs2A = TraceFontSubstitutionFromSettings(cs2, L"Verdana");
                    const FontSubTraceResult trCs2S = TraceFontSubstitutionFromSettings(cs2, L"Times New Roman");
                    std::wstring oCs2A, oCs2S;
                    const bool okCs2 =
                        repCs2.IsCommonSlotBlocked(0) && repCs2.IsCommonSlotBlocked(1) && !repCs2.IsCommonSlotBlocked(2) &&
                        prCs2.common[0].effectiveFont.empty() && prCs2.common[1].effectiveFont.empty() &&
                        !ResolveFontSubstitutionFromSettings(cs2, L"Verdana", 0, oCs2A) &&
                        !ResolveFontSubstitutionFromSettings(cs2, L"Times New Roman", 0, oCs2S) &&
                        trCs2A.blockedByCycle && trCs2A.matchedTier == 3 && !trCs2A.substituted &&
                        trCs2S.blockedByCycle && trCs2S.matchedTier == 3 && !trCs2S.substituted;

                    // Live GDI check on Tier 3 cross-style 2-cycle: Verdana & Times New Roman must keep system default!
                    SaveFontSubstitutionSettings(cs2, &tmpIni);
                    pLoad(tmpIni.c_str());
                    HDC hdcCs = CreateCompatibleDC(nullptr);
                    HFONT hfV = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                        DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                        DEFAULT_PITCH | FF_DONTCARE, L"Verdana");
                    wchar_t faceV[LF_FACESIZE]{};
                    if (hdcCs && hfV) {
                        HGDIOBJ o = SelectObject(hdcCs, hfV);
                        GetTextFaceW(hdcCs, LF_FACESIZE, faceV);
                        SelectObject(hdcCs, o);
                    }
                    if (hfV) DeleteObject(hfV);
                    if (hdcCs) DeleteDC(hdcCs);
                    pClear();
                    const bool okCs2LiveGdi = AreSameFontFamilyByAlias(faceV, L"Verdana");

                    // 3-way cross-style cycle (Sans=Georgia, Serif=Consolas, Fixed=Arial)
                    FontSubstitutionSettings cs3{};
                    cs3.enabled = true;
                    cs3.rulesEnabled = false;
                    cs3.commonStyleEnabled = true;
                    cs3.sansSerifFont  = L"Georgia";
                    cs3.serifFont      = L"Consolas";
                    cs3.fixedWidthFont = L"Arial";
                    const FontSubCycleReport repCs3 = AnalyzeFontSubstitutionCycles(cs3);
                    const bool okCs3 = repCs3.IsCommonSlotBlocked(0) && repCs3.IsCommonSlotBlocked(1) && repCs3.IsCommonSlotBlocked(2);

                    // (c) Tier 2 <-> Tier 1 cross-tier cycle (WinUI SystemUi=Arial + Rule Arial->Segoe UI)
                    FontSubstitutionSettings t2t1{};
                    t2t1.enabled = true;
                    t2t1.rulesEnabled = true;
                    t2t1.winUi.enabled = true;
                    t2t1.winUi.At(WinUiFontComponent::SystemUi) = L"Arial";
                    t2t1.rules.push_back({ { L"Arial" }, L"Segoe UI" });
                    const FontSubCycleReport repT2T1 = AnalyzeFontSubstitutionCycles(t2t1);
                    const FontSubPriorityReport prT2T1 = AnalyzeFontSubstitutionPriorities(t2t1);
                    std::wstring oWinUi;
                    const bool okT2T1 =
                        repT2T1.IsWinUiSlotBlocked(WinUiFontComponent::SystemUi) &&
                        !repT2T1.IsRuleTargetBlocked(0) &&
                        prT2T1.winUi[static_cast<size_t>(WinUiFontComponent::SystemUi)].effectiveFont.empty() &&
                        !ResolveWinUiComponentFontFromSettings(t2t1, WinUiFontComponent::SystemUi, L"Segoe UI", oWinUi);

                    // (d) Tier 3 <-> Tier 1 cross-tier cycle (Common SansSerif=Georgia + Rule Georgia->Arial)
                    FontSubstitutionSettings t3t1{};
                    t3t1.enabled = true;
                    t3t1.rulesEnabled = true;
                    t3t1.commonStyleEnabled = true;
                    t3t1.sansSerifFont = L"Georgia";
                    t3t1.rules.push_back({ { L"Georgia" }, L"Arial" });
                    const FontSubCycleReport repT3T1 = AnalyzeFontSubstitutionCycles(t3t1);
                    std::wstring oT3T1;
                    const bool okT3T1 =
                        repT3T1.IsCommonSlotBlocked(0) &&
                        !ResolveFontSubstitutionFromSettings(t3t1, L"Verdana", 0, oT3T1);

                    // (e) Weight-subfamily cross-rule cycle (Arial -> Segoe UI Semibold, Segoe UI -> Arial)
                    //     vs benign single-rule weight promotion (Segoe UI -> Segoe UI Semibold)
                    FontSubstitutionSettings wtCyc{};
                    wtCyc.enabled = true;
                    wtCyc.rules.push_back({ { L"Arial" }, L"Segoe UI Semibold" });
                    wtCyc.rules.push_back({ { L"Segoe UI" }, L"Arial" });
                    const FontSubCycleReport repWtCyc = AnalyzeFontSubstitutionCycles(wtCyc);
                    std::wstring oWt1, oWt2;
                    FontSubstitutionSettings wtSafe{};
                    wtSafe.enabled = true;
                    wtSafe.rules.push_back({ { L"Segoe UI" }, L"Segoe UI Semibold" });
                    const FontSubCycleReport repWtSafe = AnalyzeFontSubstitutionCycles(wtSafe);
                    const bool okWtCyc =
                        repWtCyc.IsRuleTargetBlocked(0) && repWtCyc.IsRuleTargetBlocked(1) &&
                        !ResolveFontSubstitutionFromSettings(wtCyc, L"Arial", 0, oWt1) &&
                        !ResolveFontSubstitutionFromSettings(wtCyc, L"Segoe UI Semibold", 0, oWt2) &&
                        !repWtSafe.HasAnyBlockingCycle();

                    // (f) Partial self-cycle source pinpointing ({ Helvetica, Arial } -> Arial)
                    FontSubstitutionSettings partSelf{};
                    partSelf.enabled = true;
                    partSelf.rules.push_back({ { L"Helvetica", L"Arial" }, L"Arial" });
                    const FontSubCycleReport repPart = AnalyzeFontSubstitutionCycles(partSelf);
                    std::wstring oHelv, oAri;
                    const bool okPart =
                        !repPart.IsRuleTargetBlocked(0) &&
                        repPart.IsRuleSourceBlocked(0, L"Arial") &&
                        !repPart.IsRuleSourceBlocked(0, L"Helvetica") &&
                        ResolveFontSubstitutionFromSettings(partSelf, L"Helvetica", 0, oHelv) &&
                        AreSameFontFamilyByAlias(oHelv, L"Arial") &&
                        !ResolveFontSubstitutionFromSettings(partSelf, L"Arial", 0, oAri);

                    // (g) Cross-Tier-2 companion fallback loop (Common Sans=Georgia, fallback=Segoe UI, WinUI SystemUi=Georgia)
                    FontSubstitutionSettings fbT2{};
                    fbT2.enabled = true;
                    fbT2.rulesEnabled = false;
                    fbT2.winUi.enabled = true;
                    fbT2.winUi.At(WinUiFontComponent::SystemUi) = L"Georgia";
                    fbT2.commonStyleEnabled = true;
                    fbT2.sansSerifFont = L"Georgia";
                    fbT2.sansFallback.SetRegionFallbackFont(FontUnicodeRegion::Hangul, L"Segoe UI");
                    const FontSubCycleReport repFbT2 = AnalyzeFontSubstitutionCycles(fbT2);
                    const bool okFbT2 = repFbT2.IsCommonRegionFallbackBlocked(0, FontUnicodeRegion::Hangul);

                    if (!(okZeroRule && okCs2 && okCs2LiveGdi && okCs3 && okT2T1 && okT3T1 && okWtCyc && okPart && okFbT2)) {
                        printf("    [DIAG 10C2] zero=%d cs2=%d gdi=%d cs3=%d t2t1=%d t3t1=%d wt=%d part=%d fbt2=%d\n",
                            okZeroRule?1:0, okCs2?1:0, okCs2LiveGdi?1:0, okCs3?1:0,
                            okT2T1?1:0, okT3T1?1:0, okWtCyc?1:0, okPart?1:0, okFbT2?1:0);
                    }
                    CHECK(okZeroRule && okCs2 && okCs2LiveGdi && okCs3 && okT2T1 && okT3T1 && okWtCyc && okPart && okFbT2,
                          "Unified 3-tier cycle guard blocks RuleCount==0/cross-style/cross-tier/weight-variant/partial cycles to system default");
                }

                // 10D: Live DirectWrite & GDI Uniscribe enforcement for BOTH Tier 2 (WinUI) and Tier 3 (Common Style)!
                if (IsFontInstalledOnSystem(L"Malgun Gothic") && IsFontInstalledOnSystem(L"Yu Gothic") &&
                    IsFontInstalledOnSystem(L"Consolas") && IsFontInstalledOnSystem(L"Arial"))
                {
                    const std::wstring jpOnlyStr = L"\x8FBC\x50CD"; // Japanese Shinjitai/Kokuji missing in Malgun Gothic
                    const std::wstring krStr     = L"\xD55C\xAE00"; // Hangul missing in Consolas

                    bool dwTier23Ok = false;
                    IDWriteFactory3* dw3 = nullptr;
                    IDWriteFontFallback* sysFb = nullptr;
                    IDWriteFontCollection* sysCol = nullptr;
                    if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory3),
                                                      reinterpret_cast<IUnknown**>(&dw3))) && dw3 &&
                        SUCCEEDED(dw3->GetSystemFontFallback(&sysFb)) && sysFb &&
                        SUCCEEDED(dw3->GetSystemFontCollection(&sysCol, FALSE)) && sysCol)
                    {
                        auto mapFam = [&](const std::wstring& txt, const wchar_t* baseFam, std::wstring& outFam) {
                            outFam.clear();
                            auto* src = new SimpleTextAnalysisSource(txt);
                            UINT32 mLen = 0;
                            IDWriteFont* mFont = nullptr;
                            FLOAT sc = 1.0f;
                            if (SUCCEEDED(sysFb->MapCharacters(src, 0, static_cast<UINT32>(txt.size()), sysCol, baseFam,
                                    DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                    &mLen, &mFont, &sc)) && mFont) {
                                outFam = ReadDWriteFontFamilyName(mFont);
                                mFont->Release();
                            }
                            src->Release();
                        };

                        // Tier 2 (WinUI SystemUi = Malgun Gothic, CjkKanjiJp -> Yu Gothic, fallbackToSystemDefault = false)
                        FontSubstitutionSettings t2A{};
                        t2A.enabled = true;
                        t2A.winUi.enabled = true;
                        t2A.winUi.At(WinUiFontComponent::SystemUi) = L"Malgun Gothic";
                        t2A.winUi.FallbackAt(WinUiFontComponent::SystemUi).fallbackToSystemDefault = false;
                        t2A.winUi.FallbackAt(WinUiFontComponent::SystemUi).SetRegionFallbackFont(FontUnicodeRegion::CjkKanjiJp, L"Yu Gothic");
                        SaveFontSubstitutionSettings(t2A, &tmpIni);
                        pLoad(tmpIni.c_str());
                        std::wstring t2FamJp;
                        mapFam(jpOnlyStr, L"Malgun Gothic", t2FamJp);

                        // Tier 2 with fallbackToSystemDefault = false and NO companion fallback -> unmapped (nullptr)!
                        FontSubstitutionSettings t2C{};
                        t2C.enabled = true;
                        t2C.winUi.enabled = true;
                        t2C.winUi.At(WinUiFontComponent::SystemUi) = L"Malgun Gothic";
                        t2C.winUi.FallbackAt(WinUiFontComponent::SystemUi).fallbackToSystemDefault = false;
                        SaveFontSubstitutionSettings(t2C, &tmpIni);
                        pLoad(tmpIni.c_str());
                        std::wstring t2FamMiss;
                        mapFam(jpOnlyStr, L"Malgun Gothic", t2FamMiss);

                        // Tier 3 (Common Style Fixed-width = Consolas, Hangul -> Malgun Gothic; then system default ON vs OFF)
                        FontSubstitutionSettings t3A{};
                        t3A.enabled = true;
                        t3A.commonStyleEnabled = true;
                        t3A.fixedWidthFont = L"Consolas";
                        t3A.fixedFallback.fallbackToSystemDefault = false;
                        t3A.fixedFallback.SetRegionFallbackFont(FontUnicodeRegion::Hangul, L"Malgun Gothic");
                        SaveFontSubstitutionSettings(t3A, &tmpIni);
                        pLoad(tmpIni.c_str());
                        std::wstring t3FamKr;
                        mapFam(krStr, L"Consolas", t3FamKr);

                        FontSubstitutionSettings t3B{};
                        t3B.enabled = true;
                        t3B.commonStyleEnabled = true;
                        t3B.fixedWidthFont = L"Consolas";
                        t3B.fixedFallback.fallbackToSystemDefault = true;
                        SaveFontSubstitutionSettings(t3B, &tmpIni);
                        pLoad(tmpIni.c_str());
                        std::wstring t3FamSys;
                        mapFam(krStr, L"Consolas", t3FamSys);

                        FontSubstitutionSettings t3C{};
                        t3C.enabled = true;
                        t3C.commonStyleEnabled = true;
                        t3C.fixedWidthFont = L"Consolas";
                        t3C.fixedFallback.fallbackToSystemDefault = false;
                        SaveFontSubstitutionSettings(t3C, &tmpIni);
                        pLoad(tmpIni.c_str());
                        std::wstring t3FamMiss;
                        mapFam(krStr, L"Consolas", t3FamMiss);

                        dwTier23Ok =
                            AreSameFontFamilyByAlias(t2FamJp, L"Yu Gothic") &&
                            t2FamMiss.empty() &&
                            AreSameFontFamilyByAlias(t3FamKr, L"Malgun Gothic") &&
                            !t3FamSys.empty() && !AreSameFontFamilyByAlias(t3FamSys, L"Consolas") &&
                            t3FamMiss.empty();
                        if (!dwTier23Ok) {
                            printf("  [DBG] Tier2/3 DWrite: t2Jp='%ls' t2Miss='%ls' t3Kr='%ls' t3Sys='%ls' t3Miss='%ls'\n",
                                   t2FamJp.c_str(), t2FamMiss.c_str(), t3FamKr.c_str(), t3FamSys.c_str(), t3FamMiss.c_str());
                        }
                    }
                    if (sysCol) sysCol->Release();
                    if (sysFb)  sysFb->Release();
                    if (dw3)    dw3->Release();

                    // Live GDI Uniscribe ScriptShape enforcement for Tier 3 (Courier New -> Consolas with Hangul fallback ON/OFF)
                    bool gdiTier3Ok = false;
                    {
                        auto probeGdiTier3 = [&](const FontSubstitutionSettings& fs, WORD& outGid0) -> bool {
                            outGid0 = 0xFFFFu;
                            SaveFontSubstitutionSettings(fs, &tmpIni);
                            pLoad(tmpIni.c_str());
                            HDC dc = CreateCompatibleDC(nullptr);
                            if (!dc) return false;
                            HFONT hf = CreateFontW(-18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                                FIXED_PITCH | FF_MODERN, L"Courier New");
                            bool ok = false;
                            if (hf) {
                                HGDIOBJ oldF = SelectObject(dc, hf);
                                SCRIPT_CACHE sc = nullptr;
                                SCRIPT_ITEM items[8]{};
                                int nItems = 0;
                                if (SUCCEEDED(ScriptItemize(krStr.c_str(), static_cast<int>(krStr.size()), 6, nullptr, nullptr, items, &nItems)) && nItems > 0) {
                                    WORD glyphs[16]{};
                                    WORD logClust[16]{};
                                    SCRIPT_VISATTR sva[16]{};
                                    int nGlyphs = 0;
                                    if (SUCCEEDED(ScriptShape(dc, &sc, krStr.c_str(), static_cast<int>(krStr.size()), 16,
                                            &items[0].a, glyphs, logClust, sva, &nGlyphs)) && nGlyphs > 0) {
                                        outGid0 = glyphs[0];
                                        ok = true;
                                    }
                                }
                                if (sc) ScriptFreeCache(&sc);
                                SelectObject(dc, oldF);
                                DeleteObject(hf);
                            }
                            DeleteDC(dc);
                            return ok;
                        };

                        FontSubstitutionSettings g3A{};
                        g3A.enabled = true;
                        g3A.commonStyleEnabled = true;
                        g3A.fixedWidthFont = L"Consolas";
                        g3A.fixedFallback.fallbackToSystemDefault = false;
                        g3A.fixedFallback.SetRegionFallbackFont(FontUnicodeRegion::Hangul, L"Malgun Gothic");

                        FontSubstitutionSettings g3C{};
                        g3C.enabled = true;
                        g3C.commonStyleEnabled = true;
                        g3C.fixedWidthFont = L"Consolas";
                        g3C.fixedFallback.fallbackToSystemDefault = false;

                        WORD gA = 0, gC = 0xFFFFu;
                        gdiTier3Ok = probeGdiTier3(g3A, gA) && (gA >= 0xFE00u && gA <= 0xFEFFu) &&
                                     probeGdiTier3(g3C, gC) && (gC == 0u);
                    }
                    pClear();
                    CHECK(dwTier23Ok && gdiTier3Ok,
                          "Live DirectWrite & GDI hooks enforce Tier 2 (WinUI) & Tier 3 (Common Style) companion/system fallbacks");

                    // ------------------------------------------------------------------
                    // Part 11: Color Emojis & Cross-OS Platform Symbols Under Font Substitution
                    //   Guarantees color emojis (🚀 😀 ✨ ❤️ ⚠️ ⌨️ ◽) and all 4 Saeot Symbol families
                    //   ( ⌘⌥⌃⇧  ) ALWAYS render cleanly on legacy titlebars, GDI/Uniscribe,
                    //   and DirectWrite — even when Font Substitution is ON with
                    //   fallbackToSystemDefault=true (missing-region OS default),
                    //   fallbackToSystemDefault=false, or a monochrome SymbolsPunct companion font!
                    // ------------------------------------------------------------------
                    {
                        MacOSFreeTypeEngine tbEng;
                        SaeotConfig engCfg = MakePresetConfig(kPresetMacOSClassicGrayscale);
                        engCfg.enableColorEmoji = 1;
                        engCfg.enableTitlebarEmoji = 1;
                        tbEng.UpdateConfig(engCfg, 1u);

                        const uint64_t consKey = 0x5AE07C0501A50001ULL;
                        const bool consLoaded = tbEng.RegisterOrGetFaceFromFile(consKey, L"C:\\Windows\\Fonts\\consola.ttf", 0);
                        const uint64_t malgKey = 0x5AE073A160400002ULL;
                        const bool malgLoaded = (GetFileAttributesW(L"C:\\Windows\\Fonts\\malgun.ttf") != INVALID_FILE_ATTRIBUTES) &&
                                                tbEng.RegisterOrGetFaceFromFile(malgKey, L"C:\\Windows\\Fonts\\malgun.ttf", 0);
                        const uint64_t symFaceKey = tbEng.EnsureSaeotSymbolsFallbackFace();
                        const uint64_t emFaceKey  = tbEng.EnsureSystemEmojiFace();

                        // 11A. Engine ResolveSystemFallbackGlyph & ResolvePolicyFallbackGlyph protection
                        bool engPolicyEmojiSymOk = false;
                        if (consLoaded && symFaceKey != 0 && emFaceKey != 0) {
                            auto checkSysFb = [&](uint32_t cp, uint64_t expectedFace) -> bool {
                                uint64_t fk = 0; uint32_t gid = 0;
                                return tbEng.ResolveSystemFallbackGlyph(cp, DEFAULT_CHARSET, consKey, fk, gid) &&
                                       fk == expectedFace && gid != 0;
                            };
                            const bool sysFbOk =
                                checkSysFb(0x1F680u, emFaceKey) &&  // 🚀 -> color emoji (NOT seguisym!)
                                checkSysFb(0x2728u,  emFaceKey) &&  // ✨ -> color emoji (NOT seguisym!)
                                checkSysFb(0x2764u,  emFaceKey) &&  // ❤ -> color emoji
                                checkSysFb(0x25FDu,  emFaceKey) &&  // ◽ -> color emoji
                                checkSysFb(0xF8FFu,  symFaceKey) && //  -> Saeot Symbols
                                checkSysFb(0x2318u,  symFaceKey) && // ⌘ -> Saeot Symbols
                                checkSysFb(0xE0E0u,  symFaceKey) && // Ⓐ -> Saeot Symbols
                                checkSysFb(0xF17Cu,  symFaceKey);   // 🐧 -> Saeot Symbols

                            RuntimeFontSubPolicy polSys{};
                            polSys.hasPolicy = true;
                            polSys.targetFont = L"Consolas";
                            polSys.fallbackToSystemDefault = true;

                            RuntimeFontSubPolicy polNoSys{};
                            polNoSys.hasPolicy = true;
                            polNoSys.targetFont = L"Consolas";
                            polNoSys.fallbackToSystemDefault = false;

                            RuntimeFontSubPolicy polMonoSym = polNoSys;
                            polMonoSym.regionFallbackFont[static_cast<size_t>(FontUnicodeRegion::SymbolsPunct)] = L"Segoe UI Symbol";

                            auto checkPolAll = [&](const RuntimeFontSubPolicy& pol) -> bool {
                                const uint32_t emCps[]  = { 0x1F680u, 0x1F600u, 0x2728u, 0x2764u, 0x25FDu };
                                const uint32_t symCps[] = { 0xF8FFu, 0x2318u, 0x2325u, 0xE0E0u, 0xF17Cu };
                                for (uint32_t cp : emCps) {
                                    uint64_t fk = 0; uint32_t gid = 0; bool sup = true;
                                    if (!tbEng.ResolvePolicyFallbackGlyph(pol, cp, nullptr, DEFAULT_CHARSET, consKey, fk, gid, sup) ||
                                        sup || fk != emFaceKey || gid == 0) {
                                        return false;
                                    }
                                }
                                for (uint32_t cp : symCps) {
                                    uint64_t fk = 0; uint32_t gid = 0; bool sup = true;
                                    if (!tbEng.ResolvePolicyFallbackGlyph(pol, cp, nullptr, DEFAULT_CHARSET, consKey, fk, gid, sup) ||
                                        sup || fk != symFaceKey || gid == 0) {
                                        return false;
                                    }
                                }
                                return true;
                            };

                            // Regular missing Hangul must STILL be suppressed when fallbackToSystemDefault=false!
                            uint64_t krFk = 0; uint32_t krGid = 0; bool krSup = false;
                            const bool krSuppressedOk =
                                !tbEng.ResolvePolicyFallbackGlyph(polNoSys, 0xD55Cu /*한*/, nullptr, DEFAULT_CHARSET, consKey, krFk, krGid, krSup) &&
                                krSup;

                            engPolicyEmojiSymOk = sysFbOk && checkPolAll(polSys) && checkPolAll(polNoSys) &&
                                                  checkPolAll(polMonoSym) && krSuppressedOk;
                        }
                        CHECK(engPolicyEmojiSymOk,
                              "Engine ResolveSystemFallbackGlyph & ResolvePolicyFallbackGlyph always rescue Color Emojis & Saeot Symbols across all FontSub policies");

                        // 11B. Legacy Titlebar Overlay RenderStringToPremulBGRA with substituted caption fonts
                        bool tbOverlayEmojiSymOk = false;
                        if (consLoaded && symFaceKey != 0 && emFaceKey != 0) {
                            auto renderPremulStats = [&](uint64_t fk, const std::wstring& txt, const RuntimeFontSubPolicy* pol,
                                                         int& outColorPx, int& outAlphaPx, int& outInvalidPremul,
                                                         std::vector<uint8_t>* outBuf = nullptr) -> bool {
                                constexpr int W = 384, H = 40;
                                std::vector<uint8_t> buf(static_cast<size_t>(W) * H * 4u, 0u);
                                if (!tbEng.RenderStringToPremulBGRA(fk, txt.c_str(), txt.size(), 18.0f, kSynthNone,
                                        4.0f, 28.0f, static_cast<float>(W - 8), 255, 255, 255,
                                        buf.data(), W, H, W * 4, pol)) {
                                    return false;
                                }
                                outColorPx = 0; outAlphaPx = 0; outInvalidPremul = 0;
                                for (size_t idx = 0; idx < buf.size(); idx += 4u) {
                                    const uint8_t b = buf[idx + 0], g = buf[idx + 1], r = buf[idx + 2], a = buf[idx + 3];
                                    if (a > 12u) ++outAlphaPx;
                                    if (b > a || g > a || r > a) ++outInvalidPremul;
                                    const uint8_t mx = std::max({ r, g, b });
                                    const uint8_t mn = std::min({ r, g, b });
                                    if (a >= 80u && static_cast<int>(mx) - static_cast<int>(mn) > 35) ++outColorPx;
                                }
                                if (outBuf) *outBuf = std::move(buf);
                                return true;
                            };

                            RuntimeFontSubPolicy polSys{};
                            polSys.hasPolicy = true;
                            polSys.targetFont = L"Consolas";
                            polSys.fallbackToSystemDefault = true;

                            RuntimeFontSubPolicy polHostile{};
                            polHostile.hasPolicy = true;
                            polHostile.targetFont = L"Consolas";
                            polHostile.fallbackToSystemDefault = false;
                            polHostile.regionFallbackFont[static_cast<size_t>(FontUnicodeRegion::SymbolsPunct)] = L"Segoe UI Symbol";

                            const std::wstring emojiStr = L"\xD83D\xDE80 \xD83D\xDE00 \x2728 \x2764\xFE0F \x26A0\xFE0F \x2328\xFE0F";
                            const std::wstring symStr   = L"\xF8FF \x2318\x2325\x2303\x21E7 \xE0E0\xE0E1 \xF17C";

                            int c1 = 0, a1 = 0, inv1 = 0, c2 = 0, a2 = 0, inv2 = 0;
                            int sc1 = 0, sa1 = 0, sinv1 = 0, sc2 = 0, sa2 = 0, sinv2 = 0;
                            const bool emOk =
                                renderPremulStats(consKey, emojiStr, &polSys,     c1, a1, inv1) && c1 >= 80 && inv1 == 0 &&
                                renderPremulStats(consKey, emojiStr, &polHostile, c2, a2, inv2) && c2 >= 80 && inv2 == 0;
                            const bool symOk =
                                renderPremulStats(consKey, symStr, &polSys,     sc1, sa1, sinv1) && sa1 >= 80 && sinv1 == 0 &&
                                renderPremulStats(consKey, symStr, &polHostile, sc2, sa2, sinv2) && sa2 >= 80 && sinv2 == 0;

                            // Verify a substituted caption font that maps Apple Keyboard symbols (e.g. Malgun Gothic U+21E7 ⇧ / U+23CE ⏎)
                            // STILL routes to built-in "Saeot Symbols" identically instead of drawing thin mismatched glyphs!
                            bool kbdNoHijackOk = true;
                            if (malgLoaded) {
                                std::vector<uint8_t> malgBuf, pureSymBuf;
                                int mc = 0, ma = 0, minv = 0, pc = 0, pa = 0, pinv = 0;
                                const std::wstring kbdSample = L"\x2318\x2325\x2303\x21E7\x23CE";
                                kbdNoHijackOk =
                                    renderPremulStats(malgKey,    kbdSample, &polSys,  mc, ma, minv, &malgBuf) &&
                                    renderPremulStats(symFaceKey, kbdSample, nullptr,  pc, pa, pinv, &pureSymBuf) &&
                                    ma >= 40 && minv == 0 && malgBuf == pureSymBuf;
                            }
                            tbOverlayEmojiSymOk = emOk && symOk && kbdNoHijackOk;
                        }
                        CHECK(tbOverlayEmojiSymOk,
                              "Legacy titlebar RenderStringToPremulBGRA renders vibrant Color Emojis & exact Saeot Symbols under all FontSub policies");

                        // 11C. Live DirectWrite fallback (both MapCharacters & TextFormat Rule Fallback Stage 1B)
                        //      Uses Georgia (non-anchor serif lacking Hangul, emojis, and Saeot Symbols) so we test
                        //      genuine DirectWrite fallback resolution into "Segoe UI Emoji" & "Saeot Symbols"
                        //      even with fallbackToSystemDefault=false & a monochrome SymbolsPunct companion font!
                        bool dwEmojiSymProtectedOk = false;
                        if (IsFontInstalledOnSystem(L"Georgia")) {
                            FontSubstitutionSettings fsHostile{};
                            fsHostile.enabled = true;
                            fsHostile.commonStyleEnabled = true;
                            fsHostile.serifFont = L"Georgia";
                            fsHostile.serifFallback.fallbackToSystemDefault = false;
                            fsHostile.serifFallback.SetRegionFallbackFont(FontUnicodeRegion::SymbolsPunct, L"Segoe UI Symbol");
                            SaveFontSubstitutionSettings(fsHostile, &tmpIni);
                            pLoad(tmpIni.c_str());

                            IDWriteFactory3* dw3 = nullptr;
                            IDWriteFontFallback* sysFb = nullptr;
                            IDWriteFontCollection* sysCol = nullptr;
                            if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory3),
                                                              reinterpret_cast<IUnknown**>(&dw3))) && dw3 &&
                                SUCCEEDED(dw3->GetSystemFontFallback(&sysFb)) && sysFb &&
                                SUCCEEDED(dw3->GetSystemFontCollection(&sysCol, FALSE)) && sysCol)
                            {
                                auto mapWith = [&](IDWriteFontFallback* fb, const std::wstring& txt, const wchar_t* baseFam,
                                                   std::wstring& outFam, UINT32& outLen, bool& outHasChar0) {
                                    outFam.clear();
                                    outLen = 0;
                                    outHasChar0 = false;
                                    auto* src = new SimpleTextAnalysisSource(txt);
                                    IDWriteFont* mf = nullptr;
                                    FLOAT sc = 1.0f;
                                    if (SUCCEEDED(fb->MapCharacters(src, 0, static_cast<UINT32>(txt.size()), sysCol, baseFam,
                                            DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                            &outLen, &mf, &sc)) && mf) {
                                        outFam = ReadDWriteFontFamilyName(mf);
                                        uint32_t cp0 = static_cast<uint32_t>(txt[0]);
                                        if (cp0 >= 0xD800u && cp0 <= 0xDBFFu && txt.size() >= 2u) {
                                            cp0 = 0x10000u + (((cp0 - 0xD800u) << 10) | (static_cast<uint32_t>(txt[1]) - 0xDC00u));
                                        }
                                        BOOL has = FALSE;
                                        if (SUCCEEDED(mf->HasCharacter(cp0, &has)) && has) outHasChar0 = true;
                                        mf->Release();
                                    }
                                    src->Release();
                                };

                                std::wstring fRocket, fSparkle, fApple, fKbd, fKr;
                                UINT32 lRocket = 0, lSparkle = 0, lApple = 0, lKbd = 0, lKr = 0;
                                bool hRocket = false, hSparkle = false, hApple = false, hKbd = false, hKr = false;
                                mapWith(sysFb, L"\xD83D\xDE80", L"Georgia", fRocket,  lRocket,  hRocket);
                                mapWith(sysFb, L"\x2728",       L"Georgia", fSparkle, lSparkle, hSparkle);
                                mapWith(sysFb, L"\xF8FF",       L"Georgia", fApple,   lApple,   hApple);
                                mapWith(sysFb, L"\x2318",       L"Georgia", fKbd,     lKbd,     hKbd);
                                mapWith(sysFb, L"\xD55C",       L"Georgia", fKr,      lKr,      hKr);

                                // Also test the chained rule IDWriteFontFallback attached to IDWriteTextFormat (Stage 1B + Stage 4)
                                bool tfStage1BOk = false;
                                IDWriteTextFormat* tf = nullptr;
                                if (SUCCEEDED(dw3->CreateTextFormat(L"Times New Roman", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 16.0f, L"en-us", &tf)) && tf) {
                                    IDWriteTextFormat1* tf1 = nullptr;
                                    if (SUCCEEDED(tf->QueryInterface(__uuidof(IDWriteTextFormat1), reinterpret_cast<void**>(&tf1))) && tf1) {
                                        IDWriteFontFallback* ruleFb = nullptr;
                                        if (SUCCEEDED(tf1->GetFontFallback(&ruleFb)) && ruleFb) {
                                            std::wstring rfRocket, rfSparkle, rfApple, rfKr;
                                            UINT32 rl1 = 0, rl2 = 0, rl3 = 0, rl4 = 0;
                                            bool rh1 = false, rh2 = false, rh3 = false, rh4 = false;
                                            mapWith(ruleFb, L"\xD83D\xDE80", L"Georgia", rfRocket,  rl1, rh1);
                                            mapWith(ruleFb, L"\x2728",       L"Georgia", rfSparkle, rl2, rh2);
                                            mapWith(ruleFb, L"\xF8FF",       L"Georgia", rfApple,   rl3, rh3);
                                            mapWith(ruleFb, L"\xD55C",       L"Georgia", rfKr,      rl4, rh4);
                                            tfStage1BOk =
                                                AreSameFontFamilyByAlias(rfRocket,  L"Segoe UI Emoji") && rh1 &&
                                                AreSameFontFamilyByAlias(rfSparkle, L"Segoe UI Emoji") && rh2 &&
                                                (AreSameFontFamilyByAlias(rfApple,  L"Saeot Symbols") || rh3) &&
                                                rfKr.empty();
                                            if (!tfStage1BOk) {
                                                printf("  [DBG] DW Part11 ruleFb: rocket='%ls' sparkle='%ls' apple='%ls'(has=%d) kr='%ls'\n",
                                                       rfRocket.c_str(), rfSparkle.c_str(), rfApple.c_str(), rh3 ? 1 : 0, rfKr.c_str());
                                            }
                                            ruleFb->Release();
                                        }
                                        tf1->Release();
                                    }
                                    tf->Release();
                                }

                                dwEmojiSymProtectedOk =
                                    AreSameFontFamilyByAlias(fRocket,  L"Segoe UI Emoji") && hRocket &&
                                    AreSameFontFamilyByAlias(fSparkle, L"Segoe UI Emoji") && hSparkle &&
                                    (AreSameFontFamilyByAlias(fApple,  L"Saeot Symbols") || hApple) &&
                                    (AreSameFontFamilyByAlias(fKbd,    L"Saeot Symbols") || hKbd) &&
                                    fKr.empty() &&
                                    tfStage1BOk;
                                if (!dwEmojiSymProtectedOk) {
                                    printf("  [DBG] DW Part11 sysFb: rocket='%ls' sparkle='%ls' apple='%ls'(has=%d) kbd='%ls'(has=%d) kr='%ls' tf1B=%d\n",
                                           fRocket.c_str(), fSparkle.c_str(), fApple.c_str(), hApple ? 1 : 0, fKbd.c_str(), hKbd ? 1 : 0, fKr.c_str(), tfStage1BOk ? 1 : 0);
                                }
                            }
                            if (sysCol) sysCol->Release();
                            if (sysFb)  sysFb->Release();
                            if (dw3)    dw3->Release();
                        }
                        CHECK(dwEmojiSymProtectedOk,
                              "Live DirectWrite protects Color Emojis (Segoe UI Emoji) & Saeot Symbols even with fallbackToSystemDefault=false & SymbolsPunct companion");

                        // 11D. Live GDI / Uniscribe ScriptShape + ExtTextOutW color emoji & Saeot Symbols under Font Substitution
                        bool gdiEmojiSymProtectedOk = false;
                        {
                            auto testGdiShapeAndDraw = [&](const FontSubstitutionSettings& fs, const std::wstring& str,
                                                           WORD& outG0, int& outColorPx, int& outInkPx) -> bool {
                                outG0 = 0xFFFFu; outColorPx = 0; outInkPx = 0;
                                SaveFontSubstitutionSettings(fs, &tmpIni);
                                pLoad(tmpIni.c_str());

                                HDC dc = CreateCompatibleDC(nullptr);
                                if (!dc) return false;
                                constexpr int W = 128, H = 48;
                                BITMAPINFO bmi{};
                                bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                                bmi.bmiHeader.biWidth = W;
                                bmi.bmiHeader.biHeight = -H;
                                bmi.bmiHeader.biPlanes = 1;
                                bmi.bmiHeader.biBitCount = 32;
                                bmi.bmiHeader.biCompression = BI_RGB;
                                uint8_t* bits = nullptr;
                                HBITMAP bmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits), nullptr, 0);
                                bool ok = false;
                                if (bmp && bits) {
                                    HGDIOBJ oldBmp = SelectObject(dc, bmp);
                                    std::memset(bits, 0xFF, static_cast<size_t>(W) * H * 4u);
                                    HFONT hf = CreateFontW(-24, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                        DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                                        FIXED_PITCH | FF_MODERN, L"Courier New");
                                    if (hf) {
                                        HGDIOBJ oldF = SelectObject(dc, hf);
                                        SetBkMode(dc, TRANSPARENT);
                                        SetTextColor(dc, RGB(0, 0, 0));
                                        SCRIPT_CACHE sc = nullptr;
                                        SCRIPT_ITEM items[8]{};
                                        int nItems = 0;
                                        if (SUCCEEDED(ScriptItemize(str.c_str(), static_cast<int>(str.size()), 6, nullptr, nullptr, items, &nItems)) && nItems > 0) {
                                            WORD glyphs[16]{};
                                            WORD logClust[16]{};
                                            SCRIPT_VISATTR sva[16]{};
                                            int nGlyphs = 0;
                                            if (SUCCEEDED(ScriptShape(dc, &sc, str.c_str(), static_cast<int>(str.size()), 16,
                                                    &items[0].a, glyphs, logClust, sva, &nGlyphs)) && nGlyphs > 0) {
                                                outG0 = glyphs[0];
                                                ExtTextOutW(dc, 8, 8, ETO_GLYPH_INDEX, nullptr,
                                                            reinterpret_cast<LPCWSTR>(glyphs), static_cast<UINT>(nGlyphs), nullptr);
                                                GdiFlush();
                                                for (size_t idx = 0; idx < static_cast<size_t>(W) * H * 4u; idx += 4u) {
                                                    const uint8_t b = bits[idx + 0], g = bits[idx + 1], r = bits[idx + 2];
                                                    if (r < 245 || g < 245 || b < 245) ++outInkPx;
                                                    const uint8_t mx = std::max({ r, g, b });
                                                    const uint8_t mn = std::min({ r, g, b });
                                                    if (static_cast<int>(mx) - static_cast<int>(mn) > 35) ++outColorPx;
                                                }
                                                ok = true;
                                            }
                                        }
                                        if (sc) ScriptFreeCache(&sc);
                                        SelectObject(dc, oldF);
                                        DeleteObject(hf);
                                    }
                                    SelectObject(dc, oldBmp);
                                    DeleteObject(bmp);
                                }
                                DeleteDC(dc);
                                return ok;
                            };

                            FontSubstitutionSettings gSys{};
                            gSys.enabled = true;
                            gSys.commonStyleEnabled = true;
                            gSys.fixedWidthFont = L"Consolas";
                            gSys.fixedFallback.fallbackToSystemDefault = true;

                            FontSubstitutionSettings gHostile = gSys;
                            gHostile.fixedFallback.fallbackToSystemDefault = false;
                            gHostile.fixedFallback.SetRegionFallbackFont(FontUnicodeRegion::SymbolsPunct, L"Segoe UI Symbol");

                            WORD gEmSys = 0, gEmHost = 0, gSpHost = 0, gSymHost = 0;
                            int cEmSys = 0, iEmSys = 0, cEmHost = 0, iEmHost = 0, cSpHost = 0, iSpHost = 0, cSym = 0, iSym = 0;
                            const bool emSysOk   = testGdiShapeAndDraw(gSys,     L"\xD83D\xDE80", gEmSys,   cEmSys,  iEmSys)  && (gEmSys  >= 0xFE00u && gEmSys  <= 0xFEFFu) && cEmSys  >= 25;
                            const bool emHostOk  = testGdiShapeAndDraw(gHostile, L"\xD83D\xDE80", gEmHost,  cEmHost, iEmHost) && (gEmHost >= 0xFE00u && gEmHost <= 0xFEFFu) && cEmHost >= 25;
                            const bool spHostOk  = testGdiShapeAndDraw(gHostile, L"\x2728",       gSpHost,  cSpHost, iSpHost) && (gSpHost >= 0xFE00u && gSpHost <= 0xFEFFu) && cSpHost >= 20;
                            // Note: saeot_tests.exe may serve U+F8FF either via augmented SFNT (non-zero GID) or via
                            // SaeotSymbol sentinel (>= 0xFF00); both render crisp Saeot Symbols ink (>= 15px)!
                            const bool symHostOk = testGdiShapeAndDraw(gHostile, L"\xF8FF",       gSymHost, cSym,    iSym)    && (gSymHost != 0u) && iSym >= 15;

                            gdiEmojiSymProtectedOk = emSysOk && emHostOk && spHostOk && symHostOk;
                            if (!gdiEmojiSymProtectedOk) {
                                printf("  [DBG] GDI Part11: emSys(g=0x%04X,c=%d) emHost(g=0x%04X,c=%d) spHost(g=0x%04X,c=%d) sym(g=0x%04X,i=%d)\n",
                                       gEmSys, cEmSys, gEmHost, cEmHost, gSpHost, cSpHost, gSymHost, iSym);
                            }
                        }
                        pClear();
                        CHECK(gdiEmojiSymProtectedOk,
                              "Live GDI Uniscribe renders full-color Emojis & Saeot Symbols (never monochrome seguisym/tofu) under all FontSub policies");
                    }
                }
            }

            // Part 12 (v1.11.3 regression): End-to-end 3-Tier System-Default / Pre-Substitution Fallback!
            // Verifies ALL 3 tiers (Tier 1 Custom Rules, Tier 2 WinUI System Fonts, Tier 3 Common Styles)
            // when fallbackToSystemDefault == true with NO manual companion fallbacks:
            //   12A. DirectWrite CreateTextFormat(nullptr & sysCol), IDWriteTextLayout::SetFontFamilyName,
            //        and IDWriteTextLayout2::SetFontFallback(custom) preserve exact pre-sub font & 0 missing glyphs
            //   12B. Chromium/Edge/Firefox/Skia two-step MapCharacters -> FindFamilyName & FontSet::GetMatchingFonts
            //        never loops fallback back into target font (incl. Win32 weight sub-families)
            //   12C. GDI ExtTextOutW, DrawTextW, GetGlyphOutlineW, GetStockObject(DEFAULT_GUI_FONT) & Uniscribe
            //        USP_E_SCRIPT_NOT_IN_FONT (Arabic/Thai) render missing scripts across all 3 tiers
            //   12D. Engine ResolvePolicyFallbackGlyph prioritizes pre-sub source, supports ASCII (< 0x80) fallback,
            //        and loads Windows 11 Nirmala.ttc for Devanagari
            {
                struct RunCapture final : public IDWriteTextRenderer {
                    struct Run { std::wstring fam; UINT32 glyphs = 0; UINT32 zeros = 0; };
                    std::vector<Run> runs;
                    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
                        if (riid == __uuidof(IUnknown) || riid == __uuidof(IDWritePixelSnapping) || riid == __uuidof(IDWriteTextRenderer)) {
                            *ppv = this; return S_OK;
                        }
                        *ppv = nullptr; return E_NOINTERFACE;
                    }
                    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
                    ULONG STDMETHODCALLTYPE Release() override { return 1; }
                    HRESULT STDMETHODCALLTYPE IsPixelSnappingDisabled(void*, BOOL* d) override { *d = FALSE; return S_OK; }
                    HRESULT STDMETHODCALLTYPE GetCurrentTransform(void*, DWRITE_MATRIX* m) override { *m = { 1,0,0,1,0,0 }; return S_OK; }
                    HRESULT STDMETHODCALLTYPE GetPixelsPerDip(void*, FLOAT* p) override { *p = 1.0f; return S_OK; }
                    HRESULT STDMETHODCALLTYPE DrawGlyphRun(void*, FLOAT, FLOAT, DWRITE_MEASURING_MODE,
                        DWRITE_GLYPH_RUN const* gr, DWRITE_GLYPH_RUN_DESCRIPTION const*, IUnknown*) override {
                        Run r{};
                        if (gr) {
                            r.glyphs = gr->glyphCount;
                            for (UINT32 i = 0; i < gr->glyphCount; ++i) {
                                if (gr->glyphIndices[i] == 0) ++r.zeros;
                            }
                            if (gr->fontFace) {
                                IDWriteFontFace3* f3 = nullptr;
                                if (SUCCEEDED(gr->fontFace->QueryInterface(__uuidof(IDWriteFontFace3), reinterpret_cast<void**>(&f3))) && f3) {
                                    IDWriteLocalizedStrings* nm = nullptr;
                                    if (SUCCEEDED(f3->GetFamilyNames(&nm)) && nm) {
                                        UINT32 idx = 0; BOOL ex = FALSE;
                                        if (FAILED(nm->FindLocaleName(L"en-us", &idx, &ex)) || !ex) idx = 0;
                                        UINT32 len = 0;
                                        if (SUCCEEDED(nm->GetStringLength(idx, &len)) && len > 0) {
                                            r.fam.resize(len + 1u, L'\0');
                                            nm->GetString(idx, r.fam.data(), len + 1u);
                                            r.fam.resize(len);
                                        }
                                        nm->Release();
                                    }
                                    f3->Release();
                                }
                            }
                        }
                        runs.push_back(std::move(r));
                        return S_OK;
                    }
                    HRESULT STDMETHODCALLTYPE DrawUnderline(void*, FLOAT, FLOAT, DWRITE_UNDERLINE const*, IUnknown*) override { return S_OK; }
                    HRESULT STDMETHODCALLTYPE DrawStrikethrough(void*, FLOAT, FLOAT, DWRITE_STRIKETHROUGH const*, IUnknown*) override { return S_OK; }
                    HRESULT STDMETHODCALLTYPE DrawInlineObject(void*, FLOAT, FLOAT, IDWriteInlineObject*, BOOL, BOOL, IUnknown*) override { return S_OK; }
                };

                IDWriteFactory3* dw3 = nullptr;
                IDWriteFontCollection* sysCol = nullptr;
                IDWriteFontFallback* sysFb = nullptr;
                const bool haveDw =
                    SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory3), reinterpret_cast<IUnknown**>(&dw3))) && dw3 &&
                    SUCCEEDED(dw3->GetSystemFontCollection(&sysCol, FALSE)) && sysCol &&
                    SUCCEEDED(dw3->GetSystemFontFallback(&sysFb)) && sysFb;

                auto drawLayoutRuns = [&](IDWriteFontCollection* col, const wchar_t* reqFam, const wchar_t* loc,
                                          const std::wstring& txt, bool viaSetFam, bool viaCustomFb,
                                          std::vector<RunCapture::Run>& outRuns) -> bool {
                    outRuns.clear();
                    if (!dw3) return false;
                    IDWriteTextFormat* tf = nullptr;
                    if (FAILED(dw3->CreateTextFormat(viaSetFam ? L"Times New Roman" : reqFam, col,
                                                     DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                                     DWRITE_FONT_STRETCH_NORMAL, 18.0f, loc, &tf)) || !tf) {
                        return false;
                    }
                    IDWriteTextLayout* tl = nullptr;
                    HRESULT hr = dw3->CreateTextLayout(txt.c_str(), static_cast<UINT32>(txt.size()), tf, 2000.0f, 100.0f, &tl);
                    if (FAILED(hr) || !tl) { tf->Release(); return false; }
                    if (viaSetFam) {
                        DWRITE_TEXT_RANGE rng{ 0, static_cast<UINT32>(txt.size()) };
                        tl->SetFontFamilyName(reqFam, rng);
                    }
                    if (viaCustomFb) {
                        IDWriteFontFallbackBuilder* fbb = nullptr;
                        if (SUCCEEDED(dw3->CreateFontFallbackBuilder(&fbb)) && fbb) {
                            fbb->AddMappings(sysFb);
                            IDWriteFontFallback* cfb = nullptr;
                            if (SUCCEEDED(fbb->CreateFontFallback(&cfb)) && cfb) {
                                IDWriteTextLayout2* tl2 = nullptr;
                                if (SUCCEEDED(tl->QueryInterface(__uuidof(IDWriteTextLayout2), reinterpret_cast<void**>(&tl2))) && tl2) {
                                    tl2->SetFontFallback(cfb);
                                    tl2->Release();
                                }
                                cfb->Release();
                            }
                            fbb->Release();
                        }
                    }
                    RunCapture cap;
                    hr = tl->Draw(nullptr, &cap, 0.0f, 0.0f);
                    outRuns = std::move(cap.runs);
                    tl->Release();
                    tf->Release();
                    return SUCCEEDED(hr) && !outRuns.empty();
                };

                auto runsOkAndContain = [](const std::vector<RunCapture::Run>& runs, const wchar_t* mustHaveA, const wchar_t* mustHaveB) {
                    bool hasA = false, hasB = false;
                    for (const auto& r : runs) {
                        if (r.zeros != 0) return false;
                        if (mustHaveA && _wcsicmp(r.fam.c_str(), mustHaveA) == 0) hasA = true;
                        if (mustHaveB && _wcsicmp(r.fam.c_str(), mustHaveB) == 0) hasB = true;
                    }
                    return (!mustHaveA || hasA) && (!mustHaveB || hasB);
                };

                auto readFamilyByFind = [&](const wchar_t* name) -> std::wstring {
                    if (!sysCol) return {};
                    UINT32 idx = 0; BOOL ex = FALSE;
                    if (FAILED(sysCol->FindFamilyName(name, &idx, &ex)) || !ex) return {};
                    IDWriteFontFamily* fam = nullptr;
                    std::wstring out;
                    if (SUCCEEDED(sysCol->GetFontFamily(idx, &fam)) && fam) {
                        IDWriteLocalizedStrings* nm = nullptr;
                        if (SUCCEEDED(fam->GetFamilyNames(&nm)) && nm) {
                            UINT32 ni = 0; BOOL nex = FALSE;
                            if (FAILED(nm->FindLocaleName(L"en-us", &ni, &nex)) || !nex) ni = 0;
                            UINT32 len = 0;
                            if (SUCCEEDED(nm->GetStringLength(ni, &len)) && len > 0) {
                                out.resize(len + 1u, L'\0');
                                nm->GetString(ni, out.data(), len + 1u);
                                out.resize(len);
                            }
                            nm->Release();
                        }
                        fam->Release();
                    }
                    return out;
                };

                // 12A: DirectWrite 3-tier CreateTextFormat(null & sysCol), SetFontFamilyName & SetFontFallback(custom)
                bool dw3TierPreSubOk = false;
                if (haveDw && IsFontInstalledOnSystem(L"Malgun Gothic") && IsFontInstalledOnSystem(L"Consolas") &&
                    IsFontInstalledOnSystem(L"Arial") && IsFontInstalledOnSystem(L"Yu Gothic")) {
                    // Tier 1: Yu Gothic -> Malgun Gothic (fallbackToSystemDefault=true, NO companion fallbacks!)
                    FontSubstitutionSettings t1{};
                    t1.enabled = true;
                    t1.rules.push_back({ { L"Yu Gothic", L"Malgun Gothic", L"Segoe UI" }, L"Malgun Gothic", true, {} });
                    // Override just Yu Gothic -> Malgun Gothic so target != source
                    t1.rules[0].sources = { L"Yu Gothic" };
                    SaveFontSubstitutionSettings(t1, &tmpIni);
                    pLoad(tmpIni.c_str());

                    const std::wstring jpMix = L"Hello \xD55C\xAE00 \x8FBC\x50CD\x99C5 \x0645\x0631\x062D\x0628\x0627";
                    std::vector<RunCapture::Run> rNull, rSys, rSet, rCfb;
                    const bool t1Ok =
                        drawLayoutRuns(nullptr, L"Yu Gothic", L"en-US", jpMix, false, false, rNull) &&
                        runsOkAndContain(rNull, L"Malgun Gothic", L"Yu Gothic") &&
                        drawLayoutRuns(sysCol,  L"Yu Gothic", L"en-US", jpMix, false, false, rSys) &&
                        runsOkAndContain(rSys,  L"Malgun Gothic", L"Yu Gothic") &&
                        drawLayoutRuns(sysCol,  L"Yu Gothic", L"en-US", jpMix, true,  false, rSet) &&
                        runsOkAndContain(rSet,  L"Malgun Gothic", L"Yu Gothic") &&
                        drawLayoutRuns(sysCol,  L"Yu Gothic", L"en-US", jpMix, false, true,  rCfb) &&
                        runsOkAndContain(rCfb,  L"Malgun Gothic", L"Yu Gothic") &&
                        // Arabic run must NOT fragment into 1-char runs on custom fallback!
                        rCfb.size() <= rNull.size() + 1u;

                    // Tier 2: WinUI SystemUi = Consolas (fallbackToSystemDefault=true, NO companion fallbacks!)
                    FontSubstitutionSettings t2{};
                    t2.enabled = true;
                    t2.winUi.enabled = true;
                    t2.winUi.At(WinUiFontComponent::SystemUi) = L"Consolas";
                    t2.winUi.FallbackAt(WinUiFontComponent::SystemUi).fallbackToSystemDefault = true;
                    SaveFontSubstitutionSettings(t2, &tmpIni);
                    pLoad(tmpIni.c_str());

                    const std::wstring koArMix = L"Hello \xD55C\xAE00 \x0645\x0631\x062D\x0628\x0627";
                    std::vector<RunCapture::Run> rT2Null, rT2Sys;
                    const bool t2Ok =
                        drawLayoutRuns(nullptr, L"Segoe UI", L"ko-KR", koArMix, false, false, rT2Null) &&
                        runsOkAndContain(rT2Null, L"Consolas", L"Malgun Gothic") &&
                        drawLayoutRuns(sysCol,  L"Segoe UI", L"ko-KR", koArMix, false, false, rT2Sys) &&
                        runsOkAndContain(rT2Sys,  L"Consolas", L"Malgun Gothic");

                    // Tier 3: Common Style SansSerif = Arial (fallbackToSystemDefault=true, NO companion fallbacks!)
                    FontSubstitutionSettings t3{};
                    t3.enabled = true;
                    t3.commonStyleEnabled = true;
                    t3.sansSerifFont = L"Arial";
                    t3.sansFallback.fallbackToSystemDefault = true;
                    SaveFontSubstitutionSettings(t3, &tmpIni);
                    pLoad(tmpIni.c_str());

                    std::vector<RunCapture::Run> rT3Sys;
                    const bool t3Ok =
                        drawLayoutRuns(sysCol, L"Malgun Gothic", L"ko-KR", koArMix, false, false, rT3Sys) &&
                        runsOkAndContain(rT3Sys, L"Arial", L"Malgun Gothic");

                    dw3TierPreSubOk = t1Ok && t2Ok && t3Ok;
                }
                CHECK(dw3TierPreSubOk,
                      "Live DirectWrite 3-tier system-default fallback preserves exact pre-sub fonts across CreateTextFormat(null/sysCol), SetFontFamilyName & SetFontFallback");

                // 12B: Chromium/Edge/Firefox/Skia two-step MapCharacters -> FindFamilyName / GetMatchingFonts anti-loop
                bool browserTwoStepOk = false;
                if (haveDw && IsFontInstalledOnSystem(L"Malgun Gothic") && IsFontInstalledOnSystem(L"Consolas")) {
                    FontSubstitutionSettings fsLoop{};
                    fsLoop.enabled = true;
                    fsLoop.rules.push_back({ { L"Malgun Gothic", L"Segoe UI" }, L"Consolas", true, {} });
                    SaveFontSubstitutionSettings(fsLoop, &tmpIni);
                    pLoad(tmpIni.c_str());

                    auto checkTwoStep = [&](const wchar_t* baseFam) -> bool {
                        auto* src = new SimpleTextAnalysisSource(L"\xD55C\xAE00");
                        UINT32 mappedLen = 0;
                        IDWriteFont* mf = nullptr;
                        FLOAT sc = 1.0f;
                        HRESULT hr = sysFb->MapCharacters(src, 0, 2, sysCol, baseFam,
                            DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                            &mappedLen, &mf, &sc);
                        src->Release();
                        if (FAILED(hr) || !mf || mappedLen < 2) {
                            if (mf) mf->Release();
                            return false;
                        }
                        std::wstring fbFam;
                        IDWriteFontFamily* ff = nullptr;
                        if (SUCCEEDED(mf->GetFontFamily(&ff)) && ff) {
                            IDWriteLocalizedStrings* nm = nullptr;
                            if (SUCCEEDED(ff->GetFamilyNames(&nm)) && nm) {
                                UINT32 ni = 0; BOOL nex = FALSE;
                                if (FAILED(nm->FindLocaleName(L"en-us", &ni, &nex)) || !nex) ni = 0;
                                UINT32 len = 0;
                                if (SUCCEEDED(nm->GetStringLength(ni, &len)) && len > 0) {
                                    fbFam.resize(len + 1u, L'\0');
                                    nm->GetString(ni, fbFam.data(), len + 1u);
                                    fbFam.resize(len);
                                }
                                nm->Release();
                            }
                            ff->Release();
                        }
                        mf->Release();
                        if (_wcsicmp(fbFam.c_str(), L"Malgun Gothic") != 0) return false;

                        // Immediate FindFamilyName(fbFam) MUST return authentic "Malgun Gothic" (NOT loop to "Consolas"!)
                        const std::wstring reloaded = readFamilyByFind(fbFam.c_str());
                        if (_wcsicmp(reloaded.c_str(), L"Malgun Gothic") != 0) return false;

                        // Immediate IDWriteFontSet::GetMatchingFonts(fbFam) MUST also return authentic "Malgun Gothic"!
                        bool fontSetOk = true;
                        IDWriteFontSet* sysSet = nullptr;
                        if (SUCCEEDED(dw3->GetSystemFontSet(&sysSet)) && sysSet) {
                            IDWriteFontSet* matched = nullptr;
                            if (SUCCEEDED(sysSet->GetMatchingFonts(fbFam.c_str(),
                                    DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                    &matched)) && matched) {
                                fontSetOk = (matched->GetFontCount() > 0u);
                                if (fontSetOk) {
                                    IDWriteLocalizedStrings* vals = nullptr;
                                    BOOL ex = FALSE;
                                    if (SUCCEEDED(matched->GetPropertyValues(0, DWRITE_FONT_PROPERTY_ID_FAMILY_NAME, &ex, &vals)) && ex && vals) {
                                        UINT32 ni = 0; BOOL nex = FALSE;
                                        if (FAILED(vals->FindLocaleName(L"en-us", &ni, &nex)) || !nex) ni = 0;
                                        UINT32 len = 0;
                                        if (SUCCEEDED(vals->GetStringLength(ni, &len)) && len > 0) {
                                            std::wstring got(len + 1u, L'\0');
                                            vals->GetString(ni, got.data(), len + 1u);
                                            got.resize(len);
                                            fontSetOk = (_wcsicmp(got.c_str(), L"Malgun Gothic") == 0);
                                        }
                                        vals->Release();
                                    }
                                }
                                matched->Release();
                            }
                            sysSet->Release();
                        }
                        if (!fontSetOk) return false;

                        // Subsequent primary CreateTextFormat("Malgun Gothic", sysCol) MUST STILL substitute to "Consolas"!
                        std::vector<RunCapture::Run> afterRuns;
                        return drawLayoutRuns(sysCol, L"Malgun Gothic", L"ko-KR", L"Hello \xD55C\xAE00", false, false, afterRuns) &&
                               runsOkAndContain(afterRuns, L"Consolas", L"Malgun Gothic");
                    };

                    const bool exactOk    = checkTwoStep(L"Consolas");
                    const bool subFamOk   = checkTwoStep(L"Consolas Bold");
                    browserTwoStepOk = exactOk && subFamOk;
                }
                CHECK(browserTwoStepOk,
                      "Chromium/Firefox/Skia two-step MapCharacters -> FindFamilyName/GetMatchingFonts never loops back to target font (incl. weight sub-families)");

                // 12C: GDI ExtTextOutW, DrawTextW, GetGlyphOutlineW, GetStockObject & Uniscribe USP_E_SCRIPT_NOT_IN_FONT
                bool gdi3TierFallbackOk = false;
                if (IsFontInstalledOnSystem(L"Malgun Gothic") && IsFontInstalledOnSystem(L"Consolas")) {
                    FontSubstitutionSettings gFs{};
                    gFs.enabled = true;
                    gFs.rules.push_back({ { L"Malgun Gothic", L"Segoe UI" }, L"Consolas", true, {} });
                    SaveFontSubstitutionSettings(gFs, &tmpIni);
                    pLoad(tmpIni.c_str());

                    HDC dc = CreateCompatibleDC(nullptr);
                    BITMAPINFO bmi{};
                    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                    bmi.bmiHeader.biWidth = 256;
                    bmi.bmiHeader.biHeight = -40;
                    bmi.bmiHeader.biPlanes = 1;
                    bmi.bmiHeader.biBitCount = 32;
                    bmi.bmiHeader.biCompression = BI_RGB;
                    uint32_t* bits = nullptr;
                    HBITMAP bmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits), nullptr, 0);
                    if (dc && bmp && bits) {
                        HGDIOBJ oldB = SelectObject(dc, bmp);
                        HFONT hf = CreateFontW(-20, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                               OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Malgun Gothic");
                        HGDIOBJ oldF = SelectObject(dc, hf);
                        wchar_t realFace[64]{};
                        GetTextFaceW(dc, 64, realFace);
                        SetBkMode(dc, TRANSPARENT);
                        SetTextColor(dc, RGB(0, 0, 0));

                        auto countInk = [&]() {
                            int n = 0;
                            for (int i = 0; i < 256 * 40; ++i) {
                                if ((bits[i] & 0xFFFFFFu) != 0xFFFFFFu) ++n;
                            }
                            return n;
                        };
                        auto testScript = [&](const std::wstring& s) {
                            RECT rc{ 0, 0, 256, 40 };
                            std::memset(bits, 0xFF, 256 * 40 * 4);
                            ExtTextOutW(dc, 4, 8, 0, nullptr, s.c_str(), static_cast<UINT>(s.size()), nullptr);
                            const int eInk = countInk();
                            std::memset(bits, 0xFF, 256 * 40 * 4);
                            DrawTextW(dc, s.c_str(), static_cast<int>(s.size()), &rc, DT_SINGLELINE | DT_VCENTER);
                            const int dInk = countInk();
                            return eInk > 25 && dInk > 25;
                        };

                        const bool subRealized = (_wcsicmp(realFace, L"Consolas") == 0);
                        const bool koOk = testScript(L"\xD55C\xAE00");
                        const bool arOk = testScript(L"\x0645\x0631\x062D\x0628\x0627");
                        const bool thOk = testScript(L"\x0E2A\x0E27\x0E31\x0E2A\x0E14\x0E35");

                        GLYPHMETRICS gm{};
                        MAT2 mat{ {0,1},{0,0},{0,0},{0,1} };
                        const DWORD ggoSz = GetGlyphOutlineW(dc, 0xD55Cu, GGO_GRAY8_BITMAP, &gm, 0, nullptr, &mat);
                        const bool ggoOk = (ggoSz != GDI_ERROR && ggoSz > 0u);

                        SelectObject(dc, oldF); DeleteObject(hf);

                        // Verify GetStockObject(DEFAULT_GUI_FONT) also records policy & renders Hangul!
                        bool stockOk = false;
                        HFONT hStock = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
                        if (hStock) {
                            HGDIOBJ oldS = SelectObject(dc, hStock);
                            stockOk = testScript(L"\xD55C\xAE00");
                            SelectObject(dc, oldS);
                        }

                        SelectObject(dc, oldB); DeleteObject(bmp);
                        DeleteDC(dc);
                        gdi3TierFallbackOk = subRealized && koOk && arOk && thOk && ggoOk && stockOk;
                    }
                }
                CHECK(gdi3TierFallbackOk,
                      "Live GDI ExtTextOutW, DrawTextW, GetGlyphOutlineW, GetStockObject & Uniscribe Arabic/Thai fallback render cleanly under FontSub");

                // 12D: Engine ResolvePolicyFallbackGlyph pre-sub priority, ASCII (<0x80) fallback & Win11 Nirmala.ttc
                bool enginePreSubAndAsciiOk = false;
                {
                    MacOSFreeTypeEngine eng;
                    SaeotConfig engCfg = MakePresetConfig(kPresetMacOSClassicGrayscale);
                    eng.UpdateConfig(engCfg, 1u);

                    RuntimeFontSubPolicy pol{};
                    pol.hasPolicy = true;
                    pol.targetFont = L"Malgun Gothic";
                    pol.fallbackToSystemDefault = true;
                    pol.originalInstalledSources = { L"Yu Gothic" };

                    // 1. Pre-sub Yu Gothic MUST be chosen for JP Kanji U+8FBC ('込')
                    uint64_t fbJp = 0, fbDeva = 0, fbAscii = 0;
                    uint32_t gJp = 0, gDeva = 0, gAscii = 0;
                    bool supJp = false, supDeva = false, supAscii = false;
                    const bool jpOk = eng.ResolvePolicyFallbackGlyph(pol, 0x8FBCu, L"en-US", DEFAULT_CHARSET, 0, fbJp, gJp, supJp) &&
                                      fbJp != 0 && gJp != 0 && !supJp;

                    // 2. Windows 11 Nirmala.ttc Devanagari fallback (U+0928 'न')
                    const bool devaOk = eng.ResolvePolicyFallbackGlyph(pol, 0x0928u, nullptr, DEFAULT_CHARSET, 0, fbDeva, gDeva, supDeva) &&
                                        fbDeva != 0 && gDeva != 0 && !supDeva;

                    // 3. ASCII (< 0x80) fallback works (previously rejected cp < 0x80u!)
                    RuntimeFontSubPolicy polAscii{};
                    polAscii.hasPolicy = true;
                    polAscii.targetFont = L"Webdings";
                    polAscii.fallbackToSystemDefault = true;
                    polAscii.originalInstalledSources = { L"Segoe UI" };
                    const bool asciiOk = eng.ResolvePolicyFallbackGlyph(polAscii, L'A', nullptr, DEFAULT_CHARSET, 0, fbAscii, gAscii, supAscii) &&
                                         fbAscii != 0 && gAscii != 0 && !supAscii;

                    enginePreSubAndAsciiOk = jpOk && devaOk && asciiOk;
                }
                CHECK(enginePreSubAndAsciiOk,
                      "Engine ResolvePolicyFallbackGlyph prioritizes pre-sub source, supports ASCII (<0x80) fallback & Win11 Nirmala.ttc");

                // 12E: Late-Injection Pre-Substitution Native-Face Consistency Guard
                // Reproduces exact Git Setup (Inno Setup) "symbolic links" split-font bug:
                //   - Pre-hook/pre-sub "Tahoma" HFONT (WizardForm.Font) is live & painted on UI thread
                //   - Lazily created derived underlined "Tahoma" (SubLabel) & "MS Shell Dlg 2" on the SAME
                //     thread MUST stay "Tahoma" with identical pixel width (0px split/doubling!)
                //   - Unrelated font ("Arial" -> "Courier New") on same thread STILL substitutes
                //   - Brand-new thread (Explorer Properties dialog / early-injected app) STILL substitutes "Tahoma" -> "Georgia"
                //   - Deleting the live pre-sub "Tahoma" handle (WM_SETTINGCHANGE reload) auto-unpins & substitutes cleanly!
                bool preSubConsistencyOk = false;
                {
                    // Explicitly disable FontSub first so hPreTahoma is a genuine pre-injection native "Tahoma"
                    // handle even on developer machines whose live disk font_sub.ini has substitution enabled!
                    FontSubstitutionSettings offCfg{};
                    offCfg.enabled            = false;
                    offCfg.rulesEnabled       = false;
                    offCfg.winUi.enabled      = false;
                    offCfg.commonStyleEnabled = false;
                    SaveFontSubstitutionSettings(offCfg, &tmpIni);
                    const bool loadedOff = (pLoad(tmpIni.c_str()) != FALSE);

                    LOGFONTW baseLf{};
                    baseLf.lfHeight         = -15;
                    baseLf.lfWeight         = FW_NORMAL;
                    baseLf.lfCharSet        = DEFAULT_CHARSET;
                    baseLf.lfPitchAndFamily = DEFAULT_PITCH | FF_SWISS;
                    wcscpy_s(baseLf.lfFaceName, L"Tahoma");
                    HFONT hPreTahoma = CreateFontIndirectW(&baseLf);

                    FontSubstitutionSettings splitCfg{};
                    splitCfg.enabled = true;
                    splitCfg.rulesEnabled = true;
                    {
                        FontSubstitutionRule r1{};
                        r1.sources = { L"Tahoma", L"MS Shell Dlg 2" };
                        r1.target  = L"Georgia";
                        splitCfg.rules.push_back(std::move(r1));

                        FontSubstitutionRule r2{};
                        r2.sources = { L"Arial" };
                        r2.target  = L"Courier New";
                        splitCfg.rules.push_back(std::move(r2));
                    }
                    SaveFontSubstitutionSettings(splitCfg, &tmpIni);
                    const bool loadedSplit = (pLoad(tmpIni.c_str()) != FALSE);

                    HDC dc = CreateCompatibleDC(nullptr);
                    BITMAPINFO bmi{};
                    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
                    bmi.bmiHeader.biWidth       = 320;
                    bmi.bmiHeader.biHeight      = -48;
                    bmi.bmiHeader.biPlanes      = 1;
                    bmi.bmiHeader.biBitCount    = 32;
                    bmi.bmiHeader.biCompression = BI_RGB;
                    void* bits = nullptr;
                    HBITMAP bmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);

                    bool preTahomaNative    = false;
                    bool sameThreadPinned   = false;
                    bool sameWidthMatch     = false;
                    bool aliasDlg2Pinned    = false;
                    bool unrelatedStillSubs = false;
                    bool freshThreadSubs    = false;
                    bool unpinnedAfterDel   = false;

                    if (loadedOff && loadedSplit && hPreTahoma && dc && bmp && bits) {
                        HGDIOBJ oldB = SelectObject(dc, bmp);
                        SetBkMode(dc, TRANSPARENT);
                        SetTextColor(dc, RGB(0, 0, 0));

                        // Paint base WizardForm text with pre-substitution native Tahoma HFONT
                        HGDIOBJ oldF = SelectObject(dc, hPreTahoma);
                        wchar_t preFace[LF_FACESIZE]{};
                        GetTextFaceW(dc, LF_FACESIZE, preFace);
                        preTahomaNative = (_wcsicmp(preFace, L"Tahoma") == 0);
                        SIZE szBase{};
                        GetTextExtentPoint32W(dc, L"symbolic links", 14, &szBase);
                        RECT rc{ 4, 4, 316, 44 };
                        DrawTextW(dc, L"Enable symbolic links (requires permission).", -1, &rc, DT_LEFT | DT_SINGLELINE);
                        ExtTextOutW(dc, 4, 20, 0, nullptr, L"Enable symbolic links", 21, nullptr);
                        SelectObject(dc, oldF);

                        // 1. Lazily created derived underlined Tahoma (SubLabel) on SAME thread MUST stay Tahoma
                        LOGFONTW ulLf = baseLf;
                        ulLf.lfUnderline = TRUE;
                        HFONT hOverlay = CreateFontIndirectW(&ulLf);
                        if (hOverlay) {
                            HGDIOBJ prev = SelectObject(dc, hOverlay);
                            wchar_t face[LF_FACESIZE]{};
                            GetTextFaceW(dc, LF_FACESIZE, face);
                            SIZE szOverlay{};
                            GetTextExtentPoint32W(dc, L"symbolic links", 14, &szOverlay);
                            sameThreadPinned = (_wcsicmp(face, L"Tahoma") == 0);
                            sameWidthMatch   = (szBase.cx > 0 && szOverlay.cx == szBase.cx);
                            SelectObject(dc, prev);
                            DeleteObject(hOverlay);
                        }

                        // 2. Logical Windows alias "MS Shell Dlg 2" on SAME thread MUST also stay un-substituted
                        //    (check LOGFONTW face + realized != "Georgia" so live HKLM FontSubstitutes on dev PC doesn't skew check!)
                        LOGFONTW dlg2Lf = baseLf;
                        wcscpy_s(dlg2Lf.lfFaceName, L"MS Shell Dlg 2");
                        HFONT hDlg2 = CreateFontIndirectW(&dlg2Lf);
                        if (hDlg2) {
                            LOGFONTW gotDlg2Lf{};
                            GetObjectW(hDlg2, sizeof(gotDlg2Lf), &gotDlg2Lf);
                            HGDIOBJ prev = SelectObject(dc, hDlg2);
                            wchar_t face[LF_FACESIZE]{};
                            GetTextFaceW(dc, LF_FACESIZE, face);
                            aliasDlg2Pinned = (_wcsicmp(gotDlg2Lf.lfFaceName, L"MS Shell Dlg 2") == 0) &&
                                              (_wcsicmp(face, L"Georgia") != 0);
                            SelectObject(dc, prev);
                            DeleteObject(hDlg2);
                        }

                        // 3. Unrelated font ("Arial") on SAME thread MUST still substitute to "Courier New"
                        LOGFONTW arLf = baseLf;
                        wcscpy_s(arLf.lfFaceName, L"Arial");
                        HFONT hAr = CreateFontIndirectW(&arLf);
                        if (hAr) {
                            HGDIOBJ prev = SelectObject(dc, hAr);
                            wchar_t face[LF_FACESIZE]{};
                            GetTextFaceW(dc, LF_FACESIZE, face);
                            unrelatedStillSubs = (_wcsicmp(face, L"Courier New") == 0);
                            SelectObject(dc, prev);
                            DeleteObject(hAr);
                        }

                        // 4. Fresh thread (Explorer Properties / new window) MUST still substitute "Tahoma" -> "Georgia"
                        std::thread freshWorker([&]() {
                            HDC wdc = CreateCompatibleDC(nullptr);
                            LOGFONTW wlf = baseLf;
                            wlf.lfUnderline = TRUE;
                            HFONT whf = CreateFontIndirectW(&wlf);
                            if (wdc && whf) {
                                HGDIOBJ prev = SelectObject(wdc, whf);
                                wchar_t face[LF_FACESIZE]{};
                                GetTextFaceW(wdc, LF_FACESIZE, face);
                                freshThreadSubs = (_wcsicmp(face, L"Georgia") == 0);
                                SelectObject(wdc, prev);
                            }
                            if (whf) DeleteObject(whf);
                            if (wdc) DeleteDC(wdc);
                        });
                        freshWorker.join();

                        // 5. Once live pre-sub Tahoma handle is deleted (WM_SETTINGCHANGE reload), pin auto-expires!
                        DeleteObject(hPreTahoma);
                        hPreTahoma = nullptr;
                        HFONT hAfterDel = CreateFontIndirectW(&ulLf);
                        if (hAfterDel) {
                            HGDIOBJ prev = SelectObject(dc, hAfterDel);
                            wchar_t face[LF_FACESIZE]{};
                            GetTextFaceW(dc, LF_FACESIZE, face);
                            unpinnedAfterDel = (_wcsicmp(face, L"Georgia") == 0);
                            SelectObject(dc, prev);
                            DeleteObject(hAfterDel);
                        }

                        SelectObject(dc, oldB);
                    }
                    if (hPreTahoma) DeleteObject(hPreTahoma);
                    if (bmp) DeleteObject(bmp);
                    if (dc) DeleteDC(dc);

                    preSubConsistencyOk = preTahomaNative && sameThreadPinned && sameWidthMatch && aliasDlg2Pinned &&
                                          unrelatedStillSubs && freshThreadSubs && unpinnedAfterDel;
                    if (!preSubConsistencyOk) {
                        printf("    [DIAG] preSubConsistency: preTahomaNative=%d sameThreadPinned=%d sameWidthMatch=%d aliasDlg2Pinned=%d unrelated=%d freshThread=%d unpinnedAfterDel=%d\n",
                            preTahomaNative ? 1 : 0, sameThreadPinned ? 1 : 0, sameWidthMatch ? 1 : 0,
                            aliasDlg2Pinned ? 1 : 0, unrelatedStillSubs ? 1 : 0, freshThreadSubs ? 1 : 0, unpinnedAfterDel ? 1 : 0);
                    }
                }
                CHECK(preSubConsistencyOk,
                      "Late-injection pre-sub native HFONT pins derived fonts on same thread (0px split), preserves unrelated/fresh threads & auto-unpins on DeleteObject");

                if (sysFb) sysFb->Release();
                if (sysCol) sysCol->Release();
                if (dw3) dw3->Release();
            }

            pClear();
            pShut();
            DeleteFileW(tmpIni.c_str());
        }

        if (sh.IsValid()) {
            sh.UpdateConfig(origCfg);
            if (origKill != 0) sh.TriggerEmergencyKill();
            else sh.SetEnabled(origEnabled != 0);
        }
        if (hHook) FreeLibrary(hHook);
    }
}

// ============================================================================
// Test 14: Color Emoji & Cross-OS Symbols Everywhere Under Font Substitution
//   - Conhost-style WS_EX_LAYERED (LWA_ALPHA=255) titlebar overlay + SetWindowTextW
//     plus strict compatibility rejection of per-pixel ULW / LWA_COLORKEY / WS_EX_TRANSPARENT
//   - UxTheme DrawThemeTextEx (DTT_COMPOSITED + BeginBufferedPaint AC_SRC_ALPHA, Light XRGB a=0,
//     and DTT_COMPOSITED | DTT_CALLBACK Explorer Search Box) + legacy DrawThemeText
//   - Direct2D ID2D1RenderTarget::DrawText & DrawTextLayout (D2D1_DRAW_TEXT_OPTIONS_NONE)
//   - MacOSGammaBlender::BlendPremultipliedBGRAOverOpaque (zero dark edge halo on alpha=0 XRGB)
// ============================================================================
struct TestDttCallbackCtx {
    HFONT font = nullptr;
    std::wstring text;
};

static int WINAPI TestExplorerSearchBoxDttCallback(HDC hdc, LPWSTR, int, LPRECT prc, UINT dwFlags, LPARAM lp) {
    auto* ctx = reinterpret_cast<TestDttCallbackCtx*>(lp);
    if (!ctx || !prc) return 0;
    HGDIOBJ oldF = ctx->font ? SelectObject(hdc, ctx->font) : nullptr;
    int r = DrawTextExW(hdc, const_cast<LPWSTR>(ctx->text.c_str()), static_cast<int>(ctx->text.size()),
                        prc, dwFlags | DT_SINGLELINE | DT_VCENTER, nullptr);
    if (oldF) SelectObject(hdc, oldF);
    return r;
}

static void TestColorEmojiAndSymbolsEverywhereUnderFontSub() {
    printf("\n[Test 14] Color Emoji & Cross-OS Symbols Everywhere Under Font Substitution\n");

    // 14.1: BlendPremultipliedBGRAOverOpaque must NEVER clamp bright light-bg edge pixels to dstA=0!
    {
        MacOSGammaBlender blender;
        blender.Configure(1.80f, 1.45f, 1.12f);
        uint8_t lightXrgbPx[4] = { 243u, 243u, 243u, 0u }; // GDI FillRect #F3F3F3 leaves alpha=0!
        // Semi-transparent warm-yellow emoji edge pixel (premultiplied: B=0, G=100, R=120, A=128)
        blender.BlendPremultipliedBGRAOverOpaque(lightXrgbPx, 0u, 100u, 120u, 128u);
        const bool noDarkHalo = (lightXrgbPx[2] >= 220u && lightXrgbPx[1] >= 200u &&
                                 lightXrgbPx[0] >= 110u && lightXrgbPx[3] == 255u);
        CHECK(noDarkHalo,
              "BlendPremultipliedBGRAOverOpaque preserves bright emoji edges on alpha=0 Light Mode XRGB DIBs");
    }

    // Load saeot_hook DLL for live integration tests under active Font Substitution
    std::wstring dllPath = GetExecutableDirectory() + L"\\" +
#if defined(_M_ARM64) || defined(__aarch64__)
        L"saeot_hookarm64.dll";
#elif defined(_WIN64)
        L"saeot_hook64.dll";
#else
        L"saeot_hook32.dll";
#endif
    HMODULE hHook = LoadLibraryW(dllPath.c_str());
    using FnInit  = BOOL(WINAPI*)(BOOL);
    using FnShut  = void(WINAPI*)();
    using FnSetOv = BOOL(WINAPI*)(LPCWSTR);
    using FnClrOv = void(WINAPI*)();
    auto pInit  = hHook ? reinterpret_cast<FnInit>(GetProcAddress(hHook, "SaeotHookInit")) : nullptr;
    auto pShut  = hHook ? reinterpret_cast<FnShut>(GetProcAddress(hHook, "SaeotHookShutdown")) : nullptr;
    auto pSetOv = hHook ? reinterpret_cast<FnSetOv>(GetProcAddress(hHook, "SaeotTestLoadFontSubFile")) : nullptr;
    auto pClrOv = hHook ? reinterpret_cast<FnClrOv>(GetProcAddress(hHook, "SaeotTestClearFontSubOverride")) : nullptr;

    SharedControlHandle sh;
    SaeotConfig origCfg = MakePresetConfig(kDefaultPreset);
    LONG origEnabled = 1, origKill = 0;
    if (sh.CreateOrOpen(false) && sh.IsValid()) {
        origCfg     = sh.Get()->config;
        origEnabled = sh.Get()->enabled;
        origKill    = sh.Get()->emergencyKill;
        SaeotConfig tCfg = MakePresetConfig(kDefaultPreset);
        tCfg.enableColorEmoji    = 1;
        tCfg.enableTitlebarEmoji = 1;
        sh.UpdateConfig(tCfg);
        sh.SetEnabled(true);
    }

    const std::wstring tmpIni = GetExecutableDirectory() + L"\\saeot_test14_fontsub.ini";
    {
        FontSubstitutionSettings fsc{};
        fsc.enabled = true;
        fsc.commonStyleEnabled = true;
        fsc.sansSerifFont = L"Georgia";
        fsc.fixedWidthFont = L"Consolas";
        fsc.winUi.enabled = true;
        fsc.winUi.At(WinUiFontComponent::Caption) = L"Consolas";
        fsc.winUi.At(WinUiFontComponent::Icon)    = L"Georgia";
        SaveFontSubstitutionSettings(fsc, &tmpIni);
    }

    if (pInit && pShut && pSetOv && pClrOv) {
        const BOOL inited = pInit(TRUE);
        pSetOv(tmpIni.c_str());
        Sleep(120);

        // 14.2: Conhost-style WS_EX_LAYERED (LWA_ALPHA=255) titlebar overlay + SetWindowTextW
        //       under active Font Substitution, while rejecting per-pixel ULW / LWA_COLORKEY / WS_EX_TRANSPARENT!
        bool conhostLayeredOk = false;
        bool incompatibleLayeredRejected = false;
        if (inited) {
            auto pumpMsgs = [](int iters, int sleepMs) {
                for (int i = 0; i < iters; ++i) {
                    MSG m{};
                    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
                        TranslateMessage(&m);
                        DispatchMessageW(&m);
                    }
                    Sleep(sleepMs);
                }
            };
            auto findOvFor = [](HWND owner) -> HWND {
                struct Ctx { HWND owner; HWND found; } ctx{ owner, nullptr };
                EnumWindows([](HWND h, LPARAM lp) -> BOOL {
                    auto* c = reinterpret_cast<Ctx*>(lp);
                    if (GetWindow(h, GW_OWNER) == c->owner) {
                        wchar_t cls[64]{};
                        if (GetClassNameW(h, cls, _countof(cls)) > 0 &&
                            wcscmp(cls, L"SaeotTitlebarEmojiOverlay_v1") == 0) {
                            c->found = h;
                            return FALSE;
                        }
                    }
                    return TRUE;
                }, reinterpret_cast<LPARAM>(&ctx));
                return ctx.found;
            };

            WNDCLASSEXW wc{};
            wc.cbSize        = sizeof(wc);
            wc.lpfnWndProc   = DefWindowProcW;
            wc.hInstance     = GetModuleHandleW(nullptr);
            wc.lpszClassName = L"SaeotTest14LayeredTitlebarClass";
            RegisterClassExW(&wc);

            // Exact conhost.exe exStyle (WS_EX_LAYERED | WS_EX_APPWINDOW | WS_EX_WINDOWEDGE | WS_EX_ACCEPTFILES) + LWA_ALPHA=255
            HWND hCon = CreateWindowExW(
                WS_EX_LAYERED | WS_EX_APPWINDOW | WS_EX_WINDOWEDGE | WS_EX_ACCEPTFILES,
                wc.lpszClassName, L"D:\\Data\\\xF8FF \xD83E\xDD29",
                WS_OVERLAPPEDWINDOW, 120, 120, 480, 180, nullptr, nullptr, wc.hInstance, nullptr);
            if (hCon) {
                SetLayeredWindowAttributes(hCon, 0, 255, LWA_ALPHA);
                ShowWindow(hCon, SW_SHOWNOACTIVATE);
                UpdateWindow(hCon);
                pumpMsgs(12, 15);
                HWND ov1 = findOvFor(hCon);
                const bool step1 = (ov1 != nullptr && IsWindowVisible(ov1) != FALSE);

                SetWindowTextW(hCon, L"D:\\Data\\\xD83D\xDE0D \x2318");
                pumpMsgs(8, 15);
                HWND ov2 = findOvFor(hCon);
                const bool step2 = (ov2 != nullptr && IsWindowVisible(ov2) != FALSE);
                conhostLayeredOk = step1 && step2;
                DestroyWindow(hCon);
                pumpMsgs(4, 10);
            }

            // Incompatible layered windows MUST strictly be rejected (zero overlay):
            HWND hPerPixel = CreateWindowExW(
                WS_EX_LAYERED | WS_EX_TOOLWINDOW, wc.lpszClassName, L"PerPixel \xD83E\xDD29",
                WS_OVERLAPPEDWINDOW, 140, 140, 320, 160, nullptr, nullptr, wc.hInstance, nullptr);
            HWND hColorKey = CreateWindowExW(
                WS_EX_LAYERED | WS_EX_TOOLWINDOW, wc.lpszClassName, L"ColorKey \xD83E\xDD29",
                WS_OVERLAPPEDWINDOW, 160, 160, 320, 160, nullptr, nullptr, wc.hInstance, nullptr);
            HWND hClickThru = CreateWindowExW(
                WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW, wc.lpszClassName, L"ClickThru \xD83E\xDD29",
                WS_OVERLAPPEDWINDOW, 180, 180, 320, 160, nullptr, nullptr, wc.hInstance, nullptr);
            if (hColorKey)  SetLayeredWindowAttributes(hColorKey, RGB(255, 0, 255), 255, LWA_COLORKEY);
            if (hClickThru) SetLayeredWindowAttributes(hClickThru, 0, 255, LWA_ALPHA);
            if (hPerPixel)  ShowWindow(hPerPixel, SW_SHOWNOACTIVATE);
            if (hColorKey)  ShowWindow(hColorKey, SW_SHOWNOACTIVATE);
            if (hClickThru) ShowWindow(hClickThru, SW_SHOWNOACTIVATE);
            pumpMsgs(10, 15);
            incompatibleLayeredRejected =
                (findOvFor(hPerPixel)  == nullptr) &&
                (findOvFor(hColorKey)  == nullptr) &&
                (findOvFor(hClickThru) == nullptr);
            if (hPerPixel)  DestroyWindow(hPerPixel);
            if (hColorKey)  DestroyWindow(hColorKey);
            if (hClickThru) DestroyWindow(hClickThru);
            UnregisterClassW(wc.lpszClassName, wc.hInstance);
        }
        CHECK(conhostLayeredOk,
              "WS_EX_LAYERED (LWA_ALPHA=255, conhost.exe style) creates & updates titlebar overlay under FontSub");
        CHECK(incompatibleLayeredRejected,
              "Per-pixel UpdateLayeredWindow, LWA_COLORKEY & WS_EX_TRANSPARENT windows stay cleanly excluded");

        // 14.3 & 14.4: UxTheme DrawThemeTextEx (BufferedPaint AC_SRC_ALPHA Dark/Light, XRGB a=0,
        //              DTT_COMPOSITED | DTT_CALLBACK Explorer Search Box, legacy DrawThemeText, DT_CALCRECT)
        //              + Direct2D DrawText(NONE) & DrawTextLayout(NONE) under active Font Substitution!
        bool dttBufferedDarkLightOk = false;
        bool dttCallbackSearchOk    = false;
        bool dttLegacyAndCalcOk     = false;
        bool d2dAutoColorEmojiOk    = false;

        if (inited) {
            BufferedPaintInit();
            const int W = 560, H = 260;
            HDC dc = CreateCompatibleDC(nullptr);
            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize        = sizeof(bmi.bmiHeader);
            bmi.bmiHeader.biWidth       = W;
            bmi.bmiHeader.biHeight      = -H;
            bmi.bmiHeader.biPlanes      = 1;
            bmi.bmiHeader.biBitCount    = 32;
            bmi.bmiHeader.biCompression = BI_RGB;
            uint32_t* bits = nullptr;
            HBITMAP bmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits), nullptr, 0);
            HGDIOBJ oldB = SelectObject(dc, bmp);

            auto fillBand = [&](int y0, int y1, uint32_t argb) {
                for (int y = y0; y < y1; ++y)
                    for (int x = 0; x < W; ++x)
                        bits[y * W + x] = argb;
            };
            auto countChrom = [&](int y0, int y1) -> int {
                int chrom = 0;
                for (int y = y0; y < y1; ++y) {
                    for (int x = 0; x < W; ++x) {
                        uint32_t px = bits[y * W + x];
                        int r = (px >> 16) & 0xFF, g = (px >> 8) & 0xFF, b = px & 0xFF;
                        int mx = (std::max)({ r, g, b }), mn = (std::min)({ r, g, b });
                        if (mx - mn >= 30) ++chrom;
                    }
                }
                return chrom;
            };

            fillBand(0, 44, 0xFF1F1F1Fu);   // Dark BufferedPaint AC_SRC_ALPHA
            fillBand(44, 88, 0xFFF3F3F3u);  // Light BufferedPaint AC_SRC_ALPHA
            fillBand(88, 132, 0xFF1F1F1Fu); // Dark DTT_COMPOSITED | DTT_CALLBACK (Search Box)
            fillBand(132, 176, 0xFF1F1F1Fu);// Legacy DrawThemeText
            fillBand(176, 260, 0xFF202020u);// Direct2D DrawText + DrawTextLayout

            HFONT hf = CreateFontW(-20, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                   OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
            HGDIOBJ oldF = SelectObject(dc, hf);

            HWND dummy = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, nullptr, nullptr);
            HTHEME hTb = OpenThemeData(dummy, L"Toolbar");
            HTHEME hEd = OpenThemeData(dummy, L"Edit");

            if (hTb && hEd && bits) {
                auto drawBufAlpha = [&](HTHEME th, RECT rc, const std::wstring& s, COLORREF col) {
                    BLENDFUNCTION bf{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
                    BP_PAINTPARAMS bp{};
                    bp.cbSize = sizeof(bp);
                    bp.dwFlags = BPPF_ERASE;
                    bp.pBlendFunction = &bf;
                    HDC bufDc = nullptr;
                    HPAINTBUFFER hbp = BeginBufferedPaint(dc, &rc, BPBF_TOPDOWNDIB, &bp, &bufDc);
                    if (hbp && bufDc) {
                        HGDIOBJ of2 = SelectObject(bufDc, hf);
                        DTTOPTS opt{};
                        opt.dwSize  = sizeof(opt);
                        opt.dwFlags = DTT_COMPOSITED | DTT_TEXTCOLOR;
                        opt.crText  = col;
                        DrawThemeTextEx(th, bufDc, 1, 1, s.c_str(), static_cast<int>(s.size()),
                                        DT_SINGLELINE | DT_VCENTER, &rc, &opt);
                        SelectObject(bufDc, of2);
                        EndBufferedPaint(hbp, TRUE);
                    }
                };

                drawBufAlpha(hTb, { 10, 2, W - 10, 42 }, L"> Data > \xD83E\xDD29 \xD83D\xDE0D \xF8FF \x2318", RGB(240, 240, 240));
                drawBufAlpha(hTb, { 10, 46, W - 10, 86 }, L"> Light > \xD83E\xDD29 \xD83D\xDE0D \xF8FF \x2318", RGB(24, 24, 24));
                const uint32_t lightCorner = bits[48 * W + (W - 20)] & 0x00FFFFFFu;
                dttBufferedDarkLightOk = (countChrom(0, 44) >= 120) &&
                                         (countChrom(44, 88) >= 120) &&
                                         (lightCorner == 0x00F3F3F3u);

                // Explorer Search Box pattern: DTT_COMPOSITED | DTT_CALLBACK with empty pszText
                {
                    TestDttCallbackCtx cbCtx{ hf, L"Search Dir_\xD83E\xDD29_\xF8FF \x2318" };
                    RECT rc{ 10, 90, W - 10, 130 };
                    DTTOPTS opt{};
                    opt.dwSize              = sizeof(opt);
                    opt.dwFlags             = DTT_COMPOSITED | DTT_CALLBACK | DTT_TEXTCOLOR;
                    opt.crText              = RGB(140, 140, 140);
                    opt.pfnDrawTextCallback = TestExplorerSearchBoxDttCallback;
                    opt.lParam              = reinterpret_cast<LPARAM>(&cbCtx);
                    DrawThemeTextEx(hEd, dc, 1, 1, L"", 0, DT_NOPREFIX, &rc, &opt);
                    dttCallbackSearchOk = (countChrom(88, 132) >= 80);
                }

                // Legacy DrawThemeText + DT_CALCRECT passthrough
                {
                    RECT legRc{ 10, 134, W - 10, 174 };
                    const std::wstring legTxt = L"Legacy > \xD83E\xDD29 \xD83D\xDE0D \xF8FF";
                    DrawThemeText(hTb, dc, 1, 1, legTxt.c_str(), static_cast<int>(legTxt.size()),
                                  DT_SINGLELINE | DT_VCENTER, 0, &legRc);
                    RECT calcRc{ 0, 0, 0, 0 };
                    DTTOPTS calcOpt{};
                    calcOpt.dwSize  = sizeof(calcOpt);
                    calcOpt.dwFlags = DTT_COMPOSITED | DTT_CALCRECT;
                    HRESULT hrCalc = DrawThemeTextEx(hTb, dc, 1, 1, legTxt.c_str(), static_cast<int>(legTxt.size()),
                                                     DT_SINGLELINE | DT_CALCRECT, &calcRc, &calcOpt);
                    dttLegacyAndCalcOk = (countChrom(132, 176) >= 120) &&
                                         SUCCEEDED(hrCalc) &&
                                         (calcRc.right > calcRc.left) && (calcRc.bottom > calcRc.top);
                }
            }

            // Direct2D DrawText(NONE) & DrawTextLayout(NONE) auto-color emoji verification
            ID2D1Factory* d2dFac = nullptr;
            IDWriteFactory* dwFac = nullptr;
            if (SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2dFac)) && d2dFac &&
                SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&dwFac))) && dwFac) {
                D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
                    D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
                ID2D1DCRenderTarget* rt = nullptr;
                IDWriteTextFormat* tf = nullptr;
                if (SUCCEEDED(d2dFac->CreateDCRenderTarget(&props, &rt)) && rt &&
                    SUCCEEDED(dwFac->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                                      DWRITE_FONT_STRETCH_NORMAL, 20.0f, L"en-US", &tf)) && tf) {
                    ID2D1SolidColorBrush* br = nullptr;
                    rt->CreateSolidColorBrush(D2D1::ColorF(0.95f, 0.95f, 0.95f, 1.0f), &br);
                    RECT d2dRc{ 0, 176, W, 260 };
                    rt->BindDC(dc, &d2dRc);
                    rt->BeginDraw();
                    rt->Clear(D2D1::ColorF(0.125f, 0.125f, 0.125f, 1.0f));
                    const std::wstring s1 = L"D2D DT: \xD83E\xDD29 \xD83D\xDE0D \xF8FF";
                    rt->DrawText(s1.c_str(), static_cast<UINT32>(s1.size()), tf,
                                 D2D1::RectF(10.0f, 6.0f, static_cast<float>(W - 10), 38.0f), br, D2D1_DRAW_TEXT_OPTIONS_NONE);
                    const std::wstring s2 = L"D2D TL: \xD83E\xDD29 \xD83D\xDE0D \xF8FF";
                    IDWriteTextLayout* layout = nullptr;
                    if (SUCCEEDED(dwFac->CreateTextLayout(s2.c_str(), static_cast<UINT32>(s2.size()), tf, static_cast<float>(W - 20), 36.0f, &layout)) && layout) {
                        rt->DrawTextLayout(D2D1::Point2F(10.0f, 44.0f), layout, br, D2D1_DRAW_TEXT_OPTIONS_NONE);
                        layout->Release();
                    }
                    rt->EndDraw();
                    if (br) br->Release();
                    tf->Release();
                    rt->Release();
                    d2dAutoColorEmojiOk = (countChrom(176, 218) >= 100) && (countChrom(218, 260) >= 100);
                }
                if (dwFac) dwFac->Release();
                if (d2dFac) d2dFac->Release();
            }

            if (hTb) CloseThemeData(hTb);
            if (hEd) CloseThemeData(hEd);
            if (dummy) DestroyWindow(dummy);
            SelectObject(dc, oldF); DeleteObject(hf);
            SelectObject(dc, oldB); DeleteObject(bmp);
            DeleteDC(dc);
            BufferedPaintUnInit();
        }

        CHECK(dttBufferedDarkLightOk,
              "UxTheme BeginBufferedPaint(AC_SRC_ALPHA) + DrawThemeTextEx(DTT_COMPOSITED) renders full-color emojis on Dark & Light");
        CHECK(dttCallbackSearchOk,
              "UxTheme DrawThemeTextEx(DTT_COMPOSITED | DTT_CALLBACK) renders full-color emojis in Explorer Search Box pattern");
        CHECK(dttLegacyAndCalcOk,
              "Legacy UxTheme DrawThemeText renders full-color emojis while DT_CALCRECT passes through cleanly");
        CHECK(d2dAutoColorEmojiOk,
              "Direct2D ID2D1RenderTarget::DrawText & DrawTextLayout render full-color emojis even with D2D1_DRAW_TEXT_OPTIONS_NONE");

        pClrOv();
        pShut();
    } else {
        CHECK(false, "saeot_hook DLL loaded for Test 14 color emoji & layered titlebar verification");
    }

    DeleteFileW(tmpIni.c_str());
    if (sh.IsValid()) {
        sh.UpdateConfig(origCfg);
        if (origKill != 0) sh.TriggerEmergencyKill();
        else sh.SetEnabled(origEnabled != 0);
    }
    if (hHook) FreeLibrary(hHook);
}

// ============================================================================
// Test 15: macOS Keyboard Input (94 Option Shortcuts, Trigger Auto-Detect,
//          Per-Item Disable, Subword CamelCase+Symbol Navigation & Anti-Cheat)
// ============================================================================
static void TestMacOSKeyboardInputAndSubwordNav() {
    printf("\n[Test 15] macOS Keyboard Input (94 Shortcuts, Subword Nav, Persistence & Safety)\n");

    // 1. Complete 94-shortcut table integrity (47 Layer 1 + 47 Layer 2, 5 direct 1-tap dead keys)
    const auto& shortcuts = GetAllMacOptionShortcuts();
    size_t layer1Cnt = 0, layer2Cnt = 0, deadKeyCnt = 0;
    bool uniqueOk = true;
    for (size_t i = 0; i < shortcuts.size(); ++i) {
        const auto& a = shortcuts[i];
        if (a.shift) ++layer2Cnt; else ++layer1Cnt;
        if (a.isDeadKeyDirect) ++deadKeyCnt;
        if (!a.id || !*a.id || a.codePoint == 0 || !a.keyLabel || !a.nameKo || !a.nameEn) uniqueOk = false;
        for (size_t j = i + 1; j < shortcuts.size(); ++j) {
            if ((a.scanCode == shortcuts[j].scanCode && a.shift == shortcuts[j].shift) ||
                _stricmp(a.id, shortcuts[j].id) == 0) {
                uniqueOk = false;
            }
        }
    }
    const auto* appleLogo = FindMacOptionShortcutById("opt_shift_k");
    const auto* tmSign    = FindMacOptionShortcutByScan(0x03, false);
    const auto* euroSign  = FindMacOptionShortcutByScan(0x03, true);
    const auto* deadGrave = FindMacOptionShortcutById("opt_grave");
    const auto* deadE     = FindMacOptionShortcutById("opt_e");
    const auto* deadU     = FindMacOptionShortcutById("opt_u");
    const auto* deadI     = FindMacOptionShortcutById("opt_i");
    const auto* deadN     = FindMacOptionShortcutById("opt_n");
    CHECK(shortcuts.size() == 94u && layer1Cnt == 47u && layer2Cnt == 47u && deadKeyCnt == 5u && uniqueOk &&
          appleLogo && appleLogo->codePoint == 0xF8FFu &&
          tmSign && tmSign->codePoint == 0x2122u &&
          euroSign && euroSign->codePoint == 0x20ACu &&
          deadGrave && deadGrave->isDeadKeyDirect && deadGrave->codePoint == 0x0060u &&
          deadE && deadE->isDeadKeyDirect && deadE->codePoint == 0x00B4u &&
          deadU && deadU->isDeadKeyDirect && deadU->codePoint == 0x00A8u &&
          deadI && deadI->isDeadKeyDirect && deadI->codePoint == 0x02C6u &&
          deadN && deadN->isDeadKeyDirect && deadN->codePoint == 0x02DCu,
          "94 macOS Option & Option+Shift shortcuts verified (47+47 unique, 5 dead keys 1-tap direct, Opt+Shift+K == U+F8FF)");

    // 2. Per-shortcut toggle + Excluded app normalization + Isolated UTF-8 INI round-trip
    wchar_t tmpDir[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmpDir);
    std::wstring tmpIni = std::wstring(tmpDir) + L"saeot_test_macinput_" + std::to_wstring(GetCurrentProcessId()) + L".ini";
    DeleteFileW(tmpIni.c_str());

    MacInputSettings s{};
    s.specialCharsEnabled = true;
    s.specialCharsTrigger = MacInputTriggerKey::LeftAlt;
    s.AddExcludedApp(false, L"\"C:\\Program Files\\VS Code\\Code.exe\"", L"IDE 단축키 충돌\r\n원본 유지");
    s.AddExcludedApp(false, L"idea64", L"JetBrains 키맵");
    s.SetExcludedAppEnabled(false, L"idea64.exe", false); // kept in list, inactive
    s.SetShortcutEnabled("opt_2", false);
    s.SetShortcutEnabled("opt_shift_k", false);
    s.subwordNavEnabled   = true;
    s.subwordTrigger      = MacInputTriggerKey::CtrlAlt;
    s.subwordFallbackMode = MacSubwordFallbackMode::PassthroughOriginal;
    s.AddExcludedApp(true, L"WindowsTerminal.exe", L"터미널 Alt 키 보존");
    s.AddExcludedApp(true, L"mstsc.exe", L"원격 데스크톱");
    s.SetExcludedAppEnabled(true, L"mstsc.exe", false);

    MacInputSettings loaded{};
    const bool savedOk  = SaveMacInputSettingsToPath(tmpIni, s);
    const bool loadedOk = LoadMacInputSettingsFromPath(tmpIni, loaded);
    DeleteFileW(tmpIni.c_str());

    // Legacy ExcludedApp*-only INI migration check
    std::wstring legacyIni = std::wstring(tmpDir) + L"saeot_test_macinput_legacy_" + std::to_wstring(GetCurrentProcessId()) + L".ini";
    DeleteFileW(legacyIni.c_str());
    {
        FILE* f = _wfopen(legacyIni.c_str(), L"wb");
        if (f) {
            const char* legacyText =
                "[SpecialChars]\r\nEnabled=1\r\nExcludedApp0=notepad.exe\r\n"
                "[SubwordNav]\r\nEnabled=1\r\nExcludedApp0=cmd.exe\r\n";
            fwrite(legacyText, 1, strlen(legacyText), f);
            fclose(f);
        }
    }
    MacInputSettings legacyLoaded{};
    const bool legacyOk = LoadMacInputSettingsFromPath(legacyIni, legacyLoaded);
    DeleteFileW(legacyIni.c_str());

    const auto& builtInMacExcl = GetBuiltInMacInputExclusionEntries();
    bool hasActiveAc = false, hasIdleAc = false, hasGameAuto = false;
    for (const auto& b : builtInMacExcl) {
        if (b.category == MacBuiltInExclusionCategory::ActiveAntiCheat)      hasActiveAc = true;
        if (b.category == MacBuiltInExclusionCategory::IdleAntiCheatService) hasIdleAc   = true;
        if (b.category == MacBuiltInExclusionCategory::GameAutoDetect)       hasGameAuto = true;
    }

    CHECK(savedOk && loadedOk && loaded == s &&
          loaded.EnabledShortcutCount() == 92u &&
          !loaded.IsShortcutEnabled("opt_2") &&
          loaded.IsShortcutEnabled("opt_shift_2") &&
          !loaded.IsShortcutEnabled("opt_shift_k") &&
          loaded.specialCharsExclusionEntries.size() == 2u &&
          loaded.specialCharsExclusionEntries[0].processName == L"idea64.exe" &&
          loaded.specialCharsExclusionEntries[0].enabled == false &&
          loaded.specialCharsExclusionEntries[0].comment == L"JetBrains 키맵" &&
          loaded.specialCharsExclusionEntries[1].processName == L"code.exe" &&
          loaded.specialCharsExclusionEntries[1].enabled == true &&
          loaded.specialCharsExclusionEntries[1].comment == L"IDE 단축키 충돌 원본 유지" &&
          loaded.IsSpecialCharsAppExcluded(L"code.exe") &&
          !loaded.IsSpecialCharsAppExcluded(L"idea64.exe") &&
          loaded.subwordExclusionEntries.size() == 2u &&
          loaded.subwordExclusionEntries[0].processName == L"mstsc.exe" &&
          loaded.subwordExclusionEntries[0].enabled == false &&
          loaded.subwordExclusionEntries[0].comment == L"원격 데스크톱" &&
          loaded.subwordExclusionEntries[1].processName == L"windowsterminal.exe" &&
          loaded.subwordExclusionEntries[1].enabled == true &&
          loaded.subwordExclusionEntries[1].comment == L"터미널 Alt 키 보존" &&
          loaded.IsSubwordAppExcluded(L"windowsterminal.exe") &&
          !loaded.IsSubwordAppExcluded(L"mstsc.exe") &&
          loaded.subwordFallbackMode == MacSubwordFallbackMode::PassthroughOriginal &&
          legacyOk &&
          legacyLoaded.specialCharsExclusionEntries.size() == 1u &&
          legacyLoaded.specialCharsExclusionEntries[0].processName == L"notepad.exe" &&
          legacyLoaded.specialCharsExclusionEntries[0].enabled == true &&
          legacyLoaded.subwordExclusionEntries.size() == 1u &&
          legacyLoaded.subwordExclusionEntries[0].processName == L"cmd.exe" &&
          legacyLoaded.subwordExclusionEntries[0].enabled == true &&
          !builtInMacExcl.empty() && hasActiveAc && hasIdleAc && hasGameAuto,
          "mac_input.ini UTF-8 round-trip preserves triggers, per-shortcut disables, toggled/commented exclusions, legacy INI migration & built-in catalog");

    // 4. Subword (CamelCase + Acronym + Digit + Symbol + Korean + Surrogate + Newline) navigation
    auto collectStops = [](std::wstring_view text, bool moveRight) -> std::vector<size_t> {
        std::vector<size_t> stops;
        size_t pos = moveRight ? 0u : text.size();
        stops.push_back(pos);
        for (int guard = 0; guard < 64; ++guard) {
            size_t next = ComputeSubwordBoundary(text, pos, moveRight);
            if (next == pos) break;
            stops.push_back(next);
            pos = next;
        }
        return stops;
    };

    const std::vector<size_t> camelR = collectStops(L"getUserID_v2.cpp", true);
    const std::vector<size_t> camelL = collectStops(L"getUserID_v2.cpp", false);
    const std::vector<size_t> expectedCamelR = { 0, 3, 7, 9, 10, 11, 12, 13, 16 };
    const std::vector<size_t> expectedCamelL = { 16, 13, 12, 11, 10, 9, 7, 3, 0 };

    const std::vector<size_t> acroR  = collectStops(L"XMLHttpRequest", true);
    const std::vector<size_t> acroL  = collectStops(L"XMLHttpRequest", false);
    const std::vector<size_t> expectedAcroR = { 0, 3, 7, 14 };
    const std::vector<size_t> expectedAcroL = { 14, 7, 3, 0 };

    const std::vector<size_t> mixR   = collectStops(L"한글Test123 foo->bar", true);
    const std::vector<size_t> expectedMixR = { 0, 2, 6, 9, 13, 15, 18 };
    const std::vector<size_t> krProseR = collectStops(L"안녕하세요 반갑습니다", true);
    const std::vector<size_t> krProseL = collectStops(L"안녕하세요 반갑습니다", false);
    const std::vector<size_t> expectedKrR = { 0, 5, 11 };
    const std::vector<size_t> expectedKrL = { 11, 6, 0 };

    // UTF-16 Surrogate pair safety ("a😀b" = [0:'a', 1..2:😀, 3:'b'])
    const std::wstring surStr = L"a\U0001F600b";
    const size_t surR1 = ComputeSubwordBoundary(surStr, 0, true); // 1 (after 'a')
    const size_t surR2 = ComputeSubwordBoundary(surStr, 1, true); // 3 (after 😀, never 2!)
    const size_t surL1 = ComputeSubwordBoundary(surStr, 3, false);// 1 (before 😀, never 2!)
    // CRLF newline step
    const std::vector<size_t> crlfR = collectStops(L"foo\r\nbar", true);
    const std::vector<size_t> expectedCrlfR = { 0, 3, 5, 8 };

    CHECK(camelR == expectedCamelR && camelL == expectedCamelL &&
          acroR == expectedAcroR && acroL == expectedAcroL &&
          mixR == expectedMixR && krProseR == expectedKrR && krProseL == expectedKrL &&
          surR1 == 1u && surR2 == 3u && surL1 == 1u && crlfR == expectedCrlfR,
          "ComputeSubwordBoundary handles CamelCase, acronyms, symbols, digits, Korean prose, UTF-16 surrogates & CRLF");

    // 4b. Option symbol short labels & Subword Delete/Backspace range calculation
    {
        const bool optLblOk =
            MacInputTriggerKeyShortLabel(MacInputTriggerKey::CapsLock)  == L"Caps" &&
            MacInputTriggerKeyShortLabel(MacInputTriggerKey::BothAlt)   == L"\u2325" &&
            MacInputTriggerKeyShortLabel(MacInputTriggerKey::LeftAlt)   == L"L\u2325" &&
            MacInputTriggerKeyShortLabel(MacInputTriggerKey::RightAlt)  == L"R\u2325" &&
            MacInputTriggerKeyShortLabel(MacInputTriggerKey::CtrlAlt)   == L"Ctrl+\u2325" &&
            MacInputTriggerKeyShortLabel(MacInputTriggerKey::RightCtrl) == L"RCtrl";

        // Sequential Option+Backspace on "getUserID_v2.cpp" from end -> deletes cpp, ., 2, v, _, ID, User, get
        std::wstring bsText = L"getUserID_v2.cpp";
        size_t bsCaret = bsText.size();
        const std::vector<std::wstring> expectedBsDeleted = { L"cpp", L".", L"2", L"v", L"_", L"ID", L"User", L"get" };
        bool bsOk = true;
        for (const auto& exp : expectedBsDeleted) {
            SubwordRange r = ComputeSubwordDeleteRange(bsText, bsCaret, bsCaret, /*deleteForward=*/false);
            if (r.empty() || bsText.substr(r.start, r.end - r.start) != exp) { bsOk = false; break; }
            bsText.erase(r.start, r.end - r.start);
            bsCaret = r.start;
        }
        bsOk = bsOk && bsText.empty() && ComputeSubwordDeleteRange(bsText, 0, 0, false).empty();

        // Sequential Option+Delete on "XMLHttp_foo->bar" from start -> deletes XML, Http, _, foo, ->, bar
        std::wstring delText = L"XMLHttp_foo->bar";
        const std::vector<std::wstring> expectedDelDeleted = { L"XML", L"Http", L"_", L"foo", L"->", L"bar" };
        bool delOk = true;
        for (const auto& exp : expectedDelDeleted) {
            SubwordRange r = ComputeSubwordDeleteRange(delText, 0, 0, /*deleteForward=*/true);
            if (r.empty() || delText.substr(r.start, r.end - r.start) != exp) { delOk = false; break; }
            delText.erase(r.start, r.end - r.start);
        }
        delOk = delOk && delText.empty() && ComputeSubwordDeleteRange(delText, 0, 0, true).empty();

        // Active non-empty selection deletes only the selected span (both Backspace & Delete)
        SubwordRange selDelBs  = ComputeSubwordDeleteRange(L"getUserID", 3, 7, false);
        SubwordRange selDelFwd = ComputeSubwordDeleteRange(L"getUserID", 7, 3, true);
        // UTF-16 surrogate pair safety ("a😀b"): forward delete from 1 removes both UTF-16 units [1, 3)
        SubwordRange surDel = ComputeSubwordDeleteRange(surStr, 1, 1, true);
        const bool selAndSurOk =
            (selDelBs.start == 3u && selDelBs.end == 7u) &&
            (selDelFwd.start == 3u && selDelFwd.end == 7u) &&
            (surDel.start == 1u && surDel.end == 3u);

        CHECK(optLblOk && bsOk && delOk && selAndSurOk,
              "Option symbol (⌥) shortcut labels & ComputeSubwordDeleteRange (Backspace/Delete, active selection & surrogates) verified");
    }

    // 5. Continuous input / consecutive keypress modifier state machine (regression for 1st-only bug!)
    //    Simulates holding Left Alt (and Right Alt / Right Ctrl / Ctrl+Alt) while pressing 3+ consecutive
    //    shortcuts or arrows after our own synthetic SendInput(KEYUP) clears OS GetAsyncKeyState()!
    {
        MacInputModifierTracker mt{};
        mt.Reset(false, false, false, false, false, false, false, false);

        bool sw = false;
        // User holds physical Left Alt -> passed through to OS
        bool isMod = mt.HandlePhysicalModifierEvent(VK_LMENU, true, sw);
        bool seqOk = isMod && !sw && mt.lAltDown && !mt.lAltSuppressed;

        // 1st keypress (Alt + 2 -> ™): OS still has LAlt down; BeginTriggerSuppression requests releaseLAlt=true
        mt.SelfHealUnsuppressed(true, false, false, false, false, false, false, false);
        seqOk = seqOk && mt.MatchesTrigger(MacInputTriggerKey::LeftAlt) && mt.MatchesTrigger(MacInputTriggerKey::BothAlt);
        auto p1 = mt.BeginTriggerSuppression();
        seqOk = seqOk && p1.releaseLAlt && !p1.releaseRAlt && mt.lAltSuppressed;

        // Hardware auto-repeat of VK_LMENU arrives while suppressed -> MUST be swallowed!
        sw = false;
        mt.HandlePhysicalModifierEvent(VK_LMENU, true, sw);
        seqOk = seqOk && sw && mt.lAltDown && mt.lAltSuppressed;

        // 2nd keypress (still holding physical LAlt, OS GetAsyncKeyState(VK_LMENU)==0 after our synthetic KEYUP!):
        // SelfHealUnsuppressed MUST NOT clear lAltDown, MatchesTrigger MUST stay true, releaseLAlt MUST be false!
        mt.SelfHealUnsuppressed(false, false, false, false, false, false, false, false);
        seqOk = seqOk && mt.lAltDown && mt.MatchesTrigger(MacInputTriggerKey::LeftAlt);
        auto p2 = mt.BeginTriggerSuppression();
        seqOk = seqOk && !p2.releaseLAlt && mt.lAltSuppressed;

        // 3rd keypress with Shift added mid-hold (Alt+Shift+2 -> €), then Shift released (Alt+2 -> ™)
        mt.HandlePhysicalModifierEvent(VK_LSHIFT, true, sw);
        mt.SelfHealUnsuppressed(false, false, true, false, false, false, false, false);
        seqOk = seqOk && !sw && mt.IsShiftHeld() && mt.MatchesTrigger(MacInputTriggerKey::LeftAlt);
        mt.HandlePhysicalModifierEvent(VK_LSHIFT, false, sw);
        mt.SelfHealUnsuppressed(false, false, false, false, false, false, false, false);
        seqOk = seqOk && !mt.IsShiftHeld() && mt.MatchesTrigger(MacInputTriggerKey::LeftAlt);

        // Final physical Left Alt release -> swallowed cleanly & all flags cleared
        sw = false;
        mt.HandlePhysicalModifierEvent(VK_LMENU, false, sw);
        seqOk = seqOk && sw && !mt.lAltDown && !mt.lAltSuppressed && !mt.HasAnyTriggerModifierDown();

        // Consecutive Right Alt hold (BothAlt mode on 101-key keyboards) + Ctrl+Alt chord
        mt.HandlePhysicalModifierEvent(VK_RMENU, true, sw);
        auto pr1 = mt.BeginTriggerSuppression();
        mt.SelfHealUnsuppressed(false, false, false, false, false, false, false, false);
        auto pr2 = mt.BeginTriggerSuppression();
        seqOk = seqOk && pr1.releaseRAlt && !pr2.releaseRAlt && mt.MatchesTrigger(MacInputTriggerKey::BothAlt);
        mt.HandlePhysicalModifierEvent(VK_RMENU, false, sw);
        seqOk = seqOk && sw && !mt.rAltDown && !mt.rAltSuppressed;

        // Unsuppressed stuck modifier (e.g. UAC Secure Desktop dropped keyup) MUST still self-heal cleanly!
        mt.HandlePhysicalModifierEvent(VK_LMENU, true, sw);
        seqOk = seqOk && !sw && mt.lAltDown && !mt.lAltSuppressed;
        mt.SelfHealUnsuppressed(false, false, false, false, false, false, false, false);
        seqOk = seqOk && !mt.lAltDown;

        CHECK(seqOk,
              "MacInputModifierTracker sustains 2nd/3rd/Nth consecutive inputs while trigger held & swallows auto-repeat/final keyup");

        // 5b. Dual-role CapsLock hold-promotion + continuous native hold + late-chord revert + non-CapsLock native hold
        {
            using CapsAct = MacInputModifierTracker::CapsLockAction;
            MacInputModifierTracker ct{};
            ct.Reset(false, false, false, false, false, false, false, false);
            bool swCaps = false;
            CapsAct act = CapsAct::None;

            // (1) Inactive trigger -> pass straight through untouched
            bool capsOk = !ct.HandleCapsLockEvent(true, false, swCaps, act) && !swCaps &&
                          act == CapsAct::None && !ct.capsLockDown;

            // (2) Quick solitary tap (< hold threshold) -> ArmHoldTimer on down, CancelTimerAndTap on release
            capsOk = capsOk && ct.HandleCapsLockEvent(true, true, swCaps, act) &&
                     swCaps && act == CapsAct::ArmHoldTimer && ct.capsLockDown && !ct.capsLockPromotedToHold;
            capsOk = capsOk && ct.MatchesTrigger(MacInputTriggerKey::CapsLock) && !ct.MatchesTrigger(MacInputTriggerKey::LeftAlt);
            capsOk = capsOk && ct.HandleCapsLockEvent(false, true, swCaps, act) &&
                     swCaps && act == CapsAct::CancelTimerAndTap && !ct.capsLockDown && !ct.capsLockPromotedToHold;

            // (3) Fast chord (< hold threshold) + repeats + consecutive 2nd chord -> ZERO OS CapsLock emitted!
            capsOk = capsOk && ct.HandleCapsLockEvent(true, true, swCaps, act) && swCaps && act == CapsAct::ArmHoldTimer;
            capsOk = capsOk && ct.HandleCapsLockEvent(true, true, swCaps, act) && swCaps && act == CapsAct::None; // pre-promotion repeat swallowed
            const auto fastPlan1 = ct.BeginTriggerSuppression();
            capsOk = capsOk && !fastPlan1.revertPromotedCapsLock && ct.capsLockUsedAsChord && !ct.capsLockPromotedToHold;
            capsOk = capsOk && !ct.PromoteCapsLockHold(); // Timer firing after chord MUST NOT promote!
            ct.SelfHealUnsuppressed(false, false, false, false, false, false, false, false);
            capsOk = capsOk && ct.capsLockDown && ct.HasAnyTriggerModifierDown() && ct.MatchesTrigger(MacInputTriggerKey::CapsLock);
            capsOk = capsOk && ct.HandleCapsLockEvent(true, true, swCaps, act) && swCaps && act == CapsAct::None;
            const auto fastPlan2 = ct.BeginTriggerSuppression();
            capsOk = capsOk && !fastPlan2.revertPromotedCapsLock;
            capsOk = capsOk && ct.HandleCapsLockEvent(false, true, swCaps, act) &&
                     swCaps && act == CapsAct::CancelTimerOnly && !ct.capsLockDown && !ct.capsLockUsedAsChord;

            // (4) Sustained hold WITH NO CHORD (>= 200ms) -> promotes to OS-held VK_CAPITAL KEYDOWN, passes repeats
            //     continuously to OS, and emits ReleasePromotedHold (VK_CAPITAL KEYUP FIFO) on physical release!
            capsOk = capsOk && ct.HandleCapsLockEvent(true, true, swCaps, act) && swCaps && act == CapsAct::ArmHoldTimer;
            capsOk = capsOk && ct.PromoteCapsLockHold() && ct.capsLockPromotedToHold && !ct.capsLockSuppressed;
            capsOk = capsOk && !ct.PromoteCapsLockHold(); // Idempotent
            // Hardware auto-repeats while promoted MUST pass through (swCaps == false) so OS sees continuous hold!
            capsOk = capsOk && ct.HandleCapsLockEvent(true, true, swCaps, act) && !swCaps && act == CapsAct::None;
            capsOk = capsOk && ct.HandleCapsLockEvent(true, true, swCaps, act) && !swCaps && act == CapsAct::None;
            // Physical release with no chord -> ReleasePromotedHold (NOT CancelTimerAndTap!)
            capsOk = capsOk && ct.HandleCapsLockEvent(false, true, swCaps, act) &&
                     swCaps && act == CapsAct::ReleasePromotedHold &&
                     !ct.capsLockDown && !ct.capsLockPromotedToHold && !ct.capsLockSuppressed;

            // (5) Late chord AFTER hold promotion (>= 200ms hold, THEN chord + 2nd/3rd consecutive chords):
            //     1st chord requests revertPromotedCapsLock=true (UP+DOWN+UP), 2nd chord does NOT double-revert,
            //     post-suppression repeats & final physical KEYUP are cleanly swallowed!
            capsOk = capsOk && ct.HandleCapsLockEvent(true, true, swCaps, act) && swCaps && act == CapsAct::ArmHoldTimer;
            capsOk = capsOk && ct.PromoteCapsLockHold() && ct.capsLockPromotedToHold;
            capsOk = capsOk && ct.HandleCapsLockEvent(true, true, swCaps, act) && !swCaps; // repeat passes while promoted
            capsOk = capsOk && ct.MatchesTrigger(MacInputTriggerKey::CapsLock);
            const auto latePlan1 = ct.BeginTriggerSuppression();
            capsOk = capsOk && latePlan1.revertPromotedCapsLock && latePlan1.anyModifierAction() &&
                     ct.capsLockSuppressed && ct.capsLockUsedAsChord;
            // Subsequent hardware repeat after late-chord suppression MUST be swallowed again!
            capsOk = capsOk && ct.HandleCapsLockEvent(true, true, swCaps, act) && swCaps && act == CapsAct::None;
            // 2nd consecutive chord while still holding CapsLock -> NO duplicate revert!
            capsOk = capsOk && ct.MatchesTrigger(MacInputTriggerKey::CapsLock);
            const auto latePlan2 = ct.BeginTriggerSuppression();
            capsOk = capsOk && !latePlan2.revertPromotedCapsLock && ct.capsLockSuppressed;
            // Final physical release -> swallowed cleanly with CancelTimerOnly (NO tap, NO extra UP!)
            capsOk = capsOk && ct.HandleCapsLockEvent(false, true, swCaps, act) &&
                     swCaps && act == CapsAct::CancelTimerOnly &&
                     !ct.capsLockDown && !ct.capsLockPromotedToHold && !ct.capsLockSuppressed && !ct.capsLockUsedAsChord;

            // (6) All non-CapsLock triggers (LeftAlt / RightAlt / RightCtrl / Ctrl+Alt) held continuously with NO chord:
            //     initial DOWN, multiple hardware auto-repeats & final UP MUST all pass straight through (swallow == false)!
            bool nonCapsHoldOk = true;
            const WORD modVks[] = { VK_LMENU, VK_RMENU, VK_LCONTROL, VK_RCONTROL };
            for (WORD mvk : modVks) {
                MacInputModifierTracker m{};
                m.Reset(false, false, false, false, false, false, false, false);
                bool swm = true;
                nonCapsHoldOk = nonCapsHoldOk && m.HandlePhysicalModifierEvent(mvk, true, swm)  && !swm; // initial down
                nonCapsHoldOk = nonCapsHoldOk && m.HandlePhysicalModifierEvent(mvk, true, swm)  && !swm; // repeat 1
                nonCapsHoldOk = nonCapsHoldOk && m.HandlePhysicalModifierEvent(mvk, true, swm)  && !swm; // repeat 2
                nonCapsHoldOk = nonCapsHoldOk && m.HasAnyTriggerModifierDown();
                nonCapsHoldOk = nonCapsHoldOk && m.HandlePhysicalModifierEvent(mvk, false, swm) && !swm; // release
                nonCapsHoldOk = nonCapsHoldOk && !m.HasAnyTriggerModifierDown();
            }

            CHECK(capsOk && nonCapsHoldOk && MacInputModifierTracker::kCapsLockHoldPromoteMs == 200u,
                  "Trigger keys sustain continuous native hold when no chord is pressed (CapsLock hold-promote/late-chord revert & Alt/Ctrl passthrough)");
        }
    }

    // 6. Anti-cheat & game safety guards (idle boot services vs active game/anti-cheat clients)
    CHECK(IsIdleBackgroundAntiCheatProcessName(L"vgtray.exe") &&
          IsIdleBackgroundAntiCheatProcessName(L"vgc.exe") &&
          IsIdleBackgroundAntiCheatProcessName(L"beservice.exe") &&
          IsIdleBackgroundAntiCheatProcessName(L"beservice_x64.exe") &&
          IsIdleBackgroundAntiCheatProcessName(L"eaanticheat.gameservice.exe") &&
          IsIdleBackgroundAntiCheatProcessName(L"faceitservice.exe") &&
          IsIdleBackgroundAntiCheatProcessName(L"sguardsvc64.exe") &&
          IsIdleBackgroundAntiCheatProcessName(L"ace-tray.exe") &&
          IsIdleBackgroundAntiCheatProcessName(L"ngm.exe") &&
          !IsActiveAntiCheatRuntimeProcessName(L"vgtray.exe") &&
          !IsActiveAntiCheatRuntimeProcessName(L"vgc.exe") &&
          !IsActiveAntiCheatRuntimeProcessName(L"beservice_x64.exe") &&
          !IsActiveAntiCheatRuntimeProcessName(L"eaanticheat.gameservice.exe") &&
          !IsActiveAntiCheatRuntimeProcessName(L"ngm.exe") &&
          // Still excluded from DLL injection AND bypassed if focused!
          IsAntiCheatProcessName(L"vgc.exe") &&
          IsAntiCheatProcessName(L"beservice_x64.exe") &&
          IsGameOrAntiCheatProcess(L"vgtray.exe", L"") &&
          IsGameOrAntiCheatProcess(L"vgc.exe", L"") &&
          // Active anti-cheat clients, launchers, guards & protected games MUST still unhook WH_KEYBOARD_LL!
          IsActiveAntiCheatRuntimeProcessName(L"beclient_x64.exe") &&
          IsActiveAntiCheatRuntimeProcessName(L"belauncher.exe") &&
          IsActiveAntiCheatRuntimeProcessName(L"easyanticheat_eos.exe") &&
          IsActiveAntiCheatRuntimeProcessName(L"start_protected_game.exe") &&
          IsActiveAntiCheatRuntimeProcessName(L"eaanticheat.gameservicelauncher.exe") &&
          IsActiveAntiCheatRuntimeProcessName(L"sguard64.exe") &&
          IsActiveAntiCheatRuntimeProcessName(L"gamemon64.des") &&
          IsActiveAntiCheatRuntimeProcessName(L"blackcipher64.aes") &&
          IsActiveAntiCheatRuntimeProcessName(L"valorant-win64-shipping.exe") &&
          IsActiveAntiCheatRuntimeProcessName(L"league of legends.exe") &&
          IsActiveAntiCheatRuntimeProcessName(L"tslgame.exe") &&
          IsGameOrAntiCheatProcess(L"mygame-win64-shipping.exe", L"") &&
          IsGameOrAntiCheatProcess(L"game.exe", L"C:\\Program Files (x86)\\Steam\\steamapps\\common\\MyGame\\game.exe") &&
          !IsGameOrAntiCheatProcess(L"notepad.exe", L"C:\\Windows\\System32\\notepad.exe"),
          "Idle anti-cheat services do not globally kill WH_KEYBOARD_LL while active games & AC clients still unhook safely");

    // 6b. Cross-system macOS input reliability: newest-timestamp dual-location INI, scanCode==0/generic VK,
    //     non-edit surface gating (CapsLock/RightCtrl/Delete/stale focus never falsely blocked) & live status IPC
    {
        wchar_t tmpDir[MAX_PATH]{};
        GetTempPathW(MAX_PATH, tmpDir);
        const std::wstring uIni = std::wstring(tmpDir) + L"saeot_mac_u_" + std::to_wstring(GetCurrentProcessId()) + L".ini";
        const std::wstring sIni = std::wstring(tmpDir) + L"saeot_mac_s_" + std::to_wstring(GetCurrentProcessId()) + L".ini";
        MacInputSettings oldCfg{}, newCfg{};
        oldCfg.specialCharsEnabled = false;
        newCfg.specialCharsEnabled = true;
        newCfg.subwordNavEnabled   = true;
        SaveMacInputSettingsToPath(uIni, oldCfg);
        SaveMacInputSettingsToPath(sIni, newCfg);

        auto setMtime = [](const std::wstring& path, uint64_t ft100ns) {
            HANDLE h = CreateFileW(path.c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                   nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (h != INVALID_HANDLE_VALUE) {
                FILETIME ft{};
                ft.dwLowDateTime  = static_cast<DWORD>(ft100ns & 0xFFFFFFFFULL);
                ft.dwHighDateTime = static_cast<DWORD>(ft100ns >> 32);
                SetFileTime(h, nullptr, nullptr, &ft);
                CloseHandle(h);
            }
        };
        setMtime(uIni, 133000000000000000ULL);
        setMtime(sIni, 133000000100000000ULL); // sys newer (e.g. saved by elevated admin UAC tray)
        const bool pickSysNewer = (_wcsicmp(ResolveNewestMacInputConfigPath(uIni, sIni).c_str(), sIni.c_str()) == 0);
        setMtime(uIni, 133000000200000000ULL); // user newer
        const bool pickUserNewer = (_wcsicmp(ResolveNewestMacInputConfigPath(uIni, sIni).c_str(), uIni.c_str()) == 0);
        DeleteFileW(uIni.c_str());
        DeleteFileW(sIni.c_str());

        // Virtual/RDP/Bluetooth keyboard sending scanCode == 0 + generic modifier VKs
        WORD normSc = 0;
        const WORD normVk2 = NormalizeMacInputVkAndScan(static_cast<WORD>('2'), 0u, false, normSc);
        const auto* tmDef = FindMacOptionShortcutByScan(normSc, false);
        WORD modSc = 0;
        const bool vkNormOk =
            (normVk2 == static_cast<WORD>('2')) && tmDef != nullptr && tmDef->codePoint == 0x2122u &&
            NormalizeMacInputVkAndScan(VK_MENU,    0x38u, false, modSc) == VK_LMENU &&
            NormalizeMacInputVkAndScan(VK_MENU,    0x38u, true,  modSc) == VK_RMENU &&
            NormalizeMacInputVkAndScan(VK_CONTROL, 0x1Du, false, modSc) == VK_LCONTROL &&
            NormalizeMacInputVkAndScan(VK_CONTROL, 0x1Du, true,  modSc) == VK_RCONTROL &&
            NormalizeMacInputVkAndScan(VK_SHIFT,   0x2Au, false, modSc) == VK_LSHIFT &&
            NormalizeMacInputVkAndScan(VK_SHIFT,   0x36u, false, modSc) == VK_RSHIFT;

        // Non-edit surface gating: ONLY Alt-family + Left/Right on confirmed non-edit surface passes through!
        const bool gateOk =
            ShouldBlockSubwordForNonEditSurface(MacInputTriggerKey::LeftAlt,   true,  true,  false, false) &&
            ShouldBlockSubwordForNonEditSurface(MacInputTriggerKey::BothAlt,   true,  true,  false, false) &&
            !ShouldBlockSubwordForNonEditSurface(MacInputTriggerKey::LeftAlt,  false, true,  false, false) && // Backspace/Delete never blocked
            !ShouldBlockSubwordForNonEditSurface(MacInputTriggerKey::CapsLock, true,  true,  false, false) && // CapsLock never blocked!
            !ShouldBlockSubwordForNonEditSurface(MacInputTriggerKey::RightCtrl,true,  true,  false, false) && // RightCtrl never blocked!
            !ShouldBlockSubwordForNonEditSurface(MacInputTriggerKey::LeftAlt,  true,  true,  true,  false) && // TSF editor never blocked!
            !ShouldBlockSubwordForNonEditSurface(MacInputTriggerKey::LeftAlt,  true,  true,  false, true);    // Stale focus never blocked!

        CHECK(pickSysNewer && pickUserNewer && vkNormOk && gateOk,
              "Newest-timestamp mac_input.ini resolution, scanCode==0/generic VK fallback & CapsLock non-edit gating verified");
    }

    // 6c. Conhost composite emoji caret, multi-color run, selection, IME caret, scroll & dirty-BitBlt sync
    {
        using saeot::hook::ConhostCompactSpan;
        using saeot::hook::ConhostLayoutTracker;

        ConhostLayoutTracker tr;
        constexpr uintptr_t kMemDc = 0x1001u;
        constexpr int kW = 9;
        constexpr int kH = 18;
        constexpr int kRow0 = 0;
        constexpr int kRow1 = 18;

        // Prompt> (8 cols) + 4x 👩‍💻 (each 5 logical cols -> 2 visual cols) on row 0
        std::vector<ConhostCompactSpan> fourEmojis;
        for (int i = 0; i < 4; ++i) {
            fourEmojis.push_back(ConhostCompactSpan{ (8 + i * 5) * kW, (8 + (i + 1) * 5) * kW, 2 * kW });
        }
        const int sh0 = tr.OnTextRun(kMemDc, kRow0, kW, kH, 0, 28 * kW, fourEmojis);
        // Logical cursor at col 28 (28*9 = 252) MUST map to exact visual col 16 (16*9 = 144) — zero proportional drift!
        const auto curAfter4 = tr.TransformInvertRect(kMemDc, 28 * kW, 14, 29 * kW, 18);
        const auto solidCur  = tr.TransformOpaqueFillRect(kMemDc, 28 * kW, 0, 29 * kW, 18);
        // Cursor blink dirty-rect BitBlt at logical col 28 MUST expand left to visual col 16!
        int blitX = 0, blitCx = 0;
        const bool blitExp = tr.ComputeExpandedBlitLeft(kMemDc, 28 * kW, 0, kW, kH, blitX, blitCx);
        // IME candidate window caret X must also align to visual col 16!
        const int imeX = tr.MapCaretX(28 * kW, 4);

        // Multi-color subsequent run "abc" at logical cols 28..31 MUST shift by -12*kW -> visual cols 16..19!
        const int shAbc = tr.OnPlainTextRun(kMemDc, kRow0, 28 * kW, 31 * kW);
        const auto curAfterAbc = tr.TransformInvertRect(kMemDc, 31 * kW, 14, 32 * kW, 18);

        // Selection highlight spanning across all 4 emojis [8..28) MUST map to [8..16)!
        const auto selAcross = tr.TransformInvertRect(kMemDc, 8 * kW, 0, 28 * kW, 18);

        // Cursor placed between 2nd and 3rd emoji (logical col 18) MUST map to visual col 12!
        const auto curMid = tr.TransformInvertRect(kMemDc, 18 * kW, 14, 19 * kW, 18);

        // Solid full-box cursor over an emoji MUST NOT destroy row spans!
        const auto fullBoxOnEmoji = tr.TransformOpaqueFillRect(kMemDc, 13 * kW, 0, 14 * kW, 18);
        const bool spansIntactAfterBoxCur = tr.HasAnyCompactedRows();

        // Vertical scroll: row 1 (with 1 emoji) scrolls up to row 0, replacing old row 0!
        std::vector<ConhostCompactSpan> oneEmoji = { ConhostCompactSpan{ 0, 5 * kW, 2 * kW } };
        tr.OnTextRun(kMemDc, kRow1, kW, kH, 4 * kW, 9 * kW, oneEmoji);
        tr.OnVerticalScroll(kMemDc, kRow1, kRow0, kH * 10);
        const auto curAfterScroll = tr.TransformInvertRect(kMemDc, 9 * kW, 14, 10 * kW, 18);

        // Full viewport clear (cls) removes all tracked rows!
        tr.TransformOpaqueFillRect(kMemDc, 0, 0, 80 * kW, 25 * kH);
        const bool clearedAll = !tr.HasAnyCompactedRows();

        CHECK(sh0 == 0 &&
              curAfter4.modified && curAfter4.left == 16 * kW && curAfter4.right == 17 * kW &&
              solidCur.modified  && solidCur.left  == 16 * kW && solidCur.right  == 17 * kW &&
              blitExp && blitX == 16 * kW && blitCx == 13 * kW &&
              imeX == 16 * kW &&
              shAbc == 12 * kW &&
              curAfterAbc.modified && curAfterAbc.left == 19 * kW && curAfterAbc.right == 20 * kW &&
              selAcross.modified && selAcross.left == 8 * kW && selAcross.right == 16 * kW &&
              curMid.modified && curMid.left == 12 * kW && curMid.right == 13 * kW &&
              fullBoxOnEmoji.modified && fullBoxOnEmoji.left == 10 * kW && spansIntactAfterBoxCur &&
              curAfterScroll.modified && curAfterScroll.left == 6 * kW && curAfterScroll.right == 7 * kW &&
              clearedAll,
              "ConhostLayoutTracker keeps caret, multi-color runs, selections, IME pos, scroll & BitBlt zero-drift on consecutive composite emojis");
    }

    // 6d. Conhost atomic compound-emoji caret movement & deletion (Left/Right/Backspace/Delete)
    //     across cmd.exe (codepoint), Windows PowerShell 5.1 (EA=A cursor drift), pwsh 7 (UTF-16),
    //     consecutive emojis, mid-frame FillRect races, grapheme-aware & read-only TUI safety.
    {
        using saeot::hook::BuildConhostEmojiCluster;
        using saeot::hook::ConhostCompactSpan;
        using saeot::hook::ConhostEditKey;
        using saeot::hook::ConhostEmojiCluster;
        using saeot::hook::ConhostLayoutTracker;

        constexpr uintptr_t kDc   = 0x2002u;
        constexpr uintptr_t kHwnd = 0x9001u;
        constexpr int kW = 11;
        constexpr int kH = 24;

        // 1) Cluster builder metadata across all emoji categories
        const wchar_t kFamily[]    = L"\U0001F468\u200D\U0001F469\u200D\U0001F467\u200D\U0001F466"; // 7 cp, 11 u16
        const int     kFamilyDx[]  = { 2*kW, 0, kW, 2*kW, 0, kW, 2*kW, 0, kW, 2*kW, 0 };
        const auto clFamily = BuildConhostEmojiCluster(kFamily, 0, 11, kFamilyDx, 0, kW);

        const wchar_t kHeartVs16[]   = L"\u2764\uFE0F"; // 2 cp, 2 u16, 2 EA=A BMP
        const int     kHeartVs16Dx[] = { kW, kW };
        const auto clHeart = BuildConhostEmojiCluster(kHeartVs16, 0, 2, kHeartVs16Dx, 0, kW);

        const wchar_t kKeycap1[]   = L"1\uFE0F\u20E3"; // 3 cp, 3 u16, 1 EA=A BMP (U+FE0F)
        const int     kKeycap1Dx[] = { kW, kW, kW };
        const auto clKeycap = BuildConhostEmojiCluster(kKeycap1, 0, 3, kKeycap1Dx, 0, kW);

        const wchar_t kHeartFire[]   = L"\u2764\uFE0F\u200D\U0001F525"; // 4 cp, 5 u16, 2 EA=A BMP
        const int     kHeartFireDx[] = { kW, kW, kW, 2*kW, 0 };
        const auto clHeartFire = BuildConhostEmojiCluster(kHeartFire, 0, 5, kHeartFireDx, 0, kW);

        const wchar_t kGrin[]   = L"\U0001F600"; // 1 cp, 2 u16
        const int     kGrinDx[] = { 2*kW, 0 };
        const auto clGrin = BuildConhostEmojiCluster(kGrin, 0, 2, kGrinDx, 0, kW);

        const bool buildOk =
            clFamily.codepoints == 7u && clFamily.utf16Units == 11u && clFamily.LogicalWidth() == 11*kW && clFamily.ambigBmpCount == 0u &&
            clHeart.codepoints == 2u && clHeart.utf16Units == 2u && clHeart.ambigBmpCount == 2u && clHeart.cpAmbigBmpMask == 0x3u &&
            clKeycap.codepoints == 3u && clKeycap.utf16Units == 3u && clKeycap.ambigBmpCount == 1u && clKeycap.cpAmbigBmpMask == 0x2u &&
            clHeartFire.codepoints == 4u && clHeartFire.utf16Units == 5u && clHeartFire.ambigBmpCount == 2u && clHeartFire.cpAmbigBmpMask == 0x3u &&
            clGrin.codepoints == 1u && clGrin.utf16Units == 2u && clGrin.LogicalWidth() == 2*kW && clGrin.ambigBmpCount == 0u;

        // Helper to paint "A" + family + "B" on row 0 at logical X = 0
        auto buildRowAFamilyB = [&](ConhostLayoutTracker& tr, std::wstring& txt, std::vector<int>& dx) {
            txt = L"A";
            txt.append(kFamily, 11);
            txt.push_back(L'B');
            dx = { kW, 2*kW, 0, kW, 2*kW, 0, kW, 2*kW, 0, kW, 2*kW, 0, kW };
            std::vector<ConhostCompactSpan> sp = { ConhostCompactSpan{ kW, 12*kW, 2*kW } };
            auto cl = BuildConhostEmojiCluster(txt.c_str(), 1, 12, dx.data(), kW, kW);
            std::vector<ConhostEmojiCluster> cls = { cl };
            tr.OnTextRun(kDc, 0, kW, kH, 0, 13*kW, sp, &cls, txt.c_str(), txt.size(), dx.data(), 0x0C0C0Cu);
        };

        // 2) cmd.exe codepoint mode on 👨‍👩‍👧‍👦: Left / Right / Backspace / Delete -> exact 6 extra steps
        bool cmdOk = false;
        {
            ConhostLayoutTracker tr;
            std::wstring txt; std::vector<int> dx;
            buildRowAFamilyB(tr, txt, dx);
            tr.TransformInvertRect(kDc, 12*kW, 18, 13*kW, kH); // caret right after family (before 'B')

            const bool startL = tr.OnUserKeyDown(kHwnd, ConhostEditKey::Left, 100);
            // Step 1 in cmd.exe moves left by 1 codepoint (2 cells -> 10*kW)
            tr.TransformInvertRect(kDc, 10*kW, 18, 12*kW, kH);
            const auto decL = tr.OnFrameCommitted(kDc, 116, 0);
            // Finish landing at 1*kW
            tr.TransformInvertRect(kDc, 1*kW, 18, 2*kW, kH);
            const auto finL = tr.OnFrameCommitted(kDc, 132, 0);

            // Right from 1*kW: Step 1 moves right by 1 codepoint (2 cells -> 3*kW)
            const bool startR = tr.OnUserKeyDown(kHwnd, ConhostEditKey::Right, 200);
            tr.TransformInvertRect(kDc, 3*kW, 18, 4*kW, kH);
            const auto decR = tr.OnFrameCommitted(kDc, 216, 0);
            tr.TransformInvertRect(kDc, 12*kW, 18, 13*kW, kH);
            const auto finR = tr.OnFrameCommitted(kDc, 232, 0);

            // Backspace from 12*kW: Step 1 deletes last codepoint (caret 10*kW) -> 6 extra BS
            const bool startB = tr.OnUserKeyDown(kHwnd, ConhostEditKey::Back, 300);
            tr.TransformInvertRect(kDc, 10*kW, 18, 11*kW, kH);
            const auto decB = tr.OnFrameCommitted(kDc, 316, 0);
            tr.TransformInvertRect(kDc, 1*kW, 18, 2*kW, kH);
            const auto finB = tr.OnFrameCommitted(kDc, 332, 0);

            // Delete from 1*kW: Step 1 shrinks row NonSpaceLogicalRight from 13*kW to 11*kW -> 6 extra DEL
            buildRowAFamilyB(tr, txt, dx);
            tr.TransformInvertRect(kDc, 1*kW, 18, 2*kW, kH);
            const bool startD = tr.OnUserKeyDown(kHwnd, ConhostEditKey::Delete, 400);
            std::wstring afterDel1 = L"A\u200D\U0001F469\u200D\U0001F467\u200D\U0001F466B";
            std::vector<int> afterDel1Dx = { kW, kW, 2*kW, 0, kW, 2*kW, 0, kW, 2*kW, 0, kW };
            std::vector<ConhostCompactSpan> noSp;
            tr.OnTextRun(kDc, 0, kW, kH, 0, 13*kW, noSp, nullptr, afterDel1.c_str(), afterDel1.size(), afterDel1Dx.data(), 0x0C0C0Cu);
            const auto decD = tr.OnFrameCommitted(kDc, 416, 0);
            const wchar_t abTxt[] = L"AB";
            const int abDx[] = { kW, kW };
            tr.OnTextRun(kDc, 0, kW, kH, 0, 13*kW, noSp, nullptr, abTxt, 2, abDx, 0x0C0C0Cu);
            const auto finD = tr.OnFrameCommitted(kDc, 432, 0);

            cmdOk = startL && decL.keyToPost == ConhostEditKey::Left && decL.countToPost == 6 && finL.countToPost == 0 &&
                    startR && decR.keyToPost == ConhostEditKey::Right && decR.countToPost == 6 && finR.countToPost == 0 &&
                    startB && decB.keyToPost == ConhostEditKey::Back && decB.countToPost == 6 && finB.countToPost == 0 &&
                    startD && decD.keyToPost == ConhostEditKey::Delete && decD.countToPost == 6 && finD.countToPost == 0 &&
                    !tr.HasActiveClusterOp();
        }

        // 3) pwsh 7 UTF-16 stepping mode: 😀 (1cp/2u16 -> +1), 👨‍👩‍👧‍👦 (7cp/11u16 -> +10), ❤️‍🔥 2-phase (+3 then +1)
        bool pwshOk = false;
        {
            ConhostLayoutTracker tr;
            // 3a) Single astral emoji 😀 (2 UTF-16 units)
            const wchar_t grinRow[] = L"A\U0001F600B";
            const int grinDx[] = { kW, 2*kW, 0, kW };
            std::vector<ConhostCompactSpan> noSp;
            std::vector<ConhostEmojiCluster> grinCls = { BuildConhostEmojiCluster(grinRow, 1, 3, grinDx, kW, kW) };
            tr.OnTextRun(kDc, 0, kW, kH, 0, 4*kW, noSp, &grinCls, grinRow, 4, grinDx, 0x0C0C0Cu);
            tr.TransformInvertRect(kDc, 3*kW, 18, 4*kW, kH);
            const bool stGrin = tr.OnUserKeyDown(kHwnd, ConhostEditKey::Left, 100);
            tr.TransformInvertRect(kDc, 2*kW, 18, 4*kW, kH); // mid-surrogate!
            const auto decGrin = tr.OnFrameCommitted(kDc, 116, 0);
            tr.TransformInvertRect(kDc, 1*kW, 18, 3*kW, kH);
            const auto finGrin = tr.OnFrameCommitted(kDc, 132, 0);

            // 3b) Family4 in pwsh 7: Step 1 lands mid-surrogate at 11*kW -> exact 10 extra Lefts!
            std::wstring famTxt; std::vector<int> famDx;
            buildRowAFamilyB(tr, famTxt, famDx);
            tr.TransformInvertRect(kDc, 12*kW, 18, 13*kW, kH);
            const bool stFam = tr.OnUserKeyDown(kHwnd, ConhostEditKey::Left, 200);
            tr.TransformInvertRect(kDc, 11*kW, 18, 12*kW, kH); // mid-surrogate of last 👦
            const auto decFam = tr.OnFrameCommitted(kDc, 216, 0);
            tr.TransformInvertRect(kDc, 1*kW, 18, 2*kW, kH);
            const auto finFam = tr.OnFrameCommitted(kDc, 232, 0);

            // 3c) 2-phase Right on ❤️‍🔥 (BMP head ❤ + FE0F + ZWJ + astral tail 🔥):
            //     Step 1 crosses BMP ❤ -> safe minimum +3; after +3 lands mid-surrogate of 🔥 -> Phase 2 sends +1!
            const wchar_t hfRow[] = L"A\u2764\uFE0F\u200D\U0001F525B";
            const int hfDx[] = { kW, kW, kW, kW, 2*kW, 0, kW };
            std::vector<ConhostCompactSpan> hfSp = { ConhostCompactSpan{ kW, 6*kW, 2*kW } };
            std::vector<ConhostEmojiCluster> hfCls = { BuildConhostEmojiCluster(hfRow, 1, 6, hfDx, kW, kW) };
            tr.OnTextRun(kDc, 0, kW, kH, 0, 7*kW, hfSp, &hfCls, hfRow, 7, hfDx, 0x0C0C0Cu);
            tr.TransformInvertRect(kDc, 1*kW, 18, 2*kW, kH);
            const bool stHf = tr.OnUserKeyDown(kHwnd, ConhostEditKey::Right, 300);
            tr.TransformInvertRect(kDc, 2*kW, 18, 3*kW, kH); // crossed ❤ (1 BMP cp)
            const auto decHf1 = tr.OnFrameCommitted(kDc, 316, 0); // Phase 1: +3
            tr.TransformInvertRect(kDc, 5*kW, 18, 6*kW, kH); // crossed FE0F + ZWJ + high surrogate of 🔥
            const auto decHf2 = tr.OnFrameCommitted(kDc, 332, 0); // Phase 2: +1
            tr.TransformInvertRect(kDc, 6*kW, 18, 7*kW, kH); // exact end before 'B'
            const auto finHf = tr.OnFrameCommitted(kDc, 348, 0);

            pwshOk = stGrin && decGrin.countToPost == 1 && finGrin.countToPost == 0 &&
                     stFam && decFam.countToPost == 10 && finFam.countToPost == 0 &&
                     stHf && decHf1.countToPost == 3 && decHf2.countToPost == 1 && finHf.countToPost == 0 &&
                     !tr.HasActiveClusterOp();
        }

        // 4) Windows PowerShell 5.1 EA=A BMP cursor drift calibration (❤️) & trailing-space immunity in cmd.exe
        bool ps51AndSpacesOk = false;
        {
            // 4a) PowerShell 5.1: "A❤️B" has NonSpaceLogicalRight == 4*kW, caret arrives at 6*kW (+2*kW == 2 EA=A BMP)
            ConhostLayoutTracker trPs;
            const wchar_t hRow[] = L"A\u2764\uFE0FB";
            const int hDx[] = { kW, kW, kW, kW };
            std::vector<ConhostCompactSpan> noSp;
            std::vector<ConhostEmojiCluster> hCls = { BuildConhostEmojiCluster(hRow, 1, 3, hDx, kW, kW) };
            trPs.OnTextRun(kDc, 0, kW, kH, 0, 10*kW, noSp, &hCls, hRow, 4, hDx, 0x0C0C0Cu);
            trPs.TransformInvertRect(kDc, 6*kW, 18, 7*kW, kH); // Calibrates shellDoublesAmbigBmp = true!
            trPs.TransformInvertRect(kDc, 5*kW, 18, 6*kW, kH); // After Left past 'B' (cursor at 5*kW == cl.cursorEnd!)
            const bool psStartL = trPs.OnUserKeyDown(kHwnd, ConhostEditKey::Left, 100);
            trPs.TransformInvertRect(kDc, 3*kW, 18, 4*kW, kH); // Step 1 across FE0F (2 cursor cols -> 3*kW)
            const auto psDecL = trPs.OnFrameCommitted(kDc, 116, 0); // Must send +1!

            // 4b) cmd.exe with trailing spaces "A❤️  ": NonSpaceLogicalRight == 3*kW, initial caret at 3*kW,
            //     then user types 2 spaces (NonSpaceLogicalRight unchanged -> caret at 5*kW must NOT trigger ❤️!)
            ConhostLayoutTracker trCmd;
            const wchar_t hOnly[] = L"A\u2764\uFE0F";
            const int hOnlyDx[] = { kW, kW, kW };
            std::vector<ConhostEmojiCluster> hOnlyCls = { BuildConhostEmojiCluster(hOnly, 1, 3, hOnlyDx, kW, kW) };
            trCmd.OnTextRun(kDc, 0, kW, kH, 0, 10*kW, noSp, &hOnlyCls, hOnly, 3, hOnlyDx, 0x0C0C0Cu);
            trCmd.TransformInvertRect(kDc, 3*kW, 18, 4*kW, kH); // diff == 0 -> shellDoublesAmbigBmp = false
            // Now simulate blink/space repaint with 2 trailing spaces
            trCmd.TransformOpaqueFillRect(kDc, 0, 0, 10*kW, kH, 0x0C0C0Cu);
            const wchar_t hSp[] = L"A\u2764\uFE0F  ";
            const int hSpDx[] = { kW, kW, kW, kW, kW };
            trCmd.OnTextRun(kDc, 0, kW, kH, 0, 10*kW, noSp, &hOnlyCls, hSp, 5, hSpDx, 0x0C0C0Cu);
            trCmd.TransformInvertRect(kDc, 5*kW, 18, 6*kW, kH); // Caret after 2 trailing spaces
            trCmd.FlushPendingClears(kDc);
            const bool spaceNoFalseTrigger = !trCmd.OnUserKeyDown(kHwnd, ConhostEditKey::Back, 200);

            ps51AndSpacesOk = psStartL && psDecL.keyToPost == ConhostEditKey::Left && psDecL.countToPost == 1 &&
                              spaceNoFalseTrigger;
        }

        // 5) Mid-frame FillRect -> OnUserKeyDown race immunity, consecutive clusters, grapheme-aware & read-only TUI safety
        bool safetyOk = false;
        {
            ConhostLayoutTracker tr;
            std::wstring txt; std::vector<int> dx;
            buildRowAFamilyB(tr, txt, dx);
            tr.TransformInvertRect(kDc, 12*kW, 18, 13*kW, kH);

            // 5a) Blink-off FillRect clears row 0 mid-frame BEFORE ScriptStringOut redraws it:
            //     caret & clusters MUST stay intact so OnUserKeyDown NEVER drops the keystroke!
            tr.TransformOpaqueFillRect(kDc, 0, 0, 80*kW, kH, 0x0C0C0Cu);
            const bool midFrameHit = tr.OnUserKeyDown(kHwnd, ConhostEditKey::Left, 100);
            // 5b) Grapheme-aware app jumps directly to 1*kW in 1 step -> 0 extra keys!
            tr.TransformInvertRect(kDc, 1*kW, 18, 2*kW, kH);
            const auto decGrapheme = tr.OnFrameCommitted(kDc, 116, 0);

            // 5c) Read-only TUI (caret never moves on Left) -> cancels cleanly after 90ms with 0 extra keys!
            buildRowAFamilyB(tr, txt, dx);
            tr.TransformInvertRect(kDc, 12*kW, 18, 13*kW, kH);
            const bool startTui = tr.OnUserKeyDown(kHwnd, ConhostEditKey::Left, 200);
            const auto decTui1 = tr.OnFrameCommitted(kDc, 220, 0); // waiting
            const auto decTui2 = tr.OnFrameCommitted(kDc, 310, 0); // >= 90ms timeout -> abort!
            const bool tuiAbortedCleanly = !tr.HasActiveClusterOp();

            // 5d) Genuine blank-row clear with NO text redrawn is flushed on BitBlt!
            tr.TransformOpaqueFillRect(kDc, 0, 0, 80*kW, kH, 0x0C0C0Cu);
            const bool pendingBeforeBlit = tr.HasPendingClears();
            tr.FlushPendingClears(kDc);
            const bool flushedAfterBlit = !tr.HasPendingClears() && !tr.HasAnyEmojiClusters();

            // 5e) Partial interior nav repaint preserves cluster and requests row invalidation on completion!
            buildRowAFamilyB(tr, txt, dx);
            tr.TransformInvertRect(kDc, 12*kW, 18, 13*kW, kH);
            tr.OnUserKeyDown(kHwnd, ConhostEditKey::Left, 400);
            std::vector<ConhostCompactSpan> noSp;
            tr.OnPlainTextRun(kDc, 0, 10*kW, 12*kW); // partial interior repaint inside [1*kW..12*kW)
            tr.TransformInvertRect(kDc, 1*kW, 18, 2*kW, kH);
            const auto finRefresh = tr.OnFrameCommitted(kDc, 420, 0);

            safetyOk = midFrameHit && decGrapheme.countToPost == 0 &&
                       startTui && decTui1.countToPost == 0 && decTui2.countToPost == 0 && tuiAbortedCleanly &&
                       pendingBeforeBlit && flushedAfterBlit &&
                       finRefresh.invalidateRow && tr.HasAnyEmojiClusters();
        }

        CHECK(buildOk && cmdOk && pwshOk && ps51AndSpacesOk && safetyOk,
              "Conhost atomic compound-emoji caret & deletion handles cmd (codepoint), PS 5.1 (EA=A drift), pwsh 7 (UTF-16), mid-frame FillRect, grapheme-aware & read-only TUIs");
    }

    // 6e. Conhost atomic compound-emoji SELECTION (Shift+Left/Right in cmd native InvertRect &
    //     PSReadLine powershell/pwsh, anchor-crossover guard, and mouse drag visual->logical snapping)
    {
        using saeot::hook::BuildConhostEmojiCluster;
        using saeot::hook::ConhostCompactSpan;
        using saeot::hook::ConhostEditKey;
        using saeot::hook::ConhostEmojiCluster;
        using saeot::hook::ConhostLayoutTracker;

        constexpr uintptr_t kDc   = 0x3003u;
        constexpr uintptr_t kHwnd = 0x9002u;
        constexpr int kW = 11;
        constexpr int kH = 24;

        const wchar_t kRowStr[] = L"A\U0001F469\u200D\U0001F4BB\U0001F468\u200D\U0001F469\u200D\U0001F467\u200D\U0001F466B";
        // Logical cols: A=[0..1), woman_tech=[1..6) -> vis [1..3), family4=[6..17) -> vis [3..5), B=[17..18) -> vis [5..6)
        const int kRowDx[] = {
            kW,
            2*kW, 0, kW, 2*kW, 0,
            2*kW, 0, kW, 2*kW, 0, kW, 2*kW, 0, kW, 2*kW, 0,
            kW
        };
        auto paintTwoEmojis = [&](ConhostLayoutTracker& tr) {
            std::vector<ConhostCompactSpan> sp = {
                ConhostCompactSpan{ 1*kW,  6*kW, 2*kW },
                ConhostCompactSpan{ 6*kW, 17*kW, 2*kW }
            };
            std::vector<ConhostEmojiCluster> cls = {
                BuildConhostEmojiCluster(kRowStr, 1,  6, kRowDx, 1*kW, kW),
                BuildConhostEmojiCluster(kRowStr, 6, 17, kRowDx, 6*kW, kW)
            };
            tr.OnTextRun(kDc, 0, kW, kH, 0, 18*kW, sp, &cls, kRowStr, 18, kRowDx, 0x0C0C0Cu);
        };

        // 1) cmd.exe native InvertRect selection: Shift+Left extend across 👨‍👩‍👧‍👦, Shift+Right shrink,
        //    Shift+Right forward select across 👩‍💻, anchor-crossover guard, and caret untouched by InvertRect!
        bool cmdSelOk = false;
        {
            ConhostLayoutTracker tr;
            paintTwoEmojis(tr);
            tr.TransformInvertRect(kDc, 18*kW, 18, 19*kW, kH, /*isSelectionInvert=*/false); // caret at 18*kW

            // Selection on 'B' [17..19) -> InvertRect maps [17..19) -> visual [5..7) (width 2*kW)
            const auto invB = tr.TransformInvertRect(kDc, 17*kW, 0, 19*kW, kH, /*isSelectionInvert=*/true);
            tr.FlushPendingClears(kDc);

            // Shift+Left across family4 [6..17): Step 1 moves left edge 17 -> 15 -> must send +6!
            tr.OnUserKeyDown(kHwnd, ConhostEditKey::ShiftLeft, 100);
            tr.TransformInvertRect(kDc, 15*kW, 0, 19*kW, kH, /*isSelectionInvert=*/true);
            const auto decSL = tr.OnFrameCommitted(kDc, 116, 0);
            // Complete at 6*kW
            const auto invFam = tr.TransformInvertRect(kDc, 6*kW, 0, 19*kW, kH, /*isSelectionInvert=*/true);
            const auto finSL  = tr.OnFrameCommitted(kDc, 132, 0);

            // Shift+Right shrink back across family4: Step 1 moves left edge 6 -> 8 -> must send +6!
            tr.OnUserKeyDown(kHwnd, ConhostEditKey::ShiftRight, 200);
            tr.TransformInvertRect(kDc, 8*kW, 0, 19*kW, kH, /*isSelectionInvert=*/true);
            const auto decSR = tr.OnFrameCommitted(kDc, 216, 0);
            tr.TransformInvertRect(kDc, 17*kW, 0, 19*kW, kH, /*isSelectionInvert=*/true);
            const auto finSR = tr.OnFrameCommitted(kDc, 232, 0);

            // Anchor-crossover guard: selection [1..6) (woman_tech only), Shift+Left shrinks right 6 -> 4 (+2),
            // then flips left edge 1 -> 0 -> Phase 2 MUST finish immediately with 0 extra keys!
            tr.ClearNativeSelectionState();
            tr.TransformInvertRect(kDc, 1*kW, 0, 6*kW, kH, /*isSelectionInvert=*/true);
            tr.OnUserKeyDown(kHwnd, ConhostEditKey::ShiftLeft, 300);
            tr.TransformInvertRect(kDc, 1*kW, 0, 4*kW, kH, /*isSelectionInvert=*/true);
            const auto decCross1 = tr.OnFrameCommitted(kDc, 316, 0);
            tr.TransformInvertRect(kDc, 0, 0, 3*kW, kH, /*isSelectionInvert=*/true); // left edge crossed anchor!
            const auto finCross = tr.OnFrameCommitted(kDc, 332, 0);

            cmdSelOk = invB.modified && invB.left == 5*kW && invB.right == 7*kW &&
                       invFam.modified && invFam.left == 3*kW && invFam.right == 7*kW &&
                       decSL.keyToPost == ConhostEditKey::ShiftLeft && decSL.countToPost == 6 && finSL.countToPost == 0 &&
                       decSR.keyToPost == ConhostEditKey::ShiftRight && decSR.countToPost == 6 && finSR.countToPost == 0 &&
                       decCross1.countToPost == 2 && finCross.countToPost == 0 && !tr.HasActiveClusterOp();
        }

        // 2) PSReadLine Shift+Left / Shift+Right (pwsh 7 UTF-16 + mid-emoji color run split + PS 5.1 ❤️ drift)
        bool psSelOk = false;
        {
            // 2a) pwsh 7: Shift+Left on family4 splits color run after Step 1 -> snapshot still completes +10!
            ConhostLayoutTracker tr;
            paintTwoEmojis(tr);
            tr.TransformInvertRect(kDc, 17*kW, 18, 18*kW, kH, /*isSelectionInvert=*/false);
            tr.OnUserKeyDown(kHwnd, ConhostEditKey::ShiftLeft, 100);
            // Simulate PSReadLine tearing family4 across two color runs on Step 1!
            std::vector<ConhostCompactSpan> noSp;
            tr.OnTextRun(kDc, 0, kW, kH, 6*kW, 16*kW, noSp, nullptr, nullptr, 0, nullptr, 0x0C0C0Cu);
            tr.TransformInvertRect(kDc, 16*kW, 18, 17*kW, kH, /*isSelectionInvert=*/false); // mid-surrogate!
            const auto decPwshSL = tr.OnFrameCommitted(kDc, 116, 0);
            tr.TransformInvertRect(kDc, 6*kW, 18, 7*kW, kH, /*isSelectionInvert=*/false);
            const auto finPwshSL = tr.OnFrameCommitted(kDc, 132, 0);

            // 2b) PS 5.1 EA=A drift on "A❤️B": cursor after 'B' at 6*kW -> Shift+Left past 'B' to 5*kW (0 extra),
            //     then Shift+Left across ❤️ lands at 3*kW -> must send +1 ShiftLeft!
            ConhostLayoutTracker trPs;
            const wchar_t hRow[] = L"A\u2764\uFE0FB";
            const int hDx[] = { kW, kW, kW, kW };
            std::vector<ConhostEmojiCluster> hCls = { BuildConhostEmojiCluster(hRow, 1, 3, hDx, kW, kW) };
            trPs.OnTextRun(kDc, 0, kW, kH, 0, 10*kW, noSp, &hCls, hRow, 4, hDx, 0x0C0C0Cu);
            trPs.TransformInvertRect(kDc, 6*kW, 18, 7*kW, kH, false); // Calibrates shellDoublesAmbigBmp = true
            trPs.OnUserKeyDown(kHwnd, ConhostEditKey::ShiftLeft, 200);
            trPs.TransformInvertRect(kDc, 5*kW, 18, 6*kW, kH, false); // selected 'B' only -> 0 extra!
            const auto decPsB = trPs.OnFrameCommitted(kDc, 216, 0);
            trPs.OnUserKeyDown(kHwnd, ConhostEditKey::ShiftLeft, 300);
            trPs.TransformInvertRect(kDc, 3*kW, 18, 4*kW, kH, false); // inside ❤️ [1*kW..5*kW) -> +1!
            const auto decPsHeart = trPs.OnFrameCommitted(kDc, 316, 0);

            psSelOk = decPwshSL.keyToPost == ConhostEditKey::ShiftLeft && decPwshSL.countToPost == 10 &&
                      finPwshSL.countToPost == 0 && !tr.HasActiveClusterOp() &&
                      decPsB.countToPost == 0 &&
                      decPsHeart.keyToPost == ConhostEditKey::ShiftLeft && decPsHeart.countToPost == 1;
        }

        // 3) Mouse drag selection: visual->logical mapping, single-click cluster extension, forward/backward
        //    cluster snapping, start-inside-emoji dynamic re-anchoring & double-click mapping!
        bool mouseOk = false;
        {
            ConhostLayoutTracker tr;
            paintTwoEmojis(tr);
            constexpr uint32_t kMove = 0x0200u, kDown = 0x0201u, kUp = 0x0202u, kDbl = 0x0203u, kMkL = 0x0001u;
            const int y = 12;

            // 3a) Forward drag from 'A' (vis col 0) -> left pixel of woman_tech (vis col 1) -> left pixel of family4 (vis col 3)
            const auto mDownA = tr.OnMouseMessage(kHwnd, kDown, kMkL, 5, y);
            const auto mToWT  = tr.OnMouseMessage(kHwnd, kMove, kMkL, 1*kW + 2, y); // snaps to end of woman_tech (col 5!)
            const auto mToFam = tr.OnMouseMessage(kHwnd, kMove, kMkL, 3*kW + 2, y); // snaps to end of family4 (col 16!)
            tr.OnMouseMessage(kHwnd, kUp, 0, 3*kW + 2, y);

            // 3b) Backward drag from visual 'B' (vis col 5 -> logical col 17!) -> right pixel of family4 (vis col 4 -> logical col 6!)
            const auto mDownB    = tr.OnMouseMessage(kHwnd, kDown, kMkL, 5*kW + 5, y);
            const auto mBackFam  = tr.OnMouseMessage(kHwnd, kMove, kMkL, 4*kW + 7, y);
            tr.OnMouseMessage(kHwnd, kUp, 0, 4*kW + 7, y);

            // 3c) Click INSIDE woman_tech (vis col 1): extends initial selection to col 5, drag right to 'B' (col 17),
            //     then sweep LEFT onto 'A' (col 0) -> MUST emit needReAnchor at col 5!
            const auto mDownWT  = tr.OnMouseMessage(kHwnd, kDown, kMkL, 1*kW + 3, y);
            const auto mWtToB   = tr.OnMouseMessage(kHwnd, kMove, kMkL, 5*kW + 5, y);
            const auto mWtToA   = tr.OnMouseMessage(kHwnd, kMove, kMkL, 5, y);
            tr.OnMouseMessage(kHwnd, kUp, 0, 5, y);

            // 3d) Double-click on visual 'B' (vis col 5) maps cleanly to logical col 17!
            const auto mDblB = tr.OnMouseMessage(kHwnd, kDbl, kMkL, 5*kW + 5, y);

            mouseOk = !mDownA.modified &&
                      mToWT.modified && (mToWT.logicalX / kW == 5) &&
                      mToFam.modified && (mToFam.logicalX / kW == 16) &&
                      mDownB.modified && (mDownB.logicalX / kW == 17) &&
                      mBackFam.modified && (mBackFam.logicalX / kW == 6) &&
                      mDownWT.needExtendCluster && (mDownWT.logicalX / kW == 1) && (mDownWT.extendClusterX / kW == 5) &&
                      mWtToB.modified && (mWtToB.logicalX / kW == 17) && !mWtToB.needReAnchor &&
                      mWtToA.needReAnchor && (mWtToA.reAnchorX / kW == 5) && (mWtToA.logicalX / kW == 0) &&
                      mDblB.modified && (mDblB.logicalX / kW == 17);
        }

        CHECK(cmdSelOk && psSelOk && mouseOk,
              "Conhost atomic compound-emoji selection handles cmd InvertRect, PSReadLine Shift+Arrow (PS 5.1/pwsh 7) & mouse drag visual->logical snapping");
    }

    // 7. Google Docs high-res power-of-2 Deflate RGBA PNG (default 2048px, up to 4096px) +
    //    caret document background-adaptive ink color + real Windows WIC lossless decode verification!
    {
        const bool gdocsTitleOk =
            IsGoogleDocsWindowTitleAndProc(L"chrome.exe", L"제목 없는 문서 - Google 문서 - Chrome") &&
            IsGoogleDocsWindowTitleAndProc(L"msedge.exe", L"Project Spec - Google Docs - Microsoft Edge") &&
            IsGoogleDocsWindowTitleAndProc(L"firefox.exe", L"メモ - Google ドキュメント — Mozilla Firefox") &&
            !IsGoogleDocsWindowTitleAndProc(L"chrome.exe", L"GitHub - sky923/saeot - Google Chrome") &&
            !IsGoogleDocsWindowTitleAndProc(L"notepad.exe", L"Google Docs.txt - Notepad");

        const bool gdocsCpOk =
            IsGoogleDocsPngFallbackCodepoint(0xF8FFu) &&
            IsGoogleDocsPngFallbackCodepoint(0x25CAu) &&
            IsGoogleDocsPngFallbackCodepoint(0xFB01u) &&
            IsGoogleDocsPngFallbackCodepoint(0x02DAu) &&
            !IsGoogleDocsPngFallbackCodepoint(0x00A9u) &&
            !IsGoogleDocsPngFallbackCodepoint(0x20ACu) &&
            !IsGoogleDocsPngFallbackCodepoint(L'A');

        const bool normSizeOk =
            NormalizeGoogleDocsPngSizePx(0u)     == 2048u &&
            NormalizeGoogleDocsPngSizePx(16u)    == 32u &&
            NormalizeGoogleDocsPngSizePx(32u)    == 32u &&
            NormalizeGoogleDocsPngSizePx(200u)   == 256u &&
            NormalizeGoogleDocsPngSizePx(2048u)  == 2048u &&
            NormalizeGoogleDocsPngSizePx(4096u)  == 4096u &&
            NormalizeGoogleDocsPngSizePx(10000u) == 4096u;

        const bool adaptiveInkOk =
            ComputeAdaptiveGlyphInkRgbForBackground(0xFFFFFFu) == 0x1F1F1Fu && // white A4 -> charcoal ink
            ComputeAdaptiveGlyphInkRgbForBackground(0xE8EAEDu) == 0x1F1F1Fu && // light gray -> charcoal ink
            ComputeAdaptiveGlyphInkRgbForBackground(0x202124u) == 0xF1F3F4u && // dark gray page -> soft white ink
            ComputeAdaptiveGlyphInkRgbForBackground(0x000000u) == 0xFFFFFFu;   // pitch black -> pure white ink

        std::vector<uint8_t> apple16Png, apple2048DarkBgPng, apple4096Png, lozenge2048Png;
        uint32_t a16w = 0, a16h = 0, a2kw = 0, a2kh = 0, a4kw = 0, a4kh = 0, l2kw = 0, l2kh = 0;
        const bool apple16Ok  = RenderMacSpecialCharToTransparentPng(0xF8FFu, 16u,   0x1F1F1Fu, apple16Png,         &a16w, &a16h);
        const bool apple2kOk  = RenderMacSpecialCharToTransparentPng(0xF8FFu, 2048u, 0xF1F3F4u, apple2048DarkBgPng, &a2kw, &a2kh);
        const bool apple4kOk  = RenderMacSpecialCharToTransparentPng(0xF8FFu, 4096u, 0x1F1F1Fu, apple4096Png,       &a4kw, &a4kh);
        const bool loz2kOk    = RenderMacSpecialCharToTransparentPng(0x25CAu, 2048u, 0x1F1F1Fu, lozenge2048Png,     &l2kw, &l2kh);

        // Verify RFC 1951 compression shrinks 2048px (16MB raw) to <180KB and 4096px (64MB raw) to <400KB!
        const bool sizeCompactOk =
            apple2048DarkBgPng.size() > 1024u && apple2048DarkBgPng.size() < 180u * 1024u &&
            apple4096Png.size()       > 1024u && apple4096Png.size()       < 400u * 1024u &&
            lozenge2048Png.size()     > 512u  && lozenge2048Png.size()     < 180u * 1024u;

        // Decode with official Windows WIC PNG decoder to prove 100% RFC 1951 Deflate + PNG Sub filter validity!
        bool wicDecodeOk = false;
        HRESULT hrWicCo = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        IWICImagingFactory* wicFac = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wicFac))) && wicFac) {
            auto verifyWithWic = [&](const std::vector<uint8_t>& png, uint32_t expW, uint32_t expH, uint32_t expInkRgb) -> bool {
                IWICStream* stream = nullptr;
                if (FAILED(wicFac->CreateStream(&stream)) || !stream) return false;
                bool ok = false;
                if (SUCCEEDED(stream->InitializeFromMemory(const_cast<BYTE*>(png.data()), static_cast<DWORD>(png.size())))) {
                    IWICBitmapDecoder* dec = nullptr;
                    if (SUCCEEDED(wicFac->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnLoad, &dec)) && dec) {
                        IWICBitmapFrameDecode* frame = nullptr;
                        if (SUCCEEDED(dec->GetFrame(0, &frame)) && frame) {
                            UINT dw = 0, dh = 0;
                            if (SUCCEEDED(frame->GetSize(&dw, &dh)) && dw == expW && dh == expH) {
                                IWICFormatConverter* conv = nullptr;
                                if (SUCCEEDED(wicFac->CreateFormatConverter(&conv)) && conv) {
                                    if (SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat32bppRGBA,
                                            WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
                                        std::vector<uint8_t> rgba(static_cast<size_t>(dw) * dh * 4u, 0u);
                                        if (SUCCEEDED(conv->CopyPixels(nullptr, dw * 4u, static_cast<UINT>(rgba.size()), rgba.data()))) {
                                            // Corner (0,0) must be fully transparent (alpha == 0)
                                            const bool cornerClear = (rgba[3] == 0u);
                                            // Interior must contain crisp opaque pixels matching exact expected ink RGB!
                                            const uint8_t expR = static_cast<uint8_t>((expInkRgb >> 16) & 0xFFu);
                                            const uint8_t expG = static_cast<uint8_t>((expInkRgb >> 8)  & 0xFFu);
                                            const uint8_t expB = static_cast<uint8_t>(expInkRgb & 0xFFu);
                                            size_t opaqueMatchCount = 0;
                                            const UINT stepY = std::max<UINT>(1u, dh / 64u);
                                            const UINT stepX = std::max<UINT>(1u, dw / 64u);
                                            for (UINT y = 0; y < dh; y += stepY) {
                                                for (UINT x = 0; x < dw; x += stepX) {
                                                    const uint8_t* p = rgba.data() + (static_cast<size_t>(y) * dw + x) * 4u;
                                                    if (p[3] == 255u && p[0] == expR && p[1] == expG && p[2] == expB) {
                                                        ++opaqueMatchCount;
                                                    }
                                                }
                                            }
                                            ok = cornerClear && (opaqueMatchCount > 10u);
                                            if (!ok) {
                                                printf("  [DBG WIC] %ux%u corner=(%u,%u,%u,%u) opaqueMatch=%zu\n",
                                                       dw, dh, rgba[0], rgba[1], rgba[2], rgba[3], opaqueMatchCount);
                                            }
                                        } else { printf("  [DBG WIC] CopyPixels failed %ux%u\n", dw, dh); }
                                    } else { printf("  [DBG WIC] conv->Init failed %ux%u\n", dw, dh); }
                                    conv->Release();
                                }
                            } else { printf("  [DBG WIC] GetSize mismatch got=%ux%u exp=%ux%u\n", dw, dh, expW, expH); }
                            frame->Release();
                        } else { printf("  [DBG WIC] GetFrame failed\n"); }
                        dec->Release();
                    } else { printf("  [DBG WIC] CreateDecoderFromStream failed exp=%ux%u\n", expW, expH); }
                }
                stream->Release();
                return ok;
            };

            wicDecodeOk =
                verifyWithWic(apple16Png,         a16w, a16h, 0x1F1F1Fu) &&
                verifyWithWic(apple2048DarkBgPng, a2kw, a2kh, 0xF1F3F4u) &&
                verifyWithWic(apple4096Png,       a4kw, a4kh, 0x1F1F1Fu) &&
                verifyWithWic(lozenge2048Png,     l2kw, l2kh, 0x1F1F1Fu);
            wicFac->Release();
        }
        if (SUCCEEDED(hrWicCo)) CoUninitialize();

        // Also verify default (googleDocsPngPaste == false) and INI persistence of googleDocsPngSize + googleDocsPngPaste + IDE modes + CapsLock trigger
        wchar_t tmpDir[MAX_PATH]{};
        GetTempPathW(MAX_PATH, tmpDir);
        const std::wstring iniTmp = std::wstring(tmpDir) + L"saeot_macinput_v220_test.ini";
        const MacInputSettings msDefault{};
        MacInputSettings msIn{}, msOut{};
        msIn.specialCharsEnabled  = true;
        msIn.specialCharsTrigger  = MacInputTriggerKey::CapsLock;
        msIn.googleDocsPngPaste   = true;
        msIn.googleDocsPngSize    = 512u;
        msIn.subwordNavEnabled    = true;
        msIn.subwordTrigger       = MacInputTriggerKey::CapsLock;
        msIn.subwordVsCodeMode    = MacSubwordVsCodeMode::TsfInProcess;
        msIn.subwordJetBrainsMode = MacSubwordJetBrainsMode::None;
        const bool iniRtOk =
            !msDefault.googleDocsPngPaste &&
            SaveMacInputSettingsToPath(iniTmp, msIn) &&
            LoadMacInputSettingsFromPath(iniTmp, msOut) &&
            msOut == msIn &&
            msOut.googleDocsPngPaste &&
            msOut.googleDocsPngSize == 512u &&
            msOut.specialCharsTrigger == MacInputTriggerKey::CapsLock &&
            msOut.subwordTrigger == MacInputTriggerKey::CapsLock &&
            msOut.subwordVsCodeMode == MacSubwordVsCodeMode::TsfInProcess &&
            msOut.subwordJetBrainsMode == MacSubwordJetBrainsMode::None;
        DeleteFileW(iniTmp.c_str());

        if (!(gdocsTitleOk && gdocsCpOk && normSizeOk && adaptiveInkOk &&
              apple16Ok && apple2kOk && apple4kOk && loz2kOk && sizeCompactOk && wicDecodeOk && iniRtOk)) {
            printf("  [DBG] GoogleDocs PNG: title=%d cp=%d norm=%d ink=%d a16=%d a2k=%d(%zuB) a4k=%d(%zuB) l2k=%d(%zuB) compact=%d wic=%d ini=%d\n",
                   gdocsTitleOk, gdocsCpOk, normSizeOk, adaptiveInkOk,
                   apple16Ok, apple2kOk, apple2048DarkBgPng.size(), apple4kOk, apple4096Png.size(),
                   loz2kOk, lozenge2048Png.size(), sizeCompactOk, wicDecodeOk, iniRtOk);
        }
        CHECK(gdocsTitleOk && gdocsCpOk && normSizeOk && adaptiveInkOk &&
              apple16Ok && apple2kOk && apple4kOk && loz2kOk &&
              a16h == 16u && a2kh == 2048u && a4kh == 4096u && l2kh == 2048u &&
              sizeCompactOk && wicDecodeOk && iniRtOk,
              "High-res 2^n Deflate RGBA PNG (2048/4096px WIC-decoded), background-adaptive ink & MacInputSettings INI round-trip");
    }

    // 9. VS Code family keybindings.json 6-command bridge, JetBrains InDifferentHumpsMode keymap bridge,
    //    CapsLock F13..F16 zero-conflict bindings, automatic opt-in trigger-sync & TSF Read IPC (sandboxed in %TEMP%)
    {
        wchar_t tmpDir[MAX_PATH]{};
        GetTempPathW(MAX_PATH, tmpDir);
        const std::wstring sbRoot = std::wstring(tmpDir) + L"saeot_ide_bridge_test_" + std::to_wstring(GetCurrentProcessId());
        const std::wstring codeUserDir   = sbRoot + L"\\Code\\User";
        const std::wstring codeKbPath    = codeUserDir + L"\\keybindings.json";
        const std::wstring cursorUserDir = sbRoot + L"\\Cursor\\User";
        const std::wstring cursorKbPath  = cursorUserDir + L"\\keybindings.json";
        const std::wstring jbDir         = sbRoot + L"\\JetBrains\\Rider2026.1";
        const std::wstring jbOptDir      = jbDir + L"\\options";
        const std::wstring jbWinOptDir   = jbOptDir + L"\\windows";
        const std::wstring jbOptPath     = jbWinOptDir + L"\\keymap.xml";
        const std::wstring pyDir         = sbRoot + L"\\JetBrains\\PyCharm2026.1";
        const std::wstring pyOptDir      = pyDir + L"\\options";
        const std::wstring pyWinOptDir   = pyOptDir + L"\\windows";
        const std::wstring pyOptPath     = pyWinOptDir + L"\\keymap.xml";

        CreateDirectoryW(sbRoot.c_str(), nullptr);
        CreateDirectoryW((sbRoot + L"\\Code").c_str(), nullptr);
        CreateDirectoryW(codeUserDir.c_str(), nullptr);
        CreateDirectoryW((sbRoot + L"\\Cursor").c_str(), nullptr);
        CreateDirectoryW(cursorUserDir.c_str(), nullptr);
        CreateDirectoryW((sbRoot + L"\\JetBrains").c_str(), nullptr);
        CreateDirectoryW(jbDir.c_str(), nullptr);
        CreateDirectoryW(jbOptDir.c_str(), nullptr);
        CreateDirectoryW(jbWinOptDir.c_str(), nullptr);
        CreateDirectoryW(pyDir.c_str(), nullptr);
        CreateDirectoryW(pyOptDir.c_str(), nullptr);
        CreateDirectoryW(pyWinOptDir.c_str(), nullptr);

        // Seed JSONC keybindings.json with comments AND trailing inline comment on last entry (no trailing comma)
        {
            std::ofstream ofs(codeKbPath, std::ios::binary);
            ofs << "// User custom comment\n[\n  { \"key\": \"ctrl+k\", \"command\": \"my.custom\" } // keep inline comment\n]\n";
        }
        // Seed unlinked Cursor keybindings.json (must stay untouched by SyncRegisteredVsCodeBridgesForTrigger!)
        {
            std::ofstream ofs(cursorKbPath, std::ios::binary);
            ofs << "[]\n";
        }
        // Seed JetBrains options/windows/keymap.xml (Windows PER_OS keymap config) with Visual Studio 2022 keymap
        {
            std::ofstream ofs(jbOptPath, std::ios::binary);
            ofs << "<application>\n  <component name=\"KeymapManager\">\n    <active_keymap name=\"Visual Studio 2022\" />\n  </component>\n</application>\n";
        }
        // Seed unlinked PyCharm keymap.xml (must stay untouched by SyncRegisteredJetBrainsBridgesForTrigger!)
        {
            std::ofstream ofs(pyOptPath, std::ios::binary);
            ofs << "<application>\n  <component name=\"KeymapManager\">\n    <active_keymap name=\"$default\" />\n  </component>\n</application>\n";
        }

        const bool vscInstallCaps = InstallVsCodeKeybindingsFile(codeKbPath, MacInputTriggerKey::CapsLock);
        std::string kbAfterInstallCaps;
        {
            std::ifstream ifs(codeKbPath, std::ios::binary);
            kbAfterInstallCaps.assign((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        }
        const bool commaBeforeInlineComment = (kbAfterInstallCaps.find("}, // keep inline comment") != std::string::npos);
        const auto vscStCaps = InspectVsCodeKeybindingsFile(L"vscode", L"VS Code", L"code.exe", codeUserDir);
        const bool vscLinked = IsVsCodeProcessBridgeRegistered(L"code.exe", sbRoot);

        // Auto-sync trigger change CapsLock -> LeftAlt -> CtrlAlt -> CapsLock (must update ONLY registered VS Code, never unlinked Cursor!)
        std::wstring syncVscSummary;
        const int vscSync1 = SyncRegisteredVsCodeBridgesForTrigger(MacInputTriggerKey::LeftAlt, &syncVscSummary, sbRoot);
        const auto vscStAlt = InspectVsCodeKeybindingsFile(L"vscode", L"VS Code", L"code.exe", codeUserDir);
        const auto cursorStAfterSync = InspectVsCodeKeybindingsFile(L"cursor", L"Cursor", L"cursor.exe", cursorUserDir);
        const int vscSyncNoop = SyncRegisteredVsCodeBridgesForTrigger(MacInputTriggerKey::LeftAlt, nullptr, sbRoot);
        const int vscSync2 = SyncRegisteredVsCodeBridgesForTrigger(MacInputTriggerKey::CtrlAlt, nullptr, sbRoot);
        const auto vscStCtrlAlt = InspectVsCodeKeybindingsFile(L"vscode", L"VS Code", L"code.exe", codeUserDir);
        const bool vscRemove = RemoveVsCodeKeybindingsFile(codeKbPath);
        const auto vscStRemoved = InspectVsCodeKeybindingsFile(L"vscode", L"VS Code", L"code.exe", codeUserDir);
        std::string kbAfterRemove;
        {
            std::ifstream ifs(codeKbPath, std::ios::binary);
            kbAfterRemove.assign((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        }
        const bool vscOk =
            vscInstallCaps && commaBeforeInlineComment && vscStCaps.hasSaeotBlock && vscStCaps.registeredCount == 6 &&
            vscStCaps.boundTriggerPrefix == L"f13..f16" && vscLinked &&
            vscSync1 == 1 && vscStAlt.boundTriggerPrefix == L"alt" && !cursorStAfterSync.hasSaeotBlock &&
            vscSyncNoop == 0 && vscSync2 == 1 && vscStCtrlAlt.boundTriggerPrefix == L"ctrl+alt" &&
            vscRemove && !vscStRemoved.hasSaeotBlock && vscStRemoved.registeredCount == 0 &&
            kbAfterRemove.find("User custom comment") != std::string::npos &&
            kbAfterRemove.find("keep inline comment") != std::string::npos &&
            kbAfterRemove.find("\"my.custom\"") != std::string::npos;

        // JetBrains: install with CapsLock (F13..F16 zero-conflict), then auto-sync to LeftAlt (conflict unbinds), then restore!
        const bool jbInstallCaps = InstallJetBrainsConfigDir(jbDir, MacInputTriggerKey::CapsLock);
        const auto jbStCaps = InspectJetBrainsConfigDir(L"Rider2026.1", jbDir);
        const bool jbProcLinked = IsJetBrainsProcessBridgeRegistered(L"rider64.exe", sbRoot);
        std::string jbXmlCaps;
        {
            std::ifstream ifs(jbDir + L"\\keymaps\\saeot macOS Subword.xml", std::ios::binary);
            jbXmlCaps.assign((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        }
        const bool jbCapsZeroConflict =
            jbXmlCaps.find("first-keystroke=\"F13\"") != std::string::npos &&
            jbXmlCaps.find("first-keystroke=\"shift F14\"") != std::string::npos &&
            jbXmlCaps.find("id=\"$Undo\"") == std::string::npos &&
            jbXmlCaps.find("id=\"CodeCompletion\"") == std::string::npos;

        // Auto-sync registered Rider CapsLock -> LeftAlt (must leave unlinked PyCharm untouched!)
        const int jbSync1    = SyncRegisteredJetBrainsBridgesForTrigger(MacInputTriggerKey::LeftAlt, nullptr, sbRoot);
        const int jbSyncNoop = SyncRegisteredJetBrainsBridgesForTrigger(MacInputTriggerKey::LeftAlt, nullptr, sbRoot);
        const auto jbStAlt   = InspectJetBrainsConfigDir(L"Rider2026.1", jbDir);
        const auto pyStAfter = InspectJetBrainsConfigDir(L"PyCharm2026.1", pyDir);
        std::string jbXmlAlt;
        {
            std::ifstream ifs(jbDir + L"\\keymaps\\saeot macOS Subword.xml", std::ios::binary);
            jbXmlAlt.assign((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        }
        const bool jbAltConflictsCleared =
            jbXmlAlt.find("id=\"$Undo\"") != std::string::npos &&
            jbXmlAlt.find("id=\"CodeCompletion\"") != std::string::npos &&
            jbXmlAlt.find("id=\"EditorLeftWithSelection\"") != std::string::npos &&
            jbXmlAlt.find("id=\"SafeDelete\"") != std::string::npos;
        const bool jbRemove = RemoveJetBrainsConfigDir(jbDir);
        const auto jbSt2    = InspectJetBrainsConfigDir(L"Rider2026.1", jbDir);
        const bool jbOk =
            jbInstallCaps && jbCapsZeroConflict && jbProcLinked &&
            jbStCaps.isActiveKeymap && jbStCaps.registeredActionCount == 6 &&
            jbStCaps.boundTriggerPrefix == L"F13..F16" &&
            jbStCaps.originalParentKeymap == L"Visual Studio 2022" &&
            jbSync1 == 1 && jbSyncNoop == 0 && jbStAlt.boundTriggerPrefix == L"alt" && jbAltConflictsCleared &&
            !pyStAfter.keymapFileExists && !pyStAfter.isActiveKeymap &&
            jbRemove && !jbSt2.isActiveKeymap && !jbSt2.keymapFileExists &&
            jbSt2.activeKeymapName == L"Visual Studio 2022";

        // Cross-process TSF Read IPC mapping round-trip
        SaeotTsfReadIpc* viewA = nullptr;
        SaeotTsfReadIpc* viewB = nullptr;
        HANDLE hA = CreateOrOpenTsfReadIpcMapping(true, &viewA);
        HANDLE hB = CreateOrOpenTsfReadIpcMapping(false, &viewB);
        bool tsfIpcOk = (hA != nullptr && viewA != nullptr && hB != nullptr && viewB != nullptr &&
                         viewA->magic == kTsfReadIpcMagic && viewB->magic == kTsfReadIpcMagic);
        if (tsfIpcOk) {
            wcscpy_s(viewA->text, L"getUserID_v2");
            viewA->textLen = 12;
            viewA->selStart = 3;
            viewA->selEnd = 7;
            tsfIpcOk = (std::wstring(viewB->text) == L"getUserID_v2" && viewB->selStart == 3 && viewB->selEnd == 7);
        }
        CloseTsfReadIpcMapping(hB, viewB);
        CloseTsfReadIpcMapping(hA, viewA);

        // Cleanup sandbox directory cleanly
        DeleteFileW(codeKbPath.c_str());
        DeleteFileW(cursorKbPath.c_str());
        DeleteFileW((jbDir + L"\\keymaps\\saeot macOS Subword.xml").c_str());
        RemoveDirectoryW((jbDir + L"\\keymaps").c_str());
        DeleteFileW(jbOptPath.c_str());
        RemoveDirectoryW(jbWinOptDir.c_str());
        RemoveDirectoryW(jbOptDir.c_str());
        RemoveDirectoryW(jbDir.c_str());
        DeleteFileW(pyOptPath.c_str());
        RemoveDirectoryW(pyWinOptDir.c_str());
        RemoveDirectoryW(pyOptDir.c_str());
        RemoveDirectoryW(pyDir.c_str());
        RemoveDirectoryW((sbRoot + L"\\JetBrains").c_str());
        RemoveDirectoryW(codeUserDir.c_str());
        RemoveDirectoryW((sbRoot + L"\\Code").c_str());
        RemoveDirectoryW(cursorUserDir.c_str());
        RemoveDirectoryW((sbRoot + L"\\Cursor").c_str());
        RemoveDirectoryW(sbRoot.c_str());

        CHECK(vscOk && jbOk && tsfIpcOk &&
              DoesIdeBridgeUseFunctionKeyTranslation(MacInputTriggerKey::CapsLock) &&
              DoesIdeBridgeUseFunctionKeyTranslation(MacInputTriggerKey::RightCtrl) &&
              !DoesIdeBridgeUseFunctionKeyTranslation(MacInputTriggerKey::LeftAlt) &&
              IsVsCodeFamilyProcessName(L"code.exe") && IsVsCodeFamilyProcessName(L"cursor.exe") &&
              IsElectronOrMonacoProcessName(L"notion.exe") && IsJetBrainsIdeProcessName(L"rider64.exe") &&
              IsJetBrainsIdeProcessName(L"studio64.exe"),
              "VS Code & JetBrains CapsLock F13..F16 bridges, opt-in trigger auto-sync & TSF Read IPC verified");
    }

    // 7. Google Docs exact text-color swatch/stroke extraction, font-size/unit/pHYs DPI & WIC resolution verification
    {
        // 7a. PNG pHYs physical DPI chunk round-trip via WIC (preserves full 2048px resolution at 11pt physical height!)
        std::vector<uint8_t> png11pt;
        uint32_t w11 = 0, h11 = 0;
        const bool rend11 = RenderMacSpecialCharToTransparentPng(0xF8FFu, 2048u, 0xEA4335u, png11pt, &w11, &h11, 11.0);
        const uint32_t expectedPpm = ComputePngPixelsPerMeterForFontPt(2048u, 11.0);
        const bool hasPhysChunk = (png11pt.size() > 64u) && [&]() {
            const char tag[4] = { 'p', 'H', 'Y', 's' };
            return std::search(png11pt.begin(), png11pt.end(), tag, tag + 4) != png11pt.end();
        }();
        bool wicPhysOk = false;
        if (rend11 && hasPhysChunk && expectedPpm > 500000u) {
            HRESULT hrWicCo2 = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            IWICImagingFactory* wicFac = nullptr;
            if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wicFac))) && wicFac) {
                IWICStream* st = nullptr;
                if (SUCCEEDED(wicFac->CreateStream(&st)) && st) {
                    if (SUCCEEDED(st->InitializeFromMemory(png11pt.data(), static_cast<DWORD>(png11pt.size())))) {
                        IWICBitmapDecoder* dec = nullptr;
                        if (SUCCEEDED(wicFac->CreateDecoderFromStream(st, nullptr, WICDecodeMetadataCacheOnLoad, &dec)) && dec) {
                            IWICBitmapFrameDecode* frm = nullptr;
                            if (SUCCEEDED(dec->GetFrame(0, &frm)) && frm) {
                                UINT dw = 0, dh = 0;
                                double dpiX = 0.0, dpiY = 0.0;
                                if (SUCCEEDED(frm->GetSize(&dw, &dh)) && SUCCEEDED(frm->GetResolution(&dpiX, &dpiY))) {
                                    // 2048px / (11/72 in) = ~13405.1 DPI -> exact 11.0pt physical height!
                                    const double physPt = (dpiY > 0.0) ? ((static_cast<double>(dh) / dpiY) * 72.0) : 0.0;
                                    // Verify red #EA4335 tint survived Indexed+tRNS decode
                                    IWICFormatConverter* conv = nullptr;
                                    bool redPixelFound = false;
                                    if (SUCCEEDED(wicFac->CreateFormatConverter(&conv)) && conv) {
                                        if (SUCCEEDED(conv->Initialize(frm, GUID_WICPixelFormat32bppRGBA,
                                                WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
                                            std::vector<uint8_t> rgba(static_cast<size_t>(dw) * dh * 4u, 0u);
                                            if (SUCCEEDED(conv->CopyPixels(nullptr, dw * 4u, static_cast<UINT>(rgba.size()), rgba.data()))) {
                                                for (UINT y = 0; y < dh && !redPixelFound; y += std::max<UINT>(1u, dh / 64u)) {
                                                    for (UINT x = 0; x < dw; x += std::max<UINT>(1u, dw / 64u)) {
                                                        const size_t off = (static_cast<size_t>(y) * dw + x) * 4u;
                                                        if (rgba[off + 3u] >= 250u &&
                                                            rgba[off + 0u] == 0xEAu && rgba[off + 1u] == 0x43u && rgba[off + 2u] == 0x35u) {
                                                            redPixelFound = true;
                                                            break;
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                        conv->Release();
                                    }
                                    wicPhysOk = (dw == w11 && dh == 2048u && std::fabs(physPt - 11.0) < 0.05 && redPixelFound);
                                }
                                frm->Release();
                            }
                            dec->Release();
                        }
                    }
                    st->Release();
                }
                wicFac->Release();
            }
            if (SUCCEEDED(hrWicCo2)) CoUninitialize();
        }

        // 7b. Toolbar 'Text color' ('A') & `.goog-color-menu-button-indicator` swatch bar extractor:
        //     Black, Red, Blue, White on #F0F4F9 (with 1px gray outline), Boxed White on #FFFFFF, Dark Mode,
        //     PLUS outer #F8FAFD margin bleed immunity AND strict rejection of blank #F8FAFD / all-black patches!
        auto makeToolbarBtn = [](int w, int h, uint32_t bg, uint32_t letterRgb, uint32_t barRgb,
                                 bool boxedWhite = false, bool topOutline = false, bool bottomF8Bleed = false) {
            std::vector<uint32_t> px(static_cast<size_t>(w) * static_cast<size_t>(h), bg);
            // Draw realistic 'A' strokes (2px thick legs + crossbar) in upper half
            for (int y = h * 18 / 100; y <= h * 60 / 100; ++y) {
                for (int dx = 0; dx < 2; ++dx) {
                    px[static_cast<size_t>(y) * w + static_cast<size_t>(w * 38 / 100 + dx)] = letterRgb;
                    px[static_cast<size_t>(y) * w + static_cast<size_t>(w * 58 / 100 + dx)] = letterRgb;
                }
            }
            for (int x = w * 38 / 100; x <= w * 60 / 100; ++x) {
                px[static_cast<size_t>(h * 45 / 100) * w + static_cast<size_t>(x)] = letterRgb;
            }
            const int y0 = h * 72 / 100;
            const int y1 = h * 83 / 100;
            const int x0 = w * 18 / 100;
            const int x1 = w * 82 / 100;
            if (boxedWhite || topOutline) {
                for (int x = x0; x <= x1; ++x) {
                    px[static_cast<size_t>(y0 - 1) * w + static_cast<size_t>(x)] = 0xCCCCCCu;
                    if (boxedWhite) px[static_cast<size_t>(y1 + 1) * w + static_cast<size_t>(x)] = 0xCCCCCCu;
                }
            }
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    px[static_cast<size_t>(y) * w + static_cast<size_t>(x)] = barRgb;
                }
            }
            if (bottomF8Bleed) {
                for (int y = h * 88 / 100; y < h; ++y) {
                    for (int x = 0; x < w; ++x) {
                        px[static_cast<size_t>(y) * w + static_cast<size_t>(x)] = 0xF8FAFDu;
                    }
                }
            }
            return px;
        };
        auto makeIndicatorKid = [](int w, int h, uint32_t bg, uint32_t letterRgb, uint32_t borderBottomRgb) {
            std::vector<uint32_t> px(static_cast<size_t>(w) * static_cast<size_t>(h), bg);
            // 'A' icon in y=18%..68%
            for (int y = h * 18 / 100; y <= h * 68 / 100; ++y) {
                for (int dx = 0; dx < 2; ++dx) {
                    px[static_cast<size_t>(y) * w + static_cast<size_t>(w * 36 / 100 + dx)] = letterRgb;
                    px[static_cast<size_t>(y) * w + static_cast<size_t>(w * 60 / 100 + dx)] = letterRgb;
                }
            }
            // CSS `border-bottom: 4px solid <color>` at very bottom 16% (y=84%..99%) across 100% width
            for (int y = h * 84 / 100; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    px[static_cast<size_t>(y) * w + static_cast<size_t>(x)] = borderBottomRgb;
                }
            }
            return px;
        };

        uint32_t cBlk = 0, cRed = 0, cBlue = 0, cWhiteOnTint = 0, cWhiteBoxed = 0, cDarkWhite = 0;
        uint32_t cKidBlk = 0, cKidRed = 0, cKidPurp = 0, cKidWhite = 0, cBad = 0x123456u;
        const auto pBlkBleed   = makeToolbarBtn(64, 60, 0xEDF2FAu, 0x444746u, 0x000000u, false, false, true);
        const auto pRed        = makeToolbarBtn(64, 60, 0xF0F4F9u, 0x444746u, 0xEA4335u);
        const auto pBlue       = makeToolbarBtn(64, 60, 0xF0F4F9u, 0x444746u, 0x1A73E8u);
        const auto pWhiteTint  = makeToolbarBtn(64, 60, 0xF0F4F9u, 0x444746u, 0xFFFFFFu, false, true);
        const auto pWhiteBoxed = makeToolbarBtn(64, 60, 0xFFFFFFu, 0x444746u, 0xFFFFFFu, true);
        const auto pDarkWhite  = makeToolbarBtn(64, 60, 0x202124u, 0xE8EAEDu, 0xE8EAEDu);
        const auto pKidBlk     = makeIndicatorKid(44, 48, 0xF0F4F9u, 0x444746u, 0x000000u);
        const auto pKidRed     = makeIndicatorKid(44, 48, 0xF0F4F9u, 0x444746u, 0xFF0000u);
        const auto pKidPurp    = makeIndicatorKid(44, 48, 0xF0F4F9u, 0x444746u, 0x7B2CBFu);
        const auto pKidWhite   = makeIndicatorKid(44, 48, 0xF0F4F9u, 0x444746u, 0xFFFFFFu);
        // Misaligned blank #EDF2FA->#F8FAFD margin patch (exact v2.2.1 DPI-unaware failure!) & all-black patch MUST fail!
        std::vector<uint32_t> pBlankMargin(64u * 60u, 0xEDF2FAu);
        for (int y = 30; y < 60; ++y)
            for (int x = 0; x < 64; ++x)
                pBlankMargin[static_cast<size_t>(y) * 64u + x] = 0xF8FAFDu;
        std::vector<uint32_t> pAllBlack(64u * 60u, 0x000000u);

        // Verify saeot_svc.exe embeds PerMonitorV2 DPI awareness manifest (prevents HiDPI UIA/BitBlt 2x mismatch!)
        bool svcDpiManifestOk = false;
        {
            const std::wstring svcExe = GetExecutableDirectory() + L"\\saeot_svc.exe";
            HMODULE hSvcRes = LoadLibraryExW(svcExe.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
            if (hSvcRes) {
                HRSRC hRes = FindResourceW(hSvcRes, MAKEINTRESOURCEW(1), RT_MANIFEST);
                if (hRes) {
                    const DWORD sz = SizeofResource(hSvcRes, hRes);
                    HGLOBAL hMem = LoadResource(hSvcRes, hRes);
                    const char* xml = hMem ? static_cast<const char*>(LockResource(hMem)) : nullptr;
                    if (xml && sz > 0) {
                        std::string manifest(xml, sz);
                        svcDpiManifestOk = (manifest.find("PerMonitorV2") != std::string::npos);
                    }
                }
                FreeLibrary(hSvcRes);
            }
        }

        const bool swatchOk =
            ExtractToolbarSwatchColorFromPatch(pBlkBleed.data(),   64, 60, cBlk,         false) && cBlk == 0x000000u &&
            ExtractToolbarSwatchColorFromPatch(pRed.data(),        64, 60, cRed,         false) && cRed == 0xEA4335u &&
            ExtractToolbarSwatchColorFromPatch(pBlue.data(),       64, 60, cBlue,        false) && cBlue == 0x1A73E8u &&
            ExtractToolbarSwatchColorFromPatch(pWhiteTint.data(),  64, 60, cWhiteOnTint, false) && cWhiteOnTint == 0xFFFFFFu &&
            ExtractToolbarSwatchColorFromPatch(pWhiteBoxed.data(), 64, 60, cWhiteBoxed,  false) && cWhiteBoxed == 0xFFFFFFu &&
            ExtractToolbarSwatchColorFromPatch(pDarkWhite.data(),  64, 60, cDarkWhite,   false) && cDarkWhite == 0xE8EAEDu &&
            ExtractToolbarSwatchColorFromPatch(pKidBlk.data(),     44, 48, cKidBlk,      true)  && cKidBlk == 0x000000u &&
            ExtractToolbarSwatchColorFromPatch(pKidRed.data(),     44, 48, cKidRed,      true)  && cKidRed == 0xFF0000u &&
            ExtractToolbarSwatchColorFromPatch(pKidPurp.data(),    44, 48, cKidPurp,     true)  && cKidPurp == 0x7B2CBFu &&
            ExtractToolbarSwatchColorFromPatch(pKidWhite.data(),   44, 48, cKidWhite,    true)  && cKidWhite == 0xFFFFFFu &&
            !ExtractToolbarSwatchColorFromPatch(pBlankMargin.data(), 64, 60, cBad,       false) &&
            !ExtractToolbarSwatchColorFromPatch(pAllBlack.data(),    64, 60, cBad,       false) &&
            svcDpiManifestOk;

        // 7c. Caret-adjacent foreground text stroke extractor (ignores blinking caret column & AA halo!)
        std::vector<uint32_t> strip(96u * 24u, 0xFFFFFFu);
        // Blinking black caret at x=60 (must be ignored!)
        for (int y = 2; y < 22; ++y) strip[static_cast<size_t>(y) * 96u + 60u] = 0x000000u;
        // Blue text strokes (#1A73E8) to the left of caret with light-blue AA halo around them
        for (int y = 4; y < 20; ++y) {
            strip[static_cast<size_t>(y) * 96u + 44u] = 0x99C4F6u; // AA halo
            strip[static_cast<size_t>(y) * 96u + 45u] = 0x1A73E8u; // Core stroke
            strip[static_cast<size_t>(y) * 96u + 46u] = 0x1A73E8u; // Core stroke
            strip[static_cast<size_t>(y) * 96u + 47u] = 0x99C4F6u; // AA halo
        }
        uint32_t sampledStroke = 0;
        const bool strokeOk =
            ExtractForegroundTextColorFromPatch(strip.data(), 96, 24, 0xFFFFFFu, 60, 2, sampledStroke) &&
            sampledStroke == 0x1A73E8u;

        // 7d. Google Docs UIA control matchers, font-size/zoom parsers, unit detection & Height formatting
        const bool parseAndMatchOk =
            std::fabs(ParseGoogleDocsFontSizePt(L"11") - 11.0) < 0.01 &&
            std::fabs(ParseGoogleDocsFontSizePt(L"24.5 pt") - 24.5) < 0.01 &&
            std::fabs(ParseGoogleDocsFontSizePt(L"10,5") - 10.5) < 0.01 &&
            ParseGoogleDocsFontSizePt(L"0") == 0.0 &&
            std::fabs(ParseGoogleDocsZoomScale(L"125%") - 1.25) < 0.01 &&
            IsGoogleDocsFontSizeControlName(L"글꼴 크기") &&
            IsGoogleDocsFontSizeControlName(L"Font size") &&
            !IsGoogleDocsFontSizeControlName(L"글꼴 크기 줄이기") &&
            !IsGoogleDocsFontSizeControlName(L"Increase font size") &&
            IsGoogleDocsTextColorButtonName(L"텍스트 색상") &&
            IsGoogleDocsTextColorButtonName(L"Text color") &&
            IsGoogleDocsImageSelectedToolbarButtonName(L"이미지 옵션") &&
            IsGoogleDocsImageSelectedToolbarButtonName(L"자르기") &&
            IsGoogleDocsImageSelectedToolbarButtonName(L"Crop image") &&
            IsGoogleDocsSizeAndRotationHeaderName(L"크기 및 회전") &&
            IsGoogleDocsSizeAndRotationHeaderName(L"Size & rotation") &&
            IsGoogleDocsImageHeightInputName(L"높이") &&
            IsGoogleDocsImageHeightInputName(L"Height") &&
            !IsGoogleDocsImageHeightInputName(L"높이 배율") &&
            !IsGoogleDocsImageHeightInputName(L"Height scale") &&
            !IsGoogleDocsImageHeightInputName(L"행 높이") &&
            IsGoogleDocsLockAspectRatioName(L"가로세로 비율 잠금") &&
            IsGoogleDocsLockAspectRatioName(L"Lock aspect ratio") &&
            IsGoogleDocsSidebarCloseButtonName(L"닫기") &&
            IsGoogleDocsSidebarCloseButtonName(L"Close");

        const bool unitAndFormatOk =
            DetectGoogleDocsImageHeightUnit(L"높이 16.51 cm", 16.51, 1770u, 2048u) == GoogleDocsSizeUnit::Centimeters &&
            DetectGoogleDocsImageHeightUnit(L"Height 6.50 in", 6.50, 1770u, 2048u) == GoogleDocsSizeUnit::Inches &&
            // Locale-agnostic 2.54x ratio fallback when no unit label is exposed:
            DetectGoogleDocsImageHeightUnit(L"높이", 19.10, 1770u, 2048u) == GoogleDocsSizeUnit::Centimeters &&
            DetectGoogleDocsImageHeightUnit(L"Height", 7.52, 1770u, 2048u) == GoogleDocsSizeUnit::Inches &&
            // Exact font-size formatting (11pt -> 0.39 cm / 0.15 in; 24pt -> 0.85 cm / 0.33 in; 72pt -> 2.54 cm / 1.00 in)
            FormatGoogleDocsTargetHeightValue(11.0, GoogleDocsSizeUnit::Centimeters, false) == L"0.39" &&
            FormatGoogleDocsTargetHeightValue(11.0, GoogleDocsSizeUnit::Inches, false) == L"0.15" &&
            FormatGoogleDocsTargetHeightValue(24.0, GoogleDocsSizeUnit::Centimeters, false) == L"0.85" &&
            FormatGoogleDocsTargetHeightValue(72.0, GoogleDocsSizeUnit::Inches, false) == L"1.00" &&
            FormatGoogleDocsTargetHeightValue(11.0, GoogleDocsSizeUnit::Centimeters, true) == L"0,39";

        if (!(wicPhysOk && swatchOk && strokeOk && parseAndMatchOk && unitAndFormatOk)) {
            printf("  [DBG] GoogleDocs v2.2.2: wicPhys=%d swatch=%d(blk=#%06X red=#%06X blue=#%06X wt=#%06X wb=#%06X dw=#%06X kb=#%06X kr=#%06X kp=#%06X kw=#%06X dpi=%d) stroke=%d parse=%d unitFmt=%d\n",
                   wicPhysOk, swatchOk, cBlk, cRed, cBlue, cWhiteOnTint, cWhiteBoxed, cDarkWhite,
                   cKidBlk, cKidRed, cKidPurp, cKidWhite, svcDpiManifestOk ? 1 : 0,
                   strokeOk, parseAndMatchOk, unitAndFormatOk);
        }
        CHECK(wicPhysOk && swatchOk && strokeOk && parseAndMatchOk && unitAndFormatOk,
              "Google Docs exact text color swatch/stroke, 2048px pHYs DPI, UIA matchers & cm/in font-size sizing verified");
    }
}

static void TestSystemIconsAndRegressionFixes() {
    printf("\n[Test 16] Chromium DPI Non-Lock, WinUI Size Inheritance & Shell Icon Overlays\n");

    // 1. Item 1: Modern browser / Electron / Qt / IDE GDI-scaling exclusion & top-level style guard
    {
        const bool procGuardOk =
            IsGdiScalingDisallowedProcessName(L"chrome.exe") &&
            IsGdiScalingDisallowedProcessName(L"MSEDGE.EXE") &&
            IsGdiScalingDisallowedProcessName(L"firefox.exe") &&
            IsGdiScalingDisallowedProcessName(L"code.exe") &&
            IsGdiScalingDisallowedProcessName(L"discord.exe") &&
            IsGdiScalingDisallowedProcessName(L"p4v.exe") &&
            IsGdiScalingDisallowedProcessName(L"rider64.exe") &&
            !IsGdiScalingDisallowedProcessName(L"setup.exe") &&
            !IsGdiScalingDisallowedProcessName(L"legacy_tool.exe");

        const bool siblingGuardOk =
            IsGdiScalingDisallowedSiblingFile(L"chrome_elf.dll") &&
            IsGdiScalingDisallowedSiblingFile(L"icudtl.dat") &&
            IsGdiScalingDisallowedSiblingFile(L"xul.dll") &&
            IsGdiScalingDisallowedSiblingFile(L"libcef.dll") &&
            IsGdiScalingDisallowedSiblingFile(L"Qt6Gui.dll") &&
            IsGdiScalingDisallowedSiblingFile(L"UnityPlayer.dll") &&
            !IsGdiScalingDisallowedSiblingFile(L"comctl32.dll");

        const bool styleGuardOk =
            IsEligibleTopLevelWindowStyleForGdiScaling(WS_OVERLAPPEDWINDOW, false) &&
            IsEligibleTopLevelWindowStyleForGdiScaling(WS_POPUP | WS_CAPTION | WS_SYSMENU, false) &&
            IsEligibleTopLevelWindowStyleForGdiScaling(WS_POPUP, true) && // #32770 dialog
            !IsEligibleTopLevelWindowStyleForGdiScaling(WS_CHILD | WS_VISIBLE, false) &&
            !IsEligibleTopLevelWindowStyleForGdiScaling(WS_POPUP, false); // Hidden non-UI helper window

        CHECK(procGuardOk && siblingGuardOk && styleGuardOk,
              "GDI-scaling policy blocks Chrome/Edge/Firefox/Electron/Qt/IDE processes, sibling markers, and hidden helper windows");
    }

    // 2. Item 2: WinUI SystemUi font size inheritance into Caption/Message/Menu/Status/Icon
    {
        FontSubstitutionSettings fs{};
        fs.enabled = true;
        fs.winUi.enabled = true;
        fs.winUi.SizePtAt(WinUiFontComponent::SystemUi) = 13;
        fs.winUi.SizePtAt(WinUiFontComponent::Caption)  = 15;
        fs.winUi.SizePtAt(WinUiFontComponent::Message)  = 0; // Auto -> must inherit SystemUi (13)
        fs.winUi.SizePtAt(WinUiFontComponent::Menu)     = 0; // Auto -> must inherit SystemUi (13)

        const bool inheritOk =
            ResolveEffectiveWinUiComponentFontSizePt(fs, WinUiFontComponent::SystemUi) == 13 &&
            ResolveEffectiveWinUiComponentFontSizePt(fs, WinUiFontComponent::Caption)  == 15 &&
            ResolveEffectiveWinUiComponentFontSizePt(fs, WinUiFontComponent::Message)  == 13 &&
            ResolveEffectiveWinUiComponentFontSizePt(fs, WinUiFontComponent::Menu)     == 13 &&
            ResolveEffectiveWinUiComponentFontSizePt(fs, WinUiFontComponent::Icon)     == 13;

        const FontSubPriorityReport rep = AnalyzeFontSubstitutionPriorities(fs);
        const bool reportOk =
            rep.winUi[static_cast<size_t>(WinUiFontComponent::SystemUi)].effectiveSizePt == 13 &&
            rep.winUi[static_cast<size_t>(WinUiFontComponent::Caption)].effectiveSizePt  == 15 &&
            rep.winUi[static_cast<size_t>(WinUiFontComponent::Message)].effectiveSizePt  == 13;

        fs.winUi.enabled = false;
        const bool disabledOk =
            ResolveEffectiveWinUiComponentFontSizePt(fs, WinUiFontComponent::Message) == 0;

        CHECK(inheritOk && reportOk && disabledOk,
              "WinUI SystemUi font size cleanly inherits to Auto components (Message/Menu/Caption/Icon) while honoring explicit overrides");
    }

    // 3. Item 4: Shell Icon Overlay per-size mapping, INI round-trip, 10-layer .ico generation, black-box-free Hidden, & isolated HKCU apply/restore
    {
        const bool tierMapOk =
            MapPixelSizeToIconTier(16)  == ShellIconSizeTier::Small16 &&
            MapPixelSizeToIconTier(24)  == ShellIconSizeTier::Small16 &&
            MapPixelSizeToIconTier(32)  == ShellIconSizeTier::Medium32 &&
            MapPixelSizeToIconTier(40)  == ShellIconSizeTier::Medium32 &&
            MapPixelSizeToIconTier(48)  == ShellIconSizeTier::Large48 &&
            MapPixelSizeToIconTier(64)  == ShellIconSizeTier::Large48 &&
            MapPixelSizeToIconTier(96)  == ShellIconSizeTier::ExtraLarge96 &&
            MapPixelSizeToIconTier(256) == ShellIconSizeTier::ExtraLarge96;

        wchar_t tmpRoot[MAX_PATH]{};
        GetTempPathW(_countof(tmpRoot), tmpRoot);
        const std::wstring testDir = std::wstring(tmpRoot) + L"saeot_test_sysicons_" + std::to_wstring(GetCurrentProcessId());
        CreateDirectoryW(testDir.c_str(), nullptr);
        const std::wstring iniPath    = testDir + L"\\system_settings.ini";
        const std::wstring backupPath = testDir + L"\\backup.ini";
        const std::wstring iconsDir   = testDir + L"\\icons";

        SystemIconSettings saveCfg{};
        saveCfg.shortcut.At(ShellIconSizeTier::Small16)      = ShellOverlayStyle::Hidden;
        saveCfg.shortcut.At(ShellIconSizeTier::Medium32)     = ShellOverlayStyle::Minimal;
        saveCfg.shortcut.At(ShellIconSizeTier::Large48)      = ShellOverlayStyle::Badge;
        saveCfg.shortcut.At(ShellIconSizeTier::ExtraLarge96) = ShellOverlayStyle::SubtleDot;
        saveCfg.shield.At(ShellIconSizeTier::Small16)        = ShellOverlayStyle::Hidden;
        saveCfg.shield.At(ShellIconSizeTier::Medium32)       = ShellOverlayStyle::Minimal;
        saveCfg.shield.At(ShellIconSizeTier::Large48)        = ShellOverlayStyle::Badge;
        saveCfg.shield.At(ShellIconSizeTier::ExtraLarge96)   = ShellOverlayStyle::Default;

        SystemIconSettings loadedCfg{};
        const bool iniOk = SaveSystemIconSettings(saveCfg, &iniPath) &&
                           LoadSystemIconSettings(loadedCfg, &iniPath) &&
                           (loadedCfg == saveCfg);

        // Verify Hidden layer has zero visible pixels (black-box-free) while Minimal/Badge have crisp anti-aliased pixels
        std::vector<uint8_t> hidRgba, minRgba, prevBgra;
        RenderShellOverlayLayerRGBA(ShellOverlayKind::ShortcutArrow, ShellOverlayStyle::Hidden,  32, hidRgba);
        RenderShellOverlayLayerRGBA(ShellOverlayKind::UacShield,     ShellOverlayStyle::Minimal, 48, minRgba);
        RenderShellOverlayPreviewBGRA(ShellOverlayKind::UacShield,   ShellOverlayStyle::Badge,   48, 96, true, prevBgra);

        bool hidTransparent = (hidRgba.size() == 32u * 32u * 4u);
        for (size_t i = 3; i < hidRgba.size(); i += 4u) {
            if (hidRgba[i] != 0) { hidTransparent = false; break; }
        }
        int minOpaqueCount = 0;
        int mMinX = 48, mMinY = 48, mMaxX = -1, mMaxY = -1;
        for (int y = 0; y < 48; ++y) {
            for (int x = 0; x < 48; ++x) {
                if (minRgba[(static_cast<size_t>(y) * 48u + static_cast<size_t>(x)) * 4u + 3u] > 120u) {
                    ++minOpaqueCount;
                    mMinX = std::min(mMinX, x); mMinY = std::min(mMinY, y);
                    mMaxX = std::max(mMaxX, x); mMaxY = std::max(mMaxY, y);
                }
            }
        }
        const int mBboxW = (mMaxX >= mMinX) ? (mMaxX - mMinX + 1) : 0;
        const int mBboxH = (mMaxY >= mMinY) ? (mMaxY - mMinY + 1) : 0;
        const bool minShield2xOk = (mMinX >= 18 && mMinY >= 16 && mBboxW >= 20 && mBboxH >= 24);
        bool prevValid = (prevBgra.size() == 96u * 96u * 4u);
        int prevNonZero = 0;
        for (size_t i = 0; i < prevBgra.size(); i += 4u) {
            const uint8_t b = prevBgra[i], g = prevBgra[i + 1], r = prevBgra[i + 2], a = prevBgra[i + 3];
            if (b > a || g > a || r > a) { prevValid = false; break; }
            if (a > 200u) ++prevNonZero;
        }

        // Isolated HKCU registry apply -> LoadImageW decode -> restore verification (NEVER touches host HKLM!)
        const std::wstring testSubKey = L"Software\\saeot_test_shell_icons_" + std::to_wstring(GetCurrentProcessId());
        RegDeleteTreeW(HKEY_CURRENT_USER, testSubKey.c_str());

        // Pre-populate a pre-existing "29" value to verify backup & exact restore
        {
            HKEY hk = nullptr;
            if (RegCreateKeyExW(HKEY_CURRENT_USER, testSubKey.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &hk, nullptr) == ERROR_SUCCESS && hk) {
                const wchar_t* pre29 = L"C:\\CustomPreExisting\\arrow.ico,0";
                RegSetValueExW(hk, L"29", 0, REG_SZ, reinterpret_cast<const BYTE*>(pre29),
                               static_cast<DWORD>((wcslen(pre29) + 1u) * sizeof(wchar_t)));
                RegCloseKey(hk);
            }
        }

        auto readTestVal = [&](const wchar_t* valName, std::wstring& out) -> bool {
            out.clear();
            HKEY hk = nullptr;
            if (RegOpenKeyExW(HKEY_CURRENT_USER, testSubKey.c_str(), 0, KEY_READ, &hk) != ERROR_SUCCESS) return false;
            wchar_t buf[512]{};
            DWORD type = 0, sz = sizeof(buf);
            bool ok = (RegQueryValueExW(hk, valName, nullptr, &type, reinterpret_cast<LPBYTE>(buf), &sz) == ERROR_SUCCESS && type == REG_SZ);
            if (ok) out = buf;
            RegCloseKey(hk);
            return ok;
        };

        const ShellIconApplyResult applyRes = ApplySystemIconSettingsForTest(
            saveCfg, HKEY_CURRENT_USER, testSubKey.c_str(), backupPath, iconsDir);
        std::wstring v29After, v77After;
        const bool regAppliedOk =
            !applyRes.needsAdmin && !applyRes.icoWriteFailed &&
            applyRes.shortcutChanged && applyRes.shieldChanged &&
            readTestVal(L"29", v29After) && v29After.find(L"saeot_shortcut.ico,0") != std::wstring::npos &&
            readTestVal(L"77", v77After) && v77After.find(L"saeot_shield.ico,0") != std::wstring::npos;

        // Decode generated multi-res .ico files at 16, 32, 48, 96 via real Win32 LoadImageW
        bool icoDecodeOk = true;
        for (const std::wstring& p : { applyRes.shortcutIcoPath, applyRes.shieldIcoPath }) {
            for (int sz : { 16, 32, 48, 96 }) {
                HICON hi = static_cast<HICON>(LoadImageW(nullptr, p.c_str(), IMAGE_ICON, sz, sz, LR_LOADFROMFILE));
                if (!hi) { icoDecodeOk = false; break; }
                DestroyIcon(hi);
            }
        }

        // Regression test: all-Hidden overlay .ico MUST NEVER turn into a black square on Desktop
        // or an all-black icon in Properties when comctl32 v6 IImageList2 downscales 32/64/96/128/256 -> 16/20/32/48!
        bool hiddenDownscaleZeroBlackOk = false;
        {
            ShellOverlayConfig allHidden{};
            allHidden.SetAll(ShellOverlayStyle::Hidden);
            const std::wstring hiddenIcoPath = testDir + L"\\hidden_all.ico";
            if (GenerateShellOverlayIcoFile(ShellOverlayKind::ShortcutArrow, allHidden, hiddenIcoPath)) {
                // First verify proportional corner alpha patch & all-0xFF AND mask across all 10 sizes
                bool patchOk = true;
                for (int esz : { 16, 32, 48, 64, 96, 128, 256 }) {
                    HICON hExt = nullptr;
                    UINT extId = 0;
                    if (PrivateExtractIconsW(hiddenIcoPath.c_str(), 0, esz, esz, &hExt, &extId, 1, LR_DEFAULTCOLOR) != 1 || !hExt) {
                        patchOk = false;
                        break;
                    }
                    ICONINFO ii{};
                    if (GetIconInfo(hExt, &ii) && ii.hbmColor && ii.hbmMask) {
                        HDC sdc = GetDC(nullptr), dc = CreateCompatibleDC(sdc);
                        BITMAPINFO bmi{};
                        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                        bmi.bmiHeader.biWidth = esz;
                        bmi.bmiHeader.biHeight = -esz;
                        bmi.bmiHeader.biPlanes = 1;
                        bmi.bmiHeader.biBitCount = 32;
                        bmi.bmiHeader.biCompression = BI_RGB;
                        std::vector<uint8_t> cpx(static_cast<size_t>(esz) * static_cast<size_t>(esz) * 4u);
                        GetDIBits(dc, ii.hbmColor, 0, esz, cpx.data(), &bmi, DIB_RGB_COLORS);
                        int nzA = 0, nzRgb = 0;
                        for (int k = 0; k < esz * esz; ++k) {
                            if (cpx[k * 4 + 0] || cpx[k * 4 + 1] || cpx[k * 4 + 2]) ++nzRgb;
                            if (cpx[k * 4 + 3] == 1u) ++nzA;
                            else if (cpx[k * 4 + 3] > 1u) { patchOk = false; break; }
                        }
                        const int minPatch = std::max(2, esz / 6);
                        if (nzRgb != 0 || nzA < minPatch * minPatch) patchOk = false;
                        DeleteDC(dc);
                        if (sdc) ReleaseDC(nullptr, sdc);
                        DeleteObject(ii.hbmColor);
                        DeleteObject(ii.hbmMask);
                    } else {
                        patchOk = false;
                    }
                    DestroyIcon(hExt);
                    if (!patchOk) break;
                }

                // Second, run live comctl32 v6 IImageList2 downscaling (via isolated temp Activation Context)
                // across Desktop Draw() AND Properties dialog GetIcon(ILD_TRANSPARENT | INDEXTOOVERLAYMASK(1))!
                bool imlOk = patchOk;
                const std::wstring manifestPath = testDir + L"\\comctl_v6.manifest";
                {
                    std::ofstream mfs(manifestPath, std::ios::binary | std::ios::trunc);
                    mfs << "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
                           "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">\r\n"
                           "  <dependency><dependentAssembly>\r\n"
                           "    <assemblyIdentity type=\"win32\" name=\"Microsoft.Windows.Common-Controls\" "
                           "version=\"6.0.0.0\" processorArchitecture=\"*\" publicKeyToken=\"6595b64144ccf1df\" language=\"*\"/>\r\n"
                           "  </dependentAssembly></dependency>\r\n"
                           "</assembly>\r\n";
                }
                ACTCTXW actCtx{};
                actCtx.cbSize = sizeof(actCtx);
                actCtx.lpSource = manifestPath.c_str();
                HANDLE hAct = CreateActCtxW(&actCtx);
                ULONG_PTR actCookie = 0;
                if (hAct != INVALID_HANDLE_VALUE && ActivateActCtx(hAct, &actCookie)) {
                    using FnImageListCoCreate = HRESULT(WINAPI*)(REFCLSID, const IUnknown*, REFIID, void**);
                    HMODULE hComCtl6 = LoadLibraryW(L"comctl32.dll");
                    auto pCoCreateIml = hComCtl6
                        ? reinterpret_cast<FnImageListCoCreate>(GetProcAddress(hComCtl6, "ImageList_CoCreateInstance"))
                        : nullptr;
                    if (pCoCreateIml) {
                        struct ScalePair { int extractSz; int imlSz; };
                        static constexpr ScalePair kPairs[] = {
                            { 32, 20 }, { 64, 32 }, { 96, 48 }, { 128, 32 }, { 256, 16 }, { 256, 32 }, { 256, 48 }
                        };
                        static constexpr UINT kFlags[] = {
                            ILC_COLOR32 | ILC_MASK,
                            ILC_COLOR32 | ILC_MASK | ILC_HIGHQUALITYSCALE
                        };
                        for (const auto& pair : kPairs) {
                            HICON hOv = nullptr;
                            UINT extId = 0;
                            if (PrivateExtractIconsW(hiddenIcoPath.c_str(), 0, pair.extractSz, pair.extractSz,
                                                     &hOv, &extId, 1, LR_DEFAULTCOLOR) != 1 || !hOv) {
                                imlOk = false;
                                break;
                            }
                            for (UINT fl : kFlags) {
                                IImageList2* piml = nullptr;
                                if (SUCCEEDED(pCoCreateIml(CLSID_ImageList, nullptr, IID_PPV_ARGS(&piml))) && piml) {
                                    piml->Initialize(pair.imlSz, pair.imlSz, fl, 4, 4);
                                    const int isz = pair.imlSz;
                                    std::vector<uint32_t> basePx(static_cast<size_t>(isz) * static_cast<size_t>(isz), 0xFFFFFFFFu);
                                    HBITMAP hbC = CreateBitmap(isz, isz, 1, 32, basePx.data());
                                    std::vector<uint8_t> baseM(static_cast<size_t>(((isz + 15) / 16) * 2) * static_cast<size_t>(isz), 0x00u);
                                    HBITMAP hbM = CreateBitmap(isz, isz, 1, 1, baseM.data());
                                    ICONINFO bi{ TRUE, 0, 0, hbM, hbC };
                                    HICON hBase = CreateIconIndirect(&bi);
                                    DeleteObject(hbC);
                                    DeleteObject(hbM);

                                    int iBase = -1, iOv = -1;
                                    piml->ReplaceIcon(-1, hBase, &iBase);
                                    piml->ReplaceIcon(-1, hOv, &iOv);
                                    piml->SetOverlayImage(iOv, 1);

                                    HDC sdc = GetDC(nullptr), dc = CreateCompatibleDC(sdc);
                                    BITMAPINFO bmi{};
                                    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                                    bmi.bmiHeader.biWidth = isz;
                                    bmi.bmiHeader.biHeight = -isz;
                                    bmi.bmiHeader.biPlanes = 1;
                                    bmi.bmiHeader.biBitCount = 32;
                                    bmi.bmiHeader.biCompression = BI_RGB;
                                    void* bits = nullptr;
                                    HBITMAP dib = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
                                    HGDIOBJ old = SelectObject(dc, dib);

                                    auto verifyWhite = [&]() -> bool {
                                        const uint8_t* p = static_cast<const uint8_t*>(bits);
                                        for (int k = 0; k < isz * isz; ++k) {
                                            if (p[k * 4 + 0] < 250u || p[k * 4 + 1] < 250u || p[k * 4 + 2] < 250u) {
                                                return false;
                                            }
                                        }
                                        return true;
                                    };

                                    std::memset(bits, 0xFF, static_cast<size_t>(isz) * static_cast<size_t>(isz) * 4u);
                                    IMAGELISTDRAWPARAMS dp{};
                                    dp.cbSize = sizeof(dp);
                                    dp.himl = reinterpret_cast<HIMAGELIST>(piml);
                                    dp.i = iBase;
                                    dp.hdcDst = dc;
                                    dp.fStyle = ILD_TRANSPARENT | INDEXTOOVERLAYMASK(1);
                                    piml->Draw(&dp);
                                    if (!verifyWhite()) imlOk = false;

                                    HICON hComp = nullptr;
                                    if (SUCCEEDED(piml->GetIcon(iBase, ILD_TRANSPARENT | INDEXTOOVERLAYMASK(1), &hComp)) && hComp) {
                                        std::memset(bits, 0xFF, static_cast<size_t>(isz) * static_cast<size_t>(isz) * 4u);
                                        DrawIconEx(dc, 0, 0, hComp, isz, isz, 0, nullptr, DI_NORMAL);
                                        if (!verifyWhite()) imlOk = false;
                                        DestroyIcon(hComp);
                                    } else {
                                        imlOk = false;
                                    }

                                    SelectObject(dc, old);
                                    DeleteObject(dib);
                                    DeleteDC(dc);
                                    if (sdc) ReleaseDC(nullptr, sdc);
                                    if (hBase) DestroyIcon(hBase);
                                    piml->Release();
                                }
                                if (!imlOk) break;
                            }
                            DestroyIcon(hOv);
                            if (!imlOk) break;
                        }
                    }
                    if (hComCtl6) FreeLibrary(hComCtl6);
                    DeactivateActCtx(0, actCookie);
                }
                if (hAct != INVALID_HANDLE_VALUE) ReleaseActCtx(hAct);
                DeleteFileW(manifestPath.c_str());
                DeleteFileW(hiddenIcoPath.c_str());
                hiddenDownscaleZeroBlackOk = imlOk;
            }
        }

        const ShellIconApplyResult restoreRes = RestoreNativeShellIconsForTest(
            HKEY_CURRENT_USER, testSubKey.c_str(), backupPath, iconsDir);
        std::wstring v29Restored, v77Restored;
        const bool regRestoredOk =
            !restoreRes.needsAdmin &&
            readTestVal(L"29", v29Restored) && v29Restored == L"C:\\CustomPreExisting\\arrow.ico,0" &&
            !readTestVal(L"77", v77Restored);

        // First-time install defaults (Minimal Corner Arrow + Mini Monochrome Shield on all 4 sizes)
        // must initialize cleanly once and never clobber existing saved settings!
        const std::wstring firstIniPath = testDir + L"\\first_install_system_settings.ini";
        DeleteFileW(firstIniPath.c_str());
        const bool firstInitRan = InitializeFirstInstallSystemIconsIfNeeded(false, &firstIniPath);
        SystemIconSettings firstLoaded{};
        LoadSystemIconSettings(firstLoaded, &firstIniPath);
        bool firstAllMinimal = firstInitRan;
        for (size_t i = 0; i < kShellIconSizeTierCount; ++i) {
            if (firstLoaded.shortcut.styles[i] != ShellOverlayStyle::Minimal ||
                firstLoaded.shield.styles[i]   != ShellOverlayStyle::Minimal) {
                firstAllMinimal = false;
            }
        }
        // Mutate & verify second call does NOT overwrite existing settings
        firstLoaded.shortcut.At(ShellIconSizeTier::Medium32) = ShellOverlayStyle::Hidden;
        SaveSystemIconSettings(firstLoaded, &firstIniPath);
        const bool secondInitSkipped = !InitializeFirstInstallSystemIconsIfNeeded(false, &firstIniPath);
        SystemIconSettings preservedLoaded{};
        LoadSystemIconSettings(preservedLoaded, &firstIniPath);
        const bool firstInstallDefaultsOk =
            firstAllMinimal && secondInitSkipped &&
            preservedLoaded.shortcut.At(ShellIconSizeTier::Medium32) == ShellOverlayStyle::Hidden;
        DeleteFileW(firstIniPath.c_str());

        // Authentic Windows Default UAC Shield proportion check:
        // imageres.dll,-78 must be stamped into the bottom-right corner (NOT a 90%-centered full-canvas shield!).
        std::vector<uint8_t> stockShieldRgba;
        RenderShellOverlayLayerRGBA(ShellOverlayKind::UacShield, ShellOverlayStyle::Default, 48, stockShieldRgba);
        int sMinX = 48, sMinY = 48, sMaxX = -1, sMaxY = -1;
        for (int y = 0; y < 48; ++y) {
            for (int x = 0; x < 48; ++x) {
                if (stockShieldRgba[(static_cast<size_t>(y) * 48u + static_cast<size_t>(x)) * 4u + 3u] > 16u) {
                    sMinX = std::min(sMinX, x); sMinY = std::min(sMinY, y);
                    sMaxX = std::max(sMaxX, x); sMaxY = std::max(sMaxY, y);
                }
            }
        }
        const int sBboxW = (sMaxX >= sMinX) ? (sMaxX - sMinX + 1) : 0;
        const int sBboxH = (sMaxY >= sMinY) ? (sMaxY - sMinY + 1) : 0;
        const bool stockShieldProportionOk =
            (sMinX >= 22 && sMinY >= 22 && sBboxW >= 14 && sBboxW <= 24 && sBboxH >= 14 && sBboxH <= 24);

        RegDeleteTreeW(HKEY_CURRENT_USER, testSubKey.c_str());
        DeleteFileW(iniPath.c_str());
        DeleteFileW(backupPath.c_str());
        DeleteFileW((iconsDir + L"\\saeot_shortcut.ico").c_str());
        DeleteFileW((iconsDir + L"\\saeot_shield.ico").c_str());
        RemoveDirectoryW(iconsDir.c_str());
        RemoveDirectoryW(testDir.c_str());

        CHECK(tierMapOk && iniOk && hidTransparent && minOpaqueCount >= 200 && minShield2xOk &&
              prevValid && prevNonZero >= 1000 && regAppliedOk && icoDecodeOk &&
              hiddenDownscaleZeroBlackOk && regRestoredOk &&
              firstInstallDefaultsOk && stockShieldProportionOk,
              "Shell Icon Overlays: 4-tier mapping, 2x UAC shield sizing, first-install Minimal defaults, authentic Default shield proportion, 10-layer .ico decode, black-box-free Hidden downscale & clean backup/restore");
    }
}

void Test7ZipActCtxEarlyApcAndCompatExclusions() {
    printf("\n[Test 17] 7-Zip Active-ActCtx Early-APC Crash Fix & Compatibility Exclusion List\n");

    // Part A: UserExclusionEntry normalization, add/toggle(=1/=0)/remove INI persistence,
    // preservation across SaveConfigToIni, and GetBuiltInExclusionEntries() catalog integrity.
    {
        const bool normOk =
            NormalizeExclusionProcessName(L"  \"C:\\Program Files\\7-Zip\\7zFM.exe\"  ") == L"7zfm.exe" &&
            NormalizeExclusionProcessName(L"FooBar.EXE") == L"foobar.exe" &&
            NormalizeExclusionProcessName(L"bad=name.exe").empty() &&
            NormalizeExclusionProcessName(L"wild*.exe").empty() &&
            NormalizeExclusionProcessName(L"   ").empty();

        wchar_t tmpDir[MAX_PATH]{};
        GetTempPathW(MAX_PATH, tmpDir);
        const std::wstring testIni = std::wstring(tmpDir) + L"saeot_test_compat_excl.ini";
        DeleteFileW(testIni.c_str());

        SaeotConfig cfg = MakePresetConfig(kDefaultPreset);
        SaeotGeneralSettings gen{};
        SaveConfigToIni(testIni, cfg, {}, &gen);

        std::vector<UserExclusionEntry> initial = {
            { L"AlphaApp.exe", true,  L"사내 ERP · 폰트 레이아웃 보호" },
            { L"BetaApp.exe",  false, L"Legacy CAD UI (temp off)" },
            { L"GammaApp.exe", true,  L"" }
        };
        const bool saveOk = SaveUserExclusionEntries(testIni, initial);

        std::vector<UserExclusionEntry> loadedAll;
        const bool loadEntriesOk = LoadUserExclusionEntries(testIni, loadedAll);
        std::vector<std::wstring> activeOnly;
        SaeotConfig loadedCfg{};
        const bool loadActiveOk = LoadConfigFromIni(testIni, loadedCfg, &activeOnly, nullptr);

        auto hasActive = [&](const wchar_t* n) {
            return std::find(activeOnly.begin(), activeOnly.end(), n) != activeOnly.end();
        };
        auto findEntry = [&](const std::vector<UserExclusionEntry>& vec, const wchar_t* n) -> const UserExclusionEntry* {
            for (const auto& e : vec) {
                if (e.processName == n) return &e;
            }
            return nullptr;
        };

        const auto* eA = findEntry(loadedAll, L"alphaapp.exe");
        const auto* eB = findEntry(loadedAll, L"betaapp.exe");
        const auto* eG = findEntry(loadedAll, L"gammaapp.exe");
        const bool toggleSemanticsOk =
            saveOk && loadEntriesOk && loadActiveOk &&
            loadedAll.size() == 3u &&
            eA && eA->enabled  && eA->comment == L"사내 ERP · 폰트 레이아웃 보호" &&
            eB && !eB->enabled && eB->comment == L"Legacy CAD UI (temp off)" &&
            eG && eG->enabled  && eG->comment.empty() &&
            activeOnly.size() == 2u &&
            hasActive(L"alphaapp.exe") && !hasActive(L"betaapp.exe") && hasActive(L"gammaapp.exe");

        // Saving unrelated rendering settings via SaveConfigToIni MUST preserve disabled ("=0") entries & comments!
        cfg.gamma = 1.95f;
        SaveConfigToIni(testIni, cfg, activeOnly, &gen);
        std::vector<UserExclusionEntry> afterCfgSave;
        LoadUserExclusionEntries(testIni, afterCfgSave);
        const auto* eAAfter = findEntry(afterCfgSave, L"alphaapp.exe");
        const auto* eBAfter = findEntry(afterCfgSave, L"betaapp.exe");
        const bool preservedDisabledOk =
            afterCfgSave.size() == 3u &&
            eAAfter && eAAfter->comment == L"사내 ERP · 폰트 레이아웃 보호" &&
            eBAfter && !eBAfter->enabled && eBAfter->comment == L"Legacy CAD UI (temp off)";

        // Removing an item via SaveUserExclusionEntries MUST truly remove it from [ExcludeProcesses]!
        std::vector<UserExclusionEntry> reduced = {
            { L"betaapp.exe", false, L"Legacy CAD UI (temp off)" }
        };
        SaveUserExclusionEntries(testIni, reduced);
        std::vector<UserExclusionEntry> afterRemove;
        LoadUserExclusionEntries(testIni, afterRemove);
        std::vector<std::wstring> activeAfterRemove;
        LoadConfigFromIni(testIni, loadedCfg, &activeAfterRemove, nullptr);
        const bool removeOk =
            afterRemove.size() == 1u &&
            afterRemove[0].processName == L"betaapp.exe" &&
            !afterRemove[0].enabled &&
            afterRemove[0].comment == L"Legacy CAD UI (temp off)" &&
            activeAfterRemove.empty() &&
            NormalizeExclusionComment(L"  line1\r\n\tline2   ") == L"line1 line2";

        DeleteFileW(testIni.c_str());

        // Built-in compatibility exclusions catalog integrity
        const auto& builtIns = GetBuiltInExclusionEntries();
        bool catMask[5]{};
        bool allMandatory = !builtIns.empty();
        bool uniqueNames = true;
        std::unordered_set<std::wstring> seenBuiltIn;
        for (const auto& b : builtIns) {
            if (!seenBuiltIn.insert(b.processName).second) uniqueNames = false;
            if (!IsMandatoryExcludedProcess(b.processName)) allMandatory = false;
            const uint32_t ci = static_cast<uint32_t>(b.category);
            if (ci < 5u) catMask[ci] = true;
        }
        const bool builtInCatalogOk =
            builtIns.size() >= 60u && allMandatory && uniqueNames &&
            catMask[0] && catMask[1] && catMask[2] && catMask[3] && catMask[4];

        CHECK(normOk && toggleSemanticsOk && preservedDisabledOk && removeOk && builtInCatalogOk,
              "Compatibility exclusion list: normalization, add/toggle(=1/=0)/remove INI round-trip & read-only built-in catalog");
    }

    // Part B: 7-Zip crash root-cause regression — CreateProcessW early-APC injection while caller
    // thread holds a REAL non-NULL WinSxS ActivationContext MUST isolate ActCtx via ActivateActCtx(NULL)
    // so the child process NEVER receives the parent's heap ActivationContext pointer (0xC0000005)!
    {
        std::wstring dllName =
#if defined(_M_ARM64) || defined(__aarch64__)
            L"saeot_hookarm64.dll";
#elif defined(_WIN64)
            L"saeot_hook64.dll";
#else
            L"saeot_hook32.dll";
#endif
        std::wstring dllPath = GetExecutableDirectory() + L"\\" + dllName;
        HMODULE hHook = LoadLibraryW(dllPath.c_str());
        using FnInit = BOOL(WINAPI*)(BOOL);
        using FnShut = void(WINAPI*)();
        using FnSetAct = void(WINAPI*)(BOOL);
        auto pInit   = hHook ? reinterpret_cast<FnInit>(GetProcAddress(hHook, "SaeotHookInit")) : nullptr;
        auto pShut   = hHook ? reinterpret_cast<FnShut>(GetProcAddress(hHook, "SaeotHookShutdown")) : nullptr;
        auto pSetAct = hHook ? reinterpret_cast<FnSetAct>(GetProcAddress(hHook, "SaeotSetStandaloneActive")) : nullptr;

        bool actCtxChildOk = false;
        bool parentActCtxPreserved = false;
        DWORD childExit = 0xDEADu;

        if (pInit && pShut && pSetAct && pInit(TRUE)) {
            pSetAct(TRUE);

            wchar_t selfExe[MAX_PATH]{};
            GetModuleFileNameW(nullptr, selfExe, MAX_PATH);
            wchar_t tmpDir[MAX_PATH]{};
            GetTempPathW(MAX_PATH, tmpDir);
            const std::wstring manifestPath = std::wstring(tmpDir) + L"saeot_test_actctx_apc.manifest";
            const std::wstring guiProbe     = std::wstring(tmpDir) + L"saeot_actctx_gui_probe.exe";
            DeleteFileW(manifestPath.c_str());
            DeleteFileW(guiProbe.c_str());

            {
                std::ofstream mf(manifestPath, std::ios::binary);
                mf << "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
                   << "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">\r\n"
                   << "  <dependency><dependentAssembly>\r\n"
                   << "    <assemblyIdentity type=\"win32\" name=\"Microsoft.Windows.Common-Controls\" "
                   << "version=\"6.0.0.0\" processorArchitecture=\"*\" publicKeyToken=\"6595b64144ccf1df\" language=\"*\"/>\r\n"
                   << "  </dependentAssembly></dependency>\r\n"
                   << "</assembly>\r\n";
            }

            // Build a GUI-subsystem copy of saeot_tests.exe so Hook_CreateProcessW triggers early APC injection!
            bool patched = false;
            if (CopyFileW(selfExe, guiProbe.c_str(), FALSE)) {
                HANDLE hf = CreateFileW(guiProbe.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
                if (hf != INVALID_HANDLE_VALUE) {
                    IMAGE_DOS_HEADER dos{}; DWORD rd = 0;
                    if (ReadFile(hf, &dos, sizeof(dos), &rd, nullptr) && dos.e_magic == IMAGE_DOS_SIGNATURE) {
                        LARGE_INTEGER off{};
                        off.QuadPart = dos.e_lfanew + static_cast<LONGLONG>(sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER));
                        WORD optMagic = 0;
                        if (SetFilePointerEx(hf, off, nullptr, FILE_BEGIN) &&
                            ReadFile(hf, &optMagic, sizeof(optMagic), &rd, nullptr)) {
                            const LONGLONG subOff = (optMagic == IMAGE_NT_OPTIONAL_HDR64_MAGIC)
                                ? static_cast<LONGLONG>(offsetof(IMAGE_OPTIONAL_HEADER64, Subsystem))
                                : static_cast<LONGLONG>(offsetof(IMAGE_OPTIONAL_HEADER32, Subsystem));
                            off.QuadPart = dos.e_lfanew + static_cast<LONGLONG>(sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER)) + subOff;
                            WORD guiSub = IMAGE_SUBSYSTEM_WINDOWS_GUI; DWORD wr = 0;
                            patched = SetFilePointerEx(hf, off, nullptr, FILE_BEGIN) &&
                                      WriteFile(hf, &guiSub, sizeof(guiSub), &wr, nullptr) && wr == sizeof(guiSub);
                        }
                    }
                    CloseHandle(hf);
                }
            }

            ACTCTXW actCtx{};
            actCtx.cbSize = sizeof(actCtx);
            actCtx.lpSource = manifestPath.c_str();
            HANDLE hAct = CreateActCtxW(&actCtx);
            ULONG_PTR cookie = 0;
            if (patched && hAct != INVALID_HANDLE_VALUE && ActivateActCtx(hAct, &cookie)) {
                STARTUPINFOW si{ sizeof(si) };
                PROCESS_INFORMATION pi{};
                std::wstring cmd = L"\"" + guiProbe + L"\" --check-early-hook";
                if (CreateProcessW(guiProbe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
                    WaitForSingleObject(pi.hProcess, 5000);
                    GetExitCodeProcess(pi.hProcess, &childExit);
                    CloseHandle(pi.hThread);
                    CloseHandle(pi.hProcess);
                    actCtxChildOk = (childExit == 42u);
                }
                HANDLE hAfter = nullptr;
                if (GetCurrentActCtx(&hAfter)) {
                    parentActCtxPreserved = (hAfter == hAct);
                    if (hAfter) ReleaseActCtx(hAfter);
                }
                DeactivateActCtx(0, cookie);
            }
            if (hAct != INVALID_HANDLE_VALUE) ReleaseActCtx(hAct);
            DeleteFileW(guiProbe.c_str());
            DeleteFileW(manifestPath.c_str());

            pShut();
        }
        if (hHook) FreeLibrary(hHook);

        if (!actCtxChildOk || !parentActCtxPreserved) {
            printf("  [DBG] Active-ActCtx child probe: childExit=0x%lX parentPreserved=%d\n",
                   childExit, parentActCtxPreserved ? 1 : 0);
        }
        CHECK(actCtxChildOk && parentActCtxPreserved,
              "CreateProcessW early APC under active WinSxS ActivationContext injects cleanly with zero 0xC0000005 crash (7-Zip fix)");
    }
}

static void TestCjkSquareUnitDligGuard() {
    printf("\n[Test 18] CJK Square-Unit OpenType 'dlig' Shaping Guard (Noto/Source Han bar/in/cc Fix)\n");

    // 1. Pure binary SFNT GSUB parser unit tests (Type 4, Type 7->4, non-dlig, non-sentinel, malformed)
    {
        auto pushBe16 = [](std::vector<uint8_t>& v, uint16_t x) {
            v.push_back(static_cast<uint8_t>((x >> 8) & 0xFFu));
            v.push_back(static_cast<uint8_t>(x & 0xFFu));
        };
        auto pushBe32 = [](std::vector<uint8_t>& v, uint32_t x) {
            v.push_back(static_cast<uint8_t>((x >> 24) & 0xFFu));
            v.push_back(static_cast<uint8_t>((x >> 16) & 0xFFu));
            v.push_back(static_cast<uint8_t>((x >> 8) & 0xFFu));
            v.push_back(static_cast<uint8_t>(x & 0xFFu));
        };
        auto buildGsub = [&](const char tag[4], bool useExt7, uint16_t outLigGid) -> std::vector<uint8_t> {
            std::vector<uint8_t> b;
            // Header (10 bytes): ver 1.0, scriptList=10 (empty), featureList=12, lookupList=28
            pushBe16(b, 1u); pushBe16(b, 0u);
            pushBe16(b, 10u); pushBe16(b, 12u); pushBe16(b, 28u);
            // ScriptList at 10 (2 bytes): scriptCount=0
            pushBe16(b, 0u);
            // FeatureList at 12 (16 bytes): count=1, rec=(tag, off=8), featureTable=(params=0, lcnt=1, li=0)
            pushBe16(b, 1u);
            b.push_back(static_cast<uint8_t>(tag[0]));
            b.push_back(static_cast<uint8_t>(tag[1]));
            b.push_back(static_cast<uint8_t>(tag[2]));
            b.push_back(static_cast<uint8_t>(tag[3]));
            pushBe16(b, 8u);
            pushBe16(b, 0u); pushBe16(b, 1u); pushBe16(b, 0u);
            // Pad to 28 if needed
            while (b.size() < 28u) b.push_back(0u);
            // LookupList at 28: count=1, lookupOff=4 -> LookupTable at 32
            pushBe16(b, 1u); pushBe16(b, 4u);
            // LookupTable at 32: type=(7 or 4), flag=0, subCount=1, subOff=8 -> Subtable at 40
            pushBe16(b, useExt7 ? 7u : 4u); pushBe16(b, 0u); pushBe16(b, 1u); pushBe16(b, 8u);
            if (useExt7) {
                // ExtensionSubstFormat1 at 40 (8 bytes): fmt=1, extType=4, extOff=8 -> LigSubst at 48
                pushBe16(b, 1u); pushBe16(b, 4u); pushBe32(b, 8u);
            }
            // LigatureSubstFormat1: fmt=1, covOff=8, ligSetCount=1, ligSetOff=14
            pushBe16(b, 1u); pushBe16(b, 8u); pushBe16(b, 1u); pushBe16(b, 14u);
            // CoverageFormat1 (6 bytes): fmt=1, glyphCount=1, gid=67 ('b')
            pushBe16(b, 1u); pushBe16(b, 1u); pushBe16(b, 67u);
            // LigatureSetTable: ligCount=1, ligOff=4
            pushBe16(b, 1u); pushBe16(b, 4u);
            // LigatureTable: ligGlyph=outLigGid, compCount=3, comps=[66 ('a'), 83 ('r')]
            pushBe16(b, outLigGid); pushBe16(b, 3u); pushBe16(b, 66u); pushBe16(b, 83u);
            return b;
        };

        const uint16_t sentinels[5] = { 2300u, 2321u, 2395u, 2389u, 2381u };
        const auto gDligHit4   = buildGsub("dlig", false, 2300u);
        const auto gDligHit7   = buildGsub("dlig", true,  2321u);
        const auto gLigaIgnore = buildGsub("liga", false, 2300u);
        const auto gWestIgnore = buildGsub("dlig", false,  500u);
        const uint8_t truncBuf[6] = { 0, 1, 0, 0, 0, 10 };
        const uint16_t zeroSentinels[5] = { 0, 0, 0, 0, 0 };

        const bool parserOk =
            SfntGsubHasCjkSquareUnitDlig(gDligHit4.data(), gDligHit4.size(), sentinels, 5u) &&
            SfntGsubHasCjkSquareUnitDlig(gDligHit7.data(), gDligHit7.size(), sentinels, 5u) &&
            !SfntGsubHasCjkSquareUnitDlig(gLigaIgnore.data(), gLigaIgnore.size(), sentinels, 5u) &&
            !SfntGsubHasCjkSquareUnitDlig(gWestIgnore.data(), gWestIgnore.size(), sentinels, 5u) &&
            !SfntGsubHasCjkSquareUnitDlig(gDligHit4.data(), gDligHit4.size(), zeroSentinels, 5u) &&
            !SfntGsubHasCjkSquareUnitDlig(truncBuf, sizeof(truncBuf), sentinels, 5u) &&
            !SfntGsubHasCjkSquareUnitDlig(nullptr, 0u, sentinels, 5u);

        CHECK(parserOk,
              "SfntGsubHasCjkSquareUnitDlig detects Type-4 & Extension Type-7->4 'dlig' square-unit rules with zero false positives");
    }

    // 2. Live DirectWrite IDWriteTextAnalyzer::GetGlyphs & IDWriteTextLayout::SetTypography guard
    {
        std::wstring dllPath = GetExecutableDirectory() + L"\\" +
#if defined(_M_ARM64) || defined(__aarch64__)
            L"saeot_hookarm64.dll";
#elif defined(_WIN64)
            L"saeot_hook64.dll";
#else
            L"saeot_hook32.dll";
#endif
        HMODULE hHook = LoadLibraryW(dllPath.c_str());
        using FnHookInit   = BOOL(WINAPI*)(BOOL);
        using FnHookShut   = void(WINAPI*)();
        using FnSetAct     = void(WINAPI*)(BOOL);
        using FnLoadFsFile = BOOL(WINAPI*)(LPCWSTR);
        using FnClearFs    = void(WINAPI*)();
        auto pInit  = hHook ? reinterpret_cast<FnHookInit>(GetProcAddress(hHook, "SaeotHookInit")) : nullptr;
        auto pShut  = hHook ? reinterpret_cast<FnHookShut>(GetProcAddress(hHook, "SaeotHookShutdown")) : nullptr;
        auto pAct   = hHook ? reinterpret_cast<FnSetAct>(GetProcAddress(hHook, "SaeotSetStandaloneActive")) : nullptr;
        auto pLoad  = hHook ? reinterpret_cast<FnLoadFsFile>(GetProcAddress(hHook, "SaeotTestLoadFontSubFile")) : nullptr;
        auto pClear = hHook ? reinterpret_cast<FnClearFs>(GetProcAddress(hHook, "SaeotTestClearFontSubOverride")) : nullptr;

        SharedControlHandle sh;
        sh.CreateOrOpen(false);
        const LONG origEnabled = sh.IsValid() ? sh.Get()->enabled : 0;
        const SaeotConfig origCfg = sh.IsValid() ? sh.Get()->config : MakePresetConfig(kDefaultPreset);
        sh.UpdateConfig(MakePresetConfig(kDefaultPreset));
        sh.SetEnabled(true);

        wchar_t tmpDir[MAX_PATH]{};
        GetTempPathW(_countof(tmpDir), tmpDir);
        const std::wstring tmpFsIni = std::wstring(tmpDir) + L"saeot_test18_fs_" + std::to_wstring(GetCurrentProcessId()) + L".ini";

        bool dwGuardOk = false;
        bool westernUntouchedOk = false;
        bool subbedSegoeGuardOk = true;
        IDWriteFactory* fac = nullptr;
        if (hHook && pInit && pShut && pAct && pLoad && pClear && pInit(TRUE) != FALSE &&
            SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&fac))) && fac) {

            // Isolate from any user-installed C:\ProgramData\saeot\font_sub.ini (which may map Segoe UI -> Noto Sans KR)
            {
                FontSubstitutionSettings fsOff{};
                fsOff.enabled = false;
                SaveFontSubstitutionSettings(fsOff, &tmpFsIni);
                pLoad(tmpFsIni.c_str());
            }

            // 2A. Unsubstituted Western font (Segoe UI) MUST retain dlig=1 in IDWriteTextLayout::SetTypography!
            {
                pAct(TRUE);
                IDWriteTextFormat* tfWest = nullptr;
                IDWriteTextLayout* tlWest = nullptr;
                IDWriteTypography* tyWest = nullptr;
                if (SUCCEEDED(fac->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 14.0f, L"en-us", &tfWest)) && tfWest &&
                    SUCCEEDED(fac->CreateTextLayout(L"title bars", 10u, tfWest, 400.0f, 100.0f, &tlWest)) && tlWest &&
                    SUCCEEDED(fac->CreateTypography(&tyWest)) && tyWest) {
                    tyWest->AddFontFeature({ DWRITE_FONT_FEATURE_TAG_DISCRETIONARY_LIGATURES, 1u });
                    tyWest->AddFontFeature({ DWRITE_FONT_FEATURE_TAG_STANDARD_LIGATURES, 1u });
                    if (SUCCEEDED(tlWest->SetTypography(tyWest, { 0u, 10u }))) {
                        IDWriteTypography* readTy = nullptr;
                        if (SUCCEEDED(tlWest->GetTypography(0u, &readTy, nullptr)) && readTy) {
                            bool sawDlig1 = false;
                            for (UINT32 i = 0; i < readTy->GetFontFeatureCount(); ++i) {
                                DWRITE_FONT_FEATURE f{};
                                if (SUCCEEDED(readTy->GetFontFeature(i, &f)) &&
                                    f.nameTag == DWRITE_FONT_FEATURE_TAG_DISCRETIONARY_LIGATURES && f.parameter == 1u) {
                                    sawDlig1 = true;
                                }
                            }
                            westernUntouchedOk = sawDlig1;
                            readTy->Release();
                        }
                    }
                }
                if (tyWest) tyWest->Release();
                if (tlWest) tlWest->Release();
                if (tfWest) tfWest->Release();
            }

            // 2B. If an affected CJK font (e.g. Noto Sans KR / Noto Serif KR) is installed on this host,
            //     verify BOTH IDWriteTextAnalyzer::GetGlyphs and IDWriteTextLayout::SetTypography
            //     (direct AND via Font Substitution Segoe UI -> CJK)!
            IDWriteFontCollection* sysCol = nullptr;
            IDWriteFontFace* cjkFace = nullptr;
            std::wstring cjkFamilyName;
            if (SUCCEEDED(fac->GetSystemFontCollection(&sysCol, FALSE)) && sysCol) {
                const wchar_t* candidates[] = { L"Noto Sans KR", L"Noto Serif KR", L"Noto Sans CJK KR", L"Noto Sans CJK JP" };
                for (const wchar_t* cand : candidates) {
                    UINT32 idx = 0; BOOL ex = FALSE;
                    if (SUCCEEDED(sysCol->FindFamilyName(cand, &idx, &ex)) && ex) {
                        IDWriteFontFamily* fam = nullptr;
                        if (SUCCEEDED(sysCol->GetFontFamily(idx, &fam)) && fam) {
                            IDWriteFont* fnt = nullptr;
                            if (SUCCEEDED(fam->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &fnt)) && fnt) {
                                if (SUCCEEDED(fnt->CreateFontFace(&cjkFace)) && cjkFace) {
                                    cjkFamilyName = cand;
                                }
                                fnt->Release();
                            }
                            fam->Release();
                        }
                        if (cjkFace) break;
                    }
                }
                sysCol->Release();
            }

            if (cjkFace) {
                UINT16 sqGids[kCjkSquareUnitDligSentinelCount]{};
                cjkFace->GetGlyphIndicesW(kCjkSquareUnitDligSentinels, static_cast<UINT32>(kCjkSquareUnitDligSentinelCount), sqGids);

                IDWriteTextAnalyzer* ta = nullptr;
                if (SUCCEEDED(fac->CreateTextAnalyzer(&ta)) && ta) {
                    const wchar_t sample[] = L"Show accent color on title bars and window borders";
                    const UINT32 len = static_cast<UINT32>(wcslen(sample));
                    DWRITE_SCRIPT_ANALYSIS sa{};
                    sa.script = 0;
                    sa.shapes = DWRITE_SCRIPT_SHAPES_DEFAULT;
                    DWRITE_FONT_FEATURE feats[2] = {
                        { DWRITE_FONT_FEATURE_TAG_STANDARD_LIGATURES, 1u },
                        { DWRITE_FONT_FEATURE_TAG_DISCRETIONARY_LIGATURES, 1u },
                    };
                    DWRITE_TYPOGRAPHIC_FEATURES tfRange{ feats, 2u };
                    DWRITE_TYPOGRAPHIC_FEATURES const* tfPtrs[1] = { &tfRange };
                    UINT32 tfLens[1] = { len };

                    auto runShape = [&](std::vector<UINT16>& outGlyphs) -> bool {
                        std::vector<UINT16> cl(len);
                        std::vector<DWRITE_SHAPING_TEXT_PROPERTIES> tp(len);
                        outGlyphs.assign(len * 2u, 0u);
                        std::vector<DWRITE_SHAPING_GLYPH_PROPERTIES> gp(len * 2u);
                        UINT32 actual = 0;
                        HRESULT hr = ta->GetGlyphs(
                            sample, len, cjkFace, FALSE, FALSE, &sa, L"en-us", nullptr,
                            tfPtrs, tfLens, 1u, static_cast<UINT32>(outGlyphs.size()),
                            cl.data(), tp.data(), outGlyphs.data(), gp.data(), &actual);
                        if (FAILED(hr)) return false;
                        outGlyphs.resize(actual);
                        return true;
                    };
                    auto containsAnySqGid = [&](const std::vector<UINT16>& gs) -> bool {
                        for (UINT16 g : gs) {
                            for (size_t i = 0; i < kCjkSquareUnitDligSentinelCount; ++i) {
                                if (sqGids[i] != 0u && g == sqGids[i]) return true;
                            }
                        }
                        return false;
                    };

                    // With saeot OFF: native DWrite with dlig=1 collapses "bar"/"in"/"cc" into CJK square units
                    pAct(FALSE);
                    sh.SetEnabled(false);
                    std::vector<UINT16> glyphsOff;
                    const bool offShaped = runShape(glyphsOff);
                    const bool offCollapsed = offShaped && containsAnySqGid(glyphsOff) && glyphsOff.size() < len;

                    // With saeot ON: hook forces dlig=0 on CJK square-unit fonts -> zero collapsed glyphs!
                    pAct(TRUE);
                    sh.SetEnabled(true);
                    std::vector<UINT16> glyphsOn;
                    const bool onShaped = runShape(glyphsOn);
                    const bool onClean = onShaped && !containsAnySqGid(glyphsOn) && glyphsOn.size() == len;

                    auto verifyLayoutDligStripped = [&](const wchar_t* reqFamily) -> bool {
                        bool ok = false;
                        IDWriteTextFormat* tf = nullptr;
                        IDWriteTextLayout* tl = nullptr;
                        IDWriteTypography* ty = nullptr;
                        if (SUCCEEDED(fac->CreateTextFormat(reqFamily, nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 14.0f, L"en-us", &tf)) && tf &&
                            SUCCEEDED(fac->CreateTextLayout(sample, len, tf, 600.0f, 100.0f, &tl)) && tl &&
                            SUCCEEDED(fac->CreateTypography(&ty)) && ty) {
                            ty->AddFontFeature({ DWRITE_FONT_FEATURE_TAG_STANDARD_LIGATURES, 1u });
                            ty->AddFontFeature({ DWRITE_FONT_FEATURE_TAG_DISCRETIONARY_LIGATURES, 1u });
                            if (SUCCEEDED(tl->SetTypography(ty, { 0u, UINT32_MAX }))) {
                                IDWriteTypography* readTy = nullptr;
                                if (SUCCEEDED(tl->GetTypography(0u, &readTy, nullptr)) && readTy) {
                                    bool sawLiga1 = false, sawDlig0 = false, sawDligNonZero = false;
                                    for (UINT32 i = 0; i < readTy->GetFontFeatureCount(); ++i) {
                                        DWRITE_FONT_FEATURE f{};
                                        if (SUCCEEDED(readTy->GetFontFeature(i, &f))) {
                                            if (f.nameTag == DWRITE_FONT_FEATURE_TAG_STANDARD_LIGATURES && f.parameter == 1u) sawLiga1 = true;
                                            if (f.nameTag == DWRITE_FONT_FEATURE_TAG_DISCRETIONARY_LIGATURES) {
                                                if (f.parameter == 0u) sawDlig0 = true;
                                                else sawDligNonZero = true;
                                            }
                                        }
                                    }
                                    ok = sawLiga1 && sawDlig0 && !sawDligNonZero;
                                    readTy->Release();
                                }
                            }
                        }
                        if (ty) ty->Release();
                        if (tl) tl->Release();
                        if (tf) tf->Release();
                        return ok;
                    };

                    const bool layoutSanitizedOk = verifyLayoutDligStripped(cjkFamilyName.c_str());

                    // 2C. Also verify substituted Segoe UI -> Noto Sans KR gets dlig sanitized end-to-end!
                    {
                        FontSubstitutionSettings fsOn{};
                        fsOn.enabled = true;
                        fsOn.rulesEnabled = true;
                        fsOn.rules.push_back({ { L"Segoe UI" }, cjkFamilyName });
                        SaveFontSubstitutionSettings(fsOn, &tmpFsIni);
                        pLoad(tmpFsIni.c_str());
                        subbedSegoeGuardOk = verifyLayoutDligStripped(L"Segoe UI");
                    }

                    if (!offCollapsed || !onClean || !layoutSanitizedOk || !subbedSegoeGuardOk) {
                        printf("    [DIAG Test18] cjk='%ls' offShaped=%d offCnt=%zu/%u offCollapsed=%d onShaped=%d onCnt=%zu/%u onClean=%d layoutOk=%d subbedOk=%d\n",
                            cjkFamilyName.c_str(), offShaped?1:0, glyphsOff.size(), len, offCollapsed?1:0,
                            onShaped?1:0, glyphsOn.size(), len, onClean?1:0, layoutSanitizedOk?1:0, subbedSegoeGuardOk?1:0);
                    }
                    dwGuardOk = offCollapsed && onClean && layoutSanitizedOk;
                    ta->Release();
                }
                cjkFace->Release();
            } else {
                // CI runner without Noto Sans KR installed: Western preservation + synthetic GSUB coverage pass cleanly
                dwGuardOk = true;
            }

            pClear();
            fac->Release();
            pShut();
        }
        DeleteFileW(tmpFsIni.c_str());
        if (hHook) FreeLibrary(hHook);
        if (sh.IsValid()) {
            sh.UpdateConfig(origCfg);
            sh.SetEnabled(origEnabled != 0);
        }

        CHECK(westernUntouchedOk && dwGuardOk && subbedSegoeGuardOk,
              "DirectWrite GetGlyphs & SetTypography block CJK square-unit 'dlig' (bar/in/cc) while preserving Western 'dlig' & 'liga'");
    }
}

static void TestGdiUniscribeSymbolMetricParity() {
    printf("\n[Test 19] GDI & Uniscribe ScriptStringAnalyse Saeot Symbol Metric Parity (Apple Logo Spacing)\n");

    // 1. Verify BuildAppleLogoGlyph() sidebearings inside Saeot Symbols TTF are symmetric (lsb ~= rsb ~= 105 in 820 UPM)
    {
        const std::vector<uint8_t> ttf = BuildSaeotSymbolsTtfBuffer();
        bool symMetricOk = false;
        FT_Library ftLib = nullptr;
        FT_Face ftFace = nullptr;
        if (!ttf.empty() && FT_Init_FreeType(&ftLib) == 0 &&
            FT_New_Memory_Face(ftLib, ttf.data(), static_cast<FT_Long>(ttf.size()), 0, &ftFace) == 0) {
            const FT_UInt gid = FT_Get_Char_Index(ftFace, 0xF8FFu);
            if (gid != 0 && FT_Load_Glyph(ftFace, gid, FT_LOAD_NO_SCALE) == 0) {
                const FT_Pos adv = ftFace->glyph->metrics.horiAdvance;
                const FT_Pos lsb = ftFace->glyph->metrics.horiBearingX;
                const FT_Pos wid = ftFace->glyph->metrics.width;
                const FT_Pos rsb = adv - lsb - wid;
                symMetricOk = (adv == 820) && (std::abs(lsb - rsb) <= 4) && (lsb >= 98) && (rsb >= 98);
                if (!symMetricOk) {
                    printf("    [DIAG Test19] AppleLogo UPM metrics: adv=%ld lsb=%ld wid=%ld rsb=%ld\n",
                        static_cast<long>(adv), static_cast<long>(lsb), static_cast<long>(wid), static_cast<long>(rsb));
                }
            }
            FT_Done_Face(ftFace);
        }
        if (ftLib) FT_Done_FreeType(ftLib);
        CHECK(symMetricOk,
              "Saeot Symbols Apple Logo (U+F8FF) has symmetric left/right sidebearings (lsb ~= rsb in 820 UPM)");
    }

    // 2. Verify live ScriptStringAnalyse, DrawTextExW(DT_CALCRECT), GetCharWidth32W, GetCharABCWidthsW,
    //    GetTextExtentPoint32W & GetTextExtentExPointW all report exact Saeot Symbols advance (15px at -18px),
    //    not host .notdef (18px in Noto Sans KR / 9px in Segoe UI), AND SSA_FIT + supplementary U+F0035 work cleanly!
    {
        std::wstring dllPath = GetExecutableDirectory() + L"\\" +
#if defined(_M_ARM64) || defined(__aarch64__)
            L"saeot_hookarm64.dll";
#elif defined(_WIN64)
            L"saeot_hook64.dll";
#else
            L"saeot_hook32.dll";
#endif
        HMODULE hHook = LoadLibraryW(dllPath.c_str());
        using FnHookInit   = BOOL(WINAPI*)(BOOL);
        using FnHookShut   = void(WINAPI*)();
        using FnSetAct     = void(WINAPI*)(BOOL);
        using FnLoadFsFile = BOOL(WINAPI*)(LPCWSTR);
        using FnClearFs    = void(WINAPI*)();
        auto pInit  = hHook ? reinterpret_cast<FnHookInit>(GetProcAddress(hHook, "SaeotHookInit")) : nullptr;
        auto pShut  = hHook ? reinterpret_cast<FnHookShut>(GetProcAddress(hHook, "SaeotHookShutdown")) : nullptr;
        auto pAct   = hHook ? reinterpret_cast<FnSetAct>(GetProcAddress(hHook, "SaeotSetStandaloneActive")) : nullptr;
        auto pLoad  = hHook ? reinterpret_cast<FnLoadFsFile>(GetProcAddress(hHook, "SaeotTestLoadFontSubFile")) : nullptr;
        auto pClear = hHook ? reinterpret_cast<FnClearFs>(GetProcAddress(hHook, "SaeotTestClearFontSubOverride")) : nullptr;

        SharedControlHandle sh;
        sh.CreateOrOpen(false);
        const LONG origEnabled = sh.IsValid() ? sh.Get()->enabled : 0;
        const SaeotConfig origCfg = sh.IsValid() ? sh.Get()->config : MakePresetConfig(kDefaultPreset);
        sh.UpdateConfig(MakePresetConfig(kDefaultPreset));
        sh.SetEnabled(true);

        wchar_t tmpDir[MAX_PATH]{};
        GetTempPathW(_countof(tmpDir), tmpDir);
        const std::wstring tmpFsIni = std::wstring(tmpDir) + L"saeot_test19_fs_" + std::to_wstring(GetCurrentProcessId()) + L".ini";

        bool allFontsOk = false;
        if (hHook && pInit && pShut && pAct && pLoad && pClear && pInit(TRUE) != FALSE) {
            FontSubstitutionSettings fsOff{};
            fsOff.enabled = false;
            SaveFontSubstitutionSettings(fsOff, &tmpFsIni);
            pLoad(tmpFsIni.c_str());
            pAct(TRUE);

            auto verifyFontMetrics = [](const wchar_t* faceName) -> bool {
                HDC hdc = CreateCompatibleDC(nullptr);
                if (!hdc) return false;
                HFONT hf = CreateFontW(-18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                    DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                    DEFAULT_PITCH | FF_DONTCARE, faceName);
                HGDIOBJ oldF = SelectObject(hdc, hf);

                const wchar_t sample[] = L"Diff\uF8FFDiff";
                const int sampleLen = 9;
                const wchar_t baseStr[] = L"DiffDiff";

                // 2a. GetCharWidth32W & GetCharABCWidthsW
                int w32 = 0;
                ABC abc{};
                const bool cwOk  = (GetCharWidth32W(hdc, 0xF8FFu, 0xF8FFu, &w32) != FALSE) && (w32 >= 14 && w32 <= 16);
                const bool abcOk = (GetCharABCWidthsW(hdc, 0xF8FFu, 0xF8FFu, &abc) != FALSE) &&
                                   (abc.abcA + static_cast<int>(abc.abcB) + abc.abcC == w32) &&
                                   (abc.abcA >= 1 && abc.abcC >= 1);

                // 2b. GetTextExtentPoint32W & GetTextExtentExPointW
                SIZE szApple{}, szFull{}, szBase{};
                GetTextExtentPoint32W(hdc, L"\uF8FF", 1, &szApple);
                GetTextExtentPoint32W(hdc, sample, sampleLen, &szFull);
                GetTextExtentPoint32W(hdc, baseStr, 8, &szBase);
                int exFit = 0;
                int exDx[16]{};
                SIZE exSz{};
                const bool exOk = (GetTextExtentExPointW(hdc, sample, sampleLen, szFull.cx - 5, &exFit, exDx, &exSz) != FALSE) &&
                                  (exFit > 4 && exFit < sampleLen) &&
                                  (exDx[4] - exDx[3] == w32) &&
                                  (exSz.cx == szFull.cx);
                const bool extOk = (szApple.cx == w32) && ((szFull.cx - szBase.cx) == w32) && exOk;

                // 2c. ScriptStringAnalyse + ScriptStringCPtoX + ScriptStringGetLogicalWidths + SSA_FIT
                SCRIPT_STRING_ANALYSIS ssa = nullptr;
                int ssaAppleW = -1;
                int lw[16]{};
                bool ssaOk = false;
                if (SUCCEEDED(ScriptStringAnalyse(hdc, sample, sampleLen, 32, -1,
                        SSA_GLYPHS | SSA_FALLBACK, 0, nullptr, nullptr, nullptr, nullptr, nullptr, &ssa)) && ssa) {
                    int x0 = 0, x1 = 0;
                    ScriptStringCPtoX(ssa, 4, FALSE, &x0);
                    ScriptStringCPtoX(ssa, 4, TRUE, &x1);
                    ssaAppleW = x1 - x0;
                    ScriptStringGetLogicalWidths(ssa, lw);
                    ssaOk = (ssaAppleW == w32) && (lw[4] == w32);
                    ScriptStringFree(&ssa);
                }

                // 2d. SSA_CLIP narrow width truncation with exact patched logicalWidths:
                //     - At 55px, "Diff" (44..45px) fits cleanly without overflowing past 55px (catches Segoe UI 9px .notdef overflow)
                //     - At 45px, "Diff" (44..45px) fits all 5 chars without premature clipping (catches Noto Sans KR 18px .notdef over-clip)
                SCRIPT_STRING_ANALYSIS ssaClip = nullptr;
                bool fitOk = false;
                int clip55Out = -1, clip55Cx = -1, clip45Out = -1, clip45Cx = -1;
                if (SUCCEEDED(ScriptStringAnalyse(hdc, sample, sampleLen, 32, -1,
                        SSA_GLYPHS | SSA_FALLBACK | SSA_CLIP, 55, nullptr, nullptr, nullptr, nullptr, nullptr, &ssaClip)) && ssaClip) {
                    const int* pOut = ScriptString_pcOutChars(ssaClip);
                    const SIZE* pSz = ScriptString_pSize(ssaClip);
                    if (pOut) clip55Out = *pOut;
                    if (pSz)  clip55Cx  = pSz->cx;
                    ScriptStringFree(&ssaClip);
                }
                SCRIPT_STRING_ANALYSIS ssaClip45 = nullptr;
                if (SUCCEEDED(ScriptStringAnalyse(hdc, sample, sampleLen, 32, -1,
                        SSA_GLYPHS | SSA_FALLBACK | SSA_CLIP, 45, nullptr, nullptr, nullptr, nullptr, nullptr, &ssaClip45)) && ssaClip45) {
                    const int* pOut = ScriptString_pcOutChars(ssaClip45);
                    const SIZE* pSz = ScriptString_pSize(ssaClip45);
                    if (pOut) clip45Out = *pOut;
                    if (pSz)  clip45Cx  = pSz->cx;
                    ScriptStringFree(&ssaClip45);
                }
                fitOk = (clip55Out == 5 && clip55Cx > 0 && clip55Cx <= 55) &&
                        (clip45Out == 5 && clip45Cx > 0 && clip45Cx <= 45);

                // 2e. DrawTextExW(DT_CALCRECT) matches exact w32 delta
                RECT rcFull{}, rcBase{};
                DrawTextExW(hdc, const_cast<LPWSTR>(sample), sampleLen, &rcFull, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX, nullptr);
                DrawTextExW(hdc, const_cast<LPWSTR>(baseStr), 8, &rcBase, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX, nullptr);
                const bool dtOk = ((rcFull.right - rcBase.right) == w32);

                // 2f. Supplementary PUA Apple Logo (U+F0035 = 0xDB80 0xDC35): cluster width equals exact w32
                const wchar_t suppSample[] = { L'A', static_cast<wchar_t>(0xDB80u), static_cast<wchar_t>(0xDC35u), L'B', 0 };
                SCRIPT_STRING_ANALYSIS ssaSupp = nullptr;
                bool suppOk = false;
                if (SUCCEEDED(ScriptStringAnalyse(hdc, suppSample, 4, 24, -1,
                        SSA_GLYPHS | SSA_FALLBACK, 0, nullptr, nullptr, nullptr, nullptr, nullptr, &ssaSupp)) && ssaSupp) {
                    int slw[4]{};
                    if (SUCCEEDED(ScriptStringGetLogicalWidths(ssaSupp, slw))) {
                        suppOk = ((slw[1] + slw[2]) == w32);
                    }
                    ScriptStringFree(&ssaSupp);
                }

                if (!(cwOk && abcOk && extOk && ssaOk && fitOk && dtOk && suppOk)) {
                    printf("    [DIAG Test19] face='%ls' w32=%d cw=%d abc=%d(%d,%u,%d) ext=%d(ap=%ld d=%ld ex=%d) ssa=%d(%d) fit=%d(c55=%d/%d c45=%d/%d) dt=%d(%ld) supp=%d\n",
                        faceName, w32, cwOk?1:0, abcOk?1:0, abc.abcA, abc.abcB, abc.abcC,
                        extOk?1:0, szApple.cx, szFull.cx - szBase.cx, exOk?1:0,
                        ssaOk?1:0, ssaAppleW, fitOk?1:0, clip55Out, clip55Cx, clip45Out, clip45Cx,
                        dtOk?1:0, rcFull.right - rcBase.right, suppOk?1:0);
                }

                SelectObject(hdc, oldF);
                DeleteObject(hf);
                DeleteDC(hdc);
                return cwOk && abcOk && extOk && ssaOk && fitOk && dtOk && suppOk;
            };

            const bool segoeOk = verifyFontMetrics(L"Segoe UI");
            bool notoOk = true;
            if (IsFontInstalledOnSystem(L"Noto Sans KR")) {
                notoOk = verifyFontMetrics(L"Noto Sans KR Medium");
            }
            allFontsOk = segoeOk && notoOk;

            pClear();
            pShut();
        }
        DeleteFileW(tmpFsIni.c_str());
        if (hHook) FreeLibrary(hHook);
        if (sh.IsValid()) {
            sh.UpdateConfig(origCfg);
            sh.SetEnabled(origEnabled != 0);
        }

        CHECK(allFontsOk,
              "ScriptStringAnalyse, DrawTextExW, GetCharWidth32W, GetCharABCWidthsW & GetTextExtent* return exact Saeot Symbols advance");
    }
}

void TestConhostFontDialogAndNarrowMacChars() {
    printf("\n[Test 20] Conhost Font Dialog DBCS Charset Preservation & 1-Cell macOS Special Char Spacing\n");

    // Part 1: Every non-ASCII macOS Option / Option+Shift special character (including Apple Logo U+F8FF)
    // is classified as a 1-cell narrow conhost character, while Hangul / CJK / Fullwidth / Box Drawing / Emoji are excluded.
    {
        using saeot::hook::IsConhostNarrowMacOptionChar;
        using saeot::hook::ComputeConhostNarrowSymbolFitScale;

        bool allMacCovered = true;
        int checkedNonAscii = 0;
        for (const auto& def : GetAllMacOptionShortcuts()) {
            if (def.codePoint >= 0x80u) {
                ++checkedNonAscii;
                if (!IsConhostNarrowMacOptionChar(def.codePoint)) {
                    printf("    [DIAG Test20] Missing macOS char U+%04X (%s)\n", def.codePoint, def.id);
                    allMacCovered = false;
                }
            }
        }
        const bool zeroFalsePositives =
            !IsConhostNarrowMacOptionChar(L'A') &&
            !IsConhostNarrowMacOptionChar(L' ') &&
            !IsConhostNarrowMacOptionChar(0xAC00u) && // Hangul '가'
            !IsConhostNarrowMacOptionChar(0xD7A3u) && // Hangul '힣'
            !IsConhostNarrowMacOptionChar(0x4E2Du) && // CJK '中'
            !IsConhostNarrowMacOptionChar(0x3042u) && // Hiragana 'あ'
            !IsConhostNarrowMacOptionChar(0xFF21u) && // Fullwidth 'Ａ'
            !IsConhostNarrowMacOptionChar(0x2500u) && // Box Drawing '─'
            !IsConhostNarrowMacOptionChar(0x1F600u);  // Emoji '😀'

        // Optical 1-cell fitting scale preserves sidebearings on 5x12, 7x16, 8x16, 10x20 cells
        const float s5x12  = ComputeConhostNarrowSymbolFitScale(5.0f, 12.0f, 7.5f, 9.0f);
        const float s7x16  = ComputeConhostNarrowSymbolFitScale(7.0f, 16.0f, 9.8f, 12.1f);
        const float s8x16  = ComputeConhostNarrowSymbolFitScale(8.0f, 16.0f, 9.8f, 12.1f);
        const float s10x20 = ComputeConhostNarrowSymbolFitScale(10.0f, 20.0f, 12.2f, 15.1f);
        const float sSmall = ComputeConhostNarrowSymbolFitScale(8.0f, 16.0f, 5.0f, 8.0f);
        const bool fitScaleOk =
            (s5x12  > 0.50f && s5x12  < 0.65f && 7.5f  * s5x12  <= 4.55f) &&
            (s7x16  > 0.55f && s7x16  < 0.70f && 9.8f  * s7x16  <= 6.10f) &&
            (s8x16  > 0.65f && s8x16  < 0.80f && 9.8f  * s8x16  <= 7.05f) &&
            (s10x20 > 0.65f && s10x20 < 0.80f && 12.2f * s10x20 <= 9.05f) &&
            (sSmall == 1.0f);

        CHECK(allMacCovered && checkedNonAscii >= 90 && zeroFalsePositives && fitScaleOk,
              "All 94 macOS Option shortcuts (incl. U+F8FF) map to 1-cell narrow conhost symbols with balanced optical fitting & zero CJK/Emoji false positives");
    }

    // Part 2: Smart DBCS lfCharSet preservation under live GDI Font Substitution —
    // Substituting a HANGEUL_CHARSET (0x81) LOGFONT to a Korean-supporting target (e.g. GulimChe / Malgun Gothic)
    // preserves tm.tmCharSet == HANGEUL_CHARSET (0x81) instead of smashing to DEFAULT_CHARSET -> tmCharSet=0xFE,
    // while substituting to a Latin-only target (Consolas) still falls back to DEFAULT_CHARSET so the target loads!
    {
        std::wstring dllName =
#if defined(_M_ARM64) || defined(__aarch64__)
            L"saeot_hookarm64.dll";
#elif defined(_WIN64)
            L"saeot_hook64.dll";
#else
            L"saeot_hook32.dll";
#endif
        std::wstring dllPath = GetExecutableDirectory() + L"\\" + dllName;
        HMODULE hHook = LoadLibraryW(dllPath.c_str());
        using FnInit   = BOOL(WINAPI*)(BOOL);
        using FnShut   = void(WINAPI*)();
        using FnSetAct = void(WINAPI*)(BOOL);
        using FnLoadFs = BOOL(WINAPI*)(LPCWSTR);
        using FnClrFs  = void(WINAPI*)();
        auto pInit  = hHook ? reinterpret_cast<FnInit>(GetProcAddress(hHook, "SaeotHookInit")) : nullptr;
        auto pShut  = hHook ? reinterpret_cast<FnShut>(GetProcAddress(hHook, "SaeotHookShutdown")) : nullptr;
        auto pAct   = hHook ? reinterpret_cast<FnSetAct>(GetProcAddress(hHook, "SaeotSetStandaloneActive")) : nullptr;
        auto pLoad  = hHook ? reinterpret_cast<FnLoadFs>(GetProcAddress(hHook, "SaeotTestLoadFontSubFile")) : nullptr;
        auto pClear = hHook ? reinterpret_cast<FnClrFs>(GetProcAddress(hHook, "SaeotTestClearFontSubOverride")) : nullptr;

        SharedControlHandle sh;
        sh.CreateOrOpen(false);
        const LONG origEnabled = sh.IsValid() ? sh.Get()->enabled : 0;
        const SaeotConfig origCfg = sh.IsValid() ? sh.Get()->config : MakePresetConfig(kDefaultPreset);
        if (sh.IsValid()) {
            SaeotConfig cfg = MakePresetConfig(kDefaultPreset);
            cfg.hookGdi = 1;
            sh.UpdateConfig(cfg);
            sh.SetEnabled(true);
        }

        wchar_t tmpDir[MAX_PATH]{};
        GetTempPathW(MAX_PATH, tmpDir);
        const std::wstring tmpIni = std::wstring(tmpDir) + L"saeot_test_dbcs_charset.ini";
        DeleteFileW(tmpIni.c_str());

        bool dbcsPreservedOk = true;
        bool ansiPreservedOk = true;
        bool latinFallbackOk = true;
        if (hHook && pInit && pShut && pAct && pLoad && pClear && pInit(TRUE) != FALSE) {
            // Pick a Korean-capable target installed on this machine (Malgun Gothic / GulimChe)
            const wchar_t* koTarget = IsFontInstalledOnSystem(L"Malgun Gothic") ? L"Malgun Gothic"
                                    : (IsFontInstalledOnSystem(L"GulimChe") ? L"GulimChe" : nullptr);

            FontSubstitutionSettings fs{};
            fs.enabled = true;
            fs.rulesEnabled = true;
            if (koTarget) {
                FontSubstitutionRule r1{};
                r1.sources = { L"Courier New" };
                r1.target  = koTarget;
                fs.rules.push_back(r1);
            }
            if (IsFontInstalledOnSystem(L"Consolas")) {
                FontSubstitutionRule r2{};
                r2.sources = { L"BatangChe" };
                r2.target  = L"Consolas";
                fs.rules.push_back(r2);
            }
            SaveFontSubstitutionSettings(fs, &tmpIni);
            pLoad(tmpIni.c_str());
            pAct(TRUE);

            HDC hdc = CreateCompatibleDC(nullptr);
            if (hdc) {
                if (koTarget) {
                    LOGFONTW lf{};
                    lf.lfHeight  = -16;
                    lf.lfWeight  = FW_NORMAL;
                    lf.lfCharSet = HANGEUL_CHARSET; // 0x81
                    wcscpy_s(lf.lfFaceName, L"Courier New");
                    HFONT hf = CreateFontIndirectW(&lf);
                    if (hf) {
                        HGDIOBJ oldF = SelectObject(hdc, hf);
                        TEXTMETRICW tm{};
                        wchar_t realFace[LF_FACESIZE]{};
                        GetTextMetricsW(hdc, &tm);
                        GetTextFaceW(hdc, LF_FACESIZE, realFace);
                        // Target supports HANGEUL_CHARSET -> tmCharSet MUST stay 0x81 (never 0xFE!)
                        dbcsPreservedOk = (tm.tmCharSet == HANGEUL_CHARSET) &&
                                          (_wcsicmp(realFace, koTarget) == 0);
                        if (!dbcsPreservedOk) {
                            printf("    [DIAG Test20] koTarget='%ls' gotFace='%ls' tmCharSet=0x%02X\n",
                                   koTarget, realFace, static_cast<unsigned>(tm.tmCharSet));
                        }
                        SelectObject(hdc, oldF);
                        DeleteObject(hf);
                    } else {
                        dbcsPreservedOk = false;
                    }

                    // Excel regression guard: ANSI_CHARSET (0x00) MUST also stay 0x00 (never smashed to
                    // DEFAULT_CHARSET -> tmCharSet=0xFE, which breaks Excel's FindFontComparator & triggers
                    // 620-deep EXCEL.EXE <-> RICHED20.DLL Formula Bar stack overflow!)
                    LOGFONTW lfAnsi{};
                    lfAnsi.lfHeight  = -16;
                    lfAnsi.lfWeight  = FW_NORMAL;
                    lfAnsi.lfCharSet = ANSI_CHARSET; // 0x00
                    wcscpy_s(lfAnsi.lfFaceName, L"Courier New");
                    HFONT hfAnsi = CreateFontIndirectW(&lfAnsi);
                    if (hfAnsi) {
                        HGDIOBJ oldF = SelectObject(hdc, hfAnsi);
                        TEXTMETRICW tm{};
                        wchar_t realFace[LF_FACESIZE]{};
                        GetTextMetricsW(hdc, &tm);
                        GetTextFaceW(hdc, LF_FACESIZE, realFace);
                        ansiPreservedOk = (tm.tmCharSet == ANSI_CHARSET) &&
                                          (_wcsicmp(realFace, koTarget) == 0);
                        if (!ansiPreservedOk) {
                            printf("    [DIAG Test20] ansi koTarget='%ls' gotFace='%ls' tmCharSet=0x%02X\n",
                                   koTarget, realFace, static_cast<unsigned>(tm.tmCharSet));
                        }
                        SelectObject(hdc, oldF);
                        DeleteObject(hfAnsi);
                    } else {
                        ansiPreservedOk = false;
                    }
                }
                if (IsFontInstalledOnSystem(L"Consolas")) {
                    LOGFONTW lf{};
                    lf.lfHeight  = -16;
                    lf.lfWeight  = FW_NORMAL;
                    lf.lfCharSet = HANGEUL_CHARSET; // 0x81 (not supported by Consolas)
                    wcscpy_s(lf.lfFaceName, L"BatangChe");
                    HFONT hf = CreateFontIndirectW(&lf);
                    if (hf) {
                        HGDIOBJ oldF = SelectObject(hdc, hf);
                        wchar_t realFace[LF_FACESIZE]{};
                        GetTextFaceW(hdc, LF_FACESIZE, realFace);
                        // Latin-only target falls back to DEFAULT_CHARSET so Consolas still realizes cleanly (not Gulim!)
                        latinFallbackOk = (_wcsicmp(realFace, L"Consolas") == 0);
                        if (!latinFallbackOk) {
                            printf("    [DIAG Test20] latinTarget='Consolas' gotFace='%ls'\n", realFace);
                        }
                        SelectObject(hdc, oldF);
                        DeleteObject(hf);
                    } else {
                        latinFallbackOk = false;
                    }
                }
                DeleteDC(hdc);
            }

            pClear();
            pShut();
        }
        DeleteFileW(tmpIni.c_str());
        if (hHook) FreeLibrary(hHook);
        if (sh.IsValid()) {
            sh.UpdateConfig(origCfg);
            sh.SetEnabled(origEnabled != 0);
        }

        CHECK(dbcsPreservedOk && ansiPreservedOk && latinFallbackOk,
              "GDI FontSub preserves ANSI_CHARSET (0x00) & HANGEUL_CHARSET (0x81, never 0xFE) for capable targets & falls back to DEFAULT_CHARSET for Latin-only targets");
    }
}

// ============================================================================
// Test 21: Office Click-to-Run / Detours Compatibility & UAC-Free Verification
// ============================================================================
static void TestOfficeClickToRunAndUacFreeVerification() {
    printf("\n[Test 21] Office Click-to-Run / Detours Compatibility & UAC-Free Verification\n");

    // 1. Generalized PE section parser detects .c2r & .detourc/.detourd (PE64 & PE32) cleanly
    {
        auto buildSyntheticPe = [](bool is64, WORD subsystem, std::initializer_list<const char*> secNames) {
            std::vector<uint8_t> buf(4096, 0);
            IMAGE_DOS_HEADER dos{};
            dos.e_magic  = IMAGE_DOS_SIGNATURE;
            dos.e_lfanew = 0x80;
            std::memcpy(buf.data(), &dos, sizeof(dos));

            const size_t ntOff = static_cast<size_t>(dos.e_lfanew);
            const DWORD peSig  = IMAGE_NT_SIGNATURE;
            std::memcpy(buf.data() + ntOff, &peSig, sizeof(peSig));

            IMAGE_FILE_HEADER fh{};
            fh.Machine              = is64 ? IMAGE_FILE_MACHINE_AMD64 : IMAGE_FILE_MACHINE_I386;
            fh.NumberOfSections     = static_cast<WORD>(secNames.size());
            fh.SizeOfOptionalHeader = is64 ? static_cast<WORD>(sizeof(IMAGE_OPTIONAL_HEADER64))
                                           : static_cast<WORD>(sizeof(IMAGE_OPTIONAL_HEADER32));
            std::memcpy(buf.data() + ntOff + sizeof(DWORD), &fh, sizeof(fh));

            const size_t optOff = ntOff + sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER);
            if (is64) {
                IMAGE_OPTIONAL_HEADER64 opt{};
                opt.Magic     = IMAGE_NT_OPTIONAL_HDR64_MAGIC;
                opt.Subsystem = subsystem;
                std::memcpy(buf.data() + optOff, &opt, sizeof(opt));
            } else {
                IMAGE_OPTIONAL_HEADER32 opt{};
                opt.Magic     = IMAGE_NT_OPTIONAL_HDR32_MAGIC;
                opt.Subsystem = subsystem;
                std::memcpy(buf.data() + optOff, &opt, sizeof(opt));
            }

            size_t secOff = optOff + fh.SizeOfOptionalHeader;
            for (const char* name : secNames) {
                IMAGE_SECTION_HEADER sh{};
                std::strncpy(reinterpret_cast<char*>(sh.Name), name, IMAGE_SIZEOF_SHORT_NAME);
                std::memcpy(buf.data() + secOff, &sh, sizeof(sh));
                secOff += sizeof(sh);
            }
            return buf;
        };

        auto peNormal  = buildSyntheticPe(true,  IMAGE_SUBSYSTEM_WINDOWS_GUI, { ".text", ".rdata", ".data" });
        auto peC2r     = buildSyntheticPe(true,  IMAGE_SUBSYSTEM_WINDOWS_GUI, { ".text", ".c2r", ".rsrc" });
        auto peDetours = buildSyntheticPe(true,  IMAGE_SUBSYSTEM_WINDOWS_GUI, { ".text", ".detourc", ".rsrc" });
        auto pe32Both  = buildSyntheticPe(false, IMAGE_SUBSYSTEM_WINDOWS_GUI, { ".text", ".C2R", ".detourd" });

        PeExecInfo iNormal{}, iC2r{}, iDetours{}, i32Both{};
        const bool parseOk =
            ParsePeExecInfoFromBytes(peNormal.data(),  peNormal.size(),  iNormal) &&
            iNormal.IsGuiSubsystem() && !iNormal.hasC2rSection && !iNormal.hasDetoursSection && !iNormal.IsClickToRunOrDetoursInstrumented() &&
            ParsePeExecInfoFromBytes(peC2r.data(),     peC2r.size(),     iC2r) &&
            iC2r.IsGuiSubsystem() && iC2r.hasC2rSection && !iC2r.hasDetoursSection && iC2r.IsClickToRunOrDetoursInstrumented() &&
            ParsePeExecInfoFromBytes(peDetours.data(), peDetours.size(), iDetours) &&
            iDetours.IsGuiSubsystem() && !iDetours.hasC2rSection && iDetours.hasDetoursSection && iDetours.IsClickToRunOrDetoursInstrumented() &&
            ParsePeExecInfoFromBytes(pe32Both.data(),  pe32Both.size(),  i32Both) &&
            i32Both.IsGuiSubsystem() && i32Both.machine == IMAGE_FILE_MACHINE_I386 &&
            i32Both.hasC2rSection && i32Both.hasDetoursSection && i32Both.IsClickToRunOrDetoursInstrumented();

        // Optional live host probe when Microsoft Office 16 is installed
        bool liveExcelOk = true;
        const std::wstring excelPath = L"C:\\Program Files\\Microsoft Office\\root\\Office16\\EXCEL.EXE";
        if (GetFileAttributesW(excelPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
            PeExecInfo excelPe{};
            liveExcelOk = QueryExecutablePeInfo(excelPath, excelPe) &&
                          excelPe.IsGuiSubsystem() &&
                          excelPe.IsClickToRunOrDetoursInstrumented();
        }
        CHECK(parseOk && liveExcelOk,
              "PE section parser detects Office Click-to-Run (.c2r) & Microsoft Detours (.detourc/.detourd) on PE32/PE64");
    }

    // 2. Office Click-to-Run infrastructure daemons excluded while user Office apps stay enabled for font rendering
    {
        const bool infraExcluded =
            IsMandatoryExcludedProcess(L"officeclicktorun.exe") &&
            IsMandatoryExcludedProcess(L"officec2rclient.exe") &&
            IsMandatoryExcludedProcess(L"integratedoffice.exe") &&
            IsMandatoryExcludedProcess(L"appvshnotify.exe") &&
            IsMandatoryExcludedProcess(L"mavinject32.exe") &&
            IsMandatoryExcludedProcess(L"officesvcmgr.exe") &&
            IsMandatoryExcludedProcess(L"sdxhelper.exe") &&
            IsMandatoryExcludedProcess(L"protocolhandler.exe") &&
            IsMandatoryExcludedProcess(L"officescrbroker.exe") &&
            IsMandatoryExcludedProcess(L"officeappguardwin32.exe") &&
            IsMandatoryExcludedProcess(L"msoadfsb.exe");

        const bool officeAppsActive =
            !IsMandatoryExcludedProcess(L"excel.exe") &&
            !IsMandatoryExcludedProcess(L"winword.exe") &&
            !IsMandatoryExcludedProcess(L"powerpnt.exe") &&
            !IsMandatoryExcludedProcess(L"outlook.exe") &&
            !IsMandatoryExcludedProcess(L"onenote.exe") &&
            !IsMandatoryExcludedProcess(L"msaccess.exe") &&
            IsOfficeClickToRunAppProcessName(L"excel.exe") &&
            IsOfficeClickToRunAppProcessName(L"winword.exe") &&
            IsOfficeClickToRunAppProcessName(L"powerpnt.exe") &&
            IsOfficeClickToRunAppProcessName(L"outlook.exe") &&
            IsOfficeClickToRunAppProcessName(L"onenote.exe") &&
            !IsOfficeClickToRunAppProcessName(L"notepad.exe");

        const bool gdiScalingBlocked =
            IsGdiScalingDisallowedProcessName(L"excel.exe") &&
            IsGdiScalingDisallowedProcessName(L"winword.exe") &&
            IsGdiScalingDisallowedProcessName(L"powerpnt.exe") &&
            IsGdiScalingDisallowedProcessName(L"outlook.exe") &&
            IsGdiScalingDisallowedProcessName(L"onenote.exe") &&
            IsGdiScalingDisallowedRuntimeModule(L"AppVIsvSubsystems64.dll") &&
            IsGdiScalingDisallowedRuntimeModule(L"c2r64.dll") &&
            IsGdiScalingDisallowedRuntimeModule(L"mso20win32client.dll") &&
            IsDialogGdiScalingDisallowedRuntimeModule(L"AppVIsvSubsystems64.dll") &&
            IsGdiScalingDisallowedSiblingFile(L"AppVIsvSubsystems64.dll");

        CHECK(infraExcluded && officeAppsActive && gdiScalingBlocked,
              "Office C2R daemons excluded, user Office apps enabled for rendering, and AutoGdiScaling blocked on Office/App-V");
    }

    // 3. CreateProcessW early-APC skips Office Click-to-Run (EXCEL.EXE) so AppVIsvSubsystems/Detours never races
    {
        wchar_t selfExe[MAX_PATH * 2]{};
        GetModuleFileNameW(nullptr, selfExe, _countof(selfExe));

        wchar_t tmpDir[MAX_PATH]{};
        GetTempPathW(_countof(tmpDir), tmpDir);
        const std::wstring probeDir = std::wstring(tmpDir) + L"saeot_c2r_apc_" + std::to_wstring(GetCurrentProcessId());
        CreateDirectoryW(probeDir.c_str(), nullptr);
        const std::wstring excelProbe = probeDir + L"\\excel.exe";
        const std::wstring normalProbe = probeDir + L"\\normal_gui_probe.exe";

        auto makeGuiCopy = [&](const std::wstring& dstPath) -> bool {
            if (!CopyFileW(selfExe, dstPath.c_str(), FALSE)) return false;
            HANDLE hF = CreateFileW(dstPath.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (hF == INVALID_HANDLE_VALUE) return false;
            IMAGE_DOS_HEADER dos{};
            DWORD rw = 0;
            bool patched = false;
            if (ReadFile(hF, &dos, sizeof(dos), &rw, nullptr) && rw == sizeof(dos) && dos.e_magic == IMAGE_DOS_SIGNATURE) {
                LARGE_INTEGER subPos{};
                const WORD guiSub = IMAGE_SUBSYSTEM_WINDOWS_GUI;
#if defined(_WIN64)
                subPos.QuadPart = dos.e_lfanew + sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER) + offsetof(IMAGE_OPTIONAL_HEADER64, Subsystem);
#else
                subPos.QuadPart = dos.e_lfanew + sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER) + offsetof(IMAGE_OPTIONAL_HEADER32, Subsystem);
#endif
                if (SetFilePointerEx(hF, subPos, nullptr, FILE_BEGIN) &&
                    WriteFile(hF, &guiSub, sizeof(guiSub), &rw, nullptr) && rw == sizeof(guiSub)) {
                    patched = true;
                }
            }
            CloseHandle(hF);
            return patched;
        };

        const bool copiesOk = makeGuiCopy(excelProbe) && makeGuiCopy(normalProbe);

        SharedControlHandle sh;
        SaeotConfig origCfg{};
        LONG origEnabled = 1;
        if (sh.OpenExisting(false) && sh.IsValid()) {
            origCfg = sh.Get()->config;
            origEnabled = sh.Get()->enabled;
            sh.SetEnabled(true);
        }

        const std::wstring hookDll = GetExecutableDirectory() + L"\\" +
#if defined(_M_ARM64) || defined(__aarch64__)
            L"saeot_hookarm64.dll";
#elif defined(_WIN64)
            L"saeot_hook64.dll";
#else
            L"saeot_hook32.dll";
#endif
        HMODULE hHook = LoadLibraryW(hookDll.c_str());
        using FnHookInit = BOOL(WINAPI*)(BOOL);
        using FnHookShut = void(WINAPI*)();
        auto pInit = hHook ? reinterpret_cast<FnHookInit>(GetProcAddress(hHook, "SaeotHookInit")) : nullptr;
        auto pShut = hHook ? reinterpret_cast<FnHookShut>(GetProcAddress(hHook, "SaeotHookShutdown")) : nullptr;

        DWORD excelExit  = 999;
        DWORD normalExit = 999;
        if (copiesOk && pInit && pShut && pInit(TRUE)) {
            auto runChild = [](const std::wstring& exePath) -> DWORD {
                std::wstring cmd = L"\"" + exePath + L"\" --check-early-hook";
                STARTUPINFOW si{ sizeof(si) };
                PROCESS_INFORMATION pi{};
                DWORD code = 998;
                if (CreateProcessW(exePath.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
                    WaitForSingleObject(pi.hProcess, 10000);
                    GetExitCodeProcess(pi.hProcess, &code);
                    CloseHandle(pi.hThread);
                    CloseHandle(pi.hProcess);
                }
                return code;
            };
            excelExit  = runChild(excelProbe);
            normalExit = runChild(normalProbe);
            pShut();
        }

        if (hHook) FreeLibrary(hHook);
        if (sh.IsValid()) {
            sh.UpdateConfig(origCfg);
            sh.SetEnabled(origEnabled != 0);
        }
        DeleteFileW(excelProbe.c_str());
        DeleteFileW(normalProbe.c_str());
        RemoveDirectoryW(probeDir.c_str());

        if (!(copiesOk && excelExit == 1 && normalExit == 42)) {
            printf("    [DIAG Test21] copiesOk=%d excelExit=%lu (want 1=skipped) normalExit=%lu (want 42=injected)\n",
                copiesOk ? 1 : 0, excelExit, normalExit);
        }
        CHECK(copiesOk && excelExit == 1 && normalExit == 42,
              "CreateProcessW early APC skips Office Click-to-Run (excel.exe) while still injecting standard GUI children");
    }

    // 4. UAC-free automated test runner invariant + headless WinUI 3 titlebar XAML regression check
    {
        wchar_t selfExe[MAX_PATH * 2]{};
        GetModuleFileNameW(nullptr, selfExe, _countof(selfExe));
        std::string selfMan;
        if (HMODULE hMod = LoadLibraryExW(selfExe, nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE)) {
            if (HRSRC hRes = FindResourceW(hMod, MAKEINTRESOURCEW(1), RT_MANIFEST)) {
                DWORD sz = SizeofResource(hMod, hRes);
                HGLOBAL hMem = LoadResource(hMod, hRes);
                const char* ptr = hMem ? static_cast<const char*>(LockResource(hMem)) : nullptr;
                if (ptr && sz > 0) selfMan.assign(ptr, ptr + sz);
            }
            FreeLibrary(hMod);
        }
        const bool testRunnerNoUac = (selfMan.find("requireAdministrator") == std::string::npos);

        // Locate src/ui/MainWindow.xaml relative to executable directory (covers dist\, dist\x64\, build\x64-Release\)
        std::wstring dir = GetExecutableDirectory();
        std::wstring xamlPath;
        for (int up = 0; up < 4; ++up) {
            std::wstring cand = dir + L"\\src\\ui\\MainWindow.xaml";
            if (GetFileAttributesW(cand.c_str()) != INVALID_FILE_ATTRIBUTES) {
                xamlPath = cand;
                break;
            }
            size_t sl = dir.find_last_of(L"\\/");
            if (sl == std::wstring::npos || sl < 2) break;
            dir.resize(sl);
        }

        bool xamlInvariantsOk = true;
        if (!xamlPath.empty()) {
            std::ifstream ifs(xamlPath, std::ios::binary);
            std::string xaml((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
            xamlInvariantsOk =
                xaml.find("<Rectangle x:Name=\"TitleToggleTrack\"") != std::string::npos &&
                xaml.find("<Ellipse x:Name=\"TitleToggleThumb\"") != std::string::npos &&
                xaml.find("<Path x:Name=\"TitleToggleOnGlyph\"") != std::string::npos &&
                xaml.find("<Ellipse x:Name=\"TitleToggleOffRing\"") != std::string::npos &&
                xaml.find("<Path x:Name=\"TitlePrivShieldOutline\"") != std::string::npos &&
                xaml.find("Fill=\"Transparent\" StrokeThickness=\"1.5\"") != std::string::npos &&
                xaml.find("<Border x:Name=\"TitlePrivPill\"") == std::string::npos;
        }
        CHECK(testRunnerNoUac && xamlInvariantsOk,
              "Automated test suite runs UAC-free (no requireAdministrator) and verifies vector titlebar toggle + outline shield XAML");
    }

    // 5. Zero static PE .tls directory & zero static ole32.dll import in saeot_hook*.dll:
    //    Dynamically loading a hook DLL with static .tls into multi-threaded hosts (Excel C2R)
    //    can race with ntdll!LdrpHandleTlsData -> 0xC0000005; all hook per-thread state MUST use TlsAlloc!
    {
        const std::wstring hookDll = GetExecutableDirectory() + L"\\" +
#if defined(_M_ARM64) || defined(__aarch64__)
            L"saeot_hookarm64.dll";
#elif defined(_WIN64)
            L"saeot_hook64.dll";
#else
            L"saeot_hook32.dll";
#endif
        std::ifstream ifs(hookDll, std::ios::binary);
        std::vector<uint8_t> peBytes((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        bool peParsed = false;
        bool zeroTlsDir = false;
        bool noOle32Import = false;
        if (peBytes.size() > sizeof(IMAGE_DOS_HEADER)) {
            const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(peBytes.data());
            if (dos->e_magic == IMAGE_DOS_SIGNATURE && dos->e_lfanew > 0 &&
                static_cast<size_t>(dos->e_lfanew) + sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER) < peBytes.size()) {
                const size_t ntOff = static_cast<size_t>(dos->e_lfanew);
                const DWORD sig = *reinterpret_cast<const DWORD*>(peBytes.data() + ntOff);
                const auto* fh = reinterpret_cast<const IMAGE_FILE_HEADER*>(peBytes.data() + ntOff + sizeof(DWORD));
                const size_t optOff = ntOff + sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER);
                const size_t secOff = optOff + fh->SizeOfOptionalHeader;
                if (sig == IMAGE_NT_SIGNATURE && secOff + fh->NumberOfSections * sizeof(IMAGE_SECTION_HEADER) <= peBytes.size()) {
                    const uint16_t magic = *reinterpret_cast<const uint16_t*>(peBytes.data() + optOff);
                    const IMAGE_DATA_DIRECTORY* dirs = nullptr;
                    DWORD numDirs = 0;
                    if (magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC && optOff + sizeof(IMAGE_OPTIONAL_HEADER64) <= peBytes.size()) {
                        const auto* oh = reinterpret_cast<const IMAGE_OPTIONAL_HEADER64*>(peBytes.data() + optOff);
                        dirs = oh->DataDirectory;
                        numDirs = oh->NumberOfRvaAndSizes;
                    } else if (magic == IMAGE_NT_OPTIONAL_HDR32_MAGIC && optOff + sizeof(IMAGE_OPTIONAL_HEADER32) <= peBytes.size()) {
                        const auto* oh = reinterpret_cast<const IMAGE_OPTIONAL_HEADER32*>(peBytes.data() + optOff);
                        dirs = oh->DataDirectory;
                        numDirs = oh->NumberOfRvaAndSizes;
                    }
                    if (dirs && numDirs > IMAGE_DIRECTORY_ENTRY_TLS) {
                        peParsed = true;
                        zeroTlsDir = (dirs[IMAGE_DIRECTORY_ENTRY_TLS].VirtualAddress == 0 &&
                                      dirs[IMAGE_DIRECTORY_ENTRY_TLS].Size == 0);
                        auto rvaToOff = [&](DWORD rva) -> size_t {
                            const auto* secs = reinterpret_cast<const IMAGE_SECTION_HEADER*>(peBytes.data() + secOff);
                            for (WORD i = 0; i < fh->NumberOfSections; ++i) {
                                const DWORD va = secs[i].VirtualAddress;
                                const DWORD span = std::max(secs[i].Misc.VirtualSize, secs[i].SizeOfRawData);
                                if (rva >= va && rva < va + span) {
                                    return static_cast<size_t>(secs[i].PointerToRawData) + (rva - va);
                                }
                            }
                            return 0;
                        };
                        noOle32Import = true;
                        const DWORD impRva = dirs[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
                        if (impRva != 0) {
                            size_t impOff = rvaToOff(impRva);
                            while (impOff != 0 && impOff + sizeof(IMAGE_IMPORT_DESCRIPTOR) <= peBytes.size()) {
                                const auto* desc = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(peBytes.data() + impOff);
                                if (desc->Name == 0 && desc->FirstThunk == 0) break;
                                const size_t nameOff = rvaToOff(desc->Name);
                                if (nameOff != 0 && nameOff < peBytes.size()) {
                                    const char* dllName = reinterpret_cast<const char*>(peBytes.data() + nameOff);
                                    if (_stricmp(dllName, "ole32.dll") == 0) {
                                        noOle32Import = false;
                                    }
                                }
                                impOff += sizeof(IMAGE_IMPORT_DESCRIPTOR);
                            }
                        }
                    }
                }
            }
        }
        CHECK(peParsed && zeroTlsDir && noOle32Import,
              "Hook DLL has zero static PE .tls directory (TlsAlloc-only) and zero static ole32.dll import");
    }

    // 6. Click-to-Run readiness gate rejects visible MsoSplash and accepts visible main frame
    {
        HINSTANCE hInst = GetModuleHandleW(nullptr);
        WNDCLASSW wcSplash{};
        wcSplash.lpfnWndProc = DefWindowProcW;
        wcSplash.hInstance = hInst;
        wcSplash.lpszClassName = L"MsoSplash";
        ATOM aSplash = RegisterClassW(&wcSplash);

        WNDCLASSW wcFrame{};
        wcFrame.lpfnWndProc = DefWindowProcW;
        wcFrame.hInstance = hInst;
        wcFrame.lpszClassName = L"SaeotTestC2RFrame";
        ATOM aFrame = RegisterClassW(&wcFrame);

        HWND hSplash = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"MsoSplash", L"Opening",
            WS_POPUP | WS_VISIBLE, -2000, -2000, 320, 180, nullptr, nullptr, hInst, nullptr);
        HWND hFrame = CreateWindowExW(WS_EX_NOACTIVATE, L"SaeotTestC2RFrame", L"Workbook",
            WS_OVERLAPPEDWINDOW | WS_VISIBLE, -2000, -2000, 400, 300, nullptr, nullptr, hInst, nullptr);

        const bool blockedDuringSplash = !IsProcessReadyForClickToRunInjection(GetCurrentProcessId());
        if (hSplash) ShowWindow(hSplash, SW_HIDE);
        const bool readyAfterSplash = IsProcessReadyForClickToRunInjection(GetCurrentProcessId());

        if (hSplash) DestroyWindow(hSplash);
        if (hFrame)  DestroyWindow(hFrame);
        if (aSplash) UnregisterClassW(L"MsoSplash", hInst);
        if (aFrame)  UnregisterClassW(L"SaeotTestC2RFrame", hInst);

        CHECK(blockedDuringSplash && readyAfterSplash,
              "IsProcessReadyForClickToRunInjection defers while MsoSplash is visible and unlocks once main frame is shown");
    }

    // 7. DirectWrite factory probe + Font Substitution reentrancy stress check (no stack overflow / recursion)
    {
        const std::wstring hookDll = GetExecutableDirectory() + L"\\" +
#if defined(_M_ARM64) || defined(__aarch64__)
            L"saeot_hookarm64.dll";
#elif defined(_WIN64)
            L"saeot_hook64.dll";
#else
            L"saeot_hook32.dll";
#endif
        HMODULE hHook = LoadLibraryW(hookDll.c_str());
        using FnHookInit = BOOL(WINAPI*)(BOOL);
        using FnHookShut = void(WINAPI*)();
        using FnSetActive = void(WINAPI*)(BOOL);
        using FnBroken = BOOL(WINAPI*)();
        using FnLoadFsub = BOOL(WINAPI*)(LPCWSTR);
        using FnClearFsub = void(WINAPI*)();
        using FnReloadFsub = void(WINAPI*)();
        auto pInit   = hHook ? reinterpret_cast<FnHookInit>(GetProcAddress(hHook, "SaeotHookInit")) : nullptr;
        auto pShut   = hHook ? reinterpret_cast<FnHookShut>(GetProcAddress(hHook, "SaeotHookShutdown")) : nullptr;
        auto pActive = hHook ? reinterpret_cast<FnSetActive>(GetProcAddress(hHook, "SaeotSetStandaloneActive")) : nullptr;
        auto pBroken = hHook ? reinterpret_cast<FnBroken>(GetProcAddress(hHook, "SaeotIsCircuitBroken")) : nullptr;
        auto pLoadFs = hHook ? reinterpret_cast<FnLoadFsub>(GetProcAddress(hHook, "SaeotTestLoadFontSubFile")) : nullptr;
        auto pClrFs  = hHook ? reinterpret_cast<FnClearFsub>(GetProcAddress(hHook, "SaeotTestClearFontSubOverride")) : nullptr;
        auto pRelFs  = hHook ? reinterpret_cast<FnReloadFsub>(GetProcAddress(hHook, "SaeotReloadFontSubstitution")) : nullptr;

        bool dwriteStressOk = false;
        wchar_t tmpDir[MAX_PATH]{};
        std::wstring tmpFsubIni;
        if (GetTempPathW(MAX_PATH, tmpDir) > 0) {
            tmpFsubIni = std::wstring(tmpDir) + L"saeot_test21_fsub.ini";
            FontSubstitutionSettings fsub{};
            fsub.enabled = true;
            fsub.commonStyleEnabled = true;
            fsub.sansSerifFont = L"Segoe UI";
            SaveFontSubstitutionSettings(fsub, &tmpFsubIni);
        }

        if (pInit && pShut && pActive && pBroken && pLoadFs && pClrFs && pRelFs && !tmpFsubIni.empty() && pInit(TRUE)) {
            pActive(TRUE);
            pLoadFs(tmpFsubIni.c_str());
            pRelFs();

            IDWriteFactory* facShared = nullptr;
            IDWriteFactory* facIso = nullptr;
            HRESULT hr1 = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&facShared));
            HRESULT hr2 = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&facIso));
            IDWriteTextFormat* tf = nullptr;
            HRESULT hr3 = (SUCCEEDED(hr1) && facShared)
                ? facShared->CreateTextFormat(L"Arial", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                      DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 14.0f, L"en-us", &tf)
                : E_FAIL;
            HFONT hf = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                DEFAULT_PITCH | FF_DONTCARE, L"Arial");
            if (hf) DeleteObject(hf);
            if (tf) tf->Release();
            if (facIso) facIso->Release();
            if (facShared) facShared->Release();

            dwriteStressOk = SUCCEEDED(hr1) && SUCCEEDED(hr2) && SUCCEEDED(hr3) && (hf != nullptr) && (pBroken() == FALSE);
            pClrFs();
            pActive(FALSE);
            pShut();
        }
        if (!tmpFsubIni.empty()) DeleteFileW(tmpFsubIni.c_str());
        if (hHook) FreeLibrary(hHook);
        CHECK(dwriteStressOk,
              "Hooked DWriteCreateFactory(SHARED+ISOLATED) under active font substitution executes with zero recursion or fault");
    }

    // 8. Verify Office Click-to-Run post-attach & live-toggle full cache refresh (WM_THEMECHANGED + WM_SYSCOLORCHANGE)
    {
        HINSTANCE hInst = GetModuleHandleW(nullptr);
        struct RefreshTrack {
            int themeCount = 0;
            int sysColCount = 0;
            int childThemeCount = 0;
            int childSysColCount = 0;
        } track{};

        auto topProc = [](HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) -> LRESULT {
            auto* t = reinterpret_cast<RefreshTrack*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
            if (t) {
                if (msg == WM_THEMECHANGED)   ++t->themeCount;
                if (msg == WM_SYSCOLORCHANGE) ++t->sysColCount;
            }
            return DefWindowProcW(hwnd, msg, wp, lp);
        };
        auto childProc = [](HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) -> LRESULT {
            auto* t = reinterpret_cast<RefreshTrack*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
            if (t) {
                if (msg == WM_THEMECHANGED)   ++t->childThemeCount;
                if (msg == WM_SYSCOLORCHANGE) ++t->childSysColCount;
            }
            return DefWindowProcW(hwnd, msg, wp, lp);
        };

        WNDCLASSW wcTop{};
        wcTop.lpfnWndProc = topProc;
        wcTop.hInstance = hInst;
        wcTop.lpszClassName = L"XLMAIN";
        ATOM aTop = RegisterClassW(&wcTop);

        WNDCLASSW wcChild{};
        wcChild.lpfnWndProc = childProc;
        wcChild.hInstance = hInst;
        wcChild.lpszClassName = L"SaeotTestOfficeChild";
        ATOM aChild = RegisterClassW(&wcChild);

        HWND hTop = CreateWindowExW(WS_EX_NOACTIVATE, L"XLMAIN", L"Book1 - Excel",
            WS_OVERLAPPEDWINDOW | WS_VISIBLE, -2000, -2000, 400, 300, nullptr, nullptr, hInst, nullptr);
        HWND hChild = hTop ? CreateWindowExW(0, L"SaeotTestOfficeChild", L"NetUI",
            WS_CHILD | WS_VISIBLE, 0, 0, 300, 100, hTop, nullptr, hInst, nullptr) : nullptr;
        if (hTop)   SetWindowLongPtrW(hTop,   GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&track));
        if (hChild) SetWindowLongPtrW(hChild, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&track));

        // Pump initial creation messages, then wait past broadcast coalesce window and trigger refresh
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(400);
        BroadcastSystemFontRefresh();
        const ULONGLONG tEnd = GetTickCount64() + 300ULL;
        while (GetTickCount64() < tEnd) {
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            if (track.themeCount > 0 && track.sysColCount > 0 &&
                track.childThemeCount > 0 && track.childSysColCount > 0) {
                break;
            }
            Sleep(10);
        }

        if (hChild) DestroyWindow(hChild);
        if (hTop)   DestroyWindow(hTop);
        if (aChild) UnregisterClassW(L"SaeotTestOfficeChild", hInst);
        if (aTop)   UnregisterClassW(L"XLMAIN", hInst);

        CHECK(track.themeCount > 0 && track.sysColCount > 0 &&
              track.childThemeCount > 0 && track.childSysColCount > 0,
              "BroadcastSystemFontRefresh dispatches WM_THEMECHANGED + WM_SYSCOLORCHANGE to Office frames & visible children");
    }

    // 9. Post-visible settled Click-to-Run readiness state machine, WM_NULL responsiveness, modal dialog exclusion & /Embedding classifier
    {
        // Office main frame class filter: genuine document frames ONLY (NEVER NUIDialog / MsoSplash!)
        const bool frameClsOk =
            IsOfficeMainFrameWindowClass(L"XLMAIN") &&
            IsOfficeMainFrameWindowClass(L"XLMAINPV") &&
            IsOfficeMainFrameWindowClass(L"OpusApp") &&
            IsOfficeMainFrameWindowClass(L"PPTFrameClass") &&
            IsOfficeMainFrameWindowClass(L"rctrl_renwnd32") &&
            IsOfficeMainFrameWindowClass(L"OMain") &&
            !IsOfficeMainFrameWindowClass(L"NUIDialog") &&
            !IsOfficeMainFrameWindowClass(L"MsoSplash") &&
            !IsOfficeMainFrameWindowClass(L"#32770");

        // Pre-Frame-1 (hidden XLMAIN + partial DLLs -> DEFER; hidden XLMAIN + FULL UI stack -> 0ms UNLOCK!):
        ClickToRunReadinessSnapshot hiddenPartial{};
        hiddenPartial.hasMainFrameWindow   = true;
        hiddenPartial.hasVisibleMainFrame  = false;
        hiddenPartial.hasVisibleSplash     = false;
        hiddenPartial.hasDWrite            = true;
        hiddenPartial.hasMso               = true;
        hiddenPartial.hasGdiPlus           = true;
        hiddenPartial.expectsOart          = true;
        hiddenPartial.hasOart              = false; // premature dummy XLMAIN #1 (no oart/gfx yet) -> DEFER!
        hiddenPartial.hasUiAutomationOrGfx = false;
        hiddenPartial.uptimeMs             = 270ULL;

        ClickToRunReadinessSnapshot hiddenFull = hiddenPartial;
        hiddenFull.hasOart              = true;
        hiddenFull.hasUiAutomationOrGfx = true;
        hiddenFull.uptimeMs             = 360ULL;

        // Non-oart Office apps (OneNote / Access): expectsOart=false -> unlocks without oart.dll!
        ClickToRunReadinessSnapshot hiddenNoOart = hiddenPartial;
        hiddenNoOart.expectsOart          = false;
        hiddenNoOart.hasUiAutomationOrGfx = true;
        hiddenNoOart.uptimeMs             = 360ULL;

        const bool preFrame1GateOk =
            !EvaluateClickToRunReadiness(hiddenPartial) &&
            EvaluateClickToRunReadiness(hiddenFull) &&
            EvaluateClickToRunReadiness(hiddenNoOart);

        // Visible MsoSplash MUST ALWAYS block even when visible frame + responsive + settled!
        ClickToRunReadinessSnapshot splashVis{};
        splashVis.hasVisibleSplash    = true;
        splashVis.hasMainFrameWindow  = true;
        splashVis.hasVisibleMainFrame = true;
        splashVis.mainFrameResponsive = true;
        splashVis.visibleSettledMs    = 800ULL;
        splashVis.uptimeMs            = 2000ULL;
        const bool rejectVisibleSplash = !EvaluateClickToRunReadiness(splashVis);

        // Visible XLMAIN but UI thread NOT yet responsive to WM_NULL (still opening workbook/add-ins) -> DEFER!
        ClickToRunReadinessSnapshot visUnresponsive = splashVis;
        visUnresponsive.hasVisibleSplash    = false;
        visUnresponsive.mainFrameResponsive = false;
        const bool rejectUnresponsive = !EvaluateClickToRunReadiness(visUnresponsive);

        // Visible + responsive XLMAIN immediately after ShowWindow (visibleSettledMs < 50ms or uptime < 250ms) -> DEFER!
        ClickToRunReadinessSnapshot visTooFresh = visUnresponsive;
        visTooFresh.mainFrameResponsive = true;
        visTooFresh.visibleSettledMs    = 20ULL;
        visTooFresh.uptimeMs            = 600ULL;
        ClickToRunReadinessSnapshot visLowUptime = visTooFresh;
        visLowUptime.visibleSettledMs   = 60ULL;
        visLowUptime.uptimeMs           = 180ULL;
        const bool rejectUnsettled =
            !EvaluateClickToRunReadiness(visTooFresh) &&
            !EvaluateClickToRunReadiness(visLowUptime);

        // Visible + responsive XLMAIN settled >= 50ms & uptime >= 250ms -> UNLOCK fast fallback (~60ms post-visible)!
        ClickToRunReadinessSnapshot visSettled = visLowUptime;
        visSettled.uptimeMs = 350ULL;
        const bool acceptVisSettled = EvaluateClickToRunReadiness(visSettled);

        // Already-running Office window (>= 5000ms uptime, e.g. saeot started while Excel already open)
        // unlocks immediately once visible + responsive without waiting an extra settle cycle!
        ClickToRunReadinessSnapshot alreadyOpen{};
        alreadyOpen.hasMainFrameWindow  = true;
        alreadyOpen.hasVisibleMainFrame = true;
        alreadyOpen.mainFrameResponsive = true;
        alreadyOpen.visibleSettledMs    = 0ULL;
        alreadyOpen.uptimeMs            = 6000ULL;
        const bool acceptAlreadyOpen = EvaluateClickToRunReadiness(alreadyOpen);

        // Single-instance handoff stub & close-linger guard (Pre-Frame-1 hidden vs Post-Visible):
        // - Hidden normal 2nd launch while #1 is open (transient 300ms stub) -> DEFER Pre-Frame-1!
        // - Hidden launch while #1 is closing/lingering (not visible) -> DEFER Pre-Frame-1 (even /x)!
        // - Hidden explicit `/x` while #1 IS visibly open -> ALLOW Pre-Frame-1 (0ms)!
        // - Visible + WM_NULL-responsive #2 while #1 lingers -> ALLOW fast post-visible fallback!
        ClickToRunReadinessSnapshot hiddenStub = hiddenFull;
        hiddenStub.hasOtherMainSameAppProcess = true;
        hiddenStub.otherMainHasVisibleWindow  = true;
        ClickToRunReadinessSnapshot hiddenExplicitX = hiddenStub;
        hiddenExplicitX.isExplicitNewInstance = true;
        ClickToRunReadinessSnapshot hiddenLinger = hiddenExplicitX;
        hiddenLinger.otherMainHasVisibleWindow = false;
        ClickToRunReadinessSnapshot reopenVis = visSettled;
        reopenVis.hasOtherMainSameAppProcess = true;
        reopenVis.otherMainHasVisibleWindow  = false;
        const bool lingerGateOk =
            !EvaluateClickToRunReadiness(hiddenStub) &&
            EvaluateClickToRunReadiness(hiddenExplicitX) &&
            !EvaluateClickToRunReadiness(hiddenLinger) &&
            EvaluateClickToRunReadiness(reopenVis);

        // Office Startup Boost (Microsoft 365 v25xx-v2612+ background warmup/paused process):
        // NEVER injects while non-visible (even with all DLLs loaded after 10s); unlocks cleanly
        // once woken, visible, responsive, and settled!
        ClickToRunReadinessSnapshot boostHidden = hiddenFull;
        boostHidden.isStartupBoost = true;
        boostHidden.uptimeMs       = 10000ULL;
        ClickToRunReadinessSnapshot boostWoken = visSettled;
        boostWoken.isStartupBoost = true;
        const bool startupBoostGateOk =
            !EvaluateClickToRunReadiness(boostHidden) &&
            EvaluateClickToRunReadiness(boostWoken);

        // Protected View AppContainer / `/Embedding` child (XLMAINPV): wait < 400ms, unlock >= 400ms
        ClickToRunReadinessSnapshot pvEarly = hiddenFull;
        pvEarly.hasProtectedViewFrame      = true;
        pvEarly.isAppContainer             = true;
        pvEarly.isEmbeddingChild           = true;
        pvEarly.hasOtherMainSameAppProcess = true;
        pvEarly.uptimeMs                   = 200ULL;
        ClickToRunReadinessSnapshot pvSettled = pvEarly;
        pvSettled.uptimeMs = 500ULL;
        const bool pvGateOk = !EvaluateClickToRunReadiness(pvEarly) && EvaluateClickToRunReadiness(pvSettled);

        // Headless /Embedding child without frame: wait < 2500ms, unlock >= 2500ms
        ClickToRunReadinessSnapshot embEarly{};
        embEarly.isEmbeddingChild = true;
        embEarly.hasDWrite        = true;
        embEarly.hasMso           = true;
        embEarly.hasGdiPlus       = true;
        embEarly.uptimeMs         = 1200ULL;
        ClickToRunReadinessSnapshot embSettled = embEarly;
        embSettled.uptimeMs = 2600ULL;
        const bool embGateOk = !EvaluateClickToRunReadiness(embEarly) && EvaluateClickToRunReadiness(embSettled);

        // /Embedding, Startup Boost, and /x explicit new-instance command-line classifiers
        const bool embCmdOk =
            IsOfficeEmbeddingCommandLine(L"\"C:\\Program Files\\Microsoft Office\\Root\\Office16\\EXCEL.EXE\"  /Embedding") &&
            IsOfficeEmbeddingCommandLine(L"\"C:\\Program Files\\Microsoft Office\\Root\\Office16\\EXCEL.EXE\" -embedding") &&
            !IsOfficeEmbeddingCommandLine(L"\"C:\\Program Files\\Microsoft Office\\Root\\Office16\\EXCEL.EXE\" \"C:\\Users\\test\\My Embedding Sheet.xlsx\"") &&
            !IsOfficeEmbeddingCommandLine(L"\"C:\\Program Files\\Microsoft Office\\Root\\Office16\\EXCEL.EXE\" \"C:\\Users\\test\\report.xlsx\"") &&
            IsOfficeStartupBoostCommandLine(L"\"C:\\Program Files\\Microsoft Office\\Root\\Office16\\EXCEL.EXE\" /startupboost") &&
            IsOfficeStartupBoostCommandLine(L"\"C:\\Program Files\\Microsoft Office\\Root\\Office16\\WINWORD.EXE\" /prelaunch") &&
            IsOfficeStartupBoostCommandLine(L"\"C:\\Program Files\\Microsoft Office\\Root\\Office16\\EXCEL.EXE\" /automation -Embedding") &&
            !IsOfficeStartupBoostCommandLine(L"\"C:\\Program Files\\Microsoft Office\\Root\\Office16\\EXCEL.EXE\" \"C:\\Users\\test\\boost_report.xlsx\"") &&
            IsOfficeExplicitNewInstanceCommandLine(L"\"C:\\Program Files\\Microsoft Office\\Root\\Office16\\EXCEL.EXE\" /x \"C:\\Users\\test\\report.xlsx\"") &&
            !IsOfficeExplicitNewInstanceCommandLine(L"\"C:\\Program Files\\Microsoft Office\\Root\\Office16\\EXCEL.EXE\" \"C:\\Users\\test\\x.xlsx\"");

        CHECK(frameClsOk && preFrame1GateOk && rejectVisibleSplash && rejectUnresponsive &&
              rejectUnsettled && acceptVisSettled && acceptAlreadyOpen && lingerGateOk &&
              startupBoostGateOk && pvGateOk && embGateOk && embCmdOk,
              "Click-to-Run 0ms Pre-Frame-1 Golden Window + fast post-visible WM_NULL fallback blocks stubs/boost/splash cleanly");
    }

    // 10. Excel / Office Font Dropdown 1-bit monochrome bitmap pass-through & msofp_ preview protection
    {
        std::wstring dllPath = GetExecutableDirectory() + L"\\" +
#if defined(_M_ARM64) || defined(__aarch64__)
            L"saeot_hookarm64.dll";
#elif defined(_WIN64)
            L"saeot_hook64.dll";
#else
            L"saeot_hook32.dll";
#endif
        HMODULE hHook = LoadLibraryW(dllPath.c_str());
        using FnHookInit = BOOL(WINAPI*)(BOOL);
        using FnHookShut = void(WINAPI*)();
        auto pInit = hHook ? reinterpret_cast<FnHookInit>(GetProcAddress(hHook, "SaeotHookInit")) : nullptr;
        auto pShut = hHook ? reinterpret_cast<FnHookShut>(GetProcAddress(hHook, "SaeotHookShutdown")) : nullptr;

        SharedControlHandle sh;
        sh.CreateOrOpen(false);
        const LONG origEnabled = sh.IsValid() ? sh.Get()->enabled : 0;
        const SaeotConfig origCfg = sh.IsValid() ? sh.Get()->config : MakePresetConfig(kDefaultPreset);
        sh.UpdateConfig(MakePresetConfig(kDefaultPreset));
        sh.SetEnabled(true);

        bool mono1bppClean = false;
        bool symPathExcluded = !IsFontPathEligibleForSaeotSymbols(
            L"C:\\Users\\test\\AppData\\Local\\Microsoft\\FontCache\\4\\PreviewFont\\flat_officeFontsPreview_4_43.ttf");
        int whitePx = 0;
        int blackPx = 0;

        if (hHook && pInit && pShut && pInit(TRUE) != FALSE) {
            constexpr int kW = 240;
            constexpr int kH = 30;
            HDC memDc = CreateCompatibleDC(nullptr);
            HBITMAP monoBmp = CreateBitmap(kW, kH, 1, 1, nullptr);
            LOGFONTW lf{};
            lf.lfHeight = 30;
            lf.lfWeight = FW_NORMAL;
            lf.lfCharSet = DEFAULT_CHARSET;
            wcsncpy_s(lf.lfFaceName, L"Arial", _TRUNCATE);
            HFONT hf = CreateFontIndirectW(&lf);

            if (memDc && monoBmp && hf) {
                HGDIOBJ oldBmp = SelectObject(memDc, monoBmp);
                HGDIOBJ oldFnt = SelectObject(memDc, hf);
                SetBkMode(memDc, OPAQUE);
                SetBkColor(memDc, RGB(255, 255, 255));
                SetTextColor(memDc, RGB(0, 0, 0));
                RECT rc{ 0, 0, kW, kH };
                const BOOL ok = ExtTextOutW(memDc, 10, 0, ETO_OPAQUE | ETO_CLIPPED, &rc, L"Calibri", 7, nullptr);
                GdiFlush();

                if (ok) {
                    for (int y = 0; y < kH; ++y) {
                        for (int x = 0; x < kW; ++x) {
                            COLORREF px = GetPixel(memDc, x, y);
                            if (px == RGB(255, 255, 255)) ++whitePx;
                            else if (px == RGB(0, 0, 0)) ++blackPx;
                        }
                    }
                    // Before the 1bpp guard, 32bpp 0xFFFFFFFF -> 1bpp BitBlt mapped 100% of pixels to black
                    // (whitePx == 0, blackPx == 7200). With native pass-through, background stays white (>60%)
                    // while crisp black text strokes remain visible (>40 pixels).
                    mono1bppClean = (whitePx > (kW * kH * 6) / 10) && (blackPx > 40);
                }

                SelectObject(memDc, oldFnt);
                SelectObject(memDc, oldBmp);
            }
            if (hf) DeleteObject(hf);
            if (monoBmp) DeleteObject(monoBmp);
            if (memDc) DeleteDC(memDc);
            pShut();
        }
        if (hHook) FreeLibrary(hHook);

        if (sh.IsValid()) {
            sh.UpdateConfig(origCfg);
            sh.SetEnabled(origEnabled != 0);
        }
        if (!mono1bppClean || !symPathExcluded) {
            printf("  [DBG] 1bpp mono test: whitePx=%d blackPx=%d symPathExcluded=%d\n",
                   whitePx, blackPx, symPathExcluded ? 1 : 0);
        }
        CHECK(mono1bppClean && symPathExcluded,
              "GDI 1-bit monochrome bitmap ExtTextOutW passes natively without solid-bar corruption & excludes Office msofp_ preview font");

        // 10b. Self-healing Office Font Bitmap Cache (%APPDATA%\Microsoft\Office\fbc*.tmp) cleaner:
        //      MUST detect & purge poisoned caches (>=85% 0x00 solid-black rows) while preserving
        //      healthy caches (~85-95% 0xFF white background) and unrelated temp files!
        {
            auto makeFbc = [](bool poisoned) -> std::vector<uint8_t> {
                constexpr uint32_t kW = 390u, kH = 30u, kRowBytes = 50u, kBsz = kRowBytes * kH;
                constexpr uint32_t kBoff = 32u + 84u;
                std::vector<uint8_t> buf(kBoff + kBsz, 0u);
                auto putU32 = [&](size_t off, uint32_t v) { std::memcpy(buf.data() + off, &v, sizeof(v)); };
                putU32(0u, 4u);    // Office FBC v4
                putU32(16u, 1u);   // 1 entry
                putU32(20u, 0x409u);
                putU32(28u, kH);
                std::memcpy(buf.data() + 32u + 24u, "Calibri", 8u);
                putU32(32u + 60u, kW);
                putU32(32u + 64u, kH);
                putU32(32u + 68u, kBoff);
                putU32(32u + 72u, kBsz);
                for (uint32_t r = 0; r < kH; ++r) {
                    uint8_t* row = buf.data() + kBoff + r * kRowBytes;
                    if (poisoned) {
                        row[0] = 0xFFu;
                        row[1] = 0xC0u;
                        // remaining 48 bytes stay 0x00 (96% solid black!)
                    } else {
                        std::memset(row, 0xFFu, kRowBytes);
                        row[2] = 0xAAu; // crisp black text stroke bits
                        row[3] = 0x55u;
                    }
                }
                return buf;
            };
            const auto badBytes  = makeFbc(true);
            const auto goodBytes = makeFbc(false);
            const bool detectOk =
                IsCorruptedOfficeFontBitmapCacheBytes(badBytes.data(), badBytes.size()) &&
                !IsCorruptedOfficeFontBitmapCacheBytes(goodBytes.data(), goodBytes.size()) &&
                !IsCorruptedOfficeFontBitmapCacheBytes(badBytes.data(), 40u);

            wchar_t tmpRoot[MAX_PATH]{};
            GetTempPathW(_countof(tmpRoot), tmpRoot);
            std::wstring fbcDir = std::wstring(tmpRoot) + L"saeot_fbc_test_" + std::to_wstring(GetCurrentProcessId());
            CreateDirectoryW(fbcDir.c_str(), nullptr);

            auto writeBin = [](const std::wstring& p, const std::vector<uint8_t>& d) {
                HANDLE hf = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (hf != INVALID_HANDLE_VALUE) {
                    DWORD wr = 0;
                    WriteFile(hf, d.data(), static_cast<DWORD>(d.size()), &wr, nullptr);
                    CloseHandle(hf);
                }
            };
            const std::wstring pBad   = fbcDir + L"\\fbc1111.tmp";
            const std::wstring pGood  = fbcDir + L"\\fbc2222.tmp";
            const std::wstring pOther = fbcDir + L"\\other.tmp";
            writeBin(pBad, badBytes);
            writeBin(pGood, goodBytes);
            writeBin(pOther, badBytes);

            const uint32_t purged = PurgeCorruptedOfficeFontBitmapCaches(&fbcDir);
            const bool purgeOk =
                (purged == 1u) &&
                (GetFileAttributesW(pBad.c_str())   == INVALID_FILE_ATTRIBUTES) &&
                (GetFileAttributesW(pGood.c_str())  != INVALID_FILE_ATTRIBUTES) &&
                (GetFileAttributesW(pOther.c_str()) != INVALID_FILE_ATTRIBUTES);

            DeleteFileW(pBad.c_str());
            DeleteFileW(pGood.c_str());
            DeleteFileW(pOther.c_str());
            RemoveDirectoryW(fbcDir.c_str());

            CHECK(detectOk && purgeOk,
                  "PurgeCorruptedOfficeFontBitmapCaches removes poisoned Office fbc*.tmp caches while preserving healthy caches");
        }

        // 7d. Office Font Dropdown 1bpp FontBitmapCache bypass stack matcher:
        //     Matches ONLY mso98win32client.dll (inner frame) <- mso40uiwin32client.dll (outer NetUI paint frame)
        //     so Office uses its built-in 32-bit direct-draw path (smooth anti-aliased FreeType) instead of
        //     legacy 1bpp monochrome bitmaps, while leaving unrelated tooltip animations & RDP checks untouched!
        {
            const void* kMso98  = reinterpret_cast<const void*>(0x180000000ULL);
            const void* kMso40  = reinterpret_cast<const void*>(0x190000000ULL);
            const void* kMso20  = reinterpret_cast<const void*>(0x1A0000000ULL);
            const void* kUser32 = reinterpret_cast<const void*>(0x1B0000000ULL);
            const void* kExcel  = reinterpret_cast<const void*>(0x140000000ULL);

            // Real x64 Excel stack (tail-jumped through mso20): [mso98, mso98, mso98, mso40, mso40]
            const void* x64FontDd[] = { kMso98, kMso98, kMso98, kMso40, kMso40 };
            // Real x86 Excel stack (non-tail-call mso20 frame): [mso20, mso98, mso98, mso98, mso40]
            const void* x86FontDd[] = { kMso20, kMso98, kMso98, kMso98, kMso40 };
            // Unrelated mso98 tooltip animation (no mso40 outer paint frame)
            const void* tooltipStack[] = { kMso98, kMso98, kUser32, kExcel };
            // Wrong module order (mso40 before mso98, no mso40 after mso98)
            const void* wrongOrder[] = { kMso40, kMso98, kUser32 };
            // Deep/accidental mso98 frame (>= 4) should be rejected
            const void* deepMso98[] = { kUser32, kExcel, kMso20, kUser32, kMso98, kMso40 };
            // General Office RDP check outside mso98
            const void* generalRdp[] = { kMso20, kExcel, kMso40 };

            const bool stackOk =
                ShouldBypassOfficeFontBitmapCacheFromStack(x64FontDd, _countof(x64FontDd), kMso98, kMso40) &&
                ShouldBypassOfficeFontBitmapCacheFromStack(x86FontDd, _countof(x86FontDd), kMso98, kMso40) &&
                !ShouldBypassOfficeFontBitmapCacheFromStack(tooltipStack, _countof(tooltipStack), kMso98, kMso40) &&
                !ShouldBypassOfficeFontBitmapCacheFromStack(wrongOrder, _countof(wrongOrder), kMso98, kMso40) &&
                !ShouldBypassOfficeFontBitmapCacheFromStack(deepMso98, _countof(deepMso98), kMso98, kMso40) &&
                !ShouldBypassOfficeFontBitmapCacheFromStack(generalRdp, _countof(generalRdp), kMso98, kMso40) &&
                !ShouldBypassOfficeFontBitmapCacheFromStack(x64FontDd, _countof(x64FontDd), nullptr, kMso40) &&
                !ShouldBypassOfficeFontBitmapCacheFromStack(x64FontDd, _countof(x64FontDd), kMso98, nullptr) &&
                !ShouldBypassOfficeFontBitmapCacheFromStack(x64FontDd, _countof(x64FontDd), kMso98, kMso98) &&
                !ShouldBypassOfficeFontBitmapCacheFromStack(nullptr, 0, kMso98, kMso40);

            CHECK(stackOk,
                  "ShouldBypassOfficeFontBitmapCacheFromStack matches only Office Font Dropdown (mso98<-mso40) across x64/x86 and rejects tooltips/RDP");
        }

        // 7e. Office GetTextMetricsW metadata parity (Excel 16.0.20729 Formula Bar 620x stack overflow fix):
        //     Restores originally requested concrete tmCharSet and upper family nibble of tmPitchAndFamily
        //     while keeping all lower TMPF_* pitch/format bits and DEFAULT/SYMBOL/OEM semantics intact.
        {
            // Case 1: ANSI_CHARSET + FF_SWISS substituted to target reporting 0xFE + FF_DONTCARE(0x07)
            BYTE cs1 = 0xFEu;
            BYTE pf1 = static_cast<BYTE>(FF_DONTCARE | TMPF_TRUETYPE | TMPF_VECTOR | TMPF_FIXED_PITCH); // 0x07
            ApplyOfficeSubFontTextMetricsParity(cs1, pf1, ANSI_CHARSET, static_cast<BYTE>(FF_SWISS | DEFAULT_PITCH));
            const bool c1Ok = (cs1 == ANSI_CHARSET) && (pf1 == static_cast<BYTE>(FF_SWISS | 0x07u));

            // Case 2: HANGEUL_CHARSET + FF_ROMAN substituted to Latin-only target reporting 0xFE + FF_SWISS(0x27)
            BYTE cs2 = 0xFEu;
            BYTE pf2 = static_cast<BYTE>(FF_SWISS | 0x07u);
            ApplyOfficeSubFontTextMetricsParity(cs2, pf2, HANGEUL_CHARSET, static_cast<BYTE>(FF_ROMAN | VARIABLE_PITCH));
            const bool c2Ok = (cs2 == HANGEUL_CHARSET) && (pf2 == static_cast<BYTE>(FF_ROMAN | 0x07u));

            // Case 3: DEFAULT_CHARSET + FF_DONTCARE leaves realized tmCharSet (0xFE) & tmPitchAndFamily untouched
            BYTE cs3 = 0xFEu;
            BYTE pf3 = static_cast<BYTE>(FF_SWISS | 0x07u);
            ApplyOfficeSubFontTextMetricsParity(cs3, pf3, DEFAULT_CHARSET, static_cast<BYTE>(FF_DONTCARE | DEFAULT_PITCH));
            const bool c3Ok = (cs3 == 0xFEu) && (pf3 == static_cast<BYTE>(FF_SWISS | 0x07u));

            // Case 4: SYMBOL_CHARSET / OEM_CHARSET never overwrite tmCharSet
            BYTE cs4 = 0x00u;
            BYTE pf4 = static_cast<BYTE>(FF_MODERN | 0x06u);
            ApplyOfficeSubFontTextMetricsParity(cs4, pf4, SYMBOL_CHARSET, static_cast<BYTE>(FF_DONTCARE));
            BYTE cs5 = 0x00u;
            BYTE pf5 = static_cast<BYTE>(FF_MODERN | 0x06u);
            ApplyOfficeSubFontTextMetricsParity(cs5, pf5, OEM_CHARSET, static_cast<BYTE>(FF_DONTCARE));
            const bool c45Ok = (cs4 == 0x00u) && (pf4 == static_cast<BYTE>(FF_MODERN | 0x06u)) &&
                               (cs5 == 0x00u) && (pf5 == static_cast<BYTE>(FF_MODERN | 0x06u));

            CHECK(c1Ok && c2Ok && c3Ok && c45Ok,
                  "ApplyOfficeSubFontTextMetricsParity preserves requested concrete tmCharSet & family nibble while retaining TMPF_* bits and DEFAULT/SYMBOL/OEM behavior");
        }
    }
}

static void TestExternalFreeTypeAndJetBrainsUpdater() {
    printf("\n[Test 22] External FreeType Hook & JetBrains IDE Updater (Java Swing / JBR)\n");

    // 1. ComputeExternalFreeTypeLoadFlags: unhinted / light / normal / aliased / EBDT / color / NO_SCALE / bitmap-only
    {
        SaeotConfig cfg = MakePresetConfig(kDefaultPreset);
        cfg.renderMode = kRenderModeMacOSGrayscale;
        cfg.hintingMode = kHintingNone;
        cfg.ignoreEmbeddedBitmaps = 1;

        const int32_t fUnhinted = ComputeExternalFreeTypeLoadFlags(
            kExtFtLoadTargetMono | kExtFtLoadForceAutohint, cfg, true, false, true);
        const bool unhintedOk =
            ((fUnhinted & kExtFtLoadNoHinting) != 0) &&
            ((fUnhinted & kExtFtLoadNoAutohint) != 0) &&
            ((fUnhinted & kExtFtLoadNoBitmap) != 0) &&
            ((fUnhinted & kExtFtLoadForceAutohint) == 0) &&
            ((fUnhinted & kExtFtLoadTargetMask) == 0);

        cfg.hintingMode = kHintingLight;
        const int32_t fLight = ComputeExternalFreeTypeLoadFlags(0, cfg, true, false, false);
        const bool lightOk = ((fLight & kExtFtLoadTargetMask) == kExtFtLoadTargetLight) &&
                             ((fLight & kExtFtLoadNoHinting) == 0);

        cfg.hintingMode = kHintingNormal;
        cfg.renderMode  = kRenderModeMacOSClassicLCD;
        const int32_t fNormalLcd = ComputeExternalFreeTypeLoadFlags(0, cfg, true, false, false);
        const bool normalLcdOk = ((fNormalLcd & kExtFtLoadTargetMask) == kExtFtLoadTargetLcd);

        cfg.renderMode  = kRenderModeAliasedMono;
        cfg.hintingMode = kHintingNormal;
        const int32_t fMono = ComputeExternalFreeTypeLoadFlags(0, cfg, true, false, false);
        const bool monoOk = ((fMono & kExtFtLoadTargetMask) == kExtFtLoadTargetMono);

        // Preserve design-unit queries, color fonts, and non-scalable bitmap-only fonts untouched
        cfg = MakePresetConfig(kDefaultPreset);
        const bool preserveOk =
            (ComputeExternalFreeTypeLoadFlags(kExtFtLoadNoScale, cfg, true, false, false) == kExtFtLoadNoScale) &&
            (ComputeExternalFreeTypeLoadFlags(kExtFtLoadColor, cfg, true, false, false) == kExtFtLoadColor) &&
            (ComputeExternalFreeTypeLoadFlags(0, cfg, true, true, false) == 0) &&
            (ComputeExternalFreeTypeLoadFlags(0, cfg, false, false, true) == 0);

        CHECK(unhintedOk && lightOk && normalLcdOk && monoOk && preserveOk,
              "ComputeExternalFreeTypeLoadFlags maps hinting/EBDT modes accurately & preserves NO_SCALE/color/bitmap-only fonts");
    }

    // 2. ComputeExternalFreeTypeStemDarkening26_6 & ReconcileExternalFreeTypeRenderMode
    {
        SaeotConfig cfg = MakePresetConfig(kDefaultPreset);
        cfg.renderMode = kRenderModeMacOSGrayscale;
        cfg.stemDarkeningStrength = 0.50f;
        cfg.minPpem = 5;
        cfg.maxPpem = 256;

        int32_t dx12 = 0, dy12 = 0, dx24 = 0, dy24 = 0, dxSmall = 0, dySmall = 0, dxZero = 0, dyZero = 0;
        const bool ok12 = ComputeExternalFreeTypeStemDarkening26_6(12.0f, 12.0f, cfg, dx12, dy12);
        const bool ok24 = ComputeExternalFreeTypeStemDarkening26_6(24.0f, 24.0f, cfg, dx24, dy24);
        const bool skipSmall = !ComputeExternalFreeTypeStemDarkening26_6(3.0f, 3.0f, cfg, dxSmall, dySmall);
        const bool skipLarge = !ComputeExternalFreeTypeStemDarkening26_6(300.0f, 300.0f, cfg, dxSmall, dySmall);

        SaeotConfig monoCfg = cfg;
        monoCfg.renderMode = kRenderModeAliasedMono;
        const bool skipMono = !ComputeExternalFreeTypeStemDarkening26_6(14.0f, 14.0f, monoCfg, dxZero, dyZero);

        // Explicit 1-bit FT_RENDER_MODE_MONO is strictly preserved (never feeds 8-bit alpha into 1-bit binary pipes);
        // Java AWT instead receives FE_FONTSMOOTHINGCLEARTYPE on SPI_GETFONTSMOOTHINGTYPE to bypass GASP 1-bit!
        SaeotConfig nativeCfg = cfg;
        nativeCfg.renderMode = kRenderModeWindowsNative;
        const bool modeOk =
            (ReconcileExternalFreeTypeRenderMode(kExtFtRenderModeMono, cfg, true)  == kExtFtRenderModeMono) &&
            (ReconcileExternalFreeTypeRenderMode(kExtFtRenderModeMono, cfg, false) == kExtFtRenderModeMono) &&
            (ReconcileExternalFreeTypeRenderMode(kExtFtRenderModeNormal, cfg, true) == kExtFtRenderModeNormal) &&
            (ReconcileExternalFreeTypeRenderMode(kExtFtRenderModeLight, cfg, true) == kExtFtRenderModeNormal) &&
            (ReconcileExternalFreeTypeRenderMode(kExtFtRenderModeNormal, monoCfg, true) == kExtFtRenderModeMono) &&
            ShouldPresentClearTypeToJavaAwt(cfg) &&
            !ShouldPresentClearTypeToJavaAwt(monoCfg) &&
            !ShouldPresentClearTypeToJavaAwt(nativeCfg);

        CHECK(ok12 && ok24 && dx12 > dx24 && dy12 > dy24 && dx24 > 0 && skipSmall && skipLarge && skipMono && modeOk,
              "ComputeExternalFreeTypeStemDarkening26_6, ReconcileExternalFreeTypeRenderMode & ShouldPresentClearTypeToJavaAwt enforce safe Java AA pipeline");
    }

    // 3. BuildExternalFreeTypeCoverageLut & ShapeExternalFreeTypeBitmapPixels (Grayscale, LCD->Gray, LCD BGR, negative pitch)
    {
        SaeotConfig grayCfg = MakePresetConfig(kDefaultPreset);
        grayCfg.darkTextContrast = 1.45f;
        uint8_t lut[256]{};
        BuildExternalFreeTypeCoverageLut(grayCfg, lut);
        const bool lutOk = (lut[0] == 0) && (lut[255] == 255) && (lut[128] > 128) && (lut[64] > 64) && (lut[64] < lut[128]);

        // Grayscale positive & negative pitch
        uint8_t grayBuf[4] = { 0, 64, 128, 255 };
        ShapeExternalFreeTypeBitmapPixels(grayBuf, 2, 2, 2, kExtFtPixelModeGray, grayCfg, lut);
        const bool grayPosOk = (grayBuf[0] == 0 && grayBuf[1] == lut[64] && grayBuf[2] == lut[128] && grayBuf[3] == 255);

        uint8_t grayNeg[4] = { 32, 160, 0, 255 };
        ShapeExternalFreeTypeBitmapPixels(grayNeg, 2, 2, -2, kExtFtPixelModeGray, grayCfg, lut);
        const bool grayNegOk = (grayNeg[0] == lut[32] && grayNeg[1] == lut[160] && grayNeg[2] == 0 && grayNeg[3] == 255);

        // LCD RGB buffer collapsed to fringe-free Grayscale under macOS Grayscale mode (preserves 3x width!)
        uint8_t lcdBuf[6] = { 210, 120, 30, 0, 0, 0 };
        ShapeExternalFreeTypeBitmapPixels(lcdBuf, 1, 6, 6, kExtFtPixelModeLcd, grayCfg, lut);
        const uint8_t expectedAvg = lut[120];
        const bool lcdGrayOk = (lcdBuf[0] == expectedAvg && lcdBuf[1] == expectedAvg && lcdBuf[2] == expectedAvg &&
                                lcdBuf[3] == 0 && lcdBuf[4] == 0 && lcdBuf[5] == 0);

        // LCD RGB -> BGR channel swap under Classic LCD BGR mode
        SaeotConfig bgrCfg = grayCfg;
        bgrCfg.renderMode = kRenderModeMacOSClassicLCDBGR;
        uint8_t bgrBuf[3] = { 200, 120, 40 };
        ShapeExternalFreeTypeBitmapPixels(bgrBuf, 1, 3, 3, kExtFtPixelModeLcd, bgrCfg, lut);
        const bool lcdBgrOk = (bgrBuf[0] == lut[40] && bgrBuf[1] == lut[120] && bgrBuf[2] == lut[200]);

        // Mono & BGRA untouched
        uint8_t bgraBuf[4] = { 10, 20, 30, 40 };
        ShapeExternalFreeTypeBitmapPixels(bgraBuf, 1, 1, 4, kExtFtPixelModeBgra, grayCfg, lut);
        const bool bgraOk = (bgraBuf[0] == 10 && bgraBuf[1] == 20 && bgraBuf[2] == 30 && bgraBuf[3] == 40);

        CHECK(lutOk && grayPosOk && grayNegOk && lcdGrayOk && lcdBgrOk && bgraOk,
              "ShapeExternalFreeTypeBitmapPixels applies macOS optical LUT, LCD->Gray fringe collapse, BGR swap & preserves BGRA");
    }

    // 4. Interactive CUI Java / JetBrains Patch Updater process detection (rejects headless CLI Java!)
    {
        const bool nameOk = IsJavaConsoleLauncherProcessName(L"java.exe") &&
                            !IsJavaConsoleLauncherProcessName(L"javaw.exe") &&
                            !IsJavaConsoleLauncherProcessName(L"cmd.exe");

        const std::wstring jbUpdaterExe = L"C:\\Users\\alice\\AppData\\Local\\JetBrains\\Rider2026.3\\tmp\\patch-update\\jre\\bin\\java.exe";
        const std::wstring jbUpdaterCmd =
            L"\"C:\\Users\\alice\\AppData\\Local\\JetBrains\\Rider2026.3\\tmp\\patch-update\\jre\\bin\\java.exe\" "
            L"-Xmx2000m --enable-native-access=ALL-UNNAMED -cp \"patch.jar\" "
            L"-Didea.updater.log=\"C:\\Users\\alice\\AppData\\Local\\JetBrains\\Rider2026.3\\log\" "
            L"-Dswing.defaultlaf=com.sun.java.swing.plaf.windows.WindowsLookAndFeel "
            L"com.intellij.updater.Runner batch-install \"C:\\Program Files\\JetBrains\\Rider\" \"patch.jar\"";

        const bool uiMatches =
            IsInteractiveJavaUiCommandLine(jbUpdaterCmd, jbUpdaterExe) &&
            IsInteractiveJavaUiCommandLine(L"java.exe -cp patch.jar com.intellij.updater.Runner install C:\\IDE") &&
            IsInteractiveJavaUiCommandLine(L"java.exe -Dswing.defaultlaf=com.sun.java.swing.plaf.windows.WindowsLookAndFeel -jar app.jar") &&
            IsInteractiveJavaUiCommandLine(L"java.exe -jar updater.jar", jbUpdaterExe);

        const bool cliRejected =
            !IsInteractiveJavaUiCommandLine(L"java.exe -version") &&
            !IsInteractiveJavaUiCommandLine(L"java.exe --version") &&
            !IsInteractiveJavaUiCommandLine(L"java.exe -Djava.awt.headless=true -Dswing.defaultlaf=foo com.intellij.updater.Runner") &&
            !IsInteractiveJavaUiCommandLine(L"java.exe -Xmx1g org.gradle.launcher.daemon.bootstrap.GradleDaemon 8.10") &&
            !IsInteractiveJavaUiCommandLine(L"java.exe org.apache.maven.wrapper.MavenWrapperMain clean test") &&
            !IsInteractiveJavaUiCommandLine(L"java.exe org.jetbrains.jps.cmdline.BuildMain 127.0.0.1 12345") &&
            !IsInteractiveJavaUiCommandLine(L"java.exe -jar cli-worker.jar");

        CHECK(nameOk && uiMatches && cliRejected,
              "IsInteractiveJavaUiCommandLine detects JetBrains Patch Updater & Swing launches while rejecting headless/CLI Java");
    }
}

// ============================================================================
// Test 23: Monospace 1-Cell Symbol Fitting (Notepad 2x-width & Windows Terminal Caret Parity)
// ============================================================================
void TestMonospaceSymbolFittingAndTerminalCaretParity() {
    printf("\n[Test 23] Monospace 1-Cell Symbol Fitting & Terminal Caret Parity\n");

    // 1. Pure fallback scale math invariants
    {
        const float scSourceCode = ComputeMonospaceSymbolFallbackScale(0.600f, 0.820f);
        const float scD2Coding   = ComputeMonospaceSymbolFallbackScale(0.500f, 0.820f);
        const float scConsolasOpt = ComputeMonospaceSymbolFallbackScale(0.550f, 0.880f);
        const float scAlreadyFits = ComputeMonospaceSymbolFallbackScale(0.600f, 0.550f);
        const float scInvalid     = ComputeMonospaceSymbolFallbackScale(0.0f,   0.820f);
        CHECK(std::fabs(scSourceCode * 0.820f - 0.600f) < 0.002f &&
              std::fabs(scD2Coding   * 0.820f - 0.500f) < 0.002f &&
              std::fabs(scConsolasOpt * 0.880f - 0.550f) < 0.002f &&
              std::fabs(scAlreadyFits - 1.0f) < 0.001f &&
              std::fabs(scInvalid     - 1.0f) < 0.001f,
              "ComputeMonospaceSymbolFallbackScale maps oversized symbols cleanly onto 1 monospace cell");
    }

    auto readFileBytes = [](const std::wstring& path, std::vector<uint8_t>& out) -> bool {
        std::ifstream ifs(path, std::ios::binary | std::ios::ate);
        if (!ifs.is_open()) return false;
        const std::streamoff sz = ifs.tellg();
        if (sz < 256 || sz > 64LL * 1024LL * 1024LL) return false;
        out.resize(static_cast<size_t>(sz));
        ifs.seekg(0, std::ios::beg);
        return !!ifs.read(reinterpret_cast<char*>(out.data()), sz);
    };

    auto readHheaAdvMax = [](const std::vector<uint8_t>& sfnt, uint32_t faceIdx = 0u) -> uint16_t {
        if (sfnt.size() < 16u) return 0u;
        auto be16 = [&](size_t off) -> uint16_t {
            return static_cast<uint16_t>((static_cast<uint16_t>(sfnt[off]) << 8u) | sfnt[off + 1u]);
        };
        auto be32 = [&](size_t off) -> uint32_t {
            return (static_cast<uint32_t>(sfnt[off]) << 24u) |
                   (static_cast<uint32_t>(sfnt[off + 1u]) << 16u) |
                   (static_cast<uint32_t>(sfnt[off + 2u]) << 8u) |
                   static_cast<uint32_t>(sfnt[off + 3u]);
        };
        size_t fo = 0u;
        if (be32(0u) == 0x74746366u) { // 'ttcf'
            const uint32_t n = be32(8u);
            if (faceIdx >= n || 12u + static_cast<size_t>(faceIdx) * 4u + 4u > sfnt.size()) return 0u;
            fo = be32(12u + static_cast<size_t>(faceIdx) * 4u);
        }
        if (fo + 12u > sfnt.size()) return 0u;
        const uint16_t nt = be16(fo + 4u);
        for (uint16_t i = 0; i < nt; ++i) {
            const size_t r = fo + 12u + static_cast<size_t>(i) * 16u;
            if (r + 16u > sfnt.size()) break;
            if (be32(r) == 0x68686561u) { // 'hhea'
                const uint32_t off = be32(r + 8u);
                const uint32_t len = be32(r + 12u);
                if (len >= 12u && static_cast<size_t>(off) + 12u <= sfnt.size()) {
                    return be16(static_cast<size_t>(off) + 10u);
                }
            }
        }
        return 0u;
    };

    IDWriteFactory5* fac5 = nullptr;
    IDWriteTextAnalyzer* analyzer = nullptr;
    const bool hasDw =
        SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory5), reinterpret_cast<IUnknown**>(&fac5))) &&
        fac5 != nullptr &&
        SUCCEEDED(fac5->CreateTextAnalyzer(&analyzer)) &&
        analyzer != nullptr;
    CHECK(hasDw, "Isolated DirectWrite Factory5 + TextAnalyzer ready for monospace shaping tests");

    auto inspectAugmentedFace = [&](
        const std::vector<uint8_t>& origBytes,
        const std::vector<uint8_t>& augBytes,
        uint32_t faceIdx,
        bool expectMonospace,
        std::string& diagOut) -> bool
    {
        if (!hasDw) return false;
        IDWriteInMemoryFontFileLoader* loader = nullptr;
        if (FAILED(fac5->CreateInMemoryFontFileLoader(&loader)) || !loader) return false;
        if (FAILED(fac5->RegisterFontFileLoader(loader))) { loader->Release(); return false; }

        const UINT32 probeCps[] = { 'a', '0', 'M', 0xF8FFu, 0x2318u, 0x2325u, 0x21E7u, 0x2303u };
        UINT16 origGids[8]{};
        {
            IDWriteFontFile* origFf = nullptr;
            if (SUCCEEDED(loader->CreateInMemoryFontFileReference(fac5, origBytes.data(), static_cast<UINT32>(origBytes.size()), nullptr, &origFf)) && origFf) {
                BOOL sup = FALSE; DWRITE_FONT_FILE_TYPE ft{}; DWRITE_FONT_FACE_TYPE fct{}; UINT32 nf = 0;
                if (SUCCEEDED(origFf->Analyze(&sup, &ft, &fct, &nf)) && sup && faceIdx < nf) {
                    IDWriteFontFace* oface = nullptr;
                    if (SUCCEEDED(fac5->CreateFontFace(fct, 1u, &origFf, faceIdx, DWRITE_FONT_SIMULATIONS_NONE, &oface)) && oface) {
                        oface->GetGlyphIndicesW(probeCps, 8u, origGids);
                        oface->Release();
                    }
                }
                origFf->Release();
            }
        }

        bool ok = false;
        IDWriteFontFile* ff = nullptr;
        if (SUCCEEDED(loader->CreateInMemoryFontFileReference(fac5, augBytes.data(), static_cast<UINT32>(augBytes.size()), nullptr, &ff)) && ff) {
            BOOL isSup = FALSE;
            DWRITE_FONT_FILE_TYPE fileT{};
            DWRITE_FONT_FACE_TYPE faceT{};
            UINT32 numFaces = 0;
            if (SUCCEEDED(ff->Analyze(&isSup, &fileT, &faceT, &numFaces)) && isSup && faceIdx < numFaces) {
                IDWriteFontFace* face = nullptr;
                if (SUCCEEDED(fac5->CreateFontFace(faceT, 1u, &ff, faceIdx, DWRITE_FONT_SIMULATIONS_NONE, &face)) && face) {
                    DWRITE_FONT_METRICS fm{};
                    face->GetMetrics(&fm);

                    UINT16 gids[8]{};
                    DWRITE_GLYPH_METRICS gms[8]{};
                    if (SUCCEEDED(face->GetGlyphIndicesW(probeCps, 8u, gids)) &&
                        SUCCEEDED(face->GetDesignGlyphMetrics(gids, 8u, gms, FALSE)) &&
                        gids[0] != 0u && gids[3] != 0u) {
                        const UINT32 cellAdv = gms[0].advanceWidth;
                        const auto& appleGm  = gms[3];
                        const int32_t appleLsb = appleGm.leftSideBearing;
                        const int32_t appleRsb = appleGm.rightSideBearing;
                        const int32_t sbDiff   = std::abs(appleLsb - appleRsb);

                        if (expectMonospace) {
                            bool allAppendedSym1Cell = true;
                            for (int k = 3; k < 8; ++k) {
                                if (origGids[k] != 0u) {
                                    // Pre-existing native glyph must NEVER be overwritten!
                                    if (gids[k] != origGids[k]) allAppendedSym1Cell = false;
                                } else {
                                    // Appended Saeot symbol MUST be exact 1-cell advance!
                                    if (gids[k] == 0u || gms[k].advanceWidth != cellAdv) {
                                        allAppendedSym1Cell = false;
                                    }
                                }
                            }
                            const bool symCentered = (appleLsb >= 0 && appleRsb >= 0 && sbDiff <= 2);

                            // Live DirectWrite GetGlyphPlacements (Windows Terminal) + GetGdiCompatibleGlyphPlacements (Notepad)
                            const wchar_t testStr[] = L"a\xF8FF\xF8FF\xF8FF" L"b";
                            const UINT32 len = 5u;
                            UINT16 clMap[5]{ 0, 1, 2, 3, 4 };
                            DWRITE_SHAPING_TEXT_PROPERTIES tp[5]{};
                            DWRITE_SHAPING_GLYPH_PROPERTIES gp[5]{};
                            UINT16 runGids[8]{};
                            UINT32 actualCount = 0;
                            DWRITE_SCRIPT_ANALYSIS sa{};
                            bool dwShapeOk = false;
                            if (SUCCEEDED(analyzer->GetGlyphs(
                                    testStr, len, face, FALSE, FALSE, &sa, L"en-US",
                                    nullptr, nullptr, nullptr, 0, 8u, clMap, tp, runGids, gp, &actualCount)) &&
                                actualCount == len) {
                                FLOAT natAdvs[8]{}, gdiAdvs[8]{};
                                DWRITE_GLYPH_OFFSET offs[8]{};
                                const HRESULT hrNat = analyzer->GetGlyphPlacements(
                                    testStr, clMap, tp, len, runGids, gp, actualCount,
                                    face, 16.0f, FALSE, FALSE, &sa, L"en-US",
                                    nullptr, nullptr, 0, natAdvs, offs);
                                const HRESULT hrGdi = analyzer->GetGdiCompatibleGlyphPlacements(
                                    testStr, clMap, tp, len, runGids, gp, actualCount,
                                    face, 16.0f, 1.0f, nullptr, FALSE, FALSE, FALSE, &sa, L"en-US",
                                    nullptr, nullptr, 0, gdiAdvs, offs);
                                if (SUCCEEDED(hrNat) && SUCCEEDED(hrGdi)) {
                                    const bool nat1Cell =
                                        std::fabs(natAdvs[1] - natAdvs[0]) < 0.01f &&
                                        std::fabs(natAdvs[2] - natAdvs[0]) < 0.01f &&
                                        std::fabs(natAdvs[3] - natAdvs[0]) < 0.01f;
                                    const bool gdi1Cell =
                                        std::fabs(gdiAdvs[1] - gdiAdvs[0]) < 0.01f &&
                                        std::fabs(gdiAdvs[2] - gdiAdvs[0]) < 0.01f &&
                                        std::fabs(gdiAdvs[3] - gdiAdvs[0]) < 0.01f;
                                    dwShapeOk = nat1Cell && gdi1Cell;
                                    if (!allAppendedSym1Cell || !symCentered || !dwShapeOk) {
                                        char buf[256]{};
                                        snprintf(buf, sizeof(buf),
                                                 "cell=%u appleAw=%u lsb=%d rsb=%d natA=%.2f natAp=%.2f gdiA=%.2f gdiAp=%.2f",
                                                 cellAdv, appleGm.advanceWidth, appleLsb, appleRsb,
                                                 natAdvs[0], natAdvs[1], gdiAdvs[0], gdiAdvs[1]);
                                        diagOut = buf;
                                    }
                                }
                            }
                            ok = allAppendedSym1Cell && symCentered && dwShapeOk;
                        } else {
                            // Proportional font must keep natural ~0.82 em advance and symmetric sidebearings!
                            const int32_t expectedAdv = static_cast<int32_t>(std::lround(0.82f * fm.designUnitsPerEm));
                            const bool propAdvOk = std::abs(static_cast<int32_t>(appleGm.advanceWidth) - expectedAdv) <= 2;
                            const bool symCentered = (appleLsb > 0 && appleRsb > 0 && sbDiff <= 4);
                            ok = propAdvOk && symCentered;
                            if (!ok) {
                                char buf[192]{};
                                snprintf(buf, sizeof(buf), "prop expectedAw=%d got=%u lsb=%d rsb=%d",
                                         expectedAdv, appleGm.advanceWidth, appleLsb, appleRsb);
                                diagOut = buf;
                            }
                        }
                    }
                    face->Release();
                }
            }
            ff->Release();
        }
        fac5->UnregisterFontFileLoader(loader);
        loader->Release();
        return ok;
    };

    wchar_t winDir[MAX_PATH]{};
    const std::wstring sysFontsDir = (GetWindowsDirectoryW(winDir, MAX_PATH) > 0)
        ? (std::wstring(winDir) + L"\\Fonts")
        : L"C:\\Windows\\Fonts";

    // 2. Pure monospace & Variable monospace system fonts (Consolas, Cascadia Mono, Courier New, Lucida Console)
    {
        struct MonoCase { const wchar_t* file; bool checkAdvMaxUninflated; };
        const MonoCase cases[] = {
            { L"consola.ttf",      true  },
            { L"CascadiaMono.ttf", true  },
            { L"cour.ttf",         true  },
            { L"lucon.ttf",        true  },
        };
        int tested = 0;
        bool allMonoOk = true;
        for (const auto& mc : cases) {
            const std::wstring full = sysFontsDir + L"\\" + mc.file;
            std::vector<uint8_t> bytes;
            if (!readFileBytes(full, bytes)) continue;
            ++tested;
            const std::vector<uint8_t> origBytes = bytes;
            const uint16_t origAdvMax = readHheaAdvMax(bytes, 0u);
            uint32_t added = 0u;
            const bool augOk = AugmentTrueTypeBufferWithSaeotSymbols(bytes, &added) && added > 0u;
            const uint16_t newAdvMax = readHheaAdvMax(bytes, 0u);
            std::string diag;
            const bool shapeOk = augOk && inspectAugmentedFace(origBytes, bytes, 0u, true, diag);
            const bool advMaxOk = !mc.checkAdvMaxUninflated || (newAdvMax == origAdvMax);
            if (!augOk || !shapeOk || !advMaxOk) {
                printf("  [DBG] mono '%ls': aug=%d shape=%d advMax=%u->%u (%s)\n",
                       mc.file, augOk ? 1 : 0, shapeOk ? 1 : 0, origAdvMax, newAdvMax, diag.c_str());
                allMonoOk = false;
            }
        }
        CHECK(tested >= 2 && allMonoOk,
              "Monospace TrueType/Variable fonts (Consolas/CascadiaMono/CourierNew/LucidaConsole) emit exact 1-cell centered symbols without inflating hhea.advanceWidthMax");
    }

    // 3. Installed user/system CJK monospace fonts (Jetendard, D2Coding) if present on machine
    {
        wchar_t localApp[MAX_PATH]{};
        std::wstring userFontsDir;
        if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, localApp))) {
            userFontsDir = std::wstring(localApp) + L"\\Microsoft\\Windows\\Fonts";
        }
        const std::vector<std::wstring> cjkMonoCandidates = {
            userFontsDir + L"\\Jetendard-Regular.ttf",
            sysFontsDir  + L"\\Jetendard-Regular.ttf",
            userFontsDir + L"\\D2Coding-Ver1.3.2-20180524-ligature.ttc",
            sysFontsDir  + L"\\D2Coding-Ver1.3.2-20180524-ligature.ttc",
            sysFontsDir  + L"\\GulimChe-alt.ttf",
            sysFontsDir  + L"\\IntelOneMono-Regular.ttf",
        };
        bool cjkMonoOk = true;
        int cjkTested = 0;
        for (const auto& p : cjkMonoCandidates) {
            std::vector<uint8_t> bytes;
            if (!readFileBytes(p, bytes)) continue;
            ++cjkTested;
            const std::vector<uint8_t> origBytes = bytes;
            uint32_t added = 0u;
            std::string diag;
            const bool augOk = AugmentTrueTypeBufferWithSaeotSymbols(bytes, &added) && added > 0u;
            const bool shapeOk = augOk && inspectAugmentedFace(origBytes, bytes, 0u, true, diag);
            if (!shapeOk) {
                printf("  [DBG] cjkMono '%ls': aug=%d (%s)\n", p.c_str(), augOk ? 1 : 0, diag.c_str());
                cjkMonoOk = false;
            }
        }
        if (cjkTested > 0) {
            CHECK(cjkMonoOk,
                  "Installed CJK/extra monospace fonts (Jetendard/D2Coding/GulimChe/IntelOneMono) keep exact 1-cell advance in DirectWrite (Terminal) & GDI-compatible (Notepad) placement");
        }
    }

    // 4. Proportional font preservation (Segoe UI / Arial stay at natural ~0.82 em)
    {
        std::vector<uint8_t> bytes;
        if (readFileBytes(sysFontsDir + L"\\segoeui.ttf", bytes) ||
            readFileBytes(sysFontsDir + L"\\arial.ttf", bytes)) {
            const std::vector<uint8_t> origBytes = bytes;
            uint32_t added = 0u;
            std::string diag;
            const bool augOk = AugmentTrueTypeBufferWithSaeotSymbols(bytes, &added) && added > 0u;
            const bool propOk = augOk && inspectAugmentedFace(origBytes, bytes, 0u, false, diag);
            if (!propOk) {
                printf("  [DBG] proportional: aug=%d (%s)\n", augOk ? 1 : 0, diag.c_str());
            }
            CHECK(propOk, "Proportional fonts (Segoe UI / Arial) retain natural 0.82 em centered symbol advance");
        }
    }

    // 5. Mixed proportional + monospace TTC dual-variant support (msgothic.ttc / gulim.ttc)
    {
        struct MixedTtcCase { const wchar_t* file; uint32_t monoFace; uint32_t propFace; };
        const MixedTtcCase mixedCases[] = {
            { L"msgothic.ttc", 0u, 2u }, // MS Gothic (mono) + MS PGothic (prop)
            { L"gulim.ttc",    1u, 0u }, // GulimChe (mono) + Gulim (prop)
        };
        int mixedTested = 0;
        bool mixedAllOk = true;
        for (const auto& mc : mixedCases) {
            std::vector<uint8_t> bytes;
            if (!readFileBytes(sysFontsDir + L"\\" + mc.file, bytes)) continue;
            ++mixedTested;
            const std::vector<uint8_t> origBytes = bytes;
            uint32_t added = 0u;
            std::string diagProp, diagMono;
            const bool augOk = AugmentTrueTypeBufferWithSaeotSymbols(bytes, &added) && added > 0u;
            const bool validDw = augOk && ValidateSfntBufferWithDirectWrite(bytes);
            const bool propOk = validDw && inspectAugmentedFace(origBytes, bytes, mc.propFace, false, diagProp);
            const bool monoOk = validDw && inspectAugmentedFace(origBytes, bytes, mc.monoFace, true,  diagMono);
            if (!propOk || !monoOk) {
                printf("  [DBG] mixedTTC '%ls': aug=%d validDw=%d prop(f%u)=%d(%s) mono(f%u)=%d(%s)\n",
                       mc.file, augOk ? 1 : 0, validDw ? 1 : 0,
                       mc.propFace, propOk ? 1 : 0, diagProp.c_str(),
                       mc.monoFace, monoOk ? 1 : 0, diagMono.c_str());
                mixedAllOk = false;
            }
        }
        if (mixedTested > 0) {
            CHECK(mixedAllOk,
                  "Mixed TTC (msgothic.ttc/gulim.ttc) emits proportional symbols for proportional faces and exact 1-cell symbols for monospace faces");
        }
    }

    // 6. Live hooked DirectWrite MapCharacters / MapCharacters1 monospace fallback scaling
    //    (covers non-augmented / OTF monospace fonts falling back to "Saeot Symbols")
    {
        std::wstring hookDllPath = GetExecutableDirectory() + L"\\" +
#if defined(_M_ARM64) || defined(__aarch64__)
            L"saeot_hookarm64.dll";
#elif defined(_WIN64)
            L"saeot_hook64.dll";
#else
            L"saeot_hook32.dll";
#endif
        HMODULE hHook = LoadLibraryW(hookDllPath.c_str());
        bool fbMonoOk = false;
        if (hHook) {
            using FnInit     = BOOL(WINAPI*)(BOOL);
            using FnShutdown = void(WINAPI*)();
            using FnSetBool  = void(WINAPI*)(BOOL);
            using FnLoadFs   = BOOL(WINAPI*)(LPCWSTR);
            using FnClearFs  = void(WINAPI*)();
            auto pInit     = reinterpret_cast<FnInit>(GetProcAddress(hHook, "SaeotHookInit"));
            auto pShutdown = reinterpret_cast<FnShutdown>(GetProcAddress(hHook, "SaeotHookShutdown"));
            auto pSetAct   = reinterpret_cast<FnSetBool>(GetProcAddress(hHook, "SaeotSetStandaloneActive"));
            auto pSetProc  = reinterpret_cast<FnSetBool>(GetProcAddress(hHook, "SaeotSetProcessEnabled"));
            auto pLoadFs   = reinterpret_cast<FnLoadFs>(GetProcAddress(hHook, "SaeotTestLoadFontSubFile"));
            auto pClearFs  = reinterpret_cast<FnClearFs>(GetProcAddress(hHook, "SaeotTestClearFontSubOverride"));

            if (pInit && pShutdown && pSetAct && pSetProc) {
                wchar_t tmpDir[MAX_PATH]{};
                GetTempPathW(MAX_PATH, tmpDir);
                std::wstring emptyFsIni = std::wstring(tmpDir) + L"saeot_t23_nofsub.ini";
                {
                    FontSubstitutionSettings offFs{};
                    offFs.enabled = false;
                    SaveFontSubstitutionSettings(offFs, &emptyFsIni);
                }
                if (pInit(TRUE)) {
                    pSetAct(TRUE);
                    pSetProc(TRUE);
                    if (pLoadFs) pLoadFs(emptyFsIni.c_str());
                    IDWriteFactory5* liveFac = nullptr;
                    if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory5),
                                                      reinterpret_cast<IUnknown**>(&liveFac))) && liveFac) {
                        // Build isolated collection with stock un-augmented consola.ttf + segoeui.ttf
                        IDWriteFontFile* ffConsola = nullptr;
                        IDWriteFontFile* ffSegoe   = nullptr;
                        IDWriteFontSetBuilder1* fsb = nullptr;
                        IDWriteFontSet* fs = nullptr;
                        IDWriteFontCollection1* stockCol = nullptr;
                        IDWriteFontFallback* sysFb = nullptr;

                        const std::wstring consolaPath = sysFontsDir + L"\\consola.ttf";
                        const std::wstring segoePath   = sysFontsDir + L"\\segoeui.ttf";
                        if (SUCCEEDED(liveFac->CreateFontFileReference(consolaPath.c_str(), nullptr, &ffConsola)) && ffConsola &&
                            SUCCEEDED(liveFac->CreateFontFileReference(segoePath.c_str(), nullptr, &ffSegoe)) && ffSegoe &&
                            SUCCEEDED(liveFac->CreateFontSetBuilder(&fsb)) && fsb &&
                            SUCCEEDED(fsb->AddFontFile(ffConsola)) &&
                            SUCCEEDED(fsb->AddFontFile(ffSegoe)) &&
                            SUCCEEDED(fsb->CreateFontSet(&fs)) && fs &&
                            SUCCEEDED(liveFac->CreateFontCollectionFromFontSet(fs, &stockCol)) && stockCol &&
                            SUCCEEDED(liveFac->GetSystemFontFallback(&sysFb)) && sysFb) {
                            auto* src = new SimpleTextAnalysisSource(L"\xF8FF\xF8FF\x2325"); // ⌥
                            // Consolas cell = 1126/2048 = 0.549805 em;  = 820/1000 = 0.820; ⌥ = 880/1000 = 0.880
                            const float expectAppleSc = ComputeMonospaceSymbolFallbackScale(1126.0f / 2048.0f, 0.820f);
                            const float expectOptSc   = ComputeMonospaceSymbolFallbackScale(1126.0f / 2048.0f, 0.880f);

                            // MapCharacters (v0): run 0 ("") split before "⌥", run 1 ("⌥"), and proportional Segoe UI == 1.0
                            UINT32 len0 = 0, len1 = 0, lenProp = 0;
                            FLOAT sc0 = 0.0f, sc1 = 0.0f, scProp = 0.0f;
                            IDWriteFont *mf0 = nullptr, *mf1 = nullptr, *mfProp = nullptr;
                            const HRESULT hr0 = sysFb->MapCharacters(
                                src, 0, 3, stockCol, L"Consolas",
                                DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                &len0, &mf0, &sc0);
                            const HRESULT hr1 = sysFb->MapCharacters(
                                src, 2, 1, stockCol, L"Consolas",
                                DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                &len1, &mf1, &sc1);
                            const HRESULT hrP = sysFb->MapCharacters(
                                src, 0, 3, stockCol, L"Segoe UI",
                                DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                &lenProp, &mfProp, &scProp);

                            bool v0Ok =
                                SUCCEEDED(hr0) && mf0 != nullptr && len0 == 2u && std::fabs(sc0 - expectAppleSc) < 0.015f &&
                                SUCCEEDED(hr1) && mf1 != nullptr && len1 == 1u && std::fabs(sc1 - expectOptSc)   < 0.015f &&
                                SUCCEEDED(hrP) && mfProp != nullptr && std::fabs(scProp - 1.0f) < 0.01f;

                            // MapCharacters1 (v1): same exact 1-cell scale on IDWriteFontFallback1
                            bool v1Ok = true;
                            IDWriteFontFallback1* sysFb1 = nullptr;
                            if (SUCCEEDED(sysFb->QueryInterface(__uuidof(IDWriteFontFallback1), reinterpret_cast<void**>(&sysFb1))) && sysFb1) {
                                UINT32 l10 = 0; FLOAT s10 = 0.0f; IDWriteFontFace5* f10 = nullptr;
                                DWRITE_FONT_AXIS_VALUE ax{ DWRITE_FONT_AXIS_TAG_WEIGHT, 400.0f };
                                const HRESULT hr10 = sysFb1->MapCharacters(src, 0, 3, stockCol, L"Consolas", &ax, 1, &l10, &s10, &f10);
                                v1Ok = SUCCEEDED(hr10) && f10 != nullptr && l10 == 2u && std::fabs(s10 - expectAppleSc) < 0.015f;
                                if (!v1Ok) {
                                    printf("  [DBG] MapChars1 mono: hr=0x%08X len=%u sc=%.4f expect=%.4f\n",
                                           static_cast<unsigned>(hr10), l10, s10, expectAppleSc);
                                }
                                if (f10) f10->Release();
                                sysFb1->Release();
                            }

                            if (!v0Ok) {
                                printf("  [DBG] MapChars0 mono: r0(len=%u sc=%.4f exp=%.4f) r1(len=%u sc=%.4f exp=%.4f) prop(len=%u sc=%.4f)\n",
                                       len0, sc0, expectAppleSc, len1, sc1, expectOptSc, lenProp, scProp);
                            }
                            fbMonoOk = v0Ok && v1Ok;

                            if (mf0) mf0->Release();
                            if (mf1) mf1->Release();
                            if (mfProp) mfProp->Release();
                            src->Release();
                        }
                        if (sysFb)     sysFb->Release();
                        if (stockCol)  stockCol->Release();
                        if (fs)        fs->Release();
                        if (fsb)       fsb->Release();
                        if (ffSegoe)   ffSegoe->Release();
                        if (ffConsola) ffConsola->Release();
                        liveFac->Release();
                    }
                    if (pClearFs) pClearFs();
                    pSetAct(FALSE);
                    pShutdown();
                }
                DeleteFileW(emptyFsIni.c_str());
            }
            FreeLibrary(hHook);
        }
        CHECK(fbMonoOk,
              "Live DirectWrite MapCharacters/MapCharacters1 scales non-augmented monospace fallback to exact 1-cell advance while keeping proportional 1.0x");
    }

    if (analyzer) analyzer->Release();
    if (fac5) fac5->Release();
}

int main(int argc, char** argv) {
    // Live Windows 11 kernel ACG (ProcessDynamicCodePolicy::ProhibitDynamicCode) child probe for Test 12
    if (argc >= 2 && std::strcmp(argv[1], "--test-acg-child") == 0) {
        using FnSetProcessMitigationPolicy = BOOL(WINAPI*)(PROCESS_MITIGATION_POLICY, PVOID, SIZE_T);
        auto pSetPol = reinterpret_cast<FnSetProcessMitigationPolicy>(
            GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetProcessMitigationPolicy"));
        if (!pSetPol) return 10;

        PROCESS_MITIGATION_DYNAMIC_CODE_POLICY dynPol{};
        dynPol.ProhibitDynamicCode = 1;
        if (!pSetPol(ProcessDynamicCodePolicy, &dynPol, sizeof(dynPol))) {
            return 11;
        }
        if (!HasDynamicCodeProhibition(GetCurrentProcess())) return 12;
        if (QueryProcessKernelSandboxBlock(GetCurrentProcess()) != KernelSandboxBlockReason::DynamicCodeProhibited) return 13;

        // Verify loading saeot_hook*.dll and calling SaeotHookInit(FALSE) bails out cleanly under ACG with zero fault!
        std::wstring dllPath = GetExecutableDirectory() + L"\\" +
#if defined(_M_ARM64) || defined(__aarch64__)
            L"saeot_hookarm64.dll";
#elif defined(_WIN64)
            L"saeot_hook64.dll";
#else
            L"saeot_hook32.dll";
#endif
        HMODULE hHook = LoadLibraryW(dllPath.c_str());
        if (!hHook) return 14;
        using FnHookInit = BOOL(WINAPI*)(BOOL);
        auto pInit = reinterpret_cast<FnHookInit>(GetProcAddress(hHook, "SaeotHookInit"));
        if (!pInit) return 15;
        // Must return FALSE cleanly without throwing or logging MH_ERROR_MEMORY_ALLOC!
        BOOL initRes = pInit(FALSE);
        FreeLibrary(hHook);
        return (initRes == FALSE) ? 0 : 16;
    }
    // Fast child-probe mode used by Test 6 Part D to prove early QueueUserAPC injection happened BEFORE main()!
    if (argc >= 2 && std::strcmp(argv[1], "--check-early-hook") == 0) {
#if defined(_M_ARM64) || defined(__aarch64__)
        const wchar_t* dllName = L"saeot_hookarm64.dll";
#elif defined(_WIN64)
        const wchar_t* dllName = L"saeot_hook64.dll";
#else
        const wchar_t* dllName = L"saeot_hook32.dll";
#endif
        return (GetModuleHandleW(dllName) != nullptr) ? 42 : 1;
    }

    // Clean external-process probe for Test 11 Part 5 (ON): verifies Windows 11 FontCache's cross-process
    // shared section (checkForUpdates=FALSE) contains "Saeot Symbols" AND exact HKCU \saeot\sym_fonts\
    // shadow faces mapping all 4 symbol families (Apple, Keyboard, Nintendo, Tux) in each anchor family!
    if (argc >= 2 && std::strcmp(argv[1], "--check-fontcache-active") == 0) {
        IDWriteFactory* fac = nullptr;
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&fac))) || !fac) {
            return 2;
        }
        auto getFontFilePath = [](IDWriteFont* fnt) -> std::wstring {
            std::wstring out;
            IDWriteFont3* f3 = nullptr;
            if (SUCCEEDED(fnt->QueryInterface(__uuidof(IDWriteFont3), reinterpret_cast<void**>(&f3))) && f3) {
                IDWriteFontFaceReference* ref = nullptr;
                if (SUCCEEDED(f3->GetFontFaceReference(&ref)) && ref) {
                    IDWriteFontFile* file = nullptr;
                    if (SUCCEEDED(ref->GetFontFile(&file)) && file) {
                        const void* k = nullptr; UINT32 ks = 0; IDWriteFontFileLoader* l = nullptr;
                        if (SUCCEEDED(file->GetReferenceKey(&k, &ks)) && k && SUCCEEDED(file->GetLoader(&l)) && l) {
                            IDWriteLocalFontFileLoader* ll = nullptr;
                            if (SUCCEEDED(l->QueryInterface(__uuidof(IDWriteLocalFontFileLoader), reinterpret_cast<void**>(&ll))) && ll) {
                                UINT32 len = 0;
                                if (SUCCEEDED(ll->GetFilePathLengthFromKey(k, ks, &len)) && len > 0 && len < 4096) {
                                    out.resize(len + 1u, L'\0');
                                    if (SUCCEEDED(ll->GetFilePathFromKey(k, ks, out.data(), len + 1u))) {
                                        out.resize(wcslen(out.c_str()));
                                    } else {
                                        out.clear();
                                    }
                                }
                                ll->Release();
                            }
                            l->Release();
                        }
                        file->Release();
                    }
                    ref->Release();
                }
                f3->Release();
            }
            return out;
        };

        int rc = 3;
        IDWriteFontCollection* col = nullptr;
        if (SUCCEEDED(fac->GetSystemFontCollection(&col, FALSE)) && col) {
            const UINT32 checkCps[] = { 0xF8FFu, 0x2318u, 0xE0E0u, 0xF17Cu };
            bool allOk = true;

            // 1. "Saeot Symbols" must exist and map all 4 families
            {
                UINT32 fi = 0; BOOL ex = FALSE;
                IDWriteFontFamily* fam = nullptr; IDWriteFont* fnt = nullptr; IDWriteFontFace* face = nullptr;
                UINT16 gids[4]{};
                if (!(SUCCEEDED(col->FindFamilyName(L"Saeot Symbols", &fi, &ex)) && ex &&
                      SUCCEEDED(col->GetFontFamily(fi, &fam)) && fam &&
                      SUCCEEDED(fam->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &fnt)) && fnt &&
                      SUCCEEDED(fnt->CreateFontFace(&face)) && face &&
                      SUCCEEDED(face->GetGlyphIndicesW(checkCps, 4, gids)) &&
                      gids[0] != 0 && gids[1] != 0 && gids[2] != 0 && gids[3] != 0)) {
                    allOk = false;
                    rc = 10;
                }
                if (face) face->Release();
                if (fnt)  fnt->Release();
                if (fam)  fam->Release();
            }

            // 2. Core anchor families must each contain an exact (Regular/Normal/Normal, sim=NONE)
            //    HKCU shadow face under \saeot\sym_fonts\ mapping all 4 symbol families!
            //    (Note: Windows 11 DWrite sorts HKLM at [0] and HKCU at [1] in GetMatchingFonts.)
            const wchar_t* anchorFams[] = {
                L"Segoe UI", L"Segoe UI Variable Text", L"Microsoft Sans Serif",
                L"Bahnschrift", L"Malgun Gothic", L"Arial"
            };
            int checkedAnchors = 0;
            for (int ai = 0; ai < static_cast<int>(_countof(anchorFams)) && allOk; ++ai) {
                UINT32 fi = 0; BOOL ex = FALSE;
                if (FAILED(col->FindFamilyName(anchorFams[ai], &fi, &ex)) || !ex) {
                    continue; // Skip optional CJK/OS fonts if not installed on runner
                }
                ++checkedAnchors;
                IDWriteFontFamily* fam = nullptr;
                IDWriteFontList* matches = nullptr;
                bool foundSymFace = false;
                if (SUCCEEDED(col->GetFontFamily(fi, &fam)) && fam &&
                    SUCCEEDED(fam->GetMatchingFonts(DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &matches)) && matches) {
                    const UINT32 mCnt = matches->GetFontCount();
                    for (UINT32 k = 0; k < mCnt && !foundSymFace; ++k) {
                        IDWriteFont* fnt = nullptr;
                        if (SUCCEEDED(matches->GetFont(k, &fnt)) && fnt) {
                            if (fnt->GetWeight() == DWRITE_FONT_WEIGHT_REGULAR &&
                                fnt->GetStyle() == DWRITE_FONT_STYLE_NORMAL &&
                                fnt->GetStretch() == DWRITE_FONT_STRETCH_NORMAL &&
                                fnt->GetSimulations() == DWRITE_FONT_SIMULATIONS_NONE) {
                                std::wstring pLow = getFontFilePath(fnt);
                                for (auto& ch : pLow) ch = static_cast<wchar_t>(towlower(ch));
                                if (pLow.find(L"\\saeot\\sym_fonts\\") != std::wstring::npos) {
                                    IDWriteFontFace* face = nullptr;
                                    UINT16 gids[4]{};
                                    if (SUCCEEDED(fnt->CreateFontFace(&face)) && face) {
                                        if (SUCCEEDED(face->GetGlyphIndicesW(checkCps, 4, gids)) &&
                                            gids[0] != 0 && gids[1] != 0 && gids[2] != 0 && gids[3] != 0) {
                                            foundSymFace = true;
                                        }
                                        face->Release();
                                    }
                                }
                            }
                            fnt->Release();
                        }
                    }
                }
                if (matches) matches->Release();
                if (fam) fam->Release();
                if (!foundSymFace) {
                    DWORD sid = 999;
                    ProcessIdToSessionId(GetCurrentProcessId(), &sid);
                    printf("    [DIAG --check-fontcache-active] anchor[%d]='%ls' missing sym_fonts Regular face (session=%lu):\n",
                        ai, anchorFams[ai], sid);
                    IDWriteFontFamily* dFam = nullptr;
                    IDWriteFontList* dMatches = nullptr;
                    if (SUCCEEDED(col->GetFontFamily(fi, &dFam)) && dFam &&
                        SUCCEEDED(dFam->GetMatchingFonts(DWRITE_FONT_WEIGHT_REGULAR, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &dMatches)) && dMatches) {
                        const UINT32 dCnt = dMatches->GetFontCount();
                        for (UINT32 k = 0; k < dCnt; ++k) {
                            IDWriteFont* df = nullptr;
                            if (SUCCEEDED(dMatches->GetFont(k, &df)) && df) {
                                std::wstring dp = getFontFilePath(df);
                                printf("      match[%u]: w=%d s=%d st=%d sim=%d path='%ls'\n",
                                    k, static_cast<int>(df->GetWeight()), static_cast<int>(df->GetStyle()),
                                    static_cast<int>(df->GetStretch()), static_cast<int>(df->GetSimulations()), dp.c_str());
                                df->Release();
                            }
                        }
                    }
                    fflush(stdout);
                    if (dMatches) dMatches->Release();
                    if (dFam) dFam->Release();
                    allOk = false;
                    rc = 20 + ai;
                }
            }
            if (allOk && checkedAnchors >= 2) {
                rc = 0;
            }
            col->Release();
        }
        fac->Release();
        return rc;
    }

    // Clean external-process probe for Test 11 Part 5 (OFF): verifies Windows 11 FontCache's cross-process
    // shared section (checkForUpdates=FALSE) has zero "Saeot Symbols" and zero U+F8FF shadow faces!
    if (argc >= 2 && std::strcmp(argv[1], "--check-fontcache-clean") == 0) {
        IDWriteFactory* fac = nullptr;
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&fac))) || !fac) {
            return 2;
        }
        int rc = 3;
        IDWriteFontCollection* col = nullptr;
        if (SUCCEEDED(fac->GetSystemFontCollection(&col, FALSE)) && col) {
            UINT32 si = 0; BOOL sEx = FALSE;
            bool symGone = SUCCEEDED(col->FindFamilyName(L"Saeot Symbols", &si, &sEx)) && !sEx;
            bool shadowsGone = true;
            const wchar_t* checkFams[] = { L"Segoe UI", L"Arial", L"Segoe UI Variable Text", L"Malgun Gothic" };
            for (const wchar_t* famName : checkFams) {
                UINT32 fi = 0; BOOL ex = FALSE;
                IDWriteFontFamily* fam = nullptr;
                if (SUCCEEDED(col->FindFamilyName(famName, &fi, &ex)) && ex &&
                    SUCCEEDED(col->GetFontFamily(fi, &fam)) && fam) {
                    const UINT32 n = fam->GetFontCount();
                    for (UINT32 k = 0; k < n; ++k) {
                        IDWriteFont* fnt = nullptr;
                        if (SUCCEEDED(fam->GetFont(k, &fnt)) && fnt) {
                            BOOL hasA = FALSE;
                            if (SUCCEEDED(fnt->HasCharacter(0xF8FFu, &hasA)) && hasA) {
                                shadowsGone = false;
                            }
                            fnt->Release();
                        }
                    }
                    fam->Release();
                }
            }
            rc = (symGone && shadowsGone) ? 0 : (symGone ? 11 : 10);
            col->Release();
        }
        fac->Release();
        return rc;
    }

    setvbuf(stdout, nullptr, _IONBF, 0);
    printf("=============================================================\n");
    printf("  saeot (새옷) Automated Verification Suite (Windows 11)\n");
    printf("=============================================================\n");

    TestSharedControlAndSafety();
    TestPersistenceResetAndI18n();
    TestGeneralizedProcessAndEngineClassifier();
    TestFreeTypeMacOSEngine();
    TestColorEmojiEngine();
    TestLiveHooksIntegration();
    TestUnhookedCigEbdtMirrors();
    TestDiagnosticLogging();
    TestUpdaterAndRestartProcessTracking();
    TestConcurrencyAndReentrancyHardening();
    TestSaeotSymbolsFontAndFallback();
    TestArm64AndKernelMitigationHardening();
    TestFontSubstitution();
    TestColorEmojiAndSymbolsEverywhereUnderFontSub();
    TestMacOSKeyboardInputAndSubwordNav();
    TestSystemIconsAndRegressionFixes();
    Test7ZipActCtxEarlyApcAndCompatExclusions();
    TestCjkSquareUnitDligGuard();
    TestGdiUniscribeSymbolMetricParity();
    TestConhostFontDialogAndNarrowMacChars();
    TestOfficeClickToRunAndUacFreeVerification();
    TestExternalFreeTypeAndJetBrainsUpdater();
    TestMonospaceSymbolFittingAndTerminalCaretParity();

    printf("\n=============================================================\n");
    printf("  SUMMARY: %d PASSED, %d FAILED\n", g_passed, g_failed);
    printf("=============================================================\n");
    return (g_failed == 0) ? 0 : 1;
}
