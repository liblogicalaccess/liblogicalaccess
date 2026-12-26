#pragma once

#include <logicalaccess/cardprobe.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightev1commands.hpp>
#include <logicalaccess/plugins/readers/pcsc/lla_readers_pcsc_api.hpp>

namespace logicalaccess
{
class LLA_READERS_PCSC_API PCSCCardProbe : public CardProbe
{
  public:
    struct DESFireVersionInfo
    {
        int hardwareType         = -1; ///< The product family, 0x01 for DESFire.
        int hardwareSubtype      = -1;
        int hardwareMajorVersion = -1;
        int hardwareStorageSize  = -1;
        int softwareMajorVersion = -1;
        ByteVector uid;
    };

    explicit PCSCCardProbe(ReaderUnit *ru);

    bool is_desfire(ByteVector *uid = nullptr) override;

    bool is_desfire_ev1(ByteVector *uid = nullptr) override;

    bool is_desfire_ev2(ByteVector *uid = nullptr) override;

    bool is_desfire_ev3(ByteVector *uid = nullptr) override;

    bool is_mifare_ultralight_c() override;

    /**
     * Read the version of a Mifare Ultralight EV1 or NTAG21x.
     *
     * Return false if the card has none or if the reader can't send the command.
     */
    bool get_mifare_ultralight_version(MifareUltralightVersion &version);

    /**
     * Look for the signature of the Mifare Plus S and X in the ATS of the card.
     *
     * A Mifare Classic has no ATS. Return false if the reader doesn't give it.
     */
    bool is_mifare_plus();

    /**
     * \brief Check if the card has a common Calypso application: "1TIC.", used by many
     * transport networks, or one of the Calypso Networks Association.
     */
    bool is_calypso();

    /**
     * \brief Check if a phone has the Aliro application.
     */
    bool is_aliro();

    bool maybe_mifare_classic() override;

    bool has_desfire_random_uid(ByteVector *uid) override;

    DESFireVersionInfo get_desfire_version();

    /// The card type for a version, empty if it isn't a known one.
    static std::string desfire_card_type(const DESFireVersionInfo &version);

  protected:
    void reset() const;

    /// Make the card usable again after a command that it refused.
    void reset_after_failure() const;

  private:
    DESFireVersionInfo probe_desfire_version();
};

} // namespace logicalaccess
