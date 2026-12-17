#pragma once

#include <cli/ContextBuilder.hpp>
#include <cli/GroupMarks.hpp>
#include <cli/LogDocument.hpp>

#include <string>
#include <vector>

namespace parserlog {
namespace native {
namespace cli {

class CopyTextBuilder
{
public:
    static const char *lineSeparator();
    static std::string buildCurrent(const LogDocument &document, const std::vector<ContextLine> &lines);
    static std::string buildGroups(const LogDocument &document, const std::vector<MarkedGroup> &groups);
};

} // namespace cli
} // namespace native
} // namespace parserlog
