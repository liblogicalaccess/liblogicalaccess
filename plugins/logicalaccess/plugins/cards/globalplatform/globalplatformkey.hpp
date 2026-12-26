/**
 * \file globalplatformkey.hpp
 * \brief Management key of a GlobalPlatform card.
 */

#ifndef LOGICALACCESS_GLOBALPLATFORMKEY_HPP
#define LOGICALACCESS_GLOBALPLATFORMKEY_HPP

#include <logicalaccess/key.hpp>
#include <logicalaccess/plugins/cards/globalplatform/lla_cards_globalplatform_api.hpp>

namespace logicalaccess
{
enum GlobalPlatformKeyType
{
    GP_KEY_3DES   = 0, /**< 16 bytes, for SCP01 and SCP02 */
    GP_KEY_AES128 = 1, /**< For SCP03, as the next ones */
    GP_KEY_AES192 = 2,
    GP_KEY_AES256 = 3
};

/**
 * \brief A management key. Its storage does the computations, so its value is not needed
 * here if it is in a PKCS#11 token, a TPM or a SAM.
 */
class LLA_CARDS_GLOBALPLATFORM_API GlobalPlatformKey : public Key
{
  public:
    using XmlSerializable::serialize;
    using XmlSerializable::unSerialize;

    explicit GlobalPlatformKey(GlobalPlatformKeyType type = GP_KEY_AES128);
    GlobalPlatformKey(GlobalPlatformKeyType type, const ByteVector &data);
    GlobalPlatformKey(GlobalPlatformKeyType type, const std::string &str);

    size_t getLength() const override;

    GlobalPlatformKeyType getKeyType() const
    {
        return type_;
    }

    /**
     * \brief Change the type. The value of the key is erased if its length changes.
     */
    void setKeyType(GlobalPlatformKeyType type);

    bool isAES() const
    {
        return type_ != GP_KEY_3DES;
    }

    void serialize(boost::property_tree::ptree &parentNode) override;
    void unSerialize(boost::property_tree::ptree &node) override;
    std::string getDefaultXmlNodeName() const override;

  private:
    GlobalPlatformKeyType type_;
};

/**
 * \brief The three management keys of a security domain. They have the same type.
 */
struct LLA_CARDS_GLOBALPLATFORM_API GlobalPlatformKeySet
{
    std::shared_ptr<GlobalPlatformKey> enc;
    std::shared_ptr<GlobalPlatformKey> mac;
    std::shared_ptr<GlobalPlatformKey> dek;

    /**
     * \brief The version of the keys in the card. 0 for the first ones that the card has.
     */
    unsigned char version = 0;

    /**
     * \brief The public keys that many cards have before they are personalized. Wrong
     * keys can block a card: only use them if the seller of the card says so.
     * \param type GP_KEY_3DES or GP_KEY_AES128.
     */
    static GlobalPlatformKeySet getTestKeys(GlobalPlatformKeyType type);
};
}

#endif /* LOGICALACCESS_GLOBALPLATFORMKEY_HPP */
