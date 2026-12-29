#pragma once

#include "saeot_shared.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace saeot {

// Standard FreeType 2.x ABI bit flags (stable since FreeType 2.0 across 2.6..2.15+).
// Verified via static_assert against <freetype/freetype.h> inside src/hook/freetype_hook.cpp.
inline constexpr int32_t  kExtFtLoadNoScale       = (1 << 0);
inline constexpr int32_t  kExtFtLoadNoHinting     = (1 << 1);
inline constexpr int32_t  kExtFtLoadRender        = (1 << 2);
inline constexpr int32_t  kExtFtLoadNoBitmap      = (1 << 3);
inline constexpr int32_t  kExtFtLoadForceAutohint = (1 << 5);
inline constexpr int32_t  kExtFtLoadNoAutohint    = (1 << 15);
inline constexpr int32_t  kExtFtLoadColor         = (1 << 20);
inline constexpr int32_t  kExtFtLoadTargetMask    = (15 << 16);

inline constexpr int32_t  kExtFtRenderModeNormal  = 0;
inline constexpr int32_t  kExtFtRenderModeLight   = 1;
inline constexpr int32_t  kExtFtRenderModeMono    = 2;
inline constexpr int32_t  kExtFtRenderModeLcd     = 3;
inline constexpr int32_t  kExtFtRenderModeLcdV    = 4;

inline constexpr int32_t  kExtFtLoadTargetNormal  = (kExtFtRenderModeNormal << 16);
inline constexpr int32_t  kExtFtLoadTargetLight   = (kExtFtRenderModeLight  << 16);
inline constexpr int32_t  kExtFtLoadTargetMono    = (kExtFtRenderModeMono   << 16);
inline constexpr int32_t  kExtFtLoadTargetLcd     = (kExtFtRenderModeLcd    << 16);

inline constexpr uint8_t  kExtFtPixelModeNone     = 0;
inline constexpr uint8_t  kExtFtPixelModeMono     = 1;
inline constexpr uint8_t  kExtFtPixelModeGray     = 2;
inline constexpr uint8_t  kExtFtPixelModeLcd      = 5;
inline constexpr uint8_t  kExtFtPixelModeLcdV     = 6;
inline constexpr uint8_t  kExtFtPixelModeBgra     = 7;

// Rewrites FreeType FT_Load_Glyph load_flags to match saeot's macOS rendering settings
// (hinting mode + embedded bitmap suppression) while strictly preserving design-unit queries
// (FT_LOAD_NO_SCALE), color emoji fonts (FT_LOAD_COLOR / FT_HAS_COLOR), and bitmap-only fonts.
inline int32_t ComputeExternalFreeTypeLoadFlags(
    int32_t origFlags,
    const SaeotConfig& cfg,
    bool isScalable,
    bool isColorFont,
    bool hasFixedSizes) noexcept
{
    if ((origFlags & kExtFtLoadNoScale) != 0) {
        return origFlags;
    }
    if (isColorFont || (origFlags & kExtFtLoadColor) != 0) {
        return origFlags;
    }
    if (!isScalable) {
        return origFlags;
    }

    int32_t flags = origFlags;

    // Suppress ugly EBDT/bdat embedded bitmap strikes (Gulim/Dotum/SimSun/MS Gothic)
    // whenever IgnoreEmbeddedBitmaps is enabled on a scalable vector font.
    if (cfg.ignoreEmbeddedBitmaps != 0) {
        flags |= kExtFtLoadNoBitmap;
    } else if (hasFixedSizes) {
        // Respect caller's bitmap preference when the user explicitly disabled IgnoreEmbeddedBitmaps.
    }

    // Strip caller hinting/target bits and apply saeot's configured hinting profile.
    flags &= ~(kExtFtLoadNoHinting | kExtFtLoadNoAutohint | kExtFtLoadForceAutohint | kExtFtLoadTargetMask);

    if (cfg.renderMode == kRenderModeAliasedMono) {
        if (cfg.hintingMode == kHintingNone) {
            flags |= (kExtFtLoadNoHinting | kExtFtLoadNoAutohint);
        } else {
            flags |= kExtFtLoadTargetMono;
        }
    } else if (cfg.hintingMode == kHintingLight) {
        flags |= kExtFtLoadTargetLight;
    } else if (cfg.hintingMode == kHintingNormal) {
        flags |= IsLcdRenderMode(cfg.renderMode) ? kExtFtLoadTargetLcd : kExtFtLoadTargetNormal;
    } else {
        // Default macOS CoreText mode: completely unhinted geometric outlines.
        flags |= (kExtFtLoadNoHinting | kExtFtLoadNoAutohint);
    }

    return flags;
}

// Computes macOS optical stem darkening (in FreeType 26.6 fixed-point units) matching
// MacOSFreeTypeEngine::RasterizeGlyph. Returns false when stem darkening should be skipped.
inline bool ComputeExternalFreeTypeStemDarkening26_6(
    float ppemX,
    float ppemY,
    const SaeotConfig& cfg,
    int32_t& outDx,
    int32_t& outDy) noexcept
{
    outDx = 0;
    outDy = 0;
    if (cfg.renderMode == kRenderModeAliasedMono || cfg.stemDarkeningStrength <= 0.001f) {
        return false;
    }
    const float minP = static_cast<float>(cfg.minPpem > 0 ? cfg.minPpem : 5u);
    const float maxP = static_cast<float>(cfg.maxPpem > 0 ? cfg.maxPpem : 256u);
    if (ppemX < minP || ppemY < minP || ppemX > maxP || ppemY > maxP) {
        return false;
    }

    const float avgPpem = 0.5f * (ppemX + ppemY);
    const float sizeScale = std::clamp(16.0f / std::max(avgPpem, 8.0f), 0.20f, 1.15f);
    outDx = static_cast<int32_t>(std::lround(64.0f * 0.34f * cfg.stemDarkeningStrength * sizeScale));
    outDy = static_cast<int32_t>(std::lround(64.0f * 0.20f * cfg.stemDarkeningStrength * sizeScale));
    return (outDx > 0 || outDy > 0);
}

// Reconciles an external FreeType FT_Render_Mode request with saeot's configured render mode
// while preserving strict buffer-format and alpha-compositing compatibility with the host:
// - NEVER turns a 1-byte grayscale request into a 3-byte LCD bitmap (buffer overflow risk).
// - NEVER turns an explicit 1-bit FT_RENDER_MODE_MONO request into 8-bit FT_RENDER_MODE_NORMAL
//   (binary non-AA compositors like Java2D DrawGlyphList threshold every non-zero byte to solid black!).
// Instead, Java AWT receives FE_FONTSMOOTHINGCLEARTYPE on SPI_GETFONTSMOOTHINGTYPE so Java2D selects
// its full 8-bit antialiased pipeline for all fonts/sizes (bypassing 1995 GASP 1-bit thresholds).
inline int32_t ReconcileExternalFreeTypeRenderMode(
    int32_t requestedMode,
    const SaeotConfig& cfg,
    bool allowGrayToMonoDowngrade) noexcept
{
    if (requestedMode == kExtFtRenderModeMono) {
        return kExtFtRenderModeMono;
    }
    if (cfg.renderMode == kRenderModeAliasedMono) {
        if (allowGrayToMonoDowngrade &&
            (requestedMode == kExtFtRenderModeNormal || requestedMode == kExtFtRenderModeLight)) {
            return kExtFtRenderModeMono;
        }
        return requestedMode;
    }
    if (requestedMode == kExtFtRenderModeLight && cfg.hintingMode == kHintingNone) {
        return kExtFtRenderModeNormal;
    }
    return requestedMode;
}

// Returns true when an external FreeType process (e.g. Java AWT/Swing) querying
// SPI_GETFONTSMOOTHINGTYPE should be presented with FE_FONTSMOOTHINGCLEARTYPE so that
// Java2D enables its full 8-bit antialiased compositing pipeline across all fonts and sizes
// instead of falling back to GASP 1-bit monochrome (which disables AA on Arial/Gulim 9-17px).
inline bool ShouldPresentClearTypeToJavaAwt(const SaeotConfig& cfg) noexcept {
    return cfg.renderMode != kRenderModeWindowsNative &&
           cfg.renderMode != kRenderModeAliasedMono;
}

// Builds the 256-entry optical coverage shaping LUT for external FreeType grayscale/LCD bitmaps.
// Uses a gentle foreground-agnostic midtone boost calibrated to cfg.darkTextContrast (balanced so
// light-theme Swing/Updater dialogs look rich & crisp while dark-theme IDE editors stay clean).
inline void BuildExternalFreeTypeCoverageLut(const SaeotConfig& cfg, uint8_t outLut[256]) noexcept {
    if (!outLut) return;
    if (cfg.renderMode == kRenderModeAliasedMono) {
        for (int i = 0; i < 256; ++i) {
            outLut[i] = static_cast<uint8_t>(i);
        }
        return;
    }

    const float darkContrast = std::clamp(cfg.darkTextContrast, 0.8f, 2.2f);
    // Slightly stronger than DirectWrite's 0.35 (0.45) because Java2D/Swing MaskFill composites
    // directly in sRGB without Direct2D's linear gamma blending, while staying gentle enough for
    // dark-mode IDE themes (Darcula / Islands Dark).
    const float expVal = 1.0f / (1.0f + (darkContrast - 1.0f) * 0.45f);
    outLut[0] = 0;
    for (int i = 1; i < 255; ++i) {
        const float x = static_cast<float>(i) / 255.0f;
        const float y = std::pow(x, expVal);
        outLut[i] = static_cast<uint8_t>(std::clamp(std::lround(y * 255.0f), 0L, 255L));
    }
    outLut[255] = 255;
}

// Applies optical coverage shaping and (for LCD buffers) Grayscale chroma collapse or BGR swap
// directly in-place on a rendered FreeType bitmap without changing its dimensions or pixel_mode.
inline void ShapeExternalFreeTypeBitmapPixels(
    uint8_t* buffer,
    uint32_t rows,
    uint32_t width,
    int32_t pitch,
    uint8_t pixelMode,
    const SaeotConfig& cfg,
    const uint8_t lut[256]) noexcept
{
    if (!buffer || rows == 0 || width == 0 || pitch == 0 || !lut) return;
    if (cfg.renderMode == kRenderModeAliasedMono) return;
    if (pixelMode == kExtFtPixelModeMono || pixelMode == kExtFtPixelModeBgra || pixelMode == kExtFtPixelModeNone) {
        return;
    }

    const uint32_t absPitch = static_cast<uint32_t>(pitch < 0 ? -pitch : pitch);
    if (width > absPitch) return;

    if (pixelMode == kExtFtPixelModeGray) {
        for (uint32_t r = 0; r < rows; ++r) {
            uint8_t* row = (pitch >= 0)
                ? (buffer + static_cast<size_t>(r) * static_cast<size_t>(absPitch))
                : (buffer + static_cast<size_t>(rows - 1u - r) * static_cast<size_t>(absPitch));
            for (uint32_t c = 0; c < width; ++c) {
                row[c] = lut[row[c]];
            }
        }
    } else if (pixelMode == kExtFtPixelModeLcd) {
        const uint32_t pxCount = width / 3u;
        const bool collapseToGray = (cfg.renderMode == kRenderModeMacOSGrayscale);
        const bool swapBgr        = (cfg.renderMode == kRenderModeMacOSClassicLCDBGR);
        for (uint32_t r = 0; r < rows; ++r) {
            uint8_t* row = (pitch >= 0)
                ? (buffer + static_cast<size_t>(r) * static_cast<size_t>(absPitch))
                : (buffer + static_cast<size_t>(rows - 1u - r) * static_cast<size_t>(absPitch));
            if (collapseToGray) {
                for (uint32_t x = 0; x < pxCount; ++x) {
                    const uint32_t base = x * 3u;
                    const uint32_t avg = (static_cast<uint32_t>(row[base]) +
                                          static_cast<uint32_t>(row[base + 1u]) +
                                          static_cast<uint32_t>(row[base + 2u]) + 1u) / 3u;
                    const uint8_t shaped = lut[avg > 255u ? 255u : avg];
                    row[base]      = shaped;
                    row[base + 1u] = shaped;
                    row[base + 2u] = shaped;
                }
            } else if (swapBgr) {
                for (uint32_t x = 0; x < pxCount; ++x) {
                    const uint32_t base = x * 3u;
                    const uint8_t cr = lut[row[base]];
                    const uint8_t cg = lut[row[base + 1u]];
                    const uint8_t cb = lut[row[base + 2u]];
                    row[base]      = cb;
                    row[base + 1u] = cg;
                    row[base + 2u] = cr;
                }
            } else {
                for (uint32_t c = 0; c < pxCount * 3u; ++c) {
                    row[c] = lut[row[c]];
                }
            }
        }
    } else if (pixelMode == kExtFtPixelModeLcdV) {
        for (uint32_t r = 0; r < rows; ++r) {
            uint8_t* row = (pitch >= 0)
                ? (buffer + static_cast<size_t>(r) * static_cast<size_t>(absPitch))
                : (buffer + static_cast<size_t>(rows - 1u - r) * static_cast<size_t>(absPitch));
            for (uint32_t c = 0; c < width; ++c) {
                row[c] = lut[row[c]];
            }
        }
    }
}

} // namespace saeot
