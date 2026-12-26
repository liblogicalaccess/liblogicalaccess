/**
 * \file ntag424dnacommands.hpp
 * \brief Commands of the NTAG 424 DNA only.
 */

#ifndef LOGICALACCESS_NTAG424DNACOMMANDS_HPP
#define LOGICALACCESS_NTAG424DNACOMMANDS_HPP

#include <logicalaccess/cards/icommands.hpp>
#include <logicalaccess/plugins/cards/desfire/lla_cards_desfire_api.hpp>

namespace logicalaccess
{
/** \brief The state of the wire of a TagTamper. */
enum class TagTamperState : unsigned char
{
    Closed  = 0x43, /**< The seal is intact. */
    Opened  = 0x4F, /**< The seal is broken. */
    Invalid = 0x49  /**< Not enabled, or not measured. */
};

struct LLA_CARDS_DESFIRE_API TagTamperStatus
{
    TagTamperState permanent; /**< Opened if the wire was once seen opened. */
    TagTamperState current;   /**< The state now. */
};

class LLA_CARDS_DESFIRE_API NTAG424DNACommands : public ICommands
{
  public:
    /**
     * \brief Measure the wire of a NTAG 424 DNA TagTamper.
     *
     * The other NTAG 424 DNA refuse this command.
     */
    virtual TagTamperStatus getTagTamperStatus() = 0;
};
}

#endif /* LOGICALACCESS_NTAG424DNACOMMANDS_HPP */
