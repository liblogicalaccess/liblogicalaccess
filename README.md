![liblogicalaccess_logo](https://liblogicalaccess.com/images/lla_logo.png)
=============

[Homepage](https://liblogicalaccess.com) |
[API reference](https://liblogicalaccess.com/doc/master/html/index.html) |
[GitHub-Repository](https://github.com/liblogicalaccess/liblogicalaccess) | 
[Download binaries](https://github.com/liblogicalaccess/liblogicalaccess/releases) |
[Issue-Tracker](https://github.com/liblogicalaccess/liblogicalaccess/issues)

LibLogicalAccess is an open source C++ library to use RFID and NFC cards, on Windows and Linux. It reads and
writes the cards used in access control, with the same code whatever the reader is. It is also available for
C#, with a [wrapper](https://github.com/liblogicalaccess/liblogicalaccess-swig).

```cpp
auto provider = LibraryManager::getInstance()->getReaderProvider("PCSC");
auto reader   = provider->createReaderUnit();
reader->connectToReader();
if (reader->waitInsertion(15000) && reader->connect())
{
    auto chip = reader->getSingleChip();
    std::cout << chip->getCardType() << " "
              << BufferHelper::getHex(reader->getNumber(chip)) << std::endl;
}
```

## Documentation

- [Getting started](documentations/getting-started.md): add the library to a project, read and write cards
- [Building](documentations/building.md): requirements, commands and options
- [Key storage](documentations/key-storage.md): keep the keys in a SAM, an HSM (PKCS#11) or a TPM
- [Samples](samples/basic)
- [API reference](https://liblogicalaccess.com/doc/master/html/index.html)

## Supported hardware

**Readers:** PC/SC readers, OSDP, STid (SSCP), Elatec (TWN3, TWN4), Deister, Gunnebo, OK5553, and on Windows RF IDeas and
readers that act as a keyboard.

**Cards:**
- NXP: MIFARE Classic, MIFARE Plus, MIFARE Ultralight, MIFARE DESFire (EV1, EV2 and EV3), MIFARE DUOX,
  MIFARE SAM (AV1, AV2 and AV3), NTAG21x, ICODE
- NXP, on PC/SC readers only: MIFARE Ultralight AES \*, MIFARE DESFire Light \*, NTAG 424 DNA and
  424 DNA TagTamper \*, NTAG X DNA \*
- Aliro credentials of phones \*, on PC/SC readers only, by NFC
- Calypso, on PC/SC readers only: Prime, Light and Basic cards \*, SAM-C1 and SAM-S1 \*
- HID: Prox, Seos
- Others: FeliCa, ISO 15693, ISO 7816, electronic passports, YubiKey, CPS3, TWIC, Topaz, Tag-it, ST25, EM4102,
  EM4135, Indala, my-d, LEGIC Prime, LEGIC Advant, SmartFrame

\* Written from public documents and tested with simulated cards or phones only, not yet with real
ones.

What can be done depends on the card and on the reader. Some only give the identifier of the card.

## Branches

  * Stable branch: master [![Build Status](https://github.com/liblogicalaccess/liblogicalaccess/actions/workflows/build.yml/badge.svg?branch=master)](https://github.com/liblogicalaccess/liblogicalaccess/actions/workflows/build.yml)
  * Development branch: develop [![Build Status](https://github.com/liblogicalaccess/liblogicalaccess/actions/workflows/build.yml/badge.svg?branch=develop)](https://github.com/liblogicalaccess/liblogicalaccess/actions/workflows/build.yml)
  * Features branches: feature-*

## Help and contributions

Report bugs and ask questions in the [issues](https://github.com/liblogicalaccess/liblogicalaccess/issues). Pull
requests are welcome, on the `develop` branch.

The library is distributed under the [LGPL](LICENSE).
