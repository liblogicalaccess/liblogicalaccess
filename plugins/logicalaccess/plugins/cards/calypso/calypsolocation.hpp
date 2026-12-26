/**
 * \file calypsolocation.hpp
 * \brief Location in a Calypso card.
 */

#ifndef LOGICALACCESS_CALYPSOLOCATION_HPP
#define LOGICALACCESS_CALYPSOLOCATION_HPP

#include <logicalaccess/cards/location.hpp>
#include <logicalaccess/plugins/cards/calypso/lla_cards_calypso_api.hpp>
#include <logicalaccess/lla_fwd.hpp>

namespace logicalaccess
{
/**
 * \brief A record, or a position in a binary file, of a Calypso card.
 */
class LLA_CARDS_CALYPSO_API CalypsoLocation : public Location
{
  public:
    using XmlSerializable::serialize;
    using XmlSerializable::unSerialize;

    void serialize(boost::property_tree::ptree &parentNode) override;

    void unSerialize(boost::property_tree::ptree &node) override;

    std::string getDefaultXmlNodeName() const override
    {
        return "CalypsoLocation";
    }

    std::string getCardType() override
    {
        return "Calypso";
    }

    bool operator==(const Location &location) const override;

    /**
     * \brief The name of the application, or empty to use the selected one.
     */
    ByteVector aid;

    /**
     * \brief The short identifier (SFI) of the file.
     */
    unsigned char sfi = 0;

    /**
     * \brief The number of the record, from 1, or 0 if the file is binary.
     */
    unsigned char record = 1;

    /**
     * \brief The position in a binary file.
     */
    unsigned short offset = 0;
};
}

#endif /* LOGICALACCESS_CALYPSOLOCATION_HPP */
