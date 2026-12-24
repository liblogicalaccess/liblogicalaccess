#include <string>
#include <memory>
#include <logicalaccess/dynlibrary/pluginobjectinfo.hpp>
#include <logicalaccess/readerproviders/readerprovider.hpp>
#include <logicalaccess/plugins/readers/elatec/elatecreaderprovider.hpp>

extern "C" {
LLA_READERS_ELATEC_API char *getLibraryName()
{
    return (char *)"Elatec";
}

LLA_READERS_ELATEC_API void
getElatecReader(std::shared_ptr<logicalaccess::ReaderProvider> *rp)
{
    if (rp != nullptr)
    {
        *rp = logicalaccess::ElatecReaderProvider::getSingletonInstance();
    }
}

LLA_READERS_ELATEC_API bool getReaderInfoAt(unsigned int index, char *readername,
                                            size_t readernamelen, void **getterfct)
{
    static const logicalaccess::PluginObjectInfo<logicalaccess::ReaderProvider> objects[] = {
        {READER_ELATEC, &getElatecReader}};
    return logicalaccess::getPluginObjectInfoAt(objects, index, readername, readernamelen, getterfct);
}
}