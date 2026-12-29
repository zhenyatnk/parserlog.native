#include <cli/TerminalDecoder.hpp>

#include <gtest/gtest.h>

#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace parserlog::native::cli;

namespace {

const std::string kEsc = "\x1b";

// The frame text is UTF-16 on Windows and UTF-8 elsewhere; tests compare
// UTF-8 so that the expectations read the same on every platform.
std::string utf8(const VtFrameText &text)
{
#ifdef _WIN32
    if (text.empty())
        return std::string();
    const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), &result[0], length, nullptr, nullptr);
    return result;
#else
    return text;
#endif
}

StyledLine line(const std::string &text, TextStyle style)
{
    StyledLine result;
    StyledSegment segment;
    segment.text = text;
    segment.style = style;
    result.push_back(segment);
    return result;
}

ScreenFrame twoRowFrame()
{
    ScreenFrame frame;
    frame.width = 10;
    frame.height = 2;
    frame.lines.push_back(line("hello", TextStyle::Normal));
    StyledLine second;
    StyledSegment before;
    before.text = "abc ";
    before.style = TextStyle::Normal;
    StyledSegment hit;
    hit.text = "ERROR";
    hit.style = TextStyle::Highlight;
    StyledSegment after;
    after.text = " def";
    after.style = TextStyle::Normal;
    second.push_back(before);
    second.push_back(hit);
    second.push_back(after);
    frame.lines.push_back(second);
    return frame;
}

std::string expectedRow(int row, const std::string &body)
{
    return kEsc + "[" + std::to_string(row) + ";1H" + kEsc + "[2K" + body + kEsc + "[0m";
}

const char *styleCode(TextStyle style)
{
    switch (style)
    {
    case TextStyle::Normal: return "\x1b[0m";
    case TextStyle::Highlight: return "\x1b[0;1;33m";
    case TextStyle::Selected: return "\x1b[0;7m";
    case TextStyle::SelectedHighlight: return "\x1b[0;1;33;7m";
    case TextStyle::Header: return "\x1b[0;1;36m";
    case TextStyle::Error: return "\x1b[0;1;31m";
    case TextStyle::Status: return "\x1b[0;32m";
    case TextStyle::Mark: return "\x1b[0;1;35m";
    }
    return "\x1b[0m";
}

} // namespace

TEST(VtFrameTest, EachRowIsPositionedClearedAndReset)
{
    const std::string text = utf8(composeVtFrame(twoRowFrame()));
    // Row 1: position, clear, Normal SGR, text, reset. Row 2: three segments in order.
    EXPECT_EQ(expectedRow(1, kEsc + "[0mhello") +
              expectedRow(2, kEsc + "[0mabc " + kEsc + "[0;1;33mERROR" + kEsc + "[0m def"),
              text);
}

TEST(VtFrameTest, SegmentTextKeepsOrderAndStyleCodesPrecedeText)
{
    const std::string text = utf8(composeVtFrame(twoRowFrame()));
    const std::size_t abc = text.find("abc ");
    const std::size_t error = text.find("ERROR");
    const std::size_t def = text.find(" def");
    ASSERT_NE(std::string::npos, abc);
    ASSERT_NE(std::string::npos, error);
    ASSERT_NE(std::string::npos, def);
    EXPECT_LT(abc, error);
    EXPECT_LT(error, def);
    // The highlight SGR immediately precedes the highlighted text.
    EXPECT_EQ(0u, text.compare(error - 9, 9, "\x1b[0;1;33m"));
    EXPECT_EQ(0u, text.compare(abc - 4, 4, "\x1b[0m"));
}

TEST(VtFrameTest, EveryRowEndsWithReset)
{
    const std::string text = utf8(composeVtFrame(twoRowFrame()));
    const std::string reset = kEsc + "[0m";
    EXPECT_TRUE(text.size() >= reset.size());
    // The frame as a whole ends with a reset...
    EXPECT_EQ(0u, text.compare(text.size() - reset.size(), reset.size(), reset));
    // ...and the first row ends with a reset right before the second row starts.
    const std::size_t secondRow = text.find(kEsc + "[2;1H");
    ASSERT_NE(std::string::npos, secondRow);
    EXPECT_EQ(0u, text.compare(secondRow - reset.size(), reset.size(), reset));
}

TEST(VtFrameTest, EveryStyleHasItsSgrCode)
{
    const TextStyle styles[] = {TextStyle::Normal, TextStyle::Highlight, TextStyle::Selected, TextStyle::SelectedHighlight,
                                TextStyle::Header, TextStyle::Error, TextStyle::Status, TextStyle::Mark};
    for (TextStyle style : styles)
    {
        ScreenFrame frame;
        frame.width = 5;
        frame.height = 1;
        frame.lines.push_back(line("x", style));
        const std::string text = utf8(composeVtFrame(frame));
        EXPECT_EQ(expectedRow(1, std::string(styleCode(style)) + "x"), text) << "style: " << static_cast<int>(style);
    }
}

TEST(VtFrameTest, MissingRowsAreStillCleared)
{
    ScreenFrame frame;
    frame.width = 5;
    frame.height = 3;
    frame.lines.push_back(line("top", TextStyle::Header));
    const std::string text = utf8(composeVtFrame(frame));
    EXPECT_EQ(expectedRow(1, kEsc + "[0;1;36mtop") + expectedRow(2, "") + expectedRow(3, ""), text);
}

TEST(VtFrameTest, EmptyFrameProducesOnlyControlSequences)
{
    ScreenFrame frame;
    frame.height = 2;
    const std::string text = utf8(composeVtFrame(frame));
    EXPECT_EQ(expectedRow(1, "") + expectedRow(2, ""), text);
}

TEST(VtFrameTest, NonAsciiTextSurvivesTheRoundTrip)
{
    ScreenFrame frame;
    frame.width = 40;
    frame.height = 1;
    frame.lines.push_back(line("Найдено: 5", TextStyle::Status));
    const std::string text = utf8(composeVtFrame(frame));
    EXPECT_NE(std::string::npos, text.find("Найдено: 5")) << text;
    EXPECT_EQ(0u, text.compare(text.find("Найдено: 5") - 7, 7, "\x1b[0;32m"));
}
