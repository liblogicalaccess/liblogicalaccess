/**
 * \file mifareminichip.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Mifare Mini chip.
 */

#ifndef LOGICALACCESS_MIFAREMINICHIP_HPP
#define LOGICALACCESS_MIFAREMINICHIP_HPP

#include <logicalaccess/plugins/cards/mifare/mifarechip.hpp>

namespace logicalaccess
{
#define CHIP_MIFAREMINI "MifareMini"

/**
 * \brief The Mifare Mini chip class: 5 sectors of 4 blocks.
 */
class LLA_CARDS_MIFARE_API MifareMiniChip : public MifareChip
{
  public:
    /**
     * \brief Constructor.
     */
    MifareMiniChip();

    /**
     * \brief Destructor.
     */
    virtual ~MifareMiniChip();
};
}

#endif /* LOGICALACCESS_MIFAREMINICHIP_HPP */
