#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace saeot::hook {

// Represents one compacted multi-codepoint emoji cluster on a conhost.exe row.
// Coordinates are horizontal pixels on the console backbuffer (relative to row left = 0).
struct ConhostCompactSpan {
    int      logicalStart = 0; // Inclusive logical X in conhost's uncompacted cell grid
    int      logicalEnd   = 0; // Exclusive logical X (> logicalStart)
    int      visualWidth  = 0; // Compacted visual width in pixels (<= logicalEnd - logicalStart)
    uint64_t stamp        = 0; // Row paintSerial when recorded (used to flush stale pre-FillRect spans)

    int SavedDx() const noexcept {
        const int logicalW = logicalEnd - logicalStart;
        return (logicalW > visualWidth) ? (logicalW - visualWidth) : 0;
    }
};

// Returns true for BMP emoji/variation-selector codepoints with Unicode East_Asian_Width == Ambiguous
// (e.g. U+FE0F VS16, U+2764 ❤, U+2600..U+27BF) that Windows PowerShell 5.1 PSReadLine v2.0 advances
// by 2 console cursor columns on CJK/CP949 locales while conhost.exe allocates 1 cell in piDx.
inline bool IsConhostAmbiguousEastAsianEmojiBmp(uint32_t cp) noexcept {
    if (cp >= 0x1100u && cp <= 0x115Fu) return true; // Hangul Lead Jamo (PSReadLine=2, narrow conhost=1)
    if (cp >= 0x3040u && cp <= 0x30FFu) return true; // Hiragana / Katakana / U+3099 / U+309A (PSReadLine=2, narrow conhost=1)
    if (cp == 0xFE0Fu) return true;
    if (cp >= 0x2600u && cp <= 0x27BFu) return true;
    if (cp == 0x203Cu || cp == 0x2049u || cp == 0x2122u || cp == 0x2139u) return true;
    if (cp >= 0x2194u && cp <= 0x2199u) return true;
    if (cp == 0x21A9u || cp == 0x21AAu) return true;
    if (cp >= 0x231Au && cp <= 0x23FAu) return true;
    if (cp == 0x24C2u || (cp >= 0x25AAu && cp <= 0x25FEu)) return true;
    if (cp == 0x2934u || cp == 0x2935u || (cp >= 0x2B05u && cp <= 0x2B55u)) return true;
    if (cp == 0x3030u || cp == 0x303Du || cp == 0x3297u || cp == 0x3299u) return true;
    return false;
}

// Returns true for non-ASCII macOS Option / Option+Shift special characters (Latin-1 symbols,
// punctuation, math operators, Greek π/Ω, ligatures, Apple Logo U+F8FF) that must always be
// treated as 1-byte / 1-cell narrow glyphs inside conhost.exe (never 2-cell DBCS wide chars),
// even under CJK monospace fonts such as GulimChe or when rendered via Saeot Symbols.
inline bool IsConhostNarrowMacOptionChar(uint32_t cp) noexcept {
    if (cp < 0x00A1u) return false;
    if (cp <= 0x00FFu) return true; // Latin-1 Supplement (¡ ¢ £ ¥ § ¨ © ª « ¬ ® ¯ ° ± ´ µ ¶ · ¸ º » ¿ × ÷ accented Latin)
    if (cp == 0xF8FFu) return true; // Apple Logo (macOS Option+Shift+K)
    if (cp >= 0x3000u && cp < 0xFB00u) return false; // Fast-reject CJK / Hangul / Kana / other PUA
    switch (cp) {
        // Latin Extended-A/B
        case 0x0131u: case 0x0152u: case 0x0153u: case 0x0192u:
        // Spacing Modifier Letters
        case 0x02C6u: case 0x02C7u:
        case 0x02D8u: case 0x02D9u: case 0x02DAu: case 0x02DBu: case 0x02DCu: case 0x02DDu:
        // Greek (Ω, π)
        case 0x03A9u: case 0x03C0u:
        // General Punctuation & Currency & Letterlike
        case 0x2013u: case 0x2014u:
        case 0x2018u: case 0x2019u: case 0x201Au:
        case 0x201Cu: case 0x201Du: case 0x201Eu:
        case 0x2020u: case 0x2021u: case 0x2022u: case 0x2026u:
        case 0x2030u: case 0x2039u: case 0x203Au: case 0x2044u:
        case 0x20ACu: case 0x2122u:
        // Mathematical Operators & Geometric Shapes
        case 0x2202u: case 0x2206u: case 0x220Fu: case 0x2211u:
        case 0x221Au: case 0x221Eu: case 0x222Bu: case 0x2248u:
        case 0x2260u: case 0x2264u: case 0x2265u:
        case 0x25CAu:
        // Latin Ligatures (ﬁ, ﬂ)
        case 0xFB01u: case 0xFB02u:
            return true;
        default:
            return false;
    }
}

// Computes optical 1-cell fitting scale for a narrow macOS/Saeot symbol inside a conhost.exe
// monospace cell [cellAdvX x lineH] so it preserves balanced sidebearings and natural kerning
// with adjacent characters without overflowing or clipping.
inline float ComputeConhostNarrowSymbolFitScale(
    float cellAdvX,
    float lineH,
    float glyphWidth,
    float glyphHeight) noexcept
{
    if (cellAdvX < 4.0f || glyphWidth <= 0.0f || glyphHeight <= 0.0f) return 1.0f;
    // Leave subtle optical sidebearings (~0.5px each side on small cells, ~12-14% total on larger cells)
    // matching capital ASCII glyph rhythm (e.g. 'A', 'O', '@') in monospace terminal fonts.
    const float maxInkW = (cellAdvX >= 5.0f)
        ? std::max(cellAdvX - 1.0f, cellAdvX * 0.86f)
        : (cellAdvX * 0.88f);
    float fitScale = 1.0f;
    if (glyphWidth > maxInkW) {
        fitScale = std::min(fitScale, maxInkW / glyphWidth);
    }
    if (lineH >= 6.0f && glyphHeight > lineH) {
        fitScale = std::min(fitScale, lineH / glyphHeight);
    }
    return fitScale;
}

// Represents any multi-UTF-16-unit emoji cluster on a conhost.exe row (ZWJ, skin-tone,
// regional-indicator flag, subdivision tag flag, keycap, emoji+VS16, or astral surrogate pair).
// Used to make Backspace / Delete / Left / Right treat the entire cluster as one atomic character
// across cmd.exe (codepoint stepping), Windows PowerShell 5.1, and pwsh 7 PSReadLine (UTF-16 stepping).
struct ConhostEmojiCluster {
    static constexpr size_t kMaxCpBounds = 24u;

    int      logicalStart   = 0; // Inclusive logical X in conhost's uncompacted cell grid
    int      logicalEnd     = 0; // Exclusive logical X (> logicalStart)
    uint16_t utf16Units     = 0; // Total UTF-16 code units (>= 2)
    uint16_t codepoints     = 0; // Total Unicode codepoints (>= 1)
    uint8_t  cpBoundCount   = 0; // Valid entries in cpEndRelX / cpUtf16Cum
    uint8_t  ambigBmpCount  = 0; // Count of 1-cell EA=A BMP emoji codepoints in this cluster
    uint32_t cpAmbigBmpMask = 0; // Bit i set iff codepoint i is a 1-cell EA=A BMP emoji codepoint
    uint16_t cpEndRelX[kMaxCpBounds]{};   // Logical X end of codepoint i relative to logicalStart
    uint8_t  cpUtf16Cum[kMaxCpBounds]{};  // Cumulative UTF-16 code units through codepoint i
    wchar_t  firstChar      = 0; // First UTF-16 code unit at logicalStart
    uint64_t stamp          = 0; // Row paintSerial when recorded

    int LogicalWidth() const noexcept {
        return (logicalEnd > logicalStart) ? (logicalEnd - logicalStart) : 0;
    }

    // Projects this cluster into PSReadLine 5.1 cursor coordinates when the shell advances
    // 1-cell EA=A BMP emoji codepoints by 2 columns (+cellW each).
    ConhostEmojiCluster ProjectWithAmbigBmpDoubling(int priorAmbigCount, int cellW) const noexcept {
        ConhostEmojiCluster out = *this;
        if (cellW <= 0) return out;
        out.logicalStart = logicalStart + priorAmbigCount * cellW;
        int extra = 0;
        for (size_t i = 0; i < cpBoundCount; ++i) {
            if ((cpAmbigBmpMask & (1u << i)) != 0u) {
                extra += cellW;
            }
            out.cpEndRelX[i] = static_cast<uint16_t>(
                std::clamp(static_cast<int>(cpEndRelX[i]) + extra, 0, 65535));
        }
        out.logicalEnd = out.logicalStart + LogicalWidth() + static_cast<int>(ambigBmpCount) * cellW;
        return out;
    }
};

// Builds a ConhostEmojiCluster for text[startPos .. endPos) using per-UTF-16 logical advances `dx`.
inline ConhostEmojiCluster BuildConhostEmojiCluster(
    const wchar_t* text,
    size_t startPos,
    size_t endPos,
    const int* dx,
    int localLogicalStart,
    int fallbackCellW) noexcept
{
    ConhostEmojiCluster cl{};
    if (!text || endPos <= startPos) return cl;

    cl.logicalStart = localLogicalStart;
    cl.firstChar    = text[startPos];

    int relX = 0;
    uint16_t cpCount = 0;
    uint16_t utf16Count = 0;

    for (size_t p = startPos; p < endPos; ) {
        const bool isPair =
            (text[p] >= 0xD800u && text[p] <= 0xDBFFu) &&
            (p + 1u < endPos) &&
            (text[p + 1u] >= 0xDC00u && text[p + 1u] <= 0xDFFFu);
        const size_t u = isPair ? 2u : 1u;

        int cpDx = 0;
        if (dx) {
            for (size_t k = 0; k < u; ++k) {
                if (dx[p + k] > 0) cpDx += dx[p + k];
            }
        } else if (fallbackCellW > 0) {
            cpDx = fallbackCellW * static_cast<int>(u);
        }

        const bool isSingleCellAmbigBmp =
            (!isPair) &&
            (fallbackCellW > 0) &&
            (cpDx > 0 && cpDx <= fallbackCellW + 1) &&
            IsConhostAmbiguousEastAsianEmojiBmp(static_cast<uint32_t>(text[p]));

        relX += cpDx;
        ++cpCount;
        utf16Count = static_cast<uint16_t>(utf16Count + u);

        if (cl.cpBoundCount < ConhostEmojiCluster::kMaxCpBounds) {
            const size_t idx = cl.cpBoundCount++;
            cl.cpEndRelX[idx]  = static_cast<uint16_t>(std::clamp(relX, 0, 65535));
            cl.cpUtf16Cum[idx] = static_cast<uint8_t>(std::min<uint16_t>(utf16Count, 255u));
            if (isSingleCellAmbigBmp) {
                cl.cpAmbigBmpMask |= (1u << idx);
                ++cl.ambigBmpCount;
            }
        }
        p += u;
    }

    cl.logicalEnd = localLogicalStart + relX;
    cl.utf16Units = utf16Count;
    cl.codepoints = cpCount;
    return cl;
}

enum class ConhostEditKey : uint8_t {
    None       = 0,
    Left       = 1,
    Right      = 2,
    Back       = 3,
    Delete     = 4,
    ShiftLeft  = 5,
    ShiftRight = 6,
};

struct ConhostMouseRemapResult {
    bool modified          = false;
    int  logicalX          = 0;
    bool needReAnchor      = false;
    int  reAnchorX         = 0;
    int  reAnchorY         = 0;
    bool needExtendCluster = false;
    int  extendClusterX    = 0;
};

struct ConhostFrameDecision {
    ConhostEditKey keyToPost     = ConhostEditKey::None;
    int            countToPost   = 0;
    bool           invalidateRow = false;
    int            invRowTop     = 0;
    int            invRowBottom  = 0;
};

struct ConhostRowLayout {
    static constexpr size_t kMaxTrackedCols = 512u;

    int rowTop = 0;
    int rowH   = 0;
    int cellW  = 0;
    uint32_t lastBkColor = 0xFFFFFFFFu;
    uint64_t paintSerial = 0;
    bool     pendingClear = false;
    uint64_t pendingClearSerial = 0;
    int      pendingClearLeft   = 0;
    int      pendingClearRight  = 0;
    int      prevFrameNonSpaceRight = 0;
    bool     nonSpaceGrewInFrame = false;
    std::vector<ConhostCompactSpan>  spans;    // Sorted, non-overlapping by logicalStart (SavedDx > 0)
    std::vector<ConhostEmojiCluster> clusters; // Sorted, non-overlapping by logicalStart (utf16Units >= 2)
    std::vector<wchar_t>             cellChars; // 0 = space/empty, 0xFFFF = wide-char trail, else first wchar

    int TotalAmbigBmpCount() const noexcept {
        int sum = 0;
        for (const auto& cl : clusters) {
            sum += static_cast<int>(cl.ambigBmpCount);
        }
        return sum;
    }

    int AmbigBmpCountBefore(int logicalX) const noexcept {
        int sum = 0;
        for (const auto& cl : clusters) {
            if (cl.logicalEnd <= logicalX) {
                sum += static_cast<int>(cl.ambigBmpCount);
            } else {
                break;
            }
        }
        return sum;
    }

    int TotalSavedDx() const noexcept {
        int s = 0;
        for (const auto& sp : spans) {
            s += sp.SavedDx();
        }
        return s;
    }

    int ShiftBefore(int logicalX) const noexcept {
        int saved = 0;
        for (const auto& sp : spans) {
            if (pendingClear && sp.stamp < pendingClearSerial &&
                sp.logicalStart >= pendingClearLeft && sp.logicalStart < pendingClearRight) {
                continue;
            }
            if (logicalX >= sp.logicalEnd) {
                saved += sp.SavedDx();
            } else {
                break;
            }
        }
        return saved;
    }

    int MapLogicalX(int logicalX) const noexcept {
        int saved = 0;
        for (const auto& sp : spans) {
            if (logicalX >= sp.logicalEnd) {
                saved += sp.SavedDx();
            } else if (logicalX > sp.logicalStart) {
                const int visualStart = sp.logicalStart - saved;
                const int logicalSpan = sp.logicalEnd - sp.logicalStart;
                const int rel         = logicalX - sp.logicalStart;
                if (logicalSpan > 0) {
                    return visualStart + (rel * sp.visualWidth) / logicalSpan;
                }
                return visualStart;
            } else {
                break;
            }
        }
        return logicalX - saved;
    }

    // Maps a cursor logical X coordinate into visual pixel space, compensating BOTH for
    // PSReadLine's 2-cell overcount on 1-cell buffer glyphs (when shellDoublesAmbigBmp is active)
    // AND for compacted emoji / NFD spans on this row!
    int MapCursorLogicalX(int cursorLogicalX, bool shellDoublesAmbigBmp) const noexcept {
        int bufLogicalX = cursorLogicalX;
        if (shellDoublesAmbigBmp && cellW > 0 && !clusters.empty()) {
            int priorAmbig = 0;
            bool mapped = false;
            for (const auto& cl : clusters) {
                const ConhostEmojiCluster proj = cl.ProjectWithAmbigBmpDoubling(priorAmbig, cellW);
                if (cursorLogicalX <= proj.logicalStart) {
                    bufLogicalX = cursorLogicalX - priorAmbig * cellW;
                    mapped = true;
                    break;
                }
                if (cursorLogicalX < proj.logicalEnd) {
                    const int projSpan = std::max(proj.LogicalWidth(), 1);
                    const int rawSpan  = cl.LogicalWidth();
                    bufLogicalX = cl.logicalStart + ((cursorLogicalX - proj.logicalStart) * rawSpan) / projSpan;
                    mapped = true;
                    break;
                }
                priorAmbig += static_cast<int>(cl.ambigBmpCount);
            }
            if (!mapped) {
                bufLogicalX = cursorLogicalX - priorAmbig * cellW;
            }
            if (bufLogicalX < 0) bufLogicalX = 0;
        }
        return MapLogicalX(bufLogicalX);
    }

    // Exact inverse of MapLogicalX: maps a visual pixel X on this row back to conhost's
    // uncompacted logical X coordinate, and reports the index of any ConhostEmojiCluster
    // containing that logical X (or -1 if outside all emoji clusters).
    int MapVisualXToLogical(int visX, int& outClusterIdx) const noexcept {
        outClusterIdx = -1;
        int logicalX = visX;
        if (visX > 0 && !spans.empty()) {
            int saved = 0;
            bool insideSpan = false;
            for (const auto& sp : spans) {
                const int spVisStart = sp.logicalStart - saved;
                const int spVisEnd   = spVisStart + sp.visualWidth;
                if (visX < spVisStart) {
                    logicalX = visX + saved;
                    insideSpan = true;
                    break;
                } else if (visX < spVisEnd) {
                    const int logicalSpan = sp.logicalEnd - sp.logicalStart;
                    const int visSpan     = std::max(sp.visualWidth, 1);
                    logicalX = sp.logicalStart + ((visX - spVisStart) * logicalSpan) / visSpan;
                    if (logicalX >= sp.logicalEnd) logicalX = sp.logicalEnd - 1;
                    insideSpan = true;
                    break;
                } else {
                    saved += sp.SavedDx();
                }
            }
            if (!insideSpan) {
                logicalX = visX + saved;
            }
        }
        for (size_t i = 0; i < clusters.size(); ++i) {
            if (logicalX >= clusters[i].logicalStart && logicalX < clusters[i].logicalEnd) {
                outClusterIdx = static_cast<int>(i);
                break;
            }
        }
        return logicalX;
    }

    void ClearCellRange(int logicalLeft, int logicalRight) {
        if (cellW <= 0 || logicalRight <= logicalLeft || cellChars.empty()) return;
        const int colStart = std::max(0, logicalLeft / cellW);
        const int colEnd   = std::min<int>(static_cast<int>(cellChars.size()),
                                           (logicalRight + cellW - 1) / cellW);
        for (int c = colStart; c < colEnd; ++c) {
            cellChars[static_cast<size_t>(c)] = 0;
        }
    }

    void UpdateCellsFromText(
        int runLogicalLeft,
        int runLogicalRight,
        const wchar_t* text,
        size_t len,
        const int* dx)
    {
        if (cellW <= 0 || runLogicalRight <= runLogicalLeft) return;
        const int colEndAll = std::min<int>(static_cast<int>(kMaxTrackedCols),
                                            std::max(0, (runLogicalRight + cellW - 1) / cellW));
        if (colEndAll <= 0) return;
        if (static_cast<int>(cellChars.size()) < colEndAll) {
            cellChars.resize(static_cast<size_t>(colEndAll), 0);
        }

        const int runStartCol = std::max(0, runLogicalLeft / cellW);
        for (int c = runStartCol; c < colEndAll; ++c) {
            cellChars[static_cast<size_t>(c)] = 0;
        }

        if (!text || len == 0) {
            return;
        }

        int curX = runLogicalLeft;
        for (size_t i = 0; i < len; ++i) {
            const int adv = dx ? dx[i] : cellW;
            if (adv > 0) {
                const int c0 = std::max(0, curX / cellW);
                const int c1 = std::min<int>(static_cast<int>(cellChars.size()),
                                             (curX + adv + cellW - 1) / cellW);
                const wchar_t ch = text[i];
                if (ch != L' ' && ch != L'\0') {
                    if (c0 < c1) {
                        cellChars[static_cast<size_t>(c0)] = ch;
                        for (int c = c0 + 1; c < c1; ++c) {
                            cellChars[static_cast<size_t>(c)] = 0xFFFFu;
                        }
                    }
                }
                curX += adv;
            }
        }
    }

    int NonSpaceLogicalRight() const noexcept {
        if (cellW <= 0) return 0;
        for (size_t i = cellChars.size(); i > 0u; --i) {
            if (cellChars[i - 1u] != 0) {
                return static_cast<int>(i) * cellW;
            }
        }
        return 0;
    }

    wchar_t CellCharAtX(int logicalX) const noexcept {
        if (cellW <= 0 || logicalX < 0) return 0;
        const size_t col = static_cast<size_t>(logicalX / cellW);
        return (col < cellChars.size()) ? cellChars[col] : 0;
    }
};

struct ConhostRectTransformResult {
    bool modified = false;
    int  left     = 0;
    int  top      = 0;
    int  right    = 0;
    int  bottom   = 0;
};

// Pure deterministic per-DC / per-row logical-to-visual X tracker AND atomic compound-emoji
// caret/deletion coordinator for conhost.exe / OpenConsole.exe.
// 1. Synchronizes caret drawing (InvertRect / PatBlt / FillRect / ExtTextOutW), multi-color runs,
//    selection highlighting, IME caret positioning (SetCaretPos), vertical scrolling, and dirty-rect
//    BitBlt writebacks with ScriptStringAnalyse multi-codepoint emoji piDx compaction.
// 2. Closed-loop adaptive stepping makes Left / Right / Backspace / Delete treat every multi-UTF-16
//    emoji cluster (ZWJ, skin-tone, flag, keycap, VS16, astral surrogate) as one atomic character
//    across cmd.exe, Windows PowerShell 5.1, and pwsh 7 PSReadLine without ever over-stepping.
class ConhostLayoutTracker {
public:
    static constexpr size_t kMaxTrackedDcs  = 8u;
    static constexpr size_t kMaxRowsPerDc   = 256u;

    void ClearAll() {
        m_dcs.clear();
        m_lastActiveDc = 0u;
        m_activeOp = {};
        m_mouseDrag = {};
    }

    void ClearDc(uintptr_t dcKey) {
        for (auto it = m_dcs.begin(); it != m_dcs.end(); ++it) {
            if (it->dcKey == dcKey) {
                m_dcs.erase(it);
                break;
            }
        }
        if (m_lastActiveDc == dcKey) {
            m_lastActiveDc = m_dcs.empty() ? 0u : m_dcs.back().dcKey;
        }
        if (m_activeOp.active && m_activeOp.dcKey == dcKey) {
            m_activeOp = {};
        }
        if (m_mouseDrag.active && m_mouseDrag.dcKey == dcKey) {
            m_mouseDrag = {};
        }
    }

    bool HasAnyCompactedRows() const noexcept {
        for (const auto& dc : m_dcs) {
            for (const auto& r : dc.rows) {
                if (!r.spans.empty() || (dc.shellDoublesAmbigBmp && r.TotalAmbigBmpCount() > 0)) return true;
            }
        }
        return false;
    }

    bool HasAnyEmojiClusters() const noexcept {
        for (const auto& dc : m_dcs) {
            for (const auto& r : dc.rows) {
                if (!r.clusters.empty() || !r.spans.empty()) return true;
            }
        }
        return false;
    }

    bool HasActiveClusterOp() const noexcept {
        return m_activeOp.active;
    }

    bool HasPendingClears() const noexcept {
        for (const auto& dc : m_dcs) {
            if (!dc.nativeSelRows.empty()) {
                for (const auto& sr : dc.nativeSelRows) {
                    if (sr.rowRepaintedInFrame && !sr.paintedInFrame) return true;
                }
            }
            for (const auto& r : dc.rows) {
                if (r.pendingClear) return true;
            }
        }
        return false;
    }

    void FlushPendingClears(uintptr_t srcDcKey) {
        if (srcDcKey == 0u) return;
        DcEntry* dc = FindDc(srcDcKey);
        if (!dc) return;
        bool erasedAny = false;
        for (auto it = dc->rows.begin(); it != dc->rows.end(); ) {
            if (it->pendingClear) {
                const uint64_t cSer = it->pendingClearSerial;
                const int cL = it->pendingClearLeft;
                const int cR = it->pendingClearRight;
                it->spans.erase(
                    std::remove_if(it->spans.begin(), it->spans.end(),
                        [&](const ConhostCompactSpan& sp) {
                            return sp.stamp < cSer && sp.logicalStart >= cL && sp.logicalStart < cR;
                        }),
                    it->spans.end());
                it->clusters.erase(
                    std::remove_if(it->clusters.begin(), it->clusters.end(),
                        [&](const ConhostEmojiCluster& cl) {
                            return cl.stamp < cSer && cl.logicalStart >= cL && cl.logicalStart < cR;
                        }),
                    it->clusters.end());
                if (it->paintSerial == cSer) {
                    it->ClearCellRange(cL, cR);
                }
                it->prevFrameNonSpaceRight = it->NonSpaceLogicalRight();
                it->pendingClear = false;
                const bool keepRowForActiveOp =
                    m_activeOp.active && m_activeOp.dcKey == srcDcKey && m_activeOp.rowTop == it->rowTop;
                if (it->spans.empty() && it->clusters.empty() && !keepRowForActiveOp) {
                    it = dc->rows.erase(it);
                    erasedAny = true;
                    continue;
                }
            }
            ++it;
        }
        // Prune native selection rows that were repainted in this frame WITHOUT a matching InvertRect
        // (means conhost dismissed or shrank the selection off those rows!).
        if (!dc->nativeSelRows.empty()) {
            dc->nativeSelRows.erase(
                std::remove_if(dc->nativeSelRows.begin(), dc->nativeSelRows.end(),
                    [](const NativeSelRow& sr) { return sr.rowRepaintedInFrame && !sr.paintedInFrame; }),
                dc->nativeSelRows.end());
            for (auto& sr : dc->nativeSelRows) {
                sr.paintedInFrame = false;
                sr.rowRepaintedInFrame = false;
            }
        }
        if (erasedAny) {
            PruneEmptyDc(srcDcKey);
        }
    }

    void CancelActiveClusterOp() noexcept {
        if (!m_activeOp.active) return;
        const uintptr_t dcKey = m_activeOp.dcKey;
        m_activeOp = {};
        PruneEmptyRowsAndDc(dcKey);
    }

    // Records a painted text run on (dcKey, rowTop) covering logical [runLogicalLeft, runLogicalRight).
    // `localCompactSpans` and `localClusters` are relative to `runLogicalLeft` (0-based within the run).
    // Returns the horizontal shift (pixels to subtract from runLogicalLeft) caused by earlier
    // compacted clusters strictly to the left of `runLogicalLeft` on the same row.
    int OnTextRun(
        uintptr_t dcKey,
        int rowTop,
        int cellW,
        int cellH,
        int runLogicalLeft,
        int runLogicalRight,
        const std::vector<ConhostCompactSpan>& localCompactSpans,
        const std::vector<ConhostEmojiCluster>* localClusters = nullptr,
        const wchar_t* runText = nullptr,
        size_t runTextLen = 0,
        const int* runDx = nullptr,
        uint32_t bkColor = 0xFFFFFFFFu)
    {
        if (dcKey == 0u || runLogicalRight <= runLogicalLeft) return 0;

        const bool hasLocalSpans    = !localCompactSpans.empty();
        const bool hasLocalClusters = (localClusters != nullptr && !localClusters->empty());

        DcEntry* dc = FindDc(dcKey);
        if (!dc) {
            if (!hasLocalSpans && !hasLocalClusters) {
                return 0;
            }
            dc = &GetOrCreateDc(dcKey);
        }
        m_lastActiveDc = dcKey;
        if (cellW > 0) dc->lastCellW = cellW;
        if (cellH > 0) dc->lastRowH  = cellH;

        ConhostRowLayout* row = FindRowByTop(*dc, rowTop);
        const int shiftBefore = row ? row->ShiftBefore(runLogicalLeft) : 0;

        if (!row) {
            if (!hasLocalSpans && !hasLocalClusters) {
                return 0;
            }
            if (dc->rows.size() >= kMaxRowsPerDc) {
                dc->rows.erase(dc->rows.begin());
            }
            ConhostRowLayout nr{};
            nr.rowTop = rowTop;
            nr.rowH   = (cellH > 0) ? cellH : (dc->lastRowH > 0 ? dc->lastRowH : 16);
            nr.cellW  = (cellW > 0) ? cellW : (dc->lastCellW > 0 ? dc->lastCellW : 8);
            dc->rows.push_back(std::move(nr));
            row = &dc->rows.back();
        } else {
            if (cellH > 0) row->rowH  = cellH;
            if (cellW > 0) row->cellW = cellW;
        }

        if (bkColor != 0xFFFFFFFFu) {
            row->lastBkColor = bkColor;
        }
        const uint64_t curStamp = ++row->paintSerial;
        MarkNativeSelRowRepainted(*dc, rowTop);

        if (runText != nullptr) {
            row->UpdateCellsFromText(runLogicalLeft, runLogicalRight, runText, runTextLen, runDx);
            const int curRight = row->NonSpaceLogicalRight();
            if (curRight > row->prevFrameNonSpaceRight) {
                row->nonSpaceGrewInFrame = true;
            }
        }

        // During a 1-frame navigation probe (Left/Right), conhost may temporarily repaint only a
        // partial sub-range strictly inside the active cluster to move the cursor into it.
        // Preserve the cluster's span & metadata and schedule a clean full-row repaint when done!
        const bool protectNavInterior =
            m_activeOp.active &&
            (m_activeOp.key == ConhostEditKey::Left || m_activeOp.key == ConhostEditKey::Right) &&
            m_activeOp.dcKey == dcKey &&
            m_activeOp.rowTop == rowTop &&
            runLogicalLeft >= m_activeOp.cluster.logicalStart &&
            runLogicalRight <= m_activeOp.cluster.logicalEnd &&
            (runLogicalLeft > m_activeOp.cluster.logicalStart || runLogicalRight < m_activeOp.cluster.logicalEnd);

        if (protectNavInterior) {
            m_activeOp.needsRowRefresh = true;
            return shiftBefore;
        }

        // Remove any prior spans/clusters overwritten by [runLogicalLeft, runLogicalRight)
        row->spans.erase(
            std::remove_if(row->spans.begin(), row->spans.end(),
                [&](const ConhostCompactSpan& sp) {
                    return sp.logicalEnd > runLogicalLeft && sp.logicalStart < runLogicalRight;
                }),
            row->spans.end());

        row->clusters.erase(
            std::remove_if(row->clusters.begin(), row->clusters.end(),
                [&](const ConhostEmojiCluster& cl) {
                    return cl.logicalEnd > runLogicalLeft && cl.logicalStart < runLogicalRight;
                }),
            row->clusters.end());

        for (const auto& loc : localCompactSpans) {
            if (loc.SavedDx() <= 0) continue;
            ConhostCompactSpan absSp{};
            absSp.logicalStart = runLogicalLeft + loc.logicalStart;
            absSp.logicalEnd   = runLogicalLeft + loc.logicalEnd;
            absSp.visualWidth  = loc.visualWidth;
            absSp.stamp        = curStamp;
            row->spans.push_back(absSp);
        }

        if (localClusters) {
            for (const auto& loc : *localClusters) {
                if (loc.utf16Units < 2u || loc.LogicalWidth() <= 0) continue;
                ConhostEmojiCluster absCl = loc;
                absCl.logicalStart = runLogicalLeft + loc.logicalStart;
                absCl.logicalEnd   = runLogicalLeft + loc.logicalEnd;
                absCl.stamp        = curStamp;
                row->clusters.push_back(absCl);
            }
        }

        const bool keepRowForActiveOp =
            m_activeOp.active && m_activeOp.dcKey == dcKey && m_activeOp.rowTop == rowTop;
        if (row->spans.empty() && row->clusters.empty() && !keepRowForActiveOp) {
            EraseRowByTop(*dc, rowTop);
            PruneEmptyDc(dcKey);
        } else if (!row->spans.empty() || !row->clusters.empty()) {
            std::sort(row->spans.begin(), row->spans.end(),
                [](const ConhostCompactSpan& a, const ConhostCompactSpan& b) {
                    return a.logicalStart < b.logicalStart;
                });
            std::sort(row->clusters.begin(), row->clusters.end(),
                [](const ConhostEmojiCluster& a, const ConhostEmojiCluster& b) {
                    return a.logicalStart < b.logicalStart;
                });
        }
        return shiftBefore;
    }

    // Convenience for plain-text runs (ExtTextOutW with c > 0) that have no newly compacted clusters.
    int OnPlainTextRun(
        uintptr_t dcKey,
        int rowTop,
        int runLogicalLeft,
        int runLogicalRight,
        const wchar_t* runText = nullptr,
        size_t runTextLen = 0,
        const int* runDx = nullptr,
        uint32_t bkColor = 0xFFFFFFFFu,
        const std::vector<ConhostEmojiCluster>* localClusters = nullptr,
        int cellW = 0,
        int cellH = 0)
    {
        const std::vector<ConhostCompactSpan> emptySpans;
        return OnTextRun(dcKey, rowTop, cellW, cellH, runLogicalLeft, runLogicalRight,
                         emptySpans, localClusters, runText, runTextLen, runDx, bkColor);
    }

    // Transforms an InvertRect (native selection) or PatBlt(DSTINVERT/PATINVERT) (cursor) rect.
    // `isSelectionInvert == true` when called from Hook_ConhostInvertRect (GdiEngine::PaintSelection):
    // records per-row native selection extents without touching caret state and maps both endpoints!
    ConhostRectTransformResult TransformInvertRect(
        uintptr_t dcKey, int left, int top, int right, int bottom, bool isSelectionInvert = false)
    {
        ConhostRectTransformResult res{ false, left, top, right, bottom };
        if (dcKey == 0u || right <= left || bottom <= top) return res;
        DcEntry* dc = FindDc(dcKey);
        if (!dc) return res;

        const int w = right - left;
        const int h = bottom - top;
        ConhostRowLayout* row = FindRowContainingSpan(*dc, top, bottom);
        const int effCellW = (row && row->cellW > 0) ? row->cellW : (dc->lastCellW > 0 ? dc->lastCellW : 8);
        const int effRowH  = (row && row->rowH > 0)  ? row->rowH  : (dc->lastRowH > 0  ? dc->lastRowH  : 16);
        const int narrowThreshold = std::max(effCellW * 2 + 2, 16);

        if (isSelectionInvert) {
            // Native conhost selection highlight (GdiEngine::PaintSelection -> InvertRect).
            // Record exact logical endpoints per row (even if the row has no compacted spans!)
            // so Shift+Left/Right atomic selection stepping works across all emoji types!
            if (h <= effRowH + 2) {
                const int selRowTop = row ? row->rowTop : top;
                RecordNativeSelRow(*dc, selRowTop, left, right);
                dc->nativeSelUpdatedInFrame = true;
                m_lastActiveDc = dcKey;
            }
            if (!row || row->spans.empty()) return res;

            const int newLeft = row->MapLogicalX(left);
            int newRight = row->MapLogicalX(right);
            if (newRight < newLeft) newRight = newLeft;
            if (newLeft != left || newRight != right) {
                res.modified = true;
                res.left     = newLeft;
                res.right    = newRight;
            }
            return res;
        }

        if (w <= narrowThreshold && h <= effRowH + 2) {
            dc->hasCaret            = true;
            dc->caretLogicalX       = left;
            dc->caretTop            = top;
            dc->caretBottom         = bottom;
            dc->caretUpdatedInFrame = true;
            m_lastActiveDc          = dcKey;
            if (row) {
                CalibrateAmbigBmpDoublingLocked(*dc, *row, left);
            }
        }

        if (!row) return res;
        if (row->spans.empty() && !(dc->shellDoublesAmbigBmp && row->TotalAmbigBmpCount() > 0)) return res;

        const int newLeft = (w <= narrowThreshold)
            ? row->MapCursorLogicalX(left, dc->shellDoublesAmbigBmp)
            : row->MapLogicalX(left);
        int newRight = right;
        if (w <= narrowThreshold) {
            // Cursor (underscore / bar / block) -> preserve exact cursor width!
            newRight = newLeft + w;
        } else {
            // Multi-cell selection highlight -> map both endpoints!
            newRight = row->MapLogicalX(right);
            if (newRight < newLeft) newRight = newLeft;
        }
        if (newLeft != left || newRight != right) {
            res.modified = true;
            res.left     = newLeft;
            res.right    = newRight;
        }
        return res;
    }

    // Transforms a FillRect / PatBlt(PATCOPY) / ExtTextOutW(c==0, ETO_OPAQUE) rectangle.
    // `bkColor` (optional COLORREF): when provided and equal to the row's background color with
    // full row height, a narrow 1-2 cell fill is treated as a background erase rather than a cursor.
    ConhostRectTransformResult TransformOpaqueFillRect(
        uintptr_t dcKey, int left, int top, int right, int bottom, uint32_t bkColor = 0xFFFFFFFFu)
    {
        ConhostRectTransformResult res{ false, left, top, right, bottom };
        if (dcKey == 0u || right <= left || bottom <= top) return res;
        DcEntry* dc = FindDc(dcKey);
        if (!dc) return res;

        const int w = right - left;
        const int h = bottom - top;
        const int fallbackCellW = (dc->lastCellW > 0) ? dc->lastCellW : 8;
        const int fallbackRowH  = (dc->lastRowH > 0)  ? dc->lastRowH  : 16;

        // Check if this rect sits cleanly within a single tracked row
        ConhostRowLayout* singleRow = FindRowContainingSpan(*dc, top, bottom);
        if (singleRow) {
            const int narrowThreshold = std::max(singleRow->cellW * 2 + 2, 16);
            const bool isSameBgFullRowHeight =
                (bkColor != 0xFFFFFFFFu) &&
                (singleRow->lastBkColor != 0xFFFFFFFFu) &&
                (bkColor == singleRow->lastBkColor) &&
                (top <= singleRow->rowTop && bottom >= singleRow->rowTop + singleRow->rowH);

            if (w <= narrowThreshold && !isSameBgFullRowHeight) {
                // Solid-color / filled-box / bar cursor or narrow cursor paint -> track caret & shift!
                dc->hasCaret            = true;
                dc->caretLogicalX       = left;
                dc->caretTop            = top;
                dc->caretBottom         = bottom;
                dc->caretUpdatedInFrame = true;
                m_lastActiveDc          = dcKey;
                CalibrateAmbigBmpDoublingLocked(*dc, *singleRow, left);

                if (!singleRow->spans.empty() || (dc->shellDoublesAmbigBmp && singleRow->TotalAmbigBmpCount() > 0)) {
                    const int newLeft  = singleRow->MapCursorLogicalX(left, dc->shellDoublesAmbigBmp);
                    const int newRight = newLeft + w;
                    if (newLeft != left || newRight != right) {
                        res.modified = true;
                        res.left     = newLeft;
                        res.right    = newRight;
                    }
                }
                return res;
            }

            // Single-row background clear (wide clear OR same-background narrow tail erase):
            // Defer span/cluster/cell removal until BitBlt EndPaint (FlushPendingClears) so conhost's
            // RenderThread FillRect -> ScriptStringOut sequence NEVER leaves a mid-frame window
            // where WindowThread's OnUserKeyDown sees an empty row or zero NonSpaceLogicalRight()!
            const uint64_t clrSerial = ++singleRow->paintSerial;
            MarkNativeSelRowRepainted(*dc, singleRow->rowTop);

            if (!singleRow->spans.empty()) {
                const int newLeft = singleRow->MapLogicalX(left);
                if (newLeft != left) {
                    res.modified = true;
                    res.left     = newLeft;
                    res.right    = right; // Keep original right so vacated tail + trailing cells are cleared!
                }
            }
            if (singleRow->pendingClear) {
                singleRow->pendingClearLeft  = std::min(singleRow->pendingClearLeft, left);
                singleRow->pendingClearRight = std::max(singleRow->pendingClearRight, right);
                singleRow->pendingClearSerial = clrSerial;
            } else {
                singleRow->pendingClear       = true;
                singleRow->pendingClearSerial = clrSerial;
                singleRow->pendingClearLeft   = left;
                singleRow->pendingClearRight  = right;
            }
            return res;
        }

        // Narrow solid-color cursor on an untracked row (e.g. after pressing Enter onto a plain row):
        // update caret position so we know the cursor left any tracked emoji row!
        if (w <= std::max(fallbackCellW * 2 + 2, 16) && h <= fallbackRowH + 2 &&
            (bkColor == 0xFFFFFFFFu || h < fallbackRowH))
        {
            dc->hasCaret            = true;
            dc->caretLogicalX       = left;
            dc->caretTop            = top;
            dc->caretBottom         = bottom;
            dc->caretUpdatedInFrame = true;
            m_lastActiveDc          = dcKey;
            return res;
        }

        // Multi-row or non-compacted-row background clear: invalidate any spans/clusters covered by rect
        bool erasedAny = false;
        for (auto it = dc->rows.begin(); it != dc->rows.end(); ) {
            const int rTop = it->rowTop;
            const int rBot = rTop + std::max(it->rowH, 1);
            if (rBot > top && rTop < bottom) {
                ++it->paintSerial;
                it->ClearCellRange(left, right);
                it->spans.erase(
                    std::remove_if(it->spans.begin(), it->spans.end(),
                        [&](const ConhostCompactSpan& sp) {
                            return sp.logicalEnd > left && sp.logicalStart < right;
                        }),
                    it->spans.end());
                it->clusters.erase(
                    std::remove_if(it->clusters.begin(), it->clusters.end(),
                        [&](const ConhostEmojiCluster& cl) {
                            return cl.logicalEnd > left && cl.logicalStart < right;
                        }),
                    it->clusters.end());
                if (it->spans.empty() && it->clusters.empty()) {
                    if (m_activeOp.active && m_activeOp.dcKey == dcKey && m_activeOp.rowTop == it->rowTop) {
                        m_activeOp = {};
                    }
                    it = dc->rows.erase(it);
                    erasedAny = true;
                    continue;
                }
            }
            ++it;
        }
        if (erasedAny) {
            PruneEmptyDc(dcKey);
        }
        return res;
    }

    // Handles self-DC vertical scrolling: BitBlt(memDC, dstX, dstY, cx, cy, memDC, srcX, srcY, SRCCOPY).
    void OnVerticalScroll(uintptr_t dcKey, int srcY, int dstY, int cy) {
        if (dcKey == 0u || srcY == dstY || cy <= 0) return;
        DcEntry* dc = FindDc(dcKey);
        if (!dc || dc->rows.empty()) return;

        const int dy = dstY - srcY;
        const int srcBot = srcY + cy;
        const int dstBot = dstY + cy;

        std::vector<ConhostRowLayout> nextRows;
        nextRows.reserve(dc->rows.size());
        for (auto& r : dc->rows) {
            const int rTop = r.rowTop;
            const int rBot = rTop + std::max(r.rowH, 1);
            if (rTop >= srcY && rTop < srcBot) {
                r.rowTop += dy;
                if (r.rowTop >= 0) {
                    nextRows.push_back(std::move(r));
                }
            } else if (rBot <= dstY || rTop >= dstBot) {
                nextRows.push_back(std::move(r));
            }
        }
        dc->rows = std::move(nextRows);
        if (dc->hasCaret && dc->caretTop >= srcY && dc->caretTop < srcBot) {
            dc->caretTop    += dy;
            dc->caretBottom += dy;
        }
        if (m_activeOp.active && m_activeOp.dcKey == dcKey) {
            m_activeOp = {};
        }
        dc->nativeSelRows.clear();
        if (m_mouseDrag.active && m_mouseDrag.dcKey == dcKey) {
            m_mouseDrag = {};
        }
        if (dc->rows.empty()) {
            PruneEmptyDc(dcKey);
        }
    }

    // Expands a backbuffer-to-window BitBlt(hdcDst, x, y, cx, cy, hdcSrc, x, y, SRCCOPY)
    // horizontally leftward whenever a compacted row intersects [y, y + cy) so cursor blinks
    // and partial dirty-rect repaints at visual X < logical X always reach the screen!
    bool ComputeExpandedBlitLeft(
        uintptr_t srcDcKey, int x, int y, int cx, int cy, int& outNewX, int& outNewCx) const noexcept
    {
        outNewX  = x;
        outNewCx = cx;
        if (srcDcKey == 0u || x <= 0 || cx <= 0 || cy <= 0) return false;
        const DcEntry* dc = FindDc(srcDcKey);
        if (!dc || dc->rows.empty()) return false;

        const int blitBot = y + cy;
        int minVisualX = x;
        for (const auto& r : dc->rows) {
            const int rTop = r.rowTop;
            const int rBot = rTop + std::max(r.rowH, 1);
            if (rBot > y && rTop < blitBot &&
                (!r.spans.empty() || (dc->shellDoublesAmbigBmp && r.TotalAmbigBmpCount() > 0))) {
                const int mapped = r.MapCursorLogicalX(x, dc->shellDoublesAmbigBmp);
                if (mapped < minVisualX) {
                    minVisualX = mapped;
                }
            }
        }
        if (minVisualX < x) {
            if (minVisualX < 0) minVisualX = 0;
            outNewX  = minVisualX;
            outNewCx = cx + (x - minVisualX);
            return true;
        }
        return false;
    }

    // Maps logical caret coordinates for SetCaretPos(x, y) (IME candidate window alignment)
    // and captures caret coordinates as a fallback when no cursor paint has occurred yet.
    int MapCaretX(int x, int y) noexcept {
        if (m_dcs.empty()) return x;
        DcEntry* dc = m_lastActiveDc ? FindDc(m_lastActiveDc) : &m_dcs.back();
        if (!dc) dc = &m_dcs.back();
        if (x >= 0 && y >= 0 && !dc->caretUpdatedInFrame) {
            dc->hasCaret      = true;
            dc->caretLogicalX = x;
            dc->caretTop      = y;
            dc->caretBottom   = y + std::max(dc->lastRowH, 1);
        }
        if (x <= 0) return x;
        for (const auto& r : dc->rows) {
            const int rTop = r.rowTop;
            const int rBot = rTop + std::max(r.rowH, 1);
            if (y >= rTop && y < rBot &&
                (!r.spans.empty() || (dc->shellDoublesAmbigBmp && r.TotalAmbigBmpCount() > 0))) {
                return r.MapCursorLogicalX(x, dc->shellDoublesAmbigBmp);
            }
        }
        return x;
    }

    // =========================================================================
    // Mouse Drag Visual->Logical Remapping & Atomic Cluster Snapping
    // =========================================================================

    // Maps client-space visual mouse coordinates (visX, visY) on WM_LBUTTONDOWN / WM_MOUSEMOVE /
    // WM_LBUTTONUP / WM_LBUTTONDBLCLK into conhost's uncompacted logical cell grid and snaps
    // selection anchors/endpoints to whole compound-emoji cluster boundaries!
    ConhostMouseRemapResult OnMouseMessage(
        uintptr_t hwndKey, uint32_t msg, uint32_t wParam, int visX, int visY) noexcept
    {
        ConhostMouseRemapResult res{};
        res.logicalX = visX;
        if (m_dcs.empty()) {
            if (msg == 0x0202u /*WM_LBUTTONUP*/) m_mouseDrag = {};
            return res;
        }
        DcEntry* dc = m_lastActiveDc ? FindDc(m_lastActiveDc) : &m_dcs.back();
        if (!dc) dc = &m_dcs.back();

        constexpr uint32_t kWmMouseMove     = 0x0200u;
        constexpr uint32_t kWmLButtonDown   = 0x0201u;
        constexpr uint32_t kWmLButtonUp     = 0x0202u;
        constexpr uint32_t kWmLButtonDblClk = 0x0203u;
        constexpr uint32_t kMkLButton       = 0x0001u;
        constexpr uint32_t kMkShift         = 0x0004u;

        const ConhostRowLayout* row = FindRowContainingY(*dc, visY);
        const int effCellW = (row && row->cellW > 0) ? row->cellW : (dc->lastCellW > 0 ? dc->lastCellW : 8);
        const int halfCell = std::max(effCellW / 2, 1);

        int clIdx = -1;
        const int rawLogicalX = row ? row->MapVisualXToLogical(visX, clIdx) : visX;
        const ConhostEmojiCluster* hitCl = (row && clIdx >= 0) ? &row->clusters[static_cast<size_t>(clIdx)] : nullptr;

        if (msg == kWmLButtonDblClk) {
            m_mouseDrag = {};
            if (rawLogicalX != visX) {
                res.modified = true;
                res.logicalX = rawLogicalX;
            }
            return res;
        }

        if (msg == kWmLButtonDown) {
            const bool isShiftClick = (wParam & kMkShift) != 0u;
            if (isShiftClick && m_mouseDrag.hasAnchor) {
                const bool forward = (visY > m_mouseDrag.anchorRowBottom) ||
                                     (visY >= m_mouseDrag.anchorRowTop && rawLogicalX >= m_mouseDrag.anchorLogicalX);
                int snappedX = rawLogicalX;
                if (hitCl) {
                    snappedX = forward ? (hitCl->logicalEnd - halfCell) : (hitCl->logicalStart + halfCell);
                }
                m_mouseDrag.active = true;
                m_mouseDrag.lastMappedX = snappedX;
                if (snappedX != visX) {
                    res.modified = true;
                    res.logicalX = snappedX;
                }
                return res;
            }

            m_mouseDrag = {};
            m_mouseDrag.active    = true;
            m_mouseDrag.hasAnchor = true;
            m_mouseDrag.hwndKey   = hwndKey;
            m_mouseDrag.dcKey     = dc->dcKey;
            m_mouseDrag.anchorY   = visY;
            m_mouseDrag.anchorRowTop    = row ? row->rowTop : visY;
            m_mouseDrag.anchorRowBottom = row ? (row->rowTop + std::max(row->rowH, 1)) : (visY + std::max(dc->lastRowH, 16));
            m_mouseDrag.anchorCellW     = effCellW;

            int snappedX = rawLogicalX;
            if (hitCl) {
                m_mouseDrag.anchorHasCluster   = true;
                m_mouseDrag.anchorCluster      = *hitCl;
                m_mouseDrag.anchorAtClusterEnd = false;
                snappedX = hitCl->logicalStart + halfCell;
                const int endCellX = hitCl->logicalEnd - halfCell;
                if (endCellX > snappedX) {
                    res.needExtendCluster = true;
                    res.extendClusterX    = endCellX;
                }
            }
            m_mouseDrag.anchorLogicalX = snappedX;
            m_mouseDrag.lastMappedX    = snappedX;
            if (snappedX != visX) {
                res.modified = true;
                res.logicalX = snappedX;
            }
            return res;
        }

        if (msg == kWmMouseMove) {
            if (!m_mouseDrag.active || (wParam & kMkLButton) == 0u || m_mouseDrag.hwndKey != hwndKey) {
                return res;
            }
            const bool strictlyAboveAnchorRow = (visY < m_mouseDrag.anchorRowTop);
            const bool strictlyBelowAnchorRow = (visY >= m_mouseDrag.anchorRowBottom);
            const bool onAnchorRow = !strictlyAboveAnchorRow && !strictlyBelowAnchorRow;

            int snappedX = rawLogicalX;
            if (m_mouseDrag.anchorHasCluster) {
                const int aHalf = std::max(m_mouseDrag.anchorCellW / 2, 1);
                const bool beforeAnchorCluster =
                    strictlyAboveAnchorRow ||
                    (onAnchorRow && rawLogicalX < m_mouseDrag.anchorCluster.logicalStart);
                const bool insideAnchorCluster =
                    onAnchorRow &&
                    rawLogicalX >= m_mouseDrag.anchorCluster.logicalStart &&
                    rawLogicalX < m_mouseDrag.anchorCluster.logicalEnd;

                if (beforeAnchorCluster) {
                    if (!m_mouseDrag.anchorAtClusterEnd) {
                        m_mouseDrag.anchorAtClusterEnd = true;
                        res.needReAnchor = true;
                        res.reAnchorX    = m_mouseDrag.anchorCluster.logicalEnd - aHalf;
                        res.reAnchorY    = m_mouseDrag.anchorY;
                    }
                    if (hitCl) {
                        snappedX = hitCl->logicalStart + halfCell;
                    }
                } else {
                    if (m_mouseDrag.anchorAtClusterEnd) {
                        m_mouseDrag.anchorAtClusterEnd = false;
                        res.needReAnchor = true;
                        res.reAnchorX    = m_mouseDrag.anchorCluster.logicalStart + aHalf;
                        res.reAnchorY    = m_mouseDrag.anchorY;
                    }
                    if (insideAnchorCluster) {
                        snappedX = m_mouseDrag.anchorCluster.logicalEnd - aHalf;
                    } else if (hitCl) {
                        snappedX = hitCl->logicalEnd - halfCell;
                    }
                }
            } else {
                const bool backward =
                    strictlyAboveAnchorRow ||
                    (onAnchorRow && rawLogicalX < m_mouseDrag.anchorLogicalX);
                if (hitCl) {
                    snappedX = backward ? (hitCl->logicalStart + halfCell) : (hitCl->logicalEnd - halfCell);
                }
            }

            m_mouseDrag.lastMappedX = snappedX;
            if (snappedX != visX) {
                res.modified = true;
                res.logicalX = snappedX;
            }
            return res;
        }

        if (msg == kWmLButtonUp) {
            if (m_mouseDrag.active && m_mouseDrag.hwndKey == hwndKey) {
                const bool strictlyAboveAnchorRow = (visY < m_mouseDrag.anchorRowTop);
                const bool strictlyBelowAnchorRow = (visY >= m_mouseDrag.anchorRowBottom);
                const bool onAnchorRow = !strictlyAboveAnchorRow && !strictlyBelowAnchorRow;
                const bool backward = m_mouseDrag.anchorHasCluster
                    ? (strictlyAboveAnchorRow || (onAnchorRow && rawLogicalX < m_mouseDrag.anchorCluster.logicalStart))
                    : (strictlyAboveAnchorRow || (onAnchorRow && rawLogicalX < m_mouseDrag.anchorLogicalX));
                int snappedX = rawLogicalX;
                if (hitCl) {
                    snappedX = backward ? (hitCl->logicalStart + halfCell) : (hitCl->logicalEnd - halfCell);
                }
                m_mouseDrag.active = false;
                if (snappedX != visX) {
                    res.modified = true;
                    res.logicalX = snappedX;
                }
            } else {
                m_mouseDrag.active = false;
            }
            return res;
        }

        return res;
    }

    // Clears cached native selection tracking (e.g. on Escape / Ctrl+C / non-Shift editing key).
    void ClearNativeSelectionState() noexcept {
        for (auto& dc : m_dcs) {
            dc.nativeSelRows.clear();
            dc.nativeSelUpdatedInFrame = false;
        }
    }

    // =========================================================================
    // Closed-Loop Atomic Compound-Emoji Caret, Deletion & Selection State Machine
    // =========================================================================

    // Called from DispatchMessageW on user WM_KEYDOWN / Backspace WM_CHAR (NOT our own synthetic keys).
    // Returns true if an atomic cluster operation was started/updated for this keystroke.
    bool OnUserKeyDown(uintptr_t hwndKey, ConhostEditKey key, uint64_t nowMs) {
        if (key == ConhostEditKey::None) {
            CancelActiveClusterOp();
            return false;
        }
        if (m_dcs.empty()) {
            CancelActiveClusterOp();
            return false;
        }
        DcEntry* dc = m_lastActiveDc ? FindDc(m_lastActiveDc) : &m_dcs.back();
        if (!dc) {
            CancelActiveClusterOp();
            return false;
        }

        // Shift+Left / Shift+Right: unified observer for BOTH native conhost selection (cmd.exe /
        // Mark Mode -> InvertRect) AND PSReadLine selection (powershell.exe 5.1 / pwsh 7 -> caret move)!
        if (key == ConhostEditKey::ShiftLeft || key == ConhostEditKey::ShiftRight) {
            bool anyClusters = false;
            for (const auto& r : dc->rows) {
                if (!r.clusters.empty()) { anyClusters = true; break; }
            }
            if (!anyClusters) {
                CancelActiveClusterOp();
                return false;
            }

            m_activeOp = {};
            m_activeOp.active              = true;
            m_activeOp.hwndKey             = hwndKey;
            m_activeOp.dcKey               = dc->dcKey;
            m_activeOp.key                 = key;
            m_activeOp.targetClusterLocked = false;
            m_activeOp.origCaretX          = dc->hasCaret ? dc->caretLogicalX : -1;
            m_activeOp.origCaretTop        = dc->hasCaret ? dc->caretTop : -1;
            m_activeOp.origCaretBottom     = dc->hasCaret ? dc->caretBottom : -1;
            m_activeOp.origHadNativeSel    = !dc->nativeSelRows.empty();
            m_activeOp.origSelRows         = dc->nativeSelRows;
            m_activeOp.stepsDispatched     = 1;
            m_activeOp.maxTotalSteps       = 32;
            m_activeOp.startMs             = nowMs;
            m_activeOp.lastProgressMs      = nowMs;

            // Snapshot clusters BEFORE Step 1 runs (PSReadLine splits emoji color runs on Step 1!)
            const bool useAmbigDouble = dc->shellDoublesAmbigBmp;
            m_activeOp.snapRows.clear();
            for (const auto& r : dc->rows) {
                if (r.clusters.empty()) continue;
                SnapClusterRow sr{};
                sr.rowTop = r.rowTop;
                sr.rowH   = r.rowH;
                sr.cellW  = r.cellW;
                sr.rawClusters = r.clusters;
                sr.cursorClusters.reserve(r.clusters.size());
                int priorAmbig = 0;
                for (const auto& cl : r.clusters) {
                    sr.cursorClusters.push_back(
                        (useAmbigDouble && r.cellW > 0)
                            ? cl.ProjectWithAmbigBmpDoubling(priorAmbig, r.cellW)
                            : cl);
                    priorAmbig += static_cast<int>(cl.ambigBmpCount);
                }
                m_activeOp.snapRows.push_back(std::move(sr));
            }
            dc->caretUpdatedInFrame     = false;
            dc->nativeSelUpdatedInFrame = false;
            return true;
        }

        // Unmodified Left / Right / Backspace / Delete dismisses native conhost selection
        dc->nativeSelRows.clear();
        dc->nativeSelUpdatedInFrame = false;

        if (!dc->hasCaret) {
            CancelActiveClusterOp();
            return false;
        }

        const ConhostRowLayout* row = FindRowContainingSpan(*dc, dc->caretTop, dc->caretBottom);
        if (!row || row->clusters.empty()) {
            CancelActiveClusterOp();
            return false;
        }

        const int cx = dc->caretLogicalX;
        const bool useAmbigDouble = dc->shellDoublesAmbigBmp && (row->cellW > 0);
        const ConhostEmojiCluster* hitRaw = nullptr;
        ConhostEmojiCluster hitCursor{};
        int priorAmbig = 0;
        for (const auto& cl : row->clusters) {
            const ConhostEmojiCluster eff = useAmbigDouble
                ? cl.ProjectWithAmbigBmpDoubling(priorAmbig, row->cellW)
                : cl;
            if (key == ConhostEditKey::Left || key == ConhostEditKey::Back) {
                if (cx > eff.logicalStart && cx <= eff.logicalEnd) {
                    hitRaw    = &cl;
                    hitCursor = eff;
                    break;
                }
            } else {
                if (cx >= eff.logicalStart && cx < eff.logicalEnd) {
                    hitRaw    = &cl;
                    hitCursor = eff;
                    break;
                }
            }
            priorAmbig += static_cast<int>(cl.ambigBmpCount);
        }

        if (!hitRaw || hitRaw->utf16Units < 2u || hitRaw->LogicalWidth() <= 0) {
            CancelActiveClusterOp();
            return false;
        }

        // Rapid user double-tap on the exact same cluster before the probe frame rendered
        if (m_activeOp.active &&
            m_activeOp.hwndKey == hwndKey &&
            m_activeOp.key == key &&
            m_activeOp.rowTop == row->rowTop &&
            m_activeOp.cluster.logicalStart == hitRaw->logicalStart &&
            (nowMs - m_activeOp.startMs) < 250u)
        {
            if (m_activeOp.stepsDispatched < m_activeOp.maxTotalSteps) {
                ++m_activeOp.stepsDispatched;
            }
            m_activeOp.lastProgressMs = nowMs;
            return true;
        }

        m_activeOp = {};
        m_activeOp.active              = true;
        m_activeOp.hwndKey             = hwndKey;
        m_activeOp.dcKey               = dc->dcKey;
        m_activeOp.key                 = key;
        m_activeOp.targetClusterLocked = true;
        m_activeOp.rowTop              = row->rowTop;
        m_activeOp.rowH                = row->rowH;
        m_activeOp.cellW               = row->cellW;
        m_activeOp.cluster             = *hitRaw;
        m_activeOp.cursorCluster       = hitCursor;
        m_activeOp.origCaretX          = cx;
        m_activeOp.lastCaretX          = cx;
        m_activeOp.origRowRight        = row->NonSpaceLogicalRight();
        m_activeOp.lastRowRight        = m_activeOp.origRowRight;
        m_activeOp.origPaintSerial     = row->paintSerial;
        m_activeOp.origStartChar       = row->CellCharAtX(hitRaw->logicalStart);
        m_activeOp.stepsDispatched     = 1;
        m_activeOp.maxTotalSteps       = static_cast<int>(hitRaw->utf16Units);
        m_activeOp.startMs             = nowMs;
        m_activeOp.lastProgressMs      = nowMs;
        dc->caretUpdatedInFrame        = false;
        return true;
    }

    // Called immediately after conhost flushes a backbuffer-to-window BitBlt frame.
    // Evaluates actual console progress and returns the exact remaining synthetic key burst (if any).
    ConhostFrameDecision OnFrameCommitted(
        uintptr_t srcDcKey, uint64_t nowMs, int pendingSyntheticCount) noexcept
    {
        ConhostFrameDecision out{};
        if (!m_activeOp.active) return out;
        if (srcDcKey != 0u && m_activeOp.dcKey != 0u && srcDcKey != m_activeOp.dcKey) {
            return out;
        }

        auto finishOp = [&](bool forceRefresh) -> ConhostFrameDecision {
            ConhostFrameDecision d{};
            if (forceRefresh || m_activeOp.needsRowRefresh) {
                d.invalidateRow = true;
                d.invRowTop     = m_activeOp.rowTop;
                d.invRowBottom  = m_activeOp.rowTop + std::max(m_activeOp.rowH, 16);
            }
            const uintptr_t doneDc = m_activeOp.dcKey;
            m_activeOp = {};
            PruneEmptyRowsAndDc(doneDc);
            return d;
        };

        if ((nowMs - m_activeOp.startMs) > 350u) {
            return finishOp(false);
        }
        if (pendingSyntheticCount > 0) {
            m_activeOp.lastProgressMs = nowMs;
            return out;
        }

        DcEntry* dc = FindDc(m_activeOp.dcKey);
        if (!dc) {
            return finishOp(false);
        }
        const bool caretMovedThisFrame = dc->caretUpdatedInFrame;
        const bool selUpdatedThisFrame = dc->nativeSelUpdatedInFrame;
        dc->caretUpdatedInFrame     = false;
        dc->nativeSelUpdatedInFrame = false;

        // =====================================================================
        // Shift+Left / Shift+Right: unified atomic selection stepper for BOTH
        // native conhost selection (cmd.exe / Mark Mode -> InvertRect) AND
        // PSReadLine keyboard selection (powershell.exe 5.1 / pwsh 7 -> caret)
        // =====================================================================
        if (m_activeOp.key == ConhostEditKey::ShiftLeft || m_activeOp.key == ConhostEditKey::ShiftRight) {
            if (!m_activeOp.targetClusterLocked) {
                bool nativeSelChanged = false;
                int  edgeRowTop = -1;
                int  origEdgeX  = 0;
                int  curEdgeX   = 0;
                bool trackLeft  = true;
                bool movingLeft = (m_activeOp.key == ConhostEditKey::ShiftLeft);

                if (selUpdatedThisFrame || dc->nativeSelRows.size() != m_activeOp.origSelRows.size()) {
                    for (const auto& curSr : dc->nativeSelRows) {
                        const NativeSelRow* prevSr = nullptr;
                        for (const auto& o : m_activeOp.origSelRows) {
                            if (o.rowTop == curSr.rowTop) { prevSr = &o; break; }
                        }
                        if (!prevSr) {
                            nativeSelChanged = true;
                            edgeRowTop = curSr.rowTop;
                            if (m_activeOp.key == ConhostEditKey::ShiftRight) {
                                origEdgeX  = curSr.left;
                                curEdgeX   = curSr.right;
                                trackLeft  = false;
                                movingLeft = false;
                            } else {
                                origEdgeX  = curSr.right;
                                curEdgeX   = curSr.left;
                                trackLeft  = true;
                                movingLeft = true;
                            }
                            break;
                        } else if (curSr.left != prevSr->left) {
                            nativeSelChanged = true;
                            edgeRowTop = curSr.rowTop;
                            origEdgeX  = prevSr->left;
                            curEdgeX   = curSr.left;
                            trackLeft  = true;
                            movingLeft = (curSr.left < prevSr->left);
                            break;
                        } else if (curSr.right != prevSr->right) {
                            nativeSelChanged = true;
                            edgeRowTop = curSr.rowTop;
                            origEdgeX  = prevSr->right;
                            curEdgeX   = curSr.right;
                            trackLeft  = false;
                            movingLeft = (curSr.right < prevSr->right);
                            break;
                        }
                    }
                }

                if (nativeSelChanged) {
                    const NativeSelRow* activeCurSr = nullptr;
                    for (const auto& sr : dc->nativeSelRows) {
                        if (sr.rowTop == edgeRowTop) { activeCurSr = &sr; break; }
                    }
                    const SnapClusterRow* snapRow = nullptr;
                    for (const auto& sr : m_activeOp.snapRows) {
                        if (sr.rowTop == edgeRowTop) { snapRow = &sr; break; }
                    }
                    const ConhostEmojiCluster* hitCl = nullptr;
                    if (snapRow) {
                        for (const auto& cl : snapRow->rawClusters) {
                            if (curEdgeX > cl.logicalStart && curEdgeX < cl.logicalEnd) {
                                hitCl = &cl;
                                break;
                            }
                        }
                    }
                    if (!hitCl) {
                        return finishOp(false);
                    }
                    m_activeOp.targetClusterLocked = true;
                    m_activeOp.isNativeSelMode     = true;
                    m_activeOp.selTrackLeftEdge    = trackLeft;
                    m_activeOp.selMovingLeft       = movingLeft;
                    m_activeOp.selOtherEdgeOrigX   = activeCurSr
                        ? (trackLeft ? activeCurSr->right : activeCurSr->left) : 0;
                    m_activeOp.rowTop              = snapRow->rowTop;
                    m_activeOp.rowH                = snapRow->rowH;
                    m_activeOp.cellW               = snapRow->cellW;
                    m_activeOp.cluster             = *hitCl;
                    m_activeOp.cursorCluster       = *hitCl;
                    m_activeOp.origCaretX          = origEdgeX;
                    m_activeOp.lastCaretX          = curEdgeX;
                    m_activeOp.maxTotalSteps       = static_cast<int>(hitCl->utf16Units);

                    int toSend = movingLeft
                        ? ComputeRemainingLeftSteps(*hitCl, origEdgeX, curEdgeX, m_activeOp.stepsDispatched)
                        : ComputeRemainingRightSteps(*hitCl, origEdgeX, curEdgeX, m_activeOp.stepsDispatched);
                    const int budget = m_activeOp.maxTotalSteps - m_activeOp.stepsDispatched;
                    if (toSend > budget) toSend = budget;
                    if (toSend <= 0) {
                        return finishOp(false);
                    }
                    m_activeOp.stepsDispatched += toSend;
                    m_activeOp.lastProgressMs   = nowMs;
                    out.keyToPost   = m_activeOp.key;
                    out.countToPost = toSend;
                    return out;
                }

                // Check PSReadLine mode (caret moved horizontally on Shift+Left/Right without native InvertRect)
                if (dc->hasCaret && (caretMovedThisFrame || dc->caretLogicalX != m_activeOp.origCaretX) &&
                    m_activeOp.origCaretX >= 0 && dc->caretLogicalX != m_activeOp.origCaretX)
                {
                    const int curX = dc->caretLogicalX;
                    const bool movingLeftCaret = (curX < m_activeOp.origCaretX);
                    const SnapClusterRow* snapRow = nullptr;
                    for (const auto& sr : m_activeOp.snapRows) {
                        const int rBot = sr.rowTop + std::max(sr.rowH, 1);
                        if (dc->caretTop >= sr.rowTop && dc->caretBottom <= rBot) {
                            snapRow = &sr;
                            break;
                        }
                    }
                    const ConhostEmojiCluster* hitCur = nullptr;
                    size_t hitIdx = 0;
                    if (snapRow) {
                        for (size_t i = 0; i < snapRow->cursorClusters.size(); ++i) {
                            const auto& cl = snapRow->cursorClusters[i];
                            if (curX > cl.logicalStart && curX < cl.logicalEnd) {
                                hitCur = &cl;
                                hitIdx = i;
                                break;
                            }
                        }
                    }
                    if (!hitCur) {
                        return finishOp(false);
                    }
                    m_activeOp.targetClusterLocked = true;
                    m_activeOp.isNativeSelMode     = false;
                    m_activeOp.selMovingLeft       = movingLeftCaret;
                    m_activeOp.rowTop              = snapRow->rowTop;
                    m_activeOp.rowH                = snapRow->rowH;
                    m_activeOp.cellW               = snapRow->cellW;
                    m_activeOp.cluster             = snapRow->rawClusters[hitIdx];
                    m_activeOp.cursorCluster       = *hitCur;
                    m_activeOp.lastCaretX          = curX;
                    m_activeOp.maxTotalSteps       = static_cast<int>(hitCur->utf16Units);

                    int toSend = movingLeftCaret
                        ? ComputeRemainingLeftSteps(*hitCur, m_activeOp.origCaretX, curX, m_activeOp.stepsDispatched)
                        : ComputeRemainingRightSteps(*hitCur, m_activeOp.origCaretX, curX, m_activeOp.stepsDispatched);
                    const int budget = m_activeOp.maxTotalSteps - m_activeOp.stepsDispatched;
                    if (toSend > budget) toSend = budget;
                    if (toSend <= 0) {
                        return finishOp(false);
                    }
                    m_activeOp.stepsDispatched += toSend;
                    m_activeOp.lastProgressMs   = nowMs;
                    out.keyToPost   = m_activeOp.key;
                    out.countToPost = toSend;
                    return out;
                }

                if ((nowMs - m_activeOp.lastProgressMs) >= 90u) {
                    return finishOp(false);
                }
                return out;
            }

            // Phase 2+ (locked to target cluster): verify completion or issue 2nd-phase burst (e.g. pwsh 7 ❤️‍🔥)
            const ConhostEmojiCluster& cSel = m_activeOp.cursorCluster;
            int curEdgeX = 0;
            if (m_activeOp.isNativeSelMode) {
                const NativeSelRow* curSr = nullptr;
                for (const auto& sr : dc->nativeSelRows) {
                    if (sr.rowTop == m_activeOp.rowTop) { curSr = &sr; break; }
                }
                if (!curSr) {
                    return finishOp(false);
                }
                // Guard against anchor crossover: if the opposite edge started moving (selection flipped
                // past the anchor cell), finish immediately so we NEVER overshoot past the anchor!
                const int otherNow = m_activeOp.selTrackLeftEdge ? curSr->right : curSr->left;
                if (otherNow != m_activeOp.selOtherEdgeOrigX) {
                    return finishOp(false);
                }
                curEdgeX = m_activeOp.selTrackLeftEdge ? curSr->left : curSr->right;
            } else {
                const int rowBot = m_activeOp.rowTop + std::max(m_activeOp.rowH, 1);
                if (!dc->hasCaret || dc->caretTop < m_activeOp.rowTop || dc->caretBottom > rowBot) {
                    return finishOp(false);
                }
                curEdgeX = dc->caretLogicalX;
            }

            if (m_activeOp.selMovingLeft) {
                if (curEdgeX <= cSel.logicalStart) return finishOp(false);
                if (curEdgeX >= m_activeOp.lastCaretX) {
                    if ((nowMs - m_activeOp.lastProgressMs) >= 90u) return finishOp(false);
                    return out;
                }
                int toSend = ComputeRemainingLeftSteps(cSel, m_activeOp.origCaretX, curEdgeX, m_activeOp.stepsDispatched);
                const int budget = m_activeOp.maxTotalSteps - m_activeOp.stepsDispatched;
                if (toSend > budget) toSend = budget;
                if (toSend <= 0) return finishOp(false);
                m_activeOp.lastCaretX      = curEdgeX;
                m_activeOp.stepsDispatched += toSend;
                m_activeOp.lastProgressMs  = nowMs;
                out.keyToPost   = m_activeOp.key;
                out.countToPost = toSend;
                return out;
            } else {
                if (curEdgeX >= cSel.logicalEnd) return finishOp(false);
                if (curEdgeX <= m_activeOp.lastCaretX) {
                    if ((nowMs - m_activeOp.lastProgressMs) >= 90u) return finishOp(false);
                    return out;
                }
                int toSend = ComputeRemainingRightSteps(cSel, m_activeOp.origCaretX, curEdgeX, m_activeOp.stepsDispatched);
                const int budget = m_activeOp.maxTotalSteps - m_activeOp.stepsDispatched;
                if (toSend > budget) toSend = budget;
                if (toSend <= 0) return finishOp(false);
                m_activeOp.lastCaretX      = curEdgeX;
                m_activeOp.stepsDispatched += toSend;
                m_activeOp.lastProgressMs  = nowMs;
                out.keyToPost   = m_activeOp.key;
                out.countToPost = toSend;
                return out;
            }
        }

        // If cursor moved off the active row (e.g. wrapped line start or prompt reset), we are done.
        const int rowBot = m_activeOp.rowTop + std::max(m_activeOp.rowH, 1);
        if (dc->hasCaret && (dc->caretTop < m_activeOp.rowTop || dc->caretBottom > rowBot)) {
            return finishOp(false);
        }

        const ConhostEmojiCluster& cBuf = m_activeOp.cluster;
        const ConhostEmojiCluster& cCur = m_activeOp.cursorCluster;

        if (m_activeOp.key == ConhostEditKey::Left || m_activeOp.key == ConhostEditKey::Back) {
            const int curX = dc->caretLogicalX;
            if (curX <= cCur.logicalStart) {
                return finishOp(false);
            }
            if (curX >= m_activeOp.lastCaretX) {
                if ((nowMs - m_activeOp.lastProgressMs) >= 90u) {
                    return finishOp(false);
                }
                return out;
            }
            int toSend = ComputeRemainingLeftSteps(cCur, m_activeOp.origCaretX, curX, m_activeOp.stepsDispatched);
            const int budget = m_activeOp.maxTotalSteps - m_activeOp.stepsDispatched;
            if (toSend > budget) toSend = budget;
            if (toSend <= 0) {
                return finishOp(false);
            }
            m_activeOp.lastCaretX      = curX;
            m_activeOp.stepsDispatched += toSend;
            m_activeOp.lastProgressMs  = nowMs;
            out.keyToPost   = m_activeOp.key;
            out.countToPost = toSend;
            return out;
        }

        if (m_activeOp.key == ConhostEditKey::Right) {
            const int curX = dc->caretLogicalX;
            if (curX >= cCur.logicalEnd) {
                return finishOp(false);
            }
            if (curX <= m_activeOp.lastCaretX) {
                if ((nowMs - m_activeOp.lastProgressMs) >= 90u) {
                    return finishOp(false);
                }
                return out;
            }
            int toSend = ComputeRemainingRightSteps(cCur, m_activeOp.origCaretX, curX, m_activeOp.stepsDispatched);
            const int budget = m_activeOp.maxTotalSteps - m_activeOp.stepsDispatched;
            if (toSend > budget) toSend = budget;
            if (toSend <= 0) {
                return finishOp(false);
            }
            m_activeOp.lastCaretX      = curX;
            m_activeOp.stepsDispatched += toSend;
            m_activeOp.lastProgressMs  = nowMs;
            out.keyToPost   = ConhostEditKey::Right;
            out.countToPost = toSend;
            return out;
        }

        if (m_activeOp.key == ConhostEditKey::Delete) {
            const ConhostRowLayout* row = FindRowByTop(*dc, m_activeOp.rowTop);
            if (!row) {
                // Entire row's emoji clusters were deleted!
                return finishOp(false);
            }
            const int clusterW = cBuf.LogicalWidth();
            const int newRight = row->NonSpaceLogicalRight();
            const int shrank   = m_activeOp.origRowRight - newRight;

            if (shrank >= clusterW) {
                return finishOp(false);
            }
            if (newRight < m_activeOp.lastRowRight && shrank > 0) {
                int toSend = ComputeRemainingRightSteps(
                    cBuf, cBuf.logicalStart, cBuf.logicalStart + shrank, m_activeOp.stepsDispatched);
                const int budget = m_activeOp.maxTotalSteps - m_activeOp.stepsDispatched;
                if (toSend > budget) toSend = budget;
                if (toSend <= 0) {
                    return finishOp(false);
                }
                m_activeOp.lastRowRight    = newRight;
                m_activeOp.origPaintSerial = row->paintSerial;
                m_activeOp.stepsDispatched += toSend;
                m_activeOp.lastProgressMs  = nowMs;
                out.keyToPost   = ConhostEditKey::Delete;
                out.countToPost = toSend;
                return out;
            }

            // Wrapped-line fallback: full row stays at right margin while trailing text pulls up from next row.
            // Check if the character at logicalStart became an orphaned emoji suffix (ZWJ, VS16, Keycap, FFFD, lone low surrogate).
            if (row->paintSerial > m_activeOp.origPaintSerial) {
                const wchar_t chNow = row->CellCharAtX(cBuf.logicalStart);
                const bool isOrphanSuffix =
                    chNow == 0x200Du || chNow == 0xFE0Fu || chNow == 0x20E3u || chNow == 0xFFFDu ||
                    (chNow >= 0xDC00u && chNow <= 0xDFFFu);
                const int budget = m_activeOp.maxTotalSteps - m_activeOp.stepsDispatched;
                if (isOrphanSuffix && budget > 0) {
                    m_activeOp.origPaintSerial = row->paintSerial;
                    ++m_activeOp.stepsDispatched;
                    m_activeOp.lastProgressMs  = nowMs;
                    out.keyToPost   = ConhostEditKey::Delete;
                    out.countToPost = 1;
                    return out;
                }
            }

            if ((nowMs - m_activeOp.lastProgressMs) >= 90u) {
                return finishOp(false);
            }
            return out;
        }

        return out;
    }

    uintptr_t ActiveClusterOpHwnd() const noexcept {
        return m_activeOp.active ? m_activeOp.hwndKey : 0u;
    }

private:
    struct NativeSelRow {
        int  rowTop = 0;
        int  left   = 0;
        int  right  = 0;
        bool paintedInFrame      = false;
        bool rowRepaintedInFrame = false;
    };

    struct SnapClusterRow {
        int rowTop = 0;
        int rowH   = 0;
        int cellW  = 0;
        std::vector<ConhostEmojiCluster> rawClusters;
        std::vector<ConhostEmojiCluster> cursorClusters;
    };

    struct DcEntry {
        uintptr_t dcKey = 0u;
        int       lastCellW = 0;
        int       lastRowH  = 0;
        bool      hasCaret  = false;
        int       caretLogicalX = 0;
        int       caretTop      = 0;
        int       caretBottom   = 0;
        bool      caretUpdatedInFrame     = false;
        bool      nativeSelUpdatedInFrame = false;
        bool      shellDoublesAmbigBmp    = false;
        bool      shellAmbigCalibrated    = false;
        std::vector<ConhostRowLayout> rows;
        std::vector<NativeSelRow>     nativeSelRows;
    };

    struct ActiveClusterOp {
        bool                active              = false;
        uintptr_t           hwndKey             = 0u;
        uintptr_t           dcKey               = 0u;
        ConhostEditKey      key                 = ConhostEditKey::None;
        bool                targetClusterLocked = false;
        bool                isNativeSelMode     = false;
        bool                selTrackLeftEdge    = true;
        bool                selMovingLeft       = true;
        int                 selOtherEdgeOrigX   = 0;
        int                 rowTop              = 0;
        int                 rowH                = 0;
        int                 cellW               = 0;
        ConhostEmojiCluster cluster{};       // Buffer-space cluster (used by Delete, native sel & row protection)
        ConhostEmojiCluster cursorCluster{}; // Cursor-space cluster (projected if shellDoublesAmbigBmp)
        int                 origCaretX          = 0;
        int                 origCaretTop        = -1;
        int                 origCaretBottom     = -1;
        int                 lastCaretX          = 0;
        int                 origRowRight        = 0;
        int                 lastRowRight        = 0;
        uint64_t            origPaintSerial     = 0;
        wchar_t             origStartChar       = 0;
        int                 stepsDispatched     = 0;
        int                 maxTotalSteps       = 0;
        uint64_t            startMs             = 0;
        uint64_t            lastProgressMs      = 0;
        bool                needsRowRefresh     = false;
        bool                origHadNativeSel    = false;
        std::vector<NativeSelRow>   origSelRows;
        std::vector<SnapClusterRow> snapRows;
    };

    struct MouseDragState {
        bool                active             = false;
        bool                hasAnchor          = false;
        uintptr_t           hwndKey            = 0u;
        uintptr_t           dcKey              = 0u;
        int                 anchorY            = 0;
        int                 anchorRowTop       = 0;
        int                 anchorRowBottom    = 0;
        int                 anchorCellW        = 8;
        int                 anchorLogicalX     = 0;
        int                 lastMappedX        = 0;
        bool                anchorHasCluster   = false;
        bool                anchorAtClusterEnd = false;
        ConhostEmojiCluster anchorCluster{};
    };

    static void RecordNativeSelRow(DcEntry& dc, int rowTop, int left, int right) {
        for (auto& sr : dc.nativeSelRows) {
            if (sr.rowTop == rowTop) {
                sr.left = left;
                sr.right = right;
                sr.paintedInFrame = true;
                return;
            }
        }
        if (dc.nativeSelRows.size() >= kMaxRowsPerDc) {
            dc.nativeSelRows.erase(dc.nativeSelRows.begin());
        }
        dc.nativeSelRows.push_back(NativeSelRow{ rowTop, left, right, true, false });
    }

    static void MarkNativeSelRowRepainted(DcEntry& dc, int rowTop) noexcept {
        for (auto& sr : dc.nativeSelRows) {
            if (sr.rowTop == rowTop) {
                sr.rowRepaintedInFrame = true;
                return;
            }
        }
    }

    static const ConhostRowLayout* FindRowContainingY(const DcEntry& dc, int y) noexcept {
        for (const auto& r : dc.rows) {
            const int rTop = r.rowTop;
            const int rBot = rTop + std::max(r.rowH, 1);
            if (y >= rTop && y < rBot) {
                return &r;
            }
        }
        return nullptr;
    }

    // Self-calibrating PSReadLine 5.1 (CP949) EA=A cursor width detector:
    // When non-space text grows on a row containing 1-cell EA=A BMP emoji codepoints (e.g. U+FE0F, U+2764),
    // PSReadLine 5.1 places the cursor exactly `totalAmbig * cellW` pixels past NonSpaceLogicalRight(),
    // whereas cmd.exe and pwsh 7 place it right at NonSpaceLogicalRight().
    static void CalibrateAmbigBmpDoublingLocked(
        DcEntry& dc, ConhostRowLayout& row, int caretLogicalX) noexcept
    {
        if (row.cellW <= 0) return;
        const int nonSpaceRight = row.NonSpaceLogicalRight();
        const int totalAmbig = row.TotalAmbigBmpCount();
        if (row.nonSpaceGrewInFrame) {
            row.nonSpaceGrewInFrame = false;
            row.prevFrameNonSpaceRight = nonSpaceRight;
            if (totalAmbig <= 0 || nonSpaceRight <= 0) return;
            const int diff = caretLogicalX - nonSpaceRight;
            const int expectedDrift = totalAmbig * row.cellW;
            if (diff == expectedDrift) {
                dc.shellDoublesAmbigBmp = true;
                dc.shellAmbigCalibrated = true;
            } else if (diff == 0) {
                dc.shellDoublesAmbigBmp = false;
                dc.shellAmbigCalibrated = true;
            }
        } else if (!dc.shellAmbigCalibrated && !dc.shellDoublesAmbigBmp && totalAmbig > 0 && nonSpaceRight > 0 &&
                   caretLogicalX == nonSpaceRight + totalAmbig * row.cellW) {
            dc.shellDoublesAmbigBmp = true;
            dc.shellAmbigCalibrated = true;
        }
    }

    std::vector<DcEntry> m_dcs;
    uintptr_t            m_lastActiveDc = 0u;
    ActiveClusterOp      m_activeOp{};
    MouseDragState       m_mouseDrag{};

    static int ComputeRemainingLeftSteps(
        const ConhostEmojiCluster& c, int origX, int curX, int stepsDispatched) noexcept
    {
        const int totalW = c.LogicalWidth();
        const int relCur = curX - c.logicalStart;
        if (relCur <= 0 || totalW <= 0 || c.cpBoundCount == 0u) return 0;

        const size_t n = c.cpBoundCount;
        // 1. Strictly inside a multi-cell surrogate codepoint => 100% UTF-16 mode (pwsh PSReadLine)!
        for (size_t i = 0; i < n; ++i) {
            const int cpStart = (i == 0u) ? 0 : static_cast<int>(c.cpEndRelX[i - 1u]);
            const int cpEnd   = static_cast<int>(c.cpEndRelX[i]);
            if (cpStart < relCur && relCur < cpEnd) {
                const int prevUtf16 = (i == 0u) ? 0 : static_cast<int>(c.cpUtf16Cum[i - 1u]);
                const int cpUtf16   = static_cast<int>(c.cpUtf16Cum[i]) - prevUtf16;
                const int remInCp   = (cpUtf16 > 1) ? 1 : 0;
                return prevUtf16 + remInCp;
            }
        }

        // 2. Landed on a codepoint boundary: count all codepoints ending at or before relCur
        int remCp    = 0;
        int remUtf16 = 0;
        for (size_t i = 0; i < n; ++i) {
            if (static_cast<int>(c.cpEndRelX[i]) <= relCur) {
                remCp    = static_cast<int>(i + 1u);
                remUtf16 = static_cast<int>(c.cpUtf16Cum[i]);
            }
        }
        if (remCp <= 0) return 0;

        int origCp    = static_cast<int>(c.codepoints);
        int origUtf16 = static_cast<int>(c.utf16Units);
        const int relOrig = origX - c.logicalStart;
        if (relOrig < totalW) {
            origCp = 0;
            origUtf16 = 0;
            for (size_t i = 0; i < n; ++i) {
                const int cpStart = (i == 0u) ? 0 : static_cast<int>(c.cpEndRelX[i - 1u]);
                const int cpEnd   = static_cast<int>(c.cpEndRelX[i]);
                if (cpEnd <= relOrig) {
                    origCp    = static_cast<int>(i + 1u);
                    origUtf16 = static_cast<int>(c.cpUtf16Cum[i]);
                } else if (cpStart < relOrig && relOrig < cpEnd) {
                    origCp    = static_cast<int>(i + 1u);
                    origUtf16 = ((i == 0u) ? 0 : static_cast<int>(c.cpUtf16Cum[i - 1u])) + 1;
                    break;
                }
            }
        }

        const int crossedCp    = std::max(0, origCp - remCp);
        const int crossedUtf16 = std::max(0, origUtf16 - remUtf16);
        if (crossedUtf16 > crossedCp && stepsDispatched >= crossedUtf16) {
            return remUtf16; // Confirmed UTF-16 stepping mode
        }
        return remCp; // Confirmed Codepoint mode, or guaranteed-safe minimum for ambiguous BMP tail
    }

    static int ComputeRemainingRightSteps(
        const ConhostEmojiCluster& c, int origX, int curX, int stepsDispatched) noexcept
    {
        const int totalW = c.LogicalWidth();
        const int relCur = curX - c.logicalStart;
        if (relCur >= totalW || totalW <= 0 || c.cpBoundCount == 0u) return 0;

        const size_t n = c.cpBoundCount;
        // 1. Strictly inside a multi-cell surrogate codepoint => 100% UTF-16 mode (pwsh PSReadLine)!
        for (size_t i = 0; i < n; ++i) {
            const int cpStart = (i == 0u) ? 0 : static_cast<int>(c.cpEndRelX[i - 1u]);
            const int cpEnd   = static_cast<int>(c.cpEndRelX[i]);
            if (cpStart < relCur && relCur < cpEnd) {
                const int prevUtf16 = (i == 0u) ? 0 : static_cast<int>(c.cpUtf16Cum[i - 1u]);
                return std::max(0, static_cast<int>(c.utf16Units) - (prevUtf16 + 1));
            }
        }

        int origCp    = 0;
        int origUtf16 = 0;
        const int relOrig = origX - c.logicalStart;
        if (relOrig > 0) {
            for (size_t i = 0; i < n; ++i) {
                const int cpStart = (i == 0u) ? 0 : static_cast<int>(c.cpEndRelX[i - 1u]);
                const int cpEnd   = static_cast<int>(c.cpEndRelX[i]);
                if (cpEnd <= relOrig) {
                    origCp    = static_cast<int>(i + 1u);
                    origUtf16 = static_cast<int>(c.cpUtf16Cum[i]);
                } else if (cpStart < relOrig && relOrig < cpEnd) {
                    origCp    = static_cast<int>(i);
                    origUtf16 = ((i == 0u) ? 0 : static_cast<int>(c.cpUtf16Cum[i - 1u])) + 1;
                    break;
                }
            }
        }

        // 2. On a codepoint boundary: advance past codepoints whose end <= relCur,
        //    capping zero-width ties at origCp + stepsDispatched so we don't skip an uncrossed 0-width ZWJ.
        int curCp    = 0;
        int curUtf16 = 0;
        for (size_t i = 0; i < n; ++i) {
            const int cpEnd = static_cast<int>(c.cpEndRelX[i]);
            if (cpEnd < relCur) {
                curCp    = static_cast<int>(i + 1u);
                curUtf16 = static_cast<int>(c.cpUtf16Cum[i]);
            } else if (cpEnd == relCur) {
                if (curCp < origCp + stepsDispatched) {
                    curCp    = static_cast<int>(i + 1u);
                    curUtf16 = static_cast<int>(c.cpUtf16Cum[i]);
                }
            } else {
                break;
            }
        }

        const int remCp        = std::max(0, static_cast<int>(c.codepoints) - curCp);
        const int remUtf16     = std::max(0, static_cast<int>(c.utf16Units) - curUtf16);
        const int crossedCp    = std::max(0, curCp - origCp);
        const int crossedUtf16 = std::max(0, curUtf16 - origUtf16);
        if (crossedUtf16 > crossedCp && stepsDispatched >= crossedUtf16) {
            return remUtf16; // Confirmed UTF-16 stepping mode
        }
        return remCp; // Confirmed Codepoint mode, or guaranteed-safe minimum for ambiguous BMP head
    }

    DcEntry* FindDc(uintptr_t dcKey) noexcept {
        for (auto& d : m_dcs) {
            if (d.dcKey == dcKey) return &d;
        }
        return nullptr;
    }

    const DcEntry* FindDc(uintptr_t dcKey) const noexcept {
        for (const auto& d : m_dcs) {
            if (d.dcKey == dcKey) return &d;
        }
        return nullptr;
    }

    DcEntry& GetOrCreateDc(uintptr_t dcKey) {
        if (auto* d = FindDc(dcKey)) return *d;
        if (m_dcs.size() >= kMaxTrackedDcs) {
            m_dcs.erase(m_dcs.begin());
        }
        m_dcs.push_back(DcEntry{ dcKey });
        return m_dcs.back();
    }

    void PruneEmptyDc(uintptr_t dcKey) {
        if (m_activeOp.active && m_activeOp.dcKey == dcKey) {
            return;
        }
        // Keep a DC entry alive while it holds a tracked caret position!
        // conhost.exe clears a row with FillRect(0, rowY, width, rowY+rowH) BEFORE redrawing it
        // with ScriptStringOut on every blink-off frame; pruning the DcEntry on that transient
        // empty-row state would wipe dc->hasCaret / caretLogicalX until the next blink-on tick.
        // DeleteDC (ClearDc) and ClearAll still release DcEntry cleanly, and HasAnyEmojiClusters()
        // checks row contents so idle overhead remains zero.
        for (auto it = m_dcs.begin(); it != m_dcs.end(); ++it) {
            if (it->dcKey == dcKey && it->rows.empty() && !it->hasCaret) {
                m_dcs.erase(it);
                if (m_lastActiveDc == dcKey) {
                    m_lastActiveDc = m_dcs.empty() ? 0u : m_dcs.back().dcKey;
                }
                break;
            }
        }
    }

    void PruneEmptyRowsAndDc(uintptr_t dcKey) {
        if (dcKey == 0u) return;
        DcEntry* dc = FindDc(dcKey);
        if (!dc) return;
        dc->rows.erase(
            std::remove_if(dc->rows.begin(), dc->rows.end(),
                [](const ConhostRowLayout& r) { return r.spans.empty() && r.clusters.empty(); }),
            dc->rows.end());
        PruneEmptyDc(dcKey);
    }

    static ConhostRowLayout* FindRowByTop(DcEntry& dc, int rowTop) noexcept {
        for (auto& r : dc.rows) {
            if (r.rowTop == rowTop) return &r;
        }
        return nullptr;
    }

    static const ConhostRowLayout* FindRowByTop(const DcEntry& dc, int rowTop) noexcept {
        for (const auto& r : dc.rows) {
            if (r.rowTop == rowTop) return &r;
        }
        return nullptr;
    }

    static void EraseRowByTop(DcEntry& dc, int rowTop) {
        dc.rows.erase(
            std::remove_if(dc.rows.begin(), dc.rows.end(),
                [rowTop](const ConhostRowLayout& r) { return r.rowTop == rowTop; }),
            dc.rows.end());
    }

    static ConhostRowLayout* FindRowContainingSpan(DcEntry& dc, int top, int bottom) noexcept {
        for (auto& r : dc.rows) {
            const int rTop = r.rowTop;
            const int rBot = rTop + std::max(r.rowH, 1);
            if (top >= rTop && bottom <= rBot) {
                return &r;
            }
        }
        return nullptr;
    }

    static const ConhostRowLayout* FindRowContainingSpan(const DcEntry& dc, int top, int bottom) noexcept {
        for (const auto& r : dc.rows) {
            const int rTop = r.rowTop;
            const int rBot = rTop + std::max(r.rowH, 1);
            if (top >= rTop && bottom <= rBot) {
                return &r;
            }
        }
        return nullptr;
    }
};

} // namespace saeot::hook
