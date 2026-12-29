#include "ScenarioHarness.hpp"

#include <cli/CopyTextBuilder.hpp>

#include "ScenarioData.hpp"

#include <gtest/gtest.h>

#include <string>
#include <vector>

using namespace parserlog::native::cli;
using namespace parserlog::native::cli::test;

namespace {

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

// --- The harness itself ----------------------------------------------------

TEST(ScenarioHarnessTest, FailureMessageContainsStepExpectationAndScreenDump)
{
    ScenarioEnv env(sampleLogContent());
    Scenario scenario(env.app(), env.terminal(), env.clipboard(), "проверка помощника");
    scenario.applyPattern("ERROR").expectScreenContains("Найдено: 5");

    env.app().render();
    const std::string message = describeFailure(7, "проверка помощника", "экран содержит 'XYZ'", env.app().lastFrame(),
                                                env.clipboard().text());
    EXPECT_NE(std::string::npos, message.find("шаг 7")) << message;
    EXPECT_NE(std::string::npos, message.find("экран содержит 'XYZ'")) << message;
    EXPECT_NE(std::string::npos, message.find("проверка помощника")) << message;
    // The dump carries the screen text and the style map of every row.
    EXPECT_NE(std::string::npos, message.find("--- экран")) << message;
    EXPECT_NE(std::string::npos, message.find("Найдено: 5")) << message;
    EXPECT_NE(std::string::npos, message.find("XXXXX")) << message << "style map of the selected row";
    EXPECT_NE(std::string::npos, message.find("--- буфер обмена ---")) << message;
}

TEST(ScenarioHarnessTest, DumpFrameTrimsTextButKeepsFullWidthStyleMap)
{
    ScenarioEnv env(sampleLogContent(), 140, 26);
    Scenario scenario(env.app(), env.terminal(), env.clipboard());
    scenario.applyPattern("ERROR").expectScreenContains("Найдено: 5");
    const ScreenFrame &frame = env.app().lastFrame();
    ASSERT_EQ(26u, frame.lines.size());
    ASSERT_EQ(140, frame.width);
    const std::string dump = dumpFrame(frame);
    // Two lines per row: text then the style map. The text carries no
    // trailing blanks (golden files stay free of trailing whitespace); the
    // map spans the full width so that styles of blank cells stay visible.
    std::istringstream in(dump);
    std::string text;
    std::string map;
    std::size_t rows = 0;
    while (std::getline(in, text) && std::getline(in, map))
    {
        ASSERT_LT(rows, frame.lines.size());
        const std::string plain = TableView::plainText(frame.lines[rows]);
        EXPECT_EQ(plain.substr(0, text.size()), text) << "row " << rows;
        EXPECT_EQ(std::string::npos, plain.find_first_not_of(' ', text.size())) << "row " << rows;
        EXPECT_EQ(140u, map.size()) << "row " << rows << ": map '" << map << "'";
        EXPECT_EQ(std::string::npos, map.find_first_not_of(".HSXME#s")) << "row " << rows;
        ++rows;
    }
    EXPECT_EQ(26u, rows);
    EXPECT_EQ(std::string::npos, dump.find(" \n")) << "no line ends with a blank";
    // The selected first match stays inverted up to the right edge of its map.
    const std::size_t selected = dump.find("ERROR multi ERROR match 3\n");
    ASSERT_NE(std::string::npos, selected);
    const std::size_t mapStart = dump.find('\n', selected) + 1;
    ASSERT_NE(std::string::npos, dump.find("XXXXXSSSSSSSXXXXX", mapStart));
    EXPECT_EQ('S', dump[mapStart + 139]);
    // The search line carries the status style for the mode indicator.
    EXPECT_NE(std::string::npos, map.find('s')) << "search line map: '" << map << "'";
}

TEST(ScenarioHarnessTest, StepCounterNumbersActionsAndExpectations)
{
    ScenarioEnv env(inputLogContent());
    Scenario scenario(env.app(), env.terminal(), env.clipboard());
    EXPECT_EQ(0, scenario.step());
    scenario.applyPattern("ERROR");
    EXPECT_EQ(3, scenario.step());
    scenario.expectScreenContains("Найдено: 2").expectRowStyle(14, TextStyle::SelectedHighlight);
    EXPECT_EQ(5, scenario.step());
}

// --- Input: '/' pre-fills, Shift+/ clears (checklist 7.2) -------------------

TEST(ScenarioHarnessTest, SearchInputPrefillsOldPatternAndClearsWithShiftSlash)
{
    ScenarioEnv env(inputLogContent());
    Scenario scenario(env.app(), env.terminal(), env.clipboard(), "ввод шаблона");
    scenario.applyPattern("ERROR")
        .expectScreenContains("Найдено: 2")
        // '/' pre-fills the previous pattern; editing and Esc keep the active search.
        .press(Key::Slash)
        .expectInputBuffer("ERROR")
        .expectScreenContains("/ERROR")
        .type(" target 4")
        .expectInputBuffer("ERROR target 4")
        .press(Key::Esc)
        .expectState(AppState::Normal)
        .expectScreenContains("Найдено: 2")
        // Shift+/ clears the inherited line and allows a fresh pattern.
        .press(Key::ShiftSlash)
        .expectInputBuffer("")
        .type("ordinary")
        .enter()
        .expectState(AppState::Normal)
        .expectScreenContains("Поиск: ordinary")
        .expectScreenContains("Найдено: 2");
}

TEST(ScenarioHarnessTest, LayoutIndependentSlashCodesActivateInput)
{
    ScenarioEnv env(inputLogContent());
    Scenario scenario(env.app(), env.terminal(), env.clipboard(), "раскладка");
    // Russian layout: the physical '/' key delivers '.' as its text.
    KeyEvent slash;
    slash.key = Key::Slash;
    slash.text = ".";
    env.app().handleKey(slash);
    EXPECT_EQ(AppState::Input, env.app().state());
    // Inside input mode Shift+/ types the character instead of clearing the line.
    scenario.type("ER");
    KeyEvent question;
    question.key = Key::ShiftSlash;
    question.text = "?";
    env.app().handleKey(question);
    EXPECT_EQ("ER?", env.app().inputBuffer());
    scenario.press(Key::Esc)
        .expectState(AppState::Normal)
        .expectScreenContains("Введите /");
}

// --- Navigation with centering (checklist 8.2) ------------------------------

TEST(ScenarioHarnessTest, NavigationMovesOverMatchesAndRecentersContext)
{
    ScenarioEnv env(sampleLogContent());
    Scenario scenario(env.app(), env.terminal(), env.clipboard(), "навигация");
    scenario.applyPattern("ERROR")
        .expectScreenContains("Найдено: 5")
        .expectScreenContains("ordinary message 2")
        .expectRowStyle(0, TextStyle::Header)
        .press(Key::Down)
        .expectSelection(1)
        // Context around line 6 is clamped to physical lines 1..12.
        .expectScreenContains("preamble raw line")
        .expectScreenContains("ordinary message 12")
        .expectScreenDoesNotContain("ordinary message 13")
        .press(Key::Down)
        .expectSelection(2)
        // Context around line 10 is centered on physical lines 4..15.
        .expectScreenContains("ordinary message 4")
        .expectScreenContains("ERROR hit 10")
        .expectScreenContains("ordinary message 15")
        .expectScreenDoesNotContain("ordinary message 16")
        .type("j")
        .expectSelection(3)
        .type("k")
        .expectSelection(2)
        .press(Key::End)
        .expectSelection(4)
        .press(Key::Home)
        .expectSelection(0)
        // PgDn/PgUp move by the lower viewport and re-center the selection.
        .press(Key::PageDown)
        .expectSelection(4)
        .press(Key::PageUp)
        .expectSelection(0);
}

TEST(ScenarioHarnessTest, LowerListCentersSelectionAndRecalculatesOnResize)
{
    ScenarioEnv env(largeLogContent(), 100, 24);
    Scenario scenario(env.app(), env.terminal(), env.clipboard(), "список и размер");
    scenario.applyPattern("ERROR").expectScreenContains("Найдено: 20");
    for (int i = 0; i < 10; ++i)
        scenario.press(Key::Down);
    scenario.expectSelection(10)
        .expectScreenContains("ERROR hit 110")
        // Height 14: the search line, the lower header and the selected context row stay visible.
        .resize(100, 14)
        .expectScreenContains("Поиск: ERROR")
        .expectScreenContains("Найдено: 20")
        .expectScreenContains("ERROR hit 110")
        .resize(100, 24)
        .expectScreenContains("Поиск: ERROR")
        .expectSelection(10)
        .expectScreenContains("ERROR hit 110");
}

// --- Context mode t (checklist 7.2/8.2) ------------------------------------

TEST(ScenarioHarnessTest, ToggleThreadContextMode)
{
    ScenarioEnv env(sampleLogContent());
    Scenario scenario(env.app(), env.terminal(), env.clipboard(), "режим t");
    scenario.applyPattern("ERROR")
        .press(Key::Home)
        .type("t")
        .expectScreenContains("Контекст (только поток выделенной строки)")
        .expectScreenContains("ordinary message 20")
        .expectScreenDoesNotContain("ordinary message 2 ")
        .expectScreenDoesNotContain("ordinary message 11 ")
        .type("t")
        .expectScreenContains("Контекст (все потоки)")
        .expectScreenContains("ordinary message 2 ");
    EXPECT_EQ(ContextMode::AllThreads, env.app().contextMode());
    env.app().handleKey(KeyEvent{Key::Char, "t", false});
    const std::vector<ContextLine> threadContext =
        env.app().contextBuilder().build(env.app().search().lineAt(0), ContextMode::SameThread);
    EXPECT_EQ((std::vector<std::uint64_t>{3, 7, 10, 13, 16, 20}), physicalNumbers(threadContext));
}

// --- Copy and marks (checklist 8.2) ----------------------------------------

TEST(ScenarioHarnessTest, CtrlCCopiesRawContextWithoutColumnsAndKeepsRunning)
{
    ScenarioEnv env(sampleLogContent());
    Scenario scenario(env.app(), env.terminal(), env.clipboard(), "Ctrl+C");
    scenario.applyPattern("ERROR")
        .press(Key::CtrlC)
        .expectClipboardText(expectedRawRange(env.document(), 1, 8))
        .expectRunning(true)
        .expectScreenContains("Скопировано строк: 8")
        .press(Key::End)
        .press(Key::CtrlC)
        .expectClipboardText(expectedRawRange(env.document(), 16, 21))
        .expectClipboardContains("trailer non-format");
    EXPECT_EQ(std::string::npos, env.clipboard().text().find("Найдено"));
}

TEST(ScenarioHarnessTest, MarksSnapshotLinesAndCtrlShiftCCopiesGroupsInFileOrder)
{
    ScenarioEnv env(sampleLogContent());
    Scenario scenario(env.app(), env.terminal(), env.clipboard(), "пометки");
    scenario.applyPattern("ERROR")
        .press(Key::CtrlM)
        .expectMarksCount(1)
        .expectScreenContains("Контекст (все потоки) *")
        .press(Key::Down)
        .press(Key::Down)
        .press(Key::CtrlM)
        .expectMarksCount(2)
        // Switching t afterwards does not change the snapshots.
        .type("t")
        .expectMarksCount(2)
        .press(Key::End)
        .press(Key::CtrlM)
        .expectMarksCount(3)
        .press(Key::CtrlShiftC)
        .expectRunning(true)
        .expectScreenContains("Скопировано групп: 3");
    const std::string sep = CopyTextBuilder::lineSeparator();
    const std::string expectedGroups = expectedRawRange(env.document(), 1, 8) + sep + "-----" + sep +
                                       expectedRawRange(env.document(), 5, 15) + sep + "-----" + sep +
                                       expectedRawLines(env.document(), {4, 8, 11, 14, 18, 21});
    EXPECT_EQ(expectedGroups, env.clipboard().text());
}

TEST(ScenarioHarnessTest, InvalidRegexKeepsResultsMarksAndHighlight)
{
    ScenarioEnv env(sampleLogContent());
    Scenario scenario(env.app(), env.terminal(), env.clipboard(), "ошибка regex");
    scenario.applyPattern("ERROR")
        .press(Key::CtrlM)
        .press(Key::Slash)
        .type("[")
        .enter()
        .expectState(AppState::Input)
        .expectScreenContains("Ошибка регулярного выражения")
        .expectRowStyle(25, TextStyle::Error)
        .expectScreenContains("Найдено: 5")
        .expectMarksCount(1)
        .press(Key::Esc)
        .expectState(AppState::Normal)
        .expectMarksCount(1);
}

// --- Reset r / Esc (checklist 7.2/8.2) -------------------------------------

TEST(ScenarioHarnessTest, ResetByRAndEscReturnsToEmptyScreen)
{
    ScenarioEnv env(sampleLogContent());
    Scenario scenario(env.app(), env.terminal(), env.clipboard(), "сброс");
    scenario.applyPattern("ERROR")
        .press(Key::CtrlM)
        .type("r")
        .expectMarksCount(0)
        .expectScreenContains("Введите /")
        .expectScreenDoesNotContain("Найдено:")
        .expectScreenDoesNotContain("ERROR hit")
        .applyPattern("ERROR")
        .press(Key::CtrlM)
        .press(Key::Esc)
        .expectMarksCount(0)
        .expectScreenContains("Введите /")
        .expectScreenDoesNotContain("ordinary message")
        .expectRunning(true);
}

// --- Horizontal scrolling (checklist 9) ------------------------------------

TEST(ScenarioHarnessTest, HorizontalScrollMovesOnlyTheTextColumn)
{
    ScenarioEnv env(longLineLogContent(), 70, 26);
    Scenario scenario(env.app(), env.terminal(), env.clipboard(), "прокрутка");
    scenario.applyPattern("ERROR")
        .expectScreenContains("Найдено: 2")
        .expectScreenDoesNotContain("ERROR target")
        .expectScreenContains("12:00:03")
        .expectScreenContains("WARN")
        // Before scrolling the match is outside the visible text: the selected
        // row is inverted but carries no highlight segments.
        .expectRowStyle(14, TextStyle::Selected)
        .expectRowStyle(15, TextStyle::Normal);
    for (int i = 0; i < 70; ++i)
        scenario.press(Key::Right);
    scenario.expectScreenContains("ERROR target")
        .expectRowStyle(14, TextStyle::SelectedHighlight)
        .expectRowStyle(15, TextStyle::Highlight)
        // Fixed columns stay in place while the text scrolls.
        .expectScreenContains("12:00:03")
        .expectScreenContains("WARN")
        // Ctrl+C still copies the full raw line, not the scrolled view.
        .press(Key::CtrlC)
        .expectClipboardContains("ERROR target")
        .expectClipboardText(expectedRawRange(env.document(), 1, 8))
        // Moving to another match resets the horizontal offset.
        .press(Key::Down)
        .expectScreenDoesNotContain("ERROR target");
}

// --- Only q exits -----------------------------------------------------------

TEST(ScenarioHarnessTest, OnlyQExits)
{
    ScenarioEnv env(sampleLogContent());
    Scenario scenario(env.app(), env.terminal(), env.clipboard(), "выход");
    scenario.applyPattern("ERROR")
        .press(Key::CtrlC)
        .press(Key::CtrlM)
        .press(Key::CtrlShiftC)
        .press(Key::Esc)
        .expectRunning(true)
        .type("q")
        .expectRunning(false);
}

// --- Empty template (checklist 7.2) ----------------------------------------

TEST(ScenarioHarnessTest, EmptyTemplateShowsAllLinesWithoutHighlight)
{
    ScenarioEnv env(sampleLogContent());
    Scenario scenario(env.app(), env.terminal(), env.clipboard(), "пустой шаблон");
    scenario.expectScreenContains("Введите /")
        .expectScreenDoesNotContain("preamble raw line")
        .applyPattern("")
        .expectScreenContains("Найдено: 21")
        .expectScreenContains("preamble raw line")
        .expectScreenContains("separator non-format");
    EXPECT_FALSE(frameHasStyle(env.app().lastFrame(), TextStyle::Highlight));
    EXPECT_FALSE(frameHasStyle(env.app().lastFrame(), TextStyle::SelectedHighlight));
}
