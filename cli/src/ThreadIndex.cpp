#include <cli/ThreadIndex.hpp>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace parserlog {
namespace native {
namespace cli {

namespace {

template <typename Callback>
void scanLines(const FileView &view, Callback callback)
{
    const std::uint64_t size = view.size();
    if (size == 0)
        return;
    if (view.isMapped())
    {
        const char *data = view.mappedData();
        std::uint64_t start = 0;
        while (start < size)
        {
            const char *newline =
                static_cast<const char *>(std::memchr(data + start, '\n', static_cast<std::size_t>(size - start)));
            const std::uint64_t end = newline ? static_cast<std::uint64_t>(newline - data) : size;
            std::uint64_t contentEnd = end;
            if (contentEnd > start && data[contentEnd - 1] == '\r')
                --contentEnd;
            callback(start, data + start, static_cast<std::size_t>(contentEnd - start));
            if (!newline)
                break;
            start = end + 1;
        }
        return;
    }

    std::vector<char> buffer(64 * 1024);
    // Reused across lines/chunks so the fallback path does not allocate per line.
    std::string line;
    std::uint64_t lineStart = 0;
    std::uint64_t position = 0;
    bool pending = false;
    while (position < size)
    {
        const std::size_t chunk = static_cast<std::size_t>(std::min<std::uint64_t>(buffer.size(), size - position));
        if (!view.readAt(position, buffer.data(), chunk))
            break;
        std::size_t index = 0;
        while (index < chunk)
        {
            const char *newline = static_cast<const char *>(std::memchr(buffer.data() + index, '\n', chunk - index));
            if (!newline)
            {
                line.append(buffer.data() + index, chunk - index);
                pending = true;
                break;
            }
            const std::size_t newlineIndex = static_cast<std::size_t>(newline - buffer.data());
            line.append(buffer.data() + index, newlineIndex - index);
            std::size_t contentEnd = line.size();
            if (contentEnd > 0 && line[contentEnd - 1] == '\r')
                --contentEnd;
            callback(lineStart, line.data(), contentEnd);
            line.clear();
            pending = false;
            lineStart = position + newlineIndex + 1;
            index = newlineIndex + 1;
        }
        position += chunk;
    }
    if (pending && lineStart < size)
    {
        std::size_t contentEnd = line.size();
        if (contentEnd > 0 && line[contentEnd - 1] == '\r')
            --contentEnd;
        callback(lineStart, line.data(), contentEnd);
    }
}

} // namespace

ThreadIndex::ThreadIndex(const LogDocument &document)
    : m_Document(document)
{
}

void ThreadIndex::ensureBuilt()
{
    if (m_Built)
        return;
    m_Built = true;
    m_Offsets.clear();
    m_TotalOffsets = 0;

    const LogFormatParser parser(m_Document.config());
    // A single sequential pass over the file validates the format and extracts
    // the thread id without allocating a string per line. Non-format lines fail
    // parsing and are not added to the index (a missing thread is distinct
    // from thread 0x0).
    scanLines(m_Document.fileView(), [&](std::uint64_t offset, const char *data, std::size_t length) {
        std::uint64_t threadId = 0;
        if (!parser.tryParseThread(data, length, threadId))
            return;
        m_Offsets[threadId].push_back(offset);
        ++m_TotalOffsets;
    });
}

const std::vector<std::uint64_t> *ThreadIndex::offsetsFor(std::uint64_t threadId) const
{
    if (!m_Built)
        return nullptr;
    auto it = m_Offsets.find(threadId);
    if (it == m_Offsets.end())
        return nullptr;
    return &it->second;
}

} // namespace cli
} // namespace native
} // namespace parserlog
