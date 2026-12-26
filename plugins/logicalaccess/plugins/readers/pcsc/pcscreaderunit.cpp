/**
 * \file pcscreaderunit.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief PC/SC reader unit.
 */

#include <logicalaccess/plugins/readers/pcsc/pcscreaderunit.hpp>

#include <cstring>
#include <regex>

#include <boost/filesystem.hpp>
#include <boost/property_tree/ptree.hpp>
#include <boost/property_tree/xml_parser.hpp>

#include <logicalaccess/cardprobe.hpp>
#include <logicalaccess/cards/chip.hpp>
#include <logicalaccess/dynlibrary/librarymanager.hpp>
#include <logicalaccess/utils.hpp>

#include <logicalaccess/plugins/cards/desfire/desfireev1chip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev2chip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev3chip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirelightchip.hpp>
#include <logicalaccess/plugins/cards/duox/duoxchip.hpp>
#include <logicalaccess/plugins/cards/ntagdna/ntag424dnachip.hpp>
#include <logicalaccess/plugins/cards/epass/epasschip.hpp>
#include <logicalaccess/plugins/cards/felica/felicachip.hpp>
#include <logicalaccess/plugins/cards/felica/felicalitechip.hpp>
#include <logicalaccess/plugins/cards/generictag/generictagchip.hpp>
#include <logicalaccess/plugins/cards/iso15693/iso15693chip.hpp>
#include <logicalaccess/plugins/cards/iso7816/iso7816chip.hpp>
#include <logicalaccess/plugins/cards/mifare/mifare1kchip.hpp>
#include <logicalaccess/plugins/cards/mifare/mifare4kchip.hpp>
#include <logicalaccess/plugins/cards/mifare/mifareminichip.hpp>
#include <logicalaccess/plugins/cards/mifareplus/mifarepluschip.hpp>
#include <logicalaccess/plugins/cards/mifareplus/MifarePlusSL0Commands.hpp>
#include <logicalaccess/plugins/cards/mifareplus/MifarePlusSL1Chip.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightaeschip.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightcchip.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightev1chip.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedapmobileaccesschip.hpp>
#include <logicalaccess/plugins/cards/prox/proxchip.hpp>
#include <logicalaccess/plugins/cards/samav/samav1chip.hpp>
#include <logicalaccess/plugins/cards/samav/samav2chip.hpp>
#include <logicalaccess/plugins/cards/samav/samav3chip.hpp>
#include <logicalaccess/plugins/cards/aliro/alirochip.hpp>
#include <logicalaccess/plugins/cards/globalplatform/globalplatformchip.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsochip.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsosamchip.hpp>
#include <logicalaccess/plugins/cards/seos/seoschip.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/aliroiso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/globalplatformiso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/calypsoiso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/calypsoiso7816resultchecker.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/calypsosamiso7816commands.hpp>
#include <logicalaccess/plugins/cards/stmlri/st25chip.hpp>
#include <logicalaccess/plugins/cards/topaz/topazchip.hpp>
#include <logicalaccess/plugins/cards/cps3/cps3chip.hpp>
#include <logicalaccess/plugins/cards/twic/twicchip.hpp>
#include <logicalaccess/plugins/cards/yubikey/yubikeychip.hpp>
#include <logicalaccess/plugins/llacommon/settings.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireev1iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireev2iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireev3iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireiso7816resultchecker.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfirelightiso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/duoxiso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/ntag424dnaiso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/ntagxdnaiso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/duoxiso7816resultchecker.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/epassiso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/mifareplusiso7816resultchecker.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/nedapmobileaccessiso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/samav1iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/samav2iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/samav3iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/samiso7816resultchecker.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/cps3iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/twiciso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/yubikeyiso7816commands.hpp>
#include <logicalaccess/plugins/readers/pcsc/atrparser.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/dummycommand.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/felicaacsacrcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/felicascmcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/felicaspringcardcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/id3resultchecker.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/iso15693acsacrcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/iso15693pcsccommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/iso15693springcardcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifare_acr1222L_commands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifare_cl1356_commands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifarecherrycommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifareomnikeyxx21commands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifareomnikeyxx27resultchecker.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifarepcsccommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifareplus_acsacr1222l_sl1.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifareplus_omnikeyxx21_sl1.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifareplus_pcsc_sl3.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifareplus_sprincard_sl1.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifarescmcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifarespringcardcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifareultralightcacsacrcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifareultralightcomnikeyxx21commands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifareultralightcomnikeyxx22commands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifareultralightcpcsccommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifareultralightcspringcardcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifareultralightpcsccommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifareultralightaespcsccommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/mifareultralightev1pcsccommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/topazacsacrcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/topazomnikeyxx27commands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/topazpcsccommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/topazscmcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/commands/topazspringcardcommands.hpp>
#include <logicalaccess/plugins/readers/pcsc/pcsccontroldatatransport.hpp>
#include <logicalaccess/plugins/readers/pcsc/pcscdatatransport.hpp>
#include <logicalaccess/plugins/readers/pcsc/pcscreaderprovider.hpp>
#include <logicalaccess/plugins/readers/pcsc/readers/cardprobes/pcsccardprobe.hpp>

#ifdef __linux__
// Include for SCARD_ATTR_VENDOR_IFD_SERIAL_NO
#include <reader.h>
#endif

/**
 * \brief Forwards the call to the proxy reader unit, if there is one, and returns its result.
 *
 * A PCSCReaderUnit created for any reader gets a proxy: the reader-specific unit (Omnikey, ACS, SpringCard, ...)
 * matching the connected reader. Most methods then work on the proxy, and on this unit only without one.
 * The methods that don't start with this macro handle the proxy in their own way.
 */
#define LLA_FORWARD_TO_PROXY(call)                                                                                    \
    do                                                                                                                \
    {                                                                                                                 \
        if (d_proxyReaderUnit)                                                                                        \
            return d_proxyReaderUnit->call;                                                                           \
    } while (false)

namespace logicalaccess
{

namespace
{
/**
 * \brief Mifare Classic commands for the reader type.
 *
 * \param resultChecker Replaced for the readers that need a specific one.
 */
std::shared_ptr<Commands> createMifareCommands(PCSCReaderUnitType readerType, std::shared_ptr<ResultChecker> &resultChecker)
{
    switch (readerType)
    {
    case PCSC_RUT_SCM: return std::make_shared<MifareSCMCommands>();
    case PCSC_RUT_CHERRY: return std::make_shared<MifareCherryCommands>();
    case PCSC_RUT_SPRINGCARD: return std::make_shared<MifareSpringCardCommands>();
    case PCSC_RUT_OMNIKEY_XX27:
        resultChecker = std::make_shared<MifareOmnikeyXX27ResultChecker>();
        return std::make_shared<MifarePCSCCommands>();
    case PCSC_RUT_OMNIKEY_XX21:
    case PCSC_RUT_OMNIKEY_LAN_XX21:
    case PCSC_RUT_OMNIKEY_XX22:
    case PCSC_RUT_OMNIKEY_XX23: return std::make_shared<MifareOmnikeyXX21Commands>();
    case PCSC_RUT_ACS_ACR_1222L:
    case PCSC_RUT_ACS_ACR: // both reader needs the same custom impl for increment/decrement
        return std::make_shared<MifareACR1222LCommands>();
    case PCSC_RUT_ID3_CL1356:
        resultChecker = std::make_shared<ID3ResultChecker>();
        return std::make_shared<MifareCL1356Commands>();
    default: return std::make_shared<MifarePCSCCommands>();
    }
}

/**
 * \brief The commands of a Mifare Ultralight card that needs raw ones (EV1, AES, NTAG21x), for the reader type. Readers
 * that can't pass raw commands to the card only get the Mifare Ultralight ones.
 * \tparam CardCommands The commands of the card, for the Ultralight C commands of the reader.
 */
template <template <typename> class CardCommands>
std::shared_ptr<Commands> createRawMifareUltralightCommands(PCSCReaderUnitType readerType)
{
    switch (readerType)
    {
    case PCSC_RUT_ACS_ACR:
    case PCSC_RUT_ACS_ACR_1222L: return std::make_shared<CardCommands<MifareUltralightCACSACRCommands>>();
    case PCSC_RUT_SPRINGCARD: return std::make_shared<CardCommands<MifareUltralightCSpringCardCommands>>();
    case PCSC_RUT_OMNIKEY_XX21: return std::make_shared<CardCommands<MifareUltralightCOmnikeyXX21Commands>>();
    default: return std::make_shared<MifareUltralightPCSCCommands>();
    }
}

/**
 * \brief Mifare Ultralight C commands for the reader type.
 */
std::shared_ptr<Commands> createMifareUltralightCCommands(PCSCReaderUnitType readerType)
{
    switch (readerType)
    {
    case PCSC_RUT_ACS_ACR:
    case PCSC_RUT_ACS_ACR_1222L: return std::make_shared<MifareUltralightCACSACRCommands>();
    case PCSC_RUT_SPRINGCARD: return std::make_shared<MifareUltralightCSpringCardCommands>();
    case PCSC_RUT_OMNIKEY_XX21: return std::make_shared<MifareUltralightCOmnikeyXX21Commands>();
    case PCSC_RUT_OMNIKEY_XX22:
    case PCSC_RUT_OMNIKEY_XX23: return std::make_shared<MifareUltralightCOmnikeyXX22Commands>();
    default: return std::make_shared<MifareUltralightCPCSCCommands>();
    }
}

/**
 * \brief FeliCa commands for the reader type, or nullptr if the reader isn't supported.
 */
std::shared_ptr<Commands> createISO15693Commands(PCSCReaderUnitType readerType)
{
    switch (readerType)
    {
    case PCSC_RUT_ACS_ACR:
    case PCSC_RUT_ACS_ACR_1222L: return std::make_shared<ISO15693ACSACRCommands>();
    case PCSC_RUT_SPRINGCARD: return std::make_shared<ISO15693SpringCardCommands>();
    default: return std::make_shared<ISO15693PCSCCommands>();
    }
}

std::shared_ptr<Commands> createFeliCaCommands(PCSCReaderUnitType readerType)
{
    switch (readerType)
    {
    case PCSC_RUT_ACS_ACR:
    case PCSC_RUT_ACS_ACR_1222L: return std::make_shared<FeliCaACSACRCommands>();
    case PCSC_RUT_SCM: return std::make_shared<FeliCaSCMCommands>();
    case PCSC_RUT_SPRINGCARD: return std::make_shared<FeliCaSpringCardCommands>();
    default: return nullptr;
    }
}

/**
 * \brief Topaz commands for the reader type.
 */
std::shared_ptr<Commands> createTopazCommands(PCSCReaderUnitType readerType)
{
    switch (readerType)
    {
    case PCSC_RUT_ACS_ACR:
    case PCSC_RUT_ACS_ACR_1222L: return std::make_shared<TopazACSACRCommands>();
    case PCSC_RUT_SCM: return std::make_shared<TopazSCMCommands>();
    case PCSC_RUT_SPRINGCARD: return std::make_shared<TopazSpringCardCommands>();
    case PCSC_RUT_OMNIKEY_XX27: return std::make_shared<TopazOmnikeyXX27Commands>();
    default: return std::make_shared<TopazPCSCCommands>();
    }
}

/**
 * \brief SAM AV1 / AV2 / AV3 commands, with a new SAM DESFire crypto context.
 */
template <typename SAMCommandsType>
std::shared_ptr<Commands> createSAMCommands()
{
    auto commands = std::make_shared<SAMCommandsType>();
    commands->setCrypto(std::make_shared<SAMDESfireCrypto>());
    return commands;
}

/**
 * \brief Gives the SAM a new SAM DESFire crypto context.
 */
void setNewSAMDESFireCrypto(const std::shared_ptr<SAMChip> &samChip)
{
    auto samcrypto = std::make_shared<SAMDESfireCrypto>();
    if (samChip->getCardType() == CHIP_SAMAV1)
        std::dynamic_pointer_cast<SAMAV1ISO7816Commands>(samChip->getCommands())->setCrypto(samcrypto);
    else if (samChip->getCardType() == CHIP_SAMAV2)
        std::dynamic_pointer_cast<SAMAV2ISO7816Commands>(samChip->getCommands())->setCrypto(samcrypto);
    else if (samChip->getCardType() == CHIP_SAMAV3)
        std::dynamic_pointer_cast<SAMAV3ISO7816Commands>(samChip->getCommands())->setCrypto(samcrypto);
}

/**
 * \brief A plain ISO 7816 reader/card adapter over the given data transport.
 */
std::shared_ptr<ReaderCardAdapter>
createISO7816ReaderCardAdapter(const std::shared_ptr<DataTransport> &dataTransport)
{
    auto rca = std::make_shared<ISO7816ReaderCardAdapter>();
    rca->setDataTransport(dataTransport);
    return rca;
}

/**
 * \brief Compiles a reader name as a regular expression.
 *
 * \return false if the name is not a valid regular expression: that's completely fine for a reader name.
 */
bool compileReaderNameRegex(const std::string &name, std::regex &pattern)
{
    try
    {
        pattern.assign(name);
        return true;
    }
    catch (const std::regex_error &)
    {
        return false;
    }
}

/**
 * \brief Matches a reader name against a compiled regular expression; a matching error is not a match.
 */
bool readerNameMatches(const std::string &readerName, const std::regex &pattern)
{
    try
    {
        return std::regex_match(readerName, pattern);
    }
    catch (const std::regex_error &)
    {
        return false;
    }
}

/**
 * \brief Finds the connected reader a requested name designates.
 *
 * A reader whose name equals the requested name wins. Otherwise the requested name is tried as a regular
 * expression, and the last matching reader wins. The regular expression is compiled once, only if needed.
 *
 * \return The reader name to use, or an empty string if no reader matches.
 */
std::string findMatchingReaderName(const std::string &requestedName, const ReaderList &readers)
{
    std::string matchedName;
    std::regex pattern;
    bool patternCompiled = false;
    bool patternValid    = false;

    for (const auto &reader : readers)
    {
        const std::string readerName = reader->getName();
        if (readerName == requestedName)
            return requestedName;

        if (!patternCompiled)
        {
            patternCompiled = true;
            patternValid    = compileReaderNameRegex(requestedName, pattern);
        }
        if (patternValid && readerNameMatches(readerName, pattern))
            matchedName = readerName;
    }
    return matchedName;
}

} // namespace

PCSCReaderUnit::PCSCReaderUnit(const std::string &name)
    : ISO7816ReaderUnit(READER_PCSC)
    , d_name(name)
    , d_connectedName(name)
{
    d_card_type = CHIP_UNKNOWN;

    try
    {
        boost::property_tree::ptree pt;
        read_xml((boost::filesystem::current_path().string() + "/PCSCReaderUnit.config"), pt);
        d_card_type = pt.get("config.cardType", CHIP_UNKNOWN);
    }
    catch (...)
    {
    }

    d_readerUnitConfig = std::make_shared<PCSCReaderUnitConfiguration>();
    ReaderUnit::setDefaultReaderCardAdapter(std::make_shared<PCSCReaderCardAdapter>());
}

PCSCReaderUnit::~PCSCReaderUnit()
{
    d_insertedChip = nullptr;
    if (d_proxyReaderUnit)
        d_proxyReaderUnit->d_insertedChip = nullptr;

    LOG(LogLevel::INFOS) << "Reader unit destruction...";

    if (PCSCReaderUnit::isConnected())
    {
        try
        {
            PCSCReaderUnit::disconnect();
        }
        catch (std::exception &ex)
        {
            LOG(LogLevel::ERRORS) << "Error when disconnecting the reader: " << ex.what();
        }
    }
}

std::string PCSCReaderUnit::getName() const
{
    return d_name;
}

void PCSCReaderUnit::setName(const std::string &name)
{
    d_name = name;

    if (this->getPCSCType() == PCSC_RUT_DEFAULT)
    {
        // Once the proxy is set, getConfiguration() returns its own.
        const auto contexts = getConfiguration()->getKeyStorageContexts();
        d_proxyReaderUnit = createPCSCReaderUnit(d_name);
        d_proxyReaderUnit->makeProxy(std::dynamic_pointer_cast<PCSCReaderUnit>(shared_from_this()), getPCSCConfiguration());
        d_proxyReaderUnit->getConfiguration()->setKeyStorageContexts(contexts);
    }
}

std::string PCSCReaderUnit::getConnectedName()
{
    LLA_FORWARD_TO_PROXY(getName());

    return ((d_connectedName != "") ? d_connectedName : d_name);
}

const SCARDHANDLE &PCSCReaderUnit::getHandle() const
{
    static SCARDHANDLE nullhandle = 0;
    if (connection_)
        return connection_->handle_;
    return nullhandle;
}

void PCSCReaderUnit::serialize(boost::property_tree::ptree &parentNode)
{
    LLA_FORWARD_TO_PROXY(serialize(parentNode));

    boost::property_tree::ptree node;
    ReaderUnit::serialize(node);
    node.put("Name", d_name);
    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void PCSCReaderUnit::unSerialize(boost::property_tree::ptree &node)
{
    d_name = node.get_child("Name").get_value<std::string>();
    std::shared_ptr<PCSCReaderUnitConfiguration> pcscRUC = getPCSCConfiguration();
    PCSCReaderUnitType pcscType                          = getPCSCType();
    d_proxyReaderUnit                                    = createPCSCReaderUnit(d_name);
    if (d_proxyReaderUnit->getPCSCType() == pcscType)
    {
        d_proxyReaderUnit.reset();
    }
    else
    {
        d_proxyReaderUnit->makeProxy(std::dynamic_pointer_cast<PCSCReaderUnit>(shared_from_this()), pcscRUC);
    }

    if (d_proxyReaderUnit)
    {
        d_proxyReaderUnit->unSerialize(node);
    }
    else
    {
        ReaderUnit::unSerialize(node);
    }
}

std::shared_ptr<PCSCReaderUnit>
PCSCReaderUnit::createPCSCReaderUnit(const std::string &readerName)
{
    std::shared_ptr<ReaderUnit> reader = LibraryManager::getInstance()->getReader(readerName);
    if (reader)
        assert(std::dynamic_pointer_cast<PCSCReaderUnit>(reader));
    else
    {
        reader = std::make_shared<PCSCReaderUnit>(readerName);
    }
    return std::dynamic_pointer_cast<PCSCReaderUnit>(reader);
}

PCSCReaderUnitType PCSCReaderUnit::getPCSCType() const
{
    LLA_FORWARD_TO_PROXY(getPCSCType());

    return PCSC_RUT_DEFAULT;
}

bool PCSCReaderUnit::isConnected()
{
    LLA_FORWARD_TO_PROXY(isConnected());
    return connection_ && connection_->handle_;
}

bool PCSCReaderUnit::waitInsertion(unsigned int maxwait)
{
    if (isConnected())
    {
        LOG(LogLevel::ERRORS) << EXCEPTION_MSG_CONNECTED;
        disconnect();
    }

    if (Settings::getInstance()->SeeWaitInsertionLog)
    {
        LOG(LogLevel::INFOS) << "Waiting card insertion...";
    }

    teardown_pcsc_connection();

    SPtrStringVector readers_names;
    ReaderStateVector readers;
    tie(readers_names, readers) = prepare_poll_parameters();
    ElapsedTimeCounter time_counter;
    do
    {
        auto provider = getPCSCReaderProvider();
        EXCEPTION_ASSERT_WITH_LOG(provider, LibLogicalAccessException, "PCSC Reader Provider is null.");
        LONG r = SCardGetStatusChange(
            provider->getContext(),
            ((maxwait == 0) ? INFINITE : static_cast<DWORD>(maxwait - time_counter.elapsed())), &readers[0],
            static_cast<DWORD>(readers.size()));
        if (SCARD_S_SUCCESS == r)
        {
            for (size_t i = 0; i < readers.size(); ++i)
            {
                if ((SCARD_STATE_CHANGED & readers[i].dwEventState) != 0)
                {
                    readers[i].dwCurrentState = readers[i].dwEventState;
                    if ((SCARD_STATE_PRESENT & readers[i].dwEventState) != 0)
                    {
                        // The current reader detected a card. Great, let's use it.

                        atr_ = std::vector<uint8_t>(readers[i].rgbAtr,
                                                    readers[i].rgbAtr + readers[i].cbAtr);

                        // Create the proxy now, so the ATR parser operate on the correct
                        // reader type. -- This help with some reader-specific ATR.
                        std::string connectedReader = std::string(readers[i].szReader);
                        waitInsertion_create_proxy(connectedReader);
                        std::string cardType = ATRParser::guessCardType(atr_, getPCSCType());
                        LOG(INFOS) << "Guessed card type from atr: " << cardType;
                        return process_insertion(cardType, maxwait, time_counter);
                    }
                }
            }
        }
        else if (r != SCARD_E_TIMEOUT)
        {
            if (Settings::getInstance()->SeeWaitInsertionLog)
            {
                LOG(LogLevel::ERRORS) << "Cannot get status change: " << r << ".";
            }
            PCSCDataTransport::CheckCardError(static_cast<unsigned int>(r));
            break;
        }
    } while (maxwait == 0 || time_counter.elapsed() < maxwait);
    return false;
}

bool PCSCReaderUnit::waitRemoval(unsigned int maxwait)
{
    if (d_proxyReaderUnit)
    {
        if (d_proxyReaderUnit->waitRemoval(maxwait))
        {
            if (d_name == "")
            {
                d_insertedChip = nullptr;
                d_proxyReaderUnit.reset();
            }
            return true;
        }

        return false;
    }

    disconnect();
    assert(connection_ == nullptr);
    if (isConnected())
    {
        THROW_EXCEPTION_WITH_LOG(CardException, EXCEPTION_MSG_CONNECTED);
    }

    if (Settings::getInstance()->SeeWaitRemovalLog)
    {
        LOG(LogLevel::INFOS) << "Waiting card removal...";
    }

    std::string reader = getConnectedName();

    auto readers_count = getReaderProvider()->getReaderList().size();

    if (reader != "")
    {
        readers_count = 1;
    }

    if (readers_count == 0)
    {
        THROW_EXCEPTION_WITH_LOG(CardException, EXCEPTION_MSG_NOREADER);
    }

    std::vector<std::string> reader_names(readers_count);
    std::vector<SCARD_READERSTATE> readers(readers_count);

    if (reader != "")
    {
        reader_names[0]           = reader;
        readers[0].dwCurrentState = SCARD_STATE_UNAWARE;
        readers[0].dwEventState   = SCARD_STATE_UNAWARE;
        readers[0].szReader       = reader_names[0].data();
    }
    else
    {
        for (size_t i = 0; i < readers_count; ++i)
        {
            reader_names[i] = getReaderProvider()->getReaderList().at(i)->getName();
            readers[i].dwCurrentState = SCARD_STATE_UNAWARE;
            readers[i].dwEventState   = SCARD_STATE_UNAWARE;
            readers[i].szReader       = reader_names[i].data();
        }
    }

    reader.clear();

    LONG r = SCardGetStatusChange(getPCSCReaderProvider()->getContext(),
                                  ((maxwait == 0) ? INFINITE : static_cast<DWORD>(maxwait)), readers.data(),
                                  static_cast<DWORD>(readers_count));
    if (SCARD_S_SUCCESS == r)
    {
        for (size_t i = 0; i < readers_count; ++i)
        {
            if ((SCARD_STATE_PRESENT & readers[i].dwEventState) == 0)
            {
                reader = std::string(readers[i].szReader);
                break;
            }
        }

        if (reader == "")
        {
            for (size_t i = 0; i < readers_count; ++i)
            {
                readers[i].dwCurrentState = readers[i].dwEventState;
            }

            bool loop;
            ElapsedTimeCounter time_counter;
            do
            {
                loop = false;
                r    = SCardGetStatusChange(getPCSCReaderProvider()->getContext(),
                                         ((maxwait == 0) ? INFINITE : static_cast<DWORD>(maxwait)),
                                         readers.data(), static_cast<DWORD>(readers_count));
                if (SCARD_S_SUCCESS == r)
                {
                    if ((maxwait == 0) || time_counter.elapsed() < maxwait)
                    {
                        loop = true;
                    }
                    for (size_t i = 0; i < readers_count; ++i)
                    {
                        if ((SCARD_STATE_PRESENT & readers[i].dwEventState) == 0)
                        {
                            loop = false;

                            reader = std::string(readers[i].szReader);
                            break;
                        }
                        // Wait for the next change instead of getting this one again.
                        readers[i].dwCurrentState = readers[i].dwEventState;
                    }
                }
                else
                {
                    if (r != SCARD_E_TIMEOUT)
                    {
                        if (Settings::getInstance()->SeeWaitRemovalLog)
                        {
                            LOG(LogLevel::ERRORS) << "Cannot get status change: " << r << ".";
                        }
                        PCSCDataTransport::CheckCardError(r);
                    }
                }
            } while (loop);
        }
    }

    if (!reader.empty())
    {
        if (d_name.empty())
        {
            d_proxyReaderUnit.reset();
        }
        d_insertedChip.reset();
        d_connectedName = d_name;
    }

    assert(connection_ == nullptr);
    return (!reader.empty());
}

bool PCSCReaderUnit::connect()
{
    return connect(getPCSCConfiguration()->getShareMode());
}

bool PCSCReaderUnit::connect(PCSCShareMode share_mode)
{
    LOG(LogLevel::INFOS) << "Connecting to the chip... Share mode {" << share_mode << "}";
    bool ret = false;
    if (d_proxyReaderUnit)
    {
        LOG(LogLevel::INFOS) << "Need to use a proxy reader !";
        ret = d_proxyReaderUnit->connect(share_mode);
    }
    else
    {
        if (isConnected())
        {
            disconnect();
        }
        setup_pcsc_connection(share_mode);

        if (d_insertedChip && d_insertedChip->getGenericCardType() == CHIP_SAM)
            connection_->setDisposition(SCARD_UNPOWER_CARD);
        else
            connection_->setDisposition(SCARD_LEAVE_CARD);

        LOG(LogLevel::INFOS) << "SCardConnect Success !";
        if (d_insertedChip)
        {
            d_insertedChip = adjustChip(d_insertedChip);
        }
        ret = true;
    }

    if (ret)
    {
        // Unknown T=CL card, we have to send specific reader command to determine the
        // type (A or B ?)
        if (d_insertedChip && d_insertedChip->getCardType() == "GENERIC_T_CL")
        {
            LOG(LogLevel::INFOS) << "Inserted chip is {CT_GENERIC_T_CL}. Looking for type A or B...";
            if (d_proxyReaderUnit)
            {
                setSingleChip(d_proxyReaderUnit->getSingleChip());
            }
            else
            {
                bool isTypeA = false;
                bool isTypeB = false;
                getT_CL_ISOType(isTypeA, isTypeB);

                std::shared_ptr<Chip> newChip;
                if (isTypeA)
                {
                    LOG(LogLevel::INFOS) << "Type A detected !";
                    newChip = createChip("GENERIC_T_CL_A");
                }
                else if (isTypeB)
                {
                    LOG(LogLevel::INFOS) << "Type B detected !";
                    newChip = createChip("GENERIC_T_CL_B");
                }

                if (newChip)
                {
                    newChip->setChipIdentifier(d_insertedChip->getChipIdentifier());
                    d_insertedChip = newChip;
                }
                else
                {
                    LOG(LogLevel::INFOS) << "Unable to find the type !";
                }
            }
        }
    }
    if (ret)
        cardConnected();
    return ret;
}

void PCSCReaderUnit::reset(int action)
{
    reconnect(action);
}

bool PCSCReaderUnit::reconnect(int action)
{
    if (d_proxyReaderUnit && action != -1) // -1 action is a workaround to skip proxy reader unit
    {
        return d_proxyReaderUnit->reconnect(action);
    }

    if (connection_)
        connection_->reconnect(action);

    if (!ISO7816ReaderUnit::reconnect(action))
        return false;

    return isConnected();
}

void PCSCReaderUnit::disconnect()
{
    LOG(LogLevel::INFOS) << "Disconnecting from the chip.";

    LLA_FORWARD_TO_PROXY(disconnect());

    if (isConnected())
    {
        teardown_pcsc_connection();
    }
}

bool PCSCReaderUnit::connectToReader()
{
    LOG(LogLevel::INFOS) << "Connecting to reader...";

    LLA_FORWARD_TO_PROXY(connectToReader());

    return ISO7816ReaderUnit::connectToReader();
}

void PCSCReaderUnit::disconnectFromReader()
{
    LOG(LogLevel::INFOS) << "Disconnecting from reader...";

    LLA_FORWARD_TO_PROXY(disconnectFromReader());

    ISO7816ReaderUnit::disconnectFromReader();
    teardown_pcsc_connection();
}

ByteVector PCSCReaderUnit::getCardSerialNumber()
{
    return getDefaultPCSCReaderCardAdapter()->sendAPDUCommand(0xFF, 0xCA, 0x00, 0x00, 0x00).getData();
}

const std::vector<uint8_t> &PCSCReaderUnit::getATR() const
{
    return atr_;
}

std::shared_ptr<ReaderCardAdapter> PCSCReaderUnit::getReaderCardAdapter(std::string type)
{
    LLA_FORWARD_TO_PROXY(getReaderCardAdapter(type));

    return getDefaultReaderCardAdapter();
}

std::shared_ptr<Chip> PCSCReaderUnit::createChip(std::string type)
{
    LLA_FORWARD_TO_PROXY(createChip(type));

    auto chip = ReaderUnit::createChip(type);
    if (!chip)
        return nullptr;

    type = chip->getCardType(); // type may not be what we expected, it may be unsupported.
    const auto readerType = getPCSCType();

    LOG(LogLevel::INFOS)
        << "Chip (" << type
        << ") created, creating other associated objects... Reader PCSC Type is "
        << readerType;

    std::shared_ptr<ReaderCardAdapter> rca = getReaderCardAdapter(type);
    std::shared_ptr<Commands> commands;
    std::shared_ptr<ResultChecker> resultChecker = createDefaultResultChecker();

    if (type == CHIP_MIFARE1K || type == CHIP_MIFARE4K || type == CHIP_MIFAREMINI ||
        type == CHIP_MIFARE)
    {
        commands = createMifareCommands(readerType, resultChecker);
    }
    else if (chip->getGenericCardType() == "HIDiClass")
    {
        // HID iClass cards have a lot of restriction on license use from HID Global,
        // so we try to load it dynamically if the dynamic library is side by side,
        // otherwise we don't mind.
        commands = chip->getCommands();
        if (commands)
        {
            rca = commands->getReaderCardAdapter();
        }
        else
        {
            LOG(LogLevel::WARNINGS) << "Cannot found HIDiClass commands.";
        }
    }
    else if (type == CHIP_DUOX)
    {
        commands      = std::make_shared<DUOXISO7816Commands>();
        resultChecker = std::make_shared<DUOXISO7816ResultChecker>();
    }
    else if (type == CHIP_DESFIRE_EV2)
    {
        commands      = std::make_shared<DESFireEV2ISO7816Commands>();
        resultChecker = std::make_shared<DESFireISO7816ResultChecker>();
    }
    else if (type == CHIP_DESFIRE_EV3)
    {
        commands      = std::make_shared<DESFireEV3ISO7816Commands>();
        resultChecker = std::make_shared<DESFireISO7816ResultChecker>();
    }
    else if (type == CHIP_DESFIRE_LIGHT)
    {
        commands      = std::make_shared<DESFireLightISO7816Commands>();
        resultChecker = std::make_shared<DESFireISO7816ResultChecker>();
    }
    else if (type == CHIP_NTAG424DNA || type == CHIP_NTAG424DNA_TT)
    {
        commands      = std::make_shared<NTAG424DNAISO7816Commands>();
        resultChecker = std::make_shared<DESFireISO7816ResultChecker>();
    }
    else if (type == CHIP_NTAGXDNA)
    {
        commands      = std::make_shared<NTAGXDNAISO7816Commands>();
        resultChecker = std::make_shared<DESFireISO7816ResultChecker>();
    }
    else if (type == CHIP_DESFIRE_EV1)
    {
        commands      = std::make_shared<DESFireEV1ISO7816Commands>();
        resultChecker = std::make_shared<DESFireISO7816ResultChecker>();
    }
    else if (type == CHIP_DESFIRE)
    {
        commands      = std::make_shared<DESFireISO7816Commands>();
        resultChecker = std::make_shared<DESFireISO7816ResultChecker>();
    }
    else if (chip->getGenericCardType() == CHIP_ISO15693)
    {
        commands = createISO15693Commands(readerType);
    }
    else if (type == CHIP_ISO7816)
    {
        commands = std::make_shared<ISO7816ISO7816Commands>();
    }
    else if (type == CHIP_TWIC)
    {
        commands = std::make_shared<TwicISO7816Commands>();
    }
    else if (type == CHIP_CPS3)
    {
        commands = std::make_shared<CPS3ISO7816Commands>();
    }
    else if (type == CHIP_MIFAREULTRALIGHT)
    {
        commands = std::make_shared<MifareUltralightPCSCCommands>();
    }
    else if (type == CHIP_MIFAREULTRALIGHTEV1 || type == CHIP_NTAG21X)
    {
        commands = createRawMifareUltralightCommands<MifareUltralightEV1PCSCCommands>(readerType);
    }
    else if (type == CHIP_MIFAREULTRALIGHTAES)
    {
        commands = createRawMifareUltralightCommands<MifareUltralightAESPCSCCommands>(readerType);
    }
    else if (type == CHIP_MIFAREULTRALIGHTC)
    {
        commands = createMifareUltralightCCommands(readerType);
    }
    else if (type == CHIP_ALIRO)
    {
        commands      = std::make_shared<AliroISO7816Commands>();
        resultChecker = std::make_shared<ISO7816ResultChecker>();
    }
    else if (type == CHIP_GLOBALPLATFORM)
    {
        // No result checker: these commands examine the status themselves.
        commands = std::make_shared<GlobalPlatformISO7816Commands>();
    }
    else if (type == CHIP_JCOP)
    {
        commands = std::make_shared<JCOPISO7816Commands>();
    }
    else if (type == CHIP_CALYPSO)
    {
        commands      = std::make_shared<CalypsoISO7816Commands>();
        resultChecker = std::make_shared<CalypsoISO7816ResultChecker>();
    }
    else if (type == CHIP_CALYPSOSAM)
    {
        commands      = std::make_shared<CalypsoSAMISO7816Commands>();
        resultChecker = std::make_shared<CalypsoSAMISO7816ResultChecker>();
    }
    else if (type == CHIP_SAMAV1)
    {
        commands      = createSAMCommands<SAMAV1ISO7816Commands>();
        resultChecker = std::make_shared<SAMISO7816ResultChecker>();
    }
    else if (type == CHIP_SAMAV2)
    {
        commands      = createSAMCommands<SAMAV2ISO7816Commands>();
        resultChecker = std::make_shared<SAMISO7816ResultChecker>();
    }
    else if (type == CHIP_SAMAV3)
    {
        commands      = createSAMCommands<SAMAV3ISO7816Commands>();
        resultChecker = std::make_shared<SAMISO7816ResultChecker>();
    }
    else if (type.find("MifarePlus") == 0)
    {
        configure_mifareplus_chip(chip, commands, resultChecker);
    }
    else if (type == CHIP_SEOS)
    {
        commands = LibraryManager::getInstance()->getCommands("SeosISO7816");
        if (!commands)
            THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "Could not load SeosISO7816 Commands.");
    }
    else if (type == CHIP_SEPROCESSOR_PUBLIC)
    {
        commands = LibraryManager::getInstance()->getCommands("SEProcessorISO7816");
        if (!commands)
            THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "Could not load SEProcessorISO7816 Commands.");
    }
    else if (type == CHIP_PROX)
    {
        // Dummy command that simply holds reader card adapter and data transport.
        commands = std::make_shared<DummyCommands>();
    }
    else if (chip->getGenericCardType() == CHIP_FELICA)
    {
        commands = createFeliCaCommands(readerType);
    }
    else if (type == CHIP_EPASS)
    {
        commands = std::make_shared<EPassISO7816Commands>();
        rca      = createISO7816ReaderCardAdapter(getDefaultReaderCardAdapter()->getDataTransport());
    }
    else if (type == CHIP_YUBIKEY)
    {
        commands = std::make_shared<YubikeyISO7816Commands>();
    }
    else if (type == CHIP_TOPAZ)
    {
        commands = createTopazCommands(readerType);
    }
    else if (type == CHIP_NEDAP_MOBILE_ACCESS)
    {
        commands      = std::make_shared<NedapMobileAccessISO7816Commands>();
        rca           = createISO7816ReaderCardAdapter(getDefaultReaderCardAdapter()->getDataTransport());
        resultChecker = std::make_shared<DESFireISO7816ResultChecker>();
    }

    if (type == CHIP_DESFIRE || type == CHIP_DESFIRE_EV1)
    {
        for (const auto &sam : getSAMContexts())
        {
            if (sam->getSAMChip())
                setNewSAMDESFireCrypto(sam->getSAMChip());
        }
    }

    LOG(LogLevel::INFOS)
        << "Other objects created, making association (ReaderCardAdapter empty? " << !rca
        << " - Commands empty? " << !commands << ")...";

    if (rca)
    {
        rca->setResultChecker(resultChecker);
        std::shared_ptr<DataTransport> dt = getDataTransport();
        if (dt)
        {
            LOG(LogLevel::INFOS) << "Data transport forced to a specific one.";
            rca->setDataTransport(dt);
        }

        dt = rca->getDataTransport();
        if (dt)
        {
            dt->setReaderUnit(shared_from_this());
        }
    }

    if (commands)
    {
        commands->setReaderCardAdapter(rca);
        commands->setChip(chip);
        chip->setCommands(commands);
    }

    LOG(LogLevel::INFOS) << "Object creation done.";
    return chip;
}

std::shared_ptr<Chip> PCSCReaderUnit::getSingleChip()
{
    LLA_FORWARD_TO_PROXY(getSingleChip());
    return d_insertedChip;
}

std::vector<std::shared_ptr<Chip>> PCSCReaderUnit::getChipList()
{
    LLA_FORWARD_TO_PROXY(getChipList());
    std::vector<std::shared_ptr<Chip>> chipList;
    std::shared_ptr<Chip> singleChip = getSingleChip();
    if (singleChip)
    {
        chipList.push_back(singleChip);
    }
    return chipList;
}

std::shared_ptr<PCSCReaderCardAdapter> PCSCReaderUnit::getDefaultPCSCReaderCardAdapter()
{
    return std::dynamic_pointer_cast<PCSCReaderCardAdapter>(getDefaultReaderCardAdapter());
}

std::string PCSCReaderUnit::getReaderSerialNumber()
{
    LLA_FORWARD_TO_PROXY(getReaderSerialNumber());

    std::string serialno = "";
    DWORD seriallen      = 0;
    if (SCARD_S_SUCCESS == SCardGetAttrib(getHandle(), SCARD_ATTR_VENDOR_IFD_SERIAL_NO,
                                          (LPBYTE) nullptr, &seriallen) &&
        seriallen > 0)
    {
        seriallen += 1;
        std::vector<char> serialbuf(seriallen, 0x00);
        if (SCARD_S_SUCCESS == SCardGetAttrib(getHandle(),
                                              SCARD_ATTR_VENDOR_IFD_SERIAL_NO,
                                              reinterpret_cast<LPBYTE>(serialbuf.data()), &seriallen))
        {
            serialno = std::string(serialbuf.data());
        }
    }

    return serialno;
}

std::shared_ptr<PCSCReaderProvider> PCSCReaderUnit::getPCSCReaderProvider() const
{
    LLA_FORWARD_TO_PROXY(getPCSCReaderProvider());
    return std::dynamic_pointer_cast<PCSCReaderProvider>(getReaderProvider());
}

void PCSCReaderUnit::makeProxy(
    std::shared_ptr<PCSCReaderUnit> readerUnit,
    std::shared_ptr<PCSCReaderUnitConfiguration> readerUnitConfig)
{
    d_card_type      = readerUnit->getCardType();
    d_readerProvider = readerUnit->getReaderProvider();
    if (getPCSCConfiguration()->getPCSCType() == readerUnitConfig->getPCSCType())
    {
        d_readerUnitConfig = readerUnitConfig;
    }
    else
    {
        d_readerUnitConfig->setKeyStorageContexts(readerUnitConfig->getKeyStorageContexts());
    }

    atr_           = readerUnit->getATR();
    d_insertedChip = readerUnit->getSingleChip();
}

void PCSCReaderUnit::setSingleChip(std::shared_ptr<Chip> chip)
{
    d_insertedChip = chip;
}

std::shared_ptr<ReaderUnitConfiguration> PCSCReaderUnit::getConfiguration() const
{
    LLA_FORWARD_TO_PROXY(getConfiguration());

    return d_readerUnitConfig;
}

void PCSCReaderUnit::setConfiguration(std::shared_ptr<ReaderUnitConfiguration> config)
{
    LLA_FORWARD_TO_PROXY(setConfiguration(config));

    d_readerUnitConfig = config;
}

void PCSCReaderUnit::setOwnSAMContext(std::shared_ptr<SAMKeyStorageContext> context)
{
    LLA_FORWARD_TO_PROXY(setOwnSAMContext(context));

    ISO7816ReaderUnit::setOwnSAMContext(context);
}

void PCSCReaderUnit::changeReaderKey(std::shared_ptr<ReaderMemoryKeyStorage> keystorage, const ByteVector &key)
{
    LLA_FORWARD_TO_PROXY(changeReaderKey(keystorage, key));
}

void PCSCReaderUnit::getT_CL_ISOType(bool &isTypeA, bool &isTypeB)
{
    LLA_FORWARD_TO_PROXY(getT_CL_ISOType(isTypeA, isTypeB));

    isTypeA = false;
    isTypeB = false;
}

std::shared_ptr<PCSCReaderUnit> PCSCReaderUnit::getProxyReaderUnit() const
{
    return d_proxyReaderUnit;
}

TechnoBitset PCSCReaderUnit::getCardTechnologies()
{
    LLA_FORWARD_TO_PROXY(getCardTechnologies());
    return ReaderUnit::getCardTechnologies();
}

void PCSCReaderUnit::setCardTechnologies(const TechnoBitset &bitset)
{
    LLA_FORWARD_TO_PROXY(setCardTechnologies(bitset));
    ReaderUnit::setCardTechnologies(bitset);
}

std::shared_ptr<LCDDisplay> PCSCReaderUnit::getLCDDisplay()
{
    LLA_FORWARD_TO_PROXY(getLCDDisplay());
    return ReaderUnit::getLCDDisplay();
}

void PCSCReaderUnit::setLCDDisplay(std::shared_ptr<LCDDisplay> d)
{
    LLA_FORWARD_TO_PROXY(setLCDDisplay(d));
    ReaderUnit::setLCDDisplay(d);
}

std::shared_ptr<LEDBuzzerDisplay> PCSCReaderUnit::getLEDBuzzerDisplay()
{
    LLA_FORWARD_TO_PROXY(getLEDBuzzerDisplay());
    return ReaderUnit::getLEDBuzzerDisplay();
}

void PCSCReaderUnit::setLEDBuzzerDisplay(std::shared_ptr<LEDBuzzerDisplay> lbd)
{
    LLA_FORWARD_TO_PROXY(setLEDBuzzerDisplay(lbd));
    ReaderUnit::setLEDBuzzerDisplay(lbd);
}

ReaderServicePtr PCSCReaderUnit::getService(const ReaderServiceType &type)
{
    LLA_FORWARD_TO_PROXY(getService(type));
    return ReaderUnit::getService(type);
}

void PCSCReaderUnit::beginTransaction()
{
    LLA_FORWARD_TO_PROXY(beginTransaction());
    LONG r = SCardBeginTransaction(getHandle());
    if (SCARD_S_SUCCESS != r)
    {
        THROW_EXCEPTION_WITH_LOG(CardException, "Failed SCardBeginTransaction error: " + std::to_string(r));
    }
}

void PCSCReaderUnit::endTransaction(DWORD dwDisposition)
{
    LLA_FORWARD_TO_PROXY(endTransaction(dwDisposition));
    LONG r = SCardEndTransaction(getHandle(), dwDisposition);
    if (SCARD_S_SUCCESS != r)
    {
        THROW_EXCEPTION_WITH_LOG(CardException, "Failed SCardEndTransaction error: " + std::to_string(r));
    }
}

std::shared_ptr<void> PCSCReaderUnit::lockCard()
{
    beginTransaction();
    // Not kept alive: a disconnection also ends the transaction.
    const std::weak_ptr<ReaderUnit> unit = shared_from_this();
    return std::shared_ptr<void>(this, [unit](void *) {
        try
        {
            const auto reader = std::dynamic_pointer_cast<PCSCReaderUnit>(unit.lock());
            if (reader)
                reader->endTransaction();
        }
        catch (const std::exception &e)
        {
            LOG(LogLevel::WARNINGS) << "Can't end the PC/SC transaction: " << e.what();
        }
    });
}

unsigned long PCSCReaderUnit::getActiveProtocol() const
{
    LLA_FORWARD_TO_PROXY(getActiveProtocol());
    if (connection_)
        return connection_->active_protocol_;
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "No active connection.");
}

PCSCShareMode PCSCReaderUnit::getShareMode() const
{
    LLA_FORWARD_TO_PROXY(getShareMode());
    if (connection_)
        return connection_->share_mode_;
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "No active connection.");
}

void PCSCReaderUnit::setup_pcsc_connection(PCSCShareMode share_mode)
{
    LLA_FORWARD_TO_PROXY(setup_pcsc_connection(share_mode));
    assert(connection_ == nullptr);
    if (share_mode == SC_DIRECT)
    {
        assert(getPCSCReaderProvider());
        connection_ = std::make_unique<PCSCConnection>(
            SC_DIRECT,
            0, // No protocol
            getPCSCReaderProvider()->getContext(), getConnectedName());

        auto ctl_data_transport = std::make_shared<PCSCControlDataTransport>();
        ctl_data_transport->setReaderUnit(shared_from_this());
        getDefaultReaderCardAdapter()->setResultChecker(createDefaultResultChecker());
        getDefaultReaderCardAdapter()->setDataTransport(ctl_data_transport);
    }
    else
    {
        connection_ = std::make_unique<PCSCConnection>(
            share_mode, getPCSCConfiguration()->getTransmissionProtocol(),
            getPCSCReaderProvider()->getContext(), getConnectedName());

        auto data_transport = std::make_shared<PCSCDataTransport>();
        data_transport->setReaderUnit(shared_from_this());
        getDefaultReaderCardAdapter()->setDataTransport(data_transport);
    }
}

void PCSCReaderUnit::teardown_pcsc_connection()
{
    // Tears down the connection of both units.
    if (d_proxyReaderUnit)
    {
        d_proxyReaderUnit->teardown_pcsc_connection();
    }
    connection_ = nullptr;
}

void PCSCReaderUnit::configure_mifareplus_chip(
    std::shared_ptr<Chip> chip, std::shared_ptr<Commands> &commands,
    std::shared_ptr<ResultChecker> &resultChecker) const
{
    // It's possible we are in security level 1. In this case,
    // The chip type is MifarePlusSL1Chip (MifarePlusSL1_2kChip or 4k).
    // We just need to plug the command object for SL1 Mifare.
    auto mfp_sl1 = std::dynamic_pointer_cast<MifarePlusSL1Chip>(chip);
    if (mfp_sl1)
    {
        LOG(INFOS) << "The mifare plus is in security level 1.";

        switch (getPCSCType())
        {
        case PCSC_RUT_OMNIKEY_XX27:
            commands      = std::make_shared<MifarePlusSL1Policy<MifarePlusSL1PCSCCommands, MifarePCSCCommands>>();
            resultChecker = std::make_shared<MifareOmnikeyXX27ResultChecker>();
            break;
        case PCSC_RUT_OMNIKEY_XX21:
        case PCSC_RUT_OMNIKEY_LAN_XX21:
        case PCSC_RUT_OMNIKEY_XX22:
        case PCSC_RUT_OMNIKEY_XX23: // TODO: check it is really the same APDU for Omnikey 5022-CL and 5023-CL
            commands = std::make_shared<MifarePlusSL1Policy<MifarePlusOmnikeyXX21SL1Commands, MifareOmnikeyXX21Commands>>();
            break;
        case PCSC_RUT_ACS_ACR_1222L: commands = std::make_shared<MifarePlusSL1Policy<MifarePlusACSACR1222L_SL1Commands, MifareACR1222LCommands>>(); break;
        case PCSC_RUT_ACS_ACR: commands = std::make_shared<MifarePlusSL1Policy<MifarePlusSL1Commands, MifareACR1222LCommands>>(); break;
        case PCSC_RUT_SCM: commands = std::make_shared<MifarePlusSL1Policy<MifarePlusSL1Commands, MifareSCMCommands>>(); break;
        case PCSC_RUT_CHERRY: commands = std::make_shared<MifarePlusSL1Policy<MifarePlusSL1Commands, MifareCherryCommands>>(); break;
        case PCSC_RUT_ID3_CL1356:
            commands      = std::make_shared<MifarePlusSL1Policy<MifarePlusSL1Commands, MifareCL1356Commands>>();
            resultChecker = std::make_shared<ID3ResultChecker>();
            break;
        case PCSC_RUT_SPRINGCARD:
            commands = std::make_shared<MifarePlusSL1Policy<MifarePlusSpringcardSL1Commands, MifareSpringCardCommands>>();
            break;
        default: commands = std::make_shared<MifarePlusSL1PCSCCommands>(); break;
        }

        return;
    }

    LOG(INFOS) << "Detected some kind of MifarePlus..." << chip->getCardType();
    auto mfp = std::dynamic_pointer_cast<MifarePlusChip>(chip);
    assert(mfp);
    if (mfp->getSecurityLevel() == 0)
    {
        LOG(INFOS) << "The mifare plus is in security level 0.";
        commands = std::make_shared<MifarePlusSL0Commands>();
    }
    else if (mfp->getSecurityLevel() == 3)
    {
        LOG(INFOS) << "The mifare plus is in security level 3.";
        commands = std::make_shared<MifarePlusSL3PCSCCommands>();
    }
    else if (mfp->getSecurityLevel() == -1) // unknown
    {
        commands = std::make_shared<MifarePlusSL0Commands>(); // will be used to detect the security level.
    }
    resultChecker = std::make_shared<MifarePlusISO7816ResultChecker>();
}

std::shared_ptr<Chip>
PCSCReaderUnit::detect_mifareplus_security_level(std::shared_ptr<Chip> c)
{
    if (c->getCardType() == "MifarePlusS" || c->getCardType() == "MifarePlusX")
    {
        auto mfp = std::dynamic_pointer_cast<MifarePlusChip>(c);
        assert(mfp);

        if (mfp->getSecurityLevel() != -1)
            return c; // we already know the current SL.

        std::shared_ptr<MifarePlusSL0Commands> mfp_utils =
            std::dynamic_pointer_cast<MifarePlusSL0Commands>(c->getCommands());
        assert(mfp_utils);

        if (mfp_utils->probeLevel3())
        {
            return createChip(mfp_utils->probeLevel3_4K() ? "MifarePlus_SL3_4K"
                                                          : "MifarePlus_SL3_2K");
        }
        // Level 0 can only be recognized by writing to the card. This is left to the
        // application, with MifarePlusSL0Commands::isLevel0().
        LOG(LogLevel::WARNINGS) << "The security level of the mifare plus is unknown.";
    }
    return c;
}

std::shared_ptr<ResultChecker> PCSCReaderUnit::createDefaultResultChecker() const
{
    LLA_FORWARD_TO_PROXY(createDefaultResultChecker());
    return ISO7816ReaderUnit::createDefaultResultChecker();
}

std::shared_ptr<CardProbe> PCSCReaderUnit::createCardProbe()
{
    return std::make_shared<PCSCCardProbe>(this);
}

std::tuple<PCSCReaderUnit::SPtrStringVector, PCSCReaderUnit::ReaderStateVector>
PCSCReaderUnit::prepare_poll_parameters()
{
    size_t readers_count = 0;
    if (!getName().empty())
    {
        // use dedicated reader
        if (Settings::getInstance()->SeeWaitInsertionLog)
        {
            LOG(LogLevel::INFOS) << "Use specific reader: " << getName() << ".";
        }
        readers_count = 1;
    }
    else
    {
        readers_count = getReaderProvider()->getReaderList().size();
    }

    EXCEPTION_ASSERT_WITH_LOG(readers_count > 0, CardException, EXCEPTION_MSG_NOREADER);

    SPtrStringVector readers_names(readers_count);
    ReaderStateVector readers(readers_count);
    memset(&readers[0], 0, readers.size() * sizeof(SCARD_READERSTATE));

    if (!getName().empty())
    {
        // We try to match the provided reader name against available readers.
        // This allows to use a regex as a reader name.
        // If the provided name has a perfect match (ie is equals) to an
        // available reader, then no adjustment take place.
        const std::string adjusted_name = findMatchingReaderName(getName(), getReaderProvider()->getReaderList());
        if (!adjusted_name.empty() && adjusted_name != getName())
        {
            LOG(INFOS) << "Using adjusted reader name: " << adjusted_name
                       << " instead of " << getName();
            setName(adjusted_name);
        }

        readers_names[0]          = std::make_shared<std::string>(getName());
        readers[0].dwCurrentState = SCARD_STATE_UNAWARE;
        readers[0].dwEventState   = SCARD_STATE_UNAWARE;
        readers[0].szReader       = readers_names[0]->c_str();
    }
    else
    {
        for (size_t i = 0; i < readers_count; ++i)
        {
            readers_names[i] = std::make_shared<std::string>(getReaderProvider()->getReaderList().at(i)->getName());
            readers[i].dwCurrentState = SCARD_STATE_UNAWARE;
            readers[i].dwEventState   = SCARD_STATE_UNAWARE;
            readers[i].szReader       = readers_names[i]->c_str();
        }
    }
    return make_tuple(readers_names, readers);
}

void PCSCReaderUnit::waitInsertion_create_proxy(const std::string &reader_name)
{
    assert(!reader_name.empty());

    std::shared_ptr<PCSCReaderUnitConfiguration> pcscRUC = getPCSCConfiguration();
    if (this->getPCSCType() == PCSC_RUT_DEFAULT)
    {
        d_proxyReaderUnit = createPCSCReaderUnit(reader_name);
        if (d_proxyReaderUnit->getPCSCType() == PCSC_RUT_DEFAULT)
        {
            d_proxyReaderUnit.reset();
            d_connectedName = reader_name;
        }
        else
        {
            d_proxyReaderUnit->makeProxy(std::dynamic_pointer_cast<PCSCReaderUnit>(shared_from_this()), pcscRUC);
        }
    }
    else
    {
        // Already a proxy from serialization maybe, just copy instance information to it.
        if (d_proxyReaderUnit)
        {
            d_proxyReaderUnit->makeProxy(std::dynamic_pointer_cast<PCSCReaderUnit>(shared_from_this()), pcscRUC);
        }
    }
}

bool PCSCReaderUnit::process_insertion(const std::string &cardType, unsigned int maxwait, const ElapsedTimeCounter &elapsed)
{
    LLA_FORWARD_TO_PROXY(process_insertion(cardType, maxwait, elapsed));

    d_insertedChip = createChip((d_card_type == CHIP_UNKNOWN) ? cardType : d_card_type);
    if (d_card_type == CHIP_GENERICTAG && cardType != CHIP_UNKNOWN && cardType != CHIP_GENERICTAG)
    {
        std::dynamic_pointer_cast<GenericTagChip>(d_insertedChip)->setRealChip(createChip(cardType));
    }
    return true;
}

std::shared_ptr<Chip> PCSCReaderUnit::adjustChip(std::shared_ptr<Chip> c)
{
    if (!c)
    {
        LOG(LogLevel::ERRORS) << "Cannot adjust a null chip.";
        return c;
    }

    LOG(LogLevel::INFOS) << "Adjusting chip (" << c->getCardType() << ")...";

    const auto probe = std::dynamic_pointer_cast<PCSCCardProbe>(createCardProbe());

    EXCEPTION_ASSERT_WITH_LOG(probe != nullptr,
        LibLogicalAccessException, "Failed to create the PC/SC card probe while adjusting the chip.");

    c = detect_mifareplus_security_level(c);

    // Most readers give the same ATR for a Mifare Classic and a Mifare Plus in security
    // level 1.
    if ((c->getCardType() == CHIP_MIFARE1K || c->getCardType() == CHIP_MIFARE4K) &&
        d_card_type == CHIP_UNKNOWN && probe->is_mifare_plus())
    {
        const auto plus = createChip(c->getCardType() == CHIP_MIFARE4K
                                         ? "MifarePlus_SL1_4K"
                                         : "MifarePlus_SL1_2K");
        if (plus)
            c = plus;
    }

    // DESFire adjustment.
    // Check whether this is DESFire EV1, EV2, EV3, Light, DUOX or NTAG DNA and adjust the cryptographic context
    if (c->getCardType() == CHIP_DESFIRE && d_card_type == CHIP_UNKNOWN)
    {
        const auto type = PCSCCardProbe::desfire_card_type(probe->get_desfire_version());
        const auto exact = type.empty() ? nullptr : createChip(type);
        if (exact)
            c = exact;
    }
    // Keep this value local because 'c' may have been replaced above
    const auto cardType = c->getCardType();
    if (cardType == CHIP_DESFIRE || cardType == CHIP_DESFIRE_EV1 ||
        cardType == CHIP_DESFIRE_EV2 || cardType == CHIP_DESFIRE_EV3 ||
        cardType == CHIP_DUOX || std::dynamic_pointer_cast<DESFireFixedAppChip>(c))
    {
        const auto desfireChip = std::dynamic_pointer_cast<DESFireChip>(c);
        if (desfireChip)
        {
            ByteVector uid;
            if (probe->has_desfire_random_uid(&uid))
            {
                c->setChipIdentifier(getCardSerialNumber()); // Has random, cannot rely on get_version
                desfireChip->setHasRealUID(false);
            }
            else
                c->setChipIdentifier(uid);

            desfireChip->getCrypto()->setIdentifier(c->getChipIdentifier());
            desfireChip->getCrypto()->setCryptoContext(c->getChipIdentifier());
        }
        else
        {
            LOG(LogLevel::ERRORS) << "Failed to cast DESFire-family chip (" << cardType << ") to DESFireChip.";
        }
    }

    // The ATR of most contactless cards doesn't tell that they have a Calypso application.
    if (c->getCardType().find("GENERIC_T_CL") == 0 && d_card_type == CHIP_UNKNOWN &&
        probe->is_calypso())
    {
        c = createChip(CHIP_CALYPSO);
    }
    if (c->getCardType().find("GENERIC_T_CL") == 0 && d_card_type == CHIP_UNKNOWN &&
        probe->is_aliro())
    {
        c = createChip(CHIP_ALIRO);
    }
    const auto calypso = std::dynamic_pointer_cast<CalypsoChip>(c);
    if (calypso)
        calypso->setATR(atr_);
    const auto calypsoSAM = std::dynamic_pointer_cast<CalypsoSAMChip>(c);
    if (calypsoSAM && CalypsoSAMChip::isCalypsoSAMATR(atr_))
        calypsoSAM->setATR(atr_);

    // Mifare Ultralight adjustement.
    if (c->getCardType() == "MifareUltralight" && d_card_type == CHIP_UNKNOWN)
    {
        if (probe->is_mifare_ultralight_c())
            c = createChip("MifareUltralightC");
        else
        {
            MifareUltralightVersion version;
            if (probe->get_mifare_ultralight_version(version))
            {
                const auto type = MifareUltralightEV1Chip::cardTypeFromVersion(version);
                if (!type.empty())
                {
                    c = createChip(type);
                    std::dynamic_pointer_cast<MifareUltralightEV1Chip>(c)->setVersion(version);
                }
                else if (MifareUltralightAESChip::hasVersion(version))
                    c = createChip(CHIP_MIFAREULTRALIGHTAES);
            }
        }
    }

    if (c->getChipIdentifier().size() == 0)
    {
        try
        {
            const auto currentCardType = c->getCardType();
            if (currentCardType == CHIP_PROX)
            {
                if (atr_.size() > 2)
                {
                    c->setChipIdentifier(atr_);
                }
            }
            else if (d_card_type == CHIP_UNKNOWN && currentCardType == "SAM_AV2")
            {
                auto samCommands = std::dynamic_pointer_cast<SAMCommands<KeyEntryAV2Information, SETAV2>>(c->getCommands());
                if (samCommands && samCommands->getSAMTypeFromSAM() == "SAM_AV1")
                {
                    LOG(LogLevel::INFOS) << "SAM on the reader is AV2 but mode AV1; switching to AV1.";
                    c = createChip("SAM_AV1");
                }
            }
            else if (!getPCSCConfiguration()->getSkipCSN())
            {
                c->setChipIdentifier(getCardSerialNumber());
            }
            else
            {
                LOG(LogLevel::INFOS) << "Reading CSN skipped.";
            }
        }
        catch (const LibLogicalAccessException &e)
        {
            LOG(LogLevel::ERRORS) << "Exception while getting card serial number {" << e.what() << "}";
            c->setChipIdentifier(ByteVector());
        }
    }

    // On contact readers, only the ATR gives an identifier.
    if (calypso && calypso->getChipIdentifier().empty() &&
        CalypsoApplication::isCalypsoATR(atr_))
    {
        const auto serial = CalypsoApplication::fromATR(atr_).serialNumber;
        calypso->setChipIdentifier(ByteVector(serial.end() - 4, serial.end()));
    }

    // The ATR doesn't tell the ST25 from the other ISO 15693 cards, their identifier does.
    if (c->getCardType() == CHIP_ISO15693 && d_card_type == CHIP_UNKNOWN &&
        ST25Chip::isST25(c->getChipIdentifier()))
    {
        const auto st25 = std::dynamic_pointer_cast<ST25Chip>(createChip(CHIP_ST25));
        if (st25)
        {
            st25->setChipIdentifier(c->getChipIdentifier());
            c = st25;
        }
    }

    // The ATR doesn't tell the FeliCa Lite and Lite-S from the other FeliCa cards.
    if (c->getCardType() == CHIP_FELICA && d_card_type == CHIP_UNKNOWN)
    {
        const auto commands = std::dynamic_pointer_cast<FeliCaCommands>(c->getCommands());
        const auto type =
            commands ? FeliCaLiteCommands::readCardType(*commands, c->getChipIdentifier())
                     : std::string();
        const auto lite = type.empty() ? nullptr : createChip(type);
        if (lite)
        {
            lite->setChipIdentifier(c->getChipIdentifier());
            c = lite;
        }
    }
    return c;
}
}

#undef LLA_FORWARD_TO_PROXY
