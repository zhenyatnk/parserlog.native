#pragma once

#include <cli/LogDocument.hpp>
#include <cli/SearchMatcher.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace parserlog {
namespace native {
namespace cli {

class SearchResultStore
{
public:
    void clear();
    void reserve(std::size_t count);
    void append(std::uint64_t offset, std::uint64_t lineNumber);
    void mergeFrom(const SearchResultStore &other);

    std::size_t size() const { return m_Offsets.size(); }
    bool empty() const { return m_Offsets.empty(); }
    std::uint64_t offsetAt(std::size_t index) const { return m_Offsets[index]; }
    std::uint64_t lineNumberAt(std::size_t index) const { return m_LineNumbers[index]; }
    const std::vector<std::uint64_t> &offsets() const { return m_Offsets; }
    const std::vector<std::uint64_t> &lineNumbers() const { return m_LineNumbers; }
    std::size_t memoryBytes() const { return m_Offsets.capacity() * sizeof(std::uint64_t) + m_LineNumbers.capacity() * sizeof(std::uint64_t); }

private:
    std::vector<std::uint64_t> m_Offsets;
    std::vector<std::uint64_t> m_LineNumbers;
};

class SearchEngine
{
public:
    // threadCount == 0 means std::thread::hardware_concurrency() (at least 1).
    // blockSize == 0 selects an adaptive block size.
    static SearchResultStore search(const LogDocument &document, const SearchMatcher &matcher,
                                    unsigned threadCount = 0, std::size_t blockSize = 0);
};

} // namespace cli
} // namespace native
} // namespace parserlog
