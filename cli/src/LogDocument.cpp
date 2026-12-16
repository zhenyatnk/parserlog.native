#include <cli/LogDocument.hpp>

namespace parserlog {
namespace native {
namespace cli {

bool LogDocument::open(const std::string &path, FormatConfig config, bool forceFallback, std::string *error)
{
    close();
    m_Config = std::move(config);
    if (!m_File.open(path, forceFallback, error))
        return false;
    m_Parser = std::make_unique<LogFormatParser>(m_Config);
    const LogFormatParser *filter = m_Config.includeNonFormatLines ? nullptr : m_Parser.get();
    m_Lines.build(m_File, filter);
    return true;
}

void LogDocument::close()
{
    clearCache();
    m_Parser.reset();
    m_Lines.clear();
    m_File.close();
    m_ParseCount = 0;
}

void LogDocument::clearCache() const
{
    m_Cache.clear();
    m_CacheOrder.clear();
}

ParsedLine LogDocument::parseLine(const LineView &line) const
{
    if (!m_Parser)
        return ParsedLine();
    auto found = m_Cache.find(line.offset);
    if (found != m_Cache.end())
    {
        m_CacheOrder.splice(m_CacheOrder.end(), m_CacheOrder, found->second.order);
        return found->second.entry->parsed;
    }

    ++m_ParseCount;
    auto entry = std::make_unique<CacheEntry>();
    if (m_File.isMapped())
    {
        const char *data = m_File.mappedData() ? m_File.mappedData() + line.offset : nullptr;
        entry->parsed = m_Parser->parse(data, static_cast<std::size_t>(line.length));
    }
    else
    {
        entry->storage = m_File.readString(line.offset, static_cast<std::size_t>(line.length));
        entry->parsed = m_Parser->parse(entry->storage.data(), entry->storage.size());
    }

    if (m_Cache.size() >= m_CacheCapacity && !m_CacheOrder.empty())
    {
        const std::uint64_t oldest = m_CacheOrder.front();
        m_CacheOrder.pop_front();
        m_Cache.erase(oldest);
    }
    m_CacheOrder.push_back(line.offset);
    CacheSlot slot;
    slot.order = std::prev(m_CacheOrder.end());
    const ParsedLine result = entry->parsed;
    slot.entry = std::move(entry);
    m_Cache.emplace(line.offset, std::move(slot));
    return result;
}

std::string LogDocument::rawText(const LineView &line) const
{
    if (!m_File.isOpen() || line.length == 0)
        return std::string();
    if (m_File.isMapped())
        return std::string(m_File.mappedData() + line.offset, static_cast<std::size_t>(line.length));
    return m_File.readString(line.offset, static_cast<std::size_t>(line.length));
}

} // namespace cli
} // namespace native
} // namespace parserlog
