/**
 * \file globalplatformkeydiversification.hpp
 * \brief Diversification of the management keys of GlobalPlatform cards.
 */

#ifndef LOGICALACCESS_GLOBALPLATFORMKEYDIVERSIFICATION_HPP
#define LOGICALACCESS_GLOBALPLATFORMKEYDIVERSIFICATION_HPP

#include <logicalaccess/cards/keydiversification.hpp>
#include <logicalaccess/plugins/cards/globalplatform/lla_cards_globalplatform_api.hpp>

namespace logicalaccess
{
/**
 * \brief The usual methods to derive the management keys of a card from a master key and
 * the data that the card gives when a secure channel is opened.
 *
 * The master key can stay in a storage that supports its algorithm. The keys of the card
 * are in the computer memory while the secure channel is opened.
 *
 * Another method can be used with a class of the application: the input it receives is
 * the 10 bytes of the card, then the number of the key (1 for ENC, 2 for MAC, 3 for DEK).
 */
class LLA_CARDS_GLOBALPLATFORM_API GlobalPlatformKeyDiversification
    : public KeyDiversification
{
  public:
    enum Method
    {
        EMV   = 0, /**< For 3DES keys */
        VISA2 = 1, /**< For 3DES keys, with other bytes of the card */
        KDF3 =
            2 /**< For AES keys, with the same algorithm as the session keys of SCP03 */
    };

    explicit GlobalPlatformKeyDiversification(Method method = EMV)
        : method_(method)
    {
    }

    Method getMethod() const
    {
        return method_;
    }

    /**
     * \param identifier The 10 bytes given by the card.
     * \param keyno 1 for ENC, 2 for MAC, 3 for DEK.
     */
    void initDiversification(ByteVector identifier, unsigned int AID,
                             std::shared_ptr<Key> key, unsigned char keyno,
                             ByteVector &diversify) override;
    ByteVector getDiversifiedKey(std::shared_ptr<Key> key, ByteVector diversify) override;

    bool usesKeyStorage() const override
    {
        return true;
    }

    std::string getKeyDiversificationType() override
    {
        return "GlobalPlatform";
    }

    void serialize(boost::property_tree::ptree &parentNode) override;
    void unSerialize(boost::property_tree::ptree &node) override;
    std::string getDefaultXmlNodeName() const override;

  private:
    ByteVector getDiversified3DESKey(const std::shared_ptr<Key> &key,
                                     const ByteVector &diversify) const;
    static ByteVector getDiversifiedAESKey(const std::shared_ptr<Key> &key,
                                           const ByteVector &diversify);

    Method method_;
};
}

#endif /* LOGICALACCESS_GLOBALPLATFORMKEYDIVERSIFICATION_HPP */
