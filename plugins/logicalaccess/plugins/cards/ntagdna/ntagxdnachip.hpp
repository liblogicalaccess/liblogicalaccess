/**
 * \file ntagxdnachip.hpp
 * \brief NTAG X DNA chip.
 */

#ifndef LOGICALACCESS_NTAGXDNACHIP_HPP
#define LOGICALACCESS_NTAGXDNACHIP_HPP

#include <logicalaccess/plugins/cards/ntagdna/ntagdnachip.hpp>
#include <logicalaccess/plugins/cards/ntagdna/ntagxdnacommands.hpp>

namespace logicalaccess
{
#define CHIP_NTAGXDNA "NTAGXDNA"

/**
 * \brief Up to 16 kB of files, 5 AES keys, and private keys and certificates to authenticate with
 * SIGMA-I and to sign the URL of the NDEF message.
 *
 * Only the AES-128 secure messaging is supported, not the AES-256 one.
 */
class LLA_CARDS_DESFIRE_API NTAGXDNAChip : public NTAGDNAChip
{
  public:
    NTAGXDNAChip();

    std::shared_ptr<NTAGXDNACommands> getNTAGXDNACommands() const
    {
        return std::dynamic_pointer_cast<NTAGXDNACommands>(getCommands());
    }
};
}

#endif /* LOGICALACCESS_NTAGXDNACHIP_HPP */
