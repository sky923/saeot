#pragma once
#include "SplitHandle.g.h"

namespace winrt::SaeotWinUI::implementation {

struct SplitHandle : SplitHandleT<SplitHandle> {
    SplitHandle();

    bool IsSideBySide() const noexcept { return m_isSideBySide; }
    void IsSideBySide(bool value);

private:
    void UpdateCursor();
    bool m_isSideBySide = false;
};

} // namespace winrt::SaeotWinUI::implementation

namespace winrt::SaeotWinUI::factory_implementation {
struct SplitHandle : SplitHandleT<SplitHandle, implementation::SplitHandle> {};
}
