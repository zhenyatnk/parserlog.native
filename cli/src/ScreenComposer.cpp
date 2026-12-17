#include <cli/ScreenComposer.hpp>

#include <algorithm>

namespace parserlog {
namespace native {
namespace cli {

namespace {

void appendText(StyledLine &line, const std::string &text, TextStyle style)
{
    if (!text.empty())
        line.push_back(StyledSegment{text, style});
}

const char *modeLabel(ContextMode mode)
{
    return mode == ContextMode::SameThread ? "только поток выделенной строки" : "все потоки";
}

} // namespace

ScreenComposer::ScreenComposer(const LogDocument &document, SearchController &search, ContextBuilder &context,
                               Navigator &navigator, const GroupMarks &marks)
    : m_Document(document), m_Search(search), m_Context(context), m_Navigator(navigator), m_Marks(marks),
      m_TableView(document)
{
}

StyledLine ScreenComposer::buildFooter(const ScreenOptions &options, int width) const
{
    StyledLine footer;
    const std::string modeText = std::string("  Режим: ") + modeLabel(options.contextMode);
    if (options.inputMode)
    {
        appendText(footer, "/" + options.inputBuffer, TextStyle::Normal);
        appendText(footer, modeText, TextStyle::Status);
        if (!m_Search.error().empty())
            appendText(footer, "  " + m_Search.error(), TextStyle::Error);
        if (!options.statusMessage.empty())
            appendText(footer, "  " + options.statusMessage, options.statusIsError ? TextStyle::Error : TextStyle::Status);
    }
    else
    {
        if (m_Search.state() == SearchState::None)
        {
            appendText(footer, "Введите / для поиска, q — выход", TextStyle::Normal);
        }
        else if (m_Search.pattern().empty())
        {
            appendText(footer, "Поиск: (пустой шаблон)", TextStyle::Normal);
        }
        else
        {
            appendText(footer, "Поиск: " + m_Search.pattern(), TextStyle::Normal);
        }
        appendText(footer, modeText, TextStyle::Status);
        if (!m_Search.error().empty())
            appendText(footer, "  " + m_Search.error(), TextStyle::Error);
        if (!options.statusMessage.empty())
            appendText(footer, "  " + options.statusMessage, options.statusIsError ? TextStyle::Error : TextStyle::Status);
    }
    return TableView::truncateLine(footer, width);
}

ScreenFrame ScreenComposer::compose(const ScreenOptions &options)
{
    ScreenFrame frame;
    frame.width = std::max(1, options.width);
    frame.height = std::max(1, options.height);
    const int width = frame.width;
    const int height = frame.height;

    StyledLine footer = buildFooter(options, width);
    if (height == 1)
    {
        frame.textScrollOffset = std::max(0, options.textScrollOffset);
        frame.maxTextScrollOffset = frame.textScrollOffset;
        frame.lines.push_back(footer);
        return frame;
    }

    const int bodyRows = height - 1;
    const SearchState state = m_Search.state();
    const bool hasResultsState = state == SearchState::AllLines || state == SearchState::Matches;
    const bool hasSelection = hasResultsState && m_Navigator.hasSelection();

    // Before a search is applied (None) the screen contains no file data,
    // no headers and no messages: only blank areas and the search/hint line.
    if (state == SearchState::None)
    {
        frame.textScrollOffset = std::max(0, options.textScrollOffset);
        frame.maxTextScrollOffset = frame.textScrollOffset;
        for (int row = 0; row < bodyRows; ++row)
            frame.lines.push_back(StyledLine());
        frame.lines.push_back(footer);
        return frame;
    }

    LineView selectedLine;
    if (hasSelection)
        selectedLine = m_Search.lineAt(m_Navigator.selection());
    const bool contextActive = hasSelection && m_Document.isOpen();
    const bool emptyResults = state == SearchState::AllLines && m_Search.count() == 0;
    const bool emptyFile = emptyResults && m_Document.physicalLineCount() == 0;
    const bool emptyMessage = state == SearchState::Empty || emptyResults;
    const bool bottomList = hasSelection;

    int topAlloc = 0;
    int bottomAlloc = 0;
    int topHeaderRows = 0;
    int topContentCapacity = 0;
    int bottomHeaderRows = 0;
    int bottomContentCapacity = 0;
    if (contextActive)
    {
        // The lower area reserves its header and 11 result rows. When the
        // terminal is too short, shrink it only enough to keep the search
        // line and the selected context row visible; headers are dropped
        // before content rows so both selected rows stay visible.
        const int minimumTop = 1;
        const int desiredBottom = 12;
        if (bodyRows >= desiredBottom + minimumTop)
            bottomAlloc = desiredBottom;
        else
            bottomAlloc = std::max(0, bodyRows - minimumTop);
        topAlloc = bodyRows - bottomAlloc;
        topHeaderRows = topAlloc >= 2 ? 1 : 0;
        topContentCapacity = std::max(0, topAlloc - topHeaderRows);
        bottomHeaderRows = bottomAlloc >= 2 ? 1 : 0;
        bottomContentCapacity = std::max(0, bottomAlloc - bottomHeaderRows);
    }
    else
    {
        bottomAlloc = std::min(12, bodyRows);
        topAlloc = bodyRows - bottomAlloc;
        bottomHeaderRows = bottomAlloc >= 2 ? 1 : 0;
        bottomContentCapacity = std::max(0, bottomAlloc - bottomHeaderRows);
    }

    std::vector<ContextLine> contextLines;
    if (contextActive)
        contextLines = m_Context.buildWindow(selectedLine, options.contextMode, topContentCapacity);

    int topStart = 0;
    int topEnd = 0;
    if (topContentCapacity > 0 && !contextLines.empty())
    {
        int selectedIndex = 0;
        for (std::size_t i = 0; i < contextLines.size(); ++i)
        {
            if (contextLines[i].selected)
            {
                selectedIndex = static_cast<int>(i);
                break;
            }
        }
        const int total = static_cast<int>(contextLines.size());
        const int rows = std::min(total, topContentCapacity);
        topStart = selectedIndex - rows / 2;
        topStart = std::max(0, std::min(topStart, std::max(0, total - rows)));
        topEnd = std::min(total, topStart + rows);
    }

    if (hasResultsState)
        m_Navigator.setViewportRows(static_cast<std::uint64_t>(bottomContentCapacity));
    else
        m_Navigator.setViewportRows(0);

    std::uint64_t bottomScroll = 0;
    std::uint64_t bottomEnd = 0;
    const bool bottomHasRows = bottomContentCapacity > 0 && bottomList;
    if (bottomHasRows)
    {
        m_Navigator.ensureVisible();
        bottomScroll = m_Navigator.scrollOffset();
        bottomEnd = std::min(m_Search.count(), bottomScroll + static_cast<std::uint64_t>(bottomContentCapacity));
    }

    const TableLayout topLayout = m_TableView.layoutFor(width, false);
    const TableLayout bottomLayout = m_TableView.layoutFor(width, true);

    int maxTextOffset = 0;
    if (topLayout.textWidth > 0 && topEnd > topStart)
    {
        for (int i = topStart; i < topEnd; ++i)
        {
            const int textColumns = m_TableView.textColumnWidth(contextLines[static_cast<std::size_t>(i)].line);
            maxTextOffset = std::max(maxTextOffset, std::max(0, textColumns - topLayout.textWidth));
        }
    }
    if (bottomLayout.textWidth > 0 && bottomHasRows)
    {
        for (std::uint64_t index = bottomScroll; index < bottomEnd; ++index)
        {
            const int textColumns = m_TableView.textColumnWidth(m_Search.lineAt(index));
            maxTextOffset = std::max(maxTextOffset, std::max(0, textColumns - bottomLayout.textWidth));
        }
    }
    const int effectiveOffset = std::clamp(options.textScrollOffset, 0, maxTextOffset);
    frame.textScrollOffset = effectiveOffset;
    frame.maxTextScrollOffset = maxTextOffset;

    // Upper area: occupies every row remaining above the lower area.
    std::size_t topRows = 0;
    if (topHeaderRows > 0 && contextActive)
    {
        std::string header = std::string("Контекст (") + modeLabel(options.contextMode) + ")";
        if (m_Marks.isMarked(selectedLine))
            header += " *";
        frame.lines.push_back(TableView::truncateLine(TableView::styledText(header, TextStyle::Header, width), width));
        ++topRows;
    }
    if (topEnd > topStart)
    {
        for (int i = topStart; i < topEnd; ++i)
        {
            frame.lines.push_back(m_TableView.formatRow(contextLines[static_cast<std::size_t>(i)].line, topLayout,
                                                        contextLines[static_cast<std::size_t>(i)].selected, false,
                                                        m_Search.activeMatcher(), effectiveOffset));
            ++topRows;
        }
    }
    while (static_cast<int>(topRows) < topAlloc)
    {
        frame.lines.push_back(StyledLine());
        ++topRows;
    }

    // Lower area: header plus its allocated table rows, anchored directly
    // above the search line.
    if (bottomHeaderRows > 0)
    {
        std::string header = "Найдено: " + std::to_string(m_Search.count());
        frame.lines.push_back(TableView::truncateLine(TableView::styledText(header, TextStyle::Header, width), width));
    }
    int bottomRows = 0;
    if (bottomContentCapacity > 0)
    {
        if (emptyMessage)
        {
            frame.lines.push_back(
                TableView::styledText(emptyFile ? "Файл пуст" : "Нет совпадений", TextStyle::Normal, width));
            ++bottomRows;
        }
        else if (bottomHasRows)
        {
            for (int row = 0; row < bottomContentCapacity; ++row)
            {
                const std::uint64_t index = bottomScroll + static_cast<std::uint64_t>(row);
                if (index < bottomEnd)
                {
                    const LineView line = m_Search.lineAt(index);
                    const bool selected = index == m_Navigator.selection();
                    const bool marked = m_Marks.isMarked(line);
                    frame.lines.push_back(m_TableView.formatRow(line, bottomLayout, selected, marked,
                                                                m_Search.activeMatcher(), effectiveOffset));
                }
                else
                {
                    frame.lines.push_back(StyledLine());
                }
                ++bottomRows;
            }
        }
        while (bottomRows < bottomContentCapacity)
        {
            frame.lines.push_back(StyledLine());
            ++bottomRows;
        }
    }

    while (static_cast<int>(frame.lines.size()) < height - 1)
        frame.lines.push_back(StyledLine());
    if (static_cast<int>(frame.lines.size()) > height - 1)
        frame.lines.resize(static_cast<std::size_t>(height - 1));
    frame.lines.push_back(footer);
    return frame;
}

} // namespace cli
} // namespace native
} // namespace parserlog
