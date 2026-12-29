#include <cli/ContextBuilder.hpp>
#include <cli/CopyTextBuilder.hpp>
#include <cli/GroupMarks.hpp>
#include <cli/LogDocument.hpp>
#include <cli/Navigator.hpp>
#include <cli/ScreenComposer.hpp>
#include <cli/SearchController.hpp>
#include <cli/TableView.hpp>
#include <cli/ThreadIndex.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "TestUtil.hpp"

using namespace parserlog::native::cli;
using parserlog::native::cli::test::TempFile;

namespace {

std::string formatted(int second, int thread, const std::string &message)
{
    char time[16];
    std::snprintf(time, sizeof(time), "12:00:%02d", second);
    return std::string(time) + "\t0x" + std::to_string(thread) + "\tINFO\tcmp\t" + message;
}

std::string bigLog(int count)
{
    std::string content;
    for (int i = 1; i <= count; ++i)
    {
        content += formatted(i % 60, (i % 3) + 1,
                             (i % 10 == 0 ? "ERROR happened " : "ordinary message ") + std::to_string(i)) +
                   "\n";
    }
    return content;
}

std::string frameText(const ScreenFrame &frame)
{
    std::string text;
    for (std::size_t i = 0; i < frame.lines.size(); ++i)
    {
        if (i > 0)
            text += "\n";
        text += TableView::plainText(frame.lines[i]);
    }
    return text;
}

bool hasStyleInFrame(const ScreenFrame &frame, TextStyle style)
{
    for (const auto &line : frame.lines)
        for (const auto &segment : line)
            if (segment.style == style && !segment.text.empty())
                return true;
    return false;
}

bool lineHasStyle(const StyledLine &line, TextStyle style, const std::string &needle = std::string())
{
    for (const auto &segment : line)
    {
        if (segment.style == style && !segment.text.empty() &&
            (needle.empty() || segment.text.find(needle) != std::string::npos))
            return true;
    }
    return false;
}

std::string lineText(const StyledLine &line)
{
    return TableView::plainText(line);
}

int textColumns(const std::string &text)
{
    int width = 0;
    for (unsigned char c : text)
    {
        if ((c & 0xC0) != 0x80)
            ++width;
    }
    return width;
}

struct ComposerFixture
{
    explicit ComposerFixture(const std::string &content, const FormatConfig &config = FormatConfig::defaultConfig())
        : file(content, "composer")
    {
        open = document.open(file.path(), config, false);
        search.setDocument(&document);
        search.setMarks(&marks);
    }

    TempFile file;
    bool open = false;
    LogDocument document;
    ThreadIndex threadIndex{document};
    ContextBuilder context{document, threadIndex};
    GroupMarks marks;
    SearchController search;
    Navigator navigator;
};

} // namespace

TEST(NavigatorTest, MovementWithinResultsAndBounds)
{
    Navigator navigator;
    EXPECT_FALSE(navigator.hasSelection());
    navigator.moveDown();
    navigator.moveUp();
    EXPECT_EQ(0u, navigator.selection());

    navigator.setResult(SearchState::Matches, 10);
    ASSERT_TRUE(navigator.hasSelection());
    EXPECT_EQ(0u, navigator.selection());
    navigator.moveUp();
    EXPECT_EQ(0u, navigator.selection());
    navigator.moveDown();
    EXPECT_EQ(1u, navigator.selection());
    navigator.pageDown(5);
    EXPECT_EQ(6u, navigator.selection());
    navigator.pageDown(5);
    EXPECT_EQ(9u, navigator.selection());
    navigator.pageDown(5);
    EXPECT_EQ(9u, navigator.selection());
    navigator.pageUp(5);
    EXPECT_EQ(4u, navigator.selection());
    navigator.pageUp(100);
    EXPECT_EQ(0u, navigator.selection());
    navigator.pageUp(3);
    EXPECT_EQ(0u, navigator.selection());
    navigator.end();
    EXPECT_EQ(9u, navigator.selection());
    navigator.next();
    EXPECT_EQ(0u, navigator.selection());
    navigator.previous();
    EXPECT_EQ(9u, navigator.selection());
    navigator.home();
    EXPECT_EQ(0u, navigator.selection());
    navigator.moveDown();
    navigator.moveDown();
    EXPECT_EQ(2u, navigator.selection());
    navigator.next();
    EXPECT_EQ(3u, navigator.selection());
    navigator.previous();
    EXPECT_EQ(2u, navigator.selection());
    navigator.end();
    navigator.moveDown();
    EXPECT_EQ(9u, navigator.selection());

    navigator.setResult(SearchState::AllLines, 3);
    ASSERT_TRUE(navigator.hasSelection());
    EXPECT_EQ(0u, navigator.selection());
    navigator.end();
    EXPECT_EQ(2u, navigator.selection());
}

TEST(NavigatorTest, NoSelectionForNoneEmptyAndZeroCount)
{
    Navigator navigator;
    for (SearchState state : {SearchState::None, SearchState::Empty})
    {
        navigator.setResult(state, 5);
        EXPECT_FALSE(navigator.hasSelection());
        navigator.setResult(state, 0);
        navigator.moveDown();
        navigator.end();
        navigator.next();
        EXPECT_EQ(0u, navigator.selection());
        EXPECT_EQ(0u, navigator.scrollOffset());
    }
    navigator.setResult(SearchState::Matches, 0);
    EXPECT_FALSE(navigator.hasSelection());
    navigator.setResult(SearchState::AllLines, 0);
    EXPECT_FALSE(navigator.hasSelection());
    navigator.setResult(SearchState::Matches, 2);
    navigator.clear();
    EXPECT_FALSE(navigator.hasSelection());
    EXPECT_EQ(0u, navigator.selection());
}

TEST(NavigatorTest, ViewportScrollCentersSelectionAndClampsAtBoundaries)
{
    Navigator navigator;
    navigator.setResult(SearchState::Matches, 20);
    navigator.setViewportRows(5);
    EXPECT_EQ(0u, navigator.scrollOffset());
    for (std::uint64_t i = 0; i < 6; ++i)
        navigator.moveDown();
    EXPECT_EQ(6u, navigator.selection());
    // 5 visible rows: 2 rows before and 2 after selection index 6.
    EXPECT_EQ(4u, navigator.scrollOffset());
    EXPECT_EQ(2u, navigator.selection() - navigator.scrollOffset());
    EXPECT_EQ(2u, navigator.scrollOffset() + navigator.viewportRows() - navigator.selection() - 1);

    navigator.home();
    navigator.moveDown();
    EXPECT_EQ(1u, navigator.selection());
    EXPECT_EQ(0u, navigator.scrollOffset());

    navigator.end();
    EXPECT_EQ(19u, navigator.selection());
    EXPECT_EQ(15u, navigator.scrollOffset());
    navigator.home();
    EXPECT_EQ(0u, navigator.scrollOffset());

    // Even viewport: 5 rows before and 4 after the selected row.
    navigator.setViewportRows(10);
    navigator.home();
    navigator.pageDown(12);
    EXPECT_EQ(12u, navigator.selection());
    EXPECT_EQ(7u, navigator.scrollOffset());
    EXPECT_EQ(5u, navigator.selection() - navigator.scrollOffset());
    EXPECT_EQ(4u, navigator.scrollOffset() + navigator.viewportRows() - navigator.selection() - 1);

    navigator.setViewportRows(0);
    EXPECT_EQ(0u, navigator.scrollOffset());
    navigator.setViewportRows(4);
    navigator.ensureVisible();
    navigator.home();
    navigator.pageDown(4);
    EXPECT_EQ(4u, navigator.selection());
    EXPECT_EQ(2u, navigator.scrollOffset());

    // Fewer rows than the viewport: window stays at the start.
    navigator.setResult(SearchState::Matches, 3);
    navigator.setViewportRows(11);
    navigator.end();
    EXPECT_EQ(2u, navigator.selection());
    EXPECT_EQ(0u, navigator.scrollOffset());

    // Applying a new result resets scroll and selection; clearing too.
    navigator.setResult(SearchState::Matches, 30);
    navigator.setViewportRows(5);
    navigator.home();
    navigator.pageDown(20);
    EXPECT_EQ(20u, navigator.selection());
    EXPECT_EQ(18u, navigator.scrollOffset());
    navigator.setResult(SearchState::Matches, 30);
    EXPECT_EQ(0u, navigator.selection());
    EXPECT_EQ(0u, navigator.scrollOffset());
    navigator.home();
    navigator.pageDown(20);
    navigator.clear();
    EXPECT_FALSE(navigator.hasSelection());
    EXPECT_EQ(0u, navigator.scrollOffset());
}

TEST(GroupMarksTest, ToggleSnapshotOrderingAndClear)
{
    GroupMarks marks;
    EXPECT_EQ(0u, marks.count());
    const LineView a{10, 5, 2};
    const LineView b{100, 5, 20};
    const LineView c{50, 5, 10};
    const std::vector<ContextLine> snapshotA = {ContextLine{a, true}, ContextLine{LineView{0, 5, 1}, false}};
    EXPECT_TRUE(marks.toggle(a, snapshotA));
    EXPECT_TRUE(marks.isMarked(a));
    EXPECT_EQ(1u, marks.count());
    EXPECT_EQ(2u, marks.groups()[0].lines.size());
    EXPECT_TRUE(marks.toggle(b, {ContextLine{b, true}}));
    EXPECT_TRUE(marks.toggle(c, {ContextLine{c, true}}));
    EXPECT_EQ(3u, marks.count());
    const std::vector<MarkedGroup> ordered = marks.groupsInFileOrder();
    ASSERT_EQ(3u, ordered.size());
    EXPECT_EQ(2u, ordered[0].anchor.lineNumber);
    EXPECT_EQ(10u, ordered[1].anchor.lineNumber);
    EXPECT_EQ(20u, ordered[2].anchor.lineNumber);
    // Snapshot stored at mark time is not affected by later changes.
    marks.groupsInFileOrder();
    EXPECT_EQ(2u, marks.groups()[0].lines.size());
    EXPECT_TRUE(marks.groups()[0].lines[0].selected);
    EXPECT_FALSE(marks.toggle(a, {}));
    EXPECT_FALSE(marks.isMarked(a));
    EXPECT_EQ(2u, marks.count());
    marks.clear();
    EXPECT_EQ(0u, marks.count());
    EXPECT_FALSE(marks.isMarked(b));
}

TEST(CopyTextBuilderTest, CopiesRawLinesWithoutTrailingSeparator)
{
    TempFile file("first raw\n12:00:00\t0x1\tINFO\tcmp\tsecond\nthird", "copy");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    std::vector<ContextLine> lines;
    for (std::uint64_t i = 1; i <= 3; ++i)
        lines.push_back(ContextLine{document.lineAtPhysical(i), i == 2});
    const std::string expected = std::string("first raw") + CopyTextBuilder::lineSeparator() +
                                 "12:00:00\t0x1\tINFO\tcmp\tsecond" + CopyTextBuilder::lineSeparator() + "third";
    const std::string copied = CopyTextBuilder::buildCurrent(document, lines);
    EXPECT_EQ(expected, copied);
    EXPECT_EQ(std::string::npos, copied.find("-----"));
#ifdef _WIN32
    EXPECT_EQ("\r\n", std::string(CopyTextBuilder::lineSeparator()));
#else
    EXPECT_EQ("\n", std::string(CopyTextBuilder::lineSeparator()));
#endif
    const std::string sep = CopyTextBuilder::lineSeparator();
    EXPECT_EQ(copied.find(sep + sep), std::string::npos);
    // No trailing line separator at the end of the copied text.
    EXPECT_NE(copied.size() - sep.size(), copied.rfind(sep));
    EXPECT_EQ("", CopyTextBuilder::buildCurrent(document, {}));
}

TEST(CopyTextBuilderTest, JoinsGroupsWithStandaloneSeparatorLineInFileOrder)
{
    TempFile file("line1\nline2\nline3\nline4\n", "copygroups");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    std::vector<MarkedGroup> groups;
    MarkedGroup first;
    first.anchor = document.lineAtPhysical(1);
    first.lines = {ContextLine{document.lineAtPhysical(1), true}, ContextLine{document.lineAtPhysical(2), false}};
    MarkedGroup second;
    second.anchor = document.lineAtPhysical(4);
    second.lines = {ContextLine{document.lineAtPhysical(3), false}, ContextLine{document.lineAtPhysical(4), true}};
    groups.push_back(second);
    groups.push_back(first);
    std::sort(groups.begin(), groups.end(), [](const MarkedGroup &a, const MarkedGroup &b) {
        return a.anchor.lineNumber < b.anchor.lineNumber;
    });
    const std::string sep = CopyTextBuilder::lineSeparator();
    const std::string expected = "line1" + sep + "line2" + sep + "-----" + sep + "line3" + sep + "line4";
    EXPECT_EQ(expected, CopyTextBuilder::buildGroups(document, groups));
    EXPECT_EQ("line1" + sep + "line2", CopyTextBuilder::buildGroups(document, {first}));
    EXPECT_EQ("", CopyTextBuilder::buildGroups(document, {}));
}

TEST(LineFormatterTest, FormatsCellsAndThreadByConfig)
{
    TempFile file("header raw\n12:34:56.789\t0x2a\tWARN\tcomp\tmessage with spaces\n", "formatter");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    LineFormatter formatter(document);
    EXPECT_EQ("0x2a", formatter.formatThread(42));
    EXPECT_EQ("0x0", formatter.formatThread(0));
    const LineCells header = formatter.cellsFor(document.lineAtPhysical(1));
    EXPECT_FALSE(header.formatted);
    EXPECT_EQ("header raw", header.text);
    EXPECT_EQ("", header.time);
    EXPECT_EQ("", header.thread);
    EXPECT_EQ("", header.type);
    EXPECT_EQ("", header.component);

    const LineCells record = formatter.cellsFor(document.lineAtPhysical(2));
    EXPECT_TRUE(record.formatted);
    EXPECT_EQ("12:34:56", record.time);
    EXPECT_EQ("0x2a", record.thread);
    EXPECT_EQ("WARN", record.type);
    EXPECT_EQ("comp", record.component);
    EXPECT_EQ("message with spaces", record.text);

    FormatConfig custom = FormatConfig::defaultConfig();
    custom.threadPrefix = "t";
    custom.threadBase = 36;
    LogDocument customDoc;
    ASSERT_TRUE(customDoc.open(file.path(), custom, false));
    LineFormatter customFormatter(customDoc);
    EXPECT_EQ("tz", customFormatter.formatThread(35));
    EXPECT_EQ("t10", customFormatter.formatThread(36));
    EXPECT_EQ("t0", customFormatter.formatThread(0));
}

TEST(TableViewTest, LayoutShrinksToFitWidthAndIncludesMarkColumn)
{
    TempFile file("12:00:00\t0x1\tINFO\tcmp\tmessage\n", "layout");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    TableView view(document);
    const TableLayout wide = view.layoutFor(100, true);
    EXPECT_TRUE(wide.hasMarkColumn);
    EXPECT_EQ(100, wide.width);
    EXPECT_EQ(7, wide.columnCount);
    ASSERT_EQ(7u, wide.columnWidths().size());
    int sum = 0;
    for (int w : wide.columnWidths())
        sum += w;
    EXPECT_EQ(100, sum + (wide.columnCount - 1));
    EXPECT_GT(wide.textWidth, 0);
    EXPECT_TRUE(wide.columnWidths()[0] == 1);

    const TableLayout noMark = view.layoutFor(80, false);
    EXPECT_FALSE(noMark.hasMarkColumn);
    EXPECT_EQ(6, noMark.columnCount);
    EXPECT_EQ(6u, noMark.columnWidths().size());

    const TableLayout narrow = view.layoutFor(20, true);
    EXPECT_GE(narrow.textWidth, 0);
    int narrowSum = 0;
    for (int w : narrow.columnWidths())
        narrowSum += w;
    EXPECT_EQ(20, narrowSum + (narrow.columnCount - 1));
    // Rendering never exceeds the requested width.
    const LineView line = document.lineAtPhysical(1);
    const StyledLine row = view.formatRow(line, narrow, false, false, nullptr);
    EXPECT_LE(static_cast<int>(lineText(row).size()), 20);
    const TableLayout tiny = view.layoutFor(3, true);
    EXPECT_GE(tiny.textWidth, 0);
    EXPECT_LE(static_cast<int>(lineText(view.formatRow(line, tiny, false, false, nullptr)).size()), 3);
}

TEST(TableViewTest, HighlightsAllMatchesIncludingSelectedAndTruncatedRows)
{
    TempFile file("12:00:00\t0x1\tINFO\tcmp\t0000000000000000000000ERR one ERR two ERR\n12:00:01\t0x1\tINFO\tcmp\tno match here\n", "tableview");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    TableView view(document);
    const LineView matchLine = document.lineAtPhysical(1);
    const LineView plainLine = document.lineAtPhysical(2);
    const SearchMatcher matcher("ERR");
    const TableLayout layout = view.layoutFor(100, true);

    const StyledLine normal = view.formatRow(matchLine, layout, false, false, &matcher);
    EXPECT_TRUE(lineHasStyle(normal, TextStyle::Highlight));
    int highlightSegments = 0;
    std::size_t highlightedChars = 0;
    for (const auto &segment : normal)
    {
        if (segment.style == TextStyle::Highlight)
        {
            ++highlightSegments;
            highlightedChars += segment.text.size();
        }
    }
    EXPECT_EQ(3, highlightSegments);
    ASSERT_EQ(9u, highlightedChars);
    EXPECT_FALSE(lineHasStyle(normal, TextStyle::Selected));
    EXPECT_FALSE(lineHasStyle(normal, TextStyle::SelectedHighlight));
    EXPECT_NE(std::string::npos, lineText(normal).find("12:00:00"));
    EXPECT_NE(std::string::npos, lineText(normal).find("0x1"));
    EXPECT_NE(std::string::npos, lineText(normal).find("INFO"));
    EXPECT_NE(std::string::npos, lineText(normal).find("cmp"));
    EXPECT_NE(std::string::npos, lineText(normal).find("1"));
    // Parsed columns are not duplicated inside the text column.
    std::string messageColumn = lineText(normal);
    messageColumn = messageColumn.substr(messageColumn.find("cmp") + 3);
    EXPECT_EQ(std::string::npos, messageColumn.find("12:00:00"));
    EXPECT_EQ(std::string::npos, messageColumn.find("0x1"));
    EXPECT_EQ(std::string::npos, messageColumn.find("INFO"));
    EXPECT_EQ(std::string::npos, messageColumn.find("cmp"));
    // Match spans are only in the text column, after all table columns.
    bool firstHighlightInText = false;
    std::string prefix;
    for (const auto &segment : normal)
    {
        if (segment.style == TextStyle::Highlight)
        {
            if (!firstHighlightInText)
            {
                EXPECT_NE(std::string::npos, prefix.find("12:00:00"));
                EXPECT_NE(std::string::npos, prefix.find("0x1"));
                EXPECT_NE(std::string::npos, prefix.find("INFO"));
                EXPECT_NE(std::string::npos, prefix.find("cmp"));
                firstHighlightInText = true;
            }
        }
        prefix += segment.text;
    }
    EXPECT_TRUE(firstHighlightInText);

    const StyledLine unstyled = view.formatRow(plainLine, layout, false, false, &matcher);
    EXPECT_FALSE(lineHasStyle(unstyled, TextStyle::Highlight));
    EXPECT_NE(std::string::npos, lineText(unstyled).find("no match here"));

    const StyledLine selected = view.formatRow(matchLine, layout, true, false, &matcher);
    EXPECT_TRUE(lineHasStyle(selected, TextStyle::Selected));
    EXPECT_TRUE(lineHasStyle(selected, TextStyle::SelectedHighlight));
    EXPECT_FALSE(lineHasStyle(selected, TextStyle::Highlight));
    EXPECT_FALSE(lineHasStyle(selected, TextStyle::SelectedHighlight, "12:00:00"));

    const StyledLine marked = view.formatRow(matchLine, layout, false, true, &matcher);
    EXPECT_TRUE(lineHasStyle(marked, TextStyle::Mark, "*"));
    EXPECT_TRUE(lineHasStyle(marked, TextStyle::Highlight, "ERR"));
    EXPECT_NE(TextStyle::Highlight, TextStyle::Mark);
    EXPECT_NE(TextStyle::Selected, TextStyle::Highlight);
    EXPECT_NE(TextStyle::SelectedHighlight, TextStyle::Highlight);
    const StyledLine selectedMarked = view.formatRow(matchLine, layout, true, true, &matcher);
    EXPECT_TRUE(lineHasStyle(selectedMarked, TextStyle::Mark, "*"));
    EXPECT_TRUE(lineHasStyle(selectedMarked, TextStyle::SelectedHighlight, "ERR"));

    // No matcher (empty template) or non-matching matcher: no highlight.
    EXPECT_FALSE(lineHasStyle(view.formatRow(matchLine, layout, false, false, nullptr), TextStyle::Highlight));
    const SearchMatcher emptyMatcher("");
    EXPECT_FALSE(lineHasStyle(view.formatRow(matchLine, layout, false, false, &emptyMatcher), TextStyle::Highlight));
    const SearchMatcher other("ZZZ");
    EXPECT_FALSE(lineHasStyle(view.formatRow(matchLine, layout, false, false, &other), TextStyle::Highlight));

    // Narrow rendering keeps the visible part of a match highlighted.
    const TableLayout narrow = view.layoutFor(70, true);
    EXPECT_GT(narrow.textWidth, 0);
    const StyledLine truncated = view.formatRow(matchLine, narrow, false, false, &matcher);
    EXPECT_TRUE(lineHasStyle(truncated, TextStyle::Highlight));
    EXPECT_LE(static_cast<int>(lineText(truncated).size()), 70);

    // Very narrow text column cuts in the middle of a highlighted segment.
    // The message prefix is 22 characters before the first match, so 24 text
    // columns leave a two-character "ER" fragment of the first match visible.
    const TableLayout tiny = view.layoutFor(69, true);
    EXPECT_EQ(24, tiny.textWidth);
    const StyledLine tinyRow = view.formatRow(matchLine, tiny, false, false, &matcher);
    EXPECT_TRUE(lineHasStyle(tinyRow, TextStyle::Highlight));
    EXPECT_LE(static_cast<int>(lineText(tinyRow).size()), 69);
    bool sawPartial = false;
    for (const auto &segment : tinyRow)
    {
        if (segment.style == TextStyle::Highlight)
        {
            EXPECT_LE(segment.text.size(), static_cast<std::size_t>(tiny.textWidth));
            if (segment.text == "ER")
                sawPartial = true;
        }
    }
    EXPECT_TRUE(sawPartial);

    // When all columns leave no room for text, rendering still respects width.
    const TableLayout noText = view.layoutFor(16, true);
    const StyledLine noTextRow = view.formatRow(matchLine, noText, false, false, &matcher);
    EXPECT_LE(static_cast<int>(lineText(noTextRow).size()), 16);
    EXPECT_FALSE(lineHasStyle(noTextRow, TextStyle::Highlight));
}

TEST(TableViewTest, HighlightsMatchesInAllColumnsAndRawControlChars)
{
    TempFile file("12:00:00\t0x1\tINFO\tcmp\tfoo\tbar\n", "tableviewcols");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    TableView view(document);
    const LineView line = document.lineAtPhysical(1);
    const TableLayout layout = view.layoutFor(120, true);

    const StyledLine timeRow = view.formatRow(line, layout, false, false, &SearchMatcher("12:00:00"));
    EXPECT_TRUE(lineHasStyle(timeRow, TextStyle::Highlight, "12:00:00"));

    const StyledLine threadRow = view.formatRow(line, layout, false, false, &SearchMatcher("0x1"));
    EXPECT_TRUE(lineHasStyle(threadRow, TextStyle::Highlight, "0x1"));

    const StyledLine typeRow = view.formatRow(line, layout, false, false, &SearchMatcher("INFO"));
    EXPECT_TRUE(lineHasStyle(typeRow, TextStyle::Highlight, "INFO"));

    const StyledLine componentRow = view.formatRow(line, layout, false, false, &SearchMatcher("cmp"));
    EXPECT_TRUE(lineHasStyle(componentRow, TextStyle::Highlight, "cmp"));

    // A match spanning a raw control character (a tab inside the message) is
    // highlighted in the displayed message where that control is a space.
    const SearchMatcher rawTab("foo\\tbar");
    const StyledLine tabRow = view.formatRow(line, layout, false, false, &rawTab);
    EXPECT_TRUE(lineHasStyle(tabRow, TextStyle::Highlight, "foo bar"));
    EXPECT_NE(std::string::npos, lineText(tabRow).find("foo bar"));

    // Selected rows use the selected highlight style in parsed columns too.
    const StyledLine selected = view.formatRow(line, layout, true, false, &SearchMatcher("INFO"));
    EXPECT_TRUE(lineHasStyle(selected, TextStyle::SelectedHighlight, "INFO"));
    EXPECT_FALSE(lineHasStyle(selected, TextStyle::Highlight));
}

TEST(TableViewTest, NonFormatRowsHaveEmptyCellsAndSanitizedText)
{
    const std::string content = "header\twith\ttabs\n\x1b[31mcontrol\x01bytes\n";
    TempFile file(content, "nonformatrow");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    TableView view(document);
    const TableLayout layout = view.layoutFor(100, true);
    const LineView header = document.lineAtPhysical(1);
    const StyledLine row = view.formatRow(header, layout, false, false, nullptr);
    const std::string text = lineText(row);
    EXPECT_NE(std::string::npos, text.find("header with tabs"));
    // Only the text column contains the raw text; number column is first.
    const std::size_t numberPos = text.find("1");
    const std::size_t headerPos = text.find("header");
    ASSERT_NE(std::string::npos, numberPos);
    ASSERT_NE(std::string::npos, headerPos);
    EXPECT_LT(numberPos, headerPos);
    const LineCells cells = view.formatter().cellsFor(header);
    EXPECT_FALSE(cells.formatted);

    const LineView control = document.lineAtPhysical(2);
    const std::string sanitized = lineText(view.formatRow(control, layout, false, false, nullptr));
    EXPECT_EQ(std::string::npos, sanitized.find('\x1b'));
    EXPECT_EQ(std::string::npos, sanitized.find('\x01'));
    EXPECT_NE(std::string::npos, sanitized.find("[31mcontrol"));

    std::string value = "a\tb\x02" "c";
    TableView::sanitizeInPlace(value);
    EXPECT_EQ("a b c", value);

    const SearchMatcher matcher("header");
    const StyledLine nonFormatMatch = view.formatRow(header, layout, false, false, &matcher);
    EXPECT_TRUE(lineHasStyle(nonFormatMatch, TextStyle::Highlight, "header"));
    const SearchMatcher other("control");
    const StyledLine nonMatching = view.formatRow(header, layout, false, false, &other);
    EXPECT_FALSE(lineHasStyle(nonMatching, TextStyle::Highlight));
}

TEST(TableViewTest, TruncatesStyledLinesAndUtf8Widths)
{
    StyledLine line;
    line.push_back(StyledSegment{"abcdef", TextStyle::Normal});
    line.push_back(StyledSegment{"ghijkl", TextStyle::Highlight});
    const StyledLine cut = TableView::truncateLine(line, 8);
    EXPECT_EQ("abcdefgh", lineText(cut));
    ASSERT_GE(cut.size(), 2u);
    EXPECT_EQ(TextStyle::Highlight, cut.back().style);
    EXPECT_EQ("gh", cut.back().text);
    EXPECT_TRUE(TableView::truncateLine(line, 0).empty());
    const StyledLine utf8 = TableView::styledText("жизнь", TextStyle::Status, 2);
    EXPECT_EQ("жи", lineText(utf8));
    const StyledLine styled = TableView::styledText("hello world", TextStyle::Header, 5);
    EXPECT_EQ("hello", lineText(styled));
    EXPECT_EQ(TextStyle::Header, styled[0].style);
}

TEST(TableViewTest, PaddedTextFillsToFullWidthAndKeepsStyle)
{
    const StyledLine full = TableView::paddedText("Найдено: 10", '-', TextStyle::Header, 20);
    EXPECT_EQ("Найдено: 10 --------", lineText(full));
    EXPECT_EQ(20, textColumns(lineText(full)));
    ASSERT_FALSE(full.empty());
    for (const auto &segment : full)
        EXPECT_EQ(TextStyle::Header, segment.style);

    const StyledLine narrower = TableView::paddedText("Найдено: 10", '-', TextStyle::Header, 15);
    EXPECT_EQ("Найдено: 10 ---", lineText(narrower));
    EXPECT_EQ(15, textColumns(lineText(narrower)));
    ASSERT_FALSE(narrower.empty());
    for (const auto &segment : narrower)
        EXPECT_EQ(TextStyle::Header, segment.style);
}

TEST(TableViewTest, PaddedTextOmitsFillWithoutRoomForLine)
{
    const StyledLine oneColumn = TableView::paddedText("Найдено: 10", '-', TextStyle::Header, 12);
    EXPECT_EQ("Найдено: 10", lineText(oneColumn));
    EXPECT_FALSE(oneColumn.empty());
    for (const auto &segment : oneColumn)
        EXPECT_EQ(TextStyle::Header, segment.style);

    const StyledLine exact = TableView::paddedText("Найдено: 10", '-', TextStyle::Header, 11);
    EXPECT_EQ("Найдено: 10", lineText(exact));
}

TEST(TableViewTest, PaddedTextTruncatesTextLongerThanWidth)
{
    const StyledLine cut = TableView::paddedText("hello world", '-', TextStyle::Normal, 5);
    EXPECT_EQ("hello", lineText(cut));
    ASSERT_FALSE(cut.empty());
    for (const auto &segment : cut)
        EXPECT_EQ(TextStyle::Normal, segment.style);
}

TEST(TableViewTest, PaddedTextReturnsEmptyForNonPositiveWidth)
{
    EXPECT_TRUE(TableView::paddedText("Найдено: 10", '-', TextStyle::Header, 0).empty());
    EXPECT_TRUE(TableView::paddedText("Найдено: 10", '-', TextStyle::Header, -5).empty());
}

TEST(TableViewTest, HorizontalSliceShiftsOnlyTextColumnAndKeepsHighlight)
{
    const std::string message = std::string(40, 'a') + "NEEDLE" + std::string(20, 'b');
    TempFile file(formatted(0, 1, message) + "\n", "horizontaltable");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    TableView view(document);
    const LineView line = document.lineAtPhysical(1);
    ASSERT_EQ(static_cast<int>(message.size()), view.textColumnWidth(line));
    const TableLayout layout = view.layoutFor(80, true);
    ASSERT_GT(layout.textWidth, 0);
    ASSERT_GT(static_cast<int>(message.size()), layout.textWidth);
    const int prefixWidth = layout.width - layout.textWidth;

    const SearchMatcher matcher("NEEDLE");
    const StyledLine first = view.formatRow(line, layout, false, false, &matcher, 0);
    EXPECT_FALSE(lineHasStyle(first, TextStyle::Highlight));
    const StyledLine shifted = view.formatRow(line, layout, false, false, &matcher, 30);
    EXPECT_TRUE(lineHasStyle(shifted, TextStyle::Highlight, "NEEDLE"));
    const std::string firstText = lineText(first);
    const std::string shiftedText = lineText(shifted);
    ASSERT_GE(firstText.size(), static_cast<std::size_t>(prefixWidth));
    ASSERT_GE(shiftedText.size(), static_cast<std::size_t>(prefixWidth));
    // Number/time/thread/type/component columns stay fixed while text scrolls.
    EXPECT_EQ(firstText.substr(0, static_cast<std::size_t>(prefixWidth)),
              shiftedText.substr(0, static_cast<std::size_t>(prefixWidth)));
    EXPECT_NE(std::string::npos, shiftedText.substr(0, static_cast<std::size_t>(prefixWidth)).find("12:00:00"));
    EXPECT_NE(std::string::npos, shiftedText.substr(0, static_cast<std::size_t>(prefixWidth)).find("0x1"));
    EXPECT_EQ("aaaaaaaaaaNEEDLE" + std::string(static_cast<std::size_t>(
                  layout.textWidth - 16), 'b'),
              shiftedText.substr(static_cast<std::size_t>(prefixWidth),
                                 static_cast<std::size_t>(layout.textWidth)));

    // A short line after the offset shows only padding in the text column.
    TempFile shortFile(formatted(0, 1, "short") + "\n", "horizontalshort");
    LogDocument shortDoc;
    ASSERT_TRUE(shortDoc.open(shortFile.path(), FormatConfig::defaultConfig(), false));
    TableView shortView(shortDoc);
    const TableLayout shortLayout = shortView.layoutFor(80, true);
    const StyledLine shortRow =
        shortView.formatRow(shortDoc.lineAtPhysical(1), shortLayout, false, false, nullptr, 10);
    const std::string shortText = lineText(shortRow);
    ASSERT_GE(shortText.size(), static_cast<std::size_t>(shortLayout.width - shortLayout.textWidth));
    EXPECT_EQ(std::string(static_cast<std::size_t>(shortLayout.textWidth), ' '),
              shortText.substr(static_cast<std::size_t>(shortLayout.width - shortLayout.textWidth)));

    // UTF-8 slicing counts visible characters and keeps segment styles.
    StyledLine mixed;
    mixed.push_back(StyledSegment{"abcdef", TextStyle::Normal});
    mixed.push_back(StyledSegment{"ghijkl", TextStyle::Highlight});
    const StyledLine cut = TableView::sliceLine(mixed, 4, 5);
    EXPECT_EQ("efghi", lineText(cut));
    ASSERT_GE(cut.size(), 2u);
    EXPECT_EQ(TextStyle::Normal, cut[0].style);
    EXPECT_EQ("ef", cut[0].text);
    EXPECT_EQ(TextStyle::Highlight, cut[1].style);
    EXPECT_EQ("ghi", cut[1].text);
    StyledLine cyrillic;
    cyrillic.push_back(StyledSegment{"жизнь", TextStyle::Normal});
    EXPECT_EQ("знь", lineText(TableView::sliceLine(cyrillic, 2, 3)));
    EXPECT_TRUE(TableView::sliceLine(mixed, 0, 0).empty());
}

TEST(ScreenComposerTest, HorizontalScrollIsSharedClampedAndKeepsHighlight)
{
    const std::string message = std::string(60, 'a') + "ERROR" + std::string(40, 'b');
    ComposerFixture fixture(formatted(0, 1, message) + "\n" + formatted(1, 2, "ordinary") + "\n" +
                            formatted(2, 3, message) + "\n");
    ASSERT_TRUE(fixture.open);
    ASSERT_TRUE(fixture.search.apply("ERROR"));
    fixture.navigator.setResult(fixture.search.state(), fixture.search.count());
    ScreenComposer composer(fixture.document, fixture.search, fixture.context, fixture.navigator, fixture.marks);

    ScreenOptions options;
    options.width = 70;
    options.height = 20;
    const ScreenFrame initial = composer.compose(options);
    const LineView selected = fixture.search.lineAt(0);
    const int textColumns = composer.tableView().textColumnWidth(selected);
    const int expectedMax = std::max(
        std::max(0, textColumns - composer.tableView().layoutFor(70, false).textWidth),
        std::max(0, textColumns - composer.tableView().layoutFor(70, true).textWidth));
    EXPECT_GT(expectedMax, 0);
    EXPECT_EQ(expectedMax, initial.maxTextScrollOffset);
    EXPECT_EQ(0, initial.textScrollOffset);
    EXPECT_FALSE(hasStyleInFrame(initial, TextStyle::Highlight));
    EXPECT_FALSE(hasStyleInFrame(initial, TextStyle::SelectedHighlight));

    options.textScrollOffset = 60;
    const ScreenFrame scrolled = composer.compose(options);
    EXPECT_EQ(60, scrolled.textScrollOffset);
    EXPECT_EQ(expectedMax, scrolled.maxTextScrollOffset);
    EXPECT_NE(std::string::npos, frameText(scrolled).find("ERROR"));
    EXPECT_TRUE(hasStyleInFrame(scrolled, TextStyle::Highlight));
    EXPECT_TRUE(hasStyleInFrame(scrolled, TextStyle::SelectedHighlight));
    int selectedRows = 0;
    for (const auto &line : scrolled.lines)
    {
        if (!lineHasStyle(line, TextStyle::Selected) && !lineHasStyle(line, TextStyle::SelectedHighlight))
            continue;
        ++selectedRows;
        const std::string text = lineText(line);
        EXPECT_NE(std::string::npos, text.find("12:00:00"));
        EXPECT_NE(std::string::npos, text.find("0x1"));
        EXPECT_NE(std::string::npos, text.find("INFO"));
        EXPECT_NE(std::string::npos, text.find("cmp"));
        EXPECT_NE(std::string::npos, text.find("ERROR"));
        EXPECT_EQ(std::string::npos, text.find("aaaaaaaaaa"));
    }
    EXPECT_GE(selectedRows, 2);

    // Requested offsets are clamped to the longest visible text.
    options.textScrollOffset = 9999;
    const ScreenFrame clamped = composer.compose(options);
    EXPECT_EQ(expectedMax, clamped.textScrollOffset);
    EXPECT_EQ(expectedMax, clamped.maxTextScrollOffset);

    // A one-row frame is an early return but must preserve the offset so that
    // App does not reset it; the full frame restores clamping afterwards.
    options.height = 1;
    options.textScrollOffset = 60;
    const ScreenFrame oneRow = composer.compose(options);
    ASSERT_EQ(1u, oneRow.lines.size());
    EXPECT_EQ(60, oneRow.textScrollOffset);
    EXPECT_EQ(60, oneRow.maxTextScrollOffset);
    options.height = 20;
    const ScreenFrame restored = composer.compose(options);
    EXPECT_EQ(expectedMax, restored.maxTextScrollOffset);
    EXPECT_EQ(60, restored.textScrollOffset);

    // Wider terminal removes the overflow and clamps the offset back to zero.
    options.width = 200;
    const ScreenFrame wide = composer.compose(options);
    EXPECT_EQ(0, wide.maxTextScrollOffset);
    EXPECT_EQ(0, wide.textScrollOffset);
}

TEST(ScreenComposerTest, HeightDistributionReservesElevenBottomRowsAndAutoTop)
{
    ComposerFixture fixture(bigLog(100));
    ASSERT_TRUE(fixture.open);
    ScreenComposer composer(fixture.document, fixture.search, fixture.context, fixture.navigator, fixture.marks);
    ScreenOptions options;
    options.width = 100;

    ASSERT_TRUE(fixture.search.apply("ERROR"));
    fixture.navigator.setResult(fixture.search.state(), fixture.search.count());
    options.height = 24;
    ScreenFrame frame = composer.compose(options);
    ASSERT_EQ(24u, frame.lines.size());
    EXPECT_NE(std::string::npos, lineText(frame.lines[0]).find("Контекст"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[11]).find("Найдено: 10"));
    // The lower table reserves exactly 11 rows above the search line; with 10
    // matches the last reserved row stays empty.
    EXPECT_TRUE(frame.lines[22].empty());
    EXPECT_NE(std::string::npos, lineText(frame.lines[23]).find("Поиск: ERROR"));
    for (int i = 12; i <= 23; ++i)
        EXPECT_LE(textColumns(lineText(frame.lines[static_cast<std::size_t>(i)])), 100);

    // A single match still reserves the full 11 bottom rows.
    ASSERT_TRUE(fixture.search.apply("ERROR happened 10$"));
    fixture.navigator.setResult(fixture.search.state(), fixture.search.count());
    frame = composer.compose(options);
    ASSERT_EQ(24u, frame.lines.size());
    EXPECT_NE(std::string::npos, lineText(frame.lines[11]).find("Найдено: 1"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[12]).find("ERROR happened 10"));
    for (int i = 13; i <= 22; ++i)
        EXPECT_TRUE(frame.lines[static_cast<std::size_t>(i)].empty()) << i;
    EXPECT_NE(std::string::npos, lineText(frame.lines[23]).find("Поиск:"));

    // Taller terminal: upper area takes all remaining rows and the lower area
    // stays anchored directly above the search line.
    options.height = 30;
    frame = composer.compose(options);
    ASSERT_EQ(30u, frame.lines.size());
    EXPECT_NE(std::string::npos, lineText(frame.lines[0]).find("Контекст"));
    // The 16 content rows of the upper area are filled with centered context
    // lines 2..17 around line 10 instead of stopping at the old 11-line cap.
    EXPECT_NE(std::string::npos, lineText(frame.lines[1]).find("ordinary message 2"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[16]).find("ordinary message 17"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[17]).find("Найдено: 1"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[18]).find("ERROR happened 10"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[29]).find("Поиск:"));

    // Insufficient height: the upper header is dropped first, leaving the
    // selected context row at row 0, lower header at row 1 and 7 content rows.
    options.height = 10;
    options.width = 50;
    frame = composer.compose(options);
    ASSERT_EQ(10u, frame.lines.size());
    EXPECT_TRUE(lineHasStyle(frame.lines[0], TextStyle::Selected) ||
                lineHasStyle(frame.lines[0], TextStyle::SelectedHighlight));
    EXPECT_EQ(std::string::npos, lineText(frame.lines[0]).find("Контекст"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[1]).find("Найдено: 1"));
    EXPECT_TRUE(lineHasStyle(frame.lines[2], TextStyle::Selected) ||
                lineHasStyle(frame.lines[2], TextStyle::SelectedHighlight));
    EXPECT_NE(std::string::npos, lineText(frame.lines[9]).find("Поиск:"));
    for (int i = 2; i <= 8; ++i)
        EXPECT_LE(textColumns(lineText(frame.lines[static_cast<std::size_t>(i)])), 50);

    // Resizing recalculates the distribution on the next frame.
    options.width = 100;
    options.height = 20;
    frame = composer.compose(options);
    ASSERT_EQ(20u, frame.lines.size());
    EXPECT_NE(std::string::npos, lineText(frame.lines[7]).find("Найдено: 1"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[19]).find("Поиск:"));
}

TEST(ScreenComposerTest, UpperContextFillsHeightCentersAndRecalculatesOnResize)
{
    ComposerFixture fixture(bigLog(100));
    ASSERT_TRUE(fixture.open);
    ASSERT_TRUE(fixture.search.apply("ERROR happened 50$"));
    fixture.navigator.setResult(fixture.search.state(), fixture.search.count());
    ScreenComposer composer(fixture.document, fixture.search, fixture.context, fixture.navigator, fixture.marks);
    ScreenOptions options;
    options.width = 100;
    options.height = 24;

    // Height 24: upper content capacity is 10, so lines 45..54 are shown
    // around line 50 with 5 before and 4 after.
    ScreenFrame frame = composer.compose(options);
    ASSERT_EQ(24u, frame.lines.size());
    EXPECT_NE(std::string::npos, lineText(frame.lines[1]).find("ordinary message 45"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[10]).find("ordinary message 54"));
    EXPECT_EQ(std::string::npos, frameText(frame).find("ordinary message 44"));
    EXPECT_EQ(std::string::npos, frameText(frame).find("ordinary message 55"));

    // Height 40: upper content capacity is 26; lines 37..62 are centered on
    // line 50 (13 before, 12 after), not capped at 11.
    options.height = 40;
    frame = composer.compose(options);
    ASSERT_EQ(40u, frame.lines.size());
    EXPECT_NE(std::string::npos, lineText(frame.lines[0]).find("Контекст"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[1]).find("ordinary message 37"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[14]).find("ERROR happened 50"));
    EXPECT_TRUE(lineHasStyle(frame.lines[14], TextStyle::SelectedHighlight));
    EXPECT_NE(std::string::npos, lineText(frame.lines[26]).find("ordinary message 62"));
    EXPECT_EQ(std::string::npos, frameText(frame).find("ordinary message 36"));
    EXPECT_EQ(std::string::npos, frameText(frame).find("ordinary message 63"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[27]).find("Найдено: 1"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[39]).find("Поиск:"));

    // Shrinking the terminal reduces the number of displayed context rows.
    options.height = 24;
    frame = composer.compose(options);
    EXPECT_EQ(std::string::npos, frameText(frame).find("ordinary message 37"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[1]).find("ordinary message 45"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[11]).find("Найдено: 1"));

    // When fewer context lines exist than fit, the remaining upper rows stay blank.
    ComposerFixture shortFixture(bigLog(5));
    ASSERT_TRUE(shortFixture.open);
    ASSERT_TRUE(shortFixture.search.apply(""));
    shortFixture.navigator.setResult(shortFixture.search.state(), shortFixture.search.count());
    ScreenComposer shortComposer(shortFixture.document, shortFixture.search, shortFixture.context,
                                 shortFixture.navigator, shortFixture.marks);
    options.width = 100;
    options.height = 30;
    frame = shortComposer.compose(options);
    ASSERT_EQ(30u, frame.lines.size());
    EXPECT_NE(std::string::npos, lineText(frame.lines[0]).find("Контекст"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[1]).find("ordinary message 1"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[5]).find("ordinary message 5"));
    for (int i = 6; i <= 16; ++i)
        EXPECT_TRUE(frame.lines[static_cast<std::size_t>(i)].empty()) << i;
    EXPECT_NE(std::string::npos, lineText(frame.lines[17]).find("Найдено: 5"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[29]).find("Поиск:"));
}

TEST(ScreenComposerTest, LowerListCentersSelectionClampsAndRecalculatesOnResize)
{
    ComposerFixture fixture(bigLog(250));
    ASSERT_TRUE(fixture.open);
    ASSERT_TRUE(fixture.search.apply("ERROR"));
    ASSERT_EQ(25u, fixture.search.count());
    fixture.navigator.setResult(fixture.search.state(), fixture.search.count());
    ScreenComposer composer(fixture.document, fixture.search, fixture.context, fixture.navigator, fixture.marks);
    ScreenOptions options;
    options.width = 100;
    options.height = 24;

    // Height 24: lower header at row 11, 11 content rows at 12..22, footer at 23.
    ScreenFrame frame = composer.compose(options);
    ASSERT_EQ(24u, frame.lines.size());
    EXPECT_NE(std::string::npos, lineText(frame.lines[11]).find("Найдено: 25"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[12]).find("ERROR happened 10"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[22]).find("ERROR happened 110"));

    // Moving down 10: with 11 visible rows, 5 before and 5 after the selection.
    for (int i = 0; i < 10; ++i)
        fixture.navigator.moveDown();
    frame = composer.compose(options);
    EXPECT_NE(std::string::npos, lineText(frame.lines[12]).find("ERROR happened 60"));
    EXPECT_TRUE(lineHasStyle(frame.lines[17], TextStyle::SelectedHighlight));
    EXPECT_NE(std::string::npos, lineText(frame.lines[17]).find("ERROR happened 110"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[22]).find("ERROR happened 160"));

    // Near the start the window clamps to index 0.
    fixture.navigator.home();
    fixture.navigator.moveDown();
    fixture.navigator.moveDown();
    frame = composer.compose(options);
    EXPECT_NE(std::string::npos, lineText(frame.lines[12]).find("ERROR happened 10"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[14]).find("ERROR happened 30"));
    EXPECT_TRUE(lineHasStyle(frame.lines[14], TextStyle::SelectedHighlight));
    EXPECT_NE(std::string::npos, lineText(frame.lines[22]).find("ERROR happened 110"));

    // At the end the window clamps to the last page with selection visible.
    fixture.navigator.end();
    frame = composer.compose(options);
    EXPECT_NE(std::string::npos, lineText(frame.lines[12]).find("ERROR happened 150"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[22]).find("ERROR happened 250"));
    EXPECT_TRUE(lineHasStyle(frame.lines[22], TextStyle::SelectedHighlight));

    // Shorter terminal at height 14 keeps the lower 11 content rows (header
    // at row 1) and shows only the selected context row in the upper area
    // without its header; centering around index 8 gives rows 3..13.
    fixture.navigator.home();
    options.height = 14;
    frame = composer.compose(options);
    ASSERT_EQ(14u, frame.lines.size());
    EXPECT_EQ(std::string::npos, lineText(frame.lines[0]).find("Контекст"));
    EXPECT_TRUE(lineHasStyle(frame.lines[0], TextStyle::Selected) ||
                lineHasStyle(frame.lines[0], TextStyle::SelectedHighlight));
    EXPECT_NE(std::string::npos, lineText(frame.lines[1]).find("Найдено: 25"));
    for (int i = 0; i < 8; ++i)
        fixture.navigator.moveDown();
    frame = composer.compose(options);
    EXPECT_NE(std::string::npos, lineText(frame.lines[0]).find("ERROR happened 90"));
    EXPECT_TRUE(lineHasStyle(frame.lines[7], TextStyle::SelectedHighlight));
    EXPECT_NE(std::string::npos, lineText(frame.lines[2]).find("ERROR happened 40"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[7]).find("ERROR happened 90"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[12]).find("ERROR happened 140"));

    // Taller terminal again: lower area returns to 11 content rows and the
    // same selection is re-centered (5 before, 5 after).
    options.height = 24;
    frame = composer.compose(options);
    EXPECT_NE(std::string::npos, lineText(frame.lines[12]).find("ERROR happened 40"));
    EXPECT_TRUE(lineHasStyle(frame.lines[17], TextStyle::SelectedHighlight));
    EXPECT_NE(std::string::npos, lineText(frame.lines[17]).find("ERROR happened 90"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[22]).find("ERROR happened 140"));

    // AllLines mode centers the selected physical line the same way.
    ASSERT_TRUE(fixture.search.apply(""));
    fixture.navigator.setResult(fixture.search.state(), fixture.search.count());
    frame = composer.compose(options);
    EXPECT_NE(std::string::npos, lineText(frame.lines[12]).find("ordinary message 1"));
    for (int i = 0; i < 10; ++i)
        fixture.navigator.moveDown();
    frame = composer.compose(options);
    EXPECT_NE(std::string::npos, lineText(frame.lines[12]).find("ordinary message 6"));
    EXPECT_TRUE(lineHasStyle(frame.lines[17], TextStyle::Selected));
    EXPECT_NE(std::string::npos, lineText(frame.lines[17]).find("ordinary message 11"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[22]).find("ordinary message 16"));

    // Fewer matches than the viewport: all matches stay at the top, rest blank.
    ASSERT_TRUE(fixture.search.apply("ERROR happened 250$"));
    fixture.navigator.setResult(fixture.search.state(), fixture.search.count());
    frame = composer.compose(options);
    EXPECT_NE(std::string::npos, lineText(frame.lines[11]).find("Найдено: 1"));
    EXPECT_NE(std::string::npos, lineText(frame.lines[12]).find("ERROR happened 250"));
    EXPECT_TRUE(lineHasStyle(frame.lines[12], TextStyle::SelectedHighlight));
    for (int i = 13; i <= 22; ++i)
        EXPECT_TRUE(frame.lines[static_cast<std::size_t>(i)].empty()) << i;
    EXPECT_EQ(0u, fixture.navigator.scrollOffset());

    // No selection: Empty state keeps scroll at zero and shows the message.
    ASSERT_TRUE(fixture.search.apply("no-such-pattern"));
    fixture.navigator.setResult(fixture.search.state(), fixture.search.count());
    frame = composer.compose(options);
    EXPECT_NE(std::string::npos, lineText(frame.lines[12]).find("Нет совпадений"));
    EXPECT_EQ(0u, fixture.navigator.scrollOffset());
}

TEST(ScreenComposerTest, InitialNoneFrameHasNoFileDataAndFooterHint)
{
    ComposerFixture fixture(bigLog(100));
    ASSERT_TRUE(fixture.open);
    ScreenComposer composer(fixture.document, fixture.search, fixture.context, fixture.navigator, fixture.marks);
    ScreenOptions options;
    options.width = 80;
    options.height = 24;
    const ScreenFrame frame = composer.compose(options);
    EXPECT_EQ(80, frame.width);
    EXPECT_EQ(24, frame.height);
    ASSERT_EQ(24u, frame.lines.size());
    for (int i = 0; i < 23; ++i)
        EXPECT_TRUE(frame.lines[static_cast<std::size_t>(i)].empty());
    const std::string footer = lineText(frame.lines.back());
    EXPECT_NE(std::string::npos, footer.find("/"));
    EXPECT_NE(std::string::npos, footer.find("q"));
    EXPECT_NE(std::string::npos, footer.find("все потоки"));
    const std::string all = frameText(frame);
    EXPECT_EQ(std::string::npos, all.find("ERROR happened"));
    EXPECT_EQ(std::string::npos, all.find("ordinary message"));
    // Opening and rendering an empty screen never parses log lines.
    EXPECT_EQ(0u, fixture.document.parseCount());
    EXPECT_FALSE(fixture.threadIndex.built());
    EXPECT_TRUE(composer.compose(options).lines.size() == 24u);

    // Early-return None frames preserve the requested offset rather than
    // resetting it in App::render.
    ScreenOptions offsetOptions = options;
    offsetOptions.textScrollOffset = 7;
    const ScreenFrame offsetFrame = composer.compose(offsetOptions);
    EXPECT_EQ(7, offsetFrame.textScrollOffset);
    EXPECT_EQ(7, offsetFrame.maxTextScrollOffset);
}

TEST(ScreenComposerTest, ComposesBothAreasHighlightingHeadersAndFooter)
{
    ComposerFixture fixture(bigLog(100));
    ASSERT_TRUE(fixture.open);
    ASSERT_TRUE(fixture.search.apply("ERROR"));
    fixture.search.setMarks(&fixture.marks);
    fixture.navigator.setResult(fixture.search.state(), fixture.search.count());
    ScreenComposer composer(fixture.document, fixture.search, fixture.context, fixture.navigator, fixture.marks);
    ScreenOptions options;
    options.width = 100;
    options.height = 24;
    const ScreenFrame frame = composer.compose(options);
    ASSERT_EQ(24u, frame.lines.size());
    const std::string text = frameText(frame);
    EXPECT_NE(std::string::npos, text.find("Контекст (все потоки)"));
    EXPECT_NE(std::string::npos, text.find("Найдено: 10"));
    EXPECT_NE(std::string::npos, text.find("Поиск: ERROR"));
    EXPECT_NE(std::string::npos, text.find("все потоки"));
    EXPECT_TRUE(hasStyleInFrame(frame, TextStyle::Header));
    EXPECT_TRUE(hasStyleInFrame(frame, TextStyle::Highlight));
    EXPECT_TRUE(hasStyleInFrame(frame, TextStyle::SelectedHighlight));
    EXPECT_NE(std::string::npos, text.find("ERROR happened 10"));
    // Highlight appears in both the upper context and the lower match list.
    int linesWithHighlight = 0;
    int linesWithSelectedHighlight = 0;
    for (const auto &line : frame.lines)
    {
        if (lineHasStyle(line, TextStyle::Highlight))
            ++linesWithHighlight;
        if (lineHasStyle(line, TextStyle::SelectedHighlight))
            ++linesWithSelectedHighlight;
    }
    EXPECT_GE(linesWithHighlight, 2);
    EXPECT_GE(linesWithSelectedHighlight, 2);
    // Only visible rows are parsed, not the whole file: 10 visible context rows
    // plus 10 match rows, of which the selected match is present in both areas.
    EXPECT_EQ(19u, fixture.document.parseCount());
    EXPECT_FALSE(fixture.threadIndex.built());
}

TEST(ScreenComposerTest, EmptyResultEmptyFileAndAllLinesNoHighlight)
{
    ComposerFixture fixture(bigLog(10));
    ASSERT_TRUE(fixture.open);
    ScreenComposer composer(fixture.document, fixture.search, fixture.context, fixture.navigator, fixture.marks);
    ScreenOptions options;
    options.width = 120;
    options.height = 20;

    ASSERT_TRUE(fixture.search.apply("no-such-pattern"));
    fixture.navigator.setResult(fixture.search.state(), fixture.search.count());
    ScreenFrame frame = composer.compose(options);
    const std::string emptyText = frameText(frame);
    EXPECT_NE(std::string::npos, emptyText.find("Нет совпадений"));
    EXPECT_NE(std::string::npos, emptyText.find("Найдено: 0"));
    EXPECT_NE(std::string::npos, emptyText.find("Поиск: no-such-pattern"));
    EXPECT_FALSE(hasStyleInFrame(frame, TextStyle::Highlight));
    EXPECT_EQ(0u, fixture.document.parseCount());

    ASSERT_TRUE(fixture.search.apply(""));
    fixture.navigator.setResult(fixture.search.state(), fixture.search.count());
    frame = composer.compose(options);
    const std::string allText = frameText(frame);
    EXPECT_NE(std::string::npos, allText.find("Найдено: 10"));
    EXPECT_NE(std::string::npos, allText.find("ordinary message 1"));
    EXPECT_FALSE(hasStyleInFrame(frame, TextStyle::Highlight));
    EXPECT_FALSE(hasStyleInFrame(frame, TextStyle::SelectedHighlight));

    TempFile emptyFile("", "emptycomposer");
    LogDocument emptyDoc;
    ASSERT_TRUE(emptyDoc.open(emptyFile.path(), FormatConfig::defaultConfig(), false));
    ThreadIndex emptyIndex(emptyDoc);
    ContextBuilder emptyContext(emptyDoc, emptyIndex);
    GroupMarks emptyMarks;
    SearchController emptySearch;
    emptySearch.setDocument(&emptyDoc);
    Navigator emptyNavigator;
    ScreenComposer emptyComposer(emptyDoc, emptySearch, emptyContext, emptyNavigator, emptyMarks);
    ASSERT_TRUE(emptySearch.apply(""));
    emptyNavigator.setResult(emptySearch.state(), emptySearch.count());
    const ScreenFrame emptyFrame = emptyComposer.compose(options);
    const std::string fileText = frameText(emptyFrame);
    EXPECT_NE(std::string::npos, fileText.find("Файл пуст"));
    EXPECT_NE(std::string::npos, fileText.find("Найдено: 0"));

    // A non-empty file with no included lines is not an empty file.
    TempFile filteredFile("header only\nanother non-format line\n", "filteredcomposer");
    FormatConfig filteredConfig = FormatConfig::defaultConfig();
    filteredConfig.includeNonFormatLines = false;
    LogDocument filteredDoc;
    ASSERT_TRUE(filteredDoc.open(filteredFile.path(), filteredConfig, false));
    EXPECT_EQ(0u, filteredDoc.includedCount());
    EXPECT_EQ(2u, filteredDoc.physicalLineCount());
    ThreadIndex filteredIndex(filteredDoc);
    ContextBuilder filteredContext(filteredDoc, filteredIndex);
    GroupMarks filteredMarks;
    SearchController filteredSearch;
    filteredSearch.setDocument(&filteredDoc);
    Navigator filteredNavigator;
    ScreenComposer filteredComposer(filteredDoc, filteredSearch, filteredContext, filteredNavigator, filteredMarks);
    ASSERT_TRUE(filteredSearch.apply(""));
    filteredNavigator.setResult(filteredSearch.state(), filteredSearch.count());
    const ScreenFrame filteredFrame = filteredComposer.compose(options);
    const std::string filteredText = frameText(filteredFrame);
    EXPECT_NE(std::string::npos, filteredText.find("Нет совпадений"));
    EXPECT_EQ(std::string::npos, filteredText.find("Файл пуст"));
    EXPECT_NE(std::string::npos, filteredText.find("Найдено: 0"));
}

TEST(ScreenComposerTest, LowerHeaderFillsWidthAndUpperHeaderHasNoLine)
{
    ComposerFixture fixture(bigLog(100));
    ASSERT_TRUE(fixture.open);
    ASSERT_TRUE(fixture.search.apply("ERROR"));
    ASSERT_EQ(10u, fixture.search.count());
    fixture.navigator.setResult(fixture.search.state(), fixture.search.count());
    ScreenComposer composer(fixture.document, fixture.search, fixture.context, fixture.navigator, fixture.marks);
    ScreenOptions options;
    options.width = 80;
    options.height = 24;

    // Upper header «Контекст (...)» stays plain, without a separator line.
    ScreenFrame frame = composer.compose(options);
    ASSERT_EQ(24u, frame.lines.size());
    EXPECT_EQ("Контекст (все потоки)", lineText(frame.lines[0]));
    EXPECT_EQ(21, textColumns(lineText(frame.lines[0])));
    ASSERT_FALSE(frame.lines[0].empty());
    for (const auto &segment : frame.lines[0])
    {
        EXPECT_EQ(TextStyle::Header, segment.style);
        EXPECT_TRUE(segment.text.find('-') == std::string::npos);
    }

    // Full-width separator line: «Найдено: 10» (11 columns) + space + 68 dashes.
    const std::string header = lineText(frame.lines[11]);
    EXPECT_EQ("Найдено: 10 " + std::string(68, '-'), header);
    EXPECT_EQ(80, textColumns(header));
    ASSERT_FALSE(frame.lines[11].empty());
    for (const auto &segment : frame.lines[11])
    {
        EXPECT_EQ(TextStyle::Header, segment.style);
        EXPECT_FALSE(segment.text.empty());
    }

    // Narrow terminals keep the full header text and shorten the line.
    options.width = 20;
    frame = composer.compose(options);
    EXPECT_EQ("Найдено: 10 " + std::string(8, '-'), lineText(frame.lines[11]));
    EXPECT_EQ(20, textColumns(lineText(frame.lines[11])));
    options.width = 15;
    frame = composer.compose(options);
    EXPECT_EQ("Найдено: 10 " + std::string(3, '-'), lineText(frame.lines[11]));
    EXPECT_EQ(15, textColumns(lineText(frame.lines[11])));

    // One or zero spare columns: header text only, no space and no line.
    options.width = 12;
    frame = composer.compose(options);
    EXPECT_EQ("Найдено: 10", lineText(frame.lines[11]));
    EXPECT_EQ(11, textColumns(lineText(frame.lines[11])));
    options.width = 11;
    frame = composer.compose(options);
    EXPECT_EQ("Найдено: 10", lineText(frame.lines[11]));
    options.width = 10;
    frame = composer.compose(options);
    EXPECT_EQ("Найдено: 1", lineText(frame.lines[11]));
}

TEST(ScreenComposerTest, LowerHeaderLineFollowsAreaVisibility)
{
    ComposerFixture fixture(bigLog(100));
    ASSERT_TRUE(fixture.open);
    ASSERT_TRUE(fixture.search.apply("ERROR"));
    ASSERT_EQ(10u, fixture.search.count());
    fixture.navigator.setResult(fixture.search.state(), fixture.search.count());
    ScreenComposer composer(fixture.document, fixture.search, fixture.context, fixture.navigator, fixture.marks);
    ScreenOptions options;
    options.width = 80;
    options.height = 24;

    // Height 14: lower header keeps its line at row 1, upper area has no header.
    options.height = 14;
    ScreenFrame frame = composer.compose(options);
    ASSERT_EQ(14u, frame.lines.size());
    EXPECT_EQ("Найдено: 10 " + std::string(68, '-'), lineText(frame.lines[1]));
    EXPECT_EQ(80, textColumns(lineText(frame.lines[1])));
    EXPECT_EQ(std::string::npos, lineText(frame.lines[0]).find("Контекст"));

    // Height 3: no headers and no separator line anywhere.
    options.height = 3;
    frame = composer.compose(options);
    ASSERT_EQ(3u, frame.lines.size());
    const std::string smallText = frameText(frame);
    EXPECT_EQ(std::string::npos, smallText.find("Найдено:"));
    EXPECT_EQ(std::string::npos, smallText.find("Контекст"));
    for (const auto &line : frame.lines)
        EXPECT_EQ(std::string::npos, lineText(line).find('-')) << lineText(line);

    // Empty results: header «Найдено: 0» with line above the message.
    options.width = 120;
    options.height = 20;
    ASSERT_TRUE(fixture.search.apply("no-such-pattern"));
    fixture.navigator.setResult(fixture.search.state(), fixture.search.count());
    frame = composer.compose(options);
    std::size_t emptyHeaderRow = frame.lines.size();
    for (std::size_t i = 0; i < frame.lines.size(); ++i)
    {
        if (lineText(frame.lines[i]).find("Найдено: 0") != std::string::npos)
        {
            emptyHeaderRow = i;
            break;
        }
    }
    ASSERT_LT(emptyHeaderRow, frame.lines.size());
    EXPECT_EQ("Найдено: 0 " + std::string(109, '-'), lineText(frame.lines[emptyHeaderRow]));
    EXPECT_EQ(120, textColumns(lineText(frame.lines[emptyHeaderRow])));
    ASSERT_LT(emptyHeaderRow + 1, frame.lines.size());
    EXPECT_NE(std::string::npos, lineText(frame.lines[emptyHeaderRow + 1]).find("Нет совпадений"));

    // Empty file: header «Найдено: 0» with line above «Файл пуст».
    ComposerFixture emptyFixture("");
    ASSERT_TRUE(emptyFixture.open);
    ASSERT_TRUE(emptyFixture.search.apply(""));
    emptyFixture.navigator.setResult(emptyFixture.search.state(), emptyFixture.search.count());
    ScreenComposer emptyComposer(emptyFixture.document, emptyFixture.search, emptyFixture.context,
                                 emptyFixture.navigator, emptyFixture.marks);
    const ScreenFrame emptyFrame = emptyComposer.compose(options);
    std::size_t fileHeaderRow = emptyFrame.lines.size();
    for (std::size_t i = 0; i < emptyFrame.lines.size(); ++i)
    {
        if (lineText(emptyFrame.lines[i]).find("Найдено: 0") != std::string::npos)
        {
            fileHeaderRow = i;
            break;
        }
    }
    ASSERT_LT(fileHeaderRow, emptyFrame.lines.size());
    EXPECT_EQ("Найдено: 0 " + std::string(109, '-'), lineText(emptyFrame.lines[fileHeaderRow]));
    EXPECT_EQ(120, textColumns(lineText(emptyFrame.lines[fileHeaderRow])));
    ASSERT_LT(fileHeaderRow + 1, emptyFrame.lines.size());
    EXPECT_NE(std::string::npos, lineText(emptyFrame.lines[fileHeaderRow + 1]).find("Файл пуст"));

    // Before a search is applied (None): no header and no separator line.
    ComposerFixture noneFixture(bigLog(100));
    ASSERT_TRUE(noneFixture.open);
    ScreenComposer noneComposer(noneFixture.document, noneFixture.search, noneFixture.context, noneFixture.navigator,
                                noneFixture.marks);
    ScreenOptions noneOptions;
    noneOptions.width = 80;
    noneOptions.height = 24;
    const ScreenFrame noneFrame = noneComposer.compose(noneOptions);
    ASSERT_EQ(24u, noneFrame.lines.size());
    for (int i = 0; i < 23; ++i)
        EXPECT_TRUE(noneFrame.lines[static_cast<std::size_t>(i)].empty()) << i;
    const std::string noneText = frameText(noneFrame);
    EXPECT_EQ(std::string::npos, noneText.find("Найдено:"));
    for (const auto &line : noneFrame.lines)
        EXPECT_EQ(std::string::npos, lineText(line).find('-')) << lineText(line);
}

TEST(ScreenComposerTest, InvalidRegexKeepsPreviousHighlightAndShowsError)
{
    ComposerFixture fixture(bigLog(20));
    ASSERT_TRUE(fixture.open);
    ASSERT_TRUE(fixture.search.apply("ERROR"));
    fixture.navigator.setResult(fixture.search.state(), fixture.search.count());
    ScreenComposer composer(fixture.document, fixture.search, fixture.context, fixture.navigator, fixture.marks);
    ScreenOptions options;
    options.width = 100;
    options.height = 24;
    const ScreenFrame before = composer.compose(options);
    EXPECT_TRUE(hasStyleInFrame(before, TextStyle::Highlight));
    const std::uint64_t selectionBefore = fixture.navigator.selection();

    EXPECT_FALSE(fixture.search.apply("["));
    options.inputMode = false;
    const ScreenFrame after = composer.compose(options);
    EXPECT_TRUE(hasStyleInFrame(after, TextStyle::Highlight));
    EXPECT_TRUE(hasStyleInFrame(after, TextStyle::SelectedHighlight));
    EXPECT_TRUE(hasStyleInFrame(after, TextStyle::Error));
    EXPECT_EQ(selectionBefore, fixture.navigator.selection());
    const std::string afterText = frameText(after);
    EXPECT_NE(std::string::npos, afterText.find("Поиск: ERROR"));
    EXPECT_NE(std::string::npos, afterText.find("Ошибка регулярного выражения"));
}

TEST(ScreenComposerTest, InputModeStatusAndMarksAreRendered)
{
    ComposerFixture fixture(bigLog(30));
    ASSERT_TRUE(fixture.open);
    ASSERT_TRUE(fixture.search.apply("ERROR"));
    fixture.search.setMarks(&fixture.marks);
    fixture.navigator.setResult(fixture.search.state(), fixture.search.count());
    const LineView selected = fixture.search.lineAt(0);
    fixture.marks.toggle(selected, fixture.context.build(selected, ContextMode::AllThreads));
    ScreenComposer composer(fixture.document, fixture.search, fixture.context, fixture.navigator, fixture.marks);
    ScreenOptions options;
    options.width = 100;
    options.height = 24;
    const ScreenFrame frame = composer.compose(options);
    const std::string text = frameText(frame);
    EXPECT_NE(std::string::npos, text.find("Контекст (все потоки) *"));
    bool hasMark = false;
    for (const auto &line : frame.lines)
        if (lineHasStyle(line, TextStyle::Mark, "*"))
            hasMark = true;
    EXPECT_TRUE(hasMark);

    options.inputMode = true;
    options.inputBuffer = "abc";
    options.statusMessage = "Скопировано строк: 5";
    options.statusIsError = false;
    const ScreenFrame inputFrame = composer.compose(options);
    const std::string footer = lineText(inputFrame.lines.back());
    EXPECT_EQ('/', footer[0]);
    EXPECT_NE(std::string::npos, footer.find("/abc"));
    EXPECT_NE(std::string::npos, footer.find("Скопировано строк: 5"));
    EXPECT_TRUE(lineHasStyle(inputFrame.lines.back(), TextStyle::Status));
    EXPECT_FALSE(hasStyleInFrame(inputFrame, TextStyle::Error));

    options.statusMessage = "Ошибка буфера обмена: fail";
    options.statusIsError = true;
    const ScreenFrame errorFrame = composer.compose(options);
    EXPECT_TRUE(lineHasStyle(errorFrame.lines.back(), TextStyle::Error));
    EXPECT_NE(std::string::npos, lineText(errorFrame.lines.back()).find("Ошибка буфера обмена: fail"));

    options.inputMode = false;
    options.statusMessage.clear();
    options.statusIsError = false;
    options.contextMode = ContextMode::SameThread;
    const ScreenFrame threadFrame = composer.compose(options);
    const std::string threadText = frameText(threadFrame);
    EXPECT_NE(std::string::npos, threadText.find("поток выделенной строки"));
    EXPECT_TRUE(fixture.threadIndex.built());
}

TEST(ScreenComposerTest, SmallTerminalKeepsSelectedContextLineVisibleAndFooterLast)
{
    ComposerFixture fixture(bigLog(30));
    ASSERT_TRUE(fixture.open);
    ASSERT_TRUE(fixture.search.apply("ERROR"));
    fixture.navigator.setResult(fixture.search.state(), fixture.search.count());
    fixture.navigator.end();
    ScreenComposer composer(fixture.document, fixture.search, fixture.context, fixture.navigator, fixture.marks);
    for (int height : {10, 6, 4, 3, 2, 1})
    {
        ScreenOptions options;
        options.width = 50;
        options.height = height;
        const ScreenFrame frame = composer.compose(options);
        ASSERT_EQ(static_cast<std::size_t>(height), frame.lines.size());
        const std::string footer = lineText(frame.lines.back());
        EXPECT_NE(std::string::npos, footer.find("Поиск: ERROR"));
        for (const auto &line : frame.lines)
            EXPECT_LE(textColumns(lineText(line)), 50);
        int selectedRows = 0;
        for (const auto &line : frame.lines)
        {
            if (lineHasStyle(line, TextStyle::Selected) || lineHasStyle(line, TextStyle::SelectedHighlight))
                ++selectedRows;
        }
        if (height >= 3)
        {
            // Selected line is visible both in the upper context and in the lower match list.
            EXPECT_GE(selectedRows, 2) << "height " << height;
        }
        else if (height == 2)
        {
            // Only the upper context row fits besides the search line.
            EXPECT_EQ(1, selectedRows) << "height " << height;
        }
        else
        {
            EXPECT_EQ(0, selectedRows) << "height " << height;
        }
        if (height == 3)
        {
            const std::string text = frameText(frame);
            EXPECT_EQ(std::string::npos, text.find("Контекст"));
            EXPECT_EQ(std::string::npos, text.find("Найдено:"));
        }
    }
    // Resizing keeps selection and recomputes layout.
    const std::uint64_t selection = fixture.navigator.selection();
    ScreenOptions options;
    options.width = 40;
    options.height = 12;
    composer.compose(options);
    EXPECT_EQ(selection, fixture.navigator.selection());
    options.width = 120;
    options.height = 30;
    const ScreenFrame resized = composer.compose(options);
    EXPECT_EQ(120, resized.width);
    EXPECT_EQ(30, resized.height);
    ASSERT_EQ(30u, resized.lines.size());
}

TEST(ScreenComposerTest, MarkedGroupSnapshotDoesNotChangeWithContextMode)
{
    ComposerFixture fixture(bigLog(30));
    ASSERT_TRUE(fixture.open);
    ASSERT_TRUE(fixture.search.apply("ERROR"));
    fixture.search.setMarks(&fixture.marks);
    fixture.navigator.setResult(fixture.search.state(), fixture.search.count());
    const LineView first = fixture.search.lineAt(0);
    const LineView second = fixture.search.lineAt(1);
    fixture.marks.toggle(first, fixture.context.build(first, ContextMode::AllThreads));
    fixture.marks.toggle(second, fixture.context.build(second, ContextMode::SameThread));
    const std::vector<MarkedGroup> groups = fixture.marks.groupsInFileOrder();
    ASSERT_EQ(2u, groups.size());
    EXPECT_EQ(11u, groups[0].lines.size());
    EXPECT_EQ(9u, groups[1].lines.size());
    for (const auto &line : groups[1].lines)
    {
        const ParsedLine parsed = fixture.document.parseLine(line.line);
        ASSERT_TRUE(parsed.formatted);
        EXPECT_EQ(3u, parsed.threadId);
    }
    EXPECT_NE(std::string::npos, CopyTextBuilder::buildGroups(fixture.document, groups).find("-----"));
}
