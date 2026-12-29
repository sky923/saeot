#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace saeot {

// ============================================================================
// Windows PowerShell 5.1 (PSReadLine 2.0.0) Buffer-Cell Width Bug Parity
//
// Windows 11 ships Microsoft.PowerShell.PSReadLine.dll 2.0.0 (10.0.26100.*)
// with a servicing typo in PSConsoleReadLine.LengthInBufferCells(char c):
//   intended: (c == 0x2189) || (c >= 0xFFE0 && c <= 0xFFE6)
//   compiled: (c >= 0x2189 && c <= 0xFFE6)
// This misreports EVERY narrow symbol in U+2189..U+FFE6 (including Apple Logo
// U+F8FF, macOS keyboard symbols U+2318/U+2325/U+21E7/U+2303, math/box symbols)
// as 2 console cells instead of 1, causing SetConsoleCursorPosition to jump
// +1 extra cell right per symbol (emitting `<ESC>[N C` in Windows Terminal!).
// ============================================================================

// Scans a PE/IL buffer (mapped Microsoft.PowerShell.PSReadLine.dll) for the exact
// 19-byte buggy IL sequence in PSConsoleReadLine.LengthInBufferCells(char):
//   ldarg.0; ldc.i4 0x2189; blt.s <off>; ldarg.0; ldc.i4 0xFFE6; cgt; ldc.i4.0; ceq
// Automatically returns false on fixed/upgraded PSReadLine 2.1+/2.4.5+!
inline bool BufferContainsPsReadLine200WidthBug(const uint8_t* data, size_t len) noexcept {
    if (!data || len < 19u) return false;
    static constexpr uint8_t kPrefix[7] = { 0x02, 0x20, 0x89, 0x21, 0x00, 0x00, 0x32 };
    static constexpr uint8_t kSuffix[11] = { 0x02, 0x20, 0xE6, 0xFF, 0x00, 0x00, 0xFE, 0x02, 0x16, 0xFE, 0x01 };
    const size_t limit = len - 19u;
    for (size_t i = 0; i <= limit; ++i) {
        if (data[i] != 0x02 || data[i + 1u] != 0x20 || data[i + 2u] != 0x89 || data[i + 3u] != 0x21) {
            continue;
        }
        bool ok = true;
        for (size_t k = 0; k < 7u; ++k) {
            if (data[i + k] != kPrefix[k]) { ok = false; break; }
        }
        if (!ok) continue;
        // Byte at i+7 is the short branch displacement (0x0D on Win11 26100/26300); allow any byte
        for (size_t k = 0; k < 11u; ++k) {
            if (data[i + 8u + k] != kSuffix[k]) { ok = false; break; }
        }
        if (ok) return true;
    }
    return false;
}

// Exact mirror of Windows 11 PSReadLine 2.0.0 PSConsoleReadLine.LengthInBufferCells(char c)
// for rendered screen-buffer characters.
inline constexpr int ComputePsReadLine200BuggyCellWidth(wchar_t ch) noexcept {
    const uint32_t c = static_cast<uint32_t>(ch);
    if (c < 0x0100u) return 1;

    // Genuine East Asian Wide ranges (real width == 2, buggy width == 2)
    if ((c >= 0x1100u && c <= 0x115Fu) ||
        c == 0x2329u || c == 0x232Au ||
        (c >= 0x2E80u && c <= 0xA4CFu && c != 0x303Fu) ||
        (c >= 0xAC00u && c <= 0xD7A3u) ||
        (c >= 0xF900u && c <= 0xFAFFu) ||
        (c >= 0xFE10u && c <= 0xFE19u) ||
        (c >= 0xFE30u && c <= 0xFE6Fu) ||
        (c >= 0xFF00u && c <= 0xFF60u)) {
        return 2;
    }

    // Buggy PSReadLine 2.0.0 servicing ranges (misreported as 2 cells despite 1-cell rendering)
    if ((c >= 0x2153u && c <= 0x2154u) ||
        (c >= 0x215Bu && c <= 0x215Eu) ||
        (c >= 0x2160u && c <= 0x216Bu) ||
        (c >= 0x2170u && c <= 0x2179u) ||
        (c >= 0x2189u && c <= 0xFFE6u)) {
        return 2;
    }

    return 1;
}

struct ConsoleBufferCellInfo {
    wchar_t ch = L' ';
    bool    isLeading  = false;
    bool    isTrailing = false;
};

// Maps a PSReadLine 2.0.0 requested cursor coordinate `(reqX, reqY)` from buggy width space back
// to the exact real console cell coordinate `(outRealX, outRealY)` using the live screen buffer
// contents read starting at `(scanStartX, scanStartY)` (packed row-major, stride = `bufW` for
// multi-row scans or contiguous single-row slice starting at `scanStartX` when `singleRow == true`).
// Returns true iff the mapped coordinate differs from `(reqX, reqY)`.
inline bool RemapPsReadLine200CursorCoord(
    int scanStartX,
    int scanStartY,
    int reqX,
    int reqY,
    int bufW,
    const ConsoleBufferCellInfo* cells,
    size_t cellCount,
    bool singleRow,
    int& outRealX,
    int& outRealY) noexcept
{
    outRealX = reqX;
    outRealY = reqY;
    if (!cells || cellCount == 0u || bufW <= 0) return false;
    if (reqY < scanStartY || (reqY == scanStartY && reqX <= scanStartX)) return false;

    if (singleRow && reqY == scanStartY) {
        const int buggyTarget = reqX - scanStartX;
        int buggyAcc = 0;
        int realAcc  = 0;
        size_t i = 0u;
        bool sawDiscrepancy = false;

        while (i < cellCount && buggyAcc < buggyTarget) {
            const auto& c = cells[i];
            if (c.isTrailing) {
                ++i;
                continue;
            }
            const int realSpan = c.isLeading ? 2 : 1;
            int buggySpan = ComputePsReadLine200BuggyCellWidth(c.ch);
            if (realSpan == 2 && buggySpan < 2) buggySpan = 2;
            if (buggySpan != realSpan) sawDiscrepancy = true;

            if (buggyAcc + buggySpan > buggyTarget) {
                break;
            }
            buggyAcc += buggySpan;
            realAcc  += realSpan;
            i        += static_cast<size_t>(realSpan);
        }

        if (!sawDiscrepancy) return false;
        const int rem = buggyTarget - buggyAcc;
        const int mappedX = std::clamp(scanStartX + realAcc + rem, 0, bufW - 1);
        outRealX = mappedX;
        outRealY = reqY;
        return (outRealX != reqX || outRealY != reqY);
    }

    // Multi-row soft-wrap scan: `cells` covers rows `[scanStartY .. reqY]` with width `bufW`
    // starting at column 0 of `scanStartY` (cell index `(row - scanStartY) * bufW + col`).
    int buggyCol = scanStartX;
    int buggyRow = scanStartY;
    int realCol  = scanStartX;
    int realRow  = scanStartY;
    bool sawDiscrepancy = false;

    while (buggyRow < reqY || (buggyRow == reqY && buggyCol < reqX)) {
        const size_t idx = static_cast<size_t>(realRow - scanStartY) * static_cast<size_t>(bufW) +
                           static_cast<size_t>(realCol);
        if (idx >= cellCount) break;

        const auto& c = cells[idx];
        if (c.isTrailing) {
            ++realCol;
            if (realCol >= bufW) { realCol = 0; ++realRow; }
            continue;
        }
        const int realSpan = c.isLeading ? 2 : 1;
        int buggySpan = ComputePsReadLine200BuggyCellWidth(c.ch);
        if (realSpan == 2 && buggySpan < 2) buggySpan = 2;
        if (buggySpan != realSpan) sawDiscrepancy = true;

        // Match PSReadLine ConvertOffsetToPoint wrap when a 2-cell glyph hits the last column
        if (buggyCol + buggySpan > bufW) {
            buggyCol = 0;
            ++buggyRow;
            if (buggyRow > reqY || (buggyRow == reqY && buggyCol >= reqX)) {
                break;
            }
        }
        if (buggyRow == reqY && buggyCol + buggySpan > reqX) {
            break;
        }
        buggyCol += buggySpan;
        if (buggyCol >= bufW) {
            buggyCol = 0;
            ++buggyRow;
        }

        if (realCol + realSpan > bufW) {
            realCol = 0;
            ++realRow;
        }
        realCol += realSpan;
        if (realCol >= bufW) {
            realCol = 0;
            ++realRow;
        }
    }

    if (!sawDiscrepancy) return false;
    outRealX = std::clamp(realCol, 0, bufW - 1);
    outRealY = realRow;
    return (outRealX != reqX || outRealY != reqY);
}

} // namespace saeot
