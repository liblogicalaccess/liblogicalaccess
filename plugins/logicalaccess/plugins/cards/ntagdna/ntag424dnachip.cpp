/**
 * \file ntag424dnachip.cpp
 * \brief NTAG 424 DNA and NTAG 424 DNA TagTamper chip.
 */

#include <logicalaccess/plugins/cards/ntagdna/ntag424dnachip.hpp>

namespace logicalaccess
{
NTAG424DNAChip::NTAG424DNAChip(bool tagTamper)
    : NTAGDNAChip(tagTamper ? CHIP_NTAG424DNA_TT : CHIP_NTAG424DNA,
                  tagTamper ? "NTAG 424 DNA TagTamper" : "NTAG 424 DNA")
{
}
}
