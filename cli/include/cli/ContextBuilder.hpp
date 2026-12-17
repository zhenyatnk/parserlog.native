#pragma once

#include <cli/Common.hpp>
#include <cli/LineMap.hpp>
#include <cli/LogDocument.hpp>
#include <cli/ThreadIndex.hpp>

#include <cstddef>
#include <vector>

namespace parserlog {
namespace native {
namespace cli {

struct ContextLine
{
    LineView line;
    bool selected = false;
};

class ContextBuilder
{
public:
    ContextBuilder(const LogDocument &document, ThreadIndex &threadIndex);

    // Returns the fixed copy/mark context: up to 11 lines (5 before, selected, 5 after) in file order.
    std::vector<ContextLine> build(const LineView &selected, ContextMode mode);

    // Returns a display window of at most maxLines lines, centered on the selected line and clamped
    // to the lines available around it. maxLines <= 0 yields an empty list.
    std::vector<ContextLine> buildWindow(const LineView &selected, ContextMode mode, int maxLines);

    static constexpr int MaxBefore = 5;
    static constexpr int MaxAfter = 5;

private:
    std::vector<ContextLine> buildAllThreads(const LineView &selected) const;
    std::vector<ContextLine> buildSameThread(const LineView &selected);
    std::vector<ContextLine> buildAllThreadsWindow(const LineView &selected, int maxLines) const;
    std::vector<ContextLine> buildSameThreadWindow(const LineView &selected, int maxLines);

    const LogDocument &m_Document;
    ThreadIndex &m_ThreadIndex;
};

} // namespace cli
} // namespace native
} // namespace parserlog
