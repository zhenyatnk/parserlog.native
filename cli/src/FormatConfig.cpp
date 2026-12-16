#include <cli/FormatConfig.hpp>

namespace parserlog {
namespace native {
namespace cli {

FormatConfig FormatConfig::defaultConfig()
{
    FormatConfig config;
    config.separator = "\t";
    config.timeFormat = "%H:%M:%S";
    config.threadPrefix = "0x";
    config.threadBase = 16;
    config.includeNonFormatLines = true;
    config.fields = {
        {FieldRole::Time, false, false},
        {FieldRole::Thread, false, false},
        {FieldRole::Type, false, false},
        {FieldRole::Component, true, false},
        {FieldRole::Message, false, true}
    };
    return config;
}

const FieldSpec *FormatConfig::findField(FieldRole role) const
{
    for (const auto &field : fields)
    {
        if (field.role == role)
            return &field;
    }
    return nullptr;
}

} // namespace cli
} // namespace native
} // namespace parserlog
