/**
 * \file legicprimelocation.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Legic Prime location.
 */

#ifndef LOGICALACCESS_LEGICPRIMELOCATION_HPP
#define LOGICALACCESS_LEGICPRIMELOCATION_HPP

#include <logicalaccess/cards/location.hpp>
#include <logicalaccess/plugins/cards/legicprime/lla_cards_legicprime_api.hpp>

namespace logicalaccess
{
/**
 * \brief A location on a Legic Prime card.
 */
class LLA_CARDS_LEGICPRIME_API LegicPrimeLocation : public Location
{
  public:
    LegicPrimeLocation();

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
    std::string getCardType() override;

    bool operator==(const Location &location) const override;

    /**
     * \brief The segment number, from 1.
     */
    unsigned int segment;

    /**
     * \brief The offset in the data of the segment. The stamp is at the offset 0.
     */
    unsigned int byte_;
};
}

#endif
