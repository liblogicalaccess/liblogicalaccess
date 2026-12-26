/**
 * \file capfile.hpp
 * \brief Java Card package to load in a card.
 */

#ifndef LOGICALACCESS_CAPFILE_HPP
#define LOGICALACCESS_CAPFILE_HPP

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/cards/globalplatform/lla_cards_globalplatform_api.hpp>

#include <string>
#include <vector>

namespace logicalaccess
{
/**
 * \brief A CAP file: a ZIP file with the parts of a Java Card package. All of it is
 * checked when it is opened, before anything is sent to a card.
 *
 * It isn't signed: only load files that you trust.
 */
class LLA_CARDS_GLOBALPLATFORM_API CapFile
{
  public:
    /**
     * \brief Open a CAP file. Throws if it is damaged or not supported.
     */
    static CapFile open(const std::string &path);

    /**
     * \param content The content of the file.
     */
    explicit CapFile(const ByteVector &content);

    const ByteVector &getAID() const
    {
        return aid_;
    }

    /**
     * \brief The version of the package, such as "1.0".
     */
    const std::string &getVersion() const
    {
        return version_;
    }

    /**
     * \brief The AIDs of the applets. Empty for a library.
     */
    const std::vector<ByteVector> &getApplets() const
    {
        return applets_;
    }

    /**
     * \brief The parts that the card needs, in the order of the Java Card specification.
     * The debug information is left out.
     */
    const ByteVector &getLoadData() const
    {
        return loadData_;
    }

  private:
    void readHeader(const ByteVector &component);
    void readApplets(const ByteVector &component);

    ByteVector aid_;
    std::string version_;
    std::vector<ByteVector> applets_;
    ByteVector loadData_;
};
}

#endif /* LOGICALACCESS_CAPFILE_HPP */
