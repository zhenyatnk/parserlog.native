#pragma once

// RAII wrapper around a Windows pseudo console (ConPTY) for the console-level
// tests (level [4]): the real CLI executable runs attached to conhost, keys
// arrive as VT bytes through the input pipe and the rendered screen leaves
// through the output pipe.
//
// Finding of the spike (design.md, «Результат спайка»): the test process has
// redirected pipe handles as its standard handles, and CreateProcessW copies
// their *values* into the child even with bInheritHandles = FALSE, so the CLI
// would see invalid handles and refuse the interactive mode. The child is
// therefore started with STARTF_USESTDHANDLES and NULL handles: the console
// subsystem then substitutes the pseudo console's own handles.

#include "VtScreen.hpp"

#include "../functional/ProcessRunner.hpp"

#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace parserlog {
namespace native {
namespace cli {
namespace test {

class PseudoConsole
{
public:
    PseudoConsole() = default;
    ~PseudoConsole() { close(); }

    PseudoConsole(const PseudoConsole &) = delete;
    PseudoConsole &operator=(const PseudoConsole &) = delete;

    bool open(int width, int height, std::string *error)
    {
        close();
        SECURITY_ATTRIBUTES attributes = {};
        attributes.nLength = sizeof(SECURITY_ATTRIBUTES);
        if (!CreatePipe(&m_InputRead, &m_InputWrite, &attributes, 0) ||
            !CreatePipe(&m_OutputRead, &m_OutputWrite, &attributes, 0))
        {
            if (error)
                *error = "CreatePipe failed with error " + std::to_string(GetLastError());
            close();
            return false;
        }
        COORD size = {};
        size.X = static_cast<SHORT>(std::max(1, width));
        size.Y = static_cast<SHORT>(std::max(1, height));
        const HRESULT result = CreatePseudoConsole(size, m_InputRead, m_OutputWrite, 0, &m_Handle);
        if (FAILED(result))
        {
            if (error)
                *error = "CreatePseudoConsole failed with error " + std::to_string(static_cast<unsigned long>(result));
            close();
            return false;
        }
        m_Width = size.X;
        m_Height = size.Y;
        return true;
    }

    // Must be called once the child process exists: conhost owns the server
    // ends from now on, and keeping our copies would hide EOF from the reader.
    void releaseServerEnds()
    {
        if (m_InputRead)
            CloseHandle(m_InputRead);
        m_InputRead = nullptr;
        if (m_OutputWrite)
            CloseHandle(m_OutputWrite);
        m_OutputWrite = nullptr;
    }

    bool resize(int width, int height, std::string *error)
    {
        if (!m_Handle)
        {
            if (error)
                *error = "pseudo console is not open";
            return false;
        }
        COORD size = {};
        size.X = static_cast<SHORT>(std::max(1, width));
        size.Y = static_cast<SHORT>(std::max(1, height));
        const HRESULT result = ResizePseudoConsole(m_Handle, size);
        if (FAILED(result))
        {
            if (error)
                *error = "ResizePseudoConsole failed with error " + std::to_string(static_cast<unsigned long>(result));
            return false;
        }
        m_Width = size.X;
        m_Height = size.Y;
        return true;
    }

    void writeInput(const std::string &bytes)
    {
        std::size_t done = 0;
        while (done < bytes.size())
        {
            DWORD written = 0;
            if (!WriteFile(m_InputWrite, bytes.data() + done, static_cast<DWORD>(bytes.size() - done), &written, nullptr) ||
                written == 0)
                break;
            done += written;
        }
    }

    HPCON handle() const { return m_Handle; }
    HANDLE outputRead() const { return m_OutputRead; }
    int width() const { return m_Width; }
    int height() const { return m_Height; }

    // Signals conhost to shut down; it then closes the output pipe, which the
    // reader observes as EOF. Call closePipes() only after the reader stopped.
    void closePseudoConsole()
    {
        if (m_Handle)
        {
            ClosePseudoConsole(m_Handle);
            m_Handle = nullptr;
        }
    }

    void closePipes()
    {
        if (m_InputRead)
            CloseHandle(m_InputRead);
        if (m_InputWrite)
            CloseHandle(m_InputWrite);
        if (m_OutputRead)
            CloseHandle(m_OutputRead);
        if (m_OutputWrite)
            CloseHandle(m_OutputWrite);
        m_InputRead = nullptr;
        m_InputWrite = nullptr;
        m_OutputRead = nullptr;
        m_OutputWrite = nullptr;
    }

    void close()
    {
        closePseudoConsole();
        closePipes();
    }

private:
    HPCON m_Handle = nullptr;
    HANDLE m_InputRead = nullptr;
    HANDLE m_InputWrite = nullptr;
    HANDLE m_OutputRead = nullptr;
    HANDLE m_OutputWrite = nullptr;
    int m_Width = 0;
    int m_Height = 0;
};

// The CLI running inside a pseudo console: process, output reader and the
// emulated screen. Positive expectations are "until the screen contains X"
// with a timeout; the only sleep is a negative liveness check (the process
// must still be running a moment after Ctrl+C).
class ConsoleSession
{
public:
    static const DWORD kDefaultTimeoutMs = 10000;

    ConsoleSession() = default;
    ~ConsoleSession()
    {
        if (m_Process)
        {
            TerminateProcess(m_Process, 1);
            WaitForSingleObject(m_Process, INFINITE);
        }
        finishOutput();
    }

    ConsoleSession(const ConsoleSession &) = delete;
    ConsoleSession &operator=(const ConsoleSession &) = delete;

    bool start(const std::string &application, const std::vector<std::string> &arguments,
               const std::string &workingDirectory, int width, int height, std::string *error)
    {
        if (!m_Console.open(width, height, error))
            return false;

        STARTUPINFOEXW startup = {};
        startup.StartupInfo.cb = sizeof(startup);
        // NULL standard handles on purpose: see the file comment.
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdInput = nullptr;
        startup.StartupInfo.hStdOutput = nullptr;
        startup.StartupInfo.hStdError = nullptr;

        SIZE_T attributeSize = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &attributeSize);
        std::vector<unsigned char> storage(attributeSize);
        startup.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        bool ready = InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &attributeSize) != FALSE;
        if (ready)
        {
            ready = UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, m_Console.handle(),
                                              sizeof(m_Console.handle()), nullptr, nullptr) != FALSE;
        }

        std::wstring commandLine = utf8ToWide(application);
        for (const std::string &argument : arguments)
        {
            commandLine.push_back(L' ');
            commandLine += quoteArgument(utf8ToWide(argument));
        }
        std::vector<wchar_t> commandLineBuffer(commandLine.begin(), commandLine.end());
        commandLineBuffer.push_back(L'\0');
        const std::wstring directory = utf8ToWide(workingDirectory);

        PROCESS_INFORMATION process = {};
        const BOOL created = CreateProcessW(utf8ToWide(application).c_str(), commandLineBuffer.data(), nullptr, nullptr, FALSE,
                                            EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT, nullptr,
                                            directory.empty() ? nullptr : directory.c_str(), &startup.StartupInfo, &process);
        if (ready)
            DeleteProcThreadAttributeList(startup.lpAttributeList);
        if (!created)
        {
            if (error)
                *error = "CreateProcessW failed with error " + std::to_string(GetLastError());
            m_Console.close();
            return false;
        }
        CloseHandle(process.hThread);
        m_Process = process.hProcess;
        m_ExitCode = STILL_ACTIVE;
        m_TimedOut = false;
        m_Console.releaseServerEnds();
        m_Screen = std::unique_ptr<VtScreen>(new VtScreen(width, height));
        m_Reader = std::thread([this] { readOutput(); });
        return true;
    }

    void send(const std::string &bytes)
    {
        m_Console.writeInput(bytes);
    }

    const VtScreen &screen() const { return *m_Screen; }

    bool resize(int width, int height, std::string *error = nullptr)
    {
        if (!m_Console.resize(width, height, error))
            return false;
        if (m_Screen)
            m_Screen->resize(width, height);
        return true;
    }

    // Polls the screen until `predicate` holds or the timeout expires.
    bool waitFor(const std::function<bool(const VtScreen &)> &predicate, DWORD timeoutMs = kDefaultTimeoutMs)
    {
        const ULONGLONG deadline = GetTickCount64() + timeoutMs;
        for (;;)
        {
            if (m_Screen && predicate(*m_Screen))
                return true;
            if (GetTickCount64() >= deadline)
                return false;
            Sleep(10);
        }
    }

    bool waitForText(const std::string &utf8, DWORD timeoutMs = kDefaultTimeoutMs)
    {
        return waitFor([&utf8](const VtScreen &screen) { return screen.contains(utf8); }, timeoutMs);
    }

    bool waitForRowText(int row, const std::string &utf8, DWORD timeoutMs = kDefaultTimeoutMs)
    {
        return waitFor([&](const VtScreen &screen) { return screen.rowContains(row, utf8); }, timeoutMs);
    }

    // Waits until the raw output contains `sequence` (used for the restore
    // sequences that leave no trace in the grid).
    bool waitForRawSequence(const std::string &sequence, DWORD timeoutMs = kDefaultTimeoutMs)
    {
        return waitFor([&](const VtScreen &screen) { return screen.raw().find(sequence) != std::string::npos; }, timeoutMs);
    }

    bool processAlive() const
    {
        if (!m_Process)
            return false;
        return WaitForSingleObject(m_Process, 0) == WAIT_TIMEOUT;
    }

    // Waits for the CLI to exit (terminating it on timeout), then closes the
    // pseudo console and joins the reader so that the tail of the output is
    // available through screen().
    bool waitForExit(DWORD timeoutMs = kDefaultTimeoutMs)
    {
        if (!m_Process)
            return true;
        const DWORD wait = WaitForSingleObject(m_Process, timeoutMs);
        if (wait == WAIT_TIMEOUT)
        {
            m_TimedOut = true;
            TerminateProcess(m_Process, 1);
            WaitForSingleObject(m_Process, INFINITE);
        }
        GetExitCodeProcess(m_Process, &m_ExitCode);
        CloseHandle(m_Process);
        m_Process = nullptr;
        finishOutput();
        return !m_TimedOut;
    }

    DWORD exitCode() const { return m_ExitCode; }
    bool timedOut() const { return m_TimedOut; }

    // Screen dump plus the tail of the raw output for failure messages.
    std::string describe() const
    {
        std::string text;
        if (m_Screen)
            text += "--- экран (ConPTY) ---\n" + m_Screen->dump();
        if (m_Screen)
        {
            const std::string raw = m_Screen->raw();
            text += "--- сырой вывод, последние 600 байт ---\n";
            text += escapeForLog(raw.size() > 600 ? raw.substr(raw.size() - 600) : raw);
            text += "\n";
        }
        text += "код возврата: " + std::to_string(m_ExitCode) + (m_TimedOut ? " (превышен таймаут, процесс завершён)" : "") + "\n";
        return text;
    }

private:
    static std::string escapeForLog(const std::string &raw)
    {
        std::string out;
        for (const unsigned char c : raw)
        {
            if (c == 0x1b)
                out += "ESC";
            else if (c == '\r')
                out += "\\r";
            else if (c == '\n')
                out += "\\n";
            else if (c < 0x20)
            {
                char buffer[8];
                sprintf_s(buffer, "\\x%02X", c);
                out += buffer;
            }
            else
                out.push_back(static_cast<char>(c));
        }
        return out;
    }

    void readOutput()
    {
        const HANDLE pipe = m_Console.outputRead();
        char buffer[4096];
        for (;;)
        {
            DWORD read = 0;
            if (!ReadFile(pipe, buffer, sizeof(buffer), &read, nullptr) || read == 0)
                break;
            if (m_Screen)
                m_Screen->feed(std::string(buffer, read));
        }
    }

    void finishOutput()
    {
        // Order matters: conhost closes the pipe first, the reader sees EOF,
        // and only then may the pipe handles be closed under it.
        m_Console.closePseudoConsole();
        if (m_Reader.joinable())
            m_Reader.join();
        m_Console.closePipes();
    }

    PseudoConsole m_Console;
    HANDLE m_Process = nullptr;
    std::unique_ptr<VtScreen> m_Screen;
    std::thread m_Reader;
    DWORD m_ExitCode = STILL_ACTIVE;
    bool m_TimedOut = false;
};

} // namespace test
} // namespace cli
} // namespace native
} // namespace parserlog
