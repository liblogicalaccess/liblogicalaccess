/**
 * \file globalplatformreceipt.hpp
 * \brief Proof that a GlobalPlatform card did an operation.
 */

#ifndef LOGICALACCESS_GLOBALPLATFORMRECEIPT_HPP
#define LOGICALACCESS_GLOBALPLATFORMRECEIPT_HPP

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/cards/globalplatform/lla_cards_globalplatform_api.hpp>

namespace logicalaccess
{
class GlobalPlatformKey;

/**
 * \brief What a card can answer to an operation with a token. It is for the issuer, that
 * has the key to check it. Many cards don't give any.
 */
struct LLA_CARDS_GLOBALPLATFORM_API GlobalPlatformReceipt
{
    ByteVector signature; /**< Empty if there is no receipt */

    /**
     * \brief The number of receipts that the card had given. It never decreases: keep the
     * last one, to refuse an old receipt.
     */
    unsigned short counter = 0;

    /**
     * \brief What identifies the card: usually its issuer identification number, then its
     * image number.
     */
    ByteVector cardData;

    /**
     * \brief What is signed: the values above, and what was loaded, installed or deleted.
     */
    ByteVector signedData;

    bool isPresent() const
    {
        return !signature.empty();
    }

    /**
     * \brief Whether the receipt is the one of a card that has this AES key. False if
     * there is no receipt.
     */
    bool verify(const std::shared_ptr<GlobalPlatformKey> &key) const;

    /**
     * \brief Whether the receipt is the one of a card that has the private key of this
     * P-256 public key. False if there is no receipt.
     * \param publicKey 65 bytes: 04, x and y.
     */
    bool verify(const ByteVector &publicKey) const;
};
}

#endif /* LOGICALACCESS_GLOBALPLATFORMRECEIPT_HPP */
