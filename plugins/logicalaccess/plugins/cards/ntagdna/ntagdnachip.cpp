/**
 * \file ntagdnachip.cpp
 * \brief Base of the NTAG DNA chips.
 */

#include <logicalaccess/plugins/cards/ntagdna/ntagdnachip.hpp>

#include <logicalaccess/plugins/cards/ntagdna/ntagdnanfctag4cardservice.hpp>

namespace logicalaccess
{
NTAGDNAChip::NTAGDNAChip(const std::string &ct, const std::string &name)
    // The name that the NFC Forum gives to the NDEF application
    : DESFireFixedAppChip(ct, name, {0xD2, 0x76, 0x00, 0x00, 0x85, 0x01, 0x01})
{
}

std::shared_ptr<CardService> NTAGDNAChip::getService(CardServiceType serviceType)
{
    if (serviceType == CST_NFC_TAG)
        return std::make_shared<NTAGDNANFCTag4CardService>(shared_from_this());
    return DESFireFixedAppChip::getService(serviceType);
}
}
