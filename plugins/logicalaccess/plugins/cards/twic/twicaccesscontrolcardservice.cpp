/**
 * \file twicaccesscontrolcardservice.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Twic Access Control Card service.
 */

#include <logicalaccess/plugins/cards/twic/twicaccesscontrolcardservice.hpp>
#include <logicalaccess/plugins/cards/twic/twicchip.hpp>
#include <logicalaccess/plugins/cards/twic/twiclocation.hpp>
#include <logicalaccess/plugins/cards/iso7816/pivdataobject.hpp>
#include <logicalaccess/plugins/cards/iso7816/pivverifier.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/cards/readercardadapter.hpp>
#include <logicalaccess/services/accesscontrol/formats/bithelper.hpp>
#include <logicalaccess/services/accesscontrol/formats/fascn200bitformat.hpp>
#include <logicalaccess/services/storage/storagecardservice.hpp>

#include <functional>

#if defined(__unix__)
#include <cstring>
#endif

namespace logicalaccess
{
namespace
{
/// Read the card authentication certificate, and leave the application of its key selected.
PIVDataObject readCardCertificate(TwicCommands &commands)
{
    const uint32_t id  = PIV_OBJECT_CARD_AUTHENTICATION_CERTIFICATE;
    const auto isKnown = [&]() { return commands.getDataModel() != TWIC_DATA_MODEL_UNKNOWN; };

    // Without the most significant bit, which is for test cards.
    if ((commands.getDataModel() & 0x7FFF) != TWIC_DATA_MODEL_LEGACY)
    {
        try
        {
            const PIVDataObject object(id, commands.getDataObject(id));
            if (isKnown() || !object.empty())
            {
                return object;
            }
        }
        catch (const CardException &)
        {
            if (isKnown())
            {
                throw;
            }
        }
    }
    commands.selectPIVApplication();
    return PIVDataObject(id, commands.getDataObject(id));
}
}

TwicAccessControlCardService::TwicAccessControlCardService(std::shared_ptr<Chip> chip)
    : AccessControlCardService(chip)
{
}

TwicAccessControlCardService::~TwicAccessControlCardService()
{
}

std::shared_ptr<Format>
TwicAccessControlCardService::readFormat(std::shared_ptr<Format> format,
                                         std::shared_ptr<Location> location,
                                         std::shared_ptr<AccessInfo> /*aiToUse*/)
{
    bool ret = false;

    std::shared_ptr<Format> formatret;
    if (format)
    {
        formatret = Format::getByFormatType(format->getType());
        formatret->unSerialize(format->serialize(), "");
    }
    else
    {
        formatret.reset(new FASCN200BitFormat());
    }

    std::shared_ptr<TwicLocation> pLocation;
    if (location)
    {
        pLocation = std::dynamic_pointer_cast<TwicLocation>(location);
    }
    else
    {
        if (std::dynamic_pointer_cast<FASCN200BitFormat>(formatret))
        {
            pLocation.reset(new TwicLocation());
            // The unsigned one (0x5FC104) is deprecated.
            pLocation->dataObject = PIV_OBJECT_CHUID;
            pLocation->tag        = PIV_TAG_FASCN;
        }
    }

    if (pLocation)
    {
        size_t length = (formatret->getDataLength() + 7) / 8;

        std::shared_ptr<StorageCardService> storage =
            std::dynamic_pointer_cast<StorageCardService>(
                getTwicChip()->getService(CST_STORAGE));
        if (storage)
        {
            ByteVector formatBuf = storage->readData(
                pLocation, std::shared_ptr<AccessInfo>(), length, CB_DEFAULT);
            formatret->setLinearData(formatBuf);

            ret = true;
        }
    }

    if (!ret)
    {
        formatret.reset();
    }

    return formatret;
}

bool TwicAccessControlCardService::writeFormat(std::shared_ptr<Format> /*format*/,
                                               std::shared_ptr<Location> /*location*/,
                                               std::shared_ptr<AccessInfo> /*aiToUse*/,
                                               std::shared_ptr<AccessInfo> /*aiToWrite*/)
{
    return false;
}

TwicVerificationResult
TwicAccessControlCardService::verifyCard(const std::vector<ByteVector> &trustedCertificates,
                                         std::chrono::system_clock::time_point now)
{
    const PIVVerifier verifier(trustedCertificates, now);
    const auto commands = getTwicChip()->getTwicCommands();
    TwicVerificationResult result;

    // Each check is reported, even if another one fails.
    const auto attempt = [&](const std::function<void()> &step) {
        try
        {
            step();
        }
        catch (const std::exception &e)
        {
            result.errors.push_back(e.what());
        }
    };

    std::unique_ptr<PIVDataObject> chuid;
    attempt([&]() {
        commands->selectTWICApplication();
        chuid.reset(new PIVDataObject(PIV_OBJECT_CHUID,
                                      commands->getDataObject(PIV_OBJECT_CHUID)));
        result.fascn = chuid->getFASCN();
    });
    if (!result.fascn)
    {
        return result;
    }

    attempt([&]() {
        verifier.verifyCHUID(*chuid);
        result.dataGenuine = true;
    });
    attempt([&]() {
        result.expired = verifier.isExpired(*chuid);
        EXCEPTION_ASSERT_WITH_LOG(!result.expired, LibLogicalAccessException,
                                  "The card has expired.");
    });
    attempt([&]() {
        const auto challenge = verifier.createChallenge(readCardCertificate(*commands), *chuid);
        result.cardGenuine   = challenge->verify(
            commands->signChallenge(challenge->getAlgorithm(), challenge->getData()));
        EXCEPTION_ASSERT_WITH_LOG(result.cardGenuine, LibLogicalAccessException,
                                  "The card does not have the key of its certificate.");
    });
    return result;
}

FormatList TwicAccessControlCardService::getSupportedFormatList()
{
    FormatList formats;

    formats.push_back(std::make_shared<FASCN200BitFormat>());

    return formats;
}
}