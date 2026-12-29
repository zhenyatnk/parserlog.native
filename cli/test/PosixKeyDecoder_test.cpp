#include <cli/TerminalDecoder.hpp>

#include <gtest/gtest.h>

#include <string>
#include <vector>

using namespace parserlog::native::cli;

namespace {

class FakeByteSource : public ByteSource
{
public:
    explicit FakeByteSource(const std::string &bytes)
        : m_Bytes(bytes)
    {
    }

    // Bytes are served instantly; once the buffer is exhausted the source
    // reports a timeout, exactly like select() on a silent terminal.
    bool next(unsigned char &out, int timeoutMs) override
    {
        m_Timeouts.push_back(timeoutMs);
        if (m_Position >= m_Bytes.size())
            return false;
        out = static_cast<unsigned char>(m_Bytes[m_Position++]);
        return true;
    }

    std::size_t consumed() const { return m_Position; }
    const std::vector<int> &timeouts() const { return m_Timeouts; }

private:
    std::string m_Bytes;
    std::size_t m_Position = 0;
    std::vector<int> m_Timeouts;
};

KeyEvent decode(const std::string &bytes, bool *producedKey = nullptr)
{
    FakeByteSource source(bytes);
    KeyEvent event;
    EXPECT_FALSE(bytes.empty());
    // The first byte is read through the source, as PlatformTerminal does.
    unsigned char first = 0;
    EXPECT_TRUE(source.next(first, 0));
    const bool produced = decodePosixKey(source, first, event);
    if (producedKey)
        *producedKey = produced;
    // A complete sequence must be consumed entirely.
    EXPECT_EQ(bytes.size(), source.consumed()) << "input: " << bytes;
    return event;
}

const std::string kEsc("\x1b");

std::vector<int> dropFirst(const std::vector<int> &values)
{
    return std::vector<int>(values.begin() + 1, values.end());
}

} // namespace

TEST(PosixKeyDecoderTest, CursorKeysAndTildeSequences)
{
    EXPECT_EQ(Key::Up, decode(kEsc + "[A").key);
    EXPECT_EQ(Key::Down, decode(kEsc + "[B").key);
    EXPECT_EQ(Key::Right, decode(kEsc + "[C").key);
    EXPECT_EQ(Key::Left, decode(kEsc + "[D").key);
    EXPECT_EQ(Key::PageUp, decode(kEsc + "[5~").key);
    EXPECT_EQ(Key::PageDown, decode(kEsc + "[6~").key);
    EXPECT_EQ(Key::Home, decode(kEsc + "[1~").key);
    EXPECT_EQ(Key::End, decode(kEsc + "[4~").key);
    // Alternative encodings accepted by the decoder.
    EXPECT_EQ(Key::Home, decode(kEsc + "[7~").key);
    EXPECT_EQ(Key::End, decode(kEsc + "[8~").key);
    EXPECT_EQ(Key::Home, decode(kEsc + "[H").key);
    EXPECT_EQ(Key::End, decode(kEsc + "[F").key);
    EXPECT_EQ(Key::Up, decode(kEsc + "OA").key);
    EXPECT_EQ(Key::Down, decode(kEsc + "OB").key);
    // Modifier parameters on cursor keys are ignored: Shift+Up is still Up.
    EXPECT_EQ(Key::Up, decode(kEsc + "[1;2A").key);
}

TEST(PosixKeyDecoderTest, CursorKeysCarryNoText)
{
    const KeyEvent up = decode(kEsc + "[A");
    EXPECT_TRUE(up.text.empty());
    EXPECT_FALSE(up.ambiguousCr);
}

TEST(PosixKeyDecoderTest, ExtendedKeyboardProtocol)
{
    // modifyOtherKeys: ESC[27;<modifier>;<codepoint>~
    EXPECT_EQ(Key::CtrlC, decode(kEsc + "[27;5;99~").key);
    EXPECT_EQ(Key::CtrlShiftC, decode(kEsc + "[27;6;99~").key);
    // kitty keyboard protocol: ESC[<codepoint>;<modifier>u
    EXPECT_EQ(Key::CtrlC, decode(kEsc + "[99;5u").key);
    EXPECT_EQ(Key::CtrlC, decode(kEsc + "[67;5u").key);
    EXPECT_EQ(Key::CtrlShiftC, decode(kEsc + "[99;6u").key);
    EXPECT_EQ(Key::CtrlM, decode(kEsc + "[109;5u").key);
    EXPECT_EQ(Key::CtrlM, decode(kEsc + "[13;5u").key);
    EXPECT_EQ(Key::Enter, decode(kEsc + "[13u").key);
    EXPECT_EQ(Key::Esc, decode(kEsc + "[27u").key);
    EXPECT_EQ(Key::Backspace, decode(kEsc + "[127u").key);
    // Shift+/ in a layout that reports the physical key.
    EXPECT_EQ(Key::ShiftSlash, decode(kEsc + "[47;2u").key);
    EXPECT_EQ("?", decode(kEsc + "[47;2u").text);
    EXPECT_EQ(Key::Slash, decode(kEsc + "[47u").key);
    EXPECT_EQ("/", decode(kEsc + "[47u").text);
    EXPECT_EQ(Key::ShiftSlash, decode(kEsc + "[63u").key);
    EXPECT_EQ("?", decode(kEsc + "[63u").text);
    EXPECT_EQ(Key::Char, decode(kEsc + "[97u").key);
    EXPECT_EQ("a", decode(kEsc + "[97u").text);
}

TEST(PosixKeyDecoderTest, LoneEscapeDecodesToEsc)
{
    const KeyEvent lone = decode(kEsc);
    EXPECT_EQ(Key::Esc, lone.key);
    // ESC followed by something that is not a sequence introducer is also Esc.
    EXPECT_EQ(Key::Esc, decode(kEsc + "Z").key);
}

TEST(PosixKeyDecoderTest, IncompleteSequenceDecodesToEsc)
{
    // The sequence never finishes within the source timeout.
    EXPECT_EQ(Key::Esc, decode(kEsc + "[").key);
}

TEST(PosixKeyDecoderTest, EscapeSequencesUseShortSourceTimeout)
{
    // Lone ESC: one continuation probe; ESC[A: introducer plus final byte.
    // (The leading poll that delivers ESC itself is not part of the decode.)
    FakeByteSource lone(kEsc);
    KeyEvent event;
    unsigned char first = 0;
    ASSERT_TRUE(lone.next(first, 100));
    EXPECT_TRUE(decodePosixKey(lone, first, event));
    EXPECT_EQ((std::vector<int>{40}), dropFirst(lone.timeouts()));

    FakeByteSource arrow(kEsc + "[A");
    ASSERT_TRUE(arrow.next(first, 100));
    EXPECT_TRUE(decodePosixKey(arrow, first, event));
    EXPECT_EQ((std::vector<int>{40, 40}), dropFirst(arrow.timeouts()));
}

TEST(PosixKeyDecoderTest, CarriageReturnIsAmbiguousCtrlM)
{
    const KeyEvent cr = decode("\r");
    EXPECT_EQ(Key::CtrlM, cr.key);
    EXPECT_TRUE(cr.ambiguousCr);
}

TEST(PosixKeyDecoderTest, LineFeedIsEnter)
{
    const KeyEvent lf = decode("\n");
    EXPECT_EQ(Key::Enter, lf.key);
    EXPECT_FALSE(lf.ambiguousCr);
}

TEST(PosixKeyDecoderTest, ControlBytes)
{
    EXPECT_EQ(Key::Backspace, decode("\x7f").key);
    EXPECT_EQ(Key::Backspace, decode("\x08").key);
    EXPECT_EQ(Key::CtrlC, decode("\x03").key);
}

TEST(PosixKeyDecoderTest, SlashAndQuestionMark)
{
    const KeyEvent slash = decode("/");
    EXPECT_EQ(Key::Slash, slash.key);
    EXPECT_EQ("/", slash.text);
    const KeyEvent question = decode("?");
    EXPECT_EQ(Key::ShiftSlash, question.key);
    EXPECT_EQ("?", question.text);
}

TEST(PosixKeyDecoderTest, PrintableCharacterBecomesChar)
{
    const KeyEvent letter = decode("E");
    EXPECT_EQ(Key::Char, letter.key);
    EXPECT_EQ("E", letter.text);
    EXPECT_EQ(Key::Char, decode(" ").key);
    EXPECT_EQ(Key::Char, decode("5").key);
}

TEST(PosixKeyDecoderTest, UnknownSequenceIsReportedAsUnknownKey)
{
    // Function keys are consumed and surface as Key::Unknown, which the
    // application ignores; the bytes are never mistaken for characters.
    bool produced = false;
    const KeyEvent f5 = decode(kEsc + "[15~", &produced);
    EXPECT_TRUE(produced);
    EXPECT_EQ(Key::Unknown, f5.key);
    EXPECT_EQ(Key::Unknown, decode(kEsc + "[1;2P", &produced).key);
}

TEST(PosixKeyDecoderTest, OtherControlBytesAreSkipped)
{
    bool produced = true;
    const KeyEvent ctrlA = decode("\x01", &produced);
    EXPECT_FALSE(produced);
    EXPECT_EQ(Key::Unknown, ctrlA.key);
    EXPECT_TRUE(ctrlA.text.empty());
}

TEST(PosixKeyDecoderTest, DecodeReplacesThePreviousEvent)
{
    FakeByteSource source("q");
    KeyEvent event;
    event.key = Key::CtrlM;
    event.text = "stale";
    event.ambiguousCr = true;
    EXPECT_TRUE(decodePosixKey(source, 'q', event));
    EXPECT_EQ(Key::Char, event.key);
    EXPECT_EQ("q", event.text);
    EXPECT_FALSE(event.ambiguousCr);
}
