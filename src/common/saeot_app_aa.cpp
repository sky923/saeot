#include "saeot_app_aa.h"

#include <shlobj.h>

#include <algorithm>
#include <cctype>
#include <cwctype>
#include <sstream>

namespace saeot {

namespace {

std::wstring GetKnownFolderPath(int csidl) {
    wchar_t buf[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, csidl, nullptr, SHGFP_TYPE_CURRENT, buf)) && buf[0]) {
        return std::wstring(buf);
    }
    return {};
}

bool PathExistsFile(const std::wstring& p) noexcept {
    if (p.empty()) return false;
    const DWORD attr = GetFileAttributesW(p.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool PathExistsDir(const std::wstring& p) noexcept {
    if (p.empty()) return false;
    const DWORD attr = GetFileAttributesW(p.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

void EnsureParentDirectories(const std::wstring& filePath) {
    const size_t sl = filePath.find_last_of(L"\\/");
    if (sl == std::wstring::npos || sl == 0) return;
    std::wstring dir = filePath.substr(0, sl);
    if (PathExistsDir(dir)) return;
    for (size_t i = 0; i < dir.size(); ++i) {
        if (dir[i] == L'\\' || dir[i] == L'/') {
            if (i > 0 && dir[i - 1] != L':') {
                std::wstring sub = dir.substr(0, i);
                CreateDirectoryW(sub.c_str(), nullptr);
            }
        }
    }
    CreateDirectoryW(dir.c_str(), nullptr);
}

bool ReadUtf8File(const std::wstring& path, std::string& out) {
    out.clear();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0 || sz.QuadPart > 16LL * 1024 * 1024) {
        CloseHandle(h);
        return false;
    }
    const DWORD len = static_cast<DWORD>(sz.QuadPart);
    out.resize(len);
    DWORD rd = 0;
    bool ok = (len == 0) || (ReadFile(h, out.data(), len, &rd, nullptr) && rd == len);
    CloseHandle(h);
    if (!ok) out.clear();
    return ok;
}

bool WriteUtf8FileAtomic(const std::wstring& path, const std::string& content, std::wstring* outError) {
    EnsureParentDirectories(path);
    const std::wstring tmpPath = path + L".saeot_tmp";
    HANDLE h = CreateFileW(tmpPath.c_str(), GENERIC_WRITE, 0, nullptr,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        if (outError) *outError = L"Cannot create temporary file: " + tmpPath;
        return false;
    }
    DWORD written = 0;
    const bool writeOk = content.empty() ||
        (WriteFile(h, content.data(), static_cast<DWORD>(content.size()), &written, nullptr) &&
         written == static_cast<DWORD>(content.size()));
    FlushFileBuffers(h);
    CloseHandle(h);
    if (!writeOk) {
        DeleteFileW(tmpPath.c_str());
        if (outError) *outError = L"Failed writing file: " + path;
        return false;
    }
    if (!MoveFileExW(tmpPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmpPath.c_str());
        if (outError) *outError = L"Failed replacing file atomically: " + path;
        return false;
    }
    return true;
}

std::string ToLowerAscii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string TrimAscii(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    size_t b = s.size();
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

std::string DetectNewline(const std::string& s) {
    return (s.find("\r\n") != std::string::npos) ? "\r\n" : "\n";
}

// ============================================================================
// Comment- & String-Aware JSONC Navigation Helpers
// ============================================================================
size_t SkipJsonWsAndComments(const std::string& s, size_t pos, size_t end) {
    while (pos < end) {
        const char c = s[pos];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            ++pos;
            continue;
        }
        if (c == '/' && pos + 1 < end && s[pos + 1] == '/') {
            pos += 2;
            while (pos < end && s[pos] != '\n') ++pos;
            continue;
        }
        if (c == '/' && pos + 1 < end && s[pos + 1] == '*') {
            pos += 2;
            while (pos + 1 < end && !(s[pos] == '*' && s[pos + 1] == '/')) ++pos;
            pos = (pos + 1 < end) ? (pos + 2) : end;
            continue;
        }
        break;
    }
    return pos;
}

// Advances past a JSON string literal starting at `pos` (`s[pos] == '"'`).
// Returns index one past closing '"' (or `end` on unterminated string).
size_t SkipJsonString(const std::string& s, size_t pos, size_t end, std::string* outUnescaped = nullptr) {
    if (pos >= end || s[pos] != '"') return pos;
    ++pos;
    while (pos < end) {
        char c = s[pos++];
        if (c == '\\' && pos < end) {
            char esc = s[pos++];
            if (outUnescaped) {
                switch (esc) {
                    case '"':  outUnescaped->push_back('"'); break;
                    case '\\': outUnescaped->push_back('\\'); break;
                    case '/':  outUnescaped->push_back('/'); break;
                    case 'n':  outUnescaped->push_back('\n'); break;
                    case 'r':  outUnescaped->push_back('\r'); break;
                    case 't':  outUnescaped->push_back('\t'); break;
                    default:   outUnescaped->push_back(esc); break;
                }
            }
            continue;
        }
        if (c == '"') return pos;
        if (outUnescaped) outUnescaped->push_back(c);
    }
    return end;
}

// Given `pos` pointing at '{' or '[', returns index of its matching '}' or ']' (or std::string::npos).
size_t FindMatchingBracket(const std::string& s, size_t pos, size_t end) {
    if (pos >= end) return std::string::npos;
    const char openCh  = s[pos];
    const char closeCh = (openCh == '{') ? '}' : ((openCh == '[') ? ']' : '\0');
    if (!closeCh) return std::string::npos;
    int depth = 0;
    size_t i = pos;
    while (i < end) {
        i = SkipJsonWsAndComments(s, i, end);
        if (i >= end) break;
        const char c = s[i];
        if (c == '"') {
            i = SkipJsonString(s, i, end);
            continue;
        }
        if (c == openCh) {
            ++depth;
        } else if (c == closeCh) {
            --depth;
            if (depth == 0) return i;
        }
        ++i;
    }
    return std::string::npos;
}

struct JsonPropSpan {
    bool   found      = false;
    size_t keyStart   = 0; // opening '"' of key
    size_t valStart   = 0; // first char of value
    size_t valEnd     = 0; // one past last char of value
};

// Finds a direct child property `propName` inside the JSON object spanning [objOpen, objClose].
JsonPropSpan FindDirectJsonProperty(const std::string& s, size_t objOpen, size_t objClose, const std::string& propName) {
    JsonPropSpan res{};
    if (objOpen >= objClose || s[objOpen] != '{') return res;
    size_t i = objOpen + 1;
    while (i < objClose) {
        i = SkipJsonWsAndComments(s, i, objClose);
        if (i >= objClose || s[i] == '}') break;
        if (s[i] == ',') { ++i; continue; }
        if (s[i] != '"') { ++i; continue; }

        const size_t keyStart = i;
        std::string key;
        i = SkipJsonString(s, i, objClose, &key);
        i = SkipJsonWsAndComments(s, i, objClose);
        if (i >= objClose || s[i] != ':') continue;
        ++i;
        i = SkipJsonWsAndComments(s, i, objClose);
        if (i >= objClose) break;

        const size_t valStart = i;
        size_t valEnd = i;
        if (s[i] == '{' || s[i] == '[') {
            const size_t closePos = FindMatchingBracket(s, i, objClose);
            if (closePos == std::string::npos) break;
            valEnd = closePos + 1;
        } else if (s[i] == '"') {
            valEnd = SkipJsonString(s, i, objClose);
        } else {
            while (valEnd < objClose && s[valEnd] != ',' && s[valEnd] != '}' &&
                   s[valEnd] != '\r' && s[valEnd] != '\n' &&
                   !(s[valEnd] == '/' && valEnd + 1 < objClose && (s[valEnd + 1] == '/' || s[valEnd + 1] == '*'))) {
                ++valEnd;
            }
            while (valEnd > valStart && (s[valEnd - 1] == ' ' || s[valEnd - 1] == '\t')) --valEnd;
        }

        if (key == propName) {
            res.found    = true;
            res.keyStart = keyStart;
            res.valStart = valStart;
            res.valEnd   = valEnd;
            return res;
        }
        i = valEnd;
    }
    return res;
}

// Removes a property from a JSON object cleanly (including its trailing or leading comma & whitespace line).
std::string RemoveJsonProperty(const std::string& s, size_t objOpen, size_t objClose, const JsonPropSpan& prop) {
    if (!prop.found) return s;
    size_t delStart = prop.keyStart;
    size_t delEnd   = prop.valEnd;

    // Check if followed by comma
    size_t after = SkipJsonWsAndComments(s, delEnd, objClose);
    if (after < objClose && s[after] == ',') {
        delEnd = after + 1;
        // Extend through trailing spaces + single newline on the same line
        while (delEnd < objClose && (s[delEnd] == ' ' || s[delEnd] == '\t')) ++delEnd;
        if (delEnd < objClose && s[delEnd] == '\r') ++delEnd;
        if (delEnd < objClose && s[delEnd] == '\n') ++delEnd;
        // Also swallow leading indent on the property's own line
        size_t lineStart = delStart;
        while (lineStart > objOpen + 1 && (s[lineStart - 1] == ' ' || s[lineStart - 1] == '\t')) --lineStart;
        if (lineStart > objOpen + 1 && (s[lineStart - 1] == '\n' || s[lineStart - 1] == '\r')) {
            delStart = lineStart;
        }
    } else {
        // No trailing comma: check if preceded by a comma (property was last item)
        size_t back = delStart;
        while (back > objOpen + 1 && (s[back - 1] == ' ' || s[back - 1] == '\t' || s[back - 1] == '\r' || s[back - 1] == '\n')) --back;
        if (back > objOpen + 1 && s[back - 1] == ',') {
            delStart = back - 1;
        } else {
            // Sole property in object: swallow leading indentation on its line
            while (delStart > objOpen + 1 && (s[delStart - 1] == ' ' || s[delStart - 1] == '\t')) --delStart;
            if (delStart > objOpen + 1 && s[delStart - 1] == '\n') --delStart;
            if (delStart > objOpen + 1 && s[delStart - 1] == '\r') --delStart;
        }
    }

    return s.substr(0, delStart) + s.substr(delEnd);
}

// Inserts `"key": valueJson` into a JSON object [objOpen, objClose], maintaining clean indentation & valid commas.
std::string InsertJsonProperty(
    const std::string& s,
    size_t objOpen,
    size_t objClose,
    const std::string& key,
    const std::string& valueJson)
{
    const std::string nl = DetectNewline(s);
    // Determine indentation of objClose line + 4 spaces (or tab if file uses tabs)
    std::string closeIndent;
    {
        size_t ls = objClose;
        while (ls > 0 && s[ls - 1] != '\n' && s[ls - 1] != '\r') --ls;
        for (size_t k = ls; k < objClose && (s[k] == ' ' || s[k] == '\t'); ++k) {
            closeIndent.push_back(s[k]);
        }
    }
    const bool useTabs = (s.find("\n\t") != std::string::npos);
    const std::string propIndent = closeIndent + (useTabs ? "\t" : "    ");

    // Check if object is empty (ignoring whitespace/comments)
    const size_t firstTok = SkipJsonWsAndComments(s, objOpen + 1, objClose);
    const bool isEmpty = (firstTok >= objClose);

    const std::string newEntry = "\"" + key + "\": " + valueJson;
    if (isEmpty) {
        return s.substr(0, objOpen + 1) + nl + propIndent + newEntry + nl + closeIndent + s.substr(objClose);
    }

    // Find last non-whitespace char before objClose
    size_t lastNonWs = objClose;
    while (lastNonWs > objOpen + 1 &&
           (s[lastNonWs - 1] == ' ' || s[lastNonWs - 1] == '\t' ||
            s[lastNonWs - 1] == '\r' || s[lastNonWs - 1] == '\n')) {
        --lastNonWs;
    }
    const bool hasTrailingComma = (lastNonWs > objOpen + 1 && s[lastNonWs - 1] == ',');
    std::string out = s.substr(0, lastNonWs);
    if (!hasTrailingComma) out += ",";
    out += nl + propIndent + newEntry + nl + closeIndent + s.substr(objClose);
    return out;
}

// ============================================================================
// JetBrains XML Option Helpers (<component name="UISettings">)
// ============================================================================
bool ExtractXmlOptionValue(const std::string& xml, size_t compStart, size_t compEnd, const std::string& optName, std::string& outVal) {
    outVal.clear();
    const std::string needle = "name=\"" + optName + "\"";
    size_t pos = xml.find(needle, compStart);
    if (pos == std::string::npos || pos >= compEnd) return false;
    size_t tagStart = xml.rfind('<', pos);
    size_t tagEnd   = xml.find('>', pos);
    if (tagStart == std::string::npos || tagEnd == std::string::npos || tagEnd > compEnd) return false;
    const std::string tag = xml.substr(tagStart, tagEnd - tagStart + 1);
    const size_t vp = tag.find("value=\"");
    if (vp == std::string::npos) return false;
    const size_t vs = vp + 7;
    const size_t ve = tag.find('"', vs);
    if (ve == std::string::npos) return false;
    outVal = tag.substr(vs, ve - vs);
    return true;
}

void UpsertOrRemoveXmlOption(
    std::string& xml,
    size_t& compStart,
    size_t& compEnd,
    const std::string& optName,
    const std::string* newValue, // nullptr = remove option
    const std::string& nl)
{
    const std::string needle = "name=\"" + optName + "\"";
    size_t pos = xml.find(needle, compStart);
    if (pos != std::string::npos && pos < compEnd) {
        size_t tagStart = xml.rfind('<', pos);
        size_t tagEnd   = xml.find('>', pos);
        if (tagStart != std::string::npos && tagEnd != std::string::npos && tagEnd < compEnd) {
            if (!newValue) {
                // Remove entire line containing this <option .../>
                size_t lineStart = tagStart;
                while (lineStart > compStart && (xml[lineStart - 1] == ' ' || xml[lineStart - 1] == '\t')) --lineStart;
                size_t lineEnd = tagEnd + 1;
                while (lineEnd < compEnd && (xml[lineEnd] == ' ' || xml[lineEnd] == '\t')) ++lineEnd;
                if (lineEnd < compEnd && xml[lineEnd] == '\r') ++lineEnd;
                if (lineEnd < compEnd && xml[lineEnd] == '\n') ++lineEnd;
                const size_t removed = lineEnd - lineStart;
                xml.erase(lineStart, removed);
                compEnd -= removed;
                return;
            }
            const std::string repl = "<option name=\"" + optName + "\" value=\"" + *newValue + "\" />";
            const ptrdiff_t diff = static_cast<ptrdiff_t>(repl.size()) - static_cast<ptrdiff_t>(tagEnd + 1 - tagStart);
            xml.replace(tagStart, tagEnd + 1 - tagStart, repl);
            compEnd = static_cast<size_t>(static_cast<ptrdiff_t>(compEnd) + diff);
            return;
        }
    }

    if (!newValue) return; // Nothing to remove

    // Insert right before </component>
    size_t closeTag = xml.rfind("</component>", compEnd);
    if (closeTag == std::string::npos || closeTag < compStart) return;
    size_t lineStart = closeTag;
    while (lineStart > compStart && (xml[lineStart - 1] == ' ' || xml[lineStart - 1] == '\t')) --lineStart;
    const std::string ins = "    <option name=\"" + optName + "\" value=\"" + *newValue + "\" />" + nl;
    xml.insert(lineStart, ins);
    compEnd += ins.size();
}

bool IsRecognizedJetBrainsConfigDirName(const std::wstring& dirName, const std::wstring& fullDir) {
    if (dirName.empty() || dirName[0] == L'.') return false;
    // Skip non-IDE metadata folders under %APPDATA%\JetBrains
    static constexpr const wchar_t* kSkipDirs[] = {
        L"consentOptions", L"PrivacyPolicy", L"Toolbox", L"bl", L"crl",
        L"discovery", L"acp-agents", L"air", L"PermanentDeviceId", L"PermanentUserId"
    };
    for (const wchar_t* skip : kSkipDirs) {
        if (_wcsicmp(dirName.c_str(), skip) == 0) return false;
    }
    // Must contain an `options` directory (genuine IDE versioned profile) OR existing ui.lnf.xml
    return PathExistsDir(fullDir + L"\\options");
}

// ============================================================================
// Gecko (Firefox / Thunderbird) profiles.ini Parser
// ============================================================================
struct GeckoProfileInfo {
    std::wstring name;
    std::wstring dir;
};

GeckoProfileInfo ResolveActiveGeckoProfile(const std::wstring& geckoBaseDir) {
    GeckoProfileInfo out{};
    const std::wstring iniPath = geckoBaseDir + L"\\profiles.ini";
    std::string raw;
    if (!ReadUtf8File(iniPath, raw)) return out;

    struct ProfRec {
        std::string name;
        std::string path;
        bool isRelative = true;
        bool isDefault  = false;
    };
    std::vector<ProfRec> profiles;
    std::string installDefaultPath;

    std::string curSec;
    ProfRec curProf{};
    bool inProf = false;

    auto flushProf = [&]() {
        if (inProf && !curProf.path.empty()) {
            profiles.push_back(curProf);
        }
        curProf = {};
        inProf = false;
    };

    std::istringstream iss(raw);
    std::string line;
    while (std::getline(iss, line)) {
        line = TrimAscii(line);
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;
        if (line.front() == '[' && line.back() == ']') {
            flushProf();
            curSec = line.substr(1, line.size() - 2);
            inProf = (curSec.rfind("Profile", 0) == 0);
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = TrimAscii(line.substr(0, eq));
        const std::string v = TrimAscii(line.substr(eq + 1));
        if (curSec.rfind("Install", 0) == 0 && k == "Default" && !v.empty() && installDefaultPath.empty()) {
            installDefaultPath = v;
        } else if (inProf) {
            if (k == "Name")       curProf.name = v;
            else if (k == "Path")  curProf.path = v;
            else if (k == "IsRelative") curProf.isRelative = (v != "0");
            else if (k == "Default")    curProf.isDefault  = (v == "1");
        }
    }
    flushProf();

    auto resolveDir = [&](const std::string& relOrAbs, bool isRel) -> std::wstring {
        std::wstring p = Utf8ToWide(relOrAbs);
        for (wchar_t& ch : p) { if (ch == L'/') ch = L'\\'; }
        if (isRel) return geckoBaseDir + L"\\" + p;
        return p;
    };

    // 1. Prefer [Install*] Default= (authoritative on modern Firefox 67+ / Thunderbird)
    if (!installDefaultPath.empty()) {
        std::wstring cand = resolveDir(installDefaultPath, true);
        if (PathExistsDir(cand)) {
            out.dir = cand;
            for (const auto& pr : profiles) {
                if (pr.path == installDefaultPath) { out.name = Utf8ToWide(pr.name); break; }
            }
            if (out.name.empty()) {
                size_t sl = cand.find_last_of(L"\\/");
                out.name = (sl != std::wstring::npos) ? cand.substr(sl + 1) : L"default";
            }
            return out;
        }
    }
    // 2. Next prefer Default=1 profile
    for (const auto& pr : profiles) {
        if (pr.isDefault) {
            std::wstring cand = resolveDir(pr.path, pr.isRelative);
            if (PathExistsDir(cand)) {
                out.dir  = cand;
                out.name = Utf8ToWide(pr.name.empty() ? pr.path : pr.name);
                return out;
            }
        }
    }
    // 3. Fallback to first existing profile
    for (const auto& pr : profiles) {
        std::wstring cand = resolveDir(pr.path, pr.isRelative);
        if (PathExistsDir(cand)) {
            out.dir  = cand;
            out.name = Utf8ToWide(pr.name.empty() ? pr.path : pr.name);
            return out;
        }
    }
    return out;
}

bool ParseGeckoClearTypeLevelFromText(const std::string& text, int& outLevel) {
    bool found = false;
    const std::string key = "\"gfx.font_rendering.cleartype_params.cleartype_level\"";
    size_t pos = 0;
    while ((pos = text.find(key, pos)) != std::string::npos) {
        // Ensure not inside a // line comment
        size_t ls = text.rfind('\n', pos);
        ls = (ls == std::string::npos) ? 0 : ls + 1;
        std::string prefix = TrimAscii(text.substr(ls, pos - ls));
        if (prefix.rfind("//", 0) == 0 || prefix.rfind("/*", 0) == 0) {
            pos += key.size();
            continue;
        }
        size_t comma = text.find(',', pos + key.size());
        size_t close = text.find(')', pos + key.size());
        if (comma != std::string::npos && close != std::string::npos && comma < close) {
            std::string valStr = TrimAscii(text.substr(comma + 1, close - comma - 1));
            try {
                outLevel = std::stoi(valStr);
                found = true;
            } catch (...) {}
        }
        pos += key.size();
    }
    return found;
}

} // namespace

// ============================================================================
// 1. JetBrains IDEs & Android Studio (`options\ui.lnf.xml`)
// ============================================================================
AppAaEntry InspectJetBrainsUiLnfFile(const std::wstring& ideDisplayName, const std::wstring& uiLnfPath) {
    AppAaEntry e{};
    e.id                 = L"jb:" + ideDisplayName;
    e.family             = AppAaFamily::JetBrains;
    e.displayName        = ideDisplayName;
    e.configPath         = uiLnfPath;
    e.requiresAppRestart = true;

    std::string xml;
    std::string ideVal, edVal;
    if (ReadUtf8File(uiLnfPath, xml)) {
        const size_t cs = xml.find("<component name=\"UISettings\"");
        if (cs != std::string::npos) {
            size_t ce = xml.find("</component>", cs);
            if (ce == std::string::npos) ce = xml.size();
            ExtractXmlOptionValue(xml, cs, ce, "IDE_AA_TYPE", ideVal);
            ExtractXmlOptionValue(xml, cs, ce, "EDITOR_AA_TYPE", edVal);
        }
    }

    auto classify = [](const std::string& v) -> AppAaMode {
        const std::string lo = ToLowerAscii(v);
        if (lo == "greyscale" || lo == "grayscale") return AppAaMode::Grayscale;
        if (lo == "no antialiasing" || lo == "none") return AppAaMode::Aliased;
        return AppAaMode::Subpixel; // empty or "Subpixel" -> Windows JetBrains default
    };

    const AppAaMode mIde = classify(ideVal);
    const AppAaMode mEd  = classify(edVal);
    e.isImplicitDefault  = ideVal.empty() && edVal.empty();

    if (mIde == AppAaMode::Grayscale && mEd == AppAaMode::Grayscale) {
        e.currentMode = AppAaMode::Grayscale;
    } else if (mIde == AppAaMode::Aliased && mEd == AppAaMode::Aliased) {
        e.currentMode = AppAaMode::Aliased;
    } else if (mIde != mEd) {
        e.currentMode = AppAaMode::Mixed;
    } else {
        e.currentMode = AppAaMode::Subpixel;
    }

    const std::wstring ideDisp = ideVal.empty() ? L"Subpixel (default)" : Utf8ToWide(ideVal);
    const std::wstring edDisp  = edVal.empty()  ? L"Subpixel (default)" : Utf8ToWide(edVal);
    e.rawDetail = L"IDE: " + ideDisp + L" · Editor: " + edDisp;
    return e;
}

bool ApplyJetBrainsUiLnfGrayscale(const std::wstring& uiLnfPath, bool toGrayscale, std::wstring* outError) {
    std::string xml;
    const bool existed = ReadUtf8File(uiLnfPath, xml);
    const std::string nl = existed ? DetectNewline(xml) : "\n";

    if (!existed || xml.find("<application") == std::string::npos) {
        if (!toGrayscale) return true; // Already default
        xml = "<application>" + nl +
              "  <component name=\"UISettings\">" + nl +
              "    <option name=\"IDE_AA_TYPE\" value=\"Greyscale\" />" + nl +
              "    <option name=\"EDITOR_AA_TYPE\" value=\"Greyscale\" />" + nl +
              "  </component>" + nl +
              "</application>" + nl;
        return WriteUtf8FileAtomic(uiLnfPath, xml, outError);
    }

    size_t compStart = xml.find("<component name=\"UISettings\"");
    if (compStart == std::string::npos) {
        if (!toGrayscale) return true; // Already default
        const size_t appClose = xml.rfind("</application>");
        if (appClose == std::string::npos) {
            if (outError) *outError = L"Malformed JetBrains ui.lnf.xml (missing </application>)";
            return false;
        }
        const std::string block =
            "  <component name=\"UISettings\">" + nl +
            "    <option name=\"IDE_AA_TYPE\" value=\"Greyscale\" />" + nl +
            "    <option name=\"EDITOR_AA_TYPE\" value=\"Greyscale\" />" + nl +
            "  </component>" + nl;
        xml.insert(appClose, block);
        return WriteUtf8FileAtomic(uiLnfPath, xml, outError);
    }

    // Handle self-closing <component name="UISettings" />
    const size_t openTagEnd = xml.find('>', compStart);
    if (openTagEnd == std::string::npos) {
        if (outError) *outError = L"Malformed <component> in ui.lnf.xml";
        return false;
    }
    if (openTagEnd > compStart && xml[openTagEnd - 1] == '/') {
        if (!toGrayscale) return true;
        const std::string expanded =
            "<component name=\"UISettings\">" + nl +
            "    <option name=\"IDE_AA_TYPE\" value=\"Greyscale\" />" + nl +
            "    <option name=\"EDITOR_AA_TYPE\" value=\"Greyscale\" />" + nl +
            "  </component>";
        xml.replace(compStart, openTagEnd - compStart + 1, expanded);
        return WriteUtf8FileAtomic(uiLnfPath, xml, outError);
    }

    size_t compEnd = xml.find("</component>", openTagEnd);
    if (compEnd == std::string::npos) {
        if (outError) *outError = L"Malformed ui.lnf.xml (missing </component>)";
        return false;
    }
    compEnd += 12; // include "</component>"

    const std::string greyVal = "Greyscale";
    UpsertOrRemoveXmlOption(xml, compStart, compEnd, "IDE_AA_TYPE",    toGrayscale ? &greyVal : nullptr, nl);
    UpsertOrRemoveXmlOption(xml, compStart, compEnd, "EDITOR_AA_TYPE", toGrayscale ? &greyVal : nullptr, nl);
    return WriteUtf8FileAtomic(uiLnfPath, xml, outError);
}

// ============================================================================
// 2. Windows Terminal (`settings.json` -> `profiles.defaults.antialiasingMode`)
// ============================================================================
AppAaEntry InspectWindowsTerminalSettingsFile(
    const std::wstring& id,
    const std::wstring& displayName,
    const std::wstring& settingsPath)
{
    AppAaEntry e{};
    e.id                 = id;
    e.family             = AppAaFamily::WindowsTerminal;
    e.displayName        = displayName;
    e.configPath         = settingsPath;
    e.requiresAppRestart = false; // Windows Terminal hot-reloads settings.json immediately

    std::string raw;
    if (!ReadUtf8File(settingsPath, raw)) {
        e.currentMode = AppAaMode::Subpixel;
        e.isImplicitDefault = true;
        e.rawDetail = L"antialiasingMode: cleartype (default)";
        return e;
    }

    const size_t rootOpen = SkipJsonWsAndComments(raw, 0, raw.size());
    const size_t rootClose = (rootOpen < raw.size() && raw[rootOpen] == '{')
        ? FindMatchingBracket(raw, rootOpen, raw.size()) : std::string::npos;

    std::string defMode;
    bool hasSubpixelProfileOverride = false;

    if (rootClose != std::string::npos) {
        const auto profProp = FindDirectJsonProperty(raw, rootOpen, rootClose, "profiles");
        if (profProp.found && raw[profProp.valStart] == '{') {
            const size_t profOpen  = profProp.valStart;
            const size_t profClose = profProp.valEnd - 1;

            const auto defProp = FindDirectJsonProperty(raw, profOpen, profClose, "defaults");
            if (defProp.found && raw[defProp.valStart] == '{') {
                const auto aaProp = FindDirectJsonProperty(raw, defProp.valStart, defProp.valEnd - 1, "antialiasingMode");
                if (aaProp.found && raw[aaProp.valStart] == '"') {
                    SkipJsonString(raw, aaProp.valStart, aaProp.valEnd, &defMode);
                }
            }

            // Also inspect profiles.list[] for any profile explicitly overriding antialiasingMode="cleartype"
            const auto listProp = FindDirectJsonProperty(raw, profOpen, profClose, "list");
            if (listProp.found && raw[listProp.valStart] == '[') {
                size_t p = listProp.valStart + 1;
                const size_t listEnd = listProp.valEnd - 1;
                while (p < listEnd) {
                    p = SkipJsonWsAndComments(raw, p, listEnd);
                    if (p >= listEnd) break;
                    if (raw[p] == '{') {
                        const size_t itemClose = FindMatchingBracket(raw, p, listEnd);
                        if (itemClose == std::string::npos) break;
                        const auto itemAa = FindDirectJsonProperty(raw, p, itemClose, "antialiasingMode");
                        if (itemAa.found && raw[itemAa.valStart] == '"') {
                            std::string itemMode;
                            SkipJsonString(raw, itemAa.valStart, itemAa.valEnd, &itemMode);
                            if (ToLowerAscii(itemMode) == "cleartype") {
                                hasSubpixelProfileOverride = true;
                            }
                        }
                        p = itemClose + 1;
                    } else {
                        ++p;
                    }
                }
            }
        }
    }

    const std::string lo = ToLowerAscii(defMode);
    e.isImplicitDefault = defMode.empty();
    if (lo == "grayscale") {
        e.currentMode = hasSubpixelProfileOverride ? AppAaMode::Mixed : AppAaMode::Grayscale;
        e.rawDetail   = hasSubpixelProfileOverride
            ? L"defaults: grayscale · profile override: cleartype"
            : L"antialiasingMode: grayscale";
    } else if (lo == "aliased") {
        e.currentMode = AppAaMode::Aliased;
        e.rawDetail   = L"antialiasingMode: aliased";
    } else {
        e.currentMode = AppAaMode::Subpixel;
        e.rawDetail   = defMode.empty()
            ? L"antialiasingMode: cleartype (default)"
            : (L"antialiasingMode: " + Utf8ToWide(defMode));
    }
    return e;
}

bool ApplyWindowsTerminalGrayscale(const std::wstring& settingsPath, bool toGrayscale, std::wstring* outError) {
    std::string raw;
    if (!ReadUtf8File(settingsPath, raw)) {
        if (outError) *outError = L"Cannot read Windows Terminal settings.json";
        return false;
    }

    const size_t rootOpen = SkipJsonWsAndComments(raw, 0, raw.size());
    const size_t rootClose = (rootOpen < raw.size() && raw[rootOpen] == '{')
        ? FindMatchingBracket(raw, rootOpen, raw.size()) : std::string::npos;
    if (rootClose == std::string::npos) {
        if (outError) *outError = L"Invalid JSON root in Windows Terminal settings.json";
        return false;
    }

    auto profProp = FindDirectJsonProperty(raw, rootOpen, rootClose, "profiles");
    if (!profProp.found) {
        if (!toGrayscale) return true;
        raw = InsertJsonProperty(raw, rootOpen, rootClose, "profiles", "{\n        \"defaults\": {\n            \"antialiasingMode\": \"grayscale\"\n        }\n    }");
        return WriteUtf8FileAtomic(settingsPath, raw, outError);
    }
    if (raw[profProp.valStart] != '{') {
        if (outError) *outError = L"Unexpected profiles structure in Windows Terminal settings.json";
        return false;
    }

    size_t profOpen  = profProp.valStart;
    size_t profClose = profProp.valEnd - 1;
    auto defProp = FindDirectJsonProperty(raw, profOpen, profClose, "defaults");
    if (!defProp.found) {
        if (!toGrayscale) return true;
        raw = InsertJsonProperty(raw, profOpen, profClose, "defaults", "{\n            \"antialiasingMode\": \"grayscale\"\n        }");
        return WriteUtf8FileAtomic(settingsPath, raw, outError);
    }
    if (raw[defProp.valStart] != '{') {
        if (outError) *outError = L"Unexpected profiles.defaults structure in Windows Terminal settings.json";
        return false;
    }

    const size_t defOpen  = defProp.valStart;
    const size_t defClose = defProp.valEnd - 1;
    const auto aaProp = FindDirectJsonProperty(raw, defOpen, defClose, "antialiasingMode");

    if (toGrayscale) {
        if (aaProp.found) {
            raw.replace(aaProp.valStart, aaProp.valEnd - aaProp.valStart, "\"grayscale\"");
        } else {
            raw = InsertJsonProperty(raw, defOpen, defClose, "antialiasingMode", "\"grayscale\"");
        }
    } else {
        if (aaProp.found) {
            raw = RemoveJsonProperty(raw, defOpen, defClose, aaProp);
        }
    }
    return WriteUtf8FileAtomic(settingsPath, raw, outError);
}

// ============================================================================
// 3. Sublime Text 4 / 3 (`Preferences.sublime-settings` -> `font_options`)
// ============================================================================
static std::vector<std::string> ParseJsonStringArray(const std::string& s, size_t arrOpen, size_t arrClose) {
    std::vector<std::string> items;
    if (arrOpen >= arrClose || s[arrOpen] != '[') return items;
    size_t i = arrOpen + 1;
    while (i < arrClose) {
        i = SkipJsonWsAndComments(s, i, arrClose);
        if (i >= arrClose || s[i] == ']') break;
        if (s[i] == ',') { ++i; continue; }
        if (s[i] == '"') {
            std::string val;
            i = SkipJsonString(s, i, arrClose, &val);
            items.push_back(std::move(val));
        } else {
            ++i;
        }
    }
    return items;
}

AppAaEntry InspectSublimePreferencesFile(
    const std::wstring& id,
    const std::wstring& displayName,
    const std::wstring& prefsPath)
{
    AppAaEntry e{};
    e.id                 = id;
    e.family             = AppAaFamily::SublimeText;
    e.displayName        = displayName;
    e.configPath         = prefsPath;
    e.requiresAppRestart = false; // Sublime Text hot-reloads Preferences.sublime-settings immediately

    std::string raw;
    std::vector<std::string> opts;
    if (ReadUtf8File(prefsPath, raw)) {
        const size_t rootOpen = SkipJsonWsAndComments(raw, 0, raw.size());
        const size_t rootClose = (rootOpen < raw.size() && raw[rootOpen] == '{')
            ? FindMatchingBracket(raw, rootOpen, raw.size()) : std::string::npos;
        if (rootClose != std::string::npos) {
            const auto fp = FindDirectJsonProperty(raw, rootOpen, rootClose, "font_options");
            if (fp.found && raw[fp.valStart] == '[') {
                opts = ParseJsonStringArray(raw, fp.valStart, fp.valEnd - 1);
            }
        }
    }

    bool hasGray = false, hasSub = false, hasNoAa = false;
    for (const auto& o : opts) {
        const std::string lo = ToLowerAscii(o);
        if (lo == "gray_antialias")     hasGray = true;
        else if (lo == "subpixel_antialias") hasSub = true;
        else if (lo == "no_antialias")  hasNoAa = true;
    }

    e.isImplicitDefault = (!hasGray && !hasSub && !hasNoAa);
    if (hasNoAa) {
        e.currentMode = AppAaMode::Aliased;
        e.rawDetail   = L"font_options: no_antialias";
    } else if (hasGray && !hasSub) {
        e.currentMode = AppAaMode::Grayscale;
        e.rawDetail   = L"font_options: gray_antialias";
    } else if (hasGray && hasSub) {
        e.currentMode = AppAaMode::Mixed;
        e.rawDetail   = L"font_options: gray_antialias + subpixel_antialias";
    } else {
        e.currentMode = AppAaMode::Subpixel;
        e.rawDetail   = hasSub ? L"font_options: subpixel_antialias" : L"font_options: subpixel (default)";
    }
    return e;
}

bool ApplySublimeGrayscale(const std::wstring& prefsPath, bool toGrayscale, std::wstring* outError) {
    std::string raw;
    if (!ReadUtf8File(prefsPath, raw) || TrimAscii(raw).empty()) {
        if (!toGrayscale) return true;
        raw = "{\n\t\"font_options\": [\"gray_antialias\"]\n}\n";
        return WriteUtf8FileAtomic(prefsPath, raw, outError);
    }

    const size_t rootOpen = SkipJsonWsAndComments(raw, 0, raw.size());
    const size_t rootClose = (rootOpen < raw.size() && raw[rootOpen] == '{')
        ? FindMatchingBracket(raw, rootOpen, raw.size()) : std::string::npos;
    if (rootClose == std::string::npos) {
        if (outError) *outError = L"Invalid JSONC root in Sublime Preferences";
        return false;
    }

    const auto fp = FindDirectJsonProperty(raw, rootOpen, rootClose, "font_options");
    if (!fp.found) {
        if (!toGrayscale) return true;
        raw = InsertJsonProperty(raw, rootOpen, rootClose, "font_options", "[\"gray_antialias\"]");
        return WriteUtf8FileAtomic(prefsPath, raw, outError);
    }
    if (raw[fp.valStart] != '[') {
        if (outError) *outError = L"font_options is not a JSON array in Sublime Preferences";
        return false;
    }

    std::vector<std::string> opts = ParseJsonStringArray(raw, fp.valStart, fp.valEnd - 1);
    std::vector<std::string> nextOpts;
    for (const auto& o : opts) {
        const std::string lo = ToLowerAscii(o);
        if (lo == "gray_antialias" || lo == "subpixel_antialias" || lo == "no_antialias") continue;
        nextOpts.push_back(o);
    }
    if (toGrayscale) {
        nextOpts.push_back("gray_antialias");
    }

    if (nextOpts.empty() && !toGrayscale) {
        raw = RemoveJsonProperty(raw, rootOpen, rootClose, fp);
    } else {
        std::string arrJson = "[";
        for (size_t i = 0; i < nextOpts.size(); ++i) {
            if (i > 0) arrJson += ", ";
            arrJson += "\"" + nextOpts[i] + "\"";
        }
        arrJson += "]";
        raw.replace(fp.valStart, fp.valEnd - fp.valStart, arrJson);
    }
    return WriteUtf8FileAtomic(prefsPath, raw, outError);
}

// ============================================================================
// 4. Mozilla Firefox & Thunderbird (`user.js` / `prefs.js` cleartype_level)
// ============================================================================
static constexpr const char* kGeckoBlockBegin = "// >>> saeot grayscale antialiasing begin";
static constexpr const char* kGeckoBlockEnd   = "// <<< saeot grayscale antialiasing end";

AppAaEntry InspectGeckoProfileFiles(
    AppAaFamily family,
    const std::wstring& id,
    const std::wstring& displayName,
    const std::wstring& profileDir)
{
    AppAaEntry e{};
    e.id                 = id;
    e.family             = family;
    e.displayName        = displayName;
    e.configPath         = profileDir + L"\\user.js";
    e.secondaryPath      = profileDir + L"\\prefs.js";
    e.requiresAppRestart = true;

    int level = -1;
    bool found = false;

    std::string prefsTxt;
    if (ReadUtf8File(e.secondaryPath, prefsTxt)) {
        if (ParseGeckoClearTypeLevelFromText(prefsTxt, level)) found = true;
    }
    // user.js overrides prefs.js at every Gecko startup
    std::string userTxt;
    if (ReadUtf8File(e.configPath, userTxt)) {
        int uLvl = -1;
        if (ParseGeckoClearTypeLevelFromText(userTxt, uLvl)) {
            level = uLvl;
            found = true;
        }
    }

    e.isImplicitDefault = !found || (level < 0);
    if (found && level == 0) {
        e.currentMode = AppAaMode::Grayscale;
        e.rawDetail   = L"cleartype_level = 0 (Grayscale)";
    } else {
        e.currentMode = AppAaMode::Subpixel;
        e.rawDetail   = found
            ? (L"cleartype_level = " + std::to_wstring(level) + L" (ClearType)")
            : L"cleartype_level = -1 (ClearType default)";
    }
    return e;
}

bool ApplyGeckoProfileGrayscale(
    const std::wstring& userJsPath,
    const std::wstring& prefsJsPath,
    bool toGrayscale,
    std::wstring* outError)
{
    std::string userTxt;
    const bool hadUserJs = ReadUtf8File(userJsPath, userTxt);
    const std::string nl = hadUserJs ? DetectNewline(userTxt) : "\n";

    // Strip any existing saeot block from user.js first
    {
        const size_t bs = userTxt.find(kGeckoBlockBegin);
        if (bs != std::string::npos) {
            size_t be = userTxt.find(kGeckoBlockEnd, bs);
            if (be != std::string::npos) {
                be += std::strlen(kGeckoBlockEnd);
                while (be < userTxt.size() && (userTxt[be] == '\r' || userTxt[be] == '\n')) ++be;
                userTxt.erase(bs, be - bs);
            }
        }
    }

    if (toGrayscale) {
        if (!userTxt.empty() && userTxt.back() != '\n') userTxt += nl;
        userTxt += std::string(kGeckoBlockBegin) + nl +
                   "user_pref(\"gfx.font_rendering.cleartype_params.cleartype_level\", 0);" + nl +
                   std::string(kGeckoBlockEnd) + nl;
        return WriteUtf8FileAtomic(userJsPath, userTxt, outError);
    }

    // Revert: update/delete user.js and strip cleartype_level from prefs.js so stock ClearType returns
    if (hadUserJs) {
        if (TrimAscii(userTxt).empty()) {
            DeleteFileW(userJsPath.c_str());
        } else if (!WriteUtf8FileAtomic(userJsPath, userTxt, outError)) {
            return false;
        }
    }

    std::string prefsTxt;
    if (ReadUtf8File(prefsJsPath, prefsTxt)) {
        const std::string needle = "\"gfx.font_rendering.cleartype_params.cleartype_level\"";
        if (prefsTxt.find(needle) != std::string::npos) {
            const std::string pnl = DetectNewline(prefsTxt);
            std::istringstream iss(prefsTxt);
            std::string line;
            std::string rebuilt;
            rebuilt.reserve(prefsTxt.size());
            while (std::getline(iss, line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.find(needle) != std::string::npos) continue;
                rebuilt += line + pnl;
            }
            WriteUtf8FileAtomic(prefsJsPath, rebuilt, nullptr);
        }
    }
    return true;
}

// ============================================================================
// 5. PuTTY Registry (`HKCU\Software\SimonTatham\PuTTY\Sessions\Default%20Settings`)
// ============================================================================
static bool InspectPuTTYRegistry(const std::wstring& subKey, AppAaEntry& outEntry) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, subKey.c_str(), 0, KEY_READ, &hKey) != ERROR_SUCCESS || !hKey) {
        return false;
    }
    DWORD q = 0;
    DWORD sz = sizeof(q);
    DWORD type = 0;
    const bool hasVal = (RegQueryValueExW(hKey, L"FontQuality", nullptr, &type, reinterpret_cast<BYTE*>(&q), &sz) == ERROR_SUCCESS &&
                         type == REG_DWORD);
    RegCloseKey(hKey);

    outEntry.id                 = L"putty:default";
    outEntry.family             = AppAaFamily::PuTTY;
    outEntry.displayName        = L"PuTTY (Default Settings)";
    outEntry.configPath         = L"HKCU\\" + subKey;
    outEntry.secondaryPath      = subKey;
    outEntry.requiresAppRestart = true;
    outEntry.isImplicitDefault  = (!hasVal || q == 0);
    if (hasVal && q == 1) {
        outEntry.currentMode = AppAaMode::Grayscale;
        outEntry.rawDetail   = L"FontQuality = 1 (Antialiased / Grayscale)";
    } else if (hasVal && q == 2) {
        outEntry.currentMode = AppAaMode::Aliased;
        outEntry.rawDetail   = L"FontQuality = 2 (Non-Antialiased)";
    } else if (hasVal && q == 3) {
        outEntry.currentMode = AppAaMode::Subpixel;
        outEntry.rawDetail   = L"FontQuality = 3 (ClearType)";
    } else {
        outEntry.currentMode = AppAaMode::Subpixel;
        outEntry.rawDetail   = L"FontQuality = 0 (Default / ClearType)";
    }
    return true;
}

static bool ApplyPuTTYGrayscale(const std::wstring& subKey, bool toGrayscale, std::wstring* outError) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, subKey.c_str(), 0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS || !hKey) {
        if (outError) *outError = L"Cannot open PuTTY registry key";
        return false;
    }
    const DWORD val = toGrayscale ? 1u : 0u;
    const LONG rc = RegSetValueExW(hKey, L"FontQuality", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&val), sizeof(val));
    RegCloseKey(hKey);
    if (rc != ERROR_SUCCESS) {
        if (outError) *outError = L"Failed writing PuTTY FontQuality";
        return false;
    }
    return true;
}

// ============================================================================
// System-Wide Discovery & Batch Actions
// ============================================================================
std::vector<AppAaEntry> DiscoverAppAaStatuses(const AppAaDiscoveryRoots* rootsOverride) {
    std::vector<AppAaEntry> results;

    const std::wstring appDataRoaming = (rootsOverride && !rootsOverride->appDataRoaming.empty())
        ? rootsOverride->appDataRoaming : GetKnownFolderPath(CSIDL_APPDATA);
    const std::wstring appDataLocal = (rootsOverride && !rootsOverride->appDataLocal.empty())
        ? rootsOverride->appDataLocal : GetKnownFolderPath(CSIDL_LOCAL_APPDATA);

    // 1. JetBrains IDEs (%APPDATA%\JetBrains\<IDE><Ver>) & Android Studio (%APPDATA%\Google\AndroidStudio*)
    if (!appDataRoaming.empty()) {
        auto scanJbParent = [&](const std::wstring& parentDir, const std::wstring& namePrefix, bool androidStudioOnly) {
            if (!PathExistsDir(parentDir)) return;
            WIN32_FIND_DATAW fd{};
            HANDLE hFind = FindFirstFileW((parentDir + L"\\*").c_str(), &fd);
            if (hFind == INVALID_HANDLE_VALUE) return;
            std::vector<std::wstring> foundDirs;
            do {
                if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) continue;
                std::wstring dn(fd.cFileName);
                if (dn == L"." || dn == L"..") continue;
                if (androidStudioOnly && _wcsnicmp(dn.c_str(), L"AndroidStudio", 13) != 0) continue;
                const std::wstring full = parentDir + L"\\" + dn;
                if (!IsRecognizedJetBrainsConfigDirName(dn, full)) continue;
                foundDirs.push_back(dn);
            } while (FindNextFileW(hFind, &fd));
            FindClose(hFind);

            std::sort(foundDirs.begin(), foundDirs.end());
            for (const auto& dn : foundDirs) {
                const std::wstring uiLnf = parentDir + L"\\" + dn + L"\\options\\ui.lnf.xml";
                results.push_back(InspectJetBrainsUiLnfFile(namePrefix + dn, uiLnf));
            }
        };
        scanJbParent(appDataRoaming + L"\\JetBrains", L"JetBrains ", false);
        scanJbParent(appDataRoaming + L"\\Google",    L"Google ",    true);
    }

    // 2. Windows Terminal (Stable / Preview / Unpackaged)
    if (!appDataLocal.empty()) {
        struct WtTarget { const wchar_t* id; const wchar_t* name; std::wstring path; };
        const WtTarget wtTargets[] = {
            { L"wt:stable",     L"Windows Terminal",             appDataLocal + L"\\Packages\\Microsoft.WindowsTerminal_8wekyb3d8bbwe\\LocalState\\settings.json" },
            { L"wt:preview",    L"Windows Terminal Preview",     appDataLocal + L"\\Packages\\Microsoft.WindowsTerminalPreview_8wekyb3d8bbwe\\LocalState\\settings.json" },
            { L"wt:unpackaged", L"Windows Terminal (Portable)",  appDataLocal + L"\\Microsoft\\Windows Terminal\\settings.json" },
        };
        for (const auto& wt : wtTargets) {
            if (PathExistsFile(wt.path)) {
                results.push_back(InspectWindowsTerminalSettingsFile(wt.id, wt.name, wt.path));
            }
        }
    }

    // 3. Sublime Text 4 & 3
    if (!appDataRoaming.empty()) {
        struct StTarget { const wchar_t* id; const wchar_t* name; std::wstring dir; };
        const StTarget stTargets[] = {
            { L"st:4", L"Sublime Text",   appDataRoaming + L"\\Sublime Text\\Packages\\User" },
            { L"st:3", L"Sublime Text 3", appDataRoaming + L"\\Sublime Text 3\\Packages\\User" },
        };
        for (const auto& st : stTargets) {
            if (PathExistsDir(st.dir)) {
                results.push_back(InspectSublimePreferencesFile(st.id, st.name, st.dir + L"\\Preferences.sublime-settings"));
            }
        }
    }

    // 4. Mozilla Firefox & Thunderbird
    if (!appDataRoaming.empty()) {
        const auto ffProf = ResolveActiveGeckoProfile(appDataRoaming + L"\\Mozilla\\Firefox");
        if (!ffProf.dir.empty()) {
            results.push_back(InspectGeckoProfileFiles(
                AppAaFamily::Firefox, L"ff:" + ffProf.name,
                L"Mozilla Firefox (" + ffProf.name + L")", ffProf.dir));
        }
        const auto tbProf = ResolveActiveGeckoProfile(appDataRoaming + L"\\Thunderbird");
        if (!tbProf.dir.empty()) {
            results.push_back(InspectGeckoProfileFiles(
                AppAaFamily::Thunderbird, L"tb:" + tbProf.name,
                L"Mozilla Thunderbird (" + tbProf.name + L")", tbProf.dir));
        }
    }

    // 5. PuTTY (HKCU registry)
    {
        std::wstring puttyKey = L"Software\\SimonTatham\\PuTTY\\Sessions\\Default%20Settings";
        if (rootsOverride && !rootsOverride->puttyRegSubKey.empty()) {
            puttyKey = rootsOverride->puttyRegSubKey;
        }
        if (puttyKey != L"-") {
            AppAaEntry puttyEntry{};
            if (InspectPuTTYRegistry(puttyKey, puttyEntry)) {
                results.push_back(std::move(puttyEntry));
            }
        }
    }

    return results;
}

bool SetAppAaEntryToGrayscale(const AppAaEntry& entry, std::wstring* outError) {
    switch (entry.family) {
        case AppAaFamily::JetBrains:
            return ApplyJetBrainsUiLnfGrayscale(entry.configPath, true, outError);
        case AppAaFamily::WindowsTerminal:
            return ApplyWindowsTerminalGrayscale(entry.configPath, true, outError);
        case AppAaFamily::SublimeText:
            return ApplySublimeGrayscale(entry.configPath, true, outError);
        case AppAaFamily::Firefox:
        case AppAaFamily::Thunderbird:
            return ApplyGeckoProfileGrayscale(entry.configPath, entry.secondaryPath, true, outError);
        case AppAaFamily::PuTTY:
            return ApplyPuTTYGrayscale(entry.secondaryPath, true, outError);
        default:
            return false;
    }
}

bool RevertAppAaEntryToDefault(const AppAaEntry& entry, std::wstring* outError) {
    switch (entry.family) {
        case AppAaFamily::JetBrains:
            return ApplyJetBrainsUiLnfGrayscale(entry.configPath, false, outError);
        case AppAaFamily::WindowsTerminal:
            return ApplyWindowsTerminalGrayscale(entry.configPath, false, outError);
        case AppAaFamily::SublimeText:
            return ApplySublimeGrayscale(entry.configPath, false, outError);
        case AppAaFamily::Firefox:
        case AppAaFamily::Thunderbird:
            return ApplyGeckoProfileGrayscale(entry.configPath, entry.secondaryPath, false, outError);
        case AppAaFamily::PuTTY:
            return ApplyPuTTYGrayscale(entry.secondaryPath, false, outError);
        default:
            return false;
    }
}

int SetAllDetectedAppsToGrayscale(
    std::vector<AppAaEntry>* outUpdatedEntries,
    std::wstring* outSummary,
    const AppAaDiscoveryRoots* rootsOverride)
{
    auto entries = DiscoverAppAaStatuses(rootsOverride);
    int changed = 0;
    std::wstring names;
    for (const auto& e : entries) {
        if (e.currentMode == AppAaMode::Grayscale) continue;
        if (SetAppAaEntryToGrayscale(e, nullptr)) {
            ++changed;
            if (!names.empty()) names += L", ";
            names += e.displayName;
        }
    }
    if (outUpdatedEntries) *outUpdatedEntries = DiscoverAppAaStatuses(rootsOverride);
    if (outSummary) *outSummary = names;
    return changed;
}

int RevertAllDetectedAppsToDefault(
    std::vector<AppAaEntry>* outUpdatedEntries,
    std::wstring* outSummary,
    const AppAaDiscoveryRoots* rootsOverride)
{
    auto entries = DiscoverAppAaStatuses(rootsOverride);
    int changed = 0;
    std::wstring names;
    for (const auto& e : entries) {
        if (e.currentMode == AppAaMode::Subpixel && e.isImplicitDefault) continue;
        if (RevertAppAaEntryToDefault(e, nullptr)) {
            ++changed;
            if (!names.empty()) names += L", ";
            names += e.displayName;
        }
    }
    if (outUpdatedEntries) *outUpdatedEntries = DiscoverAppAaStatuses(rootsOverride);
    if (outSummary) *outSummary = names;
    return changed;
}

} // namespace saeot
