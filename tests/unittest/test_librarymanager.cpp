/**
 * Characterization tests for LibraryManager (refactor milestone M0).
 *
 * They record the observable behavior of the plugin manager before refactoring, using the real plugins
 * built next to the test executable (default Settings::PluginFolders = folder of the LLA dll).
 * Every later refactor milestone must keep this suite green.
 */

#include <gtest/gtest.h>

#include <logicalaccess/cards/chip.hpp>
#include <logicalaccess/cards/commands.hpp>
#include <logicalaccess/cards/keydiversification.hpp>
#include <logicalaccess/dynlibrary/librarymanager.hpp>
#include <logicalaccess/readerproviders/datatransport.hpp>
#include <logicalaccess/readerproviders/readerprovider.hpp>
#include <logicalaccess/readerproviders/serialportdatatransport.hpp>
#include <logicalaccess/readerproviders/tcpdatatransport.hpp>
#include <logicalaccess/readerproviders/udpdatatransport.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/llacommon/settings.hpp>
#include <logicalaccess/services/cardservice.hpp>

#include <boost/filesystem.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <set>
#include <string>
#include <thread>
#include <vector>

using namespace logicalaccess;

namespace
{
LibraryManager *manager()
{
    return LibraryManager::getInstance();
}

bool contains(const std::vector<std::string> &values, const std::string &value)
{
    return std::find(values.begin(), values.end(), value) != values.end();
}

bool hasDuplicates(std::vector<std::string> values)
{
    std::sort(values.begin(), values.end());
    return std::adjacent_find(values.begin(), values.end()) != values.end();
}

const char *const kUnknown = "LLA_NoSuchPluginObject";

/**
 * Non-null address used to check that a lookup really overwrote its result with nullptr.
 */
int lookupSentinel = 0;

/**
 * Private working folder in the build tree (set by CMake). Never the system temp folder: it is writable by
 * every user, and these tests load plugin libraries from the folders they create.
 */
boost::filesystem::path workDir()
{
    return boost::filesystem::path(LLA_LIBRARYMANAGER_WORK_DIR);
}

/**
 * Set LLA_TEST_PLUGIN_LOG=1 to print plugin loading logs on stderr while diagnosing a failure.
 */
class PluginLogEnvironment : public ::testing::Environment
{
  public:
    void SetUp() override
    {
        const char *value = std::getenv("LLA_TEST_PLUGIN_LOG");
        if (value == nullptr || std::string(value) != "1")
            return;

        Settings *settings     = Settings::getInstance();
        settings->IsLogEnabled = true;
        settings->LogToStderr  = true;
        settings->SeePluginLog = true;

        // Logs are only written when the log file is open; stderr is a copy of the file output.
        Logs::logToStderr = true;
        if (!Logs::logfile.is_open())
        {
            const boost::filesystem::path logPath = workDir() / "test_librarymanager.log";
            Logs::logfile.open(logPath.string(), std::ios::out | std::ios::app);
            std::cerr << "Plugin logs: " << logPath.string() << std::endl;
        }
    }
};

const ::testing::Environment *const pluginLogEnvironment =
    ::testing::AddGlobalTestEnvironment(new PluginLogEnvironment());
}

// ----------------------------------------
// Singleton
// ----------------------------------------

TEST(LibraryManager, SingletonIsStable)
{
    ASSERT_NE(nullptr, manager());
    EXPECT_EQ(manager(), LibraryManager::getInstance());
}

// ----------------------------------------
// Enumeration
// ----------------------------------------

TEST(LibraryManager, AvailableCardsContainKnownChipsWithoutDuplicates)
{
    const std::vector<std::string> cards = manager()->getAvailableCards();

    ASSERT_FALSE(cards.empty());
    EXPECT_FALSE(hasDuplicates(cards));
    EXPECT_TRUE(contains(cards, "DESFireEV1"));
    EXPECT_TRUE(contains(cards, "DESFireEV2"));
    EXPECT_TRUE(contains(cards, "Mifare1K"));
    EXPECT_TRUE(contains(cards, "Prox"));

    for (const auto &card : cards)
        EXPECT_FALSE(card.empty());
}

TEST(LibraryManager, AvailableReadersContainPCSCWithoutDuplicates)
{
    const std::vector<std::string> readers = manager()->getAvailableReaders();

    ASSERT_FALSE(readers.empty());
    EXPECT_FALSE(hasDuplicates(readers));
    EXPECT_TRUE(contains(readers, "PCSC"));
}

TEST(LibraryManager, EnumerationIsStableAcrossCalls)
{
    EXPECT_EQ(manager()->getAvailableCards(), manager()->getAvailableCards());
    EXPECT_EQ(manager()->getAvailableReaders(), manager()->getAvailableReaders());
}

TEST(LibraryManager, RescanKeepsSameEnumeration)
{
    const std::vector<std::string> cards   = manager()->getAvailableCards();
    const std::vector<std::string> readers = manager()->getAvailableReaders();

    manager()->scanPlugins();

    EXPECT_EQ(cards, manager()->getAvailableCards());
    EXPECT_EQ(readers, manager()->getAvailableReaders());
}

// ----------------------------------------
// Chips
// ----------------------------------------

TEST(LibraryManager, EveryAvailableCardCanBeCreated)
{
    for (const auto &card : manager()->getAvailableCards())
    {
        std::shared_ptr<Chip> chip;
        EXPECT_NO_THROW(chip = manager()->getCard(card)) << card;
        EXPECT_TRUE(chip != nullptr) << card;
    }
}

TEST(LibraryManager, KnownCardHasExpectedType)
{
    std::shared_ptr<Chip> chip = manager()->getCard("DESFireEV2");

    ASSERT_TRUE(chip != nullptr);
    EXPECT_EQ("DESFireEV2", chip->getCardType());
}

TEST(LibraryManager, EachCallCreatesANewChip)
{
    std::shared_ptr<Chip> first  = manager()->getCard("DESFireEV2");
    std::shared_ptr<Chip> second = manager()->getCard("DESFireEV2");

    ASSERT_TRUE(first != nullptr);
    ASSERT_TRUE(second != nullptr);
    EXPECT_NE(first.get(), second.get());
}

TEST(LibraryManager, UnknownCardReturnsNull)
{
    std::shared_ptr<Chip> chip;
    EXPECT_NO_THROW(chip = manager()->getCard(kUnknown));
    EXPECT_TRUE(chip == nullptr);
}

TEST(LibraryManager, PluginObjectOutlivesManagerCalls)
{
    std::shared_ptr<Chip> chip = manager()->getCard("Mifare1K");
    ASSERT_TRUE(chip != nullptr);

    manager()->scanPlugins();

    // The object and its vtable must still be usable after a rescan.
    EXPECT_EQ("Mifare1K", chip->getCardType());
    chip.reset();
}

// ----------------------------------------
// Reader providers / reader units
// ----------------------------------------

TEST(LibraryManager, PCSCReaderProviderCanBeCreated)
{
    std::shared_ptr<ReaderProvider> provider = manager()->getReaderProvider("PCSC");

    ASSERT_TRUE(provider != nullptr);
    EXPECT_EQ("PCSC", provider->getRPType());
}

TEST(LibraryManager, SerialReaderProvidersCanBeCreated)
{
    // Their plugins had factories for their own class, not for ReaderProvider.
    for (const std::string type : {"OSDP", "STidSTR"})
    {
        const auto provider = manager()->getReaderProvider(type);
        ASSERT_TRUE(provider != nullptr) << type;
        EXPECT_EQ(type, provider->getRPType());
        EXPECT_TRUE(provider->createReaderUnit() != nullptr) << type;
    }
}

TEST(LibraryManager, UnknownReaderProviderReturnsNull)
{
    std::shared_ptr<ReaderProvider> provider;
    EXPECT_NO_THROW(provider = manager()->getReaderProvider(kUnknown));
    EXPECT_TRUE(provider == nullptr);
}

TEST(LibraryManager, UnknownReaderUnitReturnsNull)
{
    std::shared_ptr<ReaderUnit> reader;
    EXPECT_NO_THROW(reader = manager()->getReader(kUnknown));
    EXPECT_TRUE(reader == nullptr);
}

// ----------------------------------------
// Commands / key diversification
// ----------------------------------------

TEST(LibraryManager, KnownCommandsCanBeCreated)
{
    std::shared_ptr<Commands> commands = manager()->getCommands("NedapMobileAccessISO7816");
    EXPECT_TRUE(commands != nullptr);
}

TEST(LibraryManager, UnknownCommandsReturnNull)
{
    std::shared_ptr<Commands> commands;
    EXPECT_NO_THROW(commands = manager()->getCommands(kUnknown));
    EXPECT_TRUE(commands == nullptr);
}

TEST(LibraryManager, KnownKeyDiversificationsCanBeCreated)
{
    for (const char *name : {"NXPAV1", "NXPAV2", "Sagem", "Omnitech"})
    {
        std::shared_ptr<KeyDiversification> kdiv = manager()->getKeyDiversification(name);
        EXPECT_TRUE(kdiv != nullptr) << name;
    }
}

TEST(LibraryManager, UnknownKeyDiversificationReturnsNull)
{
    std::shared_ptr<KeyDiversification> kdiv;
    EXPECT_NO_THROW(kdiv = manager()->getKeyDiversification(kUnknown));
    EXPECT_TRUE(kdiv == nullptr);
}

// ----------------------------------------
// Services
// ----------------------------------------

TEST(LibraryManager, CardServiceLookupDoesNotThrow)
{
    std::shared_ptr<Chip> chip = manager()->getCard("DESFireEV2");
    ASSERT_TRUE(chip != nullptr);

    // No bundled plugin exports getCardService: the lookup must simply return null.
    std::shared_ptr<CardService> service;
    EXPECT_NO_THROW(service = manager()->getCardService(chip, CST_UID_CHANGER));
    EXPECT_TRUE(service == nullptr);
}

// ----------------------------------------
// Data transports (static, not plugin based)
// ----------------------------------------

TEST(LibraryManager, AvailableDataTransports)
{
    const std::vector<std::string> expected = {TRANSPORT_SERIALPORT, TRANSPORT_UDP, TRANSPORT_TCP};
    EXPECT_EQ(expected, LibraryManager::getAvailableDataTransports());
}

TEST(LibraryManager, KnownDataTransportsCanBeCreated)
{
    for (const auto &type : LibraryManager::getAvailableDataTransports())
    {
        std::shared_ptr<DataTransport> transport = LibraryManager::getDataTransport(type);
        ASSERT_TRUE(transport != nullptr) << type;
        EXPECT_EQ(type, transport->getTransportType());
    }
}

TEST(LibraryManager, UnknownDataTransportReturnsNull)
{
    EXPECT_TRUE(LibraryManager::getDataTransport(kUnknown) == nullptr);
}

// ----------------------------------------
// Raw symbol lookup (used by osdp / rfideas plugins)
// ----------------------------------------

TEST(LibraryManager, GetFctFromNameFindsExportedSymbol)
{
    EXPECT_NE(nullptr, manager()->getFctFromName("setTagIdBitsLengthOfGenericTagChip", LibraryManager::CARDS_TYPE));
}

TEST(LibraryManager, GetFctFromNameRespectsLibraryType)
{
    // Exported by a *cards* library: must not be found when searching readers libraries.
    EXPECT_EQ(nullptr, manager()->getFctFromName("setTagIdBitsLengthOfGenericTagChip", LibraryManager::READERS_TYPE));
}

TEST(LibraryManager, GetFctFromNameReturnsNullForUnknownSymbol)
{
    void *symbol = &lookupSentinel;
    EXPECT_NO_THROW(symbol = manager()->getFctFromName(kUnknown, LibraryManager::CARDS_TYPE));
    EXPECT_EQ(nullptr, symbol);
}

TEST(LibraryManager, GetFctFromNameReturnsNullForInvalidType)
{
    void *symbol = &lookupSentinel;
    EXPECT_NO_THROW(symbol = manager()->getFctFromName("getLibraryName",
                                                       static_cast<LibraryManager::LibraryType>(42)));
    EXPECT_EQ(nullptr, symbol);
}

TEST(LibraryManager, GetFctFromNameIsStable)
{
    void *first  = manager()->getFctFromName("setTagIdBitsLengthOfGenericTagChip", LibraryManager::CARDS_TYPE);
    manager()->scanPlugins();
    void *second = manager()->getFctFromName("setTagIdBitsLengthOfGenericTagChip", LibraryManager::CARDS_TYPE);

    ASSERT_NE(nullptr, first);
    EXPECT_EQ(first, second);
}

// ----------------------------------------
// Concurrency
// ----------------------------------------

TEST(LibraryManager, ConcurrentMixedCallsAreConsistent)
{
    const std::vector<std::string> cards = manager()->getAvailableCards();
    ASSERT_FALSE(cards.empty());

    static constexpr int kThreads    = 8;
    static constexpr int kIterations = 200;

    std::atomic<int> failures(0);
    std::vector<std::thread> threads;

    for (int t = 0; t < kThreads; ++t)
    {
        threads.emplace_back([&cards, &failures, t]() {
            try
            {
                for (int i = 0; i < kIterations; ++i)
                {
                    const std::string &card = cards[(t + i) % cards.size()];

                    if (!manager()->getCard(card))
                        ++failures;
                    if (manager()->getCard(kUnknown))
                        ++failures;
                    if (!manager()->getReaderProvider("PCSC"))
                        ++failures;
                    if (!manager()->getFctFromName("setTagIdBitsLengthOfGenericTagChip",
                                                   LibraryManager::CARDS_TYPE))
                        ++failures;
                    if (i % 50 == 0 && manager()->getAvailableCards() != cards)
                        ++failures;
                }
            }
            catch (...) // NOSONAR - an exception escaping a std::thread calls std::terminate: any exception is a failure
            {
                ++failures;
            }
        });
    }

    for (auto &thread : threads)
        thread.join();

    EXPECT_EQ(0, failures.load());
}

// ----------------------------------------
// Plugin folders: duplicates and rescans
// ----------------------------------------

/**
 * Two folders contain a plugin with the same filename: the library from the later folder is the active one.
 * Then removing the extra folder and rescanning goes back to the original library.
 */
TEST(LibraryManager, LaterFolderWinsForDuplicateFilename)
{
    const char *const symbol = "setTagIdBitsLengthOfGenericTagChip";
    Settings *settings       = Settings::getInstance();
    const std::vector<std::string> originalFolders = settings->PluginFolders;
    ASSERT_FALSE(originalFolders.empty());

    void *original = manager()->getFctFromName(symbol, LibraryManager::CARDS_TYPE);
    ASSERT_NE(nullptr, original);

#ifdef _WIN32
    const std::string prefix;
#else
    const std::string prefix = "lib";
#endif
    const boost::filesystem::path source =
        boost::filesystem::path(originalFolders.back()) / (prefix + "generictagcards" EXTENSION_LIB);
    ASSERT_TRUE(boost::filesystem::exists(source)) << source.string();

    const boost::filesystem::path extraFolder = workDir() / boost::filesystem::unique_path("lla-plugins-%%%%-%%%%");
    // create_directory() fails if the folder already exists: we never load from a folder we did not create.
    ASSERT_TRUE(boost::filesystem::create_directory(extraFolder)) << extraFolder.string();
    boost::filesystem::copy_file(source, extraFolder / source.filename());

    std::vector<std::string> folders = originalFolders;
    folders.emplace_back(extraFolder.string());
    settings->PluginFolders = folders;

    manager()->scanPlugins();
    void *fromExtra = manager()->getFctFromName(symbol, LibraryManager::CARDS_TYPE);

    manager()->scanPlugins();
    void *fromExtraAfterRescan = manager()->getFctFromName(symbol, LibraryManager::CARDS_TYPE);

    settings->PluginFolders = originalFolders;
    manager()->scanPlugins();
    void *restored = manager()->getFctFromName(symbol, LibraryManager::CARDS_TYPE);

    // The extra library stays loaded until process exit (raw pointers may still exist): the folder can't be removed.
    boost::system::error_code ignored;
    boost::filesystem::remove_all(extraFolder, ignored);

    ASSERT_NE(nullptr, fromExtra);
    EXPECT_NE(original, fromExtra) << "Library from the later folder must replace the earlier one";
    EXPECT_EQ(fromExtra, fromExtraAfterRescan) << "A rescan must not change the active library";
    EXPECT_EQ(original, restored) << "Rescan without the extra folder must restore the original library";

    // Everything else still works after the replacements.
    EXPECT_TRUE(manager()->getCard("DESFireEV2") != nullptr);
    EXPECT_TRUE(manager()->getReaderProvider("PCSC") != nullptr);
}

TEST(LibraryManager, UnknownPluginFolderIsIgnored)
{
    Settings *settings = Settings::getInstance();
    const std::vector<std::string> originalFolders = settings->PluginFolders;
    const std::vector<std::string> cards           = manager()->getAvailableCards();

    std::vector<std::string> folders = originalFolders;
    const boost::filesystem::path missingFolder = workDir() / "no-such-plugin-folder";
    ASSERT_FALSE(boost::filesystem::exists(missingFolder)) << missingFolder.string();
    folders.emplace_back(missingFolder.string());
    settings->PluginFolders = folders;

    EXPECT_NO_THROW(manager()->scanPlugins());
    settings->PluginFolders = originalFolders;

    EXPECT_EQ(cards, manager()->getAvailableCards());
}

// ----------------------------------------
// Performance baseline (informative, never fails)
// ----------------------------------------

TEST(LibraryManager, PerformanceBaseline)
{
    using Clock = std::chrono::steady_clock;

    auto measure = [](const char *label, int count, const auto &fn) {
        const auto start = Clock::now();
        for (int i = 0; i < count; ++i)
            fn();
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count();
        std::cout << "[ BASELINE ] " << label << " x" << count << " : " << us << " us ("
                  << (count ? us / count : 0) << " us/call)" << std::endl;
    };

    measure("getCard(DESFireEV2)", 1000, []() { manager()->getCard("DESFireEV2"); });
    measure("getCard(unknown)", 1000, []() { manager()->getCard(kUnknown); });
    measure("getReaderProvider(PCSC)", 1000, []() { manager()->getReaderProvider("PCSC"); });
    measure("getFctFromName", 1000, []() {
        manager()->getFctFromName("setTagIdBitsLengthOfGenericTagChip", LibraryManager::CARDS_TYPE);
    });
    measure("getAvailableCards", 100, []() { manager()->getAvailableCards(); });
    measure("scanPlugins", 5, []() { manager()->scanPlugins(); });

    SUCCEED();
}
