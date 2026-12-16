#include <cli/LogFormatParser.hpp>

#include <cctype>
#include <cstring>
#include <limits>

namespace parserlog {
namespace native {
namespace cli {

namespace {

struct Cursor
{
    const char *data = nullptr;
    std::size_t length = 0;
    const std::string &separator;
    std::size_t pos = 0;
    bool valid = true;

    bool next(std::string_view &token)
    {
        if (!valid)
            return false;
        if (separator.empty())
            return false;
        const std::size_t start = pos;
        std::size_t found = std::string::npos;
        if (length >= separator.size())
        {
            for (std::size_t i = pos; i + separator.size() <= length; ++i)
            {
                if (std::memcmp(data + i, separator.data(), separator.size()) == 0)
                {
                    found = i;
                    break;
                }
            }
        }
        if (found == std::string::npos)
        {
            token = std::string_view(data + start, length - start);
            pos = length;
            valid = false;
            return true;
        }
        token = std::string_view(data + start, found - start);
        pos = found + separator.size();
        // A separator at the very end still yields one trailing empty token.
        if (pos > length)
            pos = length;
        return true;
    }

    std::size_t remainingTokens() const
    {
        if (!valid)
            return 0;
        std::size_t count = 1;
        std::size_t p = pos;
        while (p < length)
        {
            std::size_t found = std::string::npos;
            for (std::size_t i = p; i + separator.size() <= length; ++i)
            {
                if (std::memcmp(data + i, separator.data(), separator.size()) == 0)
                {
                    found = i;
                    break;
                }
            }
            if (found == std::string::npos)
                break;
            ++count;
            p = found + separator.size();
            if (p > length)
                break;
        }
        return count;
    }

    std::string_view rest() const
    {
        if (!valid)
            return std::string_view();
        return std::string_view(data + pos, length - pos);
    }
};

bool isDigit(char c)
{
    return c >= '0' && c <= '9';
}

int digitValue(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'z')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'Z')
        return c - 'A' + 10;
    return -1;
}

bool readNumber(std::string_view text, std::size_t &pos, int minDigits, int maxDigits, int &out)
{
    if (pos >= text.size())
        return false;
    int value = 0;
    int count = 0;
    while (pos < text.size() && count < maxDigits && isDigit(text[pos]))
    {
        value = value * 10 + (text[pos] - '0');
        ++pos;
        ++count;
    }
    if (count < minDigits)
        return false;
    out = value;
    return true;
}

} // namespace

LogFormatParser::LogFormatParser(const FormatConfig &config)
    : m_Config(config)
{
}

bool LogFormatParser::parseTimeField(std::string_view token, tm &out, std::string_view &display) const
{
    tm parsed = {};
    const std::string &format = m_Config.timeFormat;
    std::size_t fpos = 0;
    std::size_t tpos = 0;
    bool sawHour12 = false;
    while (fpos < format.size())
    {
        const char fc = format[fpos++];
        if (fc != '%')
        {
            if (tpos >= token.size() || token[tpos] != fc)
                return false;
            ++tpos;
            continue;
        }
        if (fpos >= format.size())
            return false;
        const char spec = format[fpos++];
        int value = 0;
        switch (spec)
        {
        case '%':
            if (tpos >= token.size() || token[tpos] != '%')
                return false;
            ++tpos;
            break;
        case 'H':
            if (!readNumber(token, tpos, 1, 2, value) || value > 23)
                return false;
            parsed.tm_hour = value;
            break;
        case 'I':
            if (!readNumber(token, tpos, 1, 2, value) || value < 1 || value > 12)
                return false;
            parsed.tm_hour = value;
            sawHour12 = true;
            break;
        case 'M':
            if (!readNumber(token, tpos, 1, 2, value) || value > 59)
                return false;
            parsed.tm_min = value;
            break;
        case 'S':
            if (!readNumber(token, tpos, 1, 2, value) || value > 60)
                return false;
            parsed.tm_sec = value;
            break;
        case 'y':
            if (!readNumber(token, tpos, 2, 2, value))
                return false;
            parsed.tm_year = value;
            break;
        case 'Y':
            if (!readNumber(token, tpos, 1, 4, value))
                return false;
            parsed.tm_year = value - 1900;
            break;
        case 'm':
            if (!readNumber(token, tpos, 1, 2, value) || value < 1 || value > 12)
                return false;
            parsed.tm_mon = value - 1;
            break;
        case 'd':
            if (!readNumber(token, tpos, 1, 2, value) || value < 1 || value > 31)
                return false;
            parsed.tm_mday = value;
            break;
        case 'p':
        {
            if (tpos + 2 > token.size())
                return false;
            const char a = static_cast<char>(std::toupper(static_cast<unsigned char>(token[tpos])));
            const char b = static_cast<char>(std::toupper(static_cast<unsigned char>(token[tpos + 1])));
            if (!((a == 'A' && b == 'M') || (a == 'P' && b == 'M')))
                return false;
            if (sawHour12)
            {
                if (a == 'P' && parsed.tm_hour < 12)
                    parsed.tm_hour = (parsed.tm_hour == 12 ? 12 : parsed.tm_hour + 12);
                else if (a == 'A' && parsed.tm_hour == 12)
                    parsed.tm_hour = 0;
            }
            tpos += 2;
            break;
        }
        case 'T':
        {
            int h = 0, m = 0, s = 0;
            if (!readNumber(token, tpos, 1, 2, h) || h > 23)
                return false;
            if (tpos >= token.size() || token[tpos] != ':')
                return false;
            ++tpos;
            if (!readNumber(token, tpos, 1, 2, m) || m > 59)
                return false;
            if (tpos >= token.size() || token[tpos] != ':')
                return false;
            ++tpos;
            if (!readNumber(token, tpos, 1, 2, s) || s > 60)
                return false;
            parsed.tm_hour = h;
            parsed.tm_min = m;
            parsed.tm_sec = s;
            break;
        }
        default:
            return false;
        }
    }
    const std::size_t displayEnd = tpos;
    // Fractional seconds (or other sub-second suffix) after the matched time are ignored.
    if (tpos < token.size())
    {
        if (token[tpos] != '.' && token[tpos] != ',')
            return false;
        ++tpos;
        while (tpos < token.size() && isDigit(token[tpos]))
            ++tpos;
        if (tpos != token.size())
            return false;
    }
    out = parsed;
    display = token.substr(0, displayEnd);
    return true;
}

bool LogFormatParser::parseThreadField(std::string_view token, uint64_t &out) const
{
    if (token.size() < m_Config.threadPrefix.size())
        return false;
    if (!m_Config.threadPrefix.empty() &&
        token.substr(0, m_Config.threadPrefix.size()) != m_Config.threadPrefix)
        return false;
    const std::size_t start = m_Config.threadPrefix.size();
    if (start >= token.size())
        return false;
    uint64_t value = 0;
    const int base = m_Config.threadBase;
    for (std::size_t i = start; i < token.size(); ++i)
    {
        const int digit = digitValue(token[i]);
        if (digit < 0 || digit >= base)
            return false;
        if (value > (std::numeric_limits<uint64_t>::max() - static_cast<uint64_t>(digit)) / static_cast<uint64_t>(base))
            return false;
        value = value * static_cast<uint64_t>(base) + static_cast<uint64_t>(digit);
    }
    out = value;
    return true;
}

ParsedLine LogFormatParser::parse(const char *data, std::size_t length) const
{
    ParsedLine result;
    if (!data || length == 0)
        return result;

    Cursor cursor{data, length, m_Config.separator};

    const std::size_t totalFields = m_Config.fields.size();
    const bool hasMessage = !m_Config.fields.empty() && m_Config.fields.back().role == FieldRole::Message;
    const std::size_t nonMessageFields = hasMessage ? totalFields - 1 : totalFields;

    for (std::size_t i = 0; i < nonMessageFields; ++i)
    {
        const FieldSpec &spec = m_Config.fields[i];
        std::size_t requiredAfter = hasMessage ? 1 : 0;
        for (std::size_t j = i + 1; j < nonMessageFields; ++j)
        {
            if (!m_Config.fields[j].optional)
                ++requiredAfter;
        }

        bool consume = true;
        if (spec.optional)
        {
            const std::size_t available = cursor.remainingTokens();
            const bool componentBeforeMessage =
                hasMessage && spec.role == FieldRole::Component && i + 1 == nonMessageFields;
            if (componentBeforeMessage)
            {
                // With time, thread, type, optional component, message the fourth
                // token is treated as the component; the message may be empty.
                consume = available >= 1;
            }
            else if (available <= requiredAfter)
            {
                consume = false;
            }
        }

        std::string_view token;
        if (!consume)
        {
            // Optional field is omitted.
            if (spec.role == FieldRole::Component)
                result.component = std::string_view();
            continue;
        }

        if (!cursor.next(token))
            return result;

        switch (spec.role)
        {
        case FieldRole::Time:
            if (!parseTimeField(token, result.time, result.timeText))
                return result;
            result.hasTime = true;
            break;
        case FieldRole::Thread:
            if (!parseThreadField(token, result.threadId))
                return result;
            result.hasThread = true;
            break;
        case FieldRole::Type:
            result.type = token;
            break;
        case FieldRole::Component:
            result.component = token;
            break;
        case FieldRole::Message:
            break;
        }
    }

    if (hasMessage)
    {
        if (cursor.valid)
            result.message = cursor.rest();
    }

    if (!result.hasTime || !result.hasThread)
        return result;
    result.formatted = true;
    return result;
}

bool LogFormatParser::tryParseThread(const char *data, std::size_t length, uint64_t &threadId) const
{
    const ParsedLine parsed = parse(data, length);
    if (!parsed.formatted)
        return false;
    threadId = parsed.threadId;
    return true;
}

} // namespace cli
} // namespace native
} // namespace parserlog
