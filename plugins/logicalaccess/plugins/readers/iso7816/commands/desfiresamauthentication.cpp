#include "desfiresamauthentication.h"
#include <logicalaccess/plugins/readers/iso7816/commands/desfireev2iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/samav2iso7816commands.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirechip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev2crypto.hpp>
#include <logicalaccess/plugins/cards/desfire/nxpav2keydiversification.hpp>
#include <logicalaccess/plugins/cards/samav/samav2commands.hpp>
#include <logicalaccess/cards/samkeystorage.hpp>
#include <logicalaccess/plugins/crypto/lla_random.hpp>
#include <logicalaccess/plugins/crypto/secure_memory.hpp>

namespace logicalaccess
{

DESFireSAMAuthentication::DESFireSAMAuthentication(
    DESFireISO7816Commands &commands, std::shared_ptr<SAMKeyStorage> storage)
    : commands_(commands), storage_(std::move(storage))
{
}

bool DESFireSAMAuthentication::supportsAuthentication(DESFireAuthenticationMode mode) const
{
    if (storage_->getUseOfflineCrypto() ||
        (storage_->getDumpKey() && mode != DESFireAuthenticationMode::EV1NativeISO))
        return false;
    switch (mode)
    {
    case DESFireAuthenticationMode::Legacy:
    case DESFireAuthenticationMode::EV1NativeISO:
    case DESFireAuthenticationMode::EV1NativeAES:
        return true;
    case DESFireAuthenticationMode::ISO7816:
        return dynamic_cast<DESFireEV1ISO7816Commands *>(&commands_) != nullptr;
    case DESFireAuthenticationMode::EV2First:
        return dynamic_cast<DESFireEV2ISO7816Commands *>(&commands_) != nullptr;
    default:
        return false;
    }
}

DESFireAuthenticationResult DESFireSAMAuthentication::authenticate(
    DESFireAuthenticationMode mode, std::uint8_t keyno, std::shared_ptr<DESFireKey> key,
    const ByteVector &diversification, const Exchange &exchange,
    std::shared_ptr<ISO7816Commands> isoCommands,
    const DESFireAuthenticationOptions &options)
{
    EXCEPTION_ASSERT_WITH_LOG(storage_ && key && key->getKeyStorage() == storage_,
                              LibLogicalAccessException,
                              "SAM authentication requires a key in the selected SAM storage.");
    EXCEPTION_ASSERT_WITH_LOG(commands_.getSAMChip(), LibLogicalAccessException,
                              "SAMKeyStorage set on the key but no SAM reader has been set.");
    auto crypto = commands_.getDESFireChip()->getCrypto();
    crypto->setKey(crypto->d_currentAid, 0, keyno, key);
    if (mode == DESFireAuthenticationMode::ISO7816)
    {
        authenticateISO(key, options.algorithm, options.isPiccMasterKey, keyno,
                        diversification, isoCommands);
    }
    else if (mode == DESFireAuthenticationMode::EV2First)
    {
        authenticateEV2First(keyno, key, diversification, exchange);
    }
    else
    {
        const std::size_t verificationLength =
            mode == DESFireAuthenticationMode::Legacy ? 8 :
            mode == DESFireAuthenticationMode::EV1NativeAES ? 16 :
            options.algorithm == DF_ALG_2K3DES ? 8 : 16;
        authenticateNative(mode, keyno, key, diversification, exchange, verificationLength);
    }

    DESFireAuthenticationResult result;
    result.sessionKey = crypto->d_sessionKey;
    if (mode == DESFireAuthenticationMode::EV2First)
    {
        auto ev2Crypto = std::dynamic_pointer_cast<DESFireEV2Crypto>(crypto);
        result.macSessionKey = ev2Crypto->d_macSessionKey;
        result.transactionIdentifier = ev2Crypto->getTI();
        result.commandCounter = ev2Crypto->getCmdCtr();
    }
    return result;
}

void DESFireSAMAuthentication::authenticateNative(
    DESFireAuthenticationMode mode, std::uint8_t keyno, std::shared_ptr<DESFireKey> key,
    const ByteVector &diversification, const Exchange &exchange, std::size_t verificationLength)
{
    const auto instruction = mode == DESFireAuthenticationMode::Legacy ? DF_INS_AUTHENTICATE
                             : mode == DESFireAuthenticationMode::EV1NativeISO ? DFEV1_INS_AUTHENTICATE_ISO
                             : DFEV1_INS_AUTHENTICATE_AES;
    auto result = exchange(instruction, {keyno});
    EXCEPTION_ASSERT_WITH_LOG(result.getSW2() == DF_INS_ADDITIONAL_FRAME &&
                              (mode != DESFireAuthenticationMode::Legacy || result.getData().size() >= 8),
                              LibLogicalAccessException, "SAM authentication P1 failed.");
    auto response = authenticateP1(key, result.getData(), diversification);
    ByteVector verification;
    try
    {
        result = exchange(DF_INS_ADDITIONAL_FRAME, response);
        if (mode != DESFireAuthenticationMode::EV1NativeAES &&
            result.getData().size() < verificationLength)
            THROW_EXCEPTION_WITH_LOG(CardException, "SAM authentication P2 failed: wrong length.");
        verification = result.getData();
    }
    catch (CardException &)
    {
        verification = {commands_.getISO7816ReaderCardAdapter()->getLatestSW2()};
    }
    authenticateP2(keyno, verification);
}

void DESFireSAMAuthentication::authenticateISO(std::shared_ptr<DESFireKey> key,
                                                DESFireISOAlgorithm algorithm,
                                                bool isMasterCardKey,
                                                unsigned char keyno,
                                                const ByteVector &diversify,
                                                std::shared_ptr<ISO7816Commands> isoCommands)
{
    unsigned char p1 = 0x00; // 0x02 if selectApplication has been proceed
    std::shared_ptr<DESFireCrypto> crypto = commands_.getDESFireChip()->getCrypto();

    if (commands_.getSAMChip()->getCardType() == "SAM_AV2" && !std::dynamic_pointer_cast<NXPAV2KeyDiversification>(key->getKeyDiversification()))
    {
        LOG(LogLevel::INFOS) << "Start AuthenticationPICC in purpose to fix SAM state "
                                "(NXP SAM Documentation 3.5)";

        try
        {
            ByteVector randomAuthenticatePICC = {
                0x80, 0x0a, 0x00, 0x00, 0x12, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
            std::dynamic_pointer_cast<SAMCommands<KeyEntryAV2Information, SETAV2>>(
                commands_.getSAMChip()->getCommands())
                ->transmit(randomAuthenticatePICC);
        }
        catch (std::exception &)
        {
        }

        try
        {
            // Cancel SAM authentication with dummy command, but ignore return
            ByteVector cmd_vector = {0x80, 0xaf, 0x00, 0x00, 0x00};
            std::dynamic_pointer_cast<SAMCommands<KeyEntryAV2Information, SETAV2>>(
                commands_.getSAMChip()->getCommands())
                ->transmit(cmd_vector);
        }
        catch (std::exception &)
        {
        }
    }

    ByteVector apduresult;
    ByteVector cmd_vector;

    ByteVector RPICC1 = isoCommands->getChallenge(16);
    ByteVector data(2 + RPICC1.size());

    data[0] = storage_->getKeySlot();
    data[1] = key->getKeyVersion();
    memcpy(&data[0] + 2, &RPICC1[0], RPICC1.size());

    if (std::dynamic_pointer_cast<NXPKeyDiversification>(key->getKeyDiversification()))
    {
        p1 |= 0x01;
        if (std::dynamic_pointer_cast<NXPAV2KeyDiversification>(
                key->getKeyDiversification()))
            p1 |= 0x10;
        data.insert(data.end(), diversify.begin(), diversify.end());
    }

    unsigned char cmdp1[] = {0x80, 0x8e, p1, 0x00, (unsigned char)(data.size()), 0x00};
    cmd_vector.assign(cmdp1, cmdp1 + 6);
    cmd_vector.insert(cmd_vector.end() - 1, data.begin(), data.end());

    int trytoreconnect = 0;
    do
    {
        try
        {
            if (commands_.getSAMChip()->getCardType() == "SAM_AV1")
                apduresult = std::dynamic_pointer_cast<
                                 SAMCommands<KeyEntryAV1Information, SETAV1>>(
                                 commands_.getSAMChip()->getCommands())
                                 ->transmit(cmd_vector);
            else if (commands_.getSAMChip()->getCardType() == "SAM_AV2" || commands_.getSAMChip()->getCardType() == "SAM_AV3")
                apduresult = std::dynamic_pointer_cast<
                                 SAMCommands<KeyEntryAV2Information, SETAV2>>(
                                 commands_.getSAMChip()->getCommands())
                                 ->transmit(cmd_vector, true, false, true);
            break;
        }
        catch (CardException &ex)
        {
            if (trytoreconnect > 5 || ex.error_code() != CardException::WRONG_P1_P2 ||
                !std::dynamic_pointer_cast<NXPKeyDiversification>(
                    key->getKeyDiversification()))
                std::rethrow_exception(std::current_exception());

            // SAM av2 often fail even if parameters are correct for during
            // diversification av2
            LOG(LogLevel::WARNINGS) << "try to auth with SAM P1: " << trytoreconnect;
            commands_.getSAMChip()
                ->getCommands()
                ->getReaderCardAdapter()
                ->getDataTransport()
                ->getReaderUnit()
                ->reconnect(0);
        }
        ++trytoreconnect;
    } while (true);

    if (apduresult.size() <= 18 || apduresult[apduresult.size() - 2] != 0x90 ||
        (apduresult.back() != 0xaf && apduresult.back() != 0x00))
        THROW_EXCEPTION_WITH_LOG(CardException, "sam_iso_authenticate P1 failed.");

    ByteVector encRPCD1RPICC1(apduresult.begin(), apduresult.end() - 2 - 16);
    ByteVector RPCD2(apduresult.end() - 16 - 2, apduresult.end() - 2);

    ByteVector encRPICC2RPCD2a;
    try
    {
        auto iso7816cmd = isoCommands;
        iso7816cmd->externalAuthenticate(algorithm, isMasterCardKey, keyno,
                                         encRPCD1RPICC1);
        encRPICC2RPCD2a = iso7816cmd->internalAuthenticate(algorithm, isMasterCardKey,
                                                           keyno, RPCD2, 2 * 16);
    }
    catch (...)
    {
        std::exception_ptr eptr = std::current_exception();
        // Cancel SAM authentication with dummy command, but ignore return
        try
        {
            unsigned char resetcmd[] = {0x80, 0xaf, 0x00, 0x00, 0x00};
            cmd_vector.assign(resetcmd, resetcmd + 5);
            if (commands_.getSAMChip()->getCardType() == "SAM_AV1")
                apduresult = std::dynamic_pointer_cast<
                                 SAMCommands<KeyEntryAV1Information, SETAV1>>(
                                 commands_.getSAMChip()->getCommands())
                                 ->transmit(cmd_vector);
            else if (commands_.getSAMChip()->getCardType() == "SAM_AV2" || commands_.getSAMChip()->getCardType() == "SAM_AV3")
                apduresult = std::dynamic_pointer_cast<
                                 SAMCommands<KeyEntryAV2Information, SETAV2>>(
                                 commands_.getSAMChip()->getCommands())
                                 ->transmit(cmd_vector);
        }
        catch (std::exception &)
        {
        }

        std::rethrow_exception(eptr);
    }

    if (encRPICC2RPCD2a.size() < 1)
        THROW_EXCEPTION_WITH_LOG(CardException,
                                 "sam_iso_authenticate wrong internal data.");

    unsigned char cmdp2[] = {0x80, 0x8e, 0x00, 0x00,
                             (unsigned char)(encRPICC2RPCD2a.size())};
    cmd_vector.assign(cmdp2, cmdp2 + 5);
    cmd_vector.insert(cmd_vector.end(), encRPICC2RPCD2a.begin(), encRPICC2RPCD2a.end());
    if (commands_.getSAMChip()->getCardType() == "SAM_AV1")
        apduresult =
            std::dynamic_pointer_cast<SAMCommands<KeyEntryAV1Information, SETAV1>>(
                commands_.getSAMChip()->getCommands())
                ->transmit(cmd_vector);
    else if (commands_.getSAMChip()->getCardType() == "SAM_AV2" || commands_.getSAMChip()->getCardType() == "SAM_AV3")
        apduresult =
            std::dynamic_pointer_cast<SAMCommands<KeyEntryAV2Information, SETAV2>>(
                commands_.getSAMChip()->getCommands())
                ->transmit(cmd_vector, false, true, true);
    if (apduresult.size() < 2 || apduresult[apduresult.size() - 2] != 0x90 ||
        apduresult.back() != 0x00)
        THROW_EXCEPTION_WITH_LOG(CardException, "sam_iso_authenticate P2 failed.");

    crypto->d_currentKeyNo = keyno;
    if (commands_.getSAMChip()->getCardType() == "SAM_AV1")
        crypto->d_sessionKey =
            std::dynamic_pointer_cast<SAMCommands<KeyEntryAV1Information, SETAV1>>(
                commands_.getSAMChip()->getCommands())
                ->dumpSessionKey();
    else if (commands_.getSAMChip()->getCardType() == "SAM_AV2" || commands_.getSAMChip()->getCardType() == "SAM_AV3")
        crypto->d_sessionKey =
            std::dynamic_pointer_cast<SAMCommands<KeyEntryAV2Information, SETAV2>>(
                commands_.getSAMChip()->getCommands())
                ->dumpSessionKey();

    LOG(LogLevel::INFOS) << "Session key length: " << crypto->d_sessionKey.size();
}

void DESFireSAMAuthentication::authenticateEV2First(uint8_t keyno,
                                                     std::shared_ptr<DESFireKey> key,
                                                     const ByteVector &diversify,
                                                     const Exchange &exchange)
{
    auto &ev1 = dynamic_cast<DESFireEV1ISO7816Commands &>(commands_);
    // Check needed info
    EXCEPTION_ASSERT_WITH_LOG(key->getKeyType() == DESFireKeyType::DF_KEY_AES,
                              LibLogicalAccessException,
                              "Invalid key type: expected DF_KEY_AES");
    EXCEPTION_ASSERT_WITH_LOG(commands_.getSAMChip() != nullptr && (commands_.getSAMChip()->getCardType() == "SAM_AV2" || commands_.getSAMChip()->getCardType() == "SAM_AV3"),
                              LibLogicalAccessException,
                              "SAM AV2/AV3 is needed for DESFireEV2");

    auto crypto =
        std::dynamic_pointer_cast<DESFireEV2Crypto>(commands_.getDESFireChip()->getCrypto());

    if (commands_.getSAMChip()->getCardType() == "SAM_AV2")
    {
        ev1.authenticateAES(keyno); // this should be removed, we keep it as a safekeeper for now to easer auth error analyze.
        const auto rndPcd = RandomHelper::bytes(16);

        // activate offline crypto with SAM
        auto samAV2Cmd =
            std::dynamic_pointer_cast<SAMAV2ISO7816Commands>(commands_.getSAMChip()->getCommands());
        samAV2Cmd->activateOfflineKey(storage_->getKeySlot(), key->getKeyVersion(),
                                    diversify);

        // Start DESFireEV2 auth
        ByteVector cmd = {keyno, 0}; // LenCap
        auto response  = exchange(DFEV2_INS_AUTHENTICATE_EV2_FIRST, cmd);
        EXCEPTION_ASSERT_WITH_LOG(response.getData().size() > 0, LibLogicalAccessException,
                                "Response is too short");

        // Get RNDB
        const auto rndPicc = samAV2Cmd->decipherOfflineData(response.getData());
        EXCEPTION_ASSERT_WITH_LOG(rndPicc.size() >= 16, LibLogicalAccessException,
                                "Response is too short");

        // Get challenge_resp
        auto challenge_resp = DESFireEV2Crypto::get_challenge_response(rndPicc, rndPcd);
        challenge_resp      = samAV2Cmd->encipherOfflineData(challenge_resp);
        EXCEPTION_ASSERT_WITH_LOG(challenge_resp.size() >= 0x20, LibLogicalAccessException,
                                "Response is too short");

        response = exchange(DF_INS_ADDITIONAL_FRAME, challenge_resp);
        EXCEPTION_ASSERT_WITH_LOG(response.getData().size() >= 32, LibLogicalAccessException,
                                "Response is too short");

        auto decdata = samAV2Cmd->decipherOfflineData(response.getData());
        auto ti      = DESFireEV2Crypto::auth_ev2_part2(decdata, rndPcd);

        crypto->setTI(ti);
        crypto->setCmdCtr(0);
        crypto->generateSessionKey(rndPcd, rndPicc, [samAV2Cmd](const ByteVector &data) {
            return samAV2Cmd->cmacOffline(data);
        });
    }
    else
    {
        ByteVector cmd = {keyno, 0}; // LenCap
        auto response  = exchange(DFEV2_INS_AUTHENTICATE_EV2_FIRST, cmd);
        EXCEPTION_ASSERT_WITH_LOG(response.getData().size() > 0, LibLogicalAccessException,
                                "Response is too short");

        bool suppresssm = crypto->d_currentAid == 0 && keyno > 0 && !storage_->getIsAbsolute(); // should only match Originality Keys
        auto command = authenticateP1(key, response.getData(), diversify, true, true, suppresssm);
        ByteVector rndap;
        try
        {
            auto result = exchange(DF_INS_ADDITIONAL_FRAME, command);
            if (result.getData().size() < 8)
            {
                THROW_EXCEPTION_WITH_LOG(CardException, "DESFire authentication P2 failed: wrong length.");
            }
            rndap = result.getData();
        }
        catch (CardException&)
        {
            rndap = { commands_.getISO7816ReaderCardAdapter()->getLatestSW2() };
        }

        authenticateP2(keyno, rndap, true);
    }

    crypto->d_currentKeyNo = keyno;
}

ByteVector DESFireSAMAuthentication::authenticateP1(std::shared_ptr<DESFireKey> key,
                                                    ByteVector rndb,
                                                    ByteVector diversify,
                                                    bool evxauth,
                                                    bool authfirst,
                                                    bool suppresssm) const
{
    unsigned char p1 = 0x00;
    ByteVector data(2);
    const auto &ks = storage_;
    data[0] = ks->getKeySlot();
    data[1] = key->getKeyVersion();
    if (evxauth)
    {
        data.push_back(0x00); // EV2 auth. 0x01 LRP auth but this is not supported on LLA atm.
    }
    data.insert(data.end(), rndb.begin(), rndb.end());

    if (std::dynamic_pointer_cast<NXPKeyDiversification>(key->getKeyDiversification()))
    {
        p1 |= 0x01;
        if (std::dynamic_pointer_cast<NXPAV2KeyDiversification>(
                key->getKeyDiversification()))
            p1 |= 0x10;
        data.insert(data.end(), diversify.begin(), diversify.end());
    }

    if (!ks->getIsAbsolute())
    {
        p1 |= 0x02; // Use Key Slot as a relative DESFire Key Number instead
    }

    if (evxauth)
    {
        p1 |= 0x80;
        if (!authfirst)
        {
            p1 = 0x40;
        }
    }
    if (suppresssm)
    {
        p1 |= 0x20; // Suppress Secure Messaging (for Originality Check)
    }

    ByteVector cmd_vector = {
        0x80, 0x0a, p1, 0x00, static_cast<unsigned char>(data.size()), 0x00};
    cmd_vector.insert(cmd_vector.end() - 1, data.begin(), data.end());

    int trytoreconnect = 0;
    ByteVector apduresult;
    do
    {
        try
        {
            if (commands_.getSAMChip()->getCardType() == "SAM_AV1")
                apduresult = std::dynamic_pointer_cast<
                                 SAMCommands<KeyEntryAV1Information, SETAV1>>(
                                 commands_.getSAMChip()->getCommands())
                                 ->transmit(cmd_vector);
            else if (commands_.getSAMChip()->getCardType() == "SAM_AV2" || commands_.getSAMChip()->getCardType() == "SAM_AV3")
                apduresult = std::dynamic_pointer_cast<
                                 SAMCommands<KeyEntryAV2Information, SETAV2>>(
                                 commands_.getSAMChip()->getCommands())
                                 ->transmit(cmd_vector, true, false, true);
            break;
        }
        catch (CardException &ex)
        {
            if (trytoreconnect > 5 || ex.error_code() != CardException::WRONG_P1_P2 ||
                !std::dynamic_pointer_cast<NXPKeyDiversification>(
                    key->getKeyDiversification()))
                std::rethrow_exception(std::current_exception());

            // SAM av2 often fail even if parameters are correct for during
            // diversification av2
            LOG(LogLevel::WARNINGS) << "try to auth with SAM P1: " << trytoreconnect;
            commands_.getSAMChip()
                ->getCommands()
                ->getReaderCardAdapter()
                ->getDataTransport()
                ->getReaderUnit()
                ->reconnect(0);
        }
        ++trytoreconnect;
    } while (true);

    if (apduresult.size() <= 2)
        THROW_EXCEPTION_WITH_LOG(CardException, "sam authenticate P1 failed.");

    return ByteVector(apduresult.begin(), apduresult.end() - 2);
}

void DESFireSAMAuthentication::authenticateP2(unsigned char keyno,
                                            ByteVector rndap, bool ev2) const
{
    std::shared_ptr<DESFireCrypto> crypto = commands_.getDESFireChip()->getCrypto();
    ByteVector cmd_vector = {0x80, 0x0a, 0x00, 0x00, static_cast<uint8_t>(rndap.size())};
    cmd_vector.insert(cmd_vector.end(), rndap.begin(), rndap.end());
    ByteVector apduresult;
    if (commands_.getSAMChip()->getCardType() == "SAM_AV1")
        apduresult =
            std::dynamic_pointer_cast<SAMCommands<KeyEntryAV1Information, SETAV1>>(
                commands_.getSAMChip()->getCommands())
                ->transmit(cmd_vector);
    else if (commands_.getSAMChip()->getCardType() == "SAM_AV2" || commands_.getSAMChip()->getCardType() == "SAM_AV3")
        apduresult =
            std::dynamic_pointer_cast<SAMCommands<KeyEntryAV2Information, SETAV2>>(
                commands_.getSAMChip()->getCommands())
                ->transmit(cmd_vector, false, true, true);
    if (apduresult.size() != 2 || apduresult[0] != 0x90 || apduresult[1] != 0x00)
        THROW_EXCEPTION_WITH_LOG(CardException, "sam authenticate P2 failed.");

    if (commands_.getSAMChip()->getCardType() == "SAM_AV1")
    {
        crypto->d_sessionKey =
            std::dynamic_pointer_cast<SAMCommands<KeyEntryAV1Information, SETAV1>>(
                commands_.getSAMChip()->getCommands())
                ->dumpSessionKey();
    }
    else if (commands_.getSAMChip()->getCardType() == "SAM_AV2" || commands_.getSAMChip()->getCardType() == "SAM_AV3")
    {
        auto data = std::dynamic_pointer_cast<SAMCommands<KeyEntryAV2Information, SETAV2>>(
                        commands_.getSAMChip()->getCommands())->dumpSessionKey();
        crypto->d_sessionKey = data;
    }
    crypto->d_currentKeyNo = keyno;
    if (ev2)
    {
        auto crypto = std::dynamic_pointer_cast<DESFireEV2Crypto>(commands_.getDESFireChip()->getCrypto());
        auto data = crypto->d_sessionKey;
        security::SecureZeroGuard dataGuard{&data};
        EXCEPTION_ASSERT_WITH_LOG(data.size() >= 38, LibLogicalAccessException,
                                "Response is too short");

        crypto->d_macSessionKey = ByteVector(data.begin() + 16, data.begin() + 32);
        crypto->setTI(ByteVector(data.begin() + 32, data.begin() + 36));
        crypto->setCmdCtr(static_cast<uint16_t>(data.at(36) << 8 | data.at(37)));
        crypto->d_sessionKey = ByteVector(data.begin(), data.begin() + 16);

        LOG(LogLevel::DEBUGS) << "DESFireEV2 sam_authenticate_p2 done.";
    }
}

}
