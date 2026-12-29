#include <cli/TerminalDecoder.hpp>

#include <gtest/gtest.h>

#include <string>

#ifdef _WIN32

using namespace parserlog::native::cli;

namespace {

KEY_EVENT_RECORD keyRecord(WORD virtualKeyCode, wchar_t unicodeChar)
{
    KEY_EVENT_RECORD record = {};
    record.bKeyDown = TRUE;
    record.wRepeatCount = 1;
    record.wVirtualKeyCode = virtualKeyCode;
    record.wVirtualScanCode = 0;
    record.uChar.UnicodeChar = unicodeChar;
    record.dwControlKeyState = 0;
    return record;
}

KeyEvent decode(WORD virtualKeyCode, wchar_t unicodeChar, bool ctrl = false, bool shift = false)
{
    return decodeWin32KeyRecord(keyRecord(virtualKeyCode, unicodeChar), ctrl, shift);
}

} // namespace

TEST(Win32KeyDecoderTest, SlashIsRecognizedByVirtualCodeInAnyLayout)
{
    // Russian layout: the physical '/' key (VK_OEM_2) produces '.'.
    const KeyEvent plain = decode(VK_OEM_2, L'.');
    EXPECT_EQ(Key::Slash, plain.key);
    EXPECT_EQ(".", plain.text);

    const KeyEvent shifted = decode(VK_OEM_2, L'.', false, true);
    EXPECT_EQ(Key::ShiftSlash, shifted.key);
    EXPECT_EQ(".", shifted.text);

    // US layout keeps its own characters.
    EXPECT_EQ("/", decode(VK_OEM_2, L'/').text);
    EXPECT_EQ("?", decode(VK_OEM_2, L'?', false, true).text);
    EXPECT_EQ(Key::ShiftSlash, decode(VK_OEM_2, L'?', false, true).key);
}

TEST(Win32KeyDecoderTest, SlashWithoutCharacterFallsBackToAscii)
{
    const KeyEvent plain = decode(VK_OEM_2, 0);
    EXPECT_EQ(Key::Slash, plain.key);
    EXPECT_EQ("/", plain.text);
    const KeyEvent shifted = decode(VK_OEM_2, 0, false, true);
    EXPECT_EQ(Key::ShiftSlash, shifted.key);
    EXPECT_EQ("?", shifted.text);
}

TEST(Win32KeyDecoderTest, SlashWithCtrlIsIgnored)
{
    EXPECT_EQ(Key::Unknown, decode(VK_OEM_2, L'.', true).key);
    EXPECT_EQ(Key::Unknown, decode(VK_OEM_2, 0, true, true).key);
}

TEST(Win32KeyDecoderTest, ModifiedCombinationsByVirtualCode)
{
    EXPECT_EQ(Key::CtrlC, decode('C', 0, true).key);
    EXPECT_EQ(Key::CtrlShiftC, decode('C', 0, true, true).key);
    EXPECT_EQ(Key::CtrlM, decode('M', 0, true).key);
    EXPECT_EQ(Key::CtrlM, decode(VK_RETURN, 0, true).key);
    // Shift turns Ctrl+Enter back into a plain Enter, Ctrl+Shift+M is not a command.
    EXPECT_EQ(Key::Enter, decode(VK_RETURN, 0, true, true).key);
    EXPECT_EQ(Key::Unknown, decode('M', 0, true, true).key);
}

TEST(Win32KeyDecoderTest, ModifiedCombinationsByControlCharacter)
{
    // Some console hosts report Ctrl combos without a virtual code; the
    // control character (3 = Ctrl+C, 13 = Ctrl+M, 10 = Ctrl+J) is enough.
    EXPECT_EQ(Key::CtrlC, decode(0, 3, true).key);
    EXPECT_EQ(Key::CtrlShiftC, decode(0, 3, true, true).key);
    EXPECT_EQ(Key::CtrlM, decode(0, 13, true).key);
    EXPECT_EQ(Key::CtrlM, decode(0, 10, true).key);
    // Without Ctrl the control characters carry no key, except CR (13),
    // which is how Enter is reported.
    EXPECT_EQ(Key::Unknown, decode(0, 3).key);
    EXPECT_EQ(Key::Enter, decode(0, 13).key);
}

TEST(Win32KeyDecoderTest, ControlKeys)
{
    EXPECT_EQ(Key::Up, decode(VK_UP, 0).key);
    EXPECT_EQ(Key::Down, decode(VK_DOWN, 0).key);
    EXPECT_EQ(Key::Left, decode(VK_LEFT, 0).key);
    EXPECT_EQ(Key::Right, decode(VK_RIGHT, 0).key);
    EXPECT_EQ(Key::PageUp, decode(VK_PRIOR, 0).key);
    EXPECT_EQ(Key::PageDown, decode(VK_NEXT, 0).key);
    EXPECT_EQ(Key::Home, decode(VK_HOME, 0).key);
    EXPECT_EQ(Key::End, decode(VK_END, 0).key);
    EXPECT_EQ(Key::Esc, decode(VK_ESCAPE, 0).key);
    EXPECT_EQ(Key::Backspace, decode(VK_BACK, 0).key);
}

TEST(Win32KeyDecoderTest, EnterAndBackspaceByCharacter)
{
    EXPECT_EQ(Key::Enter, decode(0, L'\r').key);
    EXPECT_EQ(Key::Enter, decode(0, L'\n').key);
    EXPECT_EQ(Key::Backspace, decode(0, 0x7F).key);
    EXPECT_EQ(Key::Backspace, decode(0, 0x08).key);
}

TEST(Win32KeyDecoderTest, PlainCharacterBecomesUtf8Text)
{
    const KeyEvent latin = decode(0, L'a');
    EXPECT_EQ(Key::Char, latin.key);
    EXPECT_EQ("a", latin.text);

    // Cyrillic and other non-ASCII characters are encoded as UTF-8 (U+044F -> D1 8F).
    const KeyEvent cyrillic = decode(0, L'\u044F');
    EXPECT_EQ(Key::Char, cyrillic.key);
    EXPECT_EQ("\xD1\x8F", cyrillic.text);
}

TEST(Win32KeyDecoderTest, UnmodifiedLetterKeysFallThroughToCharacter)
{
    EXPECT_EQ(Key::Char, decode('C', L'c').key);
    EXPECT_EQ("c", decode('C', L'c').text);
    EXPECT_EQ("m", decode('M', L'm').text);
    EXPECT_EQ(Key::Enter, decode(VK_RETURN, L'\r').key);
}

TEST(Win32KeyDecoderTest, RecordsWithoutCharacterAreIgnored)
{
    // Modifier presses and other non-printable keys come with UnicodeChar == 0.
    EXPECT_EQ(Key::Unknown, decode(VK_SHIFT, 0).key);
    EXPECT_EQ(Key::Unknown, decode(VK_CONTROL, 0).key);
    EXPECT_EQ(Key::Unknown, decode(VK_MENU, 0).key);
    // Ctrl+X arrives as control character 0x18, which is not a command.
    EXPECT_EQ(Key::Unknown, decode(0, 0x18, true).key);
}

#endif
