#include "ConsoleTestUtil.hpp"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <shellapi.h>

#include "gtest/gtest.h"

namespace parserlog {
namespace native {
namespace cli {
namespace test {

namespace {

std::string g_CliExePath;

} // namespace

const std::string &cliExecutablePath()
{
    return g_CliExePath;
}

} // namespace test
} // namespace cli
} // namespace native
} // namespace parserlog

int main(int argc, char **argv)
{
    printf("Running main() from cli/test/console/main.cpp\n");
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
