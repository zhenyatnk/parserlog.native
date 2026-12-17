#pragma once

#include <cli/FileView.hpp>
#include <cli/LogFormatParser.hpp>

#include <cstdint>
#include <vector>

namespace parserlog {
namespace native {
namespace cli {

struct LineView
{
    std::uint64_t offset = 0;
    std::uint64_t length = 0;
    std::uint64_t lineNumber = 0; // 1-based physical line number
};

class LineMap
{
public:
    struct Checkpoint
    {
        std::uint64_t lineNumber = 0;
        std::uint64_t offset = 0;
    };

    struct IncludedLine
    {
        std::uint64_t offset = 0;
        std::uint32_t length = 0;
        std::uint32_t lineNumber = 0;
    };

    static constexpr std::uint64_t DefaultCheckpointInterval = 1024;

    void build(const FileView &view, const LogFormatParser *filterParser = nullptr,
               std::uint64_t checkpointInterval = DefaultCheckpointInterval);
    void clear();

    std::uint64_t lineCount() const { return m_LineCount; }
    bool isFiltered() const { return m_Filtered; }
    std::uint64_t includedCount() const;
    std::size_t checkpointCount() const { return m_Checkpoints.size(); }
    std::size_t includedMemoryBytes() const { return m_Included.size() * sizeof(IncludedLine); }

    LineView lineAt(std::uint64_t physicalLineNumber) const;
    LineView includedLineAt(std::uint64_t includedIndex) const; // 1-based
    LineView lineViewAtOffset(std::uint64_t offset) const;
    std::uint64_t lineNumberAt(std::uint64_t offset) const;
    std::int64_t includedIndexOf(const LineView &line) const; // 0-based or -1

private:
    const FileView *m_View = nullptr;
    bool m_Filtered = false;
    std::uint64_t m_LineCount = 0;
    std::vector<Checkpoint> m_Checkpoints;
    std::vector<IncludedLine> m_Included;
};

} // namespace cli
} // namespace native
} // namespace parserlog
