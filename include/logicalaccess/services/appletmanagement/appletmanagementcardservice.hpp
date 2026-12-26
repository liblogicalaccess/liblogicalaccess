/**
 * \file appletmanagementcardservice.hpp
 * \brief Service to manage the applets of a smart card.
 */

#ifndef LOGICALACCESS_APPLETMANAGEMENTCARDSERVICE_HPP
#define LOGICALACCESS_APPLETMANAGEMENTCARDSERVICE_HPP

#include <logicalaccess/key.hpp>
#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/services/cardservice.hpp>

#include <vector>

namespace logicalaccess
{
struct LLA_CORE_API InstalledApplet
{
    ByteVector aid;
    bool isLocked = false;
};

struct LLA_CORE_API AppletInstallation
{
    /**
     * \brief The content of the file with the applet: a CAP file for Java Card. It is
     * checked before anything is sent to the card.
     */
    ByteVector file;

    ByteVector applet;   /**< Its AID in the file. Only needed if the file has several */
    ByteVector instance; /**< The AID to select it with. By default, the same */
    ByteVector parameters; /**< Given to the applet */

    /**
     * \brief Delete the package first if the card already has it, with its applets and
     * all their data. Otherwise, the card refuses the installation.
     */
    bool replace = false;
};

/**
 * \brief The usual operations on the applets of a smart card. Each one opens a secure
 * channel with the management keys, and closes it at the end.
 *
 * A card can be blocked for ever after a few attempts with wrong keys. There is only one
 * attempt for each operation.
 */
class LLA_CORE_API AppletManagementCardService : public CardService
{
  public:
    explicit AppletManagementCardService(std::shared_ptr<Chip> chip);

    /**
     * \brief Set the management keys. They must have the type that the card expects.
     * \param version The version of the keys, or 0 for the first ones that the card has.
     */
    virtual void setKeys(std::shared_ptr<Key> enc, std::shared_ptr<Key> mac,
                         std::shared_ptr<Key> dek, unsigned char version = 0) = 0;

    virtual std::vector<InstalledApplet> getApplets() = 0;

    /**
     * \brief Load a file and install one of its applets.
     *
     * If the installation of the applet fails, its package stays in the card.
     */
    virtual void install(const AppletInstallation &installation) = 0;

    /**
     * \brief Delete an applet, or a package with its applets. This can't be undone.
     */
    virtual void remove(const ByteVector &aid) = 0;

    /**
     * \brief Lock an applet, so that it can't be selected, or unlock it.
     */
    virtual void setLocked(const ByteVector &aid, bool isLocked) = 0;

    /**
     * \brief Send data to an applet that is made to be personalized this way.
     * \param blocks Each one is sent in a command.
     */
    virtual void personalize(const ByteVector &aid,
                             const std::vector<ByteVector> &blocks) = 0;
};
}

#endif /* LOGICALACCESS_APPLETMANAGEMENTCARDSERVICE_HPP */
