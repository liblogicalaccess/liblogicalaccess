/**
 * \file calypsosamchip.cpp
 * \brief Calypso SAM.
 */

#include <logicalaccess/plugins/cards/calypso/calypsosamchip.hpp>

#include <logicalaccess/cards/locationnode.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsoatr.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
CalypsoSAMChip::CalypsoSAMChip()
    : SAMChip(CHIP_CALYPSOSAM)
{
}

std::shared_ptr<LocationNode> CalypsoSAMChip::getRootLocationNode()
{
    auto rootNode = std::make_shared<LocationNode>();
    rootNode->setName(CHIP_CALYPSOSAM);
    return rootNode;
}

bool CalypsoSAMChip::isCalypsoSAMATR(const ByteVector &atr)
{
    return calypso::isSAM(calypso::parseATR(atr));
}

void CalypsoSAMChip::setATR(const ByteVector &atr)
{
    const auto data = calypso::parseATR(atr);
    EXCEPTION_ASSERT_WITH_LOG(calypso::isSAM(data), LibLogicalAccessException,
                              "This isn't the ATR of a Calypso SAM.");

    constexpr unsigned char HSM_ISSUER = 0x08;
    const unsigned char subtype        = data[2];
    if (subtype == 0xC1)
        product_ = data[3] == HSM_ISSUER ? CalypsoSAMProduct::HSM_C1 : CalypsoSAMProduct::SAM_C1;
    else if (subtype >= 0xD0 && subtype <= 0xD7)
        product_ = CalypsoSAMProduct::SAM_S1DX;
    else if (subtype == 0xE1)
        product_ = CalypsoSAMProduct::SAM_S1E1;
    else
        product_ = CalypsoSAMProduct::UNKNOWN;
    setChipIdentifier(ByteVector(data.begin() + calypso::ATR_SERIAL, data.end()));
}

unsigned char CalypsoSAMChip::getClassByte() const
{
    return product_ == CalypsoSAMProduct::SAM_S1DX ? 0x94 : 0x80;
}

size_t CalypsoSAMChip::getMaxDigestDataLength() const
{
    switch (product_)
    {
    case CalypsoSAMProduct::SAM_C1:
    case CalypsoSAMProduct::HSM_C1: return 255;
    case CalypsoSAMProduct::SAM_S1E1: return 240;
    default: return 70;
    }
}

bool CalypsoSAMChip::hasExtendedMode() const
{
    return product_ == CalypsoSAMProduct::SAM_C1 || product_ == CalypsoSAMProduct::HSM_C1;
}
}
