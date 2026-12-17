#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace parserlog {
namespace native {
namespace cli {

class FileView
{
public:
    FileView() = default;
    ~FileView();

    FileView(const FileView &) = delete;
    FileView &operator=(const FileView &) = delete;

    bool open(const std::string &path, bool forceFallback = false, std::string *error = nullptr);
    void close();

    bool isOpen() const { return m_Open; }
    bool isMapped() const { return m_Mapped; }
    std::uint64_t size() const { return m_Size; }
    const char *mappedData() const { return m_Data; }

    bool readAt(std::uint64_t offset, char *dst, std::size_t length) const;
    char readByte(std::uint64_t offset) const;
    std::string readString(std::uint64_t offset, std::size_t length) const;

private:
    bool m_Open = false;
    bool m_Mapped = false;
    std::uint64_t m_Size = 0;
    const char *m_Data = nullptr;

#ifdef _WIN32
    HANDLE m_File = INVALID_HANDLE_VALUE;
    HANDLE m_Mapping = nullptr;
#else
    int m_Fd = -1;
#endif
    mutable std::mutex m_Mutex;
};

} // namespace cli
} // namespace native
} // namespace parserlog
