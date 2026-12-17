#include <cli/LineFormatter.hpp>

#include <algorithm>

namespace parserlog {
namespace native {
namespace cli {

LineFormatter::LineFormatter(const LogDocument &document)
    : m_Document(document)
{
}

std::string LineFormatter::formatThread(std::uint64_t threadId) const
{
    static const char digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    const FormatConfig &config = m_Document.config();
    const int base = (config.threadBase >= 2 && config.threadBase <= 36) ? config.threadBase : 10;
    std::string number;
    std::uint64_t value = threadId;
    do
    {
        number.push_back(digits[value % static_cast<std::uint64_t>(base)]);
        value /= static_cast<std::uint64_t>(base);
    } while (value > 0);
    std::reverse(number.begin(), number.end());
    return config.threadPrefix + number;
}

LineCells LineFormatter::cellsFor(const LineView &line) const
{
    LineCells cells;
    const ParsedLine parsed = m_Document.parseLine(line);
    if (!parsed.formatted)
    {
        // Non-format rows show their raw line as the only non-empty cell.
        cells.text = m_Document.rawText(line);
        cells.textRawOffset = 0;
        cells.textRawLength = cells.text.size();
        return cells;
    }
    cells.formatted = true;
    cells.time.assign(parsed.timeText.data(), parsed.timeText.size());
    cells.thread = formatThread(parsed.threadId);
    cells.type.assign(parsed.type.data(), parsed.type.size());
    cells.component.assign(parsed.component.data(), parsed.component.size());
    // Formatted rows show only the message remainder in the text column so
    // the parsed columns are not duplicated there.
    cells.text.assign(parsed.message.data(), parsed.message.size());
    cells.timeRawOffset = parsed.timeOffset;
    cells.timeRawLength = parsed.timeText.size();
    cells.threadRawOffset = parsed.threadOffset;
    cells.threadRawLength = parsed.threadText.size();
    cells.typeRawOffset = parsed.typeOffset;
    cells.typeRawLength = parsed.type.size();
    cells.componentRawOffset = parsed.componentOffset;
    cells.componentRawLength = parsed.component.size();
    cells.textRawOffset = parsed.messageOffset;
    cells.textRawLength = parsed.message.size();
    return cells;
}

} // namespace cli
} // namespace native
} // namespace parserlog
