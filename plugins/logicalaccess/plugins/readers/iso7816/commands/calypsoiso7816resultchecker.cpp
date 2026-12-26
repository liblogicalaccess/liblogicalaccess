/**
 * \file calypsoiso7816resultchecker.cpp
 * \brief Result checkers of the Calypso cards and SAMs.
 */

#include <logicalaccess/plugins/readers/iso7816/commands/calypsoiso7816resultchecker.hpp>

namespace logicalaccess
{
CalypsoISO7816ResultChecker::CalypsoISO7816ResultChecker()
{
    AddCheck(0x64, 0x00, "Too many changes in the secure session");
    AddCheck(0x69, 0x00, "The transaction counter is 0: the card is at its end of life");
    AddCheck(0x69, 0x81, "The command doesn't fit this type of file",
             CardException::COMMAND_INCOMPATIBLE);
    AddCheck(0x69, 0x82, "A secure session, another key, or a PIN code is required",
             CardException::SECURITY_STATUS);
    AddCheck(0x69, 0x85, "Access forbidden, or not possible in a secure session");
    AddCheck(0x69, 0x86, "No file is selected", CardException::COMMAND_NOT_ALLOWED);
    AddCheck(0x69, 0x88, "Wrong signature of the reader",
             CardException::AUTHENTICATION_FAILURE);
    AddCheck(0x6A, 0x80, "Wrong data, or overflow of a counter", CardException::WRONG_P1_P2);
    AddCheck(0x6A, 0x83, "Record not found", CardException::NOT_FOUND);
}

CalypsoSAMISO7816ResultChecker::CalypsoSAMISO7816ResultChecker()
{
    AddCheck(0x69, 0x00, "A counter of the SAM is at its limit");
    AddCheck(0x69, 0x85, "The SAM isn't ready for this command, or is locked",
             CardException::SECURITY_STATUS);
    // Not an error for us: CalypsoSAMCommands::digestAuthenticate() returns false.
    RemoveCheck(0x69, 0x88);
    AddCheck(0x6A, 0x83, "The SAM doesn't have this key", CardException::NOT_FOUND);
}
}
