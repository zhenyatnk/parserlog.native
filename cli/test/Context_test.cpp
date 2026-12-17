#include <cli/ContextBuilder.hpp>
#include <cli/LogDocument.hpp>
#include <cli/ThreadIndex.hpp>

#include <gtest/gtest.h>

#include <cstdio>
#include <string>
#include <vector>

#include "TestUtil.hpp"

using namespace parserlog::native::cli;
using parserlog::native::cli::test::TempFile;

namespace {

std::string formattedLine(int second, int thread, const std::string &message)
{
    char time[16];
    std::snprintf(time, sizeof(time), "12:00:%02d", second);
    return std::string(time) + "\t0x" + std::to_string(thread) + "\tINFO\tcmp\t" + message;
}

std::vector<std::uint64_t> lineNumbers(const std::vector<ContextLine> &lines)
{
    std::vector<std::uint64_t> result;
    for (const auto &line : lines)
        result.push_back(line.line.lineNumber);
    return result;
}

std::size_t selectedIndex(const std::vector<ContextLine> &lines)
{
    for (std::size_t i = 0; i < lines.size(); ++i)
    {
        if (lines[i].selected)
            return i;
    }
    return lines.size();
}

} // namespace

TEST(ContextBuilderTest, EmptyWithoutSelectedLine)
{
    TempFile file(formattedLine(0, 1, "a") + "\n", "ctxempty");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    ThreadIndex index(document);
    ContextBuilder builder(document, index);
    EXPECT_TRUE(builder.build(LineView(), ContextMode::AllThreads).empty());
    EXPECT_TRUE(builder.build(LineView(), ContextMode::SameThread).empty());
    EXPECT_FALSE(index.built());

    LogDocument closed;
    ContextBuilder closedBuilder(closed, index);
    EXPECT_TRUE(closedBuilder.build(document.includedLineAt(1), ContextMode::AllThreads).empty());
}

TEST(ContextBuilderTest, AllThreadsReturnsFiveBeforeAndAfterInFileOrder)
{
    std::string content;
    for (int i = 1; i <= 15; ++i)
        content += formattedLine(i % 60, (i % 2) + 1, "message " + std::to_string(i)) + "\n";
    TempFile file(content, "ctxall");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    ThreadIndex index(document);
    ContextBuilder builder(document, index);

    const LineView middle = document.lineAtPhysical(8);
    const std::vector<ContextLine> context = builder.build(middle, ContextMode::AllThreads);
    ASSERT_EQ(11u, context.size());
    EXPECT_EQ((std::vector<std::uint64_t>{3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13}), lineNumbers(context));
    EXPECT_EQ(5u, selectedIndex(context));
    EXPECT_EQ(middle.offset, context[5].line.offset);
    for (std::size_t i = 0; i < context.size(); ++i)
        EXPECT_EQ(i == 5u, context[i].selected);
    EXPECT_FALSE(index.built());

    const std::vector<ContextLine> atStart = builder.build(document.lineAtPhysical(1), ContextMode::AllThreads);
    ASSERT_EQ(6u, atStart.size());
    EXPECT_EQ((std::vector<std::uint64_t>{1, 2, 3, 4, 5, 6}), lineNumbers(atStart));
    EXPECT_EQ(0u, selectedIndex(atStart));

    const std::vector<ContextLine> atEnd = builder.build(document.lineAtPhysical(15), ContextMode::AllThreads);
    ASSERT_EQ(6u, atEnd.size());
    EXPECT_EQ((std::vector<std::uint64_t>{10, 11, 12, 13, 14, 15}), lineNumbers(atEnd));
    EXPECT_EQ(5u, selectedIndex(atEnd));
    EXPECT_FALSE(index.built());
}

TEST(ContextBuilderTest, AllThreadsIncludesNonFormatNeighboursWhenPresent)
{
    const std::string content =
        "header\n"
        "12:00:00\t0x1\tINFO\tcmp\tone\n"
        "continuation\n"
        "12:00:01\t0x2\tINFO\tcmp\ttwo\n"
        "empty-\n";
    TempFile file(content, "ctxnonformat");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    ThreadIndex index(document);
    ContextBuilder builder(document, index);
    const std::vector<ContextLine> context = builder.build(document.lineAtPhysical(2), ContextMode::AllThreads);
    EXPECT_TRUE(document.parseLine(document.lineAtPhysical(2)).formatted);
    EXPECT_FALSE(document.parseLine(document.lineAtPhysical(1)).formatted);
    EXPECT_FALSE(document.parseLine(document.lineAtPhysical(3)).formatted);
    EXPECT_EQ((std::vector<std::uint64_t>{1, 2, 3, 4, 5}), lineNumbers(context));
    EXPECT_EQ(1u, selectedIndex(context));
}

TEST(ContextBuilderTest, SameThreadSkipsOtherThreadsAndNonFormatLines)
{
    std::vector<std::string> lines;
    lines.push_back("header");
    lines.push_back(formattedLine(0, 1, "t1-0"));
    lines.push_back(formattedLine(1, 2, "t2-0"));
    lines.push_back("non-format insertion");
    for (int i = 1; i <= 12; ++i)
    {
        lines.push_back(formattedLine(i % 60, 1, "t1-" + std::to_string(i)));
        lines.push_back(formattedLine((i + 20) % 60, 2, "t2-" + std::to_string(i)));
    }
    std::string content;
    for (std::size_t i = 0; i < lines.size(); ++i)
        content += lines[i] + (i + 1 < lines.size() ? "\n" : "");
    TempFile file(content, "ctxthread");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    ThreadIndex index(document);
    ContextBuilder builder(document, index);

    // Physical line containing t1-6: header(1), t1-0(2), t2-0(3), ins(4),
    // then pairs t1-i/t2-i starting at line 5: t1-6 at 5 + 2*(6-1) = 15.
    const std::uint64_t selectedNumber = 5u + 2u * 5u;
    const LineView selected = document.lineAtPhysical(selectedNumber);
    EXPECT_TRUE(document.parseLine(selected).formatted);
    const std::vector<ContextLine> context = builder.build(selected, ContextMode::SameThread);
    ASSERT_EQ(11u, context.size());
    EXPECT_EQ(5u, selectedIndex(context));
    EXPECT_TRUE(index.built());
    // Thread 1 lines: 2 (t1-0), 5 (t1-1), ..., 15 (t1-6), ..., 25 (t1-11), 27 (t1-12).
    // Around t1-6 (7th line of thread 1): t1-1..t1-11, physical lines 5,7,9,11,13,15,17,19,21,23,25.
    const std::vector<std::uint64_t> expected = {5, 7, 9, 11, 13, 15, 17, 19, 21, 23, 25};
    EXPECT_EQ(expected, lineNumbers(context));
    for (std::size_t i = 0; i < context.size(); ++i)
        EXPECT_EQ(i == 5u, context[i].selected);
    for (const auto &line : context)
    {
        const ParsedLine parsed = document.parseLine(line.line);
        ASSERT_TRUE(parsed.formatted);
        EXPECT_EQ(1u, parsed.threadId);
    }

    // Near the start: only available thread lines are returned.
    const LineView firstThreadLine = document.lineAtPhysical(2);
    const std::vector<ContextLine> start = builder.build(firstThreadLine, ContextMode::SameThread);
    ASSERT_EQ(6u, start.size());
    EXPECT_EQ((std::vector<std::uint64_t>{2, 5, 7, 9, 11, 13}), lineNumbers(start));
    EXPECT_EQ(0u, selectedIndex(start));

    // Near the end: only available thread lines are returned.
    const LineView lastThreadLine = document.lineAtPhysical(27);
    const std::vector<ContextLine> end = builder.build(lastThreadLine, ContextMode::SameThread);
    ASSERT_EQ(6u, end.size());
    EXPECT_EQ((std::vector<std::uint64_t>{17, 19, 21, 23, 25, 27}), lineNumbers(end));
    EXPECT_EQ(5u, selectedIndex(end));
}

TEST(ContextBuilderTest, SameThreadNonFormatLineShowsOnlyItself)
{
    const std::string content =
        "header line\n"
        "12:00:00\t0x1\tINFO\tcmp\tone\n"
        "12:00:01\t0x1\tINFO\tcmp\ttwo\n";
    TempFile file(content, "ctxthreadnonformat");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    ThreadIndex index(document);
    ContextBuilder builder(document, index);
    const std::vector<ContextLine> context = builder.build(document.lineAtPhysical(1), ContextMode::SameThread);
    ASSERT_EQ(1u, context.size());
    EXPECT_TRUE(context[0].selected);
    EXPECT_EQ(1u, context[0].line.lineNumber);
    EXPECT_TRUE(index.built());
}

TEST(ContextBuilderTest, CrLfContextLinesExcludeLineEndings)
{
    TempFile file("a\r\nb\r\nc\r\nd\r\ne\r\nf\r\ng\r\n", "ctxcrlf");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    ThreadIndex index(document);
    ContextBuilder builder(document, index);
    const std::vector<ContextLine> context = builder.build(document.lineAtPhysical(4), ContextMode::AllThreads);
    ASSERT_EQ(7u, context.size());
    const std::vector<std::string> expected = {"a", "b", "c", "d", "e", "f", "g"};
    for (std::size_t i = 0; i < context.size(); ++i)
        EXPECT_EQ(expected[i], document.rawText(context[i].line));
    EXPECT_EQ(3u, selectedIndex(context));
}

TEST(ContextBuilderTest, FilteredDocumentContextSkipsExcludedLines)
{
    const std::string content =
        "metadata\n"
        "12:00:00\t0x1\tINFO\tcmp\tA\n"
        "continuation\n"
        "12:00:01\t0x2\tINFO\tcmp\tB\n"
        "more continuation\n"
        "12:00:02\t0x1\tINFO\tcmp\tC\n"
        "12:00:03\t0x2\tINFO\tcmp\tD\n"
        "end marker\n";
    TempFile file(content, "ctxfiltered");
    FormatConfig config = FormatConfig::defaultConfig();
    config.includeNonFormatLines = false;
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), config, false));
    ASSERT_EQ(4u, document.includedCount());
    ThreadIndex index(document);
    ContextBuilder builder(document, index);

    // Included lines are physical 2,4,6,7.
    const std::vector<ContextLine> context = builder.build(document.includedLineAt(2), ContextMode::AllThreads);
    ASSERT_EQ(4u, context.size());
    EXPECT_EQ((std::vector<std::uint64_t>{2, 4, 6, 7}), lineNumbers(context));
    EXPECT_EQ(1u, selectedIndex(context));
    EXPECT_EQ("12:00:01\t0x2\tINFO\tcmp\tB", document.rawText(context[1].line));
    EXPECT_FALSE(index.built());
}

TEST(ContextBuilderTest, DisplayWindowFillsCapacityCenteredAndClampsAtBoundaries)
{
    std::string content;
    for (int i = 1; i <= 30; ++i)
        content += formattedLine(i % 60, 1, "message " + std::to_string(i)) + "\n";
    TempFile file(content, "ctxwindow");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    ThreadIndex index(document);
    ContextBuilder builder(document, index);

    const std::vector<ContextLine> ten = builder.buildWindow(document.lineAtPhysical(15), ContextMode::AllThreads, 10);
    ASSERT_EQ(10u, ten.size());
    EXPECT_EQ((std::vector<std::uint64_t>{10, 11, 12, 13, 14, 15, 16, 17, 18, 19}), lineNumbers(ten));
    EXPECT_EQ(5u, selectedIndex(ten));

    const std::vector<ContextLine> eleven = builder.buildWindow(document.lineAtPhysical(15), ContextMode::AllThreads, 11);
    ASSERT_EQ(11u, eleven.size());
    EXPECT_EQ((std::vector<std::uint64_t>{10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20}), lineNumbers(eleven));
    EXPECT_EQ(5u, selectedIndex(eleven));

    const std::vector<ContextLine> atStart = builder.buildWindow(document.lineAtPhysical(1), ContextMode::AllThreads, 10);
    ASSERT_EQ(10u, atStart.size());
    EXPECT_EQ((std::vector<std::uint64_t>{1, 2, 3, 4, 5, 6, 7, 8, 9, 10}), lineNumbers(atStart));
    EXPECT_EQ(0u, selectedIndex(atStart));

    const std::vector<ContextLine> nearStart = builder.buildWindow(document.lineAtPhysical(3), ContextMode::AllThreads, 10);
    ASSERT_EQ(10u, nearStart.size());
    EXPECT_EQ((std::vector<std::uint64_t>{1, 2, 3, 4, 5, 6, 7, 8, 9, 10}), lineNumbers(nearStart));
    EXPECT_EQ(2u, selectedIndex(nearStart));

    const std::vector<ContextLine> nearEnd = builder.buildWindow(document.lineAtPhysical(28), ContextMode::AllThreads, 10);
    ASSERT_EQ(10u, nearEnd.size());
    EXPECT_EQ((std::vector<std::uint64_t>{21, 22, 23, 24, 25, 26, 27, 28, 29, 30}), lineNumbers(nearEnd));
    EXPECT_EQ(7u, selectedIndex(nearEnd));

    const std::vector<ContextLine> atEnd = builder.buildWindow(document.lineAtPhysical(30), ContextMode::AllThreads, 10);
    ASSERT_EQ(10u, atEnd.size());
    EXPECT_EQ((std::vector<std::uint64_t>{21, 22, 23, 24, 25, 26, 27, 28, 29, 30}), lineNumbers(atEnd));
    EXPECT_EQ(9u, selectedIndex(atEnd));

    const std::vector<ContextLine> allAvailable = builder.buildWindow(document.lineAtPhysical(5), ContextMode::AllThreads, 100);
    ASSERT_EQ(30u, allAvailable.size());
    EXPECT_EQ(1u, allAvailable.front().line.lineNumber);
    EXPECT_EQ(30u, allAvailable.back().line.lineNumber);
    EXPECT_EQ(4u, selectedIndex(allAvailable));

    EXPECT_TRUE(builder.buildWindow(document.lineAtPhysical(15), ContextMode::AllThreads, 0).empty());
    EXPECT_TRUE(builder.buildWindow(document.lineAtPhysical(15), ContextMode::AllThreads, -3).empty());
    EXPECT_FALSE(index.built());
}

TEST(ContextBuilderTest, DisplayWindowSameThreadFillsCapacityAndSkipsOtherThreads)
{
    std::vector<std::string> lines;
    lines.push_back("header");
    lines.push_back(formattedLine(0, 1, "t1-0"));
    lines.push_back(formattedLine(1, 2, "t2-0"));
    lines.push_back("non-format insertion");
    for (int i = 1; i <= 12; ++i)
    {
        lines.push_back(formattedLine(i % 60, 1, "t1-" + std::to_string(i)));
        lines.push_back(formattedLine((i + 20) % 60, 2, "t2-" + std::to_string(i)));
    }
    std::string content;
    for (std::size_t i = 0; i < lines.size(); ++i)
        content += lines[i] + (i + 1 < lines.size() ? "\n" : "");
    TempFile file(content, "ctxwindowthread");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    ThreadIndex index(document);
    ContextBuilder builder(document, index);

    const LineView selected = document.lineAtPhysical(15);
    const std::vector<ContextLine> window = builder.buildWindow(selected, ContextMode::SameThread, 8);
    ASSERT_EQ(8u, window.size());
    EXPECT_EQ((std::vector<std::uint64_t>{7, 9, 11, 13, 15, 17, 19, 21}), lineNumbers(window));
    EXPECT_EQ(4u, selectedIndex(window));
    for (const auto &line : window)
        EXPECT_EQ(1u, document.parseLine(line.line).threadId);

    const std::vector<ContextLine> start = builder.buildWindow(document.lineAtPhysical(2), ContextMode::SameThread, 8);
    ASSERT_EQ(8u, start.size());
    EXPECT_EQ((std::vector<std::uint64_t>{2, 5, 7, 9, 11, 13, 15, 17}), lineNumbers(start));
    EXPECT_EQ(0u, selectedIndex(start));

    const std::vector<ContextLine> all = builder.buildWindow(selected, ContextMode::SameThread, 100);
    ASSERT_EQ(13u, all.size());
    EXPECT_EQ(6u, selectedIndex(all));
}

TEST(ContextBuilderTest, DisplayWindowFilteredDocumentKeepsIncludedLinesOnly)
{
    const std::string content =
        "metadata\n"
        "12:00:00\t0x1\tINFO\tcmp\tA\n"
        "continuation\n"
        "12:00:01\t0x2\tINFO\tcmp\tB\n"
        "more continuation\n"
        "12:00:02\t0x1\tINFO\tcmp\tC\n"
        "12:00:03\t0x2\tINFO\tcmp\tD\n"
        "end marker\n";
    TempFile file(content, "ctxwindowfiltered");
    FormatConfig config = FormatConfig::defaultConfig();
    config.includeNonFormatLines = false;
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), config, false));
    ThreadIndex index(document);
    ContextBuilder builder(document, index);

    const std::vector<ContextLine> window =
        builder.buildWindow(document.includedLineAt(1), ContextMode::AllThreads, 3);
    ASSERT_EQ(3u, window.size());
    EXPECT_EQ((std::vector<std::uint64_t>{2, 4, 6}), lineNumbers(window));
    EXPECT_EQ(0u, selectedIndex(window));

    const std::vector<ContextLine> all =
        builder.buildWindow(document.includedLineAt(1), ContextMode::AllThreads, 10);
    ASSERT_EQ(4u, all.size());
    EXPECT_EQ((std::vector<std::uint64_t>{2, 4, 6, 7}), lineNumbers(all));
    EXPECT_EQ(0u, selectedIndex(all));
}

TEST(ContextBuilderTest, ContextUpdatesForEachFoundLine)
{
    std::string content;
    for (int i = 1; i <= 30; ++i)
        content += formattedLine(i % 60, 1, (i % 5 == 0 ? "match " : "other ") + std::to_string(i)) + "\n";
    TempFile file(content, "ctxnavigation");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    ThreadIndex index(document);
    ContextBuilder builder(document, index);
    for (std::uint64_t lineNumber : {6u, 10u, 15u, 20u, 25u})
    {
        const std::vector<ContextLine> context = builder.build(document.lineAtPhysical(lineNumber), ContextMode::AllThreads);
        EXPECT_EQ(11u, context.size());
        EXPECT_EQ(lineNumber - 5, context.front().line.lineNumber);
        EXPECT_EQ(lineNumber + 5, context.back().line.lineNumber);
        EXPECT_EQ(5u, selectedIndex(context));
        EXPECT_EQ((std::vector<std::uint64_t>{lineNumber - 5, lineNumber - 4, lineNumber - 3, lineNumber - 2,
                                              lineNumber - 1, lineNumber, lineNumber + 1, lineNumber + 2,
                                              lineNumber + 3, lineNumber + 4, lineNumber + 5}),
                  lineNumbers(context));
    }
    const std::vector<ContextLine> nearStart = builder.build(document.lineAtPhysical(3), ContextMode::AllThreads);
    EXPECT_EQ((std::vector<std::uint64_t>{1, 2, 3, 4, 5, 6, 7, 8}), lineNumbers(nearStart));
    EXPECT_EQ(2u, selectedIndex(nearStart));
    const std::vector<ContextLine> nearEnd = builder.build(document.lineAtPhysical(28), ContextMode::AllThreads);
    EXPECT_EQ((std::vector<std::uint64_t>{23, 24, 25, 26, 27, 28, 29, 30}), lineNumbers(nearEnd));
    EXPECT_EQ(5u, selectedIndex(nearEnd));
    EXPECT_FALSE(index.built());
}
