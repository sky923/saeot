#pragma once

// ============================================================================
// saeot_theme_palette.h
// Monochromatic Windows-System-Color-Family Palette (OKLab/OKLCH)
//
// Design goals:
// 1. ALL UI surfaces, borders, subtle panels, status emphasis tones, badges,
//    toggle switches, and performance monitor charts stay strictly inside the
//    Windows System Accent Color's hue family (0 deg hue divergence).
// 2. Semantic and visual distinction across roles (Active/Primary, Info/Mid,
//    Notice/Highlight, Strong/Critical, Neutral/Slate, and dual-series charts)
//    is achieved purely through perceptual lightness (luminance), brightness/
//    chroma tiers, and crisp border/text highlights — never clashing rainbow hues.
// 3. Guaranteed WCAG AAA-grade text contrast (>= 7.0:1 for title on bg) and
//    crisp white-on-track legibility (>= 4.2:1 for toggle/InfoBadge fills)
//    across all 360 deg Windows accent colors & achromatic gray themes in both
//    Dark and Light modes.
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
    // Scale chroma smoothly with the user's Windows accent saturation:
    // - Achromatic/gray Windows themes stay refined neutral monochrome (cScale = 0.18).
    // - Chromatic Windows themes preserve their signature hue cleanly without neon glare.
    const double cScale   = achromatic ? 0.18 : std::clamp(sC / 0.125, 0.72, 1.05);
    const double sysSurfC = achromatic ? 0.005 : std::clamp(sC * 0.13, 0.010, 0.018);

    // Every emphasis role stays strictly within the Windows System Accent Color family (anchorH).
    pal.anchorHueDeg = anchorH;
    pal.activeHueDeg = anchorH;
    pal.infoHueDeg   = anchorH;
    pal.warnHueDeg   = anchorH;
    pal.dangerHueDeg = anchorH;

    const double rad = anchorH * (detail::kPi / 180.0);
    const double ca  = std::cos(rad);
    const double cb  = std::sin(rad);
    constexpr ThemeRgb kWhite{ 255, 255, 255 };

    auto makeToneColor = [&](double L, double C) noexcept -> ThemeRgb {
        const double effC = std::clamp(C, 0.0, 0.126);
        return detail::OklabToRgbGamutSafe(L, effC * ca, effC * cb);
    };

    auto buildMonochromeTone = [&](double bgL, double bgC,
                                   double bdL, double bdC,
                                   double tiL, double tiC,
                                   double dotL, double dotC,
                                   double togL, double togC) noexcept -> ThemeToneColors {
        ThemeToneColors out{};
        out.bg     = makeToneColor(bgL,  bgC);
        out.border = makeToneColor(bdL,  bdC);
        out.title  = makeToneColor(tiL,  tiC);
        out.dot    = makeToneColor(dotL, dotC);
        out.toggleTrack = makeToneColor(togL, togC);

        // Mathematically guarantee WCAG >= 7.0:1 for title on bg across all 360 deg hues (incl. yellow/lime).
        double curTiL = tiL;
        double curTiC = tiC;
        for (int iter = 0; iter < 14 && ComputeWcagContrastRatio(out.title, out.bg) < 7.05; ++iter) {
            curTiL = isDark ? std::min(0.992, curTiL + 0.025) : std::max(0.120, curTiL - 0.025);
            curTiC *= 0.90;
            out.title = makeToneColor(curTiL, curTiC);
        }

        // Mathematically guarantee crisp white glyphs/thumbs (>= 4.25:1) on toggle tracks & InfoBadges.
        double curTogL = togL;
        double curTogC = togC;
        for (int iter = 0; iter < 14 && ComputeWcagContrastRatio(kWhite, out.toggleTrack) < 4.25; ++iter) {
            curTogL = std::max(0.240, curTogL - 0.025);
            curTogC *= 0.94;
            out.toggleTrack = makeToneColor(curTogL, curTogC);
        }

        return out;
    };

    if (isDark) {
        // Dark Mode Tonal Hierarchy (all strictly at anchorH, distinguished by luminance, brightness & highlight):
        // - active (Primary / ON / 1st):  crisp vivid system accent surface & luminous highlight rim
        // - info   (Secondary / 2nd):     calmer, softer recessed mid-tint
        // - warn   (Notice / 3rd / '*'):  elevated bright frosted highlight fill & specular pale-accent border
        // - danger (Strong / Critical):   deep high-contrast backdrop & peak-brightness highlight outline
        // - slate  (Neutral / Off):       quiet low-chroma system-tinted neutral
        pal.active = buildMonochromeTone(
            0.275, 0.048 * cScale,
            0.530, 0.098 * cScale,
            0.895, 0.082 * cScale,
            0.695, 0.120 * cScale,
            0.545, 0.120 * cScale);
        pal.info = buildMonochromeTone(
            0.236, 0.022 * cScale,
            0.405, 0.046 * cScale,
            0.815, 0.048 * cScale,
            0.585, 0.070 * cScale,
            0.470, 0.070 * cScale);
        pal.warn = buildMonochromeTone(
            0.326, 0.036 * cScale,
            0.665, 0.072 * cScale,
            0.955, 0.034 * cScale,
            0.825, 0.060 * cScale,
            0.435, 0.088 * cScale);
        pal.danger = buildMonochromeTone(
            0.192, 0.052 * cScale,
            0.735, 0.120 * cScale,
            0.978, 0.020 * cScale,
            0.890, 0.078 * cScale,
            0.365, 0.112 * cScale);
        pal.slate = buildMonochromeTone(
            0.242, sysSurfC * 0.65,
            0.355, sysSurfC * 0.90,
            0.775, sysSurfC * 0.85,
            0.540, sysSurfC * 1.05,
            0.430, sysSurfC * 0.85);
    } else {
        // Light Mode Tonal Hierarchy (all strictly at anchorH, distinguished by luminance, brightness & highlight):
        // - active (Primary / ON / 1st):  crisp vivid accent wash & clean primary highlight border
        // - info   (Secondary / 2nd):     airy pale whisper-tint & gentle border
        // - warn   (Notice / 3rd / '*'):  deeper frosted accent surface & bold luminous highlight rim
        // - danger (Strong / Critical):   richest high-contrast surface & deepest outline & ink
        // - slate  (Neutral / Off):       quiet low-chroma system-tinted neutral
        pal.active = buildMonochromeTone(
            0.935, 0.036 * cScale,
            0.690, 0.095 * cScale,
            0.355, 0.114 * cScale,
            0.500, 0.120 * cScale,
            0.480, 0.120 * cScale);
        pal.info = buildMonochromeTone(
            0.970, 0.014 * cScale,
            0.840, 0.040 * cScale,
            0.430, 0.064 * cScale,
            0.610, 0.066 * cScale,
            0.525, 0.066 * cScale);
        pal.warn = buildMonochromeTone(
            0.890, 0.046 * cScale,
            0.580, 0.096 * cScale,
            0.270, 0.096 * cScale,
            0.415, 0.102 * cScale,
            0.410, 0.088 * cScale);
        pal.danger = buildMonochromeTone(
            0.846, 0.060 * cScale,
            0.435, 0.120 * cScale,
            0.200, 0.070 * cScale,
            0.335, 0.120 * cScale,
            0.340, 0.114 * cScale);
        pal.slate = buildMonochromeTone(
            0.954, sysSurfC * 0.50,
            0.845, sysSurfC * 0.85,
            0.420, sysSurfC * 0.80,
            0.555, sysSurfC * 0.95,
            0.520, sysSurfC * 0.80);
    }

    // Subtle system-harmonized general UI surfaces (strictly anchored to anchorH)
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

    // Comment pill accent (uses system-accent soft mid-tone)
    pal.commentBg     = pal.info.bg;
    pal.commentBorder = pal.info.border;
    pal.commentIcon   = pal.info.title;

    // Performance monitor 6-series monochromatic Windows-accent chart colors:
    // Each chart pairs a vivid primary system accent with a sharply distinct bright/deep highlight shade (|dL| >= 0.18).
    if (isDark) {
        pal.charts.memPrimary   = makeToneColor(0.640, 0.120 * cScale);
        pal.charts.memSecondary = makeToneColor(0.880, 0.042 * cScale);
        pal.charts.ioPrimary    = makeToneColor(0.715, 0.104 * cScale);
        pal.charts.ioSecondary  = makeToneColor(0.915, 0.030 * cScale);
        pal.charts.cpuPrimary   = makeToneColor(0.640, 0.120 * cScale);
        pal.charts.gpuSecondary = makeToneColor(0.865, 0.048 * cScale);
    } else {
        pal.charts.memPrimary   = makeToneColor(0.455, 0.120 * cScale);
        pal.charts.memSecondary = makeToneColor(0.680, 0.070 * cScale);
        pal.charts.ioPrimary    = makeToneColor(0.500, 0.110 * cScale);
        pal.charts.ioSecondary  = makeToneColor(0.300, 0.086 * cScale);
        pal.charts.cpuPrimary   = makeToneColor(0.460, 0.120 * cScale);
        pal.charts.gpuSecondary = makeToneColor(0.270, 0.092 * cScale);
    }

    return pal;
}

} // namespace saeot
