#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace saeot {

// Subtle micro-dotted underline opacity (~36% of active text foreground color).
inline constexpr uint8_t kNfdDotUnderlineAlpha = 92u;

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

// Formats a clean single-line preview snippet (collapsing whitespace & truncating with ellipsis) for notifications.
std::wstring FormatNfdPreviewSnippet(const std::wstring& text, size_t maxChars = 36u);

// Computes consistent DPI-aware geometry for the subtle micro-dotted underline beneath NFD-origin glyphs.
inline void ComputeNfdUnderlineGeometry(
    float ppemY,
    int32_t baselineY,
    int32_t& outTopY,
    int32_t& outThickness,
    int32_t& outDotWidth) noexcept
{
    const int32_t offset = static_cast<int32_t>(ppemY * 0.18f + 0.5f);
    const int32_t clampedOff = (offset < 2) ? 2 : ((offset > 4) ? 4 : offset);
    outTopY      = baselineY + clampedOff;
    outThickness = (ppemY >= 24.0f) ? 2 : 1;
    outDotWidth  = (ppemY >= 22.0f) ? 2 : 1;
}

// Returns true when pixel column `x` lies on an active dot of the micro-dotted underline cadence.
inline bool IsNfdDotColumnOn(int32_t x, int32_t dotWidth) noexcept {
    if (dotWidth <= 1) {
        return (x & 1) == 0;
    }
    const int32_t period = dotWidth * 2;
    int32_t m = x % period;
    if (m < 0) m += period;
    return m < dotWidth;
}

} // namespace saeot
