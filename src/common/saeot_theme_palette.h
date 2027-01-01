#pragma once

// ============================================================================
// saeot_theme_palette.h
// System-Color Harmonized, Eye-Comfortable Complementary Status Palette (OKLab/OKLCH)
//
// Design goals:
// 1. General UI surfaces, borders, subtle panels, muted text, neutral badges, and
//    informational accents stay cohesively anchored within the Windows System Accent
//    Color's hue family (subtle low-chroma OKLCH tinting — never jarring or detached).
// 2. Status emphasis point colors (Active/ON, Warning/Attention, Danger/Error) are
//    derived from eye-comfortable complementary / split-complementary harmonies of
//    the Windows System Accent Color with restrained perceptual chroma (zero neon
//    glare), OKLab linear surface harmonization on card/badge backgrounds & borders,
//    and guaranteed WCAG AAA-grade text contrast (>= 7.0:1) in both Dark & Light modes.
// ============================================================================

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace saeot {

struct ThemeRgb {
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
};

struct ThemeToneColors {
    ThemeRgb bg{};          // Soft card/badge fill (OKLab-blended toward system surface)
    ThemeRgb border{};      // Refined border stroke
    ThemeRgb title{};       // High-contrast readable text/icon foreground on `bg`
    ThemeRgb dot{};         // Eye-comfortable point accent (dots, tab bar, splitter, charts)
    ThemeRgb toggleTrack{}; // Toggle switch fill with crisp contrast for white glyphs/thumb
};

struct ThemeSurfaceColors {
    ThemeRgb cardBg{};
    ThemeRgb cardBorder{};
    ThemeRgb subtleSurface{};
    ThemeRgb tabStripBg{};
    ThemeRgb tabHoverBg{};
    ThemeRgb mutedText{};
};

struct ThemeChartColors {
    ThemeRgb memPrimary{};
    ThemeRgb memSecondary{};
    ThemeRgb ioPrimary{};
    ThemeRgb ioSecondary{};
    ThemeRgb cpuPrimary{};
    ThemeRgb gpuSecondary{};
};

struct SaeotThemePalette {
    ThemeToneColors    active{}; // Primary status emphasis (split-complementary of system color)
    ThemeToneColors    info{};   // General info / secondary accent (analogous inside system region)
    ThemeToneColors    warn{};   // Attention / restart / warning (soft warm sand-honey)
    ThemeToneColors    danger{}; // Error / cycle conflict (soft dusty rose-coral)
    ThemeToneColors    slate{};  // Neutral / off / disabled (system-tinted neutral)
    ThemeSurfaceColors surface{};
    ThemeChartColors   charts{};
    ThemeRgb           commentBg{};
    ThemeRgb           commentBorder{};
    ThemeRgb           commentIcon{};
    double             anchorHueDeg = 250.0;
    double             activeHueDeg = 160.0;
    double             infoHueDeg   = 250.0;
    double             warnHueDeg   = 76.0;
    double             dangerHueDeg = 20.0;
};

namespace detail {

constexpr double kPi = 3.14159265358979323846;

inline double SrgbChannelToLinear(double c) noexcept {
    return (c <= 0.04045) ? (c / 12.92) : std::pow((c + 0.055) / 1.055, 2.4);
}

inline double LinearChannelToSrgb(double c) noexcept {
    c = std::clamp(c, 0.0, 1.0);
    return (c <= 0.0031308) ? (12.92 * c) : (1.055 * std::pow(c, 1.0 / 2.4) - 0.055);
}

inline double WrapHueDeg(double h) noexcept {
    h = std::fmod(h, 360.0);
    return (h < 0.0) ? (h + 360.0) : h;
}

inline double ShortestHueDeltaDeg(double fromDeg, double toDeg) noexcept {
    double d = WrapHueDeg(toDeg - fromDeg);
    return (d > 180.0) ? (d - 360.0) : d;
}

inline void RgbToOklch(ThemeRgb rgb, double& outL, double& outC, double& outH) noexcept {
    const double rl = SrgbChannelToLinear(static_cast<double>(rgb.r) / 255.0);
    const double gl = SrgbChannelToLinear(static_cast<double>(rgb.g) / 255.0);
    const double bl = SrgbChannelToLinear(static_cast<double>(rgb.b) / 255.0);

    const double l = std::cbrt(0.4122214708 * rl + 0.5363325363 * gl + 0.0514459929 * bl);
    const double m = std::cbrt(0.2119034982 * rl + 0.6806995451 * gl + 0.1073969566 * bl);
    const double s = std::cbrt(0.0883024619 * rl + 0.2817188376 * gl + 0.6299787005 * bl);

    outL = 0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s;
    const double a  = 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s;
    const double bk = 0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s;

    outC = std::sqrt(a * a + bk * bk);
    outH = WrapHueDeg(std::atan2(bk, a) * (180.0 / kPi));
}

inline ThemeRgb OklabToRgbGamutSafe(double L, double a, double bk) noexcept {
    L = std::clamp(L, 0.0, 1.0);
    const double C  = std::sqrt(a * a + bk * bk);
    const double ca = (C > 1e-9) ? (a / C)  : 0.0;
    const double cb = (C > 1e-9) ? (bk / C) : 0.0;

    double rl = 0.0, gl = 0.0, bl = 0.0;
    auto eval = [&](double cc) noexcept -> bool {
        const double aa = cc * ca;
        const double bb = cc * cb;
        const double l_ = L + 0.3963377774 * aa + 0.2158037573 * bb;
        const double m_ = L - 0.1055613458 * aa - 0.0638541728 * bb;
        const double s_ = L - 0.0894841775 * aa - 1.2914855480 * bb;
        const double l3 = l_ * l_ * l_;
        const double m3 = m_ * m_ * m_;
        const double s3 = s_ * s_ * s_;
        rl = +4.0767416621 * l3 - 3.3077115913 * m3 + 0.2309699292 * s3;
        gl = -1.2684380046 * l3 + 2.6097574011 * m3 - 0.3413193965 * s3;
        bl = -0.0041960863 * l3 - 0.7034186147 * m3 + 1.7076147010 * s3;
        return rl >= -1e-4 && rl <= 1.0001 &&
               gl >= -1e-4 && gl <= 1.0001 &&
               bl >= -1e-4 && bl <= 1.0001;
    };

    if (!eval(C)) {
        double lo = 0.0, hi = C;
        for (int i = 0; i < 16; ++i) {
            const double mid = 0.5 * (lo + hi);
            if (eval(mid)) lo = mid;
            else           hi = mid;
        }
        eval(lo);
    }

    auto toU8 = [](double lin) noexcept -> uint8_t {
        const int v = static_cast<int>(std::lround(LinearChannelToSrgb(lin) * 255.0));
        return static_cast<uint8_t>(std::clamp(v, 0, 255));
    };
    return ThemeRgb{ toU8(rl), toU8(gl), toU8(bl) };
}

inline ThemeRgb OklchToRgb(double L, double C, double hDeg) noexcept {
    const double rad = hDeg * (kPi / 180.0);
    return OklabToRgbGamutSafe(L, C * std::cos(rad), C * std::sin(rad));
}

} // namespace detail

inline double ComputeRelativeLuminance(ThemeRgb c) noexcept {
    return 0.2126 * detail::SrgbChannelToLinear(static_cast<double>(c.r) / 255.0) +
           0.7152 * detail::SrgbChannelToLinear(static_cast<double>(c.g) / 255.0) +
           0.0722 * detail::SrgbChannelToLinear(static_cast<double>(c.b) / 255.0);
}

inline double ComputeWcagContrastRatio(ThemeRgb a, ThemeRgb b) noexcept {
    const double la = ComputeRelativeLuminance(a);
    const double lb = ComputeRelativeLuminance(b);
    const double hi = std::max(la, lb);
    const double lo = std::min(la, lb);
    return (hi + 0.05) / (lo + 0.05);
}

inline SaeotThemePalette ComputeHarmonizedThemePalette(ThemeRgb systemAccent, bool isDark) noexcept {
    SaeotThemePalette pal{};

    double sL = 0.55, sC = 0.12, sH = 250.0;
    detail::RgbToOklch(systemAccent, sL, sC, sH);
    const bool achromatic = (sC < 0.025);
    const double anchorH  = achromatic ? 250.0 : sH;
    const double compH    = detail::WrapHueDeg(anchorH + 180.0);
    const double sysSurfC = achromatic ? 0.007 : std::clamp(sC * 0.15, 0.012, 0.022);

    // 1. Danger / Error ('danger'): soft muted rose-coral gently pulled toward system temperature
    //    (stays unmistakably error/conflict without harsh neon red glare).
    const double dangerShift = std::clamp(detail::ShortestHueDeltaDeg(20.0, anchorH) * 0.08, -7.0, 7.0);
    const double dangerH     = detail::WrapHueDeg(20.0 + dangerShift);

    // 2. Primary status emphasis ('active'): eye-comfortable split-complementary of system color.
    //    Selects between the two split-complements (anchorH +/- 150 deg) to avoid Danger Red
    //    and harsh olive-yellow (~102 deg), keeping clear complementary distinction (>= 112 deg
    //    from anchorH) and clean separation (>= 48 deg) from Danger across all 360 deg.
    double activeH = 160.0;
    if (!achromatic) {
        const double sc1 = detail::WrapHueDeg(anchorH + 150.0);
        const double sc2 = detail::WrapHueDeg(anchorH - 150.0);
        auto scoreCandidate = [dangerH](double h) noexcept -> double {
            const double dRed = std::fabs(detail::ShortestHueDeltaDeg(h, dangerH));
            const double dYel = std::fabs(detail::ShortestHueDeltaDeg(h, 102.0));
            double p = 0.0;
            if (dRed < 55.0) p += (55.0 - dRed) * 3.0;
            if (dYel < 24.0) p += (24.0 - dYel) * 1.5;
            p += std::fabs(detail::ShortestHueDeltaDeg(h, 165.0)) * 0.12;
            return p;
        };
        activeH = (scoreCandidate(sc1) <= scoreCandidate(sc2)) ? sc1 : sc2;
        // Ease muddy olive-yellow (92..126 deg) into warm honey (80 deg) or botanical sage (136 deg)
        // while staying >= 112 deg complementary from anchorH.
        if (activeH >= 92.0 && activeH < 126.0) {
            activeH = (anchorH < 248.0) ? 80.0 : 136.0;
        }
        // Keep clear semantic separation from Danger even when system color is exact cyan (~200 deg).
        if (std::fabs(detail::ShortestHueDeltaDeg(dangerH, activeH)) < 48.0) {
            const double side = (detail::ShortestHueDeltaDeg(dangerH, activeH) >= 0.0) ? 1.0 : -1.0;
            activeH = detail::WrapHueDeg(dangerH + side * 52.0);
        }
    }

    // 3. Warning / Attention ('warn'): soft warm sand-honey gently steered toward system complement,
    //    keeping warm readability for restart/update/gasp notices without glaring yellow-orange.
    const double warnShift = std::clamp(detail::ShortestHueDeltaDeg(76.0, compH) * 0.12, -10.0, 10.0);
    const double warnH     = detail::WrapHueDeg(76.0 + warnShift);

    // 4. Info / General secondary accent ('info'): stays right inside the system color's analogous
    //    neighborhood (max +/- 18 deg from anchorH) so the general UI never strays far from the
    //    user's Windows system color, while nudging cleanly away from dangerH on warm red/orange themes.
    double infoDelta = std::clamp(detail::ShortestHueDeltaDeg(anchorH, 245.0) * 0.18, -16.0, 16.0);
    double infoH     = detail::WrapHueDeg(anchorH + infoDelta);
    if (std::fabs(detail::ShortestHueDeltaDeg(infoH, dangerH)) < 32.0) {
        const double awaySign = (detail::ShortestHueDeltaDeg(dangerH, anchorH) >= 0.0) ? 1.0 : -1.0;
        infoH = detail::WrapHueDeg(dangerH + awaySign * 34.0);
    }

    pal.anchorHueDeg = anchorH;
    pal.activeHueDeg = activeH;
    pal.infoHueDeg   = infoH;
    pal.warnHueDeg   = warnH;
    pal.dangerHueDeg = dangerH;

    const double sysRad = anchorH * (detail::kPi / 180.0);
    const double sysA   = sysSurfC * std::cos(sysRad);
    const double sysB   = sysSurfC * std::sin(sysRad);

    auto buildTone = [&](double hDeg, double cBg, double cBd, double cTitle, double cDot, double bgSysMix) noexcept {
        const double rad = hDeg * (detail::kPi / 180.0);
        const double ca  = std::cos(rad);
        const double cb  = std::sin(rad);

        const double bgL  = isDark ? 0.262 : 0.962;
        const double bdL  = isDark ? 0.395 : 0.840;
        const double tiL  = isDark ? 0.848 : 0.362;
        const double dotL = isDark ? 0.655 : 0.505;
        const double togL = isDark ? 0.558 : 0.480;

        // Linear OKLab mixing gently pulls card/badge fills & borders toward the system surface
        // along a straight perceptual chord — unifying the UI inside the system color's atmosphere
        // without ever introducing muddy intermediate hues.
        const double effBgC = isDark ? cBg : (cBg * 0.82);
        const double bgA    = effBgC * ca * (1.0 - bgSysMix) + sysA * bgSysMix;
        const double bgB    = effBgC * cb * (1.0 - bgSysMix) + sysB * bgSysMix;

        const double effBdC = isDark ? cBd : (cBd * 1.05);
        const double bdMix  = bgSysMix * 0.65;
        const double bdA    = effBdC * ca * (1.0 - bdMix) + sysA * bdMix;
        const double bdB    = effBdC * cb * (1.0 - bdMix) + sysB * bdMix;

        ThemeToneColors out{};
        out.bg          = detail::OklabToRgbGamutSafe(bgL,  bgA, bgB);
        out.border      = detail::OklabToRgbGamutSafe(bdL,  bdA, bdB);
        out.title       = detail::OklabToRgbGamutSafe(tiL,  cTitle * ca, cTitle * cb);
        out.dot         = detail::OklabToRgbGamutSafe(dotL, cDot * ca,   cDot * cb);
        out.toggleTrack = detail::OklabToRgbGamutSafe(togL, cDot * ca,   cDot * cb);
        return out;
    };

    pal.active = buildTone(activeH, 0.030, 0.060, 0.088, 0.105, 0.30);
    pal.info   = buildTone(infoH,   0.026, 0.054, 0.084, 0.098, 0.28);
    pal.warn   = buildTone(warnH,   0.028, 0.058, 0.088, 0.104, 0.30);
    pal.danger = buildTone(dangerH, 0.032, 0.066, 0.094, 0.112, 0.26);
    pal.slate  = buildTone(anchorH, sysSurfC * 0.72, sysSurfC * 0.95, sysSurfC * 0.85, sysSurfC * 1.15, 0.50);

    // Subtle system-harmonized general UI surfaces (stays firmly in system color family!)
    const double sCBase = achromatic ? 0.004 : std::clamp(sC * 0.09, 0.007, 0.014);
    if (isDark) {
        pal.surface.cardBg        = detail::OklchToRgb(0.278, sCBase * 1.00, anchorH);
        pal.surface.cardBorder    = detail::OklchToRgb(0.365, sCBase * 1.30, anchorH);
        pal.surface.subtleSurface = detail::OklchToRgb(0.246, sCBase * 1.05, anchorH);
        pal.surface.tabStripBg    = detail::OklchToRgb(0.215, sCBase * 1.15, anchorH);
        pal.surface.tabHoverBg    = detail::OklchToRgb(0.254, sCBase * 1.10, anchorH);
        pal.surface.mutedText     = detail::OklchToRgb(0.708, sCBase * 1.25, anchorH);
    } else {
        pal.surface.cardBg        = detail::OklchToRgb(0.988, sCBase * 0.45, anchorH);
        pal.surface.cardBorder    = detail::OklchToRgb(0.916, sCBase * 0.95, anchorH);
        pal.surface.subtleSurface = detail::OklchToRgb(0.962, sCBase * 0.75, anchorH);
        pal.surface.tabStripBg    = detail::OklchToRgb(0.935, sCBase * 0.95, anchorH);
        pal.surface.tabHoverBg    = detail::OklchToRgb(0.964, sCBase * 0.80, anchorH);
        pal.surface.mutedText     = detail::OklchToRgb(0.545, sCBase * 1.20, anchorH);
    }

    // Comment pill accent (uses harmonized system-analogous info tone)
    pal.commentBg     = pal.info.bg;
    pal.commentBorder = pal.info.border;
    pal.commentIcon   = pal.info.title;

    // Performance monitor 6-series harmonized chart colors (clear pair separation, low glare)
    const double chartL = isDark ? 0.685 : 0.505;
    const double chartC = 0.104;
    const double ioSecH = detail::WrapHueDeg(anchorH + 34.0);
    const double cpuH   = detail::WrapHueDeg(infoH - 26.0);
    pal.charts.memPrimary   = pal.info.dot;
    pal.charts.memSecondary = pal.active.dot;
    pal.charts.ioPrimary    = pal.warn.dot;
    pal.charts.ioSecondary  = detail::OklchToRgb(chartL, chartC, ioSecH);
    pal.charts.cpuPrimary   = detail::OklchToRgb(chartL, chartC, cpuH);
    pal.charts.gpuSecondary = pal.danger.dot;

    return pal;
}

} // namespace saeot
