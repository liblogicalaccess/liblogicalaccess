/**
 * \file calypsosamiso7816commands.cpp
 * \brief Calypso SAM ISO7816 commands.
 */

#include <logicalaccess/plugins/readers/iso7816/commands/calypsosamiso7816commands.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsosamchip.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
namespace
{
constexpr unsigned char INS_SELECT_DIVERSIFIER  = 0x14;
constexpr unsigned char INS_DIGEST_AUTHENTICATE = 0x82;
constexpr unsigned char INS_GET_CHALLENGE       = 0x84;
constexpr unsigned char INS_DIGEST_INIT         = 0x8A;
constexpr unsigned char INS_DIGEST_UPDATE       = 0x8C;
constexpr unsigned char INS_DIGEST_CLOSE        = 0x8E;

void checkSuccess(const ISO7816Response &response)
{
    EXCEPTION_ASSERT_WITH_LOG(response.getSW1() == 0x90 && response.getSW2() == 0x00,
                              CardException, "The Calypso SAM returned an error.");
}
}

CalypsoSAMISO7816Commands::CalypsoSAMISO7816Commands()
    : CalypsoSAMCommands(CMD_CALYPSOSAMISO7816)
{
}

std::shared_ptr<ISO7816ReaderCardAdapter> CalypsoSAMISO7816Commands::getAdapter() const
{
    const auto adapter =
        std::dynamic_pointer_cast<ISO7816ReaderCardAdapter>(getReaderCardAdapter());
    EXCEPTION_ASSERT_WITH_LOG(adapter, LibLogicalAccessException,
                              "The Calypso SAM has no ISO7816 reader.");
    return adapter;
}

unsigned char CalypsoSAMISO7816Commands::getClassByte() const
{
    const auto chip = std::dynamic_pointer_cast<CalypsoSAMChip>(getChip());
    return chip ? chip->getClassByte() : 0x80;
}

ISO7816Response CalypsoSAMISO7816Commands::send(unsigned char ins, unsigned char p1,
                                                unsigned char p2, const ByteVector &data)
{
    EXCEPTION_ASSERT_WITH_LOG(!data.empty() && data.size() <= 0xFF, LibLogicalAccessException,
                              "Bad length of data for a Calypso SAM.");
    return getAdapter()->sendAPDUCommand(getClassByte(), ins, p1, p2,
                                         static_cast<unsigned char>(data.size()), data);
}

ByteVector CalypsoSAMISO7816Commands::receive(unsigned char ins, unsigned char length)
{
    const auto response =
        getAdapter()->sendAPDUCommand(getClassByte(), ins, 0x00, 0x00, length);
    checkSuccess(response);
    EXCEPTION_ASSERT_WITH_LOG(response.getData().size() == length, LibLogicalAccessException,
                              "Bad length of the answer of the Calypso SAM.");
    return response.getData();
}

void CalypsoSAMISO7816Commands::selectDiversifier(const ByteVector &diversifier)
{
    EXCEPTION_ASSERT_WITH_LOG(diversifier.size() == 4 || diversifier.size() == 8,
                              LibLogicalAccessException,
                              "The serial number of a Calypso card has 4 or 8 bytes.");
    checkSuccess(send(INS_SELECT_DIVERSIFIER, 0x00, 0x00, diversifier));
}

ByteVector CalypsoSAMISO7816Commands::getChallenge(unsigned char length)
{
    return receive(INS_GET_CHALLENGE, length);
}

void CalypsoSAMISO7816Commands::digestInit(bool extendedMode, unsigned char kif,
                                           unsigned char kvc, const ByteVector &data)
{
    // FFh: the key is given by its type and version, not by its position in the SAM.
    constexpr unsigned char BY_TYPE = 0xFF;
    ByteVector parameters           = {kif, kvc};
    parameters.insert(parameters.end(), data.begin(), data.end());
    checkSuccess(send(INS_DIGEST_INIT, extendedMode ? 0x02 : 0x00, BY_TYPE, parameters));
}

void CalypsoSAMISO7816Commands::digestUpdate(const ByteVector &data)
{
    checkSuccess(send(INS_DIGEST_UPDATE, 0x00, 0x00, data));
}

ByteVector CalypsoSAMISO7816Commands::digestClose(unsigned char length)
{
    return receive(INS_DIGEST_CLOSE, length);
}

bool CalypsoSAMISO7816Commands::digestAuthenticate(const ByteVector &signature)
{
    const auto response = send(INS_DIGEST_AUTHENTICATE, 0x00, 0x00, signature);
    if (response.getSW1() == 0x69 && response.getSW2() == 0x88)
        return false;
    checkSuccess(response);
    return true;
}
}
