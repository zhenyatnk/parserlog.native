#include <cli/SearchEngine.hpp>

#include <algorithm>
#include <cstring>
#include <thread>

namespace parserlog {
namespace native {
namespace cli {

void SearchResultStore::clear()
{
    m_Offsets.clear();
    m_LineNumbers.clear();
}

void SearchResultStore::reserve(std::size_t count)
{
    m_Offsets.reserve(count);
    m_LineNumbers.reserve(count);
}

void SearchResultStore::append(std::uint64_t offset, std::uint64_t lineNumber)
{
    m_Offsets.push_back(offset);
    m_LineNumbers.push_back(lineNumber);
}

void SearchResultStore::mergeFrom(const SearchResultStore &other)
{
    m_Offsets.insert(m_Offsets.end(), other.m_Offsets.begin(), other.m_Offsets.end());
    m_LineNumbers.insert(m_LineNumbers.end(), other.m_LineNumbers.begin(), other.m_LineNumbers.end());
}

namespace {

struct Block
{
    std::uint64_t start = 0;
    std::uint64_t end = 0;
    std::uint64_t firstLineNumber = 1;
    std::uint64_t firstIncludedIndex = 1; // 1-based included index for filtered mode
};

std::vector<Block> buildByteBlocks(const LogDocument &document, std::size_t blockSize)
{
    std::vector<Block> blocks;
    const FileView &view = document.fileView();
    const std::uint64_t size = view.size();
    if (size == 0)
        return blocks;
    const LineMap &lines = document.lineMap();
    std::uint64_t start = 0;
    while (start < size)
    {
        std::uint64_t end = std::min<std::uint64_t>(size, start + blockSize);
        if (end < size)
        {
            std::uint64_t pos = end;
            while (pos < size && view.readByte(pos) != '\n')
                ++pos;
            if (pos < size)
                end = pos + 1;
            else
                end = size;
        }
        Block block;
        block.start = start;
        block.end = end;
        block.firstLineNumber = lines.lineNumberAt(start);
        blocks.push_back(block);
        start = end;
    }
    return blocks;
}

std::vector<Block> buildIncludedBlocks(const LogDocument &document, std::size_t blockSize)
{
    std::vector<Block> blocks;
    const std::uint64_t count = document.includedCount();
    if (count == 0)
        return blocks;
    (void)blockSize;
    // Use a moderate number of blocks so filtered searches also scale with threads.
    const std::uint64_t linesPerBlock = std::max<std::uint64_t>(1, (count + 15) / 16);
    std::uint64_t startIndex = 1;
    while (startIndex <= count)
    {
        const std::uint64_t endIndex = std::min<std::uint64_t>(count, startIndex + linesPerBlock - 1);
        Block block;
        block.firstIncludedIndex = startIndex;
        block.end = endIndex + 1; // exclusive included index bound
        blocks.push_back(block);
        startIndex = endIndex + 1;
    }
    return blocks;
}

void processByteBlock(const LogDocument &document, const SearchMatcher &matcher, const Block &block,
                      SearchResultStore &output)
{
    const FileView &view = document.fileView();
    const char *mapped = view.isMapped() ? view.mappedData() : nullptr;
    std::string fallbackBuffer;
    std::uint64_t offset = block.start;
    std::uint64_t lineNumber = block.firstLineNumber;
    while (offset < block.end)
    {
        std::uint64_t end = block.end;
        const char *lineData = nullptr;
        std::size_t lineLength = 0;
        bool foundNewline = false;
        if (mapped)
        {
            const char *startPtr = mapped + offset;
            const char *newline = static_cast<const char *>(std::memchr(startPtr, '\n', static_cast<std::size_t>(block.end - offset)));
            if (newline)
            {
                end = static_cast<std::uint64_t>(newline - mapped);
                foundNewline = true;
            }
            lineData = startPtr;
            lineLength = static_cast<std::size_t>(end - offset);
        }
        else
        {
            const std::size_t chunk = static_cast<std::size_t>(block.end - offset);
            const std::size_t initialRead = std::min<std::size_t>(chunk, 64 * 1024);
            fallbackBuffer.resize(initialRead);
            if (initialRead > 0 && !view.readAt(offset, &fallbackBuffer[0], initialRead))
                fallbackBuffer.clear();
            // Lines are expected to be reasonably short; fetch the full block line if needed.
            if (fallbackBuffer.size() == 64 * 1024 && chunk > fallbackBuffer.size())
            {
                const char *newline = static_cast<const char *>(std::memchr(fallbackBuffer.data(), '\n', fallbackBuffer.size()));
                if (!newline)
                {
                    fallbackBuffer.resize(chunk);
                    if (!view.readAt(offset, &fallbackBuffer[0], chunk))
                        fallbackBuffer.clear();
                }
            }
            const char *newline = fallbackBuffer.empty()
                                      ? nullptr
                                      : static_cast<const char *>(std::memchr(fallbackBuffer.data(), '\n', fallbackBuffer.size()));
            if (newline)
            {
                end = offset + static_cast<std::uint64_t>(newline - fallbackBuffer.data());
                foundNewline = true;
                lineLength = static_cast<std::size_t>(newline - fallbackBuffer.data());
            }
            else
            {
                end = block.end;
                lineLength = fallbackBuffer.size();
            }
            lineData = fallbackBuffer.empty() ? nullptr : fallbackBuffer.data();
        }
        if (lineLength > 0 && lineData[lineLength - 1] == '\r')
            --lineLength;
        if (matcher.matches(lineData, lineLength))
            output.append(offset, lineNumber);
        ++lineNumber;
        if (!foundNewline)
            break;
        offset = end + 1;
    }
}

void processIncludedBlock(const LogDocument &document, const SearchMatcher &matcher, const Block &block,
                          SearchResultStore &output, std::string &fallbackBuffer)
{
    const FileView &view = document.fileView();
    const char *mapped = view.isMapped() ? view.mappedData() : nullptr;
    for (std::uint64_t index = block.firstIncludedIndex; index < block.end; ++index)
    {
        const LineView line = document.includedLineAt(index);
        const std::size_t length = static_cast<std::size_t>(line.length);
        if (mapped)
        {
            if (matcher.matches(mapped + line.offset, length))
                output.append(line.offset, line.lineNumber);
        }
        else
        {
            fallbackBuffer.resize(length);
            if (length > 0 && !view.readAt(line.offset, &fallbackBuffer[0], length))
                fallbackBuffer.clear();
            if (matcher.matches(fallbackBuffer.data(), fallbackBuffer.size()))
                output.append(line.offset, line.lineNumber);
        }
    }
}

} // namespace

SearchResultStore SearchEngine::search(const LogDocument &document, const SearchMatcher &matcher,
                                         unsigned threadCount, std::size_t blockSize)
{
    SearchResultStore result;
    if (!document.isOpen() || matcher.isEmpty())
        return result;

    const FileView &view = document.fileView();
    const bool filtered = document.lineMap().isFiltered();
    if (!filtered && view.size() == 0)
        return result;
    if (filtered && document.includedCount() == 0)
        return result;

    unsigned threads = threadCount;
    if (threads == 0)
    {
        threads = std::thread::hardware_concurrency();
        if (threads == 0)
            threads = 1;
    }

    std::size_t effectiveBlockSize = blockSize;
    if (effectiveBlockSize == 0)
    {
        const std::uint64_t size = view.size();
        const std::uint64_t target = size / (static_cast<std::uint64_t>(threads) * 4 + 1);
        effectiveBlockSize = static_cast<std::size_t>(
            std::max<std::uint64_t>(64 * 1024, std::min<std::uint64_t>(4 * 1024 * 1024, target == 0 ? 64 * 1024 : target)));
    }

    const std::vector<Block> blocks = filtered ? buildIncludedBlocks(document, effectiveBlockSize)
                                               : buildByteBlocks(document, effectiveBlockSize);
    if (blocks.empty())
        return result;

    const std::size_t workerCount = std::min<std::size_t>(threads, blocks.size());
    std::vector<SearchResultStore> partial(blocks.size());

    auto processRange = [&](std::size_t workerIndex, const SearchMatcher &workerMatcher) {
        std::string fallbackBuffer;
        for (std::size_t blockIndex = workerIndex; blockIndex < blocks.size(); blockIndex += workerCount)
        {
            if (filtered)
                processIncludedBlock(document, workerMatcher, blocks[blockIndex], partial[blockIndex], fallbackBuffer);
            else
                processByteBlock(document, workerMatcher, blocks[blockIndex], partial[blockIndex]);
        }
    };

    if (workerCount <= 1)
    {
        processRange(0, matcher);
    }
    else
    {
        std::vector<std::thread> workers;
        workers.reserve(workerCount - 1);
        for (std::size_t i = 1; i < workerCount; ++i)
        {
            workers.emplace_back([&, i]() {
                const SearchMatcher localCopy(matcher);
                processRange(i, localCopy);
            });
        }
        processRange(0, matcher);
        for (auto &worker : workers)
            worker.join();
    }

    for (const auto &part : partial)
        result.mergeFrom(part);
    return result;
}

} // namespace cli
} // namespace native
} // namespace parserlog
