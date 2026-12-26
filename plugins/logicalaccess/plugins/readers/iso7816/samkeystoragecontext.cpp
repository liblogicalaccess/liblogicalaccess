/**
 * \file samkeystoragecontext.cpp
 * \brief Connection to a SAM.
 */

#include <logicalaccess/plugins/readers/iso7816/samkeystoragecontext.hpp>

#include <logicalaccess/cards/samchip.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsosamchip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirekey.hpp>
#include <logicalaccess/plugins/cards/samav/samav2keystorage.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/samav1iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/samav2iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/iso7816readerunit.hpp>

#include <boost/property_tree/ptree.hpp>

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
    : SAMReaderKeyStorageContext(std::move(name))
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

bool SAMKeyStorageContext::getUseSAMAuthenticateHost() const
{
    return useAuthenticateHost_;
}

void SAMKeyStorageContext::setUseSAMAuthenticateHost(bool useAuthenticateHost)
{
    useAuthenticateHost_ = useAuthenticateHost;
}

bool SAMKeyStorageContext::isOpen() const
{
    return chip_ != nullptr;
}

void SAMKeyStorageContext::open()
{
    if (type_ != "SAM_NONE")
        SAMReaderKeyStorageContext::open();
}

void SAMKeyStorageContext::close()
{
    if (type_ != "SAM_NONE")
        SAMReaderKeyStorageContext::close();
}

void SAMKeyStorageContext::setConnectedChip(const std::shared_ptr<Chip> &chip,
                                            const std::shared_ptr<ISO7816ReaderUnit> &readerUnit)
{
    // A Calypso SAM isn't a NXP one: it has its own context.
    const bool accepted = type_ == "SAM_AUTO"
                              ? !std::dynamic_pointer_cast<CalypsoSAMChip>(chip)
                              : chip && type_ == chip->getCardType();
    EXCEPTION_ASSERT_WITH_LOG(accepted, LibLogicalAccessException,
                              "SAM on the reader is not the same type as selected.");

    chip_ = std::dynamic_pointer_cast<SAMChip>(chip);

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
        setSAMReaderUnit(nullptr);
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "The SAM Detected is not the SAM waited.");
    }

    // The SAM reader unlocks the SAM by itself when it reconnects.
    readerUnit->setOwnSAMContext(std::static_pointer_cast<SAMKeyStorageContext>(shared_from_this()));
}

void SAMKeyStorageContext::resetConnectedChip()
{
    chip_.reset();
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
    EXCEPTION_ASSERT_WITH_LOG(storage, LibLogicalAccessException,
                              "A SAM context requires a key with a SAM key storage.");
    EXCEPTION_ASSERT_WITH_LOG(chip_, LibLogicalAccessException,
                              "SAMKeyStorage set on the key but no SAM is connected.");
    const auto version = desfireKey ? desfireKey->getKeyVersion() : storage->getKeyVersion();
    return std::make_shared<ContextSAMKeyStorage>(*storage, chip_, version);
}

std::shared_ptr<SAMChip> SAMKeyStorageContext::getSAMChip() const
{
    return chip_;
}

void SAMKeyStorageContext::setSAMChip(std::shared_ptr<SAMChip> chip)
{
    chip_ = std::move(chip);
}

// The names of the nodes are the ones that old versions used in the reader configuration.
void SAMKeyStorageContext::serializeSettings(boost::property_tree::ptree &node)
{
    node.put("SAMType", type_);
    node.put("SAMReaderName", getSAMReaderName());
    boost::property_tree::ptree keyNode;
    keyNode.put("KeyNo", unlockKeyNo_);
    if (unlockKey_)
        unlockKey_->serialize(keyNode);
    node.add_child("SAMKey", keyNode);
    node.put("CheckSAMReaderIsAvailable", getCheckSAMReaderIsAvailable());
    node.put("AutoConnectToSAMReader", getAutoConnectToSAMReader());
    node.put("UseSAMAuthenticateHost", useAuthenticateHost_);
}

void SAMKeyStorageContext::unSerializeSettings(boost::property_tree::ptree &node)
{
    type_ = node.get_child("SAMType").get_value<std::string>();
    setSAMReaderName(node.get_child("SAMReaderName").get_value<std::string>());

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

    setCheckSAMReaderIsAvailable(node.get_child("CheckSAMReaderIsAvailable").get_value<bool>());
    setAutoConnectToSAMReader(node.get_child("AutoConnectToSAMReader").get_value<bool>());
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
    if (context->type_ == "SAM_NONE" && context->getSAMReaderName().empty() && !context->unlockKey_)
        return nullptr;
    return context;
}
}
