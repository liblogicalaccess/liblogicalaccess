#ifdef __linux__

#include <dlfcn.h>
#ifndef ANDROID
#include <link.h>
#endif
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <logicalaccess/dynlibrary/posixdynlibrary.hpp>
#include <logicalaccess/myexception.hpp>

namespace logicalaccess
{
namespace
{
/**
 * \brief Whether a symbol found with dlsym() is defined by the library itself.
 *
 * dlsym() also looks into the dependencies of the library: a plugin would provide the
 * functions of the plugins it is linked to. Windows doesn't do it.
 */
bool isDefinedBy(void *handle, void *symbol)
{
#ifndef ANDROID // dlinfo() is not available
    link_map *map = nullptr;
    Dl_info info;
    if (symbol && ::dlinfo(handle, RTLD_DI_LINKMAP, &map) == 0 && map &&
        ::dladdr(symbol, &info) != 0)
        return reinterpret_cast<ElfW(Addr)>(info.dli_fbase) == map->l_addr;
#else
    (void)handle;
    (void)symbol;
#endif
    return true;
}
}

IDynLibrary *newDynLibrary(const std::string &dlName)
{
    return new PosixDynLibrary(dlName);
}

PosixDynLibrary::PosixDynLibrary(const std::string &dlName)
    : _name(dlName)
{
    ::dlerror(); // clear potential old error
    if ((_handle = ::dlopen(dlName.c_str(), RTLD_NOW)) == NULL)
    {
        const char *error = ::dlerror();
        if (error)
        {
            THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "Failed to dlopen() " +
                                                                    dlName + +": " +
                                                                    std::string(error));
        }
        else
            THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, "Failed to dlopen() " +
                                                                    dlName +
                                                                    " for unkown reason");
    }
}

void *PosixDynLibrary::getSymbol(const char *symName)
{
    void *sym;
    const char *err;

    ::dlerror();
    sym = ::dlsym(_handle, symName);
    err = ::dlerror();
    if (err)
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException, err);
    if (!isDefinedBy(_handle, sym))
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Undefined symbol in " + _name + ": " + symName);
    return sym;
}

bool PosixDynLibrary::hasSymbol(const char *name)
{
    void *sym;
    const char *err;

    ::dlerror();
    sym = ::dlsym(_handle, name);
    err = ::dlerror();
    return !err && sym && isDefinedBy(_handle, sym);
}
}
#endif
