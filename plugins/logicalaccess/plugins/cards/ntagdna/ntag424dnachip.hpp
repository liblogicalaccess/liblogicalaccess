/**
 * \file ntag424dnachip.hpp
 * \brief NTAG 424 DNA and NTAG 424 DNA TagTamper chip.
 */

#ifndef LOGICALACCESS_NTAG424DNACHIP_HPP
#define LOGICALACCESS_NTAG424DNACHIP_HPP

#include <logicalaccess/plugins/cards/ntagdna/ntag424dnacommands.hpp>
#include <logicalaccess/plugins/cards/ntagdna/ntagdnachip.hpp>

namespace logicalaccess
{
#define CHIP_NTAG424DNA "NTAG424DNA"
#define CHIP_NTAG424DNA_TT "NTAG424DNATT"

/**
 * \brief 5 AES keys, and 3 files: the capability container (32 bytes), the NDEF message (256
 * bytes) and protected data (128 bytes).
 *
 * Only the AES secure messaging is supported, not the LRP one.
 */
class LLA_CARDS_DESFIRE_API NTAG424DNAChip : public NTAGDNAChip
{
  public:
    /**
     * \param tagTamper Whether the tag detects that its seal is broken.
     */
    explicit NTAG424DNAChip(bool tagTamper = false);

    std::shared_ptr<NTAG424DNACommands> getNTAG424DNACommands() const
    {
        return std::dynamic_pointer_cast<NTAG424DNACommands>(getCommands());
    }
};
}

#endif /* LOGICALACCESS_NTAG424DNACHIP_HPP */
