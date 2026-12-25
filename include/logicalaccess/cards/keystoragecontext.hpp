/**
 * \file keystoragecontext.hpp
 * \brief Live connections to the key stores used by key storages.
 */

#ifndef LOGICALACCESS_KEYSTORAGECONTEXT_HPP
#define LOGICALACCESS_KEYSTORAGECONTEXT_HPP

#include <logicalaccess/cards/keystorage.hpp>
#include <logicalaccess/key.hpp>
#include <logicalaccess/xmlserializable.hpp>

#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace logicalaccess
{
/**
 * \brief A connection to a key store, such as a PKCS#11 token.
 *
 * It holds the settings of the connection, which are serialized, and the connection itself,
 * which is not. Key storages that need a context refer to it by name: see
 * KeyStorage::needsContext() and bindKeyStorage().
 *
 * A context does not depend on a reader. Readers open and close the contexts of their
 * configuration, but an application can also use its own.
 */
class LLA_CORE_API KeyStorageContext : public XmlSerializable,
                                       public std::enable_shared_from_this<KeyStorageContext>
{
  public:
    using XmlSerializable::serialize;
    using XmlSerializable::unSerialize;

    /**
     * \param name See getName().
     * \param required See isRequired().
     */
    explicit KeyStorageContext(std::string name = "", bool required = false);

    /**
     * \brief The type of the key storages that can use this context.
     */
    virtual KeyStorageType getType() const = 0;

    /**
     * \brief The name key storages use to refer to this context. It can be empty.
     */
    std::string getName() const;
    void setName(const std::string &name);

    /**
     * \brief Whether connecting to a reader fails if this context cannot be opened.
     *
     * Otherwise the failure is only logged, and reported when a key needs this context.
     */
    bool isRequired() const;
    void setRequired(bool required);

    /**
     * \brief Connect to the key store.
     *
     * Unless the type of context says otherwise, this does nothing if it is already connected,
     * and calling it is optional: a context connects when a bound key is first used, even if a
     * previous open() failed or if the context was closed.
     */
    virtual void open() = 0;

    /**
     * \brief Release the connection to the key store.
     */
    virtual void close() = 0;

    virtual bool isOpen() const = 0;

    /**
     * \brief Create a key storage that uses this context.
     * \param key A key whose storage has the type of this context. It is not changed.
     * \return The key storage to use instead of the one of the key.
     */
    virtual std::shared_ptr<KeyStorage> bind(const std::shared_ptr<Key> &key) = 0;

    /**
     * \brief Create an empty context for a type of key storage.
     * \throw LibLogicalAccessException if this type does not use contexts, or if the plugin
     * that provides them is missing.
     */
    static std::shared_ptr<KeyStorageContext> createFromType(KeyStorageType type);

    void serialize(boost::property_tree::ptree &parentNode) override;
    void unSerialize(boost::property_tree::ptree &node) override;

  protected:
    /**
     * \brief Write or read the settings that are specific to the type of context.
     */
    virtual void serializeSettings(boost::property_tree::ptree &node) = 0;
    virtual void unSerializeSettings(boost::property_tree::ptree &node) = 0;

  private:
    std::string name_;
    bool required_;
};

/**
 * \brief Finds the context a key storage refers to.
 */
class LLA_CORE_API KeyStorageContextProvider
{
  public:
    virtual ~KeyStorageContextProvider() = default;

    /**
     * \return The context, or null if there is none with this type and name.
     */
    virtual std::shared_ptr<KeyStorageContext>
    getKeyStorageContext(KeyStorageType type, const std::string &name) const = 0;
};

/**
 * \brief A list of contexts. Each one is identified by its type and name.
 */
class LLA_CORE_API KeyStorageContextRegistry : public XmlSerializable,
                                               public KeyStorageContextProvider
{
  public:
    using XmlSerializable::serialize;
    using XmlSerializable::unSerialize;

    /**
     * \throw LibLogicalAccessException if there already is a context with this type and name.
     */
    void add(std::shared_ptr<KeyStorageContext> context);
    /**
     * \brief Remove a context from the list, without closing it.
     */
    void remove(const std::shared_ptr<KeyStorageContext> &context);
    /**
     * \brief Remove all the contexts, without closing them.
     */
    void clear();

    std::vector<std::shared_ptr<KeyStorageContext>> getContexts() const;

    std::shared_ptr<KeyStorageContext>
    getKeyStorageContext(KeyStorageType type, const std::string &name) const override;

    /**
     * \brief Open every context.
     *
     * If a required context fails, they are all closed and its error is thrown. The other
     * failures are only logged, as the keys that will be used may not need these contexts.
     */
    void open();

    /**
     * \brief Close every context. Failures are only logged.
     */
    void close();

    std::string getDefaultXmlNodeName() const override;
    void serialize(boost::property_tree::ptree &parentNode) override;

    /**
     * \brief Replace the contexts by the ones of a node.
     */
    void unSerialize(boost::property_tree::ptree &node) override;

  private:
    mutable std::mutex mutex_;
    std::vector<std::shared_ptr<KeyStorageContext>> contexts_;
};

/**
 * \brief Get the storage to use for the operations of a key.
 * \return The storage of the key if it does not need a context, or a storage bound to the
 * context it refers to.
 * \throw LibLogicalAccessException if the context is missing.
 */
LLA_CORE_API std::shared_ptr<KeyStorage>
resolveKeyStorage(const std::shared_ptr<Key> &key,
                  const std::shared_ptr<KeyStorageContextProvider> &provider);

/**
 * \brief Get a key that is ready to be used, as resolveKeyStorage() does for its storage.
 * \return The same key if its storage does not need a context, or a copy with a bound storage.
 */
template <typename KeyT>
std::shared_ptr<KeyT>
bindKeyStorage(const std::shared_ptr<KeyT> &key,
               const std::shared_ptr<KeyStorageContextProvider> &provider)
{
    const auto storage = resolveKeyStorage(key, provider);
    if (!key || storage == key->getKeyStorage())
        return key;
    auto boundKey = std::make_shared<KeyT>(*key);
    boundKey->setKeyStorage(storage);
    return boundKey;
}
}

#endif /* LOGICALACCESS_KEYSTORAGECONTEXT_HPP */
