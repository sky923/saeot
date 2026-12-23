#include "pch.h"
#include "SplitHandle.h"
#if __has_include("SplitHandle.g.cpp")
#include "SplitHandle.g.cpp"
#endif

using namespace winrt::Microsoft::UI::Input;

namespace winrt::SaeotWinUI::implementation {

SplitHandle::SplitHandle() {
    UpdateCursor();
}

void SplitHandle::IsSideBySide(bool value) {
    if (m_isSideBySide != value) {
        m_isSideBySide = value;
        UpdateCursor();
    }
}

void SplitHandle::UpdateCursor() {
    try {
        ProtectedCursor(InputSystemCursor::Create(
            m_isSideBySide ? InputSystemCursorShape::SizeWestEast
                           : InputSystemCursorShape::SizeNorthSouth));
    } catch (...) {}
}

} // namespace winrt::SaeotWinUI::implementation
