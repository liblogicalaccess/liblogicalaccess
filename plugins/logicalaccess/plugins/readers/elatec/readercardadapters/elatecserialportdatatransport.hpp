/**
 * \file elatecserialportdatatransport.hpp
 * \author Adrien J. <adrien.jund@islog.com>
 * \brief Elatec DataTransport.
 */

#ifndef ELATECSERIALPORTDATATRANSPORT_HPP
#define ELATECSERIALPORTDATATRANSPORT_HPP

#include <logicalaccess/readerproviders/serialportdatatransport.hpp>
#include <logicalaccess/plugins/readers/elatec/readercardadapters/elatecbufferparser.hpp>

#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <boost/property_tree/ptree.hpp>

namespace logicalaccess
{
class LLA_READERS_ELATEC_API ElatecSerialPortDataTransport
    : public SerialPortDataTransport
{
  public:
    explicit ElatecSerialPortDataTransport(const std::string &portname = "")
        : SerialPortDataTransport(portname)
        , d_createParser([]() { return new ElatecBufferParser(); })
        , d_dropOldAnswers(false)
    {
    }

    /**
     * \brief Set how the messages of the reader are extracted. By default, the ones of a
     * TWN3.
     * \param createParser Creates a parser. The serial port owns it.
     * \param dropOldAnswers Before a command, drop what was received, such as the answer to
     * a previous command that came too late.
     */
    void setParser(std::function<CircularBufferParser *()> createParser,
                   bool dropOldAnswers)
    {
        d_createParser   = createParser;
        d_dropOldAnswers = dropOldAnswers;
        d_configuredPort.reset();
    }

    bool connect() override
    {
        installParser();
        const bool ret = SerialPortDataTransport::connect();
        installParser(); // The auto-detection may have changed the port.
        return ret;
    }

    void setSerialPort(std::shared_ptr<SerialPortXml> port) override
    {
        d_port = port;
        installParser();
    }

    /**
 * \brief Get the transport type of this instance.
 * \return The transport type.
 */
    std::string getTransportType() const override
    {
        return "ElatecSerialPort";
    }

    /**
     * \brief Serialize the current object to XML.
     * \param parentNode The parent node.
     */
    void serialize(boost::property_tree::ptree &parentNode) override
    {
        boost::property_tree::ptree node;
        SerialPortDataTransport::serialize(node);
        parentNode.add_child(getDefaultXmlNodeName(), node);
    }

    /**
     * \brief UnSerialize a XML node to the current object.
     * \param node The XML node.
     */
    void unSerialize(boost::property_tree::ptree &node) override
    {
        SerialPortDataTransport::unSerialize(
            node.get_child(SerialPortDataTransport::getDefaultXmlNodeName()));
        installParser();
    }

    /**
     * \brief Get the default Xml Node name for this object.
     * \return The Xml node name.
     */
    std::string getDefaultXmlNodeName() const override
    {
        return "ElatecDataTransport";
    }

  protected:
    void send(const ByteVector &data) override
    {
        installParser(); // The auto-detection tries every port.
        if (d_dropOldAnswers)
        {
            const auto port = d_port->getSerialPort();
            port->lockedExecute([&port]() {
                port->getCircularReadBuffer().clear();
                port->dataConsumed();
            });
        }
        SerialPortDataTransport::send(data);
    }

  private:
    void installParser()
    {
        const auto port = d_port ? d_port->getSerialPort() : nullptr;
        if (!port || d_configuredPort.lock() == port)
            return;

        port->lockedExecute([this, &port]() {
            // The longest answers of a TWN4 don't fit in the default size.
            port->getCircularReadBuffer().set_capacity(4096);
            port->setCircularBufferParser(d_createParser());
        });
        d_configuredPort = port;
    }

    std::function<CircularBufferParser *()> d_createParser;
    bool d_dropOldAnswers;
    std::weak_ptr<SerialPort> d_configuredPort;
};
}

#endif /* ELATECSERIALPORTDATATRANSPORT_HPP */