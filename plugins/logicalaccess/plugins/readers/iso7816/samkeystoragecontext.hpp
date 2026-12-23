/**
 * \file samkeystoragecontext.hpp
 * \brief Connection to a SAM.
 */

#ifndef LOGICALACCESS_SAMKEYSTORAGECONTEXT_HPP
#define LOGICALACCESS_SAMKEYSTORAGECONTEXT_HPP

#include <logicalaccess/cards/keystoragecontext.hpp>
#include <logicalaccess/plugins/readers/iso7816/lla_readers_iso7816_api.hpp>

namespace logicalaccess
{
class Chip;
class DESFireKey;
class ISO7816ReaderProvider;
class ISO7816ReaderUnit;
class SAMChip;

/**
 * \brief Connection to a SAM, used by SAMKeyStorage.
 *
 * Unlike other contexts, it is required by default, and it must be opened before using a key.
 *
 * Operations that do not depend on a key, such as selecting the application on the SAM, use
 * the context with an empty name.
 */
class LLA_READERS_ISO7816_API SAMKeyStorageContext : public KeyStorageContext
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
     * \brief The name of the reader of the SAM.
     */
    std::string getSAMReaderName() const;
    void setSAMReaderName(const std::string &name);

    /**
     * \brief The key used to unlock the SAM, or to authenticate the host. It also checks that
     * the SAM is the expected one.
     */
    std::shared_ptr<DESFireKey> getSAMUnlockKey() const;
    unsigned char getSAMUnlockKeyNo() const;
    void setSAMUnlockKey(std::shared_ptr<DESFireKey> key, unsigned char keyNo);

    /**
     * \brief Check that the SAM reader is available before use. True by default. This should
     * be disabled for network-based readers.
     */
    bool getCheckSAMReaderIsAvailable() const;
    void setCheckSAMReaderIsAvailable(bool check);

    /**
     * \brief Connect to the SAM reader when opening the context. True by default.
     */
    bool getAutoConnectToSAMReader() const;
    void setAutoConnectToSAMReader(bool autoConnect);

    /**
     * \brief Use AuthenticateHost instead of Unlock. False by default.
     */
    bool getUseSAMAuthenticateHost() const;
    void setUseSAMAuthenticateHost(bool useAuthenticateHost);

    /**
     * \brief The provider that creates the SAM reader. It is not kept alive.
     *
     * An ISO7816 reader unit gives its own to the contexts of its configuration that have none.
     */
    std::shared_ptr<ISO7816ReaderProvider> getReaderProvider() const;
    void setReaderProvider(std::shared_ptr<ISO7816ReaderProvider> provider);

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

    std::shared_ptr<ISO7816ReaderUnit> getSAMReaderUnit() const;
    void setSAMReaderUnit(std::shared_ptr<ISO7816ReaderUnit> readerUnit);

    /**
     * \brief Unlock a SAM, or authenticate the host, with the settings of this context.
     */
    void unlock(const std::shared_ptr<Chip> &chip) const;

  protected:
    void serializeSettings(boost::property_tree::ptree &node) override;
    void unSerializeSettings(boost::property_tree::ptree &node) override;

  private:
    std::shared_ptr<ISO7816ReaderUnit> findReaderUnit() const;

    std::string type_ = "SAM_AUTO";
    std::string readerName_;
    std::shared_ptr<DESFireKey> unlockKey_;
    unsigned char unlockKeyNo_ = 0;
    bool checkReader_          = true;
    bool autoConnect_          = true;
    bool useAuthenticateHost_  = false;

    std::weak_ptr<ISO7816ReaderProvider> provider_;
    std::shared_ptr<SAMChip> chip_;
    std::shared_ptr<ISO7816ReaderUnit> readerUnit_;

    // PC/SC context of the SAM reader, reused by the next connection.
    std::string clientContext_;
};
}

#endif /* LOGICALACCESS_SAMKEYSTORAGECONTEXT_HPP */
