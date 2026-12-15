#include "saeot_diag.h"
#include "saeot_config.h"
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
    PWSTR localPath = nullptr;
    std::wstring base;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localPath)) && localPath) {
        base = localPath;
        CoTaskMemFree(localPath);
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

std::wstring FormatWin32SystemMessage(DWORD code, bool korean) {
    if (code == 0) return {};
    wchar_t* buf = nullptr;
    DWORD langId = korean ? MAKELANGID(LANG_KOREAN, SUBLANG_DEFAULT) : MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US);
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
                desc = ko
                    ? L"유효하지 않거나 이미 해제된 메모리 주소에 접근하려 했습니다. 새옷의 안전장치(SEH 서킷 브레이커)가 앱 강제 종료를 막고 해당 앱을 Windows 기본 폰트로 즉시 전환했습니다."
                    : L"Attempted to read or write an invalid/freed memory address. saeot's SEH circuit breaker caught the fault to prevent a crash and switched this app back to Windows native fonts.";
                break;
            case EXCEPTION_STACK_OVERFLOW:
                sym = L"STACK_OVERFLOW";
                desc = ko
                    ? L"앱 스레드의 스택 공간이 부족해졌습니다. 일부 앱은 매우 작은 스레드 스택을 사용해 렌더링 훅 호출 시 스택이 넘칠 수 있습니다."
                    : L"The application thread ran out of stack space. Some apps allocate small thread stacks that can overflow during font hook processing.";
                break;
            case EXCEPTION_ILLEGAL_INSTRUCTION:
                sym = L"ILLEGAL_INSTRUCTION";
                desc = ko
                    ? L"현재 CPU에서 실행할 수 없는 명령어가 감지되었습니다. 아키텍처 불일치나 다른 후킹 프로그램과의 충돌일 수 있습니다."
                    : L"An unsupported CPU instruction was encountered, possibly due to an architecture mismatch or conflict with another hooking tool.";
                break;
            case EXCEPTION_INT_DIVIDE_BY_ZERO:
                sym = L"INT_DIVIDE_BY_ZERO";
                desc = ko
                    ? L"폰트 크기나 픽셀 계산 도중 0으로 나누기 오류가 발생했습니다."
                    : L"A divide-by-zero error occurred while computing font metrics or glyph dimensions.";
                break;
            case EXCEPTION_IN_PAGE_ERROR:
                sym = L"IN_PAGE_ERROR";
                desc = ko
                    ? L"메모리에 매핑된 폰트 파일이나 모듈을 디스크에서 읽어오는 중 I/O 오류가 발생했습니다."
                    : L"An I/O error occurred while paging a memory-mapped font file or module from disk.";
                break;
            default:
                sym = L"SEH_EXCEPTION";
                desc = ko
                    ? L"렌더링 도중 하드웨어/OS 예외가 발생하여 안전하게 차단되었습니다."
                    : L"A low-level Windows SEH exception occurred during rendering and was safely caught.";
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
                desc = ko
                    ? L"DirectWrite/COM 리소스 접근 권한이 거부되었습니다. 샌드박스(AppContainer) 또는 보안 정책 제한 때문일 수 있습니다."
                    : L"Access to a DirectWrite/COM resource was denied, often due to AppContainer sandboxing or security restrictions.";
                break;
            case 0x8007000Eu:
                sym = L"E_OUTOFMEMORY";
                desc = ko
                    ? L"메모리가 부족하여 DirectWrite/Direct2D 렌더링 버퍼를 생성하지 못했습니다."
                    : L"Out of memory while allocating a DirectWrite/Direct2D rendering buffer.";
                break;
            case 0x80070057u:
                sym = L"E_INVALIDARG";
                desc = ko
                    ? L"DirectWrite/Direct2D API에 예상과 다른 인자나 폰트 구조가 전달되었습니다."
                    : L"An unexpected argument or font parameter was passed to DirectWrite/Direct2D.";
                break;
            case 0x80004002u:
                sym = L"E_NOINTERFACE";
                desc = ko
                    ? L"이 앱이 사용하는 폰트 객체가 최신 DirectWrite 인터페이스를 지원하지 않습니다(커스텀 폰트 로더 등)."
                    : L"The app's font object does not expose the expected DirectWrite interface (e.g. custom font loader).";
                break;
            case 0x80004005u:
                sym = L"E_FAIL";
                desc = ko
                    ? L"Windows DirectWrite/COM 내부에서 일반 오류가 반환되어 기본 렌더링으로 안전 폴백했습니다."
                    : L"Windows DirectWrite/COM returned a generic failure; saeot fell back safely to native rendering.";
                break;
            case 0x88985000u:
                sym = L"DWRITE_E_FILEFORMAT";
                desc = ko
                    ? L"폰트 파일 형식이 비표준이거나 손상되어 DirectWrite/FreeType이 해석하지 못했습니다."
                    : L"The font file format is malformed or non-standard and could not be parsed.";
                break;
            case 0x88985002u:
                sym = L"DWRITE_E_NOFONT";
                desc = ko
                    ? L"앱이 요청한 폰트를 시스템 폰트 목록에서 찾지 못했습니다."
                    : L"The requested font could not be found in the font collection.";
                break;
            case 0x88985003u:
                sym = L"DWRITE_E_FILENOTFOUND";
                desc = ko
                    ? L"폰트 파일이 디스크에서 이동되었거나 삭제되어 읽을 수 없습니다."
                    : L"The backing font file was moved or deleted from disk.";
                break;
            case 0x88985004u:
                sym = L"DWRITE_E_FILEACCESS";
                desc = ko
                    ? L"폰트 파일 읽기 권한이 차단되었습니다(샌드박스 앱 또는 파일 잠금)."
                    : L"Read access to the font file was blocked (sandboxed process or file lock).";
                break;
            case 0x8898500Au:
                sym = L"DWRITE_E_REMOTEFONT";
                desc = ko
                    ? L"클라우드/웹 원격 폰트가 아직 완전히 내려받아지지 않아 FreeType 추출을 건너뛰었습니다."
                    : L"A remote/cloud font was not fully downloaded yet, so FreeType extraction was skipped.";
                break;
            case 0x8899000Cu:
                sym = L"D2DERR_RECREATE_TARGET";
                desc = ko
                    ? L"GPU 드라이버 리셋 또는 디스플레이 변경으로 Direct2D 렌더 타깃 재생성이 필요합니다."
                    : L"The Direct2D render target must be recreated due to a GPU reset or display change.";
                break;
            default: {
                std::wstring sysMsg = FormatWin32SystemMessage(hrCode, ko);
                sym = L"HRESULT";
                desc = !sysMsg.empty()
                    ? sysMsg
                    : (ko ? L"Windows COM/DirectWrite 계층에서 오류 코드가 반환되었습니다."
                          : L"Windows COM/DirectWrite returned an error HRESULT.");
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
                desc = ko
                    ? L"필요한 훅 DLL 또는 보조 실행 파일(saeot_hook*.dll / saeot_helper32.exe)을 지정된 경로에서 찾을 수 없습니다. 백신 검역이나 일부 파일 누락을 확인해 주세요."
                    : L"A required hook DLL or helper executable was not found on disk. Check if antivirus quarantined a file or if the archive was partially extracted.";
                break;
            case ERROR_PATH_NOT_FOUND:
                sym = L"PATH_NOT_FOUND";
                desc = ko
                    ? L"지정된 폴더 경로를 찾을 수 없습니다."
                    : L"The target folder path could not be found.";
                break;
            case ERROR_ACCESS_DENIED:
                sym = L"ACCESS_DENIED";
                desc = ko
                    ? L"Windows 보안 정책에 의해 대상 프로세스 접근이 거부되었습니다. 대상이 관리자 권한 앱이거나 안티치트·보안 보호(PPL/CIG) 프로세스일 때 발생합니다."
                    : L"Windows blocked access to the target process. This happens when the app runs elevated (Admin) or is protected by anti-cheat / OS security (PPL/CIG).";
                break;
            case ERROR_INVALID_HANDLE:
                sym = L"INVALID_HANDLE";
                desc = ko
                    ? L"작업 도중 대상 프로세스나 스레드가 종료되어 핸들이 더 이상 유효하지 않습니다."
                    : L"The target process or thread exited while saeot was attaching, invalidating the handle.";
                break;
            case ERROR_NOT_ENOUGH_MEMORY:
            case ERROR_OUTOFMEMORY:
                sym = L"OUT_OF_MEMORY";
                desc = ko
                    ? L"시스템 메모리 또는 GDI 비트맵 리소스가 부족하여 버퍼를 할당하지 못했습니다."
                    : L"Insufficient system memory or GDI bitmap resources to allocate the rendering buffer.";
                break;
            case ERROR_INVALID_PARAMETER:
                sym = L"INVALID_PARAMETER";
                desc = ko
                    ? L"대상 프로세스가 이미 종료되었거나 API가 허용하지 않는 값이 전달되었습니다."
                    : L"The target process already exited or an unsupported parameter was passed to the Win32 API.";
                break;
            case ERROR_MOD_NOT_FOUND:
                sym = L"MOD_NOT_FOUND";
                desc = ko
                    ? L"훅 DLL 또는 필요한 시스템 모듈을 로드할 수 없었습니다."
                    : L"The hook DLL or a required system module could not be located during load.";
                break;
            case ERROR_BAD_EXE_FORMAT:
                sym = L"BAD_EXE_FORMAT";
                desc = ko
                    ? L"대상 앱과 훅 DLL의 비트 수(32비트 x86 / 64비트 x64 / ARM64)가 일치하지 않습니다."
                    : L"Architecture mismatch (32-bit x86 vs 64-bit x64 vs ARM64) between the target app and hook DLL.";
                break;
            case ERROR_PARTIAL_COPY:
                sym = L"PARTIAL_COPY";
                desc = ko
                    ? L"대상 프로세스의 메모리가 보호되어 있거나 종료 중이어서 일부만 읽고 쓸 수 있었습니다."
                    : L"Only part of the target process memory could be accessed (process exiting or memory protected).";
                break;
            case ERROR_NOACCESS:
                sym = L"NOACCESS";
                desc = ko
                    ? L"보호된 메모리 영역에 접근할 수 없었습니다."
                    : L"Invalid access to a protected memory location.";
                break;
            case WAIT_TIMEOUT:
            case ERROR_TIMEOUT:
                sym = L"TIMEOUT";
                desc = ko
                    ? L"대상 앱이 응답하거나 DLL 로드를 마칠 때까지 제한 시간 내에 완료되지 않았습니다(대개 앱 시작 시 로더 락 점유)."
                    : L"The target app did not finish loading the hook DLL within the timeout window (commonly loader-lock contention at startup).";
                break;
            default: {
                std::wstring sysMsg = FormatWin32SystemMessage(rec.win32Error, ko);
                sym = L"WIN32";
                desc = !sysMsg.empty()
                    ? sysMsg
                    : (ko ? L"Windows API 호출 중 시스템 오류 코드가 반환되었습니다."
                          : L"Windows returned a Win32 error code during this operation.");
                break;
            }
        }
        wchar_t lbl[96]{};
        swprintf_s(lbl, L"Win32 %lu (%s)", rec.win32Error, sym.c_str());
        appendCodeExplain(lbl, desc);
    }

    if (out.codeLabel.empty()) {
        out.codeLabel = L"-";
        out.codeExplain = ko
            ? L"• 별도의 OS 오류 코드 없이 내부 상태 검증 단계에서 이상이 감지되었습니다."
            : L"• No OS error code was returned; the condition was caught by saeot's internal validation.";
    } else {
        out.codeExplain = codeParts;
    }

    // 2. Event-specific plain-language summary, cause explanation, and actionable recommendation
    const std::wstring& ev = rec.event;
    if (ev == L"seh_circuit_breaker_tripped") {
        out.summary = ko ? L"렌더링 예외 감지 → 안전 자동 해제" : L"Rendering fault caught -> auto-bypassed";
        out.causeExplain = ko
            ? L"이 프로그램의 글자를 그리는 도중 예기치 않은 예외가 발생했습니다. 프로그램이 꺼지지 않도록 새옷의 서킷 브레이커가 이 프로세스의 후킹을 즉시 중지하고 Windows 기본 폰트로 복귀시켰습니다."
            : L"An unexpected exception occurred while rendering text in this process. saeot's circuit breaker automatically disabled hooking for this app to prevent a crash and fell back to Windows native fonts.";
        out.actionHint = ko
            ? L"해당 앱은 자동으로 안전 우회되었습니다. 문제가 반복되면 이 로그 항목을 복사해 개발자(GitHub Issues)에 공유해 주세요."
            : L"This app was safely bypassed automatically. If it repeats, copy this entry and share saeot_errors.jsonl on GitHub Issues.";
    } else if (ev == L"loader_lock_timeout" || ev == L"helper32_timeout") {
        out.summary = ko ? L"DLL 로드 응답 지연 (타임아웃)" : L"Hook DLL load timed out";
        out.causeExplain = ko
            ? L"새옷 훅을 프로세스에 적용하려 했으나 제한 시간 안에 응답이 돌아오지 않았습니다. 앱 초기화 중 로더 락을 오래 점유하거나 보안 모듈이 원격 스레드를 보류할 때 발생할 수 있습니다."
            : L"The target process did not complete loading the saeot hook DLL within the timeout window, typically because startup held the Windows loader lock or security software delayed the remote thread.";
        out.actionHint = ko
            ? L"앱 실행이 느려지거나 멈추는 증상이 있다면 해당 앱을 제외 목록(saeot.ini의 [Exclusions])에 추가하고 saeot_errors.jsonl을 제보해 주세요."
            : L"If this app hangs on startup, add its executable name to [Exclusions] in saeot.ini and report saeot_errors.jsonl.";
    } else if (ev == L"open_process_failed") {
        out.summary = ko ? L"프로세스 접근 권한 거부" : L"Could not open target process";
        out.causeExplain = ko
            ? L"새옷 서비스가 대상 앱의 핸들을 열지 못해 폰트 엔진을 연결할 수 없었습니다. 대상 앱이 관리자 권한으로 실행 중이거나 안티치트/OS 보안 보호를 받고 있을 가능성이 높습니다."
            : L"saeot_svc could not open a handle to this process. Usually the app is elevated (Administrator) while saeot runs as a standard user, or the app uses anti-cheat / OS process protection.";
        out.actionHint = ko
            ? L"일반 앱이라면 관리자 PowerShell에서 'install.ps1'을 실행해 관리자 권한으로 새옷을 시작해 보세요. 안티치트/보안 앱이라면 정상적인 OS 보호 동작입니다."
            : L"For regular elevated apps, run install.ps1 in an Administrator PowerShell. For anti-cheat or protected security apps, this refusal is expected OS protection.";
    } else if (ev == L"load_library_returned_null") {
        out.summary = ko ? L"대상 앱이 훅 DLL 로드를 거부함" : L"Target app rejected loading hook DLL";
        out.causeExplain = ko
            ? L"대상 프로세스 내부에서 LoadLibraryW(saeot_hook*.dll)가 NULL을 반환했습니다. AppContainer 샌드박스 파일 권한(ACL) 부족, 서명 강제 정책(CIG), 또는 백신 차단이 주된 원인입니다."
            : L"LoadLibraryW(saeot_hook*.dll) returned NULL inside the target process. Common causes are missing AppContainer read/execute ACLs, Code Integrity Guard (CIG), or antivirus blocking.";
        out.actionHint = ko
            ? L"관리자 PowerShell에서 'install.ps1'을 다시 실행해 AppContainer DLL 권한을 재적용해 보세요. 브라우저/게임 보안 정책이라면 제외 대상으로 유지하는 것이 안전합니다."
            : L"Re-run install.ps1 as Administrator to re-apply AppContainer read/execute ACLs to saeot_hook*.dll, or leave protected apps excluded.";
    } else if (ev == L"hook_dll_missing" || ev == L"helper32_missing" || ev == L"helper32_launch_failed" || ev == L"helper32_failed") {
        out.summary = ko ? L"32비트 헬퍼 또는 훅 DLL 누락/실행 실패" : L"32-bit helper or hook DLL missing/failed";
        out.causeExplain = ko
            ? L"대상 프로세스 아키텍처에 맞는 saeot_hook DLL 또는 32비트 보조 도구(saeot_helper32.exe)를 찾지 못했거나 실행에 실패했습니다."
            : L"The matching saeot_hook DLL or 32-bit helper (saeot_helper32.exe) was missing or failed to launch.";
        out.actionHint = ko
            ? L"배포 ZIP의 모든 파일이 같은 폴더에 압축 해제되어 있는지, Windows Defender 등 백신이 파일을 격리하지 않았는지 확인하세요."
            : L"Verify that all files from the release ZIP exist in the same folder and check your antivirus quarantine.";
    } else if (ev == L"virtual_alloc_failed" || ev == L"write_process_memory_failed" || ev == L"create_remote_thread_failed" ||
               ev == L"inject_retries_exhausted" || ev.rfind(L"apc_", 0) == 0) {
        out.summary = ko ? L"프로세스 주입(인젝션) 단계 실패" : L"Process attachment step failed";
        out.causeExplain = ko
            ? L"대상 프로세스에 폰트 엔진을 연결하는 메모리/스레드 단계가 차단되거나 실패했습니다. 프로세스가 즉시 종료되었거나 보안 솔루션/샌드박스가 원격 작업을 막았을 수 있습니다."
            : L"A memory allocation, write, or thread/APC attachment step failed while attaching to the target process. The process may have exited immediately or blocked external attachment.";
        out.actionHint = ko
            ? L"해당 앱의 글꼴만 Windows 기본으로 보일 뿐 시스템에는 영향이 없습니다. 앱 실행에 지장이 있다면 제외 목록에 추가해 주세요."
            : L"Only this app remains on native Windows fonts. If the app behaves strangely, add it to [Exclusions] in saeot.ini.";
    } else if (ev == L"freetype_init_failed" || ev == L"minhook_init_failed" || ev == L"minhook_apply_failed" ||
               ev == L"dwrite_hook_install_failed" || ev == L"gdiplus_hook_install_failed") {
        out.summary = ko ? L"훅 또는 FreeType 엔진 초기화 실패" : L"Hook or FreeType engine initialization failed";
        out.causeExplain = ko
            ? L"프로세스 내부에서 FreeType 엔진을 초기화하거나 Windows 렌더링 API 후킹을 적용하지 못했습니다. 다른 오버레이/후킹 도구(리바튜너, MacType 등)가 같은 함수를 이미 수정했을 수 있습니다."
            : L"saeot could not initialize FreeType or install its API hooks inside this process. Another overlay or hooking tool may already patch the same functions.";
        out.actionHint = ko
            ? L"다른 폰트 렌더링 도구나 화면 오버레이 프로그램과 충돌이 없는지 확인하고, 문제가 계속되면 로그를 제보해 주세요."
            : L"Check for conflicts with other font renderers or overlays, and share saeot_errors.jsonl if the issue persists.";
    } else if (ev == L"gdi_font_register_failed" || ev == L"gdi_dib_alloc_failed" ||
               ev == L"gdi_bitblt_readback_failed" || ev == L"gdi_bitblt_writeback_failed") {
        out.summary = ko ? L"GDI 글꼴 추출 또는 비트맵 복사 실패 (기본 폴백)" : L"GDI font/bitmap fallback triggered";
        out.causeExplain = ko
            ? L"GDI 렌더링 중 폰트 바이너리 추출이나 화면 비트맵 복사(BitBlt/DIB)가 실패하여 해당 텍스트만 Windows 기본 GDI로 안전하게 우회했습니다."
            : L"Extracting the GDI font data or copying the target bitmap (DIB/BitBlt) failed, so that text call safely fell back to native Windows GDI.";
        out.actionHint = ko
            ? L"특정 커스텀 폰트나 비표준 DC에서 일시적으로 발생할 수 있습니다. 글자가 깨지거나 빠진다면 로그 파일을 공유해 주세요."
            : L"This can happen with custom/non-standard GDI device contexts. Share the log if text looks missing or garbled.";
    } else if (ev == L"dwrite_release_font_table_seh") {
        out.summary = ko ? L"DirectWrite 글꼴 테이블 해제 예외 자동 방어" : L"Intercepted DirectWrite ReleaseFontTable exception";
        out.causeExplain = ko
            ? L"앱(예: Firefox)이 폰트 목록을 재구성하거나 새옷을 빠르게 켜고 끌 때 미초기화 DirectWrite 글꼴 스트림에서 ReleaseFontTable 예외가 발생했으나, 새옷의 SEH 보호가 앱 크래시를 안전하게 차단했습니다."
            : L"An app (such as Firefox) invoked ReleaseFontTable on an uninitialized DirectWrite font stream during font-list refresh or rapid toggling; saeot's SEH guard safely absorbed the exception and prevented a crash.";
        out.actionHint = ko
            ? L"앱은 정상 동작을 계속합니다. 구버전 훅이 남아 있지 않도록 업그레이드 후 해당 앱을 한 번 재시작해 주세요."
            : L"The app continues running safely. After upgrading saeot, restart the app once so it loads the latest hook DLL.";
    } else if (ev == L"dwrite_font_extract_failed" || ev == L"dwrite_glyph_count_mismatch" || ev == L"dwrite_var_axes_failed") {
        out.summary = ko ? L"DirectWrite 폰트 해석 실패 (기본 폴백)" : L"DirectWrite font parse fallback";
        out.causeExplain = ko
            ? L"DirectWrite에서 사용 중인 폰트 파일·서브페이스(TTC) 또는 가변 폰트 축을 FreeType으로 정확히 매핑하지 못해, 글자 깨짐을 방지하려고 Windows 기본 렌더링으로 우회했습니다."
            : L"saeot could not safely match a DirectWrite font face, TTC sub-face, or variable axis to FreeType, so it fell back to Windows native rendering to prevent garbled glyphs.";
        out.actionHint = ko
            ? L"특정 웹폰트·인메모리 폰트에서 발생할 수 있으며 안전 우회 처리되었습니다. 특정 앱에서 반복된다면 로그를 제보해 주세요."
            : L"Can occur with custom in-memory or web fonts and is safely bypassed. Report the log if it repeats in a specific app.";
    } else if (ev == L"titlebar_overlay_create_failed") {
        out.summary = ko ? L"타이틀바 컬러 이모지 오버레이 생성 실패" : L"Titlebar emoji overlay creation failed";
        out.causeExplain = ko
            ? L"레거시 Win32 창 제목 표시줄 위에 컬러 이모지 오버레이 창을 만들지 못해 기본 Windows 제목 표시줄을 그대로 유지했습니다."
            : L"Creating the layered color-emoji overlay for a legacy Win32 titlebar failed; the native titlebar was left untouched.";
        out.actionHint = ko
            ? L"이 앱에서 제목 표시줄 문제가 생긴다면 설정 창에서 '레거시 타이틀바 컬러 이모지' 옵션을 꺼 보세요."
            : L"If you see titlebar glitches in this app, try unchecking 'Legacy Titlebar Color Emoji' in Settings.";
    } else {
        out.summary = !rec.detail.empty()
            ? (rec.detail.size() > 72 ? rec.detail.substr(0, 69) + L"..." : rec.detail)
            : (ko ? L"렌더링 또는 호환성 이벤트 감지" : L"Rendering or compatibility event detected");
        out.causeExplain = ko
            ? L"렌더링 또는 프로세스 연결 과정에서 예상치 못한 실패가 기록되었습니다. 아래 기술 상세 정보와 오류 코드를 참고하세요."
            : L"An unexpected failure was logged during rendering or process attachment. See the technical details and error code below.";
        out.actionHint = ko
            ? L"문제가 지속되면 [선택 항목 복사] 또는 saeot_errors.jsonl 파일을 개발자에게 공유해 주세요."
            : L"If this persists, click [Copy Selected] or share saeot_errors.jsonl with the developer.";
    }

    return out;
}

} // namespace saeot
