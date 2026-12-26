/**
 * \file desfirefixedappiso7816commands.cpp
 * \brief Commands of the cards which work like a DESFire EV2, but with a single application
 * created in factory (DESFire Light, NTAG DNA).
 */

#include <logicalaccess/plugins/readers/iso7816/commands/desfirefixedappiso7816commands.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev2crypto.hpp>
#include <logicalaccess/plugins/crypto/signature_helper.hpp>

#include <algorithm>

namespace logicalaccess
{
namespace
{
// The name of the card level
const ByteVector CARD_NAME = {0xD2, 0x76, 0x00, 0x00, 0x85, 0x01, 0x00};

// Once encrypted (padding and MAC included), it fits in the 248 bytes that the card accepts.
constexpr unsigned int MAX_DATA_LENGTH = 224;

constexpr size_t MAX_APDU_DATA_LENGTH = 255;
}

DESFireFixedAppISO7816Commands::DESFireFixedAppISO7816Commands(const std::string &cmd_type)
    : DESFireEV2ISO7816Commands(cmd_type)
{
}

void DESFireFixedAppISO7816Commands::selectApplication(unsigned int aid)
{
    EXCEPTION_ASSERT_WITH_LOG(aid == 0 || aid == DESFIRE_FIXED_APPLICATION_AID,
                              LibLogicalAccessException,
                              "This card has a single application, its identifier is 1.");
    const auto chip = std::dynamic_pointer_cast<DESFireFixedAppChip>(getChip());
    EXCEPTION_ASSERT_WITH_LOG(chip, LibLogicalAccessException,
                              "The chip has no fixed application.");

    // Like any selection, it ends the transaction and the authentication even if it fails.
    resetApplicationTransactionState();
    chip->getCrypto()->invalidateAuthentication();
    getISO7816Commands()->selectFile(P1_SELECT_BY_DFNAME, P2_RETURN_NO_FCI,
                                     aid == 0 ? CARD_NAME : chip->getApplicationName());
    // A SAM is not told: it has nothing for an application without DESFire identifier.
    chip->getCrypto()->selectApplication(aid);
}

void DESFireFixedAppISO7816Commands::selectApplication(unsigned int, unsigned int)
{
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "This card has a single application.");
}

ByteVector DESFireFixedAppISO7816Commands::readData(unsigned char fileno, unsigned int offset,
                                                    unsigned int length, EncryptionMode mode)
{
    if (length == 0)
    {
        const unsigned int size = getFileLength(fileno);
        EXCEPTION_ASSERT_WITH_LOG(offset < size, LibLogicalAccessException,
                                  "The offset is out of the file.");
        length = size - offset;
    }

    ByteVector data;
    while (data.size() < length)
    {
        const auto done            = static_cast<unsigned int>(data.size());
        const unsigned int request = (std::min)(MAX_DATA_LENGTH, length - done);
        const ByteVector part =
            DESFireEV2ISO7816Commands::readData(fileno, offset + done, request, mode);
        EXCEPTION_ASSERT_WITH_LOG(part.size() == request, LibLogicalAccessException,
                                  "The card returned an unexpected length.");
        data.insert(data.end(), part.begin(), part.end());
    }
    return data;
}

void DESFireFixedAppISO7816Commands::writeData(unsigned char fileno, unsigned int offset,
                                               const ByteVector &data, EncryptionMode mode)
{
    EXCEPTION_ASSERT_WITH_LOG(!data.empty(), LibLogicalAccessException, "No data to write.");
    for (size_t done = 0; done < data.size(); done += MAX_DATA_LENGTH)
    {
        const size_t size = (std::min)(static_cast<size_t>(MAX_DATA_LENGTH), data.size() - done);
        DESFireEV2ISO7816Commands::writeData(
            fileno, static_cast<unsigned int>(offset + done),
            ByteVector(data.begin() + done, data.begin() + done + size), mode);
    }
}

void DESFireFixedAppISO7816Commands::enableRandomID()
{
    setCardConfiguration(0x00, {0x02});
}

void DESFireFixedAppISO7816Commands::setFailedAuthenticationLimit(bool enabled,
                                                                  std::uint16_t limit,
                                                                  std::uint16_t decrement)
{
    EXCEPTION_ASSERT_WITH_LOG(!enabled || limit != 0, LibLogicalAccessException,
                              "The limit of failed authentications cannot be null.");
    setCardConfiguration(0x0A,
                         {static_cast<unsigned char>(enabled ? 0x01 : 0x00),
                          static_cast<unsigned char>(limit & 0xFF),
                          static_cast<unsigned char>(limit >> 8),
                          static_cast<unsigned char>(decrement & 0xFF),
                          static_cast<unsigned char>(decrement >> 8)});
}

void DESFireFixedAppISO7816Commands::setStrongBackModulation(bool strong)
{
    setCardConfiguration(0x0B, {static_cast<unsigned char>(strong ? 0x01 : 0x00)});
}

bool DESFireFixedAppISO7816Commands::performECCOriginalityCheck()
{
    return SignatureHelper::verify_ecdsa_secp224r1(getDESFireChip()->getChipIdentifier(),
                                                   readSignature(0x00), getOriginalityKey());
}

bool DESFireFixedAppISO7816Commands::isAuthenticated() const
{
    return usesEV2Crypto(getDESFireChip()->getCrypto()->d_auth_method);
}

ByteVector DESFireFixedAppISO7816Commands::transmitProtected(unsigned char cmd,
                                                             const ByteVector &header,
                                                             const ByteVector &data,
                                                             EncryptionMode mode)
{
    if (isAuthenticated() && mode == CM_ENCRYPT)
        return transmit_full(cmd, data, header).getData();

    ByteVector command = header;
    command.insert(command.end(), data.begin(), data.end());
    if (!isAuthenticated())
        return transmit_plain(cmd, command).getData();
    if (mode == CM_MAC)
        return transmit(cmd, command).getData();

    // In clear, the card still counts the command.
    return DESFireEV2ISO7816Commands::handleReadCmd(cmd, command, CM_PLAIN).getData();
}

void DESFireFixedAppISO7816Commands::setCardConfiguration(unsigned char option,
                                                          const ByteVector &data)
{
    EXCEPTION_ASSERT_WITH_LOG(isAuthenticated(), LibLogicalAccessException,
                              "The settings of the card require an authentication.");
    transmitProtected(DFEV1_INS_SET_CONFIGURATION, {option}, data);
}

size_t DESFireFixedAppISO7816Commands::getWriteFrameLength() const
{
    return MAX_APDU_DATA_LENGTH;
}

unsigned char DESFireFixedAppISO7816Commands::getCardInstruction(unsigned char cmd) const
{
    switch (cmd)
    {
    case DF_INS_READ_DATA: return 0xAD;
    case DF_INS_WRITE_DATA: return 0x8D;
    case DF_INS_READ_RECORDS: return 0xAB;
    case DF_INS_WRITE_RECORD: return 0x8B;
    case 0xDB: return 0xBA; // UpdateRecord
    default: return cmd;
    }
}

ISO7816Response DESFireFixedAppISO7816Commands::handleReadCmd(unsigned char cmd,
                                                              const ByteVector &data,
                                                              EncryptionMode mode)
{
    return DESFireEV2ISO7816Commands::handleReadCmd(getCardInstruction(cmd), data, mode);
}

ByteVector DESFireFixedAppISO7816Commands::handleReadData(unsigned char err,
                                                          const ByteVector &firstMsg,
                                                          unsigned int length,
                                                          EncryptionMode mode)
{
    // Without authentication, the card answers in clear whatever the mode of the file.
    return DESFireEV2ISO7816Commands::handleReadData(err, firstMsg, length,
                                                     isAuthenticated() ? mode : CM_PLAIN);
}

void DESFireFixedAppISO7816Commands::handleWriteData(unsigned char cmd,
                                                     const ByteVector &parameters,
                                                     const ByteVector &data, EncryptionMode mode)
{
    EXCEPTION_ASSERT_WITH_LOG(parameters.size() + data.size() <= MAX_APDU_DATA_LENGTH,
                              LibLogicalAccessException, "Too much data for one command.");
    if (isAuthenticated())
    {
        DESFireEV2ISO7816Commands::handleWriteData(getCardInstruction(cmd), parameters, data,
                                                   mode);
        return;
    }

    ByteVector command = parameters;
    command.insert(command.end(), data.begin(), data.end());
    transmit_plain(getCardInstruction(cmd), command);
}
}
