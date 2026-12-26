/**
 * \file calypsosamkeystorage.hpp
 * \brief Key storage type for keys stored in a Calypso SAM.
 */

#ifndef LOGICALACCESS_CALYPSOSAMKEYSTORAGE_HPP
#define LOGICALACCESS_CALYPSOSAMKEYSTORAGE_HPP

#include <logicalaccess/cards/keystorage.hpp>

namespace logicalaccess
{
/**
 * \brief Keys stored in a Calypso SAM.
 *
 * It holds no key, only which SAM to use. The card normally tells which key of the SAM to use,
 * when a secure session opens: its type (KIF) and its version (KVC).
 */
class LLA_CORE_API CalypsoSAMKeyStorage : public KeyStorage
{
  public:
    KeyStorageType getType() const override
    {
        return KST_CALYPSO_SAM;
    }

    bool needsContext() const override
    {
        return true;
    }

    /**
     * \brief The name of the CalypsoSAMKeyStorageContext to use. Empty by default.
     */
    std::string getContextName() const override
    {
        return contextName_;
    }

    void setContextName(const std::string &contextName)
    {
        contextName_ = contextName;
    }

    /**
     * \brief The type of the key (KIF), or 0 (default) to use the one that the card tells.
     *
     * It is required for the cards that don't tell it, such as Calypso Prime revisions 1
     * and 2. A session with a card that tells another one is refused.
     */
    unsigned char getKIF() const
    {
        return kif_;
    }

    void setKIF(unsigned char kif)
    {
        kif_ = kif;
    }

    /**
     * \brief The version of the key (KVC), or 0 (default) to use the one that the card tells.
     *
     * It is required for Calypso Prime revision 1. A session with a card that tells another
     * one is refused.
     */
    unsigned char getKVC() const
    {
        return kvc_;
    }

    void setKVC(unsigned char kvc)
    {
        kvc_ = kvc;
    }

    void serialize(boost::property_tree::ptree &parentNode) override;

    void unSerialize(boost::property_tree::ptree &node) override;

    std::string getDefaultXmlNodeName() const override
    {
        return "CalypsoSAMKeyStorage";
    }

  private:
    std::string contextName_;
    unsigned char kif_ = 0;
    unsigned char kvc_ = 0;
};
}

#endif /* LOGICALACCESS_CALYPSOSAMKEYSTORAGE_HPP */
