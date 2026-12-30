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

TEST(CliArgsTest, HelpTextMentionsPatternHistoryAndInputModeArrows)
{
    const std::string text = helpText();
    EXPECT_NE(std::string::npos, text.find("в том числе после сброса поиска"));
    EXPECT_NE(std::string::npos, text.find("истории шаблонов"));
    EXPECT_NE(std::string::npos, text.find("последний — в конце"));
    EXPECT_NE(std::string::npos, text.find("сохраняется в файле истории между запусками"));
    EXPECT_NE(std::string::npos, text.find("история шаблонов сохраняется"));
    EXPECT_NE(std::string::npos, text.find("листают историю шаблонов"));
    EXPECT_NE(std::string::npos, text.find("Up — более старый"));
    EXPECT_NE(std::string::npos, text.find("Down — более новый"));
    EXPECT_NE(std::string::npos, text.find("Перейти к предыдущей/следующей найденной строке"));
    // The history is no longer bound to the session.
    EXPECT_EQ(std::string::npos, text.find("истории сеанса"));
}

TEST(CliArgsTest, HelpTextMentionsHistoryOptions)
{
    const std::string text = helpText();
    EXPECT_NE(std::string::npos, text.find("  --history <файл>       Файл истории шаблонов поиска (JSON) вместо стандартного\n"));
    EXPECT_NE(std::string::npos, text.find("%APPDATA%\\parserlog.native\\\n"));
    EXPECT_NE(std::string::npos, text.find("search-history.json в Windows или\n"));
    EXPECT_NE(std::string::npos, text.find("$XDG_DATA_HOME/parserlog.native/search-history.json\n"));
    EXPECT_NE(std::string::npos, text.find("Хранит шаблоны открытым текстом."));
    EXPECT_NE(std::string::npos, text.find("не вместе с --no-history."));
    EXPECT_NE(std::string::npos, text.find("  --no-history           Не читать и не записывать историю шаблонов поиска —\n"));
    EXPECT_NE(std::string::npos, text.find("только в памяти за сеанс."));
    EXPECT_NE(std::string::npos, text.find("вместе с --history."));
    EXPECT_NE(std::string::npos, text.find("вместе с --no-history."));
    // Both options are also named in the usage line.
    EXPECT_NE(std::string::npos, usageText().find("[--history <файл> | --no-history]"));
}

TEST(CliArgsTest, HelpTextHistoryEntriesMatchApprovedWording)
{
    const std::string text = helpText();
    const std::string continuation(25, ' ');
    // The hotkey entries touched by the pattern history, verbatim (design.md, decision 7).
    EXPECT_NE(std::string::npos, text.find(
        "  /                      Начать ввод шаблона поиска (regex ECMAScript) с\n" + continuation +
        "подстановкой последнего применённого шаблона\n" + continuation + "(в том числе после сброса поиска);\n" +
        continuation + "клавиша распознаётся независимо от раскладки.\n" + continuation +
        "Пустой шаблон совпадает со всеми строками.\n"));
    EXPECT_NE(std::string::npos, text.find(
        "  Enter                  Применить введённый шаблон. Успешно применённый шаблон\n" + continuation +
        "запоминается в истории шаблонов (последний — в конце)\n" + continuation +
        "и сохраняется в файле истории между запусками.\n"));
    EXPECT_NE(std::string::npos, text.find(
        "  r                      Сброс поиска, результатов, выделения, окружения и пометок;\n" + continuation +
        "история шаблонов сохраняется.\n"));
    EXPECT_NE(std::string::npos, text.find(
        "  Up/Down, k/j           Перейти к предыдущей/следующей найденной строке.\n" + continuation +
        "В режиме ввода Up/Down листают историю шаблонов:\n" + continuation +
        "Up — более старый шаблон, Down — более новый.\n"));
    // The option entries, verbatim.
    EXPECT_NE(std::string::npos, text.find(
        "  --history <файл>       Файл истории шаблонов поиска (JSON) вместо стандартного\n" + continuation +
        "в профиле пользователя: %APPDATA%\\parserlog.native\\\n" + continuation +
        "search-history.json в Windows или\n" + continuation +
        "$XDG_DATA_HOME/parserlog.native/search-history.json\n" + continuation +
        "в POSIX. Хранит шаблоны открытым текстом. Не более\n" + continuation +
        "одного раза и не вместе с --no-history.\n"));
    EXPECT_NE(std::string::npos, text.find(
        "  --no-history           Не читать и не записывать историю шаблонов поиска —\n" + continuation +
        "только в памяти за сеанс. Не более одного раза и не\n" + continuation +
        "вместе с --history.\n"));
}

TEST(CliArgsTest, HelpHotkeyTableKeepsDescriptionColumnAligned)
{
    const std::string text = helpText();
    const std::size_t tableStart = text.find("Горячие клавиши:\n");
    ASSERT_NE(std::string::npos, tableStart);
    std::size_t checked = 0;
    std::size_t lineStart = tableStart + std::string("Горячие клавиши:\n").size();
    while (lineStart < text.size())
    {
        const std::size_t lineEnd = text.find('\n', lineStart);
        const std::string line = text.substr(lineStart, lineEnd == std::string::npos ? std::string::npos : lineEnd - lineStart);
        if (!line.empty())
        {
            // Key column is 24 characters wide: the key starts at column 2, a
            // continuation line is indented, and the description starts at column 25.
            ASSERT_GT(line.size(), 25u) << line;
            EXPECT_EQ(' ', line[24]) << line;
            EXPECT_NE(' ', line[25]) << line;
            const std::size_t firstText = line.find_first_not_of(' ');
            EXPECT_TRUE(firstText == 2 || firstText == 25) << line;
            ++checked;
        }
        if (lineEnd == std::string::npos)
            break;
        lineStart = lineEnd + 1;
    }
    EXPECT_GT(checked, 10u);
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

// --- History options ---------------------------------------------------------

TEST(CliArgsTest, HistoryOptionsAreOffByDefault)
{
    const auto result = parse({"parserlog.native_cli", "a.log"});
    ASSERT_EQ(CliParseResult::Status::Ok, result.status);
    EXPECT_FALSE(result.options.hasHistory);
    EXPECT_TRUE(result.options.historyPath.empty());
    EXPECT_FALSE(result.options.noHistory);
}

TEST(CliArgsTest, HistoryOptionTakesValueInAnyOrder)
{
    const auto before = parse({"parserlog.native_cli", "--history", "h.json", "a.log"});
    ASSERT_EQ(CliParseResult::Status::Ok, before.status);
    EXPECT_TRUE(before.options.hasHistory);
    EXPECT_EQ("h.json", before.options.historyPath);
    EXPECT_FALSE(before.options.noHistory);
    EXPECT_EQ("a.log", before.options.logPath);

    const auto after = parse({"parserlog.native_cli", "a.log", "--history", "dir/history.json"});
    ASSERT_EQ(CliParseResult::Status::Ok, after.status);
    EXPECT_TRUE(after.options.hasHistory);
    EXPECT_EQ("dir/history.json", after.options.historyPath);
    EXPECT_EQ("a.log", after.options.logPath);

    // Together with --config in both orders; the value of --history is never
    // mistaken for the log path.
    const std::vector<std::vector<std::string>> orders = {
        {"parserlog.native_cli", "--config", "c.json", "--history", "h.json", "a.log"},
        {"parserlog.native_cli", "--history", "h.json", "--config", "c.json", "a.log"},
        {"parserlog.native_cli", "a.log", "--history", "h.json", "--config", "c.json"},
        {"parserlog.native_cli", "--history", "a.log", "--config", "c.json", "b.log"},
    };
    for (const auto &args : orders)
    {
        const auto result = parse(args);
        ASSERT_EQ(CliParseResult::Status::Ok, result.status) << result.error;
        EXPECT_TRUE(result.options.hasConfig);
        EXPECT_TRUE(result.options.hasHistory);
        EXPECT_FALSE(result.options.noHistory);
    }
    const auto last = parse(orders.back());
    EXPECT_EQ("a.log", last.options.historyPath);
    EXPECT_EQ("b.log", last.options.logPath);
}

TEST(CliArgsTest, NoHistoryFlagSetsOption)
{
    const auto result = parse({"parserlog.native_cli", "--no-history", "a.log"});
    ASSERT_EQ(CliParseResult::Status::Ok, result.status);
    EXPECT_TRUE(result.options.noHistory);
    EXPECT_FALSE(result.options.hasHistory);
    EXPECT_TRUE(result.options.historyPath.empty());
    EXPECT_EQ("a.log", result.options.logPath);
}

TEST(CliArgsTest, HistoryWithoutValueIsError)
{
    const auto bare = parse({"parserlog.native_cli", "--history"});
    ASSERT_EQ(CliParseResult::Status::Error, bare.status);
    EXPECT_NE(std::string::npos, bare.error.find("--history"));

    const auto last = parse({"parserlog.native_cli", "a.log", "--history"});
    ASSERT_EQ(CliParseResult::Status::Error, last.status);
    EXPECT_NE(std::string::npos, last.error.find("требует значения"));

    const auto empty = parse({"parserlog.native_cli", "--history", "", "a.log"});
    ASSERT_EQ(CliParseResult::Status::Error, empty.status);
    EXPECT_NE(std::string::npos, empty.error.find("непустого значения"));
}

TEST(CliArgsTest, HistoryRepeatedIsError)
{
    const auto result = parse({"parserlog.native_cli", "--history", "a.json", "--history", "b.json", "log.txt"});
    ASSERT_EQ(CliParseResult::Status::Error, result.status);
    EXPECT_NE(std::string::npos, result.error.find("--history"));
    EXPECT_NE(std::string::npos, result.error.find("более одного раза"));
}

TEST(CliArgsTest, NoHistoryRepeatedIsError)
{
    const auto result = parse({"parserlog.native_cli", "--no-history", "--no-history", "log.txt"});
    ASSERT_EQ(CliParseResult::Status::Error, result.status);
    EXPECT_NE(std::string::npos, result.error.find("--no-history"));
    EXPECT_NE(std::string::npos, result.error.find("более одного раза"));
}

TEST(CliArgsTest, HistoryAndNoHistoryTogetherIsErrorInAnyOrder)
{
    for (const std::vector<std::string> args : {
             std::vector<std::string>{"parserlog.native_cli", "--history", "h.json", "--no-history", "a.log"},
             std::vector<std::string>{"parserlog.native_cli", "--no-history", "a.log", "--history", "h.json"},
         })
    {
        const auto result = parse(args);
        ASSERT_EQ(CliParseResult::Status::Error, result.status) << result.error;
        EXPECT_NE(std::string::npos, result.error.find("--history")) << result.error;
        EXPECT_NE(std::string::npos, result.error.find("--no-history")) << result.error;
        EXPECT_NE(std::string::npos, result.error.find("нельзя указывать вместе")) << result.error;
        EXPECT_TRUE(result.error.find("более одного раза") == std::string::npos) << result.error;
    }
}

TEST(CliArgsTest, DoubleDashMakesHistoryWordsPositional)
{
    const auto result = parse({"parserlog.native_cli", "--no-history", "--", "--history"});
    ASSERT_EQ(CliParseResult::Status::Ok, result.status);
    EXPECT_TRUE(result.options.noHistory);
    EXPECT_FALSE(result.options.hasHistory);
    EXPECT_EQ("--history", result.options.logPath);

    const auto single = parse({"parserlog.native_cli", "--", "--no-history"});
    ASSERT_EQ(CliParseResult::Status::Ok, single.status);
    EXPECT_FALSE(single.options.noHistory);
    EXPECT_EQ("--no-history", single.options.logPath);
}

TEST(CliArgsTest, HelpAndVersionTakePriorityOverHistoryOptions)
{
    // --help/--version return as soon as they are reached, whatever options
    // precede them.
    const auto help = parse({"parserlog.native_cli", "--history", "h.json", "--help"});
    ASSERT_EQ(CliParseResult::Status::Help, help.status);
    EXPECT_TRUE(help.options.hasHistory);

    const auto version = parse({"parserlog.native_cli", "--no-history", "--version"});
    ASSERT_EQ(CliParseResult::Status::Version, version.status);

    // An error that comes first is reported first, as with --config.
    const auto conflict = parse({"parserlog.native_cli", "--no-history", "--history", "h.json", "--help"});
    ASSERT_EQ(CliParseResult::Status::Error, conflict.status);
}
