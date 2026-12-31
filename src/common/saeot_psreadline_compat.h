#pragma once

#include "saeot_nfd.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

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
    // Windows 11 servicing PSReadLine 2.0.0 returns 0 for UTF-16 low surrogates (high surrogate = 2 -> pair = 2)
    if (c >= 0xDC00u && c <= 0xDFFFu) return 0;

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

// ============================================================================
// PowerShell 7 (PSReadLine 2.4.5+) & Windows PowerShell 5.1 Unified Grapheme
// (Emoji + NFD) Caret Parity & Atomic Emoji Editing for Windows Terminal/ConPTY
// ============================================================================

// Exact Unicode 16.0 BMP Emoji_Presentation=Yes table (all BMP codepoints that
// OpenConsole `--textMeasurement graphemes` renders as 2 columns even without U+FE0F,
// whereas PSReadLine 2.4.5's LengthInBufferCells(char) undercounts them as 1 column!).
inline constexpr bool IsUnicodeBmpEmojiPresentation(uint32_t cp) noexcept {
    if (cp < 0x231Au || cp > 0x2B55u) return false;
    if (cp == 0x231Au || cp == 0x231Bu) return true; // ⌚⌛
    if (cp >= 0x23E9u && cp <= 0x23ECu) return true; // ⏩⏪⏫⏬
    if (cp == 0x23F0u || cp == 0x23F3u) return true; // ⏰⏳
    if (cp == 0x25FDu || cp == 0x25FEu) return true; // ◽◾
    if (cp == 0x2614u || cp == 0x2615u) return true; // ☔☕
    if (cp >= 0x2648u && cp <= 0x2653u) return true; // ♈..♓
    if (cp == 0x267Fu || cp == 0x2693u || cp == 0x26A1u) return true; // ♿⚓⚡
    if (cp == 0x26AAu || cp == 0x26ABu) return true; // ⚪⚫
    if (cp == 0x26BDu || cp == 0x26BEu) return true; // ⚽⚾
    if (cp == 0x26C4u || cp == 0x26C5u) return true; // ⛄⛅
    if (cp == 0x26CEu || cp == 0x26D4u || cp == 0x26EAu) return true; // ⛎⛔⛪
    if (cp == 0x26F2u || cp == 0x26F3u || cp == 0x26F5u || cp == 0x26FAu || cp == 0x26FDu) return true; // ⛲⛳⛵⛺⛽
    if (cp == 0x2705u || cp == 0x270Au || cp == 0x270Bu || cp == 0x2728u) return true; // ✅✊✋✨
    if (cp == 0x274Cu || cp == 0x274Eu) return true; // ❌❎
    if (cp >= 0x2753u && cp <= 0x2755u) return true; // ❓❔❕
    if (cp == 0x2757u) return true;                  // ❗
    if (cp >= 0x2795u && cp <= 0x2797u) return true; // ➕➖➗
    if (cp == 0x27B0u || cp == 0x27BFu) return true; // ➰➿
    if (cp == 0x2B1Bu || cp == 0x2B1Cu || cp == 0x2B50u || cp == 0x2B55u) return true; // ⬛⬜⭐⭕
    return false;
}

inline constexpr bool IsWtEmojiClusterBase(uint32_t cp) noexcept {
    if (cp >= 0x1F3FBu && cp <= 0x1F3FFu) return false; // Fitzpatrick modifier alone is not a base
    if (cp >= 0x1F000u && cp <= 0x1FAFFu) return true;
    if (cp >= 0x2600u && cp <= 0x27BFu) return true;
    if (cp >= 0x2300u && cp <= 0x23FFu) return true;
    if (cp >= 0x25A0u && cp <= 0x25FFu) return true;
    if (cp >= 0x2B00u && cp <= 0x2BFFu) return true;
    if (cp == 0x00A9u || cp == 0x00AEu ||
        cp == 0x203Cu || cp == 0x2049u || cp == 0x2122u || cp == 0x2139u ||
        (cp >= 0x2194u && cp <= 0x2199u) || cp == 0x21A9u || cp == 0x21AAu ||
        cp == 0x24C2u || cp == 0x2934u || cp == 0x2935u ||
        cp == 0x3030u || cp == 0x303Du || cp == 0x3297u || cp == 0x3299u) {
        return true;
    }
    return false;
}

// Fast O(n) pre-filter: returns true iff `s` contains ANY emoji grapheme, BMP Emoji_Presentation
// codepoint, variation selector / ZWJ / keycap, surrogate pair, or NFD combining trigger.
// Plain ASCII / Hangul NFC / CJK returns false in ~2ns with zero heap allocations!
inline bool MightContainPsrlGraphemeSequence(const wchar_t* s, size_t len) noexcept {
    if (!s || len == 0u) return false;
    for (size_t i = 0u; i < len; ++i) {
        const uint16_t ch = static_cast<uint16_t>(s[i]);
        if (ch < 0x0300u) continue;
        if (ch >= 0xD800u && ch <= 0xDFFFu) return true; // Surrogates (all SMP emojis)
        if (ch == 0xFE0Fu || ch == 0xFE0Eu || ch == 0x200Du || ch == 0x20E3u) return true;
        if (IsUnicodeBmpEmojiPresentation(ch)) return true;
        if (IsPotentialNfdTriggerCodeUnit(ch)) return true;
    }
    return false;
}

struct PsrlGraphemeSpan {
    size_t   start      = 0u;    // Inclusive UTF-16 index
    size_t   end        = 0u;    // Exclusive UTF-16 index
    uint16_t cpCount    = 1u;    // Unicode scalar count (surrogate pair == 1)
    int      psWidth    = 1;     // Sum of PSReadLine LengthInBufferCells(wchar_t)
    int      realWidth  = 1;     // OpenConsole --textMeasurement graphemes width (1 or 2)
    bool     isEmoji    = false; // True for emoji clusters (atomic Backspace/Delete/Left/Right)
    bool     isNewline  = false;
    bool     isCarriage = false;
};

namespace detail {

inline uint32_t DecodePsrlUtf16(const wchar_t* text, size_t len, size_t pos, size_t& outUnits) noexcept {
    if (!text || pos >= len) { outUnits = 0u; return 0u; }
    uint32_t cp = static_cast<uint32_t>(text[pos]);
    outUnits = 1u;
    if (cp >= 0xD800u && cp <= 0xDBFFu && (pos + 1u) < len) {
        const uint32_t lo = static_cast<uint32_t>(text[pos + 1u]);
        if (lo >= 0xDC00u && lo <= 0xDFFFu) {
            cp = 0x10000u + (((cp - 0xD800u) << 10) | (lo - 0xDC00u));
            outUnits = 2u;
        }
    }
    return cp;
}

inline bool IsPsrlEmojiComponent(uint32_t cp, const wchar_t* text, size_t len, size_t nextPos) noexcept {
    if (IsWtEmojiClusterBase(cp)) return true;
    if (cp >= 0x21u && nextPos < len && text[nextPos] == 0xFE0Fu) return true;
    return false;
}

// Scans one emoji grapheme cluster at `start` matching Windows Terminal's OpenConsole
// `--textMeasurement graphemes` rules (UTS #51 + UAX #29).
inline bool ScanWtEmojiGraphemeAt(
    const wchar_t* text,
    size_t len,
    size_t start,
    size_t& outEnd,
    uint16_t& outCpCount,
    int& outRealWidth) noexcept
{
    if (!text || start >= len) return false;
    size_t u0 = 0u;
    const uint32_t cp0 = DecodePsrlUtf16(text, len, start, u0);
    if (u0 == 0u) return false;

    // 1. Keycap sequence: [0-9#*] + optional U+FE0F + U+20E3
    if ((cp0 >= L'0' && cp0 <= L'9') || cp0 == L'#' || cp0 == L'*') {
        size_t p = start + u0;
        bool hasVs16 = false;
        if (p < len && text[p] == 0xFE0Fu) { ++p; hasVs16 = true; }
        if (p < len && text[p] == 0x20E3u) {
            outEnd       = p + 1u;
            outCpCount   = hasVs16 ? 3u : 2u;
            outRealWidth = hasVs16 ? 2 : 1; // Verified live: 1+FE0F+20E3=2, 1+20E3=1
            return true;
        }
        return false;
    }

    // 2. Regional Indicator Flag Pair (e.g. 🇰🇷 U+1F1F0 U+1F1F7)
    if (cp0 >= 0x1F1E6u && cp0 <= 0x1F1FFu) {
        size_t u1 = 0u;
        const uint32_t cp1 = DecodePsrlUtf16(text, len, start + u0, u1);
        if (u1 > 0u && cp1 >= 0x1F1E6u && cp1 <= 0x1F1FFu) {
            outEnd       = start + u0 + u1;
            outCpCount   = 2u;
            outRealWidth = 2;
            return true;
        }
        // Single regional indicator surrogate pair
        outEnd       = start + u0;
        outCpCount   = 1u;
        outRealWidth = 2;
        return true;
    }

    // 3. Subdivision Tag Flag (e.g. 🏴󠁧󠁢󠁥󠁮󠁧󠁿: U+1F3F4 + [U+E0020..U+E007E]+ + U+E007F)
    if (cp0 == 0x1F3F4u) {
        size_t p = start + u0;
        uint16_t cps = 1u;
        size_t tags = 0u;
        while (p < len) {
            size_t ut = 0u;
            const uint32_t cpt = DecodePsrlUtf16(text, len, p, ut);
            if (ut == 0u) break;
            if (cpt >= 0xE0020u && cpt <= 0xE007Eu) {
                p += ut; ++cps; ++tags;
            } else if (cpt == 0xE007Fu && tags > 0u) {
                outEnd       = p + ut;
                outCpCount   = static_cast<uint16_t>(cps + 1u);
                outRealWidth = 2;
                return true;
            } else {
                break;
            }
        }
    }

    // 4. General Emoji base + optional VS16/VS15/Fitzpatrick skin-tone + 0+ ZWJ-joined components
    if (!IsPsrlEmojiComponent(cp0, text, len, start + u0)) {
        return false;
    }

    size_t p = start + u0;
    uint16_t cps = 1u;
    bool hasVs16 = false;
    bool hasVs15 = false;
    bool hasSkinOrZwj = false;

    auto consumeMods = [&]() {
        bool progressed = true;
        while (progressed && p < len) {
            progressed = false;
            if (text[p] == 0xFE0Fu) {
                ++p; ++cps; hasVs16 = true; hasVs15 = false; progressed = true;
            } else if (text[p] == 0xFE0Eu) {
                ++p; ++cps; hasVs15 = true; progressed = true;
            } else {
                size_t um = 0u;
                const uint32_t cpm = DecodePsrlUtf16(text, len, p, um);
                if (um > 0u && cpm >= 0x1F3FBu && cpm <= 0x1F3FFu) {
                    p += um; ++cps; hasSkinOrZwj = true; progressed = true;
                }
            }
        }
    };

    consumeMods();

    while (p < len && text[p] == 0x200Du) {
        const size_t nextStart = p + 1u;
        if (nextStart >= len) break;
        size_t un = 0u;
        const uint32_t cpn = DecodePsrlUtf16(text, len, nextStart, un);
        if (un == 0u || !IsPsrlEmojiComponent(cpn, text, len, nextStart + un)) {
            break;
        }
        p = nextStart + un;
        cps = static_cast<uint16_t>(cps + 2u); // ZWJ + component
        hasSkinOrZwj = true;
        consumeMods();
    }

    const bool isAstralEmoji   = (cp0 >= 0x1F000u && cp0 <= 0x1FAFFu);
    const bool isBmpEmojiPres  = IsUnicodeBmpEmojiPresentation(cp0);
    // Only treat as an emoji cluster if it actually presents as emoji, is astral, has VS16/VS15, or ZWJ/skin-tone!
    // Bare text symbols like ❤ (U+2764), ☀ (U+2600), ⌨ (U+2328), © (U+00A9) remain width 1 and non-atomic.
    if (!isAstralEmoji && !isBmpEmojiPres && !hasVs16 && !hasVs15 && !hasSkinOrZwj) {
        return false;
    }

    outEnd     = p;
    outCpCount = cps;
    if (hasVs15 && !hasSkinOrZwj && !hasVs16) {
        outRealWidth = 1;
    } else if (isAstralEmoji || isBmpEmojiPres || hasVs16 || hasSkinOrZwj) {
        outRealWidth = 2;
    } else {
        outRealWidth = ComputePsReadLine245CellWidth(static_cast<wchar_t>(cp0));
    }
    return true;
}

inline void AdvancePsCoordByCluster(
    const wchar_t* text,
    size_t start,
    size_t end,
    int bufW,
    bool isBuggyPsrl200,
    int& col,
    int& row) noexcept
{
    for (size_t k = start; k < end; ++k) {
        const int cw = isBuggyPsrl200
            ? ComputePsReadLine200BuggyCellWidth(text[k])
            : ComputePsReadLine245CellWidth(text[k]);
        if (col + cw > bufW && cw <= bufW) {
            col = 0;
            ++row;
        }
        col += cw;
        if (col >= bufW) {
            col = 0;
            ++row;
        }
    }
}

inline void AdvanceRealCoordByWidth(int w, int bufW, int& col, int& row) noexcept {
    if (col + w > bufW && w <= bufW) {
        col = 0;
        ++row;
    }
    col += w;
    if (col >= bufW) {
        col = 0;
        ++row;
    }
}

} // namespace detail

// Segments `renderedText` into unified grapheme clusters (NFD + Emoji + plain characters)
// matching both PSReadLine's per-code-unit width model and OpenConsole's `--textMeasurement graphemes`
// model. `enableNfd` toggles NFD->NFC cluster collapsing independently of emoji handling.
inline void BuildPsrlGraphemeSpans(
    const wchar_t* renderedText,
    size_t renderedLen,
    bool isBuggyPsrl200,
    bool enableNfd,
    std::vector<PsrlGraphemeSpan>& outSpans,
    bool& outHasDiscrepancy,
    bool& outHasUndercount,
    bool& outHasAtomicEmoji)
{
    outSpans.clear();
    outHasDiscrepancy = false;
    outHasUndercount  = false;
    outHasAtomicEmoji = false;
    if (!renderedText || renderedLen == 0u) return;

    NfdComposeResult nfdRes{};
    const bool hasNfd = enableNfd && renderedLen >= 2u &&
        MightContainNfdSequence(renderedText, renderedLen) &&
        ComposeNfdToNfcWithClusters(renderedText, renderedLen, nfdRes) &&
        nfdRes.changed && !nfdRes.nfcText.empty();

    outSpans.reserve(renderedLen);
    size_t pos = 0u;
    while (pos < renderedLen) {
        const wchar_t ch = renderedText[pos];
        if (ch == L'\n') {
            outSpans.push_back(PsrlGraphemeSpan{ pos, pos + 1u, 1u, 0, 0, false, true, false });
            ++pos;
            continue;
        }
        if (ch == L'\r') {
            outSpans.push_back(PsrlGraphemeSpan{ pos, pos + 1u, 1u, 0, 0, false, false, true });
            ++pos;
            continue;
        }

        // 1. Composed NFD cluster (Hangul Jamo, Kana Dakuten, Latin/Vietnamese diacritics, etc.)
        if (hasNfd && pos < nfdRes.origToNfcIdx.size()) {
            const uint32_t j = nfdRes.origToNfcIdx[pos];
            if (j < nfdRes.nfcWasComposedFromNfd.size() &&
                nfdRes.nfcWasComposedFromNfd[j] != 0u &&
                nfdRes.nfcOrigStart[j] == pos &&
                nfdRes.nfcOrigLen[j] >= 2u)
            {
                const size_t endPos = std::min(renderedLen, pos + static_cast<size_t>(nfdRes.nfcOrigLen[j]));
                size_t jEnd = j + 1u;
                while (jEnd < nfdRes.nfcOrigStart.size() && nfdRes.nfcOrigStart[jEnd] == pos) ++jEnd;

                int psW = 0;
                uint16_t cps = 0u;
                for (size_t k = pos; k < endPos; ) {
                    size_t u = 0u;
                    detail::DecodePsrlUtf16(renderedText, endPos, k, u);
                    if (u == 0u) u = 1u;
                    for (size_t t = 0u; t < u; ++t) {
                        psW += isBuggyPsrl200
                            ? ComputePsReadLine200BuggyCellWidth(renderedText[k + t])
                            : ComputePsReadLine245CellWidth(renderedText[k + t]);
                    }
                    ++cps;
                    k += u;
                }
                const int realW = ComputeConhostNfcClusterWidth(nfdRes.nfcText.data() + j, jEnd - j, 1);
                if (psW != realW) outHasDiscrepancy = true;
                if (realW > psW)  outHasUndercount  = true;
                outSpans.push_back(PsrlGraphemeSpan{ pos, endPos, cps, psW, realW, false, false, false });
                pos = endPos;
                continue;
            }
        }

        // 2. Emoji grapheme cluster (Keycap, Flag, Tag Flag, Astral/Skin-tone/ZWJ/VS16, BMP Emoji_Presentation)
        size_t emEnd = pos;
        uint16_t emCps = 1u;
        int emRealW = 1;
        if (detail::ScanWtEmojiGraphemeAt(renderedText, renderedLen, pos, emEnd, emCps, emRealW) && emEnd > pos) {
            int psW = 0;
            for (size_t k = pos; k < emEnd; ++k) {
                psW += isBuggyPsrl200
                    ? ComputePsReadLine200BuggyCellWidth(renderedText[k])
                    : ComputePsReadLine245CellWidth(renderedText[k]);
            }
            if (psW != emRealW) outHasDiscrepancy = true;
            if (emRealW > psW)  outHasUndercount  = true;
            const size_t steps = isBuggyPsrl200 ? static_cast<size_t>(emCps) : (emEnd - pos);
            if (steps >= 2u) outHasAtomicEmoji = true;
            outSpans.push_back(PsrlGraphemeSpan{ pos, emEnd, emCps, psW, emRealW, true, false, false });
            pos = emEnd;
            continue;
        }

        // 3. Ordinary single codepoint (ASCII, NFC Hangul, CJK, narrow symbols, or surrogate pair)
        size_t u = 0u;
        const uint32_t cp = detail::DecodePsrlUtf16(renderedText, renderedLen, pos, u);
        if (u == 0u) u = 1u;
        int psW = 0;
        for (size_t t = 0u; t < u; ++t) {
            psW += isBuggyPsrl200
                ? ComputePsReadLine200BuggyCellWidth(renderedText[pos + t])
                : ComputePsReadLine245CellWidth(renderedText[pos + t]);
        }
        int realW = 1;
        if (u == 2u) {
            realW = (cp >= 0x20000u && cp <= 0x3FFFFu) ? 2 : 1; // Astral CJK Ext B..G = 2
        } else {
            realW = ComputePsReadLine245CellWidth(ch);
        }
        if (psW != realW) outHasDiscrepancy = true;
        if (realW > psW)  outHasUndercount  = true;
        outSpans.push_back(PsrlGraphemeSpan{ pos, pos + u, 1u, psW, realW, false, false, false });
        pos += u;
    }
}

// Computes the end coordinates of `renderedText` (starting at `anchorX, anchorY`) in BOTH
// PSReadLine's per-code-unit width space (`outPsX, outPsY`) and `OpenConsole --textMeasurement graphemes`
// composed cell space (`outRealX, outRealY`). Returns true iff any width discrepancy exists.
inline bool ComputePsReadLineGraphemeEndCoords(
    int anchorX,
    int anchorY,
    int bufW,
    const wchar_t* renderedText,
    size_t renderedLen,
    bool isBuggyPsrl200,
    bool enableNfd,
    int& outPsX,
    int& outPsY,
    int& outRealX,
    int& outRealY,
    bool* outHasUndercount = nullptr)
{
    outPsX = outRealX = anchorX;
    outPsY = outRealY = anchorY;
    if (outHasUndercount) *outHasUndercount = false;
    if (!renderedText || renderedLen == 0u || bufW <= 0) return false;
    if (!isBuggyPsrl200 && !MightContainPsrlGraphemeSequence(renderedText, renderedLen)) return false;

    std::vector<PsrlGraphemeSpan> spans;
    bool hasDisc = false, hasUnder = false, hasAtomic = false;
    BuildPsrlGraphemeSpans(renderedText, renderedLen, isBuggyPsrl200, enableNfd,
                           spans, hasDisc, hasUnder, hasAtomic);
    if (outHasUndercount) *outHasUndercount = hasUnder;
    if (spans.empty()) return false;

    int psCol = anchorX, psRow = anchorY;
    int realCol = anchorX, realRow = anchorY;
    for (const auto& sp : spans) {
        if (sp.isNewline) {
            psCol = 0; ++psRow;
            realCol = 0; ++realRow;
            continue;
        }
        if (sp.isCarriage) {
            psCol = 0; realCol = 0;
            continue;
        }
        detail::AdvancePsCoordByCluster(renderedText, sp.start, sp.end, bufW, isBuggyPsrl200, psCol, psRow);
        detail::AdvanceRealCoordByWidth(sp.realWidth, bufW, realCol, realRow);
    }

    outPsX   = std::clamp(psCol, 0, bufW - 1);
    outPsY   = psRow;
    outRealX = std::clamp(realCol, 0, bufW - 1);
    outRealY = realRow;
    return hasDisc;
}

// Maps a PSReadLine requested cursor coordinate `(reqX, reqY)` from PSReadLine's per-code-unit
// width space back to `OpenConsole --textMeasurement graphemes` cell space using the ANSI-stripped
// UTF-16 text rendered starting at `(anchorX, anchorY)`. Optionally outputs the exact UTF-16 cursor
// index (`outUtf16Idx`) inside `renderedText`. Returns true iff `(outRealX, outRealY) != (reqX, reqY)`.
inline bool RemapPsReadLineGraphemeCursorCoord(
    int anchorX,
    int anchorY,
    int reqX,
    int reqY,
    int bufW,
    const wchar_t* renderedText,
    size_t renderedLen,
    bool isBuggyPsrl200,
    bool enableNfd,
    int& outRealX,
    int& outRealY,
    size_t* outUtf16Idx = nullptr)
{
    outRealX = reqX;
    outRealY = reqY;
    if (outUtf16Idx) *outUtf16Idx = 0u;
    if (!renderedText || renderedLen == 0u || bufW <= 0) return false;
    if (reqY < anchorY || (reqY == anchorY && reqX <= anchorX)) return false;
    if (!isBuggyPsrl200 && !MightContainPsrlGraphemeSequence(renderedText, renderedLen)) return false;

    std::vector<PsrlGraphemeSpan> spans;
    bool hasDisc = false, hasUnder = false, hasAtomic = false;
    BuildPsrlGraphemeSpans(renderedText, renderedLen, isBuggyPsrl200, enableNfd,
                           spans, hasDisc, hasUnder, hasAtomic);
    if (spans.empty()) return false;

    int psCol   = anchorX;
    int psRow   = anchorY;
    int realCol = anchorX;
    int realRow = anchorY;
    size_t utf16Idx = 0u;
    bool sawDiscBeforeReq = false;

    for (const auto& sp : spans) {
        if (psRow > reqY || (psRow == reqY && psCol >= reqX)) {
            break;
        }
        if (sp.isNewline) {
            psCol = 0; ++psRow;
            realCol = 0; ++realRow;
            utf16Idx = sp.end;
            continue;
        }
        if (sp.isCarriage) {
            psCol = 0; realCol = 0;
            utf16Idx = sp.end;
            continue;
        }

        int nextPsCol = psCol, nextPsRow = psRow;
        detail::AdvancePsCoordByCluster(renderedText, sp.start, sp.end, bufW, isBuggyPsrl200, nextPsCol, nextPsRow);
        if (nextPsRow > reqY || (nextPsRow == reqY && nextPsCol > reqX)) {
            // Caret requested inside a multi-unit grapheme cluster -> snap cleanly to cluster start!
            if (sp.psWidth != sp.realWidth) sawDiscBeforeReq = true;
            break;
        }
        if (sp.psWidth != sp.realWidth) sawDiscBeforeReq = true;
        psCol = nextPsCol;
        psRow = nextPsRow;
        detail::AdvanceRealCoordByWidth(sp.realWidth, bufW, realCol, realRow);
        utf16Idx = sp.end;
    }

    if (outUtf16Idx) *outUtf16Idx = utf16Idx;
    if (!hasDisc && !sawDiscBeforeReq) return false;

    // Preserve any trailing cells beyond the captured rendered text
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

// Maps an actual OpenConsole real screen coordinate `(realTargetX, realTargetY)` back to the
// exact UTF-16 index in `renderedText` (starting at `anchorX, anchorY`). Used to keep our
// shadow prompt buffer synced on incremental appends, splices, and no-SetCursorPosition renders!
inline size_t MapRealCoordToPsrlUtf16Index(
    int anchorX,
    int anchorY,
    int realTargetX,
    int realTargetY,
    int bufW,
    const wchar_t* renderedText,
    size_t renderedLen,
    bool isBuggyPsrl200,
    bool enableNfd)
{
    if (!renderedText || renderedLen == 0u || bufW <= 0) return 0u;
    if (realTargetY < anchorY || (realTargetY == anchorY && realTargetX <= anchorX)) return 0u;

    std::vector<PsrlGraphemeSpan> spans;
    bool hasDisc = false, hasUnder = false, hasAtomic = false;
    BuildPsrlGraphemeSpans(renderedText, renderedLen, isBuggyPsrl200, enableNfd,
                           spans, hasDisc, hasUnder, hasAtomic);

    int realCol = anchorX;
    int realRow = anchorY;
    size_t utf16Idx = 0u;
    for (const auto& sp : spans) {
        if (realRow > realTargetY || (realRow == realTargetY && realCol >= realTargetX)) {
            break;
        }
        if (sp.isNewline) {
            realCol = 0; ++realRow;
            utf16Idx = sp.end;
            continue;
        }
        if (sp.isCarriage) {
            realCol = 0;
            utf16Idx = sp.end;
            continue;
        }
        int nextCol = realCol, nextRow = realRow;
        detail::AdvanceRealCoordByWidth(sp.realWidth, bufW, nextCol, nextRow);
        if (nextRow > realTargetY || (nextRow == realTargetY && nextCol > realTargetX)) {
            break;
        }
        realCol = nextCol;
        realRow = nextRow;
        utf16Idx = sp.end;
    }
    return utf16Idx;
}

// Computes exact PSReadLine keystroke count (`>= 1`) needed to atomically step/delete over
// the emoji grapheme cluster adjacent to `cursorUtf16Idx` in `buf`.
// Returns 1 for ASCII, Hangul NFC, NFD (preserves natural jamo-by-jamo Backspace!), and 1-step emojis.
// Returns `>= 2` ONLY for multi-step emoji clusters (😀/🔥 in pwsh 7, ❤️/👍🏽/🇰🇷/👨‍👩‍👧‍👦/1️⃣/🏴󠁧󠁢󠁥󠁮󠁧󠁿 in both!).
inline size_t ComputePsrlAtomicEmojiEditSteps(
    const wchar_t* buf,
    size_t len,
    size_t cursorUtf16Idx,
    bool isBuggyPsrl200,
    bool enableNfd,
    bool backward,
    size_t& outClusterStart,
    size_t& outClusterEnd)
{
    outClusterStart = cursorUtf16Idx;
    outClusterEnd   = cursorUtf16Idx;
    if (!buf || len == 0u || cursorUtf16Idx > len) return 1u;
    if (backward && cursorUtf16Idx == 0u) return 1u;
    if (!backward && cursorUtf16Idx >= len) return 1u;
    if (!MightContainPsrlGraphemeSequence(buf, len)) return 1u;

    std::vector<PsrlGraphemeSpan> spans;
    bool hasDisc = false, hasUnder = false, hasAtomic = false;
    BuildPsrlGraphemeSpans(buf, len, isBuggyPsrl200, enableNfd,
                           spans, hasDisc, hasUnder, hasAtomic);
    if (spans.empty()) return 1u;
    if (!hasAtomic && !isBuggyPsrl200) return 1u;

    if (backward) {
        for (const auto& sp : spans) {
            if (cursorUtf16Idx > sp.start && cursorUtf16Idx <= sp.end) {
                outClusterStart = sp.start;
                outClusterEnd   = cursorUtf16Idx;
                if (!sp.isEmoji) return 1u;
                if (isBuggyPsrl200) {
                    // Count Unicode scalars in [sp.start .. cursorUtf16Idx)
                    size_t cps = 0u;
                    for (size_t p = sp.start; p < cursorUtf16Idx; ) {
                        size_t u = 0u;
                        detail::DecodePsrlUtf16(buf, cursorUtf16Idx, p, u);
                        if (u == 0u) u = 1u;
                        ++cps;
                        p += u;
                    }
                    return std::max<size_t>(1u, cps);
                }
                return std::max<size_t>(1u, cursorUtf16Idx - sp.start);
            }
        }
    } else {
        for (const auto& sp : spans) {
            if (cursorUtf16Idx >= sp.start && cursorUtf16Idx < sp.end) {
                outClusterStart = cursorUtf16Idx;
                outClusterEnd   = sp.end;
                if (!sp.isEmoji) return 1u;
                if (isBuggyPsrl200) {
                    size_t cps = 0u;
                    for (size_t p = cursorUtf16Idx; p < sp.end; ) {
                        size_t u = 0u;
                        detail::DecodePsrlUtf16(buf, sp.end, p, u);
                        if (u == 0u) u = 1u;
                        ++cps;
                        p += u;
                    }
                    return std::max<size_t>(1u, cps);
                }
                return std::max<size_t>(1u, sp.end - cursorUtf16Idx);
            }
        }
    }
    return 1u;
}

// Backward-compatible NFD-only entrypoints (delegate to unified grapheme engine).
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
    if (!renderedText || renderedLen < 2u || !MightContainNfdSequence(renderedText, renderedLen)) {
        outPsX = outRealX = anchorX;
        outPsY = outRealY = anchorY;
        return false;
    }
    return ComputePsReadLineGraphemeEndCoords(
        anchorX, anchorY, bufW, renderedText, renderedLen, isBuggyPsrl200, /*enableNfd=*/true,
        outPsX, outPsY, outRealX, outRealY);
}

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
    if (!renderedText || renderedLen < 2u || !MightContainNfdSequence(renderedText, renderedLen)) {
        return false;
    }
    return RemapPsReadLineGraphemeCursorCoord(
        anchorX, anchorY, reqX, reqY, bufW, renderedText, renderedLen, isBuggyPsrl200, /*enableNfd=*/true,
        outRealX, outRealY);
}

} // namespace saeot
