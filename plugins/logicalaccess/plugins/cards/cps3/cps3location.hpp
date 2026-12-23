/**
 * \file cps3location.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief CPS3 location.
 */

#ifndef LOGICALACCESS_CPS3LOCATION_HPP
#define LOGICALACCESS_CPS3LOCATION_HPP

#include <logicalaccess/cards/location.hpp>
#include <logicalaccess/plugins/cards/cps3/lla_cards_cps3_api.hpp>

namespace logicalaccess
{
/**
 * \brief The directories of the IAS-ECC part.
 */
enum CPS3Directory : unsigned short
{
    CPS3_DF_MASTER = 0x3F00, /**< The root */
    CPS3_DF_CPS    = 0x0001  /**< The CPS application */
};

/**
 * \brief Some files of the IAS-ECC part. The card tells which ones it opens when contactless.
 */
enum CPS3File : unsigned short
{
    CPS3_EF_DIR           = 0x2F00, /**< The applications, in the root */
    CPS3_EF_ATR           = 0x2F01, /**< The card capabilities, in the root */
    CPS3_EF_SERIAL_NUMBER = 0xD003, /**< The serial number, in the root */
    CPS3_EF_DATA          = 0xD107  /**< Free data, in the CPS application */
};

/**
 * \brief A CPS3 location: a transparent file of the IAS-ECC part.
 */
class LLA_CARDS_CPS3_API CPS3Location : public Location
{
  public:
    /**
     * \brief Constructor.
     */
    CPS3Location();

    /**
     * \brief Destructor.
     */
    virtual ~CPS3Location();

    /**
     * \brief Serialize the current object to XML.
     * \param parentNode The parent node.
     */
    void serialize(boost::property_tree::ptree &parentNode) override;

    /**
     * \brief UnSerialize a XML node to the current object.
     * \param node The XML node.
     */
    void unSerialize(boost::property_tree::ptree &node) override;

    /**
     * \brief Get the default Xml Node name for this object.
     * \return The Xml node name.
     */
    std::string getDefaultXmlNodeName() const override;

    /**
     * \brief Get the card type for this location.
     * \return The card type.
     */
    std::string getCardType() override
    {
        return "CPS3";
    }

    /**
     * \brief Equality operator
     * \param location Location to compare.
     * \return True if equals, false otherwise.
     */
    bool operator==(const Location &location) const override;

    /**
     * \brief The directory file identifier, see CPS3Directory.
     */
    unsigned short directory;

    /**
     * \brief The file identifier, see CPS3File. 0 when no file is specified.
     */
    unsigned short fileid;
};
}

#endif /* LOGICALACCESS_CPS3LOCATION_H */