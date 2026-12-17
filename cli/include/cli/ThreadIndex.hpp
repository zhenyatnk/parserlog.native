#pragma once

#include <cli/LogDocument.hpp>

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace parserlog {
namespace native {
namespace cli {

class ThreadIndex
{
public:
    explicit ThreadIndex(const LogDocument &document);

    void ensureBuilt();
    bool built() const { return m_Built; }
    const std::vector<std::uint64_t> *offsetsFor(std::uint64_t threadId) const;
    std::size_t threadCount() const { return m_Offsets.size(); }
    std::size_t totalOffsets() const { return m_TotalOffsets; }

private:
    const LogDocument &m_Document;
    bool m_Built = false;
    std::size_t m_TotalOffsets = 0;
    std::unordered_map<std::uint64_t, std::vector<std::uint64_t>> m_Offsets;
};

} // namespace cli
} // namespace native
} // namespace parserlog
