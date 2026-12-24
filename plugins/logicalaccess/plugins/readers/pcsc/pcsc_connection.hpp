//
// Created by xaqq on 8/3/15.
//

#ifndef LIBLOGICALACCESS_PCSC_CONNECTION_HPP
#define LIBLOGICALACCESS_PCSC_CONNECTION_HPP

#include <logicalaccess/plugins/readers/pcsc/pcscreaderunitconfiguration.hpp>

namespace logicalaccess
{
/**
 * Abstract away a PCSC connection.
 *
 */
class LLA_READERS_PCSC_API PCSCConnection
{
  public:
    /**
     * Establish the PCSC connection
     */
    PCSCConnection(PCSCShareMode mode, unsigned long protocol, SCARDCONTEXT context,
                   const std::string &device);

    /**
     * Disconnects the PCSC connection
     */
    ~PCSCConnection();

    /**
     * Reconnect the PCSC connection.
     *
     * @param action is one the define from the SCard library
     * that control the behaviour of the reconnect. The disposition of the connection is
     * used if it is not positive.
     */
    void reconnect(int action = 0);

    /**
     * Check for a PCSC error in error_flag.
     *
     * Return a string corresponding to the error, or an empty
     * string if no error.
     */
    static std::string strerror(unsigned int error_flag);

    /**
    * Set the action to take on the card in the connected reader on close.
    */
    void setDisposition(DWORD dispo)
    {
        disposition = dispo;
    }

  private:
    /**
     * The handle.
     */
    SCARDHANDLE handle_;

    /**
     * The share mode.
     */
    PCSCShareMode share_mode_;

    /**
     * The protocol.
     */
    DWORD protocol_;

    /**
     * The activated protocol
     */
    DWORD active_protocol_;

    /**
    * Action to take on the card in the connected reader on close.
    */
    DWORD disposition;

    friend class PCSCReaderUnit;
};
}

#endif // LIBLOGICALACCESS_PCSC_CONNECTION_HPP
