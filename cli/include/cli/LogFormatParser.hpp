#pragma once

#include <cli/FormatConfig.hpp>

#include <cstddef>
#include <cstdint>
#include <ctime>
#include <string_view>

namespace parserlog {
namespace native {
namespace cli {

struct ParsedLine
{
    bool formatted = false;
    bool hasTime = false;
    bool hasThread = false;
    tm time = {};
    uint64_t threadId = 0;
    std::string_view timeText;
    std::string_view threadText;
    std::string_view type;
    std::string_view component;
    std::string_view message;
    std::size_t timeOffset = 0;
    std::size_t threadOffset = 0;
    std::size_t typeOffset = 0;
    std::size_t componentOffset = 0;
    std::size_t messageOffset = 0;
};

class LogFormatParser
{
public:
    explicit LogFormatParser(const FormatConfig &config);

    ParsedLine parse(const char *data, std::size_t length) const;
    bool tryParseThread(const char *data, std::size_t length, uint64_t &threadId) const;

    const FormatConfig &config() const { return m_Config; }

private:
    bool parseTimeField(std::string_view token, tm &out, std::string_view &display) const;
    bool parseThreadField(std::string_view token, uint64_t &out) const;

    FormatConfig m_Config;
};

} // namespace cli
} // namespace native
} // namespace parserlog
