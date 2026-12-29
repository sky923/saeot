#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace saeot {

enum class TrayIconRenderMode : uint8_t {
    Active  = 0, // Razor-sharp monochrome pure white (#FFFFFF dark) / charcoal (#141414 light)
    Paused  = 1, // Authentic RGB LCD ClearType subpixel color fringing (zero horizontal fringe)
    Stopped = 2, // ClearType base + compact bottom-right Windows Security amber (#F59E0B) '!' badge
};

// Renders the redesigned Candidate 7 ("정자체 산세리프 옷", Ethernet-matched 13.4x13.4 inside 16x16)
// system tray icon into top-down straight (non-premultiplied) 32-bit BGRA pixels (sizePx * sizePx * 4 bytes).
// - sizePx: physical taskbar icon size (16 @ 100%, 20 @ 125%, 24 @ 150%, 32 @ 200%, 48 for balloons)
// - darkTaskbar: true when Windows taskbar is dark (SystemUsesLightTheme == 0)
// - mode: Active / Paused / Stopped
// - errorBadge: when true, overlays a high-visibility signal-red (#EF233C) circular '!' badge in the
//   bottom-right corner while preserving the full vivid base icon (especially razor-sharp Active white/charcoal).
bool RenderSaeotTrayIconBGRA(
    int sizePx,
    bool darkTaskbar,
    TrayIconRenderMode mode,
    std::vector<uint8_t>& outBgra,
    bool errorBadge = false) noexcept;

// Extracts the highest-resolution PNG-encoded layer (e.g. 256x256) from a Windows .ico byte buffer.
// Useful for loading the embedded RT_RCDATA(2) app icon directly into WinUI 3 BitmapImage without disk I/O.
bool ExtractLargestPngFromIcoBytes(
    const uint8_t* icoData,
    size_t icoSize,
    std::vector<uint8_t>& outPng,
    int* outWidth = nullptr,
    int* outHeight = nullptr) noexcept;

} // namespace saeot
