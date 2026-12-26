/**
 * \file calypsoiso7816commands.cpp
 * \brief Calypso ISO7816 commands.
 */

#include <logicalaccess/plugins/readers/iso7816/commands/calypsoiso7816commands.hpp>

#include <logicalaccess/cards/keystoragecontext.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsochip.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsosamchip.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/readers/iso7816/calypsosamkeystoragecontext.hpp>

#include <algorithm>

namespace logicalaccess
{
namespace
{
constexpr unsigned char CLA_ISO    = 0x00;
constexpr unsigned char CLA_LEGACY = 0x94;

constexpr unsigned char INS_INVALIDATE        = 0x04;
constexpr unsigned char INS_DECREASE          = 0x30;
constexpr unsigned char INS_INCREASE          = 0x32;
constexpr unsigned char INS_DECREASE_MULTIPLE = 0x38;
constexpr unsigned char INS_INCREASE_MULTIPLE = 0x3A;
constexpr unsigned char INS_REHABILITATE      = 0x44;
constexpr unsigned char INS_GET_CHALLENGE     = 0x84;
constexpr unsigned char INS_OPEN_SESSION      = 0x8A;
constexpr unsigned char INS_CLOSE_SESSION     = 0x8E;
constexpr unsigned char INS_SELECT            = 0xA4;
constexpr unsigned char INS_READ_BINARY       = 0xB0;
constexpr unsigned char INS_READ_RECORDS      = 0xB2;
constexpr unsigned char INS_GET_RESPONSE      = 0xC0;
constexpr unsigned char INS_GET_DATA          = 0xCA;
constexpr unsigned char INS_WRITE_RECORD      = 0xD2;
constexpr unsigned char INS_UPDATE_BINARY     = 0xD6;
constexpr unsigned char INS_UPDATE_RECORD     = 0xDC;
constexpr unsigned char INS_APPEND_RECORD     = 0xE2;

constexpr unsigned char ONE_RECORD   = 0x04;
constexpr unsigned char MANY_RECORDS = 0x05;

constexpr unsigned char UNKNOWN_KIF   = 0xFF;
constexpr unsigned char MAX_SFI       = 0x1E;
constexpr unsigned char MAX_RECORD_P1 = 0x1F; // Record read when opening a session
constexpr size_t COUNTER_SIZE         = 3;
constexpr uint32_t MAX_COUNTER        = 0xFFFFFF;

/// Data of a command on a binary file. Any card and SAM can use it in a session.
constexpr size_t BINARY_PART_SIZE = 64;

bool isSuccess(const ISO7816Response &response)
{
    return response.getSW1() == 0x90 && response.getSW2() == 0x00;
}

/// The change of a counter is done, but its new value is only given at the end.
bool isPostponed(const ISO7816Response &response)
{
    return response.getSW1() == 0x62 && response.getSW2() == 0x00;
}

unsigned char fileP2(unsigned char sfi, unsigned char mode)
{
    EXCEPTION_ASSERT_WITH_LOG(sfi <= MAX_SFI, LibLogicalAccessException,
                              "The short identifier of a Calypso file is 30 at most.");
    return static_cast<unsigned char>(sfi << 3 | mode);
}

uint32_t toCounter(const ByteVector &data, size_t offset)
{
    EXCEPTION_ASSERT_WITH_LOG(offset + COUNTER_SIZE <= data.size(), LibLogicalAccessException,
                              "The Calypso card gave no value for the counter.");
    return static_cast<uint32_t>(data[offset]) << 16 |
           static_cast<uint32_t>(data[offset + 1]) << 8 | data[offset + 2];
}

void addCounter(ByteVector &data, uint32_t value)
{
    EXCEPTION_ASSERT_WITH_LOG(value <= MAX_COUNTER, LibLogicalAccessException,
                              "The value of a Calypso counter has 3 bytes.");
    data.push_back(static_cast<unsigned char>(value >> 16));
    data.push_back(static_cast<unsigned char>(value >> 8));
    data.push_back(static_cast<unsigned char>(value));
}

/// Older products give a record of 29 bytes, or none, and no length.
CalypsoSession parseLegacyOpening(const ByteVector &data, bool hasKVC)
{
    constexpr size_t RECORD_SIZE = 29;
    // KVC if any, then the challenge: a counter of 3 bytes and a random one.
    const size_t begin = hasKVC ? 1 : 0;
    const size_t fixed = begin + 4;
    // Two more bytes if the previous session isn't ratified.
    const size_t unratified = fixed + 2;

    CalypsoSession session;
    size_t record = fixed;
    if (data.size() == unratified || data.size() == unratified + RECORD_SIZE)
    {
        session.previousSessionRatified = false;
        record                          = unratified;
    }
    else
        EXCEPTION_ASSERT_WITH_LOG(data.size() == fixed || data.size() == fixed + RECORD_SIZE,
                                  LibLogicalAccessException,
                                  "Bad answer to the opening of a Calypso session.");
    session.kif                = UNKNOWN_KIF;
    session.kvc                = hasKVC ? data[0] : 0x00;
    session.transactionCounter = toCounter(data, begin);
    session.record.assign(data.begin() + record, data.end());
    return session;
}

CalypsoSession parseOpening(const ByteVector &data, bool extendedMode)
{
    // Challenge (a counter of 3 bytes, then a random number), flags, KIF, KVC, length.
    const size_t flags = extendedMode ? 8 : 4;
    EXCEPTION_ASSERT_WITH_LOG(data.size() >= flags + 4 &&
                                  data.size() == flags + 4 + data[flags + 3],
                              LibLogicalAccessException,
                              "Bad answer to the opening of a Calypso session.");
    CalypsoSession session;
    session.transactionCounter = toCounter(data, 0);
    if (extendedMode)
    {
        session.previousSessionRatified = (data[flags] & 0x01) == 0;
        session.extendedMode            = (data[flags] & 0x02) != 0;
    }
    else
        session.previousSessionRatified = data[flags] == 0x00;
    session.kif = data[flags + 1];
    session.kvc = data[flags + 2];
    session.record.assign(data.begin() + flags + 4, data.end());
    return session;
}

/// The key to use: the one that the card tells, and the one of the settings if it is set.
unsigned char chooseKey(unsigned char fromCard, unsigned char unknown, unsigned char expected,
                        const std::string &name)
{
    if (fromCard == unknown || fromCard == 0x00)
    {
        EXCEPTION_ASSERT_WITH_LOG(expected != 0x00, LibLogicalAccessException,
                                  "The Calypso card doesn't tell the " + name +
                                      " of its key: it must be set in the key storage.");
        return expected;
    }
    EXCEPTION_ASSERT_WITH_LOG(expected == 0x00 || expected == fromCard,
                              LibLogicalAccessException,
                              "The " + name + " of the key of the Calypso card isn't the one "
                                              "set in the key storage.");
    return fromCard;
}
}

constexpr int CalypsoISO7816Commands::NO_LE;

CalypsoISO7816Commands::CalypsoISO7816Commands()
    : CalypsoCommands(CMD_CALYPSOISO7816)
{
}

std::shared_ptr<ISO7816ReaderCardAdapter> CalypsoISO7816Commands::getAdapter() const
{
    const auto adapter =
        std::dynamic_pointer_cast<ISO7816ReaderCardAdapter>(getReaderCardAdapter());
    EXCEPTION_ASSERT_WITH_LOG(adapter, LibLogicalAccessException,
                              "The Calypso card has no ISO7816 reader.");
    return adapter;
}

CalypsoApplication CalypsoISO7816Commands::getApplication() const
{
    if (application_)
        return *application_;

    const auto chip = std::dynamic_pointer_cast<CalypsoChip>(getChip());
    EXCEPTION_ASSERT_WITH_LOG(chip && CalypsoApplication::isCalypsoATR(chip->getATR()),
                              LibLogicalAccessException, "No Calypso application is selected.");
    return CalypsoApplication::fromATR(chip->getATR());
}

unsigned char CalypsoISO7816Commands::getClassByte() const
{
    const auto product = getApplication().product;
    return product == CalypsoProduct::PRIME_REVISION_1 ||
                   product == CalypsoProduct::PRIME_REVISION_2
               ? CLA_LEGACY
               : CLA_ISO;
}

ISO7816Response CalypsoISO7816Commands::transmit(const ByteVector &command)
{
    auto response   = getAdapter()->sendAPDUCommand(command);
    ByteVector data = response.getData();
    // Contact cards may give their answer in another step.
    while (response.getSW1() == 0x61)
    {
        const auto cla       = command.at(0);
        const auto remaining = response.getSW2();
        response = getAdapter()->sendAPDUCommand(cla, INS_GET_RESPONSE, 0x00, 0x00, remaining);
        EXCEPTION_ASSERT_WITH_LOG(!response.getData().empty(), CardException,
                                  "Cannot get the answer of the Calypso card.");
        data.insert(data.end(), response.getData().begin(), response.getData().end());
    }
    return ISO7816Response(data, response.getSW1(), response.getSW2());
}

ISO7816Response CalypsoISO7816Commands::send(unsigned char ins, unsigned char p1,
                                             unsigned char p2, const ByteVector &data, int le)
{
    EXCEPTION_ASSERT_WITH_LOG(data.size() <= 0xFF, LibLogicalAccessException,
                              "Too much data for a Calypso command.");
    ByteVector command = {getClassByte(), ins, p1, p2};
    if (!data.empty())
    {
        command.push_back(static_cast<unsigned char>(data.size()));
        command.insert(command.end(), data.begin(), data.end());
    }
    ByteVector signedCommand = command;
    if (le != NO_LE)
    {
        command.push_back(static_cast<unsigned char>(le));
        // Le is only signed if there is no data.
        if (data.empty())
            signedCommand = command;
    }

    if (session_)
        EXCEPTION_ASSERT_WITH_LOG(
            signedCommand.size() <= session_->sam->getMaxDigestDataLength(),
            LibLogicalAccessException, "The command is too long for the Calypso SAM.");

    try
    {
        auto response = transmit(command);
        EXCEPTION_ASSERT_WITH_LOG(isSuccess(response) || isPostponed(response), CardException,
                                  "The Calypso card returned an error.");
        if (session_)
        {
            const auto answer = response.getCompleteResponse();
            EXCEPTION_ASSERT_WITH_LOG(
                answer.size() <= session_->sam->getMaxDigestDataLength(),
                LibLogicalAccessException,
                "The answer is too long for the Calypso SAM: read less data at once.");
            session_->digest.push_back(signedCommand);
            session_->digest.push_back(answer);
        }
        return response;
    }
    catch (const std::exception &)
    {
        // We can't know what the card has signed.
        cancelSecureSession();
        throw;
    }
}

CalypsoApplication CalypsoISO7816Commands::selectApplication(const ByteVector &aid)
{
    EXCEPTION_ASSERT_WITH_LOG(!session_, LibLogicalAccessException,
                              "Close the secure session before selecting an application.");
    EXCEPTION_ASSERT_WITH_LOG(!aid.empty() && aid.size() <= 16, LibLogicalAccessException,
                              "The name of a Calypso application has 1 to 16 bytes.");
    application_.reset();

    ByteVector command = {CLA_ISO, INS_SELECT, 0x04, 0x00,
                          static_cast<unsigned char>(aid.size())};
    command.insert(command.end(), aid.begin(), aid.end());
    command.push_back(0x00);
    const auto response    = transmit(command);
    const bool invalidated = response.getSW1() == 0x62 && response.getSW2() == 0x83;
    EXCEPTION_ASSERT_WITH_LOG(isSuccess(response) || invalidated, CardException,
                              "Cannot select the Calypso application.",
                              CardException::NOT_FOUND);

    auto application =
        std::make_shared<CalypsoApplication>(CalypsoApplication::fromFCI(response.getData()));
    application->invalidated = invalidated;
    application_             = application;
    return *application;
}

CalypsoFile CalypsoISO7816Commands::selectFile(unsigned short fileId)
{
    const auto product = getApplication().product;
    unsigned char p1   = 0x09;
    if (product == CalypsoProduct::PRIME_REVISION_1)
        p1 = 0x08;
    else if (product == CalypsoProduct::PRIME_REVISION_2)
        p1 = 0x02;
    const ByteVector id = {static_cast<unsigned char>(fileId >> 8),
                           static_cast<unsigned char>(fileId)};
    return CalypsoFile::fromFCP(send(INS_SELECT, p1, 0x00, id, 0x00).getData(), product);
}

std::vector<CalypsoFile> CalypsoISO7816Commands::getFiles()
{
    return CalypsoFile::fromList(send(INS_GET_DATA, 0x00, 0xC0, {}, 0x00).getData());
}

ByteVector CalypsoISO7816Commands::getTraceabilityInformation()
{
    return send(INS_GET_DATA, 0x01, 0x85, {}, 0x00).getData();
}

ByteVector CalypsoISO7816Commands::getChallenge()
{
    return send(INS_GET_CHALLENGE, 0x00, 0x00, {}, 0x08).getData();
}

ByteVector CalypsoISO7816Commands::readRecord(unsigned char sfi, unsigned char record,
                                              unsigned char length)
{
    return send(INS_READ_RECORDS, record, fileP2(sfi, ONE_RECORD), {}, length).getData();
}

std::map<unsigned char, ByteVector>
CalypsoISO7816Commands::readRecords(unsigned char sfi, unsigned char firstRecord,
                                    unsigned char length)
{
    const auto data =
        send(INS_READ_RECORDS, firstRecord, fileP2(sfi, MANY_RECORDS), {}, length).getData();

    // Number and size of each record, then its content.
    std::map<unsigned char, ByteVector> records;
    for (size_t i = 0; i < data.size();)
    {
        EXCEPTION_ASSERT_WITH_LOG(i + 2 <= data.size() && i + 2 + data[i + 1] <= data.size(),
                                  LibLogicalAccessException, "Truncated Calypso records.");
        const auto begin = data.begin() + i + 2;
        records[data[i]] = ByteVector(begin, begin + data[i + 1]);
        i += 2 + data[i + 1];
    }
    return records;
}

void CalypsoISO7816Commands::sendRecord(unsigned char ins, unsigned char sfi,
                                        unsigned char record, const ByteVector &data)
{
    EXCEPTION_ASSERT_WITH_LOG(!data.empty(), LibLogicalAccessException,
                              "No data to write in the Calypso record.");
    send(ins, record, fileP2(sfi, ins == INS_APPEND_RECORD ? 0x00 : ONE_RECORD), data);
}

void CalypsoISO7816Commands::updateRecord(unsigned char sfi, unsigned char record,
                                          const ByteVector &data)
{
    sendRecord(INS_UPDATE_RECORD, sfi, record, data);
}

void CalypsoISO7816Commands::writeRecord(unsigned char sfi, unsigned char record,
                                         const ByteVector &data)
{
    sendRecord(INS_WRITE_RECORD, sfi, record, data);
}

void CalypsoISO7816Commands::appendRecord(unsigned char sfi, const ByteVector &data)
{
    sendRecord(INS_APPEND_RECORD, sfi, 0x00, data);
}

ByteVector CalypsoISO7816Commands::readBinary(unsigned char sfi, unsigned short offset,
                                              size_t length)
{
    EXCEPTION_ASSERT_WITH_LOG(sfi <= MAX_SFI && offset + length <= 0x8000,
                              LibLogicalAccessException, "Bad position in a Calypso file.");
    // The file is only given with the positions on one byte. Else, it must be selected.
    if (sfi != 0 && offset > 0xFF && length > 0)
        send(INS_READ_BINARY, 0x80 | sfi, 0x00, {}, 0x01);

    ByteVector data;
    while (data.size() < length)
    {
        const size_t position = offset + data.size();
        const auto size       = (std::min)(length - data.size(), BINARY_PART_SIZE);
        const auto p1 =
            static_cast<unsigned char>(position > 0xFF ? position >> 8 : 0x80 | sfi);
        const auto part = send(INS_READ_BINARY, p1, static_cast<unsigned char>(position), {},
                               static_cast<int>(size))
                              .getData();
        EXCEPTION_ASSERT_WITH_LOG(!part.empty(), LibLogicalAccessException,
                                  "The Calypso file is shorter.");
        data.insert(data.end(), part.begin(), part.end());
    }
    return data;
}

void CalypsoISO7816Commands::updateBinary(unsigned char sfi, unsigned short offset,
                                          const ByteVector &data)
{
    EXCEPTION_ASSERT_WITH_LOG(sfi <= MAX_SFI && offset + data.size() <= 0x8000,
                              LibLogicalAccessException, "Bad position in a Calypso file.");
    if (sfi != 0 && offset > 0xFF && !data.empty())
        send(INS_READ_BINARY, 0x80 | sfi, 0x00, {}, 0x01);

    for (size_t i = 0; i < data.size(); i += BINARY_PART_SIZE)
    {
        const size_t position = offset + i;
        const auto end        = (std::min)(data.size(), i + BINARY_PART_SIZE);
        const auto p1 =
            static_cast<unsigned char>(position > 0xFF ? position >> 8 : 0x80 | sfi);
        send(INS_UPDATE_BINARY, p1, static_cast<unsigned char>(position),
             ByteVector(data.begin() + i, data.begin() + end));
    }
}

uint32_t CalypsoISO7816Commands::readCounter(unsigned char sfi, unsigned char counter)
{
    EXCEPTION_ASSERT_WITH_LOG(counter != 0 && counter <= 0xFF / COUNTER_SIZE,
                              LibLogicalAccessException, "Bad number of Calypso counter.");
    // All the counters are in the first record.
    const auto length = static_cast<unsigned char>(counter * COUNTER_SIZE);
    return toCounter(readRecord(sfi, 1, length), length - COUNTER_SIZE);
}

bool CalypsoISO7816Commands::changeCounter(unsigned char ins, unsigned char sfi,
                                           unsigned char counter, uint32_t value,
                                           uint32_t *newValue)
{
    ByteVector data;
    addCounter(data, value);
    // The older products may not give the new value: they are not asked for it.
    const bool legacy   = getClassByte() == CLA_LEGACY;
    const auto response = send(ins, counter, fileP2(sfi, 0x00), data, legacy ? NO_LE : 0x00);
    if (response.getData().empty())
        return false;
    const auto result = toCounter(response.getData(), 0);
    if (newValue)
        *newValue = result;
    return true;
}

bool CalypsoISO7816Commands::increaseCounter(unsigned char sfi, unsigned char counter,
                                             uint32_t value, uint32_t *newValue)
{
    return changeCounter(INS_INCREASE, sfi, counter, value, newValue);
}

bool CalypsoISO7816Commands::decreaseCounter(unsigned char sfi, unsigned char counter,
                                             uint32_t value, uint32_t *newValue)
{
    return changeCounter(INS_DECREASE, sfi, counter, value, newValue);
}

std::map<unsigned char, uint32_t>
CalypsoISO7816Commands::changeCounters(unsigned char ins, unsigned char sfi,
                                       const std::map<unsigned char, uint32_t> &values)
{
    EXCEPTION_ASSERT_WITH_LOG(!values.empty(), LibLogicalAccessException,
                              "No Calypso counter to change.");
    ByteVector data;
    for (const auto &value : values)
    {
        data.push_back(value.first);
        addCounter(data, value.second);
    }
    const auto answer = send(ins, 0x00, fileP2(sfi, 0x00), data, 0x00).getData();

    std::map<unsigned char, uint32_t> newValues;
    for (size_t i = 0; i < answer.size(); i += 1 + COUNTER_SIZE)
        newValues[answer[i]] = toCounter(answer, i + 1);
    return newValues;
}

std::map<unsigned char, uint32_t>
CalypsoISO7816Commands::increaseCounters(unsigned char sfi,
                                         const std::map<unsigned char, uint32_t> &values)
{
    return changeCounters(INS_INCREASE_MULTIPLE, sfi, values);
}

std::map<unsigned char, uint32_t>
CalypsoISO7816Commands::decreaseCounters(unsigned char sfi,
                                         const std::map<unsigned char, uint32_t> &values)
{
    return changeCounters(INS_DECREASE_MULTIPLE, sfi, values);
}

void CalypsoISO7816Commands::invalidate()
{
    send(INS_INVALIDATE, 0x00, 0x00, {}, 0x00);
}

void CalypsoISO7816Commands::rehabilitate()
{
    send(INS_REHABILITATE, 0x00, 0x00, {}, 0x00);
}

std::shared_ptr<CalypsoSAMChip>
CalypsoISO7816Commands::getSAMChip(const CalypsoSAMKeyStorage &storage) const
{
    const auto chip     = getChip();
    const auto provider = chip ? chip->getKeyStorageContextProvider() : nullptr;
    const auto name     = storage.getContextName();
    const auto context  = std::dynamic_pointer_cast<CalypsoSAMKeyStorageContext>(
        provider ? provider->getKeyStorageContext(KST_CALYPSO_SAM, name) : nullptr);
    EXCEPTION_ASSERT_WITH_LOG(context, LibLogicalAccessException,
                              "A secure session needs the Calypso SAM context '" + name +
                                  "', which is not configured.");
    const auto sam = context->getSAMChip();
    EXCEPTION_ASSERT_WITH_LOG(sam, LibLogicalAccessException,
                              "The Calypso SAM is not connected.");
    return sam;
}

ByteVector CalypsoISO7816Commands::makeOpening(const CalypsoApplication &application,
                                               CalypsoKeyLevel level, bool extendedMode,
                                               const ByteVector &challenge, unsigned char sfi,
                                               unsigned char record) const
{
    auto p1 = static_cast<unsigned char>(record << 3 | static_cast<unsigned char>(level));
    unsigned char mode = extendedMode ? 0x02 : 0x01;
    if (application.product == CalypsoProduct::PRIME_REVISION_1)
        mode = 0x00;
    else if (application.product == CalypsoProduct::PRIME_REVISION_2)
    {
        p1 |= 0x80;
        mode = 0x00;
    }

    ByteVector data = challenge;
    if (extendedMode)
        data.insert(data.begin(), 0x00);
    ByteVector command = {getClassByte(), INS_OPEN_SESSION, p1, fileP2(sfi, mode),
                          static_cast<unsigned char>(data.size())};
    command.insert(command.end(), data.begin(), data.end());
    command.push_back(0x00);
    return command;
}

CalypsoSession
CalypsoISO7816Commands::openSecureSession(CalypsoKeyLevel level,
                                          std::shared_ptr<CalypsoSAMKeyStorage> storage,
                                          unsigned char sfi, unsigned char record)
{
    EXCEPTION_ASSERT_WITH_LOG(!session_, LibLogicalAccessException,
                              "A secure session is already open.");
    const auto application = getApplication();
    EXCEPTION_ASSERT_WITH_LOG(application.product != CalypsoProduct::UNKNOWN,
                              LibLogicalAccessException,
                              "Secure sessions aren't supported for this Calypso product.");
    // Prime revision 2 also uses the first bit.
    const bool revision2 = application.product == CalypsoProduct::PRIME_REVISION_2;
    EXCEPTION_ASSERT_WITH_LOG(record <= (revision2 ? 0x0F : MAX_RECORD_P1),
                              LibLogicalAccessException,
                              "This record can't be read when opening a secure session.");
    if (!storage)
        storage = std::make_shared<CalypsoSAMKeyStorage>();

    auto state = std::make_shared<SessionState>();
    state->sam = getSAMChip(*storage);
    const auto samCommands = state->sam->getCalypsoSAMCommands();
    EXCEPTION_ASSERT_WITH_LOG(samCommands, LibLogicalAccessException,
                              "The Calypso SAM has no commands.");

    const bool extendedMode = application.hasExtendedMode && state->sam->hasExtendedMode();
    const auto challenge    = samCommands->getChallenge(extendedMode ? 8 : 4);
    const auto response     = transmit(
        makeOpening(application, level, extendedMode, challenge, sfi, record));
    EXCEPTION_ASSERT_WITH_LOG(isSuccess(response), CardException,
                              "The Calypso card refused to open a secure session.");

    // From now on, the card must be told if we can't go on.
    session_       = state;
    state->opening = response.getData();
    try
    {
        CalypsoSession session;
        if (application.product == CalypsoProduct::PRIME_REVISION_1 || revision2)
            session = parseLegacyOpening(state->opening, revision2);
        else
            session = parseOpening(state->opening, extendedMode);
        session.kif = chooseKey(session.kif, UNKNOWN_KIF, storage->getKIF(), "type (KIF)");
        session.kvc = chooseKey(session.kvc, 0x00, storage->getKVC(), "version (KVC)");

        state->kif          = session.kif;
        state->kvc          = session.kvc;
        state->extendedMode = session.extendedMode;
        return session;
    }
    catch (const std::exception &)
    {
        cancelSecureSession();
        throw;
    }
}

void CalypsoISO7816Commands::closeSecureSession(bool ratify)
{
    EXCEPTION_ASSERT_WITH_LOG(session_, LibLogicalAccessException,
                              "No secure session is open.");
    const auto state           = session_;
    const auto samCommands     = state->sam->getCalypsoSAMCommands();
    const size_t signatureSize = state->extendedMode ? 8 : 4;

    ByteVector answer;
    try
    {
        samCommands->selectDiversifier(getApplication().serialNumber);
        samCommands->digestInit(state->extendedMode, state->kif, state->kvc, state->opening);
        for (const auto &data : state->digest)
            samCommands->digestUpdate(data);
        const auto signature =
            samCommands->digestClose(static_cast<unsigned char>(signatureSize));

        ByteVector command = {getClassByte(), INS_CLOSE_SESSION,
                              static_cast<unsigned char>(ratify ? 0x80 : 0x00), 0x00,
                              static_cast<unsigned char>(signature.size())};
        command.insert(command.end(), signature.begin(), signature.end());
        command.push_back(0x00);
        const auto response = transmit(command);
        EXCEPTION_ASSERT_WITH_LOG(isSuccess(response), CardException,
                                  "The Calypso card refused the secure session.");
        answer = response.getData();
    }
    catch (const std::exception &)
    {
        cancelSecureSession();
        throw;
    }
    session_.reset();

    // The values of the counters that weren't given before may come first.
    EXCEPTION_ASSERT_WITH_LOG(answer.size() >= signatureSize, LibLogicalAccessException,
                              "The Calypso card gave no signature for the secure session.");
    bool genuine = false;
    try
    {
        genuine = samCommands->digestAuthenticate(
            ByteVector(answer.end() - signatureSize, answer.end()));
    }
    catch (const std::exception &e)
    {
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 std::string("The Calypso card has done the session, but its "
                                             "signature can't be checked: ") +
                                     e.what());
    }
    EXCEPTION_ASSERT_WITH_LOG(
        genuine, LibLogicalAccessException,
        "Wrong signature of the Calypso card: it isn't genuine, or its answer was changed.");
}

void CalypsoISO7816Commands::ratify()
{
    EXCEPTION_ASSERT_WITH_LOG(!session_, LibLogicalAccessException,
                              "Close the secure session before ratifying it.");
    try
    {
        // Any command does it, even this one that isn't valid.
        transmit({getClassByte(), INS_READ_RECORDS, 0x00, 0x00, 0x00});
    }
    catch (const CardException &e)
    {
        LOG(LogLevel::DEBUGS) << "Answer to the ratification: " << e.what();
    }
}

void CalypsoISO7816Commands::cancelSecureSession()
{
    if (!session_)
        return;
    session_.reset();
    try
    {
        transmit({getClassByte(), INS_CLOSE_SESSION, 0x00, 0x00, 0x00});
    }
    catch (const std::exception &e)
    {
        // The card also cancels it when it leaves the reader.
        LOG(LogLevel::WARNINGS) << "Cannot cancel the Calypso session: " << e.what();
    }
}
}
