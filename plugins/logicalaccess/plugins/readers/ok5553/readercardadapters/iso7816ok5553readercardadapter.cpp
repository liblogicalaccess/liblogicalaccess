/**
 * \file ok5553readercardadapter.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief OK5553 reader/card adapter.
 */

#include <logicalaccess/plugins/readers/ok5553/readercardadapters/iso7816ok5553readercardadapter.hpp>
#include <logicalaccess/bufferhelper.hpp>

namespace logicalaccess
{
ISO7816OK5553ReaderCardAdapter::ISO7816OK5553ReaderCardAdapter()
    : ISO7816ReaderCardAdapter()
{
    d_prefix = true;
    d_ok5553_reader_card_adapter.reset(new OK5553ReaderCardAdapter());
}

ISO7816OK5553ReaderCardAdapter::~ISO7816OK5553ReaderCardAdapter()
{
}

ISO7816Response ISO7816OK5553ReaderCardAdapter::sendAPDUCommand(
    unsigned char /*cla*/, unsigned char ins, unsigned char /*p1*/, unsigned char /*p2*/,
    unsigned char /*lc*/, const ByteVector &data, unsigned char /*le*/)
{
    ByteVector command;
    command.push_back(ins);
    command.insert(command.end(), data.begin(), data.end());

    return ISO7816Response(ISO7816ReaderCardAdapter::sendCommand(command));
}

ISO7816Response ISO7816OK5553ReaderCardAdapter::sendAPDUCommand(
    unsigned char /*cla*/, unsigned char ins, unsigned char /*p1*/, unsigned char /*p2*/,
    unsigned char /*lc*/, const ByteVector &data)
{
    ByteVector command;
    command.push_back(ins);
    command.insert(command.end(), data.begin(), data.end());

    return ISO7816Response(ISO7816ReaderCardAdapter::sendCommand(command));
}

ISO7816Response ISO7816OK5553ReaderCardAdapter::sendAPDUCommand(
    unsigned char /*cla*/, unsigned char ins, unsigned char /*p1*/, unsigned char /*p2*/,
    const ByteVector &data)
{
    ByteVector command;
    command.push_back(ins);
    command.insert(command.end(), data.begin(), data.end());

    return ISO7816Response(ISO7816ReaderCardAdapter::sendCommand(command));
}

ISO7816Response ISO7816OK5553ReaderCardAdapter::sendAPDUCommand(unsigned char /*cla*/,
                                                           unsigned char ins,
                                                           unsigned char /*p1*/,
                                                           unsigned char /*p2*/,
                                                           unsigned char /*le*/)
{
    ByteVector command;
    command.push_back(ins);

    return ISO7816Response(ISO7816ReaderCardAdapter::sendCommand(command));
}

ISO7816Response ISO7816OK5553ReaderCardAdapter::sendAPDUCommand(
    unsigned char /*cla*/, unsigned char ins, unsigned char /*p1*/, unsigned char /*p2*/,
    unsigned char /*lc*/, unsigned char /*le*/)
{
    ByteVector command;
    command.push_back(ins);

    return ISO7816Response(ISO7816ReaderCardAdapter::sendCommand(command));
}

ISO7816Response ISO7816OK5553ReaderCardAdapter::sendAPDUCommand(unsigned char /*cla*/,
                                                           unsigned char ins,
                                                           unsigned char /*p1*/,
                                                           unsigned char /*p2*/)
{
    ByteVector command;
    command.push_back(ins);
    return ISO7816Response(ISO7816ReaderCardAdapter::sendCommand(command));
}

ByteVector ISO7816OK5553ReaderCardAdapter::adaptCommand(const ByteVector &command)
{
    char tmp[3];
    ByteVector data;
    data.push_back(static_cast<unsigned char>('t'));
    sprintf(tmp, "%.2X", (unsigned int)(command.size() + 1));
    data.push_back(static_cast<unsigned char>(tmp[0]));
    data.push_back(static_cast<unsigned char>(tmp[1]));
    data.push_back('0');
    data.push_back('F');
    if (d_prefix)
    {
        data.push_back('0');
        data.push_back('2');
        d_prefix = !d_prefix;
    }
    else
    {
        data.push_back('0');
        data.push_back('3');
        d_prefix = !d_prefix;
    }
    for (size_t i = 0; i < command.size(); i++)
    {
        sprintf(tmp, "%.2X", command[i]);
        data.push_back(static_cast<unsigned char>(tmp[0]));
        data.push_back(static_cast<unsigned char>(tmp[1]));
    }

    return d_ok5553_reader_card_adapter->adaptCommand(data);
}

ByteVector ISO7816OK5553ReaderCardAdapter::adaptAnswer(const ByteVector &answer)
{
    LOG(LogLevel::COMS) << "Processing response : " << BufferHelper::getHex(answer);
    return answerReverse(handleAnswer(
        d_ok5553_reader_card_adapter->adaptAnswer(OK5553ReaderUnit::asciiToHex(answer))));
}

ByteVector ISO7816OK5553ReaderCardAdapter::answerReverse(const ByteVector &answer)
{
    LOG(LogLevel::COMS) << "Reversing response : " << BufferHelper::getHex(answer);
    ByteVector res;

    // The status comes first, and is alone if the command has no output.
    if (!answer.empty())
    {
        res = ByteVector(answer.begin() + 1, answer.end());
        res.push_back(0x00);
        res.push_back(answer[0]);
    }

    return res;
}

ByteVector ISO7816OK5553ReaderCardAdapter::handleAnswer(const ByteVector &answer)
{
    LOG(LogLevel::COMS) << "Handling response : " << BufferHelper::getHex(answer);
    ByteVector res;

    if (answer.size() > 2)
    {
        if (answer[0] == answer.size() - 1)
        {
            res.insert(res.begin(), answer.begin() + 2, answer.end());
        }
        else
        {
            THROW_EXCEPTION_WITH_LOG(std::invalid_argument,
                                     "The supply answer size is not good.");
        }
    }
    return res;
}
}