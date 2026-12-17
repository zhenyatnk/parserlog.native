#pragma once

#include <cli/ScreenComposer.hpp>

#include <string>

namespace parserlog {
namespace native {
namespace cli {

enum class Key
{
    Unknown,
    Char,
    Enter,
    Esc,
    Backspace,
    Slash,
    ShiftSlash,
    Up,
    Down,
    Left,
    Right,
    PageUp,
    PageDown,
    Home,
    End,
    CtrlC,
    CtrlM,
    CtrlShiftC,
    Resize
};

struct KeyEvent
{
    Key key = Key::Unknown;
    std::string text;
    bool ambiguousCr = false;
};

struct TerminalSize
{
    int width = 80;
    int height = 24;
};

class Terminal
{
public:
    virtual ~Terminal() = default;
    virtual void begin() = 0;
    virtual void end() = 0;
    virtual TerminalSize size() const = 0;
    virtual bool readKey(KeyEvent &event) = 0;
    virtual void draw(const ScreenFrame &frame) = 0;
};

class PlatformTerminal : public Terminal
{
public:
    PlatformTerminal();
    ~PlatformTerminal() override;

    PlatformTerminal(const PlatformTerminal &) = delete;
    PlatformTerminal &operator=(const PlatformTerminal &) = delete;

    void begin() override;
    void end() override;
    TerminalSize size() const override;
    bool readKey(KeyEvent &event) override;
    void draw(const ScreenFrame &frame) override;

private:
    struct Impl;
    Impl *m_Impl = nullptr;
};

} // namespace cli
} // namespace native
} // namespace parserlog
