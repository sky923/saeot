#include "saeot_nfd.h"

#include <algorithm>
#include <atomic>

namespace saeot {

namespace {

using FnNormalizeString = int(WINAPI*)(NORM_FORM, LPCWSTR, int, LPWSTR, int);

// Dynamically resolves Windows NormalizeString from already-loaded kernelbase.dll / normaliz.dll
// with ZERO new static DLL imports and ZERO LoadLibraryW calls inside injected hook DLLs!
static FnNormalizeString ResolveNormalizeStringFn() noexcept {
    static std::atomic<void*> s_fn{ nullptr };
    static std::atomic<bool>  s_resolved{ false };
    if (!s_resolved.load(std::memory_order_acquire)) {
        void* p = nullptr;
        if (HMODULE hKb = GetModuleHandleW(L"kernelbase.dll")) {
            p = reinterpret_cast<void*>(GetProcAddress(hKb, "NormalizeString"));
        }
        if (!p) {
            if (HMODULE hNorm = GetModuleHandleW(L"normaliz.dll")) {
                p = reinterpret_cast<void*>(GetProcAddress(hNorm, "NormalizeString"));
            }
        }
        if (!p) {
            if (HMODULE hK32 = GetModuleHandleW(L"kernel32.dll")) {
                p = reinterpret_cast<void*>(GetProcAddress(hK32, "NormalizeString"));
            }
        }
        s_fn.store(p, std::memory_order_relaxed);
        s_resolved.store(true, std::memory_order_release);
    }
    return reinterpret_cast<FnNormalizeString>(s_fn.load(std::memory_order_relaxed));
}

inline bool IsHangulLead(uint16_t ch) noexcept  { return ch >= 0x1100u && ch <= 0x1112u; }
inline bool IsHangulVowel(uint16_t ch) noexcept { return ch >= 0x1161u && ch <= 0x1175u; }
inline bool IsHangulTrail(uint16_t ch) noexcept { return ch >= 0x11A8u && ch <= 0x11C2u; }
inline bool IsHangulLvSyllable(uint16_t ch) noexcept {
    return ch >= 0xAC00u && ch <= 0xD7A3u && (((ch - 0xAC00u) % 28u) == 0u);
}

// Built-in exact Unicode canonical composition for Japanese Kana + U+3099 (Dakuten) / U+309A (Handakuten).
static uint16_t ComposeJapaneseKanaNfd(uint16_t base, uint16_t mark) noexcept {
    if (mark == 0x3099u) {
        // Hiragana ka..to (pairs), ha..ho (triples), u -> vu, iteration mark
        if ((base >= 0x304Bu && base <= 0x3061u && ((base - 0x304Bu) % 2u == 0u)) ||
            (base == 0x3064u || base == 0x3066u || base == 0x3068u)) {
            return static_cast<uint16_t>(base + 1u);
        }
        if (base >= 0x306Fu && base <= 0x307Bu && ((base - 0x306Fu) % 3u == 0u)) {
            return static_cast<uint16_t>(base + 1u);
        }
        if (base == 0x3046u) return 0x3094u; // う + ゙ -> ゔ
        if (base == 0x309Du) return 0x309Eu; // ゝ + ゙ -> ゞ

        // Katakana KA..TO, HA..HO, U -> VU, WA/WI/WE/WO, iteration mark
        if ((base >= 0x30ABu && base <= 0x30C1u && ((base - 0x30ABu) % 2u == 0u)) ||
            (base == 0x30C4u || base == 0x30C6u || base == 0x30C8u)) {
            return static_cast<uint16_t>(base + 1u);
        }
        if (base >= 0x30CFu && base <= 0x30DBu && ((base - 0x30CFu) % 3u == 0u)) {
            return static_cast<uint16_t>(base + 1u);
        }
        if (base == 0x30A6u) return 0x30F4u; // ウ + ゙ -> ヴ
        if (base == 0x30EFu) return 0x30F7u; // ワ + ゙ -> ヷ
        if (base == 0x30F0u) return 0x30F8u; // ヰ + ゙ -> ヸ
        if (base == 0x30F1u) return 0x30F9u; // ヱ + ゙ -> ヹ
        if (base == 0x30F2u) return 0x30FAu; // ヲ + ゙ -> ヺ
        if (base == 0x30FDu) return 0x30FEu; // ヽ + ゙ -> ヾ
    } else if (mark == 0x309Au) {
        // Hiragana/Katakana ha..ho + handakuten -> pa..po
        if (base >= 0x306Fu && base <= 0x307Bu && ((base - 0x306Fu) % 3u == 0u)) {
            return static_cast<uint16_t>(base + 2u);
        }
        if (base >= 0x30CFu && base <= 0x30DBu && ((base - 0x30CFu) % 3u == 0u)) {
            return static_cast<uint16_t>(base + 2u);
        }
    }
    return 0u;
}

inline bool IsCombiningMarkForGenericNfd(uint16_t ch) noexcept {
    if (ch < 0x0300u) return false;
    if (ch >= 0x0300u && ch <= 0x036Fu) return true;
    if (ch == 0x3099u || ch == 0x309Au) return true;
    if (ch >= 0x0483u && ch <= 0x0489u) return true;
    if (ch >= 0x0591u && ch <= 0x05C7u) return true;
    if (ch >= 0x064Bu && ch <= 0x065Fu) return true;
    if (ch >= 0x093Cu && ch <= 0x09D7u) return true;
    if (ch >= 0x0B3Eu && ch <= 0x0DDFu) return true;
    if (ch >= 0x0F71u && ch <= 0x0F84u) return true;
    if (ch >= 0x1AB0u && ch <= 0x1AFFu) return true;
    if (ch >= 0x1DC0u && ch <= 0x1DFFu) return true;
    if (ch >= 0x20D0u && ch <= 0x20FFu) return true;
    if (ch >= 0xFE20u && ch <= 0xFE2Fu) return true;
    return false;
}

inline bool IsHighSurrogate(uint16_t ch) noexcept { return ch >= 0xD800u && ch <= 0xDBFFu; }
inline bool IsLowSurrogate(uint16_t ch) noexcept  { return ch >= 0xDC00u && ch <= 0xDFFFu; }

} // namespace

bool ComposeNfdToNfcWithClusters(const wchar_t* src, size_t len, NfdComposeResult& out) {
    out.nfcText.clear();
    out.origToNfcIdx.clear();
    out.nfcOrigStart.clear();
    out.nfcOrigLen.clear();
    out.nfcWasComposedFromNfd.clear();
    out.composedClusterCount = 0;
    out.changed = false;

    if (!src || len == 0u) return false;
    if (!MightContainNfdSequence(src, len)) return false;

    out.nfcText.reserve(len);
    out.origToNfcIdx.resize(len, 0u);
    out.nfcOrigStart.reserve(len);
    out.nfcOrigLen.reserve(len);
    out.nfcWasComposedFromNfd.reserve(len);

    FnNormalizeString fnNorm = nullptr;
    bool normQueried = false;

    auto emitCluster = [&](const wchar_t* nfcUnits, size_t nfcCount, size_t origStart, size_t origSpan, bool composed) {
        const uint32_t baseNfcIdx = static_cast<uint32_t>(out.nfcText.size());
        for (size_t k = 0; k < nfcCount; ++k) {
            out.nfcText.push_back(nfcUnits[k]);
            out.nfcOrigStart.push_back(static_cast<uint32_t>(origStart));
            out.nfcOrigLen.push_back(static_cast<uint32_t>(origSpan));
            out.nfcWasComposedFromNfd.push_back(composed ? 1u : 0u);
        }
        for (size_t k = 0; k < origSpan; ++k) {
            const uint32_t mapped = (k < nfcCount)
                ? (baseNfcIdx + static_cast<uint32_t>(k))
                : (baseNfcIdx + static_cast<uint32_t>(nfcCount > 0 ? nfcCount - 1u : 0u));
            out.origToNfcIdx[origStart + k] = mapped;
        }
        if (composed) {
            ++out.composedClusterCount;
            out.changed = true;
        }
    };

    size_t i = 0;
    while (i < len) {
        const uint16_t c0 = static_cast<uint16_t>(src[i]);

        // 1. Fast O(1) Korean Hangul Jamo NFD composition: L + V (+ optional T) -> Precomposed U+AC00..U+D7A3
        if (IsHangulLead(c0) && (i + 1u) < len && IsHangulVowel(static_cast<uint16_t>(src[i + 1u]))) {
            const uint32_t L = static_cast<uint32_t>(c0 - 0x1100u);
            const uint32_t V = static_cast<uint32_t>(static_cast<uint16_t>(src[i + 1u]) - 0x1161u);
            uint32_t T = 0u;
            size_t span = 2u;
            if ((i + 2u) < len && IsHangulTrail(static_cast<uint16_t>(src[i + 2u]))) {
                T = static_cast<uint32_t>(static_cast<uint16_t>(src[i + 2u]) - 0x11A7u);
                span = 3u;
            }
            const wchar_t syl = static_cast<wchar_t>(0xAC00u + (L * 21u + V) * 28u + T);
            emitCluster(&syl, 1u, i, span, true);
            i += span;
            continue;
        }

        // 1b. Precomposed Hangul LV syllable + trailing Jamo T -> LVT syllable
        if (IsHangulLvSyllable(c0) && (i + 1u) < len && IsHangulTrail(static_cast<uint16_t>(src[i + 1u]))) {
            const uint32_t T = static_cast<uint32_t>(static_cast<uint16_t>(src[i + 1u]) - 0x11A7u);
            const wchar_t syl = static_cast<wchar_t>(c0 + T);
            emitCluster(&syl, 1u, i, 2u, true);
            i += 2u;
            continue;
        }

        // 2. Fast built-in Japanese Kana NFD composition: Base Kana + U+3099 / U+309A
        if ((i + 1u) < len) {
            const uint16_t c1 = static_cast<uint16_t>(src[i + 1u]);
            if (c1 == 0x3099u || c1 == 0x309Au) {
                const uint16_t composedKana = ComposeJapaneseKanaNfd(c0, c1);
                if (composedKana != 0u) {
                    const wchar_t w = static_cast<wchar_t>(composedKana);
                    emitCluster(&w, 1u, i, 2u, true);
                    i += 2u;
                    continue;
                }
            }
        }

        // 3. General non-English Unicode NFD combining sequences (Vietnamese, French, German, Spanish,
        //    Nordic, Greek, Cyrillic, etc.) via Windows NormalizeString(NormalizationC).
        size_t baseLen = 1u;
        if (IsHighSurrogate(c0) && (i + 1u) < len && IsLowSurrogate(static_cast<uint16_t>(src[i + 1u]))) {
            baseLen = 2u;
        }

        size_t end = i + baseLen;
        size_t markCount = 0u;
        constexpr size_t kMaxCombiningMarksPerCluster = 16u;
        while (end < len && markCount < kMaxCombiningMarksPerCluster &&
               IsCombiningMarkForGenericNfd(static_cast<uint16_t>(src[end]))) {
            ++end;
            ++markCount;
        }

        if (markCount > 0u) {
            const size_t span = end - i;
            if (!normQueried) {
                fnNorm = ResolveNormalizeStringFn();
                normQueried = true;
            }
            if (fnNorm) {
                wchar_t normBuf[32]{};
                const int normLen = fnNorm(
                    NormalizationC,
                    src + i,
                    static_cast<int>(span),
                    normBuf,
                    static_cast<int>(sizeof(normBuf) / sizeof(normBuf[0])));
                // Only treat as genuine NFD->NFC composition when code-unit length strictly shrank
                // (prevents false-positive marking on uncomposable combining marks like 'x' + U+0301).
                if (normLen > 0 && static_cast<size_t>(normLen) < span) {
                    emitCluster(normBuf, static_cast<size_t>(normLen), i, span, true);
                    i = end;
                    continue;
                }
            }
            // Fallback or uncomposable sequence: preserve original code units untouched (not marked NFD)
            for (size_t k = i; k < end; ++k) {
                emitCluster(src + k, 1u, k, 1u, false);
            }
            i = end;
            continue;
        }

        // Plain non-NFD character (or surrogate pair)
        emitCluster(src + i, baseLen, i, baseLen, false);
        i += baseLen;
    }

    return out.changed;
}

bool NormalizeStringNfdToNfc(const std::wstring& src, std::wstring& outNfc, size_t* outComposedCount) {
    if (outComposedCount) *outComposedCount = 0;
    if (src.empty()) {
        outNfc.clear();
        return false;
    }
    NfdComposeResult res{};
    if (!ComposeNfdToNfcWithClusters(src.data(), src.size(), res) || !res.changed) {
        outNfc = src;
        return false;
    }
    outNfc = std::move(res.nfcText);
    if (outComposedCount) *outComposedCount = res.composedClusterCount;
    return true;
}

static bool DecomposeJapaneseKanaNfc(uint16_t ch, uint16_t& outBase, uint16_t& outMark) noexcept {
    // Hiragana voiced (dakuten U+3099) & semi-voiced (handakuten U+309A)
    if (ch >= 0x304Cu && ch <= 0x3062u && ((ch - 0x304Cu) % 2u == 0u)) {
        outBase = static_cast<uint16_t>(ch - 1u); outMark = 0x3099u; return true;
    }
    if (ch == 0x3065u || ch == 0x3067u || ch == 0x3069u) {
        outBase = static_cast<uint16_t>(ch - 1u); outMark = 0x3099u; return true;
    }
    if (ch >= 0x3070u && ch <= 0x307Du) {
        const uint16_t mod = static_cast<uint16_t>((ch - 0x306Fu) % 3u);
        if (mod == 1u) { outBase = static_cast<uint16_t>(ch - 1u); outMark = 0x3099u; return true; }
        if (mod == 2u) { outBase = static_cast<uint16_t>(ch - 2u); outMark = 0x309Au; return true; }
    }
    if (ch == 0x3094u) { outBase = 0x3046u; outMark = 0x3099u; return true; }
    if (ch == 0x309Eu) { outBase = 0x309Du; outMark = 0x3099u; return true; }

    // Katakana voiced & semi-voiced
    if (ch >= 0x30ACu && ch <= 0x30C2u && ((ch - 0x30ACu) % 2u == 0u)) {
        outBase = static_cast<uint16_t>(ch - 1u); outMark = 0x3099u; return true;
    }
    if (ch == 0x30C5u || ch == 0x30C7u || ch == 0x30C9u) {
        outBase = static_cast<uint16_t>(ch - 1u); outMark = 0x3099u; return true;
    }
    if (ch >= 0x30D0u && ch <= 0x30DDu) {
        const uint16_t mod = static_cast<uint16_t>((ch - 0x30CFu) % 3u);
        if (mod == 1u) { outBase = static_cast<uint16_t>(ch - 1u); outMark = 0x3099u; return true; }
        if (mod == 2u) { outBase = static_cast<uint16_t>(ch - 2u); outMark = 0x309Au; return true; }
    }
    if (ch == 0x30F4u) { outBase = 0x30A6u; outMark = 0x3099u; return true; }
    if (ch == 0x30F7u) { outBase = 0x30EFu; outMark = 0x3099u; return true; }
    if (ch == 0x30F8u) { outBase = 0x30F0u; outMark = 0x3099u; return true; }
    if (ch == 0x30F9u) { outBase = 0x30F1u; outMark = 0x3099u; return true; }
    if (ch == 0x30FAu) { outBase = 0x30F2u; outMark = 0x3099u; return true; }
    if (ch == 0x30FEu) { outBase = 0x30FDu; outMark = 0x3099u; return true; }
    return false;
}

bool DecomposeNfcToNfd(const std::wstring& src, std::wstring& outNfd, size_t* outDecomposedCount) {
    if (outDecomposedCount) *outDecomposedCount = 0;
    outNfd.clear();
    if (src.empty()) return false;

    outNfd.reserve(src.size() * 2u);
    FnNormalizeString fnNorm = nullptr;
    bool normQueried = false;
    size_t decompCount = 0u;

    for (size_t i = 0; i < src.size(); ) {
        const uint16_t ch = static_cast<uint16_t>(src[i]);

        // 1. Fast O(1) Korean Hangul Syllable (U+AC00..U+D7A3) -> L + V (+ optional T)
        if (ch >= 0xAC00u && ch <= 0xD7A3u) {
            const uint32_t sIdx = static_cast<uint32_t>(ch - 0xAC00u);
            const wchar_t L = static_cast<wchar_t>(0x1100u + (sIdx / 588u));
            const wchar_t V = static_cast<wchar_t>(0x1161u + ((sIdx % 588u) / 28u));
            const uint32_t tIdx = sIdx % 28u;
            outNfd.push_back(L);
            outNfd.push_back(V);
            if (tIdx > 0u) {
                outNfd.push_back(static_cast<wchar_t>(0x11A7u + tIdx));
            }
            ++decompCount;
            ++i;
            continue;
        }

        // 2. Built-in Japanese voiced/semi-voiced Kana -> Base + U+3099 / U+309A
        uint16_t kanaBase = 0u, kanaMark = 0u;
        if (DecomposeJapaneseKanaNfc(ch, kanaBase, kanaMark)) {
            outNfd.push_back(static_cast<wchar_t>(kanaBase));
            outNfd.push_back(static_cast<wchar_t>(kanaMark));
            ++decompCount;
            ++i;
            continue;
        }

        // 3. Plain ASCII passes straight through untouched
        if (ch < 0x00C0u) {
            outNfd.push_back(src[i]);
            ++i;
            continue;
        }

        // 4. General Unicode canonical decomposition via Windows NormalizeString(NormalizationD)
        size_t unitLen = 1u;
        if (IsHighSurrogate(ch) && (i + 1u) < src.size() && IsLowSurrogate(static_cast<uint16_t>(src[i + 1u]))) {
            unitLen = 2u;
        }
        if (!normQueried) {
            fnNorm = ResolveNormalizeStringFn();
            normQueried = true;
        }
        if (fnNorm) {
            wchar_t normBuf[32]{};
            const int normLen = fnNorm(
                NormalizationD,
                src.data() + i,
                static_cast<int>(unitLen),
                normBuf,
                static_cast<int>(sizeof(normBuf) / sizeof(normBuf[0])));
            if (normLen > static_cast<int>(unitLen)) {
                outNfd.append(normBuf, static_cast<size_t>(normLen));
                ++decompCount;
                i += unitLen;
                continue;
            }
        }
        outNfd.append(src.data() + i, unitLen);
        i += unitLen;
    }

    if (outDecomposedCount) *outDecomposedCount = decompCount;
    return decompCount > 0u;
}

std::wstring FormatCodepointsHex(const std::wstring& text, size_t maxUnits) {
    if (text.empty()) return L"";
    static constexpr wchar_t kHex[] = L"0123456789ABCDEF";
    std::wstring out;
    const size_t lim = std::min(text.size(), maxUnits);
    out.reserve(lim * 7u + 4u);
    for (size_t i = 0; i < lim; ++i) {
        if (i > 0u) out.push_back(L' ');
        const uint16_t u = static_cast<uint16_t>(text[i]);
        out += L"U+";
        out.push_back(kHex[(u >> 12) & 0xFu]);
        out.push_back(kHex[(u >> 8) & 0xFu]);
        out.push_back(kHex[(u >> 4) & 0xFu]);
        out.push_back(kHex[u & 0xFu]);
    }
    if (text.size() > lim) {
        out += L" \u2026";
    }
    return out;
}

std::wstring FormatNfdPreviewSnippet(const std::wstring& text, size_t maxChars) {
    std::wstring out;
    out.reserve(std::min<size_t>(text.size(), maxChars + 4u));
    bool prevSpace = true;
    for (wchar_t ch : text) {
        if (ch == L'\r' || ch == L'\n' || ch == L'\t' || ch == L' ') {
            if (!prevSpace && !out.empty()) {
                out.push_back(L' ');
                prevSpace = true;
            }
        } else if (ch >= 0x20) {
            out.push_back(ch);
            prevSpace = false;
        }
        if (out.size() >= maxChars) break;
    }
    while (!out.empty() && out.back() == L' ') out.pop_back();
    if (text.size() > out.size() && out.size() >= maxChars) {
        out += L"\u2026";
    }
    return out;
}

} // namespace saeot
