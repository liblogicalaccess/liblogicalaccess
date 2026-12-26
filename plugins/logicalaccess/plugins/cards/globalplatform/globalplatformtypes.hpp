/**
 * \file globalplatformtypes.hpp
 * \brief What GlobalPlatform cards contain, and the options of the commands.
 */

#ifndef LOGICALACCESS_GLOBALPLATFORMTYPES_HPP
#define LOGICALACCESS_GLOBALPLATFORMTYPES_HPP

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/cards/globalplatform/lla_cards_globalplatform_api.hpp>

#include <string>
#include <vector>

namespace logicalaccess
{
/**
 * \brief The privileges of an applet. Usually none.
 */
enum GlobalPlatformPrivilege : unsigned int
{
    GP_PRIVILEGE_NONE                  = 0x000000,
    GP_PRIVILEGE_SECURITY_DOMAIN       = 0x800000,
    GP_PRIVILEGE_DAP_VERIFICATION      = 0xC00000,
    GP_PRIVILEGE_DELEGATED_MANAGEMENT  = 0xA00000,
    GP_PRIVILEGE_CARD_LOCK             = 0x100000,
    GP_PRIVILEGE_CARD_TERMINATE        = 0x080000,
    GP_PRIVILEGE_CARD_RESET            = 0x040000, /**< Selected when the card starts */
    GP_PRIVILEGE_CVM_MANAGEMENT        = 0x020000,
    GP_PRIVILEGE_MANDATED_DAP          = 0xC10000,
    GP_PRIVILEGE_TRUSTED_PATH          = 0x008000,
    GP_PRIVILEGE_AUTHORIZED_MANAGEMENT = 0x004000,
    GP_PRIVILEGE_TOKEN_MANAGEMENT      = 0x002000,
    GP_PRIVILEGE_GLOBAL_DELETE         = 0x001000,
    GP_PRIVILEGE_GLOBAL_LOCK           = 0x000800,
    GP_PRIVILEGE_GLOBAL_REGISTRY       = 0x000400,
    GP_PRIVILEGE_FINAL_APPLICATION     = 0x000200,
    GP_PRIVILEGE_GLOBAL_SERVICE        = 0x000100
};

/**
 * \brief A secure channel protocol that the card supports.
 */
struct GlobalPlatformProtocol
{
    unsigned char number = 0; /**< 1 for SCP01, 2 for SCP02, 3 for SCP03 */
    unsigned char option = 0; /**< Its "i" parameter */
};

/**
 * \brief What the card says without any key. What it doesn't say is empty.
 */
struct LLA_CARDS_GLOBALPLATFORM_API GlobalPlatformCardInfo
{
    ByteVector securityDomain; /**< The AID of the selected security domain */
    std::string version;       /**< Of the GlobalPlatform specification, such as "2.3" */
    std::vector<GlobalPlatformProtocol> protocols;
    ByteVector issuerIdentificationNumber;
    ByteVector cardImageNumber;
    ByteVector
        productionData; /**< "CPLC": the 42 bytes with the manufacturer and the dates */
    ByteVector chipSerialNumber; /**< The 4 bytes of the production data */
};

struct GlobalPlatformKeyInfo
{
    unsigned char identifier = 0;
    unsigned char version    = 0;
    unsigned char type       = 0; /**< 0x80 for 3DES, 0x88 for AES */
    size_t length            = 0; /**< In bytes */
};

/**
 * \brief A package, or an applet, or a security domain.
 */
struct LLA_CARDS_GLOBALPLATFORM_API GlobalPlatformEntry
{
    ByteVector aid;
    unsigned char state     = 0;
    unsigned int privileges = 0; /**< See GlobalPlatformPrivilege. None for a package */
    ByteVector securityDomain;   /**< That manages it, if the card says it */
    ByteVector package;          /**< Of an applet, if the card says it */
    ByteVector version;          /**< Of a package, if the card says it */
    std::vector<ByteVector> modules; /**< The applets that a package can install */

    bool isSecurityDomain() const
    {
        return (privileges & GP_PRIVILEGE_SECURITY_DOMAIN) != 0;
    }

    /**
     * \brief Whether an applet is locked. It means nothing for a package.
     */
    bool isLocked() const
    {
        return (state & 0x80) != 0;
    }
};

struct GlobalPlatformChannelOptions
{
    /**
     * \brief Encrypt the commands, and not only protect them against changes.
     */
    bool encryptCommands = true;

    /**
     * \brief Ask the card to protect its answers, and to encrypt them, if it can.
     */
    bool protectAnswers = true;
};

/**
 * \brief The authorization of the issuer of the card, for an operation in a security
 * domain that has the "delegated management" privilege. See GlobalPlatformTokenSigner.
 *
 * All the fields except the value are optional. They limit what the token is valid for,
 * and are signed with it: who signs and who sends the operation must set the same ones.
 */
struct LLA_CARDS_GLOBALPLATFORM_API GlobalPlatformToken
{
    /**
     * \brief The token. Without it, the other fields are not sent.
     */
    ByteVector value;

    /**
     * \brief With cardImageNumber, only one card: see
     * GlobalPlatformCommands::getCardInformation(). It must be the security domain that
     * checks the tokens.
     */
    ByteVector issuerIdentificationNumber;
    ByteVector cardImageNumber;

    ByteVector providerIdentifier; /**< Who the token is given to */
    ByteVector number;             /**< Of the token. The receipt of the card has it */
};

/**
 * \brief The hash of a package in its token.
 */
enum class GlobalPlatformHash
{
    SHA1, /**< Only for the old cards that need it: two packages can have the same */
    SHA256
};

struct LLA_CARDS_GLOBALPLATFORM_API GlobalPlatformLoadOptions
{
    /**
     * \brief The security domain of the package. By default, the selected one.
     */
    ByteVector securityDomain;

    /**
     * \brief Parameters for the card, in TLV format. Usually none.
     */
    ByteVector parameters;

    /**
     * \brief Only used if there is a token.
     */
    GlobalPlatformHash hash = GlobalPlatformHash::SHA256;

    GlobalPlatformToken token;
};

struct LLA_CARDS_GLOBALPLATFORM_API GlobalPlatformInstallOptions
{
    /**
     * \brief The AID to select the applet with. By default, the one it has in the
     * package.
     */
    ByteVector instance;

    unsigned int privileges = GP_PRIVILEGE_NONE; /**< See GlobalPlatformPrivilege */

    /**
     * \brief The parameters given to the applet.
     */
    ByteVector parameters;

    /**
     * \brief Other parameters, for the card itself, in TLV format. Usually none.
     */
    ByteVector systemParameters;

    GlobalPlatformToken token; /**< Only for delegated management */
};

/**
 * \brief What the application says to the applet about the data it receives.
 */
enum class GlobalPlatformDataFormat : unsigned char
{
    UNSPECIFIED = 0x00,
    DGI         = 0x08,
    TLV         = 0x10
};
}

#endif /* LOGICALACCESS_GLOBALPLATFORMTYPES_HPP */
