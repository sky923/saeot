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
    None   = 0,
    Left   = 1,
    Right  = 2,
    Back   = 3,
    Delete = 4,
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
    }

    bool HasAnyCompactedRows() const noexcept {
        for (const auto& dc : m_dcs) {
            for (const auto& r : dc.rows) {
                if (!r.spans.empty()) return true;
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
        static const std::vector<ConhostCompactSpan> kEmpty;
        return OnTextRun(dcKey, rowTop, cellW, cellH, runLogicalLeft, runLogicalRight,
                         kEmpty, localClusters, runText, runTextLen, runDx, bkColor);
    }

    // Transforms an InvertRect / PatBlt(DSTINVERT) rectangle (used for cursor & selection).
    // Also tracks the live logical cursor position (even on non-compacted or untracked rows!).
    // Never invalidates row spans.
    ConhostRectTransformResult TransformInvertRect(
        uintptr_t dcKey, int left, int top, int right, int bottom) noexcept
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

        if (!row || row->spans.empty()) return res;

        const int newLeft = row->MapLogicalX(left);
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

                if (!singleRow->spans.empty()) {
                    const int newLeft  = singleRow->MapLogicalX(left);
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
            if (rBot > y && rTop < blitBot && !r.spans.empty()) {
                const int mapped = r.MapLogicalX(x);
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
            if (y >= rTop && y < rBot && !r.spans.empty()) {
                return r.MapLogicalX(x);
            }
        }
        return x;
    }

    // =========================================================================
    // Closed-Loop Atomic Compound-Emoji Caret & Deletion State Machine
    // =========================================================================

    // Called from DispatchMessageW on unmodified user WM_KEYDOWN (NOT our own synthetic keys).
    // Returns true if an atomic cluster operation was started/updated for this keystroke.
    bool OnUserKeyDown(uintptr_t hwndKey, ConhostEditKey key, uint64_t nowMs) noexcept {
        if (key == ConhostEditKey::None) {
            CancelActiveClusterOp();
            return false;
        }
        if (m_dcs.empty()) {
            CancelActiveClusterOp();
            return false;
        }
        DcEntry* dc = m_lastActiveDc ? FindDc(m_lastActiveDc) : &m_dcs.back();
        if (!dc || !dc->hasCaret) {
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
        m_activeOp.active          = true;
        m_activeOp.hwndKey         = hwndKey;
        m_activeOp.dcKey           = dc->dcKey;
        m_activeOp.key             = key;
        m_activeOp.rowTop          = row->rowTop;
        m_activeOp.rowH            = row->rowH;
        m_activeOp.cellW           = row->cellW;
        m_activeOp.cluster         = *hitRaw;
        m_activeOp.cursorCluster   = hitCursor;
        m_activeOp.origCaretX      = cx;
        m_activeOp.lastCaretX      = cx;
        m_activeOp.origRowRight    = row->NonSpaceLogicalRight();
        m_activeOp.lastRowRight    = m_activeOp.origRowRight;
        m_activeOp.origPaintSerial = row->paintSerial;
        m_activeOp.origStartChar   = row->CellCharAtX(hitRaw->logicalStart);
        m_activeOp.stepsDispatched = 1;
        m_activeOp.maxTotalSteps   = static_cast<int>(hitRaw->utf16Units);
        m_activeOp.startMs         = nowMs;
        m_activeOp.lastProgressMs  = nowMs;
        dc->caretUpdatedInFrame    = false;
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
        dc->caretUpdatedInFrame = false;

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
    struct DcEntry {
        uintptr_t dcKey = 0u;
        int       lastCellW = 0;
        int       lastRowH  = 0;
        bool      hasCaret  = false;
        int       caretLogicalX = 0;
        int       caretTop      = 0;
        int       caretBottom   = 0;
        bool      caretUpdatedInFrame  = false;
        bool      shellDoublesAmbigBmp = false;
        std::vector<ConhostRowLayout> rows;
    };

    struct ActiveClusterOp {
        bool                active          = false;
        uintptr_t           hwndKey         = 0u;
        uintptr_t           dcKey           = 0u;
        ConhostEditKey      key             = ConhostEditKey::None;
        int                 rowTop          = 0;
        int                 rowH            = 0;
        int                 cellW           = 0;
        ConhostEmojiCluster cluster{};       // Buffer-space cluster (used by Delete & row protection)
        ConhostEmojiCluster cursorCluster{}; // Cursor-space cluster (projected if shellDoublesAmbigBmp)
        int                 origCaretX      = 0;
        int                 lastCaretX      = 0;
        int                 origRowRight    = 0;
        int                 lastRowRight    = 0;
        uint64_t            origPaintSerial = 0;
        wchar_t             origStartChar   = 0;
        int                 stepsDispatched = 0;
        int                 maxTotalSteps   = 0;
        uint64_t            startMs         = 0;
        uint64_t            lastProgressMs  = 0;
        bool                needsRowRefresh = false;
    };

    // Self-calibrating PSReadLine 5.1 (CP949) EA=A cursor width detector:
    // When non-space text grows on a row containing 1-cell EA=A BMP emoji codepoints (e.g. U+FE0F, U+2764),
    // PSReadLine 5.1 places the cursor exactly `totalAmbig * cellW` pixels past NonSpaceLogicalRight(),
    // whereas cmd.exe and pwsh 7 place it right at NonSpaceLogicalRight().
    static void CalibrateAmbigBmpDoublingLocked(
        DcEntry& dc, ConhostRowLayout& row, int caretLogicalX) noexcept
    {
        if (!row.nonSpaceGrewInFrame || row.cellW <= 0) return;
        row.nonSpaceGrewInFrame = false;
        const int nonSpaceRight = row.NonSpaceLogicalRight();
        row.prevFrameNonSpaceRight = nonSpaceRight;
        const int totalAmbig = row.TotalAmbigBmpCount();
        if (totalAmbig <= 0 || nonSpaceRight <= 0) return;
        const int diff = caretLogicalX - nonSpaceRight;
        const int expectedDrift = totalAmbig * row.cellW;
        if (diff == expectedDrift) {
            dc.shellDoublesAmbigBmp = true;
        } else if (diff == 0) {
            dc.shellDoublesAmbigBmp = false;
        }
    }

    std::vector<DcEntry> m_dcs;
    uintptr_t            m_lastActiveDc = 0u;
    ActiveClusterOp      m_activeOp{};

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
