/**
 * \file osdpreaderprovider.cpp
 * \author Adrien J. <adrien-dev@islog.com>
 * \brief Reader Provider OSDP.
 */

#include <logicalaccess/plugins/readers/osdp/osdpcommands.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/crypto/tomcrypt.h>
#include <openssl/rand.h>
#include <thread>
#include <algorithm>
#include <chrono>

namespace logicalaccess
{
namespace
{
/// Bytes around the fragment of an OSDP_FILETRANSFER command: packet header, security
/// block, command code, transfer header, padding, MAC and CRC.
const uint32_t FILE_TRANSFER_OVERHEAD = 5 + 2 + 1 + 11 + 16 + 4 + 2;
const uint32_t FILE_TRANSFER_DEFAULT_FRAGMENT = 128;
/// Every peripheral has to accept messages of this size.
const uint16_t MINIMUM_MESSAGE_SIZE = 128;
const uint32_t FILE_TRANSFER_MAX_FRAGMENT     = 1024;
/// How long a peripheral may keep on asking to wait, once it received the whole file.
const std::chrono::seconds FILE_TRANSFER_FINISHING_TIMEOUT(60);

uint16_t readUInt16(const ByteVector &data, size_t offset)
{
    return static_cast<uint16_t>(data[offset] | (data[offset + 1] << 8));
}

uint32_t readUInt32(const ByteVector &data, size_t offset)
{
    return static_cast<uint32_t>(readUInt16(data, offset)) |
           (static_cast<uint32_t>(readUInt16(data, offset + 2)) << 16);
}

void appendUInt16(ByteVector &data, uint16_t value)
{
    data.push_back(static_cast<uint8_t>(value & 0xff));
    data.push_back(static_cast<uint8_t>((value >> 8) & 0xff));
}

s_ftstat parseFileTransferStatus(const ByteVector &data)
{
    EXCEPTION_ASSERT_WITH_LOG(data.size() == 7, LibLogicalAccessException,
                              "Data size do not match OSDP_FTSTAT response");
    s_ftstat ftstat;
    ftstat.action       = data[0];
    ftstat.delay        = readUInt16(data, 1);
    ftstat.statusDetail = static_cast<FileTransferStatus>(
        static_cast<int16_t>(readUInt16(data, 3)));
    ftstat.updateMsgMax = readUInt16(data, 5);
    return ftstat;
}

bool isFileTransferError(const s_ftstat &ftstat)
{
    return static_cast<int16_t>(ftstat.statusDetail) < 0;
}

std::string getNakReason(const ByteVector &data)
{
    switch (data.empty() ? 0 : data[0])
    {
    case 0x01: return "bad CRC or checksum";
    case 0x02: return "invalid command length";
    case 0x03: return "unknown command";
    case 0x04: return "unexpected sequence number";
    case 0x05: return "unsupported security block";
    case 0x06: return "encrypted communication required";
    case 0x07: return "unsupported biometric type";
    case 0x08: return "unsupported biometric format";
    case 0x09: return "unable to process the command";
    default: return "unspecified reason";
    }
}
}

void OSDPCommands::initCommands(unsigned char address, bool installMode)
{
    m_channel.reset(new OSDPChannel());
    m_channel->setAddress(address);
    m_channel->setInstallMode(installMode);
}

std::shared_ptr<OSDPChannel> OSDPCommands::poll() const
{
    m_channel->setData(ByteVector());
    m_channel->setCommandsType(OSDP_POLL);

    auto poll = stransmit();

    LOG(LogLevel::INFOS) << "Reader poll command: " << std::hex
                         << poll->getCommandsType();

    ByteVector &data = poll->getData();
    if (poll->getCommandsType() == OSDP_XRD)
    {
        if (data.size() > 2 && data[0] == 0x01 && data[1] == 0x01) // osdp_PRES
        {
            if (data.size() > 3 && data[3] == 0x00)
            {
                if (handleCardRemovedEvent != nullptr)
                {
                    handleCardRemovedEvent(data[2]);
                }
            }
            else if (handleCardEvent != nullptr)
            {
                handleCardEvent(data[2], ByteVector(), 0);
            }
        }
        else if (data.size() >= 6 && data[0] == 0x00 && data[1] == 0x02) // osdp_PR00CIRR
        {
            // Lengths of the CSN and of the protocol data. Some readers only fill the
            // second one, with the length of the CSN.
            size_t csnLength = data[4];
            if (csnLength == 0 || data.size() != 6 + csnLength + data[5])
            {
                csnLength = data[5];
            }
            ByteVector tmp_csn;
            if (data.size() >= 6 + csnLength)
            {
                tmp_csn = ByteVector(data.begin() + 6, data.begin() + 6 + csnLength);
            }
            if (handleCardEvent != nullptr)
            {
                handleCardEvent(data[2], tmp_csn, static_cast<uint16_t>(tmp_csn.size() * 8));
            }
        }
    }
    else if (poll->getCommandsType() == OSDP_RAW)
    {
        if (data.size() >= sizeof(t_carddata_raw) - OSDP_EVENT_MAX_LEN && data.size() <= sizeof(t_carddata_raw))
        {
            s_carddata_raw carddata = {};
            memcpy(&carddata, &data[0], data.size());
            
            if (carddata.bitCount > 0)
            {
                uint16_t byteCount = (carddata.bitCount + 7) / 8;
                if (byteCount <= data.size() - (sizeof(t_carddata_raw) - OSDP_EVENT_MAX_LEN))
                {
                    ByteVector tmp_csn(carddata.data, carddata.data + byteCount);
                    if (handleCardEvent != nullptr)
                    {
                        handleCardEvent(carddata.readerNumber, tmp_csn, carddata.bitCount);
                    }
                }
            }
        }
        else
        {
            LOG(LogLevel::ERRORS) << "Bad buffer size for OSDP_RAW response.";
        }
    }
    else if (poll->getCommandsType() == OSDP_FMT)
    {
        if (data.size() >= sizeof(t_carddata_fmt) - OSDP_EVENT_MAX_LEN && data.size() <= sizeof(t_carddata_fmt))
        {
            s_carddata_fmt carddata = {};
            memcpy(&carddata, &data[0], data.size());
            
            if (carddata.characterCount > 0 && carddata.characterCount <= data.size() - (sizeof(t_carddata_fmt) - OSDP_EVENT_MAX_LEN))
            {
                ByteVector tmp_csn(carddata.data, carddata.data + carddata.characterCount);
                if (carddata.readDirection == ReadDirection::ReverseRead)
                {
                    std::reverse(tmp_csn.begin(), tmp_csn.end());
                }
                if (handleCardEvent != nullptr)
                {
                    handleCardEvent(carddata.readerNumber, tmp_csn, static_cast<uint16_t>(tmp_csn.size() * 8));
                }
            }
        }
        else
        {
            LOG(LogLevel::ERRORS) << "Bad buffer size for OSDP_FMT response.";
        }
    }
    else if (poll->getCommandsType() == OSDP_LSTATR)
    {
        auto lstatr = localStatus(poll);
        LOG(LogLevel::INFOS) << "Tamper status changed to: "
                             << static_cast<bool>(lstatr.tamperStatus != 0);
        if (handleTamperEvent != nullptr)
        {
            handleTamperEvent(lstatr.tamperStatus != 0, lstatr.powerStatus != 0);
        }
    }
    else if (poll->getCommandsType() == OSDP_ISTATR)
    {
        if (handleInputEvent != nullptr)
        {
            handleInputEvent(data);
        }
    }
    else if (poll->getCommandsType() == OSDP_OSTATR)
    {
        if (handleOutputEvent != nullptr)
        {
            handleOutputEvent(data);
        }
    }
    else if (poll->getCommandsType() == OSDP_RSTATR)
    {
        if (handleReaderTamperEvent != nullptr)
        {
            handleReaderTamperEvent(data);
        }
    }
    else if (poll->getCommandsType() == OSDP_MFGREP)
    {
        if (handleManufacturerEvent != nullptr)
        {
            handleManufacturerEvent(manufacturerReply(poll));
        }
    }
    else if (poll->getCommandsType() == OSDP_KEYPAD)
    {
        if (data.size() >= sizeof(t_keypad) - OSDP_EVENT_MAX_LEN && data.size() <= sizeof(t_keypad))
        {
            s_keypad keypad = {};
            memcpy(&keypad, &data[0], data.size());
            
            if (keypad.digitCount > 0 && keypad.digitCount <= data.size() - (sizeof(t_keypad) - OSDP_EVENT_MAX_LEN))
            {
                if (handleKeypadEvent != nullptr)
                {
                    handleKeypadEvent(
                        keypad.readerNumber,
                        ByteVector(keypad.data, keypad.data + keypad.digitCount),
                        static_cast<uint16_t>(keypad.digitCount * 8));
                }
            }
        }
        else
        {
            LOG(LogLevel::ERRORS) << "Bad buffer size for OSDP_KEYPAD response.";
        }
    }
    else if (poll->getCommandsType() == OSDP_BIOREADR)
    {
        const size_t bioLength = data.size() >= 6 ? readUInt16(data, 4) : 0;
        if (data.size() >= 6 && bioLength <= OSDP_BIOTEMPLATE_MAX_LEN &&
            data.size() == 6 + bioLength)
        {
            s_bioreadr bioreadr = {};
            bioreadr.readerNumber = data[0];
            bioreadr.status       = static_cast<BiometricStatus>(data[1]);
            bioreadr.bioType      = static_cast<BiometricType>(data[2]);
            bioreadr.bioQuality   = data[3];
            bioreadr.bioLength    = static_cast<uint16_t>(bioLength);
            std::copy(data.begin() + 6, data.end(), bioreadr.bioTemplate);

            // Also called without template: the status then tells why.
            if (handleBioReadEvent != nullptr)
            {
                handleBioReadEvent(bioreadr);
            }
        }
        else
        {
            LOG(LogLevel::ERRORS) << "Bad buffer size for OSDP_BIOREADR response.";
        }
    }
    else if (poll->getCommandsType() == OSDP_BIOMATCHR)
    {
        if (data.size() == sizeof(t_biomatchr))
        {
            s_biomatchr biomatchr;
            memcpy(&biomatchr, &data[0], sizeof(biomatchr));
            
            if (handleBioMatchEvent != nullptr)
            {
                handleBioMatchEvent(biomatchr);
            }
        }
        else
        {
            LOG(LogLevel::ERRORS) << "Bad buffer size for OSDP_BIOREADR response.";
        }
    }
    
    return poll;
}

std::shared_ptr<OSDPChannel> OSDPCommands::challenge() const
{
    m_channel->setCommandsType(OSDP_CHLNG);
    m_channel->isSCB = true;

    RAND_seed(m_channel.get(), sizeof(*(m_channel.get())));
    EXCEPTION_ASSERT_WITH_LOG(RAND_status() == 1, LibLogicalAccessException,
                              "Insufficient entropy source");
    ByteVector rnda(8);
    if (RAND_bytes(&rnda[0], static_cast<int>(rnda.size())) != 1)
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Cannot retrieve cryptographically strong bytes");
    }

    // Outside of install mode the default key is public, so never use it.
    const bool allowDefaultKey = m_channel->getInstallMode();
    ByteVector blockData(3);
    blockData[0] = allowDefaultKey ? 0x00 : 0x01;
    m_channel->setSecurityBlockData(blockData);
    m_channel->setSecurityBlockType(SCS_11);

    m_channel->setData(rnda);

    transmit();

    ByteVector data = m_channel->getData();
    EXCEPTION_ASSERT_WITH_LOG(m_channel->getCommandsType() != OSDP_NAK,
                              LibLogicalAccessException,
                              "The reader refused the secure channel: " + getNakReason(data) +
                                  ". If its key was never set, use the install mode.");
    if (data.size() != 32)
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Challenge answer is too small.");
    EXCEPTION_ASSERT_WITH_LOG(!m_channel->getSecurityBlockData().empty(),
                              LibLogicalAccessException,
                              "Challenge answer without key information.");
    const bool defaultKey = m_channel->getSecurityBlockData()[0] == 0x00;
    EXCEPTION_ASSERT_WITH_LOG(!defaultKey || allowDefaultKey, LibLogicalAccessException,
                              "The reader asks for the default key (SCBK-D), which is only "
                              "allowed in install mode.");
    ByteVector uid(data.begin(), data.begin() + 8);
    ByteVector PDChallenge(data.begin() + 8, data.begin() + 16);
    ByteVector PDCryptogram(data.begin() + 16, data.begin() + 32);
    std::shared_ptr<OSDPSecureChannel> mySecureChannel(
        new OSDPSecureChannel(uid, PDChallenge, PDCryptogram, rnda));
    m_channel->setSecureChannel(mySecureChannel);

    m_channel->getSecureChannel()->isSCBK_D = defaultKey;

    return m_channel;
}

std::shared_ptr<OSDPChannel> OSDPCommands::sCrypt() const
{
    m_channel->setCommandsType(OSDP_SCRYPT);
    m_channel->setData(m_channel->getSecureChannel()->getCPCryptogram());

    m_channel->setSecurityBlockType(SCS_13);

    ByteVector blockData(3);
    if (m_channel->getSecureChannel()->isSCBK_D)
        blockData[0] = 0x00;
    else
        blockData[0] = 0x01;
    m_channel->setSecurityBlockData(blockData);

    transmit();

    ByteVector data = m_channel->getData();
    if (m_channel->getCommandsType() != OSDP_RMAC_I || data.size() != 16)
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "The reader refused the server cryptogram.");
    m_channel->getSecureChannel()->setRMAC(data);

    return m_channel;
}

std::shared_ptr<OSDPChannel> OSDPCommands::keySet(const ByteVector& key) const
{
    ByteVector osdpCommand;
    
    m_channel->setCommandsType(OSDP_KEYSET);
    osdpCommand.push_back(0x01); // Secure Channel Base Key
    osdpCommand.push_back(static_cast<uint8_t>(key.size()));
    osdpCommand.insert(osdpCommand.end(), key.begin(), key.end());
    m_channel->setData(osdpCommand);
    auto channel = stransmit();
    if (channel->getCommandsType() == OSDP_NAK)
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "OSDP_KEYSET failed with NAK.");
    }
    else if (channel->getCommandsType() != OSDP_ACK)
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Unexpected response of OSDP_KEYSET command.");
    }
    
    return channel;
}

std::shared_ptr<OSDPChannel> OSDPCommands::led(s_led_cmd &led) const
{
    ByteVector ledConfig(sizeof(s_led_cmd));

    m_channel->setCommandsType(OSDP_LED);
    memcpy(&ledConfig[0], &led, sizeof(s_led_cmd));
    m_channel->setData(ledConfig);
    return stransmit();
}

std::shared_ptr<OSDPChannel> OSDPCommands::buz(s_buz_cmd &led) const
{
    ByteVector buzConfig(sizeof(s_buz_cmd));

    m_channel->setCommandsType(OSDP_BUZ);
    memcpy(&buzConfig[0], &led, sizeof(s_buz_cmd));
    m_channel->setData(buzConfig);
    return stransmit();
}

std::shared_ptr<OSDPChannel> OSDPCommands::text(s_text_cmd &text) const
{
    EXCEPTION_ASSERT_WITH_LOG(text.length <= OSDP_CMD_TEXT_MAX_LEN, std::invalid_argument,
                              "The text is too long.");
    m_channel->setCommandsType(OSDP_TEXT);
    auto textptr = reinterpret_cast<unsigned char*>(&text);
    ByteVector textConfig(textptr, textptr + (sizeof(s_text_cmd) - (OSDP_CMD_TEXT_MAX_LEN - text.length)));
    m_channel->setData(textConfig);
    return stransmit();
}

s_com OSDPCommands::setCommunicationSettings(uint8_t address, uint32_t baudrate) const
{
    ByteVector osdpCommand;
    
    m_channel->setCommandsType(OSDP_COMSET);
    osdpCommand.push_back(address);
    osdpCommand.push_back(static_cast<uint8_t>(baudrate & 0xff));
    osdpCommand.push_back(static_cast<uint8_t>((baudrate >> 8) & 0xff));
    osdpCommand.push_back(static_cast<uint8_t>((baudrate >> 16) & 0xff));
    osdpCommand.push_back(static_cast<uint8_t>((baudrate >> 24) & 0xff));
    m_channel->setData(osdpCommand);
    auto channel = stransmit();
    if (channel->getCommandsType() != OSDP_COM)
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Expected response type is OSDP_COM");
    }
    
    s_com com;
    ByteVector &data = channel->getData();
    if (data.size() != 5)
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Data size do not match OSDP_COM response");
    }
    com.address  = data[0];
    com.baudrate = readUInt32(data, 1);
    return com;
}

uint32_t OSDPCommands::getFileFragmentSize(uint32_t maxMessageSize)
{
    if (maxMessageSize <= FILE_TRANSFER_OVERHEAD)
        return FILE_TRANSFER_DEFAULT_FRAGMENT;
    return (std::min)(maxMessageSize - FILE_TRANSFER_OVERHEAD, FILE_TRANSFER_MAX_FRAGMENT);
}

uint16_t OSDPCommands::getReceiveBufferSize() const
{
    for (const auto &cap : pdCAP())
    {
        if (cap.functionCode == 10)
            return static_cast<uint16_t>(cap.compliance | (cap.numberOf << 8));
    }
    return 0;
}

s_ftstat OSDPCommands::fileTransfer(ByteVector file, uint8_t transferType) const
{
    uint32_t fragmentsize = FILE_TRANSFER_DEFAULT_FRAGMENT;
    try
    {
        fragmentsize = getFileFragmentSize(getReceiveBufferSize());
    }
    catch (const LibLogicalAccessException &e)
    {
        LOG(LogLevel::WARNINGS) << "Unknown receive buffer size, using the default fragment "
                                   "size: "
                                << e.what();
    }

    const uint32_t total = static_cast<uint32_t>(file.size());
    uint32_t offset      = 0;
    s_ftstat ftstat      = {};
    try
    {
        do
        {
            const uint32_t chunksize = (std::min)(total - offset, fragmentsize);
            ftstat = fileTransfer(total, offset,
                                  ByteVector(file.begin() + offset,
                                             file.begin() + offset + chunksize),
                                  transferType);
            offset += chunksize;
            if (!isFileTransferError(ftstat))
            {
                if (ftstat.updateMsgMax > 0)
                    fragmentsize = getFileFragmentSize(ftstat.updateMsgMax);
                if (ftstat.delay > 0)
                    std::this_thread::sleep_for(std::chrono::milliseconds(ftstat.delay));
            }
        } while (offset < total && !isFileTransferError(ftstat));

        // The peripheral has everything but may still be processing it: ask again, with
        // empty fragments (or polls if it wants to), until it gives a final status.
        const auto deadline =
            std::chrono::steady_clock::now() + FILE_TRANSFER_FINISHING_TIMEOUT;
        while (ftstat.statusDetail == FileTransferStatus::Finishing)
        {
            EXCEPTION_ASSERT_WITH_LOG(std::chrono::steady_clock::now() < deadline,
                                      LibLogicalAccessException,
                                      "The file transfer never finished.");
            if (ftstat.delay == 0)
                std::this_thread::sleep_for(std::chrono::milliseconds(50));

            if (ftstat.action & 0x04)
            {
                auto answer = poll();
                if (answer->getCommandsType() == OSDP_FTSTAT)
                    ftstat = parseFileTransferStatus(answer->getData());
            }
            else
            {
                ftstat = fileTransfer(total, total, ByteVector(), transferType);
            }
            if (!isFileTransferError(ftstat) && ftstat.delay > 0)
                std::this_thread::sleep_for(std::chrono::milliseconds(ftstat.delay));
        }
    }
    catch (const std::exception &)
    {
        try
        {
            abort();
        }
        catch (const std::exception &e)
        {
            LOG(LogLevel::WARNINGS) << "Cannot abort the file transfer: " << e.what();
        }
        throw;
    }
    return ftstat;
}

s_ftstat OSDPCommands::fileTransfer(uint32_t totalSize, uint32_t offset, ByteVector fragment, uint8_t transferType) const
{
    ByteVector osdpCommand;
    
    m_channel->setCommandsType(OSDP_FILETRANSFER);
    osdpCommand.push_back(transferType);
    osdpCommand.push_back(static_cast<uint8_t>(totalSize & 0xff));
    osdpCommand.push_back(static_cast<uint8_t>((totalSize >> 8) & 0xff));
    osdpCommand.push_back(static_cast<uint8_t>((totalSize >> 16) & 0xff));
    osdpCommand.push_back(static_cast<uint8_t>((totalSize >> 24) & 0xff));
    osdpCommand.push_back(static_cast<uint8_t>(offset & 0xff));
    osdpCommand.push_back(static_cast<uint8_t>((offset >> 8) & 0xff));
    osdpCommand.push_back(static_cast<uint8_t>((offset >> 16) & 0xff));
    osdpCommand.push_back(static_cast<uint8_t>((offset >> 24) & 0xff));
    osdpCommand.push_back(static_cast<uint8_t>(fragment.size() & 0xff));
    osdpCommand.push_back(static_cast<uint8_t>((fragment.size() >> 8) & 0xff));
    osdpCommand.insert(osdpCommand.end(), fragment.begin(), fragment.end());
    m_channel->setData(osdpCommand);
    auto channel = stransmit();
    if (channel->getCommandsType() == OSDP_NAK)
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "File Transfer ended with an OSDP_NAK response.");
    }
    else if (channel->getCommandsType() != OSDP_FTSTAT)
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Expected response type is OSDP_FTSTAT");
    }
    
    return parseFileTransferStatus(channel->getData());
}

std::shared_ptr<OSDPChannel> OSDPCommands::getProfile() const
{
    ByteVector osdpCommand;

    m_channel->setCommandsType(OSDP_XWR);
    osdpCommand.push_back(0x00); // XRW_PROFILE 0x00
    osdpCommand.push_back(0x01); // XRW_PCMND 0x01 Get Profile Setting
    m_channel->setData(osdpCommand);
    return stransmit();
}

std::shared_ptr<OSDPChannel> OSDPCommands::setProfile(unsigned char profile) const
{
    ByteVector osdpCommand;

    m_channel->setCommandsType(OSDP_XWR);
    osdpCommand.push_back(0x00);    // XRW_PROFILE 0x00
    osdpCommand.push_back(0x02);    // XRW_PCMND 0x01 Set Profile Setting
    osdpCommand.push_back(profile); // Set profile
    // Configuration of the mode, always 0 with Mode-01. With Mode-00, cards are reported
    // with OSDP_RAW / OSDP_FMT rather than with the Read Card Info Report.
    osdpCommand.push_back(0x00);
    m_channel->setData(osdpCommand);
    return stransmit();
}

s_pdid_report OSDPCommands::pdID() const
{
    ByteVector osdpCommand;

    m_channel->setCommandsType(OSDP_ID);
    osdpCommand.push_back(0x00);
    m_channel->setData(osdpCommand);
    auto id = stransmit();
    if (id->getCommandsType() != OSDP_PDID)
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Expected response type is OSDP_PDID");
    }
    
    s_pdid_report pdid;
    ByteVector &data = id->getData();
    if (data.size() != 12)
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Data size do not match OSDP_PDID response");
    }
    
    pdid.vendorCode1   = data[0];
    pdid.vendorCode2   = data[1];
    pdid.vendorCode3   = data[2];
    pdid.modelNumber   = data[3];
    pdid.version       = data[4];
    pdid.serialNumber  = readUInt32(data, 5);
    pdid.firmwareMajor = data[9];
    pdid.firmwareMinor = data[10];
    pdid.firmwareBuild = data[11];
    return pdid;
}

std::vector<s_pdcap_report> OSDPCommands::pdCAP() const
{
    ByteVector osdpCommand;

    m_channel->setCommandsType(OSDP_CAP);
    osdpCommand.push_back(0x00);
    m_channel->setData(osdpCommand);
    auto cap = stransmit();
    if (cap->getCommandsType() != OSDP_PDCAP)
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Expected response type is OSDP_PDCAP");
    }
    
    std::vector<s_pdcap_report> pdcaps;
    ByteVector &data = cap->getData();
    if ((data.size() % sizeof(t_pdcap_report)) != 0)
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Data size is not aligned with OSDP_PDCAP response");
    }
    
    for (size_t i = 0; i < data.size(); i += sizeof(t_pdcap_report))
    {
        s_pdcap_report pdcap;
        memcpy(&pdcap, &data[i], sizeof(pdcap));
        pdcaps.push_back(pdcap);
    }
    
    return pdcaps;
}

s_lstat_report OSDPCommands::localStatus() const
{
    m_channel->setCommandsType(OSDP_LSTAT);
    m_channel->setData(ByteVector());
    auto channel = stransmit();
    return localStatus(channel);
}

s_lstat_report OSDPCommands::localStatus(std::shared_ptr<OSDPChannel> channel) const
{
    if (channel->getCommandsType() != OSDP_LSTATR)
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Expected response type is OSDP_LSTATR");
    }
    
    s_lstat_report lstatr;
    ByteVector &data = channel->getData();
    if (data.size() != sizeof(lstatr))
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Data size do not match OSDP_LSTATR response");
    }
    
    memcpy(&lstatr, &data[0], sizeof(lstatr));
    return lstatr;
}

ByteVector OSDPCommands::inputStatus() const
{
    m_channel->setCommandsType(OSDP_ISTAT);
    m_channel->setData(ByteVector());
    auto channel = stransmit();
    return inputStatus(channel);
}

ByteVector OSDPCommands::inputStatus(std::shared_ptr<OSDPChannel> channel) const
{
    if (channel->getCommandsType() != OSDP_ISTATR)
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Expected response type is OSDP_ISTATR");
    }
    
    return channel->getData();
}

ReaderTamperStatus OSDPCommands::readerTamperStatus() const
{
    m_channel->setCommandsType(OSDP_RSTAT);
    m_channel->setData(ByteVector());
    auto channel = stransmit();
    return readerTamperStatus(channel);
}

ReaderTamperStatus OSDPCommands::readerTamperStatus(std::shared_ptr<OSDPChannel> channel) const
{
    if (channel->getCommandsType() != OSDP_RSTATR)
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Expected response type is OSDP_RSTATR");
    }
    
    if (channel->getData().empty())
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Data size do not match OSDP_RSTATR response");
    }
    
    return static_cast<ReaderTamperStatus>(channel->getData()[0]);
}

ByteVector OSDPCommands::outputStatus() const
{
    m_channel->setCommandsType(OSDP_OSTAT);
    m_channel->setData(ByteVector());
    auto channel = stransmit();
    return outputStatus(channel);
}

ByteVector OSDPCommands::outputStatus(std::shared_ptr<OSDPChannel> channel) const
{
    if (channel->getCommandsType() != OSDP_OSTATR)
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Expected response type is OSDP_OSTATR");
    }
    
    return channel->getData();
}

std::shared_ptr<OSDPChannel> OSDPCommands::abort() const
{
    m_channel->setCommandsType(OSDP_ABORT);
    m_channel->setData(ByteVector());
    auto channel = stransmit();
    if (channel->getCommandsType() == OSDP_NAK)
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "OSDP_ABORT failed with NAK.");
    }
    else if (channel->getCommandsType() != OSDP_ACK)
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Unexpected response of OSDP_ABORT command.");
    }
    
    return channel;
}

std::shared_ptr<OSDPChannel> OSDPCommands::bioRead(BiometricType type, BiometricFormat format, uint8_t quality, uint8_t reader) const
{
    ByteVector osdpCommand;

    m_channel->setCommandsType(OSDP_BIOREAD);
    osdpCommand.push_back(reader);
    osdpCommand.push_back(static_cast<uint8_t>(type));
    osdpCommand.push_back(static_cast<uint8_t>(format));
    osdpCommand.push_back(quality);
    
    m_channel->setData(osdpCommand);
    return stransmit();
}

std::shared_ptr<OSDPChannel> OSDPCommands::bioMatch(BiometricType type, BiometricFormat format, uint8_t quality, ByteVector& bioTemplate, uint8_t reader) const
{
    ByteVector osdpCommand;

    m_channel->setCommandsType(OSDP_BIOMATCH);
    osdpCommand.push_back(reader);
    osdpCommand.push_back(static_cast<uint8_t>(type));
    osdpCommand.push_back(static_cast<uint8_t>(format));
    osdpCommand.push_back(quality);
    osdpCommand.push_back(static_cast<unsigned char>(bioTemplate.size() & 0xff));
    osdpCommand.push_back(static_cast<unsigned char>((bioTemplate.size() >> 8) & 0xff));
    osdpCommand.insert(osdpCommand.end(), bioTemplate.begin(), bioTemplate.end());
    
    m_channel->setData(osdpCommand);
    return stransmit();
}

std::shared_ptr<OSDPChannel> OSDPCommands::getPIVData(s_pivdata& data) const
{
    ByteVector osdpCommand;

    m_channel->setCommandsType(OSDP_PIVDATA);
    EXCEPTION_ASSERT_WITH_LOG(!data.shortOffset || data.dataOffset <= 0xff,
                              LibLogicalAccessException,
                              "This PIV data offset does not fit in 1 byte.");
    osdpCommand = {data.objectId1, data.objectId2, data.objectId3, data.elementId,
                   static_cast<uint8_t>(data.dataOffset & 0xff)};
    if (!data.shortOffset)
    {
        osdpCommand.push_back(static_cast<uint8_t>(data.dataOffset >> 8));
    }

    m_channel->setData(osdpCommand);
    return stransmit();
}

ByteVector OSDPCommands::readPIVData(const s_pivdata &data,
                                     std::chrono::milliseconds timeout) const
{
    s_pivdata request = data;
    return receiveMultiPart(checkNotNak(getPIVData(request), "OSDP_PIVDATA"), OSDP_PIVDATAR,
                            timeout);
}

PIVDataObject OSDPCommands::readPIVObject(uint32_t objectId, uint8_t elementId,
                                          std::chrono::milliseconds timeout) const
{
    s_pivdata request  = {};
    request.objectId1  = static_cast<uint8_t>(objectId >> 16);
    request.objectId2  = static_cast<uint8_t>(objectId >> 8);
    request.objectId3  = static_cast<uint8_t>(objectId);
    request.elementId  = elementId;
    return PIVDataObject::fromElement(objectId, elementId, readPIVData(request, timeout));
}

ByteVector OSDPCommands::generalAuthenticate(const s_card_key &key, const ByteVector &data,
                                             std::chrono::milliseconds timeout,
                                             bool countReferences) const
{
    return authenticateCard(OSDP_GENAUTH, OSDP_GENAUTHR, key, data, timeout, countReferences);
}

ByteVector OSDPCommands::challengeAuthenticate(const s_card_key &key,
                                               const ByteVector &challenge,
                                               std::chrono::milliseconds timeout,
                                               bool countReferences) const
{
    return authenticateCard(OSDP_CRAUTH, OSDP_CRAUTHR, key, challenge, timeout,
                            countReferences);
}

ByteVector OSDPCommands::authenticateCard(OSDPCommandsType command, OSDPCommandsType reply,
                                          const s_card_key &key, const ByteVector &data,
                                          std::chrono::milliseconds timeout,
                                          bool countReferences) const
{
    // The references of the algorithm and of the key are only in the first fragment.
    const ByteVector references = {key.algorithm, key.key};
    ByteVector payload          = countReferences ? references : ByteVector();
    payload.insert(payload.end(), data.begin(), data.end());
    EXCEPTION_ASSERT_WITH_LOG(!data.empty() && payload.size() <= 0xffff,
                              LibLogicalAccessException,
                              "Invalid length for a card authentication.");

    uint16_t bufferSize = 0;
    try
    {
        bufferSize = getReceiveBufferSize();
    }
    catch (const LibLogicalAccessException &e)
    {
        LOG(LogLevel::WARNINGS) << "Unknown receive buffer size: " << e.what();
    }
    const size_t maxLength =
        getFileFragmentSize(bufferSize != 0 ? bufferSize : MINIMUM_MESSAGE_SIZE);
    std::shared_ptr<OSDPChannel> answer;
    for (size_t offset = 0; offset < payload.size();)
    {
        const size_t length = (std::min)(maxLength, payload.size() - offset);
        ByteVector osdpCommand;
        appendUInt16(osdpCommand, static_cast<uint16_t>(payload.size()));
        appendUInt16(osdpCommand, static_cast<uint16_t>(offset));
        appendUInt16(osdpCommand, static_cast<uint16_t>(length));
        if (offset == 0 && !countReferences)
        {
            osdpCommand.insert(osdpCommand.end(), references.begin(), references.end());
        }
        osdpCommand.insert(osdpCommand.end(), payload.begin() + offset,
                           payload.begin() + offset + length);
        offset += length;

        m_channel->setCommandsType(command);
        m_channel->setData(osdpCommand);
        answer = checkNotNak(stransmit(), "Card authentication");
        if (offset < payload.size() && answer->getCommandsType() != OSDP_ACK)
        {
            abortQuietly();
            THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                     "Card authentication interrupted by the reader.");
        }
    }
    return receiveMultiPart(answer, reply, timeout);
}

ByteVector OSDPCommands::receiveMultiPart(std::shared_ptr<OSDPChannel> answer,
                                          OSDPCommandsType reply,
                                          std::chrono::milliseconds timeout) const
{
    ByteVector message;
    size_t total  = 0; // Unknown until the first fragment
    auto deadline = std::chrono::steady_clock::now() + timeout;
    try
    {
        for (;;)
        {
            if (answer->getCommandsType() == reply)
            {
                const ByteVector &data = answer->getData();
                EXCEPTION_ASSERT_WITH_LOG(data.size() >= 6, LibLogicalAccessException,
                                          "Multi-part message without header.");
                const size_t size   = readUInt16(data, 0);
                const size_t offset = readUInt16(data, 2);
                const size_t length = readUInt16(data, 4);
                if (total == 0)
                {
                    total = size;
                }
                // The end of the data can be padding.
                EXCEPTION_ASSERT_WITH_LOG(size == total && offset <= message.size() &&
                                              offset + length <= total &&
                                              6 + length <= data.size(),
                                          LibLogicalAccessException,
                                          "Inconsistent multi-part message.");
                EXCEPTION_ASSERT_WITH_LOG(total == 0 || length > 0 || offset < total,
                                          LibLogicalAccessException,
                                          "Multi-part message terminated by the reader.");
                if (offset + length > message.size()) // Otherwise already received
                {
                    message.resize(offset);
                    message.insert(message.end(), data.begin() + 6, data.begin() + 6 + length);
                    deadline = std::chrono::steady_clock::now() + timeout;
                }
                if (message.size() == total)
                {
                    return message;
                }
            }
            else
            {
                checkNotNak(answer, "Multi-part message");
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            EXCEPTION_ASSERT_WITH_LOG(std::chrono::steady_clock::now() < deadline,
                                      LibLogicalAccessException,
                                      "Timeout while waiting for a multi-part message.");
            answer = poll(); // The reader gives the next fragment, or an event
        }
    }
    catch (const std::exception &)
    {
        abortQuietly();
        throw;
    }
}

void OSDPCommands::abortQuietly() const
{
    try
    {
        abort();
    }
    catch (const std::exception &e)
    {
        LOG(LogLevel::WARNINGS) << "Cannot abort the multi-part message: " << e.what();
    }
}

s_pin_result OSDPCommands::enterPIN(const s_pin_entry &entry,
                                    std::chrono::milliseconds timeout) const
{
    EXCEPTION_ASSERT_WITH_LOG(entry.apdu.size() <= 0xffff, LibLogicalAccessException,
                              "The APDU is too long.");
    // Unlike the rest of the protocol, numbers are big-endian here.
    ByteVector osdpCommand = {0x01, // XRW_PROFILE 0x01
                              0x03, // XRW_PCMND 0x03 Secure PIN Entry
                              entry.reader,
                              entry.firstDigitTimeout,
                              entry.digitTimeout,
                              entry.formatString,
                              entry.pinBlockString,
                              entry.pinLengthFormat,
                              entry.minDigits,
                              entry.maxDigits,
                              entry.validationCondition,
                              entry.messageCount,
                              static_cast<uint8_t>(entry.language >> 8),
                              static_cast<uint8_t>(entry.language & 0xff),
                              entry.messageIndex,
                              entry.teoPrologue[0],
                              entry.teoPrologue[1],
                              entry.teoPrologue[2],
                              static_cast<uint8_t>(entry.apdu.size() >> 8),
                              static_cast<uint8_t>(entry.apdu.size() & 0xff)};
    osdpCommand.insert(osdpCommand.end(), entry.apdu.begin(), entry.apdu.end());

    m_channel->setCommandsType(OSDP_XWR);
    m_channel->setData(osdpCommand);
    auto answer         = stransmit();
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    for (;;)
    {
        checkNotNak(answer, "Secure PIN entry");
        const ByteVector &data = answer->getData();
        if (answer->getCommandsType() == OSDP_XRD && data.size() >= 2 && data[0] == 0x01)
        {
            EXCEPTION_ASSERT_WITH_LOG(data[1] != 0x00, LibLogicalAccessException,
                                      "Secure PIN entry refused by the reader.");
            if (data[1] == 0x03)
            {
                EXCEPTION_ASSERT_WITH_LOG(data.size() >= 5, LibLogicalAccessException,
                                          "Bad size for the end of the secure PIN entry.");
                return {data[2], data[3], data[4]};
            }
        }
        EXCEPTION_ASSERT_WITH_LOG(std::chrono::steady_clock::now() < deadline,
                                  LibLogicalAccessException,
                                  "Timeout while waiting for the PIN.");
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        answer = poll();
    }
}

std::shared_ptr<OSDPChannel> OSDPCommands::sendTransparentCommand(const ByteVector &command) const
{
    ByteVector osdpCommand;
    
    m_channel->setCommandsType(OSDP_XWR);
    osdpCommand.push_back(0x01); // XRW_PROFILE 0x01
    osdpCommand.push_back(0x01); // XRW_PCMND 0x01
    osdpCommand.push_back(0x00); // First reader
    osdpCommand.insert(osdpCommand.end(), command.begin(), command.end());
    
    m_channel->setData(osdpCommand);
    return stransmit();
}

std::shared_ptr<OSDPChannel> OSDPCommands::disconnectFromSmartcard() const
{
    ByteVector osdpCommand;

    m_channel->setCommandsType(OSDP_XWR);
    osdpCommand.push_back(0x01);                    // XRW_PROFILE 0x01
    osdpCommand.push_back(0x02);                    // XRW_PCMND 0x02 Connection Done
    osdpCommand.push_back(0x00); // First reader
    m_channel->setData(osdpCommand);
    return stransmit();
}

std::shared_ptr<OSDPChannel> OSDPCommands::output(const std::vector<s_output_cmd> &outputs) const
{
    ByteVector osdpCommand;
    for (const auto &output : outputs)
    {
        osdpCommand.push_back(output.outputNumber);
        osdpCommand.push_back(static_cast<uint8_t>(output.controlCode));
        appendUInt16(osdpCommand, output.timer);
    }

    m_channel->setCommandsType(OSDP_OUT);
    m_channel->setData(osdpCommand);
    return checkNotNak(stransmit(), "OSDP_OUT");
}

std::shared_ptr<OSDPChannel> OSDPCommands::manufacturerCommand(const s_manufacturer &command) const
{
    ByteVector osdpCommand(command.vendorCode.begin(), command.vendorCode.end());
    osdpCommand.insert(osdpCommand.end(), command.data.begin(), command.data.end());

    m_channel->setCommandsType(OSDP_MFG);
    m_channel->setData(osdpCommand);
    return checkNotNak(stransmit(), "OSDP_MFG");
}

s_manufacturer OSDPCommands::manufacturerReply(std::shared_ptr<OSDPChannel> channel) const
{
    EXCEPTION_ASSERT_WITH_LOG(channel->getCommandsType() == OSDP_MFGREP,
                              LibLogicalAccessException,
                              "Expected response type is OSDP_MFGREP");
    const ByteVector &data = channel->getData();
    EXCEPTION_ASSERT_WITH_LOG(data.size() >= 3, LibLogicalAccessException,
                              "Data size do not match OSDP_MFGREP response");
    s_manufacturer reply;
    std::copy(data.begin(), data.begin() + 3, reply.vendorCode.begin());
    reply.data.assign(data.begin() + 3, data.end());
    return reply;
}

std::shared_ptr<OSDPChannel> OSDPCommands::setMaxReplySize(uint16_t size) const
{
    ByteVector osdpCommand;
    appendUInt16(osdpCommand, size);

    m_channel->setCommandsType(OSDP_ACURXSIZE);
    m_channel->setData(osdpCommand);
    return checkNotNak(stransmit(), "OSDP_ACURXSIZE");
}

std::shared_ptr<OSDPChannel> OSDPCommands::keepActive(uint16_t duration) const
{
    ByteVector osdpCommand;
    appendUInt16(osdpCommand, duration);

    m_channel->setCommandsType(OSDP_KEEPACTIVE);
    m_channel->setData(osdpCommand);
    return checkNotNak(stransmit(), "OSDP_KEEPACTIVE");
}

std::shared_ptr<OSDPChannel> OSDPCommands::checkNotNak(std::shared_ptr<OSDPChannel> channel,
                                                       const std::string &command) const
{
    EXCEPTION_ASSERT_WITH_LOG(channel->getCommandsType() != OSDP_NAK,
                              LibLogicalAccessException,
                              command + " failed with NAK: " +
                                  getNakReason(channel->getData()) + ".");
    return channel;
}

std::shared_ptr<OSDPChannel> OSDPCommands::stransmit() const
{
    if (m_channel->isSCB)
    {
        m_channel->setSecurityBlockData(ByteVector(2));
        // MAC and data security. There is nothing to cipher without data: MAC only.
        m_channel->setSecurityBlockType(m_channel->getData().empty() ? SCS_15 : SCS_17);
    }
    else
    {
        EXCEPTION_ASSERT_WITH_LOG(m_channel->getInstallMode(),
                              LibLogicalAccessException,
                              "Encrypted communication is enforced. Otherwise please set to install mode.");
    }
    return transmit();
}

std::shared_ptr<OSDPChannel> OSDPCommands::transmit() const
{
    // The answer is received in the same object: keep what is needed of the command.
    const OSDPCommandsType command = m_channel->getCommandsType();
    const unsigned char sequence   = m_channel->getSequenceNumber();
    const bool securityBlock       = m_channel->isSCB;
    const bool secured = securityBlock && m_channel->getSecurityBlockType() >= SCS_15;
    const ByteVector package = m_channel->createPackage();

    const auto busyDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    bool resent             = false;
    try
    {
        for (;;)
        {
            // Sending the very same package again is safe: from its sequence number, the
            // peripheral knows it has to repeat its answer rather than run it twice.
            // Not relied upon for card commands, which can have side effects.
            const ByteVector result = getReaderCardAdapter()->sendCommand(package);
            if (result.empty() && !resent && command != OSDP_XWR)
            {
                LOG(LogLevel::WARNINGS) << "OSDP: no answer, sending the command again.";
                resent = true;
                continue;
            }

            m_channel->unPackage(result);
            if (m_channel->getCommandsType() != OSDP_BUSY ||
                std::chrono::steady_clock::now() >= busyDeadline)
                break;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }

        // Only a refusal or a busy state may be unsecured, they do not carry anything
        // trusted. Otherwise anybody on the bus could answer in place of the reader.
        const auto reply = m_channel->getCommandsType();
        const auto block = m_channel->getSecurityBlockType();
        EXCEPTION_ASSERT_WITH_LOG(!secured || block == SCS_16 || block == SCS_18 ||
                                      (!m_channel->isSCB &&
                                       (reply == OSDP_NAK || reply == OSDP_BUSY)),
                                  LibLogicalAccessException,
                                  "Unsecured answer received on the secure channel.");
        if (reply == OSDP_NAK)
        {
            LOG(LogLevel::WARNINGS) << "OSDP NAK: " << getNakReason(m_channel->getData());
        }
    }
    catch (...)
    {
        m_channel->isSCB = securityBlock;
        m_channel->setSequenceNumber(sequence);
        throw;
    }

    m_channel->isSCB = securityBlock;
    m_channel->setSequenceNumber(sequence >= 3 ? 1 : sequence + 1);
    return m_channel;
}
}
