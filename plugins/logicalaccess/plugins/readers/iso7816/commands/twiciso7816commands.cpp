/**
 * \file twiciso7816commands.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Twic ISO7816 commands.
 */

#include <logicalaccess/plugins/readers/iso7816/commands/twiciso7816commands.hpp>
#include <logicalaccess/services/accesscontrol/formats/fascn200bitformat.hpp>

#include <iostream>
#include <iomanip>
#include <sstream>
#include <cstring>

#include <logicalaccess/services/accesscontrol/formats/bithelper.hpp>

namespace logicalaccess
{
TwicISO7816Commands::TwicISO7816Commands()
    : ISO7816ISO7816Commands(CMD_TWICISO7816)
{
}

TwicISO7816Commands::TwicISO7816Commands(std::string ct)
    : ISO7816ISO7816Commands(ct)
{
}

TwicISO7816Commands::~TwicISO7816Commands()
{
}

void TwicISO7816Commands::selectTWICApplication()
{
    // Partial identifier: the card completes it with the version of its data model.
    ByteVector aid = {0xA0, 0x00, 0x00, 0x03, 0x67, 0x20, 0x00, 0x00, 0x01};

    const auto select = [&]() {
        dataModel_ = TWIC_DATA_MODEL_UNKNOWN;
        dataModel_ = parseDataModel(
            aid, getWholeData(getISO7816ReaderCardAdapter()->sendAPDUCommand(
                     ISO7816_CLA_ISO_COMPATIBLE, ISO7816_INS_SELECT_FILE,
                     P1_SELECT_BY_DFNAME, 0x00, static_cast<unsigned char>(aid.size()),
                     aid, 0x00)));
    };

    try
    {
        // Non gouvernemental card
        select();
    }
    catch (std::exception &)
    {
        // Gouvernemental card
        aid[5] = 0x10;
        select();
    }
}

ByteVector TwicISO7816Commands::getUnsignedCardholderUniqueIdentifier()
{
    return getDataObject(0x5FC104);
}

ByteVector TwicISO7816Commands::getTWICPrivacyKey()
{
    return getDataObject(0xDFC101);
}

ByteVector TwicISO7816Commands::getCardholderUniqueIdentifier()
{
    return getDataObject(0x5FC102);
}

ByteVector TwicISO7816Commands::getCardHolderFingerprints()
{
    return getDataObject(0xDFC103);
}

ByteVector TwicISO7816Commands::getSecurityObject()
{
    return getDataObject(0xDFC10F);
}
}