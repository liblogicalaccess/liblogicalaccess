/**
 * \file osdpreaderprovider.cpp
 * \author Adrien J. <adrien-dev@islog.com>
 * \brief Reader Provider OSDP.
 */

#include <logicalaccess/plugins/readers/osdp/osdpchannel.hpp>
#include <logicalaccess/plugins/crypto/tomcrypt.h>
#include <logicalaccess/bufferhelper.hpp>
#include <openssl/rand.h>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>

namespace logicalaccess
{
OSDPChannel::OSDPChannel()
    : isSCB(false)
    , m_installMode(false)
    , m_address(0)
    , m_sequenceNumber(0)
    , m_data(ByteVector())
    , m_reply_type(OSDP_NOCMD)
    , m_securityBlockType(NOSCS)
    , m_securityBlockData(ByteVector())
{
}

void OSDPChannel::unPackage(ByteVector result)
{
    EXCEPTION_ASSERT_WITH_LOG(result.size() >= 6, std::invalid_argument,
                              "A valid buffer size must be at least 6 bytes long");
    EXCEPTION_ASSERT_WITH_LOG(result[0] == 0x53, std::invalid_argument,
                              "Invalid SOM Received.");
    EXCEPTION_ASSERT_WITH_LOG(result[1] == (getAddress() | 0x80),
                              std::invalid_argument, "Invalid Address Received.");

    const size_t packetLength = static_cast<size_t>(result[2] | (result[3] << 8));
    const unsigned char control = result[4];
    const size_t checkLength    = (control & 0x04) ? 2 : 1; // CRC or checksum
    EXCEPTION_ASSERT_WITH_LOG(packetLength >= 6 + checkLength &&
                                  result.size() >= packetLength,
                              std::invalid_argument,
                              "PacketLength and received are not the same.");
    result.resize(packetLength);

    if (checkLength == 2)
    {
        unsigned char first = 0, last = 0;
        ComputeCrcCCITT(0x1D0F, &result[0], packetLength - 2, &first, &last);
        EXCEPTION_ASSERT_WITH_LOG(result[packetLength - 2] == first &&
                                      result[packetLength - 1] == last,
                                  std::invalid_argument, "Invalid CRC Received.");
    }
    else
    {
        unsigned char sum = 0;
        for (unsigned char b : result)
            sum = static_cast<unsigned char>(sum + b);
        EXCEPTION_ASSERT_WITH_LOG(sum == 0, std::invalid_argument,
                                  "Invalid checksum Received.");
    }

    // [index, end[ is what remains to be parsed, without the CRC or checksum.
    size_t index = 5;
    size_t end   = packetLength - checkLength;

    setSequenceNumber(control & 0x03);
    isSCB = (control & 0x08) != 0;
    if (isSCB)
    {
        EXCEPTION_ASSERT_WITH_LOG(index + 2 <= end && result[index] >= 2 &&
                                      index + result[index] < end,
                                  std::invalid_argument, "Invalid security block Received.");
        const size_t length = result[index];
        setSecurityBlockType(static_cast<OSDPSecureChannelType>(result[index + 1]));
        setSecurityBlockData(ByteVector(result.begin() + index + 2,
                                        result.begin() + index + length));
        index += length;
    }
    else
    {
        setSecurityBlockType(NOSCS);
        setSecurityBlockData(ByteVector());
    }

    setCommandsType(static_cast<OSDPCommandsType>(result[index++]));
    if (isSCB && getSecurityBlockType() >= SCS_15 && getSecurityBlockType() <= SCS_18)
    {
        EXCEPTION_ASSERT_WITH_LOG(getSecureChannel(), LibLogicalAccessException,
                                  "Secured answer received without a secure channel.");
        EXCEPTION_ASSERT_WITH_LOG(end >= index + 4, std::invalid_argument,
                                  "The answer is too short to contain a MAC.");
        getSecureChannel()->verifyMAC(ByteVector(result.begin(), result.begin() + end));
        end -= 4;
    }

    ByteVector data(result.begin() + index, result.begin() + end);
    if (!data.empty() && isSCB &&
        (getSecurityBlockType() == SCS_17 || getSecurityBlockType() == SCS_18))
    {
        EXCEPTION_ASSERT_WITH_LOG(data.size() % 16 == 0, std::invalid_argument,
                                  "Invalid length of ciphered data.");
        data = getSecureChannel()->decryptData(data, getSecureChannel()->getCMAC());
        LOG(LogLevel::INFOS) << "OSDP Answer: " << BufferHelper::getHex(data);
    }
    setData(data);
}

ByteVector OSDPChannel::createPackage()
{
    ByteVector cmd;

    cmd.push_back(0x53); // OSDP_SOM
    cmd.push_back(getAddress());
    cmd.push_back(0x00);                             // packetLength
    cmd.push_back(0x00);                             // packetLength
    unsigned char CTRL = getSequenceNumber() | 0x04; // isCRC
    if (isSCB)
        CTRL |= 0x08;
    cmd.push_back(CTRL);

    if (isSCB)
    {
        ByteVector &secureData = getSecurityBlockData();
        EXCEPTION_ASSERT_WITH_LOG(secureData.size() >= 2, LibLogicalAccessException,
                                  "Invalid security block.");
        cmd.push_back(static_cast<unsigned char>(secureData.size()));
        cmd.push_back(getSecurityBlockType());
        cmd.insert(cmd.end(), secureData.begin(),
                   secureData.begin() + static_cast<unsigned int>(secureData.size()) - 2);
    }

    cmd.push_back(static_cast<unsigned char>(getCommandsType()));

    ByteVector data = getData();
    if (isSCB && (getSecurityBlockType() == SCS_17 || getSecurityBlockType() == SCS_18))
    {
        data = getSecureChannel()->encryptData(data, getSecureChannel()->getRMAC());
    }

    cmd.insert(cmd.end(), data.begin(), data.end());

    if (isSCB && getSecurityBlockType() >= SCS_15 && getSecurityBlockType() <= SCS_18)
    {
        short packetLength = static_cast<short>(cmd.size()) + 0x06;
        cmd[2]             = static_cast<unsigned char>(packetLength & 0x00ff);
        cmd[3]             = static_cast<unsigned char>(packetLength >> 8);

        ByteVector mac = getSecureChannel()->computePacketMAC(cmd);
        cmd.insert(cmd.end(), mac.begin(), mac.end());
    }
    else
    {
        short packetLength = static_cast<short>(cmd.size()) + 0x02;
        cmd[2]             = static_cast<unsigned char>(packetLength & 0x00ff);
        cmd[3]             = static_cast<unsigned char>(packetLength >> 8);
    }
    unsigned char first = 0, last = 0;
    ComputeCrcCCITT(0x1D0F, &cmd[0], cmd.size(), &first, &last);
    cmd.push_back(first);
    cmd.push_back(last);


    return cmd;
}
}
