/**
 * \file calypsoaccessinfo.hpp
 * \brief Calypso access informations.
 */

#ifndef LOGICALACCESS_CALYPSOACCESSINFO_HPP
#define LOGICALACCESS_CALYPSOACCESSINFO_HPP

#include <logicalaccess/cards/accessinfo.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsocommands.hpp>

namespace logicalaccess
{
/**
 * \brief How to use a file of a Calypso card: freely, or in a secure session.
 */
class LLA_CARDS_CALYPSO_API CalypsoAccessInfo : public AccessInfo
{
  public:
    using XmlSerializable::serialize;
    using XmlSerializable::unSerialize;

    /**
     * \brief Do nothing: the keys are only in the SAM.
     */
    void generateInfos() override
    {
    }

    std::string getCardType() const override
    {
        return "Calypso";
    }

    void serialize(boost::property_tree::ptree &parentNode) override;

    void unSerialize(boost::property_tree::ptree &node) override;

    std::string getDefaultXmlNodeName() const override
    {
        return "CalypsoAccessInfo";
    }

    bool operator==(const AccessInfo &ai) const override;

    /**
     * \brief The SAM of the secure session, or empty (default) to use no session.
     */
    std::shared_ptr<CalypsoSAMKeyStorage> keyStorage;

    /**
     * \brief The key of the secure session.
     */
    CalypsoKeyLevel level = CalypsoKeyLevel::DEBIT;
};
}

#endif /* LOGICALACCESS_CALYPSOACCESSINFO_HPP */
