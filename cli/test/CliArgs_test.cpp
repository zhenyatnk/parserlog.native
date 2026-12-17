#include <cli/CliArgs.hpp>

#include <gtest/gtest.h>

#include <string>
#include <vector>

using namespace parserlog::native::cli;

namespace {

CliParseResult parse(std::vector<std::string> args)
{
    std::vector<char *> argv;
    argv.reserve(args.size());
    for (auto &arg : args)
        argv.push_back(arg.empty() ? nullptr : &arg[0]);
    int argc = static_cast<int>(argv.size());
    if (argv.empty())
        return parseCliArgs(0, nullptr);
    return parseCliArgs(argc, argv.data());
}

} // namespace

TEST(CliArgsTest, HelpLongAndShort)
{
    const auto longHelp = parse({"parserlog.native_cli", "--help"});
    ASSERT_EQ(CliParseResult::Status::Help, longHelp.status);
    EXPECT_TRUE(longHelp.options.help);

    const auto shortHelp = parse({"parserlog.native_cli", "-h", "file.log"});
    ASSERT_EQ(CliParseResult::Status::Help, shortHelp.status);
}

TEST(CliArgsTest, HelpTextMentionsConfigDiscoveryAndHotkeys)
{
    const std::string text = helpText();
    EXPECT_NE(std::string::npos, text.find("--config"));
    EXPECT_NE(std::string::npos, text.find("--version"));
    EXPECT_NE(std::string::npos, text.find("parserlog.config.json"));
    EXPECT_NE(std::string::npos, text.find("Ctrl+C"));
    EXPECT_NE(std::string::npos, text.find("Ctrl+M"));
    EXPECT_NE(std::string::npos, text.find("Ctrl+Shift+C"));
    EXPECT_NE(std::string::npos, text.find("Left/Right"));
    EXPECT_NE(std::string::npos, text.find("Shift+/"));
    EXPECT_NE(std::string::npos, text.find("подстановкой"));
    EXPECT_NE(std::string::npos, text.find("независимо от раскладки"));
    EXPECT_NE(std::string::npos, text.find("t"));
    EXPECT_NE(std::string::npos, text.find("q"));
    EXPECT_NE(std::string::npos, usageText().find("--config"));
}

TEST(CliArgsTest, VersionFlag)
{
    const auto result = parse({"parserlog.native_cli", "--version"});
    ASSERT_EQ(CliParseResult::Status::Version, result.status);
    EXPECT_FALSE(versionText().empty());
}

TEST(CliArgsTest, VersionTakesPriorityOverFileAndConfig)
{
    const auto result = parse({"parserlog.native_cli", "--config", "missing.json", "missing.log", "--version"});
    ASSERT_EQ(CliParseResult::Status::Version, result.status);

    const auto afterSeparator = parse({"parserlog.native_cli", "--", "--version"});
    ASSERT_EQ(CliParseResult::Status::Ok, afterSeparator.status);
    EXPECT_EQ("--version", afterSeparator.options.logPath);
}

TEST(CliArgsTest, NoArgumentsIsError)
{
    const auto result = parse({"parserlog.native_cli"});
    ASSERT_EQ(CliParseResult::Status::Error, result.status);
    EXPECT_FALSE(result.error.empty());
}

TEST(CliArgsTest, ConfigWithoutValueIsError)
{
    const auto result = parse({"parserlog.native_cli", "--config"});
    ASSERT_EQ(CliParseResult::Status::Error, result.status);
    EXPECT_NE(std::string::npos, result.error.find("--config"));
}

TEST(CliArgsTest, ConfigRepeatedIsError)
{
    const auto result = parse({"parserlog.native_cli", "--config", "a.json", "--config", "b.json", "log.txt"});
    ASSERT_EQ(CliParseResult::Status::Error, result.status);
    EXPECT_NE(std::string::npos, result.error.find("--config"));
}

TEST(CliArgsTest, ConfigAndLogPathAnyOrder)
{
    const auto result = parse({"parserlog.native_cli", "log.txt", "--config", "cfg.json"});
    ASSERT_EQ(CliParseResult::Status::Ok, result.status);
    EXPECT_TRUE(result.options.hasConfig);
    EXPECT_EQ("cfg.json", result.options.configPath);
    EXPECT_EQ("log.txt", result.options.logPath);
}

TEST(CliArgsTest, ExactlyOnePositionalRequired)
{
    const auto extra = parse({"parserlog.native_cli", "a.log", "b.log"});
    ASSERT_EQ(CliParseResult::Status::Error, extra.status);
    EXPECT_FALSE(extra.error.empty());

    const auto one = parse({"parserlog.native_cli", "a.log"});
    ASSERT_EQ(CliParseResult::Status::Ok, one.status);
    EXPECT_EQ("a.log", one.options.logPath);
    EXPECT_FALSE(one.options.hasConfig);
}

TEST(CliArgsTest, UnknownOptionIsError)
{
    const auto result = parse({"parserlog.native_cli", "--unknown", "a.log"});
    ASSERT_EQ(CliParseResult::Status::Error, result.status);
    EXPECT_NE(std::string::npos, result.error.find("--unknown"));
}

TEST(CliArgsTest, DoubleDashAllowsPathStartingWithDash)
{
    const auto result = parse({"parserlog.native_cli", "--config", "cfg.json", "--", "-log.txt"});
    ASSERT_EQ(CliParseResult::Status::Ok, result.status);
    EXPECT_TRUE(result.options.hasConfig);
    EXPECT_EQ("cfg.json", result.options.configPath);
    EXPECT_EQ("-log.txt", result.options.logPath);

    const auto withoutSeparator = parse({"parserlog.native_cli", "-log.txt"});
    ASSERT_EQ(CliParseResult::Status::Error, withoutSeparator.status);
}
