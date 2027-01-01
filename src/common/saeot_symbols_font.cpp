#include "saeot_symbols_font.h"
#include "saeot_config.h"
#include "saeot_safety.h"

#include <windows.h>
#include <dwrite.h>
#include <dwrite_3.h>
#include <shlobj.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <fstream>
#include <map>
#include <set>

namespace saeot {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr int16_t kUpem     = 1000;
constexpr int16_t kAscent   = 850;
constexpr int16_t kDescent  = -150;
constexpr int16_t kCapH     = 740;
constexpr int16_t kXHeight  = 540;

constexpr const wchar_t* kRegFontsPath       = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Fonts";
constexpr const wchar_t* kRegFontLinkPath    = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\FontLink\\SystemLink";
constexpr const wchar_t* kRegFontValueName   = L"Saeot Symbols (TrueType)";

struct Pt {
    float x = 0.0f;
    float y = 0.0f;
    bool  onCurve = true;
};

using Contour = std::vector<Pt>;

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};

static Vec2 operator+(Vec2 a, Vec2 b) { return { a.x + b.x, a.y + b.y }; }
static Vec2 operator-(Vec2 a, Vec2 b) { return { a.x - b.x, a.y - b.y }; }
static Vec2 operator*(Vec2 a, float s) { return { a.x * s, a.y * s }; }

// Computes 2 * signed area of a closed quadratic TrueType contour in Y-up space.
// Negative = clockwise (TrueType solid/filled), Positive = counter-clockwise (TrueType hole).
static float ComputeContourSignedArea2(const Contour& c) {
    const size_t n = c.size();
    if (n < 3) return 0.0f;

    std::vector<Vec2> poly;
    poly.reserve(n * 4);

    // Build explicit on-curve start points + quadratic segments
    auto evalQuad = [&](Vec2 p0, Vec2 pc, Vec2 p1) {
        constexpr int kSteps = 6;
        for (int s = 1; s <= kSteps; ++s) {
            float t = static_cast<float>(s) / static_cast<float>(kSteps);
            float u = 1.0f - t;
            poly.push_back({
                u * u * p0.x + 2.0f * u * t * pc.x + t * t * p1.x,
                u * u * p0.y + 2.0f * u * t * pc.y + t * t * p1.y
            });
        }
    };

    // Find first on-curve index (or synthesize midpoint)
    size_t startIdx = 0;
    bool hasOn = false;
    for (size_t i = 0; i < n; ++i) {
        if (c[i].onCurve) {
            startIdx = i;
            hasOn = true;
            break;
        }
    }

    Vec2 cur{};
    size_t idx = startIdx;
    if (hasOn) {
        cur = { c[startIdx].x, c[startIdx].y };
        poly.push_back(cur);
        idx = (startIdx + 1) % n;
    } else {
        cur = { (c[n - 1].x + c[0].x) * 0.5f, (c[n - 1].y + c[0].y) * 0.5f };
        poly.push_back(cur);
        idx = 0;
    }

    for (size_t step = 0; step < n; ) {
        const Pt& p = c[idx];
        if (p.onCurve) {
            Vec2 nxt{ p.x, p.y };
            poly.push_back(nxt);
            cur = nxt;
            idx = (idx + 1) % n;
            ++step;
        } else {
            Vec2 ctrl{ p.x, p.y };
            size_t nxtIdx = (idx + 1) % n;
            const Pt& p2 = c[nxtIdx];
            if (p2.onCurve) {
                Vec2 end{ p2.x, p2.y };
                evalQuad(cur, ctrl, end);
                cur = end;
                idx = (idx + 2) % n;
                step += 2;
            } else {
                Vec2 mid{ (ctrl.x + p2.x) * 0.5f, (ctrl.y + p2.y) * 0.5f };
                evalQuad(cur, ctrl, mid);
                cur = mid;
                idx = nxtIdx;
                ++step;
            }
        }
    }

    double area2 = 0.0;
    const size_t m = poly.size();
    for (size_t i = 0; i < m; ++i) {
        const Vec2& a = poly[i];
        const Vec2& b = poly[(i + 1) % m];
        area2 += static_cast<double>(a.x) * static_cast<double>(b.y) -
                 static_cast<double>(b.x) * static_cast<double>(a.y);
    }
    return static_cast<float>(area2);
}

class PathBuilder {
public:
    void MoveTo(float x, float y) {
        m_pts.clear();
        m_cur = { x, y };
        m_pts.push_back({ x, y, true });
    }

    void LineTo(float x, float y) {
        if (std::fabs(x - m_cur.x) < 0.05f && std::fabs(y - m_cur.y) < 0.05f) return;
        m_pts.push_back({ x, y, true });
        m_cur = { x, y };
    }

    void QuadTo(float cx, float cy, float x, float y) {
        m_pts.push_back({ cx, cy, false });
        m_pts.push_back({ x, y, true });
        m_cur = { x, y };
    }

    // Subdivides cubic Bezier into 4 exact-midpoint quadratic Beziers (< 0.05 font unit error).
    void CubicTo(float c1x, float c1y, float c2x, float c2y, float x, float y) {
        EmitCubicSubdivided(m_cur, { c1x, c1y }, { c2x, c2y }, { x, y }, 2);
        m_cur = { x, y };
    }

    Contour Finish() {
        // Remove closing point if identical to start point
        while (m_pts.size() > 2 && m_pts.front().onCurve && m_pts.back().onCurve &&
               std::fabs(m_pts.front().x - m_pts.back().x) < 0.5f &&
               std::fabs(m_pts.front().y - m_pts.back().y) < 0.5f) {
            m_pts.pop_back();
        }
        return std::move(m_pts);
    }

private:
    void EmitCubicSubdivided(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, int depth) {
        if (depth <= 0) {
            Vec2 qc = (p1 * 3.0f - p0 + p2 * 3.0f - p3) * 0.25f;
            m_pts.push_back({ qc.x, qc.y, false });
            m_pts.push_back({ p3.x, p3.y, true });
            return;
        }
        Vec2 q0 = (p0 + p1) * 0.5f;
        Vec2 q1 = (p1 + p2) * 0.5f;
        Vec2 q2 = (p2 + p3) * 0.5f;
        Vec2 r0 = (q0 + q1) * 0.5f;
        Vec2 r1 = (q1 + q2) * 0.5f;
        Vec2 m  = (r0 + r1) * 0.5f;
        EmitCubicSubdivided(p0, q0, r0, m, depth - 1);
        EmitCubicSubdivided(m, r1, q2, p3, depth - 1);
    }

    Vec2 m_cur{};
    Contour m_pts;
};

struct BuiltGlyph {
    uint16_t advanceWidth = 860;
    std::vector<Contour> contours;
};

class GlyphBuilder {
public:
    explicit GlyphBuilder(uint16_t advance = 860) {
        m_glyph.advanceWidth = advance;
    }

    void SetAdvance(uint16_t adv) { m_glyph.advanceWidth = adv; }

    void AddContour(Contour c, bool hole = false) {
        if (c.size() < 3) return;

        // Clean consecutive identical on-curve points
        Contour cleaned;
        cleaned.reserve(c.size());
        for (const auto& p : c) {
            if (!cleaned.empty() && cleaned.back().onCurve && p.onCurve &&
                std::fabs(cleaned.back().x - p.x) < 0.5f &&
                std::fabs(cleaned.back().y - p.y) < 0.5f) {
                continue;
            }
            cleaned.push_back(p);
        }
        if (cleaned.size() >= 2 && cleaned.front().onCurve && cleaned.back().onCurve &&
            std::fabs(cleaned.front().x - cleaned.back().x) < 0.5f &&
            std::fabs(cleaned.front().y - cleaned.back().y) < 0.5f) {
            cleaned.pop_back();
        }
        if (cleaned.size() < 3) return;

        float area2 = ComputeContourSignedArea2(cleaned);
        if (std::fabs(area2) < 1.0f) return;

        // TrueType winding: Solid = CW (area2 < 0), Hole = CCW (area2 > 0)
        bool needReverse = hole ? (area2 < 0.0f) : (area2 > 0.0f);
        if (needReverse) {
            std::reverse(cleaned.begin(), cleaned.end());
        }

        // Rotate so contour starts on an on-curve point whenever possible
        for (size_t i = 0; i < cleaned.size(); ++i) {
            if (cleaned[i].onCurve) {
                if (i != 0) {
                    std::rotate(cleaned.begin(), cleaned.begin() + static_cast<ptrdiff_t>(i), cleaned.end());
                }
                break;
            }
        }
        m_glyph.contours.push_back(std::move(cleaned));
    }

    void AddPolygon(const std::vector<Vec2>& pts, bool hole = false) {
        Contour c;
        c.reserve(pts.size());
        for (const auto& p : pts) {
            c.push_back({ p.x, p.y, true });
        }
        AddContour(std::move(c), hole);
    }

    void AddRect(float x0, float y0, float x1, float y1, bool hole = false) {
        if (x1 < x0) std::swap(x0, x1);
        if (y1 < y0) std::swap(y0, y1);
        AddPolygon({ { x0, y0 }, { x0, y1 }, { x1, y1 }, { x1, y0 } }, hole);
    }

    void AddEllipse(float cx, float cy, float rx, float ry, bool hole = false) {
        // 8-segment quadratic Bezier approximation of exact ellipse (tan(pi/8) = 0.41421356)
        constexpr float kTan = 0.41421356237f;
        constexpr float kCos = 0.70710678118f;
        Contour c;
        c.reserve(16);
        // Clockwise around ellipse starting at 12 o'clock
        for (int i = 0; i < 8; ++i) {
            float a0 = kPi * 0.5f - static_cast<float>(i) * (kPi * 0.25f);
            float a1 = a0 - kPi * 0.25f;
            float am = (a0 + a1) * 0.5f;
            float sec = 1.0f / std::cos(kPi * 0.125f);
            c.push_back({ cx + rx * std::cos(a0), cy + ry * std::sin(a0), true });
            c.push_back({ cx + rx * sec * std::cos(am), cy + ry * sec * std::sin(am), false });
        }
        (void)kTan;
        (void)kCos;
        AddContour(std::move(c), hole);
    }

    void AddCircle(float cx, float cy, float r, bool hole = false) {
        AddEllipse(cx, cy, r, r, hole);
    }

    void AddRing(float cx, float cy, float rOuter, float rInner) {
        AddCircle(cx, cy, rOuter, false);
        if (rInner > 1.0f) AddCircle(cx, cy, rInner, true);
    }

    void AddRoundedRect(float x0, float y0, float x1, float y1, float r, bool hole = false) {
        if (x1 < x0) std::swap(x0, x1);
        if (y1 < y0) std::swap(y0, y1);
        float maxR = std::min((x1 - x0) * 0.5f, (y1 - y0) * 0.5f);
        r = std::clamp(r, 0.0f, maxR);
        if (r < 1.0f) {
            AddRect(x0, y0, x1, y1, hole);
            return;
        }
        PathBuilder pb;
        pb.MoveTo(x0 + r, y1);
        pb.LineTo(x1 - r, y1);
        pb.QuadTo(x1, y1, x1, y1 - r);
        pb.LineTo(x1, y0 + r);
        pb.QuadTo(x1, y0, x1 - r, y0);
        pb.LineTo(x0 + r, y0);
        pb.QuadTo(x0, y0, x0, y0 + r);
        pb.LineTo(x0, y1 - r);
        pb.QuadTo(x0, y1, x0 + r, y1);
        AddContour(pb.Finish(), hole);
    }

    void AddRoundedRectFrame(float x0, float y0, float x1, float y1, float r, float thickness) {
        AddRoundedRect(x0, y0, x1, y1, r, false);
        float ri = std::max(0.0f, r - thickness * 0.75f);
        if ((x1 - x0) > thickness * 2.1f && (y1 - y0) > thickness * 2.1f) {
            AddRoundedRect(x0 + thickness, y0 + thickness, x1 - thickness, y1 - thickness, ri, true);
        }
    }

    // Rounded-cap line segment (capsule) from (x0,y0) to (x1,y1) with half-width hw.
    void AddCapsule(float x0, float y0, float x1, float y1, float hw, bool hole = false) {
        float dx = x1 - x0;
        float dy = y1 - y0;
        float len = std::hypot(dx, dy);
        if (len < 0.5f) {
            AddCircle(x0, y0, hw, hole);
            return;
        }
        float ux = dx / len;
        float uy = dy / len;
        float nx = -uy;
        float ny = ux;
        // Build smooth semicircular caps via 2 quadratic arcs per cap
        PathBuilder pb;
        pb.MoveTo(x0 + nx * hw, y0 + ny * hw);
        pb.LineTo(x1 + nx * hw, y1 + ny * hw);
        // End cap around (x1, y1)
        pb.QuadTo(x1 + (nx + ux) * hw, y1 + (ny + uy) * hw, x1 + ux * hw, y1 + uy * hw);
        pb.QuadTo(x1 + (-nx + ux) * hw, y1 + (-ny + uy) * hw, x1 - nx * hw, y1 - ny * hw);
        pb.LineTo(x0 - nx * hw, y0 - ny * hw);
        // Start cap around (x0, y0)
        pb.QuadTo(x0 + (-nx - ux) * hw, y0 + (-ny - uy) * hw, x0 - ux * hw, y0 - uy * hw);
        pb.QuadTo(x0 + (nx - ux) * hw, y0 + (ny - uy) * hw, x0 + nx * hw, y0 + ny * hw);
        AddContour(pb.Finish(), hole);
    }

    // Flat-cap line segment (rotated rectangle) from (x0,y0) to (x1,y1).
    void AddBar(float x0, float y0, float x1, float y1, float hw, bool hole = false) {
        float dx = x1 - x0;
        float dy = y1 - y0;
        float len = std::hypot(dx, dy);
        if (len < 0.5f) return;
        float nx = -(dy / len) * hw;
        float ny = (dx / len) * hw;
        AddPolygon({
            { x0 + nx, y0 + ny },
            { x1 + nx, y1 + ny },
            { x1 - nx, y1 - ny },
            { x0 - nx, y0 - ny }
        }, hole);
    }

    // Circular arc stroke from degStart to degEnd (counter-clockwise math degrees, 0 = +X, 90 = +Y),
    // with smooth rounded end caps.
    void AddArcStroke(float cx, float cy, float r, float degStart, float degEnd, float hw, bool hole = false) {
        float a0 = degStart * kPi / 180.0f;
        float a1 = degEnd   * kPi / 180.0f;
        float span = a1 - a0;
        if (std::fabs(span) < 0.01f) return;

        int segs = std::max(4, static_cast<int>(std::ceil(std::fabs(span) / (kPi / 6.0f))));
        float rOut = r + hw;
        float rIn  = std::max(1.0f, r - hw);

        auto ptOn = [&](float rad, float ang) -> Vec2 {
            return { cx + rad * std::cos(ang), cy + rad * std::sin(ang) };
        };

        PathBuilder pb;
        Vec2 pStartOut = ptOn(rOut, a0);
        pb.MoveTo(pStartOut.x, pStartOut.y);

        // Outer arc a0 -> a1
        float da = span / static_cast<float>(segs);
        float sec = 1.0f / std::cos(da * 0.5f);
        for (int i = 0; i < segs; ++i) {
            float t0 = a0 + da * static_cast<float>(i);
            float t1 = t0 + da;
            float tm = (t0 + t1) * 0.5f;
            Vec2 ctrl = ptOn(rOut * sec, tm);
            Vec2 end  = ptOn(rOut, t1);
            pb.QuadTo(ctrl.x, ctrl.y, end.x, end.y);
        }

        // Rounded cap at a1
        {
            float sgn = (span >= 0.0f) ? 1.0f : -1.0f;
            Vec2 c1 = ptOn(r, a1);
            Vec2 tang = { -std::sin(a1) * sgn, std::cos(a1) * sgn };
            Vec2 radDir = { std::cos(a1), std::sin(a1) };
            Vec2 tip = c1 + tang * hw;
            Vec2 cOut = c1 + (radDir + tang) * hw;
            Vec2 cIn  = c1 + (tang - radDir) * hw;
            Vec2 pEndIn = ptOn(rIn, a1);
            pb.QuadTo(cOut.x, cOut.y, tip.x, tip.y);
            pb.QuadTo(cIn.x, cIn.y, pEndIn.x, pEndIn.y);
        }

        // Inner arc a1 -> a0
        for (int i = segs - 1; i >= 0; --i) {
            float t1 = a0 + da * static_cast<float>(i + 1);
            float t0 = a0 + da * static_cast<float>(i);
            float tm = (t0 + t1) * 0.5f;
            Vec2 ctrl = ptOn(rIn * sec, tm);
            Vec2 end  = ptOn(rIn, t0);
            pb.QuadTo(ctrl.x, ctrl.y, end.x, end.y);
        }

        // Rounded cap at a0
        {
            float sgn = (span >= 0.0f) ? -1.0f : 1.0f;
            Vec2 c0 = ptOn(r, a0);
            Vec2 tang = { -std::sin(a0) * sgn, std::cos(a0) * sgn };
            Vec2 radDir = { std::cos(a0), std::sin(a0) };
            Vec2 tip = c0 + tang * hw;
            Vec2 cIn  = c0 + (tang - radDir) * hw;
            Vec2 cOut = c0 + (radDir + tang) * hw;
            pb.QuadTo(cIn.x, cIn.y, tip.x, tip.y);
            pb.QuadTo(cOut.x, cOut.y, pStartOut.x, pStartOut.y);
        }

        AddContour(pb.Finish(), hole);
    }

    // Non-self-intersecting symmetric plus polygon centered at (cx, cy).
    void AddCrossPlus(float cx, float cy, float halfSpan, float halfThick, bool hole = false) {
        const float s = halfSpan;
        const float t = halfThick;
        AddPolygon({
            { cx - t, cy + s }, { cx + t, cy + s },
            { cx + t, cy + t }, { cx + s, cy + t },
            { cx + s, cy - t }, { cx + t, cy - t },
            { cx + t, cy - s }, { cx - t, cy - s },
            { cx - t, cy - t }, { cx - s, cy - t },
            { cx - s, cy + t }, { cx - t, cy + t }
        }, hole);
    }

    // Non-self-intersecting 45-degree X polygon centered at (cx, cy).
    void AddCrossX(float cx, float cy, float halfSpan, float halfThick, bool hole = false) {
        constexpr float kInvSqrt2 = 0.70710678118f;
        const float s = halfSpan;
        const float t = halfThick;
        std::vector<Vec2> base = {
            { -t,  s }, {  t,  s },
            {  t,  t }, {  s,  t },
            {  s, -t }, {  t, -t },
            {  t, -s }, { -t, -s },
            { -t, -t }, { -s, -t },
            { -s,  t }, { -t,  t }
        };
        for (auto& p : base) {
            float rx = (p.x - p.y) * kInvSqrt2;
            float ry = (p.x + p.y) * kInvSqrt2;
            p = { cx + rx, cy + ry };
        }
        AddPolygon(base, hole);
    }

    // Crisp non-self-intersecting geometric bold capital letters/digits for Nintendo buttons.
    // Every letter is constructed as ZERO-overlap outer contour (+ optional counter contour)
    // so both solid (asHole=false) and negative-space cutout (asHole=true) render cleanly!
    void AddCleanLetter(char ch, float cx, float cy, float h, float w, bool asHole) {
        const float x0 = cx - w * 0.5f;
        const float x1 = cx + w * 0.5f;
        const float y0 = cy - h * 0.5f;
        const float y1 = cy + h * 0.5f;
        const float sw = std::max(28.0f, h * 0.205f); // crisp bold geometric stem width

        switch (ch) {
            case 'A': {
                // Single non-overlapping outer contour + triangular inner counter
                float topHalf = sw * 0.62f;
                float barY0   = y0 + h * 0.25f;
                float barY1   = barY0 + sw * 0.84f;
                float legW    = sw * 1.05f;
                // Linear interp along inner edge of legs
                auto innerLeftX = [&](float y) {
                    float t = (y - y0) / h;
                    return (x0 + legW) * (1.0f - t) + cx * t;
                };
                auto innerRightX = [&](float y) {
                    float t = (y - y0) / h;
                    return (x1 - legW) * (1.0f - t) + cx * t;
                };
                AddPolygon({
                    { cx - topHalf, y1 },
                    { cx + topHalf, y1 },
                    { x1, y0 },
                    { x1 - legW, y0 },
                    { innerRightX(barY0), barY0 },
                    { innerLeftX(barY0),  barY0 },
                    { x0 + legW, y0 },
                    { x0, y0 }
                }, asHole);
                // Counter triangle above crossbar (inverted winding relative to letter outer!)
                float apexY = y1 - sw * 1.18f;
                if (apexY > barY1 + 12.0f) {
                    AddPolygon({
                        { cx, apexY },
                        { innerRightX(barY1) - 2.0f, barY1 },
                        { innerLeftX(barY1) + 2.0f,  barY1 }
                    }, !asHole);
                }
                break;
            }
            case 'B': {
                float midY  = cy + h * 0.03f;
                float rTop  = (y1 - midY) * 0.5f;
                float rBot  = (midY - y0) * 0.5f;
                float rxTop = w * 0.44f;
                float rxBot = w * 0.48f;
                float bxTop = x1 - rxTop * 0.92f;
                float bxBot = x1 - rxBot * 0.88f;
                PathBuilder pb;
                pb.MoveTo(x0, y1);
                pb.LineTo(bxTop, y1);
                pb.CubicTo(x1 - w * 0.04f, y1, x1 - w * 0.04f, midY + sw * 0.12f, bxTop + w * 0.06f, midY + sw * 0.10f);
                pb.CubicTo(x1 + w * 0.02f, midY - sw * 0.12f, x1 + w * 0.02f, y0, bxBot, y0);
                pb.LineTo(x0, y0);
                AddContour(pb.Finish(), asHole);

                // Top D-counter
                float inX = x0 + sw * 0.98f;
                {
                    float cyT0 = midY + sw * 0.44f;
                    float cyT1 = y1 - sw * 0.82f;
                    float rightT = x1 - sw * 1.15f;
                    if (cyT1 > cyT0 + 12.0f && rightT > inX + 12.0f) {
                        PathBuilder c1;
                        c1.MoveTo(inX, cyT1);
                        c1.LineTo(rightT - 20.0f, cyT1);
                        c1.CubicTo(rightT + 22.0f, cyT1, rightT + 22.0f, cyT0, rightT - 20.0f, cyT0);
                        c1.LineTo(inX, cyT0);
                        AddContour(c1.Finish(), !asHole);
                    }
                }
                // Bottom D-counter
                {
                    float cyB0 = y0 + sw * 0.82f;
                    float cyB1 = midY - sw * 0.42f;
                    float rightB = x1 - sw * 0.98f;
                    if (cyB1 > cyB0 + 12.0f && rightB > inX + 12.0f) {
                        PathBuilder c2;
                        c2.MoveTo(inX, cyB1);
                        c2.LineTo(rightB - 20.0f, cyB1);
                        c2.CubicTo(rightB + 26.0f, cyB1, rightB + 26.0f, cyB0, rightB - 20.0f, cyB0);
                        c2.LineTo(inX, cyB0);
                        AddContour(c2.Finish(), !asHole);
                    }
                }
                (void)rTop;
                (void)rBot;
                break;
            }
            case 'X': {
                // Exact 12-vertex non-overlapping X polygon
                float hw = sw * 0.56f;
                // Diagonal slope m = h / (w - hw*2)
                float dx = (w * 0.5f) - hw;
                float dy = h * 0.5f;
                float len = std::hypot(dx, dy);
                float offX = hw * len / dy; // horizontal half-width of diagonal bar
                float offY = hw * len / dx; // vertical half-height of diagonal bar
                AddPolygon({
                    { x0, y1 },
                    { x0 + offX * 1.45f, y1 },
                    { cx, cy + offY * 0.88f },
                    { x1 - offX * 1.45f, y1 },
                    { x1, y1 },
                    { cx + offX * 0.88f, cy },
                    { x1, y0 },
                    { x1 - offX * 1.45f, y0 },
                    { cx, cy - offY * 0.88f },
                    { x0 + offX * 1.45f, y0 },
                    { x0, y0 },
                    { cx - offX * 0.88f, cy }
                }, asHole);
                break;
            }
            case 'Y': {
                float stemHalf = sw * 0.52f;
                float forkY    = cy - h * 0.04f;
                float armW     = sw * 1.12f;
                AddPolygon({
                    { x0, y1 },
                    { x0 + armW, y1 },
                    { cx, forkY + sw * 0.82f },
                    { x1 - armW, y1 },
                    { x1, y1 },
                    { cx + stemHalf, forkY },
                    { cx + stemHalf, y0 },
                    { cx - stemHalf, y0 },
                    { cx - stemHalf, forkY }
                }, asHole);
                break;
            }
            case 'L': {
                AddPolygon({
                    { x0, y1 },
                    { x0 + sw, y1 },
                    { x0 + sw, y0 + sw * 0.92f },
                    { x1, y0 + sw * 0.92f },
                    { x1, y0 },
                    { x0, y0 }
                }, asHole);
                break;
            }
            case 'R': {
                float bowlY0 = cy - h * 0.04f;
                float bowlR  = x1 - w * 0.34f;
                float legW   = sw * 1.05f;
                PathBuilder pb;
                pb.MoveTo(x0, y1);
                pb.LineTo(bowlR, y1);
                pb.CubicTo(x1 + w * 0.04f, y1, x1 + w * 0.04f, bowlY0 + sw * 0.15f, bowlR + w * 0.14f, bowlY0 + sw * 0.06f);
                // Right diagonal leg
                pb.LineTo(x1 + w * 0.02f, y0);
                pb.LineTo(x1 - legW, y0);
                pb.LineTo(bowlR - w * 0.02f, bowlY0);
                pb.LineTo(x0 + sw, bowlY0);
                pb.LineTo(x0 + sw, y0);
                pb.LineTo(x0, y0);
                AddContour(pb.Finish(), asHole);

                // Bowl counter
                float inX = x0 + sw;
                float cY0 = bowlY0 + sw * 0.78f;
                float cY1 = y1 - sw * 0.80f;
                float cR  = x1 - sw * 1.05f;
                if (cY1 > cY0 + 10.0f && cR > inX + 10.0f) {
                    PathBuilder ctr;
                    ctr.MoveTo(inX, cY1);
                    ctr.LineTo(cR - 18.0f, cY1);
                    ctr.CubicTo(cR + 24.0f, cY1, cR + 24.0f, cY0, cR - 18.0f, cY0);
                    ctr.LineTo(inX, cY0);
                    AddContour(ctr.Finish(), !asHole);
                }
                break;
            }
            case 'Z': {
                float barH = sw * 0.92f;
                float diagW = sw * 1.15f;
                AddPolygon({
                    { x0, y1 },
                    { x1, y1 },
                    { x1, y1 - barH },
                    { x0 + diagW, y0 + barH },
                    { x1, y0 + barH },
                    { x1, y0 },
                    { x0, y0 },
                    { x0, y0 + barH },
                    { x1 - diagW, y1 - barH },
                    { x0, y1 - barH }
                }, asHole);
                break;
            }
            case 'S': {
                // Single crisp non-overlapping geometric S ribbon (outer + inner reversed path)
                float bh = sw * 0.88f;
                float midY = cy;
                float midTop = midY + bh * 0.50f;
                float midBot = midY - bh * 0.50f;
                float rOut = w * 0.24f;
                float rIn  = std::max(8.0f, rOut * 0.45f);
                PathBuilder pb;
                // Start top-right outer corner
                pb.MoveTo(x1 - w * 0.04f, y1);
                pb.LineTo(x0 + rOut, y1);
                pb.QuadTo(x0, y1, x0, y1 - rOut);
                pb.LineTo(x0, midBot + rOut * 0.7f);
                pb.QuadTo(x0, midBot, x0 + rOut * 0.7f, midBot);
                pb.LineTo(x1 - sw - rIn * 0.5f, midBot);
                pb.QuadTo(x1 - sw, midBot, x1 - sw, midBot - rIn * 0.5f);
                pb.LineTo(x1 - sw, y0 + bh + rIn * 0.5f);
                pb.QuadTo(x1 - sw, y0 + bh, x1 - sw - rIn * 0.5f, y0 + bh);
                pb.LineTo(x0 + w * 0.02f, y0 + bh);
                pb.LineTo(x0 + w * 0.02f, y0);
                pb.LineTo(x1 - rOut, y0);
                pb.QuadTo(x1, y0, x1, y0 + rOut);
                pb.LineTo(x1, midTop - rOut * 0.7f);
                pb.QuadTo(x1, midTop, x1 - rOut * 0.7f, midTop);
                pb.LineTo(x0 + sw + rIn * 0.5f, midTop);
                pb.QuadTo(x0 + sw, midTop, x0 + sw, midTop + rIn * 0.5f);
                pb.LineTo(x0 + sw, y1 - bh - rIn * 0.5f);
                pb.QuadTo(x0 + sw, y1 - bh, x0 + sw + rIn * 0.5f, y1 - bh);
                pb.LineTo(x1 - w * 0.04f, y1 - bh);
                AddContour(pb.Finish(), asHole);
                break;
            }
            case '3': {
                float bh = sw * 0.86f;
                float midY = cy + h * 0.02f;
                float midTop = midY + bh * 0.48f;
                float midBot = midY - bh * 0.48f;
                float rOut = w * 0.24f;
                float notchX = x1 - sw * 0.45f;
                PathBuilder pb;
                pb.MoveTo(x0 + w * 0.04f, y1);
                pb.LineTo(x1 - rOut, y1);
                pb.QuadTo(x1, y1, x1, y1 - rOut);
                pb.LineTo(x1, midTop + rOut * 0.4f);
                pb.QuadTo(x1, midY + 4.0f, notchX, midY);
                pb.QuadTo(x1, midY - 4.0f, x1, midBot - rOut * 0.4f);
                pb.LineTo(x1, y0 + rOut);
                pb.QuadTo(x1, y0, x1 - rOut, y0);
                pb.LineTo(x0 + w * 0.04f, y0);
                pb.LineTo(x0 + w * 0.04f, y0 + bh);
                pb.LineTo(x1 - sw, y0 + bh);
                pb.LineTo(x1 - sw, midBot);
                pb.LineTo(x0 + w * 0.24f, midBot);
                pb.LineTo(x0 + w * 0.24f, midTop);
                pb.LineTo(x1 - sw, midTop);
                pb.LineTo(x1 - sw, y1 - bh);
                pb.LineTo(x0 + w * 0.04f, y1 - bh);
                AddContour(pb.Finish(), asHole);
                break;
            }
            default:
                break;
        }
    }

    BuiltGlyph Build() { return std::move(m_glyph); }

private:
    BuiltGlyph m_glyph;
};

// ============================================================================
// 1. Apple Logo (U+F8FF, U+F302, U+F179)
// ============================================================================
static BuiltGlyph BuildAppleLogoGlyph() {
    // Advance = 820 UPM; contours centered horizontally (+9 UPM) so xMin ~ 105, xMax = 715
    // -> lsb = 105, rsb = 105 (exact symmetric sidebearings in both DirectWrite and GDI/Uniscribe).
    GlyphBuilder gb(820);

    // Top tilted leaf (clockwise smooth quadratic teardrop)
    {
        PathBuilder leaf;
        leaf.MoveTo(417.0f, 586.0f);
        leaf.CubicTo(409.0f, 672.0f, 471.0f, 756.0f, 559.0f, 774.0f);
        leaf.CubicTo(567.0f, 686.0f, 505.0f, 600.0f, 417.0f, 586.0f);
        gb.AddContour(leaf.Finish(), false);
    }

    // Apple body with iconic top cleft, bottom cleft, and crisp right circular bite
    {
        PathBuilder body;
        body.MoveTo(419.0f, 540.0f);
        // Top-right shoulder rising from cleft to right crown
        body.CubicTo(475.0f, 540.0f, 515.0f, 578.0f, 571.0f, 576.0f);
        // Right crown descending to upper bite cusp
        body.CubicTo(635.0f, 574.0f, 681.0f, 536.0f, 705.0f, 492.0f);
        // Iconic right-side circular bite carving deeply inward
        body.CubicTo(633.0f, 462.0f, 593.0f, 412.0f, 593.0f, 348.0f);
        body.CubicTo(593.0f, 282.0f, 635.0f, 232.0f, 715.0f, 206.0f);
        // Lower-right cheek sweeping cleanly down to bottom-right lobe
        body.CubicTo(689.0f, 118.0f, 637.0f, 20.0f, 563.0f, 18.0f);
        // Bottom cleft arching softly up then down to bottom-left lobe
        body.CubicTo(507.0f, 16.0f, 477.0f, 54.0f, 421.0f, 54.0f);
        body.CubicTo(365.0f, 54.0f, 335.0f, 16.0f, 277.0f, 18.0f);
        // Lower-left cheek curving up to widest left point
        body.CubicTo(175.0f, 22.0f, 107.0f, 194.0f, 105.0f, 356.0f);
        // Upper-left cheek rising to left crown
        body.CubicTo(103.0f, 488.0f, 167.0f, 578.0f, 273.0f, 576.0f);
        // Left crown descending back to top center cleft
        body.CubicTo(327.0f, 576.0f, 367.0f, 540.0f, 419.0f, 540.0f);
        gb.AddContour(body.Finish(), false);
    }

    return gb.Build();
}

// ============================================================================
// 2. Linux Penguin / Tux (U+F17C, U+F31A, U+E712, U+F033D)
// ============================================================================
static BuiltGlyph BuildLinuxTuxGlyph() {
    GlyphBuilder gb(860);

    // Outer monochrome sitting Tux silhouette: round head, flared flippers, plump body, webbed feet
    {
        PathBuilder p;
        p.MoveTo(430.0f, 774.0f);
        // Right head down to neck/shoulder
        p.CubicTo(526.0f, 774.0f, 576.0f, 704.0f, 572.0f, 616.0f);
        p.CubicTo(570.0f, 574.0f, 578.0f, 542.0f, 606.0f, 504.0f);
        // Right flipper flaring out gracefully
        p.CubicTo(668.0f, 430.0f, 738.0f, 350.0f, 742.0f, 292.0f);
        p.CubicTo(744.0f, 260.0f, 710.0f, 250.0f, 682.0f, 276.0f);
        p.CubicTo(660.0f, 296.0f, 646.0f, 330.0f, 636.0f, 352.0f);
        // Right lower torso down to right foot
        p.CubicTo(646.0f, 260.0f, 646.0f, 178.0f, 624.0f, 128.0f);
        // Right webbed foot protruding outward
        p.CubicTo(676.0f, 114.0f, 728.0f, 84.0f, 722.0f, 44.0f);
        p.CubicTo(716.0f, 10.0f, 660.0f, 4.0f, 594.0f, 10.0f);
        p.CubicTo(532.0f, 16.0f, 476.0f, 28.0f, 446.0f, 52.0f);
        // Center bottom notch between feet
        p.LineTo(430.0f, 60.0f);
        p.LineTo(414.0f, 52.0f);
        // Left webbed foot (mirror symmetric)
        p.CubicTo(384.0f, 28.0f, 328.0f, 16.0f, 266.0f, 10.0f);
        p.CubicTo(200.0f, 4.0f, 144.0f, 10.0f, 138.0f, 44.0f);
        p.CubicTo(132.0f, 84.0f, 184.0f, 114.0f, 236.0f, 128.0f);
        // Left lower torso up to left armpit
        p.CubicTo(214.0f, 178.0f, 214.0f, 260.0f, 224.0f, 352.0f);
        // Left flipper flaring out gracefully
        p.CubicTo(214.0f, 330.0f, 200.0f, 296.0f, 178.0f, 276.0f);
        p.CubicTo(150.0f, 250.0f, 116.0f, 260.0f, 118.0f, 292.0f);
        p.CubicTo(122.0f, 350.0f, 192.0f, 430.0f, 254.0f, 504.0f);
        // Left shoulder up around head back to top
        p.CubicTo(282.0f, 542.0f, 290.0f, 574.0f, 288.0f, 616.0f);
        p.CubicTo(284.0f, 704.0f, 334.0f, 774.0f, 430.0f, 774.0f);
        gb.AddContour(p.Finish(), false);
    }

    // Large smooth white pear-shaped belly (hole)
    {
        PathBuilder belly;
        belly.MoveTo(430.0f, 492.0f);
        belly.CubicTo(524.0f, 492.0f, 586.0f, 404.0f, 586.0f, 288.0f);
        belly.CubicTo(586.0f, 168.0f, 526.0f, 96.0f, 430.0f, 96.0f);
        belly.CubicTo(334.0f, 96.0f, 274.0f, 168.0f, 274.0f, 288.0f);
        belly.CubicTo(274.0f, 404.0f, 336.0f, 492.0f, 430.0f, 492.0f);
        gb.AddContour(belly.Finish(), true);
    }

    // Expressive white penguin eyes (holes) + cute inward-looking dark pupils (solids)
    gb.AddEllipse(370.0f, 654.0f, 36.0f, 46.0f, true);
    gb.AddCircle(380.0f, 646.0f, 16.0f, false);

    gb.AddEllipse(490.0f, 654.0f, 36.0f, 46.0f, true);
    gb.AddCircle(480.0f, 646.0f, 16.0f, false);

    // Classic smiling Tux beak (hole cleanly separated from eyes above and belly below)
    {
        PathBuilder beak;
        beak.MoveTo(430.0f, 604.0f);
        beak.CubicTo(476.0f, 604.0f, 514.0f, 582.0f, 514.0f, 560.0f);
        beak.CubicTo(514.0f, 536.0f, 474.0f, 514.0f, 430.0f, 514.0f);
        beak.CubicTo(386.0f, 514.0f, 346.0f, 536.0f, 346.0f, 560.0f);
        beak.CubicTo(346.0f, 582.0f, 384.0f, 604.0f, 430.0f, 604.0f);
        gb.AddContour(beak.Finish(), true);
    }

    // Subtle dark smile cleft inside beak (solid)
    gb.AddCapsule(388.0f, 558.0f, 430.0f, 546.0f, 6.5f, false);
    gb.AddCapsule(430.0f, 546.0f, 472.0f, 558.0f, 6.5f, false);

    return gb.Build();
}

// ============================================================================
// 3. Apple / macOS Keyboard Symbols (28 codepoints)
// ============================================================================
static BuiltGlyph BuildAppleKeyboardGlyph(uint32_t cp) {
    constexpr float cy = 370.0f;
    constexpr float sw = 34.0f; // crisp ~68pt stroke weight on 1000 UPEM

    switch (cp) {
        case 0x2318: { // ⌘ Command (Place of Interest)
            GlyphBuilder gb(860);
            constexpr float cx = 430.0f;
            constexpr float d  = 168.0f; // half-distance between loop centers
            constexpr float r  = 112.0f; // loop center-line radius
            // 4 corner circular rings (outer circle + inner cutout hole) — clean, geometric macOS Command!
            // Actually, we can draw the 4 outer rings + 4 connecting rails cleanly WITHOUT inner holes overlapping rails:
            // Center square inner void sits at [cx - (d - r - sw), cx + (d - r - sw)]... wait:
            // Classic Command geometry has loops tangent to the rails: loop centers at (cx +- d, cy +- d) with radius r = d/2!
            // Wait: if rail centers are at x = cx +- (d - r) and y = cy +- (d - r):
            // Let halfBox = 98 (rails at cx +- 98, cy +- 98), loop radius r = 104, loop centers at (cx +- (98 + 104), cy +- (98 + 104)) = (cx +- 202, cy +- 202)!
            // Let's check total width: 2 * (202 + 104 + 32) = 676 (fits 860 advance with 92px margins!).
            // And each loop is a 270-degree arc (open where it meets the rails) + straight rails from -202 to +202!
            // ZERO overlapping holes, ZERO artifacts!
            constexpr float hb = 96.0f;
            constexpr float lr = 104.0f;
            constexpr float lc = hb + lr; // 200
            constexpr float hw = 32.0f;
            // 4 straight rails connecting tangent points of loops
            gb.AddCapsule(cx - lc, cy + hb, cx + lc, cy + hb, hw);
            gb.AddCapsule(cx - lc, cy - hb, cx + lc, cy - hb, hw);
            gb.AddCapsule(cx - hb, cy - lc, cx - hb, cy + lc, hw);
            gb.AddCapsule(cx + hb, cy - lc, cx + hb, cy + lc, hw);
            // 4 corner 270-degree loops (each seamlessly continues the two rails!)
            gb.AddArcStroke(cx + lc, cy + lc, lr, -90.0f, 180.0f, hw); // Top-right loop (starts bottom, sweeps right/top/left)
            gb.AddArcStroke(cx - lc, cy + lc, lr, 0.0f, 270.0f, hw);   // Top-left loop
            gb.AddArcStroke(cx - lc, cy - lc, lr, 90.0f, 360.0f, hw);  // Bottom-left loop
            gb.AddArcStroke(cx + lc, cy - lc, lr, 180.0f, 450.0f, hw); // Bottom-right loop
            return gb.Build();
        }
        case 0x2325: { // ⌥ Option
            GlyphBuilder gb(880);
            constexpr float hw = 34.0f;
            // Top-left rail -> diagonal down-right -> bottom-right rail
            gb.AddCapsule(100.0f, 590.0f, 295.0f, 590.0f, hw);
            gb.AddCapsule(295.0f, 590.0f, 565.0f, 150.0f, hw);
            gb.AddCapsule(565.0f, 150.0f, 780.0f, 150.0f, hw);
            // Top-right horizontal bar
            gb.AddCapsule(495.0f, 590.0f, 780.0f, 590.0f, hw);
            return gb.Build();
        }
        case 0x2303: { // ⌃ Control (Up Arrowhead)
            GlyphBuilder gb(760);
            constexpr float hw = 36.0f;
            gb.AddCapsule(140.0f, 320.0f, 380.0f, 620.0f, hw);
            gb.AddCapsule(380.0f, 620.0f, 620.0f, 320.0f, hw);
            return gb.Build();
        }
        case 0x21E7: // ⇧ Shift (Hollow Upward Arrow)
        case 0x21EA: { // ⇪ Caps Lock (Hollow Upward Arrow + Base Bar)
            GlyphBuilder gb(820);
            constexpr float cx = 410.0f;
            const bool isCaps = (cp == 0x21EA);
            const float baseY = isCaps ? 210.0f : 110.0f;
            const float headY = isCaps ? 415.0f : 385.0f;
            const float tipY  = 695.0f;
            const float stemW = 124.0f;
            const float headW = 285.0f;
            const float t     = 58.0f;
            // Outer solid arrow
            gb.AddPolygon({
                { cx, tipY },
                { cx + headW, headY },
                { cx + stemW, headY },
                { cx + stemW, baseY },
                { cx - stemW, baseY },
                { cx - stemW, headY },
                { cx - headW, headY }
            }, false);
            // Inner hollow cutout (clean inset polygon!)
            const float slope = (tipY - headY) / headW;
            const float tipInY = tipY - t * std::hypot(1.0f, slope);
            const float headInY = headY + t;
            const float headInW = (tipInY - headInY) / slope;
            gb.AddPolygon({
                { cx, tipInY },
                { cx + headInW, headInY },
                { cx + stemW - t, headInY },
                { cx + stemW - t, baseY + t },
                { cx - stemW + t, baseY + t },
                { cx - stemW + t, headInY },
                { cx - headInW, headInY }
            }, true);
            if (isCaps) {
                // Hollow or solid bottom rectangle bar (Apple Caps Lock uses crisp outlined bar!)
                gb.AddRoundedRectFrame(cx - stemW, 72.0f, cx + stemW, 168.0f, 16.0f, 36.0f);
            }
            return gb.Build();
        }
        case 0x232B: { // ⌫ Delete (Backward)
            GlyphBuilder gb(940);
            constexpr float xL = 85.0f, xM = 285.0f, xR = 855.0f;
            constexpr float y0 = 135.0f, y1 = 605.0f;
            constexpr float t  = 56.0f;
            // Outer pentagon pointing left
            gb.AddPolygon({
                { xL, cy }, { xM, y1 }, { xR, y1 }, { xR, y0 }, { xM, y0 }
            }, false);
            // Inner pentagon hole
            const float m = (y1 - cy) / (xM - xL);
            const float dxTip = t * std::hypot(1.0f, m) / m;
            const float xMin = xM + (t * std::hypot(1.0f, m) - t) / m;
            gb.AddPolygon({
                { xL + dxTip, cy },
                { xMin, y1 - t },
                { xR - t, y1 - t },
                { xR - t, y0 + t },
                { xMin, y0 + t }
            }, true);
            // X inside pentagon
            gb.AddCrossX(545.0f, cy, 132.0f, 30.0f, false);
            return gb.Build();
        }
        case 0x2326: { // ⌦ Forward Delete
            GlyphBuilder gb(940);
            constexpr float xL = 85.0f, xM = 655.0f, xR = 855.0f;
            constexpr float y0 = 135.0f, y1 = 605.0f;
            constexpr float t  = 56.0f;
            gb.AddPolygon({
                { xL, y1 }, { xM, y1 }, { xR, cy }, { xM, y0 }, { xL, y0 }
            }, false);
            const float m = (y1 - cy) / (xR - xM);
            const float dxTip = t * std::hypot(1.0f, m) / m;
            const float xMax = xM - (t * std::hypot(1.0f, m) - t) / m;
            gb.AddPolygon({
                { xL + t, y1 - t },
                { xMax, y1 - t },
                { xR - dxTip, cy },
                { xMax, y0 + t },
                { xL + t, y0 + t }
            }, true);
            gb.AddCrossX(395.0f, cy, 132.0f, 30.0f, false);
            return gb.Build();
        }
        case 0x238B: { // ⎋ Escape (Broken Circle with Northwest Arrow)
            GlyphBuilder gb(860);
            constexpr float cx = 445.0f, cY = 355.0f, r = 248.0f, hw = 32.0f;
            // Open circle with gap centered at 135 deg (NW)
            gb.AddArcStroke(cx, cY, r, 174.0f, 456.0f, hw);
            // Arrow from center pointing NW (135 deg) cleanly through the gap
            constexpr float ax0 = 445.0f, ay0 = 355.0f;
            constexpr float ax1 = 168.0f, ay1 = 632.0f;
            gb.AddCapsule(ax0, ay0, ax1, ay1, hw);
            gb.AddCapsule(ax1, ay1, ax1 + 124.0f, ay1, hw);
            gb.AddCapsule(ax1, ay1, ax1, ay1 - 124.0f, hw);
            return gb.Build();
        }
        case 0x23CE: { // ⏎ Return Symbol
            GlyphBuilder gb(880);
            constexpr float hw = 34.0f;
            gb.AddCapsule(745.0f, 610.0f, 745.0f, 290.0f, hw);
            gb.AddCapsule(745.0f, 290.0f, 155.0f, 290.0f, hw);
            gb.AddCapsule(155.0f, 290.0f, 325.0f, 450.0f, hw);
            gb.AddCapsule(155.0f, 290.0f, 325.0f, 130.0f, hw);
            return gb.Build();
        }
        case 0x21A9: { // ↩ Leftwards Arrow with Hook
            GlyphBuilder gb(880);
            constexpr float hw = 34.0f;
            gb.AddArcStroke(605.0f, 440.0f, 155.0f, -90.0f, 90.0f, hw);
            gb.AddCapsule(605.0f, 595.0f, 465.0f, 595.0f, hw);
            gb.AddCapsule(605.0f, 285.0f, 155.0f, 285.0f, hw);
            gb.AddCapsule(155.0f, 285.0f, 325.0f, 445.0f, hw);
            gb.AddCapsule(155.0f, 285.0f, 325.0f, 125.0f, hw);
            return gb.Build();
        }
        case 0x2305: { // ⌅ Projective (macOS Enter)
            GlyphBuilder gb(780);
            constexpr float hw = 35.0f;
            gb.AddCapsule(130.0f, 625.0f, 650.0f, 625.0f, hw);
            gb.AddCapsule(155.0f, 165.0f, 390.0f, 480.0f, hw);
            gb.AddCapsule(390.0f, 480.0f, 625.0f, 165.0f, hw);
            return gb.Build();
        }
        case 0x2324: { // ⌤ Up Arrowhead Between Two Horizontal Bars (Numpad Enter)
            GlyphBuilder gb(780);
            constexpr float hw = 34.0f;
            gb.AddCapsule(130.0f, 650.0f, 650.0f, 650.0f, hw);
            gb.AddCapsule(165.0f, 245.0f, 390.0f, 515.0f, hw);
            gb.AddCapsule(390.0f, 515.0f, 615.0f, 245.0f, hw);
            gb.AddCapsule(130.0f, 110.0f, 650.0f, 110.0f, hw);
            return gb.Build();
        }
        case 0x21E5: { // ⇥ Rightwards Arrow to Bar (Tab)
            GlyphBuilder gb(880);
            constexpr float hw = 34.0f;
            gb.AddCapsule(100.0f, cy, 650.0f, cy, hw);
            gb.AddCapsule(650.0f, cy, 480.0f, cy + 165.0f, hw);
            gb.AddCapsule(650.0f, cy, 480.0f, cy - 165.0f, hw);
            gb.AddCapsule(765.0f, 165.0f, 765.0f, 575.0f, hw);
            return gb.Build();
        }
        case 0x21E4: { // ⇤ Leftwards Arrow to Bar (Backtab)
            GlyphBuilder gb(880);
            constexpr float hw = 34.0f;
            gb.AddCapsule(115.0f, 165.0f, 115.0f, 575.0f, hw);
            gb.AddCapsule(780.0f, cy, 230.0f, cy, hw);
            gb.AddCapsule(230.0f, cy, 400.0f, cy + 165.0f, hw);
            gb.AddCapsule(230.0f, cy, 400.0f, cy - 165.0f, hw);
            return gb.Build();
        }
        case 0x21DE: { // ⇞ Upwards Arrow with Double Stroke (Page Up)
            GlyphBuilder gb(760);
            constexpr float cx = 380.0f, hw = 33.0f;
            gb.AddCapsule(cx, 100.0f, cx, 660.0f, hw);
            gb.AddCapsule(cx, 660.0f, cx - 175.0f, 485.0f, hw);
            gb.AddCapsule(cx, 660.0f, cx + 175.0f, 485.0f, hw);
            gb.AddCapsule(cx - 170.0f, 315.0f, cx + 170.0f, 315.0f, hw);
            gb.AddCapsule(cx - 170.0f, 185.0f, cx + 170.0f, 185.0f, hw);
            return gb.Build();
        }
        case 0x21DF: { // ⇟ Downwards Arrow with Double Stroke (Page Down)
            GlyphBuilder gb(760);
            constexpr float cx = 380.0f, hw = 33.0f;
            gb.AddCapsule(cx, 660.0f, cx, 100.0f, hw);
            gb.AddCapsule(cx, 100.0f, cx - 175.0f, 275.0f, hw);
            gb.AddCapsule(cx, 100.0f, cx + 175.0f, 275.0f, hw);
            gb.AddCapsule(cx - 170.0f, 425.0f, cx + 170.0f, 425.0f, hw);
            gb.AddCapsule(cx - 170.0f, 555.0f, cx + 170.0f, 555.0f, hw);
            return gb.Build();
        }
        case 0x2196: { // ↖ North West Arrow (Home)
            GlyphBuilder gb(780);
            constexpr float hw = 34.0f;
            gb.AddCapsule(630.0f, 130.0f, 165.0f, 595.0f, hw);
            gb.AddCapsule(165.0f, 595.0f, 430.0f, 595.0f, hw);
            gb.AddCapsule(165.0f, 595.0f, 165.0f, 330.0f, hw);
            return gb.Build();
        }
        case 0x2198: { // ↘ South East Arrow (End)
            GlyphBuilder gb(780);
            constexpr float hw = 34.0f;
            gb.AddCapsule(150.0f, 610.0f, 615.0f, 145.0f, hw);
            gb.AddCapsule(615.0f, 145.0f, 350.0f, 145.0f, hw);
            gb.AddCapsule(615.0f, 145.0f, 615.0f, 410.0f, hw);
            return gb.Build();
        }
        case 0x2327: { // ⌧ X in a Rectangle Box (Clear)
            GlyphBuilder gb(860);
            gb.AddRoundedRectFrame(95.0f, 115.0f, 765.0f, 625.0f, 44.0f, 56.0f);
            gb.AddCrossX(430.0f, cy, 175.0f, 30.0f, false);
            return gb.Build();
        }
        case 0x23CF: { // ⏏ Eject Symbol
            GlyphBuilder gb(820);
            constexpr float cx = 410.0f;
            gb.AddPolygon({ { cx, 665.0f }, { cx + 295.0f, 325.0f }, { cx - 295.0f, 325.0f } }, false);
            gb.AddRoundedRect(cx - 295.0f, 105.0f, cx + 295.0f, 225.0f, 24.0f, false);
            return gb.Build();
        }
        case 0x23FB: { // ⏻ Power Symbol (IEC 5009)
            GlyphBuilder gb(840);
            constexpr float cx = 420.0f, cY = 355.0f, r = 260.0f, hw = 36.0f;
            gb.AddArcStroke(cx, cY, r, 132.0f, 408.0f, hw);
            gb.AddCapsule(cx, cY + 60.0f, cx, cY + r + 55.0f, hw);
            return gb.Build();
        }
        case 0x23FC: { // ⏼ Power On-Off Symbol
            GlyphBuilder gb(840);
            constexpr float cx = 420.0f, cY = 365.0f, r = 275.0f, hw = 35.0f;
            gb.AddRing(cx, cY, r + hw, r - hw);
            gb.AddCapsule(cx, cY - 145.0f, cx, cY + 145.0f, hw);
            return gb.Build();
        }
        case 0x23FD: { // ⏽ Power On Symbol
            GlyphBuilder gb(460);
            gb.AddCapsule(230.0f, 95.0f, 230.0f, 645.0f, 40.0f);
            return gb.Build();
        }
        case 0x23FE: { // ⏾ Power Sleep Symbol (Crescent Moon)
            GlyphBuilder gb(800);
            // Smooth non-self-intersecting crescent moon (outer circle arc + inner concave bite arc)
            constexpr float cx = 425.0f, cY = 365.0f, r = 270.0f;
            // Tips at angles +65 deg and -65 deg on outer circle (moon opens to upper-right)
            // Actually classic IEC 5012 crescent opens to the right/upper-right: tips at 42 deg and -92 deg?
            // Standard macOS/IEC 5012 sleep moon faces right (concave bite on right-top):
            // Let's draw it facing right cleanly with tips at +68 deg and -68 deg!
            PathBuilder moon;
            float aTop = 68.0f * kPi / 180.0f;
            float aBot = -68.0f * kPi / 180.0f;
            Vec2 pTop{ cx + r * std::cos(aTop), cY + r * std::sin(aTop) };
            Vec2 pBot{ cx + r * std::cos(aBot), cY + r * std::sin(aBot) };
            moon.MoveTo(pTop.x, pTop.y);
            // Outer arc counter-clockwise from +68 to +292 (= -68), 6 smooth segments
            constexpr int kN = 6;
            float spanOut = (360.0f - 136.0f) * kPi / 180.0f;
            float da = spanOut / static_cast<float>(kN);
            float sec = 1.0f / std::cos(da * 0.5f);
            for (int i = 0; i < kN; ++i) {
                float t0 = aTop + da * static_cast<float>(i);
                float t1 = t0 + da;
                float tm = (t0 + t1) * 0.5f;
                moon.QuadTo(cx + r * sec * std::cos(tm), cY + r * sec * std::sin(tm),
                            cx + r * std::cos(t1),       cY + r * std::sin(t1));
            }
            // Inner concave arc returning from pBot to pTop (bowed left around x = cx - 45)
            moon.CubicTo(cx - 55.0f, cY - 190.0f, cx - 55.0f, cY + 190.0f, pTop.x, pTop.y);
            gb.AddContour(moon.Finish(), false);
            return gb.Build();
        }
        case 0x2B58: { // ⭘ Heavy Circle (Power Off)
            GlyphBuilder gb(840);
            gb.AddRing(420.0f, 365.0f, 300.0f, 224.0f);
            return gb.Build();
        }
        case 0x2423: { // ␣ Open Box (Spacebar)
            GlyphBuilder gb(840);
            constexpr float hw = 34.0f;
            gb.AddCapsule(115.0f, 255.0f, 115.0f, 80.0f, hw);
            gb.AddCapsule(115.0f, 80.0f,  725.0f, 80.0f, hw);
            gb.AddCapsule(725.0f, 80.0f,  725.0f, 255.0f, hw);
            return gb.Build();
        }
        case 0x2388: { // ⎈ Helm Symbol
            GlyphBuilder gb(860);
            constexpr float cx = 430.0f, cY = 365.0f;
            gb.AddRing(cx, cY, 215.0f, 152.0f);
            gb.AddCircle(cx, cY, 52.0f, false);
            for (int i = 0; i < 8; ++i) {
                float ang = static_cast<float>(i) * (kPi * 0.25f);
                gb.AddCapsule(cx + 40.0f * std::cos(ang), cY + 40.0f * std::sin(ang),
                              cx + 315.0f * std::cos(ang), cY + 315.0f * std::sin(ang), 24.0f);
            }
            return gb.Build();
        }
        case 0x2328: { // ⌨ Keyboard
            GlyphBuilder gb(980);
            gb.AddRoundedRectFrame(60.0f, 125.0f, 920.0f, 615.0f, 52.0f, 52.0f);
            // Row 1 (5 keys)
            for (int i = 0; i < 5; ++i) {
                float x = 165.0f + static_cast<float>(i) * 140.0f;
                gb.AddRoundedRect(x, 455.0f, x + 90.0f, 520.0f, 12.0f, false);
            }
            // Row 2 (5 keys)
            for (int i = 0; i < 5; ++i) {
                float x = 165.0f + static_cast<float>(i) * 140.0f;
                gb.AddRoundedRect(x, 345.0f, x + 90.0f, 410.0f, 12.0f, false);
            }
            // Row 3 (left key, wide spacebar, right key)
            gb.AddRoundedRect(165.0f, 225.0f, 265.0f, 290.0f, 12.0f, false);
            gb.AddRoundedRect(305.0f, 225.0f, 675.0f, 290.0f, 12.0f, false);
            gb.AddRoundedRect(715.0f, 225.0f, 815.0f, 290.0f, 12.0f, false);
            return gb.Build();
        }
        default:
            break;
    }
    (void)sw;
    return GlyphBuilder(600).Build();
}

// ============================================================================
// 4. Nintendo Controller Button Symbols (Switch Filled + Switch Outlined + DS/3DS)
// ============================================================================

// Helper: Switch shoulder button silhouette (L/R/ZL/ZR) with slanted outer-top bevel
static Contour MakeShoulderShape(float x0, float y0, float x1, float y1, bool slantLeft, float bevel) {
    float r = 68.0f;
    PathBuilder pb;
    if (slantLeft) {
        pb.MoveTo(x0 + bevel, y1);
        pb.LineTo(x1 - r, y1);
        pb.QuadTo(x1, y1, x1, y1 - r);
        pb.LineTo(x1, y0 + r);
        pb.QuadTo(x1, y0, x1 - r, y0);
        pb.LineTo(x0 + r, y0);
        pb.QuadTo(x0, y0, x0, y0 + r);
        pb.LineTo(x0, y1 - bevel);
        pb.QuadTo(x0 + bevel * 0.35f, y1, x0 + bevel, y1);
    } else {
        pb.MoveTo(x0 + r, y1);
        pb.LineTo(x1 - bevel, y1);
        pb.QuadTo(x1 - bevel * 0.35f, y1, x1, y1 - bevel);
        pb.LineTo(x1, y0 + r);
        pb.QuadTo(x1, y0, x1 - r, y0);
        pb.LineTo(x0 + r, y0);
        pb.QuadTo(x0, y0, x0, y0 + r);
        pb.LineTo(x0, y1 - r);
        pb.QuadTo(x0, y1, x0 + r, y1);
    }
    return pb.Finish();
}

static BuiltGlyph BuildNintendoFaceButton(char letter, bool filled) {
    GlyphBuilder gb(860);
    constexpr float cx = 430.0f, cy = 370.0f, r = 345.0f;
    if (filled) {
        gb.AddCircle(cx, cy, r, false);
        gb.AddCleanLetter(letter, cx, cy, 390.0f, 285.0f, true);
    } else {
        gb.AddRing(cx, cy, r, r - 64.0f);
        gb.AddCleanLetter(letter, cx, cy, 345.0f, 255.0f, false);
    }
    return gb.Build();
}

static BuiltGlyph BuildNintendoShoulderButton(const char* label, bool slantLeft, bool wide, bool filled) {
    const uint16_t adv = wide ? 980 : 900;
    GlyphBuilder gb(adv);
    const float cx = static_cast<float>(adv) * 0.5f;
    constexpr float cy = 370.0f;
    const float hw = wide ? 425.0f : 375.0f;
    const float hh = wide ? 260.0f : 235.0f;
    const float x0 = cx - hw, x1 = cx + hw;
    const float y0 = cy - hh, y1 = cy + hh;
    const float bevel = wide ? 170.0f : 155.0f;

    if (filled) {
        gb.AddContour(MakeShoulderShape(x0, y0, x1, y1, slantLeft, bevel), false);
    } else {
        gb.AddContour(MakeShoulderShape(x0, y0, x1, y1, slantLeft, bevel), false);
        constexpr float t = 58.0f;
        gb.AddContour(MakeShoulderShape(x0 + t, y0 + t, x1 - t, y1 - t, slantLeft, std::max(70.0f, bevel - t * 0.8f)), true);
    }

    const size_t len = strlen(label);
    const float textCy = cy - 12.0f;
    if (len == 1) {
        const float lh = filled ? 290.0f : 255.0f;
        const float lw = filled ? 210.0f : 185.0f;
        gb.AddCleanLetter(label[0], cx, textCy, lh, lw, filled);
    } else if (len == 2) {
        const float lh = filled ? 255.0f : 225.0f;
        const float lw = filled ? 185.0f : 165.0f;
        const float gap = filled ? 28.0f : 24.0f;
        gb.AddCleanLetter(label[0], cx - (lw + gap) * 0.5f, textCy, lh, lw, filled);
        gb.AddCleanLetter(label[1], cx + (lw + gap) * 0.5f, textCy, lh, lw, filled);
    }
    return gb.Build();
}

static BuiltGlyph BuildNintendoSideRailButton(const char* label, bool filled) {
    GlyphBuilder gb(940);
    constexpr float cx = 470.0f, cy = 370.0f;
    constexpr float x0 = 65.0f, x1 = 875.0f, y0 = 165.0f, y1 = 575.0f;
    if (filled) {
        gb.AddRoundedRect(x0, y0, x1, y1, 205.0f, false);
    } else {
        gb.AddRoundedRectFrame(x0, y0, x1, y1, 205.0f, 56.0f);
    }
    const float lh = filled ? 245.0f : 215.0f;
    const float lw = filled ? 175.0f : 155.0f;
    gb.AddCleanLetter(label[0], cx - 102.0f, cy, lh, lw, filled);
    gb.AddCleanLetter(label[1], cx + 102.0f, cy, lh, lw, filled);
    return gb.Build();
}

enum DPadDirMask : uint8_t {
    kDPadNone  = 0,
    kDPadUp    = 1 << 0,
    kDPadDown  = 1 << 1,
    kDPadLeft  = 1 << 2,
    kDPadRight = 1 << 3,
    kDPadAll   = kDPadUp | kDPadDown | kDPadLeft | kDPadRight,
};

static BuiltGlyph BuildNintendoDPad(uint8_t highlightMask, bool filledStyle) {
    GlyphBuilder gb(860);
    constexpr float cx = 430.0f, cy = 370.0f;
    constexpr float S = 335.0f; // arm outer reach
    constexpr float T = 112.0f; // arm half-width
    constexpr float W = 44.0f;  // outline wall thickness

    // Outer D-Pad cross silhouette (12-vertex non-overlapping cross)
    gb.AddCrossPlus(cx, cy, S, T, false);

    if (filledStyle && highlightMask == kDPadAll) {
        // Solid D-Pad with subtle center recessed circle
        gb.AddCircle(cx, cy, 62.0f, true);
        return gb.Build();
    }

    if (!filledStyle && highlightMask == kDPadAll) {
        // Outlined empty cross
        gb.AddCrossPlus(cx, cy, S - W, T - W, true);
        return gb.Build();
    }

    // Directional D-Pad: keep highlighted arms SOLID, hollow out the non-highlighted arms cleanly!
    // Center dot (always subtle hollow)
    gb.AddCircle(cx, cy, 48.0f, true);

    constexpr float pad = 42.0f;
    constexpr float armInStart = T + 12.0f;
    constexpr float armInEnd   = S - pad;
    constexpr float armHalfIn  = T - pad;

    if (!(highlightMask & kDPadUp)) {
        gb.AddRoundedRect(cx - armHalfIn, cy + armInStart, cx + armHalfIn, cy + armInEnd, 18.0f, true);
    }
    if (!(highlightMask & kDPadDown)) {
        gb.AddRoundedRect(cx - armHalfIn, cy - armInEnd, cx + armHalfIn, cy - armInStart, 18.0f, true);
    }
    if (!(highlightMask & kDPadLeft)) {
        gb.AddRoundedRect(cx - armInEnd, cy - armHalfIn, cx - armInStart, cy + armHalfIn, 18.0f, true);
    }
    if (!(highlightMask & kDPadRight)) {
        gb.AddRoundedRect(cx + armInStart, cy - armHalfIn, cx + armInEnd, cy + armHalfIn, 18.0f, true);
    }
    return gb.Build();
}

static BuiltGlyph BuildNintendoStick(char label, bool clickMode, bool circlePad3DS) {
    GlyphBuilder gb(860);
    constexpr float cx = 430.0f, cy = 370.0f;

    if (circlePad3DS) {
        // 3DS Circle Pad: outer bezel ring + inner smooth thumb pad with crisp recessed concentric groove
        gb.AddRing(cx, cy, 345.0f, 290.0f);
        gb.AddCircle(cx, cy, 238.0f, false);
        gb.AddCircle(cx, cy, 168.0f, true);
        gb.AddCircle(cx, cy, 126.0f, false);
        return gb.Build();
    }

    // Switch Analog Stick: outer housing ring + solid thumb cap (with optional L/R or L3/R3 cutout)
    gb.AddRing(cx, cy, 345.0f, 294.0f);
    gb.AddCircle(cx, cy, 248.0f, false);

    if (label == 0 && !clickMode) {
        // Plain stick: concentric thumb ring cutout
        gb.AddCircle(cx, cy, 138.0f, true);
        gb.AddCircle(cx, cy, 78.0f, false);
    } else if (label == 0 && clickMode) {
        // Stick click: concentric press target + distinct downward click indicator arc below housing
        gb.AddCircle(cx, cy, 145.0f, true);
        gb.AddCircle(cx, cy, 70.0f, false);
        gb.AddArcStroke(cx, cy - 16.0f, 388.0f, -124.0f, -56.0f, 22.0f);
    } else if (!clickMode) {
        // L-Stick or R-Stick
        gb.AddCleanLetter(label, cx, cy, 290.0f, 205.0f, true);
    } else {
        // L3 or R3
        gb.AddCleanLetter(label, cx - 84.0f, cy, 225.0f, 145.0f, true);
        gb.AddCleanLetter('3',   cx + 84.0f, cy, 225.0f, 145.0f, true);
    }
    return gb.Build();
}

static BuiltGlyph BuildNintendoHomeButton() {
    GlyphBuilder gb(860);
    constexpr float cx = 430.0f, cy = 370.0f;
    // Filled circle + crisp cutout house icon (single non-overlapping polygon!)
    gb.AddCircle(cx, cy, 345.0f, false);
    gb.AddPolygon({
        { cx,           cy + 205.0f }, // roof apex
        { cx + 215.0f,  cy + 20.0f  }, // right eave
        { cx + 150.0f,  cy + 20.0f  }, // right wall top
        { cx + 150.0f,  cy - 175.0f }, // right wall bottom
        { cx + 48.0f,   cy - 175.0f }, // door right
        { cx + 48.0f,   cy - 52.0f  }, // door top right
        { cx - 48.0f,   cy - 52.0f  }, // door top left
        { cx - 48.0f,   cy - 175.0f }, // door left
        { cx - 150.0f,  cy - 175.0f }, // left wall bottom
        { cx - 150.0f,  cy + 20.0f  }, // left wall top
        { cx - 215.0f,  cy + 20.0f  }  // left eave
    }, true);
    return gb.Build();
}

static BuiltGlyph BuildNintendoCaptureButton() {
    GlyphBuilder gb(860);
    constexpr float cx = 430.0f, cy = 370.0f;
    // Iconic Switch Capture button: solid rounded square with crisp circular cutout inside
    gb.AddRoundedRect(100.0f, 40.0f, 760.0f, 700.0f, 92.0f, false);
    gb.AddCircle(cx, cy, 185.0f, true);
    return gb.Build();
}

static BuiltGlyph BuildNintendoJoyCon(bool isLeft, bool isDual) {
    if (isDual) {
        GlyphBuilder gb(920);
        // Left Joy-Con
        {
            PathBuilder p;
            p.MoveTo(405.0f, 710.0f);
            p.LineTo(245.0f, 710.0f);
            p.QuadTo(95.0f, 710.0f, 95.0f, 540.0f);
            p.LineTo(95.0f, 200.0f);
            p.QuadTo(95.0f, 30.0f, 245.0f, 30.0f);
            p.LineTo(405.0f, 30.0f);
            gb.AddContour(p.Finish(), false);
            gb.AddCircle(255.0f, 520.0f, 68.0f, true);
            gb.AddCircle(255.0f, 345.0f, 24.0f, true);
            gb.AddCircle(255.0f, 245.0f, 24.0f, true);
            gb.AddCircle(205.0f, 295.0f, 24.0f, true);
            gb.AddCircle(305.0f, 295.0f, 24.0f, true);
        }
        // Right Joy-Con
        {
            PathBuilder p;
            p.MoveTo(515.0f, 710.0f);
            p.LineTo(675.0f, 710.0f);
            p.QuadTo(825.0f, 710.0f, 825.0f, 540.0f);
            p.LineTo(825.0f, 200.0f);
            p.QuadTo(825.0f, 30.0f, 675.0f, 30.0f);
            p.LineTo(515.0f, 30.0f);
            gb.AddContour(p.Finish(), false);
            gb.AddCircle(665.0f, 560.0f, 24.0f, true);
            gb.AddCircle(665.0f, 460.0f, 24.0f, true);
            gb.AddCircle(615.0f, 510.0f, 24.0f, true);
            gb.AddCircle(715.0f, 510.0f, 24.0f, true);
            gb.AddCircle(665.0f, 300.0f, 68.0f, true);
        }
        return gb.Build();
    }

    GlyphBuilder gb(560);
    if (isLeft) {
        PathBuilder p;
        p.MoveTo(445.0f, 725.0f);
        p.LineTo(275.0f, 725.0f);
        p.QuadTo(115.0f, 725.0f, 115.0f, 545.0f);
        p.LineTo(115.0f, 195.0f);
        p.QuadTo(115.0f, 15.0f, 275.0f, 15.0f);
        p.LineTo(445.0f, 15.0f);
        gb.AddContour(p.Finish(), false);
        // Minus bar + stick + 4 directional dots
        gb.AddRect(320.0f, 635.0f, 395.0f, 665.0f, true);
        gb.AddCircle(280.0f, 515.0f, 74.0f, true);
        gb.AddCircle(280.0f, 335.0f, 28.0f, true);
        gb.AddCircle(280.0f, 215.0f, 28.0f, true);
        gb.AddCircle(220.0f, 275.0f, 28.0f, true);
        gb.AddCircle(340.0f, 275.0f, 28.0f, true);
    } else {
        PathBuilder p;
        p.MoveTo(115.0f, 725.0f);
        p.LineTo(285.0f, 725.0f);
        p.QuadTo(445.0f, 725.0f, 445.0f, 545.0f);
        p.LineTo(445.0f, 195.0f);
        p.QuadTo(445.0f, 15.0f, 285.0f, 15.0f);
        p.LineTo(115.0f, 15.0f);
        gb.AddContour(p.Finish(), false);
        // Plus sign + 4 face buttons + lower stick
        gb.AddCrossPlus(195.0f, 650.0f, 42.0f, 14.0f, true);
        gb.AddCircle(280.0f, 565.0f, 28.0f, true);
        gb.AddCircle(280.0f, 445.0f, 28.0f, true);
        gb.AddCircle(220.0f, 505.0f, 28.0f, true);
        gb.AddCircle(340.0f, 505.0f, 28.0f, true);
        gb.AddCircle(280.0f, 285.0f, 74.0f, true);
    }
    return gb.Build();
}

static BuiltGlyph BuildNintendoProController() {
    GlyphBuilder gb(1020);
    // Clean symmetric gamepad silhouette with ergonomic curved grips
    PathBuilder p;
    p.MoveTo(510.0f, 640.0f);
    p.LineTo(710.0f, 640.0f);
    p.CubicTo(845.0f, 640.0f, 925.0f, 540.0f, 945.0f, 360.0f);
    p.CubicTo(962.0f, 200.0f, 912.0f, 80.0f, 825.0f, 80.0f);
    p.CubicTo(758.0f, 80.0f, 718.0f, 165.0f, 675.0f, 245.0f);
    p.LineTo(345.0f, 245.0f);
    p.CubicTo(302.0f, 165.0f, 262.0f, 80.0f, 195.0f, 80.0f);
    p.CubicTo(108.0f, 80.0f, 58.0f, 200.0f, 75.0f, 360.0f);
    p.CubicTo(95.0f, 540.0f, 175.0f, 640.0f, 310.0f, 640.0f);
    gb.AddContour(p.Finish(), false);

    // Left stick (upper-left) & D-Pad (lower-left)
    gb.AddCircle(295.0f, 470.0f, 64.0f, true);
    gb.AddCrossPlus(390.0f, 335.0f, 62.0f, 22.0f, true);
    // Right face buttons (upper-right) & Right stick (lower-right)
    gb.AddCircle(725.0f, 520.0f, 26.0f, true);
    gb.AddCircle(725.0f, 420.0f, 26.0f, true);
    gb.AddCircle(675.0f, 470.0f, 26.0f, true);
    gb.AddCircle(775.0f, 470.0f, 26.0f, true);
    gb.AddCircle(630.0f, 335.0f, 58.0f, true);
    return gb.Build();
}

static BuiltGlyph BuildNintendoGlyph(uint32_t cp) {
    switch (cp) {
        // Switch Filled & DS/3DS Face Buttons
        case 0xE0E0: case 0xE000: return BuildNintendoFaceButton('A', true);
        case 0xE0E1: case 0xE001: return BuildNintendoFaceButton('B', true);
        case 0xE0E2: case 0xE002: return BuildNintendoFaceButton('X', true);
        case 0xE0E3: case 0xE003: return BuildNintendoFaceButton('Y', true);

        // Switch Filled Shoulders / Triggers / Side Rails
        case 0xE0E4: case 0xE004: return BuildNintendoShoulderButton("L",  true,  false, true);
        case 0xE0E5: case 0xE005: return BuildNintendoShoulderButton("R",  false, false, true);
        case 0xE0E6:              return BuildNintendoShoulderButton("ZL", true,  true,  true);
        case 0xE0E7:              return BuildNintendoShoulderButton("ZR", false, true,  true);
        case 0xE0E8:              return BuildNintendoSideRailButton("SL", true);
        case 0xE0E9:              return BuildNintendoSideRailButton("SR", true);

        // Switch Filled D-Pad & DS/3DS D-Pad
        case 0xE0EA: case 0xE006: return BuildNintendoDPad(kDPadAll,   true);
        case 0xE0EB: case 0xE079: return BuildNintendoDPad(kDPadUp,    true);
        case 0xE0EC: case 0xE07A: return BuildNintendoDPad(kDPadDown,  true);
        case 0xE0ED: case 0xE07B: return BuildNintendoDPad(kDPadLeft,  true);
        case 0xE0EE: case 0xE07C: return BuildNintendoDPad(kDPadRight, true);
        case 0xE07D:              return BuildNintendoDPad(kDPadUp | kDPadDown, true);
        case 0xE07E:              return BuildNintendoDPad(kDPadLeft | kDPadRight, true);

        // Switch Plus / Minus / Circled Plus / Circled Minus
        case 0xE0EF: { // +
            GlyphBuilder gb(820);
            gb.AddCrossPlus(410.0f, 370.0f, 285.0f, 92.0f, false);
            return gb.Build();
        }
        case 0xE0F0: { // -
            GlyphBuilder gb(820);
            gb.AddRoundedRect(125.0f, 278.0f, 695.0f, 462.0f, 42.0f, false);
            return gb.Build();
        }
        case 0xE0F1: { // Filled (+)
            GlyphBuilder gb(860);
            gb.AddCircle(430.0f, 370.0f, 345.0f, false);
            gb.AddCrossPlus(430.0f, 370.0f, 195.0f, 58.0f, true);
            return gb.Build();
        }
        case 0xE0F2: { // Filled (-)
            GlyphBuilder gb(860);
            gb.AddCircle(430.0f, 370.0f, 345.0f, false);
            gb.AddRoundedRect(235.0f, 312.0f, 625.0f, 428.0f, 26.0f, true);
            return gb.Build();
        }

        // Switch System Buttons
        case 0xE0F3: { // Power button
            GlyphBuilder gb(860);
            gb.AddCircle(430.0f, 370.0f, 345.0f, false);
            gb.AddArcStroke(430.0f, 355.0f, 160.0f, 132.0f, 408.0f, 30.0f, true);
            gb.AddCapsule(430.0f, 395.0f, 430.0f, 560.0f, 30.0f, true);
            return gb.Build();
        }
        case 0xE0F4: case 0xE073: return BuildNintendoHomeButton();
        case 0xE0F5:              return BuildNintendoCaptureButton();

        // Analog Sticks & 3DS Circle Pad
        case 0xE100: return BuildNintendoStick(0,   false, false);
        case 0xE101: return BuildNintendoStick('L', false, false);
        case 0xE102: return BuildNintendoStick('R', false, false);
        case 0xE103: return BuildNintendoStick(0,   true,  false);
        case 0xE104: return BuildNintendoStick('L', true,  false);
        case 0xE105: return BuildNintendoStick('R', true,  false);
        case 0xE077: return BuildNintendoStick(0,   false, true);

        // Joy-Con & Pro Controller silhouettes
        case 0xE121: return BuildNintendoJoyCon(true,  false);
        case 0xE122: return BuildNintendoJoyCon(false, false);
        case 0xE123: return BuildNintendoJoyCon(true,  true);
        case 0xE124: return BuildNintendoProController();

        // Switch Outlined Face / Shoulders / Triggers / Side Rails
        case 0xE0A0: return BuildNintendoFaceButton('A', false);
        case 0xE0A1: return BuildNintendoFaceButton('B', false);
        case 0xE0A2: return BuildNintendoFaceButton('X', false);
        case 0xE0A3: return BuildNintendoFaceButton('Y', false);
        case 0xE0A4: return BuildNintendoShoulderButton("L",  true,  false, false);
        case 0xE0A5: return BuildNintendoShoulderButton("R",  false, false, false);
        case 0xE0A6: return BuildNintendoShoulderButton("ZL", true,  true,  false);
        case 0xE0A7: return BuildNintendoShoulderButton("ZR", false, true,  false);
        case 0xE0A8: return BuildNintendoSideRailButton("SL", false);
        case 0xE0A9: return BuildNintendoSideRailButton("SR", false);

        // Switch Outlined D-Pad
        case 0xE0AA: return BuildNintendoDPad(kDPadAll,   false);
        case 0xE0AB: return BuildNintendoDPad(kDPadUp,    false);
        case 0xE0AC: return BuildNintendoDPad(kDPadDown,  false);
        case 0xE0AD: return BuildNintendoDPad(kDPadLeft,  false);
        case 0xE0AE: return BuildNintendoDPad(kDPadRight, false);
        case 0xE0AF: return BuildNintendoDPad(kDPadUp | kDPadDown, false);
        case 0xE0B0: return BuildNintendoDPad(kDPadLeft | kDPadRight, false);

        // Switch Outlined (+) / (-)
        case 0xE0B5: {
            GlyphBuilder gb(860);
            gb.AddRing(430.0f, 370.0f, 345.0f, 281.0f);
            gb.AddCrossPlus(430.0f, 370.0f, 175.0f, 52.0f, false);
            return gb.Build();
        }
        case 0xE0B6: {
            GlyphBuilder gb(860);
            gb.AddRing(430.0f, 370.0f, 345.0f, 281.0f);
            gb.AddRoundedRect(255.0f, 318.0f, 605.0f, 422.0f, 24.0f, false);
            return gb.Build();
        }
        default:
            break;
    }
    return GlyphBuilder(860).Build();
}

// ============================================================================
// SFNT Big-Endian Binary Writer
// ============================================================================
static void PutU8(std::vector<uint8_t>& b, uint8_t v) { b.push_back(v); }
static void PutU16(std::vector<uint8_t>& b, uint16_t v) {
    b.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    b.push_back(static_cast<uint8_t>(v & 0xFF));
}
static void PutS16(std::vector<uint8_t>& b, int16_t v) { PutU16(b, static_cast<uint16_t>(v)); }
static void PutU32(std::vector<uint8_t>& b, uint32_t v) {
    b.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
    b.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    b.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    b.push_back(static_cast<uint8_t>(v & 0xFF));
}
static uint16_t ReadBE16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | static_cast<uint16_t>(p[1]));
}
static int16_t ReadBES16(const uint8_t* p) noexcept {
    return static_cast<int16_t>(ReadBE16(p));
}
static uint32_t ReadBE32(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8)  |
           static_cast<uint32_t>(p[3]);
}
static constexpr uint32_t MakeTagBE(char a, char b, char c, char d) noexcept {
    return (static_cast<uint32_t>(static_cast<uint8_t>(a)) << 24) |
           (static_cast<uint32_t>(static_cast<uint8_t>(b)) << 16) |
           (static_cast<uint32_t>(static_cast<uint8_t>(c)) << 8)  |
           static_cast<uint32_t>(static_cast<uint8_t>(d));
}
static void WriteBE16At(std::vector<uint8_t>& b, size_t off, uint16_t v) noexcept {
    b[off + 0] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    b[off + 1] = static_cast<uint8_t>(v & 0xFFu);
}
static void WriteU32At(std::vector<uint8_t>& b, size_t off, uint32_t v) {
    b[off + 0] = static_cast<uint8_t>((v >> 24) & 0xFF);
    b[off + 1] = static_cast<uint8_t>((v >> 16) & 0xFF);
    b[off + 2] = static_cast<uint8_t>((v >> 8) & 0xFF);
    b[off + 3] = static_cast<uint8_t>(v & 0xFF);
}
static uint32_t CalcTableChecksum(const uint8_t* data, size_t n) noexcept {
    uint32_t sum = 0;
    for (size_t i = 0; i < n; i += 4) {
        uint32_t w = 0;
        for (size_t j = 0; j < 4; ++j) {
            w <<= 8;
            if (i + j < n) w |= data[i + j];
        }
        sum += w;
    }
    return sum;
}
static uint32_t CalcTableChecksum(const std::vector<uint8_t>& data) {
    return CalcTableChecksum(data.data(), data.size());
}

struct EncodedGlyphMeta {
    int16_t  xMin = 0;
    int16_t  yMin = 0;
    int16_t  xMax = 0;
    int16_t  yMax = 0;
    uint16_t advance = 860;
    int16_t  lsb = 0;
    uint16_t pointCount = 0;
    uint16_t contourCount = 0;
    std::vector<uint8_t> glyfBytes;
};

static EncodedGlyphMeta EncodeSimpleGlyph(const BuiltGlyph& g) {
    EncodedGlyphMeta meta{};
    meta.advance = g.advanceWidth;

    if (g.contours.empty()) {
        return meta;
    }

    struct IntPt {
        int16_t x;
        int16_t y;
        bool    onCurve;
    };

    std::vector<IntPt> pts;
    std::vector<uint16_t> endPts;
    int16_t xMin = 32767, yMin = 32767, xMax = -32768, yMax = -32768;

    for (const auto& c : g.contours) {
        if (c.size() < 3) continue;
        for (const auto& p : c) {
            int16_t ix = static_cast<int16_t>(std::clamp(std::lround(p.x), -16000L, 16000L));
            int16_t iy = static_cast<int16_t>(std::clamp(std::lround(p.y), -16000L, 16000L));
            xMin = std::min(xMin, ix);
            yMin = std::min(yMin, iy);
            xMax = std::max(xMax, ix);
            yMax = std::max(yMax, iy);
            pts.push_back({ ix, iy, p.onCurve });
        }
        endPts.push_back(static_cast<uint16_t>(pts.size() - 1));
    }

    if (pts.empty() || endPts.empty()) {
        return meta;
    }

    meta.xMin = xMin;
    meta.yMin = yMin;
    meta.xMax = xMax;
    meta.yMax = yMax;
    meta.lsb  = xMin;
    meta.pointCount   = static_cast<uint16_t>(pts.size());
    meta.contourCount = static_cast<uint16_t>(endPts.size());

    auto& out = meta.glyfBytes;
    PutS16(out, static_cast<int16_t>(endPts.size()));
    PutS16(out, xMin);
    PutS16(out, yMin);
    PutS16(out, xMax);
    PutS16(out, yMax);
    for (uint16_t ep : endPts) PutU16(out, ep);
    PutU16(out, 0); // instructionLength = 0

    // Encode flags + 16-bit deltas (with X_IS_SAME / Y_IS_SAME for zero deltas)
    std::vector<uint8_t> flags;
    std::vector<uint8_t> xBytes;
    std::vector<uint8_t> yBytes;
    flags.reserve(pts.size());
    xBytes.reserve(pts.size() * 2);
    yBytes.reserve(pts.size() * 2);

    int16_t prevX = 0, prevY = 0;
    for (const auto& p : pts) {
        int16_t dx = static_cast<int16_t>(p.x - prevX);
        int16_t dy = static_cast<int16_t>(p.y - prevY);
        prevX = p.x;
        prevY = p.y;

        uint8_t f = p.onCurve ? 0x01u : 0x00u;
        if (dx == 0) {
            f |= 0x10u; // X_IS_SAME_OR_POSITIVE_X_SHORT_VECTOR (with X_SHORT=0 -> dx=0)
        } else {
            PutS16(xBytes, dx);
        }
        if (dy == 0) {
            f |= 0x20u; // Y_IS_SAME_OR_POSITIVE_Y_SHORT_VECTOR (with Y_SHORT=0 -> dy=0)
        } else {
            PutS16(yBytes, dy);
        }
        flags.push_back(f);
    }

    out.insert(out.end(), flags.begin(), flags.end());
    out.insert(out.end(), xBytes.begin(), xBytes.end());
    out.insert(out.end(), yBytes.begin(), yBytes.end());
    while ((out.size() & 3u) != 0u) out.push_back(0);
    return meta;
}

static std::vector<uint8_t> BuildCmapFormat4(const std::map<uint32_t, uint16_t>& cpToGid) {
    struct Seg {
        uint16_t start;
        uint16_t end;
        uint16_t delta;
    };
    std::vector<Seg> segs;
    for (const auto& kv : cpToGid) {
        if (kv.first >= 0xFFFFu || kv.second == 0u) continue;
        uint16_t cp = static_cast<uint16_t>(kv.first);
        uint16_t gid = kv.second;
        uint16_t delta = static_cast<uint16_t>((static_cast<int32_t>(gid) - static_cast<int32_t>(cp)) & 0xFFFF);
        if (!segs.empty() && segs.back().end + 1 == cp && segs.back().delta == delta) {
            segs.back().end = cp;
        } else {
            segs.push_back({ cp, cp, delta });
        }
    }
    // Mandatory sentinel segment 0xFFFF
    segs.push_back({ 0xFFFFu, 0xFFFFu, 1u });

    const uint16_t segCount = static_cast<uint16_t>(segs.size());
    const uint16_t segCountX2 = static_cast<uint16_t>(segCount * 2u);
    uint16_t pow2 = 1;
    uint16_t entrySelector = 0;
    while (static_cast<uint32_t>(pow2) * 2u <= segCount) {
        pow2 = static_cast<uint16_t>(pow2 * 2u);
        ++entrySelector;
    }
    const uint16_t searchRange = static_cast<uint16_t>(pow2 * 2u);
    const uint16_t rangeShift  = static_cast<uint16_t>(segCountX2 - searchRange);

    std::vector<uint8_t> t;
    const uint16_t totalLen = static_cast<uint16_t>(16u + static_cast<uint32_t>(segCount) * 8u);
    PutU16(t, 4u);            // format
    PutU16(t, totalLen);      // length
    PutU16(t, 0u);            // language
    PutU16(t, segCountX2);
    PutU16(t, searchRange);
    PutU16(t, entrySelector);
    PutU16(t, rangeShift);
    for (const auto& s : segs) PutU16(t, s.end);
    PutU16(t, 0u); // reservedPad
    for (const auto& s : segs) PutU16(t, s.start);
    for (const auto& s : segs) PutU16(t, s.delta);
    for (size_t i = 0; i < segs.size(); ++i) PutU16(t, 0u); // idRangeOffset = 0
    return t;
}

static bool BuildCmapFormat4Compact(const std::map<uint32_t, uint16_t>& cpToGid, std::vector<uint8_t>& out) {
    out.clear();
    struct DeltaRun {
        uint16_t start;
        uint16_t end;
        uint16_t delta;
    };
    std::vector<DeltaRun> runs;
    for (const auto& kv : cpToGid) {
        if (kv.first >= 0xFFFFu || kv.second == 0u) continue;
        const uint16_t cp    = static_cast<uint16_t>(kv.first);
        const uint16_t gid   = kv.second;
        const uint16_t delta = static_cast<uint16_t>((static_cast<int32_t>(gid) - static_cast<int32_t>(cp)) & 0xFFFF);
        if (!runs.empty() && runs.back().end + 1u == cp && runs.back().delta == delta) {
            runs.back().end = cp;
        } else {
            runs.push_back({ cp, cp, delta });
        }
    }

    const size_t pureSegCount = runs.size() + 1u;
    if (16u + pureSegCount * 8u <= 65535u) {
        out = BuildCmapFormat4(cpToGid);
        return true;
    }

    // Compact glyphIdArray packing for large CJK fonts (e.g. malgun.ttf with 28K+ BMP glyphs).
    // Progressively widen gap merging tolerance so large CJK/Unicode fonts always fit in <= 65535 bytes!
    struct OutSeg {
        uint16_t start      = 0;
        uint16_t end        = 0;
        uint16_t delta      = 0;
        bool     useArray   = false;
        uint32_t arrayStart = 0;
    };

    static constexpr uint32_t kMaxGapTiers[] = { 3u, 8u, 16u, 32u };
    for (uint32_t maxGap : kMaxGapTiers) {
        std::vector<OutSeg> segs;
        std::vector<uint16_t> glyphIdArray;

        size_t i = 0;
        while (i < runs.size()) {
            const uint32_t runLen = static_cast<uint32_t>(runs[i].end - runs[i].start) + 1u;
            if (runLen >= 5u) {
                segs.push_back({ runs[i].start, runs[i].end, runs[i].delta, false, 0u });
                ++i;
                continue;
            }
            size_t j = i;
            while (j + 1u < runs.size()) {
                const uint32_t nextLen = static_cast<uint32_t>(runs[j + 1u].end - runs[j + 1u].start) + 1u;
                const uint32_t gap = static_cast<uint32_t>(runs[j + 1u].start) - static_cast<uint32_t>(runs[j].end) - 1u;
                if (nextLen >= 5u || gap > maxGap) break;
                ++j;
            }
            if (j == i) {
                segs.push_back({ runs[i].start, runs[i].end, runs[i].delta, false, 0u });
                ++i;
                continue;
            }
            OutSeg seg{};
            seg.start      = runs[i].start;
            seg.end        = runs[j].end;
            seg.delta      = 0u;
            seg.useArray   = true;
            seg.arrayStart = static_cast<uint32_t>(glyphIdArray.size());
            const uint32_t span = static_cast<uint32_t>(seg.end - seg.start) + 1u;
            glyphIdArray.resize(seg.arrayStart + span, 0u);
            for (size_t k = i; k <= j; ++k) {
                for (uint32_t cp = runs[k].start; cp <= runs[k].end; ++cp) {
                    const uint16_t gid = static_cast<uint16_t>((cp + runs[k].delta) & 0xFFFFu);
                    glyphIdArray[seg.arrayStart + (cp - seg.start)] = gid;
                }
            }
            segs.push_back(seg);
            i = j + 1u;
        }

        segs.push_back({ 0xFFFFu, 0xFFFFu, 1u, false, 0u });

        const size_t totalBytes = 16u + segs.size() * 8u + glyphIdArray.size() * 2u;
        if (totalBytes > 65535u) {
            continue;
        }

        const uint16_t segCount   = static_cast<uint16_t>(segs.size());
        const uint16_t segCountX2 = static_cast<uint16_t>(segCount * 2u);
        uint16_t pow2 = 1u;
        uint16_t entrySelector = 0u;
        while (static_cast<uint32_t>(pow2) * 2u <= segCount) {
            pow2 = static_cast<uint16_t>(pow2 * 2u);
            ++entrySelector;
        }
        const uint16_t searchRange = static_cast<uint16_t>(pow2 * 2u);
        const uint16_t rangeShift  = static_cast<uint16_t>(segCountX2 - searchRange);

        out.clear();
        out.reserve(totalBytes);
        PutU16(out, 4u);
        PutU16(out, static_cast<uint16_t>(totalBytes));
        PutU16(out, 0u);
        PutU16(out, segCountX2);
        PutU16(out, searchRange);
        PutU16(out, entrySelector);
        PutU16(out, rangeShift);
        for (const auto& s : segs) PutU16(out, s.end);
        PutU16(out, 0u);
        for (const auto& s : segs) PutU16(out, s.start);
        for (const auto& s : segs) PutU16(out, s.delta);
        bool rangeOffsetOk = true;
        for (size_t idx = 0; idx < segs.size(); ++idx) {
            if (!segs[idx].useArray) {
                PutU16(out, 0u);
            } else {
                const uint32_t ro = static_cast<uint32_t>((segs.size() - idx) * 2u + segs[idx].arrayStart * 2u);
                if (ro > 65535u) {
                    rangeOffsetOk = false;
                    break;
                }
                PutU16(out, static_cast<uint16_t>(ro));
            }
        }
        if (!rangeOffsetOk) {
            out.clear();
            continue;
        }
        for (uint16_t g : glyphIdArray) PutU16(out, g);
        return true;
    }

    out.clear();
    return false;
}

static std::vector<uint8_t> BuildCmapFormat12(const std::map<uint32_t, uint16_t>& cpToGid) {
    struct Grp {
        uint32_t startCp;
        uint32_t endCp;
        uint32_t startGid;
    };
    std::vector<Grp> grps;
    for (const auto& kv : cpToGid) {
        uint32_t cp = kv.first;
        uint32_t gid = kv.second;
        if (!grps.empty() &&
            grps.back().endCp + 1 == cp &&
            grps.back().startGid + (cp - grps.back().startCp) == gid) {
            grps.back().endCp = cp;
        } else {
            grps.push_back({ cp, cp, gid });
        }
    }

    std::vector<uint8_t> t;
    const uint32_t totalLen = 16u + static_cast<uint32_t>(grps.size()) * 12u;
    PutU16(t, 12u); // format
    PutU16(t, 0u);  // reserved
    PutU32(t, totalLen);
    PutU32(t, 0u);  // language
    PutU32(t, static_cast<uint32_t>(grps.size()));
    for (const auto& g : grps) {
        PutU32(t, g.startCp);
        PutU32(t, g.endCp);
        PutU32(t, g.startGid);
    }
    return t;
}

static std::vector<uint8_t> BuildNameTable() {
    struct NameRec {
        uint16_t nameId;
        std::wstring text;
    };
    const std::vector<NameRec> recs = {
        { 0,  L"Copyright (c) 2026-2027 sky923 (saeot). Original vector outlines." },
        { 1,  L"Saeot Symbols" },
        { 2,  L"Regular" },
        { 3,  L"SaeotSymbols-Regular-1.75" },
        { 4,  L"Saeot Symbols" },
        { 5,  L"Version 1.75" },
        { 6,  L"SaeotSymbols-Regular" },
        { 16, L"Saeot Symbols" },
        { 17, L"Regular" },
    };

    std::vector<uint8_t> strStorage;
    struct EncRec {
        uint16_t platformId;
        uint16_t encodingId;
        uint16_t languageId;
        uint16_t nameId;
        uint16_t length;
        uint16_t offset;
    };
    std::vector<EncRec> records;

    for (const auto& r : recs) {
        uint16_t off = static_cast<uint16_t>(strStorage.size());
        for (wchar_t ch : r.text) {
            PutU16(strStorage, static_cast<uint16_t>(ch));
        }
        uint16_t len = static_cast<uint16_t>(strStorage.size() - off);
        records.push_back({ 3u, 1u, 0x0409u, r.nameId, len, off }); // Windows Unicode BMP English-US
    }

    std::vector<uint8_t> t;
    const uint16_t count = static_cast<uint16_t>(records.size());
    const uint16_t stringOffset = static_cast<uint16_t>(6u + count * 12u);
    PutU16(t, 0u); // format
    PutU16(t, count);
    PutU16(t, stringOffset);
    for (const auto& rec : records) {
        PutU16(t, rec.platformId);
        PutU16(t, rec.encodingId);
        PutU16(t, rec.languageId);
        PutU16(t, rec.nameId);
        PutU16(t, rec.length);
        PutU16(t, rec.offset);
    }
    t.insert(t.end(), strStorage.begin(), strStorage.end());
    return t;
}

static bool IsFontRegisteredInGdiSession(const wchar_t* familyName) {
    struct Probe {
        bool found = false;
    } probe{};

    auto enumProc = [](const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM lp) -> int {
        auto* p = reinterpret_cast<Probe*>(lp);
        p->found = true;
        return 0; // stop immediately
    };

    HDC hdc = GetDC(nullptr);
    if (!hdc) return false;
    LOGFONTW lf{};
    lf.lfCharSet = DEFAULT_CHARSET;
    wcsncpy_s(lf.lfFaceName, familyName, _TRUNCATE);
    EnumFontFamiliesExW(hdc, &lf, enumProc, reinterpret_cast<LPARAM>(&probe), 0);
    ReleaseDC(nullptr, hdc);
    return probe.found;
}

static bool ContainsCaseInsensitiveW(const std::wstring& hay, const std::wstring& needle) {
    if (needle.empty()) return true;
    auto it = std::search(
        hay.begin(), hay.end(),
        needle.begin(), needle.end(),
        [](wchar_t a, wchar_t b) { return towlower(a) == towlower(b); });
    return it != hay.end();
}

static std::vector<std::wstring> ParseRegMultiSz(const std::vector<wchar_t>& buf) {
    std::vector<std::wstring> out;
    size_t i = 0;
    while (i < buf.size() && buf[i] != L'\0') {
        size_t start = i;
        while (i < buf.size() && buf[i] != L'\0') ++i;
        out.emplace_back(buf.data() + start, i - start);
        if (i < buf.size()) ++i;
    }
    return out;
}

static std::vector<wchar_t> SerializeRegMultiSz(const std::vector<std::wstring>& lines) {
    std::vector<wchar_t> out;
    for (const auto& s : lines) {
        if (s.empty()) continue;
        out.insert(out.end(), s.begin(), s.end());
        out.push_back(L'\0');
    }
    out.push_back(L'\0');
    if (out.size() == 1) out.push_back(L'\0');
    return out;
}

static bool UpdateFontLinkSystemLink(const std::wstring& fontPath, bool enable) {
    HKEY hLink = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kRegFontLinkPath, 0, KEY_READ | KEY_WRITE, &hLink) != ERROR_SUCCESS) {
        return false; // Standard user (not elevated) -> clean no-op
    }

    if (enable) {
        // Only append to EXISTING core UI/text font links; never create new keys and never touch icon fonts!
        static constexpr const wchar_t* kTargetFonts[] = {
            L"Segoe UI",
            L"Malgun Gothic",
            L"Yu Gothic UI",
            L"Microsoft YaHei UI",
            L"Microsoft JhengHei UI",
            L"Arial",
            L"Calibri",
            L"Consolas",
            L"Cascadia Mono",
            L"Cascadia Code",
            L"Tahoma",
            L"Verdana",
            L"Times New Roman",
            L"Meiryo",
            L"MS UI Gothic",
            L"Gulim",
            L"Dotum"
        };
        const std::wstring desiredEntry = fontPath + L",Saeot Symbols";

        for (const wchar_t* fontName : kTargetFonts) {
            DWORD type = 0;
            DWORD bytes = 0;
            if (RegQueryValueExW(hLink, fontName, nullptr, &type, nullptr, &bytes) != ERROR_SUCCESS ||
                type != REG_MULTI_SZ || bytes < sizeof(wchar_t)) {
                continue;
            }
            std::vector<wchar_t> raw(bytes / sizeof(wchar_t) + 2, L'\0');
            if (RegQueryValueExW(hLink, fontName, nullptr, &type, reinterpret_cast<LPBYTE>(raw.data()), &bytes) != ERROR_SUCCESS) {
                continue;
            }
            auto lines = ParseRegMultiSz(raw);
            bool changed = false;
            bool hasExactBeforeSeguiSym = false;
            std::vector<std::wstring> updated;
            updated.reserve(lines.size() + 1);
            bool inserted = false;
            for (const auto& line : lines) {
                if (ContainsCaseInsensitiveW(line, kSaeotSymbolsFileName)) {
                    changed = true;
                    continue;
                }
                if (!inserted && ContainsCaseInsensitiveW(line, L"seguisym.ttf")) {
                    updated.push_back(desiredEntry);
                    inserted = true;
                }
                updated.push_back(line);
            }
            if (!inserted) {
                updated.push_back(desiredEntry);
                inserted = true;
            }
            if (!changed) {
                // Check if our resulting list actually differs from the original list
                changed = (updated.size() != lines.size());
                if (!changed) {
                    for (size_t i = 0; i < lines.size(); ++i) {
                        if (_wcsicmp(updated[i].c_str(), lines[i].c_str()) != 0) {
                            changed = true;
                            break;
                        }
                    }
                }
            } else {
                // Verify whether the final list truly changed (avoid redundant registry writes)
                bool identical = (updated.size() == lines.size());
                if (identical) {
                    for (size_t i = 0; i < lines.size(); ++i) {
                        if (_wcsicmp(updated[i].c_str(), lines[i].c_str()) != 0) {
                            identical = false;
                            break;
                        }
                    }
                }
                changed = !identical;
            }
            (void)hasExactBeforeSeguiSym;
            if (changed) {
                auto multi = SerializeRegMultiSz(updated);
                RegSetValueExW(hLink, fontName, 0, REG_MULTI_SZ,
                    reinterpret_cast<const BYTE*>(multi.data()),
                    static_cast<DWORD>(multi.size() * sizeof(wchar_t)));
            }
        }
    } else {
        // Enumerate ALL values under FontLink\SystemLink and strip any saeot_symbols.ttf entry cleanly!
        DWORD valueCount = 0;
        DWORD maxNameLen = 0;
        DWORD maxDataLen = 0;
        if (RegQueryInfoKeyW(hLink, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                             &valueCount, &maxNameLen, &maxDataLen, nullptr, nullptr) == ERROR_SUCCESS) {
            std::vector<wchar_t> nameBuf(maxNameLen + 2, L'\0');
            std::vector<wchar_t> dataBuf(maxDataLen / sizeof(wchar_t) + 4, L'\0');
            for (DWORD i = 0; i < valueCount; ++i) {
                DWORD nLen = maxNameLen + 1;
                DWORD dLen = maxDataLen;
                DWORD type = 0;
                if (RegEnumValueW(hLink, i, nameBuf.data(), &nLen, nullptr, &type,
                                  reinterpret_cast<LPBYTE>(dataBuf.data()), &dLen) != ERROR_SUCCESS) {
                    continue;
                }
                if (type != REG_MULTI_SZ || dLen < sizeof(wchar_t)) continue;
                std::vector<wchar_t> slice(dataBuf.begin(), dataBuf.begin() + (dLen / sizeof(wchar_t)));
                auto lines = ParseRegMultiSz(slice);
                bool changed = false;
                std::vector<std::wstring> kept;
                kept.reserve(lines.size());
                for (const auto& line : lines) {
                    if (ContainsCaseInsensitiveW(line, kSaeotSymbolsFileName)) {
                        changed = true;
                    } else {
                        kept.push_back(line);
                    }
                }
                if (changed) {
                    auto multi = SerializeRegMultiSz(kept);
                    RegSetValueExW(hLink, nameBuf.data(), 0, REG_MULTI_SZ,
                        reinterpret_cast<const BYTE*>(multi.data()),
                        static_cast<DWORD>(multi.size() * sizeof(wchar_t)));
                }
            }
        }
    }

    RegCloseKey(hLink);
    return true;
}

} // namespace

SaeotSymbolCategory ClassifySaeotSymbol(uint32_t cp) noexcept {
    // 1. Apple Logo (macOS U+F8FF, Nerd Fonts U+F302, Font Awesome U+F179, Devicons U+E711, Material Design U+F0035)
    if (cp == 0xF8FFu || cp == 0xF302u || cp == 0xF179u || cp == 0xE711u || cp == 0xF0035u) {
        return SaeotSymbolCategory::AppleLogo;
    }

    // 2. Linux Penguin / Tux (Font Awesome U+F17C, Nerd Fonts U+F31A, Devicons U+E712, Material Design U+F033D)
    if (cp == 0xF17Cu || cp == 0xF31Au || cp == 0xE712u || cp == 0xF033Du) {
        return SaeotSymbolCategory::LinuxPenguin;
    }

    // 3. Nintendo Controller Button Symbols (Switch Filled, Switch Outlined, DS/3DS)
    if ((cp >= 0xE0E0u && cp <= 0xE0F5u) ||
        (cp >= 0xE100u && cp <= 0xE105u) ||
        (cp >= 0xE121u && cp <= 0xE124u) ||
        (cp >= 0xE0A0u && cp <= 0xE0B0u) ||
        cp == 0xE0B5u || cp == 0xE0B6u ||
        (cp >= 0xE000u && cp <= 0xE006u) ||
        cp == 0xE073u || cp == 0xE077u ||
        (cp >= 0xE079u && cp <= 0xE07Eu)) {
        return SaeotSymbolCategory::NintendoButton;
    }

    // 4. Apple / macOS Keyboard Symbols (28 standard Unicode codepoints)
    switch (cp) {
        case 0x2318u: // ⌘ Command
        case 0x2325u: // ⌥ Option
        case 0x2303u: // ⌃ Control
        case 0x21E7u: // ⇧ Shift
        case 0x21EAu: // ⇪ Caps Lock
        case 0x232Bu: // ⌫ Delete
        case 0x2326u: // ⌦ Forward Delete
        case 0x238Bu: // ⎋ Escape
        case 0x23CEu: // ⏎ Return
        case 0x21A9u: // ↩ Return Hook
        case 0x2305u: // ⌅ Projective / Enter
        case 0x2324u: // ⌤ Numpad Enter
        case 0x21E5u: // ⇥ Tab
        case 0x21E4u: // ⇤ Backtab
        case 0x21DEu: // ⇞ Page Up
        case 0x21DFu: // ⇟ Page Down
        case 0x2196u: // ↖ Home
        case 0x2198u: // ↘ End
        case 0x2327u: // ⌧ Clear
        case 0x23CFu: // ⏏ Eject
        case 0x23FBu: // ⏻ Power
        case 0x23FCu: // ⏼ Power Toggle
        case 0x23FDu: // ⏽ Power On
        case 0x23FEu: // ⏾ Sleep Crescent
        case 0x2B58u: // ⭘ Power Off
        case 0x2423u: // ␣ Space
        case 0x2388u: // ⎈ Helm
        case 0x2328u: // ⌨ Keyboard
            return SaeotSymbolCategory::AppleKeyboard;
        default:
            return SaeotSymbolCategory::None;
    }
}

static INIT_ONCE g_allSymCpsOnce = INIT_ONCE_STATIC_INIT;
static std::vector<uint32_t>* g_allSymCpsPtr = nullptr;

static BOOL CALLBACK InitAllSymCpsOnce(PINIT_ONCE, PVOID, PVOID*) {
    g_allSymCpsPtr = new std::vector<uint32_t>{
        // Apple Logo (5)
        0xF8FFu, 0xF302u, 0xF179u, 0xE711u, 0xF0035u,

        // Apple / macOS Keyboard Symbols (28)
        0x2318u, 0x2325u, 0x2303u, 0x21E7u, 0x21EAu, 0x232Bu, 0x2326u, 0x238Bu,
        0x23CEu, 0x21A9u, 0x2305u, 0x2324u, 0x21E5u, 0x21E4u, 0x21DEu, 0x21DFu,
        0x2196u, 0x2198u, 0x2327u, 0x23CFu, 0x23FBu, 0x23FCu, 0x23FDu, 0x23FEu,
        0x2B58u, 0x2423u, 0x2388u, 0x2328u,

        // Nintendo Switch Filled (32)
        0xE0E0u, 0xE0E1u, 0xE0E2u, 0xE0E3u, 0xE0E4u, 0xE0E5u, 0xE0E6u, 0xE0E7u,
        0xE0E8u, 0xE0E9u, 0xE0EAu, 0xE0EBu, 0xE0ECu, 0xE0EDu, 0xE0EEu, 0xE0EFu,
        0xE0F0u, 0xE0F1u, 0xE0F2u, 0xE0F3u, 0xE0F4u, 0xE0F5u,
        0xE100u, 0xE101u, 0xE102u, 0xE103u, 0xE104u, 0xE105u,
        0xE121u, 0xE122u, 0xE123u, 0xE124u,

        // Nintendo Switch Outlined (19)
        0xE0A0u, 0xE0A1u, 0xE0A2u, 0xE0A3u, 0xE0A4u, 0xE0A5u, 0xE0A6u, 0xE0A7u,
        0xE0A8u, 0xE0A9u, 0xE0AAu, 0xE0ABu, 0xE0ACu, 0xE0ADu, 0xE0AEu, 0xE0AFu,
        0xE0B0u, 0xE0B5u, 0xE0B6u,

        // Nintendo DS / 3DS (15)
        0xE000u, 0xE001u, 0xE002u, 0xE003u, 0xE004u, 0xE005u, 0xE006u,
        0xE073u, 0xE077u, 0xE079u, 0xE07Au, 0xE07Bu, 0xE07Cu, 0xE07Du, 0xE07Eu,

        // Linux Penguin / Tux (4)
        0xF17Cu, 0xF31Au, 0xE712u, 0xF033Du,
    };
    return TRUE;
}

const std::vector<uint32_t>& GetAllSaeotSymbolCodepoints() {
    InitOnceExecuteOnce(&g_allSymCpsOnce, InitAllSymCpsOnce, nullptr, nullptr);
    return *g_allSymCpsPtr;
}

std::vector<uint8_t> BuildSaeotSymbolsTtfBuffer() {
    std::vector<EncodedGlyphMeta> glyphs;
    std::map<uint32_t, uint16_t> cpToGid;

    auto addGlyph = [&](const BuiltGlyph& bg) -> uint16_t {
        uint16_t gid = static_cast<uint16_t>(glyphs.size());
        glyphs.push_back(EncodeSimpleGlyph(bg));
        return gid;
    };

    // GID 0: .notdef (clean outlined rectangle)
    {
        GlyphBuilder notdef(600);
        notdef.AddRoundedRectFrame(70.0f, 40.0f, 530.0f, 700.0f, 20.0f, 48.0f);
        addGlyph(notdef.Build());
    }

    // GID 1: U+0020 space (empty glyph for SFNT/Windows spec hygiene)
    {
        GlyphBuilder sp(300);
        uint16_t spGid = addGlyph(sp.Build());
        cpToGid[0x0020u] = spGid;
    }

    // GID 2: Apple Logo (shared by U+F8FF, U+F302, U+F179, U+E711, U+F0035)
    {
        uint16_t gid = addGlyph(BuildAppleLogoGlyph());
        cpToGid[0xF8FFu]  = gid;
        cpToGid[0xF302u]  = gid;
        cpToGid[0xF179u]  = gid;
        cpToGid[0xE711u]  = gid;
        cpToGid[0xF0035u] = gid;
    }

    // GID 3: Linux Penguin / Tux (shared by U+F17C, U+F31A, U+E712, U+F033D)
    {
        uint16_t gid = addGlyph(BuildLinuxTuxGlyph());
        cpToGid[0xF17Cu]  = gid;
        cpToGid[0xF31Au]  = gid;
        cpToGid[0xE712u]  = gid;
        cpToGid[0xF033Du] = gid;
    }

    // Add all remaining unique glyphs (Apple Keyboard + Nintendo Buttons)
    for (uint32_t cp : GetAllSaeotSymbolCodepoints()) {
        if (cpToGid.count(cp)) continue;
        SaeotSymbolCategory cat = ClassifySaeotSymbol(cp);
        if (cat == SaeotSymbolCategory::AppleKeyboard) {
            cpToGid[cp] = addGlyph(BuildAppleKeyboardGlyph(cp));
        } else if (cat == SaeotSymbolCategory::NintendoButton) {
            cpToGid[cp] = addGlyph(BuildNintendoGlyph(cp));
        }
    }

    // Compute global bounding box and horizontal metrics aggregates
    const uint16_t numGlyphs = static_cast<uint16_t>(glyphs.size());
    int16_t  gXMin = 32767, gYMin = 32767, gXMax = -32768, gYMax = -32768;
    uint16_t advMax = 0;
    int16_t  minLsb = 32767, minRsb = 32767, maxExtent = -32768;
    uint16_t maxPts = 0, maxContours = 0;
    uint64_t advSum = 0;

    for (const auto& g : glyphs) {
        advMax = std::max(advMax, g.advance);
        advSum += g.advance;
        if (!g.glyfBytes.empty()) {
            gXMin = std::min(gXMin, g.xMin);
            gYMin = std::min(gYMin, g.yMin);
            gXMax = std::max(gXMax, g.xMax);
            gYMax = std::max(gYMax, g.yMax);
            minLsb = std::min(minLsb, g.lsb);
            int16_t rsb = static_cast<int16_t>(static_cast<int32_t>(g.advance) - (static_cast<int32_t>(g.lsb) + (g.xMax - g.xMin)));
            minRsb = std::min(minRsb, rsb);
            maxExtent = std::max(maxExtent, g.xMax);
            maxPts = std::max(maxPts, g.pointCount);
            maxContours = std::max(maxContours, g.contourCount);
        }
    }
    if (gXMin > gXMax) { gXMin = 0; gYMin = 0; gXMax = 500; gYMax = 700; }
    if (minLsb > 30000) minLsb = 0;
    if (minRsb > 30000) minRsb = 0;
    if (maxExtent < -30000) maxExtent = 500;
    const int16_t avgCharW = static_cast<int16_t>(numGlyphs > 0 ? (advSum / numGlyphs) : 800);

    // 1. glyf + loca (32-bit offsets)
    std::vector<uint8_t> glyfTable;
    std::vector<uint8_t> locaTable;
    locaTable.reserve(static_cast<size_t>(numGlyphs + 1) * 4u);
    for (const auto& g : glyphs) {
        PutU32(locaTable, static_cast<uint32_t>(glyfTable.size()));
        glyfTable.insert(glyfTable.end(), g.glyfBytes.begin(), g.glyfBytes.end());
    }
    PutU32(locaTable, static_cast<uint32_t>(glyfTable.size()));

    // 2. hmtx
    std::vector<uint8_t> hmtxTable;
    hmtxTable.reserve(static_cast<size_t>(numGlyphs) * 4u);
    for (const auto& g : glyphs) {
        PutU16(hmtxTable, g.advance);
        PutS16(hmtxTable, g.lsb);
    }

    // 3. cmap (Format 4 + Format 12; registered under both Unicode (0,3/4) and Windows (3,1/10))
    std::vector<uint8_t> fmt4  = BuildCmapFormat4(cpToGid);
    std::vector<uint8_t> fmt12 = BuildCmapFormat12(cpToGid);
    std::vector<uint8_t> cmapTable;
    constexpr uint16_t kNumSubtables = 4;
    const uint32_t offFmt4  = 4u + static_cast<uint32_t>(kNumSubtables) * 8u;
    const uint32_t offFmt12 = offFmt4 + static_cast<uint32_t>(fmt4.size());
    PutU16(cmapTable, 0u); // version
    PutU16(cmapTable, kNumSubtables);
    // Must be sorted by (platformID, encodingID)
    PutU16(cmapTable, 0u); PutU16(cmapTable, 3u);  PutU32(cmapTable, offFmt4);
    PutU16(cmapTable, 0u); PutU16(cmapTable, 4u);  PutU32(cmapTable, offFmt12);
    PutU16(cmapTable, 3u); PutU16(cmapTable, 1u);  PutU32(cmapTable, offFmt4);
    PutU16(cmapTable, 3u); PutU16(cmapTable, 10u); PutU32(cmapTable, offFmt12);
    cmapTable.insert(cmapTable.end(), fmt4.begin(), fmt4.end());
    cmapTable.insert(cmapTable.end(), fmt12.begin(), fmt12.end());

    // 4. head (54 bytes; checkSumAdjustment patched after assembly)
    std::vector<uint8_t> headTable;
    PutU32(headTable, 0x00010000u); // major=1, minor=0
    PutU32(headTable, 0x0001C000u); // fontRevision 1.75
    PutU32(headTable, 0u);          // checkSumAdjustment (placeholder)
    PutU32(headTable, 0x5F0F3CF5u); // magicNumber
    PutU16(headTable, 0x000Bu);     // flags: baseline at y=0, lsb at x=0, integer ppem
    PutU16(headTable, static_cast<uint16_t>(kUpem));
    PutU32(headTable, 0u); PutU32(headTable, 0xE677D200u); // created
    PutU32(headTable, 0u); PutU32(headTable, 0xE677D200u); // modified
    PutS16(headTable, gXMin);
    PutS16(headTable, gYMin);
    PutS16(headTable, gXMax);
    PutS16(headTable, gYMax);
    PutU16(headTable, 0u);  // macStyle (Regular)
    PutU16(headTable, 8u);  // lowestRecPPEM
    PutS16(headTable, 2);   // fontDirectionHint
    PutS16(headTable, 1);   // indexToLocFormat = 1 (32-bit loca)
    PutS16(headTable, 0);   // glyphDataFormat

    // 5. hhea (36 bytes)
    std::vector<uint8_t> hheaTable;
    PutU32(hheaTable, 0x00010000u);
    PutS16(hheaTable, kAscent);
    PutS16(hheaTable, kDescent);
    PutS16(hheaTable, 0);          // lineGap
    PutU16(hheaTable, advMax);
    PutS16(hheaTable, minLsb);
    PutS16(hheaTable, minRsb);
    PutS16(hheaTable, maxExtent);
    PutS16(hheaTable, 1);          // caretSlopeRise
    PutS16(hheaTable, 0);          // caretSlopeRun
    PutS16(hheaTable, 0);          // caretOffset
    PutS16(hheaTable, 0); PutS16(hheaTable, 0); PutS16(hheaTable, 0); PutS16(hheaTable, 0);
    PutS16(hheaTable, 0);          // metricDataFormat
    PutU16(hheaTable, numGlyphs);  // numberOfHMetrics

    // 6. maxp (32 bytes, TrueType v1.0)
    std::vector<uint8_t> maxpTable;
    PutU32(maxpTable, 0x00010000u);
    PutU16(maxpTable, numGlyphs);
    PutU16(maxpTable, maxPts);
    PutU16(maxpTable, maxContours);
    PutU16(maxpTable, 0u); // maxCompositePoints
    PutU16(maxpTable, 0u); // maxCompositeContours
    PutU16(maxpTable, 2u); // maxZones
    PutU16(maxpTable, 0u); // maxTwilightPoints
    PutU16(maxpTable, 0u); // maxStorage
    PutU16(maxpTable, 0u); // maxFunctionDefs
    PutU16(maxpTable, 0u); // maxInstructionDefs
    PutU16(maxpTable, 0u); // maxStackElements
    PutU16(maxpTable, 0u); // maxSizeOfInstructions
    PutU16(maxpTable, 0u); // maxComponentElements
    PutU16(maxpTable, 0u); // maxComponentDepth

    // 7. OS/2 (version 4, 96 bytes)
    std::vector<uint8_t> os2Table;
    PutU16(os2Table, 4u);          // version 4
    PutS16(os2Table, avgCharW);
    PutU16(os2Table, 400u);        // usWeightClass (Regular)
    PutU16(os2Table, 5u);          // usWidthClass (Medium)
    PutU16(os2Table, 0u);          // fsType (Installable)
    PutS16(os2Table, 650); PutS16(os2Table, 600); PutS16(os2Table, 0); PutS16(os2Table, 75);  // ySubscript
    PutS16(os2Table, 650); PutS16(os2Table, 600); PutS16(os2Table, 0); PutS16(os2Table, 350); // ySuperscript
    PutS16(os2Table, 50);          // yStrikeoutSize
    PutS16(os2Table, 300);         // yStrikeoutPosition
    PutS16(os2Table, 0);           // sFamilyClass
    // PANOSE (10 bytes: Latin Text / Normal)
    for (int i = 0; i < 10; ++i) PutU8(os2Table, (i == 0) ? 2u : 0u);
    // ulUnicodeRange1..4:
    // Range1: bit 0 (Basic Latin)
    // Range2: bit 37 (Arrows), bit 39 (Misc Technical), bit 44 (Control Pictures), bit 57 (Non-Plane 0), bit 60 (Private Use Area)
    // Range3: bit 90 (Supplementary PUA)
    PutU32(os2Table, 0x00000001u);
    PutU32(os2Table, (1u << (37 - 32)) | (1u << (39 - 32)) | (1u << (44 - 32)) | (1u << (57 - 32)) | (1u << (60 - 32)));
    PutU32(os2Table, (1u << (90 - 64)));
    PutU32(os2Table, 0u);
    // achVendID "SAEO"
    PutU8(os2Table, 'S'); PutU8(os2Table, 'A'); PutU8(os2Table, 'E'); PutU8(os2Table, 'O');
    PutU16(os2Table, 0x00C0u);     // fsSelection: REGULAR | USE_TYPO_METRICS
    PutU16(os2Table, 0x0020u);     // usFirstCharIndex
    PutU16(os2Table, 0xFFFFu);     // usLastCharIndex (0xFFFF since non-BMP codepoints exist)
    PutS16(os2Table, kAscent);     // sTypoAscender
    PutS16(os2Table, kDescent);    // sTypoDescender
    PutS16(os2Table, 0);           // sTypoLineGap
    PutU16(os2Table, 920u);        // usWinAscent
    PutU16(os2Table, 180u);        // usWinDescent
    PutU32(os2Table, 0x00000001u); // ulCodePageRange1 (Latin 1)
    PutU32(os2Table, 0u);          // ulCodePageRange2
    PutS16(os2Table, kXHeight);
    PutS16(os2Table, kCapH);
    PutU16(os2Table, 0u);          // usDefaultChar
    PutU16(os2Table, 0x0020u);     // usBreakChar
    PutU16(os2Table, 0u);          // usMaxContext

    // 8. gasp (version 1: always smooth & symmetric grayscale/ClearType at all sizes!)
    std::vector<uint8_t> gaspTable;
    PutU16(gaspTable, 1u);         // version
    PutU16(gaspTable, 1u);         // numRanges
    PutU16(gaspTable, 0xFFFFu);    // rangeMaxPPEM
    PutU16(gaspTable, 0x000Au);    // GASP_DOGRAY | GASP_SYMMETRIC_SMOOTHING

    // 9. name
    std::vector<uint8_t> nameTable = BuildNameTable();

    // 10. post (version 3.0, 32 bytes)
    std::vector<uint8_t> postTable;
    PutU32(postTable, 0x00030000u); // version 3.0
    PutU32(postTable, 0u);          // italicAngle
    PutS16(postTable, -100);        // underlinePosition
    PutS16(postTable, 50);          // underlineThickness
    PutU32(postTable, 0u);          // isFixedPitch
    PutU32(postTable, 0u); PutU32(postTable, 0u); PutU32(postTable, 0u); PutU32(postTable, 0u);

    // Assemble SFNT tables strictly sorted by 4-byte ASCII tag
    struct TableEntry {
        char tag[4];
        std::vector<uint8_t> data;
        uint32_t checksum = 0;
        uint32_t offset   = 0;
        uint32_t length   = 0;
    };
    std::vector<TableEntry> tables = {
        { { 'O','S','/','2' }, std::move(os2Table) },
        { { 'c','m','a','p' }, std::move(cmapTable) },
        { { 'g','a','s','p' }, std::move(gaspTable) },
        { { 'g','l','y','f' }, std::move(glyfTable) },
        { { 'h','e','a','d' }, std::move(headTable) },
        { { 'h','h','e','a' }, std::move(hheaTable) },
        { { 'h','m','t','x' }, std::move(hmtxTable) },
        { { 'l','o','c','a' }, std::move(locaTable) },
        { { 'm','a','x','p' }, std::move(maxpTable) },
        { { 'n','a','m','e' }, std::move(nameTable) },
        { { 'p','o','s','t' }, std::move(postTable) },
    };

    const uint16_t numTables = static_cast<uint16_t>(tables.size());
    uint16_t pow2 = 1;
    uint16_t entrySelector = 0;
    while (static_cast<uint32_t>(pow2) * 2u <= numTables) {
        pow2 = static_cast<uint16_t>(pow2 * 2u);
        ++entrySelector;
    }
    const uint16_t searchRange = static_cast<uint16_t>(pow2 * 16u);
    const uint16_t rangeShift  = static_cast<uint16_t>(numTables * 16u - searchRange);

    uint32_t curOff = 12u + static_cast<uint32_t>(numTables) * 16u;
    uint32_t headOffset = 0;
    for (auto& tbl : tables) {
        tbl.length   = static_cast<uint32_t>(tbl.data.size());
        tbl.checksum = CalcTableChecksum(tbl.data);
        tbl.offset   = curOff;
        if (memcmp(tbl.tag, "head", 4) == 0) {
            headOffset = curOff;
        }
        curOff += (tbl.length + 3u) & ~3u;
    }

    std::vector<uint8_t> sfnt;
    sfnt.reserve(curOff);
    PutU32(sfnt, 0x00010000u); // sfntVersion (TrueType)
    PutU16(sfnt, numTables);
    PutU16(sfnt, searchRange);
    PutU16(sfnt, entrySelector);
    PutU16(sfnt, rangeShift);

    for (const auto& tbl : tables) {
        for (int i = 0; i < 4; ++i) PutU8(sfnt, static_cast<uint8_t>(tbl.tag[i]));
        PutU32(sfnt, tbl.checksum);
        PutU32(sfnt, tbl.offset);
        PutU32(sfnt, tbl.length);
    }

    for (const auto& tbl : tables) {
        sfnt.insert(sfnt.end(), tbl.data.begin(), tbl.data.end());
        while ((sfnt.size() & 3u) != 0u) sfnt.push_back(0);
    }

    // Patch head.checkSumAdjustment = 0xB1B0AFBA - sum(entire SFNT as BE uint32)
    const uint32_t wholeSum = CalcTableChecksum(sfnt);
    const uint32_t checkAdj = 0xB1B0AFBAu - wholeSum;
    WriteU32At(sfnt, headOffset + 8u, checkAdj);
    return sfnt;
}

// ============================================================================
// Mirror-Level SFNT Symbol Augmentation (Zero C:\Windows\Fonts Modifications)
// Appends ONLY missing Saeot Symbol glyphs (scaled to host font UPEM) into
// read-only mirrored copies of eligible single-face TrueType fonts so browsers
// whose PUA fallback refuses system fallback (Firefox Gecko, Chromium/Edge CIG)
// render U+F8FF (Apple Logo) & all Saeot Symbols seamlessly on plain CSS fonts!
// ============================================================================
namespace {

struct SymbolGlyphGroup {
    BuiltGlyph            glyph;
    std::vector<uint32_t> codepoints;
};

static INIT_ONCE g_symGlyphGroupsOnce = INIT_ONCE_STATIC_INIT;
static std::vector<SymbolGlyphGroup>* g_symGlyphGroupsPtr = nullptr;

static BOOL CALLBACK InitSymGlyphGroupsOnce(PINIT_ONCE, PVOID, PVOID*) {
    auto* groups = new std::vector<SymbolGlyphGroup>();
    groups->push_back({ BuildAppleLogoGlyph(), { 0xF8FFu, 0xF302u, 0xF179u, 0xE711u, 0xF0035u } });
    groups->push_back({ BuildLinuxTuxGlyph(),  { 0xF17Cu, 0xF31Au, 0xE712u, 0xF033Du } });

    std::set<uint32_t> covered = {
        0xF8FFu, 0xF302u, 0xF179u, 0xE711u, 0xF0035u,
        0xF17Cu, 0xF31Au, 0xE712u, 0xF033Du
    };
    for (uint32_t cp : GetAllSaeotSymbolCodepoints()) {
        if (covered.count(cp)) continue;
        SaeotSymbolCategory cat = ClassifySaeotSymbol(cp);
        if (cat == SaeotSymbolCategory::AppleKeyboard) {
            groups->push_back({ BuildAppleKeyboardGlyph(cp), { cp } });
            covered.insert(cp);
        } else if (cat == SaeotSymbolCategory::NintendoButton) {
            groups->push_back({ BuildNintendoGlyph(cp), { cp } });
            covered.insert(cp);
        }
    }
    g_symGlyphGroupsPtr = groups;
    return TRUE;
}

static const std::vector<SymbolGlyphGroup>& GetSaeotSymbolGlyphGroups() {
    InitOnceExecuteOnce(&g_symGlyphGroupsOnce, InitSymGlyphGroupsOnce, nullptr, nullptr);
    return *g_symGlyphGroupsPtr;
}

static BuiltGlyph ScaleBuiltGlyph(const BuiltGlyph& src, float scale) {
    BuiltGlyph out;
    out.advanceWidth = static_cast<uint16_t>(std::clamp(std::lround(src.advanceWidth * scale), 1L, 32000L));
    out.contours.reserve(src.contours.size());
    for (const auto& c : src.contours) {
        Contour sc;
        sc.reserve(c.size());
        for (const auto& p : c) {
            const float sx = std::clamp(p.x * scale, -30000.0f, 30000.0f);
            const float sy = std::clamp(p.y * scale, -30000.0f, 30000.0f);
            sc.push_back({ sx, sy, p.onCurve });
        }
        out.contours.push_back(std::move(sc));
    }
    return out;
}

// Scales and symmetrically centers a built Saeot Symbol glyph inside a 1-cell monospace advance
// width (`monoCellAdv` in host font design units). Isotropically shrinks contours when their
// natural width exceeds 90% of the monospace cell so 1-cell layout advances never inflate into
// 2 cells in Notepad/RichEdit GDI-compatible placement or drift carets in Windows Terminal.
static BuiltGlyph ScaleBuiltGlyphForMonospace(const BuiltGlyph& src, float upemScale, uint16_t monoCellAdv) {
    BuiltGlyph out;
    out.advanceWidth = monoCellAdv;
    if (src.contours.empty() || monoCellAdv == 0u) {
        return out;
    }

    float minX =  1e9f, maxX = -1e9f;
    float minY =  1e9f, maxY = -1e9f;
    bool hasPts = false;
    for (const auto& c : src.contours) {
        if (c.size() < 3) continue;
        for (const auto& p : c) {
            minX = std::min(minX, p.x);
            maxX = std::max(maxX, p.x);
            minY = std::min(minY, p.y);
            maxY = std::max(maxY, p.y);
            hasPts = true;
        }
    }
    if (!hasPts || maxX <= minX) {
        return out;
    }

    const float natW       = (maxX - minX) * upemScale;
    const float maxInkW    = static_cast<float>(monoCellAdv) * 0.90f;
    const float fitFactor  = (natW > maxInkW && natW > 1e-3f) ? (maxInkW / natW) : 1.0f;
    const float finalScale = upemScale * fitFactor;

    const float srcCenterX = 0.5f * (minX + maxX);
    const float dstCenterX = 0.5f * static_cast<float>(monoCellAdv);
    // Keep vertical anchor near cap-height midline when isotropically scaled down,
    // and exact identity (p.y * upemScale) whenever fitFactor == 1.0f.
    const float anchorY    = 0.44f * (minY + maxY);
    const float dstAnchorY = anchorY * upemScale;

    out.contours.reserve(src.contours.size());
    for (const auto& c : src.contours) {
        Contour sc;
        sc.reserve(c.size());
        for (const auto& p : c) {
            const float sx = std::clamp((p.x - srcCenterX) * finalScale + dstCenterX, -30000.0f, 30000.0f);
            const float sy = std::clamp((p.y - anchorY) * finalScale + dstAnchorY,    -30000.0f, 30000.0f);
            sc.push_back({ sx, sy, p.onCurve });
        }
        out.contours.push_back(std::move(sc));
    }
    return out;
}

static uint16_t ReadAdvanceWidthFromHmtx(
    const uint8_t* hmtx,
    uint16_t oldNumHMet,
    uint16_t gid) noexcept
{
    if (!hmtx || oldNumHMet == 0u) return 0u;
    const uint16_t idx = (gid < oldNumHMet) ? gid : static_cast<uint16_t>(oldNumHMet - 1u);
    return ReadBE16(hmtx + static_cast<size_t>(idx) * 4u);
}

// Detects whether a host TrueType face is monospaced (pure Latin monospace like Consolas/Cascadia/
// Courier/Intel One Mono OR CJK 1:2 monospace like Jetendard/D2Coding/GulimChe/MS Gothic/SimSun)
// directly from hmtx ASCII sample advances, independent of post.isFixedPitch quirks.
// Returns the 1-cell design advance width (> 0) for monospaced faces, or 0 for proportional faces.
static uint16_t DetectMonospaceCellAdvance(
    const std::map<uint32_t, uint16_t>& cpToGid,
    const uint8_t* hmtx,
    uint16_t oldNumHMet,
    uint16_t oldNumGlyphs,
    uint16_t hostUpem) noexcept
{
    if (!hmtx || oldNumHMet == 0u || hostUpem == 0u) return 0u;
    static constexpr uint32_t kSamples[] = {
        'A', 'M', 'W', 'i', 'l', 'I', '0', 'a', 'e', 'm'
    };
    uint32_t count = 0u;
    uint16_t minAw = 65535u;
    uint16_t maxAw = 0u;
    uint32_t sumAw = 0u;
    for (uint32_t cp : kSamples) {
        auto it = cpToGid.find(cp);
        if (it == cpToGid.end()) continue;
        const uint16_t gid = it->second;
        if (gid == 0u || gid >= oldNumGlyphs) continue;
        const uint16_t aw = ReadAdvanceWidthFromHmtx(hmtx, oldNumHMet, gid);
        if (aw == 0u) continue;
        minAw = std::min(minAw, aw);
        maxAw = std::max(maxAw, aw);
        sumAw += aw;
        ++count;
    }
    if (count < 7u) return 0u;
    if (maxAw - minAw > 1u) return 0u;
    const uint16_t cellAdv = static_cast<uint16_t>((sumAw + count / 2u) / count);
    if (cellAdv < hostUpem / 4u || cellAdv > hostUpem) return 0u;
    return cellAdv;
}

static std::wstring ToLowerW(std::wstring s) {
    for (auto& ch : s) ch = static_cast<wchar_t>(std::towlower(ch));
    return s;
}

static bool ParseUnicodeCmapForAugment(
    const uint8_t* cmap,
    size_t len,
    uint16_t numGlyphs,
    std::map<uint32_t, uint16_t>& outCpToGid,
    std::vector<uint8_t>& outFmt14)
{
    outCpToGid.clear();
    outFmt14.clear();
    if (!cmap || len < 4u || numGlyphs == 0u) return false;
    const uint16_t numTables = ReadBE16(cmap + 2u);
    if (numTables == 0u || 4u + static_cast<size_t>(numTables) * 8u > len) return false;

    std::vector<size_t> fmt4Offs;
    std::vector<size_t> fmt12Offs;
    bool hasUnicodeSub = false;

    for (uint16_t t = 0; t < numTables; ++t) {
        const uint16_t plat = ReadBE16(cmap + 4u + static_cast<size_t>(t) * 8u);
        const uint16_t enc  = ReadBE16(cmap + 6u + static_cast<size_t>(t) * 8u);
        const size_t   off  = static_cast<size_t>(ReadBE32(cmap + 8u + static_cast<size_t>(t) * 8u));
        if (off + 4u > len) continue;
        const uint16_t fmt = ReadBE16(cmap + off);

        if (plat == 0u && enc == 5u && fmt == 14u && off + 10u <= len && outFmt14.empty()) {
            const uint32_t subLen = ReadBE32(cmap + off + 2u);
            if (subLen >= 10u && static_cast<uint64_t>(off) + subLen <= len) {
                outFmt14.assign(cmap + off, cmap + off + subLen);
            }
            continue;
        }

        const bool isUnicode = (plat == 3u && (enc == 1u || enc == 10u)) || (plat == 0u && enc != 5u);
        if (!isUnicode) continue;

        if (fmt == 4u) {
            hasUnicodeSub = true;
            fmt4Offs.push_back(off);
        } else if (fmt == 12u) {
            hasUnicodeSub = true;
            fmt12Offs.push_back(off);
        }
    }

    if (!hasUnicodeSub) return false; // Refuse MS_SYMBOL (3,0)-only or legacy non-Unicode fonts

    // Parse Format 4 subtables first
    for (size_t off : fmt4Offs) {
        if (off + 14u > len) continue;
        const size_t subLen = ReadBE16(cmap + off + 2u);
        if (subLen < 14u || off + subLen > len) continue;
        const uint16_t segCountX2 = ReadBE16(cmap + off + 6u);
        const uint16_t segCount = static_cast<uint16_t>(segCountX2 / 2u);
        const size_t endOff   = off + 14u;
        const size_t startOff = endOff + static_cast<size_t>(segCount) * 2u + 2u;
        const size_t deltaOff = startOff + static_cast<size_t>(segCount) * 2u;
        const size_t rangeOff = deltaOff + static_cast<size_t>(segCount) * 2u;
        if (rangeOff + static_cast<size_t>(segCount) * 2u > off + subLen) continue;

        for (uint16_t s = 0; s < segCount; ++s) {
            const uint16_t endCode       = ReadBE16(cmap + endOff + static_cast<size_t>(s) * 2u);
            const uint16_t startCode     = ReadBE16(cmap + startOff + static_cast<size_t>(s) * 2u);
            const int16_t  idDelta       = ReadBES16(cmap + deltaOff + static_cast<size_t>(s) * 2u);
            const uint16_t idRangeOffset = ReadBE16(cmap + rangeOff + static_cast<size_t>(s) * 2u);
            if (startCode == 0xFFFFu && endCode == 0xFFFFu) break;
            if (endCode < startCode) continue;
            for (uint32_t cp = startCode; cp <= endCode; ++cp) {
                uint16_t gid = 0;
                if (idRangeOffset == 0u) {
                    gid = static_cast<uint16_t>((cp + static_cast<uint32_t>(static_cast<int32_t>(idDelta))) & 0xFFFFu);
                } else {
                    const size_t roPos = rangeOff + static_cast<size_t>(s) * 2u + idRangeOffset +
                                         static_cast<size_t>(cp - startCode) * 2u;
                    if (roPos + 2u <= off + subLen) {
                        gid = ReadBE16(cmap + roPos);
                        if (gid != 0u) {
                            gid = static_cast<uint16_t>((gid + static_cast<uint32_t>(static_cast<int32_t>(idDelta))) & 0xFFFFu);
                        }
                    }
                }
                if (gid > 0u && gid < numGlyphs) {
                    outCpToGid[cp] = gid;
                }
            }
        }
    }

    // Overlay Format 12 subtables (full Unicode BMP + SMP)
    for (size_t off : fmt12Offs) {
        if (off + 16u > len) continue;
        const uint32_t numGroups = ReadBE32(cmap + off + 12u);
        if (static_cast<uint64_t>(off) + 16ULL + static_cast<uint64_t>(numGroups) * 12ULL > len) continue;
        for (uint32_t g = 0; g < numGroups; ++g) {
            const size_t gOff = off + 16u + static_cast<size_t>(g) * 12u;
            const uint32_t startChar = ReadBE32(cmap + gOff);
            const uint32_t endChar   = ReadBE32(cmap + gOff + 4u);
            const uint32_t startGid  = ReadBE32(cmap + gOff + 8u);
            if (endChar < startChar || endChar > 0x10FFFFu) continue;
            const uint32_t maxSpan = (endChar - startChar > 65536u) ? 65536u : (endChar - startChar);
            for (uint32_t d = 0; d <= maxSpan; ++d) {
                const uint32_t gid = startGid + d;
                if (gid > 0u && gid < numGlyphs) {
                    outCpToGid[startChar + d] = static_cast<uint16_t>(gid);
                }
            }
        }
    }

    return !outCpToGid.empty();
}

static bool VerifySymbolAugmentedMirrorFile(const std::wstring& path) {
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs.is_open()) return false;
    const std::streamoff endPos = ifs.tellg();
    if (endPos < 256 || endPos > 64LL * 1024LL * 1024LL) return false;
    ifs.seekg(0, std::ios::beg);
    uint8_t hdr[12]{};
    if (!ifs.read(reinterpret_cast<char*>(hdr), 12)) return false;
    const uint32_t sfntVer = ReadBE32(hdr);
    if (sfntVer == MakeTagBE('t', 't', 'c', 'f')) {
        const uint32_t numFonts = ReadBE32(hdr + 8u);
        return numFonts >= 1u && numFonts <= 64u;
    }
    if (sfntVer != 0x00010000u && sfntVer != MakeTagBE('t', 'r', 'u', 'e')) return false;
    const uint16_t nt = ReadBE16(hdr + 4u);
    return nt >= 8u && nt <= 256u;
}

static bool BuildSymbolMirrorCacheFileName(
    const std::wstring& srcFontPath,
    std::wstring& outFileName,
    uint64_t* outFileSize)
{
    if (!IsFontPathEligibleForSaeotSymbols(srcFontPath)) return false;
    WIN32_FILE_ATTRIBUTE_DATA attr{};
    if (!GetFileAttributesExW(srcFontPath.c_str(), GetFileExInfoStandard, &attr) ||
        (attr.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        return false;
    }
    const uint64_t fileSize = (static_cast<uint64_t>(attr.nFileSizeHigh) << 32) | attr.nFileSizeLow;
    if (fileSize < 256u || fileSize > 64ULL * 1024ULL * 1024ULL) return false;

    const std::wstring pathLower = ToLowerW(srcFontPath);
    // v6 salt: v5 + monospace 1-cell isotropically fitted & centered Saeot Symbols (fixes Notepad 2x width & WT caret drift)
    uint64_t h = 14695981039346656037ULL ^ 0x5AE0757B00000006ULL;
    auto mix = [&](const void* data, size_t n) {
        const uint8_t* p = static_cast<const uint8_t*>(data);
        for (size_t i = 0; i < n; ++i) {
            h ^= p[i];
            h *= 1099511628211ULL;
        }
    };
    mix(pathLower.data(), pathLower.size() * sizeof(wchar_t));
    mix(&fileSize, sizeof(fileSize));
    mix(&attr.ftLastWriteTime.dwLowDateTime, sizeof(DWORD));
    mix(&attr.ftLastWriteTime.dwHighDateTime, sizeof(DWORD));

    size_t sl = srcFontPath.find_last_of(L"\\/");
    std::wstring baseName = (sl == std::wstring::npos) ? srcFontPath : srcFontPath.substr(sl + 1);
    size_t dot = baseName.find_last_of(L'.');
    std::wstring stem = (dot == std::wstring::npos) ? baseName : baseName.substr(0, dot);
    std::wstring ext  = (dot == std::wstring::npos) ? L".ttf" : ToLowerW(baseName.substr(dot));

    wchar_t hashBuf[48]{};
    swprintf_s(hashBuf, L"_sym_%016llx%ls", static_cast<unsigned long long>(h), ext.c_str());
    outFileName = stem + hashBuf;
    if (outFileSize) *outFileSize = fileSize;
    return true;
}

static void StripZoneIdentifierBestEffort(const std::wstring& filePath) noexcept {
    if (filePath.empty()) return;
    // Remove NTFS Mark-of-the-Web alternate data stream if inherited or attached so WPF/DirectWrite
    // never encounters Zone.Identifier security rejection on cached local font mirrors.
    DeleteFileW((filePath + L":Zone.Identifier").c_str());
}

static bool WriteMirrorFileAtomic(
    const std::wstring& dir,
    const std::wstring& fileName,
    const std::vector<uint8_t>& bytes,
    std::wstring& outPath)
{
    if (dir.empty() || fileName.empty() || bytes.empty()) return false;
    size_t psl = dir.find_last_of(L"\\/");
    if (psl != std::wstring::npos) {
        std::wstring parentDir = dir.substr(0, psl);
        CreateDirectoryW(parentDir.c_str(), nullptr);
        GrantAppContainerReadExecuteAcl(parentDir);
    }
    CreateDirectoryW(dir.c_str(), nullptr);
    GrantAppContainerReadExecuteAcl(dir);

    const std::wstring finalPath = dir + L"\\" + fileName;
    if (GetFileAttributesW(finalPath.c_str()) != INVALID_FILE_ATTRIBUTES &&
        VerifySymbolAugmentedMirrorFile(finalPath)) {
        StripZoneIdentifierBestEffort(finalPath);
        GrantAppContainerReadExecuteAcl(finalPath);
        outPath = finalPath;
        return true;
    }

    wchar_t tmpSuffix[64]{};
    swprintf_s(tmpSuffix, L".tmp.%lu.%lu", GetCurrentProcessId(), GetCurrentThreadId());
    const std::wstring tmpPath = finalPath + tmpSuffix;

    HANDLE hOut = CreateFileW(
        tmpPath.c_str(),
        GENERIC_WRITE,
        0,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (hOut == INVALID_HANDLE_VALUE) {
        return false;
    }

    bool writeOk = true;
    size_t offset = 0;
    while (offset < bytes.size()) {
        DWORD chunk = static_cast<DWORD>(std::min<size_t>(bytes.size() - offset, 1024u * 1024u));
        DWORD written = 0;
        if (!WriteFile(hOut, bytes.data() + offset, chunk, &written, nullptr) || written != chunk) {
            writeOk = false;
            break;
        }
        offset += chunk;
    }
    CloseHandle(hOut);

    if (!writeOk) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }

    StripZoneIdentifierBestEffort(tmpPath);
    GrantAppContainerReadExecuteAcl(tmpPath);
    if (!MoveFileExW(tmpPath.c_str(), finalPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmpPath.c_str());
        if (GetFileAttributesW(finalPath.c_str()) != INVALID_FILE_ATTRIBUTES &&
            VerifySymbolAugmentedMirrorFile(finalPath)) {
            StripZoneIdentifierBestEffort(finalPath);
            GrantAppContainerReadExecuteAcl(finalPath);
            outPath = finalPath;
            return true;
        }
        return false;
    }

    StripZoneIdentifierBestEffort(finalPath);
    GrantAppContainerReadExecuteAcl(finalPath);
    outPath = finalPath;
    return true;
}

static void RecordSymbolMirrorManifestEntry(
    const std::wstring& dir,
    const std::wstring& fileName,
    const std::wstring& origSrcPath)
{
    if (dir.empty() || fileName.empty() || origSrcPath.empty()) return;
    const std::wstring manifestPath = dir + L"\\manifest.ini";
    const std::wstring keyLower = ToLowerW(fileName);
    WritePrivateProfileStringW(L"OrigPaths", keyLower.c_str(), origSrcPath.c_str(), manifestPath.c_str());
    GrantAppContainerReadExecuteAcl(manifestPath);
}

// Rebuilds OpenType 'gvar' table cleanly when appending static (zero-variation-delta) glyphs.
// Always upgrades glyphVariationDataOffsets to 32-bit (flags |= 1) to prevent 16-bit overflow.
static bool RebuildGvarForAppendedGlyphs(
    const uint8_t* src,
    size_t len,
    uint16_t oldNumGlyphs,
    uint16_t addedCount,
    std::vector<uint8_t>& outGvar)
{
    outGvar.clear();
    if (!src || len < 20u) return false;
    const uint16_t majorVer      = ReadBE16(src + 0u);
    const uint16_t minorVer      = ReadBE16(src + 2u);
    const uint16_t axisCount     = ReadBE16(src + 4u);
    const uint16_t sharedCount   = ReadBE16(src + 6u);
    const uint32_t sharedOff     = ReadBE32(src + 8u);
    const uint16_t gvarGlyphs    = ReadBE16(src + 12u);
    const uint16_t flags         = ReadBE16(src + 14u);
    const uint32_t dataArrayOff  = ReadBE32(src + 16u);
    if (majorVer != 1u || minorVer != 0u || gvarGlyphs != oldNumGlyphs) return false;

    const bool is32 = (flags & 0x0001u) != 0u;
    const size_t oldOffEntrySz = is32 ? 4u : 2u;
    const size_t oldOffBytes   = (static_cast<size_t>(oldNumGlyphs) + 1u) * oldOffEntrySz;
    const size_t oldTailStart  = 20u + oldOffBytes;
    if (oldTailStart > len) return false;
    if (dataArrayOff < oldTailStart || dataArrayOff > len) return false;
    if (sharedCount > 0u && (sharedOff < oldTailStart || sharedOff > len)) return false;

    std::vector<uint32_t> oldOffs(static_cast<size_t>(oldNumGlyphs) + 1u);
    for (size_t i = 0; i <= oldNumGlyphs; ++i) {
        oldOffs[i] = is32
            ? ReadBE32(src + 20u + i * 4u)
            : (static_cast<uint32_t>(ReadBE16(src + 20u + i * 2u)) * 2u);
        if (static_cast<uint64_t>(dataArrayOff) + oldOffs[i] > len) return false;
        if (i > 0 && oldOffs[i] < oldOffs[i - 1u]) return false;
    }

    const uint16_t newNumGlyphs = static_cast<uint16_t>(oldNumGlyphs + addedCount);
    const size_t newTailStart = 20u + (static_cast<size_t>(newNumGlyphs) + 1u) * 4u;
    const int64_t shift = static_cast<int64_t>(newTailStart) - static_cast<int64_t>(oldTailStart);
    if (shift < 0) return false;

    const uint32_t newSharedOff = (sharedCount > 0u || sharedOff >= oldTailStart)
        ? static_cast<uint32_t>(static_cast<int64_t>(sharedOff) + shift)
        : sharedOff;
    const uint32_t newDataArrayOff = static_cast<uint32_t>(static_cast<int64_t>(dataArrayOff) + shift);
    const uint32_t endOff = oldOffs[oldNumGlyphs];

    outGvar.reserve(newTailStart + (len - oldTailStart));
    PutU16(outGvar, majorVer);
    PutU16(outGvar, minorVer);
    PutU16(outGvar, axisCount);
    PutU16(outGvar, sharedCount);
    PutU32(outGvar, newSharedOff);
    PutU16(outGvar, newNumGlyphs);
    PutU16(outGvar, static_cast<uint16_t>(flags | 0x0001u)); // 32-bit offsets
    PutU32(outGvar, newDataArrayOff);
    for (uint32_t o : oldOffs) PutU32(outGvar, o);
    for (uint16_t k = 0; k < addedCount; ++k) PutU32(outGvar, endOff); // zero delta for appended static symbols
    outGvar.insert(outGvar.end(), src + oldTailStart, src + len);
    return true;
}

// Safely validates or extends OpenType 'HVAR' table so appended static glyphs receive 0 advance/sidebearing delta.
static bool RebuildHvarForAppendedGlyphs(
    const uint8_t* src,
    size_t len,
    uint16_t oldNumGlyphs,
    uint16_t newNumGlyphs,
    std::vector<uint8_t>& outHvar)
{
    outHvar.clear();
    if (!src || len < 20u || newNumGlyphs <= oldNumGlyphs) return false;
    const uint16_t majorVer = ReadBE16(src + 0u);
    const uint16_t minorVer = ReadBE16(src + 2u);
    const uint32_t ivsOff   = ReadBE32(src + 4u);
    const uint32_t awOff    = ReadBE32(src + 8u);
    const uint32_t lsbOff   = ReadBE32(src + 12u);
    const uint32_t rsbOff   = ReadBE32(src + 16u);
    if (majorVer != 1u || minorVer != 0u) return false;
    if (ivsOff < 20u || ivsOff + 8u > len) return false;

    const uint16_t ivsFmt    = ReadBE16(src + ivsOff + 0u);
    const uint16_t dataCount = ReadBE16(src + ivsOff + 6u);
    if (ivsFmt != 1u || dataCount == 0u) return false;
    if (static_cast<uint64_t>(ivsOff) + 8ULL + static_cast<uint64_t>(dataCount) * 4ULL > len) return false;

    struct IvDataInfo {
        size_t   pos = 0;
        uint16_t itemCount = 0;
        uint16_t regIdxCount = 0;
        size_t   rowBytes = 0;
        size_t   dataStart = 0;
        bool     valid = false;
    };
    std::vector<IvDataInfo> ivDatas(dataCount);
    bool     hasZeroPair = false;
    uint32_t zeroOuter   = 0u;
    uint32_t zeroInner   = 0u;

    auto isRowAllZero = [&](uint32_t outer, uint32_t inner) -> bool {
        if (outer >= dataCount || !ivDatas[outer].valid) return false;
        const auto& iv = ivDatas[outer];
        if (inner >= iv.itemCount) return false;
        if (iv.rowBytes == 0u) return true;
        const size_t rOff = iv.dataStart + static_cast<size_t>(inner) * iv.rowBytes;
        if (rOff + iv.rowBytes > len) return false;
        for (size_t j = 0; j < iv.rowBytes; ++j) {
            if (src[rOff + j] != 0u) return false;
        }
        return true;
    };

    for (uint16_t d = 0; d < dataCount; ++d) {
        const uint32_t dRel = ReadBE32(src + ivsOff + 8u + static_cast<size_t>(d) * 4u);
        if (dRel == 0u) continue;
        const size_t pos = static_cast<size_t>(ivsOff) + static_cast<size_t>(dRel);
        if (pos + 6u > len) return false;
        const uint16_t itemCount      = ReadBE16(src + pos + 0u);
        const uint16_t wordDeltaRaw   = ReadBE16(src + pos + 2u);
        const uint16_t regIdxCount    = ReadBE16(src + pos + 4u);
        const bool     longWords      = (wordDeltaRaw & 0x8000u) != 0u;
        const uint16_t wordDeltaCount = static_cast<uint16_t>(wordDeltaRaw & 0x7FFFu);
        if (wordDeltaCount > regIdxCount) return false;
        const size_t rowBytes = longWords
            ? (static_cast<size_t>(wordDeltaCount) * 4u + static_cast<size_t>(regIdxCount - wordDeltaCount) * 2u)
            : (static_cast<size_t>(wordDeltaCount) * 2u + static_cast<size_t>(regIdxCount - wordDeltaCount));
        const size_t dataStart = pos + 6u + static_cast<size_t>(regIdxCount) * 2u;
        if (dataStart + static_cast<size_t>(itemCount) * rowBytes > len) return false;

        ivDatas[d] = { pos, itemCount, regIdxCount, rowBytes, dataStart, true };
        if (!hasZeroPair && itemCount > 0u) {
            if (rowBytes == 0u) {
                hasZeroPair = true;
                zeroOuter = d;
                zeroInner = 0u;
            } else {
                for (uint16_t k = 0; k < itemCount; ++k) {
                    if (isRowAllZero(d, k)) {
                        hasZeroPair = true;
                        zeroOuter = d;
                        zeroInner = k;
                        break;
                    }
                }
            }
        }
    }

    outHvar.assign(src, src + len);

    auto extendDeltaSetIndexMap = [&](uint32_t mapOff, size_t headerFieldOff) -> bool {
        if (mapOff == 0u) return true;
        if (mapOff + 4u > len) return false;
        const uint8_t  fmt       = src[mapOff + 0u];
        const uint8_t  entryFmt  = src[mapOff + 1u];
        if (fmt != 0u && fmt != 1u) return false;
        const size_t   hdrSz     = (fmt == 0u) ? 4u : 6u;
        if (mapOff + hdrSz > len) return false;
        const uint32_t mapCount  = (fmt == 0u) ? ReadBE16(src + mapOff + 2u) : ReadBE32(src + mapOff + 2u);
        const uint32_t innerBits = (entryFmt & 0x0Fu) + 1u;
        const uint32_t entrySize = ((entryFmt >> 4u) & 0x03u) + 1u;
        if (mapCount == 0u || static_cast<uint64_t>(mapOff) + hdrSz + static_cast<uint64_t>(mapCount) * entrySize > len) {
            return false;
        }

        auto readEntry = [&](uint32_t idx, uint32_t& outOuter, uint32_t& outInner) {
            const size_t p = static_cast<size_t>(mapOff) + hdrSz + static_cast<size_t>(idx) * entrySize;
            uint32_t raw = 0u;
            for (uint32_t b = 0; b < entrySize; ++b) raw = (raw << 8u) | src[p + b];
            outOuter = raw >> innerBits;
            outInner = raw & ((1u << innerBits) - 1u);
        };

        uint32_t lastOuter = 0u, lastInner = 0u;
        readEntry(mapCount - 1u, lastOuter, lastInner);

        // Fast path (e.g. SegUIVar.ttf): last map entry already clamps all gid >= oldNumGlyphs to a zero-delta row!
        if (mapCount <= oldNumGlyphs && isRowAllZero(lastOuter, lastInner)) {
            return true;
        }

        if (!hasZeroPair) {
            return false;
        }

        // General path (e.g. bahnschrift.ttf, SitkaVF.ttf): append an extended DeltaSetIndexMap whose entry
        // [oldNumGlyphs] points to (zeroOuter, zeroInner) so all appended static glyphs clamp to 0 delta!
        uint32_t maxOuter = zeroOuter;
        uint32_t maxInner = zeroInner;
        const uint32_t copyCount = std::min<uint32_t>(mapCount, oldNumGlyphs);
        std::vector<std::pair<uint32_t, uint32_t>> entries;
        entries.reserve(static_cast<size_t>(oldNumGlyphs) + 1u);
        for (uint32_t i = 0; i < copyCount; ++i) {
            uint32_t o = 0u, in = 0u;
            readEntry(i, o, in);
            maxOuter = std::max(maxOuter, o);
            maxInner = std::max(maxInner, in);
            entries.emplace_back(o, in);
        }
        while (entries.size() < oldNumGlyphs) {
            maxOuter = std::max(maxOuter, lastOuter);
            maxInner = std::max(maxInner, lastInner);
            entries.emplace_back(lastOuter, lastInner);
        }
        entries.emplace_back(zeroOuter, zeroInner);

        uint32_t newInnerBits = 1u;
        while (newInnerBits < 16u && ((1u << newInnerBits) - 1u) < maxInner) ++newInnerBits;
        if (((1u << newInnerBits) - 1u) < maxInner) return false;
        uint32_t outerBits = 0u;
        while (outerBits < 16u && ((1u << outerBits) - 1u) < maxOuter) ++outerBits;
        const uint32_t totalBits    = newInnerBits + outerBits;
        const uint32_t newEntrySize = std::clamp<uint32_t>((totalBits + 7u) / 8u, 1u, 4u);
        const uint8_t  newEntryFmt  = static_cast<uint8_t>(((newEntrySize - 1u) << 4u) | (newInnerBits - 1u));
        const uint32_t newMapCount  = static_cast<uint32_t>(entries.size());
        const uint8_t  newFmt       = (newMapCount <= 65535u) ? 0u : 1u;

        while (outHvar.size() & 3u) outHvar.push_back(0u);
        if (outHvar.size() > 0xFFFFFFFFu) return false;
        WriteU32At(outHvar, headerFieldOff, static_cast<uint32_t>(outHvar.size()));

        PutU8(outHvar, newFmt);
        PutU8(outHvar, newEntryFmt);
        if (newFmt == 0u) PutU16(outHvar, static_cast<uint16_t>(newMapCount));
        else              PutU32(outHvar, newMapCount);

        for (const auto& kv : entries) {
            const uint32_t packed = (kv.first << newInnerBits) | kv.second;
            for (int b = static_cast<int>(newEntrySize) - 1; b >= 0; --b) {
                PutU8(outHvar, static_cast<uint8_t>((packed >> (b * 8)) & 0xFFu));
            }
        }
        return true;
    };

    // Branch A: implicit 1:1 advanceWidth mapping (CascadiaMono/Code with rowBytes==0, AND Google Fonts /
    // fonttools Variable Fonts like NotoSansKR-VF, Inter VF, Roboto VF, Pretendard VF with rowBytes > 0!)
    if (awOff == 0u) {
        if (!ivDatas[0].valid || ivDatas[0].itemCount > oldNumGlyphs) {
            return false;
        }
        if (ivDatas[0].rowBytes == 0u) {
            WriteBE16At(outHvar, ivDatas[0].pos, newNumGlyphs);
        } else {
            const uint32_t extraItems = static_cast<uint32_t>(newNumGlyphs) - static_cast<uint32_t>(ivDatas[0].itemCount);
            const uint64_t addBytes   = static_cast<uint64_t>(extraItems) * static_cast<uint64_t>(ivDatas[0].rowBytes);
            if (addBytes > 16ULL * 1024ULL * 1024ULL) {
                return false;
            }
            const size_t data0End = ivDatas[0].dataStart + static_cast<size_t>(ivDatas[0].itemCount) * ivDatas[0].rowBytes;
            if (data0End == len) {
                // Fast in-place extension: data[0] sits at the very end of HVAR (e.g. NotoSansKR-VF.ttf)
                WriteBE16At(outHvar, ivDatas[0].pos, newNumGlyphs);
                outHvar.insert(outHvar.end(), static_cast<size_t>(addBytes), 0u);
            } else {
                // Relocate data[0] to the end of outHvar and repoint itemVariationDataOffsets[0] cleanly
                while (outHvar.size() & 3u) outHvar.push_back(0u);
                const size_t newDataPos = outHvar.size();
                if (newDataPos < ivsOff || (newDataPos - ivsOff) > 0xFFFFFFFFu) {
                    return false;
                }
                WriteU32At(outHvar, ivsOff + 8u, static_cast<uint32_t>(newDataPos - ivsOff));
                outHvar.insert(outHvar.end(), src + ivDatas[0].pos, src + data0End);
                WriteBE16At(outHvar, newDataPos, newNumGlyphs);
                outHvar.insert(outHvar.end(), static_cast<size_t>(addBytes), 0u);
            }
            if (!hasZeroPair && extraItems > 0u) {
                hasZeroPair = true;
                zeroOuter   = 0u;
                zeroInner   = ivDatas[0].itemCount;
            }
        }
    } else {
        // Branch B: explicit advanceWidth DeltaSetIndexMap (e.g. SegUIVar.ttf, bahnschrift.ttf, SitkaVF.ttf)
        if (!extendDeltaSetIndexMap(awOff, 8u)) {
            return false;
        }
    }

    // Optional LSB / RSB DeltaSetIndexMaps (clamped cleanly to a zero-delta row for appended static glyphs)
    if (!extendDeltaSetIndexMap(lsbOff, 12u) || !extendDeltaSetIndexMap(rsbOff, 16u)) {
        return false;
    }

    return true;
}

} // namespace

bool IsFontPathEligibleForSaeotSymbols(const std::wstring& fontPath) noexcept {
    if (fontPath.size() < 5u) return false;
    const std::wstring low = ToLowerW(fontPath);
    // Support TrueType (.ttf, including Variable Fonts) and TrueType Collections (.ttc); skip .otf/.fon
    const bool isTtf = (low.compare(low.size() - 4u, 4u, L".ttf") == 0);
    const bool isTtc = (low.compare(low.size() - 4u, 4u, L".ttc") == 0);
    if (!isTtf && !isTtc) return false;
    // Never recursively re-mirror our own caches or saeot_symbols.ttf
    if (low.find(L"\\saeot\\ebdt_cache\\") != std::wstring::npos ||
        low.find(L"\\saeot\\unhint_cache\\") != std::wstring::npos ||
        low.find(L"\\saeot\\sym_fonts\\") != std::wstring::npos ||
        low.find(L"\\saeot\\fonts\\") != std::wstring::npos) {
        return false;
    }

    const size_t sl = low.find_last_of(L"\\/");
    const std::wstring file = (sl == std::wstring::npos) ? low : low.substr(sl + 1u);
    const std::wstring stem = file.substr(0u, file.size() - 4u);

    // Strictly skip Windows UI PUA icon fonts, third-party icon packs (FontAwesome/Material/Fluent/
    // MahApps/Nerd), color emoji fonts, symbol-charset fonts, & EUDC
    if (stem == L"saeot_symbols" ||
        stem == L"segoeicons" ||
        stem == L"segmdl2" ||
        stem == L"holomdl2" ||
        stem.find(L"mdl2") != std::wstring::npos ||
        stem == L"seguiemj" ||
        stem == L"seguisym" ||
        stem == L"symbol" ||
        stem == L"marlett" ||
        stem == L"webdings" ||
        stem == L"eudc" ||
        stem == L"opens___" ||
        stem.rfind(L"wingding", 0u) == 0u ||
        stem.rfind(L"wingdng", 0u) == 0u ||
        stem.rfind(L"msofp_", 0u) == 0u ||
        stem.find(L"officefontspreview") != std::wstring::npos ||
        stem.find(L"emoji") != std::wstring::npos ||
        stem.find(L"fontawesome") != std::wstring::npos ||
        stem.find(L"font awesome") != std::wstring::npos ||
        stem.find(L"fa-solid") != std::wstring::npos ||
        stem.find(L"fa-regular") != std::wstring::npos ||
        stem.find(L"fa-brands") != std::wstring::npos ||
        stem.find(L"materialicons") != std::wstring::npos ||
        stem.find(L"materialdesignicons") != std::wstring::npos ||
        stem.find(L"fluenticons") != std::wstring::npos ||
        stem.find(L"fluentsystemicons") != std::wstring::npos ||
        stem.find(L"icomoon") != std::wstring::npos ||
        stem.find(L"ionicons") != std::wstring::npos ||
        stem.find(L"codicon") != std::wstring::npos ||
        stem.find(L"octicons") != std::wstring::npos ||
        stem.find(L"devicons") != std::wstring::npos ||
        stem.find(L"nerd") != std::wstring::npos ||
        stem.find(L"dingbat") != std::wstring::npos ||
        stem.find(L"weathericons") != std::wstring::npos ||
        stem.find(L"bootstrap-icons") != std::wstring::npos ||
        stem.find(L"remixicon") != std::wstring::npos ||
        stem.find(L"feather") != std::wstring::npos ||
        stem.find(L"mahapps") != std::wstring::npos ||
        stem.find(L"entypo") != std::wstring::npos ||
        stem.find(L"modernuiicons") != std::wstring::npos ||
        stem.find(L"typicons") != std::wstring::npos ||
        stem.find(L"foundation-icons") != std::wstring::npos ||
        stem.find(L"simple-line-icons") != std::wstring::npos ||
        stem.find(L"themify") != std::wstring::npos ||
        stem.find(L"tabler-icons") != std::wstring::npos ||
        stem.find(L"lucide") != std::wstring::npos ||
        stem.find(L"phosphor") != std::wstring::npos ||
        stem.find(L"heroicons") != std::wstring::npos ||
        stem.find(L"boxicon") != std::wstring::npos ||
        stem.find(L"barcode") != std::wstring::npos ||
        stem.find(L"qrcode") != std::wstring::npos ||
        stem.find(L"powerline") != std::wstring::npos ||
        stem.find(L"braille") != std::wstring::npos ||
        stem.find(L"bravura") != std::wstring::npos ||
        stem.find(L"petaluma") != std::wstring::npos ||
        stem.find(L"mscore") != std::wstring::npos ||
        stem.find(L"symbola") != std::wstring::npos ||
        stem.find(L"glyphicons") != std::wstring::npos ||
        stem.find(L"webicon") != std::wstring::npos) {
        return false;
    }
    return true;
}

bool ValidateSfntBufferWithDirectWrite(const std::vector<uint8_t>& sfntBytes) noexcept {
    if (sfntBytes.size() < 128u || sfntBytes.size() > 64ULL * 1024ULL * 1024ULL) {
        return false;
    }

    // Always hold an explicit per-call LoadLibraryW reference to eliminate multithreaded unload races.
    HMODULE hDw = LoadLibraryW(L"dwrite.dll");
    if (!hDw) {
        return true; // DirectWrite unavailable on host -> fall back to structural validation
    }

    using FnDwCreate = HRESULT(WINAPI*)(DWRITE_FACTORY_TYPE, REFIID, IUnknown**);
    auto pCreate = reinterpret_cast<FnDwCreate>(GetProcAddress(hDw, "DWriteCreateFactory"));
    if (!pCreate) {
        FreeLibrary(hDw);
        return true;
    }

    bool valid = false;
    bool checkedWithDWrite = false;
    IUnknown* unk = nullptr;
    if (SUCCEEDED(pCreate(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory5), &unk)) && unk) {
        IDWriteFactory5* fac5 = nullptr;
        if (SUCCEEDED(unk->QueryInterface(__uuidof(IDWriteFactory5), reinterpret_cast<void**>(&fac5))) && fac5) {
            IDWriteInMemoryFontFileLoader* memLoader = nullptr;
            if (SUCCEEDED(fac5->CreateInMemoryFontFileLoader(&memLoader)) && memLoader) {
                if (SUCCEEDED(fac5->RegisterFontFileLoader(memLoader))) {
                    checkedWithDWrite = true;
                    IDWriteFontFile* fontFile = nullptr;
                    if (SUCCEEDED(memLoader->CreateInMemoryFontFileReference(
                            fac5, sfntBytes.data(), static_cast<UINT32>(sfntBytes.size()), nullptr, &fontFile)) &&
                        fontFile) {
                        BOOL isSupported = FALSE;
                        DWRITE_FONT_FILE_TYPE fileType = DWRITE_FONT_FILE_TYPE_UNKNOWN;
                        DWRITE_FONT_FACE_TYPE faceType = DWRITE_FONT_FACE_TYPE_UNKNOWN;
                        UINT32 numFaces = 0;
                        if (SUCCEEDED(fontFile->Analyze(&isSupported, &fileType, &faceType, &numFaces)) &&
                            isSupported &&
                            faceType != DWRITE_FONT_FACE_TYPE_UNKNOWN &&
                            numFaces >= 1u && numFaces <= 64u) {
                            bool allFacesOk = true;
                            for (UINT32 fi = 0; fi < numFaces; ++fi) {
                                IDWriteFontFace* face = nullptr;
                                if (FAILED(fac5->CreateFontFace(
                                        faceType, 1u, &fontFile, fi, DWRITE_FONT_SIMULATIONS_NONE, &face)) ||
                                    !face) {
                                    allFacesOk = false;
                                    break;
                                }
                                const UINT16 gCount = face->GetGlyphCount();
                                face->Release();
                                if (gCount == 0u) {
                                    allFacesOk = false;
                                    break;
                                }
                            }
                            valid = allFacesOk;
                        }
                        fontFile->Release();
                    }
                    fac5->UnregisterFontFileLoader(memLoader);
                }
                memLoader->Release();
            }
            fac5->Release();
        }
        unk->Release();
    }

    FreeLibrary(hDw);
    return checkedWithDWrite ? valid : true;
}

bool AugmentTrueTypeBufferWithSaeotSymbols(std::vector<uint8_t>& sfntBytes, uint32_t* outAddedCodepoints) {
    if (outAddedCodepoints) *outAddedCodepoints = 0u;
    const size_t fileSize = sfntBytes.size();
    if (fileSize < 128u || fileSize > 64ULL * 1024ULL * 1024ULL) return false;

    const uint8_t* src = sfntBytes.data();
    const uint32_t magic = ReadBE32(src);
    const bool isTtc = (magic == MakeTagBE('t', 't', 'c', 'f'));

    std::vector<uint32_t> faceOffs;
    if (isTtc) {
        const uint32_t numFonts = ReadBE32(src + 8u);
        if (numFonts == 0u || numFonts > 64u) return false;
        if (12u + static_cast<size_t>(numFonts) * 4u > fileSize) return false;
        faceOffs.reserve(numFonts);
        for (uint32_t i = 0; i < numFonts; ++i) {
            faceOffs.push_back(ReadBE32(src + 12u + static_cast<size_t>(i) * 4u));
        }
    } else if (magic == 0x00010000u || magic == MakeTagBE('t', 'r', 'u', 'e')) {
        faceOffs.push_back(0u);
    } else {
        return false; // Refuse CFF/OTF ('OTTO') or invalid headers
    }

    struct SrcTbl {
        uint32_t tag = 0;
        uint32_t off = 0;
        uint32_t len = 0;
    };
    struct FaceCtx {
        uint32_t sfntVer = 0;
        std::vector<SrcTbl> srcTables;
        SrcTbl tHead{}, tHhea{}, tMaxp{}, tHmtx{}, tLoca{}, tGlyf{}, tCmap{}, tPost{}, tOs2{}, tVhea{}, tVmtx{}, tGvar{}, tHvar{};
        bool isVariable = false;
        uint16_t hostUpem = 0;
        int16_t  oldLocaFmt = 0;
        uint16_t oldNumGlyphs = 0;
        uint16_t oldNumHMet = 0;
        uint16_t monoCellAdv = 0; // > 0 if face is monospaced (1-cell advance in design units)
        std::map<uint32_t, uint16_t> cpToGid;
        std::vector<uint8_t> preservedFmt14;

        // Rebuilt per-face tables
        std::vector<uint8_t> newHead, newHhea, newMaxp, newHmtx, newCmap, newPost, newOs2, newVhea, newVmtx, newGvar, newHvar;
        bool replacePost = false;
        bool replaceOs2  = false;
        bool hasVertical = false;
        bool replaceGvar = false;
        bool replaceHvar = false;
    };
    struct GlyfGroup {
        uint16_t hostUpem = 0;
        int16_t  oldLocaFmt = 0;
        uint16_t oldNumGlyphs = 0;
        uint16_t newNumGlyphs = 0;
        std::vector<uint32_t> oldGlyfOffs;
        std::vector<size_t>   faceIndices;
        std::vector<EncodedGlyphMeta> addedGlyphs;
        std::vector<uint16_t>         addedGlyphVariant; // 0 = proportional, > 0 = monoCellAdv
        // Maps variant (0 = proportional, >0 = monoCellAdv) -> [sgi -> appended GID (0 if unused)]
        std::map<uint16_t, std::vector<uint16_t>> variantGroupIdxToGid;
        std::vector<uint8_t>  newGlyf;
        std::vector<uint8_t>  newLoca;
    };

    std::vector<FaceCtx> faces(faceOffs.size());
    std::map<std::pair<uint32_t, uint32_t>, GlyfGroup> glyfGroups;

    for (size_t fi = 0; fi < faceOffs.size(); ++fi) {
        const size_t fo = static_cast<size_t>(faceOffs[fi]);
        if (fo + 12u > fileSize) return false;
        auto& f = faces[fi];
        f.sfntVer = ReadBE32(src + fo);
        if (f.sfntVer != 0x00010000u && f.sfntVer != MakeTagBE('t', 'r', 'u', 'e')) return false;
        const uint16_t origNumTables = ReadBE16(src + fo + 4u);
        if (origNumTables == 0u || origNumTables > 256u) return false;
        if (fo + 12u + static_cast<size_t>(origNumTables) * 16u > fileSize) return false;

        f.srcTables.reserve(origNumTables);
        for (uint16_t i = 0; i < origNumTables; ++i) {
            const uint8_t* rec = src + fo + 12u + static_cast<size_t>(i) * 16u;
            const SrcTbl t{ ReadBE32(rec), ReadBE32(rec + 8u), ReadBE32(rec + 12u) };
            if (static_cast<uint64_t>(t.off) + static_cast<uint64_t>(t.len) > fileSize) return false;

            // Refuse CFF/CFF2, Color Emoji, or VVAR (vertical variations)
            if (t.tag == MakeTagBE('C','F','F',' ') || t.tag == MakeTagBE('C','F','F','2') ||
                t.tag == MakeTagBE('C','O','L','R') || t.tag == MakeTagBE('C','P','A','L') ||
                t.tag == MakeTagBE('C','B','D','T') || t.tag == MakeTagBE('C','B','L','C') ||
                t.tag == MakeTagBE('s','b','i','x') || t.tag == MakeTagBE('S','V','G',' ') ||
                t.tag == MakeTagBE('V','V','A','R')) {
                return false;
            }
            if (t.tag == MakeTagBE('f','v','a','r') || t.tag == MakeTagBE('g','v','a','r') ||
                t.tag == MakeTagBE('H','V','A','R')) {
                f.isVariable = true;
            }

            f.srcTables.push_back(t);
            if      (t.tag == MakeTagBE('h','e','a','d')) f.tHead = t;
            else if (t.tag == MakeTagBE('h','h','e','a')) f.tHhea = t;
            else if (t.tag == MakeTagBE('m','a','x','p')) f.tMaxp = t;
            else if (t.tag == MakeTagBE('h','m','t','x')) f.tHmtx = t;
            else if (t.tag == MakeTagBE('l','o','c','a')) f.tLoca = t;
            else if (t.tag == MakeTagBE('g','l','y','f')) f.tGlyf = t;
            else if (t.tag == MakeTagBE('c','m','a','p')) f.tCmap = t;
            else if (t.tag == MakeTagBE('p','o','s','t')) f.tPost = t;
            else if (t.tag == MakeTagBE('O','S','/','2')) f.tOs2  = t;
            else if (t.tag == MakeTagBE('v','h','e','a')) f.tVhea = t;
            else if (t.tag == MakeTagBE('v','m','t','x')) f.tVmtx = t;
            else if (t.tag == MakeTagBE('g','v','a','r')) f.tGvar = t;
            else if (t.tag == MakeTagBE('H','V','A','R')) f.tHvar = t;
        }

        if (isTtc && f.isVariable) return false; // Refuse variable TTC collections for safety
        if (f.tHead.len < 54u || f.tHhea.len < 36u || f.tMaxp.len < 32u ||
            f.tHmtx.len < 4u || f.tLoca.len < 4u || f.tGlyf.len == 0u || f.tCmap.len < 4u) {
            return false;
        }

        f.hostUpem     = ReadBE16(src + f.tHead.off + 18u);
        f.oldLocaFmt   = ReadBES16(src + f.tHead.off + 50u);
        f.oldNumGlyphs = ReadBE16(src + f.tMaxp.off + 4u);
        f.oldNumHMet   = ReadBE16(src + f.tHhea.off + 34u);
        if (f.hostUpem < 16u || f.hostUpem > 16384u ||
            f.oldNumGlyphs == 0u || (f.oldLocaFmt != 0 && f.oldLocaFmt != 1) ||
            f.oldNumHMet == 0u || f.oldNumHMet > f.oldNumGlyphs) {
            return false;
        }

        const size_t needLoca = (static_cast<size_t>(f.oldNumGlyphs) + 1u) * (f.oldLocaFmt == 0 ? 2u : 4u);
        const size_t needHmtx = static_cast<size_t>(f.oldNumHMet) * 4u + static_cast<size_t>(f.oldNumGlyphs - f.oldNumHMet) * 2u;
        if (f.tLoca.len < needLoca || f.tHmtx.len < needHmtx) return false;

        if (!ParseUnicodeCmapForAugment(src + f.tCmap.off, f.tCmap.len, f.oldNumGlyphs, f.cpToGid, f.preservedFmt14)) {
            return false;
        }

        // Binary-level compatibility shield:
        // 1) Refuse unnamed icon/symbol/barcode/music/ornament fonts that lack a normal text alphabet.
        // 2) Refuse unnamed Nerd Fonts / giant PUA icon packs whose custom PUA maps heavily overlap our symbols.
        uint32_t asciiUpper = 0u, asciiLower = 0u, nonLatinText = 0u;
        uint32_t totalPua = 0u, saeotPuaOverlap = 0u;
        for (const auto& kv : f.cpToGid) {
            const uint32_t cp = kv.first;
            if (cp >= 0x0041u && cp <= 0x005Au) {
                ++asciiUpper;
            } else if (cp >= 0x0061u && cp <= 0x007Au) {
                ++asciiLower;
            } else if ((cp >= 0xAC00u && cp <= 0xD7A3u) || // Hangul Syllables
                       (cp >= 0x4E00u && cp <= 0x9FFFu) || // CJK Unified Ideographs
                       (cp >= 0x3040u && cp <= 0x30FFu) || // Hiragana & Katakana
                       (cp >= 0x0410u && cp <= 0x044Fu) || // Cyrillic
                       (cp >= 0x0391u && cp <= 0x03C9u) || // Greek
                       (cp >= 0x0621u && cp <= 0x064Au) || // Arabic
                       (cp >= 0x05D0u && cp <= 0x05EAu) || // Hebrew
                       (cp >= 0x0904u && cp <= 0x0939u)) { // Devanagari
                ++nonLatinText;
            } else if (cp >= 0xE000u && cp <= 0xF8FFu) {
                ++totalPua;
                if (IsSaeotSymbolCodepoint(cp)) {
                    ++saeotPuaOverlap;
                }
            }
        }
        if (asciiUpper < 20u && asciiLower < 20u && nonLatinText < 20u) {
            return false;
        }
        if (totalPua >= 500u && saeotPuaOverlap >= 40u) {
            return false;
        }

        f.monoCellAdv = DetectMonospaceCellAdvance(
            f.cpToGid, src + f.tHmtx.off, f.oldNumHMet, f.oldNumGlyphs, f.hostUpem);

        auto& grp = glyfGroups[{ f.tGlyf.off, f.tLoca.off }];
        if (grp.faceIndices.empty()) {
            grp.hostUpem     = f.hostUpem;
            grp.oldLocaFmt   = f.oldLocaFmt;
            grp.oldNumGlyphs = f.oldNumGlyphs;
            grp.oldGlyfOffs.resize(static_cast<size_t>(f.oldNumGlyphs) + 1u);
            for (uint32_t g = 0u; g <= f.oldNumGlyphs; ++g) {
                grp.oldGlyfOffs[g] = (f.oldLocaFmt == 0)
                    ? static_cast<uint32_t>(ReadBE16(src + f.tLoca.off + static_cast<size_t>(g) * 2u)) * 2u
                    : ReadBE32(src + f.tLoca.off + static_cast<size_t>(g) * 4u);
                if (grp.oldGlyfOffs[g] > f.tGlyf.len || (g > 0u && grp.oldGlyfOffs[g] < grp.oldGlyfOffs[g - 1u])) {
                    return false;
                }
            }
        } else {
            if (grp.hostUpem != f.hostUpem || grp.oldLocaFmt != f.oldLocaFmt || grp.oldNumGlyphs != f.oldNumGlyphs) {
                return false;
            }
        }
        grp.faceIndices.push_back(fi);
    }

    // Build shared augmented glyf/loca per unique (glyfOff, locaOff) group & update every sub-face
    const auto& symGroups = GetSaeotSymbolGlyphGroups();
    uint32_t totalAddedCodepoints = 0u;

    for (auto& gkv : glyfGroups) {
        const uint32_t glyfOff = gkv.first.first;
        GlyfGroup& grp = gkv.second;
        const float scale = static_cast<float>(grp.hostUpem) / static_cast<float>(kUpem);

        // Collect distinct width variants across all faces sharing this glyf/loca group:
        // standalone fonts & uniform TTCs have 1 variant; mixed TTCs (e.g. gulim.ttc = Gulim + GulimChe,
        // msgothic.ttc = MS PGothic + MS Gothic) get proportional glyphs for proportional faces AND
        // exact 1-cell monospace-fitted glyphs for monospaced faces!
        std::set<uint16_t> distinctVariants;
        for (size_t fi : grp.faceIndices) {
            distinctVariants.insert(faces[fi].monoCellAdv);
        }

        for (uint16_t variantCellAdv : distinctVariants) {
            auto& gidMap = grp.variantGroupIdxToGid[variantCellAdv];
            gidMap.assign(symGroups.size(), 0u);

            for (size_t sgi = 0; sgi < symGroups.size(); ++sgi) {
                bool anyFaceNeeds = false;
                for (size_t fi : grp.faceIndices) {
                    if (faces[fi].monoCellAdv != variantCellAdv) continue;
                    for (uint32_t cp : symGroups[sgi].codepoints) {
                        if (faces[fi].cpToGid.find(cp) == faces[fi].cpToGid.end()) {
                            anyFaceNeeds = true;
                            break;
                        }
                    }
                    if (anyFaceNeeds) break;
                }
                if (!anyFaceNeeds) continue;

                const uint32_t nextGid = static_cast<uint32_t>(grp.oldNumGlyphs) + static_cast<uint32_t>(grp.addedGlyphs.size());
                if (nextGid >= 65534u) return false;
                const BuiltGlyph fitted = (variantCellAdv > 0u)
                    ? ScaleBuiltGlyphForMonospace(symGroups[sgi].glyph, scale, variantCellAdv)
                    : ScaleBuiltGlyph(symGroups[sgi].glyph, scale);
                grp.addedGlyphs.push_back(EncodeSimpleGlyph(fitted));
                grp.addedGlyphVariant.push_back(variantCellAdv);
                gidMap[sgi] = static_cast<uint16_t>(nextGid);
            }
        }

        if (grp.addedGlyphs.empty()) continue;
        grp.newNumGlyphs = static_cast<uint16_t>(grp.oldNumGlyphs + grp.addedGlyphs.size());

        // 1. Rebuild shared glyf + 32-bit loca (original glyph bytes 0..oldGlyfOffs[oldNumGlyphs] bit-identical!)
        // Pad to 4-byte boundary BEFORE appending symbol glyphs so every appended glyph offset is strictly 4-byte aligned.
        grp.newGlyf.assign(src + glyfOff, src + glyfOff + grp.oldGlyfOffs[grp.oldNumGlyphs]);
        while ((grp.newGlyf.size() & 3u) != 0u) grp.newGlyf.push_back(0u);
        grp.newLoca.reserve((static_cast<size_t>(grp.newNumGlyphs) + 1u) * 4u);
        for (uint32_t i = 0u; i < grp.oldNumGlyphs; ++i) PutU32(grp.newLoca, grp.oldGlyfOffs[i]);
        for (const auto& ag : grp.addedGlyphs) {
            PutU32(grp.newLoca, static_cast<uint32_t>(grp.newGlyf.size()));
            grp.newGlyf.insert(grp.newGlyf.end(), ag.glyfBytes.begin(), ag.glyfBytes.end());
        }
        PutU32(grp.newLoca, static_cast<uint32_t>(grp.newGlyf.size()));

        // 2. Rebuild per-face tables (hmtx, hhea, vmtx/vhea, maxp, head, cmap, post, OS/2, gvar, HVAR)
        for (size_t fi : grp.faceIndices) {
            auto& f = faces[fi];
            const auto& faceGidMap = grp.variantGroupIdxToGid[f.monoCellAdv];
            uint32_t faceAddedCps = 0u;
            uint32_t minAddedCp = 0x10FFFFu;
            uint32_t maxAddedCp = 0u;
            bool anyNonBmpAdded = false;

            for (size_t sgi = 0; sgi < symGroups.size(); ++sgi) {
                const uint16_t gid = (sgi < faceGidMap.size()) ? faceGidMap[sgi] : 0u;
                if (gid == 0u) continue;
                for (uint32_t cp : symGroups[sgi].codepoints) {
                    if (f.cpToGid.find(cp) == f.cpToGid.end()) {
                        f.cpToGid[cp] = gid;
                        minAddedCp = std::min(minAddedCp, cp);
                        maxAddedCp = std::max(maxAddedCp, cp);
                        if (cp > 0xFFFFu) anyNonBmpAdded = true;
                        ++faceAddedCps;
                    }
                }
            }
            totalAddedCodepoints += faceAddedCps;

            // hmtx + hhea
            f.newHmtx.reserve(static_cast<size_t>(grp.newNumGlyphs) * 4u);
            uint16_t lastAdv = 0u;
            for (uint32_t i = 0u; i < f.oldNumHMet; ++i) {
                const uint8_t* p = src + f.tHmtx.off + static_cast<size_t>(i) * 4u;
                lastAdv = ReadBE16(p);
                f.newHmtx.insert(f.newHmtx.end(), p, p + 4u);
            }
            for (uint32_t i = f.oldNumHMet; i < f.oldNumGlyphs; ++i) {
                const uint8_t* p = src + f.tHmtx.off + static_cast<size_t>(f.oldNumHMet) * 4u + static_cast<size_t>(i - f.oldNumHMet) * 2u;
                PutU16(f.newHmtx, lastAdv);
                f.newHmtx.push_back(p[0]);
                f.newHmtx.push_back(p[1]);
            }
            f.newHhea.assign(src + f.tHhea.off, src + f.tHhea.off + f.tHhea.len);
            uint16_t advMax    = ReadBE16(f.newHhea.data() + 10u);
            int16_t  minLsb    = ReadBES16(f.newHhea.data() + 12u);
            int16_t  minRsb    = ReadBES16(f.newHhea.data() + 14u);
            int16_t  xMaxExt   = ReadBES16(f.newHhea.data() + 16u);
            for (size_t k = 0; k < grp.addedGlyphs.size(); ++k) {
                const auto& ag = grp.addedGlyphs[k];
                const bool belongsToFaceVariant = (grp.addedGlyphVariant[k] == f.monoCellAdv);
                // Keep unreferenced other-variant glyph slots in mixed TTCs within this face's
                // monospace cell width so hhea.advanceWidthMax is strictly spec-compliant and never inflated.
                const uint16_t slotAdv = (!belongsToFaceVariant && f.monoCellAdv > 0u)
                    ? f.monoCellAdv
                    : ag.advance;
                PutU16(f.newHmtx, slotAdv);
                PutS16(f.newHmtx, ag.lsb);
                advMax = std::max(advMax, slotAdv);
                if (belongsToFaceVariant && !ag.glyfBytes.empty()) {
                    minLsb = std::min(minLsb, ag.lsb);
                    const int32_t rsb32 = static_cast<int32_t>(slotAdv) -
                        (static_cast<int32_t>(ag.lsb) + (static_cast<int32_t>(ag.xMax) - static_cast<int32_t>(ag.xMin)));
                    const int16_t rsb16 = static_cast<int16_t>(std::clamp<int32_t>(rsb32, -32768, 32767));
                    minRsb = std::min(minRsb, rsb16);
                    const int32_t ext32 = static_cast<int32_t>(ag.lsb) +
                        (static_cast<int32_t>(ag.xMax) - static_cast<int32_t>(ag.xMin));
                    const int16_t ext16 = static_cast<int16_t>(std::clamp<int32_t>(ext32, -32768, 32767));
                    xMaxExt = std::max(xMaxExt, ext16);
                }
            }
            WriteBE16At(f.newHhea, 10u, advMax);
            WriteBE16At(f.newHhea, 12u, static_cast<uint16_t>(minLsb));
            WriteBE16At(f.newHhea, 14u, static_cast<uint16_t>(minRsb));
            WriteBE16At(f.newHhea, 16u, static_cast<uint16_t>(xMaxExt));
            WriteBE16At(f.newHhea, 34u, grp.newNumGlyphs);

            // vmtx + vhea (if present)
            if (f.tVhea.len >= 36u && f.tVmtx.len >= 4u) {
                const uint16_t oldNumVMet = ReadBE16(src + f.tVhea.off + 34u);
                if (oldNumVMet > 0u && oldNumVMet <= f.oldNumGlyphs) {
                    const size_t needVmtx = static_cast<size_t>(oldNumVMet) * 4u + static_cast<size_t>(f.oldNumGlyphs - oldNumVMet) * 2u;
                    if (f.tVmtx.len >= needVmtx) {
                        f.hasVertical = true;
                        f.newVhea.assign(src + f.tVhea.off, src + f.tVhea.off + f.tVhea.len);
                        f.newVmtx.reserve(static_cast<size_t>(grp.newNumGlyphs) * 4u);
                        uint16_t lastVAdv = f.hostUpem;
                        for (uint32_t i = 0u; i < oldNumVMet; ++i) {
                            const uint8_t* p = src + f.tVmtx.off + static_cast<size_t>(i) * 4u;
                            lastVAdv = ReadBE16(p);
                            f.newVmtx.insert(f.newVmtx.end(), p, p + 4u);
                        }
                        for (uint32_t i = oldNumVMet; i < f.oldNumGlyphs; ++i) {
                            const uint8_t* p = src + f.tVmtx.off + static_cast<size_t>(oldNumVMet) * 4u + static_cast<size_t>(i - oldNumVMet) * 2u;
                            PutU16(f.newVmtx, lastVAdv);
                            f.newVmtx.push_back(p[0]);
                            f.newVmtx.push_back(p[1]);
                        }
                        uint16_t vAdvMax = ReadBE16(f.newVhea.data() + 10u);
                        for (const auto& ag : grp.addedGlyphs) {
                            const int32_t gh = static_cast<int32_t>(ag.yMax) - static_cast<int32_t>(ag.yMin);
                            const int16_t tsb = static_cast<int16_t>(std::clamp<int32_t>((static_cast<int32_t>(f.hostUpem) - gh) / 2, 0, static_cast<int32_t>(f.hostUpem)));
                            PutU16(f.newVmtx, f.hostUpem);
                            PutS16(f.newVmtx, tsb);
                            vAdvMax = std::max(vAdvMax, f.hostUpem);
                        }
                        WriteBE16At(f.newVhea, 10u, vAdvMax);
                        WriteBE16At(f.newVhea, 34u, grp.newNumGlyphs);
                    }
                }
            }

            // Variable Font gvar + HVAR (e.g. SegUIVar.ttf, CascadiaMono.ttf, CascadiaCode.ttf, bahnschrift.ttf)
            if (f.tGvar.len > 0u) {
                if (!RebuildGvarForAppendedGlyphs(src + f.tGvar.off, f.tGvar.len, f.oldNumGlyphs,
                                                  static_cast<uint16_t>(grp.addedGlyphs.size()), f.newGvar)) {
                    return false;
                }
                f.replaceGvar = true;
            }
            if (f.tHvar.len > 0u) {
                if (!RebuildHvarForAppendedGlyphs(src + f.tHvar.off, f.tHvar.len, f.oldNumGlyphs,
                                                  grp.newNumGlyphs, f.newHvar)) {
                    return false;
                }
                f.replaceHvar = true;
            }

            // maxp + head
            f.newMaxp.assign(src + f.tMaxp.off, src + f.tMaxp.off + f.tMaxp.len);
            uint16_t maxPts      = ReadBE16(f.newMaxp.data() + 6u);
            uint16_t maxContours = ReadBE16(f.newMaxp.data() + 8u);
            f.newHead.assign(src + f.tHead.off, src + f.tHead.off + f.tHead.len);
            int16_t hXMin = ReadBES16(f.newHead.data() + 36u);
            int16_t hYMin = ReadBES16(f.newHead.data() + 38u);
            int16_t hXMax = ReadBES16(f.newHead.data() + 40u);
            int16_t hYMax = ReadBES16(f.newHead.data() + 42u);
            for (const auto& ag : grp.addedGlyphs) {
                maxPts      = std::max(maxPts, ag.pointCount);
                maxContours = std::max(maxContours, ag.contourCount);
                if (!ag.glyfBytes.empty()) {
                    hXMin = std::min(hXMin, ag.xMin);
                    hYMin = std::min(hYMin, ag.yMin);
                    hXMax = std::max(hXMax, ag.xMax);
                    hYMax = std::max(hYMax, ag.yMax);
                }
            }
            WriteBE16At(f.newMaxp, 4u, grp.newNumGlyphs);
            WriteBE16At(f.newMaxp, 6u, maxPts);
            WriteBE16At(f.newMaxp, 8u, maxContours);

            // Bump head.fontRevision (+1 LSB) and head.modified (+1s) so when a user also has the exact
            // un-augmented font registered in HKCU\...\Fonts, Windows DirectWrite FontCache deterministically
            // prioritizes the symbol-augmented (saeot) mirror instead of tie-breaking arbitrarily!
            if (f.newHead.size() >= 36u) {
                const uint32_t origRev = ReadBE32(f.newHead.data() + 4u);
                if (origRev < 0xFFFFFFFFu) {
                    WriteU32At(f.newHead, 4u, origRev + 1u);
                }
                const uint64_t modHi = ReadBE32(f.newHead.data() + 28u);
                const uint64_t modLo = ReadBE32(f.newHead.data() + 32u);
                const uint64_t origMod = (modHi << 32) | modLo;
                if (origMod < 0xFFFFFFFFFFFFFFFFULL) {
                    const uint64_t newMod = origMod + 1ULL;
                    WriteU32At(f.newHead, 28u, static_cast<uint32_t>(newMod >> 32));
                    WriteU32At(f.newHead, 32u, static_cast<uint32_t>(newMod & 0xFFFFFFFFULL));
                }
            }

            WriteU32At(f.newHead, 8u, 0u);
            WriteBE16At(f.newHead, 36u, static_cast<uint16_t>(hXMin));
            WriteBE16At(f.newHead, 38u, static_cast<uint16_t>(hYMin));
            WriteBE16At(f.newHead, 40u, static_cast<uint16_t>(hXMax));
            WriteBE16At(f.newHead, 42u, static_cast<uint16_t>(hYMax));
            WriteBE16At(f.newHead, 50u, 1u); // indexToLocFormat = 1 (32-bit loca)

            // cmap (Format 4 compact + Format 12 + preserved Format 14 UVS if present)
            // Windows GDI & WPF strictly require a valid Windows (3, 1) BMP Format 4 subtable —
            // never emit an augmented font if Format 4 packing cannot fit within 65535 bytes!
            std::vector<uint8_t> fmt4;
            const bool hasFmt4 = BuildCmapFormat4Compact(f.cpToGid, fmt4);
            if (!hasFmt4) {
                return false;
            }
            const std::vector<uint8_t> fmt12 = BuildCmapFormat12(f.cpToGid);

            struct CmapRec { uint16_t plat; uint16_t enc; uint32_t off; };
            std::vector<CmapRec> cmapRecs;
            const bool hasFmt14 = !f.preservedFmt14.empty();
            const uint16_t numSubtables = static_cast<uint16_t>((hasFmt4 ? 2u : 0u) + 2u + (hasFmt14 ? 1u : 0u));
            uint32_t subCursor = 4u + static_cast<uint32_t>(numSubtables) * 8u;
            const uint32_t offFmt4  = hasFmt4 ? subCursor : 0u;
            if (hasFmt4) subCursor += static_cast<uint32_t>(fmt4.size());
            const uint32_t offFmt12 = subCursor;
            subCursor += static_cast<uint32_t>(fmt12.size());
            const uint32_t offFmt14 = hasFmt14 ? subCursor : 0u;

            if (hasFmt4)  cmapRecs.push_back({ 0u, 3u,  offFmt4 });
            cmapRecs.push_back({ 0u, 4u,  offFmt12 });
            if (hasFmt14) cmapRecs.push_back({ 0u, 5u,  offFmt14 });
            if (hasFmt4)  cmapRecs.push_back({ 3u, 1u,  offFmt4 });
            cmapRecs.push_back({ 3u, 10u, offFmt12 });

            f.newCmap.reserve(subCursor + (hasFmt14 ? f.preservedFmt14.size() : 0u));
            PutU16(f.newCmap, 0u);
            PutU16(f.newCmap, numSubtables);
            for (const auto& r : cmapRecs) {
                PutU16(f.newCmap, r.plat);
                PutU16(f.newCmap, r.enc);
                PutU32(f.newCmap, r.off);
            }
            if (hasFmt4)  f.newCmap.insert(f.newCmap.end(), fmt4.begin(), fmt4.end());
            f.newCmap.insert(f.newCmap.end(), fmt12.begin(), fmt12.end());
            if (hasFmt14) f.newCmap.insert(f.newCmap.end(), f.preservedFmt14.begin(), f.preservedFmt14.end());

            // post
            if (f.tPost.len >= 32u) {
                const uint32_t postVer = ReadBE32(src + f.tPost.off);
                if (postVer == 0x00020000u && f.tPost.len >= 34u + static_cast<size_t>(f.oldNumGlyphs) * 2u &&
                    ReadBE16(src + f.tPost.off + 32u) == f.oldNumGlyphs) {
                    f.replacePost = true;
                    const size_t splitPos = 34u + static_cast<size_t>(f.oldNumGlyphs) * 2u;
                    f.newPost.reserve(f.tPost.len + grp.addedGlyphs.size() * 2u);
                    f.newPost.insert(f.newPost.end(), src + f.tPost.off, src + f.tPost.off + splitPos);
                    WriteBE16At(f.newPost, 32u, grp.newNumGlyphs);
                    for (size_t k = 0; k < grp.addedGlyphs.size(); ++k) PutU16(f.newPost, 0u);
                    f.newPost.insert(f.newPost.end(), src + f.tPost.off + splitPos, src + f.tPost.off + f.tPost.len);
                } else if (postVer != 0x00030000u) {
                    f.replacePost = true;
                    f.newPost.assign(src + f.tPost.off, src + f.tPost.off + 32u);
                    WriteU32At(f.newPost, 0u, 0x00030000u);
                }
            }

            // OS/2 Unicode coverage flags
            if (f.tOs2.len >= 68u && faceAddedCps > 0u) {
                f.replaceOs2 = true;
                f.newOs2.assign(src + f.tOs2.off, src + f.tOs2.off + f.tOs2.len);
                uint32_t r2 = ReadBE32(f.newOs2.data() + 46u);
                r2 |= (1u << (37 - 32)) | (1u << (39 - 32)) | (1u << (44 - 32)) | (1u << (60 - 32));
                if (anyNonBmpAdded) r2 |= (1u << (57 - 32));
                WriteU32At(f.newOs2, 46u, r2);
                if (anyNonBmpAdded) {
                    uint32_t r3 = ReadBE32(f.newOs2.data() + 50u);
                    r3 |= (1u << (90 - 64));
                    WriteU32At(f.newOs2, 50u, r3);
                }
                const uint16_t curFirst = ReadBE16(f.newOs2.data() + 64u);
                const uint16_t curLast  = ReadBE16(f.newOs2.data() + 66u);
                const uint16_t addFirst = static_cast<uint16_t>(std::min<uint32_t>(minAddedCp, 0xFFFFu));
                const uint16_t addLast  = static_cast<uint16_t>(std::min<uint32_t>(maxAddedCp, 0xFFFFu));
                if (addFirst < curFirst) WriteBE16At(f.newOs2, 64u, addFirst);
                if (addLast  > curLast)  WriteBE16At(f.newOs2, 66u, addLast);
            }
        }
    }

    if (totalAddedCodepoints == 0u) {
        return false; // Host font(s) already map all Saeot Symbols
    }

    // Assemble clean sorted SFNT or TTC v1.0, sharing unchanged tables & rebuilt group glyf/loca!
    struct OutTbl {
        uint32_t tag = 0;
        const uint8_t* ptr = nullptr;
        size_t   len = 0;
        uint32_t origOff = 0;
        bool     isRebuilt = false;
        uint32_t csum = 0;
        uint32_t off  = 0;
    };
    std::vector<std::vector<OutTbl>> allOutTables(faces.size());

    for (size_t fi = 0; fi < faces.size(); ++fi) {
        const auto& f = faces[fi];
        auto itGrp = glyfGroups.find({ f.tGlyf.off, f.tLoca.off });
        const bool grpRebuilt = (itGrp != glyfGroups.end() && !itGrp->second.addedGlyphs.empty());
        auto& ots = allOutTables[fi];
        ots.reserve(f.srcTables.size());

        for (const auto& t : f.srcTables) {
            if (t.tag == MakeTagBE('D','S','I','G') ||
                t.tag == MakeTagBE('L','T','S','H') ||
                t.tag == MakeTagBE('h','d','m','x') ||
                t.tag == MakeTagBE('V','D','M','X')) {
                continue;
            }
            OutTbl ot{ t.tag, src + t.off, t.len, t.off, false, 0u, 0u };
            if (grpRebuilt) {
                if      (t.tag == MakeTagBE('h','e','a','d')) { ot.ptr = f.newHead.data(); ot.len = f.newHead.size(); ot.isRebuilt = true; }
                else if (t.tag == MakeTagBE('h','h','e','a')) { ot.ptr = f.newHhea.data(); ot.len = f.newHhea.size(); ot.isRebuilt = true; }
                else if (t.tag == MakeTagBE('m','a','x','p')) { ot.ptr = f.newMaxp.data(); ot.len = f.newMaxp.size(); ot.isRebuilt = true; }
                else if (t.tag == MakeTagBE('h','m','t','x')) { ot.ptr = f.newHmtx.data(); ot.len = f.newHmtx.size(); ot.isRebuilt = true; }
                else if (t.tag == MakeTagBE('l','o','c','a')) { ot.ptr = itGrp->second.newLoca.data(); ot.len = itGrp->second.newLoca.size(); ot.isRebuilt = true; }
                else if (t.tag == MakeTagBE('g','l','y','f')) { ot.ptr = itGrp->second.newGlyf.data(); ot.len = itGrp->second.newGlyf.size(); ot.isRebuilt = true; }
                else if (t.tag == MakeTagBE('c','m','a','p')) { ot.ptr = f.newCmap.data(); ot.len = f.newCmap.size(); ot.isRebuilt = true; }
                else if (f.replacePost && t.tag == MakeTagBE('p','o','s','t')) { ot.ptr = f.newPost.data(); ot.len = f.newPost.size(); ot.isRebuilt = true; }
                else if (f.replaceOs2  && t.tag == MakeTagBE('O','S','/','2')) { ot.ptr = f.newOs2.data();  ot.len = f.newOs2.size();  ot.isRebuilt = true; }
                else if (f.hasVertical && t.tag == MakeTagBE('v','h','e','a')) { ot.ptr = f.newVhea.data(); ot.len = f.newVhea.size(); ot.isRebuilt = true; }
                else if (f.hasVertical && t.tag == MakeTagBE('v','m','t','x')) { ot.ptr = f.newVmtx.data(); ot.len = f.newVmtx.size(); ot.isRebuilt = true; }
                else if (f.replaceGvar && t.tag == MakeTagBE('g','v','a','r')) { ot.ptr = f.newGvar.data(); ot.len = f.newGvar.size(); ot.isRebuilt = true; }
                else if (f.replaceHvar && t.tag == MakeTagBE('H','V','A','R')) { ot.ptr = f.newHvar.data(); ot.len = f.newHvar.size(); ot.isRebuilt = true; }
            }
            ots.push_back(ot);
        }
        std::sort(ots.begin(), ots.end(), [](const OutTbl& a, const OutTbl& b) {
            return a.tag < b.tag;
        });
    }

    size_t headerBytes = isTtc ? (12u + faces.size() * 4u) : 0u;
    std::vector<uint32_t> newFaceOffs(faces.size(), 0u);
    for (size_t fi = 0; fi < faces.size(); ++fi) {
        newFaceOffs[fi] = static_cast<uint32_t>(headerBytes);
        headerBytes += 12u + allOutTables[fi].size() * 16u;
    }

    std::vector<uint8_t> out(headerBytes, 0u);
    out.reserve(fileSize + 65536u);

    // Deduplicate both unchanged shared tables (by tag + origOff) AND shared rebuilt group tables (by ptr + len)!
    std::map<std::pair<uint32_t, uint32_t>, std::pair<uint32_t, uint32_t>> writtenOrig;
    std::map<std::pair<const uint8_t*, size_t>, std::pair<uint32_t, uint32_t>> writtenRebuilt;

    for (size_t fi = 0; fi < faces.size(); ++fi) {
        for (auto& ot : allOutTables[fi]) {
            if (!ot.isRebuilt) {
                auto key = std::make_pair(ot.tag, ot.origOff);
                auto wit = writtenOrig.find(key);
                if (wit != writtenOrig.end()) {
                    ot.off  = wit->second.first;
                    ot.csum = wit->second.second;
                    continue;
                }
                ot.off  = static_cast<uint32_t>(out.size());
                ot.csum = CalcTableChecksum(ot.ptr, ot.len);
                out.insert(out.end(), ot.ptr, ot.ptr + ot.len);
                while (out.size() & 3u) out.push_back(0u);
                writtenOrig[key] = { ot.off, ot.csum };
            } else {
                auto rkey = std::make_pair(ot.ptr, ot.len);
                auto rwit = writtenRebuilt.find(rkey);
                if (rwit != writtenRebuilt.end()) {
                    ot.off  = rwit->second.first;
                    ot.csum = rwit->second.second;
                    continue;
                }
                ot.off  = static_cast<uint32_t>(out.size());
                ot.csum = CalcTableChecksum(ot.ptr, ot.len);
                out.insert(out.end(), ot.ptr, ot.ptr + ot.len);
                while (out.size() & 3u) out.push_back(0u);
                writtenRebuilt[rkey] = { ot.off, ot.csum };
            }
        }
    }

    if (isTtc) {
        WriteU32At(out, 0u, MakeTagBE('t', 't', 'c', 'f'));
        WriteU32At(out, 4u, 0x00010000u);
        WriteU32At(out, 8u, static_cast<uint32_t>(faces.size()));
        for (size_t fi = 0; fi < faces.size(); ++fi) {
            WriteU32At(out, 12u + fi * 4u, newFaceOffs[fi]);
        }
    }

    uint32_t singleHeadOutOff = 0u;
    for (size_t fi = 0; fi < faces.size(); ++fi) {
        const size_t fo = static_cast<size_t>(newFaceOffs[fi]);
        const auto& ots = allOutTables[fi];
        const uint16_t nt = static_cast<uint16_t>(ots.size());
        uint16_t pow2 = 1u;
        uint16_t entrySelector = 0u;
        while (static_cast<uint32_t>(pow2) * 2u <= nt) {
            pow2 = static_cast<uint16_t>(pow2 * 2u);
            ++entrySelector;
        }
        const uint16_t searchRange = static_cast<uint16_t>(pow2 * 16u);
        const uint16_t rangeShift  = static_cast<uint16_t>(nt * 16u - searchRange);

        WriteU32At(out, fo + 0u,  faces[fi].sfntVer);
        WriteBE16At(out, fo + 4u,  nt);
        WriteBE16At(out, fo + 6u,  searchRange);
        WriteBE16At(out, fo + 8u,  entrySelector);
        WriteBE16At(out, fo + 10u, rangeShift);

        for (uint16_t i = 0; i < nt; ++i) {
            const size_t r = fo + 12u + static_cast<size_t>(i) * 16u;
            WriteU32At(out, r + 0u,  ots[i].tag);
            WriteU32At(out, r + 4u,  ots[i].csum);
            WriteU32At(out, r + 8u,  ots[i].off);
            WriteU32At(out, r + 12u, static_cast<uint32_t>(ots[i].len));
            if (!isTtc && ots[i].tag == MakeTagBE('h', 'e', 'a', 'd')) {
                singleHeadOutOff = ots[i].off;
            }
        }
    }

    if (!isTtc && singleHeadOutOff > 0u) {
        const uint32_t totalSum = CalcTableChecksum(out);
        WriteU32At(out, static_cast<size_t>(singleHeadOutOff) + 8u, 0xB1B0AFBAu - totalSum);
    }

    sfntBytes.swap(out);
    if (outAddedCodepoints) *outAddedCodepoints = totalAddedCodepoints;
    return true;
}

bool EnsureSymbolAugmentedFontCopy(
    const std::wstring& srcFontPath,
    std::wstring& outMirrorPath,
    bool readOnlyProbe)
{
    uint64_t fileSize = 0;
    std::wstring cacheFileName;
    if (!BuildSymbolMirrorCacheFileName(srcFontPath, cacheFileName, &fileSize)) {
        return false;
    }

    const std::wstring sysCacheDir  = GetSaeotDataDir() + L"\\sym_fonts";
    const std::wstring userCacheDir = GetSaeotUserDataDir() + L"\\sym_fonts";

    auto tryFastHit = [&](bool deleteInvalid) -> bool {
        const std::wstring sysCandidate = sysCacheDir + L"\\" + cacheFileName;
        if (GetFileAttributesW(sysCandidate.c_str()) != INVALID_FILE_ATTRIBUTES) {
            if (VerifySymbolAugmentedMirrorFile(sysCandidate)) {
                outMirrorPath = sysCandidate;
                return true;
            }
            if (deleteInvalid) DeleteFileW(sysCandidate.c_str());
        }
        const std::wstring userCandidate = userCacheDir + L"\\" + cacheFileName;
        if (GetFileAttributesW(userCandidate.c_str()) != INVALID_FILE_ATTRIBUTES) {
            if (VerifySymbolAugmentedMirrorFile(userCandidate)) {
                outMirrorPath = userCandidate;
                return true;
            }
            if (deleteInvalid) DeleteFileW(userCandidate.c_str());
        }
        return false;
    };

    if (tryFastHit(/*deleteInvalid=*/false)) {
        return true;
    }
    if (readOnlyProbe) {
        return false;
    }

    ScopedNamedMutex cacheLock(kMutexEbdtCacheName, 15000);
    if (tryFastHit(/*deleteInvalid=*/true)) {
        return true;
    }

    std::ifstream ifs(srcFontPath, std::ios::binary);
    if (!ifs.is_open()) return false;
    std::vector<uint8_t> bytes(static_cast<size_t>(fileSize));
    if (!ifs.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(fileSize))) {
        return false;
    }
    ifs.close();

    if (!AugmentTrueTypeBufferWithSaeotSymbols(bytes, nullptr)) {
        return false;
    }
    if (!ValidateSfntBufferWithDirectWrite(bytes)) {
        return false;
    }

    if (WriteMirrorFileAtomic(sysCacheDir, cacheFileName, bytes, outMirrorPath)) {
        RecordSymbolMirrorManifestEntry(sysCacheDir, cacheFileName, srcFontPath);
        return true;
    }
    if (_wcsicmp(userCacheDir.c_str(), sysCacheDir.c_str()) != 0 &&
        WriteMirrorFileAtomic(userCacheDir, cacheFileName, bytes, outMirrorPath)) {
        RecordSymbolMirrorManifestEntry(userCacheDir, cacheFileName, srcFontPath);
        return true;
    }
    return false;
}

bool ResolveOriginalPathForSymbolMirror(const std::wstring& mirrorPath, std::wstring& outOrigPath) {
    outOrigPath.clear();
    if (mirrorPath.empty()) return false;
    const std::wstring low = ToLowerW(mirrorPath);
    if (low.find(L"\\saeot\\sym_fonts\\") == std::wstring::npos) return false;

    const size_t sl = mirrorPath.find_last_of(L"\\/");
    if (sl == std::wstring::npos) return false;
    const std::wstring dir = mirrorPath.substr(0u, sl);
    const std::wstring fileLower = ToLowerW(mirrorPath.substr(sl + 1u));

    const std::wstring manifestPath = dir + L"\\manifest.ini";
    wchar_t buf[MAX_PATH * 2]{};
    DWORD n = GetPrivateProfileStringW(L"OrigPaths", fileLower.c_str(), L"", buf, _countof(buf), manifestPath.c_str());
    if (n > 0 && GetFileAttributesW(buf) != INVALID_FILE_ATTRIBUTES) {
        outOrigPath = buf;
        return true;
    }

    // Fallback: parse "<stem>_sym_<16hex><ext>" -> C:\Windows\Fonts\<stem><ext>
    const size_t tagPos = fileLower.rfind(L"_sym_");
    const size_t dotPos = fileLower.find_last_of(L'.');
    if (tagPos != std::wstring::npos && dotPos != std::wstring::npos && dotPos > tagPos) {
        const std::wstring origFile = fileLower.substr(0u, tagPos) + fileLower.substr(dotPos);
        wchar_t winDir[MAX_PATH]{};
        std::wstring fontsDir = (GetWindowsDirectoryW(winDir, MAX_PATH) > 0)
            ? (std::wstring(winDir) + L"\\Fonts")
            : L"C:\\Windows\\Fonts";
        std::wstring cand = fontsDir + L"\\" + origFile;
        if (GetFileAttributesW(cand.c_str()) != INVALID_FILE_ATTRIBUTES) {
            outOrigPath = std::move(cand);
            return true;
        }
    }
    return false;
}

namespace {

struct CoreShadowSpec {
    const wchar_t* fileName;
    const wchar_t* regLabel;
};

static constexpr CoreShadowSpec kCoreShadowSpecs[] = {
    // Windows 11 Primary System UI, Fallback Collection & Variable Fonts
    { L"SegUIVar.ttf",           L"Segoe UI Variable (saeot) (TrueType)" },
    { L"SansSerifCollection.ttf",L"Sans Serif Collection (saeot) (TrueType)" },
    { L"segoeui.ttf",            L"Segoe UI (saeot) (TrueType)" },
    { L"segoeuib.ttf",           L"Segoe UI Bold (saeot) (TrueType)" },
    { L"segoeuii.ttf",           L"Segoe UI Italic (saeot) (TrueType)" },
    { L"segoeuiz.ttf",           L"Segoe UI Bold Italic (saeot) (TrueType)" },
    { L"segoeuil.ttf",           L"Segoe UI Light (saeot) (TrueType)" },
    { L"seguili.ttf",            L"Segoe UI Light Italic (saeot) (TrueType)" },
    { L"segoeuisl.ttf",          L"Segoe UI Semilight (saeot) (TrueType)" },
    { L"seguisli.ttf",           L"Segoe UI Semilight Italic (saeot) (TrueType)" },
    { L"seguisb.ttf",            L"Segoe UI Semibold (saeot) (TrueType)" },
    { L"seguisbi.ttf",           L"Segoe UI Semibold Italic (saeot) (TrueType)" },
    { L"seguibl.ttf",            L"Segoe UI Black (saeot) (TrueType)" },
    { L"seguibli.ttf",           L"Segoe UI Black Italic (saeot) (TrueType)" },
    { L"micross.ttf",            L"Microsoft Sans Serif (saeot) (TrueType)" },
    { L"bahnschrift.ttf",        L"Bahnschrift (saeot) (TrueType)" },
    { L"SitkaVF.ttf",            L"Sitka (saeot) (TrueType)" },
    { L"SitkaVF-Italic.ttf",     L"Sitka Italic (saeot) (TrueType)" },
    { L"CascadiaMono.ttf",       L"Cascadia Mono (saeot) (TrueType)" },
    { L"CascadiaMonoItalic.ttf", L"Cascadia Mono Italic (saeot) (TrueType)" },
    { L"CascadiaCode.ttf",       L"Cascadia Code (saeot) (TrueType)" },
    { L"CascadiaCodeItalic.ttf", L"Cascadia Code Italic (saeot) (TrueType)" },
    { L"consola.ttf",            L"Consolas (saeot) (TrueType)" },
    { L"consolab.ttf",           L"Consolas Bold (saeot) (TrueType)" },
    { L"consolai.ttf",           L"Consolas Italic (saeot) (TrueType)" },
    { L"consolaz.ttf",           L"Consolas Bold Italic (saeot) (TrueType)" },
    { L"lucon.ttf",              L"Lucida Console (saeot) (TrueType)" },
    { L"l_10646.ttf",            L"Lucida Sans Unicode (saeot) (TrueType)" },
    // Primary CJK & Universal Web/UI Anchor Fonts (placed BEFORE large multi-face CJK .ttc collections
    // so Windows FontCache indexes all 6 core anchor families including Malgun Gothic & Arial first!)
    { L"malgun.ttf",             L"Malgun Gothic (saeot) (TrueType)" },
    { L"malgunbd.ttf",           L"Malgun Gothic Bold (saeot) (TrueType)" },
    { L"malgunsl.ttf",           L"Malgun Gothic Semilight (saeot) (TrueType)" },
    { L"arial.ttf",              L"Arial (saeot) (TrueType)" },
    { L"arialbd.ttf",            L"Arial Bold (saeot) (TrueType)" },
    { L"ariali.ttf",             L"Arial Italic (saeot) (TrueType)" },
    { L"arialbi.ttf",            L"Arial Bold Italic (saeot) (TrueType)" },
    { L"ariblk.ttf",             L"Arial Black (saeot) (TrueType)" },
    { L"calibri.ttf",            L"Calibri (saeot) (TrueType)" },
    { L"calibrib.ttf",           L"Calibri Bold (saeot) (TrueType)" },
    { L"calibrii.ttf",           L"Calibri Italic (saeot) (TrueType)" },
    { L"calibriz.ttf",           L"Calibri Bold Italic (saeot) (TrueType)" },
    { L"calibril.ttf",           L"Calibri Light (saeot) (TrueType)" },
    { L"calibrili.ttf",          L"Calibri Light Italic (saeot) (TrueType)" },
    { L"tahoma.ttf",             L"Tahoma (saeot) (TrueType)" },
    { L"tahomabd.ttf",           L"Tahoma Bold (saeot) (TrueType)" },
    { L"verdana.ttf",            L"Verdana (saeot) (TrueType)" },
    { L"verdanab.ttf",           L"Verdana Bold (saeot) (TrueType)" },
    { L"verdanai.ttf",           L"Verdana Italic (saeot) (TrueType)" },
    { L"verdanaz.ttf",           L"Verdana Bold Italic (saeot) (TrueType)" },
    { L"times.ttf",              L"Times New Roman (saeot) (TrueType)" },
    { L"timesbd.ttf",            L"Times New Roman Bold (saeot) (TrueType)" },
    { L"timesi.ttf",             L"Times New Roman Italic (saeot) (TrueType)" },
    { L"timesbi.ttf",            L"Times New Roman Bold Italic (saeot) (TrueType)" },
    { L"cour.ttf",               L"Courier New (saeot) (TrueType)" },
    { L"courbd.ttf",             L"Courier New Bold (saeot) (TrueType)" },
    { L"couri.ttf",              L"Courier New Italic (saeot) (TrueType)" },
    { L"courbi.ttf",             L"Courier New Bold Italic (saeot) (TrueType)" },
    { L"cambria.ttc",            L"Cambria (saeot) (TrueType)" },
    { L"cambriab.ttf",           L"Cambria Bold (saeot) (TrueType)" },
    { L"cambriai.ttf",           L"Cambria Italic (saeot) (TrueType)" },
    { L"cambriaz.ttf",           L"Cambria Bold Italic (saeot) (TrueType)" },
    { L"georgia.ttf",            L"Georgia (saeot) (TrueType)" },
    { L"georgiab.ttf",           L"Georgia Bold (saeot) (TrueType)" },
    { L"georgiai.ttf",           L"Georgia Italic (saeot) (TrueType)" },
    { L"georgiaz.ttf",           L"Georgia Bold Italic (saeot) (TrueType)" },
    { L"trebuc.ttf",             L"Trebuchet MS (saeot) (TrueType)" },
    { L"trebucbd.ttf",           L"Trebuchet MS Bold (saeot) (TrueType)" },
    { L"trebucit.ttf",           L"Trebuchet MS Italic (saeot) (TrueType)" },
    { L"trebucbi.ttf",           L"Trebuchet MS Bold Italic (saeot) (TrueType)" },
    { L"Candara.ttf",            L"Candara (saeot) (TrueType)" },
    { L"Candarab.ttf",           L"Candara Bold (saeot) (TrueType)" },
    { L"corbel.ttf",             L"Corbel (saeot) (TrueType)" },
    { L"corbelb.ttf",            L"Corbel Bold (saeot) (TrueType)" },
    { L"constan.ttf",            L"Constantia (saeot) (TrueType)" },
    { L"constanb.ttf",           L"Constantia Bold (saeot) (TrueType)" },
    { L"framd.ttf",              L"Franklin Gothic Medium (saeot) (TrueType)" },
    // Large Multi-Face Korean / Japanese / Chinese Windows 11 System & Web Fallback Collections (.ttc)
    { L"gulim.ttc",              L"Gulim & Dotum (saeot) (TrueType)" },
    { L"batang.ttc",             L"Batang & Gungsuh (saeot) (TrueType)" },
    { L"YuGothR.ttc",            L"Yu Gothic Regular (saeot) (TrueType)" },
    { L"YuGothM.ttc",            L"Yu Gothic Medium (saeot) (TrueType)" },
    { L"YuGothB.ttc",            L"Yu Gothic Bold (saeot) (TrueType)" },
    { L"YuGothL.ttc",            L"Yu Gothic Light (saeot) (TrueType)" },
    { L"meiryo.ttc",             L"Meiryo (saeot) (TrueType)" },
    { L"msgothic.ttc",           L"MS Gothic & MS UI Gothic (saeot) (TrueType)" },
    { L"msyh.ttc",               L"Microsoft YaHei (saeot) (TrueType)" },
    { L"msyhbd.ttf",             L"Microsoft YaHei Bold (saeot) (TrueType)" },
    { L"msyhl.ttc",              L"Microsoft YaHei Light (saeot) (TrueType)" },
    { L"msjh.ttc",               L"Microsoft JhengHei (saeot) (TrueType)" },
    { L"msjhbd.ttc",             L"Microsoft JhengHei Bold (saeot) (TrueType)" },
    { L"msjhl.ttc",              L"Microsoft JhengHei Light (saeot) (TrueType)" },
    { L"simsun.ttc",             L"SimSun & NSimSun (saeot) (TrueType)" },
    { L"mingliu.ttc",            L"MingLiU (saeot) (TrueType)" },
    { L"mingliub.ttc",           L"MingLiU-ExtB (saeot) (TrueType)" }
};

static std::wstring MakeCleanSaeotShadowLabel(const std::wstring& regValueName) {
    std::wstring cleanLabel = regValueName;
    const std::wstring low = ToLowerW(cleanLabel);
    static constexpr const wchar_t* kTypeSuffixes[] = { L" (truetype)", L" (opentype)" };
    for (const wchar_t* sfx : kTypeSuffixes) {
        const size_t sfxLen = wcslen(sfx);
        if (low.size() > sfxLen && low.compare(low.size() - sfxLen, sfxLen, sfx) == 0) {
            cleanLabel.erase(cleanLabel.size() - sfxLen);
            break;
        }
    }
    while (!cleanLabel.empty() && cleanLabel.back() == L' ') {
        cleanLabel.pop_back();
    }
    return cleanLabel + L" (saeot) (TrueType)";
}

struct RegistryShadowCandidate {
    std::wstring cleanLabel;
    std::wstring fullPath;
    std::wstring fullLow;
    uint64_t     fileSize = 0;
};

static void EnumRegistryShadowCandidates(
    HKEY rootKey,
    const std::wstring& defaultDir,
    uint64_t maxFileBytes,
    std::vector<RegistryShadowCandidate>& outCandidates)
{
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(rootKey, kRegFontsPath, 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return;
    }
    DWORD cnt = 0, maxN = 0, maxD = 0;
    if (RegQueryInfoKeyW(hKey, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                         &cnt, &maxN, &maxD, nullptr, nullptr) == ERROR_SUCCESS) {
        std::vector<wchar_t> nBuf(maxN + 2u, L'\0');
        std::vector<wchar_t> dBuf(maxD / sizeof(wchar_t) + 4u, L'\0');
        for (DWORD i = 0; i < cnt; ++i) {
            DWORD nLen = maxN + 1u, dLen = maxD, tp = 0;
            if (RegEnumValueW(hKey, i, nBuf.data(), &nLen, nullptr, &tp,
                              reinterpret_cast<LPBYTE>(dBuf.data()), &dLen) != ERROR_SUCCESS) {
                continue;
            }
            if ((tp != REG_SZ && tp != REG_EXPAND_SZ) || dLen < sizeof(wchar_t)) continue;
            std::wstring vName(nBuf.data(), nLen);
            std::wstring vData(dBuf.data(), dLen / sizeof(wchar_t));
            while (!vData.empty() && vData.back() == L'\0') vData.pop_back();
            if (vName.empty() || vData.empty()) continue;

            // Never recursively shadow our own saeot entries or mirrors
            if (_wcsicmp(vName.c_str(), kRegFontValueName) == 0 ||
                ContainsCaseInsensitiveW(vName, L"(saeot)") ||
                ContainsCaseInsensitiveW(vName, L"[saeot]") ||
                ContainsCaseInsensitiveW(vData, L"\\saeot\\sym_fonts\\") ||
                ContainsCaseInsensitiveW(vData, kSaeotSymbolsFileName)) {
                continue;
            }

            std::wstring fullPath = vData;
            if (fullPath.find(L':') == std::wstring::npos && fullPath.rfind(L"\\\\", 0) != 0) {
                fullPath = defaultDir + L"\\" + fullPath;
            }
            if (!IsFontPathEligibleForSaeotSymbols(fullPath)) continue;

            WIN32_FILE_ATTRIBUTE_DATA fad{};
            if (!GetFileAttributesExW(fullPath.c_str(), GetFileExInfoStandard, &fad) ||
                (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                continue;
            }
            const uint64_t fsz = (static_cast<uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
            if (fsz < 256u || fsz > maxFileBytes) continue;

            RegistryShadowCandidate cand;
            cand.cleanLabel = MakeCleanSaeotShadowLabel(vName);
            cand.fullPath   = std::move(fullPath);
            cand.fullLow    = ToLowerW(cand.fullPath);
            cand.fileSize   = fsz;
            outCandidates.push_back(std::move(cand));
        }
    }
    RegCloseKey(hKey);
}

static std::vector<std::pair<std::wstring, std::wstring>> CollectOrBuildCoreShadowMirrors(bool buildMissing) {
    constexpr size_t   kMaxTotalShadows      = 300u;
    constexpr uint64_t kMaxShadowSourceBytes = 40ULL * 1024ULL * 1024ULL;

    wchar_t winDir[MAX_PATH]{};
    const std::wstring sysFontsDir = (GetWindowsDirectoryW(winDir, MAX_PATH) > 0)
        ? (std::wstring(winDir) + L"\\Fonts")
        : L"C:\\Windows\\Fonts";

    wchar_t localAppData[MAX_PATH]{};
    const std::wstring userFontsDir = SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, localAppData))
        ? (std::wstring(localAppData) + L"\\Microsoft\\Windows\\Fonts")
        : L"";

    std::vector<std::pair<std::wstring, std::wstring>> out;
    std::set<std::wstring> seenSrcLower;
    std::set<std::wstring> seenLabelsLower;
    out.reserve(std::min<size_t>(kMaxTotalShadows, _countof(kCoreShadowSpecs) + 128u));

    auto tryAddShadow = [&](const std::wstring& label, const std::wstring& srcPath) {
        if (out.size() >= kMaxTotalShadows) return;
        const std::wstring srcLow = ToLowerW(srcPath);
        if (seenSrcLower.count(srcLow)) return;
        const std::wstring lblLow = ToLowerW(label);
        if (seenLabelsLower.count(lblLow)) return;
        seenSrcLower.insert(srcLow);

        std::wstring mirror;
        if (EnsureSymbolAugmentedFontCopy(srcPath, mirror, /*readOnlyProbe=*/!buildMissing)) {
            seenLabelsLower.insert(lblLow);
            out.emplace_back(label, std::move(mirror));
        }
    };

    // Tier 1: Windows 11 Core System UI, CJK, Web & Code fonts (highest priority)
    for (const auto& spec : kCoreShadowSpecs) {
        const std::wstring full = sysFontsDir + L"\\" + spec.fileName;
        if (GetFileAttributesW(full.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
        tryAddShadow(spec.regLabel, full);
    }

    // Tier 2: ALL non-saeot per-user installed .ttf/.ttc fonts in HKCU\...\Fonts
    // (Original user HKCU entries are NEVER modified or deleted; our "(saeot)" mirrors sit alongside them.)
    if (!userFontsDir.empty()) {
        std::vector<RegistryShadowCandidate> userCands;
        EnumRegistryShadowCandidates(HKEY_CURRENT_USER, userFontsDir, kMaxShadowSourceBytes, userCands);
        std::sort(userCands.begin(), userCands.end(), [](const auto& a, const auto& b) {
            return a.fileSize < b.fileSize;
        });
        for (const auto& c : userCands) {
            if (out.size() >= kMaxTotalShadows) break;
            tryAddShadow(c.cleanLabel, c.fullPath);
        }
    }

    // Tier 3: ALL remaining eligible installed .ttf/.ttc fonts in HKLM\...\Fonts
    // Sorted smaller-first so every compact Latin/Code/UI/Variable/Third-party font (e.g. IntelOneMono,
    // JetBrains Mono, Fira Code, Pretendard, NotoSansKR-VF, Comic Sans, Impact, Nirmala UI) is guaranteed
    // inclusion within the cap even on designer systems with 1,000+ installed fonts!
    {
        std::vector<RegistryShadowCandidate> lmCands;
        EnumRegistryShadowCandidates(HKEY_LOCAL_MACHINE, sysFontsDir, kMaxShadowSourceBytes, lmCands);
        std::sort(lmCands.begin(), lmCands.end(), [](const auto& a, const auto& b) {
            return a.fileSize < b.fileSize;
        });
        for (const auto& c : lmCands) {
            if (out.size() >= kMaxTotalShadows) break;
            tryAddShadow(c.cleanLabel, c.fullPath);
        }
    }

    return out;
}

static void PruneStaleSymbolMirrors(const std::vector<std::pair<std::wstring, std::wstring>>& activeMirrors) {
    if (activeMirrors.empty()) return;

    std::set<std::wstring> activeFilesLower;
    for (const auto& kv : activeMirrors) {
        const size_t sl = kv.second.find_last_of(L"\\/");
        const std::wstring fn = (sl == std::wstring::npos) ? kv.second : kv.second.substr(sl + 1u);
        activeFilesLower.insert(ToLowerW(fn));
    }

    FILETIME nowFt{};
    GetSystemTimeAsFileTime(&nowFt);
    const uint64_t now100ns = (static_cast<uint64_t>(nowFt.dwHighDateTime) << 32) | nowFt.dwLowDateTime;
    constexpr uint64_t kGrace100ns = 60ULL * 10000000ULL; // Protect freshly-created on-demand mirrors (<60s)

    auto pruneDir = [&](const std::wstring& dir) {
        if (dir.empty()) return;
        WIN32_FIND_DATAW fd{};
        HANDLE hFind = FindFirstFileW((dir + L"\\*").c_str(), &fd);
        if (hFind == INVALID_HANDLE_VALUE) return;
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            const std::wstring nameLow = ToLowerW(fd.cFileName);
            const bool isSymMirror =
                (nameLow.find(L"_sym_") != std::wstring::npos) &&
                ((nameLow.size() > 4u && nameLow.compare(nameLow.size() - 4u, 4u, L".ttf") == 0) ||
                 (nameLow.size() > 4u && nameLow.compare(nameLow.size() - 4u, 4u, L".ttc") == 0));
            const bool isOrphanTmp = (nameLow.find(L".tmp.") != std::wstring::npos);
            if (!isSymMirror && !isOrphanTmp) continue;
            if (isSymMirror && activeFilesLower.count(nameLow)) continue;

            const uint64_t mtime100ns =
                (static_cast<uint64_t>(fd.ftLastWriteTime.dwHighDateTime) << 32) | fd.ftLastWriteTime.dwLowDateTime;
            if (now100ns >= mtime100ns && (now100ns - mtime100ns) < kGrace100ns) {
                continue;
            }
            DeleteFileW((dir + L"\\" + fd.cFileName).c_str());
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    };

    const std::wstring sysCacheDir  = GetSaeotDataDir() + L"\\sym_fonts";
    const std::wstring userCacheDir = GetSaeotUserDataDir() + L"\\sym_fonts";
    pruneDir(sysCacheDir);
    if (_wcsicmp(userCacheDir.c_str(), sysCacheDir.c_str()) != 0) {
        pruneDir(userCacheDir);
    }
}

static bool IsInteractiveUserSession() noexcept {
    DWORD sid = 0;
    return ProcessIdToSessionId(GetCurrentProcessId(), &sid) != FALSE && sid != 0;
}

static void FlushDirectWriteSystemFontCache(
    bool waitForDeactivateDrain,
    const std::wstring& pulseFontPath = {}) noexcept
{
    // Synchronously notifies Windows 11 FontCache service of HKCU font additions/removals and
    // verifies the cross-process shared section (GetSystemFontCollection(checkForUpdates=FALSE))
    // so even brand-new processes calling GetSystemFontCollection(FALSE) see the exact live state
    // immediately (0ms lag on Activate, 100% instant clean revert on Deactivate!).
    HMODULE hDw = LoadLibraryW(L"dwrite.dll");
    if (hDw) {
        using FnDwCreate = HRESULT(WINAPI*)(DWRITE_FACTORY_TYPE, REFIID, IUnknown**);
        auto pCreate = reinterpret_cast<FnDwCreate>(GetProcAddress(hDw, "DWriteCreateFactory"));
        if (pCreate) {
            auto fontIsSymShadowPath = [](IDWriteFont* fnt) -> bool {
                if (!fnt) return false;
                bool isSym = false;
                IDWriteFont3* fnt3 = nullptr;
                if (SUCCEEDED(fnt->QueryInterface(__uuidof(IDWriteFont3), reinterpret_cast<void**>(&fnt3))) && fnt3) {
                    IDWriteFontFaceReference* ref = nullptr;
                    if (SUCCEEDED(fnt3->GetFontFaceReference(&ref)) && ref) {
                        IDWriteFontFile* file = nullptr;
                        if (SUCCEEDED(ref->GetFontFile(&file)) && file) {
                            const void* refKey = nullptr;
                            UINT32 refKeySize = 0;
                            IDWriteFontFileLoader* loader = nullptr;
                            if (SUCCEEDED(file->GetReferenceKey(&refKey, &refKeySize)) && refKey &&
                                SUCCEEDED(file->GetLoader(&loader)) && loader) {
                                IDWriteLocalFontFileLoader* localLoader = nullptr;
                                if (SUCCEEDED(loader->QueryInterface(__uuidof(IDWriteLocalFontFileLoader),
                                        reinterpret_cast<void**>(&localLoader))) && localLoader) {
                                    UINT32 pathLen = 0;
                                    if (SUCCEEDED(localLoader->GetFilePathLengthFromKey(refKey, refKeySize, &pathLen)) &&
                                        pathLen > 0 && pathLen < 4096) {
                                        std::wstring path(pathLen + 1u, L'\0');
                                        if (SUCCEEDED(localLoader->GetFilePathFromKey(refKey, refKeySize, path.data(), pathLen + 1u))) {
                                            path.resize(wcslen(path.c_str()));
                                            if (ContainsCaseInsensitiveW(path, L"\\saeot\\sym_fonts\\")) {
                                                isSym = true;
                                            }
                                        }
                                    }
                                    localLoader->Release();
                                }
                                loader->Release();
                            }
                            file->Release();
                        }
                        ref->Release();
                    }
                    fnt3->Release();
                }
                return isSym;
            };

            auto probeSharedSection = [&](bool& outHasSaeotFam, bool& outAnyShadow, int& outShadowedRegularAnchors, int& outFoundAnchors) {
                outHasSaeotFam = false;
                outAnyShadow = false;
                outShadowedRegularAnchors = 0;
                outFoundAnchors = 0;
                IUnknown* unk = nullptr;
                if (SUCCEEDED(pCreate(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), &unk)) && unk) {
                    IDWriteFactory* fac = nullptr;
                    if (SUCCEEDED(unk->QueryInterface(__uuidof(IDWriteFactory), reinterpret_cast<void**>(&fac))) && fac) {
                        IDWriteFontCollection* chk = nullptr;
                        if (SUCCEEDED(fac->GetSystemFontCollection(&chk, FALSE)) && chk) {
                            UINT32 si = 0; BOOL sEx = FALSE;
                            if (SUCCEEDED(chk->FindFamilyName(kSaeotSymbolsFamilyName, &si, &sEx)) && sEx) {
                                outHasSaeotFam = true;
                            }
                            static constexpr const wchar_t* kAnchorFams[] = {
                                L"Segoe UI", L"Segoe UI Variable Text", L"Microsoft Sans Serif",
                                L"Bahnschrift", L"Malgun Gothic", L"Arial"
                            };
                            for (const wchar_t* famName : kAnchorFams) {
                                UINT32 fi = 0; BOOL fEx = FALSE;
                                if (SUCCEEDED(chk->FindFamilyName(famName, &fi, &fEx)) && fEx) {
                                    ++outFoundAnchors;
                                    IDWriteFontFamily* fam = nullptr;
                                    if (SUCCEEDED(chk->GetFontFamily(fi, &fam)) && fam) {
                                        bool famHasAnyShadow = false;
                                        bool famHasRegShadow = false;
                                        const UINT32 cnt = fam->GetFontCount();
                                        for (UINT32 i = 0; i < cnt; ++i) {
                                            IDWriteFont* fnt = nullptr;
                                            if (SUCCEEDED(fam->GetFont(i, &fnt)) && fnt) {
                                                if (fontIsSymShadowPath(fnt)) {
                                                    famHasAnyShadow = true;
                                                    if (fnt->GetWeight() == DWRITE_FONT_WEIGHT_REGULAR &&
                                                        fnt->GetStyle() == DWRITE_FONT_STYLE_NORMAL &&
                                                        fnt->GetStretch() == DWRITE_FONT_STRETCH_NORMAL &&
                                                        fnt->GetSimulations() == DWRITE_FONT_SIMULATIONS_NONE) {
                                                        BOOL hasApple = FALSE;
                                                        if (SUCCEEDED(fnt->HasCharacter(0xF8FFu, &hasApple)) && hasApple) {
                                                            famHasRegShadow = true;
                                                        }
                                                    }
                                                }
                                                fnt->Release();
                                            }
                                            if (famHasAnyShadow && famHasRegShadow) break;
                                        }
                                        if (famHasAnyShadow) {
                                            outAnyShadow = true;
                                        }
                                        if (famHasRegShadow) {
                                            ++outShadowedRegularAnchors;
                                        }
                                        fam->Release();
                                    }
                                }
                            }
                            chk->Release();
                        }
                        fac->Release();
                    }
                    unk->Release();
                }
            };

            auto syncLocalCollection = [&]() {
                IUnknown* unk = nullptr;
                if (SUCCEEDED(pCreate(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory3), &unk)) && unk) {
                    IDWriteFactory3* fac3 = nullptr;
                    if (SUCCEEDED(unk->QueryInterface(__uuidof(IDWriteFactory3), reinterpret_cast<void**>(&fac3))) && fac3) {
                        IDWriteFontCollection1* col1 = nullptr;
                        if (SUCCEEDED(fac3->GetSystemFontCollection(FALSE, &col1, TRUE)) && col1) {
                            col1->Release();
                        }
                        IDWriteFontSet* fs = nullptr;
                        if (SUCCEEDED(fac3->GetSystemFontSet(&fs)) && fs) {
                            fs->Release();
                        }
                        IDWriteFontCollection* col0 = nullptr;
                        if (SUCCEEDED(fac3->GetSystemFontCollection(&col0, TRUE)) && col0) {
                            col0->Release();
                        }
                        fac3->Release();
                    }
                    unk->Release();
                }
            };

            if (waitForDeactivateDrain) {
                // Step A: Refresh local SHARED collection & patiently verify FontCache has dropped
                // BOTH "Saeot Symbols" AND all HKCU shadow faces across all core anchor families.
                // Never interrupt an active FontCache drain with premature pulses; pulse only if stalled!
                int pulsesSent = 0;
                int stalledAttempts = 0;
                int prevShadowed = 999;
                for (int attempt = 0; attempt < 60; ++attempt) {
                    syncLocalCollection();
                    bool hasSaeotFam = false;
                    bool anyShadow = false;
                    int shadowedAnchors = 0;
                    int foundAnchors = 0;
                    probeSharedSection(hasSaeotFam, anyShadow, shadowedAnchors, foundAnchors);
                    if (!hasSaeotFam && !anyShadow) {
                        if (attempt > 0) {
                            Sleep(80);
                            syncLocalCollection();
                        }
                        break;
                    }
                    if (shadowedAnchors < prevShadowed) {
                        prevShadowed = shadowedAnchors;
                        stalledAttempts = 0;
                    } else {
                        ++stalledAttempts;
                    }
                    if (stalledAttempts >= 12 && pulsesSent < 2 && !pulseFontPath.empty()) {
                        ++pulsesSent;
                        stalledAttempts = 0;
                        if (AddFontResourceW(pulseFontPath.c_str()) > 0) {
                            Sleep(40);
                            RemoveFontResourceW(pulseFontPath.c_str());
                        }
                        Sleep(250);
                        continue;
                    }
                    Sleep(150);
                }
                syncLocalCollection();
            } else {
                syncLocalCollection();
                // Patiently verify & drain FontCache cross-process indexing regardless of session ID
                // (CI runners and scheduled/service sessions may run in Session 0 while still using
                // the live DirectWrite FontCache service!). Breaks immediately on attempt 0 when ready,
                // and NEVER interrupts an in-progress cold bulk HKCU scan with premature pulses!
                if (!pulseFontPath.empty()) {
                    int pulsesSent = 0;
                    int stalledAttempts = 0;
                    int bestProgress = -1;
                    for (int attempt = 0; attempt < 80; ++attempt) {
                        syncLocalCollection();
                        bool hasSaeotFam = false;
                        bool anyShadow = false;
                        int shadowedAnchors = 0;
                        int foundAnchors = 0;
                        probeSharedSection(hasSaeotFam, anyShadow, shadowedAnchors, foundAnchors);
                        const bool allRegularShadows = (foundAnchors > 0 && shadowedAnchors == foundAnchors);
                        if (hasSaeotFam && allRegularShadows) {
                            if (attempt > 0) {
                                Sleep(100);
                                syncLocalCollection();
                            }
                            break;
                        }
                        const int curProgress = (hasSaeotFam ? 1 : 0) + shadowedAnchors;
                        if (curProgress > bestProgress) {
                            bestProgress = curProgress;
                            stalledAttempts = 0;
                        } else {
                            ++stalledAttempts;
                        }
                        // Only re-pulse win32k's font generation counter if FontCache made ZERO progress
                        // for ~2.4s (16 x 150ms) — avoids aborting/restarting cold 250-font scans on CI VMs!
                        if (stalledAttempts >= 16 && pulsesSent < 2) {
                            ++pulsesSent;
                            stalledAttempts = 0;
                            RemoveFontResourceW(pulseFontPath.c_str());
                            Sleep(40);
                            AddFontResourceW(pulseFontPath.c_str());
                            Sleep(250);
                            continue;
                        }
                        Sleep(150);
                    }
                }
            }
        }
        FreeLibrary(hDw);
    }
}

static bool CleanupAllSaeotHkcuShadowValues(HKEY hCu) {
    if (!hCu) return false;
    DWORD valueCount = 0;
    DWORD maxNameLen = 0;
    DWORD maxDataLen = 0;
    if (RegQueryInfoKeyW(hCu, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                         &valueCount, &maxNameLen, &maxDataLen, nullptr, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    std::vector<std::wstring> toDelete;
    std::vector<wchar_t> nameBuf(maxNameLen + 2u, L'\0');
    std::vector<wchar_t> dataBuf(maxDataLen / sizeof(wchar_t) + 4u, L'\0');
    for (DWORD i = 0; i < valueCount; ++i) {
        DWORD nLen = maxNameLen + 1u;
        DWORD dLen = maxDataLen;
        DWORD type = 0;
        if (RegEnumValueW(hCu, i, nameBuf.data(), &nLen, nullptr, &type,
                          reinterpret_cast<LPBYTE>(dataBuf.data()), &dLen) != ERROR_SUCCESS) {
            continue;
        }
        std::wstring vName(nameBuf.data(), nLen);
        std::wstring vData;
        if ((type == REG_SZ || type == REG_EXPAND_SZ) && dLen >= sizeof(wchar_t)) {
            vData.assign(dataBuf.data(), dLen / sizeof(wchar_t));
            while (!vData.empty() && vData.back() == L'\0') vData.pop_back();
        }
        if (_wcsicmp(vName.c_str(), kRegFontValueName) == 0 ||
            ContainsCaseInsensitiveW(vName, L"(saeot)") ||
            ContainsCaseInsensitiveW(vName, L"[saeot]") ||
            ContainsCaseInsensitiveW(vData, L"\\saeot\\sym_fonts\\") ||
            ContainsCaseInsensitiveW(vData, kSaeotSymbolsFileName)) {
            toDelete.push_back(std::move(vName));
        }
    }
    bool deletedAny = false;
    for (const auto& name : toDelete) {
        if (RegDeleteValueW(hCu, name.c_str()) == ERROR_SUCCESS) {
            deletedAny = true;
        }
    }
    return deletedAny;
}

} // namespace

void WarmCoreSymbolAugmentedFontCache() {
    EnsureSaeotDataDirectoryAcls();
    const auto activeMirrors = CollectOrBuildCoreShadowMirrors(/*buildMissing=*/true);
    PruneStaleSymbolMirrors(activeMirrors);
}

static std::wstring GetSystemSymbolsFontPath() {
    return GetSaeotDataDir() + L"\\fonts\\" + kSaeotSymbolsFileName;
}

static std::wstring GetUserSymbolsFontPath() {
    return GetSaeotUserDataDir() + L"\\fonts\\" + kSaeotSymbolsFileName;
}

std::wstring GetSaeotSymbolsFontPath() {
    return IsCurrentProcessElevated() ? GetSystemSymbolsFontPath() : GetUserSymbolsFontPath();
}

std::wstring ResolveExistingSaeotSymbolsFontPath() {
    const std::wstring sysPath = GetSystemSymbolsFontPath();
    if (GetFileAttributesW(sysPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        return sysPath;
    }
    const std::wstring usrPath = GetUserSymbolsFontPath();
    if (GetFileAttributesW(usrPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        return usrPath;
    }
    return {};
}

static bool TryWriteSymbolsFontAt(const std::wstring& path, const std::vector<uint8_t>& bytes) {
    size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        std::wstring dir = path.substr(0, slash);
        size_t parentSlash = dir.find_last_of(L"\\/");
        if (parentSlash != std::wstring::npos) {
            std::wstring parentDir = dir.substr(0, parentSlash);
            CreateDirectoryW(parentDir.c_str(), nullptr);
            GrantAppContainerReadExecuteAcl(parentDir);
        }
        CreateDirectoryW(dir.c_str(), nullptr);
        GrantAppContainerReadExecuteAcl(dir);
    }

    // If an identical up-to-date file already exists, reuse it without touching locked handles!
    {
        std::ifstream existing(path, std::ios::binary | std::ios::ate);
        if (existing.is_open()) {
            const std::streamsize sz = existing.tellg();
            if (sz == static_cast<std::streamsize>(bytes.size())) {
                existing.seekg(0, std::ios::beg);
                std::vector<uint8_t> disk(static_cast<size_t>(sz));
                if (existing.read(reinterpret_cast<char*>(disk.data()), sz) &&
                    memcmp(disk.data(), bytes.data(), bytes.size()) == 0) {
                    StripZoneIdentifierBestEffort(path);
                    GrantAppContainerReadExecuteAcl(path);
                    return true;
                }
            }
        }
    }

    // Write via temp file + ReplaceFile/MoveFileEx for atomic update
    const std::wstring tmpPath = path + L".tmp";
    {
        std::ofstream ofs(tmpPath, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) return false;
        ofs.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (!ofs.good()) {
            ofs.close();
            DeleteFileW(tmpPath.c_str());
            return false;
        }
    }

    StripZoneIdentifierBestEffort(tmpPath);
    if (!MoveFileExW(tmpPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmpPath.c_str());
        // If destination is locked in-use by Windows FontCache, reuse existing file if non-empty
        WIN32_FILE_ATTRIBUTE_DATA fad{};
        if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad) && fad.nFileSizeLow > 1024) {
            StripZoneIdentifierBestEffort(path);
            GrantAppContainerReadExecuteAcl(path);
            return true;
        }
        return false;
    }

    StripZoneIdentifierBestEffort(path);
    GrantAppContainerReadExecuteAcl(path);
    return true;
}

static INIT_ONCE g_symTtfBufOnce = INIT_ONCE_STATIC_INIT;
static std::vector<uint8_t>* g_symTtfBufPtr = nullptr;

static BOOL CALLBACK InitSymTtfBufOnce(PINIT_ONCE, PVOID, PVOID*) {
    g_symTtfBufPtr = new std::vector<uint8_t>(BuildSaeotSymbolsTtfBuffer());
    return TRUE;
}

std::wstring EnsureSaeotSymbolsFontFile() {
    InitOnceExecuteOnce(&g_symTtfBufOnce, InitSymTtfBufOnce, nullptr, nullptr);
    const std::vector<uint8_t>& kFontBytes = *g_symTtfBufPtr;
    if (kFontBytes.size() < 256) return {};

    // Try system-wide %ProgramData%\saeot\fonts first (accessible to all users + LPAC/AppContainer)
    const std::wstring sysPath = GetSystemSymbolsFontPath();
    if (TryWriteSymbolsFontAt(sysPath, kFontBytes)) {
        return sysPath;
    }

    // Fallback to %LOCALAPPDATA%\saeot\fonts when running unelevated and ProgramData is locked
    const std::wstring usrPath = GetUserSymbolsFontPath();
    if (TryWriteSymbolsFontAt(usrPath, kFontBytes)) {
        return usrPath;
    }

    return ResolveExistingSaeotSymbolsFontPath();
}

namespace {

static std::string WideToUtf8Local(const wchar_t* ws) {
    if (!ws || !ws[0]) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, ws, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string out(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws, -1, out.data(), n, nullptr, nullptr);
    return out;
}

static std::string BuildGeckoPuaUnicodeRangeCss() {
    std::vector<uint32_t> puaCps;
    for (uint32_t cp : GetAllSaeotSymbolCodepoints()) {
        if (ClassifySaeotSymbol(cp) != SaeotSymbolCategory::AppleKeyboard) {
            puaCps.push_back(cp);
        }
    }
    std::sort(puaCps.begin(), puaCps.end());
    puaCps.erase(std::unique(puaCps.begin(), puaCps.end()), puaCps.end());

    std::string out;
    out.reserve(512u);
    size_t i = 0;
    while (i < puaCps.size()) {
        const uint32_t start = puaCps[i];
        uint32_t end = start;
        while ((i + 1u) < puaCps.size() && puaCps[i + 1u] == end + 1u) {
            ++i;
            end = puaCps[i];
        }
        if (!out.empty()) out += ',';
        char buf[32]{};
        if (start == end) {
            snprintf(buf, sizeof(buf), "U+%X", start);
        } else {
            snprintf(buf, sizeof(buf), "U+%X-%X", start, end);
        }
        out += buf;
        ++i;
    }
    return out;
}

static std::string BuildGeckoUserContentCssBlock() {
    // Popular text webfonts (Korean / Japanese / Chinese / Global UI & Code) that frequently appear
    // as `font-family: '<WebFont>', sans-serif;` on sites like meeco.kr.
    // CRITICAL SAFETY:
    //  1) ZERO icon fonts are ever listed here.
    //  2) Any family already installed locally in DirectWrite is SKIPPED so user-origin @font-face
    //     can NEVER shadow a locally installed Windows font family (gfxFontGroup::AddPlatformFont!).
    //  3) User-origin @font-face sits BELOW author @font-face in CSS cascade order, so glyphs
    //     already defined by the website's own webfont are 100% preserved and ONLY missing Saeot
    //     PUA symbols (Apple Logo, Nintendo, Linux Tux) are filled from local('Saeot Symbols')!
    static constexpr const wchar_t* kWebfontCandidates[] = {
        // Korean webfonts
        L"Pretendard", L"Pretendard Variable", L"Pretendard JP", L"Pretendard JP Variable", L"Pretendard STD",
        L"SUIT", L"SUIT Variable", L"Wanted Sans", L"Wanted Sans Variable",
        L"Spoqa Han Sans", L"Spoqa Han Sans Neo",
        L"Noto Sans KR", L"Noto Serif KR",
        L"NanumGothic", L"Nanum Gothic", L"\uB098\uB214\uACE0\uB515",
        L"NanumBarunGothic", L"\uB098\uB214\uBC14\uB978\uACE0\uB515",
        L"NanumSquare", L"\uB098\uB214\uC2A4\uD018\uC5B4", L"NanumSquareNeo", L"NanumSquare Neo", L"NanumSquareRound",
        L"NanumMyeongjo", L"\uB098\uB214\uBA85\uC870",
        L"Apple SD Gothic Neo", L"IBM Plex Sans KR",
        L"Gmarket Sans", L"GmarketSansMedium", L"GmarketSans",
        L"Paperlogy", L"LINESeedKR", L"LINE Seed Sans KR",
        L"Gothic A1", L"Gowun Dodum", L"Gowun Batang",
        L"KoPubDotum", L"KoPubWorldDotum", L"\uBCF8\uACE0\uB515",
        L"Source Han Sans KR", L"Source Han Sans K",
        L"S-CoreDream", L"RIDIBatang", L"MaruBuri", L"D2Coding",
        // Japanese & Chinese webfonts
        L"Noto Sans JP", L"Noto Serif JP", L"Noto Sans SC", L"Noto Sans TC", L"Noto Serif SC", L"Noto Serif TC",
        L"Hiragino Sans", L"Hiragino Kaku Gothic ProN", L"Hiragino Kaku Gothic Pro",
        L"BIZ UDPGothic", L"M PLUS 1p", L"M PLUS Rounded 1c", L"Zen Kaku Gothic New", L"Source Han Sans JP",
        L"PingFang SC", L"PingFang TC", L"PingFang HK", L"MiSans", L"HarmonyOS Sans",
        // Global UI / Web / Code webfonts
        L"Inter", L"Inter Variable", L"Roboto", L"Roboto Flex",
        L"Open Sans", L"Lato", L"Montserrat", L"Poppins",
        L"Source Sans 3", L"Source Sans Pro", L"Nunito", L"Nunito Sans",
        L"Work Sans", L"Plus Jakarta Sans", L"DM Sans", L"Manrope", L"Outfit",
        L"Geist", L"Geist Sans", L"Geist Mono",
        L"IBM Plex Sans", L"IBM Plex Mono",
        L"SF Pro", L"SF Pro Text", L"SF Pro Display", L"Helvetica Neue", L"Helvetica",
        L"Ubuntu", L"Fira Sans", L"Fira Code", L"JetBrains Mono",
        L"Source Code Pro", L"Roboto Mono", L"Inconsolata", L"Cascadia Code", L"Cascadia Mono",
        L"Reddit Sans", L"TwitterChirp", L"Chirp", L"gg sans", L"Slack-Lato",
        L"Merriweather", L"Playfair Display", L"PT Sans", L"Rubik", L"Raleway",
        L"Quicksand", L"Karla", L"Mulish", L"Barlow", L"Space Grotesk",
        L"Lexend", L"Sora", L"Figtree", L"Public Sans", L"Atkinson Hyperlegible"
    };

    const std::string puaRange = BuildGeckoPuaUnicodeRangeCss();
    if (puaRange.empty()) return {};

    // Probe DirectWrite's installed system font collection once so locally installed families are skipped!
    IDWriteFactory* dwFac = nullptr;
    IDWriteFontCollection* sysCol = nullptr;
    HMODULE hDw = LoadLibraryW(L"dwrite.dll");
    if (hDw) {
        using FnDwCreate = HRESULT(WINAPI*)(DWRITE_FACTORY_TYPE, REFIID, IUnknown**);
        if (auto pCreate = reinterpret_cast<FnDwCreate>(GetProcAddress(hDw, "DWriteCreateFactory"))) {
            IUnknown* unk = nullptr;
            if (SUCCEEDED(pCreate(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), &unk)) && unk) {
                if (SUCCEEDED(unk->QueryInterface(__uuidof(IDWriteFactory), reinterpret_cast<void**>(&dwFac))) && dwFac) {
                    dwFac->GetSystemFontCollection(&sysCol, FALSE);
                }
                unk->Release();
            }
        }
    }

    auto isLocallyInstalled = [&](const wchar_t* famW) -> bool {
        if (!sysCol || !famW || !famW[0]) return false;
        UINT32 idx = 0;
        BOOL exists = FALSE;
        return SUCCEEDED(sysCol->FindFamilyName(famW, &idx, &exists)) && exists != FALSE;
    };

    std::string css;
    css.reserve(40000u);
    css += "/* >>> SAEOT-SYMBOLS-BEGIN (auto-managed by saeot; do not edit inside markers) >>> */\n";
    for (const wchar_t* famW : kWebfontCandidates) {
        if (isLocallyInstalled(famW)) continue;
        const std::string famUtf8 = WideToUtf8Local(famW);
        if (famUtf8.empty()) continue;
        css += "@font-face{font-family:'";
        css += famUtf8;
        css += "';font-weight:100 900;font-style:normal;font-stretch:50% 200%;src:local('Saeot Symbols');unicode-range:";
        css += puaRange;
        css += ";}\n";
        css += "@font-face{font-family:'";
        css += famUtf8;
        css += "';font-weight:100 900;font-style:italic;font-stretch:50% 200%;src:local('Saeot Symbols');unicode-range:";
        css += puaRange;
        css += ";}\n";
    }
    css += "/* <<< SAEOT-SYMBOLS-END <<< */\n";

    if (sysCol) sysCol->Release();
    if (dwFac) dwFac->Release();
    if (hDw) FreeLibrary(hDw);
    return css;
}

static bool IsWhitespaceOnlyAscii(const std::string& s) noexcept {
    for (unsigned char c : s) {
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') return false;
    }
    return true;
}

static bool WriteUtf8FileAtomic(const std::wstring& path, const std::string& content) {
    const size_t sl = path.find_last_of(L"\\/");
    if (sl != std::wstring::npos) {
        CreateDirectoryW(path.substr(0, sl).c_str(), nullptr);
    }
    wchar_t tmpSfx[64]{};
    swprintf_s(tmpSfx, L".saeot.tmp.%lu.%lu", GetCurrentProcessId(), GetCurrentThreadId());
    const std::wstring tmpPath = path + tmpSfx;
    {
        std::ofstream ofs(tmpPath, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) return false;
        ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
        if (!ofs.good()) {
            ofs.close();
            DeleteFileW(tmpPath.c_str());
            return false;
        }
    }
    if (!MoveFileExW(tmpPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }
    return true;
}

static bool UpdateMarkedUtf8File(
    const std::wstring& path,
    const std::string& beginMarker,
    const std::string& endMarker,
    const std::string& desiredBlock,
    bool enable,
    bool* outDeletedEmpty = nullptr)
{
    if (outDeletedEmpty) *outDeletedEmpty = false;

    std::string orig;
    bool existed = false;
    {
        std::ifstream ifs(path, std::ios::binary | std::ios::ate);
        if (ifs.is_open()) {
            existed = true;
            const std::streamoff sz = ifs.tellg();
            if (sz > 0 && sz < 8LL * 1024LL * 1024LL) {
                orig.resize(static_cast<size_t>(sz));
                ifs.seekg(0, std::ios::beg);
                ifs.read(orig.data(), static_cast<std::streamsize>(sz));
            }
        }
    }

    std::string stripped = orig;
    bool hadMarkers = false;
    const size_t bPos = stripped.find(beginMarker);
    if (bPos != std::string::npos) {
        const size_t ePos = stripped.find(endMarker, bPos + beginMarker.size());
        if (ePos != std::string::npos) {
            hadMarkers = true;
            size_t eraseStart = bPos;
            size_t eraseEnd   = ePos + endMarker.size();
            if (eraseEnd < stripped.size() && stripped[eraseEnd] == '\r') ++eraseEnd;
            if (eraseEnd < stripped.size() && stripped[eraseEnd] == '\n') ++eraseEnd;
            if (eraseStart > 0 && stripped[eraseStart - 1u] == '\n') {
                // Trim a single blank separator line we inserted before our block
                size_t prev = eraseStart - 1u;
                if (prev > 0 && stripped[prev - 1u] == '\r') --prev;
                if (prev > 0 && stripped[prev - 1u] == '\n') {
                    eraseStart = prev;
                }
            }
            stripped.erase(eraseStart, eraseEnd - eraseStart);
        }
    }

    if (!enable) {
        if (!existed || !hadMarkers) return true;
        if (IsWhitespaceOnlyAscii(stripped)) {
            DeleteFileW(path.c_str());
            if (outDeletedEmpty) *outDeletedEmpty = true;
            return true;
        }
        return WriteUtf8FileAtomic(path, stripped);
    }

    if (desiredBlock.empty()) return false;
    std::string updated = stripped;
    if (!updated.empty() && updated.back() != '\n') {
        updated += '\n';
    }
    updated += desiredBlock;

    if (existed && updated == orig) {
        return true; // Already up to date -> zero disk churn
    }
    return WriteUtf8FileAtomic(path, updated);
}

static bool SyncAllGeckoWebfontSymbolRules(bool enable) {
    wchar_t appData[MAX_PATH]{};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, appData)) || !appData[0]) {
        return false;
    }

    static constexpr const wchar_t* kGeckoProfileRoots[] = {
        L"\\Mozilla\\Firefox\\Profiles",
        L"\\Waterfox\\Profiles",
        L"\\LibreWolf\\Profiles",
        L"\\Floorp\\Profiles",
        L"\\zen\\Profiles",
        L"\\Thunderbird\\Profiles"
    };

    bool anyTouched = false;
    for (const wchar_t* relRoot : kGeckoProfileRoots) {
        const std::wstring rootDir = std::wstring(appData) + relRoot;
        if (GetFileAttributesW(rootDir.c_str()) == INVALID_FILE_ATTRIBUTES) continue;

        WIN32_FIND_DATAW fd{};
        HANDLE hFind = FindFirstFileW((rootDir + L"\\*").c_str(), &fd);
        if (hFind == INVALID_HANDLE_VALUE) continue;
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
            const std::wstring profDir = rootDir + L"\\" + fd.cFileName;
            // Only manage active Gecko profiles that already contain prefs.js
            if (GetFileAttributesW((profDir + L"\\prefs.js").c_str()) == INVALID_FILE_ATTRIBUTES) {
                continue;
            }
            if (SyncGeckoWebfontSymbolRulesForProfileDir(profDir, enable)) {
                anyTouched = true;
            }
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    }
    return anyTouched;
}

} // namespace

bool SyncGeckoWebfontSymbolRulesForProfileDir(const std::wstring& profileDir, bool enable) {
    if (profileDir.empty() || GetFileAttributesW(profileDir.c_str()) == INVALID_FILE_ATTRIBUTES) {
        return false;
    }

    const std::string kCssBegin = "/* >>> SAEOT-SYMBOLS-BEGIN";
    const std::string kCssEnd   = "/* <<< SAEOT-SYMBOLS-END <<< */";
    const std::string kJsBegin  = "// >>> SAEOT-SYMBOLS-BEGIN";
    const std::string kJsEnd    = "// <<< SAEOT-SYMBOLS-END <<<";

    const std::wstring chromeDir = profileDir + L"\\chrome";
    const std::wstring cssPath   = chromeDir + L"\\userContent.css";
    const std::wstring userJsPath = profileDir + L"\\user.js";

    std::string cssBlock;
    std::string jsBlock;
    if (enable) {
        cssBlock = BuildGeckoUserContentCssBlock();
        jsBlock =
            "// >>> SAEOT-SYMBOLS-BEGIN (auto-managed by saeot) >>>\n"
            "user_pref(\"toolkit.legacyUserProfileCustomizations.stylesheets\", true);\n"
            "// <<< SAEOT-SYMBOLS-END <<<\n";
    }

    bool cssDeletedEmpty = false;
    const bool cssOk = UpdateMarkedUtf8File(cssPath, kCssBegin, kCssEnd, cssBlock, enable, &cssDeletedEmpty);
    if (!enable && cssDeletedEmpty) {
        // Remove chrome\ ONLY if completely empty (fails cleanly if user has userChrome.css or other files)
        RemoveDirectoryW(chromeDir.c_str());
    }

    // For user.js: if enabling and user ALREADY set stylesheets=true outside our markers, avoid duplicate pref
    bool jsOk = true;
    if (enable) {
        bool alreadyHasPrefOutsideMarkers = false;
        {
            std::ifstream ifs(userJsPath, std::ios::binary);
            if (ifs.is_open()) {
                std::string existing((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
                const size_t bp = existing.find(kJsBegin);
                if (bp != std::string::npos) {
                    const size_t ep = existing.find(kJsEnd, bp);
                    if (ep != std::string::npos) {
                        existing.erase(bp, (ep + kJsEnd.size()) - bp);
                    }
                }
                if (existing.find("toolkit.legacyUserProfileCustomizations.stylesheets") != std::string::npos) {
                    alreadyHasPrefOutsideMarkers = true;
                }
            }
        }
        if (!alreadyHasPrefOutsideMarkers) {
            jsOk = UpdateMarkedUtf8File(userJsPath, kJsBegin, kJsEnd, jsBlock, true);
        }
    } else {
        jsOk = UpdateMarkedUtf8File(userJsPath, kJsBegin, kJsEnd, {}, false);
    }

    return cssOk && jsOk;
}

bool ActivateSaeotSymbolsFont() {
    ScopedNamedMutex lock(kMutexRegistryGuardName, 15000);

    EnsureSaeotDataDirectoryAcls();

    const std::wstring fontPath = EnsureSaeotSymbolsFontFile();
    if (fontPath.empty()) {
        return false;
    }

    const DWORD pathBytes = static_cast<DWORD>((fontPath.size() + 1) * sizeof(wchar_t));
    bool regOk = false;

    // 1. CRITICAL WPF COMPATIBILITY (RaiDrive / PresentationCore / MS.Internal.FontCache):
    //    NEVER write absolute paths (C:\ProgramData\...) into HKLM\...\Fonts or
    //    HKLM\...\FontLink\SystemLink — stock Windows strictly stores bare filenames there and
    //    WPF's font subsystem can throw ArgumentException / crash at first text paint when HKLM
    //    font registry keys contain absolute paths! Auto-clean any legacy v1.6.2-v1.6.5 entries
    //    on upgrade so HKLM stays 100% Windows stock.
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kRegFontsPath, 0, KEY_WRITE, &hKey) == ERROR_SUCCESS) {
        RegDeleteValueW(hKey, kRegFontValueName);
        RegCloseKey(hKey);
    }
    UpdateFontLinkSystemLink(L"", false);

    // 2. Build/reuse read-only DirectWrite-validated symbol-augmented mirrors (%ProgramData%\saeot\sym_fonts\)
    //    for core Windows 11 UI, Web, Code, and CJK fonts (including Variable Fonts & .ttc collections) and
    //    register them alongside "Saeot Symbols (TrueType)" strictly in Windows 10/11's official per-user
    //    HKCU Fonts registry key (which Windows 11 FontCache indexes natively with absolute paths across ALL
    //    processes — including unhooked Firefox Win32k Lockdown, Chrome/Edge CIG, WinUI 3, WPF, & Win32 —
    //    with ZERO C:\Windows\Fonts edits and instant clean revert on OFF!).
    const auto shadowMirrors = CollectOrBuildCoreShadowMirrors(/*buildMissing=*/true);
    PruneStaleSymbolMirrors(shadowMirrors);

    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRegFontsPath, 0, nullptr, 0, KEY_READ | KEY_WRITE, nullptr, &hKey, nullptr) == ERROR_SUCCESS) {
        // Prune any stale saeot-owned HKCU entries (e.g., pre-v1.6.6 mirrors or removed user fonts)
        // that are no longer in the current validated shadow set, without churning unchanged values.
        std::map<std::wstring, std::wstring> desiredLower;
        desiredLower[ToLowerW(kRegFontValueName)] = fontPath;
        for (const auto& kv : shadowMirrors) {
            desiredLower[ToLowerW(kv.first)] = kv.second;
        }
        DWORD valueCount = 0, maxNameLen = 0, maxDataLen = 0;
        if (RegQueryInfoKeyW(hKey, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                             &valueCount, &maxNameLen, &maxDataLen, nullptr, nullptr) == ERROR_SUCCESS) {
            std::vector<std::wstring> staleNames;
            std::vector<wchar_t> nameBuf(maxNameLen + 2u, L'\0');
            std::vector<wchar_t> dataBuf(maxDataLen / sizeof(wchar_t) + 4u, L'\0');
            for (DWORD i = 0; i < valueCount; ++i) {
                DWORD nLen = maxNameLen + 1u, dLen = maxDataLen, type = 0;
                if (RegEnumValueW(hKey, i, nameBuf.data(), &nLen, nullptr, &type,
                                  reinterpret_cast<LPBYTE>(dataBuf.data()), &dLen) != ERROR_SUCCESS) {
                    continue;
                }
                std::wstring vName(nameBuf.data(), nLen);
                std::wstring vData;
                if ((type == REG_SZ || type == REG_EXPAND_SZ) && dLen >= sizeof(wchar_t)) {
                    vData.assign(dataBuf.data(), dLen / sizeof(wchar_t));
                    while (!vData.empty() && vData.back() == L'\0') vData.pop_back();
                }
                const bool isSaeotOwned =
                    _wcsicmp(vName.c_str(), kRegFontValueName) == 0 ||
                    ContainsCaseInsensitiveW(vName, L"(saeot)") ||
                    ContainsCaseInsensitiveW(vName, L"[saeot]") ||
                    ContainsCaseInsensitiveW(vData, L"\\saeot\\sym_fonts\\") ||
                    ContainsCaseInsensitiveW(vData, kSaeotSymbolsFileName);
                if (isSaeotOwned) {
                    const std::wstring vNameLow = ToLowerW(vName);
                    if (desiredLower.find(vNameLow) == desiredLower.end()) {
                        staleNames.push_back(std::move(vName));
                    }
                }
            }
            for (const auto& stale : staleNames) {
                RegDeleteValueW(hKey, stale.c_str());
            }
        }

        if (RegSetValueExW(hKey, kRegFontValueName, 0, REG_SZ,
                reinterpret_cast<const BYTE*>(fontPath.c_str()), pathBytes) == ERROR_SUCCESS) {
            regOk = true;
        }
        for (const auto& kv : shadowMirrors) {
            const DWORD mBytes = static_cast<DWORD>((kv.second.size() + 1u) * sizeof(wchar_t));
            RegSetValueExW(hKey, kv.first.c_str(), 0, REG_SZ,
                reinterpret_cast<const BYTE*>(kv.second.c_str()), mBytes);
        }
        RegFlushKey(hKey);
        RegCloseKey(hKey);
    }

    // 3. Register "Saeot Symbols" in live GDI font table AND pulse win32k's font generation counter
    //    (after a brief settle beat for bulk HKCU RegSetValueExW writes) so Windows 11 FontCache service
    //    immediately rebuilds its global shared section across ALL processes (even checkForUpdates=FALSE!).
    Sleep(80);
    if (IsFontRegisteredInGdiSession(kSaeotSymbolsFamilyName)) {
        RemoveFontResourceW(fontPath.c_str());
    }
    AddFontResourceW(fontPath.c_str());

    // 5. Sync non-destructive Gecko/Firefox @font-face PUA bridge rules (chrome/userContent.css + user.js)
    //    for non-local webfonts (e.g. Pretendard, Roboto, Inter) so Gecko's W3C generic-family PUA rule
    //    never blocks Apple Logo / Nintendo / Linux Tux on webfont + sans-serif sites like meeco.kr.
    if (IsInteractiveUserSession()) {
        SyncAllGeckoWebfontSymbolRules(/*enable=*/true);
    }

    // 6. Also refresh DirectWrite FontCache cross-process section cleanly and notify windows.
    FlushDirectWriteSystemFontCache(/*waitForDeactivateDrain=*/false, fontPath);
    if (IsInteractiveUserSession()) {
        SendNotifyMessageW(HWND_BROADCAST, WM_FONTCHANGE, 0, 0);
    }

    return regOk || IsFontRegisteredInGdiSession(kSaeotSymbolsFamilyName);
}

bool DeactivateSaeotSymbolsFont() {
    ScopedNamedMutex lock(kMutexRegistryGuardName, 10000);

    // 1. Strip saeot_symbols.ttf from HKLM FontLink\SystemLink (best-effort)
    UpdateFontLinkSystemLink(L"", false);

    // 2. Remove "Saeot Symbols (TrueType)" from HKLM Fonts and remove ALL saeot-registered entries
    //    ("Saeot Symbols (TrueType)", "*(saeot)*", "*[saeot]*", and any path under \saeot\sym_fonts\) from HKCU Fonts!
    bool deletedAnyReg = false;
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kRegFontsPath, 0, KEY_WRITE, &hKey) == ERROR_SUCCESS) {
        if (RegDeleteValueW(hKey, kRegFontValueName) == ERROR_SUCCESS) {
            deletedAnyReg = true;
        }
        RegCloseKey(hKey);
    }
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegFontsPath, 0, KEY_READ | KEY_WRITE, &hKey) == ERROR_SUCCESS) {
        if (CleanupAllSaeotHkcuShadowValues(hKey)) {
            deletedAnyReg = true;
        }
        RegCloseKey(hKey);
    }

    // 3. Drain any stacked GDI font refcounts cleanly. If any HKCU/HKLM entries were removed,
    //    wait briefly for bulk RegDeleteValueW notifications to land, then issue ONE clean win32k
    //    font-generation pulse (Add+Remove on saeot_symbols.ttf) so Windows 11 FontCache service
    //    synchronously rebuilds its cross-process shared section and drops ALL removed HKCU shadows!
    const std::wstring candidates[2] = { GetSystemSymbolsFontPath(), GetUserSymbolsFontPath() };
    bool removedAnyGdi = false;
    std::wstring existingPath;
    for (const auto& path : candidates) {
        if (existingPath.empty() && GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
            existingPath = path;
        }
        for (int i = 0; i < 8 && RemoveFontResourceW(path.c_str()) != FALSE; ++i) {
            removedAnyGdi = true;
        }
    }
    if ((deletedAnyReg || removedAnyGdi) && !existingPath.empty()) {
        Sleep(60);
        if (AddFontResourceW(existingPath.c_str()) > 0) {
            Sleep(35);
            RemoveFontResourceW(existingPath.c_str());
        }
        Sleep(180);
    }

    // 4. Cleanly strip saeot-managed Firefox/Gecko userContent.css & user.js symbol blocks
    //    (preserving any user-authored CSS/prefs outside our markers byte-for-byte).
    if (IsInteractiveUserSession()) {
        SyncAllGeckoWebfontSymbolRules(/*enable=*/false);
    }

    // 5. Synchronously verify & flush DirectWrite FontCache so removed HKCU shadows revert to stock immediately!
    FlushDirectWriteSystemFontCache(/*waitForDeactivateDrain=*/true, existingPath);
    if (IsInteractiveUserSession()) {
        SendNotifyMessageW(HWND_BROADCAST, WM_FONTCHANGE, 0, 0);
    }
    return true;
}

bool IsSaeotSymbolsFontRegistered() {
    auto hasInRoot = [](HKEY root) -> bool {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(root, kRegFontsPath, 0, KEY_READ, &hKey) != ERROR_SUCCESS) return false;
        DWORD type = 0, sz = 0;
        bool ok = (RegQueryValueExW(hKey, kRegFontValueName, nullptr, &type, nullptr, &sz) == ERROR_SUCCESS &&
                   type == REG_SZ && sz > sizeof(wchar_t));
        RegCloseKey(hKey);
        return ok;
    };
    return hasInRoot(HKEY_LOCAL_MACHINE) || hasInRoot(HKEY_CURRENT_USER);
}

// ============================================================================
// High-Resolution (Power-of-2 up to 4096px) Transparent PNG Rasterizer
// for Google Docs Clipboard-Paste Fallback (Pure C++20 RFC 1951 Deflate PNG)
// ============================================================================
namespace {

uint32_t ComputeCrc32(const uint8_t* data, size_t len) noexcept {
    static uint32_t table[256]{};
    static bool initialized = false;
    if (!initialized) {
        for (uint32_t n = 0; n < 256u; ++n) {
            uint32_t c = n;
            for (int k = 0; k < 8; ++k) {
                c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            }
            table[n] = c;
        }
        initialized = true;
    }
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc = table[(crc ^ data[i]) & 0xFFu] ^ (crc >> 8);
    }
    return crc ^ 0xFFFFFFFFu;
}

uint32_t ComputeAdler32(const uint8_t* data, size_t len) noexcept {
    uint32_t s1 = 1u;
    uint32_t s2 = 0u;
    constexpr size_t kNMax = 5552u;
    size_t i = 0;
    while (i < len) {
        const size_t chunk = std::min<size_t>(kNMax, len - i);
        for (size_t j = 0; j < chunk; ++j) {
            s1 += data[i + j];
            s2 += s1;
        }
        s1 %= 65521u;
        s2 %= 65521u;
        i += chunk;
    }
    return (s2 << 16) | s1;
}

void AppendBE32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8)  & 0xFFu));
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
}

void AppendPngChunk(std::vector<uint8_t>& out, const char type[4], const uint8_t* data, size_t len) {
    AppendBE32(out, static_cast<uint32_t>(len));
    const size_t crcStart = out.size();
    out.push_back(static_cast<uint8_t>(type[0]));
    out.push_back(static_cast<uint8_t>(type[1]));
    out.push_back(static_cast<uint8_t>(type[2]));
    out.push_back(static_cast<uint8_t>(type[3]));
    if (data && len > 0) {
        out.insert(out.end(), data, data + len);
    }
    const uint32_t crc = ComputeCrc32(out.data() + crcStart, 4u + len);
    AppendBE32(out, crc);
}

struct DeflateBitWriter {
    std::vector<uint8_t>& out;
    uint32_t              bitBuf = 0;
    int                   bitCnt = 0;

    void WriteLsb(uint32_t bits, int count) {
        bitBuf |= (bits << bitCnt);
        bitCnt += count;
        while (bitCnt >= 8) {
            out.push_back(static_cast<uint8_t>(bitBuf & 0xFFu));
            bitBuf >>= 8;
            bitCnt -= 8;
        }
    }

    void WriteMsb(uint32_t bits, int count) {
        uint32_t rev = 0;
        for (int i = 0; i < count; ++i) {
            rev = (rev << 1) | ((bits >> i) & 1u);
        }
        WriteLsb(rev, count);
    }

    void WriteFixedLitLen(uint32_t sym) {
        if (sym <= 143u) {
            WriteMsb(0x30u + sym, 8);
        } else if (sym <= 255u) {
            WriteMsb(0x190u + (sym - 144u), 9);
        } else if (sym <= 279u) {
            WriteMsb(sym - 256u, 7);
        } else {
            WriteMsb(0xC0u + (sym - 280u), 8);
        }
    }

    void WriteMatch(uint32_t len, uint32_t dist) {
        static constexpr uint16_t kLenBase[29] = {
            3, 4, 5, 6, 7, 8, 9, 10,
            11, 13, 15, 17, 19, 23, 27, 31,
            35, 43, 51, 59, 67, 83, 99, 115,
            131, 163, 195, 227, 258
        };
        static constexpr uint8_t kLenExtra[29] = {
            0, 0, 0, 0, 0, 0, 0, 0,
            1, 1, 1, 1, 2, 2, 2, 2,
            3, 3, 3, 3, 4, 4, 4, 4,
            5, 5, 5, 5, 0
        };
        static constexpr uint16_t kDistBase[30] = {
            1, 2, 3, 4,
            5, 7, 9, 13,
            17, 25, 33, 49,
            65, 97, 129, 193,
            257, 385, 513, 769,
            1025, 1537, 2049, 3073,
            4097, 6145, 8193, 12289,
            16385, 24577
        };
        static constexpr uint8_t kDistExtra[30] = {
            0, 0, 0, 0,
            1, 1, 2, 2,
            3, 3, 4, 4,
            5, 5, 6, 6,
            7, 7, 8, 8,
            9, 9, 10, 10,
            11, 11, 12, 12,
            13, 13
        };

        uint32_t li = 28u;
        if (len < 258u) {
            li = 0u;
            while (li < 27u && len >= kLenBase[li + 1u]) ++li;
        }
        WriteFixedLitLen(257u + li);
        if (kLenExtra[li] > 0) {
            WriteLsb(len - kLenBase[li], kLenExtra[li]);
        }

        uint32_t di = 0u;
        while (di < 29u && dist >= kDistBase[di + 1u]) ++di;
        WriteMsb(di, 5);
        if (kDistExtra[di] > 0) {
            WriteLsb(dist - kDistBase[di], kDistExtra[di]);
        }
    }

    void FlushToByte() {
        if (bitCnt > 0) {
            out.push_back(static_cast<uint8_t>(bitBuf & 0xFFu));
            bitBuf = 0;
            bitCnt = 0;
        }
    }
};

// Encodes 8-bit antialiased alpha [width x height] tinted with `inkRgb` into a standards-compliant
// ISO/IEC 15948 Indexed+tRNS transparent PNG (Color Type 3, 256-entry PLTE + full 8-bit tRNS alpha)
// using PNG Filter Type 1 (Sub, bpp=1) + RFC 1951 Fixed-Huffman LZ77 Deflate.
// Decodes bit-for-bit identically to 32-bit straight-alpha RGBA while using 4x less RAM, 4x faster
// encoding, and ~4x smaller payloads (~35 KB at 2048px, ~120 KB at 4096px!).
bool EncodeAlphaToIndexedPng(
    const uint8_t* alpha,
    uint32_t width,
    uint32_t height,
    uint32_t inkRgb,
    uint32_t pixelsPerMeter,
    std::vector<uint8_t>& outPng)
{
    outPng.clear();
    if (!alpha || width == 0 || height == 0 || width > 4096u || height > 4096u) return false;

    const size_t pixelRowBytes = static_cast<size_t>(width);
    const size_t rowBytes      = 1u + pixelRowBytes;
    std::vector<uint8_t> raw;
    raw.resize(rowBytes * static_cast<size_t>(height));

    // PNG Filter Type 1 (Sub, bpp=1): turns both transparent background (0) & solid interior (255) into 0x00 runs!
    for (uint32_t y = 0; y < height; ++y) {
        const uint8_t* src = alpha + static_cast<size_t>(y) * pixelRowBytes;
        uint8_t*       dst = raw.data() + static_cast<size_t>(y) * rowBytes;
        dst[0] = 0x01u; // Filter Type 1 = Sub
        dst[1] = src[0];
        for (size_t x = 1u; x < pixelRowBytes; ++x) {
            dst[1u + x] = static_cast<uint8_t>(src[x] - src[x - 1u]);
        }
    }

    // RFC 1950 zlib stream wrapping a single RFC 1951 Fixed-Huffman Deflate block (BFINAL=1, BTYPE=01)
    std::vector<uint8_t> zlib;
    zlib.reserve(std::min<size_t>(raw.size() / 8u + 4096u, 512u * 1024u));
    zlib.push_back(0x78u); // CMF: Deflate, 32K sliding window
    zlib.push_back(0x01u); // FLG: Fastest compression, valid FCHECK ((0x78*256+0x01) % 31 == 0)

    DeflateBitWriter bw{ zlib };
    bw.WriteLsb(0b011u, 3); // bit0: BFINAL=1, bit1..2: BTYPE=01 (Fixed Huffman)

    const size_t n = raw.size();
    const uint8_t* p = raw.data();
    const bool canMatchRow = (rowBytes <= 32768u);

    auto measureMatch = [p, n](size_t pos, size_t dist) noexcept -> uint32_t {
        const size_t maxLen = std::min<size_t>(258u, n - pos);
        if (dist == 1u) {
            const uint8_t v = p[pos - 1u];
            size_t m = 0;
            while (m < maxLen && p[pos + m] == v) ++m;
            return static_cast<uint32_t>(m);
        }
        size_t m = 0;
        while (m < maxLen && p[pos + m] == p[pos - dist + m]) ++m;
        return static_cast<uint32_t>(m);
    };

    size_t i = 0;
    while (i < n) {
        uint32_t bestLen  = 0;
        uint32_t bestDist = 0;

        if (i >= 1u && p[i] == p[i - 1u]) {
            const uint32_t l = measureMatch(i, 1u);
            if (l > bestLen) { bestLen = l; bestDist = 1u; }
        }
        if (bestLen < 258u && canMatchRow && i >= rowBytes && p[i] == p[i - rowBytes]) {
            const uint32_t l = measureMatch(i, rowBytes);
            if (l > bestLen) { bestLen = l; bestDist = static_cast<uint32_t>(rowBytes); }
        }

        if (bestLen >= 3u) {
            bw.WriteMatch(bestLen, bestDist);
            i += bestLen;
        } else {
            bw.WriteFixedLitLen(p[i]);
            ++i;
        }
    }

    bw.WriteFixedLitLen(256u); // End-of-block marker
    bw.FlushToByte();
    AppendBE32(zlib, ComputeAdler32(raw.data(), raw.size()));

    static constexpr uint8_t kPngSig[8] = { 0x89u, 'P', 'N', 'G', 0x0Du, 0x0Au, 0x1Au, 0x0Au };
    outPng.reserve(1200u + zlib.size());
    outPng.insert(outPng.end(), kPngSig, kPngSig + 8);

    std::vector<uint8_t> ihdr;
    ihdr.reserve(13u);
    AppendBE32(ihdr, width);
    AppendBE32(ihdr, height);
    ihdr.push_back(8u); // Bit depth 8
    ihdr.push_back(3u); // Color type 3 (Indexed-color with PLTE + full 8-bit tRNS alpha)
    ihdr.push_back(0u); // Compression method 0
    ihdr.push_back(0u); // Filter method 0
    ihdr.push_back(0u); // Interlace method 0 (none)
    AppendPngChunk(outPng, "IHDR", ihdr.data(), ihdr.size());

    if (pixelsPerMeter > 0u) {
        std::vector<uint8_t> phys;
        phys.reserve(9u);
        AppendBE32(phys, pixelsPerMeter);
        AppendBE32(phys, pixelsPerMeter);
        phys.push_back(1u); // Unit specifier: 1 = meter
        AppendPngChunk(outPng, "pHYs", phys.data(), phys.size());
    }

    const uint8_t inkR = static_cast<uint8_t>((inkRgb >> 16) & 0xFFu);
    const uint8_t inkG = static_cast<uint8_t>((inkRgb >> 8)  & 0xFFu);
    const uint8_t inkB = static_cast<uint8_t>(inkRgb & 0xFFu);
    uint8_t plte[256 * 3]{};
    uint8_t trns[256]{};
    for (uint32_t idx = 0; idx < 256u; ++idx) {
        if (idx > 0u) {
            plte[idx * 3u + 0u] = inkR;
            plte[idx * 3u + 1u] = inkG;
            plte[idx * 3u + 2u] = inkB;
        }
        trns[idx] = static_cast<uint8_t>(idx);
    }
    AppendPngChunk(outPng, "PLTE", plte, sizeof(plte));
    AppendPngChunk(outPng, "tRNS", trns, sizeof(trns));
    AppendPngChunk(outPng, "IDAT", zlib.data(), zlib.size());
    AppendPngChunk(outPng, "IEND", nullptr, 0);
    return true;
}

struct PolyEdge2D {
    float x0, y0, x1, y1;
    float yMin, yMax, invDy;
    int   dir; // +1 if y1 > y0, -1 if y1 < y0
};

// Flattens TrueType quadratic spline contours into dense polygon edges in pixel coordinates.
void FlattenBuiltGlyphToEdges(
    const BuiltGlyph& glyph,
    float scaleX,
    float scaleY,
    float offsetX,
    float baselineY,
    int curveSubdiv,
    std::vector<PolyEdge2D>& outEdges)
{
    const int kSubdiv = std::clamp(curveSubdiv, 14, 48);
    auto mapPt = [&](float fx, float fy) -> std::pair<float, float> {
        return { offsetX + fx * scaleX, baselineY - fy * scaleY };
    };
    auto addSeg = [&](std::pair<float, float> a, std::pair<float, float> b) {
        const float dy = b.second - a.second;
        if (std::fabs(dy) < 1e-5f) return;
        const float yLo = (a.second < b.second) ? a.second : b.second;
        const float yHi = (a.second < b.second) ? b.second : a.second;
        outEdges.push_back(PolyEdge2D{
            a.first, a.second, b.first, b.second,
            yLo, yHi, 1.0f / dy, (dy > 0.0f) ? 1 : -1
        });
    };

    for (const auto& contour : glyph.contours) {
        if (contour.size() < 3) continue;

        // Expand TrueType implied midpoints between consecutive off-curve points into explicit on-curve points.
        std::vector<Pt> pts;
        pts.reserve(contour.size() * 2u);
        const size_t n = contour.size();
        for (size_t i = 0; i < n; ++i) {
            const Pt& cur = contour[i];
            const Pt& nxt = contour[(i + 1u) % n];
            pts.push_back(cur);
            if (!cur.onCurve && !nxt.onCurve) {
                pts.push_back(Pt{ 0.5f * (cur.x + nxt.x), 0.5f * (cur.y + nxt.y), true });
            }
        }
        // Rotate so pts[0] is on-curve
        size_t firstOn = 0;
        while (firstOn < pts.size() && !pts[firstOn].onCurve) ++firstOn;
        if (firstOn >= pts.size()) continue;
        if (firstOn > 0) {
            std::rotate(pts.begin(), pts.begin() + static_cast<ptrdiff_t>(firstOn), pts.end());
        }

        const size_t m = pts.size();
        size_t idx = 0;
        while (idx < m) {
            const Pt& p0 = pts[idx];
            const Pt& p1 = pts[(idx + 1u) % m];
            if (p1.onCurve) {
                addSeg(mapPt(p0.x, p0.y), mapPt(p1.x, p1.y));
                idx += 1u;
            } else {
                const Pt& p2 = pts[(idx + 2u) % m];
                const auto a0 = mapPt(p0.x, p0.y);
                const auto a1 = mapPt(p1.x, p1.y);
                const auto a2 = mapPt(p2.x, p2.y);
                auto prev = a0;
                for (int s = 1; s <= kSubdiv; ++s) {
                    const float t = static_cast<float>(s) / static_cast<float>(kSubdiv);
                    const float u = 1.0f - t;
                    const float qx = u * u * a0.first  + 2.0f * u * t * a1.first  + t * t * a2.first;
                    const float qy = u * u * a0.second + 2.0f * u * t * a1.second + t * t * a2.second;
                    const std::pair<float, float> cur{ qx, qy };
                    addSeg(prev, cur);
                    prev = cur;
                }
                idx += 2u;
            }
        }
    }
}

// Fast Active-Edge-List 4x supersampled analytical non-zero winding rasterizer (crisp up to 4096px!).
bool RasterizeEdgesToAlpha(
    std::vector<PolyEdge2D>& edges,
    uint32_t hiWidth,
    uint32_t hiHeight,
    std::vector<uint8_t>& outAlpha)
{
    outAlpha.clear();
    if (edges.empty() || hiWidth == 0 || hiHeight == 0) return false;

    std::sort(edges.begin(), edges.end(), [](const PolyEdge2D& a, const PolyEdge2D& b) {
        return a.yMin < b.yMin;
    });

    outAlpha.assign(static_cast<size_t>(hiWidth) * static_cast<size_t>(hiHeight), 0u);

    constexpr int kSubY = 4;
    struct Hit { float x; int dir; };
    std::vector<size_t> active;
    active.reserve(64u);
    std::vector<Hit> hits;
    hits.reserve(64u);
    std::vector<float> rowCov(hiWidth, 0.0f);

    size_t nextEdge = 0;
    const size_t totalEdges = edges.size();

    for (uint32_t y = 0; y < hiHeight; ++y) {
        bool anyRowCov = false;
        std::fill(rowCov.begin(), rowCov.end(), 0.0f);

        for (int sy = 0; sy < kSubY; ++sy) {
            const float scanY = static_cast<float>(y) + (static_cast<float>(sy) + 0.5f) / static_cast<float>(kSubY);

            while (nextEdge < totalEdges && edges[nextEdge].yMin <= scanY) {
                if (edges[nextEdge].yMax > scanY) {
                    active.push_back(nextEdge);
                }
                ++nextEdge;
            }

            size_t keep = 0;
            hits.clear();
            for (size_t ai = 0; ai < active.size(); ++ai) {
                const size_t ei = active[ai];
                const PolyEdge2D& e = edges[ei];
                if (scanY < e.yMax) {
                    active[keep++] = ei;
                    const float t = (scanY - e.y0) * e.invDy;
                    hits.push_back(Hit{ e.x0 + t * (e.x1 - e.x0), e.dir });
                }
            }
            active.resize(keep);

            if (hits.size() < 2u) continue;
            std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.x < b.x; });

            int winding = 0;
            for (size_t i = 0; i + 1u < hits.size(); ++i) {
                winding += hits[i].dir;
                if (winding != 0) {
                    const float xStart = std::max(0.0f, hits[i].x);
                    const float xEnd   = std::min(static_cast<float>(hiWidth), hits[i + 1u].x);
                    if (xEnd <= xStart) continue;
                    anyRowCov = true;
                    const uint32_t c0 = static_cast<uint32_t>(std::floor(xStart));
                    const uint32_t c1 = std::min<uint32_t>(hiWidth - 1u, static_cast<uint32_t>(std::floor(xEnd)));
                    for (uint32_t c = c0; c <= c1; ++c) {
                        const float seg0 = std::max(xStart, static_cast<float>(c));
                        const float seg1 = std::min(xEnd, static_cast<float>(c + 1u));
                        if (seg1 > seg0) {
                            rowCov[c] += (seg1 - seg0);
                        }
                    }
                }
            }
        }

        if (anyRowCov) {
            uint8_t* dstRow = outAlpha.data() + static_cast<size_t>(y) * static_cast<size_t>(hiWidth);
            for (uint32_t x = 0; x < hiWidth; ++x) {
                if (rowCov[x] > 0.0f) {
                    const float a = std::clamp(rowCov[x] / static_cast<float>(kSubY), 0.0f, 1.0f);
                    dstRow[x] = static_cast<uint8_t>(std::lround(a * 255.0f));
                }
            }
        }
    }
    return true;
}

// 4x supersampled analytical non-zero winding scanline rasterizer for BuiltGlyph vectors (up to 4096px).
bool RasterizeBuiltGlyphHighResAlpha(
    const BuiltGlyph& glyph,
    uint32_t hiHeight,
    std::vector<uint8_t>& outAlpha,
    uint32_t& outHiWidth)
{
    outAlpha.clear();
    outHiWidth = 0;
    if (glyph.contours.empty() || hiHeight < 32u || hiHeight > 4096u) return false;

    float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
    for (const auto& c : glyph.contours) {
        for (const auto& p : c) {
            minX = std::min(minX, p.x);
            maxX = std::max(maxX, p.x);
            minY = std::min(minY, p.y);
            maxY = std::max(maxY, p.y);
        }
    }
    if (maxX <= minX || maxY <= minY) return false;

    // Fit glyph cleanly inside [padY .. hiHeight - padY] preserving exact aspect ratio
    const float padY      = static_cast<float>(hiHeight) * 0.06f;
    const float padX      = static_cast<float>(hiHeight) * 0.06f;
    const float glyphH    = std::max(maxY - minY, 600.0f);
    const float scale     = (static_cast<float>(hiHeight) - 2.0f * padY) / glyphH;
    const float glyphWpx  = (maxX - minX) * scale;
    const uint32_t hiW    = std::clamp<uint32_t>(static_cast<uint32_t>(std::ceil(glyphWpx + 2.0f * padX)), 32u, 4096u);
    const float offsetX   = 0.5f * (static_cast<float>(hiW) - glyphWpx) - minX * scale;
    const float baselineY = (static_cast<float>(hiHeight) - padY) + minY * scale;

    std::vector<PolyEdge2D> edges;
    edges.reserve(1024u);
    const int subdiv = std::clamp<int>(static_cast<int>(hiHeight / 48u), 16, 48);
    FlattenBuiltGlyphToEdges(glyph, scale, scale, offsetX, baselineY, subdiv, edges);
    if (!RasterizeEdgesToAlpha(edges, hiW, hiHeight, outAlpha)) {
        return false;
    }
    outHiWidth = hiW;
    return true;
}

inline float FixedToFloat(FIXED f) noexcept {
    return static_cast<float>(f.value) + static_cast<float>(f.fract) / 65536.0f;
}

// High-res vector (GGO_NATIVE -> analytical rasterizer) with GGO_GRAY8_BITMAP fallback
// for non-PUA Google-Docs-rejected glyphs (e.g. ◊, ﬁ, ﬂ, ˇ ˘ ˙ ˚ ˛ ˝) up to 4096px!
bool RasterizeGdiGlyphHighResAlpha(
    uint32_t codePoint,
    uint32_t hiHeight,
    std::vector<uint8_t>& outAlpha,
    uint32_t& outHiWidth)
{
    outAlpha.clear();
    outHiWidth = 0;
    if (codePoint == 0 || codePoint > 0xFFFFu || hiHeight < 32u || hiHeight > 4096u) return false;

    HDC hdc = CreateCompatibleDC(nullptr);
    if (!hdc) return false;

    static constexpr const wchar_t* kFonts[] = { L"Segoe UI", L"Arial", L"Cambria", L"Times New Roman" };
    bool ok = false;

    // 1. Primary path: extract TrueType vector outlines via GGO_NATIVE at design height 1024 and rasterize analytically!
    //    Produces razor-sharp vector curves at 512px / 1024px / 2048px / 4096px with exact baseline preservation.
    constexpr int kDesignEm = 1024;
    for (const wchar_t* face : kFonts) {
        HFONT hFont = CreateFontW(
            -kDesignEm, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
            DEFAULT_PITCH | FF_DONTCARE, face);
        if (!hFont) continue;

        HGDIOBJ oldFont = SelectObject(hdc, hFont);
        TEXTMETRICW tm{};
        GetTextMetricsW(hdc, &tm);

        MAT2 mat{};
        mat.eM11.value = 1;
        mat.eM22.value = 1;
        GLYPHMETRICS gm{};
        const DWORD bytes = GetGlyphOutlineW(hdc, codePoint, GGO_NATIVE, &gm, 0, nullptr, &mat);
        if (bytes != GDI_ERROR && bytes >= sizeof(TTPOLYGONHEADER) && gm.gmBlackBoxX > 0 && gm.gmBlackBoxY > 0) {
            std::vector<uint8_t> raw(bytes, 0u);
            if (GetGlyphOutlineW(hdc, codePoint, GGO_NATIVE, &gm, bytes, raw.data(), &mat) != GDI_ERROR) {
                BuiltGlyph g{};
                size_t off = 0;
                while (off + sizeof(TTPOLYGONHEADER) <= bytes) {
                    const auto* hdr = reinterpret_cast<const TTPOLYGONHEADER*>(raw.data() + off);
                    if (hdr->cb < sizeof(TTPOLYGONHEADER) || off + hdr->cb > bytes) break;
                    if (hdr->dwType == TT_POLYGON_TYPE) {
                        std::vector<Pt> contour;
                        const Pt startPt{ FixedToFloat(hdr->pfxStart.x), FixedToFloat(hdr->pfxStart.y), true };
                        contour.push_back(startPt);

                        size_t cOff = off + sizeof(TTPOLYGONHEADER);
                        const size_t cEnd = off + hdr->cb;
                        while (cOff + sizeof(TTPOLYCURVE) <= cEnd) {
                            const auto* crv = reinterpret_cast<const TTPOLYCURVE*>(raw.data() + cOff);
                            const size_t recBytes = sizeof(WORD) * 2u + static_cast<size_t>(crv->cpfx) * sizeof(POINTFX);
                            if (crv->cpfx == 0 || cOff + recBytes > cEnd) break;
                            if (crv->wType == TT_PRIM_LINE) {
                                for (WORD k = 0; k < crv->cpfx; ++k) {
                                    contour.push_back(Pt{
                                        FixedToFloat(crv->apfx[k].x),
                                        FixedToFloat(crv->apfx[k].y), true
                                    });
                                }
                            } else if (crv->wType == TT_PRIM_QSPLINE) {
                                for (WORD k = 0; k < crv->cpfx; ++k) {
                                    const bool onC = (k + 1u == crv->cpfx);
                                    contour.push_back(Pt{
                                        FixedToFloat(crv->apfx[k].x),
                                        FixedToFloat(crv->apfx[k].y), onC
                                    });
                                }
                            }
                            cOff += recBytes;
                        }
                        if (contour.size() > 3u &&
                            std::fabs(contour.back().x - startPt.x) < 1e-3f &&
                            std::fabs(contour.back().y - startPt.y) < 1e-3f &&
                            contour.back().onCurve) {
                            contour.pop_back();
                        }
                        if (contour.size() >= 3u) {
                            g.contours.push_back(std::move(contour));
                        }
                    }
                    off += hdr->cb;
                }

                if (!g.contours.empty()) {
                    float minX = 1e9f, maxX = -1e9f;
                    for (const auto& c : g.contours) {
                        for (const auto& pt : c) {
                            minX = std::min(minX, pt.x);
                            maxX = std::max(maxX, pt.x);
                        }
                    }
                    const float emTotal = static_cast<float>(std::max<int>(1, tm.tmAscent + tm.tmDescent));
                    const float scale   = static_cast<float>(hiHeight) / emTotal;
                    const float glyphW  = std::max(1.0f, (maxX - minX) * scale);
                    const float padX    = std::max(static_cast<float>(hiHeight) * 0.08f, 8.0f);
                    const uint32_t hiW  = std::clamp<uint32_t>(
                        std::max<uint32_t>(hiHeight / 2u, static_cast<uint32_t>(std::ceil(glyphW + 2.0f * padX))),
                        32u, 4096u);
                    const float offsetX   = 0.5f * (static_cast<float>(hiW) - glyphW) - minX * scale;
                    const float baselineY = static_cast<float>(hiHeight) * (static_cast<float>(tm.tmAscent) / emTotal);

                    std::vector<PolyEdge2D> edges;
                    edges.reserve(1024u);
                    const int subdiv = std::clamp<int>(static_cast<int>(hiHeight / 48u), 16, 48);
                    FlattenBuiltGlyphToEdges(g, scale, scale, offsetX, baselineY, subdiv, edges);
                    if (RasterizeEdgesToAlpha(edges, hiW, hiHeight, outAlpha)) {
                        outHiWidth = hiW;
                        ok = true;
                    }
                }
            }
        }
        SelectObject(hdc, oldFont);
        DeleteObject(hFont);
        if (ok) break;
    }

    // 2. Fallback path: GGO_GRAY8_BITMAP if a font has no TrueType quadratic outlines
    if (!ok) {
        const uint32_t gdiH = std::min<uint32_t>(hiHeight, 512u);
        for (const wchar_t* face : kFonts) {
            HFONT hFont = CreateFontW(
                -static_cast<int>(gdiH), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                DEFAULT_PITCH | FF_DONTCARE, face);
            if (!hFont) continue;

            HGDIOBJ oldFont = SelectObject(hdc, hFont);
            TEXTMETRICW tm{};
            GetTextMetricsW(hdc, &tm);

            MAT2 mat{};
            mat.eM11.value = 1;
            mat.eM22.value = 1;
            GLYPHMETRICS gm{};
            const DWORD bytes = GetGlyphOutlineW(hdc, codePoint, GGO_GRAY8_BITMAP, &gm, 0, nullptr, &mat);
            if (bytes != GDI_ERROR && bytes > 0 && gm.gmBlackBoxX > 0 && gm.gmBlackBoxY > 0) {
                std::vector<uint8_t> raw(bytes, 0u);
                if (GetGlyphOutlineW(hdc, codePoint, GGO_GRAY8_BITMAP, &gm, bytes, raw.data(), &mat) != GDI_ERROR) {
                    const uint32_t stride = (gm.gmBlackBoxX + 3u) & ~3u;
                    const uint32_t padX   = std::max<uint32_t>(16u, gdiH / 12u);
                    const uint32_t hiW    = std::max<uint32_t>(gdiH / 2u, gm.gmBlackBoxX + padX * 2u);
                    outAlpha.assign(static_cast<size_t>(hiW) * static_cast<size_t>(gdiH), 0u);

                    const int emTotal  = std::max<int>(1, tm.tmAscent + tm.tmDescent);
                    const int baseline = static_cast<int>(std::lround(static_cast<double>(gdiH) * tm.tmAscent / emTotal));
                    const int dstTop   = baseline - gm.gmptGlyphOrigin.y;
                    const int dstLeft  = static_cast<int>((hiW - gm.gmBlackBoxX) / 2u);

                    for (uint32_t gy = 0; gy < gm.gmBlackBoxY; ++gy) {
                        const int dy = dstTop + static_cast<int>(gy);
                        if (dy < 0 || dy >= static_cast<int>(gdiH)) continue;
                        const uint8_t* srcRow = raw.data() + static_cast<size_t>(gy) * stride;
                        uint8_t* dstRow       = outAlpha.data() + static_cast<size_t>(dy) * hiW;
                        for (uint32_t gx = 0; gx < gm.gmBlackBoxX; ++gx) {
                            const int dx = dstLeft + static_cast<int>(gx);
                            if (dx < 0 || dx >= static_cast<int>(hiW)) continue;
                            const uint32_t g = std::min<uint32_t>(srcRow[gx], 64u);
                            dstRow[dx] = static_cast<uint8_t>((g * 255u + 32u) / 64u);
                        }
                    }
                    outHiWidth = hiW;
                    ok = true;
                }
            }
            SelectObject(hdc, oldFont);
            DeleteObject(hFont);
            if (ok) break;
        }
    }

    DeleteDC(hdc);
    return ok;
}

} // namespace

uint32_t NormalizeGoogleDocsPngSizePx(uint32_t sizePx) noexcept {
    if (sizePx == 0u) return kDefaultGoogleDocsPngSizePx;
    if (sizePx <= kMinGoogleDocsPngSizePx) return kMinGoogleDocsPngSizePx;
    if (sizePx >= kMaxGoogleDocsPngSizePx) return kMaxGoogleDocsPngSizePx;
    static constexpr uint32_t kPow2Sizes[] = { 32u, 64u, 128u, 256u, 512u, 1024u, 2048u, 4096u };
    uint32_t best = kDefaultGoogleDocsPngSizePx;
    uint32_t bestDiff = 0xFFFFFFFFu;
    for (uint32_t cand : kPow2Sizes) {
        const uint32_t diff = (sizePx >= cand) ? (sizePx - cand) : (cand - sizePx);
        if (diff < bestDiff) {
            bestDiff = diff;
            best = cand;
        }
    }
    return best;
}

uint32_t ComputeAdaptiveGlyphInkRgbForBackground(uint32_t bgRgb) noexcept {
    const double r = static_cast<double>((bgRgb >> 16) & 0xFFu);
    const double g = static_cast<double>((bgRgb >> 8)  & 0xFFu);
    const double b = static_cast<double>(bgRgb & 0xFFu);
    // ITU-R BT.709 perceptual luminance (0..255)
    const double lum = 0.2126 * r + 0.7152 * g + 0.0722 * b;
    if (lum < 128.0) {
        return (lum < 28.0) ? 0xFFFFFFu : 0xF1F3F4u;
    }
    return 0x1F1F1Fu;
}

uint32_t ComputePngPixelsPerMeterForFontPt(uint32_t pngHeightPx, double displayHeightPt) noexcept {
    if (pngHeightPx == 0u || !(displayHeightPt > 0.0)) return 0u;
    const double clampedPt = std::clamp(displayHeightPt, 4.0, 400.0);
    const double inches    = clampedPt / 72.0;
    const double dpi       = static_cast<double>(pngHeightPx) / inches;
    const double ppm       = dpi * 39.37007874015748; // 1 m / 0.0254 m/in
    const double clamped   = std::clamp(ppm, 1.0, 2147483647.0);
    return static_cast<uint32_t>(std::lround(clamped));
}

bool ExtractToolbarSwatchColorFromPatch(
    const uint32_t* pixelsRgb,
    int width,
    int height,
    uint32_t& outTextRgb,
    bool isIndicatorChild) noexcept
{
    if (!pixelsRgb || width < 10 || height < 10) return false;

    // 1. Estimate toolbar background color robustly via quantized mode of top corners & upper side margins
    //    (free of both the centered 'A' glyph and the bottom border-bottom swatch bar).
    struct BgBin { uint16_t key; uint32_t count; uint32_t sumR, sumG, sumB; };
    std::vector<BgBin> bgBins;
    bgBins.reserve(16u);
    auto addBgSample = [&](int x, int y) {
        if (x < 0 || x >= width || y < 0 || y >= height) return;
        const uint32_t px = pixelsRgb[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)];
        const uint32_t r  = (px >> 16) & 0xFFu;
        const uint32_t g  = (px >> 8)  & 0xFFu;
        const uint32_t b  = px & 0xFFu;
        const uint16_t k  = static_cast<uint16_t>(((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3));
        for (auto& bin : bgBins) {
            if (bin.key == k) {
                ++bin.count;
                bin.sumR += r;
                bin.sumG += g;
                bin.sumB += b;
                return;
            }
        }
        bgBins.push_back(BgBin{ k, 1u, r, g, b });
    };
    for (int y = 0; y < std::min(2, height); ++y) {
        for (int x = 0; x < std::min(3, width); ++x) {
            addBgSample(x, y);
            addBgSample(width - 1 - x, y);
        }
    }
    const int sideY0 = std::clamp(height * 18 / 100, 0, height - 1);
    const int sideY1 = std::clamp(height * 58 / 100, sideY0, height - 1);
    for (int y = sideY0; y <= sideY1; ++y) {
        addBgSample(0, y);
        addBgSample(1, y);
        addBgSample(width - 1, y);
        addBgSample(width - 2, y);
    }
    if (bgBins.empty()) return false;
    const auto bestBg = std::max_element(bgBins.begin(), bgBins.end(),
        [](const BgBin& a, const BgBin& b) { return a.count < b.count; });
    if (bestBg == bgBins.end() || bestBg->count == 0u) return false;
    const int bgR = static_cast<int>(bestBg->sumR / bestBg->count);
    const int bgG = static_cast<int>(bestBg->sumG / bestBg->count);
    const int bgB = static_cast<int>(bestBg->sumB / bestBg->count);

    auto rgbDistSq = [](int r0, int g0, int b0, int r1, int g1, int b1) noexcept -> int {
        const int dr = r0 - r1;
        const int dg = g0 - g1;
        const int db = b0 - b1;
        return dr * dr + dg * dg + db * db;
    };

    // 2. Mandatory 'A' icon presence check in upper half: rejects misaligned DPI captures, blank #F8FAFD
    //    canvas margins, or occluded/all-black patches before ever accepting a swatch color!
    {
        const int iy0 = std::clamp(static_cast<int>(std::lround(height * 0.14)), 1, height - 2);
        const int iy1 = std::clamp(static_cast<int>(std::lround(height * (isIndicatorChild ? 0.72 : 0.66))), iy0, height - 2);
        const int ix0 = std::clamp(static_cast<int>(std::lround(width * 0.18)), 1, width - 2);
        const int ix1 = std::clamp(static_cast<int>(std::lround(width * 0.82)), ix0, width - 2);
        int inkPx = 0;
        constexpr int kIconInkDistSq = 28 * 28;
        for (int y = iy0; y <= iy1; ++y) {
            const uint32_t* rowPtr = pixelsRgb + static_cast<size_t>(y) * static_cast<size_t>(width);
            for (int x = ix0; x <= ix1; ++x) {
                const uint32_t px = rowPtr[x];
                const int r = static_cast<int>((px >> 16) & 0xFFu);
                const int g = static_cast<int>((px >> 8)  & 0xFFu);
                const int b = static_cast<int>(px & 0xFFu);
                if (rgbDistSq(r, g, b, bgR, bgG, bgB) >= kIconInkDistSq) {
                    ++inkPx;
                }
            }
        }
        const int minRequiredInk = std::max(4, (width * height) / 220);
        if (inkPx < minRequiredInk) {
            return false;
        }
    }

    // 3. Scan bottom horizontal indicator-bar region:
    //    - `.goog-color-menu-button-indicator` (isIndicatorChild=true): CSS `border-bottom: 4px solid <color>`
    //      occupies the very bottom ~16% of the box (y in [76%..100%], x in [14%..86%]).
    //    - Outer `#textColorButton` (isIndicatorChild=false): bar sits at y in [66%..90%], x in [24%..74%],
    //      strictly above outer toolbar pill edges so `#F8FAFD` margin bleed at y=92%..100% is excluded!
    const int yStart = std::clamp(static_cast<int>(std::lround(height * (isIndicatorChild ? 0.76 : 0.66))), 1, height - 2);
    const int yEnd   = isIndicatorChild
        ? (height - 1)
        : std::clamp(static_cast<int>(std::lround(height * 0.90)), yStart, height - 1);
    const int xStart = std::clamp(static_cast<int>(std::lround(width * (isIndicatorChild ? 0.14 : 0.24))), 1, width - 2);
    const int xEnd   = std::clamp(static_cast<int>(std::lround(width * (isIndicatorChild ? 0.86 : 0.74))), xStart, width - 2);
    const int spanW  = xEnd - xStart + 1;
    if (spanW < 3) return false;

    struct RowStats {
        int y        = 0;
        int r        = 0;
        int g        = 0;
        int b        = 0;
        int spread   = 0;
        int distBgSq = 0;
    };
    std::vector<RowStats> rows;
    rows.reserve(static_cast<size_t>(yEnd - yStart + 1));

    for (int y = yStart; y <= yEnd; ++y) {
        int sumR = 0, sumG = 0, sumB = 0;
        const uint32_t* rowPtr = pixelsRgb + static_cast<size_t>(y) * static_cast<size_t>(width);
        for (int x = xStart; x <= xEnd; ++x) {
            const uint32_t px = rowPtr[x];
            sumR += static_cast<int>((px >> 16) & 0xFFu);
            sumG += static_cast<int>((px >> 8)  & 0xFFu);
            sumB += static_cast<int>(px & 0xFFu);
        }
        const int mr = sumR / spanW;
        const int mg = sumG / spanW;
        const int mb = sumB / spanW;
        int maxDev = 0;
        for (int x = xStart; x <= xEnd; ++x) {
            const uint32_t px = rowPtr[x];
            const int r = static_cast<int>((px >> 16) & 0xFFu);
            const int g = static_cast<int>((px >> 8)  & 0xFFu);
            const int b = static_cast<int>(px & 0xFFu);
            maxDev = std::max(maxDev, std::abs(r - mr));
            maxDev = std::max(maxDev, std::abs(g - mg));
            maxDev = std::max(maxDev, std::abs(b - mb));
        }
        rows.push_back(RowStats{ y, mr, mg, mb, maxDev, rgbDistSq(mr, mg, mb, bgR, bgG, bgB) });
    }

    // 4. Group contiguous horizontally-uniform non-background rows into candidate swatch bands.
    struct Band {
        size_t startIdx = 0;
        size_t endIdx   = 0; // inclusive
    };
    std::vector<Band> bands;
    constexpr int kMaxRowSpread   = 22;
    constexpr int kMinBgDistSq    = 12 * 12; // catches even #FFFFFF bar on #F0F4F9/#EDF2FA toolbar (dist ~19-23)!
    constexpr int kMaxStepDistSq  = 28 * 28;

    size_t i = 0;
    while (i < rows.size()) {
        if (rows[i].spread <= kMaxRowSpread && rows[i].distBgSq >= kMinBgDistSq) {
            size_t j = i;
            while (j + 1u < rows.size() &&
                   rows[j + 1u].spread <= kMaxRowSpread &&
                   rows[j + 1u].distBgSq >= kMinBgDistSq &&
                   rgbDistSq(rows[j].r, rows[j].g, rows[j].b,
                             rows[j + 1u].r, rows[j + 1u].g, rows[j + 1u].b) <= kMaxStepDistSq) {
                ++j;
            }
            bands.push_back(Band{ i, j });
            i = j + 1u;
        } else {
            ++i;
        }
    }

    // 5. Special case: boxed-white (or toolbar-matching) swatch framed by 1-2px top & bottom borders!
    if (bands.size() >= 2u) {
        const Band& topB = bands[bands.size() - 2u];
        const Band& botB = bands[bands.size() - 1u];
        const size_t topThick = topB.endIdx - topB.startIdx + 1u;
        const size_t botThick = botB.endIdx - botB.startIdx + 1u;
        const size_t gapRows  = (botB.startIdx > topB.endIdx + 1u) ? (botB.startIdx - topB.endIdx - 1u) : 0u;
        const size_t maxGap   = std::max<size_t>(8u, static_cast<size_t>(height / 4));
        if (topThick <= 3u && botThick <= 3u && gapRows >= 1u && gapRows <= maxGap) {
            const RowStats& rt = rows[topB.startIdx];
            const RowStats& rb = rows[botB.startIdx];
            if (rgbDistSq(rt.r, rt.g, rt.b, rb.r, rb.g, rb.b) <= 30 * 30) {
                bool interiorUniform = true;
                for (size_t k = topB.endIdx + 1u; k < botB.startIdx; ++k) {
                    if (rows[k].spread > 14 || rows[k].distBgSq >= kMinBgDistSq) {
                        interiorUniform = false;
                        break;
                    }
                }
                if (interiorUniform) {
                    const size_t mid = (topB.endIdx + 1u + botB.startIdx - 1u) / 2u;
                    outTextRgb = (static_cast<uint32_t>(rows[mid].r) << 16) |
                                 (static_cast<uint32_t>(rows[mid].g) << 8)  |
                                  static_cast<uint32_t>(rows[mid].b);
                    return true;
                }
            }
        }
    }

    if (bands.empty()) {
        return false;
    }

    // 6. Pick the winning swatch band:
    //    - Multi-row solid bars (>= 2px) always outrank 1px antialiased border/outline artifacts.
    //    - Among multi-row bars, high-contrast ink (distBg >= 32: black/red/blue/green/gray/dark-mode white)
    //      outranks weak subtle background tints (distBg = 12..31) so edge bleed never overrides real ink!
    //    - Ties break by thickness then lower y (closer to CSS border-bottom).
    constexpr int kStrongContrastDistSq = 32 * 32;
    auto bandScore = [&](const Band& b) noexcept -> int64_t {
        const size_t len = b.endIdx - b.startIdx + 1u;
        const size_t mid = (b.startIdx + b.endIdx) / 2u;
        const bool multiRow = (len >= 2u);
        const bool strong   = (rows[mid].distBgSq >= kStrongContrastDistSq);
        return (multiRow ? 10000000LL : 0LL) +
               (strong   ? 1000000LL  : 0LL) +
               static_cast<int64_t>(len) * 100LL +
               static_cast<int64_t>(mid);
    };

    size_t bestIdx = 0;
    int64_t bestScore = bandScore(bands[0]);
    for (size_t b = 1u; b < bands.size(); ++b) {
        const int64_t sc = bandScore(bands[b]);
        if (sc >= bestScore) {
            bestScore = sc;
            bestIdx   = b;
        }
    }

    const Band& chosen = bands[bestIdx];
    const size_t midRowIdx = (chosen.startIdx + chosen.endIdx) / 2u;
    const RowStats& mid = rows[midRowIdx];
    outTextRgb = (static_cast<uint32_t>(mid.r) << 16) |
                 (static_cast<uint32_t>(mid.g) << 8)  |
                  static_cast<uint32_t>(mid.b);
    return true;
}

bool ExtractForegroundTextColorFromPatch(
    const uint32_t* pixelsRgb,
    int width,
    int height,
    uint32_t bgRgb,
    int excludeCaretCenterX,
    int excludeCaretHalfW,
    uint32_t& outTextRgb) noexcept
{
    if (!pixelsRgb || width < 4 || height < 4) return false;

    const int bgR = static_cast<int>((bgRgb >> 16) & 0xFFu);
    const int bgG = static_cast<int>((bgRgb >> 8)  & 0xFFu);
    const int bgB = static_cast<int>(bgRgb & 0xFFu);

    struct FgSample {
        int distSq;
        uint8_t r, g, b;
    };
    std::vector<FgSample> samples;
    samples.reserve(static_cast<size_t>(width) * static_cast<size_t>(height) / 4u);

    constexpr int kMinDistSq = 36 * 36;
    for (int y = 0; y < height; ++y) {
        const uint32_t* row = pixelsRgb + static_cast<size_t>(y) * static_cast<size_t>(width);
        for (int x = 0; x < width; ++x) {
            if (excludeCaretHalfW >= 0 && std::abs(x - excludeCaretCenterX) <= excludeCaretHalfW) {
                continue;
            }
            const uint32_t px = row[x];
            const int r = static_cast<int>((px >> 16) & 0xFFu);
            const int g = static_cast<int>((px >> 8)  & 0xFFu);
            const int b = static_cast<int>(px & 0xFFu);
            const int dr = r - bgR;
            const int dg = g - bgG;
            const int db = b - bgB;
            const int d2 = dr * dr + dg * dg + db * db;
            if (d2 >= kMinDistSq) {
                samples.push_back(FgSample{ d2, static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b) });
            }
        }
    }

    if (samples.size() < 6u) return false;

    // Sort descending by contrast from bgRgb; keep top 25% (pure stroke centers, eliminating AA halo pixels).
    std::sort(samples.begin(), samples.end(), [](const FgSample& a, const FgSample& b) {
        return a.distSq > b.distSq;
    });
    const size_t keepCount = std::clamp<size_t>(samples.size() / 4u, 4u, samples.size());

    struct ColorBin { uint16_t key; uint32_t count; uint32_t sumR, sumG, sumB; };
    std::vector<ColorBin> bins;
    bins.reserve(16u);
    for (size_t i = 0; i < keepCount; ++i) {
        const auto& s = samples[i];
        const uint16_t k = static_cast<uint16_t>(((s.r >> 3) << 10) | ((s.g >> 3) << 5) | (s.b >> 3));
        bool found = false;
        for (auto& bin : bins) {
            if (bin.key == k) {
                ++bin.count;
                bin.sumR += s.r;
                bin.sumG += s.g;
                bin.sumB += s.b;
                found = true;
                break;
            }
        }
        if (!found) {
            bins.push_back(ColorBin{ k, 1u, s.r, s.g, s.b });
        }
    }
    if (bins.empty()) return false;

    const auto best = std::max_element(bins.begin(), bins.end(),
        [](const ColorBin& a, const ColorBin& b) { return a.count < b.count; });
    if (best == bins.end() || best->count == 0u) return false;

    const uint32_t avgR = best->sumR / best->count;
    const uint32_t avgG = best->sumG / best->count;
    const uint32_t avgB = best->sumB / best->count;
    outTextRgb = (avgR << 16) | (avgG << 8) | avgB;
    return true;
}

static bool ParseFirstPositiveNumber(std::wstring_view text, double& outVal) noexcept {
    outVal = 0.0;
    size_t i = 0;
    while (i < text.size() && !(text[i] >= L'0' && text[i] <= L'9')) {
        ++i;
    }
    if (i >= text.size()) return false;

    double val = 0.0;
    bool hasDigits = false;
    while (i < text.size() && text[i] >= L'0' && text[i] <= L'9') {
        val = val * 10.0 + static_cast<double>(text[i] - L'0');
        hasDigits = true;
        ++i;
    }
    if (i < text.size() && (text[i] == L'.' || text[i] == L',')) {
        ++i;
        double frac = 0.1;
        while (i < text.size() && text[i] >= L'0' && text[i] <= L'9') {
            val += static_cast<double>(text[i] - L'0') * frac;
            frac *= 0.1;
            ++i;
        }
    }
    if (!hasDigits || !(val > 0.0)) return false;
    outVal = val;
    return true;
}

static bool ContainsCI(std::wstring_view hay, std::wstring_view needle) noexcept {
    if (needle.empty() || hay.size() < needle.size()) return false;
    auto it = std::search(
        hay.begin(), hay.end(),
        needle.begin(), needle.end(),
        [](wchar_t a, wchar_t b) { return towlower(a) == towlower(b); });
    return it != hay.end();
}

static bool ContainsAnyCI(std::wstring_view hay, std::initializer_list<std::wstring_view> needles) noexcept {
    for (auto n : needles) {
        if (ContainsCI(hay, n)) return true;
    }
    return false;
}

double ParseGoogleDocsFontSizePt(std::wstring_view text) noexcept {
    double v = 0.0;
    if (!ParseFirstPositiveNumber(text, v)) return 0.0;
    if (v < 4.0 || v > 400.0) return 0.0;
    return v;
}

double ParseGoogleDocsZoomScale(std::wstring_view text) noexcept {
    double v = 0.0;
    if (!ParseFirstPositiveNumber(text, v)) return 0.0;
    if (v < 25.0 || v > 400.0) return 0.0;
    return v / 100.0;
}

bool IsGoogleDocsFontSizeControlName(std::wstring_view name) noexcept {
    if (name.empty()) return false;
    // Exclude the "-" / "+" stepper buttons adjacent to the Font Size input!
    if (ContainsAnyCI(name, {
            L"줄이", L"늘리", L"감소", L"증가",
            L"decrease", L"increase", L"smaller", L"larger",
            L"縮小", L"拡大", L"减小", L"增大", L"減小", L"放大",
            L"verklein", L"vergröß", L"réduire", L"augment", L"reducir", L"aumentar" })) {
        return false;
    }
    return ContainsAnyCI(name, {
        L"글꼴 크기", L"font size", L"フォント サイズ", L"フォントサイズ",
        L"字号", L"字体大小", L"字型大小", L"schriftgrad",
        L"taille de police", L"tamaño de fuente" });
}

bool IsGoogleDocsTextColorButtonName(std::wstring_view name) noexcept {
    if (name.empty()) return false;
    return ContainsAnyCI(name, {
        L"텍스트 색상", L"글자 색", L"text color", L"text colour",
        L"テキストの色", L"文本颜色", L"文字顏色",
        L"textfarbe", L"couleur du texte", L"color de texto" });
}

bool IsGoogleDocsZoomControlName(std::wstring_view name) noexcept {
    if (name.empty()) return false;
    return ContainsAnyCI(name, {
        L"확대/축소", L"zoom", L"ズーム", L"缩放", L"縮放" });
}

bool IsGoogleDocsImageSelectedToolbarButtonName(std::wstring_view name) noexcept {
    if (name.empty()) return false;
    if (IsGoogleDocsImageOptionsButtonName(name)) return true;
    return ContainsAnyCI(name, {
        L"이미지 자르기", L"자르기", L"이미지 바꾸기", L"이미지 재설정",
        L"crop image", L"replace image", L"reset image",
        L"画像の切り抜き", L"画像を置換", L"裁剪图片", L"替换图片",
        L"裁剪圖片", L"取代圖片", L"bild zuschneiden", L"rogner l'image", L"recortar imagen" });
}

bool IsGoogleDocsImageOptionsButtonName(std::wstring_view name) noexcept {
    if (name.empty()) return false;
    return ContainsAnyCI(name, {
        L"이미지 옵션", L"image options", L"画像オプション",
        L"图片选项", L"圖片選項", L"bildoptionen",
        L"options d'image", L"opciones de imagen" });
}

bool IsGoogleDocsSizeAndRotationHeaderName(std::wstring_view name) noexcept {
    if (name.empty()) return false;
    return ContainsAnyCI(name, {
        L"크기 및 회전", L"size & rotation", L"size and rotation",
        L"サイズと回転", L"大小和旋转", L"大小與旋轉",
        L"größe und drehung", L"taille et rotation", L"tamaño y rotación" });
}

bool IsGoogleDocsImageHeightInputName(std::wstring_view name) noexcept {
    if (name.empty()) return false;
    // Reject scale/percentage/crop/angle/margin/position inputs in the same sidebar!
    if (ContainsAnyCI(name, {
            L"배율", L"scale", L"%", L"倍率", L"缩放", L"縮放", L"比例",
            L"skalier", L"échelle", L"escala",
            L"자르기", L"crop", L"회전", L"rotat", L"각도", L"angle",
            L"여백", L"margin", L"위치", L"position", L"행", L"row", L"표", L"table" })) {
        return false;
    }
    return ContainsAnyCI(name, {
        L"높이", L"height", L"高さ", L"高度", L"höhe", L"hauteur", L"alto", L"altura" });
}

bool IsGoogleDocsLockAspectRatioName(std::wstring_view name) noexcept {
    if (name.empty()) return false;
    return ContainsAnyCI(name, {
        L"가로세로 비율 잠금", L"비율 잠금", L"lock aspect ratio",
        L"縦横比を固定", L"锁定宽高比", L"鎖定長寬比",
        L"seitenverhältnis sperren", L"verrouiller les proportions", L"bloquear relación de aspecto" });
}

bool IsGoogleDocsSidebarCloseButtonName(std::wstring_view name) noexcept {
    if (name.empty()) return false;
    return ContainsAnyCI(name, {
        L"닫기", L"close", L"閉じる", L"关闭", L"關閉",
        L"schließen", L"fermer", L"cerrar" });
}

GoogleDocsSizeUnit DetectGoogleDocsImageHeightUnit(
    std::wstring_view hintText,
    double existingHeightVal,
    uint32_t pngWidthPx,
    uint32_t pngHeightPx) noexcept
{
    // 1. Explicit unit string check in input label / help text / adjacent unit text
    if (ContainsAnyCI(hintText, { L"센티미터", L"centimeter", L"centimetre", L"cm" })) {
        return GoogleDocsSizeUnit::Centimeters;
    }
    if (ContainsAnyCI(hintText, { L"인치", L"inch", L"\"", L"(in)" })) {
        return GoogleDocsSizeUnit::Inches;
    }
    // Token-bounded standalone "in" (e.g. "in", "6.50 in", "Height in") without false-matching "line"/"within"
    for (size_t pos = 0; pos + 1u < hintText.size(); ++pos) {
        if (towlower(hintText[pos]) == L'i' && towlower(hintText[pos + 1u]) == L'n') {
            const bool leftOk  = (pos == 0u) || !iswalpha(hintText[pos - 1u]);
            const bool rightOk = (pos + 2u >= hintText.size()) || !iswalpha(hintText[pos + 2u]);
            if (leftOk && rightOk) {
                return GoogleDocsSizeUnit::Inches;
            }
        }
    }

    // 2. Mathematical 2.54x cross-check against our freshly pasted PNG's initial Google Docs height
    if (existingHeightVal > 0.0) {
        if (pngWidthPx > 0u && pngHeightPx > 0u) {
            const double aspect = static_cast<double>(pngHeightPx) / static_cast<double>(pngWidthPx);
            // Google Docs inserts raw PNG at 96 DPI capped to ~6.5 in (page printable width)
            const double expIn = std::min(static_cast<double>(pngHeightPx) / 96.0, 6.5 * aspect);
            const double expCm = expIn * 2.54;
            if (expIn > 0.05) {
                const double relErrIn = std::fabs(existingHeightVal - expIn) / expIn;
                const double relErrCm = std::fabs(existingHeightVal - expCm) / expCm;
                return (relErrCm < relErrIn) ? GoogleDocsSizeUnit::Centimeters : GoogleDocsSizeUnit::Inches;
            }
        }
        // Generic fallback for full-width high-res pastes (~16.5 cm vs ~6.5 in)
        return (existingHeightVal > 9.5) ? GoogleDocsSizeUnit::Centimeters : GoogleDocsSizeUnit::Inches;
    }
    return GoogleDocsSizeUnit::Centimeters;
}

std::wstring FormatGoogleDocsTargetHeightValue(
    double fontSizePt,
    GoogleDocsSizeUnit unit,
    bool useCommaDecimal)
{
    const double pt = std::clamp(fontSizePt, 4.0, 400.0);
    const double val = (unit == GoogleDocsSizeUnit::Inches)
        ? std::max(0.04, pt / 72.0)
        : std::max(0.10, (pt / 72.0) * 2.54);
    wchar_t buf[32]{};
    swprintf_s(buf, L"%.2f", val);
    std::wstring s(buf);
    if (useCommaDecimal) {
        std::replace(s.begin(), s.end(), L'.', L',');
    }
    return s;
}

bool IsGoogleDocsPngFallbackCodepoint(uint32_t codePoint) noexcept {
    // 1. Apple Logo (U+F8FF) & any Saeot PUA symbol (always rejected / rendered as tofu in Google Docs)
    if (IsSaeotSymbolCodepoint(codePoint)) {
        return true;
    }
    // 2. Other macOS Option special characters commonly stripped or corrupted by Google Docs canvas fonts:
    //    - Lozenge (◊), Alphabetic Presentation Ligatures (ﬁ, ﬂ),
    //    - Standalone spacing diacritics (ˇ, ˘, ˙, ˚, ˛, ˝)
    switch (codePoint) {
        case 0x25CAu: // ◊ Lozenge
        case 0xFB01u: // ﬁ Latin Small Ligature fi
        case 0xFB02u: // ﬂ Latin Small Ligature fl
        case 0x02C7u: // ˇ Caron
        case 0x02D8u: // ˘ Breve
        case 0x02D9u: // ˙ Dot Above
        case 0x02DAu: // ˚ Ring Above
        case 0x02DBu: // ˛ Ogonek
        case 0x02DDu: // ˝ Double Acute Accent
            return true;
        default:
            return false;
    }
}

bool RenderMacSpecialCharToTransparentPng(
    uint32_t codePoint,
    uint32_t targetHeightPx,
    uint32_t inkRgb,
    std::vector<uint8_t>& outPngBytes,
    uint32_t* outWidthPx,
    uint32_t* outHeightPx,
    double displayHeightPt)
{
    outPngBytes.clear();
    if (outWidthPx)  *outWidthPx  = 0;
    if (outHeightPx) *outHeightPx = 0;

    const uint32_t dstH = std::clamp<uint32_t>(
        targetHeightPx ? targetHeightPx : kDefaultGoogleDocsPngSizePx, 10u, kMaxGoogleDocsPngSizePx);
    // At >= 128px (128..4096px), rasterize directly at full target resolution with 4x supersampled analytical coverage!
    // Below 128px (e.g. 16..64px), rasterize at 256px and area-box downsample for crisp small-size legibility.
    const uint32_t hiHeight = (dstH >= 128u) ? dstH : 256u;

    std::vector<uint8_t> hiAlpha;
    uint32_t hiW = 0;
    bool rasterOk = false;

    const SaeotSymbolCategory symCat = ClassifySaeotSymbol(codePoint);
    if (symCat == SaeotSymbolCategory::AppleLogo) {
        rasterOk = RasterizeBuiltGlyphHighResAlpha(BuildAppleLogoGlyph(), hiHeight, hiAlpha, hiW);
    } else if (symCat == SaeotSymbolCategory::LinuxPenguin) {
        rasterOk = RasterizeBuiltGlyphHighResAlpha(BuildLinuxTuxGlyph(), hiHeight, hiAlpha, hiW);
    } else if (symCat == SaeotSymbolCategory::AppleKeyboard) {
        rasterOk = RasterizeBuiltGlyphHighResAlpha(BuildAppleKeyboardGlyph(codePoint), hiHeight, hiAlpha, hiW);
    } else if (symCat == SaeotSymbolCategory::NintendoButton) {
        rasterOk = RasterizeBuiltGlyphHighResAlpha(BuildNintendoGlyph(codePoint), hiHeight, hiAlpha, hiW);
    } else {
        rasterOk = RasterizeGdiGlyphHighResAlpha(codePoint, hiHeight, hiAlpha, hiW);
    }
    if (!rasterOk || hiW == 0 || hiAlpha.empty()) {
        return false;
    }

    const uint32_t actualHiH = static_cast<uint32_t>(hiAlpha.size() / hiW);
    if (actualHiH == 0) return false;

    uint32_t dstW = 0;
    const uint8_t* alphaPtr = nullptr;
    std::vector<uint8_t> dstAlpha;

    if (actualHiH == dstH) {
        // Direct 1:1 full-resolution analytical vector alpha buffer (zero extra copy & zero downsampling blur!)
        dstW     = hiW;
        alphaPtr = hiAlpha.data();
    } else {
        // Area-box resample (e.g. 256px -> 16/32/64px, or fallback GDI bitmap -> dstH)
        dstW = std::clamp<uint32_t>(
            static_cast<uint32_t>(std::lround(static_cast<double>(hiW) * dstH / actualHiH)),
            8u, kMaxGoogleDocsPngSizePx);
        dstAlpha.assign(static_cast<size_t>(dstW) * static_cast<size_t>(dstH), 0u);
        const double scaleX = static_cast<double>(hiW) / static_cast<double>(dstW);
        const double scaleY = static_cast<double>(actualHiH) / static_cast<double>(dstH);
        const bool applySmallContrast = (dstH <= 24u);

        for (uint32_t dy = 0; dy < dstH; ++dy) {
            const double sy0 = static_cast<double>(dy) * scaleY;
            const double sy1 = static_cast<double>(dy + 1u) * scaleY;
            const uint32_t iy0 = static_cast<uint32_t>(std::floor(sy0));
            const uint32_t iy1 = std::min<uint32_t>(actualHiH - 1u, static_cast<uint32_t>(std::ceil(sy1)) - 1u);

            for (uint32_t dx = 0; dx < dstW; ++dx) {
                const double sx0 = static_cast<double>(dx) * scaleX;
                const double sx1 = static_cast<double>(dx + 1u) * scaleX;
                const uint32_t ix0 = static_cast<uint32_t>(std::floor(sx0));
                const uint32_t ix1 = std::min<uint32_t>(hiW - 1u, static_cast<uint32_t>(std::ceil(sx1)) - 1u);

                double sumA = 0.0;
                double sumW = 0.0;
                for (uint32_t sy = iy0; sy <= iy1; ++sy) {
                    const double wy = std::min(sy1, static_cast<double>(sy + 1u)) - std::max(sy0, static_cast<double>(sy));
                    if (wy <= 0.0) continue;
                    const uint8_t* srcRow = hiAlpha.data() + static_cast<size_t>(sy) * hiW;
                    for (uint32_t sx = ix0; sx <= ix1; ++sx) {
                        const double wx = std::min(sx1, static_cast<double>(sx + 1u)) - std::max(sx0, static_cast<double>(sx));
                        if (wx <= 0.0) continue;
                        const double w = wx * wy;
                        sumA += (static_cast<double>(srcRow[sx]) / 255.0) * w;
                        sumW += w;
                    }
                }

                double cov = (sumW > 0.0) ? std::clamp(sumA / sumW, 0.0, 1.0) : 0.0;
                if (applySmallContrast && cov > 0.0 && cov < 1.0) {
                    cov = std::pow(cov, 0.88);
                }
                dstAlpha[static_cast<size_t>(dy) * dstW + dx] = static_cast<uint8_t>(std::lround(cov * 255.0));
            }
        }
        alphaPtr = dstAlpha.data();
    }

    const uint32_t ppm = ComputePngPixelsPerMeterForFontPt(dstH, displayHeightPt);
    if (!EncodeAlphaToIndexedPng(alphaPtr, dstW, dstH, inkRgb, ppm, outPngBytes)) {
        return false;
    }
    if (outWidthPx)  *outWidthPx  = dstW;
    if (outHeightPx) *outHeightPx = dstH;
    return true;
}

} // namespace saeot
