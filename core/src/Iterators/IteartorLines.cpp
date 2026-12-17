#include <parserlog.native/core/IteratorImpls.hpp>

#include <stdexcept>

namespace parserlog {
namespace native {
namespace core {

class CIteratorLines
    :public LinesIterator
{
public:
    explicit CIteratorLines(std::shared_ptr<std::fstream> aFile)
        :m_File(aFile), m_IsValid(false), m_Current("")
    {}

    void rewind() override
    {
        m_Current = "";
        m_IsValid = false;
        m_File->seekg(0, m_File->beg);
    }

    bool is_valid() const override
    {
        return m_IsValid;
    }

    bool next() override
    {
        return m_IsValid = !!(std::getline(*m_File, m_Current));
    }

    std::string current() override
    {
        if (!is_valid()) {
            throw std::out_of_range("iterator out of range");
        }
        return m_Current;
    }

private:
    std::shared_ptr<std::fstream> m_File;
    bool m_IsValid;
    std::string m_Current;
};

LinesIterator::Ptr CreateIteratorLines(std::shared_ptr<std::fstream> aFile)
{
    return LinesIterator::Ptr(new CIteratorLines(aFile));
}

}
}
}
