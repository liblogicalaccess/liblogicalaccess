/**
 * \file pkcskeystoragecontext.hpp
 * \brief Connection to a PKCS#11 token.
 */

#ifndef LOGICALACCESS_PKCSKEYSTORAGECONTEXT_HPP
#define LOGICALACCESS_PKCSKEYSTORAGECONTEXT_HPP

#include <logicalaccess/cards/keystoragecontext.hpp>

#include <unordered_map>

namespace logicalaccess
{
class PKCSConnection;

/**
 * \brief Connection to a PKCS#11 token, used by PKCSKeyStorage.
 *
 * Contexts with the same library, slot and password share their sessions with the token.
 *
 * The password can come from two places:
 *   - the settings, with setPassword(). It is then serialized **in clear text**.
 *   - the application, with setRuntimePassword(). It is never serialized, and is used
 *     instead of the one of the settings if both are set.
 *
 * All settings must be set before the context is used by several threads.
 */
class LLA_CORE_API PKCSKeyStorageContext : public KeyStorageContext
{
  public:
    using KeyStorageContext::KeyStorageContext;

    KeyStorageType getType() const override
    {
        return KST_PKCS;
    }

    std::string getDefaultXmlNodeName() const override
    {
        return "PKCSKeyStorageContext";
    }

    void open() override;
    void close() override;
    bool isOpen() const override;
    std::shared_ptr<KeyStorage> bind(const std::shared_ptr<Key> &key) override;

    /**
     * \brief Path to the PKCS#11 library of the token vendor.
     */
    const std::string &getLibraryPath() const;
    void setLibraryPath(const std::string &path);

    /**
     * \brief Environment variables to set before the PKCS#11 library is loaded.
     *
     * They do not replace the ones already set for the process. As they are shared by the
     * whole process, all contexts must agree on their values.
     */
    const std::unordered_map<std::string, std::string> &getProperties() const;
    void setProperties(const std::unordered_map<std::string, std::string> &properties);

    /**
     * \brief The PKCS#11 slot of the token. Like for the other settings, changing it closes the
     * connection.
     */
    size_t getSlotId() const;
    void setSlotId(size_t slotId);

    /**
     * \brief The password of the settings, serialized in clear text.
     */
    const std::string &getPassword() const;
    void setPassword(const std::string &password);

    /**
     * \brief Set a password that is never serialized.
     */
    void setRuntimePassword(const std::string &password);

    /**
     * \brief Tell that the application must call setRuntimePassword() before the context is
     * used, and remove the password of the settings. This is serialized.
     */
    void requireRuntimePassword();
    /**
     * \brief Whether requireRuntimePassword() was called, or loaded from the settings.
     */
    bool isRuntimePasswordRequired() const;

    /**
     * \brief Get the connection to the token, for internal usage by PKCSKeyStorage.
     */
    std::shared_ptr<PKCSConnection> getConnection();

  protected:
    void serializeSettings(boost::property_tree::ptree &node) override;
    void unSerializeSettings(boost::property_tree::ptree &node) override;

  private:
    std::string libraryPath_;
    std::unordered_map<std::string, std::string> properties_;
    size_t slotId_ = 0;
    std::string password_;
    std::string runtimePassword_;
    bool hasRuntimePassword_      = false;
    bool runtimePasswordRequired_ = false;

    mutable std::mutex mutex_;
    std::shared_ptr<PKCSConnection> connection_;
};
}

#endif /* LOGICALACCESS_PKCSKEYSTORAGECONTEXT_HPP */
