/**
 * \file globalplatformkeydiversification.cpp
 * \brief Diversification of the management keys of GlobalPlatform cards.
 */

#include <logicalaccess/plugins/cards/globalplatform/globalplatformkeydiversification.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/globalplatform/globalplatformkey.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <boost/property_tree/ptree.hpp>

#include <algorithm>

namespace logicalaccess
{
namespace
{
constexpr size_t CARD_DATA_SIZE = 10;
}

void GlobalPlatformKeyDiversification::initDiversification(ByteVector identifier,
                                                           unsigned int,
                                                           std::shared_ptr<Key>,
                                                           unsigned char keyno,
                                                           ByteVector &diversify)
{
    EXCEPTION_ASSERT_WITH_LOG(
        identifier.size() == CARD_DATA_SIZE, LibLogicalAccessException,
        "The diversification needs the 10 bytes given by the card.");
    diversify = std::move(identifier);
    diversify.push_back(keyno);
}

ByteVector GlobalPlatformKeyDiversification::getDiversifiedKey(std::shared_ptr<Key> key,
                                                               ByteVector diversify)
{
    const auto masterKey = std::dynamic_pointer_cast<GlobalPlatformKey>(key);
    EXCEPTION_ASSERT_WITH_LOG(masterKey && masterKey->getKeyStorage(),
                              LibLogicalAccessException,
                              "This diversification method is for GlobalPlatform keys.");
    const std::string expected = method_ == KDF3 ? "AES" : "3DES";
    EXCEPTION_ASSERT_WITH_LOG(
        masterKey->isAES() == (method_ == KDF3), LibLogicalAccessException,
        "This diversification method is for " + expected + " keys.");
    EXCEPTION_ASSERT_WITH_LOG(diversify.size() == CARD_DATA_SIZE + 1,
                              LibLogicalAccessException, "Wrong diversification input.");
    return method_ == KDF3 ? getDiversifiedAESKey(key, diversify)
                           : getDiversified3DESKey(key, diversify);
}

ByteVector
GlobalPlatformKeyDiversification::getDiversifiedAESKey(const std::shared_ptr<Key> &key,
                                                       const ByteVector &diversify)
{
    ByteVector input = {0x00, 0x00, 0x00, 0x00, diversify.back(), 0x00};
    input.insert(input.end(), diversify.begin(), diversify.end() - 1);

    const size_t size = key->getLength();
    ByteVector result;
    result.reserve(32); // Not moved when it grows: no copy stays in memory
    while (result.size() < size)
    {
        ++input[0]; // The blocks are numbered from 1.
        auto block = key->getKeyStorage()->aesCmac(input, key);
        security::SecureZeroGuard guard{&block};
        const auto count = (std::min)(block.size(), size - result.size());
        result.insert(result.end(), block.begin(), block.begin() + count);
    }
    return result;
}

ByteVector
GlobalPlatformKeyDiversification::getDiversified3DESKey(const std::shared_ptr<Key> &key,
                                                        const ByteVector &diversify) const
{
    ByteVector block;
    if (method_ == VISA2)
        block = {diversify[0], diversify[1], diversify[4],
                 diversify[5], diversify[6], diversify[7]};
    else
        block.assign(diversify.begin() + 4, diversify.begin() + CARD_DATA_SIZE);
    block.push_back(0xF0);
    block.push_back(diversify.back());

    // One block at a time without IV: this is ECB.
    const ByteVector iv(8, 0x00);
    const auto storage = key->getKeyStorage();
    auto firstHalf     = storage->tripleDESEncrypt(block, iv, key);
    block[6]           = 0x0F;
    auto secondHalf    = storage->tripleDESEncrypt(block, iv, key);
    security::SecureZeroGuard guard{&firstHalf, &secondHalf};
    ByteVector result;
    result.reserve(firstHalf.size() + secondHalf.size());
    result.insert(result.end(), firstHalf.begin(), firstHalf.end());
    result.insert(result.end(), secondHalf.begin(), secondHalf.end());
    return result;
}

void GlobalPlatformKeyDiversification::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node;
    node.put("Method", static_cast<unsigned int>(method_));
    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void GlobalPlatformKeyDiversification::unSerialize(boost::property_tree::ptree &node)
{
    const auto method = node.get_child("Method").get_value<unsigned int>();
    EXCEPTION_ASSERT_WITH_LOG(method <= KDF3, LibLogicalAccessException,
                              "Unknown diversification method.");
    method_ = static_cast<Method>(method);
}

std::string GlobalPlatformKeyDiversification::getDefaultXmlNodeName() const
{
    return "GlobalPlatformKeyDiversification";
}
}
