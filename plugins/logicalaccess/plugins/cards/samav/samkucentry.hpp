/**
 * \file samkucentry.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief SAM KUC Entry.
 */

#ifndef LOGICALACCESS_SAMKUCENTRY_HPP
#define LOGICALACCESS_SAMKUCENTRY_HPP

#include <cstring>
#include <logicalaccess/key.hpp>
#include <logicalaccess/plugins/cards/samav/lla_cards_samav_api.hpp>

namespace logicalaccess
{
/**
 * \brief What to change in a counter. Each field is a flag: 1 to change, 0 to keep. No other value
 * can be used.
 */
typedef struct s_KucEntryUpdateSettings
{
    char limit;
    char keynockuc;
    char keyvckuc;
    char rfu[5];
} KucEntryUpdateSettings;

/**
 * \brief The content of a key usage counter.
 */
typedef struct s_SAMKUCEntry
{
    /**
     * \brief How many times the keys can be used, as sent by the SAM.
     */
    unsigned char limit[4];
    /**
     * \brief The key entry that is needed to change this counter.
     */
    unsigned char keynockuc;
    /**
     * \brief The version of this key.
     */
    unsigned char keyvckuc;
    /**
     * \brief How many times the keys were used, as sent by the SAM.
     */
    unsigned char curval[4];
} SAMKUCEntryStruct;

/**
 * \brief A key usage counter (KUC) entry of a SAM.
 */
class LLA_CARDS_SAMAV_API SAMKucEntry
{
  public:
    /**
     * \brief Build an empty entry.
     */
    SAMKucEntry()
        : d_updatemask(0)
    {
        memset(&d_kucentry, 0x00, sizeof(SAMKUCEntryStruct));
    }

    /**
     * \brief Build an entry from the structure used by the SAM.
     * \param k The structure.
     */
    explicit SAMKucEntry(const SAMKUCEntryStruct &k)
        : d_updatemask(0)
        , d_kucentry(k)
    {
    }

    unsigned char getUpdateMask() const
    {
        return d_updatemask;
    }
    void setUpdateMask(unsigned char c)
    {
        d_updatemask = c;
    }

    KucEntryUpdateSettings getUpdateSettings();
    void setUpdateSettings(const KucEntryUpdateSettings &t);
	
	static unsigned char getUpdateMask(const KucEntryUpdateSettings &t);

    SAMKUCEntryStruct &getKucEntryStruct()
    {
        return d_kucentry;
    }
    void setKucEntryStruct(const SAMKUCEntryStruct &t)
    {
        d_kucentry = t;
    }

  private:
    unsigned char d_updatemask;

    SAMKUCEntryStruct d_kucentry;
};
}

#endif /* LOGICALACCESS_DESFIREKEY_HPP */