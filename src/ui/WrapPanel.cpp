#include "pch.h"
#include "WrapPanel.h"
#if __has_include("WrapPanel.g.cpp")
#include "WrapPanel.g.cpp"
#endif

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

using namespace winrt;
using namespace winrt::Windows::Foundation;
using namespace winrt::Microsoft::UI::Xaml;

namespace winrt::SaeotWinUI::implementation {

Size WrapPanel::MeasureOverride(Size availableSize) {
    const float hGap = static_cast<float>(std::max(0.0, m_hSpacing));
    const float vGap = static_cast<float>(std::max(0.0, m_vSpacing));
    const bool finiteW = std::isfinite(availableSize.Width) && availableSize.Width > 0.0f;
    const float maxW = finiteW ? availableSize.Width : std::numeric_limits<float>::infinity();
    const Size childConstraint{ maxW, std::numeric_limits<float>::infinity() };

    float curX = 0.0f;
    float curY = 0.0f;
    float rowH = 0.0f;
    float totalW = 0.0f;
    bool hasRow = false;

    for (UIElement const& child : Children()) {
        // CRITICAL (WinUI 3 layout invariant): Always Measure() every child—even when
        // Visibility::Collapsed! XAML's UIElement::Measure() immediately returns (0,0)
        // for collapsed elements while clearing their internal IsMeasureDirty flag.
        // Skipping Measure() leaves a child permanently MeasureDirty, causing future
        // Collapsed -> Visible transitions to short-circuit InvalidateMeasure() before
        // reaching WrapPanel (leaving newly revealed buttons like BtnUpgradeNow at 0x0).
        child.Measure(childConstraint);
        if (child.Visibility() == Visibility::Collapsed) continue;

        Size ds = child.DesiredSize();
        const float cw = finiteW ? std::min(ds.Width, maxW) : ds.Width;
        const float ch = ds.Height;

        if (curX > 0.0f && (curX + hGap + cw) > maxW + 0.5f) {
            totalW = std::max(totalW, curX);
            curY += rowH + vGap;
            curX = cw;
            rowH = ch;
        } else {
            if (curX > 0.0f) curX += hGap;
            curX += cw;
            rowH = std::max(rowH, ch);
        }
        hasRow = true;
    }

    if (!hasRow) {
        return Size{ 0.0f, 0.0f };
    }

    totalW = std::max(totalW, curX);
    const float totalH = curY + rowH;
    return Size{ finiteW ? std::min(totalW, maxW) : totalW, totalH };
}

Size WrapPanel::ArrangeOverride(Size finalSize) {
    const float hGap = static_cast<float>(std::max(0.0, m_hSpacing));
    const float vGap = static_cast<float>(std::max(0.0, m_vSpacing));
    const bool finiteW = std::isfinite(finalSize.Width) && finalSize.Width > 0.0f;
    const float maxW = finiteW ? finalSize.Width : std::numeric_limits<float>::infinity();

    struct PlacedItem {
        UIElement child;
        float x;
        float w;
    };

    std::vector<PlacedItem> rowItems;
    float curX = 0.0f;
    float curY = 0.0f;
    float rowH = 0.0f;

    auto flushRow = [&]() {
        for (auto const& it : rowItems) {
            it.child.Arrange(Rect{ it.x, curY, it.w, rowH });
        }
        rowItems.clear();
    };

    for (UIElement const& child : Children()) {
        if (child.Visibility() == Visibility::Collapsed) continue;

        Size ds = child.DesiredSize();
        const float cw = finiteW ? std::min(ds.Width, maxW) : ds.Width;
        const float ch = ds.Height;

        if (curX > 0.0f && (curX + hGap + cw) > maxW + 0.5f) {
            flushRow();
            curY += rowH + vGap;
            curX = 0.0f;
            rowH = 0.0f;
        }

        if (curX > 0.0f) curX += hGap;
        rowItems.push_back(PlacedItem{ child, curX, cw });
        curX += cw;
        rowH = std::max(rowH, ch);
    }

    if (!rowItems.empty()) {
        flushRow();
        curY += rowH;
    }

    return Size{ finalSize.Width, std::max(finalSize.Height, curY) };
}

} // namespace winrt::SaeotWinUI::implementation
