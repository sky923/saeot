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

constexpr wchar_t kGitHubApiHost[]          = L"api.github.com";
constexpr wchar_t kGitHubReleasesUri[]      = L"/repos/sky923/saeot/releases?per_page=25";
constexpr wchar_t kGitHubWebRepoBaseUrl[]   = L"https://github.com/sky923/saeot";
constexpr wchar_t kGitHubLatestWebUrl[]     = L"https://github.com/sky923/saeot/releases/latest";
constexpr wchar_t kGitHubReleasesAtomUrl[]  = L"https://github.com/sky923/saeot/releases.atom";

#ifndef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
#define WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3 0x00002000
#endif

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
                        auto parseHex4 = [&](size_t offset, unsigned int& val) -> bool {
                            if (offset + 4 > s.size()) return false;
                            unsigned int v = 0;
                            for (int i = 0; i < 4; ++i) {
                                char h = s[offset + i];
                                v <<= 4;
                                if (h >= '0' && h <= '9') v |= static_cast<unsigned int>(h - '0');
                                else if (h >= 'a' && h <= 'f') v |= static_cast<unsigned int>(h - 'a' + 10);
                                else if (h >= 'A' && h <= 'F') v |= static_cast<unsigned int>(h - 'A' + 10);
                                else return false;
                            }
                            val = v;
                            return true;
                        };
                        unsigned int cp = 0;
                        if (parseHex4(pos, cp)) {
                            pos += 4;
                            // Decode UTF-16 surrogate pairs (e.g. emojis in release notes) into valid 4-byte UTF-8
                            if (cp >= 0xD800u && cp <= 0xDBFFu &&
                                pos + 6 <= s.size() && s[pos] == '\\' && s[pos + 1] == 'u') {
                                unsigned int low = 0;
                                if (parseHex4(pos + 2, low) && low >= 0xDC00u && low <= 0xDFFFu) {
                                    pos += 6;
                                    cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
                                }
                            }
                            if (cp < 0x80u) {
                                out.push_back(static_cast<char>(cp));
                            } else if (cp < 0x800u) {
                                out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
                                out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                            } else if (cp < 0x10000u) {
                                out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
                                out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                                out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                            } else {
                                out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
                                out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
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
        const size_t start = pos;
        while (pos < s.size() && s[pos] != ',' && s[pos] != '}' && s[pos] != ']' &&
               s[pos] != ' ' && s[pos] != '\t' && s[pos] != '\r' && s[pos] != '\n') {
            ++pos;
        }
        return pos > start;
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
// WinHTTP HTTPS Fetch Helper (TLS 1.2/1.3 + System Proxy Fallback + Gzip + ETag + HEAD)
// ============================================================================
struct HttpFetchOptions {
    const wchar_t* method           = L"GET";
    const wchar_t* acceptHeader     = nullptr;
    std::wstring   extraHeaders;
    bool           followRedirects  = true;
    bool           enableDecompress = true;
    DWORD          timeoutMs        = 10000;
};

struct HttpFetchResult {
    bool         ok            = false;
    DWORD        statusCode    = 0;
    bool         notModified   = false;
    uint64_t     contentLength = 0;
    std::wstring etag;
    std::wstring locationHeader;
    std::wstring finalUrl;
    std::wstring errorMessage;
};

std::wstring QueryWinHttpHeaderStr(HINTERNET hRequest, DWORD infoLevel) {
    DWORD bytes = 0;
    WinHttpQueryHeaders(hRequest, infoLevel, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &bytes, WINHTTP_NO_HEADER_INDEX);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || bytes < sizeof(wchar_t)) {
        return {};
    }
    std::wstring out(bytes / sizeof(wchar_t), L'\0');
    if (!WinHttpQueryHeaders(hRequest, infoLevel, WINHTTP_HEADER_NAME_BY_INDEX, out.data(), &bytes, WINHTTP_NO_HEADER_INDEX)) {
        return {};
    }
    while (!out.empty() && out.back() == L'\0') out.pop_back();
    return out;
}

bool IsWinHttpProxyFallbackError(DWORD err) noexcept {
    return err == ERROR_WINHTTP_AUTODETECTION_FAILED ||
           err == ERROR_WINHTTP_UNABLE_TO_DOWNLOAD_SCRIPT ||
           err == ERROR_WINHTTP_BAD_AUTO_PROXY_SCRIPT ||
           err == ERROR_WINHTTP_AUTO_PROXY_SERVICE_ERROR;
}

HttpFetchResult WinHttpRequestOnce(
    const std::wstring& fullUrl,
    const HttpFetchOptions& opts,
    DWORD proxyAccessType,
    std::string* outMemoryBody,
    HANDLE hOutputFile,
    const DownloadProgressCallback& onProgress,
    DWORD* outRawWin32Err)
{
    HttpFetchResult res{};
    if (outRawWin32Err) *outRawWin32Err = 0;
    if (outMemoryBody) outMemoryBody->clear();

    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t hostBuf[256]{};
    wchar_t pathBuf[2048]{};
    uc.lpszHostName     = hostBuf;
    uc.dwHostNameLength = _countof(hostBuf);
    uc.lpszUrlPath      = pathBuf;
    uc.dwUrlPathLength  = _countof(pathBuf);

    if (!WinHttpCrackUrl(fullUrl.c_str(), static_cast<DWORD>(fullUrl.size()), 0, &uc)) {
        res.errorMessage = L"Invalid URL: " + fullUrl;
        return res;
    }
    if (uc.nScheme != INTERNET_SCHEME_HTTPS) {
        res.errorMessage = L"Only HTTPS URLs are permitted for saeot updates.";
        return res;
    }

    std::wstring userAgent = std::wstring(L"saeot/") + kAppVersionW;
    HINTERNET hSession = WinHttpOpen(
        userAgent.c_str(),
        proxyAccessType,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0);
    if (!hSession) {
        DWORD err = GetLastError();
        if (outRawWin32Err) *outRawWin32Err = err;
        res.errorMessage = L"WinHttpOpen failed (Win32 " + std::to_wstring(err) + L")";
        return res;
    }

    // Explicitly enable TLS 1.2 + TLS 1.3 (fallback to TLS 1.2 on older Windows 10 builds).
    DWORD secProtos = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    if (!WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &secProtos, sizeof(secProtos))) {
        secProtos = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &secProtos, sizeof(secProtos));
    }

    const DWORD effTimeout = (opts.timeoutMs >= 500u) ? opts.timeoutMs : 500u;
    const DWORD recvTimeout = (hOutputFile != INVALID_HANDLE_VALUE) ? std::max<DWORD>(effTimeout, 30000u) : effTimeout;
    WinHttpSetTimeouts(hSession, static_cast<int>(effTimeout), static_cast<int>(effTimeout),
                       static_cast<int>(effTimeout), static_cast<int>(recvTimeout));
    DWORD redirectPolicy = opts.followRedirects
        ? WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS
        : WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(hSession, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

    HINTERNET hConnect = WinHttpConnect(hSession, hostBuf, uc.nPort, 0);
    if (!hConnect) {
        DWORD err = GetLastError();
        if (outRawWin32Err) *outRawWin32Err = err;
        WinHttpCloseHandle(hSession);
        res.errorMessage = L"WinHttpConnect failed (Win32 " + std::to_wstring(err) + L")";
        return res;
    }

    const wchar_t* method = (opts.method && opts.method[0]) ? opts.method : L"GET";
    const bool isHead = (_wcsicmp(method, L"HEAD") == 0);
    HINTERNET hRequest = WinHttpOpenRequest(
        hConnect, method, pathBuf, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!hRequest) {
        DWORD err = GetLastError();
        if (outRawWin32Err) *outRawWin32Err = err;
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        res.errorMessage = L"WinHttpOpenRequest failed (Win32 " + std::to_wstring(err) + L")";
        return res;
    }

#ifdef WINHTTP_OPTION_DECOMPRESSION
    if (opts.enableDecompress && !isHead && hOutputFile == INVALID_HANDLE_VALUE) {
        DWORD decompFlags = WINHTTP_DECOMPRESSION_FLAG_ALL;
        WinHttpSetOption(hRequest, WINHTTP_OPTION_DECOMPRESSION, &decompFlags, sizeof(decompFlags));
    }
#endif

    std::wstring hdrs;
    if (opts.acceptHeader && opts.acceptHeader[0]) {
        hdrs += std::wstring(L"Accept: ") + opts.acceptHeader + L"\r\n";
    }
    if (!opts.extraHeaders.empty()) {
        hdrs += opts.extraHeaders;
        if (hdrs.size() < 2 || hdrs.compare(hdrs.size() - 2, 2, L"\r\n") != 0) {
            hdrs += L"\r\n";
        }
    }

    BOOL sent = WinHttpSendRequest(
        hRequest,
        hdrs.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : hdrs.c_str(),
        hdrs.empty() ? 0u : static_cast<DWORD>(hdrs.size()),
        WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
    if (!sent || !WinHttpReceiveResponse(hRequest, nullptr)) {
        DWORD err = GetLastError();
        if (outRawWin32Err) *outRawWin32Err = err;
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        res.errorMessage = L"Network request failed (Win32 " + std::to_wstring(err) + L")";
        return res;
    }

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
    res.statusCode     = statusCode;
    res.etag           = QueryWinHttpHeaderStr(hRequest, WINHTTP_QUERY_ETAG);
    res.locationHeader = QueryWinHttpHeaderStr(hRequest, WINHTTP_QUERY_LOCATION);

    {
        wchar_t finalBuf[2048]{};
        DWORD finalBytes = sizeof(finalBuf);
        if (WinHttpQueryOption(hRequest, WINHTTP_OPTION_URL, finalBuf, &finalBytes) && finalBytes >= sizeof(wchar_t)) {
            res.finalUrl.assign(finalBuf, (finalBytes / sizeof(wchar_t)) - 1);
            while (!res.finalUrl.empty() && res.finalUrl.back() == L'\0') res.finalUrl.pop_back();
        }
    }

    wchar_t lenBuf[64]{};
    DWORD lenBufBytes = sizeof(lenBuf);
    if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CONTENT_LENGTH,
                            WINHTTP_HEADER_NAME_BY_INDEX, lenBuf, &lenBufBytes, WINHTTP_NO_HEADER_INDEX)) {
        res.contentLength = _wcstoui64(lenBuf, nullptr, 10);
    }

    if (statusCode == 304u) {
        res.ok = true;
        res.notModified = true;
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return res;
    }

    if (!opts.followRedirects && statusCode >= 300u && statusCode < 400u) {
        res.ok = true;
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return res;
    }

    if (statusCode < 200u || statusCode >= 300u) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        res.errorMessage = L"HTTP " + std::to_wstring(statusCode);
        return res;
    }

    if (isHead) {
        res.ok = true;
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return res;
    }

    uint64_t totalRead = 0;
    std::vector<char> buf(65536);
    bool readOk = true;
    while (true) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(hRequest, &avail)) {
            DWORD err = GetLastError();
            if (outRawWin32Err) *outRawWin32Err = err;
            res.errorMessage = L"WinHttpQueryDataAvailable failed (Win32 " + std::to_wstring(err) + L")";
            readOk = false;
            break;
        }
        if (avail == 0) break;

        DWORD toRead = static_cast<DWORD>(std::min<DWORD>(avail, static_cast<DWORD>(buf.size())));
        DWORD bytesRead = 0;
        if (!WinHttpReadData(hRequest, buf.data(), toRead, &bytesRead)) {
            DWORD err = GetLastError();
            if (outRawWin32Err) *outRawWin32Err = err;
            res.errorMessage = L"WinHttpReadData failed (Win32 " + std::to_wstring(err) + L")";
            readOk = false;
            break;
        }
        if (bytesRead == 0) break;

        if (outMemoryBody) {
            if (outMemoryBody->size() + bytesRead > 8u * 1024u * 1024u) {
                res.errorMessage = L"API response exceeded 8 MB safety limit";
                readOk = false;
                break;
            }
            outMemoryBody->append(buf.data(), bytesRead);
        }
        if (hOutputFile != INVALID_HANDLE_VALUE) {
            DWORD written = 0;
            if (!WriteFile(hOutputFile, buf.data(), bytesRead, &written, nullptr) || written != bytesRead) {
                res.errorMessage = L"Failed writing downloaded installer to disk (Win32 " + std::to_wstring(GetLastError()) + L")";
                readOk = false;
                break;
            }
        }
        totalRead += bytesRead;
        if (onProgress) {
            onProgress(totalRead, res.contentLength);
        }
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    res.ok = readOk;
    return res;
}

HttpFetchResult WinHttpRequestInternal(
    const std::wstring& fullUrl,
    const HttpFetchOptions& opts,
    std::string* outMemoryBody = nullptr,
    HANDLE hOutputFile = INVALID_HANDLE_VALUE,
    const DownloadProgressCallback& onProgress = nullptr)
{
    DWORD rawErr = 0;
    HttpFetchResult res = WinHttpRequestOnce(
        fullUrl, opts, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, outMemoryBody, hOutputFile, onProgress, &rawErr);
    if (!res.ok && hOutputFile == INVALID_HANDLE_VALUE && IsWinHttpProxyFallbackError(rawErr)) {
        // Broken/unreachable WPAD/PAC auto-proxy script -> retry directly without proxy.
        res = WinHttpRequestOnce(
            fullUrl, opts, WINHTTP_ACCESS_TYPE_NO_PROXY, outMemoryBody, hOutputFile, onProgress, &rawErr);
    }
    return res;
}

bool WinHttpGetInternal(
    const std::wstring& fullUrl,
    const wchar_t* acceptHeader,
    std::string* outMemoryBody,
    HANDLE hOutputFile,
    std::wstring& outError,
    const DownloadProgressCallback& onProgress = nullptr,
    DWORD timeoutMs = 10000)
{
    HttpFetchOptions opts{};
    opts.method           = L"GET";
    opts.acceptHeader     = acceptHeader;
    opts.followRedirects  = true;
    opts.enableDecompress = (hOutputFile == INVALID_HANDLE_VALUE);
    opts.timeoutMs        = timeoutMs;
    HttpFetchResult r = WinHttpRequestInternal(fullUrl, opts, outMemoryBody, hOutputFile, onProgress);
    if (!r.ok) {
        outError = r.errorMessage;
        return false;
    }
    return true;
}

std::wstring TrimWhitespaceW(std::wstring s) {
    size_t start = 0;
    while (start < s.size() && std::iswspace(s[start])) ++start;
    size_t end = s.size();
    while (end > start && std::iswspace(s[end - 1])) --end;
    return s.substr(start, end - start);
}

std::wstring DecodeBasicXmlEntities(const std::wstring& in) {
    std::wstring out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == L'&') {
            if (in.compare(i, 5, L"&amp;") == 0) { out.push_back(L'&'); i += 4; continue; }
            if (in.compare(i, 4, L"&lt;") == 0) { out.push_back(L'<'); i += 3; continue; }
            if (in.compare(i, 4, L"&gt;") == 0) { out.push_back(L'>'); i += 3; continue; }
            if (in.compare(i, 6, L"&quot;") == 0) { out.push_back(L'"'); i += 5; continue; }
            if (in.compare(i, 6, L"&apos;") == 0) { out.push_back(L'\''); i += 5; continue; }
            if (in.compare(i, 5, L"&#39;") == 0) { out.push_back(L'\''); i += 4; continue; }
        }
        out.push_back(in[i]);
    }
    return out;
}

std::wstring FormatNormalizedSemVer(const SaeotSemVer& sv) {
    std::wstring out = std::to_wstring(sv.major) + L"." +
                       std::to_wstring(sv.minor) + L"." +
                       std::to_wstring(sv.patch);
    if (sv.isPreRelease && !sv.preRelease.empty()) {
        out += L"-" + sv.preRelease;
    }
    return out;
}

void ApplyUpdateAvailability(
    const SaeotSemVer& bestVer,
    const std::wstring& currentVersion,
    SaeotUpdateChannel channel,
    bool currentIsPreReleaseOverride,
    UpdateCheckResult& outResult)
{
    outResult.updateAvailable = false;
    outResult.isChannelSwitch = false;
    SaeotSemVer curVer = ParseSemVer(currentVersion);
    if (!curVer.valid || !bestVer.valid) return;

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

struct AtomReleaseCandidate {
    std::wstring tagName;
    std::wstring publishedAt;
    std::wstring releaseUrl;
    SaeotSemVer  semVer{};
    bool         isPreRelease = false;
    bool         fromLatestStableHint = false;
};

std::string ExtractXmlTagInnerUtf8(const std::string& block, const char* tagName) {
    const std::string openPrefix = std::string("<") + tagName;
    size_t openPos = block.find(openPrefix);
    while (openPos != std::string::npos) {
        const size_t afterName = openPos + openPrefix.size();
        if (afterName < block.size() &&
            (block[afterName] == '>' || block[afterName] == ' ' || block[afterName] == '\t' ||
             block[afterName] == '\r' || block[afterName] == '\n' || block[afterName] == '/')) {
            size_t gt = block.find('>', afterName);
            if (gt == std::string::npos) return {};
            if (gt > afterName && block[gt - 1] == '/') return {}; // self-closing empty element
            const std::string closeTag = std::string("</") + tagName + ">";
            size_t closePos = block.find(closeTag, gt + 1);
            if (closePos == std::string::npos) return {};
            return block.substr(gt + 1, closePos - (gt + 1));
        }
        openPos = block.find(openPrefix, afterName);
    }
    return {};
}

std::string ExtractAtomLinkHrefUtf8(const std::string& entryBlock) {
    size_t pos = 0;
    while (true) {
        size_t linkPos = entryBlock.find("<link", pos);
        if (linkPos == std::string::npos) break;
        size_t gt = entryBlock.find('>', linkPos);
        if (gt == std::string::npos) break;
        std::string tag = entryBlock.substr(linkPos, gt - linkPos + 1);
        size_t hrefPos = tag.find("href=");
        if (hrefPos != std::string::npos && hrefPos + 6 < tag.size()) {
            char quote = tag[hrefPos + 5];
            if (quote == '"' || quote == '\'') {
                size_t valStart = hrefPos + 6;
                size_t valEnd = tag.find(quote, valStart);
                if (valEnd != std::string::npos) {
                    return tag.substr(valStart, valEnd - valStart);
                }
            }
        }
        pos = gt + 1;
    }
    return {};
}

std::vector<AtomReleaseCandidate> CollectAtomCandidates(
    const std::string& atomXmlUtf8,
    const std::wstring& latestStableTagHint,
    SaeotUpdateChannel channel)
{
    std::vector<AtomReleaseCandidate> rawEntries;

    size_t cursor = 0;
    while (cursor < atomXmlUtf8.size()) {
        size_t entryStart = atomXmlUtf8.find("<entry", cursor);
        if (entryStart == std::string::npos) break;
        size_t entryOpenEnd = atomXmlUtf8.find('>', entryStart);
        if (entryOpenEnd == std::string::npos) break;
        size_t entryEnd = atomXmlUtf8.find("</entry>", entryOpenEnd + 1);
        if (entryEnd == std::string::npos) break;

        std::string block = atomXmlUtf8.substr(entryOpenEnd + 1, entryEnd - (entryOpenEnd + 1));
        cursor = entryEnd + 8;

        std::wstring href = DecodeBasicXmlEntities(TrimWhitespaceW(Utf8ToWide(ExtractAtomLinkHrefUtf8(block))));
        std::wstring tag  = ExtractReleaseTagFromUrl(href);
        if (tag.empty()) {
            std::wstring title = DecodeBasicXmlEntities(TrimWhitespaceW(Utf8ToWide(ExtractXmlTagInnerUtf8(block, "title"))));
            if (ParseSemVer(title).valid) {
                tag = title;
            }
        }
        if (tag.empty()) {
            std::wstring idVal = DecodeBasicXmlEntities(TrimWhitespaceW(Utf8ToWide(ExtractXmlTagInnerUtf8(block, "id"))));
            size_t sl = idVal.find_last_of(L'/');
            if (sl != std::wstring::npos && sl + 1 < idVal.size()) {
                std::wstring tail = idVal.substr(sl + 1);
                if (ParseSemVer(tail).valid) tag = tail;
            }
        }
        if (tag.empty()) continue;

        SaeotSemVer sv = ParseSemVer(tag);
        if (!sv.valid) continue;

        std::wstring updated = TrimWhitespaceW(Utf8ToWide(ExtractXmlTagInnerUtf8(block, "updated")));
        if (updated.size() >= 10) updated = updated.substr(0, 10);

        AtomReleaseCandidate c{};
        c.tagName      = tag;
        c.publishedAt  = updated;
        c.releaseUrl   = !href.empty() ? href : (std::wstring(kGitHubWebRepoBaseUrl) + L"/releases/tag/" + tag);
        c.semVer       = sv;
        c.isPreRelease = sv.isPreRelease;
        rawEntries.push_back(std::move(c));
    }

    // Merge optional authoritative latest stable release hint from `/releases/latest` redirect.
    const std::wstring cleanHint = TrimWhitespaceW(latestStableTagHint);
    if (!cleanHint.empty()) {
        SaeotSemVer hintSv = ParseSemVer(cleanHint);
        if (hintSv.valid && !hintSv.isPreRelease) {
            bool merged = false;
            for (auto& e : rawEntries) {
                if (_wcsicmp(e.tagName.c_str(), cleanHint.c_str()) == 0) {
                    e.fromLatestStableHint = true;
                    e.isPreRelease = false;
                    e.semVer.isPreRelease = false;
                    merged = true;
                    break;
                }
            }
            if (!merged) {
                AtomReleaseCandidate c{};
                c.tagName              = cleanHint;
                c.releaseUrl           = std::wstring(kGitHubWebRepoBaseUrl) + L"/releases/tag/" + cleanHint;
                c.semVer               = hintSv;
                c.isPreRelease         = false;
                c.fromLatestStableHint = true;
                rawEntries.push_back(std::move(c));
            }
        }
    }

    // Filter by channel and deduplicate by case-insensitive tag name.
    std::vector<AtomReleaseCandidate> filtered;
    for (auto& c : rawEntries) {
        if (channel == kUpdateChannelRelease && c.isPreRelease) {
            continue;
        }
        bool dup = false;
        for (auto& existing : filtered) {
            if (_wcsicmp(existing.tagName.c_str(), c.tagName.c_str()) == 0) {
                if (existing.publishedAt.empty() && !c.publishedAt.empty()) existing.publishedAt = c.publishedAt;
                existing.fromLatestStableHint = existing.fromLatestStableHint || c.fromLatestStableHint;
                dup = true;
                break;
            }
        }
        if (!dup) {
            filtered.push_back(std::move(c));
        }
    }

    // Sort candidates:
    //  - On Release channel: if GitHub's `/releases/latest` hint is present, keep it first (authoritative
    //    server-side non-prerelease release, protecting against prereleases without '-' in tag name), then
    //    remaining stable releases in descending SemVer order as asset-readiness fallbacks.
    //  - On Beta channel: strictly descending SemVer across both Release and Beta!
    std::sort(filtered.begin(), filtered.end(), [channel](const AtomReleaseCandidate& a, const AtomReleaseCandidate& b) {
        if (channel == kUpdateChannelRelease && a.fromLatestStableHint != b.fromLatestStableHint) {
            return a.fromLatestStableHint;
        }
        const int cmp = CompareSemVer(a.semVer, b.semVer);
        if (cmp != 0) return cmp > 0;
        return a.publishedAt > b.publishedAt;
    });
    return filtered;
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

std::wstring ExtractReleaseTagFromUrl(const std::wstring& url) {
    static constexpr wchar_t kMarker[] = L"/releases/tag/";
    const std::wstring lower = ToLowerW(url);
    size_t pos = lower.find(kMarker);
    if (pos == std::wstring::npos) return {};
    size_t start = pos + (sizeof(kMarker) / sizeof(wchar_t) - 1);
    size_t end = start;
    while (end < url.size() && url[end] != L'?' && url[end] != L'#' && url[end] != L'/') {
        ++end;
    }
    return TrimWhitespaceW(url.substr(start, end - start));
}

std::wstring FindSetupAssetInSha256Sums(const std::string& shaSumsText, const std::wstring& archTag) {
    const std::wstring suffixLower = L"-win11-" + ToLowerW(archTag) + L"-setup.exe";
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
        for (size_t k = 0; k < 64; ++k) {
            if (!std::isxdigit(static_cast<unsigned char>(line[i + k]))) {
                hexOk = false;
                break;
            }
        }
        if (!hexOk) continue;

        size_t p = i + 64;
        while (p < line.size() && (line[p] == ' ' || line[p] == '\t' || line[p] == '*')) ++p;
        if (p >= line.size()) continue;

        std::wstring fname = Utf8ToWide(line.substr(p));
        size_t sl = fname.find_last_of(L"\\/");
        if (sl != std::wstring::npos) fname = fname.substr(sl + 1);
        std::wstring lower = ToLowerW(fname);
        if (lower.size() >= suffixLower.size() &&
            lower.compare(lower.size() - suffixLower.size(), suffixLower.size(), suffixLower) == 0) {
            return fname;
        }
    }
    return {};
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
    outResult.latestVersion      = FormatNormalizedSemVer(bestVer);
    outResult.publishedAt        = (bestRel->publishedAt.size() >= 10)
        ? bestRel->publishedAt.substr(0, 10)
        : bestRel->publishedAt;
    outResult.releaseUrl         = bestRel->htmlUrl;
    if (bestSetupAsset) {
        outResult.setupAssetName   = bestSetupAsset->name;
        outResult.setupDownloadUrl = bestSetupAsset->downloadUrl;
        outResult.setupSizeBytes   = bestSetupAsset->sizeBytes;
    }
    if (bestShaAsset) {
        outResult.sha256SumsUrl = bestShaAsset->downloadUrl;
    }

    ApplyUpdateAvailability(bestVer, currentVersion, channel, currentIsPreReleaseOverride, outResult);
    return true;
}

bool ParseGitHubReleasesAtomXml(
    const std::string& atomXmlUtf8,
    const std::wstring& latestStableTagHint,
    const std::wstring& currentVersion,
    const std::wstring& archTag,
    UpdateCheckResult& outResult,
    SaeotUpdateChannel channel,
    bool currentIsPreReleaseOverride)
{
    outResult = {};
    outResult.channel = channel;
    outResult.currentVersion = currentVersion;

    const bool hasAtomFeed = (atomXmlUtf8.find("<feed") != std::string::npos);
    const std::wstring cleanHint = TrimWhitespaceW(latestStableTagHint);
    if (!hasAtomFeed && cleanHint.empty()) {
        outResult.errorMessage = L"Unexpected GitHub Releases Atom feed format";
        return false;
    }

    const auto candidates = CollectAtomCandidates(atomXmlUtf8, cleanHint, channel);
    if (candidates.empty()) {
        outResult.ok = true;
        outResult.updateAvailable = false;
        return true;
    }

    const auto& best = candidates.front();
    const std::wstring archLower = ToLowerW(archTag);
    const std::wstring assetName = L"saeot-" + best.tagName + L"-win11-" + archLower + L"-setup.exe";
    const std::wstring dlBase    = std::wstring(kGitHubWebRepoBaseUrl) + L"/releases/download/" + best.tagName + L"/";

    outResult.ok                 = true;
    outResult.latestIsPreRelease = best.isPreRelease;
    outResult.latestTag          = best.tagName;
    outResult.latestVersion      = FormatNormalizedSemVer(best.semVer);
    outResult.publishedAt        = best.publishedAt;
    outResult.releaseUrl         = best.releaseUrl;
    outResult.setupAssetName     = assetName;
    outResult.setupDownloadUrl   = dlBase + assetName;
    outResult.sha256SumsUrl      = dlBase + L"SHA256SUMS.txt";

    ApplyUpdateAvailability(best.semVer, currentVersion, channel, currentIsPreReleaseOverride, outResult);
    return true;
}

namespace {

void SaveCachedUpdateCheckInternal(const UpdateCheckResult& result, const std::wstring& etag, bool writeEtag) {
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
        WritePrivateProfileStringW(sec.c_str(), L"ArchTag", GetUpdaterArchTagW(), target.c_str());
        if (writeEtag) {
            // Prefix with `v:` so Windows GetPrivateProfileStringW never strips outer quotes from strong ETags ("...").
            const std::wstring encodedEtag = etag.empty() ? std::wstring{} : (L"v:" + etag);
            WritePrivateProfileStringW(sec.c_str(), L"ApiETag", encodedEtag.c_str(), target.c_str());
        }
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

bool LoadCachedReleaseSnapshot(
    SaeotUpdateChannel channel,
    UpdateCheckResult& outResult,
    std::wstring& outEtag)
{
    ScopedNamedMutex lock(kMutexUpdateCacheName, 5000);
    outResult = {};
    outResult.channel = channel;
    outResult.currentVersion = kAppVersionW;
    outEtag.clear();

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

    const std::wstring cachedArch = readStr(L"ArchTag");
    if (!cachedArch.empty() && _wcsicmp(cachedArch.c_str(), GetUpdaterArchTagW()) != 0) {
        return false;
    }

    outEtag = readStr(L"ApiETag");
    if (outEtag.empty()) return false;
    if (outEtag.size() >= 2 && outEtag[0] == L'v' && outEtag[1] == L':') {
        outEtag = outEtag.substr(2);
    } else if (outEtag.find(L'"') == std::wstring::npos) {
        // Backward compatibility if an older INI entry had its outer quotes stripped by GetPrivateProfileStringW
        outEtag = L"\"" + outEtag + L"\"";
    }
    if (outEtag.empty()) return false;

    outResult.ok                 = true;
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

// Zero-rate-limit GitHub Web fallback using `github.com` endpoints (NEVER hits `api.github.com` 60/hr limit):
//  1. HEAD https://github.com/sky923/saeot/releases/latest (no redirect -> authoritative latest stable tag)
//  2. GET  https://github.com/sky923/saeot/releases.atom   (7.5 KB XML feed with both Release & Beta tags + dates)
//  3. GET  https://github.com/sky923/saeot/releases/download/<tag>/SHA256SUMS.txt + HEAD on setup .exe for exact size
bool CheckViaGitHubWebFallback(
    SaeotUpdateChannel channel,
    const std::wstring& archTag,
    DWORD timeoutMs,
    UpdateCheckResult& outResult,
    std::wstring& outFallbackError)
{
    outResult = {};
    outResult.channel = channel;
    outResult.currentVersion = kAppVersionW;
    outFallbackError.clear();

    const DWORD subTimeout = std::max<DWORD>(2000u, std::min<DWORD>(timeoutMs, 10000u));

    // 1. Authoritative latest stable Release tag via redirect Location (0 body bytes, zero rate limit).
    std::wstring latestStableHint;
    {
        HttpFetchOptions headLatest{};
        headLatest.method           = L"HEAD";
        headLatest.acceptHeader     = L"*/*";
        headLatest.followRedirects  = false;
        headLatest.enableDecompress = false;
        headLatest.timeoutMs        = subTimeout;
        HttpFetchResult r = WinHttpRequestInternal(kGitHubLatestWebUrl, headLatest);
        if (r.ok && !r.locationHeader.empty()) {
            latestStableHint = ExtractReleaseTagFromUrl(r.locationHeader);
        }
    }

    // 2. Fetch releases.atom feed (~7.5 KB uncompressed / ~2 KB gzip, zero rate limit).
    std::string atomXml;
    HttpFetchOptions atomOpts{};
    atomOpts.method           = L"GET";
    atomOpts.acceptHeader     = L"application/atom+xml, application/xml, text/xml";
    atomOpts.followRedirects  = true;
    atomOpts.enableDecompress = true;
    atomOpts.timeoutMs        = subTimeout;
    HttpFetchResult atomRes = WinHttpRequestInternal(kGitHubReleasesAtomUrl, atomOpts, &atomXml);

    if (!atomRes.ok && latestStableHint.empty()) {
        outFallbackError = atomRes.errorMessage;
        return false;
    }

    const auto candidates = CollectAtomCandidates(atomRes.ok ? atomXml : std::string{}, latestStableHint, channel);
    if (candidates.empty()) {
        outResult.ok = true;
        outResult.updateAvailable = false;
        return true;
    }

    // 3. Resolve & verify the installer asset + exact Content-Length for the highest ready candidate
    //    (checking up to top 3 candidates so a brand-new tag mid-CI-build gracefully falls back to the latest ready release).
    const std::wstring archLower = ToLowerW(archTag);
    const size_t maxProbe = std::min<size_t>(candidates.size(), 3u);
    const AtomReleaseCandidate* chosen = &candidates.front();
    std::wstring chosenAssetName;
    std::wstring chosenDownloadUrl;
    std::wstring chosenShaUrl;
    uint64_t     chosenSizeBytes = 0;

    for (size_t idx = 0; idx < maxProbe; ++idx) {
        const auto& cand = candidates[idx];
        const std::wstring dlBase = std::wstring(kGitHubWebRepoBaseUrl) + L"/releases/download/" + cand.tagName + L"/";
        const std::wstring sumsUrl = dlBase + L"SHA256SUMS.txt";

        std::string sumsText;
        HttpFetchOptions sumsOpts{};
        sumsOpts.method           = L"GET";
        sumsOpts.acceptHeader     = L"text/plain, */*";
        sumsOpts.followRedirects  = true;
        sumsOpts.enableDecompress = true;
        sumsOpts.timeoutMs        = subTimeout;
        HttpFetchResult sumsRes = WinHttpRequestInternal(sumsUrl, sumsOpts, &sumsText);

        std::wstring assetName;
        std::wstring shaUrl;
        bool confirmedBySums = false;
        if (sumsRes.ok && !sumsText.empty()) {
            assetName = FindSetupAssetInSha256Sums(sumsText, archTag);
            if (!assetName.empty()) {
                shaUrl = sumsUrl;
                confirmedBySums = true;
            }
        }
        if (assetName.empty()) {
            assetName = L"saeot-" + cand.tagName + L"-win11-" + archLower + L"-setup.exe";
        }
        const std::wstring downloadUrl = dlBase + assetName;

        // Lightweight HEAD to verify the setup asset is live (not 404) & read exact Content-Length.
        HttpFetchOptions headSetup{};
        headSetup.method           = L"HEAD";
        headSetup.acceptHeader     = L"*/*";
        headSetup.followRedirects  = true;
        headSetup.enableDecompress = false;
        headSetup.timeoutMs        = subTimeout;
        HttpFetchResult headRes = WinHttpRequestInternal(downloadUrl, headSetup);

        if (headRes.ok) {
            chosen            = &cand;
            chosenAssetName   = assetName;
            chosenDownloadUrl = downloadUrl;
            chosenShaUrl      = shaUrl;
            chosenSizeBytes   = headRes.contentLength;
            break;
        }
        if (confirmedBySums && headRes.statusCode != 404u) {
            // SHA256SUMS.txt confirmed this asset exists on this release; HEAD failed transiently (not 404).
            chosen            = &cand;
            chosenAssetName   = assetName;
            chosenDownloadUrl = downloadUrl;
            chosenShaUrl      = shaUrl;
            chosenSizeBytes   = 0;
            break;
        }
        // Otherwise asset is 404 (still building in CI) -> probe next candidate!
    }

    outResult.ok                 = true;
    outResult.latestIsPreRelease = chosen->isPreRelease;
    outResult.latestTag          = chosen->tagName;
    outResult.latestVersion      = FormatNormalizedSemVer(chosen->semVer);
    outResult.publishedAt        = chosen->publishedAt;
    outResult.releaseUrl         = chosen->releaseUrl;
    outResult.setupAssetName     = chosenAssetName;
    outResult.setupDownloadUrl   = chosenDownloadUrl;
    outResult.setupSizeBytes     = chosenSizeBytes;
    outResult.sha256SumsUrl      = chosenShaUrl;

    ApplyUpdateAvailability(chosen->semVer, kAppVersionW, channel, kAppIsBetaBuild, outResult);
    return true;
}

} // namespace

void SaveCachedUpdateCheck(const UpdateCheckResult& result) {
    SaveCachedUpdateCheckInternal(result, L"", /*writeEtag=*/false);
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

    const std::wstring cachedArch = readStr(L"ArchTag");
    if (!cachedArch.empty() && _wcsicmp(cachedArch.c_str(), GetUpdaterArchTagW()) != 0) {
        return false; // Architecture changed since cache was written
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

    const std::wstring archTag = GetUpdaterArchTagW();

    // Load any persisted ETag + release snapshot for zero-quota conditional `304 Not Modified` requests.
    UpdateCheckResult cachedSnap{};
    std::wstring cachedEtag;
    const bool hasCachedSnap = LoadCachedReleaseSnapshot(channel, cachedSnap, cachedEtag);

    HttpFetchOptions apiOpts{};
    apiOpts.method           = L"GET";
    apiOpts.acceptHeader     = L"application/vnd.github+json";
    apiOpts.extraHeaders     = L"X-GitHub-Api-Version: 2022-11-28\r\n";
    if (hasCachedSnap && !cachedEtag.empty()) {
        apiOpts.extraHeaders += L"If-None-Match: " + cachedEtag + L"\r\n";
    }
    apiOpts.followRedirects  = true;
    apiOpts.enableDecompress = true;
    apiOpts.timeoutMs        = timeoutMs;

    std::string body;
    const std::wstring apiUrl = std::wstring(L"https://") + kGitHubApiHost + kGitHubReleasesUri;
    HttpFetchResult apiHttp = WinHttpRequestInternal(apiUrl, apiOpts, &body);

    // 1. Fast zero-rate-limit path: GitHub REST API returned HTTP 304 Not Modified!
    if (apiHttp.ok && apiHttp.notModified && hasCachedSnap) {
        cachedSnap.currentVersion = kAppVersionW;
        if (!cachedSnap.latestTag.empty()) {
            SaeotSemVer bestSv = ParseSemVer(cachedSnap.latestTag);
            bestSv.isPreRelease = cachedSnap.latestIsPreRelease || bestSv.isPreRelease;
            ApplyUpdateAvailability(bestSv, kAppVersionW, channel, kAppIsBetaBuild, cachedSnap);
        } else {
            cachedSnap.updateAvailable = false;
            cachedSnap.isChannelSwitch = false;
        }
        SaveCachedUpdateCheckInternal(cachedSnap, apiHttp.etag.empty() ? cachedEtag : apiHttp.etag, /*writeEtag=*/true);
        return cachedSnap;
    }

    // 2. Primary GitHub REST API JSON path.
    std::wstring apiErr = apiHttp.errorMessage;
    if (apiHttp.ok) {
        if (ParseGitHubReleasesJson(body, kAppVersionW, archTag, res, channel, kAppIsBetaBuild) && res.ok) {
            // Guard against pagination gap: if Release channel saw 25+ consecutive betas with no stable release
            // on page 1, check the authoritative `/releases/latest` web fallback before concluding none exists.
            if (channel == kUpdateChannelRelease && res.latestTag.empty()) {
                UpdateCheckResult webRes{};
                std::wstring webErr;
                if (CheckViaGitHubWebFallback(channel, archTag, timeoutMs, webRes, webErr) &&
                    webRes.ok && !webRes.latestTag.empty()) {
                    SaveCachedUpdateCheckInternal(webRes, apiHttp.etag, /*writeEtag=*/!apiHttp.etag.empty());
                    return webRes;
                }
            }
            SaveCachedUpdateCheckInternal(res, apiHttp.etag, /*writeEtag=*/!apiHttp.etag.empty());
            return res;
        }
        apiErr = res.errorMessage.empty() ? L"Failed parsing GitHub API response" : res.errorMessage;
    }

    // 3. Automatic zero-rate-limit GitHub Web Fallback (`releases/latest` + `releases.atom` + `SHA256SUMS.txt` + `HEAD`).
    //    Guarantees update checks succeed even under `HTTP 403`/`429` unauthenticated IP rate limits,
    //    API outages, or oversized JSON timeouts.
    UpdateCheckResult webRes{};
    std::wstring webErr;
    if (CheckViaGitHubWebFallback(channel, archTag, timeoutMs, webRes, webErr) && webRes.ok) {
        SaveCachedUpdateCheckInternal(webRes, L"", /*writeEtag=*/false);
        return webRes;
    }

    res = {};
    res.ok = false;
    res.channel = channel;
    res.currentVersion = kAppVersionW;
    if (apiHttp.statusCode == 403u || apiHttp.statusCode == 429u) {
        res.errorMessage = L"GitHub API rate limit (HTTP " + std::to_wstring(apiHttp.statusCode) +
                           L"); web fallback also failed: " + (webErr.empty() ? apiErr : webErr);
    } else if (!webErr.empty() && webErr != apiErr) {
        res.errorMessage = apiErr + L" (fallback: " + webErr + L")";
    } else {
        res.errorMessage = apiErr.empty() ? webErr : apiErr;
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
