#pragma once

#include "saeot_nfd.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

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

inline constexpr int ComputePsReadLine245CellWidth(wchar_t ch) noexcept {
    const uint32_t c = static_cast<uint32_t>(ch);
    if (c < 0x0100u) return 1;
    // Exact East Asian Wide ranges used by PSReadLine 2.1+ / 2.4.5 LengthInBufferCells(char)
    if ((c >= 0x1100u && c <= 0x115Fu) ||
        c == 0x2329u || c == 0x232Au ||
        (c >= 0x2E80u && c <= 0xA4CFu && c != 0x303Fu) ||
        (c >= 0xAC00u && c <= 0xD7A3u) ||
        (c >= 0xF900u && c <= 0xFAFFu) ||
        (c >= 0xFE10u && c <= 0xFE19u) ||
        (c >= 0xFE30u && c <= 0xFE6Fu) ||
        (c >= 0xFF00u && c <= 0xFF60u) ||
        (c >= 0xFFE0u && c <= 0xFFE6u)) {
        return 2;
    }
    return 1;
}

// Detects Windows conhost.exe's legacy non-LVB packed ReadConsoleOutputW layout:
// when a row contains 2-column East Asian Wide glyphs without COMMON_LVB_LEADING_BYTE /
// COMMON_LVB_TRAILING_BYTE flags (e.g. Windows PowerShell 5.1 in conhost.exe), conhost packs
// each 2-column glyph into 1 CHAR_INFO struct and zero-pads the unused tail slots with L'\0'.
inline bool IsConsoleRowPackedWide(const ConsoleBufferCellInfo* rowCells, size_t rowLen) noexcept {
    if (!rowCells || rowLen == 0u) return false;
    for (size_t i = 0u; i < rowLen; ++i) {
        if (rowCells[i].isLeading || rowCells[i].isTrailing) {
            return false; // Explicitly unpacked LVB lead/trail mode
        }
    }
    return rowCells[rowLen - 1u].ch == L'\0';
}

// Maps a PSReadLine 2.0.0 requested cursor coordinate `(reqX, reqY)` from buggy width space back
// to the exact real console cell coordinate `(outRealX, outRealY)` using the live screen buffer
// contents read starting at `(scanStartX, scanStartY)` (packed row-major, stride = `bufW` for
// multi-row scans or contiguous single-row slice starting at `scanStartX` when `singleRow == true`).
// Handles BOTH unpacked LVB rows (COMMON_LVB_LEADING/TRAILING_BYTE pairs) AND conhost.exe's
// non-LVB packed rows (where 2-column East Asian Wide glyphs occupy 1 CHAR_INFO + trailing L'\0').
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
        const bool packedWide = IsConsoleRowPackedWide(cells, cellCount);
        const int buggyTarget = reqX - scanStartX;
        int buggyAcc = 0;
        int realAcc  = 0;
        size_t i = 0u;
        bool sawDiscrepancy = false;

        while (i < cellCount && buggyAcc < buggyTarget) {
            const auto& c = cells[i];
            if (packedWide && c.ch == L'\0') {
                break;
            }
            if (c.isTrailing) {
                ++i;
                continue;
            }
            int realSpan = 1;
            size_t bufStep = 1u;
            if (c.isLeading) {
                realSpan = 2;
                bufStep  = 2u;
            } else if (packedWide && ComputePsReadLine245CellWidth(c.ch) == 2) {
                realSpan = 2;
                bufStep  = 1u;
            }
            int buggySpan = ComputePsReadLine200BuggyCellWidth(c.ch);
            if (realSpan == 2 && buggySpan < 2) buggySpan = 2;
            if (buggySpan != realSpan) sawDiscrepancy = true;

            if (buggyAcc + buggySpan > buggyTarget) {
                break;
            }
            buggyAcc += buggySpan;
            realAcc  += realSpan;
            i        += bufStep;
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

    auto getRowPacked = [&](int rowY) noexcept -> bool {
        if (rowY < scanStartY) return false;
        const size_t rOff = static_cast<size_t>(rowY - scanStartY) * static_cast<size_t>(bufW);
        if (rOff + static_cast<size_t>(bufW) > cellCount) return false;
        return IsConsoleRowPackedWide(cells + rOff, static_cast<size_t>(bufW));
    };

    bool curRowPacked  = getRowPacked(realRow);
    int  curRowCellIdx = 0;
    if (curRowPacked) {
        const size_t rOff = static_cast<size_t>(realRow - scanStartY) * static_cast<size_t>(bufW);
        int sc = 0;
        while (sc < scanStartX && curRowCellIdx < bufW) {
            const wchar_t pch = cells[rOff + static_cast<size_t>(curRowCellIdx)].ch;
            if (pch == L'\0') break;
            sc += (ComputePsReadLine245CellWidth(pch) == 2) ? 2 : 1;
            ++curRowCellIdx;
        }
    } else {
        curRowCellIdx = scanStartX;
    }

    while (buggyRow < reqY || (buggyRow == reqY && buggyCol < reqX)) {
        const size_t rOff = static_cast<size_t>(realRow - scanStartY) * static_cast<size_t>(bufW);
        const size_t idx  = rOff + static_cast<size_t>(curRowCellIdx);
        if (curRowCellIdx >= bufW || idx >= cellCount) break;

        const auto& c = cells[idx];
        if (curRowPacked && c.ch == L'\0') {
            realCol = 0;
            ++realRow;
            curRowPacked  = getRowPacked(realRow);
            curRowCellIdx = 0;
            continue;
        }
        if (c.isTrailing) {
            ++realCol;
            ++curRowCellIdx;
            if (realCol >= bufW) {
                realCol = 0;
                ++realRow;
                curRowPacked  = getRowPacked(realRow);
                curRowCellIdx = 0;
            }
            continue;
        }
        int realSpan = 1;
        int cellStep = 1;
        if (c.isLeading) {
            realSpan = 2;
            cellStep = 2;
        } else if (curRowPacked && ComputePsReadLine245CellWidth(c.ch) == 2) {
            realSpan = 2;
            cellStep = 1;
        }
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
            realCol = realSpan;
            ++realRow;
            curRowPacked  = getRowPacked(realRow);
            curRowCellIdx = cellStep;
        } else {
            realCol       += realSpan;
            curRowCellIdx += cellStep;
        }
        if (realCol >= bufW) {
            realCol = 0;
            ++realRow;
            curRowPacked  = getRowPacked(realRow);
            curRowCellIdx = 0;
        }
    }

    if (!sawDiscrepancy) return false;
    outRealX = std::clamp(realCol, 0, bufW - 1);
    outRealY = realRow;
    return (outRealX != reqX || outRealY != reqY);
}

// ============================================================================
// PowerShell 7 (PSReadLine 2.4.5+) & Windows PowerShell 5.1 NFD Caret Parity
//
// PSReadLine's `LengthInBufferCells(char c)` measures every UTF-16 code unit
// independently without Unicode grapheme-cluster awareness:
//   - Hangul L-Jamo (U+1100..U+115F) = 2, V/T-Jamo (U+1160..U+11FF) = 1
//     => NFD "한" (U+1112 U+1161 U+11AB) = 4 cells in PSReadLine vs 2 cells in
//        Windows Terminal (`OpenConsole --textMeasurement graphemes`)!
//   - Latin combining marks (U+0300..U+036F) = 1
//     => NFD "é" (`e` + U+0301) = 2 cells in PSReadLine vs 1 cell in WT!
//   - Japanese Kana Dakuten (U+3099..U+309A) = 2
//     => NFD "が" (`か` + U+3099) = 4 cells in PSReadLine vs 2 cells in WT!
//
// When NFD text enters PSReadLine (e.g. Tab-completion of an NFD filename on
// disk, command history recall, or unnormalized input), mapping PSReadLine's
// requested `SetConsoleCursorPosition` coordinate from PSReadLine's NFD width
// space back to `OpenConsole`'s grapheme-cluster cell space keeps caret drift
// strictly at 0 cells across both `pwsh.exe` and `powershell.exe`.
// ============================================================================

// Returns true iff `consoleWindowClass` identifies a ConPTY / OpenConsole pseudo-console
// (`"PseudoConsoleWindow"`, used by Windows Terminal `wt.exe` and ConPTY hosts where
// `OpenConsole --textMeasurement graphemes` collapses NFD clusters in the screen buffer).
// Classic `conhost.exe` uses `"ConsoleWindowClass"`, where the screen buffer keeps NFD jamo
// expanded per-cell and `ConhostLayoutTracker` handles visual compaction & caret mapping directly.
inline bool IsConPtyPseudoConsoleWindowClass(const wchar_t* consoleWindowClass) noexcept {
    if (!consoleWindowClass || consoleWindowClass[0] == L'\0') return false;
    return _wcsicmp(consoleWindowClass, L"PseudoConsoleWindow") == 0;
}

// Strips ANSI CSI/OSC escape sequences (e.g. PSReadLine syntax highlight colors `\x1B[93m`)
// from a console write chunk, appending pure printable user-buffer characters to `outPlain`
// while EXCLUDING PSReadLine's dim/italic inline history prediction ghost text (`\x1B[2m`/`\x1B[3m`,
// e.g. `<ESC>[97m<ESC>[2m<ESC>[3m...`) so ghost Jamo never merge onto the user's real NFD buffer!
inline void AppendAnsiStrippedConsoleText(
    const wchar_t* text,
    size_t len,
    std::wstring& outPlain,
    size_t maxCap,
    bool& inGhostStyle,
    bool& sawGhostText)
{
    if (!text || len == 0u || outPlain.size() >= maxCap) return;
    size_t i = 0u;
    while (i < len && outPlain.size() < maxCap) {
        const wchar_t ch = text[i];
        if (ch == 0x1Bu) {
            if (i + 1u < len && text[i + 1u] == L'[') {
                const size_t paramStart = i + 2u;
                i += 2u;
                while (i < len && !(text[i] >= 0x40u && text[i] <= 0x7Eu)) ++i;
                const wchar_t finalCh = (i < len) ? text[i] : 0;
                if (finalCh == L'm') {
                    // Parse SGR parameters accurately (skipping 38;2;r;g;b / 38;5;n extended color sub-params)
                    if (i == paramStart) {
                        inGhostStyle = false; // `\x1B[m` == SGR reset (0)
                    } else {
                        int params[16]{};
                        size_t pCount = 0u;
                        size_t p = paramStart;
                        while (p <= i && pCount < 16u) {
                            int val = 0;
                            while (p < i && text[p] >= L'0' && text[p] <= L'9') {
                                if (val < 10000) val = val * 10 + (text[p] - L'0');
                                ++p;
                            }
                            params[pCount++] = val;
                            if (p < i && text[p] == L';') {
                                ++p;
                            } else {
                                break;
                            }
                        }
                        for (size_t k = 0u; k < pCount; ++k) {
                            const int code = params[k];
                            if ((code == 38 || code == 48 || code == 58) && (k + 1u) < pCount) {
                                if (params[k + 1u] == 2) {
                                    k += 4u; // 38;2;R;G;B
                                    continue;
                                } else if (params[k + 1u] == 5) {
                                    k += 2u; // 38;5;idx
                                    continue;
                                }
                            }
                            if (code == 0 || code == 22 || code == 23) {
                                inGhostStyle = false;
                            } else if (code == 2 || code == 3) {
                                inGhostStyle = true;
                            }
                        }
                    }
                }
                if (i < len) ++i;
                continue;
            }
            if (i + 1u < len && text[i + 1u] == L']') {
                i += 2u;
                while (i < len) {
                    if (text[i] == 0x07u) { ++i; break; }
                    if (text[i] == 0x1Bu && i + 1u < len && text[i + 1u] == L'\\') { i += 2u; break; }
                    ++i;
                }
                continue;
            }
            i += (i + 1u < len) ? 2u : 1u;
            continue;
        }
        if (ch == L'\r' || ch == L'\n') {
            if (!inGhostStyle) outPlain.push_back(ch);
            else sawGhostText = true;
        } else if (ch >= 0x20u) {
            if (!inGhostStyle) outPlain.push_back(ch);
            else sawGhostText = true;
        }
        ++i;
    }
}

inline void AppendAnsiStrippedConsoleText(const wchar_t* text, size_t len, std::wstring& outPlain, size_t maxCap = 4096u) {
    bool inGhost = false;
    bool sawGhost = false;
    AppendAnsiStrippedConsoleText(text, len, outPlain, maxCap, inGhost, sawGhost);
}

// Computes the end coordinates of `renderedText` (starting at `anchorX, anchorY`) in BOTH
// PSReadLine's per-codepoint width space (`outPsX, outPsY`) and `OpenConsole --textMeasurement graphemes`
// composed cell space (`outRealX, outRealY`). Returns true iff NFD discrepancy exists.
inline bool ComputePsReadLineNfdEndCoords(
    int anchorX,
    int anchorY,
    int bufW,
    const wchar_t* renderedText,
    size_t renderedLen,
    bool isBuggyPsrl200,
    int& outPsX,
    int& outPsY,
    int& outRealX,
    int& outRealY) noexcept
{
    outPsX = outRealX = anchorX;
    outPsY = outRealY = anchorY;
    if (!renderedText || renderedLen < 2u || bufW <= 0) return false;
    if (!MightContainNfdSequence(renderedText, renderedLen)) return false;

    NfdComposeResult res{};
    if (!ComposeNfdToNfcWithClusters(renderedText, renderedLen, res) || !res.changed || res.nfcText.empty()) {
        return false;
    }

    int psCol = anchorX, psRow = anchorY;
    int realCol = anchorX, realRow = anchorY;
    bool sawDiscrepancy = false;

    size_t j = 0u;
    const size_t nfcLen = res.nfcText.size();
    while (j < nfcLen) {
        const uint32_t oStart = res.nfcOrigStart[j];
        const uint32_t oLen   = res.nfcOrigLen[j];
        size_t jEnd = j + 1u;
        while (jEnd < nfcLen && res.nfcOrigStart[jEnd] == oStart) ++jEnd;

        if (oLen == 1u && oStart < renderedLen && renderedText[oStart] == L'\n') {
            psCol = 0; ++psRow;
            realCol = 0; ++realRow;
            j = jEnd;
            continue;
        }
        if (oLen == 1u && oStart < renderedLen && renderedText[oStart] == L'\r') {
            psCol = 0; realCol = 0;
            j = jEnd;
            continue;
        }

        int psClusterW = 0;
        for (uint32_t k = 0u; k < oLen && (oStart + k) < renderedLen; ++k) {
            const wchar_t wc = renderedText[oStart + k];
            psClusterW += isBuggyPsrl200
                ? ComputePsReadLine200BuggyCellWidth(wc)
                : ComputePsReadLine245CellWidth(wc);
        }
        const int realClusterW = ComputeConhostNfcClusterWidth(res.nfcText.data() + j, jEnd - j, 1);
        if (psClusterW != realClusterW) sawDiscrepancy = true;

        if (psCol + psClusterW > bufW && psClusterW <= bufW) { psCol = 0; ++psRow; }
        psCol += psClusterW;
        while (psCol >= bufW) { psCol -= bufW; ++psRow; }

        if (realCol + realClusterW > bufW) { realCol = 0; ++realRow; }
        realCol += realClusterW;
        if (realCol >= bufW) { realCol = 0; ++realRow; }

        j = jEnd;
    }

    outPsX   = std::clamp(psCol, 0, bufW - 1);
    outPsY   = psRow;
    outRealX = std::clamp(realCol, 0, bufW - 1);
    outRealY = realRow;
    return sawDiscrepancy;
}

// Maps a PSReadLine requested cursor coordinate `(reqX, reqY)` from PSReadLine's per-codepoint
// NFD width space back to `OpenConsole --textMeasurement graphemes` composed cell space using
// the ANSI-stripped plain UTF-16 text rendered starting at `(anchorX, anchorY)`.
// Returns true iff the remapped coordinate differs from `(reqX, reqY)`.
inline bool RemapPsReadLineNfdCursorCoord(
    int anchorX,
    int anchorY,
    int reqX,
    int reqY,
    int bufW,
    const wchar_t* renderedText,
    size_t renderedLen,
    bool isBuggyPsrl200,
    int& outRealX,
    int& outRealY) noexcept
{
    outRealX = reqX;
    outRealY = reqY;
    if (!renderedText || renderedLen < 2u || bufW <= 0) return false;
    if (reqY < anchorY || (reqY == anchorY && reqX <= anchorX)) return false;
    if (!MightContainNfdSequence(renderedText, renderedLen)) return false;

    NfdComposeResult res{};
    if (!ComposeNfdToNfcWithClusters(renderedText, renderedLen, res) || !res.changed || res.nfcText.empty()) {
        return false;
    }

    int psCol   = anchorX;
    int psRow   = anchorY;
    int realCol = anchorX;
    int realRow = anchorY;
    bool sawDiscrepancy = false;

    size_t j = 0u;
    const size_t nfcLen = res.nfcText.size();
    while (j < nfcLen && (psRow < reqY || (psRow == reqY && psCol < reqX))) {
        const uint32_t oStart = res.nfcOrigStart[j];
        const uint32_t oLen   = res.nfcOrigLen[j];
        size_t jEnd = j + 1u;
        while (jEnd < nfcLen && res.nfcOrigStart[jEnd] == oStart) {
            ++jEnd;
        }

        // Handle explicit line breaks inside multi-line PowerShell input
        if (oLen == 1u && oStart < renderedLen && renderedText[oStart] == L'\n') {
            psCol = 0; ++psRow;
            realCol = 0; ++realRow;
            j = jEnd;
            continue;
        }
        if (oLen == 1u && oStart < renderedLen && renderedText[oStart] == L'\r') {
            psCol = 0;
            realCol = 0;
            j = jEnd;
            continue;
        }

        int psClusterW = 0;
        for (uint32_t k = 0u; k < oLen && (oStart + k) < renderedLen; ++k) {
            const wchar_t wc = renderedText[oStart + k];
            psClusterW += isBuggyPsrl200
                ? ComputePsReadLine200BuggyCellWidth(wc)
                : ComputePsReadLine245CellWidth(wc);
        }

        const int realClusterW = ComputeConhostNfcClusterWidth(
            res.nfcText.data() + j, jEnd - j, 1);

        if (psClusterW != realClusterW) {
            sawDiscrepancy = true;
        }

        // Advance PSReadLine coordinates (matching ConvertOffsetToPoint wrap behavior)
        if (psCol + psClusterW > bufW) {
            if (psClusterW <= bufW) {
                psCol = 0;
                ++psRow;
            }
        }
        if (psRow > reqY || (psRow == reqY && psCol >= reqX)) {
            break;
        }
        if (psRow == reqY && psCol + psClusterW > reqX) {
            // Caret requested inside an NFD cluster -> snap cleanly to start of that composed cluster
            break;
        }
        psCol += psClusterW;
        while (psCol >= bufW) {
            psCol -= bufW;
            ++psRow;
        }

        // Advance real terminal coordinates
        if (realCol + realClusterW > bufW) {
            realCol = 0;
            ++realRow;
        }
        realCol += realClusterW;
        if (realCol >= bufW) {
            realCol = 0;
            ++realRow;
        }

        j = jEnd;
    }

    if (!sawDiscrepancy) return false;
    // Preserve any trailing cells beyond the captured rendered text (e.g. spaces/ASCII typed past the NFD prefix)
    if (psRow == reqY && reqX > psCol) {
        const int rem = reqX - psCol;
        realCol += rem;
        while (realCol >= bufW) {
            realCol -= bufW;
            ++realRow;
        }
    }
    outRealX = std::clamp(realCol, 0, bufW - 1);
    outRealY = realRow;
    return (outRealX != reqX || outRealY != reqY);
}

} // namespace saeot
