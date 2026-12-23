/**
* \file osdplcddisplay.cpp
* \author Maxime C. <maxime@leosac.com>
* \brief OSDP LCD Display.
*/

#include <logicalaccess/plugins/readers/osdp/osdplcddisplay.hpp>

#include <algorithm>

namespace logicalaccess
{
OSDPLCDDisplay::OSDPLCDDisplay()
{
}

void OSDPLCDDisplay::setMessage(std::string message)
{
    LLA_LOG_CTX("OSDP SetMessage");
    clear();

    for (size_t i = 0; i < 2 && i * OSDP_CMD_TEXT_MAX_LEN < message.size(); ++i)
    {
        setMessage(static_cast<unsigned char>(i),
                   message.substr(i * OSDP_CMD_TEXT_MAX_LEN, OSDP_CMD_TEXT_MAX_LEN));
    }
}

void OSDPLCDDisplay::setMessage(unsigned char rowid, std::string message)
{
    ByteVector data;

    data.insert(data.end(), message.begin(), message.end());
    // Make sure we don't overflow the LCD line
    if (data.size() > OSDP_CMD_TEXT_MAX_LEN)
    {
        data = ByteVector(data.begin(), data.begin() + OSDP_CMD_TEXT_MAX_LEN);
    }
    /*else // or underflow it (resulting in potential garbage on screen)
    {
        while (data.size() < OSDP_CMD_TEXT_MAX_LEN)
        {
            data.push_back(' ');
        }
    }*/
    
    s_text_cmd text;
    text.reader = 0; // First reader
    text.controlCode = 0x01; // Permanent text, no wrap
    text.tempTime = 0;
    text.offsetRow = static_cast<uint8_t>(rowid + 1); // From 1
    text.offsetCol = 1;
    text.length = static_cast<unsigned char>(data.size());
    std::copy(data.begin(), data.end(), text.data);

    getOSDPReaderCardAdapter()->getOSDPCommands()->text(text);
}

void OSDPLCDDisplay::clear()
{
    LLA_LOG_CTX("OSDP Clearing LCD screen ");
    // Send "spaces" ?
}
}