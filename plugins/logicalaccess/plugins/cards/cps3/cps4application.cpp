/**
 * \file cps4application.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief ANS DESFire application of the CPS4 cards.
 */

#include <logicalaccess/plugins/cards/cps3/cps4application.hpp>
#include <logicalaccess/plugins/cards/cps3/cpsdata.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev1chip.hpp>
#include <logicalaccess/plugins/cards/desfire/desfireev1commands.hpp>
#include <logicalaccess/plugins/cards/iso7816/iso7816commands.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/myexception.hpp>

#include <algorithm>

namespace logicalaccess
{
namespace
{
size_t getFileLength(CPS4File file)
{
    switch (file)
    {
    case CPS4_FILE_NATIONAL_ID: return 33;
    case CPS4_FILE_CARD_ID: return 7;
    case CPS4_FILE_SERIAL_NUMBER: return 12;
    case CPS4_FILE_SIGNATURE:
    case CPS4_FILE_DATA: return 300;
    }
    THROW_EXCEPTION_WITH_LOG(std::invalid_argument, "Unknown CPS4 file.");
}

/// The value of an identifier. Some cards have it without its tag (81) and length.
ByteVector getIdentifierValue(const ByteVector &data)
{
    if (data.size() >= 2 && data[0] == 0x81 && data[1] != 0x00 && data[1] <= data.size() - 2)
        return ByteVector(data.begin() + 2, data.begin() + 2 + data[1]);
    return data;
}
}

CPS4Application::CPS4Application(std::shared_ptr<DESFireEV1Chip> chip)
    : chip_(chip)
{
    EXCEPTION_ASSERT_WITH_LOG(chip_, std::invalid_argument, "chip cannot be null.");
}

std::shared_ptr<ISO7816Commands> CPS4Application::getISO7816Commands() const
{
    const auto commands = chip_->getDESFireEV1Commands();
    const auto iso      = commands ? commands->getISO7816Commands() : nullptr;
    EXCEPTION_ASSERT_WITH_LOG(iso, LibLogicalAccessException,
                              "The chip has no ISO7816 commands.");
    return iso;
}

void CPS4Application::selectApplet()
{
    // The card emulates DESFire with an applet, which is not always the selected one.
    getISO7816Commands()->selectFile(static_cast<unsigned char>(P1_SELECT_BY_DFNAME),
                                     static_cast<unsigned char>(P2_RETURN_FCI),
                                     ByteVector{0xD2, 0x76, 0x00, 0x00, 0x85, 0x01, 0x00});
}

void CPS4Application::selectApplication()
{
    // By file identifier, as R4V2 and R4V3 cards don't have the "ANS" name.
    getISO7816Commands()->selectFile(static_cast<unsigned char>(P1_SELECT_MF_DF_EF),
                                     static_cast<unsigned char>(P2_RETURN_FCI),
                                     ByteVector{0xA0, 0x00});
}

void CPS4Application::selectRoot() noexcept
{
    try
    {
        chip_->getDESFireEV1Commands()->selectApplication(0x00);
    }
    catch (const std::exception &e)
    {
        LOG(LogLevel::WARNINGS) << "Cannot select the DESFire root again: " << e.what();
    }
}

bool CPS4Application::isPresent()
{
    selectApplet();

    bool present = true;
    try
    {
        selectApplication();
    }
    catch (const CardException &)
    {
        present = false;
    }
    selectRoot();
    return present;
}

ByteVector CPS4Application::readFile(CPS4File file)
{
    const size_t maxLength = 0xF0;
    const size_t length    = getFileLength(file);

    ByteVector data;
    try
    {
        selectApplet();
        selectApplication();
        const auto iso = getISO7816Commands();
        while (data.size() < length)
        {
            const ByteVector part =
                iso->readBinary((std::min)(maxLength, length - data.size()), data.size(), file);
            EXCEPTION_ASSERT_WITH_LOG(!part.empty(), LibLogicalAccessException,
                                      "The CPS4 file is shorter than expected.");
            data.insert(data.end(), part.begin(), part.end());
        }
    }
    catch (...)
    {
        selectRoot();
        throw;
    }
    selectRoot();
    return data;
}

std::string CPS4Application::getSerialNumber()
{
    return parseCPSSerialNumber(readFile(CPS4_FILE_SERIAL_NUMBER));
}

std::string CPS4Application::getCardIdentifier()
{
    ByteVector value = getIdentifierValue(readFile(CPS4_FILE_CARD_ID));
    value.resize(5);
    const std::string digits = BufferHelper::getHex(value);
    EXCEPTION_ASSERT_WITH_LOG(
        std::all_of(digits.begin(), digits.end(), [](char c) { return c >= '0' && c <= '9'; }),
        LibLogicalAccessException, "Bad CPS4 card identifier.");
    return digits;
}

std::string CPS4Application::getNationalIdentifier()
{
    const ByteVector value = getIdentifierValue(readFile(CPS4_FILE_NATIONAL_ID));
    return std::string(value.begin(), std::find(value.begin(), value.end(), 0x00));
}
}
