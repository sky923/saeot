#pragma once
#include "FontSuggestionItem.g.h"

namespace winrt::SaeotWinUI::implementation {

struct FontSuggestionItem : FontSuggestionItemT<FontSuggestionItem> {
    FontSuggestionItem(hstring const& name, hstring const& previewFontName)
        : m_name(name), m_previewFontName(previewFontName) {}

    hstring Name() const noexcept { return m_name; }
    hstring ToString() const noexcept { return m_name; }

    winrt::Microsoft::UI::Xaml::Media::FontFamily PreviewFont() {
        if (!m_cachedFont) {
            m_cachedFont = m_previewFontName.empty()
                ? winrt::Microsoft::UI::Xaml::Media::FontFamily::XamlAutoFontFamily()
                : winrt::Microsoft::UI::Xaml::Media::FontFamily(m_previewFontName);
        }
        return m_cachedFont;
    }

private:
    hstring m_name;
    hstring m_previewFontName;
    winrt::Microsoft::UI::Xaml::Media::FontFamily m_cachedFont{ nullptr };
};

} // namespace winrt::SaeotWinUI::implementation

namespace winrt::SaeotWinUI::factory_implementation {
struct FontSuggestionItem : FontSuggestionItemT<FontSuggestionItem, implementation::FontSuggestionItem> {};
}
