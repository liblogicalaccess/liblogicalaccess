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
        dataModel_ = parseDataModel(aid, selectApplication(aid));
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

ByteVector TwicISO7816Commands::selectApplication(const ByteVector &aid)
{
    return getWholeData(getISO7816ReaderCardAdapter()->sendAPDUCommand(
        ISO7816_CLA_ISO_COMPATIBLE, ISO7816_INS_SELECT_FILE, P1_SELECT_BY_DFNAME, 0x00,
        static_cast<unsigned char>(aid.size()), aid, 0x00));
}

void TwicISO7816Commands::selectPIVApplication()
{
    selectApplication({0xA0, 0x00, 0x00, 0x03, 0x08, 0x00, 0x00, 0x10, 0x00});
}

ByteVector TwicISO7816Commands::signChallenge(unsigned char algorithm,
                                              const ByteVector &challenge)
{
    const unsigned char cardAuthenticationKey = 0x9E;
    const size_t maxBlockLength               = 0xFF;

    // An empty response asks for the signature of the challenge.
    auto request   = std::make_shared<TLV>(ISO7816_DATA_OBJECT_RESPONSE);
    auto toSign    = std::make_shared<TLV>(ISO7816_DATA_OBJECT_CHALLENGE);
    toSign->value(challenge);
    TLV authentication(ISO7816_DATA_OBJECT_DYNAMIC_AUTHENTICATION_DATA);
    authentication.value(std::vector<TLVPtr>{request, toSign});
    const ByteVector data = authentication.compute_der();

    // Command chaining, as RSA challenges are longer than a short command.
    size_t offset = 0;
    for (; data.size() - offset > maxBlockLength; offset += maxBlockLength)
    {
        getWholeData(getISO7816ReaderCardAdapter()->sendAPDUCommand(
            ISO7816_CLA_ISO_COMPATIBLE | 0x10, ISO7816_INS_GENERAL_AUTHENTICATE, algorithm,
            cardAuthenticationKey, static_cast<unsigned char>(maxBlockLength),
            ByteVector(data.begin() + offset, data.begin() + offset + maxBlockLength)));
    }
    const ByteVector response = getWholeData(getISO7816ReaderCardAdapter()->sendAPDUCommand(
        ISO7816_CLA_ISO_COMPATIBLE, ISO7816_INS_GENERAL_AUTHENTICATE, algorithm,
        cardAuthenticationKey, static_cast<unsigned char>(data.size() - offset),
        ByteVector(data.begin() + offset, data.end()), 0x00));

    const auto answer = TLV::get_child(TLV::parse_tlvs_der(response, true, false),
                                       ISO7816_DATA_OBJECT_DYNAMIC_AUTHENTICATION_DATA);
    return TLV::get_child(TLV::parse_tlvs_der(answer->value(), true, false),
                          ISO7816_DATA_OBJECT_RESPONSE)
        ->value();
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