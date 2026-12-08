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
