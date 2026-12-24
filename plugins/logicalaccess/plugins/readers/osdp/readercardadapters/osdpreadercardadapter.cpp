/**
 * \file osdpreadercardadapter.cpp
 * \author Adrien J. <adrien-dev@islog.com>
 * \brief OSDP reader card adapter.
 */

#include <logicalaccess/plugins/readers/osdp/readercardadapters/osdpreadercardadapter.hpp>
#include <logicalaccess/bufferhelper.hpp>

#include <chrono>
#include <thread>

namespace logicalaccess
{
namespace
{
const std::chrono::seconds CARD_ANSWER_TIMEOUT(5);

bool isCardAnswer(OSDPChannel &answer) // osdp_PR01SCREP
{
    const ByteVector &data = answer.getData();
    return answer.getCommandsType() == OSDP_XRD && data.size() >= 4 && data[0] == 0x01 &&
           data[1] == 0x02;
}
}

OSDPReaderCardAdapter::OSDPReaderCardAdapter(
    std::shared_ptr<OSDPCommands> command, unsigned char address,
    std::shared_ptr<DESFireISO7816ResultChecker> resultChecker)
    : ISO7816ReaderCardAdapter()
    , m_commands(command)
    , d_resultChecker(resultChecker)
    , m_address(address)
{
}


ByteVector OSDPReaderCardAdapter::sendCommand(const ByteVector &command, long /*timeout*/)
{
    auto result = m_commands->sendTransparentCommand(command);

    if (result->getCommandsType() == OSDP_NAK)
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "NAK: Impossible to send Transparent Content");

    // The answer of the card comes later, with a poll.
    const auto deadline = std::chrono::steady_clock::now() + CARD_ANSWER_TIMEOUT;
    while (!isCardAnswer(*result))
    {
        const ByteVector &event = result->getData();
        const bool cardRemoved  = result->getCommandsType() == OSDP_XRD && event.size() >= 4 &&
                                 event[0] == 0x01 && event[1] == 0x01 && event[3] == 0x00;
        const bool cardError = result->getCommandsType() == OSDP_XRD && event.size() >= 2 &&
                               event[0] == 0x01 && event[1] == 0x00;
        EXCEPTION_ASSERT_WITH_LOG(result->getCommandsType() != OSDP_NAK && !cardRemoved &&
                                      !cardError &&
                                      std::chrono::steady_clock::now() < deadline,
                                  LibLogicalAccessException,
                                  "Impossible to send Transparent Content");
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        result = m_commands->poll();
    }

    ByteVector &data = result->getData();
    ByteVector res(data.begin() + 4, data.end());

    if (res.size() > 0 && d_resultChecker)
    {
        d_resultChecker->CheckResult(res.data(), res.size());
    }
    return res;
}

OSDPReaderCardAdapter::~OSDPReaderCardAdapter()
{
    // Restore Profile 0x00 command
    /*std::shared_ptr<OSDPChannel> result = m_commands->setProfile(0x00);
    if (result->getCommandsType() != OSDPCommandsType::ACK)
            LOG(LogLevel::ERRORS) << "Impossible to restore Profile 0x00";*/
}

std::shared_ptr<OSDPCommands> OSDPReaderCardAdapter::getOSDPCommands() const
{
    return m_commands;
}

unsigned char OSDPReaderCardAdapter::getRS485Address() const
{
    return m_address;
}
}