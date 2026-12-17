#include <cli/JsonConfigLoader.hpp>
#include <cli/Json.hpp>

#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#include <limits.h>
#endif

namespace parserlog {
namespace native {
namespace cli {

namespace {

const char *roleToString(FieldRole role)
{
    switch (role)
    {
    case FieldRole::Time: return "time";
    case FieldRole::Thread: return "thread";
    case FieldRole::Type: return "type";
    case FieldRole::Component: return "component";
    case FieldRole::Message: return "message";
    }
    return "unknown";
}

bool roleFromString(const std::string &name, FieldRole &role)
{
    if (name == "time") { role = FieldRole::Time; return true; }
    if (name == "thread") { role = FieldRole::Thread; return true; }
    if (name == "type") { role = FieldRole::Type; return true; }
    if (name == "component") { role = FieldRole::Component; return true; }
    if (name == "message") { role = FieldRole::Message; return true; }
    return false;
}

void requireAllowedKeys(const json::Value &object, const std::set<std::string> &allowed, const std::string &context)
{
    for (const auto &item : object.object)
    {
        if (allowed.find(item.first) == allowed.end())
            throw ConfigError("unknown key '" + item.first + "' in " + context);
    }
}

const json::Value &requireKey(const json::Value &object, const std::string &key, const std::string &context)
{
    const json::Value *value = object.find(key);
    if (!value)
        throw ConfigError("missing required key '" + key + "' in " + context);
    return *value;
}

const std::string &expectString(const json::Value &value, const std::string &name)
{
    if (value.type != json::Value::Type::String)
        throw ConfigError("'" + name + "' must be a string");
    return value.string;
}

bool expectBool(const json::Value &value, const std::string &name)
{
    if (value.type != json::Value::Type::Bool)
        throw ConfigError("'" + name + "' must be a boolean");
    return value.boolean;
}

long long expectInteger(const json::Value &value, const std::string &name)
{
    if (value.type != json::Value::Type::Number || !value.isInteger)
        throw ConfigError("'" + name + "' must be an integer");
    return value.integer;
}

void validateTimeFormat(const std::string &format)
{
    for (std::size_t i = 0; i < format.size(); ++i)
    {
        if (format[i] != '%')
            continue;
        if (i + 1 >= format.size())
            throw ConfigError("'time_format' ends with a dangling '%'");
        const char spec = format[++i];
        switch (spec)
        {
        case '%':
        case 'H':
        case 'I':
        case 'M':
        case 'S':
        case 'y':
        case 'Y':
        case 'm':
        case 'd':
        case 'p':
        case 'T':
            break;
        default:
            throw ConfigError(std::string("'time_format' contains unsupported specifier '%") + spec + "'");
        }
    }
}

} // namespace

FormatConfig parseConfigJson(const std::string &text)
{
    json::Value root;
    try
    {
        root = json::parse(text);
    }
    catch (const json::JsonError &error)
    {
        throw ConfigError(std::string("invalid JSON: ") + error.what());
    }

    if (root.type != json::Value::Type::Object)
        throw ConfigError("configuration root must be a JSON object");
    requireAllowedKeys(root, {"separator", "time_format", "thread_prefix", "thread_base", "include_non_format_lines", "fields"}, "configuration");

    FormatConfig config;
    config.separator = expectString(requireKey(root, "separator", "configuration"), "separator");
    if (config.separator.empty())
        throw ConfigError("'separator' must not be empty");

    config.timeFormat = expectString(requireKey(root, "time_format", "configuration"), "time_format");
    if (config.timeFormat.empty())
        throw ConfigError("'time_format' must not be empty");
    validateTimeFormat(config.timeFormat);

    config.threadPrefix = expectString(requireKey(root, "thread_prefix", "configuration"), "thread_prefix");

    const long long base = expectInteger(requireKey(root, "thread_base", "configuration"), "thread_base");
    if (base < 2 || base > 36)
        throw ConfigError("'thread_base' must be in range 2..36");
    config.threadBase = static_cast<int>(base);

    if (const json::Value *include = root.find("include_non_format_lines"))
        config.includeNonFormatLines = expectBool(*include, "include_non_format_lines");
    else
        config.includeNonFormatLines = true;

    const json::Value &fields = requireKey(root, "fields", "configuration");
    if (fields.type != json::Value::Type::Array)
        throw ConfigError("'fields' must be an array");
    if (fields.array.empty())
        throw ConfigError("'fields' must not be empty");

    std::set<FieldRole> seenRoles;
    config.fields.clear();
    for (std::size_t i = 0; i < fields.array.size(); ++i)
    {
        const json::Value &fieldValue = fields.array[i];
        const std::string context = "fields[" + std::to_string(i) + "]";
        if (fieldValue.type != json::Value::Type::Object)
            throw ConfigError(context + " must be an object");
        requireAllowedKeys(fieldValue, {"role", "optional", "greedy"}, context);
        const std::string &roleName = expectString(requireKey(fieldValue, "role", context), "role");
        FieldSpec spec;
        if (!roleFromString(roleName, spec.role))
            throw ConfigError("unknown role '" + roleName + "' in " + context);
        if (seenRoles.find(spec.role) != seenRoles.end())
            throw ConfigError("duplicate role '" + roleName + "' in fields");
        seenRoles.insert(spec.role);

        if (const json::Value *optional = fieldValue.find("optional"))
        {
            // The key itself is only valid for the optional component role.
            if (spec.role != FieldRole::Component)
                throw ConfigError("'optional' is only allowed for the 'component' role");
            spec.optional = expectBool(*optional, "optional");
        }
        if (const json::Value *greedy = fieldValue.find("greedy"))
        {
            // The key itself is only valid for the greedy message role.
            if (spec.role != FieldRole::Message)
                throw ConfigError("'greedy' is only allowed for the 'message' role");
            spec.greedy = expectBool(*greedy, "greedy");
            if (!spec.greedy)
                throw ConfigError("'message' must be greedy");
        }
        else if (spec.role == FieldRole::Message)
        {
            spec.greedy = true;
        }

        if (spec.role == FieldRole::Message && i + 1 != fields.array.size())
            throw ConfigError("'message' role must be the last field");
        config.fields.push_back(spec);
    }

    if (seenRoles.find(FieldRole::Time) == seenRoles.end())
        throw ConfigError("required role 'time' is missing");
    if (seenRoles.find(FieldRole::Thread) == seenRoles.end())
        throw ConfigError("required role 'thread' is missing");

    return config;
}

FormatConfig loadConfigFile(const std::string &path)
{
    std::ifstream file;
    file.open(path, std::ios::binary);
    if (!file.is_open())
        throw ConfigError("cannot open config file '" + path + "'");
    std::ostringstream buffer;
    buffer << file.rdbuf();
    if (file.bad())
        throw ConfigError("cannot read config file '" + path + "'");
    try
    {
        return parseConfigJson(buffer.str());
    }
    catch (const ConfigError &error)
    {
        throw ConfigError("config file '" + path + "': " + error.what());
    }
}

ConfigSelection selectConfig(const std::string &explicitPath, bool hasExplicit, const std::string &exeDir)
{
    ConfigSelection selection;
    if (hasExplicit)
    {
        selection.explicitProvided = true;
        selection.found = true;
        selection.useBuiltin = false;
        selection.path = explicitPath;
        return selection;
    }

    std::error_code ec;
    std::filesystem::path candidate;
    if (!exeDir.empty())
        candidate = std::filesystem::u8path(exeDir) / "parserlog.config.json";
    else
        candidate = std::filesystem::u8path("parserlog.config.json");

    const bool exists = std::filesystem::exists(candidate, ec);
    // A filesystem error other than "not found" must not silently fall back to
    // the built-in format: report it as a configuration error instead.
    if (exists || ec)
    {
        selection.found = true;
        selection.useBuiltin = false;
        selection.path = candidate.u8string();
    }
    else
    {
        selection.found = false;
        selection.useBuiltin = true;
    }
    return selection;
}

std::string getExecutableDirectory()
{
#ifdef _WIN32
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
    return std::filesystem::path(buffer).parent_path().u8string();
#else
    char buffer[PATH_MAX + 1];
    const ssize_t length = readlink("/proc/self/exe", buffer, PATH_MAX);
    if (length > 0)
    {
        buffer[length] = '\0';
        return std::filesystem::path(buffer).parent_path().string();
    }
    return std::string();
#endif
}

FormatConfig resolveConfig(const std::string &explicitPath, bool hasExplicit, const std::string &exeDir)
{
    const ConfigSelection selection = selectConfig(explicitPath, hasExplicit, exeDir);
    if (selection.useBuiltin)
        return FormatConfig::defaultConfig();
    return loadConfigFile(selection.path);
}

} // namespace cli
} // namespace native
} // namespace parserlog
