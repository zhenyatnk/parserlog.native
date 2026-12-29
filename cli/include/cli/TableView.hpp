#pragma once

#include <cli/LineFormatter.hpp>
#include <cli/LineMap.hpp>
#include <cli/SearchMatcher.hpp>

#include <string>
#include <vector>

namespace parserlog {
namespace native {
namespace cli {

enum class TextStyle
{
    Normal,
    Highlight,
    Selected,
    SelectedHighlight,
    Header,
    Error,
    Status,
    Mark
};

struct StyledSegment
{
    std::string text;
    TextStyle style = TextStyle::Normal;
};

using StyledLine = std::vector<StyledSegment>;

struct TableLayout
{
    int width = 80;
    int markWidth = 0;
    int numberWidth = 0;
    int timeWidth = 0;
    int threadWidth = 0;
    int typeWidth = 0;
    int componentWidth = 0;
    int textWidth = 0;
    bool hasMarkColumn = false;
    int columnCount = 6;
    std::vector<int> columnWidths() const;
};

class TableView
{
public:
    explicit TableView(const LogDocument &document);

    TableLayout layoutFor(int terminalWidth, bool showMarkColumn) const;
    StyledLine formatRow(const LineView &line, const TableLayout &layout, bool selected, bool marked,
                         const SearchMatcher *matcher, int textScrollOffset = 0) const;
    int textColumnWidth(const LineView &line) const;

    const LineFormatter &formatter() const { return m_Formatter; }

    static std::string plainText(const StyledLine &line);
    static StyledLine styledText(const std::string &text, TextStyle style, int maxWidth);
    static StyledLine paddedText(const std::string &text, char fill, TextStyle style, int width);
    static StyledLine truncateLine(const StyledLine &line, int maxWidth);
    static StyledLine sliceLine(const StyledLine &line, int startColumn, int maxWidth);
    static void sanitizeInPlace(std::string &text);

private:
    const LogDocument &m_Document;
    LineFormatter m_Formatter;
};

} // namespace cli
} // namespace native
} // namespace parserlog
