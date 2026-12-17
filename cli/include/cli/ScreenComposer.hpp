#pragma once

#include <cli/Common.hpp>
#include <cli/ContextBuilder.hpp>
#include <cli/GroupMarks.hpp>
#include <cli/Navigator.hpp>
#include <cli/SearchController.hpp>
#include <cli/TableView.hpp>

#include <string>
#include <vector>

namespace parserlog {
namespace native {
namespace cli {

struct ScreenOptions
{
    int width = 80;
    int height = 24;
    ContextMode contextMode = ContextMode::AllThreads;
    bool inputMode = false;
    std::string inputBuffer;
    std::string statusMessage;
    bool statusIsError = false;
    int textScrollOffset = 0;
};

struct ScreenFrame
{
    int width = 80;
    int height = 24;
    std::vector<StyledLine> lines;
    int textScrollOffset = 0;
    int maxTextScrollOffset = 0;
};

class ScreenComposer
{
public:
    ScreenComposer(const LogDocument &document, SearchController &search, ContextBuilder &context,
                   Navigator &navigator, const GroupMarks &marks);

    ScreenFrame compose(const ScreenOptions &options);

    const TableView &tableView() const { return m_TableView; }

private:
    StyledLine buildFooter(const ScreenOptions &options, int width) const;

    const LogDocument &m_Document;
    SearchController &m_Search;
    ContextBuilder &m_Context;
    Navigator &m_Navigator;
    const GroupMarks &m_Marks;
    TableView m_TableView;
};

} // namespace cli
} // namespace native
} // namespace parserlog
