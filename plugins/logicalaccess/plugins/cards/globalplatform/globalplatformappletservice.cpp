/**
 * \file globalplatformappletservice.cpp
 * \brief Applet management service of GlobalPlatform cards.
 */

#include <logicalaccess/plugins/cards/globalplatform/globalplatformappletservice.hpp>

#include <logicalaccess/cards/chip.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <algorithm>

namespace logicalaccess
{
GlobalPlatformAppletService::GlobalPlatformAppletService(std::shared_ptr<Chip> chip)
    : AppletManagementCardService(chip)
{
}

void GlobalPlatformAppletService::setKeys(std::shared_ptr<Key> enc,
                                          std::shared_ptr<Key> mac,
                                          std::shared_ptr<Key> dek, unsigned char version)
{
    GlobalPlatformKeySet keys;
    keys.enc     = std::dynamic_pointer_cast<GlobalPlatformKey>(enc);
    keys.mac     = std::dynamic_pointer_cast<GlobalPlatformKey>(mac);
    keys.dek     = std::dynamic_pointer_cast<GlobalPlatformKey>(dek);
    keys.version = version;
    EXCEPTION_ASSERT_WITH_LOG(keys.enc && keys.mac && keys.dek, LibLogicalAccessException,
                              "Three GlobalPlatform keys are needed.");
    keys_ = keys;
}

void GlobalPlatformAppletService::run(
    const std::function<void(GlobalPlatformCommands &)> &operation)
{
    const auto commands =
        std::dynamic_pointer_cast<GlobalPlatformCommands>(getChip()->getCommands());
    EXCEPTION_ASSERT_WITH_LOG(commands, LibLogicalAccessException,
                              "This reader doesn't have the GlobalPlatform commands.");
    EXCEPTION_ASSERT_WITH_LOG(keys_.enc, LibLogicalAccessException,
                              "The management keys are not set.");
    try
    {
        commands->selectSecurityDomain();
        commands->openSecureChannel(keys_);
        operation(*commands);
    }
    catch (...)
    {
        commands->closeSecureChannel();
        throw;
    }
    commands->closeSecureChannel();
}

std::vector<InstalledApplet> GlobalPlatformAppletService::getApplets()
{
    std::vector<InstalledApplet> applets;
    run(
        [&applets](GlobalPlatformCommands &commands)
        {
            for (const auto &entry : commands.getApplets())
            {
                if (entry.isSecurityDomain())
                    continue;
                InstalledApplet applet;
                applet.aid      = entry.aid;
                applet.isLocked = entry.isLocked();
                applets.push_back(applet);
            }
        });
    return applets;
}

void GlobalPlatformAppletService::install(const AppletInstallation &installation)
{
    const CapFile package(installation.file);
    const auto &available = package.getApplets();
    auto applet           = installation.applet;
    if (applet.empty())
    {
        EXCEPTION_ASSERT_WITH_LOG(
            available.size() == 1, LibLogicalAccessException,
            "The file has " + std::to_string(available.size()) +
                " applets: the AID of the one to install is needed.");
        applet = available.front();
    }
    EXCEPTION_ASSERT_WITH_LOG(
        std::find(available.begin(), available.end(), applet) != available.end(),
        LibLogicalAccessException, "The file doesn't have this applet.");

    GlobalPlatformInstallOptions options;
    options.instance   = installation.instance;
    options.parameters = installation.parameters;
    run(
        [&](GlobalPlatformCommands &commands)
        {
            if (installation.replace)
            {
                const auto packages = commands.getPackages();
                if (std::any_of(packages.begin(), packages.end(),
                                [&package](const GlobalPlatformEntry &entry)
                                { return entry.aid == package.getAID(); }))
                    commands.remove(package.getAID(), true);
            }
            commands.loadPackage(package);
            commands.installApplet(package.getAID(), applet, options);
        });
}

void GlobalPlatformAppletService::remove(const ByteVector &aid)
{
    run(
        [&aid](GlobalPlatformCommands &commands)
        {
            // The option is only for the packages.
            const auto packages  = commands.getPackages();
            const bool isPackage = std::any_of(packages.begin(), packages.end(),
                                               [&aid](const GlobalPlatformEntry &entry)
                                               { return entry.aid == aid; });
            commands.remove(aid, isPackage);
        });
}

void GlobalPlatformAppletService::setLocked(const ByteVector &aid, bool isLocked)
{
    run([&aid, isLocked](GlobalPlatformCommands &commands)
        { commands.setLocked(aid, isLocked); });
}

void GlobalPlatformAppletService::personalize(const ByteVector &aid,
                                              const std::vector<ByteVector> &blocks)
{
    EXCEPTION_ASSERT_WITH_LOG(!aid.empty(), LibLogicalAccessException,
                              "The AID of the applet is needed.");
    run([&](GlobalPlatformCommands &commands) { commands.personalize(aid, blocks); });
}
}
