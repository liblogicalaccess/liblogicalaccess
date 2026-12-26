/**
 * \file p256key.hpp
 * \brief Private key of the P-256 elliptic curve.
 */

#ifndef LOGICALACCESS_P256KEY_HPP
#define LOGICALACCESS_P256KEY_HPP

#include <logicalaccess/key.hpp>

namespace logicalaccess
{
/**
 * \brief A P-256 private key, to sign with ECDSACryptoService. Its storage does the
 * signatures, so its value (32 bytes) is only needed if it is in the computer memory.
 */
class LLA_CORE_API P256Key : public Key
{
  public:
    using XmlSerializable::serialize;
    using XmlSerializable::unSerialize;

    P256Key();
    explicit P256Key(const ByteVector &data);
    explicit P256Key(const std::string &str);

    size_t getLength() const override
    {
        return 32;
    }

    /**
     * \brief The public key that was set, or nothing. See
     * ECDSACryptoService::getPublicKey().
     */
    const ByteVector &getPublicKey() const
    {
        return publicKey_;
    }

    /**
     * \brief Set the public key: 65 bytes, 04, x and y. This is optional. The storage is
     * then not asked for it, which is faster, and some PKCS#11 tokens don't have it.
     */
    void setPublicKey(const ByteVector &publicKey)
    {
        publicKey_ = publicKey;
    }

    void serialize(boost::property_tree::ptree &parentNode) override;
    void unSerialize(boost::property_tree::ptree &node) override;
    std::string getDefaultXmlNodeName() const override;

  private:
    ByteVector publicKey_;
};
}

#endif /* LOGICALACCESS_P256KEY_HPP */
