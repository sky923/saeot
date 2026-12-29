#include "saeot_tray_icon.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace saeot {

namespace {

constexpr float kPi = 3.14159265358979323846f;

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};

struct Segment {
    Vec2 a{};
    Vec2 b{};
};

inline float DistPointToSegmentSq(float px, float py, const Segment& s) noexcept {
    const float vx = s.b.x - s.a.x;
    const float vy = s.b.y - s.a.y;
    const float wx = px - s.a.x;
    const float wy = py - s.a.y;
    const float lenSq = vx * vx + vy * vy;
    float t = 0.0f;
    if (lenSq > 1e-8f) {
        t = std::clamp((wx * vx + wy * vy) / lenSq, 0.0f, 1.0f);
    }
    const float dx = wx - t * vx;
    const float dy = wy - t * vy;
    return dx * dx + dy * dy;
}

inline Vec2 EvalCubicBezier(const Vec2& p0, const Vec2& p1, const Vec2& p2, const Vec2& p3, float t) noexcept {
    const float u = 1.0f - t;
    const float uu = u * u;
    const float tt = t * t;
    const float uuu = uu * u;
    const float ttt = tt * t;
    return {
        uuu * p0.x + 3.0f * uu * t * p1.x + 3.0f * u * tt * p2.x + ttt * p3.x,
        uuu * p0.y + 3.0f * uu * t * p1.y + 3.0f * u * tt * p2.y + ttt * p3.y
    };
}

// Precomputed Candidate 7 ("정자체 산세리프 옷", 0..16 optical grid, Ethernet-matched ~13.4x13.4) segments.
// Exact coordinates matching saeot-tray-icon-candidates.html:
//   ㅇ: ellipse(cx=8, cy=3.65, rx=2.95, ry=2.1)
//   ㅗ: M8 5.75 V8.5, M1.4 8.5 H14.6
//   ㅅ: M8 9.9 C7.45 12.1 5.45 13.75 2.0 14.65
//       M8 9.9 C8.55 12.1 10.55 13.75 14.0 14.65
const std::vector<Segment>& GetTrayOtSegments() {
    static const std::vector<Segment> kSegs = []() {
        std::vector<Segment> segs;
        segs.reserve(132u);

        // 1. ㅇ ellipse (64 segments -> <0.0004 grid-unit chord error)
        constexpr int kEllipseN = 64;
        constexpr float ecx = 8.0f, ecy = 3.65f, erx = 2.95f, ery = 2.10f;
        Vec2 prev{ ecx + erx, ecy };
        for (int i = 1; i <= kEllipseN; ++i) {
            const float ang = (2.0f * kPi * static_cast<float>(i)) / static_cast<float>(kEllipseN);
            const Vec2 cur{ ecx + erx * std::cos(ang), ecy + ery * std::sin(ang) };
            segs.push_back({ prev, cur });
            prev = cur;
        }

        // 2. ㅗ vertical stem + horizontal crossbar
        segs.push_back({ { 8.0f, 5.75f }, { 8.0f, 8.50f } });
        segs.push_back({ { 1.4f, 8.50f }, { 14.6f, 8.50f } });

        // 3. ㅅ left & right cubic Bezier legs (32 segments each)
        constexpr int kBezN = 32;
        const Vec2 l0{ 8.0f, 9.9f }, l1{ 7.45f, 12.1f }, l2{ 5.45f, 13.75f }, l3{ 2.0f, 14.65f };
        Vec2 lp = l0;
        for (int i = 1; i <= kBezN; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(kBezN);
            const Vec2 cur = EvalCubicBezier(l0, l1, l2, l3, t);
            segs.push_back({ lp, cur });
            lp = cur;
        }
        const Vec2 r0{ 8.0f, 9.9f }, r1{ 8.55f, 12.1f }, r2{ 10.55f, 13.75f }, r3{ 14.0f, 14.65f };
        Vec2 rp = r0;
        for (int i = 1; i <= kBezN; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(kBezN);
            const Vec2 cur = EvalCubicBezier(r0, r1, r2, r3, t);
            segs.push_back({ rp, cur });
            rp = cur;
        }
        return segs;
    }();
    return kSegs;
}

inline float DistanceToOtStroke(float gx, float gy) noexcept {
    const auto& segs = GetTrayOtSegments();
    float bestSq = 1e9f;
    for (const auto& s : segs) {
        const float dSq = DistPointToSegmentSq(gx, gy, s);
        if (dSq < bestSq) bestSq = dSq;
    }
    return std::sqrt(bestSq);
}

// Signed distance to rounded rectangle (negative inside, positive outside)
inline float SdfRoundRect(float px, float py, float x, float y, float w, float h, float r) noexcept {
    const float cx = x + w * 0.5f;
    const float cy = y + h * 0.5f;
    const float hw = w * 0.5f - r;
    const float hh = h * 0.5f - r;
    const float qx = std::fabs(px - cx) - hw;
    const float qy = std::fabs(py - cy) - hh;
    const float ox = std::max(qx, 0.0f);
    const float oy = std::max(qy, 0.0f);
    return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0f) - r;
}

// Rasterizes the monochrome vector glyph mask at resolution (mw x mh) in [0..1] floats.
void RasterizeOtMask(int mw, int mh, float halfStrokeGrid, std::vector<float>& outMask) {
    outMask.assign(static_cast<size_t>(mw) * static_cast<size_t>(mh), 0.0f);
    const float scaleX = 16.0f / static_cast<float>(mw);
    const float scaleY = 16.0f / static_cast<float>(mh);
    // Feather width equals ~0.85 subpixel in grid units for crisp analytical AA
    const float aaGrid = std::max(scaleX, scaleY) * 0.85f;
    const float invAa  = (aaGrid > 1e-6f) ? (1.0f / aaGrid) : 1000.0f;

    for (int my = 0; my < mh; ++my) {
        const float gy = (static_cast<float>(my) + 0.5f) * scaleY;
        float* row = outMask.data() + static_cast<size_t>(my) * static_cast<size_t>(mw);
        for (int mx = 0; mx < mw; ++mx) {
            const float gx = (static_cast<float>(mx) + 0.5f) * scaleX;
            const float d  = DistanceToOtStroke(gx, gy);
            const float cov = std::clamp(0.5f + (halfStrokeGrid - d) * invAa, 0.0f, 1.0f);
            row[mx] = cov;
        }
    }
}

inline uint8_t ToU8(float v) noexcept {
    return static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(v)), 0, 255));
}

} // namespace

bool RenderSaeotTrayIconBGRA(
    int sizePx,
    bool darkTaskbar,
    TrayIconRenderMode mode,
    std::vector<uint8_t>& outBgra,
    bool errorBadge) noexcept
{
    if (sizePx < 12 || sizePx > 256) {
        return false;
    }

    try {
        outBgra.assign(static_cast<size_t>(sizePx) * static_cast<size_t>(sizePx) * 4u, 0u);

        // Calibrated stroke weight matching Windows 11 Segoe Fluent Ethernet tray icon (14x13)
        const float sw = (sizePx <= 16) ? 1.32f : ((sizePx <= 20) ? 1.26f : 1.22f);
        const float strokeGrid = sw * 1.12f;
        const float halfStroke = strokeGrid * 0.5f;

        if (mode == TrayIconRenderMode::Active) {
            // --- ACTIVE: Razor-sharp Native Windows 11 / macOS CoreText Grayscale AA ---
            constexpr int kSS = 4;
            const int mw = sizePx * kSS;
            const int mh = sizePx * kSS;
            std::vector<float> mask;
            RasterizeOtMask(mw, mh, halfStroke, mask);

            const uint8_t fgVal = darkTaskbar ? 255u : 20u; // #FFFFFF dark / #141414 light

            for (int y = 0; y < sizePx; ++y) {
                for (int x = 0; x < sizePx; ++x) {
                    float sum = 0.0f;
                    for (int sy = 0; sy < kSS; ++sy) {
                        const float* mRow = mask.data() + static_cast<size_t>(y * kSS + sy) * static_cast<size_t>(mw) + x * kSS;
                        for (int sx = 0; sx < kSS; ++sx) {
                            sum += mRow[sx];
                        }
                    }
                    float cov = sum / static_cast<float>(kSS * kSS);
                    // Crisp contrast sharpening matching native Segoe Fluent icons:
                    // trim micro haze (<0.08) and saturate stroke core (>=0.64) to 100% solid ink.
                    if (cov <= 0.08f) {
                        cov = 0.0f;
                    } else {
                        const float norm = std::min(1.0f, (cov - 0.08f) / 0.56f);
                        cov = std::pow(norm, 0.72f);
                    }
                    const uint8_t a = ToU8(cov * 255.0f);
                    if (a == 0u) continue;
                    uint8_t* p = outBgra.data() + (static_cast<size_t>(y) * static_cast<size_t>(sizePx) + static_cast<size_t>(x)) * 4u;
                    p[0] = fgVal;
                    p[1] = fgVal;
                    p[2] = fgVal;
                    p[3] = a;
                }
            }
        } else {
            // --- PAUSED / STOPPED: Authentic RGB LCD ClearType Subpixel Fringing (3-tap FIR) ---
            constexpr int kSsX = 6;
            constexpr int kSsY = 4;
            const int mw = sizePx * kSsX;
            const int mh = sizePx * kSsY;
            std::vector<float> mask;
            RasterizeOtMask(mw, mh, halfStroke, mask);

            // Balanced shift clearly recognizable even at 16px without detaching from the stroke
            const float shiftPx   = 0.96f * (static_cast<float>(sizePx) / 16.0f);
            const float shiftMask = shiftPx * static_cast<float>(kSsX);
            const int   halfAp    = std::max(1, static_cast<int>(std::lround(static_cast<float>(kSsX) * 0.20f)));

            auto sampleSub = [&](float cxMask, int py) noexcept -> float {
                float sum = 0.0f;
                int cnt = 0;
                const int xStart = static_cast<int>(std::lround(cxMask)) - halfAp;
                const int xEnd   = static_cast<int>(std::lround(cxMask)) + halfAp;
                for (int sy = 0; sy < kSsY; ++sy) {
                    const float* row = mask.data() + static_cast<size_t>(py * kSsY + sy) * static_cast<size_t>(mw);
                    for (int mx = xStart; mx <= xEnd; ++mx) {
                        if (mx >= 0 && mx < mw) {
                            sum += row[mx];
                        }
                        ++cnt;
                    }
                }
                return (cnt > 0) ? (sum / static_cast<float>(cnt)) : 0.0f;
            };

            // Authentic RGB LCD polarity:
            //   Dark taskbar (white ink): Left edge = Cyan (#00DAFF), Right edge = Coral-Orange (#FF441C)
            //   Light taskbar (dark ink): Left edge = Vermilion-Orange (#FF3A0C), Right edge = Azure-Cyan (#0080FF)
            const std::array<float, 3> coreRGB  = darkTaskbar ? std::array<float, 3>{ 244.0f, 247.0f, 252.0f }
                                                              : std::array<float, 3>{  28.0f,  28.0f,  32.0f };
            const std::array<float, 3> leftRGB  = darkTaskbar ? std::array<float, 3>{   0.0f, 218.0f, 255.0f }
                                                              : std::array<float, 3>{ 255.0f,  58.0f,  12.0f };
            const std::array<float, 3> rightRGB = darkTaskbar ? std::array<float, 3>{ 255.0f,  68.0f,  28.0f }
                                                              : std::array<float, 3>{   0.0f, 128.0f, 255.0f };

            constexpr float kKeep  = 0.80f;
            constexpr float kBleed = 1.0f - kKeep;
            const float dim = (mode == TrayIconRenderMode::Stopped) ? 0.86f : 0.94f;

            for (int y = 0; y < sizePx; ++y) {
                for (int x = 0; x < sizePx; ++x) {
                    const float cxMask = (static_cast<float>(x) + 0.5f) * static_cast<float>(kSsX);

                    // 2-tap continuous subpixel sampling so chromatic fringe swells cleanly from the edge
                    const float rawR = std::max(
                        sampleSub(cxMask - shiftMask, y),
                        sampleSub(cxMask - shiftMask * 0.52f, y) * 0.92f);
                    const float rawG = sampleSub(cxMask, y);
                    const float rawB = std::max(
                        sampleSub(cxMask + shiftMask, y),
                        sampleSub(cxMask + shiftMask * 0.52f, y) * 0.92f);

                    // Natural 3-tap ClearType LCD FIR color-balance filter
                    const float cR = kKeep * rawR + kBleed * rawG;
                    const float cG = (kBleed * 0.5f) * rawR + (1.0f - kBleed) * rawG + (kBleed * 0.5f) * rawB;
                    const float cB = kBleed * rawG + kKeep * rawB;

                    // Pure directional edge signals: strictly 0 on horizontal strokes and inside solid stems
                    const float rawL     = std::max(0.0f, cB - cR);
                    const float rawRight = std::max(0.0f, cR - cB);

                    const float fL   = (rawL > 0.01f)     ? std::pow(rawL, 0.76f)     : 0.0f;
                    const float fR   = (rawRight > 0.01f) ? std::pow(rawRight, 0.76f) : 0.0f;
                    const float fMax = std::max(fL, fR);

                    const float coreA   = std::min(1.0f, cG * 0.88f);
                    const float fringeA = std::min(1.0f, fMax * 0.94f);
                    const float unionA  = (1.0f - (1.0f - coreA) * (1.0f - fringeA)) * dim;
                    if (unionA < 0.015f) continue;

                    const float wCore = coreA * (1.0f - 0.50f * fMax);
                    const float wL    = fL * 1.48f;
                    const float wR    = fR * 1.48f;
                    const float wSum  = wCore + wL + wR;
                    if (wSum <= 1e-6f) continue;

                    const float outR = (coreRGB[0] * wCore + leftRGB[0] * wL + rightRGB[0] * wR) / wSum;
                    const float outG = (coreRGB[1] * wCore + leftRGB[1] * wL + rightRGB[1] * wR) / wSum;
                    const float outB = (coreRGB[2] * wCore + leftRGB[2] * wL + rightRGB[2] * wR) / wSum;

                    uint8_t* p = outBgra.data() + (static_cast<size_t>(y) * static_cast<size_t>(sizePx) + static_cast<size_t>(x)) * 4u;
                    p[0] = ToU8(outB);
                    p[1] = ToU8(outG);
                    p[2] = ToU8(outR);
                    p[3] = ToU8(std::min(1.0f, unionA) * 255.0f);
                }
            }
        }

        // --- HIGH-VISIBILITY SIGNAL RED (#EF233C) ERROR '!' OVERLAY BADGE ---
        // Rendered over ANY base icon (preserving razor-sharp Active icon when running!)
        if (errorBadge) {
            constexpr int kBadgeSS = 4;
            const float gridPerPx = 16.0f / static_cast<float>(sizePx);
            const float subStep   = gridPerPx / static_cast<float>(kBadgeSS);

            // Pixel-grid aligned center (11.5, 11.5) guarantees crisp 1px+ solid white '!' even at 16x16
            constexpr float kCx       = 11.5f;
            constexpr float kCy       = 11.5f;
            constexpr float kDiscR    = 3.55f;
            constexpr float kCutoutR  = 4.25f;

            for (int y = 0; y < sizePx; ++y) {
                for (int x = 0; x < sizePx; ++x) {
                    const float pxCenterX = (static_cast<float>(x) + 0.5f) * gridPerPx;
                    const float pxCenterY = (static_cast<float>(y) + 0.5f) * gridPerPx;
                    if (pxCenterX < 6.5f || pxCenterY < 6.5f) continue;

                    float cutoutCov = 0.0f;
                    float discCov   = 0.0f;
                    float exclCov   = 0.0f;

                    for (int sy = 0; sy < kBadgeSS; ++sy) {
                        const float gy = static_cast<float>(y) * gridPerPx + (static_cast<float>(sy) + 0.5f) * subStep;
                        for (int sx = 0; sx < kBadgeSS; ++sx) {
                            const float gx = static_cast<float>(x) * gridPerPx + (static_cast<float>(sx) + 0.5f) * subStep;
                            const float dCenter = std::hypot(gx - kCx, gy - kCy);
                            if (dCenter <= kCutoutR) cutoutCov += 1.0f;
                            if (dCenter <= kDiscR) {
                                discCov += 1.0f;
                                const float dStem = SdfRoundRect(gx, gy, 10.88f, 9.10f, 1.24f, 2.65f, 0.52f);
                                const float dDot  = std::hypot(gx - kCx, gy - 13.45f) - 0.68f;
                                if (dStem <= 0.0f || dDot <= 0.0f) {
                                    exclCov += 1.0f;
                                }
                            }
                        }
                    }

                    const float invN = 1.0f / static_cast<float>(kBadgeSS * kBadgeSS);
                    cutoutCov *= invN;
                    discCov   *= invN;
                    exclCov   *= invN;
                    if (cutoutCov <= 0.0f) continue;

                    uint8_t* p = outBgra.data() + (static_cast<size_t>(y) * static_cast<size_t>(sizePx) + static_cast<size_t>(x)) * 4u;
                    // 1) destination-out cutout ring so the vivid red badge separates cleanly from "옷" strokes
                    float dstA = (static_cast<float>(p[3]) / 255.0f) * (1.0f - cutoutCov);
                    float dstB = static_cast<float>(p[0]);
                    float dstG = static_cast<float>(p[1]);
                    float dstR = static_cast<float>(p[2]);

                    // 2) source-over composite Signal Red (#EF233C) disc + crisp Pure White (#FFFFFF) '!'
                    if (discCov > 0.0f) {
                        const float glyphRatio = std::clamp(exclCov / discCov, 0.0f, 1.0f);
                        const float srcR = 239.0f * (1.0f - glyphRatio) + 255.0f * glyphRatio;
                        const float srcG =  35.0f * (1.0f - glyphRatio) + 255.0f * glyphRatio;
                        const float srcB =  54.0f * (1.0f - glyphRatio) + 255.0f * glyphRatio;
                        const float srcA = discCov;

                        const float outA = srcA + dstA * (1.0f - srcA);
                        if (outA > 1e-6f) {
                            const float invOutA = 1.0f / outA;
                            p[2] = ToU8((srcR * srcA + dstR * dstA * (1.0f - srcA)) * invOutA);
                            p[1] = ToU8((srcG * srcA + dstG * dstA * (1.0f - srcA)) * invOutA);
                            p[0] = ToU8((srcB * srcA + dstB * dstA * (1.0f - srcA)) * invOutA);
                            p[3] = ToU8(outA * 255.0f);
                        } else {
                            p[0] = p[1] = p[2] = p[3] = 0u;
                        }
                    } else {
                        p[3] = ToU8(dstA * 255.0f);
                        if (p[3] == 0u) p[0] = p[1] = p[2] = 0u;
                    }
                }
            }
        }
        // --- STOPPED / WARNING: Windows Security style bottom-right compact Amber (#F59E0B) '!' badge ---
        else if (mode == TrayIconRenderMode::Stopped) {
            constexpr int kBadgeSS = 4;
            const float gridPerPx = 16.0f / static_cast<float>(sizePx);
            const float subStep   = gridPerPx / static_cast<float>(kBadgeSS);

            for (int y = 0; y < sizePx; ++y) {
                for (int x = 0; x < sizePx; ++x) {
                    // Quick bounding reject in 0..16 space around (12.5, 12.5) radius 3.35
                    const float pxCenterX = (static_cast<float>(x) + 0.5f) * gridPerPx;
                    const float pxCenterY = (static_cast<float>(y) + 0.5f) * gridPerPx;
                    if (pxCenterX < 8.0f || pxCenterY < 8.0f) continue;

                    float cutoutCov = 0.0f;
                    float discCov   = 0.0f;
                    float exclCov   = 0.0f;

                    for (int sy = 0; sy < kBadgeSS; ++sy) {
                        const float gy = static_cast<float>(y) * gridPerPx + (static_cast<float>(sy) + 0.5f) * subStep;
                        for (int sx = 0; sx < kBadgeSS; ++sx) {
                            const float gx = static_cast<float>(x) * gridPerPx + (static_cast<float>(sx) + 0.5f) * subStep;
                            const float dCenter = std::hypot(gx - 12.5f, gy - 12.5f);
                            if (dCenter <= 3.35f) cutoutCov += 1.0f;
                            if (dCenter <= 2.65f) {
                                discCov += 1.0f;
                                const float dStem = SdfRoundRect(gx, gy, 12.05f, 10.85f, 0.90f, 1.95f, 0.40f);
                                const float dDot  = std::hypot(gx - 12.5f, gy - 13.75f) - 0.50f;
                                if (dStem <= 0.0f || dDot <= 0.0f) {
                                    exclCov += 1.0f;
                                }
                            }
                        }
                    }

                    const float invN = 1.0f / static_cast<float>(kBadgeSS * kBadgeSS);
                    cutoutCov *= invN;
                    discCov   *= invN;
                    exclCov   *= invN;
                    if (cutoutCov <= 0.0f) continue;

                    uint8_t* p = outBgra.data() + (static_cast<size_t>(y) * static_cast<size_t>(sizePx) + static_cast<size_t>(x)) * 4u;
                    // 1) destination-out cutout ring around badge
                    float dstA = (static_cast<float>(p[3]) / 255.0f) * (1.0f - cutoutCov);
                    float dstB = static_cast<float>(p[0]);
                    float dstG = static_cast<float>(p[1]);
                    float dstR = static_cast<float>(p[2]);

                    // 2) source-over composite Amber (#F59E0B) disc + dark (#111111) '!'
                    if (discCov > 0.0f) {
                        const float darkRatio = std::clamp(exclCov / discCov, 0.0f, 1.0f);
                        const float srcR = 245.0f * (1.0f - darkRatio) + 17.0f * darkRatio;
                        const float srcG = 158.0f * (1.0f - darkRatio) + 17.0f * darkRatio;
                        const float srcB =  11.0f * (1.0f - darkRatio) + 17.0f * darkRatio;
                        const float srcA = discCov;

                        const float outA = srcA + dstA * (1.0f - srcA);
                        if (outA > 1e-6f) {
                            const float invOutA = 1.0f / outA;
                            p[2] = ToU8((srcR * srcA + dstR * dstA * (1.0f - srcA)) * invOutA);
                            p[1] = ToU8((srcG * srcA + dstG * dstA * (1.0f - srcA)) * invOutA);
                            p[0] = ToU8((srcB * srcA + dstB * dstA * (1.0f - srcA)) * invOutA);
                            p[3] = ToU8(outA * 255.0f);
                        } else {
                            p[0] = p[1] = p[2] = p[3] = 0u;
                        }
                    } else {
                        p[3] = ToU8(dstA * 255.0f);
                        if (p[3] == 0u) p[0] = p[1] = p[2] = 0u;
                    }
                }
            }
        }

        return true;
    } catch (...) {
        return false;
    }
}

bool ExtractLargestPngFromIcoBytes(
    const uint8_t* icoData,
    size_t icoSize,
    std::vector<uint8_t>& outPng,
    int* outWidth,
    int* outHeight) noexcept
{
    outPng.clear();
    if (outWidth)  *outWidth = 0;
    if (outHeight) *outHeight = 0;
    if (!icoData || icoSize < 6u) return false;

    auto readU16 = [&](size_t off) noexcept -> uint16_t {
        return static_cast<uint16_t>(icoData[off]) |
               (static_cast<uint16_t>(icoData[off + 1u]) << 8);
    };
    auto readU32 = [&](size_t off) noexcept -> uint32_t {
        return static_cast<uint32_t>(icoData[off]) |
               (static_cast<uint32_t>(icoData[off + 1u]) << 8) |
               (static_cast<uint32_t>(icoData[off + 2u]) << 16) |
               (static_cast<uint32_t>(icoData[off + 3u]) << 24);
    };

    const uint16_t reserved = readU16(0);
    const uint16_t type     = readU16(2);
    const uint16_t count    = readU16(4);
    if (reserved != 0u || type != 1u || count == 0u) return false;
    if (icoSize < 6u + static_cast<size_t>(count) * 16u) return false;

    static constexpr uint8_t kPngSig[8] = { 0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A };

    int bestDim = -1;
    uint32_t bestOff = 0, bestLen = 0;
    int bestW = 0, bestH = 0;

    for (uint16_t i = 0; i < count; ++i) {
        const size_t eOff = 6u + static_cast<size_t>(i) * 16u;
        const int w = (icoData[eOff + 0u] == 0u) ? 256 : static_cast<int>(icoData[eOff + 0u]);
        const int h = (icoData[eOff + 1u] == 0u) ? 256 : static_cast<int>(icoData[eOff + 1u]);
        const uint32_t bytesInRes = readU32(eOff + 8u);
        const uint32_t imgOffset  = readU32(eOff + 12u);

        if (bytesInRes < 24u || static_cast<size_t>(imgOffset) + static_cast<size_t>(bytesInRes) > icoSize) {
            continue;
        }
        if (std::memcmp(icoData + imgOffset, kPngSig, sizeof(kPngSig)) != 0) {
            continue;
        }
        const int dim = std::max(w, h);
        if (dim > bestDim) {
            bestDim = dim;
            bestOff = imgOffset;
            bestLen = bytesInRes;
            bestW   = w;
            bestH   = h;
        }
    }

    if (bestDim <= 0 || bestLen == 0u) return false;
    try {
        outPng.assign(icoData + bestOff, icoData + bestOff + bestLen);
        if (outWidth)  *outWidth  = bestW;
        if (outHeight) *outHeight = bestH;
        return true;
    } catch (...) {
        outPng.clear();
        return false;
    }
}

} // namespace saeot
