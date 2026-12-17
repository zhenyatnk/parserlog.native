#include <cli/Json.hpp>
#include <cli/JsonConfigLoader.hpp>

#include <gtest/gtest.h>

#include "TestUtil.hpp"

using namespace parserlog::native::cli;
using parserlog::native::cli::test::TempDir;
using parserlog::native::cli::test::TempFile;

namespace {

const char *kFullConfig = R"({
  "separator": "|",
  "time_format": "%H:%M:%S",
  "thread_prefix": "t",
  "thread_base": 10,
  "include_non_format_lines": false,
  "fields": [
    { "role": "time" },
    { "role": "thread" },
    { "role": "type" },
    { "role": "component", "optional": true },
    { "role": "message", "greedy": true }
  ]
})";

} // namespace

TEST(JsonTest, ParsesObjectsArraysEscapesAndNumbers)
{
    const auto value = json::parse(R"({"a": [1, -2, 3.5, 1e3, true, false, null], "s": "x\t\u0041\n"})");
    ASSERT_EQ(json::Value::Type::Object, value.type);
    const json::Value *array = value.find("a");
    ASSERT_NE(nullptr, array);
    ASSERT_EQ(7u, array->array.size());
    EXPECT_EQ(1, array->array[0].integer);
    EXPECT_TRUE(array->array[0].isInteger);
    EXPECT_EQ(-2, array->array[1].integer);
    EXPECT_FALSE(array->array[2].isInteger);
    EXPECT_DOUBLE_EQ(3.5, array->array[2].number);
    EXPECT_DOUBLE_EQ(1000.0, array->array[3].number);
    EXPECT_EQ(json::Value::Type::Bool, array->array[4].type);
    EXPECT_TRUE(array->array[4].boolean);
    EXPECT_EQ(json::Value::Type::Null, array->array[6].type);
    const json::Value *s = value.find("s");
    ASSERT_NE(nullptr, s);
    EXPECT_EQ("x\tA\n", s->string);
}

TEST(JsonTest, RejectsMalformedInput)
{
    EXPECT_THROW(json::parse(""), json::JsonError);
    EXPECT_THROW(json::parse("{"), json::JsonError);
    EXPECT_THROW(json::parse("{\"a\":1,}"), json::JsonError);
    EXPECT_THROW(json::parse("{\"a\":1} trailing"), json::JsonError);
    EXPECT_THROW(json::parse("{\"a\":1,\"a\":2}"), json::JsonError);
    EXPECT_THROW(json::parse("[1 2]"), json::JsonError);
    EXPECT_THROW(json::parse("\"\\uD800\""), json::JsonError);
    EXPECT_THROW(json::parse("01"), json::JsonError);
}

TEST(ConfigTest, DefaultConfigHasDocumentedSchema)
{
    const FormatConfig config = FormatConfig::defaultConfig();
    EXPECT_EQ("\t", config.separator);
    EXPECT_EQ("%H:%M:%S", config.timeFormat);
    EXPECT_EQ("0x", config.threadPrefix);
    EXPECT_EQ(16, config.threadBase);
    EXPECT_TRUE(config.includeNonFormatLines);
    ASSERT_EQ(5u, config.fields.size());
    EXPECT_EQ(FieldRole::Time, config.fields[0].role);
    EXPECT_FALSE(config.fields[0].optional);
    EXPECT_EQ(FieldRole::Thread, config.fields[1].role);
    EXPECT_EQ(FieldRole::Type, config.fields[2].role);
    EXPECT_EQ(FieldRole::Component, config.fields[3].role);
    EXPECT_TRUE(config.fields[3].optional);
    EXPECT_EQ(FieldRole::Message, config.fields[4].role);
    EXPECT_TRUE(config.fields[4].greedy);
    ASSERT_NE(nullptr, config.findField(FieldRole::Component));
    EXPECT_EQ(nullptr, config.findField(static_cast<FieldRole>(99)));
}

TEST(ConfigTest, ParsesFullConfig)
{
    const FormatConfig config = parseConfigJson(kFullConfig);
    EXPECT_EQ("|", config.separator);
    EXPECT_EQ("%H:%M:%S", config.timeFormat);
    EXPECT_EQ("t", config.threadPrefix);
    EXPECT_EQ(10, config.threadBase);
    EXPECT_FALSE(config.includeNonFormatLines);
    ASSERT_EQ(5u, config.fields.size());
    EXPECT_TRUE(config.fields[3].optional);
    EXPECT_TRUE(config.fields[4].greedy);
}

TEST(ConfigTest, IncludeNonFormatLinesDefaultsToTrueAndMessageGreedyDefaults)
{
    const FormatConfig config = parseConfigJson(R"({
      "separator": ";",
      "time_format": "%H:%M:%S",
      "thread_prefix": "",
      "thread_base": 2,
      "fields": [
        { "role": "time" },
        { "role": "thread" },
        { "role": "type" },
        { "role": "message" }
      ]
    })");
    EXPECT_TRUE(config.includeNonFormatLines);
    ASSERT_EQ(4u, config.fields.size());
    EXPECT_EQ(FieldRole::Message, config.fields.back().role);
    EXPECT_TRUE(config.fields.back().greedy);
    EXPECT_FALSE(config.fields.back().optional);
}

TEST(ConfigTest, ValidatesTimeFormatSpecifiers)
{
    auto withFormat = [](const std::string &format) {
        std::string text = kFullConfig;
        const std::size_t pos = text.find("%H:%M:%S");
        if (pos != std::string::npos)
            text.replace(pos, 8, format);
        return text;
    };
    EXPECT_NO_THROW(parseConfigJson(withFormat("%Y-%m-%d %H:%M:%S %p %%")));
    EXPECT_NO_THROW(parseConfigJson(withFormat("%T")));
    EXPECT_NO_THROW(parseConfigJson(withFormat("%I:%M:%S %p")));
    EXPECT_THROW(parseConfigJson(withFormat("%H:%M:%Q")), ConfigError);
    EXPECT_THROW(parseConfigJson(withFormat("%H:%M:%")), ConfigError);
    EXPECT_THROW(parseConfigJson(withFormat("%f")), ConfigError);
}

TEST(ConfigTest, RejectsInvalidSchema)
{
    auto change = [](const std::string &from, const std::string &to) {
        std::string text = kFullConfig;
        const std::size_t pos = text.find(from);
        if (pos != std::string::npos)
            text.replace(pos, from.size(), to);
        return text;
    };
    EXPECT_THROW(parseConfigJson("not json"), ConfigError);
    EXPECT_THROW(parseConfigJson("[]"), ConfigError);
    EXPECT_THROW(parseConfigJson(change("\"|\"", "\"\"")), ConfigError);
    EXPECT_THROW(parseConfigJson(change("\"%H:%M:%S\"", "\"\"")), ConfigError);
    EXPECT_THROW(parseConfigJson(change("\"thread_base\": 10", "\"thread_base\": 1")), ConfigError);
    EXPECT_THROW(parseConfigJson(change("\"thread_base\": 10", "\"thread_base\": 37")), ConfigError);
    EXPECT_THROW(parseConfigJson(change("\"separator\"", "\"separator_extra\"")), ConfigError);
    EXPECT_THROW(parseConfigJson(R"({"separator":"\t","time_format":"%H:%M:%S","thread_prefix":"0x","thread_base":16,"fields":[{"role":"time"},{"role":"type"}]})"), ConfigError);
    EXPECT_THROW(parseConfigJson(R"({"separator":"\t","time_format":"%H:%M:%S","thread_prefix":"0x","thread_base":16,"fields":[{"role":"thread"},{"role":"type"}]})"), ConfigError);
    EXPECT_THROW(parseConfigJson(R"({"separator":"\t","time_format":"%H:%M:%S","thread_prefix":"0x","thread_base":16,"fields":[]})"), ConfigError);
    EXPECT_THROW(parseConfigJson(R"({"separator":"\t","time_format":"%H:%M:%S","thread_prefix":"0x","thread_base":16,"fields":[{"role":"time"},{"role":"time"},{"role":"thread"}]})"), ConfigError);
    EXPECT_THROW(parseConfigJson(R"({"separator":"\t","time_format":"%H:%M:%S","thread_prefix":"0x","thread_base":16,"fields":[{"role":"time"},{"role":"thread"},{"role":"bogus"}]})"), ConfigError);
    EXPECT_THROW(parseConfigJson(R"({"separator":"\t","time_format":"%H:%M:%S","thread_prefix":"0x","thread_base":16,"fields":[{"role":"time"},{"role":"thread"},{"role":"component"},{"role":"message"},{"role":"type"}]})"), ConfigError);
    EXPECT_THROW(parseConfigJson(R"({"separator":"\t","time_format":"%H:%M:%S","thread_prefix":"0x","thread_base":16,"include_non_format_lines":"yes","fields":[{"role":"time"},{"role":"thread"}]})"), ConfigError);
    EXPECT_THROW(parseConfigJson(R"({"separator":"\t","time_format":"%H:%M:%S","thread_prefix":"0x","thread_base":16,"fields":[{"role":"time","optional":true},{"role":"thread"}]})"), ConfigError);
    EXPECT_THROW(parseConfigJson(R"({"separator":"\t","time_format":"%H:%M:%S","thread_prefix":"0x","thread_base":16,"fields":[{"role":"time","optional":false},{"role":"thread"}]})"), ConfigError);
    EXPECT_THROW(parseConfigJson(R"({"separator":"\t","time_format":"%H:%M:%S","thread_prefix":"0x","thread_base":16,"fields":[{"role":"time"},{"role":"thread"},{"role":"message","greedy":false}]})"), ConfigError);
    EXPECT_THROW(parseConfigJson(R"({"separator":"\t","time_format":"%H:%M:%S","thread_prefix":"0x","thread_base":16,"fields":[{"role":"time"},{"role":"thread"},{"role":"type","greedy":true}]})"), ConfigError);
    EXPECT_THROW(parseConfigJson(R"({"separator":"\t","time_format":"%H:%M:%S","thread_prefix":"0x","thread_base":16,"fields":[{"role":"time"},{"role":"thread"},{"role":"type","greedy":false}]})"), ConfigError);
    EXPECT_THROW(parseConfigJson(R"({"separator":"\t","time_format":"%H:%M:%S","thread_prefix":"0x","thread_base":10.5,"fields":[{"role":"time"},{"role":"thread"}]})"), ConfigError);
}

TEST(ConfigTest, SelectConfigPrecedenceAndDiscovery)
{
    TempDir dir("exe_dir");
    dir.writeFile("parserlog.config.json", kFullConfig);

    const ConfigSelection explicitSelection = selectConfig("explicit.json", true, dir.path());
    EXPECT_TRUE(explicitSelection.explicitProvided);
    EXPECT_TRUE(explicitSelection.found);
    EXPECT_FALSE(explicitSelection.useBuiltin);
    EXPECT_EQ("explicit.json", explicitSelection.path);

    const ConfigSelection discovered = selectConfig("", false, dir.path());
    EXPECT_FALSE(discovered.explicitProvided);
    EXPECT_TRUE(discovered.found);
    EXPECT_FALSE(discovered.useBuiltin);
    EXPECT_NE(std::string::npos, discovered.path.find("parserlog.config.json"));

    const ConfigSelection builtin = selectConfig("", false, dir.path() + "_missing");
    EXPECT_FALSE(builtin.found);
    EXPECT_TRUE(builtin.useBuiltin);
    EXPECT_TRUE(builtin.path.empty());
}

TEST(ConfigTest, ResolveConfigLoadsDiscoveredAndExplicitAndReportsErrors)
{
    TempDir dir("exe_dir_resolve");
    const std::string discoveredPath = dir.writeFile("parserlog.config.json", kFullConfig);
    const FormatConfig discovered = resolveConfig("", false, dir.path());
    EXPECT_EQ("|", discovered.separator);
    EXPECT_FALSE(discovered.includeNonFormatLines);

    const std::string explicitPath = dir.writeFile("other.json", R"({
      "separator": ",",
      "time_format": "%H:%M:%S",
      "thread_prefix": "",
      "thread_base": 10,
      "fields": [{"role": "time"}, {"role": "thread"}]
    })");
    const FormatConfig explicitConfig = resolveConfig(explicitPath, true, dir.path());
    EXPECT_EQ(",", explicitConfig.separator);
    EXPECT_TRUE(explicitConfig.includeNonFormatLines);

    EXPECT_THROW(resolveConfig(dir.path() + "/missing.json", true, dir.path()), ConfigError);

    TempDir badDir("exe_dir_bad");
    badDir.writeFile("parserlog.config.json", "{ invalid");
    EXPECT_THROW(resolveConfig("", false, badDir.path()), ConfigError);

    const std::string badSchemaPath = dir.writeFile("bad_schema.json", R"({"separator":"\t"})");
    EXPECT_THROW(resolveConfig(badSchemaPath, true, dir.path()), ConfigError);

    TempDir emptyDir("exe_dir_empty");
    const FormatConfig fallback = resolveConfig("", false, emptyDir.path());
    EXPECT_EQ("\t", fallback.separator);
}

TEST(ConfigTest, LoadConfigErrorMentionsPath)
{
    try
    {
        loadConfigFile("definitely_missing_config_file.json");
        FAIL() << "expected ConfigError";
    }
    catch (const ConfigError &error)
    {
        EXPECT_NE(std::string::npos, std::string(error.what()).find("definitely_missing_config_file.json"));
    }
}
