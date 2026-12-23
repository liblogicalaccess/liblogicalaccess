/**
 * \file iso7816iso7816commands.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief ISO7816 commands.
 */

#include <logicalaccess/plugins/readers/iso7816/commands/iso7816iso7816commands.hpp>
#include <logicalaccess/myexception.hpp>

#include <cstring>

namespace logicalaccess
{
ISO7816ISO7816Commands::ISO7816ISO7816Commands()
    : ISO7816Commands(CMD_ISO7816ISO7816)
{
}

ISO7816ISO7816Commands::ISO7816ISO7816Commands(std::string ct)
    : ISO7816Commands(ct)
{
}

ISO7816ISO7816Commands::~ISO7816ISO7816Commands() {}

void ISO7816ISO7816Commands::setP1P2(size_t offset, unsigned short efid, unsigned char &p1,
                                     unsigned char &p2)
{
    p1 = 0x00;
    p2 = 0x00;

    if (efid == 0)
    {
        p1 = 0x7f & (offset >> 8);
    }
    else
    {
        p1 = 0x80 | (0x1f & efid);
    }
    p2 = 0xff & offset;
}

ByteVector ISO7816ISO7816Commands::readBinary(size_t length, size_t offset, unsigned short efid)
{
    unsigned char p1, p2;

    setP1P2(offset, efid, p1, p2);
    auto result =
        (length > 0) ? getISO7816ReaderCardAdapter()->sendAPDUCommand(
                           ISO7816_CLA_ISO_COMPATIBLE, ISO7816_INS_READ_BINARY, p1, p2,
                           static_cast<unsigned char>(length))
                     : getISO7816ReaderCardAdapter()->sendAPDUCommand(
                           ISO7816_CLA_ISO_COMPATIBLE, ISO7816_INS_READ_BINARY, p1, p2);

    return result.getData();
}

void ISO7816ISO7816Commands::writeBinary(const ByteVector &data, size_t offset,
                                         short unsigned efid)
{
    unsigned char p1, p2;

    setP1P2(offset, efid, p1, p2);
    getISO7816ReaderCardAdapter()->sendAPDUCommand(
        ISO7816_CLA_ISO_COMPATIBLE, ISO7816_INS_WRITE_BINARY, p1, p2,
        static_cast<unsigned char>(data.size()), data);
}

void ISO7816ISO7816Commands::updateBinary(const ByteVector &data, size_t offset,
                                          unsigned short efid)
{
    unsigned char p1, p2;

    setP1P2(offset, efid, p1, p2);
    getISO7816ReaderCardAdapter()->sendAPDUCommand(
        ISO7816_CLA_ISO_COMPATIBLE, ISO7816_INS_UPDATE_BINARY, p1, p2,
        static_cast<unsigned char>(data.size()), data);
}

void ISO7816ISO7816Commands::eraseBinary(size_t offset, unsigned short efid)
{
    unsigned char p1, p2;

    setP1P2(offset, efid, p1, p2);
    getISO7816ReaderCardAdapter()->sendAPDUCommand(ISO7816_CLA_ISO_COMPATIBLE,
                                                   ISO7816_INS_ERASE_BINARY, p1, p2);
}

ByteVector ISO7816ISO7816Commands::getData(unsigned short dataObject, size_t length)
{
    return getISO7816ReaderCardAdapter()
        ->sendAPDUCommand(ISO7816_CLA_ISO_COMPATIBLE, ISO7816_INS_GET_DATA,
                          (0xff & (dataObject >> 8)), (0xff & dataObject),
                          static_cast<unsigned char>(length))
        .getData();
}

ByteVector ISO7816ISO7816Commands::getDataList(const ByteVector &data, size_t length,
                                    unsigned short efid)
{
    const auto send = [&](unsigned char le) {
        return getISO7816ReaderCardAdapter()->sendAPDUCommand(
            ISO7816_CLA_ISO_COMPATIBLE, ISO7816_INS_GET_DATA_LIST, (0xff & (efid >> 8)),
            (0xff & efid), static_cast<unsigned char>(data.size()), data, le);
    };

    auto response = send(static_cast<unsigned char>(length));
    if (response.getSW1() == 0x6C)
    {
        // Wrong expected length, the card tells the right one.
        response = send(response.getSW2());
    }
    return getWholeData(response);
}

ByteVector ISO7816ISO7816Commands::getWholeData(ISO7816Response response)
{
    // Large enough for any object, stops a card which would never end.
    const size_t maxLength = 0x10000;

    const auto getNext = [&](unsigned char le) {
        return getISO7816ReaderCardAdapter()->sendAPDUCommand(
            ISO7816_CLA_ISO_COMPATIBLE, ISO7816_INS_GET_RESPONSE, 0x00, 0x00, le);
    };

    ByteVector data = response.getData();
    while (response.getSW1() == 0x61)
    {
        const unsigned char remaining = response.getSW2();
        response                      = getNext(remaining);
        if (response.getData().empty() && response.getSW1() == 0x90 && remaining == 0x00)
        {
            // Some cards take a null length literally rather than as 256 bytes.
            response = getNext(0xFF);
        }

        const ByteVector part = response.getData();
        EXCEPTION_ASSERT_WITH_LOG(!part.empty() && data.size() + part.size() <= maxLength,
                                  CardException, "Cannot get the remaining data of the response.");
        data.insert(data.end(), part.begin(), part.end());
    }

    // 62xx are only warnings, such as less data than expected.
    if (response.getSW1() != 0x90 && response.getSW1() != 0x62)
    {
        const bool notFound = response.getSW1() == 0x6A &&
                              (response.getSW2() == 0x82 || response.getSW2() == 0x88);
        THROW_EXCEPTION_WITH_LOG(CardException, "The card returned an error.",
                                 notFound ? CardException::NOT_FOUND
                                          : CardException::UNKNOWN_ERROR);
    }
    return data;
}

void ISO7816ISO7816Commands::putData(const ByteVector &data, unsigned short dataObject)
{
    getISO7816ReaderCardAdapter()->sendAPDUCommand(
        ISO7816_CLA_ISO_COMPATIBLE, ISO7816_INS_PUT_DATA, (0xff & (dataObject >> 8)),
        (0xff & dataObject), static_cast<unsigned char>(data.size()), data);
}

ByteVector ISO7816ISO7816Commands::getResponse(unsigned char maxlength)
{
    return getISO7816ReaderCardAdapter()
        ->sendAPDUCommand(ISO7816_CLA_ISO_COMPATIBLE, ISO7816_INS_GET_RESPONSE, 0x00,
                          0x00, maxlength)
        .getData();
}

void ISO7816ISO7816Commands::selectFile(unsigned char p1, unsigned char p2,
                                        const ByteVector &data)
{
    getISO7816ReaderCardAdapter()->sendAPDUCommand(
        ISO7816_CLA_ISO_COMPATIBLE, ISO7816_INS_SELECT_FILE, p1, p2,
        static_cast<unsigned char>(data.size()), data);
}

ByteVector ISO7816ISO7816Commands::readRecords(unsigned short fid,
                                               unsigned char start_record,
                                               ISORecords record_number)
{
    unsigned char p1 = start_record;
    unsigned char p2 = record_number & 0x0f;
    if (fid != 0)
    {
        p2 += static_cast<unsigned char>((fid & 0xff) << 3);
    }

    return getISO7816ReaderCardAdapter()
        ->sendAPDUCommand(ISO7816_CLA_ISO_COMPATIBLE, ISO7816_INS_READ_RECORDS, p1, p2,
                          0x00)
        .getData();
}

void ISO7816ISO7816Commands::appendrecord(const ByteVector &data, unsigned short fid)
{
    unsigned char p1 = 0x00;
    unsigned char p2 = 0x00;
    if (fid != 0)
    {
        p2 += static_cast<unsigned char>((fid & 0xff) << 3);
    }

    getISO7816ReaderCardAdapter()->sendAPDUCommand(
        ISO7816_CLA_ISO_COMPATIBLE, ISO7816_INS_APPEND_RECORD, p1, p2,
        static_cast<unsigned char>(data.size()), data);
}

ByteVector ISO7816ISO7816Commands::getChallenge(unsigned int length)
{
    return getISO7816ReaderCardAdapter()
        ->sendAPDUCommand(ISO7816_CLA_ISO_COMPATIBLE, ISO7816_INS_GET_CHALLENGE, 0x00,
                          0x00, static_cast<unsigned char>(length))
        .getData();
}

void ISO7816ISO7816Commands::externalAuthenticate(unsigned char algorithm,
                                                  bool globalReference,
                                                  unsigned char keyno,
                                                  const ByteVector &data)
{
    unsigned char p2 = keyno & 0x0F;
    if (!globalReference)
    {
        p2 |= 0x80;
    }

    getISO7816ReaderCardAdapter()->sendAPDUCommand(
        ISO7816_CLA_ISO_COMPATIBLE, ISO7816_INS_EXTERNAL_AUTHENTICATE, algorithm, p2,
        static_cast<unsigned char>(data.size()), data);
}

ByteVector ISO7816ISO7816Commands::externalAuthenticate(unsigned char algorithm,
                                                        bool globalReference,
                                                        unsigned char keyno,
                                                        const ByteVector &data,
                                                        unsigned char le)
{
    unsigned char p2 = keyno & 0x0F;
    if (!globalReference)
    {
        p2 |= 0x80;
    }

    return getISO7816ReaderCardAdapter()
        ->sendAPDUCommand(ISO7816_CLA_ISO_COMPATIBLE, ISO7816_INS_EXTERNAL_AUTHENTICATE,
                          algorithm, p2, static_cast<unsigned char>(data.size()), data,
                          le)
        .getData();
}

ByteVector ISO7816ISO7816Commands::internalAuthenticate(unsigned char algorithm,
                                                        bool globalReference,
                                                        unsigned char keyno,
                                                        const ByteVector &RPCD2,
                                                        unsigned int length)
{
    unsigned char p2 = keyno & 0x0F;
    if (!globalReference)
    {
        p2 |= 0x80;
    }

    return getISO7816ReaderCardAdapter()->sendAPDUCommand(
        ISO7816_CLA_ISO_COMPATIBLE, ISO7816_INS_INTERNAL_AUTHENTICATE, algorithm, p2,
        static_cast<unsigned char>(RPCD2.size()), RPCD2,
        static_cast<unsigned char>(length)).getData();
}

ByteVector ISO7816ISO7816Commands::generalAuthenticate(unsigned char algorithm,
                                                       bool globalReference,
                                                       unsigned char keyno,
                                                       const ByteVector &dataField,
                                                       unsigned char le)
{
    unsigned char p2 = keyno & 0x0F;
    if (!globalReference)
    {
        p2 |= 0x80;
    }

    if (dataField.size() > 0)
    {
        return getISO7816ReaderCardAdapter()->sendAPDUCommand(
            ISO7816_CLA_ISO_COMPATIBLE, ISO7816_INS_GENERAL_AUTHENTICATE, algorithm, p2,
            static_cast<unsigned char>(dataField.size()), dataField, le).getData();
    }
    else
    {
        return getISO7816ReaderCardAdapter()->sendAPDUCommand(
            ISO7816_CLA_ISO_COMPATIBLE, ISO7816_INS_GENERAL_AUTHENTICATE, algorithm, p2,
            le).getData();
    }
}

ByteVector ISO7816ISO7816Commands::generalAuthenticate_challenge(unsigned char algorithm,
                                                                 bool globalReference,
                                                                 unsigned char keyno)
{
    auto tlv_authdata =
        std::make_shared<TLV>(ISO7816_DATA_OBJECT_DYNAMIC_AUTHENTICATION_DATA);

    tlv_authdata->value(std::make_shared<TLV>(ISO7816_DATA_OBJECT_CHALLENGE));

	auto result = generalAuthenticate(algorithm, globalReference, keyno, tlv_authdata->compute(), 0x00);
    auto rtlv_authdata = TLV::parse_tlvs(result);
    EXCEPTION_ASSERT_WITH_LOG(rtlv_authdata.size() > 0, LibLogicalAccessException,
                                "Bad Dynamic Authentication Data TLV response format.");
    EXCEPTION_ASSERT_WITH_LOG(rtlv_authdata.at(0)->tag() ==
                                  ISO7816_DATA_OBJECT_DYNAMIC_AUTHENTICATION_DATA,
                              LibLogicalAccessException, "Wrong TLV tag response.");
    auto rtlv_authdata_childs = TLV::parse_tlvs(rtlv_authdata.at(0)->value());
    EXCEPTION_ASSERT_WITH_LOG(rtlv_authdata_childs.size() > 0, LibLogicalAccessException,
                              "Bad Challenge TLV response format.");
    EXCEPTION_ASSERT_WITH_LOG(rtlv_authdata_childs.at(0)->tag() ==
                                  ISO7816_DATA_OBJECT_CHALLENGE,
                              LibLogicalAccessException, "Wrong TLV tag response.");
    return rtlv_authdata_childs.at(0)->value();
}

ByteVector ISO7816ISO7816Commands::generalAuthenticate_response(unsigned char algorithm,
                                                                bool globalReference,
                                                                unsigned char keyno,
                                                                const ByteVector &data)
{
    auto tlv_authdata =
        std::make_shared<TLV>(ISO7816_DATA_OBJECT_DYNAMIC_AUTHENTICATION_DATA);
    auto tlv_response = std::make_shared<TLV>(ISO7816_DATA_OBJECT_RESPONSE);
    tlv_response->value(data);
    tlv_authdata->value(tlv_response);

    auto result        = generalAuthenticate(algorithm, globalReference, keyno,
                                      tlv_authdata->compute(), 0x00);
    auto rtlv_authdata = TLV::parse_tlvs(result);
    EXCEPTION_ASSERT_WITH_LOG(rtlv_authdata.size() > 0, LibLogicalAccessException,
                              "Bad Dynamic Authentication Data TLV response format.");
    EXCEPTION_ASSERT_WITH_LOG(rtlv_authdata.at(0)->tag() ==
                                  ISO7816_DATA_OBJECT_DYNAMIC_AUTHENTICATION_DATA,
                              LibLogicalAccessException, "Wrong TLV tag response.");
    auto rtlv_authdata_childs = TLV::parse_tlvs(rtlv_authdata.at(0)->value());
    EXCEPTION_ASSERT_WITH_LOG(rtlv_authdata_childs.size() > 0, LibLogicalAccessException,
                              "Bad Challenge TLV response format.");
    EXCEPTION_ASSERT_WITH_LOG(rtlv_authdata_childs.at(0)->tag() ==
                                  ISO7816_DATA_OBJECT_RESPONSE,
                              LibLogicalAccessException, "Wrong TLV tag response.");
    return rtlv_authdata_childs.at(0)->value();
}

void ISO7816ISO7816Commands::removeApplication(const ByteVector &data,
                                               ISORemoveApplicationP1 p1)
{
    getISO7816ReaderCardAdapter()->sendAPDUCommand(
        ISO7816_CLA_ISO_COMPATIBLE, ISO7816_INS_REMOVE_APPLICATION, p1, 0x00, data);
}

ByteVector ISO7816ISO7816Commands::applicationManagementRequest(
    const ByteVector &data, ISOApplicationManagementRequestP1 p1, unsigned char p2)
{
    auto result = getISO7816ReaderCardAdapter()->sendAPDUCommand(
        ISO7816_CLA_ISO_COMPATIBLE, ISO7816_INS_APPLICATION_MANAGEMENT_REQUEST, p1, p2,
        data);

    return result.getData();
}
} // namespace logicalaccess