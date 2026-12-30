#pragma once

#include <string>
#include <vector>

namespace parserlog {
namespace native {
namespace cli {

// The file the search history is persisted in between runs: a JSON object
// {"version":1,"patterns":[...]} in UTF-8 with the patterns in application
// order (the last applied one last); the empty pattern is an ordinary entry
// and non-ASCII characters are kept as they are. Every failure is silent —
// a missing, broken or foreign file, an unwritable directory: the history
// then lives in memory only.
class SearchHistoryStore
{
public:
    // Without a path the store is disabled: load() gives nothing and save()
    // does nothing.
    SearchHistoryStore() = default;
    explicit SearchHistoryStore(const std::string &path);

    bool enabled() const { return !m_Path.empty(); }
    const std::string &path() const { return m_Path; }

    // The patterns of the file, oldest first; empty when there is nothing to read.
    std::vector<std::string> load() const;
    // Replaces the file with the given patterns (oldest first) at once,
    // creating the directory when needed: the text goes to a temporary file
    // in the same directory that is then renamed over the history file.
    void save(const std::vector<std::string> &entries) const;

private:
    std::string m_Path;
};

// Where the history lives unless --history says otherwise:
// %APPDATA%\parserlog.native\search-history.json on Windows,
// $XDG_DATA_HOME/parserlog.native/search-history.json on POSIX
// (~/.local/share/parserlog.native/search-history.json without XDG_DATA_HOME).
// Empty when the environment variable is not set: the history then stays in memory.
std::string defaultSearchHistoryPath();

} // namespace cli
} // namespace native
} // namespace parserlog
