#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <algorithm>

namespace saeot {

// Returns true only when the calling thread is NOT already Per-Monitor DPI aware.
// Inside ScopedOverlayDpiContext (PER_MONITOR_AWARE_V2), both GetWindowRect and
// DWMWA_EXTENDED_FRAME_BOUNDS are already in physical screen pixels — calling
// PhysicalToLogicalPointForPerMonitorDPI on System-Aware windows (e.g. Notepad++)
// would wrongly convert physical bounds into the window's logical space on mixed-DPI displays!
inline constexpr bool ShouldConvertDwmExtRectWithP2L(DPI_AWARENESS threadAwareness) noexcept {
    return threadAwareness != DPI_AWARENESS_PER_MONITOR_AWARE;
}

// Computes the exact visible bottom Y (screen coordinates) of a Win32 caption bar.
// DWMWA_CAPTION_BUTTON_BOUNDS is relative to `winTop` (which sits at -inT above the monitor edge
// when maximized, e.g. -11px at 150% DPI). Anchoring `capBtnBottom` to `winTop` instead of `extTop`
// prevents maximized windows with an HMENU menu bar (e.g. Notepad++) from inflating caption height
// by +inT and pushing titlebar text down into the menu bar!
inline int ComputeMaximizedAwareCaptionBottom(
    int winTop,
    int extTop,
    int clientTop,
    int capBtnBottom,
    int capBtnH) noexcept
{
    const int topChromeH = clientTop - extTop;
    const int capBtnBottomScreen = winTop + capBtnBottom;
    const int capVisH = (capBtnBottomScreen > extTop + 8)
        ? (capBtnBottomScreen - extTop)
        : capBtnH;
    return extTop + std::min<int>(topChromeH, capVisH + 1);
}

// Computes the exact horizontal left padding (from extRc.left to title text origin) matching
// Windows 11 native DWM across both normal and maximized windows at all DPIs.
inline int ComputeCaptionLeftPad(
    bool isMaximized,
    bool hasIcon,
    int extOff,
    int borderPx,
    int iconW,
    UINT dpi) noexcept
{
    const int effDpi = (dpi >= 96u && dpi <= 576u) ? static_cast<int>(dpi) : 96;
    int basePad = MulDiv(2, effDpi, 96);
    if (!isMaximized) {
        const int clampedExtOff = std::clamp<int>(extOff, 0, MulDiv(24, effDpi, 96));
        const int clampedBorder = std::clamp<int>(borderPx, 1, MulDiv(4, effDpi, 96));
        basePad = clampedExtOff + 2 * clampedBorder;
    }
    const int iconGap = MulDiv(5, effDpi, 96);
    return basePad + (hasIcon ? (iconW + iconGap) : 0);
}

// Computes the patched LOGFONT.lfHeight for a Windows UI component font size override while
// remaining 100% accurate on mixed-DPI multi-monitor displays:
// - When explicitDpi is known (e.g. SystemParametersInfoForDpi or window-DC GetDpiForWindow),
//   uses exact `-MulDiv(targetSizePt, explicitDpi, 72)`.
// - When explicitDpi == 0 (e.g. GetThemeSysFont on an OpenThemeDataForDpi handle whose per-monitor
//   DPI is already baked into origHeight!) and origHeight != 0, scales origHeight proportionally by
//   targetSizePt / nativeSizePt so secondary 4K/2K monitors never get overwritten with primary DPI!
// - Otherwise falls back to systemFallbackDpi.
inline LONG ComputePerMonitorMetricFontHeight(
    LONG origHeight,
    int targetSizePt,
    int nativeSizePt,
    UINT explicitDpi,
    UINT systemFallbackDpi = 96u) noexcept
{
    if (targetSizePt <= 0) return origHeight;
    if (explicitDpi >= 72u && explicitDpi <= 576u) {
        return -MulDiv(targetSizePt, static_cast<int>(explicitDpi), 72);
    }
    if (origHeight != 0 && nativeSizePt >= 6 && nativeSizePt <= 72) {
        if (targetSizePt == nativeSizePt) return origHeight;
        const double scaled = static_cast<double>(origHeight) *
                              (static_cast<double>(targetSizePt) / static_cast<double>(nativeSizePt));
        LONG res = static_cast<LONG>(scaled >= 0.0 ? (scaled + 0.5) : (scaled - 0.5));
        if (res == 0) res = (origHeight < 0) ? -1 : 1;
        return res;
    }
    const UINT fallback = (systemFallbackDpi >= 72u && systemFallbackDpi <= 576u) ? systemFallbackDpi : 96u;
    return -MulDiv(targetSizePt, static_cast<int>(fallback), 72);
}

// Returns true when GDI+ Graphics DPI matches an HDC on either single-monitor OR mixed-DPI
// multi-monitor displays. On Windows, GetDeviceCaps(hdc, LOGPIXELSX/Y) ALWAYS returns the primary
// monitor's system DPI even for a Per-Monitor V2 window DC on a secondary monitor with different DPI;
// accepting exact match against EITHER dcDpi OR GetDpiForWindow(WindowFromDC(hdc)) prevents GDI+
// hooks from silently bailing out on mixed-DPI secondary monitors while still rejecting printers/scaled DCs.
inline bool IsGdiPlusDpiCompatibleWithDc(
    float gpDpiX,
    float gpDpiY,
    int dcDpiX,
    int dcDpiY,
    UINT winDpi = 0u) noexcept
{
    if (gpDpiX <= 1.0f || gpDpiY <= 1.0f) return true;
    const float diffXY = (gpDpiX > gpDpiY) ? (gpDpiX - gpDpiY) : (gpDpiY - gpDpiX);
    if (diffXY > 0.5f) return false;

    auto absf = [](float v) noexcept { return v < 0.0f ? -v : v; };
    const bool matchDc =
        (dcDpiX > 0 && dcDpiY > 0 &&
         absf(gpDpiX - static_cast<float>(dcDpiX)) <= 1.5f &&
         absf(gpDpiY - static_cast<float>(dcDpiY)) <= 1.5f);
    if (matchDc) return true;

    if (winDpi >= 72u && winDpi <= 576u) {
        const float wd = static_cast<float>(winDpi);
        if (absf(gpDpiX - wd) <= 1.5f && absf(gpDpiY - wd) <= 1.5f) {
            return true;
        }
    }
    return false;
}

} // namespace saeot
