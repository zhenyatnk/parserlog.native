#include <cli/SearchHistoryStore.hpp>

#include <cli/Json.hpp>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace parserlog {
namespace native {
namespace cli {

namespace {

namespace fs = std::filesystem;

// The temporary file carries the process id so that two running instances
// never write to the same temporary file (last writer wins by the rename).
std::string processIdString()
{
#ifdef _WIN32
    return std::to_string(_getpid());
#else
    return std::to_string(getpid());
#endif
}

// A JSON string literal: the two-character escapes of RFC 8259, other control
// characters as \u00xx, everything else as is (the text is already UTF-8).
std::string jsonString(const std::string &text)
{
    std::string out(1, '"');
    for (const unsigned char c : text)
    {
        switch (c)
        {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20)
            {
                char escape[8];
                std::snprintf(escape, sizeof(escape), "\\u%04x", c);
                out += escape;
            }
            else
            {
                out.push_back(static_cast<char>(c));
            }
        }
    }
    out.push_back('"');
    return out;
}

std::string serialize(const std::vector<std::string> &entries)
{
    std::string out = "{\"version\":1,\"patterns\":[";
    for (std::size_t i = 0; i < entries.size(); ++i)
    {
        if (i > 0)
            out.push_back(',');
        out += jsonString(entries[i]);
    }
    out += "]}\n";
    return out;
}

bool readWholeFile(const fs::path &path, std::string &out)
{
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open())
        return false;
    out.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    return !file.bad();
}

// The patterns of a history file. Anything but the object this store writes —
// {"version": 1, "patterns": [strings]} — reads as an empty history; unknown
// keys are ignored.
std::vector<std::string> patternsOf(std::string text)
{
    std::vector<std::string> patterns;
    // An editor may have saved the file with a UTF-8 byte order mark.
    if (text.size() >= 3 && text.compare(0, 3, "\xEF\xBB\xBF") == 0)
        text.erase(0, 3);
    json::Value root;
    try
    {
        root = json::parse(text);
    }
    catch (const json::JsonError &)
    {
        return patterns;
    }
    if (root.type != json::Value::Type::Object)
        return patterns;
    const json::Value *version = root.find("version");
    const json::Value *list = root.find("patterns");
    if (!version || version->type != json::Value::Type::Number || !version->isInteger || version->integer != 1 ||
        !list || list->type != json::Value::Type::Array)
    {
        return patterns;
    }
    for (const json::Value &item : list->array)
    {
        if (item.type != json::Value::Type::String)
            return std::vector<std::string>();
        patterns.push_back(item.string);
    }
    return patterns;
}

} // namespace

std::string defaultSearchHistoryPath()
{
#ifdef _WIN32
    // The paths of the program are narrow strings in the native encoding
    // (like argv), so the default one is produced in the same encoding.
    const char *appData = std::getenv("APPDATA");
    if (!appData || !*appData)
        return std::string();
    return (fs::path(appData) / "parserlog.native" / "search-history.json").string();
#else
    const char *dataHome = std::getenv("XDG_DATA_HOME");
    if (dataHome && *dataHome)
        return (fs::path(dataHome) / "parserlog.native" / "search-history.json").string();
    const char *home = std::getenv("HOME");
    if (!home || !*home)
        return std::string();
    return (fs::path(home) / ".local" / "share" / "parserlog.native" / "search-history.json").string();
#endif
}

SearchHistoryStore::SearchHistoryStore(const std::string &path)
    : m_Path(path)
{
}

std::vector<std::string> SearchHistoryStore::load() const
{
    std::vector<std::string> entries;
    if (!enabled())
        return entries;
    std::string text;
    if (!readWholeFile(fs::path(m_Path), text))
        return entries;
    return patternsOf(text);
}

void SearchHistoryStore::save(const std::vector<std::string> &entries) const
{
    if (!enabled())
        return;
    std::error_code ec;
    const fs::path target(m_Path);
    if (target.has_parent_path())
        fs::create_directories(target.parent_path(), ec);
    ec.clear();

    const fs::path temp = target.string() + "." + processIdString() + ".tmp";
    {
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        if (!file.is_open())
            return;
        const std::string text = serialize(entries);
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
        file.close();
        if (file.fail())
        {
            fs::remove(temp, ec);
            return;
        }
    }

    fs::rename(temp, target, ec);
    if (ec)
        fs::remove(temp, ec);
}

} // namespace cli
} // namespace native
} // namespace parserlog
