#include <cli/SearchHistoryStore.hpp>

#include <cli/SearchHistory.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "TestUtil.hpp"

using namespace parserlog::native::cli;
using parserlog::native::cli::test::TempDir;
using parserlog::native::cli::test::TempFile;
using parserlog::native::cli::test::writeFile;

namespace {

namespace fs = std::filesystem;

using Entries = std::vector<std::string>;

// Every kind of text the writer has to cope with: the empty pattern (an
// ordinary entry), whitespace that must not be trimmed, non-ASCII kept as is,
// the two escaped characters, the named control escapes and a bare control.
const Entries kRoundTrip = {"", "ERROR ", "ж", "a\"b", "back\\slash", "tab\t", "line\n", "\x01"};

const char kRoundTripFile[] = "{\"version\":1,\"patterns\":[\"\",\"ERROR \",\"ж\",\"a\\\"b\",\"back\\\\slash\",\"tab\\t\",\"line\\n\",\"\\u0001\"]}\n";

std::string readFile(const std::string &path)
{
    std::ifstream file(fs::path(path), std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

std::vector<std::string> directoryEntries(const std::string &directory)
{
    std::vector<std::string> names;
    for (const auto &entry : fs::directory_iterator(fs::path(directory)))
        names.push_back(entry.path().filename().string());
    std::sort(names.begin(), names.end());
    return names;
}

// The file as the store writes it, for the tests that read a prepared file.
std::string historyFile(const Entries &entries)
{
    std::string text = "{\"version\":1,\"patterns\":[";
    for (std::size_t i = 0; i < entries.size(); ++i)
    {
        if (i > 0)
            text.push_back(',');
        text += "\"" + entries[i] + "\"";
    }
    return text + "]}\n";
}

Entries numberedEntries(std::size_t count)
{
    Entries entries;
    for (std::size_t i = 0; i < count; ++i)
        entries.push_back("p" + std::to_string(i));
    return entries;
}

// The store is told to save into `path`; the caller then checks what happened.
Entries loadFrom(const std::string &path)
{
    return SearchHistoryStore(path).load();
}

} // namespace

TEST(SearchHistoryStoreTest, StoreKeepsTheGivenPathAndIsEnabledByIt)
{
    const SearchHistoryStore disabled;
    EXPECT_FALSE(disabled.enabled());
    EXPECT_TRUE(disabled.path().empty());

    const SearchHistoryStore enabled("some/history.json");
    EXPECT_TRUE(enabled.enabled());
    EXPECT_EQ("some/history.json", enabled.path());
}

TEST(SearchHistoryStoreTest, RoundTripKeepsEmptyWhitespaceNonAsciiAndEscapes)
{
    TempDir dir("history_store");
    const std::string path = dir.path() + "/search-history.json";
    const SearchHistoryStore store(path);

    store.save(kRoundTrip);
    EXPECT_EQ(kRoundTripFile, readFile(path));
    EXPECT_EQ(kRoundTrip, store.load());
    EXPECT_EQ(kRoundTrip, loadFrom(path));
}

TEST(SearchHistoryStoreTest, SaveWritesEmptyHistoryAsEmptyPatterns)
{
    TempDir dir("history_store");
    const std::string path = dir.path() + "/search-history.json";
    const SearchHistoryStore store(path);

    store.save(Entries());
    EXPECT_EQ("{\"version\":1,\"patterns\":[]}\n", readFile(path));
    EXPECT_TRUE(store.load().empty());
}

TEST(SearchHistoryStoreTest, LoadReadsCrlfMultilineAndBomPrefixedJson)
{
    TempDir dir("history_store");
    const std::string crlf = dir.writeFile("crlf.json", "{\r\n  \"version\": 1,\r\n  \"patterns\": [\"ERR\", \"WARN\"]\r\n}\r\n");
    EXPECT_EQ((Entries({"ERR", "WARN"})), loadFrom(crlf));

    const std::string bom = dir.writeFile("bom.json", "\xEF\xBB\xBF" + historyFile({"INFO"}));
    EXPECT_EQ((Entries({"INFO"})), loadFrom(bom));
}

TEST(SearchHistoryStoreTest, LoadReadsEscapesWrittenByOtherTools)
{
    TempDir dir("history_store");
    // Escaped non-ASCII and the forward slash escape are decoded by the parser.
    const std::string path = dir.writeFile("esc.json", "{\"version\":1,\"patterns\":[\"\\u0436\",\"a\\/b\"]}");
    EXPECT_EQ((Entries({"ж", "a/b"})), loadFrom(path));
}

TEST(SearchHistoryStoreTest, LoadOfMissingFileIsEmptyAndCreatesNothing)
{
    TempDir dir("history_store");
    const std::string path = dir.path() + "/nested/search-history.json";
    EXPECT_TRUE(loadFrom(path).empty());
    EXPECT_FALSE(fs::exists(fs::path(path)));
    EXPECT_TRUE(directoryEntries(dir.path()).empty());
}

TEST(SearchHistoryStoreTest, LoadOfBrokenOrForeignFileIsEmpty)
{
    TempDir dir("history_store");
    const std::string broken[] = {
        "",                 // empty file
        "{ broken",         // not JSON
        "{\"version\":1,\"patterns\":[\"a\", \"b\"]} trailing",
        "[]",               // not an object
        "\"string\"",
        "42",
        "null",
        "{}",               // no keys
        "{\"version\":1}",  // no patterns
        "{\"patterns\":[\"a\"]}",  // no version
        "{\"version\":2,\"patterns\":[\"a\"]}",
        "{\"version\":\"1\",\"patterns\":[\"a\"]}",
        "{\"version\":1.5,\"patterns\":[\"a\"]}",
        "{\"version\":true,\"patterns\":[\"a\"]}",
        "{\"version\":1,\"patterns\":\"a\"}",
        "{\"version\":1,\"patterns\":{\"0\":\"a\"}}",
        "{\"version\":1,\"patterns\":[1]}",
        "{\"version\":1,\"patterns\":[null]}",
        "{\"version\":1,\"patterns\":[\"a\",]}",
        "{\"version\":1,\"patterns\":[\"unterminated]}",
    };
    for (const std::string &content : broken)
    {
        const std::string path = dir.writeFile("broken.json", content);
        EXPECT_TRUE(loadFrom(path).empty()) << content;
    }
}

TEST(SearchHistoryStoreTest, LoadIgnoresUnknownKeys)
{
    TempDir dir("history_store");
    const std::string path = dir.writeFile("extra.json",
                                           "{\"note\":\"written by hand\",\"version\":1,\"patterns\":[\"a\",\"\"],\"future\":[1,2]}");
    EXPECT_EQ((Entries({"a", ""})), loadFrom(path));
}

TEST(SearchHistoryStoreTest, DisabledStoreDoesNothing)
{
    const SearchHistoryStore store;
    EXPECT_TRUE(store.load().empty());
    EXPECT_NO_THROW(store.save(Entries({"a"})));
    EXPECT_NO_THROW(store.save(Entries()));
}

TEST(SearchHistoryStoreTest, SaveCreatesMissingDirectoriesAndLeavesNoTempFile)
{
    TempDir dir("history_store");
    const std::string path = dir.path() + "/a/b/search-history.json";
    const SearchHistoryStore store(path);

    store.save(Entries({"ERROR"}));
    EXPECT_EQ(historyFile({"ERROR"}), readFile(path));
    EXPECT_EQ((std::vector<std::string>{"search-history.json"}), directoryEntries(dir.path() + "/a/b"));
    EXPECT_EQ((std::vector<std::string>{"a"}), directoryEntries(dir.path()));
}

TEST(SearchHistoryStoreTest, SaveReplacesPreviousContentAndLeavesNoTempFile)
{
    TempDir dir("history_store");
    const std::string path = dir.path() + "/search-history.json";
    const SearchHistoryStore store(path);

    store.save(numberedEntries(30));
    store.save(Entries({"ERR", "", "WARN"}));
    EXPECT_EQ(historyFile({"ERR", "", "WARN"}), readFile(path));
    EXPECT_EQ((std::vector<std::string>{"search-history.json"}), directoryEntries(dir.path()));
    EXPECT_EQ((Entries({"ERR", "", "WARN"})), loadFrom(path));
}

TEST(SearchHistoryStoreTest, SaveIntoUnavailableDirectoryIsSilent)
{
    // The parent of the history file is a regular file: no directory can be
    // created there and nothing can be written.
    TempDir dir("history_store");
    const std::string log = dir.writeFile("file.log", "log line\n");
    const SearchHistoryStore store(log + "/history.json");

    EXPECT_TRUE(store.load().empty());
    EXPECT_NO_THROW(store.save(Entries({"ERROR"})));
    EXPECT_EQ((std::vector<std::string>{"file.log"}), directoryEntries(dir.path()));
    EXPECT_EQ("log line\n", readFile(log));
}

TEST(SearchHistoryStoreTest, SaveOverDirectoryPathIsSilentAndRemovesTempFile)
{
    // The target itself is a directory: the temporary file is written next to
    // it, the rename fails, and the temporary file must be gone afterwards.
    TempDir dir("history_store");
    const SearchHistoryStore store(dir.path());

    EXPECT_TRUE(store.load().empty());
    EXPECT_NO_THROW(store.save(Entries({"ERROR"})));
    const std::string prefix = fs::path(dir.path()).filename().string() + ".";
    for (const auto &entry : fs::directory_iterator(fs::temp_directory_path()))
    {
        const std::string name = entry.path().filename().string();
        EXPECT_FALSE(name.rfind(prefix, 0) == 0) << name;
    }
}

TEST(SearchHistoryStoreTest, DefaultPathEndsWithParserlogDirectoryAndFileName)
{
    const std::string path = defaultSearchHistoryPath();
#ifdef _WIN32
    const char *appData = std::getenv("APPDATA");
    if (!appData || !*appData)
        GTEST_SKIP() << "APPDATA is not set";
    EXPECT_EQ((fs::path(appData) / "parserlog.native" / "search-history.json").string(), path);
#else
    const char *dataHome = std::getenv("XDG_DATA_HOME");
    const char *home = std::getenv("HOME");
    if ((!dataHome || !*dataHome) && (!home || !*home))
        GTEST_SKIP() << "neither XDG_DATA_HOME nor HOME is set";
    const fs::path expected = (dataHome && *dataHome) ? fs::path(dataHome) / "parserlog.native" / "search-history.json"
                                                      : fs::path(home) / ".local" / "share" / "parserlog.native" / "search-history.json";
    EXPECT_EQ(expected.string(), path);
#endif
    EXPECT_EQ("search-history.json", fs::path(path).filename().string());
    EXPECT_EQ("parserlog.native", fs::path(path).parent_path().filename().string());
    EXPECT_TRUE(fs::path(path).is_absolute());
}

TEST(SearchHistoryStoreTest, LoadedFileFeedsSearchHistoryWithLimit)
{
    // The store reads what is in the file; the limit of 100 belongs to the
    // history, which is what App feeds with load().
    TempDir dir("history_store");
    const Entries hundredOne = numberedEntries(SearchHistory::kMaxEntries + 1);
    const std::string path = dir.writeFile("many.json", historyFile(hundredOne));
    ASSERT_EQ(hundredOne.size(), loadFrom(path).size());

    SearchHistory history;
    history.setEntries(loadFrom(path));
    EXPECT_EQ(SearchHistory::kMaxEntries, history.entries().size());
    ASSERT_TRUE(history.last().has_value());
    EXPECT_EQ(hundredOne.back(), history.last().value());
}
