/**
 * \file mifarechip.cpp
 * \author Xavier SCHMERBER <xavier.schmerber@gmail.com>
 * \brief Mifare chip.
 */

#include <logicalaccess/plugins/cards/mifareplus/mifarepluschip.hpp>

#include <iostream>
#include <iomanip>
#include <sstream>

#include <logicalaccess/services/accesscontrol/accesscontrolcardservice.hpp>
#include <logicalaccess/services/accesscontrol/formats/bithelper.hpp>
#include <logicalaccess/cards/locationnode.hpp>
#include <logicalaccess/plugins/cards/mifare/mifarestoragecardservice.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
uint16_t MifarePlusChip::key_number_from_sector(int sector, MifareKeyType type)
{
    EXCEPTION_ASSERT_WITH_LOG(sector >= 0 && sector < 40, std::invalid_argument,
                              "The sector does not exist.");
    int offset = sector * 2;
    if (type == KT_KEY_B)
        offset++;

    uint16_t pos = 0;
    pos |= 0x40 << 8;
    pos |= offset & 0xFF;

    LOG(DEBUGS) << "Pos = " << std::hex << pos;
    return pos;
}


std::string MifarePlusChip::getGenericCardType() const
{
    return "MifarePlus";
}
}