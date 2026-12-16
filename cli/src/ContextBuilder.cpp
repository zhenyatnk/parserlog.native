#include <cli/ContextBuilder.hpp>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace parserlog {
namespace native {
namespace cli {

namespace {

bool validLine(const LineView &line)
{
    return line.lineNumber > 0;
}

char byteAt(const FileView &view, std::uint64_t offset)
{
    if (view.isMapped())
        return view.mappedData()[offset];
    return view.readByte(offset);
}

LineView previousLine(const FileView &view, const LineView &line)
{
    if (line.lineNumber <= 1 || line.offset == 0)
        return LineView();
    const std::uint64_t previousNewline = line.offset - 1;
    if (byteAt(view, previousNewline) != '\n')
        return LineView();
    std::uint64_t contentEnd = previousNewline;
    if (contentEnd > 0 && byteAt(view, contentEnd - 1) == '\r')
        --contentEnd;
    std::uint64_t start = 0;
    for (std::uint64_t i = contentEnd; i > 0;)
    {
        --i;
        if (byteAt(view, i) == '\n')
        {
            start = i + 1;
            break;
        }
    }
    LineView result;
    result.offset = start;
    result.length = contentEnd - start;
    result.lineNumber = line.lineNumber - 1;
    return result;
}

LineView nextLine(const FileView &view, const LineView &line)
{
    const std::uint64_t size = view.size();
    std::uint64_t pos = line.offset + line.length;
    if (pos < size && byteAt(view, pos) == '\r')
        ++pos;
    if (pos >= size || byteAt(view, pos) != '\n')
        return LineView();
    const std::uint64_t start = pos + 1;
    if (start >= size)
        return LineView();
    std::uint64_t end = start;
    while (end < size && byteAt(view, end) != '\n')
        ++end;
    std::uint64_t contentEnd = end;
    if (contentEnd > start && byteAt(view, contentEnd - 1) == '\r')
        --contentEnd;
    LineView result;
    result.offset = start;
    result.length = contentEnd - start;
    result.lineNumber = line.lineNumber + 1;
    return result;
}

std::uint64_t countNewlinesBetween(const FileView &view, std::uint64_t from, std::uint64_t to)
{
    if (to <= from)
        return 0;
    std::uint64_t count = 0;
    if (view.isMapped())
    {
        const char *data = view.mappedData();
        std::uint64_t position = from;
        while (position < to)
        {
            const char *found = static_cast<const char *>(
                std::memchr(data + position, '\n', static_cast<std::size_t>(to - position)));
            if (!found)
                break;
            ++count;
            position = static_cast<std::uint64_t>(found - data) + 1;
        }
        return count;
    }
    std::vector<char> buffer(64 * 1024);
    std::uint64_t position = from;
    while (position < to)
    {
        const std::size_t chunk = static_cast<std::size_t>(std::min<std::uint64_t>(buffer.size(), to - position));
        if (!view.readAt(position, buffer.data(), chunk))
            break;
        std::size_t index = 0;
        while (index < chunk)
        {
            const char *found = static_cast<const char *>(std::memchr(buffer.data() + index, '\n', chunk - index));
            if (!found)
                break;
            ++count;
            index = static_cast<std::size_t>(found - buffer.data()) + 1;
        }
        position += chunk;
    }
    return count;
}

LineView lineViewAtOffsetWithNumber(const FileView &view, std::uint64_t offset, std::uint64_t lineNumber)
{
    const std::uint64_t size = view.size();
    if (offset >= size)
        return LineView();
    std::uint64_t end = offset;
    if (view.isMapped())
    {
        const char *found = static_cast<const char *>(
            std::memchr(view.mappedData() + offset, '\n', static_cast<std::size_t>(size - offset)));
        end = found ? static_cast<std::uint64_t>(found - view.mappedData()) : size;
    }
    else
    {
        while (end < size && byteAt(view, end) != '\n')
            ++end;
    }
    std::uint64_t contentEnd = end;
    if (contentEnd > offset && byteAt(view, contentEnd - 1) == '\r')
        --contentEnd;
    return LineView{offset, contentEnd - offset, lineNumber};
}

} // namespace

ContextBuilder::ContextBuilder(const LogDocument &document, ThreadIndex &threadIndex)
    : m_Document(document), m_ThreadIndex(threadIndex)
{
}

std::vector<ContextLine> ContextBuilder::build(const LineView &selected, ContextMode mode)
{
    std::vector<ContextLine> result;
    if (!m_Document.isOpen() || !validLine(selected))
        return result;
    if (mode == ContextMode::SameThread)
        return buildSameThread(selected);
    return buildAllThreads(selected);
}

std::vector<ContextLine> ContextBuilder::buildWindow(const LineView &selected, ContextMode mode, int maxLines)
{
    std::vector<ContextLine> result;
    if (!m_Document.isOpen() || !validLine(selected) || maxLines <= 0)
        return result;
    if (mode == ContextMode::SameThread)
        return buildSameThreadWindow(selected, maxLines);
    return buildAllThreadsWindow(selected, maxLines);
}

std::vector<ContextLine> ContextBuilder::buildAllThreads(const LineView &selected) const
{
    if (m_Document.lineMap().isFiltered())
    {
        // Excluded non-format lines must not appear in the neighbourhood either.
        std::vector<ContextLine> result;
        const std::int64_t index0 = m_Document.includedIndexForLine(selected);
        if (index0 < 0)
        {
            result.push_back(ContextLine{selected, true});
            return result;
        }
        const std::uint64_t position = static_cast<std::uint64_t>(index0);
        const std::uint64_t count = m_Document.includedCount();
        const std::uint64_t start = position > static_cast<std::uint64_t>(MaxBefore) ? position - MaxBefore : 0;
        const std::uint64_t end = std::min(count, position + static_cast<std::uint64_t>(MaxAfter) + 1);
        result.reserve(static_cast<std::size_t>(end - start));
        for (std::uint64_t i = start; i < end; ++i)
        {
            if (i == position)
                result.push_back(ContextLine{selected, true});
            else
                result.push_back(ContextLine{m_Document.includedLineAt(i + 1), false});
        }
        return result;
    }

    const FileView &view = m_Document.fileView();
    std::vector<LineView> before;
    LineView current = selected;
    for (int i = 0; i < MaxBefore; ++i)
    {
        current = previousLine(view, current);
        if (!validLine(current))
            break;
        before.push_back(current);
    }
    std::reverse(before.begin(), before.end());

    std::vector<ContextLine> result;
    result.reserve(11);
    for (const LineView &line : before)
        result.push_back(ContextLine{line, false});
    result.push_back(ContextLine{selected, true});

    current = selected;
    for (int i = 0; i < MaxAfter; ++i)
    {
        current = nextLine(view, current);
        if (!validLine(current))
            break;
        result.push_back(ContextLine{current, false});
    }
    return result;
}

std::vector<ContextLine> ContextBuilder::buildAllThreadsWindow(const LineView &selected, int maxLines) const
{
    const std::size_t capacity = static_cast<std::size_t>(maxLines);
    if (m_Document.lineMap().isFiltered())
    {
        std::vector<ContextLine> result;
        const std::int64_t index0 = m_Document.includedIndexForLine(selected);
        if (index0 < 0)
        {
            result.push_back(ContextLine{selected, true});
            return result;
        }
        const std::uint64_t position = static_cast<std::uint64_t>(index0);
        const std::uint64_t count = m_Document.includedCount();
        const std::uint64_t rows = std::min<std::uint64_t>(capacity, count);
        if (rows == 0)
            return result;
        const std::uint64_t half = rows / 2;
        std::uint64_t start = position > half ? position - half : 0;
        start = std::min(start, count - rows);
        const std::uint64_t end = start + rows;
        result.reserve(static_cast<std::size_t>(end - start));
        for (std::uint64_t i = start; i < end; ++i)
        {
            if (i == position)
                result.push_back(ContextLine{selected, true});
            else
                result.push_back(ContextLine{m_Document.includedLineAt(i + 1), false});
        }
        return result;
    }

    const FileView &view = m_Document.fileView();
    const std::size_t neighbourLimit = capacity - 1;
    std::vector<LineView> before;
    before.reserve(neighbourLimit);
    LineView current = selected;
    for (std::size_t i = 0; i < neighbourLimit; ++i)
    {
        current = previousLine(view, current);
        if (!validLine(current))
            break;
        before.push_back(current);
    }
    std::reverse(before.begin(), before.end());

    std::vector<LineView> after;
    after.reserve(neighbourLimit);
    current = selected;
    for (std::size_t i = 0; i < neighbourLimit; ++i)
    {
        current = nextLine(view, current);
        if (!validLine(current))
            break;
        after.push_back(current);
    }

    const std::size_t selectedIndex = before.size();
    const std::size_t total = before.size() + 1 + after.size();
    const std::size_t rows = std::min(capacity, total);
    const std::size_t half = rows / 2;
    std::size_t start = selectedIndex > half ? selectedIndex - half : 0;
    start = std::min(start, total - rows);
    const std::size_t end = start + rows;

    std::vector<ContextLine> result;
    result.reserve(rows);
    for (std::size_t i = start; i < end; ++i)
    {
        if (i < before.size())
            result.push_back(ContextLine{before[i], false});
        else if (i == before.size())
            result.push_back(ContextLine{selected, true});
        else
            result.push_back(ContextLine{after[i - before.size() - 1], false});
    }
    return result;
}

std::vector<ContextLine> ContextBuilder::buildSameThread(const LineView &selected)
{
    m_ThreadIndex.ensureBuilt();
    std::vector<ContextLine> result;
    const ParsedLine parsed = m_Document.parseLine(selected);
    if (!parsed.formatted || !parsed.hasThread)
    {
        result.push_back(ContextLine{selected, true});
        return result;
    }
    const std::vector<std::uint64_t> *offsets = m_ThreadIndex.offsetsFor(parsed.threadId);
    if (!offsets || offsets->empty())
    {
        result.push_back(ContextLine{selected, true});
        return result;
    }
    auto found = std::lower_bound(offsets->begin(), offsets->end(), selected.offset);
    std::size_t position = static_cast<std::size_t>(found - offsets->begin());
    if (found == offsets->end() || *found != selected.offset)
    {
        result.push_back(ContextLine{selected, true});
        return result;
    }

    const std::size_t start = position > static_cast<std::size_t>(MaxBefore) ? position - MaxBefore : 0;
    const std::size_t end = std::min(offsets->size(), position + static_cast<std::size_t>(MaxAfter) + 1);

    // Derive the physical line numbers of neighbouring thread lines from the
    // selected line number and the newline gaps between adjacent thread
    // offsets. This avoids a checkpoint lookup per neighbour line.
    const FileView &view = m_Document.fileView();
    std::vector<std::uint64_t> numbers(end - start, 0);
    numbers[position - start] = selected.lineNumber;
    for (std::size_t i = position; i > start; --i)
    {
        const std::uint64_t gap = countNewlinesBetween(view, (*offsets)[i - 1], (*offsets)[i]);
        const std::uint64_t next = numbers[i - start];
        numbers[(i - 1) - start] = next > gap ? next - gap : 1;
    }
    for (std::size_t i = position + 1; i < end; ++i)
    {
        const std::uint64_t gap = countNewlinesBetween(view, (*offsets)[i - 1], (*offsets)[i]);
        numbers[i - start] = numbers[(i - 1) - start] + gap;
    }

    result.reserve(end - start);
    for (std::size_t i = start; i < end; ++i)
    {
        if (i == position)
        {
            result.push_back(ContextLine{selected, true});
        }
        else
        {
            const LineView line = lineViewAtOffsetWithNumber(view, (*offsets)[i], numbers[i - start]);
            result.push_back(ContextLine{line, false});
        }
    }
    return result;
}

std::vector<ContextLine> ContextBuilder::buildSameThreadWindow(const LineView &selected, int maxLines)
{
    m_ThreadIndex.ensureBuilt();
    std::vector<ContextLine> result;
    const ParsedLine parsed = m_Document.parseLine(selected);
    if (!parsed.formatted || !parsed.hasThread)
    {
        result.push_back(ContextLine{selected, true});
        return result;
    }
    const std::vector<std::uint64_t> *offsets = m_ThreadIndex.offsetsFor(parsed.threadId);
    if (!offsets || offsets->empty())
    {
        result.push_back(ContextLine{selected, true});
        return result;
    }
    auto found = std::lower_bound(offsets->begin(), offsets->end(), selected.offset);
    std::size_t position = static_cast<std::size_t>(found - offsets->begin());
    if (found == offsets->end() || *found != selected.offset)
    {
        result.push_back(ContextLine{selected, true});
        return result;
    }

    const std::size_t rows = std::min(static_cast<std::size_t>(maxLines), offsets->size());
    if (rows == 0)
        return result;
    const std::size_t half = rows / 2;
    std::size_t start = position > half ? position - half : 0;
    start = std::min(start, offsets->size() - rows);
    const std::size_t end = start + rows;

    // Derive the physical line numbers of neighbouring thread lines from the
    // selected line number and the newline gaps between adjacent thread
    // offsets. This avoids a checkpoint lookup per neighbour line.
    const FileView &view = m_Document.fileView();
    std::vector<std::uint64_t> numbers(end - start, 0);
    numbers[position - start] = selected.lineNumber;
    for (std::size_t i = position; i > start; --i)
    {
        const std::uint64_t gap = countNewlinesBetween(view, (*offsets)[i - 1], (*offsets)[i]);
        const std::uint64_t next = numbers[i - start];
        numbers[(i - 1) - start] = next > gap ? next - gap : 1;
    }
    for (std::size_t i = position + 1; i < end; ++i)
    {
        const std::uint64_t gap = countNewlinesBetween(view, (*offsets)[i - 1], (*offsets)[i]);
        numbers[i - start] = numbers[(i - 1) - start] + gap;
    }

    result.reserve(rows);
    for (std::size_t i = start; i < end; ++i)
    {
        if (i == position)
            result.push_back(ContextLine{selected, true});
        else
        {
            const LineView line = lineViewAtOffsetWithNumber(view, (*offsets)[i], numbers[i - start]);
            result.push_back(ContextLine{line, false});
        }
    }
    return result;
}

} // namespace cli
} // namespace native
} // namespace parserlog
