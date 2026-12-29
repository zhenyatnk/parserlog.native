#include <cli/TerminalDecoder.hpp>

#include <algorithm>

namespace parserlog {
namespace native {
namespace cli {

namespace {

const char *styleAnsi(TextStyle style)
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

void appendAscii(VtFrameText &out, const char *ascii)
{
    for (; *ascii != '\0'; ++ascii)
        out.push_back(static_cast<VtFrameText::value_type>(*ascii));
}

VtFrameText rowNumber(int row)
{
#ifdef _WIN32
    return std::to_wstring(row);
#else
    return std::to_string(row);
#endif
}

// POSIX escape-sequence decoding is platform neutral: it works on any
// ByteSource and is therefore compiled (and tested) on every platform.
std::string encodeUtf8(unsigned codePoint)
{
    std::string out;
    if (codePoint <= 0x7F)
        out.push_back(static_cast<char>(codePoint));
    else if (codePoint <= 0x7FF)
    {
        out.push_back(static_cast<char>(0xC0 | (codePoint >> 6)));
        out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    }
    else if (codePoint <= 0xFFFF)
    {
        out.push_back(static_cast<char>(0xE0 | (codePoint >> 12)));
        out.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    }
    else
    {
        out.push_back(static_cast<char>(0xF0 | (codePoint >> 18)));
        out.push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    }
    return out;
}

std::vector<int> parseNumbers(const std::string &text)
{
    std::vector<int> numbers;
    int current = 0;
    bool has = false;
    for (char c : text)
    {
        if (c >= '0' && c <= '9')
        {
            current = current * 10 + (c - '0');
            has = true;
        }
        else
        {
            if (has)
            {
                numbers.push_back(current);
                current = 0;
                has = false;
            }
            else
            {
                numbers.push_back(0);
            }
        }
    }
    if (has || !text.empty())
        numbers.push_back(current);
    return numbers;
}

KeyEvent decodeCsiU(unsigned codePoint, int modifier)
{
    KeyEvent event;
    const int bits = std::max(0, modifier - 1);
    const bool shift = (bits & 1) != 0;
    const bool ctrl = (bits & 4) != 0;
    if (ctrl && (codePoint == 'c' || codePoint == 'C'))
    {
        event.key = shift ? Key::CtrlShiftC : Key::CtrlC;
        return event;
    }
    if (ctrl && (codePoint == 'm' || codePoint == 'M'))
    {
        event.key = Key::CtrlM;
        return event;
    }
    if (codePoint == 13)
    {
        event.key = ctrl ? Key::CtrlM : Key::Enter;
        return event;
    }
    if (codePoint == 27)
    {
        event.key = Key::Esc;
        return event;
    }
    if (codePoint == 127 || codePoint == 8)
    {
        event.key = Key::Backspace;
        return event;
    }
    if (!ctrl && codePoint >= 0x20)
    {
        if (codePoint == '/' || codePoint == '?')
        {
            const bool slashShift = shift || codePoint == '?';
            event.key = slashShift ? Key::ShiftSlash : Key::Slash;
            event.text = (slashShift && codePoint == '/') ? "?" : encodeUtf8(codePoint);
            return event;
        }
        event.key = Key::Char;
        event.text = encodeUtf8(codePoint);
    }
    return event;
}

#ifdef _WIN32
std::string wideToUtf8(wchar_t ch)
{
    if (ch >= 0x20 && ch < 0x7F)
        return std::string(1, static_cast<char>(ch));
    wchar_t buffer[2] = {ch, 0};
    char out[8];
    const int length = WideCharToMultiByte(CP_UTF8, 0, buffer, 1, out, sizeof(out), nullptr, nullptr);
    if (length <= 0)
        return std::string();
    return std::string(out, static_cast<std::size_t>(length));
}
#endif

} // namespace

#ifdef _WIN32

std::wstring utf8ToWide(const std::string &text)
{
    if (text.empty())
        return std::wstring();
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0)
        return std::wstring();
    std::wstring result(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), &result[0], length);
    return result;
}

KeyEvent decodeWin32KeyRecord(const KEY_EVENT_RECORD &record, bool ctrl, bool shift)
{
    KeyEvent event;

    switch (record.wVirtualKeyCode)
    {
    case VK_UP:
        event.key = Key::Up;
        return event;
    case VK_DOWN:
        event.key = Key::Down;
        return event;
    case VK_LEFT:
        event.key = Key::Left;
        return event;
    case VK_RIGHT:
        event.key = Key::Right;
        return event;
    case VK_PRIOR:
        event.key = Key::PageUp;
        return event;
    case VK_NEXT:
        event.key = Key::PageDown;
        return event;
    case VK_HOME:
        event.key = Key::Home;
        return event;
    case VK_END:
        event.key = Key::End;
        return event;
    case VK_ESCAPE:
        event.key = Key::Esc;
        return event;
    case VK_BACK:
        event.key = Key::Backspace;
        return event;
    case VK_OEM_2:
        // The physical '/' key is recognized by virtual code so that the
        // activation works in any keyboard layout.
        if (!ctrl)
        {
            event.key = shift ? Key::ShiftSlash : Key::Slash;
            const wchar_t slashChar = record.uChar.UnicodeChar;
            if (slashChar != 0)
                event.text = wideToUtf8(slashChar);
            else
                event.text = shift ? "?" : "/";
            return event;
        }
        break;
    case VK_RETURN:
        if (ctrl && !shift)
            event.key = Key::CtrlM;
        else
            event.key = Key::Enter;
        return event;
    case 'C':
        if (ctrl)
        {
            event.key = shift ? Key::CtrlShiftC : Key::CtrlC;
            return event;
        }
        break;
    case 'M':
        if (ctrl && !shift)
        {
            event.key = Key::CtrlM;
            return event;
        }
        break;
    default:
        break;
    }

    const wchar_t ch = record.uChar.UnicodeChar;
    if (ch == 0)
        return event;
    if (ctrl)
    {
        if (ch == 3)
        {
            event.key = shift ? Key::CtrlShiftC : Key::CtrlC;
            return event;
        }
        if (ch == 13 || ch == 10)
        {
            event.key = Key::CtrlM;
            return event;
        }
        return event;
    }
    if (ch == L'\r' || ch == L'\n')
    {
        event.key = Key::Enter;
        return event;
    }
    if (ch == 0x7F || ch == 0x08)
    {
        event.key = Key::Backspace;
        return event;
    }
    if (ch >= 0x20)
    {
        event.key = Key::Char;
        event.text = wideToUtf8(ch);
        if (!event.text.empty())
            return event;
    }
    // A character that could not be converted is ignored, like any other
    // record without a usable key.
    return KeyEvent();
}

#endif

KeyEvent decodeEscapeSequence(ByteSource &source)
{
    KeyEvent event;
    unsigned char next = 0;
    // A short timeout distinguishes a lone ESC from the start of a sequence.
    if (!source.next(next, 40))
    {
        event.key = Key::Esc;
        return event;
    }
    if (next == '[' || next == 'O')
    {
        const char introducer = static_cast<char>(next);
        std::string sequence;
        unsigned char current = 0;
        for (int i = 0; i < 32; ++i)
        {
            if (!source.next(current, 40))
            {
                event.key = Key::Esc;
                return event;
            }
            const char c = static_cast<char>(current);
            if (c >= 0x40 && c <= 0x7E)
            {
                const std::vector<int> params = parseNumbers(sequence);
                if (introducer == 'O')
                {
                    if (c == 'A') return KeyEvent{Key::Up, "", false};
                    if (c == 'B') return KeyEvent{Key::Down, "", false};
                    if (c == 'C') return KeyEvent{Key::Right, "", false};
                    if (c == 'D') return KeyEvent{Key::Left, "", false};
                    if (c == 'H') return KeyEvent{Key::Home, "", false};
                    if (c == 'F') return KeyEvent{Key::End, "", false};
                    return event;
                }
                if (c == 'A') return KeyEvent{Key::Up, "", false};
                if (c == 'B') return KeyEvent{Key::Down, "", false};
                if (c == 'C') return KeyEvent{Key::Right, "", false};
                if (c == 'D') return KeyEvent{Key::Left, "", false};
                if (c == 'H') return KeyEvent{Key::Home, "", false};
                if (c == 'F') return KeyEvent{Key::End, "", false};
                if (c == '~')
                {
                    const int first = params.empty() ? 0 : params[0];
                    if (first == 5) return KeyEvent{Key::PageUp, "", false};
                    if (first == 6) return KeyEvent{Key::PageDown, "", false};
                    if (first == 1 || first == 7) return KeyEvent{Key::Home, "", false};
                    if (first == 4 || first == 8) return KeyEvent{Key::End, "", false};
                    if (first == 27 && params.size() >= 3)
                        return decodeCsiU(static_cast<unsigned>(params[2]), params[1]);
                    return event;
                }
                if (c == 'u')
                {
                    const unsigned codePoint = params.empty() ? 0u : static_cast<unsigned>(params[0]);
                    const int modifier = params.size() >= 2 ? params[1] : 1;
                    return decodeCsiU(codePoint, modifier);
                }
                return event;
            }
            sequence.push_back(c);
        }
        return event;
    }
    event.key = Key::Esc;
    return event;
}

bool decodePosixKey(ByteSource &source, unsigned char firstByte, KeyEvent &event)
{
    event = KeyEvent();
    if (firstByte == 0x1b)
    {
        event = decodeEscapeSequence(source);
        return true;
    }
    if (firstByte == '\r')
    {
        // Legacy terminals send Ctrl+M as CR, which is indistinguishable from Enter.
        event.key = Key::CtrlM;
        event.ambiguousCr = true;
        return true;
    }
    if (firstByte == '\n')
    {
        event.key = Key::Enter;
        return true;
    }
    if (firstByte == 0x7f || firstByte == 0x08)
    {
        event.key = Key::Backspace;
        return true;
    }
    if (firstByte == 0x03)
    {
        event.key = Key::CtrlC;
        return true;
    }
    if (firstByte == '/')
    {
        event.key = Key::Slash;
        event.text = "/";
        return true;
    }
    if (firstByte == '?')
    {
        event.key = Key::ShiftSlash;
        event.text = "?";
        return true;
    }
    if (firstByte >= 0x20)
    {
        event.key = Key::Char;
        event.text = std::string(1, static_cast<char>(firstByte));
        return true;
    }
    return false;
}

VtFrameText composeVtFrame(const ScreenFrame &frame)
{
    VtFrameText out;
    const std::size_t cells = static_cast<std::size_t>(std::max(0, frame.width)) *
                              static_cast<std::size_t>(std::max(0, frame.height));
    out.reserve(cells + 64);
    for (int row = 0; row < frame.height; ++row)
    {
        appendAscii(out, "\x1b[");
        out += rowNumber(row + 1);
        appendAscii(out, ";1H\x1b[2K");
        if (row < static_cast<int>(frame.lines.size()))
        {
            for (const auto &segment : frame.lines[static_cast<std::size_t>(row)])
            {
                appendAscii(out, styleAnsi(segment.style));
#ifdef _WIN32
                out += utf8ToWide(segment.text);
#else
                out += segment.text;
#endif
            }
        }
        appendAscii(out, "\x1b[0m");
    }
    return out;
}

} // namespace cli
} // namespace native
} // namespace parserlog
