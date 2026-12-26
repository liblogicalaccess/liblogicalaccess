/**
 * \file globalplatformappletservice.hpp
 * \brief Applet management service of GlobalPlatform cards.
 */

#ifndef LOGICALACCESS_GLOBALPLATFORMAPPLETSERVICE_HPP
#define LOGICALACCESS_GLOBALPLATFORMAPPLETSERVICE_HPP

#include <logicalaccess/plugins/cards/globalplatform/globalplatformcommands.hpp>
#include <logicalaccess/services/appletmanagement/appletmanagementcardservice.hpp>

#include <functional>

namespace logicalaccess
{
#define APPLET_MANAGEMENT_GLOBALPLATFORM "GlobalPlatformAppletManagement"

/**
 * \brief Applet management service of GlobalPlatform cards. The keys are
 * GlobalPlatformKey.
 */
class LLA_CARDS_GLOBALPLATFORM_API GlobalPlatformAppletService
    : public AppletManagementCardService
{
  public:
    explicit GlobalPlatformAppletService(std::shared_ptr<Chip> chip);

    std::string getCSType() override
    {
        return APPLET_MANAGEMENT_GLOBALPLATFORM;
    }

    void setKeys(std::shared_ptr<Key> enc, std::shared_ptr<Key> mac,
                 std::shared_ptr<Key> dek, unsigned char version = 0) override;
    std::vector<InstalledApplet> getApplets() override;
    void install(const AppletInstallation &installation) override;
    void remove(const ByteVector &aid) override;
    void setLocked(const ByteVector &aid, bool isLocked) override;
    void personalize(const ByteVector &aid,
                     const std::vector<ByteVector> &blocks) override;

  private:
    /// Do something in a secure channel, always closed at the end.
    void run(const std::function<void(GlobalPlatformCommands &)> &operation);

    GlobalPlatformKeySet keys_;
};
}

#endif /* LOGICALACCESS_GLOBALPLATFORMAPPLETSERVICE_HPP */
