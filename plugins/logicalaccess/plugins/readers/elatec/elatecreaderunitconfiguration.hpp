/**
 * \file elatecreaderunitconfiguration.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Elatec Reader unit configuration.
 */

#ifndef LOGICALACCESS_ELATECREADERUNITCONFIGURATION_HPP
#define LOGICALACCESS_ELATECREADERUNITCONFIGURATION_HPP

#include <cstdint>
#include <string>

#include <logicalaccess/readerproviders/readerunitconfiguration.hpp>
#include <logicalaccess/plugins/readers/elatec/lla_readers_elatec_api.hpp>

namespace logicalaccess
{
/**
 * \brief The protocol of the reader. It depends on its model and on its firmware.
 */
enum ElatecProtocol
{
    EP_TWN4_SIMPLE = 0,   /**< TWN4, Simple Protocol firmware ("PRS"). The default one. */
    EP_TWN4_STANDARD = 1, /**< TWN4, standard firmware ("STD"): it only sends the
                             identifiers of the cards. */
    EP_TWN3 = 2           /**< TWN3 in transparent mode. */
};

/**
 * \brief How a TWN4 with the standard firmware writes the identifiers.
 */
enum ElatecIdentifierFormat
{
    EIF_HEXADECIMAL = 0,
    EIF_DECIMAL     = 1,
    EIF_BINARY      = 2 /**< Text made of 0 and 1. */
};

/**
 * \brief The Elatec reader unit configuration base class.
 */
class LLA_READERS_ELATEC_API ElatecReaderUnitConfiguration
    : public ReaderUnitConfiguration
{
  public:
    /**
     * \brief Constructor.
     */
    ElatecReaderUnitConfiguration();

    /**
     * \brief Destructor.
     */
    virtual ~ElatecReaderUnitConfiguration();

    /**
     * \brief Reset the configuration to default values
     */
    void resetConfiguration() override;

    /**
     * \brief Serialize the current object to XML.
     * \param parentNode The parent node.
     */
    void serialize(boost::property_tree::ptree &parentNode) override;

    /**
     * \brief UnSerialize a XML node to the current object. The settings that the node
     * doesn't have are kept.
     * \param node The XML node.
     */
    void unSerialize(boost::property_tree::ptree &node) override;

    /**
     * \brief Get the default Xml Node name for this object.
     * \return The Xml node name.
     */
    std::string getDefaultXmlNodeName() const override;

    /**
     * \brief Get the protocol of the reader.
     */
    ElatecProtocol getProtocol() const
    {
        return d_protocol;
    }

    /**
     * \brief Set the protocol of the reader.
     */
    void setProtocol(ElatecProtocol protocol)
    {
        d_protocol = protocol;
    }

    /**
     * \brief Get the name of a protocol, as in the XML: TWN4Simple, TWN4Standard or TWN3.
     */
    static std::string getProtocolName(ElatecProtocol protocol);

    /**
     * \brief Get a protocol from its name. An exception is thrown if it is unknown.
     */
    static ElatecProtocol getProtocolFromName(const std::string &name);

    /**
     * \brief Simple Protocol: true if the reader uses the binary format, not the ASCII one.
     */
    bool getBinaryFrames() const
    {
        return d_binaryFrames;
    }

    void setBinaryFrames(bool binary)
    {
        d_binaryFrames = binary;
    }

    /**
     * \brief Simple Protocol: true if the messages have a CRC.
     */
    bool getUseCRC() const
    {
        return d_useCRC;
    }

    void setUseCRC(bool useCRC)
    {
        d_useCRC = useCRC;
    }

    /**
     * \brief Simple Protocol: choose the card technologies to look for.
     * \param lowFrequency The LF technologies: bit n is for the tag type 0x40 + n.
     * \param highFrequency The HF technologies: bit n is for the tag type 0x80 + n.
     *
     * With 0 for both, the reader keeps its own setting. This is the default.
     */
    void setTagTypes(uint32_t lowFrequency, uint32_t highFrequency)
    {
        d_lowFrequencyTagTypes  = lowFrequency;
        d_highFrequencyTagTypes = highFrequency;
    }

    uint32_t getLowFrequencyTagTypes() const
    {
        return d_lowFrequencyTagTypes;
    }

    uint32_t getHighFrequencyTagTypes() const
    {
        return d_highFrequencyTagTypes;
    }

    /**
     * \brief Standard firmware: how the identifiers are written.
     */
    ElatecIdentifierFormat getIdentifierFormat() const
    {
        return d_identifierFormat;
    }

    void setIdentifierFormat(ElatecIdentifierFormat format)
    {
        d_identifierFormat = format;
    }

    /**
     * \brief Standard firmware: the text sent before each identifier.
     */
    const std::string &getPrefix() const
    {
        return d_prefix;
    }

    void setPrefix(const std::string &prefix)
    {
        d_prefix = prefix;
    }

    /**
     * \brief Standard firmware: the text sent after each identifier, a carriage return by
     * default.
     */
    const std::string &getSuffix() const
    {
        return d_suffix;
    }

    /**
     * \brief Set the text sent after each identifier. It can't be empty: it is needed to
     * know where an identifier ends.
     */
    void setSuffix(const std::string &suffix);

    /**
     * \brief Standard firmware: the card is considered as removed when its identifier was
     * not received again during this time, in milliseconds.
     */
    unsigned int getRemovalTimeout() const
    {
        return d_removalTimeout;
    }

    void setRemovalTimeout(unsigned int timeout)
    {
        d_removalTimeout = timeout;
    }

  private:
    ElatecProtocol d_protocol;
    bool d_binaryFrames;
    bool d_useCRC;
    uint32_t d_lowFrequencyTagTypes;
    uint32_t d_highFrequencyTagTypes;
    ElatecIdentifierFormat d_identifierFormat;
    std::string d_prefix;
    std::string d_suffix;
    unsigned int d_removalTimeout;
};
}

#endif
