#include "saeot_symbols_font.h"
#include "saeot_config.h"
#include "saeot_safety.h"

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>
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
    GlyphBuilder gb(820);

    // Top tilted leaf (clockwise smooth quadratic teardrop)
    {
        PathBuilder leaf;
        leaf.MoveTo(408.0f, 586.0f);
        leaf.CubicTo(400.0f, 672.0f, 462.0f, 756.0f, 550.0f, 774.0f);
        leaf.CubicTo(558.0f, 686.0f, 496.0f, 600.0f, 408.0f, 586.0f);
        gb.AddContour(leaf.Finish(), false);
    }

    // Apple body with iconic top cleft, bottom cleft, and crisp right circular bite
    {
        PathBuilder body;
        body.MoveTo(410.0f, 540.0f);
        // Top-right shoulder rising from cleft to right crown
        body.CubicTo(466.0f, 540.0f, 506.0f, 578.0f, 562.0f, 576.0f);
        // Right crown descending to upper bite cusp
        body.CubicTo(626.0f, 574.0f, 672.0f, 536.0f, 696.0f, 492.0f);
        // Iconic right-side circular bite carving deeply inward
        body.CubicTo(624.0f, 462.0f, 584.0f, 412.0f, 584.0f, 348.0f);
        body.CubicTo(584.0f, 282.0f, 626.0f, 232.0f, 706.0f, 206.0f);
        // Lower-right cheek sweeping cleanly down to bottom-right lobe
        body.CubicTo(680.0f, 118.0f, 628.0f, 20.0f, 554.0f, 18.0f);
        // Bottom cleft arching softly up then down to bottom-left lobe
        body.CubicTo(498.0f, 16.0f, 468.0f, 54.0f, 412.0f, 54.0f);
        body.CubicTo(356.0f, 54.0f, 326.0f, 16.0f, 268.0f, 18.0f);
        // Lower-left cheek curving up to widest left point
        body.CubicTo(166.0f, 22.0f, 98.0f, 194.0f, 96.0f, 356.0f);
        // Upper-left cheek rising to left crown
        body.CubicTo(94.0f, 488.0f, 158.0f, 578.0f, 264.0f, 576.0f);
        // Left crown descending back to top center cleft
        body.CubicTo(318.0f, 576.0f, 358.0f, 540.0f, 410.0f, 540.0f);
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
static void WriteU32At(std::vector<uint8_t>& b, size_t off, uint32_t v) {
    b[off + 0] = static_cast<uint8_t>((v >> 24) & 0xFF);
    b[off + 1] = static_cast<uint8_t>((v >> 16) & 0xFF);
    b[off + 2] = static_cast<uint8_t>((v >> 8) & 0xFF);
    b[off + 3] = static_cast<uint8_t>(v & 0xFF);
}
static uint32_t CalcTableChecksum(const std::vector<uint8_t>& data) {
    uint32_t sum = 0;
    const size_t n = data.size();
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
        if (kv.first > 0xFFFFu) continue;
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
        { 0,  L"Copyright (c) saeot Contributors. Original vector outlines." },
        { 1,  L"Saeot Symbols" },
        { 2,  L"Regular" },
        { 3,  L"SaeotSymbols-Regular-1.62" },
        { 4,  L"Saeot Symbols" },
        { 5,  L"Version 1.62" },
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
            bool hasExact = false;
            std::vector<std::wstring> updated;
            updated.reserve(lines.size() + 1);
            for (const auto& line : lines) {
                if (ContainsCaseInsensitiveW(line, kSaeotSymbolsFileName)) {
                    if (_wcsicmp(line.c_str(), desiredEntry.c_str()) == 0 && !hasExact) {
                        updated.push_back(line);
                        hasExact = true;
                    } else {
                        changed = true; // deduplicate or refresh moved path
                    }
                } else {
                    updated.push_back(line);
                }
            }
            if (!hasExact) {
                updated.push_back(desiredEntry);
                changed = true;
            }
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
    // 1. Apple Logo (macOS U+F8FF, Nerd Fonts U+F302, Font Awesome U+F179)
    if (cp == 0xF8FFu || cp == 0xF302u || cp == 0xF179u) {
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

const std::vector<uint32_t>& GetAllSaeotSymbolCodepoints() {
    static const std::vector<uint32_t> kAll = {
        // Apple Logo (3)
        0xF8FFu, 0xF302u, 0xF179u,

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
    return kAll;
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

    // GID 2: Apple Logo (shared by U+F8FF, U+F302, U+F179)
    {
        uint16_t gid = addGlyph(BuildAppleLogoGlyph());
        cpToGid[0xF8FFu] = gid;
        cpToGid[0xF302u] = gid;
        cpToGid[0xF179u] = gid;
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
    PutU32(headTable, 0x00019EB8u); // fontRevision 1.62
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

    if (!MoveFileExW(tmpPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmpPath.c_str());
        // If destination is locked in-use by Windows FontCache, reuse existing file if non-empty
        WIN32_FILE_ATTRIBUTE_DATA fad{};
        if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad) && fad.nFileSizeLow > 1024) {
            GrantAppContainerReadExecuteAcl(path);
            return true;
        }
        return false;
    }

    GrantAppContainerReadExecuteAcl(path);
    return true;
}

std::wstring EnsureSaeotSymbolsFontFile() {
    static const std::vector<uint8_t> kFontBytes = BuildSaeotSymbolsTtfBuffer();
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

bool ActivateSaeotSymbolsFont() {
    ScopedNamedMutex lock(kMutexRegistryGuardName, 5000);

    const std::wstring fontPath = EnsureSaeotSymbolsFontFile();
    if (fontPath.empty()) {
        return false;
    }

    const DWORD pathBytes = static_cast<DWORD>((fontPath.size() + 1) * sizeof(wchar_t));
    bool regOk = false;

    // 1. Register "Saeot Symbols (TrueType)" in HKLM (if elevated) or HKCU (standard user).
    // Never touches C:\Windows\Fonts!
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kRegFontsPath, 0, KEY_WRITE, &hKey) == ERROR_SUCCESS) {
        regOk = (RegSetValueExW(hKey, kRegFontValueName, 0, REG_SZ,
                    reinterpret_cast<const BYTE*>(fontPath.c_str()), pathBytes) == ERROR_SUCCESS);
        RegCloseKey(hKey);

        // Clean any stale HKCU duplicate if we successfully registered machine-wide
        HKEY hUser = nullptr;
        if (regOk && RegOpenKeyExW(HKEY_CURRENT_USER, kRegFontsPath, 0, KEY_WRITE, &hUser) == ERROR_SUCCESS) {
            RegDeleteValueW(hUser, kRegFontValueName);
            RegCloseKey(hUser);
        }
    } else if (RegCreateKeyExW(HKEY_CURRENT_USER, kRegFontsPath, 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) == ERROR_SUCCESS) {
        regOk = (RegSetValueExW(hKey, kRegFontValueName, 0, REG_SZ,
                    reinterpret_cast<const BYTE*>(fontPath.c_str()), pathBytes) == ERROR_SUCCESS);
        RegCloseKey(hKey);
    }

    // 2. Append to existing core UI FontLink\SystemLink entries (when elevated) for legacy GDI apps
    UpdateFontLinkSystemLink(fontPath, true);

    // 3. Register in live GDI font table without leaking refcount across repeated Apply clicks
    if (!IsFontRegisteredInGdiSession(kSaeotSymbolsFamilyName)) {
        AddFontResourceW(fontPath.c_str());
    }

    return regOk || IsFontRegisteredInGdiSession(kSaeotSymbolsFamilyName);
}

bool DeactivateSaeotSymbolsFont() {
    ScopedNamedMutex lock(kMutexRegistryGuardName, 5000);

    // 1. Strip saeot_symbols.ttf from HKLM FontLink\SystemLink (best-effort)
    UpdateFontLinkSystemLink(L"", false);

    // 2. Remove "Saeot Symbols (TrueType)" from BOTH HKLM and HKCU Fonts
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kRegFontsPath, 0, KEY_WRITE, &hKey) == ERROR_SUCCESS) {
        RegDeleteValueW(hKey, kRegFontValueName);
        RegCloseKey(hKey);
    }
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegFontsPath, 0, KEY_WRITE, &hKey) == ERROR_SUCCESS) {
        RegDeleteValueW(hKey, kRegFontValueName);
        RegCloseKey(hKey);
    }

    // 3. Remove from live GDI font table (drain any stacked refcounts cleanly)
    const std::wstring candidates[2] = { GetSystemSymbolsFontPath(), GetUserSymbolsFontPath() };
    for (const auto& path : candidates) {
        for (int i = 0; i < 8 && RemoveFontResourceW(path.c_str()) != FALSE; ++i) {
        }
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

} // namespace saeot
