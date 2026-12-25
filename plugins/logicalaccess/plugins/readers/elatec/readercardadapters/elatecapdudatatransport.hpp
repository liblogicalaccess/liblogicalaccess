/**
 * \file elatecapdudatatransport.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief APDU exchange with a card, through an Elatec TWN4.
 */

#ifndef LOGICALACCESS_ELATECAPDUDATATRANSPORT_HPP
#define LOGICALACCESS_ELATECAPDUDATATRANSPORT_HPP

#include <memory>

#include <logicalaccess/plugins/readers/elatec/readercardadapters/elatecsimpleprotocolreadercardadapter.hpp>
#include <logicalaccess/readerproviders/datatransport.hpp>

namespace logicalaccess
{
/**
 * \brief Sends the APDUs to an ISO 14443-4 card with the Simple Protocol of the TWN4, for
 * the commands that work with any reader. An APDU and its answer have 255 bytes at most.
 */
class LLA_READERS_ELATEC_API ElatecAPDUDataTransport : public DataTransport
{
  public:
    explicit ElatecAPDUDataTransport(
        std::shared_ptr<ElatecSimpleProtocolReaderCardAdapter> reader);

    std::string getTransportType() const override
    {
        return "ElatecAPDU";
    }

    bool connect() override;
    void disconnect() override;
    bool isConnected() override;
    std::string getName() const override;

    /**
     * \brief Nothing is serialized: the reader unit creates this object.
     */
    void serialize(boost::property_tree::ptree &parentNode) override;
    void unSerialize(boost::property_tree::ptree &node) override;
    std::string getDefaultXmlNodeName() const override;

  protected:
    void send(const ByteVector &data) override;
    ByteVector receive(long int timeout) override;

  private:
    std::shared_ptr<ElatecSimpleProtocolReaderCardAdapter> d_reader;
    ByteVector d_apdu;
};
}

#endif
