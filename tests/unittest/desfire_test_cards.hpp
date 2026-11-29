#pragma once

#include "desfire_test_helpers.hpp"

#include <logicalaccess/plugins/readers/iso7816/commands/desfireev2iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/duoxiso7816commands.hpp>

namespace
{
using namespace logicalaccess;

class EV2AuthenticationCard : public DESFireEV2ISO7816Commands
{
  public:
    explicit EV2AuthenticationCard(ByteVector secret)
        : secret_(std::move(secret)), rndb_(makeRndB()) {}

    ByteVector rnda;
    bool shortChallenge = false;
    int frames = 0;

  protected:
    ISO7816Response transmit_plain(unsigned char, const ByteVector &data,
                                  unsigned char, bool) override
    {
        ++frames;
        if (frames == 1)
        {
            if (shortChallenge)
                return ISO7816Response(ByteVector(1, 0), 0x91, 0xaf);
            return ISO7816Response(AESHelper::AESEncrypt(rndb_, secret_, {}), 0x91, 0xaf);
        }
        if (frames != 2 || data.size() != 32)
            throw std::runtime_error("Unexpected authentication frame");

        ByteVector clear = AESHelper::AESDecrypt(data, secret_, {});
        rnda.assign(clear.begin(), clear.begin() + 16);
        ByteVector rotatedRndb(rndb_);
        std::rotate(rotatedRndb.begin(), rotatedRndb.begin() + 1, rotatedRndb.end());
        if (!std::equal(rotatedRndb.begin(), rotatedRndb.end(), clear.begin() + 16))
            throw std::runtime_error("Invalid card challenge response");
        ByteVector rotatedRnda(rnda);
        std::rotate(rotatedRnda.begin(), rotatedRnda.begin() + 1, rotatedRnda.end());
        ByteVector response = {1, 2, 3, 4};
        response.insert(response.end(), rotatedRnda.begin(), rotatedRnda.end());
        response.resize(32, 0);
        return ISO7816Response(AESHelper::AESEncrypt(response, secret_, {}), 0x91, 0);
    }

  private:
    ByteVector secret_;
    ByteVector rndb_;
};

class EV1NativeCard : public DESFireEV1ISO7816Commands
{
  public:
    explicit EV1NativeCard(ByteVector secret) : secret_(std::move(secret)) {}
    ByteVector rnda;
    int frames = 0;

  protected:
    ISO7816Response transmit_plain(unsigned char, const ByteVector &data,
                                   unsigned char, bool) override
    {
        ++frames;
        if (frames == 1)
        {
            encryptedRndB_ = AESHelper::AESEncrypt(makeRndB(), secret_, {});
            return ISO7816Response(encryptedRndB_, 0x91, 0xaf);
        }
        if (frames != 2 || data.size() != 32)
            throw std::runtime_error("Unexpected EV1 authentication frame");
        const ByteVector clear = AESHelper::AESDecrypt(data, secret_, encryptedRndB_);
        rnda.assign(clear.begin(), clear.begin() + 16);
        ByteVector rotated = makeRndB();
        std::rotate(rotated.begin(), rotated.begin() + 1, rotated.end());
        if (!std::equal(rotated.begin(), rotated.end(), clear.begin() + 16))
            throw std::runtime_error("Invalid EV1 challenge response");
        rotated = rnda;
        std::rotate(rotated.begin(), rotated.begin() + 1, rotated.end());
        const ByteVector iv(data.end() - 16, data.end());
        return ISO7816Response(AESHelper::AESEncrypt(rotated, secret_, iv), 0x91, 0);
    }

  private:
    ByteVector secret_;
    ByteVector encryptedRndB_;
};

class EV1ISOSimulator : public ISO7816ISO7816Commands
{
  public:
    explicit EV1ISOSimulator(ByteVector secret) : secret_(std::move(secret)) {}
    ByteVector rnda;
    int commands = 0;
    bool externalIsPiccMasterKey = false;
    bool internalIsPiccMasterKey = false;

    ByteVector getChallenge(unsigned int length) override
    {
        if (length != 16)
            throw std::runtime_error("Unexpected ISO challenge length");
        ++commands;
        return makeRndB();
    }
    void externalAuthenticate(unsigned char, bool master, unsigned char, const ByteVector &data) override
    {
        ++commands;
        externalIsPiccMasterKey = master;
        if (data.size() != 32)
            throw std::runtime_error("Unexpected ISO authentication frame");
        const auto clear = AESHelper::AESDecrypt(data, secret_, {});
        rnda.assign(clear.begin(), clear.begin() + 16);
        const auto rndb = makeRndB();
        if (!std::equal(rndb.begin(), rndb.end(), clear.begin() + 16))
            throw std::runtime_error("Invalid ISO challenge response");
        iv_.assign(data.end() - 16, data.end());
    }
    ByteVector internalAuthenticate(unsigned char, bool master, unsigned char, const ByteVector &rnd,
                                    unsigned int length) override
    {
        ++commands;
        internalIsPiccMasterKey = master;
        if (length != 32 || rnd.size() != 16)
            throw std::runtime_error("Unexpected ISO internal authentication");
        ByteVector clear = makeRndB();
        clear.insert(clear.end(), rnd.begin(), rnd.end());
        return AESHelper::AESEncrypt(clear, secret_, iv_);
    }

  private:
    ByteVector secret_;
    ByteVector iv_;
};

class EV1ISOCard : public DESFireEV1ISO7816Commands
{
  public:
    explicit EV1ISOCard(ByteVector secret)
        : simulator(std::make_shared<EV1ISOSimulator>(std::move(secret))) {}
    std::shared_ptr<ISO7816Commands> getISO7816Commands() const override { return simulator; }
    std::shared_ptr<EV1ISOSimulator> simulator;
};

class DUOXNonFirstCard : public DUOXISO7816Commands
{
  public:
    explicit DUOXNonFirstCard(ByteVector secret) : secret_(std::move(secret)) {}
    ByteVector rnda;
    int frames = 0;
    bool first = false;
    bool invalidResponse = false;
    ByteVector pcdCap;
    std::uint8_t lastKeyNo = 0;

  protected:
    ISO7816Response transmit_plain(unsigned char, const ByteVector &data,
                                   unsigned char, bool) override
    {
        ++frames;
        if (frames == 1)
        {
            if (!data.empty())
                lastKeyNo = data[0];
            if (first && data.size() >= 2)
                pcdCap.assign(data.begin() + 2, data.end());
            return ISO7816Response(AESHelper::AESEncrypt(makeRndB(), secret_, {}), 0x91, 0xaf);
        }
        if (frames != 2 || data.size() != 32)
            throw std::runtime_error("Unexpected DUOX authentication frame");
        const ByteVector clear = AESHelper::AESDecrypt(data, secret_, {});
        rnda.assign(clear.begin(), clear.begin() + 16);
        ByteVector rotatedRndb = makeRndB();
        std::rotate(rotatedRndb.begin(), rotatedRndb.begin() + 1, rotatedRndb.end());
        if (!std::equal(rotatedRndb.begin(), rotatedRndb.end(), clear.begin() + 16))
            throw std::runtime_error("Invalid DUOX challenge response");
        ByteVector rotatedRnda = rnda;
        std::rotate(rotatedRnda.begin(), rotatedRnda.begin() + 1, rotatedRnda.end());
        if (invalidResponse)
            rotatedRnda[0] ^= 1;
        if (first)
        {
            ByteVector response = {1, 2, 3, 4};
            response.insert(response.end(), rotatedRnda.begin(), rotatedRnda.end());
            response.resize(32, 0);
            std::copy(pcdCap.begin(), pcdCap.end(), response.begin() + 26);
            return ISO7816Response(AESHelper::AESEncrypt(response, secret_, {}), 0x91, 0);
        }
        return ISO7816Response(AESHelper::AESEncrypt(rotatedRnda, secret_, {}), 0x91, 0);
    }

  private:
    ByteVector secret_;
};
} // namespace
