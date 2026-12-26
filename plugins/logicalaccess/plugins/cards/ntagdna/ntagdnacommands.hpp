/**
 * \file ntagdnacommands.hpp
 * \brief Commands of the NTAG DNA tags, in addition to the ones of the DESFire EV2.
 */

#ifndef LOGICALACCESS_NTAGDNACOMMANDS_HPP
#define LOGICALACCESS_NTAGDNACOMMANDS_HPP

#include <cstdint>
#include <vector>

#include <logicalaccess/plugins/cards/desfire/securedynamicmessaging.hpp>

namespace logicalaccess
{
/** \brief The files that the NTAG DNA tags have in factory. */
constexpr unsigned char NTAGDNA_CC_FILE          = 0x01; /**< Capability container. */
constexpr unsigned char NTAGDNA_NDEF_FILE        = 0x02; /**< NDEF message, with SDM. */
constexpr unsigned char NTAGDNA_PROPRIETARY_FILE = 0x03; /**< Protected data. */

class LLA_CARDS_DESFIRE_API NTAGDNACommands : public ICommands
{
  public:
    /**
     * \brief Change the settings of a file, and enable Secure Dynamic Messaging (SDM).
     *
     * SecureDynamicMessaging::createUri() prepares the settings for a URL. To disable SDM, use
     * changeFileSettings() of DESFireEV2Commands.
     * \param fileno The file number.
     * \param comSettings The communication mode. SDM requires that the file is read freely.
     * \param accessRights The access rights.
     * \param sdm The SDM settings.
     */
    virtual void changeFileSettings(unsigned char fileno, EncryptionMode comSettings,
                                    const DESFireAccessRights &accessRights,
                                    const SDMConfiguration &sdm) = 0;

    /**
     * \brief Get how many times a file with SDM was read.
     */
    virtual std::uint32_t getSDMReadCounter(unsigned char fileno) = 0;
};
}

#endif /* LOGICALACCESS_NTAGDNACOMMANDS_HPP */
