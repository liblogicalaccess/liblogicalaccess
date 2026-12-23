#pragma once

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/cards/epass/lla_cards_epass_api.hpp>

#include <chrono>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace logicalaccess
{
/**
 * The result of the Passive Authentication of a document.
 */
struct LLA_CARDS_EPASS_API EPassPassiveAuthenticationResult
{
    /**
     * The Document Security Object is signed by the Document Signer certificate.
     */
    bool signature_valid_ = false;

    /**
     * The Document Signer certificate is currently valid, and issued by one of the
     * trusted CSCA certificates.
     */
    bool certificate_trusted_ = false;

    /**
     * A CRL of the issuer was available. If not, a revoked Document Signer certificate is
     * not detected.
     */
    bool revocation_checked_ = false;

    /**
     * The PACE parameters read from the unprotected EF.CardAccess file are the ones of
     * the signed EF.DG14 or EF.CardSecurity file. Always true if PACE was not used.
     */
    bool card_access_valid_ = false;

    /**
     * The numbers of the verified data groups, depending on whether they match the
     * Document Security Object.
     */
    std::vector<unsigned char> authentic_data_groups_;
    std::vector<unsigned char> altered_data_groups_;

    /**
     * Whether the chip has proved that it is not a copy, with the Chip Authentication, the
     * Active Authentication or the PACE Chip Authentication Mapping.
     */
    enum class ChipStatus
    {
        /**
         * The document does not support it, or not with a known algorithm.
         */
        NOT_VERIFIED,
        /**
         * The chip did not prove it although it should have. It may be a copy, but also
         * a communication issue, such as a reader without extended length support.
         */
        FAILED,
        GENUINE
    };
    ChipStatus chip_status_ = ChipStatus::NOT_VERIFIED;

    /**
     * The two letters country code of the Document Signer certificate. It should be
     * checked against the issuing state of the document, which is a three letters code.
     */
    std::string signer_country_;

    /**
     * The description of the failures.
     */
    std::vector<std::string> errors_;

    /**
     * Check that everything succeeded, including the data groups 1 and 2.
     *
     * This proves that the data is genuine, not that the chip is: it can be a copy.
     * See is_chip_genuine().
     */
    bool is_authentic() const;

    /**
     * Check that the data is authentic, and that the chip is not a copy.
     *
     * Not all the documents support it: check chip_status_ to know the reason.
     */
    bool is_chip_genuine() const;
};

/**
 * A file that is signed by a Document Signer.
 */
class LLA_CARDS_EPASS_API EPassSignedObject
{
  public:
    virtual ~EPassSignedObject();

    EPassSignedObject(const EPassSignedObject &) = delete;
    EPassSignedObject &operator=(const EPassSignedObject &) = delete;

    /**
     * Check the signature with the embedded Document Signer certificate.
     */
    bool verify_signature() const;

    /**
     * Check that the Document Signer certificate is issued by a trusted certificate.
     *
     * @param csca_certificates The trusted CSCA certificates, DER or PEM encoded.
     * @param crls The certificate revocation lists, DER encoded.
     * @param result Receives the outcome.
     * @param now The time to use for the validity of the certificates.
     */
    void verify_certificate(const std::vector<ByteVector> &csca_certificates,
                            const std::vector<ByteVector> &crls,
                            EPassPassiveAuthenticationResult &result,
                            std::chrono::system_clock::time_point now =
                                std::chrono::system_clock::now()) const;

  protected:
    /**
     * @param raw The signed message.
     * @param content_type The expected object identifier of the content.
     */
    EPassSignedObject(const ByteVector &raw, const std::string &content_type);

    ByteVector get_content() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

/**
 * The Document Security Object (EF.SOD): the signed hashes of the data groups.
 *
 * See ICAO Doc 9303-10, 4.6.2 and Doc 9303-11, 5.1.
 */
class LLA_CARDS_EPASS_API EPassSecurityObject : public EPassSignedObject
{
  public:
    /**
     * @param raw The content of EF.SOD, with or without the 0x77 tag.
     */
    explicit EPassSecurityObject(const ByteVector &raw);

    /**
     * The hashes of the data groups, by data group number.
     *
     * They cannot be trusted without checking the signature and the certificate.
     */
    const std::map<unsigned char, ByteVector> &get_hashes() const;

    /**
     * Check the hash of a data group.
     * @param raw The full content of the file.
     */
    bool verify_data_group(unsigned char number, const ByteVector &raw) const;

    /**
     * Check that the EF.DG14 file contains everything that EF.CardAccess announces.
     */
    static bool verify_card_access(const ByteVector &card_access, const ByteVector &dg14);

  private:
    int digest_ = 0; // OpenSSL identifier
    std::map<unsigned char, ByteVector> hashes_;
};

/**
 * The EF.CardSecurity file: the signed public keys of the PACE Chip Authentication Mapping.
 *
 * See ICAO Doc 9303-10, 3.11.4.
 */
class LLA_CARDS_EPASS_API EPassCardSecurity : public EPassSignedObject
{
  public:
    explicit EPassCardSecurity(const ByteVector &raw);

    /**
     * Get the elliptic curve point of a Chip Authentication public key, or an empty array
     * if it is absent.
     *
     * It cannot be trusted without checking the signature and the certificate.
     *
     * @param key_id The identifier of the domain parameters used by PACE.
     */
    ByteVector get_public_key(int key_id) const;

    /**
     * Check that the file contains everything that EF.CardAccess announces.
     */
    bool verify_card_access(const ByteVector &card_access) const;
};
}
