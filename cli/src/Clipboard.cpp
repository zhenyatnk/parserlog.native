#include <cli/Clipboard.hpp>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <vector>
#else
#include <cerrno>
#include <csignal>
#include <cstring>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>
#endif

namespace parserlog {
namespace native {
namespace cli {

#ifdef _WIN32

bool SystemClipboard::copy(const std::string &utf8Text, std::string *error)
{
    int wideLength = 0;
    if (!utf8Text.empty())
    {
        wideLength = MultiByteToWideChar(CP_UTF8, 0, utf8Text.data(), static_cast<int>(utf8Text.size()), nullptr, 0);
        if (wideLength <= 0)
        {
            if (error)
                *error = "UTF-8 to UTF-16 conversion failed";
            return false;
        }
    }
    const std::size_t wcharCount = static_cast<std::size_t>(wideLength) + 1;

    bool opened = false;
    for (int attempt = 0; attempt < 5 && !opened; ++attempt)
    {
        opened = OpenClipboard(nullptr) != 0;
        if (!opened)
            Sleep(10);
    }
    if (!opened)
    {
        if (error)
            *error = "OpenClipboard failed";
        return false;
    }
    if (!EmptyClipboard())
    {
        if (error)
            *error = "EmptyClipboard failed";
        CloseClipboard();
        return false;
    }
    HGLOBAL global = GlobalAlloc(GMEM_MOVEABLE, wcharCount * sizeof(wchar_t));
    if (!global)
    {
        if (error)
            *error = "GlobalAlloc failed";
        CloseClipboard();
        return false;
    }
    wchar_t *destination = static_cast<wchar_t *>(GlobalLock(global));
    if (!destination)
    {
        if (error)
            *error = "GlobalLock failed";
        GlobalFree(global);
        CloseClipboard();
        return false;
    }
    if (wideLength > 0)
    {
        // Re-convert directly into the locked buffer.
        MultiByteToWideChar(CP_UTF8, 0, utf8Text.data(), static_cast<int>(utf8Text.size()), destination, wideLength);
    }
    destination[wideLength] = L'\0';
    GlobalUnlock(global);
    if (!SetClipboardData(CF_UNICODETEXT, global))
    {
        if (error)
            *error = "SetClipboardData failed";
        GlobalFree(global);
        CloseClipboard();
        return false;
    }
    // Ownership of global was transferred to the clipboard on success.
    CloseClipboard();
    return true;
}

#else

namespace {

bool writeAll(int fd, const std::string &text)
{
    std::size_t written = 0;
    while (written < text.size())
    {
        const ssize_t n = ::write(fd, text.data() + written, text.size() - written);
        if (n < 0)
        {
            if (errno == EINTR)
                continue;
            return false;
        }
        written += static_cast<std::size_t>(n);
    }
    return true;
}

struct ClipboardCommand
{
    const char *program;
    std::vector<const char *> args;
};

bool tryCommand(const ClipboardCommand &command, const std::string &text, std::string *error, bool &found)
{
    int pipeFds[2];
    if (pipe(pipeFds) != 0)
    {
        if (error)
            *error = "pipe failed";
        return false;
    }
    const pid_t pid = fork();
    if (pid < 0)
    {
        close(pipeFds[0]);
        close(pipeFds[1]);
        if (error)
            *error = "fork failed";
        return false;
    }
    if (pid == 0)
    {
        close(pipeFds[1]);
        dup2(pipeFds[0], STDIN_FILENO);
        close(pipeFds[0]);
        std::vector<char *> argv;
        argv.push_back(const_cast<char *>(command.program));
        for (const char *arg : command.args)
            argv.push_back(const_cast<char *>(arg));
        argv.push_back(nullptr);
        execvp(command.program, argv.data());
        _exit(127);
    }
    close(pipeFds[0]);
    const bool written = writeAll(pipeFds[1], text);
    close(pipeFds[1]);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
    {
    }
    if (WIFEXITED(status) && WEXITSTATUS(status) == 127)
    {
        found = false;
        return false;
    }
    found = true;
    if (!written || !WIFEXITED(status) || WEXITSTATUS(status) != 0)
    {
        if (error)
            *error = "clipboard utility failed";
        return false;
    }
    return true;
}

} // namespace

bool SystemClipboard::copy(const std::string &utf8Text, std::string *error)
{
    // A clipboard utility may exit before reading all input; a broken pipe
    // must surface as a clipboard error instead of terminating the CLI.
    std::signal(SIGPIPE, SIG_IGN);
    const ClipboardCommand commands[] = {
        {"wl-copy", {nullptr}},
        {"xclip", {"-selection", "clipboard", nullptr}},
        {"xsel", {"--clipboard", "--input", nullptr}}
    };
    for (const auto &command : commands)
    {
        bool found = true;
        const bool ok = tryCommand(command, utf8Text, error, found);
        if (ok)
            return true;
        if (found)
            return false;
    }
    if (error)
        *error = "no clipboard utility found (wl-copy, xclip, xsel)";
    return false;
}

#endif

} // namespace cli
} // namespace native
} // namespace parserlog
