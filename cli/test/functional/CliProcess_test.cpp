#include "FunctionalTestUtil.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <string>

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
        "запоминается в истории сеанса (последний — в конце).\n")) << describeProcess(result);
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
