#include <cli/SearchMatcher.hpp>

#include <cstring>

namespace parserlog {
namespace native {
namespace cli {

namespace {

bool isRegexMeta(char c)
{
    switch (c)
    {
    case '^':
    case '$':
    case '\\':
    case '.':
    case '*':
    case '+':
    case '?':
    case '(':
    case ')':
    case '[':
    case ']':
    case '{':
    case '}':
    case '|':
        return true;
    default:
        return false;
    }
}

bool containsSubstring(const char *data, std::size_t length, const std::string &needle)
{
    if (needle.empty())
        return true;
    if (length < needle.size())
        return false;
    const char first = needle[0];
    const std::size_t limit = length - needle.size();
    std::size_t pos = 0;
    while (pos <= limit)
    {
        const char *found = static_cast<const char *>(std::memchr(data + pos, first, limit - pos + 1));
        if (!found)
            return false;
        const std::size_t index = static_cast<std::size_t>(found - data);
        if (std::memcmp(data + index, needle.data(), needle.size()) == 0)
            return true;
        pos = index + 1;
    }
    return false;
}

void findLiteralSpans(const char *data, std::size_t length, const std::string &needle, std::vector<MatchSpan> &spans)
{
    if (needle.empty() || length < needle.size())
        return;
    std::size_t pos = 0;
    while (pos + needle.size() <= length)
    {
        const char *found = static_cast<const char *>(
            std::memchr(data + pos, needle[0], length - pos));
        if (!found)
            return;
        const std::size_t index = static_cast<std::size_t>(found - data);
        if (index + needle.size() > length)
            return;
        if (std::memcmp(data + index, needle.data(), needle.size()) == 0)
        {
            spans.push_back(MatchSpan{index, needle.size()});
            pos = index + needle.size();
        }
        else
        {
            pos = index + 1;
        }
    }
}

} // namespace

bool SearchMatcher::isLiteralPattern(const std::string &pattern)
{
    for (char c : pattern)
    {
        if (isRegexMeta(c))
            return false;
    }
    return true;
}

SearchMatcher::SearchMatcher(const std::string &pattern, bool forceRegex)
    : m_Pattern(pattern)
{
    m_Empty = pattern.empty();
    if (m_Empty)
        return;
    if (!forceRegex && isLiteralPattern(pattern))
    {
        m_Literal = true;
        m_LiteralText = pattern;
        return;
    }
    m_Regex = std::make_shared<std::regex>(pattern, std::regex_constants::ECMAScript);
}

bool SearchMatcher::matches(const char *data, std::size_t length) const
{
    if (m_Empty)
        return true;
    if (!data)
        return length == 0 && m_Regex && std::regex_search("", "", *m_Regex);
    if (m_Literal)
        return containsSubstring(data, length, m_LiteralText);
    if (!m_Regex)
        return false;
    return std::regex_search(data, data + length, *m_Regex);
}

std::vector<MatchSpan> SearchMatcher::findMatchSpans(const char *data, std::size_t length) const
{
    std::vector<MatchSpan> spans;
    if (m_Empty || (!data && length > 0))
        return spans;
    if (m_Literal)
    {
        findLiteralSpans(data, length, m_LiteralText, spans);
        return spans;
    }
    if (!m_Regex)
        return spans;

    const char *end = data + length;
    const char *cursor = data;
    while (cursor <= end)
    {
        std::match_results<const char *> match;
        if (!std::regex_search(cursor, end, match, *m_Regex))
            break;
        const std::size_t relative = static_cast<std::size_t>(match.position(0));
        const std::size_t matchLength = static_cast<std::size_t>(match.length(0));
        const std::size_t offset = static_cast<std::size_t>(cursor - data) + relative;
        if (matchLength == 0)
        {
            if (cursor + relative >= end)
                break;
            cursor = cursor + relative + 1;
            continue;
        }
        spans.push_back(MatchSpan{offset, matchLength});
        cursor = cursor + relative + matchLength;
        if (cursor > end)
            break;
    }
    return spans;
}

} // namespace cli
} // namespace native
} // namespace parserlog
