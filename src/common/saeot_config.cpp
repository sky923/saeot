#include "saeot_config.h"
#include "saeot_i18n.h"
#include "saeot_safety.h"
#include <shlobj.h>
#include <algorithm>
#include <cwctype>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <unordered_map>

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
        ok &= WriteIniUInt(L"General", L"ApplyToTray", general->applyToTray ? 1u : 0u, iniPath);
        ok &= WriteIniUInt(L"General", L"EnableTraceLog", general->enableTraceLog ? 1u : 0u, iniPath);
        std::wstring normTheme = NormalizeUiThemePreference(general->uiTheme);
        ok &= (WritePrivateProfileStringW(L"General", L"UiTheme",
            normTheme.empty() ? L"auto" : normTheme.c_str(), iniPath.c_str()) != FALSE);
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
    ok &= WriteIniUInt(L"Rendering", L"IgnoreEmbeddedBitmaps", config.ignoreEmbeddedBitmaps ? 1u : 0u, iniPath);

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
        outGeneral->enabled        = true;
        outGeneral->language       = L"auto";
        outGeneral->applyToTray    = true;
        outGeneral->enableTraceLog = false;
        outGeneral->uiTheme        = L"auto";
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
        outGeneral->applyToTray = (GetPrivateProfileIntW(L"General", L"ApplyToTray", 1, iniPath.c_str()) != 0);
        outGeneral->enableTraceLog = (GetPrivateProfileIntW(L"General", L"EnableTraceLog", 0, iniPath.c_str()) != 0);
        wchar_t themeBuf[64]{};
        GetPrivateProfileStringW(L"General", L"UiTheme", L"auto", themeBuf, 64, iniPath.c_str());
        std::wstring normTheme = NormalizeUiThemePreference(themeBuf);
        outGeneral->uiTheme = normTheme.empty() ? L"auto" : normTheme;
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
    outConfig.ignoreEmbeddedBitmaps = GetPrivateProfileIntW(L"Rendering", L"IgnoreEmbeddedBitmaps", outConfig.ignoreEmbeddedBitmaps, iniPath.c_str()) ? 1u : 0u;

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

std::wstring NormalizeUiThemePreference(const std::wstring& rawPref) {
    std::wstring low = ToLower(rawPref);
    if (low == L"auto" || low == L"system" || low == L"default") return L"auto";
    if (low == L"light") return L"light";
    if (low == L"dark")  return L"dark";
    return L"";
}

bool SaveUiThemeToIni(const std::wstring& themePref) {
    std::wstring norm = NormalizeUiThemePreference(themePref);
    const wchar_t* val = norm.empty() ? L"auto" : norm.c_str();
    const std::wstring userPath = GetUserConfigPath();
    const std::wstring sysPath  = GetSystemConfigPath();
    bool ok1 = (WritePrivateProfileStringW(L"General", L"UiTheme", val, userPath.c_str()) != FALSE);
    bool ok2 = (WritePrivateProfileStringW(L"General", L"UiTheme", val, sysPath.c_str()) != FALSE);
    return ok1 || ok2;
}

std::wstring LoadUiThemeFromIni() {
    std::wstring path = GetDefaultConfigPath();
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        return L"auto";
    }
    wchar_t buf[64]{};
    GetPrivateProfileStringW(L"General", L"UiTheme", L"auto", buf, 64, path.c_str());
    std::wstring norm = NormalizeUiThemePreference(buf);
    return norm.empty() ? L"auto" : norm;
}

static bool ReadPersonalizeDwordIsDark(const wchar_t* valueName) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                      0, KEY_READ, &hKey) == ERROR_SUCCESS)
    {
        DWORD val = 1;
        DWORD sz = sizeof(val);
        DWORD type = 0;
        LONG rc = RegQueryValueExW(hKey, valueName, nullptr, &type, reinterpret_cast<LPBYTE>(&val), &sz);
        RegCloseKey(hKey);
        if (rc == ERROR_SUCCESS && type == REG_DWORD) {
            return val == 0;
        }
    }
    return false;
}

bool IsSystemAppsDarkTheme() {
    return ReadPersonalizeDwordIsDark(L"AppsUseLightTheme");
}

bool IsSystemTaskbarDarkTheme() {
    return ReadPersonalizeDwordIsDark(L"SystemUsesLightTheme");
}

bool ResolveEffectiveUiDarkMode(const std::wstring& themePref, bool forTrayMenu) {
    std::wstring norm = NormalizeUiThemePreference(themePref);
    if (norm == L"dark")  return true;
    if (norm == L"light") return false;
    return forTrayMenu ? IsSystemTaskbarDarkTheme() : IsSystemAppsDarkTheme();
}

std::wstring UiThemeToName(const std::wstring& themePref) {
    std::wstring norm = NormalizeUiThemePreference(themePref);
    if (norm == L"light") return i18n::Tr("theme.light");
    if (norm == L"dark")  return i18n::Tr("theme.dark");
    return i18n::Tr("theme.auto");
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

static bool EndsWithLower(const std::wstring& s, const wchar_t* suffix) noexcept {
    const size_t n = wcslen(suffix);
    return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

static bool IsSharedContainerFolderName(const std::wstring& leafLower) noexcept {
    static const wchar_t* kSharedContainers[] = {
        L"windows", L"system32", L"syswow64",
        L"program files", L"program files (x86)", L"programdata",
        L"users", L"common", L"steamapps", L"steam", L"epic games",
        L"games", L"appdata", L"local", L"roaming", L"temp", L"tmp"
    };
    for (const wchar_t* name : kSharedContainers) {
        if (leafLower == name) return true;
    }
    return false;
}

static bool DirContainsAntiCheatMarkers(const std::wstring& dirPath) {
    static std::mutex s_acDirCacheMutex;
    static std::unordered_map<std::wstring, bool> s_acDirCache;

    std::wstring key = ToLower(dirPath);
    {
        std::lock_guard<std::mutex> lock(s_acDirCacheMutex);
        auto it = s_acDirCache.find(key);
        if (it != s_acDirCache.end()) {
            return it->second;
        }
    }

    auto hasDir = [&](const wchar_t* sub) -> bool {
        std::wstring p = dirPath + L"\\" + sub;
        DWORD a = GetFileAttributesW(p.c_str());
        return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
    };
    auto hasFile = [&](const wchar_t* sub) -> bool {
        std::wstring p = dirPath + L"\\" + sub;
        DWORD a = GetFileAttributesW(p.c_str());
        return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) == 0;
    };

    bool found =
        hasDir(L"BattlEye") ||
        hasDir(L"EasyAntiCheat") ||
        hasDir(L"EasyAntiCheat_EOS") ||
        hasDir(L"GameGuard") ||
        hasDir(L"XIGNCODE") ||
        hasDir(L"EAAntiCheat") ||
        hasDir(L"AntiCheatExpert") ||
        hasFile(L"BEClient_x64.dll") ||
        hasFile(L"BEClient.dll") ||
        hasFile(L"BEService_x64.exe") ||
        hasFile(L"BEService.exe") ||
        hasFile(L"EasyAntiCheat_x64.dll") ||
        hasFile(L"EasyAntiCheat_x86.dll") ||
        hasFile(L"start_protected_game.exe") ||
        hasFile(L"EAAntiCheat.GameServiceLauncher.exe");

    {
        std::lock_guard<std::mutex> lock(s_acDirCacheMutex);
        if (s_acDirCache.size() > 512) {
            s_acDirCache.clear();
        }
        s_acDirCache[std::move(key)] = found;
    }
    return found;
}

bool IsAntiCheatProcessName(const std::wstring& procNameLower) {
    if (procNameLower.empty()) return false;

    static const wchar_t* kAntiCheatExact[] = {
        // BattlEye (services, clients, launchers)
        L"beservice.exe",
        L"beservice_x64.exe",
        L"beclient.exe",
        L"beclient_x64.exe",
        L"belauncher.exe",
        L"battleye.exe",
        L"arma3battleye.exe",
        // PUBG / Krafton / Zakynthos / Wellbia / Uncheater
        L"execpubg.exe",
        L"tslgame.exe",
        L"tslgame_be.exe",
        L"tslgame_zk.exe",
        L"tslgame_uc.exe",
        L"zksvc.exe",
        L"ucsvc.exe",
        // EasyAntiCheat / EOS
        L"easyanticheat.exe",
        L"easyanticheat_eos.exe",
        L"easyanticheat_setup.exe",
        L"easyanticheat_eos_setup.exe",
        L"start_protected_game.exe",
        L"eac_launcher.exe",
        // Riot Vanguard
        L"vgtray.exe",
        L"vgc.exe",
        L"vgm.exe",
        L"valorant-win64-shipping.exe",
        L"valorant.exe",
        // FACEIT / ESEA
        L"faceit.exe",
        L"faceitclient.exe",
        L"faceitservice.exe",
        L"eseaclient.exe",
        // EA AntiCheat (Javelin)
        L"eaanticheat.gameservice.exe",
        L"eaanticheat.gameservicelauncher.exe",
        L"eaanticheat.installer.exe",
        // Tencent ACE / SGuard
        L"sguard64.exe",
        L"sguardsvc64.exe",
        L"ace-tray.exe",
        L"ace-guard.exe",
        // nProtect GameGuard / XIGNCODE / Nexon Game Security
        L"gamemon.des",
        L"gamemon64.des",
        L"gameguard.des",
        L"xhunter1.exe",
        L"xxd-0.xem",
        L"blackcipher.aes",
        L"blackcipher64.aes",
        L"nexonguard.exe",
        L"ngm.exe"
    };
    for (const wchar_t* name : kAntiCheatExact) {
        if (procNameLower == name) return true;
    }

    // Generalized anti-cheat launcher suffixes (*_be.exe for all BattlEye games, *_eac.exe, *_zk.exe, *_uc.exe)
    if (EndsWithLower(procNameLower, L"_be.exe") ||
        EndsWithLower(procNameLower, L"_be_x64.exe") ||
        EndsWithLower(procNameLower, L"_eac.exe") ||
        EndsWithLower(procNameLower, L"_eac_eos.exe") ||
        EndsWithLower(procNameLower, L"_zk.exe") ||
        EndsWithLower(procNameLower, L"_uc.exe")) {
        return true;
    }

    // Generalized anti-cheat keyword match
    if (procNameLower.find(L"battleye") != std::wstring::npos ||
        procNameLower.find(L"easyanticheat") != std::wstring::npos ||
        procNameLower.find(L"anticheat") != std::wstring::npos ||
        procNameLower.find(L"gameguard") != std::wstring::npos ||
        procNameLower.find(L"xigncode") != std::wstring::npos ||
        procNameLower.find(L"wellbia") != std::wstring::npos ||
        procNameLower.find(L"vanguard") != std::wstring::npos) {
        return true;
    }

    return false;
}

bool IsAntiCheatProtectedImagePath(const std::wstring& fullExePath) {
    if (fullExePath.empty()) return false;

    std::wstring pathLower = ToLower(fullExePath);
    for (wchar_t& ch : pathLower) {
        if (ch == L'/') ch = L'\\';
    }

    // Check basename first
    size_t lastSlash = pathLower.find_last_of(L'\\');
    std::wstring baseLower = (lastSlash == std::wstring::npos) ? pathLower : pathLower.substr(lastSlash + 1);
    if (IsAntiCheatProcessName(baseLower)) {
        return true;
    }

    // Check known anti-cheat path segments
    static const wchar_t* kAntiCheatPathSegments[] = {
        L"\\battleye\\",
        L"\\easyanticheat\\",
        L"\\easyanticheat_eos\\",
        L"\\riot vanguard\\",
        L"\\eaanticheat\\",
        L"\\gameguard\\",
        L"\\xigncode\\",
        L"\\wellbia\\",
        L"\\anticheatexpert\\",
        L"\\faceit ac\\"
    };
    for (const wchar_t* seg : kAntiCheatPathSegments) {
        if (pathLower.find(seg) != std::wstring::npos) {
            return true;
        }
    }

    if (lastSlash == std::wstring::npos || lastSlash < 3) {
        return false;
    }

    // Check sibling BattlEye / EAC launcher next to this game executable (e.g. FooGame.exe -> FooGame_BE.exe)
    std::wstring curDir = fullExePath.substr(0, lastSlash);
    for (wchar_t& ch : curDir) {
        if (ch == L'/') ch = L'\\';
    }
    if (EndsWithLower(baseLower, L".exe") && baseLower.size() > 4) {
        std::wstring stem = fullExePath.substr(lastSlash + 1, fullExePath.size() - lastSlash - 5);
        std::wstring sibBe  = curDir + L"\\" + stem + L"_BE.exe";
        std::wstring sibEac = curDir + L"\\" + stem + L"_EAC.exe";
        DWORD aBe  = GetFileAttributesW(sibBe.c_str());
        DWORD aEac = GetFileAttributesW(sibEac.c_str());
        if ((aBe != INVALID_FILE_ATTRIBUTES && (aBe & FILE_ATTRIBUTE_DIRECTORY) == 0) ||
            (aEac != INVALID_FILE_ATTRIBUTES && (aEac & FILE_ATTRIBUTE_DIRECTORY) == 0)) {
            return true;
        }
    }

    // Inspect executable's folder and up to 2 game-root parent folders (never climbing into shared OS/store roots)
    std::wstring walk = curDir;
    for (int level = 0; level < 3; ++level) {
        if (walk.size() <= 3) break;
        size_t sl = walk.find_last_of(L'\\');
        std::wstring leafLower = ToLower(sl == std::wstring::npos ? walk : walk.substr(sl + 1));
        if (IsSharedContainerFolderName(leafLower)) {
            break;
        }
        if (DirContainsAntiCheatMarkers(walk)) {
            return true;
        }
        if (sl == std::wstring::npos || sl <= 2) break;
        walk = walk.substr(0, sl);
    }

    return false;
}

bool IsMandatoryExcludedProcess(const std::wstring& procNameLower) {
    if (IsAntiCheatProcessName(procNameLower)) return true;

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
        L"lockapp.exe",
        L"taskhostw.exe",
        L"taskmgr.exe",
        L"nvdisplay.container.exe",
        L"atieclxx.exe",
        L"msmpeng.exe",
        L"nissrv.exe",
        L"securityhealthservice.exe",
        L"sgrmbroker.exe",
        L"audiodg.exe",
        L"saeot_svc.exe",
        L"saeot_helper32.exe",
        L"saeot_cli.exe",
        L"saeot_tray.exe",
        L"saeot_setup.exe",
        L"saeot_tests.exe",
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

bool IsConsoleHostProcessName(const std::wstring& procNameLower) noexcept {
    return procNameLower == L"conhost.exe" || procNameLower == L"openconsole.exe";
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

namespace {

inline uint16_t ReadBE16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}

inline uint32_t ReadBE32(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8)  |
           static_cast<uint32_t>(p[3]);
}

constexpr uint32_t MakeTagBE(char a, char b, char c, char d) noexcept {
    return (static_cast<uint32_t>(static_cast<uint8_t>(a)) << 24) |
           (static_cast<uint32_t>(static_cast<uint8_t>(b)) << 16) |
           (static_cast<uint32_t>(static_cast<uint8_t>(c)) << 8)  |
           static_cast<uint32_t>(static_cast<uint8_t>(d));
}

bool ScanSfntTableDirForEbdt(std::ifstream& ifs, uint64_t offset, uint64_t fileSize,
                             bool& outHasEbdt, bool& outHasEblc, bool& outIsColorFont) {
    if (offset + 12 > fileSize) return false;
    ifs.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    uint8_t hdr[12]{};
    if (!ifs.read(reinterpret_cast<char*>(hdr), 12)) return false;

    const uint32_t sfntVer = ReadBE32(hdr);
    if (sfntVer != 0x00010000u && sfntVer != MakeTagBE('O', 'T', 'T', 'O') &&
        sfntVer != MakeTagBE('t', 'r', 'u', 'e')) {
        return false;
    }

    const uint16_t numTables = ReadBE16(hdr + 4);
    if (numTables == 0 || numTables > 256) return false;
    if (offset + 12 + static_cast<uint64_t>(numTables) * 16 > fileSize) return false;

    std::vector<uint8_t> dir(static_cast<size_t>(numTables) * 16u);
    if (!ifs.read(reinterpret_cast<char*>(dir.data()), static_cast<std::streamsize>(dir.size()))) {
        return false;
    }

    for (uint16_t i = 0; i < numTables; ++i) {
        const uint32_t tag = ReadBE32(dir.data() + static_cast<size_t>(i) * 16u);
        if (tag == MakeTagBE('E', 'B', 'D', 'T') || tag == MakeTagBE('b', 'd', 'a', 't')) {
            outHasEbdt = true;
        } else if (tag == MakeTagBE('E', 'B', 'L', 'C') || tag == MakeTagBE('E', 'B', 'S', 'C') ||
                   tag == MakeTagBE('b', 'l', 'o', 'c')) {
            outHasEblc = true;
        } else if (tag == MakeTagBE('C', 'B', 'D', 'T') || tag == MakeTagBE('C', 'B', 'L', 'C') ||
                   tag == MakeTagBE('C', 'O', 'L', 'R') || tag == MakeTagBE('s', 'b', 'i', 'x') ||
                   tag == MakeTagBE('S', 'V', 'G', ' ')) {
            outIsColorFont = true;
        }
    }
    return true;
}

void ScanFontDirForEbdt(const std::wstring& dir, std::vector<EbdtFontInfo>& outList) {
    if (dir.empty()) return;
    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;

    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        std::wstring fname(fd.cFileName);
        std::wstring low = ToLower(fname);
        const bool isFont =
            (low.size() > 4 && (low.compare(low.size() - 4, 4, L".ttf") == 0 ||
                                low.compare(low.size() - 4, 4, L".ttc") == 0 ||
                                low.compare(low.size() - 4, 4, L".otf") == 0));
        if (!isFont) continue;

        EbdtFontInfo info{};
        if (InspectFontFileForEbdt(dir + L"\\" + fname, &info)) {
            outList.push_back(std::move(info));
        }
    } while (FindNextFileW(hFind, &fd));

    FindClose(hFind);
}

} // namespace

bool InspectFontFileForEbdt(const std::wstring& filePath, EbdtFontInfo* outInfo) {
    std::ifstream ifs(filePath, std::ios::binary | std::ios::ate);
    if (!ifs.is_open()) return false;
    const std::streamoff endPos = ifs.tellg();
    if (endPos < 16) return false;
    const uint64_t fileSize = static_cast<uint64_t>(endPos);

    ifs.seekg(0, std::ios::beg);
    uint8_t magic[12]{};
    if (!ifs.read(reinterpret_cast<char*>(magic), 12)) return false;

    bool hasEbdt = false;
    bool hasEblc = false;
    bool isColor = false;
    uint32_t subFaces = 1;

    if (ReadBE32(magic) == MakeTagBE('t', 't', 'c', 'f')) {
        const uint32_t numFonts = ReadBE32(magic + 8);
        if (numFonts == 0 || numFonts > 64) return false;
        if (12ULL + static_cast<uint64_t>(numFonts) * 4ULL > fileSize) return false;
        subFaces = numFonts;
        std::vector<uint8_t> offBuf(static_cast<size_t>(numFonts) * 4u);
        if (!ifs.read(reinterpret_cast<char*>(offBuf.data()), static_cast<std::streamsize>(offBuf.size()))) {
            return false;
        }
        for (uint32_t i = 0; i < numFonts; ++i) {
            const uint32_t faceOff = ReadBE32(offBuf.data() + static_cast<size_t>(i) * 4u);
            ScanSfntTableDirForEbdt(ifs, faceOff, fileSize, hasEbdt, hasEblc, isColor);
        }
    } else {
        ScanSfntTableDirForEbdt(ifs, 0, fileSize, hasEbdt, hasEblc, isColor);
    }

    if (isColor || (!hasEbdt && !hasEblc)) {
        return false;
    }

    if (outInfo) {
        size_t sl = filePath.find_last_of(L"\\/");
        outInfo->fileName     = (sl == std::wstring::npos) ? filePath : filePath.substr(sl + 1);
        outInfo->fullPath     = filePath;
        outInfo->subFaceCount = subFaces;
        outInfo->hasEbdt      = hasEbdt;
        outInfo->hasEblc      = hasEblc;
    }
    return true;
}

std::vector<EbdtFontInfo> EnumerateSystemEbdtFonts() {
    std::vector<EbdtFontInfo> results;

    wchar_t winDir[MAX_PATH]{};
    if (GetWindowsDirectoryW(winDir, MAX_PATH) > 0) {
        ScanFontDirForEbdt(std::wstring(winDir) + L"\\Fonts", results);
    } else {
        ScanFontDirForEbdt(L"C:\\Windows\\Fonts", results);
    }

    wchar_t localAppData[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, localAppData))) {
        ScanFontDirForEbdt(std::wstring(localAppData) + L"\\Microsoft\\Windows\\Fonts", results);
    }

    std::sort(results.begin(), results.end(), [](const EbdtFontInfo& a, const EbdtFontInfo& b) {
        return ToLower(a.fileName) < ToLower(b.fileName);
    });
    return results;
}

namespace {

inline void WriteBE16(uint8_t* p, uint16_t v) noexcept {
    p[0] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    p[1] = static_cast<uint8_t>(v & 0xFFu);
}

inline void WriteBE32(uint8_t* p, uint32_t v) noexcept {
    p[0] = static_cast<uint8_t>((v >> 24) & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    p[2] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    p[3] = static_cast<uint8_t>(v & 0xFFu);
}

inline bool IsEbdtTableTagBE(uint32_t tag) noexcept {
    return tag == MakeTagBE('E', 'B', 'D', 'T') ||
           tag == MakeTagBE('E', 'B', 'L', 'C') ||
           tag == MakeTagBE('E', 'B', 'S', 'C') ||
           tag == MakeTagBE('b', 'd', 'a', 't') ||
           tag == MakeTagBE('b', 'l', 'o', 'c');
}

inline bool IsColorFontTableTagBE(uint32_t tag) noexcept {
    return tag == MakeTagBE('C', 'B', 'D', 'T') ||
           tag == MakeTagBE('C', 'B', 'L', 'C') ||
           tag == MakeTagBE('C', 'O', 'L', 'R') ||
           tag == MakeTagBE('s', 'b', 'i', 'x') ||
           tag == MakeTagBE('S', 'V', 'G', ' ');
}

inline bool IsOutlineTableTagBE(uint32_t tag) noexcept {
    return tag == MakeTagBE('g', 'l', 'y', 'f') ||
           tag == MakeTagBE('C', 'F', 'F', ' ') ||
           tag == MakeTagBE('C', 'F', 'F', '2');
}

uint32_t ComputeOpenTypeChecksum(const uint8_t* data, size_t len) noexcept {
    uint32_t sum = 0;
    size_t i = 0;
    for (; i + 4 <= len; i += 4) {
        sum += ReadBE32(data + i);
    }
    if (i < len) {
        uint8_t tail[4]{};
        for (size_t k = 0; i + k < len; ++k) {
            tail[k] = data[i + k];
        }
        sum += ReadBE32(tail);
    }
    return sum;
}

constexpr uint64_t kEbdtMirrorHashSalt   = 0xEBD7CACE00000002ULL; // v2: EBDT stripped + gasp 0x000A (unhinted symmetric)
constexpr uint64_t kUnhintMirrorHashSalt = 0x04117CA5E0000001ULL; // v1: gasp 0x000A (unhinted symmetric TrueType)

uint64_t HashWideStringAndMeta(const std::wstring& pathLower, uint64_t fileSize, uint32_t ftLow, uint32_t ftHigh, uint64_t salt) noexcept {
    uint64_t h = 14695981039346656037ULL ^ salt;
    auto mix = [&](const void* data, size_t len) {
        const uint8_t* p = static_cast<const uint8_t*>(data);
        for (size_t i = 0; i < len; ++i) {
            h ^= p[i];
            h *= 1099511628211ULL;
        }
    };
    mix(pathLower.data(), pathLower.size() * sizeof(wchar_t));
    mix(&fileSize, sizeof(fileSize));
    mix(&ftLow, sizeof(ftLow));
    mix(&ftHigh, sizeof(ftHigh));
    return h;
}

bool IsPathInsideMirrorCache(const std::wstring& pathLower) {
    return pathLower.find(L"\\saeot\\ebdt_cache\\") != std::wstring::npos ||
           pathLower.find(L"\\saeot\\unhint_cache\\") != std::wstring::npos;
}

bool TryWriteFontMirrorAtomic(const std::wstring& dir, const std::wstring& fileName,
                              const std::vector<uint8_t>& bytes, std::wstring& outPath,
                              bool (*verifyFn)(const std::wstring&),
                              bool forceOverwrite = false) {
    if (dir.empty()) return false;
    CreateDirectoryW(dir.c_str(), nullptr);
    GrantAppContainerReadExecuteAcl(dir);

    std::wstring finalPath = dir + L"\\" + fileName;
    if (!forceOverwrite && GetFileAttributesW(finalPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        outPath = finalPath;
        return true;
    }

    wchar_t tmpSuffix[64]{};
    swprintf_s(tmpSuffix, L".tmp.%lu.%lu", GetCurrentProcessId(), GetCurrentThreadId());
    std::wstring tmpPath = finalPath + tmpSuffix;

    HANDLE hOut = CreateFileW(
        tmpPath.c_str(),
        GENERIC_WRITE,
        0,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (hOut == INVALID_HANDLE_VALUE) {
        return false;
    }

    bool writeOk = true;
    size_t offset = 0;
    while (offset < bytes.size()) {
        DWORD chunk = static_cast<DWORD>(std::min<size_t>(bytes.size() - offset, 1024u * 1024u));
        DWORD written = 0;
        if (!WriteFile(hOut, bytes.data() + offset, chunk, &written, nullptr) || written != chunk) {
            writeOk = false;
            break;
        }
        offset += chunk;
    }
    CloseHandle(hOut);

    if (!writeOk) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }

    GrantAppContainerReadExecuteAcl(tmpPath);
    if (!MoveFileExW(tmpPath.c_str(), finalPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmpPath.c_str());
        // Another process (e.g. Chromium renderer) may have finalPath mapped read-only right now;
        // re-apply ACLs and reuse it if it is already verified valid.
        if (GetFileAttributesW(finalPath.c_str()) != INVALID_FILE_ATTRIBUTES &&
            (!verifyFn || verifyFn(finalPath))) {
            GrantAppContainerReadExecuteAcl(finalPath);
            outPath = finalPath;
            return true;
        }
        return false;
    }

    GrantAppContainerReadExecuteAcl(finalPath);
    outPath = finalPath;
    return true;
}

bool BuildMirrorCacheFileName(const std::wstring& srcFontPath, uint64_t salt, std::wstring& outFileName, uint64_t* outFileSize = nullptr) {
    if (srcFontPath.empty()) return false;
    std::wstring pathLower = ToLower(srcFontPath);
    if (IsPathInsideMirrorCache(pathLower)) return false;

    WIN32_FILE_ATTRIBUTE_DATA attr{};
    if (!GetFileAttributesExW(srcFontPath.c_str(), GetFileExInfoStandard, &attr) ||
        (attr.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        return false;
    }

    const uint64_t fileSize = (static_cast<uint64_t>(attr.nFileSizeHigh) << 32) | attr.nFileSizeLow;
    if (fileSize < 16 || fileSize > 64ULL * 1024ULL * 1024ULL) {
        return false;
    }

    size_t sl = srcFontPath.find_last_of(L"\\/");
    std::wstring baseName = (sl == std::wstring::npos) ? srcFontPath : srcFontPath.substr(sl + 1);
    size_t dot = baseName.find_last_of(L'.');
    std::wstring stem = (dot == std::wstring::npos) ? baseName : baseName.substr(0, dot);
    std::wstring ext  = (dot == std::wstring::npos) ? L".ttf" : ToLower(baseName.substr(dot));

    const uint64_t keyHash = HashWideStringAndMeta(pathLower, fileSize, attr.ftLastWriteTime.dwLowDateTime, attr.ftLastWriteTime.dwHighDateTime, salt);
    wchar_t hashBuf[32]{};
    swprintf_s(hashBuf, L"_%016llx", static_cast<unsigned long long>(keyHash));
    outFileName = stem + hashBuf + ext;
    if (outFileSize) *outFileSize = fileSize;
    return true;
}

bool BuildEbdtMirrorCacheFileName(const std::wstring& srcFontPath, std::wstring& outFileName, uint64_t* outFileSize = nullptr) {
    return BuildMirrorCacheFileName(srcFontPath, kEbdtMirrorHashSalt, outFileName, outFileSize);
}

bool BuildUnhintMirrorCacheFileName(const std::wstring& srcFontPath, std::wstring& outFileName, uint64_t* outFileSize = nullptr) {
    return BuildMirrorCacheFileName(srcFontPath, kUnhintMirrorHashSalt, outFileName, outFileSize);
}

bool ScanSfntFaceForGasp(
    std::ifstream& ifs, uint64_t faceOff, uint64_t fileSize,
    bool& hasGlyf, bool& hasCff, bool& isColor, bool& hasEbdt,
    bool& hasGasp, bool& gaspNeedsUnhint)
{
    if (faceOff + 12ULL > fileSize) return false;
    ifs.seekg(static_cast<std::streamoff>(faceOff), std::ios::beg);
    uint8_t hdr[12]{};
    if (!ifs.read(reinterpret_cast<char*>(hdr), 12)) return false;

    const uint32_t sfntVer = ReadBE32(hdr);
    if (sfntVer != 0x00010000u && sfntVer != MakeTagBE('O', 'T', 'T', 'O') &&
        sfntVer != MakeTagBE('t', 'r', 'u', 'e')) {
        return false;
    }

    const uint16_t numTables = ReadBE16(hdr + 4u);
    if (numTables == 0 || numTables > 256) return false;
    if (faceOff + 12ULL + static_cast<uint64_t>(numTables) * 16ULL > fileSize) return false;

    std::vector<uint8_t> dir(static_cast<size_t>(numTables) * 16u);
    if (!ifs.read(reinterpret_cast<char*>(dir.data()), static_cast<std::streamsize>(dir.size()))) {
        return false;
    }

    uint64_t gaspOff = 0;
    uint64_t gaspLen = 0;
    for (uint16_t i = 0; i < numTables; ++i) {
        const uint8_t* rec = dir.data() + static_cast<size_t>(i) * 16u;
        const uint32_t tag = ReadBE32(rec);
        if (IsColorFontTableTagBE(tag)) isColor = true;
        if (tag == MakeTagBE('C', 'F', 'F', ' ') || tag == MakeTagBE('C', 'F', 'F', '2')) hasCff = true;
        if (tag == MakeTagBE('g', 'l', 'y', 'f')) hasGlyf = true;
        if (IsEbdtTableTagBE(tag)) hasEbdt = true;
        if (tag == MakeTagBE('g', 'a', 's', 'p')) {
            gaspOff = static_cast<uint64_t>(ReadBE32(rec + 8u));
            gaspLen = static_cast<uint64_t>(ReadBE32(rec + 12u));
        }
    }

    if (gaspLen >= 8ULL && gaspLen <= 4096ULL && gaspOff + gaspLen <= fileSize) {
        std::vector<uint8_t> gaspBuf(static_cast<size_t>(gaspLen));
        ifs.seekg(static_cast<std::streamoff>(gaspOff), std::ios::beg);
        if (ifs.read(reinterpret_cast<char*>(gaspBuf.data()), static_cast<std::streamsize>(gaspLen))) {
            const uint16_t ver = ReadBE16(gaspBuf.data());
            const uint16_t numRanges = ReadBE16(gaspBuf.data() + 2u);
            if (numRanges > 0 && 4u + static_cast<size_t>(numRanges) * 4u <= static_cast<size_t>(gaspLen)) {
                hasGasp = true;
                if (ver != 1u) {
                    gaspNeedsUnhint = true;
                }
                for (uint16_t r = 0; r < numRanges; ++r) {
                    const uint16_t beh = ReadBE16(gaspBuf.data() + 4u + static_cast<size_t>(r) * 4u + 2u);
                    if (beh != 0x000Au) {
                        gaspNeedsUnhint = true;
                    }
                }
            }
        }
    }
    return true;
}

bool InspectFontFileGaspState(
    const std::wstring& filePath,
    bool& outHasGlyf, bool& outHasCff, bool& outIsColor,
    bool& outHasEbdt, bool& outHasGasp, bool& outGaspNeedsUnhint)
{
    outHasGlyf = false;
    outHasCff = false;
    outIsColor = false;
    outHasEbdt = false;
    outHasGasp = false;
    outGaspNeedsUnhint = false;

    if (filePath.empty()) return false;
    std::ifstream ifs(filePath, std::ios::binary | std::ios::ate);
    if (!ifs.is_open()) return false;
    const std::streamoff endPos = ifs.tellg();
    if (endPos < 16) return false;
    const uint64_t fileSize = static_cast<uint64_t>(endPos);

    ifs.seekg(0, std::ios::beg);
    uint8_t magic[12]{};
    if (!ifs.read(reinterpret_cast<char*>(magic), 12)) return false;

    if (ReadBE32(magic) == MakeTagBE('t', 't', 'c', 'f')) {
        const uint32_t numFonts = ReadBE32(magic + 8);
        if (numFonts == 0 || numFonts > 64) return false;
        if (12ULL + static_cast<uint64_t>(numFonts) * 4ULL > fileSize) return false;
        std::vector<uint8_t> offBuf(static_cast<size_t>(numFonts) * 4u);
        if (!ifs.read(reinterpret_cast<char*>(offBuf.data()), static_cast<std::streamsize>(offBuf.size()))) {
            return false;
        }
        for (uint32_t i = 0; i < numFonts; ++i) {
            const uint32_t faceOff = ReadBE32(offBuf.data() + static_cast<size_t>(i) * 4u);
            if (!ScanSfntFaceForGasp(ifs, faceOff, fileSize,
                    outHasGlyf, outHasCff, outIsColor, outHasEbdt, outHasGasp, outGaspNeedsUnhint)) {
                return false;
            }
        }
        return true;
    }

    return ScanSfntFaceForGasp(ifs, 0, fileSize,
        outHasGlyf, outHasCff, outIsColor, outHasEbdt, outHasGasp, outGaspNeedsUnhint);
}

void DeleteFilesInDirectoryBestEffort(const std::wstring& dir) {
    if (dir.empty()) return;
    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        DeleteFileW((dir + L"\\" + fd.cFileName).c_str());
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);
}

bool FindExistingEbdtMirrorPath(const std::wstring& srcFontPath, std::wstring& outMirrorPath) {
    std::wstring cacheFileName;
    if (!BuildEbdtMirrorCacheFileName(srcFontPath, cacheFileName, nullptr)) {
        return false;
    }
    const std::wstring sysCandidate  = GetSaeotDataDir() + L"\\ebdt_cache\\" + cacheFileName;
    if (GetFileAttributesW(sysCandidate.c_str()) != INVALID_FILE_ATTRIBUTES) {
        outMirrorPath = sysCandidate;
        return true;
    }
    const std::wstring userCandidate = GetSaeotUserDataDir() + L"\\ebdt_cache\\" + cacheFileName;
    if (GetFileAttributesW(userCandidate.c_str()) != INVALID_FILE_ATTRIBUTES) {
        outMirrorPath = userCandidate;
        return true;
    }
    return false;
}

} // namespace

bool VerifyStrippedEbdtMirrorFile(const std::wstring& mirrorPath) {
    if (mirrorPath.empty()) return false;
    std::ifstream ifs(mirrorPath, std::ios::binary | std::ios::ate);
    if (!ifs.is_open()) return false;
    const std::streamoff endPos = ifs.tellg();
    if (endPos < 16) return false;
    const uint64_t fileSize = static_cast<uint64_t>(endPos);

    ifs.seekg(0, std::ios::beg);
    uint8_t magic[12]{};
    if (!ifs.read(reinterpret_cast<char*>(magic), 12)) return false;

    bool hasEbdt = false;
    bool hasEblc = false;
    bool isColor = false;
    bool validHeader = false;

    if (ReadBE32(magic) == MakeTagBE('t', 't', 'c', 'f')) {
        const uint32_t numFonts = ReadBE32(magic + 8);
        if (numFonts == 0 || numFonts > 64) return false;
        if (12ULL + static_cast<uint64_t>(numFonts) * 4ULL > fileSize) return false;
        std::vector<uint8_t> offBuf(static_cast<size_t>(numFonts) * 4u);
        if (!ifs.read(reinterpret_cast<char*>(offBuf.data()), static_cast<std::streamsize>(offBuf.size()))) {
            return false;
        }
        validHeader = true;
        for (uint32_t i = 0; i < numFonts; ++i) {
            const uint32_t faceOff = ReadBE32(offBuf.data() + static_cast<size_t>(i) * 4u);
            if (!ScanSfntTableDirForEbdt(ifs, faceOff, fileSize, hasEbdt, hasEblc, isColor)) {
                validHeader = false;
                break;
            }
        }
    } else {
        validHeader = ScanSfntTableDirForEbdt(ifs, 0, fileSize, hasEbdt, hasEblc, isColor);
    }

    return validHeader && !hasEbdt && !hasEblc && !isColor;
}

bool StripEbdtFromSfntBuffer(std::vector<uint8_t>& fontBytes) {
    const size_t fileSize = fontBytes.size();
    if (fileSize < 16 || fileSize > 64ULL * 1024ULL * 1024ULL) {
        return false;
    }

    uint8_t* buf = fontBytes.data();
    const bool isTtc = (ReadBE32(buf) == MakeTagBE('t', 't', 'c', 'f'));
    std::vector<size_t> faceOffsets;

    if (isTtc) {
        const uint32_t numFonts = ReadBE32(buf + 8);
        if (numFonts == 0 || numFonts > 64) return false;
        if (12u + static_cast<size_t>(numFonts) * 4u > fileSize) return false;
        faceOffsets.reserve(numFonts);
        for (uint32_t i = 0; i < numFonts; ++i) {
            faceOffsets.push_back(static_cast<size_t>(ReadBE32(buf + 12u + static_cast<size_t>(i) * 4u)));
        }
    } else {
        faceOffsets.push_back(0);
    }

    // Pass 1: Validate every face; refuse color fonts, bitmap-only fonts, or fonts without EBDT/EBLC.
    bool anyEbdt = false;
    for (size_t faceOff : faceOffsets) {
        if (faceOff + 12u > fileSize) return false;
        const uint32_t sfntVer = ReadBE32(buf + faceOff);
        if (sfntVer != 0x00010000u && sfntVer != MakeTagBE('O', 'T', 'T', 'O') &&
            sfntVer != MakeTagBE('t', 'r', 'u', 'e')) {
            return false;
        }
        const uint16_t numTables = ReadBE16(buf + faceOff + 4u);
        if (numTables == 0 || numTables > 256) return false;
        if (faceOff + 12u + static_cast<size_t>(numTables) * 16u > fileSize) return false;

        bool faceHasOutline = false;
        bool faceHasEbdt = false;
        for (uint16_t i = 0; i < numTables; ++i) {
            const uint32_t tag = ReadBE32(buf + faceOff + 12u + static_cast<size_t>(i) * 16u);
            if (IsColorFontTableTagBE(tag)) return false;
            if (IsOutlineTableTagBE(tag)) faceHasOutline = true;
            if (IsEbdtTableTagBE(tag)) faceHasEbdt = true;
        }
        if (faceHasEbdt && !faceHasOutline) {
            return false; // Pure bitmap-only font with no vector outlines — never strip!
        }
        if (faceHasEbdt) {
            anyEbdt = true;
        }
    }

    if (!anyEbdt) {
        return false;
    }

    // Pass 2: Strip EBDT/EBLC/EBSC/bdat/bloc (and invalidated DSIG) in-place, preserving all
    // remaining table offsets & shared TTC tables, and normalize 'gasp' for smooth grayscale rendering.
    size_t singleHeadOff = 0;
    size_t singleHeadLen = 0;

    for (size_t faceOff : faceOffsets) {
        const uint16_t origNumTables = ReadBE16(buf + faceOff + 4u);
        const size_t dirBase = faceOff + 12u;

        std::vector<uint8_t> keptRecords;
        keptRecords.reserve(static_cast<size_t>(origNumTables) * 16u);
        uint16_t newNumTables = 0;

        for (uint16_t i = 0; i < origNumTables; ++i) {
            const uint8_t* rec = buf + dirBase + static_cast<size_t>(i) * 16u;
            const uint32_t tag = ReadBE32(rec);
            if (IsEbdtTableTagBE(tag) || tag == MakeTagBE('D', 'S', 'I', 'G')) {
                continue;
            }
            keptRecords.insert(keptRecords.end(), rec, rec + 16u);
            ++newNumTables;
        }
        if (newNumTables == 0) return false;

        // Compact remaining table records & zero freed trailing directory slots
        std::memcpy(buf + dirBase, keptRecords.data(), keptRecords.size());
        const size_t freedBytes = static_cast<size_t>(origNumTables - newNumTables) * 16u;
        if (freedBytes > 0) {
            std::memset(buf + dirBase + keptRecords.size(), 0, freedBytes);
        }

        // Recompute OpenType binary-search header fields for newNumTables
        uint16_t maxPow2 = 1;
        uint16_t entrySelector = 0;
        while (static_cast<uint32_t>(maxPow2) * 2u <= newNumTables) {
            maxPow2 = static_cast<uint16_t>(maxPow2 * 2u);
            ++entrySelector;
        }
        const uint16_t searchRange = static_cast<uint16_t>(maxPow2 * 16u);
        const uint16_t rangeShift  = static_cast<uint16_t>(newNumTables * 16u - searchRange);

        WriteBE16(buf + faceOff + 4u,  newNumTables);
        WriteBE16(buf + faceOff + 6u,  searchRange);
        WriteBE16(buf + faceOff + 8u,  entrySelector);
        WriteBE16(buf + faceOff + 10u, rangeShift);

        // Normalize 'gasp' table in-place (set 0x000A = GASP_DOGRAY | GASP_SYMMETRIC_SMOOTHING and
        // clear GASP_GRIDFIT | GASP_SYMMETRIC_GRIDFIT so unhooked DirectWrite in Chromium CIG renderers
        // never downgrades to ALIASED and renders smooth macOS-like unhinted curves!)
        // and refresh 'head' table checksum.
        for (uint16_t i = 0; i < newNumTables; ++i) {
            uint8_t* rec = buf + dirBase + static_cast<size_t>(i) * 16u;
            const uint32_t tag = ReadBE32(rec);
            const size_t tOff  = static_cast<size_t>(ReadBE32(rec + 8u));
            const size_t tLen  = static_cast<size_t>(ReadBE32(rec + 12u));
            if (tOff + tLen > fileSize) continue;

            if (tag == MakeTagBE('g', 'a', 's', 'p') && tLen >= 8u) {
                const uint16_t numRanges = ReadBE16(buf + tOff + 2u);
                if (4u + static_cast<size_t>(numRanges) * 4u <= tLen) {
                    WriteBE16(buf + tOff, 1u); // version 1 enables DirectWrite symmetric flags
                    for (uint16_t r = 0; r < numRanges; ++r) {
                        uint8_t* behPtr = buf + tOff + 4u + static_cast<size_t>(r) * 4u + 2u;
                        WriteBE16(behPtr, 0x000Au); // GASP_DOGRAY (0x0002) | GASP_SYMMETRIC_SMOOTHING (0x0008), no grid-fit
                    }
                    WriteBE32(rec + 4u, ComputeOpenTypeChecksum(buf + tOff, tLen));
                }
            } else if (tag == MakeTagBE('h', 'e', 'a', 'd') && tLen >= 54u) {
                WriteBE32(buf + tOff + 8u, 0u); // Zero checkSumAdjustment before computing checksum
                WriteBE32(rec + 4u, ComputeOpenTypeChecksum(buf + tOff, tLen));
                if (!isTtc) {
                    singleHeadOff = tOff;
                    singleHeadLen = tLen;
                }
            }
        }
    }

    if (isTtc) {
        // Clear TTC v2.0 DSIG pointer if present so strict validators see no stale signature
        const uint32_t ttcVer = ReadBE32(buf + 4u);
        const uint32_t numFonts = ReadBE32(buf + 8u);
        const size_t dsigOff = 12u + static_cast<size_t>(numFonts) * 4u;
        if (ttcVer >= 0x00020000u && dsigOff + 12u <= fileSize &&
            ReadBE32(buf + dsigOff) == MakeTagBE('D', 'S', 'I', 'G')) {
            std::memset(buf + dsigOff, 0, 12u);
        }
    } else if (singleHeadLen >= 54u && singleHeadOff + singleHeadLen <= fileSize) {
        const uint32_t fileSum = ComputeOpenTypeChecksum(buf, fileSize);
        WriteBE32(buf + singleHeadOff + 8u, 0xB1B0AFBAu - fileSum);
    }

    return true;
}

bool EnsureEbdtStrippedFontCopy(const std::wstring& srcFontPath, std::wstring& outStrippedPath, bool forceRebuild) {
    uint64_t fileSize = 0;
    std::wstring cacheFileName;
    if (!BuildEbdtMirrorCacheFileName(srcFontPath, cacheFileName, &fileSize)) {
        return false;
    }

    // Fast header-only check: skip non-EBDT & color emoji fonts without reading the whole file
    if (!InspectFontFileForEbdt(srcFontPath, nullptr)) {
        return false;
    }

    const std::wstring sysCacheDir  = GetSaeotDataDir() + L"\\ebdt_cache";
    const std::wstring userCacheDir = GetSaeotUserDataDir() + L"\\ebdt_cache";

    // Fast path: already pre-warmed and verified valid in %ProgramData% or %LOCALAPPDATA%!
    if (!forceRebuild) {
        const std::wstring sysCandidate = sysCacheDir + L"\\" + cacheFileName;
        if (GetFileAttributesW(sysCandidate.c_str()) != INVALID_FILE_ATTRIBUTES) {
            if (VerifyStrippedEbdtMirrorFile(sysCandidate)) {
                outStrippedPath = sysCandidate;
                return true;
            }
            DeleteFileW(sysCandidate.c_str());
        }
        const std::wstring userCandidate = userCacheDir + L"\\" + cacheFileName;
        if (GetFileAttributesW(userCandidate.c_str()) != INVALID_FILE_ATTRIBUTES) {
            if (VerifyStrippedEbdtMirrorFile(userCandidate)) {
                outStrippedPath = userCandidate;
                return true;
            }
            DeleteFileW(userCandidate.c_str());
        }
    }

    // Read source font read-only (never modifies C:\Windows\Fonts!) and strip EBDT/EBLC in memory
    std::ifstream ifs(srcFontPath, std::ios::binary);
    if (!ifs.is_open()) return false;
    std::vector<uint8_t> bytes(static_cast<size_t>(fileSize));
    if (!ifs.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(fileSize))) {
        return false;
    }
    ifs.close();

    if (!StripEbdtFromSfntBuffer(bytes)) {
        return false;
    }

    // Prefer shared %ProgramData%\saeot\ebdt_cache (accessible to all users & services),
    // falling back cleanly to %LOCALAPPDATA%\saeot\ebdt_cache for non-elevated processes.
    if (TryWriteFontMirrorAtomic(sysCacheDir, cacheFileName, bytes, outStrippedPath, &VerifyStrippedEbdtMirrorFile, forceRebuild)) {
        return true;
    }
    if (_wcsicmp(userCacheDir.c_str(), sysCacheDir.c_str()) != 0 &&
        TryWriteFontMirrorAtomic(userCacheDir, cacheFileName, bytes, outStrippedPath, &VerifyStrippedEbdtMirrorFile, forceRebuild)) {
        return true;
    }
    return false;
}

bool StripGaspGridfitFromSfntBuffer(std::vector<uint8_t>& fontBytes) {
    const size_t fileSize = fontBytes.size();
    if (fileSize < 16 || fileSize > 64ULL * 1024ULL * 1024ULL) {
        return false;
    }

    uint8_t* buf = fontBytes.data();
    const bool isTtc = (ReadBE32(buf) == MakeTagBE('t', 't', 'c', 'f'));
    std::vector<size_t> faceOffsets;

    if (isTtc) {
        const uint32_t numFonts = ReadBE32(buf + 8u);
        if (numFonts == 0 || numFonts > 64) return false;
        if (12u + static_cast<size_t>(numFonts) * 4u > fileSize) return false;
        faceOffsets.reserve(numFonts);
        for (uint32_t i = 0; i < numFonts; ++i) {
            faceOffsets.push_back(static_cast<size_t>(ReadBE32(buf + 12u + static_cast<size_t>(i) * 4u)));
        }
    } else {
        faceOffsets.push_back(0);
    }

    // Pass 1: Validate every face; refuse color fonts, OTF/CFF fonts, non-TrueType fonts,
    // or fonts whose 'gasp' table is absent or already unhinted (version == 1 && all ranges == 0x000A).
    bool anyNeedsUnhint = false;
    for (size_t faceOff : faceOffsets) {
        if (faceOff + 12u > fileSize) return false;
        const uint32_t sfntVer = ReadBE32(buf + faceOff);
        if (sfntVer != 0x00010000u && sfntVer != MakeTagBE('O', 'T', 'T', 'O') &&
            sfntVer != MakeTagBE('t', 'r', 'u', 'e')) {
            return false;
        }
        const uint16_t numTables = ReadBE16(buf + faceOff + 4u);
        if (numTables == 0 || numTables > 256) return false;
        if (faceOff + 12u + static_cast<size_t>(numTables) * 16u > fileSize) return false;

        bool faceHasGlyf = false;
        for (uint16_t i = 0; i < numTables; ++i) {
            const uint8_t* rec = buf + faceOff + 12u + static_cast<size_t>(i) * 16u;
            const uint32_t tag = ReadBE32(rec);
            if (IsColorFontTableTagBE(tag)) return false;
            if (tag == MakeTagBE('C', 'F', 'F', ' ') || tag == MakeTagBE('C', 'F', 'F', '2')) return false;
            if (tag == MakeTagBE('g', 'l', 'y', 'f')) faceHasGlyf = true;
            if (tag == MakeTagBE('g', 'a', 's', 'p')) {
                const size_t tOff = static_cast<size_t>(ReadBE32(rec + 8u));
                const size_t tLen = static_cast<size_t>(ReadBE32(rec + 12u));
                if (tLen >= 8u && tLen <= 4096u && tOff + tLen <= fileSize) {
                    const uint16_t ver = ReadBE16(buf + tOff);
                    const uint16_t numRanges = ReadBE16(buf + tOff + 2u);
                    if (numRanges > 0 && 4u + static_cast<size_t>(numRanges) * 4u <= tLen) {
                        if (ver != 1u) {
                            anyNeedsUnhint = true;
                        }
                        for (uint16_t r = 0; r < numRanges; ++r) {
                            const uint16_t beh = ReadBE16(buf + tOff + 4u + static_cast<size_t>(r) * 4u + 2u);
                            if (beh != 0x000Au) {
                                anyNeedsUnhint = true;
                            }
                        }
                    }
                }
            }
        }
        if (!faceHasGlyf) return false;
    }

    if (!anyNeedsUnhint) {
        return false;
    }

    // Pass 2: In-place update of 'gasp' to version 1 + 0x000A (GASP_DOGRAY | GASP_SYMMETRIC_SMOOTHING,
    // clearing GASP_GRIDFIT & GASP_SYMMETRIC_GRIDFIT), strip invalidated DSIG, and recompute checksums.
    size_t singleHeadOff = 0;
    size_t singleHeadLen = 0;

    for (size_t faceOff : faceOffsets) {
        const uint16_t origNumTables = ReadBE16(buf + faceOff + 4u);
        const size_t dirBase = faceOff + 12u;

        std::vector<uint8_t> keptRecords;
        keptRecords.reserve(static_cast<size_t>(origNumTables) * 16u);
        uint16_t newNumTables = 0;

        for (uint16_t i = 0; i < origNumTables; ++i) {
            const uint8_t* rec = buf + dirBase + static_cast<size_t>(i) * 16u;
            const uint32_t tag = ReadBE32(rec);
            if (tag == MakeTagBE('D', 'S', 'I', 'G')) {
                continue;
            }
            keptRecords.insert(keptRecords.end(), rec, rec + 16u);
            ++newNumTables;
        }
        if (newNumTables == 0) return false;

        if (newNumTables != origNumTables) {
            std::memcpy(buf + dirBase, keptRecords.data(), keptRecords.size());
            const size_t freedBytes = static_cast<size_t>(origNumTables - newNumTables) * 16u;
            std::memset(buf + dirBase + keptRecords.size(), 0, freedBytes);

            uint16_t maxPow2 = 1;
            uint16_t entrySelector = 0;
            while (static_cast<uint32_t>(maxPow2) * 2u <= newNumTables) {
                maxPow2 = static_cast<uint16_t>(maxPow2 * 2u);
                ++entrySelector;
            }
            const uint16_t searchRange = static_cast<uint16_t>(maxPow2 * 16u);
            const uint16_t rangeShift  = static_cast<uint16_t>(newNumTables * 16u - searchRange);

            WriteBE16(buf + faceOff + 4u,  newNumTables);
            WriteBE16(buf + faceOff + 6u,  searchRange);
            WriteBE16(buf + faceOff + 8u,  entrySelector);
            WriteBE16(buf + faceOff + 10u, rangeShift);
        }

        for (uint16_t i = 0; i < newNumTables; ++i) {
            uint8_t* rec = buf + dirBase + static_cast<size_t>(i) * 16u;
            const uint32_t tag = ReadBE32(rec);
            const size_t tOff  = static_cast<size_t>(ReadBE32(rec + 8u));
            const size_t tLen  = static_cast<size_t>(ReadBE32(rec + 12u));
            if (tOff + tLen > fileSize) continue;

            if (tag == MakeTagBE('g', 'a', 's', 'p') && tLen >= 8u && tLen <= 4096u) {
                const uint16_t numRanges = ReadBE16(buf + tOff + 2u);
                if (numRanges > 0 && 4u + static_cast<size_t>(numRanges) * 4u <= tLen) {
                    WriteBE16(buf + tOff, 1u);
                    for (uint16_t r = 0; r < numRanges; ++r) {
                        uint8_t* behPtr = buf + tOff + 4u + static_cast<size_t>(r) * 4u + 2u;
                        WriteBE16(behPtr, 0x000Au);
                    }
                    WriteBE32(rec + 4u, ComputeOpenTypeChecksum(buf + tOff, tLen));
                }
            } else if (tag == MakeTagBE('h', 'e', 'a', 'd') && tLen >= 54u) {
                WriteBE32(buf + tOff + 8u, 0u);
                WriteBE32(rec + 4u, ComputeOpenTypeChecksum(buf + tOff, tLen));
                if (!isTtc) {
                    singleHeadOff = tOff;
                    singleHeadLen = tLen;
                }
            }
        }
    }

    if (isTtc) {
        const uint32_t ttcVer = ReadBE32(buf + 4u);
        const uint32_t numFonts = ReadBE32(buf + 8u);
        const size_t dsigOff = 12u + static_cast<size_t>(numFonts) * 4u;
        if (ttcVer >= 0x00020000u && dsigOff + 12u <= fileSize &&
            ReadBE32(buf + dsigOff) == MakeTagBE('D', 'S', 'I', 'G')) {
            std::memset(buf + dsigOff, 0, 12u);
        }
    } else if (singleHeadLen >= 54u && singleHeadOff + singleHeadLen <= fileSize) {
        const uint32_t fileSum = ComputeOpenTypeChecksum(buf, fileSize);
        WriteBE32(buf + singleHeadOff + 8u, 0xB1B0AFBAu - fileSum);
    }

    return true;
}

bool VerifyUnhintedGaspMirrorFile(const std::wstring& mirrorPath) {
    bool hasGlyf = false, hasCff = false, isColor = false, hasEbdt = false, hasGasp = false, gaspNeedsUnhint = false;
    if (!InspectFontFileGaspState(mirrorPath, hasGlyf, hasCff, isColor, hasEbdt, hasGasp, gaspNeedsUnhint)) {
        return false;
    }
    return hasGlyf && !hasCff && !isColor && hasGasp && !gaspNeedsUnhint;
}

bool EnsureUnhintedGaspFontCopy(const std::wstring& srcFontPath, std::wstring& outMirrorPath, bool forceRebuild) {
    uint64_t fileSize = 0;
    std::wstring cacheFileName;
    if (!BuildUnhintMirrorCacheFileName(srcFontPath, cacheFileName, &fileSize)) {
        return false;
    }

    // Fast header-only check: skip color emoji, OTF/CFF, EBDT (handled by ebdt_cache), and already-unhinted fonts
    bool hasGlyf = false, hasCff = false, isColor = false, hasEbdt = false, hasGasp = false, gaspNeedsUnhint = false;
    if (!InspectFontFileGaspState(srcFontPath, hasGlyf, hasCff, isColor, hasEbdt, hasGasp, gaspNeedsUnhint)) {
        return false;
    }
    if (!hasGlyf || hasCff || isColor || hasEbdt || !hasGasp || !gaspNeedsUnhint) {
        return false;
    }

    const std::wstring sysCacheDir  = GetSaeotDataDir() + L"\\unhint_cache";
    const std::wstring userCacheDir = GetSaeotUserDataDir() + L"\\unhint_cache";

    if (!forceRebuild) {
        const std::wstring sysCandidate = sysCacheDir + L"\\" + cacheFileName;
        if (GetFileAttributesW(sysCandidate.c_str()) != INVALID_FILE_ATTRIBUTES) {
            if (VerifyUnhintedGaspMirrorFile(sysCandidate)) {
                outMirrorPath = sysCandidate;
                return true;
            }
            DeleteFileW(sysCandidate.c_str());
        }
        const std::wstring userCandidate = userCacheDir + L"\\" + cacheFileName;
        if (GetFileAttributesW(userCandidate.c_str()) != INVALID_FILE_ATTRIBUTES) {
            if (VerifyUnhintedGaspMirrorFile(userCandidate)) {
                outMirrorPath = userCandidate;
                return true;
            }
            DeleteFileW(userCandidate.c_str());
        }
    }

    std::ifstream ifs(srcFontPath, std::ios::binary);
    if (!ifs.is_open()) return false;
    std::vector<uint8_t> bytes(static_cast<size_t>(fileSize));
    if (!ifs.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(fileSize))) {
        return false;
    }
    ifs.close();

    if (!StripGaspGridfitFromSfntBuffer(bytes)) {
        return false;
    }

    if (TryWriteFontMirrorAtomic(sysCacheDir, cacheFileName, bytes, outMirrorPath, &VerifyUnhintedGaspMirrorFile, forceRebuild)) {
        return true;
    }
    if (_wcsicmp(userCacheDir.c_str(), sysCacheDir.c_str()) != 0 &&
        TryWriteFontMirrorAtomic(userCacheDir, cacheFileName, bytes, outMirrorPath, &VerifyUnhintedGaspMirrorFile, forceRebuild)) {
        return true;
    }
    return false;
}

void ClearUnhintedGaspCache() {
    const std::wstring sysCacheDir  = GetSaeotDataDir() + L"\\unhint_cache";
    const std::wstring userCacheDir = GetSaeotUserDataDir() + L"\\unhint_cache";
    DeleteFilesInDirectoryBestEffort(sysCacheDir);
    if (_wcsicmp(userCacheDir.c_str(), sysCacheDir.c_str()) != 0) {
        DeleteFilesInDirectoryBestEffort(userCacheDir);
    }
}

void ClearEbdtMirrorCache() {
    const std::wstring sysCacheDir  = GetSaeotDataDir() + L"\\ebdt_cache";
    const std::wstring userCacheDir = GetSaeotUserDataDir() + L"\\ebdt_cache";
    DeleteFilesInDirectoryBestEffort(sysCacheDir);
    if (_wcsicmp(userCacheDir.c_str(), sysCacheDir.c_str()) != 0) {
        DeleteFilesInDirectoryBestEffort(userCacheDir);
    }
}

EbdtMirrorSummary RebuildSystemEbdtCache() {
    ClearUnhintedGaspCache();
    EbdtMirrorSummary summary{};
    summary.fonts = EnumerateSystemEbdtFonts();
    summary.totalFonts = summary.fonts.size();

    // Compute active expected mirror filenames so orphaned stale files can be pruned safely
    std::vector<std::wstring> activeNames;
    activeNames.reserve(summary.fonts.size());
    for (const auto& f : summary.fonts) {
        std::wstring fname;
        if (BuildEbdtMirrorCacheFileName(f.fullPath, fname, nullptr)) {
            activeNames.push_back(ToLower(fname));
        }
    }

    auto pruneOrphans = [&](const std::wstring& dir) {
        if (dir.empty()) return;
        WIN32_FIND_DATAW fd{};
        HANDLE hFind = FindFirstFileW((dir + L"\\*").c_str(), &fd);
        if (hFind == INVALID_HANDLE_VALUE) return;
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::wstring nameLow = ToLower(fd.cFileName);
            bool isActive = false;
            for (const auto& a : activeNames) {
                if (nameLow == a) {
                    isActive = true;
                    break;
                }
            }
            if (!isActive) {
                DeleteFileW((dir + L"\\" + fd.cFileName).c_str());
            }
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    };

    const std::wstring sysCacheDir  = GetSaeotDataDir() + L"\\ebdt_cache";
    const std::wstring userCacheDir = GetSaeotUserDataDir() + L"\\ebdt_cache";
    pruneOrphans(sysCacheDir);
    if (_wcsicmp(userCacheDir.c_str(), sysCacheDir.c_str()) != 0) {
        pruneOrphans(userCacheDir);
    }

    for (auto& f : summary.fonts) {
        std::wstring mPath;
        if (EnsureEbdtStrippedFontCopy(f.fullPath, mPath, /*forceRebuild=*/true) && !mPath.empty()) {
            f.mirrorPath   = mPath;
            f.mirrorCached = (GetFileAttributesW(mPath.c_str()) != INVALID_FILE_ATTRIBUTES);
            f.mirrorValid  = f.mirrorCached && VerifyStrippedEbdtMirrorFile(mPath);
            if (f.mirrorCached) ++summary.cachedCount;
            if (f.mirrorValid)  ++summary.validCount;
        }
    }
    return summary;
}

EbdtMirrorSummary InspectSystemEbdtMirrorStatus(bool ensureCached) {
    EbdtMirrorSummary summary{};
    summary.fonts = EnumerateSystemEbdtFonts();
    summary.totalFonts = summary.fonts.size();

    for (auto& f : summary.fonts) {
        std::wstring mPath;
        bool hasMirror = ensureCached
            ? EnsureEbdtStrippedFontCopy(f.fullPath, mPath)
            : FindExistingEbdtMirrorPath(f.fullPath, mPath);
        if (hasMirror && !mPath.empty()) {
            f.mirrorPath   = mPath;
            f.mirrorCached = (GetFileAttributesW(mPath.c_str()) != INVALID_FILE_ATTRIBUTES);
            f.mirrorValid  = f.mirrorCached && VerifyStrippedEbdtMirrorFile(mPath);
            if (f.mirrorCached) ++summary.cachedCount;
            if (f.mirrorValid)  ++summary.validCount;
        }
    }
    return summary;
}

size_t WarmupSystemEbdtCache() {
    return InspectSystemEbdtMirrorStatus(true).validCount;
}

} // namespace saeot
