#pragma once

#include <cstddef>
#include <memory>
#include <regex>
#include <string>
#include <vector>

namespace parserlog {
namespace native {
namespace cli {

struct MatchSpan
{
    std::size_t offset = 0;
    std::size_t length = 0;

    bool operator==(const MatchSpan &other) const
    {
        return offset == other.offset && length == other.length;
    }
    bool operator!=(const MatchSpan &other) const { return !(*this == other); }
};

class SearchMatcher
{
public:
    explicit SearchMatcher(const std::string &pattern, bool forceRegex = false);

    const std::string &pattern() const { return m_Pattern; }
    bool isEmpty() const { return m_Empty; }
    bool isLiteral() const { return m_Literal; }

    // Searches a raw line range [data, data + length) without copying it.
    bool matches(const char *data, std::size_t length) const;

    // Returns all non-overlapping matches of the pattern in the line in order.
    // Empty patterns produce no highlight spans; zero-length matches are not
    // highlighted and advance the cursor by one byte.
    std::vector<MatchSpan> findMatchSpans(const char *data, std::size_t length) const;

    static bool isLiteralPattern(const std::string &pattern);

private:
    std::string m_Pattern;
    bool m_Empty = false;
    bool m_Literal = false;
    std::string m_LiteralText;
    std::shared_ptr<std::regex> m_Regex;
};

} // namespace cli
} // namespace native
} // namespace parserlog
