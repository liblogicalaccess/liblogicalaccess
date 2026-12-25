/**
 * \file elatecbufferparser.hpp
 * \author Adrien J. <adrien.jund@islog.com>
 * \brief Elatec Buffer Parser.
 */

#ifndef ELATECBUFFERPARSER_HPP
#define ELATECBUFFERPARSER_HPP

#include <logicalaccess/readerproviders/circularbufferparser.hpp>
#include <logicalaccess/plugins/readers/elatec/lla_readers_elatec_api.hpp>
#include <string>
#include <vector>

namespace logicalaccess
{
/**
 * \brief Extracts the answers of a TWN3.
 */
class LLA_READERS_ELATEC_API ElatecBufferParser : public CircularBufferParser
{
  public:
    ElatecBufferParser()
    {
    }

    virtual ~ElatecBufferParser()
    {
    }

    ByteVector
    getValidBuffer(boost::circular_buffer<unsigned char> &circular_buffer) override;
};

/**
 * \brief Extracts texts that end with a given suffix, which is not returned.
 *
 * For the TWN4: Simple Protocol in ASCII, and standard firmware.
 */
class LLA_READERS_ELATEC_API ElatecTextBufferParser : public CircularBufferParser
{
  public:
    explicit ElatecTextBufferParser(const std::string &suffix = "\r");

    ByteVector
    getValidBuffer(boost::circular_buffer<unsigned char> &circular_buffer) override;

  private:
    std::string d_suffix;
};

/**
 * \brief Extracts the answers of a TWN4 that uses the Simple Protocol in binary. The length
 * is not returned.
 */
class LLA_READERS_ELATEC_API ElatecBinaryBufferParser : public CircularBufferParser
{
  public:
    ByteVector
    getValidBuffer(boost::circular_buffer<unsigned char> &circular_buffer) override;
};
}

#endif /* ELATECBUFFERPARSER_HPP */
