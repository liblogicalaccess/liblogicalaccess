/**
 * \file desfireev3nfctag4cardservice.cpp
 * \author Maxime C. <adrien-dev@leosac.com>
 * \brief DESFire EV3 NFC Tag type 4 CardService.
 */

#include <logicalaccess/plugins/cards/desfire/desfireev3nfctag4cardservice.hpp>
#include <logicalaccess/plugins/cards/desfire/securedynamicmessaging.hpp>

namespace logicalaccess
{
void DESFireEV3NFCTag4CardService::writeSDM(const std::string& baseUri)
{
    createNFCApplication(0x000001);
    writeSDMFile(baseUri);
}

void DESFireEV3NFCTag4CardService::createNDEFFile(const DESFireAccessRights& dar, unsigned short isoFIDNDEFFile,
                                                  unsigned short NDEFFileSize)
{
    auto df3cmd = std::dynamic_pointer_cast<DESFireEV3Commands>(getChip()->getCommands());
    df3cmd->createStdDataFile(0x02, CM_PLAIN, dar, NDEFFileSize, isoFIDNDEFFile, false, true);
}
    
void DESFireEV3NFCTag4CardService::writeSDMFile(const std::string& baseUri,
                                            const std::string& paramVcuid,
                                            const std::string& paramPicc,
                                            const std::string& paramReadCtr,
                                            const std::string& paramMAC,
                                            unsigned short isoFIDNDEFFile)
{
    SDMUriParameters parameters;
    parameters.uid         = paramVcuid;
    parameters.piccData    = paramPicc;
    parameters.readCounter = paramReadCtr;
    parameters.mac         = paramMAC;
    const SDMUri sdm = SecureDynamicMessaging::createUri(baseUri, parameters);
    const SDMConfiguration &config = sdm.configuration;

    auto ndefmsg = std::make_shared<NdefMessage>();
    ndefmsg->addUriRecord(sdm.uri, NO_PREFIX);

    auto dfcmd = getDESFireEV3Chip()->getDESFireCommands();
    auto df3cmd = getDESFireEV3Chip()->getDESFireEV3Commands();

    logicalaccess::DESFireAccessRights dar;
    dar.changeAccess       = AR_KEY0;
    dar.readAccess         = AR_FREE;
    dar.readAndWriteAccess = AR_KEY0;
    dar.writeAccess        = AR_KEY0;

    logicalaccess::DESFireAccessRights sdmar;
    sdmar.readAccess         = config.metaReadKey;
    sdmar.writeAccess        = config.fileReadKey;
    sdmar.readAndWriteAccess = config.signatureKey; // RFU
    sdmar.changeAccess       = config.counterReadKey;

    writeNDEFFile(ndefmsg, isoFIDNDEFFile);
    dfcmd->authenticate(0, d_app_new_key ? d_app_new_key : d_app_empty_key);
    df3cmd->changeFileSettings(2, CM_PLAIN, {dar}, true, 0, config.mirrorUID,
                               config.mirrorReadCounter, false, false, true, sdmar,
                               config.uidOffset, config.readCounterOffset,
                               config.piccDataOffset, config.macInputOffset, 0, 0,
                               config.macOffset, 0);
}
}