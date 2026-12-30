#pragma once

#include <string>

namespace parserlog {
namespace native {
namespace cli {

struct CliOptions
{
    bool help = false;
    bool hasConfig = false;
    std::string configPath;
    bool hasHistory = false;
    std::string historyPath;
    bool noHistory = false;
    std::string logPath;
};

struct CliParseResult
{
    enum class Status
    {
        Ok,
        Help,
        Version,
        Error
    };

    Status status = Status::Ok;
    CliOptions options;
    std::string error;
};

CliParseResult parseCliArgs(int argc, char **argv);
std::string usageText();
std::string helpText();
std::string versionText();

} // namespace cli
} // namespace native
} // namespace parserlog
