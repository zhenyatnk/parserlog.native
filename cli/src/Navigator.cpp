#include <cli/Navigator.hpp>

#include <algorithm>

namespace parserlog {
namespace native {
namespace cli {

bool Navigator::selectable() const
{
    return (m_State == SearchState::AllLines || m_State == SearchState::Matches) && m_Count > 0;
}

void Navigator::setResult(SearchState state, std::uint64_t count)
{
    m_State = state;
    m_Count = count;
    m_ScrollOffset = 0;
    m_Selection = 0;
}

void Navigator::clear()
{
    m_State = SearchState::None;
    m_Count = 0;
    m_Selection = 0;
    m_ScrollOffset = 0;
}

bool Navigator::hasSelection() const
{
    return selectable() && m_Selection < m_Count;
}

void Navigator::setSelection(std::uint64_t selection)
{
    if (!selectable())
        return;
    if (selection >= m_Count)
        selection = m_Count - 1;
    m_Selection = selection;
    clampScroll();
}

void Navigator::clampScroll()
{
    if (!hasSelection() || m_ViewportRows == 0)
    {
        m_ScrollOffset = 0;
        return;
    }
    const std::uint64_t maxScroll = m_Count > m_ViewportRows ? m_Count - m_ViewportRows : 0;
    const std::uint64_t leadingRows = m_ViewportRows / 2;
    const std::uint64_t desired = m_Selection > leadingRows ? m_Selection - leadingRows : 0;
    m_ScrollOffset = std::min(desired, maxScroll);
}

void Navigator::moveUp()
{
    if (!hasSelection())
        return;
    setSelection(m_Selection > 0 ? m_Selection - 1 : 0);
}

void Navigator::moveDown()
{
    if (!hasSelection())
        return;
    setSelection(m_Selection + 1 < m_Count ? m_Selection + 1 : m_Count - 1);
}

void Navigator::pageUp(std::int64_t pageSize)
{
    if (!hasSelection() || pageSize <= 0)
        return;
    const std::uint64_t step = static_cast<std::uint64_t>(pageSize);
    setSelection(m_Selection > step ? m_Selection - step : 0);
}

void Navigator::pageDown(std::int64_t pageSize)
{
    if (!hasSelection() || pageSize <= 0)
        return;
    const std::uint64_t step = static_cast<std::uint64_t>(pageSize);
    const std::uint64_t target = m_Selection + step < m_Selection ? m_Count - 1 : m_Selection + step;
    setSelection(target >= m_Count ? m_Count - 1 : target);
}

void Navigator::home()
{
    if (!hasSelection())
        return;
    setSelection(0);
}

void Navigator::end()
{
    if (!hasSelection())
        return;
    setSelection(m_Count - 1);
}

void Navigator::next()
{
    if (!hasSelection())
        return;
    setSelection((m_Selection + 1) % m_Count);
}

void Navigator::previous()
{
    if (!hasSelection())
        return;
    setSelection((m_Selection + m_Count - 1) % m_Count);
}

void Navigator::setViewportRows(std::uint64_t rows)
{
    m_ViewportRows = rows;
    clampScroll();
}

void Navigator::ensureVisible()
{
    clampScroll();
}

} // namespace cli
} // namespace native
} // namespace parserlog
