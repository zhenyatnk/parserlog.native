#pragma once

#include <cli/GroupMarks.hpp>
#include <cli/LogDocument.hpp>
#include <cli/SearchEngine.hpp>
#include <cli/SearchMatcher.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace parserlog {
namespace native {
namespace cli {

enum class SearchState
{
    None,
    AllLines,
    Matches,
    Empty
};

class SearchController
{
public:
    SearchController() = default;

    void setDocument(const LogDocument *document);
    const LogDocument *document() const { return m_Document; }

    void setMarks(GroupMarks *marks) { m_Marks = marks; }

    void setThreadCount(unsigned threads) { m_ThreadCount = threads; }
    unsigned threadCount() const { return m_ThreadCount; }
    void setBlockSize(std::size_t blockSize) { m_BlockSize = blockSize; }

    SearchState state() const { return m_State; }
    const std::string &pattern() const { return m_Pattern; }
    const std::string &error() const { return m_Error; }
    void clearError() { m_Error.clear(); }

    // Applies a new pattern. On regex compilation failure keeps the previous
    // pattern, state and compiled matcher intact and returns false.
    bool apply(const std::string &pattern);
    void reset();

    std::uint64_t count() const;
    bool hasResults() const { return count() > 0; }
    LineView lineAt(std::uint64_t index0) const;

    // Non-null only for a non-empty active pattern that can highlight matches.
    const SearchMatcher *activeMatcher() const { return m_Matcher.get(); }

    const SearchResultStore &store() const { return m_Store; }

private:
    const LogDocument *m_Document = nullptr;
    GroupMarks *m_Marks = nullptr;
    SearchState m_State = SearchState::None;
    std::string m_Pattern;
    std::string m_Error;
    std::shared_ptr<SearchMatcher> m_Matcher;
    SearchResultStore m_Store;
    unsigned m_ThreadCount = 0;
    std::size_t m_BlockSize = 0;
};

} // namespace cli
} // namespace native
} // namespace parserlog
