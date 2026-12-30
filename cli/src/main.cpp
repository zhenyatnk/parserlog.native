#include <cli/App.hpp>
#include <cli/CliArgs.hpp>
#include <cli/Clipboard.hpp>
#include <cli/JsonConfigLoader.hpp>
#include <cli/LogDocument.hpp>
#include <cli/SearchHistoryStore.hpp>
#include <cli/Terminal.hpp>

#include <filesystem>
#include <iostream>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace parserlog::native::cli;

namespace {

std::string executableDirectory(int argc, char **argv)
{
    std::string directory = getExecutableDirectory();
    if (!directory.empty())
        return directory;
    if (argc > 0 && argv && argv[0] && argv[0][0] != '\0')
    {
        std::error_code ec;
        std::filesystem::path path = std::filesystem::absolute(std::filesystem::u8path(argv[0]), ec);
        if (!ec && path.has_parent_path())
            return path.parent_path().u8string();
    }
    return std::string();
}

} // namespace

int main(int argc, char **argv)
{
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif

    const CliParseResult parsed = parseCliArgs(argc, argv);
    if (parsed.status == CliParseResult::Status::Help)
    {
        std::cout << helpText();
        return 0;
    }
    if (parsed.status == CliParseResult::Status::Version)
    {
        std::cout << versionText() << "\n";
        return 0;
    }
    if (parsed.status == CliParseResult::Status::Error)
    {
        std::cerr << "Ошибка: " << parsed.error << "\n" << usageText();
        return 2;
    }

    const std::string exeDir = executableDirectory(argc, argv);
    FormatConfig config;
    try
    {
        config = resolveConfig(parsed.options.configPath, parsed.options.hasConfig, exeDir);
    }
    catch (const ConfigError &error)
    {
        std::cerr << "Ошибка конфигурации: " << error.what() << std::endl;
        return 1;
    }
    catch (const std::exception &error)
    {
        std::cerr << "Ошибка конфигурации: " << error.what() << std::endl;
        return 1;
    }

    LogDocument document;
    std::string openError;
    if (!document.open(parsed.options.logPath, config, false, &openError))
    {
        std::cerr << "Ошибка открытия файла лога: " << openError << std::endl;
        return 1;
    }

    try
    {
        PlatformTerminal terminal;
        SystemClipboard clipboard;
        terminal.begin();
        // The history file is touched only from here on: --help, --version,
        // configuration and log errors, and a missing console leave it alone.
        // --no-history keeps the history in memory for this session only.
        std::string historyPath;
        if (!parsed.options.noHistory)
            historyPath = parsed.options.hasHistory ? parsed.options.historyPath : defaultSearchHistoryPath();
        SearchHistoryStore historyStore(historyPath);
        App app(document, terminal, clipboard, parsed.options.noHistory ? nullptr : &historyStore);
        app.run();
    }
    catch (const std::exception &error)
    {
        std::cerr << "Ошибка: " << error.what() << std::endl;
        return 1;
    }
    return 0;
}
