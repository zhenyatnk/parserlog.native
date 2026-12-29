#include "FunctionalTestUtil.hpp"

#include <shellapi.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "gtest/gtest.h"

namespace parserlog {
namespace native {
namespace cli {
namespace test {

namespace {

std::string g_CliExePath;
std::string g_SelfExePath;

std::string modulePathUtf8()
{
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;)
    {
        const DWORD length = GetModuleFileNameW(nullptr, &buffer[0], static_cast<DWORD>(buffer.size()));
        if (length == 0)
            return std::string();
        if (length < buffer.size())
        {
            buffer.resize(length);
            break;
        }
        buffer.resize(buffer.size() * 2);
    }
    return wideToUtf8(buffer);
}

// Helper mode used by ProcessRunner_test.cpp: prints a line, sleeps and
// finishes, so that a timeout can be provoked without any external tool.
int emitThenSleep(const char *milliseconds)
{
    const DWORD duration = static_cast<DWORD>(std::strtoul(milliseconds, nullptr, 10));
    std::printf("helper: started\n");
    std::fflush(stdout);
    Sleep(duration);
    std::printf("helper: finished\n");
    std::fflush(stdout);
    return 0;
}

} // namespace

const std::string &cliExecutablePath()
{
    return g_CliExePath;
}

const std::string &selfExecutablePath()
{
    return g_SelfExePath;
}

} // namespace test
} // namespace cli
} // namespace native
} // namespace parserlog

int main(int argc, char **argv)
{
    parserlog::native::cli::test::g_SelfExePath = parserlog::native::cli::test::modulePathUtf8();
    if (argc == 3 && std::strcmp(argv[1], "--emit-then-sleep") == 0)
        return parserlog::native::cli::test::emitThenSleep(argv[2]);

    printf("Running main() from cli/test/functional/main.cpp\n");

    // The first argument is the CLI executable under test; gtest must not see it.
    // It is taken from the wide command line so that non-ASCII paths survive.
    int wideArgc = 0;
    LPWSTR *wideArgv = CommandLineToArgvW(GetCommandLineW(), &wideArgc);
    if (wideArgv)
    {
        if (wideArgc > 1)
            parserlog::native::cli::test::g_CliExePath = parserlog::native::cli::test::wideToUtf8(wideArgv[1]);
        LocalFree(wideArgv);
    }
    std::vector<char *> args(argv, argv + argc);
    if (args.size() > 1)
        args.erase(args.begin() + 1);
    int gtestArgc = static_cast<int>(args.size());
    testing::InitGoogleTest(&gtestArgc, args.data());
    return RUN_ALL_TESTS();
}
