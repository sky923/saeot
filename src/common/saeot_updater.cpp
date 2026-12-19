#include "saeot_updater.h"
#include "saeot_shared.h"
#include "saeot_config.h"
#include "saeot_safety.h"
#include "saeot_process_probe.h"

#include <winhttp.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <fstream>
#include <sstream>
#include <unordered_map>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")

namespace saeot {

namespace {

constexpr wchar_t kGitHubApiHost[]     = L"api.github.com";
constexpr wchar_t kGitHubReleasesUri[] = L"/repos/sky923/saeot/releases?per_page=100";

std::wstring ToLowerW(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
    return s;
}

std::wstring Utf8ToWide(const std::string& u8) {
    if (u8.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, u8.data(), static_cast<int>(u8.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, u8.data(), static_cast<int>(u8.size()), out.data(), n);
    return out;
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

// ============================================================================
// Minimal Zero-Dependency JSON Scanner (sufficient for GitHub Releases API)
// ============================================================================
struct JsonScanner {
    const std::string& s;
    size_t pos = 0;

    void SkipWs() {
        while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\r' || s[pos] == '\n')) {
            ++pos;
        }
    }

    bool Consume(char ch) {
        SkipWs();
        if (pos < s.size() && s[pos] == ch) {
            ++pos;
            return true;
        }
        return false;
    }

    bool ParseString(std::string& out) {
        out.clear();
        SkipWs();
        if (pos >= s.size() || s[pos] != '"') return false;
        ++pos;
        while (pos < s.size()) {
            char c = s[pos++];
            if (c == '"') return true;
            if (c == '\\' && pos < s.size()) {
                char e = s[pos++];
                switch (e) {
                    case '"':  out.push_back('"');  break;
                    case '\\': out.push_back('\\'); break;
                    case '/':  out.push_back('/');  break;
                    case 'b':  out.push_back('\b'); break;
                    case 'f':  out.push_back('\f'); break;
                    case 'n':  out.push_back('\n'); break;
                    case 'r':  out.push_back('\r'); break;
                    case 't':  out.push_back('\t'); break;
                    case 'u': {
                        if (pos + 4 <= s.size()) {
                            unsigned int cp = 0;
                            for (int i = 0; i < 4; ++i) {
                                char h = s[pos + i];
                                cp <<= 4;
                                if (h >= '0' && h <= '9') cp |= static_cast<unsigned int>(h - '0');
                                else if (h >= 'a' && h <= 'f') cp |= static_cast<unsigned int>(h - 'a' + 10);
                                else if (h >= 'A' && h <= 'F') cp |= static_cast<unsigned int>(h - 'A' + 10);
                            }
                            pos += 4;
                            if (cp < 0x80u) {
                                out.push_back(static_cast<char>(cp));
                            } else if (cp < 0x800u) {
                                out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
                                out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                            } else {
                                out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
                                out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                                out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                            }
                        }
                        break;
                    }
                    default: out.push_back(e); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool ParseBool(bool& out) {
        SkipWs();
        if (s.compare(pos, 4, "true") == 0) { pos += 4; out = true; return true; }
        if (s.compare(pos, 5, "false") == 0) { pos += 5; out = false; return true; }
        return false;
    }

    bool ParseUInt64(uint64_t& out) {
        SkipWs();
        if (pos >= s.size() || !std::isdigit(static_cast<unsigned char>(s[pos]))) return false;
        uint64_t val = 0;
        while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) {
            val = val * 10ULL + static_cast<uint64_t>(s[pos] - '0');
            ++pos;
        }
        out = val;
        return true;
    }

    bool SkipValue(int depth = 0) {
        if (depth > 32) return false;
        SkipWs();
        if (pos >= s.size()) return false;
        char c = s[pos];
        if (c == '"') {
            std::string dummy;
            return ParseString(dummy);
        }
        if (c == '{') {
            ++pos;
            SkipWs();
            if (pos < s.size() && s[pos] == '}') { ++pos; return true; }
            while (pos < s.size()) {
                std::string k;
                if (!ParseString(k)) return false;
                if (!Consume(':')) return false;
                if (!SkipValue(depth + 1)) return false;
                SkipWs();
                if (Consume(',')) continue;
                if (Consume('}')) return true;
                return false;
            }
            return false;
        }
        if (c == '[') {
            ++pos;
            SkipWs();
            if (pos < s.size() && s[pos] == ']') { ++pos; return true; }
            while (pos < s.size()) {
                if (!SkipValue(depth + 1)) return false;
                SkipWs();
                if (Consume(',')) continue;
                if (Consume(']')) return true;
                return false;
            }
            return false;
        }
        // number, true, false, null
        while (pos < s.size() && s[pos] != ',' && s[pos] != '}' && s[pos] != ']' &&
               s[pos] != ' ' && s[pos] != '\t' && s[pos] != '\r' && s[pos] != '\n') {
            ++pos;
        }
        return true;
    }
};

struct ParsedAsset {
    std::wstring name;
    std::wstring downloadUrl;
    uint64_t     sizeBytes = 0;
};

struct ParsedRelease {
    std::wstring             tagName;
    std::wstring             htmlUrl;
    std::wstring             publishedAt;
    bool                     draft      = false;
    bool                     prerelease = false;
    std::vector<ParsedAsset> assets;
};

bool ParseAssetObject(JsonScanner& js, ParsedAsset& out) {
    if (!js.Consume('{')) return false;
    js.SkipWs();
    if (js.Consume('}')) return true;
    while (js.pos < js.s.size()) {
        std::string key;
        if (!js.ParseString(key)) return false;
        if (!js.Consume(':')) return false;
        if (key == "name") {
            std::string v;
            if (js.ParseString(v)) out.name = Utf8ToWide(v);
            else if (!js.SkipValue()) return false;
        } else if (key == "browser_download_url") {
            std::string v;
            if (js.ParseString(v)) out.downloadUrl = Utf8ToWide(v);
            else if (!js.SkipValue()) return false;
        } else if (key == "size") {
            uint64_t sz = 0;
            if (js.ParseUInt64(sz)) out.sizeBytes = sz;
            else if (!js.SkipValue()) return false;
        } else {
            if (!js.SkipValue()) return false;
        }
        if (js.Consume(',')) continue;
        if (js.Consume('}')) return true;
        return false;
    }
    return false;
}

bool ParseReleaseObject(JsonScanner& js, ParsedRelease& out) {
    if (!js.Consume('{')) return false;
    js.SkipWs();
    if (js.Consume('}')) return true;
    while (js.pos < js.s.size()) {
        std::string key;
        if (!js.ParseString(key)) return false;
        if (!js.Consume(':')) return false;
        if (key == "tag_name") {
            std::string v;
            if (js.ParseString(v)) out.tagName = Utf8ToWide(v);
            else if (!js.SkipValue()) return false;
        } else if (key == "html_url") {
            std::string v;
            if (js.ParseString(v)) out.htmlUrl = Utf8ToWide(v);
            else if (!js.SkipValue()) return false;
        } else if (key == "published_at") {
            std::string v;
            if (js.ParseString(v)) out.publishedAt = Utf8ToWide(v);
            else if (!js.SkipValue()) return false;
        } else if (key == "draft") {
            bool b = false;
            if (js.ParseBool(b)) out.draft = b;
            else if (!js.SkipValue()) return false;
        } else if (key == "prerelease") {
            bool b = false;
            if (js.ParseBool(b)) out.prerelease = b;
            else if (!js.SkipValue()) return false;
        } else if (key == "assets") {
            if (js.Consume('[')) {
                js.SkipWs();
                if (!js.Consume(']')) {
                    while (js.pos < js.s.size()) {
                        ParsedAsset asset;
                        if (!ParseAssetObject(js, asset)) return false;
                        out.assets.push_back(std::move(asset));
                        if (js.Consume(',')) continue;
                        if (js.Consume(']')) break;
                        return false;
                    }
                }
            } else if (!js.SkipValue()) {
                return false;
            }
        } else {
            if (!js.SkipValue()) return false;
        }
        if (js.Consume(',')) continue;
        if (js.Consume('}')) return true;
        return false;
    }
    return false;
}

// ============================================================================
// WinHTTP HTTPS Fetch Helper (System Proxy + Redirects + Streaming)
// ============================================================================
bool WinHttpGetInternal(
    const std::wstring& fullUrl,
    const wchar_t* acceptHeader,
    std::string* outMemoryBody,
    HANDLE hOutputFile,
    std::wstring& outError,
    const DownloadProgressCallback& onProgress = nullptr,
    DWORD timeoutMs = 10000)
{
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t hostBuf[256]{};
    wchar_t pathBuf[2048]{};
    uc.lpszHostName     = hostBuf;
    uc.dwHostNameLength = _countof(hostBuf);
    uc.lpszUrlPath      = pathBuf;
    uc.dwUrlPathLength  = _countof(pathBuf);

    if (!WinHttpCrackUrl(fullUrl.c_str(), static_cast<DWORD>(fullUrl.size()), 0, &uc)) {
        outError = L"Invalid URL: " + fullUrl;
        return false;
    }
    if (uc.nScheme != INTERNET_SCHEME_HTTPS) {
        outError = L"Only HTTPS URLs are permitted for saeot updates.";
        return false;
    }

    std::wstring userAgent = std::wstring(L"saeot/") + kAppVersionW;
    HINTERNET hSession = WinHttpOpen(
        userAgent.c_str(),
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0);
    if (!hSession) {
        outError = L"WinHttpOpen failed (Win32 " + std::to_wstring(GetLastError()) + L")";
        return false;
    }

    const DWORD effTimeout = (timeoutMs >= 500u) ? timeoutMs : 500u;
    const DWORD recvTimeout = (hOutputFile != INVALID_HANDLE_VALUE) ? std::max<DWORD>(effTimeout, 30000u) : effTimeout;
    WinHttpSetTimeouts(hSession, static_cast<int>(effTimeout), static_cast<int>(effTimeout),
                       static_cast<int>(effTimeout), static_cast<int>(recvTimeout));
    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hSession, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

    HINTERNET hConnect = WinHttpConnect(hSession, hostBuf, uc.nPort, 0);
    if (!hConnect) {
        DWORD err = GetLastError();
        WinHttpCloseHandle(hSession);
        outError = L"WinHttpConnect failed (Win32 " + std::to_wstring(err) + L")";
        return false;
    }

    HINTERNET hRequest = WinHttpOpenRequest(
        hConnect, L"GET", pathBuf, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!hRequest) {
        DWORD err = GetLastError();
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        outError = L"WinHttpOpenRequest failed (Win32 " + std::to_wstring(err) + L")";
        return false;
    }

    std::wstring hdrs;
    if (acceptHeader && acceptHeader[0]) {
        hdrs = std::wstring(L"Accept: ") + acceptHeader + L"\r\n";
    }
    BOOL sent = WinHttpSendRequest(
        hRequest,
        hdrs.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : hdrs.c_str(),
        hdrs.empty() ? 0u : static_cast<DWORD>(hdrs.size()),
        WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
    if (!sent || !WinHttpReceiveResponse(hRequest, nullptr)) {
        DWORD err = GetLastError();
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        outError = L"Network request failed (Win32 " + std::to_wstring(err) + L")";
        return false;
    }

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
    if (statusCode < 200 || statusCode >= 300) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        outError = L"HTTP " + std::to_wstring(statusCode);
        return false;
    }

    uint64_t totalLen = 0;
    wchar_t lenBuf[64]{};
    DWORD lenBufBytes = sizeof(lenBuf);
    if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CONTENT_LENGTH,
                            WINHTTP_HEADER_NAME_BY_INDEX, lenBuf, &lenBufBytes, WINHTTP_NO_HEADER_INDEX)) {
        totalLen = _wcstoui64(lenBuf, nullptr, 10);
    }

    uint64_t totalRead = 0;
    std::vector<char> buf(65536);
    bool readOk = true;
    while (true) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(hRequest, &avail)) {
            outError = L"WinHttpQueryDataAvailable failed (Win32 " + std::to_wstring(GetLastError()) + L")";
            readOk = false;
            break;
        }
        if (avail == 0) break;

        DWORD toRead = static_cast<DWORD>(std::min<DWORD>(avail, static_cast<DWORD>(buf.size())));
        DWORD bytesRead = 0;
        if (!WinHttpReadData(hRequest, buf.data(), toRead, &bytesRead)) {
            outError = L"WinHttpReadData failed (Win32 " + std::to_wstring(GetLastError()) + L")";
            readOk = false;
            break;
        }
        if (bytesRead == 0) break;

        if (outMemoryBody) {
            if (outMemoryBody->size() + bytesRead > 8u * 1024u * 1024u) {
                outError = L"API response exceeded 8 MB safety limit";
                readOk = false;
                break;
            }
            outMemoryBody->append(buf.data(), bytesRead);
        }
        if (hOutputFile != INVALID_HANDLE_VALUE) {
            DWORD written = 0;
            if (!WriteFile(hOutputFile, buf.data(), bytesRead, &written, nullptr) || written != bytesRead) {
                outError = L"Failed writing downloaded installer to disk (Win32 " + std::to_wstring(GetLastError()) + L")";
                readOk = false;
                break;
            }
        }
        totalRead += bytesRead;
        if (onProgress) {
            onProgress(totalRead, totalLen);
        }
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return readOk;
}

bool IsSelfOrSaeotProcessName(const std::wstring& lowerName) noexcept {
    return lowerName == L"saeot_svc.exe" ||
           lowerName == L"saeot_tray.exe" ||
           lowerName == L"saeot_cli.exe" ||
           lowerName == L"saeot_setup.exe" ||
           lowerName == L"saeot_helper32.exe" ||
           lowerName == L"saeot_tests.exe";
}

bool IsSaeotHookModuleName(const std::wstring& modLower, std::wstring& outArch) {
    if (modLower.rfind(L"saeot_hook64.dll", 0) == 0) {
        outArch = L"x64";
        return true;
    }
    if (modLower.rfind(L"saeot_hook32.dll", 0) == 0) {
        outArch = L"x86";
        return true;
    }
    if (modLower.rfind(L"saeot_hookarm64.dll", 0) == 0) {
        outArch = L"arm64";
        return true;
    }
    return false;
}

uint64_t QueryProcessCreateTime100ns(DWORD pid) noexcept {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return 0;
    FILETIME createFt{}, exitFt{}, kernFt{}, userFt{};
    uint64_t result = 0;
    if (GetProcessTimes(h, &createFt, &exitFt, &kernFt, &userFt)) {
        ULARGE_INTEGER u{};
        u.LowPart  = createFt.dwLowDateTime;
        u.HighPart = createFt.dwHighDateTime;
        result = u.QuadPart;
    }
    CloseHandle(h);
    return result;
}

std::unordered_map<DWORD, std::wstring> CollectVisibleWindowTitlesByPid() {
    struct Ctx {
        std::unordered_map<DWORD, std::wstring> titles;
    } ctx;

    EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        if (!IsWindowVisible(hwnd)) return TRUE;
        if (GetWindow(hwnd, GW_OWNER) != nullptr) return TRUE;
        wchar_t title[256]{};
        int len = GetWindowTextW(hwnd, title, _countof(title));
        if (len <= 0) return TRUE;
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid > 4) {
            auto* c = reinterpret_cast<Ctx*>(lp);
            auto it = c->titles.find(pid);
            if (it == c->titles.end() || it->second.empty()) {
                c->titles[pid] = std::wstring(title, static_cast<size_t>(len));
            }
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));

    return ctx.titles;
}

std::wstring GetPendingUpgradeReportUserFallbackPath() {
    return GetSaeotUserDataDir() + L"\\pending_upgrade_report.ini";
}

std::wstring GetUpdateCacheIniPath() {
    return GetSaeotUserDataDir() + L"\\update_cache.ini";
}

uint64_t GetCurrentUtcSeconds() noexcept {
    FILETIME ft{};
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER u{};
    u.LowPart  = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return u.QuadPart / 10000000ULL;
}

std::vector<std::wstring> SplitDotIdentifiers(const std::wstring& pre) {
    std::vector<std::wstring> parts;
    size_t start = 0;
    while (start <= pre.size()) {
        size_t dot = pre.find(L'.', start);
        if (dot == std::wstring::npos) {
            parts.push_back(ToLowerW(pre.substr(start)));
            break;
        }
        parts.push_back(ToLowerW(pre.substr(start, dot - start)));
        start = dot + 1;
    }
    return parts;
}

bool IsAllDigitsW(const std::wstring& s) noexcept {
    if (s.empty()) return false;
    for (wchar_t c : s) {
        if (!std::iswdigit(c)) return false;
    }
    return true;
}

int ComparePreReleaseIds(const std::wstring& aPre, const std::wstring& bPre) {
    if (aPre.empty() && bPre.empty()) return 0;
    if (aPre.empty()) return -1;
    if (bPre.empty()) return 1;
    const auto pa = SplitDotIdentifiers(aPre);
    const auto pb = SplitDotIdentifiers(bPre);
    const size_t n = std::min(pa.size(), pb.size());
    for (size_t i = 0; i < n; ++i) {
        if (pa[i] == pb[i]) continue;
        const bool aNum = IsAllDigitsW(pa[i]);
        const bool bNum = IsAllDigitsW(pb[i]);
        if (aNum && bNum) {
            const uint64_t av = _wcstoui64(pa[i].c_str(), nullptr, 10);
            const uint64_t bv = _wcstoui64(pb[i].c_str(), nullptr, 10);
            if (av != bv) return (av < bv) ? -1 : 1;
        } else if (aNum != bNum) {
            return aNum ? -1 : 1; // SemVer 2.0.0: numeric identifiers have lower precedence than non-numeric
        } else {
            return (pa[i] < pb[i]) ? -1 : 1;
        }
    }
    if (pa.size() != pb.size()) return (pa.size() < pb.size()) ? -1 : 1;
    return 0;
}

} // namespace

const wchar_t* GetUpdaterArchTagW() noexcept {
#if defined(_M_ARM64) || defined(__aarch64__)
    return L"arm64";
#elif defined(_WIN64)
    return L"x64";
#else
    return L"x86";
#endif
}

SaeotSemVer ParseSemVer(const std::wstring& verStr) noexcept {
    SaeotSemVer out{};
    if (verStr.empty()) return out;

    size_t i = 0;
    while (i < verStr.size() && std::iswspace(verStr[i])) ++i;
    if (i < verStr.size() && (verStr[i] == L'v' || verStr[i] == L'V')) ++i;

    auto readInt = [&](int& dest) -> bool {
        if (i >= verStr.size() || !std::iswdigit(verStr[i])) return false;
        int val = 0;
        while (i < verStr.size() && std::iswdigit(verStr[i])) {
            val = val * 10 + static_cast<int>(verStr[i] - L'0');
            ++i;
        }
        dest = val;
        return true;
    };

    if (!readInt(out.major)) return out;
    if (i < verStr.size() && verStr[i] == L'.') {
        ++i;
        if (!readInt(out.minor)) return out;
    }
    if (i < verStr.size() && verStr[i] == L'.') {
        ++i;
        if (!readInt(out.patch)) return out;
    }
    if (i < verStr.size() && verStr[i] == L'-') {
        out.isPreRelease = true;
        ++i;
        size_t endPre = i;
        while (endPre < verStr.size() && verStr[endPre] != L'+' && !std::iswspace(verStr[endPre])) {
            ++endPre;
        }
        out.preRelease = verStr.substr(i, endPre - i);
    }
    out.valid = true;
    return out;
}

int CompareSemVer(const SaeotSemVer& a, const SaeotSemVer& b) noexcept {
    if (a.major != b.major) return (a.major < b.major) ? -1 : 1;
    if (a.minor != b.minor) return (a.minor < b.minor) ? -1 : 1;
    if (a.patch != b.patch) return (a.patch < b.patch) ? -1 : 1;
    if (a.isPreRelease != b.isPreRelease) {
        return a.isPreRelease ? -1 : 1; // Stable > prerelease for same numeric version
    }
    if (a.isPreRelease && b.isPreRelease) {
        return ComparePreReleaseIds(a.preRelease, b.preRelease);
    }
    return 0;
}

bool ParseGitHubReleasesJson(
    const std::string& jsonUtf8,
    const std::wstring& currentVersion,
    const std::wstring& archTag,
    UpdateCheckResult& outResult,
    SaeotUpdateChannel channel,
    bool currentIsPreReleaseOverride)
{
    outResult = {};
    outResult.channel = channel;
    outResult.currentVersion = currentVersion;

    JsonScanner js{ jsonUtf8, 0 };
    if (!js.Consume('[')) {
        outResult.errorMessage = L"Unexpected GitHub Releases JSON format";
        return false;
    }

    std::vector<ParsedRelease> releases;
    js.SkipWs();
    if (!js.Consume(']')) {
        while (js.pos < js.s.size()) {
            ParsedRelease rel;
            if (!ParseReleaseObject(js, rel)) {
                outResult.errorMessage = L"Failed parsing GitHub Releases JSON entry";
                return false;
            }
            if (!rel.draft && !rel.tagName.empty()) {
                releases.push_back(std::move(rel));
            }
            if (js.Consume(',')) continue;
            if (js.Consume(']')) break;
            outResult.errorMessage = L"Malformed GitHub Releases JSON array";
            return false;
        }
    }

    if (releases.empty()) {
        outResult.ok = true;
        outResult.updateAvailable = false;
        return true;
    }

    const std::wstring setupSuffixLower = L"-win11-" + ToLowerW(archTag) + L"-setup.exe";

    const ParsedRelease* bestRel = nullptr;
    SaeotSemVer bestVer{};
    bool bestIsPre = false;
    const ParsedAsset* bestSetupAsset = nullptr;
    const ParsedAsset* bestShaAsset = nullptr;

    for (const auto& rel : releases) {
        SaeotSemVer sv = ParseSemVer(rel.tagName);
        if (!sv.valid) continue;

        const bool relIsPre = rel.prerelease || sv.isPreRelease;
        sv.isPreRelease = relIsPre;

        // Release channel strictly accepts ONLY stable (non-prerelease) releases.
        // Beta channel accepts BOTH release (stable) and beta (unstable) releases and picks highest SemVer.
        if (channel == kUpdateChannelRelease && relIsPre) {
            continue;
        }

        const ParsedAsset* foundSetup = nullptr;
        const ParsedAsset* foundSha = nullptr;
        for (const auto& asset : rel.assets) {
            std::wstring lower = ToLowerW(asset.name);
            if (!foundSetup && lower.size() >= setupSuffixLower.size() &&
                lower.compare(lower.size() - setupSuffixLower.size(), setupSuffixLower.size(), setupSuffixLower) == 0) {
                foundSetup = &asset;
            }
            if (!foundSha && lower == L"sha256sums.txt") {
                foundSha = &asset;
            }
        }

        // Prefer releases with a matching setup installer asset; compare SemVer 2.0 numerically
        const bool betterAssetMatch = (foundSetup != nullptr && bestSetupAsset == nullptr);
        const bool sameAssetClass   = ((foundSetup != nullptr) == (bestSetupAsset != nullptr));
        if (!bestRel || betterAssetMatch || (sameAssetClass && CompareSemVer(sv, bestVer) > 0)) {
            bestRel        = &rel;
            bestVer        = sv;
            bestIsPre      = relIsPre;
            bestSetupAsset = foundSetup;
            bestShaAsset   = foundSha;
        }
    }

    if (!bestRel) {
        // Valid GitHub response, simply no release published on this channel yet (e.g. Release channel)
        outResult.ok = true;
        outResult.updateAvailable = false;
        return true;
    }

    outResult.ok                 = true;
    outResult.latestIsPreRelease = bestIsPre;
    outResult.latestTag          = bestRel->tagName;
    outResult.latestVersion      = std::to_wstring(bestVer.major) + L"." +
                                   std::to_wstring(bestVer.minor) + L"." +
                                   std::to_wstring(bestVer.patch);
    if (bestVer.isPreRelease && !bestVer.preRelease.empty()) {
        outResult.latestVersion += L"-" + bestVer.preRelease;
    }
    outResult.publishedAt    = (bestRel->publishedAt.size() >= 10)
        ? bestRel->publishedAt.substr(0, 10)
        : bestRel->publishedAt;
    outResult.releaseUrl     = bestRel->htmlUrl;
    if (bestSetupAsset) {
        outResult.setupAssetName   = bestSetupAsset->name;
        outResult.setupDownloadUrl = bestSetupAsset->downloadUrl;
        outResult.setupSizeBytes   = bestSetupAsset->sizeBytes;
    }
    if (bestShaAsset) {
        outResult.sha256SumsUrl = bestShaAsset->downloadUrl;
    }

    SaeotSemVer curVer = ParseSemVer(currentVersion);
    if (curVer.valid) {
        if (currentIsPreReleaseOverride) {
            curVer.isPreRelease = true;
        }
        const int cmp = CompareSemVer(bestVer, curVer);
        if (channel == kUpdateChannelRelease) {
            // Release channel: strictly targets the latest stable Release.
            // If currently running a Beta/pre-release build, ALWAYS allow installing
            // the latest stable Release — even when the latest Release has a lower
            // numeric version than the installed Beta (e.g., 1.8.1-beta.1 -> v1.8.0).
            if (curVer.isPreRelease) {
                outResult.updateAvailable = true;
                outResult.isChannelSwitch = (cmp < 0);
            } else {
                outResult.updateAvailable = (cmp > 0);
                outResult.isChannelSwitch = false;
            }
        } else {
            // Beta channel: targets the single highest SemVer across BOTH Release & Beta.
            outResult.updateAvailable = (cmp > 0);
            outResult.isChannelSwitch = false;
        }
    }

    return true;
}

void SaveCachedUpdateCheck(const UpdateCheckResult& result) {
    if (!result.ok) return;
    ScopedNamedMutex lock(kMutexUpdateCacheName, 5000);
    const std::wstring path = GetUpdateCacheIniPath();
    const std::wstring sec = (result.channel == kUpdateChannelBeta) ? L"Channel_beta" : L"Channel_release";
    const uint64_t nowSec = GetCurrentUtcSeconds();

    wchar_t tmpSuffix[64]{};
    swprintf_s(tmpSuffix, L".tmp.%lu.%lu", GetCurrentProcessId(), GetCurrentThreadId());
    const std::wstring tmpPath = path + tmpSuffix;
    DeleteFileW(tmpPath.c_str());
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
        CopyFileW(path.c_str(), tmpPath.c_str(), FALSE);
    }

    auto writeAll = [&](const std::wstring& target) {
        wchar_t numBuf[64]{};
        swprintf_s(numBuf, L"%llu", static_cast<unsigned long long>(nowSec));
        WritePrivateProfileStringW(sec.c_str(), L"CheckedUtcSec", numBuf, target.c_str());
        WritePrivateProfileStringW(sec.c_str(), L"CurrentVersion", result.currentVersion.c_str(), target.c_str());
        WritePrivateProfileStringW(sec.c_str(), L"UpdateAvailable", result.updateAvailable ? L"1" : L"0", target.c_str());
        WritePrivateProfileStringW(sec.c_str(), L"IsChannelSwitch", result.isChannelSwitch ? L"1" : L"0", target.c_str());
        WritePrivateProfileStringW(sec.c_str(), L"LatestIsPreRelease", result.latestIsPreRelease ? L"1" : L"0", target.c_str());
        WritePrivateProfileStringW(sec.c_str(), L"LatestTag", result.latestTag.c_str(), target.c_str());
        WritePrivateProfileStringW(sec.c_str(), L"LatestVersion", result.latestVersion.c_str(), target.c_str());
        WritePrivateProfileStringW(sec.c_str(), L"PublishedAt", result.publishedAt.c_str(), target.c_str());
        WritePrivateProfileStringW(sec.c_str(), L"ReleaseUrl", result.releaseUrl.c_str(), target.c_str());
        WritePrivateProfileStringW(sec.c_str(), L"SetupAssetName", result.setupAssetName.c_str(), target.c_str());
        WritePrivateProfileStringW(sec.c_str(), L"SetupDownloadUrl", result.setupDownloadUrl.c_str(), target.c_str());
        swprintf_s(numBuf, L"%llu", static_cast<unsigned long long>(result.setupSizeBytes));
        WritePrivateProfileStringW(sec.c_str(), L"SetupSizeBytes", numBuf, target.c_str());
        WritePrivateProfileStringW(sec.c_str(), L"Sha256SumsUrl", result.sha256SumsUrl.c_str(), target.c_str());
        WritePrivateProfileStringW(nullptr, nullptr, nullptr, target.c_str());
    };

    writeAll(tmpPath);
    if (MoveFileExW(tmpPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        WritePrivateProfileStringW(nullptr, nullptr, nullptr, path.c_str());
    } else {
        DeleteFileW(tmpPath.c_str());
        writeAll(path);
    }
}

bool LoadCachedUpdateCheck(
    SaeotUpdateChannel channel,
    uint64_t maxAgeSeconds,
    UpdateCheckResult& outResult)
{
    ScopedNamedMutex lock(kMutexUpdateCacheName, 5000);
    outResult = {};
    outResult.channel = channel;
    outResult.currentVersion = kAppVersionW;

    const std::wstring path = GetUpdateCacheIniPath();
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        return false;
    }

    const std::wstring sec = (channel == kUpdateChannelBeta) ? L"Channel_beta" : L"Channel_release";
    auto readStr = [&](const wchar_t* key) -> std::wstring {
        wchar_t buf[1024]{};
        DWORD n = GetPrivateProfileStringW(sec.c_str(), key, L"", buf, _countof(buf), path.c_str());
        return std::wstring(buf, n);
    };

    const std::wstring tsStr = readStr(L"CheckedUtcSec");
    if (tsStr.empty()) return false;
    const uint64_t checkedSec = _wcstoui64(tsStr.c_str(), nullptr, 10);
    const uint64_t nowSec = GetCurrentUtcSeconds();
    if (checkedSec == 0 || nowSec < checkedSec || (nowSec - checkedSec) > maxAgeSeconds) {
        return false;
    }

    const std::wstring cachedCur = readStr(L"CurrentVersion");
    if (_wcsicmp(cachedCur.c_str(), kAppVersionW) != 0) {
        return false; // Installed version changed since cache was written
    }

    outResult.ok                 = true;
    outResult.updateAvailable    = (GetPrivateProfileIntW(sec.c_str(), L"UpdateAvailable", 0, path.c_str()) != 0);
    outResult.isChannelSwitch    = (GetPrivateProfileIntW(sec.c_str(), L"IsChannelSwitch", 0, path.c_str()) != 0);
    outResult.latestIsPreRelease = (GetPrivateProfileIntW(sec.c_str(), L"LatestIsPreRelease", 0, path.c_str()) != 0);
    outResult.latestTag          = readStr(L"LatestTag");
    outResult.latestVersion      = readStr(L"LatestVersion");
    outResult.publishedAt        = readStr(L"PublishedAt");
    outResult.releaseUrl         = readStr(L"ReleaseUrl");
    outResult.setupAssetName     = readStr(L"SetupAssetName");
    outResult.setupDownloadUrl   = readStr(L"SetupDownloadUrl");
    const std::wstring szStr     = readStr(L"SetupSizeBytes");
    outResult.setupSizeBytes     = szStr.empty() ? 0ULL : _wcstoui64(szStr.c_str(), nullptr, 10);
    outResult.sha256SumsUrl      = readStr(L"Sha256SumsUrl");
    return true;
}

void ClearCachedUpdateCheck() {
    ScopedNamedMutex lock(kMutexUpdateCacheName, 5000);
    const std::wstring path = GetUpdateCacheIniPath();
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, path.c_str());
    DeleteFileW(path.c_str());
}

UpdateCheckResult CheckForLatestRelease(SaeotUpdateChannel channel, DWORD timeoutMs) {
    UpdateCheckResult res{};
    res.channel = channel;
    res.currentVersion = kAppVersionW;

    std::string body;
    std::wstring err;
    std::wstring url = std::wstring(L"https://") + kGitHubApiHost + kGitHubReleasesUri;
    if (!WinHttpGetInternal(url, L"application/vnd.github+json", &body, INVALID_HANDLE_VALUE, err, nullptr, timeoutMs)) {
        res.ok = false;
        res.errorMessage = err;
        return res;
    }

    if (ParseGitHubReleasesJson(body, kAppVersionW, GetUpdaterArchTagW(), res, channel, kAppIsBetaBuild) && res.ok) {
        SaveCachedUpdateCheck(res);
    }
    return res;
}

UpdateCheckResult CheckForUpdateCachedOrQuick(
    SaeotUpdateChannel channel,
    uint64_t maxAgeSeconds,
    DWORD quickTimeoutMs)
{
    UpdateCheckResult cached{};
    if (LoadCachedUpdateCheck(channel, maxAgeSeconds, cached)) {
        return cached;
    }
    return CheckForLatestRelease(channel, quickTimeoutMs);
}

std::wstring ExtractSha256ForAsset(const std::string& shaSumsText, const std::wstring& assetFileName) {
    const std::wstring targetLower = ToLowerW(assetFileName);
    if (targetLower.empty()) return {};

    std::istringstream iss(shaSumsText);
    std::string line;
    while (std::getline(iss, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' ' || line.back() == '\t')) {
            line.pop_back();
        }
        size_t i = 0;
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        if (i + 64 > line.size()) continue;

        bool hexOk = true;
        std::wstring hashLower;
        hashLower.reserve(64);
        for (size_t k = 0; k < 64; ++k) {
            unsigned char ch = static_cast<unsigned char>(line[i + k]);
            if (!std::isxdigit(ch)) { hexOk = false; break; }
            hashLower.push_back(static_cast<wchar_t>(std::tolower(ch)));
        }
        if (!hexOk) continue;

        size_t p = i + 64;
        while (p < line.size() && (line[p] == ' ' || line[p] == '\t' || line[p] == '*')) ++p;
        if (p >= line.size()) continue;

        std::wstring fname = Utf8ToWide(line.substr(p));
        size_t sl = fname.find_last_of(L"\\/");
        if (sl != std::wstring::npos) fname = fname.substr(sl + 1);
        if (ToLowerW(fname) == targetLower) {
            return hashLower;
        }
    }
    return {};
}

bool ComputeFileSha256Hex(const std::wstring& filePath, std::wstring& outHex) {
    outHex.clear();
    HANDLE hFile = CreateFileW(filePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;

    BCRYPT_ALG_HANDLE hAlg = nullptr;
    BCRYPT_HASH_HANDLE hHash = nullptr;
    bool ok = false;

    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0) {
        DWORD objLen = 0, cbData = 0, hashLen = 0;
        if (BCryptGetProperty(hAlg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &cbData, 0) >= 0 &&
            BCryptGetProperty(hAlg, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hashLen), sizeof(hashLen), &cbData, 0) >= 0 &&
            hashLen == 32u) {
            std::vector<UCHAR> hashObj(objLen);
            if (BCryptCreateHash(hAlg, &hHash, hashObj.data(), objLen, nullptr, 0, 0) >= 0) {
                std::vector<UCHAR> buf(65536);
                bool readOk = true;
                while (true) {
                    DWORD rd = 0;
                    if (!ReadFile(hFile, buf.data(), static_cast<DWORD>(buf.size()), &rd, nullptr)) {
                        readOk = false;
                        break;
                    }
                    if (rd == 0) break;
                    if (BCryptHashData(hHash, buf.data(), rd, 0) < 0) {
                        readOk = false;
                        break;
                    }
                }
                if (readOk) {
                    UCHAR digest[32]{};
                    if (BCryptFinishHash(hHash, digest, sizeof(digest), 0) >= 0) {
                        static constexpr wchar_t kHex[] = L"0123456789abcdef";
                        outHex.reserve(64);
                        for (UCHAR b : digest) {
                            outHex.push_back(kHex[(b >> 4) & 0x0Fu]);
                            outHex.push_back(kHex[b & 0x0Fu]);
                        }
                        ok = true;
                    }
                }
                BCryptDestroyHash(hHash);
            }
        }
        BCryptCloseAlgorithmProvider(hAlg, 0);
    }

    CloseHandle(hFile);
    return ok;
}

bool DownloadAndVerifyUpgradeInstaller(
    const UpdateCheckResult& info,
    std::wstring& outLocalInstallerPath,
    std::wstring& outError,
    const DownloadProgressCallback& onProgress)
{
    outLocalInstallerPath.clear();
    outError.clear();

    if (IsNamedMutexPresent(kMutexSetupInstanceName)) {
        outError = L"Another saeot installer is already running.";
        return false;
    }

    // Prevent concurrent downloads across Tray GUI and CLI (same-thread reentrant if caller already holds it).
    ScopedNamedMutex upgradeLock;
    if (!upgradeLock.TryAcquire(kMutexUpgradeOpName)) {
        outError = L"Another saeot upgrade is already in progress.";
        return false;
    }

    if (info.setupDownloadUrl.empty() || info.setupAssetName.empty()) {
        outError = L"No compatible installer asset found for this architecture.";
        return false;
    }

    wchar_t tmpDir[MAX_PATH]{};
    if (GetTempPathW(MAX_PATH, tmpDir) == 0) {
        outError = L"Failed to resolve temporary directory.";
        return false;
    }

    std::wstring upgradeDir = std::wstring(tmpDir) + L"saeot-upgrade";
    CreateDirectoryW(upgradeDir.c_str(), nullptr);

    // Strip any path separators defensively from asset name
    std::wstring safeName = info.setupAssetName;
    size_t sl = safeName.find_last_of(L"\\/");
    if (sl != std::wstring::npos) safeName = safeName.substr(sl + 1);

    std::wstring dstPath = upgradeDir + L"\\" + safeName;
    wchar_t partSuffix[64]{};
    swprintf_s(partSuffix, L".part.%lu.%lu.%llu",
        GetCurrentProcessId(), GetCurrentThreadId(), static_cast<unsigned long long>(GetTickCount64()));
    std::wstring partPath = dstPath + partSuffix;
    DeleteFileW(partPath.c_str());

    HANDLE hFile = CreateFileW(partPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        outError = L"Failed to create download file (Win32 " + std::to_wstring(GetLastError()) + L")";
        return false;
    }

    bool dlOk = WinHttpGetInternal(info.setupDownloadUrl, L"application/octet-stream", nullptr, hFile, outError, onProgress);
    CloseHandle(hFile);
    if (!dlOk) {
        DeleteFileW(partPath.c_str());
        return false;
    }

    // Verify SHA-256 against SHA256SUMS.txt if published on the release
    if (!info.sha256SumsUrl.empty()) {
        std::string shaBody;
        std::wstring shaErr;
        if (WinHttpGetInternal(info.sha256SumsUrl, L"text/plain", &shaBody, INVALID_HANDLE_VALUE, shaErr)) {
            std::wstring expectedHex = ExtractSha256ForAsset(shaBody, safeName);
            if (!expectedHex.empty()) {
                std::wstring actualHex;
                if (!ComputeFileSha256Hex(partPath, actualHex) || _wcsicmp(actualHex.c_str(), expectedHex.c_str()) != 0) {
                    DeleteFileW(partPath.c_str());
                    outError = L"SHA-256 integrity verification failed for " + safeName;
                    return false;
                }
            }
        }
    }

    if (!MoveFileExW(partPath.c_str(), dstPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        // If dstPath is temporarily locked by a closing installer/AV scan, move to a unique executable name instead!
        size_t dot = safeName.find_last_of(L'.');
        std::wstring altName = (dot != std::wstring::npos)
            ? (safeName.substr(0, dot) + L"_" + std::to_wstring(GetCurrentProcessId()) + safeName.substr(dot))
            : (safeName + L"_" + std::to_wstring(GetCurrentProcessId()) + L".exe");
        std::wstring altPath = upgradeDir + L"\\" + altName;
        if (!MoveFileExW(partPath.c_str(), altPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            DeleteFileW(partPath.c_str());
            outError = L"Failed to finalize downloaded installer file.";
            return false;
        }
        dstPath = altPath;
    }

    outLocalInstallerPath = dstPath;
    return true;
}

std::vector<HookedProcessEntry> EnumerateHookedProcesses() {
    std::vector<HookedProcessEntry> out;
    const auto winTitles = CollectVisibleWindowTitlesByPid();
    const DWORD selfPid = GetCurrentProcessId();

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return out;

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            const DWORD pid = pe.th32ProcessID;
            if (pid <= 4 || pid == selfPid) continue;

            std::wstring procName(pe.szExeFile);
            std::wstring procLower = ToLowerW(procName);
            if (IsSelfOrSaeotProcessName(procLower)) continue;

            HANDLE modSnap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
            if (modSnap == INVALID_HANDLE_VALUE) continue;

            std::wstring hookArch;
            bool hasHook = false;
            MODULEENTRY32W me{};
            me.dwSize = sizeof(me);
            if (Module32FirstW(modSnap, &me)) {
                do {
                    std::wstring modLower = ToLowerW(me.szModule);
                    if (IsSaeotHookModuleName(modLower, hookArch)) {
                        hasHook = true;
                        break;
                    }
                } while (Module32NextW(modSnap, &me));
            }
            CloseHandle(modSnap);

            if (!hasHook) continue;

            HookedProcessEntry entry{};
            entry.pid            = pid;
            entry.createTime100ns = QueryProcessCreateTime100ns(pid);
            entry.procName       = procName;
            entry.arch           = hookArch;
            GetProcessFullImagePath(pid, entry.imagePath);
            auto wit = winTitles.find(pid);
            if (wit != winTitles.end()) {
                entry.windowTitle = wit->second;
            }
            out.push_back(std::move(entry));
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);

    std::sort(out.begin(), out.end(), [](const HookedProcessEntry& a, const HookedProcessEntry& b) {
        // Processes with visible window titles first, then alphabetical by process name, then PID
        const bool aVis = !a.windowTitle.empty();
        const bool bVis = !b.windowTitle.empty();
        if (aVis != bVis) return aVis > bVis;
        int cmp = _wcsicmp(a.procName.c_str(), b.procName.c_str());
        if (cmp != 0) return cmp < 0;
        return a.pid < b.pid;
    });
    return out;
}

std::vector<HookedProcessEntry> FilterStillRunningHookedProcesses(
    const std::vector<HookedProcessEntry>& preSnapshot)
{
    std::vector<HookedProcessEntry> stillAlive;
    if (preSnapshot.empty()) return stillAlive;

    const auto winTitles = CollectVisibleWindowTitlesByPid();

    for (const auto& entry : preSnapshot) {
        if (entry.pid <= 4) continue;
        if (!IsProcessAlive(entry.pid)) continue;

        uint64_t liveCreate = QueryProcessCreateTime100ns(entry.pid);
        if (entry.createTime100ns != 0 && liveCreate != 0 && liveCreate != entry.createTime100ns) {
            continue; // PID was recycled by a different newly-launched process
        }

        HookedProcessEntry cur = entry;
        auto wit = winTitles.find(entry.pid);
        if (wit != winTitles.end()) {
            cur.windowTitle = wit->second;
        }
        stillAlive.push_back(std::move(cur));
    }
    return stillAlive;
}

std::wstring GetPendingUpgradeReportPath() {
    return GetSaeotDataDir() + L"\\pending_upgrade_report.ini";
}

bool SavePendingUpgradeReport(const PendingUpgradeReport& report) {
    ScopedNamedMutex lock(kMutexUpgradeReportName, 5000);
    auto writeOne = [&](const std::wstring& path) -> bool {
        wchar_t tmpSuffix[64]{};
        swprintf_s(tmpSuffix, L".tmp.%lu.%lu", GetCurrentProcessId(), GetCurrentThreadId());
        const std::wstring tmpPath = path + tmpSuffix;
        DeleteFileW(tmpPath.c_str());

        if (!WritePrivateProfileStringW(L"Upgrade", L"FromVersion", report.fromVersion.c_str(), tmpPath.c_str())) {
            DeleteFileW(tmpPath.c_str());
            return false;
        }
        WritePrivateProfileStringW(L"Upgrade", L"ToVersion", report.toVersion.c_str(), tmpPath.c_str());
        WritePrivateProfileStringW(L"Upgrade", L"StartTime", std::to_wstring(report.upgradeStartTime100ns).c_str(), tmpPath.c_str());
        WritePrivateProfileStringW(L"Upgrade", L"Count", std::to_wstring(report.preUpgradeHooked.size()).c_str(), tmpPath.c_str());

        for (size_t i = 0; i < report.preUpgradeHooked.size(); ++i) {
            const auto& p = report.preUpgradeHooked[i];
            std::wstring key = L"P" + std::to_wstring(i);
            // Format: pid|createTime|arch|procName|windowTitle
            std::wstring titleClean = p.windowTitle;
            for (wchar_t& ch : titleClean) {
                if (ch == L'|' || ch == L'\r' || ch == L'\n') ch = L' ';
            }
            std::wstring val = std::to_wstring(p.pid) + L"|" +
                               std::to_wstring(p.createTime100ns) + L"|" +
                               p.arch + L"|" +
                               p.procName + L"|" +
                               titleClean;
            WritePrivateProfileStringW(L"PreHooked", key.c_str(), val.c_str(), tmpPath.c_str());
        }
        WritePrivateProfileStringW(nullptr, nullptr, nullptr, tmpPath.c_str());
        if (!MoveFileExW(tmpPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            DeleteFileW(tmpPath.c_str());
            return false;
        }
        WritePrivateProfileStringW(nullptr, nullptr, nullptr, path.c_str());
        return true;
    };

    bool ok1 = writeOne(GetPendingUpgradeReportPath());
    bool ok2 = writeOne(GetPendingUpgradeReportUserFallbackPath());
    return ok1 || ok2;
}

bool LoadAndConsumePendingUpgradeReport(PendingUpgradeReport& outReport) {
    ScopedNamedMutex lock(kMutexUpgradeReportName, 5000);
    outReport = {};

    std::wstring chosenPath;
    const std::wstring sysPath  = GetPendingUpgradeReportPath();
    const std::wstring userPath = GetPendingUpgradeReportUserFallbackPath();
    if (GetFileAttributesW(sysPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        chosenPath = sysPath;
    } else if (GetFileAttributesW(userPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        chosenPath = userPath;
    } else {
        return false;
    }

    wchar_t fromBuf[64]{}, toBuf[64]{}, startBuf[64]{};
    GetPrivateProfileStringW(L"Upgrade", L"FromVersion", L"", fromBuf, _countof(fromBuf), chosenPath.c_str());
    GetPrivateProfileStringW(L"Upgrade", L"ToVersion",   L"", toBuf,   _countof(toBuf),   chosenPath.c_str());
    GetPrivateProfileStringW(L"Upgrade", L"StartTime",   L"0", startBuf, _countof(startBuf), chosenPath.c_str());
    UINT count = GetPrivateProfileIntW(L"Upgrade", L"Count", 0, chosenPath.c_str());

    outReport.fromVersion           = fromBuf;
    outReport.toVersion             = toBuf;
    outReport.upgradeStartTime100ns = _wcstoui64(startBuf, nullptr, 10);

    for (UINT i = 0; i < count && i < 2048u; ++i) {
        std::wstring key = L"P" + std::to_wstring(i);
        wchar_t valBuf[1024]{};
        DWORD n = GetPrivateProfileStringW(L"PreHooked", key.c_str(), L"", valBuf, _countof(valBuf), chosenPath.c_str());
        if (n == 0) continue;

        std::wstring line(valBuf, n);
        size_t p1 = line.find(L'|');
        size_t p2 = (p1 != std::wstring::npos) ? line.find(L'|', p1 + 1) : std::wstring::npos;
        size_t p3 = (p2 != std::wstring::npos) ? line.find(L'|', p2 + 1) : std::wstring::npos;
        size_t p4 = (p3 != std::wstring::npos) ? line.find(L'|', p3 + 1) : std::wstring::npos;
        if (p1 == std::wstring::npos || p2 == std::wstring::npos || p3 == std::wstring::npos) continue;

        HookedProcessEntry e{};
        e.pid             = static_cast<DWORD>(_wtoi(line.substr(0, p1).c_str()));
        e.createTime100ns = _wcstoui64(line.substr(p1 + 1, p2 - p1 - 1).c_str(), nullptr, 10);
        e.arch            = line.substr(p2 + 1, p3 - p2 - 1);
        if (p4 != std::wstring::npos) {
            e.procName    = line.substr(p3 + 1, p4 - p3 - 1);
            e.windowTitle = line.substr(p4 + 1);
        } else {
            e.procName    = line.substr(p3 + 1);
        }
        if (e.pid > 4 && !e.procName.empty()) {
            outReport.preUpgradeHooked.push_back(std::move(e));
        }
    }

    // Consume both locations immediately so the post-upgrade dialog only shows once
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, sysPath.c_str());
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, userPath.c_str());
    DeleteFileW(sysPath.c_str());
    DeleteFileW(userPath.c_str());

    outReport.valid = !outReport.toVersion.empty();
    return outReport.valid;
}

bool LaunchUpgradeInstallerElevated(
    const std::wstring& installerPath,
    const std::wstring& installDir,
    bool cliMode,
    bool waitForExit,
    DWORD* outExitCode,
    std::wstring& outError)
{
    if (outExitCode) *outExitCode = 1;
    outError.clear();

    if (IsNamedMutexPresent(kMutexSetupInstanceName)) {
        outError = L"Another saeot installer is already running.";
        return false;
    }

    if (GetFileAttributesW(installerPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        outError = L"Installer executable not found: " + installerPath;
        return false;
    }

    std::wstring params = L"/S";
    if (!installDir.empty()) {
        params += L" /DIR=\"" + NormalizeDirectoryPathW(installDir) + L"\"";
    }
    params += cliMode ? L" /UPGRADE-CLI" : L" /UPGRADE-UI";

    SHELLEXECUTEINFOW sei{};
    sei.cbSize       = sizeof(sei);
    sei.fMask        = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb       = L"runas";
    sei.lpFile       = installerPath.c_str();
    sei.lpParameters = params.c_str();
    sei.nShow        = SW_SHOWNORMAL;

    if (!ShellExecuteExW(&sei)) {
        DWORD err = GetLastError();
        if (err == ERROR_CANCELLED) {
            outError = L"Administrator permission (UAC) was cancelled by the user.";
        } else {
            outError = L"Failed to launch installer (Win32 " + std::to_wstring(err) + L")";
        }
        return false;
    }

    if (waitForExit && sei.hProcess) {
        WaitForSingleObject(sei.hProcess, 180000);
        DWORD code = 0;
        if (GetExitCodeProcess(sei.hProcess, &code)) {
            if (outExitCode) *outExitCode = code;
        }
    } else if (outExitCode) {
        *outExitCode = 0;
    }

    if (sei.hProcess) {
        CloseHandle(sei.hProcess);
    }
    return true;
}

} // namespace saeot
