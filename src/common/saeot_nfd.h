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

} // namespace saeot
