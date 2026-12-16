#include <cli/FileView.hpp>

#include <cstring>
#include <filesystem>
#include <limits>
#include <vector>

#ifndef _WIN32
#include <cerrno>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace parserlog {
namespace native {
namespace cli {

FileView::~FileView()
{
    close();
}

void FileView::close()
{
    if (m_Data)
    {
#ifdef _WIN32
        UnmapViewOfFile(m_Data);
#else
        if (m_Mapped && m_Size > 0)
            munmap(const_cast<char *>(m_Data), static_cast<std::size_t>(m_Size));
#endif
        m_Data = nullptr;
    }
#ifdef _WIN32
    if (m_Mapping)
    {
        CloseHandle(m_Mapping);
        m_Mapping = nullptr;
    }
    if (m_File != INVALID_HANDLE_VALUE)
    {
        CloseHandle(m_File);
        m_File = INVALID_HANDLE_VALUE;
    }
#else
    if (m_Fd >= 0)
    {
        ::close(m_Fd);
        m_Fd = -1;
    }
#endif
    m_Open = false;
    m_Mapped = false;
    m_Size = 0;
}

bool FileView::open(const std::string &path, bool forceFallback, std::string *error)
{
    close();
    if (path.empty())
    {
        if (error)
            *error = "empty file path";
        return false;
    }
    std::filesystem::path fsPath(path);
#ifdef _WIN32
    HANDLE file = CreateFileW(fsPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        if (error)
            *error = "cannot open file '" + path + "' (error " + std::to_string(GetLastError()) + ")";
        return false;
    }
    LARGE_INTEGER fileSize;
    if (!GetFileSizeEx(file, &fileSize) || fileSize.QuadPart < 0)
    {
        if (error)
            *error = "cannot determine size of file '" + path + "'";
        CloseHandle(file);
        return false;
    }
    m_File = file;
    m_Size = static_cast<std::uint64_t>(fileSize.QuadPart);
    m_Open = true;
    if (m_Size == 0)
    {
        m_Mapped = true;
        m_Data = nullptr;
        return true;
    }
    if (forceFallback)
    {
        m_Mapped = false;
        return true;
    }
    m_Mapping = CreateFileMappingW(m_File, nullptr, PAGE_READONLY, 0, 0, nullptr);
    if (m_Mapping)
    {
        void *view = MapViewOfFile(m_Mapping, FILE_MAP_READ, 0, 0, 0);
        if (view)
        {
            m_Data = static_cast<const char *>(view);
            m_Mapped = true;
            return true;
        }
        CloseHandle(m_Mapping);
        m_Mapping = nullptr;
    }
    m_Mapped = false;
    return true;
#else
    const int fd = ::open(fsPath.c_str(), O_RDONLY);
    if (fd < 0)
    {
        if (error)
            *error = "cannot open file '" + path + "': " + std::strerror(errno);
        return false;
    }
    struct stat st;
    if (fstat(fd, &st) != 0 || st.st_size < 0)
    {
        if (error)
            *error = "cannot determine size of file '" + path + "'";
        ::close(fd);
        return false;
    }
    m_Fd = fd;
    m_Size = static_cast<std::uint64_t>(st.st_size);
    m_Open = true;
    if (m_Size == 0)
    {
        m_Mapped = true;
        m_Data = nullptr;
        return true;
    }
    if (forceFallback)
    {
        m_Mapped = false;
        return true;
    }
    void *view = mmap(nullptr, static_cast<std::size_t>(m_Size), PROT_READ, MAP_PRIVATE, m_Fd, 0);
    if (view != MAP_FAILED)
    {
        m_Data = static_cast<const char *>(view);
        m_Mapped = true;
        return true;
    }
    m_Mapped = false;
    return true;
#endif
}

bool FileView::readAt(std::uint64_t offset, char *dst, std::size_t length) const
{
    if (!m_Open || length == 0)
        return m_Open;
    if (offset > m_Size || length > m_Size - offset)
        return false;
    if (m_Mapped)
    {
        if (!m_Data)
            return false;
        std::memcpy(dst, m_Data + offset, length);
        return true;
    }
#ifdef _WIN32
    std::lock_guard<std::mutex> lock(m_Mutex);
    LARGE_INTEGER position;
    position.QuadPart = static_cast<LONGLONG>(offset);
    if (!SetFilePointerEx(m_File, position, nullptr, FILE_BEGIN))
        return false;
    std::size_t done = 0;
    while (done < length)
    {
        DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(length - done, 1u << 30));
        DWORD read = 0;
        if (!ReadFile(m_File, dst + done, chunk, &read, nullptr) || read == 0)
            return false;
        done += read;
    }
    return true;
#else
    std::size_t done = 0;
    while (done < length)
    {
        const ssize_t n = pread(m_Fd, dst + done, length - done, static_cast<off_t>(offset + done));
        if (n < 0)
        {
            if (errno == EINTR)
                continue;
            return false;
        }
        if (n == 0)
            return false;
        done += static_cast<std::size_t>(n);
    }
    return true;
#endif
}

char FileView::readByte(std::uint64_t offset) const
{
    char c = 0;
    if (!readAt(offset, &c, 1))
        return 0;
    return c;
}

std::string FileView::readString(std::uint64_t offset, std::size_t length) const
{
    std::string result;
    result.resize(length);
    if (length > 0 && !readAt(offset, &result[0], length))
        result.clear();
    return result;
}

} // namespace cli
} // namespace native
} // namespace parserlog
