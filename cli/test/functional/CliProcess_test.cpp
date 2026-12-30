#include "FunctionalTestUtil.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <string>
#include <vector>

#include "../TestUtil.hpp"

using namespace parserlog::native::cli::test;

namespace {

const char kUsageHint[] = "Использование:";
const char kConfigErrorPrefix[] = "Ошибка конфигурации";
const char kLogOpenErrorPrefix[] = "Ошибка открытия файла лога";
const char kArgumentErrorPrefix[] = "Ошибка:";

void expectHelpOnStdOut(const ProcessResult &result)
{
    CliRunner::expectCompleted(result);
    EXPECT_EQ(0u, result.exitCode) << describeProcess(result);
    EXPECT_NE(std::string::npos, result.out.find("--config")) << describeProcess(result);
    EXPECT_NE(std::string::npos, result.out.find("--version")) << describeProcess(result);
    EXPECT_NE(std::string::npos, result.out.find("parserlog.config.json")) << describeProcess(result);
    EXPECT_TRUE(result.err.empty()) << describeProcess(result);
}

void expectArgumentError(const ProcessResult &result)
{
    CliRunner::expectCompleted(result);
    EXPECT_EQ(2u, result.exitCode) << describeProcess(result);
    EXPECT_NE(std::string::npos, result.err.find(kArgumentErrorPrefix)) << describeProcess(result);
    EXPECT_NE(std::string::npos, result.err.find(kUsageHint)) << describeProcess(result);
    EXPECT_TRUE(result.out.empty()) << describeProcess(result);
}

std::vector<std::string> directoryEntries(const std::string &directory)
{
    std::vector<std::string> names;
    for (const auto &entry : std::filesystem::directory_iterator(utf8ToWide(directory)))
        names.push_back(wideToUtf8(entry.path().filename().wstring()));
    return names;
}

} // namespace

// --- Arguments: --help / --version -----------------------------------------

TEST(CliProcessTest, LongHelpPrintsUsageToStdOut)
{
    expectHelpOnStdOut(CliRunner().run({"--help"}));
}

TEST(CliProcessTest, ShortHelpPrintsUsageToStdOut)
{
    expectHelpOnStdOut(CliRunner().run({"-h"}));
}

TEST(CliProcessTest, HelpMentionsPatternHistoryAndInputModeArrows)
{
    const ProcessResult result = CliRunner().run({"--help"});
    expectHelpOnStdOut(result);
    EXPECT_NE(std::string::npos, result.out.find("история шаблонов сохраняется")) << describeProcess(result);
    EXPECT_NE(std::string::npos, result.out.find("листают историю шаблонов")) << describeProcess(result);
}

TEST(CliProcessTest, HelpMentionsHistoryOptions)
{
    const ProcessResult result = CliRunner().run({"--help"});
    expectHelpOnStdOut(result);
    EXPECT_NE(std::string::npos, result.out.find("--history <файл>")) << describeProcess(result);
    EXPECT_NE(std::string::npos, result.out.find("--no-history")) << describeProcess(result);
    // The default path is split over lines; both halves must arrive intact.
    const std::string out = normalizeNewlines(result.out);
    EXPECT_NE(std::string::npos, out.find("%APPDATA%\\parserlog.native\\\n")) << describeProcess(result);
    EXPECT_NE(std::string::npos, out.find("$XDG_DATA_HOME/parserlog.native/search-history.json")) << describeProcess(result);
    EXPECT_NE(std::string::npos, result.out.find("Хранит шаблоны открытым текстом.")) << describeProcess(result);
}

TEST(CliProcessTest, HelpPrintsApprovedHistoryEntriesVerbatim)
{
    const ProcessResult result = CliRunner().run({"--help"});
    expectHelpOnStdOut(result);
    // The multi-line entries exactly as approved (design.md, decision 7): this
    // also checks that the em dash and the Cyrillic text reach stdout intact.
    const std::string out = normalizeNewlines(result.out);
    const std::string continuation(25, ' ');
    EXPECT_NE(std::string::npos, out.find(
        "  Enter                  Применить введённый шаблон. Успешно применённый шаблон\n" + continuation +
        "запоминается в истории шаблонов (последний — в конце)\n" + continuation +
        "и сохраняется в файле истории между запусками.\n")) << describeProcess(result);
    EXPECT_NE(std::string::npos, out.find(
        "  r                      Сброс поиска, результатов, выделения, окружения и пометок;\n" + continuation +
        "история шаблонов сохраняется.\n")) << describeProcess(result);
    EXPECT_NE(std::string::npos, out.find(
        "  Up/Down, k/j           Перейти к предыдущей/следующей найденной строке.\n" + continuation +
        "В режиме ввода Up/Down листают историю шаблонов:\n" + continuation +
        "Up — более старый шаблон, Down — более новый.\n")) << describeProcess(result);
    EXPECT_NE(std::string::npos, out.find(
        "  /                      Начать ввод шаблона поиска (regex ECMAScript) с\n" + continuation +
        "подстановкой последнего применённого шаблона\n" + continuation + "(в том числе после сброса поиска);\n" +
        continuation + "клавиша распознаётся независимо от раскладки.\n")) << describeProcess(result);
    EXPECT_NE(std::string::npos, out.find(
        "  --history <файл>       Файл истории шаблонов поиска (JSON) вместо стандартного\n" + continuation +
        "в профиле пользователя: %APPDATA%\\parserlog.native\\\n" + continuation +
        "search-history.json в Windows или\n" + continuation +
        "$XDG_DATA_HOME/parserlog.native/search-history.json\n" + continuation +
        "в POSIX. Хранит шаблоны открытым текстом. Не более\n" + continuation +
        "одного раза и не вместе с --no-history.\n")) << describeProcess(result);
    EXPECT_NE(std::string::npos, out.find(
        "  --no-history           Не читать и не записывать историю шаблонов поиска —\n" + continuation +
        "только в памяти за сеанс. Не более одного раза и не\n" + continuation +
        "вместе с --history.\n")) << describeProcess(result);
}

TEST(CliProcessTest, VersionPrintsExactVersionToStdOut)
{
    const ProcessResult result = CliRunner().run({"--version"});
    CliRunner::expectCompleted(result);
    EXPECT_EQ(0u, result.exitCode) << describeProcess(result);
    EXPECT_EQ(expectedVersionText() + "\n", normalizeNewlines(result.out)) << describeProcess(result);
    EXPECT_TRUE(result.err.empty()) << describeProcess(result);
}

// --- Arguments: errors -----------------------------------------------------

TEST(CliProcessTest, NoArgumentsIsArgumentError)
{
    expectArgumentError(CliRunner().run({}));
}

TEST(CliProcessTest, ConfigWithoutValueIsArgumentError)
{
    TempFile file(sampleLogContent(), "functional_config_no_value");
    expectArgumentError(CliRunner().run({"--config"}));
    expectArgumentError(CliRunner().run({file.path(), "--config"}));
}

TEST(CliProcessTest, RepeatedConfigIsArgumentError)
{
    TempDir dir("functional_repeated_config");
    const std::string config = dir.writeFile("config.json", validConfigJson());
    TempFile file(sampleLogContent(), "functional_repeated_config_log");
    const ProcessResult result = CliRunner().run({"--config", config, "--config", config, file.path()});
    expectArgumentError(result);
    EXPECT_NE(std::string::npos, result.err.find("более одного раза")) << describeProcess(result);
}

TEST(CliProcessTest, ExtraPositionalArgumentIsArgumentError)
{
    TempFile file(sampleLogContent(), "functional_extra_positional");
    const ProcessResult result = CliRunner().run({file.path(), file.path()});
    expectArgumentError(result);
    EXPECT_NE(std::string::npos, result.err.find("лишний аргумент")) << describeProcess(result);
}

TEST(CliProcessTest, UnknownOptionIsArgumentError)
{
    TempFile file(sampleLogContent(), "functional_unknown_option");
    const ProcessResult result = CliRunner().run({"--unknown", file.path()});
    expectArgumentError(result);
    EXPECT_NE(std::string::npos, result.err.find("--unknown")) << describeProcess(result);
}

TEST(CliProcessTest, HistoryAndNoHistoryTogetherIsArgumentError)
{
    TempDir dir("functional_history_conflict");
    TempFile file(sampleLogContent(), "functional_history_conflict_log");
    const std::string history = dir.path() + "\\search-history.json";

    const ProcessResult historyFirst = CliRunner().run({"--history", history, "--no-history", file.path()});
    expectArgumentError(historyFirst);
    EXPECT_NE(std::string::npos, historyFirst.err.find("нельзя указывать вместе")) << describeProcess(historyFirst);
    EXPECT_NE(std::string::npos, historyFirst.err.find("--history")) << describeProcess(historyFirst);
    EXPECT_NE(std::string::npos, historyFirst.err.find("--no-history")) << describeProcess(historyFirst);

    const ProcessResult noHistoryFirst = CliRunner().run({"--no-history", file.path(), "--history", history});
    expectArgumentError(noHistoryFirst);
    EXPECT_NE(std::string::npos, noHistoryFirst.err.find("нельзя указывать вместе")) << describeProcess(noHistoryFirst);

    // The argument error comes before anything touches the file.
    EXPECT_TRUE(directoryEntries(dir.path()).empty());
}

TEST(CliProcessTest, HistoryWithoutValueAndRepeatedOptionsAreArgumentErrors)
{
    TempDir dir("functional_history_repeat");
    TempFile file(sampleLogContent(), "functional_history_repeat_log");
    const std::string history = dir.path() + "\\search-history.json";

    // '--history' as the last argument has no value (the log path before it is
    // the positional argument, not the value).
    const ProcessResult noValue = CliRunner().run({file.path(), "--history"});
    expectArgumentError(noValue);
    EXPECT_NE(std::string::npos, noValue.err.find("требует значения")) << describeProcess(noValue);

    const ProcessResult emptyValue = CliRunner().run({"--history", "", file.path()});
    expectArgumentError(emptyValue);
    EXPECT_NE(std::string::npos, emptyValue.err.find("непустого значения")) << describeProcess(emptyValue);

    const ProcessResult repeatedHistory = CliRunner().run({"--history", history, "--history", history, file.path()});
    expectArgumentError(repeatedHistory);
    EXPECT_NE(std::string::npos, repeatedHistory.err.find("более одного раза")) << describeProcess(repeatedHistory);

    const ProcessResult repeatedNoHistory = CliRunner().run({"--no-history", "--no-history", file.path()});
    expectArgumentError(repeatedNoHistory);
    EXPECT_NE(std::string::npos, repeatedNoHistory.err.find("более одного раза")) << describeProcess(repeatedNoHistory);

    EXPECT_TRUE(directoryEntries(dir.path()).empty());
}

TEST(CliProcessTest, HistoryFileIsNotTouchedBeforeInteractiveMode)
{
    // The history file is read and written by the interactive session only.
    // Without a console the CLI stops before the session, so neither option
    // may leave a directory or a file behind — the writing itself (after the
    // first applied pattern) is covered by the console-level suite.
    TempDir dir("functional_history_no_console");
    TempFile file(sampleLogContent(), "functional_history_no_console_log");
    const std::string history = dir.path() + "\\nested\\search-history.json";

    const ProcessResult withHistory = CliRunner().run({"--history", history, file.path()});
    CliRunner::expectCompleted(withHistory);
    // The refusal comes from the missing console (code 1), not from the arguments (code 2 + usage).
    EXPECT_EQ(1u, withHistory.exitCode) << describeProcess(withHistory);
    EXPECT_EQ(std::string::npos, withHistory.err.find(kUsageHint)) << describeProcess(withHistory);
    EXPECT_FALSE(std::filesystem::exists(utf8ToWide(history))) << describeProcess(withHistory);
    EXPECT_TRUE(directoryEntries(dir.path()).empty()) << describeProcess(withHistory);

    const ProcessResult noHistory = CliRunner().run({"--no-history", file.path()});
    CliRunner::expectCompleted(noHistory);
    EXPECT_EQ(1u, noHistory.exitCode) << describeProcess(noHistory);
    EXPECT_TRUE(directoryEntries(dir.path()).empty()) << describeProcess(noHistory);
}

TEST(CliProcessTest, DoubleDashTreatsDashPrefixedPathAsLogFile)
{
    // The path is taken as the log file even though it starts with '-'; since
    // the file does not exist, the failure is a log-open error (code 1), not
    // an argument error (code 2).
    TempDir dir("functional_double_dash");
    const std::string logPath = dir.path() + "\\-имя.log";
    const ProcessResult result = CliRunner().run({"--", logPath});
    CliRunner::expectCompleted(result);
    EXPECT_EQ(1u, result.exitCode) << describeProcess(result);
    EXPECT_NE(std::string::npos, result.err.find(kLogOpenErrorPrefix)) << describeProcess(result);
    EXPECT_EQ(std::string::npos, result.err.find(kArgumentErrorPrefix)) << describeProcess(result);
    EXPECT_EQ(std::string::npos, result.err.find(kUsageHint)) << describeProcess(result);
    EXPECT_TRUE(result.out.empty()) << describeProcess(result);
}

TEST(CliProcessTest, DoubleDashStillAcceptsOptionsBeforeIt)
{
    TempDir dir("functional_double_dash_option");
    const std::string config = dir.writeFile("config.json", validConfigJson());
    const std::string logPath = dir.path() + "\\-dash-named.log";
    const ProcessResult result = CliRunner().run({"--config", config, "--", logPath});
    CliRunner::expectCompleted(result);
    EXPECT_EQ(1u, result.exitCode) << describeProcess(result);
    EXPECT_NE(std::string::npos, result.err.find(kLogOpenErrorPrefix)) << describeProcess(result);
}

// --- Errors before the interactive mode ------------------------------------

TEST(CliProcessTest, MissingExplicitConfigIsConfigError)
{
    TempDir dir("functional_missing_config");
    TempFile file(sampleLogContent(), "functional_missing_config_log");
    const std::string missing = dir.path() + "\\missing.json";
    const ProcessResult result = CliRunner().run({"--config", missing, file.path()});
    CliRunner::expectCompleted(result);
    EXPECT_EQ(1u, result.exitCode) << describeProcess(result);
    EXPECT_NE(std::string::npos, result.err.find(kConfigErrorPrefix)) << describeProcess(result);
    EXPECT_EQ(std::string::npos, result.err.find(kLogOpenErrorPrefix)) << describeProcess(result);
    EXPECT_TRUE(result.out.empty()) << describeProcess(result);
}

TEST(CliProcessTest, InvalidJsonConfigIsConfigError)
{
    TempDir dir("functional_invalid_json");
    const std::string config = dir.writeFile("parserlog.config.json", invalidJsonConfig());
    TempFile file(sampleLogContent(), "functional_invalid_json_log");
    const ProcessResult result = CliRunner().run({"--config", config, file.path()});
    CliRunner::expectCompleted(result);
    EXPECT_EQ(1u, result.exitCode) << describeProcess(result);
    EXPECT_NE(std::string::npos, result.err.find(kConfigErrorPrefix)) << describeProcess(result);
    EXPECT_NE(std::string::npos, result.err.find("invalid JSON")) << describeProcess(result);
}

TEST(CliProcessTest, InvalidSchemaConfigIsConfigError)
{
    TempDir dir("functional_invalid_schema");
    const std::string config = dir.writeFile("schema.json", invalidSchemaConfig());
    TempFile file(sampleLogContent(), "functional_invalid_schema_log");
    const ProcessResult result = CliRunner().run({"--config", config, file.path()});
    CliRunner::expectCompleted(result);
    EXPECT_EQ(1u, result.exitCode) << describeProcess(result);
    EXPECT_NE(std::string::npos, result.err.find(kConfigErrorPrefix)) << describeProcess(result);
    EXPECT_NE(std::string::npos, result.err.find("'thread_base' must be an integer")) << describeProcess(result);
}

TEST(CliProcessTest, MissingLogFileIsOpenError)
{
    TempDir dir("functional_missing_log");
    const std::string missing = dir.path() + "\\missing.log";
    const ProcessResult result = CliRunner().run({missing});
    CliRunner::expectCompleted(result);
    EXPECT_EQ(1u, result.exitCode) << describeProcess(result);
    EXPECT_NE(std::string::npos, result.err.find(kLogOpenErrorPrefix)) << describeProcess(result);
    EXPECT_EQ(std::string::npos, result.err.find(kConfigErrorPrefix)) << describeProcess(result);
    EXPECT_TRUE(result.out.empty()) << describeProcess(result);
}

TEST(CliProcessTest, LockedLogFileIsOpenError)
{
    TempFile file(sampleLogContent(), "functional_locked_log");
    // Exclusive handle: the CLI cannot open the file for reading.
    const HANDLE lock = CreateFileW(utf8ToWide(file.path()).c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    ASSERT_NE(INVALID_HANDLE_VALUE, lock) << "failed to lock the sample log";
    const ProcessResult result = CliRunner().run({file.path()});
    CloseHandle(lock);
    CliRunner::expectCompleted(result);
    EXPECT_EQ(1u, result.exitCode) << describeProcess(result);
    EXPECT_NE(std::string::npos, result.err.find(kLogOpenErrorPrefix)) << describeProcess(result);
    EXPECT_EQ(std::string::npos, result.err.find(kConfigErrorPrefix)) << describeProcess(result);
}

TEST(CliProcessTest, DirectoryAsLogFileIsOpenError)
{
    TempDir dir("functional_directory_log");
    const ProcessResult result = CliRunner().run({dir.path()});
    CliRunner::expectCompleted(result);
    EXPECT_EQ(1u, result.exitCode) << describeProcess(result);
    EXPECT_NE(std::string::npos, result.err.find(kLogOpenErrorPrefix)) << describeProcess(result);
}

// --- No console ------------------------------------------------------------

TEST(CliProcessTest, ValidLogWithoutConsoleFailsFastWithoutHanging)
{
    TempFile file(sampleLogContent(), "functional_no_console");
    const ProcessResult result = CliRunner().run({file.path()});
    CliRunner::expectCompleted(result);
    EXPECT_EQ(1u, result.exitCode) << describeProcess(result);
    EXPECT_FALSE(result.err.empty()) << describeProcess(result);
    EXPECT_EQ(std::string::npos, result.err.find(kConfigErrorPrefix)) << describeProcess(result);
    EXPECT_EQ(std::string::npos, result.err.find(kLogOpenErrorPrefix)) << describeProcess(result);
    // The refusal must come from the missing console, promptly: well within
    // a generous bound for a Debug build on a loaded CI machine, and long
    // before the timeout that only guards against hangs.
    EXPECT_LT(result.elapsedMs, 5000u) << describeProcess(result);
    EXPECT_LT(result.elapsedMs, kCliTimeoutMs) << describeProcess(result);
    EXPECT_TRUE(result.out.empty()) << describeProcess(result);
}

TEST(CliProcessTest, HelpAndVersionDoNotRequireAConsoleOrLogFile)
{
    // Valid log next to the other arguments is irrelevant: --help/--version
    // return before any file or console is touched.
    TempFile file(sampleLogContent(), "functional_help_no_console");
    expectHelpOnStdOut(CliRunner().run({"--help", file.path()}));
    const ProcessResult version = CliRunner().run({"--version", "--config", "missing.json", file.path()});
    CliRunner::expectCompleted(version);
    EXPECT_EQ(0u, version.exitCode) << describeProcess(version);
    EXPECT_EQ(expectedVersionText() + "\n", normalizeNewlines(version.out)) << describeProcess(version);
}

// --- Configuration discovered next to the real executable ------------------

namespace {

std::string copyCliInto(const TempDir &dir)
{
    const std::filesystem::path target = std::filesystem::path(dir.path()) / "parserlog.native_cli.exe";
    std::error_code ec;
    std::filesystem::copy_file(utf8ToWide(cliExecutablePath()), target, std::filesystem::copy_options::overwrite_existing, ec);
    EXPECT_FALSE(ec) << "cannot copy the CLI executable: " << ec.message();
    return target.string();
}

} // namespace

TEST(CliProcessTest, DiscoveredInvalidConfigNextToRealExecutableIsConfigError)
{
    TempDir exeDir("functional_discovered_invalid");
    const std::string copiedExe = copyCliInto(exeDir);
    exeDir.writeFile("parserlog.config.json", invalidJsonConfig());
    // The log does not exist: a configuration error proves the config was
    // checked before the log was opened.
    const std::string missingLog = exeDir.path() + "\\missing.log";
    const ProcessResult result = CliRunner().run({missingLog}, std::string(), copiedExe);
    CliRunner::expectCompleted(result);
    EXPECT_EQ(1u, result.exitCode) << describeProcess(result);
    EXPECT_NE(std::string::npos, result.err.find(kConfigErrorPrefix)) << describeProcess(result);
    EXPECT_EQ(std::string::npos, result.err.find(kLogOpenErrorPrefix)) << describeProcess(result);
    // The reported path is the one next to the copy, not the test's directory.
    EXPECT_NE(std::string::npos, result.err.find(exeDir.path())) << describeProcess(result);
}

TEST(CliProcessTest, DiscoveredValidConfigNextToRealExecutableIsAccepted)
{
    TempDir exeDir("functional_discovered_valid");
    const std::string copiedExe = copyCliInto(exeDir);
    exeDir.writeFile("parserlog.config.json", validConfigJson());
    // Same directory as the copy but without parserlog.config.json would use
    // the built-in format; here the valid file must simply be accepted, so
    // the run proceeds past the configuration to the log-open step.
    const std::string missingLog = exeDir.path() + "\\missing.log";
    const ProcessResult result = CliRunner().run({missingLog}, std::string(), copiedExe);
    CliRunner::expectCompleted(result);
    EXPECT_EQ(1u, result.exitCode) << describeProcess(result);
    EXPECT_EQ(std::string::npos, result.err.find(kConfigErrorPrefix)) << describeProcess(result);
    EXPECT_NE(std::string::npos, result.err.find(kLogOpenErrorPrefix)) << describeProcess(result);
}

TEST(CliProcessTest, DiscoveredConfigIsNotTakenFromWorkingDirectory)
{
    // Auto-discovery looks next to the executable only: an invalid config in
    // the working directory is ignored when the executable lives elsewhere.
    TempDir workDir("functional_discovered_cwd");
    workDir.writeFile("parserlog.config.json", invalidJsonConfig());
    TempFile file(sampleLogContent(), "functional_discovered_cwd_log");
    const ProcessResult result = CliRunner().run({file.path()}, workDir.path());
    CliRunner::expectCompleted(result);
    EXPECT_EQ(1u, result.exitCode) << describeProcess(result);
    EXPECT_EQ(std::string::npos, result.err.find(kConfigErrorPrefix)) << describeProcess(result);
}
