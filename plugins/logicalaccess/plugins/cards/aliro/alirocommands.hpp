/**
 * \file alirocommands.hpp
 * \brief Aliro commands.
 */

#ifndef LOGICALACCESS_ALIROCOMMANDS_HPP
#define LOGICALACCESS_ALIROCOMMANDS_HPP

#include <logicalaccess/cards/commands.hpp>
#include <logicalaccess/plugins/cards/aliro/alirodocument.hpp>
#include <logicalaccess/plugins/cards/aliro/alirotypes.hpp>

namespace logicalaccess
{
#define CMD_ALIRO "Aliro"

/**
 * \brief The commands of an Aliro transaction, in this order: selectApplication(),
 * authenticate(), then the mailbox, then the documents, and finish().
 *
 * After an error the phone is told and the transaction is over: it starts again with
 * selectApplication().
 */
class LLA_CARDS_ALIRO_API AliroCommands : public Commands
{
  public:
    explicit AliroCommands(std::string ct)
        : Commands(ct)
    {
    }

    AliroCommands()
        : Commands(CMD_ALIRO)
    {
    }

    /**
     * \brief Start a transaction. Throws a CardException if the phone has no Aliro.
     */
    virtual AliroApplication selectApplication() = 0;

    /**
     * \brief Authenticate the reader and the credential of the phone.
     */
    virtual AliroCredential
    authenticate(const AliroReaderIdentity &identity,
                 const AliroAuthenticationOptions &options = AliroAuthenticationOptions()) = 0;

    /**
     * \brief Read a part of the mailbox of the credential.
     */
    virtual ByteVector readMailbox(unsigned short offset, unsigned short length) = 0;

    /**
     * \brief Write a part of the mailbox of the credential.
     */
    virtual void writeMailbox(unsigned short offset, const ByteVector &data) = 0;

    /**
     * \brief Request a document, that must then be verified. Only after a standard
     * authentication: see AliroAuthenticationOptions::allowFast.
     * \param type ALIRO_ACCESS_DOCUMENT or ALIRO_REVOCATION_DOCUMENT.
     * \param elements The names of the elements to get, such as "floor1".
     */
    virtual std::vector<AliroDocument>
    requestDocuments(const std::string &type, const std::vector<std::string> &elements) = 0;

    /**
     * \brief End the transaction, and tell the phone what the reader did.
     */
    virtual void finish(AliroReaderStatus status) = 0;
};
}

#endif /* LOGICALACCESS_ALIROCOMMANDS_HPP */
