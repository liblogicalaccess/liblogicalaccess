#pragma once

#include <logicalaccess/cards/samkeystorage.hpp>
#include <logicalaccess/cards/samchip.hpp>
#include <logicalaccess/plugins/cards/samav/lla_cards_samav_api.hpp>
#include <logicalaccess/plugins/cards/samav/samcommands.hpp>
#include <logicalaccess/plugins/cards/samav/samav2commands.hpp>

namespace logicalaccess
{
/**
 * Runtime binding of a SAM key description to an AV2/AV3 command context.
 * The key version selects the SAM key independently of the Key object's type;
 * it must match any version specified by the caller's card-specific key.
 * Each operation activates the offline key and loads the IV, changing SAM state.
 * The SAM must be configured to use the loaded IV for offline operations.
 * The caller must prevent other SAM command sequences from interleaving with
 * these operations. Calls through this adapter sharing commands are serialized.
 * The live SAM context is not serialized.
 */
class LLA_CARDS_SAMAV_API SAMAV2KeyStorage : public SAMKeyStorage
{
  public:
    SAMAV2KeyStorage(const SAMKeyStorage &storage, std::shared_ptr<SAMChip> chip,
                     unsigned char keyVersion);

    bool supportsAES() const override { return true; }
    bool needsContext() const override { return false; }
    ByteVector aesEncrypt(const ByteVector &data, const ByteVector &iv,
                          std::shared_ptr<Key> key) override;
    ByteVector aesDecrypt(const ByteVector &data, const ByteVector &iv,
                          std::shared_ptr<Key> key) override;

  private:
    ByteVector aesCrypt(const ByteVector &data, const ByteVector &iv,
                        const std::shared_ptr<Key> &key, bool encrypt);

    std::shared_ptr<SAMChip> chip_;
    std::shared_ptr<SAMCommands<KeyEntryAV2Information, SETAV2>> commands_;
    std::shared_ptr<SAMAV2Commands<KeyEntryAV2Information, SETAV2>> offlineCommands_;
    unsigned char keyVersion_;
};
}
