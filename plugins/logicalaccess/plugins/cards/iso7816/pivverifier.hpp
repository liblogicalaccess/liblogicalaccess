/**
 * \file pivverifier.hpp
 * \brief Optional checks that a PIV card, or a card sharing its data such as TWIC, is genuine.
 */

#ifndef LOGICALACCESS_PIVVERIFIER_HPP
#define LOGICALACCESS_PIVVERIFIER_HPP

#include <logicalaccess/plugins/cards/iso7816/lla_cards_iso7816_api.hpp>
#include <logicalaccess/plugins/cards/iso7816/pivdataobject.hpp>

#include <chrono>
#include <memory>
#include <vector>

namespace logicalaccess
{
/**
 * \brief A challenge for the card authentication key, which proves that the card is not a copy.
 */
class LLA_CARDS_ISO7816_API PIVCardChallenge
{
  public:
    ~PIVCardChallenge();

    PIVCardChallenge(const PIVCardChallenge &) = delete;
    PIVCardChallenge &operator=(const PIVCardChallenge &) = delete;

    /**
     * \brief Get the algorithm identifier for GENERAL AUTHENTICATE, see NIST SP 800-78.
     */
    uint8_t getAlgorithm() const;

    /**
     * \brief Get the data that the card has to sign, already padded for RSA keys.
     */
    ByteVector getData() const;

    /**
     * \brief Check the answer of the card.
     */
    bool verify(const ByteVector &signature) const;

  private:
    friend class PIVVerifier;
    PIVCardChallenge();

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

/**
 * \brief Check the data objects of a card with the certificates of trusted authorities.
 *
 * Certificate revocation is not checked. PIV-I cards are not supported: they have other
 * certificate usages, and are identified by their GUID instead of their FASC-N.
 */
class LLA_CARDS_ISO7816_API PIVVerifier
{
  public:
    /**
     * \param trustedCertificates The certificates of the authorities which directly issue
     * the certificates of the cards, DER or PEM encoded, one per item.
     * \param now The time to use for the validity periods.
     * \throws LibLogicalAccessException if a certificate cannot be read.
     */
    explicit PIVVerifier(
        const std::vector<ByteVector> &trustedCertificates,
        std::chrono::system_clock::time_point now = std::chrono::system_clock::now());

    ~PIVVerifier();

    PIVVerifier(const PIVVerifier &) = delete;
    PIVVerifier &operator=(const PIVVerifier &) = delete;

    /**
     * \brief Check that a CHUID is signed by a trusted issuer.
     *
     * This does not check its expiration date, nor that the card is not a copy.
     * \throws LibLogicalAccessException with the reason if it is not.
     */
    void verifyCHUID(const PIVDataObject &chuid) const;

    /**
     * \brief Whether the expiration date of a CHUID has passed. The card is valid that day (UTC).
     */
    bool isExpired(const PIVDataObject &chuid) const;

    /**
     * \brief Check the card authentication certificate, and prepare a challenge for its key.
     * \param certificate The card authentication certificate object.
     * \param chuid The CHUID of the same card: both must have the same FASC-N.
     * \throws LibLogicalAccessException with the reason if the certificate is not trusted.
     */
    std::unique_ptr<PIVCardChallenge> createChallenge(const PIVDataObject &certificate,
                                                      const PIVDataObject &chuid) const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}

#endif /* LOGICALACCESS_PIVVERIFIER_HPP */
