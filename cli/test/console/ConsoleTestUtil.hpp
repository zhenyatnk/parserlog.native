#pragma once

// Shared helpers of the console-level tests: the CLI path handed over by
// main.cpp, the sample log and the real clipboard reader.

#include "PseudoConsole.hpp"

#include "../ScenarioHarness.hpp"

#include <cli/CopyTextBuilder.hpp>

#include <gtest/gtest.h>

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace parserlog {
namespace native {
namespace cli {
namespace test {

// Path of parserlog.native_cli.exe (first argument of the test executable).
const std::string &cliExecutablePath();

// Default pseudo console size of the scenarios (matches the golden screens).
const int kConsoleWidth = 140;
const int kConsoleHeight = 26;

// 40 lines of three threads with an "ERROR hit" every tenth line: four
// matches (lines 10, 20, 30, 40). The same content is used to compute the
// text the CLI is expected to copy, so it is kept as plain lines.
inline std::vector<std::string> consoleLogLines()
{
    std::vector<std::string> lines;
    for (int i = 1; i <= 40; ++i)
    {
        char time[16];
        std::snprintf(time, sizeof(time), "12:00:%02d", i % 60);
        const bool match = i % 10 == 0;
        const std::string message = (match ? "ERROR hit " : "ordinary message ") + std::to_string(i);
        lines.push_back(tabLine(time, (i % 3) + 1, match ? "WARN" : "INFO", message));
    }
    return lines;
}

inline std::string joinLines(const std::vector<std::string> &lines, std::size_t from, std::size_t to, const std::string &separator)
{
    std::string result;
    for (std::size_t i = from; i <= to && i < lines.size(); ++i)
    {
        if (i > from)
            result += separator;
        result += lines[i];
    }
    return result;
}

// Arguments of the CLI for a scenario: the log plus the history option. The
// tests must neither read nor write the real profile of the user, so every
// scenario runs with --no-history unless it names its own history file.
inline std::vector<std::string> consoleArguments(const std::string &logPath, const std::string &historyPath = std::string())
{
    if (historyPath.empty())
        return {"--no-history", logPath};
    return {"--history", historyPath, logPath};
}

// Starts the CLI on a temp log inside a pseudo console of the default size.
class ConsoleCli
{
public:
    ConsoleCli()
        : m_Log(joinLines(consoleLogLines(), 0, 39, "\n") + "\n", "console")
    {
    }

    bool start(std::string *error, int width = kConsoleWidth, int height = kConsoleHeight)
    {
        return m_Session.start(cliExecutablePath(), consoleArguments(m_Log.path()), std::string(), width, height, error);
    }

    ConsoleSession &session() { return m_Session; }
    const ConsoleSession &session() const { return m_Session; }
    const std::vector<std::string> &lines() const { return m_Lines; }

private:
    std::vector<std::string> m_Lines = consoleLogLines();
    TempFile m_Log;
    ConsoleSession m_Session;
};

// Reads CF_UNICODETEXT from the system clipboard as UTF-8. Overwrites
// nothing, but the test that copies into the clipboard does (see README).
inline bool readClipboardUtf8(std::string *text, std::string *error)
{
    if (!OpenClipboard(nullptr))
    {
        if (error)
            *error = "OpenClipboard failed with error " + std::to_string(GetLastError());
        return false;
    }
    bool ok = false;
    const HANDLE data = GetClipboardData(CF_UNICODETEXT);
    if (data)
    {
        const wchar_t *wide = static_cast<const wchar_t *>(GlobalLock(data));
        if (wide)
        {
            const std::wstring value(wide);
            GlobalUnlock(data);
            const int length = WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
            if (text)
            {
                text->assign(static_cast<std::size_t>(length), '\0');
                if (length > 0)
                    WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), &(*text)[0], length, nullptr, nullptr);
            }
            ok = true;
        }
        else if (error)
        {
            *error = "GlobalLock failed";
        }
    }
    else if (error)
    {
        *error = "GetClipboardData(CF_UNICODETEXT) failed with error " + std::to_string(GetLastError());
    }
    CloseClipboard();
    return ok;
}

} // namespace test
} // namespace cli
} // namespace native
} // namespace parserlog
