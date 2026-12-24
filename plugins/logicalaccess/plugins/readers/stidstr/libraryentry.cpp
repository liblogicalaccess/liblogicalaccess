#include <string>
#include <memory>
#include <logicalaccess/dynlibrary/pluginobjectinfo.hpp>
#include <logicalaccess/readerproviders/readerprovider.hpp>
#include <logicalaccess/plugins/readers/stidstr/stidstrreaderprovider.hpp>

extern "C" {
LLA_READERS_STIDSTR_API char *getLibraryName()
{
    return (char *)"STidSTR";
}

LLA_READERS_STIDSTR_API void
getSTidSTRReader(std::shared_ptr<logicalaccess::ReaderProvider> *rp)
{
    if (rp != nullptr)
    {
        *rp = logicalaccess::STidSTRReaderProvider::getSingletonInstance();
    }
}

LLA_READERS_STIDSTR_API bool getReaderInfoAt(unsigned int index, char *readername,
                                          size_t readernamelen, void **getterfct)
{
    static const logicalaccess::PluginObjectInfo<logicalaccess::ReaderProvider> objects[] = {
        {READER_STIDSTR, &getSTidSTRReader}};
    return logicalaccess::getPluginObjectInfoAt(objects, index, readername, readernamelen, getterfct);
}
}