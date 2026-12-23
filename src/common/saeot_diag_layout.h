#pragma once

#include <algorithm>
#include <cmath>

namespace saeot {

// Layout invariants for Page 3 (Diagnostic & Error Log Viewer) resizable 2-pane split view.
inline constexpr double kDiagSplitterThickness        = 12.0;
inline constexpr double kDiagDefaultDetailRatio       = 0.44;
inline constexpr double kDiagMinDetailRatio           = 0.15;
inline constexpr double kDiagMaxDetailRatio           = 0.88;
inline constexpr double kDiagMinListExtentVertical    = 96.0;
inline constexpr double kDiagMinDetailExtentVertical  = 120.0;
inline constexpr double kDiagMinListExtentHorizontal  = 260.0;
inline constexpr double kDiagMinDetailExtentHorizontal = 260.0;
inline constexpr double kDiagSideBySideMinWidth       = 760.0;

struct DiagSplitLayout {
    bool   canSideBySide       = false;
    bool   effectiveSideBySide = false;
    bool   detailExpanded      = false;
    double listExtent          = 0.0;
    double splitterExtent      = 0.0;
    double detailExtent        = 0.0;
    double clampedRatio        = kDiagDefaultDetailRatio;
};

inline double NormalizeDiagDetailRatio(double raw) noexcept {
    if (!std::isfinite(raw)) {
        return kDiagDefaultDetailRatio;
    }
    return std::clamp(raw, kDiagMinDetailRatio, kDiagMaxDetailRatio);
}

inline DiagSplitLayout ComputeDiagSplitLayout(
    double containerWidth,
    double containerHeight,
    bool sideBySideRequested,
    bool detailExpanded,
    double desiredDetailRatio) noexcept
{
    DiagSplitLayout out{};
    const double safeW = (std::isfinite(containerWidth)  && containerWidth  > 0.0) ? containerWidth  : 0.0;
    const double safeH = (std::isfinite(containerHeight) && containerHeight > 0.0) ? containerHeight : 0.0;
    const double normRatio = NormalizeDiagDetailRatio(desiredDetailRatio);

    out.canSideBySide  = (safeW >= kDiagSideBySideMinWidth);
    out.detailExpanded = detailExpanded;
    out.clampedRatio   = normRatio;

    if (detailExpanded) {
        out.effectiveSideBySide = false;
        out.listExtent          = 0.0;
        out.splitterExtent      = 0.0;
        out.detailExtent        = safeH;
        return out;
    }

    out.effectiveSideBySide = sideBySideRequested && out.canSideBySide;
    const double totalExtent = out.effectiveSideBySide ? safeW : safeH;
    const double minList     = out.effectiveSideBySide ? kDiagMinListExtentHorizontal   : kDiagMinListExtentVertical;
    const double minDetail   = out.effectiveSideBySide ? kDiagMinDetailExtentHorizontal : kDiagMinDetailExtentVertical;

    if (totalExtent <= 0.0) {
        return out;
    }

    const double splitter = (totalExtent > kDiagSplitterThickness) ? kDiagSplitterThickness : 0.0;
    const double avail    = std::max(0.0, totalExtent - splitter);
    out.splitterExtent    = splitter;

    if (avail <= 0.0) {
        return out;
    }

    double detail = 0.0;
    if (avail < (minList + minDetail)) {
        // Extremely compact window: split proportionally without overflow.
        detail = std::floor(avail * normRatio + 0.5);
        detail = std::clamp(detail, 0.0, avail);
    } else {
        const double maxDetail = avail - minList;
        detail = std::clamp(avail * normRatio, minDetail, maxDetail);
        detail = std::floor(detail + 0.5);
        detail = std::clamp(detail, minDetail, maxDetail);
    }

    out.detailExtent = detail;
    out.listExtent   = std::max(0.0, avail - detail);
    out.clampedRatio = detail / avail;
    return out;
}

// Computes the updated detail ratio from a pointer drag gesture.
// Because the detail pane is always the second pane (bottom in stacked mode, right in side-by-side mode),
// dragging toward smaller coordinates (negative dragDelta: UP or LEFT) enlarges the detail pane.
inline double ComputeDiagRatioFromDrag(
    double startDetailExtent,
    double dragDelta,
    double containerExtent,
    bool sideBySide) noexcept
{
    if (!std::isfinite(startDetailExtent) || !std::isfinite(dragDelta) || !std::isfinite(containerExtent)) {
        return kDiagDefaultDetailRatio;
    }
    const double avail = containerExtent - kDiagSplitterThickness;
    if (avail <= 1.0) {
        return kDiagDefaultDetailRatio;
    }

    const double minList   = sideBySide ? kDiagMinListExtentHorizontal   : kDiagMinListExtentVertical;
    const double minDetail = sideBySide ? kDiagMinDetailExtentHorizontal : kDiagMinDetailExtentVertical;

    double newDetail = startDetailExtent - dragDelta;
    if (avail >= (minList + minDetail)) {
        newDetail = std::clamp(newDetail, minDetail, avail - minList);
    } else {
        newDetail = std::clamp(newDetail, avail * kDiagMinDetailRatio, avail * kDiagMaxDetailRatio);
    }
    return NormalizeDiagDetailRatio(newDetail / avail);
}

// Nudges the detail ratio by `deltaDetailPx` (positive grows the detail pane, negative shrinks it).
inline double NudgeDiagDetailRatio(
    double currentRatio,
    double deltaDetailPx,
    double containerExtent,
    bool sideBySide) noexcept
{
    if (!std::isfinite(containerExtent) || containerExtent <= (kDiagSplitterThickness + 1.0)) {
        return NormalizeDiagDetailRatio(currentRatio);
    }
    const DiagSplitLayout cur = ComputeDiagSplitLayout(
        sideBySide ? containerExtent : kDiagSideBySideMinWidth,
        sideBySide ? 600.0 : containerExtent,
        sideBySide,
        /*detailExpanded=*/false,
        currentRatio);
    return ComputeDiagRatioFromDrag(cur.detailExtent, -deltaDetailPx, containerExtent, sideBySide);
}

} // namespace saeot
