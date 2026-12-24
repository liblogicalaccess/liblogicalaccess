/**
 * \file pluginobjectinfo.hpp
 * \brief Helper for the plugins to list the objects they provide.
 */

#ifndef LOGICALACCESS_PLUGINOBJECTINFO_HPP
#define LOGICALACCESS_PLUGINOBJECTINFO_HPP

#include <cstddef>
#include <cstring>
#include <memory>

#include <logicalaccess/readerproviders/readerunit.hpp>

namespace logicalaccess
{
/**
 * \brief An object provided by a plugin: its name, and the function creating it.
 *
 * LibraryManager calls the function with a pointer to a std::shared_ptr<T>: T must be the
 * base class (Chip, ReaderProvider), never the class of the plugin.
 */
template <typename T>
struct PluginObjectInfo
{
    const char *name;
    void (*factory)(std::shared_ptr<T> *);
};

/**
 * \brief Implements getChipInfoAt() and getReaderInfoAt().
 *
 * \return false if there is no object at this index, or if a parameter is not valid.
 */
template <typename T, std::size_t N>
bool getPluginObjectInfoAt(const PluginObjectInfo<T> (&objects)[N], unsigned int index,
                           char *name, std::size_t namelen, void **getterfct)
{
    if (name == nullptr || getterfct == nullptr || namelen != PLUGINOBJECT_MAXLEN ||
        index >= N)
        return false;

    const std::size_t length = std::strlen(objects[index].name);
    if (length >= namelen)
        return false;

    std::memcpy(name, objects[index].name, length + 1);
    *getterfct = reinterpret_cast<void *>(objects[index].factory);
    return true;
}
}

#endif /* LOGICALACCESS_PLUGINOBJECTINFO_HPP */
