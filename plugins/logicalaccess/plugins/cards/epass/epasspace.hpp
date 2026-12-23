#pragma once

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/cards/epass/lla_cards_epass_api.hpp>

#include <memory>
#include <string>
#include <vector>

namespace logicalaccess
{
/**
 * A PACEInfo entry of the EF.CardAccess file (ICAO Doc 9303-11, 9.2.1).
 */
struct LLA_CARDS_EPASS_API EPassPACEInfo
{
    /**
     * The encoded protocol object identifier, without tag and length.
     */
    ByteVector oid_;

    unsigned int version_ = 0;

    /**
     * The standardized domain parameters identifier, or -1 if absent.
     */
    int parameter_id_ = -1;
};

/**
 * Terminal side cryptography of the PACE protocol (ICAO Doc 9303-11, 4.4).
 *
 * Only ECDH with the Generic Mapping, over the standardized domain parameters, is
 * supported.
 *
 * The methods have to be called in the order of their declaration. The private keys are
 * randomly generated, unless specified for testing purpose.
 */
class LLA_CARDS_EPASS_API EPassPACE
{
  public:
    /**
     * The password references of the MSE:Set AT command.
     */
    enum PasswordType : unsigned char
    {
        PASSWORD_MRZ = 0x01,
        PASSWORD_CAN = 0x02
    };

    /**
     * Extract the PACEInfo entries from the content of EF.CardAccess.
     */
    static std::vector<EPassPACEInfo> parse_card_access(const ByteVector &raw);

    static bool is_supported(const EPassPACEInfo &info);

    /**
     * Get the OpenSSL identifier of a standardized elliptic curve (ICAO Doc 9303-11,
     * table 12), or 0 (NID_undef) if the identifier is not the one of a curve.
     */
    static int get_curve_nid(int parameter_id);

    /**
     * Get the strongest supported entry, or nullptr if there is none.
     */
    static std::shared_ptr<EPassPACEInfo>
    select_info(const std::vector<EPassPACEInfo> &infos);

    /**
     * Encode the passwords (ICAO Doc 9303-11, table 14).
     */
    static ByteVector encode_mrz(const std::string &mrz);
    static ByteVector encode_can(const std::string &can);

    /**
     * @param password The encoded password.
     */
    EPassPACE(const EPassPACEInfo &info, const ByteVector &password);
    ~EPassPACE();

    EPassPACE(const EPassPACE &) = delete;
    EPassPACE &operator=(const EPassPACE &) = delete;

    /**
     * Step 1: decrypt the nonce of the chip.
     */
    void set_encrypted_nonce(const ByteVector &encrypted_nonce);

    /**
     * Step 2: map the nonce to a new generator.
     * @return The mapping public key of the terminal.
     */
    ByteVector generate_mapping_key(const ByteVector &private_key = {});
    void map_nonce(const ByteVector &chip_public_key);

    /**
     * Step 3: agree on the session keys.
     * @return The ephemeral public key of the terminal.
     */
    ByteVector generate_ephemeral_key(const ByteVector &private_key = {});
    void agree(const ByteVector &chip_public_key);

    /**
     * Step 4: mutual authentication.
     */
    ByteVector get_token() const;
    bool verify_token(const ByteVector &chip_token) const;

    /**
     * The secure messaging cipher: "aes" or "3des".
     */
    std::string get_cipher() const;
    ByteVector get_session_enc_key() const;
    ByteVector get_session_mac_key() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
