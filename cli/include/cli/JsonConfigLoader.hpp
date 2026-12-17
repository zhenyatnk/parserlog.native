#pragma once

#include <cli/FormatConfig.hpp>

#include <stdexcept>
#include <string>

namespace parserlog {
namespace native {
namespace cli {

class ConfigError : public std::runtime_error
{
public:
    explicit ConfigError(const std::string &message)
        : std::runtime_error(message)
    {
    }
};

FormatConfig parseConfigJson(const std::string &text);
FormatConfig loadConfigFile(const std::string &path);

struct ConfigSelection
{
    bool explicitProvided = false;
    bool found = false;
    bool useBuiltin = true;
    std::string path;
};

ConfigSelection selectConfig(const std::string &explicitPath, bool hasExplicit, const std::string &exeDir);
std::string getExecutableDirectory();
FormatConfig resolveConfig(const std::string &explicitPath, bool hasExplicit, const std::string &exeDir);

} // namespace cli
} // namespace native
} // namespace parserlog
