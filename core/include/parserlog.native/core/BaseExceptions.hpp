#pragma once

#include <parserlog.native/core/export.hpp>

#include <stdexcept>
#include <string>

namespace parserlog {
namespace native {
namespace core {
namespace exceptions {

class PARSERLOG_NATIVE_CORE_EXPORT parserlog_error_base
    :public std::runtime_error
{
public:
    parserlog_error_base(const std::string &aMessage, const int &aErrorCode)
        :std::runtime_error(aMessage), m_ErrorCode(aErrorCode)
    {}

    int GetErrorCode() const
    {
        return m_ErrorCode;
    }

private:
    int m_ErrorCode;
};

}
}
}
}
