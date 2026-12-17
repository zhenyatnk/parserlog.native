#include <cli/FileView.hpp>
#include <cli/FormatConfig.hpp>
#include <cli/LineMap.hpp>
#include <cli/LogDocument.hpp>
#include <cli/LogFormatParser.hpp>
#include <cli/ThreadIndex.hpp>

#include <gtest/gtest.h>

#include <cstdio>
#include <string>
#include <vector>

#include "TestUtil.hpp"

using namespace parserlog::native::cli;
using parserlog::native::cli::test::TempDir;
using parserlog::native::cli::test::TempFile;

namespace {

std::string viewText(const FileView &view, const LineView &line)
{
    return view.readString(line.offset, static_cast<std::size_t>(line.length));
}

std::vector<std::string> lineTexts(const FileView &view, const LineMap &map)
{
    std::vector<std::string> texts;
    for (std::uint64_t i = 1; i <= map.lineCount(); ++i)
        texts.push_back(viewText(view, map.lineAt(i)));
    return texts;
}

} // namespace

TEST(FileViewTest, OpensMappedAndFallbackAndReadsRanges)
{
    const TempFile file("first line\nsecond line\n", "fileview");
    for (int fallback = 0; fallback < 2; ++fallback)
    {
        FileView view;
        std::string error;
        ASSERT_TRUE(view.open(file.path(), fallback != 0, &error)) << error;
        EXPECT_TRUE(view.isOpen());
        EXPECT_EQ(fallback != 0, !view.isMapped());
        EXPECT_EQ(23u, view.size());
        if (fallback == 0)
            EXPECT_NE(nullptr, view.mappedData());
        else
            EXPECT_EQ(nullptr, view.mappedData());
        char buffer[6] = {};
        ASSERT_TRUE(view.readAt(3, buffer, 5));
        EXPECT_EQ("st li", std::string(buffer, 5));
        EXPECT_EQ("n", std::string(1, view.readByte(8)));
        EXPECT_EQ("second", view.readString(11, 6));
        EXPECT_FALSE(view.readAt(20, buffer, 5));
        EXPECT_EQ("", view.readString(0, 0));
        view.close();
        EXPECT_FALSE(view.isOpen());
        EXPECT_EQ(0u, view.size());
    }
}

TEST(FileViewTest, EmptyFile)
{
    const TempFile file("", "empty");
    for (int fallback = 0; fallback < 2; ++fallback)
    {
        FileView view;
        ASSERT_TRUE(view.open(file.path(), fallback != 0));
        EXPECT_EQ(0u, view.size());
        EXPECT_FALSE(view.readAt(0, nullptr, 1));
        EXPECT_EQ("", view.readString(0, 0));
        char c = 0;
        EXPECT_FALSE(view.readAt(0, &c, 1));
        EXPECT_EQ(0, view.readByte(0));
    }
}

TEST(FileViewTest, ReportsOpenErrors)
{
    FileView view;
    std::string error;
    EXPECT_FALSE(view.open("", false, &error));
    EXPECT_FALSE(error.empty());
    error.clear();
    EXPECT_FALSE(view.open("definitely_not_an_existing_file_12345.log", false, &error));
    EXPECT_NE(error.find("definitely_not_an_existing_file_12345.log"), std::string::npos);
    error.clear();
    EXPECT_FALSE(view.open("definitely_not_an_existing_file_12345.log", true, &error));
    EXPECT_FALSE(view.isOpen());
}

TEST(LineMapTest, IndexesLinesWithCrLfAndTrailingNewline)
{
    const TempFile file("one\r\ntwo\n\nfour", "linemap");
    for (int fallback = 0; fallback < 2; ++fallback)
    {
        FileView view;
        ASSERT_TRUE(view.open(file.path(), fallback != 0));
        LineMap map;
        map.build(view, nullptr, 2);
        EXPECT_EQ(4u, map.lineCount());
        EXPECT_EQ(4u, map.includedCount());
        EXPECT_FALSE(map.isFiltered());
        const std::vector<std::string> expected = {"one", "two", "", "four"};
        std::vector<std::string> actual;
        for (std::uint64_t i = 1; i <= 4; ++i)
        {
            const LineView line = map.lineAt(i);
            EXPECT_EQ(i, line.lineNumber);
            actual.push_back(viewText(view, line));
        }
        EXPECT_EQ(expected, actual);
        EXPECT_THROW(map.lineAt(0), std::out_of_range);
        EXPECT_THROW(map.lineAt(5), std::out_of_range);
        EXPECT_EQ(1u, map.lineNumberAt(0));
        EXPECT_EQ(1u, map.lineNumberAt(3));
        EXPECT_EQ(2u, map.lineNumberAt(5));
        EXPECT_EQ(4u, map.lineNumberAt(10));
        EXPECT_EQ(10u, map.lineViewAtOffset(10).offset);
        EXPECT_EQ("four", viewText(view, map.lineViewAtOffset(10)));
        EXPECT_EQ(2u, map.lineViewAtOffset(6).lineNumber);
        EXPECT_EQ(0u, map.lineViewAtOffset(100).lineNumber);
        EXPECT_TRUE(map.checkpointCount() >= 2u);
    }
}

TEST(LineMapTest, TrailingNewlineDoesNotAddEmptyLine)
{
    const TempFile file("a\nb\n", "trailing");
    FileView view;
    ASSERT_TRUE(view.open(file.path()));
    LineMap map;
    map.build(view);
    EXPECT_EQ(2u, map.lineCount());
    EXPECT_EQ("a", viewText(view, map.lineAt(1)));
    EXPECT_EQ("b", viewText(view, map.lineAt(2)));

    const TempFile singleNewline("\n", "newline");
    FileView view2;
    ASSERT_TRUE(view2.open(singleNewline.path()));
    LineMap map2;
    map2.build(view2);
    EXPECT_EQ(1u, map2.lineCount());
    EXPECT_EQ("", viewText(view2, map2.lineAt(1)));
}

TEST(LineMapTest, EmptyFileHasNoLines)
{
    const TempFile file("", "linemap_empty");
    FileView view;
    ASSERT_TRUE(view.open(file.path()));
    LineMap map;
    map.build(view);
    EXPECT_EQ(0u, map.lineCount());
    EXPECT_EQ(0u, map.includedCount());
    EXPECT_EQ(0u, map.lineNumberAt(0));
    EXPECT_THROW(map.lineAt(1), std::out_of_range);
}

TEST(LineMapTest, ResolvesCheckpointBoundaries)
{
    std::string content;
    for (int i = 1; i <= 100; ++i)
        content += "line " + std::to_string(i) + "\n";
    const TempFile file(content, "checkpoints");
    FileView view;
    ASSERT_TRUE(view.open(file.path()));
    LineMap map;
    map.build(view, nullptr, 7);
    EXPECT_EQ(100u, map.lineCount());
    // Checkpoint at line 1 plus checkpoints at 8, 15, ... (every 7 lines)
    for (std::uint64_t i = 1; i <= 100; ++i)
    {
        const LineView line = map.lineAt(i);
        EXPECT_EQ("line " + std::to_string(i), viewText(view, line));
        EXPECT_EQ(i, map.lineNumberAt(line.offset));
        EXPECT_EQ(i, map.lineViewAtOffset(line.offset).lineNumber);
        const LineView atOffset = map.lineViewAtOffset(line.offset);
        EXPECT_EQ(line.offset, atOffset.offset);
        EXPECT_EQ(line.length, atOffset.length);
    }
}

TEST(LineMapTest, FilteredModeKeepsOnlyFormattedLinesWithPhysicalNumbers)
{
    const std::string content =
        "metadata: value\n"
        "12:00:00\t0x1\tINFO\tcmp\tfirst\n"
        "continuation line\n"
        "\n"
        "12:00:01\t0x2\tWARN\t\tsecond\n"
        "end marker";
    const TempFile file(content, "filtered");
    const LogFormatParser parser(FormatConfig::defaultConfig());
    for (int fallback = 0; fallback < 2; ++fallback)
    {
        FileView view;
        ASSERT_TRUE(view.open(file.path(), fallback != 0));
        LineMap map;
        map.build(view, &parser, 2);
        EXPECT_TRUE(map.isFiltered());
        EXPECT_EQ(6u, map.lineCount());
        EXPECT_EQ(2u, map.includedCount());
        EXPECT_GT(map.includedMemoryBytes(), 0u);
        const LineView first = map.includedLineAt(1);
        const LineView second = map.includedLineAt(2);
        EXPECT_EQ(2u, first.lineNumber);
        EXPECT_EQ(5u, second.lineNumber);
        EXPECT_EQ("12:00:00\t0x1\tINFO\tcmp\tfirst", viewText(view, first));
        EXPECT_EQ("12:00:01\t0x2\tWARN\t\tsecond", viewText(view, second));
        EXPECT_EQ(0, map.includedIndexOf(first));
        EXPECT_EQ(1, map.includedIndexOf(second));
        EXPECT_EQ(-1, map.includedIndexOf(LineView{0, 0, 1}));
        EXPECT_THROW(map.includedLineAt(0), std::out_of_range);
        EXPECT_THROW(map.includedLineAt(3), std::out_of_range);
    }
}

TEST(LogDocumentTest, ParsesLinesLazilyAndBoundsCache)
{
    const int lineCount = 300;
    std::string content;
    for (int i = 1; i <= lineCount; ++i)
    {
        char time[16];
        std::snprintf(time, sizeof(time), "12:%02d:%02d", (i / 60) % 60, i % 60);
        content += std::string(time) + "\t0x1\tINFO\tcmp\tmessage " + std::to_string(i) + "\n";
    }
    const TempFile file(content, "document");
    LogDocument document;
    std::string error;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false, &error)) << error;
    EXPECT_TRUE(document.isOpen());
    EXPECT_EQ(static_cast<std::uint64_t>(lineCount), document.includedCount());
    EXPECT_EQ(static_cast<std::uint64_t>(lineCount), document.physicalLineCount());
    EXPECT_EQ(0u, document.parseCount());
    EXPECT_EQ(0u, document.cacheSize());

    const LineView line = document.includedLineAt(3);
    const ParsedLine parsed = document.parseLine(line);
    ASSERT_TRUE(parsed.formatted);
    EXPECT_EQ(1u, document.parseCount());
    EXPECT_EQ(1u, document.cacheSize());
    const ParsedLine cached = document.parseLine(line);
    EXPECT_TRUE(cached.formatted);
    EXPECT_EQ(1u, document.parseCount());
    EXPECT_EQ(1u, document.cacheSize());
    EXPECT_EQ("12:00:03", std::string(cached.timeText.data(), cached.timeText.size()));
    EXPECT_EQ("message 3", std::string(cached.message.data(), cached.message.size()));
    EXPECT_EQ(line.offset, document.lineViewAtOffset(line.offset).offset);
    EXPECT_EQ(3u, document.lineAtPhysical(3).lineNumber);
    EXPECT_EQ(2u, document.includedIndexForLine(document.includedLineAt(3)));

    for (std::uint64_t i = 1; i <= document.includedCount(); ++i)
        (void)document.parseLine(document.includedLineAt(i));
    EXPECT_EQ(document.cacheCapacity(), document.cacheSize());
    EXPECT_GT(document.parseCount(), 20u);

    document.clearCache();
    EXPECT_EQ(0u, document.cacheSize());
    const std::size_t parsesBefore = document.parseCount();
    (void)document.parseLine(line);
    EXPECT_EQ(parsesBefore + 1, document.parseCount());
    EXPECT_EQ(1u, document.cacheSize());
    document.close();
    EXPECT_FALSE(document.isOpen());
    EXPECT_EQ(0u, document.parseCount());
}

TEST(LogDocumentTest, FallbackReadingMatchesMapped)
{
    const TempFile file("12:00:00\t0x2a\tWARN\tcomp\tmsg\twith\ttabs\nnot formatted\n", "fallbackdoc");
    LogDocument mapped;
    LogDocument fallback;
    ASSERT_TRUE(mapped.open(file.path(), FormatConfig::defaultConfig(), false));
    ASSERT_TRUE(fallback.open(file.path(), FormatConfig::defaultConfig(), true));
    EXPECT_TRUE(mapped.fileView().isMapped());
    EXPECT_FALSE(fallback.fileView().isMapped());
    EXPECT_EQ(mapped.includedCount(), fallback.includedCount());
    for (std::uint64_t i = 1; i <= mapped.includedCount(); ++i)
    {
        const LineView a = mapped.includedLineAt(i);
        const LineView b = fallback.includedLineAt(i);
        EXPECT_EQ(mapped.rawText(a), fallback.rawText(b));
        const ParsedLine pa = mapped.parseLine(a);
        const ParsedLine pb = fallback.parseLine(b);
        ASSERT_EQ(pa.formatted, pb.formatted);
        EXPECT_EQ(pa.formatted ? 42u : 0u, pb.threadId);
        EXPECT_EQ(std::string(pa.type.data(), pa.type.size()), std::string(pb.type.data(), pb.type.size()));
        EXPECT_EQ(std::string(pa.component.data(), pa.component.size()),
                  std::string(pb.component.data(), pb.component.size()));
        EXPECT_EQ(std::string(pa.message.data(), pa.message.size()), std::string(pb.message.data(), pb.message.size()));
    }
}

TEST(LogDocumentTest, FilteredConfigurationExcludesNonFormatLines)
{
    const TempFile file("header\n12:00:00\t0x1\tINFO\tcmp\tfirst\ncontinuation\n12:00:01\t0x2\tWARN\t\tsecond\n", "filtereddoc");
    FormatConfig config = FormatConfig::defaultConfig();
    config.includeNonFormatLines = false;
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), config, false));
    EXPECT_TRUE(document.lineMap().isFiltered());
    EXPECT_EQ(4u, document.physicalLineCount());
    EXPECT_EQ(2u, document.includedCount());
    EXPECT_EQ(2u, document.includedLineAt(1).lineNumber);
    EXPECT_EQ(4u, document.includedLineAt(2).lineNumber);
    EXPECT_EQ(-1, document.includedIndexForLine(document.lineViewAtOffset(0)));
    EXPECT_FALSE(document.parseLine(document.lineViewAtOffset(0)).formatted);
}

TEST(LogDocumentTest, OpenErrorIncludesPath)
{
    LogDocument document;
    std::string error;
    EXPECT_FALSE(document.open("missing_log_file_98765.log", FormatConfig::defaultConfig(), false, &error));
    EXPECT_NE(error.find("missing_log_file_98765.log"), std::string::npos);
    EXPECT_FALSE(document.isOpen());
}

TEST(ThreadIndexTest, LazyBuildMapsThreadsAndIgnoresNonFormatLines)
{
    const std::string content =
        "metadata\n"
        "12:00:00\t0x0\tINFO\tcmp\tzero\n"
        "12:00:01\t0x1\tINFO\tcmp\tone\n"
        "12:00:02\t0x0\tINFO\tcmp\tzero again\n"
        "12:00:03\t0x2\tWARN\t\tother\n"
        "continuation\n"
        "12:00:04\t0x1\tINFO\tcmp\tone again\n";
    const TempFile file(content, "threadindex");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    ThreadIndex index(document);
    EXPECT_FALSE(index.built());
    EXPECT_EQ(nullptr, index.offsetsFor(0));
    index.ensureBuilt();
    EXPECT_TRUE(index.built());
    EXPECT_EQ(3u, index.threadCount());
    EXPECT_EQ(5u, index.totalOffsets());
    const std::vector<std::uint64_t> *zero = index.offsetsFor(0);
    ASSERT_NE(nullptr, zero);
    ASSERT_EQ(2u, zero->size());
    EXPECT_EQ(2u, document.lineMap().lineNumberAt((*zero)[0]));
    EXPECT_EQ(4u, document.lineMap().lineNumberAt((*zero)[1]));
    const std::vector<std::uint64_t> *one = index.offsetsFor(1);
    ASSERT_NE(nullptr, one);
    ASSERT_EQ(2u, one->size());
    EXPECT_EQ(3u, document.lineMap().lineNumberAt((*one)[0]));
    EXPECT_EQ(7u, document.lineMap().lineNumberAt((*one)[1]));
    const std::vector<std::uint64_t> *two = index.offsetsFor(2);
    ASSERT_NE(nullptr, two);
    EXPECT_EQ(1u, two->size());
    EXPECT_EQ(nullptr, index.offsetsFor(99));
    const std::size_t count = index.totalOffsets();
    index.ensureBuilt();
    EXPECT_EQ(count, index.totalOffsets());
}

TEST(ThreadIndexTest, WorksOnFallbackReader)
{
    const TempFile file("12:00:00\t0x5\tINFO\tcmp\tmsg\n12:00:01\t0x6\tINFO\tcmp\tmsg\n", "threadfallback");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), true));
    ThreadIndex index(document);
    index.ensureBuilt();
    EXPECT_EQ(2u, index.threadCount());
    ASSERT_NE(nullptr, index.offsetsFor(5));
    ASSERT_NE(nullptr, index.offsetsFor(6));
    EXPECT_NE(nullptr, index.offsetsFor(6));
    EXPECT_EQ(nullptr, index.offsetsFor(0));
}

TEST(ThreadIndexTest, HandlesCrLfAndNoTrailingNewline)
{
    const std::string content =
        "12:00:00\t0x1\tINFO\tcmp\tone\r\n"
        "12:00:01\t0x2\tINFO\tcmp\ttwo\r\n"
        "12:00:02\t0x1\tINFO\tcmp\tthree";
    const TempFile file(content, "threadcrlf");
    LogDocument document;
    ASSERT_TRUE(document.open(file.path(), FormatConfig::defaultConfig(), false));
    ThreadIndex index(document);
    index.ensureBuilt();
    EXPECT_EQ(3u, index.totalOffsets());
    const std::vector<std::uint64_t> *one = index.offsetsFor(1);
    ASSERT_NE(nullptr, one);
    ASSERT_EQ(2u, one->size());
    EXPECT_EQ("12:00:00\t0x1\tINFO\tcmp\tone", document.rawText(document.lineViewAtOffset((*one)[0])));
    EXPECT_EQ("12:00:02\t0x1\tINFO\tcmp\tthree", document.rawText(document.lineViewAtOffset((*one)[1])));
    EXPECT_EQ(1u, document.lineMap().lineNumberAt((*one)[0]));
    EXPECT_EQ(3u, document.lineMap().lineNumberAt((*one)[1]));
}
