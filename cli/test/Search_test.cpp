#include <cli/GroupMarks.hpp>
#include <cli/LogDocument.hpp>
#include <cli/SearchController.hpp>
#include <cli/SearchEngine.hpp>
#include <cli/SearchMatcher.hpp>

#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "TestUtil.hpp"

using namespace parserlog::native::cli;
using parserlog::native::cli::test::TempFile;

namespace {

std::string makeLog(int lineCount, int threads = 3)
{
    std::string content;
    for (int i = 1; i <= lineCount; ++i)
    {
        char time[16];
        std::snprintf(time, sizeof(time), "12:%02d:%02d", (i / 60) % 60, i % 60);
        content += std::string(time) + "\t0x" + std::to_string((i % threads) + 1) + "\tINFO\tcmp\t" +
                   (i % 7 == 0 ? "ERROR happened " : "ordinary message ") + std::to_string(i) + "\n";
    }
    return content;
}

std::vector<std::uint64_t> lineNumbers(const SearchResultStore &store)
{
    return store.lineNumbers();
}

bool sameResults(const SearchResultStore &a, const SearchResultStore &b)
{
    return a.offsets() == b.offsets() && a.lineNumbers() == b.lineNumbers();
}

} // namespace

TEST(SearchMatcherTest, LiteralFastPathAndRegexMatch)
{
    EXPECT_TRUE(SearchMatcher::isLiteralPattern("ERROR"));
    EXPECT_TRUE(SearchMatcher::isLiteralPattern("plain text 123"));
    EXPECT_FALSE(SearchMatcher::isLiteralPattern("ERR|WARN"));
    EXPECT_FALSE(SearchMatcher::isLiteralPattern("a.b"));

    const SearchMatcher literal("ERROR");
    EXPECT_TRUE(literal.isLiteral());
    EXPECT_FALSE(literal.isEmpty());
    const char *text = "xxERRORyy";
    EXPECT_TRUE(literal.matches(text, std::strlen(text)));
    EXPECT_FALSE(literal.matches("error only", 10));

    const SearchMatcher regex("ERR|WARN");
    EXPECT_FALSE(regex.isLiteral());
    EXPECT_TRUE(regex.matches("a WARN b", 8));
    EXPECT_TRUE(regex.matches("ERR", 3));
    EXPECT_FALSE(regex.matches("INFO", 4));

    const SearchMatcher empty("");
    EXPECT_TRUE(empty.isEmpty());
    EXPECT_TRUE(empty.matches("anything", 8));
    EXPECT_TRUE(empty.matches(nullptr, 0));
    EXPECT_FALSE(literal.matches(nullptr, 0));
}

TEST(SearchMatcherTest, InvalidRegexThrows)
{
    EXPECT_THROW(SearchMatcher("["), std::regex_error);
    EXPECT_THROW(SearchMatcher("(unclosed"), std::regex_error);
    // Forcing the regex path makes patterns with metacharacters behave identically.
    const SearchMatcher forced("ERR|WARN", true);
    EXPECT_FALSE(forced.isLiteral());
    EXPECT_TRUE(forced.matches("WARN", 4));
}

TEST(SearchMatcherTest, FindMatchSpansLiteralAndRegex)
{
    const char *text = "aXbXcX";
    const std::size_t length = std::strlen(text);
    const SearchMatcher literal("X");
    const std::vector<MatchSpan> spans = literal.findMatchSpans(text, length);
    ASSERT_EQ(3u, spans.size());
    EXPECT_EQ(1u, spans[0].offset);
    EXPECT_EQ(3u, spans[1].offset);
    EXPECT_EQ(5u, spans[2].offset);
    EXPECT_EQ(1u, spans[0].length);

    const SearchMatcher repeated("aa");
    const char *aaa = "aaaaa";
    const std::vector<MatchSpan> literalSpans = repeated.findMatchSpans(aaa, 5);
    ASSERT_EQ(2u, literalSpans.size());
    EXPECT_EQ(0u, literalSpans[0].offset);
    EXPECT_EQ(2u, literalSpans[1].offset);

    const SearchMatcher regex("ERR|WARN");
    const std::string line = "ERR first WARN second ERR";
    const std::vector<MatchSpan> regexSpans = regex.findMatchSpans(line.data(), line.size());
    ASSERT_EQ(3u, regexSpans.size());
    EXPECT_EQ(0u, regexSpans[0].offset);
    EXPECT_EQ(3u, regexSpans[0].length);
    EXPECT_EQ(10u, regexSpans[1].offset);
    EXPECT_EQ(4u, regexSpans[1].length);
    EXPECT_EQ(22u, regexSpans[2].offset);

    const SearchMatcher empty("");
    EXPECT_TRUE(empty.findMatchSpans(text, length).empty());

    // Zero-length regex matches are not highlighted.
    const SearchMatcher zeroLength("x*");
    EXPECT_TRUE(zeroLength.findMatchSpans("abc", 3).empty());

    const SearchMatcher missing("ZZZZ");
    EXPECT_TRUE(missing.findMatchSpans("abc", 3).empty());
}

TEST(SearchEngineTest, LiteralAndRegexFindExpectedLines)
{
    TempFile file(makeLog(30), "search");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    const SearchMatcher literal("ERROR");
    // Force the std::regex path for the same literal text to verify equivalence.
    const SearchMatcher regex("ERROR", true);
    EXPECT_TRUE(literal.isLiteral());
    EXPECT_FALSE(regex.isLiteral());
    const SearchResultStore a = SearchEngine::search(document, literal, 1, 0);
    const SearchResultStore b = SearchEngine::search(document, regex, 1, 0);
    EXPECT_TRUE(sameResults(a, b));
    // Also compare match spans used for highlighting.
    const std::string sample = "xx ERROR yy ERROR";
    EXPECT_EQ(literal.findMatchSpans(sample.data(), sample.size()), regex.findMatchSpans(sample.data(), sample.size()));
    ASSERT_EQ(4u, a.size());
    EXPECT_EQ((std::vector<std::uint64_t>{7, 14, 21, 28}), lineNumbers(a));
    for (std::size_t i = 0; i < a.size(); ++i)
        EXPECT_EQ(a.lineNumbers()[i], document.lineMap().lineNumberAt(a.offsets()[i]));

    const SearchMatcher alternation("ordinary|ERROR");
    const SearchResultStore all = SearchEngine::search(document, alternation, 1, 0);
    EXPECT_EQ(30u, all.size());
    EXPECT_EQ(1u, all.lineNumbers().front());
    EXPECT_EQ(30u, all.lineNumbers().back());

    const SearchMatcher none("nothing-like-this");
    EXPECT_TRUE(SearchEngine::search(document, none, 2, 0).empty());
}

TEST(SearchEngineTest, DeterministicOrderAcrossThreadsAndBlockSizes)
{
    TempFile file(makeLog(500), "parallel");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    const SearchMatcher matcher("ERROR|ordinary");
    const SearchResultStore baseline = SearchEngine::search(document, matcher, 1, 0);
    ASSERT_EQ(500u, baseline.size());
    for (unsigned threads : {1u, 2u, 3u, 8u})
    {
        for (std::size_t blockSize : {std::size_t(1), std::size_t(7), std::size_t(64), std::size_t(4096), std::size_t(0)})
        {
            const SearchResultStore results = SearchEngine::search(document, matcher, threads, blockSize);
            EXPECT_TRUE(sameResults(baseline, results)) << "threads=" << threads << " block=" << blockSize;
        }
    }
}

TEST(SearchEngineTest, FallbackReaderProducesSameResults)
{
    TempFile file(makeLog(100), "fallbacksearch");
    LogDocument mapped;
    LogDocument fallback;
    ASSERT_TRUE(mapped.open(file.path(), FormatConfig::defaultConfig(), false));
    ASSERT_TRUE(fallback.open(file.path(), FormatConfig::defaultConfig(), true));
    const SearchMatcher matcher("ERROR");
    const SearchResultStore a = SearchEngine::search(mapped, matcher, 4, 128);
    const SearchResultStore b = SearchEngine::search(fallback, matcher, 4, 128);
    EXPECT_TRUE(sameResults(a, b));
    EXPECT_FALSE(a.empty());
}

TEST(SearchEngineTest, FallbackReaderFilteredModeProducesSameResults)
{
    const std::string content =
        "header marker\n"
        "12:00:00\t0x1\tINFO\tcmp\tERROR one\n"
        "marker continuation\n"
        "12:00:01\t0x2\tWARN\t\tok\n"
        "12:00:02\t0x3\tINFO\tcmp\tERROR two\n";
    TempFile file(content, "fallbackfiltered");
    FormatConfig config = FormatConfig::defaultConfig();
    config.includeNonFormatLines = false;
    LogDocument mapped;
    LogDocument fallback;
    ASSERT_TRUE(mapped.open(file.path(), config, false));
    ASSERT_TRUE(fallback.open(file.path(), config, true));
    EXPECT_TRUE(fallback.lineMap().isFiltered());
    EXPECT_FALSE(fallback.fileView().isMapped());
    const SearchMatcher matcher("ERROR|ok");
    const SearchResultStore a = SearchEngine::search(mapped, matcher, 3, 0);
    const SearchResultStore b = SearchEngine::search(fallback, matcher, 3, 0);
    EXPECT_TRUE(sameResults(a, b));
    ASSERT_EQ(3u, a.size());
}

TEST(SearchEngineTest, HandlesEmptyAndSingleLineWithoutNewline)
{
    TempFile emptyFile("", "searchempty");
    LogDocument emptyDoc;
    ASSERT_TRUE(emptyDoc.open(emptyFile.path(), FormatConfig::defaultConfig(), false));
    EXPECT_TRUE(SearchEngine::search(emptyDoc, SearchMatcher("x"), 2, 0).empty());

    TempFile single("ERROR no newline", "singleline");
    LogDocument singleDoc;
    ASSERT_TRUE(singleDoc.open(single.path(), FormatConfig::defaultConfig(), false));
    const SearchResultStore result = SearchEngine::search(singleDoc, SearchMatcher("ERROR"), 2, 0);
    ASSERT_EQ(1u, result.size());
    EXPECT_EQ(1u, result.lineNumberAt(0));
    EXPECT_EQ(0u, result.offsetAt(0));
}

TEST(SearchEngineTest, SkipsCrLfAndPreservesLineLengths)
{
    TempFile file("12:00:00\t0x1\tINFO\tcmp\tERROR one\r\n12:00:01\t0x1\tINFO\tcmp\tok\r\n12:00:02\t0x1\tINFO\tcmp\tERROR two\r\n", "crlf");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    const SearchResultStore result = SearchEngine::search(document, SearchMatcher("ERROR"), 2, 5);
    ASSERT_EQ(2u, result.size());
    EXPECT_EQ(1u, result.lineNumberAt(0));
    EXPECT_EQ(3u, result.lineNumberAt(1));
    // Matching must not see the trailing CR, so end-of-line anchored patterns still match.
    const SearchResultStore anchored = SearchEngine::search(document, SearchMatcher("one$"), 1, 0);
    ASSERT_EQ(1u, anchored.size());
    EXPECT_EQ(1u, anchored.lineNumberAt(0));
}

TEST(SearchEngineTest, FilteredModeSearchesOnlyIncludedLines)
{
    TempFile file("header marker\n12:00:00\t0x1\tINFO\tcmp\tERROR one\nmarker continuation\n12:00:01\t0x2\tWARN\t\tok\n12:00:02\t0x3\tINFO\tcmp\tERROR two\n", "filteredsearch");
    FormatConfig config = FormatConfig::defaultConfig();
    config.includeNonFormatLines = false;
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), config, false));
    EXPECT_TRUE(document.lineMap().isFiltered());
    EXPECT_EQ(3u, document.includedCount());

    const SearchResultStore markers = SearchEngine::search(document, SearchMatcher("ERROR"), 3, 0);
    ASSERT_EQ(2u, markers.size());
    EXPECT_EQ(2u, markers.lineNumberAt(0));
    EXPECT_EQ(5u, markers.lineNumberAt(1));
    for (std::size_t i = 0; i < markers.size(); ++i)
        EXPECT_EQ(markers.lineNumbers()[i], document.lineMap().lineNumberAt(markers.offsets()[i]));

    const SearchResultStore nonFormat = SearchEngine::search(document, SearchMatcher("marker"), 2, 0);
    EXPECT_TRUE(nonFormat.empty());

    const SearchResultStore all = SearchEngine::search(document, SearchMatcher("ERROR|INFO|WARN"), 4, 0);
    EXPECT_EQ(3u, all.size());
}

TEST(SearchEngineTest, ManyMatchesAreStoredCompactly)
{
    const int lineCount = 3000;
    TempFile file(makeLog(lineCount), "manymatches");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    const SearchResultStore result = SearchEngine::search(document, SearchMatcher("ordinary|ERROR"), 4, 0);
    EXPECT_EQ(static_cast<std::size_t>(lineCount), result.size());
    // Two uint64 per match (offset and line number), no line text copies.
    EXPECT_EQ(result.size() * 2u * sizeof(std::uint64_t), result.memoryBytes());
}

TEST(SearchControllerTest, StatesAndTransitions)
{
    TempFile file(makeLog(20), "controller");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    GroupMarks marks;
    SearchController controller;
    controller.setThreadCount(2);
    controller.setBlockSize(64);
    EXPECT_EQ(2u, controller.threadCount());
    EXPECT_EQ(SearchState::None, controller.state());
    EXPECT_EQ(nullptr, controller.document());
    EXPECT_EQ(0u, controller.count());
    EXPECT_FALSE(controller.hasResults());
    EXPECT_EQ(nullptr, controller.activeMatcher());
    EXPECT_THROW(controller.lineAt(0), std::out_of_range);

    controller.setMarks(&marks);
    controller.setDocument(&document);
    EXPECT_EQ(&document, controller.document());
    EXPECT_EQ(SearchState::None, controller.state());

    EXPECT_TRUE(controller.apply("ERROR"));
    EXPECT_EQ(SearchState::Matches, controller.state());
    EXPECT_EQ("ERROR", controller.pattern());
    EXPECT_TRUE(controller.error().empty());
    ASSERT_TRUE(controller.activeMatcher() != nullptr);
    EXPECT_EQ(2u, controller.count());
    EXPECT_TRUE(controller.hasResults());
    EXPECT_EQ(7u, controller.lineAt(0).lineNumber);
    EXPECT_EQ(14u, controller.lineAt(1).lineNumber);
    EXPECT_EQ(document.includedLineAt(7).offset, controller.lineAt(0).offset);
    EXPECT_THROW(controller.lineAt(controller.count()), std::out_of_range);

    // Marks are cleared by a successful new search.
    GroupMarks marksCleared;
    controller.setMarks(&marksCleared);
    LineView anchor = controller.lineAt(0);
    marksCleared.toggle(anchor, {});
    ASSERT_EQ(1u, marksCleared.count());
    EXPECT_TRUE(controller.apply("ordinary"));
    EXPECT_EQ(0u, marksCleared.count());

    const SearchMatcher *previousMatcher = controller.activeMatcher();
    EXPECT_FALSE(controller.apply("["));
    EXPECT_EQ(SearchState::Matches, controller.state());
    EXPECT_EQ("ordinary", controller.pattern());
    EXPECT_NE(controller.error().find("["), std::string::npos);
    EXPECT_TRUE(controller.activeMatcher() != nullptr);
    // Same compiled matcher object is kept on regex error.
    EXPECT_EQ(previousMatcher, controller.activeMatcher());
    EXPECT_GT(controller.count(), 0u);
    controller.clearError();
    EXPECT_TRUE(controller.error().empty());

    EXPECT_TRUE(controller.apply(""));
    EXPECT_EQ(SearchState::AllLines, controller.state());
    EXPECT_TRUE(controller.pattern().empty());
    EXPECT_EQ(nullptr, controller.activeMatcher());
    EXPECT_EQ(20u, controller.count());
    EXPECT_TRUE(controller.hasResults());
    EXPECT_EQ(1u, controller.lineAt(0).lineNumber);
    EXPECT_EQ(20u, controller.lineAt(19).lineNumber);

    EXPECT_TRUE(controller.apply("never-matches-anything"));
    EXPECT_EQ(SearchState::Empty, controller.state());
    EXPECT_EQ(0u, controller.count());
    EXPECT_FALSE(controller.hasResults());
    EXPECT_THROW(controller.lineAt(0), std::out_of_range);

    controller.reset();
    EXPECT_EQ(SearchState::None, controller.state());
    EXPECT_TRUE(controller.pattern().empty());
    EXPECT_TRUE(controller.error().empty());
    EXPECT_EQ(0u, controller.count());
    EXPECT_TRUE(controller.store().offsets().empty());
}

TEST(SearchControllerTest, EmptyFileBehavesAsAllLinesWithZeroCount)
{
    TempFile file("", "controllerempty");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    SearchController controller;
    controller.setDocument(&document);
    EXPECT_TRUE(controller.apply(""));
    EXPECT_EQ(SearchState::AllLines, controller.state());
    EXPECT_EQ(0u, controller.count());
    EXPECT_FALSE(controller.hasResults());
    EXPECT_THROW(controller.lineAt(0), std::out_of_range);
    EXPECT_TRUE(controller.apply("x"));
    EXPECT_EQ(SearchState::Empty, controller.state());
}

TEST(SearchControllerTest, FilteredDocumentAllLinesUsesIncludedCount)
{
    TempFile file("header\n12:00:00\t0x1\tINFO\tcmp\tfirst\nnon-format\n12:00:01\t0x2\tWARN\t\tsecond\n", "controllerfiltered");
    FormatConfig config = FormatConfig::defaultConfig();
    config.includeNonFormatLines = false;
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), config, false));
    SearchController controller;
    controller.setDocument(&document);
    EXPECT_TRUE(controller.apply(""));
    EXPECT_EQ(SearchState::AllLines, controller.state());
    EXPECT_EQ(2u, controller.count());
    EXPECT_EQ(2u, controller.lineAt(0).lineNumber);
    EXPECT_EQ(4u, controller.lineAt(1).lineNumber);
    EXPECT_TRUE(controller.apply("first"));
    EXPECT_EQ(SearchState::Matches, controller.state());
    ASSERT_EQ(1u, controller.count());
    EXPECT_EQ(2u, controller.lineAt(0).lineNumber);
}
