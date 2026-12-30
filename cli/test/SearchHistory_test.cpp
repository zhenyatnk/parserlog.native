#include <cli/SearchHistory.hpp>

#include <gtest/gtest.h>

#include <string>
#include <vector>

using namespace parserlog::native::cli;

namespace {

using Entries = std::vector<std::string>;

SearchHistory historyWith(const Entries &patterns)
{
    SearchHistory history;
    for (const std::string &pattern : patterns)
        history.add(pattern);
    return history;
}

// 'older' must move and land on the expected entry.
void expectOlder(const SearchHistory &history, const std::string &current, const std::string &expected)
{
    std::string out;
    EXPECT_TRUE(history.older(current, out)) << "older('" << current << "')";
    EXPECT_EQ(expected, out) << "older('" << current << "')";
}

// 'newer' must move and land on the expected entry.
void expectNewer(const SearchHistory &history, const std::string &current, const std::string &expected)
{
    std::string out;
    EXPECT_TRUE(history.newer(current, out)) << "newer('" << current << "')";
    EXPECT_EQ(expected, out) << "newer('" << current << "')";
}

} // namespace

TEST(SearchHistoryTest, EmptyHistoryHasNoEntriesAndNoNeighbours)
{
    const SearchHistory history;
    EXPECT_TRUE(history.empty());
    EXPECT_TRUE(history.entries().empty());
    EXPECT_FALSE(history.last().has_value());

    std::string out = "keep";
    EXPECT_FALSE(history.older("", out));
    EXPECT_FALSE(history.older("anything", out));
    EXPECT_FALSE(history.newer("", out));
    EXPECT_FALSE(history.newer("anything", out));
    EXPECT_EQ("keep", out);
}

TEST(SearchHistoryTest, AddAppendsInApplicationOrder)
{
    SearchHistory history;
    history.add("ERR");
    history.add("WARN");
    history.add("INFO");
    EXPECT_FALSE(history.empty());
    EXPECT_EQ(Entries({"ERR", "WARN", "INFO"}), history.entries());
    ASSERT_TRUE(history.last().has_value());
    EXPECT_EQ("INFO", history.last().value());
}

TEST(SearchHistoryTest, ReaddMovesEntryToEndWithoutDuplicate)
{
    SearchHistory history = historyWith({"ERR", "WARN", "INFO"});
    history.add("ERR");
    EXPECT_EQ(Entries({"WARN", "INFO", "ERR"}), history.entries());
    ASSERT_TRUE(history.last().has_value());
    EXPECT_EQ("ERR", history.last().value());
}

TEST(SearchHistoryTest, EmptyPatternIsAnOrdinaryEntry)
{
    SearchHistory history = historyWith({"ERR"});
    history.add("");
    EXPECT_EQ(Entries({"ERR", ""}), history.entries());
    ASSERT_TRUE(history.last().has_value());
    EXPECT_EQ("", history.last().value());
    expectOlder(history, "", "ERR");
    expectNewer(history, "ERR", "");
}

TEST(SearchHistoryTest, LookupIsExactAndCaseSensitive)
{
    const SearchHistory history = historyWith({"ERR"});
    // "err" is not the entry "ERR": it is unknown text, so 'older' gives the last entry.
    expectOlder(history, "err", "ERR");
    std::string out = "keep";
    EXPECT_FALSE(history.older("ERR", out));
    EXPECT_FALSE(history.newer("err", out));
    EXPECT_EQ("keep", out);

    const SearchHistory cyrillic = historyWith({"a", "ж"});
    expectOlder(cyrillic, "ж", "a");
    expectNewer(cyrillic, "a", "ж");
}

TEST(SearchHistoryTest, OlderFromKnownEntryGivesPreviousEntry)
{
    const SearchHistory history = historyWith({"ERR", "WARN", "INFO"});
    expectOlder(history, "INFO", "WARN");
    expectOlder(history, "WARN", "ERR");
}

TEST(SearchHistoryTest, NewerFromKnownEntryGivesNextEntry)
{
    const SearchHistory history = historyWith({"ERR", "WARN", "INFO"});
    expectNewer(history, "ERR", "WARN");
    expectNewer(history, "WARN", "INFO");
}

TEST(SearchHistoryTest, OlderFromUnknownTextGivesLastEntry)
{
    const SearchHistory history = historyWith({"ERR", "WARN", "INFO"});
    expectOlder(history, "abc", "INFO");
    // An empty line is unknown text unless the empty pattern is in the history.
    const SearchHistory noEmpty = historyWith({"ERR", "WARN"});
    expectOlder(noEmpty, "", "WARN");
}

TEST(SearchHistoryTest, NewerFromUnknownTextIsFalse)
{
    const SearchHistory history = historyWith({"ERR", "WARN", "INFO"});
    std::string out = "keep";
    EXPECT_FALSE(history.newer("abc", out));
    EXPECT_EQ("keep", out);
    const SearchHistory noEmpty = historyWith({"ERR", "WARN"});
    EXPECT_FALSE(noEmpty.newer("", out));
    EXPECT_EQ("keep", out);
}

TEST(SearchHistoryTest, FailedLookupLeavesOutputUntouched)
{
    const SearchHistory history = historyWith({"ERR", "WARN", "INFO"});
    const SearchHistory empty;
    std::string out = "keep";
    EXPECT_FALSE(history.older("ERR", out));
    EXPECT_EQ("keep", out);
    EXPECT_FALSE(history.newer("INFO", out));
    EXPECT_EQ("keep", out);
    EXPECT_FALSE(history.newer("abc", out));
    EXPECT_EQ("keep", out);
    EXPECT_FALSE(empty.older("abc", out));
    EXPECT_EQ("keep", out);
    EXPECT_FALSE(empty.newer("abc", out));
    EXPECT_EQ("keep", out);
}

TEST(SearchHistoryTest, SingleEntryHasNoNeighbours)
{
    const SearchHistory history = historyWith({"ERR"});
    std::string out = "keep";
    EXPECT_FALSE(history.older("ERR", out));
    EXPECT_FALSE(history.newer("ERR", out));
    EXPECT_EQ("keep", out);
    expectOlder(history, "abc", "ERR");
    EXPECT_FALSE(history.newer("abc", out));
    EXPECT_EQ("keep", out);
}

TEST(SearchHistoryTest, ReaddingEmptyPatternKeepsItSingleAndLast)
{
    SearchHistory history = historyWith({"ERR", ""});
    history.add("");
    EXPECT_EQ(Entries({"ERR", ""}), history.entries());
    ASSERT_TRUE(history.last().has_value());
    EXPECT_EQ("", history.last().value());
    expectOlder(history, "", "ERR");
    std::string out = "keep";
    EXPECT_FALSE(history.newer("", out));
    EXPECT_EQ("keep", out);
}

TEST(SearchHistoryTest, ReaddingMiddleEntryKeepsTheOthersInOrder)
{
    SearchHistory history = historyWith({"ERR", "WARN", "INFO", "DEBUG"});
    history.add("WARN");
    EXPECT_EQ(Entries({"ERR", "INFO", "DEBUG", "WARN"}), history.entries());
    expectOlder(history, "WARN", "DEBUG");
    expectNewer(history, "INFO", "DEBUG");
    std::string out = "keep";
    EXPECT_FALSE(history.newer("WARN", out));
    EXPECT_EQ("keep", out);
}

TEST(SearchHistoryTest, LookupDistinguishesPrefixesAndWhitespace)
{
    const SearchHistory history = historyWith({"ERR", "ERROR"});
    expectOlder(history, "ERROR", "ERR");
    expectNewer(history, "ERR", "ERROR");
    // A prefix or a trailing space is not the entry: it is unknown text.
    expectOlder(history, "ER", "ERROR");
    expectOlder(history, "ERROR ", "ERROR");
    std::string out = "keep";
    EXPECT_FALSE(history.newer("ERROR ", out));
    EXPECT_EQ("keep", out);
}
