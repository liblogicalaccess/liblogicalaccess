/**
 * \file basic_guide.cpp
 * \brief The code of documentations/getting-started.md. Keep both in sync.
 */

#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/cards/chip.hpp>
#include <logicalaccess/dynlibrary/librarymanager.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireaccessinfo.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirecommands.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev1commands.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev1location.hpp>
#include <logicalaccess/plugins/cards/mifare/mifareaccessinfo.hpp>
#include <logicalaccess/plugins/cards/mifare/mifarelocation.hpp>
#include <logicalaccess/plugins/llacommon/settings.hpp>
#include <logicalaccess/readerproviders/readerprovider.hpp>
#include <logicalaccess/readerproviders/readerunit.hpp>
#include <logicalaccess/services/accesscontrol/accesscontrolcardservice.hpp>
#include <logicalaccess/services/accesscontrol/formats/wiegand26format.hpp>
#include <logicalaccess/services/storage/storagecardservice.hpp>

#include <cstdlib>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <string>

using namespace logicalaccess;

// Mifare Classic: write to the sector 1, change its keys, and read the data.
void mifareClassic(const std::shared_ptr<Chip> &chip)
{
    auto location    = std::make_shared<MifareLocation>();
    location->sector = 1;
    location->block  = 0;

    // The current keys.
    auto currentKeys = std::make_shared<MifareAccessInfo>();
    currentKeys->keyA->fromString("ff ff ff ff ff ff");
    currentKeys->keyB->fromString("ff ff ff ff ff ff");

    // The new ones: the key A can only read, the key B can also write.
    auto newKeys = std::make_shared<MifareAccessInfo>();
    newKeys->keyA->fromString("a0 a1 a2 a3 a4 a5");
    newKeys->keyB->fromString("b0 b1 b2 b3 b4 b5");
    newKeys->sab.setAReadBWriteConfiguration();

    auto storage =
        std::dynamic_pointer_cast<StorageCardService>(chip->getService(CST_STORAGE));
    const ByteVector data(16, 0x42);
    storage->writeData(location, currentKeys, newKeys, data, CB_DEFAULT);

    const ByteVector read = storage->readData(location, newKeys, data.size(), CB_DEFAULT);
    std::cout << "Data: " << BufferHelper::getHex(read) << std::endl;
}

// DESFire EV1 and later: write to a file, which is created if needed.
void desfireStorage(const std::shared_ptr<Chip> &chip)
{
    auto location           = std::make_shared<DESFireEV1Location>();
    location->aid           = 0x000521;
    location->file          = 0;
    location->securityLevel = CM_ENCRYPT;
    location->useEV1        = true;
    location->cryptoMethod  = DF_KEY_AES;

    // The current keys: the default ones, as nothing is set.
    auto currentKeys = std::make_shared<DESFireAccessInfo>();

    // The keys of the new application.
    auto newKeys = std::make_shared<DESFireAccessInfo>();
    newKeys->masterApplicationKey->fromString(
        "aa aa aa aa aa aa aa aa aa aa aa aa aa aa aa aa");
    newKeys->masterApplicationKey->setKeyType(DF_KEY_AES);
    newKeys->writeKeyno = 1;
    newKeys->writeKey->fromString("11 11 11 11 11 11 11 11 11 11 11 11 11 11 11 11");
    newKeys->writeKey->setKeyType(DF_KEY_AES);
    newKeys->readKeyno = 2;
    newKeys->readKey->fromString("22 22 22 22 22 22 22 22 22 22 22 22 22 22 22 22");
    newKeys->readKey->setKeyType(DF_KEY_AES);

    auto storage =
        std::dynamic_pointer_cast<StorageCardService>(chip->getService(CST_STORAGE));
    const ByteVector data(16, 0x42);
    storage->writeData(location, currentKeys, newKeys, data, CB_DEFAULT);

    const ByteVector read = storage->readData(location, newKeys, data.size(), CB_DEFAULT);
    std::cout << "Data: " << BufferHelper::getHex(read) << std::endl;
}

// DESFire EV1 and later: the commands of the card. This only reads.
void desfireCommands(const std::shared_ptr<Chip> &chip)
{
    // The commands of the first DESFire, and the ones added by the EV1.
    auto commands    = std::dynamic_pointer_cast<DESFireCommands>(chip->getCommands());
    auto ev1Commands = std::dynamic_pointer_cast<DESFireEV1Commands>(chip->getCommands());
    if (!commands || !ev1Commands)
        throw std::runtime_error("Not a DESFire EV1 card, or a later one");

    std::cout << "Free memory: " << ev1Commands->getFreeMem() << " bytes" << std::endl;

    // The application 0 is the card itself.
    commands->selectApplication(0);
    for (const auto aid : commands->getApplicationIDs())
        std::cout << "Application " << aid << std::endl;
}

// Write a Wiegand 26 number to a Mifare Classic card, and read it.
void accessControl(const std::shared_ptr<Chip> &chip)
{
    auto location    = std::make_shared<MifareLocation>();
    location->sector = 2;
    location->block  = 0;

    auto keys = std::make_shared<MifareAccessInfo>();
    keys->keyA->fromString("ff ff ff ff ff ff");
    keys->keyB->fromString("ff ff ff ff ff ff");

    auto format = std::make_shared<Wiegand26Format>();
    format->setFacilityCode(50);
    format->setUid(1000);

    auto service = std::dynamic_pointer_cast<AccessControlCardService>(
        chip->getService(CST_ACCESS_CONTROL));
    // Without new keys, the current ones are kept.
    service->writeFormat(format, location, keys, nullptr);

    auto read = std::dynamic_pointer_cast<Wiegand26Format>(
        service->readFormat(std::make_shared<Wiegand26Format>(), location, keys));
    if (read)
        std::cout << "Facility code " << int(read->getFacilityCode()) << ", number "
                  << read->getUid() << std::endl;
}

int main(int argc, char **argv)
{
    const std::map<std::string, std::function<void(const std::shared_ptr<Chip> &)>> examples = {
        {"mifare-classic", mifareClassic},
        {"desfire-storage", desfireStorage},
        {"desfire-commands", desfireCommands},
        {"access-control", accessControl}};
    const auto example = examples.find(argc > 1 ? argv[1] : "");
    if (argc > 1 && example == examples.end())
    {
        std::cerr << "Usage: basic_guide [example] [plugins folder]\n"
                     "These examples change the card: mifare-classic, desfire-storage, "
                     "access-control.\n"
                     "This one doesn't: desfire-commands."
                  << std::endl;
        return EXIT_FAILURE;
    }

    try
    {
        // Only needed if the plugins are not where the library looks for them.
        if (argc > 2)
            Settings::getInstance()->PluginFolders = {argv[2]};

        auto provider = LibraryManager::getInstance()->getReaderProvider("PCSC");
        if (!provider)
            throw std::runtime_error("The PC/SC plugin was not found");

        // Uses all the PC/SC readers.
        auto reader = provider->createReaderUnit();
        if (!reader->connectToReader())
            throw std::runtime_error("Cannot connect to the reader");

        std::cout << "Waiting 15 seconds for a card..." << std::endl;
        if (reader->waitInsertion(15000) && reader->connect())
        {
            auto chip = reader->getSingleChip();
            std::cout << "Card type: " << chip->getCardType() << std::endl;
            std::cout << "Identifier: " << BufferHelper::getHex(reader->getNumber(chip))
                      << std::endl;

            if (example != examples.end())
                example->second(chip);

            reader->disconnect();
        }
        reader->disconnectFromReader();
    }
    catch (const std::exception &e)
    {
        std::cerr << "Error: " << e.what() << std::endl;
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
