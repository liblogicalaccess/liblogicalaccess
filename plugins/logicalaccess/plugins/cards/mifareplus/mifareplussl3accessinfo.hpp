/**
 * \file mifareplussl3accessinfo.hpp
 * \brief Access information for a MifarePlus sector in security level 3.
 */

#ifndef LOGICALACCESS_MIFAREPLUSSL3ACCESSINFO_HPP
#define LOGICALACCESS_MIFAREPLUSSL3ACCESSINFO_HPP

#include <logicalaccess/cards/accessinfo.hpp>
#include <logicalaccess/cards/aes128key.hpp>
#include <logicalaccess/plugins/cards/mifare/mifareaccessinfo.hpp>
#include <logicalaccess/plugins/cards/mifareplus/lla_cards_mifareplus_api.hpp>

namespace logicalaccess
{
/**
 * The AES keys and access conditions of a sector.
 *
 * The access conditions have the same meaning and layout as on a Mifare Classic, the keys
 * are AES keys which are not stored in the sector trailer.
 */
class LLA_CARDS_MIFAREPLUS_API MifarePlusSL3AccessInfo : public AccessInfo
{
  public:
    /**
     * Key A is FF..FF, key B is empty and the access bits are the transport ones.
     */
    MifarePlusSL3AccessInfo();

    void generateInfos() override;

    std::string getCardType() const override;

    void serialize(boost::property_tree::ptree &parentNode) override;

    void unSerialize(boost::property_tree::ptree &node) override;

    std::string getDefaultXmlNodeName() const override;

    bool operator==(const AccessInfo &ai) const override;

    std::shared_ptr<AES128Key> keyA;

    std::shared_ptr<AES128Key> keyB;

    /**
     * The access conditions of the sector.
     */
    MifareAccessInfo::SectorAccessBits sab;

    /**
     * The general purpose byte of the sector trailer.
     */
    unsigned char gpb;
};
}

#endif /* LOGICALACCESS_MIFAREPLUSSL3ACCESSINFO_HPP */
