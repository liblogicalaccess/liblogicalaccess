/**
 * \file basic_nedap.cpp
 * \brief PC/SC Nedap Mobile Access card reader application.
 *
 * Always uses :
 *  - Reader provider : PCSC
 *  - Reader index :    1
 *  - Card type :       NedapMobileAccess
 *
 * Keys, Apple TCI and Google DF name are loaded from the file named by the NEDAP_CONFIG_FILE environment variable.
 *
 * At startup, choose a Google or Apple Express preset or build a custom configuration (press Enter to keep each
 * default). After each test, press Enter to test again with the same configuration, 'c' to change it or 'q' to quit.
 */

#include <logicalaccess/dynlibrary/librarymanager.hpp>
#include <logicalaccess/readerproviders/readerconfiguration.hpp>
#include <logicalaccess/cards/locationnode.hpp>
#include <logicalaccess/bufferhelper.hpp>

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedapconfiguration.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedapmobileaccesscommands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/nedapmobileaccessiso7816commands.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedapconstants.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/nedaptypes.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirelocation.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace
{

// ----------------------------------------
// Reader configuration
// ----------------------------------------

const std::string READER_PROVIDER      = "PCSC";
const std::size_t READER_INDEX         = 1;
const std::string EXPECTED_READER_NAME = "HID Global OMNIKEY 5422CL Smartcard Reader 0";

const std::string FORCED_CARD_TYPE = "NedapMobileAccess";

const unsigned int INSERTION_TIMEOUT_MS = 15000;
const unsigned int REMOVAL_TIMEOUT_MS   = 15000;

constexpr std::uint64_t DEFAULT_REFERENCE_TIMESTAMP = 1782864000; // Fixed reference date : 2026-07-01 00:00:00 UTC

constexpr bool SHOW_ALL = false; // Print complete logs (with test keys)

// ----------------------------------------
// Logging
// ----------------------------------------

std::string getTimestamp()
{
    const std::time_t now = std::time(nullptr);

    std::tm timeInfo;

#ifdef _WIN32
    localtime_s(&timeInfo, &now);
#else
    localtime_r(&now, &timeInfo);
#endif

    std::ostringstream stream;

    stream << std::put_time(&timeInfo, "%Y-%m-%d %H:%M:%S");

    return stream.str();
}

void logInfo(const std::string &message)
{
    std::cout << "[INFO] " << message << std::endl;
}

void logWarning(const std::string &message)
{
    std::cout << "[WARN] " << message << std::endl;
}

void logError(const std::string &message)
{
    std::cerr << "[ERROR] " << message << std::endl;
}

template <typename Container>
std::string toHex(const Container &data)
{
    std::ostringstream stream;
    stream << std::hex << std::uppercase << std::setfill('0');

    for (const auto byte : data)
        stream << std::setw(2) << static_cast<unsigned int>(byte);

    return stream.str();
}

template <typename Container>
std::string displaySensitiveValue(const Container &value)
{
    return SHOW_ALL ? toHex(value) : "<hidden>";
}

// ----------------------------------------
// Test configuration file
// ----------------------------------------

struct TestConfiguration
{
    logicalaccess::NedapAes128Key authenticationKey{};
    logicalaccess::NedapAes128Key diversificationKey{};
    logicalaccess::NedapAes128Key diversificationInputDataKey{};

    logicalaccess::NedapAppleTCI appleTCI{};
    ByteVector googleDFName;
};

std::string trim(const std::string &value)
{
    const auto first = std::find_if_not(value.begin(), value.end(), [](unsigned char c) { return std::isspace(c); });
    const auto last = std::find_if_not(value.rbegin(), value.rend(), [](unsigned char c) { return std::isspace(c); }).base();

    if (first >= last)
        return {};

    return std::string(first, last);
}

ByteVector parseHexBytes(const std::string &value)
{
    if (value.compare(0, 4, "hex:") != 0)
        throw std::runtime_error("Expected 'hex:' encoding, received : '" + value + "'");

    const std::string hex = value.substr(4);

    if (hex.empty() || hex.size() % 2 != 0)
        throw std::runtime_error("Invalid hexadecimal value length.");

    if (!std::all_of(hex.begin(), hex.end(), [](unsigned char c) { return std::isxdigit(c); }))
        throw std::runtime_error("Invalid hexadecimal character.");

    ByteVector result;
    result.reserve(hex.size() / 2);

    for (std::size_t i = 0; i < hex.size(); i += 2)
        result.push_back(static_cast<std::uint8_t>(std::stoul(hex.substr(i, 2), nullptr, 16)));

    return result;
}

/**
 * \brief Parses a fixed-size hexadecimal value (AES key, Apple TCI).
 */
template <typename Array>
Array parseFixedHex(const std::string &value, const std::string &name)
{
    const auto bytes = parseHexBytes(value);

    Array result{};

    if (bytes.size() != result.size())
        throw std::runtime_error(name + " must contain exactly " + std::to_string(result.size()) + " bytes (" +
                                 std::to_string(result.size() * 2) + " hexadecimal characters).");

    std::copy(bytes.begin(), bytes.end(), result.begin());

    return result;
}

TestConfiguration loadTestConfiguration(const std::string &filename)
{
    std::ifstream file(filename);

    if (!file.is_open())
        throw std::runtime_error("Cannot open NEDAP configuration file.");

    std::unordered_map<std::string, std::string> values;

    std::string line;

    while (std::getline(file, line))
    {
        line = trim(line);

        if (line.empty() || line[0] == '#')
            continue;

        const auto separator = line.find(" : ");

        if (separator == std::string::npos)
            throw std::runtime_error("Invalid configuration line : " + line);

        const std::string name  = trim(line.substr(0, separator));
        const std::string value = trim(line.substr(separator + 3));

        if (name.empty() || value.empty())
            throw std::runtime_error("Empty configuration entry.");

        if (!values.emplace(name, value).second)
            throw std::runtime_error("Duplicate configuration entry : " + name);
    }

    auto getRequired = [&](const std::string &name) -> const std::string &
    {
        const auto it = values.find(name);

        if (it == values.end())
            throw std::runtime_error("Missing configuration entry : " + name);

        return it->second;
    };

    using Key = logicalaccess::NedapAes128Key;

    TestConfiguration configuration;

    configuration.authenticationKey  = parseFixedHex<Key>(getRequired("Authentication Key"), "AES-128 key");
    configuration.diversificationKey = parseFixedHex<Key>(getRequired("Diversification Key"), "AES-128 key");
    configuration.diversificationInputDataKey =
        parseFixedHex<Key>(getRequired("Diversification Input Data Key"), "AES-128 key");
    configuration.appleTCI = parseFixedHex<logicalaccess::NedapAppleTCI>(
        getRequired("Terminal Capabilities Identifier (Apple)"), "Apple TCI");
    configuration.googleDFName = parseHexBytes(getRequired("Dedicated File Name (Google)"));

    return configuration;
}

// ----------------------------------------
// Display names
// ----------------------------------------

std::string toString(logicalaccess::NedapWalletType wallet)
{
    return wallet == logicalaccess::NedapWalletType::Apple ? "Apple Wallet" : "Google Wallet";
}

std::string toString(logicalaccess::NedapCredentialApplication application)
{
    switch (application)
    {
    case logicalaccess::NedapCredentialApplication::CredentialExpress: return "CredentialExpress (F056C1)";
    case logicalaccess::NedapCredentialApplication::Credential: return "Credential (F056C2)";
    case logicalaccess::NedapCredentialApplication::ThirdPartyExpress: return "ThirdPartyExpress (F056C3)";
    case logicalaccess::NedapCredentialApplication::ThirdParty: return "ThirdParty (F056C4)";
    default: return "Unknown";
    }
}

std::string toString(logicalaccess::NedapCredentialFormat format)
{
    switch (format)
    {
    case logicalaccess::NedapCredentialFormat::BCD: return "BCD (file 2)";
    case logicalaccess::NedapCredentialFormat::HEX: return "HEX (file 1)";
    case logicalaccess::NedapCredentialFormat::ASCII: return "ASCII (file 0)";
    default: return "Unknown";
    }
}

std::string toString(logicalaccess::EncryptionMode mode)
{
    switch (mode)
    {
    case logicalaccess::CM_ENCRYPT: return "Full enciphered";
    case logicalaccess::CM_MAC: return "MAC";
    case logicalaccess::CM_PLAIN: return "Plain";
    default: return "Unknown";
    }
}

std::string toString(logicalaccess::NedapFCIProtectionMode mode)
{
    switch (mode)
    {
    case logicalaccess::NedapFCIProtectionMode::Plain: return "Plain";
    case logicalaccess::NedapFCIProtectionMode::Encrypted: return "Encrypted";
    default: return "Auto-detect";
    }
}

std::string toString(logicalaccess::NedapUserAuthenticationStatus status)
{
    switch (status)
    {
    case logicalaccess::NedapUserAuthenticationStatus::NotRequested: return "Not requested";
    case logicalaccess::NedapUserAuthenticationStatus::Accepted: return "Accepted";
    case logicalaccess::NedapUserAuthenticationStatus::Pending: return "Pending";
    case logicalaccess::NedapUserAuthenticationStatus::Rejected: return "Rejected";
    case logicalaccess::NedapUserAuthenticationStatus::Unknown:
    default: return "Unknown";
    }
}

// ----------------------------------------
// Console input
// ----------------------------------------

std::string readLine()
{
    std::string line;

    if (!std::getline(std::cin, line))
        throw std::runtime_error("Console input closed.");

    return trim(line);
}

template <typename T>
struct Choice
{
    std::string label;
    T value;
};

/**
 * \brief Asks the user to pick one choice. Enter selects the first one, which is the default.
 */
template <typename T>
T choose(const std::string &title, const std::vector<Choice<T>> &choices)
{
    std::cout << title << " (press Enter for the default) :" << std::endl;

    for (std::size_t i = 0; i < choices.size(); ++i)
        std::cout << "  [" << i + 1 << "] " << choices[i].label << (i == 0 ? " (default)" : "") << std::endl;

    for (;;)
    {
        std::cout << "> ";
        const std::string input = readLine();

        if (input.empty())
            return choices.front().value;

        if (input.size() == 1 && input[0] >= '1' && static_cast<std::size_t>(input[0] - '0') <= choices.size())
            return choices[static_cast<std::size_t>(input[0] - '1')].value;

        std::cout << "Invalid choice, please enter 1 to " << choices.size() << " or press Enter." << std::endl;
    }
}

// ----------------------------------------
// NEDAP configurations
// ----------------------------------------

/**
 * \brief Creates a configuration with the keys and identifiers from the test configuration file.
 *
 * The "Diversification Input Data Key" is the Google FCI protection key and the Apple Random key of F056C0,
 * which holds the diversification random data.
 */
logicalaccess::NedapConfiguration makeBaseConfiguration(const TestConfiguration &testConfig,
                                                        logicalaccess::NedapWalletType wallet)
{
    logicalaccess::NedapConfiguration configuration;

    configuration.walletType         = wallet;
    configuration.authenticationMode = logicalaccess::NedapAuthenticationMode::Diversified;
    configuration.usage              = logicalaccess::NedapCredentialUsage::Express;
    configuration.application        = logicalaccess::NedapCredentialApplication::CredentialExpress;
    configuration.outputFormat       = logicalaccess::NedapCredentialFormat::BCD;

    // Google specific configuration
    configuration.google.authenticationKeyReference  = testConfig.authenticationKey;
    configuration.google.diversificationKeyReference = testConfig.diversificationKey;
    configuration.google.fciProtectionKeyReference   = testConfig.diversificationInputDataKey;
    configuration.google.dfName                      = testConfig.googleDFName;
    configuration.google.communicationMode           = logicalaccess::EncryptionMode::CM_ENCRYPT;
    configuration.google.fciProtectionMode           = logicalaccess::NedapFCIProtectionMode::Unknown;

    configuration.google.timestampPolicy    = logicalaccess::NedapTimestampPolicy::ReferenceDate;
    configuration.google.referenceTimestamp = DEFAULT_REFERENCE_TIMESTAMP;

    // Apple specific configuration
    configuration.apple.authenticationKeyReference     = testConfig.authenticationKey;
    configuration.apple.diversificationKeyReference    = testConfig.diversificationKey;
    configuration.apple.randomKeyReference             = testConfig.diversificationInputDataKey;
    configuration.apple.terminalCapabilitiesIdentifier = testConfig.appleTCI;
    configuration.apple.communicationMode              = logicalaccess::EncryptionMode::CM_ENCRYPT;

    return configuration;
}

logicalaccess::NedapConfiguration makeCustomConfiguration(const TestConfiguration &testConfig)
{
    using namespace logicalaccess;

    const auto wallet = choose<NedapWalletType>("Wallet",
        {{"Google Wallet", NedapWalletType::Google}, {"Apple Wallet", NedapWalletType::Apple}});

    NedapConfiguration configuration = makeBaseConfiguration(testConfig, wallet);

    configuration.usage = choose<NedapCredentialUsage>("Credential usage",
        {{"Express", NedapCredentialUsage::Express}, {"User authentication", NedapCredentialUsage::UserAuthentication}});

    // Each usage has one diversified and one static-key application.
    const bool express = configuration.usage == NedapCredentialUsage::Express;

    configuration.application = choose<NedapCredentialApplication>("Credential application",
        {{toString(express ? NedapCredentialApplication::CredentialExpress : NedapCredentialApplication::Credential) +
              " - diversified key",
          express ? NedapCredentialApplication::CredentialExpress : NedapCredentialApplication::Credential},
         {toString(express ? NedapCredentialApplication::ThirdPartyExpress : NedapCredentialApplication::ThirdParty) +
              " - static key",
          express ? NedapCredentialApplication::ThirdPartyExpress : NedapCredentialApplication::ThirdParty}});

    configuration.authenticationMode = configuration.application == NedapCredentialApplication::CredentialExpress ||
                                               configuration.application == NedapCredentialApplication::Credential
        ? NedapAuthenticationMode::Diversified : NedapAuthenticationMode::StaticKey;

    configuration.outputFormat = choose<NedapCredentialFormat>("Output format",
        {{toString(NedapCredentialFormat::BCD), NedapCredentialFormat::BCD},
        {toString(NedapCredentialFormat::HEX), NedapCredentialFormat::HEX},
        {toString(NedapCredentialFormat::ASCII), NedapCredentialFormat::ASCII}});

    const auto communicationMode = choose<EncryptionMode>("Communication mode", {{toString(CM_ENCRYPT), CM_ENCRYPT},
        {toString(CM_MAC), CM_MAC}, {toString(CM_PLAIN), CM_PLAIN}});

    if (wallet == NedapWalletType::Apple)
    {
        configuration.apple.communicationMode = communicationMode;
        return configuration;
    }

    configuration.google.communicationMode = communicationMode;

    configuration.google.fciProtectionMode = choose<NedapFCIProtectionMode>("FCI protection",
        {{toString(NedapFCIProtectionMode::Unknown), NedapFCIProtectionMode::Unknown},
        {toString(NedapFCIProtectionMode::Plain), NedapFCIProtectionMode::Plain},
        {toString(NedapFCIProtectionMode::Encrypted), NedapFCIProtectionMode::Encrypted}});

    configuration.google.timestampPolicy = choose<NedapTimestampPolicy>("Timestamp policy",
        {{"Reference date (2026-07-01)", NedapTimestampPolicy::ReferenceDate},
        {"Real-time clock", NedapTimestampPolicy::RealTimeClock}});

    configuration.google.allowZeroExpirationTimestamp =
        choose<bool>("Allow zero expiration timestamp (SE-based virtual cards)", {{"No", false}, {"Yes", true}});

    return configuration;
}

logicalaccess::NedapConfiguration selectConfiguration(const TestConfiguration &testConfig)
{
    enum class Preset
    {
        GoogleExpress,
        AppleExpress,
        Custom
    };

    std::cout << std::endl;

    switch (choose<Preset>("Test configuration", {{"Google Wallet - Express", Preset::GoogleExpress},
                                                  {"Apple Wallet - Express", Preset::AppleExpress},
                                                  {"Custom configuration", Preset::Custom}}))
    {
    case Preset::GoogleExpress: return makeBaseConfiguration(testConfig, logicalaccess::NedapWalletType::Google);
    case Preset::AppleExpress: return makeBaseConfiguration(testConfig, logicalaccess::NedapWalletType::Apple);
    case Preset::Custom:
    default: return makeCustomConfiguration(testConfig);
    }
}

void logConfiguration(const logicalaccess::NedapConfiguration &configuration)
{
    const bool apple = configuration.walletType == logicalaccess::NedapWalletType::Apple;

    logInfo("Configuration : " + toString(configuration.walletType));
    logInfo("  Usage : " + std::string(configuration.usage == logicalaccess::NedapCredentialUsage::Express
        ? "Express" : "User authentication"));
    logInfo("  Application : " + toString(configuration.application));
    logInfo("  Authentication : " +
        std::string(configuration.authenticationMode == logicalaccess::NedapAuthenticationMode::Diversified
            ? "Diversified key" : "Static key"));
    logInfo("  Output format : " + toString(configuration.outputFormat));
    logInfo("  Communication mode : " +
        toString(apple ? configuration.apple.communicationMode : configuration.google.communicationMode));

    if (apple)
        return;

    logInfo("  FCI protection : " + toString(configuration.google.fciProtectionMode));
    logInfo("  Timestamp policy : " +
        std::string(configuration.google.timestampPolicy == logicalaccess::NedapTimestampPolicy::ReferenceDate
            ? "Reference date (" + std::to_string(configuration.google.referenceTimestamp) + ")"
            : "Real-time clock"));
    logInfo("  Allow zero expiration timestamp : " +
        std::string(configuration.google.allowZeroExpirationTimestamp ? "Yes" : "No"));
}

// ----------------------------------------
// Reader initialization
// ----------------------------------------

std::shared_ptr<logicalaccess::ReaderConfiguration> initializeReader()
{
    logInfo("Initializing liblogicalaccess...");

    auto libraryManager = logicalaccess::LibraryManager::getInstance();

    if (!libraryManager)
        throw std::runtime_error("Cannot initialize LibraryManager.");

    // Create reader configuration
    auto readerConfig = std::make_shared<logicalaccess::ReaderConfiguration>();

    // Always use PC/SC
    logInfo("Using reader provider: " + READER_PROVIDER);

    auto readerProvider = libraryManager->getReaderProvider(READER_PROVIDER);

    if (!readerProvider)
        throw std::runtime_error("PCSC reader provider is unavailable.");

    readerConfig->setReaderProvider(readerProvider);

    // Retrieve available PC/SC readers.
    const logicalaccess::ReaderList readers = readerProvider->getReaderList();

    logInfo("Detected " + std::to_string(readers.size()) + " PC/SC reader(s).");

    // Validate reader index.
    if (readers.size() <= READER_INDEX)
    {
        throw std::runtime_error("Reader index " + std::to_string(READER_INDEX) + " is unavailable. Detected " +
                                 std::to_string(readers.size()) + " reader(s).");
    }

    // Select reader index 1
    const auto selectedReader = readers.at(READER_INDEX);

    if (!selectedReader)
        throw std::runtime_error("Selected reader is null.");

    const std::string readerName = selectedReader->getName();

    logInfo("Selected reader [" + std::to_string(READER_INDEX) + "] : " + readerName);

    // Protect against PC/SC reader enumeration changes
    if (readerName != EXPECTED_READER_NAME)
    {
        throw std::runtime_error("Unexpected reader at index " + std::to_string(READER_INDEX) + ". Expected : '" +
            EXPECTED_READER_NAME + "', got : '" + readerName + "'.");
    }

    readerConfig->setReaderUnit(selectedReader);

    // Force card type.
    readerConfig->getReaderUnit()->setCardType(FORCED_CARD_TYPE);

    logInfo("Forced card type: " + FORCED_CARD_TYPE);

    // Connect to reader.
    if (!readerConfig->getReaderUnit()->connectToReader())
        throw std::runtime_error("Cannot establish connection to the PC/SC reader.");

    logInfo("Reader successfully initialized.");

    return readerConfig;
}

// ----------------------------------------
// Card processing
// ----------------------------------------

void logCredential(const logicalaccess::NedapCredential &credential)
{
    const std::string wallet = toString(credential.walletType);

    logInfo("Credential UID : " + toHex(credential.uid));
    logInfo("Application ID : " + toHex(credential.applicationId));
    logInfo("Card number : " + toHex(credential.cardNumber));
    logInfo("User authentication status : " + toString(credential.authenticationStatus));

    switch (credential.authenticationStatus)
    {
    case logicalaccess::NedapUserAuthenticationStatus::NotRequested: break;

    case logicalaccess::NedapUserAuthenticationStatus::Accepted:
        logInfo(wallet + " user authentication ACCEPTED.");
        break;

    case logicalaccess::NedapUserAuthenticationStatus::Pending:
        logWarning(wallet + " user authentication PENDING.");
        break;

    default: logWarning(wallet + " authentication status UNKNOWN."); break;
    }
}

/**
 * \brief Reads the credential of the connected device.
 *
 * \return true if the credential was read.
 */
bool processCard(logicalaccess::ReaderUnit &readerUnit, const logicalaccess::NedapConfiguration &configuration)
{
    if (!readerUnit.connect())
    {
        logError("Cannot connect to the inserted card.");
        return false;
    }

    logInfo("Card inserted on reader : " + readerUnit.getConnectedName());

    bool success = false;

    try
    {
        const auto chip = readerUnit.getSingleChip();

        if (!chip)
            throw std::runtime_error("No chip detected.");

        logInfo("Detected card type : " + chip->getCardType());

        // Read card serial number
        logInfo("Card Serial Number : " + logicalaccess::BufferHelper::getHex(readerUnit.getNumber(chip)));

        // Retrieve NEDAP command implementation
        auto commands = std::dynamic_pointer_cast<logicalaccess::NedapMobileAccessISO7816Commands>(chip->getCommands());

        if (!commands)
            throw std::runtime_error("NedapMobileAccessISO7816Commands unavailable.");

        logInfo("NEDAP ISO7816 commands initialized.");
        logInfo("Starting NEDAP credential authentication (" + toString(configuration.walletType) + ")...");

        // Authenticate and read credential
        const logicalaccess::NedapCredential credential = commands->readCredential(configuration);

        logInfo("NEDAP credential processing completed.");

        logCredential(credential);

        success = true;
    }
    catch (const std::exception &ex)
    {
        logError(std::string("NEDAP authentication failed : ") + ex.what());
    }
    catch (...)
    {
        logError("Unknown NEDAP authentication error.");
    }

    readerUnit.disconnect();

    logInfo("Card disconnected.");

    return success;
}

/**
 * \brief Waits for a device, reads it and waits for its removal.
 */
void runTest(logicalaccess::ReaderUnit &readerUnit, const logicalaccess::NedapConfiguration &configuration)
{
    // The timestamp provides a consistent reference point when comparing different test executions.
    logInfo("Time start : " + getTimestamp());
    logInfo("Waiting for card insertion...");

    while (!readerUnit.waitInsertion(INSERTION_TIMEOUT_MS))
        logInfo("No card detected.");

    logInfo("Card insertion detected.");

    const bool success = processCard(readerUnit, configuration);

    logInfo("Waiting for card removal...");

    if (readerUnit.waitRemoval(REMOVAL_TIMEOUT_MS))
        logInfo("Card removed.");
    else
        logWarning("Card removal timeout. Continuing monitoring.");

    logInfo(std::string("Test ") + (success ? "SUCCEEDED" : "FAILED") + ".");
    logInfo("Time end : " + getTimestamp());
}

// ----------------------------------------
// Main application loop
// ----------------------------------------

void run(logicalaccess::ReaderUnit &readerUnit, const TestConfiguration &testConfig)
{
    logicalaccess::NedapConfiguration configuration = selectConfiguration(testConfig);

    for (;;)
    {
        std::cout << std::endl;
        logConfiguration(configuration);

        try
        {
            runTest(readerUnit, configuration);
        }
        catch (const std::exception &ex)
        {
            logError(std::string("Card processing error: ") + ex.what());

            // Let the reader settle after an error
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }

        std::cout << std::endl << "[Enter] Test again   [c] Change configuration   [q] Quit" << std::endl << "> ";

        const std::string action = readLine();

        if (action == "q" || action == "Q")
            return;

        if (action == "c" || action == "C")
            configuration = selectConfiguration(testConfig);
    }
}

} // namespace

// ----------------------------------------
// Entry point
// ----------------------------------------

int main()
{
    try
    {
        const char *configPath = std::getenv("NEDAP_CONFIG_FILE");

        if (configPath == nullptr || *configPath == '\0')
            throw std::runtime_error("NEDAP_CONFIG_FILE environment variable is missing.");

        const TestConfiguration testConfig = loadTestConfiguration(configPath);

        logInfo("Authentication Key : " + displaySensitiveValue(testConfig.authenticationKey));
        logInfo("Diversification Key : " + displaySensitiveValue(testConfig.diversificationKey));
        logInfo("Diversification Input Data Key : " + displaySensitiveValue(testConfig.diversificationInputDataKey));
        logInfo("Apple TCI : " + displaySensitiveValue(testConfig.appleTCI));
        logInfo("Google DF Name : " + displaySensitiveValue(testConfig.googleDFName));

        logInfo("NEDAP configuration loaded successfully.");

        const auto readerConfig = initializeReader();

        run(*readerConfig->getReaderUnit(), testConfig);

        logInfo("Application stopped successfully.");

        return EXIT_SUCCESS;
    }
    catch (const std::exception &ex)
    {
        logError(std::string("Fatal application error: ") + ex.what());

        return EXIT_FAILURE;
    }
    catch (...)
    {
        logError("Unknown fatal application error.");

        return EXIT_FAILURE;
    }
}
