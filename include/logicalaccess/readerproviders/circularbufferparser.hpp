/**
 * \file circularbufferparser.hpp
 * \author Adrien J. <adrien.jund@islog.com>
 * \brief A CircularBufferParser class.
 */

#ifndef CIRCULARBUFFERPARSER_HPP
#define CIRCULARBUFFERPARSER_HPP

#include <vector>
#include <boost/circular_buffer.hpp>

#include <logicalaccess/readerproviders/datatransport.hpp>

namespace logicalaccess
{
/**
 * \brief Extracts the messages of a reader from the bytes that are received.
 */
class LLA_CORE_API CircularBufferParser
{
  public:
    CircularBufferParser()
    {
    }

    virtual ~CircularBufferParser()
    {
    }

    /**
     * \brief Take the next complete message out of the buffer.
     * \param circular_buffer The bytes received so far. The ones that are returned are removed.
     * \return The message, or an empty buffer if it is not complete yet. This base class returns
     * everything that was received.
     */
    virtual ByteVector
    getValidBuffer(boost::circular_buffer<unsigned char> &circular_buffer);
};
}

#endif /* CIRCULARBUFFERPARSER_HPP */