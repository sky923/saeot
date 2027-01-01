#include "saeot_font_sub.h"
#include "saeot_config.h"
#include "saeot_safety.h"
#include "saeot_symbols_font.h"

#include <dwrite_1.h>
#include <algorithm>
#include <atomic>
#include <cwctype>
#include <memory>
#include <mutex>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace saeot {

namespace {

std::wstring ToLowerW(std::wstring s) {
    for (wchar_t& c : s) {
        c = static_cast<wchar_t>(std::towlower(c));
    }
    return s;
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), len, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

std::wstring EscapeIniValue(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size());
    for (wchar_t c : s) {
        if (c == L'\r' || c == L'\n') continue;
        out.push_back(c);
    }
    return TrimFontName(out);
}

// Well-known bilingual Windows/CJK font aliases so specifying e.g. "굴림" also matches "Gulim"
// and specifying "맑은 고딕" also matches "Malgun Gothic" across GDI & DirectWrite!
struct FontAliasGroup {
    const wchar_t* a;
    const wchar_t* b;
};

static constexpr FontAliasGroup kBilingualFontAliases[] = {
    { L"맑은 고딕",        L"Malgun Gothic" },
    { L"굴림",             L"Gulim" },
    { L"굴림체",           L"GulimChe" },
    { L"돋움",             L"Dotum" },
    { L"돋움체",           L"DotumChe" },
    { L"바탕",             L"Batang" },
    { L"바탕체",           L"BatangChe" },
    { L"궁서",             L"Gungsuh" },
    { L"궁서체",           L"GungsuhChe" },
    { L"나눔고딕",         L"NanumGothic" },
    { L"나눔명조",         L"NanumMyeongjo" },
    { L"나눔바른고딕",     L"NanumBarunGothic" },
    { L"나눔스퀘어",       L"NanumSquare" },
    { L"나눔고딕코딩",     L"NanumGothicCoding" },
    { L"프리텐다드",       L"Pretendard" },
    { L"메이리오",         L"Meiryo" },
    { L"メイリオ",         L"Meiryo" },
    { L"游ゴシック",       L"Yu Gothic" },
    { L"游明朝",           L"Yu Mincho" },
    { L"ＭＳ ゴシック",    L"MS Gothic" },
    { L"ＭＳ Ｐゴシック",  L"MS PGothic" },
    { L"ＭＳ 明朝",        L"MS Mincho" },
    { L"ＭＳ Ｐ明朝",      L"MS PMincho" },
    { L"微软雅黑",         L"Microsoft YaHei" },
    { L"微軟正黑體",       L"Microsoft JhengHei" },
    { L"宋体",             L"SimSun" },
    { L"新宋体",           L"NSimSun" },
    { L"黑体",             L"SimHei" },
    { L"細明體",           L"MingLiU" },
    { L"新細明體",         L"PMingLiU" },
    { L"애플산돌고딕네오", L"Apple SD Gothic Neo" },
    { L"애플명조",         L"AppleMyungjo" },
};

void CollectAliasesForLower(const std::wstring& lower, std::vector<std::wstring>& outAliases) {
    outAliases.push_back(lower);
    for (const auto& pair : kBilingualFontAliases) {
        std::wstring la = ToLowerW(pair.a);
        std::wstring lb = ToLowerW(pair.b);
        if (lower == la) {
            outAliases.push_back(std::move(lb));
        } else if (lower == lb) {
            outAliases.push_back(std::move(la));
        }
    }
}

// ============================================================================
// Unicode Writing-System Region Taxonomy & Probe Tables
// ============================================================================
struct UnicodeRegionMeta {
    FontUnicodeRegion region;
    const wchar_t*    iniKey;
    const wchar_t*    cliKey;
    const char*       i18nKey;
    const wchar_t*    sampleText;
    const uint32_t*   probes;
    size_t            probeCount;
    size_t            minHits;
};

static constexpr uint32_t kProbeLatinBasic[] = {
    'A','B','C','E','G','H','M','N','Q','R','W',
    'a','b','c','e','g','h','m','n','q','r','w',
    '0','1','2','3','4','5','6','7','8','9'
};
static constexpr uint32_t kProbeLatinExtended[] = {
    0x00C0, 0x00C9, 0x00DC, 0x00D1, 0x00DF, 0x00C7, 0x00D8,
    0x00E0, 0x00E9, 0x00FC, 0x00F1, 0x00E7, 0x00F8,
    0x00C6, 0x00E6, 0x0152, 0x0153, 0x0141, 0x0142, 0x0160, 0x0161, 0x017D, 0x017E
};
static constexpr uint32_t kProbeVietnamese[] = {
    0x0102, 0x0103, 0x0110, 0x0111, 0x01A0, 0x01A1, 0x01AF, 0x01B0,
    0x1EA0, 0x1EA1, 0x1EA4, 0x1EA5, 0x1EC6, 0x1EC7, 0x1ECC, 0x1ECD,
    0x1ED0, 0x1ED1, 0x1ED8, 0x1ED9, 0x1EDA, 0x1EDB, 0x1EE4, 0x1EE5,
    0x1EE8, 0x1EE9, 0x1EF2, 0x1EF3
};
static constexpr uint32_t kProbeGreek[] = {
    0x0391, 0x0392, 0x0393, 0x0394, 0x0395, 0x0398, 0x039B, 0x03A0, 0x03A3, 0x03A6, 0x03A8, 0x03A9,
    0x03B1, 0x03B2, 0x03B3, 0x03B4, 0x03B5, 0x03B8, 0x03BB, 0x03BC, 0x03C0, 0x03C3, 0x03C6, 0x03C8, 0x03C9
};
static constexpr uint32_t kProbeCyrillic[] = {
    0x0410, 0x0411, 0x0412, 0x0413, 0x0414, 0x0415, 0x0416, 0x0417, 0x0418, 0x0419,
    0x041A, 0x041C, 0x041F, 0x0424, 0x042F,
    0x0430, 0x0431, 0x0432, 0x0433, 0x0434, 0x0435, 0x0436, 0x0437, 0x0438, 0x0439,
    0x043A, 0x043C, 0x043F, 0x0444, 0x044F
};
static constexpr uint32_t kProbeHebrew[] = {
    0x05D0, 0x05D1, 0x05D2, 0x05D3, 0x05D4, 0x05D5, 0x05D6, 0x05D7, 0x05D8, 0x05D9, 0x05DB,
    0x05DC, 0x05DE, 0x05E0, 0x05E1, 0x05E2, 0x05E4, 0x05E6, 0x05E7, 0x05E8, 0x05E9, 0x05EA
};
static constexpr uint32_t kProbeArabic[] = {
    0x0627, 0x0628, 0x062A, 0x062B, 0x062C, 0x062D, 0x062E, 0x062F, 0x0630, 0x0631,
    0x0632, 0x0633, 0x0634, 0x0635, 0x0636, 0x0637, 0x0638, 0x0639, 0x063A, 0x0641,
    0x0642, 0x0643, 0x0644, 0x0645, 0x0646, 0x0647, 0x0648, 0x064A
};
static constexpr uint32_t kProbeThai[] = {
    0x0E01, 0x0E02, 0x0E04, 0x0E07, 0x0E08, 0x0E0A, 0x0E0B, 0x0E14, 0x0E15, 0x0E16,
    0x0E17, 0x0E19, 0x0E1A, 0x0E1B, 0x0E1C, 0x0E1E, 0x0E1F, 0x0E21, 0x0E22, 0x0E23,
    0x0E25, 0x0E27, 0x0E2A, 0x0E2B, 0x0E2D, 0x0E2E, 0x0E30, 0x0E32, 0x0E40, 0x0E41
};
static constexpr uint32_t kProbeDevanagari[] = {
    0x0905, 0x0906, 0x0907, 0x0908, 0x0909, 0x090A, 0x090F, 0x0915, 0x0916, 0x0917,
    0x0918, 0x091A, 0x091C, 0x091F, 0x0921, 0x0924, 0x0925, 0x0926, 0x0928, 0x092A,
    0x092C, 0x092E, 0x092F, 0x0930, 0x0932, 0x0935, 0x0936, 0x0938, 0x0939
};
static constexpr uint32_t kProbeHangul[] = {
    0xAC00, 0xB098, 0xB2E4, 0xB77C, 0xB9C8, 0xBC14, 0xC0AC, 0xC544, 0xC790, 0xCC28,
    0xCE74, 0xD0C0, 0xD30C, 0xD558, 0xD55C, 0xAE00, 0xB300, 0xBBFC, 0xAD6D, 0xC11C,
    0xC6B8, 0xC815, 0xBCF4, 0xC2DC, 0xC2A4, 0xD15C
};
static constexpr uint32_t kProbeJapaneseKana[] = {
    0x3042, 0x3044, 0x3046, 0x3048, 0x304A, 0x304B, 0x304D, 0x304F, 0x3051, 0x3053,
    0x3055, 0x3057, 0x3059, 0x305B, 0x305D,
    0x30A2, 0x30A4, 0x30A6, 0x30A8, 0x30AA, 0x30AB, 0x30AD, 0x30AF, 0x30B1, 0x30B3,
    0x30B5, 0x30B7, 0x30B9, 0x30BB, 0x30BD
};
// Strictly Japanese Shinjitai / Kokuji (absent from Korean-only & SC-only fonts, present in JP fonts)
static constexpr uint32_t kProbeCjkKanjiJp[] = {
    0x8FBC, 0x50CD, 0x99C5, 0x685C, 0x5E83, 0x8AAD, 0x58F2, 0x6255,
    0x5186, 0x697D, 0x89B3, 0x6C17, 0x9A13, 0x5263, 0x58F0, 0x9244
};
// Strictly Simplified Chinese Hanzi (absent from KR & JP fonts, present in SC fonts)
static constexpr uint32_t kProbeCjkHanziSc[] = {
    0x8FD9, 0x8BF4, 0x4E3A, 0x4EEC, 0x56FD, 0x53D1, 0x65F6, 0x6B22,
    0x4F53, 0x4E66, 0x957F, 0x95E8, 0x95EE, 0x7535, 0x8F66, 0x9A6C
};
// Traditional Chinese & Korean Hanja
static constexpr uint32_t kProbeCjkHanjaTc[] = {
    0x570B, 0x5B78, 0x6F22, 0x8A9E, 0x9AD4, 0x9F8D, 0x66F8, 0x9577,
    0x9580, 0x554F, 0x96FB, 0x8ECA, 0x99AC, 0x98A8, 0x96F2, 0x5C71
};
static constexpr uint32_t kProbeSymbolsPunct[] = {
    0x2014, 0x2013, 0x2026, 0x2022, 0x00B7, 0x00B1, 0x00D7, 0x00F7,
    0x00B0, 0x00A9, 0x00AE, 0x2122, 0x00A7, 0x00B6, 0x20AC, 0x00A3,
    0x00A5, 0x2190, 0x2192, 0x2191, 0x2193
};

static constexpr UnicodeRegionMeta kUnicodeRegionMetas[kFontUnicodeRegionCount] = {
    { FontUnicodeRegion::LatinBasic,    L"LatinBasic",    L"latin",      "gui.fontsub.region.latin_basic",    L"AaBb 123",                kProbeLatinBasic,    std::size(kProbeLatinBasic),    29 },
    { FontUnicodeRegion::LatinExtended, L"LatinExtended", L"latin-ext",  "gui.fontsub.region.latin_ext",      L"\x00C0\x00C9\x00DC\x00D1\x00DF\x00E7\x00F8\x0142", kProbeLatinExtended, std::size(kProbeLatinExtended), 18 },
    { FontUnicodeRegion::Vietnamese,    L"Vietnamese",    L"vietnamese", "gui.fontsub.region.vietnamese",     L"\x0102\x0110\x01A0\x01AF\x1EC7\x1ED9",             kProbeVietnamese,    std::size(kProbeVietnamese),    22 },
    { FontUnicodeRegion::Greek,         L"Greek",         L"greek",      "gui.fontsub.region.greek",          L"\x0391\x0392\x0393\x0394\x03B1\x03B2\x03A9",       kProbeGreek,         std::size(kProbeGreek),         20 },
    { FontUnicodeRegion::Cyrillic,      L"Cyrillic",      L"cyrillic",   "gui.fontsub.region.cyrillic",       L"\x0410\x0411\x0412\x0413\x0414\x044F",             kProbeCyrillic,      std::size(kProbeCyrillic),      24 },
    { FontUnicodeRegion::Hebrew,        L"Hebrew",        L"hebrew",     "gui.fontsub.region.hebrew",         L"\x05D0\x05D1\x05D2\x05D3\x05D4",                   kProbeHebrew,        std::size(kProbeHebrew),        18 },
    { FontUnicodeRegion::Arabic,        L"Arabic",        L"arabic",     "gui.fontsub.region.arabic",         L"\x0627\x0628\x062A\x062C\x062D",                   kProbeArabic,        std::size(kProbeArabic),        22 },
    { FontUnicodeRegion::Thai,          L"Thai",          L"thai",       "gui.fontsub.region.thai",           L"\x0E01\x0E02\x0E04\x0E07\x0E08",                   kProbeThai,          std::size(kProbeThai),          24 },
    { FontUnicodeRegion::Devanagari,    L"Devanagari",    L"devanagari", "gui.fontsub.region.devanagari",     L"\x0905\x0906\x0915\x0916\x0917",                   kProbeDevanagari,    std::size(kProbeDevanagari),    23 },
    { FontUnicodeRegion::Hangul,        L"Hangul",        L"hangul",     "gui.fontsub.region.hangul",         L"\xAC00\xB098\xB2E4 \xD55C\xAE00",                  kProbeHangul,        std::size(kProbeHangul),        22 },
    { FontUnicodeRegion::JapaneseKana,  L"JapaneseKana",  L"kana",       "gui.fontsub.region.jp_kana",        L"\x3042\x3044\x3046 \x30A2\x30A4\x30A6",            kProbeJapaneseKana,  std::size(kProbeJapaneseKana),  26 },
    { FontUnicodeRegion::CjkKanjiJp,    L"CjkKanjiJp",    L"kanji-jp",   "gui.fontsub.region.cjk_jp",         L"\x8FBC\x50CD\x99C5\x685C\x5E83\x8AAD",             kProbeCjkKanjiJp,    std::size(kProbeCjkKanjiJp),    12 },
    { FontUnicodeRegion::CjkHanziSc,    L"CjkHanziSc",    L"hanzi-sc",   "gui.fontsub.region.cjk_sc",         L"\x8FD9\x8BF4\x4E3A\x4EEC\x56FD\x53D1",             kProbeCjkHanziSc,    std::size(kProbeCjkHanziSc),    12 },
    { FontUnicodeRegion::CjkHanjaTc,    L"CjkHanjaTc",    L"hanja-tc",   "gui.fontsub.region.cjk_tc",         L"\x570B\x5B78\x6F22\x8A9E\x9AD4\x9F8D",             kProbeCjkHanjaTc,    std::size(kProbeCjkHanjaTc),    12 },
    { FontUnicodeRegion::SymbolsPunct,  L"SymbolsPunct",  L"symbols",    "gui.fontsub.region.symbols",        L"\x2014\x2026\x2022\x2192\x00B1\x00D7\x20AC",       kProbeSymbolsPunct,  std::size(kProbeSymbolsPunct),  15 },
};

// Strictly JP-only Shinjitai & Kokuji (sorted ascending for binary_search)
static constexpr uint32_t kJpOnlyKanjiSorted[] = {
    0x4E21, // 両
    0x4E26, // 並
    0x4E57, // 乗
    0x4ECF, // 仏
    0x4EEE, // 仮
    0x4F1D, // 伝
    0x4F75, // 併
    0x4FA1, // 価
    0x5024, // 値
    0x50CD, // 働 (Kokuji)
    0x5186, // 円
    0x5263, // 剣
    0x5302, // 匂 (Kokuji)
    0x5358, // 単
    0x54B2, // 咲
    0x56E3, // 団
    0x56F3, // 図
    0x585A, // 塚
    0x58F0, // 声
    0x58F2, // 売
    0x5909, // 変
    0x5BFE, // 対
    0x5C02, // 専
    0x5C4A, // 届
    0x5CE0, // 峠 (Kokuji)
    0x5E2F, // 帯
    0x5E81, // 庁
    0x5E83, // 広
    0x5EC3, // 廃
    0x5F01, // 弁
    0x5FB3, // 徳
    0x60A9, // 悩
    0x6226, // 戦
    0x623B, // 戻
    0x6255, // 払
    0x629C, // 抜
    0x629E, // 択
    0x62DD, // 拝
    0x633F, // 挿
    0x635C, // 捜
    0x63FA, // 揺
    0x67A0, // 枠 (Kokuji)
    0x685C, // 桜
    0x697D, // 楽
    0x69D8, // 様
    0x6B8B, // 残
    0x6BCE, // 毎
    0x6C17, // 気
    0x6CA2, // 沢
    0x6D5C, // 浜
    0x6D99, // 涙
    0x6E7E, // 湾
    0x6E80, // 満
    0x6EDE, // 滞
    0x6EDD, // 滝
    0x702C, // 瀬
    0x713C, // 焼
    0x731F, // 猟
    0x7551, // 畑 (Kokuji)
    0x770C, // 県
    0x7985, // 禅
    0x7C8B, // 粋
    0x7D75, // 絵
    0x7DCF, // 総
    0x7DD1, // 緑
    0x7DF4, // 練
    0x7E4A, // 繊
    0x8074, // 聴
    0x8133, // 脳
    0x81D3, // 臓
    0x8217, // 舗
    0x8535, // 蔵
    0x85AC, // 薬
    0x89A7, // 覧
    0x89B3, // 観
    0x8A33, // 訳
    0x8AAD, // 読
    0x8B21, // 謡
    0x8C4A, // 豊
    0x8EE2, // 転
    0x8FBA, // 辺
    0x8FBB, // 辻 (Kokuji)
    0x8FBC, // 込 (Kokuji)
    0x9013, // 逓
    0x9045, // 遅
    0x9154, // 酔
    0x9244, // 鉄
    0x9332, // 録
    0x93AE, // 鎮
    0x95D8, // 闘
    0x96A3, // 隣
    0x96D1, // 雑
    0x983C, // 頼
    0x99C5, // 駅
    0x9A12, // 騒
    0x9A13, // 験
    0x9AEA, // 髪
    0x9ED9, // 黙
    0x9F62, // 齢
};

// Standalone Simplified-Chinese-only Hanzi outside the 12 contiguous simplified radical blocks (sorted ascending)
static constexpr uint32_t kScOnlyHanziSorted[] = {
    0x4E1C, // 东
    0x4E24, // 两
    0x4E2A, // 个
    0x4E3A, // 为
    0x4E49, // 义
    0x4E60, // 习
    0x4E61, // 乡
    0x4E66, // 书
    0x4E70, // 买
    0x4E8F, // 亏
    0x4E9A, // 亚
    0x4EA7, // 产
    0x4EB2, // 亲
    0x4EBF, // 亿
    0x4EC5, // 仅
    0x4ECE, // 从
    0x4ED3, // 仓
    0x4EEA, // 仪
    0x4EEC, // 们
    0x4F17, // 众
    0x4F18, // 优
    0x4F1A, // 会
    0x4F1F, // 伟
    0x4F20, // 传
    0x4F24, // 伤
    0x4F26, // 伦
    0x4F2A, // 伪
    0x4F53, // 体
    0x4FA3, // 侣
    0x4FA6, // 侦
    0x4FA7, // 侧
    0x4FA8, // 侨
    0x4FE9, // 俩
    0x4FED, // 俭
    0x503A, // 债
    0x50A8, // 储
    0x5170, // 兰
    0x5173, // 关
    0x5174, // 兴
    0x517B, // 养
    0x519C, // 农
    0x51AF, // 冯
    0x51C0, // 净
    0x51E0, // 几
    0x51E4, // 凤
    0x51ED, // 凭
    0x51EF, // 凯
    0x51FB, // 击
    0x5212, // 划
    0x5218, // 刘
    0x5219, // 则
    0x521A, // 刚
    0x521B, // 创
    0x5220, // 删
    0x5251, // 剑
    0x5267, // 剧
    0x529D, // 劝
    0x529E, // 办
    0x52A8, // 动
    0x534E, // 华
    0x534F, // 协
    0x5355, // 单
    0x5356, // 卖
    0x5362, // 卢
    0x536B, // 卫
    0x5382, // 厂
    0x5385, // 厅
    0x5386, // 历
    0x5389, // 厉
    0x538B, // 压
    0x538C, // 厌
    0x53BF, // 县
    0x53D1, // 发
    0x53D8, // 变
    0x53E0, // 叠
    0x542C, // 听
    0x542F, // 启
    0x5458, // 员
    0x54CD, // 响
    0x56FD, // 国
    0x56FE, // 图
    0x5706, // 圆
    0x573A, // 场
    0x574F, // 坏
    0x5757, // 块
    0x575A, // 坚
    0x5904, // 处
    0x5907, // 备
    0x590D, // 复
    0x5934, // 头
    0x593A, // 夺
    0x5956, // 奖
    0x5986, // 妆
    0x5987, // 妇
    0x5988, // 妈
    0x5B9E, // 实
    0x5BA1, // 审
    0x5BF9, // 对
    0x5BFC, // 导
    0x5C14, // 尔
    0x5C18, // 尘
    0x5C42, // 层
    0x5C81, // 岁
    0x5C9B, // 岛
    0x5E01, // 币
    0x5E08, // 师
    0x5E10, // 帐
    0x5E26, // 带
    0x5E2E, // 帮
    0x5E7F, // 广
    0x5E86, // 庆
    0x5E93, // 库
    0x5E94, // 应
    0x5F00, // 开
    0x5F02, // 异
    0x5F20, // 张
    0x5F55, // 录
    0x5FC6, // 忆
    0x5FE7, // 忧
    0x6000, // 怀
    0x6001, // 态
    0x603B, // 总
    0x6218, // 战
    0x6269, // 扩
    0x626B, // 扫
    0x626C, // 扬
    0x6270, // 扰
    0x62A4, // 护
    0x62A5, // 报
    0x6362, // 换
    0x636E, // 据
    0x65F6, // 时
    0x673A, // 机
    0x6743, // 权
    0x6761, // 条
    0x6784, // 构
    0x6807, // 标
    0x6811, // 树
    0x6837, // 样
    0x6B22, // 欢
    0x6C49, // 汉
    0x6C61, // 污
    0x6C9F, // 沟
    0x6D4E, // 济
    0x70B9, // 点
    0x70ED, // 热
    0x7231, // 爱
    0x7237, // 爷
    0x727A, // 牺
    0x73B0, // 现
    0x7535, // 电
    0x7545, // 畅
    0x76D8, // 盘
    0x786E, // 确
    0x79BB, // 离
    0x79CD, // 种
    0x79EF, // 积
    0x79F0, // 称
    0x7A77, // 穷
    0x7ADE, // 竞
    0x7B14, // 笔
    0x7B80, // 简
    0x7C7B, // 类
    0x7F51, // 网
    0x8054, // 联
    0x80DC, // 胜
    0x8111, // 脑
    0x827A, // 艺
    0x8282, // 节
    0x8303, // 范
    0x836F, // 药
    0x83B7, // 获
    0x8425, // 营
    0x84DD, // 蓝
    0x867D, // 虽
    0x8865, // 补
    0x88C5, // 装
    0x89C1, // 见
    0x89C2, // 观
    0x89C4, // 规
    0x89C6, // 视
    0x89C8, // 览
    0x89C9, // 觉
    0x8FB9, // 边
    0x8FBE, // 达
    0x8FC1, // 迁
    0x8FC7, // 过
    0x8FC8, // 迈
    0x8FD0, // 运
    0x8FD8, // 还
    0x8FD9, // 这
    0x8FDB, // 进
    0x8FDC, // 远
    0x8FDD, // 违
    0x8FDE, // 连
    0x8FDF, // 迟
    0x9002, // 适
    0x9009, // 选
    0x900A, // 逊
    0x9012, // 递
    0x903B, // 逻
    0x9057, // 遗
    0x90AE, // 邮
    0x90BB, // 邻
    0x90D1, // 郑
    0x961F, // 队
    0x9633, // 阳
    0x9634, // 阴
    0x9635, // 阵
    0x9636, // 阶
    0x9645, // 际
    0x9646, // 陆
    0x9648, // 陈
    0x9655, // 陕
    0x9669, // 险
    0x968F, // 随
    0x9690, // 隐
    0x96BE, // 难
    0x97E6, // 韦
    0x97E9, // 韩
    0x98CE, // 风
    0x98D8, // 飘
    0x98DE, // 飞
    0x9F50, // 齐
    0x9F7F, // 齿
    0x9F99, // 龙
    0x9F9F, // 龟
};

bool IsJpSpecificKanjiCp(uint32_t cp) noexcept {
    return std::binary_search(std::begin(kJpOnlyKanjiSorted), std::end(kJpOnlyKanjiSorted), cp);
}

bool IsScSpecificHanziCp(uint32_t cp) noexcept {
    // 11 contiguous Unicode simplified-Chinese radical blocks (纟, 讠, 贝, 车, 钅, 门, 页, 饣, 马, 鱼, 鸟)
    if ((cp >= 0x7EA0u && cp <= 0x7F35u) ||
        (cp >= 0x8BA0u && cp <= 0x8C36u) ||
        (cp >= 0x8D1Du && cp <= 0x8D63u) ||
        (cp >= 0x8F66u && cp <= 0x8F9Bu) ||
        (cp >= 0x9485u && cp <= 0x9577u) ||
        (cp >= 0x95E8u && cp <= 0x961Au) ||
        (cp >= 0x9875u && cp <= 0x98A7u) ||
        (cp >= 0x9963u && cp <= 0x9995u) ||
        (cp >= 0x9A6Cu && cp <= 0x9AA7u) ||
        (cp >= 0x9C7Cu && cp <= 0x9CC7u) ||
        (cp >= 0x9E1Fu && cp <= 0x9E73u) ||
        cp == 0x957Fu) {
        return true;
    }
    return std::binary_search(std::begin(kScOnlyHanziSorted), std::end(kScOnlyHanziSorted), cp);
}

FontUnicodeRegionMask ComputeDWriteFontRegionMask(IDWriteFont* font) {
    if (!font) return 0u;
    FontUnicodeRegionMask mask = 0u;
    for (size_t i = 0; i < kFontUnicodeRegionCount; ++i) {
        const auto& meta = kUnicodeRegionMetas[i];
        size_t hits = 0;
        const size_t maxMisses = meta.probeCount - meta.minHits;
        size_t misses = 0;
        for (size_t j = 0; j < meta.probeCount; ++j) {
            BOOL exists = FALSE;
            if (SUCCEEDED(font->HasCharacter(meta.probes[j], &exists)) && exists) {
                ++hits;
                if (hits >= meta.minHits) {
                    mask |= FontRegionBit(meta.region);
                    break;
                }
            } else {
                ++misses;
                if (misses > maxMisses) break;
            }
        }
    }
    return mask;
}

FontUnicodeRegionMask ComputeGdiFontRegionMask(HDC hdc, const std::wstring& faceName) {
    if (!hdc || faceName.empty()) return 0u;
    LOGFONTW lf{};
    lf.lfHeight  = -16;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfOutPrecision = OUT_TT_PRECIS;
    wcsncpy_s(lf.lfFaceName, faceName.c_str(), _TRUNCATE);
    HFONT hf = CreateFontIndirectW(&lf);
    if (!hf) return 0u;

    HGDIOBJ old = SelectObject(hdc, hf);
    wchar_t actual[LF_FACESIZE]{};
    FontUnicodeRegionMask mask = 0u;
    if (GetTextFaceW(hdc, LF_FACESIZE, actual) > 0 && AreSameFontFamilyByAlias(actual, faceName)) {
        for (size_t i = 0; i < kFontUnicodeRegionCount; ++i) {
            const auto& meta = kUnicodeRegionMetas[i];
            wchar_t buf[32]{};
            WORD gids[32]{};
            const size_t n = std::min<size_t>(meta.probeCount, 32u);
            for (size_t j = 0; j < n; ++j) buf[j] = static_cast<wchar_t>(meta.probes[j]);
            if (GetGlyphIndicesW(hdc, buf, static_cast<int>(n), gids, GGI_MARK_NONEXISTING_GLYPHS) != GDI_ERROR) {
                size_t hits = 0;
                for (size_t j = 0; j < n; ++j) {
                    if (gids[j] != 0xFFFFu && gids[j] != 0u) ++hits;
                }
                if (hits >= meta.minHits) {
                    mask |= FontRegionBit(meta.region);
                }
            }
        }
    }
    SelectObject(hdc, old);
    DeleteObject(hf);
    return mask;
}

// Infers canonical Unicode coverage for well-known UNINSTALLED source fonts (e.g. Meiryo, Hiragino,
// PingFang SC/TC, Apple SD Gothic Neo, Helvetica, SF Pro) so ComputeRuleMissingRegions still works
// accurately even when the user specifies an uninstalled macOS/CJK font in a source font group!
FontUnicodeRegionMask InferKnownUninstalledFontUnicodeRegions(const std::wstring& fontName) {
    std::wstring low = ToLowerW(TrimFontName(fontName));
    if (low.empty()) return 0u;

    const FontUnicodeRegionMask baseLatin =
        FontRegionBit(FontUnicodeRegion::LatinBasic) |
        FontRegionBit(FontUnicodeRegion::LatinExtended) |
        FontRegionBit(FontUnicodeRegion::SymbolsPunct);
    const FontUnicodeRegionMask euroBase =
        baseLatin |
        FontRegionBit(FontUnicodeRegion::Greek) |
        FontRegionBit(FontUnicodeRegion::Cyrillic);

    // Japanese fonts
    static constexpr const wchar_t* kJpSub[] = {
        L"meiryo", L"メイリオ", L"메이리오", L"hiragino", L"yu gothic", L"yu mincho",
        L"游ゴシック", L"游明朝", L"ms gothic", L"ms pgothic", L"ms ui gothic",
        L"ms mincho", L"ms pmincho", L"ｍｓ ゴシック", L"ｍｓ ｐゴシック",
        L"ｍｓ 明朝", L"ｍｓ ｐ明朝", L"biz ud", L"noto sans jp", L"noto serif jp",
        L"noto sans cjk jp", L"source han sans jp", L"ipagothic", L"ipamincho",
        L"osaka", L"tsukushi", L"kozuka", L"gen shin", L"ud digi kyokasho"
    };
    for (const wchar_t* s : kJpSub) {
        if (low.find(s) != std::wstring::npos) {
            return euroBase |
                   FontRegionBit(FontUnicodeRegion::JapaneseKana) |
                   FontRegionBit(FontUnicodeRegion::CjkKanjiJp) |
                   FontRegionBit(FontUnicodeRegion::CjkHanjaTc);
        }
    }

    // Simplified Chinese fonts
    static constexpr const wchar_t* kScSub[] = {
        L"pingfang sc", L"pingfang-sc", L"heiti sc", L"songti sc", L"kaiti sc",
        L"microsoft yahei", L"微软雅黑", L"simsun", L"宋体", L"nsimsun", L"新宋体",
        L"simhei", L"黑体", L"fangsong", L"kaiti", L"noto sans sc", L"noto serif sc",
        L"noto sans cjk sc", L"source han sans sc", L"source han sans cn", L"dengxian"
    };
    for (const wchar_t* s : kScSub) {
        if (low.find(s) != std::wstring::npos) {
            return euroBase |
                   FontRegionBit(FontUnicodeRegion::CjkHanziSc) |
                   FontRegionBit(FontUnicodeRegion::CjkHanjaTc);
        }
    }

    // Traditional Chinese fonts
    static constexpr const wchar_t* kTcSub[] = {
        L"pingfang tc", L"pingfang-tc", L"pingfang hk", L"heiti tc", L"songti tc",
        L"microsoft jhenghei", L"微軟正黑體", L"mingliu", L"pmingliu", L"細明體", L"新細明體",
        L"dfkai", L"biaukai", L"noto sans tc", L"noto serif tc", L"noto sans cjk tc",
        L"source han sans tc", L"source han sans tw"
    };
    for (const wchar_t* s : kTcSub) {
        if (low.find(s) != std::wstring::npos) {
            return euroBase | FontRegionBit(FontUnicodeRegion::CjkHanjaTc);
        }
    }

    // Korean fonts
    static constexpr const wchar_t* kKrSub[] = {
        L"apple sd gothic", L"애플산돌고딕", L"applemyungjo", L"애플명조",
        L"pretendard", L"프리텐다드", L"malgun gothic", L"맑은 고딕",
        L"nanum", L"나눔", L"gulim", L"굴림", L"dotum", L"돋움",
        L"batang", L"바탕", L"gungsuh", L"궁서", L"noto sans kr", L"noto serif kr",
        L"noto sans cjk kr", L"suit", L"spoqa", L"wanted sans", L"d2coding",
        L"kopub", L"ridibatang", L"gowun", L"maruburi"
    };
    for (const wchar_t* s : kKrSub) {
        if (low.find(s) != std::wstring::npos) {
            return baseLatin |
                   FontRegionBit(FontUnicodeRegion::Hangul) |
                   FontRegionBit(FontUnicodeRegion::JapaneseKana) |
                   FontRegionBit(FontUnicodeRegion::CjkHanjaTc);
        }
    }

    // Script-specific non-CJK hints
    FontUnicodeRegionMask extra = 0u;
    if (low.find(L"hebrew") != std::wstring::npos || low.find(L"david") != std::wstring::npos ||
        low.find(L"miriam") != std::wstring::npos || low.find(L"frank ruhl") != std::wstring::npos) {
        extra |= FontRegionBit(FontUnicodeRegion::Hebrew);
    }
    if (low.find(L"arabic") != std::wstring::npos || low.find(L"naskh") != std::wstring::npos ||
        low.find(L"amiri") != std::wstring::npos) {
        extra |= FontRegionBit(FontUnicodeRegion::Arabic);
    }
    if (low.find(L"thai") != std::wstring::npos || low.find(L"leelawadee") != std::wstring::npos ||
        low.find(L"angsana") != std::wstring::npos || low.find(L"sarabun") != std::wstring::npos) {
        extra |= FontRegionBit(FontUnicodeRegion::Thai);
    }
    if (low.find(L"devanagari") != std::wstring::npos || low.find(L"nirmala") != std::wstring::npos ||
        low.find(L"mangal") != std::wstring::npos) {
        extra |= FontRegionBit(FontUnicodeRegion::Devanagari);
    }
    if (extra != 0u) {
        return baseLatin | extra;
    }

    // Well-known Western/Apple/pan-European fonts
    static constexpr const wchar_t* kWestSub[] = {
        L"helvetica", L"sf pro", L"sf compact", L"sf mono", L"-apple-system", L"system-ui",
        L"arial", L"segoe ui", L"roboto", L"inter", L"san francisco", L"lucida",
        L"times", L"georgia", L"palatino", L"garamond", L"menlo", L"monaco", L"courier",
        L"consolas", L"calibri", L"aptos", L"verdana", L"tahoma", L"open sans", L"lato",
        L"source sans", L"ibm plex", L"ubuntu", L"dejavu", L"liberation", L"noto sans", L"noto serif",
        L"sans-serif", L"serif", L"monospace"
    };
    for (const wchar_t* s : kWestSub) {
        if (low.find(s) != std::wstring::npos) {
            return euroBase;
        }
    }

    return baseLatin;
}

// Returns the primary non-Latin script bit(s) for dedicated regional/foreign-script fonts
// so Tier 3 Common Style never blindly hijacks e.g. Yu Gothic / Microsoft YaHei / Nirmala UI
// into a replacement font that lacks that script (Tier 1 Custom Rules still allow explicit overrides).
FontUnicodeRegionMask GetDedicatedNonLatinScriptRequirement(const std::wstring& fontName) {
    std::wstring low = ToLowerW(TrimFontName(fontName));
    if (low.empty()) return 0u;

    static constexpr const wchar_t* kJpFaces[] = {
        L"yu gothic", L"yu gothic ui", L"yu mincho", L"游ゴシック", L"游明朝",
        L"meiryo", L"meiryo ui", L"メイリオ", L"메이리오",
        L"ms gothic", L"ms pgothic", L"ms ui gothic", L"ms mincho", L"ms pmincho",
        L"ｍｓ ゴシック", L"ｍｓ ｐゴシック", L"ｍｓ 明朝", L"ｍｓ ｐ明朝",
        L"biz udgothic", L"biz udpgothic", L"biz udmincho", L"biz udpmincho",
        L"ud digi kyokasho", L"hiragino", L"noto sans jp", L"noto serif jp",
        L"noto sans cjk jp", L"source han sans jp", L"ipagothic", L"ipamincho"
    };
    for (const wchar_t* f : kJpFaces) {
        if (low == f || low.rfind(std::wstring(f) + L" ", 0) == 0) {
            return FontRegionBit(FontUnicodeRegion::JapaneseKana) | FontRegionBit(FontUnicodeRegion::CjkKanjiJp);
        }
    }

    static constexpr const wchar_t* kScFaces[] = {
        L"microsoft yahei", L"microsoft yahei ui", L"微软雅黑",
        L"simsun", L"宋体", L"nsimsun", L"新宋体", L"simhei", L"黑体",
        L"dengxian", L"fangsong", L"kaiti", L"pingfang sc", L"heiti sc", L"songti sc",
        L"noto sans sc", L"noto serif sc", L"noto sans cjk sc", L"source han sans sc"
    };
    for (const wchar_t* f : kScFaces) {
        if (low == f || low.rfind(std::wstring(f) + L" ", 0) == 0) {
            return FontRegionBit(FontUnicodeRegion::CjkHanziSc);
        }
    }

    static constexpr const wchar_t* kTcFaces[] = {
        L"microsoft jhenghei", L"microsoft jhenghei ui", L"微軟正黑體",
        L"mingliu", L"pmingliu", L"細明體", L"新細明體", L"dfkai-sb",
        L"pingfang tc", L"heiti tc", L"songti tc",
        L"noto sans tc", L"noto serif tc", L"noto sans cjk tc"
    };
    for (const wchar_t* f : kTcFaces) {
        if (low == f || low.rfind(std::wstring(f) + L" ", 0) == 0) {
            return FontRegionBit(FontUnicodeRegion::CjkHanjaTc);
        }
    }

    if (low.find(L"leelawadee") != std::wstring::npos || low.find(L"angsana") != std::wstring::npos ||
        low.find(L"cordia") != std::wstring::npos || low.find(L"browallia") != std::wstring::npos) {
        return FontRegionBit(FontUnicodeRegion::Thai);
    }
    if (low.find(L"nirmala") != std::wstring::npos || low.find(L"mangal") != std::wstring::npos ||
        low.find(L"aparajita") != std::wstring::npos || low.find(L"kokila") != std::wstring::npos) {
        return FontRegionBit(FontUnicodeRegion::Devanagari);
    }
    if (low.find(L"arabic") != std::wstring::npos || low.find(L"sakkal") != std::wstring::npos) {
        return FontRegionBit(FontUnicodeRegion::Arabic);
    }
    if (low.find(L"hebrew") != std::wstring::npos || low == L"david" || low == L"miriam" || low == L"frank ruhl") {
        return FontRegionBit(FontUnicodeRegion::Hebrew);
    }

    return 0u;
}

// ============================================================================
// Installed System Font Catalog (GDI EnumFontFamiliesExW + DirectWrite localized names & cmap regions)
// ============================================================================
struct InstalledFontCatalog {
    std::vector<std::wstring> displayNames;                  // Sorted deduplicated names for UI autocomplete
    std::unordered_map<std::wstring, std::wstring> lowerToCanonical; // lower(any localized/EN name) -> canonical name
    std::unordered_map<std::wstring, uint8_t>      lowerToPitchFam;  // lower -> GDI lfPitchAndFamily
    std::unordered_map<std::wstring, bool>         lowerToIsMonospace; // lower -> DirectWrite IDWriteFont1::IsMonospacedFont()
    std::unordered_map<std::wstring, FontUnicodeRegionMask> lowerToRegions; // lower -> cmap-verified Unicode region mask (lazy/on-demand!)
    std::unordered_map<std::wstring, FontGdiStandardGaspSupport> lowerToGaspSupport; // lower -> GDI Standard 'gasp' support (lazy/on-demand!)
    bool loaded = false;
    bool allRegionsLoaded = false;
};

std::mutex g_catalogMutex;
InstalledFontCatalog g_catalog;

// Dynamic Win32 TlsAlloc-backed depth counters (ZERO C++ thread_local / static PE .tls directory!
// Dynamically loading a hook DLL with static .tls via LoadLibraryW into multi-threaded hosts such
// as Office Click-to-Run can race with LdrpHandleTlsData on existing threads).
// Low 16 bits = catalogBuildDepth, high 16 bits = runtimeCompileDepth.
std::atomic<DWORD> g_fontSubTlsSlot{ TLS_OUT_OF_INDEXES };

inline DWORD EnsureFontSubTlsSlot() noexcept {
    DWORD slot = g_fontSubTlsSlot.load(std::memory_order_acquire);
    if (slot != TLS_OUT_OF_INDEXES) return slot;
    DWORD fresh = TlsAlloc();
    if (fresh == TLS_OUT_OF_INDEXES) return TLS_OUT_OF_INDEXES;
    DWORD expected = TLS_OUT_OF_INDEXES;
    if (!g_fontSubTlsSlot.compare_exchange_strong(expected, fresh, std::memory_order_acq_rel)) {
        TlsFree(fresh);
        return expected;
    }
    return fresh;
}

inline uint32_t ReadFontSubTlsBits() noexcept {
    DWORD slot = g_fontSubTlsSlot.load(std::memory_order_acquire);
    if (slot == TLS_OUT_OF_INDEXES) return 0u;
    const DWORD savedErr = GetLastError();
    const uintptr_t raw = reinterpret_cast<uintptr_t>(TlsGetValue(slot));
    SetLastError(savedErr);
    return static_cast<uint32_t>(raw);
}

inline void WriteFontSubTlsBits(uint32_t bits) noexcept {
    const DWORD savedErr = GetLastError();
    DWORD slot = EnsureFontSubTlsSlot();
    if (slot != TLS_OUT_OF_INDEXES) {
        TlsSetValue(slot, reinterpret_cast<LPVOID>(static_cast<uintptr_t>(bits)));
    }
    SetLastError(savedErr);
}

inline int GetCatalogBuildDepth() noexcept {
    return static_cast<int>(ReadFontSubTlsBits() & 0xFFFFu);
}

inline int GetRuntimeCompileDepth() noexcept {
    return static_cast<int>((ReadFontSubTlsBits() >> 16) & 0xFFFFu);
}

struct ScopedCatalogBuildDepth {
    ScopedCatalogBuildDepth() noexcept {
        uint32_t bits = ReadFontSubTlsBits();
        uint32_t cur = bits & 0xFFFFu;
        if (cur < 0xFFFFu) ++cur;
        WriteFontSubTlsBits((bits & 0xFFFF0000u) | cur);
    }
    ~ScopedCatalogBuildDepth() noexcept {
        uint32_t bits = ReadFontSubTlsBits();
        uint32_t cur = bits & 0xFFFFu;
        if (cur > 0u) --cur;
        WriteFontSubTlsBits((bits & 0xFFFF0000u) | cur);
    }
    ScopedCatalogBuildDepth(const ScopedCatalogBuildDepth&) = delete;
    ScopedCatalogBuildDepth& operator=(const ScopedCatalogBuildDepth&) = delete;
};

struct ScopedRuntimeCompileDepth {
    ScopedRuntimeCompileDepth() noexcept {
        uint32_t bits = ReadFontSubTlsBits();
        uint32_t cur = (bits >> 16) & 0xFFFFu;
        if (cur < 0xFFFFu) ++cur;
        WriteFontSubTlsBits((bits & 0x0000FFFFu) | (cur << 16));
    }
    ~ScopedRuntimeCompileDepth() noexcept {
        uint32_t bits = ReadFontSubTlsBits();
        uint32_t cur = (bits >> 16) & 0xFFFFu;
        if (cur > 0u) --cur;
        WriteFontSubTlsBits((bits & 0x0000FFFFu) | (cur << 16));
    }
    ScopedRuntimeCompileDepth(const ScopedRuntimeCompileDepth&) = delete;
    ScopedRuntimeCompileDepth& operator=(const ScopedRuntimeCompileDepth&) = delete;
};

bool IsInternalOrHiddenFontName(const std::wstring& name) {
    if (name.empty() || name[0] == L'@') return true;
    if (_wcsicmp(name.c_str(), kSaeotSymbolsFamilyName) == 0) return true;
    std::wstring low = ToLowerW(name);
    if (low.find(L"(saeot)") != std::wstring::npos) return true;
    return false;
}

int CALLBACK EnumFontCatalogProc(
    const LOGFONTW* lpelfe,
    const TEXTMETRICW* /*lpntme*/,
    DWORD fontType,
    LPARAM lParam)
{
    if (!lpelfe || !lParam) return 1;
    // Include TrueType & OpenType outline fonts (skip pure 1980s raster .fon fonts unless needed)
    if ((fontType & TRUETYPE_FONTTYPE) == 0) return 1;

    std::wstring face(lpelfe->lfFaceName, wcsnlen(lpelfe->lfFaceName, LF_FACESIZE));
    face = TrimFontName(face);
    if (IsInternalOrHiddenFontName(face)) return 1;

    auto* cat = reinterpret_cast<InstalledFontCatalog*>(lParam);
    std::wstring low = ToLowerW(face);
    if (cat->lowerToCanonical.find(low) == cat->lowerToCanonical.end()) {
        cat->lowerToCanonical.emplace(low, face);
        cat->displayNames.push_back(face);
    }
    cat->lowerToPitchFam[low] = lpelfe->lfPitchAndFamily;
    return 1;
}

void AugmentCatalogWithDirectWriteLocalizedNames(InstalledFontCatalog& cat, bool computeRegions) {
    using FnDWriteCreateFactory = HRESULT(WINAPI*)(DWRITE_FACTORY_TYPE, REFIID, IUnknown**);
    // Prefer pinning an ALREADY-loaded dwrite.dll via GetModuleHandleExW so we NEVER forcibly
    // LoadLibraryW/FreeLibrary("dwrite.dll") inside a hooked host process (e.g. Office Click-to-Run)
    // before the host itself delay-loads DirectWrite (which caused premature relocation/double-load).
    // Standalone saeot tools (tray/CLI/service/tests where saeot_hook*.dll is not loaded) may load
    // dwrite.dll on demand for complete bilingual font catalog metadata.
    HMODULE hDw = nullptr;
    if (!GetModuleHandleExW(0, L"dwrite.dll", &hDw) || !hDw) {
        const bool insideHookedHost =
            GetModuleHandleW(L"saeot_hook64.dll") != nullptr ||
            GetModuleHandleW(L"saeot_hook32.dll") != nullptr;
        if (insideHookedHost) {
            return;
        }
        hDw = LoadLibraryW(L"dwrite.dll");
        if (!hDw) return;
    }

    auto pCreate = reinterpret_cast<FnDWriteCreateFactory>(GetProcAddress(hDw, "DWriteCreateFactory"));
    if (pCreate) {
        IUnknown* unk = nullptr;
        if (SUCCEEDED(pCreate(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory), &unk)) && unk) {
            IDWriteFactory* fac = nullptr;
            if (SUCCEEDED(unk->QueryInterface(__uuidof(IDWriteFactory), reinterpret_cast<void**>(&fac))) && fac) {
                IDWriteFontCollection* sysCol = nullptr;
                if (SUCCEEDED(fac->GetSystemFontCollection(&sysCol, FALSE)) && sysCol) {
                    const UINT32 count = sysCol->GetFontFamilyCount();
                    for (UINT32 i = 0; i < count; ++i) {
                        IDWriteFontFamily* fam = nullptr;
                        if (SUCCEEDED(sysCol->GetFontFamily(i, &fam)) && fam) {
                            IDWriteLocalizedStrings* names = nullptr;
                            if (SUCCEEDED(fam->GetFamilyNames(&names)) && names) {
                                const UINT32 nameCount = names->GetCount();
                                std::wstring preferredName;
                                std::vector<std::wstring> allLocaleNames;
                                allLocaleNames.reserve(nameCount);

                                // Prefer en-us or user-default locale as canonical if not yet in GDI map
                                UINT32 enIdx = 0;
                                BOOL hasEn = FALSE;
                                if (SUCCEEDED(names->FindLocaleName(L"en-us", &enIdx, &hasEn)) && hasEn) {
                                    UINT32 len = 0;
                                    if (SUCCEEDED(names->GetStringLength(enIdx, &len)) && len > 0 && len < 128) {
                                        preferredName.resize(len + 1u, L'\0');
                                        if (SUCCEEDED(names->GetString(enIdx, preferredName.data(), len + 1u))) {
                                            preferredName.resize(len);
                                            preferredName = TrimFontName(preferredName);
                                        } else {
                                            preferredName.clear();
                                        }
                                    }
                                }

                                for (UINT32 k = 0; k < nameCount; ++k) {
                                    UINT32 len = 0;
                                    if (SUCCEEDED(names->GetStringLength(k, &len)) && len > 0 && len < 128) {
                                        std::wstring nm(len + 1u, L'\0');
                                        if (SUCCEEDED(names->GetString(k, nm.data(), len + 1u))) {
                                            nm.resize(len);
                                            nm = TrimFontName(nm);
                                            if (!IsInternalOrHiddenFontName(nm)) {
                                                allLocaleNames.push_back(nm);
                                                if (preferredName.empty()) preferredName = nm;
                                            }
                                        }
                                    }
                                }

                                if (!preferredName.empty() && !IsInternalOrHiddenFontName(preferredName)) {
                                    // Pick an already-present GDI name if any alias matched, else preferredName
                                    std::wstring canonical = preferredName;
                                    for (const auto& nm : allLocaleNames) {
                                        auto it = cat.lowerToCanonical.find(ToLowerW(nm));
                                        if (it != cat.lowerToCanonical.end()) {
                                            canonical = it->second;
                                            break;
                                        }
                                    }

                                    // Always grab O(1) ground-truth monospace flag (IDWriteFont1::IsMonospacedFont),
                                    // and ONLY run the 15-region cmap HasCharacter probe when explicitly requested
                                    // (Settings UI region-picker / full scan) — never on hooked app startup!
                                    FontUnicodeRegionMask famMask = 0u;
                                    bool famHasMonoInfo = false;
                                    bool famIsMono = false;
                                    IDWriteFont* repFont = nullptr;
                                    if (FAILED(fam->GetFirstMatchingFont(
                                            DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &repFont)) || !repFont) {
                                        if (fam->GetFontCount() > 0) {
                                            fam->GetFont(0, &repFont);
                                        }
                                    }
                                    if (repFont) {
                                        if (computeRegions) {
                                            famMask = ComputeDWriteFontRegionMask(repFont);
                                        }
                                        IDWriteFont1* repFont1 = nullptr;
                                        if (SUCCEEDED(repFont->QueryInterface(__uuidof(IDWriteFont1), reinterpret_cast<void**>(&repFont1))) && repFont1) {
                                            famIsMono = (repFont1->IsMonospacedFont() != FALSE);
                                            famHasMonoInfo = true;
                                            repFont1->Release();
                                        }
                                        repFont->Release();
                                    }

                                    auto recordRegionMask = [&](const std::wstring& nameLower, FontUnicodeRegionMask m) {
                                        if (nameLower.empty() || m == 0u) return;
                                        auto it = cat.lowerToRegions.find(nameLower);
                                        if (it == cat.lowerToRegions.end()) {
                                            cat.lowerToRegions.emplace(nameLower, m);
                                        } else {
                                            it->second |= m;
                                        }
                                    };
                                    auto recordMonoInfo = [&](const std::wstring& nameLower, bool isMono) {
                                        if (nameLower.empty() || !famHasMonoInfo) return;
                                        auto it = cat.lowerToIsMonospace.find(nameLower);
                                        if (it == cat.lowerToIsMonospace.end()) {
                                            cat.lowerToIsMonospace.emplace(nameLower, isMono);
                                        } else if (isMono) {
                                            it->second = true;
                                        }
                                    };

                                    for (const auto& nm : allLocaleNames) {
                                        std::wstring low = ToLowerW(nm);
                                        if (cat.lowerToCanonical.find(low) == cat.lowerToCanonical.end()) {
                                            cat.lowerToCanonical.emplace(low, nm);
                                            cat.displayNames.push_back(nm);
                                        }
                                        if (computeRegions) {
                                            recordRegionMask(low, famMask);
                                        }
                                        recordMonoInfo(low, famIsMono);
                                    }
                                    // Also ensure bilingual aliases resolve cleanly and inherit famMask & monospace flag
                                    std::vector<std::wstring> extraAliases;
                                    CollectAliasesForLower(ToLowerW(canonical), extraAliases);
                                    for (const auto& al : extraAliases) {
                                        if (cat.lowerToCanonical.find(al) == cat.lowerToCanonical.end()) {
                                            cat.lowerToCanonical.emplace(al, canonical);
                                        }
                                        if (computeRegions) {
                                            recordRegionMask(al, famMask);
                                        }
                                        recordMonoInfo(al, famIsMono);
                                    }

                                    // Propagate monospace flag (and optional coverage) to Win32 GDI sub-family face names
                                    // (e.g. "Jetendard Medium", "Noto Sans KR Medium", "Malgun Gothic Semilight")!
                                    const UINT32 fontCount = fam->GetFontCount();
                                    for (UINT32 fi = 0; fi < fontCount; ++fi) {
                                        IDWriteFont* f = nullptr;
                                        if (SUCCEEDED(fam->GetFont(fi, &f)) && f) {
                                            bool subIsMono = famIsMono;
                                            if (famHasMonoInfo) {
                                                IDWriteFont1* f1 = nullptr;
                                                if (SUCCEEDED(f->QueryInterface(__uuidof(IDWriteFont1), reinterpret_cast<void**>(&f1))) && f1) {
                                                    subIsMono = (f1->IsMonospacedFont() != FALSE);
                                                    f1->Release();
                                                }
                                            }
                                            IDWriteLocalizedStrings* win32Names = nullptr;
                                            BOOL hasWin32 = FALSE;
                                            if (SUCCEEDED(f->GetInformationalStrings(
                                                    DWRITE_INFORMATIONAL_STRING_WIN32_FAMILY_NAMES, &win32Names, &hasWin32)) &&
                                                hasWin32 && win32Names) {
                                                FontUnicodeRegionMask subMask = famMask;
                                                bool computedSub = false;
                                                const UINT32 wc = win32Names->GetCount();
                                                for (UINT32 wi = 0; wi < wc; ++wi) {
                                                    UINT32 wlen = 0;
                                                    if (SUCCEEDED(win32Names->GetStringLength(wi, &wlen)) && wlen > 0 && wlen < 128) {
                                                        std::wstring wn(wlen + 1u, L'\0');
                                                        if (SUCCEEDED(win32Names->GetString(wi, wn.data(), wlen + 1u))) {
                                                            wn.resize(wlen);
                                                            wn = TrimFontName(wn);
                                                            if (!IsInternalOrHiddenFontName(wn)) {
                                                                std::wstring wlow = ToLowerW(wn);
                                                                recordMonoInfo(wlow, subIsMono);
                                                                if (computeRegions && cat.lowerToRegions.find(wlow) == cat.lowerToRegions.end()) {
                                                                    if (!computedSub) {
                                                                        FontUnicodeRegionMask m = ComputeDWriteFontRegionMask(f);
                                                                        if (m != 0u) subMask = m;
                                                                        computedSub = true;
                                                                    }
                                                                    recordRegionMask(wlow, subMask);
                                                                }
                                                            }
                                                        }
                                                    }
                                                }
                                                win32Names->Release();
                                            }
                                            f->Release();
                                        }
                                    }
                                }
                                names->Release();
                            }
                            fam->Release();
                        }
                    }
                    sysCol->Release();
                }
                fac->Release();
            }
            unk->Release();
        }
    }
    FreeLibrary(hDw);
}

// On-demand single-font 15-region cmap probe (strictly OUTSIDE g_catalogMutex).
// Used by hooked apps & CompileSettings so only the ~3-10 fonts actually referenced in font_sub.ini
// are probed instead of scanning 300+ system fonts on every process's UI thread!
FontUnicodeRegionMask ComputeSingleInstalledFontRegionMask(
    const std::wstring& canonical,
    const std::wstring& rawName)
{
    if (GetCatalogBuildDepth() > 0 || canonical.empty()) return 0u;
    ScopedCatalogBuildDepth buildGuard;

    FontUnicodeRegionMask mask = 0u;

    // Fast path 1: DirectWrite O(log N) FindFamilyName lookup (pins already-loaded dwrite.dll in hooked hosts)
    using FnDWriteCreateFactory = HRESULT(WINAPI*)(DWRITE_FACTORY_TYPE, REFIID, IUnknown**);
    HMODULE hDw = nullptr;
    if (!GetModuleHandleExW(0, L"dwrite.dll", &hDw) || !hDw) {
        const bool insideHookedHost =
            GetModuleHandleW(L"saeot_hook64.dll") != nullptr ||
            GetModuleHandleW(L"saeot_hook32.dll") != nullptr;
        if (!insideHookedHost) {
            hDw = LoadLibraryW(L"dwrite.dll");
        }
    }
    if (hDw) {
        auto pCreate = reinterpret_cast<FnDWriteCreateFactory>(GetProcAddress(hDw, "DWriteCreateFactory"));
        if (pCreate) {
            IUnknown* unk = nullptr;
            if (SUCCEEDED(pCreate(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory), &unk)) && unk) {
                IDWriteFactory* fac = nullptr;
                if (SUCCEEDED(unk->QueryInterface(__uuidof(IDWriteFactory), reinterpret_cast<void**>(&fac))) && fac) {
                    IDWriteFontCollection* sysCol = nullptr;
                    if (SUCCEEDED(fac->GetSystemFontCollection(&sysCol, FALSE)) && sysCol) {
                        auto familyMatchesAnyTarget = [&](IDWriteFontFamily* fam) -> bool {
                            if (!fam) return false;
                            IDWriteLocalizedStrings* names = nullptr;
                            if (FAILED(fam->GetFamilyNames(&names)) || !names) return false;
                            bool match = false;
                            const UINT32 nc = names->GetCount();
                            for (UINT32 ni = 0; ni < nc; ++ni) {
                                UINT32 nlen = 0;
                                if (SUCCEEDED(names->GetStringLength(ni, &nlen)) && nlen > 0 && nlen < 128u) {
                                    std::wstring nm(nlen + 1u, L'\0');
                                    if (SUCCEEDED(names->GetString(ni, nm.data(), nlen + 1u))) {
                                        nm.resize(nlen);
                                        nm = TrimFontName(nm);
                                        if (AreSameFontFamilyByAlias(nm, canonical) ||
                                            (!rawName.empty() && AreSameFontFamilyByAlias(nm, rawName))) {
                                            match = true;
                                            break;
                                        }
                                    }
                                }
                            }
                            names->Release();
                            return match;
                        };

                        auto measureFamily = [](IDWriteFontFamily* fam) -> FontUnicodeRegionMask {
                            if (!fam) return 0u;
                            IDWriteFont* repFont = nullptr;
                            if (FAILED(fam->GetFirstMatchingFont(
                                    DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &repFont)) || !repFont) {
                                if (fam->GetFontCount() > 0) fam->GetFont(0, &repFont);
                            }
                            FontUnicodeRegionMask m = 0u;
                            if (repFont) {
                                m = ComputeDWriteFontRegionMask(repFont);
                                repFont->Release();
                            }
                            return m;
                        };

                        auto tryFastFind = [&](const std::wstring& nm) -> FontUnicodeRegionMask {
                            if (nm.empty()) return 0u;
                            UINT32 idx = 0;
                            BOOL exists = FALSE;
                            if (SUCCEEDED(sysCol->FindFamilyName(nm.c_str(), &idx, &exists)) && exists) {
                                IDWriteFontFamily* fam = nullptr;
                                if (SUCCEEDED(sysCol->GetFontFamily(idx, &fam)) && fam) {
                                    FontUnicodeRegionMask m = 0u;
                                    // Guard against active FindFamilyName font-substitution hooks redirecting
                                    // the lookup to a substituted target family (e.g. Malgun Gothic -> Verdana)!
                                    if (familyMatchesAnyTarget(fam)) {
                                        m = measureFamily(fam);
                                    }
                                    fam->Release();
                                    return m;
                                }
                            }
                            return 0u;
                        };

                        mask = tryFastFind(canonical);
                        if (mask == 0u && !rawName.empty() && _wcsicmp(rawName.c_str(), canonical.c_str()) != 0) {
                            mask = tryFastFind(rawName);
                        }

                        // Hook-immune fallback: scan family names via GetFontFamily(i) without calling
                        // FindFamilyName, probing HasCharacter() ONLY on the single matching family!
                        if (mask == 0u) {
                            const UINT32 totalFams = sysCol->GetFontFamilyCount();
                            for (UINT32 fi = 0; fi < totalFams; ++fi) {
                                IDWriteFontFamily* fam = nullptr;
                                if (SUCCEEDED(sysCol->GetFontFamily(fi, &fam)) && fam) {
                                    if (familyMatchesAnyTarget(fam)) {
                                        mask = measureFamily(fam);
                                        fam->Release();
                                        break;
                                    }
                                    fam->Release();
                                }
                            }
                        }

                        // Win32 sub-family name fallback (e.g. "Noto Sans KR Medium", "Malgun Gothic Semilight")
                        if (mask == 0u) {
                            const UINT32 totalFams = sysCol->GetFontFamilyCount();
                            for (UINT32 fi = 0; fi < totalFams && mask == 0u; ++fi) {
                                IDWriteFontFamily* fam = nullptr;
                                if (SUCCEEDED(sysCol->GetFontFamily(fi, &fam)) && fam) {
                                    const UINT32 fCnt = fam->GetFontCount();
                                    for (UINT32 j = 0; j < fCnt && mask == 0u; ++j) {
                                        IDWriteFont* f = nullptr;
                                        if (SUCCEEDED(fam->GetFont(j, &f)) && f) {
                                            IDWriteLocalizedStrings* win32Names = nullptr;
                                            BOOL hasWin32 = FALSE;
                                            if (SUCCEEDED(f->GetInformationalStrings(
                                                    DWRITE_INFORMATIONAL_STRING_WIN32_FAMILY_NAMES, &win32Names, &hasWin32)) &&
                                                hasWin32 && win32Names) {
                                                const UINT32 wc = win32Names->GetCount();
                                                for (UINT32 wi = 0; wi < wc; ++wi) {
                                                    UINT32 wlen = 0;
                                                    if (SUCCEEDED(win32Names->GetStringLength(wi, &wlen)) && wlen > 0 && wlen < 128u) {
                                                        std::wstring wn(wlen + 1u, L'\0');
                                                        if (SUCCEEDED(win32Names->GetString(wi, wn.data(), wlen + 1u))) {
                                                            wn.resize(wlen);
                                                            wn = TrimFontName(wn);
                                                            if (AreSameFontFamilyByAlias(wn, canonical) ||
                                                                (!rawName.empty() && AreSameFontFamilyByAlias(wn, rawName))) {
                                                                mask = ComputeDWriteFontRegionMask(f);
                                                                break;
                                                            }
                                                        }
                                                    }
                                                }
                                                win32Names->Release();
                                            }
                                            f->Release();
                                        }
                                    }
                                    fam->Release();
                                }
                            }
                        }
                        sysCol->Release();
                    }
                    fac->Release();
                }
                unk->Release();
            }
        }
        FreeLibrary(hDw);
    }

    // Fast path 2: GDI GetGlyphIndicesW fallback (handles Win32 sub-family names like
    // "Noto Sans KR Medium", "Malgun Gothic Semilight", or hooked hosts without dwrite.dll loaded yet).
    if (mask == 0u) {
        HDC gdiProbeDc = CreateCompatibleDC(nullptr);
        if (gdiProbeDc) {
            mask = ComputeGdiFontRegionMask(gdiProbeDc, canonical);
            if (mask == 0u && !rawName.empty() && _wcsicmp(rawName.c_str(), canonical.c_str()) != 0) {
                mask = ComputeGdiFontRegionMask(gdiProbeDc, rawName);
            }
            DeleteDC(gdiProbeDc);
        }
    }
    return mask;
}

FontGdiStandardGaspSupport MeasureDWriteFontGaspSupport(IDWriteFont* font) noexcept {
    if (!font) return FontGdiStandardGaspSupport::Unknown;
    IDWriteFontFace* face = nullptr;
    if (FAILED(font->CreateFontFace(&face)) || !face) {
        return FontGdiStandardGaspSupport::Unknown;
    }

    auto hasTable = [face](uint32_t tag) noexcept -> bool {
        const void* data = nullptr;
        UINT32 sz = 0;
        void* ctx = nullptr;
        BOOL exists = FALSE;
        if (SUCCEEDED(face->TryGetFontTable(tag, &data, &sz, &ctx, &exists)) && exists) {
            if (ctx) face->ReleaseFontTable(ctx);
            return true;
        }
        return false;
    };

    const bool hasCff =
        hasTable(DWRITE_MAKE_OPENTYPE_TAG('C', 'F', 'F', ' ')) ||
        hasTable(DWRITE_MAKE_OPENTYPE_TAG('C', 'F', 'F', '2'));
    const bool hasGlyf = hasTable(DWRITE_MAKE_OPENTYPE_TAG('g', 'l', 'y', 'f'));

    const void* gaspData = nullptr;
    UINT32 gaspSize = 0;
    void* gaspCtx = nullptr;
    BOOL hasGasp = FALSE;
    FontGdiStandardGaspSupport res = FontGdiStandardGaspSupport::Unknown;
    if (SUCCEEDED(face->TryGetFontTable(
            DWRITE_MAKE_OPENTYPE_TAG('g', 'a', 's', 'p'),
            &gaspData, &gaspSize, &gaspCtx, &hasGasp)) && hasGasp && gaspData) {
        res = EvaluateGaspTableForUiGdiStandard(
            hasGlyf, hasCff, static_cast<const uint8_t*>(gaspData), static_cast<size_t>(gaspSize));
        if (gaspCtx) face->ReleaseFontTable(gaspCtx);
    } else {
        res = EvaluateGaspTableForUiGdiStandard(hasGlyf, hasCff, nullptr, 0u);
    }

    face->Release();
    return res;
}

FontGdiStandardGaspSupport MeasureGdiFontGaspSupport(HDC hdc, const std::wstring& faceName) noexcept {
    if (!hdc || faceName.empty()) return FontGdiStandardGaspSupport::Unknown;
    LOGFONTW lf{};
    lf.lfHeight  = -16;
    lf.lfWeight  = FW_NORMAL;
    lf.lfCharSet = DEFAULT_CHARSET;
    wcsncpy_s(lf.lfFaceName, faceName.c_str(), _TRUNCATE);
    HFONT hFont = CreateFontIndirectW(&lf);
    if (!hFont) return FontGdiStandardGaspSupport::Unknown;

    HGDIOBJ oldObj = SelectObject(hdc, hFont);
    wchar_t actualFace[LF_FACESIZE]{};
    const int faceLen = GetTextFaceW(hdc, _countof(actualFace), actualFace);
    FontGdiStandardGaspSupport res = FontGdiStandardGaspSupport::Unknown;
    if (faceLen > 0 && AreSameFontFamilyByAlias(std::wstring(actualFace, static_cast<size_t>(faceLen)), faceName)) {
        const bool hasCff =
            GetFontData(hdc, DWRITE_MAKE_OPENTYPE_TAG('C', 'F', 'F', ' '), 0, nullptr, 0) != GDI_ERROR ||
            GetFontData(hdc, DWRITE_MAKE_OPENTYPE_TAG('C', 'F', 'F', '2'), 0, nullptr, 0) != GDI_ERROR;
        const bool hasGlyf =
            GetFontData(hdc, DWRITE_MAKE_OPENTYPE_TAG('g', 'l', 'y', 'f'), 0, nullptr, 0) != GDI_ERROR;
        const DWORD gaspSz =
            GetFontData(hdc, DWRITE_MAKE_OPENTYPE_TAG('g', 'a', 's', 'p'), 0, nullptr, 0);
        if (gaspSz != GDI_ERROR && gaspSz >= 8u && gaspSz <= 4096u) {
            std::vector<uint8_t> buf(static_cast<size_t>(gaspSz));
            if (GetFontData(hdc, DWRITE_MAKE_OPENTYPE_TAG('g', 'a', 's', 'p'), 0, buf.data(), gaspSz) == gaspSz) {
                res = EvaluateGaspTableForUiGdiStandard(hasGlyf, hasCff, buf.data(), buf.size());
            } else {
                res = EvaluateGaspTableForUiGdiStandard(hasGlyf, hasCff, nullptr, 0u);
            }
        } else {
            res = EvaluateGaspTableForUiGdiStandard(hasGlyf, hasCff, nullptr, 0u);
        }
    }
    SelectObject(hdc, oldObj);
    DeleteObject(hFont);
    return res;
}

FontGdiStandardGaspSupport ComputeSingleInstalledFontGaspSupport(
    const std::wstring& canonical,
    const std::wstring& rawName)
{
    if (GetCatalogBuildDepth() > 0 || canonical.empty()) return FontGdiStandardGaspSupport::Unknown;
    ScopedCatalogBuildDepth buildGuard;

    FontGdiStandardGaspSupport res = FontGdiStandardGaspSupport::Unknown;

    // Fast path 1: DirectWrite isolated collection lookup (avoids silent GDI fallback to Arial!)
    using FnDWriteCreateFactory = HRESULT(WINAPI*)(DWRITE_FACTORY_TYPE, REFIID, IUnknown**);
    HMODULE hDw = nullptr;
    if (!GetModuleHandleExW(0, L"dwrite.dll", &hDw) || !hDw) {
        const bool insideHookedHost =
            GetModuleHandleW(L"saeot_hook64.dll") != nullptr ||
            GetModuleHandleW(L"saeot_hook32.dll") != nullptr;
        if (!insideHookedHost) {
            hDw = LoadLibraryW(L"dwrite.dll");
        }
    }
    if (hDw) {
        auto pCreate = reinterpret_cast<FnDWriteCreateFactory>(GetProcAddress(hDw, "DWriteCreateFactory"));
        if (pCreate) {
            IUnknown* unk = nullptr;
            if (SUCCEEDED(pCreate(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory), &unk)) && unk) {
                IDWriteFactory* fac = nullptr;
                if (SUCCEEDED(unk->QueryInterface(__uuidof(IDWriteFactory), reinterpret_cast<void**>(&fac))) && fac) {
                    IDWriteFontCollection* sysCol = nullptr;
                    if (SUCCEEDED(fac->GetSystemFontCollection(&sysCol, FALSE)) && sysCol) {
                        auto familyMatchesAnyTarget = [&](IDWriteFontFamily* fam) -> bool {
                            if (!fam) return false;
                            IDWriteLocalizedStrings* names = nullptr;
                            if (FAILED(fam->GetFamilyNames(&names)) || !names) return false;
                            bool match = false;
                            const UINT32 nc = names->GetCount();
                            for (UINT32 ni = 0; ni < nc; ++ni) {
                                UINT32 nlen = 0;
                                if (SUCCEEDED(names->GetStringLength(ni, &nlen)) && nlen > 0 && nlen < 128u) {
                                    std::wstring nm(nlen + 1u, L'\0');
                                    if (SUCCEEDED(names->GetString(ni, nm.data(), nlen + 1u))) {
                                        nm.resize(nlen);
                                        nm = TrimFontName(nm);
                                        if (AreSameFontFamilyByAlias(nm, canonical) ||
                                            (!rawName.empty() && AreSameFontFamilyByAlias(nm, rawName))) {
                                            match = true;
                                            break;
                                        }
                                    }
                                }
                            }
                            names->Release();
                            return match;
                        };

                        auto measureFamily = [](IDWriteFontFamily* fam) -> FontGdiStandardGaspSupport {
                            if (!fam) return FontGdiStandardGaspSupport::Unknown;
                            IDWriteFont* repFont = nullptr;
                            if (FAILED(fam->GetFirstMatchingFont(
                                    DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &repFont)) || !repFont) {
                                if (fam->GetFontCount() > 0) fam->GetFont(0, &repFont);
                            }
                            FontGdiStandardGaspSupport r = FontGdiStandardGaspSupport::Unknown;
                            if (repFont) {
                                r = MeasureDWriteFontGaspSupport(repFont);
                                repFont->Release();
                            }
                            return r;
                        };

                        auto tryFastFind = [&](const std::wstring& nm) -> FontGdiStandardGaspSupport {
                            if (nm.empty()) return FontGdiStandardGaspSupport::Unknown;
                            UINT32 idx = 0;
                            BOOL exists = FALSE;
                            if (SUCCEEDED(sysCol->FindFamilyName(nm.c_str(), &idx, &exists)) && exists) {
                                IDWriteFontFamily* fam = nullptr;
                                if (SUCCEEDED(sysCol->GetFontFamily(idx, &fam)) && fam) {
                                    FontGdiStandardGaspSupport r = FontGdiStandardGaspSupport::Unknown;
                                    if (familyMatchesAnyTarget(fam)) {
                                        r = measureFamily(fam);
                                    }
                                    fam->Release();
                                    return r;
                                }
                            }
                            return FontGdiStandardGaspSupport::Unknown;
                        };

                        res = tryFastFind(canonical);
                        if (res == FontGdiStandardGaspSupport::Unknown && !rawName.empty() &&
                            _wcsicmp(rawName.c_str(), canonical.c_str()) != 0) {
                            res = tryFastFind(rawName);
                        }

                        if (res == FontGdiStandardGaspSupport::Unknown) {
                            const UINT32 totalFams = sysCol->GetFontFamilyCount();
                            for (UINT32 fi = 0; fi < totalFams; ++fi) {
                                IDWriteFontFamily* fam = nullptr;
                                if (SUCCEEDED(sysCol->GetFontFamily(fi, &fam)) && fam) {
                                    if (familyMatchesAnyTarget(fam)) {
                                        res = measureFamily(fam);
                                        fam->Release();
                                        break;
                                    }
                                    fam->Release();
                                }
                            }
                        }

                        // Win32 sub-family name fallback (e.g. "Noto Sans KR Medium", "Malgun Gothic Semilight")
                        if (res == FontGdiStandardGaspSupport::Unknown) {
                            const UINT32 totalFams = sysCol->GetFontFamilyCount();
                            for (UINT32 fi = 0; fi < totalFams && res == FontGdiStandardGaspSupport::Unknown; ++fi) {
                                IDWriteFontFamily* fam = nullptr;
                                if (SUCCEEDED(sysCol->GetFontFamily(fi, &fam)) && fam) {
                                    const UINT32 fCnt = fam->GetFontCount();
                                    for (UINT32 j = 0; j < fCnt && res == FontGdiStandardGaspSupport::Unknown; ++j) {
                                        IDWriteFont* f = nullptr;
                                        if (SUCCEEDED(fam->GetFont(j, &f)) && f) {
                                            IDWriteLocalizedStrings* win32Names = nullptr;
                                            BOOL hasWin32 = FALSE;
                                            if (SUCCEEDED(f->GetInformationalStrings(
                                                    DWRITE_INFORMATIONAL_STRING_WIN32_FAMILY_NAMES, &win32Names, &hasWin32)) &&
                                                hasWin32 && win32Names) {
                                                const UINT32 wc = win32Names->GetCount();
                                                for (UINT32 wi = 0; wi < wc; ++wi) {
                                                    UINT32 wlen = 0;
                                                    if (SUCCEEDED(win32Names->GetStringLength(wi, &wlen)) && wlen > 0 && wlen < 128u) {
                                                        std::wstring wn(wlen + 1u, L'\0');
                                                        if (SUCCEEDED(win32Names->GetString(wi, wn.data(), wlen + 1u))) {
                                                            wn.resize(wlen);
                                                            wn = TrimFontName(wn);
                                                            if (AreSameFontFamilyByAlias(wn, canonical) ||
                                                                (!rawName.empty() && AreSameFontFamilyByAlias(wn, rawName))) {
                                                                res = MeasureDWriteFontGaspSupport(f);
                                                                break;
                                                            }
                                                        }
                                                    }
                                                }
                                                win32Names->Release();
                                            }
                                            f->Release();
                                        }
                                    }
                                    fam->Release();
                                }
                            }
                        }
                        sysCol->Release();
                    }
                    fac->Release();
                }
                unk->Release();
            }
        }
        FreeLibrary(hDw);
    }

    // Fast path 2: GDI GetFontData fallback with strict GetTextFaceW family verification
    if (res == FontGdiStandardGaspSupport::Unknown) {
        HDC gdiProbeDc = CreateCompatibleDC(nullptr);
        if (gdiProbeDc) {
            res = MeasureGdiFontGaspSupport(gdiProbeDc, canonical);
            if (res == FontGdiStandardGaspSupport::Unknown && !rawName.empty() &&
                _wcsicmp(rawName.c_str(), canonical.c_str()) != 0) {
                res = MeasureGdiFontGaspSupport(gdiProbeDc, rawName);
            }
            DeleteDC(gdiProbeDc);
        }
    }
    return res;
}

// Builds the installed font catalog strictly OUTSIDE g_catalogMutex with a thread-local
// reentrancy guard so GDI/DirectWrite hooks triggered by EnumFontFamiliesExW or DWriteCreateFactory
// can NEVER re-enter or self-deadlock g_catalogMutex!
// Keeps startup sub-10ms in every hooked process by deferring 15-region cmap probing until actually queried.
void EnsureCatalogLoaded(bool forceRefresh) {
    if (GetCatalogBuildDepth() > 0) return;

    if (!forceRefresh) {
        std::lock_guard<std::mutex> lock(g_catalogMutex);
        if (g_catalog.loaded) return;
    }

    ScopedCatalogBuildDepth buildGuard;
    InstalledFontCatalog fresh;
    HDC hdc = CreateCompatibleDC(nullptr);
    if (hdc) {
        LOGFONTW lf{};
        lf.lfCharSet = DEFAULT_CHARSET;
        EnumFontFamiliesExW(hdc, &lf, &EnumFontCatalogProc, reinterpret_cast<LPARAM>(&fresh), 0);
        DeleteDC(hdc);
    }

    AugmentCatalogWithDirectWriteLocalizedNames(fresh, /*computeRegions=*/false);

    // Ensure every bilingual alias of any installed GDI font also maps in lowerToCanonical,
    // lowerToIsMonospace & lowerToPitchFam
    std::vector<std::pair<std::wstring, std::wstring>> aliasAdds;
    for (const auto& kv : fresh.lowerToCanonical) {
        std::vector<std::wstring> als;
        CollectAliasesForLower(kv.first, als);
        const std::wstring canonLow = ToLowerW(kv.second);
        bool hasKnownMono = false;
        bool knownMono = false;
        auto mit = fresh.lowerToIsMonospace.find(kv.first);
        if (mit == fresh.lowerToIsMonospace.end()) mit = fresh.lowerToIsMonospace.find(canonLow);
        if (mit != fresh.lowerToIsMonospace.end()) { hasKnownMono = true; knownMono = mit->second; }
        uint8_t knownPf = 0u;
        auto pit = fresh.lowerToPitchFam.find(kv.first);
        if (pit == fresh.lowerToPitchFam.end()) pit = fresh.lowerToPitchFam.find(canonLow);
        if (pit != fresh.lowerToPitchFam.end()) knownPf = pit->second;
        for (const auto& a : als) {
            if (fresh.lowerToCanonical.find(a) == fresh.lowerToCanonical.end()) {
                aliasAdds.emplace_back(a, kv.second);
            }
            if (hasKnownMono && fresh.lowerToIsMonospace.find(a) == fresh.lowerToIsMonospace.end()) {
                fresh.lowerToIsMonospace.emplace(a, knownMono);
            }
            if (knownPf != 0u && fresh.lowerToPitchFam.find(a) == fresh.lowerToPitchFam.end()) {
                fresh.lowerToPitchFam.emplace(a, knownPf);
            }
        }
    }
    for (auto& p : aliasAdds) {
        fresh.lowerToCanonical.emplace(std::move(p.first), std::move(p.second));
    }

    // Deduplicate & sort displayNames case-insensitively
    std::sort(fresh.displayNames.begin(), fresh.displayNames.end(),
        [](const std::wstring& a, const std::wstring& b) {
            int cmp = _wcsicmp(a.c_str(), b.c_str());
            return cmp != 0 ? (cmp < 0) : (a < b);
        });
    fresh.displayNames.erase(
        std::unique(fresh.displayNames.begin(), fresh.displayNames.end(),
            [](const std::wstring& a, const std::wstring& b) {
                return _wcsicmp(a.c_str(), b.c_str()) == 0;
            }),
        fresh.displayNames.end());

    fresh.loaded = true;
    fresh.allRegionsLoaded = false;
    {
        std::lock_guard<std::mutex> lock(g_catalogMutex);
        if (forceRefresh || !g_catalog.loaded) {
            g_catalog = std::move(fresh);
        }
    }
}

// Populates 15-region cmap masks across ALL installed system fonts on demand.
// Called ONLY by Settings UI / CLI region font enumerators — NEVER by hooked app hot paths!
void EnsureAllCatalogRegionsLoaded(bool forceRefresh) {
    EnsureCatalogLoaded(forceRefresh);
    if (GetCatalogBuildDepth() > 0) return;

    std::unordered_map<std::wstring, std::wstring> lowerToCanonicalCopy;
    {
        std::lock_guard<std::mutex> lock(g_catalogMutex);
        if (!forceRefresh && g_catalog.allRegionsLoaded) return;
        lowerToCanonicalCopy = g_catalog.lowerToCanonical;
    }

    ScopedCatalogBuildDepth buildGuard;
    InstalledFontCatalog tmp;
    tmp.lowerToCanonical = lowerToCanonicalCopy;

    AugmentCatalogWithDirectWriteLocalizedNames(tmp, /*computeRegions=*/true);

    // Propagate regions across bilingual aliases
    for (const auto& kv : tmp.lowerToCanonical) {
        std::vector<std::wstring> als;
        CollectAliasesForLower(kv.first, als);
        const std::wstring canonLow = ToLowerW(kv.second);
        FontUnicodeRegionMask knownMask = 0u;
        auto rit = tmp.lowerToRegions.find(kv.first);
        if (rit != tmp.lowerToRegions.end()) knownMask = rit->second;
        if (knownMask == 0u) {
            auto cit = tmp.lowerToRegions.find(canonLow);
            if (cit != tmp.lowerToRegions.end()) knownMask = cit->second;
        }
        if (knownMask != 0u) {
            for (const auto& a : als) {
                if (tmp.lowerToRegions.find(a) == tmp.lowerToRegions.end()) {
                    tmp.lowerToRegions.emplace(a, knownMask);
                }
            }
        }
    }

    // Fill any remaining GDI-only faces via verified GDI GetGlyphIndicesW
    HDC gdiProbeDc = nullptr;
    for (const auto& kv : tmp.lowerToCanonical) {
        if (tmp.lowerToRegions.find(kv.first) != tmp.lowerToRegions.end()) continue;
        std::wstring canonLow = ToLowerW(kv.second);
        auto cit = tmp.lowerToRegions.find(canonLow);
        if (cit != tmp.lowerToRegions.end()) {
            tmp.lowerToRegions.emplace(kv.first, cit->second);
            continue;
        }
        if (!gdiProbeDc) gdiProbeDc = CreateCompatibleDC(nullptr);
        if (gdiProbeDc) {
            FontUnicodeRegionMask m = ComputeGdiFontRegionMask(gdiProbeDc, kv.second);
            if (m != 0u) {
                tmp.lowerToRegions.emplace(kv.first, m);
                tmp.lowerToRegions.emplace(canonLow, m);
            }
        }
    }
    if (gdiProbeDc) {
        DeleteDC(gdiProbeDc);
    }

    {
        std::lock_guard<std::mutex> lock(g_catalogMutex);
        if (g_catalog.loaded) {
            for (auto& kv : tmp.lowerToRegions) {
                g_catalog.lowerToRegions[kv.first] = kv.second;
            }
            g_catalog.allRegionsLoaded = true;
        }
    }
}

bool GetFileLastWriteTime(const std::wstring& path, ULONGLONG& outFt) {
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad) ||
        (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        return false;
    }
    outFt = (static_cast<ULONGLONG>(fad.ftLastWriteTime.dwHighDateTime) << 32) |
            static_cast<ULONGLONG>(fad.ftLastWriteTime.dwLowDateTime);
    return true;
}

bool WriteUtf8FileAtomic(const std::wstring& path, const std::string& content) {
    if (path.empty()) return false;
    size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        CreateDirectoryW(path.substr(0, slash).c_str(), nullptr);
    }

    wchar_t tmpSuffix[64]{};
    swprintf_s(tmpSuffix, L".tmp.%lu.%lu", GetCurrentProcessId(), GetCurrentThreadId());
    const std::wstring tmpPath = path + tmpSuffix;

    auto writeDirect = [&](const std::wstring& dst) -> bool {
        HANDLE hFile = CreateFileW(dst.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                                   CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hFile == INVALID_HANDLE_VALUE) return false;
        DWORD written = 0;
        const BOOL ok = WriteFile(hFile, content.data(), static_cast<DWORD>(content.size()), &written, nullptr);
        CloseHandle(hFile);
        return ok != FALSE && written == content.size();
    };

    if (writeDirect(tmpPath)) {
        GrantAppContainerReadExecuteAcl(tmpPath);
        if (MoveFileExW(tmpPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            GrantAppContainerReadExecuteAcl(path);
            return true;
        }
        DeleteFileW(tmpPath.c_str());
    }

    if (writeDirect(path)) {
        GrantAppContainerReadExecuteAcl(path);
        return true;
    }
    return false;
}

bool ReadUtf8FileAll(const std::wstring& path, std::string& out) {
    out.clear();
    HANDLE hFile = CreateFileW(path.c_str(), GENERIC_READ,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;

    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(hFile, &sz) || sz.QuadPart < 0 || sz.QuadPart > 4LL * 1024LL * 1024LL) {
        CloseHandle(hFile);
        return false;
    }

    out.resize(static_cast<size_t>(sz.QuadPart));
    if (!out.empty()) {
        DWORD read = 0;
        if (!ReadFile(hFile, out.data(), static_cast<DWORD>(out.size()), &read, nullptr) || read != out.size()) {
            CloseHandle(hFile);
            out.clear();
            return false;
        }
    }
    CloseHandle(hFile);
    return true;
}

std::string SerializeFontSubSettingsUtf8(const FontSubstitutionSettings& s) {
    std::wstring buf;
    buf.reserve(1024 + s.rules.size() * 128);

    auto appendSlotFallbackIni = [&](const std::wstring& prefix, const FontSlotFallbackPolicy& fb) {
        buf += prefix + L"FallbackToSystemDefault=" + std::wstring(fb.fallbackToSystemDefault ? L"1" : L"0") + L"\r\n";
        size_t rfOut = 0;
        for (const auto& rf : fb.regionFallbacks) {
            if (!EscapeIniValue(rf.font).empty()) ++rfOut;
        }
        buf += prefix + L"RegionFallbackCount=" + std::to_wstring(rfOut) + L"\r\n";
        size_t rfIdx = 0;
        for (const auto& rf : fb.regionFallbacks) {
            const std::wstring cleanFont = EscapeIniValue(rf.font);
            if (cleanFont.empty()) continue;
            buf += prefix + L"RegionFallback" + std::to_wstring(rfIdx++) + L"=" +
                   std::wstring(FontUnicodeRegionToIniKey(rf.region)) + L"=" + cleanFont + L"\r\n";
        }
    };

    buf += L"[General]\r\n";
    buf += L"Enabled=" + std::wstring(s.enabled ? L"1" : L"0") + L"\r\n";
    buf += L"RulesEnabled=" + std::wstring(s.rulesEnabled ? L"1" : L"0") + L"\r\n";
    buf += L"CommonStyleEnabled=" + std::wstring(s.commonStyleEnabled ? L"1" : L"0") + L"\r\n";
    buf += L"SansSerif=" + EscapeIniValue(s.sansSerifFont) + L"\r\n";
    appendSlotFallbackIni(L"SansSerif", s.sansFallback);
    buf += L"Serif=" + EscapeIniValue(s.serifFont) + L"\r\n";
    appendSlotFallbackIni(L"Serif", s.serifFallback);
    buf += L"FixedWidth=" + EscapeIniValue(s.fixedWidthFont) + L"\r\n";
    appendSlotFallbackIni(L"FixedWidth", s.fixedFallback);
    buf += L"RuleCount=" + std::to_wstring(s.rules.size()) + L"\r\n";

    buf += L"\r\n[WindowsUI]\r\n";
    buf += L"Enabled=" + std::wstring(s.winUi.enabled ? L"1" : L"0") + L"\r\n";
    for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
        const auto c = static_cast<WinUiFontComponent>(i);
        const std::wstring cKey = WinUiComponentToIniKey(c);
        buf += cKey + L"=" + EscapeIniValue(s.winUi.fonts[i]) + L"\r\n";
        const int szPt = ClampWinUiFontSizePt(s.winUi.fontSizesPt[i]);
        if (szPt > 0) {
            buf += cKey + L"SizePt=" + std::to_wstring(szPt) + L"\r\n";
        }
        appendSlotFallbackIni(cKey, s.winUi.fallbacks[i]);
    }

    for (size_t i = 0; i < s.rules.size(); ++i) {
        const auto& r = s.rules[i];
        buf += L"\r\n[Rule" + std::to_wstring(i) + L"]\r\n";
        buf += L"Target=" + EscapeIniValue(r.target) + L"\r\n";
        buf += L"FallbackToSystemDefault=" + std::wstring(r.fallbackToSystemDefault ? L"1" : L"0") + L"\r\n";
        buf += L"SourceCount=" + std::to_wstring(r.sources.size()) + L"\r\n";
        for (size_t j = 0; j < r.sources.size(); ++j) {
            buf += L"Source" + std::to_wstring(j) + L"=" + EscapeIniValue(r.sources[j]) + L"\r\n";
        }
        size_t rfOut = 0;
        for (const auto& rf : r.regionFallbacks) {
            const std::wstring cleanFont = EscapeIniValue(rf.font);
            if (!cleanFont.empty()) ++rfOut;
        }
        buf += L"RegionFallbackCount=" + std::to_wstring(rfOut) + L"\r\n";
        size_t rfIdx = 0;
        for (const auto& rf : r.regionFallbacks) {
            const std::wstring cleanFont = EscapeIniValue(rf.font);
            if (cleanFont.empty()) continue;
            buf += L"RegionFallback" + std::to_wstring(rfIdx++) + L"=" +
                   std::wstring(FontUnicodeRegionToIniKey(rf.region)) + L"=" + cleanFont + L"\r\n";
        }
    }
    return WideToUtf8(buf);
}

bool ParseFontSubSettingsUtf8(const std::string& raw, FontSubstitutionSettings& out) {
    out = FontSubstitutionSettings{};
    size_t start = 0;
    if (raw.size() >= 3 &&
        static_cast<uint8_t>(raw[0]) == 0xEF &&
        static_cast<uint8_t>(raw[1]) == 0xBB &&
        static_cast<uint8_t>(raw[2]) == 0xBF) {
        start = 3;
    }

    std::wstring text = Utf8ToWide(raw.substr(start));
    std::wstring curSection;
    size_t declaredRules = 0;
    bool hasRulesEnabledKey = false;

    auto ensureRuleSlot = [&](size_t idx) -> FontSubstitutionRule* {
        if (idx >= 512u) return nullptr;
        if (out.rules.size() <= idx) out.rules.resize(idx + 1u);
        return &out.rules[idx];
    };

    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find(L'\n', pos);
        std::wstring line = (nl == std::wstring::npos) ? text.substr(pos) : text.substr(pos, nl - pos);
        pos = (nl == std::wstring::npos) ? (text.size() + 1u) : (nl + 1u);

        if (!line.empty() && line.back() == L'\r') line.pop_back();
        line = TrimFontName(line);
        if (line.empty() || line[0] == L';' || line[0] == L'#') continue;

        if (line.front() == L'[' && line.back() == L']') {
            curSection = TrimFontName(line.substr(1, line.size() - 2));
            continue;
        }

        size_t eq = line.find(L'=');
        if (eq == std::wstring::npos) continue;
        std::wstring key = TrimFontName(line.substr(0, eq));
        std::wstring val = TrimFontName(line.substr(eq + 1));

        auto tryParseSlotFallbackKey = [&](const wchar_t* prefix, FontSlotFallbackPolicy& dst) -> bool {
            const size_t pLen = wcslen(prefix);
            if (key.size() <= pLen || _wcsnicmp(key.c_str(), prefix, pLen) != 0) return false;
            const std::wstring suffix = key.substr(pLen);
            if (_wcsicmp(suffix.c_str(), L"FallbackToSystemDefault") == 0) {
                dst.fallbackToSystemDefault = !(val == L"0" || _wcsicmp(val.c_str(), L"false") == 0);
                return true;
            }
            if (_wcsicmp(suffix.c_str(), L"RegionFallbackCount") == 0) {
                return true;
            }
            if (suffix.size() > 14 && _wcsnicmp(suffix.c_str(), L"RegionFallback", 14) == 0) {
                const size_t sep = val.find(L'=');
                if (sep != std::wstring::npos) {
                    std::wstring rKey = TrimFontName(val.substr(0, sep));
                    std::wstring rFont = TrimFontName(val.substr(sep + 1));
                    FontUnicodeRegion reg = FontUnicodeRegion::LatinBasic;
                    if (!rFont.empty() && ParseFontUnicodeRegionKey(rKey, reg)) {
                        dst.SetRegionFallbackFont(reg, rFont);
                    }
                }
                return true;
            }
            return false;
        };

        if (_wcsicmp(curSection.c_str(), L"General") == 0) {
            if (_wcsicmp(key.c_str(), L"Enabled") == 0) {
                out.enabled = (val == L"1" || _wcsicmp(val.c_str(), L"true") == 0);
            } else if (_wcsicmp(key.c_str(), L"RulesEnabled") == 0) {
                out.rulesEnabled = (val == L"1" || _wcsicmp(val.c_str(), L"true") == 0);
                hasRulesEnabledKey = true;
            } else if (_wcsicmp(key.c_str(), L"CommonStyleEnabled") == 0) {
                out.commonStyleEnabled = (val == L"1" || _wcsicmp(val.c_str(), L"true") == 0);
            } else if (_wcsicmp(key.c_str(), L"SansSerif") == 0) {
                out.sansSerifFont = val;
            } else if (_wcsicmp(key.c_str(), L"Serif") == 0) {
                out.serifFont = val;
            } else if (_wcsicmp(key.c_str(), L"FixedWidth") == 0) {
                out.fixedWidthFont = val;
            } else if (tryParseSlotFallbackKey(L"SansSerif", out.sansFallback) ||
                       tryParseSlotFallbackKey(L"Serif", out.serifFallback) ||
                       tryParseSlotFallbackKey(L"FixedWidth", out.fixedFallback)) {
                // Parsed common-style per-slot fallback policy
            } else if (_wcsicmp(key.c_str(), L"RuleCount") == 0) {
                long n = wcstol(val.c_str(), nullptr, 10);
                if (n > 0 && n <= 512) {
                    declaredRules = static_cast<size_t>(n);
                    if (out.rules.size() < declaredRules) out.rules.resize(declaredRules);
                }
            }
        } else if (_wcsicmp(curSection.c_str(), L"WindowsUI") == 0) {
            if (_wcsicmp(key.c_str(), L"Enabled") == 0) {
                out.winUi.enabled = (val == L"1" || _wcsicmp(val.c_str(), L"true") == 0);
            } else {
                bool handledSlotExtra = false;
                for (size_t ci = 0; ci < kWinUiFontComponentCount; ++ci) {
                    const auto comp = static_cast<WinUiFontComponent>(ci);
                    const wchar_t* cKey = WinUiComponentToIniKey(comp);
                    const std::wstring sizeKey = std::wstring(cKey) + L"SizePt";
                    if (_wcsicmp(key.c_str(), sizeKey.c_str()) == 0) {
                        out.winUi.fontSizesPt[ci] = ClampWinUiFontSizePt(static_cast<int>(wcstol(val.c_str(), nullptr, 10)));
                        handledSlotExtra = true;
                        break;
                    }
                    if (tryParseSlotFallbackKey(cKey, out.winUi.fallbacks[ci])) {
                        handledSlotExtra = true;
                        break;
                    }
                }
                if (!handledSlotExtra) {
                    WinUiFontComponent comp = WinUiFontComponent::SystemUi;
                    if (ParseWinUiComponentKey(key, comp)) {
                        out.winUi.At(comp) = val;
                    }
                }
            }
        } else if (curSection.size() > 4 && _wcsnicmp(curSection.c_str(), L"Rule", 4) == 0) {
            wchar_t* endPtr = nullptr;
            long rIdx = wcstol(curSection.c_str() + 4, &endPtr, 10);
            if (endPtr && *endPtr == L'\0' && rIdx >= 0 && rIdx < 512) {
                FontSubstitutionRule* rule = ensureRuleSlot(static_cast<size_t>(rIdx));
                if (!rule) continue;
                if (_wcsicmp(key.c_str(), L"Target") == 0) {
                    rule->target = val;
                } else if (_wcsicmp(key.c_str(), L"FallbackToSystemDefault") == 0) {
                    rule->fallbackToSystemDefault = !(val == L"0" || _wcsicmp(val.c_str(), L"false") == 0);
                } else if (key.size() > 14 && _wcsnicmp(key.c_str(), L"RegionFallback", 14) == 0 &&
                           _wcsicmp(key.c_str(), L"RegionFallbackCount") != 0) {
                    const size_t sep = val.find(L'=');
                    if (sep != std::wstring::npos) {
                        std::wstring rKey = TrimFontName(val.substr(0, sep));
                        std::wstring rFont = TrimFontName(val.substr(sep + 1));
                        FontUnicodeRegion reg = FontUnicodeRegion::LatinBasic;
                        if (!rFont.empty() && ParseFontUnicodeRegionKey(rKey, reg)) {
                            rule->SetRegionFallbackFont(reg, rFont);
                        }
                    }
                } else if (key.size() > 6 && _wcsnicmp(key.c_str(), L"Source", 6) == 0 &&
                           _wcsicmp(key.c_str(), L"SourceCount") != 0) {
                    wchar_t* sEnd = nullptr;
                    long sIdx = wcstol(key.c_str() + 6, &sEnd, 10);
                    if (sEnd && *sEnd == L'\0' && sIdx >= 0 && sIdx < 256 && !val.empty()) {
                        if (rule->sources.size() <= static_cast<size_t>(sIdx)) {
                            rule->sources.resize(static_cast<size_t>(sIdx) + 1u);
                        }
                        rule->sources[static_cast<size_t>(sIdx)] = val;
                    }
                }
            }
        }
    }

    if (declaredRules > 0 && out.rules.size() > declaredRules) {
        out.rules.resize(declaredRules);
    }
    // Compact any blank source entries inside rules
    for (auto& r : out.rules) {
        r.sources.erase(
            std::remove_if(r.sources.begin(), r.sources.end(),
                [](const std::wstring& s) { return TrimFontName(s).empty(); }),
            r.sources.end());
    }
    // Legacy INI migration (pre-v1.11.5 files without RulesEnabled=):
    // Keep rules enabled when the legacy file was active and had rules; keep unchecked when empty or disabled.
    if (!hasRulesEnabledKey) {
        out.rulesEnabled = out.enabled && !out.rules.empty();
    }
    return true;
}

// ============================================================================
// Runtime Compiled Substitution Table (Lock-free generation fast path for hooks)
// Priority Order (Strict):
//   1. Custom Font Group Rules (highest)
//   2. Windows UI System Font Replacement (middle)
//   3. Common Style Font Replacement (lowest)
// ============================================================================
// Strips up to two trailing Win32 weight/style suffixes (e.g. "jetendard medium" -> "jetendard",
// "nanumsquare bold italic" -> "nanumsquare", "malgun gothic semilight" -> "malgun gothic")
// so GDI/DirectWrite realized sub-family names still resolve their parent family's substitution policy.
std::wstring StripWeightStyleSuffixLower(const std::wstring& low) {
    static constexpr const wchar_t* kSuffixes[] = {
        L" extra bold", L" extra light", L" ultra bold", L" ultra light",
        L" semi bold", L" semi light", L" demi bold",
        L" extrabold", L" extralight", L" ultrabold", L" ultralight",
        L" semibold", L" semilight", L" demibold",
        L" regular", L" normal", L" medium", L" bold", L" light",
        L" thin", L" hairline", L" black", L" heavy",
        L" italic", L" oblique", L" condensed", L" narrow", L" extended"
    };
    std::wstring cur = TrimFontName(low);
    for (int pass = 0; pass < 2; ++pass) {
        bool stripped = false;
        for (const wchar_t* suf : kSuffixes) {
            const size_t slen = wcslen(suf);
            if (cur.size() > slen + 1u &&
                cur.compare(cur.size() - slen, slen, suf) == 0) {
                cur.resize(cur.size() - slen);
                cur = TrimFontName(cur);
                stripped = true;
                break;
            }
        }
        if (!stripped) break;
    }
    return cur;
}

// Canonical equivalence-class key for circular-reference graph analysis (case-insensitive + bilingual alias aware,
// e.g. "맑은 고딕" and "Malgun Gothic" always map to the exact same graph node, even for uninstalled names).
std::wstring CanonicalGraphFontKey(const std::wstring& fontName) {
    std::wstring trimmed = TrimFontName(fontName);
    if (trimmed.empty() || IsFontExcludedFromSubstitution(trimmed)) return {};
    std::wstring canon = ResolveCanonicalInstalledFontName(trimmed);
    const std::wstring& base = canon.empty() ? trimmed : canon;
    std::vector<std::wstring> aliases;
    CollectAliasesForLower(ToLowerW(base), aliases);
    if (aliases.empty()) return ToLowerW(base);
    return *std::min_element(aliases.begin(), aliases.end());
}

// Weight-stripped base family graph key (e.g. "Noto Sans KR Medium" -> "noto sans kr") so weight sub-family
// companion fallbacks and cross-rule cycles are caught consistently with runtime StripWeightStyleSuffixLower.
std::wstring CanonicalBaseGraphFontKey(const std::wstring& fontName) {
    std::wstring key = CanonicalGraphFontKey(fontName);
    if (key.empty()) return {};
    std::wstring stripped = StripWeightStyleSuffixLower(key);
    if (stripped.empty() || stripped == key) return key;
    std::wstring baseKey = CanonicalGraphFontKey(stripped);
    return baseKey.empty() ? stripped : baseKey;
}

FontSubCycleReport AnalyzeFontSubstitutionCyclesImpl(
    const FontSubstitutionSettings& settings,
    const std::wstring* nativeFontsOverride = nullptr)
{
    FontSubCycleReport report{};
    const size_t n = settings.rules.size();
    report.ruleTargetBlocked.assign(n, false);
    report.ruleBlockedSources.resize(n);

    auto addUniqueBlockedSource = [&](size_t ruleIdx, const std::wstring& srcDisp) {
        if (ruleIdx >= n) return;
        std::wstring sk = CanonicalGraphFontKey(srcDisp);
        if (sk.empty()) return;
        auto& vec = report.ruleBlockedSources[ruleIdx];
        for (const auto& existing : vec) {
            if (CanonicalGraphFontKey(existing) == sk) return;
        }
        vec.push_back(TrimFontName(srcDisp));
    };

    std::vector<std::wstring> ruleTargetDisp(n);
    std::vector<std::wstring> ruleTargetKey(n);
    for (size_t i = 0; i < n; ++i) {
        ruleTargetDisp[i] = TrimFontName(settings.rules[i].target);
        ruleTargetKey[i]  = CanonicalGraphFontKey(ruleTargetDisp[i]);
    }

    // First-rule-wins map from canonical source key -> owning rule index (matches CompileSettings semantics).
    std::unordered_map<std::wstring, size_t> sourceKeyToRuleIdx;
    sourceKeyToRuleIdx.reserve(n * 3u);

    auto findRuleForKey = [&](const std::wstring& key, bool* outViaBaseStrip = nullptr) -> const size_t* {
        if (outViaBaseStrip) *outViaBaseStrip = false;
        if (key.empty() || sourceKeyToRuleIdx.empty()) return nullptr;
        auto it = sourceKeyToRuleIdx.find(key);
        if (it != sourceKeyToRuleIdx.end()) return &it->second;
        std::wstring stripped = StripWeightStyleSuffixLower(key);
        if (!stripped.empty() && stripped != key) {
            std::wstring baseKey = CanonicalGraphFontKey(stripped);
            if (!baseKey.empty()) {
                auto it2 = sourceKeyToRuleIdx.find(baseKey);
                if (it2 != sourceKeyToRuleIdx.end()) {
                    if (outViaBaseStrip) *outViaBaseStrip = true;
                    return &it2->second;
                }
            }
        }
        return nullptr;
    };

    // Pass 1A: Populate source ownership table FIRST across all rules so self-loop rules can
    // inspect whether their region fallbacks are valid & cycle-free before deciding SelfCycle!
    for (size_t i = 0; i < n; ++i) {
        const auto& r = settings.rules[i];
        for (const auto& sRaw : r.sources) {
            std::wstring sKey = CanonicalGraphFontKey(TrimFontName(sRaw));
            if (sKey.empty()) continue;
            if (sourceKeyToRuleIdx.find(sKey) == sourceKeyToRuleIdx.end()) {
                sourceKeyToRuleIdx.emplace(sKey, i);
            }
        }
    }

    // Helper: returns true iff a Custom Rule's configured region fallback is non-empty, not excluded,
    // differs from the rule's own target and ALL of its own sources, and does not immediately loop back
    // to the rule's own target through another rule.
    auto isValidDifferingRegionFallbackForRule = [&](size_t ruleIdx, const FontRegionFallback& rf) -> bool {
        const auto& r = settings.rules[ruleIdx];
        const std::wstring fbDisp = TrimFontName(rf.font);
        const std::wstring fbKey  = CanonicalGraphFontKey(fbDisp);
        if (fbKey.empty() || IsFontExcludedFromSubstitution(fbDisp)) return false;

        const std::wstring ruleTargetBaseKey = CanonicalBaseGraphFontKey(ruleTargetDisp[ruleIdx]);
        const std::wstring fbBaseKey         = CanonicalBaseGraphFontKey(fbDisp);
        if (!ruleTargetKey[ruleIdx].empty() &&
            (fbKey == ruleTargetKey[ruleIdx] || (!ruleTargetBaseKey.empty() && fbBaseKey == ruleTargetBaseKey))) {
            return false;
        }
        for (const auto& sRaw : r.sources) {
            const std::wstring sKey = CanonicalGraphFontKey(TrimFontName(sRaw));
            if (!sKey.empty() && sKey == fbKey) return false;
        }
        // Check that following another rule j != ruleIdx does not cycle back to ruleIdx's target
        const size_t* pFbRule = findRuleForKey(fbKey);
        if (pFbRule && *pFbRule != ruleIdx) {
            size_t curRule = *pFbRule;
            std::unordered_set<size_t> seen;
            for (size_t step = 0; step <= n + 1u; ++step) {
                if (!seen.insert(curRule).second) return false;
                if (ruleTargetKey[curRule].empty()) break;
                if (!ruleTargetKey[ruleIdx].empty() &&
                    (ruleTargetKey[curRule] == ruleTargetKey[ruleIdx] ||
                     (!ruleTargetBaseKey.empty() && CanonicalBaseGraphFontKey(ruleTargetDisp[curRule]) == ruleTargetBaseKey))) {
                    return false;
                }
                const size_t* pNxt = findRuleForKey(ruleTargetKey[curRule]);
                if (!pNxt || *pNxt == curRule) break;
                curRule = *pNxt;
            }
        }
        return true;
    };

    // Pass 1B: Detect same-rule self-cycles (A -> A).
    // When a rule maps a source font to itself (e.g. NanumMyeongjo -> NanumMyeongjo) AND configures
    // AT LEAST ONE valid differing major-region replacement font, the rule is RESOLVED cleanly:
    // configured regions use their assigned fonts while all remaining regions keep the original font
    // with ZERO infinite recursion! Only when NO valid differing region font is configured is the
    // self-matching source blocked with a SelfCycle warning.
    for (size_t i = 0; i < n; ++i) {
        const auto& r = settings.rules[i];
        if (r.sources.empty() || ruleTargetKey[i].empty()) continue;

        size_t validSrcCount = 0;
        size_t selfSrcCount  = 0;
        std::wstring firstSelfDisp;
        std::vector<std::wstring> selfSrcDisps;

        for (const auto& sRaw : r.sources) {
            std::wstring sDisp = TrimFontName(sRaw);
            std::wstring sKey  = CanonicalGraphFontKey(sDisp);
            if (sKey.empty()) continue;
            ++validSrcCount;

            if (sKey == ruleTargetKey[i]) {
                ++selfSrcCount;
                if (firstSelfDisp.empty()) firstSelfDisp = sDisp;
                selfSrcDisps.push_back(sDisp);
            }
        }

        if (selfSrcCount > 0) {
            bool hasValidRegionOverride = false;
            for (const auto& rf : r.regionFallbacks) {
                if (isValidDifferingRegionFallbackForRule(i, rf)) {
                    hasValidRegionOverride = true;
                    break;
                }
            }
            if (!hasValidRegionOverride) {
                for (const auto& sDisp : selfSrcDisps) {
                    addUniqueBlockedSource(i, sDisp);
                }
                FontSubCycleIssue iss{};
                iss.kind            = FontSubCycleKind::SelfCycle;
                iss.blocksAtRuntime = true;
                iss.ruleIndex       = i;
                iss.offendingFont   = ruleTargetDisp[i];
                iss.cycleChainText  = firstSelfDisp + L" \u2192 " + ruleTargetDisp[i];
                iss.involvedRuleIndices.push_back(i);
                report.issues.push_back(std::move(iss));
                if (validSrcCount > 0 && selfSrcCount == validSrcCount) {
                    report.ruleTargetBlocked[i] = true;
                }
            }
        }
    }

    auto findMatchingSourceInRule = [&](size_t ruleIdx, const std::wstring& targetKey) -> std::wstring {
        if (ruleIdx >= n) return {};
        std::wstring firstNonEmpty;
        std::wstring baseMatch;
        const std::wstring targetBase = targetKey.empty() ? std::wstring{} : CanonicalBaseGraphFontKey(targetKey);
        for (const auto& sRaw : settings.rules[ruleIdx].sources) {
            std::wstring sDisp = TrimFontName(sRaw);
            if (sDisp.empty()) continue;
            if (firstNonEmpty.empty()) firstNonEmpty = sDisp;
            if (!targetKey.empty()) {
                const std::wstring sk = CanonicalGraphFontKey(sDisp);
                if (sk == targetKey) return sDisp;
                if (baseMatch.empty() && !targetBase.empty() && sk == targetBase) baseMatch = sDisp;
            }
        }
        return !baseMatch.empty() ? baseMatch : firstNonEmpty;
    };

    // Pass 2: Walk directed edges (rule[i].target -> rule[j] owning that font or its weight-stripped base) to detect:
    //  - RuleCycle (cycle returns directly to rule i)
    //  - LeadsIntoCycle (path enters a downstream cycle or pure self-cycle)
    //  - ChainedTargetNotice (acyclic cross-rule chain A -> B -> C)
    for (size_t i = 0; i < n; ++i) {
        if (report.ruleTargetBlocked[i]) continue;
        if (settings.rules[i].sources.empty() || ruleTargetKey[i].empty()) continue;

        std::vector<size_t>       visitedRules;
        std::vector<std::wstring> edgeTargets;
        visitedRules.push_back(i);
        edgeTargets.push_back(ruleTargetDisp[i]);

        std::wstring curKey = ruleTargetKey[i];
        bool foundCycle = false;
        bool stoppedOnEmptyTarget = false;

        for (size_t step = 0; step <= n + 1u; ++step) {
            bool viaBaseStrip = false;
            const size_t* pNext = findRuleForKey(curKey, &viaBaseStrip);
            if (!pNext) {
                break;
            }
            const size_t nextIdx = *pNext;

            // If we hit rule i itself:
            if (nextIdx == i) {
                if (visitedRules.size() == 1u) {
                    // Partial self-cycle (e.g. { Helvetica, Arial } -> Arial) was already reported in Pass 1,
                    // and single-rule weight promotion (e.g. { Noto Sans KR } -> Noto Sans KR Medium) terminates cleanly.
                    break;
                }
                const std::wstring entrySrc = findMatchingSourceInRule(i, curKey);
                std::wstring chain = entrySrc;
                for (const auto& e : edgeTargets) {
                    chain += L" \u2192 " + e;
                }
                FontSubCycleIssue iss{};
                iss.kind                = FontSubCycleKind::RuleCycle;
                iss.blocksAtRuntime     = true;
                iss.ruleIndex           = i;
                iss.offendingFont       = ruleTargetDisp[i];
                iss.cycleChainText      = std::move(chain);
                iss.involvedRuleIndices = visitedRules;
                report.issues.push_back(std::move(iss));
                report.ruleTargetBlocked[i] = true;
                if (!entrySrc.empty()) addUniqueBlockedSource(i, entrySrc);
                foundCycle = true;
                break;
            }

            // Did we re-enter an already visited downstream rule (lollipop / entry into cycle)?
            auto visIt = std::find(visitedRules.begin(), visitedRules.end(), nextIdx);
            if (visIt != visitedRules.end()) {
                // If the tail rule `nextIdx == visitedRules.back()` is a self-same rule cleanly resolved
                // via differing region overrides (NOT blocked), the chain terminates safely at its target!
                if (nextIdx == visitedRules.back() && !report.ruleTargetBlocked[nextIdx]) {
                    break;
                }
                const std::wstring entrySrc = findMatchingSourceInRule(i, L"");
                std::wstring chain = entrySrc;
                for (const auto& e : edgeTargets) {
                    chain += L" \u2192 " + e;
                }
                FontSubCycleIssue iss{};
                iss.kind                = FontSubCycleKind::LeadsIntoCycle;
                iss.blocksAtRuntime     = true;
                iss.ruleIndex           = i;
                iss.offendingFont       = ruleTargetDisp[i];
                iss.cycleChainText      = std::move(chain);
                iss.involvedRuleIndices = visitedRules;
                report.issues.push_back(std::move(iss));
                report.ruleTargetBlocked[i] = true;
                for (const auto& sRaw : settings.rules[i].sources) {
                    addUniqueBlockedSource(i, sRaw);
                }
                foundCycle = true;
                break;
            }

            // Downstream rule has an empty/excluded target (terminates at system default)
            if (ruleTargetKey[nextIdx].empty()) {
                stoppedOnEmptyTarget = true;
                visitedRules.push_back(nextIdx);
                break;
            }

            visitedRules.push_back(nextIdx);
            edgeTargets.push_back(ruleTargetDisp[nextIdx]);
            curKey = ruleTargetKey[nextIdx];
        }

        if (!foundCycle && visitedRules.size() >= 2u) {
            const std::wstring entrySrc = findMatchingSourceInRule(i, L"");
            std::wstring chain = entrySrc;
            for (const auto& e : edgeTargets) {
                chain += L" \u2192 " + e;
            }
            if (stoppedOnEmptyTarget) {
                chain += L" \u2192 (system default)";
            }
            FontSubCycleIssue iss{};
            iss.kind                = FontSubCycleKind::ChainedTargetNotice;
            iss.blocksAtRuntime     = false;
            iss.ruleIndex           = i;
            iss.offendingFont       = ruleTargetDisp[i];
            iss.cycleChainText      = std::move(chain);
            iss.involvedRuleIndices = visitedRules;
            report.issues.push_back(std::move(iss));
        }
    }

    // Prepare authentic native OS Windows UI fonts for cross-tier Tier 2 analysis (runs even when n == 0!)
    std::wstring nativeFonts[kWinUiFontComponentCount];
    if (nativeFontsOverride) {
        for (size_t ci = 0; ci < kWinUiFontComponentCount; ++ci) {
            nativeFonts[ci] = TrimFontName(nativeFontsOverride[ci]);
            if (nativeFonts[ci].empty()) nativeFonts[ci] = L"Segoe UI";
        }
    } else if (!NativeRegistryGuard::TryLoadBackedUpNativeWinUiFonts(nativeFonts, nullptr, nullptr)) {
        QueryNativeWinUiComponentFonts(nativeFonts);
    }

    // Collect canonical source keys owned by each WinUI component (matches TryClassifyWinUiDirectComponent).
    std::unordered_set<std::wstring> winUiSourceKeys[kWinUiFontComponentCount];
    std::wstring winUiPrimarySourceDisp[kWinUiFontComponentCount];
    {
        auto addWinUiSrc = [&](WinUiFontComponent comp, const std::wstring& face) {
            std::wstring key = CanonicalGraphFontKey(face);
            if (!key.empty()) {
                winUiSourceKeys[static_cast<size_t>(comp)].insert(key);
            }
        };
        for (size_t ci = 0; ci < kWinUiFontComponentCount; ++ci) {
            const auto comp = static_cast<WinUiFontComponent>(ci);
            winUiPrimarySourceDisp[ci] = nativeFonts[ci];
            addWinUiSrc(comp, nativeFonts[ci]);
        }
        static constexpr const wchar_t* kSysUiBuiltins[] = {
            L"Segoe UI", L"Segoe UI Variable", L"Segoe UI Variable Text",
            L"Malgun Gothic", L"Yu Gothic UI", L"Meiryo UI",
            L"Microsoft YaHei UI", L"Microsoft JhengHei UI"
        };
        for (const wchar_t* f : kSysUiBuiltins) addWinUiSrc(WinUiFontComponent::SystemUi, f);
        static constexpr const wchar_t* kMsgBuiltins[] = {
            L"MS Shell Dlg", L"MS Shell Dlg 2", L"MS Sans Serif", L"Microsoft Sans Serif", L"Tahoma"
        };
        for (const wchar_t* f : kMsgBuiltins) addWinUiSrc(WinUiFontComponent::Message, f);
        addWinUiSrc(WinUiFontComponent::Caption, L"Segoe UI Variable Display");
        addWinUiSrc(WinUiFontComponent::Status,  L"Segoe UI Variable Small");
    }

    const bool rulesActiveForCrossTier = settings.rulesEnabled && n > 0;
    auto findRuleChainText = [&](size_t ruleIdx) -> std::wstring {
        for (const auto& iss : report.issues) {
            if (iss.blocksAtRuntime && iss.ownerTier == FontSubOwnerTier::CustomRule &&
                !iss.isRegionFallback && iss.ruleIndex == ruleIdx) {
                return iss.cycleChainText;
            }
        }
        return {};
    };

    // Pass 3: Tier 2 (Windows UI System Fonts) slot-level cycle checks (runs even when n == 0!)
    //   3A. Configured target hits a cycle-blocked Tier 1 rule (LeadsIntoCycle)
    //   3B. Cross-tier Tier 2 <-> Tier 1 cycle: OS component font -> configured target -> Tier 1 Rule(s) -> OS component font!
    std::wstring winUiEffDisp[kWinUiFontComponentCount];
    std::wstring winUiEffKey[kWinUiFontComponentCount];
    for (size_t ci = 0; ci < kWinUiFontComponentCount; ++ci) {
        const auto comp = static_cast<WinUiFontComponent>(ci);
        const std::wstring cfgDisp = TrimFontName(settings.winUi.fonts[ci]);
        const std::wstring cfgKey  = CanonicalGraphFontKey(cfgDisp);
        winUiEffDisp[ci] = cfgDisp;
        winUiEffKey[ci]  = cfgKey;
        if (cfgKey.empty()) continue;

        if (rulesActiveForCrossTier) {
            // Walk active Tier 1 rules starting from configured target
            std::wstring curKey = cfgKey;
            std::wstring curDisp = cfgDisp;
            std::vector<size_t> walkedRules;
            std::vector<std::wstring> walkedNames{ cfgDisp };
            std::unordered_set<size_t> seenRules;
            bool blockedHere = false;

            // Check if component's native OS source directly hits a cycle-blocked Tier 1 rule
            for (const auto& osKey : winUiSourceKeys[ci]) {
                if (const size_t* pOsR = findRuleForKey(osKey)) {
                    if (report.ruleTargetBlocked[*pOsR]) {
                        report.winUiSlotBlocked[ci] = true;
                        winUiEffDisp[ci].clear();
                        winUiEffKey[ci].clear();
                        std::wstring ch = findRuleChainText(*pOsR);
                        if (ch.empty()) ch = winUiPrimarySourceDisp[ci] + L" \u2192 " + cfgDisp;
                        FontSubCycleIssue iss{};
                        iss.kind                = FontSubCycleKind::LeadsIntoCycle;
                        iss.ownerTier           = FontSubOwnerTier::WinUiComponent;
                        iss.winUiComponent      = comp;
                        iss.blocksAtRuntime     = true;
                        iss.offendingFont       = cfgDisp;
                        iss.cycleChainText      = std::move(ch);
                        iss.involvedRuleIndices = { *pOsR };
                        report.issues.push_back(std::move(iss));
                        blockedHere = true;
                        break;
                    }
                }
            }
            if (blockedHere) continue;

            const bool cfgIsAlreadyOwnSource = (winUiSourceKeys[ci].find(cfgKey) != winUiSourceKeys[ci].end());
            for (size_t step = 0; step <= n + 1u; ++step) {
                const size_t* pR = findRuleForKey(curKey);
                if (!pR) break;
                const size_t rIdx = *pR;
                if (report.ruleTargetBlocked[rIdx]) {
                    report.winUiSlotBlocked[ci] = true;
                    winUiEffDisp[ci].clear();
                    winUiEffKey[ci].clear();
                    walkedRules.push_back(rIdx);
                    std::wstring ch = findRuleChainText(rIdx);
                    if (ch.empty()) ch = cfgDisp + L" \u2192 " + ruleTargetDisp[rIdx];
                    FontSubCycleIssue iss{};
                    iss.kind                = FontSubCycleKind::LeadsIntoCycle;
                    iss.ownerTier           = FontSubOwnerTier::WinUiComponent;
                    iss.winUiComponent      = comp;
                    iss.blocksAtRuntime     = true;
                    iss.offendingFont       = cfgDisp;
                    iss.cycleChainText      = std::move(ch);
                    iss.involvedRuleIndices = std::move(walkedRules);
                    report.issues.push_back(std::move(iss));
                    blockedHere = true;
                    break;
                }
                if (!seenRules.insert(rIdx).second) {
                    report.winUiSlotBlocked[ci] = true;
                    winUiEffDisp[ci].clear();
                    winUiEffKey[ci].clear();
                    std::wstring ch = winUiPrimarySourceDisp[ci];
                    for (const auto& wn : walkedNames) ch += L" \u2192 " + wn;
                    FontSubCycleIssue iss{};
                    iss.kind                = FontSubCycleKind::CrossTierCycle;
                    iss.ownerTier           = FontSubOwnerTier::WinUiComponent;
                    iss.winUiComponent      = comp;
                    iss.blocksAtRuntime     = true;
                    iss.offendingFont       = cfgDisp;
                    iss.cycleChainText      = std::move(ch);
                    iss.involvedRuleIndices = std::move(walkedRules);
                    report.issues.push_back(std::move(iss));
                    blockedHere = true;
                    break;
                }
                walkedRules.push_back(rIdx);
                if (ruleTargetKey[rIdx].empty()) {
                    curDisp.clear();
                    curKey.clear();
                    break;
                }
                curDisp = ruleTargetDisp[rIdx];
                curKey  = ruleTargetKey[rIdx];
                walkedNames.push_back(curDisp);

                // Cross-tier loop back into this WinUI component's own OS source face(s)!
                if (!cfgIsAlreadyOwnSource && winUiSourceKeys[ci].find(curKey) != winUiSourceKeys[ci].end()) {
                    report.winUiSlotBlocked[ci] = true;
                    winUiEffDisp[ci].clear();
                    winUiEffKey[ci].clear();
                    std::wstring ch = curDisp;
                    for (const auto& wn : walkedNames) ch += L" \u2192 " + wn;
                    FontSubCycleIssue iss{};
                    iss.kind                = FontSubCycleKind::CrossTierCycle;
                    iss.ownerTier           = FontSubOwnerTier::WinUiComponent;
                    iss.winUiComponent      = comp;
                    iss.blocksAtRuntime     = true;
                    iss.offendingFont       = cfgDisp;
                    iss.cycleChainText      = std::move(ch);
                    iss.involvedRuleIndices = std::move(walkedRules);
                    report.issues.push_back(std::move(iss));
                    blockedHere = true;
                    break;
                }
            }
            if (!blockedHere) {
                winUiEffDisp[ci] = curDisp;
                winUiEffKey[ci]  = curKey;
            }
        }
    }

    // Pass 4: Tier 3 (Common Style) slot-level cycle checks (runs even when n == 0!)
    //   4A. Configured Common Style target hits a cycle-blocked Tier 1 rule (LeadsIntoCycle)
    //   4B. Cross-tier Tier 3 <-> Tier 1 cycle: style[s] -> T -> Tier 1 Rule(s) -> F (where style(F) == style[s], F != T)
    //   4C. Cross-style Tier 3 <-> Tier 3 cycle: e.g. SansSerif=Georgia(Serif) & Serif=Arial(SansSerif),
    //       or 3-way SansSerif->Serif->FixedWidth->SansSerif, or lollipop entering a 2-style cycle!
    static constexpr SaeotFontGenericStyle kCommonStyles[3] = {
        SaeotFontGenericStyle::SansSerif,
        SaeotFontGenericStyle::Serif,
        SaeotFontGenericStyle::FixedWidth
    };
    static constexpr const wchar_t* kCommonStyleLabels[3] = {
        L"Sans-serif", L"Serif", L"Fixed-width"
    };
    const std::wstring* commonRawPtrs[3] = {
        &settings.sansSerifFont, &settings.serifFont, &settings.fixedWidthFont
    };
    std::wstring commonCfgDisp[3];
    std::wstring commonEffDisp[3];
    std::wstring commonEffKey[3];

    for (int s = 0; s < 3; ++s) {
        commonCfgDisp[s] = TrimFontName(*commonRawPtrs[s]);
        const std::wstring cfgKey = CanonicalGraphFontKey(commonCfgDisp[s]);
        commonEffDisp[s] = commonCfgDisp[s];
        commonEffKey[s]  = cfgKey;
        if (cfgKey.empty()) continue;

        if (rulesActiveForCrossTier) {
            std::wstring curKey = cfgKey;
            std::wstring curDisp = commonCfgDisp[s];
            std::vector<size_t> walkedRules;
            std::vector<std::wstring> walkedNames{ commonCfgDisp[s] };
            std::unordered_set<size_t> seenRules;
            bool blockedHere = false;

            for (size_t step = 0; step <= n + 1u; ++step) {
                const size_t* pR = findRuleForKey(curKey);
                if (!pR) break;
                const size_t rIdx = *pR;
                if (report.ruleTargetBlocked[rIdx]) {
                    report.commonSlotBlocked[s] = true;
                    commonEffDisp[s].clear();
                    commonEffKey[s].clear();
                    walkedRules.push_back(rIdx);
                    std::wstring ch = findRuleChainText(rIdx);
                    if (ch.empty()) ch = commonCfgDisp[s] + L" \u2192 " + ruleTargetDisp[rIdx];
                    FontSubCycleIssue iss{};
                    iss.kind                = FontSubCycleKind::LeadsIntoCycle;
                    iss.ownerTier           = FontSubOwnerTier::CommonStyle;
                    iss.commonStyleIndex    = s;
                    iss.blocksAtRuntime     = true;
                    iss.offendingFont       = commonCfgDisp[s];
                    iss.cycleChainText      = std::move(ch);
                    iss.involvedRuleIndices = std::move(walkedRules);
                    report.issues.push_back(std::move(iss));
                    blockedHere = true;
                    break;
                }
                if (!seenRules.insert(rIdx).second) {
                    report.commonSlotBlocked[s] = true;
                    commonEffDisp[s].clear();
                    commonEffKey[s].clear();
                    std::wstring ch = std::wstring(kCommonStyleLabels[s]);
                    for (const auto& wn : walkedNames) ch += L" \u2192 " + wn;
                    FontSubCycleIssue iss{};
                    iss.kind                = FontSubCycleKind::CrossTierCycle;
                    iss.ownerTier           = FontSubOwnerTier::CommonStyle;
                    iss.commonStyleIndex    = s;
                    iss.blocksAtRuntime     = true;
                    iss.offendingFont       = commonCfgDisp[s];
                    iss.cycleChainText      = std::move(ch);
                    iss.involvedRuleIndices = std::move(walkedRules);
                    report.issues.push_back(std::move(iss));
                    blockedHere = true;
                    break;
                }
                walkedRules.push_back(rIdx);
                if (ruleTargetKey[rIdx].empty()) {
                    curDisp.clear();
                    curKey.clear();
                    break;
                }
                curDisp = ruleTargetDisp[rIdx];
                curKey  = ruleTargetKey[rIdx];
                walkedNames.push_back(curDisp);

                // Cross-tier loop: Common Style [s] -> target -> Tier 1 rule(s) -> font classified back in style [s]!
                if (!AreSameFontFamilyByAlias(curDisp, commonCfgDisp[s]) &&
                    ClassifyFontGenericStyle(curDisp, 0u) == kCommonStyles[s]) {
                    report.commonSlotBlocked[s] = true;
                    commonEffDisp[s].clear();
                    commonEffKey[s].clear();
                    std::wstring ch = std::wstring(kCommonStyleLabels[s]);
                    for (const auto& wn : walkedNames) ch += L" \u2192 " + wn;
                    ch += L" (" + std::wstring(kCommonStyleLabels[s]) + L")";
                    FontSubCycleIssue iss{};
                    iss.kind                = FontSubCycleKind::CrossTierCycle;
                    iss.ownerTier           = FontSubOwnerTier::CommonStyle;
                    iss.commonStyleIndex    = s;
                    iss.blocksAtRuntime     = true;
                    iss.offendingFont       = commonCfgDisp[s];
                    iss.cycleChainText      = std::move(ch);
                    iss.involvedRuleIndices = std::move(walkedRules);
                    report.issues.push_back(std::move(iss));
                    blockedHere = true;
                    break;
                }
            }
            if (!blockedHere) {
                commonEffDisp[s] = curDisp;
                commonEffKey[s]  = curKey;
            }
        }
    }

    // 4C: Detect cross-style cycles among the 3 Common Style slots (Sans-serif <-> Serif <-> Fixed-width)
    int commonDestSlot[3] = { -1, -1, -1 };
    for (int s = 0; s < 3; ++s) {
        if (report.commonSlotBlocked[s] || commonEffDisp[s].empty()) continue;
        const SaeotFontGenericStyle destStyle = ClassifyFontGenericStyle(commonEffDisp[s], 0u);
        int destIdx = -1;
        if (destStyle == SaeotFontGenericStyle::SansSerif)       destIdx = 0;
        else if (destStyle == SaeotFontGenericStyle::Serif)      destIdx = 1;
        else if (destStyle == SaeotFontGenericStyle::FixedWidth) destIdx = 2;
        if (destIdx != -1 && destIdx != s &&
            !report.commonSlotBlocked[destIdx] && !commonEffDisp[destIdx].empty()) {
            commonDestSlot[s] = destIdx;
        }
    }
    bool crossStyleBlocked[3] = { false, false, false };
    std::wstring crossStyleChain[3];
    for (int s = 0; s < 3; ++s) {
        if (commonDestSlot[s] == -1) continue;
        std::vector<int> visited;
        visited.push_back(s);
        std::wstring chain = std::wstring(kCommonStyleLabels[s]) + L" \u2192 " + commonEffDisp[s];
        int cur = commonDestSlot[s];
        for (int step = 0; step < 4 && cur != -1; ++step) {
            if (std::find(visited.begin(), visited.end(), cur) != visited.end()) {
                chain += L" (" + std::wstring(kCommonStyleLabels[cur]) + L")";
                crossStyleBlocked[s] = true;
                crossStyleChain[s]   = std::move(chain);
                break;
            }
            visited.push_back(cur);
            chain += L" (" + std::wstring(kCommonStyleLabels[cur]) + L") \u2192 " + commonEffDisp[cur];
            cur = commonDestSlot[cur];
        }
    }
    for (int s = 0; s < 3; ++s) {
        if (crossStyleBlocked[s]) {
            report.commonSlotBlocked[s] = true;
            commonEffDisp[s].clear();
            commonEffKey[s].clear();
            FontSubCycleIssue iss{};
            iss.kind             = FontSubCycleKind::CrossTierCycle;
            iss.ownerTier        = FontSubOwnerTier::CommonStyle;
            iss.commonStyleIndex = s;
            iss.blocksAtRuntime  = true;
            iss.offendingFont    = commonCfgDisp[s];
            iss.cycleChainText   = std::move(crossStyleChain[s]);
            report.issues.push_back(std::move(iss));
        }
    }

    // Build active non-blocked Tier 2 WinUI direct-face -> effective target map so companion fallbacks
    // across Tier 1 / Tier 2 / Tier 3 cannot loop back through an active Tier 2 WinUI slot!
    std::unordered_map<std::wstring, std::pair<std::wstring, std::wstring>> activeWinUiFaceToTarget;
    if (settings.winUi.enabled) {
        for (size_t ci = 0; ci < kWinUiFontComponentCount; ++ci) {
            if (report.winUiSlotBlocked[ci] || winUiEffKey[ci].empty()) continue;
            for (const auto& srcKey : winUiSourceKeys[ci]) {
                if (srcKey == winUiEffKey[ci]) continue;
                if (activeWinUiFaceToTarget.find(srcKey) == activeWinUiFaceToTarget.end()) {
                    activeWinUiFaceToTarget.emplace(srcKey, std::make_pair(winUiEffKey[ci], winUiEffDisp[ci]));
                }
            }
        }
    }

    // Pass 5: Detect missing-region / global-region companion fallback self-loops, own-source conflicts,
    //         and cross-rule / cross-tier cycles for Tier 1 Custom Rules!
    for (size_t i = 0; i < n; ++i) {
        const auto& r = settings.rules[i];
        if (r.regionFallbacks.empty()) continue;
        const std::wstring ruleTargetBaseKey = CanonicalBaseGraphFontKey(ruleTargetDisp[i]);

        for (const auto& rf : r.regionFallbacks) {
            std::wstring fbDisp    = TrimFontName(rf.font);
            std::wstring fbKey     = CanonicalGraphFontKey(fbDisp);
            std::wstring fbBaseKey = CanonicalBaseGraphFontKey(fbDisp);
            if (fbKey.empty()) continue;

            // 5A: Region fallback equals this rule's own target font or its base weight family (pointless self-loop)
            if (!ruleTargetKey[i].empty() &&
                (fbKey == ruleTargetKey[i] || (!ruleTargetBaseKey.empty() && fbBaseKey == ruleTargetBaseKey))) {
                FontSubCycleIssue iss{};
                iss.kind             = FontSubCycleKind::RegionFallbackSelf;
                iss.blocksAtRuntime  = true;
                iss.ruleIndex        = i;
                iss.isRegionFallback = true;
                iss.region           = rf.region;
                iss.offendingFont    = fbDisp;
                iss.cycleChainText   = ruleTargetDisp[i] + L" \u2192 " + fbDisp;
                iss.involvedRuleIndices.push_back(i);
                report.issues.push_back(std::move(iss));
                continue;
            }

            // 5A-2: Region fallback equals one of this rule's OWN source fonts -> circular back-reference warning!
            std::wstring matchedOwnSourceDisp;
            for (const auto& sRaw : r.sources) {
                const std::wstring sDisp = TrimFontName(sRaw);
                if (!sDisp.empty() && CanonicalGraphFontKey(sDisp) == fbKey) {
                    matchedOwnSourceDisp = sDisp;
                    break;
                }
            }
            if (!matchedOwnSourceDisp.empty()) {
                FontSubCycleIssue iss{};
                iss.kind             = FontSubCycleKind::RegionFallbackSource;
                iss.ownerTier        = FontSubOwnerTier::CustomRule;
                iss.blocksAtRuntime  = true;
                iss.ruleIndex        = i;
                iss.isRegionFallback = true;
                iss.region           = rf.region;
                iss.offendingFont    = fbDisp;
                iss.cycleChainText   = matchedOwnSourceDisp + L" \u2192 " +
                    (ruleTargetDisp[i].empty() ? fbDisp : (ruleTargetDisp[i] + L" [" + fbDisp + L"]"));
                iss.involvedRuleIndices.push_back(i);
                report.issues.push_back(std::move(iss));
                continue;
            }

            // 5B: Region fallback matches another rule j != i that is cycle-blocked or loops back to rule i's target
            const size_t* pFbRule = findRuleForKey(fbKey);
            if (pFbRule && *pFbRule != i) {
                const size_t startJ = *pFbRule;
                bool cyclicFb = false;
                std::vector<size_t> fbRules{ i };
                std::wstring chain = (ruleTargetDisp[i].empty() ? fbDisp : (ruleTargetDisp[i] + L" [" + fbDisp + L"]"));

                size_t curRule = startJ;
                std::unordered_set<size_t> seen;
                for (size_t step = 0; step <= n + 1u; ++step) {
                    if (report.ruleTargetBlocked[curRule]) {
                        fbRules.push_back(curRule);
                        if (!ruleTargetDisp[curRule].empty()) chain += L" \u2192 " + ruleTargetDisp[curRule];
                        cyclicFb = true;
                        break;
                    }
                    if (!seen.insert(curRule).second) {
                        cyclicFb = true;
                        break;
                    }
                    fbRules.push_back(curRule);
                    if (ruleTargetKey[curRule].empty()) break;
                    chain += L" \u2192 " + ruleTargetDisp[curRule];
                    if (!ruleTargetKey[i].empty() &&
                        (ruleTargetKey[curRule] == ruleTargetKey[i] ||
                         (!ruleTargetBaseKey.empty() && CanonicalBaseGraphFontKey(ruleTargetDisp[curRule]) == ruleTargetBaseKey))) {
                        cyclicFb = true;
                        break;
                    }
                    const size_t* pNxt = findRuleForKey(ruleTargetKey[curRule]);
                    if (!pNxt) break;
                    curRule = *pNxt;
                }

                if (cyclicFb) {
                    FontSubCycleIssue iss{};
                    iss.kind                = FontSubCycleKind::RegionFallbackCycle;
                    iss.ownerTier           = FontSubOwnerTier::CustomRule;
                    iss.blocksAtRuntime     = true;
                    iss.ruleIndex           = i;
                    iss.isRegionFallback    = true;
                    iss.region              = rf.region;
                    iss.offendingFont       = fbDisp;
                    iss.cycleChainText      = std::move(chain);
                    iss.involvedRuleIndices = std::move(fbRules);
                    report.issues.push_back(std::move(iss));
                    continue;
                }
            }

            // 5C: Region fallback loops back via an active Tier 2 WinUI slot (unless it's one of Rule i's own sources)
            if (!ruleTargetKey[i].empty() && !activeWinUiFaceToTarget.empty()) {
                bool isOwnRuleSource = false;
                for (const auto& sRaw : r.sources) {
                    if (CanonicalGraphFontKey(sRaw) == fbKey) { isOwnRuleSource = true; break; }
                }
                if (!isOwnRuleSource) {
                    auto wit = activeWinUiFaceToTarget.find(fbKey);
                    if (wit != activeWinUiFaceToTarget.end() &&
                        (wit->second.first == ruleTargetKey[i] ||
                         (!ruleTargetBaseKey.empty() && CanonicalBaseGraphFontKey(wit->second.second) == ruleTargetBaseKey))) {
                        FontSubCycleIssue iss{};
                        iss.kind             = FontSubCycleKind::RegionFallbackCycle;
                        iss.ownerTier        = FontSubOwnerTier::CustomRule;
                        iss.blocksAtRuntime  = true;
                        iss.ruleIndex        = i;
                        iss.isRegionFallback = true;
                        iss.region           = rf.region;
                        iss.offendingFont    = fbDisp;
                        iss.cycleChainText   = ruleTargetDisp[i] + L" [" + fbDisp + L"] \u2192 " + wit->second.second;
                        iss.involvedRuleIndices.push_back(i);
                        report.issues.push_back(std::move(iss));
                    }
                }
            }
        }
    }

    // Pass 6: Detect self-loops and cross-rule / cross-tier cycles in Tier 2 (Windows UI) & Tier 3 (Common Style)
    //         region fallbacks (ALWAYS runs even when RuleCount == 0!).
    auto checkSlotRegionFallbacks = [&](FontSubOwnerTier tier,
                                        WinUiFontComponent comp,
                                        int commonIdx,
                                        const std::wstring& effectiveSlotDisp,
                                        const std::wstring& effectiveSlotKey,
                                        const FontSlotFallbackPolicy& fbPol) {
        if (fbPol.regionFallbacks.empty()) return;
        const std::wstring slotDisp    = effectiveSlotDisp;
        const std::wstring slotKey     = effectiveSlotKey;
        const std::wstring slotBaseKey = CanonicalBaseGraphFontKey(slotDisp);

        for (const auto& rf : fbPol.regionFallbacks) {
            std::wstring fbDisp    = TrimFontName(rf.font);
            std::wstring fbKey     = CanonicalGraphFontKey(fbDisp);
            std::wstring fbBaseKey = CanonicalBaseGraphFontKey(fbDisp);
            if (fbKey.empty()) continue;

            // 6A: Same as slot's own effective target (or same base weight family, e.g. Noto Sans KR Medium -> Noto Sans KR)
            if (!slotKey.empty() &&
                (fbKey == slotKey || (!slotBaseKey.empty() && fbBaseKey == slotBaseKey))) {
                FontSubCycleIssue iss{};
                iss.kind             = FontSubCycleKind::RegionFallbackSelf;
                iss.ownerTier        = tier;
                iss.winUiComponent   = comp;
                iss.commonStyleIndex = commonIdx;
                iss.blocksAtRuntime  = true;
                iss.isRegionFallback = true;
                iss.region           = rf.region;
                iss.offendingFont    = fbDisp;
                iss.cycleChainText   = slotDisp + L" \u2192 " + fbDisp;
                report.issues.push_back(std::move(iss));
                continue;
            }

            // 6B: Cross-rule loop via active Tier 1 rules (exact or weight-stripped)
            if (rulesActiveForCrossTier) {
                if (const size_t* pFbR = findRuleForKey(fbKey)) {
                    bool cyclicFb = false;
                    std::vector<size_t> fbRules;
                    std::wstring chain = slotDisp.empty() ? fbDisp : (slotDisp + L" [" + fbDisp + L"]");
                    size_t curRule = *pFbR;
                    std::unordered_set<size_t> seen;
                    for (size_t step = 0; step <= n + 1u; ++step) {
                        if (report.ruleTargetBlocked[curRule]) {
                            fbRules.push_back(curRule);
                            if (!ruleTargetDisp[curRule].empty()) chain += L" \u2192 " + ruleTargetDisp[curRule];
                            cyclicFb = true;
                            break;
                        }
                        if (!seen.insert(curRule).second) {
                            cyclicFb = true;
                            break;
                        }
                        fbRules.push_back(curRule);
                        if (ruleTargetKey[curRule].empty()) break;
                        chain += L" \u2192 " + ruleTargetDisp[curRule];
                        if (!slotKey.empty() &&
                            (ruleTargetKey[curRule] == slotKey ||
                             (!slotBaseKey.empty() && CanonicalBaseGraphFontKey(ruleTargetDisp[curRule]) == slotBaseKey))) {
                            cyclicFb = true;
                            break;
                        }
                        const size_t* pNxt = findRuleForKey(ruleTargetKey[curRule]);
                        if (!pNxt) break;
                        curRule = *pNxt;
                    }
                    if (cyclicFb) {
                        FontSubCycleIssue iss{};
                        iss.kind                = FontSubCycleKind::RegionFallbackCycle;
                        iss.ownerTier           = tier;
                        iss.winUiComponent      = comp;
                        iss.commonStyleIndex    = commonIdx;
                        iss.blocksAtRuntime     = true;
                        iss.isRegionFallback    = true;
                        iss.region              = rf.region;
                        iss.offendingFont       = fbDisp;
                        iss.cycleChainText      = std::move(chain);
                        iss.involvedRuleIndices = std::move(fbRules);
                        report.issues.push_back(std::move(iss));
                        continue;
                    }
                }
            }

            // 6C: Cross-Tier-2 loop (companion fallback hits an active WinUI direct face mapped back to slotDisp)
            if (!slotKey.empty() && !activeWinUiFaceToTarget.empty()) {
                auto wit = activeWinUiFaceToTarget.find(fbKey);
                if (wit != activeWinUiFaceToTarget.end() &&
                    (wit->second.first == slotKey ||
                     (!slotBaseKey.empty() && CanonicalBaseGraphFontKey(wit->second.second) == slotBaseKey))) {
                    FontSubCycleIssue iss{};
                    iss.kind             = FontSubCycleKind::RegionFallbackCycle;
                    iss.ownerTier        = tier;
                    iss.winUiComponent   = comp;
                    iss.commonStyleIndex = commonIdx;
                    iss.blocksAtRuntime  = true;
                    iss.isRegionFallback = true;
                    iss.region           = rf.region;
                    iss.offendingFont    = fbDisp;
                    iss.cycleChainText   = slotDisp + L" [" + fbDisp + L"] \u2192 " + wit->second.second;
                    report.issues.push_back(std::move(iss));
                }
            }
        }
    };

    for (size_t ci = 0; ci < kWinUiFontComponentCount; ++ci) {
        const auto comp = static_cast<WinUiFontComponent>(ci);
        checkSlotRegionFallbacks(FontSubOwnerTier::WinUiComponent, comp, 0,
            winUiEffDisp[ci], winUiEffKey[ci], settings.winUi.fallbacks[ci]);
    }
    checkSlotRegionFallbacks(FontSubOwnerTier::CommonStyle, WinUiFontComponent::SystemUi, 0,
        commonEffDisp[0], commonEffKey[0], settings.sansFallback);
    checkSlotRegionFallbacks(FontSubOwnerTier::CommonStyle, WinUiFontComponent::SystemUi, 1,
        commonEffDisp[1], commonEffKey[1], settings.serifFallback);
    checkSlotRegionFallbacks(FontSubOwnerTier::CommonStyle, WinUiFontComponent::SystemUi, 2,
        commonEffDisp[2], commonEffKey[2], settings.fixedFallback);

    return report;
}

struct CompiledCustomMatch {
    std::wstring target;         // Canonical installed target (empty = explicit system default / blocked)
    size_t       ruleIndex = 0;
    bool         blockedByCycle = false;
};

struct CompiledSlotTarget {
    bool                  configuredAndInstalled = false; // True if user set an installed font (even if custom rule/cycle cleared it!)
    bool                  blockedByCycle = false;         // True if slot's target participates in a circular reference -> keep system default
    std::wstring          effectiveTarget;                // Final canonical target after 1st-priority Custom Rule override
    FontUnicodeRegionMask effectiveTargetRegions = 0u;    // Live cmap-verified region mask of effectiveTarget
    FontUnicodeRegionMask companionFallbackRegions = 0u;  // Regions covered by configured companion fallbacks
    RuntimeFontSubPolicy  policy;                         // Per-slot fallback policy (system default toggle + per-region companion fonts)
};

struct CompiledRuntimeFontSub {
    bool enabled = false;
    bool rulesEnabled = false;
    bool winUiEnabled = false;
    bool commonStyleEnabled = false;
    FontSubCycleReport cycleReport;
    CompiledSlotTarget winUiSlots[kWinUiFontComponentCount];
    int                winUiSizesPt[kWinUiFontComponentCount]{};       // 0 = OS default, else 6..24 pt
    int                winUiNativeSizesPt[kWinUiFontComponentCount]{}; // Authentic OS default sizes in pt
    CompiledSlotTarget sansSlot;
    CompiledSlotTarget serifSlot;
    CompiledSlotTarget fixedSlot;
    std::unordered_map<std::wstring, CompiledCustomMatch> customSourceToTarget;
    std::vector<RuntimeFontSubPolicy> customRulePolicies;       // Indexed by ruleIndex
    std::unordered_map<std::wstring, size_t> customTargetToRuleIdx; // lower(target or alias) -> first active custom ruleIndex
    std::unordered_map<std::wstring, RuntimeFontSubPolicy> slotTargetToPolicy; // lower(target or alias) -> Tier 2/3 policy (strictly below Tier 1)
    std::unordered_set<std::wstring> nativeSystemFacesLower; // OS native UI faces (e.g. Segoe UI, 맑은 고딕/Malgun Gothic, Yu Gothic UI)
    std::unordered_set<std::wstring> nativeDialogFacesLower; // Legacy Win32 dialog faces (MS Shell Dlg/2, Tahoma, MS Sans Serif, OS ShellDlg e.g. 굴림)
    std::unordered_set<std::wstring> activeTargetAndCompanionFacesLower; // Active targets + region companions (with aliases & stripped weight names)
    bool hasAnyEffectiveRule = false;
    bool hasAnyEffectiveWinUiOrCustom = false;
};

std::mutex g_runtimeMutex;
std::shared_ptr<const CompiledRuntimeFontSub> g_runtimeCompiled;
std::atomic<LONG> g_runtimeCachedGen{ -999999 };
std::atomic<bool> g_runtimeHasEffective{ false };
std::atomic<bool> g_runtimeHasWinUiEffective{ false };
std::atomic<bool> g_runtimeBypassOverride{ false };
std::atomic<bool> g_runtimeBypassInit{ false };
std::atomic<bool> g_runtimeBypassSelfTray{ false };
std::atomic<bool> g_runtimeHasTestOverride{ false };
FontSubstitutionSettings g_runtimeTestOverride;

void AppendUniqueInstalledFallback(
    std::vector<std::wstring>& dst,
    const std::wstring& candidate,
    const std::wstring& excludeTarget)
{
    std::wstring tr = TrimFontName(candidate);
    if (tr.empty() || IsFontExcludedFromSubstitution(tr)) return;
    std::wstring canon = ResolveCanonicalInstalledFontName(tr);
    if (canon.empty() || IsFontExcludedFromSubstitution(canon)) return;
    if (!excludeTarget.empty() && AreSameFontFamilyByAlias(canon, excludeTarget)) return;
    for (const auto& existing : dst) {
        if (AreSameFontFamilyByAlias(existing, canon)) return;
    }
    dst.push_back(std::move(canon));
}

void PrependUniqueInstalledFallback(
    std::vector<std::wstring>& dst,
    const std::wstring& candidate,
    const std::wstring& excludeTarget)
{
    std::wstring tr = TrimFontName(candidate);
    if (tr.empty() || IsFontExcludedFromSubstitution(tr)) return;
    std::wstring canon = ResolveCanonicalInstalledFontName(tr);
    if (canon.empty() || IsFontExcludedFromSubstitution(canon)) return;
    if (!excludeTarget.empty() && AreSameFontFamilyByAlias(canon, excludeTarget)) return;
    dst.erase(
        std::remove_if(dst.begin(), dst.end(),
            [&](const std::wstring& existing) { return AreSameFontFamilyByAlias(existing, canon); }),
        dst.end());
    dst.insert(dst.begin(), std::move(canon));
}

// Looks up a font name (or any bilingual alias / canonical name / weight-stripped base) inside the compiled 1st-priority Custom Rule map.
const CompiledCustomMatch* LookupCustomRuleForFont(
    const std::unordered_map<std::wstring, CompiledCustomMatch>& customMap,
    const std::wstring& fontName,
    const std::wstring& canonicalName = {},
    bool* outViaBaseStrip = nullptr)
{
    if (outViaBaseStrip) *outViaBaseStrip = false;
    if (customMap.empty()) return nullptr;
    std::vector<std::wstring> probes;
    auto addProbes = [&](const std::wstring& raw) {
        std::wstring tr = TrimFontName(raw);
        if (tr.empty()) return;
        CollectAliasesForLower(ToLowerW(tr), probes);
    };
    addProbes(fontName);
    if (!canonicalName.empty() && _wcsicmp(canonicalName.c_str(), fontName.c_str()) != 0) {
        addProbes(canonicalName);
    }
    for (const auto& p : probes) {
        auto it = customMap.find(p);
        if (it != customMap.end()) {
            return &it->second;
        }
    }
    // Fallback to weight-stripped base family (matches ResolveFromCompiled semantics)
    std::vector<std::wstring> strippedProbes;
    for (const auto& p : probes) {
        std::wstring st = StripWeightStyleSuffixLower(p);
        if (!st.empty() && st != p) {
            CollectAliasesForLower(st, strippedProbes);
        }
    }
    for (const auto& sp : strippedProbes) {
        auto it = customMap.find(sp);
        if (it != customMap.end()) {
            if (outViaBaseStrip) *outViaBaseStrip = true;
            return &it->second;
        }
    }
    return nullptr;
}

CompiledSlotTarget CompileTierSlotTarget(
    const std::wstring& configuredFont,
    const std::unordered_map<std::wstring, CompiledCustomMatch>& customMap,
    const FontSlotFallbackPolicy& slotFb,
    const FontSubCycleReport& cycleReport,
    FontSubOwnerTier ownerTier,
    WinUiFontComponent winUiComp,
    int commonIdx)
{
    CompiledSlotTarget slot{};
    std::wstring trimmed = TrimFontName(configuredFont);
    if (trimmed.empty()) return slot;

    auto populateSlotPolicy = [&]() {
        if (slot.effectiveTarget.empty()) return;
        slot.effectiveTargetRegions = GetInstalledFontUnicodeRegions(slot.effectiveTarget);
        slot.policy.hasPolicy               = true;
        slot.policy.fromCustomRule          = false;
        slot.policy.targetFont              = slot.effectiveTarget;
        slot.policy.fallbackToSystemDefault = slotFb.fallbackToSystemDefault;
        slot.policy.sourceUnionMask         = GetMajorFontUnicodeRegionsMask();
        slot.policy.targetMask              = slot.effectiveTargetRegions;

        for (const auto& rf : slotFb.regionFallbacks) {
            const size_t ri = static_cast<size_t>(rf.region);
            if (ri >= kFontUnicodeRegionCount || rf.font.empty()) continue;
            const bool blocked = (ownerTier == FontSubOwnerTier::WinUiComponent)
                ? cycleReport.IsWinUiRegionFallbackBlocked(winUiComp, rf.region)
                : cycleReport.IsCommonRegionFallbackBlocked(commonIdx, rf.region);
            if (blocked) continue;
            std::wstring canonFb = ResolveCanonicalInstalledFontName(rf.font);
            if (!canonFb.empty() && !IsFontExcludedFromSubstitution(canonFb)) {
                slot.policy.regionFallbackFont[ri] = std::move(canonFb);
                slot.companionFallbackRegions |= FontRegionBit(rf.region);
            }
        }
    };

    const bool slotBlockedByCycle = (ownerTier == FontSubOwnerTier::WinUiComponent)
        ? cycleReport.IsWinUiSlotBlocked(winUiComp)
        : cycleReport.IsCommonSlotBlocked(commonIdx);
    if (slotBlockedByCycle) {
        slot.configuredAndInstalled = true;
        slot.blockedByCycle = true;
        slot.effectiveTarget.clear();
        return slot;
    }

    std::wstring canonical = ResolveCanonicalInstalledFontName(trimmed);
    if (canonical.empty() || IsFontExcludedFromSubstitution(canonical)) {
        // Uninstalled or excluded font -> inactive (falls back to system default).
        // Exception: if a 1st-priority Custom Rule explicitly maps this uninstalled font name
        // to an installed target, follow the 1st-priority Custom Rule!
        if (const CompiledCustomMatch* m = LookupCustomRuleForFont(customMap, trimmed)) {
            if (!m->target.empty()) {
                slot.configuredAndInstalled = true;
                slot.effectiveTarget = m->target;
                populateSlotPolicy();
            }
        }
        return slot;
    }

    slot.configuredAndInstalled = true;
    // 1st-priority Custom Font Group Rule ALWAYS overrides a Tier 2/3 configured target!
    if (const CompiledCustomMatch* m = LookupCustomRuleForFont(customMap, trimmed, canonical)) {
        slot.effectiveTarget = m->target; // May be redirected target OR empty (system default)
    } else {
        slot.effectiveTarget = canonical;
    }
    populateSlotPolicy();
    return slot;
}

std::shared_ptr<const CompiledRuntimeFontSub> CompileSettings(const FontSubstitutionSettings& settings) {
    auto compiled = std::make_shared<CompiledRuntimeFontSub>();
    compiled->enabled            = settings.enabled;
    compiled->rulesEnabled       = settings.enabled && settings.rulesEnabled;
    compiled->winUiEnabled       = settings.enabled && settings.winUi.enabled;
    compiled->commonStyleEnabled = settings.enabled && settings.commonStyleEnabled;
    if (!settings.enabled) {
        return compiled;
    }

    // 1. Analyze circular references FIRST so any cyclic target / self-loop / cyclic region fallback
    //    is strictly blocked and NEVER used during runtime rendering!
    if (compiled->rulesEnabled) {
        compiled->cycleReport = AnalyzeFontSubstitutionCyclesImpl(settings);
    } else {
        FontSubstitutionSettings noRulesCopy = settings;
        noRulesCopy.rules.clear();
        compiled->cycleReport = AnalyzeFontSubstitutionCyclesImpl(noRulesCopy);
    }

    // Compile 1st-priority Custom Font Group Rules FIRST (when enabled) so Tier 2 & Tier 3 can resolve chained overrides!
    bool hasActiveCustomRule = false;
    if (compiled->rulesEnabled) {
    compiled->customRulePolicies.resize(settings.rules.size());
    for (size_t rIdx = 0; rIdx < settings.rules.size(); ++rIdx) {
        const auto& rule = settings.rules[rIdx];
        if (rule.sources.empty()) continue;

        const bool ruleBlockedByCycle = compiled->cycleReport.IsRuleTargetBlocked(rIdx);

        // If target font is empty, NOT installed on this system, or BLOCKED BY A CYCLE,
        // record an explicit empty override for its source fonts so they ALWAYS keep system default!
        std::wstring canonicalTarget;
        if (!ruleBlockedByCycle && !rule.target.empty()) {
            canonicalTarget = ResolveCanonicalInstalledFontName(rule.target);
            if (IsFontExcludedFromSubstitution(canonicalTarget)) {
                canonicalTarget.clear();
            }
        }

        RuntimeFontSubPolicy& pol = compiled->customRulePolicies[rIdx];
        pol.hasPolicy               = !canonicalTarget.empty();
        pol.fromCustomRule          = true;
        pol.ruleIndex               = rIdx;
        pol.targetFont              = canonicalTarget;
        pol.fallbackToSystemDefault = rule.fallbackToSystemDefault;
        pol.targetMask              = canonicalTarget.empty() ? 0u : GetInstalledFontUnicodeRegions(canonicalTarget);

        if (!canonicalTarget.empty()) {
            hasActiveCustomRule = true;

            // Compile validated, cycle-free per-region companion fallback fonts
            for (const auto& rf : rule.regionFallbacks) {
                const size_t ri = static_cast<size_t>(rf.region);
                if (ri >= kFontUnicodeRegionCount || rf.font.empty()) continue;
                if (compiled->cycleReport.IsRegionFallbackBlocked(rIdx, rf.region)) {
                    continue; // Strictly ignore self-loop / cyclic region fallback at runtime
                }
                std::wstring canonFb = ResolveCanonicalInstalledFontName(rf.font);
                if (!canonFb.empty() && !IsFontExcludedFromSubstitution(canonFb)) {
                    pol.regionFallbackFont[ri] = std::move(canonFb);
                }
            }

            // Register reverse target lookup so DirectWrite MapCharacters can locate this rule
            // even when baseFamilyName has already been substituted to canonicalTarget.
            std::vector<std::wstring> tgtAliases;
            CollectAliasesForLower(ToLowerW(canonicalTarget), tgtAliases);
            for (const auto& al : tgtAliases) {
                if (compiled->customTargetToRuleIdx.find(al) == compiled->customTargetToRuleIdx.end()) {
                    compiled->customTargetToRuleIdx.emplace(al, rIdx);
                }
            }
        }

        for (const auto& srcRaw : rule.sources) {
            std::wstring src = TrimFontName(srcRaw);
            if (src.empty() || IsFontExcludedFromSubstitution(src)) continue;

            const bool selfLoopSource = (!canonicalTarget.empty() && AreSameFontFamilyByAlias(src, canonicalTarget));
            const bool selfResolvedByRegions = selfLoopSource && !ruleBlockedByCycle &&
                !compiled->cycleReport.IsRuleSourceBlocked(rIdx, src) && pol.HasAnyRegionFallback();
            const std::wstring effectiveSrcTarget = (selfLoopSource && !selfResolvedByRegions) ? std::wstring{} : canonicalTarget;
            const bool srcCycleBlocked = ruleBlockedByCycle || (selfLoopSource && !selfResolvedByRegions);

            pol.sourceUnionMask |= GetEffectiveSourceFontUnicodeRegions(src);
            std::wstring canonSrc = ResolveCanonicalInstalledFontName(src);
            if (!canonSrc.empty() && !AreSameFontFamilyByAlias(canonSrc, canonicalTarget)) {
                bool dup = false;
                for (const auto& existing : pol.originalInstalledSources) {
                    if (AreSameFontFamilyByAlias(existing, canonSrc)) { dup = true; break; }
                }
                if (!dup) pol.originalInstalledSources.push_back(std::move(canonSrc));
            }

            std::wstring srcLow = ToLowerW(src);
            std::vector<std::wstring> aliases;
            CollectAliasesForLower(srcLow, aliases);
            for (const auto& al : aliases) {
                if (compiled->customSourceToTarget.find(al) == compiled->customSourceToTarget.end()) {
                    compiled->customSourceToTarget.emplace(
                        al, CompiledCustomMatch{ effectiveSrcTarget, rIdx, srcCycleBlocked });
                }
            }
        }
    }

    // 1b. Deterministically flatten acyclic cross-rule chains (e.g. Rule #1 A -> B, Rule #2 B -> C => A -> C)
    //     using a strict visited-set + bounded hop guard so GDI, DirectWrite & Titlebar all agree on the
    //     final non-cyclic target and can never ping-pong or re-enter!
    for (auto& kv : compiled->customSourceToTarget) {
        if (kv.second.target.empty() || kv.second.blockedByCycle) continue;
        std::unordered_set<size_t> visitedRuleIds;
        visitedRuleIds.insert(kv.second.ruleIndex);
        std::wstring curTarget = kv.second.target;
        bool abortedCycle = false;

        for (size_t hop = 0; hop < 16u; ++hop) {
            bool viaBaseStrip = false;
            const CompiledCustomMatch* nextM = LookupCustomRuleForFont(compiled->customSourceToTarget, curTarget, {}, &viaBaseStrip);
            if (!nextM) break;
            if (hop == 0u && nextM->ruleIndex == kv.second.ruleIndex &&
                (viaBaseStrip || nextM->target.empty() || AreSameFontFamilyByAlias(curTarget, nextM->target))) {
                // Single-rule weight promotion (e.g. Noto Sans KR -> Noto Sans KR Medium),
                // partial self-cycle, or self-same rule resolved via region overrides: stop at curTarget!
                break;
            }
            if (nextM->blockedByCycle) {
                abortedCycle = true;
                break;
            }
            if (nextM->target.empty()) {
                // Downstream rule explicitly holds this font at system default; stop cleanly at curTarget.
                break;
            }
            if (!visitedRuleIds.insert(nextM->ruleIndex).second) {
                abortedCycle = true;
                break;
            }
            curTarget = nextM->target;
        }
        if (abortedCycle) {
            kv.second.target.clear();
            kv.second.blockedByCycle = true;
        } else if (curTarget != kv.second.target) {
            kv.second.target = curTarget;
            if (kv.second.ruleIndex < compiled->customRulePolicies.size()) {
                auto& pol = compiled->customRulePolicies[kv.second.ruleIndex];
                pol.targetFont = curTarget;
                pol.targetMask = GetInstalledFontUnicodeRegions(curTarget);
            }
        }
    }
    } // end if (compiled->rulesEnabled)

    // Helper to register reverse target lookup for Tier 2/3 slot policies (used by DirectWrite MapCharacters
    // & GDI CreateFont* when baseFamilyName is already the substituted Tier 2/3 target font).
    auto registerSlotTargetPolicy = [&](const CompiledSlotTarget& slot) {
        if (!slot.policy.hasPolicy || slot.effectiveTarget.empty()) return;
        std::vector<std::wstring> aliases;
        CollectAliasesForLower(ToLowerW(slot.effectiveTarget), aliases);
        for (const auto& al : aliases) {
            if (compiled->slotTargetToPolicy.find(al) == compiled->slotTargetToPolicy.end()) {
                compiled->slotTargetToPolicy.emplace(al, slot.policy);
            }
        }
    };

    // Load authentic pre-saeot OS native UI & Legacy Dialog fonts unconditionally whenever Font Substitution
    // is enabled so ALL tiers (1, 2, and 3) know the authentic pre-substitution system default fonts!
    std::wstring nativeFonts[kWinUiFontComponentCount];
    std::wstring origShellDlg, origShellDlg2;
    if (!NativeRegistryGuard::TryLoadBackedUpNativeWinUiFonts(nativeFonts, &origShellDlg, &origShellDlg2)) {
        QueryNativeWinUiComponentFonts(nativeFonts);
        HKEY hSub = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\FontSubstitutes", 0, KEY_READ, &hSub) == ERROR_SUCCESS) {
            auto readSub = [&](const wchar_t* vn, std::wstring& out) {
                wchar_t buf[LF_FACESIZE * 2]{};
                DWORD type = 0, sz = sizeof(buf);
                if (RegQueryValueExW(hSub, vn, nullptr, &type, reinterpret_cast<LPBYTE>(buf), &sz) == ERROR_SUCCESS && type == REG_SZ) {
                    out = TrimFontName(buf);
                }
            };
            readSub(L"MS Shell Dlg", origShellDlg);
            readSub(L"MS Shell Dlg 2", origShellDlg2);
            RegCloseKey(hSub);
        }
    }

    // 2. Compile 2nd-priority Windows UI System Font slots (respecting 1st-priority Custom Rules!)
    int nativeSizesPt[kWinUiFontComponentCount];
    QueryNativeWinUiComponentFontSizesPt(nativeSizesPt);
    for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
        compiled->winUiNativeSizesPt[i] = nativeSizesPt[i];
        compiled->winUiSizesPt[i] = 0;
    }

    bool hasActiveWinUi = false;
    if (compiled->winUiEnabled) {
        for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
            const auto comp = static_cast<WinUiFontComponent>(i);
            const int szPt = ClampWinUiFontSizePt(settings.winUi.fontSizesPt[i]);
            compiled->winUiSizesPt[i] = szPt;
            if (szPt > 0) {
                hasActiveWinUi = true;
            }
            compiled->winUiSlots[i] = CompileTierSlotTarget(
                settings.winUi.fonts[i], compiled->customSourceToTarget,
                settings.winUi.fallbacks[i], compiled->cycleReport,
                FontSubOwnerTier::WinUiComponent, comp, 0);
            if (!compiled->winUiSlots[i].effectiveTarget.empty()) {
                auto& origs = compiled->winUiSlots[i].policy.originalInstalledSources;
                const std::wstring& tgt = compiled->winUiSlots[i].effectiveTarget;
                AppendUniqueInstalledFallback(origs, nativeFonts[i], tgt);
                AppendUniqueInstalledFallback(origs, nativeFonts[static_cast<size_t>(WinUiFontComponent::SystemUi)], tgt);
                AppendUniqueInstalledFallback(origs, nativeFonts[static_cast<size_t>(WinUiFontComponent::Message)], tgt);
                if (comp == WinUiFontComponent::Message) {
                    AppendUniqueInstalledFallback(origs, origShellDlg2, tgt);
                    AppendUniqueInstalledFallback(origs, origShellDlg, tgt);
                }
                AppendUniqueInstalledFallback(origs, L"Segoe UI", tgt);
                hasActiveWinUi = true;
                registerSlotTargetPolicy(compiled->winUiSlots[i]);
            }
        }

        // Populate locale-aware OS native System UI & Legacy Dialog face sets so Korean/CJK/Legacy Windows UI
        // (e.g. "맑은 고딕", "Malgun Gothic", "굴림", "MS Shell Dlg", "MS Shell Dlg 2", "Tahoma", "Yu Gothic UI")
        // resolves cleanly alongside "Segoe UI"!
        auto addFaceWithAliases = [](std::unordered_set<std::wstring>& dst, const std::wstring& face) {
            std::wstring t = TrimFontName(face);
            if (t.empty()) return;
            std::vector<std::wstring> aliases;
            CollectAliasesForLower(ToLowerW(t), aliases);
            for (const auto& al : aliases) {
                dst.insert(al);
            }
        };

        static constexpr const wchar_t* kBuiltInSystemFaces[] = {
            L"segoe ui", L"segoe ui variable", L"segoe ui variable text",
            L"segoe ui variable static text",
            L"segoe ui variable display", L"segoe ui variable static display",
            L"segoe ui variable small", L"segoe ui variable static small",
            L"segoe ui light", L"segoe ui semilight", L"segoe ui semibold", L"segoe ui black",
            L"segoe ui historic",
            L"malgun gothic", L"맑은 고딕", L"malgun gothic semilight", L"맑은 고딕 semilight",
            L"system", L"yu gothic ui", L"yu gothic", L"meiryo ui", L"meiryo", L"ms ui gothic",
            L"microsoft yahei ui", L"microsoft yahei",
            L"microsoft jhenghei ui", L"microsoft jhenghei",
            L"leelawadee ui", L"nirmala ui"
        };
        for (const wchar_t* f : kBuiltInSystemFaces) {
            addFaceWithAliases(compiled->nativeSystemFacesLower, f);
        }

        static constexpr const wchar_t* kBuiltInDialogFaces[] = {
            L"ms shell dlg", L"ms shell dlg 2", L"ms sans serif",
            L"microsoft sans serif", L"tahoma", L"helv"
        };
        for (const wchar_t* f : kBuiltInDialogFaces) {
            addFaceWithAliases(compiled->nativeDialogFacesLower, f);
        }

        addFaceWithAliases(compiled->nativeSystemFacesLower, nativeFonts[static_cast<size_t>(WinUiFontComponent::SystemUi)]);
        addFaceWithAliases(compiled->nativeSystemFacesLower, nativeFonts[static_cast<size_t>(WinUiFontComponent::Message)]);
        if (!origShellDlg.empty())  addFaceWithAliases(compiled->nativeDialogFacesLower, origShellDlg);
        if (!origShellDlg2.empty()) addFaceWithAliases(compiled->nativeDialogFacesLower, origShellDlg2);
    }

    // 3. Compile 3rd-priority Common Style slots (respecting 1st-priority Custom Rules!)
    if (compiled->commonStyleEnabled) {
        compiled->sansSlot  = CompileTierSlotTarget(
            settings.sansSerifFont, compiled->customSourceToTarget,
            settings.sansFallback, compiled->cycleReport,
            FontSubOwnerTier::CommonStyle, WinUiFontComponent::SystemUi, 0);
        compiled->serifSlot = CompileTierSlotTarget(
            settings.serifFont, compiled->customSourceToTarget,
            settings.serifFallback, compiled->cycleReport,
            FontSubOwnerTier::CommonStyle, WinUiFontComponent::SystemUi, 1);
        compiled->fixedSlot = CompileTierSlotTarget(
            settings.fixedWidthFont, compiled->customSourceToTarget,
            settings.fixedFallback, compiled->cycleReport,
            FontSubOwnerTier::CommonStyle, WinUiFontComponent::SystemUi, 2);

        if (!compiled->sansSlot.effectiveTarget.empty()) {
            const std::wstring& tgt = compiled->sansSlot.effectiveTarget;
            AppendUniqueInstalledFallback(compiled->sansSlot.policy.originalInstalledSources,
                                          nativeFonts[static_cast<size_t>(WinUiFontComponent::SystemUi)], tgt);
            AppendUniqueInstalledFallback(compiled->sansSlot.policy.originalInstalledSources, L"Segoe UI", tgt);
        }
        if (!compiled->serifSlot.effectiveTarget.empty()) {
            const std::wstring& tgt = compiled->serifSlot.effectiveTarget;
            AppendUniqueInstalledFallback(compiled->serifSlot.policy.originalInstalledSources, L"Times New Roman", tgt);
            AppendUniqueInstalledFallback(compiled->serifSlot.policy.originalInstalledSources, L"Cambria", tgt);
        }
        if (!compiled->fixedSlot.effectiveTarget.empty()) {
            const std::wstring& tgt = compiled->fixedSlot.effectiveTarget;
            AppendUniqueInstalledFallback(compiled->fixedSlot.policy.originalInstalledSources, L"Consolas", tgt);
            AppendUniqueInstalledFallback(compiled->fixedSlot.policy.originalInstalledSources, L"Courier New", tgt);
        }

        registerSlotTargetPolicy(compiled->sansSlot);
        registerSlotTargetPolicy(compiled->serifSlot);
        registerSlotTargetPolicy(compiled->fixedSlot);
    }

    compiled->hasAnyEffectiveWinUiOrCustom = hasActiveCustomRule || hasActiveWinUi;
    compiled->hasAnyEffectiveRule =
        compiled->hasAnyEffectiveWinUiOrCustom ||
        !compiled->sansSlot.effectiveTarget.empty() ||
        !compiled->serifSlot.effectiveTarget.empty() ||
        !compiled->fixedSlot.effectiveTarget.empty();

    // Collect every active target font and per-region companion fallback font (plus bilingual aliases &
    // weight-stripped base families) so CreateFont*/GdipCreateFontFromLogfont*/DWrite CreateFontFromLOGFONT
    // sanitize stale cross-font lfWidth even when lfFaceName is ALREADY the substituted target or companion!
    auto addSanitizeFace = [&](const std::wstring& face) {
        std::wstring t = TrimFontName(face);
        if (t.empty()) return;
        std::wstring low = ToLowerW(t);
        std::vector<std::wstring> aliases;
        CollectAliasesForLower(low, aliases);
        for (const auto& al : aliases) {
            compiled->activeTargetAndCompanionFacesLower.insert(al);
        }
        std::wstring stripped = StripWeightStyleSuffixLower(low);
        if (!stripped.empty() && stripped != low) {
            std::vector<std::wstring> sAliases;
            CollectAliasesForLower(stripped, sAliases);
            for (const auto& al : sAliases) {
                compiled->activeTargetAndCompanionFacesLower.insert(al);
            }
        }
    };
    auto addPolicyFaces = [&](const RuntimeFontSubPolicy& pol) {
        addSanitizeFace(pol.targetFont);
        for (size_t ri = 0; ri < kFontUnicodeRegionCount; ++ri) {
            if (!pol.regionFallbackFont[ri].empty()) {
                addSanitizeFace(pol.regionFallbackFont[ri]);
            }
        }
    };
    for (const auto& pol : compiled->customRulePolicies) {
        if (pol.hasPolicy) addPolicyFaces(pol);
    }
    for (const auto& kv : compiled->customSourceToTarget) {
        if (!kv.second.target.empty()) addSanitizeFace(kv.second.target);
    }
    for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
        if (!compiled->winUiSlots[i].effectiveTarget.empty()) {
            addSanitizeFace(compiled->winUiSlots[i].effectiveTarget);
            addPolicyFaces(compiled->winUiSlots[i].policy);
        }
    }
    if (!compiled->sansSlot.effectiveTarget.empty()) {
        addSanitizeFace(compiled->sansSlot.effectiveTarget);
        addPolicyFaces(compiled->sansSlot.policy);
    }
    if (!compiled->serifSlot.effectiveTarget.empty()) {
        addSanitizeFace(compiled->serifSlot.effectiveTarget);
        addPolicyFaces(compiled->serifSlot.policy);
    }
    if (!compiled->fixedSlot.effectiveTarget.empty()) {
        addSanitizeFace(compiled->fixedSlot.effectiveTarget);
        addPolicyFaces(compiled->fixedSlot.policy);
    }
    return compiled;
}

std::shared_ptr<const CompiledRuntimeFontSub> GetOrReloadCompiledRuntime(LONG currentGeneration) {
    // Reentrancy guard: while compiling font substitution settings (which queries GDI/DirectWrite
    // installed font catalogs and OS WindowMetrics), any hook re-entry on this thread MUST bail out
    // immediately without re-entering CompileSettings or locking g_runtimeMutex recursively!
    if (GetRuntimeCompileDepth() > 0 || GetCatalogBuildDepth() > 0) {
        return nullptr;
    }

    {
        std::lock_guard<std::mutex> lock(g_runtimeMutex);
        if (g_runtimeHasTestOverride.load(std::memory_order_acquire) && g_runtimeCompiled) {
            return g_runtimeCompiled;
        }
        if (g_runtimeCachedGen.load(std::memory_order_acquire) == currentGeneration && g_runtimeCompiled) {
            return g_runtimeCompiled;
        }
    }

    // Perform disk I/O + GDI/DirectWrite catalog & WindowMetrics compilation COMPLETELY OUTSIDE g_runtimeMutex!
    ScopedRuntimeCompileDepth compileGuard;
    FontSubstitutionSettings loaded;
    bool useOverride = false;
    {
        std::lock_guard<std::mutex> lock(g_runtimeMutex);
        if (g_runtimeHasTestOverride.load(std::memory_order_acquire)) {
            if (g_runtimeCompiled) return g_runtimeCompiled;
            loaded = g_runtimeTestOverride;
            useOverride = true;
        } else if (g_runtimeCachedGen.load(std::memory_order_relaxed) == currentGeneration && g_runtimeCompiled) {
            return g_runtimeCompiled;
        }
    }
    if (!useOverride) {
        LoadFontSubstitutionSettings(loaded);
    }
    auto compiled = CompileSettings(loaded);

    std::lock_guard<std::mutex> lock(g_runtimeMutex);
    if (useOverride) {
        if (!g_runtimeHasTestOverride.load(std::memory_order_acquire)) {
            return g_runtimeCompiled;
        }
        g_runtimeCompiled = compiled;
        g_runtimeHasEffective.store(compiled->hasAnyEffectiveRule, std::memory_order_release);
        g_runtimeHasWinUiEffective.store(compiled->hasAnyEffectiveWinUiOrCustom, std::memory_order_release);
        return compiled;
    }
    if (g_runtimeHasTestOverride.load(std::memory_order_acquire)) {
        return g_runtimeCompiled;
    }
    if (g_runtimeCachedGen.load(std::memory_order_relaxed) == currentGeneration && g_runtimeCompiled) {
        return g_runtimeCompiled;
    }
    g_runtimeCompiled = compiled;
    g_runtimeHasEffective.store(compiled->hasAnyEffectiveRule, std::memory_order_release);
    g_runtimeHasWinUiEffective.store(compiled->hasAnyEffectiveWinUiOrCustom, std::memory_order_release);
    g_runtimeCachedGen.store(currentGeneration, std::memory_order_release);
    return compiled;
}

// Classifies direct GDI/DirectWrite requests for official Microsoft Windows UI & Legacy Win32 system font faces.
bool TryClassifyWinUiDirectComponent(
    const CompiledRuntimeFontSub& c,
    const std::wstring& reqLow,
    WinUiFontComponent& outPrimary,
    WinUiFontComponent& outFallback) noexcept
{
    if (!c.winUiEnabled) return false;
    if (reqLow == L"segoe ui variable display" || reqLow == L"segoe ui variable static display") {
        outPrimary  = WinUiFontComponent::Caption;
        outFallback = WinUiFontComponent::SystemUi;
        return true;
    }
    if (reqLow == L"segoe ui variable small" || reqLow == L"segoe ui variable static small") {
        outPrimary  = WinUiFontComponent::Status;
        outFallback = WinUiFontComponent::SystemUi;
        return true;
    }
    if (c.nativeDialogFacesLower.find(reqLow) != c.nativeDialogFacesLower.end()) {
        outPrimary  = WinUiFontComponent::Message;
        outFallback = WinUiFontComponent::SystemUi;
        return true;
    }
    if (c.nativeSystemFacesLower.find(reqLow) != c.nativeSystemFacesLower.end()) {
        outPrimary  = WinUiFontComponent::SystemUi;
        outFallback = WinUiFontComponent::SystemUi;
        return true;
    }
    return false;
}

bool TryResolveWinUiDirectFace(
    const CompiledRuntimeFontSub& c,
    const std::wstring& reqLow,
    const CompiledSlotTarget*& outSlot)
{
    outSlot = nullptr;
    WinUiFontComponent primary = WinUiFontComponent::SystemUi;
    WinUiFontComponent fallback = WinUiFontComponent::SystemUi;
    if (!TryClassifyWinUiDirectComponent(c, reqLow, primary, fallback)) return false;

    const auto& p = c.winUiSlots[static_cast<size_t>(primary)];
    if (p.configuredAndInstalled) {
        outSlot = &p;
        return true;
    }
    if (fallback != primary) {
        const auto& f = c.winUiSlots[static_cast<size_t>(fallback)];
        if (f.configuredAndInstalled) {
            outSlot = &f;
            return true;
        }
    }
    return false;
}

bool ResolveFromCompiled(
    const CompiledRuntimeFontSub& c,
    const std::wstring& requestedFont,
    uint8_t gdiPitchAndFamily,
    std::wstring& outTargetFont,
    RuntimeFontSubPolicy* outPolicy = nullptr)
{
    if (outPolicy) *outPolicy = RuntimeFontSubPolicy{};
    if (!c.enabled || !c.hasAnyEffectiveRule) return false;

    std::wstring req = TrimFontName(requestedFont);
    if (req.empty() || IsFontExcludedFromSubstitution(req)) return false;

    std::wstring reqLow = ToLowerW(req);
    std::wstring strippedLow = StripWeightStyleSuffixLower(reqLow);
    const bool hasStripped = (!strippedLow.empty() && strippedLow != reqLow);

    auto attachOriginalRequested = [&](RuntimeFontSubPolicy* pol, const std::wstring& tgt) {
        if (!pol) return;
        std::wstring canonReq = ResolveCanonicalInstalledFontName(req);
        if (canonReq.empty() && hasStripped) {
            canonReq = ResolveCanonicalInstalledFontName(strippedLow);
        }
        pol->originalRequestedFont = canonReq.empty() ? req : canonReq;
        if (!canonReq.empty()) {
            PrependUniqueInstalledFallback(pol->originalInstalledSources, canonReq, tgt);
        }
    };

    // 1. 1st Priority (Highest): Custom Font Group Rules (exact/alias match, plus weight sub-family fallback)
    if (!c.customSourceToTarget.empty()) {
        auto it = c.customSourceToTarget.find(reqLow);
        if (it == c.customSourceToTarget.end() && hasStripped) {
            it = c.customSourceToTarget.find(strippedLow);
        }
        if (it != c.customSourceToTarget.end()) {
            // Empty target means rule had an empty, uninstalled, or cycle-blocked target -> keep system default!
            if (it->second.target.empty()) {
                return false;
            }
            const bool sameFamily = AreSameFontFamilyByAlias(it->second.target, req) ||
                (hasStripped && AreSameFontFamilyByAlias(it->second.target, strippedLow));
            if (sameFamily) {
                // Self-same rule resolved via differing major-region overrides (e.g. NanumMyeongjo ->
                // NanumMyeongjo with LatinBasic -> SF Pro): keep the original font for non-overridden
                // regions while delivering the active RuntimeFontSubPolicy to policy-aware callers!
                if (outPolicy && !it->second.blockedByCycle &&
                    it->second.ruleIndex < c.customRulePolicies.size() &&
                    c.customRulePolicies[it->second.ruleIndex].HasAnyRegionFallback()) {
                    outTargetFont = it->second.target;
                    *outPolicy = c.customRulePolicies[it->second.ruleIndex];
                    attachOriginalRequested(outPolicy, outTargetFont);
                    return true;
                }
                return false;
            }
            outTargetFont = it->second.target;
            if (outPolicy && it->second.ruleIndex < c.customRulePolicies.size()) {
                *outPolicy = c.customRulePolicies[it->second.ruleIndex];
                attachOriginalRequested(outPolicy, outTargetFont);
            }
            return true;
        }
    }

    // 2. 2nd Priority (Middle): Windows UI System Font Replacement (strictly above Common Style!)
    if (c.winUiEnabled) {
        const CompiledSlotTarget* winSlot = nullptr;
        if ((TryResolveWinUiDirectFace(c, reqLow, winSlot) ||
             (hasStripped && TryResolveWinUiDirectFace(c, strippedLow, winSlot))) && winSlot) {
            if (winSlot->effectiveTarget.empty() || AreSameFontFamilyByAlias(winSlot->effectiveTarget, req) ||
                (hasStripped && AreSameFontFamilyByAlias(winSlot->effectiveTarget, strippedLow))) {
                return false;
            }
            outTargetFont = winSlot->effectiveTarget;
            if (outPolicy) {
                *outPolicy = winSlot->policy;
                attachOriginalRequested(outPolicy, outTargetFont);
            }
            return true;
        }
    }

    // 3. 3rd Priority (Lowest): Common Style Rules (Sans-serif / Serif / Fixed-width)
    if (c.commonStyleEnabled) {
        // Never allow Tier 3 Common Style to hijack a font that is ALREADY configured as an
        // active replacement target or per-region companion fallback in Tier 1 / Tier 2 / Tier 3
        // (e.g. FixedWidth=Jetendard or a custom coding font must never be overridden by SansSerif,
        // and a companion fallback like Google Sans Medium must never be looped back into SansSerif).
        if (c.activeTargetAndCompanionFacesLower.find(reqLow) != c.activeTargetAndCompanionFacesLower.end() ||
            (hasStripped && c.activeTargetAndCompanionFacesLower.find(strippedLow) != c.activeTargetAndCompanionFacesLower.end())) {
            return false;
        }
        SaeotFontGenericStyle style = ClassifyFontGenericStyle(req, gdiPitchAndFamily);
        const CompiledSlotTarget* slot = nullptr;
        switch (style) {
            case SaeotFontGenericStyle::SansSerif:  slot = &c.sansSlot;  break;
            case SaeotFontGenericStyle::Serif:      slot = &c.serifSlot; break;
            case SaeotFontGenericStyle::FixedWidth: slot = &c.fixedSlot; break;
            default: break;
        }
        if (slot && !slot->effectiveTarget.empty()) {
            if (AreSameFontFamilyByAlias(slot->effectiveTarget, req) ||
                (hasStripped && AreSameFontFamilyByAlias(slot->effectiveTarget, strippedLow))) {
                return false;
            }
            // Script-compatibility guard for Tier 3 Common Style:
            // Never blindly hijack a dedicated regional script font (e.g. Yu Gothic / Meiryo / Microsoft YaHei /
            // SimSun / Nirmala UI / Leelawadee UI) into a Common Style font that lacks that script,
            // UNLESS the user explicitly assigned companion fallback font(s) covering that script!
            const FontUnicodeRegionMask reqScript = GetDedicatedNonLatinScriptRequirement(req);
            const FontUnicodeRegionMask covered = slot->effectiveTargetRegions | slot->companionFallbackRegions;
            if (reqScript != 0u && slot->effectiveTargetRegions != 0u &&
                (covered & reqScript) != reqScript) {
                return false;
            }
            outTargetFont = slot->effectiveTarget;
            if (outPolicy) {
                *outPolicy = slot->policy;
                attachOriginalRequested(outPolicy, outTargetFont);
            }
            return true;
        }
    }

    return false;
}

bool LookupPolicyForBaseFamilyFromCompiled(
    const CompiledRuntimeFontSub& c,
    const std::wstring& baseFamilyName,
    RuntimeFontSubPolicy& outPolicy)
{
    outPolicy = RuntimeFontSubPolicy{};
    if (!c.enabled || !c.hasAnyEffectiveRule) return false;
    std::wstring req = TrimFontName(baseFamilyName);
    if (req.empty()) return false;
    std::wstring reqLow = ToLowerW(req);
    std::wstring strippedLow = StripWeightStyleSuffixLower(reqLow);
    const bool hasStripped = (!strippedLow.empty() && strippedLow != reqLow);

    auto tryKey = [&](const std::wstring& keyLow) -> bool {
        // 1. Direct match on a 1st-priority Custom Rule source font
        if (!c.customSourceToTarget.empty()) {
            auto it = c.customSourceToTarget.find(keyLow);
            if (it != c.customSourceToTarget.end() &&
                !it->second.target.empty() &&
                it->second.ruleIndex < c.customRulePolicies.size()) {
                outPolicy = c.customRulePolicies[it->second.ruleIndex];
                if (outPolicy.hasPolicy) {
                    std::wstring canonReq = ResolveCanonicalInstalledFontName(req);
                    if (canonReq.empty() && keyLow != reqLow) canonReq = ResolveCanonicalInstalledFontName(keyLow);
                    if (!canonReq.empty()) {
                        outPolicy.originalRequestedFont = canonReq;
                        PrependUniqueInstalledFallback(outPolicy.originalInstalledSources, canonReq, outPolicy.targetFont);
                    }
                    return true;
                }
            }
        }

        // 2. Reverse match on a 1st-priority Custom Rule target font (when baseFamilyName was already substituted!)
        if (!c.customTargetToRuleIdx.empty()) {
            auto it = c.customTargetToRuleIdx.find(keyLow);
            if (it != c.customTargetToRuleIdx.end() && it->second < c.customRulePolicies.size()) {
                outPolicy = c.customRulePolicies[it->second];
                return outPolicy.hasPolicy;
            }
        }

        // 3. Direct match on a 2nd-priority Windows UI direct face
        if (c.winUiEnabled) {
            const CompiledSlotTarget* winSlot = nullptr;
            if (TryResolveWinUiDirectFace(c, keyLow, winSlot) && winSlot && winSlot->policy.hasPolicy) {
                outPolicy = winSlot->policy;
                std::wstring canonReq = ResolveCanonicalInstalledFontName(req);
                if (canonReq.empty() && keyLow != reqLow) canonReq = ResolveCanonicalInstalledFontName(keyLow);
                if (!canonReq.empty()) {
                    outPolicy.originalRequestedFont = canonReq;
                    PrependUniqueInstalledFallback(outPolicy.originalInstalledSources, canonReq, outPolicy.targetFont);
                }
                return true;
            }
        }

        // 4. Reverse match on a 2nd-priority Windows UI or 3rd-priority Common Style target font
        if (!c.slotTargetToPolicy.empty()) {
            auto it = c.slotTargetToPolicy.find(keyLow);
            if (it != c.slotTargetToPolicy.end() && it->second.hasPolicy) {
                outPolicy = it->second;
                return true;
            }
        }
        return false;
    };

    if (tryKey(reqLow)) return true;
    if (hasStripped && tryKey(strippedLow)) return true;

    // 5. Direct match on a 3rd-priority Common Style source family (when baseFamilyName is an un-substituted
    //    source name like "Arial" / "Times New Roman" / "Courier New" passed directly to MapCharacters!)
    if (c.commonStyleEnabled && !IsFontExcludedFromSubstitution(req)) {
        std::wstring tmpTarget;
        if (ResolveFromCompiled(c, req, 0u, tmpTarget, &outPolicy) && outPolicy.hasPolicy) {
            return true;
        }
    }

    return false;
}

bool ResolveWinUiComponentFromCompiled(
    const CompiledRuntimeFontSub& c,
    WinUiFontComponent component,
    const std::wstring& originalOsFont,
    std::wstring& outTargetFont,
    RuntimeFontSubPolicy* outPolicy = nullptr)
{
    if (outPolicy) *outPolicy = RuntimeFontSubPolicy{};
    if (!c.enabled || !c.hasAnyEffectiveRule) return false;
    const size_t idx = static_cast<size_t>(component);
    if (idx >= kWinUiFontComponentCount) return false;

    std::wstring orig = TrimFontName(originalOsFont);

    auto attachOrigOs = [&](RuntimeFontSubPolicy* pol, const std::wstring& tgt) {
        if (!pol || orig.empty()) return;
        std::wstring canonOrig = ResolveCanonicalInstalledFontName(orig);
        pol->originalRequestedFont = canonOrig.empty() ? orig : canonOrig;
        if (!canonOrig.empty()) {
            PrependUniqueInstalledFallback(pol->originalInstalledSources, canonOrig, tgt);
        }
    };

    // 1. 1st Priority (Highest): Custom Font Group Rule matching the underlying OS font directly!
    if (!orig.empty() && !IsFontExcludedFromSubstitution(orig) && !c.customSourceToTarget.empty()) {
        if (const CompiledCustomMatch* m = LookupCustomRuleForFont(c.customSourceToTarget, orig)) {
            if (m->target.empty() || AreSameFontFamilyByAlias(m->target, orig)) {
                return false;
            }
            outTargetFont = m->target;
            if (outPolicy && m->ruleIndex < c.customRulePolicies.size()) {
                *outPolicy = c.customRulePolicies[m->ruleIndex];
                attachOrigOs(outPolicy, outTargetFont);
            }
            return true;
        }
    }

    // 2. 2nd Priority (Middle): Windows UI System Font configured for this component
    //    (effectiveTarget already reflects any 1st-priority Custom Rule override on the chosen target!)
    if (c.winUiEnabled) {
        const auto& slot = c.winUiSlots[idx];
        if (slot.configuredAndInstalled) {
            if (slot.effectiveTarget.empty() ||
                (!orig.empty() && AreSameFontFamilyByAlias(slot.effectiveTarget, orig))) {
                return false;
            }
            outTargetFont = slot.effectiveTarget;
            if (outPolicy) {
                *outPolicy = slot.policy;
                attachOrigOs(outPolicy, outTargetFont);
            }
            return true;
        }
    }

    // 3. 3rd Priority (Lowest): Common Style fallback on the OS font (only when Tier 1 & Tier 2 didn't claim it)
    if (c.commonStyleEnabled && !orig.empty() && !IsFontExcludedFromSubstitution(orig)) {
        SaeotFontGenericStyle style = ClassifyFontGenericStyle(orig, 0u);
        const CompiledSlotTarget* slot = nullptr;
        switch (style) {
            case SaeotFontGenericStyle::SansSerif:  slot = &c.sansSlot;  break;
            case SaeotFontGenericStyle::Serif:      slot = &c.serifSlot; break;
            case SaeotFontGenericStyle::FixedWidth: slot = &c.fixedSlot; break;
            default: break;
        }
        if (slot && !slot->effectiveTarget.empty()) {
            if (AreSameFontFamilyByAlias(slot->effectiveTarget, orig)) {
                return false;
            }
            outTargetFont = slot->effectiveTarget;
            if (outPolicy) {
                *outPolicy = slot->policy;
                attachOrigOs(outPolicy, outTargetFont);
            }
            return true;
        }
    }

    return false;
}

} // namespace

bool FontSubCycleReport::IsRuleSourceBlocked(size_t ruleIdx, const std::wstring& srcFont) const {
    if (ruleIdx >= ruleBlockedSources.size()) return false;
    const std::wstring targetKey = CanonicalGraphFontKey(srcFont);
    if (targetKey.empty()) return false;
    for (const auto& blockedSrc : ruleBlockedSources[ruleIdx]) {
        if (CanonicalGraphFontKey(blockedSrc) == targetKey) return true;
    }
    return false;
}

std::wstring TrimFontName(const std::wstring& s) {
    size_t b = 0;
    while (b < s.size() && std::iswspace(s[b])) ++b;
    size_t e = s.size();
    while (e > b && std::iswspace(s[e - 1])) --e;
    return s.substr(b, e - b);
}

bool AreSameFontFamilyByAlias(const std::wstring& a, const std::wstring& b) {
    std::wstring ta = TrimFontName(a);
    std::wstring tb = TrimFontName(b);
    if (ta.empty() || tb.empty()) return false;
    if (_wcsicmp(ta.c_str(), tb.c_str()) == 0) return true;
    std::wstring la = ToLowerW(ta);
    std::wstring lb = ToLowerW(tb);
    std::vector<std::wstring> aliasesA;
    CollectAliasesForLower(la, aliasesA);
    for (const auto& al : aliasesA) {
        if (al == lb) return true;
    }
    return false;
}

const wchar_t* WinUiComponentToIniKey(WinUiFontComponent c) noexcept {
    switch (c) {
        case WinUiFontComponent::SystemUi:     return L"SystemUi";
        case WinUiFontComponent::Caption:      return L"Caption";
        case WinUiFontComponent::SmallCaption: return L"SmallCaption";
        case WinUiFontComponent::Menu:         return L"Menu";
        case WinUiFontComponent::Message:      return L"Message";
        case WinUiFontComponent::Status:       return L"Status";
        case WinUiFontComponent::Icon:         return L"Icon";
        default:                               return L"SystemUi";
    }
}

const wchar_t* WinUiComponentToCliKey(WinUiFontComponent c) noexcept {
    switch (c) {
        case WinUiFontComponent::SystemUi:     return L"system";
        case WinUiFontComponent::Caption:      return L"caption";
        case WinUiFontComponent::SmallCaption: return L"smcaption";
        case WinUiFontComponent::Menu:         return L"menu";
        case WinUiFontComponent::Message:      return L"message";
        case WinUiFontComponent::Status:       return L"status";
        case WinUiFontComponent::Icon:         return L"icon";
        default:                               return L"system";
    }
}

bool ParseWinUiComponentKey(const std::wstring& raw, WinUiFontComponent& outComp) noexcept {
    std::wstring k = ToLowerW(TrimFontName(raw));
    if (k == L"systemui" || k == L"system-ui" || k == L"system" || k == L"ui" || k == L"default") {
        outComp = WinUiFontComponent::SystemUi;
        return true;
    }
    if (k == L"caption" || k == L"titlebar" || k == L"title") {
        outComp = WinUiFontComponent::Caption;
        return true;
    }
    if (k == L"smallcaption" || k == L"small-caption" || k == L"smcaption" || k == L"tool" || k == L"toolwindow") {
        outComp = WinUiFontComponent::SmallCaption;
        return true;
    }
    if (k == L"menu" || k == L"menubar" || k == L"contextmenu") {
        outComp = WinUiFontComponent::Menu;
        return true;
    }
    if (k == L"message" || k == L"msgbox" || k == L"messagebox" || k == L"dialog") {
        outComp = WinUiFontComponent::Message;
        return true;
    }
    if (k == L"status" || k == L"statusbar" || k == L"tooltip") {
        outComp = WinUiFontComponent::Status;
        return true;
    }
    if (k == L"icon" || k == L"icontitle" || k == L"desktop" || k == L"explorer") {
        outComp = WinUiFontComponent::Icon;
        return true;
    }
    return false;
}

void QueryNativeWinUiComponentFonts(std::wstring outNativeFonts[kWinUiFontComponentCount]) {
    // Prefer the backed-up true pre-saeot OS native WindowMetrics font names whenever available so
    // OS-level SPI_SETNONCLIENTMETRICS / SPI_SETICONTITLELOGFONT updates never obscure native faces!
    if (NativeRegistryGuard::TryLoadBackedUpNativeWinUiFonts(outNativeFonts)) {
        return;
    }

    outNativeFonts[static_cast<size_t>(WinUiFontComponent::SystemUi)]     = L"Segoe UI";
    outNativeFonts[static_cast<size_t>(WinUiFontComponent::Caption)]      = L"Segoe UI";
    outNativeFonts[static_cast<size_t>(WinUiFontComponent::SmallCaption)] = L"Segoe UI";
    outNativeFonts[static_cast<size_t>(WinUiFontComponent::Menu)]         = L"Segoe UI";
    outNativeFonts[static_cast<size_t>(WinUiFontComponent::Message)]      = L"Segoe UI";
    outNativeFonts[static_cast<size_t>(WinUiFontComponent::Status)]       = L"Segoe UI";
    outNativeFonts[static_cast<size_t>(WinUiFontComponent::Icon)]         = L"Segoe UI";

    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0)) {
        auto readFace = [](const LOGFONTW& lf, std::wstring& dst) {
            std::wstring f = TrimFontName(std::wstring(lf.lfFaceName, wcsnlen(lf.lfFaceName, LF_FACESIZE)));
            if (!f.empty()) dst = std::move(f);
        };
        readFace(ncm.lfCaptionFont,   outNativeFonts[static_cast<size_t>(WinUiFontComponent::Caption)]);
        readFace(ncm.lfSmCaptionFont, outNativeFonts[static_cast<size_t>(WinUiFontComponent::SmallCaption)]);
        readFace(ncm.lfMenuFont,      outNativeFonts[static_cast<size_t>(WinUiFontComponent::Menu)]);
        readFace(ncm.lfMessageFont,   outNativeFonts[static_cast<size_t>(WinUiFontComponent::Message)]);
        readFace(ncm.lfStatusFont,    outNativeFonts[static_cast<size_t>(WinUiFontComponent::Status)]);
        // On non-English Windows (e.g. Korean "맑은 고딕", Japanese "Yu Gothic UI"), MessageFont is the authentic System UI face.
        if (!outNativeFonts[static_cast<size_t>(WinUiFontComponent::Message)].empty()) {
            outNativeFonts[static_cast<size_t>(WinUiFontComponent::SystemUi)] =
                outNativeFonts[static_cast<size_t>(WinUiFontComponent::Message)];
        }
    }
    LOGFONTW iconLf{};
    if (SystemParametersInfoW(SPI_GETICONTITLELOGFONT, sizeof(iconLf), &iconLf, 0)) {
        std::wstring f = TrimFontName(std::wstring(iconLf.lfFaceName, wcsnlen(iconLf.lfFaceName, LF_FACESIZE)));
        if (!f.empty()) outNativeFonts[static_cast<size_t>(WinUiFontComponent::Icon)] = std::move(f);
    }
}

void QueryNativeWinUiComponentFontSizesPt(int outNativeSizesPt[kWinUiFontComponentCount]) {
    for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
        outNativeSizesPt[i] = 9;
    }
    if (NativeRegistryGuard::TryLoadBackedUpNativeWinUiFontSizesPt(outNativeSizesPt)) {
        return;
    }

    using PFN_SpiForDpi = BOOL(WINAPI*)(UINT, UINT, PVOID, UINT, UINT);
    using PFN_GetDpiForSystem = UINT(WINAPI*)();
    HMODULE hUser = GetModuleHandleW(L"user32.dll");
    auto pSpiForDpi = hUser ? reinterpret_cast<PFN_SpiForDpi>(GetProcAddress(hUser, "SystemParametersInfoForDpi")) : nullptr;
    auto pGetSysDpi = hUser ? reinterpret_cast<PFN_GetDpiForSystem>(GetProcAddress(hUser, "GetDpiForSystem")) : nullptr;

    UINT queryDpi = 96u;
    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    bool haveNcm = false;
    if (pSpiForDpi && pSpiForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, 96u)) {
        haveNcm = true;
        queryDpi = 96u;
    } else if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0)) {
        haveNcm = true;
        queryDpi = pGetSysDpi ? pGetSysDpi() : 96u;
        if (queryDpi < 72u || queryDpi > 576u) queryDpi = 96u;
    }

    auto lfToPt = [](LONG lfHeight, UINT dpi) -> int {
        if (lfHeight == 0 || dpi == 0) return 9;
        const double pt = (static_cast<double>(std::abs(lfHeight)) * 72.0) / static_cast<double>(dpi);
        const int rounded = static_cast<int>(pt + 0.5);
        return (rounded >= kWinUiFontSizeMinPt && rounded <= kWinUiFontSizeMaxPt) ? rounded : 9;
    };

    if (haveNcm) {
        outNativeSizesPt[static_cast<size_t>(WinUiFontComponent::Caption)]      = lfToPt(ncm.lfCaptionFont.lfHeight, queryDpi);
        outNativeSizesPt[static_cast<size_t>(WinUiFontComponent::SmallCaption)] = lfToPt(ncm.lfSmCaptionFont.lfHeight, queryDpi);
        outNativeSizesPt[static_cast<size_t>(WinUiFontComponent::Menu)]         = lfToPt(ncm.lfMenuFont.lfHeight, queryDpi);
        outNativeSizesPt[static_cast<size_t>(WinUiFontComponent::Message)]      = lfToPt(ncm.lfMessageFont.lfHeight, queryDpi);
        outNativeSizesPt[static_cast<size_t>(WinUiFontComponent::Status)]       = lfToPt(ncm.lfStatusFont.lfHeight, queryDpi);
        outNativeSizesPt[static_cast<size_t>(WinUiFontComponent::SystemUi)]     = outNativeSizesPt[static_cast<size_t>(WinUiFontComponent::Message)];
    }

    LOGFONTW iconLf{};
    bool haveIcon = false;
    UINT iconDpi = 96u;
    if (pSpiForDpi && pSpiForDpi(SPI_GETICONTITLELOGFONT, sizeof(iconLf), &iconLf, 0, 96u)) {
        haveIcon = true;
        iconDpi = 96u;
    } else if (SystemParametersInfoW(SPI_GETICONTITLELOGFONT, sizeof(iconLf), &iconLf, 0)) {
        haveIcon = true;
        iconDpi = pGetSysDpi ? pGetSysDpi() : 96u;
        if (iconDpi < 72u || iconDpi > 576u) iconDpi = 96u;
    }
    if (haveIcon) {
        outNativeSizesPt[static_cast<size_t>(WinUiFontComponent::Icon)] = lfToPt(iconLf.lfHeight, iconDpi);
    }
}

std::wstring GetFontSubConfigPath() {
    const std::wstring progPath = GetSaeotDataDir() + L"\\font_sub.ini";
    const std::wstring userPath = GetSaeotUserDataDir() + L"\\font_sub.ini";

    ULONGLONG progFt = 0, userFt = 0;
    const bool hasProg = GetFileLastWriteTime(progPath, progFt);
    const bool hasUser = GetFileLastWriteTime(userPath, userFt);

    if (hasProg && hasUser) {
        return (userFt >= progFt) ? userPath : progPath;
    }
    if (hasUser) return userPath;
    if (hasProg) return progPath;
    return progPath;
}

bool LoadFontSubstitutionSettings(
    FontSubstitutionSettings& outSettings,
    const std::wstring* explicitPath)
{
    outSettings = FontSubstitutionSettings{};

    std::vector<std::wstring> candidates;
    if (explicitPath && !explicitPath->empty()) {
        candidates.push_back(*explicitPath);
    } else {
        const std::wstring progPath = GetSaeotDataDir() + L"\\font_sub.ini";
        const std::wstring userPath = GetSaeotUserDataDir() + L"\\font_sub.ini";
        ULONGLONG progFt = 0, userFt = 0;
        const bool hasProg = GetFileLastWriteTime(progPath, progFt);
        const bool hasUser = GetFileLastWriteTime(userPath, userFt);
        if (hasUser && hasProg) {
            if (userFt >= progFt) {
                candidates.push_back(userPath);
                candidates.push_back(progPath);
            } else {
                candidates.push_back(progPath);
                candidates.push_back(userPath);
            }
        } else if (hasUser) {
            candidates.push_back(userPath);
        } else if (hasProg) {
            candidates.push_back(progPath);
        }
    }

    for (const auto& path : candidates) {
        std::string raw;
        if (ReadUtf8FileAll(path, raw)) {
            return ParseFontSubSettingsUtf8(raw, outSettings);
        }
    }
    return false;
}

bool SaveFontSubstitutionSettings(
    const FontSubstitutionSettings& settings,
    const std::wstring* explicitPath)
{
    ScopedNamedMutex cfgLock(kMutexConfigIniName, 5000);
    const std::string data = SerializeFontSubSettingsUtf8(settings);

    if (explicitPath && !explicitPath->empty()) {
        return WriteUtf8FileAtomic(*explicitPath, data);
    }

    EnsureSaeotDataDirectoryAcls();
    const std::wstring progPath = GetSaeotDataDir() + L"\\font_sub.ini";
    const std::wstring userPath = GetSaeotUserDataDir() + L"\\font_sub.ini";

    bool okProg = WriteUtf8FileAtomic(progPath, data);
    bool okUser = (_wcsicmp(progPath.c_str(), userPath.c_str()) != 0)
        ? WriteUtf8FileAtomic(userPath, data)
        : okProg;

    InvalidateRuntimeFontSubstitutionCache();
    return okProg || okUser;
}

std::vector<std::wstring> EnumerateInstalledSystemFonts(bool forceRefresh) {
    EnsureCatalogLoaded(forceRefresh);
    std::lock_guard<std::mutex> lock(g_catalogMutex);
    return g_catalog.displayNames;
}

std::vector<std::wstring> SearchInstalledSystemFonts(const std::wstring& query, size_t maxResults) {
    std::vector<std::wstring> names = EnumerateInstalledSystemFonts(false);
    std::wstring q = ToLowerW(TrimFontName(query));
    if (q.empty()) {
        if (maxResults > 0 && names.size() > maxResults) names.resize(maxResults);
        return names;
    }

    std::vector<std::wstring> exact;
    std::vector<std::wstring> prefix;
    std::vector<std::wstring> contains;

    for (const auto& nm : names) {
        std::wstring low = ToLowerW(nm);
        if (low == q) {
            exact.push_back(nm);
        } else if (low.rfind(q, 0) == 0) {
            prefix.push_back(nm);
        } else if (low.find(q) != std::wstring::npos) {
            contains.push_back(nm);
        }
    }

    std::vector<std::wstring> out;
    const size_t total = exact.size() + prefix.size() + contains.size();
    const size_t limit = (maxResults > 0) ? std::min(maxResults, total) : total;
    out.reserve(limit);
    auto appendUpTo = [&](const std::vector<std::wstring>& src) {
        for (const auto& s : src) {
            if (out.size() >= limit) return;
            out.push_back(s);
        }
    };
    appendUpTo(exact);
    appendUpTo(prefix);
    appendUpTo(contains);
    return out;
}

std::wstring ResolveCanonicalInstalledFontName(const std::wstring& fontName) {
    std::wstring trimmed = TrimFontName(fontName);
    if (trimmed.empty() || IsInternalOrHiddenFontName(trimmed)) return {};

    std::wstring low = ToLowerW(trimmed);
    EnsureCatalogLoaded(false);
    std::lock_guard<std::mutex> lock(g_catalogMutex);
    auto it = g_catalog.lowerToCanonical.find(low);
    if (it != g_catalog.lowerToCanonical.end()) {
        return it->second;
    }
    return {};
}

bool IsFontInstalledOnSystem(const std::wstring& fontName) {
    return !ResolveCanonicalInstalledFontName(fontName).empty();
}

void InvalidateInstalledFontCatalog() {
    std::lock_guard<std::mutex> lock(g_catalogMutex);
    g_catalog.loaded = false;
    g_catalog.allRegionsLoaded = false;
}

bool IsFontExcludedFromSubstitution(const std::wstring& fontName) noexcept {
    try {
    if (fontName.empty() || fontName[0] == L'@') return true;
    std::wstring low = ToLowerW(fontName);
    static constexpr const wchar_t* kExcludedExact[] = {
        L"symbol", L"marlett", L"webdings", L"wingdings", L"wingdings 2", L"wingdings 3",
        L"saeot symbols", L"segoe ui symbol", L"segoe ui emoji", L"segoe fluent icons",
        L"segoe mdl2 assets", L"hololens mdl2 assets", L"segoe boot semilight",
        L"apple color emoji", L"noto color emoji", L"twemoji", L"cambria math",
        L"ms outlook", L"mt extra", L"bookshelf symbol 7", L"ms reference specialty"
    };
    for (const wchar_t* ex : kExcludedExact) {
        if (low == ex) return true;
    }

    // Exclude Microsoft Office private Cloud Font Preview PUA glyph-atlas fonts (e.g. "msofp_4_43"
    // from flat_officeFontsPreview_*.ttf) where each single glyph in U+F0000..U+F022E renders an
    // entire font name preview; substituting them turns dropdown rows into [X] .notdef tofu boxes!
    if (low.rfind(L"msofp_", 0) == 0) return true;

    static constexpr const wchar_t* kExcludedSub[] = {
        L"emoji", L"icon", L"mdl2", L"fontawesome", L"font awesome",
        L"codicon", L"icomoon", L"dingbat", L"wingding", L"webding",
        L"barcode", L"marlett", L"material symbols", L"saeot symbols",
        L"(saeot)", L"segoe boot", L"glyph", L"symbol",
        L"officefontspreview", L"officefontpreview"
    };
    for (const wchar_t* sub : kExcludedSub) {
        if (low.find(sub) != std::wstring::npos) return true;
    }
    return false;
    } catch (...) {
        return true;
    }
}

SaeotFontGenericStyle ClassifyFontGenericStyle(const std::wstring& fontName, uint8_t gdiPitchAndFamily) noexcept {
    try {
    std::wstring trimmed = TrimFontName(fontName);
    if (trimmed.empty() || IsFontExcludedFromSubstitution(trimmed)) {
        return SaeotFontGenericStyle::None;
    }

    const std::wstring low = ToLowerW(trimmed);
    const std::wstring strippedLow = StripWeightStyleSuffixLower(low);
    const bool hasStripped = (!strippedLow.empty() && strippedLow != low);
    auto matchKey = [&](const wchar_t* f) -> bool {
        return (low == f) || (hasStripped && strippedLow == f);
    };

    // 0. Explicit CSS / generic virtual family names
    if (low == L"monospace" || low == L"fixed" || low == L"ui-monospace") {
        return SaeotFontGenericStyle::FixedWidth;
    }
    if (low == L"serif" || low == L"roman" || low == L"ui-serif") {
        return SaeotFontGenericStyle::Serif;
    }
    if (low == L"sans-serif" || low == L"sans" || low == L"system-ui" ||
        low == L"-apple-system" || low == L"ui-sans-serif") {
        return SaeotFontGenericStyle::SansSerif;
    }

    // 1. Live ground-truth monospace detection from caller LOGFONT or installed DirectWrite/GDI catalog.
    //    Checking real font metadata FIRST matches Windows Terminal's own IDWriteFont1::IsMonospacedFont()
    //    check so ANY installed monospace font (e.g. Jetendard, Monaspace, HackGen, Cica, Sarasa Term,
    //    D2Coding, Intel One Mono, Nerd Font Mono) is NEVER misclassified into SansSerif/Serif, AND
    //    verified proportional script/display fonts whose name contains "mono" (e.g. Monotype Corsiva)
    //    are NEVER falsely hijacked into FixedWidth!
    uint8_t pf = gdiPitchAndFamily;
    bool hasInstalledMonoInfo = false;
    bool installedIsMono = false;
    if (GetCatalogBuildDepth() == 0) {
        std::lock_guard<std::mutex> lock(g_catalogMutex);
        if (g_catalog.loaded) {
            auto mit = g_catalog.lowerToIsMonospace.find(low);
            if (mit == g_catalog.lowerToIsMonospace.end() && hasStripped) {
                mit = g_catalog.lowerToIsMonospace.find(strippedLow);
            }
            if (mit != g_catalog.lowerToIsMonospace.end()) {
                hasInstalledMonoInfo = true;
                installedIsMono = mit->second;
            }
            if (pf == 0) {
                auto pit = g_catalog.lowerToPitchFam.find(low);
                if (pit == g_catalog.lowerToPitchFam.end() && hasStripped) {
                    pit = g_catalog.lowerToPitchFam.find(strippedLow);
                }
                if (pit != g_catalog.lowerToPitchFam.end()) {
                    pf = pit->second;
                }
            }
        }
    }
    if ((gdiPitchAndFamily & 0x03u) == FIXED_PITCH) {
        return SaeotFontGenericStyle::FixedWidth;
    }
    if (hasInstalledMonoInfo && installedIsMono) {
        return SaeotFontGenericStyle::FixedWidth;
    }
    if (!hasInstalledMonoInfo && (pf & 0x03u) == FIXED_PITCH) {
        return SaeotFontGenericStyle::FixedWidth;
    }

    // 2. Exact & well-known Fixed-width / Monospace families (incl. uninstalled / cross-platform names)
    static constexpr const wchar_t* kFixedExact[] = {
        L"courier", L"courier new",
        L"consolas", L"cascadia mono", L"cascadia code", L"lucida console",
        L"jetbrains mono", L"jetendard", L"fira code", L"fira mono", L"source code pro", L"hack",
        L"hackgen", L"inconsolata", L"ubuntu mono", L"roboto mono", L"sf mono", L"menlo", L"monaco",
        L"dejavu sans mono", L"liberation mono", L"noto sans mono", L"d2coding", L"d2coding ligature",
        L"nanumgothiccoding", L"나눔고딕코딩", L"gulimche", L"굴림체", L"dotumche", L"돋움체",
        L"batangche", L"바탕체", L"gungsuhche", L"궁서체", L"ms gothic", L"ｍｓ ゴシック",
        L"nsimsun", L"新宋体", L"mingliu", L"細明體", L"biz udgothic", L"sarasa mono",
        L"sarasa term k", L"sarasa term j", L"sarasa term sc", L"sarasa term tc",
        L"iosevka", L"ibm plex mono", L"intel one mono", L"meslo", L"meslolgs nf", L"caskaydiacove nf",
        L"droid sans mono", L"victor mono", L"maple mono", L"geist mono", L"commitmono",
        L"monaspace neon", L"monaspace argon", L"monaspace krypton", L"monaspace radon", L"monaspace xenon",
        L"0xproto", L"pragmatapro", L"berkeley mono", L"lilex", L"agave", L"cica", L"ricty",
        L"terminus", L"fixedsys", L"terminal", L"anonymous pro", L"ocr a extended", L"fantasque sans mono"
    };
    for (const wchar_t* f : kFixedExact) {
        if (matchKey(f)) return SaeotFontGenericStyle::FixedWidth;
    }
    // Substring heuristic only when the installed font metadata has NOT already proven it proportional!
    if (!hasInstalledMonoInfo || installedIsMono) {
        static constexpr const wchar_t* kFixedSub[] = {
            L"mono", L"monaspace", L"code", L"console", L"courier", L"fixed",
            L"typewriter", L"coding", L"고딕코딩", L"d2coding"
        };
        for (const wchar_t* sub : kFixedSub) {
            if (low.find(sub) != std::wstring::npos) {
                if (wcscmp(sub, L"mono") == 0 && low.find(L"monotype") != std::wstring::npos) continue;
                if (wcscmp(sub, L"code") == 0 && (low.find(L"encode") != std::wstring::npos || low.find(L"decode") != std::wstring::npos)) continue;
                return SaeotFontGenericStyle::FixedWidth;
            }
        }
    }

    // 3. Exact & well-known Serif families
    static constexpr const wchar_t* kSerifExact[] = {
        L"times", L"times new roman", L"georgia", L"cambria",
        L"palatino", L"palatino linotype", L"book antiqua", L"bookman old style",
        L"garamond", L"baskerville", L"constantia", L"sylfaen",
        L"sitka", L"sitka text", L"sitka display", L"sitka heading", L"sitka subheading",
        L"sitka small", L"sitka banner",
        L"batang", L"바탕", L"gungsuh", L"궁서", L"명조",
        L"nanummyeongjo", L"나눔명조", L"kopubbatang", L"kopubworldbatang",
        L"noto serif", L"noto serif kr", L"noto serif jp", L"noto serif sc", L"noto serif tc",
        L"source serif", L"source serif 4", L"ibm plex serif", L"merriweather",
        L"playfair display", L"lora", L"pt serif", L"liberation serif", L"dejavu serif",
        L"simsun", L"宋体", L"pmingliu", L"新細明體", L"ms mincho", L"ms pmincho",
        L"ｍｓ 明朝", L"ｍｓ ｐ明朝", L"yu mincho", L"游明朝", L"biz udmincho", L"biz udpmincho",
        L"hiragino mincho", L"applemyungjo", L"애플명조", L"ridibatang", L"리디바탕",
        L"gowun batang", L"고운바탕", L"maruburi", L"마루부리"
    };
    for (const wchar_t* f : kSerifExact) {
        if (matchKey(f)) return SaeotFontGenericStyle::Serif;
    }
    if (low.find(L"sans") == std::wstring::npos) {
        static constexpr const wchar_t* kSerifSub[] = {
            L"serif", L"mincho", L"myeongjo", L"myungjo", L"명조", L"바탕", L"궁서",
            L"batang", L"gungsuh", L"simsun", L"mingliu", L"garamond", L"palatino",
            L"baskerville", L"georgia", L"cambria", L"times", L"sitka"
        };
        for (const wchar_t* sub : kSerifSub) {
            if (low.find(sub) != std::wstring::npos) return SaeotFontGenericStyle::Serif;
        }
    }

    // 4. Exact & well-known Sans-serif families
    static constexpr const wchar_t* kSansExact[] = {
        L"ms shell dlg", L"ms shell dlg 2", L"ms sans serif", L"microsoft sans serif",
        L"segoe ui", L"segoe ui variable", L"segoe ui variable text",
        L"segoe ui variable display", L"segoe ui variable small",
        L"malgun gothic", L"맑은 고딕", L"arial", L"helvetica", L"helvetica neue",
        L"verdana", L"tahoma", L"calibri", L"aptos", L"candara", L"corbel",
        L"trebuchet ms", L"franklin gothic", L"impact", L"gulim", L"굴림",
        L"dotum", L"돋움", L"고딕", L"nanumgothic", L"나눔고딕",
        L"nanumbarungothic", L"나눔바른고딕", L"nanumsquare", L"나눔스퀘어",
        L"pretendard", L"프리텐다드", L"suit", L"wanted sans",
        L"noto sans", L"noto sans kr", L"noto sans cjk kr", L"noto sans jp",
        L"noto sans sc", L"noto sans tc", L"inter", L"roboto", L"open sans",
        L"lato", L"montserrat", L"source sans", L"source sans 3", L"ibm plex sans",
        L"sf pro", L"sf pro text", L"sf pro display", L"apple sd gothic neo",
        L"yu gothic", L"yu gothic ui", L"游ゴシック", L"meiryo", L"meiryo ui", L"メイリオ",
        L"ms pgothic", L"ms ui gothic", L"ｍｓ ｐゴシック",
        L"microsoft yahei", L"microsoft yahei ui", L"微软雅黑",
        L"microsoft jhenghei", L"microsoft jhenghei ui", L"微軟正黑體",
        L"simhei", L"黑体", L"dejavu sans", L"liberation sans", L"ubuntu", L"cantarell",
        L"nirmala ui", L"leelawadee ui", L"gadugi", L"ebrima", L"bahnschrift"
    };
    for (const wchar_t* f : kSansExact) {
        if (matchKey(f)) return SaeotFontGenericStyle::SansSerif;
    }
    static constexpr const wchar_t* kSansSub[] = {
        L"sans", L"gothic", L"고딕", L"굴림", L"돋움", L"gulim", L"dotum",
        L"yahei", L"jhenghei", L"meiryo", L"pretendard", L"inter", L"roboto",
        L"arial", L"helvetica", L"segoe ui", L"tahoma", L"verdana", L"calibri", L"aptos"
    };
    for (const wchar_t* sub : kSansSub) {
        if (low.find(sub) != std::wstring::npos) return SaeotFontGenericStyle::SansSerif;
    }

    // 5. Fallback to GDI lfPitchAndFamily (passed directly or looked up from installed catalog)
    if (pf != 0) {
        const uint8_t pitch = pf & 0x03u;
        const uint8_t fam   = pf & 0xF0u;
        if (pitch == FIXED_PITCH || (pitch != VARIABLE_PITCH && fam == FF_MODERN)) return SaeotFontGenericStyle::FixedWidth;
        if (fam == FF_ROMAN) return SaeotFontGenericStyle::Serif;
        if (fam == FF_SWISS) return SaeotFontGenericStyle::SansSerif;
    }

    return SaeotFontGenericStyle::None;
    } catch (...) {
        return SaeotFontGenericStyle::None;
    }
}

bool ResolveFontSubstitutionFromSettings(
    const FontSubstitutionSettings& settings,
    const std::wstring& requestedFont,
    uint8_t gdiPitchAndFamily,
    std::wstring& outTargetFont)
{
    auto compiled = CompileSettings(settings);
    return ResolveFromCompiled(*compiled, requestedFont, gdiPitchAndFamily, outTargetFont);
}

bool ResolveWinUiComponentFontFromSettings(
    const FontSubstitutionSettings& settings,
    WinUiFontComponent component,
    const std::wstring& originalOsFont,
    std::wstring& outTargetFont)
{
    auto compiled = CompileSettings(settings);
    return ResolveWinUiComponentFromCompiled(*compiled, component, originalOsFont, outTargetFont);
}

FontSubCycleReport AnalyzeFontSubstitutionCycles(const FontSubstitutionSettings& settings) {
    return AnalyzeFontSubstitutionCyclesImpl(settings);
}

FontSubTraceResult TraceFontSubstitutionFromSettings(
    const FontSubstitutionSettings& settings,
    const std::wstring& requestedFont,
    uint8_t gdiPitchAndFamily)
{
    FontSubTraceResult res{};
    res.requestedFont = TrimFontName(requestedFont);
    if (res.requestedFont.empty()) return res;

    res.isExcluded = IsFontExcludedFromSubstitution(res.requestedFont);
    res.canonicalRequested = ResolveCanonicalInstalledFontName(res.requestedFont);
    res.isInstalled = !res.canonicalRequested.empty();
    res.genericStyle = ClassifyFontGenericStyle(res.requestedFont, gdiPitchAndFamily);
    res.coveredRegions = res.isInstalled
        ? GetInstalledFontUnicodeRegions(res.canonicalRequested)
        : GetEffectiveSourceFontUnicodeRegions(res.requestedFont);
    res.effectiveFont = res.isInstalled ? res.canonicalRequested : res.requestedFont;

    auto compiled = CompileSettings(settings);
    if (!compiled->enabled || res.isExcluded) return res;

    const std::wstring reqLow = ToLowerW(res.requestedFont);
    const std::wstring strippedLow = StripWeightStyleSuffixLower(reqLow);
    const bool hasStripped = (!strippedLow.empty() && strippedLow != reqLow);

    // Check Tier 1 first (including cycle-blocked custom matches and weight-stripped base matches!)
    if (!compiled->customSourceToTarget.empty()) {
        auto it = compiled->customSourceToTarget.find(reqLow);
        if (it == compiled->customSourceToTarget.end() && hasStripped) {
            it = compiled->customSourceToTarget.find(strippedLow);
        }
        if (it != compiled->customSourceToTarget.end()) {
            res.matchedTier = 1;
            res.matchedRuleIndex = it->second.ruleIndex;
            if (it->second.blockedByCycle) {
                res.blockedByCycle = true;
                for (const auto& iss : compiled->cycleReport.issues) {
                    if (iss.blocksAtRuntime && iss.ownerTier == FontSubOwnerTier::CustomRule &&
                        !iss.isRegionFallback && iss.ruleIndex == it->second.ruleIndex) {
                        res.cycleChainText = iss.cycleChainText;
                        break;
                    }
                }
                return res;
            }
            if (!it->second.target.empty()) {
                const bool sameFam = AreSameFontFamilyByAlias(it->second.target, res.requestedFont);
                const bool hasRegOv = (it->second.ruleIndex < compiled->customRulePolicies.size()) &&
                                      compiled->customRulePolicies[it->second.ruleIndex].HasAnyRegionFallback();
                if (!sameFam || hasRegOv) {
                    res.substituted = true;
                    res.effectiveFont = it->second.target;
                    if (it->second.ruleIndex < compiled->customRulePolicies.size()) {
                        res.policy = compiled->customRulePolicies[it->second.ruleIndex];
                    }
                }
            }
            return res;
        }
    }

    // Check Tier 2 (Windows UI direct faces — including cycle-blocked WinUI slots!)
    if (compiled->winUiEnabled) {
        const CompiledSlotTarget* winSlot = nullptr;
        if ((TryResolveWinUiDirectFace(*compiled, reqLow, winSlot) ||
             (hasStripped && TryResolveWinUiDirectFace(*compiled, strippedLow, winSlot))) && winSlot) {
            res.matchedTier = 2;
            if (winSlot->blockedByCycle) {
                res.blockedByCycle = true;
                WinUiFontComponent primary = WinUiFontComponent::SystemUi;
                WinUiFontComponent fallback = WinUiFontComponent::SystemUi;
                if (TryClassifyWinUiDirectComponent(*compiled, reqLow, primary, fallback) ||
                    (hasStripped && TryClassifyWinUiDirectComponent(*compiled, strippedLow, primary, fallback))) {
                    auto issues = compiled->cycleReport.IssuesForWinUiSlot(primary);
                    if (issues.empty() && fallback != primary) {
                        issues = compiled->cycleReport.IssuesForWinUiSlot(fallback);
                    }
                    if (!issues.empty()) res.cycleChainText = issues.front().cycleChainText;
                }
                return res;
            }
            if (!winSlot->effectiveTarget.empty() && !AreSameFontFamilyByAlias(winSlot->effectiveTarget, res.requestedFont)) {
                res.substituted = true;
                res.effectiveFont = winSlot->effectiveTarget;
                res.policy = winSlot->policy;
            }
            return res;
        }
    }

    // Check Tier 3 (Common Style — including cycle-blocked Common Style slots!)
    if (compiled->commonStyleEnabled) {
        int commonIdx = -1;
        const CompiledSlotTarget* cSlot = nullptr;
        if (res.genericStyle == SaeotFontGenericStyle::SansSerif)       { commonIdx = 0; cSlot = &compiled->sansSlot; }
        else if (res.genericStyle == SaeotFontGenericStyle::Serif)      { commonIdx = 1; cSlot = &compiled->serifSlot; }
        else if (res.genericStyle == SaeotFontGenericStyle::FixedWidth) { commonIdx = 2; cSlot = &compiled->fixedSlot; }
        if (cSlot && cSlot->blockedByCycle) {
            res.matchedTier = 3;
            res.blockedByCycle = true;
            auto issues = compiled->cycleReport.IssuesForCommonSlot(commonIdx);
            if (!issues.empty()) res.cycleChainText = issues.front().cycleChainText;
            return res;
        }
        std::wstring outTgt;
        RuntimeFontSubPolicy outPol{};
        if (ResolveFromCompiled(*compiled, res.requestedFont, gdiPitchAndFamily, outTgt, &outPol)) {
            res.matchedTier = 3;
            res.substituted = true;
            res.effectiveFont = outTgt;
            res.policy = outPol;
        }
    }
    return res;
}

FontSubPriorityReport AnalyzeFontSubstitutionPriorities(
    const FontSubstitutionSettings& settings,
    const std::wstring* nativeFontsOverride)
{
    FontSubPriorityReport report{};

    std::wstring nativeFonts[kWinUiFontComponentCount];
    if (nativeFontsOverride) {
        for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
            nativeFonts[i] = TrimFontName(nativeFontsOverride[i]);
            if (nativeFonts[i].empty()) nativeFonts[i] = L"Segoe UI";
        }
    } else {
        QueryNativeWinUiComponentFonts(nativeFonts);
    }

    // Build custom-rule lookup honoring each category's enable switch so the Settings UI
    // shows exact live priority conflict/adjustment explanations (while still reporting rule-tab
    // circular reference issues on draft rules even before Rules tab is ticked ON!).
    FontSubstitutionSettings analysisCopy = settings;
    analysisCopy.enabled = true;
    auto compiled = CompileSettings(analysisCopy);
    report.cycles = AnalyzeFontSubstitutionCyclesImpl(settings, nativeFonts);

    auto findCycleChainForRule = [&](size_t ruleIdx) -> std::wstring {
        for (const auto& iss : compiled->cycleReport.issues) {
            if (iss.blocksAtRuntime && !iss.isRegionFallback && iss.ruleIndex == ruleIdx) {
                return iss.cycleChainText;
            }
        }
        return {};
    };

    // 1. Analyze all 7 Windows UI System Font components (2nd priority vs 1st-priority Custom Rules)
    int nativeSizesPt[kWinUiFontComponentCount];
    QueryNativeWinUiComponentFontSizesPt(nativeSizesPt);

    for (size_t i = 0; i < kWinUiFontComponentCount; ++i) {
        const auto comp = static_cast<WinUiFontComponent>(i);
        auto& res = report.winUi[i];
        res.component = comp;
        res.configuredFont = TrimFontName(settings.winUi.fonts[i]);
        res.configuredSizePt = ClampWinUiFontSizePt(settings.winUi.fontSizesPt[i]);
        res.nativeSizePt = nativeSizesPt[i];
        const int effSz = ResolveEffectiveWinUiComponentFontSizePt(settings, comp);
        res.effectiveSizePt = (effSz > 0) ? effSz : res.nativeSizePt;

        const std::wstring canonicalCfg = res.configuredFont.empty()
            ? std::wstring{}
            : ResolveCanonicalInstalledFontName(res.configuredFont);
        res.isUninstalled = !res.configuredFont.empty() && canonicalCfg.empty();

        // Check 1A: Does a 1st-priority Custom Rule override the component's underlying OS font directly?
        std::vector<std::wstring> osProbes;
        osProbes.push_back(nativeFonts[i]);
        if (comp == WinUiFontComponent::SystemUi) {
            osProbes.push_back(L"Segoe UI");
            osProbes.push_back(L"Segoe UI Variable");
            osProbes.push_back(L"Segoe UI Variable Text");
        } else if (comp == WinUiFontComponent::Message) {
            osProbes.push_back(L"MS Shell Dlg");
            osProbes.push_back(L"MS Shell Dlg 2");
        }

        const CompiledCustomMatch* directOsMatch = nullptr;
        std::wstring matchedOsFont;
        for (const auto& probe : osProbes) {
            if (const CompiledCustomMatch* m = LookupCustomRuleForFont(compiled->customSourceToTarget, probe)) {
                directOsMatch = m;
                matchedOsFont = probe;
                break;
            }
        }

        // Check 1B: Does a 1st-priority Custom Rule redirect/clear the configured target font itself?
        const CompiledCustomMatch* targetMatch = nullptr;
        if (!res.configuredFont.empty()) {
            targetMatch = LookupCustomRuleForFont(compiled->customSourceToTarget, res.configuredFont, canonicalCfg);
        }

        if (directOsMatch) {
            res.effectiveFont = directOsMatch->target;
            // Emit priority-adjustment reason when the user configured a font for this component
            // that is superseded by a 1st-priority Custom Rule directly matching the OS font.
            if (!res.configuredFont.empty()) {
                FontPriorityAdjustment adj{};
                if (directOsMatch->blockedByCycle) {
                    adj.kind              = PriorityAdjustmentKind::TargetBlockedByCycle;
                    adj.ruleIndex         = directOsMatch->ruleIndex;
                    adj.configuredFont    = res.configuredFont;
                    adj.effectiveFont     = L"";
                    adj.conflictingSource = findCycleChainForRule(directOsMatch->ruleIndex);
                    if (adj.conflictingSource.empty()) adj.conflictingSource = matchedOsFont;
                    adj.ruleTargetFont    = L"";
                } else {
                    adj.kind              = PriorityAdjustmentKind::SystemSourceOverriddenByCustom;
                    adj.ruleIndex         = directOsMatch->ruleIndex;
                    adj.configuredFont    = res.configuredFont;
                    adj.effectiveFont     = directOsMatch->target;
                    adj.conflictingSource = matchedOsFont;
                    adj.ruleTargetFont    = directOsMatch->target;
                }
                res.adjustments.push_back(std::move(adj));
            }
        } else if (!res.configuredFont.empty()) {
            if (targetMatch) {
                res.effectiveFont = targetMatch->target;
                FontPriorityAdjustment adj{};
                if (targetMatch->blockedByCycle) {
                    adj.kind              = PriorityAdjustmentKind::TargetBlockedByCycle;
                    adj.conflictingSource = findCycleChainForRule(targetMatch->ruleIndex);
                    if (adj.conflictingSource.empty()) adj.conflictingSource = res.configuredFont;
                } else {
                    adj.kind = targetMatch->target.empty()
                        ? PriorityAdjustmentKind::TargetClearedByCustomRule
                        : PriorityAdjustmentKind::TargetRedirectedByCustomRule;
                    adj.conflictingSource = res.configuredFont;
                }
                adj.ruleIndex         = targetMatch->ruleIndex;
                adj.configuredFont    = res.configuredFont;
                adj.effectiveFont     = targetMatch->target;
                adj.ruleTargetFont    = targetMatch->target;
                res.adjustments.push_back(std::move(adj));
            } else if (!res.isUninstalled && !IsFontExcludedFromSubstitution(canonicalCfg)) {
                res.effectiveFont = canonicalCfg;
            }
        }
        // Strict cycle enforcement: if this WinUI component participates in a circular reference
        // (including cross-tier Tier 2 <-> Tier 1 loops), always fall back to OS system default!
        if (report.cycles.IsWinUiSlotBlocked(comp)) {
            res.effectiveFont.clear();
        }
    }

    // 2. Analyze all 3 Common Styles (3rd priority vs 1st-priority Custom Rules & 2nd-priority Windows UI)
    const SaeotFontGenericStyle styles[3] = {
        SaeotFontGenericStyle::SansSerif,
        SaeotFontGenericStyle::Serif,
        SaeotFontGenericStyle::FixedWidth
    };
    const std::wstring* commonSlots[3] = {
        &settings.sansSerifFont,
        &settings.serifFont,
        &settings.fixedWidthFont
    };

    for (size_t s = 0; s < 3; ++s) {
        auto& res = report.common[s];
        res.style          = styles[s];
        res.configuredFont = TrimFontName(*commonSlots[s]);

        const std::wstring canonicalCfg = res.configuredFont.empty()
            ? std::wstring{}
            : ResolveCanonicalInstalledFontName(res.configuredFont);
        res.isUninstalled = !res.configuredFont.empty() && canonicalCfg.empty();

        // 2A: Configured Common Style representative font is itself redirected/cleared/blocked by a 1st-priority Custom Rule!
        if (!res.configuredFont.empty()) {
            if (const CompiledCustomMatch* m = LookupCustomRuleForFont(compiled->customSourceToTarget, res.configuredFont, canonicalCfg)) {
                res.effectiveFont = m->target;
                FontPriorityAdjustment adj{};
                if (m->blockedByCycle) {
                    adj.kind              = PriorityAdjustmentKind::TargetBlockedByCycle;
                    adj.conflictingSource = findCycleChainForRule(m->ruleIndex);
                    if (adj.conflictingSource.empty()) adj.conflictingSource = res.configuredFont;
                } else {
                    adj.kind = m->target.empty()
                        ? PriorityAdjustmentKind::TargetClearedByCustomRule
                        : PriorityAdjustmentKind::TargetRedirectedByCustomRule;
                    adj.conflictingSource = res.configuredFont;
                }
                adj.ruleIndex         = m->ruleIndex;
                adj.configuredFont    = res.configuredFont;
                adj.effectiveFont     = m->target;
                adj.ruleTargetFont    = m->target;
                res.adjustments.push_back(std::move(adj));
            } else if (!res.isUninstalled && !IsFontExcludedFromSubstitution(canonicalCfg)) {
                res.effectiveFont = canonicalCfg;
            }
        }
        // Strict cycle enforcement: if this Common Style slot participates in a circular reference
        // (e.g. Sans-serif <-> Serif cross-style loop or Tier 3 <-> Tier 1 loop), keep system default!
        if (report.cycles.IsCommonSlotBlocked(static_cast<int>(s))) {
            res.effectiveFont.clear();
        }

        // Only report partial/tier overrides when this Common Style slot actually has a configured font
        if (!res.configuredFont.empty()) {
            // 2B: Individual source fonts of this generic style claimed by 1st-priority Custom Rules (when enabled)
            if (settings.rulesEnabled)
            for (size_t rIdx = 0; rIdx < settings.rules.size(); ++rIdx) {
                const auto& rule = settings.rules[rIdx];
                if (rule.sources.empty()) continue;
                std::wstring matchedSrcs;
                for (const auto& srcRaw : rule.sources) {
                    std::wstring src = TrimFontName(srcRaw);
                    if (src.empty()) continue;
                    // Skip if this is already covered by 2A (same font as configuredFont)
                    if (_wcsicmp(src.c_str(), res.configuredFont.c_str()) == 0) continue;
                    if (ClassifyFontGenericStyle(src, 0u) == styles[s]) {
                        if (!matchedSrcs.empty()) matchedSrcs += L", ";
                        matchedSrcs += src;
                    }
                }
                if (!matchedSrcs.empty()) {
                    std::wstring effRuleTgt = rule.target.empty()
                        ? std::wstring{}
                        : ResolveCanonicalInstalledFontName(rule.target);
                    FontPriorityAdjustment adj{};
                    adj.kind              = PriorityAdjustmentKind::StylePartiallyOverriddenByCustom;
                    adj.ruleIndex         = rIdx;
                    adj.configuredFont    = res.configuredFont;
                    adj.effectiveFont     = res.effectiveFont;
                    adj.conflictingSource = matchedSrcs;
                    adj.ruleTargetFont    = effRuleTgt;
                    res.adjustments.push_back(std::move(adj));
                }
            }

            // 2C: 2nd-priority Windows UI System Font(s) overriding this 3rd-priority Common Style
            if (settings.winUi.enabled) {
                std::wstring winUiList;
                for (size_t wi = 0; wi < kWinUiFontComponentCount; ++wi) {
                    const auto& wRes = report.winUi[wi];
                    if (wRes.configuredFont.empty() || wRes.effectiveFont.empty()) continue;
                    if (ClassifyFontGenericStyle(nativeFonts[wi], 0u) == styles[s]) {
                        if (!winUiList.empty()) winUiList += L", ";
                        winUiList += std::wstring(WinUiComponentToIniKey(static_cast<WinUiFontComponent>(wi))) +
                                     L":" + wRes.effectiveFont;
                    }
                }
                if (!winUiList.empty()) {
                    FontPriorityAdjustment adj{};
                    adj.kind              = PriorityAdjustmentKind::StyleOverriddenByWinUi;
                    adj.configuredFont    = res.configuredFont;
                    adj.effectiveFont     = res.effectiveFont;
                    adj.conflictingSource = winUiList;
                    res.adjustments.push_back(std::move(adj));
                }
            }
        }
    }

    return report;
}

bool IsFontSubstitutionBypassedForCurrentProcess() noexcept {
    try {
        if (g_runtimeBypassOverride.load(std::memory_order_acquire)) return true;
        if (!g_runtimeBypassInit.load(std::memory_order_acquire)) {
            std::wstring proc = GetCurrentProcessNameLower();
            bool isTray = (proc == L"saeot_tray.exe");
            g_runtimeBypassSelfTray.store(isTray, std::memory_order_release);
            g_runtimeBypassInit.store(true, std::memory_order_release);
        }
        return g_runtimeBypassSelfTray.load(std::memory_order_acquire);
    } catch (...) {
        return false;
    }
}

void SetRuntimeFontSubstitutionBypass(bool bypass) noexcept {
    g_runtimeBypassOverride.store(bypass, std::memory_order_release);
}

void SetRuntimeFontSubstitutionOverride(const FontSubstitutionSettings* settings) {
    if (settings) {
        std::shared_ptr<const CompiledRuntimeFontSub> compiled;
        {
            ScopedRuntimeCompileDepth compileGuard;
            compiled = CompileSettings(*settings);
        }
        std::lock_guard<std::mutex> lock(g_runtimeMutex);
        g_runtimeTestOverride = *settings;
        g_runtimeHasTestOverride.store(true, std::memory_order_release);
        g_runtimeCompiled = std::move(compiled);
        g_runtimeHasEffective.store(g_runtimeCompiled->hasAnyEffectiveRule, std::memory_order_release);
        g_runtimeHasWinUiEffective.store(g_runtimeCompiled->hasAnyEffectiveWinUiOrCustom, std::memory_order_release);
    } else {
        std::lock_guard<std::mutex> lock(g_runtimeMutex);
        g_runtimeHasTestOverride.store(false, std::memory_order_release);
        g_runtimeCompiled.reset();
        g_runtimeCachedGen.store(-999999, std::memory_order_release);
        g_runtimeHasEffective.store(false, std::memory_order_release);
        g_runtimeHasWinUiEffective.store(false, std::memory_order_release);
    }
}

void InvalidateRuntimeFontSubstitutionCache() noexcept {
    try {
        if (GetRuntimeCompileDepth() > 0) return;
        std::lock_guard<std::mutex> lock(g_runtimeMutex);
        if (!g_runtimeHasTestOverride.load(std::memory_order_acquire)) {
            g_runtimeCompiled.reset();
            g_runtimeCachedGen.store(-999999, std::memory_order_release);
        }
    } catch (...) {}
}

bool HasActiveRuntimeFontSubstitution(LONG currentGeneration) noexcept {
    try {
        if (GetRuntimeCompileDepth() > 0 || GetCatalogBuildDepth() > 0) return false;
        if (IsFontSubstitutionBypassedForCurrentProcess()) return false;
        if (g_runtimeHasTestOverride.load(std::memory_order_acquire)) {
            return g_runtimeHasEffective.load(std::memory_order_acquire);
        }
        if (g_runtimeCachedGen.load(std::memory_order_acquire) == currentGeneration) {
            return g_runtimeHasEffective.load(std::memory_order_acquire);
        }
        auto compiled = GetOrReloadCompiledRuntime(currentGeneration);
        return compiled && compiled->hasAnyEffectiveRule;
    } catch (...) {
        return false;
    }
}

bool HasActiveRuntimeWinUiFontSubstitution(LONG currentGeneration) noexcept {
    try {
        if (GetRuntimeCompileDepth() > 0 || GetCatalogBuildDepth() > 0) return false;
        if (IsFontSubstitutionBypassedForCurrentProcess()) return false;
        if (g_runtimeHasTestOverride.load(std::memory_order_acquire)) {
            return g_runtimeHasEffective.load(std::memory_order_acquire);
        }
        if (g_runtimeCachedGen.load(std::memory_order_acquire) == currentGeneration) {
            return g_runtimeHasEffective.load(std::memory_order_acquire);
        }
        auto compiled = GetOrReloadCompiledRuntime(currentGeneration);
        return compiled && compiled->hasAnyEffectiveRule;
    } catch (...) {
        return false;
    }
}

const wchar_t* FontUnicodeRegionToIniKey(FontUnicodeRegion r) noexcept {
    const size_t idx = static_cast<size_t>(r);
    return (idx < kFontUnicodeRegionCount) ? kUnicodeRegionMetas[idx].iniKey : L"LatinBasic";
}

const wchar_t* FontUnicodeRegionToCliKey(FontUnicodeRegion r) noexcept {
    const size_t idx = static_cast<size_t>(r);
    return (idx < kFontUnicodeRegionCount) ? kUnicodeRegionMetas[idx].cliKey : L"latin";
}

bool ParseFontUnicodeRegionKey(const std::wstring& raw, FontUnicodeRegion& outRegion) noexcept {
    try {
        std::wstring k = ToLowerW(TrimFontName(raw));
        if (k.empty()) return false;
        for (size_t i = 0; i < kFontUnicodeRegionCount; ++i) {
            const auto& m = kUnicodeRegionMetas[i];
            if (_wcsicmp(k.c_str(), m.iniKey) == 0 || _wcsicmp(k.c_str(), m.cliKey) == 0) {
                outRegion = m.region;
                return true;
            }
        }
        // Friendly shorthand aliases for CLI users
        if (k == L"latinbasic" || k == L"ascii" || k == L"en") { outRegion = FontUnicodeRegion::LatinBasic; return true; }
        if (k == L"latinextended" || k == L"latinext" || k == L"euro") { outRegion = FontUnicodeRegion::LatinExtended; return true; }
        if (k == L"vi" || k == L"viet") { outRegion = FontUnicodeRegion::Vietnamese; return true; }
        if (k == L"el" || k == L"gr") { outRegion = FontUnicodeRegion::Greek; return true; }
        if (k == L"ru" || k == L"cyril") { outRegion = FontUnicodeRegion::Cyrillic; return true; }
        if (k == L"he" || k == L"heb") { outRegion = FontUnicodeRegion::Hebrew; return true; }
        if (k == L"ar" || k == L"arab") { outRegion = FontUnicodeRegion::Arabic; return true; }
        if (k == L"th") { outRegion = FontUnicodeRegion::Thai; return true; }
        if (k == L"hi" || k == L"deva" || k == L"hindi") { outRegion = FontUnicodeRegion::Devanagari; return true; }
        if (k == L"ko" || k == L"kr" || k == L"korean") { outRegion = FontUnicodeRegion::Hangul; return true; }
        if (k == L"jp-kana" || k == L"hiragana" || k == L"katakana") { outRegion = FontUnicodeRegion::JapaneseKana; return true; }
        if (k == L"jp" || k == L"ja" || k == L"kanji" || k == L"cjk-jp" || k == L"jp-kanji") { outRegion = FontUnicodeRegion::CjkKanjiJp; return true; }
        if (k == L"sc" || k == L"zh-cn" || k == L"zh-hans" || k == L"hanzi" || k == L"cjk-sc" || k == L"cn") { outRegion = FontUnicodeRegion::CjkHanziSc; return true; }
        if (k == L"tc" || k == L"zh-tw" || k == L"zh-hant" || k == L"hanja" || k == L"cjk-tc" || k == L"tw") { outRegion = FontUnicodeRegion::CjkHanjaTc; return true; }
        if (k == L"sym" || k == L"punct" || k == L"symbolspunct") { outRegion = FontUnicodeRegion::SymbolsPunct; return true; }
        return false;
    } catch (...) {
        return false;
    }
}

const wchar_t* GetFontUnicodeRegionSample(FontUnicodeRegion r) noexcept {
    const size_t idx = static_cast<size_t>(r);
    return (idx < kFontUnicodeRegionCount) ? kUnicodeRegionMetas[idx].sampleText : L"";
}

const char* GetFontUnicodeRegionI18nKey(FontUnicodeRegion r) noexcept {
    const size_t idx = static_cast<size_t>(r);
    return (idx < kFontUnicodeRegionCount) ? kUnicodeRegionMetas[idx].i18nKey : "gui.fontsub.region.latin_basic";
}

size_t GetCandidateRegionsForCodepoint(
    uint32_t cp,
    const wchar_t* localeName,
    FontUnicodeRegion outRegions[3]) noexcept
{
    if (!outRegions) return 0;
    // Ignore control / invisible format / variation selectors
    if (cp < 0x20u || cp == 0x7Fu ||
        (cp >= 0x200Bu && cp <= 0x200Fu) ||
        (cp >= 0x202Au && cp <= 0x202Eu) ||
        (cp >= 0x2060u && cp <= 0x2069u) ||
        (cp >= 0xFE00u && cp <= 0xFE0Fu) ||
        cp == 0xFEFFu) {
        return 0;
    }

    if (cp >= 0x0020u && cp <= 0x007Eu) {
        outRegions[0] = FontUnicodeRegion::LatinBasic;
        return 1;
    }
    if ((cp >= 0x1EA0u && cp <= 0x1EF9u) ||
        cp == 0x01A0u || cp == 0x01A1u || cp == 0x01AFu || cp == 0x01B0u) {
        outRegions[0] = FontUnicodeRegion::Vietnamese;
        return 1;
    }
    if (cp == 0x0102u || cp == 0x0103u || cp == 0x0110u || cp == 0x0111u) {
        outRegions[0] = FontUnicodeRegion::Vietnamese;
        outRegions[1] = FontUnicodeRegion::LatinExtended;
        return 2;
    }
    if ((cp >= 0x00C0u && cp <= 0x00D6u) ||
        (cp >= 0x00D8u && cp <= 0x00F6u) ||
        (cp >= 0x00F8u && cp <= 0x024Fu) ||
        (cp >= 0x1E00u && cp <= 0x1EFFu)) {
        outRegions[0] = FontUnicodeRegion::LatinExtended;
        return 1;
    }
    if ((cp >= 0x0370u && cp <= 0x03FFu) || (cp >= 0x1F00u && cp <= 0x1FFFu)) {
        outRegions[0] = FontUnicodeRegion::Greek;
        return 1;
    }
    if ((cp >= 0x0400u && cp <= 0x052Fu) ||
        (cp >= 0x2DE0u && cp <= 0x2DFFu) ||
        (cp >= 0xA640u && cp <= 0xA69Fu)) {
        outRegions[0] = FontUnicodeRegion::Cyrillic;
        return 1;
    }
    if ((cp >= 0x0590u && cp <= 0x05FFu) || (cp >= 0xFB1Du && cp <= 0xFB4Fu)) {
        outRegions[0] = FontUnicodeRegion::Hebrew;
        return 1;
    }
    if ((cp >= 0x0600u && cp <= 0x06FFu) ||
        (cp >= 0x0750u && cp <= 0x077Fu) ||
        (cp >= 0x08A0u && cp <= 0x08FFu) ||
        (cp >= 0xFB50u && cp <= 0xFDFFu) ||
        (cp >= 0xFE70u && cp <= 0xFEFFu)) {
        outRegions[0] = FontUnicodeRegion::Arabic;
        return 1;
    }
    if ((cp >= 0x0900u && cp <= 0x097Fu) || (cp >= 0xA8E0u && cp <= 0xA8FFu)) {
        outRegions[0] = FontUnicodeRegion::Devanagari;
        return 1;
    }
    if (cp >= 0x0E00u && cp <= 0x0E7Fu) {
        outRegions[0] = FontUnicodeRegion::Thai;
        return 1;
    }
    if ((cp >= 0x1100u && cp <= 0x11FFu) ||
        (cp >= 0x3130u && cp <= 0x318Fu) ||
        (cp >= 0xA960u && cp <= 0xA97Fu) ||
        (cp >= 0xAC00u && cp <= 0xD7FFu)) {
        outRegions[0] = FontUnicodeRegion::Hangul;
        return 1;
    }
    if ((cp >= 0x3040u && cp <= 0x30FFu) ||
        (cp >= 0x31F0u && cp <= 0x31FFu) ||
        (cp >= 0xFF65u && cp <= 0xFF9Fu) ||
        (cp >= 0x1B000u && cp <= 0x1B16Fu)) {
        outRegions[0] = FontUnicodeRegion::JapaneseKana;
        return 1;
    }
    if ((cp >= 0x3400u && cp <= 0x4DBFu) ||
        (cp >= 0x4E00u && cp <= 0x9FFFu) ||
        (cp >= 0xF900u && cp <= 0xFAFFu) ||
        (cp >= 0x20000u && cp <= 0x2FA1Fu)) {
        if (IsJpSpecificKanjiCp(cp)) {
            outRegions[0] = FontUnicodeRegion::CjkKanjiJp;
            return 1;
        }
        if (IsScSpecificHanziCp(cp)) {
            outRegions[0] = FontUnicodeRegion::CjkHanziSc;
            return 1;
        }
        if (localeName && localeName[0] != L'\0') {
            if (_wcsnicmp(localeName, L"ja", 2) == 0) {
                outRegions[0] = FontUnicodeRegion::CjkKanjiJp;
                outRegions[1] = FontUnicodeRegion::CjkHanjaTc;
                outRegions[2] = FontUnicodeRegion::CjkHanziSc;
                return 3;
            }
            if (_wcsnicmp(localeName, L"zh-cn", 5) == 0 ||
                _wcsnicmp(localeName, L"zh-sg", 5) == 0 ||
                _wcsnicmp(localeName, L"zh-hans", 7) == 0) {
                outRegions[0] = FontUnicodeRegion::CjkHanziSc;
                outRegions[1] = FontUnicodeRegion::CjkHanjaTc;
                outRegions[2] = FontUnicodeRegion::CjkKanjiJp;
                return 3;
            }
        }
        outRegions[0] = FontUnicodeRegion::CjkHanjaTc;
        outRegions[1] = FontUnicodeRegion::CjkKanjiJp;
        outRegions[2] = FontUnicodeRegion::CjkHanziSc;
        return 3;
    }
    if ((cp >= 0x00A0u && cp <= 0x00BFu) || cp == 0x00D7u || cp == 0x00F7u ||
        (cp >= 0x2000u && cp <= 0x20CFu) ||
        (cp >= 0x2100u && cp <= 0x27BFu) ||
        (cp >= 0x2900u && cp <= 0x2BFFu) ||
        (cp >= 0x3000u && cp <= 0x303Fu) ||
        (cp >= 0xFE10u && cp <= 0xFE6Fu) ||
        (cp >= 0xFF01u && cp <= 0xFF64u) ||
        (cp >= 0xFFE0u && cp <= 0xFFEEu)) {
        outRegions[0] = FontUnicodeRegion::SymbolsPunct;
        return 1;
    }

    return 0;
}

std::vector<FontUnicodeCodepointRange> GetFontUnicodeRegionRanges(FontUnicodeRegion r) {
    switch (r) {
        case FontUnicodeRegion::LatinBasic:
            return { { 0x0020u, 0x007Eu } };
        case FontUnicodeRegion::LatinExtended:
            return { { 0x00C0u, 0x00D6u }, { 0x00D8u, 0x00F6u }, { 0x00F8u, 0x024Fu }, { 0x1E00u, 0x1E9Fu } };
        case FontUnicodeRegion::Vietnamese:
            return { { 0x0102u, 0x0103u }, { 0x0110u, 0x0111u }, { 0x01A0u, 0x01A1u }, { 0x01AFu, 0x01B0u }, { 0x1EA0u, 0x1EF9u } };
        case FontUnicodeRegion::Greek:
            return { { 0x0370u, 0x03FFu }, { 0x1F00u, 0x1FFFu } };
        case FontUnicodeRegion::Cyrillic:
            return { { 0x0400u, 0x052Fu }, { 0x2DE0u, 0x2DFFu }, { 0xA640u, 0xA69Fu } };
        case FontUnicodeRegion::Hebrew:
            return { { 0x0590u, 0x05FFu }, { 0xFB1Du, 0xFB4Fu } };
        case FontUnicodeRegion::Arabic:
            return { { 0x0600u, 0x06FFu }, { 0x0750u, 0x077Fu }, { 0x08A0u, 0x08FFu }, { 0xFB50u, 0xFDFFu }, { 0xFE70u, 0xFEFFu } };
        case FontUnicodeRegion::Thai:
            return { { 0x0E00u, 0x0E7Fu } };
        case FontUnicodeRegion::Devanagari:
            return { { 0x0900u, 0x097Fu }, { 0xA8E0u, 0xA8FFu } };
        case FontUnicodeRegion::Hangul:
            return { { 0x1100u, 0x11FFu }, { 0x3130u, 0x318Fu }, { 0xA960u, 0xA97Fu }, { 0xAC00u, 0xD7FFu } };
        case FontUnicodeRegion::JapaneseKana:
            return { { 0x3040u, 0x30FFu }, { 0x31F0u, 0x31FFu }, { 0xFF65u, 0xFF9Fu } };
        case FontUnicodeRegion::CjkKanjiJp:
        case FontUnicodeRegion::CjkHanziSc:
        case FontUnicodeRegion::CjkHanjaTc:
            return { { 0x3400u, 0x4DBFu }, { 0x4E00u, 0x9FFFu }, { 0xF900u, 0xFAFFu }, { 0x20000u, 0x2FA1Fu } };
        case FontUnicodeRegion::SymbolsPunct:
            return { { 0x00A0u, 0x00BFu }, { 0x00D7u, 0x00D7u }, { 0x00F7u, 0x00F7u },
                     { 0x2000u, 0x20CFu }, { 0x2100u, 0x27BFu }, { 0x3000u, 0x303Fu },
                     { 0xFF01u, 0xFF64u }, { 0xFFE0u, 0xFFEEu } };
        default:
            return {};
    }
}

FontUnicodeRegionMask GetInstalledFontUnicodeRegions(const std::wstring& fontName) {
    std::wstring trimmed = TrimFontName(fontName);
    if (trimmed.empty() || IsInternalOrHiddenFontName(trimmed)) return 0u;
    EnsureCatalogLoaded(false);
    std::wstring low = ToLowerW(trimmed);
    std::wstring canonical;
    {
        std::lock_guard<std::mutex> lock(g_catalogMutex);
        auto it = g_catalog.lowerToRegions.find(low);
        if (it != g_catalog.lowerToRegions.end()) return it->second;
        auto cit = g_catalog.lowerToCanonical.find(low);
        if (cit == g_catalog.lowerToCanonical.end()) return 0u;
        canonical = cit->second;
        std::wstring canonLow = ToLowerW(canonical);
        auto rit = g_catalog.lowerToRegions.find(canonLow);
        if (rit != g_catalog.lowerToRegions.end()) return rit->second;
        if (g_catalog.allRegionsLoaded) return 0u;
    }

    // Lazy single-font 15-region cmap probe (strictly OUTSIDE g_catalogMutex).
    const FontUnicodeRegionMask mask = ComputeSingleInstalledFontRegionMask(canonical, trimmed);
    {
        std::lock_guard<std::mutex> lock(g_catalogMutex);
        if (g_catalog.loaded) {
            std::wstring canonLow = ToLowerW(canonical);
            g_catalog.lowerToRegions[low] = mask;
            g_catalog.lowerToRegions[canonLow] = mask;
            std::vector<std::wstring> als;
            CollectAliasesForLower(canonLow, als);
            for (const auto& a : als) {
                g_catalog.lowerToRegions[a] = mask;
            }
        }
    }
    return mask;
}

FontGdiStandardGaspSupport EvaluateGaspTableForUiGdiStandard(
    bool hasGlyf,
    bool hasCff,
    const uint8_t* gaspBytes,
    size_t gaspSize) noexcept
{
    // OpenType CFF (.otf) fonts ignore 'gasp' in Windows GDI and always grayscale-AA under Standard smoothing.
    if (hasCff || !hasGlyf) {
        return FontGdiStandardGaspSupport::Supported;
    }
    if (!gaspBytes || gaspSize < 8u) {
        return FontGdiStandardGaspSupport::MissingGaspTable;
    }

    auto readBE16 = [](const uint8_t* p) noexcept -> uint16_t {
        return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | static_cast<uint16_t>(p[1]));
    };

    const uint16_t numRanges = readBE16(gaspBytes + 2u);
    if (numRanges == 0u || 4u + static_cast<size_t>(numRanges) * 4u > gaspSize) {
        return FontGdiStandardGaspSupport::MissingGaspTable;
    }

    // Standard Windows UI text (9pt) spans 12 ppem (100% DPI), 15 ppem (125% DPI), and 18 ppem (150% DPI).
    // Windows GDI Standard smoothing checks GASP_DOGRAY (0x0002) in the first range where ppem <= rangeMaxPPEM.
    static constexpr uint16_t kUiPpems[] = { 12u, 15u, 18u };
    constexpr uint16_t kGaspDoGray = 0x0002u;
    for (uint16_t ppem : kUiPpems) {
        bool covered = false;
        bool hasGray = false;
        for (uint16_t r = 0; r < numRanges; ++r) {
            const uint8_t* rec = gaspBytes + 4u + static_cast<size_t>(r) * 4u;
            const uint16_t maxPpem  = readBE16(rec);
            const uint16_t behavior = readBE16(rec + 2u);
            if (ppem <= maxPpem) {
                covered = true;
                hasGray = (behavior & kGaspDoGray) != 0u;
                break;
            }
        }
        if (!covered || !hasGray) {
            return FontGdiStandardGaspSupport::NoGrayscaleAtUiSizes;
        }
    }
    return FontGdiStandardGaspSupport::Supported;
}

FontGdiStandardGaspSupport GetInstalledFontGdiStandardGaspSupport(const std::wstring& fontName) {
    std::wstring trimmed = TrimFontName(fontName);
    if (trimmed.empty() || IsInternalOrHiddenFontName(trimmed)) {
        return FontGdiStandardGaspSupport::Unknown;
    }
    EnsureCatalogLoaded(false);
    std::wstring low = ToLowerW(trimmed);
    std::wstring canonical;
    {
        std::lock_guard<std::mutex> lock(g_catalogMutex);
        auto it = g_catalog.lowerToGaspSupport.find(low);
        if (it != g_catalog.lowerToGaspSupport.end()) return it->second;
        auto cit = g_catalog.lowerToCanonical.find(low);
        if (cit == g_catalog.lowerToCanonical.end()) {
            return FontGdiStandardGaspSupport::Unknown;
        }
        canonical = cit->second;
        std::wstring canonLow = ToLowerW(canonical);
        auto git = g_catalog.lowerToGaspSupport.find(canonLow);
        if (git != g_catalog.lowerToGaspSupport.end()) return git->second;
    }

    // Lazy single-font 'gasp' probe strictly OUTSIDE g_catalogMutex.
    const FontGdiStandardGaspSupport res = ComputeSingleInstalledFontGaspSupport(canonical, trimmed);
    {
        std::lock_guard<std::mutex> lock(g_catalogMutex);
        if (g_catalog.loaded) {
            std::wstring canonLow = ToLowerW(canonical);
            g_catalog.lowerToGaspSupport[low] = res;
            g_catalog.lowerToGaspSupport[canonLow] = res;
            std::vector<std::wstring> als;
            CollectAliasesForLower(canonLow, als);
            for (const auto& a : als) {
                g_catalog.lowerToGaspSupport[a] = res;
            }
        }
    }
    return res;
}

FontUnicodeRegionMask GetEffectiveSourceFontUnicodeRegions(const std::wstring& fontName) {
    std::wstring trimmed = TrimFontName(fontName);
    if (trimmed.empty()) return 0u;
    FontUnicodeRegionMask installedMask = GetInstalledFontUnicodeRegions(trimmed);
    if (installedMask != 0u) return installedMask;
    return InferKnownUninstalledFontUnicodeRegions(trimmed);
}

FontUnicodeRegionMask ComputeRuleSourceUnionRegions(const FontSubstitutionRule& rule) {
    FontUnicodeRegionMask sourceUnion = 0u;
    for (const auto& src : rule.sources) {
        std::wstring tr = TrimFontName(src);
        if (tr.empty() || IsFontExcludedFromSubstitution(tr)) continue;
        sourceUnion |= GetEffectiveSourceFontUnicodeRegions(tr);
    }
    return sourceUnion;
}

FontUnicodeRegionMask ComputeRuleMissingRegions(const FontSubstitutionRule& rule) {
    if (rule.sources.empty() || rule.target.empty()) return 0u;
    std::wstring canonicalTarget = ResolveCanonicalInstalledFontName(rule.target);
    if (canonicalTarget.empty() || IsFontExcludedFromSubstitution(canonicalTarget)) return 0u;

    const FontUnicodeRegionMask targetMask = GetInstalledFontUnicodeRegions(canonicalTarget);
    if (targetMask == 0u) return 0u;

    return ComputeRuleSourceUnionRegions(rule) & ~targetMask;
}

FontUnicodeRegionMask ComputeMajorMissingRegionsForFont(const std::wstring& fontName) {
    if (fontName.empty()) return 0u;
    std::wstring canonicalTarget = ResolveCanonicalInstalledFontName(fontName);
    if (canonicalTarget.empty() || IsFontExcludedFromSubstitution(canonicalTarget)) return 0u;

    const FontUnicodeRegionMask targetMask = GetInstalledFontUnicodeRegions(canonicalTarget);
    if (targetMask == 0u) return 0u;

    return GetMajorFontUnicodeRegionsMask() & ~targetMask;
}

bool DoesInstalledFontCoverRegion(const std::wstring& fontName, FontUnicodeRegion region) {
    const FontUnicodeRegionMask bit = FontRegionBit(region);
    if (bit == 0u) return false;
    return (GetInstalledFontUnicodeRegions(fontName) & bit) != 0u;
}

std::vector<std::wstring> EnumerateInstalledSystemFontsForRegion(FontUnicodeRegion region, bool forceRefresh) {
    EnsureAllCatalogRegionsLoaded(forceRefresh);
    const FontUnicodeRegionMask bit = FontRegionBit(region);
    if (bit == 0u) return {};

    std::lock_guard<std::mutex> lock(g_catalogMutex);
    std::vector<std::wstring> out;
    out.reserve(64);
    for (const auto& nm : g_catalog.displayNames) {
        if (IsFontExcludedFromSubstitution(nm)) continue;
        auto it = g_catalog.lowerToRegions.find(ToLowerW(nm));
        if (it != g_catalog.lowerToRegions.end() && (it->second & bit) != 0u) {
            out.push_back(nm);
        }
    }
    return out;
}

std::vector<std::wstring> SearchInstalledSystemFontsForRegion(
    FontUnicodeRegion region,
    const std::wstring& query,
    size_t maxResults)
{
    std::vector<std::wstring> names = EnumerateInstalledSystemFontsForRegion(region, false);
    std::wstring q = ToLowerW(TrimFontName(query));
    if (q.empty()) {
        if (maxResults > 0 && names.size() > maxResults) names.resize(maxResults);
        return names;
    }

    std::vector<std::wstring> exact;
    std::vector<std::wstring> prefix;
    std::vector<std::wstring> contains;

    for (const auto& nm : names) {
        std::wstring low = ToLowerW(nm);
        if (low == q) {
            exact.push_back(nm);
        } else if (low.rfind(q, 0) == 0) {
            prefix.push_back(nm);
        } else if (low.find(q) != std::wstring::npos) {
            contains.push_back(nm);
        }
    }

    std::vector<std::wstring> out;
    const size_t total = exact.size() + prefix.size() + contains.size();
    const size_t limit = (maxResults > 0) ? std::min(maxResults, total) : total;
    out.reserve(limit);
    auto appendUpTo = [&](const std::vector<std::wstring>& src) {
        for (const auto& s : src) {
            if (out.size() >= limit) return;
            out.push_back(s);
        }
    };
    appendUpTo(exact);
    appendUpTo(prefix);
    appendUpTo(contains);
    return out;
}

bool ShouldSanitizeLogFontWidthForRuntimeSub(
    const wchar_t* faceName,
    LONG currentGeneration) noexcept
{
    try {
        if (IsFontSubstitutionBypassedForCurrentProcess()) return false;
        if (!HasActiveRuntimeFontSubstitution(currentGeneration)) return false;

        // Empty face name relies on GDI lfPitchAndFamily -> MS Sans Serif -> kernel HKLM\FontSubstitutes.
        if (!faceName || faceName[0] == L'\0') return true;
        if (faceName[0] == L'@') return false;

        std::wstring trimmed = TrimFontName(faceName);
        if (trimmed.empty()) return true;
        if (IsFontExcludedFromSubstitution(trimmed)) return false;

        std::wstring low = ToLowerW(trimmed);

        // Windows legacy / kernel HKLM\FontSubstitutes & OS UI faces whose lfWidth often comes from
        // raster stock objects or cross-font tmAveCharWidth leakage (e.g. Noto Sans KR 0.944em <-> Malgun 0.463em).
        static constexpr const wchar_t* kLegacyUiFaces[] = {
            L"ms shell dlg", L"ms shell dlg 2", L"ms sans serif", L"microsoft sans serif",
            L"helv", L"tms rmn", L"system", L"tahoma",
            L"segoe ui", L"segoe ui variable", L"segoe ui variable text",
            L"segoe ui variable small", L"segoe ui variable display",
            L"malgun gothic", L"맑은 고딕", L"gulim", L"굴림",
            L"dotum", L"돋움", L"batang", L"바탕",
            L"yu gothic ui", L"meiryo ui", L"ms ui gothic",
            L"microsoft yahei ui", L"microsoft jhenghei ui"
        };
        for (const wchar_t* lf : kLegacyUiFaces) {
            if (low == lf) return true;
        }

        auto compiled = GetOrReloadCompiledRuntime(currentGeneration);
        if (!compiled || !compiled->hasAnyEffectiveRule) return false;

        if (compiled->activeTargetAndCompanionFacesLower.find(low) !=
            compiled->activeTargetAndCompanionFacesLower.end()) {
            return true;
        }
        std::wstring stripped = StripWeightStyleSuffixLower(low);
        if (!stripped.empty() && stripped != low &&
            compiled->activeTargetAndCompanionFacesLower.find(stripped) !=
            compiled->activeTargetAndCompanionFacesLower.end()) {
            return true;
        }
        if (compiled->nativeSystemFacesLower.find(low) != compiled->nativeSystemFacesLower.end() ||
            compiled->nativeDialogFacesLower.find(low) != compiled->nativeDialogFacesLower.end()) {
            return true;
        }
        return false;
    } catch (...) {
        return false;
    }
}

bool ResolveRuntimeFontSubstitution(
    const wchar_t* requestedFont,
    uint8_t gdiPitchAndFamily,
    LONG currentGeneration,
    std::wstring& outTargetFont)
{
    if (!requestedFont || requestedFont[0] == L'\0') return false;
    if (IsFontSubstitutionBypassedForCurrentProcess()) return false;
    if (!HasActiveRuntimeFontSubstitution(currentGeneration)) return false;

    auto compiled = GetOrReloadCompiledRuntime(currentGeneration);
    if (!compiled || !compiled->hasAnyEffectiveRule) return false;
    return ResolveFromCompiled(*compiled, std::wstring(requestedFont), gdiPitchAndFamily, outTargetFont);
}

bool ResolveRuntimeFontSubstitutionWithPolicy(
    const wchar_t* requestedFont,
    uint8_t gdiPitchAndFamily,
    LONG currentGeneration,
    RuntimeFontSubPolicy& outPolicy)
{
    outPolicy = RuntimeFontSubPolicy{};
    if (!requestedFont || requestedFont[0] == L'\0') return false;
    if (IsFontSubstitutionBypassedForCurrentProcess()) return false;
    if (!HasActiveRuntimeFontSubstitution(currentGeneration)) return false;

    auto compiled = GetOrReloadCompiledRuntime(currentGeneration);
    if (!compiled || !compiled->hasAnyEffectiveRule) return false;
    std::wstring target;
    return ResolveFromCompiled(*compiled, std::wstring(requestedFont), gdiPitchAndFamily, target, &outPolicy);
}

bool LookupRuntimeFontSubPolicyForBaseFamily(
    const wchar_t* baseFamilyName,
    LONG currentGeneration,
    RuntimeFontSubPolicy& outPolicy)
{
    outPolicy = RuntimeFontSubPolicy{};
    if (!baseFamilyName || baseFamilyName[0] == L'\0') return false;
    if (IsFontSubstitutionBypassedForCurrentProcess()) return false;
    if (!HasActiveRuntimeFontSubstitution(currentGeneration)) return false;

    auto compiled = GetOrReloadCompiledRuntime(currentGeneration);
    if (!compiled || !compiled->hasAnyEffectiveRule) return false;
    return LookupPolicyForBaseFamilyFromCompiled(*compiled, std::wstring(baseFamilyName), outPolicy);
}

bool ResolveRuntimeWinUiComponentFont(
    WinUiFontComponent component,
    const wchar_t* originalOsFont,
    LONG currentGeneration,
    std::wstring& outTargetFont)
{
    if (IsFontSubstitutionBypassedForCurrentProcess()) return false;
    if (!HasActiveRuntimeWinUiFontSubstitution(currentGeneration)) return false;

    auto compiled = GetOrReloadCompiledRuntime(currentGeneration);
    if (!compiled || !compiled->hasAnyEffectiveRule) return false;
    std::wstring orig = originalOsFont ? std::wstring(originalOsFont) : std::wstring{};
    return ResolveWinUiComponentFromCompiled(*compiled, component, orig, outTargetFont);
}

bool ResolveRuntimeWinUiComponentFontWithPolicy(
    WinUiFontComponent component,
    const wchar_t* originalOsFont,
    LONG currentGeneration,
    RuntimeFontSubPolicy& outPolicy)
{
    outPolicy = RuntimeFontSubPolicy{};
    if (IsFontSubstitutionBypassedForCurrentProcess()) return false;
    if (!HasActiveRuntimeWinUiFontSubstitution(currentGeneration)) return false;

    auto compiled = GetOrReloadCompiledRuntime(currentGeneration);
    if (!compiled || !compiled->hasAnyEffectiveRule) return false;
    std::wstring orig = originalOsFont ? std::wstring(originalOsFont) : std::wstring{};
    std::wstring target;
    return ResolveWinUiComponentFromCompiled(*compiled, component, orig, target, &outPolicy);
}

int ResolveEffectiveWinUiComponentFontSizePt(
    const FontSubstitutionSettings& settings,
    WinUiFontComponent component) noexcept
{
    if (!settings.IsWinUiEffective()) return 0;
    const int own = ClampWinUiFontSizePt(settings.winUi.SizePtAt(component));
    if (own > 0) return own;
    if (component != WinUiFontComponent::SystemUi) {
        return ClampWinUiFontSizePt(settings.winUi.SizePtAt(WinUiFontComponent::SystemUi));
    }
    return 0;
}

int ResolveRuntimeWinUiComponentExplicitFontSizePt(
    WinUiFontComponent component,
    LONG currentGeneration) noexcept
{
    try {
        if (IsFontSubstitutionBypassedForCurrentProcess()) return 0;
        if (!HasActiveRuntimeWinUiFontSubstitution(currentGeneration)) return 0;
        const size_t idx = static_cast<size_t>(component);
        if (idx >= kWinUiFontComponentCount) return 0;

        auto compiled = GetOrReloadCompiledRuntime(currentGeneration);
        if (!compiled || !compiled->enabled || !compiled->winUiEnabled) return 0;
        return compiled->winUiSizesPt[idx];
    } catch (...) {
        return 0;
    }
}

int ResolveRuntimeWinUiComponentFontSizePt(
    WinUiFontComponent component,
    LONG currentGeneration) noexcept
{
    try {
        if (IsFontSubstitutionBypassedForCurrentProcess()) return 0;
        if (!HasActiveRuntimeWinUiFontSubstitution(currentGeneration)) return 0;
        const size_t idx = static_cast<size_t>(component);
        if (idx >= kWinUiFontComponentCount) return 0;

        auto compiled = GetOrReloadCompiledRuntime(currentGeneration);
        if (!compiled || !compiled->enabled || !compiled->winUiEnabled) return 0;
        if (compiled->winUiSizesPt[idx] > 0) {
            return compiled->winUiSizesPt[idx];
        }
        if (component != WinUiFontComponent::SystemUi) {
            return compiled->winUiSizesPt[static_cast<size_t>(WinUiFontComponent::SystemUi)];
        }
        return 0;
    } catch (...) {
        return 0;
    }
}

int ResolveRuntimeWinUiComponentNativeSizePt(
    WinUiFontComponent component,
    LONG currentGeneration) noexcept
{
    try {
        const size_t idx = static_cast<size_t>(component);
        if (idx >= kWinUiFontComponentCount) return 9;
        auto compiled = GetOrReloadCompiledRuntime(currentGeneration);
        if (compiled && compiled->winUiNativeSizesPt[idx] > 0) {
            return compiled->winUiNativeSizesPt[idx];
        }
        return 9;
    } catch (...) {
        return 9;
    }
}

float ResolveRuntimeWinUiFontSizeScaleForFace(
    const wchar_t* faceName,
    LONG currentGeneration) noexcept
{
    try {
        if (!faceName || faceName[0] == L'\0') return 1.0f;
        if (IsFontSubstitutionBypassedForCurrentProcess()) return 1.0f;
        if (!HasActiveRuntimeWinUiFontSubstitution(currentGeneration)) return 1.0f;

        std::wstring req = TrimFontName(faceName);
        if (req.empty() || IsFontExcludedFromSubstitution(req)) return 1.0f;

        auto compiled = GetOrReloadCompiledRuntime(currentGeneration);
        if (!compiled || !compiled->enabled || !compiled->winUiEnabled) return 1.0f;

        std::wstring reqLow = ToLowerW(req);
        WinUiFontComponent primary = WinUiFontComponent::SystemUi;
        WinUiFontComponent fallback = WinUiFontComponent::SystemUi;
        bool matched = TryClassifyWinUiDirectComponent(*compiled, reqLow, primary, fallback);
        if (!matched) {
            std::wstring strippedLow = StripWeightStyleSuffixLower(reqLow);
            if (!strippedLow.empty() && strippedLow != reqLow) {
                matched = TryClassifyWinUiDirectComponent(*compiled, strippedLow, primary, fallback);
            }
        }
        if (!matched) return 1.0f;

        const size_t pIdx = static_cast<size_t>(primary);
        const size_t fIdx = static_cast<size_t>(fallback);
        int cfgPt = compiled->winUiSizesPt[pIdx];
        int natPt = compiled->winUiNativeSizesPt[pIdx];
        if (cfgPt <= 0 && fIdx != pIdx) {
            cfgPt = compiled->winUiSizesPt[fIdx];
            natPt = compiled->winUiNativeSizesPt[fIdx];
        }
        if (cfgPt <= 0) return 1.0f;
        if (natPt < kWinUiFontSizeMinPt) natPt = 9;
        if (cfgPt == natPt) return 1.0f;

        return std::clamp(static_cast<float>(cfgPt) / static_cast<float>(natPt), 0.60f, 2.50f);
    } catch (...) {
        return 1.0f;
    }
}

} // namespace saeot
