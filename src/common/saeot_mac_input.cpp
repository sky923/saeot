#include "saeot_mac_input.h"
#include "saeot_config.h"
#include "saeot_i18n.h"
#include "saeot_process_probe.h"
#include "saeot_safety.h"
#include "saeot_symbols_font.h"

#include <tlhelp32.h>
#include <algorithm>
#include <cstring>
#include <cwctype>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace saeot {

namespace {

std::wstring ToLowerW(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
    return s;
}

std::string ToLowerA(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

std::wstring TrimW(const std::wstring& s) {
    size_t b = 0;
    while (b < s.size() && std::iswspace(s[b])) ++b;
    size_t e = s.size();
    while (e > b && std::iswspace(s[e - 1])) --e;
    return s.substr(b, e - b);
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

bool EndsWithW(const std::wstring& s, const wchar_t* suffix) {
    if (!suffix) return false;
    const size_t slen = wcslen(suffix);
    return s.size() >= slen && s.compare(s.size() - slen, slen, suffix) == 0;
}

bool ReadFileUtf8(const std::wstring& path, std::string& out) {
    out.clear();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0 || sz.QuadPart > 4 * 1024 * 1024) {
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
        CreateDirectoryW(path.substr(0, sl).c_str(), nullptr);
    }

    wchar_t tmpSuffix[64]{};
    swprintf_s(tmpSuffix, L".tmp.%lu.%lu", GetCurrentProcessId(), GetCurrentThreadId());
    const std::wstring tmpPath = path + tmpSuffix;

    auto writeDirect = [&](const std::wstring& target) -> bool {
        HANDLE h = CreateFileW(target.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        DWORD wr = 0;
        const BOOL ok = data.empty() ? TRUE : WriteFile(h, data.data(), static_cast<DWORD>(data.size()), &wr, nullptr);
        CloseHandle(h);
        return ok && wr == data.size();
    };

    if (writeDirect(tmpPath)) {
        if (MoveFileExW(tmpPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            return true;
        }
        DeleteFileW(tmpPath.c_str());
    }
    return writeDirect(path);
}

// ============================================================================
// Subword Character Classification (Unicode-aware, UTF-16 surrogate safe)
// ============================================================================
enum class SubwordCharKind : uint8_t {
    Newline,
    Space,
    Upper,
    Lower,
    Digit,
    Hangul,
    Kana,
    CjkIdeograph,
    OtherLetter,
    Punct,
};

struct DecodedCp {
    char32_t        cp;
    size_t          utf16Start;
    size_t          utf16End;
    SubwordCharKind kind;
};

SubwordCharKind ClassifyCodePoint(char32_t cp) noexcept {
    if (cp == U'\r' || cp == U'\n' || cp == 0x2028u || cp == 0x2029u) {
        return SubwordCharKind::Newline;
    }
    if (cp == U' ' || cp == U'\t' || cp == U'\v' || cp == U'\f' ||
        cp == 0x00A0u || cp == 0x3000u || (cp >= 0x2000u && cp <= 0x200Au)) {
        return SubwordCharKind::Space;
    }
    if (cp >= U'0' && cp <= U'9') {
        return SubwordCharKind::Digit;
    }
    if (cp >= U'A' && cp <= U'Z') {
        return SubwordCharKind::Upper;
    }
    if (cp >= U'a' && cp <= U'z') {
        return SubwordCharKind::Lower;
    }
    // Hangul Syllables + Jamo + Compatibility Jamo
    if ((cp >= 0xAC00u && cp <= 0xD7A3u) ||
        (cp >= 0x1100u && cp <= 0x11FFu) ||
        (cp >= 0x3130u && cp <= 0x318Fu) ||
        (cp >= 0xA960u && cp <= 0xA97Fu) ||
        (cp >= 0xD7B0u && cp <= 0xD7FFu)) {
        return SubwordCharKind::Hangul;
    }
    // Hiragana & Katakana
    if ((cp >= 0x3040u && cp <= 0x309Fu) ||
        (cp >= 0x30A0u && cp <= 0x30FFu) ||
        (cp >= 0x31F0u && cp <= 0x31FFu) ||
        (cp >= 0xFF66u && cp <= 0xFF9Fu)) {
        return SubwordCharKind::Kana;
    }
    // CJK Unified Ideographs
    if ((cp >= 0x3400u && cp <= 0x4DBFu) ||
        (cp >= 0x4E00u && cp <= 0x9FFFu) ||
        (cp >= 0xF900u && cp <= 0xFAFFu) ||
        (cp >= 0x20000u && cp <= 0x2FA1Fu)) {
        return SubwordCharKind::CjkIdeograph;
    }
    // Extended Latin / Greek / Cyrillic cased letters
    if (cp < 0x10000u) {
        const wchar_t wc = static_cast<wchar_t>(cp);
        if (std::iswupper(wc)) return SubwordCharKind::Upper;
        if (std::iswlower(wc)) return SubwordCharKind::Lower;
        if (std::iswdigit(wc)) return SubwordCharKind::Digit;
        if (std::iswalpha(wc)) return SubwordCharKind::OtherLetter;
    }
    return SubwordCharKind::Punct;
}

std::vector<DecodedCp> DecodeUtf16ToCodePoints(std::wstring_view text) {
    std::vector<DecodedCp> out;
    out.reserve(text.size());
    size_t i = 0;
    while (i < text.size()) {
        const wchar_t w0 = text[i];
        if (w0 >= 0xD800u && w0 <= 0xDBFFu && (i + 1u) < text.size()) {
            const wchar_t w1 = text[i + 1u];
            if (w1 >= 0xDC00u && w1 <= 0xDFFFu) {
                const char32_t cp = 0x10000u +
                    ((static_cast<char32_t>(w0 - 0xD800u) << 10) |
                      static_cast<char32_t>(w1 - 0xDC00u));
                out.push_back(DecodedCp{ cp, i, i + 2u, ClassifyCodePoint(cp) });
                i += 2u;
                continue;
            }
        }
        const char32_t cp = static_cast<char32_t>(w0);
        out.push_back(DecodedCp{ cp, i, i + 1u, ClassifyCodePoint(cp) });
        ++i;
    }
    return out;
}

// Finds the token run end (exclusive codepoint index) starting at `idx` moving right.
size_t ConsumeSubwordTokenRight(const std::vector<DecodedCp>& cps, size_t idx) noexcept {
    const size_t n = cps.size();
    if (idx >= n) return n;

    const SubwordCharKind k = cps[idx].kind;
    if (k == SubwordCharKind::Newline) {
        // Treat CRLF as a single newline unit
        if (cps[idx].cp == U'\r' && (idx + 1u) < n && cps[idx + 1u].cp == U'\n') {
            return idx + 2u;
        }
        return idx + 1u;
    }
    if (k == SubwordCharKind::Lower) {
        size_t j = idx + 1u;
        while (j < n && cps[j].kind == SubwordCharKind::Lower) ++j;
        return j;
    }
    if (k == SubwordCharKind::Upper) {
        size_t j = idx + 1u;
        if (j < n && cps[j].kind == SubwordCharKind::Lower) {
            // TitleCase word: "User" -> U + s, e, r
            while (j < n && cps[j].kind == SubwordCharKind::Lower) ++j;
            return j;
        }
        if (j < n && cps[j].kind == SubwordCharKind::Upper) {
            // Acronym run: "XMLHttp" -> "XML" (stop before the Upper that precedes a Lower!)
            // "IDName" -> "ID", "HTTP2" -> "HTTP", "USA" -> "USA"
            while (j < n && cps[j].kind == SubwordCharKind::Upper) {
                if ((j + 1u) < n && cps[j + 1u].kind == SubwordCharKind::Lower) {
                    break;
                }
                ++j;
            }
            return j;
        }
        // Single uppercase letter followed by non-letter (e.g. "A_b" or "I ")
        return j;
    }
    // Same-class run for Digit, Hangul, Kana, CjkIdeograph, OtherLetter, Punct, Space
    size_t j = idx + 1u;
    while (j < n && cps[j].kind == k) ++j;
    return j;
}

// Finds the token run start (inclusive codepoint index) ending at `endIdx` (exclusive) moving left.
size_t ConsumeSubwordTokenLeft(const std::vector<DecodedCp>& cps, size_t endIdx) noexcept {
    if (endIdx == 0) return 0;
    size_t last = endIdx - 1u;
    const SubwordCharKind k = cps[last].kind;

    if (k == SubwordCharKind::Newline) {
        if (cps[last].cp == U'\n' && last > 0 && cps[last - 1u].cp == U'\r') {
            return last - 1u;
        }
        return last;
    }
    if (k == SubwordCharKind::Lower) {
        size_t j = last;
        while (j > 0 && cps[j - 1u].kind == SubwordCharKind::Lower) --j;
        // Include exactly ONE preceding Upper for TitleCase ("User" / "Http" / "Name")
        if (j > 0 && cps[j - 1u].kind == SubwordCharKind::Upper) {
            --j;
        }
        return j;
    }
    if (k == SubwordCharKind::Upper) {
        size_t j = last;
        while (j > 0 && cps[j - 1u].kind == SubwordCharKind::Upper) --j;
        return j;
    }
    // Same-class run for Digit, Hangul, Kana, CjkIdeograph, OtherLetter, Punct, Space
    size_t j = last;
    while (j > 0 && cps[j - 1u].kind == k) --j;
    return j;
}

} // namespace

// ============================================================================
// Complete 94-Entry macOS Option & Option+Shift Table
// Verified 1:1 against macOS US keyboard layout (dead keys output direct 1-tap)
// ============================================================================
const std::vector<MacOptionShortcutDef>& GetAllMacOptionShortcuts() {
    static const std::vector<MacOptionShortcutDef> kTable = {
        // ---- Layer 1: Option + Key (47 entries) ----
        // Row 0: Number / Top row (13)
        { "opt_grave",     0x29, false, true,  0x0060u, L"`",  L"억음 부호 (백틱)",          L"Grave Accent",                0 },
        { "opt_1",         0x02, false, false, 0x00A1u, L"1",  L"거꾸로 된 느낌표",          L"Inverted Exclamation Mark",   0 },
        { "opt_2",         0x03, false, false, 0x2122u, L"2",  L"상표 기호 (TM)",            L"Trade Mark Sign",             0 },
        { "opt_3",         0x04, false, false, 0x00A3u, L"3",  L"파운드 기호",               L"Pound Sign",                  0 },
        { "opt_4",         0x05, false, false, 0x00A2u, L"4",  L"센트 기호",                 L"Cent Sign",                   0 },
        { "opt_5",         0x06, false, false, 0x221Eu, L"5",  L"무한대 기호",               L"Infinity",                    0 },
        { "opt_6",         0x07, false, false, 0x00A7u, L"6",  L"절(섹션) 기호",             L"Section Sign",                0 },
        { "opt_7",         0x08, false, false, 0x00B6u, L"7",  L"문단 기호",                 L"Pilcrow Sign",                0 },
        { "opt_8",         0x09, false, false, 0x2022u, L"8",  L"가운뎃점(불릿)",            L"Bullet",                      0 },
        { "opt_9",         0x0A, false, false, 0x00AAu, L"9",  L"여성 서수 표지",            L"Feminine Ordinal Indicator",  0 },
        { "opt_0",         0x0B, false, false, 0x00BAu, L"0",  L"남성 서수 표지",            L"Masculine Ordinal Indicator", 0 },
        { "opt_minus",     0x0C, false, false, 0x2013u, L"-",  L"엔 대시 (En Dash)",         L"En Dash",                     0 },
        { "opt_equal",     0x0D, false, false, 0x2260u, L"=",  L"같지 않음",                 L"Not Equal To",                0 },

        // Row 1: QWERTY row (13)
        { "opt_q",         0x10, false, false, 0x0153u, L"Q",  L"라틴 소문자 합자 oe",       L"Latin Small Ligature oe",     1 },
        { "opt_w",         0x11, false, false, 0x2211u, L"W",  L"합계 기호 (시그마)",        L"N-Ary Summation",             1 },
        { "opt_e",         0x12, false, true,  0x00B4u, L"E",  L"양음 부호",                 L"Acute Accent",                1 },
        { "opt_r",         0x13, false, false, 0x00AEu, L"R",  L"등록 상표 기호",            L"Registered Sign",             1 },
        { "opt_t",         0x14, false, false, 0x2020u, L"T",  L"칼표 (Dagger)",             L"Dagger",                      1 },
        { "opt_y",         0x15, false, false, 0x00A5u, L"Y",  L"엔화 기호",                 L"Yen Sign",                    1 },
        { "opt_u",         0x16, false, true,  0x00A8u, L"U",  L"분음 부호 (움라우트)",      L"Diaeresis",                   1 },
        { "opt_i",         0x17, false, true,  0x02C6u, L"I",  L"곡절 악센트",               L"Circumflex Accent",           1 },
        { "opt_o",         0x18, false, false, 0x00F8u, L"O",  L"사선 o (소문자)",           L"Latin Small Letter o Stroke", 1 },
        { "opt_p",         0x19, false, false, 0x03C0u, L"P",  L"원주율 파이",               L"Greek Small Letter Pi",       1 },
        { "opt_lbracket",  0x1A, false, false, 0x201Cu, L"[",  L"여는 큰따옴표",             L"Left Double Quotation Mark",  1 },
        { "opt_rbracket",  0x1B, false, false, 0x2018u, L"]",  L"여는 작은따옴표",           L"Left Single Quotation Mark",  1 },
        { "opt_backslash", 0x2B, false, false, 0x00ABu, L"\\", L"왼쪽 겹화살괄호",           L"Left Double Angle Quote",     1 },

        // Row 2: ASDF row (11)
        { "opt_a",         0x1E, false, false, 0x00E5u, L"A",  L"윗고리 소문자 a",           L"Latin Small a with Ring",     2 },
        { "opt_s",         0x1F, false, false, 0x00DFu, L"S",  L"독일어 에스체트",           L"Latin Small Sharp s",         2 },
        { "opt_d",         0x20, false, false, 0x2202u, L"D",  L"편미분 기호",               L"Partial Differential",        2 },
        { "opt_f",         0x21, false, false, 0x0192u, L"F",  L"함수 기호 (f)",             L"Latin Small f with Hook",     2 },
        { "opt_g",         0x22, false, false, 0x00A9u, L"G",  L"저작권 기호",               L"Copyright Sign",              2 },
        { "opt_h",         0x23, false, false, 0x02D9u, L"H",  L"윗점 부호",                 L"Dot Above",                   2 },
        { "opt_j",         0x24, false, false, 0x2206u, L"J",  L"증분 기호 (델타)",          L"Increment (Delta)",           2 },
        { "opt_k",         0x25, false, false, 0x02DAu, L"K",  L"윗고리 부호",               L"Ring Above",                  2 },
        { "opt_l",         0x26, false, false, 0x00ACu, L"L",  L"논리 부정 기호",            L"Not Sign",                    2 },
        { "opt_semicolon", 0x27, false, false, 0x2026u, L";",  L"말줄임표",                  L"Horizontal Ellipsis",         2 },
        { "opt_quote",     0x28, false, false, 0x00E6u, L"'",  L"라틴 소문자 합자 ae",       L"Latin Small Letter ae",       2 },

        // Row 3: ZXCV row (10)
        { "opt_z",         0x2C, false, false, 0x03A9u, L"Z",  L"오메가 기호",               L"Greek Capital Letter Omega",  3 },
        { "opt_x",         0x2D, false, false, 0x2248u, L"X",  L"근사 기호",                 L"Almost Equal To",             3 },
        { "opt_c",         0x2E, false, false, 0x00E7u, L"C",  L"세디유 소문자 c",           L"Latin Small c with Cedilla",  3 },
        { "opt_v",         0x2F, false, false, 0x221Au, L"V",  L"제곱근 기호 (루트)",        L"Square Root",                 3 },
        { "opt_b",         0x30, false, false, 0x222Bu, L"B",  L"적분 기호",                 L"Integral",                    3 },
        { "opt_n",         0x31, false, true,  0x02DCu, L"N",  L"작은 물결표",               L"Small Tilde",                 3 },
        { "opt_m",         0x32, false, false, 0x00B5u, L"M",  L"마이크로 기호",             L"Micro Sign",                  3 },
        { "opt_comma",     0x33, false, false, 0x2264u, L",",  L"작거나 같음",               L"Less-Than or Equal To",       3 },
        { "opt_period",    0x34, false, false, 0x2265u, L".",  L"크거나 같음",               L"Greater-Than or Equal To",    3 },
        { "opt_slash",     0x35, false, false, 0x00F7u, L"/",  L"나눗셈 기호",               L"Division Sign",               3 },

        // ---- Layer 2: Option + Shift + Key (47 entries) ----
        // Row 0: Number / Top row (13)
        { "opt_shift_grave",     0x29, true, false, 0x0060u, L"`",  L"억음 부호(백틱)",           L"Grave Accent",                0 },
        { "opt_shift_1",         0x02, true, false, 0x2044u, L"1",  L"분수 사선",                 L"Fraction Slash",              0 },
        { "opt_shift_2",         0x03, true, false, 0x20ACu, L"2",  L"유로화 기호",               L"Euro Sign",                   0 },
        { "opt_shift_3",         0x04, true, false, 0x2039u, L"3",  L"왼쪽 홑화살괄호",           L"Single Left Angle Quote",     0 },
        { "opt_shift_4",         0x05, true, false, 0x203Au, L"4",  L"오른쪽 홑화살괄호",         L"Single Right Angle Quote",    0 },
        { "opt_shift_5",         0x06, true, false, 0xFB01u, L"5",  L"라틴 합자 fi",              L"Latin Small Ligature fi",     0 },
        { "opt_shift_6",         0x07, true, false, 0xFB02u, L"6",  L"라틴 합자 fl",              L"Latin Small Ligature fl",     0 },
        { "opt_shift_7",         0x08, true, false, 0x2021u, L"7",  L"이중 칼표",                 L"Double Dagger",               0 },
        { "opt_shift_8",         0x09, true, false, 0x00B0u, L"8",  L"도 기호 (각도/온도)",       L"Degree Sign",                 0 },
        { "opt_shift_9",         0x0A, true, false, 0x00B7u, L"9",  L"가운뎃점 (Middle Dot)",     L"Middle Dot",                  0 },
        { "opt_shift_0",         0x0B, true, false, 0x201Au, L"0",  L"아래 작은따옴표",           L"Single Low-9 Quotation Mark", 0 },
        { "opt_shift_minus",     0x0C, true, false, 0x2014u, L"-",  L"엠 대시 (Em Dash)",         L"Em Dash",                     0 },
        { "opt_shift_equal",     0x0D, true, false, 0x00B1u, L"=",  L"플러스마이너스",            L"Plus-Minus Sign",             0 },

        // Row 1: QWERTY row (13)
        { "opt_shift_q",         0x10, true, false, 0x0152u, L"Q",  L"라틴 대문자 합자 OE",       L"Latin Capital Ligature OE",   1 },
        { "opt_shift_w",         0x11, true, false, 0x201Eu, L"W",  L"아래 큰따옴표",             L"Double Low-9 Quotation Mark", 1 },
        { "opt_shift_e",         0x12, true, false, 0x00B4u, L"E",  L"양음 부호",                 L"Acute Accent",                1 },
        { "opt_shift_r",         0x13, true, false, 0x2030u, L"R",  L"퍼밀 기호 (천분율)",        L"Per Mille Sign",              1 },
        { "opt_shift_t",         0x14, true, false, 0x02C7u, L"T",  L"하체크 부호 (Caron)",       L"Caron",                       1 },
        { "opt_shift_y",         0x15, true, false, 0x00C1u, L"Y",  L"양음 대문자 A",             L"Latin Capital A with Acute",  1 },
        { "opt_shift_u",         0x16, true, false, 0x00A8u, L"U",  L"분음 부호 (움라우트)",      L"Diaeresis",                   1 },
        { "opt_shift_i",         0x17, true, false, 0x02C6u, L"I",  L"곡절 악센트",               L"Circumflex Accent",           1 },
        { "opt_shift_o",         0x18, true, false, 0x00D8u, L"O",  L"사선 O (대문자)",           L"Latin Capital O with Stroke", 1 },
        { "opt_shift_p",         0x19, true, false, 0x220Fu, L"P",  L"곱셈 기호 (파이)",          L"N-Ary Product",               1 },
        { "opt_shift_lbracket",  0x1A, true, false, 0x201Du, L"[",  L"닫는 큰따옴표",             L"Right Double Quotation Mark", 1 },
        { "opt_shift_rbracket",  0x1B, true, false, 0x2019u, L"]",  L"닫는 작은따옴표",           L"Right Single Quotation Mark", 1 },
        { "opt_shift_backslash", 0x2B, true, false, 0x00BBu, L"\\", L"오른쪽 겹화살괄호",         L"Right Double Angle Quote",    1 },

        // Row 2: ASDF row (11)
        { "opt_shift_a",         0x1E, true, false, 0x00C5u, L"A",  L"윗고리 대문자 A",           L"Latin Capital A with Ring",   2 },
        { "opt_shift_s",         0x1F, true, false, 0x00CDu, L"S",  L"양음 대문자 I",             L"Latin Capital I with Acute",  2 },
        { "opt_shift_d",         0x20, true, false, 0x00CEu, L"D",  L"곡절 대문자 I",             L"Latin Capital I Circumflex",  2 },
        { "opt_shift_f",         0x21, true, false, 0x00CFu, L"F",  L"분음 대문자 I",             L"Latin Capital I Diaeresis",   2 },
        { "opt_shift_g",         0x22, true, false, 0x02DDu, L"G",  L"이중 양음 부호",            L"Double Acute Accent",         2 },
        { "opt_shift_h",         0x23, true, false, 0x00D3u, L"H",  L"양음 대문자 O",             L"Latin Capital O with Acute",  2 },
        { "opt_shift_j",         0x24, true, false, 0x00D4u, L"J",  L"곡절 대문자 O",             L"Latin Capital O Circumflex",  2 },
        { "opt_shift_k",         0x25, true, false, 0xF8FFu, L"K",  L"애플 로고",                 L"Apple Logo",                  2 },
        { "opt_shift_l",         0x26, true, false, 0x00D2u, L"L",  L"억음 대문자 O",             L"Latin Capital O with Grave",  2 },
        { "opt_shift_semicolon", 0x27, true, false, 0x00DAu, L";",  L"양음 대문자 U",             L"Latin Capital U with Acute",  2 },
        { "opt_shift_quote",     0x28, true, false, 0x00C6u, L"'",  L"라틴 대문자 합자 AE",       L"Latin Capital Letter AE",     2 },

        // Row 3: ZXCV row (10)
        { "opt_shift_z",         0x2C, true, false, 0x00B8u, L"Z",  L"세디유 부호",               L"Cedilla",                     3 },
        { "opt_shift_x",         0x2D, true, false, 0x02DBu, L"X",  L"오고네크 부호",             L"Ogonek",                      3 },
        { "opt_shift_c",         0x2E, true, false, 0x00C7u, L"C",  L"세디유 대문자 C",           L"Latin Capital C with Cedilla",3 },
        { "opt_shift_v",         0x2F, true, false, 0x25CAu, L"V",  L"마름모 기호 (Lozenge)",     L"Lozenge",                     3 },
        { "opt_shift_b",         0x30, true, false, 0x0131u, L"B",  L"점 없는 소문자 i",          L"Latin Small Dotless i",       3 },
        { "opt_shift_n",         0x31, true, false, 0x02DCu, L"N",  L"작은 물결표",               L"Small Tilde",                 3 },
        { "opt_shift_m",         0x32, true, false, 0x00C2u, L"M",  L"곡절 대문자 A",             L"Latin Capital A Circumflex",  3 },
        { "opt_shift_comma",     0x33, true, false, 0x00AFu, L",",  L"장음 부호 (Macron)",        L"Macron",                      3 },
        { "opt_shift_period",    0x34, true, false, 0x02D8u, L".",  L"단음 부호 (Breve)",         L"Breve",                       3 },
        { "opt_shift_slash",     0x35, true, false, 0x00BFu, L"/",  L"거꾸로 된 물음표",          L"Inverted Question Mark",      3 },
    };
    return kTable;
}

const MacOptionShortcutDef* FindMacOptionShortcutByScan(uint16_t scanCode, bool shift) noexcept {
    const auto& tbl = GetAllMacOptionShortcuts();
    for (const auto& def : tbl) {
        if (def.scanCode == scanCode && def.shift == shift) {
            return &def;
        }
    }
    return nullptr;
}

const MacOptionShortcutDef* FindMacOptionShortcutById(const char* id) noexcept {
    if (!id || !*id) return nullptr;
    const auto& tbl = GetAllMacOptionShortcuts();
    for (const auto& def : tbl) {
        if (_stricmp(def.id, id) == 0) {
            return &def;
        }
    }
    return nullptr;
}

const MacOptionShortcutDef* FindMacOptionShortcutByIdW(const std::wstring& id) noexcept {
    std::string a = ToLowerA(WideToUtf8(TrimW(id)));
    return FindMacOptionShortcutById(a.c_str());
}

// ============================================================================
// MacInputSettings Member Helpers
// ============================================================================
bool MacInputSettings::IsShortcutEnabled(const char* id) const {
    if (!id || !*id) return false;
    const std::string key = ToLowerA(id);
    return !std::binary_search(disabledShortcutIds.begin(), disabledShortcutIds.end(), key);
}

void MacInputSettings::SetShortcutEnabled(const char* id, bool enabled) {
    if (!id || !*id) return;
    const std::string key = ToLowerA(id);
    auto it = std::lower_bound(disabledShortcutIds.begin(), disabledShortcutIds.end(), key);
    if (enabled) {
        if (it != disabledShortcutIds.end() && *it == key) {
            disabledShortcutIds.erase(it);
        }
    } else {
        if (it == disabledShortcutIds.end() || *it != key) {
            disabledShortcutIds.insert(it, key);
        }
    }
}

void MacInputSettings::SetAllShortcutsEnabled(bool enabled) {
    disabledShortcutIds.clear();
    if (!enabled) {
        const auto& tbl = GetAllMacOptionShortcuts();
        disabledShortcutIds.reserve(tbl.size());
        for (const auto& def : tbl) {
            disabledShortcutIds.push_back(ToLowerA(def.id));
        }
        std::sort(disabledShortcutIds.begin(), disabledShortcutIds.end());
        disabledShortcutIds.erase(
            std::unique(disabledShortcutIds.begin(), disabledShortcutIds.end()),
            disabledShortcutIds.end());
    }
}

size_t MacInputSettings::EnabledShortcutCount() const {
    const auto& tbl = GetAllMacOptionShortcuts();
    size_t count = 0;
    for (const auto& def : tbl) {
        if (IsShortcutEnabled(def.id)) ++count;
    }
    return count;
}

void MacInputSettings::SyncActiveExcludedAppLists() {
    auto rebuildActive = [](const std::vector<MacExcludedAppEntry>& entries, std::vector<std::wstring>& outActive) {
        outActive.clear();
        for (const auto& e : entries) {
            if (!e.enabled) continue;
            const std::wstring norm = NormalizeExcludedAppName(e.processName);
            if (!norm.empty() && std::find(outActive.begin(), outActive.end(), norm) == outActive.end()) {
                outActive.push_back(norm);
            }
        }
        std::sort(outActive.begin(), outActive.end());
    };
    rebuildActive(specialCharsExclusionEntries, specialCharsExcludedApps);
    rebuildActive(subwordExclusionEntries,      subwordExcludedApps);
}

bool MacInputSettings::IsSpecialCharsAppExcluded(const std::wstring& procNameLower) const {
    if (procNameLower.empty()) return false;
    const std::wstring norm = NormalizeExcludedAppName(procNameLower);
    for (const auto& ex : specialCharsExcludedApps) {
        if (ex == procNameLower || ex == norm) return true;
    }
    return false;
}

bool MacInputSettings::IsSubwordAppExcluded(const std::wstring& procNameLower) const {
    if (procNameLower.empty()) return false;
    const std::wstring norm = NormalizeExcludedAppName(procNameLower);
    for (const auto& ex : subwordExcludedApps) {
        if (ex == procNameLower || ex == norm) return true;
    }
    return false;
}

bool MacInputSettings::AddExcludedApp(bool forSubword, const std::wstring& appName, const std::wstring& comment) {
    const std::wstring norm = NormalizeExcludedAppName(appName);
    if (norm.empty()) return false;
    const std::wstring cleanComment = NormalizeMacExcludedAppComment(comment);
    auto& entries = forSubword ? subwordExclusionEntries : specialCharsExclusionEntries;
    for (auto& e : entries) {
        if (e.processName == norm) {
            bool changed = false;
            if (!e.enabled) {
                e.enabled = true;
                changed = true;
            }
            if (!cleanComment.empty() && e.comment != cleanComment) {
                e.comment = cleanComment;
                changed = true;
            }
            if (changed) SyncActiveExcludedAppLists();
            return changed;
        }
    }
    entries.insert(entries.begin(), { norm, true, cleanComment });
    SyncActiveExcludedAppLists();
    return true;
}

bool MacInputSettings::SetExcludedAppEnabled(bool forSubword, const std::wstring& appName, bool enabled) {
    const std::wstring norm = NormalizeExcludedAppName(appName);
    if (norm.empty()) return false;
    auto& entries = forSubword ? subwordExclusionEntries : specialCharsExclusionEntries;
    for (auto& e : entries) {
        if (e.processName == norm) {
            if (e.enabled == enabled) return false;
            e.enabled = enabled;
            SyncActiveExcludedAppLists();
            return true;
        }
    }
    return false;
}

bool MacInputSettings::SetExcludedAppComment(bool forSubword, const std::wstring& appName, const std::wstring& comment) {
    const std::wstring norm = NormalizeExcludedAppName(appName);
    if (norm.empty()) return false;
    const std::wstring cleanComment = NormalizeMacExcludedAppComment(comment);
    auto& entries = forSubword ? subwordExclusionEntries : specialCharsExclusionEntries;
    for (auto& e : entries) {
        if (e.processName == norm) {
            if (e.comment == cleanComment) return false;
            e.comment = cleanComment;
            return true;
        }
    }
    return false;
}

bool MacInputSettings::RemoveExcludedApp(bool forSubword, const std::wstring& appName) {
    const std::wstring norm = NormalizeExcludedAppName(appName);
    if (norm.empty()) return false;
    auto& entries = forSubword ? subwordExclusionEntries : specialCharsExclusionEntries;
    auto it = std::remove_if(entries.begin(), entries.end(), [&](const MacExcludedAppEntry& e) {
        return e.processName == norm;
    });
    if (it == entries.end()) return false;
    entries.erase(it, entries.end());
    SyncActiveExcludedAppLists();
    return true;
}

void MacInputSettings::ClearExcludedApps(bool forSubword) {
    auto& entries = forSubword ? subwordExclusionEntries : specialCharsExclusionEntries;
    entries.clear();
    SyncActiveExcludedAppLists();
}

// ============================================================================
// Keyboard Detection & Trigger Key Helpers
// ============================================================================
bool IsKorean103106Keyboard() noexcept {
    // Win32 GetKeyboardType(0)==8 is Korean keyboard; subtype 6 is PC/AT 103/106-Key (kbd103.dll).
    // Subtypes 3/4/5 are 101-key Korean Type 1/2/3.
    const int kbType = GetKeyboardType(0);
    const int kbSub  = GetKeyboardType(1);
    if (kbType == 8) {
        if (kbSub == 6) return true;
        if (kbSub == 3 || kbSub == 4 || kbSub == 5) return false;
    }

    // Registry check for USB HID hardware keyboard layout override (Windows 10/11).
    const wchar_t* kReg = L"SYSTEM\\CurrentControlSet\\Services\\i8042prt\\Parameters";
    DWORD ovType = 0, ovSub = 0;
    DWORD sz = sizeof(DWORD);
    const bool hasType = (RegGetValueW(HKEY_LOCAL_MACHINE, kReg, L"OverrideKeyboardType",
                                       RRF_RT_REG_DWORD, nullptr, &ovType, &sz) == ERROR_SUCCESS);
    sz = sizeof(DWORD);
    const bool hasSub  = (RegGetValueW(HKEY_LOCAL_MACHINE, kReg, L"OverrideKeyboardSubtype",
                                       RRF_RT_REG_DWORD, nullptr, &ovSub, &sz) == ERROR_SUCCESS);
    if (hasType && ovType == 8) {
        if (hasSub && ovSub == 6) return true;
        if (hasSub && (ovSub == 3 || ovSub == 4 || ovSub == 5)) return false;
    }

    wchar_t layerKor[64]{};
    DWORD lsz = sizeof(layerKor);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, kReg, L"LayerDriver KOR",
                     RRF_RT_REG_SZ, nullptr, layerKor, &lsz) == ERROR_SUCCESS) {
        if (_wcsicmp(layerKor, L"kbd103.dll") == 0) {
            HKL layouts[16]{};
            const int n = GetKeyboardLayoutList(16, layouts);
            for (int i = 0; i < n; ++i) {
                if (PRIMARYLANGID(LOWORD(reinterpret_cast<uintptr_t>(layouts[i]))) == LANG_KOREAN) {
                    return true;
                }
            }
        }
    }
    return false;
}

MacInputTriggerKey ResolveEffectiveTriggerKey(MacInputTriggerKey configured, bool isKorean103106) noexcept {
    if (configured == MacInputTriggerKey::Auto) {
        return isKorean103106 ? MacInputTriggerKey::LeftAlt : MacInputTriggerKey::BothAlt;
    }
    return configured;
}

const wchar_t* MacInputTriggerKeyToIniKey(MacInputTriggerKey key) noexcept {
    switch (key) {
        case MacInputTriggerKey::Auto:      return L"auto";
        case MacInputTriggerKey::LeftAlt:   return L"lalt";
        case MacInputTriggerKey::RightAlt:  return L"ralt";
        case MacInputTriggerKey::BothAlt:   return L"bothalt";
        case MacInputTriggerKey::RightCtrl: return L"rctrl";
        case MacInputTriggerKey::CtrlAlt:   return L"ctrlalt";
        case MacInputTriggerKey::CapsLock:  return L"capslock";
        default:                            return L"capslock";
    }
}

bool ParseMacInputTriggerKey(const std::wstring& raw, MacInputTriggerKey& outKey) noexcept {
    const std::wstring v = ToLowerW(TrimW(raw));
    if (v == L"capslock" || v == L"caps" || v == L"caps_lock" || v == L"caps-lock" || v == L"default") {
        outKey = MacInputTriggerKey::CapsLock;
        return true;
    }
    if (v == L"auto") {
        outKey = MacInputTriggerKey::Auto;
        return true;
    }
    if (v == L"lalt" || v == L"leftalt" || v == L"left_alt" || v == L"left-alt") {
        outKey = MacInputTriggerKey::LeftAlt;
        return true;
    }
    if (v == L"ralt" || v == L"rightalt" || v == L"right_alt" || v == L"right-alt" || v == L"altgr") {
        outKey = MacInputTriggerKey::RightAlt;
        return true;
    }
    if (v == L"bothalt" || v == L"both_alt" || v == L"both-alt" || v == L"alt" || v == L"both") {
        outKey = MacInputTriggerKey::BothAlt;
        return true;
    }
    if (v == L"rctrl" || v == L"rightctrl" || v == L"right_ctrl" || v == L"right-ctrl") {
        outKey = MacInputTriggerKey::RightCtrl;
        return true;
    }
    if (v == L"ctrlalt" || v == L"ctrl_alt" || v == L"ctrl-alt" || v == L"ctrl+alt") {
        outKey = MacInputTriggerKey::CtrlAlt;
        return true;
    }
    return false;
}

std::wstring MacInputTriggerKeyToDisplayName(MacInputTriggerKey key, bool isKorean103106) {
    switch (key) {
        case MacInputTriggerKey::CapsLock:  return i18n::Tr("macinput.trigger.capslock");
        case MacInputTriggerKey::Auto:
            return i18n::Tr(isKorean103106 ? "macinput.trigger.auto_kr106" : "macinput.trigger.auto_std");
        case MacInputTriggerKey::LeftAlt:   return i18n::Tr("macinput.trigger.lalt");
        case MacInputTriggerKey::RightAlt:  return i18n::Tr("macinput.trigger.ralt");
        case MacInputTriggerKey::BothAlt:   return i18n::Tr("macinput.trigger.bothalt");
        case MacInputTriggerKey::RightCtrl: return i18n::Tr("macinput.trigger.rctrl");
        case MacInputTriggerKey::CtrlAlt:   return i18n::Tr("macinput.trigger.ctrlalt");
        default:                            return i18n::Tr("macinput.trigger.capslock");
    }
}

std::wstring MacInputTriggerKeyToSymbolDisplayName(MacInputTriggerKey key) {
    switch (key) {
        case MacInputTriggerKey::CapsLock:  return i18n::Tr("macinput.trigger_sym.capslock");
        case MacInputTriggerKey::LeftAlt:   return i18n::Tr("macinput.trigger_sym.lalt");
        case MacInputTriggerKey::RightAlt:  return i18n::Tr("macinput.trigger_sym.ralt");
        case MacInputTriggerKey::BothAlt:   return i18n::Tr("macinput.trigger_sym.bothalt");
        case MacInputTriggerKey::RightCtrl: return i18n::Tr("macinput.trigger_sym.rctrl");
        case MacInputTriggerKey::CtrlAlt:   return i18n::Tr("macinput.trigger_sym.ctrlalt");
        default:                            return i18n::Tr("macinput.trigger_sym.capslock");
    }
}

std::wstring MacInputTriggerKeyShortLabel(MacInputTriggerKey effectiveKey) {
    switch (effectiveKey) {
        case MacInputTriggerKey::CapsLock:  return L"\u21EA";          // ⇪
        case MacInputTriggerKey::LeftAlt:   return L"L\u2325";         // L⌥
        case MacInputTriggerKey::RightAlt:  return L"R\u2325";         // R⌥
        case MacInputTriggerKey::BothAlt:   return L"\u2325";          // ⌥
        case MacInputTriggerKey::RightCtrl: return L"R\u2303";         // R⌃
        case MacInputTriggerKey::CtrlAlt:   return L"\u2303+\u2325";   // ⌃+⌥
        default:                            return L"\u21EA";
    }
}

const wchar_t* MacDeadKeyModeToIniKey(MacDeadKeyMode mode) noexcept {
    return (mode == MacDeadKeyMode::CombineActive) ? L"combine" : L"none";
}

bool ParseMacDeadKeyMode(const std::wstring& raw, MacDeadKeyMode& outMode) noexcept {
    const std::wstring v = ToLowerW(TrimW(raw));
    if (v == L"none" || v == L"off" || v == L"direct" || v == L"nocombine" || v == L"no_combine" || v == L"0" || v == L"false") {
        outMode = MacDeadKeyMode::NoCombine;
        return true;
    }
    if (v == L"combine" || v == L"on" || v == L"deadkey" || v == L"dead_key" || v == L"active" || v == L"1" || v == L"true") {
        outMode = MacDeadKeyMode::CombineActive;
        return true;
    }
    return false;
}

std::wstring MacDeadKeyModeToDisplayName(MacDeadKeyMode mode) {
    return i18n::Tr(mode == MacDeadKeyMode::CombineActive
        ? "macinput.deadkey.combine"
        : "macinput.deadkey.none");
}

MacDeadKeyKind ScanCodeToMacDeadKeyKind(uint16_t scanCode) noexcept {
    switch (scanCode) {
        case 0x29: return MacDeadKeyKind::Grave;      // `
        case 0x12: return MacDeadKeyKind::Acute;      // E
        case 0x16: return MacDeadKeyKind::Diaeresis;  // U
        case 0x17: return MacDeadKeyKind::Circumflex; // I
        case 0x31: return MacDeadKeyKind::Tilde;      // N
        default:   return MacDeadKeyKind::None;
    }
}

wchar_t MacDeadKeyStandaloneChar(MacDeadKeyKind kind) noexcept {
    switch (kind) {
        case MacDeadKeyKind::Grave:      return 0x0060; // `
        case MacDeadKeyKind::Acute:      return 0x00B4; // ´
        case MacDeadKeyKind::Diaeresis:  return 0x00A8; // ¨
        case MacDeadKeyKind::Circumflex: return 0x02C6; // ˆ
        case MacDeadKeyKind::Tilde:      return 0x02DC; // ˜
        default:                         return 0;
    }
}

wchar_t ComposeMacDeadKeyByScan(MacDeadKeyKind kind, uint16_t baseScanCode, bool upper) noexcept {
    switch (kind) {
        case MacDeadKeyKind::Grave:
            switch (baseScanCode) {
                case 0x1E: return upper ? 0x00C0 : 0x00E0; // À / à
                case 0x12: return upper ? 0x00C8 : 0x00E8; // È / è
                case 0x17: return upper ? 0x00CC : 0x00EC; // Ì / ì
                case 0x18: return upper ? 0x00D2 : 0x00F2; // Ò / ò
                case 0x16: return upper ? 0x00D9 : 0x00F9; // Ù / ù
                default:   return 0;
            }
        case MacDeadKeyKind::Acute:
            switch (baseScanCode) {
                case 0x1E: return upper ? 0x00C1 : 0x00E1; // Á / á
                case 0x12: return upper ? 0x00C9 : 0x00E9; // É / é
                case 0x17: return upper ? 0x00CD : 0x00ED; // Í / í
                case 0x18: return upper ? 0x00D3 : 0x00F3; // Ó / ó
                case 0x16: return upper ? 0x00DA : 0x00FA; // Ú / ú
                default:   return 0;
            }
        case MacDeadKeyKind::Diaeresis:
            switch (baseScanCode) {
                case 0x1E: return upper ? 0x00C4 : 0x00E4; // Ä / ä
                case 0x12: return upper ? 0x00CB : 0x00EB; // Ë / ë
                case 0x17: return upper ? 0x00CF : 0x00EF; // Ï / ï
                case 0x18: return upper ? 0x00D6 : 0x00F6; // Ö / ö
                case 0x16: return upper ? 0x00DC : 0x00FC; // Ü / ü
                case 0x15: return upper ? 0x0178 : 0x00FF; // Ÿ / ÿ
                default:   return 0;
            }
        case MacDeadKeyKind::Circumflex:
            switch (baseScanCode) {
                case 0x1E: return upper ? 0x00C2 : 0x00E2; // Â / â
                case 0x12: return upper ? 0x00CA : 0x00EA; // Ê / ê
                case 0x17: return upper ? 0x00CE : 0x00EE; // Î / î
                case 0x18: return upper ? 0x00D4 : 0x00F4; // Ô / ô
                case 0x16: return upper ? 0x00DB : 0x00FB; // Û / û
                default:   return 0;
            }
        case MacDeadKeyKind::Tilde:
            switch (baseScanCode) {
                case 0x1E: return upper ? 0x00C3 : 0x00E3; // Ã / ã
                case 0x31: return upper ? 0x00D1 : 0x00F1; // Ñ / ñ
                case 0x18: return upper ? 0x00D5 : 0x00F5; // Õ / õ
                default:   return 0;
            }
        default:
            return 0;
    }
}

MacDeadKeyStepResult MacDeadKeyStateMachine::OnMatchedShortcut(
    uint16_t scanCode,
    bool shiftLayer,
    wchar_t mappedChar,
    bool combineEnabled,
    uintptr_t liveHwnd,
    ULONGLONG nowTick) noexcept
{
    if (IsPending() &&
        ((liveHwnd != 0 && pendingHwnd != 0 && liveHwnd != pendingHwnd) ||
         (nowTick >= armedTick && (nowTick - armedTick) > kPendingTimeoutMs))) {
        Clear();
    }

    const MacDeadKeyKind newDead = (!shiftLayer && combineEnabled)
        ? ScanCodeToMacDeadKeyKind(scanCode)
        : MacDeadKeyKind::None;

    if (!IsPending()) {
        if (newDead != MacDeadKeyKind::None) {
            pending     = newDead;
            pendingHwnd = liveHwnd;
            armedTick   = nowTick;
            return { MacDeadKeyAction::ArmedSwallow, 0, 0 };
        }
        return { MacDeadKeyAction::EmitSingle, mappedChar, 0 };
    }

    const wchar_t prevAccent = MacDeadKeyStandaloneChar(pending);
    if (newDead == pending) {
        // Same dead key pressed twice -> emit standalone accent once & exit dead state
        Clear();
        return { MacDeadKeyAction::EmitSingle, prevAccent, 0 };
    }
    if (newDead != MacDeadKeyKind::None) {
        // Different dead key pressed -> flush previous accent & arm the new dead key
        pending     = newDead;
        pendingHwnd = liveHwnd;
        armedTick   = nowTick;
        return { MacDeadKeyAction::EmitSingle, prevAccent, 0 };
    }

    // Non-dead macOS shortcut while a dead key was pending -> flush accent then shortcut symbol
    Clear();
    return { MacDeadKeyAction::EmitPair, prevAccent, mappedChar };
}

MacDeadKeyStepResult MacDeadKeyStateMachine::OnFollowUpKeyDown(
    WORD vk,
    uint16_t scanCode,
    bool isExt,
    bool upper,
    bool ctrlHeld,
    bool altHeld,
    bool winHeld,
    uintptr_t liveHwnd,
    ULONGLONG nowTick) noexcept
{
    if (!IsPending()) {
        return { MacDeadKeyAction::None, 0, 0 };
    }

    if ((liveHwnd != 0 && pendingHwnd != 0 && liveHwnd != pendingHwnd) ||
        (nowTick >= armedTick && (nowTick - armedTick) > kPendingTimeoutMs)) {
        Clear();
        return { MacDeadKeyAction::CancelPassthrough, 0, 0 };
    }

    if (ctrlHeld || altHeld || winHeld) {
        Clear();
        return { MacDeadKeyAction::CancelPassthrough, 0, 0 };
    }

    if (vk == VK_ESCAPE || vk == VK_BACK) {
        Clear();
        return { MacDeadKeyAction::CancelSwallow, 0, 0 };
    }

    if (vk == VK_SPACE) {
        const wchar_t standalone = MacDeadKeyStandaloneChar(pending);
        Clear();
        return { MacDeadKeyAction::EmitSingle, standalone, 0 };
    }

    const bool isControlOrNav =
        isExt ||
        vk == VK_RETURN || vk == VK_TAB || vk == VK_PAUSE || vk == VK_SNAPSHOT ||
        vk == VK_SCROLL || vk == VK_NUMLOCK || vk == VK_APPS || vk == VK_SLEEP ||
        vk == VK_INSERT || vk == VK_DELETE || vk == VK_HELP ||
        (vk >= VK_PRIOR && vk <= VK_DOWN) ||
        (vk >= VK_F1 && vk <= VK_F24) ||
        (vk >= VK_KANA && vk <= VK_KANJI) ||
        (vk >= VK_CONVERT && vk <= VK_MODECHANGE) ||
        vk == VK_PROCESSKEY ||
        (vk >= VK_BROWSER_BACK && vk <= VK_LAUNCH_APP2);
    if (isControlOrNav || scanCode >= 128u) {
        Clear();
        return { MacDeadKeyAction::CancelPassthrough, 0, 0 };
    }

    const wchar_t composed   = ComposeMacDeadKeyByScan(pending, scanCode, upper);
    const wchar_t standalone = MacDeadKeyStandaloneChar(pending);
    Clear();
    if (composed != 0) {
        return { MacDeadKeyAction::EmitSingle, composed, 0 };
    }
    return { MacDeadKeyAction::EmitAndReplayOrigKey, standalone, 0 };
}

const wchar_t* MacSubwordFallbackModeToIniKey(MacSubwordFallbackMode mode) noexcept {
    switch (mode) {
        case MacSubwordFallbackMode::FallbackCtrlWord:    return L"ctrl";
        case MacSubwordFallbackMode::PassthroughOriginal: return L"passthrough";
        default:                                          return L"ctrl";
    }
}

bool ParseMacSubwordFallbackMode(const std::wstring& raw, MacSubwordFallbackMode& outMode) noexcept {
    const std::wstring v = ToLowerW(TrimW(raw));
    if (v == L"ctrl" || v == L"fallback" || v == L"ctrlword" || v == L"ctrl_word") {
        outMode = MacSubwordFallbackMode::FallbackCtrlWord;
        return true;
    }
    if (v == L"passthrough" || v == L"original" || v == L"raw" || v == L"none") {
        outMode = MacSubwordFallbackMode::PassthroughOriginal;
        return true;
    }
    return false;
}

std::wstring MacSubwordFallbackModeToDisplayName(MacSubwordFallbackMode mode) {
    return i18n::Tr(mode == MacSubwordFallbackMode::PassthroughOriginal
        ? "macinput.fallback.passthrough"
        : "macinput.fallback.ctrl");
}

const wchar_t* MacSubwordVsCodeModeToIniKey(MacSubwordVsCodeMode mode) noexcept {
    switch (mode) {
        case MacSubwordVsCodeMode::AutoHybrid:        return L"auto";
        case MacSubwordVsCodeMode::KeybindingsBridge: return L"keybindings";
        case MacSubwordVsCodeMode::TsfInProcess:      return L"tsf";
        case MacSubwordVsCodeMode::None:              return L"none";
        default:                                      return L"auto";
    }
}

bool ParseMacSubwordVsCodeMode(const std::wstring& raw, MacSubwordVsCodeMode& outMode) noexcept {
    const std::wstring v = ToLowerW(TrimW(raw));
    if (v == L"auto" || v == L"hybrid" || v == L"default") {
        outMode = MacSubwordVsCodeMode::AutoHybrid;
        return true;
    }
    if (v == L"keybindings" || v == L"bridge" || v == L"native" || v == L"optin") {
        outMode = MacSubwordVsCodeMode::KeybindingsBridge;
        return true;
    }
    if (v == L"tsf" || v == L"editcontext" || v == L"hook") {
        outMode = MacSubwordVsCodeMode::TsfInProcess;
        return true;
    }
    if (v == L"none" || v == L"off" || v == L"disable" || v == L"disabled") {
        outMode = MacSubwordVsCodeMode::None;
        return true;
    }
    return false;
}

std::wstring MacSubwordVsCodeModeToDisplayName(MacSubwordVsCodeMode mode) {
    switch (mode) {
        case MacSubwordVsCodeMode::AutoHybrid:        return i18n::Tr("macinput.vscode.auto");
        case MacSubwordVsCodeMode::KeybindingsBridge: return i18n::Tr("macinput.vscode.keybindings");
        case MacSubwordVsCodeMode::TsfInProcess:      return i18n::Tr("macinput.vscode.tsf");
        case MacSubwordVsCodeMode::None:              return i18n::Tr("macinput.vscode.none");
        default:                                      return i18n::Tr("macinput.vscode.auto");
    }
}

const wchar_t* MacSubwordJetBrainsModeToIniKey(MacSubwordJetBrainsMode mode) noexcept {
    switch (mode) {
        case MacSubwordJetBrainsMode::KeymapBridge: return L"keymap";
        case MacSubwordJetBrainsMode::None:         return L"none";
        default:                                    return L"keymap";
    }
}

bool ParseMacSubwordJetBrainsMode(const std::wstring& raw, MacSubwordJetBrainsMode& outMode) noexcept {
    const std::wstring v = ToLowerW(TrimW(raw));
    if (v == L"keymap" || v == L"bridge" || v == L"humps" || v == L"optin" || v == L"on") {
        outMode = MacSubwordJetBrainsMode::KeymapBridge;
        return true;
    }
    if (v == L"none" || v == L"off" || v == L"disable" || v == L"disabled") {
        outMode = MacSubwordJetBrainsMode::None;
        return true;
    }
    return false;
}

std::wstring MacSubwordJetBrainsModeToDisplayName(MacSubwordJetBrainsMode mode) {
    return i18n::Tr(mode == MacSubwordJetBrainsMode::None
        ? "macinput.jetbrains.none"
        : "macinput.jetbrains.keymap");
}

bool IsGoogleDocsWindowTitleAndProc(const std::wstring& procNameLower, const std::wstring& windowTitle) noexcept {
    if (procNameLower.empty() || windowTitle.empty()) return false;
    const bool isBrowser =
        procNameLower == L"chrome.exe" || procNameLower == L"msedge.exe" ||
        procNameLower == L"firefox.exe" || procNameLower == L"brave.exe" ||
        procNameLower == L"vivaldi.exe" || procNameLower == L"opera.exe" ||
        procNameLower == L"whale.exe" || procNameLower == L"arc.exe" ||
        procNameLower == L"zen.exe" || procNameLower == L"waterfox.exe" ||
        procNameLower == L"floorp.exe" || procNameLower == L"chromium.exe" ||
        procNameLower == L"thorium.exe" || procNameLower == L"librewolf.exe" ||
        procNameLower == L"chrome_proxy.exe" || procNameLower == L"msedge_proxy.exe";
    if (!isBrowser) return false;

    std::wstring low = windowTitle;
    for (wchar_t& c : low) c = static_cast<wchar_t>(std::towlower(c));
    return low.find(L"google docs") != std::wstring::npos ||
           low.find(L"google \xBB38\xC11C") != std::wstring::npos || // Google 문서
           low.find(L"google \x30C9\x30AD\x30E5\x30E1\x30F3\x30C8") != std::wstring::npos || // Google ドキュメント
           low.find(L"google \x6587\x6863") != std::wstring::npos || // Google 文档
           low.find(L"google \x6587\x4EF6") != std::wstring::npos || // Google 文件
           low.find(L"docs.google.com/document") != std::wstring::npos;
}

std::wstring NormalizeExcludedAppName(const std::wstring& raw) {
    std::wstring s = TrimW(raw);
    while (!s.empty() && (s.front() == L'"' || s.front() == L'\'')) s.erase(s.begin());
    while (!s.empty() && (s.back() == L'"' || s.back() == L'\'')) s.pop_back();
    s = TrimW(s);
    if (s.empty()) return {};

    size_t slash = s.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        s = s.substr(slash + 1u);
    }
    s = TrimW(s);
    if (s.empty()) return {};

    s = ToLowerW(s);
    if (s.find(L'.') == std::wstring::npos) {
        s += L".exe";
    }
    return s;
}

std::wstring NormalizeMacExcludedAppComment(const std::wstring& rawComment) {
    return NormalizeExclusionComment(rawComment);
}

const std::vector<MacBuiltInExclusionEntry>& GetBuiltInMacInputExclusionEntries() {
    static const std::vector<MacBuiltInExclusionEntry> kCatalog = []() {
        std::vector<MacBuiltInExclusionEntry> out;
        auto push = [&](const wchar_t* pat, MacBuiltInExclusionCategory cat) {
            out.push_back({ pat, cat });
        };

        // 1. Active Anti-Cheat Runtimes & Protected Game Clients (immediately unhooks WH_KEYBOARD_LL)
        push(L"EasyAntiCheat.exe",           MacBuiltInExclusionCategory::ActiveAntiCheat);
        push(L"EasyAntiCheat_EOS.exe",       MacBuiltInExclusionCategory::ActiveAntiCheat);
        push(L"EasyAntiCheat_EOS_Setup.exe", MacBuiltInExclusionCategory::ActiveAntiCheat);
        push(L"start_protected_game.exe",    MacBuiltInExclusionCategory::ActiveAntiCheat);
        push(L"BEClient.exe",                MacBuiltInExclusionCategory::ActiveAntiCheat);
        push(L"BEClient_x64.exe",            MacBuiltInExclusionCategory::ActiveAntiCheat);
        push(L"BELauncher.exe",              MacBuiltInExclusionCategory::ActiveAntiCheat);
        push(L"EAAntiCheat.GameServiceLauncher.exe", MacBuiltInExclusionCategory::ActiveAntiCheat);
        push(L"League of Legends.exe",       MacBuiltInExclusionCategory::ActiveAntiCheat);
        push(L"VALORANT-Win64-Shipping.exe", MacBuiltInExclusionCategory::ActiveAntiCheat);
        push(L"TslGame.exe",                 MacBuiltInExclusionCategory::ActiveAntiCheat);
        push(L"SGuard64.exe",                MacBuiltInExclusionCategory::ActiveAntiCheat);
        push(L"faceitclient.exe",            MacBuiltInExclusionCategory::ActiveAntiCheat);
        push(L"GameMon.des",                 MacBuiltInExclusionCategory::ActiveAntiCheat);
        push(L"GameMon64.des",               MacBuiltInExclusionCategory::ActiveAntiCheat);
        push(L"xhunter1.exe",                MacBuiltInExclusionCategory::ActiveAntiCheat);
        push(L"xxd-0.xem",                   MacBuiltInExclusionCategory::ActiveAntiCheat);
        push(L"*_be.exe / *_eac.exe / *_zk.exe / *_uc.exe", MacBuiltInExclusionCategory::ActiveAntiCheat);

        // 2. Resident Background Anti-Cheat Services & Trays (bypassed whenever focused; never stuck idle)
        push(L"vgc.exe",                     MacBuiltInExclusionCategory::IdleAntiCheatService);
        push(L"vgtray.exe",                  MacBuiltInExclusionCategory::IdleAntiCheatService);
        push(L"BEService.exe",               MacBuiltInExclusionCategory::IdleAntiCheatService);
        push(L"BEService_x64.exe",           MacBuiltInExclusionCategory::IdleAntiCheatService);
        push(L"EAAntiCheat.GameService.exe", MacBuiltInExclusionCategory::IdleAntiCheatService);
        push(L"FACEITService.exe",           MacBuiltInExclusionCategory::IdleAntiCheatService);
        push(L"SGuardSvc64.exe",             MacBuiltInExclusionCategory::IdleAntiCheatService);
        push(L"ACE-Tray.exe",                MacBuiltInExclusionCategory::IdleAntiCheatService);
        push(L"NGM.exe",                     MacBuiltInExclusionCategory::IdleAntiCheatService);
        push(L"zksvc.exe",                   MacBuiltInExclusionCategory::IdleAntiCheatService);
        push(L"ucsvc.exe",                   MacBuiltInExclusionCategory::IdleAntiCheatService);

        // 3. Automatic Game Executable Patterns & Game Library Folders
        push(L"*-Win64-Shipping.exe / *-Win32-Shipping.exe", MacBuiltInExclusionCategory::GameAutoDetect);
        push(L"*GameLauncher.exe",           MacBuiltInExclusionCategory::GameAutoDetect);
        push(L"\\SteamApps\\common\\",       MacBuiltInExclusionCategory::GameAutoDetect);
        push(L"\\Riot Games\\",              MacBuiltInExclusionCategory::GameAutoDetect);
        push(L"\\Epic Games\\",              MacBuiltInExclusionCategory::GameAutoDetect);
        push(L"\\EA Games\\",                MacBuiltInExclusionCategory::GameAutoDetect);
        push(L"\\XboxGames\\",               MacBuiltInExclusionCategory::GameAutoDetect);
        push(L"\\Ubisoft Game Launcher\\games\\", MacBuiltInExclusionCategory::GameAutoDetect);
        push(L"\\Nexon\\ · \\Krafton\\ · \\PearlAbyss\\ · \\NCSoft\\", MacBuiltInExclusionCategory::GameAutoDetect);
        push(L"\\Smilegate\\ · \\HoYoverse\\ · \\miHoYo\\ · \\Kuro Games\\", MacBuiltInExclusionCategory::GameAutoDetect);

        return out;
    }();
    return kCatalog;
}

// ============================================================================
// Persistence (UTF-8 mac_input.ini, dual-location mirror)
// ============================================================================
static std::wstring GetUserMacInputConfigPath() {
    return GetSaeotUserDataDir() + L"\\mac_input.ini";
}

static std::wstring GetSystemMacInputConfigPath() {
    return GetSaeotDataDir() + L"\\mac_input.ini";
}

std::wstring ResolveNewestMacInputConfigPath(const std::wstring& userPath, const std::wstring& sysPath) {
    WIN32_FILE_ATTRIBUTE_DATA uAttr{}, sAttr{};
    const bool hasUser = !userPath.empty() &&
                         (GetFileAttributesExW(userPath.c_str(), GetFileExInfoStandard, &uAttr) != FALSE);
    const bool hasSys  = !sysPath.empty() &&
                         (GetFileAttributesExW(sysPath.c_str(), GetFileExInfoStandard, &sAttr) != FALSE);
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

std::wstring GetDefaultMacInputConfigPath() {
    return ResolveNewestMacInputConfigPath(GetUserMacInputConfigPath(), GetSystemMacInputConfigPath());
}

static std::string SerializeMacInputSettingsUtf8(const MacInputSettings& sIn) {
    // Ensure active vectors & structured entries are always mutually consistent on save
    MacInputSettings s = sIn;
    if (s.specialCharsExclusionEntries.empty() && !s.specialCharsExcludedApps.empty()) {
        for (const auto& a : s.specialCharsExcludedApps) s.AddExcludedApp(false, a);
    }
    if (s.subwordExclusionEntries.empty() && !s.subwordExcludedApps.empty()) {
        for (const auto& a : s.subwordExcludedApps) s.AddExcludedApp(true, a);
    }
    s.SyncActiveExcludedAppLists();

    std::wstring buf;
    buf.reserve(1536);

    auto writeEntries = [&](const std::vector<std::wstring>& activeApps,
                            const std::vector<MacExcludedAppEntry>& entries) {
        // Legacy active-only list (100% backwards-compatible with older readers)
        buf += L"ExcludedAppCount=" + std::to_wstring(activeApps.size()) + L"\r\n";
        for (size_t i = 0; i < activeApps.size(); ++i) {
            buf += L"ExcludedApp" + std::to_wstring(i) + L"=" + activeApps[i] + L"\r\n";
        }
        // Full entries with enabled toggle & UTF-8 comment
        buf += L"ExcludedEntryCount=" + std::to_wstring(entries.size()) + L"\r\n";
        for (size_t i = 0; i < entries.size(); ++i) {
            const std::wstring idx = std::to_wstring(i);
            buf += L"ExcludedEntry" + idx + L"=" + entries[i].processName + L"\r\n";
            buf += L"ExcludedEntryEnabled" + idx + L"=" + std::wstring(entries[i].enabled ? L"1" : L"0") + L"\r\n";
            const std::wstring cleanNote = NormalizeMacExcludedAppComment(entries[i].comment);
            if (!cleanNote.empty()) {
                buf += L"ExcludedEntryComment" + idx + L"=" + cleanNote + L"\r\n";
            }
        }
    };

    buf += L"[SpecialChars]\r\n";
    buf += L"Enabled=" + std::wstring(s.specialCharsEnabled ? L"1" : L"0") + L"\r\n";
    buf += L"TriggerKey=" + std::wstring(MacInputTriggerKeyToIniKey(s.specialCharsTrigger)) + L"\r\n";
    buf += L"DeadKeyMode=" + std::wstring(MacDeadKeyModeToIniKey(s.specialCharsDeadKeyMode)) + L"\r\n";
    buf += L"GoogleDocsPngPaste=" + std::wstring(s.googleDocsPngPaste ? L"1" : L"0") + L"\r\n";
    buf += L"GoogleDocsPngSize=" + std::to_wstring(NormalizeGoogleDocsPngSizePx(s.googleDocsPngSize)) + L"\r\n";
    writeEntries(s.specialCharsExcludedApps, s.specialCharsExclusionEntries);
    buf += L"DisabledShortcutCount=" + std::to_wstring(s.disabledShortcutIds.size()) + L"\r\n";
    for (size_t i = 0; i < s.disabledShortcutIds.size(); ++i) {
        buf += L"DisabledShortcut" + std::to_wstring(i) + L"=" + Utf8ToWide(s.disabledShortcutIds[i]) + L"\r\n";
    }

    buf += L"\r\n[SubwordNav]\r\n";
    buf += L"Enabled=" + std::wstring(s.subwordNavEnabled ? L"1" : L"0") + L"\r\n";
    buf += L"TriggerKey=" + std::wstring(MacInputTriggerKeyToIniKey(s.subwordTrigger)) + L"\r\n";
    buf += L"FallbackMode=" + std::wstring(MacSubwordFallbackModeToIniKey(s.subwordFallbackMode)) + L"\r\n";
    buf += L"VsCodeMode=" + std::wstring(MacSubwordVsCodeModeToIniKey(s.subwordVsCodeMode)) + L"\r\n";
    buf += L"JetBrainsMode=" + std::wstring(MacSubwordJetBrainsModeToIniKey(s.subwordJetBrainsMode)) + L"\r\n";
    writeEntries(s.subwordExcludedApps, s.subwordExclusionEntries);

    return WideToUtf8(buf);
}

static bool ParseMacInputSettingsUtf8(const std::string& raw, MacInputSettings& out) {
    out = MacInputSettings{};
    size_t start = 0;
    if (raw.size() >= 3 &&
        static_cast<uint8_t>(raw[0]) == 0xEF &&
        static_cast<uint8_t>(raw[1]) == 0xBB &&
        static_cast<uint8_t>(raw[2]) == 0xBF) {
        start = 3;
    }

    struct RawEntryBucket {
        bool hasEntrySection = false;
        std::vector<std::wstring> legacyApps;
        struct Indexed {
            std::wstring name;
            bool         hasEnabled = false;
            bool         enabled    = true;
            std::wstring comment;
        };
        std::vector<std::pair<size_t, Indexed>> indexed;
        Indexed& GetOrCreate(size_t idx) {
            for (auto& kv : indexed) {
                if (kv.first == idx) return kv.second;
            }
            indexed.push_back({ idx, Indexed{} });
            return indexed.back().second;
        }
    };
    RawEntryBucket charsBucket, subBucket;

    auto parseEntryKey = [](const std::wstring& key, const std::wstring& val, RawEntryBucket& b) -> bool {
        if (_wcsicmp(key.c_str(), L"ExcludedEntryCount") == 0) {
            b.hasEntrySection = true;
            return true;
        }
        auto parseDigits = [](const wchar_t* s, size_t& outIdx) -> bool {
            if (!s || !*s) return false;
            size_t v = 0;
            for (const wchar_t* p = s; *p; ++p) {
                if (*p < L'0' || *p > L'9') return false;
                v = v * 10u + static_cast<size_t>(*p - L'0');
            }
            outIdx = v;
            return true;
        };
        size_t idx = 0;
        if (key.size() > 20 && _wcsnicmp(key.c_str(), L"ExcludedEntryEnabled", 20) == 0 && parseDigits(key.c_str() + 20, idx)) {
            b.hasEntrySection = true;
            auto& slot = b.GetOrCreate(idx);
            slot.hasEnabled = true;
            slot.enabled = !(val == L"0" || _wcsicmp(val.c_str(), L"false") == 0);
            return true;
        }
        if (key.size() > 20 && _wcsnicmp(key.c_str(), L"ExcludedEntryComment", 20) == 0 && parseDigits(key.c_str() + 20, idx)) {
            b.hasEntrySection = true;
            b.GetOrCreate(idx).comment = NormalizeMacExcludedAppComment(val);
            return true;
        }
        if (key.size() > 13 && _wcsnicmp(key.c_str(), L"ExcludedEntry", 13) == 0 && parseDigits(key.c_str() + 13, idx)) {
            b.hasEntrySection = true;
            b.GetOrCreate(idx).name = NormalizeExcludedAppName(val);
            return true;
        }
        if (key.size() > 11 && _wcsnicmp(key.c_str(), L"ExcludedApp", 11) == 0 &&
            _wcsicmp(key.c_str(), L"ExcludedAppCount") != 0) {
            const std::wstring norm = NormalizeExcludedAppName(val);
            if (!norm.empty()) b.legacyApps.push_back(norm);
            return true;
        }
        return false;
    };

    const std::wstring text = Utf8ToWide(raw.substr(start));
    std::wstring curSection;

    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find(L'\n', pos);
        std::wstring line = (nl == std::wstring::npos) ? text.substr(pos) : text.substr(pos, nl - pos);
        pos = (nl == std::wstring::npos) ? (text.size() + 1u) : (nl + 1u);

        if (!line.empty() && line.back() == L'\r') line.pop_back();
        line = TrimW(line);
        if (line.empty() || line[0] == L';' || line[0] == L'#') continue;

        if (line.front() == L'[' && line.back() == L']') {
            curSection = TrimW(line.substr(1, line.size() - 2));
            continue;
        }

        size_t eq = line.find(L'=');
        if (eq == std::wstring::npos) continue;
        const std::wstring key = TrimW(line.substr(0, eq));
        const std::wstring val = TrimW(line.substr(eq + 1));

        if (_wcsicmp(curSection.c_str(), L"SpecialChars") == 0) {
            if (_wcsicmp(key.c_str(), L"Enabled") == 0) {
                out.specialCharsEnabled = (val == L"1" || _wcsicmp(val.c_str(), L"true") == 0);
            } else if (_wcsicmp(key.c_str(), L"TriggerKey") == 0) {
                MacInputTriggerKey tk = MacInputTriggerKey::Auto;
                if (ParseMacInputTriggerKey(val, tk)) {
                    out.specialCharsTrigger = tk;
                }
            } else if (_wcsicmp(key.c_str(), L"DeadKeyMode") == 0) {
                MacDeadKeyMode dm = MacDeadKeyMode::NoCombine;
                if (ParseMacDeadKeyMode(val, dm)) {
                    out.specialCharsDeadKeyMode = dm;
                }
            } else if (_wcsicmp(key.c_str(), L"GoogleDocsPngPaste") == 0) {
                out.googleDocsPngPaste = (val == L"1" || _wcsicmp(val.c_str(), L"true") == 0);
            } else if (_wcsicmp(key.c_str(), L"GoogleDocsPngSize") == 0) {
                const unsigned long parsedSz = wcstoul(val.c_str(), nullptr, 10);
                if (parsedSz > 0) {
                    out.googleDocsPngSize = NormalizeGoogleDocsPngSizePx(static_cast<uint32_t>(parsedSz));
                }
            } else if (parseEntryKey(key, val, charsBucket)) {
                // handled
            } else if (key.size() > 16 && _wcsnicmp(key.c_str(), L"DisabledShortcut", 16) == 0 &&
                       _wcsicmp(key.c_str(), L"DisabledShortcutCount") != 0) {
                if (const auto* def = FindMacOptionShortcutByIdW(val)) {
                    out.SetShortcutEnabled(def->id, false);
                }
            }
        } else if (_wcsicmp(curSection.c_str(), L"SubwordNav") == 0) {
            if (_wcsicmp(key.c_str(), L"Enabled") == 0) {
                out.subwordNavEnabled = (val == L"1" || _wcsicmp(val.c_str(), L"true") == 0);
            } else if (_wcsicmp(key.c_str(), L"TriggerKey") == 0) {
                MacInputTriggerKey tk = MacInputTriggerKey::Auto;
                if (ParseMacInputTriggerKey(val, tk)) {
                    out.subwordTrigger = tk;
                }
            } else if (_wcsicmp(key.c_str(), L"FallbackMode") == 0) {
                MacSubwordFallbackMode fb = MacSubwordFallbackMode::FallbackCtrlWord;
                if (ParseMacSubwordFallbackMode(val, fb)) {
                    out.subwordFallbackMode = fb;
                }
            } else if (_wcsicmp(key.c_str(), L"VsCodeMode") == 0) {
                MacSubwordVsCodeMode vm = MacSubwordVsCodeMode::AutoHybrid;
                if (ParseMacSubwordVsCodeMode(val, vm)) {
                    out.subwordVsCodeMode = vm;
                }
            } else if (_wcsicmp(key.c_str(), L"JetBrainsMode") == 0) {
                MacSubwordJetBrainsMode jm = MacSubwordJetBrainsMode::KeymapBridge;
                if (ParseMacSubwordJetBrainsMode(val, jm)) {
                    out.subwordJetBrainsMode = jm;
                }
            } else if (parseEntryKey(key, val, subBucket)) {
                // handled
            }
        }
    }

    auto finalizeBucket = [](RawEntryBucket& b, std::vector<MacExcludedAppEntry>& dstEntries) {
        dstEntries.clear();
        if (b.hasEntrySection) {
            std::sort(b.indexed.begin(), b.indexed.end(),
                      [](const auto& a, const auto& c) { return a.first < c.first; });
            for (const auto& kv : b.indexed) {
                const auto& slot = kv.second;
                if (slot.name.empty()) continue;
                bool dup = false;
                for (const auto& existing : dstEntries) {
                    if (existing.processName == slot.name) { dup = true; break; }
                }
                if (!dup) {
                    dstEntries.push_back({ slot.name, slot.hasEnabled ? slot.enabled : true, slot.comment });
                }
            }
        } else {
            for (const auto& norm : b.legacyApps) {
                bool dup = false;
                for (const auto& existing : dstEntries) {
                    if (existing.processName == norm) { dup = true; break; }
                }
                if (!dup) {
                    dstEntries.push_back({ norm, true, L"" });
                }
            }
        }
    };
    finalizeBucket(charsBucket, out.specialCharsExclusionEntries);
    finalizeBucket(subBucket,   out.subwordExclusionEntries);
    out.SyncActiveExcludedAppLists();
    return true;
}

bool LoadMacInputSettingsFromPath(const std::wstring& iniPath, MacInputSettings& outSettings) {
    outSettings = MacInputSettings{};
    std::string raw;
    if (!ReadFileUtf8(iniPath, raw)) {
        return false;
    }
    return ParseMacInputSettingsUtf8(raw, outSettings);
}

bool SaveMacInputSettingsToPath(const std::wstring& iniPath, const MacInputSettings& settings) {
    const std::string data = SerializeMacInputSettingsUtf8(settings);
    return WriteFileUtf8Atomic(iniPath, data);
}

bool LoadMacInputSettings(MacInputSettings& outSettings) {
    ScopedNamedMutex lock(kMutexConfigIniName, 5000);
    return LoadMacInputSettingsFromPath(GetDefaultMacInputConfigPath(), outSettings);
}

bool SaveMacInputSettings(const MacInputSettings& settings) {
    ScopedNamedMutex lock(kMutexConfigIniName, 5000);
    EnsureSaeotDataDirectoryAcls();
    const std::string data = SerializeMacInputSettingsUtf8(settings);
    const bool okUser = WriteFileUtf8Atomic(GetUserMacInputConfigPath(), data);
    const bool okSys  = WriteFileUtf8Atomic(GetSystemMacInputConfigPath(), data);
    return okUser || okSys;
}

// ============================================================================
// Pure Subword (CamelCase + Acronym + Digit + Whitespace + Symbol + CJK) Engine
// ============================================================================
size_t ComputeSubwordBoundary(std::wstring_view text, size_t caretPos, bool moveRight) noexcept {
    if (text.empty()) return 0;
    if (caretPos > text.size()) caretPos = text.size();

    const std::vector<DecodedCp> cps = DecodeUtf16ToCodePoints(text);
    const size_t n = cps.size();
    if (n == 0) return 0;

    // Map UTF-16 caretPos to code point index (never splitting a surrogate pair).
    size_t cpIdx = n;
    for (size_t i = 0; i < n; ++i) {
        if (caretPos <= cps[i].utf16Start) {
            cpIdx = i;
            break;
        }
        if (caretPos < cps[i].utf16End) {
            // Caret landed inside a surrogate pair: align cleanly to the edge in travel direction.
            cpIdx = moveRight ? i : (i + 1u);
            break;
        }
    }

    if (moveRight) {
        if (cpIdx >= n) return text.size();
        // If caret is on a newline, step across that newline only.
        if (cps[cpIdx].kind == SubwordCharKind::Newline) {
            const size_t nextCp = ConsumeSubwordTokenRight(cps, cpIdx);
            return (nextCp < n) ? cps[nextCp].utf16Start : text.size();
        }
        // macOS-style Option+Right feel: skip any inline horizontal spaces immediately ahead
        // (stopping before newlines), then consume one subword token (CamelCase/acronym/digit/punct/CJK).
        size_t p = cpIdx;
        while (p < n && cps[p].kind == SubwordCharKind::Space) ++p;
        if (p >= n) return text.size();
        if (cps[p].kind == SubwordCharKind::Newline) {
            // Leading spaces up to end of line: stop before newline if we advanced across spaces,
            // otherwise consume the newline.
            return (p > cpIdx) ? cps[p].utf16Start : cps[ConsumeSubwordTokenRight(cps, p) - 1u].utf16End;
        }
        const size_t nextCp = ConsumeSubwordTokenRight(cps, p);
        return (nextCp < n) ? cps[nextCp].utf16Start : text.size();
    } else {
        if (cpIdx == 0) return 0;
        // If immediately preceded by a newline, step across that newline only.
        if (cps[cpIdx - 1u].kind == SubwordCharKind::Newline) {
            const size_t prevCp = ConsumeSubwordTokenLeft(cps, cpIdx);
            return cps[prevCp].utf16Start;
        }
        // macOS-style Option+Left feel: skip any inline horizontal spaces immediately behind
        // (stopping at newlines), then consume one subword token leftward.
        size_t p = cpIdx;
        while (p > 0 && cps[p - 1u].kind == SubwordCharKind::Space) --p;
        if (p == 0) return 0;
        if (cps[p - 1u].kind == SubwordCharKind::Newline) {
            return (p < cpIdx) ? cps[p].utf16Start : cps[ConsumeSubwordTokenLeft(cps, p)].utf16Start;
        }
        const size_t prevCp = ConsumeSubwordTokenLeft(cps, p);
        return cps[prevCp].utf16Start;
    }
}

SubwordRange ComputeSubwordDeleteRange(std::wstring_view text, size_t selStart, size_t selEnd, bool deleteForward) noexcept {
    const size_t n  = text.size();
    const size_t lo = std::min(std::min(selStart, selEnd), n);
    const size_t hi = std::min(std::max(selStart, selEnd), n);
    if (lo != hi) {
        return SubwordRange{ lo, hi };
    }
    const size_t target = ComputeSubwordBoundary(text, lo, deleteForward);
    if (target == lo) {
        return SubwordRange{ lo, lo };
    }
    return deleteForward ? SubwordRange{ lo, target } : SubwordRange{ target, lo };
}

// ============================================================================
// Pure Physical vs Logically-Suppressed Modifier Tracker (Continuous Input Safe)
// ============================================================================
void MacInputModifierTracker::Reset(
    bool osLAlt, bool osRAlt, bool osLShift, bool osRShift,
    bool osLCtrl, bool osRCtrl, bool osLWin, bool osRWin) noexcept
{
    lAltDown        = osLAlt;
    rAltDown        = osRAlt;
    lShiftDown      = osLShift;
    rShiftDown      = osRShift;
    lCtrlDown       = osLCtrl;
    rCtrlDown       = osRCtrl;
    lWinDown        = osLWin;
    rWinDown        = osRWin;
    lAltSuppressed         = false;
    rAltSuppressed         = false;
    lCtrlSuppressed        = false;
    rCtrlSuppressed        = false;
    capsLockDown           = false;
    capsLockUsedAsChord    = false;
    capsLockPromotedToHold = false;
    capsLockSuppressed     = false;
}

bool MacInputModifierTracker::HandleCapsLockEvent(
    bool isKeyDown, bool capsTriggerActive,
    bool& outSwallow, CapsLockAction& outAction) noexcept
{
    outSwallow = false;
    outAction  = CapsLockAction::None;
    if (isKeyDown) {
        if (!capsLockDown) {
            if (!capsTriggerActive) {
                return false; // CapsLock is not an active trigger -> normal OS behavior
            }
            capsLockDown           = true;
            capsLockUsedAsChord    = false;
            capsLockPromotedToHold = false;
            capsLockSuppressed     = false;
            outSwallow             = true;
            outAction              = CapsLockAction::ArmHoldTimer;
            return true;
        }
        // Hardware auto-repeat while physically held:
        // - If already promoted to native OS hold (and not suppressed by a late chord), pass through
        //   so Windows & foreground apps see continuous native VK_CAPITAL hold & repeats!
        // - Otherwise (still inside 200ms grace window or already suppressed by a chord), swallow.
        outSwallow = !(capsLockPromotedToHold && !capsLockSuppressed);
        return true;
    } else {
        if (!capsLockDown) {
            return false;
        }
        const bool wasChord    = capsLockUsedAsChord;
        const bool wasPromoted = capsLockPromotedToHold;
        const bool wasSupp     = capsLockSuppressed;
        capsLockDown           = false;
        capsLockUsedAsChord    = false;
        capsLockPromotedToHold = false;
        capsLockSuppressed     = false;

        outSwallow = true;
        if (wasPromoted && !wasSupp) {
            // Promoted to OS-held with no chord -> emit VK_CAPITAL KEYUP strictly FIFO via worker
            // so it can never race ahead of the queued HoldCapsLockDown KEYDOWN!
            outAction = CapsLockAction::ReleasePromotedHold;
        } else if (wasSupp || wasChord) {
            // Chord already executed (either before promotion or reverted via UP+DOWN+UP)
            outAction = CapsLockAction::CancelTimerOnly;
        } else {
            // Quick solitary tap released before hold-promotion threshold -> toggle CapsLock cleanly!
            outAction = CapsLockAction::CancelTimerAndTap;
        }
        return true;
    }
}

bool MacInputModifierTracker::PromoteCapsLockHold() noexcept {
    if (!capsLockDown || capsLockUsedAsChord || capsLockPromotedToHold || capsLockSuppressed) {
        return false;
    }
    capsLockPromotedToHold = true;
    return true;
}

bool MacInputModifierTracker::HandlePhysicalModifierEvent(
    WORD vk, bool isKeyDown, bool& outSwallow) noexcept
{
    outSwallow = false;

    auto handleSuppressible = [&](bool& physDown, bool& suppressed) -> bool {
        if (isKeyDown) {
            if (physDown && suppressed) {
                // Hardware keyboard auto-repeat while we already logically released this modifier:
                // swallow it so OS does not re-press Alt/Ctrl mid-chord or activate menu bars!
                outSwallow = true;
            } else {
                physDown   = true;
                suppressed = false;
            }
        } else {
            physDown = false;
            if (suppressed) {
                // We already emitted masked KEYUP earlier during the chord; swallow the redundant
                // final physical keyup cleanly so target apps never see an orphan release.
                suppressed = false;
                outSwallow = true;
            }
        }
        return true;
    };

    switch (vk) {
        case VK_LMENU:    return handleSuppressible(lAltDown,  lAltSuppressed);
        case VK_RMENU:    return handleSuppressible(rAltDown,  rAltSuppressed);
        case VK_LCONTROL: return handleSuppressible(lCtrlDown, lCtrlSuppressed);
        case VK_RCONTROL: return handleSuppressible(rCtrlDown, rCtrlSuppressed);
        case VK_LSHIFT:   lShiftDown = isKeyDown; return true;
        case VK_RSHIFT:   rShiftDown = isKeyDown; return true;
        case VK_LWIN:     lWinDown   = isKeyDown; return true;
        case VK_RWIN:     rWinDown   = isKeyDown; return true;
        default:          return false;
    }
}

void MacInputModifierTracker::SelfHealUnsuppressed(
    bool osLAlt, bool osRAlt, bool osLShift, bool osRShift,
    bool osLCtrl, bool osRCtrl, bool osLWin, bool osRWin) noexcept
{
    // CRITICAL: Never clear a modifier whose OS async state is 0 because WE synthetically
    // released it during an active physical hold!
    if (lAltDown   && !lAltSuppressed  && !osLAlt)   lAltDown   = false;
    if (rAltDown   && !rAltSuppressed  && !osRAlt)   rAltDown   = false;
    if (lCtrlDown  && !lCtrlSuppressed && !osLCtrl)  lCtrlDown  = false;
    if (rCtrlDown  && !rCtrlSuppressed && !osRCtrl)  rCtrlDown  = false;
    if (lShiftDown && !osLShift)                     lShiftDown = false;
    if (rShiftDown && !osRShift)                     rShiftDown = false;
    if (lWinDown   && !osLWin)                       lWinDown   = false;
    if (rWinDown   && !osRWin)                       rWinDown   = false;
}

bool MacInputModifierTracker::MatchesTrigger(MacInputTriggerKey effTrigger) const noexcept {
    if (lWinDown || rWinDown) return false;
    switch (effTrigger) {
        case MacInputTriggerKey::CapsLock:
            return capsLockDown && !lAltDown && !rAltDown && !lCtrlDown && !rCtrlDown;
        case MacInputTriggerKey::LeftAlt:
            return lAltDown && !rAltDown && !lCtrlDown && !rCtrlDown && !capsLockDown;
        case MacInputTriggerKey::RightAlt:
            return rAltDown && !lAltDown && !lCtrlDown && !rCtrlDown && !capsLockDown;
        case MacInputTriggerKey::BothAlt:
            return (lAltDown || rAltDown) && !lCtrlDown && !rCtrlDown && !capsLockDown;
        case MacInputTriggerKey::RightCtrl:
            return rCtrlDown && !lCtrlDown && !lAltDown && !rAltDown && !capsLockDown;
        case MacInputTriggerKey::CtrlAlt:
            return (lCtrlDown || rCtrlDown) && (lAltDown || rAltDown) && !capsLockDown;
        default:
            return capsLockDown && !lAltDown && !rAltDown && !lCtrlDown && !rCtrlDown;
    }
}

MacInputModifierTracker::ModReleasePlan MacInputModifierTracker::BeginTriggerSuppression() noexcept {
    ModReleasePlan plan{};
    if (lAltDown && !lAltSuppressed) {
        plan.releaseLAlt = true;
        lAltSuppressed   = true;
    }
    if (rAltDown && !rAltSuppressed) {
        plan.releaseRAlt = true;
        rAltSuppressed   = true;
    }
    if (lCtrlDown && !lCtrlSuppressed) {
        plan.releaseLCtrl = true;
        lCtrlSuppressed   = true;
    }
    if (rCtrlDown && !rCtrlSuppressed) {
        plan.releaseRCtrl = true;
        rCtrlSuppressed   = true;
    }
    if (capsLockDown) {
        capsLockUsedAsChord = true;
        if (capsLockPromotedToHold && !capsLockSuppressed) {
            plan.revertPromotedCapsLock = true;
            capsLockSuppressed          = true;
        }
    }
    return plan;
}

// ============================================================================
// Anti-Cheat & Protected Game Detection for WH_KEYBOARD_LL Safety
// ============================================================================
WORD NormalizeMacInputVkAndScan(WORD rawVk, WORD rawScan, bool isExt, WORD& outScan) noexcept {
    WORD vk = rawVk;
    WORD sc = static_cast<WORD>(rawScan & 0xFFu);
    if (sc == 0u && vk != 0u) {
        sc = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC) & 0xFFu);
    }
    if (vk == VK_MENU) {
        vk = isExt ? VK_RMENU : VK_LMENU;
    } else if (vk == VK_CONTROL) {
        vk = isExt ? VK_RCONTROL : VK_LCONTROL;
    } else if (vk == VK_SHIFT) {
        vk = (sc == 0x36u) ? VK_RSHIFT : VK_LSHIFT;
    }
    outScan = sc;
    return vk;
}

bool ShouldBlockSubwordForNonEditSurface(
    MacInputTriggerKey effTrigger,
    bool isArrowMove,
    bool focusKnownNonEdit,
    bool allowTsfRead,
    bool fgStale) noexcept
{
    if (!focusKnownNonEdit || allowTsfRead || fgStale || !isArrowMove) {
        return false;
    }
    // Only Alt-family + Left/Right conflicts with Browser / Explorer Back & Forward navigation!
    // CapsLock and RightCtrl are never OS navigation shortcuts, so never block them on stale/lazy UIA trees.
    return effTrigger == MacInputTriggerKey::LeftAlt ||
           effTrigger == MacInputTriggerKey::RightAlt ||
           effTrigger == MacInputTriggerKey::BothAlt ||
           effTrigger == MacInputTriggerKey::CtrlAlt;
}

bool IsIdleBackgroundAntiCheatProcessName(const std::wstring& procNameLower) {
    if (procNameLower.empty()) return false;
    // Persistent boot-time / background anti-cheat services and tray helpers that stay running
    // 24/7 even when NO game is active. They remain strictly excluded from DLL injection
    // (IsAntiCheatProcessName) and bypassed whenever focused (IsGameOrAntiCheatProcess),
    // but must NOT globally kill WH_KEYBOARD_LL across Notepad/Chrome/IDEs when idle!
    static constexpr const wchar_t* kIdleBackgroundServices[] = {
        L"vgtray.exe",                    // Riot Vanguard tray icon
        L"vgc.exe",                       // Riot Vanguard user-mode service (idle when LoL/Valorant closed)
        L"beservice.exe",                 // BattlEye background service
        L"beservice_x64.exe",             // BattlEye 64-bit background service
        L"eaanticheat.gameservice.exe",   // EA Javelin background service
        L"faceitservice.exe",             // FACEIT AC background service
        L"sguardsvc64.exe",               // Tencent ACE background service
        L"ace-tray.exe",                  // Tencent ACE notification tray
        L"ngm.exe",                       // Nexon Game Manager persistent background helper
        L"zksvc.exe",                     // Krafton/PUBG Zakynthos background service
        L"ucsvc.exe",                     // Krafton/PUBG Uncheater background service
    };
    for (const wchar_t* name : kIdleBackgroundServices) {
        if (procNameLower == name) return true;
    }
    return false;
}

bool IsActiveAntiCheatRuntimeProcessName(const std::wstring& procNameLower) {
    if (procNameLower.empty()) return false;
    if (IsIdleBackgroundAntiCheatProcessName(procNameLower)) {
        return false;
    }
    // Active Vanguard-protected Riot games (must still immediately unhook WH_KEYBOARD_LL while playing!)
    if (procNameLower == L"league of legends.exe") {
        return true;
    }
    return IsAntiCheatProcessName(procNameLower);
}

bool IsGameOrAntiCheatProcess(const std::wstring& procNameLower, const std::wstring& fullExePath) {
    if (IsAntiCheatProcessName(procNameLower) || procNameLower == L"league of legends.exe") {
        return true;
    }
    if (!fullExePath.empty() && IsAntiCheatProtectedImagePath(fullExePath)) {
        return true;
    }

    // Unreal Engine / common shipping game binary suffixes
    if (EndsWithW(procNameLower, L"-win64-shipping.exe") ||
        EndsWithW(procNameLower, L"-win32-shipping.exe") ||
        EndsWithW(procNameLower, L"-win64-test.exe") ||
        EndsWithW(procNameLower, L"gamelauncher.exe")) {
        return true;
    }

    if (!fullExePath.empty()) {
        std::wstring pathLower = ToLowerW(fullExePath);
        for (wchar_t& ch : pathLower) {
            if (ch == L'/') ch = L'\\';
        }
        static const wchar_t* kGameDirMarkers[] = {
            L"\\steamapps\\common\\",
            L"\\riot games\\",
            L"\\epic games\\",
            L"\\ubisoft game launcher\\games\\",
            L"\\ea games\\",
            L"\\xboxgames\\",
            L"\\nexon\\",
            L"\\krafton\\",
            L"\\pearlabyss\\",
            L"\\smilegate\\",
            L"\\ncsoft\\",
            L"\\hoyoverse\\",
            L"\\mihoyo\\",
            L"\\kuro games\\",
        };
        for (const wchar_t* marker : kGameDirMarkers) {
            if (pathLower.find(marker) != std::wstring::npos) {
                return true;
            }
        }
    }
    return false;
}

bool IsAnyActiveAntiCheatOrGameRunning(std::wstring* outMatchedProc) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;

    // Cache (pid -> { nameLower, isAcProtectedPath }) across periodic sweeps so we avoid
    // calling OpenProcess + QueryFullProcessImageNameW on all 100+ long-lived OS/desktop
    // processes on every single check — only newly spawned PIDs are probed!
    struct CachedProcPathCheck {
        std::wstring nameLower;
        bool         isProtectedPath = false;
    };
    static std::mutex s_acPathCacheMutex;
    static std::unordered_map<DWORD, CachedProcPathCheck> s_acPathCache;

    std::unordered_set<DWORD> alivePids;
    alivePids.reserve(256u);

    bool found = false;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            const DWORD pid = pe.th32ProcessID;
            if (pid <= 4) continue;
            alivePids.insert(pid);
            const std::wstring nameLower = ToLowerW(pe.szExeFile);
            // Skip idle persistent boot services & tray icons BEFORE path-marker checks so
            // paths like "\Riot Vanguard\vgc.exe" or "\AntiCheatExpert\ace-tray.exe" never
            // permanently kill WH_KEYBOARD_LL when no game is actually running!
            if (IsIdleBackgroundAntiCheatProcessName(nameLower)) {
                continue;
            }
            if (IsActiveAntiCheatRuntimeProcessName(nameLower)) {
                if (outMatchedProc) *outMatchedProc = nameLower;
                found = true;
                break;
            }
            if (EndsWithW(nameLower, L"-win64-shipping.exe") ||
                EndsWithW(nameLower, L"-win32-shipping.exe")) {
                if (outMatchedProc) *outMatchedProc = nameLower;
                found = true;
                break;
            }
            // Check foreground-capable game processes inside protected game directories
            // only if they are in an interactive user session, reusing cached results for known PIDs.
            bool haveCached = false;
            bool cachedHit  = false;
            {
                std::lock_guard<std::mutex> lock(s_acPathCacheMutex);
                auto it = s_acPathCache.find(pid);
                if (it != s_acPathCache.end() && it->second.nameLower == nameLower) {
                    haveCached = true;
                    cachedHit  = it->second.isProtectedPath;
                }
            }
            if (haveCached) {
                if (cachedHit) {
                    if (outMatchedProc) *outMatchedProc = nameLower;
                    found = true;
                    break;
                }
                continue;
            }

            bool isProtected = false;
            DWORD sess = 0;
            if (ProcessIdToSessionId(pid, &sess) && sess != 0) {
                std::wstring fullPath;
                if (GetProcessFullImagePath(pid, fullPath)) {
                    isProtected = IsAntiCheatProtectedImagePath(fullPath);
                }
            }
            {
                std::lock_guard<std::mutex> lock(s_acPathCacheMutex);
                if (s_acPathCache.size() > 1024u) {
                    s_acPathCache.clear();
                }
                s_acPathCache[pid] = CachedProcPathCheck{ nameLower, isProtected };
            }
            if (isProtected) {
                if (outMatchedProc) *outMatchedProc = nameLower;
                found = true;
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);

    // Prune exited PIDs cleanly when the full snapshot ran to completion
    if (!found && !alivePids.empty()) {
        std::lock_guard<std::mutex> lock(s_acPathCacheMutex);
        for (auto it = s_acPathCache.begin(); it != s_acPathCache.end(); ) {
            if (alivePids.find(it->first) == alivePids.end()) {
                it = s_acPathCache.erase(it);
            } else {
                ++it;
            }
        }
    }
    return found;
}

static bool EqualsIgnoreCaseW(std::wstring_view a, const wchar_t* b) noexcept {
    if (!b) return false;
    const size_t bLen = wcslen(b);
    if (a.size() != bLen) return false;
    for (size_t i = 0; i < bLen; ++i) {
        if (std::towlower(a[i]) != std::towlower(b[i])) return false;
    }
    return true;
}

bool IsConsoleOrTerminalFocus(
    std::wstring_view fgClass,
    std::wstring_view fgProcLower,
    std::wstring_view elemClass) noexcept
{
    if (EqualsIgnoreCaseW(fgClass, L"ConsoleWindowClass") ||
        EqualsIgnoreCaseW(fgClass, L"CASCADIA_HOSTING_WINDOW_CLASS") ||
        EqualsIgnoreCaseW(elemClass, L"TermControl")) {
        return true;
    }
    static constexpr const wchar_t* kTerminalProcs[] = {
        L"conhost.exe",
        L"openconsole.exe",
        L"windowsterminal.exe",
        L"wt.exe",
        L"mintty.exe",
        L"alacritty.exe",
        L"wezterm-gui.exe",
        L"kitty.exe",
        L"hyper.exe",
        L"tabby.exe",
    };
    for (const wchar_t* proc : kTerminalProcs) {
        if (EqualsIgnoreCaseW(fgProcLower, proc)) return true;
    }
    return false;
}

std::wstring_view TrimConsoleTrailingPadding(std::wstring_view lineView, size_t caretOffset) noexcept {
    const size_t floorLen = std::min(caretOffset, lineView.size());
    size_t end = lineView.size();
    while (end > floorLen && (lineView[end - 1u] == L' ' || lineView[end - 1u] == L'\0')) {
        --end;
    }
    return lineView.substr(0, end);
}

bool IsScintillaWindowClassName(std::wstring_view cls) noexcept {
    return EqualsIgnoreCaseW(cls, L"Scintilla");
}

size_t ComputeEncodedSubwordByteTarget(
    std::string_view encodedWindow,
    size_t caretByteInWindow,
    UINT codePage,
    bool moveRight) noexcept
{
    const size_t winLen = encodedWindow.size();
    if (winLen == 0u) return 0u;
    const size_t caretByte = std::min(caretByteInWindow, winLen);
    const UINT cp = (codePage == 0u) ? CP_ACP : codePage;

    auto decodePart = [cp](const char* data, size_t len) -> std::wstring {
        if (!data || len == 0u) return {};
        const int needed = MultiByteToWideChar(cp, 0, data, static_cast<int>(len), nullptr, 0);
        if (needed <= 0) return {};
        std::wstring out(static_cast<size_t>(needed), L'\0');
        MultiByteToWideChar(cp, 0, data, static_cast<int>(len), out.data(), needed);
        return out;
    };

    const std::wstring wPre  = decodePart(encodedWindow.data(), caretByte);
    const std::wstring wPost = decodePart(encodedWindow.data() + caretByte, winLen - caretByte);
    const std::wstring wFull = wPre + wPost;
    const size_t caretUtf16  = wPre.size();
    const size_t targetUtf16 = ComputeSubwordBoundary(wFull, caretUtf16, moveRight);
    if (targetUtf16 == caretUtf16) {
        return caretByte;
    }

    auto measureUtf16Bytes = [cp](const wchar_t* data, size_t count) -> size_t {
        if (!data || count == 0u) return 0u;
        const int bytes = WideCharToMultiByte(cp, 0, data, static_cast<int>(count), nullptr, 0, nullptr, nullptr);
        return (bytes > 0) ? static_cast<size_t>(bytes) : 0u;
    };

    if (targetUtf16 > caretUtf16) {
        const size_t deltaBytes = measureUtf16Bytes(wFull.data() + caretUtf16, targetUtf16 - caretUtf16);
        return std::min(winLen, caretByte + deltaBytes);
    }
    const size_t deltaBytes = measureUtf16Bytes(wFull.data() + targetUtf16, caretUtf16 - targetUtf16);
    return (deltaBytes <= caretByte) ? (caretByte - deltaBytes) : 0u;
}

} // namespace saeot
