#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace parserlog {
namespace native {
namespace cli {

// Search patterns successfully applied, oldest first and the last applied one
// last, without duplicates; only the last kMaxEntries are kept. The entries
// come from the persistent history file at start-up and are then extended by
// every successful Enter. Browsing computes its position from the current
// input text alone; no index is kept between keys.
class SearchHistory
{
public:
    // The history never grows beyond this many entries: the oldest ones are
    // dropped, both when adding and when loading.
    static constexpr std::size_t kMaxEntries = 100;

    // Removes an existing entry with the same text, then appends it as the
    // last one. An empty pattern is an ordinary entry.
    void add(const std::string &pattern);
    // Replaces the whole history with the given entries (oldest first). Of
    // duplicated entries only the last one survives; the limit applies too.
    void setEntries(const std::vector<std::string> &entries);

    bool empty() const { return m_Entries.empty(); }
    // Oldest first; the reference is valid until the next add()/setEntries().
    const std::vector<std::string> &entries() const { return m_Entries; }
    // The last applied pattern, std::nullopt only when the history is empty.
    std::optional<std::string> last() const;

    // "Up": from a known entry gives the older neighbour; from text that is
    // not in the history gives the last entry.
    bool older(const std::string &current, std::string &out) const;
    // "Down": from a known entry gives the newer neighbour; unknown text
    // gives nothing.
    bool newer(const std::string &current, std::string &out) const;

private:
    // Drops the oldest entries while there are more than kMaxEntries.
    void trimToLimit();

    std::vector<std::string> m_Entries;
};

} // namespace cli
} // namespace native
} // namespace parserlog
