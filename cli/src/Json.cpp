#include <cli/Json.hpp>

#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <sstream>

namespace parserlog {
namespace native {
namespace cli {
namespace json {

namespace {

class Parser
{
public:
    explicit Parser(const std::string &text)
        : m_Text(text)
    {
    }

    Value parseDocument()
    {
        skipWhitespace();
        if (m_Pos >= m_Text.size())
            fail("empty JSON document");
        Value value = parseValue(0);
        skipWhitespace();
        if (m_Pos != m_Text.size())
            fail("unexpected trailing characters after JSON value");
        return value;
    }

private:
    const std::string &m_Text;
    std::size_t m_Pos = 0;

    [[noreturn]] void fail(const std::string &message) const
    {
        throw JsonError(message + " at offset " + std::to_string(m_Pos), m_Pos);
    }

    void skipWhitespace()
    {
        while (m_Pos < m_Text.size())
        {
            const char c = m_Text[m_Pos];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
                ++m_Pos;
            else
                break;
        }
    }

    char peek() const
    {
        if (m_Pos >= m_Text.size())
            fail("unexpected end of JSON");
        return m_Text[m_Pos];
    }

    char get()
    {
        const char c = peek();
        ++m_Pos;
        return c;
    }

    void expectLiteral(const char *literal)
    {
        for (const char *p = literal; *p; ++p)
        {
            if (get() != *p)
                fail("invalid JSON literal");
        }
    }

    Value parseValue(int depth)
    {
        if (depth > 64)
            fail("JSON nesting is too deep");
        skipWhitespace();
        const char c = peek();
        switch (c)
        {
        case '{':
            return parseObject(depth);
        case '[':
            return parseArray(depth);
        case '"':
        {
            Value value;
            value.type = Value::Type::String;
            value.string = parseString();
            return value;
        }
        case 't':
        {
            expectLiteral("true");
            Value value;
            value.type = Value::Type::Bool;
            value.boolean = true;
            return value;
        }
        case 'f':
        {
            expectLiteral("false");
            Value value;
            value.type = Value::Type::Bool;
            value.boolean = false;
            return value;
        }
        case 'n':
        {
            expectLiteral("null");
            return Value();
        }
        default:
            if (c == '-' || (c >= '0' && c <= '9'))
                return parseNumber();
            fail("invalid JSON value");
        }
    }

    Value parseObject(int depth)
    {
        Value value;
        value.type = Value::Type::Object;
        get(); // '{'
        skipWhitespace();
        if (peek() == '}')
        {
            get();
            return value;
        }
        for (;;)
        {
            skipWhitespace();
            if (peek() != '"')
                fail("expected object key string");
            const std::string key = parseString();
            for (const auto &item : value.object)
            {
                if (item.first == key)
                    fail("duplicate object key '" + key + "'");
            }
            skipWhitespace();
            if (get() != ':')
                fail("expected ':' after object key");
            skipWhitespace();
            Value member = parseValue(depth + 1);
            value.object.emplace_back(key, std::move(member));
            skipWhitespace();
            const char c = get();
            if (c == '}')
                break;
            if (c != ',')
                fail("expected ',' or '}' in object");
        }
        return value;
    }

    Value parseArray(int depth)
    {
        Value value;
        value.type = Value::Type::Array;
        get(); // '['
        skipWhitespace();
        if (peek() == ']')
        {
            get();
            return value;
        }
        for (;;)
        {
            skipWhitespace();
            value.array.push_back(parseValue(depth + 1));
            skipWhitespace();
            const char c = get();
            if (c == ']')
                break;
            if (c != ',')
                fail("expected ',' or ']' in array");
        }
        return value;
    }

    unsigned parseHex4()
    {
        unsigned result = 0;
        for (int i = 0; i < 4; ++i)
        {
            if (m_Pos >= m_Text.size())
                fail("unterminated unicode escape");
            const char c = m_Text[m_Pos++];
            result <<= 4;
            if (c >= '0' && c <= '9')
                result |= static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f')
                result |= static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                result |= static_cast<unsigned>(c - 'A' + 10);
            else
                fail("invalid hex digit in unicode escape");
        }
        return result;
    }

    static void appendUtf8(std::string &out, unsigned codePoint)
    {
        if (codePoint <= 0x7F)
        {
            out.push_back(static_cast<char>(codePoint));
        }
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
    }

    std::string parseString()
    {
        if (get() != '"')
            fail("expected string");
        std::string result;
        for (;;)
        {
            if (m_Pos >= m_Text.size())
                fail("unterminated string");
            const unsigned char c = static_cast<unsigned char>(m_Text[m_Pos++]);
            if (c == '"')
                break;
            if (c < 0x20)
                fail("unescaped control character in string");
            if (c != '\\')
            {
                result.push_back(static_cast<char>(c));
                continue;
            }
            if (m_Pos >= m_Text.size())
                fail("unterminated escape sequence");
            const char esc = m_Text[m_Pos++];
            switch (esc)
            {
            case '"': result.push_back('"'); break;
            case '\\': result.push_back('\\'); break;
            case '/': result.push_back('/'); break;
            case 'b': result.push_back('\b'); break;
            case 'f': result.push_back('\f'); break;
            case 'n': result.push_back('\n'); break;
            case 'r': result.push_back('\r'); break;
            case 't': result.push_back('\t'); break;
            case 'u':
            {
                unsigned codePoint = parseHex4();
                if (codePoint >= 0xD800 && codePoint <= 0xDBFF)
                {
                    if (m_Pos + 2 > m_Text.size() || m_Text[m_Pos] != '\\' || m_Text[m_Pos + 1] != 'u')
                        fail("unpaired high surrogate in unicode escape");
                    m_Pos += 2;
                    const unsigned low = parseHex4();
                    if (low < 0xDC00 || low > 0xDFFF)
                        fail("invalid low surrogate in unicode escape");
                    codePoint = 0x10000 + ((codePoint - 0xD800) << 10) + (low - 0xDC00);
                }
                else if (codePoint >= 0xDC00 && codePoint <= 0xDFFF)
                {
                    fail("unpaired low surrogate in unicode escape");
                }
                appendUtf8(result, codePoint);
                break;
            }
            default:
                fail("invalid escape sequence");
            }
        }
        return result;
    }

    Value parseNumber()
    {
        const std::size_t start = m_Pos;
        if (m_Text[m_Pos] == '-')
            ++m_Pos;
        if (m_Pos >= m_Text.size())
            fail("incomplete number");
        if (m_Text[m_Pos] == '0')
        {
            ++m_Pos;
            if (m_Pos < m_Text.size() && m_Text[m_Pos] >= '0' && m_Text[m_Pos] <= '9')
                fail("leading zeros are not allowed in JSON numbers");
        }
        else if (m_Text[m_Pos] >= '1' && m_Text[m_Pos] <= '9')
        {
            while (m_Pos < m_Text.size() && m_Text[m_Pos] >= '0' && m_Text[m_Pos] <= '9')
                ++m_Pos;
        }
        else
        {
            fail("invalid number");
        }
        bool isInteger = true;
        if (m_Pos < m_Text.size() && m_Text[m_Pos] == '.')
        {
            isInteger = false;
            ++m_Pos;
            if (m_Pos >= m_Text.size() || m_Text[m_Pos] < '0' || m_Text[m_Pos] > '9')
                fail("expected digits after decimal point");
            while (m_Pos < m_Text.size() && m_Text[m_Pos] >= '0' && m_Text[m_Pos] <= '9')
                ++m_Pos;
        }
        if (m_Pos < m_Text.size() && (m_Text[m_Pos] == 'e' || m_Text[m_Pos] == 'E'))
        {
            isInteger = false;
            ++m_Pos;
            if (m_Pos < m_Text.size() && (m_Text[m_Pos] == '+' || m_Text[m_Pos] == '-'))
                ++m_Pos;
            if (m_Pos >= m_Text.size() || m_Text[m_Pos] < '0' || m_Text[m_Pos] > '9')
                fail("expected digits in exponent");
            while (m_Pos < m_Text.size() && m_Text[m_Pos] >= '0' && m_Text[m_Pos] <= '9')
                ++m_Pos;
        }
        const std::string token = m_Text.substr(start, m_Pos - start);
        Value value;
        value.type = Value::Type::Number;
        char *end = nullptr;
        errno = 0;
        const double parsed = std::strtod(token.c_str(), &end);
        if (end == nullptr || *end != '\0' || !std::isfinite(parsed))
            fail("invalid number value");
        value.number = parsed;
        if (isInteger)
        {
            errno = 0;
            char *intEnd = nullptr;
            const long long intValue = std::strtoll(token.c_str(), &intEnd, 10);
            if (intEnd != nullptr && *intEnd == '\0' && errno != ERANGE)
            {
                value.isInteger = true;
                value.integer = intValue;
            }
        }
        return value;
    }
};

} // namespace

Value parse(const std::string &text)
{
    Parser parser(text);
    return parser.parseDocument();
}

} // namespace json
} // namespace cli
} // namespace native
} // namespace parserlog
