#ifndef LIBRARYMANAGER_HPP__
#define LIBRARYMANAGER_HPP__

#include <functional>
#include <map>
#include <set>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include <boost/filesystem/path.hpp>
#include <logicalaccess/dynlibrary/idynlibrary.hpp>

namespace logicalaccess
{

class AccessControlCardService;
class KeyStorageContext;

/**
 * \brief Loads LLA plugins and creates the objects they provide.
 *
 * Plugins are the shared libraries found in Settings::PluginFolders whose filename ends with
 * "readers", "cards" or "unified" followed by the platform library extension. They are scanned on first use.
 *
 * Thread safety: every call is serialized by one internal lock, plugin code included.
 *
 * Lifetime : an object created by a plugin keeps its plugin library loaded for as long as the object is alive.
 *
 * Lookup functions return an empty pointer when no plugin provides the requested object.
 * Exceptions raised by plugin code are logged and propagated unchanged.
 */
class LLA_CORE_API LibraryManager
{
  public:
    /**
     * \brief Plugin category, deduced from the plugin filename suffix.
     */
    enum LibraryType
    {
        READERS_TYPE = 0,
        CARDS_TYPE   = 1,
        UNIFIED_TYPE = 2
    };

  private:
    LibraryManager() = default;
    ~LibraryManager() = default;

    static bool hasEnding(const std::string &fullString, const std::string &ending);

    /**
     * \brief Finds a loaded library providing the requested symbol.
     *
     * The returned shared pointer keeps the library alive while the caller uses its symbol.
     * Results, including "not found", are cached until the next scanPlugins().
     *
     * Must be called while holding mutex_.
     *
     * \param fctname Symbol to find.
     * \param libraryType Expected plugin category.
     * \param symbol Receives the resolved symbol address.
     * \return The library providing the symbol, or an empty pointer.
     */
    std::shared_ptr<IDynLibrary> findLibraryForSymbol(const std::string &fctname, LibraryType libraryType, void **symbol);

  public:
    /**
     * \brief Returns the process-wide instance.
     */
    static LibraryManager *getInstance();

    /**
     * \brief Retrieves a function address from a loaded plugin.
     *
     * The returned pointer remains valid while its library remains loaded.
     * Replaced libs are retained until LibraryManager destruction because legacy API doesn't expose an ownership handle
     *
     * \param fctname Exported symbol name.
     * \param libraryType Plugin category to search.
     * \return The symbol address, or nullptr if no plugin of that category exports it.
     */
    void *getFctFromName(const std::string &fctname, LibraryType libraryType);

    /**
     * \brief Creates a reader provider through the readers plugin exporting "get<readertype>Reader".
     *
     * \return The reader provider, or an empty pointer if no plugin provides it.
     */
    std::shared_ptr<ReaderProvider> getReaderProvider(const std::string &readertype);

    /**
     * \brief Creates a ReaderUnit using an available reader plugin.
     *
     * Returns an empty pointer if no plugin can create the requested reader.
     */
    std::shared_ptr<ReaderUnit> getReader(const std::string &readerName);

    /**
     * \brief Creates a chip through the cards plugin exporting "get<cardtype>Chip".
     *
     * \return A new chip, or an empty pointer if no plugin provides this card type.
     */
    std::shared_ptr<Chip> getCard(const std::string &cardtype);

    /**
     * \brief Creates commands through the readers plugin exporting "get<extendedtype>Commands".
     *
     * \return New commands, or an empty pointer if no plugin provides them.
     */
    std::shared_ptr<Commands> getCommands(const std::string &extendedtype);

    /**
     * \brief Creates a key storage context through the readers plugin exporting "get<storageType>KeyStorageContext".
     *
     * \return A new context, or an empty pointer if no plugin provides it.
     */
    std::shared_ptr<KeyStorageContext> getKeyStorageContext(const std::string &storageType);

    /**
     * \brief Creates a connection to a PKCS#11 token, through the PKCS plugin.
     *
     * The PKCS#11 library is loaded and initialized if needed. The token is only contacted when the
     * connection is opened or used.
     *
     * Properties are set as process environment variables before the PKCS#11 library is loaded.
     * They stay set for the rest of the process lifetime (they are not restored afterwards).
     * Existing environment variables are not overwritten.
     *
     * \throw LibLogicalAccessException if there is no PKCS plugin, or if the properties conflict with the
     * ones of a PKCS#11 library that is already in use.
     */
    std::shared_ptr<PKCSConnection> getPKCSConnection(const std::string &libraryPath,
                                                      const std::unordered_map<std::string, std::string> &properties,
                                                      size_t slotId, const std::string &password);

    /**
     * \brief Creates a data transport (built in, not plugin based).
     *
     * \param transporttype One of getAvailableDataTransports().
     * \return A new data transport, or an empty pointer for an unknown type.
     */
    static std::shared_ptr<DataTransport> getDataTransport(const std::string &transporttype);

    /**
     * \brief Creates a key diversification through the cards plugin exporting "get<keydivtype>Diversification".
     *
     * \return A new key diversification, or an empty pointer if no plugin provides it.
     */
    std::shared_ptr<KeyDiversification> getKeyDiversification(const std::string &keydivtype);

    /**
     * Retrieve a Service object for a given CardServiceType.
     *
     * This gives a chance to library to offer a customized service based
     * on the chip/reader combination.
     *
     * Use case: Fetch an UIDChanger service from the LLA-NFC plugin for a
     * Mifare Classic card.
     *
     * \return The first service a plugin provides, or an empty pointer.
     */
    std::shared_ptr<CardService> getCardService(std::shared_ptr<Chip> chip, CardServiceType type);

    /**
     * Retrieve a Service object for a given ReaderServiceType.
     *
     * Similarly to getCardService(), this call gives LLA plugins a
     * chance to provide an implementation for a reader/service-type
     * combination.
     *
     * \return The first service a plugin provides, or an empty pointer.
     */
    ReaderServicePtr getReaderService(ReaderUnitPtr reader, ReaderServiceType type);

    /**
     * \brief Lists the card types provided by the loaded cards plugins (names accepted by getCard()).
     */
    std::vector<std::string> getAvailableCards();

    /**
     * \brief Lists the reader types provided by the loaded readers plugins (names accepted by getReaderProvider()).
     */
    std::vector<std::string> getAvailableReaders();

    /**
     * \brief Lists the built-in data transport types (names accepted by getDataTransport()).
     */
    static std::vector<std::string> getAvailableDataTransports();

    /**
     * \brief Scans configured plugin folders and loads matching libraries.
     *
     * When two valid libraries have the same filename, last successfully loaded library replaces the previous active entry.
     * A library already loaded from the same path is reused, not loaded again.
     * Libraries are never unloaded by a rescan: objects and function pointers obtained before stay valid.
     */
    void scanPlugins();

  protected:
    std::vector<std::string> getAvailablePlugins(LibraryType libraryType);
    static void getAvailablePlugins(std::vector<std::string> &plugins, getobjectinfoat objectinfoptr);

  private:
    // Internal helpers called while mutex_ is held by scanPlugins()
    void scanPluginFolder(const std::string &folder);
    void processPluginFile(const boost::filesystem::path &file);
    bool isPluginCandidate(const boost::filesystem::path &file, const std::string &filename) const;
    void loadPlugin(const boost::filesystem::path &file, const std::string &filename);
    void registerPlugin(const std::string &filename, const std::shared_ptr<IDynLibrary> &library);

    mutable std::recursive_mutex mutex_;

    /**
     * \brief Active plugin libraries, indexed by filename.
     *
     * Shared ownership ensures that plugin-created objects can keep their originating library loaded after a replacement.
     */
    std::map<std::string, std::shared_ptr<IDynLibrary>> libLoaded_;

    /**
     * \brief Previously replaced libraries.
     *
     * getFctFromName() exposes raw function pointers without an ownership handle.
     * Retaining replaced libraries prevents those pointers from becoming invalid during the lifetime of LibraryManager.
     *
     * Plugin-created objects may independently extend library lifetimes.
     */
    std::vector<std::shared_ptr<IDynLibrary>> retiredLibraries_;

    using PKCSProperties = std::unordered_map<std::string, std::string>;

    /**
     * \brief Sets the properties of a PKCS#11 library as environment variables.
     *
     * \throw LibLogicalAccessException if they conflict with pkcsLibraries_.
     */
    void setPKCSEnvironment(const std::string &libraryPath, const PKCSProperties &properties);

    /**
     * \brief Properties of the PKCS#11 libraries in use, indexed by path.
     */
    std::map<std::string, PKCSProperties> pkcsLibraries_;

    /**
     * \brief Environment variables set by setPKCSEnvironment().
     */
    std::set<std::string> pkcsVariables_;

    static const std::string enumType[3];
};
}

#endif