#pragma once

#include "../common/saeot_shared.h"
#include <cstdint>

namespace saeot {

class MacOSGammaBlender {
public:
    MacOSGammaBlender();

    // Rebuilds LUTs whenever gamma or contrast settings change.
    void Configure(float gamma, float darkTextContrast, float lightTextContrast);

    // Precomputes Rec.709 perceptual foreground luminance once per string (3-5x faster inner pixel loop).
    static inline float ComputeLuma(uint8_t fgR, uint8_t fgG, uint8_t fgB) noexcept {
        return (0.2126f * fgR + 0.7152f * fgG + 0.0722f * fgB) * (1.0f / 255.0f);
    }

    // Blends a single macOS grayscale glyph coverage pixel onto an opaque 32-bit BGRA destination pixel.
    void BlendGrayscaleBGRA(uint8_t* dstBGRA, uint8_t fgR, uint8_t fgG, uint8_t fgB, uint8_t coverage) const noexcept;
    void BlendGrayscaleBGRAWithLuma(uint8_t* dstBGRA, uint8_t fgR, uint8_t fgG, uint8_t fgB, float luma, uint8_t coverage) const noexcept;

    // Blends a single macOS grayscale glyph coverage pixel onto a transparent premultiplied 32-bit ARGB surface
    // (for DWM layered overlays / UxTheme BeginBufferedPaint alpha compositing).
    void BlendGrayscalePremulBGRAWithLuma(uint8_t* dstBGRA, uint8_t fgR, uint8_t fgG, uint8_t fgB, float luma, uint8_t coverage) const noexcept;

    // Blends a single Classic macOS FreeType Light LCD (R,G,B coverage) pixel onto a 32-bit BGRA destination pixel.
    void BlendLcdBGRA(uint8_t* dstBGRA, uint8_t fgR, uint8_t fgG, uint8_t fgB,
                      uint8_t covR, uint8_t covG, uint8_t covB) const noexcept;

    // Blends a single premultiplied 32-bit BGRA color emoji pixel onto a premultiplied ARGB destination pixel.
    void BlendPremultipliedBGRA(uint8_t* dstBGRA, uint8_t srcB, uint8_t srcG, uint8_t srcR, uint8_t srcA) const noexcept;

    // Blends a single premultiplied 32-bit BGRA color emoji pixel onto an opaque XRGB/BGRA destination pixel
    // (safe even when GDI FillRect/BitBlt left dstBGRA[3] == 0, preventing dark edge halos on light surfaces).
    void BlendPremultipliedBGRAOverOpaque(uint8_t* dstBGRA, uint8_t srcB, uint8_t srcG, uint8_t srcR, uint8_t srcA) const noexcept;

    // Shapes raw FreeType grayscale coverage for DirectWrite alpha textures.
    inline uint8_t ShapeDirectWriteAlpha(uint8_t rawCoverage) const noexcept {
        return m_dwriteAlphaLut[rawCoverage];
    }

    // Computes foreground-luminance-adjusted effective alpha (0..255).
    uint8_t AdjustCoverageForLuminance(uint8_t rawCoverage, uint8_t fgR, uint8_t fgG, uint8_t fgB) const noexcept;
    inline uint8_t AdjustCoverageWithLuma(uint8_t rawCoverage, float luma) const noexcept {
        if (rawCoverage == 0) return 0;
        if (rawCoverage == 255) return 255;
        float blended = static_cast<float>(m_darkCovLut[rawCoverage]) * (1.0f - luma) +
                        static_cast<float>(m_lightCovLut[rawCoverage]) * luma;
        int v = static_cast<int>(blended + 0.5f);
        return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
    }

private:
    float m_gamma = 1.80f;
    float m_darkContrast = 1.45f;
    float m_lightContrast = 1.12f;

    float   m_toLinear[256]{};       // sRGB 0..255 -> linear [0..1] using macOS gamma
    uint8_t m_toSrgb[4097]{};        // linear [0..4096] -> sRGB 0..255
    uint8_t m_darkCovLut[256]{};     // Boosted core curve for dark text on light bg
    uint8_t m_lightCovLut[256]{};    // Controlled bloom curve for light text on dark bg
    uint8_t m_dwriteAlphaLut[256]{}; // Subtle optical curve for DirectWrite textures
};

} // namespace saeot
