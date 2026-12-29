#pragma once

// Sample logs shared by the scenario and golden-screen tests. All files use
// the built-in (tab-separated) format.

#include "ScenarioHarness.hpp"

#include <cstdio>
#include <string>

namespace parserlog {
namespace native {
namespace cli {
namespace test {

// 21 physical lines of three threads; lines 1, 5 and 17 are non-format lines,
// lines 3, 6, 10, 14 and 21 contain "ERROR".
inline std::string sampleLogContent()
{
    return "preamble raw line\n" +
           tabLine("12:00:02", 1, "INFO", "ordinary message 2") + "\n" +
           tabLine("12:00:03", 2, "WARN", "ERROR multi ERROR match 3") + "\n" +
           tabLine("12:00:04", 3, "INFO", "ordinary message 4") + "\n" +
           "separator non-format\n" +
           tabLine("12:00:06", 1, "WARN", "ERROR hit 6") + "\n" +
           tabLine("12:00:07", 2, "INFO", "ordinary message 7") + "\n" +
           tabLine("12:00:08", 3, "INFO", "ordinary message 8") + "\n" +
           tabLine("12:00:09", 1, "INFO", "ordinary message 9") + "\n" +
           tabLine("12:00:10", 2, "WARN", "ERROR hit 10") + "\n" +
           tabLine("12:00:11", 3, "INFO", "ordinary message 11") + "\n" +
           tabLine("12:00:12", 1, "INFO", "ordinary message 12") + "\n" +
           tabLine("12:00:13", 2, "INFO", "ordinary message 13") + "\n" +
           tabLine("12:00:14", 3, "WARN", "ERROR hit 14") + "\n" +
           tabLine("12:00:15", 1, "INFO", "ordinary message 15") + "\n" +
           tabLine("12:00:16", 2, "INFO", "ordinary message 16") + "\n" +
           "trailer non-format\n" +
           tabLine("12:00:18", 3, "INFO", "ordinary message 18") + "\n" +
           tabLine("12:00:19", 1, "INFO", "ordinary message 19") + "\n" +
           tabLine("12:00:20", 2, "INFO", "ordinary message 20") + "\n" +
           tabLine("12:00:21", 3, "WARN", "ERROR hit 21") + "\n";
}

// Four lines, two ERROR hits; used by the input-mode scenarios.
inline std::string inputLogContent()
{
    return tabLine("12:00:01", 1, "INFO", "ordinary line 1") + "\n" +
           tabLine("12:00:02", 2, "WARN", "ERROR target 2") + "\n" +
           tabLine("12:00:03", 1, "INFO", "ordinary line 3") + "\n" +
           tabLine("12:00:04", 2, "WARN", "ERROR target 4") + "\n";
}

// 20 lines; lines 3 and 10 carry a message far wider than any column, so the
// text column has to scroll horizontally.
inline std::string longLineLogContent()
{
    const std::string longMessage = std::string(70, 'a') + "ERROR target " + std::string(50, 'z');
    std::string content;
    for (int i = 1; i <= 20; ++i)
    {
        char time[16];
        std::snprintf(time, sizeof(time), "12:00:%02d", i);
        const bool longLine = i == 3 || i == 10;
        const std::string message = longLine ? longMessage + " " + std::to_string(i) : "short " + std::to_string(i);
        content += tabLine(time, (i % 3) + 1, longLine ? "WARN" : "INFO", message) + "\n";
    }
    return content;
}

// 200 lines with an ERROR hit every tenth line; exercises the centered list
// scrolling and the context window at various heights.
inline std::string largeLogContent()
{
    std::string content;
    for (int i = 1; i <= 200; ++i)
    {
        char time[16];
        std::snprintf(time, sizeof(time), "12:00:%02d", i % 60);
        const bool match = i % 10 == 0;
        const std::string message = (match ? "ERROR hit " : "ordinary ") + std::to_string(i);
        content += tabLine(time, (i % 3) + 1, match ? "WARN" : "INFO", message) + "\n";
    }
    return content;
}

} // namespace test
} // namespace cli
} // namespace native
} // namespace parserlog
