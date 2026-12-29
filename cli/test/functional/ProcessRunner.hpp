#pragma once

// Runs a child process without a console and captures its stdout/stderr.
// Windows-only helper of the functional tests: they exercise the real CLI
// executable, so the child must have no console (DETACHED_PROCESS), its
// output goes through pipes, and every run is bounded by a timeout that
// ends with TerminateProcess and a diagnostic.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

namespace parserlog {
namespace native {
namespace cli {
namespace test {

struct ProcessResult
{
    bool started = false;
    std::string startError;
    std::string commandLine;
    DWORD timeoutMs = 0;
    DWORD elapsedMs = 0;
    std::uint32_t exitCode = 0;
    std::string out;
    std::string err;
    bool timedOut = false;
};

struct ProcessRequest
{
    std::string application;             // UTF-8 path to the executable
    std::vector<std::string> arguments;  // UTF-8 arguments without argv[0]
    std::string workingDirectory;        // UTF-8 path; empty inherits the current one
    DWORD timeoutMs = 10000;
};

namespace process_detail {

inline std::string wideToUtf8(const std::wstring &wide)
{
    if (wide.empty())
        return std::string();
    const int length = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (length <= 0)
        return std::string();
    std::string result(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), &result[0], length, nullptr, nullptr);
    return result;
}

inline std::wstring utf8ToWide(const std::string &utf8)
{
    if (utf8.empty())
        return std::wstring();
    const int length = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (length <= 0)
        return std::wstring();
    std::wstring result(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), &result[0], length);
    return result;
}

class UniqueHandle
{
public:
    UniqueHandle() = default;
    explicit UniqueHandle(HANDLE handle)
        : m_Handle(handle)
    {
    }
    ~UniqueHandle() { reset(); }
    UniqueHandle(const UniqueHandle &) = delete;
    UniqueHandle &operator=(const UniqueHandle &) = delete;

    HANDLE get() const { return m_Handle; }
    bool valid() const { return m_Handle != nullptr && m_Handle != INVALID_HANDLE_VALUE; }

    void reset(HANDLE handle = nullptr)
    {
        if (valid())
            CloseHandle(m_Handle);
        m_Handle = handle;
    }

private:
    HANDLE m_Handle = nullptr;
};

inline std::string readPipeToEnd(HANDLE pipe)
{
    std::string data;
    char buffer[4096];
    for (;;)
    {
        DWORD read = 0;
        if (!ReadFile(pipe, buffer, sizeof(buffer), &read, nullptr) || read == 0)
            break;
        data.append(buffer, read);
    }
    return data;
}

} // namespace process_detail

using process_detail::utf8ToWide;
using process_detail::wideToUtf8;

// Quotes one argument by the CommandLineToArgvW rules.
inline std::wstring quoteArgument(const std::wstring &argument)
{
    if (argument.empty())
        return L"\"\"";
    bool needsQuotes = false;
    for (const wchar_t c : argument)
    {
        if (c == L' ' || c == L'\t' || c == L'\n' || c == L'\v' || c == L'"')
        {
            needsQuotes = true;
            break;
        }
    }
    if (!needsQuotes)
        return argument;
    std::wstring quoted;
    quoted.reserve(argument.size() + 2);
    quoted.push_back(L'"');
    std::size_t backslashes = 0;
    for (const wchar_t c : argument)
    {
        if (c == L'\\')
        {
            ++backslashes;
            continue;
        }
        if (c == L'"')
        {
            quoted.append(backslashes * 2 + 1, L'\\');
            quoted.push_back(L'"');
            backslashes = 0;
            continue;
        }
        quoted.append(backslashes, L'\\');
        backslashes = 0;
        quoted.push_back(c);
    }
    quoted.append(backslashes * 2, L'\\');
    quoted.push_back(L'"');
    return quoted;
}

inline std::wstring buildCommandLine(const std::wstring &application, const std::vector<std::wstring> &arguments)
{
    std::wstring commandLine = quoteArgument(application);
    for (const std::wstring &argument : arguments)
    {
        commandLine.push_back(L' ');
        commandLine += quoteArgument(argument);
    }
    return commandLine;
}

// Full diagnostic of a run: command, timeout, exit code and accumulated output.
inline std::string describeProcess(const ProcessResult &result)
{
    std::string text = "command: " + result.commandLine + "\n";
    text += "timeout: " + std::to_string(result.timeoutMs) + " ms\n";
    text += "elapsed: " + std::to_string(result.elapsedMs) + " ms\n";
    if (!result.started)
        text += "start error: " + result.startError + "\n";
    text += "exit code: " + std::to_string(result.exitCode);
    if (result.timedOut)
        text += " (process was terminated after the timeout)";
    text += "\n";
    text += "--- stdout ---\n" + result.out;
    text += "\n--- stderr ---\n" + result.err;
    text += "\n--- end of output ---\n";
    return text;
}

inline ProcessResult runProcess(const ProcessRequest &request)
{
    ProcessResult result;
    result.timeoutMs = request.timeoutMs;
    const ULONGLONG startedAt = GetTickCount64();

    std::vector<std::wstring> wideArguments;
    for (const std::string &argument : request.arguments)
        wideArguments.push_back(utf8ToWide(argument));
    const std::wstring application = utf8ToWide(request.application);
    const std::wstring commandLine = buildCommandLine(application, wideArguments);
    result.commandLine = wideToUtf8(commandLine);

    SECURITY_ATTRIBUTES inheritable = {};
    inheritable.nLength = sizeof(SECURITY_ATTRIBUTES);
    inheritable.bInheritHandle = TRUE;

    HANDLE outReadRaw = nullptr;
    HANDLE outWriteRaw = nullptr;
    HANDLE errReadRaw = nullptr;
    HANDLE errWriteRaw = nullptr;
    if (!CreatePipe(&outReadRaw, &outWriteRaw, &inheritable, 0) ||
        !CreatePipe(&errReadRaw, &errWriteRaw, &inheritable, 0))
    {
        result.startError = "CreatePipe failed with error " + std::to_string(GetLastError());
        if (outReadRaw) CloseHandle(outReadRaw);
        if (outWriteRaw) CloseHandle(outWriteRaw);
        if (errReadRaw) CloseHandle(errReadRaw);
        if (errWriteRaw) CloseHandle(errWriteRaw);
        result.elapsedMs = static_cast<DWORD>(GetTickCount64() - startedAt);
        return result;
    }
    process_detail::UniqueHandle outReader(outReadRaw);
    process_detail::UniqueHandle outWriter(outWriteRaw);
    process_detail::UniqueHandle errReader(errReadRaw);
    process_detail::UniqueHandle errWriter(errWriteRaw);
    // Only the write ends are handed to the child; the read ends stay private.
    SetHandleInformation(outReader.get(), HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(errReader.get(), HANDLE_FLAG_INHERIT, 0);

    HANDLE nullInputRaw = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inheritable,
                                      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    process_detail::UniqueHandle nullInput(nullInputRaw == INVALID_HANDLE_VALUE ? nullptr : nullInputRaw);
    HANDLE stdInput = nullInput.valid() ? nullInput.get() : GetStdHandle(STD_INPUT_HANDLE);

    HANDLE inherited[] = {stdInput, outWriter.get(), errWriter.get()};
    SIZE_T attributeSize = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attributeSize);
    std::vector<unsigned char> attributeStorage(attributeSize);
    auto *attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributeStorage.data());
    bool attributesReady = InitializeProcThreadAttributeList(attributes, 1, 0, &attributeSize) != FALSE;
    if (attributesReady)
    {
        attributesReady = UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited,
                                                     sizeof(inherited), nullptr, nullptr) != FALSE;
    }

    STARTUPINFOEXW startup = {};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = inherited[0];
    startup.StartupInfo.hStdOutput = inherited[1];
    startup.StartupInfo.hStdError = inherited[2];
    startup.lpAttributeList = attributesReady ? attributes : nullptr;

    std::vector<wchar_t> commandLineBuffer(commandLine.begin(), commandLine.end());
    commandLineBuffer.push_back(L'\0');
    const std::wstring workingDirectory = utf8ToWide(request.workingDirectory);

    PROCESS_INFORMATION process = {};
    const DWORD creationFlags = DETACHED_PROCESS | EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT;
    const BOOL created = CreateProcessW(application.c_str(), commandLineBuffer.data(), nullptr, nullptr, TRUE,
                                        creationFlags, nullptr,
                                        workingDirectory.empty() ? nullptr : workingDirectory.c_str(),
                                        &startup.StartupInfo, &process);
    if (attributesReady)
        DeleteProcThreadAttributeList(attributes);
    if (!created)
    {
        result.startError = "CreateProcessW failed with error " + std::to_string(GetLastError());
        result.elapsedMs = static_cast<DWORD>(GetTickCount64() - startedAt);
        return result;
    }
    result.started = true;
    process_detail::UniqueHandle processHandle(process.hProcess);
    process_detail::UniqueHandle threadHandle(process.hThread);
    // The child owns the write ends now; closing ours lets the readers see EOF
    // as soon as the child exits.
    outWriter.reset();
    errWriter.reset();

    std::string out;
    std::string err;
    std::thread outThread([&outReader, &out] { out = process_detail::readPipeToEnd(outReader.get()); });
    std::thread errThread([&errReader, &err] { err = process_detail::readPipeToEnd(errReader.get()); });

    const DWORD wait = WaitForSingleObject(processHandle.get(), request.timeoutMs);
    if (wait == WAIT_TIMEOUT)
    {
        result.timedOut = true;
        TerminateProcess(processHandle.get(), 1);
        WaitForSingleObject(processHandle.get(), INFINITE);
    }
    outThread.join();
    errThread.join();
    outReader.reset();
    errReader.reset();

    DWORD exitCode = 0;
    GetExitCodeProcess(processHandle.get(), &exitCode);
    result.exitCode = exitCode;
    result.out = std::move(out);
    result.err = std::move(err);
    result.elapsedMs = static_cast<DWORD>(GetTickCount64() - startedAt);
    return result;
}

} // namespace test
} // namespace cli
} // namespace native
} // namespace parserlog
