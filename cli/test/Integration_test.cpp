#include <cli/App.hpp>
#include <cli/Clipboard.hpp>
#include <cli/CopyTextBuilder.hpp>
#include <cli/JsonConfigLoader.hpp>
#include <cli/LineFormatter.hpp>
#include <cli/LogDocument.hpp>
#include <cli/TableView.hpp>
#include <cli/Terminal.hpp>

#include <gtest/gtest.h>

#include <cstdio>
#include <deque>
#include <string>
#include <vector>

#include "TestUtil.hpp"

using namespace parserlog::native::cli;
using parserlog::native::cli::test::TempDir;
using parserlog::native::cli::test::TempFile;

namespace {

std::string tabLine(const std::string &time, int thread, const std::string &type, const std::string &message)
{
    return time + "\t0x" + std::to_string(thread) + "\t" + type + "\tcomp\t" + message;
}

std::string pipedLine(const std::string &time, const std::string &type, const std::string &thread,
                      const std::string &message)
{
    return time + "|" + type + "|" + thread + "|comp|" + message;
}

const char *kCustomConfig = R"({
  "separator": "|",
  "time_format": "%H:%M:%S",
  "thread_prefix": "T",
  "thread_base": 10,
  "include_non_format_lines": false,
  "fields": [
    { "role": "time" },
    { "role": "type" },
    { "role": "thread" },
    { "role": "component", "optional": true },
    { "role": "message", "greedy": true }
  ]
})";

const char *kDiscoveredConfig = R"({
  "separator": ";",
  "time_format": "%H:%M:%S",
  "thread_prefix": "#",
  "thread_base": 10,
  "include_non_format_lines": true,
  "fields": [
    { "role": "time" },
    { "role": "thread" },
    { "role": "type" },
    { "role": "component", "optional": true },
    { "role": "message", "greedy": true }
  ]
})";

class FakeTerminal : public Terminal
{
public:
    void begin() override {}
    void end() override {}
    TerminalSize size() const override { return currentSize; }
    bool readKey(KeyEvent &event) override
    {
        if (keys.empty())
            return false;
        event = keys.front();
        keys.pop_front();
        return true;
    }
    void draw(const ScreenFrame &frame) override { lastFrame = frame; }

    TerminalSize currentSize{140, 26};
    std::deque<KeyEvent> keys;
    ScreenFrame lastFrame;
};

KeyEvent charEvent(const std::string &text)
{
    KeyEvent event;
    event.key = Key::Char;
    event.text = text;
    return event;
}

void press(App &app, Key key)
{
    KeyEvent event;
    event.key = key;
    app.handleKey(event);
}

void type(App &app, const std::string &text)
{
    for (char c : text)
        app.handleKey(charEvent(std::string(1, c)));
}

void applyPattern(App &app, const std::string &pattern)
{
    press(app, Key::ShiftSlash);
    type(app, pattern);
    press(app, Key::Enter);
}

std::string framePlain(const ScreenFrame &frame)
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

bool frameHasStyle(const ScreenFrame &frame, TextStyle style)
{
    for (const auto &line : frame.lines)
        for (const auto &segment : line)
            if (segment.style == style && !segment.text.empty())
                return true;
    return false;
}

std::size_t countStyledSegments(const StyledLine &line, TextStyle style)
{
    std::size_t count = 0;
    for (const auto &segment : line)
    {
        if (segment.style == style)
            ++count;
    }
    return count;
}

std::vector<std::uint64_t> physicalNumbers(const std::vector<ContextLine> &lines)
{
    std::vector<std::uint64_t> result;
    for (const auto &line : lines)
        result.push_back(line.line.lineNumber);
    return result;
}

std::string expectedRawLines(const LogDocument &document, const std::vector<std::uint64_t> &physicalLines)
{
    const std::string sep = CopyTextBuilder::lineSeparator();
    std::string result;
    for (std::size_t i = 0; i < physicalLines.size(); ++i)
    {
        if (i > 0)
            result += sep;
        result += document.rawText(document.lineAtPhysical(physicalLines[i]));
    }
    return result;
}

std::string expectedRawRange(const LogDocument &document, std::uint64_t from, std::uint64_t to)
{
    const std::string sep = CopyTextBuilder::lineSeparator();
    std::string result;
    for (std::uint64_t i = from; i <= to; ++i)
    {
        if (i > from)
            result += sep;
        result += document.rawText(document.lineAtPhysical(i));
    }
    return result;
}

} // namespace

TEST(IntegrationTest, BuiltinConfigEndToEndScenario)
{
    // Physical lines 1 and 5 and 17 are non-format lines.
    const std::string content =
        "preamble raw line\n" +
        tabLine("12:00:02", 1, "INFO", "ordinary message 2") + "\n" +
        tabLine("12:00:03", 2, "WARN", "ERROR multi ERROR match 3") + "\n" +
        tabLine("12:00:04", 3, "INFO", "ordinary message 4") + "\n" +
        "separator non-format\n" +
        tabLine("12:00:06", 1, "WARN", "ERROR hit 6") + "\n" +
        tabLine("12:00:07", 2, "INFO", "ordinary message 7") + "\n" +
        tabLine("12:00:08", 3, "INFO", "ordinary message 8") + "\n" +
        tabLine("12:00:09", 1, "INFO", "ordinary message 9") + "\n" +
        tabLine("12:00:10", 2, "WARN", "ERROR hit 10") + "\n" +
        tabLine("12:00:11", 3, "INFO", "ordinary message 11") + "\n" +
        tabLine("12:00:12", 1, "INFO", "ordinary message 12") + "\n" +
        tabLine("12:00:13", 2, "INFO", "ordinary message 13") + "\n" +
        tabLine("12:00:14", 3, "WARN", "ERROR hit 14") + "\n" +
        tabLine("12:00:15", 1, "INFO", "ordinary message 15") + "\n" +
        tabLine("12:00:16", 2, "INFO", "ordinary message 16") + "\n" +
        "trailer non-format\n" +
        tabLine("12:00:18", 3, "INFO", "ordinary message 18") + "\n" +
        tabLine("12:00:19", 1, "INFO", "ordinary message 19") + "\n" +
        tabLine("12:00:20", 2, "INFO", "ordinary message 20") + "\n" +
        tabLine("12:00:21", 3, "WARN", "ERROR hit 21") + "\n";

    TempDir exeDir("integration_builtin_exe");
    const FormatConfig config = resolveConfig("", false, exeDir.path());
    EXPECT_EQ("\t", config.separator);
    EXPECT_TRUE(config.includeNonFormatLines);

    TempFile file(content, "integration_builtin");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), config, false));
    EXPECT_EQ(21u, document.physicalLineCount());
    EXPECT_EQ(21u, document.includedCount());
    EXPECT_FALSE(document.lineMap().isFiltered());
    EXPECT_EQ(0u, document.parseCount());

    FakeTerminal terminal;
    FakeClipboard clipboard;
    App app(document, terminal, clipboard);

    // 1. Initial screen is empty and does not show or parse file lines.
    app.render();
    EXPECT_EQ(SearchState::None, app.search().state());
    ASSERT_EQ(26u, app.lastFrame().lines.size());
    for (std::size_t i = 0; i + 1 < app.lastFrame().lines.size(); ++i)
        EXPECT_TRUE(app.lastFrame().lines[i].empty());
    EXPECT_NE(std::string::npos, TableView::plainText(app.lastFrame().lines.back()).find("Введите /"));
    EXPECT_EQ(std::string::npos, framePlain(app.lastFrame()).find("preamble raw line"));
    EXPECT_EQ(std::string::npos, framePlain(app.lastFrame()).find("ERROR"));
    EXPECT_EQ(0u, document.parseCount());

    // 2. Empty template shows all lines including non-format ones without highlight.
    applyPattern(app, "");
    app.render();
    EXPECT_EQ(SearchState::AllLines, app.search().state());
    EXPECT_EQ(21u, app.search().count());
    EXPECT_TRUE(app.search().activeMatcher() == nullptr);
    EXPECT_EQ(1u, app.search().lineAt(0).lineNumber);
    EXPECT_FALSE(frameHasStyle(app.lastFrame(), TextStyle::Highlight));
    EXPECT_FALSE(frameHasStyle(app.lastFrame(), TextStyle::SelectedHighlight));
    const std::string allLinesFrame = framePlain(app.lastFrame());
    EXPECT_NE(std::string::npos, allLinesFrame.find("preamble raw line"));
    EXPECT_NE(std::string::npos, allLinesFrame.find("separator non-format"));

    // Non-format rows render number and source text with all other columns empty.
    const LineFormatter formatter(document);
    const LineCells preambleCells = formatter.cellsFor(document.lineAtPhysical(1));
    EXPECT_FALSE(preambleCells.formatted);
    EXPECT_TRUE(preambleCells.time.empty());
    EXPECT_TRUE(preambleCells.thread.empty());
    EXPECT_TRUE(preambleCells.type.empty());
    EXPECT_TRUE(preambleCells.component.empty());
    EXPECT_EQ("preamble raw line", preambleCells.text);
    bool foundPreambleRow = false;
    for (const auto &line : app.lastFrame().lines)
    {
        const std::string text = TableView::plainText(line);
        if (text.find("preamble raw line") == std::string::npos)
            continue;
        foundPreambleRow = true;
        const std::string prefix = text.substr(0, text.find("preamble raw line"));
        // Number and padding only: no time, thread, type or component text.
        for (char c : prefix)
            EXPECT_TRUE(c == ' ' || (c >= '0' && c <= '9')) << "unexpected column text: " << prefix;
    }
    EXPECT_TRUE(foundPreambleRow);

    // 3. Regex search: matches, navigation and highlight in both panes.
    applyPattern(app, "ERROR");
    EXPECT_EQ(SearchState::Matches, app.search().state());
    EXPECT_EQ("ERROR", app.search().pattern());
    ASSERT_EQ(5u, app.search().count());
    const std::vector<std::uint64_t> expectedMatches = {3, 6, 10, 14, 21};
    for (std::size_t i = 0; i < expectedMatches.size(); ++i)
        EXPECT_EQ(expectedMatches[i], app.search().lineAt(i).lineNumber);
    app.render();
    EXPECT_TRUE(frameHasStyle(app.lastFrame(), TextStyle::Highlight));
    EXPECT_TRUE(frameHasStyle(app.lastFrame(), TextStyle::SelectedHighlight));
    std::string searchFrame = framePlain(app.lastFrame());
    EXPECT_NE(std::string::npos, searchFrame.find("Контекст (все потоки)"));
    EXPECT_NE(std::string::npos, searchFrame.find("Найдено: 5"));
    EXPECT_NE(std::string::npos, searchFrame.find("ordinary message 2"));
    EXPECT_NE(std::string::npos, searchFrame.find("ordinary message 8"));

    // Both the top context row and the bottom list row of the selected line
    // show two highlight segments for the two matches in "ERROR multi ERROR match 3".
    int rowsWithTwoSelectedHighlights = 0;
    for (const auto &line : app.lastFrame().lines)
    {
        if (TableView::plainText(line).find("ERROR multi ERROR match 3") != std::string::npos &&
            countStyledSegments(line, TextStyle::SelectedHighlight) == 2)
            ++rowsWithTwoSelectedHighlights;
    }
    EXPECT_EQ(2, rowsWithTwoSelectedHighlights);
    // Neighbor line without pattern has no highlight segments.
    for (const auto &line : app.lastFrame().lines)
    {
        if (TableView::plainText(line).find("ordinary message 2") != std::string::npos)
            EXPECT_EQ(0u, countStyledSegments(line, TextStyle::Highlight));
    }
    // Unselected match in the lower list is highlighted with the regular style.
    bool foundLowerHighlight = false;
    for (const auto &line : app.lastFrame().lines)
    {
        if (TableView::plainText(line).find("ERROR hit 6") != std::string::npos)
        {
            EXPECT_EQ(1u, countStyledSegments(line, TextStyle::Highlight));
            EXPECT_EQ(0u, countStyledSegments(line, TextStyle::SelectedHighlight));
            foundLowerHighlight = true;
        }
    }
    EXPECT_TRUE(foundLowerHighlight);

    // Invalid regex keeps the previous results, selection and highlight.
    const SearchMatcher *previousMatcher = app.search().activeMatcher();
    press(app, Key::ShiftSlash);
    type(app, "[");
    press(app, Key::Enter);
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_EQ(SearchState::Matches, app.search().state());
    EXPECT_EQ("ERROR", app.search().pattern());
    EXPECT_FALSE(app.search().error().empty());
    EXPECT_EQ(previousMatcher, app.search().activeMatcher());
    EXPECT_EQ(0u, app.navigator().selection());
    app.render();
    EXPECT_TRUE(frameHasStyle(app.lastFrame(), TextStyle::SelectedHighlight));
    EXPECT_TRUE(frameHasStyle(app.lastFrame(), TextStyle::Highlight));
    EXPECT_TRUE(frameHasStyle(app.lastFrame(), TextStyle::Error));
    EXPECT_NE(std::string::npos, TableView::plainText(app.lastFrame().lines.back()).find("Ошибка регулярного выражения"));
    press(app, Key::Esc);
    EXPECT_EQ(AppState::Normal, app.state());
    EXPECT_TRUE(app.search().error().empty());
    EXPECT_EQ("ERROR", app.search().pattern());

    // Navigation moves only over found lines and rebuilds the full-height
    // centered context (12 rows at height 26).
    press(app, Key::Down);
    EXPECT_EQ(1u, app.navigator().selection());
    EXPECT_EQ(6u, app.search().lineAt(1).lineNumber);
    app.render();
    searchFrame = framePlain(app.lastFrame());
    // Context around line 6 is clamped to physical lines 1..12, including non-format lines 1 and 5.
    EXPECT_NE(std::string::npos, searchFrame.find("preamble raw line"));
    EXPECT_NE(std::string::npos, searchFrame.find("separator non-format"));
    EXPECT_NE(std::string::npos, searchFrame.find("ordinary message 11"));
    EXPECT_NE(std::string::npos, searchFrame.find("ordinary message 12"));
    EXPECT_EQ(std::string::npos, searchFrame.find("ordinary message 13"));

    press(app, Key::Down);
    EXPECT_EQ(2u, app.navigator().selection());
    EXPECT_EQ(10u, app.search().lineAt(2).lineNumber);
    app.render();
    searchFrame = framePlain(app.lastFrame());
    // Context around line 10 is centered on physical lines 4..15 (6 before, 5 after).
    EXPECT_NE(std::string::npos, searchFrame.find("ordinary message 4"));
    EXPECT_NE(std::string::npos, searchFrame.find("separator non-format"));
    EXPECT_NE(std::string::npos, searchFrame.find("ERROR hit 10"));
    EXPECT_NE(std::string::npos, searchFrame.find("ordinary message 15"));
    EXPECT_EQ(std::string::npos, searchFrame.find("ordinary message 16"));
    app.handleKey(charEvent("j"));
    EXPECT_EQ(3u, app.navigator().selection());
    app.handleKey(charEvent("k"));
    EXPECT_EQ(2u, app.navigator().selection());

    // 4. Ctrl+C copies the exact raw context lines without columns or numbers.
    press(app, Key::CtrlC);
    ASSERT_EQ(1, clipboard.copyAttempts());
    EXPECT_EQ(1, clipboard.successCount());
    EXPECT_EQ(expectedRawRange(document, 5, 15), clipboard.text());
    EXPECT_EQ(std::string::npos, clipboard.text().find("Найдено"));
    EXPECT_EQ(std::string::npos, clipboard.text().find("-----"));
    EXPECT_FALSE(app.statusIsError());
    EXPECT_TRUE(app.running());

    // File boundaries truncate the copied context.
    press(app, Key::Home);
    EXPECT_EQ(0u, app.navigator().selection());
    press(app, Key::CtrlC);
    EXPECT_EQ(2, clipboard.successCount());
    EXPECT_EQ(expectedRawRange(document, 1, 8), clipboard.text());
    press(app, Key::End);
    EXPECT_EQ(4u, app.navigator().selection());
    press(app, Key::CtrlC);
    EXPECT_EQ(3, clipboard.successCount());
    EXPECT_EQ(expectedRawRange(document, 16, 21), clipboard.text());
    EXPECT_NE(std::string::npos, clipboard.text().find("trailer non-format"));

    // 5. Toggle t: SameThread shows only the selected thread's lines.
    press(app, Key::Home);
    app.handleKey(charEvent("t"));
    EXPECT_EQ(ContextMode::SameThread, app.contextMode());
    EXPECT_TRUE(app.threadIndex().built());
    app.render();
    const std::vector<ContextLine> threadContext =
        app.contextBuilder().build(app.search().lineAt(0), ContextMode::SameThread);
    EXPECT_EQ((std::vector<std::uint64_t>{3, 7, 10, 13, 16, 20}), physicalNumbers(threadContext));
    searchFrame = framePlain(app.lastFrame());
    EXPECT_NE(std::string::npos, searchFrame.find("Контекст (только поток выделенной строки)"));
    EXPECT_NE(std::string::npos, searchFrame.find("ordinary message 20"));
    EXPECT_EQ(std::string::npos, searchFrame.find("ordinary message 2\n"));
    EXPECT_EQ(std::string::npos, searchFrame.find("ordinary message 11\n"));

    // Non-format selected line in SameThread shows only itself.
    app.handleKey(charEvent("t"));
    EXPECT_EQ(ContextMode::AllThreads, app.contextMode());
    applyPattern(app, "");
    press(app, Key::Home);
    EXPECT_EQ(1u, app.search().lineAt(app.navigator().selection()).lineNumber);
    app.handleKey(charEvent("t"));
    EXPECT_EQ(ContextMode::SameThread, app.contextMode());
    app.render();
    const std::vector<ContextLine> nonFormatContext =
        app.contextBuilder().build(app.search().lineAt(app.navigator().selection()), ContextMode::SameThread);
    ASSERT_EQ(1u, nonFormatContext.size());
    EXPECT_EQ(1u, nonFormatContext[0].line.lineNumber);
    searchFrame = framePlain(app.lastFrame());
    EXPECT_NE(std::string::npos, searchFrame.find("preamble raw line"));
    // The bottom list in AllLines still lists all lines, but the top context
    // area contains only the selected non-format line.
    const std::string topPart = searchFrame.substr(0, searchFrame.find("Найдено:"));
    EXPECT_EQ(std::string::npos, topPart.find("ordinary message"));

    // 6. Marks snapshot lines at mark time, persist across navigation/t, and
    // Ctrl+Shift+C copies them in file order with the ----- separator.
    app.handleKey(charEvent("t"));
    EXPECT_EQ(ContextMode::AllThreads, app.contextMode());
    applyPattern(app, "ERROR");
    app.render();
    // Mark match index 0 (line 3) in AllThreads: snapshot lines 1..8.
    press(app, Key::CtrlM);
    EXPECT_EQ(1u, app.marks().count());
    // Mark match index 2 (line 10) in AllThreads: snapshot lines 5..15.
    press(app, Key::Down);
    press(app, Key::Down);
    EXPECT_EQ(10u, app.search().lineAt(app.navigator().selection()).lineNumber);
    press(app, Key::CtrlM);
    EXPECT_EQ(2u, app.marks().count());

    // Switch to SameThread: existing snapshots remain unchanged.
    app.handleKey(charEvent("t"));
    EXPECT_EQ(ContextMode::SameThread, app.contextMode());
    for (const auto &group : app.marks().groups())
    {
        if (group.anchor.lineNumber == 3)
            EXPECT_EQ(8u, group.lines.size());
        if (group.anchor.lineNumber == 10)
            EXPECT_EQ(11u, group.lines.size());
    }
    // Mark the last match (line 21, thread 3) with a SameThread snapshot {4,8,11,14,18,21}.
    press(app, Key::End);
    press(app, Key::CtrlM);
    EXPECT_EQ(3u, app.marks().count());
    const MarkedGroup *line21Group = nullptr;
    for (const auto &group : app.marks().groups())
    {
        if (group.anchor.lineNumber == 21)
            line21Group = &group;
    }
    ASSERT_NE(nullptr, line21Group);
    std::vector<std::uint64_t> line21Numbers;
    for (const auto &line : line21Group->lines)
        line21Numbers.push_back(line.line.lineNumber);
    EXPECT_EQ((std::vector<std::uint64_t>{4, 8, 11, 14, 18, 21}), line21Numbers);

    app.render();
    EXPECT_TRUE(frameHasStyle(app.lastFrame(), TextStyle::Mark));
    EXPECT_NE(std::string::npos, framePlain(app.lastFrame()).find("Контекст (только поток выделенной строки) *"));

    const int attemptsBeforeGroups = clipboard.copyAttempts();
    press(app, Key::CtrlShiftC);
    ASSERT_EQ(attemptsBeforeGroups + 1, clipboard.copyAttempts());
    EXPECT_EQ(attemptsBeforeGroups + 1, clipboard.successCount());
    const std::string sep = CopyTextBuilder::lineSeparator();
    const std::string expectedGroups =
        expectedRawRange(document, 1, 8) + sep + "-----" + sep + expectedRawRange(document, 5, 15) + sep + "-----" +
        sep + expectedRawLines(document, {4, 8, 11, 14, 18, 21});
    EXPECT_EQ(expectedGroups, clipboard.text());
    EXPECT_FALSE(app.statusIsError());
    EXPECT_TRUE(app.running());

    // Invalid regex does not clear marks.
    press(app, Key::ShiftSlash);
    type(app, "[");
    press(app, Key::Enter);
    EXPECT_EQ(3u, app.marks().count());
    press(app, Key::Esc);
    EXPECT_EQ(3u, app.marks().count());

    // 7. Successful new search clears marks and applies new highlight.
    applyPattern(app, "ordinary");
    EXPECT_EQ(SearchState::Matches, app.search().state());
    EXPECT_EQ(13u, app.search().count());
    EXPECT_EQ(0u, app.marks().count());
    app.render();
    EXPECT_TRUE(frameHasStyle(app.lastFrame(), TextStyle::Highlight));
    const int attemptsBeforeEmptyMarks = clipboard.copyAttempts();
    press(app, Key::CtrlShiftC);
    EXPECT_EQ(attemptsBeforeEmptyMarks, clipboard.copyAttempts());
    EXPECT_FALSE(app.statusMessage().empty());
    EXPECT_TRUE(app.running());

    // 8. Reset r returns to the empty screen without reading or parsing lines.
    app.handleKey(charEvent("r"));
    EXPECT_EQ(SearchState::None, app.search().state());
    EXPECT_TRUE(app.search().pattern().empty());
    EXPECT_TRUE(app.search().error().empty());
    EXPECT_EQ(0u, app.marks().count());
    EXPECT_FALSE(app.navigator().hasSelection());
    app.handleKey(charEvent("t"));
    EXPECT_EQ(ContextMode::AllThreads, app.contextMode());
    const std::size_t parsesBeforeResetRender = document.parseCount();
    app.render();
    for (std::size_t i = 0; i + 1 < app.lastFrame().lines.size(); ++i)
        EXPECT_TRUE(app.lastFrame().lines[i].empty());
    EXPECT_EQ(parsesBeforeResetRender, document.parseCount());
    EXPECT_FALSE(frameHasStyle(app.lastFrame(), TextStyle::Highlight));
    EXPECT_EQ(std::string::npos, framePlain(app.lastFrame()).find("ordinary message"));
    // Ctrl+C without selection is a no-op and does not exit.
    const int attemptsAfterReset = clipboard.copyAttempts();
    press(app, Key::CtrlC);
    EXPECT_EQ(attemptsAfterReset, clipboard.copyAttempts());
    EXPECT_FALSE(app.statusMessage().empty());
    EXPECT_TRUE(app.running());

    // Esc also resets, and only q exits.
    applyPattern(app, "ERROR");
    app.render();
    press(app, Key::Esc);
    EXPECT_EQ(SearchState::None, app.search().state());
    EXPECT_TRUE(app.running());
    press(app, Key::CtrlC);
    press(app, Key::CtrlM);
    press(app, Key::CtrlShiftC);
    EXPECT_TRUE(app.running());
    app.handleKey(charEvent("q"));
    EXPECT_FALSE(app.running());
}

TEST(IntegrationTest, HorizontalScrollAndFixedBottomHeightEndToEnd)
{
    const std::string longMessage = std::string(70, 'a') + "ERROR target " + std::string(50, 'z');
    std::string content;
    for (int i = 1; i <= 20; ++i)
    {
        char time[16];
        std::snprintf(time, sizeof(time), "12:00:%02d", i);
        const bool longLine = i == 3 || i == 10;
        const std::string message = longLine ? longMessage + " " + std::to_string(i) : "short " + std::to_string(i);
        content += tabLine(time, (i % 3) + 1, longLine ? "WARN" : "INFO", message) + "\n";
    }

    TempFile file(content, "integration_hscroll");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    FakeTerminal terminal;
    terminal.currentSize = {70, 26};
    FakeClipboard clipboard;
    App app(document, terminal, clipboard);

    applyPattern(app, "ERROR");
    EXPECT_EQ(SearchState::Matches, app.search().state());
    ASSERT_EQ(2u, app.search().count());
    app.render();
    const ScreenFrame initial = app.lastFrame();
    ASSERT_EQ(70, initial.width);
    ASSERT_EQ(26, initial.height);
    ASSERT_EQ(26u, initial.lines.size());
    EXPECT_NE(std::string::npos, TableView::plainText(initial.lines[0]).find("Контекст"));
    // Lower area keeps its header plus exactly 11 table rows (2 matches, 9 blank)
    // anchored directly above the search line.
    EXPECT_NE(std::string::npos, TableView::plainText(initial.lines[13]).find("Найдено: 2"));
    EXPECT_NE(std::string::npos, TableView::plainText(initial.lines[14]).find("aaaaaaaaaa"));
    EXPECT_NE(std::string::npos, TableView::plainText(initial.lines[15]).find("aaaaaaaaaa"));
    for (int i = 16; i <= 24; ++i)
        EXPECT_TRUE(initial.lines[static_cast<std::size_t>(i)].empty()) << i;
    EXPECT_NE(std::string::npos, TableView::plainText(initial.lines[25]).find("Поиск: ERROR"));
    EXPECT_GT(initial.maxTextScrollOffset, 70);
    EXPECT_EQ(0, initial.textScrollOffset);
    EXPECT_EQ(std::string::npos, framePlain(initial).find("ERROR target"));

    // Left/Right scroll the text column in both panes while other columns stay.
    for (int i = 0; i < 70; ++i)
        press(app, Key::Right);
    app.render();
    const ScreenFrame scrolled = app.lastFrame();
    EXPECT_EQ(70, scrolled.textScrollOffset);
    EXPECT_EQ(scrolled.maxTextScrollOffset, initial.maxTextScrollOffset);
    const std::string scrolledText = framePlain(scrolled);
    EXPECT_NE(std::string::npos, scrolledText.find("ERROR target"));
    EXPECT_TRUE(frameHasStyle(scrolled, TextStyle::Highlight));
    EXPECT_TRUE(frameHasStyle(scrolled, TextStyle::SelectedHighlight));
    int selectedRows = 0;
    for (const auto &line : scrolled.lines)
    {
        const std::string text = TableView::plainText(line);
        if (text.find("ERROR target") == std::string::npos)
            continue;
        if (countStyledSegments(line, TextStyle::Selected) + countStyledSegments(line, TextStyle::SelectedHighlight) == 0)
            continue;
        ++selectedRows;
        EXPECT_NE(std::string::npos, text.find("12:00:03"));
        EXPECT_NE(std::string::npos, text.find("WARN"));
        EXPECT_NE(std::string::npos, text.find("comp"));
    }
    EXPECT_GE(selectedRows, 2);

    // Ctrl+C still copies full raw context lines, not the horizontally cut text.
    press(app, Key::CtrlC);
    EXPECT_EQ(1, clipboard.successCount());
    EXPECT_EQ(expectedRawRange(document, 1, 8), clipboard.text());
    EXPECT_NE(std::string::npos, clipboard.text().find(longMessage));

    // Moving to another match resets the horizontal offset.
    press(app, Key::Down);
    EXPECT_EQ(1u, app.navigator().selection());
    EXPECT_EQ(0, app.textScrollOffset());
    app.render();
    EXPECT_EQ(0, app.lastFrame().textScrollOffset);
    EXPECT_EQ(std::string::npos, framePlain(app.lastFrame()).find("ERROR target"));

    // A successful new search and reset r also return the text to its start.
    for (int i = 0; i < 30; ++i)
        press(app, Key::Right);
    EXPECT_EQ(30, app.textScrollOffset());
    applyPattern(app, "short");
    EXPECT_EQ(0, app.textScrollOffset());
    app.render();
    EXPECT_NE(std::string::npos, framePlain(app.lastFrame()).find("short"));
    applyPattern(app, "ERROR");
    app.render();
    for (int i = 0; i < 10; ++i)
        press(app, Key::Right);
    EXPECT_EQ(10, app.textScrollOffset());
    app.handleKey(charEvent("r"));
    EXPECT_EQ(0, app.textScrollOffset());
    EXPECT_EQ(SearchState::None, app.search().state());
    app.handleKey(charEvent("q"));
    EXPECT_FALSE(app.running());
}

TEST(IntegrationTest, LowerListCentersSelectionAndRecalculatesOnResize)
{
    std::string content;
    for (int i = 1; i <= 200; ++i)
    {
        char time[16];
        std::snprintf(time, sizeof(time), "12:00:%02d", i % 60);
        const bool match = i % 10 == 0;
        const std::string message = (match ? "ERROR hit " : "ordinary ") + std::to_string(i);
        content += tabLine(time, (i % 3) + 1, match ? "WARN" : "INFO", message) + "\n";
    }

    TempFile file(content, "integration_bottom_center");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    FakeTerminal terminal;
    terminal.currentSize = {100, 24};
    FakeClipboard clipboard;
    App app(document, terminal, clipboard);

    applyPattern(app, "ERROR");
    EXPECT_EQ(SearchState::Matches, app.search().state());
    ASSERT_EQ(20u, app.search().count());
    app.render();
    // Height 24: lower header at row 11, 11 content rows at 12..22, footer at 23.
    ScreenFrame frame = app.lastFrame();
    ASSERT_EQ(24u, frame.lines.size());
    EXPECT_NE(std::string::npos, TableView::plainText(frame.lines[11]).find("Найдено: 20"));
    EXPECT_NE(std::string::npos, TableView::plainText(frame.lines[12]).find("ERROR hit 10"));
    EXPECT_NE(std::string::npos, TableView::plainText(frame.lines[22]).find("ERROR hit 110"));

    // Move to match 10: 5 visible rows before and 5 after it.
    for (int i = 0; i < 10; ++i)
        press(app, Key::Down);
    app.render();
    EXPECT_EQ(10u, app.navigator().selection());
    frame = app.lastFrame();
    EXPECT_NE(std::string::npos, TableView::plainText(frame.lines[12]).find("ERROR hit 60"));
    EXPECT_EQ(std::string::npos, framePlain(frame).find("ERROR hit 50\n"));
    EXPECT_NE(std::string::npos, TableView::plainText(frame.lines[17]).find("ERROR hit 110"));
    EXPECT_EQ(1u, countStyledSegments(frame.lines[17], TextStyle::SelectedHighlight));
    EXPECT_NE(std::string::npos, TableView::plainText(frame.lines[22]).find("ERROR hit 160"));
    EXPECT_EQ(std::string::npos, framePlain(frame).find("ERROR hit 170\n"));

    // End clamps to the last page, Home returns to the first.
    press(app, Key::End);
    app.render();
    EXPECT_EQ(19u, app.navigator().selection());
    frame = app.lastFrame();
    EXPECT_NE(std::string::npos, TableView::plainText(frame.lines[12]).find("ERROR hit 100"));
    EXPECT_NE(std::string::npos, TableView::plainText(frame.lines[22]).find("ERROR hit 200"));
    EXPECT_EQ(1u, countStyledSegments(frame.lines[22], TextStyle::SelectedHighlight));
    press(app, Key::Home);
    app.render();
    frame = app.lastFrame();
    EXPECT_NE(std::string::npos, TableView::plainText(frame.lines[12]).find("ERROR hit 10"));

    // PgDn moves by the lower viewport (11) and re-centers the selection.
    press(app, Key::PageDown);
    app.render();
    EXPECT_EQ(11u, app.navigator().selection());
    frame = app.lastFrame();
    EXPECT_NE(std::string::npos, TableView::plainText(frame.lines[12]).find("ERROR hit 70"));
    EXPECT_NE(std::string::npos, TableView::plainText(frame.lines[17]).find("ERROR hit 120"));
    EXPECT_EQ(1u, countStyledSegments(frame.lines[17], TextStyle::SelectedHighlight));
    press(app, Key::PageUp);
    app.render();
    EXPECT_EQ(0u, app.navigator().selection());

    for (int i = 0; i < 8; ++i)
        press(app, Key::Down);
    app.render();
    EXPECT_EQ(8u, app.navigator().selection());

    // Shorter terminal at height 14 keeps the lower 11 content rows (header
    // at row 1) and shows only the selected context row in the upper area
    // without its header; centering places the selection at row 7.
    terminal.currentSize = {100, 14};
    app.render();
    frame = app.lastFrame();
    ASSERT_EQ(14u, frame.lines.size());
    EXPECT_NE(std::string::npos, TableView::plainText(frame.lines[0]).find("ERROR hit 90"));
    EXPECT_EQ(1u, countStyledSegments(frame.lines[0], TextStyle::SelectedHighlight));
    EXPECT_NE(std::string::npos, TableView::plainText(frame.lines[1]).find("Найдено: 20"));
    EXPECT_NE(std::string::npos, TableView::plainText(frame.lines[2]).find("ERROR hit 40"));
    EXPECT_NE(std::string::npos, TableView::plainText(frame.lines[7]).find("ERROR hit 90"));
    EXPECT_EQ(1u, countStyledSegments(frame.lines[7], TextStyle::SelectedHighlight));
    EXPECT_NE(std::string::npos, TableView::plainText(frame.lines[12]).find("ERROR hit 140"));

    // Taller terminal restores 11 content rows and re-centers the same selection.
    terminal.currentSize = {100, 24};
    app.render();
    frame = app.lastFrame();
    EXPECT_NE(std::string::npos, TableView::plainText(frame.lines[12]).find("ERROR hit 40"));
    EXPECT_NE(std::string::npos, TableView::plainText(frame.lines[17]).find("ERROR hit 90"));
    EXPECT_EQ(1u, countStyledSegments(frame.lines[17], TextStyle::SelectedHighlight));
    EXPECT_NE(std::string::npos, TableView::plainText(frame.lines[22]).find("ERROR hit 140"));

    // Applying a new search resets selection and scroll; fewer matches than
    // the viewport stay at the top with blank remaining rows.
    applyPattern(app, "ERROR hit 190$");
    EXPECT_EQ(1u, app.search().count());
    EXPECT_EQ(0u, app.navigator().selection());
    app.render();
    frame = app.lastFrame();
    EXPECT_NE(std::string::npos, TableView::plainText(frame.lines[11]).find("Найдено: 1"));
    EXPECT_NE(std::string::npos, TableView::plainText(frame.lines[12]).find("ERROR hit 190"));
    for (int i = 13; i <= 22; ++i)
        EXPECT_TRUE(frame.lines[static_cast<std::size_t>(i)].empty()) << i;

    // Reset clears the screen and lower selection/scroll.
    press(app, Key::Esc);
    EXPECT_EQ(SearchState::None, app.search().state());
    app.render();
    for (std::size_t i = 0; i + 1 < app.lastFrame().lines.size(); ++i)
        EXPECT_TRUE(app.lastFrame().lines[i].empty()) << i;
    app.handleKey(charEvent("q"));
    EXPECT_FALSE(app.running());
}

TEST(IntegrationTest, CustomExplicitConfigFiltersNonFormatLinesEndToEnd)
{
    // Physical non-format lines: 1, 5, 15, 20.
    const std::string content =
        "banner non-format line\n" +
        pipedLine("12:10:02", "INFO", "T1", "ordinary 2") + "\n" +
        pipedLine("12:10:03", "WARN", "T2", "ERROR hit 3") + "\n" +
        pipedLine("12:10:04", "INFO", "T3", "ordinary 4") + "\n" +
        "mid separator non-format\n" +
        pipedLine("12:10:06", "WARN", "T1", "ERROR hit 6") + "\n" +
        pipedLine("12:10:07", "INFO", "T2", "ordinary 7") + "\n" +
        pipedLine("12:10:08", "INFO", "T3", "ordinary 8") + "\n" +
        pipedLine("12:10:09", "INFO", "T1", "ordinary 9") + "\n" +
        pipedLine("12:10:10", "WARN", "T2", "ERROR hit 10") + "\n" +
        pipedLine("12:10:11", "INFO", "T3", "ordinary 11") + "\n" +
        pipedLine("12:10:12", "INFO", "T1", "ordinary 12") + "\n" +
        pipedLine("12:10:13", "INFO", "T2", "ordinary 13") + "\n" +
        pipedLine("12:10:14", "WARN", "T3", "ERROR hit 14") + "\n" +
        "trailer non-format\n" +
        pipedLine("12:10:16", "INFO", "T1", "ordinary 16") + "\n" +
        pipedLine("12:10:17", "INFO", "T2", "ordinary 17") + "\n" +
        pipedLine("12:10:18", "INFO", "T3", "ordinary 18") + "\n" +
        "12:10:19|INFO|T1\n" +
        "tail marker non-format\n";

    TempDir configDir("integration_custom_config");
    const std::string configPath = configDir.writeFile("custom.json", kCustomConfig);
    const FormatConfig config = resolveConfig(configPath, true, configDir.path());
    EXPECT_EQ("|", config.separator);
    EXPECT_EQ("T", config.threadPrefix);
    EXPECT_FALSE(config.includeNonFormatLines);

    TempFile file(content, "integration_custom");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), config, false));
    EXPECT_EQ(20u, document.physicalLineCount());
    EXPECT_EQ(16u, document.includedCount());
    EXPECT_TRUE(document.lineMap().isFiltered());
    EXPECT_EQ(0u, document.parseCount());

    FakeTerminal terminal;
    FakeClipboard clipboard;
    App app(document, terminal, clipboard);

    app.render();
    EXPECT_EQ(SearchState::None, app.search().state());
    for (std::size_t i = 0; i + 1 < app.lastFrame().lines.size(); ++i)
        EXPECT_TRUE(app.lastFrame().lines[i].empty());
    EXPECT_EQ(0u, document.parseCount());

    // Empty template: only included formatted lines, physical numbering preserved.
    applyPattern(app, "");
    app.render();
    EXPECT_EQ(SearchState::AllLines, app.search().state());
    EXPECT_EQ(16u, app.search().count());
    EXPECT_EQ(2u, app.search().lineAt(0).lineNumber);
    EXPECT_EQ(19u, app.search().lineAt(15).lineNumber);
    std::string text = framePlain(app.lastFrame());
    EXPECT_NE(std::string::npos, text.find("ordinary 2"));
    EXPECT_EQ(std::string::npos, text.find("banner non-format line"));
    EXPECT_EQ(std::string::npos, text.find("mid separator non-format"));
    EXPECT_EQ(std::string::npos, text.find("tail marker non-format"));
    EXPECT_FALSE(frameHasStyle(app.lastFrame(), TextStyle::Highlight));

    // Optional component omitted at the end of the line: only 3 tokens parse.
    const LineFormatter formatter(document);
    const LineCells noComponent = formatter.cellsFor(document.lineAtPhysical(19));
    EXPECT_TRUE(noComponent.formatted);
    EXPECT_EQ("12:10:19", noComponent.time);
    EXPECT_EQ("T1", noComponent.thread);
    EXPECT_EQ("INFO", noComponent.type);
    EXPECT_TRUE(noComponent.component.empty());
    EXPECT_TRUE(noComponent.text.empty());
    const LineCells formattedCells = formatter.cellsFor(document.lineAtPhysical(3));
    EXPECT_TRUE(formattedCells.formatted);
    EXPECT_EQ("12:10:03", formattedCells.time);
    EXPECT_EQ("T2", formattedCells.thread);
    EXPECT_EQ("WARN", formattedCells.type);
    EXPECT_EQ("comp", formattedCells.component);
    EXPECT_EQ("ERROR hit 3", formattedCells.text);

    // Search with excluded non-format lines.
    applyPattern(app, "ERROR");
    EXPECT_EQ(SearchState::Matches, app.search().state());
    ASSERT_EQ(4u, app.search().count());
    const std::vector<std::uint64_t> expectedMatches = {3, 6, 10, 14};
    for (std::size_t i = 0; i < expectedMatches.size(); ++i)
        EXPECT_EQ(expectedMatches[i], app.search().lineAt(i).lineNumber);
    app.render();
    EXPECT_TRUE(frameHasStyle(app.lastFrame(), TextStyle::Highlight));
    EXPECT_TRUE(frameHasStyle(app.lastFrame(), TextStyle::SelectedHighlight));
    text = framePlain(app.lastFrame());
    EXPECT_NE(std::string::npos, text.find("Найдено: 4"));
    // Context around line 3 is physical {2,3,4,6,7,8,9}; no excluded lines.
    const std::vector<ContextLine> firstContext =
        app.contextBuilder().build(app.search().lineAt(0), ContextMode::AllThreads);
    EXPECT_EQ((std::vector<std::uint64_t>{2, 3, 4, 6, 7, 8, 9}), physicalNumbers(firstContext));
    EXPECT_EQ(std::string::npos, text.find("banner non-format line"));
    EXPECT_EQ(std::string::npos, text.find("mid separator non-format"));

    // Invalid regex preserves prior state and highlight; Esc cancels.
    const SearchMatcher *previousMatcher = app.search().activeMatcher();
    press(app, Key::ShiftSlash);
    type(app, "[");
    press(app, Key::Enter);
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_EQ("ERROR", app.search().pattern());
    EXPECT_FALSE(app.search().error().empty());
    EXPECT_EQ(previousMatcher, app.search().activeMatcher());
    EXPECT_EQ(0u, app.navigator().selection());
    app.render();
    EXPECT_TRUE(frameHasStyle(app.lastFrame(), TextStyle::Highlight));
    EXPECT_TRUE(frameHasStyle(app.lastFrame(), TextStyle::SelectedHighlight));
    press(app, Key::Esc);
    EXPECT_EQ(AppState::Normal, app.state());
    EXPECT_TRUE(app.search().error().empty());

    // Navigate to line 10: AllThreads context skips excluded physical lines.
    press(app, Key::Down); // line 6
    press(app, Key::Down); // line 10
    EXPECT_EQ(10u, app.search().lineAt(app.navigator().selection()).lineNumber);
    const std::vector<ContextLine> line10Context =
        app.contextBuilder().build(app.search().lineAt(app.navigator().selection()), ContextMode::AllThreads);
    EXPECT_EQ((std::vector<std::uint64_t>{4, 6, 7, 8, 9, 10, 11, 12, 13, 14, 16}), physicalNumbers(line10Context));
    app.render();
    text = framePlain(app.lastFrame());
    EXPECT_EQ(std::string::npos, text.find("banner non-format line"));
    EXPECT_EQ(std::string::npos, text.find("mid separator non-format"));
    EXPECT_EQ(std::string::npos, text.find("trailer non-format"));
    EXPECT_NE(std::string::npos, text.find("ordinary 4"));

    // Toggle t: SameThread context for line 10 (thread T2) skips non-matching/excluded lines.
    app.handleKey(charEvent("t"));
    EXPECT_EQ(ContextMode::SameThread, app.contextMode());
    const std::vector<ContextLine> threadContext =
        app.contextBuilder().build(app.search().lineAt(app.navigator().selection()), ContextMode::SameThread);
    EXPECT_EQ((std::vector<std::uint64_t>{3, 7, 10, 13, 17}), physicalNumbers(threadContext));
    app.render();
    text = framePlain(app.lastFrame());
    EXPECT_NE(std::string::npos, text.find("Контекст (только поток выделенной строки)"));
    EXPECT_NE(std::string::npos, text.find("ordinary 17"));
    EXPECT_EQ(std::string::npos, text.find("ordinary 6"));
    EXPECT_EQ(std::string::npos, text.find("banner non-format line"));

    // Ctrl+C copies the raw non-contiguous SameThread lines.
    press(app, Key::CtrlC);
    ASSERT_EQ(1, clipboard.copyAttempts());
    EXPECT_EQ(1, clipboard.successCount());
    EXPECT_EQ(expectedRawLines(document, {3, 7, 10, 13, 17}), clipboard.text());
    EXPECT_EQ(std::string::npos, clipboard.text().find("Найдено"));
    EXPECT_TRUE(app.running());

    // Ctrl+M snapshots in current mode; later t does not change the snapshot.
    press(app, Key::CtrlM); // line 10 in SameThread
    EXPECT_EQ(1u, app.marks().count());
    press(app, Key::Home); // line 3 in SameThread
    app.handleKey(charEvent("t"));
    EXPECT_EQ(ContextMode::AllThreads, app.contextMode());
    press(app, Key::CtrlM); // line 3 in AllThreads: snapshot {2,3,4,6,7,8,9}
    EXPECT_EQ(2u, app.marks().count());
    for (const auto &group : app.marks().groups())
    {
        if (group.anchor.lineNumber == 10)
        {
            std::vector<std::uint64_t> numbers;
            for (const auto &line : group.lines)
                numbers.push_back(line.line.lineNumber);
            EXPECT_EQ((std::vector<std::uint64_t>{3, 7, 10, 13, 17}), numbers);
        }
    }
    // Groups are copied in file order: line 3 group, then line 10 group.
    press(app, Key::CtrlShiftC);
    ASSERT_EQ(2, clipboard.copyAttempts());
    const std::string sep = CopyTextBuilder::lineSeparator();
    const std::string expectedGroups = expectedRawLines(document, {2, 3, 4, 6, 7, 8, 9}) + sep + "-----" + sep +
                                       expectedRawLines(document, {3, 7, 10, 13, 17});
    EXPECT_EQ(expectedGroups, clipboard.text());
    EXPECT_EQ(std::string::npos, clipboard.text().find("banner non-format line"));
    EXPECT_EQ(std::string::npos, clipboard.text().find("mid separator non-format"));
    EXPECT_FALSE(app.statusIsError());

    // Clipboard failure is reported without leaving the interactive UI.
    clipboard.setFail(true, "clipboard blocked");
    const int attemptsBeforeFailure = clipboard.copyAttempts();
    press(app, Key::CtrlC);
    EXPECT_EQ(attemptsBeforeFailure + 1, clipboard.copyAttempts());
    EXPECT_TRUE(app.statusIsError());
    EXPECT_NE(std::string::npos, app.statusMessage().find("clipboard blocked"));
    EXPECT_TRUE(app.running());
    app.render();
    EXPECT_TRUE(frameHasStyle(app.lastFrame(), TextStyle::Error));
    EXPECT_NE(std::string::npos, TableView::plainText(app.lastFrame().lines.back()).find("clipboard blocked"));
    clipboard.setFail(false);
    press(app, Key::Down);
    EXPECT_TRUE(app.statusMessage().empty());

    // Successful new search clears marks and switches highlight.
    applyPattern(app, "ordinary");
    EXPECT_EQ(SearchState::Matches, app.search().state());
    EXPECT_EQ(11u, app.search().count());
    EXPECT_EQ(0u, app.marks().count());
    app.render();
    EXPECT_TRUE(frameHasStyle(app.lastFrame(), TextStyle::Highlight));
    EXPECT_EQ(std::string::npos, framePlain(app.lastFrame()).find("banner non-format line"));

    // Reset returns to the empty screen; q is the only exit.
    app.handleKey(charEvent("r"));
    EXPECT_EQ(SearchState::None, app.search().state());
    EXPECT_EQ(0u, app.marks().count());
    const std::size_t parsesBeforeResetRender = document.parseCount();
    app.render();
    for (std::size_t i = 0; i + 1 < app.lastFrame().lines.size(); ++i)
        EXPECT_TRUE(app.lastFrame().lines[i].empty());
    EXPECT_EQ(parsesBeforeResetRender, document.parseCount());
    const int attemptsAfterReset = clipboard.copyAttempts();
    press(app, Key::CtrlC);
    EXPECT_EQ(attemptsAfterReset, clipboard.copyAttempts());
    EXPECT_TRUE(app.running());
    app.handleKey(charEvent("q"));
    EXPECT_FALSE(app.running());
}

TEST(IntegrationTest, DiscoveredConfigNextToExecutableEndToEnd)
{
    const std::string content =
        "banner;not formatted\n" +
        std::string("12:20:02;#1;INFO;svc;ordinary 2\n") +
        "12:20:03;#7;WARN;svc;ERROR target 3\n" +
        "12:20:04;#2;INFO;svc;ordinary 4\n" +
        "noise non-format\n" +
        "12:20:06;#7;WARN;svc;ordinary 6\n" +
        "12:20:07;#7;INFO;svc;ordinary 7\n" +
        "12:20:08;#8;INFO;svc;ordinary 8\n" +
        "12:20:09;#7;INFO;svc;ERROR tail 9\n";

    TempDir exeDir("integration_discovered_exe");
    const std::string configPath = exeDir.writeFile("parserlog.config.json", kDiscoveredConfig);
    ASSERT_FALSE(configPath.empty());
    const FormatConfig config = resolveConfig("", false, exeDir.path());
    EXPECT_EQ(";", config.separator);
    EXPECT_EQ("#", config.threadPrefix);
    EXPECT_TRUE(config.includeNonFormatLines);

    TempFile file(content, "integration_discovered");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), config, false));
    EXPECT_EQ(9u, document.physicalLineCount());
    EXPECT_EQ(9u, document.includedCount());
    EXPECT_EQ(0u, document.parseCount());

    FakeTerminal terminal;
    FakeClipboard clipboard;
    App app(document, terminal, clipboard);

    app.render();
    for (std::size_t i = 0; i + 1 < app.lastFrame().lines.size(); ++i)
        EXPECT_TRUE(app.lastFrame().lines[i].empty());

    // Empty template includes non-format lines with the discovered format.
    applyPattern(app, "");
    app.render();
    EXPECT_EQ(SearchState::AllLines, app.search().state());
    EXPECT_EQ(9u, app.search().count());
    std::string text = framePlain(app.lastFrame());
    EXPECT_NE(std::string::npos, text.find("banner;not formatted"));
    EXPECT_NE(std::string::npos, text.find("noise non-format"));
    EXPECT_FALSE(frameHasStyle(app.lastFrame(), TextStyle::Highlight));

    // Parsed columns come from the discovered configuration.
    const LineFormatter formatter(document);
    const LineCells formattedCells = formatter.cellsFor(document.lineAtPhysical(3));
    EXPECT_TRUE(formattedCells.formatted);
    EXPECT_EQ("12:20:03", formattedCells.time);
    EXPECT_EQ("#7", formattedCells.thread);
    EXPECT_EQ("WARN", formattedCells.type);
    EXPECT_EQ("svc", formattedCells.component);
    EXPECT_EQ("ERROR target 3", formattedCells.text);

    applyPattern(app, "ERROR");
    EXPECT_EQ(SearchState::Matches, app.search().state());
    ASSERT_EQ(2u, app.search().count());
    EXPECT_EQ(3u, app.search().lineAt(0).lineNumber);
    EXPECT_EQ(9u, app.search().lineAt(1).lineNumber);
    app.render();
    EXPECT_TRUE(frameHasStyle(app.lastFrame(), TextStyle::Highlight));
    EXPECT_TRUE(frameHasStyle(app.lastFrame(), TextStyle::SelectedHighlight));
    text = framePlain(app.lastFrame());
    // Context around line 3 includes the non-format lines 1 and 5.
    EXPECT_NE(std::string::npos, text.find("banner;not formatted"));
    EXPECT_NE(std::string::npos, text.find("noise non-format"));
    EXPECT_NE(std::string::npos, text.find("ERROR target 3"));

    // Ctrl+C copies raw context lines 1..8.
    press(app, Key::CtrlC);
    ASSERT_EQ(1, clipboard.copyAttempts());
    EXPECT_EQ(expectedRawRange(document, 1, 8), clipboard.text());
    EXPECT_NE(std::string::npos, clipboard.text().find("banner;not formatted"));

    // SameThread for line 3 (thread #7) contains lines {3, 6, 7, 9}.
    app.handleKey(charEvent("t"));
    EXPECT_EQ(ContextMode::SameThread, app.contextMode());
    const std::vector<ContextLine> threadContext =
        app.contextBuilder().build(app.search().lineAt(0), ContextMode::SameThread);
    EXPECT_EQ((std::vector<std::uint64_t>{3, 6, 7, 9}), physicalNumbers(threadContext));
    press(app, Key::CtrlC);
    EXPECT_EQ(2, clipboard.successCount());
    EXPECT_EQ(expectedRawLines(document, {3, 6, 7, 9}), clipboard.text());

    app.handleKey(charEvent("q"));
    EXPECT_FALSE(app.running());

    // Invalid discovered or explicit config is an error, never a silent fallback.
    TempDir badDir("integration_bad_config");
    badDir.writeFile("parserlog.config.json", "{ broken json");
    EXPECT_THROW(resolveConfig("", false, badDir.path()), ConfigError);
    EXPECT_THROW(resolveConfig((configPath + "_missing"), true, exeDir.path()), ConfigError);
}

TEST(IntegrationTest, SearchInputPrefillsOldPatternAndClearsWithShiftSlash)
{
    const std::string content =
        tabLine("12:00:01", 1, "INFO", "ordinary line 1") + "\n" +
        tabLine("12:00:02", 2, "WARN", "ERROR target 2") + "\n" +
        tabLine("12:00:03", 1, "INFO", "ordinary line 3") + "\n" +
        tabLine("12:00:04", 2, "WARN", "ERROR target 4") + "\n";

    TempFile file(content, "integration_input");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));

    FakeTerminal terminal;
    FakeClipboard clipboard;
    App app(document, terminal, clipboard);

    applyPattern(app, "ERROR");
    EXPECT_EQ(SearchState::Matches, app.search().state());
    EXPECT_EQ(2u, app.search().count());
    app.render();
    EXPECT_NE(std::string::npos, framePlain(app.lastFrame()).find("Найдено: 2"));

    // '/' pre-fills the previous pattern; editing and Esc preserve the active search.
    app.handleKey(charEvent("/"));
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_EQ("ERROR", app.inputBuffer());
    app.render();
    EXPECT_NE(std::string::npos, TableView::plainText(app.lastFrame().lines.back()).find("/ERROR"));
    type(app, " target 4");
    EXPECT_EQ("ERROR target 4", app.inputBuffer());
    press(app, Key::Esc);
    EXPECT_EQ(AppState::Normal, app.state());
    EXPECT_EQ("ERROR", app.search().pattern());
    EXPECT_EQ(2u, app.search().count());
    app.render();
    EXPECT_NE(std::string::npos, framePlain(app.lastFrame()).find("Найдено: 2"));

    // Shift+/ clears the inherited line and allows applying a fresh pattern.
    app.handleKey(charEvent("?"));
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_TRUE(app.inputBuffer().empty());
    type(app, "ordinary");
    press(app, Key::Enter);
    EXPECT_EQ(SearchState::Matches, app.search().state());
    EXPECT_EQ("ordinary", app.search().pattern());
    EXPECT_EQ(2u, app.search().count());

    // Layout-independent key codes from a non-US layout still activate input
    // (pre-filling the last pattern from the history) and (for Shift+/) clear
    // it, while inside input mode Shift+/ types '?'.
    app.handleKey(charEvent("r"));
    EXPECT_EQ(SearchState::None, app.search().state());
    KeyEvent slash;
    slash.key = Key::Slash;
    slash.text = ".";
    app.handleKey(slash);
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_EQ("ordinary", app.inputBuffer());
    type(app, "ER");
    KeyEvent question;
    question.key = Key::ShiftSlash;
    question.text = "?";
    app.handleKey(question);
    EXPECT_EQ("ordinaryER?", app.inputBuffer());
    press(app, Key::Esc);

    applyPattern(app, "ERROR");
    KeyEvent shiftSlash;
    shiftSlash.key = Key::ShiftSlash;
    shiftSlash.text = ",";
    app.handleKey(shiftSlash);
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_TRUE(app.inputBuffer().empty());
    type(app, "ordinary line");
    press(app, Key::Enter);
    EXPECT_EQ("ordinary line", app.search().pattern());

    app.handleKey(charEvent("q"));
    EXPECT_FALSE(app.running());
}

TEST(IntegrationTest, EmptyFileEndToEnd)
{
    TempDir exeDir("integration_empty_exe");
    const FormatConfig config = resolveConfig("", false, exeDir.path());
    TempFile emptyFile("", "integration_empty");
    LogDocument document;
    ASSERT_TRUE(document.open(emptyFile.path(), config, false));
    EXPECT_EQ(0u, document.physicalLineCount());
    EXPECT_EQ(0u, document.includedCount());

    FakeTerminal terminal;
    FakeClipboard clipboard;
    App app(document, terminal, clipboard);

    app.render();
    EXPECT_EQ(SearchState::None, app.search().state());
    for (std::size_t i = 0; i + 1 < app.lastFrame().lines.size(); ++i)
        EXPECT_TRUE(app.lastFrame().lines[i].empty());

    applyPattern(app, "");
    EXPECT_EQ(SearchState::AllLines, app.search().state());
    EXPECT_EQ(0u, app.search().count());
    EXPECT_FALSE(app.navigator().hasSelection());
    app.render();
    const std::string text = framePlain(app.lastFrame());
    EXPECT_NE(std::string::npos, text.find("Найдено: 0"));
    EXPECT_NE(std::string::npos, text.find("Файл пуст"));

    press(app, Key::CtrlC);
    press(app, Key::CtrlM);
    press(app, Key::CtrlShiftC);
    EXPECT_EQ(0, clipboard.copyAttempts());
    EXPECT_EQ(0u, app.marks().count());
    EXPECT_TRUE(app.running());
    app.handleKey(charEvent("q"));
    EXPECT_FALSE(app.running());
}
