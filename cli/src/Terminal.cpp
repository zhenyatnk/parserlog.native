#include <cli/Terminal.hpp>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <io.h>
#else
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace parserlog {
namespace native {
namespace cli {

namespace {

#ifdef _WIN32
const wchar_t *styleAnsi(TextStyle style)
{
    switch (style)
    {
    case TextStyle::Normal: return L"\x1b[0m";
    case TextStyle::Highlight: return L"\x1b[0;1;33m";
    case TextStyle::Selected: return L"\x1b[0;7m";
    case TextStyle::SelectedHighlight: return L"\x1b[0;1;33;7m";
    case TextStyle::Header: return L"\x1b[0;1;36m";
    case TextStyle::Error: return L"\x1b[0;1;31m";
    case TextStyle::Status: return L"\x1b[0;32m";
    case TextStyle::Mark: return L"\x1b[0;1;35m";
    }
    return L"\x1b[0m";
}

WORD styleAttribute(TextStyle style)
{
    switch (style)
    {
    case TextStyle::Normal:
        return FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE;
    case TextStyle::Highlight:
        return FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY;
    case TextStyle::Selected:
        return BACKGROUND_RED | BACKGROUND_GREEN | BACKGROUND_BLUE;
    case TextStyle::SelectedHighlight:
        return FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY | BACKGROUND_BLUE;
    case TextStyle::Header:
        return FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY;
    case TextStyle::Error:
        return FOREGROUND_RED | FOREGROUND_INTENSITY;
    case TextStyle::Status:
        return FOREGROUND_GREEN;
    case TextStyle::Mark:
        return FOREGROUND_RED | FOREGROUND_BLUE | FOREGROUND_INTENSITY;
    }
    return FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE;
}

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
#else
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

void writeAllFd(int fd, const std::string &data)
{
    std::size_t done = 0;
    while (done < data.size())
    {
        const ssize_t n = ::write(fd, data.data() + done, data.size() - done);
        if (n < 0)
        {
            if (errno == EINTR)
                continue;
            return;
        }
        done += static_cast<std::size_t>(n);
    }
}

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
#endif

} // namespace

// ---------------------------------------------------------------------------
// Windows implementation
// ---------------------------------------------------------------------------

#ifdef _WIN32

struct PlatformTerminal::Impl
{
    HANDLE input = INVALID_HANDLE_VALUE;
    HANDLE output = INVALID_HANDLE_VALUE;
    DWORD originalInputMode = 0;
    DWORD originalOutputMode = 0;
    CONSOLE_CURSOR_INFO originalCursorInfo = {};
    WORD originalAttributes = 0;
    bool inputModeSaved = false;
    bool outputModeSaved = false;
    bool cursorInfoSaved = false;
    bool attributesSaved = false;
    bool useVt = false;
    bool active = false;
};

PlatformTerminal::PlatformTerminal()
    : m_Impl(new Impl())
{
}

PlatformTerminal::~PlatformTerminal()
{
    end();
    delete m_Impl;
}

void PlatformTerminal::begin()
{
    if (m_Impl->active)
        return;
    m_Impl->input = GetStdHandle(STD_INPUT_HANDLE);
    m_Impl->output = GetStdHandle(STD_OUTPUT_HANDLE);
    if (m_Impl->input == INVALID_HANDLE_VALUE || m_Impl->output == INVALID_HANDLE_VALUE ||
        !GetConsoleMode(m_Impl->input, &m_Impl->originalInputMode) ||
        !GetConsoleMode(m_Impl->output, &m_Impl->originalOutputMode))
    {
        throw std::runtime_error("standard console handles are required for interactive mode");
    }
    m_Impl->inputModeSaved = true;
    m_Impl->outputModeSaved = true;

    DWORD inputMode = m_Impl->originalInputMode;
    inputMode &= ~(ENABLE_ECHO_INPUT | ENABLE_LINE_INPUT | ENABLE_PROCESSED_INPUT | ENABLE_QUICK_EDIT_MODE);
    inputMode |= ENABLE_WINDOW_INPUT | ENABLE_EXTENDED_FLAGS;
    SetConsoleMode(m_Impl->input, inputMode);
    m_Impl->useVt = SetConsoleMode(m_Impl->output, m_Impl->originalOutputMode | ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0;

    if (GetConsoleCursorInfo(m_Impl->output, &m_Impl->originalCursorInfo))
        m_Impl->cursorInfoSaved = true;
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (GetConsoleScreenBufferInfo(m_Impl->output, &info))
    {
        m_Impl->originalAttributes = info.wAttributes;
        m_Impl->attributesSaved = true;
    }

    if (m_Impl->useVt)
    {
        const std::wstring enter = L"\x1b[?1049h\x1b[?25l\x1b[H";
        DWORD written = 0;
        WriteConsoleW(m_Impl->output, enter.data(), static_cast<DWORD>(enter.size()), &written, nullptr);
    }
    else
    {
        CONSOLE_CURSOR_INFO hidden = m_Impl->originalCursorInfo;
        hidden.bVisible = FALSE;
        SetConsoleCursorInfo(m_Impl->output, &hidden);
    }
    m_Impl->active = true;
}

void PlatformTerminal::end()
{
    if (!m_Impl || !m_Impl->active)
        return;
    if (m_Impl->useVt)
    {
        const std::wstring leave = L"\x1b[0m\x1b[?25h\x1b[?1049l";
        DWORD written = 0;
        WriteConsoleW(m_Impl->output, leave.data(), static_cast<DWORD>(leave.size()), &written, nullptr);
    }
    else
    {
        if (m_Impl->cursorInfoSaved)
            SetConsoleCursorInfo(m_Impl->output, &m_Impl->originalCursorInfo);
        if (m_Impl->attributesSaved)
            SetConsoleTextAttribute(m_Impl->output, m_Impl->originalAttributes);
    }
    if (m_Impl->outputModeSaved)
        SetConsoleMode(m_Impl->output, m_Impl->originalOutputMode);
    if (m_Impl->inputModeSaved)
        SetConsoleMode(m_Impl->input, m_Impl->originalInputMode);
    m_Impl->active = false;
}

TerminalSize PlatformTerminal::size() const
{
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (GetConsoleScreenBufferInfo(m_Impl->output, &info))
    {
        TerminalSize result;
        result.width = std::max(1, info.srWindow.Right - info.srWindow.Left + 1);
        result.height = std::max(1, info.srWindow.Bottom - info.srWindow.Top + 1);
        return result;
    }
    return TerminalSize();
}

void PlatformTerminal::draw(const ScreenFrame &frame)
{
    if (!m_Impl->active)
        return;
    const int width = frame.width;
    const int height = frame.height;
    if (m_Impl->useVt)
    {
        std::wstring out;
        for (int row = 0; row < height; ++row)
        {
            out += L"\x1b[";
            out += std::to_wstring(row + 1);
            out += L";1H\x1b[2K";
            if (row < static_cast<int>(frame.lines.size()))
            {
                for (const auto &segment : frame.lines[static_cast<std::size_t>(row)])
                {
                    out += styleAnsi(segment.style);
                    out += utf8ToWide(segment.text);
                }
            }
            out += L"\x1b[0m";
        }
        DWORD written = 0;
        std::size_t offset = 0;
        while (offset < out.size())
        {
            const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(out.size() - offset, 8192));
            if (!WriteConsoleW(m_Impl->output, out.data() + offset, chunk, &written, nullptr))
                break;
            offset += written;
            if (written == 0)
                break;
        }
        (void)width;
        return;
    }

    CONSOLE_SCREEN_BUFFER_INFO screenInfo;
    SHORT originY = 0;
    if (GetConsoleScreenBufferInfo(m_Impl->output, &screenInfo))
        originY = screenInfo.srWindow.Top;
    for (int row = 0; row < height; ++row)
    {
        COORD coord;
        coord.X = 0;
        coord.Y = static_cast<SHORT>(originY + row);
        SetConsoleCursorPosition(m_Impl->output, coord);
        SetConsoleTextAttribute(m_Impl->output, styleAttribute(TextStyle::Normal));
        DWORD written = 0;
        std::wstring spaces(static_cast<std::size_t>(std::max(1, width)), L' ');
        WriteConsoleW(m_Impl->output, spaces.data(), static_cast<DWORD>(spaces.size()), &written, nullptr);
        SetConsoleCursorPosition(m_Impl->output, coord);
        if (row < static_cast<int>(frame.lines.size()))
        {
            for (const auto &segment : frame.lines[static_cast<std::size_t>(row)])
            {
                SetConsoleTextAttribute(m_Impl->output, styleAttribute(segment.style));
                const std::wstring wide = utf8ToWide(segment.text);
                DWORD segmentWritten = 0;
                WriteConsoleW(m_Impl->output, wide.data(), static_cast<DWORD>(wide.size()), &segmentWritten, nullptr);
            }
        }
    }
    SetConsoleTextAttribute(m_Impl->output, m_Impl->originalAttributes);
}

bool PlatformTerminal::readKey(KeyEvent &event)
{
    for (;;)
    {
        INPUT_RECORD record;
        DWORD count = 0;
        if (!ReadConsoleInputW(m_Impl->input, &record, 1, &count))
            return false;
        if (count == 0)
            continue;
        if (record.EventType == WINDOW_BUFFER_SIZE_EVENT)
        {
            event = KeyEvent();
            event.key = Key::Resize;
            return true;
        }
        if (record.EventType != KEY_EVENT || !record.Event.KeyEvent.bKeyDown)
            continue;

        const KEY_EVENT_RECORD &key = record.Event.KeyEvent;
        const DWORD state = key.dwControlKeyState;
        const bool ctrl = (state & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;
        const bool shift = (state & SHIFT_PRESSED) != 0;
        event = KeyEvent();

        switch (key.wVirtualKeyCode)
        {
        case VK_UP:
            event.key = Key::Up;
            return true;
        case VK_DOWN:
            event.key = Key::Down;
            return true;
        case VK_LEFT:
            event.key = Key::Left;
            return true;
        case VK_RIGHT:
            event.key = Key::Right;
            return true;
        case VK_PRIOR:
            event.key = Key::PageUp;
            return true;
        case VK_NEXT:
            event.key = Key::PageDown;
            return true;
        case VK_HOME:
            event.key = Key::Home;
            return true;
        case VK_END:
            event.key = Key::End;
            return true;
        case VK_ESCAPE:
            event.key = Key::Esc;
            return true;
        case VK_BACK:
            event.key = Key::Backspace;
            return true;
        case VK_OEM_2:
            if (!ctrl)
            {
                event.key = shift ? Key::ShiftSlash : Key::Slash;
                const wchar_t slashChar = key.uChar.UnicodeChar;
                if (slashChar != 0)
                    event.text = wideToUtf8(slashChar);
                else
                    event.text = shift ? "?" : "/";
                return true;
            }
            break;
        case VK_RETURN:
            if (ctrl && !shift)
                event.key = Key::CtrlM;
            else
                event.key = Key::Enter;
            return true;
        case 'C':
            if (ctrl)
            {
                event.key = shift ? Key::CtrlShiftC : Key::CtrlC;
                return true;
            }
            break;
        case 'M':
            if (ctrl && !shift)
            {
                event.key = Key::CtrlM;
                return true;
            }
            break;
        default:
            break;
        }

        const wchar_t ch = key.uChar.UnicodeChar;
        if (ch == 0)
            continue;
        if (ctrl)
        {
            if (ch == 3)
            {
                event.key = shift ? Key::CtrlShiftC : Key::CtrlC;
                return true;
            }
            if (ch == 13 || ch == 10)
            {
                event.key = Key::CtrlM;
                return true;
            }
            continue;
        }
        if (ch == L'\r' || ch == L'\n')
        {
            event.key = Key::Enter;
            return true;
        }
        if (ch == 0x7F || ch == 0x08)
        {
            event.key = Key::Backspace;
            return true;
        }
        if (ch >= 0x20)
        {
            event.key = Key::Char;
            event.text = wideToUtf8(ch);
            if (!event.text.empty())
                return true;
        }
    }
}

// ---------------------------------------------------------------------------
// POSIX implementation
// ---------------------------------------------------------------------------

#else

struct PlatformTerminal::Impl
{
    struct termios originalTermios = {};
    bool termiosSaved = false;
    bool active = false;
    int lastWidth = 0;
    int lastHeight = 0;
};

namespace {

TerminalSize queryTerminalSize()
{
    TerminalSize result;
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 && ws.ws_row > 0)
    {
        result.width = ws.ws_col;
        result.height = ws.ws_row;
        return result;
    }
    if (ioctl(STDIN_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 && ws.ws_row > 0)
    {
        result.width = ws.ws_col;
        result.height = ws.ws_row;
        return result;
    }
    const char *columns = std::getenv("COLUMNS");
    const char *lines = std::getenv("LINES");
    if (columns && *columns)
        result.width = std::max(1, std::atoi(columns));
    if (lines && *lines)
        result.height = std::max(1, std::atoi(lines));
    return result;
}

bool waitForByte(int fd, int timeoutMs)
{
    fd_set set;
    FD_ZERO(&set);
    FD_SET(fd, &set);
    struct timeval timeout;
    timeout.tv_sec = timeoutMs / 1000;
    timeout.tv_usec = (timeoutMs % 1000) * 1000;
    for (;;)
    {
        // select() may modify the timeout on some systems; rebuild it on retry.
        struct timeval remaining;
        remaining.tv_sec = timeout.tv_sec;
        remaining.tv_usec = timeout.tv_usec;
        FD_ZERO(&set);
        FD_SET(fd, &set);
        const int result = select(fd + 1, &set, nullptr, nullptr, &remaining);
        if (result > 0)
            return true;
        if (result == 0)
            return false;
        if (errno != EINTR)
            return false;
    }
}

bool readByte(int fd, unsigned char &out)
{
    for (;;)
    {
        const ssize_t n = ::read(fd, &out, 1);
        if (n == 1)
            return true;
        if (n == 0)
            return false;
        if (errno != EINTR)
            return false;
    }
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

KeyEvent decodeEscapeSequence()
{
    KeyEvent event;
    unsigned char next = 0;
    if (!waitForByte(STDIN_FILENO, 40) || !readByte(STDIN_FILENO, next))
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
            if (!waitForByte(STDIN_FILENO, 40) || !readByte(STDIN_FILENO, current))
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

} // namespace

PlatformTerminal::PlatformTerminal()
    : m_Impl(new Impl())
{
}

PlatformTerminal::~PlatformTerminal()
{
    end();
    delete m_Impl;
}

void PlatformTerminal::begin()
{
    if (m_Impl->active)
        return;
    if (tcgetattr(STDIN_FILENO, &m_Impl->originalTermios) != 0)
        throw std::runtime_error("standard terminal is required for interactive mode");
    m_Impl->termiosSaved = true;
    struct termios raw = m_Impl->originalTermios;
    raw.c_iflag &= ~(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
    raw.c_oflag &= ~(OPOST);
    raw.c_cflag |= (CS8);
    raw.c_lflag &= ~(ECHO | ICANON | IEXTEN | ISIG);
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) != 0)
        throw std::runtime_error("cannot switch terminal to raw mode");
    const std::string enter = "\x1b[?1049h\x1b[?25l\x1b[>1u\x1b[>4;2m\x1b[H";
    writeAllFd(STDOUT_FILENO, enter);
    const TerminalSize current = queryTerminalSize();
    m_Impl->lastWidth = current.width;
    m_Impl->lastHeight = current.height;
    m_Impl->active = true;
}

void PlatformTerminal::end()
{
    if (!m_Impl || !m_Impl->active)
        return;
    const std::string leave = "\x1b[<u\x1b[>4;0m\x1b[0m\x1b[?25h\x1b[?1049l";
    writeAllFd(STDOUT_FILENO, leave);
    if (m_Impl->termiosSaved)
        tcsetattr(STDIN_FILENO, TCSANOW, &m_Impl->originalTermios);
    m_Impl->active = false;
}

TerminalSize PlatformTerminal::size() const
{
    return queryTerminalSize();
}

bool PlatformTerminal::readKey(KeyEvent &event)
{
    for (;;)
    {
        const TerminalSize current = queryTerminalSize();
        if (current.width != m_Impl->lastWidth || current.height != m_Impl->lastHeight)
        {
            m_Impl->lastWidth = current.width;
            m_Impl->lastHeight = current.height;
            event = KeyEvent();
            event.key = Key::Resize;
            return true;
        }
        if (!waitForByte(STDIN_FILENO, 100))
            continue;
        unsigned char byte = 0;
        if (!readByte(STDIN_FILENO, byte))
            return false;
        event = KeyEvent();
        if (byte == 0x1b)
        {
            event = decodeEscapeSequence();
            return true;
        }
        if (byte == '\r')
        {
            event.key = Key::CtrlM;
            event.ambiguousCr = true;
            return true;
        }
        if (byte == '\n')
        {
            event.key = Key::Enter;
            return true;
        }
        if (byte == 0x7f || byte == 0x08)
        {
            event.key = Key::Backspace;
            return true;
        }
        if (byte == 0x03)
        {
            event.key = Key::CtrlC;
            return true;
        }
        if (byte == '/')
        {
            event.key = Key::Slash;
            event.text = "/";
            return true;
        }
        if (byte == '?')
        {
            event.key = Key::ShiftSlash;
            event.text = "?";
            return true;
        }
        if (byte >= 0x20)
        {
            event.key = Key::Char;
            event.text = std::string(1, static_cast<char>(byte));
            return true;
        }
    }
}

void PlatformTerminal::draw(const ScreenFrame &frame)
{
    if (!m_Impl->active)
        return;
    std::string out;
    out.reserve(static_cast<std::size_t>(frame.width) * static_cast<std::size_t>(frame.height) + 64);
    for (int row = 0; row < frame.height; ++row)
    {
        out += "\x1b[";
        out += std::to_string(row + 1);
        out += ";1H\x1b[2K";
        if (row < static_cast<int>(frame.lines.size()))
        {
            for (const auto &segment : frame.lines[static_cast<std::size_t>(row)])
            {
                out += styleAnsi(segment.style);
                out += segment.text;
            }
        }
        out += "\x1b[0m";
    }
    writeAllFd(STDOUT_FILENO, out);
}

#endif

} // namespace cli
} // namespace native
} // namespace parserlog
