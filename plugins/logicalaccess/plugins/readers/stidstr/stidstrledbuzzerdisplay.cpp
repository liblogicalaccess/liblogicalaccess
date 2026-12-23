/**
 * \file stidstrledbuzzerdisplay.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief STidSTR LED/Buzzer Display.
 */

#include <logicalaccess/plugins/readers/stidstr/stidstrledbuzzerdisplay.hpp>
#include <logicalaccess/plugins/readers/stidstr/readercardadapters/stidstrreadercardadapter.hpp>
#include <logicalaccess/plugins/readers/stidstr/stidstrreaderunitconfiguration.hpp>
#include <logicalaccess/plugins/readers/stidstr/commands/sscpcommands.hpp>

namespace logicalaccess
{
STidSTRLEDBuzzerDisplay::STidSTRLEDBuzzerDisplay()
    : LEDBuzzerDisplay()
{
    d_red_led   = false;
    d_green_led = false;
    d_buzzer    = false;
}

void STidSTRLEDBuzzerDisplay::setGreenLed(bool status)
{
    setGreenLed(status, false);
}

void STidSTRLEDBuzzerDisplay::setRedLed(bool status)
{
    setRedLed(status, false);
}

void STidSTRLEDBuzzerDisplay::setBuzzer(bool status)
{
    if (isSSCPv2())
    {
        setBuzzer(status, false);
        return;
    }
    LOG(LogLevel::WARNINGS) << "Buzzer not implement on STid STR";
    // No buzzer on STid STR, do nothing
}

bool STidSTRLEDBuzzerDisplay::isSSCPv2() const
{
    auto unit = std::dynamic_pointer_cast<STidSTRReaderUnit>(
        getReaderCardAdapter()->getDataTransport()->getReaderUnit());
    return unit &&
           unit->getSTidSTRConfiguration()->getProtocolVersion() == STID_SSCP_V2;
}

void STidSTRLEDBuzzerDisplay::setPort() const
{
    LOG(LogLevel::INFOS) << "Sending LED/Buzzer command for: red{" << d_red_led
                         << "} green{" << d_green_led << "} buzzer{" << d_buzzer
                         << "}...";
    if (isSSCPv2())
    {
        SSCPCommands commands(getSTidSTRReaderCardAdapter());
        const auto color = static_cast<SSCPColor>((d_red_led ? 2 : 0) | (d_green_led ? 1 : 0));
        commands.outputColor(color, 0xFF, d_buzzer ? 0xFF : 0x00);
        return;
    }

    ByteVector data;
    data.push_back(
        static_cast<unsigned char>((d_red_led ? 2 : 0) | (d_green_led ? 1 : 0)));
    data.push_back(0xFF);                     // LED duration
    data.push_back((d_buzzer) ? 0xFF : 0x00); // Buzzer duration

    getSTidSTRReaderCardAdapter()->sendCommand(0x0007, data);
}

void STidSTRLEDBuzzerDisplay::setPort(bool red, bool green, bool buzzer)
{
    d_red_led   = red;
    d_green_led = green;
    d_buzzer    = buzzer;

    setPort();
}

void STidSTRLEDBuzzerDisplay::setRedLed(bool status, bool deferred)
{
    LOG(LogLevel::INFOS) << "Set Red LED {" << status << "} deferred{" << deferred << "}";
    d_red_led = status;

    if (!deferred)
    {
        setPort();
    }
}

void STidSTRLEDBuzzerDisplay::setGreenLed(bool status, bool deferred)
{
    LOG(LogLevel::INFOS) << "Set Green LED {" << status << "} deferred{" << deferred
                         << "}";
    d_green_led = status;

    if (!deferred)
    {
        setPort();
    }
}

void STidSTRLEDBuzzerDisplay::setBuzzer(bool status, bool deferred)
{
    LOG(LogLevel::INFOS) << "Set Buzzer {" << status << "} deferred{" << deferred << "}";
    d_buzzer = status;

    if (!deferred)
    {
        setPort();
    }
}
}