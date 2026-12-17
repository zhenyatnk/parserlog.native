#pragma once

#include <cli/FileView.hpp>
#include <cli/FormatConfig.hpp>
#include <cli/LineMap.hpp>
#include <cli/LogFormatParser.hpp>

#include <cstddef>
#include <cstdint>
#include <list>
#include <memory>
#include <string>
#include <unordered_map>

namespace parserlog {
namespace native {
namespace cli {

class LogDocument
{
public:
    LogDocument() = default;
    ~LogDocument() = default;

    LogDocument(const LogDocument &) = delete;
    LogDocument &operator=(const LogDocument &) = delete;

    bool open(const std::string &path, FormatConfig config, bool forceFallback = false, std::string *error = nullptr);
    void close();

    bool isOpen() const { return m_File.isOpen(); }
    const FileView &fileView() const { return m_File; }
    const LineMap &lineMap() const { return m_Lines; }
    const FormatConfig &config() const { return m_Config; }
    const LogFormatParser &parser() const { return *m_Parser; }

    std::uint64_t includedCount() const { return m_Lines.includedCount(); }
    std::uint64_t physicalLineCount() const { return m_Lines.lineCount(); }
    LineView includedLineAt(std::uint64_t index1) const { return m_Lines.includedLineAt(index1); }
    LineView lineAtPhysical(std::uint64_t lineNumber) const { return m_Lines.lineAt(lineNumber); }
    LineView lineViewAtOffset(std::uint64_t offset) const { return m_Lines.lineViewAtOffset(offset); }
    std::int64_t includedIndexForLine(const LineView &line) const { return m_Lines.includedIndexOf(line); }

    ParsedLine parseLine(const LineView &line) const;
    std::string rawText(const LineView &line) const;

    std::size_t parseCount() const { return m_ParseCount; }
    std::size_t cacheSize() const { return m_Cache.size(); }
    std::size_t cacheCapacity() const { return m_CacheCapacity; }
    void clearCache() const;

private:
    struct CacheEntry
    {
        ParsedLine parsed;
        std::string storage;
    };

    struct CacheSlot
    {
        std::unique_ptr<CacheEntry> entry;
        std::list<std::uint64_t>::iterator order;
    };

    FileView m_File;
    LineMap m_Lines;
    FormatConfig m_Config;
    std::unique_ptr<LogFormatParser> m_Parser;
    mutable std::unordered_map<std::uint64_t, CacheSlot> m_Cache;
    mutable std::list<std::uint64_t> m_CacheOrder;
    mutable std::size_t m_ParseCount = 0;
    std::size_t m_CacheCapacity = 256;
};

} // namespace cli
} // namespace native
} // namespace parserlog
