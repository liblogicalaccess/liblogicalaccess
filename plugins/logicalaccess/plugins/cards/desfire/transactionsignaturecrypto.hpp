#pragma once

#include <openssl/types.h>

#include <logicalaccess/plugins/cards/desfire/transactioncommon.hpp>
#include <logicalaccess/plugins/cards/desfire/transactionmacinput.hpp>

namespace logicalaccess
{

/**
 * \brief Checks the transaction signatures of DUOX cards.
 */
class LLA_CARDS_DESFIRE_API DESFireTransactionSignatureCrypto
{
  public:
    using TransactionCounter        = TransactionManagement::TransactionCounter;
    using TransactionSignatureValue = TransactionManagement::TransactionSignatureValue;

    /**
     * \brief Check the signature of a transaction.
     * \param tmi The transaction input, see DESFireTransactionMACInput.
     * \param committedTMC The transaction counter returned by the card.
     * \param tsv The signature returned by the card.
     * \param publicKey The public key of the application.
     * \return Whether the signature is valid.
     */
    [[nodiscard]] static bool verifyTSV(const ByteVector &tmi, const TransactionCounter &committedTMC,
                          const TransactionSignatureValue &tsv, const EVP_PKEY *publicKey);
};

} // namespace logicalaccess