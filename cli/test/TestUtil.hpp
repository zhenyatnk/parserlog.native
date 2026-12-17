#pragma once

#include <atomic>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace parserlog {
namespace native {
namespace cli {
namespace test {

inline std::string uniquePath(const std::string &prefix)
{
    static std::atomic<unsigned long long> counter{0};
    std::ostringstream name;
    name << "parserlog_cli_test_" << prefix << "_" << counter.fetch_add(1);
    std::error_code ec;
    std::filesystem::path base = std::filesystem::temp_directory_path(ec);
    if (ec)
        base = std::filesystem::current_path();
    return (base / name.str()).string();
}

inline void writeFile(const std::string &path, const std::string &content)
{
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(content.data(), static_cast<std::streamsize>(content.size()));
    file.close();
}

class TempFile
{
public:
    explicit TempFile(const std::string &content, const std::string &prefix = "file")
        : m_Path(uniquePath(prefix))
    {
        writeFile(m_Path, content);
    }

    ~TempFile()
    {
        std::error_code ec;
        std::filesystem::remove(m_Path, ec);
    }

    TempFile(const TempFile &) = delete;
    TempFile &operator=(const TempFile &) = delete;

    const std::string &path() const { return m_Path; }

private:
    std::string m_Path;
};

class TempDir
{
public:
    explicit TempDir(const std::string &prefix = "dir")
        : m_Path(uniquePath(prefix))
    {
        std::filesystem::create_directories(m_Path);
    }

    ~TempDir()
    {
        std::error_code ec;
        std::filesystem::remove_all(m_Path, ec);
    }

    TempDir(const TempDir &) = delete;
    TempDir &operator=(const TempDir &) = delete;

    std::string path() const { return m_Path.string(); }

    std::string writeFile(const std::string &name, const std::string &content) const
    {
        const std::filesystem::path full = m_Path / name;
        std::ofstream file(full, std::ios::binary | std::ios::trunc);
        file.write(content.data(), static_cast<std::streamsize>(content.size()));
        file.close();
        return full.string();
    }

private:
    std::filesystem::path m_Path;
};

} // namespace test
} // namespace cli
} // namespace native
} // namespace parserlog
