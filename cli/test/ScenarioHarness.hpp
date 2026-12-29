#pragma once

// Scenario harness (level [1+]): user scenarios from the manual checklist are
// written as steps over App with a fake terminal and clipboard. Every
// expectation is numbered; when it fails, the test output contains the step
// number, the expectation and a dump of the screen (text + style map).
//
// The dump format is shared with the console-level tests: for every screen
// row two lines are printed, the row text and the style map with one symbol
// per column ('.' Normal, 'H' Highlight, 'S' Selected, 'X' SelectedHighlight,
// 'M' Mark, 'E' Error, '#' Header, 's' Status).

#include <cli/App.hpp>
#include <cli/Clipboard.hpp>
#include <cli/LogDocument.hpp>
#include <cli/TableView.hpp>
#include <cli/Terminal.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <deque>
#include <cstdint>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "TestUtil.hpp"

namespace parserlog {
namespace native {
namespace cli {
namespace test {

class HarnessTerminal : public Terminal
{
public:
    void begin() override {}
    void end() override {}
    TerminalSize size() const override { return currentSize; }
    bool readKey(KeyEvent &event) override
    {
        if (keys.empty())
            return false;
        event = keys.front();
        keys.pop_front();
        return true;
    }
    void draw(const ScreenFrame &frame) override { lastFrame = frame; }

    TerminalSize currentSize{140, 26};
    std::deque<KeyEvent> keys;
    ScreenFrame lastFrame;
};

inline char styleCode(TextStyle style)
{
    switch (style)
    {
    case TextStyle::Normal: return '.';
    case TextStyle::Highlight: return 'H';
    case TextStyle::Selected: return 'S';
    case TextStyle::SelectedHighlight: return 'X';
    case TextStyle::Mark: return 'M';
    case TextStyle::Error: return 'E';
    case TextStyle::Header: return '#';
    case TextStyle::Status: return 's';
    }
    return '?';
}

inline const char *styleName(TextStyle style)
{
    switch (style)
    {
    case TextStyle::Normal: return "Normal";
    case TextStyle::Highlight: return "Highlight";
    case TextStyle::Selected: return "Selected";
    case TextStyle::SelectedHighlight: return "SelectedHighlight";
    case TextStyle::Mark: return "Mark";
    case TextStyle::Error: return "Error";
    case TextStyle::Header: return "Header";
    case TextStyle::Status: return "Status";
    }
    return "?";
}

inline std::size_t utf8Length(const std::string &text)
{
    std::size_t count = 0;
    for (const unsigned char c : text)
        if ((c & 0xC0) != 0x80)
            ++count;
    return count;
}

inline std::string framePlain(const ScreenFrame &frame)
{
    std::string text;
    for (std::size_t i = 0; i < frame.lines.size(); ++i)
    {
        if (i > 0)
            text += "\n";
        text += TableView::plainText(frame.lines[i]);
    }
    return text;
}

inline bool frameHasStyle(const ScreenFrame &frame, TextStyle style)
{
    for (const auto &line : frame.lines)
        for (const auto &segment : line)
            if (segment.style == style && !segment.text.empty())
                return true;
    return false;
}

inline bool rowHasStyle(const StyledLine &line, TextStyle style)
{
    for (const auto &segment : line)
        if (segment.style == style && !segment.text.empty())
            return true;
    return false;
}

// Text and style map of every screen row (see the file comment). The text
// line is trimmed of trailing blanks so that the golden files carry no
// trailing whitespace; the style map keeps the full width because styles of
// blank cells (e.g. an inverted selection running to the right edge) matter.
inline std::string dumpFrame(const ScreenFrame &frame)
{
    const std::size_t width = static_cast<std::size_t>(std::max(0, frame.width));
    std::ostringstream out;
    for (const StyledLine &line : frame.lines)
    {
        std::string text = TableView::plainText(line);
        const std::size_t last = text.find_last_not_of(' ');
        out << (last == std::string::npos ? std::string() : text.substr(0, last + 1)) << "\n";
        std::string map;
        for (const auto &segment : line)
            map.append(utf8Length(segment.text), styleCode(segment.style));
        // Cells beyond the segments are Normal: pad the map to the frame width.
        if (map.size() < width)
            map.append(width - map.size(), '.');
        out << map << "\n";
    }
    return out.str();
}

inline std::string describeFailure(int step, const std::string &scenarioName, const std::string &expectation,
                                   const ScreenFrame &frame, const std::string &clipboardText)
{
    std::ostringstream out;
    out << "Сценарий '" << scenarioName << "': шаг " << step << " — ожидание '" << expectation << "' не выполнено.\n";
    out << "--- экран (текст / карта стилей: . Normal, H Highlight, S Selected, X SelectedHighlight, "
           "M Mark, E Error, # Header, s Status) ---\n";
    out << dumpFrame(frame);
    out << "--- буфер обмена ---\n" << clipboardText << "\n--- конец ---";
    return out.str();
}

// A scenario written as numbered steps. Actions feed App; expectations
// render first and fail with describeFailure().
class Scenario
{
public:
    Scenario(App &app, HarnessTerminal &terminal, FakeClipboard &clipboard, std::string name = std::string())
        : m_App(app), m_Terminal(terminal), m_Clipboard(clipboard), m_Name(std::move(name))
    {
    }

    Scenario &press(Key key)
    {
        ++m_Step;
        KeyEvent event;
        event.key = key;
        m_App.handleKey(event);
        return *this;
    }

    Scenario &type(const std::string &text)
    {
        ++m_Step;
        // Feed whole UTF-8 characters, one KeyEvent per code point.
        std::size_t i = 0;
        while (i < text.size())
        {
            std::size_t next = i + 1;
            while (next < text.size() && (static_cast<unsigned char>(text[next]) & 0xC0) == 0x80)
                ++next;
            KeyEvent event;
            event.key = Key::Char;
            event.text = text.substr(i, next - i);
            m_App.handleKey(event);
            i = next;
        }
        return *this;
    }

    Scenario &enter()
    {
        return press(Key::Enter);
    }

    // '/' would pre-fill the old pattern; the checklist uses Shift+/ to start clean.
    Scenario &applyPattern(const std::string &pattern)
    {
        return press(Key::ShiftSlash).type(pattern).press(Key::Enter);
    }

    Scenario &resize(int width, int height)
    {
        ++m_Step;
        m_Terminal.currentSize = TerminalSize{width, height};
        return *this;
    }

    Scenario &expectScreenContains(const std::string &text)
    {
        ++m_Step;
        render();
        return check(framePlain(m_App.lastFrame()).find(text) != std::string::npos,
                     "экран содержит '" + text + "'");
    }

    Scenario &expectScreenDoesNotContain(const std::string &text)
    {
        ++m_Step;
        render();
        return check(framePlain(m_App.lastFrame()).find(text) == std::string::npos,
                     "экран не содержит '" + text + "'");
    }

    Scenario &expectRowStyle(int row, TextStyle style)
    {
        ++m_Step;
        render();
        const ScreenFrame &frame = m_App.lastFrame();
        const bool inRange = row >= 0 && row < static_cast<int>(frame.lines.size());
        return check(inRange && rowHasStyle(frame.lines[static_cast<std::size_t>(row)], style),
                     "строка " + std::to_string(row) + " содержит стиль " + styleName(style));
    }

    Scenario &expectClipboardText(const std::string &text)
    {
        ++m_Step;
        return check(m_Clipboard.text() == text, "буфер обмена содержит заданный текст");
    }

    Scenario &expectClipboardContains(const std::string &text)
    {
        ++m_Step;
        return check(m_Clipboard.text().find(text) != std::string::npos,
                     "буфер обмена содержит '" + text + "'");
    }

    Scenario &expectRunning(bool running)
    {
        ++m_Step;
        return check(m_App.running() == running, running ? "приложение продолжает работу" : "приложение завершено");
    }

    Scenario &expectMarksCount(std::size_t count)
    {
        ++m_Step;
        return check(m_App.marks().count() == count, "число пометок равно " + std::to_string(count));
    }

    Scenario &expectInputBuffer(const std::string &text)
    {
        ++m_Step;
        return check(m_App.state() == AppState::Input && m_App.inputBuffer() == text,
                     "буфер ввода равен '" + text + "'");
    }

    Scenario &expectState(AppState state)
    {
        ++m_Step;
        return check(m_App.state() == state, state == AppState::Input ? "режим ввода" : "обычный режим");
    }

    Scenario &expectSelection(std::uint64_t matchIndex)
    {
        ++m_Step;
        return check(m_App.navigator().hasSelection() && m_App.navigator().selection() == matchIndex,
                     "выделена найденная строка №" + std::to_string(matchIndex));
    }

    int step() const { return m_Step; }
    const std::string &name() const { return m_Name; }

private:
    void render()
    {
        m_App.render();
    }

    Scenario &check(bool ok, const std::string &expectation)
    {
        if (!ok)
            ADD_FAILURE() << describeFailure(m_Step, m_Name, expectation, m_App.lastFrame(), m_Clipboard.text());
        return *this;
    }

    App &m_App;
    HarnessTerminal &m_Terminal;
    FakeClipboard &m_Clipboard;
    std::string m_Name;
    int m_Step = 0;
};

// One line of the built-in (tab-separated) log format.
inline std::string tabLine(const std::string &time, int thread, const std::string &type, const std::string &message)
{
    return time + "\t0x" + std::to_string(thread) + "\t" + type + "\tcomp\t" + message;
}

// Everything a scenario needs: a temp log file in the built-in format, the
// document, fakes and the App wired together. The document is opened with
// the built-in configuration; a custom format can be opened by calling
// document().open() again before the first step.
class ScenarioEnv
{
public:
    explicit ScenarioEnv(const std::string &content, int width = 140, int height = 26)
        : m_File(content, "scenario"), m_App(createApp(width, height))
    {
        m_Opened = m_Document.open(m_File.path(), FormatConfig::defaultConfig(), false, &m_OpenError);
        if (!m_Opened)
            ADD_FAILURE() << "cannot open the scenario log: " << m_OpenError;
    }

    App &app() { return *m_App; }
    HarnessTerminal &terminal() { return m_Terminal; }
    FakeClipboard &clipboard() { return m_Clipboard; }
    LogDocument &document() { return m_Document; }
    bool opened() const { return m_Opened; }

private:
    std::unique_ptr<App> createApp(int width, int height)
    {
        m_Terminal.currentSize = TerminalSize{width, height};
        return std::unique_ptr<App>(new App(m_Document, m_Terminal, m_Clipboard));
    }

    TempFile m_File;
    LogDocument m_Document;
    HarnessTerminal m_Terminal;
    FakeClipboard m_Clipboard;
    std::unique_ptr<App> m_App;
    bool m_Opened = false;
    std::string m_OpenError;
};

} // namespace test
} // namespace cli
} // namespace native
} // namespace parserlog
