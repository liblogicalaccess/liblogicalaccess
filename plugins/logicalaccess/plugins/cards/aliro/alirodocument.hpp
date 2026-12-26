/**
 * \file alirodocument.hpp
 * \brief Signed documents of Aliro.
 */

#ifndef LOGICALACCESS_ALIRODOCUMENT_HPP
#define LOGICALACCESS_ALIRODOCUMENT_HPP

#include <logicalaccess/plugins/cards/aliro/aliroaccessdata.hpp>

#include <map>

namespace logicalaccess
{
/**
 * \brief The type of the documents that give access rights, and of the revocation ones.
 */
#define ALIRO_ACCESS_DOCUMENT "aliro-a"
#define ALIRO_REVOCATION_DOCUMENT "aliro-r"

/**
 * \brief Who may sign the documents. The public keys have 65 bytes.
 */
struct LLA_CARDS_ALIRO_API AliroTrustedIssuers
{
    std::vector<ByteVector> publicKeys;
    /// The authorities that give certificates to the issuers.
    std::vector<ByteVector> authorities;
};

/**
 * \brief A document of a phone. Nothing in it can be read before verify().
 */
class LLA_CARDS_ALIRO_API AliroDocument
{
  public:
    /**
     * \brief Read the documents sent by a phone. Throws if they are malformed.
     */
    static std::vector<AliroDocument> fromResponse(const ByteVector &response);

    std::string getType() const
    {
        return type_;
    }

    /**
     * \brief Verify the document. Throws if it can't be trusted.
     * \param issuers Who may sign it.
     * \param credentialPublicKey The public key of the credential, given by the
     * authentication. An access document of another credential is refused.
     * \param time The current time. Without a clock, a document that requires one is refused.
     * \param iteration The highest iteration seen in the documents of this issuer and type:
     * older ones are refused, with a tolerance for the access documents.
     */
    void verify(const AliroTrustedIssuers &issuers, const ByteVector &credentialPublicKey,
                const AliroTime &time = AliroTime::now(), uint64_t iteration = 0);

    bool isVerified() const
    {
        return verified_;
    }

    /**
     * \brief The iteration to keep if it is higher than the known one. 0 if there is none.
     */
    uint64_t getIteration() const;

    /**
     * \brief The public key that signed the document.
     */
    ByteVector getIssuerPublicKey() const;

    /**
     * \brief The elements by name, such as "floor1".
     */
    const std::map<std::string, CborValue> &getElements() const;

    /**
     * \brief Check if an element of an access document allows an action.
     */
    bool isAllowed(const std::string &element, AliroAction action,
                   const AliroTime &time = AliroTime::now()) const;

  private:
    void checkVerified() const;
    ByteVector findIssuer(const AliroTrustedIssuers &issuers, const CborValue &header,
                          int64_t signatureTime, const AliroTime &time) const;
    void readElements(const CborValue &signedDigests);

    std::string type_;
    bool verified_ = false;
    std::vector<CborValue> items_;     /**< Tagged elements */
    std::vector<CborValue> signature_; /**< The four parts of the COSE signature */
    std::map<std::string, CborValue> elements_;
    uint64_t iteration_ = 0;
    ByteVector issuerPublicKey_;
};
}

#endif /* LOGICALACCESS_ALIRODOCUMENT_HPP */
