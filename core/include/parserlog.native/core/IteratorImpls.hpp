#pragma once

#include <parserlog.native/core/export.hpp>

#include <fstream>
#include <memory>
#include <string>

namespace parserlog {
namespace native {
namespace core {

class PARSERLOG_NATIVE_CORE_EXPORT LinesIterator
{
public:
    using Ptr = std::shared_ptr<LinesIterator>;

    virtual ~LinesIterator() = default;

    virtual void rewind() = 0;
    virtual bool is_valid() const = 0;
    virtual bool next() = 0;
    virtual std::string current() = 0;
};

PARSERLOG_NATIVE_CORE_EXPORT LinesIterator::Ptr CreateIteratorLines(std::shared_ptr<std::fstream> aFile);

}
}
}
