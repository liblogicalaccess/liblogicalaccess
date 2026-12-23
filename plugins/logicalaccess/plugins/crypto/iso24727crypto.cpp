#include <logicalaccess/plugins/crypto/iso24727crypto.hpp>
#include <cassert>
#include <cstring>
#include <logicalaccess/plugins/crypto/cmac.hpp>
#include <logicalaccess/plugins/crypto/des_cipher.hpp>
#include <logicalaccess/plugins/crypto/aes_cipher.hpp>
#include <logicalaccess/plugins/crypto/des_initialization_vector.hpp>
#include <logicalaccess/plugins/crypto/des_symmetric_key.hpp>
#include <logicalaccess/plugins/crypto/lla_random.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>

using namespace logicalaccess;

ISO24727Crypto::ISO24727Crypto(const std::string &cipher, const std::string &hash)
{
    cipher_ = cipher;
    hash_   = hash;
    reset();
}

std::shared_ptr<openssl::SymmetricCipher> ISO24727Crypto::createCipher() const
{
    if (cipher_ == "aes")
        return std::make_shared<openssl::AESCipher>();

    return std::make_shared<openssl::DESCipher>();
}

ByteVector ISO24727Crypto::step1(const ByteVector &random_icc,
                                 ByteVector random_ifd /* = {} */,
                                 ByteVector random_k_ifd /* = {} */)
{
    EXCEPTION_ASSERT_WITH_LOG(random_icc.size() == 8, LibLogicalAccessException,
                              "Random ICC must be 8 bytes.");
    EXCEPTION_ASSERT_WITH_LOG(random_ifd.size() == 0 || random_ifd.size() == 8,
                              LibLogicalAccessException,
                              "Random IFD must be 8 bytes or empty.");
    EXCEPTION_ASSERT_WITH_LOG(random_k_ifd.size() == 0 || random_k_ifd.size() == 16,
                              LibLogicalAccessException,
                              "Random KIFD must be 16 bytes or empty.");

    random_ifd_ = random_ifd;
    if (random_ifd_.size() == 0)
        random_ifd_ = RandomHelper::bytes(8);

    random_k_ifd_ = random_k_ifd;
    if (random_k_ifd_.size() == 0)
        random_k_ifd_ = RandomHelper::bytes(16);

    ByteVector S = random_ifd_;
    S.insert(S.end(), random_icc.begin(), random_icc.end());
    S.insert(S.end(), random_k_ifd_.begin(), random_k_ifd_.end());

    auto cipher = createCipher();
    ByteVector E_ifd;
    cipher->cipher(S, E_ifd, openssl::SymmetricKey(k_enc_));
    auto M_ifd = compute_mac(cipher, auth_pad(E_ifd), k_mac_);

    auto ret = E_ifd;
    ret.insert(ret.end(), M_ifd.begin(), M_ifd.end());

    return ret;
}

bool ISO24727Crypto::step2(const ByteVector &auth_response)
{
    assert(!step2_success_);

    auto cipher = createCipher();
    if (auth_response.size() < 40)
    {
        LOG(logicalaccess::LogLevel::ERRORS) << "Wrong ISO24727 auth response length.";
        return false;
    }
    auto e_icc = ByteVector(auth_response.begin(), auth_response.begin() + 32);
    ByteVector R; // RND.ICC || RND.IFD || K.ICC
    auto m_icc2 = compute_mac(cipher, auth_pad(e_icc), k_mac_);
    cipher->decipher(e_icc, R, openssl::SymmetricKey(k_enc_));
    ByteVector m_icc(auth_response.begin() + 32, auth_response.begin() + 40);

    if (m_icc2 != m_icc)
    {
        LOG(logicalaccess::LogLevel::ERRORS)
            << "ISO24727 step2 auth response failed: CMAC doesn't match.";
        return false;
    }

    ByteVector random_ifd(R.begin() + 8, R.begin() + 16);
    if (random_ifd != random_ifd_)
    {
        LOG(logicalaccess::LogLevel::ERRORS)
            << "ISO24727 step2 auth response failed: random IFD doesn't match.";
        return false;
    }

    ByteVector random_icc(R.begin(), R.begin() + 8);
    ByteVector k_icc(R.begin() + 16, R.begin() + 32);

    compute_session_keys(k_icc, random_icc);

    step2_success_ = true;
    return true;
}

ByteVector ISO24727Crypto::get_session_enc_key() const
{
    EXCEPTION_ASSERT_WITH_LOG(
        step2_success_, LibLogicalAccessException,
        "Authentication Step 2 has not successfully completed. You are now allowed "
        "to call this method.");

    return S_enc_;
}

ByteVector ISO24727Crypto::get_session_mac_key() const
{
    EXCEPTION_ASSERT_WITH_LOG(
        step2_success_, LibLogicalAccessException,
        "Authentication Step 2 has not successfully completed. You are now allowed "
        "to call this method.");

    return S_mac_;
}

ByteVector ISO24727Crypto::get_send_session_counter() const
{
    EXCEPTION_ASSERT_WITH_LOG(
        step2_success_, LibLogicalAccessException,
        "Authentication Step 2 has not successfully completed. You are now allowed "
        "to call this method.");

    return S_send_counter_;
}

bool ISO24727Crypto::secureMode() const
{
    return step2_success_;
}

ByteVector ISO24727Crypto::hash_data(const ByteVector &data, const std::string hash_algo)
{
    if (hash_algo == "sha256")
        return openssl::SHA256Hash(data);

    return openssl::SHA1Hash(data);
}

namespace
{
// The TLV class is in the core library, which depends on this one.
struct DataObject
{
    uint8_t tag;
    ByteVector value;
};

/**
 * Append the BER-TLV encoding of a data object.
 */
void append_do(ByteVector &out, uint8_t tag, const ByteVector &value)
{
    EXCEPTION_ASSERT_WITH_LOG(value.size() <= 0xFFFF, LibLogicalAccessException,
                              "Data object too long.");
    out.push_back(tag);
    if (value.size() > 0xFF)
        out.insert(out.end(), {0x82, static_cast<uint8_t>(value.size() >> 8)});
    else if (value.size() > 0x7F)
        out.push_back(0x81);
    out.push_back(static_cast<uint8_t>(value.size() & 0xFF));
    out.insert(out.end(), value.begin(), value.end());
}

/**
 * Parse a sequence of BER-TLV data objects.
 */
std::vector<DataObject> parse_dos(const ByteVector &data)
{
    std::vector<DataObject> objects;
    size_t pos = 0;
    auto next  = [&]() {
        EXCEPTION_ASSERT_WITH_LOG(pos < data.size(), LibLogicalAccessException,
                                  "RAPDU is too short");
        return data[pos++];
    };

    while (pos < data.size())
    {
        DataObject object;
        object.tag    = next();
        size_t length = next();
        if (length > 0x7F)
        {
            size_t count = length & 0x7F;
            EXCEPTION_ASSERT_WITH_LOG(count == 1 || count == 2, LibLogicalAccessException,
                                      "Unsupported data object length.");
            for (length = 0; count > 0; --count)
                length = length << 8 | next();
        }
        EXCEPTION_ASSERT_WITH_LOG(length <= data.size() - pos, LibLogicalAccessException,
                                  "RAPDU is too short");
        object.value.assign(data.begin() + pos, data.begin() + pos + length);
        pos += length;
        objects.push_back(object);
    }
    return objects;
}

/**
 * Get the IV of a protected message. It is null with 3DES, and the encrypted SSC
 * with AES.
 */
ByteVector message_iv(const std::shared_ptr<openssl::SymmetricCipher> &cipher,
                      const ByteVector &ks_enc, const ByteVector &ssc)
{
    ByteVector iv(cipher->getBlockSize(), 0);
    if (cipher->getBlockSize() == 16)
        cipher->cipher(ssc, iv, ks_enc);
    return iv;
}
}

ByteVector ISO24727Crypto::encrypt_apdu(std::shared_ptr<openssl::SymmetricCipher> cipher,
                                        const ByteVector &apdu, const ByteVector &ks_enc,
                                        const ByteVector &ks_mac, const ByteVector &ssc)
{
    EXCEPTION_ASSERT_WITH_LOG(apdu.size() >= 4, LibLogicalAccessException,
                              "APDU is too short to be valid.");

    LOG(DEBUGS) << "Original command to encrypt: " << apdu;

    EXCEPTION_ASSERT_WITH_LOG(ssc.size() == cipher->getBlockSize(),
                              LibLogicalAccessException,
                              "The send sequence counter has an invalid size.");
    auto ssc_incremented = increment_ssc(ssc);

    // Bit 3 and 4 should be set.
    ByteVector cmd_header_nopad = {static_cast<uint8_t>(apdu[0] | 0x0C)};
    cmd_header_nopad.insert(cmd_header_nopad.end(), apdu.begin() + 1, apdu.begin() + 4);
    ByteVector cmd_header = pad(cmd_header_nopad, cipher->getBlockSize());

    // The body is one of: nothing, Le, Lc || data, Lc || data || Le. With extended length,
    // it starts with a null byte, and Lc and Le are two bytes long.
    const bool extended = apdu.size() >= 7 && apdu[4] == 0;
    ByteVector do_97;
    ByteVector original_data;
    bool has_le = false;
    if (extended)
    {
        const size_t lc = apdu.size() == 7 ? 0 : apdu[5] << 8 | apdu[6];
        EXCEPTION_ASSERT_WITH_LOG(apdu.size() == 7 ||
                                      (lc && (apdu.size() == 7 + lc || apdu.size() == 9 + lc)),
                                  LibLogicalAccessException,
                                  "Unsupported APDU format for secure messaging.");
        has_le = apdu.size() != 7 + lc || lc == 0;
        if (lc)
            original_data = ByteVector(apdu.begin() + 7, apdu.begin() + 7 + lc);
    }
    else if (apdu.size() == 5)
        has_le = true;
    else if (apdu.size() > 5)
    {
        const size_t lc = apdu[4];
        EXCEPTION_ASSERT_WITH_LOG(apdu.size() == 5 + lc || apdu.size() == 6 + lc,
                                  LibLogicalAccessException,
                                  "Unsupported APDU format for secure messaging.");
        has_le        = apdu.size() == 6 + lc;
        original_data = ByteVector(apdu.begin() + 5, apdu.begin() + 5 + lc);
    }
    if (has_le && extended)
        do_97 = {0x97, 0x02, apdu[apdu.size() - 2], apdu.back()};
    else if (has_le)
        do_97 = {0x97, 0x01, apdu.back()};

    ByteVector do_85_or_87;
    if (!original_data.empty())
    {
        ByteVector encrypted_data;
        cipher->cipher(pad(original_data, cipher->getBlockSize()), encrypted_data, ks_enc,
                       message_iv(cipher, ks_enc, ssc_incremented));

        // Even INS code uses DO87, while odd uses DO85.
        const bool use_do_87 = apdu.at(1) % 2 == 0;
        if (use_do_87)
            encrypted_data.insert(encrypted_data.begin(), 0x01);
        append_do(do_85_or_87, use_do_87 ? 0x87 : 0x85, encrypted_data);
    }

    ByteVector M;
    M.insert(M.end(), cmd_header.begin(), cmd_header.end());
    M.insert(M.end(), do_85_or_87.begin(), do_85_or_87.end());
    M.insert(M.end(), do_97.begin(), do_97.end());
    M.insert(M.begin(), ssc_incremented.begin(), ssc_incremented.end());

    ByteVector CC    = compute_mac(cipher, pad(M, cipher->getBlockSize()), ks_mac);
    ByteVector do_8E = {0x8E, 0x08};
    do_8E.insert(do_8E.end(), CC.begin(), CC.end());

    const size_t length = do_85_or_87.size() + do_97.size() + do_8E.size();
    EXCEPTION_ASSERT_WITH_LOG(length <= (extended ? 0xFFFFu : 0xFFu),
                              LibLogicalAccessException,
                              "The APDU is too long for secure messaging.");
    ByteVector result;
    result.insert(result.end(), cmd_header_nopad.begin(), cmd_header_nopad.end());
    if (extended)
    {
        result.push_back(0);
        result.push_back(static_cast<uint8_t>(length >> 8));
    }
    result.push_back(static_cast<uint8_t>(length)); // LC
    result.insert(result.end(), do_85_or_87.begin(), do_85_or_87.end());
    result.insert(result.end(), do_97.begin(), do_97.end());
    result.insert(result.end(), do_8E.begin(), do_8E.end());
    result.insert(result.end(), extended ? 2 : 1, 0);

    return result;
}

ByteVector ISO24727Crypto::auth_pad(const ByteVector &data)
{
    return ISO24727Crypto::pad(data);
}

ByteVector ISO24727Crypto::pad(const ByteVector &in, unsigned int padlen)
{
    auto out = in;
    out.push_back(1 << 7);

    while (out.size() % padlen != 0)
        out.push_back(0);
    return out;
}

ByteVector ISO24727Crypto::unpad(const ByteVector &in)
{
    auto out = in;

    while (!out.empty())
    {
        bool found = (out.back() == 0x80);
        out.pop_back();
        if (found)
            return out;
    }
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "Invalid padding.");
}

ByteVector ISO24727Crypto::increment_ssc(const ByteVector &in)
{
    // Big-endian counter, as long as the cipher block.
    ByteVector ret = in;
    for (auto itr = ret.rbegin(); itr != ret.rend(); ++itr)
    {
        if (++(*itr) != 0)
            break;
    }
    return ret;
}

ByteVector ISO24727Crypto::decrypt_rapdu(std::shared_ptr<openssl::SymmetricCipher> cipher,
                                         const ByteVector &rapdu,
                                         const ByteVector &ks_enc,
                                         const ByteVector &ks_mac, const ByteVector &ssc)
{
    EXCEPTION_ASSERT_WITH_LOG(ssc.size() == cipher->getBlockSize(),
                              LibLogicalAccessException,
                              "The send sequence counter has an invalid size.");
    EXCEPTION_ASSERT_WITH_LOG(rapdu.size() >= 2, LibLogicalAccessException,
                              "RAPDU is too short");

    // [DO85 or DO87] || DO99 || DO8E
    const auto objects     = parse_dos(ByteVector(rapdu.begin(), rapdu.end() - 2));
    const bool has_data    = !objects.empty() &&
                          (objects[0].tag == 0x87 || objects[0].tag == 0x85);
    const size_t index     = has_data ? 1 : 0;
    EXCEPTION_ASSERT_WITH_LOG(
        objects.size() == index + 2 && objects[index].tag == 0x99 &&
            objects[index].value.size() == 2 && objects[index + 1].tag == 0x8E &&
            objects[index + 1].value.size() == 8,
        LibLogicalAccessException, "Invalid secure messaging response.");
    const auto status = objects[index].value;

    const auto incremented_ssc = increment_ssc(ssc);
    ByteVector K               = incremented_ssc;
    for (size_t i = 0; i <= index; ++i)
        append_do(K, objects[i].tag, objects[i].value);

    const auto CC = compute_mac(cipher, pad(K, cipher->getBlockSize()), ks_mac);
    EXCEPTION_ASSERT_WITH_LOG(CC == objects[index + 1].value, LibLogicalAccessException,
                              "Checksum doesn't match");

    ByteVector decrypted_data;
    if (has_data)
    {
        // When using DO87 instead of DO85 there is an additional
        // "Padding Indicator" byte as the first byte the data object.
        auto encrypted_data = objects[0].value;
        if (objects[0].tag == 0x87)
        {
            EXCEPTION_ASSERT_WITH_LOG(!encrypted_data.empty() && encrypted_data[0] == 0x01,
                                      LibLogicalAccessException,
                                      "Unsupported padding indicator.");
            encrypted_data.erase(encrypted_data.begin());
        }
        EXCEPTION_ASSERT_WITH_LOG(!encrypted_data.empty() &&
                                      encrypted_data.size() % cipher->getBlockSize() == 0,
                                  LibLogicalAccessException,
                                  "Invalid encrypted data length.");
        cipher->decipher(encrypted_data, decrypted_data, ks_enc,
                         message_iv(cipher, ks_enc, incremented_ssc));
        decrypted_data = unpad(decrypted_data);
    }
    decrypted_data.insert(decrypted_data.end(), status.begin(), status.end());
    return decrypted_data;
}

ByteVector ISO24727Crypto::encrypt_apdu(const ByteVector &apdu)
{
    auto ret        = encrypt_apdu(createCipher(), apdu, S_enc_, S_mac_, S_send_counter_);
    S_send_counter_ = ISO24727Crypto::increment_ssc(S_send_counter_);

    return ret;
}

ByteVector ISO24727Crypto::decrypt_rapdu(const ByteVector &rapdu)
{
    if (rapdu.size() == 2)
    {
        // The card only answers without secure messaging to report that it aborted the
        // session. A successful status cannot be trusted, as it is not authenticated.
        EXCEPTION_ASSERT_WITH_LOG(rapdu[0] != 0x90 && rapdu[0] != 0x61,
                                  LibLogicalAccessException,
                                  "Missing secure messaging in the response.");
        step2_success_ = false;
        return rapdu;
    }

    auto ret = decrypt_rapdu(createCipher(), rapdu, S_enc_, S_mac_, S_send_counter_);
    S_send_counter_ = ISO24727Crypto::increment_ssc(S_send_counter_);

    return ret;
}

void ISO24727Crypto::reset()
{
    step2_success_ = false;
    k_enc_.clear();
    k_mac_.clear();
}
