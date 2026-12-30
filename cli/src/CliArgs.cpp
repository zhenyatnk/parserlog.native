#include <cli/CliArgs.hpp>

#include <sstream>

#ifndef PARSERLOG_VERSION
#define PARSERLOG_VERSION "0.0.0-dev"
#endif

namespace parserlog {
namespace native {
namespace cli {

std::string versionText()
{
    return PARSERLOG_VERSION;
}

std::string usageText()
{
    return "Использование: parserlog.native_cli [--config <путь>] [--history <файл> | --no-history] <файл лога>\n";
}

std::string helpText()
{
    std::ostringstream out;
    out << usageText();
    out << "\n"
        << "Интерактивный просмотрщик файлов трассировочного лога.\n"
        << "\n"
        << "Аргументы:\n"
        << "  <файл лога>            Путь к файлу лога (ровно один позиционный аргумент).\n"
        << "\n"
        << "Опции:\n"
        << "  -h, --help             Показать эту справку и выйти.\n"
        << "  --version              Показать версию сборки и выйти.\n"
        << "  --config <путь>        JSON-файл со схемой формата лога. Указывается\n"
        << "                         не более одного раза; файл должен существовать\n"
        << "                         и проходить проверку схемы.\n"
        << "  --history <файл>       Файл истории шаблонов поиска (JSON) вместо стандартного\n"
        << "                         в профиле пользователя: %APPDATA%\\parserlog.native\\\n"
        << "                         search-history.json в Windows или\n"
        << "                         $XDG_DATA_HOME/parserlog.native/search-history.json\n"
        << "                         в POSIX. Хранит шаблоны открытым текстом. Не более\n"
        << "                         одного раза и не вместе с --no-history.\n"
        << "  --no-history           Не читать и не записывать историю шаблонов поиска —\n"
        << "                         только в памяти за сеанс. Не более одного раза и не\n"
        << "                         вместе с --history.\n"
        << "  --                     Завершить список опций (для путей, начинающихся с '-').\n"
        << "\n"
        << "Выбор конфигурации:\n"
        << "  1. Если задан --config, используется только этот файл.\n"
        << "  2. Иначе при наличии используется parserlog.config.json рядом с\n"
        << "     исполняемым файлом (ошибка в этом файле не игнорируется).\n"
        << "  3. Иначе используется встроенный формат.\n"
        << "\n"
        << "Горячие клавиши:\n"
        << "  /                      Начать ввод шаблона поиска (regex ECMAScript) с\n"
        << "                         подстановкой последнего применённого шаблона\n"
        << "                         (в том числе после сброса поиска);\n"
        << "                         клавиша распознаётся независимо от раскладки.\n"
        << "                         Пустой шаблон совпадает со всеми строками.\n"
        << "  Shift+/                Начать ввод шаблона с пустой строки (очистить\n"
        << "                         подставленный прежний шаблон).\n"
        << "                         В режиме ввода вводит символ (например, '?').\n"
        << "  Enter                  Применить введённый шаблон. Успешно применённый шаблон\n"
        << "                         запоминается в истории шаблонов (последний — в конце)\n"
        << "                         и сохраняется в файле истории между запусками.\n"
        << "  Esc                    Отменить ввод; в обычном режиме сбросить поиск.\n"
        << "  r                      Сброс поиска, результатов, выделения, окружения и пометок;\n"
        << "                         история шаблонов сохраняется.\n"
        << "  Up/Down, k/j           Перейти к предыдущей/следующей найденной строке.\n"
        << "                         В режиме ввода Up/Down листают историю шаблонов:\n"
        << "                         Up — более старый шаблон, Down — более новый.\n"
        << "  PgUp/PgDn              Перейти на экран вверх/вниз.\n"
        << "  Home/End, g/G          Перейти к первой/последней найденной строке.\n"
        << "  n/N                    Перейти к следующей/предыдущей найденной строке (по кругу).\n"
        << "  Left/Right             Прокрутить колонку текста по горизонтали на один символ.\n"
        << "  t                      Переключить окружение: все потоки / поток выделенной строки.\n"
        << "  Ctrl+C                 Скопировать исходный текст текущих до 11 строк окружения.\n"
        << "  Ctrl+M                 Пометить/снять пометку текущей найденной группы.\n"
        << "  Ctrl+Shift+C           Скопировать все помеченные группы в порядке файла\n"
        << "                         с разделителем '-----'.\n"
        << "  q                      Выйти и восстановить терминал.\n";
    return out.str();
}

CliParseResult parseCliArgs(int argc, char **argv)
{
    CliParseResult result;
    bool hasPositional = false;
    bool endOfOptions = false;
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i] ? argv[i] : "";
        if (!endOfOptions && arg == "--")
        {
            endOfOptions = true;
            continue;
        }
        if (!endOfOptions && (arg == "--help" || arg == "-h"))
        {
            result.status = CliParseResult::Status::Help;
            result.options.help = true;
            return result;
        }
        if (!endOfOptions && arg == "--version")
        {
            result.status = CliParseResult::Status::Version;
            return result;
        }
        if (!endOfOptions && arg == "--config")
        {
            if (result.options.hasConfig)
            {
                result.status = CliParseResult::Status::Error;
                result.error = "опция '--config' указана более одного раза";
                return result;
            }
            if (i + 1 >= argc)
            {
                result.status = CliParseResult::Status::Error;
                result.error = "опция '--config' требует значения";
                return result;
            }
            const std::string value = argv[i + 1] ? argv[i + 1] : "";
            if (value.empty())
            {
                result.status = CliParseResult::Status::Error;
                result.error = "опция '--config' требует непустого значения";
                return result;
            }
            result.options.hasConfig = true;
            result.options.configPath = value;
            ++i;
            continue;
        }
        if (!endOfOptions && arg == "--no-history")
        {
            if (result.options.noHistory)
            {
                result.status = CliParseResult::Status::Error;
                result.error = "опция '--no-history' указана более одного раза";
                return result;
            }
            if (result.options.hasHistory)
            {
                result.status = CliParseResult::Status::Error;
                result.error = "опции '--history' и '--no-history' нельзя указывать вместе";
                return result;
            }
            result.options.noHistory = true;
            continue;
        }
        if (!endOfOptions && arg == "--history")
        {
            if (result.options.hasHistory)
            {
                result.status = CliParseResult::Status::Error;
                result.error = "опция '--history' указана более одного раза";
                return result;
            }
            if (result.options.noHistory)
            {
                result.status = CliParseResult::Status::Error;
                result.error = "опции '--history' и '--no-history' нельзя указывать вместе";
                return result;
            }
            if (i + 1 >= argc)
            {
                result.status = CliParseResult::Status::Error;
                result.error = "опция '--history' требует значения";
                return result;
            }
            const std::string value = argv[i + 1] ? argv[i + 1] : "";
            if (value.empty())
            {
                result.status = CliParseResult::Status::Error;
                result.error = "опция '--history' требует непустого значения";
                return result;
            }
            result.options.hasHistory = true;
            result.options.historyPath = value;
            ++i;
            continue;
        }
        if (!endOfOptions && arg.size() > 1 && arg[0] == '-')
        {
            result.status = CliParseResult::Status::Error;
            result.error = "неизвестная опция '" + arg + "'";
            return result;
        }
        if (hasPositional)
        {
            result.status = CliParseResult::Status::Error;
            result.error = "лишний аргумент '" + arg + "'";
            return result;
        }
        if (arg.empty())
        {
            result.status = CliParseResult::Status::Error;
            result.error = "путь к файлу лога не должен быть пустым";
            return result;
        }
        hasPositional = true;
        result.options.logPath = arg;
    }
    if (!hasPositional)
    {
        result.status = CliParseResult::Status::Error;
        result.error = "не указан путь к файлу лога";
        return result;
    }
    result.status = CliParseResult::Status::Ok;
    return result;
}

} // namespace cli
} // namespace native
} // namespace parserlog
