#pragma once

#include <string>

namespace parserlog {
namespace native {
namespace cli {

class Clipboard
{
public:
    virtual ~Clipboard() = default;
    virtual bool copy(const std::string &utf8Text, std::string *error = nullptr) = 0;
};

class FakeClipboard : public Clipboard
{
public:
    bool copy(const std::string &utf8Text, std::string *error = nullptr) override
    {
        ++m_CopyAttempts;
        if (m_Fail)
        {
            if (error)
                *error = m_ErrorMessage;
            return false;
        }
        m_Text = utf8Text;
        ++m_SuccessCount;
        return true;
    }

    void setFail(bool fail, const std::string &message = "clipboard unavailable")
    {
        m_Fail = fail;
        m_ErrorMessage = message;
    }

    const std::string &text() const { return m_Text; }
    int copyAttempts() const { return m_CopyAttempts; }
    int successCount() const { return m_SuccessCount; }

private:
    std::string m_Text;
    bool m_Fail = false;
    std::string m_ErrorMessage = "clipboard unavailable";
    int m_CopyAttempts = 0;
    int m_SuccessCount = 0;
};

class SystemClipboard : public Clipboard
{
public:
    bool copy(const std::string &utf8Text, std::string *error = nullptr) override;
};

} // namespace cli
} // namespace native
} // namespace parserlog
