#include <logicalaccess/services/appletmanagement/appletmanagementcardservice.hpp>

namespace logicalaccess
{
AppletManagementCardService::AppletManagementCardService(std::shared_ptr<Chip> chip)
    : CardService(chip, CST_APPLET_MANAGEMENT)
{
}
}
