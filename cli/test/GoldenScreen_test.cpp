#include "ScenarioHarness.hpp"

#include "ScenarioData.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace parserlog::native::cli;
using namespace parserlog::native::cli::test;

namespace {

namespace fs = std::filesystem;

fs::path goldenDirectory()
{
    return fs::path(PARSERLOG_TEST_SOURCE_DIR) / "golden";
}

// PARSERLOG_UPDATE_SNAPSHOTS=1 rewrites the golden files instead of comparing.
bool updateSnapshots()
{
    const char *value = std::getenv("PARSERLOG_UPDATE_SNAPSHOTS");
    return value != nullptr && value[0] != '\0' && std::string(value) != "0";
}

std::string normalizeNewlines(const std::string &text)
{
    std::string result;
    result.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n')
            continue;
        result.push_back(text[i]);
    }
    return result;
}

std::string readGolden(const fs::path &path)
{
    std::ifstream file(path, std::ios::binary);
    std::ostringstream buffer;
    buffer << file.rdbuf();
    std::string text = normalizeNewlines(buffer.str());
    // Tolerate a UTF-8 byte order mark added by an editor.
    if (text.size() >= 3 && text.compare(0, 3, "\xEF\xBB\xBF") == 0)
        text.erase(0, 3);
    return text;
}

void writeGolden(const fs::path &path, const std::string &text)
{
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    file.close();
    if (!file)
        FAIL() << "cannot write golden file: " << path.string();
}

std::vector<std::string> splitLines(const std::string &text)
{
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start < text.size())
    {
        const std::size_t end = text.find('\n', start);
        if (end == std::string::npos)
        {
            lines.push_back(text.substr(start));
            break;
        }
        lines.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    return lines;
}

// Row-by-row diff of the expected and the actual dump.
std::string lineDiff(const std::string &expected, const std::string &actual)
{
    const std::vector<std::string> expectedLines = splitLines(expected);
    const std::vector<std::string> actualLines = splitLines(actual);
    std::ostringstream out;
    out << "--- эталон\n+++ фактический кадр\n";
    const std::size_t count = std::max(expectedLines.size(), actualLines.size());
    for (std::size_t i = 0; i < count; ++i)
    {
        const bool hasExpected = i < expectedLines.size();
        const bool hasActual = i < actualLines.size();
        if (hasExpected && hasActual && expectedLines[i] == actualLines[i])
            continue;
        out << "@ строка " << (i + 1) << "\n";
        if (hasExpected)
            out << "-" << expectedLines[i] << "\n";
        if (hasActual)
            out << "+" << actualLines[i] << "\n";
    }
    return out.str();
}

void expectGolden(const std::string &name, const ScreenFrame &frame)
{
    const std::string actual = dumpFrame(frame);
    const fs::path file = goldenDirectory() / (name + ".txt");
    if (updateSnapshots())
    {
        writeGolden(file, actual);
        std::printf("updated golden: %s\n", file.string().c_str());
        return;
    }
    if (!fs::exists(file))
    {
        FAIL() << "отсутствует эталон: " << file.string() << "\n--- фактический кадр ---\n" << actual
               << "\n(запустите тест с PARSERLOG_UPDATE_SNAPSHOTS=1, чтобы создать эталон)";
    }
    const std::string expected = readGolden(file);
    if (expected != actual)
    {
        FAIL() << "кадр отличается от эталона: " << file.string() << "\n"
               << lineDiff(expected, actual)
               << "\n(если изменение намеренное, запустите тест с PARSERLOG_UPDATE_SNAPSHOTS=1)";
    }
}

// Drives one scenario at the given size and compares the final frame with
// the golden file <name>.txt.
template <typename Setup>
void checkGolden(const std::string &name, const std::string &content, int width, int height, Setup setup)
{
    ScenarioEnv env(content, width, height);
    ASSERT_TRUE(env.opened());
    Scenario scenario(env.app(), env.terminal(), env.clipboard(), name);
    setup(scenario, env);
    env.app().render();
    expectGolden(name, env.app().lastFrame());
}

} // namespace

// --- Golden frames at 140x26 ----------------------------------------------

TEST(GoldenScreenTest, EmptyScreen)
{
    checkGolden("empty_screen", sampleLogContent(), 140, 26, [](Scenario &, ScenarioEnv &) {});
}

TEST(GoldenScreenTest, EmptyPattern)
{
    checkGolden("empty_pattern", sampleLogContent(), 140, 26,
                [](Scenario &scenario, ScenarioEnv &) { scenario.applyPattern(""); });
}

TEST(GoldenScreenTest, SearchWithHighlight)
{
    checkGolden("search_highlight", sampleLogContent(), 140, 26, [](Scenario &scenario, ScenarioEnv &) {
        scenario.applyPattern("ERROR").press(Key::Down).press(Key::Down);
    });
}

TEST(GoldenScreenTest, SameThreadMode)
{
    checkGolden("same_thread_mode", sampleLogContent(), 140, 26, [](Scenario &scenario, ScenarioEnv &) {
        scenario.applyPattern("ERROR").press(Key::Home).type("t");
    });
}

TEST(GoldenScreenTest, Marks)
{
    checkGolden("marks", sampleLogContent(), 140, 26, [](Scenario &scenario, ScenarioEnv &) {
        scenario.applyPattern("ERROR").press(Key::CtrlM).press(Key::Down).press(Key::Down).press(Key::CtrlM);
    });
}

TEST(GoldenScreenTest, InputError)
{
    checkGolden("input_error", sampleLogContent(), 140, 26, [](Scenario &scenario, ScenarioEnv &) {
        scenario.applyPattern("ERROR").press(Key::Slash).type("[").enter();
    });
}

TEST(GoldenScreenTest, NarrowTerminal)
{
    checkGolden("narrow_terminal", longLineLogContent(), 70, 26,
                [](Scenario &scenario, ScenarioEnv &) { scenario.applyPattern("ERROR"); });
}

// --- The comparison mechanism ----------------------------------------------

TEST(GoldenScreenTest, LineDiffReportsChangedRowsOnly)
{
    const std::string expected = "row1\nrow2\nrow3\n";
    const std::string actual = "row1\nROW2\nrow3\n";
    const std::string diff = lineDiff(expected, actual);
    EXPECT_NE(std::string::npos, diff.find("@ строка 2"));
    EXPECT_NE(std::string::npos, diff.find("-row2"));
    EXPECT_NE(std::string::npos, diff.find("+ROW2"));
    EXPECT_EQ(std::string::npos, diff.find("row1"));
    EXPECT_EQ(std::string::npos, diff.find("row3"));
    // Extra or missing rows are reported at the end.
    const std::string diffLength = lineDiff("a\n", "a\nb\n");
    EXPECT_NE(std::string::npos, diffLength.find("@ строка 2"));
    EXPECT_NE(std::string::npos, diffLength.find("+b"));
}

TEST(GoldenScreenTest, GoldenFilesAreReadableAndDumpsAreStableAcrossRenders)
{
    // Rendering twice without input must produce the identical dump.
    ScenarioEnv env(sampleLogContent(), 140, 26);
    Scenario scenario(env.app(), env.terminal(), env.clipboard(), "stable");
    scenario.applyPattern("ERROR").press(Key::Down);
    env.app().render();
    const std::string first = dumpFrame(env.app().lastFrame());
    env.app().render();
    EXPECT_EQ(first, dumpFrame(env.app().lastFrame()));
    // Every golden file present in the directory is non-empty and uses only dump symbols in its map lines.
    std::size_t files = 0;
    for (const auto &entry : fs::directory_iterator(goldenDirectory()))
    {
        if (entry.path().extension() != ".txt")
            continue;
        ++files;
        const std::string text = readGolden(entry.path());
        EXPECT_FALSE(text.empty()) << entry.path();
        std::vector<std::string> lines = splitLines(text);
        EXPECT_EQ(0u, lines.size() % 2) << entry.path();
        for (std::size_t i = 1; i < lines.size(); i += 2)
            EXPECT_EQ(std::string::npos, lines[i].find_first_not_of(".HSXME#s")) << entry.path() << " line " << i;
    }
    EXPECT_GE(files, 7u);
}
