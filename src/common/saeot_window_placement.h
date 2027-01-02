#pragma once

// ============================================================================
// saeot_window_placement.h
// Pure Settings Window Placement & Sidebar Menu State Restoration Engine
//
// Guarantees:
// 1. Remembers & restores exact window position (including negative multi-monitor
//    coordinates), size, maximized state, and sidebar menu collapsed state.
// 2. When display topology, resolution, or DPI scaling changes such that restoring
//    the saved position/size would clip, overflow, or strand the window off-screen,
//    ALWAYS preserves the user's sidebar menu collapsed state (`navPaneOpen`) while
//    smoothly placing & sizing the window within the current monitor's work area.
// ============================================================================

#include <algorithm>
#include <cstdint>
#include <vector>

namespace saeot {

constexpr int32_t  kSettingsWinDefaultDipW = 1060;
constexpr int32_t  kSettingsWinDefaultDipH = 840;
constexpr int32_t  kSettingsWinMinDipW     = 460;
constexpr int32_t  kSettingsWinMinDipH     = 420;
constexpr int32_t  kSettingsWinMarginDip   = 24;
constexpr int32_t  kSettingsWinTitleDipH   = 44;

struct SettingsWindowSavedState {
    bool     hasGeometry = false;
    int32_t  x           = 0;
    int32_t  y           = 0;
    int32_t  width       = 0;
    int32_t  height      = 0;
    uint32_t dpi         = 96;
    bool     maximized   = false;
    bool     navPaneOpen = true;
};

struct DisplayWorkAreaInfo {
    int32_t  left      = 0;
    int32_t  top       = 0;
    int32_t  right     = 0;
    int32_t  bottom    = 0;
    uint32_t dpi       = 96;
    bool     isPrimary = false;
};

struct ResolvedWindowPlacement {
    int32_t x                = 0;
    int32_t y                = 0;
    int32_t width            = kSettingsWinDefaultDipW;
    int32_t height           = kSettingsWinDefaultDipH;
    bool    maximized        = false;
    bool    navPaneOpen      = true;
    bool    restoredExact    = false;
    bool    usedSafeFallback = false;
};

namespace detail {

inline uint32_t SanitizeWindowDpi(uint32_t dpi) noexcept {
    if (dpi < 96u || dpi > 576u) return 96u;
    return dpi;
}

inline int32_t ScaleWindowDip(int32_t dip, uint32_t dpi) noexcept {
    const int64_t num = static_cast<int64_t>(dip) * static_cast<int64_t>(SanitizeWindowDpi(dpi));
    return static_cast<int32_t>((num >= 0) ? ((num + 48) / 96) : ((num - 48) / 96));
}

inline int32_t ScaleByDpiRatio(int32_t px, uint32_t toDpi, uint32_t fromDpi) noexcept {
    const int64_t from = static_cast<int64_t>(SanitizeWindowDpi(fromDpi));
    const int64_t to   = static_cast<int64_t>(SanitizeWindowDpi(toDpi));
    const int64_t num  = static_cast<int64_t>(px) * to;
    return static_cast<int32_t>((num >= 0) ? ((num + from / 2) / from) : ((num - from / 2) / from));
}

inline int64_t ComputeRectIntersectionArea(
    int32_t ax1, int32_t ay1, int32_t ax2, int32_t ay2,
    int32_t bx1, int32_t by1, int32_t bx2, int32_t by2) noexcept
{
    const int64_t ix1 = std::max(ax1, bx1);
    const int64_t iy1 = std::max(ay1, by1);
    const int64_t ix2 = std::min(ax2, bx2);
    const int64_t iy2 = std::min(ay2, by2);
    if (ix2 <= ix1 || iy2 <= iy1) return 0;
    return (ix2 - ix1) * (iy2 - iy1);
}

inline ResolvedWindowPlacement MakeSafeCenteredPlacement(
    const DisplayWorkAreaInfo& mon,
    bool navPaneOpen,
    bool isFallback) noexcept
{
    ResolvedWindowPlacement out{};
    const uint32_t dpi   = SanitizeWindowDpi(mon.dpi);
    const int32_t  workW = std::max<int32_t>(320, mon.right  - mon.left);
    const int32_t  workH = std::max<int32_t>(240, mon.bottom - mon.top);

    const int32_t margin = ScaleWindowDip(kSettingsWinMarginDip, dpi);
    const int32_t minW   = std::min(workW, ScaleWindowDip(kSettingsWinMinDipW, dpi));
    const int32_t minH   = std::min(workH, ScaleWindowDip(kSettingsWinMinDipH, dpi));
    const int32_t availW = std::max(minW, workW - 2 * margin);
    const int32_t availH = std::max(minH, workH - 2 * margin);
    const int32_t defW   = ScaleWindowDip(kSettingsWinDefaultDipW, dpi);
    const int32_t defH   = ScaleWindowDip(kSettingsWinDefaultDipH, dpi);

    out.width            = std::clamp(defW, minW, availW);
    out.height           = std::clamp(defH, minH, availH);
    out.x                = mon.left + (workW - out.width) / 2;
    out.y                = mon.top  + (workH - out.height) / 2;
    out.maximized        = false;
    out.navPaneOpen      = navPaneOpen;
    out.restoredExact    = false;
    out.usedSafeFallback = isFallback;
    return out;
}

} // namespace detail

inline ResolvedWindowPlacement ResolveSettingsWindowPlacement(
    const SettingsWindowSavedState& saved,
    const std::vector<DisplayWorkAreaInfo>& monitors) noexcept
{
    DisplayWorkAreaInfo fallbackMon{};
    fallbackMon.left      = 0;
    fallbackMon.top       = 0;
    fallbackMon.right     = 1920;
    fallbackMon.bottom    = 1040;
    fallbackMon.dpi       = 96;
    fallbackMon.isPrimary = true;

    const DisplayWorkAreaInfo* primaryMon = nullptr;
    for (const auto& m : monitors) {
        if (m.right <= m.left || m.bottom <= m.top) continue;
        if (!primaryMon || m.isPrimary) {
            primaryMon = &m;
            if (m.isPrimary) break;
        }
    }
    if (!primaryMon) {
        primaryMon = &fallbackMon;
    }

    // First run or no valid saved geometry -> clean centered default on primary monitor
    if (!saved.hasGeometry || saved.width <= 0 || saved.height <= 0 ||
        saved.width > 32768 || saved.height > 32768) {
        return detail::MakeSafeCenteredPlacement(*primaryMon, saved.navPaneOpen, /*isFallback=*/false);
    }

    const int32_t sx1 = saved.x;
    const int32_t sy1 = saved.y;
    const int32_t sx2 = saved.x + saved.width;
    const int32_t sy2 = saved.y + saved.height;
    const int64_t savedArea = static_cast<int64_t>(saved.width) * static_cast<int64_t>(saved.height);

    const DisplayWorkAreaInfo* bestMon = nullptr;
    int64_t bestArea = 0;
    for (const auto& m : monitors) {
        if (m.right <= m.left || m.bottom <= m.top) continue;
        const int64_t area = detail::ComputeRectIntersectionArea(
            sx1, sy1, sx2, sy2, m.left, m.top, m.right, m.bottom);
        if (area > bestArea) {
            bestArea = area;
            bestMon  = &m;
        }
    }

    // Disconnected / rearranged monitor: saved window is off-screen or < 50% visible on any monitor.
    // Always preserve sidebar menu collapsed state while choosing a comfortable centered geometry on primary.
    if (!bestMon || savedArea <= 0 || (bestArea * 100) < (savedArea * 50)) {
        return detail::MakeSafeCenteredPlacement(*primaryMon, saved.navPaneOpen, /*isFallback=*/true);
    }

    const uint32_t monDpi   = detail::SanitizeWindowDpi(bestMon->dpi);
    const uint32_t savedDpi = detail::SanitizeWindowDpi(saved.dpi);
    const int32_t  workW    = bestMon->right  - bestMon->left;
    const int32_t  workH    = bestMon->bottom - bestMon->top;
    const int32_t  margin   = detail::ScaleWindowDip(kSettingsWinMarginDip, monDpi);
    const int32_t  minW     = std::min(workW, detail::ScaleWindowDip(kSettingsWinMinDipW, monDpi));
    const int32_t  minH     = std::min(workH, detail::ScaleWindowDip(kSettingsWinMinDipH, monDpi));
    const int32_t  availW   = std::max(minW, workW - 2 * margin);
    const int32_t  availH   = std::max(minH, workH - 2 * margin);

    // DPI scaling changed on the host monitor: rescale logical dimensions cleanly & clamp into work area
    if (savedDpi != monDpi) {
        ResolvedWindowPlacement out{};
        const int32_t scaledW = detail::ScaleByDpiRatio(saved.width,  monDpi, savedDpi);
        const int32_t scaledH = detail::ScaleByDpiRatio(saved.height, monDpi, savedDpi);
        out.width  = std::clamp(scaledW, minW, availW);
        out.height = std::clamp(scaledH, minH, availH);

        const int32_t cx = sx1 + saved.width / 2;
        const int32_t cy = sy1 + saved.height / 2;
        if (cx >= bestMon->left && cx <= bestMon->right &&
            cy >= bestMon->top  && cy <= bestMon->bottom) {
            out.x = std::clamp(cx - out.width / 2,  bestMon->left, bestMon->right  - out.width);
            out.y = std::clamp(cy - out.height / 2, bestMon->top,  bestMon->bottom - out.height);
        } else {
            out.x = bestMon->left + (workW - out.width) / 2;
            out.y = bestMon->top  + (workH - out.height) / 2;
        }
        out.maximized        = saved.maximized;
        out.navPaneOpen      = saved.navPaneOpen;
        out.restoredExact    = false;
        out.usedSafeFallback = true;
        return out;
    }

    // Resolution decreased so saved window no longer fits inside the monitor's work area ->
    // fall back to a well-proportioned centered size on this monitor (preserving navPaneOpen!).
    if (saved.width > workW || saved.height > workH) {
        ResolvedWindowPlacement out = detail::MakeSafeCenteredPlacement(*bestMon, saved.navPaneOpen, /*isFallback=*/true);
        out.maximized = saved.maximized;
        return out;
    }

    // Saved size is below usable minimum -> expand to minimum & clamp neatly inside work area
    if (saved.width < minW || saved.height < minH) {
        ResolvedWindowPlacement out{};
        out.width            = std::clamp(saved.width,  minW, workW);
        out.height           = std::clamp(saved.height, minH, workH);
        out.x                = std::clamp(saved.x, bestMon->left, bestMon->right  - out.width);
        out.y                = std::clamp(saved.y, bestMon->top,  bestMon->bottom - out.height);
        out.maximized        = saved.maximized;
        out.navPaneOpen      = saved.navPaneOpen;
        out.restoredExact    = false;
        out.usedSafeFallback = true;
        return out;
    }

    // Verify titlebar grab strip reachability & comfortable visibility (>= 75%)
    const int32_t titleH      = detail::ScaleWindowDip(kSettingsWinTitleDipH, monDpi);
    const int32_t minGrabW    = std::min(saved.width, detail::ScaleWindowDip(120, monDpi));
    const int32_t tbLeft      = std::max(sx1, bestMon->left);
    const int32_t tbRight     = std::min(sx2, bestMon->right);
    const int32_t topSlack    = detail::ScaleWindowDip(8, monDpi);
    const bool titlebarOk     = (tbRight - tbLeft >= minGrabW) &&
                                (sy1 >= bestMon->top - topSlack) &&
                                (sy1 + titleH <= bestMon->bottom);
    const bool mostlyVisible  = (bestArea * 100) >= (savedArea * 75);

    if (titlebarOk && mostlyVisible) {
        ResolvedWindowPlacement out{};
        out.x                = saved.x;
        out.y                = saved.y;
        out.width            = saved.width;
        out.height           = saved.height;
        out.maximized        = saved.maximized;
        out.navPaneOpen      = saved.navPaneOpen;
        out.restoredExact    = true;
        out.usedSafeFallback = false;
        return out;
    }

    // Partially clipped after monitor offset/taskbar shift (50..74% visible or titlebar clipped):
    // keep saved size (already fits work area) and slide cleanly inside the monitor's work area.
    ResolvedWindowPlacement out{};
    out.width            = saved.width;
    out.height           = saved.height;
    out.x                = std::clamp(saved.x, bestMon->left, bestMon->right  - out.width);
    out.y                = std::clamp(saved.y, bestMon->top,  bestMon->bottom - out.height);
    out.maximized        = saved.maximized;
    out.navPaneOpen      = saved.navPaneOpen;
    out.restoredExact    = false;
    out.usedSafeFallback = true;
    return out;
}

} // namespace saeot
