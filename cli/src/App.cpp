#include <cli/App.hpp>

#include <cli/CopyTextBuilder.hpp>

#include <algorithm>

namespace parserlog {
namespace native {
namespace cli {

namespace {

void removeLastUtf8Char(std::string &text)
{
    if (text.empty())
        return;
    std::size_t pos = text.size() - 1;
    while (pos > 0 && (static_cast<unsigned char>(text[pos]) & 0xC0) == 0x80)
        --pos;
    text.erase(pos);
}

} // namespace

App::App(LogDocument &document, Terminal &terminal, Clipboard &clipboard, SearchHistoryStore *historyStore)
    : m_Document(document), m_Terminal(terminal), m_Clipboard(clipboard), m_HistoryStore(historyStore),
      m_ThreadIndex(document), m_Context(document, m_ThreadIndex),
      m_Composer(document, m_Search, m_Context, m_Navigator, m_Marks)
{
    m_Search.setDocument(&m_Document);
    m_Search.setMarks(&m_Marks);
    m_Navigator.clear();
    if (m_HistoryStore)
        m_History.setEntries(m_HistoryStore->load());
}

void App::setStatus(const std::string &message, bool isError)
{
    m_StatusMessage = message;
    m_StatusIsError = isError;
}

void App::run()
{
    while (m_Running)
    {
        render();
        KeyEvent event;
        if (!m_Terminal.readKey(event))
            break;
        handleKey(event);
    }
}

void App::render()
{
    TerminalSize size = m_Terminal.size();
    ScreenOptions options;
    options.width = std::max(1, size.width);
    options.height = std::max(1, size.height);
    options.contextMode = m_ContextMode;
    options.inputMode = m_State == AppState::Input;
    options.inputBuffer = m_InputBuffer;
    options.statusMessage = m_StatusMessage;
    options.statusIsError = m_StatusIsError;
    options.textScrollOffset = m_TextScrollOffset;
    m_LastFrame = m_Composer.compose(options);
    m_TextScrollOffset = m_LastFrame.textScrollOffset;
    m_Terminal.draw(m_LastFrame);
}

void App::handleKey(const KeyEvent &event)
{
    if (event.key == Key::Resize)
        return;
    m_StatusMessage.clear();
    m_StatusIsError = false;
    const bool hadSelection = m_Navigator.hasSelection();
    const std::uint64_t selectionBefore = m_Navigator.selection();
    if (m_State == AppState::Input)
        handleInputKey(event);
    else
        handleNormalKey(event);
    const bool hasSelection = m_Navigator.hasSelection();
    if (hadSelection != hasSelection || (hadSelection && selectionBefore != m_Navigator.selection()))
        m_TextScrollOffset = 0;
}

void App::scrollTextHorizontally(int delta)
{
    if (!m_Navigator.hasSelection())
        return;
    const int maxOffset = std::max(0, m_LastFrame.maxTextScrollOffset);
    const int current = std::clamp(m_TextScrollOffset, 0, maxOffset);
    m_TextScrollOffset = std::clamp(current + delta, 0, maxOffset);
}

void App::applyInput()
{
    if (m_Search.apply(m_InputBuffer))
    {
        m_History.add(m_InputBuffer);
        // Persisted at once, so that the pattern survives even an abnormal exit.
        if (m_HistoryStore)
            m_HistoryStore->save(m_History.entries());
        m_State = AppState::Normal;
        m_InputBuffer.clear();
        m_TextScrollOffset = 0;
        m_Navigator.setResult(m_Search.state(), m_Search.count());
        m_StatusMessage.clear();
        m_StatusIsError = false;
    }
}

void App::resetSearch()
{
    m_Search.reset();
    m_Navigator.clear();
    m_InputBuffer.clear();
    m_TextScrollOffset = 0;
    m_StatusMessage.clear();
    m_StatusIsError = false;
}

void App::toggleContextMode()
{
    m_ContextMode = m_ContextMode == ContextMode::AllThreads ? ContextMode::SameThread : ContextMode::AllThreads;
    if (m_ContextMode == ContextMode::SameThread)
        m_ThreadIndex.ensureBuilt();
}

void App::copyToClipboard(const std::string &text, const std::string &successMessage)
{
    std::string error;
    if (m_Clipboard.copy(text, &error))
    {
        setStatus(successMessage, false);
    }
    else
    {
        std::string message = "Ошибка буфера обмена";
        if (!error.empty())
            message += ": " + error;
        setStatus(message, true);
    }
}

void App::copyCurrentContext()
{
    if (!m_Navigator.hasSelection() ||
        (m_Search.state() != SearchState::AllLines && m_Search.state() != SearchState::Matches))
    {
        setStatus("Нечего копировать: нет выделенной строки", false);
        return;
    }
    const LineView selected = m_Search.lineAt(m_Navigator.selection());
    const std::vector<ContextLine> lines = m_Context.build(selected, m_ContextMode);
    if (lines.empty())
    {
        setStatus("Нечего копировать: нет выделенной строки", false);
        return;
    }
    const std::string text = CopyTextBuilder::buildCurrent(m_Document, lines);
    copyToClipboard(text, "Скопировано строк: " + std::to_string(lines.size()));
}

void App::toggleMark()
{
    if (!m_Navigator.hasSelection() ||
        (m_Search.state() != SearchState::AllLines && m_Search.state() != SearchState::Matches))
    {
        setStatus("Нечего помечать: нет выделенной строки", false);
        return;
    }
    const LineView selected = m_Search.lineAt(m_Navigator.selection());
    std::vector<ContextLine> snapshot = m_Context.build(selected, m_ContextMode);
    const bool added = m_Marks.toggle(selected, std::move(snapshot));
    if (added)
        setStatus("Группа помечена", false);
    else
        setStatus("Пометка снята", false);
}

void App::copyMarkedGroups()
{
    if (m_Marks.count() == 0)
    {
        setStatus("Нет помеченных групп", false);
        return;
    }
    const std::vector<MarkedGroup> groups = m_Marks.groupsInFileOrder();
    const std::string text = CopyTextBuilder::buildGroups(m_Document, groups);
    copyToClipboard(text, "Скопировано групп: " + std::to_string(groups.size()));
}

void App::handleNormalKey(const KeyEvent &event)
{
    if (event.key == Key::Slash || (event.key == Key::Char && event.text == "/"))
    {
        m_State = AppState::Input;
        // The last applied pattern of the history, which survives a reset and
        // a restart; an empty history gives an empty line.
        const std::optional<std::string> last = m_History.last();
        m_InputBuffer = last ? *last : std::string();
        return;
    }
    if (event.key == Key::ShiftSlash || (event.key == Key::Char && event.text == "?"))
    {
        m_State = AppState::Input;
        m_InputBuffer.clear();
        return;
    }
    if (event.key == Key::Char)
    {
        if (event.text == "q")
        {
            m_Running = false;
            return;
        }
        if (event.text == "r")
        {
            resetSearch();
            return;
        }
        if (event.text == "t")
        {
            toggleContextMode();
            return;
        }
        if (event.text == "k")
        {
            m_Navigator.moveUp();
            return;
        }
        if (event.text == "j")
        {
            m_Navigator.moveDown();
            return;
        }
        if (event.text == "g")
        {
            m_Navigator.home();
            return;
        }
        if (event.text == "G")
        {
            m_Navigator.end();
            return;
        }
        if (event.text == "n")
        {
            m_Navigator.next();
            return;
        }
        if (event.text == "N")
        {
            m_Navigator.previous();
            return;
        }
        return;
    }
    switch (event.key)
    {
    case Key::Esc:
        resetSearch();
        break;
    case Key::Up:
        m_Navigator.moveUp();
        break;
    case Key::Down:
        m_Navigator.moveDown();
        break;
    case Key::Left:
        scrollTextHorizontally(-1);
        break;
    case Key::Right:
        scrollTextHorizontally(1);
        break;
    case Key::PageUp:
        m_Navigator.pageUp(static_cast<std::int64_t>(std::max<std::uint64_t>(1, m_Navigator.viewportRows())));
        break;
    case Key::PageDown:
        m_Navigator.pageDown(static_cast<std::int64_t>(std::max<std::uint64_t>(1, m_Navigator.viewportRows())));
        break;
    case Key::Home:
        m_Navigator.home();
        break;
    case Key::End:
        m_Navigator.end();
        break;
    case Key::CtrlC:
        copyCurrentContext();
        break;
    case Key::CtrlM:
        toggleMark();
        break;
    case Key::CtrlShiftC:
        copyMarkedGroups();
        break;
    default:
        break;
    }
}

void App::handleInputKey(const KeyEvent &event)
{
    if (event.key == Key::Char || event.key == Key::Slash || event.key == Key::ShiftSlash)
    {
        m_InputBuffer += event.text;
        return;
    }
    if (event.key == Key::Backspace)
    {
        removeLastUtf8Char(m_InputBuffer);
        return;
    }
    // Up/Down browse the pattern history: the position is computed from the
    // input text alone, so editing the text starts from a new position.
    if (event.key == Key::Up)
    {
        std::string replacement;
        if (m_History.older(m_InputBuffer, replacement))
            m_InputBuffer = replacement;
        return;
    }
    if (event.key == Key::Down)
    {
        std::string replacement;
        if (m_History.newer(m_InputBuffer, replacement))
            m_InputBuffer = replacement;
        return;
    }
    if (event.key == Key::Enter || (event.key == Key::CtrlM && event.ambiguousCr))
    {
        applyInput();
        return;
    }
    if (event.key == Key::Esc)
    {
        m_State = AppState::Normal;
        m_InputBuffer.clear();
        m_Search.clearError();
        return;
    }
}

} // namespace cli
} // namespace native
} // namespace parserlog
