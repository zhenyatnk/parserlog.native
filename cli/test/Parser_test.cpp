#include <cli/FormatConfig.hpp>
#include <cli/LogFormatParser.hpp>

#include <gtest/gtest.h>

#include <cstring>
#include <string>

using namespace parserlog::native::cli;

namespace {

std::string viewString(std::string_view view)
{
    return std::string(view.data(), view.size());
}

FormatConfig configWithFields(std::vector<FieldSpec> fields, const std::string &separator = "\t")
{
    FormatConfig config = FormatConfig::defaultConfig();
    config.separator = separator;
    config.fields = std::move(fields);
    return config;
}

} // namespace

TEST(LogFormatParserTest, ParsesDefaultFormattedLineScenario)
{
    const LogFormatParser parser(FormatConfig::defaultConfig());
    const std::string line = "1:2:3.4\t0x1\tSTR1\tSTR2";
    const ParsedLine parsed = parser.parse(line.data(), line.size());
    ASSERT_TRUE(parsed.formatted);
    EXPECT_TRUE(parsed.hasTime);
    EXPECT_TRUE(parsed.hasThread);
    EXPECT_EQ(1, parsed.time.tm_hour);
    EXPECT_EQ(2, parsed.time.tm_min);
    EXPECT_EQ(3, parsed.time.tm_sec);
    EXPECT_EQ("1:2:3", viewString(parsed.timeText));
    EXPECT_EQ("0x1", viewString(parsed.threadText));
    EXPECT_EQ(1u, parsed.threadId);
    EXPECT_EQ("STR1", viewString(parsed.type));
    EXPECT_EQ("STR2", viewString(parsed.component));
    EXPECT_EQ("", viewString(parsed.message));
    // Raw offsets map parsed cells back to the original line for highlighting.
    EXPECT_EQ(0u, parsed.timeOffset);
    EXPECT_EQ(8u, parsed.threadOffset);
    EXPECT_EQ(12u, parsed.typeOffset);
    EXPECT_EQ(17u, parsed.componentOffset);
    EXPECT_EQ(line.size(), parsed.messageOffset);

    const std::string comma = "12:00:03,250\t0x1\tINFO\tcmp\tmsg";
    const ParsedLine commaParsed = parser.parse(comma.data(), comma.size());
    ASSERT_TRUE(commaParsed.formatted);
    EXPECT_EQ("12:00:03", viewString(commaParsed.timeText));
    EXPECT_EQ("msg", viewString(commaParsed.message));
}

TEST(LogFormatParserTest, ParsesMessageWithRemainingSeparatorsAndEmptyComponent)
{
    const LogFormatParser parser(FormatConfig::defaultConfig());
    const std::string line = "01:02:03.456\t0x2a\tWARN\t\tmessage\twith\ttabs";
    const ParsedLine parsed = parser.parse(line.data(), line.size());
    ASSERT_TRUE(parsed.formatted);
    EXPECT_EQ("01:02:03", viewString(parsed.timeText));
    EXPECT_EQ(42u, parsed.threadId);
    EXPECT_EQ("WARN", viewString(parsed.type));
    EXPECT_EQ("", viewString(parsed.component));
    EXPECT_EQ("message\twith\ttabs", viewString(parsed.message));
}

TEST(LogFormatParserTest, MissingComponentAndMessageAreAllowed)
{
    const LogFormatParser parser(FormatConfig::defaultConfig());
    const std::string threeFields = "12:00:00\t0x1\tINFO";
    const ParsedLine parsed = parser.parse(threeFields.data(), threeFields.size());
    ASSERT_TRUE(parsed.formatted);
    EXPECT_EQ(1u, parsed.threadId);
    EXPECT_EQ("INFO", viewString(parsed.type));
    EXPECT_EQ("", viewString(parsed.component));
    EXPECT_EQ("", viewString(parsed.message));

    // A single trailing token is treated as the optional component.
    const std::string fourFields = "12:00:00\t0x1\tINFO\tmessage";
    const ParsedLine four = parser.parse(fourFields.data(), fourFields.size());
    ASSERT_TRUE(four.formatted);
    EXPECT_EQ("message", viewString(four.component));
    EXPECT_EQ("", viewString(four.message));
}

TEST(LogFormatParserTest, RejectsNonFormatAndInvalidValues)
{
    const LogFormatParser parser(FormatConfig::defaultConfig());
    const char *lines[] = {
        "",
        "metadata key: value",
        "24:00:00\t0x1\tINFO\tmsg",
        "12:60:00\t0x1\tINFO\tmsg",
        "12:00:61\t0x1\tINFO\tmsg",
        "12:00:00x\t0x1\tINFO\tmsg",
        "12:00:00.\t0x1\tINFO\tmsg",
        "12:00:00,\t0x1\tINFO\tmsg",
        "12:00:00.5x\t0x1\tINFO\tmsg",
        "12:00:00\t1\tINFO\tmsg",
        "12:00:00\t0xG\tINFO\tmsg",
        "12:00:00\t0x\tINFO\tmsg"
    };
    for (const char *line : lines)
    {
        const ParsedLine parsed = parser.parse(line, std::strlen(line));
        EXPECT_FALSE(parsed.formatted) << line;
    }
}

TEST(LogFormatParserTest, SupportsCustomSeparatorOrderAndThreadBase)
{
    FormatConfig config;
    config.separator = "|";
    config.timeFormat = "%H:%M:%S";
    config.threadPrefix = "t";
    config.threadBase = 36;
    config.includeNonFormatLines = true;
    config.fields = {
        {FieldRole::Time, false, false},
        {FieldRole::Thread, false, false},
        {FieldRole::Type, false, false},
        {FieldRole::Component, true, false},
        {FieldRole::Message, false, true}
    };
    const LogFormatParser parser(config);
    const std::string line = "10:11:12|tz|LEVEL|CMP|first|second|third";
    const ParsedLine parsed = parser.parse(line.data(), line.size());
    ASSERT_TRUE(parsed.formatted);
    EXPECT_EQ("10:11:12", viewString(parsed.timeText));
    EXPECT_EQ(35u, parsed.threadId);
    EXPECT_EQ("LEVEL", viewString(parsed.type));
    EXPECT_EQ("CMP", viewString(parsed.component));
    EXPECT_EQ("first|second|third", viewString(parsed.message));

    uint64_t threadId = 0;
    EXPECT_TRUE(parser.tryParseThread(line.data(), line.size(), threadId));
    EXPECT_EQ(35u, threadId);
    EXPECT_FALSE(parser.tryParseThread("10:11:12|z|LEVEL", 16, threadId));
}

TEST(LogFormatParserTest, SupportsCustomDateFormatAndEmptyThreadPrefix)
{
    FormatConfig config = FormatConfig::defaultConfig();
    config.timeFormat = "%Y-%m-%d %H:%M:%S";
    config.threadPrefix = "";
    config.threadBase = 10;
    config.fields = {
        {FieldRole::Time, false, false},
        {FieldRole::Thread, false, false},
        {FieldRole::Message, false, true}
    };
    const LogFormatParser parser(config);
    const std::string line = "2024-03-05 23:59:58\t123\tpayload";
    const ParsedLine parsed = parser.parse(line.data(), line.size());
    ASSERT_TRUE(parsed.formatted);
    EXPECT_EQ(124, parsed.time.tm_year); // years since 1900
    EXPECT_EQ(2, parsed.time.tm_mon);
    EXPECT_EQ(5, parsed.time.tm_mday);
    EXPECT_EQ(23, parsed.time.tm_hour);
    EXPECT_EQ(59, parsed.time.tm_min);
    EXPECT_EQ(58, parsed.time.tm_sec);
    EXPECT_EQ(123u, parsed.threadId);
    EXPECT_EQ("payload", viewString(parsed.message));
}

TEST(LogFormatParserTest, OptionalComponentNotAdjacentToMessageUsesAvailability)
{
    FormatConfig config = FormatConfig::defaultConfig();
    config.fields = {
        {FieldRole::Time, false, false},
        {FieldRole::Component, true, false},
        {FieldRole::Thread, false, false},
        {FieldRole::Type, false, false},
        {FieldRole::Message, false, true}
    };
    const LogFormatParser parser(config);
    const std::string withoutComponent = "10:00:00\t0x1\tINFO\tmsg";
    const ParsedLine parsed = parser.parse(withoutComponent.data(), withoutComponent.size());
    ASSERT_TRUE(parsed.formatted);
    EXPECT_EQ("", viewString(parsed.component));
    EXPECT_EQ(1u, parsed.threadId);
    EXPECT_EQ("INFO", viewString(parsed.type));
    EXPECT_EQ("msg", viewString(parsed.message));

    const std::string withComponent = "10:00:00\tCMP\t0x2\tWARN\tmsg";
    const ParsedLine parsedWith = parser.parse(withComponent.data(), withComponent.size());
    ASSERT_TRUE(parsedWith.formatted);
    EXPECT_EQ("CMP", viewString(parsedWith.component));
    EXPECT_EQ(2u, parsedWith.threadId);
    EXPECT_EQ("WARN", viewString(parsedWith.type));
    EXPECT_EQ("msg", viewString(parsedWith.message));

    // Four tokens with the optional component present and no message: the
    // fourth token is still the component and the message is empty.
    const std::string withoutMessage = "10:00:00\tCMP\t0x2\tWARN";
    const ParsedLine parsedNoMessage = parser.parse(withoutMessage.data(), withoutMessage.size());
    ASSERT_TRUE(parsedNoMessage.formatted);
    EXPECT_EQ("CMP", viewString(parsedNoMessage.component));
    EXPECT_EQ(2u, parsedNoMessage.threadId);
    EXPECT_EQ("WARN", viewString(parsedNoMessage.type));
    EXPECT_EQ("", viewString(parsedNoMessage.message));
}

TEST(LogFormatParserTest, HandlesNullAndEmptyInput)
{
    const LogFormatParser parser(FormatConfig::defaultConfig());
    EXPECT_FALSE(parser.parse(nullptr, 0).formatted);
    EXPECT_FALSE(parser.parse("", 0).formatted);
    uint64_t thread = 0;
    EXPECT_FALSE(parser.tryParseThread(nullptr, 0, thread));
}
