/**
 * \file iso7816readerunitconfiguration.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief PC/SC Reader unit configuration.
 */

#ifndef LOGICALACCESS_ISO7816READERUNITCONFIGURATION_HPP
#define LOGICALACCESS_ISO7816READERUNITCONFIGURATION_HPP

#include <logicalaccess/readerproviders/readerunitconfiguration.hpp>
#include <logicalaccess/plugins/readers/iso7816/lla_readers_iso7816_api.hpp>

namespace logicalaccess
{
#define READER_ISO7816 "iso7816"

/**
 * \brief The PC/SC reader unit configuration base class.
 */
class LLA_READERS_ISO7816_API ISO7816ReaderUnitConfiguration
    : public ReaderUnitConfiguration
{
  public:
    /**
     * \brief Constructor.
     */
    ISO7816ReaderUnitConfiguration();

    /**
     * \brief Constructor.
     * \param rpt Reader provider type.
     */
    explicit ISO7816ReaderUnitConfiguration(std::string rpt);

    /**
     * \brief Destructor.
     */
    virtual ~ISO7816ReaderUnitConfiguration();

    /**
     * \brief Reset the configuration to the default one.
     */
    void resetConfiguration() override;

    /**
     * \brief Serialize the current object to XML.
     * \param parentNode The parent node.
     */
    void serialize(boost::property_tree::ptree &parentNode) override;

    /**
     * \brief UnSerialize a XML node to the current object.
     *
     * Old versions saved the settings of the SAM here: if there are some, they replace the
     * SAMKeyStorageContext that has an empty name.
     * \param node The XML node.
     */
    void unSerialize(boost::property_tree::ptree &node) override;

    /**
     * \brief Get the default Xml Node name for this object.
     * \return The Xml node name.
     */
    std::string getDefaultXmlNodeName() const override;

	bool getSkipCSN() const
	{
		return d_skipCSN;
	}
	
	void setSkipCSN(bool skipCSN)
	{
		d_skipCSN = skipCSN;
	}

  protected:
	/**
	 * \brief Skip to get CSN
	 */
	bool d_skipCSN;
};
}

#endif