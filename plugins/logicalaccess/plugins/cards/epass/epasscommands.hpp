#pragma once

#include <logicalaccess/plugins/cards/epass/epasschipauthentication.hpp>
#include <logicalaccess/plugins/cards/epass/epasscrypto.hpp>
#include <logicalaccess/plugins/cards/epass/epasspace.hpp>
#include <logicalaccess/plugins/cards/epass/utils.hpp>
#include <logicalaccess/plugins/cards/iso7816/iso7816commands.hpp>

namespace logicalaccess
{
#define CMD_EPASS "EPass"

class LLA_CARDS_EPASS_API EPassCommands : public Commands
{
  public:
    EPassCommands();

    explicit EPassCommands(std::string ct);

    void setReaderCardAdapter(std::shared_ptr<ReaderCardAdapter> adapter) override;

    bool selectApplication(const ByteVector &app_id);

    bool selectIssuerApplication();

    /**
     * Open a secure messaging session, and select the issuer application.
     *
     * PACE is used if the chip supports it, otherwise Basic Access Control is. Do not
     * select the issuer application first: a chip may refuse it before PACE.
     *
     * @param mrz The full MRZ, or its second line for TD2 and TD3 documents.
     * @param can The Card Access Number, used by PACE if there is no MRZ.
     */
    bool authenticate(const std::string &mrz, const std::string &can = "");

    /**
     * Read the EF.CardAccess file, that describes the PACE support. This file is only
     * present on chips that support PACE.
     */
    ByteVector readCardAccess() const;

    /**
     * Read the EF.CardSecurity file, which is present on the chips that support the PACE
     * Chip Authentication Mapping. The issuer application is selected again afterwards.
     */
    ByteVector readCardSecurity();

    /**
     * Get the PACE protocol that opened the session if it used the Chip Authentication
     * Mapping, or nullptr. key_id receives the identifier of the key of the chip.
     */
    std::shared_ptr<const EPassPACE> getChipAuthenticationMapping(int &key_id) const;

    /**
     * Get the content of the EF.CardAccess file that was used to open the current session.
     * It is empty if the session does not use PACE.
     */
    ByteVector getSessionCardAccess() const;

    /**
     * Read the full content of a data group.
     * @param number The data group number, from 1 to 16.
     */
    ByteVector readDataGroup(unsigned char number) const;

    /**
     * Retrieve the content of the EF.COM file.
     *
     * This is a necessary step because it enumerates the others files
     * present on the chip.
     */
    EPassEFCOM readEFCOM() const;

    /**
     * Fully read the current file.
     * @param size_bytes Is the number of bytes used to encode the size of the file,
     *        it will generally be 0 or 1.
     * @param size_offset The offset at which the bytes representing the data size
     * starts,
     *        this is generally 1-3, depending on the tag length.
     */
    ByteVector readEF(uint8_t size_bytes, uint8_t size_offset) const;

    /**
     * Extract information from Data Group 1.
     *
     * @note Data Group 1 contains the various data available on the MRZ.
     */
    EPassDG1 readDG1() const;

    /**
     * Retrieve the content of the Data Group 2 and present it
     * throughout a usable object.
     *
     * @note Data Group 2 contains facial biometric.
     */
    EPassDG2 readDG2();

    /**
     * Read the content of SOD, the area that contains hash value
     * for the rest of the EPassport. It allows for verifying the integrity
     * of the chip's content.
     */
    ByteVector readSOD() const;

    /**
     * Perform the Chip Authentication, and continue with the new session keys.
     *
     * An exception is thrown if the chip does not prove that it knows its private key.
     */
    void authenticateChip(const EPassChipAuthentication &authentication);

    /**
     * Get the signature of a challenge, for the Active Authentication.
     * @param challenge 8 random bytes.
     * @param signature_size The length of the expected signature.
     */
    ByteVector signChallenge(const ByteVector &challenge, size_t signature_size) const;

	virtual std::shared_ptr<ISO7816Commands> getISO7816Commands() const = 0;

  private:
    /**
     * Select and fully read a file that contains a single data object, with a tag of one
     * byte.
     */
    ByteVector readFile(const ByteVector &file_id) const;

    /**
     * Read `length` more bytes of the current file, following the ones in `ef_raw`.
     */
    void readRemaining(ByteVector &ef_raw, size_t length) const;

    /**
     * Perform Basic Access Control.
     */
    bool authenticateBAC(const std::string &mrz);

    /**
     * Get the PACE entries supported by the chip. It is empty if PACE is not available.
     */
    std::vector<EPassPACEInfo> readPACEInfos(bool had_session);

    /**
     * Perform PACE, and select the issuer application.
     */
    void authenticatePACE(const std::vector<EPassPACEInfo> &infos, const std::string &mrz,
                          const std::string &can);

    /**
     * Send a command through secure messaging, with extended length only if it is needed.
     * @param response_size The length of the expected data, or 0 if there is none.
     */
    ByteVector sendSecured(unsigned char ins, unsigned char p1, unsigned char p2,
                           const ByteVector &data, size_t response_size) const;

    /**
     * Send a GENERAL AUTHENTICATE command, and get the data objects of the response.
     */
    std::vector<TLVPtr> paceStep(unsigned char command_tag, const ByteVector &data,
                                 bool last = false) const;

    /**
     * The identifier of the currently selected application.
     *
     * This is a part of a hack. We ignore selectApplication if
     * the we already have selected the one we want. Somehow,
     * on some passport, this cause a failure.
     */
    ByteVector current_app_;

    ByteVector card_access_;

    std::shared_ptr<EPassPACE> chip_mapping_;
    int chip_key_id_ = -1;

    std::shared_ptr<EPassCrypto> crypto_;
};
}
