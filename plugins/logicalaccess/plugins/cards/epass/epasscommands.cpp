#include <logicalaccess/plugins/cards/epass/epasscommands.hpp>
#include <algorithm>
#include <cassert>
#include <exception>
#include <iomanip>
#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/plugins/cards/iso7816/readercardadapters/iso7816readercardadapter.hpp>

using namespace logicalaccess;

EPassCommands::EPassCommands()
    : EPassCommands(CMD_EPASS)
{
}

EPassCommands::EPassCommands(std::string ct)
    : Commands(ct)
{
    crypto_ = std::make_shared<EPassCrypto>();
}

bool EPassCommands::authenticate(const std::string &mrz, const std::string &can)
{
    LLA_LOG_CTX("EPassIdentityCardService::authenticate");
    EXCEPTION_ASSERT_WITH_LOG(!mrz.empty() || !can.empty(), LibLogicalAccessException,
                              "The MRZ or the CAN is required.");

    const bool had_session = crypto_->secureMode();
    crypto_->reset();
    card_access_.clear();
    chip_mapping_.reset();

    std::exception_ptr pace_error;
    const auto infos = readPACEInfos(had_session);
    if (EPassPACE::select_info(infos))
    {
        try
        {
            authenticatePACE(infos, mrz, can);
            return true;
        }
        catch (const std::exception &e)
        {
            LOG(WARNINGS) << "PACE failed: " << e.what();
            pace_error = std::current_exception();
            crypto_->reset();
            current_app_.clear();
            card_access_.clear();
            chip_mapping_.reset();
        }
    }

    if (mrz.empty())
    {
        if (pace_error)
            std::rethrow_exception(pace_error);
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "The CAN requires a chip with a supported PACE protocol.");
    }

    // Also attempted after a PACE failure, as most of the chips support both until 2028.
    try
    {
        card_access_.clear();
        return authenticateBAC(mrz);
    }
    catch (const std::exception &e)
    {
        if (!pace_error)
            throw;
        LOG(WARNINGS) << "Basic Access Control failed too: " << e.what();
    }
    std::rethrow_exception(pace_error);
}

std::vector<EPassPACEInfo> EPassCommands::readPACEInfos(bool had_session)
{
    // EF.CardAccess is in the master file, which is the current one after a reset.
    if (had_session || !current_app_.empty())
    {
        current_app_.clear();
        // The chip refuses the first plain command that follows a session.
        for (int i = 0; i < (had_session ? 2 : 1); ++i)
        {
            try
            {
                getISO7816Commands()->selectFile(0x3F00);
                break;
            }
            catch (const CardException &e)
            {
                LOG(DEBUGS) << "Cannot select the master file: " << e.what();
            }
        }
    }

    try
    {
        card_access_ = readCardAccess();
        return EPassPACE::parse_card_access(card_access_);
    }
    catch (const LibLogicalAccessException &e)
    {
        LOG(INFOS) << "PACE is not available: " << e.what();
        return {};
    }
}

ByteVector EPassCommands::readCardAccess() const
{
    const auto data = readFile({0x01, 0x1C});
    EXCEPTION_ASSERT_WITH_LOG(data[0] == 0x31, LibLogicalAccessException,
                              "Invalid EF.CardAccess file.");
    return data;
}

ByteVector EPassCommands::readCardSecurity()
{
    current_app_.clear();
    getISO7816Commands()->selectFile(0x3F00);
    const auto data = readFile({0x01, 0x1D});
    selectIssuerApplication();
    return data;
}

std::shared_ptr<const EPassPACE>
EPassCommands::getChipAuthenticationMapping(int &key_id) const
{
    key_id = chip_key_id_;
    return chip_mapping_;
}

ByteVector EPassCommands::getSessionCardAccess() const
{
    return card_access_;
}

ByteVector EPassCommands::readDataGroup(unsigned char number) const
{
    EXCEPTION_ASSERT_WITH_LOG(number >= 1 && number <= 16, LibLogicalAccessException,
                              "Invalid data group number.");
    return readFile({0x01, number});
}

ByteVector EPassCommands::readFile(const ByteVector &file_id) const
{
    auto iso7816cmd = getISO7816Commands();
    iso7816cmd->selectFile(P1_SELECT_EF_UNDER_CURRENT_DF, P2_RETURN_NO_FCI, file_id);

    // Tag, and up to 3 bytes of length.
    auto data = iso7816cmd->readBinary(4, 0);
    EXCEPTION_ASSERT_WITH_LOG(data.size() == 4 && data[1] <= 0x82 && data[1] != 0x80,
                              LibLogicalAccessException, "Unsupported file header.");
    size_t size = 2 + data[1];
    if (data[1] == 0x81)
        size = 3 + data[2];
    else if (data[1] == 0x82)
        size = 4 + (data[2] << 8 | data[3]);
    EXCEPTION_ASSERT_WITH_LOG(size >= data.size(), LibLogicalAccessException,
                              "The file is too short.");
    readRemaining(data, size - data.size());
    return data;
}

ByteVector EPassCommands::sendSecured(unsigned char ins, unsigned char p1,
                                      unsigned char p2, const ByteVector &data,
                                      size_t response_size) const
{
    auto rcu =
        std::dynamic_pointer_cast<ISO7816ReaderCardAdapter>(getReaderCardAdapter());
    EXCEPTION_ASSERT_WITH_LOG(rcu && crypto_->secureMode(), LibLogicalAccessException,
                              "A secure messaging session is required.");

    // From this size, the data does not fit in a short APDU along with the padding and the
    // secure messaging objects. Note that ICAO Doc 9303-11, 6.1.4 is wrong for AES: a
    // signature of 1792 bits already results in a response of 258 bytes.
    const size_t limit = crypto_->createCipher()->getBlockSize() == 16 ? 224 : 232;
    const auto lc      = static_cast<unsigned short>(data.size());
    const auto le      = static_cast<unsigned short>(response_size);
    const auto send    = [&]() {
        if (data.size() >= limit || response_size >= limit)
            return response_size
                       ? rcu->sendExtendedAPDUCommand(0x00, ins, p1, p2, lc, data, le)
                       : rcu->sendExtendedAPDUCommand(0x00, ins, p1, p2, lc, data);
        const auto short_lc = static_cast<unsigned char>(lc);
        return response_size
                   ? rcu->sendAPDUCommand(0x00, ins, p1, p2, short_lc, data, 0x00)
                   : rcu->sendAPDUCommand(0x00, ins, p1, p2, short_lc, data);
    };
    const auto response = send();
    EXCEPTION_ASSERT_WITH_LOG(response.getSW1() == 0x90 && response.getSW2() == 0x00,
                              LibLogicalAccessException,
                              "The chip refused an authentication command.");
    return response.getData();
}

void EPassCommands::authenticateChip(const EPassChipAuthentication &authentication)
{
    const auto append = [](ByteVector &out, uint8_t tag, const ByteVector &value) {
        TLV object(tag);
        object.value(value);
        const auto encoded = object.compute_der();
        out.insert(out.end(), encoded.begin(), encoded.end());
    };
    const auto key_id = authentication.get_key_id();

    bool done = false;
    if (authentication.get_cipher() == "3des")
    {
        // MSE:Set KAT
        ByteVector data;
        append(data, 0x91, authentication.get_ephemeral_key());
        if (!key_id.empty())
            append(data, 0x84, key_id);
        try
        {
            sendSecured(0x22, 0x41, 0xA6, data, 0);
            done = true;
        }
        catch (const LibLogicalAccessException &e)
        {
            // Some documents only support the other commands (ICAO Doc 9303-11, 8.5).
            LOG(INFOS) << "MSE:Set KAT failed: " << e.what();
        }
    }
    if (!done)
    {
        // MSE:Set AT, then GENERAL AUTHENTICATE
        ByteVector data;
        append(data, 0x80, authentication.get_oid());
        if (!key_id.empty())
            append(data, 0x84, key_id);
        sendSecured(0x22, 0x41, 0xA4, data, 0);

        ByteVector key;
        append(key, 0x80, authentication.get_ephemeral_key());
        data.clear();
        append(data, ISO7816_DATA_OBJECT_DYNAMIC_AUTHENTICATION_DATA, key);
        sendSecured(0x86, 0x00, 0x00, data, 2);
    }

    crypto_->start_session(authentication.get_cipher(),
                           authentication.get_session_enc_key(),
                           authentication.get_session_mac_key());
    // Until now, the chip has not proved anything: it needs its private key to answer to
    // a command that is protected with the new session keys.
    getISO7816Commands()->selectFile(P1_SELECT_EF_UNDER_CURRENT_DF, P2_RETURN_NO_FCI,
                                     {0x01, 0x01});
    EXCEPTION_ASSERT_WITH_LOG(crypto_->secureMode(), LibLogicalAccessException,
                              "The Chip Authentication failed.");
}

ByteVector EPassCommands::signChallenge(const ByteVector &challenge,
                                        size_t signature_size) const
{
    // INTERNAL AUTHENTICATE
    return sendSecured(0x88, 0x00, 0x00, challenge, signature_size);
}

std::vector<TLVPtr> EPassCommands::paceStep(unsigned char command_tag,
                                            const ByteVector &data, bool last) const
{
    TLV request(ISO7816_DATA_OBJECT_DYNAMIC_AUTHENTICATION_DATA);
    if (command_tag != 0)
    {
        auto object = std::make_shared<TLV>(command_tag);
        object->value(data);
        request.value(object);
    }
    const auto field = request.compute_der();

    auto rcu =
        std::dynamic_pointer_cast<ISO7816ReaderCardAdapter>(getReaderCardAdapter());
    EXCEPTION_ASSERT_WITH_LOG(rcu, LibLogicalAccessException,
                              "PACE requires an ISO7816 reader card adapter.");
    // Command chaining links the steps.
    const unsigned char cla = last ? 0x00 : 0x10;
    // Only the DH keys of 2048 bits need the extended length. The key of the chip has the
    // same size, but the leading zeros are removed from both.
    const unsigned short long_response = 4 + 4 + 256;
    const auto response =
        field.size() > 200
            ? rcu->sendExtendedAPDUCommand(cla, 0x86, 0x00, 0x00,
                                           static_cast<unsigned short>(field.size()), field,
                                           long_response)
            : rcu->sendAPDUCommand(cla, 0x86, 0x00, 0x00,
                                   static_cast<unsigned char>(field.size()), field, 0x00);
    EXCEPTION_ASSERT_WITH_LOG(response.getSW1() == 0x90 && response.getSW2() == 0x00,
                              LibLogicalAccessException, "The chip refused a PACE step.");

    const auto root = TLV::parse_tlvs_der(response.getData(), true);
    EXCEPTION_ASSERT_WITH_LOG(
        root.size() == 1 &&
            root[0]->tag() == ISO7816_DATA_OBJECT_DYNAMIC_AUTHENTICATION_DATA,
        LibLogicalAccessException, "Invalid PACE response.");
    return TLV::parse_tlvs_der(root[0]->value(), true);
}

void EPassCommands::authenticatePACE(const std::vector<EPassPACEInfo> &infos,
                                     const std::string &mrz, const std::string &can)
{
    const auto info = EPassPACE::select_info(infos);
    const auto protocol = std::make_shared<EPassPACE>(
        *info, mrz.empty() ? EPassPACE::encode_can(can) : EPassPACE::encode_mrz(mrz));
    auto &pace = *protocol;

    // MSE:Set AT
    ByteVector data = {0x80, static_cast<uint8_t>(info->oid_.size())};
    data.insert(data.end(), info->oid_.begin(), info->oid_.end());
    data.insert(data.end(), {0x83, 0x01,
                             static_cast<uint8_t>(mrz.empty() ? EPassPACE::PASSWORD_CAN
                                                              : EPassPACE::PASSWORD_MRZ)});
    // The domain parameters are only specified if they are ambiguous.
    if (std::any_of(infos.begin(), infos.end(), [&](const EPassPACEInfo &other) {
            return other.parameter_id_ != info->parameter_id_;
        }))
        data.insert(data.end(), {0x84, 0x01, static_cast<uint8_t>(info->parameter_id_)});

    auto rcu =
        std::dynamic_pointer_cast<ISO7816ReaderCardAdapter>(getReaderCardAdapter());
    EXCEPTION_ASSERT_WITH_LOG(rcu, LibLogicalAccessException,
                              "PACE requires an ISO7816 reader card adapter.");
    const auto response = rcu->sendAPDUCommand(
        0x00, 0x22, 0xC1, 0xA4, static_cast<unsigned char>(data.size()), data);
    EXCEPTION_ASSERT_WITH_LOG(response.getSW1() == 0x90 && response.getSW2() == 0x00,
                              LibLogicalAccessException,
                              "The chip refused the PACE parameters.");

    pace.set_encrypted_nonce(TLV::get_child(paceStep(0, {}), 0x80)->value());
    const auto mapping = paceStep(0x81, pace.generate_mapping_data());
    // The chip has nothing to send with the Integrated Mapping.
    pace.map_nonce(pace.has_integrated_mapping()
                       ? ByteVector()
                       : TLV::get_child(mapping, 0x82)->value());
    pace.agree(TLV::get_child(paceStep(0x83, pace.generate_ephemeral_key()), 0x84)->value());
    const auto last = paceStep(0x85, pace.get_token(), true);
    EXCEPTION_ASSERT_WITH_LOG(
        pace.verify_token(TLV::get_child(last, 0x86)->value()), LibLogicalAccessException,
        "The PACE authentication token of the chip is invalid.");
    if (pace.has_chip_authentication())
    {
        try
        {
            pace.set_chip_authentication_data(TLV::get_child(last, 0x8A)->value());
        }
        catch (const LibLogicalAccessException &e)
        {
            // The session is still secure, but the chip will not be considered as genuine.
            LOG(WARNINGS) << "Invalid Chip Authentication Data: " << e.what();
        }
        chip_mapping_ = protocol;
        chip_key_id_  = info->parameter_id_;
    }

    crypto_->start_session(pace.get_cipher(), pace.get_session_enc_key(),
                           pace.get_session_mac_key());
    current_app_.clear();
    selectIssuerApplication();
}

bool EPassCommands::authenticateBAC(const std::string &mrz)
{

    // We perform a classic ISO7816 authenticate. However, there are some caveats.
    //     + Some epassport chip returns an error when we try to authenticate while
    //       we are already authenticated.
    //     + This situation can happens because the IdentityService
    //       do not assume any authentication status, and perform authentication anytime
    //       a data is required (if cache misses).
    //
    // The workaround consist of authenticating multiple time, until it works.
    const int TRY_COUNT = 2;

    for (int i = 0; i < TRY_COUNT; ++i)
    {
        try
        {
            assert(crypto_);
            crypto_->reset(mrz);
            selectIssuerApplication();

            std::shared_ptr<ISO7816ReaderCardAdapter> rcu =
                std::dynamic_pointer_cast<ISO7816ReaderCardAdapter>(
                    getReaderCardAdapter());
            assert(rcu);
            auto iso7816cmd = getISO7816Commands();
            auto challenge  = iso7816cmd->getChallenge(8);
            auto rpcd       = crypto_->step1(challenge);
            auto rpicc1 = iso7816cmd->externalAuthenticate(0x00, true, 0x00, rpcd, 0x28);
            // drop status bytes.
            EXCEPTION_ASSERT_WITH_LOG(rpicc1.size() == 40, LibLogicalAccessException,
                                      "Unexpected response length");
            return crypto_->step2(rpicc1);
        }
        catch (const CardException &e)
        {
            if ((i == TRY_COUNT - 1) ||
                e.error_code() != CardException::ErrorType::SECURITY_STATUS)
                throw;
        }
    }
    assert(0);
    throw std::runtime_error("The impossible happened.");
}

EPassEFCOM EPassCommands::readEFCOM() const
{
    ByteVector ef_com_raw;
    getISO7816Commands()->selectFile(P1_SELECT_EF_UNDER_CURRENT_DF, P2_RETURN_NO_FCI,
                                     {0x01, 0x1E});

    auto data = readEF(1, 1);
    EXCEPTION_ASSERT_WITH_LOG(data.size() >= 10, LibLogicalAccessException,
                              "EF.COM data seems too short");
    EXCEPTION_ASSERT_WITH_LOG(data[0] == 0x60, LibLogicalAccessException,
                              "Invalid Tag for EF.COM file.");
    return EPassUtils::parse_ef_com(data);
}

bool EPassCommands::selectApplication(const ByteVector &app_id)
{
    if (app_id == current_app_)
    {
        LOG(INFOS) << "Not selecting application " << app_id
                   << " because it is already selected";
        return true;
    }

    getISO7816Commands()->selectFile(app_id);
    current_app_ = app_id;
    return true;
}

bool EPassCommands::selectIssuerApplication()
{
    LLA_LOG_CTX("EPassIdentityCardService::selectIssuerApplication");
    return selectApplication({0xA0, 0, 0, 0x02, 0x47, 0x10, 0x01});
}

void EPassCommands::setReaderCardAdapter(std::shared_ptr<ReaderCardAdapter> adapter)
{
    Commands::setReaderCardAdapter(adapter);
    auto rca = std::dynamic_pointer_cast<ISO7816ReaderCardAdapter>(adapter);
    if (rca)
        rca->setCrypto(crypto_);
}

EPassDG1 EPassCommands::readDG1() const
{
    return EPassUtils::parse_dg1(readDataGroup(1));
}

EPassDG2 EPassCommands::readDG2()
{
    LLA_LOG_CTX("EPassCommands::readDG2");
    return EPassUtils::parse_dg2(readDataGroup(2));
}

ByteVector EPassCommands::readEF(uint8_t size_bytes, uint8_t size_offset) const
{
    ByteVector ef_raw;
    uint8_t initial_read_len = static_cast<uint8_t>(size_bytes + size_offset);

    auto iso7816cmd = getISO7816Commands();
    auto data       = iso7816cmd->readBinary(initial_read_len, 0);
    EXCEPTION_ASSERT_WITH_LOG(data.size() == initial_read_len, LibLogicalAccessException,
                              "Wrong data size.");
    ef_raw.insert(ef_raw.end(), data.begin(), data.end());

    // compute the length of the file, based on the number of bytes representing the
    // size
    // and the initial offset of those bytes.
    uint16_t length = 0;
    for (uint64_t i = 0; i < size_bytes; ++i)
        length |= data[size_offset + i] << (size_bytes - i - 1) * 8;

    readRemaining(ef_raw, length);
    return ef_raw;
}

void EPassCommands::readRemaining(ByteVector &ef_raw, size_t length) const
{
    auto iso7816cmd = getISO7816Commands();
    while (length)
    {
        // The offset of READ BINARY is limited to 15 bits.
        EXCEPTION_ASSERT_WITH_LOG(ef_raw.size() <= 0x7FFF, LibLogicalAccessException,
                                  "The file is too large.");
        // Keep the protected response within the short APDU limit.
        const size_t to_read = std::min<size_t>(length, 100);
        const auto data      = iso7816cmd->readBinary(to_read, ef_raw.size());
        EXCEPTION_ASSERT_WITH_LOG(data.size() == to_read, LibLogicalAccessException,
                                  "Wrong data size");
        ef_raw.insert(ef_raw.end(), data.begin(), data.end());
        length -= to_read;
    }
}

ByteVector EPassCommands::readSOD() const
{
    return readFile({0x01, 0x1D});
}
