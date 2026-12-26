/**
 * \file pcscreaderunit.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief PC/SC reader unit.
 */

#include <iomanip>
#include <boost/filesystem.hpp>
#include <sstream>
#include <thread>

#include <logicalaccess/plugins/readers/iso7816/iso7816readerprovider.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsosamchip.hpp>
#include <logicalaccess/plugins/readers/iso7816/iso7816readerunit.hpp>
#include <logicalaccess/cards/chip.hpp>
#include <logicalaccess/dynlibrary/librarymanager.hpp>
#include <logicalaccess/dynlibrary/idynlibrary.hpp>

#include <logicalaccess/plugins/cards/samav/samav2chip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirechip.hpp>
#include <logicalaccess/plugins/readers/iso7816/iso7816resultchecker.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireiso7816resultchecker.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/samiso7816resultchecker.hpp>
#include <boost/filesystem.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
namespace
{
std::shared_ptr<SAMKeyStorageContext> findUnnamedSAMContext(const ReaderUnit &reader)
{
    const auto configuration = reader.getConfiguration();
    return std::dynamic_pointer_cast<SAMKeyStorageContext>(
        configuration ? configuration->getKeyStorageContexts()->getKeyStorageContext(KST_SAM, "")
                      : nullptr);
}

std::shared_ptr<SAMKeyStorageContext> getOrAddUnnamedSAMContext(const ReaderUnit &reader)
{
    auto context = findUnnamedSAMContext(reader);
    if (!context)
    {
        const auto configuration = reader.getConfiguration();
        EXCEPTION_ASSERT_WITH_LOG(configuration, LibLogicalAccessException,
                                  "A SAM requires a reader unit configuration.");
        context = std::make_shared<SAMKeyStorageContext>();
        context->setSAMType("SAM_NONE");
        configuration->getKeyStorageContexts()->add(context);
    }
    return context;
}
}

ISO7816ReaderUnit::ISO7816ReaderUnit(std::string rpt)
    : ReaderUnit(rpt)
{
}

ISO7816ReaderUnit::~ISO7816ReaderUnit() {}

std::shared_ptr<Chip> ISO7816ReaderUnit::getSingleChip()
{
    std::shared_ptr<Chip> ret;
    return ret;
}

std::shared_ptr<ISO7816ReaderProvider> ISO7816ReaderUnit::getISO7816ReaderProvider() const
{
    return std::dynamic_pointer_cast<ISO7816ReaderProvider>(getReaderProvider());
}

std::vector<std::shared_ptr<Chip>> ISO7816ReaderUnit::getChipList()
{
    std::vector<std::shared_ptr<Chip>> ret;
    return ret;
}

std::shared_ptr<ResultChecker> ISO7816ReaderUnit::createDefaultResultChecker() const
{
    return std::make_shared<ISO7816ResultChecker>();
}

bool ISO7816ReaderUnit::reconnect(int /*action*/)
{
    try
    {
        auto chip = getSingleChip();
        // A Calypso SAM has nothing to unlock.
        if (chip && chip->getGenericCardType() == CHIP_SAM &&
            chip->getCardType() != CHIP_CALYPSOSAM)
        {
            LOG(DEBUGS) << "Running specific behavior on reconnect with a connected SAM...";
            std::this_thread::sleep_for(std::chrono::milliseconds(200));

            unlockSAM(chip);
        }
    }
    catch (std::exception &ex)
    {
        LOG(ERRORS) << "ISO7816ReaderUnit reconnect: " << ex.what();
        return false;
    }

    return true;
}

void ISO7816ReaderUnit::unlockSAM(std::shared_ptr<Chip> samchip)
{
    auto context = d_own_sam_context.lock();
    if (!context)
        context = findUnnamedSAMContext(*this);
    EXCEPTION_ASSERT_WITH_LOG(context, LibLogicalAccessException, "No settings to unlock the SAM.");
    context->unlock(samchip);
}

void ISO7816ReaderUnit::setOwnSAMContext(std::shared_ptr<SAMKeyStorageContext> context)
{
    d_own_sam_context = context;
}

std::vector<std::shared_ptr<SAMKeyStorageContext>> ISO7816ReaderUnit::getSAMContexts() const
{
    std::vector<std::shared_ptr<SAMKeyStorageContext>> sams;
    const auto configuration = getConfiguration();
    if (!configuration)
        return sams;
    for (const auto &context : configuration->getKeyStorageContexts()->getContexts())
    {
        const auto sam = std::dynamic_pointer_cast<SAMKeyStorageContext>(context);
        if (sam)
            sams.push_back(sam);
    }
    return sams;
}

void ISO7816ReaderUnit::openKeyStorageContexts()
{
    if (const auto configuration = getConfiguration())
    {
        for (const auto &context : configuration->getKeyStorageContexts()->getContexts())
        {
            const auto sam = std::dynamic_pointer_cast<SAMReaderKeyStorageContext>(context);
            if (sam && !sam->getReaderProvider())
                sam->setReaderProvider(getISO7816ReaderProvider());
        }
    }
    ReaderUnit::openKeyStorageContexts();
}

bool ISO7816ReaderUnit::connectToReader()
{
    openKeyStorageContexts();
    return true;
}

void ISO7816ReaderUnit::disconnectFromReader()
{
    closeKeyStorageContexts();
}

void ISO7816ReaderUnit::reloadReaderConfiguration()
{
    LOG(LogLevel::INFOS) << "Starting reader configuration reloading...";
    // Run only the disconnection/connection of the key storage contexts, such as the SAM
    ISO7816ReaderUnit::disconnectFromReader();
    ISO7816ReaderUnit::connectToReader();
    LOG(LogLevel::INFOS) << "Reader configuration completed.";
}

std::shared_ptr<SAMChip> ISO7816ReaderUnit::getSAMChip()
{
    const auto context = findUnnamedSAMContext(*this);
    return context ? context->getSAMChip() : nullptr;
}

void ISO7816ReaderUnit::setSAMChip(std::shared_ptr<SAMChip> t)
{
    if (t || findUnnamedSAMContext(*this))
        getOrAddUnnamedSAMContext(*this)->setSAMChip(t);
}

std::shared_ptr<ISO7816ReaderUnit> ISO7816ReaderUnit::getSAMReaderUnit()
{
    const auto context = findUnnamedSAMContext(*this);
    return context ? context->getSAMReaderUnit() : nullptr;
}

void ISO7816ReaderUnit::setSAMReaderUnit(std::shared_ptr<ISO7816ReaderUnit> t)
{
    if (t || findUnnamedSAMContext(*this))
        getOrAddUnnamedSAMContext(*this)->setSAMReaderUnit(t);
}

void ISO7816ReaderUnit::setContext(const std::string &context)
{
    d_client_context = context;
}

std::string ISO7816ReaderUnit::getContext()
{
    return d_client_context;
}
}
