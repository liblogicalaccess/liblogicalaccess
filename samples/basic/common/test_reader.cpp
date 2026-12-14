/**
 * \file test_reader.cpp
 * \brief Implementation of the shared reader selection and card connection (see test_reader.hpp).
 */

#include <common/test_reader.hpp>

#include <common/test_assert.hpp>
#include <common/test_log.hpp>

#include <cstdlib>
#include <exception>

#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/dynlibrary/librarymanager.hpp>

namespace basic_test
{

namespace
{

std::string readerNameFromEnvironment(const char *variable, const char *defaultName)
{
    const char *value = std::getenv(variable); // NOSONAR - read-only access to the process environment

    if (value == nullptr || *value == '\0')
        return defaultName;

    return value;
}

} // namespace

std::string cardReaderName()
{
    return readerNameFromEnvironment(CARD_READER_ENVIRONMENT_VARIABLE, DEFAULT_CARD_READER_NAME);
}

std::string samReaderName()
{
    return readerNameFromEnvironment(SAM_READER_ENVIRONMENT_VARIABLE, DEFAULT_SAM_READER_NAME);
}

std::shared_ptr<logicalaccess::ReaderConfiguration> createReaderConfiguration(const std::string &readerName)
{
    auto *libraryManager = logicalaccess::LibraryManager::getInstance();
    requireNonNull(libraryManager, "LogicalAccess LibraryManager is unavailable.");

    const auto provider = libraryManager->getReaderProvider(DEFAULT_READER_PROVIDER);
    requireNonNull(provider, "Unable to load the PCSC reader provider.");

    const auto readers = provider->getReaderList();
    require(!readers.empty(), "No PCSC readers detected.");

    std::shared_ptr<logicalaccess::ReaderUnit> selected;
    std::string availableReaders;

    for (const auto &reader : readers)
    {
        if (!reader)
            continue;

        if (reader->getName() == readerName)
            selected = reader;

        availableReaders += "\n  - " + reader->getName();
    }

    if (!selected)
        throw TestFailure("Required PCSC reader was not found. Expected : " + readerName +
                          ". Available readers :" + availableReaders);

    auto configuration = std::make_shared<logicalaccess::ReaderConfiguration>();
    configuration->setReaderProvider(provider);
    configuration->setReaderUnit(selected);

    return configuration;
}

// ----------------------------------------
// CardSession
// ----------------------------------------

CardSession::CardSession(const std::string &readerName, const std::string &forcedCardType)
    : configuration_(createReaderConfiguration(readerName))
    , reader_(configuration_->getReaderUnit())
{
    requireNonNull(reader_, "Configured reader is null.");

    if (!forcedCardType.empty())
    {
        reader_->setCardType(forcedCardType);
        log::info("Forced card type : " + forcedCardType);
    }

    log::info("Reader : " + reader_->getName());
}

CardSession::~CardSession()
{
    try
    {
        disconnect();
    }
    catch (const std::exception &exception) // NOSONAR - destructor must never let an exception escape
    {
        log::warn(std::string("Reader disconnect failed : ") + exception.what());
    }
    catch (...) // NOSONAR - destructor must never let an exception escape
    {
        log::warn("Reader disconnect failed with an unknown error.");
    }
}

void CardSession::waitForCard(unsigned int insertionTimeoutMs)
{
    log::info("Waiting " + std::to_string(insertionTimeoutMs / 1000) + " seconds for card insertion...");

    log::traceOperation("Connect to physical reader",
                        [this]()
                        {
                            reader_->connectToReader();
                            connectedToReader_ = true;
                        });

    log::traceOperation("Wait for card insertion",
                        [this, insertionTimeoutMs]()
                        { require(reader_->waitInsertion(insertionTimeoutMs), "No card was inserted within the timeout."); });

    log::traceOperation("Establish card communication",
                        [this]() { require(reader_->connect(), "Card communication could not be established."); });

    log::traceOperation("Identify card",
                        [this]()
                        {
                            chip_ = reader_->getSingleChip();
                            requireNonNull(chip_, "LogicalAccess could not identify the card.");
                        });

    log::info("Card inserted on reader \"" + reader_->getConnectedName() + "\".");
    log::info("Card type : " + chip_->getCardType());
    log::info("Card UID  : " + logicalaccess::BufferHelper::getHex(reader_->getNumber(chip_)));
}

bool CardSession::waitForRemoval(unsigned int removalTimeoutMs)
{
    if (reader_->waitRemoval(removalTimeoutMs))
        return true;

    log::warn("Card still present after " + std::to_string(removalTimeoutMs) + " ms.");
    return false;
}

void CardSession::disconnect()
{
    if (!connectedToReader_)
        return;

    connectedToReader_ = false;
    reader_->disconnect();
}

const std::shared_ptr<logicalaccess::ReaderConfiguration> &CardSession::configuration() const
{
    return configuration_;
}

const std::shared_ptr<logicalaccess::ReaderUnit> &CardSession::reader() const
{
    return reader_;
}

const std::shared_ptr<logicalaccess::Chip> &CardSession::chip() const
{
    return chip_;
}

} // namespace basic_test
