/**
 * \file computermemorykeystorage.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Computer memory key storage description.
 */

#ifndef LOGICALACCESS_COMPUTERMEMORYKEYSTORAGE_HPP
#define LOGICALACCESS_COMPUTERMEMORYKEYSTORAGE_HPP

#include <logicalaccess/cards/keystorage.hpp>

namespace logicalaccess
{
/**
 * \brief A computer memory key storage class.
 */
class LLA_CORE_API ComputerMemoryKeyStorage : public KeyStorage
{
  public:
    using XmlSerializable::serialize;
    using XmlSerializable::unSerialize;

    /**
    * \brief Constructor.
    */
    ComputerMemoryKeyStorage();

    virtual ~ComputerMemoryKeyStorage() = default;

    /**
     * \brief Get the key storage type.
     * \return The key storage type.
     */
    KeyStorageType getType() const override;

    bool supportsAES() const override { return true; }
    ByteVector aesEncrypt(const ByteVector &data, const ByteVector &iv,
                          std::shared_ptr<Key> key) override;
    ByteVector aesDecrypt(const ByteVector &data, const ByteVector &iv,
                          std::shared_ptr<Key> key) override;
    bool supportsTripleDES() const override { return true; }
    ByteVector tripleDESEncrypt(const ByteVector &data, const ByteVector &iv,
                                std::shared_ptr<Key> key) override;
    ByteVector tripleDESDecrypt(const ByteVector &data, const ByteVector &iv,
                                std::shared_ptr<Key> key) override;
    bool supportsECDSA() const override { return true; }
    ByteVector ecdsaSign(const ByteVector &digest, std::shared_ptr<Key> key) override;
    ByteVector getECPublicKey(std::shared_ptr<Key> key) override;
    void diversifyKey(std::shared_ptr<Key> key, const ByteVector &diversification) override;
    ByteVector exportKeyData(std::shared_ptr<Key> key) override;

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
};
}

#endif /* LOGICALACCESS_COMPUTERMEMORYKEYSTORAGE_HPP */