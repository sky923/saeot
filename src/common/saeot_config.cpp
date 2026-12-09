#include "saeot_config.h"
#include "saeot_i18n.h"
#include <shlobj.h>
#include <algorithm>
#include <cwctype>
#include <cstdio>

namespace saeot {

static std::wstring ToLower(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
    return s;
}

std::wstring GetExecutableDirectory() {
    wchar_t path[MAX_PATH] = {};
    DWORD len = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return L".";
    std::wstring s(path, len);
    size_t pos = s.find_last_of(L"\\/");
    return (pos == std::wstring::npos) ? L"." : s.substr(0, pos);
}

std::wstring GetSaeotDataDir() {
    wchar_t programData[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_COMMON_APPDATA, nullptr, 0, programData))) {
        std::wstring dir = std::wstring(programData) + L"\\" + kDataDirSubpath;
        CreateDirectoryW(dir.c_str(), nullptr);
        return dir;
    }
    return GetExecutableDirectory();
}

std::wstring GetSaeotUserDataDir() {
    wchar_t localAppData[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, localAppData))) {
        std::wstring dir = std::wstring(localAppData) + L"\\" + kDataDirSubpath;
        CreateDirectoryW(dir.c_str(), nullptr);
        return dir;
    }
    return GetSaeotDataDir();
}

static std::wstring GetUserConfigPath() {
    return GetSaeotUserDataDir() + L"\\saeot.ini";
}

static std::wstring GetSystemConfigPath() {
    return GetSaeotDataDir() + L"\\saeot.ini";
}

std::wstring GetDefaultConfigPath() {
    // Prefer user-writable %LOCALAPPDATA%\saeot\saeot.ini whenever present so settings saved
    // by non-elevated tray/CLI ALWAYS survive restarts, with seamless fallback to %ProgramData%\saeot\saeot.ini!
    std::wstring userPath = GetUserConfigPath();
    if (GetFileAttributesW(userPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        return userPath;
    }
    std::wstring sysPath = GetSystemConfigPath();
    if (GetFileAttributesW(sysPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        return sysPath;
    }
    return userPath;
}

std::wstring GetCurrentProcessNameLower() {
    wchar_t path[MAX_PATH] = {};
    DWORD len = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return L"";
    std::wstring full(path, len);
    size_t pos = full.find_last_of(L"\\/");
    std::wstring base = (pos == std::wstring::npos) ? full : full.substr(pos + 1);
    return ToLower(base);
}

static float ReadIniFloat(const wchar_t* section, const wchar_t* key, float defVal, const std::wstring& path) {
    wchar_t buf[64] = {};
    DWORD n = GetPrivateProfileStringW(section, key, L"", buf, 64, path.c_str());
    if (n == 0) return defVal;
    wchar_t* end = nullptr;
    float v = wcstof(buf, &end);
    return (end != buf) ? v : defVal;
}

static bool WriteIniFloat(const wchar_t* section, const wchar_t* key, float val, const std::wstring& path) {
    wchar_t buf[64] = {};
    swprintf_s(buf, L"%.3f", val);
    return WritePrivateProfileStringW(section, key, buf, path.c_str()) != FALSE;
}

static bool WriteIniUInt(const wchar_t* section, const wchar_t* key, uint32_t val, const std::wstring& path) {
    wchar_t buf[32] = {};
    swprintf_s(buf, L"%u", val);
    return WritePrivateProfileStringW(section, key, buf, path.c_str()) != FALSE;
}

static bool WriteConfigSingleFile(
    const std::wstring& iniPath,
    const SaeotConfig& config,
    const std::vector<std::wstring>& userExclusions,
    const SaeotGeneralSettings* general)
{
    bool ok = true;
    if (general) {
        ok &= WriteIniUInt(L"General", L"Enabled", general->enabled ? 1u : 0u, iniPath);
        ok &= (WritePrivateProfileStringW(L"General", L"Language",
            general->language.empty() ? L"auto" : general->language.c_str(), iniPath.c_str()) != FALSE);
    }

    ok &= WriteIniUInt(L"Rendering", L"Preset", config.preset, iniPath);
    ok &= WriteIniUInt(L"Rendering", L"RenderMode", config.renderMode, iniPath);
    ok &= WriteIniFloat(L"Rendering", L"StemDarkeningStrength", config.stemDarkeningStrength, iniPath);
    ok &= WriteIniFloat(L"Rendering", L"Gamma", config.gamma, iniPath);
    ok &= WriteIniFloat(L"Rendering", L"DarkTextContrast", config.darkTextContrast, iniPath);
    ok &= WriteIniFloat(L"Rendering", L"LightTextContrast", config.lightTextContrast, iniPath);
    ok &= WriteIniFloat(L"Rendering", L"LcdFilterStrength", config.lcdFilterStrength, iniPath);
    ok &= WriteIniUInt(L"Rendering", L"SubpixelPhases", config.subpixelPhases, iniPath);
    ok &= WriteIniUInt(L"Rendering", L"EnableColorEmoji", config.enableColorEmoji, iniPath);
    ok &= WriteIniUInt(L"Rendering", L"EnableTitlebarEmoji", config.enableTitlebarEmoji, iniPath);
    ok &= WriteIniUInt(L"Rendering", L"HintingMode", config.hintingMode, iniPath);
    ok &= WriteIniUInt(L"Rendering", L"LcdFilterMode", config.lcdFilterMode, iniPath);

    ok &= WriteIniUInt(L"Hooks", L"GDI", config.hookGdi, iniPath);
    ok &= WriteIniUInt(L"Hooks", L"DirectWrite", config.hookDirectWrite, iniPath);
    ok &= WriteIniUInt(L"Hooks", L"Direct2D", config.hookDirect2D, iniPath);
    ok &= WriteIniUInt(L"Hooks", L"GdiPlus", config.hookGdiPlus, iniPath);
    ok &= WriteIniUInt(L"Hooks", L"ForceDisableClearType", config.forceDisableClearType, iniPath);
    ok &= WriteIniUInt(L"Hooks", L"MinPpem", config.minPpem, iniPath);
    ok &= WriteIniUInt(L"Hooks", L"MaxPpem", config.maxPpem, iniPath);

    if (!userExclusions.empty()) {
        for (const auto& ex : userExclusions) {
            WritePrivateProfileStringW(L"ExcludeProcesses", ex.c_str(), L"1", iniPath.c_str());
        }
    }
    return ok;
}

bool LoadConfigFromIni(
    const std::wstring& iniPath,
    SaeotConfig& outConfig,
    std::vector<std::wstring>* outUserExclusions,
    SaeotGeneralSettings* outGeneral)
{
    if (outGeneral) {
        outGeneral->enabled = true;
        outGeneral->language = L"auto";
    }

    if (GetFileAttributesW(iniPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        outConfig = MakePresetConfig(kPresetMacOSSequoia);
        return false;
    }

    if (outGeneral) {
        outGeneral->enabled = (GetPrivateProfileIntW(L"General", L"Enabled", 1, iniPath.c_str()) != 0);
        wchar_t langBuf[64]{};
        GetPrivateProfileStringW(L"General", L"Language", L"auto", langBuf, 64, iniPath.c_str());
        outGeneral->language = langBuf[0] ? std::wstring(langBuf) : L"auto";
    }

    uint32_t preset = GetPrivateProfileIntW(L"Rendering", L"Preset", kPresetMacOSSequoia, iniPath.c_str());
    outConfig = MakePresetConfig(static_cast<SaeotPreset>(preset));

    outConfig.renderMode            = GetPrivateProfileIntW(L"Rendering", L"RenderMode", outConfig.renderMode, iniPath.c_str());
    outConfig.stemDarkeningStrength = ReadIniFloat(L"Rendering", L"StemDarkeningStrength", outConfig.stemDarkeningStrength, iniPath);
    outConfig.gamma                 = ReadIniFloat(L"Rendering", L"Gamma", outConfig.gamma, iniPath);
    outConfig.darkTextContrast      = ReadIniFloat(L"Rendering", L"DarkTextContrast", outConfig.darkTextContrast, iniPath);
    outConfig.lightTextContrast     = ReadIniFloat(L"Rendering", L"LightTextContrast", outConfig.lightTextContrast, iniPath);
    outConfig.lcdFilterStrength     = ReadIniFloat(L"Rendering", L"LcdFilterStrength", outConfig.lcdFilterStrength, iniPath);
    outConfig.subpixelPhases        = GetPrivateProfileIntW(L"Rendering", L"SubpixelPhases", outConfig.subpixelPhases, iniPath.c_str());

    outConfig.hookGdi               = GetPrivateProfileIntW(L"Hooks", L"GDI", outConfig.hookGdi, iniPath.c_str());
    outConfig.hookDirectWrite       = GetPrivateProfileIntW(L"Hooks", L"DirectWrite", outConfig.hookDirectWrite, iniPath.c_str());
    outConfig.hookDirect2D          = GetPrivateProfileIntW(L"Hooks", L"Direct2D", outConfig.hookDirect2D, iniPath.c_str());
    outConfig.hookGdiPlus           = GetPrivateProfileIntW(L"Hooks", L"GdiPlus", outConfig.hookGdiPlus, iniPath.c_str());
    outConfig.forceDisableClearType = GetPrivateProfileIntW(L"Hooks", L"ForceDisableClearType", outConfig.forceDisableClearType, iniPath.c_str());
    outConfig.minPpem               = GetPrivateProfileIntW(L"Hooks", L"MinPpem", outConfig.minPpem, iniPath.c_str());
    outConfig.maxPpem               = GetPrivateProfileIntW(L"Hooks", L"MaxPpem", outConfig.maxPpem, iniPath.c_str());
    outConfig.enableColorEmoji      = GetPrivateProfileIntW(L"Rendering", L"EnableColorEmoji", outConfig.enableColorEmoji, iniPath.c_str());
    outConfig.enableTitlebarEmoji   = GetPrivateProfileIntW(L"Rendering", L"EnableTitlebarEmoji", outConfig.enableTitlebarEmoji, iniPath.c_str());
    outConfig.hintingMode           = GetPrivateProfileIntW(L"Rendering", L"HintingMode", outConfig.hintingMode, iniPath.c_str());
    outConfig.lcdFilterMode         = GetPrivateProfileIntW(L"Rendering", L"LcdFilterMode", outConfig.lcdFilterMode, iniPath.c_str());

    // Clamp to safe physical bounds
    if (outConfig.renderMode > kRenderModeAliasedMono) {
        outConfig.renderMode = kRenderModeMacOSGrayscale;
    }
    if (outConfig.hintingMode > kHintingNormal) {
        outConfig.hintingMode = kHintingNone;
    }
    if (outConfig.lcdFilterMode > kLcdFilterNone) {
        outConfig.lcdFilterMode = kLcdFilterLight;
    }
    outConfig.stemDarkeningStrength = std::clamp(outConfig.stemDarkeningStrength, 0.0f, 1.5f);
    outConfig.gamma                 = std::clamp(outConfig.gamma, 1.0f, 2.6f);
    outConfig.darkTextContrast      = std::clamp(outConfig.darkTextContrast, 0.8f, 2.2f);
    outConfig.lightTextContrast     = std::clamp(outConfig.lightTextContrast, 0.7f, 1.6f);
    if (outConfig.subpixelPhases != 1 && outConfig.subpixelPhases != 2 &&
        outConfig.subpixelPhases != 4 && outConfig.subpixelPhases != 8) {
        outConfig.subpixelPhases = 4;
    }

    if (outUserExclusions) {
        outUserExclusions->clear();
        wchar_t sectionBuf[4096] = {};
        DWORD len = GetPrivateProfileSectionW(L"ExcludeProcesses", sectionBuf, 4096, iniPath.c_str());
        if (len > 0) {
            const wchar_t* p = sectionBuf;
            while (*p) {
                std::wstring entry(p);
                size_t eq = entry.find(L'=');
                if (eq != std::wstring::npos) {
                    entry = entry.substr(0, eq);
                }
                if (!entry.empty()) {
                    outUserExclusions->push_back(ToLower(entry));
                }
                p += wcslen(p) + 1;
            }
        }
    }

    return true;
}

bool SaveConfigToIni(
    const std::wstring& iniPath,
    const SaeotConfig& config,
    const std::vector<std::wstring>& userExclusions,
    const SaeotGeneralSettings* general)
{
    bool okPrimary = WriteConfigSingleFile(iniPath, config, userExclusions, general);

    // Mirror saves between user-writable %LOCALAPPDATA%\saeot\saeot.ini and %ProgramData%\saeot\saeot.ini
    // when saving to the default location so both Standard User UI and Elevated Service see identical settings!
    const std::wstring userPath = GetUserConfigPath();
    const std::wstring sysPath  = GetSystemConfigPath();
    if (_wcsicmp(iniPath.c_str(), userPath.c_str()) == 0 || _wcsicmp(iniPath.c_str(), sysPath.c_str()) == 0) {
        bool okUser = (_wcsicmp(iniPath.c_str(), userPath.c_str()) == 0)
            ? okPrimary
            : WriteConfigSingleFile(userPath, config, userExclusions, general);
        if (_wcsicmp(iniPath.c_str(), sysPath.c_str()) != 0) {
            WriteConfigSingleFile(sysPath, config, userExclusions, general); // Best-effort mirror to ProgramData
        }
        return okPrimary || okUser;
    }
    return okPrimary;
}

bool SaveEnabledStateToIni(bool enabled) {
    const std::wstring userPath = GetUserConfigPath();
    const std::wstring sysPath  = GetSystemConfigPath();
    bool ok1 = WriteIniUInt(L"General", L"Enabled", enabled ? 1u : 0u, userPath);
    bool ok2 = WriteIniUInt(L"General", L"Enabled", enabled ? 1u : 0u, sysPath);
    return ok1 || ok2;
}

bool SaveLanguageToIni(const std::wstring& langPref) {
    const wchar_t* val = langPref.empty() ? L"auto" : langPref.c_str();
    const std::wstring userPath = GetUserConfigPath();
    const std::wstring sysPath  = GetSystemConfigPath();
    bool ok1 = (WritePrivateProfileStringW(L"General", L"Language", val, userPath.c_str()) != FALSE);
    bool ok2 = (WritePrivateProfileStringW(L"General", L"Language", val, sysPath.c_str()) != FALSE);
    return ok1 || ok2;
}

std::wstring LoadLanguageFromIni() {
    std::wstring path = GetDefaultConfigPath();
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        return L"auto";
    }
    wchar_t buf[64]{};
    GetPrivateProfileStringW(L"General", L"Language", L"auto", buf, 64, path.c_str());
    return buf[0] ? std::wstring(buf) : L"auto";
}

SaeotConfig ResetConfigToDefaults(bool saveToDisk) {
    SaeotConfig def = MakePresetConfig(kPresetMacOSSequoia);
    if (saveToDisk) {
        SaeotConfig existing{};
        std::vector<std::wstring> exclusions;
        SaeotGeneralSettings gen{};
        LoadConfigFromIni(GetDefaultConfigPath(), existing, &exclusions, &gen);
        // Preserve user's language and exclusion list when resetting font rendering parameters
        SaveConfigToIni(GetDefaultConfigPath(), def, exclusions, &gen);
    }
    return def;
}

bool IsMandatoryExcludedProcess(const std::wstring& procNameLower) {
    static const wchar_t* kMandatoryExcludes[] = {
        L"system",
        L"registry",
        L"smss.exe",
        L"csrss.exe",
        L"wininit.exe",
        L"winlogon.exe",
        L"services.exe",
        L"lsass.exe",
        L"lsaiso.exe",
        L"svchost.exe",
        L"dwm.exe",
        L"fontdrvhost.exe",
        L"sihost.exe",
        L"ctfmon.exe",
        L"logonui.exe",
        L"taskmgr.exe",
        L"msmpeng.exe",
        L"nissrv.exe",
        L"securityhealthservice.exe",
        L"sgrmbroker.exe",
        L"audiodg.exe",
        L"conhost.exe",
        L"saeot_svc.exe",
        L"saeot_helper32.exe",
        L"saeot_cli.exe",
        L"saeot_tray.exe",
        L"saeot_tests.exe",
        L"easyanticheat.exe",
        L"beservice.exe",
        L"vgtray.exe",
        L"vgc.exe",
        // Headless CLI, build tools, indexers & background workers (never need GUI font hooks -> saves massive RAM/CPU)
        L"cmd.exe",
        L"pwsh.exe",
        L"powershell.exe",
        L"git.exe",
        L"p4.exe",
        L"svn.exe",
        L"hg.exe",
        L"ssh.exe",
        L"node.exe",
        L"python.exe",
        L"pythonw.exe",
        L"cl.exe",
        L"link.exe",
        L"lib.exe",
        L"ninja.exe",
        L"cmake.exe",
        L"msbuild.exe",
        L"mspdbsrv.exe",
        L"searchindexer.exe",
        L"searchprotocolhost.exe",
        L"searchfilterhost.exe",
        L"runtimebroker.exe",
        L"backgroundtaskhost.exe",
        L"wmiprvse.exe",
        L"dllhost.exe",
        L"tiworker.exe",
        L"trustedinstaller.exe",
        L"mousocoreworker.exe",
        L"smartscreen.exe",
        L"msiexec.exe",
        L"spoolsv.exe",
        L"werfault.exe",
        L"wermgr.exe"
    };

    for (const wchar_t* name : kMandatoryExcludes) {
        if (procNameLower == name) return true;
    }
    return false;
}

bool IsProcessExcluded(const std::wstring& procNameLower, const std::vector<std::wstring>& userExclusions) {
    if (IsMandatoryExcludedProcess(procNameLower)) return true;
    for (const auto& ex : userExclusions) {
        if (procNameLower == ex) return true;
    }
    return false;
}

std::wstring PresetToName(SaeotPreset preset) {
    switch (preset) {
        case kPresetMacOSSequoia: return i18n::Tr("preset.sequoia");
        case kPresetMacOSLight:   return i18n::Tr("preset.light");
        case kPresetMacOSStrong:  return i18n::Tr("preset.strong");
        case kPresetMacOSClassic: return i18n::Tr("preset.classic");
        case kPresetCustom:       return i18n::Tr("preset.custom");
        default:                  return i18n::Tr("preset.custom");
    }
}

std::wstring RenderModeToName(SaeotRenderMode mode) {
    switch (mode) {
        case kRenderModeMacOSGrayscale:     return i18n::Tr("pixel.grayscale");
        case kRenderModeMacOSClassicLCD:    return i18n::Tr("pixel.rgb");
        case kRenderModeMacOSClassicLCDBGR: return i18n::Tr("pixel.bgr");
        case kRenderModeAliasedMono:        return i18n::Tr("pixel.aliased");
        case kRenderModeWindowsNative:      return i18n::Tr("pixel.native");
        default:                            return i18n::Tr("pixel.grayscale");
    }
}

std::wstring HintingModeToName(SaeotHintingMode mode) {
    switch (mode) {
        case kHintingNone:   return i18n::Tr("hinting.none");
        case kHintingLight:  return i18n::Tr("hinting.light");
        case kHintingNormal: return i18n::Tr("hinting.normal");
        default:             return i18n::Tr("hinting.none");
    }
}

std::wstring LcdFilterModeToName(SaeotLcdFilterMode mode) {
    switch (mode) {
        case kLcdFilterLight:   return i18n::Tr("lcdfilter.light");
        case kLcdFilterDefault: return i18n::Tr("lcdfilter.default");
        case kLcdFilterNone:    return i18n::Tr("lcdfilter.none");
        default:                return i18n::Tr("lcdfilter.light");
    }
}

} // namespace saeot
