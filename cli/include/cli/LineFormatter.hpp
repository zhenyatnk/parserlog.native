#pragma once

#include <cli/LineMap.hpp>
#include <cli/LogDocument.hpp>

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
