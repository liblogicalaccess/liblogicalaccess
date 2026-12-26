/**
 * \file globalplatformoperations.cpp
 * \brief The operations that need a token with delegated management.
 */

#include <logicalaccess/plugins/cards/globalplatform/globalplatformoperations.hpp>

#include <logicalaccess/bertlv.hpp>
#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/globalplatform/globalplatformdata.hpp>
#include <logicalaccess/plugins/crypto/sha.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

namespace logicalaccess
{
namespace globalplatform
{
namespace
{
constexpr unsigned char CLA_GP      = 0x80;
constexpr unsigned char INS_DELETE  = 0xE4;
constexpr unsigned char INS_INSTALL = 0xE6;

constexpr unsigned short TAG_AID              = 0x4F;
constexpr unsigned short TAG_TOKEN            = 0x9E;
constexpr unsigned short TAG_REFERENCE        = 0xB6;
constexpr unsigned short TAG_APPLET_PARAMETER = 0xC9;

constexpr size_t HEADER_SIZE = 4;

void append(ByteVector &data, const ByteVector &other)
{
    data.insert(data.end(), other.begin(), other.end());
}

/// What limits the use of the token.
ByteVector getReference(const GlobalPlatformToken &token, bool hasToken)
{
    if (!hasToken)
        return {};
    ByteVector content;
    const auto add = [&content](unsigned short tag, const ByteVector &value)
    {
        if (!value.empty())
            append(content, bertlv::encodeTLV(tag, value));
    };
    add(0x42, token.issuerIdentificationNumber);
    add(0x45, token.cardImageNumber);
    add(0x5F20, token.providerIdentifier);
    add(0x93, token.number);
    return content.empty() ? content : bertlv::encodeTLV(TAG_REFERENCE, content);
}

/// The parts of a receipt, one after the other.
class Reader
{
  public:
    Reader(ByteVector::const_iterator begin, ByteVector::const_iterator end)
        : position_(begin)
        , end_(end)
    {
    }

    /// Data with their length. False if they are not complete.
    bool read(ByteVector &value)
    {
        if (position_ == end_)
            return false;
        size_t size = *position_++;
        if (size == 0x81)
        {
            if (position_ == end_)
                return false;
            size = *position_++;
        }
        else if (size > 0x80)
            return false;
        if (size > static_cast<size_t>(end_ - position_))
            return false;
        value.assign(position_, position_ + size);
        position_ += size;
        return true;
    }

    ByteVector getRest() const
    {
        return ByteVector(position_, end_);
    }

  private:
    ByteVector::const_iterator position_;
    ByteVector::const_iterator end_;
};
}

ByteVector getLoadCommand(const CapFile &package,
                          const GlobalPlatformLoadOptions &options, bool hasToken)
{
    ByteVector command = {CLA_GP, INS_INSTALL, 0x02, 0x00};
    appendAID(command, package.getAID());
    if (options.securityDomain.empty())
        command.push_back(0x00); // The selected one
    else
        appendAID(command, options.securityDomain);

    ByteVector hash;
    if (hasToken)
        hash = options.hash == GlobalPlatformHash::SHA1
                   ? openssl::SHA1Hash(package.getLoadData())
                   : openssl::SHA256Hash(package.getLoadData());
    appendWithLength(command, hash);

    auto parameters = options.parameters;
    append(parameters, getReference(options.token, hasToken));
    appendWithLength(command, parameters);
    return command;
}

ByteVector getInstallCommand(const ByteVector &package, const ByteVector &applet,
                             const GlobalPlatformInstallOptions &options, bool hasToken)
{
    EXCEPTION_ASSERT_WITH_LOG(options.privileges <= 0xFFFFFF, LibLogicalAccessException,
                              "Unknown privileges.");
    ByteVector privileges = {static_cast<unsigned char>(options.privileges >> 16),
                             static_cast<unsigned char>(options.privileges >> 8),
                             static_cast<unsigned char>(options.privileges)};
    // Old cards only know the first byte.
    if ((options.privileges & 0xFFFF) == 0)
        privileges.resize(1);
    auto parameters = bertlv::encodeTLV(TAG_APPLET_PARAMETER, options.parameters);
    append(parameters, options.systemParameters);
    append(parameters, getReference(options.token, hasToken));

    ByteVector command = {CLA_GP, INS_INSTALL, 0x0C, 0x00};
    appendAID(command, package);
    appendAID(command, applet);
    appendAID(command, options.instance.empty() ? applet : options.instance);
    appendWithLength(command, privileges);
    appendWithLength(command, parameters);
    return command;
}

ByteVector getRemoveCommand(const ByteVector &aid, bool withApplets,
                            const GlobalPlatformToken &token, bool hasToken)
{
    ByteVector command = {CLA_GP, INS_DELETE, 0x00,
                          static_cast<unsigned char>(withApplets ? 0x80 : 0x00), TAG_AID};
    appendAID(command, aid);
    append(command, getReference(token, hasToken));
    return command;
}

ByteVector getChangeDomainCommand(const ByteVector &aid, const ByteVector &securityDomain,
                                  const GlobalPlatformToken &token, bool hasToken)
{
    ByteVector command = {CLA_GP, INS_INSTALL, 0x10, 0x00};
    appendAID(command, securityDomain);
    command.push_back(0x00);
    appendAID(command, aid);
    command.push_back(0x00);
    appendWithLength(command, getReference(token, hasToken));
    return command;
}

ByteVector getTokenData(const ByteVector &command)
{
    const size_t size = command.size() - HEADER_SIZE;
    ByteVector data   = {command[2], command[3]};
    if (size > 0xFF)
    {
        data.push_back(0x00);
        data.push_back(static_cast<unsigned char>(size >> 8));
    }
    data.push_back(static_cast<unsigned char>(size));
    data.insert(data.end(), command.begin() + HEADER_SIZE, command.end());
    return data;
}

void appendToken(ByteVector &command, const ByteVector &token)
{
    if (command[1] != INS_DELETE)
        appendWithLength(command, token);
    else if (!token.empty())
        append(command, bertlv::encodeTLV(TAG_TOKEN, token));
}

GlobalPlatformReceipt readReceipt(const ByteVector &answer,
                                  const std::vector<ByteVector> &aids)
{
    GlobalPlatformReceipt receipt;
    ByteVector confirmation;
    Reader reader(answer.begin(), answer.end());
    if (answer.empty() || (reader.read(confirmation) && confirmation.empty()))
        return receipt;

    ByteVector signature, counter, cardData;
    Reader content(confirmation.begin(), confirmation.end());
    const bool hasSignature = content.read(signature) && !signature.empty();
    const auto signedData   = content.getRest();
    if (!hasSignature || !content.read(counter) || counter.size() != 2 ||
        !content.read(cardData))
    {
        LOG(LogLevel::WARNINGS)
            << "The operation is done, but the receipt of the card is "
               "malformed: "
            << BufferHelper::getHex(answer);
        return receipt;
    }

    receipt.signature  = signature;
    receipt.counter    = static_cast<unsigned short>(counter[0] << 8 | counter[1]);
    receipt.cardData   = cardData;
    receipt.signedData = signedData;
    for (const auto &aid : aids)
        appendWithLength(receipt.signedData, aid);
    return receipt;
}
}
}
