#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "saeot_shared.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace saeot {

// Default micro-dotted indicator opacity (~71% of active text foreground color; clearly visible on Light & Dark).
inline constexpr uint8_t kNfdDotUnderlineAlpha = 180u;

struct NfdComposeResult {
    std::wstring          nfcText;               // Composed UTF-16 output (length <= origLen)
    std::vector<uint32_t> origToNfcIdx;          // Length = origLen: original UTF-16 index -> nfcText index
    std::vector<uint32_t> nfcOrigStart;          // Length = nfcText.size(): start index in original string
    std::vector<uint32_t> nfcOrigLen;            // Length = nfcText.size(): span length in original string (>= 1)
    std::vector<uint8_t>  nfcWasComposedFromNfd; // Length = nfcText.size(): 1 iff composed from >=2 NFD code units
    size_t                composedClusterCount = 0;
    bool                  changed = false;
};

// Ultra-fast O(n) pre-filter: returns false immediately for ASCII and precomposed CJK/NFC runs
// so normal non-NFD text pays near-zero overhead.
inline bool IsPotentialNfdTriggerCodeUnit(uint16_t ch) noexcept {
    if (ch < 0x0300u) return false;                              // ASCII + Latin-1/Extended-A/B base chars
    if (ch >= 0xAC00u && ch <= 0xD7A3u) return false;            // Precomposed Hangul syllables (NFC)
    if (ch >= 0x4E00u && ch <= 0x9FFFu) return false;            // CJK Unified Ideographs
    if (ch >= 0x1100u && ch <= 0x11FFu) return true;             // Hangul Jamo (NFD Lead/Vowel/Trail)
    if (ch >= 0x0300u && ch <= 0x036Fu) return true;             // Combining Diacritical Marks (Latin/Vietnamese/Greek/etc.)
    if (ch == 0x3099u || ch == 0x309Au) return true;             // Japanese Combining Kana Voiced / Semi-Voiced Marks
    if (ch >= 0x0483u && ch <= 0x0489u) return true;             // Cyrillic combining marks
    if (ch >= 0x0591u && ch <= 0x05C7u) return true;             // Hebrew combining marks
    if (ch >= 0x064Bu && ch <= 0x065Fu) return true;             // Arabic combining marks
    if (ch >= 0x093Cu && ch <= 0x09D7u) return true;             // Devanagari / Bengali combining marks
    if (ch >= 0x0B3Eu && ch <= 0x0DDFu) return true;             // South Asian vowel signs
    if (ch >= 0x0F71u && ch <= 0x0F84u) return true;             // Tibetan combining marks
    if (ch >= 0x1AB0u && ch <= 0x1AFFu) return true;             // Combining Diacritical Marks Extended
    if (ch >= 0x1DC0u && ch <= 0x1DFFu) return true;             // Combining Diacritical Marks Supplement
    if (ch >= 0x20D0u && ch <= 0x20FFu) return true;             // Combining Diacritical Marks for Symbols
    if (ch >= 0xFE20u && ch <= 0xFE2Fu) return true;             // Combining Half Marks
    return false;
}

inline bool MightContainNfdSequence(const wchar_t* s, size_t len) noexcept {
    if (!s || len < 2u) return false;
    for (size_t i = 0; i < len; ++i) {
        if (IsPotentialNfdTriggerCodeUnit(static_cast<uint16_t>(s[i]))) {
            return true;
        }
    }
    return false;
}

// Composes NFD sequences (Korean Hangul Jamo, Japanese Kana Dakuten/Handakuten, Vietnamese/European/Greek/Cyrillic
// combining marks, etc.) into NFC while preserving exact 1:N bidirectional cluster maps for shaping & hit-testing.
// Never mutates the caller's input buffer.
bool ComposeNfdToNfcWithClusters(const wchar_t* src, size_t len, NfdComposeResult& out);

// Convenience wrapper for clipboard / string normalization: returns true iff at least one NFD cluster composed.
bool NormalizeStringNfdToNfc(const std::wstring& src, std::wstring& outNfc, size_t* outComposedCount = nullptr);

// Canonical Unicode NFC -> NFD decomposition (Korean Hangul Jamo, Japanese Kana Dakuten/Handakuten,
// Vietnamese/European/Greek/Cyrillic combining diacritics) for live bidirectional NFC <-> NFD editing tests.
// Returns true iff at least one character decomposed into >= 2 UTF-16 code units.
bool DecomposeNfcToNfd(const std::wstring& src, std::wstring& outNfd, size_t* outDecomposedCount = nullptr);

// Formats UTF-16 code units into a compact hex listing (e.g. "U+1112 U+1161 U+11AB ...") for live NFD diagnostics.
std::wstring FormatCodepointsHex(const std::wstring& text, size_t maxUnits = 20u);

// Formats a clean single-line preview snippet (collapsing whitespace & truncating with ellipsis) for notifications.
std::wstring FormatNfdPreviewSnippet(const std::wstring& text, size_t maxChars = 36u);

// Returns true for composed NFC codepoints that occupy 2 console monospace cells (Hangul, Kana, CJK, Fullwidth).
inline bool IsConhostWideNfcCodepoint(uint32_t cp) noexcept {
    if (cp >= 0xAC00u && cp <= 0xD7A3u) return true; // Precomposed Hangul syllables
    if (cp >= 0x1100u && cp <= 0x115Fu) return true; // Hangul Jamo Lead
    if (cp >= 0x3040u && cp <= 0x30FFu) return true; // Hiragana & Katakana (including が/ぱ/ヴ)
    if (cp >= 0x2E80u && cp <= 0xA4CFu && cp != 0x303Fu) return true; // CJK / Bopomofo / Ideographs
    if (cp >= 0xF900u && cp <= 0xFAFFu) return true; // CJK Compatibility Ideographs
    if (cp >= 0xFE10u && cp <= 0xFE6Fu) return true; // CJK Compatibility Forms
    if (cp >= 0xFF00u && cp <= 0xFF60u) return true; // Fullwidth ASCII / Punctuation
    if (cp >= 0x20000u && cp <= 0x3FFFFu) return true; // CJK Ext B..G
    return false;
}

// Computes exact visual monospace cell width (1*cellW or 2*cellW) for a composed NFC cluster in conhost.exe.
inline int ComputeConhostNfcClusterWidth(const wchar_t* nfcUnits, size_t nfcLen, int cellW) noexcept {
    if (!nfcUnits || nfcLen == 0u || cellW <= 0) return 0;
    uint32_t cp = static_cast<uint32_t>(nfcUnits[0]);
    if (cp >= 0xD800u && cp <= 0xDBFFu && nfcLen >= 2u) {
        const uint32_t lo = static_cast<uint32_t>(nfcUnits[1]);
        if (lo >= 0xDC00u && lo <= 0xDFFFu) {
            cp = 0x10000u + (((cp - 0xD800u) << 10) | (lo - 0xDC00u));
        }
    }
    return IsConhostWideNfcCodepoint(cp) ? (2 * cellW) : cellW;
}

// Computes effective 8-bit indicator opacity combining user alpha and optional foreground text alpha inheritance.
inline uint8_t ComputeNfdIndicatorEffectiveAlpha(
    const SaeotNfdIndicatorConfig& rawCfg,
    uint8_t textAlpha = 255u) noexcept
{
    const SaeotNfdIndicatorConfig cfg = ClampNfdIndicatorConfig(rawCfg);
    if (!cfg.inheritAlpha) {
        return cfg.alpha;
    }
    return static_cast<uint8_t>((static_cast<uint32_t>(cfg.alpha) * static_cast<uint32_t>(textAlpha) + 127u) / 255u);
}

// Returns true when coordinate `coord` lies on an active dot of cadence [dotPx on, dotPx off].
inline bool IsNfdDotColumnOn(int32_t coord, int32_t dotPx) noexcept {
    if (dotPx <= 1) {
        return (coord & 1) == 0;
    }
    const int32_t period = dotPx * 2;
    int32_t m = coord % period;
    if (m < 0) m += period;
    return m < dotPx;
}

struct NfdIndicatorBounds {
    int32_t left   = 0;
    int32_t top    = 0;
    int32_t right  = 0;
    int32_t bottom = 0;
};

// Computes exact pixel-space character box & indicator bounding box for one NFD-origin glyph cell.
// `charLeft..charRight` covers the glyph advance; `charTop..charBot` covers [baseline - ascent .. baseline + descent].
inline NfdIndicatorBounds ComputeNfdIndicatorCellBounds(
    const SaeotNfdIndicatorConfig& rawCfg,
    int32_t charLeft,
    int32_t charTop,
    int32_t charRight,
    int32_t charBot) noexcept
{
    const SaeotNfdIndicatorConfig cfg = ClampNfdIndicatorConfig(rawCfg);
    const int32_t dotPx = static_cast<int32_t>(cfg.dotSizePx);
    if (charRight < charLeft + dotPx) charRight = charLeft + dotPx;
    if (charBot < charTop + dotPx)    charBot   = charTop + dotPx;

    if (cfg.style == kNfdIndicatorBox) {
        return { charLeft, charTop, charRight, charBot };
    }
    if (cfg.orientation == kNfdLineVertical) {
        const int32_t spanX = std::max<int32_t>(0, (charRight - charLeft) - dotPx);
        const int32_t x0 = charLeft + static_cast<int32_t>(std::lround(static_cast<double>(spanX) * cfg.vertPosPct / 100.0));
        return { x0, charTop, x0 + dotPx, charBot };
    }
    const int32_t spanY = std::max<int32_t>(0, (charBot - charTop) - dotPx);
    const int32_t y0 = charTop + static_cast<int32_t>(std::lround(static_cast<double>(spanY) * cfg.horzPosPct / 100.0));
    return { charLeft, y0, charRight, y0 + dotPx };
}

// Emits exact non-overlapping pixel rectangles `[rx0, ry0, rx1, ry1)` for one NFD-origin glyph cell
// matching `cfg` (Horizontal Line, Vertical Line, or 4-sided Box with zero corner double-blending!).
// Used identically across GDI, DirectWrite Bitmap/AlphaTexture, Direct2D, and the live UI FreeType preview.
template <typename EmitRectFn>
inline void ForEachNfdIndicatorRect(
    const SaeotNfdIndicatorConfig& rawCfg,
    int32_t charLeft,
    int32_t charTop,
    int32_t charRight,
    int32_t charBot,
    EmitRectFn&& emitRect) noexcept
{
    const SaeotNfdIndicatorConfig cfg = ClampNfdIndicatorConfig(rawCfg);
    if (cfg.alpha == 0u) return;
    const int32_t dotPx = static_cast<int32_t>(cfg.dotSizePx);
    if (charRight <= charLeft || charBot <= charTop) return;
    if (charRight < charLeft + dotPx) charRight = charLeft + dotPx;
    if (charBot < charTop + dotPx)    charBot   = charTop + dotPx;

    auto emitHorzRun = [&](int32_t xStart, int32_t xEnd, int32_t yTop, int32_t yBot, bool localPhase) {
        if (xEnd <= xStart || yBot <= yTop) return;
        const int32_t step = dotPx * 2;
        int32_t x = xStart;
        if (!localPhase) {
            // Align to global phase grid so consecutive NFD chars form one continuous micro-dotted line!
            int32_t rem = x % step;
            if (rem < 0) rem += step;
            if (rem < dotPx) {
                const int32_t segEnd = std::min(xEnd, x + (dotPx - rem));
                if (segEnd > x) emitRect(x, yTop, segEnd, yBot);
                x += (step - rem);
            } else {
                x += (step - rem);
            }
        }
        while (x < xEnd) {
            const int32_t segEnd = std::min(xEnd, x + dotPx);
            if (segEnd > x) emitRect(x, yTop, segEnd, yBot);
            x += step;
        }
    };

    auto emitVertRun = [&](int32_t xLeft, int32_t xRight, int32_t yStart, int32_t yEnd, bool localPhase) {
        if (xRight <= xLeft || yEnd <= yStart) return;
        const int32_t step = dotPx * 2;
        int32_t y = yStart;
        if (!localPhase) {
            int32_t rem = y % step;
            if (rem < 0) rem += step;
            if (rem < dotPx) {
                const int32_t segEnd = std::min(yEnd, y + (dotPx - rem));
                if (segEnd > y) emitRect(xLeft, y, xRight, segEnd);
                y += (step - rem);
            } else {
                y += (step - rem);
            }
        }
        while (y < yEnd) {
            const int32_t segEnd = std::min(yEnd, y + dotPx);
            if (segEnd > y) emitRect(xLeft, y, xRight, segEnd);
            y += step;
        }
    };

    if (cfg.style == kNfdIndicatorBox) {
        // 4-sided dotted frame: top & bottom cover full [charLeft, charRight),
        // left & right cover strictly interior [charTop + dotPx, charBot - dotPx) so corners never double-blend!
        const int32_t topBot = std::min(charTop + dotPx, charBot);
        const int32_t botTop = std::max(charTop, charBot - dotPx);
        emitHorzRun(charLeft, charRight, charTop, topBot, /*localPhase=*/true);
        if (botTop > topBot) {
            emitHorzRun(charLeft, charRight, botTop, charBot, /*localPhase=*/true);
        }
        const int32_t sideTop = topBot;
        const int32_t sideBot = botTop;
        if (sideBot > sideTop) {
            const int32_t leftRight = std::min(charLeft + dotPx, charRight);
            const int32_t rightLeft = std::max(charLeft, charRight - dotPx);
            // Offset vertical dash cadence cleanly after the top corner dot
            const int32_t step = dotPx * 2;
            auto emitSide = [&](int32_t sx0, int32_t sx1) {
                if (sx1 <= sx0) return;
                for (int32_t y = charTop + step; y < sideBot; y += step) {
                    const int32_t segStart = std::max(sideTop, y);
                    const int32_t segEnd   = std::min(sideBot, y + dotPx);
                    if (segEnd > segStart) emitRect(sx0, segStart, sx1, segEnd);
                }
            };
            emitSide(charLeft, leftRight);
            if (rightLeft >= leftRight) {
                emitSide(rightLeft, charRight);
            }
        }
        return;
    }

    if (cfg.orientation == kNfdLineVertical) {
        const int32_t spanX = std::max<int32_t>(0, (charRight - charLeft) - dotPx);
        const int32_t x0 = charLeft + static_cast<int32_t>(std::lround(static_cast<double>(spanX) * cfg.vertPosPct / 100.0));
        emitVertRun(x0, x0 + dotPx, charTop, charBot, /*localPhase=*/true);
        return;
    }

    // Horizontal line: global X phase keeps consecutive NFD characters visually seamless
    const int32_t spanY = std::max<int32_t>(0, (charBot - charTop) - dotPx);
    const int32_t y0 = charTop + static_cast<int32_t>(std::lround(static_cast<double>(spanY) * cfg.horzPosPct / 100.0));
    emitHorzRun(charLeft, charRight, y0, y0 + dotPx, /*localPhase=*/false);
}

// Maps NFD clusters in a UTF-16 run + DirectWrite/Uniscribe clusterMap to a per-glyph boolean mask.
// Ultra-fast O(n) zero-allocation exit for non-NFD text. Returns true iff >=1 glyph is NFD-origin.
inline bool BuildNfdGlyphMaskFromClusterMap(
    const wchar_t* str,
    size_t strLen,
    const uint16_t* clusterMap,
    size_t glyphCount,
    bool isRtl,
    std::vector<uint8_t>& outMask)
{
    if (!str || strLen < 2u || glyphCount == 0u || glyphCount > 8192u) return false;
    if (!MightContainNfdSequence(str, strLen)) return false;

    NfdComposeResult res{};
    if (!ComposeNfdToNfcWithClusters(str, strLen, res) || !res.changed || res.nfcText.empty()) {
        return false;
    }

    outMask.assign(glyphCount, 0u);
    bool any = false;

    if (clusterMap) {
        size_t i = 0u;
        while (i < strLen) {
            const uint32_t nfcIdx = res.origToNfcIdx[i];
            const size_t span = (nfcIdx < res.nfcOrigLen.size() && res.nfcOrigLen[nfcIdx] > 0u)
                ? static_cast<size_t>(res.nfcOrigLen[nfcIdx])
                : 1u;
            const size_t end = std::min(strLen, i + span);
            if (nfcIdx < res.nfcWasComposedFromNfd.size() && res.nfcWasComposedFromNfd[nfcIdx] != 0u) {
                if (!isRtl) {
                    uint16_t minG = static_cast<uint16_t>(glyphCount);
                    uint16_t maxG = 0u;
                    for (size_t k = i; k < end; ++k) {
                        const uint16_t g = clusterMap[k];
                        if (g < glyphCount) {
                            if (g < minG) minG = g;
                            if (g > maxG) maxG = g;
                        }
                    }
                    if (minG < glyphCount) {
                        uint16_t nextG = static_cast<uint16_t>(glyphCount);
                        for (size_t k = end; k < strLen; ++k) {
                            const uint16_t g = clusterMap[k];
                            if (g > maxG && g < nextG) {
                                nextG = g;
                                break;
                            }
                        }
                        const uint16_t limit = (nextG <= glyphCount && nextG > minG)
                            ? nextG
                            : static_cast<uint16_t>(std::min<size_t>(glyphCount, static_cast<size_t>(maxG) + 1u));
                        for (uint16_t g = minG; g < limit; ++g) {
                            outMask[g] = 1u;
                            any = true;
                        }
                    }
                } else {
                    for (size_t k = i; k < end; ++k) {
                        const uint16_t g = clusterMap[k];
                        if (g < glyphCount) {
                            outMask[g] = 1u;
                            any = true;
                        }
                    }
                }
            }
            i = (end > i) ? end : (i + 1u);
        }
    } else if (glyphCount == res.nfcText.size()) {
        for (size_t k = 0u; k < glyphCount; ++k) {
            if (res.nfcWasComposedFromNfd[k] != 0u) {
                outMask[k] = 1u;
                any = true;
            }
        }
    }

    if (!any) {
        outMask.clear();
    }
    return any;
}

// Crisp linear-alpha indicator pixel blenders matching Direct2D FillRectangle appearance identically
// on both Light and Dark themes (avoids gamma crushing low-contrast 1px dots to near-invisibility!).
inline void BlendNfdIndicatorPixelOpaqueBGRA(
    uint8_t* dstPx, uint8_t fgR, uint8_t fgG, uint8_t fgB, uint8_t alpha) noexcept
{
    if (!dstPx || alpha == 0u) return;
    const uint32_t a = alpha;
    const uint32_t inv = 255u - a;
    dstPx[0] = static_cast<uint8_t>((static_cast<uint32_t>(fgB) * a + static_cast<uint32_t>(dstPx[0]) * inv + 127u) / 255u);
    dstPx[1] = static_cast<uint8_t>((static_cast<uint32_t>(fgG) * a + static_cast<uint32_t>(dstPx[1]) * inv + 127u) / 255u);
    dstPx[2] = static_cast<uint8_t>((static_cast<uint32_t>(fgR) * a + static_cast<uint32_t>(dstPx[2]) * inv + 127u) / 255u);
}

inline void BlendNfdIndicatorPixelPremulBGRA(
    uint8_t* dstPx, uint8_t fgR, uint8_t fgG, uint8_t fgB, uint8_t alpha) noexcept
{
    if (!dstPx || alpha == 0u) return;
    const uint32_t a = alpha;
    const uint32_t inv = 255u - a;
    const uint32_t srcB = (static_cast<uint32_t>(fgB) * a + 127u) / 255u;
    const uint32_t srcG = (static_cast<uint32_t>(fgG) * a + 127u) / 255u;
    const uint32_t srcR = (static_cast<uint32_t>(fgR) * a + 127u) / 255u;
    dstPx[0] = static_cast<uint8_t>(std::min<uint32_t>(255u, srcB + (static_cast<uint32_t>(dstPx[0]) * inv + 127u) / 255u));
    dstPx[1] = static_cast<uint8_t>(std::min<uint32_t>(255u, srcG + (static_cast<uint32_t>(dstPx[1]) * inv + 127u) / 255u));
    dstPx[2] = static_cast<uint8_t>(std::min<uint32_t>(255u, srcR + (static_cast<uint32_t>(dstPx[2]) * inv + 127u) / 255u));
    dstPx[3] = static_cast<uint8_t>(std::min<uint32_t>(255u, a + (static_cast<uint32_t>(dstPx[3]) * inv + 127u) / 255u));
}

// Legacy helper retained for backward compatibility with existing callers/tests.
inline void ComputeNfdUnderlineGeometry(
    float ppemY,
    int32_t baselineY,
    int32_t& outTopY,
    int32_t& outThickness,
    int32_t& outDotWidth) noexcept
{
    const int32_t offset = static_cast<int32_t>(ppemY * 0.14f + 0.5f);
    const int32_t clampedOff = (offset < 1) ? 1 : ((offset > 3) ? 3 : offset);
    outTopY      = baselineY + clampedOff;
    outThickness = 1;
    outDotWidth  = 1;
}

} // namespace saeot
