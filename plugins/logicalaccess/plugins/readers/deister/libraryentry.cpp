#include <string>
#include <memory>
#include <logicalaccess/dynlibrary/pluginobjectinfo.hpp>
#include <logicalaccess/readerproviders/readerprovider.hpp>
#include <logicalaccess/plugins/readers/deister/deisterreaderprovider.hpp>

extern "C" {
LLA_READERS_DEISTER_API char *getLibraryName()
{
    return (char *)"Deister";
}

LLA_READERS_DEISTER_API void
getDeisterReader(std::shared_ptr<logicalaccess::ReaderProvider> *rp)
{
    if (rp != nullptr)
    {
        *rp = logicalaccess::DeisterReaderProvider::getSingletonInstance();
    }
}

LLA_READERS_DEISTER_API bool getReaderInfoAt(unsigned int index, char *readername,
                                             size_t readernamelen, void **getterfct)
{
    static const logicalaccess::PluginObjectInfo<logicalaccess::ReaderProvider> objects[] = {
        {READER_DEISTER, &getDeisterReader}};
    return logicalaccess::getPluginObjectInfoAt(objects, index, readername, readernamelen, getterfct);
}
}