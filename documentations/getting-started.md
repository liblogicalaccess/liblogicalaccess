# Getting started

This guide shows how to read a card, then how to use its memory. The complete code is in
[samples/basic/basic_guide.cpp](https://github.com/liblogicalaccess/liblogicalaccess/blob/develop/samples/basic/basic_guide.cpp), which is built with the library.
The examples need its includes, and `using namespace logicalaccess;`.

- [Add the library to your project](#add-the-library-to-your-project)
- [How it works](#how-it-works)
- [Read the identifier of a card](#read-the-identifier-of-a-card)
- [Read and write data](#read-and-write-data)
- [Use the commands of a card](#use-the-commands-of-a-card)
- [Access control formats](#access-control-formats)
- [Errors](#errors)
- [Settings and logs](#settings-and-logs)
- [Common problems](#common-problems)

## Add the library to your project

First, [build the package](building.md). Then, in your project, create a `conanfile.txt`:

```ini
[requires]
logicalaccess/3.8.1

[generators]
CMakeDeps
CMakeToolchain

[layout]
cmake_layout
```

And a `CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.23)
project(my_project CXX)

find_package(logicalaccess REQUIRED)

add_executable(my_project main.cpp)
target_link_libraries(my_project PRIVATE logicalaccess::logicalaccess)
```

Then build it:

```shell
conan install . --build=missing
cmake --preset conan-release    # On Windows: cmake --preset conan-default
cmake --build --preset conan-release
```

To run it, the system must find the libraries: use the `conanrun` script that Conan generated, or copy
them next to your program. The [plugins](#settings-and-logs) must be found too.

## How it works

| Class | Role |
|---|---|
| `LibraryManager` | Loads the plugins, and creates the objects that they provide |
| `ReaderProvider` | A technology of readers, such as `PCSC`, `OSDP` or `STidSTR` |
| `ReaderUnit` | A reader |
| `Chip` | The card on the reader |
| `Commands` | The commands of a card, such as `DESFireCommands` |
| `CardService` | A use of the card that doesn't depend on its type, such as `StorageCardService` |
| `Location` | Where the data is on the card |
| `AccessInfo` | The keys and the access rights |
| `Format` | An access control number, such as Wiegand 26 |

The support of each reader and card is in a plugin, loaded at runtime.

## Read the identifier of a card

```cpp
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

    // Use the card here.

    reader->disconnect();
}
reader->disconnectFromReader();
```

`createReaderUnit()` uses all the PC/SC readers. To choose one, take it from
`provider->getReaderList()`.

The identifier is not a proof that the card is genuine: it can be copied. To check a card, authenticate
with a key.

## Read and write data

`StorageCardService` reads and writes the memory of a card. It authenticates, and changes the keys if you
give new ones.

> **Use a test card.** These examples change its keys. If you lose them, the card can't be used anymore.

### Mifare Classic

```cpp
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
```

### DESFire EV1, EV2 and EV3

With new keys, `writeData()` creates the application and the file if they don't exist.

```cpp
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
```

The keys can also stay in a SAM, an HSM or a TPM: see [key storage](key-storage.md).

## Use the commands of a card

For what the services don't do, use the commands. The ones of a DESFire EV1 are in two classes: the
common ones, and the ones that the EV1 added.

```cpp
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
```

### Aliro credential of a phone

```cpp
#include <logicalaccess/plugins/cards/aliro/alirochip.hpp>

AliroReaderIdentity identity; // Your reader. Each identifier has 16 bytes.
identity.groupIdentifier    = groupIdentifier;
identity.groupSubIdentifier = subIdentifier;
identity.privateKey         = std::make_shared<P256Key>(privateKey);

auto aliro = std::dynamic_pointer_cast<AliroChip>(chip)->getAliroCommands();
aliro->selectApplication();
auto credential = aliro->authenticate(identity);

// The phone has this key. You decide if it may enter: here with a list of keys.
bool allowed = isKnown(credential.publicKey);
aliro->finish(allowed ? AliroReaderStatus::UNSECURE : AliroReaderStatus::PUBLIC_KEY_NOT_TRUSTED);
```

- The private key can stay in a PKCS#11 token or in a TPM: see
  [P-256 signatures](key-storage.md#p-256-signatures).
- Keep `credential.persistentKey` as a secret, and give it back in
  `AliroAuthenticationOptions::knownCredentials`: the next transactions are faster.
- Without a list of keys, call `requestDocuments()` before `finish()`, then `verify()` on the document
  with the keys of its issuer, and `isAllowed()`. This needs a standard authentication: set
  `AliroAuthenticationOptions::allowFast` to `false`.
- Monthly and yearly schedules, rules stored in the reader and access extensions are not supported: they
  refuse the access.
- Only NFC is supported, not Bluetooth nor UWB.

### Applets of a JCOP or GlobalPlatform card

Java Card smart cards, such as the ones with NXP JCOP, are never detected: their applets can be anything.
Set the type before the connection, `JCOP` or `GlobalPlatform`:

```cpp
#include <logicalaccess/plugins/cards/globalplatform/globalplatformchip.hpp>
#include <logicalaccess/services/appletmanagement/appletmanagementcardservice.hpp>

readerUnit->setCardType("JCOP");
// ... then connect, and get the chip

auto keys = GlobalPlatformKeySet::getTestKeys(GP_KEY_AES128); // Or your own keys
auto service = std::dynamic_pointer_cast<AppletManagementCardService>(
    chip->getService(CST_APPLET_MANAGEMENT));
service->setKeys(keys.enc, keys.mac, keys.dek);

AppletInstallation installation;
installation.file = capFileContent; // The bytes of the CAP file
service->install(installation);
for (const auto &applet : service->getApplets())
    std::cout << BufferHelper::getHex(applet.aid) << std::endl;
```

> **A few attempts with wrong management keys can block a card for ever.** The library only does one attempt
> for each call, and stops before its own authentication if the card doesn't have the same keys. Only use the
> test keys if the seller of the card says that it has them.

- The card tells which keys it needs: 3DES for the SCP01 and SCP02 protocols, AES for SCP03. `getCardInformation()`
  gives the protocols without any key. The keys can stay in a secure component: see
  [Key storage](key-storage.md#management-keys-of-smart-cards).
- `JCOPChip::getJCOPCommands()->identify()` gives the platform and the patch of a JCOP card. If
  `isInitialized` is false, the card can't be used yet: this needs commands and a key that NXP only gives to
  its customers.
- `GlobalPlatformChip::getGlobalPlatformCommands()` has the other operations: privileges, encrypted
  personalization, change of the management keys.
- No other program can use the card while a secure channel is open. Windows resets the card if nothing is
  sent to it during five seconds: do long computations before, or open the channel again.
- CAP files are not signed: only install the ones that you trust.
- The definitive states of a card (secured, terminated) can't be set. SCP11 is not supported. Only use SCP01
  with old cards that have nothing else: it is deprecated.

#### Delegated management

The issuer of a card can let another company manage its own applets, without giving its management keys. The
company has a security domain with the "delegated management" privilege, and the issuer signs a **token** for
each operation.

The issuer prepares the card once, with its own keys:

```cpp
commands->putTokenKey(tokenKey);     // A P256Key (only its public key is written) or an AES key
commands->putReceiptKey(receiptKey); // Optional, AES
GlobalPlatformInstallOptions options;
options.privileges = GP_PRIVILEGE_DELEGATED_MANAGEMENT;
commands->createSecurityDomain(companyDomain, options);
// Then select this domain, open a secure channel, and give it its own keys with putKeys()
```

It then signs the operations that it accepts, on any computer and without the card:

```cpp
#include <logicalaccess/plugins/cards/globalplatform/globalplatformtoken.hpp>

GlobalPlatformLoadOptions load;
load.token.issuerIdentificationNumber = info.issuerIdentificationNumber; // Optional: for one card
load.token.cardImageNumber = info.cardImageNumber;
load.token.value = GlobalPlatformTokenSigner(tokenKey).signLoad(package, load);
```

The company sends the operation with exactly the same options, in its own security domain:

```cpp
commands->selectSecurityDomain(companyDomain);
commands->openSecureChannel(companyKeys);
auto receipt = commands->loadPackage(package, load);
```

- `installApplet()`, `remove()` and `changeSecurityDomain()` work the same way, each with its own token.
- **A token has no expiry date.** Without the numbers of a card, it is valid for all the cards with the same key.
  Check a package before you sign it.
- A card can answer with a **receipt**. The company sends it to the issuer, that checks it with
  `receipt.verify()`. Keep `receipt.counter` for each card, to refuse an old receipt.
- The keys can stay in a secure component: see
  [Key storage](key-storage.md#management-keys-of-smart-cards). RSA and 3DES tokens are not supported.
- An old card can need `load.hash = GlobalPlatformHash::SHA1`.

## Access control formats

`AccessControlCardService` writes and reads the numbers used by access control systems. This example is for
a Mifare Classic:

```cpp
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
```

Other formats are in `logicalaccess/services/accesscontrol/formats`. `CustomFormat` describes your own,
field by field.

## Errors

Errors are reported with exceptions that inherit from `std::exception`. The ones of the library are
`LibLogicalAccessException`, and `CardException` if the card refused a command.

`waitInsertion()` and `connect()` return `false` if there is no card.

## Settings and logs

The library reads `liblogicalaccess.config`. An [example](https://github.com/liblogicalaccess/liblogicalaccess/blob/develop/liblogicalaccess.config) is at the root of the
repository. All the settings are also in the `Settings` class.

| | Windows | Linux |
|---|---|---|
| Folder of the settings | The one of the library | The current one, then `/etc` |
| `$current` in the settings | The folder of the library | The current folder |
| Default folder of the plugins | The one of the library | The current one |

On Linux, you usually have to tell where the plugins are, in the settings or in your program:

```cpp
#include <logicalaccess/plugins/llacommon/settings.hpp>

// Before anything else.
logicalaccess::Settings::getInstance()->PluginFolders = {"/path/to/the/plugins"};
```

To get logs, set `enabled` to `true` in the `log` section, and `seecommunication` to see what is exchanged
with the card. **These logs can contain keys and personal data**: don't publish them as they are.

## Common problems

**`getReaderProvider()` returns null.** The plugin was not found: check the folders of the plugins. With
`seeplugin`, the logs show where the library looks for them.

**`Can't establish the context for PC/SC service`.** On Linux, install and start `pcscd`. On Windows, the
*Smart Card* service must be running: it may only start once a reader is connected.

**The card is found, but `getService()` returns null.** This service is not available for this card, or for
this reader. Some readers only give the identifier.

**The wrong type of card is detected.** Some cards can't be distinguished without a key. If you know the type,
call `reader->setCardType("DESFireEV1")` before `waitInsertion()`.
