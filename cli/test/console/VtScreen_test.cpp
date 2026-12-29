#include "VtScreen.hpp"

#include <cli/TerminalDecoder.hpp>

#include "../functional/ProcessRunner.hpp"

#include <gtest/gtest.h>

#include <string>

using namespace parserlog::native::cli;
using namespace parserlog::native::cli::test;

namespace {

const std::string kEsc = "\x1b";

std::string utf8(const VtFrameText &text)
{
    return wideToUtf8(text);
}

ScreenFrame twoRowFrame()
{
    ScreenFrame frame;
    frame.width = 20;
    frame.height = 3;
    frame.lines.push_back(StyledLine{StyledSegment{"hello", TextStyle::Normal}});
    StyledLine second;
    second.push_back(StyledSegment{"abc ", TextStyle::Normal});
    second.push_back(StyledSegment{"ERROR", TextStyle::Highlight});
    second.push_back(StyledSegment{" def", TextStyle::Normal});
    frame.lines.push_back(second);
    return frame;
}

} // namespace

TEST(VtScreenTest, ParsesComposeVtFrameIntoGridWithTextAndStyles)
{
    // The same string PlatformTerminal::draw writes on Windows.
    VtScreen screen(20, 3);
    screen.feed(utf8(composeVtFrame(twoRowFrame())));
    EXPECT_EQ(20, screen.width());
    EXPECT_EQ(3, screen.height());
    EXPECT_EQ("hello", screen.rowText(0));
    EXPECT_EQ("abc ERROR def", screen.rowText(1));
    EXPECT_EQ("", screen.rowText(2));
    EXPECT_EQ(".....", screen.rowStyleMap(0).substr(0, 5));
    EXPECT_EQ("....HHHHH....", screen.rowStyleMap(1).substr(0, 13));
    EXPECT_EQ("HHHHH", screen.styleUnder(1, "ERROR"));
    EXPECT_EQ("....", screen.styleUnder(1, "abc "));
    EXPECT_TRUE(screen.contains("ERROR"));
    EXPECT_FALSE(screen.contains("ERRORX"));
    // Only the first row is positioned at 1;1 (a frame start); the other rows at r;1.
    EXPECT_EQ(1, screen.homeCount());
}

TEST(VtScreenTest, EveryStyleOfTheCliIsRecognized)
{
    const TextStyle styles[] = {TextStyle::Normal, TextStyle::Highlight, TextStyle::Selected, TextStyle::SelectedHighlight,
                                TextStyle::Header, TextStyle::Error, TextStyle::Status, TextStyle::Mark};
    const char expected[] = {'.', 'H', 'S', 'X', '#', 'E', 's', 'M'};
    for (std::size_t i = 0; i < 8; ++i)
    {
        VtScreen screen(10, 1);
        screen.feed(kEsc + "[0m");
        ScreenFrame frame;
        frame.width = 10;
        frame.height = 1;
        frame.lines.push_back(StyledLine{StyledSegment{"x", styles[i]}});
        screen.feed(utf8(composeVtFrame(frame)));
        EXPECT_EQ(expected[i], screen.rowStyleMap(0)[0]) << "style index " << i;
    }
}

TEST(VtScreenTest, ParsesConptyStyleOutput)
{
    // Sequences as emitted by conhost for the CLI (see the ConPTY spike):
    // positioning, EL, reverse/bold/colour SGRs, private modes, OSC title.
    VtScreen screen(40, 4);
    screen.feed(kEsc + "[?9001h" + kEsc + "[?1004h" + kEsc + "[?25l" + kEsc + "[2J" + kEsc + "[m" + kEsc + "[H");
    screen.feed(kEsc + "]0;C:\\dir\\parserlog.native_cli.exe\x07");
    screen.feed(kEsc + "[?25h" + kEsc + "[?1049h" + kEsc + "[K\r\n" + kEsc + "[K\r\n");
    screen.feed("  10 12:00:10 0x2 WARN " + kEsc + "[33m" + kEsc + "[1mERROR" + kEsc + "[m hit 10" + kEsc + "[K\r\n");
    screen.feed(kEsc + "[7m  20 12:00:20 " + kEsc + "[33m" + kEsc + "[1mERROR" + kEsc + "[m" + kEsc + "[7m hit 20" + kEsc + "[27m" + kEsc + "[K");
    EXPECT_EQ("", screen.rowText(0));
    EXPECT_EQ("", screen.rowText(1));
    EXPECT_EQ("  10 12:00:10 0x2 WARN ERROR hit 10", screen.rowText(2));
    EXPECT_EQ("HHHHH", screen.styleUnder(2, "ERROR"));
    EXPECT_EQ("  20 12:00:20 ERROR hit 20", screen.rowText(3));
    // ERROR keeps reverse + yellow + bold; the reset SGR then restores reverse for the rest.
    EXPECT_EQ("XXXXXSSSSSS", screen.styleUnder(3, "ERROR hit 2"));
    EXPECT_EQ("SSSS", screen.styleUnder(3, "  20"));
    EXPECT_TRUE(screen.sawAltScreenEnter());
    EXPECT_FALSE(screen.sawAltScreenLeave());
    EXPECT_TRUE(screen.cursorVisible());
}

TEST(VtScreenTest, CursorForwardAndAbsolutePositioningFillBlanksWithSkips)
{
    VtScreen screen(20, 3);
    screen.feed("abc" + kEsc + "[5C" + "xyz");
    EXPECT_EQ("abc     xyz", screen.rowText(0));
    screen.feed(kEsc + "[3;10H");
    screen.feed("end");
    EXPECT_EQ("         end", screen.rowText(2));
    screen.feed(kEsc + "[2;1H" + kEsc + "[3Gmiddle");
    EXPECT_EQ("  middle", screen.rowText(1));
    EXPECT_EQ(0, screen.homeCount()) << "only CUP to 1;1 counts as a frame start";
}

TEST(VtScreenTest, EraseLineModesAndEraseDisplay)
{
    VtScreen screen(10, 3);
    screen.feed(std::string("abcdefghij\r\nklmnopqrst\r\nuvwxyz"));
    screen.feed(kEsc + "[1;5H" + kEsc + "[K");
    EXPECT_EQ("abcd", screen.rowText(0));
    screen.feed(kEsc + "[2;5H" + kEsc + "[1K");
    EXPECT_EQ("     pqrst", screen.rowText(1));
    screen.feed(kEsc + "[2;5H" + kEsc + "[2K");
    EXPECT_EQ("", screen.rowText(1));
    screen.feed(kEsc + "[3;3H" + kEsc + "[J");
    EXPECT_EQ("uv", screen.rowText(2));
    screen.feed(kEsc + "[2J");
    EXPECT_EQ("", screen.text());
}

TEST(VtScreenTest, UnknownSequencesAreSkippedWithoutLeakingIntoText)
{
    VtScreen screen(20, 2);
    screen.feed(kEsc + "[?1003;1006h" + kEsc + "[>1u" + kEsc + "[=1;2u" + kEsc + "P+q544e" + kEsc + "\\ok");
    EXPECT_EQ("ok", screen.rowText(0));
    screen.feed(kEsc + "[12;34z" + "!" + kEsc + "Z" + "?");
    EXPECT_EQ("ok!?", screen.rowText(0));
}

TEST(VtScreenTest, FullWidthRowsWrapOnTheNextPrintableCharacterOnly)
{
    // ConPTY writes 140-column table rows back to back: the wrap must wait
    // for the next printable character and survive an SGR in between.
    VtScreen screen(10, 3);
    screen.feed("0123456789" + kEsc + "[7m" + "  x");
    EXPECT_EQ("0123456789", screen.rowText(0));
    EXPECT_EQ("  x", screen.rowText(1));
    EXPECT_EQ("SSS", screen.styleUnder(1, "  x"));
    // An explicit line break right after a full row does not skip a line.
    screen.feed("\r\nz");
    EXPECT_EQ("z", screen.rowText(2));
    // Cursor positioning after a full row also drops the pending wrap.
    VtScreen other(10, 3);
    other.feed("0123456789" + kEsc + "[1;5H" + "!");
    EXPECT_EQ("0123!56789", other.rowText(0));
}

TEST(VtScreenTest, Utf8TextOccupiesOneCellPerCodePoint)
{
    VtScreen screen(20, 1);
    screen.feed("\xd0\x9d\xd0\xb0\xd0\xb9\xd0\xb4\xd0\xb5\xd0\xbd\xd0\xbe: 4");
    EXPECT_EQ("Найдено: 4", screen.rowText(0));
    // Ten code points (not sixteen UTF-8 bytes) were consumed: column 11 follows directly.
    screen.feed("!");
    EXPECT_EQ("Найдено: 4!", screen.rowText(0));
    EXPECT_EQ(20u, screen.rowStyleMap(0).size());
}

TEST(VtScreenTest, ResizeKeepsContentAndClampsCursor)
{
    VtScreen screen(10, 4);
    screen.feed("top\r\n\r\n\r\nbottom");
    screen.resize(10, 2);
    EXPECT_EQ(2, screen.height());
    EXPECT_EQ("top", screen.rowText(0));
    EXPECT_EQ("", screen.rowText(1));
    // The cursor is clamped to the last row and column.
    screen.feed(kEsc + "[4;12H" + "x");
    EXPECT_EQ("         x", screen.rowText(1));
}

TEST(VtScreenTest, WindowResizeSequenceIsApplied)
{
    VtScreen screen(80, 24);
    screen.feed(kEsc + "[8;26;140t");
    EXPECT_EQ(140, screen.width());
    EXPECT_EQ(26, screen.height());
}

TEST(VtScreenTest, RawLogKeepsRestoreSequences)
{
    VtScreen screen(10, 2);
    screen.feed(kEsc + "[?1049h" + "work" + kEsc + "[?25h" + kEsc + "[?1049l");
    EXPECT_NE(std::string::npos, screen.raw().find(kEsc + "[?1049l"));
    EXPECT_TRUE(screen.sawAltScreenEnter());
    EXPECT_TRUE(screen.sawAltScreenLeave());
    EXPECT_TRUE(screen.cursorVisible());
}
