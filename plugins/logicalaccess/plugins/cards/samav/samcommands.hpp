/**
 * \file samcommands.hpp
 * \author Adrien J. <adrien.jund@islog.com>
 * \brief SAMCommands commands.
 */

#ifndef LOGICALACCESS_SAMCOMMANDS_HPP
#define LOGICALACCESS_SAMCOMMANDS_HPP

#include <logicalaccess/cards/location.hpp>
#include <logicalaccess/cards/commands.hpp>
#include <logicalaccess/plugins/cards/samav/samkeyentry.hpp>
#include <logicalaccess/plugins/cards/samav/samkucentry.hpp>

namespace logicalaccess
{
#define CMD_SAM "SAM"

typedef struct s_SAMManufactureInformation
{
    unsigned char uniqueserialnumber[7];
    unsigned char productionbatchnumber[5];
    unsigned char dayofproduction;
    unsigned char monthofproduction;
    unsigned char yearofproduction;
    unsigned char globalcryptosettings;
    unsigned char modecompatibility;
} SAMManufactureInformation;

typedef struct s_SAMVersionInformation
{
    unsigned char vendorid;
    unsigned char type;
    unsigned char subtype;
    unsigned char majorversion;
    unsigned char minorversion;
    unsigned char storagesize;
    unsigned char protocoltype;
} SAMVersionInformation;

typedef struct s_SAMVersion
{
    SAMVersionInformation hardware;
    SAMVersionInformation software;
    SAMManufactureInformation manufacture;
} SAMVersion;

/**
 * \brief The operation of SAMCommands::lockUnlock().
 */
enum SAMLockUnlock
{
    Unlock                   = 0x00,
    LockWithoutSpecifyingKey = 0x01,
    LockWithSpecifyingKey    = 0x02,
    SwitchAV2Mode            = 0x03
};

class DESFireKey;

// todo: We removed export macro to fix link issue. need to investigate more.
/**
 * \brief The commands of all the SAM.
 * \tparam T The information of a key entry, for this version of SAM.
 * \tparam S The settings of a key entry (SET), for this version of SAM.
 */
template <typename T, typename S>
class SAMCommands : public Commands
{
  public:
    SAMCommands()
        : Commands(CMD_SAM)
    {
    }
    explicit SAMCommands(std::string ct)
        : Commands(ct)
    {
    }
    virtual SAMVersion getVersion() = 0;
	virtual ByteVector getRandom(unsigned char length) = 0;
	/**
	 * \brief Put the SAM in its low power mode.
	 */
	virtual void sleep() = 0;
    /**
     * \brief End the authentication of the card.
     * \param any Also end the one of the host.
     */
    virtual void killAuthentication(bool any = false) = 0;
    /**
     * \brief Read the settings of a key entry. The keys are not returned.
     */
    virtual std::shared_ptr<SAMKeyEntry<T, S>> getKeyEntry(unsigned char keyno) = 0;
    /**
     * \brief Read a key usage counter.
     * \param keyno The number of the counter.
     */
    virtual std::shared_ptr<SAMKucEntry> getKUCEntry(unsigned char keyno) = 0;
    /**
     * \brief Change a key entry. This needs authenticateHost().
     * \param keyno The key entry.
     * \param keyentry The new keys and settings, with the ones to change, see
     * SAMBasicKeyEntry::setUpdateSettings().
     * \param key The key used by authenticateHost(). It is only used with a SAM AV1.
     */
    virtual void changeKeyEntry(unsigned char keyno,
                                std::shared_ptr<SAMKeyEntry<T, S>> keyentry,
                                std::shared_ptr<DESFireKey> key) = 0;
    /**
     * \brief Change a key usage counter. This needs authenticateHost().
     * \param kucno The number of the counter.
     * \param keyentry The new settings, with the ones to change.
     * \param key The key used by authenticateHost(). It is only used with a SAM AV1.
     */
    virtual void changeKUCEntry(unsigned char kucno,
                                std::shared_ptr<SAMKucEntry> keyentry,
                                std::shared_ptr<DESFireKey> key) = 0;
    /**
     * \brief Authenticate this computer to the SAM, to change its entries.
     * \param key The key.
     * \param keyno The key entry of the SAM with this key.
     */
    virtual void authenticateHost(std::shared_ptr<DESFireKey> key,
                                  unsigned char keyno) = 0;
    /**
     * \brief Get the version of the SAM.
     * \return "SAM_AV1", "SAM_AV2", "SAM_AV3", or "SAM_NONE" if it is unknown.
     */
    virtual std::string getSAMTypeFromSAM()            = 0;
    virtual void disableKeyEntry(unsigned char keyno)  = 0;
    /**
     * \brief Tell the SAM which application of the card is selected, to find its keys.
     * \param aid The application identifier, 3 bytes.
     */
    virtual void selectApplication(ByteVector aid)     = 0;
    /**
     * \brief Read the session key of the card. The settings of the key entry must allow it.
     */
    virtual ByteVector dumpSessionKey()                = 0;
    /**
     * \brief Set the initialization vector of the next operation.
     * \param iv The vector: 8 bytes for DES, 16 for AES.
     */
    virtual void loadInitVector(ByteVector iv)         = 0;
    /**
     * \brief Decrypt data of the card, with the session key.
     * \param data The data, or a part of it.
     * \param islastdata False if other parts follow.
     */
    virtual ByteVector decipherData(ByteVector data, bool islastdata) = 0;
    /**
     * \brief Encrypt data for the card, with the session key.
     * \param data The data, or a part of it.
     * \param islastdata False if other parts follow.
     */
    virtual ByteVector encipherData(ByteVector data, bool islastdata) = 0;
    /**
     * \brief Prepare the change of a key of the card, with keys that are in the SAM.
     * \param info The keys.
     * \param diversifycation Their diversification.
     * \return The data to send to the card.
     */
    virtual ByteVector changeKeyPICC(const ChangeKeyInfo &info,
                                     const ChangeKeyDiversification &diversifycation) = 0;
    /**
     * \brief Lock or unlock the SAM.
     * \param masterKey The key that allows the operation.
     * \param state The operation.
     * \param keyno The key entry of the SAM with masterKey.
     * \param unlockkeyno The key entry that will unlock the SAM, with LockWithSpecifyingKey.
     * \param unlockkeyversion The version of this key.
     * \warning SwitchAV2Mode can't be undone.
     */
    virtual void lockUnlock(std::shared_ptr<DESFireKey> masterKey, SAMLockUnlock state,
                            unsigned char keyno, unsigned char unlockkeyno,
                            unsigned char unlockkeyversion) = 0;
    /**
     * \brief Send a command to the SAM, protected by the session of authenticateHost() if there is one.
     * \param cmd The command, without protection.
     * \param first Whether this is the first part of the command.
     * \param last Whether this is the last part of the command.
     * \param s_mode Whether the parts are protected as a single command.
     * \return The answer, with the status bytes.
     */
    virtual ByteVector transmit(ByteVector cmd, bool first = true, bool last = true, bool s_mode = false) = 0;
};
}

#endif /* LOGICALACCESS_SAMCOMMANDS_HPP */