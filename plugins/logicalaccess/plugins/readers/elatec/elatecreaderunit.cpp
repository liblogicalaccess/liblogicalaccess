/**
 * \file elatecreaderunit.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Elatec reader unit.
 */

#include <logicalaccess/plugins/readers/elatec/elatecreaderunit.hpp>

#include <algorithm>
#include <iostream>
#include <iomanip>
#include <sstream>
#include <thread>

#include <logicalaccess/plugins/readers/elatec/elatecreaderprovider.hpp>
#include <logicalaccess/services/accesscontrol/cardsformatcomposite.hpp>
#include <logicalaccess/cards/chip.hpp>
#include <logicalaccess/plugins/readers/elatec/readercardadapters/elatecreadercardadapter.hpp>
#include <boost/filesystem.hpp>
#include <logicalaccess/plugins/readers/elatec/readercardadapters/elatecserialportdatatransport.hpp>
#include <logicalaccess/plugins/readers/elatec/readercardadapters/elatecbufferparser.hpp>
#include <boost/property_tree/xml_parser.hpp>

#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/cards/commands.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirechip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev1chip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev2chip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev3chip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirecommands.hpp>
#include <logicalaccess/plugins/cards/duox/duoxchip.hpp>
#include <logicalaccess/plugins/cards/iso7816/iso7816chip.hpp>
#include <logicalaccess/plugins/cards/iso7816/readercardadapters/iso7816readercardadapter.hpp>
#include <logicalaccess/plugins/cards/legicadvant/legicadvantchip.hpp>
#include <logicalaccess/plugins/cards/legicprime/legicprimechip.hpp>
#include <logicalaccess/plugins/cards/mifare/mifare1kchip.hpp>
#include <logicalaccess/plugins/cards/mifare/mifare4kchip.hpp>
#include <logicalaccess/plugins/cards/mifare/mifarechip.hpp>
#include <logicalaccess/plugins/cards/mifare/mifareminichip.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/readers/elatec/commands/legicelateccommands.hpp>
#include <logicalaccess/plugins/readers/elatec/commands/mifareelateccommands.hpp>
#include <logicalaccess/plugins/readers/elatec/readercardadapters/elatecapdudatatransport.hpp>
#include <logicalaccess/plugins/readers/elatec/readercardadapters/elatecsimpleprotocolreadercardadapter.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireev1iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireev2iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireev3iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireiso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireiso7816resultchecker.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/duoxiso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/duoxiso7816resultchecker.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/iso7816iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/iso7816resultchecker.hpp>

namespace logicalaccess
{
namespace
{
const unsigned int POLLING_DELAY       = 250;
const unsigned char MAX_ID_LENGTH      = 0x20;
const unsigned char TAG_TYPE_ISO14443A = 0x80;

// The tag types of the TWN4 that have their own chip class.
std::string getCardTypeFromTagType(unsigned char type)
{
    switch (type)
    {
    case 0x40: return "EM4102";
    case 0x49: return "Prox";
    case 0x4D: return "Indala";
    case 0x82: return "ISO15693";
    case 0x83: return CHIP_LEGICPRIME;
    case 0x85: return "FeliCa";
    case 0x89: return "Topaz";
    default: return CHIP_GENERICTAG;
    }
}

bool isRandomUID(const ByteVector &identifier)
{
    return identifier.size() == 4 && identifier[0] == 0x08;
}

void setIdentifier(const std::shared_ptr<Chip> &chip, const ByteVector &identifier)
{
    chip->setChipIdentifier(identifier);

    const auto desfire = std::dynamic_pointer_cast<DESFireChip>(chip);
    if (desfire)
    {
        desfire->setHasRealUID(!isRandomUID(identifier));
        desfire->getCrypto()->setIdentifier(identifier);
        desfire->getCrypto()->setCryptoContext(identifier);
    }
}

// Convert a number written in the given base. The leading zeros are kept if possible.
ByteVector parseNumber(const std::string &text, unsigned int base)
{
    ByteVector number; // Least significant byte first
    for (const char c : text)
    {
        unsigned int digit = base;
        if (c >= '0' && c <= '9')
            digit = static_cast<unsigned int>(c - '0');
        else if (c >= 'A' && c <= 'F')
            digit = static_cast<unsigned int>(c - 'A' + 10);
        else if (c >= 'a' && c <= 'f')
            digit = static_cast<unsigned int>(c - 'a' + 10);
        if (digit >= base)
            return ByteVector();

        for (auto &byte : number)
        {
            digit += byte * base;
            byte = static_cast<unsigned char>(digit & 0xFF);
            digit >>= 8;
        }
        if (digit > 0)
            number.push_back(static_cast<unsigned char>(digit));
    }

    size_t length = 1;
    if (base == 16)
        length = (text.size() + 1) / 2;
    else if (base == 2)
        length = (text.size() + 7) / 8;
    if (number.size() < length)
        number.resize(length, 0x00);

    std::reverse(number.begin(), number.end());
    return number;
}
}

ElatecReaderUnit::ElatecReaderUnit()
    : ReaderUnit(READER_ELATEC)
    , d_tagTypesSent(false)
{
    auto configuration = std::make_shared<ElatecReaderUnitConfiguration>();
    d_readerUnitConfig = configuration;
    std::shared_ptr<ElatecSerialPortDataTransport> dataTransport(new ElatecSerialPortDataTransport());
    ReaderUnit::setDataTransport(dataTransport);
    d_card_type = CHIP_UNKNOWN;

    try
    {
        boost::property_tree::ptree pt;
        read_xml(
            (boost::filesystem::current_path().string() + "/ElatecReaderUnit.config"),
            pt);
        d_card_type = pt.get("config.cardType", CHIP_UNKNOWN);

        const auto protocol = pt.get_optional<std::string>("config.protocol");
        if (protocol)
            configuration->setProtocol(
                ElatecReaderUnitConfiguration::getProtocolFromName(*protocol));
    }
    catch (...)
    {
    }

    applyProtocol();
}

ElatecReaderUnit::~ElatecReaderUnit()
{
    ElatecReaderUnit::disconnectFromReader();
}

std::string ElatecReaderUnit::getName() const
{
    return getDataTransport()->getName();
}

std::string ElatecReaderUnit::getConnectedName()
{
    return getName();
}

void ElatecReaderUnit::setCardType(std::string cardType)
{
    d_card_type = cardType;
}

void ElatecReaderUnit::applyProtocol()
{
    const auto configuration = getElatecConfiguration();
    EXCEPTION_ASSERT_WITH_LOG(configuration, LibLogicalAccessException,
                              "The configuration is not for an Elatec reader.");
    const auto transport = getDataTransport();

    std::ostringstream settings;
    settings << configuration->getProtocol() << ' ' << configuration->getBinaryFrames()
             << ' ' << configuration->getUseCRC() << ' '
             << configuration->getLowFrequencyTagTypes() << ' '
             << configuration->getHighFrequencyTagTypes() << ' ' << transport.get() << ' '
             << configuration->getSuffix();
    if (settings.str() == d_appliedSettings)
        return;

    const auto serialPort =
        std::dynamic_pointer_cast<ElatecSerialPortDataTransport>(transport);
    std::shared_ptr<ReaderCardAdapter> adapter;
    if (configuration->getProtocol() == EP_TWN3)
    {
        adapter = std::make_shared<ElatecReaderCardAdapter>();
        if (serialPort)
            serialPort->setParser([]() { return new ElatecBufferParser(); }, false);
    }
    else if (configuration->getProtocol() == EP_TWN4_STANDARD)
    {
        // The reader doesn't have commands.
        adapter           = std::make_shared<ReaderCardAdapter>();
        const auto suffix = configuration->getSuffix();
        if (serialPort)
            serialPort->setParser([suffix]() { return new ElatecTextBufferParser(suffix); },
                                  false);
    }
    else
    {
        const bool binary = configuration->getBinaryFrames();
        adapter           = std::make_shared<ElatecSimpleProtocolReaderCardAdapter>(
            binary, configuration->getUseCRC());
        if (serialPort)
        {
            serialPort->setParser(
                [binary]() -> CircularBufferParser * {
                    if (binary)
                        return new ElatecBinaryBufferParser();
                    return new ElatecTextBufferParser();
                },
                true);
        }
    }

    adapter->setDataTransport(transport);
    setDefaultReaderCardAdapter(adapter);
    d_tagTypesSent = false;
    d_nextIdentifier.clear();
    d_appliedSettings = settings.str();
}

bool ElatecReaderUnit::waitInsertion(unsigned int maxwait)
{
    bool inserted = false;
    std::chrono::steady_clock::time_point const clock_timeout =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(maxwait);

    do
    {
        std::shared_ptr<Chip> chip = getChipInAir();
        if (chip)
        {
            d_insertedChip = chip;
            inserted       = true;
        }

        // With the standard firmware, getChipInAir() already waits.
        if (!inserted && getElatecConfiguration()->getProtocol() != EP_TWN4_STANDARD)
            std::this_thread::sleep_for(std::chrono::milliseconds(POLLING_DELAY));
    } while (!inserted &&
             (maxwait == 0 || std::chrono::steady_clock::now() < clock_timeout));

    return inserted;
}

bool ElatecReaderUnit::waitRemoval(unsigned int maxwait)
{
    bool removed = false;

    if (d_insertedChip)
    {
        std::chrono::steady_clock::time_point const clock_timeout =
            std::chrono::steady_clock::now() + std::chrono::milliseconds(maxwait);
        do
        {
            removed = isCardRemoved();
            if (removed)
                d_insertedChip.reset();
            else if (getElatecConfiguration()->getProtocol() != EP_TWN4_STANDARD)
                std::this_thread::sleep_for(std::chrono::milliseconds(POLLING_DELAY));
        } while (!removed &&
                 (maxwait == 0 || std::chrono::steady_clock::now() < clock_timeout));
    }

    return removed;
}

bool ElatecReaderUnit::isCardRemoved()
{
    applyProtocol();
    const ByteVector identifier = d_insertedChip->getChipIdentifier();

    if (getElatecConfiguration()->getProtocol() == EP_TWN4_STANDARD)
    {
        if (d_nextIdentifier.empty())
        {
            const ByteVector received = receiveIdentifier(POLLING_DELAY);
            if (received == identifier)
                d_lastSeen = std::chrono::steady_clock::now();
            else
                d_nextIdentifier = received; // For the next waitInsertion()
        }
        return !d_nextIdentifier.empty() ||
               std::chrono::steady_clock::now() - d_lastSeen >=
                   std::chrono::milliseconds(
                       getElatecConfiguration()->getRemovalTimeout());
    }

    const auto reader = getSimpleProtocolReaderCardAdapter();
    if (reader)
    {
        // Looking for the card again would end the current session with it, and would
        // change a random identifier.
        const auto commands = d_insertedChip->getCommands();
        const auto adapter  = commands ? commands->getReaderCardAdapter() : nullptr;
        ByteVector data;
        if (std::dynamic_pointer_cast<ISO7816ReaderCardAdapter>(adapter) &&
            reader->tryExecute(ESC_ISO14443_4_CHECK, {}, data))
            return false;

        Tag tag;
        return !searchTag(tag) || tag.identifier != identifier;
    }

    const auto chip = getChipInAir();
    return !chip || chip->getChipIdentifier() != identifier;
}

bool ElatecReaderUnit::connect()
{
    return bool(d_insertedChip);
}

void ElatecReaderUnit::disconnect()
{
}

std::shared_ptr<Chip> ElatecReaderUnit::getChipInAir()
{
    applyProtocol();
    switch (getElatecConfiguration()->getProtocol())
    {
    case EP_TWN3: return getChipWithTWN3();
    case EP_TWN4_STANDARD: return getChipWithStandardFirmware(POLLING_DELAY);
    default: return getChipWithSimpleProtocol();
    }
}

std::shared_ptr<Chip> ElatecReaderUnit::getChipWithTWN3()
{
    std::shared_ptr<Chip> chip;

    ByteVector result =
        getDefaultElatecReaderCardAdapter()->sendCommand(0x11, ByteVector());
    if (result.size() > 0)
    {
        chip = ReaderUnit::createChip(
            (d_card_type == CHIP_UNKNOWN ? CHIP_GENERICTAG : d_card_type),
            ByteVector(result.begin() + 1, result.end()));
    }

    return chip;
}

std::shared_ptr<Chip> ElatecReaderUnit::getChipWithSimpleProtocol()
{
    Tag tag;
    if (!searchTag(tag))
        return nullptr;

    const std::string type = d_card_type == CHIP_UNKNOWN ? identifyTag(tag) : d_card_type;
    // The failed attempts to use it as a DESFire may have stopped the card.
    if (d_card_type == CHIP_UNKNOWN && (type == CHIP_ISO7816 || type == CHIP_DESFIRE) &&
        !searchTag(tag))
        return nullptr;

    const auto chip = createChip(type);
    setIdentifier(chip, tag.identifier);
    return chip;
}

std::shared_ptr<Chip>
ElatecReaderUnit::getChipWithStandardFirmware(unsigned int timeout)
{
    ByteVector identifier;
    identifier.swap(d_nextIdentifier);
    if (identifier.empty())
        identifier = receiveIdentifier(timeout);
    if (identifier.empty())
        return nullptr;

    d_lastSeen = std::chrono::steady_clock::now();
    return ReaderUnit::createChip(
        d_card_type == CHIP_UNKNOWN ? CHIP_GENERICTAG : d_card_type, identifier);
}

ByteVector ElatecReaderUnit::receiveIdentifier(unsigned int timeout)
{
    const auto transport = getDataTransport();
    transport->connect();
    // There is no command to send.
    const ByteVector received =
        transport->sendCommand(ByteVector(), static_cast<long>(timeout));
    std::string text(received.begin(), received.end());
    // The end of the previous line, if the suffix is only a carriage return
    text.erase(0, text.find_first_not_of("\r\n"));

    const auto configuration  = getElatecConfiguration();
    const std::string &prefix = configuration->getPrefix();
    if (text.compare(0, prefix.size(), prefix) == 0)
        text.erase(0, prefix.size());
    if (text.empty())
        return ByteVector();

    unsigned int base = 16;
    if (configuration->getIdentifierFormat() == EIF_DECIMAL)
        base = 10;
    else if (configuration->getIdentifierFormat() == EIF_BINARY)
        base = 2;

    const ByteVector identifier = parseNumber(text, base);
    if (identifier.empty())
        LOG(LogLevel::WARNINGS) << "Not an identifier, check the format in the reader unit "
                                   "configuration: "
                                << BufferHelper::getHex(received);
    return identifier;
}

bool ElatecReaderUnit::searchTag(Tag &tag)
{
    const auto reader = getSimpleProtocolReaderCardAdapter();
    // The connection may have been lost, with the settings of the reader.
    if (!getDataTransport()->isConnected())
        d_tagTypesSent = false;
    if (!d_tagTypesSent)
    {
        const uint32_t lowFrequency = getElatecConfiguration()->getLowFrequencyTagTypes();
        const uint32_t highFrequency =
            getElatecConfiguration()->getHighFrequencyTagTypes();
        if (lowFrequency != 0 || highFrequency != 0)
        {
            ByteVector parameters;
            for (const auto types : {lowFrequency, highFrequency})
            {
                for (int shift = 0; shift < 32; shift += 8)
                    parameters.push_back(
                        static_cast<unsigned char>((types >> shift) & 0xFF));
            }
            reader->execute(ESC_SET_TAG_TYPES, parameters);
        }
        d_tagTypesSent = true;
    }

    ByteVector data;
    if (!reader->tryExecute(ESC_SEARCH_TAG, {MAX_ID_LENGTH}, data))
        return false;

    // The tag type, the count of bits of the identifier, then the identifier
    EXCEPTION_ASSERT_WITH_LOG(data.size() >= 3, LibLogicalAccessException,
                              "The answer of the TWN4 is truncated.");
    tag.type       = data[0];
    tag.identifier = ElatecSimpleProtocolReaderCardAdapter::readArray(data, 2);
    return true;
}

std::string ElatecReaderUnit::identifyTag(const Tag &tag)
{
    return tag.type == TAG_TYPE_ISO14443A ? identifyISO14443A()
                                          : getCardTypeFromTagType(tag.type);
}

std::string ElatecReaderUnit::identifyISO14443A()
{
    ByteVector data;
    if (!getSimpleProtocolReaderCardAdapter()->tryExecute(ESC_ISO14443A_GET_SAK, {},
                                                          data) ||
        data.empty())
        return CHIP_GENERICTAG;

    const unsigned char sak = data[0];
    switch (sak)
    {
    case 0x00: return "MifareUltralight";
    case 0x09: return "MifareMini";
    case 0x08:
    case 0x28:
    case 0x88: return "Mifare1K";
    case 0x18:
    case 0x38: return "Mifare4K";
    default: return (sak & 0x20) != 0 ? identifyISO14443_4() : CHIP_GENERICTAG;
    }
}

std::string ElatecReaderUnit::identifyISO14443_4()
{
    static const ByteVector desfireATS = {0x75, 0x77, 0x81, 0x02};

    // This also makes sure that the card is ready for the APDUs.
    ByteVector data;
    bool hasDESFireATS = false;
    if (getSimpleProtocolReaderCardAdapter()->tryExecute(ESC_ISO14443A_GET_ATS, {0x20},
                                                         data))
    {
        hasDESFireATS = std::search(data.begin(), data.end(), desfireATS.begin(),
                                    desfireATS.end()) != data.end();
    }

    try
    {
        const auto chip     = createChip(CHIP_DESFIRE_EV1);
        const auto commands = std::dynamic_pointer_cast<DESFireCommands>(chip->getCommands());
        EXCEPTION_ASSERT_WITH_LOG(commands, LibLogicalAccessException,
                                  "The DESFire commands are not available.");
        commands->selectApplication(0x00);
        const auto version = commands->getVersion();
        if (version.hardware.majorVersion == 0xA0)
            return CHIP_DUOX;
        switch (version.software.majorVersion)
        {
        case 1: return CHIP_DESFIRE_EV1;
        case 2: return CHIP_DESFIRE_EV2;
        case 3: return CHIP_DESFIRE_EV3;
        default: return CHIP_DESFIRE;
        }
    }
    catch (const CardException &e)
    {
        // As with PC/SC: an EV2 that needs a proximity check
        if (hasDESFireATS && e.error_code() == CardException::FUNCTION_NOT_SUPPORTED)
            return CHIP_DESFIRE_EV2;
        LOG(LogLevel::INFOS) << "Not a DESFire card: " << e.what();
    }
    catch (const std::exception &e)
    {
        LOG(LogLevel::INFOS) << "Not a DESFire card: " << e.what();
    }
    return hasDESFireATS ? CHIP_DESFIRE : CHIP_ISO7816;
}

std::shared_ptr<Chip> ElatecReaderUnit::createChip(std::string type)
{
    applyProtocol();
    std::shared_ptr<Chip> chip = ReaderUnit::createChip(type);
    if (!chip)
        return chip;

    if (type == CHIP_GENERICTAG)
        getDefaultReaderCardAdapter()->setDataTransport(getDataTransport());

    const auto reader = getSimpleProtocolReaderCardAdapter();
    if (!reader)
        return chip;

    type = chip->getCardType(); // It is another one if the type is not supported.
    std::shared_ptr<ReaderCardAdapter> adapter = reader;
    std::shared_ptr<Commands> commands;
    std::shared_ptr<ResultChecker> checker;

    if (type == CHIP_MIFARE1K || type == CHIP_MIFARE4K || type == CHIP_MIFAREMINI ||
        type == CHIP_MIFARE)
    {
        commands = std::make_shared<MifareElatecCommands>();
    }
    else if (type == CHIP_LEGICPRIME || type == CHIP_LEGICADVANT)
    {
        commands = std::make_shared<LegicElatecCommands>();
    }
    else if (type == CHIP_DUOX)
    {
        commands = std::make_shared<DUOXISO7816Commands>();
        checker  = std::make_shared<DUOXISO7816ResultChecker>();
    }
    else if (type == CHIP_DESFIRE_EV3)
    {
        commands = std::make_shared<DESFireEV3ISO7816Commands>();
        checker  = std::make_shared<DESFireISO7816ResultChecker>();
    }
    else if (type == CHIP_DESFIRE_EV2)
    {
        commands = std::make_shared<DESFireEV2ISO7816Commands>();
        checker  = std::make_shared<DESFireISO7816ResultChecker>();
    }
    else if (type == CHIP_DESFIRE_EV1)
    {
        commands = std::make_shared<DESFireEV1ISO7816Commands>();
        checker  = std::make_shared<DESFireISO7816ResultChecker>();
    }
    else if (type == CHIP_DESFIRE)
    {
        commands = std::make_shared<DESFireISO7816Commands>();
        checker  = std::make_shared<DESFireISO7816ResultChecker>();
    }
    else if (type == CHIP_ISO7816)
    {
        commands = std::make_shared<ISO7816ISO7816Commands>();
        checker  = std::make_shared<ISO7816ResultChecker>();
    }

    if (checker)
    {
        const auto transport = std::make_shared<ElatecAPDUDataTransport>(reader);
        transport->setReaderUnit(shared_from_this());
        adapter = std::make_shared<ISO7816ReaderCardAdapter>();
        adapter->setDataTransport(transport);
        adapter->setResultChecker(checker);
    }

    if (commands)
    {
        commands->setReaderCardAdapter(adapter);
        commands->setChip(chip);
        chip->setCommands(commands);
    }
    return chip;
}

std::shared_ptr<Chip> ElatecReaderUnit::getSingleChip()
{
    std::shared_ptr<Chip> chip = d_insertedChip;
    return chip;
}

std::vector<std::shared_ptr<Chip>> ElatecReaderUnit::getChipList()
{
    std::vector<std::shared_ptr<Chip>> chipList;
    std::shared_ptr<Chip> singleChip = getSingleChip();
    if (singleChip)
    {
        chipList.push_back(singleChip);
    }
    return chipList;
}

std::shared_ptr<ElatecReaderCardAdapter>
ElatecReaderUnit::getDefaultElatecReaderCardAdapter()
{
    applyProtocol();
    std::shared_ptr<ReaderCardAdapter> adapter = getDefaultReaderCardAdapter();
    return std::dynamic_pointer_cast<ElatecReaderCardAdapter>(adapter);
}

std::shared_ptr<ElatecSimpleProtocolReaderCardAdapter>
ElatecReaderUnit::getSimpleProtocolReaderCardAdapter()
{
    applyProtocol();
    return std::dynamic_pointer_cast<ElatecSimpleProtocolReaderCardAdapter>(
        getDefaultReaderCardAdapter());
}

std::string ElatecReaderUnit::getFirmwareVersion()
{
    const auto reader = getSimpleProtocolReaderCardAdapter();
    EXCEPTION_ASSERT_WITH_LOG(reader, LibLogicalAccessException,
                              "The version is only available with the Simple Protocol.");
    const ByteVector version = ElatecSimpleProtocolReaderCardAdapter::readArray(
        reader->execute(ESC_GET_VERSION_STRING, {0xFF}));
    return std::string(version.begin(), version.end());
}

void ElatecReaderUnit::setRFOff()
{
    const auto reader = getSimpleProtocolReaderCardAdapter();
    EXCEPTION_ASSERT_WITH_LOG(reader, LibLogicalAccessException,
                              "This is only available with the Simple Protocol.");
    reader->execute(ESC_SET_RF_OFF);
}

std::string ElatecReaderUnit::getReaderSerialNumber()
{
    return std::string();
}

bool ElatecReaderUnit::isConnected()
{
    return bool(d_insertedChip);
}

bool ElatecReaderUnit::connectToReader()
{
    applyProtocol();
    getDataTransport()->setReaderUnit(shared_from_this());
    const bool connected = getDataTransport()->connect();
    if (connected)
    {
        d_tagTypesSent = false;
        d_nextIdentifier.clear();
        try
        {
            openKeyStorageContexts();
        }
        catch (...)
        {
            getDataTransport()->disconnect();
            throw;
        }
    }
    return connected;
}

void ElatecReaderUnit::disconnectFromReader()
{
    closeKeyStorageContexts();
    getDataTransport()->disconnect();
}

ByteVector ElatecReaderUnit::getPingCommand() const
{
    switch (getElatecConfiguration()->getProtocol())
    {
    case EP_TWN3: return {0x11};
    case EP_TWN4_STANDARD: return {}; // This firmware doesn't have commands.
    default: return {0x00, 0x04, 0xFF}; // GetVersionString
    }
}

void ElatecReaderUnit::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node;
    ReaderUnit::serialize(node);
    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void ElatecReaderUnit::unSerialize(boost::property_tree::ptree &node)
{
    ReaderUnit::unSerialize(node);
}

std::shared_ptr<ElatecReaderProvider> ElatecReaderUnit::getElatecReaderProvider() const
{
    return std::dynamic_pointer_cast<ElatecReaderProvider>(getReaderProvider());
}
}