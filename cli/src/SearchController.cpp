#include <cli/SearchController.hpp>

#include <regex>
#include <stdexcept>

namespace parserlog {
namespace native {
namespace cli {

void SearchController::setDocument(const LogDocument *document)
{
    m_Document = document;
    reset();
}

bool SearchController::apply(const std::string &pattern)
{
    if (!m_Document)
        return false;
    std::shared_ptr<SearchMatcher> matcher;
    try
    {
        matcher = std::make_shared<SearchMatcher>(pattern);
    }
    catch (const std::regex_error &error)
    {
        m_Error = std::string("Ошибка регулярного выражения: ") + error.what();
        return false;
    }

    if (pattern.empty())
    {
        m_State = SearchState::AllLines;
        m_Pattern.clear();
        m_Matcher.reset();
        m_Store.clear();
        m_Error.clear();
        if (m_Marks)
            m_Marks->clear();
        return true;
    }

    SearchResultStore results = SearchEngine::search(*m_Document, *matcher, m_ThreadCount, m_BlockSize);
    m_Matcher = matcher;
    m_Pattern = pattern;
    m_Store = std::move(results);
    m_State = m_Store.empty() ? SearchState::Empty : SearchState::Matches;
    m_Error.clear();
    if (m_Marks)
        m_Marks->clear();
    return true;
}

void SearchController::reset()
{
    m_State = SearchState::None;
    m_Pattern.clear();
    m_Error.clear();
    m_Matcher.reset();
    m_Store.clear();
    if (m_Marks)
        m_Marks->clear();
}

std::uint64_t SearchController::count() const
{
    switch (m_State)
    {
    case SearchState::AllLines:
        return m_Document ? m_Document->includedCount() : 0;
    case SearchState::Matches:
        return static_cast<std::uint64_t>(m_Store.size());
    case SearchState::Empty:
    case SearchState::None:
        return 0;
    }
    return 0;
}

LineView SearchController::lineAt(std::uint64_t index0) const
{
    if (!m_Document)
        throw std::out_of_range("no document");
    if (m_State == SearchState::AllLines)
        return m_Document->includedLineAt(index0 + 1);
    if (m_State == SearchState::Matches)
    {
        if (index0 >= m_Store.size())
            throw std::out_of_range("match index out of range");
        const std::uint64_t offset = m_Store.offsetAt(static_cast<std::size_t>(index0));
        const LineView base = m_Document->lineMap().lineViewAtOffset(offset);
        LineView line;
        line.offset = offset;
        line.length = base.length;
        line.lineNumber = m_Store.lineNumberAt(static_cast<std::size_t>(index0));
        return line;
    }
    throw std::out_of_range("no search results");
}

} // namespace cli
} // namespace native
} // namespace parserlog
