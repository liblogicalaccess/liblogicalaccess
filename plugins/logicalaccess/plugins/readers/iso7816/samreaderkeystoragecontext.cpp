/**
 * \file samreaderkeystoragecontext.cpp
 * \brief Connection to a SAM in an ISO7816 reader.
 */

#include <logicalaccess/plugins/readers/iso7816/samreaderkeystoragecontext.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/readers/iso7816/iso7816readerprovider.hpp>
#include <logicalaccess/plugins/readers/iso7816/iso7816readerunit.hpp>

#include <algorithm>

namespace logicalaccess
{
SAMReaderKeyStorageContext::SAMReaderKeyStorageContext(std::string name)
    : KeyStorageContext(std::move(name), true)
{
}

std::string SAMReaderKeyStorageContext::getSAMReaderName() const
{
    return readerName_;
}

void SAMReaderKeyStorageContext::setSAMReaderName(const std::string &name)
{
    readerName_ = name;
}

bool SAMReaderKeyStorageContext::getCheckSAMReaderIsAvailable() const
{
    return checkReader_;
}

void SAMReaderKeyStorageContext::setCheckSAMReaderIsAvailable(bool check)
{
    checkReader_ = check;
}

bool SAMReaderKeyStorageContext::getAutoConnectToSAMReader() const
{
    return autoConnect_;
}

void SAMReaderKeyStorageContext::setAutoConnectToSAMReader(bool autoConnect)
{
    autoConnect_ = autoConnect;
}

std::shared_ptr<ISO7816ReaderProvider> SAMReaderKeyStorageContext::getReaderProvider() const
{
    return provider_.lock();
}

void SAMReaderKeyStorageContext::setReaderProvider(std::shared_ptr<ISO7816ReaderProvider> provider)
{
    provider_ = provider;
}

std::shared_ptr<ISO7816ReaderUnit> SAMReaderKeyStorageContext::findReaderUnit() const
{
    const auto provider = provider_.lock();
    if (checkReader_)
    {
        EXCEPTION_ASSERT_WITH_LOG(!readerName_.empty(), LibLogicalAccessException,
                                  "SAM type specified without specifying SAM Reader Name");
        EXCEPTION_ASSERT_WITH_LOG(provider, LibLogicalAccessException,
                                  "An ISO7816 reader provider is required to use a SAM.");
        const auto readers = provider->getReaderList();
        EXCEPTION_ASSERT_WITH_LOG(readers.size() >= 2, LibLogicalAccessException,
                                  "Not Enough reader on the system to use SAM");
        const bool found = std::any_of(readers.begin(), readers.end(),
                                       [this](const std::shared_ptr<ReaderUnit> &reader) {
                                           return reader->getName() == readerName_;
                                       });
        EXCEPTION_ASSERT_WITH_LOG(found, LibLogicalAccessException,
                                  "The SAM Reader specified has not been find.");
    }

    if (readerUnit_ && (!checkReader_ || readerUnit_->getName() == readerName_))
        return readerUnit_;

    EXCEPTION_ASSERT_WITH_LOG(provider, LibLogicalAccessException,
                              "An ISO7816 reader provider is required to use a SAM.");
    return provider->createReaderUnit(readerName_);
}

std::shared_ptr<ISO7816ReaderUnit> SAMReaderKeyStorageContext::getSAMReaderUnit() const
{
    return readerUnit_;
}

void SAMReaderKeyStorageContext::setSAMReaderUnit(std::shared_ptr<ISO7816ReaderUnit> readerUnit)
{
    readerUnit_ = std::move(readerUnit);
}

void SAMReaderKeyStorageContext::open()
{
    resetConnectedChip();
    const auto readerUnit = findReaderUnit();
    if (autoConnect_)
    {
        readerUnit->connectToReader();
        if (!clientContext_.empty())
            readerUnit->setContext(clientContext_);
    }

    EXCEPTION_ASSERT_WITH_LOG(readerUnit->waitInsertion(1), LibLogicalAccessException,
                              "No SAM detected on the reader");
    readerUnit->connect();

    setConnectedChip(readerUnit->getSingleChip(), readerUnit);
    readerUnit_ = readerUnit;
}

void SAMReaderKeyStorageContext::close()
{
    if (!readerUnit_)
        return;

    resetConnectedChip();
    readerUnit_->disconnect();
    if (autoConnect_)
    {
        clientContext_ = readerUnit_->getContext();
        readerUnit_->disconnectFromReader();
    }
}
}
