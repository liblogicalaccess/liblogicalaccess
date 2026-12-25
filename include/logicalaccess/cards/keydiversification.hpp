#ifndef KEYDIVERSIFICATION_HPP__
#define KEYDIVERSIFICATION_HPP__

#include <vector>
#include <memory>
#include <logicalaccess/key.hpp>

namespace logicalaccess
{
class Key;

/**
 * \brief A method to derive a key that is specific to a card from a master key.
 */
class LLA_CORE_API KeyDiversification : public XmlSerializable
{
  public:
    virtual ~KeyDiversification() = default;

    /**
     * \brief Build the diversification input.
     * \param d_identifier The identifier of the card, usually its UID.
     * \param AID The application the key belongs to.
     * \param key The master key.
     * \param keyno The number of the key in the application.
     * \param diversify Receives the diversification input, to give to getDiversifiedKey().
     */
    virtual void initDiversification(ByteVector d_identifier, unsigned int AID,
                                     std::shared_ptr<Key> key, unsigned char keyno,
                                     ByteVector &diversify) = 0;
    /**
     * \brief Get the bytes of the diversified key. The master key is not changed.
     * \param key The master key.
     * \param diversify The input built by initDiversification().
     */
    virtual ByteVector getDiversifiedKey(std::shared_ptr<Key> key,
                                         ByteVector diversify) = 0;
    /**
     * Whether getDiversifiedKey obtains key material or cryptographic operations
     * through the key's storage rather than reading the key object's data directly.
     */
    virtual bool usesKeyStorage() const { return false; }
    virtual std::string getKeyDiversificationType()            = 0;

    static std::shared_ptr<KeyDiversification>
    /**
     * \brief Create a diversification method, from the plugin that provides it.
     * \throw LibLogicalAccessException if no plugin knows this type.
     */
    getKeyDiversificationFromType(std::string kdiv);
};
}

#endif
