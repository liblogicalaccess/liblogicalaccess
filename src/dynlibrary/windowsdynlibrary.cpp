#include <boost/asio.hpp>
#include <logicalaccess/dynlibrary/windowsdynlibrary.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/readerproviders/readerunit.hpp>

namespace logicalaccess
{
#ifndef __unix__
IDynLibrary *newDynLibrary(const std::string &dlName)
{
    return new WindowsDynLibrary(dlName);
}

WindowsDynLibrary::WindowsDynLibrary(const std::string &dlName)
    : _name(dlName)
{
    if ((_handle = ::LoadLibrary(dlName.c_str())) == nullptr)
    {
        const DWORD error = ::GetLastError(); // Before logging, which may change it
        LOG(LogLevel::PLUGINS_ERROR) << "Cannot load library " << dlName << ".";
        throw EXCEPTION(LibLogicalAccessException, _getErrorMess(error));
    }
}

WindowsDynLibrary::~WindowsDynLibrary()
{
    ::FreeLibrary(_handle);
}

void *WindowsDynLibrary::getSymbol(const char *symName)
{
    void *sym = ::GetProcAddress(_handle, symName);
    if (!sym)
    {
        const DWORD error = ::GetLastError(); // Before logging, which may change it
        LOG(LogLevel::PLUGINS_ERROR) << "Cannot get symbol " << symName << " on library "
                                     << _name << ".";
        throw EXCEPTION(LibLogicalAccessException, _getErrorMess(error));
    }
    return sym;
}

bool WindowsDynLibrary::hasSymbol(const char *name)
{
    void *sym = ::GetProcAddress(_handle, name);
    if (!sym)
    {
        return false;
    }
    return true;
}

#endif
}