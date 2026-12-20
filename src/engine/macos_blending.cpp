#include "macos_blending.h"
#include <algorithm>
#include <cmath>

namespace saeot {

MacOSGammaBlender::MacOSGammaBlender() {
    Configure(1.80f, 1.45f, 1.12f);
}

void MacOSGammaBlender::Configure(float gamma, float darkTextContrast, float lightTextContrast) {
    m_gamma         = std::clamp(gamma, 1.0f, 2.6f);
    m_darkContrast  = std::clamp(darkTextContrast, 0.8f, 2.2f);
    m_lightContrast = std::clamp(lightTextContrast, 0.7f, 1.6f);

    const float invGamma = 1.0f / m_gamma;

    for (int i = 0; i < 256; ++i) {
        float x = static_cast<float>(i) / 255.0f;
        m_toLinear[i] = std::pow(x, m_gamma);

        // macOS dark-on-light optical core boost: pow(a, 1/darkContrast)
        float darkA = (i == 0) ? 0.0f : std::pow(x, 1.0f / m_darkContrast);
        m_darkCovLut[i] = static_cast<uint8_t>(std::clamp(std::lround(darkA * 255.0f), 0L, 255L));

        // macOS light-on-dark (Dark Mode) bloom suppression: pow(a, lightContrast)
        float lightA = (i == 0) ? 0.0f : std::pow(x, m_lightContrast);
        m_lightCovLut[i] = static_cast<uint8_t>(std::clamp(std::lround(lightA * 255.0f), 0L, 255L));

        // DirectWrite texture curve: D2D/Skia already apply foreground-aware gamma blending using
        // GetAlphaBlendParams, so we apply a gentle midtone optical curve that preserves macOS weight
        // without over-darkening dark mode UI.
        float dwExp = 1.0f / (1.0f + (m_darkContrast - 1.0f) * 0.35f);
        float dwA = (i == 0) ? 0.0f : std::pow(x, dwExp);
        m_dwriteAlphaLut[i] = static_cast<uint8_t>(std::clamp(std::lround(dwA * 255.0f), 0L, 255L));
    }

    for (int i = 0; i <= 4096; ++i) {
        float lin = static_cast<float>(i) / 4096.0f;
        float srgb = std::pow(lin, invGamma);
        m_toSrgb[i] = static_cast<uint8_t>(std::clamp(std::lround(srgb * 255.0f), 0L, 255L));
    }
}

uint8_t MacOSGammaBlender::AdjustCoverageForLuminance(uint8_t rawCoverage, uint8_t fgR, uint8_t fgG, uint8_t fgB) const noexcept {
    return AdjustCoverageWithLuma(rawCoverage, ComputeLuma(fgR, fgG, fgB));
}

void MacOSGammaBlender::BlendGrayscaleBGRA(uint8_t* dstBGRA, uint8_t fgR, uint8_t fgG, uint8_t fgB, uint8_t coverage) const noexcept {
    BlendGrayscaleBGRAWithLuma(dstBGRA, fgR, fgG, fgB, ComputeLuma(fgR, fgG, fgB), coverage);
}

void MacOSGammaBlender::BlendGrayscaleBGRAWithLuma(uint8_t* dstBGRA, uint8_t fgR, uint8_t fgG, uint8_t fgB, float luma, uint8_t coverage) const noexcept {
    if (coverage == 0) return;

    uint8_t effCov = AdjustCoverageWithLuma(coverage, luma);
    if (effCov == 0) return;
    if (effCov == 255) {
        dstBGRA[0] = fgB;
        dstBGRA[1] = fgG;
        dstBGRA[2] = fgR;
        dstBGRA[3] = 255;
        return;
    }

    const float a = static_cast<float>(effCov) * (1.0f / 255.0f);
    const float invA = 1.0f - a;

    const float linB = m_toLinear[fgB] * a + m_toLinear[dstBGRA[0]] * invA;
    const float linG = m_toLinear[fgG] * a + m_toLinear[dstBGRA[1]] * invA;
    const float linR = m_toLinear[fgR] * a + m_toLinear[dstBGRA[2]] * invA;

    dstBGRA[0] = m_toSrgb[static_cast<int>(linB * 4096.0f + 0.5f)];
    dstBGRA[1] = m_toSrgb[static_cast<int>(linG * 4096.0f + 0.5f)];
    dstBGRA[2] = m_toSrgb[static_cast<int>(linR * 4096.0f + 0.5f)];
    dstBGRA[3] = 255;
}

void MacOSGammaBlender::BlendGrayscalePremulBGRAWithLuma(uint8_t* dstBGRA, uint8_t fgR, uint8_t fgG, uint8_t fgB, float luma, uint8_t coverage) const noexcept {
    if (coverage == 0) return;

    const uint8_t srcA = AdjustCoverageWithLuma(coverage, luma);
    if (srcA == 0) return;

    const uint8_t srcB = static_cast<uint8_t>((static_cast<uint32_t>(fgB) * srcA + 127u) / 255u);
    const uint8_t srcG = static_cast<uint8_t>((static_cast<uint32_t>(fgG) * srcA + 127u) / 255u);
    const uint8_t srcR = static_cast<uint8_t>((static_cast<uint32_t>(fgR) * srcA + 127u) / 255u);

    BlendPremultipliedBGRA(dstBGRA, srcB, srcG, srcR, srcA);
}

void MacOSGammaBlender::BlendLcdBGRA(uint8_t* dstBGRA, uint8_t fgR, uint8_t fgG, uint8_t fgB,
                                     uint8_t covR, uint8_t covG, uint8_t covB) const noexcept {
    if ((covR | covG | covB) == 0) return;

    const uint8_t effR = AdjustCoverageForLuminance(covR, fgR, fgG, fgB);
    const uint8_t effG = AdjustCoverageForLuminance(covG, fgR, fgG, fgB);
    const uint8_t effB = AdjustCoverageForLuminance(covB, fgR, fgG, fgB);

    const float aR = static_cast<float>(effR) * (1.0f / 255.0f);
    const float aG = static_cast<float>(effG) * (1.0f / 255.0f);
    const float aB = static_cast<float>(effB) * (1.0f / 255.0f);

    const float linB = m_toLinear[fgB] * aB + m_toLinear[dstBGRA[0]] * (1.0f - aB);
    const float linG = m_toLinear[fgG] * aG + m_toLinear[dstBGRA[1]] * (1.0f - aG);
    const float linR = m_toLinear[fgR] * aR + m_toLinear[dstBGRA[2]] * (1.0f - aR);

    dstBGRA[0] = m_toSrgb[static_cast<int>(linB * 4096.0f + 0.5f)];
    dstBGRA[1] = m_toSrgb[static_cast<int>(linG * 4096.0f + 0.5f)];
    dstBGRA[2] = m_toSrgb[static_cast<int>(linR * 4096.0f + 0.5f)];
    dstBGRA[3] = 255;
}

void MacOSGammaBlender::BlendPremultipliedBGRA(uint8_t* dstBGRA, uint8_t srcB, uint8_t srcG, uint8_t srcR, uint8_t srcA) const noexcept {
    if (srcA == 0) return;
    if (srcA == 255) {
        dstBGRA[0] = srcB;
        dstBGRA[1] = srcG;
        dstBGRA[2] = srcR;
        dstBGRA[3] = 255;
        return;
    }

    // True Porter-Duff SRC_OVER for premultiplied BGRA color emoji:
    // outRGB = srcPremul + dstRGB * (1 - srcA)
    // outA   = srcA + dstA * (1 - srcA) (preserves exact alpha on UxTheme 32-bit ARGB DIBs!)
    const uint32_t invA = 255u - srcA;
    uint32_t outA = srcA + ((static_cast<uint32_t>(dstBGRA[3]) * invA + 127u) / 255u);
    if (outA > 255u) outA = 255u;
    uint32_t outB = srcB + ((static_cast<uint32_t>(dstBGRA[0]) * invA + 127u) / 255u);
    uint32_t outG = srcG + ((static_cast<uint32_t>(dstBGRA[1]) * invA + 127u) / 255u);
    uint32_t outR = srcR + ((static_cast<uint32_t>(dstBGRA[2]) * invA + 127u) / 255u);

    // Strictly preserve premultiplied alpha invariant (B,G,R <= A) required by UpdateLayeredWindow(AC_SRC_ALPHA)
    dstBGRA[0] = static_cast<uint8_t>(outB > outA ? outA : outB);
    dstBGRA[1] = static_cast<uint8_t>(outG > outA ? outA : outG);
    dstBGRA[2] = static_cast<uint8_t>(outR > outA ? outA : outR);
    dstBGRA[3] = static_cast<uint8_t>(outA);
}

void MacOSGammaBlender::BlendPremultipliedBGRAOverOpaque(uint8_t* dstBGRA, uint8_t srcB, uint8_t srcG, uint8_t srcR, uint8_t srcA) const noexcept {
    if (srcA == 0) return;
    if (srcA == 255) {
        dstBGRA[0] = srcB;
        dstBGRA[1] = srcG;
        dstBGRA[2] = srcR;
        dstBGRA[3] = 255;
        return;
    }

    const uint32_t invA = 255u - srcA;
    uint32_t outB = srcB + ((static_cast<uint32_t>(dstBGRA[0]) * invA + 127u) / 255u);
    uint32_t outG = srcG + ((static_cast<uint32_t>(dstBGRA[1]) * invA + 127u) / 255u);
    uint32_t outR = srcR + ((static_cast<uint32_t>(dstBGRA[2]) * invA + 127u) / 255u);

    dstBGRA[0] = static_cast<uint8_t>(outB > 255u ? 255u : outB);
    dstBGRA[1] = static_cast<uint8_t>(outG > 255u ? 255u : outG);
    dstBGRA[2] = static_cast<uint8_t>(outR > 255u ? 255u : outR);
    dstBGRA[3] = 255;
}

} // namespace saeot
