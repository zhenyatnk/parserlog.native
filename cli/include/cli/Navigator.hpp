#pragma once

#include <cli/SearchController.hpp>

#include <cstdint>

namespace parserlog {
namespace native {
namespace cli {

class Navigator
{
public:
    void setResult(SearchState state, std::uint64_t count);
    void clear();

    bool hasSelection() const;
    std::uint64_t selection() const { return m_Selection; }
    std::uint64_t count() const { return m_Count; }

    void moveUp();
    void moveDown();
    void pageUp(std::int64_t pageSize);
    void pageDown(std::int64_t pageSize);
    void home();
    void end();
    void next();
    void previous();

    void setViewportRows(std::uint64_t rows);
    std::uint64_t viewportRows() const { return m_ViewportRows; }
    void ensureVisible();
    std::uint64_t scrollOffset() const { return m_ScrollOffset; }

private:
    bool selectable() const;
    void setSelection(std::uint64_t selection);
    void clampScroll();

    SearchState m_State = SearchState::None;
    std::uint64_t m_Count = 0;
    std::uint64_t m_Selection = 0;
    std::uint64_t m_ScrollOffset = 0;
    std::uint64_t m_ViewportRows = 0;
};

} // namespace cli
} // namespace native
} // namespace parserlog
