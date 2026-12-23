#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

namespace saeot::hook {

// Represents one compacted multi-codepoint emoji cluster on a conhost.exe row.
// Coordinates are horizontal pixels on the console backbuffer (relative to row left = 0).
struct ConhostCompactSpan {
    int logicalStart = 0; // Inclusive logical X in conhost's uncompacted cell grid
    int logicalEnd   = 0; // Exclusive logical X (> logicalStart)
    int visualWidth  = 0; // Compacted visual width in pixels (<= logicalEnd - logicalStart)

    int SavedDx() const noexcept {
        const int logicalW = logicalEnd - logicalStart;
        return (logicalW > visualWidth) ? (logicalW - visualWidth) : 0;
    }
};

struct ConhostRowLayout {
    int rowTop = 0;
    int rowH   = 0;
    int cellW  = 0;
    std::vector<ConhostCompactSpan> spans; // Sorted, non-overlapping by logicalStart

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
};

struct ConhostRectTransformResult {
    bool modified = false;
    int  left     = 0;
    int  top      = 0;
    int  right    = 0;
    int  bottom   = 0;
};

// Pure deterministic per-DC / per-row logical-to-visual X tracker for conhost.exe / OpenConsole.exe.
// Synchronizes caret drawing (InvertRect / PatBlt / FillRect / ExtTextOutW), multi-color runs,
// selection highlighting, IME caret positioning (SetCaretPos), vertical scrolling, and dirty-rect
// BitBlt writebacks with ScriptStringAnalyse multi-codepoint emoji piDx compaction!
class ConhostLayoutTracker {
public:
    static constexpr size_t kMaxTrackedDcs  = 8u;
    static constexpr size_t kMaxRowsPerDc   = 256u;

    void ClearAll() {
        m_dcs.clear();
        m_lastActiveDc = 0u;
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
    }

    bool HasAnyCompactedRows() const noexcept {
        for (const auto& dc : m_dcs) {
            if (!dc.rows.empty()) return true;
        }
        return false;
    }

    // Records a painted text run on (dcKey, rowTop) covering logical [runLogicalLeft, runLogicalRight).
    // `localCompactSpans` are relative to `runLogicalLeft` (0-based within the run).
    // Returns the horizontal shift (pixels to subtract from runLogicalLeft) caused by earlier
    // compacted clusters strictly to the left of `runLogicalLeft` on the same row.
    int OnTextRun(
        uintptr_t dcKey,
        int rowTop,
        int cellW,
        int cellH,
        int runLogicalLeft,
        int runLogicalRight,
        const std::vector<ConhostCompactSpan>& localCompactSpans)
    {
        if (dcKey == 0u || runLogicalRight <= runLogicalLeft) return 0;

        DcEntry* dc = FindDc(dcKey);
        if (!dc) {
            if (localCompactSpans.empty()) {
                return 0;
            }
            dc = &GetOrCreateDc(dcKey);
        }
        m_lastActiveDc = dcKey;

        ConhostRowLayout* row = FindRowByTop(*dc, rowTop);
        const int shiftBefore = row ? row->ShiftBefore(runLogicalLeft) : 0;

        if (!row) {
            if (localCompactSpans.empty()) {
                return 0;
            }
            if (dc->rows.size() >= kMaxRowsPerDc) {
                dc->rows.erase(dc->rows.begin());
            }
            ConhostRowLayout nr{};
            nr.rowTop = rowTop;
            nr.rowH   = (cellH > 0) ? cellH : 16;
            nr.cellW  = (cellW > 0) ? cellW : 8;
            dc->rows.push_back(std::move(nr));
            row = &dc->rows.back();
        } else {
            if (cellH > 0) row->rowH  = cellH;
            if (cellW > 0) row->cellW = cellW;
            // Remove any prior spans overwritten by [runLogicalLeft, runLogicalRight)
            row->spans.erase(
                std::remove_if(row->spans.begin(), row->spans.end(),
                    [&](const ConhostCompactSpan& sp) {
                        return sp.logicalEnd > runLogicalLeft && sp.logicalStart < runLogicalRight;
                    }),
                row->spans.end());
        }

        for (const auto& loc : localCompactSpans) {
            if (loc.SavedDx() <= 0) continue;
            ConhostCompactSpan absSp{};
            absSp.logicalStart = runLogicalLeft + loc.logicalStart;
            absSp.logicalEnd   = runLogicalLeft + loc.logicalEnd;
            absSp.visualWidth  = loc.visualWidth;
            row->spans.push_back(absSp);
        }

        if (row->spans.empty()) {
            EraseRowByTop(*dc, rowTop);
            PruneEmptyDc(dcKey);
        } else {
            std::sort(row->spans.begin(), row->spans.end(),
                [](const ConhostCompactSpan& a, const ConhostCompactSpan& b) {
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
        int runLogicalRight)
    {
        static const std::vector<ConhostCompactSpan> kEmpty;
        return OnTextRun(dcKey, rowTop, 0, 0, runLogicalLeft, runLogicalRight, kEmpty);
    }

    // Transforms an InvertRect / PatBlt(DSTINVERT) rectangle (used for cursor & selection).
    // Never invalidates row spans.
    ConhostRectTransformResult TransformInvertRect(
        uintptr_t dcKey, int left, int top, int right, int bottom) const noexcept
    {
        ConhostRectTransformResult res{ false, left, top, right, bottom };
        if (dcKey == 0u || right <= left || bottom <= top) return res;
        const DcEntry* dc = FindDc(dcKey);
        if (!dc) return res;

        const ConhostRowLayout* row = FindRowContainingSpan(*dc, top, bottom);
        if (!row || row->spans.empty()) return res;

        const int w = right - left;
        const int narrowThreshold = std::max(row->cellW * 2 + 2, 16);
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
    // Handles:
    //   1. Single-row narrow cursor (w <= 2*cellW): shifts X preserving width, never invalidates spans.
    //   2. Single-row wide background clear: extends left to MapLogicalX(left), keeps right, erases
    //      spans overwritten inside [left, right).
    //   3. Multi-row clear (e.g. cls / viewport wipe): erases overlapping spans across all covered rows.
    ConhostRectTransformResult TransformOpaqueFillRect(
        uintptr_t dcKey, int left, int top, int right, int bottom)
    {
        ConhostRectTransformResult res{ false, left, top, right, bottom };
        if (dcKey == 0u || right <= left || bottom <= top) return res;
        DcEntry* dc = FindDc(dcKey);
        if (!dc) return res;

        // Check if this rect sits cleanly within a single tracked compacted row
        ConhostRowLayout* singleRow = FindRowContainingSpan(*dc, top, bottom);
        if (singleRow) {
            const int w = right - left;
            const int narrowThreshold = std::max(singleRow->cellW * 2 + 2, 16);
            if (w <= narrowThreshold) {
                // Solid-color / filled-box / bar cursor or 1-2 cell paint -> shift preserving width!
                const int newLeft  = singleRow->MapLogicalX(left);
                const int newRight = newLeft + w;
                if (newLeft != left || newRight != right) {
                    res.modified = true;
                    res.left     = newLeft;
                    res.right    = newRight;
                }
                return res;
            }

            // Wide single-row clear (e.g. clearing remainder of line or full row)
            const int newLeft = singleRow->MapLogicalX(left);
            if (newLeft != left) {
                res.modified = true;
                res.left     = newLeft;
                res.right    = right; // Keep original right so vacated tail + trailing cells are cleared!
            }
            singleRow->spans.erase(
                std::remove_if(singleRow->spans.begin(), singleRow->spans.end(),
                    [&](const ConhostCompactSpan& sp) {
                        return sp.logicalStart >= left && sp.logicalStart < right;
                    }),
                singleRow->spans.end());
            if (singleRow->spans.empty()) {
                EraseRowByTop(*dc, singleRow->rowTop);
                PruneEmptyDc(dcKey);
            }
            return res;
        }

        // Multi-row or non-compacted-row background clear: invalidate any spans covered by [left,right) x [top,bottom)
        bool erasedAny = false;
        for (auto it = dc->rows.begin(); it != dc->rows.end(); ) {
            const int rTop = it->rowTop;
            const int rBot = rTop + std::max(it->rowH, 1);
            if (rBot > top && rTop < bottom) {
                it->spans.erase(
                    std::remove_if(it->spans.begin(), it->spans.end(),
                        [&](const ConhostCompactSpan& sp) {
                            return sp.logicalEnd > left && sp.logicalStart < right;
                        }),
                    it->spans.end());
                if (it->spans.empty()) {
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
                // Outside destination band (unaffected row)
                nextRows.push_back(std::move(r));
            }
            // Rows strictly inside destination band that weren't in source band were overwritten.
        }
        dc->rows = std::move(nextRows);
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

    // Maps logical caret coordinates for SetCaretPos(x, y) (IME candidate window alignment).
    int MapCaretX(int x, int y) const noexcept {
        if (x <= 0 || m_dcs.empty()) return x;
        const DcEntry* dc = m_lastActiveDc ? FindDc(m_lastActiveDc) : &m_dcs.back();
        if (!dc) dc = &m_dcs.back();
        for (const auto& r : dc->rows) {
            const int rTop = r.rowTop;
            const int rBot = rTop + std::max(r.rowH, 1);
            if (y >= rTop && y < rBot && !r.spans.empty()) {
                return r.MapLogicalX(x);
            }
        }
        return x;
    }

private:
    struct DcEntry {
        uintptr_t dcKey = 0u;
        std::vector<ConhostRowLayout> rows;
    };

    std::vector<DcEntry> m_dcs;
    uintptr_t            m_lastActiveDc = 0u;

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
        m_dcs.push_back(DcEntry{ dcKey, {} });
        return m_dcs.back();
    }

    void PruneEmptyDc(uintptr_t dcKey) {
        for (auto it = m_dcs.begin(); it != m_dcs.end(); ++it) {
            if (it->dcKey == dcKey && it->rows.empty()) {
                m_dcs.erase(it);
                if (m_lastActiveDc == dcKey) {
                    m_lastActiveDc = m_dcs.empty() ? 0u : m_dcs.back().dcKey;
                }
                break;
            }
        }
    }

    static ConhostRowLayout* FindRowByTop(DcEntry& dc, int rowTop) noexcept {
        for (auto& r : dc.rows) {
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
