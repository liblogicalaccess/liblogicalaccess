#include <logicalaccess/plugins/cards/samav/samav2keystorage.hpp>
#include <logicalaccess/plugins/cards/samav/samtypes.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/key.hpp>
#include <algorithm>

namespace logicalaccess
{
SAMAV2KeyStorage::SAMAV2KeyStorage(const SAMKeyStorage &storage,
                                   std::shared_ptr<SAMChip> chip,
                                   unsigned char keyVersion)
    : SAMKeyStorage(storage), chip_(std::move(chip)), keyVersion_(keyVersion)
{
    EXCEPTION_ASSERT_WITH_LOG(chip_ && (chip_->getCardType() == "SAM_AV2" ||
                                      chip_->getCardType() == "SAM_AV3"),
                              LibLogicalAccessException, "SAM AV2/AV3 is required for AES operations.");
    commands_ = std::dynamic_pointer_cast<SAMCommands<KeyEntryAV2Information, SETAV2>>(
        chip_->getCommands());
    offlineCommands_ = std::dynamic_pointer_cast<SAMAV2Commands<KeyEntryAV2Information, SETAV2>>(
        chip_->getCommands());
    EXCEPTION_ASSERT_WITH_LOG(commands_ && offlineCommands_, LibLogicalAccessException,
                              "SAM does not provide AV2 offline commands.");
}

ByteVector SAMAV2KeyStorage::aesEncrypt(const ByteVector &data, const ByteVector &iv,
                                         std::shared_ptr<Key> key)
{
    return aesCrypt(data, iv, key, true);
}

ByteVector SAMAV2KeyStorage::aesDecrypt(const ByteVector &data, const ByteVector &iv,
                                         std::shared_ptr<Key> key)
{
    return aesCrypt(data, iv, key, false);
}

ByteVector SAMAV2KeyStorage::aesCrypt(const ByteVector &data, const ByteVector &iv,
                                       const std::shared_ptr<Key> &key, bool encrypt)
{
    EXCEPTION_ASSERT_WITH_LOG(key && key->getKeyStorage().get() == this &&
                              (key->getLength() == 16 || key->getLength() == 24 ||
                               key->getLength() == 32) &&
                              iv.size() == 16 && data.size() % 16 == 0,
                              LibLogicalAccessException, "Invalid SAM AES key, IV or data length.");
    if (data.empty())
        return {};

    std::lock_guard<std::mutex> lock(offlineCommands_->offlineCryptoMutex());
    offlineCommands_->activateOfflineKey(getKeySlot(), keyVersion_, {});
    ByteVector result;
    result.reserve(data.size());
    ByteVector currentIV = iv;
    for (size_t offset = 0; offset < data.size(); offset += sam::MAX_SECURE_APDU_DATA_SIZE)
    {
        const auto count = (std::min)(data.size() - offset, sam::MAX_SECURE_APDU_DATA_SIZE);
        const ByteVector chunk(data.begin() + offset, data.begin() + offset + count);
        commands_->loadInitVector(currentIV);
        const ByteVector transformed = encrypt ? offlineCommands_->encipherOfflineData(chunk)
                                               : offlineCommands_->decipherOfflineData(chunk);
        EXCEPTION_ASSERT_WITH_LOG(transformed.size() == chunk.size(), LibLogicalAccessException,
                                  "Invalid SAM offline AES response length.");
        const auto &ciphertext = encrypt ? transformed : chunk;
        currentIV.assign(ciphertext.end() - 16, ciphertext.end());
        result.insert(result.end(), transformed.begin(), transformed.end());
    }
    return result;
}
}
