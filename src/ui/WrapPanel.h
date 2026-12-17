#pragma once
#include "WrapPanel.g.h"

namespace winrt::SaeotWinUI::implementation {

struct WrapPanel : WrapPanelT<WrapPanel> {
    WrapPanel() = default;

    double HorizontalSpacing() const noexcept { return m_hSpacing; }
    void HorizontalSpacing(double value) {
        if (m_hSpacing != value) {
            m_hSpacing = value;
            InvalidateMeasure();
        }
    }

    double VerticalSpacing() const noexcept { return m_vSpacing; }
    void VerticalSpacing(double value) {
        if (m_vSpacing != value) {
            m_vSpacing = value;
            InvalidateMeasure();
        }
    }

    winrt::Windows::Foundation::Size MeasureOverride(winrt::Windows::Foundation::Size availableSize);
    winrt::Windows::Foundation::Size ArrangeOverride(winrt::Windows::Foundation::Size finalSize);

private:
    double m_hSpacing = 8.0;
    double m_vSpacing = 8.0;
};

} // namespace winrt::SaeotWinUI::implementation

namespace winrt::SaeotWinUI::factory_implementation {
struct WrapPanel : WrapPanelT<WrapPanel, implementation::WrapPanel> {};
}
