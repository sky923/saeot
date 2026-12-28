#include "macos_color_emoji.h"
#include "macos_freetype_engine.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wincodec.h>
#include <objbase.h>
#include <usp10.h>

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_COLOR_H
#include FT_OUTLINE_H
#include FT_TRUETYPE_TABLES_H

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace saeot {

namespace {

constexpr float kPi = 3.14159265358979323846f;

struct RGBAf {
    // Premultiplied linear-ish sRGB [0..1]
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 0.0f;
};

struct Mat23 {
    // x' = xx*x + xy*y + dx
    // y' = yx*x + yy*y + dy
    float xx = 1.0f, xy = 0.0f, dx = 0.0f;
    float yx = 0.0f, yy = 1.0f, dy = 0.0f;

    static Mat23 Identity() { return {1, 0, 0, 0, 1, 0}; }
    static Mat23 Translate(float tx, float ty) { return {1, 0, tx, 0, 1, ty}; }
    static Mat23 Scale(float sx, float sy) { return {sx, 0, 0, 0, sy, 0}; }

    Mat23 Multiply(const Mat23& rhs) const {
        return {
            xx * rhs.xx + xy * rhs.yx,
            xx * rhs.xy + xy * rhs.yy,
            xx * rhs.dx + xy * rhs.dy + dx,
            yx * rhs.xx + yy * rhs.yx,
            yx * rhs.xy + yy * rhs.yy,
            yx * rhs.dx + yy * rhs.dy + dy
        };
    }

    void Apply(float x, float y, float& ox, float& oy) const {
        ox = xx * x + xy * y + dx;
        oy = yx * x + yy * y + dy;
    }

    bool Invert(Mat23& out) const {
        float det = xx * yy - xy * yx;
        if (std::fabs(det) < 1e-8f) return false;
        float invDet = 1.0f / det;
        out.xx =  yy * invDet;
        out.xy = -xy * invDet;
        out.yx = -yx * invDet;
        out.yy =  xx * invDet;
        out.dx = -(out.xx * dx + out.xy * dy);
        out.dy = -(out.yx * dx + out.yy * dy);
        return true;
    }
};

struct FloatSurface {
    int32_t width = 0;
    int32_t height = 0;
    int32_t originX = 0; // Left in pixel coordinates (x right)
    int32_t originY = 0; // Top in pixel coordinates (y UP! i.e. top bearing above baseline)
    std::vector<RGBAf> pixels;

    FloatSurface(int32_t w, int32_t h, int32_t ox, int32_t oy)
        : width(w), height(h), originX(ox), originY(oy)
        , pixels(static_cast<size_t>(std::max(0, w)) * static_cast<size_t>(std::max(0, h))) {}
};

inline float Fixed16ToFloat(FT_Fixed v) { return static_cast<float>(v) / 65536.0f; }
inline float F2Dot14ToFloat(FT_F2Dot14 v) { return static_cast<float>(v) / 16384.0f; }

inline uint16_t ReadBE16(const uint8_t* p) {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}
inline int16_t ReadBE16S(const uint8_t* p) {
    return static_cast<int16_t>(ReadBE16(p));
}
inline uint32_t ReadBE32(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8)  |
            static_cast<uint32_t>(p[3]);
}

inline RGBAf ResolvePaletteColor(const FT_Color* palette, uint32_t paletteCount,
                                 const FT_ColorIndex& ci, uint8_t fgR, uint8_t fgG, uint8_t fgB) {
    float r = 0, g = 0, b = 0, a = 1.0f;
    if (ci.palette_index == 0xFFFFu) {
        r = fgR / 255.0f;
        g = fgG / 255.0f;
        b = fgB / 255.0f;
        a = 1.0f;
    } else if (palette && ci.palette_index < paletteCount) {
        const FT_Color& c = palette[ci.palette_index];
        r = c.red / 255.0f;
        g = c.green / 255.0f;
        b = c.blue / 255.0f;
        a = c.alpha / 255.0f;
    } else {
        return {0, 0, 0, 0};
    }

    float multA = std::clamp(F2Dot14ToFloat(ci.alpha), 0.0f, 1.0f);
    a = std::clamp(a * multA, 0.0f, 1.0f);
    return { r * a, g * a, b * a, a }; // Premultiplied
}

// Separable CSS blend channel helper (unpremultiplied inputs)
inline float BlendChannel(float cb, float cs, FT_Composite_Mode mode) {
    switch (mode) {
        case FT_COLR_COMPOSITE_MULTIPLY:   return cb * cs;
        case FT_COLR_COMPOSITE_SCREEN:     return cb + cs - cb * cs;
        case FT_COLR_COMPOSITE_OVERLAY:    return (cb <= 0.5f) ? (2.0f * cb * cs) : (1.0f - 2.0f * (1.0f - cb) * (1.0f - cs));
        case FT_COLR_COMPOSITE_DARKEN:     return std::min(cb, cs);
        case FT_COLR_COMPOSITE_LIGHTEN:    return std::max(cb, cs);
        case FT_COLR_COMPOSITE_HARD_LIGHT: return (cs <= 0.5f) ? (2.0f * cb * cs) : (1.0f - 2.0f * (1.0f - cb) * (1.0f - cs));
        case FT_COLR_COMPOSITE_DIFFERENCE: return std::fabs(cb - cs);
        case FT_COLR_COMPOSITE_EXCLUSION:  return cb + cs - 2.0f * cb * cs;
        case FT_COLR_COMPOSITE_COLOR_DODGE:
            if (cb <= 0.0f) return 0.0f;
            if (cs >= 1.0f) return 1.0f;
            return std::min(1.0f, cb / (1.0f - cs));
        case FT_COLR_COMPOSITE_COLOR_BURN:
            if (cb >= 1.0f) return 1.0f;
            if (cs <= 0.0f) return 0.0f;
            return 1.0f - std::min(1.0f, (1.0f - cb) / cs);
        case FT_COLR_COMPOSITE_SOFT_LIGHT: {
            if (cs <= 0.5f) return cb - (1.0f - 2.0f * cs) * cb * (1.0f - cb);
            float d = (cb <= 0.25f) ? (((16.0f * cb - 12.0f) * cb + 4.0f) * cb) : std::sqrt(cb);
            return cb + (2.0f * cs - 1.0f) * (d - cb);
        }
        default:
            return cs;
    }
}

inline RGBAf CompositePixel(const RGBAf& dst, const RGBAf& src, FT_Composite_Mode mode) {
    switch (mode) {
        case FT_COLR_COMPOSITE_CLEAR: return {0, 0, 0, 0};
        case FT_COLR_COMPOSITE_SRC:   return src;
        case FT_COLR_COMPOSITE_DEST:  return dst;
        case FT_COLR_COMPOSITE_SRC_OVER: {
            float inv = 1.0f - src.a;
            return { src.r + dst.r * inv, src.g + dst.g * inv, src.b + dst.b * inv, src.a + dst.a * inv };
        }
        case FT_COLR_COMPOSITE_DEST_OVER: {
            float inv = 1.0f - dst.a;
            return { dst.r + src.r * inv, dst.g + src.g * inv, dst.b + src.b * inv, dst.a + src.a * inv };
        }
        case FT_COLR_COMPOSITE_SRC_IN:
            return { src.r * dst.a, src.g * dst.a, src.b * dst.a, src.a * dst.a };
        case FT_COLR_COMPOSITE_DEST_IN:
            return { dst.r * src.a, dst.g * src.a, dst.b * src.a, dst.a * src.a };
        case FT_COLR_COMPOSITE_SRC_OUT: {
            float inv = 1.0f - dst.a;
            return { src.r * inv, src.g * inv, src.b * inv, src.a * inv };
        }
        case FT_COLR_COMPOSITE_DEST_OUT: {
            float inv = 1.0f - src.a;
            return { dst.r * inv, dst.g * inv, dst.b * inv, dst.a * inv };
        }
        case FT_COLR_COMPOSITE_SRC_ATOP: {
            float invS = 1.0f - src.a;
            return { src.r * dst.a + dst.r * invS, src.g * dst.a + dst.g * invS, src.b * dst.a + dst.b * invS, dst.a };
        }
        case FT_COLR_COMPOSITE_DEST_ATOP: {
            float invD = 1.0f - dst.a;
            return { dst.r * src.a + src.r * invD, dst.g * src.a + src.g * invD, dst.b * src.a + src.b * invD, src.a };
        }
        case FT_COLR_COMPOSITE_XOR: {
            float invS = 1.0f - src.a;
            float invD = 1.0f - dst.a;
            return { src.r * invD + dst.r * invS, src.g * invD + dst.g * invS, src.b * invD + dst.b * invS, src.a * invD + dst.a * invS };
        }
        case FT_COLR_COMPOSITE_PLUS: {
            float outA = std::min(1.0f, src.a + dst.a);
            return { std::min(outA, src.r + dst.r), std::min(outA, src.g + dst.g), std::min(outA, src.b + dst.b), outA };
        }
        default: {
            // Separable CSS blend modes (MULTIPLY, SCREEN, OVERLAY, etc.)
            if (src.a <= 1e-6f) return dst;
            if (dst.a <= 1e-6f) return src;
            float sr = std::clamp(src.r / src.a, 0.0f, 1.0f);
            float sg = std::clamp(src.g / src.a, 0.0f, 1.0f);
            float sb = std::clamp(src.b / src.a, 0.0f, 1.0f);
            float dr = std::clamp(dst.r / dst.a, 0.0f, 1.0f);
            float dg = std::clamp(dst.g / dst.a, 0.0f, 1.0f);
            float db = std::clamp(dst.b / dst.a, 0.0f, 1.0f);

            float br = BlendChannel(dr, sr, mode);
            float bg = BlendChannel(dg, sg, mode);
            float bb = BlendChannel(db, sb, mode);

            float outA = std::clamp(src.a + dst.a - src.a * dst.a, 0.0f, 1.0f);
            float invS = 1.0f - src.a;
            float invD = 1.0f - dst.a;
            float sd = src.a * dst.a;

            return {
                std::clamp(src.r * invD + dst.r * invS + sd * br, 0.0f, outA),
                std::clamp(src.g * invD + dst.g * invS + sd * bg, 0.0f, outA),
                std::clamp(src.b * invD + dst.b * invS + sd * bb, 0.0f, outA),
                outA
            };
        }
    }
}

struct StopEntry {
    float offset;
    RGBAf color; // Premultiplied
};

inline float ApplyExtend(float t, FT_PaintExtend extend) {
    if (extend == FT_COLR_PAINT_EXTEND_REPEAT) {
        t = t - std::floor(t);
        return t;
    }
    if (extend == FT_COLR_PAINT_EXTEND_REFLECT) {
        t = std::fabs(t);
        float mod2 = std::fmod(t, 2.0f);
        return (mod2 <= 1.0f) ? mod2 : (2.0f - mod2);
    }
    return std::clamp(t, 0.0f, 1.0f);
}

inline RGBAf SampleColorLine(const std::vector<StopEntry>& stops, FT_PaintExtend extend, float t) {
    if (stops.empty()) return {0, 0, 0, 0};
    if (stops.size() == 1) return stops[0].color;

    float minOff = stops.front().offset;
    float maxOff = stops.back().offset;
    float span = maxOff - minOff;
    if (span <= 1e-6f) {
        return (t < minOff) ? stops.front().color : stops.back().color;
    }

    float normT = ApplyExtend((t - minOff) / span, extend);
    float mapped = minOff + normT * span;

    if (mapped <= stops.front().offset) return stops.front().color;
    if (mapped >= stops.back().offset)  return stops.back().color;

    for (size_t i = 0; i + 1 < stops.size(); ++i) {
        if (mapped >= stops[i].offset && mapped <= stops[i + 1].offset) {
            float seg = stops[i + 1].offset - stops[i].offset;
            float f = (seg > 1e-6f) ? ((mapped - stops[i].offset) / seg) : 0.0f;
            const auto& c0 = stops[i].color;
            const auto& c1 = stops[i + 1].color;
            return {
                c0.r + (c1.r - c0.r) * f,
                c0.g + (c1.g - c0.g) * f,
                c0.b + (c1.b - c0.b) * f,
                c0.a + (c1.a - c0.a) * f
            };
        }
    }
    return stops.back().color;
}

std::vector<StopEntry> ReadColorStops(FT_Face face, FT_ColorLine& cl,
                                      const FT_Color* palette, uint32_t paletteCount,
                                      uint8_t fgR, uint8_t fgG, uint8_t fgB) {
    std::vector<StopEntry> stops;
    FT_ColorStop stop{};
    while (FT_Get_Colorline_Stops(face, &stop, &cl.color_stop_iterator)) {
        StopEntry se{};
        se.offset = Fixed16ToFloat(stop.stop_offset);
        se.color  = ResolvePaletteColor(palette, paletteCount, stop.color, fgR, fgG, fgB);
        stops.push_back(se);
    }
    std::stable_sort(stops.begin(), stops.end(), [](const StopEntry& a, const StopEntry& b) {
        return a.offset < b.offset;
    });
    return stops;
}

// Rasterizes a glyph outline transformed by Mat23 into an 8-bit alpha mask matching FloatSurface coordinates.
bool RasterizeTransformedGlyphMask(
    FT_Library ftLib, FT_Face face, uint32_t glyphId,
    const Mat23& mat, const FloatSurface& surf,
    std::vector<uint8_t>& outMask)
{
    if (FT_Load_Glyph(face, glyphId, FT_LOAD_NO_SCALE | FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP) != 0) {
        return false;
    }
    if (face->glyph->format != FT_GLYPH_FORMAT_OUTLINE) {
        return false;
    }

    FT_Outline copy{};
    if (FT_Outline_New(ftLib, static_cast<FT_UInt>(face->glyph->outline.n_points),
                       face->glyph->outline.n_contours, &copy) != 0) {
        return false;
    }
    FT_Outline_Copy(&face->glyph->outline, &copy);

    // Transform each point from font units into 26.6 coordinates relative to FloatSurface bottom-left!
    // Surface pixel row 0 is y_up = originY; row (height - 1) is y_up = originY - height + 1.
    // FreeType FT_Outline_Get_Bitmap has y=0 at bottom row (row = height - 1), y=height at top row (row = 0).
    const float bottomY = static_cast<float>(surf.originY - surf.height);
    const float leftX   = static_cast<float>(surf.originX);

    for (int i = 0; i < copy.n_points; ++i) {
        float fx = static_cast<float>(copy.points[i].x);
        float fy = static_cast<float>(copy.points[i].y);
        float px = 0.0f, py = 0.0f;
        mat.Apply(fx, fy, px, py);
        copy.points[i].x = static_cast<FT_Pos>(std::lround((px - leftX) * 64.0f));
        copy.points[i].y = static_cast<FT_Pos>(std::lround((py - bottomY) * 64.0f));
    }

    outMask.assign(static_cast<size_t>(surf.width) * static_cast<size_t>(surf.height), 0);
    FT_Bitmap bmp{};
    bmp.rows       = static_cast<unsigned int>(surf.height);
    bmp.width      = static_cast<unsigned int>(surf.width);
    bmp.pitch      = surf.width;
    bmp.buffer     = outMask.data();
    bmp.pixel_mode = FT_PIXEL_MODE_GRAY;
    bmp.num_grays  = 256;

    FT_Error err = FT_Outline_Get_Bitmap(ftLib, &copy, &bmp);
    FT_Outline_Done(ftLib, &copy);
    return err == 0;
}

// ============================================================================
// COLRv1 Paint Tree Evaluator
// ============================================================================
struct ColrV1Context {
    FT_Library ftLib = nullptr;
    FT_Face    face = nullptr;
    const FT_Color* palette = nullptr;
    uint32_t paletteCount = 0;
    uint8_t fgR = 0, fgG = 0, fgB = 0;

    void FillWithPaint(FloatSurface& dst, const std::vector<uint8_t>* clipMask,
                       const FT_COLR_Paint& paint, const Mat23& mat, int depth)
    {
        if (depth > 32) return;

        switch (paint.format) {
            case FT_COLR_PAINTFORMAT_SOLID: {
                RGBAf col = ResolvePaletteColor(palette, paletteCount, paint.u.solid.color, fgR, fgG, fgB);
                if (col.a <= 0.0f) return;
                const size_t n = dst.pixels.size();
                for (size_t i = 0; i < n; ++i) {
                    float m = clipMask ? ((*clipMask)[i] / 255.0f) : 1.0f;
                    if (m <= 0.0f) continue;
                    RGBAf s{ col.r * m, col.g * m, col.b * m, col.a * m };
                    dst.pixels[i] = CompositePixel(dst.pixels[i], s, FT_COLR_COMPOSITE_SRC_OVER);
                }
                break;
            }
            case FT_COLR_PAINTFORMAT_LINEAR_GRADIENT: {
                FT_PaintLinearGradient lg = paint.u.linear_gradient;
                auto stops = ReadColorStops(face, lg.colorline, palette, paletteCount, fgR, fgG, fgB);
                if (stops.empty()) return;

                Mat23 invM{};
                if (!mat.Invert(invM)) return;

                float x0 = Fixed16ToFloat(lg.p0.x), y0 = Fixed16ToFloat(lg.p0.y);
                float x1 = Fixed16ToFloat(lg.p1.x), y1 = Fixed16ToFloat(lg.p1.y);
                float x2 = Fixed16ToFloat(lg.p2.x), y2 = Fixed16ToFloat(lg.p2.y);

                // Per OpenType COLRv1 spec: project p1 onto normal of (p2 - p0)
                float vx = x1 - x0, vy = y1 - y0;
                float r2x = x2 - x0, r2y = y2 - y0;
                float r2Len2 = r2x * r2x + r2y * r2y;
                if (r2Len2 > 1e-6f) {
                    // Remove component parallel to (p2 - p0)
                    float dot = (vx * r2x + vy * r2y) / r2Len2;
                    vx -= dot * r2x;
                    vy -= dot * r2y;
                }
                float vLen2 = vx * vx + vy * vy;
                if (vLen2 <= 1e-8f) return;

                for (int32_t row = 0; row < dst.height; ++row) {
                    float py = static_cast<float>(dst.originY - row) - 0.5f;
                    for (int32_t col = 0; col < dst.width; ++col) {
                        size_t idx = static_cast<size_t>(row) * static_cast<size_t>(dst.width) + static_cast<size_t>(col);
                        float m = clipMask ? ((*clipMask)[idx] / 255.0f) : 1.0f;
                        if (m <= 0.0f) continue;

                        float px = static_cast<float>(dst.originX + col) + 0.5f;
                        float lx = 0, ly = 0;
                        invM.Apply(px, py, lx, ly);

                        float t = ((lx - x0) * vx + (ly - y0) * vy) / vLen2;
                        RGBAf c = SampleColorLine(stops, lg.colorline.extend, t);
                        RGBAf s{ c.r * m, c.g * m, c.b * m, c.a * m };
                        dst.pixels[idx] = CompositePixel(dst.pixels[idx], s, FT_COLR_COMPOSITE_SRC_OVER);
                    }
                }
                break;
            }
            case FT_COLR_PAINTFORMAT_RADIAL_GRADIENT: {
                FT_PaintRadialGradient rg = paint.u.radial_gradient;
                auto stops = ReadColorStops(face, rg.colorline, palette, paletteCount, fgR, fgG, fgB);
                if (stops.empty()) return;

                Mat23 invM{};
                if (!mat.Invert(invM)) return;

                float x0 = Fixed16ToFloat(rg.c0.x), y0 = Fixed16ToFloat(rg.c0.y);
                float r0 = Fixed16ToFloat(rg.r0);
                float x1 = Fixed16ToFloat(rg.c1.x), y1 = Fixed16ToFloat(rg.c1.y);
                float r1 = Fixed16ToFloat(rg.r1);

                float cdx = x1 - x0;
                float cdy = y1 - y0;
                float dr  = r1 - r0;
                float A   = cdx * cdx + cdy * cdy - dr * dr;

                for (int32_t row = 0; row < dst.height; ++row) {
                    float py = static_cast<float>(dst.originY - row) - 0.5f;
                    for (int32_t col = 0; col < dst.width; ++col) {
                        size_t idx = static_cast<size_t>(row) * static_cast<size_t>(dst.width) + static_cast<size_t>(col);
                        float m = clipMask ? ((*clipMask)[idx] / 255.0f) : 1.0f;
                        if (m <= 0.0f) continue;

                        float px = static_cast<float>(dst.originX + col) + 0.5f;
                        float lx = 0, ly = 0;
                        invM.Apply(px, py, lx, ly);

                        float pdx = lx - x0;
                        float pdy = ly - y0;
                        float B = -2.0f * (pdx * cdx + pdy * cdy + r0 * dr);
                        float C = pdx * pdx + pdy * pdy - r0 * r0;

                        bool valid = false;
                        float t = 0.0f;

                        if (std::fabs(A) < 1e-6f) {
                            if (std::fabs(B) > 1e-6f) {
                                t = -C / B;
                                if (r0 + t * dr >= 0.0f) valid = true;
                            }
                        } else {
                            float disc = B * B - 4.0f * A * C;
                            if (disc >= 0.0f) {
                                float sq = std::sqrt(disc);
                                float t1 = (-B + sq) / (2.0f * A);
                                float t2 = (-B - sq) / (2.0f * A);
                                if (t1 < t2) std::swap(t1, t2);
                                if (r0 + t1 * dr >= 0.0f) {
                                    t = t1;
                                    valid = true;
                                } else if (r0 + t2 * dr >= 0.0f) {
                                    t = t2;
                                    valid = true;
                                }
                            }
                        }

                        if (!valid) continue;
                        RGBAf c = SampleColorLine(stops, rg.colorline.extend, t);
                        RGBAf s{ c.r * m, c.g * m, c.b * m, c.a * m };
                        dst.pixels[idx] = CompositePixel(dst.pixels[idx], s, FT_COLR_COMPOSITE_SRC_OVER);
                    }
                }
                break;
            }
            case FT_COLR_PAINTFORMAT_SWEEP_GRADIENT: {
                FT_PaintSweepGradient sg = paint.u.sweep_gradient;
                auto stops = ReadColorStops(face, sg.colorline, palette, paletteCount, fgR, fgG, fgB);
                if (stops.empty()) return;

                Mat23 invM{};
                if (!mat.Invert(invM)) return;

                float cx = Fixed16ToFloat(sg.center.x);
                float cy = Fixed16ToFloat(sg.center.y);
                float startDeg = Fixed16ToFloat(sg.start_angle) * 180.0f;
                float endDeg   = Fixed16ToFloat(sg.end_angle) * 180.0f;
                float spanDeg  = endDeg - startDeg;
                if (std::fabs(spanDeg) < 1e-4f) return;

                for (int32_t row = 0; row < dst.height; ++row) {
                    float py = static_cast<float>(dst.originY - row) - 0.5f;
                    for (int32_t col = 0; col < dst.width; ++col) {
                        size_t idx = static_cast<size_t>(row) * static_cast<size_t>(dst.width) + static_cast<size_t>(col);
                        float m = clipMask ? ((*clipMask)[idx] / 255.0f) : 1.0f;
                        if (m <= 0.0f) continue;

                        float px = static_cast<float>(dst.originX + col) + 0.5f;
                        float lx = 0, ly = 0;
                        invM.Apply(px, py, lx, ly);

                        float deg = std::atan2(ly - cy, lx - cx) * (180.0f / kPi);
                        if (deg < 0.0f) deg += 360.0f;
                        float t = (deg - startDeg) / spanDeg;

                        RGBAf c = SampleColorLine(stops, sg.colorline.extend, t);
                        RGBAf s{ c.r * m, c.g * m, c.b * m, c.a * m };
                        dst.pixels[idx] = CompositePixel(dst.pixels[idx], s, FT_COLR_COMPOSITE_SRC_OVER);
                    }
                }
                break;
            }
            case FT_COLR_PAINTFORMAT_GLYPH: {
                std::vector<uint8_t> mask;
                if (!RasterizeTransformedGlyphMask(ftLib, face, paint.u.glyph.glyphID, mat, dst, mask)) {
                    return;
                }
                if (clipMask) {
                    for (size_t i = 0; i < mask.size(); ++i) {
                        mask[i] = static_cast<uint8_t>((static_cast<uint32_t>(mask[i]) * (*clipMask)[i] + 127u) / 255u);
                    }
                }
                FT_COLR_Paint child{};
                if (FT_Get_Paint(face, paint.u.glyph.paint, &child)) {
                    FillWithPaint(dst, &mask, child, mat, depth + 1);
                }
                break;
            }
            case FT_COLR_PAINTFORMAT_COLR_LAYERS: {
                FT_LayerIterator iter = paint.u.colr_layers.layer_iterator;
                FT_OpaquePaint layerOpaque{};
                while (FT_Get_Paint_Layers(face, &iter, &layerOpaque)) {
                    FT_COLR_Paint layerPaint{};
                    if (FT_Get_Paint(face, layerOpaque, &layerPaint)) {
                        FillWithPaint(dst, clipMask, layerPaint, mat, depth + 1);
                    }
                }
                break;
            }
            case FT_COLR_PAINTFORMAT_COLR_GLYPH: {
                FT_OpaquePaint subRoot{};
                if (FT_Get_Color_Glyph_Paint(face, paint.u.colr_glyph.glyphID, FT_COLOR_NO_ROOT_TRANSFORM, &subRoot)) {
                    FT_COLR_Paint subPaint{};
                    if (FT_Get_Paint(face, subRoot, &subPaint)) {
                        FillWithPaint(dst, clipMask, subPaint, mat, depth + 1);
                    }
                }
                break;
            }
            case FT_COLR_PAINTFORMAT_TRANSFORM: {
                const auto& a = paint.u.transform.affine;
                Mat23 t{ Fixed16ToFloat(a.xx), Fixed16ToFloat(a.xy), Fixed16ToFloat(a.dx),
                         Fixed16ToFloat(a.yx), Fixed16ToFloat(a.yy), Fixed16ToFloat(a.dy) };
                FT_COLR_Paint child{};
                if (FT_Get_Paint(face, paint.u.transform.paint, &child)) {
                    FillWithPaint(dst, clipMask, child, mat.Multiply(t), depth + 1);
                }
                break;
            }
            case FT_COLR_PAINTFORMAT_TRANSLATE: {
                Mat23 t = Mat23::Translate(Fixed16ToFloat(paint.u.translate.dx), Fixed16ToFloat(paint.u.translate.dy));
                FT_COLR_Paint child{};
                if (FT_Get_Paint(face, paint.u.translate.paint, &child)) {
                    FillWithPaint(dst, clipMask, child, mat.Multiply(t), depth + 1);
                }
                break;
            }
            case FT_COLR_PAINTFORMAT_SCALE: {
                float cx = Fixed16ToFloat(paint.u.scale.center_x);
                float cy = Fixed16ToFloat(paint.u.scale.center_y);
                float sx = Fixed16ToFloat(paint.u.scale.scale_x);
                float sy = Fixed16ToFloat(paint.u.scale.scale_y);
                Mat23 t = Mat23::Translate(cx, cy).Multiply(Mat23::Scale(sx, sy)).Multiply(Mat23::Translate(-cx, -cy));
                FT_COLR_Paint child{};
                if (FT_Get_Paint(face, paint.u.scale.paint, &child)) {
                    FillWithPaint(dst, clipMask, child, mat.Multiply(t), depth + 1);
                }
                break;
            }
            case FT_COLR_PAINTFORMAT_ROTATE: {
                float cx = Fixed16ToFloat(paint.u.rotate.center_x);
                float cy = Fixed16ToFloat(paint.u.rotate.center_y);
                float rad = Fixed16ToFloat(paint.u.rotate.angle) * kPi;
                float c = std::cos(rad), s = std::sin(rad);
                Mat23 rot{ c, -s, 0, s, c, 0 };
                Mat23 t = Mat23::Translate(cx, cy).Multiply(rot).Multiply(Mat23::Translate(-cx, -cy));
                FT_COLR_Paint child{};
                if (FT_Get_Paint(face, paint.u.rotate.paint, &child)) {
                    FillWithPaint(dst, clipMask, child, mat.Multiply(t), depth + 1);
                }
                break;
            }
            case FT_COLR_PAINTFORMAT_SKEW: {
                float cx = Fixed16ToFloat(paint.u.skew.center_x);
                float cy = Fixed16ToFloat(paint.u.skew.center_y);
                float ax = Fixed16ToFloat(paint.u.skew.x_skew_angle) * kPi;
                float ay = Fixed16ToFloat(paint.u.skew.y_skew_angle) * kPi;
                Mat23 sk{ 1.0f, -std::tan(ax), 0, std::tan(ay), 1.0f, 0 };
                Mat23 t = Mat23::Translate(cx, cy).Multiply(sk).Multiply(Mat23::Translate(-cx, -cy));
                FT_COLR_Paint child{};
                if (FT_Get_Paint(face, paint.u.skew.paint, &child)) {
                    FillWithPaint(dst, clipMask, child, mat.Multiply(t), depth + 1);
                }
                break;
            }
            case FT_COLR_PAINTFORMAT_COMPOSITE: {
                FloatSurface backdrop(dst.width, dst.height, dst.originX, dst.originY);
                FloatSurface source(dst.width, dst.height, dst.originX, dst.originY);

                FT_COLR_Paint bgPaint{}, srcPaint{};
                if (FT_Get_Paint(face, paint.u.composite.backdrop_paint, &bgPaint)) {
                    FillWithPaint(backdrop, nullptr, bgPaint, mat, depth + 1);
                }
                if (FT_Get_Paint(face, paint.u.composite.source_paint, &srcPaint)) {
                    FillWithPaint(source, nullptr, srcPaint, mat, depth + 1);
                }

                const size_t n = dst.pixels.size();
                for (size_t i = 0; i < n; ++i) {
                    RGBAf comp = CompositePixel(backdrop.pixels[i], source.pixels[i], paint.u.composite.composite_mode);
                    float m = clipMask ? ((*clipMask)[i] / 255.0f) : 1.0f;
                    if (m <= 0.0f) continue;
                    RGBAf s{ comp.r * m, comp.g * m, comp.b * m, comp.a * m };
                    dst.pixels[i] = CompositePixel(dst.pixels[i], s, FT_COLR_COMPOSITE_SRC_OVER);
                }
                break;
            }
            default:
                break;
        }
    }
};

std::shared_ptr<CachedGlyph> FloatSurfaceToCachedGlyph(const FloatSurface& surf, int32_t advanceX26_6) {
    // Tight-crop transparent borders to save cache memory and keep exact bearingX/bearingY
    int32_t minX = surf.width, minY = surf.height, maxX = -1, maxY = -1;
    for (int32_t y = 0; y < surf.height; ++y) {
        for (int32_t x = 0; x < surf.width; ++x) {
            const auto& px = surf.pixels[static_cast<size_t>(y) * surf.width + x];
            if (px.a > (0.5f / 255.0f)) {
                minX = std::min(minX, x);
                minY = std::min(minY, y);
                maxX = std::max(maxX, x);
                maxY = std::max(maxY, y);
            }
        }
    }

    auto glyph = std::make_shared<CachedGlyph>();
    glyph->isColorBgra  = true;
    glyph->isLcd        = false;
    glyph->advanceX26_6 = advanceX26_6;

    if (maxX < minX || maxY < minY) {
        return glyph;
    }

    glyph->width    = maxX - minX + 1;
    glyph->height   = maxY - minY + 1;
    glyph->pitch    = glyph->width * 4;
    glyph->bearingX = surf.originX + minX;
    glyph->bearingY = surf.originY - minY;
    glyph->pixels.resize(static_cast<size_t>(glyph->pitch) * static_cast<size_t>(glyph->height));

    for (int32_t y = 0; y < glyph->height; ++y) {
        uint8_t* dstRow = glyph->pixels.data() + static_cast<size_t>(y) * glyph->pitch;
        for (int32_t x = 0; x < glyph->width; ++x) {
            const auto& p = surf.pixels[static_cast<size_t>(minY + y) * surf.width + (minX + x)];
            long aL = std::clamp(std::lround(p.a * 255.0f), 0L, 255L);
            // Strictly enforce premultiplied alpha invariant (B,G,R <= A) so UpdateLayeredWindow never shows bright stray pixels
            dstRow[x * 4 + 0] = static_cast<uint8_t>(std::clamp(std::lround(p.b * 255.0f), 0L, aL));
            dstRow[x * 4 + 1] = static_cast<uint8_t>(std::clamp(std::lround(p.g * 255.0f), 0L, aL));
            dstRow[x * 4 + 2] = static_cast<uint8_t>(std::clamp(std::lround(p.r * 255.0f), 0L, aL));
            dstRow[x * 4 + 3] = static_cast<uint8_t>(aL);
        }
    }
    return glyph;
}

std::shared_ptr<CachedGlyph> RenderColrV1Glyph(
    FT_Library ftLib, FT_Face face, uint32_t glyphIndex,
    float ppemX, float ppemY, uint8_t fgR, uint8_t fgG, uint8_t fgB)
{
    FT_OpaquePaint rootOpaque{};
    if (!FT_Get_Color_Glyph_Paint(face, glyphIndex, FT_COLOR_NO_ROOT_TRANSFORM, &rootOpaque)) {
        return nullptr;
    }

    FT_Palette_Data palData{};
    FT_Color* palette = nullptr;
    if (FT_Palette_Data_Get(face, &palData) != 0 || FT_Palette_Select(face, 0, &palette) != 0) {
        return nullptr;
    }

    FT_COLR_Paint rootPaint{};
    if (!FT_Get_Paint(face, rootOpaque, &rootPaint)) {
        return nullptr;
    }

    if (face->units_per_EM == 0) return nullptr;
    const float scaleX = ppemX / static_cast<float>(face->units_per_EM);
    const float scaleY = ppemY / static_cast<float>(face->units_per_EM);

    // Get unhinted advance width
    int32_t advanceX26_6 = static_cast<int32_t>(std::lround(ppemX * 64.0f));
    if (FT_Load_Glyph(face, glyphIndex, FT_LOAD_NO_SCALE | FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP) == 0) {
        advanceX26_6 = static_cast<int32_t>(std::lround(static_cast<float>(face->glyph->metrics.horiAdvance) * scaleX * 64.0f));
    }

    // Determine canvas bounding box using COLRv1 ClipBox if available, else generous EM box
    int32_t boxLeft = -static_cast<int32_t>(std::ceil(ppemX * 0.25f)) - 2;
    int32_t boxRight = static_cast<int32_t>(std::ceil(ppemX * 1.45f)) + 2;
    int32_t boxTop = static_cast<int32_t>(std::ceil(static_cast<float>(face->ascender) * scaleY)) + static_cast<int32_t>(std::ceil(ppemY * 0.2f)) + 2;
    int32_t boxBottom = static_cast<int32_t>(std::floor(static_cast<float>(face->descender) * scaleY)) - static_cast<int32_t>(std::ceil(ppemY * 0.2f)) - 2;

    FT_ClipBox clipBox{};
    bool hasClipBox = false;
    float clipMinX = 0, clipMaxX = 0, clipMinY = 0, clipMaxY = 0;
    if (FT_Get_Color_Glyph_ClipBox(face, glyphIndex, &clipBox)) {
        // ClipBox corners are in 26.6 pixel coords when FT_Set_Char_Size was called!
        auto ptX = [](const FT_Vector& v) { return static_cast<float>(v.x) / 64.0f; };
        auto ptY = [](const FT_Vector& v) { return static_cast<float>(v.y) / 64.0f; };
        float minCx = std::min({ ptX(clipBox.bottom_left), ptX(clipBox.top_left), ptX(clipBox.top_right), ptX(clipBox.bottom_right) });
        float maxCx = std::max({ ptX(clipBox.bottom_left), ptX(clipBox.top_left), ptX(clipBox.top_right), ptX(clipBox.bottom_right) });
        float minCy = std::min({ ptY(clipBox.bottom_left), ptY(clipBox.top_left), ptY(clipBox.top_right), ptY(clipBox.bottom_right) });
        float maxCy = std::max({ ptY(clipBox.bottom_left), ptY(clipBox.top_left), ptY(clipBox.top_right), ptY(clipBox.bottom_right) });
        if (maxCx > minCx && maxCy > minCy) {
            hasClipBox = true;
            clipMinX = minCx; clipMaxX = maxCx; clipMinY = minCy; clipMaxY = maxCy;
            boxLeft   = static_cast<int32_t>(std::floor(minCx)) - 1;
            boxRight  = static_cast<int32_t>(std::ceil(maxCx)) + 1;
            boxBottom = static_cast<int32_t>(std::floor(minCy)) - 1;
            boxTop    = static_cast<int32_t>(std::ceil(maxCy)) + 1;
        }
    }

    int32_t canvasW = std::clamp(boxRight - boxLeft, 1, 512);
    int32_t canvasH = std::clamp(boxTop - boxBottom, 1, 512);

    FloatSurface surf(canvasW, canvasH, boxLeft, boxTop);
    ColrV1Context ctx{};
    ctx.ftLib        = ftLib;
    ctx.face         = face;
    ctx.palette      = palette;
    ctx.paletteCount = palData.num_palette_entries;
    ctx.fgR          = fgR;
    ctx.fgG          = fgG;
    ctx.fgB          = fgB;

    Mat23 rootMat = Mat23::Scale(scaleX, scaleY);
    ctx.FillWithPaint(surf, nullptr, rootPaint, rootMat, 0);

    // Strictly clip any out-of-bounds pixels outside the OpenType COLRv1 ClipBox
    if (hasClipBox) {
        for (int32_t row = 0; row < surf.height; ++row) {
            float py = static_cast<float>(surf.originY - row) - 0.5f;
            for (int32_t col = 0; col < surf.width; ++col) {
                float px = static_cast<float>(surf.originX + col) + 0.5f;
                if (px < clipMinX - 0.5f || px > clipMaxX + 0.5f || py < clipMinY - 0.5f || py > clipMaxY + 0.5f) {
                    surf.pixels[static_cast<size_t>(row) * static_cast<size_t>(surf.width) + static_cast<size_t>(col)] = {0, 0, 0, 0};
                }
            }
        }
    }

    return FloatSurfaceToCachedGlyph(surf, advanceX26_6);
}

// ============================================================================
// COLRv0 Solid Layer Renderer
// ============================================================================
std::shared_ptr<CachedGlyph> RenderColrV0Glyph(
    FT_Face face, uint32_t glyphIndex,
    float ppemX, float ppemY, uint8_t fgR, uint8_t fgG, uint8_t fgB)
{
    FT_LayerIterator iter{};
    iter.p = nullptr;
    FT_UInt layerGlyph = 0;
    FT_UInt colorIndex = 0;
    if (!FT_Get_Color_Glyph_Layer(face, glyphIndex, &layerGlyph, &colorIndex, &iter)) {
        return nullptr;
    }

    FT_Palette_Data palData{};
    FT_Color* palette = nullptr;
    if (FT_Palette_Data_Get(face, &palData) != 0 || FT_Palette_Select(face, 0, &palette) != 0) {
        return nullptr;
    }

    struct LayerBmp {
        int32_t left, top, w, h, pitch;
        RGBAf color;
        std::vector<uint8_t> alpha;
    };
    std::vector<LayerBmp> layers;

    int32_t minX = INT32_MAX, maxX = INT32_MIN;
    int32_t minY = INT32_MAX, maxY = INT32_MIN; // y-down relative to baseline (-top .. -top + h)

    iter.p = nullptr;
    while (FT_Get_Color_Glyph_Layer(face, glyphIndex, &layerGlyph, &colorIndex, &iter)) {
        if (FT_Load_Glyph(face, layerGlyph, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP | FT_LOAD_NO_AUTOHINT) != 0) {
            continue;
        }
        if (FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL) != 0) {
            continue;
        }
        const FT_Bitmap& b = face->glyph->bitmap;
        if (b.width == 0 || b.rows == 0 || !b.buffer) continue;

        FT_ColorIndex ci{};
        ci.palette_index = static_cast<FT_UInt16>(colorIndex);
        ci.alpha         = 16384; // 1.0 in F2Dot14
        RGBAf col = ResolvePaletteColor(palette, palData.num_palette_entries, ci, fgR, fgG, fgB);

        LayerBmp lb{};
        lb.left  = face->glyph->bitmap_left;
        lb.top   = face->glyph->bitmap_top;
        lb.w     = static_cast<int32_t>(b.width);
        lb.h     = static_cast<int32_t>(b.rows);
        lb.pitch = lb.w;
        lb.color = col;
        lb.alpha.resize(static_cast<size_t>(lb.w) * lb.h);
        for (int32_t r = 0; r < lb.h; ++r) {
            const uint8_t* srcRow = (b.pitch >= 0) ? (b.buffer + r * b.pitch) : (b.buffer + (lb.h - 1 - r) * (-b.pitch));
            std::memcpy(lb.alpha.data() + static_cast<size_t>(r) * lb.w, srcRow, lb.w);
        }

        minX = std::min(minX, lb.left);
        maxX = std::max(maxX, lb.left + lb.w);
        minY = std::min(minY, -lb.top);
        maxY = std::max(maxY, -lb.top + lb.h);
        layers.push_back(std::move(lb));
    }

    int32_t advanceX26_6 = static_cast<int32_t>(std::lround(ppemX * 64.0f));
    if (FT_Load_Glyph(face, glyphIndex, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP) == 0) {
        advanceX26_6 = static_cast<int32_t>(face->glyph->advance.x);
    }

    if (layers.empty() || maxX <= minX || maxY <= minY) {
        return nullptr;
    }

    FloatSurface surf(maxX - minX, maxY - minY, minX, -minY);
    for (const auto& lb : layers) {
        int32_t ox = lb.left - minX;
        int32_t oy = (-lb.top) - minY;
        for (int32_t r = 0; r < lb.h; ++r) {
            for (int32_t c = 0; c < lb.w; ++c) {
                uint8_t a = lb.alpha[static_cast<size_t>(r) * lb.w + c];
                if (a == 0) continue;
                float af = a / 255.0f;
                RGBAf s{ lb.color.r * af, lb.color.g * af, lb.color.b * af, lb.color.a * af };
                size_t idx = static_cast<size_t>(oy + r) * surf.width + (ox + c);
                surf.pixels[idx] = CompositePixel(surf.pixels[idx], s, FT_COLR_COMPOSITE_SRC_OVER);
            }
        }
    }

    return FloatSurfaceToCachedGlyph(surf, advanceX26_6);
}

// ============================================================================
// Mitchell-Netravali Bicubic Resampling Kernel (B=1/3, C=1/3 — macOS quality)
// ============================================================================
inline float MitchellWeight(float x) {
    x = std::fabs(x);
    constexpr float B = 1.0f / 3.0f;
    constexpr float C = 1.0f / 3.0f;
    if (x < 1.0f) {
        return ((12.0f - 9.0f * B - 6.0f * C) * x * x * x +
                (-18.0f + 12.0f * B + 6.0f * C) * x * x +
                (6.0f - 2.0f * B)) / 6.0f;
    }
    if (x < 2.0f) {
        return ((-B - 6.0f * C) * x * x * x +
                (6.0f * B + 30.0f * C) * x * x +
                (-12.0f * B - 48.0f * C) * x +
                (8.0f * B + 24.0f * C)) / 6.0f;
    }
    return 0.0f;
}

// ============================================================================
// Apple Color Emoji 'sbix' Table Parser (PNG strikes via dynamic WIC)
// ============================================================================
std::shared_ptr<CachedGlyph> RenderSbixGlyph(
    FT_Face face, uint32_t glyphIndex, float ppemX, float ppemY)
{
    FT_ULong sbixLen = 0;
    if (FT_Load_Sfnt_Table(face, FT_MAKE_TAG('s', 'b', 'i', 'x'), 0, nullptr, &sbixLen) != 0 || sbixLen < 12) {
        return nullptr;
    }

    std::vector<uint8_t> sbix(sbixLen);
    if (FT_Load_Sfnt_Table(face, FT_MAKE_TAG('s', 'b', 'i', 'x'), 0, sbix.data(), &sbixLen) != 0) {
        return nullptr;
    }

    uint32_t numStrikes = ReadBE32(sbix.data() + 4);
    if (numStrikes == 0 || 8ULL + numStrikes * 4ULL > sbixLen) return nullptr;

    float targetPpem = std::max(ppemX, ppemY);
    uint32_t chosenStrikeOff = 0;
    uint16_t chosenPpem = 0;
    uint16_t largestPpem = 0;
    uint32_t largestOff = 0;

    // Select smallest strike >= targetPpem (exact macOS CoreGraphics strike selection!)
    for (uint32_t i = 0; i < numStrikes; ++i) {
        uint32_t off = ReadBE32(sbix.data() + 8 + i * 4);
        if (off + 4 > sbixLen) continue;
        uint16_t sPpem = ReadBE16(sbix.data() + off);
        if (sPpem > largestPpem) {
            largestPpem = sPpem;
            largestOff = off;
        }
        if (static_cast<float>(sPpem) >= targetPpem && (chosenPpem == 0 || sPpem < chosenPpem)) {
            chosenPpem = sPpem;
            chosenStrikeOff = off;
        }
    }

    if (chosenPpem == 0) {
        chosenPpem = largestPpem;
        chosenStrikeOff = largestOff;
    }
    if (chosenPpem == 0 || chosenStrikeOff == 0) return nullptr;

    // Resolve 'dupe' indirection up to 4 hops
    uint32_t curGlyph = glyphIndex;
    uint32_t dataStart = 0, dataEnd = 0;
    int16_t originOffX = 0, originOffY = 0;

    for (int hop = 0; hop < 4; ++hop) {
        if (curGlyph >= static_cast<uint32_t>(face->num_glyphs)) return nullptr;
        size_t offEntryPos = static_cast<size_t>(chosenStrikeOff) + 4u + static_cast<size_t>(curGlyph) * 4u;
        if (offEntryPos + 8 > sbixLen) return nullptr;

        uint32_t gOff0 = ReadBE32(sbix.data() + offEntryPos);
        uint32_t gOff1 = ReadBE32(sbix.data() + offEntryPos + 4);
        if (gOff1 <= gOff0 || gOff1 - gOff0 < 8) return nullptr;

        size_t recPos = static_cast<size_t>(chosenStrikeOff) + gOff0;
        size_t recEnd = static_cast<size_t>(chosenStrikeOff) + gOff1;
        if (recEnd > sbixLen) return nullptr;

        originOffX = ReadBE16S(sbix.data() + recPos);
        originOffY = ReadBE16S(sbix.data() + recPos + 2);
        const char* tag = reinterpret_cast<const char*>(sbix.data() + recPos + 4);

        if (std::memcmp(tag, "dupe", 4) == 0 && (recEnd - recPos) >= 10) {
            curGlyph = ReadBE16(sbix.data() + recPos + 8);
            continue;
        }
        if (std::memcmp(tag, "png ", 4) == 0) {
            dataStart = static_cast<uint32_t>(recPos + 8);
            dataEnd   = static_cast<uint32_t>(recEnd);
            break;
        }
        return nullptr;
    }

    if (dataEnd <= dataStart) return nullptr;

    int32_t srcW = 0, srcH = 0;
    std::vector<uint8_t> srcPbgra;
    if (!DecodePngBytesToPBGRA(sbix.data() + dataStart, dataEnd - dataStart, srcW, srcH, srcPbgra)) {
        return nullptr;
    }
    if (srcW <= 0 || srcH <= 0) return nullptr;

    const float scaleX = ppemX / static_cast<float>(chosenPpem);
    const float scaleY = ppemY / static_cast<float>(chosenPpem);
    int32_t dstW = std::clamp(static_cast<int32_t>(std::lround(srcW * scaleX)), 1, 512);
    int32_t dstH = std::clamp(static_cast<int32_t>(std::lround(srcH * scaleY)), 1, 512);

    auto glyph = std::make_shared<CachedGlyph>();
    glyph->isColorBgra = true;
    glyph->isLcd       = false;
    glyph->width       = dstW;
    glyph->height      = dstH;
    glyph->pitch       = dstW * 4;
    glyph->pixels.resize(static_cast<size_t>(glyph->pitch) * static_cast<size_t>(glyph->height));

    if (dstW == srcW && dstH == srcH) {
        glyph->pixels = std::move(srcPbgra);
    } else {
        ResamplePremultipliedBGRABicubic(srcPbgra.data(), srcW, srcH, glyph->pixels.data(), dstW, dstH);
    }

    // Compute macOS sbix baseline alignment
    float ascRatio = (face->units_per_EM > 0) ? (static_cast<float>(face->ascender) / static_cast<float>(face->units_per_EM)) : 0.85f;
    glyph->bearingX = static_cast<int32_t>(std::lround(originOffX * scaleX));
    glyph->bearingY = static_cast<int32_t>(std::lround(dstH + originOffY * scaleY - ppemY * (1.0f - ascRatio)));

    int32_t adv26_6 = static_cast<int32_t>(std::lround(ppemX * 1.15f * 64.0f));
    if (FT_Load_Glyph(face, glyphIndex, FT_LOAD_NO_SCALE | FT_LOAD_NO_HINTING) == 0 && face->units_per_EM > 0) {
        adv26_6 = static_cast<int32_t>(std::lround(
            (static_cast<float>(face->glyph->metrics.horiAdvance) / static_cast<float>(face->units_per_EM)) * ppemX * 64.0f));
    }
    glyph->advanceX26_6 = adv26_6;
    return glyph;
}

// ============================================================================
// CBDT/CBLC / Native FT_PIXEL_MODE_BGRA Fallback Renderer
// ============================================================================
std::shared_ptr<CachedGlyph> RenderFtBgraStrikeGlyph(
    FT_Face face, uint32_t glyphIndex, float ppemX, float ppemY)
{
    if (face->num_fixed_sizes <= 0 || !face->available_sizes) return nullptr;

    float targetPpem = std::max(ppemX, ppemY);
    int bestIdx = 0;
    float bestDiff = 1e9f;
    for (int i = 0; i < face->num_fixed_sizes; ++i) {
        float s = static_cast<float>(face->available_sizes[i].y_ppem) / 64.0f;
        float diff = (s >= targetPpem) ? (s - targetPpem) : ((targetPpem - s) * 4.0f);
        if (diff < bestDiff) {
            bestDiff = diff;
            bestIdx = i;
        }
    }

    if (FT_Select_Size(face, bestIdx) != 0) return nullptr;
    if (FT_Load_Glyph(face, glyphIndex, FT_LOAD_COLOR) != 0) return nullptr;
    if (FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL) != 0) return nullptr;

    const FT_Bitmap& b = face->glyph->bitmap;
    if (b.pixel_mode != FT_PIXEL_MODE_BGRA || b.width == 0 || b.rows == 0 || !b.buffer) {
        return nullptr;
    }

    float strikePpem = std::max(1.0f, static_cast<float>(face->available_sizes[bestIdx].y_ppem) / 64.0f);
    float scaleX = ppemX / strikePpem;
    float scaleY = ppemY / strikePpem;

    int32_t srcW = static_cast<int32_t>(b.width);
    int32_t srcH = static_cast<int32_t>(b.rows);
    std::vector<uint8_t> srcTight(static_cast<size_t>(srcW) * srcH * 4);
    for (int32_t r = 0; r < srcH; ++r) {
        const uint8_t* srcRow = (b.pitch >= 0) ? (b.buffer + r * b.pitch) : (b.buffer + (srcH - 1 - r) * (-b.pitch));
        std::memcpy(srcTight.data() + static_cast<size_t>(r) * srcW * 4, srcRow, static_cast<size_t>(srcW) * 4);
    }

    int32_t dstW = std::clamp(static_cast<int32_t>(std::lround(srcW * scaleX)), 1, 512);
    int32_t dstH = std::clamp(static_cast<int32_t>(std::lround(srcH * scaleY)), 1, 512);

    auto glyph = std::make_shared<CachedGlyph>();
    glyph->isColorBgra  = true;
    glyph->isLcd        = false;
    glyph->width        = dstW;
    glyph->height       = dstH;
    glyph->pitch        = dstW * 4;
    glyph->bearingX     = static_cast<int32_t>(std::lround(face->glyph->bitmap_left * scaleX));
    glyph->bearingY     = static_cast<int32_t>(std::lround(face->glyph->bitmap_top * scaleY));
    glyph->advanceX26_6 = static_cast<int32_t>(std::lround(face->glyph->advance.x * scaleX));
    glyph->pixels.resize(static_cast<size_t>(glyph->pitch) * static_cast<size_t>(glyph->height));

    if (dstW == srcW && dstH == srcH) {
        glyph->pixels = std::move(srcTight);
    } else {
        ResamplePremultipliedBGRABicubic(srcTight.data(), srcW, srcH, glyph->pixels.data(), dstW, dstH);
    }
    return glyph;
}

} // namespace

// ============================================================================
// Public API Implementations
// ============================================================================
bool IsIgnorableNonSpacingCodepoint(uint32_t cp) noexcept {
    if (cp < 0x20u && cp != '\t') return true;          // Non-printable ASCII controls
    if (cp >= 0x200Bu && cp <= 0x200Fu) return true;    // ZWSP, ZWNJ, ZWJ, LRM, RLM (common in Explorer/Notepad titles!)
    if (cp >= 0x202Au && cp <= 0x202Eu) return true;    // BiDi embedding/override controls
    if (cp >= 0x2060u && cp <= 0x206Fu) return true;    // Word Joiner, BiDi isolates, invisible math operators
    if (cp == 0x20E3u) return true;                     // Combining Enclosing Keycap (avoids stray □ box on 1️⃣)
    if (cp >= 0xFE00u && cp <= 0xFE0Fu) return true;    // Variation Selectors (including U+FE0E / U+FE0F)
    if (cp == 0xFEFFu || cp == 0x00ADu) return true;    // BOM / Soft Hyphen
    if (cp >= 0x1F3FBu && cp <= 0x1F3FFu) return true;  // Fitzpatrick skin-tone modifiers (avoids stray brown square block!)
    if (cp >= 0xE0020u && cp <= 0xE007Fu) return true;  // Emoji Tag characters (subdivision flags)
    return false;
}

bool IsEmojiCodepoint(uint32_t cp) noexcept {
    if (cp >= 0x1F3FBu && cp <= 0x1F3FFu) return false; // Never treat standalone skin-tone modifier as standalone square emoji
    if (cp >= 0x1F000 && cp <= 0x1FAFF) return true; // Mahjong, Domino, Playing Cards, Pictographs, Emoticons, Transport, Alchemical, Geometric, Supplemental, Chess, Extended-A
    if (cp >= 0x2600  && cp <= 0x27BF)  return true; // Miscellaneous Symbols & Dingbats (☀❤✨✅⚡ etc.)
    if (cp >= 0x25FD  && cp <= 0x25FE)  return true; // UTS #51 default-emoji medium small squares (◽◾)
    if (cp >= 0x2300  && cp <= 0x23FF)  return true; // Misc Technical (⌚⌛⏩⏳)
    if (cp >= 0x2B00  && cp <= 0x2BFF)  return true; // Misc Symbols & Arrows (⭐⭕)
    if (cp == 0x203C  || cp == 0x2049 || cp == 0x2122 || cp == 0x2139 ||
        cp == 0x3030  || cp == 0x303D || cp == 0x3297 || cp == 0x3299) {
        return true;
    }
    return false;
}

namespace {

inline uint32_t DecodeUtf16AtEmoji(const wchar_t* text, size_t len, size_t pos, size_t& outUnits) noexcept {
    if (!text || pos >= len) {
        outUnits = 0;
        return 0;
    }
    uint32_t cp = static_cast<uint32_t>(text[pos]);
    outUnits = 1;
    if (cp >= 0xD800u && cp <= 0xDBFFu && (pos + 1u) < len) {
        uint32_t lo = static_cast<uint32_t>(text[pos + 1u]);
        if (lo >= 0xDC00u && lo <= 0xDFFFu) {
            cp = 0x10000u + (((cp - 0xD800u) << 10) | (lo - 0xDC00u));
            outUnits = 2;
        }
    }
    return cp;
}

inline bool IsEmojiSkinToneModifier(uint32_t cp) noexcept {
    return cp >= 0x1F3FBu && cp <= 0x1F3FFu;
}

inline bool IsEmojiKeycapBase(uint32_t cp) noexcept {
    return (cp >= L'0' && cp <= L'9') || cp == L'#' || cp == L'*';
}

inline bool IsEmojiRegionalIndicator(uint32_t cp) noexcept {
    return cp >= 0x1F1E6u && cp <= 0x1F1FFu;
}

inline bool IsEmojiTagChar(uint32_t cp) noexcept {
    return cp >= 0xE0020u && cp <= 0xE007Eu;
}

inline bool IsEmojiClusterComponent(uint32_t cp, const wchar_t* text, size_t len, size_t nextPos) noexcept {
    if (IsEmojiCodepoint(cp)) return true;
    if (cp >= 0x21u && nextPos < len && text[nextPos] == 0xFE0Fu) return true;
    return false;
}

struct CachedShapedUnit {
    uint32_t glyphIndex = 0;
    float    offsetXEm  = 0.0f;
    float    offsetYEm  = 0.0f;
    float    advanceXEm = 0.0f;
};

struct EmojiShaperContext {
    std::mutex mutex;
    using FnScriptItemize   = HRESULT(WINAPI*)(const WCHAR*, int, int, const SCRIPT_CONTROL*, const SCRIPT_STATE*, SCRIPT_ITEM*, int*);
    using FnScriptShape     = HRESULT(WINAPI*)(HDC, SCRIPT_CACHE*, const WCHAR*, int, int, SCRIPT_ANALYSIS*, WORD*, WORD*, SCRIPT_VISATTR*, int*);
    using FnScriptPlace     = HRESULT(WINAPI*)(HDC, SCRIPT_CACHE*, const WORD*, int, const SCRIPT_VISATTR*, SCRIPT_ANALYSIS*, int*, GOFFSET*, ABC*);
    using FnScriptFreeCache = HRESULT(WINAPI*)(SCRIPT_CACHE*);

    bool              probedProcs   = false;
    FnScriptItemize   pItemize      = nullptr;
    FnScriptShape     pShape        = nullptr;
    FnScriptPlace     pPlace        = nullptr;
    FnScriptFreeCache pFreeCache    = nullptr;

    HDC               hdc           = nullptr;
    HFONT             hfont         = nullptr;
    HGDIOBJ           oldFont       = nullptr;
    SCRIPT_CACHE      scriptCache   = nullptr;
    std::wstring      activeFamily;
    bool              activeMatched = false;

    std::unordered_map<std::wstring, std::vector<CachedShapedUnit>> cache;

    void EnsureProcsLocked() {
        if (probedProcs) return;
        probedProcs = true;
        HMODULE hMod = GetModuleHandleW(L"gdi32full.dll");
        if (!hMod) hMod = GetModuleHandleW(L"usp10.dll");
        if (!hMod) hMod = LoadLibraryW(L"usp10.dll");
        if (!hMod) return;
        pItemize   = reinterpret_cast<FnScriptItemize>(GetProcAddress(hMod, "ScriptItemize"));
        pShape     = reinterpret_cast<FnScriptShape>(GetProcAddress(hMod, "ScriptShape"));
        pPlace     = reinterpret_cast<FnScriptPlace>(GetProcAddress(hMod, "ScriptPlace"));
        pFreeCache = reinterpret_cast<FnScriptFreeCache>(GetProcAddress(hMod, "ScriptFreeCache"));
    }

    bool EnsureFamilyLocked(const wchar_t* fontFamily) {
        if (!fontFamily || !fontFamily[0]) return false;
        if (_wcsicmp(activeFamily.c_str(), fontFamily) == 0 && hdc && hfont) {
            return activeMatched;
        }
        if (scriptCache && pFreeCache) {
            pFreeCache(&scriptCache);
            scriptCache = nullptr;
        }
        if (hdc && oldFont) {
            SelectObject(hdc, oldFont);
            oldFont = nullptr;
        }
        if (hfont) {
            DeleteObject(hfont);
            hfont = nullptr;
        }
        if (!hdc) {
            hdc = CreateCompatibleDC(nullptr);
            if (!hdc) return false;
        }
        LOGFONTW lf{};
        lf.lfHeight  = -256; // high-precision reference EM for subpixel GPOS scaling
        lf.lfWeight  = FW_NORMAL;
        lf.lfCharSet = DEFAULT_CHARSET;
        lf.lfQuality = ANTIALIASED_QUALITY;
        wcsncpy_s(lf.lfFaceName, fontFamily, _TRUNCATE);
        hfont = CreateFontIndirectW(&lf);
        activeFamily = fontFamily;
        activeMatched = false;
        if (!hfont) return false;
        oldFont = SelectObject(hdc, hfont);
        wchar_t realized[LF_FACESIZE] = {};
        if (GetTextFaceW(hdc, LF_FACESIZE, realized) > 0 && _wcsicmp(realized, fontFamily) == 0) {
            activeMatched = true;
        }
        return activeMatched;
    }
};

INIT_ONCE g_emojiShaperOnce = INIT_ONCE_STATIC_INIT;
EmojiShaperContext* g_emojiShaperCtx = nullptr;

BOOL CALLBACK InitEmojiShaperOnce(PINIT_ONCE, PVOID, PVOID*) {
    g_emojiShaperCtx = new EmojiShaperContext();
    return TRUE;
}

EmojiShaperContext& GetEmojiShaperContext() {
    // Intentionally leak-on-exit heap singleton initialized via Win32 InitOnceExecuteOnce
    // (ZERO C++ magic static / _Init_thread_epoch / PE .tls!).
    InitOnceExecuteOnce(&g_emojiShaperOnce, InitEmojiShaperOnce, nullptr, nullptr);
    return *g_emojiShaperCtx;
}

} // namespace

bool ScanEmojiClusterUtf16(const wchar_t* text, size_t len, size_t start, EmojiClusterScan& out) noexcept {
    out = {};
    if (!text || start >= len) return false;

    size_t u0 = 0;
    const uint32_t cp0 = DecodeUtf16AtEmoji(text, len, start, u0);
    if (u0 == 0) return false;

    // 1. Keycap sequence: [0-9#*] + optional U+FE0F + U+20E3
    if (IsEmojiKeycapBase(cp0)) {
        size_t p = start + u0;
        if (p < len && text[p] == 0xFE0Fu) ++p;
        if (p < len && text[p] == 0x20E3u) {
            out.endIndex = p + 1u;
            out.isMultiCodepoint = true;
            out.isKeycap = true;
            return true;
        }
        return false;
    }

    // 2. Regional Indicator flag pair (e.g. U+1F1F0 U+1F1F7 -> KR)
    if (IsEmojiRegionalIndicator(cp0)) {
        size_t u1 = 0;
        const uint32_t cp1 = DecodeUtf16AtEmoji(text, len, start + u0, u1);
        if (u1 > 0 && IsEmojiRegionalIndicator(cp1)) {
            out.endIndex = start + u0 + u1;
            out.isMultiCodepoint = true;
            out.isRegionalIndicatorPair = true;
            return true;
        }
        return false;
    }

    // 3. Subdivision tag flag sequence: U+1F3F4 + [U+E0020..U+E007E]+ + U+E007F
    if (cp0 == 0x1F3F4u) {
        size_t p = start + u0;
        size_t tagCount = 0;
        while (p < len) {
            size_t ut = 0;
            const uint32_t cpt = DecodeUtf16AtEmoji(text, len, p, ut);
            if (ut == 0) break;
            if (IsEmojiTagChar(cpt)) {
                p += ut;
                ++tagCount;
            } else if (cpt == 0xE007Fu && tagCount > 0) {
                out.endIndex = p + ut;
                out.isMultiCodepoint = true;
                return true;
            } else {
                break;
            }
        }
        // Not a tag sequence; fall through so Pirate Flag (U+1F3F4 U+200D U+2620 U+FE0F) matches Case 4.
    }

    // 4. General Emoji base + optional VS16 / Fitzpatrick skin-tone + 0+ ZWJ-joined emoji components
    if (!IsEmojiClusterComponent(cp0, text, len, start + u0)) {
        return false;
    }

    size_t p = start + u0;
    bool hasJoinOrMod = false;

    auto consumeTrailingMods = [&]() {
        bool progressed = true;
        while (progressed && p < len) {
            progressed = false;
            if (text[p] == 0xFE0Fu) {
                ++p;
                progressed = true;
            } else {
                size_t um = 0;
                const uint32_t cpm = DecodeUtf16AtEmoji(text, len, p, um);
                if (um > 0 && IsEmojiSkinToneModifier(cpm)) {
                    p += um;
                    hasJoinOrMod = true;
                    progressed = true;
                }
            }
        }
    };

    consumeTrailingMods();

    while (p < len && text[p] == 0x200Du) {
        const size_t nextStart = p + 1u;
        if (nextStart >= len) break;
        size_t un = 0;
        const uint32_t cpn = DecodeUtf16AtEmoji(text, len, nextStart, un);
        if (un == 0 || !IsEmojiClusterComponent(cpn, text, len, nextStart + un)) {
            break;
        }
        p = nextStart + un;
        hasJoinOrMod = true;
        consumeTrailingMods();
    }

    if (!hasJoinOrMod) return false;
    out.endIndex = p;
    out.isMultiCodepoint = true;
    return true;
}

bool ShapeEmojiClusterWithUniscribe(
    const wchar_t* fontFamily,
    const wchar_t* utf16,
    size_t len,
    float ppemX,
    float ppemY,
    std::vector<ShapedEmojiGlyph>& outGlyphs)
{
    outGlyphs.clear();
    if (!fontFamily || !fontFamily[0] || !utf16 || len == 0 || len > 64 || ppemX <= 0.1f || ppemY <= 0.1f) {
        return false;
    }

    auto& ctx = GetEmojiShaperContext();
    std::vector<CachedShapedUnit> units;
    std::wstring cacheKey;
    cacheKey.reserve(wcslen(fontFamily) + 1u + len);
    cacheKey.append(fontFamily);
    cacheKey.push_back(L'\x1F');
    cacheKey.append(utf16, len);

    {
        std::lock_guard<std::mutex> lock(ctx.mutex);
        auto it = ctx.cache.find(cacheKey);
        if (it != ctx.cache.end()) {
            units = it->second;
        } else {
            ctx.EnsureProcsLocked();
            if (!ctx.pItemize || !ctx.pShape || !ctx.pPlace) {
                return false;
            }
            if (!ctx.EnsureFamilyLocked(fontFamily)) {
                return false;
            }

            SCRIPT_ITEM items[16]{};
            int nItems = 0;
            if (FAILED(ctx.pItemize(utf16, static_cast<int>(len), 15, nullptr, nullptr, items, &nItems)) || nItems <= 0) {
                return false;
            }

            constexpr float kInvRef = 1.0f / 256.0f;
            bool ok = true;
            for (int itIdx = 0; itIdx < nItems; ++itIdx) {
                const int p0 = items[itIdx].iCharPos;
                const int p1 = items[itIdx + 1].iCharPos;
                const int subLen = p1 - p0;
                if (subLen <= 0) continue;

                SCRIPT_ANALYSIS sa = items[itIdx].a;
                WORD glyphs[64]{};
                WORD logClust[64]{};
                SCRIPT_VISATTR sva[64]{};
                int nGlyphs = 0;
                HRESULT hrS = ctx.pShape(ctx.hdc, &ctx.scriptCache, utf16 + p0, subLen, 64, &sa,
                                         glyphs, logClust, sva, &nGlyphs);
                if (FAILED(hrS) || nGlyphs <= 0) {
                    ok = false;
                    break;
                }
                int adv[64]{};
                GOFFSET goff[64]{};
                ABC abc{};
                if (FAILED(ctx.pPlace(ctx.hdc, &ctx.scriptCache, glyphs, nGlyphs, sva, &sa, adv, goff, &abc))) {
                    ok = false;
                    break;
                }
                for (int k = 0; k < nGlyphs; ++k) {
                    if (glyphs[k] == 0u) {
                        ok = false;
                        break;
                    }
                    // Skip zero-advance invisible trailing tag space glyphs (e.g. subdivision flags item[1])
                    if (itIdx > 0 && adv[k] == 0 && goff[k].du == 0 && goff[k].dv == 0 && sva[k].fZeroWidth) {
                        continue;
                    }
                    CachedShapedUnit u{};
                    u.glyphIndex = static_cast<uint32_t>(glyphs[k]);
                    u.offsetXEm  = static_cast<float>(goff[k].du) * kInvRef;
                    u.offsetYEm  = static_cast<float>(goff[k].dv) * kInvRef;
                    u.advanceXEm = static_cast<float>(adv[k])     * kInvRef;
                    units.push_back(u);
                }
                if (!ok) break;
            }

            if (!ok) {
                units.clear();
            }
            if (ctx.cache.size() >= 512u) {
                ctx.cache.clear();
            }
            ctx.cache.emplace(std::move(cacheKey), units);
        }
    }

    if (units.empty()) return false;
    outGlyphs.reserve(units.size());
    for (const auto& u : units) {
        ShapedEmojiGlyph g{};
        g.glyphIndex = u.glyphIndex;
        g.offsetX    = u.offsetXEm  * ppemX;
        g.offsetY    = u.offsetYEm  * ppemY;
        g.advanceX   = u.advanceXEm * ppemX;
        outGlyphs.push_back(g);
    }
    return true;
}

bool FaceHasColorTables(FT_FaceRec_* face) noexcept {
    if (!face) return false;
    if (FT_HAS_COLOR(face)) return true;
    FT_ULong len = 0;
    if (FT_Load_Sfnt_Table(face, FT_MAKE_TAG('C', 'O', 'L', 'R'), 0, nullptr, &len) == 0 && len > 0) return true;
    if (FT_Load_Sfnt_Table(face, FT_MAKE_TAG('s', 'b', 'i', 'x'), 0, nullptr, &len) == 0 && len > 0) return true;
    if (FT_Load_Sfnt_Table(face, FT_MAKE_TAG('C', 'B', 'D', 'T'), 0, nullptr, &len) == 0 && len > 0) return true;
    return false;
}

bool FaceGlyphHasColor(FT_FaceRec_* face, uint32_t glyphIndex) noexcept {
    if (!face || glyphIndex == 0) return false;
    if (!FaceHasColorTables(face)) return false;

    FT_OpaquePaint rootPaint{};
    if (FT_Get_Color_Glyph_Paint(face, glyphIndex, FT_COLOR_NO_ROOT_TRANSFORM, &rootPaint)) {
        return true;
    }
    FT_LayerIterator iter{};
    iter.p = nullptr;
    FT_UInt lg = 0, ci = 0;
    if (FT_Get_Color_Glyph_Layer(face, glyphIndex, &lg, &ci, &iter)) {
        return true;
    }
    FT_ULong sbixLen = 0;
    if (FT_Load_Sfnt_Table(face, FT_MAKE_TAG('s', 'b', 'i', 'x'), 0, nullptr, &sbixLen) == 0 && sbixLen >= 12) {
        return true;
    }
    FT_ULong cbdtLen = 0;
    if (FT_Load_Sfnt_Table(face, FT_MAKE_TAG('C', 'B', 'D', 'T'), 0, nullptr, &cbdtLen) == 0 && cbdtLen > 0) {
        return true;
    }
    return false;
}

bool DecodePngBytesToPBGRA(
    const uint8_t* pngData,
    size_t pngSize,
    int32_t& outW,
    int32_t& outH,
    std::vector<uint8_t>& outPbgra)
{
    if (!pngData || pngSize < 8) return false;

    // Dynamically load windowscodecs.dll so injected hook DLLs keep zero extra static imports
    // and use atomic one-time init (ZERO C++ magic static / _Init_thread_epoch / PE .tls!).
    using FnWICCreateImagingFactory = HRESULT(WINAPI*)(UINT, IWICImagingFactory**);
    static std::atomic<void*> s_pCreateFactoryAtomic{ nullptr };
    static std::atomic<bool>  s_wicResolved{ false };
    if (!s_wicResolved.load(std::memory_order_acquire)) {
        HMODULE hWic = LoadLibraryW(L"windowscodecs.dll");
        void* fn = hWic ? reinterpret_cast<void*>(GetProcAddress(hWic, "WICCreateImagingFactory_Proxy")) : nullptr;
        s_pCreateFactoryAtomic.store(fn, std::memory_order_relaxed);
        s_wicResolved.store(true, std::memory_order_release);
    }
    auto pCreateFactory = reinterpret_cast<FnWICCreateImagingFactory>(s_pCreateFactoryAtomic.load(std::memory_order_relaxed));
    if (!pCreateFactory) return false;

    IWICImagingFactory* factory = nullptr;
    HRESULT hr = pCreateFactory(WINCODEC_SDK_VERSION, &factory);
    if (FAILED(hr) || !factory) return false;

    bool ok = false;
    IWICStream* stream = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* converter = nullptr;

    if (SUCCEEDED(factory->CreateStream(&stream)) && stream &&
        SUCCEEDED(stream->InitializeFromMemory(const_cast<BYTE*>(pngData), static_cast<DWORD>(pngSize))) &&
        SUCCEEDED(factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) && decoder &&
        SUCCEEDED(decoder->GetFrame(0, &frame)) && frame &&
        SUCCEEDED(factory->CreateFormatConverter(&converter)) && converter &&
        SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)))
    {
        UINT w = 0, h = 0;
        if (SUCCEEDED(converter->GetSize(&w, &h)) && w > 0 && h > 0 && w <= 2048 && h <= 2048) {
            outW = static_cast<int32_t>(w);
            outH = static_cast<int32_t>(h);
            UINT stride = w * 4;
            outPbgra.resize(static_cast<size_t>(stride) * h);
            if (SUCCEEDED(converter->CopyPixels(nullptr, stride, static_cast<UINT>(outPbgra.size()), outPbgra.data()))) {
                ok = true;
            }
        }
    }

    if (converter) converter->Release();
    if (frame)     frame->Release();
    if (decoder)   decoder->Release();
    if (stream)    stream->Release();
    factory->Release();
    return ok;
}

void ResamplePremultipliedBGRABicubic(
    const uint8_t* src, int32_t srcW, int32_t srcH,
    uint8_t* dst, int32_t dstW, int32_t dstH)
{
    if (!src || !dst || srcW <= 0 || srcH <= 0 || dstW <= 0 || dstH <= 0) return;

    const float scaleX = static_cast<float>(srcW) / static_cast<float>(dstW);
    const float scaleY = static_cast<float>(srcH) / static_cast<float>(dstH);
    const float supportX = std::max(1.0f, scaleX);
    const float supportY = std::max(1.0f, scaleY);
    const float radiusX  = 2.0f * supportX;
    const float radiusY  = 2.0f * supportY;

    // Separable 2-pass Mitchell-Netravali resampling (Horizontal -> Vertical)
    std::vector<float> tmp(static_cast<size_t>(dstW) * static_cast<size_t>(srcH) * 4u, 0.0f);

    // Pass 1: Horizontal
    for (int32_t dx = 0; dx < dstW; ++dx) {
        float center = (static_cast<float>(dx) + 0.5f) * scaleX - 0.5f;
        int32_t left  = std::max(0, static_cast<int32_t>(std::floor(center - radiusX)));
        int32_t right = std::min(srcW - 1, static_cast<int32_t>(std::ceil(center + radiusX)));

        float wSum = 0.0f;
        std::vector<float> weights(static_cast<size_t>(right - left + 1));
        for (int32_t sx = left; sx <= right; ++sx) {
            float w = MitchellWeight((static_cast<float>(sx) - center) / supportX);
            weights[static_cast<size_t>(sx - left)] = w;
            wSum += w;
        }
        if (std::fabs(wSum) > 1e-6f) {
            for (float& w : weights) w /= wSum;
        }

        for (int32_t sy = 0; sy < srcH; ++sy) {
            float acc[4] = {0, 0, 0, 0};
            const uint8_t* srcRow = src + static_cast<size_t>(sy) * srcW * 4;
            for (int32_t sx = left; sx <= right; ++sx) {
                float w = weights[static_cast<size_t>(sx - left)];
                const uint8_t* p = srcRow + static_cast<size_t>(sx) * 4;
                acc[0] += p[0] * w;
                acc[1] += p[1] * w;
                acc[2] += p[2] * w;
                acc[3] += p[3] * w;
            }
            float* outP = tmp.data() + (static_cast<size_t>(sy) * dstW + dx) * 4;
            outP[0] = acc[0]; outP[1] = acc[1]; outP[2] = acc[2]; outP[3] = acc[3];
        }
    }

    // Pass 2: Vertical
    for (int32_t dy = 0; dy < dstH; ++dy) {
        float center = (static_cast<float>(dy) + 0.5f) * scaleY - 0.5f;
        int32_t top    = std::max(0, static_cast<int32_t>(std::floor(center - radiusY)));
        int32_t bottom = std::min(srcH - 1, static_cast<int32_t>(std::ceil(center + radiusY)));

        float wSum = 0.0f;
        std::vector<float> weights(static_cast<size_t>(bottom - top + 1));
        for (int32_t sy = top; sy <= bottom; ++sy) {
            float w = MitchellWeight((static_cast<float>(sy) - center) / supportY);
            weights[static_cast<size_t>(sy - top)] = w;
            wSum += w;
        }
        if (std::fabs(wSum) > 1e-6f) {
            for (float& w : weights) w /= wSum;
        }

        uint8_t* dstRow = dst + static_cast<size_t>(dy) * dstW * 4;
        for (int32_t dx = 0; dx < dstW; ++dx) {
            float acc[4] = {0, 0, 0, 0};
            for (int32_t sy = top; sy <= bottom; ++sy) {
                float w = weights[static_cast<size_t>(sy - top)];
                const float* p = tmp.data() + (static_cast<size_t>(sy) * dstW + dx) * 4;
                acc[0] += p[0] * w;
                acc[1] += p[1] * w;
                acc[2] += p[2] * w;
                acc[3] += p[3] * w;
            }
            // Clamp premultiplied channels safely against ringing (channel <= alpha <= 255)
            float a = std::clamp(acc[3], 0.0f, 255.0f);
            dstRow[dx * 4 + 0] = static_cast<uint8_t>(std::clamp(std::lround(std::min(acc[0], a)), 0L, 255L));
            dstRow[dx * 4 + 1] = static_cast<uint8_t>(std::clamp(std::lround(std::min(acc[1], a)), 0L, 255L));
            dstRow[dx * 4 + 2] = static_cast<uint8_t>(std::clamp(std::lround(std::min(acc[2], a)), 0L, 255L));
            dstRow[dx * 4 + 3] = static_cast<uint8_t>(std::clamp(std::lround(a), 0L, 255L));
        }
    }
}

std::shared_ptr<CachedGlyph> RasterizeColorEmojiGlyph(
    FT_LibraryRec_* ftLib,
    FT_FaceRec_* face,
    uint32_t glyphIndex,
    float ppemX,
    float ppemY,
    uint8_t fgR, uint8_t fgG, uint8_t fgB)
{
    if (!ftLib || !face || glyphIndex == 0) return nullptr;

    // 1) Try COLRv1 (Windows 11 Fluent 3D Segoe UI Emoji, Noto Color Emoji COLRv1)
    if (auto g = RenderColrV1Glyph(ftLib, face, glyphIndex, ppemX, ppemY, fgR, fgG, fgB)) {
        return g;
    }

    // 2) Try COLRv0 (Layered OpenType vector color glyphs)
    if (auto g = RenderColrV0Glyph(face, glyphIndex, ppemX, ppemY, fgR, fgG, fgB)) {
        return g;
    }

    // 3) Try Apple Color Emoji 'sbix' PNG strikes (decoded via dynamic WIC + Bicubic scaling)
    if (auto g = RenderSbixGlyph(face, glyphIndex, ppemX, ppemY)) {
        return g;
    }

    // 4) Try CBDT/CBLC / native FreeType BGRA strikes
    if (auto g = RenderFtBgraStrikeGlyph(face, glyphIndex, ppemX, ppemY)) {
        return g;
    }

    return nullptr;
}

} // namespace saeot
