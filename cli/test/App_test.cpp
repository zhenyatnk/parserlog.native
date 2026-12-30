#include <cli/App.hpp>
#include <cli/Clipboard.hpp>
#include <cli/CopyTextBuilder.hpp>
#include <cli/LogDocument.hpp>
#include <cli/SearchHistoryStore.hpp>
#include <cli/Terminal.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "TestUtil.hpp"

using namespace parserlog::native::cli;
using parserlog::native::cli::test::TempDir;
using parserlog::native::cli::test::TempFile;

namespace {

std::string formatted(int second, int thread, const std::string &message)
{
    char time[16];
    std::snprintf(time, sizeof(time), "12:00:%02d", second % 60);
    return std::string(time) + "\t0x" + std::to_string(thread) + "\tINFO\tcmp\t" + message;
}

std::string makeTraceLog(int count)
{
    std::string content;
    for (int i = 1; i <= count; ++i)
    {
        content += formatted(i, (i % 3) + 1,
                             (i % 10 == 0 ? "ERROR happened " : "ordinary message ") + std::to_string(i)) +
                   "\n";
    }
    return content;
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

bool frameHasStyle(const ScreenFrame &frame, TextStyle style)
{
    for (const auto &line : frame.lines)
        for (const auto &segment : line)
            if (segment.style == style && !segment.text.empty())
                return true;
    return false;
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

class FakeTerminal : public Terminal
{
public:
    void begin() override { began = true; }
    void end() override { ended = true; }
    TerminalSize size() const override { return currentSize; }
    bool readKey(KeyEvent &event) override
    {
        if (keys.empty())
            return false;
        event = keys.front();
        keys.pop_front();
        return true;
    }
    void draw(const ScreenFrame &frame) override
    {
        ++drawCount;
        lastFrame = frame;
        frames.push_back(frame);
    }

    void push(const KeyEvent &event) { keys.push_back(event); }
    void pushChar(const std::string &text)
    {
        KeyEvent event;
        event.key = Key::Char;
        event.text = text;
        keys.push_back(event);
    }
    void pushKey(Key key)
    {
        KeyEvent event;
        event.key = key;
        keys.push_back(event);
    }

    TerminalSize currentSize{100, 24};
    std::deque<KeyEvent> keys;
    std::vector<ScreenFrame> frames;
    ScreenFrame lastFrame;
    int drawCount = 0;
    bool began = false;
    bool ended = false;
};

void press(App &app, Key key)
{
    KeyEvent event;
    event.key = key;
    app.handleKey(event);
}

void type(App &app, const std::string &text)
{
    for (char c : text)
    {
        KeyEvent event;
        event.key = Key::Char;
        event.text = std::string(1, c);
        app.handleKey(event);
    }
}

KeyEvent charEvent(const std::string &text)
{
    KeyEvent event;
    event.key = Key::Char;
    event.text = text;
    return event;
}

struct AppFixture
{
    explicit AppFixture(const std::string &content, const FormatConfig &config = FormatConfig::defaultConfig())
        : file(content, "app")
    {
        open = document.open(file.path(), config, false);
    }

    TempFile file;
    bool open = false;
    LogDocument document;
    FakeTerminal terminal;
    FakeClipboard clipboard;
};

void applyPattern(App &app, const std::string &pattern)
{
    press(app, Key::ShiftSlash);
    type(app, pattern);
    press(app, Key::Enter);
}

std::string readFile(const std::string &path)
{
    std::ifstream file(std::filesystem::path(path), std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

std::vector<std::string> directoryEntries(const std::string &directory)
{
    std::vector<std::string> names;
    for (const auto &entry : std::filesystem::directory_iterator(std::filesystem::path(directory)))
        names.push_back(entry.path().filename().string());
    std::sort(names.begin(), names.end());
    return names;
}

// The history file as the store writes it for the given patterns.
std::string historyFile(const std::vector<std::string> &entries)
{
    std::string text = "{\"version\":1,\"patterns\":[";
    for (std::size_t i = 0; i < entries.size(); ++i)
    {
        if (i > 0)
            text.push_back(',');
        text += "\"" + entries[i] + "\"";
    }
    return text + "]}\n";
}

// A log opened in a temporary directory shared with the history file.
struct HistoryFixture
{
    HistoryFixture()
        : logPath(dir.writeFile("trace.log", makeTraceLog(30)))
    {
        open = document.open(logPath, FormatConfig::defaultConfig(), false, &openError);
    }

    TempDir dir{"history"};
    std::string logPath;
    bool open = false;
    std::string openError;
    LogDocument document;
    FakeTerminal terminal;
    FakeClipboard clipboard;
    // The history file next to the log; not created until something is saved.
    std::string historyPath() const { return dir.path() + "/search-history.json"; }
};

} // namespace

TEST(AppTest, InitialStateAndEmptyScreen)
{
    AppFixture fixture(makeTraceLog(30));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);
    EXPECT_EQ(AppState::Normal, app.state());
    EXPECT_EQ(ContextMode::AllThreads, app.contextMode());
    EXPECT_TRUE(app.running());
    EXPECT_TRUE(app.inputBuffer().empty());
    EXPECT_TRUE(app.statusMessage().empty());
    EXPECT_FALSE(app.threadIndex().built());

    app.render();
    ASSERT_EQ(1, fixture.terminal.drawCount);
    const ScreenFrame &frame = app.lastFrame();
    EXPECT_EQ(100, frame.width);
    EXPECT_EQ(24, frame.height);
    ASSERT_EQ(24u, frame.lines.size());
    const std::string footer = TableView::plainText(frame.lines.back());
    EXPECT_NE(std::string::npos, footer.find("/"));
    EXPECT_NE(std::string::npos, footer.find("q"));
    for (std::size_t i = 0; i + 1 < frame.lines.size(); ++i)
        EXPECT_TRUE(frame.lines[i].empty());
    const std::string all = framePlain(frame);
    for (int i = 1; i <= 30; ++i)
        EXPECT_EQ(std::string::npos, all.find("message " + std::to_string(i)));
    EXPECT_EQ(0u, fixture.document.parseCount());
    EXPECT_EQ(SearchState::None, app.search().state());
    EXPECT_FALSE(app.navigator().hasSelection());
    EXPECT_EQ(0, fixture.clipboard.copyAttempts());
    EXPECT_FALSE(fixture.terminal.began);
}

TEST(AppTest, InputModeEditingApplyingAndCancelling)
{
    AppFixture fixture(makeTraceLog(100));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);

    app.handleKey(charEvent("/"));
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_TRUE(app.inputBuffer().empty());
    app.render();
    EXPECT_EQ('/', TableView::plainText(app.lastFrame().lines.back())[0]);

    type(app, "ERR");
    EXPECT_EQ("ERR", app.inputBuffer());
    press(app, Key::Backspace);
    EXPECT_EQ("ER", app.inputBuffer());
    type(app, "R");
    EXPECT_EQ("ERR", app.inputBuffer());
    press(app, Key::Enter);
    EXPECT_EQ(AppState::Normal, app.state());
    EXPECT_TRUE(app.inputBuffer().empty());
    EXPECT_EQ(SearchState::Matches, app.search().state());
    EXPECT_EQ("ERR", app.search().pattern());
    EXPECT_EQ(10u, app.search().count());
    // "ERR" only matches the ERROR lines (line 10 and every 10th after it).
    EXPECT_EQ(10u, app.search().lineAt(app.navigator().selection()).lineNumber);
    EXPECT_TRUE(app.threadIndex().built() == false);

    // Esc cancels input and keeps previous pattern, results and selection.
    press(app, Key::Down);
    const std::uint64_t selection = app.navigator().selection();
    EXPECT_EQ(1u, selection);
    press(app, Key::ShiftSlash);
    type(app, "WARN");
    EXPECT_EQ("WARN", app.inputBuffer());
    press(app, Key::Esc);
    EXPECT_EQ(AppState::Normal, app.state());
    EXPECT_TRUE(app.inputBuffer().empty());
    EXPECT_EQ(SearchState::Matches, app.search().state());
    EXPECT_EQ("ERR", app.search().pattern());
    EXPECT_EQ(selection, app.navigator().selection());
    EXPECT_TRUE(app.statusMessage().empty());

    // Empty pattern on Enter switches to AllLines without materialising matches.
    applyPattern(app, "");
    EXPECT_EQ(AppState::Normal, app.state());
    EXPECT_EQ(SearchState::AllLines, app.search().state());
    EXPECT_TRUE(app.search().pattern().empty());
    EXPECT_TRUE(app.search().activeMatcher() == nullptr);
    EXPECT_EQ(100u, app.search().count());
    EXPECT_EQ(0u, app.navigator().selection());
    EXPECT_EQ(1u, app.search().lineAt(0).lineNumber);
    EXPECT_TRUE(app.search().store().empty());
}

TEST(AppTest, SlashPrefillsPreviousPatternAndShiftSlashClearsIt)
{
    AppFixture fixture(makeTraceLog(100));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);

    // Before any search input starts empty.
    app.handleKey(charEvent("/"));
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_TRUE(app.inputBuffer().empty());
    press(app, Key::Esc);
    EXPECT_EQ(AppState::Normal, app.state());

    applyPattern(app, "ERROR");
    ASSERT_EQ(SearchState::Matches, app.search().state());
    press(app, Key::Down);
    const std::uint64_t selection = app.navigator().selection();

    // Re-entering input with '/' restores the last applied pattern for editing.
    app.handleKey(charEvent("/"));
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_EQ("ERROR", app.inputBuffer());
    type(app, "|ordinary");
    EXPECT_EQ("ERROR|ordinary", app.inputBuffer());
    press(app, Key::Esc);
    EXPECT_EQ(AppState::Normal, app.state());
    EXPECT_EQ("ERROR", app.search().pattern());
    EXPECT_EQ(selection, app.navigator().selection());
    EXPECT_EQ(1u, selection);

    // Shift+/ opens input with an empty line instead of the previous pattern.
    press(app, Key::ShiftSlash);
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_TRUE(app.inputBuffer().empty());
    type(app, "ordinary");
    press(app, Key::Enter);
    EXPECT_EQ(SearchState::Matches, app.search().state());
    EXPECT_EQ("ordinary", app.search().pattern());

    // '/' now restores the newly applied pattern, not the older one.
    app.handleKey(charEvent("/"));
    EXPECT_EQ("ordinary", app.inputBuffer());
    press(app, Key::Esc);

    // After reset '/' prefills the last pattern from the session history.
    app.handleKey(charEvent("r"));
    EXPECT_EQ(SearchState::None, app.search().state());
    app.handleKey(charEvent("/"));
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_EQ("ordinary", app.inputBuffer());
    press(app, Key::Esc);

    // Cancelling an invalid prefilled edit keeps the previous pattern for the next '/'.
    applyPattern(app, "ERROR");
    app.handleKey(charEvent("/"));
    EXPECT_EQ("ERROR", app.inputBuffer());
    type(app, "[");
    press(app, Key::Enter);
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_EQ("ERROR[", app.inputBuffer());
    EXPECT_FALSE(app.search().error().empty());
    press(app, Key::Esc);
    EXPECT_EQ(AppState::Normal, app.state());
    EXPECT_EQ("ERROR", app.search().pattern());
    app.handleKey(charEvent("/"));
    EXPECT_EQ("ERROR", app.inputBuffer());
    press(app, Key::Esc);
}

TEST(AppTest, SlashAndShiftSlashAreLayoutIndependent)
{
    AppFixture fixture(makeTraceLog(100));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);
    applyPattern(app, "ERROR");

    // A layout may produce another character on the physical slash key; the
    // dedicated key codes still activate input without inserting that character.
    KeyEvent nonUsSlash;
    nonUsSlash.key = Key::Slash;
    nonUsSlash.text = ".";
    app.handleKey(nonUsSlash);
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_EQ("ERROR", app.inputBuffer());
    press(app, Key::Esc);

    KeyEvent nonUsShiftSlash;
    nonUsShiftSlash.key = Key::ShiftSlash;
    nonUsShiftSlash.text = ",";
    app.handleKey(nonUsShiftSlash);
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_TRUE(app.inputBuffer().empty());

    // Inside input mode Shift+/ is a normal printable character (e.g. '?'),
    // not a clear command.
    type(app, "ER");
    KeyEvent question;
    question.key = Key::ShiftSlash;
    question.text = "?";
    app.handleKey(question);
    EXPECT_EQ("ER?", app.inputBuffer());
    press(app, Key::Enter);
    EXPECT_EQ(AppState::Normal, app.state());
    EXPECT_EQ("ER?", app.search().pattern());
    EXPECT_EQ(SearchState::Matches, app.search().state());
}

// --- Search pattern history -------------------------------------------------

TEST(AppTest, SlashPrefillsLastHistoryPatternAfterResetByRAndEsc)
{
    AppFixture fixture(makeTraceLog(100));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);
    applyPattern(app, "ERROR");
    applyPattern(app, "ordinary");

    // 'r' clears the screen but keeps the history: '/' offers the last pattern.
    app.handleKey(charEvent("r"));
    EXPECT_EQ(SearchState::None, app.search().state());
    app.handleKey(charEvent("/"));
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_EQ("ordinary", app.inputBuffer());
    press(app, Key::Up);
    EXPECT_EQ("ERROR", app.inputBuffer());
    press(app, Key::Esc);
    EXPECT_EQ(AppState::Normal, app.state());

    // Re-applying ERROR makes it the last pattern; Esc outside input keeps the history too.
    applyPattern(app, "ERROR");
    press(app, Key::Esc);
    EXPECT_EQ(SearchState::None, app.search().state());
    app.handleKey(charEvent("/"));
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_EQ("ERROR", app.inputBuffer());
    press(app, Key::Esc);

    // Shift+/ still starts from an empty line after a reset.
    press(app, Key::ShiftSlash);
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_TRUE(app.inputBuffer().empty());
    press(app, Key::Esc);

    EXPECT_EQ((std::vector<std::string>{"ordinary", "ERROR"}), app.history().entries());
}

TEST(AppTest, HistoryRecordsAppliedPatternsInOrderAndMovesReappliedToEnd)
{
    AppFixture fixture(makeTraceLog(100));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);
    EXPECT_TRUE(app.history().empty());

    applyPattern(app, "ERROR");
    applyPattern(app, "ordinary");
    applyPattern(app, "ERROR happened");
    EXPECT_EQ((std::vector<std::string>{"ERROR", "ordinary", "ERROR happened"}), app.history().entries());

    // A re-applied pattern is not duplicated: it becomes the last one.
    applyPattern(app, "ERROR");
    EXPECT_EQ((std::vector<std::string>{"ordinary", "ERROR happened", "ERROR"}), app.history().entries());
    ASSERT_TRUE(app.history().last().has_value());
    EXPECT_EQ("ERROR", app.history().last().value());
}

TEST(AppTest, HistorySkipsInvalidRegexButKeepsZeroMatchAndEmptyPatterns)
{
    AppFixture fixture(makeTraceLog(100));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);

    applyPattern(app, "ERROR");
    EXPECT_EQ((std::vector<std::string>{"ERROR"}), app.history().entries());

    // A regex error leaves the history untouched.
    press(app, Key::ShiftSlash);
    type(app, "[");
    press(app, Key::Enter);
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_FALSE(app.search().error().empty());
    EXPECT_EQ((std::vector<std::string>{"ERROR"}), app.history().entries());
    press(app, Key::Esc);
    EXPECT_EQ(AppState::Normal, app.state());

    // Zero matches is a successful application.
    applyPattern(app, "zzz-no-such-text");
    EXPECT_EQ(SearchState::Empty, app.search().state());
    EXPECT_EQ((std::vector<std::string>{"ERROR", "zzz-no-such-text"}), app.history().entries());

    // So is the empty pattern.
    applyPattern(app, "");
    EXPECT_EQ(SearchState::AllLines, app.search().state());
    EXPECT_EQ((std::vector<std::string>{"ERROR", "zzz-no-such-text", ""}), app.history().entries());
    ASSERT_TRUE(app.history().last().has_value());
    EXPECT_EQ("", app.history().last().value());
}

TEST(AppTest, InputArrowsBrowseHistoryFromMatchingText)
{
    AppFixture fixture(makeTraceLog(100));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);
    applyPattern(app, "ERR");
    applyPattern(app, "WARN");
    applyPattern(app, "INFO");
    ASSERT_EQ(SearchState::Matches, app.search().state());
    press(app, Key::Down);
    ASSERT_EQ(1u, app.navigator().selection());

    press(app, Key::Slash);
    EXPECT_EQ("INFO", app.inputBuffer());
    press(app, Key::Up);
    EXPECT_EQ("WARN", app.inputBuffer());
    press(app, Key::Up);
    EXPECT_EQ("ERR", app.inputBuffer());
    // Beyond the oldest entry nothing changes.
    press(app, Key::Up);
    EXPECT_EQ("ERR", app.inputBuffer());
    press(app, Key::Down);
    EXPECT_EQ("WARN", app.inputBuffer());
    press(app, Key::Down);
    EXPECT_EQ("INFO", app.inputBuffer());
    // Beyond the newest entry nothing changes.
    press(app, Key::Down);
    EXPECT_EQ("INFO", app.inputBuffer());

    // Browsing changes only the input text.
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_EQ("INFO", app.search().pattern());
    EXPECT_EQ(SearchState::Matches, app.search().state());
    EXPECT_EQ(1u, app.navigator().selection());
}

TEST(AppTest, InputArrowsFromUnknownTextGiveLastOnUpAndNothingOnDown)
{
    AppFixture fixture(makeTraceLog(100));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);
    applyPattern(app, "ERR");
    applyPattern(app, "WARN");
    applyPattern(app, "INFO");

    // Shift+/ starts with an empty line, which is not in the history.
    press(app, Key::ShiftSlash);
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_TRUE(app.inputBuffer().empty());
    press(app, Key::Down);
    EXPECT_TRUE(app.inputBuffer().empty());
    press(app, Key::Up);
    EXPECT_EQ("INFO", app.inputBuffer());
    press(app, Key::Up);
    EXPECT_EQ("WARN", app.inputBuffer());

    // Edited text is a new position: 'Down' does nothing, 'Up' restarts from the last entry.
    type(app, "x");
    EXPECT_EQ("WARNx", app.inputBuffer());
    press(app, Key::Down);
    EXPECT_EQ("WARNx", app.inputBuffer());
    press(app, Key::Up);
    EXPECT_EQ("INFO", app.inputBuffer());
}

TEST(AppTest, InputArrowsDoNothingWithEmptyHistory)
{
    AppFixture fixture(makeTraceLog(100));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);
    ASSERT_TRUE(app.history().empty());

    app.handleKey(charEvent("/"));
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_TRUE(app.inputBuffer().empty());
    press(app, Key::Up);
    press(app, Key::Down);
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_TRUE(app.inputBuffer().empty());

    type(app, "ab");
    press(app, Key::Up);
    EXPECT_EQ("ab", app.inputBuffer());
    press(app, Key::Down);
    EXPECT_EQ("ab", app.inputBuffer());
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_TRUE(app.history().empty());
}

TEST(AppTest, InputArrowsKeepRegexErrorSelectionAndScrollOffset)
{
    const std::string longMessage = std::string(80, 'a') + "ERROR target " + std::string(50, 'z');
    std::string content;
    for (int i = 1; i <= 10; ++i)
        content += formatted(i, (i % 3) + 1, longMessage + " " + std::to_string(i)) + "\n";
    AppFixture fixture(content);
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);

    applyPattern(app, "zzz-no-such-text");
    applyPattern(app, "ERROR");
    app.render();
    press(app, Key::Down);
    ASSERT_EQ(1u, app.navigator().selection());
    for (int i = 0; i < 5; ++i)
        press(app, Key::Right);
    ASSERT_EQ(5, app.textScrollOffset());

    // An invalid edit keeps the input mode and shows the regex error.
    press(app, Key::Slash);
    EXPECT_EQ("ERROR", app.inputBuffer());
    type(app, "[");
    press(app, Key::Enter);
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_EQ("ERROR[", app.inputBuffer());
    ASSERT_FALSE(app.search().error().empty());

    // Browsing replaces the text only: the error, selection and offset stay.
    press(app, Key::Up);
    EXPECT_EQ("ERROR", app.inputBuffer());
    press(app, Key::Up);
    EXPECT_EQ("zzz-no-such-text", app.inputBuffer());
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_FALSE(app.search().error().empty());
    EXPECT_EQ("ERROR", app.search().pattern());
    EXPECT_EQ(1u, app.navigator().selection());
    EXPECT_EQ(5, app.textScrollOffset());
    app.render();
    const std::string footer = TableView::plainText(app.lastFrame().lines.back());
    EXPECT_NE(std::string::npos, footer.find("Ошибка регулярного выражения"));
    EXPECT_NE(std::string::npos, footer.find("/zzz-no-such-text"));

    // Esc cancels the input and clears the error; the rest stays as it was.
    press(app, Key::Esc);
    EXPECT_EQ(AppState::Normal, app.state());
    EXPECT_TRUE(app.search().error().empty());
    EXPECT_EQ(5, app.textScrollOffset());
    EXPECT_EQ(1u, app.navigator().selection());
}

TEST(AppTest, HistoryPositionIsNotKeptBetweenInputSessions)
{
    AppFixture fixture(makeTraceLog(100));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);
    applyPattern(app, "ERR");
    applyPattern(app, "WARN");
    applyPattern(app, "INFO");

    // Walk to WARN, leave, come back: '/' starts from the last pattern again.
    press(app, Key::Slash);
    EXPECT_EQ("INFO", app.inputBuffer());
    press(app, Key::Up);
    EXPECT_EQ("WARN", app.inputBuffer());
    press(app, Key::Esc);
    press(app, Key::Slash);
    EXPECT_EQ("INFO", app.inputBuffer());
    press(app, Key::Up);
    EXPECT_EQ("WARN", app.inputBuffer());
    press(app, Key::Down);
    EXPECT_EQ("INFO", app.inputBuffer());
    press(app, Key::Esc);

    // Walk to the oldest entry, leave, come back: 'Down' has nothing newer.
    press(app, Key::Slash);
    EXPECT_EQ("INFO", app.inputBuffer());
    press(app, Key::Up);
    press(app, Key::Up);
    EXPECT_EQ("ERR", app.inputBuffer());
    press(app, Key::Esc);
    press(app, Key::Slash);
    EXPECT_EQ("INFO", app.inputBuffer());
    press(app, Key::Down);
    EXPECT_EQ("INFO", app.inputBuffer());
}

TEST(AppTest, EnterAppliesBrowsedTextAndEscCancelsIt)
{
    AppFixture fixture(makeTraceLog(100));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);
    applyPattern(app, "ERR");
    applyPattern(app, "WARN");
    ASSERT_EQ("WARN", app.search().pattern());

    // Enter applies the browsed text and moves it to the end of the history.
    press(app, Key::Slash);
    EXPECT_EQ("WARN", app.inputBuffer());
    press(app, Key::Up);
    EXPECT_EQ("ERR", app.inputBuffer());
    press(app, Key::Enter);
    EXPECT_EQ(AppState::Normal, app.state());
    EXPECT_EQ("ERR", app.search().pattern());
    EXPECT_EQ((std::vector<std::string>{"WARN", "ERR"}), app.history().entries());

    // Esc discards the browsed text; the active pattern and the history stay.
    press(app, Key::Slash);
    EXPECT_EQ("ERR", app.inputBuffer());
    press(app, Key::Up);
    EXPECT_EQ("WARN", app.inputBuffer());
    press(app, Key::Esc);
    EXPECT_EQ(AppState::Normal, app.state());
    EXPECT_TRUE(app.inputBuffer().empty());
    EXPECT_EQ("ERR", app.search().pattern());
    EXPECT_EQ((std::vector<std::string>{"WARN", "ERR"}), app.history().entries());
}

TEST(AppTest, KAndJArePlainCharactersInInputMode)
{
    AppFixture fixture(makeTraceLog(100));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);
    applyPattern(app, "ERROR");
    press(app, Key::Down);
    ASSERT_EQ(1u, app.navigator().selection());

    // 'k' and 'j' are typed, not navigation; 'Up' from the unknown text gives the last pattern.
    press(app, Key::Slash);
    EXPECT_EQ("ERROR", app.inputBuffer());
    app.handleKey(charEvent("k"));
    app.handleKey(charEvent("j"));
    EXPECT_EQ("ERRORkj", app.inputBuffer());
    EXPECT_EQ(1u, app.navigator().selection());
    press(app, Key::Up);
    EXPECT_EQ("ERROR", app.inputBuffer());

    app.handleKey(charEvent("k"));
    EXPECT_EQ("ERRORk", app.inputBuffer());
    press(app, Key::Down);
    EXPECT_EQ("ERRORk", app.inputBuffer());
    EXPECT_EQ(1u, app.navigator().selection());
    EXPECT_EQ(AppState::Input, app.state());
}

TEST(AppTest, ArrowsOutsideInputModeStillNavigateAndKeepHistory)
{
    AppFixture fixture(makeTraceLog(100));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);
    applyPattern(app, "ERROR");
    applyPattern(app, "ordinary");

    press(app, Key::Down);
    EXPECT_EQ(1u, app.navigator().selection());
    press(app, Key::Up);
    EXPECT_EQ(0u, app.navigator().selection());
    EXPECT_EQ((std::vector<std::string>{"ERROR", "ordinary"}), app.history().entries());
    EXPECT_TRUE(app.inputBuffer().empty());
    EXPECT_EQ(AppState::Normal, app.state());
}

TEST(AppTest, HistoryIsSharedBetweenAppInstancesThroughTheStoreFile)
{
    HistoryFixture fixture;
    ASSERT_TRUE(fixture.open) << fixture.openError;
    const std::string historyPath = fixture.historyPath();

    {
        SearchHistoryStore store(historyPath);
        App first(fixture.document, fixture.terminal, fixture.clipboard, &store);
        EXPECT_TRUE(first.history().empty());
        applyPattern(first, "ERROR");
        applyPattern(first, "ordinary");
        EXPECT_EQ((std::vector<std::string>{"ERROR", "ordinary"}), first.history().entries());
    }
    ASSERT_TRUE(std::filesystem::exists(std::filesystem::path(historyPath)));

    // The next App starts with what the previous one left in the file.
    SearchHistoryStore store(historyPath);
    App second(fixture.document, fixture.terminal, fixture.clipboard, &store);
    EXPECT_EQ((std::vector<std::string>{"ERROR", "ordinary"}), second.history().entries());
    second.handleKey(charEvent("/"));
    EXPECT_EQ(AppState::Input, second.state());
    EXPECT_EQ("ordinary", second.inputBuffer());
    press(second, Key::Up);
    EXPECT_EQ("ERROR", second.inputBuffer());
    press(second, Key::Esc);
    applyPattern(second, "ERROR");
    EXPECT_EQ((std::vector<std::string>{"ordinary", "ERROR"}), second.history().entries());
    EXPECT_EQ(historyFile({"ordinary", "ERROR"}), readFile(historyPath));

    // Without a store the history is the App's own: nothing is read from the file.
    App third(fixture.document, fixture.terminal, fixture.clipboard);
    EXPECT_TRUE(third.history().empty());
    third.handleKey(charEvent("/"));
    EXPECT_TRUE(third.inputBuffer().empty());
    press(third, Key::Esc);
}

TEST(AppTest, AmbiguousCrInInputModeAppliesAndRecordsHistory)
{
    AppFixture fixture(makeTraceLog(100));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);
    applyPattern(app, "ERROR");

    // On POSIX a bare CR arrives as an ambiguous Ctrl+M: inside input mode it is Enter.
    press(app, Key::ShiftSlash);
    type(app, "ordinary");
    KeyEvent carriageReturn;
    carriageReturn.key = Key::CtrlM;
    carriageReturn.ambiguousCr = true;
    app.handleKey(carriageReturn);
    EXPECT_EQ(AppState::Normal, app.state());
    EXPECT_TRUE(app.inputBuffer().empty());
    EXPECT_EQ("ordinary", app.search().pattern());
    EXPECT_EQ(SearchState::Matches, app.search().state());
    EXPECT_EQ((std::vector<std::string>{"ERROR", "ordinary"}), app.history().entries());

    // The same key through the invalid-regex path: applied by CR, rejected, not recorded.
    press(app, Key::ShiftSlash);
    type(app, "[");
    app.handleKey(carriageReturn);
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_FALSE(app.search().error().empty());
    EXPECT_EQ((std::vector<std::string>{"ERROR", "ordinary"}), app.history().entries());
    press(app, Key::Esc);
    EXPECT_EQ(AppState::Normal, app.state());

    // Without the ambiguity Ctrl+M is not Enter: the text stays unapplied and unrecorded.
    app.handleKey(charEvent("/"));
    EXPECT_EQ("ordinary", app.inputBuffer());
    type(app, " line");
    press(app, Key::CtrlM);
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_EQ("ordinary line", app.inputBuffer());
    EXPECT_EQ("ordinary", app.search().pattern());
    EXPECT_EQ((std::vector<std::string>{"ERROR", "ordinary"}), app.history().entries());
}

TEST(AppTest, InvalidRegexIsNotRecordedAndSingleEntryHistoryDoesNotBrowse)
{
    AppFixture fixture(makeTraceLog(100));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);
    applyPattern(app, "ERR");
    ASSERT_EQ((std::vector<std::string>{"ERR"}), app.history().entries());

    // The invalid pattern is neither applied nor recorded.
    press(app, Key::ShiftSlash);
    type(app, "[");
    press(app, Key::Enter);
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_EQ("[", app.inputBuffer());
    EXPECT_FALSE(app.search().error().empty());
    EXPECT_EQ((std::vector<std::string>{"ERR"}), app.history().entries());
    press(app, Key::Esc);
    EXPECT_EQ(AppState::Normal, app.state());
    EXPECT_TRUE(app.search().error().empty());

    // '/' still offers ERR, and with a single entry neither arrow changes the text.
    app.handleKey(charEvent("/"));
    EXPECT_EQ("ERR", app.inputBuffer());
    press(app, Key::Up);
    EXPECT_EQ("ERR", app.inputBuffer());
    press(app, Key::Down);
    EXPECT_EQ("ERR", app.inputBuffer());
    EXPECT_EQ(AppState::Input, app.state());
    press(app, Key::Esc);
    EXPECT_EQ((std::vector<std::string>{"ERR"}), app.history().entries());
}

TEST(AppTest, CancelledTypedTextIsNotRecorded)
{
    AppFixture fixture(makeTraceLog(100));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);
    applyPattern(app, "ERR");
    ASSERT_EQ((std::vector<std::string>{"ERR"}), app.history().entries());

    // Typing a new text and cancelling it leaves the history as it was.
    press(app, Key::ShiftSlash);
    type(app, "ABC");
    EXPECT_EQ("ABC", app.inputBuffer());
    press(app, Key::Esc);
    EXPECT_EQ(AppState::Normal, app.state());
    EXPECT_TRUE(app.inputBuffer().empty());
    EXPECT_EQ((std::vector<std::string>{"ERR"}), app.history().entries());

    // '/' offers ERR, not the cancelled ABC, and cancelling again changes nothing.
    app.handleKey(charEvent("/"));
    EXPECT_EQ("ERR", app.inputBuffer());
    press(app, Key::Esc);
    EXPECT_EQ((std::vector<std::string>{"ERR"}), app.history().entries());
}

TEST(AppTest, BackspaceAfterBrowsingRecomputesPositionFromText)
{
    AppFixture fixture(makeTraceLog(100));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);
    applyPattern(app, "ERR");
    applyPattern(app, "WARN");
    applyPattern(app, "INFO");

    // The browsed text is edited with Backspace: it is no longer a history entry.
    app.handleKey(charEvent("/"));
    EXPECT_EQ("INFO", app.inputBuffer());
    press(app, Key::Up);
    EXPECT_EQ("WARN", app.inputBuffer());
    press(app, Key::Backspace);
    EXPECT_EQ("WAR", app.inputBuffer());
    press(app, Key::Down);
    EXPECT_EQ("WAR", app.inputBuffer());
    press(app, Key::Up);
    EXPECT_EQ("INFO", app.inputBuffer());

    // Backspace down to the empty line: without an empty entry it is unknown text too.
    press(app, Key::Backspace);
    press(app, Key::Backspace);
    press(app, Key::Backspace);
    press(app, Key::Backspace);
    EXPECT_TRUE(app.inputBuffer().empty());
    press(app, Key::Down);
    EXPECT_TRUE(app.inputBuffer().empty());
    press(app, Key::Up);
    EXPECT_EQ("INFO", app.inputBuffer());
    EXPECT_EQ(AppState::Input, app.state());
}

// --- Persistence of the history ----------------------------------------------

TEST(AppTest, HistoryFileIsWrittenImmediatelyAfterEachApply)
{
    HistoryFixture fixture;
    ASSERT_TRUE(fixture.open) << fixture.openError;
    const std::string historyPath = fixture.historyPath();
    SearchHistoryStore store(historyPath);
    App app(fixture.document, fixture.terminal, fixture.clipboard, &store);
    ASSERT_EQ((std::vector<std::string>{"trace.log"}), directoryEntries(fixture.dir.path()));

    // After every successful Enter the file already holds the whole history,
    // so even an abnormal exit loses nothing.
    applyPattern(app, "ERROR");
    EXPECT_EQ(historyFile({"ERROR"}), readFile(historyPath));
    applyPattern(app, "ordinary");
    EXPECT_EQ(historyFile({"ERROR", "ordinary"}), readFile(historyPath));
    applyPattern(app, "");
    EXPECT_EQ(historyFile({"ERROR", "ordinary", ""}), readFile(historyPath));
    EXPECT_EQ((std::vector<std::string>{"search-history.json", "trace.log"}), directoryEntries(fixture.dir.path()));
    EXPECT_TRUE(app.running());

    // A regex error changes neither the history nor the file.
    press(app, Key::ShiftSlash);
    type(app, "[");
    press(app, Key::Enter);
    EXPECT_EQ(historyFile({"ERROR", "ordinary", ""}), readFile(historyPath));
    press(app, Key::Esc);

    // Leaving the input by Esc does not write either.
    app.handleKey(charEvent("/"));
    press(app, Key::Esc);
    EXPECT_EQ(historyFile({"ERROR", "ordinary", ""}), readFile(historyPath));
}

TEST(AppTest, NoHistoryStoreKeepsHistoryInMemoryOnlyAndLeavesFilesUntouched)
{
    HistoryFixture fixture;
    ASSERT_TRUE(fixture.open) << fixture.openError;
    // A history file left by an earlier run: without a store (--no-history)
    // it is neither read nor changed.
    const std::string historyPath = fixture.dir.writeFile("search-history.json", historyFile({"ERR", "WARN"}));
    const std::string before = readFile(historyPath);

    App app(fixture.document, fixture.terminal, fixture.clipboard, nullptr);
    EXPECT_TRUE(app.history().empty());
    app.handleKey(charEvent("/"));
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_TRUE(app.inputBuffer().empty());
    press(app, Key::Esc);

    // The history of the session itself works as usual.
    applyPattern(app, "ERROR");
    applyPattern(app, "ordinary");
    EXPECT_EQ((std::vector<std::string>{"ERROR", "ordinary"}), app.history().entries());
    press(app, Key::Slash);
    EXPECT_EQ("ordinary", app.inputBuffer());
    press(app, Key::Up);
    EXPECT_EQ("ERROR", app.inputBuffer());
    press(app, Key::Esc);
    EXPECT_TRUE(app.running());

    EXPECT_EQ(before, readFile(historyPath));
    EXPECT_EQ((std::vector<std::string>{"search-history.json", "trace.log"}), directoryEntries(fixture.dir.path()));
}

TEST(AppTest, HistoryIsLoadedFromStoreFileAndSurvivesReset)
{
    HistoryFixture fixture;
    ASSERT_TRUE(fixture.open) << fixture.openError;
    const std::string historyPath = fixture.dir.writeFile("search-history.json", historyFile({"ERR", "WARN"}));

    SearchHistoryStore store(historyPath);
    App app(fixture.document, fixture.terminal, fixture.clipboard, &store);
    EXPECT_EQ((std::vector<std::string>{"ERR", "WARN"}), app.history().entries());
    app.handleKey(charEvent("/"));
    EXPECT_EQ("WARN", app.inputBuffer());
    press(app, Key::Up);
    EXPECT_EQ("ERR", app.inputBuffer());
    press(app, Key::Esc);

    // The reset keeps the loaded history, and the file is left as it was.
    app.handleKey(charEvent("r"));
    EXPECT_EQ(SearchState::None, app.search().state());
    app.handleKey(charEvent("/"));
    EXPECT_EQ("WARN", app.inputBuffer());
    press(app, Key::Esc);
    EXPECT_EQ(historyFile({"ERR", "WARN"}), readFile(historyPath));
}

TEST(AppTest, HistoryFileOverLimitLoadsLastHundredEntries)
{
    HistoryFixture fixture;
    ASSERT_TRUE(fixture.open) << fixture.openError;
    std::vector<std::string> many;
    for (std::size_t i = 0; i <= SearchHistory::kMaxEntries; ++i)
        many.push_back("p" + std::to_string(i));
    const std::string historyPath = fixture.dir.writeFile("search-history.json", historyFile(many));

    SearchHistoryStore store(historyPath);
    App app(fixture.document, fixture.terminal, fixture.clipboard, &store);
    const std::vector<std::string> expected(many.begin() + 1, many.end());
    EXPECT_EQ(expected, app.history().entries());
    ASSERT_TRUE(app.history().last().has_value());
    EXPECT_EQ("p100", app.history().last().value());

    // The next apply writes the file with exactly the hundred newest entries.
    applyPattern(app, "ERROR");
    std::vector<std::string> after(expected.begin() + 1, expected.end());
    after.push_back("ERROR");
    EXPECT_EQ(after, app.history().entries());
    EXPECT_EQ(historyFile(after), readFile(historyPath));
}

TEST(AppTest, HistoryLimitDropsOldestAndFileKeepsHundred)
{
    HistoryFixture fixture;
    ASSERT_TRUE(fixture.open) << fixture.openError;
    const std::string historyPath = fixture.historyPath();
    SearchHistoryStore store(historyPath);
    App app(fixture.document, fixture.terminal, fixture.clipboard, &store);

    for (std::size_t i = 0; i <= SearchHistory::kMaxEntries; ++i)
        applyPattern(app, "p" + std::to_string(i));
    ASSERT_EQ(SearchHistory::kMaxEntries, app.history().entries().size());
    EXPECT_EQ("p1", app.history().entries().front());
    ASSERT_TRUE(app.history().last().has_value());
    EXPECT_EQ("p100", app.history().last().value());
    // The oldest entry is no longer reachable.
    app.handleKey(charEvent("/"));
    press(app, Key::Up);
    press(app, Key::Up);
    EXPECT_EQ("p98", app.inputBuffer());
    press(app, Key::Esc);

    // The file holds the same hundred: a new store reads them back.
    EXPECT_EQ(app.history().entries(), SearchHistoryStore(historyPath).load());
    EXPECT_EQ(historyFile(app.history().entries()), readFile(historyPath));
}

TEST(AppTest, BrokenHistoryFileGivesEmptyHistoryAndIsReplaced)
{
    HistoryFixture fixture;
    ASSERT_TRUE(fixture.open) << fixture.openError;
    const std::string historyPath =
        fixture.dir.writeFile("search-history.json", "{\"version\":2,\"patterns\":[\"strange\"]} trailing garbage");

    SearchHistoryStore store(historyPath);
    App app(fixture.document, fixture.terminal, fixture.clipboard, &store);
    EXPECT_TRUE(app.history().empty());
    app.handleKey(charEvent("/"));
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_TRUE(app.inputBuffer().empty());
    press(app, Key::Up);
    press(app, Key::Down);
    EXPECT_TRUE(app.inputBuffer().empty());
    press(app, Key::Esc);

    // The first apply replaces the foreign content with a correct file.
    applyPattern(app, "ERROR");
    EXPECT_EQ((std::vector<std::string>{"ERROR"}), app.history().entries());
    EXPECT_EQ(historyFile({"ERROR"}), readFile(historyPath));
    EXPECT_TRUE(app.running());
}

TEST(AppTest, UnavailableHistoryDirectoryKeepsHistoryInMemorySilently)
{
    HistoryFixture fixture;
    ASSERT_TRUE(fixture.open) << fixture.openError;
    // The history would live inside the log file: its directory cannot exist.
    const std::string historyPath = fixture.logPath + "/search-history.json";
    const std::string logBefore = readFile(fixture.logPath);

    SearchHistoryStore store(historyPath);
    App app(fixture.document, fixture.terminal, fixture.clipboard, &store);
    EXPECT_TRUE(app.history().empty());
    applyPattern(app, "ERROR");
    applyPattern(app, "ordinary");
    EXPECT_EQ((std::vector<std::string>{"ERROR", "ordinary"}), app.history().entries());
    press(app, Key::Slash);
    EXPECT_EQ("ordinary", app.inputBuffer());
    press(app, Key::Up);
    EXPECT_EQ("ERROR", app.inputBuffer());
    press(app, Key::Esc);
    EXPECT_TRUE(app.running());
    EXPECT_TRUE(app.statusMessage().empty());

    EXPECT_EQ(logBefore, readFile(fixture.logPath));
    EXPECT_EQ((std::vector<std::string>{"trace.log"}), directoryEntries(fixture.dir.path()));
}

TEST(AppTest, BackspaceRemovesWholeUtf8Character)
{
    TempFile file(makeTraceLog(5), "utf8input");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    FakeTerminal terminal;
    FakeClipboard clipboard;
    App app(document, terminal, clipboard);
    app.handleKey(charEvent("/"));
    type(app, "ab");
    KeyEvent cyrillic;
    cyrillic.key = Key::Char;
    cyrillic.text = "ж";
    app.handleKey(cyrillic);
    EXPECT_EQ("abж", app.inputBuffer());
    press(app, Key::Backspace);
    EXPECT_EQ("ab", app.inputBuffer());
}

TEST(AppTest, InvalidRegexKeepsPreviousStateSelectionAndHighlight)
{
    AppFixture fixture(makeTraceLog(100));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);
    applyPattern(app, "ERROR");
    press(app, Key::Down);
    ASSERT_EQ(1u, app.navigator().selection());
    app.render();
    EXPECT_TRUE(frameHasStyle(app.lastFrame(), TextStyle::SelectedHighlight));
    EXPECT_TRUE(frameHasStyle(app.lastFrame(), TextStyle::Highlight));
    const SearchMatcher *previousMatcher = app.search().activeMatcher();
    const std::string previousFooter = TableView::plainText(app.lastFrame().lines.back());

    press(app, Key::ShiftSlash);
    type(app, "[");
    press(app, Key::Enter);
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_EQ("[", app.inputBuffer());
    EXPECT_EQ(SearchState::Matches, app.search().state());
    EXPECT_EQ("ERROR", app.search().pattern());
    EXPECT_FALSE(app.search().error().empty());
    EXPECT_EQ(previousMatcher, app.search().activeMatcher());
    EXPECT_EQ(1u, app.navigator().selection());
    app.render();
    const ScreenFrame &frame = app.lastFrame();
    EXPECT_TRUE(frameHasStyle(frame, TextStyle::SelectedHighlight));
    EXPECT_TRUE(frameHasStyle(frame, TextStyle::Highlight));
    EXPECT_TRUE(frameHasStyle(frame, TextStyle::Error));
    const std::string footer = TableView::plainText(frame.lines.back());
    EXPECT_NE(std::string::npos, footer.find("Ошибка регулярного выражения"));
    EXPECT_NE(std::string::npos, footer.find("/["));
    EXPECT_NE(std::string::npos, previousFooter.find("Поиск: ERROR"));

    // Esc during input clears the error and restores normal mode with previous search intact.
    press(app, Key::Esc);
    EXPECT_EQ(AppState::Normal, app.state());
    EXPECT_TRUE(app.inputBuffer().empty());
    EXPECT_TRUE(app.search().error().empty());
    EXPECT_EQ(SearchState::Matches, app.search().state());
    EXPECT_EQ("ERROR", app.search().pattern());
    EXPECT_EQ(1u, app.navigator().selection());
    app.render();
    EXPECT_TRUE(frameHasStyle(app.lastFrame(), TextStyle::SelectedHighlight));
    EXPECT_FALSE(frameHasStyle(app.lastFrame(), TextStyle::Error));
}

TEST(AppTest, NavigationMovesStrictlyOverMatchesAndUpdatesContext)
{
    AppFixture fixture(makeTraceLog(100));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);

    // Navigation without results is a no-op.
    press(app, Key::Down);
    press(app, Key::Up);
    press(app, Key::PageDown);
    press(app, Key::PageUp);
    press(app, Key::Home);
    press(app, Key::End);
    EXPECT_FALSE(app.navigator().hasSelection());

    applyPattern(app, "ERROR");
    app.render();
    EXPECT_EQ(0u, app.navigator().selection());
    EXPECT_EQ(10u, app.search().lineAt(0).lineNumber);
    // At height 24 the lower area reserves 11 result rows plus its header,
    // leaving 10 visible context rows below the upper header.
    std::string context = framePlain(app.lastFrame());
    EXPECT_NE(std::string::npos, context.find("ordinary message 5"));
    EXPECT_NE(std::string::npos, context.find("ordinary message 14"));
    EXPECT_EQ(std::string::npos, context.find("ordinary message 15"));

    press(app, Key::Down);
    EXPECT_EQ(1u, app.navigator().selection());
    EXPECT_EQ(20u, app.search().lineAt(1).lineNumber);
    app.render();
    context = framePlain(app.lastFrame());
    EXPECT_NE(std::string::npos, context.find("ordinary message 15"));
    EXPECT_NE(std::string::npos, context.find("ordinary message 24"));
    EXPECT_EQ(std::string::npos, context.find("ordinary message 25"));
    EXPECT_EQ(std::string::npos, context.find("ordinary message 5"));

    app.handleKey(charEvent("j"));
    EXPECT_EQ(2u, app.navigator().selection());
    EXPECT_EQ(30u, app.search().lineAt(2).lineNumber);
    app.handleKey(charEvent("k"));
    EXPECT_EQ(1u, app.navigator().selection());
    press(app, Key::Down);
    EXPECT_EQ(2u, app.navigator().selection());

    press(app, Key::PageDown);
    EXPECT_EQ(9u, app.navigator().selection());
    press(app, Key::PageDown);
    EXPECT_EQ(9u, app.navigator().selection());
    press(app, Key::PageUp);
    EXPECT_EQ(0u, app.navigator().selection());
    press(app, Key::End);
    EXPECT_EQ(9u, app.navigator().selection());
    EXPECT_EQ(100u, app.search().lineAt(9).lineNumber);
    app.render();
    context = framePlain(app.lastFrame());
    EXPECT_NE(std::string::npos, context.find("ordinary message 91"));
    EXPECT_NE(std::string::npos, context.find("ordinary message 95"));
    EXPECT_NE(std::string::npos, context.find("ERROR happened 100"));
    EXPECT_EQ(std::string::npos, context.find("ordinary message 89"));

    press(app, Key::Home);
    EXPECT_EQ(0u, app.navigator().selection());
    app.handleKey(charEvent("G"));
    EXPECT_EQ(9u, app.navigator().selection());
    app.handleKey(charEvent("g"));
    EXPECT_EQ(0u, app.navigator().selection());
    app.handleKey(charEvent("N"));
    EXPECT_EQ(9u, app.navigator().selection());
    app.handleKey(charEvent("n"));
    EXPECT_EQ(0u, app.navigator().selection());
    press(app, Key::Up);
    EXPECT_EQ(0u, app.navigator().selection());
    press(app, Key::End);
    press(app, Key::Down);
    EXPECT_EQ(9u, app.navigator().selection());

    // Resize keeps selection and re-renders with new dimensions.
    fixture.terminal.currentSize = {60, 15};
    press(app, Key::Resize);
    EXPECT_EQ(9u, app.navigator().selection());
    app.render();
    EXPECT_EQ(60, app.lastFrame().width);
    EXPECT_EQ(15, app.lastFrame().height);
    ASSERT_EQ(15u, app.lastFrame().lines.size());
    EXPECT_EQ(9u, app.navigator().selection());
    const std::string resized = framePlain(app.lastFrame());
    EXPECT_TRUE(frameHasStyle(app.lastFrame(), TextStyle::Selected));
    EXPECT_NE(std::string::npos, resized.find("100"));
    fixture.terminal.currentSize = {100, 24};
    app.render();
    EXPECT_EQ(24u, app.lastFrame().lines.size());
}

TEST(AppTest, TogglesContextModeAndUsesLazyThreadIndex)
{
    AppFixture fixture(makeTraceLog(30));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);
    applyPattern(app, "ERROR");
    app.render();
    EXPECT_EQ(ContextMode::AllThreads, app.contextMode());
    EXPECT_FALSE(app.threadIndex().built());
    std::string text = framePlain(app.lastFrame());
    EXPECT_NE(std::string::npos, text.find("Контекст (все потоки)"));
    EXPECT_NE(std::string::npos, text.find("ordinary message 8"));

    app.handleKey(charEvent("t"));
    EXPECT_EQ(ContextMode::SameThread, app.contextMode());
    EXPECT_TRUE(app.threadIndex().built());
    app.render();
    text = framePlain(app.lastFrame());
    EXPECT_NE(std::string::npos, text.find("поток выделенной строки"));
    // Line 10 is in thread 2: lines 1,4,7,10,13,16,19,22,25,28 are its same-thread context,
    // and all ten fit into the upper area at height 24.
    for (int line : {1, 4, 7, 13, 16, 19, 22, 25, 28})
        EXPECT_NE(std::string::npos, text.find("ordinary message " + std::to_string(line))) << line;
    EXPECT_EQ(std::string::npos, text.find("ordinary message 8"));
    EXPECT_EQ(std::string::npos, text.find("ordinary message 9"));
    EXPECT_EQ(std::string::npos, text.find("ordinary message 11"));

    app.handleKey(charEvent("t"));
    EXPECT_EQ(ContextMode::AllThreads, app.contextMode());
    app.render();
    text = framePlain(app.lastFrame());
    EXPECT_NE(std::string::npos, text.find("Контекст (все потоки)"));
    EXPECT_NE(std::string::npos, text.find("ordinary message 8"));
    EXPECT_TRUE(app.threadIndex().built());
}

TEST(AppTest, SameThreadShowsOnlySelectedNonFormatLine)
{
    const std::string content = "header line\nordinary\n";
    TempFile file(content, "appnonformat");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    FakeTerminal terminal;
    FakeClipboard clipboard;
    App app(document, terminal, clipboard);
    applyPattern(app, "");
    app.render();
    // First line is a non-format row; switch to SameThread and check context only has it.
    app.handleKey(charEvent("t"));
    app.render();
    const ScreenFrame &frame = app.lastFrame();
    EXPECT_EQ(ContextMode::SameThread, app.contextMode());
    bool headerInContextHeader = false;
    for (const auto &line : frame.lines)
    {
        if (TableView::plainText(line).find("Контекст (только поток выделенной строки)") != std::string::npos)
            headerInContextHeader = true;
    }
    EXPECT_TRUE(headerInContextHeader);
    const std::string all = framePlain(frame);
    EXPECT_NE(std::string::npos, all.find("header line"));
    // With only 2 lines the context area does not show the second line inside itself; check via contextBuilder directly.
    const std::vector<ContextLine> context =
        app.contextBuilder().build(app.search().lineAt(app.navigator().selection()), ContextMode::SameThread);
    ASSERT_EQ(1u, context.size());
    EXPECT_EQ(1u, context[0].line.lineNumber);
}

TEST(AppTest, CtrlCCopiesRawCurrentContextAndNeverExits)
{
    AppFixture fixture(makeTraceLog(100));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);

    // Without selection: no clipboard change, status message, app still running.
    press(app, Key::CtrlC);
    EXPECT_EQ(0, fixture.clipboard.copyAttempts());
    EXPECT_FALSE(app.statusMessage().empty());
    EXPECT_TRUE(app.running());
    EXPECT_EQ(AppState::Normal, app.state());

    // Empty results: still no-op.
    applyPattern(app, "never-matches");
    press(app, Key::CtrlC);
    EXPECT_EQ(0, fixture.clipboard.copyAttempts());
    EXPECT_FALSE(app.statusMessage().empty());
    EXPECT_TRUE(app.running());

    applyPattern(app, "ERROR");
    app.render();
    press(app, Key::CtrlC);
    ASSERT_EQ(1, fixture.clipboard.copyAttempts());
    EXPECT_EQ(1, fixture.clipboard.successCount());
    EXPECT_EQ(expectedRawRange(fixture.document, 5, 15), fixture.clipboard.text());
    EXPECT_EQ(std::string::npos, fixture.clipboard.text().find("-----"));
    EXPECT_FALSE(app.statusMessage().empty());
    EXPECT_FALSE(app.statusIsError());
    EXPECT_TRUE(app.running());

    // At the end of file only available lines are copied.
    press(app, Key::End);
    press(app, Key::CtrlC);
    EXPECT_EQ(2, fixture.clipboard.successCount());
    EXPECT_EQ(expectedRawRange(fixture.document, 95, 100), fixture.clipboard.text());

    // At the start of file (AllLines, selection line 1) available lines are copied.
    applyPattern(app, "");
    app.render();
    press(app, Key::CtrlC);
    EXPECT_EQ(3, fixture.clipboard.successCount());
    EXPECT_EQ(expectedRawRange(fixture.document, 1, 6), fixture.clipboard.text());

    // Clipboard failure is reported and keeps the UI interactive.
    fixture.clipboard.setFail(true, "disk full");
    press(app, Key::CtrlC);
    EXPECT_EQ(4, fixture.clipboard.copyAttempts());
    EXPECT_EQ(3, fixture.clipboard.successCount());
    EXPECT_TRUE(app.statusIsError());
    EXPECT_NE(app.statusMessage().find("disk full"), std::string::npos);
    EXPECT_TRUE(app.running());
    app.render();
    EXPECT_TRUE(frameHasStyle(app.lastFrame(), TextStyle::Error));
    EXPECT_NE(std::string::npos, TableView::plainText(app.lastFrame().lines.back()).find("disk full"));
    // Further key clears status and app still works.
    press(app, Key::Down);
    EXPECT_TRUE(app.statusMessage().empty());
    fixture.clipboard.setFail(false);
    press(app, Key::CtrlC);
    EXPECT_EQ(4, fixture.clipboard.successCount());
    EXPECT_TRUE(app.running());

    // Empty file all-lines has no selection: Ctrl+C no-op.
    TempFile emptyFile("", "emptyapp");
    LogDocument emptyDoc;
    ASSERT_TRUE(emptyDoc.open(emptyFile.path(), FormatConfig::defaultConfig(), false));
    FakeTerminal emptyTerminal;
    FakeClipboard emptyClipboard;
    App emptyApp(emptyDoc, emptyTerminal, emptyClipboard);
    applyPattern(emptyApp, "");
    emptyApp.render();
    EXPECT_NE(std::string::npos, framePlain(emptyApp.lastFrame()).find("Файл пуст"));
    press(emptyApp, Key::CtrlC);
    EXPECT_EQ(0, emptyClipboard.copyAttempts());
    EXPECT_TRUE(emptyApp.running());
}

TEST(AppTest, CtrlCAndCtrlMStayElevenLinesAtTallTerminal)
{
    AppFixture fixture(makeTraceLog(100));
    ASSERT_TRUE(fixture.open);
    fixture.terminal.currentSize = {100, 40};
    App app(fixture.document, fixture.terminal, fixture.clipboard);
    applyPattern(app, "ERROR");
    app.render();

    // At height 40 the upper pane displays 26 context rows around line 10,
    // including lines well outside the fixed 11-line copy/mark window.
    const std::string text = framePlain(app.lastFrame());
    EXPECT_NE(std::string::npos, text.find("ordinary message 26"));
    EXPECT_EQ(std::string::npos, text.find("ordinary message 27"));

    press(app, Key::CtrlC);
    ASSERT_EQ(1, fixture.clipboard.copyAttempts());
    EXPECT_EQ(1, fixture.clipboard.successCount());
    EXPECT_EQ(expectedRawRange(fixture.document, 5, 15), fixture.clipboard.text());

    press(app, Key::CtrlM);
    ASSERT_EQ(1u, app.marks().count());
    const MarkedGroup &group = app.marks().groups().front();
    ASSERT_EQ(11u, group.lines.size());
    EXPECT_EQ(5u, group.lines.front().line.lineNumber);
    EXPECT_EQ(15u, group.lines.back().line.lineNumber);
}

TEST(AppTest, CtrlMAndCtrlShiftCCopyMarkedGroupsInFileOrder)
{
    AppFixture fixture(makeTraceLog(100));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);

    // No marks: no clipboard change, status shown.
    press(app, Key::CtrlShiftC);
    EXPECT_EQ(0, fixture.clipboard.copyAttempts());
    EXPECT_FALSE(app.statusMessage().empty());
    EXPECT_TRUE(app.running());

    // No selection: mark and copy combinations are no-ops.
    press(app, Key::CtrlM);
    EXPECT_EQ(0u, app.marks().count());
    EXPECT_FALSE(app.statusMessage().empty());
    press(app, Key::CtrlShiftC);
    EXPECT_EQ(0, fixture.clipboard.copyAttempts());

    applyPattern(app, "ERROR");
    app.render();
    // Mark line 10 in AllThreads mode.
    press(app, Key::CtrlM);
    EXPECT_EQ(1u, app.marks().count());
    EXPECT_TRUE(app.marks().isMarked(app.search().lineAt(0)));
    app.render();
    EXPECT_TRUE(frameHasStyle(app.lastFrame(), TextStyle::Mark));
    EXPECT_NE(std::string::npos, framePlain(app.lastFrame()).find("Контекст (все потоки) *"));

    // Move to line 20 and verify the marker persists across navigation and independent rows.
    press(app, Key::Down);
    app.render();
    EXPECT_EQ(1u, app.marks().count());
    EXPECT_TRUE(frameHasStyle(app.lastFrame(), TextStyle::Mark));
    press(app, Key::CtrlM);
    EXPECT_EQ(2u, app.marks().count());
    press(app, Key::CtrlM);
    EXPECT_EQ(1u, app.marks().count());
    press(app, Key::CtrlM);
    EXPECT_EQ(2u, app.marks().count());

    // Mark the last match first to verify file-order sorting on copy.
    press(app, Key::End);
    press(app, Key::CtrlM);
    EXPECT_EQ(3u, app.marks().count());

    // Switch context mode: existing snapshots stay unchanged, marks persist.
    app.handleKey(charEvent("t"));
    EXPECT_EQ(ContextMode::SameThread, app.contextMode());
    EXPECT_EQ(3u, app.marks().count());
    press(app, Key::CtrlShiftC);
    ASSERT_EQ(1, fixture.clipboard.copyAttempts());
    EXPECT_EQ(1, fixture.clipboard.successCount());
    const std::string sep = CopyTextBuilder::lineSeparator();
    const std::string expected = expectedRawRange(fixture.document, 5, 15) + sep + "-----" + sep +
                                 expectedRawRange(fixture.document, 15, 25) + sep + "-----" + sep +
                                 expectedRawRange(fixture.document, 95, 100);
    EXPECT_EQ(expected, fixture.clipboard.text());
    EXPECT_FALSE(app.statusIsError());
    EXPECT_FALSE(app.statusMessage().empty());
    EXPECT_TRUE(app.running());

    // New mark in SameThread mode captures the thread-specific snapshot.
    press(app, Key::Home);
    press(app, Key::Down);
    press(app, Key::Down);
    press(app, Key::Down);
    // Match index 3 is line 40 (thread 2 in this log: (40 % 3) + 1 == 2).
    press(app, Key::CtrlM);
    EXPECT_EQ(4u, app.marks().count());
    const MarkedGroup *marked = nullptr;
    for (const auto &group : app.marks().groups())
    {
        if (group.anchor.lineNumber == 40)
            marked = &group;
    }
    ASSERT_NE(nullptr, marked);
    const std::vector<std::uint64_t> expectedThreadLines = {25, 28, 31, 34, 37, 40, 43, 46, 49, 52, 55};
    ASSERT_EQ(expectedThreadLines.size(), marked->lines.size());
    for (std::size_t i = 0; i < marked->lines.size(); ++i)
    {
        EXPECT_EQ(expectedThreadLines[i], marked->lines[i].line.lineNumber);
        EXPECT_EQ(2u, fixture.document.parseLine(marked->lines[i].line).threadId);
    }
    // Snapshot of line 10 remains 11 lines even though current mode is SameThread.
    for (const auto &group : app.marks().groups())
        if (group.anchor.lineNumber == 10)
            EXPECT_EQ(11u, group.lines.size());

    // Invalid regex does not clear marks.
    press(app, Key::ShiftSlash);
    type(app, "[");
    press(app, Key::Enter);
    EXPECT_EQ(4u, app.marks().count());
    press(app, Key::Esc);
    EXPECT_EQ(4u, app.marks().count());

    // Successful new search clears marks.
    applyPattern(app, "ordinary");
    EXPECT_EQ(0u, app.marks().count());
    const int attempts = fixture.clipboard.copyAttempts();
    press(app, Key::CtrlShiftC);
    EXPECT_EQ(attempts, fixture.clipboard.copyAttempts());
    EXPECT_FALSE(app.statusMessage().empty());
    EXPECT_TRUE(app.running());
}

TEST(AppTest, CopyToggleCombinationsIgnoredInInputMode)
{
    AppFixture fixture(makeTraceLog(30));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);
    applyPattern(app, "ERROR");
    press(app, Key::ShiftSlash);
    type(app, "abc");
    press(app, Key::CtrlC);
    press(app, Key::CtrlM);
    press(app, Key::CtrlShiftC);
    EXPECT_EQ(0, fixture.clipboard.copyAttempts());
    EXPECT_EQ(0u, app.marks().count());
    EXPECT_EQ(AppState::Input, app.state());
    EXPECT_EQ("abc", app.inputBuffer());
    // 'q' in input mode is a normal character, not exit.
    app.handleKey(charEvent("q"));
    EXPECT_EQ("abcq", app.inputBuffer());
    EXPECT_TRUE(app.running());
    press(app, Key::Esc);
    EXPECT_EQ(AppState::Normal, app.state());
    EXPECT_EQ(SearchState::Matches, app.search().state());
    EXPECT_EQ("ERROR", app.search().pattern());
}

TEST(AppTest, ResetClearsEverythingAndReturnsToEmptyScreen)
{
    AppFixture fixture(makeTraceLog(30));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);
    applyPattern(app, "ERROR");
    press(app, Key::CtrlM);
    press(app, Key::CtrlC);
    ASSERT_EQ(1u, app.marks().count());
    app.render();
    EXPECT_TRUE(frameHasStyle(app.lastFrame(), TextStyle::Highlight));

    app.handleKey(charEvent("r"));
    EXPECT_EQ(SearchState::None, app.search().state());
    EXPECT_TRUE(app.search().pattern().empty());
    EXPECT_TRUE(app.search().error().empty());
    EXPECT_EQ(0u, app.marks().count());
    EXPECT_FALSE(app.navigator().hasSelection());
    EXPECT_EQ(0u, app.navigator().selection());
    EXPECT_TRUE(app.statusMessage().empty());
    EXPECT_EQ(ContextMode::AllThreads, app.contextMode());
    const std::size_t parsesBefore = fixture.document.parseCount();
    app.render();
    const ScreenFrame &frame = app.lastFrame();
    EXPECT_EQ(parsesBefore, fixture.document.parseCount());
    for (std::size_t i = 0; i + 1 < frame.lines.size(); ++i)
        EXPECT_TRUE(frame.lines[i].empty());
    const std::string footer = TableView::plainText(frame.lines.back());
    EXPECT_NE(std::string::npos, footer.find("Введите / для поиска"));
    EXPECT_EQ(std::string::npos, framePlain(frame).find("ERROR happened"));
    EXPECT_FALSE(frameHasStyle(frame, TextStyle::Highlight));
    EXPECT_FALSE(frameHasStyle(frame, TextStyle::Mark));
    EXPECT_TRUE(app.running());

    // Esc outside input performs the same reset.
    applyPattern(app, "ordinary");
    press(app, Key::CtrlM);
    EXPECT_EQ(1u, app.marks().count());
    press(app, Key::Esc);
    EXPECT_EQ(SearchState::None, app.search().state());
    EXPECT_EQ(0u, app.marks().count());
    EXPECT_FALSE(app.navigator().hasSelection());
    app.render();
    EXPECT_NE(std::string::npos, TableView::plainText(app.lastFrame().lines.back()).find("Введите / для поиска"));
}

TEST(AppTest, HorizontalTextScrollKeysClampResetPreserveHighlightAndCopy)
{
    const std::string longMessage = std::string(80, 'a') + "ERROR target " + std::string(50, 'z');
    std::string content;
    for (int i = 1; i <= 10; ++i)
        content += formatted(i, (i % 3) + 1, longMessage + " " + std::to_string(i)) + "\n";
    AppFixture fixture(content);
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);

    // No selection: horizontal scroll is a no-op.
    press(app, Key::Right);
    press(app, Key::Left);
    EXPECT_EQ(0, app.textScrollOffset());
    app.render();

    applyPattern(app, "ERROR");
    EXPECT_EQ(10u, app.search().count());
    app.render();
    EXPECT_EQ(0, app.textScrollOffset());
    const int initialMax = app.lastFrame().maxTextScrollOffset;
    ASSERT_GT(initialMax, 80);

    press(app, Key::Right);
    EXPECT_EQ(1, app.textScrollOffset());
    press(app, Key::Right);
    EXPECT_EQ(2, app.textScrollOffset());
    press(app, Key::Left);
    EXPECT_EQ(1, app.textScrollOffset());
    for (int i = 1; i < 80; ++i)
        press(app, Key::Right);
    EXPECT_EQ(80, app.textScrollOffset());
    app.render();
    EXPECT_EQ(80, app.lastFrame().textScrollOffset);
    EXPECT_NE(std::string::npos, framePlain(app.lastFrame()).find("ERROR target"));
    EXPECT_TRUE(frameHasStyle(app.lastFrame(), TextStyle::Highlight));
    EXPECT_TRUE(frameHasStyle(app.lastFrame(), TextStyle::SelectedHighlight));
    int selectedRows = 0;
    for (const auto &line : app.lastFrame().lines)
    {
        const std::string text = TableView::plainText(line);
        if (text.find("ERROR target") == std::string::npos)
            continue;
        if (frameHasStyle(ScreenFrame{80, 24, {line}}, TextStyle::Selected) ||
            frameHasStyle(ScreenFrame{80, 24, {line}}, TextStyle::SelectedHighlight))
        {
            ++selectedRows;
            EXPECT_NE(std::string::npos, text.find("12:00:01"));
            EXPECT_NE(std::string::npos, text.find("0x2"));
            EXPECT_NE(std::string::npos, text.find("INFO"));
            EXPECT_NE(std::string::npos, text.find("cmp"));
        }
    }
    EXPECT_GE(selectedRows, 2);

    // Copying uses the full raw lines regardless of horizontal scroll.
    press(app, Key::CtrlC);
    EXPECT_EQ(expectedRawRange(fixture.document, 1, 6), fixture.clipboard.text());
    EXPECT_NE(std::string::npos, fixture.clipboard.text().find(longMessage));

    // Clamped at the end of the longest visible text.
    for (int i = 0; i < 200; ++i)
        press(app, Key::Right);
    EXPECT_EQ(initialMax, app.textScrollOffset());
    press(app, Key::Left);
    EXPECT_EQ(initialMax - 1, app.textScrollOffset());

    // Selection change resets the offset.
    press(app, Key::Down);
    EXPECT_EQ(1u, app.navigator().selection());
    EXPECT_EQ(0, app.textScrollOffset());
    for (int i = 0; i < 5; ++i)
        press(app, Key::Right);
    EXPECT_EQ(5, app.textScrollOffset());
    app.handleKey(charEvent("k"));
    EXPECT_EQ(0u, app.navigator().selection());
    EXPECT_EQ(0, app.textScrollOffset());

    // Input mode ignores Left/Right and does not reset the offset on Esc cancel.
    for (int i = 0; i < 10; ++i)
        press(app, Key::Right);
    EXPECT_EQ(10, app.textScrollOffset());
    app.render();
    press(app, Key::ShiftSlash);
    EXPECT_EQ(AppState::Input, app.state());
    press(app, Key::Right);
    press(app, Key::Left);
    press(app, Key::Right);
    EXPECT_EQ(10, app.textScrollOffset());
    EXPECT_TRUE(app.inputBuffer().empty());
    press(app, Key::Esc);
    EXPECT_EQ(AppState::Normal, app.state());
    EXPECT_EQ(10, app.textScrollOffset());

    // Successful new search resets the offset.
    applyPattern(app, "ERROR");
    EXPECT_EQ(0, app.textScrollOffset());
    app.render();

    // r and Esc in Normal mode reset the offset too.
    for (int i = 0; i < 5; ++i)
        press(app, Key::Right);
    EXPECT_EQ(5, app.textScrollOffset());
    app.handleKey(charEvent("r"));
    EXPECT_EQ(0, app.textScrollOffset());
    EXPECT_EQ(SearchState::None, app.search().state());
    applyPattern(app, "ERROR");
    app.render();
    for (int i = 0; i < 5; ++i)
        press(app, Key::Right);
    EXPECT_EQ(5, app.textScrollOffset());
    press(app, Key::Esc);
    EXPECT_EQ(0, app.textScrollOffset());
    EXPECT_EQ(SearchState::None, app.search().state());

    // Widening the terminal clamps the offset to the new maximum.
    applyPattern(app, "ERROR");
    app.render();
    for (int i = 0; i < 200; ++i)
        press(app, Key::Right);
    ASSERT_EQ(initialMax, app.textScrollOffset());
    fixture.terminal.currentSize = {160, 24};
    press(app, Key::Resize);
    app.render();
    const int resizedMax = app.lastFrame().maxTextScrollOffset;
    EXPECT_GT(resizedMax, 0);
    EXPECT_LT(resizedMax, initialMax);
    EXPECT_EQ(resizedMax, app.lastFrame().textScrollOffset);
    EXPECT_EQ(resizedMax, app.textScrollOffset());

    fixture.terminal.currentSize = {300, 24};
    press(app, Key::Resize);
    app.render();
    EXPECT_EQ(0, app.lastFrame().maxTextScrollOffset);
    EXPECT_EQ(0, app.textScrollOffset());
    press(app, Key::Right);
    EXPECT_EQ(0, app.textScrollOffset());

    // A one-row terminal keeps the horizontal offset when the height returns.
    fixture.terminal.currentSize = {80, 24};
    press(app, Key::Resize);
    app.render();
    ASSERT_GT(app.lastFrame().maxTextScrollOffset, 5);
    for (int i = 0; i < 5; ++i)
        press(app, Key::Right);
    EXPECT_EQ(5, app.textScrollOffset());
    fixture.terminal.currentSize = {80, 1};
    press(app, Key::Resize);
    app.render();
    EXPECT_EQ(1, app.lastFrame().height);
    EXPECT_EQ(5, app.lastFrame().textScrollOffset);
    EXPECT_EQ(5, app.textScrollOffset());
    fixture.terminal.currentSize = {80, 24};
    press(app, Key::Resize);
    app.render();
    EXPECT_EQ(5, app.lastFrame().textScrollOffset);
    EXPECT_EQ(5, app.textScrollOffset());
}

TEST(AppTest, OnlyQExitsNormalMode)
{
    AppFixture fixture(makeTraceLog(30));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);
    applyPattern(app, "ERROR");
    for (const char *text : {"x", "j", "k", "t", "r", "n", "N", "g", "G", "<", ">"})
        app.handleKey(charEvent(text));
    for (Key key : {Key::Up, Key::Down, Key::Left, Key::Right, Key::PageUp, Key::PageDown, Key::Home, Key::End,
                    Key::Esc, Key::CtrlC, Key::CtrlM, Key::CtrlShiftC, Key::Backspace, Key::Enter, Key::Unknown})
    {
        press(app, key);
        EXPECT_TRUE(app.running());
    }
    // Enter/Space etc. do not exit; q in Normal mode exits.
    app.handleKey(charEvent("q"));
    EXPECT_FALSE(app.running());
}

TEST(AppTest, RunLoopDrawsHandlesKeysAndExitsOnQ)
{
    AppFixture fixture(makeTraceLog(30));
    ASSERT_TRUE(fixture.open);
    App app(fixture.document, fixture.terminal, fixture.clipboard);
    fixture.terminal.pushChar("/");
    fixture.terminal.pushChar("E");
    fixture.terminal.pushChar("R");
    fixture.terminal.pushChar("R");
    fixture.terminal.pushKey(Key::Enter);
    fixture.terminal.pushKey(Key::Down);
    fixture.terminal.pushKey(Key::CtrlC);
    fixture.terminal.pushKey(Key::CtrlM);
    fixture.terminal.pushKey(Key::CtrlShiftC);
    fixture.terminal.pushChar("q");
    app.run();
    EXPECT_FALSE(app.running());
    EXPECT_EQ(AppState::Normal, app.state());
    EXPECT_EQ(SearchState::Matches, app.search().state());
    EXPECT_EQ("ERR", app.search().pattern());
    EXPECT_EQ(1u, app.navigator().selection());
    EXPECT_EQ(1u, app.marks().count());
    ASSERT_GE(fixture.clipboard.successCount(), 2);
    EXPECT_NE(std::string::npos, fixture.clipboard.text().find("ERROR happened 20"));
    EXPECT_EQ(10, fixture.terminal.drawCount);
    EXPECT_FALSE(fixture.terminal.began);
    EXPECT_FALSE(fixture.terminal.ended);
}

TEST(AppTest, PlatformTerminalDestructorIsSafeWithoutBegin)
{
    // Never began: destructor must not touch console state or throw.
    PlatformTerminal terminal;
    (void)terminal;
}
