#include <logicalaccess/dynlibrary/librarymanager.hpp>

#include <boost/filesystem.hpp>
#include <boost/system/error_code.hpp>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <logicalaccess/plugins/llacommon/logs.hpp>

// TODO: Data transport should also be through plug-in
#include <logicalaccess/readerproviders/serialportdatatransport.hpp>
#include <logicalaccess/readerproviders/tcpdatatransport.hpp>
#include <logicalaccess/readerproviders/udpdatatransport.hpp>
#include <logicalaccess/cards/keydiversification.hpp>
#include <logicalaccess/plugins/llacommon/settings.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/utils.hpp>
#include <logicalaccess/services/pkcs_connection.hpp>
#include <logicalaccess/cards/keystoragecontext.hpp>

namespace logicalaccess
{

namespace
{

/**
 * \brief Converts a dynamic library symbol into its function pointer type.
 *
 * The dynamic loader returns a void pointer.
 * Conversion to the appropriate function pointer is required before invoking an exported plugin function.
 */
template <typename FunctionPointer>
FunctionPointer toFunctionPointer(void *symbol)
{
    return reinterpret_cast<FunctionPointer>(symbol);
}

const char *const kLibraryNameEntry = "getLibraryName";
const char *const kChipInfoEntry    = "getChipInfoAt";
const char *const kReaderInfoEntry  = "getReaderInfoAt";

/**
 * \brief Returns a symbol address, or nullptr if the library doesn't export it.
 *
 * hasSymbol() is checked first: on Windows, getSymbol() throws and logs an error for a missing symbol,
 * while plugins are routinely probed for optional entry points.
 */
void *findSymbol(const std::shared_ptr<IDynLibrary> &library, const char *symbolName)
{
    if (!library || !library->hasSymbol(symbolName))
        return nullptr;

    return library->getSymbol(symbolName);
}

/**
 * \brief Keeps the originating plugin loaded for the lifetime of an object.
 *
 * Plugin created objects can contain virtual tables, destructors and custom deleters inside their shared library
 *
 * The library must remain loaded until the object has been destroyed.
 *
 * Member declaration order is intentional and are destroyed in reverse declaration order.
 * Object must be destroyed before library.
 */
template <typename T>
std::shared_ptr<T> retainLibrary(const std::shared_ptr<T> &object, const std::shared_ptr<IDynLibrary> &library)
{
    if (!object || !library)
        return object;

    struct PluginObjectOwner
    {
        // Keep the library alive until after the plugin object is destroyed.
        std::shared_ptr<IDynLibrary> library;
        std::shared_ptr<T> object; // library and object order matters : object must be destroyed before library is unloaded

        PluginObjectOwner(const std::shared_ptr<T> &obj, const std::shared_ptr<IDynLibrary> &lib)
            : library(lib)
            , object(obj)
        {
        }
    };

    auto owner = std::make_shared<PluginObjectOwner>(object, library);

    return std::shared_ptr<T>(owner, object.get());
}

/**
 * \brief Invokes a plugin function and preserves its exception semantics.
 *
 * Plugin execution exceptions must not be silently converted into empty results.
 * They are logged with their origin and rethrown unchanged.
 */
template <typename Function>
void invokePlugin(const std::string &libraryName, const std::string &symbolName, Function function)
{
    try
    {
        function();
    }
    catch (const std::exception &e)
    {
        LOG(LogLevel::PLUGINS) << "Plugin function '" << symbolName << "' failed in '" << libraryName << "': " << e.what();
        throw;
    }
    catch (...)
    {
        LOG(LogLevel::PLUGINS) << "Plugin function '" << symbolName << "' failed in '" << libraryName
                               << "': unknown exception";
        throw;
    }
}

/**
 * \brief Creates an object through a resolved plugin factory of type `void factory(std::shared_ptr<T> *)`.
 *
 * \return The object, kept with its plugin library loaded, or an empty pointer.
 */
template <typename T, typename Factory>
std::shared_ptr<T> createFromFactory(const std::shared_ptr<IDynLibrary> &library, void *symbol,
                                     const std::string &symbolName, const char *objectKind,
                                     const std::string &objectName)
{
    std::shared_ptr<T> result;

    if (!library || symbol == nullptr)
        return result;

    auto factory = toFunctionPointer<Factory>(symbol);

    invokePlugin(library->getName(), symbolName, [&factory, &result]() { factory(&result); });

    if (!result)
        LOG(LogLevel::PLUGINS) << objectKind << " '" << objectName << "' returned no instance";

    return retainLibrary(result, library);
}

const char *libraryTypeName(LibraryManager::LibraryType libraryType)
{
    switch (libraryType)
    {
    case LibraryManager::READERS_TYPE: return "readers";
    case LibraryManager::CARDS_TYPE: return "cards";
    case LibraryManager::UNIFIED_TYPE: return "unified";
    }
    return "unknown";
}

/**
 * \brief A library exporting a symbol, with the symbol address.
 *
 * Non-owning: libraries are owned by LibraryManager (libLoaded_ / retiredLibraries_) exactly as before,
 * so this cache never changes when a plugin library is unloaded.
 */
struct CachedSymbol
{
    std::string filename;
    std::weak_ptr<IDynLibrary> library;
    void *symbol = nullptr;
};

/**
 * \brief Plugin registry details and lookup caches.
 *
 * Kept in this file (not as LibraryManager members) so that the public header doesn't change.
 * There is a single LibraryManager instance: this state is its companion.
 * Every access happens while holding LibraryManager::mutex_.
 */
struct RegistryState
{
    /**
     * \brief Plugin category of each active library, indexed by filename.
     *
     * Computed once at registration from the filename suffix, instead of on every symbol lookup.
     */
    std::map<std::string, LibraryManager::LibraryType, std::less<>> libraryTypes;

    /**
     * \brief Every library successfully loaded, indexed by full path (non-owning).
     *
     * A rescan reuses an already loaded library instead of loading the same file again.
     * Loaded libraries are never released before process exit (active or retired), so these stay valid.
     */
    std::map<std::string, std::weak_ptr<IDynLibrary>, std::less<>> loadedByPath;

    /**
     * \brief Symbol lookups by (library type, symbol name), including "not found" results.
     *
     * Plugins can't change their exports once loaded: results stay valid until the next scan.
     */
    std::map<std::pair<int, std::string>, CachedSymbol> symbolCache;

    /**
     * \brief Every active library exporting a symbol (any type, registry order), by symbol name.
     */
    std::map<std::string, std::vector<CachedSymbol>, std::less<>> providersCache;

    /**
     * \brief Bound for each cache: lookups of arbitrary names (e.g. user input) must not grow memory forever.
     */
    static const size_t kMaxCacheEntries = 4096;

    void clearCaches()
    {
        symbolCache.clear();
        providersCache.clear();
    }
};

/**
 * \brief The registry state, created on first use and intentionally never destroyed.
 *
 * It owns no library (only weak pointers and names): never destroying it can't change when plugins are unloaded,
 * and it removes any dependency on static initialization or destruction order across translation units.
 */
RegistryState &registryState()
{
    static RegistryState *const state = new RegistryState(); // NOSONAR - intentionally never destroyed, see above
    return *state;
}

/**
 * \brief A resolved provider: an active library exporting a symbol.
 */
struct Provider
{
    std::string filename;
    std::shared_ptr<IDynLibrary> library;
    void *symbol;
};

/**
 * \brief Returns every active library exporting the symbol, in registry order (any library type).
 *
 * Returned by value: the caller may invoke plugin code, which may trigger a rescan and clear the caches.
 *
 * Must be called while holding LibraryManager::mutex_.
 */
std::vector<Provider> librariesProviding(const std::map<std::string, std::shared_ptr<IDynLibrary>> &libraries,
                                         const std::string &symbolName)
{
    std::vector<Provider> providers;

    const auto cached = registryState().providersCache.find(symbolName);
    if (cached != registryState().providersCache.end())
    {
        bool valid = true;
        for (const auto &entry : cached->second)
        {
            std::shared_ptr<IDynLibrary> library = entry.library.lock();
            if (!library)
            {
                valid = false;
                break;
            }
            providers.push_back(Provider{entry.filename, library, entry.symbol});
        }

        if (valid)
            return providers;

        providers.clear();
    }

    std::vector<CachedSymbol> toCache;

    for (const auto &entry : libraries)
    {
        const std::shared_ptr<IDynLibrary> &library = entry.second;

        void *symbol = findSymbol(library, symbolName.c_str());
        if (symbol == nullptr)
            continue;

        providers.push_back(Provider{entry.first, library, symbol});

        CachedSymbol cachedSymbol;
        cachedSymbol.filename = entry.first;
        cachedSymbol.library  = library;
        cachedSymbol.symbol   = symbol;
        toCache.push_back(cachedSymbol);
    }

    if (registryState().providersCache.size() >= RegistryState::kMaxCacheEntries)
        registryState().providersCache.clear();
    registryState().providersCache[symbolName] = toCache;

    return providers;
}

} // namespace

// ----------------------------------------
// Static members
// ----------------------------------------

const std::string LibraryManager::enumType[3] = {"readers", "cards", "unified"};

// ----------------------------------------
// Singleton
// ----------------------------------------

LibraryManager *LibraryManager::getInstance()
{
    static LibraryManager instance;
    return &instance;
}

// ----------------------------------------
// Utility
// ----------------------------------------

bool LibraryManager::hasEnding(const std::string &fullString, const std::string &ending)
{
    return fullString.length() >= ending.length() &&
           fullString.compare(fullString.length() - ending.length(), ending.length(), ending) == 0;
}

// ----------------------------------------
// Symbol lookup
// ----------------------------------------

std::shared_ptr<IDynLibrary>
LibraryManager::findLibraryForSymbol(const std::string &fctname, LibraryType libraryType, void **symbol)
{
    if (symbol == nullptr)
        return std::shared_ptr<IDynLibrary>();

    *symbol = nullptr;

    if (libraryType < READERS_TYPE || libraryType > UNIFIED_TYPE)
    {
        LOG(LogLevel::PLUGINS) << "Invalid library type : " << static_cast<int>(libraryType);
        return std::shared_ptr<IDynLibrary>();
    }

    if (libLoaded_.empty())
        scanPlugins();

    const std::pair<int, std::string> key(static_cast<int>(libraryType), fctname);

    const auto cached = registryState().symbolCache.find(key);
    if (cached != registryState().symbolCache.end())
    {
        if (cached->second.symbol == nullptr)
            return std::shared_ptr<IDynLibrary>(); // Cached "not found".

        std::shared_ptr<IDynLibrary> library = cached->second.library.lock();
        if (library)
        {
            *symbol = cached->second.symbol;
            return library;
        }
        // Library no longer alive: not expected, recompute below.
    }

    CachedSymbol found;
    std::shared_ptr<IDynLibrary> foundLibrary;

    for (const auto &entry : libLoaded_)
    {
        const std::shared_ptr<IDynLibrary> &library = entry.second;

        if (!library)
            continue;

        const auto type = registryState().libraryTypes.find(entry.first);
        if (type == registryState().libraryTypes.end() || type->second != libraryType)
            continue;

        try
        {
            void *foundSymbol = findSymbol(library, fctname.c_str());

            if (foundSymbol != nullptr)
            {
                found.filename = entry.first;
                found.library  = library;
                found.symbol   = foundSymbol;
                foundLibrary   = library;
                break;
            }
        }
        catch (const std::exception &e)
        {
            LOG(LogLevel::PLUGINS) << "Symbol lookup '" << fctname << "' failed in '" << entry.first << "': " << e.what();
        }
        catch (...)
        {
            LOG(LogLevel::PLUGINS_ERROR) << "Unknown symbol lookup error for '" << fctname << "' in '" << entry.first << "'";
        }
    }

    if (registryState().symbolCache.size() >= RegistryState::kMaxCacheEntries)
        registryState().symbolCache.clear();
    registryState().symbolCache[key] = found;

    *symbol = found.symbol;
    return foundLibrary;
}

void *LibraryManager::getFctFromName(const std::string &fctname, LibraryType libraryType)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);

    void *symbol = nullptr;

    findLibraryForSymbol(fctname, libraryType, &symbol);

    if (symbol == nullptr)
        LOG(LogLevel::PLUGINS) << "No plugin provides symbol '" << fctname << "'";

    return symbol;
}

// ----------------------------------------
// Reader provider
// ----------------------------------------

std::shared_ptr<ReaderProvider> LibraryManager::getReaderProvider(const std::string &readertype)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    const std::string symbolName = "get" + readertype + "Reader";

    void *symbol = nullptr;
    std::shared_ptr<IDynLibrary> library = findLibraryForSymbol(symbolName, READERS_TYPE, &symbol);

    return createFromFactory<ReaderProvider, getprovider>(library, symbol, symbolName, "Reader provider", readertype);
}

// ----------------------------------------
// Card
// ----------------------------------------

std::shared_ptr<Chip> LibraryManager::getCard(const std::string &cardtype)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    const std::string symbolName = "get" + cardtype + "Chip";

    void *symbol = nullptr;
    std::shared_ptr<IDynLibrary> library = findLibraryForSymbol(symbolName, CARDS_TYPE, &symbol);

    return createFromFactory<Chip, getcard>(library, symbol, symbolName, "Chip", cardtype);
}

// ----------------------------------------
// Key diversification
// ----------------------------------------

std::shared_ptr<KeyDiversification> LibraryManager::getKeyDiversification(const std::string &keydivtype)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    const std::string symbolName = "get" + keydivtype + "Diversification";

    void *symbol = nullptr;
    std::shared_ptr<IDynLibrary> library = findLibraryForSymbol(symbolName, CARDS_TYPE, &symbol);

    return createFromFactory<KeyDiversification, getdiversification>(library, symbol, symbolName,
                                                                     "Key diversification", keydivtype);
}

// ----------------------------------------
// Commands
// ----------------------------------------

std::shared_ptr<Commands> LibraryManager::getCommands(const std::string &extendedtype)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    const std::string symbolName = "get" + extendedtype + "Commands";

    LOG(LogLevel::INFOS) << "Trying to find commands : " << extendedtype;

    void *symbol = nullptr;
    std::shared_ptr<IDynLibrary> library = findLibraryForSymbol(symbolName, READERS_TYPE, &symbol);

    if (!library || symbol == nullptr)
        return std::shared_ptr<Commands>();

    LOG(LogLevel::INFOS) << "Found command " << extendedtype;

    return createFromFactory<Commands, getcommands>(library, symbol, symbolName, "Commands", extendedtype);
}

// ----------------------------------------
// Key storage contexts
// ----------------------------------------

std::shared_ptr<KeyStorageContext> LibraryManager::getKeyStorageContext(const std::string &storageType)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    const std::string symbolName = "get" + storageType + "KeyStorageContext";

    void *symbol = nullptr;
    std::shared_ptr<IDynLibrary> library = findLibraryForSymbol(symbolName, READERS_TYPE, &symbol);

    using ContextFactory = void (*)(std::shared_ptr<KeyStorageContext> *);
    return createFromFactory<KeyStorageContext, ContextFactory>(library, symbol, symbolName, "Key storage context", storageType);
}

// ----------------------------------------
// Data transport
// ----------------------------------------

std::shared_ptr<DataTransport> LibraryManager::getDataTransport(const std::string &transporttype)
{
    if (transporttype == TRANSPORT_SERIALPORT)
    {
        return std::make_shared<SerialPortDataTransport>();
    }

    if (transporttype == TRANSPORT_UDP)
    {
        return std::make_shared<UDPDataTransport>();
    }

    if (transporttype == TRANSPORT_TCP)
    {
        return std::make_shared<TCPDataTransport>();
    }

    LOG(LogLevel::PLUGINS) << "Unknown data transport requested : " << transporttype;

    return std::shared_ptr<DataTransport>();
}

// ----------------------------------------
// Available plugins
// ----------------------------------------

std::vector<std::string> LibraryManager::getAvailableCards()
{
    std::lock_guard<std::recursive_mutex> lg(mutex_);
    return getAvailablePlugins(CARDS_TYPE);
}

std::vector<std::string> LibraryManager::getAvailableReaders()
{
    std::lock_guard<std::recursive_mutex> lg(mutex_);
    return getAvailablePlugins(READERS_TYPE);
}

std::vector<std::string> LibraryManager::getAvailableDataTransports()
{
    return {TRANSPORT_SERIALPORT, TRANSPORT_UDP, TRANSPORT_TCP};
}

std::vector<std::string> LibraryManager::getAvailablePlugins(LibraryType libraryType)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    std::vector<std::string> plugins;

    const char *symbolName = nullptr;

    if (libraryType == CARDS_TYPE)
    {
        symbolName = kChipInfoEntry;
    }
    else if (libraryType == READERS_TYPE)
    {
        symbolName = kReaderInfoEntry;
    }
    else
    {
        LOG(LogLevel::PLUGINS) << "getAvailablePlugins : unsupported library type " << libraryTypeName(libraryType);
        return plugins;
    }

    if (libLoaded_.empty())
        scanPlugins();

    for (const auto &provider : librariesProviding(libLoaded_, symbolName))
    {
        try
        {
            getAvailablePlugins(plugins, toFunctionPointer<getobjectinfoat>(provider.symbol));
        }
        catch (const std::exception &e)
        {
            LOG(LogLevel::PLUGINS_ERROR) << "Failed to enumerate plugins in " << provider.filename << ": " << e.what();
        }
        catch (...)
        {
            LOG(LogLevel::PLUGINS_ERROR) << "Unknown error enumerating plugins in " << provider.filename;
        }
    }

    LOG(LogLevel::PLUGINS) << "Found " << plugins.size() << " available plugin(s) for type "
                           << libraryTypeName(libraryType);

    return plugins;
}

void LibraryManager::getAvailablePlugins(std::vector<std::string> &plugins, getobjectinfoat objectinfoptr)
{
    if (objectinfoptr == nullptr)
        return;

    // Guard against a misbehaving plugin that never returns false
    constexpr unsigned int kMaxPluginEntries = 4096;

    char objectname[PLUGINOBJECT_MAXLEN];
    void *objectPointer = nullptr;

    for (unsigned int index = 0; index < kMaxPluginEntries; ++index)
    {
        std::memset(objectname, 0, sizeof(objectname));
        objectPointer = nullptr;

        if (!objectinfoptr(index, objectname, sizeof(objectname), &objectPointer))
            return;

        const bool possiblyTruncated       = objectname[sizeof(objectname) - 1] != '\0';
        objectname[sizeof(objectname) - 1] = '\0';

        if (possiblyTruncated)
            LOG(LogLevel::PLUGINS) << "Plug-in name at index " << index << " may be truncated";

        if (objectname[0] == '\0')
        {
            LOG(LogLevel::PLUGINS) << "Plug-in at index " << index << " reported an empty name. Skipped.";
            continue;
        }

        std::string name(objectname);
        if (std::find(plugins.begin(), plugins.end(), name) != plugins.end())
        {
            LOG(LogLevel::PLUGINS) << "Duplicate plug-in name '" << name << "' ignored.";
            continue;
        }

        plugins.push_back(std::move(name));
    }

    LOG(LogLevel::PLUGINS_ERROR) << "Plug-in enumeration stopped after " << kMaxPluginEntries
                                 << " entries; the plug-in may be misbehaving.";
}

// ----------------------------------------
// Reader unit
// ----------------------------------------

std::shared_ptr<ReaderUnit> LibraryManager::getReader(const std::string &readerName)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    // The idea here is simply to loop over all shared library
    // and opportunistically call the `getReaderUnit()` function if it exists, hoping
    // that some module will be able to fulfil our request.
    std::shared_ptr<ReaderUnit> result;

    if (libLoaded_.empty())
        scanPlugins();

    // Exported by plugins as: void getReaderUnit(const std::string &, std::shared_ptr<ReaderUnit> &)
    using ReaderFactory = void (*)(const std::string &, std::shared_ptr<ReaderUnit> &);

    for (const auto &provider : librariesProviding(libLoaded_, "getReaderUnit"))
    {
        auto factory = toFunctionPointer<ReaderFactory>(provider.symbol);

        invokePlugin(provider.filename, "getReaderUnit", [&factory, &readerName, &result]() { factory(readerName, result); });

        if (result)
        {
            LOG(LogLevel::INFOS) << "Reader '" << readerName << "' resolved by " << provider.filename;
            return retainLibrary(result, provider.library);
        }
    }

    LOG(LogLevel::WARNINGS) << "No plugin could create reader '" << readerName << "'";

    return result;
}

// ----------------------------------------
// Plugin scanning and loading
// ----------------------------------------

void LibraryManager::scanPlugins()
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);

    // The registry may change: cached lookups must be recomputed.
    registryState().clearCaches();

    const Settings *setting = Settings::getInstance();

    LOG(LogLevel::PLUGINS) << "Will scan " << setting->PluginFolders.size() << " folders.";

    for (const auto &folder : setting->PluginFolders)
        scanPluginFolder(folder);

    // A plugin calling back into LibraryManager while being loaded may have cached lookups made on a partial registry.
    registryState().clearCaches();
}

void LibraryManager::scanPluginFolder(const std::string &folder)
{
    const boost::filesystem::path pluginDir(folder);

    boost::system::error_code ec;

    const bool pathExists = boost::filesystem::exists(pluginDir, ec) && !ec;
    const bool directoryExists = pathExists && boost::filesystem::is_directory(pluginDir, ec) && !ec;

    if (!directoryExists)
    {
        LOG(LogLevel::WARNINGS) << "Cannot find plug-in folder " << folder;
        return;
    }

    LOG(LogLevel::PLUGINS) << "Scanning library folder " << pluginDir.string() << " ...";

    try
    {
        const boost::filesystem::directory_iterator end;

        for (boost::filesystem::directory_iterator it(pluginDir); it != end; ++it)
            processPluginFile(it->path());
    }
    catch (const std::exception &e)
    {
        LOG(LogLevel::ERRORS) << "Failed to iterate plug-in folder " << pluginDir.string() << ": " << e.what();
    }
}

void LibraryManager::processPluginFile(const boost::filesystem::path &file)
{
    const std::string filename = file.filename().string();

    LOG(LogLevel::PLUGINS) << "Checking library " << filename << "...";

    try
    {
        if (!isPluginCandidate(file, filename))
            return;

        loadPlugin(file, filename);
    }
    catch (const std::exception &e)
    {
        LOG(LogLevel::ERRORS) << "Error while handling " << filename << ": " << e.what();
    }
}

bool LibraryManager::isPluginCandidate(const boost::filesystem::path &file, const std::string &filename) const
{
    boost::system::error_code statusError;

    const boost::filesystem::file_status status = boost::filesystem::symlink_status(file, statusError);

    if (statusError)
    {
        LOG(LogLevel::PLUGINS) << "Cannot inspect plugin file " << filename << ": " << statusError.message();
        return false;
    }

    const bool isFile = boost::filesystem::is_regular_file(status) || boost::filesystem::is_symlink(status);

    const std::string extension = EXTENSION_LIB;

    const bool matchesName = hasEnding(filename, enumType[CARDS_TYPE] + extension) ||
                             hasEnding(filename, enumType[READERS_TYPE] + extension) ||
                             hasEnding(filename, enumType[UNIFIED_TYPE] + extension);

    if (!isFile || file.extension() != extension || !matchesName)
    {
        LOG(LogLevel::PLUGINS) << "File " << filename << " does not match expected filenames. Skipped.";
        return false;
    }

    return true;
}

void LibraryManager::loadPlugin(const boost::filesystem::path &file,
                                const std::string &filename)
{
    const std::string path = file.string();

    // Same file already loaded by a previous scan: reuse it instead of loading it again.
    const auto alreadyLoaded = registryState().loadedByPath.find(path);
    if (alreadyLoaded != registryState().loadedByPath.end())
    {
        std::shared_ptr<IDynLibrary> library = alreadyLoaded->second.lock();
        if (library)
        {
            registerPlugin(filename, library);
            return;
        }
        registryState().loadedByPath.erase(alreadyLoaded); // Not expected: load it again below.
    }

    /*
     * Load and validate before modifying the active registry.
     * Failing mustn't remove a previously loaded working library.
     */
    std::shared_ptr<IDynLibrary> library(newDynLibrary(path));

    if (!library)
    {
        LOG(LogLevel::PLUGINS_ERROR) << "Failed to load library " << filename;
        return;
    }

    // A valid plugin must expose its libraryname entry point before it can be registered.
    if (findSymbol(library, kLibraryNameEntry) == nullptr)
    {
        LOG(LogLevel::PLUGINS) << "Cannot find library entry point in " << filename << ". Skipped.";
        return;
    }

    registryState().loadedByPath[path] = library;
    registerPlugin(filename, library);

    LOG(LogLevel::PLUGINS) << "Library " << filename << " loaded.";
}

void LibraryManager::registerPlugin(const std::string &filename, const std::shared_ptr<IDynLibrary> &library)
{
    /*
     * Preserve original filename based replacement behavior.
     * Last successfully loaded library with same filename becomes the active library.
     */
    LibraryType type = READERS_TYPE;
    if (hasEnding(filename, enumType[CARDS_TYPE] + EXTENSION_LIB))
        type = CARDS_TYPE;
    else if (hasEnding(filename, enumType[UNIFIED_TYPE] + EXTENSION_LIB))
        type = UNIFIED_TYPE;
    else if (!hasEnding(filename, enumType[READERS_TYPE] + EXTENSION_LIB))
        return; // Not reachable: isPluginCandidate() already checked the filename.

    auto existing = libLoaded_.find(filename);

    if (existing == libLoaded_.end())
    {
        libLoaded_.emplace(filename, library);
        registryState().libraryTypes[filename] = type;
        return;
    }

    // Rescan of the same file: nothing to replace.
    if (existing->second == library)
        return;

    LOG(LogLevel::PLUGINS) << "Replacing previously loaded library " << filename;

    // Keep the replaced library loaded: getFctFromName() may have handed out raw pointers into it.
    if (existing->second &&
        std::find(retiredLibraries_.begin(), retiredLibraries_.end(), existing->second) == retiredLibraries_.end())
        retiredLibraries_.push_back(existing->second);

    existing->second                     = library;
    registryState().libraryTypes[filename] = type;
}

// ----------------------------------------
// Card service
// ----------------------------------------

std::shared_ptr<CardService> LibraryManager::getCardService(std::shared_ptr<Chip> chip, CardServiceType type)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    std::shared_ptr<CardService> result;

    if (libLoaded_.empty())
        scanPlugins();

    // Exported by plugins as: void getCardService(std::shared_ptr<Chip>, std::shared_ptr<CardService> &, CardServiceType)
    using CardServiceFactory = void (*)(std::shared_ptr<Chip>, std::shared_ptr<CardService> &, CardServiceType);

    for (const auto &provider : librariesProviding(libLoaded_, "getCardService"))
    {
        auto factory = toFunctionPointer<CardServiceFactory>(provider.symbol);

        invokePlugin(provider.filename, "getCardService", [&factory, &chip, &result, type]() { factory(chip, result, type); });

        if (result)
            return retainLibrary(result, provider.library);
    }

    LOG(LogLevel::PLUGINS) << "No card service available for the requested chip";

    return result;
}

// ----------------------------------------
// Reader service
// ----------------------------------------

ReaderServicePtr LibraryManager::getReaderService(ReaderUnitPtr reader, ReaderServiceType type)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    ReaderServicePtr result;

    if (libLoaded_.empty())
        scanPlugins();

    // Exported by plugins as: void getReaderService(ReaderUnitPtr, ReaderServicePtr &, ReaderServiceType)
    using ReaderServiceFactory = void (*)(ReaderUnitPtr, ReaderServicePtr &, ReaderServiceType);

    for (const auto &provider : librariesProviding(libLoaded_, "getReaderService"))
    {
        auto factory = toFunctionPointer<ReaderServiceFactory>(provider.symbol);

        invokePlugin(provider.filename, "getReaderService", [&factory, &reader, &result, type]()
                     { factory(reader, result, type); });

        if (result)
            return retainLibrary(result, provider.library);
    }

    LOG(LogLevel::PLUGINS) << "No reader service available for the requested reader";

    return result;
}

// ----------------------------------------
// PKCS#11 connection
// ----------------------------------------

void LibraryManager::setPKCSEnvironment(const std::string &libraryPath, const PKCSProperties &properties)
{
    // Checked first, to leave the environment unchanged on error.
    const auto current = pkcsLibraries_.find(libraryPath);
    if (current != pkcsLibraries_.end())
    {
        if (current->second != properties)
            throw LibLogicalAccessException("The PKCS#11 library is already in use with other properties: " +
                                            libraryPath);
        return;
    }
    for (const auto &library : pkcsLibraries_)
    {
        for (const auto &property : properties)
        {
            const auto used = library.second.find(property.first);
            if (used != library.second.end() && used->second != property.second)
                throw LibLogicalAccessException("The PKCS#11 property " + property.first +
                                                " is already in use with another value by " + library.first);
        }
    }

    for (const auto &property : properties)
    {
        // Keep the variables of the environment, but replace ours: a previous attempt to load a library may
        // have failed because of a wrong value.
        const bool ours = pkcsVariables_.count(property.first) != 0;
        if (!ours && getenv(property.first.c_str()) != nullptr)
            continue;
        if (portable_setenv(property.first.c_str(), property.second.c_str(), 1) != 0)
            LOG(LogLevel::PLUGINS) << "Failed to set environment variable " << property.first;
        else
            pkcsVariables_.insert(property.first);
    }
}

std::shared_ptr<PKCSConnection> LibraryManager::getPKCSConnection(const std::string &libraryPath,
                                                                  const PKCSProperties &properties, size_t slotId,
                                                                  const std::string &password)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);

    if (libLoaded_.empty())
        scanPlugins();

    // Give the same path to the same file. A name without a folder is left to the system, which searches for it.
    std::string path = libraryPath;
    if (boost::filesystem::path(libraryPath).has_parent_path())
    {
        boost::system::error_code error;
        const auto canonical = boost::filesystem::canonical(libraryPath, error);
        if (!error)
            path = canonical.string();
    }

    using PKCSConnectionFactory = void (*)(PKCSConnectionPtr &, const std::string &, size_t, const std::string &);

    for (const auto &provider : librariesProviding(libLoaded_, "getPKCSConnection"))
    {
        auto factory = toFunctionPointer<PKCSConnectionFactory>(provider.symbol);
        PKCSConnectionPtr connection;

        setPKCSEnvironment(path, properties);
        invokePlugin(provider.filename, "getPKCSConnection", [&]() { factory(connection, path, slotId, password); });

        if (connection)
        {
            pkcsLibraries_[path] = properties;
            return retainLibrary(connection, provider.library);
        }
    }

    LOG(LogLevel::ERRORS) << "No plugin provides PKCS#11 connections";
    throw LibLogicalAccessException("Cannot use PKCS#11: the PKCS plugin is missing");
}

}
