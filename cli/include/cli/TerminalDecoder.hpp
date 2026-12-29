#pragma once

#include <cli/Terminal.hpp>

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

// Pure functions of the terminal layer: key decoding and VT frame
// composition. They do not touch a console or a terminal, so they are
// covered by unit tests (Win32KeyDecoderTest, PosixKeyDecoderTest,
// VtFrameTest); PlatformTerminal only feeds them records/bytes and writes
// the resulting string.

#ifdef _WIN32
// Decodes one key-down record. Ctrl/Shift are passed in explicitly so that
// the decoder can be checked without a console. Key::Unknown means "ignore
// the record" (no character, unrecognized combination).
KeyEvent decodeWin32KeyRecord(const KEY_EVENT_RECORD &record, bool ctrl, bool shift);

std::wstring utf8ToWide(const std::string &text);
#endif

// Source of raw input bytes with a read timeout; lets the POSIX escape
// decoder run against any buffer, including a fake one in tests.
class ByteSource
{
public:
    virtual ~ByteSource() = default;
    // Returns true and stores the next byte when one arrived within timeoutMs.
    virtual bool next(unsigned char &out, int timeoutMs) = 0;
};

// Decodes one key from the POSIX byte stream after `firstByte` was read.
// May consume continuation bytes of an escape sequence from `source`.
// Returns false when the byte carries no key and must be skipped.
bool decodePosixKey(ByteSource &source, unsigned char firstByte, KeyEvent &event);

// Reads and decodes an escape sequence after the introducer ESC was read.
// A lone ESC (no continuation within the source timeout) decodes to Key::Esc.
KeyEvent decodeEscapeSequence(ByteSource &source);

#ifdef _WIN32
using VtFrameText = std::wstring;
#else
using VtFrameText = std::string;
#endif

// Builds the VT string of a frame: every row starts with positioning and
// `ESC[2K`, segments carry SGR style codes, every row ends with `ESC[0m`.
VtFrameText composeVtFrame(const ScreenFrame &frame);

} // namespace cli
} // namespace native
} // namespace parserlog
