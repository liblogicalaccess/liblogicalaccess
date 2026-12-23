#pragma once

#include <logicalaccess/plugins/cards/epass/epasssecurityobject.hpp>
#include <logicalaccess/plugins/cards/epass/utils.hpp>
#include <logicalaccess/services/identity/identity_service.hpp>

namespace logicalaccess
{
#define IDENTITY_CARDSERVICE_EPASS "EPassIdentity"

class EPassChip;
class EPassCommands;
class EPassAccessInfo;
class LLA_CARDS_EPASS_API EPassIdentityCardService : public IdentityCardService
{
  public:
    explicit EPassIdentityCardService(const std::shared_ptr<Chip> &chip);

    std::chrono::system_clock::time_point getTime(MetaData what) override;
    std::string getString(MetaData what) override;
    ByteVector getData(MetaData what) override;

    std::string getCSType() override
    {
        return IDENTITY_CARDSERVICE_EPASS;
    }
    int verifyCertificate(ByteVector derCert, ByteVector x509Cert);
    int verifyCertificate(ByteVector x509Cert);
    int verifyCertificateWithMasterList(std::string matserlistPath);
    int verifyCertificateWithMasterList(ByteVector derCert, std::string path);

    /**
     * Perform the Passive Authentication: check that the data of the document is genuine
     * and unaltered (ICAO Doc 9303-11, 5.1).
     *
     * The chip is then checked with the Chip Authentication or the Active Authentication,
     * if the document supports one of them, in order to detect the copies.
     *
     * Otherwise, the PACE Chip Authentication Mapping is used. It proves that the chip is
     * genuine, but nothing links its key to the data groups: contrary to the other
     * protocols, it does not detect that the data comes from another genuine document.
     *
     * Afterwards, this service object returns the data that has been verified. Get the
     * data from the same object, as another one would read the chip again. Data obtained
     * before this call has not been verified.
     *
     * @param cscaCertificates The trusted CSCA certificates, DER or PEM encoded.
     * @param crls The optional certificate revocation lists, DER encoded.
     */
    EPassPassiveAuthenticationResult
    verifyDocument(const std::vector<ByteVector> &cscaCertificates,
                   const std::vector<ByteVector> &crls = {});

    /**
     * Same as verifyDocument(), with the CSCA certificates of a master list. The signature
     * of the master list is not verified: the file has to come from a trusted source.
     */
    EPassPassiveAuthenticationResult
    verifyDocumentWithMasterList(const std::string &masterlistPath,
                                 const std::vector<ByteVector> &crls = {});

    ByteVector getCertificate();
    static std::vector<ByteVector> getCSCACertificatesFromMasterlist(std::string path);
    static ByteVector binaryTo64Certificate(ByteVector derCert);
    static std::vector<ByteVector> extractCertificatesFromMasterList(const ByteVector &bytes);
    std::string getExpiryDate();
    bool isExpired();
  protected:
    std::shared_ptr<EPassChip> getEPassChip() const;

    /**
     * Return an EPassAccessInfo or throws.
     */
    std::shared_ptr<EPassAccessInfo> getEPassAccessInfo() const;

    /**
     * Will be copied from cache is available.
     * It's lightweight to copy.
     */
    EPassDG1 getDG1();
    std::string getName();
    ByteVector getPicture();

    /**
     * Authenticate to the document.
     */
    std::shared_ptr<EPassCommands> openSession();

    /**
     * Check that the chip knows the private key of EF.DG14 or EF.DG15. The files are
     * empty if they are absent.
     */
    void verifyChip(const ByteVector &dg14, const ByteVector &dg15,
                    EPassPassiveAuthenticationResult &result);

    /**
     * Check the PACE Chip Authentication Mapping, if it was used to open the session, and
     * the content of EF.CardAccess, thanks to EF.CardSecurity.
     */
    void verifyChipMapping(const std::vector<ByteVector> &cscaCertificates,
                           const std::vector<ByteVector> &crls,
                           EPassPassiveAuthenticationResult &result);

    std::unique_ptr<EPassDG1> dg1_cache_;

    /**
     * Only set by the Passive Authentication.
     */
    std::unique_ptr<EPassDG2> dg2_cache_;
};
}
