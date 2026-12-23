//
// Created by xaqq on 9/11/15.
//

#include <logicalaccess/plugins/crypto/aes_helper.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/crypto/lla_random.hpp>
#include <logicalaccess/plugins/cards/mifareplus/MifarePlusSL3Auth.hpp>
#include <logicalaccess/plugins/cards/mifareplus/mifarepluschip.hpp>
#include <algorithm>
#include <logicalaccess/plugins/crypto/cmac.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/cards/readercardadapter.hpp>

using namespace logicalaccess;

namespace
{
const uint8_t STATUS_OK = 0x90;

void append(ByteVector &buffer, uint16_t value)
{
    buffer.push_back(value & 0xFF);
    buffer.push_back(value >> 8);
}

/// Five bytes of both randoms, then five other bytes of them combined, then a constant.
ByteVector sessionKeyBase(const ByteVector &rnd_a, const ByteVector &rnd_b, size_t plain,
                          size_t combined, uint8_t constant)
{
    ByteVector base(rnd_a.begin() + plain, rnd_a.begin() + plain + 5);
    base.insert(base.end(), rnd_b.begin() + plain, rnd_b.begin() + plain + 5);
    for (size_t i = 0; i < 5; ++i)
        base.push_back(rnd_a[combined + i] ^ rnd_b[combined + i]);
    base.push_back(constant);
    return base;
}
}

MifarePlusSL3Auth::MifarePlusSL3Auth(std::shared_ptr<ReaderCardAdapter> rca)
    : rca_(rca)
    , authenticated_(false)
    , write_counter_(0)
    , read_counter_(0)
{
}

void MifarePlusSL3Auth::invalidate()
{
    authenticated_ = false;
}

ByteVector MifarePlusSL3Auth::extractPayload(const ByteVector &answer,
                                             size_t payload_size)
{
    EXCEPTION_ASSERT_WITH_LOG(!answer.empty() && answer[0] == STATUS_OK, CardException,
                              "The MifarePlus card returned an error.");
    const size_t size = 1 + payload_size;
    const bool hasStatusWord = answer.size() == size + 2 && answer[size] == 0x90 &&
                               answer[size + 1] == 0x00;
    EXCEPTION_ASSERT_WITH_LOG(answer.size() == size || hasStatusWord,
                              LibLogicalAccessException,
                              "Unexpected length of the MifarePlus answer.");
    return ByteVector(answer.begin() + 1, answer.begin() + size);
}

bool MifarePlusSL3Auth::firstAuthenticate(int sector, std::shared_ptr<AES128Key> key,
                                          MifareKeyType type)
{
    return authenticate(MifarePlusChip::key_number_from_sector(sector, type), key, true);
}

bool MifarePlusSL3Auth::followingAuthenticate(int sector, std::shared_ptr<AES128Key> key,
                                              MifareKeyType type)
{
    EXCEPTION_ASSERT_WITH_LOG(authenticated_, LibLogicalAccessException,
                              "A following authentication needs a session.");
    return authenticate(MifarePlusChip::key_number_from_sector(sector, type), key, false);
}

bool MifarePlusSL3Auth::authenticate(uint16_t key_number, std::shared_ptr<AES128Key> key,
                                     bool first)
{
    EXCEPTION_ASSERT_WITH_LOG(key && key->getData().size() == AES128_KEY_SIZE,
                              std::invalid_argument, "An AES key is required.");

    // Whatever goes wrong from here, the previous session is over.
    authenticated_ = false;
    aes_key_       = key->getData();

    // An empty vector stands for a null one.
    const ByteVector command_iv = first ? ByteVector() : commandIV();
    const ByteVector answer_iv  = first ? ByteVector() : answerIV();

    ByteVector command = {static_cast<uint8_t>(first ? 0x70 : 0x76)};
    append(command, key_number);
    if (first)
    {
        // One byte of capabilities, all zero: secure messaging of the first generation.
        command.push_back(0x01);
        command.push_back(0x00);
    }
    rnd_b_ = AESHelper::AESDecrypt(extractPayload(rca_->sendCommand(command), 16),
                                   aes_key_, answer_iv);
    rnd_a_ = RandomHelper::bytes(16);

    ByteVector data = rnd_a_;
    data.insert(data.end(), rnd_b_.begin() + 1, rnd_b_.end());
    data.push_back(rnd_b_[0]);
    data = AESHelper::AESEncrypt(data, aes_key_, command_iv);

    command = {0x72};
    command.insert(command.end(), data.begin(), data.end());

    // First: transaction identifier (4) | RndA' (16) | capabilities (6 + 6).
    // Following: RndA' (16).
    const size_t rnd_a_offset = first ? 4 : 0;
    data = AESHelper::AESDecrypt(
        extractPayload(rca_->sendCommand(command), first ? 32 : 16), aes_key_, answer_iv);

    ByteVector rnd_a_card(data.begin() + rnd_a_offset, data.begin() + rnd_a_offset + 16);
    std::rotate(rnd_a_card.rbegin(), rnd_a_card.rbegin() + 1, rnd_a_card.rend());
    if (rnd_a_card != rnd_a_)
    {
        LOG(ERRORS) << "RNDA doesn't match. AES authentication failed.";
        return false;
    }

    if (first)
    {
        trans_id_.assign(data.begin(), data.begin() + 4);
        read_counter_  = 0;
        write_counter_ = 0;
    }
    authenticated_ = true;
    LOG(INFOS) << "AES Auth Success.";
    return true;
}

ByteVector MifarePlusSL3Auth::deriveKEnc()
{
    EXCEPTION_ASSERT_WITH_LOG(authenticated_, LibLogicalAccessException,
                              "Not authenticated.");
    return AESHelper::AESEncrypt(sessionKeyBase(rnd_a_, rnd_b_, 11, 4, 0x11), aes_key_,
                                 {});
}

ByteVector MifarePlusSL3Auth::deriveKMac()
{
    EXCEPTION_ASSERT_WITH_LOG(authenticated_, LibLogicalAccessException,
                              "Not authenticated.");
    return AESHelper::AESEncrypt(sessionKeyBase(rnd_a_, rnd_b_, 7, 0, 0x22), aes_key_, {});
}

ByteVector MifarePlusSL3Auth::computeMac(uint8_t code, uint16_t counter,
                                         const ByteVector &payload)
{
    ByteVector input = {code};
    append(input, counter);
    input.insert(input.end(), trans_id_.begin(), trans_id_.end());
    input.insert(input.end(), payload.begin(), payload.end());

    // Every other byte of the CMAC is sent.
    const ByteVector cmac = openssl::CMACCrypto::cmac(deriveKMac(), "aes", input);
    ByteVector mac;
    for (size_t i = 1; i < cmac.size(); i += 2)
        mac.push_back(cmac[i]);
    return mac;
}

ByteVector MifarePlusSL3Auth::computeWriteMac(uint8_t command_code, uint16_t block_number,
                                              const ByteVector &data)
{
    ByteVector payload;
    append(payload, block_number);
    payload.insert(payload.end(), data.begin(), data.end());
    return computeMac(command_code, write_counter_, payload);
}

ByteVector MifarePlusSL3Auth::computeReadMac(uint8_t command_code, uint16_t block_number,
                                             uint8_t block_count)
{
    ByteVector payload;
    append(payload, block_number);
    payload.push_back(block_count);
    return computeMac(command_code, read_counter_, payload);
}

ByteVector MifarePlusSL3Auth::computeWriteAnswerMac(uint8_t status)
{
    return computeMac(status, write_counter_, {});
}

ByteVector MifarePlusSL3Auth::computeReadAnswerMac(uint8_t status, uint16_t block_number,
                                                   uint8_t block_count,
                                                   const ByteVector &data)
{
    ByteVector payload;
    append(payload, block_number);
    payload.push_back(block_count);
    payload.insert(payload.end(), data.begin(), data.end());
    return computeMac(status, read_counter_, payload);
}

ByteVector MifarePlusSL3Auth::commandIV() const
{
    ByteVector iv = trans_id_;
    for (int i = 0; i < 3; ++i)
    {
        append(iv, read_counter_);
        append(iv, write_counter_);
    }
    return iv;
}

ByteVector MifarePlusSL3Auth::answerIV() const
{
    ByteVector iv;
    for (int i = 0; i < 3; ++i)
    {
        append(iv, read_counter_);
        append(iv, write_counter_);
    }
    iv.insert(iv.end(), trans_id_.begin(), trans_id_.end());
    return iv;
}

ByteVector MifarePlusSL3Auth::cipherWriteData(const ByteVector &in)
{
    return AESHelper::AESEncrypt(in, deriveKEnc(), commandIV());
}

ByteVector MifarePlusSL3Auth::decipherReadData(const ByteVector &in)
{
    return AESHelper::AESDecrypt(in, deriveKEnc(), answerIV());
}
