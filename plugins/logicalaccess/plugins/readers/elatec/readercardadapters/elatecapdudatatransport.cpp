/**
 * \file elatecapdudatatransport.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief APDU exchange with a card, through an Elatec TWN4.
 */

#include <logicalaccess/plugins/readers/elatec/readercardadapters/elatecapdudatatransport.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
ElatecAPDUDataTransport::ElatecAPDUDataTransport(
    std::shared_ptr<ElatecSimpleProtocolReaderCardAdapter> reader)
    : d_reader(reader)
{
}

bool ElatecAPDUDataTransport::connect()
{
    // The serial port opens by itself on the first command.
    return true;
}

void ElatecAPDUDataTransport::disconnect()
{
}

bool ElatecAPDUDataTransport::isConnected()
{
    const auto transport = d_reader->getDataTransport();
    return transport && transport->isConnected();
}

std::string ElatecAPDUDataTransport::getName() const
{
    const auto transport = d_reader->getDataTransport();
    return transport ? transport->getName() : std::string();
}

void ElatecAPDUDataTransport::serialize(boost::property_tree::ptree & /*parentNode*/)
{
}

void ElatecAPDUDataTransport::unSerialize(boost::property_tree::ptree & /*node*/)
{
}

std::string ElatecAPDUDataTransport::getDefaultXmlNodeName() const
{
    return "ElatecAPDUDataTransport";
}

void ElatecAPDUDataTransport::send(const ByteVector &data)
{
    EXCEPTION_ASSERT_WITH_LOG(data.size() <= 0xFF, std::invalid_argument,
                              "The TWN4 can't send an APDU of more than 255 bytes.");
    // Sent by receive(), which has the timeout.
    d_apdu = data;
}

ByteVector ElatecAPDUDataTransport::receive(long int timeout)
{
    if (d_apdu.empty())
        return ByteVector();

    ByteVector parameters = {static_cast<unsigned char>(d_apdu.size())};
    parameters.insert(parameters.end(), d_apdu.begin(), d_apdu.end());
    parameters.push_back(0xFF); // Maximum length of the answer
    d_apdu.clear();

    ByteVector data;
    if (!d_reader->tryExecute(ESC_ISO14443_4_TDX, parameters, data, timeout))
    {
        THROW_EXCEPTION_WITH_LOG(
            CardException, "The card didn't answer, or its answer is too long.",
            CardException::UNKNOWN_ERROR);
    }
    return ElatecSimpleProtocolReaderCardAdapter::readArray(data);
}
}
