#pragma once

#include <cli/LineMap.hpp>
#include <cli/LogDocument.hpp>

#include <cstddef>
#include <cstdint>
#include <string>

namespace parserlog {
namespace native {
namespace cli {

struct LineCells
{
    bool formatted = false;
    std::string time;
    std::string thread;
    std::string type;
    std::string component;
    std::string text;
    // Raw line ranges used to map match spans from the raw line to cells.
    std::size_t timeRawOffset = 0;
    std::size_t timeRawLength = 0;
    std::size_t threadRawOffset = 0;
    std::size_t threadRawLength = 0;
    std::size_t typeRawOffset = 0;
    std::size_t typeRawLength = 0;
    std::size_t componentRawOffset = 0;
    std::size_t componentRawLength = 0;
    std::size_t textRawOffset = 0;
    std::size_t textRawLength = 0;
};

class LineFormatter
{
public:
    explicit LineFormatter(const LogDocument &document);

    LineCells cellsFor(const LineView &line) const;
    std::string formatThread(std::uint64_t threadId) const;

    const LogDocument &document() const { return m_Document; }

private:
    const LogDocument &m_Document;
};

} // namespace cli
} // namespace native
} // namespace parserlog
