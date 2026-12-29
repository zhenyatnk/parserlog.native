#include <cli/TableView.hpp>

#include <algorithm>
#include <cstddef>

namespace parserlog {
namespace native {
namespace cli {

namespace {

std::size_t utf8CharLength(unsigned char c)
{
    if (c < 0x80)
        return 1;
    if ((c & 0xE0) == 0xC0)
        return 2;
    if ((c & 0xF0) == 0xE0)
        return 3;
    if ((c & 0xF8) == 0xF0)
        return 4;
    return 1;
}

int textWidth(const std::string &text)
{
    int width = 0;
    std::size_t pos = 0;
    while (pos < text.size())
    {
        const std::size_t len = std::min(utf8CharLength(static_cast<unsigned char>(text[pos])), text.size() - pos);
        pos += len;
        ++width;
    }
    return width;
}

std::string truncateText(const std::string &text, int maxWidth)
{
    if (maxWidth <= 0)
        return std::string();
    int width = 0;
    std::size_t pos = 0;
    while (pos < text.size() && width < maxWidth)
    {
        const std::size_t len = std::min(utf8CharLength(static_cast<unsigned char>(text[pos])), text.size() - pos);
        pos += len;
        ++width;
    }
    return text.substr(0, pos);
}

void appendSegment(StyledLine &line, const std::string &text, TextStyle style)
{
    if (text.empty())
        return;
    if (!line.empty() && line.back().style == style)
        line.back().text += text;
    else
        line.push_back(StyledSegment{text, style});
}

void appendPaddedCell(StyledLine &line, const std::string &text, int width, bool alignRight, TextStyle style)
{
    if (width <= 0)
        return;
    std::string visible = truncateText(text, width);
    const int visibleWidth = textWidth(visible);
    const int padding = width - visibleWidth;
    if (alignRight)
    {
        appendSegment(line, std::string(static_cast<std::size_t>(padding), ' '), style);
        appendSegment(line, visible, style);
    }
    else
    {
        appendSegment(line, visible, style);
        appendSegment(line, std::string(static_cast<std::size_t>(padding), ' '), style);
    }
}

int estimateTimeWidth(const std::string &format)
{
    int width = 0;
    for (std::size_t i = 0; i < format.size(); ++i)
    {
        if (format[i] != '%')
        {
            ++width;
            continue;
        }
        if (i + 1 >= format.size())
        {
            ++width;
            break;
        }
        const char spec = format[++i];
        switch (spec)
        {
        case 'H':
        case 'I':
        case 'M':
        case 'S':
        case 'm':
        case 'd':
        case 'y':
        case 'p':
            width += 2;
            break;
        case 'Y':
            width += 4;
            break;
        case 'T':
            width += 8;
            break;
        case '%':
            width += 1;
            break;
        default:
            width += 2;
            break;
        }
    }
    return std::max(8, width);
}

StyledLine highlightedText(const std::string &text, const std::vector<MatchSpan> &spans, TextStyle baseStyle,
                           TextStyle highlightStyle)
{
    StyledLine result;
    std::size_t position = 0;
    for (const MatchSpan &span : spans)
    {
        if (span.offset > text.size())
            break;
        const std::size_t start = span.offset;
        const std::size_t end = std::min(text.size(), span.offset + span.length);
        if (end <= start)
            continue;
        if (start > position)
            appendSegment(result, text.substr(position, start - position), baseStyle);
        const std::size_t from = std::max(start, position);
        if (end > from)
            appendSegment(result, text.substr(from, end - from), highlightStyle);
        position = std::max(position, end);
    }
    if (position < text.size())
        appendSegment(result, text.substr(position), baseStyle);
    return result;
}

std::vector<MatchSpan> localSpansFor(const std::vector<MatchSpan> &rawSpans, std::size_t rawStart,
                                     std::size_t rawLength, std::size_t displayedLength)
{
    std::vector<MatchSpan> result;
    if (rawLength == 0 || displayedLength == 0)
        return result;
    const std::size_t rawEnd = rawStart + rawLength;
    for (const MatchSpan &span : rawSpans)
    {
        const std::size_t spanStart = span.offset;
        const std::size_t spanEnd = span.offset + span.length;
        const std::size_t from = std::max(spanStart, rawStart);
        const std::size_t to = std::min(spanEnd, rawEnd);
        if (to <= from)
            continue;
        const std::size_t localStart = from - rawStart;
        std::size_t localEnd = to - rawStart;
        if (localStart >= displayedLength)
            continue;
        if (localEnd > displayedLength)
            localEnd = displayedLength;
        if (localEnd <= localStart)
            continue;
        MatchSpan local;
        local.offset = localStart;
        local.length = localEnd - localStart;
        result.push_back(local);
    }
    return result;
}

std::vector<MatchSpan> rawSpansFor(const SearchMatcher *matcher, const std::string &rawLine)
{
    if (!matcher || matcher->isEmpty())
        return std::vector<MatchSpan>();
    return matcher->findMatchSpans(rawLine.data(), rawLine.size());
}

void appendStyledCell(StyledLine &line, const StyledLine &cell, int width, bool alignRight, TextStyle padStyle)
{
    if (width <= 0)
        return;
    const StyledLine visible = TableView::truncateLine(cell, width);
    const int visibleWidth = textWidth(TableView::plainText(visible));
    const int padding = std::max(0, width - visibleWidth);
    if (alignRight)
        appendSegment(line, std::string(static_cast<std::size_t>(padding), ' '), padStyle);
    for (const auto &segment : visible)
        appendSegment(line, segment.text, segment.style);
    if (!alignRight)
        appendSegment(line, std::string(static_cast<std::size_t>(padding), ' '), padStyle);
}

} // namespace

std::vector<int> TableLayout::columnWidths() const
{
    std::vector<int> widths;
    if (hasMarkColumn)
        widths.push_back(markWidth);
    widths.push_back(numberWidth);
    widths.push_back(timeWidth);
    widths.push_back(threadWidth);
    widths.push_back(typeWidth);
    widths.push_back(componentWidth);
    widths.push_back(textWidth);
    return widths;
}

TableView::TableView(const LogDocument &document)
    : m_Document(document), m_Formatter(document)
{
}

TableLayout TableView::layoutFor(int terminalWidth, bool showMarkColumn) const
{
    TableLayout layout;
    layout.width = std::max(1, terminalWidth);
    layout.hasMarkColumn = showMarkColumn;
    layout.markWidth = showMarkColumn ? 1 : 0;

    const std::uint64_t totalLines = std::max<std::uint64_t>(1, m_Document.physicalLineCount());
    int numberWidth = static_cast<int>(std::to_string(totalLines).size());
    numberWidth = std::max(2, std::min(20, numberWidth));
    layout.numberWidth = numberWidth;
    layout.timeWidth = estimateTimeWidth(m_Document.config().timeFormat);
    layout.threadWidth = std::max(6, std::min(16, static_cast<int>(m_Document.config().threadPrefix.size()) + 8));
    layout.typeWidth = 8;
    layout.componentWidth = 10;

    layout.columnCount = showMarkColumn ? 7 : 6;
    const int separators = layout.columnCount - 1;
    int fixed = layout.markWidth + layout.numberWidth + layout.timeWidth + layout.threadWidth +
                layout.typeWidth + layout.componentWidth;

    auto shrink = [&](int &column, int minimum) {
        while (fixed + separators > layout.width && column > minimum)
        {
            --column;
            --fixed;
        }
    };
    shrink(layout.componentWidth, 0);
    shrink(layout.typeWidth, 0);
    shrink(layout.threadWidth, 0);
    shrink(layout.timeWidth, 0);
    shrink(layout.numberWidth, 1);
    shrink(layout.markWidth, 0);
    layout.textWidth = std::max(0, layout.width - fixed - separators);
    return layout;
}

StyledLine TableView::formatRow(const LineView &line, const TableLayout &layout, bool selected, bool marked,
                                const SearchMatcher *matcher, int textScrollOffset) const
{
    LineCells cells = m_Formatter.cellsFor(line);

    // Match spans are computed against the raw line and intersected with each
    // cell's raw range, so matches in parsed columns and across raw control
    // characters (replaced by spaces only for display) stay highlighted.
    std::vector<MatchSpan> rawSpans;
    if (matcher && !matcher->isEmpty())
    {
        if (cells.formatted)
        {
            const std::string rawLine = m_Document.rawText(line);
            rawSpans = rawSpansFor(matcher, rawLine);
        }
        else
        {
            rawSpans = rawSpansFor(matcher, cells.text);
        }
    }

    const std::vector<MatchSpan> timeSpans =
        localSpansFor(rawSpans, cells.timeRawOffset, cells.timeRawLength, cells.time.size());
    const std::vector<MatchSpan> threadSpans =
        localSpansFor(rawSpans, cells.threadRawOffset, cells.threadRawLength, cells.thread.size());
    const std::vector<MatchSpan> typeSpans =
        localSpansFor(rawSpans, cells.typeRawOffset, cells.typeRawLength, cells.type.size());
    const std::vector<MatchSpan> componentSpans =
        localSpansFor(rawSpans, cells.componentRawOffset, cells.componentRawLength, cells.component.size());
    const std::vector<MatchSpan> textSpans =
        cells.formatted ? localSpansFor(rawSpans, cells.textRawOffset, cells.textRawLength, cells.text.size()) : rawSpans;

    sanitizeInPlace(cells.time);
    sanitizeInPlace(cells.thread);
    sanitizeInPlace(cells.type);
    sanitizeInPlace(cells.component);
    sanitizeInPlace(cells.text);

    const TextStyle baseStyle = selected ? TextStyle::Selected : TextStyle::Normal;
    const TextStyle highlightStyle = selected ? TextStyle::SelectedHighlight : TextStyle::Highlight;

    StyledLine row;
    int columnIndex = 0;
    const int columnCount = layout.columnCount;
    auto addSeparator = [&]() {
        if (columnIndex + 1 < columnCount)
            appendSegment(row, " ", baseStyle);
        ++columnIndex;
    };

    if (layout.hasMarkColumn)
    {
        const TextStyle markerStyle = marked ? TextStyle::Mark : baseStyle;
        appendPaddedCell(row, marked ? "*" : " ", layout.markWidth, false, markerStyle);
        addSeparator();
    }
    appendPaddedCell(row, std::to_string(line.lineNumber), layout.numberWidth, true, baseStyle);
    addSeparator();
    appendStyledCell(row, highlightedText(cells.time, timeSpans, baseStyle, highlightStyle), layout.timeWidth, false,
                     baseStyle);
    addSeparator();
    appendStyledCell(row, highlightedText(cells.thread, threadSpans, baseStyle, highlightStyle), layout.threadWidth,
                     false, baseStyle);
    addSeparator();
    appendStyledCell(row, highlightedText(cells.type, typeSpans, baseStyle, highlightStyle), layout.typeWidth, false,
                     baseStyle);
    addSeparator();
    appendStyledCell(row, highlightedText(cells.component, componentSpans, baseStyle, highlightStyle),
                     layout.componentWidth, false, baseStyle);
    addSeparator();

    // Text column with lazy match spans and truncation that keeps styles.
    const StyledLine textSegments = highlightedText(cells.text, textSpans, baseStyle, highlightStyle);
    StyledLine visibleText = textScrollOffset > 0
                                 ? sliceLine(textSegments, textScrollOffset, layout.textWidth)
                                 : truncateLine(textSegments, layout.textWidth);
    const int visibleWidth = textWidth(plainText(visibleText));
    const int padding = std::max(0, layout.textWidth - visibleWidth);
    if (padding > 0)
        appendSegment(visibleText, std::string(static_cast<std::size_t>(padding), ' '), baseStyle);
    for (const auto &segment : visibleText)
        appendSegment(row, segment.text, segment.style);
    ++columnIndex;

    return truncateLine(row, layout.width);
}

int TableView::textColumnWidth(const LineView &line) const
{
    LineCells cells = m_Formatter.cellsFor(line);
    sanitizeInPlace(cells.text);
    return textWidth(cells.text);
}

std::string TableView::plainText(const StyledLine &line)
{
    std::string text;
    for (const auto &segment : line)
        text += segment.text;
    return text;
}

StyledLine TableView::styledText(const std::string &text, TextStyle style, int maxWidth)
{
    StyledLine line;
    if (maxWidth <= 0)
        return line;
    appendSegment(line, truncateText(text, maxWidth), style);
    return line;
}

StyledLine TableView::paddedText(const std::string &text, char fill, TextStyle style, int width)
{
    StyledLine line;
    if (width <= 0)
        return line;
    const std::string visible = truncateText(text, width);
    const int used = textWidth(visible);
    appendSegment(line, visible, style);
    if (width - used >= 2)
    {
        appendSegment(line, " ", style);
        appendSegment(line, std::string(static_cast<std::size_t>(width - used - 1), fill), style);
    }
    return line;
}

StyledLine TableView::truncateLine(const StyledLine &line, int maxWidth)
{
    StyledLine result;
    if (maxWidth <= 0)
        return result;
    int used = 0;
    for (const auto &segment : line)
    {
        if (used >= maxWidth)
            break;
        std::string remaining;
        std::size_t pos = 0;
        int width = 0;
        while (pos < segment.text.size() && used + width < maxWidth)
        {
            const std::size_t len = std::min(utf8CharLength(static_cast<unsigned char>(segment.text[pos])),
                                             segment.text.size() - pos);
            remaining.append(segment.text, pos, len);
            pos += len;
            ++width;
        }
        if (!remaining.empty())
            appendSegment(result, remaining, segment.style);
        used += width;
    }
    return result;
}

StyledLine TableView::sliceLine(const StyledLine &line, int startColumn, int maxWidth)
{
    StyledLine result;
    if (maxWidth <= 0)
        return result;
    int skipped = 0;
    int used = 0;
    for (const auto &segment : line)
    {
        if (used >= maxWidth)
            break;
        std::string remaining;
        std::size_t pos = 0;
        while (pos < segment.text.size() && used < maxWidth)
        {
            const std::size_t len = std::min(utf8CharLength(static_cast<unsigned char>(segment.text[pos])),
                                             segment.text.size() - pos);
            if (skipped < startColumn)
            {
                ++skipped;
                pos += len;
                continue;
            }
            remaining.append(segment.text, pos, len);
            pos += len;
            ++used;
        }
        if (!remaining.empty())
            appendSegment(result, remaining, segment.style);
    }
    return result;
}

void TableView::sanitizeInPlace(std::string &text)
{
    for (char &c : text)
    {
        const unsigned char uc = static_cast<unsigned char>(c);
        if (uc < 0x20 || uc == 0x7F)
            c = ' ';
    }
}

} // namespace cli
} // namespace native
} // namespace parserlog
