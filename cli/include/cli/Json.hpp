#pragma once

#include <cstddef>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace parserlog {
namespace native {
namespace cli {
namespace json {

class JsonError : public std::runtime_error
{
public:
    JsonError(const std::string &message, std::size_t offset)
        : std::runtime_error(message), m_Offset(offset)
    {
    }

    std::size_t offset() const { return m_Offset; }

private:
    std::size_t m_Offset;
};

struct Value
{
    enum class Type
    {
        Null,
        Bool,
        Number,
        String,
        Array,
        Object
    };

    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    bool isInteger = false;
    long long integer = 0;
    std::string string;
    std::vector<Value> array;
    std::vector<std::pair<std::string, Value>> object;

    const Value *find(const std::string &key) const
    {
        for (const auto &item : object)
        {
            if (item.first == key)
                return &item.second;
        }
        return nullptr;
    }
};

Value parse(const std::string &text);

} // namespace json
} // namespace cli
} // namespace native
} // namespace parserlog
