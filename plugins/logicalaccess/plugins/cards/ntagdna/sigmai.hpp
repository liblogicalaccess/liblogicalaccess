/**
 * \file sigmai.hpp
 * \brief The SIGMA-I mutual authentication with certificates of the NTAG X DNA.
 */

#ifndef LOGICALACCESS_SIGMAI_HPP
#define LOGICALACCESS_SIGMAI_HPP

#include <vector>

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/cards/duox/duoxecc.hpp>

namespace logicalaccess
{
/**
 * \brief Who the reader is, and which cards it trusts.
 */
struct LLA_CARDS_DESFIRE_API SigmaIParameters
{
    /** \brief The curve of the private key, also used for the temporary keys. */
    CurveID curve = CurveID::NIST_P256;
    /** \brief The private key of the reader, 32 bytes. */
    ByteVector privateKey;
    /**
     * \brief The certificates of the reader (X.509, DER): its own one, then the one that signed
     * it, and so on. The root one, that the card knows, is not needed. 3 at most.
     */
    std::vector<ByteVector> certificates;
    /** \brief The certificates (X.509, DER) that sign the ones of the trusted cards. */
    std::vector<ByteVector> trustedCertificates;
    /** \brief The certificate repository of the card to use. */
    unsigned char certificateRepository = 0;
};

/**
 * \brief The part of the reader in the authentication, which it starts. It doesn't send anything
 * itself.
 *
 * The card proves who it is first. The certificate of the reader is only sent to a card that is
 * trusted.
 *
 * The session keys are AES-128 ones. The card also accepts AES-256, not supported here.
 */
class LLA_CARDS_DESFIRE_API SigmaIHandshake
{
  public:
    explicit SigmaIHandshake(const SigmaIParameters &parameters);
    ~SigmaIHandshake();

    SigmaIHandshake(const SigmaIHandshake &)            = delete;
    SigmaIHandshake &operator=(const SigmaIHandshake &) = delete;

    /**
     * \brief Get the next message to send.
     * \param answer The answer to the last message, empty for the first call.
     * \return The message, empty once the authentication is successful.
     * \throw LibLogicalAccessException if the card is not trusted, or its answer not valid. The
     * authentication must then be started again, with another object.
     */
    ByteVector next(const ByteVector &answer);

    /**
     * \brief Get the keys of the secure messaging, once the authentication is successful.
     */
    const SessionKeys &getSessionKeys() const;

    /**
     * \brief Get the certificate of the card, once the authentication is successful.
     */
    const ByteVector &getCardCertificate() const;

  private:
    enum class State
    {
        Start,
        WaitCardProof,
        WaitCardCertificate,
        WaitResult,
        Done,
        Failed
    };

    ByteVector start();
    ByteVector processCardProof(const ByteVector &answer);
    ByteVector processCardCertificate(const ByteVector &answer);
    ByteVector processResult(const ByteVector &answer);

    ByteVector requestCertificate();
    ByteVector createReaderProof();

    void deriveKeys(const ByteVector &sharedSecret, const ByteVector &cardPublicKey);
    ByteVector createSignedData(unsigned char prefix, const ByteVector &firstKey,
                                const ByteVector &secondKey, const ByteVector &hash) const;
    void verifyCardProof() const;
    bool isCardTrusted() const;

    ByteVector crypt(const ByteVector &data, bool encrypt);

    SigmaIParameters d_parameters;
    State d_state = State::Start;
    ECKeyPair d_ephemeral;
    ByteVector d_readerPublicKey; // x then y
    ByteVector d_cardPublicKey;   // x then y
    ByteVector d_encryptionKey;
    ByteVector d_macKey;
    ByteVector d_nonce;
    ByteVector d_cardProof;
    std::vector<ByteVector> d_cardCertificates;
    unsigned int d_requestCount = 0;
    SessionKeys d_sessionKeys;
};
}

#endif /* LOGICALACCESS_SIGMAI_HPP */
