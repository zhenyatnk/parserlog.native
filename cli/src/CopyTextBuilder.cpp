#include <cli/CopyTextBuilder.hpp>

namespace parserlog {
namespace native {
namespace cli {

const char *CopyTextBuilder::lineSeparator()
{
#ifdef _WIN32
    return "\r\n";
#else
    return "\n";
#endif
}

namespace {

void appendLines(std::string &out, const LogDocument &document, const std::vector<ContextLine> &lines)
{
    const char *separator = CopyTextBuilder::lineSeparator();
    for (std::size_t i = 0; i < lines.size(); ++i)
    {
        if (i > 0)
            out += separator;
        out += document.rawText(lines[i].line);
    }
}

} // namespace

std::string CopyTextBuilder::buildCurrent(const LogDocument &document, const std::vector<ContextLine> &lines)
{
    std::string result;
    appendLines(result, document, lines);
    return result;
}

std::string CopyTextBuilder::buildGroups(const LogDocument &document, const std::vector<MarkedGroup> &groups)
{
    std::string result;
    const char *separator = lineSeparator();
    for (std::size_t i = 0; i < groups.size(); ++i)
    {
        if (i > 0)
        {
            result += separator;
            result += "-----";
            result += separator;
        }
        appendLines(result, document, groups[i].lines);
    }
    return result;
}

} // namespace cli
} // namespace native
} // namespace parserlog
