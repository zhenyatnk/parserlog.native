#include "ConsoleTestUtil.hpp"

#include <gtest/gtest.h>

#include <functional>
#include <cstdio>
#include <string>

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
