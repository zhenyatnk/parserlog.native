#include <cli/GroupMarks.hpp>

#include <algorithm>

namespace parserlog {
namespace native {
namespace cli {

namespace {

bool sameAnchor(const LineView &a, const LineView &b)
{
    return a.offset == b.offset && a.lineNumber == b.lineNumber;
}

} // namespace

bool GroupMarks::isMarked(const LineView &anchor) const
{
    for (const auto &group : m_Groups)
    {
        if (sameAnchor(group.anchor, anchor))
            return true;
    }
    return false;
}

bool GroupMarks::toggle(const LineView &anchor, std::vector<ContextLine> snapshot)
{
    for (auto it = m_Groups.begin(); it != m_Groups.end(); ++it)
    {
        if (sameAnchor(it->anchor, anchor))
        {
            m_Groups.erase(it);
            return false;
        }
    }
    MarkedGroup group;
    group.anchor = anchor;
    group.lines = std::move(snapshot);
    m_Groups.push_back(std::move(group));
    return true;
}

void GroupMarks::clear()
{
    m_Groups.clear();
}

std::vector<MarkedGroup> GroupMarks::groupsInFileOrder() const
{
    std::vector<MarkedGroup> ordered = m_Groups;
    std::sort(ordered.begin(), ordered.end(), [](const MarkedGroup &a, const MarkedGroup &b) {
        if (a.anchor.lineNumber != b.anchor.lineNumber)
            return a.anchor.lineNumber < b.anchor.lineNumber;
        return a.anchor.offset < b.anchor.offset;
    });
    return ordered;
}

} // namespace cli
} // namespace native
} // namespace parserlog
