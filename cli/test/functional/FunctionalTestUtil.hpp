#pragma once

// Shared helpers of the functional tests: paths handed over from main.cpp,
// sample log/config content and a small runner around ProcessRunner.

#include "ProcessRunner.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <string>

#ifndef PARSERLOG_VERSION
#define PARSERLOG_VERSION "0.0.0-dev"
#endif

namespace parserlog {
namespace native {
namespace cli {
namespace test {

// Every CLI run is bounded: a hung executable must fail the test, not the suite.
const DWORD kCliTimeoutMs = 10000;

// Path of parserlog.native_cli.exe (first argument of the test executable).
const std::string &cliExecutablePath();

// Path of this test executable; it doubles as a helper process.
const std::string &selfExecutablePath();

inline std::string expectedVersionText()
{
    return PARSERLOG_VERSION;
}

// stdout/stderr of a Windows console process are text streams: "\n" arrives
// as "\r\n" through a pipe. Comparisons of exact output normalise the endings.
inline std::string normalizeNewlines(const std::string &text)
{
    std::string result;
    result.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n')
            continue;
        result.push_back(text[i]);
    }
    return result;
}

// One line of the built-in (tab-separated) format.
inline std::string tabLine(const std::string &time, int thread, const std::string &type, const std::string &message)
{
    return time + "\t0x" + std::to_string(thread) + "\t" + type + "\tcomp\t" + message;
}

// Small multi-thread log with six ERROR hits; used by every scenario that
// needs a valid file.
inline std::string sampleLogContent()
{
    std::string content =
        "preamble non-format line\n" +
        tabLine("12:00:02", 1, "INFO", "ordinary message 2") + "\n" +
        tabLine("12:00:03", 2, "WARN", "ERROR multi ERROR match 3") + "\n" +
        tabLine("12:00:04", 3, "INFO", "ordinary message 4") + "\n";
    for (int i = 5; i <= 40; ++i)
    {
        char time[16];
        std::snprintf(time, sizeof(time), "12:00:%02d", i % 60);
        const bool match = i % 10 == 0;
        const std::string message = (match ? "ERROR hit " : "ordinary message ") + std::to_string(i);
        content += tabLine(time, (i % 3) + 1, match ? "WARN" : "INFO", message) + "\n";
    }
    content += "trailer non-format line\n";
    return content;
}

// Valid custom configuration: pipe-separated, decimal threads with prefix T.
inline const char *validConfigJson()
{
    return R"({
  "separator": "|",
  "time_format": "%H:%M:%S",
  "thread_prefix": "T",
  "thread_base": 10,
  "include_non_format_lines": true,
  "fields": [
    { "role": "time" },
    { "role": "type" },
    { "role": "thread" },
    { "role": "component", "optional": true },
    { "role": "message", "greedy": true }
  ]
})";
}

// Syntactically broken JSON.
inline const char *invalidJsonConfig()
{
    return "{ broken json";
}

// Valid JSON that violates the schema: thread_base has the wrong type.
inline const char *invalidSchemaConfig()
{
    return R"({
  "separator": "|",
  "time_format": "%H:%M:%S",
  "thread_prefix": "T",
  "thread_base": "ten",
  "include_non_format_lines": true,
  "fields": [
    { "role": "time" },
    { "role": "thread" },
    { "role": "type" },
    { "role": "component", "optional": true },
    { "role": "message", "greedy": true }
  ]
})";
}

// Runs the CLI (or another executable) and asserts that the run completed
// within the timeout, printing the full diagnostic otherwise.
class CliRunner
{
public:
    ProcessResult run(std::initializer_list<std::string> arguments, const std::string &workingDirectory = std::string(),
                      const std::string &application = std::string()) const
    {
        ProcessRequest request;
        request.application = application.empty() ? cliExecutablePath() : application;
        request.arguments.assign(arguments);
        request.workingDirectory = workingDirectory;
        request.timeoutMs = kCliTimeoutMs;
        return runProcess(request);
    }

    static void expectCompleted(const ProcessResult &result)
    {
        ASSERT_TRUE(result.started) << describeProcess(result);
        ASSERT_FALSE(result.timedOut) << "process did not finish within the timeout\n" << describeProcess(result);
    }
};

} // namespace test
} // namespace cli
} // namespace native
} // namespace parserlog
