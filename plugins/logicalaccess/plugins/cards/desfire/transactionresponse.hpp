/**
 * \file transactionresponse.hpp
 * \brief Decoding of DESFire EV2 / EV3 / DUOX Transaction Management card responses.
 *
 * Pure functions, independent of any reader or card session, so they can be unit tested.
 */

#pragma once

#include <logicalaccess/plugins/cards/desfire/desfireev2commands.hpp>

#include <cstdint>

namespace logicalaccess
{
namespace TransactionManagement
{

/**
 * \brief Decodes a Transaction MAC Counter (TMC), transmitted least significant byte first.
 */
LLA_CARDS_DESFIRE_API std::uint32_t decodeTransactionCounter(const TransactionCounter &tmc) noexcept;

/**
 * \brief Decodes TMC || TMV, as stored in a Transaction MAC file or returned by CommitTransaction.
 *
 * \throws LibLogicalAccessException If the data is not exactly TMAC_SIZE bytes long.
 */
LLA_CARDS_DESFIRE_API TransactionMACFileData decodeTransactionMAC(const ByteVector &data);

/**
 * \brief Decodes TMC || TSV, as returned by a DUOX CommitTransaction with Transaction Signature.
 *
 * \throws LibLogicalAccessException If the data is not exactly TSIG_SIZE bytes long.
 */
LLA_CARDS_DESFIRE_API TransactionSignatureFileData decodeTransactionSignature(const ByteVector &data);

/**
 * \brief Decodes the response data of a successful CommitTransaction.
 *
 * \param data Response data, status word excluded.
 * \param credentialRequested Whether CommitTransaction asked the card to return the transaction credential.
 * \param signatureAllowed Whether the card may answer with TMC || TSV (DUOX Transaction Signature),
 *                         in addition to TMC || TMV.
 * \return NoCredential when none was requested, otherwise the decoded MAC or Signature.
 *
 * \throws LibLogicalAccessException If the data doesn't match what was requested.
 */
LLA_CARDS_DESFIRE_API CommitTransactionResult decodeCommitTransactionResponse(const ByteVector &data,
                                                                               bool credentialRequested,
                                                                               bool signatureAllowed);

} // namespace TransactionManagement
} // namespace logicalaccess
