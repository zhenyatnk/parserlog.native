#include "ConsoleTestUtil.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

using namespace parserlog::native::cli;
using namespace parserlog::native::cli::test;

namespace {

const std::string kEsc = "\x1b";

bool rowStartsWith(const VtScreen &screen, int row, const std::string &prefix)
{
    return screen.rowText(row).rfind(prefix, 0) == 0;
}

// Waits for a condition on the screen and fails with the session diagnostic.
void expectScreen(ConsoleSession &session, const std::function<bool(const VtScreen &)> &condition, const char *what)
{
    EXPECT_TRUE(session.waitFor(condition)) << what << "\n" << session.describe();
}

// Keeps the raw ConPTY stream of a failed start for analysis (TEMP folder).
void saveRawForDiagnostics(const ConsoleSession &session, const char *name)
{
    char temp[MAX_PATH] = {};
    GetTempPathA(MAX_PATH, temp);
    const std::string path = std::string(temp) + "parserlog_console_" + name + ".bin";
    FILE *file = nullptr;
    fopen_s(&file, path.c_str(), "wb");
    if (!file)
        return;
    const std::string raw = session.screen().raw();
    fwrite(raw.data(), 1, raw.size(), file);
    fclose(file);
    fprintf(stderr, "raw ConPTY output saved to %s\n", path.c_str());
}

bool waitForSearch(ConsoleSession &session)
{
    if (!session.waitForText("Введите /"))
        return false;
    // Shift+/ opens the input line (empty buffer), the pattern is typed, Enter applies it.
    session.send("?");
    if (!session.waitFor([&](const VtScreen &screen) { return rowStartsWith(screen, 25, "/"); }))
        return false;
    session.send("ERROR");
    if (!session.waitFor([&](const VtScreen &screen) { return screen.rowContains(25, "/ERROR"); }))
        return false;
    session.send("\r");
    return session.waitForText("Найдено: 4");
}

// Sends Ctrl+C and waits for the copy status. The system clipboard may be
// held by another process for a moment (the CLI then reports "OpenClipboard
// failed" after its own retries), so the key is repeated like a user would.
void copyContextAndWait(ConsoleSession &session)
{
    for (int attempt = 0; attempt < 5; ++attempt)
    {
        session.send("\x03");
        if (session.waitForText("Скопировано строк: 11", 2000))
            return;
    }
    FAIL() << "copy status did not appear after five Ctrl+C presses\n" << session.describe();
}

// Starts the CLI, applies the ERROR search through real input and waits for
// the match list; the selected line is line 10 (the first hit).
bool startWithSearch(ConsoleCli &cli, std::string *error)
{
    if (!cli.start(error))
        return false;
    ConsoleSession &session = cli.session();
    const bool ok = waitForSearch(session);
    if (!ok)
        saveRawForDiagnostics(session, "search");
    return ok;
}

std::string expectedContextText(const ConsoleCli &cli, std::size_t fromLine1, std::size_t toLine1)
{
    return joinLines(cli.lines(), fromLine1 - 1, toLine1 - 1, CopyTextBuilder::lineSeparator());
}

} // namespace

// --- Startup and exit -------------------------------------------------------

TEST(ConsoleScenarioTest, StartShowsPromptAndQExitsWithRestoredTerminal)
{
    ConsoleCli cli;
    std::string error;
    ASSERT_TRUE(cli.start(&error)) << error;
    ConsoleSession &session = cli.session();

    // The first frame shows the empty screen with the input prompt.
    expectScreen(session, [](const VtScreen &screen) { return screen.contains("Введите /") && screen.contains("Режим: все потоки"); },
                 "prompt frame");
    EXPECT_FALSE(session.screen().contains("ordinary message"));
    // The CLI switched to the alternate screen and hid the cursor.
    expectScreen(session, [](const VtScreen &screen) { return screen.sawAltScreenEnter() && !screen.cursorVisible(); },
                 "alt screen and hidden cursor");
    EXPECT_NE(std::string::npos, session.screen().raw().find(kEsc + "[?1049h"));

    // q is the only way out; the terminal is restored afterwards.
    session.send("q");
    ASSERT_TRUE(session.waitForExit()) << session.describe();
    EXPECT_EQ(0u, session.exitCode()) << session.describe();
    EXPECT_TRUE(session.screen().sawAltScreenLeave()) << session.describe();
    EXPECT_NE(std::string::npos, session.screen().raw().find(kEsc + "[?1049l")) << session.describe();
    EXPECT_NE(std::string::npos, session.screen().raw().find(kEsc + "[?25h")) << session.describe();
}

// --- Search through real input ---------------------------------------------

TEST(ConsoleScenarioTest, SearchThroughRealInputHighlightsMatches)
{
    ConsoleCli cli;
    std::string error;
    ASSERT_TRUE(startWithSearch(cli, &error)) << error << cli.session().describe();
    ConsoleSession &session = cli.session();

    // "Найдено: 4" in the lower header (row 13), the four hits below it, the first selected.
    expectScreen(session, [](const VtScreen &screen) {
        return screen.rowContains(13, "Найдено: 4") && screen.rowContains(14, "12:00:10") && screen.rowContains(17, "12:00:40");
    }, "match list");
    EXPECT_EQ("XXXXX", session.screen().styleUnder(14, "ERROR")) << session.describe();
    // An unselected match carries the plain highlight: SGR with yellow (+ bold) before the text.
    EXPECT_EQ("HHHHH", session.screen().styleUnder(15, "ERROR")) << session.describe();
    EXPECT_NE(std::string::npos, session.screen().raw().find(kEsc + "[33m")) << session.describe();
    // The context area above shows the neighbours of line 10 (lines 4..15) with
    // the selected line in the middle: row 0 is the header, line 10 sits at row 7.
    expectScreen(session, [](const VtScreen &screen) {
        return screen.rowContains(0, "Контекст") && screen.rowContains(7, "12:00:10") && screen.contains("ordinary message 5") &&
               screen.contains("ordinary message 15");
    }, "context of line 10");
    EXPECT_EQ("XXXXX", session.screen().styleUnder(7, "ERROR")) << session.describe();

    // Down moves to line 20 only: the list selection and the context follow.
    session.send(kEsc + "[B");
    expectScreen(session, [](const VtScreen &screen) {
        return screen.styleUnder(15, "ERROR") == "XXXXX" && screen.contains("ordinary message 15") &&
               screen.contains("ordinary message 25") && screen.rowContains(25, "Поиск: ERROR");
    }, "selection on line 20");

    session.send("q");
    ASSERT_TRUE(session.waitForExit()) << session.describe();
    EXPECT_EQ(0u, session.exitCode());
}

// --- Ctrl+C does not terminate the CLI --------------------------------------

TEST(ConsoleScenarioTest, CtrlCWithSelectedLineKeepsProcessAliveAndRedrawsWithMessage)
{
    ConsoleCli cli;
    std::string error;
    ASSERT_TRUE(startWithSearch(cli, &error)) << error << cli.session().describe();
    ConsoleSession &session = cli.session();

    // The copy status appears in the search line while the match list stays on screen.
    copyContextAndWait(session);
    expectScreen(session, [](const VtScreen &screen) { return screen.rowContains(13, "Найдено: 4"); }, "match list after copy");
    EXPECT_TRUE(session.processAlive());
    Sleep(200);
    EXPECT_TRUE(session.processAlive()) << "Ctrl+C must not terminate the CLI";
    EXPECT_EQ("XXXXX", session.screen().styleUnder(14, "ERROR")) << session.describe();

    session.send("q");
    ASSERT_TRUE(session.waitForExit()) << session.describe();
    EXPECT_EQ(0u, session.exitCode());
}

// --- Resize -----------------------------------------------------------------

TEST(ConsoleScenarioTest, ResizeRedrawsFrameOfNewHeightAndKeepsSearchLine)
{
    ConsoleCli cli;
    std::string error;
    ASSERT_TRUE(startWithSearch(cli, &error)) << error << cli.session().describe();
    ConsoleSession &session = cli.session();

    ASSERT_TRUE(session.resize(140, 14)) << session.describe();
    // Height 14: search line row 13, lower header row 1, the selected context row 0.
    expectScreen(session, [](const VtScreen &screen) {
        return screen.rowContains(13, "Поиск: ERROR") && screen.rowContains(1, "Найдено: 4") && screen.rowContains(0, "12:00:10");
    }, "frame at height 14");
    EXPECT_EQ(14, session.screen().height());

    ASSERT_TRUE(session.resize(140, 26)) << session.describe();
    // Back at 26 rows: header row 13, search line row 25, selection still line 10.
    expectScreen(session, [](const VtScreen &screen) {
        return screen.rowContains(25, "Поиск: ERROR") && screen.rowContains(13, "Найдено: 4") && screen.rowContains(14, "12:00:10");
    }, "frame at height 26");
    EXPECT_EQ(26, session.screen().height());

    session.send("q");
    ASSERT_TRUE(session.waitForExit()) << session.describe();
    EXPECT_EQ(0u, session.exitCode());
}

// --- Real clipboard (side effect: overwrites the clipboard of the user) ----

TEST(ConsoleScenarioTest, CtrlCCopiesRawContextIntoRealClipboard)
{
    ConsoleCli cli;
    std::string error;
    ASSERT_TRUE(startWithSearch(cli, &error)) << error << cli.session().describe();
    ConsoleSession &session = cli.session();

    copyContextAndWait(session);
    session.send("q");
    ASSERT_TRUE(session.waitForExit()) << session.describe();
    EXPECT_EQ(0u, session.exitCode());

    std::string clipboard;
    bool read = false;
    for (int attempt = 0; attempt < 10 && !read; ++attempt)
    {
        read = readClipboardUtf8(&clipboard, &error);
        if (!read)
            Sleep(20);
    }
    ASSERT_TRUE(read) << error;
    // Lines 5..15 exactly as they are in the file: no columns, no numbers, no markers.
    EXPECT_EQ(expectedContextText(cli, 5, 15), clipboard);
    EXPECT_EQ(std::string::npos, clipboard.find("Найдено"));
    EXPECT_EQ(std::string::npos, clipboard.find("Скопировано"));
}

// --- Pattern history browsed with the arrow keys ----------------------------

TEST(ConsoleScenarioTest, ArrowKeysBrowsePatternHistoryInInputMode)
{
    ConsoleCli cli;
    std::string error;
    ASSERT_TRUE(startWithSearch(cli, &error)) << error << cli.session().describe();
    ConsoleSession &session = cli.session();

    // Apply a second pattern: the history is now ERROR, ordinary.
    session.send("?");
    expectScreen(session, [](const VtScreen &screen) { return rowStartsWith(screen, 25, "/"); }, "input line");
    session.send("ordinary");
    expectScreen(session, [](const VtScreen &screen) { return screen.rowContains(25, "/ordinary"); }, "typed pattern");
    session.send("\r");
    expectScreen(session, [](const VtScreen &screen) { return screen.contains("Найдено: 36"); }, "ordinary matches");

    // '/' offers the last pattern of the history.
    session.send("/");
    expectScreen(session, [](const VtScreen &screen) { return screen.rowContains(25, "/ordinary"); }, "'/' prefills the last pattern");

    // Up replaces the line with the older pattern, Down with the newer one.
    session.send(kEsc + "[A");
    expectScreen(session, [](const VtScreen &screen) {
        return screen.rowContains(25, "/ERROR") && !screen.rowContains(25, "/ordinary");
    }, "Up shows the older pattern");
    session.send(kEsc + "[B");
    expectScreen(session, [](const VtScreen &screen) { return screen.rowContains(25, "/ordinary"); }, "Down shows the newer pattern");

    // The browsed pattern is applied by Enter.
    session.send(kEsc + "[A");
    expectScreen(session, [](const VtScreen &screen) { return screen.rowContains(25, "/ERROR"); }, "Up shows the older pattern again");
    session.send("\r");
    expectScreen(session, [](const VtScreen &screen) {
        return screen.contains("Найдено: 4") && screen.rowContains(25, "Поиск: ERROR");
    }, "browsed pattern applied");

    session.send("q");
    ASSERT_TRUE(session.waitForExit()) << session.describe();
    EXPECT_EQ(0u, session.exitCode());
}

// --- History lives in a file and survives restarts ---------------------------

namespace {

std::vector<std::string> directoryEntries(const std::string &directory)
{
    std::vector<std::string> names;
    for (const auto &entry : std::filesystem::directory_iterator(utf8ToWide(directory)))
        names.push_back(wideToUtf8(entry.path().filename().wstring()));
    std::sort(names.begin(), names.end());
    return names;
}

std::string readFileBytes(const std::string &path)
{
    std::ifstream file(utf8ToWide(path), std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

// Applies a pattern through real input starting from an empty line (Shift+/).
void typePatternAndApply(ConsoleSession &session, const std::string &pattern, const char *matches)
{
    session.send("?");
    expectScreen(session, [](const VtScreen &screen) { return rowStartsWith(screen, 25, "/"); }, "input line");
    session.send(pattern);
    expectScreen(session, [&pattern](const VtScreen &screen) { return screen.rowContains(25, "/" + pattern); }, "typed pattern");
    session.send("\r");
    expectScreen(session, [matches](const VtScreen &screen) { return screen.contains(matches); }, "pattern applied");
}

} // namespace

TEST(ConsoleScenarioTest, PatternHistoryIsPersistedAcrossRestarts)
{
    // The working directory, the log and the history file share one temporary
    // directory; the history file lives in a directory that does not exist yet.
    TempDir dir("console_history");
    const std::string logPath = dir.writeFile("trace.log", joinLines(consoleLogLines(), 0, 39, "\n") + "\n");
    const std::filesystem::path historyPath = std::filesystem::path(dir.path()) / "nested" / "search-history.json";
    const std::string historyDir = historyPath.parent_path().string();
    const std::vector<std::string> logOnly = {"trace.log"};
    ASSERT_EQ(logOnly, directoryEntries(dir.path()));
    std::string error;

    // First session: two patterns are applied, so the history is ERROR, ordinary.
    ConsoleSession first;
    ASSERT_TRUE(first.start(cliExecutablePath(), consoleArguments(logPath, historyPath.string()), dir.path(), kConsoleWidth, kConsoleHeight, &error)) << error;
    ASSERT_TRUE(first.waitForText("Введите /")) << first.describe();
    typePatternAndApply(first, "ERROR", "Найдено: 4");
    typePatternAndApply(first, "ordinary", "Найдено: 36");
    first.send("/");
    expectScreen(first, [](const VtScreen &screen) { return screen.rowContains(25, "/ordinary"); }, "'/' offers the last pattern");
    // Enter leaves the input mode (where 'q' would be a plain character).
    first.send("\r");
    expectScreen(first, [](const VtScreen &screen) { return screen.rowContains(25, "Поиск: ordinary"); }, "pattern re-applied");
    first.send("q");
    ASSERT_TRUE(first.waitForExit()) << first.describe();
    EXPECT_EQ(0u, first.exitCode());

    // The history was written after every apply: the directory was created
    // and the file holds the two patterns in the order they were applied.
    EXPECT_EQ((std::vector<std::string>{"nested", "trace.log"}), directoryEntries(dir.path()));
    EXPECT_EQ((std::vector<std::string>{"search-history.json"}), directoryEntries(historyDir));
    EXPECT_EQ("{\"version\":1,\"patterns\":[\"ERROR\",\"ordinary\"]}\n", readFileBytes(historyPath.string()));

    // Second session on the same file with the same history: '/' prefills the
    // last pattern of the first session and the arrows browse both of them.
    ConsoleSession second;
    ASSERT_TRUE(second.start(cliExecutablePath(), consoleArguments(logPath, historyPath.string()), dir.path(), kConsoleWidth, kConsoleHeight, &error)) << error;
    ASSERT_TRUE(second.waitForText("Введите /")) << second.describe();
    second.send("/");
    expectScreen(second, [](const VtScreen &screen) { return screen.rowContains(25, "/ordinary"); }, "'/' prefills the pattern of the previous session");
    second.send(kEsc + "[A");
    expectScreen(second, [](const VtScreen &screen) { return screen.rowContains(25, "/ERROR") && !screen.rowContains(25, "/ordinary"); }, "Up shows the older pattern");
    second.send(kEsc + "[B");
    expectScreen(second, [](const VtScreen &screen) { return screen.rowContains(25, "/ordinary"); }, "Down shows the newer pattern");
    second.send(kEsc + "[A");
    expectScreen(second, [](const VtScreen &screen) { return screen.rowContains(25, "/ERROR"); }, "Up shows the older pattern again");
    second.send("\r");
    expectScreen(second, [](const VtScreen &screen) { return screen.contains("Найдено: 4") && screen.rowContains(25, "Поиск: ERROR"); }, "browsed pattern applied");
    second.send("q");
    ASSERT_TRUE(second.waitForExit()) << second.describe();
    EXPECT_EQ(0u, second.exitCode());
    EXPECT_EQ("{\"version\":1,\"patterns\":[\"ordinary\",\"ERROR\"]}\n", readFileBytes(historyPath.string()));

    // Third session with --no-history: the file is not read, so the history is
    // empty. That the arrows change nothing is proven by the character typed
    // after them ('z' occurs in no line of the log): it lands right after the
    // slash instead of after a prefilled pattern.
    ConsoleSession third;
    ASSERT_TRUE(third.start(cliExecutablePath(), consoleArguments(logPath), dir.path(), kConsoleWidth, kConsoleHeight, &error)) << error;
    ASSERT_TRUE(third.waitForText("Введите /")) << third.describe();
    third.send("/");
    expectScreen(third, [](const VtScreen &screen) { return rowStartsWith(screen, 25, "/  "); }, "'/' opens an empty line");
    third.send(kEsc + "[A");
    third.send(kEsc + "[B");
    third.send("z");
    expectScreen(third, [](const VtScreen &screen) { return rowStartsWith(screen, 25, "/z  "); }, "arrows inserted no pattern");
    third.send("\r");
    expectScreen(third, [](const VtScreen &screen) { return screen.contains("Нет совпадений"); }, "typed pattern applied");
    third.send("q");
    ASSERT_TRUE(third.waitForExit()) << third.describe();
    EXPECT_EQ(0u, third.exitCode());
    // The file of the first two sessions is left as it was.
    EXPECT_EQ("{\"version\":1,\"patterns\":[\"ordinary\",\"ERROR\"]}\n", readFileBytes(historyPath.string()));
}
