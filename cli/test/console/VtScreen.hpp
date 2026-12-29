#pragma once

// Minimal, tolerant VT100/xterm screen emulator (level [4]): it consumes the
// byte stream ConPTY produces for the real CLI executable and keeps a grid of
// cells with text and attributes. Unknown sequences are skipped; only what the
// CLI and conhost actually emit is interpreted (CUP/CHA/VPA, cursor moves,
// ED/EL/ECH, IL/DL/scroll, SGR incl. extended colour arguments, private modes
// ?1049 and ?25, OSC titles). Text is UTF-8.
//
// The style map uses the same symbols as the scenario harness dump
// ('.' Normal, 'H' Highlight, 'S' Selected, 'X' SelectedHighlight, 'M' Mark,
// 'E' Error, '#' Header, 's' Status), derived from the SGR attributes the CLI
// sends (see styleAnsi() in TerminalDecoder.cpp).

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace parserlog {
namespace native {
namespace cli {
namespace test {

struct VtAttributes
{
    int foreground = 0;  // 0 = default, 30..37 and 90..97 as in SGR
    bool bold = false;
    bool reverse = false;

    bool operator==(const VtAttributes &other) const
    {
        return foreground == other.foreground && bold == other.bold && reverse == other.reverse;
    }
    bool operator!=(const VtAttributes &other) const { return !(*this == other); }
};

// Classifies SGR attributes with the colours the CLI uses.
inline char styleSymbol(const VtAttributes &attributes)
{
    const int fg = attributes.foreground;
    const bool yellow = fg == 33 || fg == 93;
    const bool cyan = fg == 36 || fg == 96;
    const bool red = fg == 31 || fg == 91;
    const bool green = fg == 32 || fg == 92;
    const bool magenta = fg == 35 || fg == 95;
    if (attributes.reverse)
        return yellow ? 'X' : 'S';
    if (yellow && attributes.bold)
        return 'H';
    if (cyan && attributes.bold)
        return '#';
    if (red && attributes.bold)
        return 'E';
    if (magenta && attributes.bold)
        return 'M';
    if (green && !attributes.bold)
        return 's';
    return '.';
}

inline bool isWideCodePoint(std::uint32_t codePoint)
{
    return (codePoint >= 0x1100 && codePoint <= 0x115F) || (codePoint >= 0x2E80 && codePoint <= 0xA4CF) ||
           (codePoint >= 0xAC00 && codePoint <= 0xD7A3) || (codePoint >= 0xF900 && codePoint <= 0xFAFF) ||
           (codePoint >= 0xFF00 && codePoint <= 0xFF60);
}

class VtScreen
{
public:
    VtScreen(int width, int height)
        : m_Width(std::max(1, width)), m_Height(std::max(1, height)), m_Cells(static_cast<std::size_t>(m_Width) * m_Height)
    {
    }

    // Feeds bytes; may be called from the reader thread while the test thread queries.
    void feed(const std::string &bytes)
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_Raw.reserve(m_Raw.size() + bytes.size());
        m_Raw += bytes;
        for (const char c : bytes)
            parseByte(static_cast<unsigned char>(c));
    }

    void resize(int width, int height)
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        resizeGrid(std::max(1, width), std::max(1, height));
    }

    int width() const
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        return m_Width;
    }

    int height() const
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        return m_Height;
    }

    std::string rowText(int row) const
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        return rowTextLocked(row);
    }

    // One style symbol per column, full width.
    std::string rowStyleMap(int row) const
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        if (row < 0 || row >= m_Height)
            return std::string();
        std::string map;
        for (int col = 0; col < m_Width; ++col)
            map.push_back(styleSymbol(cell(row, col).attributes));
        return map;
    }

    // Style symbols under the first occurrence of `utf8` in `row`; empty when absent.
    std::string styleUnder(int row, const std::string &utf8) const
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        if (row < 0 || row >= m_Height)
            return std::string();
        std::string text;
        std::string symbols;
        std::vector<int> byteToCol;
        for (int col = 0; col < m_Width; ++col)
        {
            const Cell &c = cell(row, col);
            if (c.text.empty())
            {
                text.push_back(' ');
                byteToCol.push_back(col);
            }
            else
            {
                text += c.text;
                byteToCol.insert(byteToCol.end(), c.text.size(), col);
            }
            if (!c.continuation)
                symbols.push_back(styleSymbol(c.attributes));
        }
        const std::size_t at = text.find(utf8);
        if (at == std::string::npos)
            return std::string();
        const int firstCol = byteToCol[at];
        const int lastCol = byteToCol[at + utf8.size() - 1];
        return symbols.substr(static_cast<std::size_t>(firstCol), static_cast<std::size_t>(lastCol - firstCol + 1));
    }

    bool rowContains(int row, const std::string &utf8) const
    {
        return rowText(row).find(utf8) != std::string::npos;
    }

    // All rows joined with '\n'; trailing blank rows are dropped.
    std::string text() const
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        std::vector<std::string> rows;
        for (int row = 0; row < m_Height; ++row)
            rows.push_back(rowTextLocked(row));
        while (!rows.empty() && rows.back().empty())
            rows.pop_back();
        std::string result;
        for (std::size_t i = 0; i < rows.size(); ++i)
        {
            if (i > 0)
                result += '\n';
            result += rows[i];
        }
        return result;
    }

    bool contains(const std::string &utf8) const
    {
        return text().find(utf8) != std::string::npos;
    }

    // Index of the first row containing `utf8`, or -1.
    int findRow(const std::string &utf8) const
    {
        for (int row = 0; row < height(); ++row)
            if (rowContains(row, utf8))
                return row;
        return -1;
    }

    // Same two-lines-per-row format as the scenario harness dump.
    std::string dump() const
    {
        std::string result;
        for (int row = 0; row < height(); ++row)
            result += rowText(row) + "\n" + rowStyleMap(row) + "\n";
        return result;
    }

    // --- observed sequences (kept across resize/clear) ---
    bool sawAltScreenEnter() const { std::lock_guard<std::mutex> lock(m_Mutex); return m_AltScreenEnter; }
    bool sawAltScreenLeave() const { std::lock_guard<std::mutex> lock(m_Mutex); return m_AltScreenLeave; }
    bool cursorVisible() const { std::lock_guard<std::mutex> lock(m_Mutex); return m_CursorVisible; }
    int homeCount() const { std::lock_guard<std::mutex> lock(m_Mutex); return m_HomeCount; }
    std::string raw() const { std::lock_guard<std::mutex> lock(m_Mutex); return m_Raw; }
    std::size_t rawSize() const { std::lock_guard<std::mutex> lock(m_Mutex); return m_Raw.size(); }

private:
    struct Cell
    {
        std::string text;
        VtAttributes attributes;
        bool continuation = false;  // second half of a wide character
    };

    enum class State
    {
        Ground,
        Escape,
        Csi,
        Osc,
        StringUntilSt
    };

    Cell &cell(int row, int col) { return m_Cells[static_cast<std::size_t>(row) * m_Width + col]; }
    const Cell &cell(int row, int col) const { return m_Cells[static_cast<std::size_t>(row) * m_Width + col]; }

    static std::size_t utf8Length(const std::string &text)
    {
        std::size_t count = 0;
        for (const unsigned char c : text)
            if ((c & 0xC0) != 0x80)
                ++count;
        return count;
    }

    std::string rowTextLocked(int row) const
    {
        std::string text;
        for (int col = 0; col < m_Width; ++col)
        {
            const Cell &c = cell(row, col);
            if (c.text.empty() && !c.continuation)
                text.push_back(' ');
            else
                text += c.text;
        }
        // Trailing blanks are not part of the visible row.
        const std::size_t last = text.find_last_not_of(' ');
        return last == std::string::npos ? std::string() : text.substr(0, last + 1);
    }

    void resizeGrid(int width, int height)
    {
        std::vector<Cell> cells(static_cast<std::size_t>(width) * height);
        const int rows = std::min(height, m_Height);
        const int cols = std::min(width, m_Width);
        for (int row = 0; row < rows; ++row)
            for (int col = 0; col < cols; ++col)
                cells[static_cast<std::size_t>(row) * width + col] = cell(row, col);
        m_Cells.swap(cells);
        m_Width = width;
        m_Height = height;
        m_Col = std::min(m_Col, width - 1);
        m_Row = std::min(m_Row, height - 1);
    }

    void clampCursor()
    {
        m_Col = std::max(0, std::min(m_Width - 1, m_Col));
        m_Row = std::max(0, std::min(m_Height - 1, m_Row));
    }

    void scrollUp(int count)
    {
        count = std::min(count, m_Height);
        for (int row = 0; row < m_Height - count; ++row)
            for (int col = 0; col < m_Width; ++col)
                cell(row, col) = cell(row + count, col);
        for (int row = m_Height - count; row < m_Height; ++row)
            for (int col = 0; col < m_Width; ++col)
                cell(row, col) = Cell();
    }

    void scrollDown(int count)
    {
        count = std::min(count, m_Height);
        for (int row = m_Height - 1; row >= count; --row)
            for (int col = 0; col < m_Width; ++col)
                cell(row, col) = cell(row - count, col);
        for (int row = 0; row < count; ++row)
            for (int col = 0; col < m_Width; ++col)
                cell(row, col) = Cell();
    }

    void putCodePoint(std::uint32_t codePoint)
    {
        std::string utf8;
        if (codePoint <= 0x7F)
            utf8.push_back(static_cast<char>(codePoint));
        else if (codePoint <= 0x7FF)
        {
            utf8.push_back(static_cast<char>(0xC0 | (codePoint >> 6)));
            utf8.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
        }
        else if (codePoint <= 0xFFFF)
        {
            utf8.push_back(static_cast<char>(0xE0 | (codePoint >> 12)));
            utf8.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
            utf8.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
        }
        else
        {
            utf8.push_back(static_cast<char>(0xF0 | (codePoint >> 18)));
            utf8.push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F)));
            utf8.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
            utf8.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
        }
        const int cells = isWideCodePoint(codePoint) ? 2 : 1;
        if (m_Col + cells > m_Width)
        {
            m_Col = 0;
            if (m_Row + 1 < m_Height)
                ++m_Row;
            else
                scrollUp(1);
        }
        Cell &target = cell(m_Row, m_Col);
        target.text = utf8;
        target.attributes = m_Attributes;
        if (cells == 2)
        {
            Cell &cont = cell(m_Row, m_Col + 1);
            cont.text.clear();
            cont.attributes = m_Attributes;
            cont.continuation = true;
        }
        m_Col += cells;
        if (m_Col >= m_Width)
        {
            // Defer the wrap until the next printable character.
            m_Col = m_Width - 1;
            m_PendingWrap = true;
        }
    }

    void parseByte(unsigned char byte)
    {
        const unsigned char previous = m_PrevByte;
        m_PrevByte = byte;
        switch (m_State)
        {
        case State::Ground:
            if (byte == 0x1b)
            {
                // Escape sequences do not move the cursor by themselves: a
                // pending line wrap (full-width row followed by an SGR) survives.
                m_State = State::Escape;
                return;
            }
            if (byte >= 0x20 && byte != 0x7F)
            {
                if (m_PendingWrap)
                {
                    m_PendingWrap = false;
                    m_Col = 0;
                    if (m_Row + 1 < m_Height)
                        ++m_Row;
                    else
                        scrollUp(1);
                }
                parseControlOrText(byte);
                return;
            }
            // Control characters move the cursor (or reset it): the wrap is dropped.
            m_PendingWrap = false;
            parseControlOrText(byte);
            return;
        case State::Escape:
            if (byte == '[')
            {
                m_State = State::Csi;
                m_Params.clear();
                m_ParamDigits.clear();
                m_PrivateMarker = '\0';
                return;
            }
            if (byte == ']')
            {
                m_State = State::Osc;
                return;
            }
            if (byte == 'P' || byte == '_' || byte == '^' || byte == 'X')
            {
                m_State = State::StringUntilSt;
                return;
            }
            // Two-byte sequences (ESC 7, ESC 8, ESC =, ESC >, ESC M ...): only ESC M matters.
            if (byte == 'M')
                scrollDown(1);
            if (byte != 0x1b)
                m_State = State::Ground;
            return;
        case State::Csi:
            if (byte >= 0x30 && byte <= 0x3F)
            {
                // Parameters: digits, ';' and private markers such as '?'.
                if (byte == '?' || byte == '>' || byte == '<' || byte == '=')
                {
                    m_PrivateMarker = static_cast<char>(byte);
                    return;
                }
                if (byte == ';')
                {
                    pushParam();
                    return;
                }
                if (byte == ':')
                    return;  // sub-parameter separator: ignored
                m_ParamDigits.push_back(static_cast<char>(byte));
                return;
            }
            if (byte >= 0x20 && byte <= 0x2F)
                return;  // intermediate bytes: ignored
            if (byte >= 0x40 && byte <= 0x7E)
            {
                pushParam();
                executeCsi(static_cast<char>(byte));
                m_State = State::Ground;
                return;
            }
            // Anything else inside CSI: abort the sequence, re-parse the byte in Ground.
            m_State = State::Ground;
            m_PrevByte = previous;
            parseByte(byte);
            return;
        case State::Osc:
            if (byte == 0x07 || (byte == '\\' && previous == 0x1b))
                m_State = State::Ground;
            return;
        case State::StringUntilSt:
            if (byte == '\\' && previous == 0x1b)
                m_State = State::Ground;
            return;
        }
    }

    void parseControlOrText(unsigned char byte)
    {
        if (byte == '\r')
        {
            m_Col = 0;
            return;
        }
        if (byte == '\n')
        {
            if (m_Row + 1 < m_Height)
                ++m_Row;
            else
                scrollUp(1);
            return;
        }
        if (byte == '\b')
        {
            if (m_Col > 0)
                --m_Col;
            return;
        }
        if (byte == '\t')
        {
            m_Col = std::min(m_Width - 1, (m_Col / 8 + 1) * 8);
            return;
        }
        if (byte < 0x20 || byte == 0x7F)
            return;  // other control bytes are ignored
        // UTF-8 decoding.
        if (byte < 0x80)
        {
            m_Utf8Pending = 0;
            m_Utf8Accum = 0;
            putCodePoint(byte);
            return;
        }
        if ((byte & 0xE0) == 0xC0)
        {
            m_Utf8Accum = byte & 0x1F;
            m_Utf8Pending = 1;
            return;
        }
        if ((byte & 0xF0) == 0xE0)
        {
            m_Utf8Accum = byte & 0x0F;
            m_Utf8Pending = 2;
            return;
        }
        if ((byte & 0xF8) == 0xF0)
        {
            m_Utf8Accum = byte & 0x07;
            m_Utf8Pending = 3;
            return;
        }
        if ((byte & 0xC0) == 0x80 && m_Utf8Pending > 0)
        {
            m_Utf8Accum = (m_Utf8Accum << 6) | (byte & 0x3F);
            if (--m_Utf8Pending == 0)
                putCodePoint(m_Utf8Accum);
            return;
        }
        // Stray continuation byte: ignore.
        m_Utf8Pending = 0;
    }

    void pushParam()
    {
        int value = 0;
        if (!m_ParamDigits.empty())
        {
            for (const char c : m_ParamDigits)
                value = value * 10 + (c - '0');
        }
        m_Params.push_back(value);
        m_ParamDigits.clear();
    }

    int param(std::size_t index, int defaultValue) const
    {
        if (index >= m_Params.size() || m_Params[index] == 0)
            return defaultValue;
        return m_Params[index];
    }

    bool paramGiven(std::size_t index) const { return index < m_Params.size(); }

    void clearCells(int row, int fromCol, int toCol)
    {
        for (int col = fromCol; col <= toCol && col < m_Width; ++col)
            cell(row, col) = Cell();
    }

    void eraseInDisplay(int mode)
    {
        if (mode == 0)
        {
            clearCells(m_Row, m_Col, m_Width - 1);
            for (int row = m_Row + 1; row < m_Height; ++row)
                clearCells(row, 0, m_Width - 1);
        }
        else if (mode >= 2)
        {
            for (int row = 0; row < m_Height; ++row)
                clearCells(row, 0, m_Width - 1);
        }
        else if (mode == 1)
        {
            clearCells(m_Row, 0, m_Col);
            for (int row = 0; row < m_Row; ++row)
                clearCells(row, 0, m_Width - 1);
        }
    }

    void eraseInLine(int mode)
    {
        if (mode == 0)
            clearCells(m_Row, m_Col, m_Width - 1);
        else if (mode == 1)
            clearCells(m_Row, 0, m_Col);
        else
            clearCells(m_Row, 0, m_Width - 1);
    }

    void insertLines(int count)
    {
        for (int i = 0; i < count; ++i)
        {
            for (int row = m_Height - 1; row > m_Row; --row)
                for (int col = 0; col < m_Width; ++col)
                    cell(row, col) = cell(row - 1, col);
            clearCells(m_Row, 0, m_Width - 1);
        }
    }

    void deleteLines(int count)
    {
        for (int i = 0; i < count && m_Row < m_Height; ++i)
        {
            for (int row = m_Row; row < m_Height - 1; ++row)
                for (int col = 0; col < m_Width; ++col)
                    cell(row, col) = cell(row + 1, col);
            clearCells(m_Height - 1, 0, m_Width - 1);
        }
    }

    void insertChars(int count)
    {
        for (int col = m_Width - 1; col >= m_Col + count; --col)
            cell(m_Row, col) = cell(m_Row, col - count);
        clearCells(m_Row, m_Col, m_Col + count - 1);
    }

    void deleteChars(int count)
    {
        for (int col = m_Col; col < m_Width; ++col)
            cell(m_Row, col) = col + count < m_Width ? cell(m_Row, col + count) : Cell();
    }

    void applySgr()
    {
        if (m_Params.empty())
        {
            m_Attributes = VtAttributes();
            return;
        }
        for (std::size_t i = 0; i < m_Params.size(); ++i)
        {
            const int p = m_Params[i];
            if (p == 0)
                m_Attributes = VtAttributes();
            else if (p == 1)
                m_Attributes.bold = true;
            else if (p == 22)
                m_Attributes.bold = false;
            else if (p == 7)
                m_Attributes.reverse = true;
            else if (p == 27)
                m_Attributes.reverse = false;
            else if (p >= 30 && p <= 37)
                m_Attributes.foreground = p;
            else if (p >= 90 && p <= 97)
                m_Attributes.foreground = p;
            else if (p == 39)
                m_Attributes.foreground = 0;
            else if (p == 38 || p == 48)
            {
                // Extended colour: 38;5;n or 38;2;r;g;b — consume its arguments.
                const int kind = i + 1 < m_Params.size() ? m_Params[i + 1] : 0;
                const int extra = kind == 5 ? 2 : (kind == 2 ? 4 : 0);
                if (p == 38 && kind == 5 && i + 2 < m_Params.size())
                {
                    const int colour = m_Params[i + 2];
                    if (colour >= 0 && colour < 8)
                        m_Attributes.foreground = 30 + colour;
                    else if (colour >= 8 && colour < 16)
                        m_Attributes.foreground = 90 + (colour - 8);
                }
                i += extra;
            }
        }
    }

    void executeCsi(char finalByte)
    {
        if (m_PrivateMarker != '\0')
        {
            if (m_PrivateMarker == '?' && (finalByte == 'h' || finalByte == 'l'))
            {
                const bool set = finalByte == 'h';
                for (const int mode : m_Params)
                {
                    if (mode == 1049 || mode == 47 || mode == 1047)
                    {
                        if (set)
                            m_AltScreenEnter = true;
                        else
                            m_AltScreenLeave = true;
                    }
                    else if (mode == 25)
                    {
                        m_CursorVisible = set;
                    }
                }
            }
            return;
        }
        // Cursor movement drops a pending wrap (as in xterm); SGR and erase do not.
        switch (finalByte)
        {
        case 'H':
        case 'f':
        case 'A':
        case 'B':
        case 'C':
        case 'D':
        case 'E':
        case 'F':
        case 'G':
        case '`':
        case 'd':
            m_PendingWrap = false;
            break;
        default:
            break;
        }
        switch (finalByte)
        {
        case 'H':
        case 'f':
        {
            const int row = std::max(0, param(0, 1) - 1);
            const int col = std::max(0, param(1, 1) - 1);
            if (row == 0 && col == 0)
                ++m_HomeCount;
            m_Row = row;
            m_Col = col;
            clampCursor();
            break;
        }
        case 'A':
            m_Row = std::max(0, m_Row - param(0, 1));
            break;
        case 'B':
            m_Row = std::min(m_Height - 1, m_Row + param(0, 1));
            break;
        case 'C':
            m_Col = std::min(m_Width - 1, m_Col + param(0, 1));
            break;
        case 'D':
            m_Col = std::max(0, m_Col - param(0, 1));
            break;
        case 'E':
            m_Row = std::min(m_Height - 1, m_Row + param(0, 1));
            m_Col = 0;
            break;
        case 'F':
            m_Row = std::max(0, m_Row - param(0, 1));
            m_Col = 0;
            break;
        case 'G':
        case '`':
            m_Col = std::max(0, param(0, 1) - 1);
            break;
        case 'd':
            m_Row = std::max(0, param(0, 1) - 1);
            break;
        case 'J':
            eraseInDisplay(paramGiven(0) ? m_Params[0] : 0);
            break;
        case 'K':
            eraseInLine(paramGiven(0) ? m_Params[0] : 0);
            break;
        case 'X':
            clearCells(m_Row, m_Col, m_Col + param(0, 1) - 1);
            break;
        case 'L':
            insertLines(param(0, 1));
            break;
        case 'M':
            deleteLines(param(0, 1));
            break;
        case 'P':
            deleteChars(param(0, 1));
            break;
        case '@':
            insertChars(param(0, 1));
            break;
        case 'S':
            scrollUp(param(0, 1));
            break;
        case 'T':
            scrollDown(param(0, 1));
            break;
        case 'm':
            applySgr();
            break;
        case 't':
            if (param(0, 0) == 8)
                resizeGrid(std::max(1, param(2, m_Width)), std::max(1, param(1, m_Height)));
            break;
        default:
            break;  // everything else (DSR, scroll regions, mode sets, ...) is ignored
        }
    }

    mutable std::mutex m_Mutex;
    int m_Width;
    int m_Height;
    std::vector<Cell> m_Cells;
    int m_Row = 0;
    int m_Col = 0;
    bool m_PendingWrap = false;
    VtAttributes m_Attributes;
    State m_State = State::Ground;
    unsigned char m_PrevByte = 0;
    std::vector<int> m_Params;
    std::string m_ParamDigits;
    char m_PrivateMarker = '\0';
    std::uint32_t m_Utf8Accum = 0;
    int m_Utf8Pending = 0;
    std::string m_Raw;
    bool m_AltScreenEnter = false;
    bool m_AltScreenLeave = false;
    bool m_CursorVisible = true;
    int m_HomeCount = 0;
};

} // namespace test
} // namespace cli
} // namespace native
} // namespace parserlog
