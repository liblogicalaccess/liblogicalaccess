/**
 * \file jcopcommands.hpp
 * \brief Commands that only JCOP cards have.
 */

#ifndef LOGICALACCESS_JCOPCOMMANDS_HPP
#define LOGICALACCESS_JCOPCOMMANDS_HPP

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/cards/globalplatform/lla_cards_globalplatform_api.hpp>

#include <string>

namespace logicalaccess
{
/**
 * \brief The identification of a JCOP card. What it doesn't say is empty.
 */
struct LLA_CARDS_GLOBALPLATFORM_API JCOPIdentification
{
    /**
     * \brief The platform: "J3R" for a contactless JCOP 4, then the configuration. Some
     * JCOP 4.5 cards give bytes that are not a text: see platformBuild.
     */
    std::string platform;
    ByteVector platformBuild;
    ByteVector patch;
    ByteVector configuration;
    ByteVector rom;

    /**
     * \brief Whether the card is initialized. Otherwise, it can't be used yet: this needs
     * a key and commands that NXP only gives to its customers.
     */
    bool isInitialized = true;

    ByteVector data; /**< The whole answer of the card */

    /**
     * \brief Read the answer of JCOP 4 and later.
     */
    static JCOPIdentification fromData(const ByteVector &data);

    /**
     * \brief Read the answer of JCOP 3 and before.
     */
    static JCOPIdentification fromOldData(const ByteVector &data);
};

class LLA_CARDS_GLOBALPLATFORM_API JCOPCommands
{
  public:
    virtual ~JCOPCommands() = default;

    /**
     * \brief Identify the card. No key is needed, but the secure channel must be closed.
     */
    virtual JCOPIdentification identify() = 0;
};
}

#endif /* LOGICALACCESS_JCOPCOMMANDS_HPP */
