#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace parserlog {
namespace native {
namespace cli {

enum class FieldRole
{
    Time,
    Thread,
    Type,
    Component,
    Message
};

struct FieldSpec
{
    FieldRole role = FieldRole::Message;
    bool optional = false;
    bool greedy = false;
};

struct FormatConfig
{
    std::string separator = "\t";
    std::string timeFormat = "%H:%M:%S";
    std::string threadPrefix = "0x";
    int threadBase = 16;
    bool includeNonFormatLines = true;
    std::vector<FieldSpec> fields;

    static FormatConfig defaultConfig();
    const FieldSpec *findField(FieldRole role) const;
};

} // namespace cli
} // namespace native
} // namespace parserlog
