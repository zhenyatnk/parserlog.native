#pragma once

#include <cli/ContextBuilder.hpp>
#include <cli/LineMap.hpp>

#include <cstddef>
#include <vector>

namespace parserlog {
namespace native {
namespace cli {

struct MarkedGroup
{
    LineView anchor;
    std::vector<ContextLine> lines;
};

class GroupMarks
{
public:
    bool isMarked(const LineView &anchor) const;
    // Toggles a mark for the given found line. Returns true when the group was added.
    bool toggle(const LineView &anchor, std::vector<ContextLine> snapshot);
    void clear();

    std::size_t count() const { return m_Groups.size(); }
    const std::vector<MarkedGroup> &groups() const { return m_Groups; }
    std::vector<MarkedGroup> groupsInFileOrder() const;

private:
    std::vector<MarkedGroup> m_Groups;
};

} // namespace cli
} // namespace native
} // namespace parserlog
