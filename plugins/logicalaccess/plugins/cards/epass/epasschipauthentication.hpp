#pragma once

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/cards/epass/lla_cards_epass_api.hpp>

#include <memory>
#include <string>

namespace logicalaccess
{
/**
 * Terminal side cryptography of the Chip Authentication protocol (ICAO Doc 9303-11, 6.2).
 *
 * The chip proves that it knows the private key of its EF.DG14 file by using the new
 * session keys. EF.DG14 itself has to be checked by the Passive Authentication.
 */
class LLA_CARDS_EPASS_API EPassChipAuthentication
{
  public:
    /**
     * Prepare the strongest protocol of EF.DG14, with a new ephemeral key.
     *
     * @return nullptr if there is no supported protocol.
     */
    static std::unique_ptr<EPassChipAuthentication> create(const ByteVector &dg14);

    ~EPassChipAuthentication();

    EPassChipAuthentication(const EPassChipAuthentication &) = delete;
    EPassChipAuthentication &operator=(const EPassChipAuthentication &) = delete;

    /**
     * The encoded protocol object identifier, without tag and length.
     */
    ByteVector get_oid() const;

    /**
     * The identifier of the private key of the chip, or empty if there is a single one.
     */
    ByteVector get_key_id() const;

    /**
     * The public key to send to the chip.
     */
    ByteVector get_ephemeral_key() const;

    /**
     * "aes" or "3des".
     */
    std::string get_cipher() const;
    ByteVector get_session_enc_key() const;
    ByteVector get_session_mac_key() const;

  private:
    EPassChipAuthentication();

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

/**
 * Terminal side cryptography of the Active Authentication protocol
 * (ICAO Doc 9303-11, 6.1): the chip signs a random challenge with the private key of its
 * EF.DG15 file. EF.DG15 itself has to be checked by the Passive Authentication.
 */
class LLA_CARDS_EPASS_API EPassActiveAuthentication
{
  public:
    /**
     * @return nullptr if the public key of EF.DG15 is not supported.
     */
    static std::unique_ptr<EPassActiveAuthentication> create(const ByteVector &dg15);

    ~EPassActiveAuthentication();

    EPassActiveAuthentication(const EPassActiveAuthentication &) = delete;
    EPassActiveAuthentication &operator=(const EPassActiveAuthentication &) = delete;

    /**
     * The length of the signature, in bytes.
     */
    size_t get_signature_size() const;

    bool verify(const ByteVector &challenge, const ByteVector &signature) const;

  private:
    EPassActiveAuthentication();

    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
