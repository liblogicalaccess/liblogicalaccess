/**
 * \file samkeystoragecontext.cpp
 * \brief Connection to a SAM.
 */

#include <logicalaccess/plugins/readers/iso7816/samkeystoragecontext.hpp>

#include <logicalaccess/cards/samchip.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirekey.hpp>
#include <logicalaccess/plugins/cards/samav/samav2keystorage.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/samav1iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/samav2iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/iso7816readerprovider.hpp>
#include <logicalaccess/plugins/readers/iso7816/iso7816readerunit.hpp>

#include <boost/property_tree/ptree.hpp>

#include <algorithm>

namespace logicalaccess
{
namespace
{
/**
 * A key can be kept after the SAM is connected again, by the crypto of a card if ChangeKey
 * fails for example. So it asks for the context each time it is used, to get the current SAM.
 */
class ContextSAMKeyStorage : public SAMAV2KeyStorage
{
  public:
    using SAMAV2KeyStorage::SAMAV2KeyStorage;

    bool needsContext() const override
    {
        return true;
    }
};
}

SAMKeyStorageContext::SAMKeyStorageContext(std::string name)
    : KeyStorageContext(std::move(name), true)
{
}

std::string SAMKeyStorageContext::getSAMType() const
{
    return type_;
}

void SAMKeyStorageContext::setSAMType(const std::string &type)
{
    type_ = type;
}

std::string SAMKeyStorageContext::getSAMReaderName() const
{
    return readerName_;
}

void SAMKeyStorageContext::setSAMReaderName(const std::string &name)
{
    readerName_ = name;
}

std::shared_ptr<DESFireKey> SAMKeyStorageContext::getSAMUnlockKey() const
{
    return unlockKey_;
}

unsigned char SAMKeyStorageContext::getSAMUnlockKeyNo() const
{
    return unlockKeyNo_;
}

void SAMKeyStorageContext::setSAMUnlockKey(std::shared_ptr<DESFireKey> key, unsigned char keyNo)
{
    unlockKey_   = std::move(key);
    unlockKeyNo_ = keyNo;
}

bool SAMKeyStorageContext::getCheckSAMReaderIsAvailable() const
{
    return checkReader_;
}

void SAMKeyStorageContext::setCheckSAMReaderIsAvailable(bool check)
{
    checkReader_ = check;
}

bool SAMKeyStorageContext::getAutoConnectToSAMReader() const
{
    return autoConnect_;
}

void SAMKeyStorageContext::setAutoConnectToSAMReader(bool autoConnect)
{
    autoConnect_ = autoConnect;
}

bool SAMKeyStorageContext::getUseSAMAuthenticateHost() const
{
    return useAuthenticateHost_;
}

void SAMKeyStorageContext::setUseSAMAuthenticateHost(bool useAuthenticateHost)
{
    useAuthenticateHost_ = useAuthenticateHost;
}

std::shared_ptr<ISO7816ReaderProvider> SAMKeyStorageContext::getReaderProvider() const
{
    return provider_.lock();
}

void SAMKeyStorageContext::setReaderProvider(std::shared_ptr<ISO7816ReaderProvider> provider)
{
    provider_ = provider;
}

bool SAMKeyStorageContext::isOpen() const
{
    return chip_ != nullptr;
}

std::shared_ptr<ISO7816ReaderUnit> SAMKeyStorageContext::findReaderUnit() const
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

void SAMKeyStorageContext::open()
{
    if (type_ == "SAM_NONE")
        return;

    chip_.reset();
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

    const auto chip = readerUnit->getSingleChip();
    EXCEPTION_ASSERT_WITH_LOG(type_ == "SAM_AUTO" || (chip && type_ == chip->getCardType()),
                              LibLogicalAccessException,
                              "SAM on the reader is not the same type as selected.");

    chip_       = std::dynamic_pointer_cast<SAMChip>(chip);
    readerUnit_ = readerUnit;

    // An HID SE SAM is ready to be used, there is nothing to unlock.
    if (type_ == "SEProcessor")
        return;

    try
    {
        unlock(chip_);
    }
    catch (const std::exception &ex)
    {
        LOG(LogLevel::ERRORS) << "Cannot unlock the SAM: " << ex.what();
        chip_.reset();
        readerUnit_.reset();
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "The SAM Detected is not the SAM waited.");
    }

    // The SAM reader unlocks the SAM by itself when it reconnects.
    readerUnit->setOwnSAMContext(std::static_pointer_cast<SAMKeyStorageContext>(shared_from_this()));
}

void SAMKeyStorageContext::close()
{
    if (type_ == "SAM_NONE" || !readerUnit_)
        return;

    chip_.reset();
    readerUnit_->disconnect();
    if (autoConnect_)
    {
        clientContext_ = readerUnit_->getContext();
        readerUnit_->disconnectFromReader();
    }
}

void SAMKeyStorageContext::unlock(const std::shared_ptr<Chip> &chip) const
{
    EXCEPTION_ASSERT_WITH_LOG(unlockKey_, LibLogicalAccessException, "The Unlock SAM key is empty.");
    if (!chip)
    {
        LOG(LogLevel::WARNINGS) << "No SAM chip, cannot Unlock.";
        return;
    }

    if (chip->getCardType() == "SAM_AV1")
    {
        const auto commands =
            std::dynamic_pointer_cast<SAMAV1ISO7816Commands>(chip->getCommands());
        EXCEPTION_ASSERT_WITH_LOG(commands, LibLogicalAccessException, "No SAM AV1 commands.");
        commands->authenticateHost(unlockKey_, unlockKeyNo_);
    }
    else if (chip->getCardType() == "SAM_AV2" || chip->getCardType() == "SAM_AV3")
    {
        const auto commands =
            std::dynamic_pointer_cast<SAMAV2ISO7816Commands>(chip->getCommands());
        EXCEPTION_ASSERT_WITH_LOG(commands, LibLogicalAccessException, "No SAM AV2 commands.");
        if (useAuthenticateHost_)
        {
            commands->authenticateHost(unlockKey_, unlockKeyNo_);
            return;
        }
        try
        {
            commands->lockUnlock(unlockKey_, Unlock, unlockKeyNo_, 0, 0);
        }
        catch (const CardException &ex)
        {
            if (ex.error_code() != CardException::WRONG_P1_P2)
                throw;
            // The SAM may already be unlocked: lock it first.
            commands->lockUnlock(unlockKey_, LockWithoutSpecifyingKey, unlockKeyNo_, 0, 0);
            commands->lockUnlock(unlockKey_, Unlock, unlockKeyNo_, 0, 0);
        }
    }
}

std::shared_ptr<KeyStorage> SAMKeyStorageContext::bind(const std::shared_ptr<Key> &key)
{
    const auto desfireKey = std::dynamic_pointer_cast<DESFireKey>(key);
    const auto storage =
        std::dynamic_pointer_cast<SAMKeyStorage>(key ? key->getKeyStorage() : nullptr);
    EXCEPTION_ASSERT_WITH_LOG(desfireKey && storage, LibLogicalAccessException,
                              "A SAM context requires a DESFire key with a SAM key storage.");
    EXCEPTION_ASSERT_WITH_LOG(chip_, LibLogicalAccessException,
                              "SAMKeyStorage set on the key but no SAM is connected.");
    return std::make_shared<ContextSAMKeyStorage>(*storage, chip_, desfireKey->getKeyVersion());
}

std::shared_ptr<SAMChip> SAMKeyStorageContext::getSAMChip() const
{
    return chip_;
}

void SAMKeyStorageContext::setSAMChip(std::shared_ptr<SAMChip> chip)
{
    chip_ = std::move(chip);
}

std::shared_ptr<ISO7816ReaderUnit> SAMKeyStorageContext::getSAMReaderUnit() const
{
    return readerUnit_;
}

void SAMKeyStorageContext::setSAMReaderUnit(std::shared_ptr<ISO7816ReaderUnit> readerUnit)
{
    readerUnit_ = std::move(readerUnit);
}

// The names of the nodes are the ones that old versions used in the reader configuration.
void SAMKeyStorageContext::serializeSettings(boost::property_tree::ptree &node)
{
    node.put("SAMType", type_);
    node.put("SAMReaderName", readerName_);
    boost::property_tree::ptree keyNode;
    keyNode.put("KeyNo", unlockKeyNo_);
    if (unlockKey_)
        unlockKey_->serialize(keyNode);
    node.add_child("SAMKey", keyNode);
    node.put("CheckSAMReaderIsAvailable", checkReader_);
    node.put("AutoConnectToSAMReader", autoConnect_);
    node.put("UseSAMAuthenticateHost", useAuthenticateHost_);
}

void SAMKeyStorageContext::unSerializeSettings(boost::property_tree::ptree &node)
{
    type_       = node.get_child("SAMType").get_value<std::string>();
    readerName_ = node.get_child("SAMReaderName").get_value<std::string>();

    auto &keyNode = node.get_child("SAMKey");
    unlockKeyNo_  = keyNode.get_child("KeyNo").get_value<unsigned char>();
    unlockKey_.reset();
    const auto key = std::make_shared<DESFireKey>();
    if (keyNode.get_child_optional(key->getDefaultXmlNodeName()))
    {
        try
        {
            key->unSerialize(keyNode, "");
            unlockKey_ = key;
        }
        catch (const std::exception &ex)
        {
            LOG(LogLevel::ERRORS) << "Cannot unserialize SAM authentication key: " << ex.what();
        }
    }

    checkReader_         = node.get_child("CheckSAMReaderIsAvailable").get_value<bool>();
    autoConnect_         = node.get_child("AutoConnectToSAMReader").get_value<bool>();
    useAuthenticateHost_ = node.get<bool>("UseSAMAuthenticateHost", false);
}

std::shared_ptr<SAMKeyStorageContext>
SAMKeyStorageContext::createFromReaderConfiguration(boost::property_tree::ptree &node)
{
    if (!node.get_child_optional("SAMType"))
        return nullptr;

    const auto context = std::make_shared<SAMKeyStorageContext>();
    context->unSerializeSettings(node);
    // Old versions always wrote these settings. Keep the ones of a disabled SAM.
    if (context->type_ == "SAM_NONE" && context->readerName_.empty() && !context->unlockKey_)
        return nullptr;
    return context;
}
}
