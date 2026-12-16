#include <cli/LineMap.hpp>

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace parserlog {
namespace native {
namespace cli {

namespace {

constexpr std::uint64_t NoOffset = static_cast<std::uint64_t>(-1);

template <typename Callback>
void scanNewlines(const FileView &view, Callback callback)
{
    const std::uint64_t size = view.size();
    if (size == 0)
        return;
    auto processChunk = [&](const char *data, std::size_t length, std::uint64_t base) {
        std::size_t pos = 0;
        while (pos < length)
        {
            const char *found = static_cast<const char *>(std::memchr(data + pos, '\n', length - pos));
            if (!found)
                break;
            const std::size_t index = static_cast<std::size_t>(found - (data + pos));
            callback(base + pos + index);
            pos += index + 1;
        }
    };
    if (view.isMapped())
    {
        if (view.mappedData())
            processChunk(view.mappedData(), static_cast<std::size_t>(size), 0);
        return;
    }
    std::vector<char> buffer(256 * 1024);
    for (std::uint64_t base = 0; base < size;)
    {
        const std::size_t chunk = static_cast<std::size_t>(std::min<std::uint64_t>(buffer.size(), size - base));
        if (!view.readAt(base, buffer.data(), chunk))
            break;
        processChunk(buffer.data(), chunk, base);
        base += chunk;
    }
}

std::uint64_t findNewline(const FileView &view, std::uint64_t from)
{
    const std::uint64_t size = view.size();
    if (from >= size)
        return NoOffset;
    if (view.isMapped())
    {
        const char *start = view.mappedData() + from;
        const char *found = static_cast<const char *>(std::memchr(start, '\n', static_cast<std::size_t>(size - from)));
        return found ? static_cast<std::uint64_t>(found - view.mappedData()) : NoOffset;
    }
    std::vector<char> buffer(64 * 1024);
    std::uint64_t pos = from;
    while (pos < size)
    {
        const std::size_t chunk = static_cast<std::size_t>(std::min<std::uint64_t>(buffer.size(), size - pos));
        if (!view.readAt(pos, buffer.data(), chunk))
            return NoOffset;
        const char *found = static_cast<const char *>(std::memchr(buffer.data(), '\n', chunk));
        if (found)
            return pos + static_cast<std::uint64_t>(found - buffer.data());
        pos += chunk;
    }
    return NoOffset;
}

char byteAt(const FileView &view, std::uint64_t offset)
{
    if (view.isMapped())
        return view.mappedData()[offset];
    char c = 0;
    view.readAt(offset, &c, 1);
    return c;
}

std::uint64_t countNewlines(const FileView &view, std::uint64_t from, std::uint64_t to)
{
    if (to <= from)
        return 0;
    std::uint64_t count = 0;
    if (view.isMapped())
    {
        const char *data = view.mappedData();
        std::uint64_t pos = from;
        while (pos < to)
        {
            const char *found = static_cast<const char *>(std::memchr(data + pos, '\n', static_cast<std::size_t>(to - pos)));
            if (!found)
                break;
            ++count;
            pos = static_cast<std::uint64_t>(found - data) + 1;
        }
        return count;
    }
    std::vector<char> buffer(64 * 1024);
    std::uint64_t pos = from;
    while (pos < to)
    {
        const std::size_t chunk = static_cast<std::size_t>(std::min<std::uint64_t>(buffer.size(), to - pos));
        if (!view.readAt(pos, buffer.data(), chunk))
            break;
        std::size_t i = 0;
        while (i < chunk)
        {
            const char *found = static_cast<const char *>(std::memchr(buffer.data() + i, '\n', chunk - i));
            if (!found)
                break;
            ++count;
            i = static_cast<std::size_t>(found - buffer.data()) + 1;
        }
        pos += chunk;
    }
    return count;
}

} // namespace

void LineMap::build(const FileView &view, const LogFormatParser *filterParser, std::uint64_t checkpointInterval)
{
    m_View = &view;
    m_Filtered = filterParser != nullptr;
    m_LineCount = 0;
    m_Checkpoints.clear();
    m_Included.clear();

    const std::uint64_t size = view.size();
    if (size == 0)
        return;

    const std::uint64_t interval = std::max<std::uint64_t>(1, checkpointInterval);
    m_Checkpoints.push_back({1, 0});

    // Reused by the fallback reader so filtering allocates no per-line strings.
    std::string fallbackLine;
    auto processLine = [&](std::uint64_t lineNumber, std::uint64_t start, std::uint64_t endRaw) {
        std::uint64_t end = endRaw;
        if (end > start && byteAt(view, end - 1) == '\r')
            --end;
        const std::uint64_t length = end - start;
        if (!m_Filtered)
            return;
        ParsedLine parsed;
        if (view.isMapped())
        {
            parsed = filterParser->parse(view.mappedData() + start, static_cast<std::size_t>(length));
        }
        else
        {
            fallbackLine.resize(static_cast<std::size_t>(length));
            if (length > 0 && !view.readAt(start, &fallbackLine[0], static_cast<std::size_t>(length)))
                fallbackLine.clear();
            parsed = filterParser->parse(fallbackLine.empty() ? nullptr : fallbackLine.data(), fallbackLine.size());
        }
        if (parsed.formatted)
        {
            IncludedLine included;
            included.offset = start;
            included.length = static_cast<std::uint32_t>(length);
            included.lineNumber = static_cast<std::uint32_t>(lineNumber);
            m_Included.push_back(included);
        }
    };

    std::uint64_t lineNumber = 1;
    std::uint64_t lineStart = 0;
    std::uint64_t processed = 0;

    scanNewlines(view, [&](std::uint64_t newlinePos) {
        processLine(lineNumber, lineStart, newlinePos);
        processed = lineNumber;
        ++lineNumber;
        lineStart = newlinePos + 1;
        if (lineStart < size && ((lineNumber - 1) % interval) == 0)
            m_Checkpoints.push_back({lineNumber, lineStart});
    });

    if (lineStart < size)
    {
        processLine(lineNumber, lineStart, size);
        processed = lineNumber;
    }
    m_LineCount = processed;
}

void LineMap::clear()
{
    m_View = nullptr;
    m_Filtered = false;
    m_LineCount = 0;
    m_Checkpoints.clear();
    m_Included.clear();
}

std::uint64_t LineMap::includedCount() const
{
    return m_Filtered ? static_cast<std::uint64_t>(m_Included.size()) : m_LineCount;
}

LineView LineMap::lineAt(std::uint64_t physicalLineNumber) const
{
    if (!m_View || physicalLineNumber < 1 || physicalLineNumber > m_LineCount)
        throw std::out_of_range("line number out of range");
    auto it = std::upper_bound(m_Checkpoints.begin(), m_Checkpoints.end(), physicalLineNumber,
                               [](std::uint64_t value, const Checkpoint &checkpoint) { return value < checkpoint.lineNumber; });
    if (it != m_Checkpoints.begin())
        --it;
    std::uint64_t currentLine = it->lineNumber;
    std::uint64_t offset = it->offset;
    while (currentLine < physicalLineNumber)
    {
        const std::uint64_t newline = findNewline(*m_View, offset);
        if (newline == NoOffset)
            throw std::out_of_range("line number out of range");
        offset = newline + 1;
        ++currentLine;
    }
    const std::uint64_t newline = findNewline(*m_View, offset);
    std::uint64_t end = (newline == NoOffset) ? m_View->size() : newline;
    if (end > offset && byteAt(*m_View, end - 1) == '\r')
        --end;
    return LineView{offset, end - offset, physicalLineNumber};
}

LineView LineMap::includedLineAt(std::uint64_t includedIndex) const
{
    if (includedIndex < 1 || includedIndex > includedCount())
        throw std::out_of_range("included line index out of range");
    if (!m_Filtered)
        return lineAt(includedIndex);
    const IncludedLine &included = m_Included[static_cast<std::size_t>(includedIndex - 1)];
    return LineView{included.offset, included.length, included.lineNumber};
}

std::uint64_t LineMap::lineNumberAt(std::uint64_t offset) const
{
    if (!m_View || m_LineCount == 0)
        return 0;
    if (offset >= m_View->size())
        return m_LineCount;
    auto it = std::upper_bound(m_Checkpoints.begin(), m_Checkpoints.end(), offset,
                               [](std::uint64_t value, const Checkpoint &checkpoint) { return value < checkpoint.offset; });
    if (it != m_Checkpoints.begin())
        --it;
    const std::uint64_t count = countNewlines(*m_View, it->offset, offset);
    const std::uint64_t result = it->lineNumber + count;
    return std::min(result, m_LineCount);
}

LineView LineMap::lineViewAtOffset(std::uint64_t offset) const
{
    if (!m_View || m_LineCount == 0 || offset >= m_View->size())
        return LineView();
    const std::uint64_t lineNumber = lineNumberAt(offset);
    const std::uint64_t newline = findNewline(*m_View, offset);
    std::uint64_t end = (newline == NoOffset) ? m_View->size() : newline;
    if (end > offset && byteAt(*m_View, end - 1) == '\r')
        --end;
    return LineView{offset, end - offset, lineNumber};
}

std::int64_t LineMap::includedIndexOf(const LineView &line) const
{
    if (!m_Filtered)
        return static_cast<std::int64_t>(line.lineNumber) - 1;
    auto it = std::lower_bound(m_Included.begin(), m_Included.end(), line.offset,
                               [](const IncludedLine &entry, std::uint64_t offset) { return entry.offset < offset; });
    if (it == m_Included.end() || it->offset != line.offset)
        return -1;
    return static_cast<std::int64_t>(it - m_Included.begin());
}

} // namespace cli
} // namespace native
} // namespace parserlog
