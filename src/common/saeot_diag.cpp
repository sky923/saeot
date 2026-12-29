#include "saeot_diag.h"
#include "saeot_config.h"
#include "saeot_i18n.h"
#include "saeot_process_probe.h"
#include "saeot_safety.h"

#include <aclapi.h>
#include <sddl.h>
#include <shlobj.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <fstream>
#include <mutex>
#include <unordered_set>

namespace saeot {

namespace {

constexpr uint64_t kMaxDiagLogBytes = 4ULL * 1024ULL * 1024ULL; // 4 MB rotation cap
constexpr size_t   kMaxDedupEntries = 256;

std::mutex g_diagWriteMutex;
std::mutex g_dedupMutex;
std::unordered_set<uint64_t> g_dedupKeys;

// Avoids implicit PE .tls — plain function-local mutex/cache safe under DLL load.
std::mutex g_selfInfoMutex;
bool g_selfInfoReady = false;
DiagProcessInfo g_selfInfo{};

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
    return out;
}

void AppendJsonEscaped(std::string& dst, const std::string& utf8) {
    dst.push_back('"');
    for (unsigned char c : utf8) {
        switch (c) {
            case '"':  dst += "\\\""; break;
            case '\\': dst += "\\\\"; break;
            case '\b': dst += "\\b";  break;
            case '\f': dst += "\\f";  break;
            case '\n': dst += "\\n";  break;
            case '\r': dst += "\\r";  break;
            case '\t': dst += "\\t";  break;
            default:
                if (c < 0x20u) {
                    char buf[8]{};
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                    dst += buf;
                } else {
                    dst.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    dst.push_back('"');
}

void AppendJsonEscapedW(std::string& dst, const std::wstring& w) {
    AppendJsonEscaped(dst, WideToUtf8(w));
}

void AppendJsonEscapedW(std::string& dst, const wchar_t* w) {
    if (!w) {
        dst += "\"\"";
        return;
    }
    AppendJsonEscaped(dst, WideToUtf8(std::wstring(w)));
}

const char* LevelToAscii(DiagLevel lvl) noexcept {
    switch (lvl) {
        case DiagLevel::Attempt: return "ATTEMPT";
        case DiagLevel::Info:    return "INFO";
        case DiagLevel::Warn:    return "WARN";
        case DiagLevel::Error:   return "ERROR";
        case DiagLevel::Fault:   return "FAULT";
        default:                 return "INFO";
    }
}

uint64_t Fnv1a64(const void* data, size_t len, uint64_t seed = 14695981039346656037ULL) noexcept {
    const auto* p = static_cast<const uint8_t*>(data);
    uint64_t h = seed;
    for (size_t i = 0; i < len; ++i) {
        h ^= static_cast<uint64_t>(p[i]);
        h *= 1099511628211ULL;
    }
    return h;
}

uint64_t ComputeDedupKey(const DiagEvent& ev) {
    uint64_t h = 14695981039346656037ULL;
    LONG lvl = static_cast<LONG>(ev.level);
    h = Fnv1a64(&lvl, sizeof(lvl), h);
    if (ev.category) h = Fnv1a64(ev.category, wcslen(ev.category) * sizeof(wchar_t), h);
    if (ev.event)    h = Fnv1a64(ev.event,    wcslen(ev.event)    * sizeof(wchar_t), h);
    if (ev.site)     h = Fnv1a64(ev.site,     wcslen(ev.site)     * sizeof(wchar_t), h);
    if (!ev.detail.empty()) {
        // Cap detail hash prefix so minor numeric jitter doesn't defeat dedup
        size_t n = std::min<size_t>(ev.detail.size(), 96u);
        h = Fnv1a64(ev.detail.data(), n * sizeof(wchar_t), h);
    }
    if (ev.target && ev.target->pid != 0) {
        h = Fnv1a64(&ev.target->pid, sizeof(ev.target->pid), h);
    }
    return h;
}

std::string FormatModulesSummary(uint32_t flags) {
    if (flags == 0) return {};
    std::string out;
    auto add = [&](uint32_t bit, const char* name) {
        if ((flags & bit) != 0) {
            if (!out.empty()) out.push_back(',');
            out += name;
        }
    };
    add(kFontModDirectWrite,      "dwrite");
    add(kFontModDirect2D,         "d2d");
    add(kFontModGdiPlus,          "gdi+");
    add(kFontModQt,               "qt");
    add(kFontModChromiumSkia,     "chromium");
    add(kFontModWpf,              "wpf");
    add(kFontModJava,             "java");
    add(kFontModExternalFreeType, "freetype");
    add(kFontModToolkitOther,     "toolkit");
    return out;
}

std::string FormatConfigSnapshot(SharedControlHandle* sh) {
    if (!sh || !sh->IsValid()) return {};
    const SaeotConfig& c = sh->Get()->config;
    char buf[128]{};
    std::snprintf(buf, sizeof(buf), "mode=%u,hint=%u,ebdt=%u,emoji=%u,tb=%u,gdi=%u,dw=%u",
        c.renderMode, c.hintingMode, c.ignoreEmbeddedBitmaps,
        c.enableColorEmoji, c.enableTitlebarEmoji, c.hookGdi, c.hookDirectWrite);
    return buf;
}

bool TryAppendLineWithRotation(
    const std::wstring& dirPath,
    const std::wstring& filePath,
    const std::wstring& prevPath,
    const std::string& line)
{
    CreateDirectoryW(dirPath.c_str(), nullptr);

    // Rotate if active log exceeds cap
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (GetFileAttributesExW(filePath.c_str(), GetFileExInfoStandard, &fad)) {
        ULARGE_INTEGER sz{};
        sz.LowPart  = fad.nFileSizeLow;
        sz.HighPart = fad.nFileSizeHigh;
        if (sz.QuadPart >= kMaxDiagLogBytes && !prevPath.empty()) {
            MoveFileExW(filePath.c_str(), prevPath.c_str(), MOVEFILE_REPLACE_EXISTING);
        }
    }

    HANDLE hFile = CreateFileW(
        filePath.c_str(),
        FILE_APPEND_DATA,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        return false;
    }

    DWORD written = 0;
    BOOL ok = WriteFile(hFile, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
    CloseHandle(hFile);
    return ok != FALSE && written == static_cast<DWORD>(line.size());
}

std::wstring GetUserFallbackLogsDir() {
    // Use SHGetFolderPathW instead of SHGetKnownFolderPath + CoTaskMemFree so saeot_hook*.dll
    // has ZERO static import dependency on ole32.dll (avoids pulling COM into minimal/C2R targets).
    std::wstring base;
    wchar_t pathBuf[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, pathBuf)) && pathBuf[0] != L'\0') {
        base = pathBuf;
    } else {
        wchar_t envBuf[MAX_PATH]{};
        DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", envBuf, MAX_PATH);
        if (n > 0 && n < MAX_PATH) base = envBuf;
    }
    if (base.empty()) return {};
    return base + L"\\" + kDataDirSubpath + L"\\logs";
}

bool AppendToPrimaryOrFallback(
    const wchar_t* fileName,
    const wchar_t* prevName,
    const std::string& line)
{
    std::wstring primaryDir = GetSaeotDiagLogDir();
    if (TryAppendLineWithRotation(primaryDir, primaryDir + L"\\" + fileName, primaryDir + L"\\" + prevName, line)) {
        return true;
    }
    std::wstring fbDir = GetUserFallbackLogsDir();
    if (!fbDir.empty()) {
        size_t parentSlash = fbDir.find_last_of(L"\\/");
        if (parentSlash != std::wstring::npos) {
            CreateDirectoryW(fbDir.substr(0, parentSlash).c_str(), nullptr);
        }
        return TryAppendLineWithRotation(fbDir, fbDir + L"\\" + fileName, fbDir + L"\\" + prevName, line);
    }
    return false;
}

bool ParseHexU32(const std::wstring& hexStr, DWORD& outVal) {
    if (hexStr.empty()) return false;
    wchar_t* endPtr = nullptr;
    unsigned long v = wcstoul(hexStr.c_str(), &endPtr, 16);
    if (endPtr == hexStr.c_str()) return false;
    outVal = static_cast<DWORD>(v);
    return true;
}

std::wstring FormatWin32SystemMessage(DWORD code, const std::wstring& langCode) {
    if (code == 0) return {};
    wchar_t* buf = nullptr;
    DWORD langId = MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US);
    if (langCode == L"ko") {
        langId = MAKELANGID(LANG_KOREAN, SUBLANG_DEFAULT);
    } else if (langCode == L"ja") {
        langId = MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT);
    } else if (langCode == L"zh-tw" || langCode == L"zh-hk" || langCode == L"zh-mo" ||
               langCode.rfind(L"zh-hant", 0) == 0) {
        langId = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_TRADITIONAL);
    } else if (langCode == L"zh-cn" || langCode == L"zh" || langCode.rfind(L"zh-", 0) == 0) {
        langId = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED);
    }
    DWORD len = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, code, langId, reinterpret_cast<LPWSTR>(&buf), 0, nullptr);
    if (len == 0 || !buf) {
        len = FormatMessageW(
            FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
            nullptr, code, 0, reinterpret_cast<LPWSTR>(&buf), 0, nullptr);
    }
    std::wstring out;
    if (len > 0 && buf) {
        out.assign(buf, len);
        while (!out.empty() && (out.back() == L'\r' || out.back() == L'\n' || out.back() == L' ')) {
            out.pop_back();
        }
    }
    if (buf) LocalFree(buf);
    return out;
}

// Lightweight JSON string/number extractor for our own well-formed JSONL lines.
bool ExtractJsonStringField(const std::string& line, const char* key, std::string& outVal) {
    std::string pattern = std::string("\"") + key + "\":\"";
    size_t pos = line.find(pattern);
    if (pos == std::string::npos) return false;
    pos += pattern.size();
    std::string res;
    res.reserve(64);
    for (size_t i = pos; i < line.size(); ++i) {
        char c = line[i];
        if (c == '"') {
            outVal = std::move(res);
            return true;
        }
        if (c == '\\' && i + 1 < line.size()) {
            char nxt = line[++i];
            switch (nxt) {
                case '"':  res.push_back('"');  break;
                case '\\': res.push_back('\\'); break;
                case 'n':  res.push_back('\n'); break;
                case 'r':  res.push_back('\r'); break;
                case 't':  res.push_back('\t'); break;
                default:   res.push_back(nxt);  break;
            }
        } else {
            res.push_back(c);
        }
    }
    return false;
}

bool ExtractJsonUintField(const std::string& line, const char* key, DWORD& outVal) {
    std::string pattern = std::string("\"") + key + "\":";
    size_t pos = line.find(pattern);
    if (pos == std::string::npos) return false;
    pos += pattern.size();
    if (pos >= line.size()) return false;
    unsigned long val = 0;
    bool any = false;
    while (pos < line.size() && line[pos] >= '0' && line[pos] <= '9') {
        val = val * 10u + static_cast<unsigned long>(line[pos] - '0');
        any = true;
        ++pos;
    }
    if (!any) return false;
    outVal = static_cast<DWORD>(val);
    return true;
}

void ScanLogFileForFailures(
    const std::wstring& path,
    std::vector<DiagFailureRecord>& accum,
    size_t& totalCount)
{
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) return;

    // Seek to at most the last 512 KB for fast UI responsiveness even on big logs
    ifs.seekg(0, std::ios::end);
    std::streamoff fileLen = ifs.tellg();
    constexpr std::streamoff kMaxTailScan = 512 * 1024;
    if (fileLen > kMaxTailScan) {
        ifs.seekg(fileLen - kMaxTailScan, std::ios::beg);
        std::string discard;
        std::getline(ifs, discard); // Align to next full line
    } else {
        ifs.seekg(0, std::ios::beg);
    }

    std::string line;
    while (std::getline(ifs, line)) {
        if (line.empty() || line[0] != '{') continue;
        std::string lvl;
        if (!ExtractJsonStringField(line, "level", lvl)) continue;
        if (lvl != "WARN" && lvl != "ERROR" && lvl != "FAULT") continue;

        ++totalCount;
        DiagFailureRecord rec{};
        rec.level = Utf8ToWide(lvl);
        std::string tmp;
        if (ExtractJsonStringField(line, "ts", tmp))       rec.ts = Utf8ToWide(tmp);
        if (ExtractJsonStringField(line, "category", tmp)) rec.category = Utf8ToWide(tmp);
        if (ExtractJsonStringField(line, "event", tmp))    rec.event = Utf8ToWide(tmp);
        if (ExtractJsonStringField(line, "proc", tmp))     rec.proc = Utf8ToWide(tmp);
        if (ExtractJsonStringField(line, "path", tmp))     rec.path = Utf8ToWide(tmp);
        if (ExtractJsonStringField(line, "arch", tmp))     rec.arch = Utf8ToWide(tmp);
        if (ExtractJsonStringField(line, "hresult", tmp))  rec.hresultHex = Utf8ToWide(tmp);
        if (ExtractJsonStringField(line, "ex", tmp))       rec.exceptionHex = Utf8ToWide(tmp);
        if (ExtractJsonStringField(line, "site", tmp))     rec.site = Utf8ToWide(tmp);
        if (ExtractJsonStringField(line, "detail", tmp))   rec.detail = Utf8ToWide(tmp);
        ExtractJsonUintField(line, "pid", rec.pid);
        ExtractJsonUintField(line, "win32", rec.win32Error);

        accum.push_back(std::move(rec));
    }
}

uint64_t FileChangeSig(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) {
        return 0;
    }
    uint64_t sz = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
    uint64_t wt = (static_cast<uint64_t>(fad.ftLastWriteTime.dwHighDateTime) << 32) | fad.ftLastWriteTime.dwLowDateTime;
    return sz ^ (wt * 0x9E3779B97F4A7C15ULL);
}

bool IsCurrentProcessSandboxedSimple() {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return false;
    DWORD isAppContainer = 0;
    DWORD retLen = 0;
    bool res = false;
    if (GetTokenInformation(tok, TokenIsAppContainer, &isAppContainer, sizeof(isAppContainer), &retLen) && isAppContainer != 0) {
        res = true;
    }
    CloseHandle(tok);
    return res;
}

} // namespace

const wchar_t* GetCurrentBuildArchName() noexcept {
#if defined(_M_ARM64) || defined(__aarch64__)
    return L"arm64";
#elif defined(_WIN64)
    return L"x64";
#else
    return L"x86";
#endif
}

std::wstring GetSaeotDiagLogDir() {
    return GetSaeotDataDir() + L"\\logs";
}

std::wstring GetSaeotDiagLogPath() {
    return GetSaeotDiagLogDir() + L"\\saeot_diag.jsonl";
}

std::wstring GetSaeotErrorLogPath() {
    return GetSaeotDiagLogDir() + L"\\saeot_errors.jsonl";
}

std::wstring GetSaeotUserFallbackDiagLogPath() {
    std::wstring dir = GetUserFallbackLogsDir();
    return dir.empty() ? L"" : (dir + L"\\saeot_diag.jsonl");
}

std::wstring GetSaeotUserFallbackErrorLogPath() {
    std::wstring dir = GetUserFallbackLogsDir();
    return dir.empty() ? L"" : (dir + L"\\saeot_errors.jsonl");
}

bool EnsureDiagLogDirectoryAcl() {
    std::wstring dataDir = GetSaeotDataDir();
    CreateDirectoryW(dataDir.c_str(), nullptr);
    std::wstring logDir = GetSaeotDiagLogDir();
    CreateDirectoryW(logDir.c_str(), nullptr);

    // Grant Users (S-1-5-32-545), ALL APPLICATION PACKAGES (S-1-15-2-1), and
    // ALL RESTRICTED APPLICATION PACKAGES (S-1-15-2-2) Modify/Write access to logs dir
    // so non-elevated and sandboxed hooked apps can append to the unified JSONL log.
    const wchar_t* sidStrings[] = {
        L"S-1-5-32-545",
        L"S-1-15-2-1",
        L"S-1-15-2-2",
    };

    PACL oldDacl = nullptr;
    PSECURITY_DESCRIPTOR pSD = nullptr;
    DWORD rc = GetNamedSecurityInfoW(
        logDir.c_str(),
        SE_FILE_OBJECT,
        DACL_SECURITY_INFORMATION,
        nullptr, nullptr, &oldDacl, nullptr, &pSD);
    if (rc != ERROR_SUCCESS) {
        return false;
    }

    PSID sids[3]{};
    EXPLICIT_ACCESSW eas[3]{};
    ULONG count = 0;
    for (int i = 0; i < 3; ++i) {
        if (ConvertStringSidToSidW(sidStrings[i], &sids[i]) && sids[i]) {
            eas[count].grfAccessPermissions = FILE_GENERIC_READ | FILE_GENERIC_WRITE | FILE_GENERIC_EXECUTE | DELETE;
            eas[count].grfAccessMode        = GRANT_ACCESS;
            eas[count].grfInheritance       = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
            eas[count].Trustee.TrusteeForm  = TRUSTEE_IS_SID;
            eas[count].Trustee.TrusteeType  = TRUSTEE_IS_WELL_KNOWN_GROUP;
            eas[count].Trustee.ptstrName    = reinterpret_cast<LPWSTR>(sids[i]);
            ++count;
        }
    }

    PACL newDacl = nullptr;
    bool ok = false;
    if (count > 0 && SetEntriesInAclW(count, eas, oldDacl, &newDacl) == ERROR_SUCCESS && newDacl) {
        ok = (SetNamedSecurityInfoW(
            const_cast<LPWSTR>(logDir.c_str()),
            SE_FILE_OBJECT,
            DACL_SECURITY_INFORMATION,
            nullptr, nullptr, newDacl, nullptr) == ERROR_SUCCESS);
        LocalFree(newDacl);
    }

    for (PSID s : sids) {
        if (s) LocalFree(s);
    }
    if (pSD) LocalFree(pSD);
    return ok;
}

const DiagProcessInfo& GetCurrentProcessDiagInfo() {
    std::lock_guard<std::mutex> lock(g_selfInfoMutex);
    if (!g_selfInfoReady) {
        g_selfInfo.pid = GetCurrentProcessId();
        wchar_t pathBuf[MAX_PATH * 2]{};
        DWORD len = GetModuleFileNameW(nullptr, pathBuf, _countof(pathBuf));
        if (len > 0) {
            g_selfInfo.path.assign(pathBuf, len);
            size_t slash = g_selfInfo.path.find_last_of(L"\\/");
            g_selfInfo.proc = (slash != std::wstring::npos) ? g_selfInfo.path.substr(slash + 1) : g_selfInfo.path;
        } else {
            g_selfInfo.proc = L"unknown";
        }
        g_selfInfo.arch = GetCurrentBuildArchName();
        PeExecInfo pe{};
        if (!g_selfInfo.path.empty() && QueryExecutablePeInfo(g_selfInfo.path, pe)) {
            if (pe.IsGuiSubsystem())      g_selfInfo.subsystem = L"GUI";
            else if (pe.IsConsoleSubsystem()) g_selfInfo.subsystem = L"CUI";
            else                          g_selfInfo.subsystem = L"OTHER";
        } else {
            g_selfInfo.subsystem = L"UNKNOWN";
        }
        g_selfInfo.sandboxed = IsCurrentProcessSandboxedSimple() ? 1 : 0;
        g_selfInfo.cig = 0;
        g_selfInfoReady = true;
    }
    return g_selfInfo;
}

bool LogDiagEvent(const DiagEvent& ev, SharedControlHandle* optShared) {
    // Open shared memory opportunistically to check trace-log preference and report failures
    SharedControlHandle localShared;
    SharedControlHandle* sh = optShared;
    const bool isFailure = ev.countsAsFailure || (ev.level >= DiagLevel::Warn);
    if (!sh) {
        if (localShared.OpenExisting(!isFailure)) {
            sh = &localShared;
        }
    }

    // By default, full attempt/info trace logging (saeot_diag.jsonl) is OFF; only error logs
    // (saeot_errors.jsonl) are recorded unless the user explicitly enables trace logging in Settings.
    const bool traceEnabled = (sh && sh->IsValid()) ? sh->IsTraceLogEnabled() : false;
    if (!isFailure && !traceEnabled) {
        return false;
    }

    const DiagProcessInfo& pinfo = (ev.target && ev.target->pid != 0)
        ? *ev.target
        : GetCurrentProcessDiagInfo();

    LONG seq = (sh && sh->IsValid() && !sh->IsReadOnly()) ? sh->NextDiagSequence() : 0;

    SYSTEMTIME st{};
    GetLocalTime(&st);
    char tsBuf[40]{};
    std::snprintf(tsBuf, sizeof(tsBuf), "%04u-%02u-%02uT%02u:%02u:%02u.%03u",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);

    char hrBuf[16]{};
    std::snprintf(hrBuf, sizeof(hrBuf), "0x%08X", static_cast<unsigned int>(ev.hresult));
    char exBuf[16]{};
    std::snprintf(exBuf, sizeof(exBuf), "0x%08X", static_cast<unsigned int>(ev.exceptionCode));

    std::string line;
    line.reserve(512);
    line += "{\"ts\":\"";
    line += tsBuf;
    line += "\",\"seq\":";
    line += std::to_string(seq);
    line += ",\"level\":\"";
    line += LevelToAscii(ev.level);
    line += "\",\"category\":";
    AppendJsonEscapedW(line, ev.category ? ev.category : L"CORE");
    line += ",\"event\":";
    AppendJsonEscapedW(line, ev.event ? ev.event : L"event");
    line += ",\"pid\":";
    line += std::to_string(pinfo.pid);
    line += ",\"proc\":";
    AppendJsonEscapedW(line, pinfo.proc);
    line += ",\"path\":";
    AppendJsonEscapedW(line, pinfo.path);
    line += ",\"arch\":";
    AppendJsonEscapedW(line, pinfo.arch.empty() ? std::wstring(GetCurrentBuildArchName()) : pinfo.arch);
    if (!pinfo.subsystem.empty()) {
        line += ",\"subsystem\":";
        AppendJsonEscapedW(line, pinfo.subsystem);
    }
    if (pinfo.sandboxed >= 0) {
        line += ",\"sandbox\":";
        line += (pinfo.sandboxed ? "1" : "0");
    }
    if (pinfo.cig >= 0) {
        line += ",\"cig\":";
        line += (pinfo.cig ? "1" : "0");
    }
    if (pinfo.modules != 0) {
        line += ",\"modules\":";
        AppendJsonEscaped(line, FormatModulesSummary(pinfo.modules));
    }
    line += ",\"win32\":";
    line += std::to_string(ev.win32Error);
    if (ev.hresult != 0) {
        line += ",\"hresult\":\"";
        line += hrBuf;
        line += "\"";
    }
    if (ev.exceptionCode != 0) {
        line += ",\"ex\":\"";
        line += exBuf;
        line += "\"";
    }
    if (ev.site && ev.site[0] != L'\0') {
        line += ",\"site\":";
        AppendJsonEscapedW(line, ev.site);
    }
    line += ",\"detail\":";
    AppendJsonEscapedW(line, ev.detail);

    std::string cfgSnap = FormatConfigSnapshot(sh);
    if (!cfgSnap.empty()) {
        line += ",\"cfg\":";
        AppendJsonEscaped(line, cfgSnap);
    }
    line += "}\n";

    bool written = false;
    {
        std::lock_guard<std::mutex> lock(g_diagWriteMutex);
        // 1. Append to full chronological trace log (saeot_diag.jsonl) ONLY when explicitly enabled
        if (traceEnabled) {
            written = AppendToPrimaryOrFallback(L"saeot_diag.jsonl", L"saeot_diag.prev.jsonl", line);
        }
        // 2. Always write problems (WARN / ERROR / FAULT) to the dedicated error log (saeot_errors.jsonl)
        if (isFailure) {
            bool errWritten = AppendToPrimaryOrFallback(L"saeot_errors.jsonl", L"saeot_errors.prev.jsonl", line);
            written = written || errWritten;
        }
    }

    if (isFailure && sh && sh->IsValid() && !sh->IsReadOnly()) {
        LONG errCode = static_cast<LONG>(
            ev.exceptionCode != 0 ? ev.exceptionCode :
            (ev.hresult != 0 ? static_cast<DWORD>(ev.hresult) : ev.win32Error));
        std::wstring summary = ev.detail;
        if (summary.empty() && ev.site && ev.site[0] != L'\0') {
            summary = ev.site;
        }
        sh->ReportDiagFailure(
            pinfo.pid,
            static_cast<LONG>(ev.level),
            errCode,
            pinfo.proc.c_str(),
            ev.event ? ev.event : L"unknown",
            summary.c_str());
    }

    return written;
}

bool LogDiagEventOnce(const DiagEvent& ev, SharedControlHandle* optShared) {
    uint64_t key = ComputeDedupKey(ev);
    {
        std::lock_guard<std::mutex> lock(g_dedupMutex);
        if (g_dedupKeys.find(key) != g_dedupKeys.end()) {
            return false;
        }
        if (g_dedupKeys.size() >= kMaxDedupEntries) {
            // Bounded cap prevents unbounded memory growth in long-running processes
            return false;
        }
        g_dedupKeys.insert(key);
    }
    return LogDiagEvent(ev, optShared);
}

bool LogRenderAttempt(
    const wchar_t* category,
    const wchar_t* event,
    const wchar_t* site,
    const std::wstring& detail,
    const DiagProcessInfo* target,
    SharedControlHandle* optShared)
{
    DiagEvent ev{};
    ev.level           = DiagLevel::Attempt;
    ev.category        = category;
    ev.event           = event;
    ev.site            = site;
    ev.detail          = detail;
    ev.countsAsFailure = false;
    ev.target          = target;
    return LogDiagEvent(ev, optShared);
}

bool LogRenderFailure(
    DiagLevel level,
    const wchar_t* category,
    const wchar_t* event,
    const wchar_t* site,
    const std::wstring& detail,
    DWORD win32Error,
    HRESULT hr,
    DWORD exceptionCode,
    const DiagProcessInfo* target,
    SharedControlHandle* optShared,
    bool deduplicate)
{
    DiagEvent ev{};
    ev.level           = level;
    ev.category        = category;
    ev.event           = event;
    ev.site            = site;
    ev.detail          = detail;
    ev.win32Error      = win32Error;
    ev.hresult         = hr;
    ev.exceptionCode   = exceptionCode;
    ev.countsAsFailure = (level >= DiagLevel::Warn);
    ev.target          = target;
    return deduplicate ? LogDiagEventOnce(ev, optShared) : LogDiagEvent(ev, optShared);
}

size_t ReadRecentDiagFailures(
    size_t maxEntries,
    std::vector<DiagFailureRecord>& outRecords,
    size_t* outTotalFailures)
{
    outRecords.clear();
    std::vector<DiagFailureRecord> all;
    size_t totalCount = 0;

    std::wstring primaryErr = GetSaeotErrorLogPath();
    std::wstring fallbackErr = GetSaeotUserFallbackErrorLogPath();
    const bool hasPrimaryErr  = (GetFileAttributesW(primaryErr.c_str()) != INVALID_FILE_ATTRIBUTES);
    const bool hasFallbackErr = (!fallbackErr.empty() && GetFileAttributesW(fallbackErr.c_str()) != INVALID_FILE_ATTRIBUTES);

    if (hasPrimaryErr || hasFallbackErr) {
        if (hasPrimaryErr) {
            ScanLogFileForFailures(primaryErr, all, totalCount);
        }
        if (hasFallbackErr && _wcsicmp(fallbackErr.c_str(), primaryErr.c_str()) != 0) {
            ScanLogFileForFailures(fallbackErr, all, totalCount);
        }
    } else {
        // Backwards-compatible fallback if only legacy saeot_diag.jsonl exists
        std::wstring primary = GetSaeotDiagLogPath();
        std::wstring fallback = GetSaeotUserFallbackDiagLogPath();
        ScanLogFileForFailures(primary, all, totalCount);
        if (!fallback.empty() && _wcsicmp(fallback.c_str(), primary.c_str()) != 0) {
            ScanLogFileForFailures(fallback, all, totalCount);
        }
    }

    // Reverse file order first so entries logged within the exact same millisecond stay newest-first!
    std::reverse(all.begin(), all.end());
    // Sort newest first by ISO-8601 timestamp string
    std::stable_sort(all.begin(), all.end(), [](const DiagFailureRecord& a, const DiagFailureRecord& b) {
        return a.ts > b.ts;
    });

    if (all.size() > maxEntries) {
        all.resize(maxEntries);
    }
    outRecords = std::move(all);
    if (outTotalFailures) *outTotalFailures = totalCount;
    return outRecords.size();
}

uint64_t GetDiagLogsChangeSignature() {
    uint64_t sig = FileChangeSig(GetSaeotErrorLogPath());
    std::wstring fbErr = GetSaeotUserFallbackErrorLogPath();
    if (!fbErr.empty()) {
        sig ^= (FileChangeSig(fbErr) * 0x517CC1B727220A95ULL);
    }
    return sig;
}

bool ClearDiagLogs() {
    std::lock_guard<std::mutex> lock(g_diagWriteMutex);
    ResetDiagDedupCache();
    bool ok = true;
    auto delIfExists = [&](const std::wstring& p) {
        if (!p.empty() && GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) {
            if (!DeleteFileW(p.c_str())) {
                // If another process holds an open handle, truncate in-place instead
                HANDLE hf = CreateFileW(p.c_str(), GENERIC_WRITE,
                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    nullptr, TRUNCATE_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (hf != INVALID_HANDLE_VALUE) {
                    CloseHandle(hf);
                } else {
                    ok = false;
                }
            }
        }
    };
    std::wstring dir = GetSaeotDiagLogDir();
    delIfExists(dir + L"\\saeot_errors.jsonl");
    delIfExists(dir + L"\\saeot_errors.prev.jsonl");
    delIfExists(dir + L"\\saeot_diag.jsonl");
    delIfExists(dir + L"\\saeot_diag.prev.jsonl");
    std::wstring fbDir = GetUserFallbackLogsDir();
    if (!fbDir.empty()) {
        delIfExists(fbDir + L"\\saeot_errors.jsonl");
        delIfExists(fbDir + L"\\saeot_errors.prev.jsonl");
        delIfExists(fbDir + L"\\saeot_diag.jsonl");
        delIfExists(fbDir + L"\\saeot_diag.prev.jsonl");
    }
    return ok;
}

void ResetDiagDedupCache() {
    std::lock_guard<std::mutex> lock(g_dedupMutex);
    g_dedupKeys.clear();
}

DiagUserExplanation ExplainDiagFailureForUser(const DiagFailureRecord& rec, bool ko) {
    return ExplainDiagFailureForUser(rec, ko ? std::wstring(L"ko") : std::wstring(L"en"));
}

DiagUserExplanation ExplainDiagFailureForUser(const DiagFailureRecord& rec, const std::wstring& langCode) {
    auto L5 = [&](const wchar_t* ko, const wchar_t* en, const wchar_t* ja, const wchar_t* zhCn, const wchar_t* zhTw) -> const wchar_t* {
        return i18n::Pick5(langCode, ko, en, ja, zhCn, zhTw);
    };
    DiagUserExplanation out{};

    // 1. Decode OS error codes (SEH exception -> HRESULT -> Win32) in plain language
    DWORD exCode = 0;
    DWORD hrCode = 0;
    const bool hasEx = ParseHexU32(rec.exceptionHex, exCode) && exCode != 0;
    const bool hasHr = ParseHexU32(rec.hresultHex, hrCode) && hrCode != 0;
    const bool hasW32 = (rec.win32Error != 0);

    std::wstring codeParts;
    auto appendCodeExplain = [&](const std::wstring& label, const std::wstring& desc) {
        if (out.codeLabel.empty()) {
            out.codeLabel = label;
        } else {
            out.codeLabel += L" / " + label;
        }
        if (!codeParts.empty()) codeParts += L"\r\n";
        codeParts += L"• " + label + L": " + desc;
    };

    if (hasEx) {
        std::wstring sym;
        std::wstring desc;
        switch (exCode) {
            case EXCEPTION_ACCESS_VIOLATION:
                sym = L"ACCESS_VIOLATION";
                desc = L5(
                    L"유효하지 않거나 이미 해제된 메모리 주소에 접근하려 했습니다. 새옷의 안전장치(SEH 서킷 브레이커)가 앱 강제 종료를 막고 해당 앱을 Windows 기본 폰트로 즉시 전환했습니다.",
                    L"Attempted to read or write an invalid/freed memory address. saeot's SEH circuit breaker caught the fault to prevent a crash and switched this app back to Windows native fonts.",
                    L"無効または解放済みのメモリアドレスへのアクセスが発生しました。saeot の安全装置（SEH サーキットブレーカー）がアプリの強制終了を防ぎ、このアプリを直ちに Windows 標準フォントへ切り替えました。",
                    L"尝试访问无效或已释放的内存地址。saeot 的 SEH 熔断器已拦截异常以防止应用崩溃，并立即将该应用切换回 Windows 原生字体。",
                    L"嘗試存取無效或已釋放的記憶體位址。saeot 的 SEH 熔斷機制已攔截例外狀況以防止程式當機，並立即將此應用程式切換回 Windows 預設字型。");
                break;
            case EXCEPTION_STACK_OVERFLOW:
                sym = L"STACK_OVERFLOW";
                desc = L5(
                    L"앱 스레드의 스택 공간이 부족해졌습니다. 일부 앱은 매우 작은 스레드 스택을 사용해 렌더링 훅 호출 시 스택이 넘칠 수 있습니다.",
                    L"The application thread ran out of stack space. Some apps allocate small thread stacks that can overflow during font hook processing.",
                    L"アプリのスレッドスタック領域が不足しました。スレッドスタックが極端に小さい一部アプリでは、フォントフック処理中にスタックオーバーフローが起きる場合があります。",
                    L"应用线程栈空间耗尽。部分应用分配了很小的线程栈，在字体钩子处理期间可能发生栈溢出。",
                    L"應用程式執行緒的堆疊空間不足。部分應用程式僅配置極小的執行緒堆疊，在字型掛鉤處理期間可能發生堆疊溢位。");
                break;
            case EXCEPTION_ILLEGAL_INSTRUCTION:
                sym = L"ILLEGAL_INSTRUCTION";
                desc = L5(
                    L"현재 CPU에서 실행할 수 없는 명령어가 감지되었습니다. 아키텍처 불일치나 다른 후킹 프로그램과의 충돌일 수 있습니다.",
                    L"An unsupported CPU instruction was encountered, possibly due to an architecture mismatch or conflict with another hooking tool.",
                    L"現在の CPU で実行できない命令が検出されました。アーキテクチャの不一致、または他のフックツールとの競合が原因の可能性があります。",
                    L"检测到当前 CPU 无法执行的指令，可能是由于架构不匹配或与其他钩子工具冲突所致。",
                    L"偵測到目前 CPU 無法執行的指令，可能是架構不符或與其他掛鉤工具發生衝突所致。");
                break;
            case EXCEPTION_INT_DIVIDE_BY_ZERO:
                sym = L"INT_DIVIDE_BY_ZERO";
                desc = L5(
                    L"폰트 크기나 픽셀 계산 도중 0으로 나누기 오류가 발생했습니다.",
                    L"A divide-by-zero error occurred while computing font metrics or glyph dimensions.",
                    L"フォントメトリクスまたはグリフサイズの計算中にゼロ除算エラーが発生しました。",
                    L"在计算字体度量或字形尺寸时发生了除以零错误。",
                    L"計算字型度量或字形尺寸時發生除以零錯誤。");
                break;
            case EXCEPTION_IN_PAGE_ERROR:
                sym = L"IN_PAGE_ERROR";
                desc = L5(
                    L"메모리에 매핑된 폰트 파일이나 모듈을 디스크에서 읽어오는 중 I/O 오류가 발생했습니다.",
                    L"An I/O error occurred while paging a memory-mapped font file or module from disk.",
                    L"メモリマップされたフォントファイルまたはモジュールをディスクから読み込む際に I/O エラーが発生しました。",
                    L"从磁盘读取内存映射的字体文件或模块时发生 I/O 错误。",
                    L"從磁碟讀取記憶體對應的字型檔案或模組時發生 I/O 錯誤。");
                break;
            default:
                sym = L"SEH_EXCEPTION";
                desc = L5(
                    L"렌더링 도중 하드웨어/OS 예외가 발생하여 안전하게 차단되었습니다.",
                    L"A low-level Windows SEH exception occurred during rendering and was safely caught.",
                    L"レンダリング中に低レベルの Windows SEH 例外が発生し、安全に捕捉されました。",
                    L"渲染期间发生了底层 Windows SEH 异常，已被安全捕获。",
                    L"算繪期間發生底層 Windows SEH 例外狀況，已安全攔截。");
                break;
        }
        wchar_t lbl[96]{};
        swprintf_s(lbl, L"SEH 0x%08X (%s)", exCode, sym.c_str());
        appendCodeExplain(lbl, desc);
    }

    if (hasHr) {
        std::wstring sym;
        std::wstring desc;
        switch (hrCode) {
            case 0x80070005u:
                sym = L"E_ACCESSDENIED";
                desc = L5(
                    L"DirectWrite/COM 리소스 접근 권한이 거부되었습니다. 샌드박스(AppContainer) 또는 보안 정책 제한 때문일 수 있습니다.",
                    L"Access to a DirectWrite/COM resource was denied, often due to AppContainer sandboxing or security restrictions.",
                    L"DirectWrite/COM リソースへのアクセスが拒否されました。AppContainer サンドボックスやセキュリティ制限が原因の場合があります。",
                    L"DirectWrite/COM 资源访问被拒绝，通常由 AppContainer 沙盒或安全策略限制引起。",
                    L"DirectWrite/COM 資源存取遭到拒絕，通常是因為 AppContainer 沙箱或安全性原則限制所致。");
                break;
            case 0x8007000Eu:
                sym = L"E_OUTOFMEMORY";
                desc = L5(
                    L"메모리가 부족하여 DirectWrite/Direct2D 렌더링 버퍼를 생성하지 못했습니다.",
                    L"Out of memory while allocating a DirectWrite/Direct2D rendering buffer.",
                    L"メモリ不足のため DirectWrite/Direct2D レンダリングバッファを確保できませんでした。",
                    L"内存不足，无法分配 DirectWrite/Direct2D 渲染缓冲区。",
                    L"記憶體不足，無法配置 DirectWrite/Direct2D 算繪緩衝區。");
                break;
            case 0x80070057u:
                sym = L"E_INVALIDARG";
                desc = L5(
                    L"DirectWrite/Direct2D API에 예상과 다른 인자나 폰트 구조가 전달되었습니다.",
                    L"An unexpected argument or font parameter was passed to DirectWrite/Direct2D.",
                    L"DirectWrite/Direct2D API に予期しない引数またはフォントパラメータが渡されました。",
                    L"向 DirectWrite/Direct2D API 传递了非预期的参数或字体结构。",
                    L"傳遞至 DirectWrite/Direct2D API 的引數或字型參數非預期。");
                break;
            case 0x80004002u:
                sym = L"E_NOINTERFACE";
                desc = L5(
                    L"이 앱이 사용하는 폰트 객체가 최신 DirectWrite 인터페이스를 지원하지 않습니다(커스텀 폰트 로더 등).",
                    L"The app's font object does not expose the expected DirectWrite interface (e.g. custom font loader).",
                    L"このアプリが使用するフォントオブジェクトが最新の DirectWrite インターフェースをサポートしていません（カスタムフォントローダーなど）。",
                    L"该应用使用的字体对象未公开所需的 DirectWrite 接口（例如自定义字体加载器）。",
                    L"此應用程式使用的字型物件未公開預期的 DirectWrite 介面（例如自訂字型載入器）。");
                break;
            case 0x80004005u:
                sym = L"E_FAIL";
                desc = L5(
                    L"Windows DirectWrite/COM 내부에서 일반 오류가 반환되어 기본 렌더링으로 안전 폴백했습니다.",
                    L"Windows DirectWrite/COM returned a generic failure; saeot fell back safely to native rendering.",
                    L"Windows DirectWrite/COM 内部で一般エラーが返されたため、ネイティブレンダリングへ安全にフォールバックしました。",
                    L"Windows DirectWrite/COM 返回通用错误，saeot 已安全回退至原生渲染。",
                    L"Windows DirectWrite/COM 傳回一般錯誤，saeot 已安全回退至原生算繪。");
                break;
            case 0x88985000u:
                sym = L"DWRITE_E_FILEFORMAT";
                desc = L5(
                    L"폰트 파일 형식이 비표준이거나 손상되어 DirectWrite/FreeType이 해석하지 못했습니다.",
                    L"The font file format is malformed or non-standard and could not be parsed.",
                    L"フォントファイル形式が非標準または破損しているため、DirectWrite/FreeType で解析できませんでした。",
                    L"字体文件格式异常或已损坏，DirectWrite/FreeType 无法解析。",
                    L"字型檔案格式異常或已損毀，DirectWrite/FreeType 無法解析。");
                break;
            case 0x88985002u:
                sym = L"DWRITE_E_NOFONT";
                desc = L5(
                    L"앱이 요청한 폰트를 시스템 폰트 목록에서 찾지 못했습니다.",
                    L"The requested font could not be found in the font collection.",
                    L"アプリが要求したフォントがシステムフォント一覧に見つかりませんでした。",
                    L"在系统字体集合中找不到应用请求的字体。",
                    L"在系統字型集合中找不到應用程式要求的字型。");
                break;
            case 0x88985003u:
                sym = L"DWRITE_E_FILENOTFOUND";
                desc = L5(
                    L"폰트 파일이 디스크에서 이동되었거나 삭제되어 읽을 수 없습니다.",
                    L"The backing font file was moved or deleted from disk.",
                    L"フォントファイルがディスク上から移動または削除されたため読み込めませんでした。",
                    L"磁盘上的字体文件已被移动或删除，无法读取。",
                    L"磁碟上的字型檔案已被移動或刪除，無法讀取。");
                break;
            case 0x88985004u:
                sym = L"DWRITE_E_FILEACCESS";
                desc = L5(
                    L"폰트 파일 읽기 권한이 차단되었습니다(샌드박스 앱 또는 파일 잠금).",
                    L"Read access to the font file was blocked (sandboxed process or file lock).",
                    L"フォントファイルの読み取り権限がブロックされました（サンドボックスプロセスまたはファイルロック）。",
                    L"字体文件读取权限被阻止（沙盒进程或文件被锁定）。",
                    L"字型檔案的讀取權限遭到封鎖（沙箱處理程序或檔案鎖定）。");
                break;
            case 0x8898500Au:
                sym = L"DWRITE_E_REMOTEFONT";
                desc = L5(
                    L"클라우드/웹 원격 폰트가 아직 완전히 내려받아지지 않아 FreeType 추출을 건너뛰었습니다.",
                    L"A remote/cloud font was not fully downloaded yet, so FreeType extraction was skipped.",
                    L"クラウド／リモートフォントのダウンロードが完了していないため、FreeType 抽出をスキップしました。",
                    L"远程/云端字体尚未完全下载，已跳过 FreeType 提取。",
                    L"遠端／雲端字型尚未完全下載，已略過 FreeType 擷取。");
                break;
            case 0x8899000Cu:
                sym = L"D2DERR_RECREATE_TARGET";
                desc = L5(
                    L"GPU 드라이버 리셋 또는 디스플레이 변경으로 Direct2D 렌더 타깃 재생성이 필요합니다.",
                    L"The Direct2D render target must be recreated due to a GPU reset or display change.",
                    L"GPU ドライバーのリセットまたはディスプレイ変更により、Direct2D レンダーターゲットの再作成が必要です。",
                    L"由于 GPU 重置或显示器变更，需要重新创建 Direct2D 渲染目标。",
                    L"由於 GPU 重設或顯示器變更，需要重新建立 Direct2D 算繪目標。");
                break;
            default: {
                std::wstring sysMsg = FormatWin32SystemMessage(hrCode, langCode);
                sym = L"HRESULT";
                desc = !sysMsg.empty()
                    ? sysMsg
                    : L5(L"Windows COM/DirectWrite 계층에서 오류 코드가 반환되었습니다.",
                         L"Windows COM/DirectWrite returned an error HRESULT.",
                         L"Windows COM/DirectWrite レイヤーからエラーコードが返されました。",
                         L"Windows COM/DirectWrite 层返回了错误代码。",
                         L"Windows COM/DirectWrite 層傳回了錯誤碼。");
                break;
            }
        }
        wchar_t lbl[96]{};
        swprintf_s(lbl, L"HR 0x%08X (%s)", hrCode, sym.c_str());
        appendCodeExplain(lbl, desc);
    }

    if (hasW32) {
        std::wstring sym;
        std::wstring desc;
        switch (rec.win32Error) {
            case ERROR_FILE_NOT_FOUND:
                sym = L"FILE_NOT_FOUND";
                desc = L5(
                    L"필요한 훅 DLL 또는 보조 실행 파일(saeot_hook*.dll / saeot_helper32.exe)을 지정된 경로에서 찾을 수 없습니다. 백신 검역이나 일부 파일 누락을 확인해 주세요.",
                    L"A required hook DLL or helper executable was not found on disk. Check if antivirus quarantined a file or if the archive was partially extracted.",
                    L"必要なフック DLL または補助実行ファイル（saeot_hook*.dll / saeot_helper32.exe）が見つかりません。ウイルス対策ソフトによる隔離やファイル欠落を確認してください。",
                    L"在指定路径中找不到所需的钩子 DLL 或辅助程序（saeot_hook*.dll / saeot_helper32.exe）。请检查杀毒软件隔离区或文件是否缺失。",
                    L"找不到所需的掛鉤 DLL 或輔助程式（saeot_hook*.dll / saeot_helper32.exe）。請檢查防毒軟體隔離區或確認檔案是否缺漏。");
                break;
            case ERROR_PATH_NOT_FOUND:
                sym = L"PATH_NOT_FOUND";
                desc = L5(
                    L"지정된 폴더 경로를 찾을 수 없습니다.",
                    L"The target folder path could not be found.",
                    L"指定されたフォルダーパスが見つかりませんでした。",
                    L"找不到指定的文件夹路径。",
                    L"找不到指定的資料夾路徑。");
                break;
            case ERROR_ACCESS_DENIED:
                sym = L"ACCESS_DENIED";
                desc = L5(
                    L"Windows 보안 정책에 의해 대상 프로세스 접근이 거부되었습니다. 대상이 관리자 권한 앱이거나 안티치트·보안 보호(PPL/CIG) 프로세스일 때 발생합니다.",
                    L"Windows blocked access to the target process. This happens when the app runs elevated (Admin) or is protected by anti-cheat / OS security (PPL/CIG).",
                    L"Windows のセキュリティポリシーにより対象プロセスへのアクセスが拒否されました。管理者権限アプリやアンチチート／OS 保護（PPL/CIG）プロセスで発生します。",
                    L"Windows 安全策略拒绝访问目标进程。当应用以管理员权限运行或受反作弊/系统保护（PPL/CIG）保护时会发生此情况。",
                    L"Windows 安全性原則拒絕存取目標處理程序。當應用程式以系統管理員權限執行，或受反作弊／系統保護（PPL/CIG）保護時會發生此狀況。");
                break;
            case ERROR_INVALID_HANDLE:
                sym = L"INVALID_HANDLE";
                desc = L5(
                    L"작업 도중 대상 프로세스나 스레드가 종료되어 핸들이 더 이상 유효하지 않습니다.",
                    L"The target process or thread exited while saeot was attaching, invalidating the handle.",
                    L"アタッチ中に対象プロセスまたはスレッドが終了し、ハンドルが無効になりました。",
                    L"在附加过程中目标进程或线程已退出，导致句柄失效。",
                    L"在附加期間目標處理程序或執行緒已結束，導致控制代碼失效。");
                break;
            case ERROR_NOT_ENOUGH_MEMORY:
            case ERROR_OUTOFMEMORY:
                sym = L"OUT_OF_MEMORY";
                desc = L5(
                    L"시스템 메모리 또는 GDI 비트맵 리소스가 부족하여 버퍼를 할당하지 못했습니다.",
                    L"Insufficient system memory or GDI bitmap resources to allocate the rendering buffer.",
                    L"システムメモリまたは GDI ビットマップリソースが不足しているため、レンダリングバッファを確保できませんでした。",
                    L"系统内存或 GDI 位图资源不足，无法分配渲染缓冲区。",
                    L"系統記憶體或 GDI 點陣圖資源不足，無法配置算繪緩衝區。");
                break;
            case ERROR_INVALID_PARAMETER:
                sym = L"INVALID_PARAMETER";
                desc = L5(
                    L"대상 프로세스가 이미 종료되었거나 API가 허용하지 않는 값이 전달되었습니다.",
                    L"The target process already exited or an unsupported parameter was passed to the Win32 API.",
                    L"対象プロセスがすでに終了しているか、Win32 API にサポートされない値が渡されました。",
                    L"目标进程已退出，或向 Win32 API 传递了不受支持的参数。",
                    L"目標處理程序已結束，或向 Win32 API 傳遞了不支援的參數。");
                break;
            case ERROR_MOD_NOT_FOUND:
                sym = L"MOD_NOT_FOUND";
                desc = L5(
                    L"훅 DLL 또는 필요한 시스템 모듈을 로드할 수 없었습니다.",
                    L"The hook DLL or a required system module could not be located during load.",
                    L"フック DLL または必要なシステムモジュールを読み込めませんでした。",
                    L"加载期间无法找到钩子 DLL 或所需的系统模块。",
                    L"載入期間找不到掛鉤 DLL 或所需的系統模組。");
                break;
            case ERROR_BAD_EXE_FORMAT:
                sym = L"BAD_EXE_FORMAT";
                desc = L5(
                    L"대상 앱과 훅 DLL의 비트 수(32비트 x86 / 64비트 x64 / ARM64)가 일치하지 않습니다.",
                    L"Architecture mismatch (32-bit x86 vs 64-bit x64 vs ARM64) between the target app and hook DLL.",
                    L"対象アプリとフック DLL のアーキテクチャ（32ビット x86 / 64ビット x64 / ARM64）が一致していません。",
                    L"目标应用与钩子 DLL 的架构（32位 x86 / 64位 x64 / ARM64）不匹配。",
                    L"目標應用程式與掛鉤 DLL 的架構（32 位元 x86 / 64 位元 x64 / ARM64）不相符。");
                break;
            case ERROR_PARTIAL_COPY:
                sym = L"PARTIAL_COPY";
                desc = L5(
                    L"대상 프로세스의 메모리가 보호되어 있거나 종료 중이어서 일부만 읽고 쓸 수 있었습니다.",
                    L"Only part of the target process memory could be accessed (process exiting or memory protected).",
                    L"対象プロセスのメモリが保護されているか終了処理中のため、一部しか読み書きできませんでした。",
                    L"目标进程内存受保护或正在退出，仅能访问部分内存。",
                    L"目標處理程序的記憶體受保護或正在結束，僅能存取部分記憶體。");
                break;
            case ERROR_NOACCESS:
                sym = L"NOACCESS";
                desc = L5(
                    L"보호된 메모리 영역에 접근할 수 없었습니다.",
                    L"Invalid access to a protected memory location.",
                    L"保護されたメモリ領域にアクセスできませんでした。",
                    L"无法访问受保护的内存位置。",
                    L"無法存取受保護的記憶體位置。");
                break;
            case WAIT_TIMEOUT:
            case ERROR_TIMEOUT:
                sym = L"TIMEOUT";
                desc = L5(
                    L"대상 앱이 응답하거나 DLL 로드를 마칠 때까지 제한 시간 내에 완료되지 않았습니다(대개 앱 시작 시 로더 락 점유).",
                    L"The target app did not finish loading the hook DLL within the timeout window (commonly loader-lock contention at startup).",
                    L"制限時間内に対象アプリがフック DLL の読み込みを完了できませんでした（主に起動時のローダーロック競合）。",
                    L"目标应用未能在超时窗口内完成钩子 DLL 加载（通常由启动时的加载器锁争用引起）。",
                    L"目標應用程式未能在逾時時間內完成掛鉤 DLL 載入（通常因啟動時的載入器鎖定競爭所致）。");
                break;
            default: {
                std::wstring sysMsg = FormatWin32SystemMessage(rec.win32Error, langCode);
                sym = L"WIN32";
                desc = !sysMsg.empty()
                    ? sysMsg
                    : L5(L"Windows API 호출 중 시스템 오류 코드가 반환되었습니다.",
                         L"Windows returned a Win32 error code during this operation.",
                         L"Windows API 呼び出し中にシステムエラーコードが返されました。",
                         L"调用 Windows API 时返回了 Win32 错误代码。",
                         L"呼叫 Windows API 時傳回了 Win32 錯誤碼。");
                break;
            }
        }
        wchar_t lbl[96]{};
        swprintf_s(lbl, L"Win32 %lu (%s)", rec.win32Error, sym.c_str());
        appendCodeExplain(lbl, desc);
    }

    if (out.codeLabel.empty()) {
        out.codeLabel = L"-";
        out.codeExplain = L5(
            L"• 별도의 OS 오류 코드 없이 내부 상태 검증 단계에서 이상이 감지되었습니다.",
            L"• No OS error code was returned; the condition was caught by saeot's internal validation.",
            L"• OS のエラーコードは返されず、saeot の内部状態検証で異常が検出されました。",
            L"• 未返回 OS 错误代码，该情况由 saeot 内部状态校验捕获。",
            L"• 未傳回作業系統錯誤碼，此狀況由 saeot 內部狀態驗證所偵測。");
    } else {
        out.codeExplain = codeParts;
    }

    // 2. Event-specific plain-language summary, cause explanation, and actionable recommendation
    const std::wstring& ev = rec.event;
    if (ev == L"seh_circuit_breaker_tripped") {
        out.summary = L5(
            L"렌더링 예외 감지 → 안전 자동 해제",
            L"Rendering fault caught -> auto-bypassed",
            L"レンダリング例外検出 → 安全自動バイパス",
            L"检测到渲染异常 → 已自动安全绕过",
            L"偵測到算繪例外 → 已自動安全略過");
        out.causeExplain = L5(
            L"이 프로그램의 글자를 그리는 도중 예기치 않은 예외가 발생했습니다. 프로그램이 꺼지지 않도록 새옷의 서킷 브레이커가 이 프로세스의 후킹을 즉시 중지하고 Windows 기본 폰트로 복귀시켰습니다.",
            L"An unexpected exception occurred while rendering text in this process. saeot's circuit breaker automatically disabled hooking for this app to prevent a crash and fell back to Windows native fonts.",
            L"このアプリのテキスト描画中に予期しない例外が発生しました。アプリのクラッシュを防ぐため、saeot のサーキットブレーカーがこのプロセスのフックを直ちに停止し、Windows 標準フォントへ戻しました。",
            L"在此进程绘制文本时发生意外异常。为防止崩溃，saeot 熔断器已自动禁用该应用的钩子并回退到 Windows 原生字体。",
            L"在此處理程序繪製文字時發生非預期例外狀況。為防止程式當機，saeot 的熔斷機制已自動停用此應用程式的掛鉤並回復為 Windows 預設字型。");
        out.actionHint = L5(
            L"해당 앱은 자동으로 안전 우회되었습니다. 문제가 반복되면 이 로그 항목을 복사해 개발자(GitHub Issues)에 공유해 주세요.",
            L"This app was safely bypassed automatically. If it repeats, copy this entry and share saeot_errors.jsonl on GitHub Issues.",
            L"このアプリは自動的に安全バイパスされました。問題が繰り返される場合は、このログ項目をコピーして GitHub Issues で共有してください。",
            L"该应用已自动安全绕过。如果问题反复出现，请复制此条目并在 GitHub Issues 分享 saeot_errors.jsonl。",
            L"此應用程式已自動安全略過。若問題反覆出現，請複製此項目並在 GitHub Issues 分享 saeot_errors.jsonl。");
    } else if (ev == L"loader_lock_timeout" || ev == L"helper32_timeout") {
        out.summary = L5(
            L"DLL 로드 응답 지연 (타임아웃)",
            L"Hook DLL load timed out",
            L"フック DLL 読み込みタイムアウト",
            L"钩子 DLL 加载超时",
            L"掛鉤 DLL 載入逾時");
        out.causeExplain = L5(
            L"새옷 훅을 프로세스에 적용하려 했으나 제한 시간 안에 응답이 돌아오지 않았습니다. 앱 초기화 중 로더 락을 오래 점유하거나 보안 모듈이 원격 스레드를 보류할 때 발생할 수 있습니다.",
            L"The target process did not complete loading the saeot hook DLL within the timeout window, typically because startup held the Windows loader lock or security software delayed the remote thread.",
            L"saeot フック DLL の読み込みが制限時間内に完了しませんでした。アプリ起動中のローダーロック占有やセキュリティソフトによるリモートスレッド遅延が原因の可能性があります。",
            L"目标进程未能在超时窗口内完成 saeot 钩子 DLL 加载，通常因为启动期间长时间持有 Windows 加载器锁或安全软件延迟了远程线程。",
            L"目標處理程序未能在逾時時間內完成 saeot 掛鉤 DLL 載入，通常因啟動時長時間佔用 Windows 載入器鎖定，或安全軟體延遲了遠端執行緒所致。");
        out.actionHint = L5(
            L"앱 실행이 느려지거나 멈추는 증상이 있다면 해당 앱을 제외 목록(saeot.ini의 [Exclusions])에 추가하고 saeot_errors.jsonl을 제보해 주세요.",
            L"If this app hangs on startup, add its executable name to [Exclusions] in saeot.ini and report saeot_errors.jsonl.",
            L"アプリの起動が遅い、または応答しない場合は、実行ファイル名を saeot.ini の [Exclusions] に追加し、saeot_errors.jsonl を報告してください。",
            L"如果该应用启动卡顿或无响应，请将其可执行文件名添加到 saeot.ini 的 [Exclusions] 中并反馈 saeot_errors.jsonl。",
            L"若此應用程式啟動緩慢或無回應，請將其執行檔名稱加入 saeot.ini 的 [Exclusions] 並回報 saeot_errors.jsonl。");
    } else if (ev == L"open_process_failed") {
        out.summary = L5(
            L"프로세스 접근 권한 거부",
            L"Could not open target process",
            L"対象プロセスへのアクセス拒否",
            L"无法打开目标进程",
            L"無法開啟目標處理程序");
        out.causeExplain = L5(
            L"새옷 서비스가 대상 앱의 핸들을 열지 못해 폰트 엔진을 연결할 수 없었습니다. 대상 앱이 관리자 권한으로 실행 중이거나 안티치트/OS 보안 보호를 받고 있을 가능성이 높습니다.",
            L"saeot_svc could not open a handle to this process. Usually the app is elevated (Administrator) while saeot runs as a standard user, or the app uses anti-cheat / OS process protection.",
            L"saeot_svc が対象プロセスのハンドルを開けず、フォントエンジンを接続できませんでした。対象アプリが管理者権限で実行中か、アンチチート／OS プロセス保護を受けている可能性が高いです。",
            L"saeot_svc 无法打开此进程句柄，因此无法附加字体引擎。通常是因为目标应用以管理员权限运行，或启用了反作弊/系统进程保护。",
            L"saeot_svc 無法開啟此處理程序的控制代碼，因此無法附加字型引擎。通常是目標應用程式以系統管理員權限執行，或受反作弊／作業系統保護所致。");
        out.actionHint = L5(
            L"일반 앱이라면 관리자 PowerShell에서 'install.ps1'을 실행해 관리자 권한으로 새옷을 시작해 보세요. 안티치트/보안 앱이라면 정상적인 OS 보호 동작입니다.",
            L"For regular elevated apps, run install.ps1 in an Administrator PowerShell. For anti-cheat or protected security apps, this refusal is expected OS protection.",
            L"通常の管理者権限アプリの場合は、管理者 PowerShell から install.ps1 を実行してみてください。アンチチートや保護されたセキュリティアプリの場合は正常な OS 保護動作です。",
            L"对于常规管理员应用，请在管理员 PowerShell 中运行 install.ps1。对于反作弊或受保护的安全软件，此拒绝属于正常的系统保护行为。",
            L"若為一般系統管理員程式，請在系統管理員 PowerShell 中執行 install.ps1；若為反作弊或受保護的安全軟體，此拒絕屬於正常的系統保護行為。");
    } else if (ev == L"load_library_returned_null") {
        out.summary = L5(
            L"대상 앱이 훅 DLL 로드를 거부함",
            L"Target app rejected loading hook DLL",
            L"対象アプリがフック DLL の読み込みを拒否",
            L"目标应用拒绝加载钩子 DLL",
            L"目標應用程式拒絕載入掛鉤 DLL");
        out.causeExplain = L5(
            L"대상 프로세스 내부에서 LoadLibraryW(saeot_hook*.dll)가 NULL을 반환했습니다. AppContainer 샌드박스 파일 권한(ACL) 부족, 서명 강제 정책(CIG), 또는 백신 차단이 주된 원인입니다.",
            L"LoadLibraryW(saeot_hook*.dll) returned NULL inside the target process. Common causes are missing AppContainer read/execute ACLs, Code Integrity Guard (CIG), or antivirus blocking.",
            L"対象プロセス内で LoadLibraryW(saeot_hook*.dll) が NULL を返しました。AppContainer 読み取り／実行権限（ACL）不足、署名強制ポリシー（CIG）、またはウイルス対策ソフトのブロックが主な原因です。",
            L"目标进程内 LoadLibraryW(saeot_hook*.dll) 返回 NULL。常见原因包括缺少 AppContainer 读取/执行 ACL、代码完整性保护（CIG）或杀毒软件拦截。",
            L"目標處理程序中的 LoadLibraryW(saeot_hook*.dll) 傳回 NULL。常見原因包含缺少 AppContainer 讀取／執行 ACL、程式碼完整性保護（CIG）或防毒軟體封鎖。");
        out.actionHint = L5(
            L"관리자 PowerShell에서 'install.ps1'을 다시 실행해 AppContainer DLL 권한을 재적용해 보세요. 브라우저/게임 보안 정책이라면 제외 대상으로 유지하는 것이 안전합니다.",
            L"Re-run install.ps1 as Administrator to re-apply AppContainer read/execute ACLs to saeot_hook*.dll, or leave protected apps excluded.",
            L"管理者権限で install.ps1 を再実行して saeot_hook*.dll の AppContainer ACL を再設定してください。保護されたブラウザやゲームの場合は除外したままにするのが安全です。",
            L"请以管理员身份重新运行 install.ps1 以恢复 saeot_hook*.dll 的 AppContainer 读取/执行权限；若是受保护的浏览器或游戏，保持排除状态更安全。",
            L"請以系統管理員身分重新執行 install.ps1 以重新套用 saeot_hook*.dll 的 AppContainer 讀取／執行權限；若為受保護的瀏覽器或遊戲，建議維持排除。");
    } else if (ev == L"hook_dll_missing" || ev == L"helper32_missing" || ev == L"helper32_launch_failed" || ev == L"helper32_failed") {
        out.summary = L5(
            L"32비트 헬퍼 또는 훅 DLL 누락/실행 실패",
            L"32-bit helper or hook DLL missing/failed",
            L"32ビットヘルパーまたはフック DLL の欠落／起動失敗",
            L"32 位辅助程序或钩子 DLL 缺失/启动失败",
            L"32 位元輔助程式或掛鉤 DLL 缺漏／啟動失敗");
        out.causeExplain = L5(
            L"대상 프로세스 아키텍처에 맞는 saeot_hook DLL 또는 32비트 보조 도구(saeot_helper32.exe)를 찾지 못했거나 실행에 실패했습니다.",
            L"The matching saeot_hook DLL or 32-bit helper (saeot_helper32.exe) was missing or failed to launch.",
            L"対象プロセスのアーキテクチャに対応する saeot_hook DLL または 32ビットヘルパー（saeot_helper32.exe）が見つからないか起動に失敗しました。",
            L"找不到与目标进程架构匹配的 saeot_hook DLL 或 32 位辅助程序（saeot_helper32.exe），或启动失败。",
            L"找不到符合目標處理程序架構的 saeot_hook DLL 或 32 位元輔助工具（saeot_helper32.exe），或無法啟動。");
        out.actionHint = L5(
            L"배포 ZIP의 모든 파일이 같은 폴더에 압축 해제되어 있는지, Windows Defender 등 백신이 파일을 격리하지 않았는지 확인하세요.",
            L"Verify that all files from the release ZIP exist in the same folder and check your antivirus quarantine.",
            L"配布 ZIP の全ファイルが同じフォルダーに展開されているか、Windows Defender などのウイルス対策ソフトに隔離されていないか確認してください。",
            L"请确认发行包中的所有文件都位于同一文件夹中，并检查 Windows Defender 等杀毒软件是否隔离了文件。",
            L"請確認發行封裝中的所有檔案皆位於同一資料夾，並檢查 Windows Defender 等防毒軟體是否隔離了檔案。");
    } else if (ev == L"virtual_alloc_failed" || ev == L"write_process_memory_failed" || ev == L"create_remote_thread_failed" ||
               ev == L"inject_retries_exhausted" || ev.rfind(L"apc_", 0) == 0) {
        out.summary = L5(
            L"프로세스 주입(인젝션) 단계 실패",
            L"Process attachment step failed",
            L"プロセスアタッチ段階の失敗",
            L"进程附加步骤失败",
            L"處理程序附加階段失敗");
        out.causeExplain = L5(
            L"대상 프로세스에 폰트 엔진을 연결하는 메모리/스레드 단계가 차단되거나 실패했습니다. 프로세스가 즉시 종료되었거나 보안 솔루션/샌드박스가 원격 작업을 막았을 수 있습니다.",
            L"A memory allocation, write, or thread/APC attachment step failed while attaching to the target process. The process may have exited immediately or blocked external attachment.",
            L"対象プロセスへフォントエンジンを接続するメモリ確保／書き込みまたはスレッド／APC 段階が失敗しました。プロセスが直後に終了したか、セキュリティ機能によりブロックされた可能性があります。",
            L"向目标进程附加字体引擎时的内存分配、写入或线程/APC 步骤失败。进程可能已立即退出，或被安全软件/沙盒阻止了外部附加。",
            L"附加字型引擎至目標處理程序時的記憶體配置、寫入或執行緒／APC 步驟失敗。該處理程序可能已立即結束，或遭安全軟體／沙箱封鎖外部附加。");
        out.actionHint = L5(
            L"해당 앱의 글꼴만 Windows 기본으로 보일 뿐 시스템에는 영향이 없습니다. 앱 실행에 지장이 있다면 제외 목록에 추가해 주세요.",
            L"Only this app remains on native Windows fonts. If the app behaves strangely, add it to [Exclusions] in saeot.ini.",
            L"このアプリのみ Windows 標準フォントで表示されるだけでシステムへの影響はありません。動作に支障がある場合は saeot.ini の [Exclusions] に追加してください。",
            L"仅此应用保持 Windows 原生字体，不影响系统稳定性。如应用出现异常，请将其添加到 saeot.ini 的 [Exclusions] 中。",
            L"僅此應用程式會維持 Windows 預設字型，不影響系統運作。若該應用程式出現異常，請將其加入 saeot.ini 的 [Exclusions]。");
    } else if (ev == L"freetype_init_failed" || ev == L"minhook_init_failed" || ev == L"minhook_apply_failed" ||
               ev == L"dwrite_hook_install_failed" || ev == L"gdiplus_hook_install_failed") {
        out.summary = L5(
            L"훅 또는 FreeType 엔진 초기화 실패",
            L"Hook or FreeType engine initialization failed",
            L"フックまたは FreeType エンジンの初期化失敗",
            L"钩子或 FreeType 引擎初始化失败",
            L"掛鉤或 FreeType 引擎初始化失敗");
        out.causeExplain = L5(
            L"프로세스 내부에서 FreeType 엔진을 초기화하거나 Windows 렌더링 API 후킹을 적용하지 못했습니다. 다른 오버레이/후킹 도구(리바튜너, MacType 등)가 같은 함수를 이미 수정했을 수 있습니다.",
            L"saeot could not initialize FreeType or install its API hooks inside this process. Another overlay or hooking tool may already patch the same functions.",
            L"プロセス内で FreeType の初期化または Windows レンダリング API フックの適用に失敗しました。他のオーバーレイやフックツール（RivaTuner、MacType など）が同じ関数を変更している可能性があります。",
            L"无法在此进程内初始化 FreeType 或安装 Windows 渲染 API 钩子。其他叠加层或钩子工具（如 RivaTuner、MacType 等）可能已修改了相同函数。",
            L"無法在此處理程序內初始化 FreeType 或套用 Windows 算繪 API 掛鉤。其他疊加層或掛鉤工具（如 RivaTuner、MacType 等）可能已修改相同函式。");
        out.actionHint = L5(
            L"다른 폰트 렌더링 도구나 화면 오버레이 프로그램과 충돌이 없는지 확인하고, 문제가 계속되면 로그를 제보해 주세요.",
            L"Check for conflicts with other font renderers or overlays, and share saeot_errors.jsonl if the issue persists.",
            L"他のフォントレンダリングツールや画面オーバーレイとの競合を確認し、問題が続く場合は saeot_errors.jsonl を報告してください。",
            L"请排查是否与其他字体渲染工具或屏幕叠加层冲突；如问题持续，请分享 saeot_errors.jsonl。",
            L"請確認是否與其他字型算繪工具或螢幕疊加層衝突；若問題持續，請分享 saeot_errors.jsonl。");
    } else if (ev == L"gdi_font_register_failed" || ev == L"gdi_dib_alloc_failed" ||
               ev == L"gdi_bitblt_readback_failed" || ev == L"gdi_bitblt_writeback_failed") {
        out.summary = L5(
            L"GDI 글꼴 추출 또는 비트맵 복사 실패 (기본 폴백)",
            L"GDI font/bitmap fallback triggered",
            L"GDI フォント／ビットマップ取得失敗（標準フォールバック）",
            L"GDI 字体提取或位图复制失败（已回退原生）",
            L"GDI 字型擷取或點陣圖複製失敗（已回退原生）");
        out.causeExplain = L5(
            L"GDI 렌더링 중 폰트 바이너리 추출이나 화면 비트맵 복사(BitBlt/DIB)가 실패하여 해당 텍스트만 Windows 기본 GDI로 안전하게 우회했습니다.",
            L"Extracting the GDI font data or copying the target bitmap (DIB/BitBlt) failed, so that text call safely fell back to native Windows GDI.",
            L"GDI レンダリング中にフォントデータ抽出またはビットマップコピー（DIB/BitBlt）が失敗したため、該当テキストのみ Windows 標準 GDI へ安全にフォールバックしました。",
            L"GDI 渲染期间提取字体数据或复制目标位图（DIB/BitBlt）失败，该段文本已安全回退至 Windows 原生 GDI。",
            L"GDI 算繪期間擷取字型資料或複製目標點陣圖（DIB/BitBlt）失敗，該段文字已安全回退至 Windows 原生 GDI。");
        out.actionHint = L5(
            L"특정 커스텀 폰트나 비표준 DC에서 일시적으로 발생할 수 있습니다. 글자가 깨지거나 빠진다면 로그 파일을 공유해 주세요.",
            L"This can happen with custom/non-standard GDI device contexts. Share the log if text looks missing or garbled.",
            L"カスタムフォントや非標準の GDI デバイスコンテキストで一時的に発生する場合があります。文字化けや欠落が見られる場合はログを共有してください。",
            L"这可能发生在自定义或非标准 GDI 设备上下文中。如果文字出现乱码或缺失，请分享日志文件。",
            L"這可能發生在自訂或非標準 GDI 裝置內容（DC）中。若文字出現亂碼或遺漏，請分享記錄檔。");
    } else if (ev == L"dwrite_release_font_table_seh") {
        out.summary = L5(
            L"DirectWrite 글꼴 테이블 해제 예외 자동 방어",
            L"Intercepted DirectWrite ReleaseFontTable exception",
            L"DirectWrite ReleaseFontTable 例外を自動防御",
            L"已自动拦截 DirectWrite ReleaseFontTable 异常",
            L"已自動防禦 DirectWrite ReleaseFontTable 例外");
        out.causeExplain = L5(
            L"앱(예: Firefox)이 폰트 목록을 재구성하거나 새옷을 빠르게 켜고 끌 때 미초기화 DirectWrite 글꼴 스트림에서 ReleaseFontTable 예외가 발생했으나, 새옷의 SEH 보호가 앱 크래시를 안전하게 차단했습니다.",
            L"An app (such as Firefox) invoked ReleaseFontTable on an uninitialized DirectWrite font stream during font-list refresh or rapid toggling; saeot's SEH guard safely absorbed the exception and prevented a crash.",
            L"アプリ（Firefox など）がフォント一覧の再構築や saeot の高速切替時に未初期化の DirectWrite ストリームで ReleaseFontTable 例外を起こしましたが、saeot の SEH 保護がクラッシュを安全に防ぎました。",
            L"应用（如 Firefox）在刷新字体列表或快速开关 saeot 时对未初始化的 DirectWrite 字体流调用 ReleaseFontTable 引发了异常，saeot 的 SEH 保护已安全吸收该异常并防止崩溃。",
            L"應用程式（例如 Firefox）在重新整理字型清單或快速切換 saeot 時，對未初始化的 DirectWrite 字型串流呼叫 ReleaseFontTable 引發例外，saeot 的 SEH 防護已安全攔截並防止當機。");
        out.actionHint = L5(
            L"앱은 정상 동작을 계속합니다. 구버전 훅이 남아 있지 않도록 업그레이드 후 해당 앱을 한 번 재시작해 주세요.",
            L"The app continues running safely. After upgrading saeot, restart the app once so it loads the latest hook DLL.",
            L"アプリはそのまま安全に動作を継続します。saeot をアップグレードした後は、最新のフック DLL を読み込むために該当アプリを一度再起動してください。",
            L"应用将继续安全运行。升级 saeot 后，请重启一次该应用以加载最新钩子 DLL。",
            L"該應用程式會繼續安全運作。升級 saeot 後，請重新啟動一次該應用程式以載入最新掛鉤 DLL。");
    } else if (ev == L"dwrite_font_extract_failed" || ev == L"dwrite_glyph_count_mismatch" || ev == L"dwrite_var_axes_failed") {
        out.summary = L5(
            L"DirectWrite 폰트 해석 실패 (기본 폴백)",
            L"DirectWrite font parse fallback",
            L"DirectWrite フォント解析失敗（標準フォールバック）",
            L"DirectWrite 字体解析失败（已回退原生）",
            L"DirectWrite 字型解析失敗（已回退原生）");
        out.causeExplain = L5(
            L"DirectWrite에서 사용 중인 폰트 파일·서브페이스(TTC) 또는 가변 폰트 축을 FreeType으로 정확히 매핑하지 못해, 글자 깨짐을 방지하려고 Windows 기본 렌더링으로 우회했습니다.",
            L"saeot could not safely match a DirectWrite font face, TTC sub-face, or variable axis to FreeType, so it fell back to Windows native rendering to prevent garbled glyphs.",
            L"DirectWrite で使用中のフォントフェイス・TTC サブフェイス・バリアブルフォント軸を FreeType へ正確にマッピングできなかったため、文字化け防止のため Windows 標準レンダリングへフォールバックしました。",
            L"saeot 无法将 DirectWrite 字体面、TTC 子字体或可变字体轴精确映射到 FreeType，为防止字形乱码已安全回退到 Windows 原生渲染。",
            L"saeot 無法將 DirectWrite 字型面、TTC 子字型或可變字型軸精確對應至 FreeType，為避免字形亂碼已安全回退至 Windows 原生算繪。");
        out.actionHint = L5(
            L"특정 웹폰트·인메모리 폰트에서 발생할 수 있으며 안전 우회 처리되었습니다. 특정 앱에서 반복된다면 로그를 제보해 주세요.",
            L"Can occur with custom in-memory or web fonts and is safely bypassed. Report the log if it repeats in a specific app.",
            L"カスタム Web フォントやメモリ内フォントで発生することがあり、安全にバイパス済みです。特定アプリで繰り返される場合はログを報告してください。",
            L"这可能在自定义内存字体或网页字体中发生，已安全绕过。若在特定应用中反复出现，请提交日志。",
            L"這可能發生在自訂記憶體字型或網頁字型中，且已安全略過。若在特定應用程式中反覆出現，請回報記錄檔。");
    } else if (ev == L"titlebar_overlay_create_failed") {
        out.summary = L5(
            L"타이틀바 컬러 이모지 오버레이 생성 실패",
            L"Titlebar emoji overlay creation failed",
            L"タイトルバー絵文字オーバーレイ作成失敗",
            L"标题栏彩色表情叠加层创建失败",
            L"標題列彩色表情疊加層建立失敗");
        out.causeExplain = L5(
            L"레거시 Win32 창 제목 표시줄 위에 컬러 이모지 오버레이 창을 만들지 못해 기본 Windows 제목 표시줄을 그대로 유지했습니다.",
            L"Creating the layered color-emoji overlay for a legacy Win32 titlebar failed; the native titlebar was left untouched.",
            L"レガシー Win32 タイトルバー用のカラー絵文字オーバーレイ作成に失敗したため、Windows 標準タイトルバーをそのまま維持しました。",
            L"为传统 Win32 标题栏创建分层彩色表情叠加层失败，已保留 Windows 原生标题栏。",
            L"無法為傳統 Win32 標題列建立分層彩色表情符號疊加層，已維持 Windows 原生標題列。");
        out.actionHint = L5(
            L"이 앱에서 제목 표시줄 문제가 생긴다면 설정 창에서 '레거시 타이틀바 컬러 이모지' 옵션을 꺼 보세요.",
            L"If you see titlebar glitches in this app, try unchecking 'Legacy Titlebar Color Emoji' in Settings.",
            L"このアプリでタイトルバーの表示不具合がある場合は、設定画面で「レガシータイトルバーのカラー絵文字」をオフにしてみてください。",
            L"如果此应用的标题栏显示异常，请尝试在设置中关闭“传统标题栏彩色表情”。",
            L"若此應用程式的標題列顯示異常，請嘗試在設定視窗中關閉「傳統標題列彩色表情符號」。");
    } else {
        out.summary = !rec.detail.empty()
            ? (rec.detail.size() > 72 ? rec.detail.substr(0, 69) + L"..." : rec.detail)
            : L5(L"렌더링 또는 호환성 이벤트 감지",
                 L"Rendering or compatibility event detected",
                 L"レンダリングまたは互換性イベントを検出",
                 L"检测到渲染或兼容性事件",
                 L"偵測到算繪或相容性事件");
        out.causeExplain = L5(
            L"렌더링 또는 프로세스 연결 과정에서 예상치 못한 실패가 기록되었습니다. 아래 기술 상세 정보와 오류 코드를 참고하세요.",
            L"An unexpected failure was logged during rendering or process attachment. See the technical details and error code below.",
            L"レンダリングまたはプロセス接続中に予期しない失敗が記録されました。以下の技術詳細とエラーコードを参照してください。",
            L"在渲染或进程附加期间记录了意外失败。请查看下方的技术详情与错误代码。",
            L"在算繪或附加處理程序期間記錄了非預期失敗。請參考下方的技術詳情與錯誤碼。");
        out.actionHint = L5(
            L"문제가 지속되면 [선택 항목 복사] 또는 saeot_errors.jsonl 파일을 개발자에게 공유해 주세요.",
            L"If this persists, click [Copy Selected] or share saeot_errors.jsonl with the developer.",
            L"問題が続く場合は［選択項目をコピー］または saeot_errors.jsonl を開発者へ共有してください。",
            L"如果问题持续，请点击［复制所选项］或将 saeot_errors.jsonl 分享给开发者。",
            L"若問題持續發生，請按一下［複製選取項目］或將 saeot_errors.jsonl 分享給開發者。");
    }

    return out;
}

std::wstring BuildDiagNotificationDedupKey(
    const std::wstring& category,
    const std::wstring& eventName,
    const std::wstring& procName)
{
    auto normToken = [](std::wstring s) {
        size_t a = s.find_first_not_of(L" \t\r\n");
        if (a == std::wstring::npos) return std::wstring{};
        size_t b = s.find_last_not_of(L" \t\r\n");
        s = s.substr(a, b - a + 1u);
        for (wchar_t& ch : s) {
            if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
        }
        return s;
    };

    std::wstring cat = normToken(category);
    std::wstring ev  = normToken(eventName);
    std::wstring pr  = NormalizeExclusionProcessName(procName);
    if (pr.empty()) pr = normToken(procName);
    return cat + L"|" + ev + L"|" + pr;
}

bool IsActionableProcessExclusionDiagError(const DiagFailureRecord& rec) {
    const std::wstring normProc = NormalizeExclusionProcessName(rec.proc);
    if (normProc.empty()) return false;

    // Never offer quick-exclude for saeot's own core processes
    if (normProc == L"saeot_svc.exe" || normProc == L"saeot_tray.exe" ||
        normProc == L"saeot_helper32.exe" || normProc == L"saeot_cli.exe" ||
        normProc == L"saeot_setup.exe") {
        return false;
    }

    auto toLow = [](std::wstring s) {
        for (wchar_t& ch : s) {
            if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
        }
        return s;
    };

    const std::wstring cat = toLow(rec.category);
    const std::wstring ev  = toLow(rec.event);

    // Broken installation / missing saeot binary issues are NOT fixed by excluding the target app
    if (ev == L"hook_dll_missing" || ev == L"helper32_missing" || ev == L"helper32_launch_failed") {
        return false;
    }

    if (cat == L"inject" || cat == L"early_apc" || cat == L"hook_init" ||
        cat == L"fault" || cat == L"gdi" || cat == L"dwrite" ||
        cat == L"d2d" || cat == L"gdiplus" || cat == L"titlebar" ||
        cat == L"ext_ft" || cat == L"freetype") {
        return true;
    }
    return false;
}

} // namespace saeot
