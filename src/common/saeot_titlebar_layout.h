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

} // namespace saeot
