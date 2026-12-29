#include <cli/Terminal.hpp>

#include <cli/TerminalDecoder.hpp>

#include <algorithm>
#include <cstdint>
#include <stdexcept>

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
#else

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
        const std::wstring out = composeVtFrame(frame);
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
        event = decodeWin32KeyRecord(key, ctrl, shift);
        // Unknown marks records without a key (key-up noise, dead keys,
        // unrecognized combinations): skip them and read the next one.
        if (event.key == Key::Unknown)
            continue;
        return true;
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

// Feeds the POSIX escape decoder from stdin: select() with a timeout and a
// one-byte read. EOF (read() returning 0) is remembered so that readKey can
// distinguish it from a timeout.
class StdinByteSource : public ByteSource
{
public:
    explicit StdinByteSource(int fd)
        : m_Fd(fd)
    {
    }

    bool next(unsigned char &out, int timeoutMs) override
    {
        if (!waitForByte(m_Fd, timeoutMs))
            return false;
        if (!readByte(m_Fd, out))
        {
            m_Exhausted = true;
            return false;
        }
        return true;
    }

    bool exhausted() const { return m_Exhausted; }

private:
    int m_Fd;
    bool m_Exhausted = false;
};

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
    StdinByteSource source(STDIN_FILENO);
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
        unsigned char byte = 0;
        // The poll timeout keeps the resize check alive; EOF ends the session.
        if (!source.next(byte, 100))
        {
            if (source.exhausted())
                return false;
            continue;
        }
        // Escape sequences consume their continuation bytes from the same source.
        if (!decodePosixKey(source, byte, event))
            continue;
        return true;
    }
}

void PlatformTerminal::draw(const ScreenFrame &frame)
{
    if (!m_Impl->active)
        return;
    writeAllFd(STDOUT_FILENO, composeVtFrame(frame));
}

#endif

} // namespace cli
} // namespace native
} // namespace parserlog
