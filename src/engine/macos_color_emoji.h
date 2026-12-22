#pragma once

#include <cstdint>
#include <memory>
#include <vector>

struct FT_LibraryRec_;
struct FT_FaceRec_;

namespace saeot {

struct CachedGlyph;

// Returns true if codepoint is in Unicode Emoji / Pictograph presentation ranges.
bool IsEmojiCodepoint(uint32_t cp) noexcept;

// Returns true if codepoint is an invisible format/control/variation/modifier character
// that should not be drawn as a standalone glyph (prevents stray boxes/squares in GDI & titlebars).
bool IsIgnorableNonSpacingCodepoint(uint32_t cp) noexcept;

// UTS #51 multi-codepoint emoji cluster scanner (ZWJ, Fitzpatrick skin-tone, keycap,
// regional indicator flag pair, subdivision tag flag).
struct EmojiClusterScan {
    size_t endIndex                = 0;     // exclusive UTF-16 code-unit index
    bool   isMultiCodepoint        = false; // true when sequence combines >1 codepoint
    bool   isKeycap                = false; // [0-9#*] + optional U+FE0F + U+20E3
    bool   isRegionalIndicatorPair = false; // two U+1F1E6..U+1F1FF flags
};
bool ScanEmojiClusterUtf16(const wchar_t* text, size_t len, size_t start, EmojiClusterScan& out) noexcept;

// Single glyph positioned by OpenType GSUB/GPOS shaping of a multi-codepoint emoji cluster.
struct ShapedEmojiGlyph {
    uint32_t glyphIndex = 0;
    float    offsetX    = 0.0f; // horizontal offset in pixels (+right) at requested ppemX
    float    offsetY    = 0.0f; // vertical offset in pixels (+up, GDI GOFFSET.dv convention) at requested ppemY
    float    advanceX   = 0.0f; // horizontal advance in pixels at requested ppemX
};

// Shapes a multi-codepoint emoji cluster (ZWJ / skin-tone / keycap / family / couple / handshake)
// via dynamically loaded Windows Uniscribe (zero extra static DLL imports) and caches normalized
// glyph IDs + subpixel GPOS offsets for the given installed emoji font family (e.g. "Segoe UI Emoji").
bool ShapeEmojiClusterWithUniscribe(
    const wchar_t* fontFamily,
    const wchar_t* utf16,
    size_t len,
    float ppemX,
    float ppemY,
    std::vector<ShapedEmojiGlyph>& outGlyphs);

// Returns true if the loaded FreeType face contains color emoji tables (COLR/CPAL, sbix, or CBDT).
bool FaceHasColorTables(FT_FaceRec_* face) noexcept;

// Returns true if a specific glyph in the face has color representation (COLRv1, COLRv0, or sbix).
bool FaceGlyphHasColor(FT_FaceRec_* face, uint32_t glyphIndex) noexcept;

// Attempts to rasterize a color emoji glyph (COLRv1 -> COLRv0 -> sbix -> CBDT/BGRA) into a
// premultiplied 32-bit BGRA CachedGlyph (isColorBgra = true).
// Returns nullptr if the glyph is not a color glyph or fails to decode.
std::shared_ptr<CachedGlyph> RasterizeColorEmojiGlyph(
    FT_LibraryRec_* ftLib,
    FT_FaceRec_* face,
    uint32_t glyphIndex,
    float ppemX,
    float ppemY,
    uint8_t fgR, uint8_t fgG, uint8_t fgB);

// Decodes PNG bytes via Windows built-in WIC (dynamically loaded) into premultiplied 32-bit BGRA.
bool DecodePngBytesToPBGRA(
    const uint8_t* pngData,
    size_t pngSize,
    int32_t& outW,
    int32_t& outH,
    std::vector<uint8_t>& outPbgra);

// High-quality Mitchell-Netravali Bicubic resampling for premultiplied 32-bit BGRA bitmaps
// (matches macOS CoreGraphics smooth scaling for Apple Color Emoji sbix & CBDT strikes).
void ResamplePremultipliedBGRABicubic(
    const uint8_t* src, int32_t srcW, int32_t srcH,
    uint8_t* dst, int32_t dstW, int32_t dstH);

} // namespace saeot
