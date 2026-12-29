#include "ProcessRunner.hpp"

#include "FunctionalTestUtil.hpp"

#include <gtest/gtest.h>

#include <string>

#include "../TestUtil.hpp"

using namespace parserlog::native::cli::test;

namespace {

ProcessRequest helperRequest(DWORD sleepMs, DWORD timeoutMs)
{
    ProcessRequest request;
    request.application = selfExecutablePath();
    request.arguments = {"--emit-then-sleep", std::to_string(sleepMs)};
    request.timeoutMs = timeoutMs;
    return request;
}

} // namespace

TEST(ProcessRunnerTest, QuoteArgumentFollowsCommandLineToArgvW)
{
    EXPECT_EQ(L"plain", quoteArgument(L"plain"));
    EXPECT_EQ(L"\"a b\"", quoteArgument(L"a b"));
    EXPECT_EQ(L"\"\"", quoteArgument(L""));
    EXPECT_EQ(L"\"say \\\"hi\\\"\"", quoteArgument(L"say \"hi\""));
    // Backslashes are literal unless they precede a quote or end a quoted argument.
    EXPECT_EQ(L"C:\\path\\", quoteArgument(L"C:\\path\\"));
    EXPECT_EQ(L"\"C:\\path with space\\\\\"", quoteArgument(L"C:\\path with space\\"));
    EXPECT_EQ(L"\"a\\\\\\\"b\"", quoteArgument(L"a\\\"b"));
}

TEST(ProcessRunnerTest, BuildCommandLinePlacesApplicationFirst)
{
    const std::vector<std::wstring> arguments = {L"--config", L"c:\\dir with space\\cfg.json", L"-имя.log"};
    EXPECT_EQ(L"cli.exe --config \"c:\\dir with space\\cfg.json\" -имя.log", buildCommandLine(L"cli.exe", arguments));
}

TEST(ProcessRunnerTest, CapturesExitCodeAndStdOut)
{
    const ProcessResult result = runProcess(helperRequest(0, 5000));
    ASSERT_TRUE(result.started) << describeProcess(result);
    ASSERT_FALSE(result.timedOut) << describeProcess(result);
    EXPECT_EQ(0u, result.exitCode);
    EXPECT_EQ("helper: started\nhelper: finished\n", normalizeNewlines(result.out));
    EXPECT_TRUE(result.err.empty());
}

TEST(ProcessRunnerTest, TerminatesHungProcessWithDiagnostic)
{
    const ProcessRequest request = helperRequest(60000, 300);
    const ProcessResult result = runProcess(request);
    ASSERT_TRUE(result.started) << describeProcess(result);
    ASSERT_TRUE(result.timedOut) << "expected the run to hit the timeout\n" << describeProcess(result);
    EXPECT_NE(0u, result.exitCode);
    EXPECT_EQ(300u, result.timeoutMs);
    // The timeout must be enforced promptly: the helper would sleep for a minute.
    EXPECT_LT(result.elapsedMs, 10000u) << describeProcess(result);
    // Output accumulated before the kill is preserved for the diagnostic.
    EXPECT_NE(std::string::npos, result.out.find("helper: started")) << describeProcess(result);
    EXPECT_EQ(std::string::npos, result.out.find("helper: finished"));

    const std::string diagnostic = describeProcess(result);
    EXPECT_NE(std::string::npos, diagnostic.find("--emit-then-sleep 60000")) << diagnostic;
    EXPECT_NE(std::string::npos, diagnostic.find("timeout: 300 ms")) << diagnostic;
    EXPECT_NE(std::string::npos, diagnostic.find("helper: started")) << diagnostic;
    EXPECT_NE(std::string::npos, diagnostic.find("terminated after the timeout")) << diagnostic;
}

TEST(ProcessRunnerTest, SeparatesStdOutFromStdErr)
{
    // The CLI prints errors to stderr only; stdout must stay empty.
    const ProcessResult result = CliRunner().run({});
    CliRunner::expectCompleted(result);
    EXPECT_EQ(2u, result.exitCode) << describeProcess(result);
    EXPECT_TRUE(result.out.empty()) << describeProcess(result);
    EXPECT_FALSE(result.err.empty());
}

TEST(ProcessRunnerTest, ReportsUnstartableExecutable)
{
    TempDir dir("functional_missing_exe");
    ProcessRequest request;
    request.application = dir.path() + "\\parserlog_cli_missing.exe";
    request.timeoutMs = 1000;
    const ProcessResult result = runProcess(request);
    EXPECT_FALSE(result.started);
    EXPECT_FALSE(result.startError.empty());
    EXPECT_FALSE(result.timedOut);
}

TEST(ProcessRunnerTest, AppliesWorkingDirectory)
{
    // With the log relative to the working directory the CLI reaches the
    // interactive-mode check (and fails there, since there is no console)
    // instead of reporting a missing file.
    TempDir dir("functional_cwd");
    const std::string logPath = dir.writeFile("relative.log", sampleLogContent());
    const ProcessResult result = CliRunner().run({"relative.log"}, dir.path());
    CliRunner::expectCompleted(result);
    EXPECT_EQ(1u, result.exitCode) << describeProcess(result);
    EXPECT_EQ(std::string::npos, result.err.find("Ошибка открытия файла лога")) << describeProcess(result);
    EXPECT_FALSE(result.err.empty());
}

TEST(ProcessRunnerTest, PassesArgumentsWithSpaces)
{
    TempDir dir("functional_spaces");
    const std::string logPath = dir.writeFile("log with spaces.log", sampleLogContent());
    const ProcessResult result = CliRunner().run({logPath});
    CliRunner::expectCompleted(result);
    EXPECT_EQ(1u, result.exitCode) << describeProcess(result);
    EXPECT_EQ(std::string::npos, result.err.find("Ошибка открытия файла лога")) << describeProcess(result);
}
