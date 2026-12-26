/**
 * \file ntagdnanfctag4cardservice.cpp
 * \brief NFC Tag type 4 card service of the NTAG DNA.
 */

#include <logicalaccess/plugins/cards/ntagdna/ntagdnanfctag4cardservice.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
NTAGDNANFCTag4CardService::NTAGDNANFCTag4CardService(std::shared_ptr<Chip> chip)
    : ISO7816NFCTag4CardService(chip)
    , d_applicationKey(DESFireCrypto::getDefaultKey(DF_KEY_AES))
{
}

std::shared_ptr<NTAGDNAChip> NTAGDNANFCTag4CardService::getNTAGDNAChip() const
{
    const auto chip = std::dynamic_pointer_cast<NTAGDNAChip>(getChip());
    EXCEPTION_ASSERT_WITH_LOG(chip, LibLogicalAccessException, "The chip must be a NTAG DNA.");
    return chip;
}

std::shared_ptr<ISO7816Commands> NTAGDNANFCTag4CardService::getISO7816Commands() const
{
    return getNTAGDNAChip()->getDESFireEV1Commands()->getISO7816Commands();
}

void NTAGDNANFCTag4CardService::selectApplication() const
{
    // Not with the ISO command only: it also ends the authentication.
    getNTAGDNAChip()->getDESFireCommands()->selectApplication(DESFIRE_FIXED_APPLICATION_AID);
}

std::shared_ptr<NdefMessage> NTAGDNANFCTag4CardService::readNDEF()
{
    selectApplication();
    return readNDEFFile();
}

void NTAGDNANFCTag4CardService::writeNDEF(std::shared_ptr<NdefMessage> records)
{
    selectApplication();
    writeNDEFFile(records);
}

void NTAGDNANFCTag4CardService::eraseNDEF()
{
    selectApplication();
    writeNDEFFile(ByteVector());
}

void NTAGDNANFCTag4CardService::writeSDM(const std::string &baseUri,
                                         const SDMUriParameters &parameters,
                                         TaskAccessRights writeKey)
{
    const SDMUri sdm   = SecureDynamicMessaging::createUri(baseUri, parameters);
    const auto message = std::make_shared<NdefMessage>();
    message->addUriRecord(sdm.uri, NO_PREFIX);
    // A longer URI has a record header of another length, so the offsets would be wrong.
    EXCEPTION_ASSERT_WITH_LOG(sdm.uri.size() < 0xFF, LibLogicalAccessException,
                              "The URL is too long.");
    writeNDEF(message);

    const auto chip = getNTAGDNAChip();
    chip->getDESFireCommands()->authenticate(0, d_applicationKey);
    const DESFireAccessRights rights = {AR_FREE, writeKey, writeKey, AR_KEY0};
    chip->getNTAGDNACommands()->changeFileSettings(NTAGDNA_NDEF_FILE, CM_PLAIN, rights,
                                                   sdm.configuration);
}
}
