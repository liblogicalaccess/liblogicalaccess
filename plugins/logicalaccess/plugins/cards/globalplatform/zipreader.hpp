/**
 * \file zipreader.hpp
 * \brief Reading of small ZIP files.
 */

#ifndef LOGICALACCESS_ZIPREADER_HPP
#define LOGICALACCESS_ZIPREADER_HPP

#include <logicalaccess/lla_fwd.hpp>

#include <functional>
#include <map>
#include <string>

namespace logicalaccess
{
namespace globalplatform
{
/**
 * \brief Get the content of the files of a ZIP file, by name. Throws if it is damaged, or
 * if it uses something that CAP files don't: encryption, several volumes or ZIP64.
 * \param isWanted Called with each name. The other files are not extracted.
 */
std::map<std::string, ByteVector>
readZip(const ByteVector &content,
        const std::function<bool(const std::string &)> &isWanted);
}
}

#endif /* LOGICALACCESS_ZIPREADER_HPP */
