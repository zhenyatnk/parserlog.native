#include <cli/SearchHistory.hpp>

#include <algorithm>
#include <set>

namespace parserlog {
namespace native {
namespace cli {

void SearchHistory::add(const std::string &pattern)
{
    m_Entries.erase(std::remove(m_Entries.begin(), m_Entries.end(), pattern), m_Entries.end());
    m_Entries.push_back(pattern);
    trimToLimit();
}

void SearchHistory::setEntries(const std::vector<std::string> &entries)
{
    // Walk from the newest entry backwards keeping the first occurrence of
    // every text, which is the last one in application order.
    m_Entries.clear();
    std::set<std::string> seen;
    for (auto it = entries.rbegin(); it != entries.rend(); ++it)
    {
        if (seen.insert(*it).second)
            m_Entries.push_back(*it);
    }
    std::reverse(m_Entries.begin(), m_Entries.end());
    trimToLimit();
}

void SearchHistory::trimToLimit()
{
    if (m_Entries.size() > kMaxEntries)
        m_Entries.erase(m_Entries.begin(), m_Entries.end() - static_cast<std::ptrdiff_t>(kMaxEntries));
}

std::optional<std::string> SearchHistory::last() const
{
    if (m_Entries.empty())
        return std::nullopt;
    return m_Entries.back();
}

bool SearchHistory::older(const std::string &current, std::string &out) const
{
    if (m_Entries.empty())
        return false;
    const auto it = std::find(m_Entries.begin(), m_Entries.end(), current);
    if (it == m_Entries.end())
    {
        out = m_Entries.back();
        return true;
    }
    if (it == m_Entries.begin())
        return false;
    out = *(it - 1);
    return true;
}

bool SearchHistory::newer(const std::string &current, std::string &out) const
{
    if (m_Entries.empty())
        return false;
    const auto it = std::find(m_Entries.begin(), m_Entries.end(), current);
    if (it == m_Entries.end() || it + 1 == m_Entries.end())
        return false;
    out = *(it + 1);
    return true;
}

} // namespace cli
} // namespace native
} // namespace parserlog
