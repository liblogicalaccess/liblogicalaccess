/**
 * \file samkeystoragecontext.hpp
 * \brief Connection to a NXP SAM.
 */

#ifndef LOGICALACCESS_SAMKEYSTORAGECONTEXT_HPP
#define LOGICALACCESS_SAMKEYSTORAGECONTEXT_HPP

#include <logicalaccess/plugins/readers/iso7816/samreaderkeystoragecontext.hpp>

namespace logicalaccess
{
class DESFireKey;
class SAMChip;

/**
 * \brief Connection to a NXP SAM, or an HID one, used by SAMKeyStorage.
 *
 * Operations that do not depend on a key, such as selecting the application on the SAM, use
 * the context with an empty name.
 */
class LLA_READERS_ISO7816_API SAMKeyStorageContext : public SAMReaderKeyStorageContext
{
  public:
    explicit SAMKeyStorageContext(std::string name = "");

    KeyStorageType getType() const override
    {
        return KST_SAM;
    }

    std::string getDefaultXmlNodeName() const override
    {
        return "SAMKeyStorageContext";
    }

    /**
     * \brief Load the SAM settings that old versions saved in the reader configuration.
     * \param node The node of an ISO7816ReaderUnitConfiguration.
     * \return A context with an empty name, or null if the node has no SAM settings.
     */
    static std::shared_ptr<SAMKeyStorageContext>
    createFromReaderConfiguration(boost::property_tree::ptree &node);

    /**
     * \brief The type of the SAM: "SAM_AV1", "SAM_AV2", "SAM_AV3", "SEProcessor", "SAM_AUTO"
     * to accept any of them (default), or "SAM_NONE" to not connect to it.
     */
    std::string getSAMType() const;
    void setSAMType(const std::string &type);

    /**
     * \brief The key used to unlock the SAM, or to authenticate the host. It also checks that
     * the SAM is the expected one.
     */
    std::shared_ptr<DESFireKey> getSAMUnlockKey() const;
    unsigned char getSAMUnlockKeyNo() const;
    void setSAMUnlockKey(std::shared_ptr<DESFireKey> key, unsigned char keyNo);

    /**
     * \brief Use AuthenticateHost instead of Unlock. False by default.
     */
    bool getUseSAMAuthenticateHost() const;
    void setUseSAMAuthenticateHost(bool useAuthenticateHost);

    /**
     * \brief Connect to the SAM and unlock it, even if it is already connected.
     */
    void open() override;

    /**
     * \brief Disconnect from the SAM. Its reader unit is kept for the next connection.
     */
    void close() override;

    bool isOpen() const override;

    /**
     * \brief Get a storage that uses the SAM for AES operations, with its Offline Crypto
     * commands. It is only needed if SAMKeyStorage::getUseOfflineCrypto() is set.
     * \param key A DESFireKey, as its version selects the one of the SAM key.
     */
    std::shared_ptr<KeyStorage> bind(const std::shared_ptr<Key> &key) override;

    std::shared_ptr<SAMChip> getSAMChip() const;
    void setSAMChip(std::shared_ptr<SAMChip> chip);

    /**
     * \brief Unlock a SAM, or authenticate the host, with the settings of this context.
     */
    void unlock(const std::shared_ptr<Chip> &chip) const;

  protected:
    void serializeSettings(boost::property_tree::ptree &node) override;
    void unSerializeSettings(boost::property_tree::ptree &node) override;

    void setConnectedChip(const std::shared_ptr<Chip> &chip,
                          const std::shared_ptr<ISO7816ReaderUnit> &readerUnit) override;
    void resetConnectedChip() override;

  private:
    std::string type_ = "SAM_AUTO";
    std::shared_ptr<DESFireKey> unlockKey_;
    unsigned char unlockKeyNo_ = 0;
    bool useAuthenticateHost_  = false;

    std::shared_ptr<SAMChip> chip_;
};
}

#endif /* LOGICALACCESS_SAMKEYSTORAGECONTEXT_HPP */
