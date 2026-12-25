/**
 * \file elatecbufferparser.cpp
 * \author Adrien J. <adrien.jund@islog.com>
 * \brief Elatec buffer parser.
 */

#include <logicalaccess/plugins/readers/elatec/readercardadapters/elatecbufferparser.hpp>

#include <algorithm>

namespace logicalaccess
{
ByteVector
ElatecBufferParser::getValidBuffer(boost::circular_buffer<unsigned char> &circular_buffer)
{
    ByteVector result;

    if (circular_buffer.size() >= 5)
    {
        unsigned char buflength = circular_buffer[0];
        if (buflength < 5)
        {
            // Not the start of an answer
            circular_buffer.pop_front();
        }
        else if (circular_buffer.size() >= buflength)
        {
            result.assign(circular_buffer.begin(), circular_buffer.begin() + buflength);
            circular_buffer.erase(circular_buffer.begin(),
                                  circular_buffer.begin() + buflength);
        }
    }
    return result;
}

ElatecTextBufferParser::ElatecTextBufferParser(const std::string &suffix)
    : d_suffix(suffix.empty() ? "\r" : suffix)
{
}

ByteVector
ElatecTextBufferParser::getValidBuffer(boost::circular_buffer<unsigned char> &buffer)
{
    for (;;)
    {
        const auto end =
            std::search(buffer.begin(), buffer.end(), d_suffix.begin(), d_suffix.end(),
                        [](unsigned char received, char expected) {
                            return received == static_cast<unsigned char>(expected);
                        });
        if (end == buffer.end())
            return ByteVector();

        const ByteVector text(buffer.begin(), end);
        buffer.erase(buffer.begin(), end + static_cast<std::ptrdiff_t>(d_suffix.size()));
        // An empty result means that the message is not complete.
        if (!text.empty())
            return text;
    }
}

ByteVector
ElatecBinaryBufferParser::getValidBuffer(boost::circular_buffer<unsigned char> &buffer)
{
    while (buffer.size() >= 2)
    {
        const size_t length = static_cast<size_t>(buffer[0] | (buffer[1] << 8));
        if (buffer.size() < length + 2)
            break;

        const auto begin = buffer.begin() + 2;
        const auto end   = begin + static_cast<std::ptrdiff_t>(length);
        const ByteVector message(begin, end);
        buffer.erase(buffer.begin(), end);
        if (!message.empty())
            return message;
    }
    return ByteVector();
}
}
