/**
 * \file iso7816nfctag4cardservice.cpp
 * \author Adrien J. <adrien-dev@islog.com>
 * \brief ISO7816 NFC Tag Type 4 card service.
 */

#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/cards/iso7816/iso7816nfctag4cardservice.hpp>
#include <logicalaccess/services/nfctag/ndefmessage.hpp>
#include <logicalaccess/myexception.hpp>
#include <algorithm>

#include <logicalaccess/plugins/cards/iso7816/iso7816commands.hpp>

namespace logicalaccess
{
namespace
{
/// What writeCapabilityContainer() announces for READ BINARY and UPDATE BINARY.
constexpr size_t MAX_READ_SIZE  = 0x3A;
constexpr size_t MAX_WRITE_SIZE = 0x34;
/// The offset of READ BINARY and UPDATE BINARY has 15 bits.
constexpr size_t MAX_OFFSET = 0x7FFF;
}

void ISO7816NFCTag4CardService::writeCapabilityContainer(unsigned short isoFID,
                                                         unsigned short isoFIDNDEFFile,
                                                         unsigned short NDEFFileSize)
{
    auto iso7816command = getISO7816Commands();

    ByteVector CC;
    CC.push_back(0x00); // CCLEN
    CC.push_back(0x0f);

    CC.push_back(0x20); // Mapping version

    CC.push_back(0x00); // maximum data size can be read with READ BINARY (Default Value
                        // for DESFire)
    CC.push_back(0x3A);

    CC.push_back(0x00); // maximum data size can be write with UPDATE BINARY (Default
                        // Value for DESFire)
    CC.push_back(0x34);

    CC.push_back(0x04); // Tag , FileControl TLV (4 = NDEFfile)
    CC.push_back(0x06); // Length, FileControl TLV (6 = 6 bytes of data for this tag)
    CC.push_back((isoFIDNDEFFile & 0xff00) >>
                 8);                     // file identifier 0xe104-0xe10f or 0xe100/0xe101
    CC.push_back(isoFIDNDEFFile & 0xff); // file identifier
    CC.push_back((NDEFFileSize & 0xff00) >> 8); // MemorySize
    CC.push_back(NDEFFileSize & 0xff);          // MemorySize
    CC.push_back(0x00);                         // read access
    CC.push_back(0x00);                         // write access

    iso7816command->selectFile(P1_SELECT_MF_DF_EF, P2_FIRST_RECORD, isoFID);
    iso7816command->updateBinary(CC, 0, isoFID);
}

void ISO7816NFCTag4CardService::writeNDEFFile(ByteVector recordsData,
                                              unsigned short isoFIDNDEFFile)
{
    auto iso7816cmd = getISO7816Commands();
    ByteVector data;

    data.push_back(static_cast<unsigned char>((recordsData.size() >> 8) & 0xff)); // NLEN
    data.push_back(static_cast<unsigned char>(recordsData.size() & 0xff)); // NDEF Length
    data.insert(data.end(), recordsData.begin(), recordsData.end());

    iso7816cmd->selectFile(P1_SELECT_MF_DF_EF, P2_FIRST_RECORD, isoFIDNDEFFile);
    EXCEPTION_ASSERT_WITH_LOG(data.size() <= MAX_OFFSET, LibLogicalAccessException,
                              "The NDEF message is too long.");
    // The file is selected: no short file identifier, for the offsets over 255.
    for (size_t offset = 0; offset < data.size(); offset += MAX_WRITE_SIZE)
    {
        const size_t size = (std::min)(MAX_WRITE_SIZE, data.size() - offset);
        iso7816cmd->updateBinary(
            ByteVector(data.begin() + offset, data.begin() + offset + size), offset, 0);
    }
}

void ISO7816NFCTag4CardService::writeNDEFFile(std::shared_ptr<NdefMessage> records,
                                              unsigned short isoFIDNDEFFile)
{
    writeNDEFFile(records->encode(), isoFIDNDEFFile);
}

std::shared_ptr<NdefMessage>
ISO7816NFCTag4CardService::readNDEFFile(const ByteVector &appDFName,
                                        unsigned short isoFIDNDEFFile)
{
    std::shared_ptr<ISO7816Commands> iso7816command = getISO7816Commands();

	iso7816command->selectFile(P1_SELECT_BY_DFNAME, P2_FIRST_RECORD, appDFName);
	iso7816command->selectFile(P1_SELECT_MF_DF_EF, P2_FIRST_RECORD, isoFIDNDEFFile);
    ByteVector data = iso7816command->readBinary(2, 0, 0);

    if (data.size() != 0x02)
        THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                                 "Cannot read NDEF Length");
    const size_t length = (data[0] << 8) | data[1];
    EXCEPTION_ASSERT_WITH_LOG(length + 2 <= MAX_OFFSET, LibLogicalAccessException,
                              "The NDEF message is too long.");
    data.clear();
    while (data.size() < length)
    {
        const ByteVector part = iso7816command->readBinary(
            (std::min)(MAX_READ_SIZE, length - data.size()), 2 + data.size(), 0);
        EXCEPTION_ASSERT_WITH_LOG(!part.empty() && part.size() <= length - data.size(),
                                  LibLogicalAccessException,
                                  "Cannot read the NDEF message.");
        data.insert(data.end(), part.begin(), part.end());
    }
    return std::make_shared<NdefMessage>(data);
}

std::shared_ptr<NdefMessage> ISO7816NFCTag4CardService::readNDEF()
{
    return readNDEFFile();
}

std::shared_ptr<ISO7816Commands> ISO7816NFCTag4CardService::getISO7816Commands() const
{
    auto chip = std::dynamic_pointer_cast<ISO7816Chip>(getChip());
    if (chip == nullptr)
    {
        return nullptr;
    }
    return std::dynamic_pointer_cast<ISO7816Commands>(chip->getCommands());
}
}
