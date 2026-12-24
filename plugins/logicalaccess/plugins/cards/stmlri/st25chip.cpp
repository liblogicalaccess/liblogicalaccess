/**
 * \file st25chip.cpp
 * \brief STMicroelectronics ST25TV and ST25DV chips.
 */

#include <logicalaccess/plugins/cards/stmlri/st25chip.hpp>

#include <algorithm>

#include <logicalaccess/cards/locationnode.hpp>

namespace logicalaccess
{
ST25Chip::ST25Chip()
    : ISO15693Chip(CHIP_ST25)
{
}

std::shared_ptr<LocationNode> ST25Chip::getRootLocationNode()
{
    std::shared_ptr<LocationNode> rootNode = ISO15693Chip::getRootLocationNode();
    rootNode->setName("ST25");
    return rootNode;
}

bool ST25Chip::isST25(ByteVector uid)
{
    if (uid.size() != 8)
        return false;
    if (uid.front() != 0xE0)
        std::reverse(uid.begin(), uid.end());
    if (uid[0] != 0xE0 || uid[1] != 0x02)
        return false;

    // Product codes of the data sheets. The older chips (LRI, M24LR) don't document theirs.
    const unsigned char codes[] = {
        0x08,                   // ST25TV512C, ST25TV02KC
        0x23,                   // ST25TV512, ST25TV02K
        0x24, 0x25, 0x26, 0x27, // ST25DV04K, 16K and 64K
        0x38, 0x39,             // ST25DV02K-W1 and W2
        0x49,                   // ST25TV16KC and 64KC
        0x50, 0x51, 0x52, 0x53  // ST25DV04KC, 16KC and 64KC
    };
    return std::find(std::begin(codes), std::end(codes), uid[2]) != std::end(codes);
}
}
