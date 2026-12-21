#include "saeot_ide_bridge.h"

#include <sddl.h>
#include <shlobj.h>
#include <algorithm>
#include <cwctype>
#include <sstream>

namespace saeot {

namespace {

std::wstring ToLowerW(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
    return s;
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), len, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWide(const std::string& u8) {
    if (u8.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, u8.c_str(), static_cast<int>(u8.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, u8.c_str(), static_cast<int>(u8.size()), out.data(), len);
    return out;
}

bool DirExistsW(const std::wstring& path) noexcept {
    if (path.empty()) return false;
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool FileExistsW(const std::wstring& path) noexcept {
    if (path.empty()) return false;
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

void EnsureDirectoriesRecursive(const std::wstring& dirPath) {
    if (dirPath.empty() || DirExistsW(dirPath)) return;
    size_t pos = dirPath.find_last_of(L"\\/");
    if (pos != std::wstring::npos && pos > 2u) {
        EnsureDirectoriesRecursive(dirPath.substr(0, pos));
    }
    CreateDirectoryW(dirPath.c_str(), nullptr);
}

bool ReadFileUtf8(const std::wstring& path, std::string& out) {
    out.clear();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0 || sz.QuadPart > 8 * 1024 * 1024) {
        CloseHandle(h);
        return false;
    }
    out.resize(static_cast<size_t>(sz.QuadPart));
    if (!out.empty()) {
        DWORD rd = 0;
        if (!ReadFile(h, out.data(), static_cast<DWORD>(out.size()), &rd, nullptr) || rd != out.size()) {
            CloseHandle(h);
            out.clear();
            return false;
        }
    }
    CloseHandle(h);
    return true;
}

bool WriteFileUtf8Atomic(const std::wstring& path, const std::string& data) {
    if (path.empty()) return false;
    size_t sl = path.find_last_of(L"\\/");
    if (sl != std::wstring::npos) {
        EnsureDirectoriesRecursive(path.substr(0, sl));
    }
    wchar_t tmpSuffix[64]{};
    swprintf_s(tmpSuffix, L".saeot_tmp.%lu.%lu", GetCurrentProcessId(), GetCurrentThreadId());
    const std::wstring tmpPath = path + tmpSuffix;

    auto writeOne = [&](const std::wstring& target) -> bool {
        HANDLE h = CreateFileW(target.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        DWORD wr = 0;
        const BOOL ok = data.empty() ? TRUE : WriteFile(h, data.data(), static_cast<DWORD>(data.size()), &wr, nullptr);
        CloseHandle(h);
        return ok && wr == data.size();
    };

    if (writeOne(tmpPath)) {
        if (MoveFileExW(tmpPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            return true;
        }
        DeleteFileW(tmpPath.c_str());
    }
    return writeOne(path);
}

std::wstring ResolveRoamingAppDataDir(const std::wstring& overrideDir) {
    if (!overrideDir.empty()) {
        std::wstring d = overrideDir;
        while (!d.empty() && (d.back() == L'\\' || d.back() == L'/')) d.pop_back();
        return d;
    }
    wchar_t buf[MAX_PATH * 2]{};
    // Use SHGetFolderPathW (shell32.dll only, ZERO ole32.dll dependency so saeot_hook DLLs stay lean!)
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, buf)) && buf[0]) {
        std::wstring out(buf);
        while (!out.empty() && (out.back() == L'\\' || out.back() == L'/')) out.pop_back();
        return out;
    }
    DWORD n = GetEnvironmentVariableW(L"APPDATA", buf, _countof(buf));
    if (n > 0 && n < _countof(buf)) {
        std::wstring out(buf, n);
        while (!out.empty() && (out.back() == L'\\' || out.back() == L'/')) out.pop_back();
        return out;
    }
    return {};
}

// ============================================================================
// VS Code Family Table & JSONC Marker Helpers
// ============================================================================
struct VsCodeEditorSpec {
    const wchar_t* editorId;
    const wchar_t* displayName;
    const wchar_t* appDataFolder;
    const wchar_t* processNameLower;
};

static constexpr VsCodeEditorSpec kVsCodeEditors[] = {
    { L"vscode",          L"VS Code",          L"Code",            L"code.exe" },
    { L"vscode-insiders", L"VS Code Insiders", L"Code - Insiders", L"code - insiders.exe" },
    { L"cursor",          L"Cursor",           L"Cursor",          L"cursor.exe" },
    { L"windsurf",        L"Windsurf",         L"Windsurf",        L"windsurf.exe" },
    { L"vscodium",        L"VSCodium",         L"VSCodium",        L"vscodium.exe" },
    { L"antigravity",     L"Antigravity",      L"Antigravity",     L"antigravity.exe" },
    { L"trae",            L"Trae",             L"Trae",            L"trae.exe" },
    { L"positron",        L"Positron",         L"Positron",        L"positron.exe" },
};

static constexpr const char* kVsCodeBlockBegin = "// [saeot-subword-bridge:begin]";
static constexpr const char* kVsCodeBlockEnd   = "// [saeot-subword-bridge:end]";

static constexpr const char* kVsCodeCommands[6] = {
    "cursorWordPartLeft",
    "cursorWordPartLeftSelect",
    "cursorWordPartRight",
    "cursorWordPartRightSelect",
    "deleteWordPartLeft",
    "deleteWordPartRight",
};

// Strips // and /* */ comments outside JSON string literals so we can inspect/edit JSONC safely.
std::string StripJsoncComments(const std::string& src) {
    std::string out;
    out.reserve(src.size());
    bool inStr = false;
    for (size_t i = 0; i < src.size(); ++i) {
        char c = src[i];
        if (inStr) {
            out.push_back(c);
            if (c == '\\' && i + 1u < src.size()) {
                out.push_back(src[++i]);
            } else if (c == '"') {
                inStr = false;
            }
            continue;
        }
        if (c == '"') {
            inStr = true;
            out.push_back(c);
            continue;
        }
        if (c == '/' && i + 1u < src.size() && src[i + 1u] == '/') {
            while (i < src.size() && src[i] != '\n') ++i;
            if (i < src.size()) out.push_back('\n');
            continue;
        }
        if (c == '/' && i + 1u < src.size() && src[i + 1u] == '*') {
            i += 2u;
            while (i + 1u < src.size() && !(src[i] == '*' && src[i + 1u] == '/')) ++i;
            if (i + 1u < src.size()) ++i;
            continue;
        }
        out.push_back(c);
    }
    return out;
}

// Finds the last non-whitespace, non-comment JSONC token in `text` (safe with strings, // and /* */ comments).
void FindLastJsoncCodeToken(const std::string& text, char& outCh, size_t& outPos) noexcept {
    outCh  = 0;
    outPos = std::string::npos;
    bool inStr = false;
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (inStr) {
            if (c == '\\' && i + 1u < text.size()) ++i;
            else if (c == '"') { inStr = false; outCh = '"'; outPos = i; }
            continue;
        }
        if (c == '"') { inStr = true; continue; }
        if (c == '/' && i + 1u < text.size() && text[i + 1u] == '/') {
            while (i < text.size() && text[i] != '\n') ++i;
            continue;
        }
        if (c == '/' && i + 1u < text.size() && text[i + 1u] == '*') {
            i += 2u;
            while (i + 1u < text.size() && !(text[i] == '*' && text[i + 1u] == '/')) ++i;
            if (i + 1u < text.size()) ++i;
            continue;
        }
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
            outCh  = c;
            outPos = i;
        }
    }
}

// Removes any existing `// [saeot-subword-bridge:begin] ... // [saeot-subword-bridge:end]` block
// cleanly, preserving previous-line newlines (crucial when the prior line ends with a // comment!)
// and trimming any orphaned trailing comma right before `]`.
std::string StripSaeotVsCodeBlock(const std::string& raw, bool* outFound = nullptr) {
    if (outFound) *outFound = false;
    size_t b = raw.find(kVsCodeBlockBegin);
    if (b == std::string::npos) return raw;
    size_t e = raw.find(kVsCodeBlockEnd, b);
    if (e == std::string::npos) return raw;
    if (outFound) *outFound = true;

    // Back up only over leading horizontal indentation on the begin-marker line (keep prior line's \n intact!)
    size_t lineStart = b;
    while (lineStart > 0 && (raw[lineStart - 1u] == ' ' || raw[lineStart - 1u] == '\t')) {
        --lineStart;
    }

    size_t lineEnd = e + strlen(kVsCodeBlockEnd);
    while (lineEnd < raw.size() && (raw[lineEnd] == ' ' || raw[lineEnd] == '\t' || raw[lineEnd] == ',')) {
        ++lineEnd;
    }
    if (lineEnd < raw.size() && raw[lineEnd] == '\r') ++lineEnd;
    if (lineEnd < raw.size() && raw[lineEnd] == '\n') ++lineEnd;

    std::string prefix = raw.substr(0, lineStart);
    std::string suffix = raw.substr(lineEnd);

    // If the next non-whitespace token in suffix is `]`, trim any orphaned trailing comma in prefix (comment-aware)
    size_t sIdx = 0;
    while (sIdx < suffix.size() && (suffix[sIdx] == ' ' || suffix[sIdx] == '\t' || suffix[sIdx] == '\r' || suffix[sIdx] == '\n')) {
        ++sIdx;
    }
    if (sIdx < suffix.size() && suffix[sIdx] == ']') {
        char lastCh = 0;
        size_t lastPos = std::string::npos;
        FindLastJsoncCodeToken(prefix, lastCh, lastPos);
        if (lastCh == ',' && lastPos != std::string::npos && lastPos < prefix.size()) {
            prefix.erase(lastPos, 1u);
        }
    }
    return prefix + suffix;
}

std::string BuildVsCodeBridgeBlockUtf8(MacInputTriggerKey effectiveTrigger) {
    std::ostringstream oss;
    if (DoesIdeBridgeUseFunctionKeyTranslation(effectiveTrigger)) {
        // Zero-conflict F13..F16 bridge: MacInputEngine translates CapsLock/RightCtrl + (Shift?) + Arrow/BS/Del -> F13..F16
        oss << "  " << kVsCodeBlockBegin << "\n"
            << "  { \"key\": \"f13\", \"command\": \"cursorWordPartLeft\", \"when\": \"textInputFocus\" },\n"
            << "  { \"key\": \"shift+f13\", \"command\": \"cursorWordPartLeftSelect\", \"when\": \"textInputFocus\" },\n"
            << "  { \"key\": \"f14\", \"command\": \"cursorWordPartRight\", \"when\": \"textInputFocus\" },\n"
            << "  { \"key\": \"shift+f14\", \"command\": \"cursorWordPartRightSelect\", \"when\": \"textInputFocus\" },\n"
            << "  { \"key\": \"f15\", \"command\": \"deleteWordPartLeft\", \"when\": \"textInputFocus && !editorReadonly\" },\n"
            << "  { \"key\": \"f16\", \"command\": \"deleteWordPartRight\", \"when\": \"textInputFocus && !editorReadonly\" }\n"
            << "  " << kVsCodeBlockEnd << "\n";
        return oss.str();
    }
    const char* trig = (effectiveTrigger == MacInputTriggerKey::CtrlAlt) ? "ctrl+alt" : "alt";
    oss << "  " << kVsCodeBlockBegin << "\n"
        << "  { \"key\": \"" << trig << "+left\", \"command\": \"cursorWordPartLeft\", \"when\": \"textInputFocus\" },\n"
        << "  { \"key\": \"" << trig << "+shift+left\", \"command\": \"cursorWordPartLeftSelect\", \"when\": \"textInputFocus\" },\n"
        << "  { \"key\": \"" << trig << "+right\", \"command\": \"cursorWordPartRight\", \"when\": \"textInputFocus\" },\n"
        << "  { \"key\": \"" << trig << "+shift+right\", \"command\": \"cursorWordPartRightSelect\", \"when\": \"textInputFocus\" },\n"
        << "  { \"key\": \"" << trig << "+backspace\", \"command\": \"deleteWordPartLeft\", \"when\": \"textInputFocus && !editorReadonly\" },\n"
        << "  { \"key\": \"" << trig << "+delete\", \"command\": \"deleteWordPartRight\", \"when\": \"textInputFocus && !editorReadonly\" }\n"
        << "  " << kVsCodeBlockEnd << "\n";
    return oss.str();
}

// ============================================================================
// JetBrains XML Helpers
// ============================================================================
static constexpr const wchar_t* kJetBrainsKeymapDisplayName = L"saeot macOS Subword";
static constexpr const wchar_t* kJetBrainsKeymapFileName    = L"saeot macOS Subword.xml";

static constexpr const char* kJetBrainsActions[6] = {
    "EditorPreviousWordInDifferentHumpsMode",
    "EditorPreviousWordInDifferentHumpsModeWithSelection",
    "EditorNextWordInDifferentHumpsMode",
    "EditorNextWordInDifferentHumpsModeWithSelection",
    "EditorDeleteToWordStartInDifferentHumpsMode",
    "EditorDeleteToWordEndInDifferentHumpsMode",
};

std::string XmlEscapeAttrUtf8(const std::string& in) {
    std::string out;
    out.reserve(in.size() + 8u);
    for (char c : in) {
        switch (c) {
            case '&':  out += "&amp;";  break;
            case '<':  out += "&lt;";   break;
            case '>':  out += "&gt;";   break;
            case '"':  out += "&quot;"; break;
            case '\'': out += "&apos;"; break;
            default:   out.push_back(c); break;
        }
    }
    return out;
}

std::string XmlUnescapeAttrUtf8(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '&') {
            if (in.compare(i, 5, "&amp;") == 0)  { out.push_back('&'); i += 4; continue; }
            if (in.compare(i, 4, "&lt;") == 0)   { out.push_back('<'); i += 3; continue; }
            if (in.compare(i, 4, "&gt;") == 0)   { out.push_back('>'); i += 3; continue; }
            if (in.compare(i, 6, "&quot;") == 0) { out.push_back('"'); i += 5; continue; }
            if (in.compare(i, 6, "&apos;") == 0) { out.push_back('\''); i += 5; continue; }
        }
        out.push_back(in[i]);
    }
    return out;
}

std::string ExtractXmlAttributeUtf8(const std::string& xml, const char* elemName, const char* attrName) {
    const std::string open = std::string("<") + elemName;
    size_t pos = xml.find(open);
    while (pos != std::string::npos) {
        size_t gt = xml.find('>', pos);
        if (gt == std::string::npos) break;
        std::string tag = xml.substr(pos, gt - pos + 1u);
        const std::string needle = std::string(attrName) + "=\"";
        size_t a = tag.find(needle);
        if (a != std::string::npos) {
            size_t vs = a + needle.size();
            size_t ve = tag.find('"', vs);
            if (ve != std::string::npos) {
                return XmlUnescapeAttrUtf8(tag.substr(vs, ve - vs));
            }
        }
        pos = xml.find(open, gt + 1u);
    }
    return {};
}

bool IsRecognizedJetBrainsDirName(const std::wstring& nameLower) noexcept {
    static constexpr const wchar_t* kPrefixes[] = {
        L"rider", L"intellijidea", L"ideaic", L"pycharm", L"webstorm",
        L"clion", L"goland", L"phpstorm", L"rustrover", L"datagrip",
        L"rubymine", L"aqua", L"androidstudio", L"dataspell"
    };
    for (const wchar_t* p : kPrefixes) {
        if (nameLower.rfind(p, 0) == 0) return true;
    }
    return false;
}

std::string BuildJetBrainsKeymapXmlUtf8(const std::string& parentKeymap, MacInputTriggerKey effectiveTrigger) {
    const std::string safeParent = parentKeymap.empty() ? "$default" : parentKeymap;
    if (DoesIdeBridgeUseFunctionKeyTranslation(effectiveTrigger)) {
        // CapsLock / RightCtrl: bind zero-conflict F13..F16 (100% preserves EVERY parent IDE shortcut!)
        std::ostringstream oss;
        oss << "<keymap version=\"1\" name=\"saeot macOS Subword\" parent=\"" << XmlEscapeAttrUtf8(safeParent) << "\">\n"
            << "  <!-- Managed by saeot (Opt-in InDifferentHumpsMode macOS Subword Bridge · CapsLock/F13-F16 zero-conflict) -->\n"
            << "  <action id=\"EditorPreviousWordInDifferentHumpsMode\">\n"
            << "    <keyboard-shortcut first-keystroke=\"F13\" />\n"
            << "  </action>\n"
            << "  <action id=\"EditorPreviousWordInDifferentHumpsModeWithSelection\">\n"
            << "    <keyboard-shortcut first-keystroke=\"shift F13\" />\n"
            << "  </action>\n"
            << "  <action id=\"EditorNextWordInDifferentHumpsMode\">\n"
            << "    <keyboard-shortcut first-keystroke=\"F14\" />\n"
            << "  </action>\n"
            << "  <action id=\"EditorNextWordInDifferentHumpsModeWithSelection\">\n"
            << "    <keyboard-shortcut first-keystroke=\"shift F14\" />\n"
            << "  </action>\n"
            << "  <action id=\"EditorDeleteToWordStartInDifferentHumpsMode\">\n"
            << "    <keyboard-shortcut first-keystroke=\"F15\" />\n"
            << "  </action>\n"
            << "  <action id=\"EditorDeleteToWordEndInDifferentHumpsMode\">\n"
            << "    <keyboard-shortcut first-keystroke=\"F16\" />\n"
            << "  </action>\n"
            << "</keymap>\n";
        return oss.str();
    }

    const bool isCtrlAlt = (effectiveTrigger == MacInputTriggerKey::CtrlAlt);
    const char* mod = isCtrlAlt ? "control alt" : "alt";

    const std::wstring parentLow = ToLowerW(Utf8ToWide(safeParent));
    const bool isVs2022 = (parentLow.find(L"visual studio 2022") != std::wstring::npos);
    const bool isVs = isVs2022 ||
                      (parentLow.find(L"visual studio") != std::wstring::npos) ||
                      (parentLow.find(L"resharper") != std::wstring::npos) ||
                      (parentLow.find(L"visual assist") != std::wstring::npos);
    const bool isVsCode = (parentLow.find(L"vscode") != std::wstring::npos);
    const bool isVisualAssist = (parentLow.find(L"visual assist") != std::wstring::npos);

    std::ostringstream oss;
    oss << "<keymap version=\"1\" name=\"saeot macOS Subword\" parent=\"" << XmlEscapeAttrUtf8(safeParent) << "\">\n"
        << "  <!-- Managed by saeot (Opt-in InDifferentHumpsMode macOS Subword Bridge) -->\n";

    // Non-destructively free conflicting parent keymap shortcuts while preserving all non-conflicting bindings!
    if (!isCtrlAlt) {
        // $default (inherited by all Windows keymaps) binds $Undo to alt BACK_SPACE + control Z
        oss << "  <action id=\"$Undo\">\n"
            << "    <keyboard-shortcut first-keystroke=\"control Z\" />\n"
            << "  </action>\n";
        // $default / Visual Studio / ReSharper bind SafeDelete to alt DELETE
        if (isVs) {
            oss << "  <action id=\"SafeDelete\">\n"
                << "    <keyboard-shortcut first-keystroke=\"control R\" second-keystroke=\"D\" />\n"
                << "    <keyboard-shortcut first-keystroke=\"control R\" second-keystroke=\"control D\" />\n"
                << "  </action>\n";
        } else {
            oss << "  <action id=\"SafeDelete\" />\n";
        }
        // $default / Visual Studio / Emacs bind PreviousTab & NextTab to alt LEFT / alt RIGHT
        // (Visual Studio 2022 already uses control alt PAGE_UP/PAGE_DOWN, so leave it intact!)
        if (!isVs2022) {
            oss << "  <action id=\"PreviousTab\" />\n"
                << "  <action id=\"NextTab\" />\n";
        }
        // Visual Studio 2022 binds CodeCompletion to alt RIGHT in addition to control SPACE / control J
        if (isVs2022) {
            oss << "  <action id=\"CodeCompletion\">\n"
                << "    <keyboard-shortcut first-keystroke=\"control SPACE\" />\n"
                << "    <keyboard-shortcut first-keystroke=\"control J\" />\n"
                << "  </action>\n";
        }
        // Visual Studio / VS 2022 / ReSharper bind EditorLeft/RightWithSelection to shift alt LEFT/RIGHT + shift LEFT/RIGHT
        if (isVs) {
            oss << "  <action id=\"EditorLeftWithSelection\">\n"
                << "    <keyboard-shortcut first-keystroke=\"shift LEFT\" />\n"
                << "  </action>\n"
                << "  <action id=\"EditorRightWithSelection\">\n"
                << "    <keyboard-shortcut first-keystroke=\"shift RIGHT\" />\n"
                << "  </action>\n";
        }
        // VSCode / Visual Assist bind Back/Forward to alt LEFT/RIGHT
        if (isVsCode || isVisualAssist) {
            oss << "  <action id=\"Back\">\n"
                << "    <mouse-shortcut keystroke=\"button4\" />\n"
                << "  </action>\n"
                << "  <action id=\"Forward\">\n"
                << "    <mouse-shortcut keystroke=\"button5\" />\n"
                << "  </action>\n";
        }
        if (isVsCode) {
            oss << "  <action id=\"EditorSelectWord\" />\n"
                << "  <action id=\"SmartUnSelect\" />\n";
        }
    } else {
        // Ctrl+Alt trigger: $default binds Back/Forward to control alt LEFT/RIGHT; VS binds EditorSelectWord to control alt RIGHT
        oss << "  <action id=\"Back\">\n"
            << "    <mouse-shortcut keystroke=\"button4\" />\n"
            << "  </action>\n"
            << "  <action id=\"Forward\">\n"
            << "    <mouse-shortcut keystroke=\"button5\" />\n"
            << "  </action>\n";
        if (isVs) {
            oss << "  <action id=\"EditorSelectWord\">\n"
                << "    <keyboard-shortcut first-keystroke=\"shift alt EQUALS\" />\n"
                << "    <keyboard-shortcut first-keystroke=\"control W\" />\n"
                << "  </action>\n";
        }
    }

    oss << "  <action id=\"EditorPreviousWordInDifferentHumpsMode\">\n"
        << "    <keyboard-shortcut first-keystroke=\"" << mod << " LEFT\" />\n"
        << "  </action>\n"
        << "  <action id=\"EditorPreviousWordInDifferentHumpsModeWithSelection\">\n"
        << "    <keyboard-shortcut first-keystroke=\"shift " << mod << " LEFT\" />\n"
        << "  </action>\n"
        << "  <action id=\"EditorNextWordInDifferentHumpsMode\">\n"
        << "    <keyboard-shortcut first-keystroke=\"" << mod << " RIGHT\" />\n"
        << "  </action>\n"
        << "  <action id=\"EditorNextWordInDifferentHumpsModeWithSelection\">\n"
        << "    <keyboard-shortcut first-keystroke=\"shift " << mod << " RIGHT\" />\n"
        << "  </action>\n"
        << "  <action id=\"EditorDeleteToWordStartInDifferentHumpsMode\">\n"
        << "    <keyboard-shortcut first-keystroke=\"" << mod << " BACK_SPACE\" />\n"
        << "  </action>\n"
        << "  <action id=\"EditorDeleteToWordEndInDifferentHumpsMode\">\n"
        << "    <keyboard-shortcut first-keystroke=\"" << mod << " DELETE\" />\n"
        << "  </action>\n"
        << "</keymap>\n";
    return oss.str();
}

std::string UpdateOptionsKeymapXmlUtf8(const std::string& existingXml, const std::string& targetActiveName) {
    const std::string activeElem = "<active_keymap name=\"" + XmlEscapeAttrUtf8(targetActiveName) + "\" />";
    if (existingXml.empty()) {
        return "<application>\n  <component name=\"KeymapManager\">\n    " + activeElem + "\n  </component>\n</application>\n";
    }
    size_t pos = existingXml.find("<active_keymap");
    if (pos != std::string::npos) {
        size_t gt = existingXml.find('>', pos);
        if (gt != std::string::npos) {
            return existingXml.substr(0, pos) + activeElem + existingXml.substr(gt + 1u);
        }
    }
    size_t compEnd = existingXml.find("</component>");
    if (compEnd != std::string::npos) {
        return existingXml.substr(0, compEnd) + "    " + activeElem + "\n  " + existingXml.substr(compEnd);
    }
    return "<application>\n  <component name=\"KeymapManager\">\n    " + activeElem + "\n  </component>\n</application>\n";
}

} // namespace

// ============================================================================
// Cross-Process TSF Read IPC Mailbox
// ============================================================================
HANDLE CreateOrOpenTsfReadIpcMapping(bool createIfMissing, SaeotTsfReadIpc** outView) noexcept {
    if (outView) *outView = nullptr;
    HANDLE hMap = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, kTsfReadIpcMapName);
    bool created = false;
    if (!hMap && createIfMissing) {
        SECURITY_ATTRIBUTES sa{};
        sa.nLength = sizeof(sa);
        PSECURITY_DESCRIPTOR pSd = nullptr;
        // Medium-IL compatible SDDL: SYSTEM + Admins + Authenticated Users RW, Medium Integrity mandatory label
        const wchar_t* sddl = L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;GA;;;AU)S:(ML;;NW;;;ME)";
        if (ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &pSd, nullptr)) {
            sa.lpSecurityDescriptor = pSd;
            hMap = CreateFileMappingW(
                INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0,
                static_cast<DWORD>(sizeof(SaeotTsfReadIpc)), kTsfReadIpcMapName);
            created = (hMap != nullptr && GetLastError() != ERROR_ALREADY_EXISTS);
            LocalFree(pSd);
        } else {
            hMap = CreateFileMappingW(
                INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
                static_cast<DWORD>(sizeof(SaeotTsfReadIpc)), kTsfReadIpcMapName);
            created = (hMap != nullptr && GetLastError() != ERROR_ALREADY_EXISTS);
        }
    }
    if (!hMap) return nullptr;

    auto* view = reinterpret_cast<SaeotTsfReadIpc*>(MapViewOfFile(hMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SaeotTsfReadIpc)));
    if (!view) {
        CloseHandle(hMap);
        return nullptr;
    }
    if (created || view->magic != kTsfReadIpcMagic) {
        ZeroMemory(view, sizeof(SaeotTsfReadIpc));
        view->magic   = kTsfReadIpcMagic;
        view->version = kTsfReadIpcVersion;
    }
    if (outView) *outView = view;
    return hMap;
}

void CloseTsfReadIpcMapping(HANDLE& hMap, SaeotTsfReadIpc*& view) noexcept {
    if (view) {
        UnmapViewOfFile(view);
        view = nullptr;
    }
    if (hMap) {
        CloseHandle(hMap);
        hMap = nullptr;
    }
}

// ============================================================================
// Process Family Classifiers
// ============================================================================
bool IsVsCodeFamilyProcessName(const std::wstring& procNameLower) noexcept {
    if (procNameLower.empty()) return false;
    for (const auto& spec : kVsCodeEditors) {
        if (procNameLower == spec.processNameLower) return true;
    }
    return false;
}

bool IsElectronOrMonacoProcessName(const std::wstring& procNameLower) noexcept {
    if (procNameLower.empty()) return false;
    if (IsVsCodeFamilyProcessName(procNameLower)) return true;
    static constexpr const wchar_t* kElectronApps[] = {
        L"electron.exe", L"notion.exe", L"obsidian.exe", L"slack.exe",
        L"discord.exe", L"discordcanary.exe", L"discordptb.exe",
        L"teams.exe", L"ms-teams.exe", L"postman.exe", L"insomnia.exe",
        L"figma.exe", L"linear.exe", L"githubdesktop.exe", L"gitkraken.exe",
        L"logseq.exe", L"anytype.exe", L"craft.exe", L"element.exe",
        L"mattermost.exe", L"signal.exe", L"whatsapp.exe", L"spotify.exe",
        L"chrome.exe", L"msedge.exe", L"brave.exe", L"vivaldi.exe",
        L"opera.exe", L"whale.exe", L"arc.exe", L"chromium.exe"
    };
    for (const wchar_t* a : kElectronApps) {
        if (procNameLower == a) return true;
    }
    return false;
}

bool IsJetBrainsIdeProcessName(const std::wstring& procNameLower) noexcept {
    if (procNameLower.empty()) return false;
    static constexpr const wchar_t* kJbProcs[] = {
        L"rider64.exe", L"rider.exe",
        L"idea64.exe", L"idea.exe",
        L"pycharm64.exe", L"pycharm.exe",
        L"webstorm64.exe", L"webstorm.exe",
        L"clion64.exe", L"clion.exe",
        L"goland64.exe", L"goland.exe",
        L"phpstorm64.exe", L"phpstorm.exe",
        L"rustrover64.exe", L"rustrover.exe",
        L"datagrip64.exe", L"datagrip.exe",
        L"rubymine64.exe", L"rubymine.exe",
        L"aqua64.exe", L"aqua.exe",
        L"dataspell64.exe", L"dataspell.exe",
        L"studio64.exe", L"studio.exe",
        L"jetbrains_client64.exe", L"fleet.exe"
    };
    for (const wchar_t* p : kJbProcs) {
        if (procNameLower == p) return true;
    }
    return false;
}

bool DoesIdeBridgeUseFunctionKeyTranslation(MacInputTriggerKey effectiveTrigger) noexcept {
    return effectiveTrigger == MacInputTriggerKey::CapsLock ||
           effectiveTrigger == MacInputTriggerKey::RightCtrl;
}

// ============================================================================
// VS Code Family keybindings.json Bridge Implementation
// ============================================================================
VsCodeBridgeEditorStatus InspectVsCodeKeybindingsFile(
    const std::wstring& editorId,
    const std::wstring& displayName,
    const std::wstring& processNameLower,
    const std::wstring& userDir)
{
    VsCodeBridgeEditorStatus st{};
    st.editorId         = editorId;
    st.displayName      = displayName;
    st.processNameLower = processNameLower;
    st.userDir          = userDir;
    st.keybindingsPath  = userDir + L"\\keybindings.json";
    st.userDirExists    = DirExistsW(userDir);
    st.keybindingsExists = FileExistsW(st.keybindingsPath);

    std::string raw;
    if (!st.keybindingsExists || !ReadFileUtf8(st.keybindingsPath, raw)) {
        return st;
    }

    st.hasSaeotBlock = (raw.find(kVsCodeBlockBegin) != std::string::npos &&
                        raw.find(kVsCodeBlockEnd) != std::string::npos);

    const std::string clean = StripJsoncComments(raw);
    int found = 0;
    for (const char* cmd : kVsCodeCommands) {
        const std::string quoted = std::string("\"") + cmd + "\"";
        if (clean.find(quoted) != std::string::npos) {
            ++found;
        }
    }
    st.registeredCount = found;
    if (clean.find("\"f13\"") != std::string::npos) {
        st.boundTriggerPrefix = L"f13..f16";
    } else if (clean.find("\"ctrl+alt+left\"") != std::string::npos) {
        st.boundTriggerPrefix = L"ctrl+alt";
    } else if (clean.find("\"alt+left\"") != std::string::npos) {
        st.boundTriggerPrefix = L"alt";
    }
    return st;
}

bool InstallVsCodeKeybindingsFile(
    const std::wstring& keybindingsPath,
    MacInputTriggerKey effectiveTrigger,
    std::wstring* outError)
{
    if (outError) outError->clear();
    if (keybindingsPath.empty()) {
        if (outError) *outError = L"Invalid keybindings.json path";
        return false;
    }

    std::string existing;
    ReadFileUtf8(keybindingsPath, existing);

    // Strip UTF-8 BOM if present
    if (existing.size() >= 3 &&
        static_cast<uint8_t>(existing[0]) == 0xEF &&
        static_cast<uint8_t>(existing[1]) == 0xBB &&
        static_cast<uint8_t>(existing[2]) == 0xBF) {
        existing.erase(0, 3);
    }

    // Remove previous saeot block cleanly for 100% idempotency
    std::string base = StripSaeotVsCodeBlock(existing);
    const std::string block = BuildVsCodeBridgeBlockUtf8(effectiveTrigger);

    // Locate the final closing `]` outside strings & comments
    size_t closeBracket = std::string::npos;
    bool inStr = false;
    for (size_t i = 0; i < base.size(); ++i) {
        char c = base[i];
        if (inStr) {
            if (c == '\\' && i + 1u < base.size()) ++i;
            else if (c == '"') inStr = false;
            continue;
        }
        if (c == '"') { inStr = true; continue; }
        if (c == '/' && i + 1u < base.size() && base[i + 1u] == '/') {
            while (i < base.size() && base[i] != '\n') ++i;
            continue;
        }
        if (c == '/' && i + 1u < base.size() && base[i + 1u] == '*') {
            i += 2u;
            while (i + 1u < base.size() && !(base[i] == '*' && base[i + 1u] == '/')) ++i;
            if (i + 1u < base.size()) ++i;
            continue;
        }
        if (c == ']') closeBracket = i;
    }

    std::string output;
    if (closeBracket == std::string::npos) {
        // Fresh or empty file
        output = "[\n" + block + "]\n";
    } else {
        std::string before = base.substr(0, closeBracket);
        std::string after  = base.substr(closeBracket);

        // Inspect last meaningful code character before `]` (tracking exact index outside strings & comments!)
        char lastToken = 0;
        size_t lastTokenPos = std::string::npos;
        FindLastJsoncCodeToken(before, lastToken, lastTokenPos);

        // Trim trailing spaces right before `]`
        while (!before.empty() && (before.back() == ' ' || before.back() == '\t')) {
            before.pop_back();
        }
        const bool needComma = (lastToken != 0 && lastToken != '[' && lastToken != ',');
        if (needComma && lastTokenPos != std::string::npos && lastTokenPos < before.size()) {
            // Insert comma strictly after the last non-comment JSON token (never inside a trailing // comment!)
            before.insert(lastTokenPos + 1u, ",");
        }
        if (!before.empty() && before.back() != '\n') {
            before.push_back('\n');
        }
        output = before + block + after;
    }

    if (!WriteFileUtf8Atomic(keybindingsPath, output)) {
        if (outError) *outError = L"Failed writing " + keybindingsPath;
        return false;
    }
    return true;
}

bool RemoveVsCodeKeybindingsFile(
    const std::wstring& keybindingsPath,
    std::wstring* outError)
{
    if (outError) outError->clear();
    if (!FileExistsW(keybindingsPath)) return true;

    std::string existing;
    if (!ReadFileUtf8(keybindingsPath, existing)) {
        if (outError) *outError = L"Failed reading " + keybindingsPath;
        return false;
    }
    bool found = false;
    std::string cleaned = StripSaeotVsCodeBlock(existing, &found);
    if (!found) return true;

    if (!WriteFileUtf8Atomic(keybindingsPath, cleaned)) {
        if (outError) *outError = L"Failed updating " + keybindingsPath;
        return false;
    }
    return true;
}

std::vector<VsCodeBridgeEditorStatus> InspectVsCodeKeybindingsBridgeStatuses(const std::wstring& appDataOverride) {
    std::vector<VsCodeBridgeEditorStatus> out;
    const std::wstring appData = ResolveRoamingAppDataDir(appDataOverride);
    if (appData.empty()) return out;

    for (const auto& spec : kVsCodeEditors) {
        const std::wstring userDir = appData + L"\\" + spec.appDataFolder + L"\\User";
        VsCodeBridgeEditorStatus st = InspectVsCodeKeybindingsFile(
            spec.editorId, spec.displayName, spec.processNameLower, userDir);
        if (st.userDirExists || st.keybindingsExists) {
            out.push_back(std::move(st));
        }
    }
    return out;
}

int InstallAllDetectedVsCodeBridges(
    MacInputTriggerKey effectiveTrigger,
    std::wstring* outSummary,
    const std::wstring& appDataOverride)
{
    const auto statuses = InspectVsCodeKeybindingsBridgeStatuses(appDataOverride);
    int updated = 0;
    std::wstring names;
    for (const auto& st : statuses) {
        if (InstallVsCodeKeybindingsFile(st.keybindingsPath, effectiveTrigger, nullptr)) {
            ++updated;
            if (!names.empty()) names += L", ";
            names += st.displayName;
        }
    }
    if (outSummary) *outSummary = names;
    return updated;
}

int RemoveAllDetectedVsCodeBridges(
    std::wstring* outSummary,
    const std::wstring& appDataOverride)
{
    const auto statuses = InspectVsCodeKeybindingsBridgeStatuses(appDataOverride);
    int removed = 0;
    std::wstring names;
    for (const auto& st : statuses) {
        if (st.hasSaeotBlock && RemoveVsCodeKeybindingsFile(st.keybindingsPath, nullptr)) {
            ++removed;
            if (!names.empty()) names += L", ";
            names += st.displayName;
        }
    }
    if (outSummary) *outSummary = names;
    return removed;
}

int SyncRegisteredVsCodeBridgesForTrigger(
    MacInputTriggerKey effectiveTrigger,
    std::wstring* outSummary,
    const std::wstring& appDataOverride)
{
    const std::wstring expectedPrefix = DoesIdeBridgeUseFunctionKeyTranslation(effectiveTrigger)
        ? L"f13..f16"
        : ((effectiveTrigger == MacInputTriggerKey::CtrlAlt) ? L"ctrl+alt" : L"alt");
    const auto statuses = InspectVsCodeKeybindingsBridgeStatuses(appDataOverride);
    int updated = 0;
    std::wstring names;
    for (const auto& st : statuses) {
        if (!st.hasSaeotBlock) continue;
        if (st.registeredCount >= 6 && st.boundTriggerPrefix == expectedPrefix) continue;
        if (InstallVsCodeKeybindingsFile(st.keybindingsPath, effectiveTrigger, nullptr)) {
            ++updated;
            if (!names.empty()) names += L", ";
            names += st.displayName;
        }
    }
    if (outSummary) *outSummary = names;
    return updated;
}

bool IsVsCodeProcessBridgeRegistered(
    const std::wstring& procNameLower,
    const std::wstring& appDataOverride)
{
    if (procNameLower.empty()) return false;
    const std::wstring appData = ResolveRoamingAppDataDir(appDataOverride);
    if (appData.empty()) return false;
    for (const auto& spec : kVsCodeEditors) {
        if (procNameLower == spec.processNameLower) {
            const std::wstring userDir = appData + L"\\" + spec.appDataFolder + L"\\User";
            const auto st = InspectVsCodeKeybindingsFile(spec.editorId, spec.displayName, spec.processNameLower, userDir);
            return st.registeredCount >= 6;
        }
    }
    return false;
}

// ============================================================================
// JetBrains IDE `InDifferentHumpsMode` Keymap Bridge Implementation
// ============================================================================
JetBrainsBridgeIdeStatus InspectJetBrainsConfigDir(
    const std::wstring& ideName,
    const std::wstring& configDir)
{
    JetBrainsBridgeIdeStatus st{};
    st.ideName              = ideName;
    st.configDir            = configDir;
    st.keymapXmlPath        = configDir + L"\\keymaps\\" + kJetBrainsKeymapFileName;
    // JetBrains KeymapManager is RoamingType.PER_OS on Windows -> reads options\windows\keymap.xml!
    const std::wstring winOptPath  = configDir + L"\\options\\windows\\keymap.xml";
    const std::wstring rootOptPath = configDir + L"\\options\\keymap.xml";
    st.optionsKeymapXmlPath        = winOptPath;
    st.keymapFileExists            = FileExistsW(st.keymapXmlPath);

    std::string optXml;
    if (ReadFileUtf8(winOptPath, optXml)) {
        const std::string active = ExtractXmlAttributeUtf8(optXml, "active_keymap", "name");
        st.activeKeymapName = active.empty() ? L"$default" : Utf8ToWide(active);
    } else if (ReadFileUtf8(rootOptPath, optXml)) {
        st.optionsKeymapXmlPath = rootOptPath;
        const std::string active = ExtractXmlAttributeUtf8(optXml, "active_keymap", "name");
        st.activeKeymapName = active.empty() ? L"$default" : Utf8ToWide(active);
    } else {
        st.activeKeymapName = L"$default";
    }
    st.isActiveKeymap = (_wcsicmp(st.activeKeymapName.c_str(), kJetBrainsKeymapDisplayName) == 0);

    std::string kmXml;
    if (st.keymapFileExists && ReadFileUtf8(st.keymapXmlPath, kmXml)) {
        const std::string parent = ExtractXmlAttributeUtf8(kmXml, "keymap", "parent");
        st.originalParentKeymap = parent.empty() ? L"$default" : Utf8ToWide(parent);
        int count = 0;
        for (const char* actId : kJetBrainsActions) {
            const std::string needle = std::string("id=\"") + actId + "\"";
            if (kmXml.find(needle) != std::string::npos) ++count;
        }
        st.registeredActionCount = count;
        if (kmXml.find("first-keystroke=\"F13\"") != std::string::npos) {
            st.boundTriggerPrefix = L"F13..F16";
        } else if (kmXml.find("first-keystroke=\"control alt LEFT\"") != std::string::npos) {
            st.boundTriggerPrefix = L"control alt";
        } else if (kmXml.find("first-keystroke=\"alt LEFT\"") != std::string::npos) {
            st.boundTriggerPrefix = L"alt";
        }
    }
    return st;
}

bool InstallJetBrainsConfigDir(
    const std::wstring& configDir,
    MacInputTriggerKey effectiveTrigger,
    std::wstring* outError)
{
    if (outError) outError->clear();
    if (configDir.empty() || !DirExistsW(configDir)) {
        if (outError) *outError = L"JetBrains config directory not found";
        return false;
    }

    const auto cur = InspectJetBrainsConfigDir(L"", configDir);
    std::string parentName;
    if (cur.isActiveKeymap && !cur.originalParentKeymap.empty() &&
        _wcsicmp(cur.originalParentKeymap.c_str(), kJetBrainsKeymapDisplayName) != 0) {
        parentName = WideToUtf8(cur.originalParentKeymap);
    } else if (!cur.activeKeymapName.empty() &&
               _wcsicmp(cur.activeKeymapName.c_str(), kJetBrainsKeymapDisplayName) != 0) {
        parentName = WideToUtf8(cur.activeKeymapName);
    } else {
        parentName = "$default";
    }

    const std::string keymapXml = BuildJetBrainsKeymapXmlUtf8(parentName, effectiveTrigger);
    if (!WriteFileUtf8Atomic(cur.keymapXmlPath, keymapXml)) {
        if (outError) *outError = L"Failed writing " + cur.keymapXmlPath;
        return false;
    }

    // Always write Windows Per-OS options\windows\keymap.xml (read by all JetBrains 2019+ IDEs on Windows!)
    const std::wstring winOptPath  = configDir + L"\\options\\windows\\keymap.xml";
    const std::wstring rootOptPath = configDir + L"\\options\\keymap.xml";
    std::string existingWinOpt;
    ReadFileUtf8(winOptPath, existingWinOpt);
    const std::string newWinOpt = UpdateOptionsKeymapXmlUtf8(existingWinOpt, WideToUtf8(kJetBrainsKeymapDisplayName));
    if (!WriteFileUtf8Atomic(winOptPath, newWinOpt)) {
        if (outError) *outError = L"Failed updating " + winOptPath;
        return false;
    }
    // If legacy options\keymap.xml already exists, keep it in sync as well
    if (FileExistsW(rootOptPath)) {
        std::string existingRootOpt;
        ReadFileUtf8(rootOptPath, existingRootOpt);
        const std::string newRootOpt = UpdateOptionsKeymapXmlUtf8(existingRootOpt, WideToUtf8(kJetBrainsKeymapDisplayName));
        WriteFileUtf8Atomic(rootOptPath, newRootOpt);
    }
    return true;
}

bool RemoveJetBrainsConfigDir(
    const std::wstring& configDir,
    std::wstring* outError)
{
    if (outError) outError->clear();
    if (configDir.empty()) return false;

    const auto cur = InspectJetBrainsConfigDir(L"", configDir);
    const std::string restoreParent = (cur.originalParentKeymap.empty() ||
        _wcsicmp(cur.originalParentKeymap.c_str(), kJetBrainsKeymapDisplayName) == 0)
        ? "$default"
        : WideToUtf8(cur.originalParentKeymap);

    const std::wstring winOptPath  = configDir + L"\\options\\windows\\keymap.xml";
    const std::wstring rootOptPath = configDir + L"\\options\\keymap.xml";

    auto restoreOptFile = [&](const std::wstring& optPath, bool required) -> bool {
        std::string existingOpt;
        if (!ReadFileUtf8(optPath, existingOpt)) return true;
        const std::string active = ExtractXmlAttributeUtf8(existingOpt, "active_keymap", "name");
        if (_wcsicmp(Utf8ToWide(active).c_str(), kJetBrainsKeymapDisplayName) != 0) return true;
        const std::string restoredOpt = UpdateOptionsKeymapXmlUtf8(existingOpt, restoreParent);
        if (!WriteFileUtf8Atomic(optPath, restoredOpt)) {
            if (required && outError) *outError = L"Failed restoring " + optPath;
            return !required;
        }
        return true;
    };

    if (!restoreOptFile(winOptPath, true)) return false;
    restoreOptFile(rootOptPath, false);

    if (cur.keymapFileExists) {
        DeleteFileW(cur.keymapXmlPath.c_str());
    }
    return true;
}

std::vector<JetBrainsBridgeIdeStatus> InspectJetBrainsKeymapBridgeStatuses(const std::wstring& appDataOverride) {
    std::vector<JetBrainsBridgeIdeStatus> out;
    const std::wstring appData = ResolveRoamingAppDataDir(appDataOverride);
    if (appData.empty()) return out;

    auto scanVendorDir = [&](const std::wstring& vendorDir) {
        if (!DirExistsW(vendorDir)) return;
        WIN32_FIND_DATAW fd{};
        HANDLE hFind = FindFirstFileW((vendorDir + L"\\*").c_str(), &fd);
        if (hFind == INVALID_HANDLE_VALUE) return;
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) continue;
            const std::wstring name(fd.cFileName);
            if (name == L"." || name == L"..") continue;
            if (!IsRecognizedJetBrainsDirName(ToLowerW(name))) continue;
            const std::wstring fullDir = vendorDir + L"\\" + name;
            // Only list real config dirs (containing options/ or keymaps/ or plugins/)
            if (DirExistsW(fullDir + L"\\options") || DirExistsW(fullDir + L"\\keymaps") || FileExistsW(fullDir + L"\\idea.properties")) {
                out.push_back(InspectJetBrainsConfigDir(name, fullDir));
            }
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    };

    scanVendorDir(appData + L"\\JetBrains");
    scanVendorDir(appData + L"\\Google"); // Android Studio lives under %APPDATA%\Google\AndroidStudio*

    // Sort newest versions first (descending lexicographical works cleanly for Rider2026.1 > Rider2025.3)
    std::sort(out.begin(), out.end(), [](const JetBrainsBridgeIdeStatus& a, const JetBrainsBridgeIdeStatus& b) {
        return _wcsicmp(a.ideName.c_str(), b.ideName.c_str()) > 0;
    });
    return out;
}

int InstallAllDetectedJetBrainsBridges(
    MacInputTriggerKey effectiveTrigger,
    std::wstring* outSummary,
    const std::wstring& appDataOverride)
{
    const auto statuses = InspectJetBrainsKeymapBridgeStatuses(appDataOverride);
    int updated = 0;
    std::wstring names;
    for (const auto& st : statuses) {
        if (InstallJetBrainsConfigDir(st.configDir, effectiveTrigger, nullptr)) {
            ++updated;
            if (!names.empty()) names += L", ";
            names += st.ideName;
        }
    }
    if (outSummary) *outSummary = names;
    return updated;
}

int RemoveAllDetectedJetBrainsBridges(
    std::wstring* outSummary,
    const std::wstring& appDataOverride)
{
    const auto statuses = InspectJetBrainsKeymapBridgeStatuses(appDataOverride);
    int removed = 0;
    std::wstring names;
    for (const auto& st : statuses) {
        if ((st.keymapFileExists || st.isActiveKeymap) && RemoveJetBrainsConfigDir(st.configDir, nullptr)) {
            ++removed;
            if (!names.empty()) names += L", ";
            names += st.ideName;
        }
    }
    if (outSummary) *outSummary = names;
    return removed;
}

int SyncRegisteredJetBrainsBridgesForTrigger(
    MacInputTriggerKey effectiveTrigger,
    std::wstring* outSummary,
    const std::wstring& appDataOverride)
{
    const std::wstring expectedPrefix = DoesIdeBridgeUseFunctionKeyTranslation(effectiveTrigger)
        ? L"F13..F16"
        : ((effectiveTrigger == MacInputTriggerKey::CtrlAlt) ? L"control alt" : L"alt");
    const auto statuses = InspectJetBrainsKeymapBridgeStatuses(appDataOverride);
    int updated = 0;
    std::wstring names;
    for (const auto& st : statuses) {
        if (!st.keymapFileExists && !st.isActiveKeymap) continue;
        if (st.isActiveKeymap && st.registeredActionCount >= 6 && st.boundTriggerPrefix == expectedPrefix) continue;
        if (InstallJetBrainsConfigDir(st.configDir, effectiveTrigger, nullptr)) {
            ++updated;
            if (!names.empty()) names += L", ";
            names += st.ideName;
        }
    }
    if (outSummary) *outSummary = names;
    return updated;
}

bool IsJetBrainsProcessBridgeRegistered(
    const std::wstring& procNameLower,
    const std::wstring& appDataOverride)
{
    if (!IsJetBrainsIdeProcessName(procNameLower)) return false;

    const auto statuses = InspectJetBrainsKeymapBridgeStatuses(appDataOverride);
    if (statuses.empty()) return false;

    auto matchesProc = [&](const std::wstring& ideName) -> bool {
        const std::wstring idLow = ToLowerW(ideName);
        if (procNameLower == L"rider64.exe" || procNameLower == L"rider.exe")         return idLow.rfind(L"rider", 0) == 0;
        if (procNameLower == L"idea64.exe" || procNameLower == L"idea.exe")           return idLow.rfind(L"intellijidea", 0) == 0 || idLow.rfind(L"ideaic", 0) == 0;
        if (procNameLower == L"pycharm64.exe" || procNameLower == L"pycharm.exe")     return idLow.rfind(L"pycharm", 0) == 0;
        if (procNameLower == L"webstorm64.exe" || procNameLower == L"webstorm.exe")   return idLow.rfind(L"webstorm", 0) == 0;
        if (procNameLower == L"clion64.exe" || procNameLower == L"clion.exe")         return idLow.rfind(L"clion", 0) == 0;
        if (procNameLower == L"goland64.exe" || procNameLower == L"goland.exe")       return idLow.rfind(L"goland", 0) == 0;
        if (procNameLower == L"phpstorm64.exe" || procNameLower == L"phpstorm.exe")   return idLow.rfind(L"phpstorm", 0) == 0;
        if (procNameLower == L"rustrover64.exe" || procNameLower == L"rustrover.exe") return idLow.rfind(L"rustrover", 0) == 0;
        if (procNameLower == L"datagrip64.exe" || procNameLower == L"datagrip.exe")   return idLow.rfind(L"datagrip", 0) == 0;
        if (procNameLower == L"rubymine64.exe" || procNameLower == L"rubymine.exe")   return idLow.rfind(L"rubymine", 0) == 0;
        if (procNameLower == L"aqua64.exe" || procNameLower == L"aqua.exe")           return idLow.rfind(L"aqua", 0) == 0;
        if (procNameLower == L"dataspell64.exe" || procNameLower == L"dataspell.exe") return idLow.rfind(L"dataspell", 0) == 0;
        if (procNameLower == L"studio64.exe" || procNameLower == L"studio.exe")       return idLow.rfind(L"androidstudio", 0) == 0;
        return true; // jetbrains_client64.exe / fleet.exe
    };

    for (const auto& st : statuses) {
        if (st.isActiveKeymap && st.registeredActionCount >= 6 && matchesProc(st.ideName)) {
            return true;
        }
    }
    return false;
}

} // namespace saeot
