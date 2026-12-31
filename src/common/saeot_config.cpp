#include "saeot_config.h"
#include "saeot_diag_layout.h"
#include "saeot_i18n.h"
#include "saeot_safety.h"
#include "saeot_symbols_font.h"
#include <shlobj.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <cstdio>
#include <fstream>
#include <map>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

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
    // Compare %LOCALAPPDATA%\saeot\saeot.ini vs %ProgramData%\saeot\saeot.ini and pick the newer copy
    // so settings saved under over-the-shoulder UAC (separate admin profile) are always honored cleanly!
    const std::wstring userPath = GetUserConfigPath();
    const std::wstring sysPath  = GetSystemConfigPath();
    WIN32_FILE_ATTRIBUTE_DATA uAttr{}, sAttr{};
    const bool hasUser = (GetFileAttributesExW(userPath.c_str(), GetFileExInfoStandard, &uAttr) != FALSE);
    const bool hasSys  = (GetFileAttributesExW(sysPath.c_str(), GetFileExInfoStandard, &sAttr) != FALSE);
    if (hasUser && hasSys) {
        if (CompareFileTime(&sAttr.ftLastWriteTime, &uAttr.ftLastWriteTime) > 0) {
            return sysPath;
        }
        return userPath;
    }
    if (hasUser) return userPath;
    if (hasSys)  return sysPath;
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

static void FlushWin32IniCache(const std::wstring& iniPath) {
    if (!iniPath.empty()) {
        WritePrivateProfileStringW(nullptr, nullptr, nullptr, iniPath.c_str());
    }
}

static std::wstring EncodeExclusionCommentForIni(const std::wstring& rawComment) {
    const std::wstring clean = NormalizeExclusionComment(rawComment);
    if (clean.empty()) return L"";

    bool needsEncode = (clean.size() >= 3u && clean[0] == L'u' && clean[1] == L'8' && clean[2] == L':');
    if (!needsEncode) {
        for (wchar_t ch : clean) {
            if (ch < 0x20 || ch > 0x7E || ch == L'%' || ch == L'"' || ch == L'\'') {
                needsEncode = true;
                break;
            }
        }
    }
    if (!needsEncode) return clean;

    const int utf8Len = WideCharToMultiByte(
        CP_UTF8, 0, clean.data(), static_cast<int>(clean.size()), nullptr, 0, nullptr, nullptr);
    if (utf8Len <= 0) return L"";
    std::string utf8(static_cast<size_t>(utf8Len), '\0');
    WideCharToMultiByte(
        CP_UTF8, 0, clean.data(), static_cast<int>(clean.size()), utf8.data(), utf8Len, nullptr, nullptr);

    static constexpr wchar_t kHex[] = L"0123456789ABCDEF";
    std::wstring out = L"u8:";
    out.reserve(3u + utf8.size() * 2u);
    for (unsigned char b : utf8) {
        if (b >= 0x20u && b <= 0x7Eu && b != '%' && b != '"' && b != '\'') {
            out.push_back(static_cast<wchar_t>(b));
        } else {
            out.push_back(L'%');
            out.push_back(kHex[(b >> 4) & 0x0Fu]);
            out.push_back(kHex[b & 0x0Fu]);
        }
    }
    return out;
}

static std::wstring DecodeExclusionCommentFromIni(const std::wstring& rawVal) {
    size_t vs = rawVal.find_first_not_of(L" \t\r\n");
    size_t ve = rawVal.find_last_not_of(L" \t\r\n");
    if (vs == std::wstring::npos || ve < vs) return L"";
    const std::wstring trimmed = rawVal.substr(vs, ve - vs + 1u);

    if (trimmed.size() < 3u || trimmed[0] != L'u' || trimmed[1] != L'8' || trimmed[2] != L':') {
        return NormalizeExclusionComment(trimmed);
    }

    auto hexNib = [](wchar_t ch) -> int {
        if (ch >= L'0' && ch <= L'9') return ch - L'0';
        if (ch >= L'A' && ch <= L'F') return 10 + (ch - L'A');
        if (ch >= L'a' && ch <= L'f') return 10 + (ch - L'a');
        return -1;
    };

    std::string utf8;
    utf8.reserve(trimmed.size());
    for (size_t i = 3u; i < trimmed.size(); ++i) {
        if (trimmed[i] == L'%' && i + 2u < trimmed.size()) {
            const int hi = hexNib(trimmed[i + 1u]);
            const int lo = hexNib(trimmed[i + 2u]);
            if (hi >= 0 && lo >= 0) {
                utf8.push_back(static_cast<char>((hi << 4) | lo));
                i += 2u;
                continue;
            }
        }
        if (trimmed[i] <= 0x7F) {
            utf8.push_back(static_cast<char>(trimmed[i]));
        }
    }
    if (utf8.empty()) return L"";
    const int wLen = MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (wLen <= 0) return L"";
    std::wstring decoded(static_cast<size_t>(wLen), L'\0');
    MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), decoded.data(), wLen);
    return NormalizeExclusionComment(decoded);
}

static bool ParseExclusionIniSection(
    const std::wstring& iniPath,
    std::vector<UserExclusionEntry>& outEntries)
{
    outEntries.clear();
    if (iniPath.empty() || GetFileAttributesW(iniPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        return false;
    }

    auto readSectionBuf = [&](const wchar_t* secName, std::vector<wchar_t>& buf) -> DWORD {
        buf.assign(16384u, L'\0');
        DWORD len = GetPrivateProfileSectionW(secName, buf.data(), static_cast<DWORD>(buf.size()), iniPath.c_str());
        if (len >= buf.size() - 2u) {
            buf.assign(65535u, L'\0');
            len = GetPrivateProfileSectionW(secName, buf.data(), static_cast<DWORD>(buf.size()), iniPath.c_str());
        }
        return len;
    };

    std::vector<wchar_t> sectionBuf;
    const DWORD len = readSectionBuf(L"ExcludeProcesses", sectionBuf);
    if (len == 0) return true;

    std::unordered_map<std::wstring, size_t> seenIdx;
    const wchar_t* p = sectionBuf.data();
    while (*p) {
        std::wstring raw(p);
        size_t eq = raw.find(L'=');
        std::wstring keyPart = (eq != std::wstring::npos) ? raw.substr(0, eq) : raw;
        std::wstring valPart = (eq != std::wstring::npos) ? raw.substr(eq + 1) : L"1";
        std::wstring norm = NormalizeExclusionProcessName(keyPart);
        if (!norm.empty()) {
            // Trim whitespace around value; default legacy bare key or non-zero to enabled=true
            size_t vs = valPart.find_first_not_of(L" \t\r\n");
            size_t ve = valPart.find_last_not_of(L" \t\r\n");
            std::wstring vLow = (vs != std::wstring::npos && ve >= vs)
                ? ToLower(valPart.substr(vs, ve - vs + 1u))
                : L"1";
            const bool isEnabled = !(vLow == L"0" || vLow == L"false" || vLow == L"off" || vLow == L"no");
            auto it = seenIdx.find(norm);
            if (it == seenIdx.end()) {
                seenIdx.emplace(norm, outEntries.size());
                outEntries.push_back({ std::move(norm), isEnabled, L"" });
            } else {
                outEntries[it->second].enabled = isEnabled;
            }
        }
        p += wcslen(p) + 1;
    }

    // Attach optional per-process comments stored in [ExcludeProcessComments]
    std::vector<wchar_t> commentBuf;
    if (readSectionBuf(L"ExcludeProcessComments", commentBuf) > 0) {
        const wchar_t* cp = commentBuf.data();
        while (*cp) {
            std::wstring raw(cp);
            size_t eq = raw.find(L'=');
            if (eq != std::wstring::npos) {
                std::wstring norm = NormalizeExclusionProcessName(raw.substr(0, eq));
                auto it = seenIdx.find(norm);
                if (it != seenIdx.end()) {
                    outEntries[it->second].comment = DecodeExclusionCommentFromIni(raw.substr(eq + 1));
                }
            }
            cp += wcslen(cp) + 1;
        }
    }
    return true;
}

static bool WriteExclusionEntriesSingleFile(
    const std::wstring& iniPath,
    const std::vector<UserExclusionEntry>& entries)
{
    if (iniPath.empty()) return false;
    // Clear existing sections completely so removed items & stale comments never linger in saeot.ini!
    WritePrivateProfileStringW(L"ExcludeProcesses", nullptr, nullptr, iniPath.c_str());
    WritePrivateProfileStringW(L"ExcludeProcessComments", nullptr, nullptr, iniPath.c_str());
    bool ok = true;
    std::unordered_set<std::wstring> written;
    for (const auto& entry : entries) {
        std::wstring norm = NormalizeExclusionProcessName(entry.processName);
        if (norm.empty() || !written.insert(norm).second) continue;
        ok &= (WritePrivateProfileStringW(
            L"ExcludeProcesses", norm.c_str(), entry.enabled ? L"1" : L"0", iniPath.c_str()) != FALSE);
        const std::wstring encComment = EncodeExclusionCommentForIni(entry.comment);
        if (!encComment.empty()) {
            ok &= (WritePrivateProfileStringW(
                L"ExcludeProcessComments", norm.c_str(), encComment.c_str(), iniPath.c_str()) != FALSE);
        }
    }
    FlushWin32IniCache(iniPath);
    return ok;
}

static bool WriteConfigSingleFile(
    const std::wstring& iniPath,
    const SaeotConfig& config,
    const std::vector<std::wstring>& userExclusions,
    const SaeotGeneralSettings* general)
{
    if (iniPath.empty()) return false;

    // Preserve any disabled ("=0") entries and per-process comments already stored in saeot.ini
    // so saving unrelated rendering settings never wipes disabled items or user comments!
    std::vector<UserExclusionEntry> mergedExclusions;
    {
        std::vector<UserExclusionEntry> existing;
        ParseExclusionIniSection(iniPath, existing);
        std::unordered_set<std::wstring> activeSet;
        for (const auto& ex : userExclusions) {
            std::wstring norm = NormalizeExclusionProcessName(ex);
            if (!norm.empty()) activeSet.insert(norm);
        }
        std::unordered_set<std::wstring> seen;
        for (const auto& ex : existing) {
            if (!seen.insert(ex.processName).second) continue;
            if (activeSet.count(ex.processName)) {
                mergedExclusions.push_back({ ex.processName, true, ex.comment });
            } else if (!ex.enabled) {
                mergedExclusions.push_back({ ex.processName, false, ex.comment });
            }
        }
        for (const auto& ex : userExclusions) {
            std::wstring norm = NormalizeExclusionProcessName(ex);
            if (!norm.empty() && seen.insert(norm).second) {
                mergedExclusions.push_back({ std::move(norm), true, L"" });
            }
        }
    }

    // Atomic stage-and-replace write under kMutexConfigIniName so concurrent readers NEVER see a
    // partially written or torn saeot.ini even if multiple CLI/Tray processes spam settings!
    wchar_t tmpSuffix[64]{};
    swprintf_s(tmpSuffix, L".tmp.%lu.%lu", GetCurrentProcessId(), GetCurrentThreadId());
    const std::wstring tmpPath = iniPath + tmpSuffix;
    DeleteFileW(tmpPath.c_str());
    if (GetFileAttributesW(iniPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        CopyFileW(iniPath.c_str(), tmpPath.c_str(), FALSE);
    }

    auto writeAllKeys = [&](const std::wstring& targetPath) -> bool {
        bool ok = true;
        if (general) {
            ok &= WriteIniUInt(L"General", L"Enabled", general->enabled ? 1u : 0u, targetPath);
            ok &= (WritePrivateProfileStringW(L"General", L"Language",
                general->language.empty() ? L"auto" : general->language.c_str(), targetPath.c_str()) != FALSE);
            ok &= WriteIniUInt(L"General", L"ApplyToTray", general->applyToTray ? 1u : 0u, targetPath);
            ok &= WriteIniUInt(L"General", L"EnableTraceLog", general->enableTraceLog ? 1u : 0u, targetPath);
            ok &= WriteIniUInt(L"General", L"EnableErrorNotifications", general->enableErrorNotifications ? 1u : 0u, targetPath);
            std::wstring normTheme = NormalizeUiThemePreference(general->uiTheme);
            ok &= (WritePrivateProfileStringW(L"General", L"UiTheme",
                normTheme.empty() ? L"auto" : normTheme.c_str(), targetPath.c_str()) != FALSE);
            std::wstring chKey = UpdateChannelToKey(general->updateChannel);
            ok &= (WritePrivateProfileStringW(L"General", L"UpdateChannel",
                chKey.c_str(), targetPath.c_str()) != FALSE);
            ok &= WriteIniFloat(L"General", L"DiagDetailRatio",
                static_cast<float>(NormalizeDiagDetailRatio(general->diagDetailRatio)), targetPath);
            ok &= WriteIniUInt(L"General", L"DiagSideBySide", general->diagSideBySide ? 1u : 0u, targetPath);
            std::wstring boostKey = ChromiumBoostModeToKey(general->chromiumBoostMode);
            ok &= (WritePrivateProfileStringW(L"Rendering", L"ChromiumBoostMode",
                boostKey.c_str(), targetPath.c_str()) != FALSE);
            ok &= WriteIniUInt(L"Rendering", L"AutoGdiScaling", general->autoGdiScaling ? 1u : 0u, targetPath);
            std::wstring nfdKey = NfdRenderModeToKey(general->nfdRenderMode);
            ok &= (WritePrivateProfileStringW(L"Rendering", L"NfdRenderMode",
                nfdKey.c_str(), targetPath.c_str()) != FALSE);
            std::wstring clipNfdKey = ClipboardNfdModeToKey(general->clipboardNfdMode);
            ok &= (WritePrivateProfileStringW(L"Rendering", L"ClipboardNfdMode",
                clipNfdKey.c_str(), targetPath.c_str()) != FALSE);
            const SaeotNfdIndicatorConfig ind = ClampNfdIndicatorConfig(general->nfdIndicator);
            const std::wstring indStyleKey = NfdIndicatorStyleToKey(ind.style);
            const std::wstring indOrientKey = NfdLineOrientationToKey(ind.orientation);
            ok &= (WritePrivateProfileStringW(L"Rendering", L"NfdIndicatorStyle", indStyleKey.c_str(), targetPath.c_str()) != FALSE);
            ok &= (WritePrivateProfileStringW(L"Rendering", L"NfdIndicatorOrientation", indOrientKey.c_str(), targetPath.c_str()) != FALSE);
            ok &= WriteIniUInt(L"Rendering", L"NfdIndicatorHorzPos", ind.horzPosPct, targetPath);
            ok &= WriteIniUInt(L"Rendering", L"NfdIndicatorVertPos", ind.vertPosPct, targetPath);
            ok &= WriteIniUInt(L"Rendering", L"NfdIndicatorDotSize", ind.dotSizePx, targetPath);
            ok &= WriteIniUInt(L"Rendering", L"NfdIndicatorAlpha", ind.alpha, targetPath);
            ok &= WriteIniUInt(L"Rendering", L"NfdIndicatorInheritAlpha", ind.inheritAlpha ? 1u : 0u, targetPath);
        }

        ok &= WriteIniUInt(L"Rendering", L"Preset", config.preset, targetPath);
        ok &= WriteIniUInt(L"Rendering", L"RenderMode", config.renderMode, targetPath);
        ok &= WriteIniFloat(L"Rendering", L"StemDarkeningStrength", config.stemDarkeningStrength, targetPath);
        ok &= WriteIniFloat(L"Rendering", L"Gamma", config.gamma, targetPath);
        ok &= WriteIniFloat(L"Rendering", L"DarkTextContrast", config.darkTextContrast, targetPath);
        ok &= WriteIniFloat(L"Rendering", L"LightTextContrast", config.lightTextContrast, targetPath);
        ok &= WriteIniFloat(L"Rendering", L"LcdFilterStrength", config.lcdFilterStrength, targetPath);
        ok &= WriteIniUInt(L"Rendering", L"SubpixelPhases", config.subpixelPhases, targetPath);
        ok &= WriteIniUInt(L"Rendering", L"EnableColorEmoji", config.enableColorEmoji, targetPath);
        ok &= WriteIniUInt(L"Rendering", L"EnableTitlebarEmoji", config.enableTitlebarEmoji, targetPath);
        ok &= WriteIniUInt(L"Rendering", L"HintingMode", config.hintingMode, targetPath);
        ok &= WriteIniUInt(L"Rendering", L"LcdFilterMode", config.lcdFilterMode, targetPath);
        ok &= WriteIniUInt(L"Rendering", L"IgnoreEmbeddedBitmaps", config.ignoreEmbeddedBitmaps ? 1u : 0u, targetPath);

        ok &= WriteIniUInt(L"Hooks", L"GDI", config.hookGdi, targetPath);
        ok &= WriteIniUInt(L"Hooks", L"DirectWrite", config.hookDirectWrite, targetPath);
        ok &= WriteIniUInt(L"Hooks", L"Direct2D", config.hookDirect2D, targetPath);
        ok &= WriteIniUInt(L"Hooks", L"GdiPlus", config.hookGdiPlus, targetPath);
        ok &= WriteIniUInt(L"Hooks", L"ForceDisableClearType", config.forceDisableClearType, targetPath);
        ok &= WriteIniUInt(L"Hooks", L"MinPpem", config.minPpem, targetPath);
        ok &= WriteIniUInt(L"Hooks", L"MaxPpem", config.maxPpem, targetPath);

        WritePrivateProfileStringW(L"ExcludeProcesses", nullptr, nullptr, targetPath.c_str());
        WritePrivateProfileStringW(L"ExcludeProcessComments", nullptr, nullptr, targetPath.c_str());
        for (const auto& ex : mergedExclusions) {
            WritePrivateProfileStringW(
                L"ExcludeProcesses", ex.processName.c_str(), ex.enabled ? L"1" : L"0", targetPath.c_str());
            const std::wstring encComment = EncodeExclusionCommentForIni(ex.comment);
            if (!encComment.empty()) {
                WritePrivateProfileStringW(
                    L"ExcludeProcessComments", ex.processName.c_str(), encComment.c_str(), targetPath.c_str());
            }
        }
        FlushWin32IniCache(targetPath);
        return ok;
    };

    bool stagedOk = writeAllKeys(tmpPath);
    if (stagedOk && MoveFileExW(tmpPath.c_str(), iniPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        FlushWin32IniCache(iniPath);
        return true;
    }
    DeleteFileW(tmpPath.c_str());

    // Fallback: direct serialized write (still protected by kMutexConfigIniName) when folder
    // permissions disallow temp rename (e.g. non-elevated write to ProgramData).
    return writeAllKeys(iniPath);
}

bool LoadConfigFromIni(
    const std::wstring& iniPath,
    SaeotConfig& outConfig,
    std::vector<std::wstring>* outUserExclusions,
    SaeotGeneralSettings* outGeneral)
{
    ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
    if (outGeneral) {
        outGeneral->enabled           = true;
        outGeneral->language          = L"auto";
        outGeneral->applyToTray       = true;
        outGeneral->enableTraceLog    = false;
        outGeneral->enableErrorNotifications = true;
        outGeneral->uiTheme           = L"auto";
        outGeneral->chromiumBoostMode = kChromiumBoostOff;
        outGeneral->updateChannel     = kUpdateChannelRelease;
        outGeneral->autoGdiScaling    = true;
        outGeneral->nfdRenderMode     = kNfdRenderNfcDotted;
        outGeneral->clipboardNfdMode  = kClipboardNfdNotify;
        outGeneral->nfdIndicator      = SaeotNfdIndicatorConfig{};
        outGeneral->diagDetailRatio   = static_cast<float>(kDiagDefaultDetailRatio);
        outGeneral->diagSideBySide    = false;
    }

    if (GetFileAttributesW(iniPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        outConfig = MakePresetConfig(kDefaultPreset);
        return false;
    }

    if (outGeneral) {
        outGeneral->enabled = (GetPrivateProfileIntW(L"General", L"Enabled", 1, iniPath.c_str()) != 0);
        wchar_t langBuf[64]{};
        GetPrivateProfileStringW(L"General", L"Language", L"auto", langBuf, 64, iniPath.c_str());
        outGeneral->language = langBuf[0] ? std::wstring(langBuf) : L"auto";
        outGeneral->applyToTray = (GetPrivateProfileIntW(L"General", L"ApplyToTray", 1, iniPath.c_str()) != 0);
        outGeneral->enableTraceLog = (GetPrivateProfileIntW(L"General", L"EnableTraceLog", 0, iniPath.c_str()) != 0);
        outGeneral->enableErrorNotifications = (GetPrivateProfileIntW(L"General", L"EnableErrorNotifications", 1, iniPath.c_str()) != 0);
        wchar_t themeBuf[64]{};
        GetPrivateProfileStringW(L"General", L"UiTheme", L"auto", themeBuf, 64, iniPath.c_str());
        std::wstring normTheme = NormalizeUiThemePreference(themeBuf);
        outGeneral->uiTheme = normTheme.empty() ? L"auto" : normTheme;
        wchar_t chBuf[64]{};
        GetPrivateProfileStringW(L"General", L"UpdateChannel", L"release", chBuf, 64, iniPath.c_str());
        SaeotUpdateChannel parsedCh = kUpdateChannelRelease;
        if (ParseUpdateChannel(chBuf, parsedCh)) {
            outGeneral->updateChannel = parsedCh;
        }
        outGeneral->diagDetailRatio = static_cast<float>(NormalizeDiagDetailRatio(
            ReadIniFloat(L"General", L"DiagDetailRatio", static_cast<float>(kDiagDefaultDetailRatio), iniPath)));
        outGeneral->diagSideBySide = (GetPrivateProfileIntW(L"General", L"DiagSideBySide", 0, iniPath.c_str()) != 0);
        wchar_t boostBuf[64]{};
        GetPrivateProfileStringW(L"Rendering", L"ChromiumBoostMode", L"off", boostBuf, 64, iniPath.c_str());
        SaeotChromiumBoostMode parsedBoost = kChromiumBoostOff;
        if (ParseChromiumBoostMode(boostBuf, parsedBoost)) {
            outGeneral->chromiumBoostMode = parsedBoost;
        }
        outGeneral->autoGdiScaling = (GetPrivateProfileIntW(L"Rendering", L"AutoGdiScaling", 1, iniPath.c_str()) != 0);
        wchar_t nfdBuf[64]{};
        GetPrivateProfileStringW(L"Rendering", L"NfdRenderMode", L"nfc_dotted", nfdBuf, 64, iniPath.c_str());
        SaeotNfdRenderMode parsedNfd = kNfdRenderNfcDotted;
        if (ParseNfdRenderMode(nfdBuf, parsedNfd)) {
            outGeneral->nfdRenderMode = parsedNfd;
        }
        wchar_t clipNfdBuf[64]{};
        GetPrivateProfileStringW(L"Rendering", L"ClipboardNfdMode", L"notify", clipNfdBuf, 64, iniPath.c_str());
        SaeotClipboardNfdMode parsedClipNfd = kClipboardNfdNotify;
        if (ParseClipboardNfdMode(clipNfdBuf, parsedClipNfd)) {
            outGeneral->clipboardNfdMode = parsedClipNfd;
        }
        SaeotNfdIndicatorConfig ind{};
        wchar_t indStyleBuf[64]{};
        GetPrivateProfileStringW(L"Rendering", L"NfdIndicatorStyle", L"line", indStyleBuf, 64, iniPath.c_str());
        ParseNfdIndicatorStyle(indStyleBuf, ind.style);
        wchar_t indOrientBuf[64]{};
        GetPrivateProfileStringW(L"Rendering", L"NfdIndicatorOrientation", L"horizontal", indOrientBuf, 64, iniPath.c_str());
        ParseNfdLineOrientation(indOrientBuf, ind.orientation);
        ind.horzPosPct   = static_cast<uint8_t>(std::min<UINT>(100u, GetPrivateProfileIntW(L"Rendering", L"NfdIndicatorHorzPos", 100, iniPath.c_str())));
        ind.vertPosPct   = static_cast<uint8_t>(std::min<UINT>(100u, GetPrivateProfileIntW(L"Rendering", L"NfdIndicatorVertPos", 0, iniPath.c_str())));
        ind.dotSizePx    = static_cast<uint8_t>(std::clamp<UINT>(GetPrivateProfileIntW(L"Rendering", L"NfdIndicatorDotSize", 1, iniPath.c_str()), 1u, 6u));
        ind.alpha        = static_cast<uint8_t>(std::min<UINT>(255u, GetPrivateProfileIntW(L"Rendering", L"NfdIndicatorAlpha", 180, iniPath.c_str())));
        ind.inheritAlpha = (GetPrivateProfileIntW(L"Rendering", L"NfdIndicatorInheritAlpha", 1, iniPath.c_str()) != 0);
        outGeneral->nfdIndicator = ClampNfdIndicatorConfig(ind);
    }

    uint32_t preset = GetPrivateProfileIntW(L"Rendering", L"Preset", kDefaultPreset, iniPath.c_str());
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
        std::vector<UserExclusionEntry> allEntries;
        ParseExclusionIniSection(iniPath, allEntries);
        *outUserExclusions = ExtractActiveUserExclusions(allEntries);
    }

    return true;
}

bool SaveConfigToIni(
    const std::wstring& iniPath,
    const SaeotConfig& config,
    const std::vector<std::wstring>& userExclusions,
    const SaeotGeneralSettings* general)
{
    ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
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
    ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
    const std::wstring userPath = GetUserConfigPath();
    const std::wstring sysPath  = GetSystemConfigPath();
    bool ok1 = WriteIniUInt(L"General", L"Enabled", enabled ? 1u : 0u, userPath);
    bool ok2 = WriteIniUInt(L"General", L"Enabled", enabled ? 1u : 0u, sysPath);
    FlushWin32IniCache(userPath);
    FlushWin32IniCache(sysPath);
    return ok1 || ok2;
}

bool SaveLanguageToIni(const std::wstring& langPref) {
    ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
    const wchar_t* val = langPref.empty() ? L"auto" : langPref.c_str();
    const std::wstring userPath = GetUserConfigPath();
    const std::wstring sysPath  = GetSystemConfigPath();
    bool ok1 = (WritePrivateProfileStringW(L"General", L"Language", val, userPath.c_str()) != FALSE);
    bool ok2 = (WritePrivateProfileStringW(L"General", L"Language", val, sysPath.c_str()) != FALSE);
    FlushWin32IniCache(userPath);
    FlushWin32IniCache(sysPath);
    return ok1 || ok2;
}

std::wstring LoadLanguageFromIni() {
    ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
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
    ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
    std::wstring norm = NormalizeUiThemePreference(themePref);
    const wchar_t* val = norm.empty() ? L"auto" : norm.c_str();
    const std::wstring userPath = GetUserConfigPath();
    const std::wstring sysPath  = GetSystemConfigPath();
    bool ok1 = (WritePrivateProfileStringW(L"General", L"UiTheme", val, userPath.c_str()) != FALSE);
    bool ok2 = (WritePrivateProfileStringW(L"General", L"UiTheme", val, sysPath.c_str()) != FALSE);
    FlushWin32IniCache(userPath);
    FlushWin32IniCache(sysPath);
    return ok1 || ok2;
}

bool SaveAutoGdiScalingToIni(bool enabled) {
    ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
    const std::wstring userPath = GetUserConfigPath();
    const std::wstring sysPath  = GetSystemConfigPath();
    bool ok1 = WriteIniUInt(L"Rendering", L"AutoGdiScaling", enabled ? 1u : 0u, userPath);
    bool ok2 = WriteIniUInt(L"Rendering", L"AutoGdiScaling", enabled ? 1u : 0u, sysPath);
    FlushWin32IniCache(userPath);
    FlushWin32IniCache(sysPath);
    return ok1 || ok2;
}

bool ParseNfdRenderMode(const std::wstring& raw, SaeotNfdRenderMode& outMode) {
    std::wstring s;
    s.reserve(raw.size());
    for (wchar_t ch : raw) {
        if (!std::iswspace(ch)) s.push_back(static_cast<wchar_t>(std::towlower(ch)));
    }
    if (s == L"off" || s == L"0" || s == L"false" || s == L"none") {
        outMode = kNfdRenderOff;
        return true;
    }
    if (s == L"nfc" || s == L"nfc_only" || s == L"plain" || s == L"1") {
        outMode = kNfdRenderNfcOnly;
        return true;
    }
    if (s == L"nfc_dotted" || s == L"dotted" || s == L"underline" || s == L"on" || s == L"default" || s == L"2") {
        outMode = kNfdRenderNfcDotted;
        return true;
    }
    return false;
}

std::wstring NfdRenderModeToKey(SaeotNfdRenderMode mode) {
    switch (mode) {
        case kNfdRenderOff:     return L"off";
        case kNfdRenderNfcOnly: return L"nfc";
        default:                return L"nfc_dotted";
    }
}

std::wstring NfdRenderModeToName(SaeotNfdRenderMode mode) {
    switch (mode) {
        case kNfdRenderOff:     return i18n::Tr("nfd.render.off");
        case kNfdRenderNfcOnly: return i18n::Tr("nfd.render.nfc_only");
        default:                return i18n::Tr("nfd.render.nfc_dotted");
    }
}

bool SaveNfdRenderModeToIni(SaeotNfdRenderMode mode) {
    ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
    const std::wstring key = NfdRenderModeToKey(mode);
    const std::wstring userPath = GetUserConfigPath();
    const std::wstring sysPath  = GetSystemConfigPath();
    bool ok1 = (WritePrivateProfileStringW(L"Rendering", L"NfdRenderMode", key.c_str(), userPath.c_str()) != FALSE);
    bool ok2 = (WritePrivateProfileStringW(L"Rendering", L"NfdRenderMode", key.c_str(), sysPath.c_str()) != FALSE);
    FlushWin32IniCache(userPath);
    FlushWin32IniCache(sysPath);
    return ok1 || ok2;
}

SaeotNfdRenderMode LoadNfdRenderModeFromIni() {
    ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
    const std::wstring path = GetDefaultConfigPath();
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        return kNfdRenderNfcDotted;
    }
    wchar_t buf[64]{};
    GetPrivateProfileStringW(L"Rendering", L"NfdRenderMode", L"nfc_dotted", buf, 64, path.c_str());
    SaeotNfdRenderMode parsed = kNfdRenderNfcDotted;
    return ParseNfdRenderMode(buf, parsed) ? parsed : kNfdRenderNfcDotted;
}

bool ParseClipboardNfdMode(const std::wstring& raw, SaeotClipboardNfdMode& outMode) {
    std::wstring s;
    s.reserve(raw.size());
    for (wchar_t ch : raw) {
        if (!std::iswspace(ch)) s.push_back(static_cast<wchar_t>(std::towlower(ch)));
    }
    if (s == L"off" || s == L"0" || s == L"false" || s == L"none") {
        outMode = kClipboardNfdOff;
        return true;
    }
    if (s == L"notify" || s == L"prompt" || s == L"on" || s == L"default" || s == L"1") {
        outMode = kClipboardNfdNotify;
        return true;
    }
    if (s == L"auto" || s == L"automatic" || s == L"2") {
        outMode = kClipboardNfdAuto;
        return true;
    }
    return false;
}

std::wstring ClipboardNfdModeToKey(SaeotClipboardNfdMode mode) {
    switch (mode) {
        case kClipboardNfdOff:  return L"off";
        case kClipboardNfdAuto: return L"auto";
        default:                return L"notify";
    }
}

std::wstring ClipboardNfdModeToName(SaeotClipboardNfdMode mode) {
    switch (mode) {
        case kClipboardNfdOff:  return i18n::Tr("nfd.clip.off");
        case kClipboardNfdAuto: return i18n::Tr("nfd.clip.auto");
        default:                return i18n::Tr("nfd.clip.notify");
    }
}

bool SaveClipboardNfdModeToIni(SaeotClipboardNfdMode mode) {
    ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
    const std::wstring key = ClipboardNfdModeToKey(mode);
    const std::wstring userPath = GetUserConfigPath();
    const std::wstring sysPath  = GetSystemConfigPath();
    bool ok1 = (WritePrivateProfileStringW(L"Rendering", L"ClipboardNfdMode", key.c_str(), userPath.c_str()) != FALSE);
    bool ok2 = (WritePrivateProfileStringW(L"Rendering", L"ClipboardNfdMode", key.c_str(), sysPath.c_str()) != FALSE);
    FlushWin32IniCache(userPath);
    FlushWin32IniCache(sysPath);
    return ok1 || ok2;
}

SaeotClipboardNfdMode LoadClipboardNfdModeFromIni() {
    ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
    const std::wstring path = GetDefaultConfigPath();
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        return kClipboardNfdNotify;
    }
    wchar_t buf[64]{};
    GetPrivateProfileStringW(L"Rendering", L"ClipboardNfdMode", L"notify", buf, 64, path.c_str());
    SaeotClipboardNfdMode parsed = kClipboardNfdNotify;
    return ParseClipboardNfdMode(buf, parsed) ? parsed : kClipboardNfdNotify;
}

bool ParseNfdIndicatorStyle(const std::wstring& raw, SaeotNfdIndicatorStyle& outStyle) {
    std::wstring s;
    s.reserve(raw.size());
    for (wchar_t ch : raw) {
        if (!std::iswspace(ch)) s.push_back(static_cast<wchar_t>(std::towlower(ch)));
    }
    if (s == L"line" || s == L"0" || s == L"underline") {
        outStyle = kNfdIndicatorLine;
        return true;
    }
    if (s == L"box" || s == L"rect" || s == L"frame" || s == L"1") {
        outStyle = kNfdIndicatorBox;
        return true;
    }
    return false;
}

std::wstring NfdIndicatorStyleToKey(SaeotNfdIndicatorStyle style) {
    return (style == kNfdIndicatorBox) ? L"box" : L"line";
}

bool ParseNfdLineOrientation(const std::wstring& raw, SaeotNfdLineOrientation& outOrient) {
    std::wstring s;
    s.reserve(raw.size());
    for (wchar_t ch : raw) {
        if (!std::iswspace(ch)) s.push_back(static_cast<wchar_t>(std::towlower(ch)));
    }
    if (s == L"horizontal" || s == L"horz" || s == L"h" || s == L"0") {
        outOrient = kNfdLineHorizontal;
        return true;
    }
    if (s == L"vertical" || s == L"vert" || s == L"v" || s == L"1") {
        outOrient = kNfdLineVertical;
        return true;
    }
    return false;
}

std::wstring NfdLineOrientationToKey(SaeotNfdLineOrientation orient) {
    return (orient == kNfdLineVertical) ? L"vertical" : L"horizontal";
}

bool SaveNfdIndicatorConfigToIni(const SaeotNfdIndicatorConfig& raw) {
    ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
    const SaeotNfdIndicatorConfig c = ClampNfdIndicatorConfig(raw);
    const std::wstring styleKey  = NfdIndicatorStyleToKey(c.style);
    const std::wstring orientKey = NfdLineOrientationToKey(c.orientation);
    auto writeOne = [&](const std::wstring& p) -> bool {
        bool ok = true;
        ok &= (WritePrivateProfileStringW(L"Rendering", L"NfdIndicatorStyle", styleKey.c_str(), p.c_str()) != FALSE);
        ok &= (WritePrivateProfileStringW(L"Rendering", L"NfdIndicatorOrientation", orientKey.c_str(), p.c_str()) != FALSE);
        ok &= WriteIniUInt(L"Rendering", L"NfdIndicatorHorzPos", c.horzPosPct, p);
        ok &= WriteIniUInt(L"Rendering", L"NfdIndicatorVertPos", c.vertPosPct, p);
        ok &= WriteIniUInt(L"Rendering", L"NfdIndicatorDotSize", c.dotSizePx, p);
        ok &= WriteIniUInt(L"Rendering", L"NfdIndicatorAlpha", c.alpha, p);
        ok &= WriteIniUInt(L"Rendering", L"NfdIndicatorInheritAlpha", c.inheritAlpha ? 1u : 0u, p);
        FlushWin32IniCache(p);
        return ok;
    };
    const bool ok1 = writeOne(GetUserConfigPath());
    const bool ok2 = writeOne(GetSystemConfigPath());
    return ok1 || ok2;
}

SaeotNfdIndicatorConfig LoadNfdIndicatorConfigFromIni() {
    ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
    const std::wstring path = GetDefaultConfigPath();
    SaeotNfdIndicatorConfig ind{};
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        return ind;
    }
    wchar_t styleBuf[64]{};
    GetPrivateProfileStringW(L"Rendering", L"NfdIndicatorStyle", L"line", styleBuf, 64, path.c_str());
    ParseNfdIndicatorStyle(styleBuf, ind.style);
    wchar_t orientBuf[64]{};
    GetPrivateProfileStringW(L"Rendering", L"NfdIndicatorOrientation", L"horizontal", orientBuf, 64, path.c_str());
    ParseNfdLineOrientation(orientBuf, ind.orientation);
    ind.horzPosPct   = static_cast<uint8_t>(std::min<UINT>(100u, GetPrivateProfileIntW(L"Rendering", L"NfdIndicatorHorzPos", 100, path.c_str())));
    ind.vertPosPct   = static_cast<uint8_t>(std::min<UINT>(100u, GetPrivateProfileIntW(L"Rendering", L"NfdIndicatorVertPos", 0, path.c_str())));
    ind.dotSizePx    = static_cast<uint8_t>(std::clamp<UINT>(GetPrivateProfileIntW(L"Rendering", L"NfdIndicatorDotSize", 1, path.c_str()), 1u, 6u));
    ind.alpha        = static_cast<uint8_t>(std::min<UINT>(255u, GetPrivateProfileIntW(L"Rendering", L"NfdIndicatorAlpha", 180, path.c_str())));
    ind.inheritAlpha = (GetPrivateProfileIntW(L"Rendering", L"NfdIndicatorInheritAlpha", 1, path.c_str()) != 0);
    return ClampNfdIndicatorConfig(ind);
}

bool SaveDiagPaneLayoutToIni(float detailRatio, bool sideBySide) {
    ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
    const float clamped = static_cast<float>(NormalizeDiagDetailRatio(detailRatio));
    const std::wstring userPath = GetUserConfigPath();
    const std::wstring sysPath  = GetSystemConfigPath();
    bool ok1 = WriteIniFloat(L"General", L"DiagDetailRatio", clamped, userPath) &&
               WriteIniUInt(L"General", L"DiagSideBySide", sideBySide ? 1u : 0u, userPath);
    bool ok2 = WriteIniFloat(L"General", L"DiagDetailRatio", clamped, sysPath) &&
               WriteIniUInt(L"General", L"DiagSideBySide", sideBySide ? 1u : 0u, sysPath);
    FlushWin32IniCache(userPath);
    FlushWin32IniCache(sysPath);
    return ok1 || ok2;
}

bool SaveErrorNotificationsToIni(bool enabled) {
    ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
    const std::wstring userPath = GetUserConfigPath();
    const std::wstring sysPath  = GetSystemConfigPath();
    bool ok1 = WriteIniUInt(L"General", L"EnableErrorNotifications", enabled ? 1u : 0u, userPath);
    bool ok2 = WriteIniUInt(L"General", L"EnableErrorNotifications", enabled ? 1u : 0u, sysPath);
    FlushWin32IniCache(userPath);
    FlushWin32IniCache(sysPath);
    return ok1 || ok2;
}

bool LoadErrorNotificationsFromIni() {
    ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
    std::wstring path = GetDefaultConfigPath();
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        return true;
    }
    return GetPrivateProfileIntW(L"General", L"EnableErrorNotifications", 1, path.c_str()) != 0;
}

std::wstring LoadUiThemeFromIni() {
    ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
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

bool ParseChromiumBoostMode(const std::wstring& raw, SaeotChromiumBoostMode& outMode) {
    std::wstring low = ToLower(raw);
    if (low == L"off" || low == L"none" || low == L"disabled" || low == L"0") {
        outMode = kChromiumBoostOff;
        return true;
    }
    if (low == L"hanja" || low == L"cjk" || low == L"ideograph" || low == L"kanji" ||
        low == L"hanzi" || low == L"hanja-only" || low == L"hanja_only" || low == L"1") {
        outMode = kChromiumBoostHanjaOnly;
        return true;
    }
    if (low == L"all" || low == L"global" || low == L"full" || low == L"2") {
        outMode = kChromiumBoostAll;
        return true;
    }
    return false;
}

std::wstring ChromiumBoostModeToKey(SaeotChromiumBoostMode mode) {
    switch (mode) {
        case kChromiumBoostHanjaOnly: return L"hanja";
        case kChromiumBoostAll:       return L"all";
        default:                      return L"off";
    }
}

std::wstring ChromiumBoostModeToName(SaeotChromiumBoostMode mode) {
    switch (mode) {
        case kChromiumBoostHanjaOnly: return i18n::Tr("chromium_boost.hanja");
        case kChromiumBoostAll:       return i18n::Tr("chromium_boost.all");
        default:                      return i18n::Tr("chromium_boost.off");
    }
}

bool SaveChromiumBoostModeToIni(SaeotChromiumBoostMode mode) {
    ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
    const std::wstring val = ChromiumBoostModeToKey(mode);
    const std::wstring userPath = GetUserConfigPath();
    const std::wstring sysPath  = GetSystemConfigPath();
    bool ok1 = (WritePrivateProfileStringW(L"Rendering", L"ChromiumBoostMode", val.c_str(), userPath.c_str()) != FALSE);
    bool ok2 = (WritePrivateProfileStringW(L"Rendering", L"ChromiumBoostMode", val.c_str(), sysPath.c_str()) != FALSE);
    FlushWin32IniCache(userPath);
    FlushWin32IniCache(sysPath);
    return ok1 || ok2;
}

SaeotChromiumBoostMode LoadChromiumBoostModeFromIni() {
    ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
    std::wstring path = GetDefaultConfigPath();
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        return kChromiumBoostOff;
    }
    wchar_t buf[64]{};
    GetPrivateProfileStringW(L"Rendering", L"ChromiumBoostMode", L"off", buf, 64, path.c_str());
    SaeotChromiumBoostMode parsed = kChromiumBoostOff;
    return ParseChromiumBoostMode(buf, parsed) ? parsed : kChromiumBoostOff;
}

bool ParseUpdateChannel(const std::wstring& raw, SaeotUpdateChannel& outChannel) {
    std::wstring low = ToLower(raw);
    if (low == L"release" || low == L"stable" || low == L"master" || low == L"main" || low == L"0") {
        outChannel = kUpdateChannelRelease;
        return true;
    }
    if (low == L"beta" || low == L"unstable" || low == L"develop" || low == L"dev" ||
        low == L"prerelease" || low == L"pre" || low == L"1") {
        outChannel = kUpdateChannelBeta;
        return true;
    }
    return false;
}

std::wstring UpdateChannelToKey(SaeotUpdateChannel ch) {
    return (ch == kUpdateChannelBeta) ? L"beta" : L"release";
}

std::wstring UpdateChannelToName(SaeotUpdateChannel ch) {
    return (ch == kUpdateChannelBeta) ? i18n::Tr("channel.beta") : i18n::Tr("channel.release");
}

bool SaveUpdateChannelToIni(SaeotUpdateChannel ch) {
    ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
    const std::wstring val = UpdateChannelToKey(ch);
    const std::wstring userPath = GetUserConfigPath();
    const std::wstring sysPath  = GetSystemConfigPath();
    bool ok1 = (WritePrivateProfileStringW(L"General", L"UpdateChannel", val.c_str(), userPath.c_str()) != FALSE);
    bool ok2 = (WritePrivateProfileStringW(L"General", L"UpdateChannel", val.c_str(), sysPath.c_str()) != FALSE);
    FlushWin32IniCache(userPath);
    FlushWin32IniCache(sysPath);
    return ok1 || ok2;
}

SaeotUpdateChannel LoadUpdateChannelFromIni() {
    ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
    std::wstring path = GetDefaultConfigPath();
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        return kUpdateChannelRelease;
    }
    wchar_t buf[64]{};
    GetPrivateProfileStringW(L"General", L"UpdateChannel", L"release", buf, 64, path.c_str());
    SaeotUpdateChannel parsed = kUpdateChannelRelease;
    return ParseUpdateChannel(buf, parsed) ? parsed : kUpdateChannelRelease;
}

SaeotConfig ResetConfigToDefaults(bool saveToDisk) {
    SaeotConfig def = MakePresetConfig(kDefaultPreset);
    if (saveToDisk) {
        ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
        SaeotConfig existing{};
        std::vector<std::wstring> exclusions;
        SaeotGeneralSettings gen{};
        LoadConfigFromIni(GetDefaultConfigPath(), existing, &exclusions, &gen);
        // Reset Chromium rendering boost mode, AutoGdiScaling & NFD modes alongside font rendering defaults while preserving language/UI/channel/exclusions
        gen.chromiumBoostMode = kChromiumBoostOff;
        gen.autoGdiScaling    = true;
        gen.nfdRenderMode     = kNfdRenderNfcDotted;
        gen.clipboardNfdMode  = kClipboardNfdNotify;
        gen.nfdIndicator      = SaeotNfdIndicatorConfig{};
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

static std::mutex g_acDirCacheMutex;
static std::unordered_map<std::wstring, bool> g_acDirCache;

static bool DirContainsAntiCheatMarkers(const std::wstring& dirPath) {
    std::wstring key = ToLower(dirPath);
    {
        std::lock_guard<std::mutex> lock(g_acDirCacheMutex);
        auto it = g_acDirCache.find(key);
        if (it != g_acDirCache.end()) {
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
        std::lock_guard<std::mutex> lock(g_acDirCacheMutex);
        if (g_acDirCache.size() > 512) {
            g_acDirCache.clear();
        }
        g_acDirCache[std::move(key)] = found;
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

bool IsHeadlessGpuDriverDaemonName(const std::wstring& procNameLower) {
    if (procNameLower.empty()) return false;

    // Pure headless GPU driver containers, telemetry services, and kernel/overlay hook loaders
    // that have ZERO UI windows or text rendering. GUI companion apps (NVIDIA App, NVIDIA Overlay,
    // NVIDIA Web Helper, AMD Adrenalin, Intel Arc, RTSS, MSI Afterburner, RaiDrive) are NOT here
    // — they receive active macOS FreeType font rendering via Safe Font-Only Mode!
    static const wchar_t* kHeadlessGpuDaemons[] = {
        L"nvcontainer.exe",
        L"nvdisplay.container.exe",
        L"nvtelemetrycontainer.exe",
        L"nvbackend.exe",
        L"nvprofileupdater64.exe",
        L"nvoawrappercache.exe",
        L"nvspcaps64.exe",
        L"frameviewsdk.exe",
        L"presentmon_x64.exe",
        L"amdrsserv.exe",
        L"cncmd.exe",
        L"atieclxx.exe",
        L"rtsshooksloader.exe",
        L"rtsshooksloader64.exe"
    };
    for (const wchar_t* name : kHeadlessGpuDaemons) {
        if (procNameLower == name) return true;
    }
    return false;
}

bool IsGpuOverlayOrCefUiProcessName(const std::wstring& procNameLower) {
    if (procNameLower.empty()) return false;

    // Interactive GPU companion suites and in-game overlays (NVIDIA App, NVIDIA Overlay/ShadowPlay,
    // GeForce Experience, NVIDIA Broadcast, Control Panel, AMD Adrenalin/Overlay, Intel Arc Control,
    // RivaTuner/MSI Afterburner). These STAY ENABLED for GDI + DirectWrite + GDI+ macOS font rendering,
    // while Safe Font-Only Mode skips only conflicting D2D/DXGI, CreateProcess APC, and Titlebar hooks.
    static const wchar_t* kGpuOverlayUiExact[] = {
        L"nvidia app.exe",
        L"nvidia overlay.exe",
        L"nvidia share.exe",
        L"nvidia web helper.exe",
        L"nvidia geforce experience.exe",
        L"geforce experience.exe",
        L"nvidia broadcast.exe",
        L"nvidia broadcast ui.exe",
        L"nvidia notification.exe",
        L"nvcplui.exe",
        L"nvsphelper64.exe",
        L"nvtray.exe",
        L"nvsmartmaxapp.exe",
        L"nvsmartmaxapp64.exe",
        L"radeonsoftware.exe",
        L"amdow.exe",
        L"amddvr.exe",
        L"igcc.exe",
        L"igcctray.exe",
        L"arc control.exe",
        L"intelgraphicssoftware.exe",
        L"rtss.exe",
        L"msiafterburner.exe"
    };
    for (const wchar_t* name : kGpuOverlayUiExact) {
        if (procNameLower == name) return true;
    }
    return false;
}

bool IsGpuOverlayOrCefUiImagePath(const std::wstring& fullExePath) {
    if (fullExePath.empty()) return false;

    std::wstring pathLower = ToLower(fullExePath);
    for (wchar_t& ch : pathLower) {
        if (ch == L'/') ch = L'\\';
    }

    size_t lastSlash = pathLower.find_last_of(L'\\');
    std::wstring baseLower = (lastSlash == std::wstring::npos) ? pathLower : pathLower.substr(lastSlash + 1);
    if (IsGpuOverlayOrCefUiProcessName(baseLower)) {
        return true;
    }

    static const wchar_t* kGpuOverlayUiPathSegments[] = {
        L"\\nvidia corporation\\nvidia app\\",
        L"\\nvidia corporation\\nvidia geforce experience\\",
        L"\\nvidia corporation\\nvidia broadcast\\",
        L"\\nvidia corporation\\shadowplay\\",
        L"\\nvidia corporation\\nvcpl\\",
        L"\\nvidia corporation\\control panel client\\",
        L"\\nvidia corporation\\rtx",
        L"\\amd\\cnext\\",
        L"\\amd\\cnex\\",
        L"\\rivatuner statistics server\\",
        L"\\msi afterburner\\"
    };
    for (const wchar_t* seg : kGpuOverlayUiPathSegments) {
        if (pathLower.find(seg) != std::wstring::npos) {
            return true;
        }
    }
    return false;
}

bool IsMandatoryExcludedProcess(const std::wstring& procNameLower) {
    if (IsAntiCheatProcessName(procNameLower)) return true;
    if (IsHeadlessGpuDriverDaemonName(procNameLower)) return true;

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
        // Note: interactive powershell.exe is selectively gated in Console-Only Mode (PSReadLine 2.0.0 caret fix),
        // while non-interactive powershell.exe scripts (-Command/-File/-EncodedCommand/-NonInteractive) stay excluded!
        L"cmd.exe",
        L"pwsh.exe",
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
        L"tiworker.exe",
        L"trustedinstaller.exe",
        L"mousocoreworker.exe",
        L"smartscreen.exe",
        L"spoolsv.exe",
        L"werfault.exe",
        L"wermgr.exe",
        // Headless Windows input/hardware/headset pairing & Settings/Display topology brokers (zero visible UI text)
        L"gameinputrawinputproxy.exe",
        L"gameinputredistservice.exe",
        L"gameinputsvc.exe",
        L"mixedrealitypairinghelper.exe",
        L"systemsettingsbroker.exe",
        L"systemsettingsadminflows.exe",
        L"systemsettingsremovedevice.exe",
        L"displayswitch.exe",
        // Microsoft Office Click-to-Run virtualization/streaming infrastructure daemons & brokers
        // (NOT user apps like excel.exe/winword.exe/powerpnt.exe — those stay 100% enabled for font rendering!)
        L"officeclicktorun.exe",
        L"officec2rclient.exe",
        L"integratedoffice.exe",
        L"appvshnotify.exe",
        L"mavinject32.exe",
        L"officesvcmgr.exe",
        L"appvcleaner.exe",
        L"logcollector.exe",
        L"sdxhelper.exe",
        L"sdxhelperbgt.exe",
        L"protocolhandler.exe",
        L"officescrbroker.exe",
        L"officescrsanbroker.exe",
        L"officeappguardwin32.exe",
        L"msoadfsb.exe"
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

std::wstring NormalizeExclusionProcessName(const std::wstring& rawInput) {
    if (rawInput.empty()) return L"";
    size_t s = rawInput.find_first_not_of(L" \t\r\n\"'");
    if (s == std::wstring::npos) return L"";
    size_t e = rawInput.find_last_not_of(L" \t\r\n\"'");
    if (e < s) return L"";
    std::wstring trimmed = rawInput.substr(s, e - s + 1u);
    size_t sl = trimmed.find_last_of(L"\\/");
    if (sl != std::wstring::npos) {
        trimmed = trimmed.substr(sl + 1u);
    }
    if (trimmed.empty() || trimmed.size() > 180u) return L"";
    // Reject INI control / invalid filename characters
    for (wchar_t ch : trimmed) {
        if (ch < 0x20 || ch == L'=' || ch == L'[' || ch == L']' ||
            ch == L'*' || ch == L'?' || ch == L':' || ch == L'<' ||
            ch == L'>' || ch == L'|' || ch == L'"') {
            return L"";
        }
    }
    return ToLower(trimmed);
}

std::wstring NormalizeExclusionComment(const std::wstring& rawComment) {
    std::wstring out;
    out.reserve(std::min<size_t>(rawComment.size(), 160u));
    bool prevSpace = false;
    for (wchar_t ch : rawComment) {
        if (ch == L'\r' || ch == L'\n' || ch == L'\t') ch = L' ';
        else if (ch < 0x20) continue;
        if (ch == L' ') {
            if (out.empty() || prevSpace) continue;
            prevSpace = true;
            out.push_back(L' ');
        } else {
            prevSpace = false;
            out.push_back(ch);
        }
        if (out.size() >= 160u) break;
    }
    while (!out.empty() && out.back() == L' ') {
        out.pop_back();
    }
    return out;
}

std::vector<std::wstring> ExtractActiveUserExclusions(const std::vector<UserExclusionEntry>& entries) {
    std::vector<std::wstring> active;
    std::unordered_set<std::wstring> seen;
    for (const auto& e : entries) {
        if (!e.enabled) continue;
        std::wstring norm = NormalizeExclusionProcessName(e.processName);
        if (!norm.empty() && seen.insert(norm).second) {
            active.push_back(std::move(norm));
        }
    }
    return active;
}

bool LoadUserExclusionEntries(const std::wstring& iniPath, std::vector<UserExclusionEntry>& outEntries) {
    ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
    return ParseExclusionIniSection(iniPath, outEntries);
}

bool SaveUserExclusionEntries(const std::wstring& iniPath, const std::vector<UserExclusionEntry>& entries) {
    ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
    bool okPrimary = WriteExclusionEntriesSingleFile(iniPath, entries);

    const std::wstring userPath = GetUserConfigPath();
    const std::wstring sysPath  = GetSystemConfigPath();
    if (_wcsicmp(iniPath.c_str(), userPath.c_str()) == 0 || _wcsicmp(iniPath.c_str(), sysPath.c_str()) == 0) {
        bool okUser = (_wcsicmp(iniPath.c_str(), userPath.c_str()) == 0)
            ? okPrimary
            : WriteExclusionEntriesSingleFile(userPath, entries);
        if (_wcsicmp(iniPath.c_str(), sysPath.c_str()) != 0) {
            WriteExclusionEntriesSingleFile(sysPath, entries);
        }
        return okPrimary || okUser;
    }
    return okPrimary;
}

static INIT_ONCE g_builtInExclOnce = INIT_ONCE_STATIC_INIT;
static std::vector<BuiltInExclusionEntry>* g_builtInExclPtr = nullptr;

static BOOL CALLBACK InitBuiltInExclOnce(PINIT_ONCE, PVOID, PVOID*) {
    auto* out = new std::vector<BuiltInExclusionEntry>();
    std::unordered_set<std::wstring> seen;
    auto addGroup = [&](BuiltInExclusionCategory cat, std::initializer_list<const wchar_t*> names) {
        for (const wchar_t* n : names) {
            std::wstring low = ToLower(n);
            if (!low.empty() && seen.insert(low).second) {
                out->push_back({ std::move(low), cat });
            }
        }
    };

    // 1. OS & Desktop Core (mandatory system stability)
    addGroup(BuiltInExclusionCategory::SystemCore, {
            L"system", L"registry", L"smss.exe", L"csrss.exe", L"wininit.exe", L"winlogon.exe",
            L"services.exe", L"lsass.exe", L"lsaiso.exe", L"svchost.exe", L"dwm.exe",
            L"fontdrvhost.exe", L"sihost.exe", L"ctfmon.exe", L"logonui.exe", L"lockapp.exe",
            L"taskhostw.exe", L"taskmgr.exe", L"audiodg.exe", L"spoolsv.exe",
            L"werfault.exe", L"wermgr.exe", L"smartscreen.exe",
            L"gameinputrawinputproxy.exe", L"gameinputredistservice.exe",
            L"gameinputsvc.exe", L"mixedrealitypairinghelper.exe",
            L"systemsettingsbroker.exe", L"systemsettingsadminflows.exe",
            L"systemsettingsremovedevice.exe", L"displayswitch.exe"
        });

        // 2. Security & Anti-Cheat (Windows Defender + BattlEye/EAC/Vanguard/FACEIT/EA/ACE/GameGuard/XIGNCODE)
        addGroup(BuiltInExclusionCategory::SecurityAndAntiCheat, {
            L"msmpeng.exe", L"nissrv.exe", L"securityhealthservice.exe", L"sgrmbroker.exe",
            L"beservice.exe", L"beservice_x64.exe", L"beclient.exe", L"beclient_x64.exe",
            L"belauncher.exe", L"battleye.exe", L"arma3battleye.exe",
            L"execpubg.exe", L"tslgame.exe", L"tslgame_be.exe", L"tslgame_zk.exe", L"tslgame_uc.exe",
            L"zksvc.exe", L"ucsvc.exe",
            L"easyanticheat.exe", L"easyanticheat_eos.exe", L"easyanticheat_setup.exe",
            L"easyanticheat_eos_setup.exe", L"start_protected_game.exe", L"eac_launcher.exe",
            L"vgtray.exe", L"vgc.exe", L"vgm.exe", L"valorant-win64-shipping.exe", L"valorant.exe",
            L"faceit.exe", L"faceitclient.exe", L"faceitservice.exe", L"eseaclient.exe",
            L"eaanticheat.gameservice.exe", L"eaanticheat.gameservicelauncher.exe", L"eaanticheat.installer.exe",
            L"sguard64.exe", L"sguardsvc64.exe", L"ace-tray.exe", L"ace-guard.exe",
            L"gamemon.des", L"gamemon64.des", L"gameguard.des", L"xhunter1.exe", L"xxd-0.xem",
            L"blackcipher.aes", L"blackcipher64.aes", L"nexonguard.exe", L"ngm.exe"
        });

        // 3. Headless GPU Driver Daemons & Telemetry
        addGroup(BuiltInExclusionCategory::GpuDaemon, {
            L"nvcontainer.exe", L"nvdisplay.container.exe", L"nvtelemetrycontainer.exe",
            L"nvbackend.exe", L"nvprofileupdater64.exe", L"nvoawrappercache.exe",
            L"nvspcaps64.exe", L"frameviewsdk.exe", L"presentmon_x64.exe",
            L"amdrsserv.exe", L"cncmd.exe", L"atieclxx.exe",
            L"rtsshooksloader.exe", L"rtsshooksloader64.exe"
        });

        // 4. Headless CLI, Build Tools & Background System Workers
        addGroup(BuiltInExclusionCategory::CliAndBackground, {
            L"cmd.exe", L"pwsh.exe", L"git.exe", L"p4.exe", L"svn.exe",
            L"hg.exe", L"ssh.exe", L"node.exe", L"python.exe", L"pythonw.exe",
            L"cl.exe", L"link.exe", L"lib.exe", L"ninja.exe", L"cmake.exe", L"msbuild.exe",
            L"mspdbsrv.exe", L"searchindexer.exe", L"searchprotocolhost.exe", L"searchfilterhost.exe",
            L"runtimebroker.exe", L"backgroundtaskhost.exe", L"wmiprvse.exe",
            L"tiworker.exe", L"trustedinstaller.exe", L"mousocoreworker.exe",
            L"officeclicktorun.exe", L"officec2rclient.exe", L"integratedoffice.exe",
            L"appvshnotify.exe", L"mavinject32.exe", L"officesvcmgr.exe",
            L"appvcleaner.exe", L"logcollector.exe", L"sdxhelper.exe", L"sdxhelperbgt.exe",
            L"protocolhandler.exe", L"officescrbroker.exe", L"officescrsanbroker.exe",
            L"officeappguardwin32.exe", L"msoadfsb.exe"
        });

        // 5. saeot Internal Processes
        addGroup(BuiltInExclusionCategory::SaeotInternal, {
            L"saeot_svc.exe", L"saeot_helper32.exe", L"saeot_cli.exe",
            L"saeot_tray.exe", L"saeot_setup.exe", L"saeot_tests.exe"
        });

    std::sort(out->begin(), out->end(), [](const BuiltInExclusionEntry& a, const BuiltInExclusionEntry& b) {
        if (a.category != b.category) return static_cast<uint32_t>(a.category) < static_cast<uint32_t>(b.category);
        return a.processName < b.processName;
    });
    g_builtInExclPtr = out;
    return TRUE;
}

const std::vector<BuiltInExclusionEntry>& GetBuiltInExclusionEntries() {
    InitOnceExecuteOnce(&g_builtInExclOnce, InitBuiltInExclOnce, nullptr, nullptr);
    return *g_builtInExclPtr;
}

bool IsConsoleHostProcessName(const std::wstring& procNameLower) noexcept {
    return procNameLower == L"conhost.exe" || procNameLower == L"openconsole.exe";
}

bool IsComSurrogateProcessName(const std::wstring& procNameLower) noexcept {
    return procNameLower == L"dllhost.exe";
}

bool IsMsiInstallerProcessName(const std::wstring& procNameLower) noexcept {
    return procNameLower == L"msiexec.exe";
}

bool IsJavaConsoleLauncherProcessName(const std::wstring& procNameLower) noexcept {
    return procNameLower == L"java.exe";
}

bool IsWinPowerShellProcessName(const std::wstring& procNameLower) noexcept {
    return procNameLower == L"powershell.exe";
}

bool IsOfficeClickToRunAppProcessName(const std::wstring& procNameLower) noexcept {
    if (procNameLower.empty()) return false;
    static const wchar_t* kOfficeApps[] = {
        L"excel.exe",
        L"winword.exe",
        L"powerpnt.exe",
        L"outlook.exe",
        L"onenote.exe",
        L"onenotem.exe",
        L"msaccess.exe",
        L"mspub.exe",
        L"visio.exe",
        L"winproj.exe",
        L"excelcnv.exe",
        L"wordconv.exe",
        L"lync.exe"
    };
    for (const wchar_t* name : kOfficeApps) {
        if (procNameLower == name) return true;
    }
    return false;
}

std::wstring PresetToName(SaeotPreset preset) {
    switch (preset) {
        case kPresetMacOSClassicGrayscale: return i18n::Tr("preset.classic_grayscale");
        case kPresetMacOSSequoia:          return i18n::Tr("preset.sequoia");
        case kPresetMacOSLight:            return i18n::Tr("preset.light");
        case kPresetMacOSStrong:           return i18n::Tr("preset.strong");
        case kPresetMacOSClassic:          return i18n::Tr("preset.classic");
        case kPresetCustom:                return i18n::Tr("preset.custom");
        default:                           return i18n::Tr("preset.custom");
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

constexpr uint64_t kEbdtMirrorHashSalt   = 0xEBD7CACE00000005ULL; // v5: EBDT stripped + gasp 0x000A + monospace 1-cell Saeot Symbols (TTF/Var/TTC)
constexpr uint64_t kUnhintMirrorHashSalt = 0x04117CA5E0000004ULL; // v4: gasp 0x000A + monospace 1-cell Saeot Symbols (TTF/Var/TTC unhinted symmetric)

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
           pathLower.find(L"\\saeot\\unhint_cache\\") != std::wstring::npos ||
           pathLower.find(L"\\saeot\\sym_fonts\\") != std::wstring::npos;
}

bool TryWriteFontMirrorAtomic(const std::wstring& dir, const std::wstring& fileName,
                              const std::vector<uint8_t>& bytes, std::wstring& outPath,
                              bool (*verifyFn)(const std::wstring&),
                              bool forceOverwrite = false) {
    if (dir.empty()) return false;
    size_t psl = dir.find_last_of(L"\\/");
    if (psl != std::wstring::npos) {
        std::wstring parentDir = dir.substr(0, psl);
        CreateDirectoryW(parentDir.c_str(), nullptr);
        GrantAppContainerReadExecuteAcl(parentDir);
    }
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
    DeleteFileW((tmpPath + L":Zone.Identifier").c_str());
    if (!MoveFileExW(tmpPath.c_str(), finalPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmpPath.c_str());
        // Another process (e.g. Chromium renderer) may have finalPath mapped read-only right now;
        // re-apply ACLs and reuse it if it is already verified valid.
        if (GetFileAttributesW(finalPath.c_str()) != INVALID_FILE_ATTRIBUTES &&
            (!verifyFn || verifyFn(finalPath))) {
            DeleteFileW((finalPath + L":Zone.Identifier").c_str());
            GrantAppContainerReadExecuteAcl(finalPath);
            outPath = finalPath;
            return true;
        }
        return false;
    }

    DeleteFileW((finalPath + L":Zone.Identifier").c_str());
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

bool BuildEbdtMirrorCacheFileName(
    const std::wstring& srcFontPath,
    std::wstring& outFileName,
    uint64_t* outFileSize = nullptr,
    uint32_t hanjaBoostTier = 0)
{
    uint64_t salt = kEbdtMirrorHashSalt;
    if (hanjaBoostTier > 0) {
        salt ^= static_cast<uint64_t>(hanjaBoostTier & 0xFFu) * 0x9E3779B97F4A7C15ULL;
    }
    return BuildMirrorCacheFileName(srcFontPath, salt, outFileName, outFileSize);
}

bool BuildUnhintMirrorCacheFileName(
    const std::wstring& srcFontPath,
    std::wstring& outFileName,
    uint64_t* outFileSize = nullptr,
    uint32_t hanjaBoostTier = 0,
    bool stripGaspGridfit = true)
{
    uint64_t salt = kUnhintMirrorHashSalt;
    if (hanjaBoostTier > 0 || !stripGaspGridfit) {
        uint64_t mix = static_cast<uint64_t>(hanjaBoostTier & 0xFFu) | (stripGaspGridfit ? 0x100ULL : 0x200ULL);
        salt ^= mix * 0x9E3779B97F4A7C15ULL;
    }
    return BuildMirrorCacheFileName(srcFontPath, salt, outFileName, outFileSize);
}

inline int16_t ReadBES16(const uint8_t* p) noexcept {
    return static_cast<int16_t>(ReadBE16(p));
}

inline bool IsHanjaIdeographCodepoint(uint32_t cp) noexcept {
    return (cp >= 0x3400u && cp <= 0x4DBFu) ||   // CJK Unified Ideographs Extension A
           (cp >= 0x4E00u && cp <= 0x9FFFu) ||   // CJK Unified Ideographs (Basic)
           (cp >= 0xF900u && cp <= 0xFAFFu) ||   // CJK Compatibility Ideographs
           (cp >= 0x20000u && cp <= 0x2FA1Fu);   // CJK Extensions B..I + Compatibility Supplement
}

void CollectHanjaGidsFromCmapTable(
    const uint8_t* cmap,
    size_t len,
    uint32_t numGlyphs,
    std::vector<uint8_t>& isHanja,
    std::vector<uint8_t>& isNonHanja)
{
    if (!cmap || len < 4u || numGlyphs == 0u) return;
    const uint16_t numTables = ReadBE16(cmap + 2u);
    if (4u + static_cast<size_t>(numTables) * 8u > len) return;

    for (uint16_t t = 0; t < numTables; ++t) {
        const uint16_t plat = ReadBE16(cmap + 4u + static_cast<size_t>(t) * 8u);
        const uint16_t enc  = ReadBE16(cmap + 6u + static_cast<size_t>(t) * 8u);
        const size_t off    = static_cast<size_t>(ReadBE32(cmap + 8u + static_cast<size_t>(t) * 8u));
        if (!((plat == 3u && (enc == 1u || enc == 10u)) || plat == 0u)) continue;
        if (off + 4u > len) continue;
        const uint16_t fmt = ReadBE16(cmap + off);

        if (fmt == 4u && off + 14u <= len) {
            const size_t subLen = ReadBE16(cmap + off + 2u);
            if (subLen < 14u || off + subLen > len) continue;
            const uint16_t segCountX2 = ReadBE16(cmap + off + 6u);
            const uint16_t segCount = static_cast<uint16_t>(segCountX2 / 2u);
            const size_t endOff   = off + 14u;
            const size_t startOff = endOff + static_cast<size_t>(segCount) * 2u + 2u;
            const size_t deltaOff = startOff + static_cast<size_t>(segCount) * 2u;
            const size_t rangeOff = deltaOff + static_cast<size_t>(segCount) * 2u;
            if (rangeOff + static_cast<size_t>(segCount) * 2u > off + subLen) continue;

            for (uint16_t s = 0; s < segCount; ++s) {
                const uint16_t endCode       = ReadBE16(cmap + endOff + static_cast<size_t>(s) * 2u);
                const uint16_t startCode     = ReadBE16(cmap + startOff + static_cast<size_t>(s) * 2u);
                const int16_t  idDelta       = ReadBES16(cmap + deltaOff + static_cast<size_t>(s) * 2u);
                const uint16_t idRangeOffset = ReadBE16(cmap + rangeOff + static_cast<size_t>(s) * 2u);
                if (startCode == 0xFFFFu && endCode == 0xFFFFu) break;
                if (endCode < startCode) continue;
                for (uint32_t cp = startCode; cp <= endCode; ++cp) {
                    uint16_t gid = 0;
                    if (idRangeOffset == 0u) {
                        gid = static_cast<uint16_t>((cp + static_cast<uint32_t>(static_cast<int32_t>(idDelta))) & 0xFFFFu);
                    } else {
                        const size_t roPos = rangeOff + static_cast<size_t>(s) * 2u + idRangeOffset +
                                             static_cast<size_t>(cp - startCode) * 2u;
                        if (roPos + 2u <= off + subLen) {
                            gid = ReadBE16(cmap + roPos);
                            if (gid != 0u) {
                                gid = static_cast<uint16_t>((gid + static_cast<uint32_t>(static_cast<int32_t>(idDelta))) & 0xFFFFu);
                            }
                        }
                    }
                    if (gid > 0u && gid < numGlyphs) {
                        if (IsHanjaIdeographCodepoint(cp)) isHanja[gid] = 1u;
                        else isNonHanja[gid] = 1u;
                    }
                }
            }
        } else if (fmt == 12u && off + 16u <= len) {
            const uint32_t numGroups = ReadBE32(cmap + off + 12u);
            if (static_cast<uint64_t>(off) + 16ULL + static_cast<uint64_t>(numGroups) * 12ULL > len) continue;
            for (uint32_t g = 0; g < numGroups; ++g) {
                const size_t gOff = off + 16u + static_cast<size_t>(g) * 12u;
                const uint32_t startChar = ReadBE32(cmap + gOff);
                const uint32_t endChar   = ReadBE32(cmap + gOff + 4u);
                const uint32_t startGid  = ReadBE32(cmap + gOff + 8u);
                if (endChar < startChar || endChar > 0x10FFFFu) continue;
                const uint32_t maxSpan = (endChar - startChar > 65536u) ? 65536u : (endChar - startChar);
                for (uint32_t d = 0; d <= maxSpan; ++d) {
                    const uint32_t cp  = startChar + d;
                    const uint32_t gid = startGid + d;
                    if (gid > 0u && gid < numGlyphs) {
                        if (IsHanjaIdeographCodepoint(cp)) isHanja[gid] = 1u;
                        else isNonHanja[gid] = 1u;
                    }
                }
            }
        }
    }
}

struct SimpleGlyfPoint {
    double  x       = 0.0;
    double  y       = 0.0;
    uint8_t onCurve = 0u;
};

// Outward optical stem darkening for a single TrueType simple 'glyf' record, matching FreeType
// FT_Outline_EmboldenXY geometry while checking per-contour nesting depth & signed winding so
// mixed-winding CJK fonts (SimSun, Gulim, Batang) and nested islands (回/國) never erode inward.
bool EmboldenSimpleTrueTypeGlyf(
    const uint8_t* raw,
    size_t rawLen,
    double dxFUnits,
    double dyFUnits,
    std::vector<uint8_t>& out)
{
    if (!raw || rawLen < 12u) return false;
    const int16_t nContours = ReadBES16(raw);
    if (nContours <= 0 || nContours > 512) return false; // Empty or composite glyph -> keep untouched

    size_t pos = 10u;
    if (pos + static_cast<size_t>(nContours) * 2u + 2u > rawLen) return false;

    std::vector<uint16_t> endPts(static_cast<size_t>(nContours));
    for (int c = 0; c < nContours; ++c) {
        endPts[static_cast<size_t>(c)] = ReadBE16(raw + pos);
        pos += 2u;
        if (c > 0 && endPts[static_cast<size_t>(c)] < endPts[static_cast<size_t>(c - 1)]) {
            return false;
        }
    }
    const int nPts = static_cast<int>(endPts[static_cast<size_t>(nContours - 1)]) + 1;
    if (nPts <= 0 || nPts > 8192) return false;

    const uint16_t instrLen = ReadBE16(raw + pos);
    pos += 2u + static_cast<size_t>(instrLen);
    if (pos > rawLen) return false;

    // Decode RLE point flags
    std::vector<uint8_t> flags(static_cast<size_t>(nPts));
    for (int i = 0; i < nPts; ) {
        if (pos >= rawLen) return false;
        const uint8_t fl = raw[pos++];
        flags[static_cast<size_t>(i++)] = fl;
        if (fl & 0x08u) {
            if (pos >= rawLen) return false;
            uint8_t rep = raw[pos++];
            while (rep-- > 0u && i < nPts) {
                flags[static_cast<size_t>(i++)] = fl;
            }
        }
    }

    // Decode X & Y coordinates
    std::vector<SimpleGlyfPoint> pts(static_cast<size_t>(nPts));
    int32_t cx = 0;
    for (int i = 0; i < nPts; ++i) {
        const uint8_t fl = flags[static_cast<size_t>(i)];
        int32_t dx = 0;
        if (fl & 0x02u) {
            if (pos >= rawLen) return false;
            const int32_t v = raw[pos++];
            dx = (fl & 0x10u) ? v : -v;
        } else if (!(fl & 0x10u)) {
            if (pos + 2u > rawLen) return false;
            dx = ReadBES16(raw + pos);
            pos += 2u;
        }
        cx += dx;
        pts[static_cast<size_t>(i)].x = static_cast<double>(cx);
        pts[static_cast<size_t>(i)].onCurve = fl & 0x01u;
    }

    int32_t cy = 0;
    for (int i = 0; i < nPts; ++i) {
        const uint8_t fl = flags[static_cast<size_t>(i)];
        int32_t dy = 0;
        if (fl & 0x04u) {
            if (pos >= rawLen) return false;
            const int32_t v = raw[pos++];
            dy = (fl & 0x20u) ? v : -v;
        } else if (!(fl & 0x20u)) {
            if (pos + 2u > rawLen) return false;
            dy = ReadBES16(raw + pos);
            pos += 2u;
        }
        cy += dy;
        pts[static_cast<size_t>(i)].y = static_cast<double>(cy);
    }

    struct ContourMeta {
        int    first  = 0;
        int    last   = 0;
        double area2  = 0.0;
        double minX   = 0.0;
        double maxX   = 0.0;
        double minY   = 0.0;
        double maxY   = 0.0;
        int    parent = -1;
    };
    std::vector<ContourMeta> ci(static_cast<size_t>(nContours));
    int st = 0;
    for (int c = 0; c < nContours; ++c) {
        const int en = static_cast<int>(endPts[static_cast<size_t>(c)]);
        auto& m = ci[static_cast<size_t>(c)];
        m.first = st;
        m.last  = en;
        m.minX = m.maxX = pts[static_cast<size_t>(st)].x;
        m.minY = m.maxY = pts[static_cast<size_t>(st)].y;
        double a2 = 0.0;
        for (int i = st; i <= en; ++i) {
            const auto& p0 = pts[static_cast<size_t>(i)];
            const auto& p1 = pts[static_cast<size_t>((i == en) ? st : (i + 1))];
            m.minX = std::min(m.minX, p0.x);
            m.maxX = std::max(m.maxX, p0.x);
            m.minY = std::min(m.minY, p0.y);
            m.maxY = std::max(m.maxY, p0.y);
            a2 += p0.x * p1.y - p1.x * p0.y;
        }
        m.area2 = a2;
        st = en + 1;
    }

    auto ptInPoly = [&](int cIdx, double px, double py) -> bool {
        int winding = 0;
        const int f = ci[static_cast<size_t>(cIdx)].first;
        const int l = ci[static_cast<size_t>(cIdx)].last;
        for (int i = f; i <= l; ++i) {
            const auto& a = pts[static_cast<size_t>(i)];
            const auto& b = pts[static_cast<size_t>((i == l) ? f : (i + 1))];
            const double cross = (b.x - a.x) * (py - a.y) - (b.y - a.y) * (px - a.x);
            if (a.y <= py) {
                if (b.y > py && cross > 0.0) ++winding;
            } else {
                if (b.y <= py && cross < 0.0) --winding;
            }
        }
        return winding != 0;
    };

    // Determine minimal enclosing parent contour via multi-midpoint majority test
    for (int c = 0; c < nContours; ++c) {
        if (ci[static_cast<size_t>(c)].area2 == 0.0) continue;
        const int fC = ci[static_cast<size_t>(c)].first;
        const int lC = ci[static_cast<size_t>(c)].last;
        const int lenC = lC - fC + 1;
        const int samples = std::min(lenC, 4);
        double bestArea = 1e300;
        int bestParent = -1;

        for (int o = 0; o < nContours; ++o) {
            if (o == c) continue;
            const double oArea = std::fabs(ci[static_cast<size_t>(o)].area2);
            if (oArea <= std::fabs(ci[static_cast<size_t>(c)].area2) || oArea >= bestArea) continue;
            if (ci[static_cast<size_t>(c)].minX < ci[static_cast<size_t>(o)].minX ||
                ci[static_cast<size_t>(c)].maxX > ci[static_cast<size_t>(o)].maxX ||
                ci[static_cast<size_t>(c)].minY < ci[static_cast<size_t>(o)].minY ||
                ci[static_cast<size_t>(c)].maxY > ci[static_cast<size_t>(o)].maxY) {
                continue;
            }
            int hits = 0;
            for (int k = 0; k < samples; ++k) {
                const int i0 = fC + (k * lenC) / samples;
                const int i1 = (i0 == lC) ? fC : (i0 + 1);
                const double mx = 0.5 * (pts[static_cast<size_t>(i0)].x + pts[static_cast<size_t>(i1)].x);
                const double my = 0.5 * (pts[static_cast<size_t>(i0)].y + pts[static_cast<size_t>(i1)].y);
                if (ptInPoly(o, mx, my)) ++hits;
            }
            if (hits * 2 > samples) {
                bestArea = oArea;
                bestParent = o;
            }
        }
        ci[static_cast<size_t>(c)].parent = bestParent;
    }

    const double hx = dxFUnits * 0.5;
    const double hy = dyFUnits * 0.5;
    std::vector<SimpleGlyfPoint> newPts = pts;

    for (int c = 0; c < nContours; ++c) {
        if (ci[static_cast<size_t>(c)].area2 == 0.0) continue;
        int depth = 0;
        for (int p = ci[static_cast<size_t>(c)].parent, guard = 0; p != -1 && guard < nContours; ++guard) {
            ++depth;
            p = ci[static_cast<size_t>(p)].parent;
        }
        // Even depth = outer/island (expand area); odd depth = hole (shrink area to thicken stroke).
        // Combined with contour's own winding sign, this guarantees outward thickening even on mixed-winding glyphs!
        const bool wantExpandSelf = ((depth & 1) == 0);
        const bool contourIsCW    = (ci[static_cast<size_t>(c)].area2 < 0.0);
        const bool useLeftNormal  = (wantExpandSelf == contourIsCW);

        const int f = ci[static_cast<size_t>(c)].first;
        const int l = ci[static_cast<size_t>(c)].last;
        const int m = l - f + 1;
        if (m < 2) continue;

        for (int idx = 0; idx < m; ++idx) {
            const int cur = f + idx;
            double inX = 0.0, inY = 0.0, lIn = 0.0;
            for (int step = 1; step < m; ++step) {
                const int prv = f + ((idx - step + m) % m);
                const double vx = pts[static_cast<size_t>(cur)].x - pts[static_cast<size_t>(prv)].x;
                const double vy = pts[static_cast<size_t>(cur)].y - pts[static_cast<size_t>(prv)].y;
                const double len = std::hypot(vx, vy);
                if (len > 1e-6) {
                    inX = vx / len;
                    inY = vy / len;
                    lIn = len;
                    break;
                }
            }
            double outX = 0.0, outY = 0.0, lOut = 0.0;
            for (int step = 1; step < m; ++step) {
                const int nxt = f + ((idx + step) % m);
                const double vx = pts[static_cast<size_t>(nxt)].x - pts[static_cast<size_t>(cur)].x;
                const double vy = pts[static_cast<size_t>(nxt)].y - pts[static_cast<size_t>(cur)].y;
                const double len = std::hypot(vx, vy);
                if (len > 1e-6) {
                    outX = vx / len;
                    outY = vy / len;
                    lOut = len;
                    break;
                }
            }
            if (lIn <= 0.0 || lOut <= 0.0) continue;

            const double d = inX * outX + inY * outY;
            double sx = 0.0, sy = 0.0;
            if (d > -0.9375) { // ~160 deg turn guard (matches FreeType ftoutln.c)
                const double denom = 1.0 + d;
                const double bisX  = useLeftNormal ? -(inY + outY) : (inY + outY);
                const double bisY  = useLeftNormal ? (inX + outX)  : -(inX + outX);
                double q = outX * inY - outY * inX;
                if (useLeftNormal) q = -q;
                const double lmin = std::min(lIn, lOut);

                if (hx * q <= lmin * denom) sx = bisX * hx / denom;
                else if (q > 1e-6)          sx = bisX * lmin / q;

                if (hy * q <= lmin * denom) sy = bisY * hy / denom;
                else if (q > 1e-6)          sy = bisY * lmin / q;

                sx = std::clamp(sx, -dxFUnits * 1.25, dxFUnits * 1.25);
                sy = std::clamp(sy, -dyFUnits * 1.25, dyFUnits * 1.25);
            }
            newPts[static_cast<size_t>(cur)].x = std::round(pts[static_cast<size_t>(cur)].x + sx);
            newPts[static_cast<size_t>(cur)].y = std::round(pts[static_cast<size_t>(cur)].y + sy);
        }
    }

    std::vector<int16_t> ix(static_cast<size_t>(nPts));
    std::vector<int16_t> iy(static_cast<size_t>(nPts));
    int16_t minX = static_cast<int16_t>(std::clamp(std::lround(newPts[0].x), -32768L, 32767L));
    int16_t maxX = minX;
    int16_t minY = static_cast<int16_t>(std::clamp(std::lround(newPts[0].y), -32768L, 32767L));
    int16_t maxY = minY;
    for (int i = 0; i < nPts; ++i) {
        ix[static_cast<size_t>(i)] = static_cast<int16_t>(std::clamp(std::lround(newPts[static_cast<size_t>(i)].x), -32768L, 32767L));
        iy[static_cast<size_t>(i)] = static_cast<int16_t>(std::clamp(std::lround(newPts[static_cast<size_t>(i)].y), -32768L, 32767L));
        minX = std::min(minX, ix[static_cast<size_t>(i)]);
        maxX = std::max(maxX, ix[static_cast<size_t>(i)]);
        minY = std::min(minY, iy[static_cast<size_t>(i)]);
        maxY = std::max(maxY, iy[static_cast<size_t>(i)]);
    }

    out.clear();
    out.reserve(rawLen + 32u);
    auto push16 = [&](uint16_t v) {
        out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
        out.push_back(static_cast<uint8_t>(v & 0xFFu));
    };
    push16(static_cast<uint16_t>(nContours));
    push16(static_cast<uint16_t>(minX));
    push16(static_cast<uint16_t>(minY));
    push16(static_cast<uint16_t>(maxX));
    push16(static_cast<uint16_t>(maxY));
    for (int c = 0; c < nContours; ++c) {
        push16(endPts[static_cast<size_t>(c)]);
    }
    push16(0u); // instructionLength = 0 (displaced Hanja points should not run stale delta hints)

    std::vector<uint8_t> encFlags(static_cast<size_t>(nPts));
    std::vector<uint8_t> encX;
    std::vector<uint8_t> encY;
    encX.reserve(static_cast<size_t>(nPts) * 2u);
    encY.reserve(static_cast<size_t>(nPts) * 2u);

    int32_t prevX = 0, prevY = 0;
    for (int i = 0; i < nPts; ++i) {
        uint8_t fl = newPts[static_cast<size_t>(i)].onCurve ? 0x01u : 0x00u;
        const int32_t dx = static_cast<int32_t>(ix[static_cast<size_t>(i)]) - prevX;
        const int32_t dy = static_cast<int32_t>(iy[static_cast<size_t>(i)]) - prevY;
        prevX = ix[static_cast<size_t>(i)];
        prevY = iy[static_cast<size_t>(i)];

        if (dx == 0) {
            fl |= 0x10u;
        } else if (dx >= -255 && dx <= 255) {
            fl |= 0x02u;
            if (dx > 0) fl |= 0x10u;
            encX.push_back(static_cast<uint8_t>(dx < 0 ? -dx : dx));
        } else {
            encX.push_back(static_cast<uint8_t>((dx >> 8) & 0xFF));
            encX.push_back(static_cast<uint8_t>(dx & 0xFF));
        }

        if (dy == 0) {
            fl |= 0x20u;
        } else if (dy >= -255 && dy <= 255) {
            fl |= 0x04u;
            if (dy > 0) fl |= 0x20u;
            encY.push_back(static_cast<uint8_t>(dy < 0 ? -dy : dy));
        } else {
            encY.push_back(static_cast<uint8_t>((dy >> 8) & 0xFF));
            encY.push_back(static_cast<uint8_t>(dy & 0xFF));
        }
        encFlags[static_cast<size_t>(i)] = fl;
    }

    for (int i = 0; i < nPts; ) {
        const uint8_t fl = encFlags[static_cast<size_t>(i)];
        int run = 1;
        while (i + run < nPts && encFlags[static_cast<size_t>(i + run)] == fl && run < 256) {
            ++run;
        }
        if (run >= 3) {
            out.push_back(static_cast<uint8_t>(fl | 0x08u));
            out.push_back(static_cast<uint8_t>(run - 1));
            i += run;
        } else {
            out.push_back(fl);
            ++i;
        }
    }
    out.insert(out.end(), encX.begin(), encX.end());
    out.insert(out.end(), encY.begin(), encY.end());
    while (out.size() & 3u) out.push_back(0u);
    return true;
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

bool FindExistingEbdtMirrorPath(const std::wstring& srcFontPath, std::wstring& outMirrorPath, uint32_t hanjaBoostTier = 0) {
    std::wstring cacheFileName;
    if (!BuildEbdtMirrorCacheFileName(srcFontPath, cacheFileName, nullptr, hanjaBoostTier)) {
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

bool VerifyTrueTypeMirrorFile(const std::wstring& mirrorPath) {
    bool hasGlyf = false, hasCff = false, isColor = false, hasEbdt = false, hasGasp = false, gaspNeedsUnhint = false;
    if (!InspectFontFileGaspState(mirrorPath, hasGlyf, hasCff, isColor, hasEbdt, hasGasp, gaspNeedsUnhint)) {
        return false;
    }
    return hasGlyf && !hasCff && !isColor;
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

bool ApplyHanjaGlyfBoostToSfntBuffer(
    std::vector<uint8_t>& fontBytes,
    uint32_t hanjaBoostTier,
    bool stripEbdt,
    bool stripGaspGridfit,
    uint32_t* outBoostedGlyphs)
{
    if (outBoostedGlyphs) *outBoostedGlyphs = 0u;
    if (hanjaBoostTier == 0u) return false;

    const size_t fileSize = fontBytes.size();
    if (fileSize < 16u || fileSize > 64ULL * 1024ULL * 1024ULL) {
        return false;
    }

    double pctX = 0.0135, pctY = 0.0085;
    if (hanjaBoostTier == 1u) {
        pctX = 0.0095; pctY = 0.0060;
    } else if (hanjaBoostTier >= 3u) {
        pctX = 0.0175; pctY = 0.0110;
    }

    const uint8_t* src = fontBytes.data();
    const bool isTtc = (ReadBE32(src) == MakeTagBE('t', 't', 'c', 'f'));
    std::vector<uint32_t> faceOffs;

    if (isTtc) {
        const uint32_t numFonts = ReadBE32(src + 8u);
        if (numFonts == 0u || numFonts > 64u) return false;
        if (12u + static_cast<size_t>(numFonts) * 4u > fileSize) return false;
        faceOffs.reserve(numFonts);
        for (uint32_t i = 0; i < numFonts; ++i) {
            faceOffs.push_back(ReadBE32(src + 12u + static_cast<size_t>(i) * 4u));
        }
    } else {
        faceOffs.push_back(0u);
    }

    struct TblRec {
        uint32_t tag  = 0;
        uint32_t csum = 0;
        uint32_t off  = 0;
        uint32_t len  = 0;
    };
    struct FaceInfo {
        uint32_t sfntVer = 0;
        std::vector<TblRec> tables;
        uint32_t glyfOff = 0, glyfLen = 0;
        uint32_t locaOff = 0, locaLen = 0;
        uint32_t headOff = 0, headLen = 0;
        uint32_t maxpOff = 0, maxpLen = 0;
        uint32_t cmapOff = 0, cmapLen = 0;
        uint32_t os2Off  = 0, os2Len  = 0;
    };
    struct GlyfGroup {
        uint32_t glyfOff = 0, glyfLen = 0;
        uint32_t locaOff = 0, locaLen = 0;
        uint16_t upem = 0, numGlyphs = 0;
        int16_t  locaFmt = 0;
        int16_t  outLocaFmt = 0;
        bool     anyNonBoldFace = false;
        std::vector<uint8_t> isHanja;
        std::vector<uint8_t> isNonHanja;
        std::vector<uint8_t> newGlyf;
        std::vector<uint8_t> newLoca;
    };

    std::vector<FaceInfo> faces(faceOffs.size());
    std::map<std::pair<uint32_t, uint32_t>, GlyfGroup> glyfGroups;

    for (size_t fi = 0; fi < faceOffs.size(); ++fi) {
        const size_t fo = static_cast<size_t>(faceOffs[fi]);
        if (fo + 12u > fileSize) return false;
        auto& f = faces[fi];
        f.sfntVer = ReadBE32(src + fo);
        if (f.sfntVer != 0x00010000u && f.sfntVer != MakeTagBE('t', 'r', 'u', 'e')) {
            return false; // Refuse OTF/CFF or invalid SFNT
        }
        const uint16_t nt = ReadBE16(src + fo + 4u);
        if (nt == 0u || nt > 256u) return false;
        if (fo + 12u + static_cast<size_t>(nt) * 16u > fileSize) return false;

        f.tables.resize(nt);
        bool faceHasEbdt = false;
        for (uint16_t i = 0; i < nt; ++i) {
            const uint8_t* p = src + fo + 12u + static_cast<size_t>(i) * 16u;
            const TblRec rec{ ReadBE32(p), ReadBE32(p + 4u), ReadBE32(p + 8u), ReadBE32(p + 12u) };
            if (static_cast<uint64_t>(rec.off) + static_cast<uint64_t>(rec.len) > fileSize) return false;
            f.tables[i] = rec;

            if (IsColorFontTableTagBE(rec.tag)) return false;
            if (rec.tag == MakeTagBE('C', 'F', 'F', ' ') || rec.tag == MakeTagBE('C', 'F', 'F', '2')) return false;
            if (IsEbdtTableTagBE(rec.tag)) faceHasEbdt = true;

            if      (rec.tag == MakeTagBE('g', 'l', 'y', 'f')) { f.glyfOff = rec.off; f.glyfLen = rec.len; }
            else if (rec.tag == MakeTagBE('l', 'o', 'c', 'a')) { f.locaOff = rec.off; f.locaLen = rec.len; }
            else if (rec.tag == MakeTagBE('h', 'e', 'a', 'd')) { f.headOff = rec.off; f.headLen = rec.len; }
            else if (rec.tag == MakeTagBE('m', 'a', 'x', 'p')) { f.maxpOff = rec.off; f.maxpLen = rec.len; }
            else if (rec.tag == MakeTagBE('c', 'm', 'a', 'p')) { f.cmapOff = rec.off; f.cmapLen = rec.len; }
            else if (rec.tag == MakeTagBE('O', 'S', '/', '2')) { f.os2Off  = rec.off; f.os2Len  = rec.len; }
        }

        if (stripEbdt && faceHasEbdt && f.glyfLen == 0u) {
            return false; // Never strip bitmap-only faces
        }
        if (f.glyfLen == 0u || f.locaLen == 0u || f.headLen < 54u || f.maxpLen < 6u || f.cmapLen < 4u) {
            continue;
        }

        const uint16_t upem      = ReadBE16(src + f.headOff + 18u);
        const uint16_t macStyle  = ReadBE16(src + f.headOff + 44u);
        const int16_t  locaFmt   = ReadBES16(src + f.headOff + 50u);
        const uint16_t numGlyphs = ReadBE16(src + f.maxpOff + 4u);
        if (upem < 16u || upem > 16384u || numGlyphs == 0u || (locaFmt != 0 && locaFmt != 1)) {
            continue;
        }
        const size_t needLoca = static_cast<size_t>(numGlyphs + 1u) * (locaFmt == 0 ? 2u : 4u);
        if (f.locaLen < needLoca) continue;

        bool isBoldFace = ((macStyle & 0x0001u) != 0u);
        if (f.os2Len >= 6u && ReadBE16(src + f.os2Off + 4u) >= 600u) {
            isBoldFace = true;
        }

        auto& grp = glyfGroups[std::make_pair(f.glyfOff, f.locaOff)];
        if (grp.glyfLen == 0u) {
            grp.glyfOff   = f.glyfOff;
            grp.glyfLen   = f.glyfLen;
            grp.locaOff   = f.locaOff;
            grp.locaLen   = f.locaLen;
            grp.upem      = upem;
            grp.numGlyphs = numGlyphs;
            grp.locaFmt   = locaFmt;
            grp.outLocaFmt = locaFmt;
            grp.isHanja.assign(numGlyphs, 0u);
            grp.isNonHanja.assign(numGlyphs, 0u);
        }
        if (!isBoldFace) {
            grp.anyNonBoldFace = true;
        }
        if (grp.numGlyphs == numGlyphs) {
            CollectHanjaGidsFromCmapTable(src + f.cmapOff, f.cmapLen, numGlyphs, grp.isHanja, grp.isNonHanja);
        }
    }

    uint32_t totalBoosted = 0u;
    for (auto& kv : glyfGroups) {
        auto& g = kv.second;
        if (!g.anyNonBoldFace || g.upem == 0u || g.numGlyphs == 0u) continue;

        // Fast check: skip fonts with ZERO exclusive-Hanja glyphs (e.g. Segoe UI, Arial, Consolas, NanumGothic-only)
        bool hasAnyHanja = false;
        for (uint32_t gid = 1u; gid < g.numGlyphs; ++gid) {
            if (g.isHanja[gid] && !g.isNonHanja[gid]) {
                hasAnyHanja = true;
                break;
            }
        }
        if (!hasAnyHanja) continue;

        const double dx = std::max(1.0, static_cast<double>(g.upem) * pctX);
        const double dy = std::max(1.0, static_cast<double>(g.upem) * pctY);

        std::vector<uint32_t> oldOffs(static_cast<size_t>(g.numGlyphs) + 1u);
        for (uint32_t i = 0u; i <= g.numGlyphs; ++i) {
            oldOffs[i] = (g.locaFmt == 0)
                ? static_cast<uint32_t>(ReadBE16(src + g.locaOff + static_cast<size_t>(i) * 2u)) * 2u
                : ReadBE32(src + g.locaOff + static_cast<size_t>(i) * 4u);
            if (oldOffs[i] > g.glyfLen || (i > 0u && oldOffs[i] < oldOffs[i - 1u])) {
                return false;
            }
        }

        g.newGlyf.reserve(static_cast<size_t>(g.glyfLen) + static_cast<size_t>(g.glyfLen) / 8u);
        std::vector<uint32_t> newOffs(static_cast<size_t>(g.numGlyphs) + 1u);
        std::vector<uint8_t> tmpGlyf;
        uint32_t groupBoosted = 0u;

        for (uint32_t gid = 0u; gid < g.numGlyphs; ++gid) {
            newOffs[gid] = static_cast<uint32_t>(g.newGlyf.size());
            const uint32_t s = oldOffs[gid];
            const uint32_t e = oldOffs[gid + 1u];
            if (e <= s) continue;
            const uint8_t* raw = src + g.glyfOff + s;
            const size_t rlen = static_cast<size_t>(e - s);
            if (g.isHanja[gid] && !g.isNonHanja[gid] && EmboldenSimpleTrueTypeGlyf(raw, rlen, dx, dy, tmpGlyf)) {
                g.newGlyf.insert(g.newGlyf.end(), tmpGlyf.begin(), tmpGlyf.end());
                ++groupBoosted;
            } else {
                g.newGlyf.insert(g.newGlyf.end(), raw, raw + rlen);
                while (g.newGlyf.size() & 3u) g.newGlyf.push_back(0u);
            }
        }
        newOffs[g.numGlyphs] = static_cast<uint32_t>(g.newGlyf.size());

        if (groupBoosted == 0u) {
            g.newGlyf.clear();
            continue;
        }
        totalBoosted += groupBoosted;

        g.outLocaFmt = (newOffs[g.numGlyphs] <= 131070u && g.locaFmt == 0) ? 0 : 1;
        if (g.outLocaFmt == 0) {
            g.newLoca.resize((static_cast<size_t>(g.numGlyphs) + 1u) * 2u);
            for (uint32_t i = 0u; i <= g.numGlyphs; ++i) {
                WriteBE16(g.newLoca.data() + static_cast<size_t>(i) * 2u, static_cast<uint16_t>(newOffs[i] / 2u));
            }
        } else {
            g.newLoca.resize((static_cast<size_t>(g.numGlyphs) + 1u) * 4u);
            for (uint32_t i = 0u; i <= g.numGlyphs; ++i) {
                WriteBE32(g.newLoca.data() + static_cast<size_t>(i) * 4u, newOffs[i]);
            }
        }
    }

    if (totalBoosted == 0u) {
        return false; // Zero Hanja glyphs boosted -> let caller fall back to fast in-place strip
    }

    static constexpr uint8_t kUnhintedGasp[8] = { 0x00, 0x01, 0x00, 0x01, 0xFF, 0xFF, 0x00, 0x0A };

    std::vector<uint8_t> out;
    size_t hdrSize = isTtc ? (12u + faces.size() * 4u) : 0u;
    std::vector<uint32_t> newFaceOffs(faces.size());
    std::vector<std::vector<TblRec>> outTables(faces.size());

    for (size_t fi = 0; fi < faces.size(); ++fi) {
        newFaceOffs[fi] = static_cast<uint32_t>(hdrSize);
        bool hasGasp = false;
        for (const auto& t : faces[fi].tables) {
            if (t.tag == MakeTagBE('D', 'S', 'I', 'G')) continue;
            if (stripEbdt && IsEbdtTableTagBE(t.tag)) continue;
            if (t.tag == MakeTagBE('g', 'a', 's', 'p')) hasGasp = true;
            outTables[fi].push_back(t);
        }
        if (stripGaspGridfit && !hasGasp) {
            outTables[fi].push_back({ MakeTagBE('g', 'a', 's', 'p'), 0u, 0u, 8u });
        }
        std::sort(outTables[fi].begin(), outTables[fi].end(), [](const TblRec& a, const TblRec& b) {
            return a.tag < b.tag;
        });
        hdrSize += 12u + outTables[fi].size() * 16u;
    }
    while (hdrSize & 3u) ++hdrSize;
    out.resize(hdrSize, 0u);

    std::map<std::pair<uint32_t, uint32_t>, std::pair<uint32_t, uint32_t>> written;
    uint32_t gaspWrittenOff = 0u;
    std::vector<uint8_t> patchedHead;

    for (size_t fi = 0; fi < faces.size(); ++fi) {
        auto itGrp = glyfGroups.find(std::make_pair(faces[fi].glyfOff, faces[fi].locaOff));
        const bool hasRebuilt = (itGrp != glyfGroups.end() && !itGrp->second.newGlyf.empty());

        for (auto& t : outTables[fi]) {
            if (stripGaspGridfit && t.tag == MakeTagBE('g', 'a', 's', 'p')) {
                if (gaspWrittenOff == 0u) {
                    gaspWrittenOff = static_cast<uint32_t>(out.size());
                    out.insert(out.end(), kUnhintedGasp, kUnhintedGasp + 8u);
                }
                t.off  = gaspWrittenOff;
                t.len  = 8u;
                t.csum = ComputeOpenTypeChecksum(kUnhintedGasp, 8u);
                continue;
            }

            const auto key = std::make_pair(t.tag, t.off);
            auto wit = written.find(key);
            if (wit != written.end()) {
                t.off  = wit->second.first;
                t.len  = wit->second.second;
                t.csum = ComputeOpenTypeChecksum(out.data() + t.off, t.len);
                continue;
            }

            const uint8_t* dataPtr = src + t.off;
            size_t dataLen = t.len;
            if (t.tag == MakeTagBE('h', 'e', 'a', 'd') && t.len >= 54u) {
                patchedHead.assign(src + t.off, src + t.off + t.len);
                WriteBE32(patchedHead.data() + 8u, 0u); // Zero checkSumAdjustment
                if (hasRebuilt) {
                    WriteBE16(patchedHead.data() + 50u, static_cast<uint16_t>(itGrp->second.outLocaFmt));
                }
                dataPtr = patchedHead.data();
                dataLen = patchedHead.size();
            } else if (hasRebuilt) {
                if (t.tag == MakeTagBE('g', 'l', 'y', 'f')) {
                    dataPtr = itGrp->second.newGlyf.data();
                    dataLen = itGrp->second.newGlyf.size();
                } else if (t.tag == MakeTagBE('l', 'o', 'c', 'a')) {
                    dataPtr = itGrp->second.newLoca.data();
                    dataLen = itGrp->second.newLoca.size();
                }
            }

            const uint32_t newOff = static_cast<uint32_t>(out.size());
            out.insert(out.end(), dataPtr, dataPtr + dataLen);
            while (out.size() & 3u) out.push_back(0u);
            t.off  = newOff;
            t.len  = static_cast<uint32_t>(dataLen);
            t.csum = ComputeOpenTypeChecksum(out.data() + newOff, dataLen);
            written[key] = { newOff, static_cast<uint32_t>(dataLen) };
        }
    }

    if (isTtc) {
        WriteBE32(out.data() + 0u, MakeTagBE('t', 't', 'c', 'f'));
        WriteBE32(out.data() + 4u, 0x00010000u); // Clean TTC v1.0 header (no stale DSIG)
        WriteBE32(out.data() + 8u, static_cast<uint32_t>(faces.size()));
        for (size_t fi = 0; fi < faces.size(); ++fi) {
            WriteBE32(out.data() + 12u + fi * 4u, newFaceOffs[fi]);
        }
    }

    for (size_t fi = 0; fi < faces.size(); ++fi) {
        uint8_t* h = out.data() + newFaceOffs[fi];
        const uint16_t nt = static_cast<uint16_t>(outTables[fi].size());
        uint16_t maxPow2 = 1u;
        uint16_t entrySelector = 0u;
        while (static_cast<uint32_t>(maxPow2) * 2u <= nt) {
            maxPow2 = static_cast<uint16_t>(maxPow2 * 2u);
            ++entrySelector;
        }
        const uint16_t searchRange = static_cast<uint16_t>(maxPow2 * 16u);
        const uint16_t rangeShift  = static_cast<uint16_t>(nt * 16u - searchRange);

        WriteBE32(h + 0u,  faces[fi].sfntVer);
        WriteBE16(h + 4u,  nt);
        WriteBE16(h + 6u,  searchRange);
        WriteBE16(h + 8u,  entrySelector);
        WriteBE16(h + 10u, rangeShift);

        for (uint16_t i = 0; i < nt; ++i) {
            uint8_t* r = h + 12u + static_cast<size_t>(i) * 16u;
            WriteBE32(r + 0u,  outTables[fi][i].tag);
            WriteBE32(r + 4u,  outTables[fi][i].csum);
            WriteBE32(r + 8u,  outTables[fi][i].off);
            WriteBE32(r + 12u, outTables[fi][i].len);
        }
    }

    if (!isTtc && !outTables.empty()) {
        const uint32_t totalSum = ComputeOpenTypeChecksum(out.data(), out.size());
        for (const auto& t : outTables[0]) {
            if (t.tag == MakeTagBE('h', 'e', 'a', 'd') && t.len >= 54u && t.off + t.len <= out.size()) {
                WriteBE32(out.data() + t.off + 8u, 0xB1B0AFBAu - totalSum);
                break;
            }
        }
    }

    fontBytes.swap(out);
    if (outBoostedGlyphs) *outBoostedGlyphs = totalBoosted;
    return true;
}

bool EnsureEbdtStrippedFontCopy(
    const std::wstring& srcFontPath,
    std::wstring& outStrippedPath,
    bool forceRebuild,
    uint32_t hanjaBoostTier)
{
    uint64_t fileSize = 0;
    std::wstring cacheFileName;
    if (!BuildEbdtMirrorCacheFileName(srcFontPath, cacheFileName, &fileSize, hanjaBoostTier)) {
        return false;
    }

    // Fast header-only check: skip non-EBDT & color emoji fonts without reading the whole file
    if (!InspectFontFileForEbdt(srcFontPath, nullptr)) {
        return false;
    }

    const std::wstring sysCacheDir  = GetSaeotDataDir() + L"\\ebdt_cache";
    const std::wstring userCacheDir = GetSaeotUserDataDir() + L"\\ebdt_cache";

    // Fast path (lock-free): already pre-warmed and verified valid in %ProgramData% or %LOCALAPPDATA%!
    auto tryFastHit = [&](bool deleteInvalid) -> bool {
        const std::wstring sysCandidate = sysCacheDir + L"\\" + cacheFileName;
        if (GetFileAttributesW(sysCandidate.c_str()) != INVALID_FILE_ATTRIBUTES) {
            if (VerifyStrippedEbdtMirrorFile(sysCandidate)) {
                outStrippedPath = sysCandidate;
                return true;
            }
            if (deleteInvalid) DeleteFileW(sysCandidate.c_str());
        }
        const std::wstring userCandidate = userCacheDir + L"\\" + cacheFileName;
        if (GetFileAttributesW(userCandidate.c_str()) != INVALID_FILE_ATTRIBUTES) {
            if (VerifyStrippedEbdtMirrorFile(userCandidate)) {
                outStrippedPath = userCandidate;
                return true;
            }
            if (deleteInvalid) DeleteFileW(userCandidate.c_str());
        }
        return false;
    };

    if (!forceRebuild && tryFastHit(/*deleteInvalid=*/false)) {
        return true;
    }

    // Slow path: serialize cache mutations across Tray, CLI, and Service so concurrent rebuilds
    // never race, delete each other's outputs, or duplicate work for the same font!
    ScopedNamedMutex cacheLock(kMutexEbdtCacheName, 15000);
    if (!forceRebuild && tryFastHit(/*deleteInvalid=*/true)) {
        return true;
    }

    // Read source font read-only (never modifies C:\Windows\Fonts!) and strip EBDT/EBLC in memory
    std::ifstream ifs(srcFontPath, std::ios::binary);
    if (!ifs.is_open()) return false;
    std::vector<uint8_t> bytes(static_cast<size_t>(fileSize));
    if (!ifs.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(fileSize))) {
        return false;
    }
    ifs.close();

    bool transformed = false;
    if (hanjaBoostTier > 0u) {
        transformed = ApplyHanjaGlyfBoostToSfntBuffer(bytes, hanjaBoostTier, /*stripEbdt=*/true, /*stripGaspGridfit=*/true, nullptr);
    }
    if (!transformed) {
        if (!StripEbdtFromSfntBuffer(bytes)) {
            return false;
        }
    }
    // Append missing Saeot Symbol glyphs (Apple Logo U+F8FF, Apple Keyboard, Nintendo, Linux Tux)
    // to eligible TrueType / Variable / TTC mirrors so CIG browser renderers render them natively!
    if (IsFontPathEligibleForSaeotSymbols(srcFontPath)) {
        std::vector<uint8_t> augBytes = bytes;
        if (AugmentTrueTypeBufferWithSaeotSymbols(augBytes, nullptr) &&
            ValidateSfntBufferWithDirectWrite(augBytes)) {
            bytes.swap(augBytes);
        }
    }
    if (!ValidateSfntBufferWithDirectWrite(bytes)) {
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

bool EnsureUnhintedGaspFontCopy(
    const std::wstring& srcFontPath,
    std::wstring& outMirrorPath,
    bool forceRebuild,
    uint32_t hanjaBoostTier,
    bool stripGaspGridfit)
{
    if (!stripGaspGridfit && hanjaBoostTier == 0u) {
        return false;
    }

    uint64_t fileSize = 0;
    std::wstring cacheFileName;
    if (!BuildUnhintMirrorCacheFileName(srcFontPath, cacheFileName, &fileSize, hanjaBoostTier, stripGaspGridfit)) {
        return false;
    }

    // Fast header-only check: skip color emoji, OTF/CFF, and EBDT (handled by ebdt_cache)
    bool hasGlyf = false, hasCff = false, isColor = false, hasEbdt = false, hasGasp = false, gaspNeedsUnhint = false;
    if (!InspectFontFileGaspState(srcFontPath, hasGlyf, hasCff, isColor, hasEbdt, hasGasp, gaspNeedsUnhint)) {
        return false;
    }
    if (!hasGlyf || hasCff || isColor || hasEbdt) {
        return false;
    }
    if (hanjaBoostTier == 0u && (!hasGasp || !gaspNeedsUnhint)) {
        return false;
    }

    auto verifyFn = stripGaspGridfit ? &VerifyUnhintedGaspMirrorFile : &VerifyTrueTypeMirrorFile;
    const std::wstring sysCacheDir  = GetSaeotDataDir() + L"\\unhint_cache";
    const std::wstring userCacheDir = GetSaeotUserDataDir() + L"\\unhint_cache";

    auto tryFastUnhintHit = [&](bool deleteInvalid) -> bool {
        const std::wstring sysCandidate = sysCacheDir + L"\\" + cacheFileName;
        if (GetFileAttributesW(sysCandidate.c_str()) != INVALID_FILE_ATTRIBUTES) {
            if (verifyFn(sysCandidate)) {
                outMirrorPath = sysCandidate;
                return true;
            }
            if (deleteInvalid) DeleteFileW(sysCandidate.c_str());
        }
        const std::wstring userCandidate = userCacheDir + L"\\" + cacheFileName;
        if (GetFileAttributesW(userCandidate.c_str()) != INVALID_FILE_ATTRIBUTES) {
            if (verifyFn(userCandidate)) {
                outMirrorPath = userCandidate;
                return true;
            }
            if (deleteInvalid) DeleteFileW(userCandidate.c_str());
        }
        return false;
    };

    if (!forceRebuild && tryFastUnhintHit(/*deleteInvalid=*/false)) {
        return true;
    }

    ScopedNamedMutex cacheLock(kMutexEbdtCacheName, 15000);
    if (!forceRebuild && tryFastUnhintHit(/*deleteInvalid=*/true)) {
        return true;
    }

    std::ifstream ifs(srcFontPath, std::ios::binary);
    if (!ifs.is_open()) return false;
    std::vector<uint8_t> bytes(static_cast<size_t>(fileSize));
    if (!ifs.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(fileSize))) {
        return false;
    }
    ifs.close();

    bool transformed = false;
    if (hanjaBoostTier > 0u) {
        uint32_t boostedCount = 0u;
        transformed = ApplyHanjaGlyfBoostToSfntBuffer(bytes, hanjaBoostTier, /*stripEbdt=*/false, stripGaspGridfit, &boostedCount) && (boostedCount > 0u);
    }
    if (!transformed) {
        if (stripGaspGridfit && hasGasp && gaspNeedsUnhint) {
            transformed = StripGaspGridfitFromSfntBuffer(bytes);
        }
    }
    if (!transformed) {
        return false;
    }
    // Append missing Saeot Symbol glyphs (Apple Logo U+F8FF, Apple Keyboard, Nintendo, Linux Tux)
    // to eligible TrueType / Variable / TTC mirrors so CIG browser renderers render them natively!
    if (IsFontPathEligibleForSaeotSymbols(srcFontPath)) {
        std::vector<uint8_t> augBytes = bytes;
        if (AugmentTrueTypeBufferWithSaeotSymbols(augBytes, nullptr) &&
            ValidateSfntBufferWithDirectWrite(augBytes)) {
            bytes.swap(augBytes);
        }
    }
    if (!ValidateSfntBufferWithDirectWrite(bytes)) {
        return false;
    }

    if (TryWriteFontMirrorAtomic(sysCacheDir, cacheFileName, bytes, outMirrorPath, verifyFn, forceRebuild)) {
        return true;
    }
    if (_wcsicmp(userCacheDir.c_str(), sysCacheDir.c_str()) != 0 &&
        TryWriteFontMirrorAtomic(userCacheDir, cacheFileName, bytes, outMirrorPath, verifyFn, forceRebuild)) {
        return true;
    }
    return false;
}

void ClearUnhintedGaspCache() {
    ScopedNamedMutex cacheLock(kMutexEbdtCacheName, 15000);
    const std::wstring sysCacheDir  = GetSaeotDataDir() + L"\\unhint_cache";
    const std::wstring userCacheDir = GetSaeotUserDataDir() + L"\\unhint_cache";
    DeleteFilesInDirectoryBestEffort(sysCacheDir);
    if (_wcsicmp(userCacheDir.c_str(), sysCacheDir.c_str()) != 0) {
        DeleteFilesInDirectoryBestEffort(userCacheDir);
    }
}

void ClearEbdtMirrorCache() {
    ScopedNamedMutex cacheLock(kMutexEbdtCacheName, 15000);
    const std::wstring sysCacheDir  = GetSaeotDataDir() + L"\\ebdt_cache";
    const std::wstring userCacheDir = GetSaeotUserDataDir() + L"\\ebdt_cache";
    DeleteFilesInDirectoryBestEffort(sysCacheDir);
    if (_wcsicmp(userCacheDir.c_str(), sysCacheDir.c_str()) != 0) {
        DeleteFilesInDirectoryBestEffort(userCacheDir);
    }
}

EbdtMirrorSummary RebuildSystemEbdtCache(uint32_t hanjaBoostTier) {
    ScopedNamedMutex cacheLock(kMutexEbdtCacheName, 30000);
    ClearUnhintedGaspCache();
    EbdtMirrorSummary summary{};
    summary.fonts = EnumerateSystemEbdtFonts();
    summary.totalFonts = summary.fonts.size();

    // Compute active expected mirror filenames so orphaned stale files can be pruned safely
    std::vector<std::wstring> activeNames;
    activeNames.reserve(summary.fonts.size());
    for (const auto& f : summary.fonts) {
        std::wstring fname;
        if (BuildEbdtMirrorCacheFileName(f.fullPath, fname, nullptr, hanjaBoostTier)) {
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
        if (EnsureEbdtStrippedFontCopy(f.fullPath, mPath, /*forceRebuild=*/true, hanjaBoostTier) && !mPath.empty()) {
            f.mirrorPath   = mPath;
            f.mirrorCached = (GetFileAttributesW(mPath.c_str()) != INVALID_FILE_ATTRIBUTES);
            f.mirrorValid  = f.mirrorCached && VerifyStrippedEbdtMirrorFile(mPath);
            if (f.mirrorCached) ++summary.cachedCount;
            if (f.mirrorValid)  ++summary.validCount;
        }
    }
    return summary;
}

EbdtMirrorSummary InspectSystemEbdtMirrorStatus(bool ensureCached, uint32_t hanjaBoostTier) {
    ScopedNamedMutex cacheLock;
    if (ensureCached) {
        cacheLock.Acquire(kMutexEbdtCacheName, 30000);
    }
    EbdtMirrorSummary summary{};
    summary.fonts = EnumerateSystemEbdtFonts();
    summary.totalFonts = summary.fonts.size();

    for (auto& f : summary.fonts) {
        std::wstring mPath;
        bool hasMirror = ensureCached
            ? EnsureEbdtStrippedFontCopy(f.fullPath, mPath, false, hanjaBoostTier)
            : FindExistingEbdtMirrorPath(f.fullPath, mPath, hanjaBoostTier);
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

size_t WarmupSystemEbdtCache(uint32_t hanjaBoostTier) {
    return InspectSystemEbdtMirrorStatus(true, hanjaBoostTier).validCount;
}

} // namespace saeot
