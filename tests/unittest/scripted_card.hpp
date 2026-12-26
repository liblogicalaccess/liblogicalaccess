#ifndef LOGICALACCESS_TESTS_SCRIPTED_CARD_HPP
#define LOGICALACCESS_TESTS_SCRIPTED_CARD_HPP

#include <gtest/gtest.h>

#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/plugins/cards/iso7816/readercardadapters/iso7816readercardadapter.hpp>

#include <deque>
#include <stdexcept>
#include <string>
#include <utility>

/// A card that expects exact commands, in order, and gives the matching answers.
class ScriptedCard : public logicalaccess::ISO7816ReaderCardAdapter
{
  public:
    ~ScriptedCard() override
    {
        EXPECT_TRUE(exchanges_.empty()) << exchanges_.size() << " command(s) not received";
    }

    /// Both in hexadecimal.
    void expect(const std::string &command, const std::string &answer)
    {
        exchanges_.push_back({command, answer});
    }

    ByteVector sendCommand(const ByteVector &command, long) override
    {
        const std::string received = logicalaccess::BufferHelper::getHex(command);
        if (exchanges_.empty())
        {
            ADD_FAILURE() << "Unexpected command " << received;
            throw std::runtime_error("Unexpected command.");
        }
        const auto exchange = exchanges_.front();
        exchanges_.pop_front();
        EXPECT_EQ(exchange.first, received);
        if (exchange.first != received)
            throw std::runtime_error("Unexpected command.");
        return logicalaccess::BufferHelper::fromHexString(exchange.second);
    }

  private:
    std::deque<std::pair<std::string, std::string>> exchanges_;
};

#endif
