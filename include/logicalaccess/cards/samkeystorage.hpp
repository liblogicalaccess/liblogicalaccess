/**
 * \file samkeystorage.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief SAM key storage description.
 */

#ifndef LOGICALACCESS_SAMKEYSTORAGE_HPP
#define LOGICALACCESS_SAMKEYSTORAGE_HPP

#include <logicalaccess/cards/keystorage.hpp>

namespace logicalaccess
{
/**
 * \brief A SAM key storage class.
 */
class LLA_CORE_API SAMKeyStorage : public KeyStorage
{
  public:
    /**
     * \brief Constructor.
     */
    SAMKeyStorage();

    virtual ~SAMKeyStorage() = default;

    /**
     * \brief Get the key storage type.
     * \return The key storage type.
     */
    KeyStorageType getType() const override;

    /**
     * \brief Serialize the current object to XML.
     * \param parentNode The parent node.
     */
    void serialize(boost::property_tree::ptree &parentNode) override;

    /**
     * \brief UnSerialize a XML node to the current object.
     * \param node The XML node.
     */
    void unSerialize(boost::property_tree::ptree &node) override;

    /**
     * \brief Get the default Xml Node name for this object.
     * \return The Xml node name.
     */
    std::string getDefaultXmlNodeName() const override;

    /**
     * \brief A context is only needed for offline crypto. Otherwise, card commands use the
     * SAM directly.
     */
    bool needsContext() const override
    {
        return d_useOfflineCrypto;
    }

    /**
     * \brief The name of the SAMKeyStorageContext of the SAM that holds the key. Empty by
     * default. It is used by all operations, even if needsContext() is false.
     */
    std::string getContextName() const override
    {
        return d_contextName;
    }

    void setContextName(const std::string &contextName)
    {
        d_contextName = contextName;
    }

    unsigned char getKeySlot() const
    {
        return d_key_slot;
    }

    void setKeySlot(unsigned char key_slot)
    {
        d_key_slot = key_slot;
    }

    bool getDumpKey() const
    {
        return d_dumpKey;
    }

    void setDumpKey(bool dumpKey)
    {
        d_dumpKey = dumpKey;
    }

    /**
     * Select host-driven AES authentication using a SAM AV2/AV3 Offline Crypto
     * key instead of PICC-class commands. Disabled by default and serialized.
     * The SAM is supplied by the key storage context, or by a storage already bound to it.
     * This cannot be combined with DumpKey.
     */
    bool getUseOfflineCrypto() const
    {
        return d_useOfflineCrypto;
    }

    void setUseOfflineCrypto(bool useOfflineCrypto)
    {
        d_useOfflineCrypto = useOfflineCrypto;
    }

    /**
     * \brief The version of the key in the SAM, for offline crypto with keys that have no
     * version, unlike the DESFire ones. 0 by default.
     */
    unsigned char getKeyVersion() const
    {
        return d_keyVersion;
    }

    void setKeyVersion(unsigned char keyVersion)
    {
        d_keyVersion = keyVersion;
    }

    bool getIsAbsolute() const
    {
        return d_is_absolute;
    }

    void setIsAbsolute(bool is_absolute)
    {
        d_is_absolute = is_absolute;
    }

  protected:
    /**
     * \brief The key slot. Optional for most PICC operation, automatically detected
     */
    unsigned char d_key_slot;

    bool d_dumpKey;

    bool d_useOfflineCrypto;

    bool d_is_absolute;

    unsigned char d_keyVersion = 0;

    std::string d_contextName;
};
}

#endif /* LOGICALACCESS_SAMKEYSTORAGE_HPP */