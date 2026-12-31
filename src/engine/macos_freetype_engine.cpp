#include "macos_freetype_engine.h"
#include "../common/saeot_perf_ipc.h"
#include "macos_color_emoji.h"
#include "../common/saeot_font_sub.h"
#include "../common/saeot_symbols_font.h"

#include <dwrite.h>
#include <shlobj.h>
#include <cwctype>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include FT_LCD_FILTER_H
#include FT_MODULE_H
#include FT_DRIVER_H
#include FT_SFNT_NAMES_H
#include FT_TRUETYPE_TABLES_H
#include FT_MULTIPLE_MASTERS_H

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>

namespace saeot {

namespace {

struct FlatContourPoly {
    std::vector<FT_Vector> pts;
    double area2 = 0.0; // 2 * signed area (>0 CCW, <0 CW)
    FT_Pos minX = 0, maxX = 0, minY = 0, maxY = 0;
};

static inline void AppendQuadraticSegments(std::vector<FT_Vector>& out, FT_Vector p0, FT_Vector p1, FT_Vector p2) {
    for (int step = 1; step <= 4; ++step) {
        const int64_t t = step;
        const int64_t u = 4 - step;
        const int64_t x = (u * u * p0.x + 2 * u * t * p1.x + t * t * p2.x + 8) / 16;
        const int64_t y = (u * u * p0.y + 2 * u * t * p1.y + t * t * p2.y + 8) / 16;
        out.push_back({ static_cast<FT_Pos>(x), static_cast<FT_Pos>(y) });
    }
}

static inline void AppendCubicSegments(std::vector<FT_Vector>& out, FT_Vector p0, FT_Vector p1, FT_Vector p2, FT_Vector p3) {
    for (int step = 1; step <= 4; ++step) {
        const int64_t t = step;
        const int64_t u = 4 - step;
        const int64_t x = (u * u * u * p0.x + 3 * u * u * t * p1.x + 3 * u * t * t * p2.x + t * t * t * p3.x + 32) / 64;
        const int64_t y = (u * u * u * p0.y + 3 * u * u * t * p1.y + 3 * u * t * t * p2.y + t * t * t * p3.y + 32) / 64;
        out.push_back({ static_cast<FT_Pos>(x), static_cast<FT_Pos>(y) });
    }
}

static void FlattenOutlineContour(const FT_Outline& ol, int first, int last, FlatContourPoly& fc) {
    fc.pts.clear();
    fc.area2 = 0.0;
    const int n = last - first + 1;
    if (n < 2) return;

    auto pt = [&](int idx) -> FT_Vector { return ol.points[first + (idx % n)]; };
    auto tag = [&](int idx) -> int { return FT_CURVE_TAG(ol.tags[first + (idx % n)]); };

    int startIdx = -1;
    for (int i = 0; i < n; ++i) {
        if (tag(i) == FT_CURVE_TAG_ON) {
            startIdx = i;
            break;
        }
    }

    FT_Vector cur{};
    int i = 0;
    if (startIdx >= 0) {
        cur = pt(startIdx);
        i = 1;
    } else {
        // Pure conic off-curve contour: start at implicit on-curve midpoint between last and first point
        const FT_Vector a = pt(n - 1);
        const FT_Vector b = pt(0);
        cur = { (a.x + b.x) / 2, (a.y + b.y) / 2 };
        startIdx = 0;
        i = 0;
    }

    fc.pts.reserve(static_cast<size_t>(n) * 3);
    int count = 0;
    while (count < n) {
        const int idx = (startIdx + i) % n;
        const int t = tag(idx);
        if (t == FT_CURVE_TAG_ON) {
            const FT_Vector p = pt(idx);
            fc.pts.push_back(p);
            cur = p;
            ++i;
            ++count;
        } else if (t == FT_CURVE_TAG_CONIC) {
            const FT_Vector ctrl = pt(idx);
            const int nextIdx = (startIdx + i + 1) % n;
            if (count + 1 < n && tag(nextIdx) == FT_CURVE_TAG_ON) {
                const FT_Vector end = pt(nextIdx);
                AppendQuadraticSegments(fc.pts, cur, ctrl, end);
                cur = end;
                i += 2;
                count += 2;
            } else {
                const FT_Vector nextPt = pt(nextIdx);
                const FT_Vector mid = { (ctrl.x + nextPt.x) / 2, (ctrl.y + nextPt.y) / 2 };
                AppendQuadraticSegments(fc.pts, cur, ctrl, mid);
                cur = mid;
                ++i;
                ++count;
            }
        } else { // FT_CURVE_TAG_CUBIC
            const int c2Idx = (startIdx + i + 1) % n;
            const int endIdx = (startIdx + i + 2) % n;
            if (count + 2 < n && tag(c2Idx) == FT_CURVE_TAG_CUBIC && tag(endIdx) == FT_CURVE_TAG_ON) {
                const FT_Vector c1 = pt(idx);
                const FT_Vector c2 = pt(c2Idx);
                const FT_Vector end = pt(endIdx);
                AppendCubicSegments(fc.pts, cur, c1, c2, end);
                cur = end;
                i += 3;
                count += 3;
            } else {
                const FT_Vector p = pt(idx);
                fc.pts.push_back(p);
                cur = p;
                ++i;
                ++count;
            }
        }
    }

    if (fc.pts.size() < 3) return;

    fc.minX = fc.maxX = fc.pts[0].x;
    fc.minY = fc.maxY = fc.pts[0].y;
    double area2 = 0.0;
    const size_t m = fc.pts.size();
    for (size_t k = 0; k < m; ++k) {
        const FT_Vector& p0 = fc.pts[k];
        const FT_Vector& p1 = fc.pts[(k + 1) % m];
        if (p0.x < fc.minX) fc.minX = p0.x;
        if (p0.x > fc.maxX) fc.maxX = p0.x;
        if (p0.y < fc.minY) fc.minY = p0.y;
        if (p0.y > fc.maxY) fc.maxY = p0.y;
        area2 += static_cast<double>(p0.x) * static_cast<double>(p1.y) -
                 static_cast<double>(p1.x) * static_cast<double>(p0.y);
    }
    fc.area2 = area2;
}

// Non-zero winding point-in-polygon test: +1 strictly inside, -1 strictly outside, 0 on boundary.
static int PointInFlatPolygon(const std::vector<FT_Vector>& poly, FT_Pos px, FT_Pos py) {
    int winding = 0;
    const size_t m = poly.size();
    for (size_t i = 0; i < m; ++i) {
        const FT_Vector& a = poly[i];
        const FT_Vector& b = poly[(i + 1) % m];
        const double dx = static_cast<double>(b.x) - static_cast<double>(a.x);
        const double dy = static_cast<double>(b.y) - static_cast<double>(a.y);
        const double cross = dx * (static_cast<double>(py) - static_cast<double>(a.y)) -
                             dy * (static_cast<double>(px) - static_cast<double>(a.x));
        if (cross == 0.0) {
            if (px >= std::min(a.x, b.x) && px <= std::max(a.x, b.x) &&
                py >= std::min(a.y, b.y) && py <= std::max(a.y, b.y)) {
                return 0;
            }
        }
        if (a.y <= py) {
            if (b.y > py && cross > 0.0) ++winding;
        } else {
            if (b.y <= py && cross < 0.0) --winding;
        }
    }
    return (winding != 0) ? 1 : -1;
}

static bool IsFlatContourEnclosedBy(const FlatContourPoly& inner, const FlatContourPoly& outer) {
    if (inner.pts.size() < 3 || outer.pts.size() < 3) return false;
    if (std::fabs(inner.area2) >= std::fabs(outer.area2)) return false;
    if (inner.minX < outer.minX || inner.maxX > outer.maxX ||
        inner.minY < outer.minY || inner.maxY > outer.maxY) {
        return false;
    }

    int insideCount = 0;
    const size_t m = inner.pts.size();
    const size_t step = (m > 32) ? (m / 16) : 1;
    for (size_t i = 0; i < m; i += step) {
        const FT_Vector& p0 = inner.pts[i];
        const FT_Vector& p1 = inner.pts[(i + 1) % m];
        const int res = PointInFlatPolygon(outer.pts, (p0.x + p1.x) / 2, (p0.y + p1.y) / 2);
        if (res < 0) return false;
        if (res > 0) ++insideCount;
    }
    return insideCount > 0;
}

static void ReverseSingleOutlineContour(FT_Outline& ol, int first, int last) {
    while (first < last) {
        std::swap(ol.points[first], ol.points[last]);
        std::swap(ol.tags[first], ol.tags[last]);
        ++first;
        --last;
    }
}

struct ScopedSrwShared {
    SRWLOCK* lock;
    explicit ScopedSrwShared(SRWLOCK& l) noexcept : lock(&l) { AcquireSRWLockShared(lock); }
    ~ScopedSrwShared() noexcept { ReleaseSRWLockShared(lock); }
    ScopedSrwShared(const ScopedSrwShared&) = delete;
    ScopedSrwShared& operator=(const ScopedSrwShared&) = delete;
};

struct ScopedSrwExclusive {
    SRWLOCK* lock;
    explicit ScopedSrwExclusive(SRWLOCK& l) noexcept : lock(&l) { AcquireSRWLockExclusive(lock); }
    ~ScopedSrwExclusive() noexcept { ReleaseSRWLockExclusive(lock); }
    ScopedSrwExclusive(const ScopedSrwExclusive&) = delete;
    ScopedSrwExclusive& operator=(const ScopedSrwExclusive&) = delete;
};

struct PreparedGlyphKey {
    GlyphCacheKey key{};
    uint32_t phases = 1;
    uint32_t phasesY = 1;
    uint8_t  phase = 0;
    uint8_t  phaseY = 0;
    uint32_t qPpemX = 0;
    uint32_t qPpemY = 0;
    int8_t   skewQuant = 0;
    bool     wantColor = false;
    bool     ignoreEbdt = true;
};

static bool PrepareGlyphCacheKey(
    const SaeotConfig& cfg,
    uint64_t faceKey,
    uint32_t glyphIndex,
    bool faceIsColor,
    float ppemX,
    float ppemY,
    float fractionalX,
    float fractionalY,
    uint32_t synthFlags,
    bool allowColor,
    float skewX,
    PreparedGlyphKey& out) noexcept
{
    if (ppemX < static_cast<float>(cfg.minPpem) || ppemY < static_cast<float>(cfg.minPpem) ||
        ppemX > static_cast<float>(cfg.maxPpem) || ppemY > static_cast<float>(cfg.maxPpem)) {
        return false;
    }

    out.wantColor  = allowColor && faceIsColor && (cfg.enableColorEmoji != 0);
    out.ignoreEbdt = (cfg.ignoreEmbeddedBitmaps != 0);

    const float avgPpem = 0.5f * (ppemX + ppemY);
    const uint32_t cfgPhases = (cfg.subpixelPhases >= 1 && cfg.subpixelPhases <= 8) ? cfg.subpixelPhases : 4u;
    // Adaptive subpixel phase quantization: full precision at UI/body sizes (<=24px),
    // lighter cache footprint at large display sizes where 1/4px shift is sub-visible.
    // Aliased 1-bit mode snaps to integer pixels cleanly (1 phase).
    uint32_t phases = (cfg.renderMode == kRenderModeAliasedMono) ? 1u : cfgPhases;
    if (phases > 1u) {
        if (avgPpem > 48.0f) phases = 1u;
        else if (avgPpem > 24.0f) phases = std::min(phases, 2u);
    }

    // CRITICAL DPI/FRACTIONAL-X FIX:
    // Never wrap roundedPhase modulo `phases`! When frac >= (1.0 - 0.5/phases) (common at 125%/150%/175% DPI),
    // roundedPhase == phases translates the outline by +64 (1 full pixel right), automatically advancing
    // bitmap_left by +1px so `floor(posX) + bearingX` lands at the EXACT nearest subpixel position
    // instead of jumping backwards by 1 full pixel!
    const float frac = fractionalX - std::floor(fractionalX);
    const uint8_t phase = out.wantColor ? 0u : static_cast<uint8_t>(std::lround(frac * static_cast<float>(phases)));

    // Fractional vertical subpixel positioning (used by Chrome/Skia at 125%/150% DPI & zoomed lines).
    // FreeType Y points UP while DirectWrite Y points DOWN; phaseY in [0..phasesY] shifts down with +1px carry.
    const uint32_t phasesY = (phases > 1u && cfg.hintingMode == kHintingNone) ? std::min(phases, 4u) : 1u;
    const float fracY = fractionalY - std::floor(fractionalY);
    const uint8_t phaseY = (out.wantColor || phasesY <= 1u) ? 0u : static_cast<uint8_t>(std::lround(fracY * static_cast<float>(phasesY)));

    // Quantize ppem to 1/4 pixel for cache key stability
    const uint32_t qPpemX = static_cast<uint32_t>(std::lround(ppemX * 4.0f)) * 16u; // 26.6 fixed point
    const uint32_t qPpemY = static_cast<uint32_t>(std::lround(ppemY * 4.0f)) * 16u;

    const int8_t skewQuant = out.wantColor
        ? static_cast<int8_t>(0)
        : static_cast<int8_t>(std::clamp(std::lround(skewX * 64.0f), -64L, 64L));

    out.phases    = phases;
    out.phasesY   = phasesY;
    out.phase     = phase;
    out.phaseY    = phaseY;
    out.qPpemX    = qPpemX;
    out.qPpemY    = qPpemY;
    out.skewQuant = skewQuant;

    out.key.faceKey        = faceKey;
    out.key.glyphIndex     = glyphIndex;
    out.key.ppemX26_6      = qPpemX;
    out.key.ppemY26_6      = qPpemY;
    out.key.subpixelPhase  = phase;
    out.key.subpixelPhaseY = phaseY;
    out.key.synthFlags     = static_cast<uint8_t>(synthFlags & 0xFFu);
    out.key.renderMode     = static_cast<uint8_t>(cfg.renderMode & 0xFFu);
    out.key.allowColor     = out.wantColor ? 1u : 0u;
    out.key.hintingMode    = static_cast<uint8_t>(cfg.hintingMode & 0xFFu);
    out.key.lcdFilterMode  = static_cast<uint8_t>(cfg.lcdFilterMode & 0xFFu);
    out.key.ignoreEbdt     = out.ignoreEbdt ? 1u : 0u;
    out.key.skewQuant      = skewQuant;
    return true;
}

} // namespace

int NormalizeOutlineWindingForEmbolden(FT_Outline_* outline) {
    if (!outline || outline->n_contours < 2 || outline->n_contours > 256 ||
        outline->n_points < 3 || outline->n_points > 16384 ||
        !outline->points || !outline->tags || !outline->contours) {
        return 0;
    }

    const int nContours = static_cast<int>(outline->n_contours);
    const int nPoints   = static_cast<int>(outline->n_points);
    const bool evenOdd  = (outline->flags & FT_OUTLINE_EVEN_ODD_FILL) != 0;

    // Fast validation + zero-allocation check: if all contours share one sign under non-zero fill
    // (no holes and no mixed components), skip flattening completely.
    int firstRawSign = 0;
    bool allSameRawSign = true;
    int start = 0;
    for (int c = 0; c < nContours; ++c) {
        const int end = static_cast<int>(outline->contours[c]);
        if (end < start || end >= nPoints) return 0;
        double rawArea2 = 0.0;
        for (int i = start; i <= end; ++i) {
            const FT_Vector& p0 = outline->points[i];
            const FT_Vector& p1 = outline->points[(i == end) ? start : (i + 1)];
            if (p0.x < -0x1000000L || p0.x > 0x1000000L || p0.y < -0x1000000L || p0.y > 0x1000000L) {
                return 0;
            }
            rawArea2 += static_cast<double>(p0.x) * static_cast<double>(p1.y) -
                        static_cast<double>(p1.x) * static_cast<double>(p0.y);
        }
        if (rawArea2 != 0.0) {
            const int s = (rawArea2 > 0.0) ? 1 : -1;
            if (firstRawSign == 0) firstRawSign = s;
            else if (s != firstRawSign) allSameRawSign = false;
        }
        start = end + 1;
    }
    if (allSameRawSign && !evenOdd) {
        return 0;
    }

    std::vector<FlatContourPoly> flats(static_cast<size_t>(nContours));
    std::vector<int> firsts(static_cast<size_t>(nContours));
    std::vector<int> lasts(static_cast<size_t>(nContours));

    start = 0;
    for (int c = 0; c < nContours; ++c) {
        const int end = static_cast<int>(outline->contours[c]);
        firsts[c] = start;
        lasts[c] = end;
        FlattenOutlineContour(*outline, start, end, flats[c]);
        start = end + 1;
    }

    // Build immediate enclosing parent tree (smallest-area enclosing contour per contour)
    std::vector<int> parent(static_cast<size_t>(nContours), -1);
    for (int c = 0; c < nContours; ++c) {
        if (flats[c].area2 == 0.0) continue;
        int bestParent = -1;
        double bestAbsArea = 1e300;
        for (int o = 0; o < nContours; ++o) {
            if (o == c || flats[o].area2 == 0.0) continue;
            const double oAbs = std::fabs(flats[o].area2);
            if (oAbs >= bestAbsArea) continue;
            if (IsFlatContourEnclosedBy(flats[c], flats[o])) {
                bestAbsArea = oAbs;
                bestParent = o;
            }
        }
        parent[c] = bestParent;
    }

    // Check top-level (root) contours for inconsistent winding across independent components
    double rootAreaSum = 0.0;
    bool hasMixedRoots = false;
    int firstRootSign = 0;
    for (int c = 0; c < nContours; ++c) {
        if (parent[c] != -1 || flats[c].area2 == 0.0) continue;
        rootAreaSum += flats[c].area2;
        const int s = (flats[c].area2 > 0.0) ? 1 : -1;
        if (firstRootSign == 0) firstRootSign = s;
        else if (s != firstRootSign) hasMixedRoots = true;
    }

    if (!evenOdd && !hasMixedRoots) {
        return 0;
    }

    // Match dominant root sign (tie-break to TrueType CW = -1) so standard clean fonts incur minimal flips
    const int targetOuterSign = (rootAreaSum > 0.0) ? 1 : -1;

    int reversed = 0;
    if (!evenOdd) {
        // Flip every entire component tree whose root disagrees with targetOuterSign.
        // Negating every contour in an independent tree preserves exact non-zero fill (|w| != 0)
        // while aligning every component to FT_Outline_Get_Orientation for FT_Outline_EmboldenXY!
        for (int c = 0; c < nContours; ++c) {
            if (flats[c].area2 == 0.0) continue;
            int root = c;
            int guard = 0;
            while (parent[root] != -1 && guard++ < nContours) root = parent[root];
            const int rootSign = (flats[root].area2 > 0.0) ? 1 : -1;
            if (rootSign != targetOuterSign) {
                ReverseSingleOutlineContour(*outline, firsts[c], lasts[c]);
                ++reversed;
            }
        }
    } else {
        // Even-odd fill: strictly alternate winding by nesting depth
        for (int c = 0; c < nContours; ++c) {
            if (flats[c].area2 == 0.0) continue;
            int depth = 0;
            int cur = c;
            while (parent[cur] != -1 && depth < nContours) {
                cur = parent[cur];
                ++depth;
            }
            const int desiredSign = (depth % 2 == 0) ? targetOuterSign : -targetOuterSign;
            const int origSign = (flats[c].area2 > 0.0) ? 1 : -1;
            if (origSign != desiredSign) {
                ReverseSingleOutlineContour(*outline, firsts[c], lasts[c]);
                ++reversed;
            }
        }
    }

    return reversed;
}

uint64_t ComputeFontKeyHash(const void* data, size_t size, uint64_t salt) {
    uint64_t hash = 14695981039346656037ULL ^ salt;
    const uint8_t* p = static_cast<const uint8_t*>(data);
    // Hash the entire binary for all typical web-font subsets (<= 256KB) to eliminate any subset collision!
    // For huge CJK fonts (> 256KB), sample 8 evenly spaced 8KB chunks plus exact size.
    if (size <= 262144) {
        for (size_t i = 0; i < size; ++i) {
            hash ^= p[i];
            hash *= 1099511628211ULL;
        }
    } else {
        constexpr size_t kChunks = 8;
        constexpr size_t kChunkLen = 8192;
        const size_t maxOff = size - kChunkLen;
        for (size_t c = 0; c < kChunks; ++c) {
            const size_t off = (maxOff * c) / (kChunks - 1);
            for (size_t i = 0; i < kChunkLen; ++i) {
                hash ^= p[off + i];
                hash *= 1099511628211ULL;
            }
        }
    }
    hash ^= static_cast<uint64_t>(size);
    hash *= 1099511628211ULL;
    return hash;
}

size_t ComputeRecommendedGlyphCacheCapacity(int monitorCount) noexcept {
    const int clampedMonitors = std::clamp(monitorCount, 1, 16);
    const size_t recommended = 4096u + static_cast<size_t>(clampedMonitors) * 4096u;
    return std::clamp<size_t>(recommended, 8192u, 32768u);
}

MacOSFreeTypeEngine::MacOSFreeTypeEngine() {
    m_config = MakePresetConfig(kDefaultPreset);
    m_blender = std::make_shared<MacOSGammaBlender>();
    m_blender->Configure(m_config.gamma, m_config.darkTextContrast, m_config.lightTextContrast);
    m_cacheConfig = m_config;
    m_cacheBlender = m_blender;
    m_maxCachedGlyphs = ComputeRecommendedGlyphCacheCapacity(GetSystemMetrics(SM_CMONITORS));
}

MacOSFreeTypeEngine::~MacOSFreeTypeEngine() {
    Shutdown();
}

bool MacOSFreeTypeEngine::Initialize() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_ftLib) return true;

    if (FT_Init_FreeType(&m_ftLib) != 0) {
        m_ftLib = nullptr;
        return false;
    }

    // Configure FreeType LCD filter for optional Classic macOS LCD mode (soft light filter, NEVER ClearType).
    FT_Library_SetLcdFilter(m_ftLib, FT_LCD_FILTER_LIGHT);

    // Disable CFF/autofitter built-in stem darkening because Saeot applies unified,
    // macOS-calibrated stem darkening consistently across both TTF and OTF/CFF fonts.
    FT_Bool noStemDarkening = 1;
    FT_Property_Set(m_ftLib, "cff", "no-stem-darkening", &noStemDarkening);
    FT_Property_Set(m_ftLib, "type1", "no-stem-darkening", &noStemDarkening);
    FT_Property_Set(m_ftLib, "t1cid", "no-stem-darkening", &noStemDarkening);
    FT_Property_Set(m_ftLib, "autofitter", "no-stem-darkening", &noStemDarkening);

    return true;
}

FontFaceEntry::~FontFaceEntry() {
    if (ftFace) {
        FT_Done_Face(ftFace);
        ftFace = nullptr;
    }
    if (mappedView) {
        UnmapViewOfFile(mappedView);
        mappedView = nullptr;
    }
    if (hMapping) {
        CloseHandle(hMapping);
        hMapping = nullptr;
    }
    if (hFile != INVALID_HANDLE_VALUE) {
        CloseHandle(hFile);
        hFile = INVALID_HANDLE_VALUE;
    }
}

void MacOSFreeTypeEngine::Shutdown() {
    std::lock_guard<std::mutex> lock(m_mutex);
    {
        ScopedSrwExclusive cacheLock(m_glyphCacheLock);
        m_glyphMap.clear();
        m_faceCacheMeta.clear();
        m_cacheEpoch.fetch_add(1u, std::memory_order_acq_rel);
        m_trackedGlyphCacheBytes.store(0, std::memory_order_relaxed);
    }

    // Must destroy FT_Face objects BEFORE FT_Done_FreeType!
    m_faces.clear();
    m_trackedFaceHeapBytes.store(0, std::memory_order_relaxed);
    PerfTelemetrySetLiveCacheBytes(0);
    m_systemEmojiFaceKey = 0;
    m_systemEmojiProbed = false;
    m_systemEmojiFamilyName.clear();
    m_segoeUiEmojiFaceKey = 0;
    m_segoeUiEmojiProbed = false;
    m_systemCjkFaceKey = 0;
    m_systemCjkProbed = false;
    for (int i = 0; i < kFbCount; ++i) {
        m_fallbackFaceKeys[i] = 0;
        m_fallbackProbed[i] = false;
    }
    m_namedFallbackFaces.clear();
    m_configGeneration = 0;
    m_configGenerationAtomic.store(0, std::memory_order_release);

    if (m_ftLib) {
        FT_Done_FreeType(m_ftLib);
        m_ftLib = nullptr;
    }
}

void MacOSFreeTypeEngine::UpdateConfig(const SaeotConfig& config, uint32_t generation) {
    // Lock-free hot-path check: 1ns when config hasn't changed!
    if (generation != 0 && generation == m_configGenerationAtomic.load(std::memory_order_acquire)) {
        return;
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    if (generation != 0 && generation == m_configGeneration) {
        return;
    }

    bool needCacheFlush =
        (m_config.renderMode != config.renderMode) ||
        (m_config.hintingMode != config.hintingMode) ||
        (m_config.lcdFilterMode != config.lcdFilterMode) ||
        (m_config.enableColorEmoji != config.enableColorEmoji) ||
        (m_config.ignoreEmbeddedBitmaps != config.ignoreEmbeddedBitmaps) ||
        (std::fabs(m_config.stemDarkeningStrength - config.stemDarkeningStrength) > 0.001f) ||
        (m_config.subpixelPhases != config.subpixelPhases);

    const bool lcdFilterChanged = (m_config.lcdFilterMode != config.lcdFilterMode);

    m_config = config;
    m_configGeneration = generation;
    m_configGenerationAtomic.store(generation, std::memory_order_release);
    auto newBlender = std::make_shared<MacOSGammaBlender>();
    newBlender->Configure(config.gamma, config.darkTextContrast, config.lightTextContrast);
    m_blender = std::move(newBlender);

    if (m_ftLib && lcdFilterChanged) {
        FT_LcdFilter ftFilter = FT_LCD_FILTER_LIGHT;
        if (config.lcdFilterMode == kLcdFilterDefault) ftFilter = FT_LCD_FILTER_DEFAULT;
        else if (config.lcdFilterMode == kLcdFilterNone) ftFilter = FT_LCD_FILTER_NONE;
        FT_Library_SetLcdFilter(m_ftLib, ftFilter);
    }

    {
        ScopedSrwExclusive cacheLock(m_glyphCacheLock);
        m_cacheConfig = config;
        m_cacheBlender = m_blender;
        if (needCacheFlush) {
            m_glyphMap.clear();
            m_cacheEpoch.fetch_add(1u, std::memory_order_acq_rel);
            m_trackedGlyphCacheBytes.store(0, std::memory_order_relaxed);
            PerfTelemetrySetLiveCacheBytes(m_trackedFaceHeapBytes.load(std::memory_order_relaxed));
        }
    }
}

SaeotConfig MacOSFreeTypeEngine::GetConfig() const {
    ScopedSrwShared cacheLock(m_glyphCacheLock);
    return m_cacheConfig;
}

static std::string WideToLowerAscii(const wchar_t* s) {
    if (!s) return {};
    std::string out;
    while (*s) {
        wchar_t c = *s++;
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
        if (c < 128) out.push_back(static_cast<char>(c));
    }
    return out;
}

static std::string AsciiToLower(const char* s) {
    if (!s) return {};
    std::string out;
    while (*s) {
        char c = *s++;
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        out.push_back(c);
    }
    return out;
}

static bool FaceMatchesUnicodeFamilyName(FT_Face f, const wchar_t* targetWide) {
    if (!f || !targetWide || !targetWide[0]) return false;
    const size_t targetLen = wcslen(targetWide);
    const FT_UInt count = FT_Get_Sfnt_Name_Count(f);
    for (FT_UInt i = 0; i < count; ++i) {
        FT_SfntName nm{};
        if (FT_Get_Sfnt_Name(f, i, &nm) != 0) continue;
        // Name ID 1 = Family Name, Name ID 4 = Full Name, Name ID 16 = Typographic Family
        if (nm.name_id != 1 && nm.name_id != 4 && nm.name_id != 16) continue;
        // Microsoft Unicode BMP (platform 3, encoding 1 or 10) or Unicode (platform 0): UTF-16BE
        if ((nm.platform_id == 3 && (nm.encoding_id == 1 || nm.encoding_id == 10)) || nm.platform_id == 0) {
            if (nm.string_len == targetLen * 2 && nm.string) {
                bool eq = true;
                for (size_t k = 0; k < targetLen; ++k) {
                    wchar_t ch = static_cast<wchar_t>((static_cast<uint16_t>(nm.string[k * 2]) << 8) | nm.string[k * 2 + 1]);
                    if (towlower(ch) != towlower(targetWide[k])) {
                        eq = false;
                        break;
                    }
                }
                if (eq) return true;
            }
        }
    }
    return false;
}

int32_t MacOSFreeTypeEngine::ResolveTtcFaceIndexLocked(
    const uint8_t* data, size_t size, const wchar_t* hintFamily,
    bool hintBold, bool hintItalic, const uint8_t* expectedHeadTable54)
{
    if (!m_ftLib || !data || size < 12) return 0;

    FT_Face probe = nullptr;
    if (FT_New_Memory_Face(m_ftLib, data, static_cast<FT_Long>(size), -1, &probe) != 0 || !probe) {
        return 0;
    }
    FT_Long numFaces = probe->num_faces;
    FT_Done_Face(probe);

    if (numFaces <= 1) {
        return 0;
    }

    std::string targetFam = WideToLowerAscii(hintFamily);
    int32_t bestIdx = 0;
    int bestScore = -1;

    for (FT_Long i = 0; i < numFaces && i < 32; ++i) {
        FT_Face f = nullptr;
        if (FT_New_Memory_Face(m_ftLib, data, static_cast<FT_Long>(size), i, &f) != 0 || !f) {
            continue;
        }

        // Exact 54-byte SFNT 'head' table match from GDI (100% deterministic even for Korean/CJK TTC names!)
        if (expectedHeadTable54) {
            uint8_t subHead[54]{};
            FT_ULong headLen = sizeof(subHead);
            if (FT_Load_Sfnt_Table(f, FT_MAKE_TAG('h', 'e', 'a', 'd'), 0, subHead, &headLen) == 0 &&
                headLen == sizeof(subHead) &&
                std::memcmp(subHead, expectedHeadTable54, sizeof(subHead)) == 0) {
                FT_Done_Face(f);
                return static_cast<int32_t>(i);
            }
        }

        int score = 0;
        if (hintFamily && FaceMatchesUnicodeFamilyName(f, hintFamily)) {
            score += 200;
        }
        std::string fam = AsciiToLower(f->family_name);
        if (!targetFam.empty() && fam == targetFam) {
            score += 100;
        } else if (!targetFam.empty() && fam.find(targetFam) != std::string::npos) {
            score += 50;
        }
        bool isBold   = (f->style_flags & FT_STYLE_FLAG_BOLD) != 0;
        bool isItalic = (f->style_flags & FT_STYLE_FLAG_ITALIC) != 0;
        if (isBold == hintBold) score += 20;
        if (isItalic == hintItalic) score += 10;

        FT_Done_Face(f);

        if (score > bestScore) {
            bestScore = score;
            bestIdx = static_cast<int32_t>(i);
        }
    }
    return bestIdx;
}

bool MacOSFreeTypeEngine::IsProtectedSystemFaceLocked(uint64_t faceKey) const noexcept {
    if (faceKey == m_systemEmojiFaceKey ||
        (m_segoeUiEmojiFaceKey != 0 && faceKey == m_segoeUiEmojiFaceKey) ||
        faceKey == m_systemCjkFaceKey) return true;
    for (int i = 0; i < kFbCount; ++i) {
        if (m_fallbackFaceKeys[i] != 0 && m_fallbackFaceKeys[i] == faceKey) return true;
    }
    return false;
}

void MacOSFreeTypeEngine::EvictFaceIfFullLocked() {
    if (m_faces.size() < kMaxCachedFaces) return;
    // Evict the TRUE Least-Recently-Used face (never evict system emoji/fallback or active faces!)
    // Strict lock order: m_mutex (already held) -> exclusive m_glyphCacheLock.
    ScopedSrwExclusive cacheLock(m_glyphCacheLock);
    auto victim = m_faces.end();
    uint64_t oldestTick = UINT64_MAX;
    uint64_t oldestSerial = UINT64_MAX;
    for (auto it = m_faces.begin(); it != m_faces.end(); ++it) {
        if (IsProtectedSystemFaceLocked(it->first)) continue;
        if (!it->second) continue;
        uint64_t metaTick = 0;
        auto mit = m_faceCacheMeta.find(it->first);
        if (mit != m_faceCacheMeta.end()) {
            metaTick = mit->second.lastUseTick.load(std::memory_order_relaxed);
        }
        const uint64_t serial = it->second->lastUseSerial;
        if (metaTick < oldestTick || (metaTick == oldestTick && serial < oldestSerial)) {
            oldestTick = metaTick;
            oldestSerial = serial;
            victim = it;
        }
    }
    if (victim != m_faces.end()) {
        uint64_t evictedKey = victim->first;
        const int64_t evictedFaceBytes = (victim->second && !victim->second->fontBytes.empty())
            ? static_cast<int64_t>(victim->second->fontBytes.size()) : 0;
        m_faces.erase(victim);
        if (evictedFaceBytes > 0) {
            int64_t curFace = m_trackedFaceHeapBytes.load(std::memory_order_relaxed) - evictedFaceBytes;
            m_trackedFaceHeapBytes.store(curFace > 0 ? curFace : 0, std::memory_order_relaxed);
        }
        m_faceCacheMeta.erase(evictedKey);
        // Evict ONLY glyphs belonging to the evicted face (keep all other cached glyphs warm!)
        int64_t evictedGlyphBytes = 0;
        for (auto it = m_glyphMap.begin(); it != m_glyphMap.end(); ) {
            if (it->first.faceKey == evictedKey) {
                if (it->second.glyph) {
                    evictedGlyphBytes += static_cast<int64_t>(sizeof(GlyphCacheKey) + sizeof(CachedGlyph) + it->second.glyph->pixels.capacity());
                }
                it = m_glyphMap.erase(it);
            } else {
                ++it;
            }
        }
        if (evictedGlyphBytes > 0) {
            int64_t curGl = m_trackedGlyphCacheBytes.load(std::memory_order_relaxed) - evictedGlyphBytes;
            m_trackedGlyphCacheBytes.store(curGl > 0 ? curGl : 0, std::memory_order_relaxed);
        }
        PerfTelemetrySetLiveCacheBytes(
            m_trackedGlyphCacheBytes.load(std::memory_order_relaxed) +
            m_trackedFaceHeapBytes.load(std::memory_order_relaxed));
        m_cacheEpoch.fetch_add(1u, std::memory_order_acq_rel);
    }
}

static bool FaceHasEbdtTables(FT_Face face, bool isColorFont) noexcept {
    if (!face || isColorFont) return false;
    FT_ULong len = 0;
    if (FT_Load_Sfnt_Table(face, FT_MAKE_TAG('E', 'B', 'D', 'T'), 0, nullptr, &len) == 0 && len > 0) {
        return true;
    }
    len = 0;
    if (FT_Load_Sfnt_Table(face, FT_MAKE_TAG('b', 'd', 'a', 't'), 0, nullptr, &len) == 0 && len > 0) {
        return true;
    }
    return face->num_fixed_sizes > 0;
}

bool MacOSFreeTypeEngine::RegisterOrGetFaceFromMemory(
    uint64_t faceKey,
    const uint8_t* data,
    size_t size,
    int32_t faceIndex,
    const wchar_t* hintFamilyName,
    bool hintBold,
    bool hintItalic,
    const uint8_t* expectedHeadTable54)
{
    {
        ScopedSrwShared cacheLock(m_glyphCacheLock);
        auto mit = m_faceCacheMeta.find(faceKey);
        if (mit != m_faceCacheMeta.end()) {
            const uint64_t nowTick = GetTickCount64();
            if (mit->second.lastUseTick.load(std::memory_order_relaxed) != nowTick) {
                mit->second.lastUseTick.store(nowTick, std::memory_order_relaxed);
            }
            return true;
        }
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_ftLib && FT_Init_FreeType(&m_ftLib) != 0) {
        return false;
    }

    auto existing = m_faces.find(faceKey);
    if (existing != m_faces.end()) {
        if (existing->second) existing->second->lastUseSerial = ++m_faceUseCounter;
        return true;
    }

    if (!data || size < 16) return false;

    EvictFaceIfFullLocked();

    const bool explicitIndex = (faceIndex >= 0);
    int32_t resolvedIdx = explicitIndex
        ? faceIndex
        : ResolveTtcFaceIndexLocked(data, size, hintFamilyName, hintBold, hintItalic, expectedHeadTable54);

    auto entry = std::make_unique<FontFaceEntry>();
    entry->faceKey = faceKey;
    entry->faceIndex = resolvedIdx;
    entry->lastUseSerial = ++m_faceUseCounter;
    entry->fontBytes.assign(data, data + size);

    FT_Error err = FT_New_Memory_Face(
        m_ftLib,
        entry->fontBytes.data(),
        static_cast<FT_Long>(entry->fontBytes.size()),
        resolvedIdx,
        &entry->ftFace);

    // CRITICAL: Never silently fall back to TTC sub-face 0 when an explicit faceIndex > 0 failed!
    // Loading the wrong sub-face causes glyph indices to map to completely wrong characters!
    if (err != 0 || !entry->ftFace) {
        return false;
    }

    if (FT_Select_Charmap(entry->ftFace, FT_ENCODING_UNICODE) != 0) {
        FT_Select_Charmap(entry->ftFace, FT_ENCODING_MS_SYMBOL);
    }
    entry->numGlyphs          = static_cast<uint32_t>(std::max<FT_Long>(0, entry->ftFace->num_glyphs));
    entry->isColorFont        = FaceHasColorTables(entry->ftFace);
    entry->hasEmbeddedBitmaps = FaceHasEbdtTables(entry->ftFace, entry->isColorFont);
    entry->isVariableFont     = (FT_HAS_MULTIPLE_MASTERS(entry->ftFace) != 0);

    const bool isColor = entry->isColorFont;
    const bool hasEbdt = entry->hasEmbeddedBitmaps;
    const int64_t heapFaceSz = static_cast<int64_t>(entry->fontBytes.size());
    m_faces.emplace(faceKey, std::move(entry));
    const int64_t nextFaceBytes = m_trackedFaceHeapBytes.fetch_add(heapFaceSz, std::memory_order_relaxed) + heapFaceSz;
    PerfTelemetryRecordFontIoBytes(heapFaceSz);
    PerfTelemetrySetLiveCacheBytes(m_trackedGlyphCacheBytes.load(std::memory_order_relaxed) + nextFaceBytes);
    {
        ScopedSrwExclusive cacheLock(m_glyphCacheLock);
        m_faceCacheMeta.insert_or_assign(faceKey, FaceCacheMeta(isColor, hasEbdt, GetTickCount64()));
    }
    return true;
}

bool MacOSFreeTypeEngine::RegisterOrGetFaceFromFile(
    uint64_t faceKey,
    const std::wstring& filePath,
    int32_t faceIndex,
    const wchar_t* hintFamilyName,
    bool hintBold,
    bool hintItalic,
    const uint8_t* expectedHeadTable54)
{
    {
        ScopedSrwShared cacheLock(m_glyphCacheLock);
        auto mit = m_faceCacheMeta.find(faceKey);
        if (mit != m_faceCacheMeta.end()) {
            const uint64_t nowTick = GetTickCount64();
            if (mit->second.lastUseTick.load(std::memory_order_relaxed) != nowTick) {
                mit->second.lastUseTick.store(nowTick, std::memory_order_relaxed);
            }
            return true;
        }
    }

    HANDLE hFile = CreateFileW(
        filePath.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        return false;
    }

    LARGE_INTEGER fileSize{};
    if (!GetFileSizeEx(hFile, &fileSize) || fileSize.QuadPart < 16 || fileSize.QuadPart > 96LL * 1024LL * 1024LL) {
        CloseHandle(hFile);
        return false;
    }

    HANDLE hMapping = CreateFileMappingW(hFile, nullptr, PAGE_READONLY, 0, 0, nullptr);
    if (!hMapping) {
        CloseHandle(hFile);
        return false;
    }

    const uint8_t* view = static_cast<const uint8_t*>(MapViewOfFile(hMapping, FILE_MAP_READ, 0, 0, 0));
    if (!view) {
        CloseHandle(hMapping);
        CloseHandle(hFile);
        return false;
    }

    const size_t sz = static_cast<size_t>(fileSize.QuadPart);

    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_ftLib && FT_Init_FreeType(&m_ftLib) != 0) {
        UnmapViewOfFile(view);
        CloseHandle(hMapping);
        CloseHandle(hFile);
        return false;
    }

    auto existing = m_faces.find(faceKey);
    if (existing != m_faces.end()) {
        if (existing->second) existing->second->lastUseSerial = ++m_faceUseCounter;
        UnmapViewOfFile(view);
        CloseHandle(hMapping);
        CloseHandle(hFile);
        return true;
    }

    EvictFaceIfFullLocked();

    const bool explicitIndex = (faceIndex >= 0);
    int32_t resolvedIdx = explicitIndex
        ? faceIndex
        : ResolveTtcFaceIndexLocked(view, sz, hintFamilyName, hintBold, hintItalic, expectedHeadTable54);

    auto entry = std::make_unique<FontFaceEntry>();
    entry->faceKey       = faceKey;
    entry->faceIndex     = resolvedIdx;
    entry->lastUseSerial = ++m_faceUseCounter;
    entry->hFile         = hFile;
    entry->hMapping      = hMapping;
    entry->mappedView    = view;
    entry->mappedSize    = sz;

    FT_Error err = FT_New_Memory_Face(
        m_ftLib,
        entry->mappedView,
        static_cast<FT_Long>(entry->mappedSize),
        resolvedIdx,
        &entry->ftFace);

    if (err != 0 || !entry->ftFace) {
        return false; // ~FontFaceEntry cleans up mapping and file handles
    }

    if (FT_Select_Charmap(entry->ftFace, FT_ENCODING_UNICODE) != 0) {
        FT_Select_Charmap(entry->ftFace, FT_ENCODING_MS_SYMBOL);
    }
    entry->numGlyphs          = static_cast<uint32_t>(std::max<FT_Long>(0, entry->ftFace->num_glyphs));
    entry->isColorFont        = FaceHasColorTables(entry->ftFace);
    entry->hasEmbeddedBitmaps = FaceHasEbdtTables(entry->ftFace, entry->isColorFont);
    entry->isVariableFont     = (FT_HAS_MULTIPLE_MASTERS(entry->ftFace) != 0);

    const bool isColor = entry->isColorFont;
    const bool hasEbdt = entry->hasEmbeddedBitmaps;
    m_faces.emplace(faceKey, std::move(entry));
    PerfTelemetryRecordFontIoBytes(static_cast<int64_t>(sz));
    {
        ScopedSrwExclusive cacheLock(m_glyphCacheLock);
        m_faceCacheMeta.insert_or_assign(faceKey, FaceCacheMeta(isColor, hasEbdt, GetTickCount64()));
    }
    return true;
}

bool MacOSFreeTypeEngine::ApplyVariableFontAxes(uint64_t faceKey, const std::vector<std::pair<uint32_t, float>>& tagValuePairs) {
    if (tagValuePairs.empty()) return true;
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_faces.find(faceKey);
    if (it == m_faces.end() || !it->second || !it->second->ftFace) return false;

    FT_Face face = it->second->ftFace;
    FT_MM_Var* mmVar = nullptr;
    if (FT_Get_MM_Var(face, &mmVar) != 0 || !mmVar) {
        return false;
    }

    std::vector<FT_Fixed> coords(mmVar->num_axis);
    for (FT_UInt i = 0; i < mmVar->num_axis; ++i) {
        coords[i] = mmVar->axis[i].def;
        FT_ULong ftTag = mmVar->axis[i].tag; // Big-endian OpenType tag (e.g. 'wght')
        for (const auto& kv : tagValuePairs) {
            // DirectWrite DWRITE_FONT_AXIS_TAG is little-endian packed (e.g. MAKE_TAG('w','g','h','t'))
            uint32_t dwTagBE = ((kv.first & 0xFFu) << 24) | ((kv.first & 0xFF00u) << 8) |
                               ((kv.first & 0xFF0000u) >> 8) | ((kv.first & 0xFF000000u) >> 24);
            if (ftTag == dwTagBE || ftTag == kv.first) {
                FT_Fixed val16_16 = static_cast<FT_Fixed>(std::lround(kv.second * 65536.0f));
                coords[i] = std::clamp(val16_16, mmVar->axis[i].minimum, mmVar->axis[i].maximum);
                break;
            }
        }
    }

    FT_Error err = FT_Set_Var_Design_Coordinates(face, mmVar->num_axis, coords.data());
    FT_Done_MM_Var(m_ftLib, mmVar);
    return err == 0;
}

namespace {

static std::wstring ReadSfntNameById(FT_Face face, FT_UInt nameId) {
    if (!face || nameId == 0) return {};
    const FT_UInt count = FT_Get_Sfnt_Name_Count(face);
    std::wstring fallback;
    for (FT_UInt i = 0; i < count; ++i) {
        FT_SfntName sn{};
        if (FT_Get_Sfnt_Name(face, i, &sn) != 0 || sn.name_id != nameId || !sn.string || sn.string_len == 0) {
            continue;
        }
        std::wstring decoded;
        if ((sn.platform_id == 3 && (sn.encoding_id == 1 || sn.encoding_id == 10)) || sn.platform_id == 0) {
            const size_t chars = sn.string_len / 2u;
            decoded.reserve(chars);
            for (size_t k = 0; k < chars; ++k) {
                wchar_t ch = static_cast<wchar_t>((static_cast<uint16_t>(sn.string[k * 2]) << 8) |
                                                  static_cast<uint16_t>(sn.string[k * 2 + 1]));
                if (ch != 0) decoded.push_back(ch);
            }
        } else if (sn.platform_id == 1 && sn.encoding_id == 0) {
            decoded.reserve(sn.string_len);
            for (size_t k = 0; k < sn.string_len; ++k) {
                if (sn.string[k] != 0) decoded.push_back(static_cast<wchar_t>(sn.string[k]));
            }
        }
        if (decoded.empty()) continue;
        if (sn.platform_id == 3 && sn.language_id == 0x0409u) {
            return decoded;
        }
        if (fallback.empty()) {
            fallback = std::move(decoded);
        }
    }
    return fallback;
}

static std::wstring NormalizeVarNameLower(std::wstring s) {
    std::wstring out;
    out.reserve(s.size());
    bool prevSpace = true;
    for (wchar_t ch : s) {
        if (std::iswspace(ch) || ch == L'-' || ch == L'_') {
            if (!prevSpace) {
                out.push_back(L' ');
                prevSpace = true;
            }
        } else {
            out.push_back(static_cast<wchar_t>(std::towlower(ch)));
            prevSpace = false;
        }
    }
    while (!out.empty() && out.back() == L' ') out.pop_back();
    return out;
}

static std::wstring CollapseSpacesW(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size());
    for (wchar_t ch : s) {
        if (!std::iswspace(ch)) out.push_back(ch);
    }
    return out;
}

static bool TryInferWidthPercentFromFaceName(const std::wstring& collapsedLower, float& outWidthPct) noexcept {
    if (collapsedLower.empty()) return false;
    struct WidthKw { const wchar_t* kw; float pct; };
    static constexpr WidthKw kTable[] = {
        { L"ultracondensed", 50.0f  },
        { L"extracondensed", 62.5f  },
        { L"semicondensed",  87.5f  },
        { L"condensed",      75.0f  },
        { L"compressed",     75.0f  },
        { L"narrow",         75.0f  },
        { L"ultraexpanded",  200.0f },
        { L"extraexpanded",  150.0f },
        { L"semiexpanded",   112.5f },
        { L"expanded",       125.0f },
        { L"extended",       125.0f },
    };
    for (const auto& entry : kTable) {
        if (collapsedLower.find(entry.kw) != std::wstring::npos) {
            outWidthPct = entry.pct;
            return true;
        }
    }
    return false;
}

} // namespace

bool MacOSFreeTypeEngine::ApplyVariableFontAxesForGdi(
    uint64_t faceKey,
    const wchar_t* faceNameHint,
    int32_t effWeight,
    float ppemY,
    const std::vector<float>* explicitDesignCoords)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_faces.find(faceKey);
    if (it == m_faces.end() || !it->second || !it->second->ftFace) return false;
    if (!it->second->isVariableFont) return false;

    FT_Face face = it->second->ftFace;
    FT_MM_Var* mmVar = nullptr;
    if (FT_Get_MM_Var(face, &mmVar) != 0 || !mmVar || mmVar->num_axis == 0) {
        if (mmVar) FT_Done_MM_Var(m_ftLib, mmVar);
        return false;
    }

    constexpr FT_ULong kTagWght = FT_MAKE_TAG('w', 'g', 'h', 't');
    constexpr FT_ULong kTagWdth = FT_MAKE_TAG('w', 'd', 't', 'h');
    constexpr FT_ULong kTagOpsz = FT_MAKE_TAG('o', 'p', 's', 'z');

    int wghtIdx = -1;
    int wdthIdx = -1;
    int opszIdx = -1;
    std::vector<FT_Fixed> coords(mmVar->num_axis);
    for (FT_UInt a = 0; a < mmVar->num_axis; ++a) {
        coords[a] = mmVar->axis[a].def;
        if (mmVar->axis[a].tag == kTagWght) wghtIdx = static_cast<int>(a);
        else if (mmVar->axis[a].tag == kTagWdth) wdthIdx = static_cast<int>(a);
        else if (mmVar->axis[a].tag == kTagOpsz) opszIdx = static_cast<int>(a);
    }

    bool matchedNamedStyle = false;
    bool namedStyleSetWdth = false;
    bool namedStyleSetOpsz = false;

    std::wstring hintNorm = faceNameHint ? NormalizeVarNameLower(faceNameHint) : std::wstring{};
    std::wstring hintCollapsed = CollapseSpacesW(hintNorm);
    std::wstring famAscii;
    if (face->family_name) {
        for (const char* p = face->family_name; *p; ++p) {
            famAscii.push_back(static_cast<wchar_t>(static_cast<unsigned char>(*p)));
        }
    }
    std::wstring famNorm = NormalizeVarNameLower(famAscii);
    std::wstring sfntFamNorm = NormalizeVarNameLower(ReadSfntNameById(face, 16u)); // Typographic Family
    if (sfntFamNorm.empty()) sfntFamNorm = NormalizeVarNameLower(ReadSfntNameById(face, 1u));

    auto extractSuffix = [&](const std::wstring& full, const std::wstring& prefix) -> std::wstring {
        if (prefix.empty() || full.size() <= prefix.size()) return {};
        if (full.compare(0, prefix.size(), prefix) == 0 && full[prefix.size()] == L' ') {
            return NormalizeVarNameLower(full.substr(prefix.size() + 1u));
        }
        return {};
    };

    std::wstring suffix = extractSuffix(hintNorm, sfntFamNorm);
    if (suffix.empty()) suffix = extractSuffix(hintNorm, famNorm);
    std::wstring suffixCollapsed = CollapseSpacesW(suffix);

    // 1. Match exact OpenType fvar named instance (handles "Bahnschrift Condensed",
    //    "Bahnschrift SemiCondensed", "Segoe UI Variable Small/Text/Display", "Noto Sans KR Medium", etc.)
    if (!hintNorm.empty() && mmVar->num_namedstyles > 0 && mmVar->namedstyle) {
        int bestIdx = -1;
        int bestScore = 0;
        float bestWeightDist = 1e9f;

        for (FT_UInt s = 0; s < mmVar->num_namedstyles; ++s) {
            const FT_Var_Named_Style& ns = mmVar->namedstyle[s];
            if (!ns.coords) continue;
            std::wstring styleNorm = NormalizeVarNameLower(ReadSfntNameById(face, ns.strid));
            if (styleNorm.empty()) continue;
            std::wstring styleCollapsed = CollapseSpacesW(styleNorm);

            int score = 0;
            if (!suffix.empty() && (suffix == styleNorm || suffixCollapsed == styleCollapsed)) {
                score = 1000;
            } else if ((!sfntFamNorm.empty() && CollapseSpacesW(sfntFamNorm + styleNorm) == hintCollapsed) ||
                       (!famNorm.empty() && CollapseSpacesW(famNorm + styleNorm) == hintCollapsed)) {
                score = 950;
            } else if (!suffix.empty()) {
                // Check multi-word order-insensitive match (e.g. "condensed bold" vs "bold condensed")
                auto splitToks = [](const std::wstring& str) {
                    std::vector<std::wstring> toks;
                    size_t pos = 0;
                    while (pos < str.size()) {
                        size_t sp = str.find(L' ', pos);
                        if (sp == std::wstring::npos) sp = str.size();
                        if (sp > pos) toks.push_back(str.substr(pos, sp - pos));
                        pos = sp + 1u;
                    }
                    std::sort(toks.begin(), toks.end());
                    return toks;
                };
                if (splitToks(suffix) == splitToks(styleNorm)) {
                    score = 850;
                }
            }

            if (score > 0) {
                float wDist = 0.0f;
                if (wghtIdx >= 0 && effWeight >= 100 && effWeight <= 1000) {
                    float nsWght = static_cast<float>(ns.coords[wghtIdx]) / 65536.0f;
                    wDist = std::fabs(nsWght - static_cast<float>(effWeight));
                }
                if (score > bestScore || (score == bestScore && wDist < bestWeightDist)) {
                    bestScore = score;
                    bestWeightDist = wDist;
                    bestIdx = static_cast<int>(s);
                }
            }
        }

        if (bestIdx >= 0) {
            const FT_Var_Named_Style& ns = mmVar->namedstyle[bestIdx];
            for (FT_UInt a = 0; a < mmVar->num_axis; ++a) {
                coords[a] = std::clamp(ns.coords[a], mmVar->axis[a].minimum, mmVar->axis[a].maximum);
            }
            matchedNamedStyle = true;
            namedStyleSetWdth = (wdthIdx >= 0);
            namedStyleSetOpsz = (opszIdx >= 0);
        }
    }

    // 2. Keyword fallback for 'wdth' when no named style matched (e.g. "Noto Sans Condensed", "Roboto Narrow")
    if (wdthIdx >= 0 && !namedStyleSetWdth && !hintCollapsed.empty()) {
        float inferredWdth = 100.0f;
        if (TryInferWidthPercentFromFaceName(hintCollapsed, inferredWdth)) {
            FT_Fixed val = static_cast<FT_Fixed>(std::lround(inferredWdth * 65536.0f));
            coords[wdthIdx] = std::clamp(val, mmVar->axis[wdthIdx].minimum, mmVar->axis[wdthIdx].maximum);
        }
    }

    // 3. Apply explicit GDI weight to 'wght' (e.g. "Bahnschrift Condensed" with lfWeight=700 -> wdth=75, wght=700!)
    if (wghtIdx >= 0 && effWeight >= 100 && effWeight <= 1000) {
        FT_Fixed val = static_cast<FT_Fixed>(std::lround(static_cast<float>(effWeight) * 65536.0f));
        coords[wghtIdx] = std::clamp(val, mmVar->axis[wghtIdx].minimum, mmVar->axis[wghtIdx].maximum);
    }

    // 4. Optional optical size fallback when a variable font has 'opsz' and no named instance locked it
    if (opszIdx >= 0 && !namedStyleSetOpsz && !matchedNamedStyle && ppemY >= 6.0f) {
        // Only hint 'opsz' when explicitly matching a known optical keyword in faceNameHint
        if (hintCollapsed.find(L"display") != std::wstring::npos) {
            coords[opszIdx] = mmVar->axis[opszIdx].maximum;
        } else if (hintCollapsed.find(L"small") != std::wstring::npos ||
                   hintCollapsed.find(L"caption") != std::wstring::npos) {
            coords[opszIdx] = mmVar->axis[opszIdx].minimum;
        }
    }

    // 5. Honor explicit ENUMLOGFONTEXDVW design vector coordinates when supplied
    if (explicitDesignCoords && !explicitDesignCoords->empty()) {
        const size_t nApply = std::min<size_t>(explicitDesignCoords->size(), mmVar->num_axis);
        for (size_t a = 0; a < nApply; ++a) {
            FT_Fixed val = static_cast<FT_Fixed>(std::lround((*explicitDesignCoords)[a] * 65536.0f));
            coords[a] = std::clamp(val, mmVar->axis[a].minimum, mmVar->axis[a].maximum);
        }
    }

    FT_Error err = FT_Set_Var_Design_Coordinates(face, mmVar->num_axis, coords.data());
    FT_Done_MM_Var(m_ftLib, mmVar);
    return err == 0;
}

bool MacOSFreeTypeEngine::HasFace(uint64_t faceKey) const {
    ScopedSrwShared cacheLock(m_glyphCacheLock);
    return m_faceCacheMeta.find(faceKey) != m_faceCacheMeta.end();
}

uint32_t MacOSFreeTypeEngine::GetFaceGlyphCount(uint64_t faceKey) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_faces.find(faceKey);
    return (it != m_faces.end() && it->second) ? it->second->numGlyphs : 0u;
}

bool MacOSFreeTypeEngine::IsColorFont(uint64_t faceKey) const {
    ScopedSrwShared cacheLock(m_glyphCacheLock);
    auto it = m_faceCacheMeta.find(faceKey);
    return (it != m_faceCacheMeta.end() && it->second.isColorFont);
}

bool MacOSFreeTypeEngine::IsVariableFont(uint64_t faceKey) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_faces.find(faceKey);
    return (it != m_faces.end() && it->second && it->second->isVariableFont);
}

bool MacOSFreeTypeEngine::HasEmbeddedBitmaps(uint64_t faceKey) const {
    ScopedSrwShared cacheLock(m_glyphCacheLock);
    auto it = m_faceCacheMeta.find(faceKey);
    return (it != m_faceCacheMeta.end() && it->second.hasEmbeddedBitmaps);
}

bool MacOSFreeTypeEngine::HasColorGlyph(uint64_t faceKey, uint32_t glyphIndex) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_faces.find(faceKey);
    if (it == m_faces.end() || !it->second || !it->second->ftFace || !it->second->isColorFont) return false;
    return FaceGlyphHasColor(it->second->ftFace, glyphIndex);
}

uint32_t MacOSFreeTypeEngine::LookupEmojiCodepointForGlyph(uint64_t faceKey, uint32_t glyphIndex) {
    if (glyphIndex == 0) return 0;
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_faces.find(faceKey);
    if (it == m_faces.end() || !it->second || !it->second->ftFace) return 0;

    FontFaceEntry& entry = *it->second;
    if (!entry.emojiReverseMapBuilt) {
        entry.emojiReverseMapBuilt = true;
        // Fast range-jumping cmap scan: skips ASCII/Latin/20,000+ CJK glyphs (~100x faster!)
        auto scanRange = [&](FT_ULong startAfter, FT_ULong maxCp) {
            FT_UInt gidx = 0;
            FT_ULong cp = FT_Get_Next_Char(entry.ftFace, startAfter, &gidx);
            while (gidx != 0 && cp <= maxCp) {
                const uint32_t ucp = static_cast<uint32_t>(cp);
                if (IsEmojiCodepoint(ucp) && !IsSaeotSymbolCodepoint(ucp)) {
                    entry.glyphToEmojiCp.emplace(static_cast<uint32_t>(gidx), ucp);
                }
                cp = FT_Get_Next_Char(entry.ftFace, cp, &gidx);
            }
        };
        scanRange(0x203Bu, 0x329Fu);
        scanRange(0x1F000u - 1u, 0x1FBFFu);
    }

    auto found = entry.glyphToEmojiCp.find(glyphIndex);
    return (found != entry.glyphToEmojiCp.end()) ? found->second : 0u;
}

uint32_t MacOSFreeTypeEngine::LookupSaeotKeyboardCodepointForGlyph(uint64_t faceKey, uint32_t glyphIndex) {
    if (glyphIndex == 0) return 0;
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_faces.find(faceKey);
    if (it == m_faces.end() || !it->second || !it->second->ftFace) return 0;

    FontFaceEntry& entry = *it->second;
    if (!entry.saeotKbdReverseMapBuilt) {
        entry.saeotKbdReverseMapBuilt = true;
        // O(28) direct cmap lookup for the 28 standard Unicode Apple Keyboard symbols (never PUA!)
        for (uint32_t cp : GetAllSaeotSymbolCodepoints()) {
            if (ClassifySaeotSymbol(cp) != SaeotSymbolCategory::AppleKeyboard) continue;
            FT_UInt gidx = FT_Get_Char_Index(entry.ftFace, cp);
            if (gidx != 0) {
                entry.glyphToSaeotKbdCp.emplace(static_cast<uint32_t>(gidx), cp);
            }
        }
    }

    auto found = entry.glyphToSaeotKbdCp.find(glyphIndex);
    return (found != entry.glyphToSaeotKbdCp.end()) ? found->second : 0u;
}

uint32_t MacOSFreeTypeEngine::LookupSaeotSymbolCodepointForGlyph(uint64_t faceKey, uint32_t glyphIndex) {
    if (glyphIndex == 0) return 0;
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_faces.find(faceKey);
    if (it == m_faces.end() || !it->second || !it->second->ftFace) return 0;

    FontFaceEntry& entry = *it->second;
    if (!entry.saeotSymReverseMapBuilt) {
        entry.saeotSymReverseMapBuilt = true;
        // O(103) direct cmap lookup for Segoe UI Symbol (which Windows FontLink routes onto
        // 60 Nintendo PUA codepoints + 28 Apple Keyboard codepoints!)
        for (uint32_t cp : GetAllSaeotSymbolCodepoints()) {
            FT_UInt gidx = FT_Get_Char_Index(entry.ftFace, cp);
            if (gidx != 0) {
                entry.glyphToSaeotSymCp.emplace(static_cast<uint32_t>(gidx), cp);
            }
        }
    }

    auto found = entry.glyphToSaeotSymCp.find(glyphIndex);
    return (found != entry.glyphToSaeotSymCp.end()) ? found->second : 0u;
}

uint64_t MacOSFreeTypeEngine::EnsureSaeotSymbolsFallbackFace() {
    return EnsureFallbackSlotFace(kFbSaeotSymbols);
}

uint64_t MacOSFreeTypeEngine::EnsureSystemEmojiFace() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_systemEmojiProbed) {
            return m_systemEmojiFaceKey;
        }
        m_systemEmojiProbed = true;
    }

    // Priority order matching macOS quality (zero-copy file mapped -> 0 private RAM!):
    // 1. User-installed Apple Color Emoji (sbix)
    // 2. Windows 11 Segoe UI Emoji (Fluent 3D COLRv1 + COLRv0)
    // 3. User/System Noto Color Emoji / Twemoji
    std::vector<std::wstring> candidates;
    wchar_t localAppData[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, localAppData))) {
        std::wstring userFonts = std::wstring(localAppData) + L"\\Microsoft\\Windows\\Fonts\\";
        candidates.push_back(userFonts + L"AppleColorEmoji.ttf");
        candidates.push_back(userFonts + L"Apple Color Emoji.ttc");
        candidates.push_back(userFonts + L"Apple Color Emoji.ttf");
        candidates.push_back(userFonts + L"NotoColorEmoji.ttf");
        candidates.push_back(userFonts + L"TwemojiMozilla.ttf");
    }
    candidates.push_back(L"C:\\Windows\\Fonts\\AppleColorEmoji.ttf");
    candidates.push_back(L"C:\\Windows\\Fonts\\Apple Color Emoji.ttc");
    candidates.push_back(L"C:\\Windows\\Fonts\\seguiemj.ttf");
    candidates.push_back(L"C:\\Windows\\Fonts\\NotoColorEmoji.ttf");

    for (const auto& path : candidates) {
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
        uint64_t key = ComputeFontKeyHash(path.c_str(), path.size() * sizeof(wchar_t), 0xE3011F00ULL);
        if (RegisterOrGetFaceFromFile(key, path, 0)) {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_systemEmojiFaceKey = key;
            auto it = m_faces.find(key);
            if (it != m_faces.end() && it->second && it->second->ftFace && it->second->ftFace->family_name) {
                const char* fam = it->second->ftFace->family_name;
                int wlen = MultiByteToWideChar(CP_UTF8, 0, fam, -1, nullptr, 0);
                if (wlen > 1) {
                    std::wstring wfam(static_cast<size_t>(wlen - 1), L'\0');
                    MultiByteToWideChar(CP_UTF8, 0, fam, -1, wfam.data(), wlen);
                    m_systemEmojiFamilyName = std::move(wfam);
                }
            }
            return key;
        }
    }
    return 0;
}

uint64_t MacOSFreeTypeEngine::EnsureSegoeUiEmojiFace() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_segoeUiEmojiProbed) {
            return m_segoeUiEmojiFaceKey;
        }
        m_segoeUiEmojiProbed = true;
    }
    const std::wstring path = L"C:\\Windows\\Fonts\\seguiemj.ttf";
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return 0;
    uint64_t key = ComputeFontKeyHash(path.c_str(), path.size() * sizeof(wchar_t), 0xE3011F00ULL);
    if (RegisterOrGetFaceFromFile(key, path, 0)) {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_segoeUiEmojiFaceKey = key;
        return key;
    }
    return 0;
}

bool MacOSFreeTypeEngine::ShapeEmojiCluster(
    const wchar_t* utf16,
    size_t len,
    float ppemX,
    float ppemY,
    uint64_t& outFaceKey,
    std::vector<ShapedEmojiGlyph>& outGlyphs)
{
    outFaceKey = 0;
    outGlyphs.clear();
    if (!utf16 || len == 0) return false;

    const uint64_t primaryEmoji = EnsureSystemEmojiFace();
    std::wstring primaryFam;
    if (primaryEmoji != 0) {
        std::lock_guard<std::mutex> lock(m_mutex);
        primaryFam = m_systemEmojiFamilyName;
    }

    auto tryWithFace = [&](uint64_t fKey, const wchar_t* famName) -> bool {
        if (fKey == 0 || !famName || !famName[0]) return false;
        std::vector<ShapedEmojiGlyph> shaped;
        if (!ShapeEmojiClusterWithUniscribe(famName, utf16, len, ppemX, ppemY, shaped) || shaped.empty()) {
            return false;
        }
        const uint32_t glyphCount = GetFaceGlyphCount(fKey);
        if (glyphCount == 0) return false;
        for (const auto& g : shaped) {
            if (g.glyphIndex == 0 || g.glyphIndex >= glyphCount) return false;
        }
        outFaceKey = fKey;
        outGlyphs = std::move(shaped);
        return true;
    };

    if (!primaryFam.empty() && tryWithFace(primaryEmoji, primaryFam.c_str())) {
        return true;
    }
    if (_wcsicmp(primaryFam.c_str(), L"Segoe UI Emoji") != 0) {
        const uint64_t segoeEmoji = EnsureSegoeUiEmojiFace();
        if (tryWithFace(segoeEmoji, L"Segoe UI Emoji")) {
            return true;
        }
    }
    return false;
}

uint64_t MacOSFreeTypeEngine::EnsureFallbackSlotFace(FallbackSlot slot) {
    if (slot < 0 || slot >= kFbCount) return 0;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_fallbackProbed[slot]) {
            return m_fallbackFaceKeys[slot];
        }
        m_fallbackProbed[slot] = true;
    }

    if (slot == kFbSaeotSymbols) {
        const uint64_t symKey = 0x5AE0757B015F0001ULL;
        const std::wstring symPath = ResolveExistingSaeotSymbolsFontPath();
        if (!symPath.empty() && RegisterOrGetFaceFromFile(symKey, symPath, 0)) {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_fallbackFaceKeys[slot] = symKey;
            return symKey;
        }
        // Always works even inside sandboxed processes or standalone tests before disk materialization!
        const std::vector<uint8_t> embeddedSymbolsTtf = BuildSaeotSymbolsTtfBuffer();
        if (!embeddedSymbolsTtf.empty() &&
            RegisterOrGetFaceFromMemory(symKey, embeddedSymbolsTtf.data(), embeddedSymbolsTtf.size(), 0)) {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_fallbackFaceKeys[slot] = symKey;
            return symKey;
        }
        return 0;
    }

    const wchar_t* primaryPath = nullptr;
    const wchar_t* altPath     = nullptr;
    switch (slot) {
        case kFbMalgun:        primaryPath = L"C:\\Windows\\Fonts\\malgun.ttf";   break;
        case kFbYaHei:         primaryPath = L"C:\\Windows\\Fonts\\msyh.ttc";     break;
        case kFbJhengHei:      primaryPath = L"C:\\Windows\\Fonts\\msjh.ttc";     break;
        case kFbYuGothic:      primaryPath = L"C:\\Windows\\Fonts\\YuGothR.ttc";  altPath = L"C:\\Windows\\Fonts\\meiryo.ttc"; break;
        case kFbSimSun:        primaryPath = L"C:\\Windows\\Fonts\\simsun.ttc";   altPath = L"C:\\Windows\\Fonts\\msgothic.ttc"; break;
        case kFbSegoeUI:       primaryPath = L"C:\\Windows\\Fonts\\segoeui.ttf";  break;
        case kFbSegoeUISymbol: primaryPath = L"C:\\Windows\\Fonts\\seguisym.ttf"; break;
        case kFbNirmala:       primaryPath = L"C:\\Windows\\Fonts\\Nirmala.ttc";  altPath = L"C:\\Windows\\Fonts\\Nirmala.ttf"; break;
        case kFbLeelawadee:    primaryPath = L"C:\\Windows\\Fonts\\LeelawUI.ttf"; break;
        default:               return 0;
    }

    const wchar_t* paths[2] = { primaryPath, altPath };
    for (const wchar_t* p : paths) {
        if (!p || GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES) continue;
        uint64_t key = ComputeFontKeyHash(p, wcslen(p) * sizeof(wchar_t), 0xC1CF411B0ULL ^ static_cast<uint64_t>(slot));
        if (RegisterOrGetFaceFromFile(key, p, 0)) {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_fallbackFaceKeys[slot] = key;
            return key;
        }
    }
    return 0;
}

bool MacOSFreeTypeEngine::ResolveSystemFallbackGlyph(
    uint32_t codepoint,
    uint8_t charsetHint,
    uint64_t excludeFaceKey,
    uint64_t& outFaceKey,
    uint32_t& outGlyphIndex)
{
    outFaceKey = 0;
    outGlyphIndex = 0;
    if (codepoint < 0x20u) return false;

    FallbackSlot order[kFbCount]{};
    int count = 0;
    auto push = [&](FallbackSlot s) {
        if (count < kFbCount) order[count++] = s;
    };

    if (codepoint < 0x80u) {
        // Basic Latin / ASCII missing from a non-Latin or display replacement font:
        // fall back cleanly to authentic Windows UI Latin defaults!
        push(kFbSegoeUI); push(kFbMalgun); push(kFbYuGothic); push(kFbYaHei); push(kFbJhengHei); push(kFbSimSun);
        for (int i = 0; i < count; ++i) {
            uint64_t fk = EnsureFallbackSlotFace(order[i]);
            if (fk == 0 || fk == excludeFaceKey) continue;
            uint32_t gid = GetGlyphIndex(fk, codepoint);
            if (gid != 0) {
                outFaceKey = fk;
                outGlyphIndex = gid;
                return true;
            }
        }
        return false;
    }

    // Prioritize built-in "Saeot Symbols" (Apple Logo, Apple Keyboard, Nintendo Buttons, Linux Tux)
    // whenever the primary font lacks a supported symbol codepoint!
    if (IsSaeotSymbolCodepoint(codepoint)) {
        push(kFbSaeotSymbols);
    } else if (IsEmojiCodepoint(codepoint) && GetConfig().enableColorEmoji != 0) {
        // Always prefer full-color system emoji font (Apple Color Emoji / Segoe UI Emoji) BEFORE
        // monochrome Segoe UI Symbol / CJK fallbacks so missing-region system-default fallback
        // never downgrades color emojis to monochrome outlines or tofu boxes!
        uint64_t emFace = EnsureSystemEmojiFace();
        if (emFace != 0 && emFace != excludeFaceKey) {
            uint32_t emGid = GetGlyphIndex(emFace, codepoint);
            if (emGid != 0 && HasColorGlyph(emFace, emGid)) {
                outFaceKey = emFace;
                outGlyphIndex = emGid;
                return true;
            }
        }
    }

    switch (charsetHint) {
        case GB2312_CHARSET: // Simplified Chinese (134)
            push(kFbYaHei); push(kFbSimSun); push(kFbJhengHei); push(kFbMalgun); push(kFbYuGothic); push(kFbSegoeUI); push(kFbSegoeUISymbol);
            break;
        case CHINESEBIG5_CHARSET: // Traditional Chinese (136)
            push(kFbJhengHei); push(kFbYaHei); push(kFbSimSun); push(kFbMalgun); push(kFbYuGothic); push(kFbSegoeUI); push(kFbSegoeUISymbol);
            break;
        case SHIFTJIS_CHARSET: // Japanese (128)
            push(kFbYuGothic); push(kFbMalgun); push(kFbYaHei); push(kFbJhengHei); push(kFbSimSun); push(kFbSegoeUI); push(kFbSegoeUISymbol);
            break;
        case THAI_CHARSET: // Thai (222)
            push(kFbLeelawadee); push(kFbSegoeUI); push(kFbNirmala); push(kFbSegoeUISymbol);
            break;
        case ARABIC_CHARSET:
        case HEBREW_CHARSET:
        case GREEK_CHARSET:
        case RUSSIAN_CHARSET:
        case TURKISH_CHARSET:
        case VIETNAMESE_CHARSET:
        case EASTEUROPE_CHARSET:
        case BALTIC_CHARSET:
            push(kFbSegoeUI); push(kFbNirmala); push(kFbMalgun); push(kFbYaHei); push(kFbSegoeUISymbol);
            break;
        default: { // HANGEUL_CHARSET / DEFAULT_CHARSET / ANSI_CHARSET — prioritize script-authentic OS fallback!
            FontUnicodeRegion regs[3]{};
            const size_t nReg = GetCandidateRegionsForCodepoint(codepoint, nullptr, regs);
            if (nReg > 0) {
                switch (regs[0]) {
                    case FontUnicodeRegion::JapaneseKana:
                    case FontUnicodeRegion::CjkKanjiJp:
                        push(kFbYuGothic); push(kFbMalgun); push(kFbYaHei); push(kFbJhengHei); push(kFbSimSun); push(kFbSegoeUI); push(kFbSegoeUISymbol);
                        break;
                    case FontUnicodeRegion::CjkHanziSc:
                        push(kFbYaHei); push(kFbSimSun); push(kFbJhengHei); push(kFbMalgun); push(kFbYuGothic); push(kFbSegoeUI); push(kFbSegoeUISymbol);
                        break;
                    case FontUnicodeRegion::Thai:
                        push(kFbLeelawadee); push(kFbSegoeUI); push(kFbNirmala); push(kFbSegoeUISymbol);
                        break;
                    case FontUnicodeRegion::Devanagari:
                        push(kFbNirmala); push(kFbSegoeUI); push(kFbSegoeUISymbol);
                        break;
                    case FontUnicodeRegion::LatinExtended:
                    case FontUnicodeRegion::Vietnamese:
                    case FontUnicodeRegion::Greek:
                    case FontUnicodeRegion::Cyrillic:
                    case FontUnicodeRegion::Hebrew:
                    case FontUnicodeRegion::Arabic:
                        push(kFbSegoeUI); push(kFbNirmala); push(kFbMalgun); push(kFbYaHei); push(kFbSegoeUISymbol);
                        break;
                    default:
                        push(kFbMalgun); push(kFbYaHei); push(kFbJhengHei); push(kFbYuGothic);
                        push(kFbSimSun); push(kFbSegoeUI); push(kFbSegoeUISymbol); push(kFbNirmala); push(kFbLeelawadee);
                        break;
                }
            } else {
                push(kFbMalgun); push(kFbYaHei); push(kFbJhengHei); push(kFbYuGothic);
                push(kFbSimSun); push(kFbSegoeUI); push(kFbSegoeUISymbol); push(kFbNirmala); push(kFbLeelawadee);
            }
            break;
        }
    }

    for (int i = 0; i < count; ++i) {
        uint64_t fk = EnsureFallbackSlotFace(order[i]);
        if (fk == 0 || fk == excludeFaceKey) continue;
        uint32_t gid = GetGlyphIndex(fk, codepoint);
        if (gid != 0) {
            outFaceKey = fk;
            outGlyphIndex = gid;
            return true;
        }
    }
    if (!IsSaeotSymbolCodepoint(codepoint) && IsEmojiCodepoint(codepoint)) {
        uint64_t emFace = EnsureSystemEmojiFace();
        if (emFace != 0 && emFace != excludeFaceKey) {
            uint32_t emGid = GetGlyphIndex(emFace, codepoint);
            if (emGid != 0) {
                outFaceKey = emFace;
                outGlyphIndex = emGid;
                return true;
            }
        }
    }
    return false;
}

uint64_t MacOSFreeTypeEngine::EnsureNamedInstalledFace(const std::wstring& fontFamilyName) {
    std::wstring trimmed = TrimFontName(fontFamilyName);
    if (trimmed.empty()) return 0;

    std::wstring keyLow = trimmed;
    for (wchar_t& ch : keyLow) ch = static_cast<wchar_t>(std::towlower(ch));

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_namedFallbackFaces.find(keyLow);
        if (it != m_namedFallbackFaces.end()) {
            if (it->second == 0) return 0;
            if (m_faces.find(it->second) != m_faces.end()) {
                return it->second;
            }
        }
    }

    uint64_t loadedKey = 0;

    // Path 1: Zero-copy file mapping via DirectWrite local font file path + TTC sub-face index
    // Always hold an explicit per-call LoadLibraryW reference to eliminate multithreaded unload races.
    using FnDWriteCreateFactory = HRESULT(WINAPI*)(DWRITE_FACTORY_TYPE, REFIID, IUnknown**);
    HMODULE hDw = LoadLibraryW(L"dwrite.dll");
    if (hDw) {
        auto pCreate = reinterpret_cast<FnDWriteCreateFactory>(GetProcAddress(hDw, "DWriteCreateFactory"));
        if (pCreate) {
            IUnknown* unk = nullptr;
            if (SUCCEEDED(pCreate(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory), &unk)) && unk) {
                IDWriteFactory* fac = nullptr;
                if (SUCCEEDED(unk->QueryInterface(__uuidof(IDWriteFactory), reinterpret_cast<void**>(&fac))) && fac) {
                    IDWriteFontCollection* sysCol = nullptr;
                    if (SUCCEEDED(fac->GetSystemFontCollection(&sysCol, FALSE)) && sysCol) {
                        auto familyMatchesName = [&](IDWriteFontFamily* fam) -> bool {
                            if (!fam) return false;
                            IDWriteLocalizedStrings* names = nullptr;
                            if (FAILED(fam->GetFamilyNames(&names)) || !names) return false;
                            bool match = false;
                            const UINT32 nc = names->GetCount();
                            for (UINT32 ni = 0; ni < nc; ++ni) {
                                UINT32 nlen = 0;
                                if (SUCCEEDED(names->GetStringLength(ni, &nlen)) && nlen > 0 && nlen < 128u) {
                                    std::wstring nm(nlen + 1u, L'\0');
                                    if (SUCCEEDED(names->GetString(ni, nm.data(), nlen + 1u))) {
                                        nm.resize(nlen);
                                        if (AreSameFontFamilyByAlias(nm, trimmed)) {
                                            match = true;
                                            break;
                                        }
                                    }
                                }
                            }
                            names->Release();
                            return match;
                        };

                        IDWriteFontFamily* fam = nullptr;
                        UINT32 idx = 0;
                        BOOL exists = FALSE;
                        if (SUCCEEDED(sysCol->FindFamilyName(trimmed.c_str(), &idx, &exists)) && exists) {
                            if (SUCCEEDED(sysCol->GetFontFamily(idx, &fam)) && fam) {
                                // Guard against any active FindFamilyName substitution hook redirecting
                                // an original fallback font back into the substituted target font!
                                if (!familyMatchesName(fam)) {
                                    fam->Release();
                                    fam = nullptr;
                                }
                            }
                        }
                        if (!fam) {
                            const UINT32 totalFams = sysCol->GetFontFamilyCount();
                            for (UINT32 fi = 0; fi < totalFams; ++fi) {
                                IDWriteFontFamily* candFam = nullptr;
                                if (SUCCEEDED(sysCol->GetFontFamily(fi, &candFam)) && candFam) {
                                    if (familyMatchesName(candFam)) {
                                        fam = candFam;
                                        break;
                                    }
                                    candFam->Release();
                                }
                            }
                        }
                        if (fam) {
                            IDWriteFont* font = nullptr;
                            if (FAILED(fam->GetFirstMatchingFont(
                                    DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font)) || !font) {
                                if (fam->GetFontCount() > 0) fam->GetFont(0, &font);
                            }
                            if (font) {
                                IDWriteFontFace* face = nullptr;
                                if (SUCCEEDED(font->CreateFontFace(&face)) && face) {
                                    UINT32 fileCount = 0;
                                    if (SUCCEEDED(face->GetFiles(&fileCount, nullptr)) && fileCount == 1u) {
                                        IDWriteFontFile* file = nullptr;
                                        if (SUCCEEDED(face->GetFiles(&fileCount, &file)) && file) {
                                            const void* refKey = nullptr;
                                            UINT32 refKeySize = 0;
                                            IDWriteFontFileLoader* loader = nullptr;
                                            if (SUCCEEDED(file->GetReferenceKey(&refKey, &refKeySize)) && refKey &&
                                                SUCCEEDED(file->GetLoader(&loader)) && loader) {
                                                IDWriteLocalFontFileLoader* local = nullptr;
                                                if (SUCCEEDED(loader->QueryInterface(__uuidof(IDWriteLocalFontFileLoader),
                                                        reinterpret_cast<void**>(&local))) && local) {
                                                    UINT32 pathLen = 0;
                                                    if (SUCCEEDED(local->GetFilePathLengthFromKey(refKey, refKeySize, &pathLen)) &&
                                                        pathLen > 0 && pathLen < 2048u) {
                                                        std::wstring path(pathLen + 1u, L'\0');
                                                        if (SUCCEEDED(local->GetFilePathFromKey(refKey, refKeySize, path.data(), pathLen + 1u))) {
                                                            path.resize(wcslen(path.c_str()));
                                                            const int32_t subIdx = static_cast<int32_t>(face->GetIndex());
                                                            const uint64_t fKey = ComputeFontKeyHash(
                                                                path.c_str(), path.size() * sizeof(wchar_t),
                                                                0xFB001234ULL ^ static_cast<uint64_t>(subIdx));
                                                            if (RegisterOrGetFaceFromFile(fKey, path, subIdx)) {
                                                                loadedKey = fKey;
                                                            }
                                                        }
                                                    }
                                                    local->Release();
                                                }
                                                loader->Release();
                                            }
                                            file->Release();
                                        }
                                    }
                                    face->Release();
                                }
                                font->Release();
                            }
                            fam->Release();
                        }
                        sysCol->Release();
                    }
                    fac->Release();
                }
                unk->Release();
            }
        }
        FreeLibrary(hDw);
    }

    // Path 2: GDI Win32 sub-family fallback (e.g. "Noto Sans KR Medium", "NanumSquare Bold")
    if (loadedKey == 0) {
        HDC dc = CreateCompatibleDC(nullptr);
        if (dc) {
            LOGFONTW lf{};
            lf.lfHeight = -16;
            lf.lfCharSet = DEFAULT_CHARSET;
            lf.lfOutPrecision = OUT_TT_PRECIS;
            wcsncpy_s(lf.lfFaceName, trimmed.c_str(), _TRUNCATE);
            HFONT hf = CreateFontIndirectW(&lf);
            if (hf) {
                HGDIOBJ old = SelectObject(dc, hf);
                wchar_t actual[LF_FACESIZE]{};
                if (GetTextFaceW(dc, LF_FACESIZE, actual) > 0 && AreSameFontFamilyByAlias(actual, trimmed)) {
                    constexpr DWORD kTagTtcf = 0x66637474u;
                    DWORD tag = kTagTtcf;
                    DWORD sz = GetFontData(dc, tag, 0, nullptr, 0);
                    if (sz == GDI_ERROR || sz < 16) {
                        tag = 0;
                        sz = GetFontData(dc, 0, 0, nullptr, 0);
                    }
                    if (sz != GDI_ERROR && sz >= 16 && sz <= 64u * 1024u * 1024u) {
                        std::vector<uint8_t> bytes(sz);
                        if (GetFontData(dc, tag, 0, bytes.data(), sz) == sz) {
                            uint8_t head54[54]{};
                            const bool hasHead = (GetFontData(dc, 0x64616568u, 0, head54, sizeof(head54)) == sizeof(head54));
                            const uint64_t fKey = ComputeFontKeyHash(
                                keyLow.c_str(), keyLow.size() * sizeof(wchar_t), 0xFB005678ULL);
                            if (RegisterOrGetFaceFromMemory(
                                    fKey, bytes.data(), bytes.size(), (tag == kTagTtcf) ? -1 : 0,
                                    trimmed.c_str(), false, false, hasHead ? head54 : nullptr)) {
                                loadedKey = fKey;
                            }
                        }
                    }
                }
                SelectObject(dc, old);
                DeleteObject(hf);
            }
            DeleteDC(dc);
        }
    }

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_namedFallbackFaces.size() > 64) {
            m_namedFallbackFaces.clear();
        }
        m_namedFallbackFaces[keyLow] = loadedKey;
    }
    return loadedKey;
}

bool MacOSFreeTypeEngine::ResolveNamedFallbackGlyph(
    const std::wstring& fontFamilyName,
    uint32_t codepoint,
    uint64_t excludeFaceKey,
    uint64_t& outFaceKey,
    uint32_t& outGlyphIndex)
{
    outFaceKey = 0;
    outGlyphIndex = 0;
    if (fontFamilyName.empty() || codepoint == 0) return false;
    uint64_t fk = EnsureNamedInstalledFace(fontFamilyName);
    if (fk == 0 || fk == excludeFaceKey) return false;
    uint32_t gid = GetGlyphIndex(fk, codepoint);
    if (gid != 0) {
        outFaceKey = fk;
        outGlyphIndex = gid;
        return true;
    }
    return false;
}

bool MacOSFreeTypeEngine::ResolvePolicyExplicitRegionOverrideGlyph(
    const RuntimeFontSubPolicy& policy,
    uint32_t codepoint,
    const wchar_t* localeName,
    uint64_t primaryFaceKey,
    uint64_t& outFaceKey,
    uint32_t& outGlyphIndex)
{
    outFaceKey = 0;
    outGlyphIndex = 0;
    if (!policy.hasPolicy || !policy.HasAnyRegionFallback() || codepoint < 0x20u) {
        return false;
    }
    if (IsSaeotSymbolCodepoint(codepoint) || IsEmojiCodepoint(codepoint)) {
        return false;
    }
    FontUnicodeRegion regs[3]{};
    const size_t nReg = GetCandidateRegionsForCodepoint(codepoint, localeName, regs);
    for (size_t i = 0; i < nReg; ++i) {
        const size_t ri = static_cast<size_t>(regs[i]);
        if (ri < kFontUnicodeRegionCount && !policy.regionFallbackFont[ri].empty() &&
            !AreSameFontFamilyByAlias(policy.regionFallbackFont[ri], policy.targetFont)) {
            if (ResolveNamedFallbackGlyph(policy.regionFallbackFont[ri], codepoint, primaryFaceKey, outFaceKey, outGlyphIndex)) {
                return true;
            }
        }
    }
    return false;
}

bool MacOSFreeTypeEngine::ResolvePolicyFallbackGlyph(
    const RuntimeFontSubPolicy& policy,
    uint32_t codepoint,
    const wchar_t* localeName,
    uint8_t charsetHint,
    uint64_t excludeFaceKey,
    uint64_t& outFaceKey,
    uint32_t& outGlyphIndex,
    bool& outSuppressedByPolicy)
{
    outFaceKey = 0;
    outGlyphIndex = 0;
    outSuppressedByPolicy = false;

    // Always honor Saeot Symbols (independent global feature)
    if (IsSaeotSymbolCodepoint(codepoint)) {
        uint64_t symFace = EnsureSaeotSymbolsFallbackFace();
        if (symFace != 0 && symFace != excludeFaceKey) {
            uint32_t sg = GetGlyphIndex(symFace, codepoint);
            if (sg != 0) {
                outFaceKey = symFace;
                outGlyphIndex = sg;
                return true;
            }
        }
    } else if (IsEmojiCodepoint(codepoint)) {
        // Always honor Color Emojis (independent global feature, just like Saeot Symbols):
        // even when a substitution rule pairs a monochrome SymbolsPunct companion font or sets
        // `fallbackToSystemDefault == false`, color emojis MUST always resolve to the system emoji font!
        uint64_t emFace = EnsureSystemEmojiFace();
        if (emFace != 0 && emFace != excludeFaceKey) {
            uint32_t emGid = GetGlyphIndex(emFace, codepoint);
            if (emGid != 0 && (HasColorGlyph(emFace, emGid) || codepoint >= 0x1F000u)) {
                outFaceKey = emFace;
                outGlyphIndex = emGid;
                return true;
            }
        }
    }

    // 1. Check explicitly configured per-region companion fallback font(s)
    FontUnicodeRegion regs[3]{};
    const size_t nReg = GetCandidateRegionsForCodepoint(codepoint, localeName, regs);
    for (size_t i = 0; i < nReg; ++i) {
        const size_t ri = static_cast<size_t>(regs[i]);
        if (ri < kFontUnicodeRegionCount && !policy.regionFallbackFont[ri].empty()) {
            if (ResolveNamedFallbackGlyph(policy.regionFallbackFont[ri], codepoint, excludeFaceKey, outFaceKey, outGlyphIndex)) {
                return true;
            }
        }
    }

    // 2. No paired companion fallback covered this codepoint -> honor `fallbackToSystemDefault`!
    if (!policy.fallbackToSystemDefault) {
        outSuppressedByPolicy = true;
        return false;
    }

    // 3. System-default fallback enabled:
    //    3A. ALWAYS try the exact pre-substitution original installed source font(s) FIRST
    //        (works for both ASCII and non-ASCII!) so missing ranges render in the original font!
    //    3B. Then fall back to authentic script-aware Windows OS system fallback fonts!
    for (const auto& srcFont : policy.originalInstalledSources) {
        if (ResolveNamedFallbackGlyph(srcFont, codepoint, excludeFaceKey, outFaceKey, outGlyphIndex)) {
            return true;
        }
    }
    if (codepoint >= 0x20u && ResolveSystemFallbackGlyph(codepoint, charsetHint, excludeFaceKey, outFaceKey, outGlyphIndex)) {
        return true;
    }
    return false;
}

uint64_t MacOSFreeTypeEngine::EnsureSystemCjkFallbackFace() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_systemCjkProbed) {
            return m_systemCjkFaceKey;
        }
        m_systemCjkProbed = true;
    }

    const FallbackSlot order[] = { kFbMalgun, kFbYuGothic, kFbYaHei, kFbSegoeUI };
    for (FallbackSlot s : order) {
        uint64_t key = EnsureFallbackSlotFace(s);
        if (key != 0) {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_systemCjkFaceKey = key;
            return key;
        }
    }
    return 0;
}

bool MacOSFreeTypeEngine::LoadFaceFromFile(uint64_t faceKey, const std::wstring& filePath, int32_t faceIndex) {
    // Zero-copy OS file mapping (falls back to stream read only if mapping fails)
    if (RegisterOrGetFaceFromFile(faceKey, filePath, faceIndex)) {
        return true;
    }
    std::ifstream ifs(filePath, std::ios::binary | std::ios::ate);
    if (!ifs.is_open()) return false;
    std::streamsize sz = ifs.tellg();
    if (sz <= 0 || sz > 64 * 1024 * 1024) return false;
    ifs.seekg(0, std::ios::beg);
    std::vector<uint8_t> bytes(static_cast<size_t>(sz));
    if (!ifs.read(reinterpret_cast<char*>(bytes.data()), sz)) return false;

    return RegisterOrGetFaceFromMemory(faceKey, bytes.data(), bytes.size(), faceIndex);
}

uint32_t MacOSFreeTypeEngine::GetGlyphIndex(uint64_t faceKey, uint32_t codepoint) {
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_faces.find(faceKey);
    if (it == m_faces.end() || !it->second || !it->second->ftFace) return 0;
    FT_Face face = it->second->ftFace;
    FT_UInt idx = FT_Get_Char_Index(face, codepoint);
    if (idx == 0 && face->charmap && face->charmap->encoding == FT_ENCODING_MS_SYMBOL && codepoint <= 0xFFu) {
        idx = FT_Get_Char_Index(face, 0xF000u + codepoint);
    }
    return idx;
}

int32_t MacOSFreeTypeEngine::GetKerning26_6(uint64_t faceKey, uint32_t leftGlyph, uint32_t rightGlyph, float ppemX, float ppemY) {
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_faces.find(faceKey);
    if (it == m_faces.end() || !it->second || !it->second->ftFace) return 0;

    FT_Face face = it->second->ftFace;
    if (!FT_HAS_KERNING(face)) return 0;

    FT_F26Dot6 szX = static_cast<FT_F26Dot6>(std::lround(ppemX * 64.0f));
    FT_F26Dot6 szY = static_cast<FT_F26Dot6>(std::lround(ppemY * 64.0f));
    FT_Set_Char_Size(face, szX, szY, 72, 72);

    FT_Vector kern{};
    if (FT_Get_Kerning(face, leftGlyph, rightGlyph, FT_KERNING_UNFITTED, &kern) == 0) {
        return static_cast<int32_t>(kern.x);
    }
    return 0;
}

bool MacOSFreeTypeEngine::GetFaceMetricsPixels(uint64_t faceKey, float ppemY, float& outAscent, float& outDescent, float& outLineHeight) {
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_faces.find(faceKey);
    if (it == m_faces.end() || !it->second || !it->second->ftFace) return false;

    FT_Face face = it->second->ftFace;
    if (face->units_per_EM == 0) return false;

    float scale = ppemY / static_cast<float>(face->units_per_EM);
    outAscent     = static_cast<float>(face->ascender) * scale;
    outDescent    = static_cast<float>(-face->descender) * scale;
    outLineHeight = static_cast<float>(face->height) * scale;
    return true;
}

float MacOSFreeTypeEngine::GetFaceNaturalAvgWidthPixels(uint64_t faceKey, float ppemY) {
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_faces.find(faceKey);
    if (it == m_faces.end() || !it->second || !it->second->ftFace) return 0.0f;

    FT_Face face = it->second->ftFace;
    if (face->units_per_EM == 0) return 0.0f;

    const TT_OS2* os2 = static_cast<const TT_OS2*>(FT_Get_Sfnt_Table(face, FT_SFNT_OS2));
    if (os2 && os2->xAvgCharWidth > 0) {
        return static_cast<float>(os2->xAvgCharWidth) * (ppemY / static_cast<float>(face->units_per_EM));
    }
    return ppemY * 0.5f;
}

bool MacOSFreeTypeEngine::MeasureFaceNaturalAdvances(
    uint64_t faceKey,
    float ppemY,
    const uint32_t* codepoints,
    size_t count,
    float* outAdvancesPx)
{
    if (!codepoints || !outAdvancesPx || count == 0 || ppemY < 1.0f) return false;
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_faces.find(faceKey);
    if (it == m_faces.end() || !it->second || !it->second->ftFace) return false;

    FT_Face face = it->second->ftFace;
    FT_F26Dot6 qPpem = static_cast<FT_F26Dot6>(std::lround(ppemY * 64.0f));
    if (qPpem < 64 || FT_Set_Char_Size(face, qPpem, qPpem, 72, 72) != 0) {
        return false;
    }

    bool anyOk = false;
    const FT_Int32 loadFlags = FT_LOAD_NO_BITMAP | FT_LOAD_NO_HINTING | FT_LOAD_NO_AUTOHINT;
    for (size_t i = 0; i < count; ++i) {
        outAdvancesPx[i] = 0.0f;
        FT_UInt gid = FT_Get_Char_Index(face, codepoints[i]);
        if (gid == 0 && face->charmap && face->charmap->encoding == FT_ENCODING_MS_SYMBOL && codepoints[i] <= 0xFFu) {
            gid = FT_Get_Char_Index(face, 0xF000u + codepoints[i]);
        }
        if (gid == 0) continue;
        if (FT_Load_Glyph(face, gid, loadFlags) == 0 && face->glyph && face->glyph->advance.x > 0) {
            outAdvancesPx[i] = static_cast<float>(face->glyph->advance.x) / 64.0f;
            anyOk = true;
        }
    }
    return anyOk;
}

void MacOSFreeTypeEngine::InsertGlyphCacheEntry(
    const GlyphCacheKey& key,
    const std::shared_ptr<const CachedGlyph>& glyph,
    uint64_t expectedEpoch)
{
    if (!glyph) return;
    ScopedSrwExclusive cacheLock(m_glyphCacheLock);
    if (m_cacheEpoch.load(std::memory_order_relaxed) != expectedEpoch) {
        return;
    }

    if (m_glyphMap.find(key) == m_glyphMap.end() && m_glyphMap.size() >= m_maxCachedGlyphs) {
        // Amortized ~12.5% batch eviction by oldest access timestamp so high-DPI multi-monitor
        // workloads never thrash on per-glyph std::list mutex splices!
        const size_t evictBatch = std::max<size_t>(1u, m_maxCachedGlyphs / 8u);
        const size_t targetSize = (m_maxCachedGlyphs > evictBatch) ? (m_maxCachedGlyphs - evictBatch) : 0u;
        const size_t evictCount = (m_glyphMap.size() > targetSize)
            ? std::min<size_t>(m_glyphMap.size(), m_glyphMap.size() - targetSize)
            : 1u;

        std::vector<std::pair<uint64_t, GlyphCacheKey>> entries;
        entries.reserve(m_glyphMap.size());
        for (const auto& kv : m_glyphMap) {
            entries.emplace_back(kv.second.lastAccessStamp.load(std::memory_order_relaxed), kv.first);
        }
        if (evictCount < entries.size()) {
            std::nth_element(
                entries.begin(),
                entries.begin() + static_cast<ptrdiff_t>(evictCount),
                entries.end(),
                [](const auto& a, const auto& b) { return a.first < b.first; });
        }
        const size_t toErase = std::min(evictCount, entries.size());
        int64_t evictedBytes = 0;
        for (size_t i = 0; i < toErase; ++i) {
            auto eit = m_glyphMap.find(entries[i].second);
            if (eit != m_glyphMap.end()) {
                if (eit->second.glyph) {
                    evictedBytes += static_cast<int64_t>(sizeof(GlyphCacheKey) + sizeof(CachedGlyph) + eit->second.glyph->pixels.capacity());
                }
                m_glyphMap.erase(eit);
            }
        }
        if (evictedBytes > 0) {
            int64_t curGl = m_trackedGlyphCacheBytes.load(std::memory_order_relaxed) - evictedBytes;
            m_trackedGlyphCacheBytes.store(curGl > 0 ? curGl : 0, std::memory_order_relaxed);
        }
    }

    const int64_t newEntryBytes = static_cast<int64_t>(sizeof(GlyphCacheKey) + sizeof(CachedGlyph) + glyph->pixels.capacity());
    auto prevIt = m_glyphMap.find(key);
    int64_t prevEntryBytes = 0;
    if (prevIt != m_glyphMap.end() && prevIt->second.glyph) {
        prevEntryBytes = static_cast<int64_t>(sizeof(GlyphCacheKey) + sizeof(CachedGlyph) + prevIt->second.glyph->pixels.capacity());
    }
    const uint64_t stamp = (GetTickCount64() << 20) | ((++m_insertSeq) & 0xFFFFFu);
    m_glyphMap.insert_or_assign(key, GlyphCacheSlot(glyph, stamp));
    int64_t nextGl = m_trackedGlyphCacheBytes.load(std::memory_order_relaxed) + (newEntryBytes - prevEntryBytes);
    if (nextGl < 0) nextGl = 0;
    m_trackedGlyphCacheBytes.store(nextGl, std::memory_order_relaxed);
}

std::shared_ptr<const CachedGlyph> MacOSFreeTypeEngine::RasterizeGlyph(
    uint64_t faceKey,
    uint32_t glyphIndex,
    float ppemX,
    float ppemY,
    float fractionalX,
    uint32_t synthFlags,
    bool allowColor,
    uint8_t fgR, uint8_t fgG, uint8_t fgB,
    float fractionalY,
    float skewX)
{
    // Fast Path 1: 100% concurrent shared-read glyph cache lookup (ZERO m_mutex contention across all P/E cores!).
    // On a hit, reads KUSER_SHARED_DATA (~1.5ns) and skips dirty writes unless the 15ms tick bucket changed,
    // keeping cache lines in clean Shared MESI state across 20+ hardware threads.
    {
        ScopedSrwShared cacheLock(m_glyphCacheLock);
        auto metaIt = m_faceCacheMeta.find(faceKey);
        if (metaIt == m_faceCacheMeta.end()) {
            return nullptr;
        }
        PreparedGlyphKey pk{};
        if (!PrepareGlyphCacheKey(
                m_cacheConfig, faceKey, glyphIndex, metaIt->second.isColorFont,
                ppemX, ppemY, fractionalX, fractionalY, synthFlags, allowColor, skewX, pk)) {
            return nullptr;
        }
        auto mapIt = m_glyphMap.find(pk.key);
        if (mapIt != m_glyphMap.end()) {
            const uint64_t nowTick = GetTickCount64();
            const uint64_t nowBucket = nowTick << 20;
            const uint64_t prevStamp = mapIt->second.lastAccessStamp.load(std::memory_order_relaxed);
            if ((prevStamp & ~0xFFFFFULL) != nowBucket) {
                mapIt->second.lastAccessStamp.store(nowBucket | (prevStamp & 0xFFFFFULL), std::memory_order_relaxed);
            }
            if (metaIt->second.lastUseTick.load(std::memory_order_relaxed) != nowTick) {
                metaIt->second.lastUseTick.store(nowTick, std::memory_order_relaxed);
            }
            PerfTelemetryRecordGlyphHitBatched();
            return mapIt->second.glyph;
        }
    }

    // Slow Path 2: Cache miss -> serialize FreeType rasterization under m_mutex, then release m_mutex
    // before acquiring exclusive m_glyphCacheLock for insertion.
    LARGE_INTEGER qpcStart{};
    QueryPerformanceCounter(&qpcStart);
    PreparedGlyphKey pk{};
    uint64_t epochBefore = 0;
    std::shared_ptr<const CachedGlyph> result;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto faceIt = m_faces.find(faceKey);
        if (faceIt == m_faces.end() || !faceIt->second || !faceIt->second->ftFace) {
            return nullptr;
        }

        const bool faceIsColor = faceIt->second->isColorFont;
        const bool faceHasEbdt = faceIt->second->hasEmbeddedBitmaps;
        if (!PrepareGlyphCacheKey(
                m_config, faceKey, glyphIndex, faceIsColor,
                ppemX, ppemY, fractionalX, fractionalY, synthFlags, allowColor, skewX, pk)) {
            return nullptr;
        }

        // Deduplicate concurrent misses for the exact same glyph (strict lock order: m_mutex -> shared m_glyphCacheLock).
        {
            ScopedSrwShared cacheLock(m_glyphCacheLock);
            auto mapIt = m_glyphMap.find(pk.key);
            if (mapIt != m_glyphMap.end()) {
                return mapIt->second.glyph;
            }
        }

        epochBefore = m_cacheEpoch.load(std::memory_order_acquire);
        faceIt->second->lastUseSerial = ++m_faceUseCounter;

        const float avgPpem = 0.5f * (ppemX + ppemY);
        FT_Face face = faceIt->second->ftFace;
        // Set scalable char size (bitmap-only sbix/CBDT fonts may fail FT_Set_Char_Size, which is fine!)
        FT_Error sizeErr = FT_Set_Char_Size(face, static_cast<FT_F26Dot6>(pk.qPpemX), static_cast<FT_F26Dot6>(pk.qPpemY), 72, 72);

        // macOS-grade Color Emoji Path (COLRv1 gradients -> COLRv0 layers -> Apple sbix PNG -> CBDT)
        if (pk.wantColor) {
            if (auto colorGlyph = RasterizeColorEmojiGlyph(m_ftLib, face, glyphIndex, ppemX, ppemY, fgR, fgG, fgB)) {
                result = std::move(colorGlyph);
            }
        }

        // Optional EBDT / bdat Embedded Bitmap Strike Path:
        // Only used when the user explicitly turns OFF IgnoreEmbeddedBitmaps (0).
        // When IgnoreEmbeddedBitmaps == 1 (default), EBDT is completely bypassed via FT_LOAD_NO_BITMAP
        // so CJK/legacy system fonts (Gulim/Dotum/Batang/MS Gothic/SimSun) render smooth macOS outlines!
        if (!result && !pk.ignoreEbdt && !faceIsColor && faceHasEbdt && face->num_fixed_sizes > 0 &&
            pk.skewQuant == 0 && (synthFlags & kSynthOblique) == 0) {
            int bestStrike = -1;
            float bestDiff = 0.76f;
            for (FT_Int s = 0; s < face->num_fixed_sizes; ++s) {
                const FT_Bitmap_Size& bs = face->available_sizes[s];
                const float sy = (bs.y_ppem > 0) ? (static_cast<float>(bs.y_ppem) / 64.0f) : static_cast<float>(bs.height);
                const float sx = (bs.x_ppem > 0) ? (static_cast<float>(bs.x_ppem) / 64.0f) : sy;
                const float dy = std::fabs(sy - ppemY);
                const float dx = std::fabs(sx - ppemX);
                const float d  = std::max(dx, dy);
                if (d < bestDiff) {
                    bestDiff = d;
                    bestStrike = s;
                }
            }
            if (bestStrike >= 0 && FT_Select_Size(face, bestStrike) == 0) {
                if (FT_Load_Glyph(face, glyphIndex, FT_LOAD_DEFAULT) == 0 &&
                    face->glyph && face->glyph->format == FT_GLYPH_FORMAT_BITMAP) {
                    FT_GlyphSlot bslot = face->glyph;
                    auto ebGlyph = std::make_shared<CachedGlyph>();
                    ebGlyph->bearingX         = bslot->bitmap_left;
                    ebGlyph->bearingY         = bslot->bitmap_top;
                    ebGlyph->advanceX26_6     = static_cast<int32_t>(bslot->advance.x);
                    ebGlyph->isLcd            = false;
                    ebGlyph->isColorBgra      = false;
                    ebGlyph->isEmbeddedBitmap = true;
                    ebGlyph->width            = static_cast<int32_t>(bslot->bitmap.width);
                    ebGlyph->height           = static_cast<int32_t>(bslot->bitmap.rows);
                    ebGlyph->pitch            = ebGlyph->width;

                    if (ebGlyph->width > 0 && ebGlyph->height > 0 && bslot->bitmap.buffer) {
                        ebGlyph->pixels.resize(static_cast<size_t>(ebGlyph->pitch) * static_cast<size_t>(ebGlyph->height), 0);
                        const int32_t srcPitch = bslot->bitmap.pitch;
                        const unsigned char pmode = bslot->bitmap.pixel_mode;
                        const uint32_t numGrays = (bslot->bitmap.num_grays > 1) ? static_cast<uint32_t>(bslot->bitmap.num_grays) : 256u;

                        for (int32_t row = 0; row < ebGlyph->height; ++row) {
                            const uint8_t* srcRow = (srcPitch >= 0)
                                ? (bslot->bitmap.buffer + static_cast<size_t>(row) * static_cast<size_t>(srcPitch))
                                : (bslot->bitmap.buffer + static_cast<size_t>(ebGlyph->height - 1 - row) * static_cast<size_t>(-srcPitch));
                            uint8_t* dstRow = ebGlyph->pixels.data() + static_cast<size_t>(row) * static_cast<size_t>(ebGlyph->pitch);

                            if (pmode == FT_PIXEL_MODE_MONO) {
                                for (int32_t col = 0; col < ebGlyph->width; ++col) {
                                    dstRow[col] = (srcRow[col >> 3] & (0x80u >> (col & 7))) ? 255u : 0u;
                                }
                            } else if (pmode == FT_PIXEL_MODE_GRAY2) {
                                for (int32_t col = 0; col < ebGlyph->width; ++col) {
                                    uint8_t v = (srcRow[col >> 2] >> (6 - (col & 3) * 2)) & 0x03u;
                                    dstRow[col] = static_cast<uint8_t>(v * 85u);
                                }
                            } else if (pmode == FT_PIXEL_MODE_GRAY4) {
                                for (int32_t col = 0; col < ebGlyph->width; ++col) {
                                    uint8_t v = (srcRow[col >> 1] >> ((col & 1) ? 0 : 4)) & 0x0Fu;
                                    dstRow[col] = static_cast<uint8_t>(v * 17u);
                                }
                            } else if (pmode == FT_PIXEL_MODE_GRAY) {
                                if (numGrays == 256u) {
                                    std::memcpy(dstRow, srcRow, static_cast<size_t>(ebGlyph->width));
                                } else {
                                    for (int32_t col = 0; col < ebGlyph->width; ++col) {
                                        uint32_t scaled = (static_cast<uint32_t>(srcRow[col]) * 255u + (numGrays - 1u) / 2u) / (numGrays - 1u);
                                        dstRow[col] = static_cast<uint8_t>(std::min<uint32_t>(scaled, 255u));
                                    }
                                }
                            }
                        }
                    }
                    result = std::move(ebGlyph);
                } else {
                    // Glyph not present in EBDT strike -> restore scalable char size and render vector outline
                    sizeErr = FT_Set_Char_Size(face, static_cast<FT_F26Dot6>(pk.qPpemX), static_cast<FT_F26Dot6>(pk.qPpemY), 72, 72);
                }
            }
        }

        if (!result) {
            if (sizeErr != 0) {
                return nullptr;
            }

            // 1. Outline Load Flags (macOS Unhinted by default, or optional Light / Normal Hinting)
            // Always pass FT_LOAD_NO_BITMAP so EBDT strikes never sneak into the vector outline pipeline!
            FT_Int32 loadFlags = FT_LOAD_NO_BITMAP;
            if (m_config.renderMode == kRenderModeAliasedMono) {
                loadFlags |= (m_config.hintingMode == kHintingNone)
                    ? (FT_LOAD_NO_HINTING | FT_LOAD_NO_AUTOHINT)
                    : FT_LOAD_TARGET_MONO;
            } else if (m_config.hintingMode == kHintingLight) {
                loadFlags |= FT_LOAD_TARGET_LIGHT;
            } else if (m_config.hintingMode == kHintingNormal) {
                loadFlags |= IsLcdRenderMode(m_config.renderMode) ? FT_LOAD_TARGET_LCD : FT_LOAD_TARGET_NORMAL;
            } else {
                loadFlags |= (FT_LOAD_NO_HINTING | FT_LOAD_NO_AUTOHINT);
            }

            if (FT_Load_Glyph(face, glyphIndex, loadFlags) != 0) {
                return nullptr;
            }

            FT_GlyphSlot slot = face->glyph;
            int32_t unhintedAdvance26_6 = static_cast<int32_t>(slot->advance.x);

            if (slot->format == FT_GLYPH_FORMAT_OUTLINE) {
                // 2. Synthetic Oblique (macOS 12-degree shear = 0.212556) + DirectWrite/Skia matrix horizontal shear
                float totalSkew = ((synthFlags & kSynthOblique) ? 0.212556f : 0.0f) + (static_cast<float>(pk.skewQuant) / 64.0f);
                if (std::fabs(totalSkew) > 0.001f) {
                    FT_Matrix shear{};
                    shear.xx = 0x10000L;
                    shear.xy = static_cast<FT_Fixed>(std::lround(totalSkew * 65536.0f));
                    shear.yx = 0;
                    shear.yy = 0x10000L;
                    FT_Outline_Transform(&slot->outline, &shear);
                }

                // Normalize per-contour winding before FT_Outline_EmboldenXY so legacy/CJK fonts with
                // mixed component orientations (e.g. stock Windows Dotum/Gulim/Batang/SimSun) expand every
                // stroke outward uniformly instead of eroding reversed contours inward.
                const bool doSynthBold = (synthFlags & kSynthBold) && !faceIsColor;
                FT_Pos stemDx = 0, stemDy = 0;
                if (!faceIsColor && m_config.renderMode != kRenderModeAliasedMono && m_config.stemDarkeningStrength > 0.001f) {
                    const float sizeScale = std::clamp(16.0f / std::max(avgPpem, 8.0f), 0.20f, 1.15f);
                    stemDx = static_cast<FT_Pos>(std::lround(64.0f * 0.34f * m_config.stemDarkeningStrength * sizeScale));
                    stemDy = static_cast<FT_Pos>(std::lround(64.0f * 0.20f * m_config.stemDarkeningStrength * sizeScale));
                }
                const bool doStemDarken = (stemDx > 0 || stemDy > 0);
                if (doSynthBold || doStemDarken) {
                    NormalizeOutlineWindingForEmbolden(&slot->outline);
                }

                // 3. Synthetic Bold (when requested for fonts lacking bold weight)
                if (doSynthBold) {
                    FT_Pos boldStrength = static_cast<FT_Pos>(std::lround(std::max(1.0f, ppemX / 24.0f) * 64.0f));
                    FT_Outline_EmboldenXY(&slot->outline, boldStrength, boldStrength / 2);
                    unhintedAdvance26_6 += static_cast<int32_t>(boldStrength / 2);
                }

                // 4. macOS Optical Stem Darkening (Font Smoothing / Dilation)
                // NEVER apply stem darkening to color emoji font layers or 1-bit aliased mode!
                if (doStemDarken) {
                    FT_Outline_EmboldenXY(&slot->outline, stemDx, stemDy);
                    // Re-center expanded outline so glyph alignment doesn't drift right/up
                    FT_Outline_Translate(&slot->outline, -stemDx / 2, -stemDy / 2);
                }

                // 5. Fractional Subpixel Positioning (supports phase in [0..phases], including +1px carry on both X and Y!)
                if (pk.phase > 0 || pk.phaseY > 0) {
                    FT_Pos shiftX = (pk.phase > 0) ? static_cast<FT_Pos>((static_cast<int32_t>(pk.phase) * 64) / static_cast<int32_t>(pk.phases)) : 0;
                    FT_Pos shiftY = (pk.phaseY > 0) ? -static_cast<FT_Pos>((static_cast<int32_t>(pk.phaseY) * 64) / static_cast<int32_t>(pk.phasesY)) : 0;
                    FT_Outline_Translate(&slot->outline, shiftX, shiftY);
                }
            }

            // 6. Rasterize via FreeType (Grayscale / LCD RGB / LCD BGR / Aliased 1-bit Mono)
            const bool useLcdRgb = (m_config.renderMode == kRenderModeMacOSClassicLCD);
            const bool useLcdBgr = (m_config.renderMode == kRenderModeMacOSClassicLCDBGR);
            const bool useLcd    = useLcdRgb || useLcdBgr;
            const bool useMono   = (m_config.renderMode == kRenderModeAliasedMono);
            FT_Render_Mode renderMode = useLcd ? FT_RENDER_MODE_LCD
                                      : (useMono ? FT_RENDER_MODE_MONO : FT_RENDER_MODE_NORMAL);
            if (FT_Render_Glyph(slot, renderMode) != 0) {
                return nullptr;
            }

            auto glyph = std::make_shared<CachedGlyph>();
            glyph->bearingX     = slot->bitmap_left;
            glyph->bearingY     = slot->bitmap_top;
            glyph->advanceX26_6 = unhintedAdvance26_6;
            glyph->isLcd        = useLcd && (slot->bitmap.pixel_mode == FT_PIXEL_MODE_LCD);
            glyph->height       = static_cast<int32_t>(slot->bitmap.rows);

            if (glyph->isLcd) {
                glyph->width = static_cast<int32_t>(slot->bitmap.width / 3);
                glyph->pitch = glyph->width * 3;
            } else {
                glyph->width = static_cast<int32_t>(slot->bitmap.width);
                glyph->pitch = glyph->width;
            }

            if (glyph->width > 0 && glyph->height > 0 && slot->bitmap.buffer) {
                glyph->pixels.resize(static_cast<size_t>(glyph->pitch) * static_cast<size_t>(glyph->height));
                const int32_t srcPitch = slot->bitmap.pitch;
                for (int32_t row = 0; row < glyph->height; ++row) {
                    const uint8_t* srcRow = (srcPitch >= 0)
                        ? (slot->bitmap.buffer + static_cast<size_t>(row) * static_cast<size_t>(srcPitch))
                        : (slot->bitmap.buffer + static_cast<size_t>(glyph->height - 1 - row) * static_cast<size_t>(-srcPitch));
                    uint8_t* dstRow = glyph->pixels.data() + static_cast<size_t>(row) * static_cast<size_t>(glyph->pitch);

                    if (slot->bitmap.pixel_mode == FT_PIXEL_MODE_MONO) {
                        // Unpack 1-bit MSB-first monochrome bitmap into crisp 0 / 255 coverage values
                        for (int32_t col = 0; col < glyph->width; ++col) {
                            const uint8_t byteVal = srcRow[col >> 3];
                            const bool lit = (byteVal & (0x80u >> (col & 7))) != 0;
                            dstRow[col] = lit ? 255u : 0u;
                        }
                    } else if (glyph->isLcd && useLcdBgr) {
                        // BGR stripe panel: physical left subpixel is Blue, right is Red -> swap R<->B coverage!
                        for (int32_t col = 0; col < glyph->width; ++col) {
                            dstRow[col * 3 + 0] = srcRow[col * 3 + 2]; // Red coverage (right subpixel)
                            dstRow[col * 3 + 1] = srcRow[col * 3 + 1]; // Green coverage (center subpixel)
                            dstRow[col * 3 + 2] = srcRow[col * 3 + 0]; // Blue coverage (left subpixel)
                        }
                    } else {
                        std::memcpy(dstRow, srcRow, static_cast<size_t>(glyph->pitch));
                    }
                }
            }
            result = std::move(glyph);
        }
    }

    if (result) {
        InsertGlyphCacheEntry(pk.key, result, epochBefore);
        LARGE_INTEGER qpcEnd{};
        QueryPerformanceCounter(&qpcEnd);
        const int64_t liveBytes =
            m_trackedGlyphCacheBytes.load(std::memory_order_relaxed) +
            m_trackedFaceHeapBytes.load(std::memory_order_relaxed);
        PerfTelemetryRecordRasterMiss(
            (qpcEnd.QuadPart > qpcStart.QuadPart) ? (qpcEnd.QuadPart - qpcStart.QuadPart) : 0,
            liveBytes);
    }
    return result;
}

bool MacOSFreeTypeEngine::RenderStringToBGRA(
    uint64_t faceKey,
    const wchar_t* text,
    size_t length,
    float ppem,
    uint32_t synthFlags,
    float baselineX,
    float baselineY,
    uint8_t fgR, uint8_t fgG, uint8_t fgB,
    uint8_t* dstBGRA,
    int32_t dstWidth,
    int32_t dstHeight,
    int32_t dstStrideBytes)
{
    if (!text || length == 0 || !dstBGRA || dstWidth <= 0 || dstHeight <= 0) return false;

    auto blender = GetBlender();
    if (!blender) return false;

    const float fgLuma           = MacOSGammaBlender::ComputeLuma(fgR, fgG, fgB);
    const bool colorEmojiEnabled = (GetConfig().enableColorEmoji != 0);
    const bool primaryIsColor    = IsColorFont(faceKey);
    uint64_t emojiFallbackKey    = 0;
    uint64_t saeotSymbolsKey     = 0;

    float penX = baselineX;
    uint32_t prevGlyph = 0;
    uint64_t prevFace  = faceKey;

    for (size_t i = 0; i < length; ++i) {
        // Multi-codepoint emoji clusters (ZWJ, Fitzpatrick skin-tone, keycap, family, couple, handshake):
        // shape via OpenType GSUB/GPOS so sequences render as authentic ligated/composed color emojis!
        if (colorEmojiEnabled) {
            EmojiClusterScan eScan{};
            if (ScanEmojiClusterUtf16(text, length, i, eScan) && eScan.isMultiCodepoint && !eScan.isRegionalIndicatorPair) {
                uint64_t emFace = 0;
                std::vector<ShapedEmojiGlyph> shaped;
                if (ShapeEmojiCluster(text + i, eScan.endIndex - i, ppem, ppem, emFace, shaped)) {
                    for (const auto& sg : shaped) {
                        const float gx = penX + sg.offsetX;
                        const float gy = baselineY - sg.offsetY;
                        auto glyph = RasterizeGlyph(emFace, sg.glyphIndex, ppem, ppem, gx, kSynthNone, true, fgR, fgG, fgB);
                        if (glyph) {
                            const int32_t baseX = static_cast<int32_t>(std::floor(gx)) + glyph->bearingX;
                            const int32_t baseY = static_cast<int32_t>(std::lround(gy)) - glyph->bearingY;
                            for (int32_t row = 0; row < glyph->height; ++row) {
                                const int32_t py = baseY + row;
                                if (py < 0 || py >= dstHeight) continue;
                                uint8_t* dstRow = dstBGRA + static_cast<size_t>(py) * static_cast<size_t>(dstStrideBytes);
                                const uint8_t* srcRow = glyph->pixels.data() + static_cast<size_t>(row) * static_cast<size_t>(glyph->pitch);
                                for (int32_t col = 0; col < glyph->width; ++col) {
                                    const int32_t px = baseX + col;
                                    if (px < 0 || px >= dstWidth) continue;
                                    uint8_t* dstPx = dstRow + static_cast<size_t>(px) * 4;
                                    if (glyph->isColorBgra) {
                                        const uint8_t* bgra = srcRow + static_cast<size_t>(col) * 4;
                                        blender->BlendPremultipliedBGRAOverOpaque(dstPx, bgra[0], bgra[1], bgra[2], bgra[3]);
                                    } else if (glyph->isLcd) {
                                        const uint8_t* rgb = srcRow + static_cast<size_t>(col) * 3;
                                        blender->BlendLcdBGRA(dstPx, fgR, fgG, fgB, rgb[0], rgb[1], rgb[2]);
                                    } else {
                                        blender->BlendGrayscaleBGRAWithLuma(dstPx, fgR, fgG, fgB, fgLuma, srcRow[col]);
                                    }
                                }
                            }
                        }
                        penX += sg.advanceX;
                    }
                    prevGlyph = 0;
                    prevFace  = emFace;
                    i = eScan.endIndex - 1u;
                    continue;
                }
            }
        }

        uint32_t cp = static_cast<uint32_t>(text[i]);
        if (cp >= 0xD800 && cp <= 0xDBFF && (i + 1) < length) {
            uint32_t lo = static_cast<uint32_t>(text[i + 1]);
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                cp = 0x10000u + (((cp - 0xD800u) << 10) | (lo - 0xDC00u));
                ++i;
            }
        }

        if (IsIgnorableNonSpacingCodepoint(cp)) {
            continue;
        }

        bool nextIsEmojiVS = ((i + 1) < length && text[i + 1] == 0xFE0F);
        bool nextIsTextVS  = ((i + 1) < length && text[i + 1] == 0xFE0E);
        uint64_t activeFace = faceKey;
        uint32_t gidx = GetGlyphIndex(faceKey, cp);

        const bool preferSaeotSymbol = !nextIsEmojiVS && IsSaeotSymbolCodepoint(cp);
        if (preferSaeotSymbol && !primaryIsColor) {
            if (saeotSymbolsKey == 0) {
                saeotSymbolsKey = EnsureSaeotSymbolsFallbackFace();
            }
            if (saeotSymbolsKey != 0) {
                uint32_t symGidx = GetGlyphIndex(saeotSymbolsKey, cp);
                if (symGidx != 0) {
                    activeFace = saeotSymbolsKey;
                    gidx = symGidx;
                }
            }
        }
        if (!preferSaeotSymbol && colorEmojiEnabled && !primaryIsColor && !nextIsTextVS && (IsEmojiCodepoint(cp) || nextIsEmojiVS)) {
            if (emojiFallbackKey == 0) {
                emojiFallbackKey = EnsureSystemEmojiFace();
            }
            if (emojiFallbackKey != 0) {
                uint32_t emojiGidx = GetGlyphIndex(emojiFallbackKey, cp);
                if (emojiGidx != 0 && (gidx == 0 || HasColorGlyph(emojiFallbackKey, emojiGidx))) {
                    activeFace = emojiFallbackKey;
                    gidx = emojiGidx;
                }
            }
        }
        if (gidx == 0 && cp >= 0x80) {
            uint64_t fbFace = 0;
            uint32_t fbGidx = 0;
            if (ResolveSystemFallbackGlyph(cp, DEFAULT_CHARSET, faceKey, fbFace, fbGidx)) {
                activeFace = fbFace;
                gidx = fbGidx;
            }
        }

        // Skip missing .notdef glyphs for non-printable/unmapped symbols instead of drawing stray tofu boxes
        if (gidx == 0) continue;

        if (prevFace == activeFace && prevGlyph != 0 && gidx != 0) {
            int32_t kern26_6 = GetKerning26_6(activeFace, prevGlyph, gidx, ppem, ppem);
            penX += static_cast<float>(kern26_6) / 64.0f;
        }

        const bool noSynthFace =
            (activeFace == emojiFallbackKey && emojiFallbackKey != 0) ||
            (activeFace == saeotSymbolsKey  && saeotSymbolsKey  != 0) ||
            IsColorFont(activeFace);
        const uint32_t effSynth = noSynthFace ? kSynthNone : synthFlags;
        auto glyph = RasterizeGlyph(activeFace, gidx, ppem, ppem, penX, effSynth, colorEmojiEnabled, fgR, fgG, fgB);
        if (glyph) {
            const int32_t baseX = static_cast<int32_t>(std::floor(penX)) + glyph->bearingX;
            const int32_t baseY = static_cast<int32_t>(std::lround(baselineY)) - glyph->bearingY;

            for (int32_t row = 0; row < glyph->height; ++row) {
                const int32_t py = baseY + row;
                if (py < 0 || py >= dstHeight) continue;

                uint8_t* dstRow = dstBGRA + static_cast<size_t>(py) * static_cast<size_t>(dstStrideBytes);
                const uint8_t* srcRow = glyph->pixels.data() + static_cast<size_t>(row) * static_cast<size_t>(glyph->pitch);

                for (int32_t col = 0; col < glyph->width; ++col) {
                    const int32_t px = baseX + col;
                    if (px < 0 || px >= dstWidth) continue;

                    uint8_t* dstPx = dstRow + static_cast<size_t>(px) * 4;
                    if (glyph->isColorBgra) {
                        const uint8_t* bgra = srcRow + static_cast<size_t>(col) * 4;
                        blender->BlendPremultipliedBGRAOverOpaque(dstPx, bgra[0], bgra[1], bgra[2], bgra[3]);
                    } else if (glyph->isLcd) {
                        const uint8_t* rgb = srcRow + static_cast<size_t>(col) * 3;
                        blender->BlendLcdBGRA(dstPx, fgR, fgG, fgB, rgb[0], rgb[1], rgb[2]);
                    } else {
                        blender->BlendGrayscaleBGRAWithLuma(dstPx, fgR, fgG, fgB, fgLuma, srcRow[col]);
                    }
                }
            }
            penX += static_cast<float>(glyph->advanceX26_6) / 64.0f;
        }
        prevGlyph = gidx;
        prevFace  = activeFace;
    }

    return true;
}

bool MacOSFreeTypeEngine::RenderStringToPremulBGRA(
    uint64_t faceKey,
    const wchar_t* text,
    size_t length,
    float ppem,
    uint32_t synthFlags,
    float baselineX,
    float baselineY,
    float maxWidthPx,
    uint8_t fgR, uint8_t fgG, uint8_t fgB,
    uint8_t* dstBGRA,
    int32_t dstWidth,
    int32_t dstHeight,
    int32_t dstStrideBytes,
    const RuntimeFontSubPolicy* subPolicy)
{
    if (!text || length == 0 || !dstBGRA || dstWidth <= 0 || dstHeight <= 0) return false;

    auto blender = GetBlender();
    if (!blender) return false;

    const float fgLuma           = MacOSGammaBlender::ComputeLuma(fgR, fgG, fgB);
    const bool colorEmojiEnabled = (GetConfig().enableColorEmoji != 0);
    const bool primaryIsColor    = IsColorFont(faceKey);
    uint64_t emojiFallbackKey    = 0;
    uint64_t saeotSymbolsKey     = 0;

    // Reserve room for ellipsis "…" if maxWidthPx is bounded
    float ellipsisWidth = 0.0f;
    uint32_t ellipsisGidx = 0;
    if (maxWidthPx > 0.0f) {
        ellipsisGidx = GetGlyphIndex(faceKey, 0x2026u);
        if (ellipsisGidx != 0) {
            auto eg = RasterizeGlyph(faceKey, ellipsisGidx, ppem, ppem, 0.0f, synthFlags, false, fgR, fgG, fgB);
            if (eg) ellipsisWidth = static_cast<float>(eg->advanceX26_6) / 64.0f;
        }
    }

    auto blitGlyph = [&](const CachedGlyph& glyph, float penX) {
        const int32_t baseX = static_cast<int32_t>(std::floor(penX)) + glyph.bearingX;
        const int32_t baseY = static_cast<int32_t>(std::lround(baselineY)) - glyph.bearingY;
        for (int32_t row = 0; row < glyph.height; ++row) {
            const int32_t py = baseY + row;
            if (py < 0 || py >= dstHeight) continue;
            uint8_t* dstRow = dstBGRA + static_cast<size_t>(py) * static_cast<size_t>(dstStrideBytes);
            const uint8_t* srcRow = glyph.pixels.data() + static_cast<size_t>(row) * static_cast<size_t>(glyph.pitch);
            for (int32_t col = 0; col < glyph.width; ++col) {
                const int32_t px = baseX + col;
                if (px < 0 || px >= dstWidth) continue;
                uint8_t* dstPx = dstRow + static_cast<size_t>(px) * 4;
                if (glyph.isColorBgra) {
                    const uint8_t* bgra = srcRow + static_cast<size_t>(col) * 4;
                    blender->BlendPremultipliedBGRA(dstPx, bgra[0], bgra[1], bgra[2], bgra[3]);
                } else if (glyph.isLcd) {
                    const uint8_t* rgb = srcRow + static_cast<size_t>(col) * 3;
                    uint8_t avg = static_cast<uint8_t>((static_cast<uint32_t>(rgb[0]) + rgb[1] + rgb[2]) / 3u);
                    blender->BlendGrayscalePremulBGRAWithLuma(dstPx, fgR, fgG, fgB, fgLuma, avg);
                } else {
                    blender->BlendGrayscalePremulBGRAWithLuma(dstPx, fgR, fgG, fgB, fgLuma, srcRow[col]);
                }
            }
        }
    };

    float penX = baselineX;
    uint32_t prevGlyph = 0;
    uint64_t prevFace  = faceKey;

    for (size_t i = 0; i < length; ++i) {
        // Multi-codepoint emoji clusters (ZWJ, Fitzpatrick skin-tone, keycap, family, couple, handshake)
        // in legacy titlebars: shape via OpenType GSUB/GPOS into authentic composed color emojis!
        if (colorEmojiEnabled) {
            EmojiClusterScan eScan{};
            if (ScanEmojiClusterUtf16(text, length, i, eScan) && eScan.isMultiCodepoint && !eScan.isRegionalIndicatorPair) {
                uint64_t emFace = 0;
                std::vector<ShapedEmojiGlyph> shaped;
                if (ShapeEmojiCluster(text + i, eScan.endIndex - i, ppem, ppem, emFace, shaped)) {
                    float totalAdv = 0.0f;
                    for (const auto& sg : shaped) totalAdv += sg.advanceX;
                    const bool hasMore = (eScan.endIndex < length);
                    if (maxWidthPx > 0.0f && hasMore && (penX - baselineX + totalAdv + ellipsisWidth > maxWidthPx)) {
                        if (ellipsisGidx != 0) {
                            auto eg = RasterizeGlyph(faceKey, ellipsisGidx, ppem, ppem, penX, synthFlags, false, fgR, fgG, fgB);
                            if (eg) blitGlyph(*eg, penX);
                        }
                        break;
                    }
                    for (const auto& sg : shaped) {
                        const float gx = penX + sg.offsetX;
                        const float gy = baselineY - sg.offsetY;
                        auto glyph = RasterizeGlyph(emFace, sg.glyphIndex, ppem, ppem, gx, kSynthNone, true, fgR, fgG, fgB);
                        if (glyph) {
                            const int32_t baseX = static_cast<int32_t>(std::floor(gx)) + glyph->bearingX;
                            const int32_t baseY = static_cast<int32_t>(std::lround(gy)) - glyph->bearingY;
                            for (int32_t row = 0; row < glyph->height; ++row) {
                                const int32_t py = baseY + row;
                                if (py < 0 || py >= dstHeight) continue;
                                uint8_t* dstRow = dstBGRA + static_cast<size_t>(py) * static_cast<size_t>(dstStrideBytes);
                                const uint8_t* srcRow = glyph->pixels.data() + static_cast<size_t>(row) * static_cast<size_t>(glyph->pitch);
                                for (int32_t col = 0; col < glyph->width; ++col) {
                                    const int32_t px = baseX + col;
                                    if (px < 0 || px >= dstWidth) continue;
                                    uint8_t* dstPx = dstRow + static_cast<size_t>(px) * 4;
                                    if (glyph->isColorBgra) {
                                        const uint8_t* bgra = srcRow + static_cast<size_t>(col) * 4;
                                        blender->BlendPremultipliedBGRA(dstPx, bgra[0], bgra[1], bgra[2], bgra[3]);
                                    } else if (glyph->isLcd) {
                                        const uint8_t* rgb = srcRow + static_cast<size_t>(col) * 3;
                                        uint8_t avg = static_cast<uint8_t>((static_cast<uint32_t>(rgb[0]) + rgb[1] + rgb[2]) / 3u);
                                        blender->BlendGrayscalePremulBGRAWithLuma(dstPx, fgR, fgG, fgB, fgLuma, avg);
                                    } else {
                                        blender->BlendGrayscalePremulBGRAWithLuma(dstPx, fgR, fgG, fgB, fgLuma, srcRow[col]);
                                    }
                                }
                            }
                        }
                        penX += sg.advanceX;
                    }
                    prevGlyph = 0;
                    prevFace  = emFace;
                    i = eScan.endIndex - 1u;
                    continue;
                }
            }
        }

        uint32_t cp = static_cast<uint32_t>(text[i]);
        if (cp >= 0xD800 && cp <= 0xDBFF && (i + 1) < length) {
            uint32_t lo = static_cast<uint32_t>(text[i + 1]);
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                cp = 0x10000u + (((cp - 0xD800u) << 10) | (lo - 0xDC00u));
                ++i;
            }
        }
        if (IsIgnorableNonSpacingCodepoint(cp)) continue;

        bool nextIsEmojiVS = ((i + 1) < length && text[i + 1] == 0xFE0F);
        bool nextIsTextVS  = ((i + 1) < length && text[i + 1] == 0xFE0E);
        uint64_t activeFace = faceKey;
        uint32_t gidx = GetGlyphIndex(faceKey, cp);

        const bool preferSaeotSymbol = !nextIsEmojiVS && IsSaeotSymbolCodepoint(cp);
        if (preferSaeotSymbol && !primaryIsColor) {
            // Always route cross-OS platform symbols (Apple Logo, Apple Keyboard, Nintendo Buttons,
            // Linux Tux) to built-in "Saeot Symbols" in legacy titlebar overlays even when a
            // substituted caption font (e.g. Noto Sans KR, Jetendard, NanumSquare) maps thin/incompatible glyphs!
            if (saeotSymbolsKey == 0) saeotSymbolsKey = EnsureSaeotSymbolsFallbackFace();
            if (saeotSymbolsKey != 0) {
                uint32_t symGidx = GetGlyphIndex(saeotSymbolsKey, cp);
                if (symGidx != 0) {
                    activeFace = saeotSymbolsKey;
                    gidx = symGidx;
                }
            }
        }
        if (!preferSaeotSymbol && colorEmojiEnabled && !primaryIsColor && !nextIsTextVS && (IsEmojiCodepoint(cp) || nextIsEmojiVS)) {
            if (emojiFallbackKey == 0) emojiFallbackKey = EnsureSystemEmojiFace();
            if (emojiFallbackKey != 0) {
                uint32_t emGidx = GetGlyphIndex(emojiFallbackKey, cp);
                if (emGidx != 0 && (gidx == 0 || HasColorGlyph(emojiFallbackKey, emGidx))) {
                    activeFace = emojiFallbackKey;
                    gidx = emGidx;
                }
            }
        }
        if (!preferSaeotSymbol && activeFace == faceKey && subPolicy && subPolicy->hasPolicy && subPolicy->HasAnyRegionFallback()) {
            uint64_t ovFace = 0;
            uint32_t ovGidx = 0;
            if (ResolvePolicyExplicitRegionOverrideGlyph(*subPolicy, cp, nullptr, faceKey, ovFace, ovGidx)) {
                activeFace = ovFace;
                gidx = ovGidx;
            }
        }
        if (gidx == 0) {
            uint64_t fbFace = 0;
            uint32_t fbGidx = 0;
            if (subPolicy && subPolicy->hasPolicy) {
                bool suppressed = false;
                if (ResolvePolicyFallbackGlyph(*subPolicy, cp, nullptr, DEFAULT_CHARSET, faceKey, fbFace, fbGidx, suppressed)) {
                    activeFace = fbFace;
                    gidx = fbGidx;
                }
            } else if (cp >= 0x20u) {
                if (ResolveSystemFallbackGlyph(cp, DEFAULT_CHARSET, faceKey, fbFace, fbGidx)) {
                    activeFace = fbFace;
                    gidx = fbGidx;
                }
            }
        }

        // Never draw stray .notdef tofu boxes in layered titlebar overlays
        if (gidx == 0) continue;

        if (prevFace == activeFace && prevGlyph != 0 && gidx != 0) {
            penX += static_cast<float>(GetKerning26_6(activeFace, prevGlyph, gidx, ppem, ppem)) / 64.0f;
        }

        const bool noSynthFace =
            (activeFace == emojiFallbackKey && emojiFallbackKey != 0) ||
            (activeFace == saeotSymbolsKey  && saeotSymbolsKey  != 0) ||
            IsColorFont(activeFace);
        const uint32_t effSynth = noSynthFace ? kSynthNone : synthFlags;
        auto glyph = RasterizeGlyph(activeFace, gidx, ppem, ppem, penX, effSynth, colorEmojiEnabled, fgR, fgG, fgB);
        if (glyph) {
            float adv = static_cast<float>(glyph->advanceX26_6) / 64.0f;
            bool hasMore = (i + 1 < length);
            if (maxWidthPx > 0.0f && hasMore && (penX - baselineX + adv + ellipsisWidth > maxWidthPx)) {
                if (ellipsisGidx != 0) {
                    auto eg = RasterizeGlyph(faceKey, ellipsisGidx, ppem, ppem, penX, synthFlags, false, fgR, fgG, fgB);
                    if (eg) blitGlyph(*eg, penX);
                }
                break;
            }
            blitGlyph(*glyph, penX);
            penX += adv;
        }
        prevGlyph = gidx;
        prevFace  = activeFace;
    }

    return true;
}

std::shared_ptr<const MacOSGammaBlender> MacOSFreeTypeEngine::GetBlender() const {
    ScopedSrwShared cacheLock(m_glyphCacheLock);
    return m_cacheBlender;
}

size_t MacOSFreeTypeEngine::GetCachedGlyphCount() const {
    ScopedSrwShared cacheLock(m_glyphCacheLock);
    return m_glyphMap.size();
}

size_t MacOSFreeTypeEngine::GetMaxCachedGlyphCount() const {
    ScopedSrwShared cacheLock(m_glyphCacheLock);
    return m_maxCachedGlyphs;
}

size_t MacOSFreeTypeEngine::GetCachedFaceCount() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_faces.size();
}

void MacOSFreeTypeEngine::RefreshDisplayTopologyCapacity() {
    const int monitors = std::max(1, GetSystemMetrics(SM_CMONITORS));
    const size_t recommended = ComputeRecommendedGlyphCacheCapacity(monitors);
    ScopedSrwExclusive cacheLock(m_glyphCacheLock);
    m_maxCachedGlyphs = recommended;
}

void MacOSFreeTypeEngine::ClearGlyphCache() {
    ScopedSrwExclusive cacheLock(m_glyphCacheLock);
    m_glyphMap.clear();
    m_cacheEpoch.fetch_add(1u, std::memory_order_acq_rel);
}

static MacOSFreeTypeEngine g_globalEngine;

MacOSFreeTypeEngine& GetGlobalEngine() {
    return g_globalEngine;
}

} // namespace saeot
