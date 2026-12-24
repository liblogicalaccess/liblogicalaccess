/**
 * \file mifarespringcardcommands.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Mifare SpringCard commands.
 */

#include <logicalaccess/plugins/readers/pcsc/commands/mifarespringcardcommands.hpp>

#include <iostream>
#include <iomanip>
#include <sstream>
#include <cassert>

#include <logicalaccess/plugins/readers/pcsc/pcscreaderprovider.hpp>
#include <logicalaccess/plugins/cards/mifare/mifarechip.hpp>

namespace logicalaccess
{
MifareSpringCardCommands::MifareSpringCardCommands()
    : MifarePCSCCommands(CMD_MIFARESPRINGCARD)
{
}

MifareSpringCardCommands::MifareSpringCardCommands(std::string ct)
    : MifarePCSCCommands(ct)
{
}

MifareSpringCardCommands::~MifareSpringCardCommands()
{
}

bool MifareSpringCardCommands::loadKey(unsigned char keyno, MifareKeyType keytype,
                                       std::shared_ptr<MifareKey> key, bool vol)
{
    bool r = false;
    ByteVector vector_key = key->getData();

    unsigned char keyindex = keyno; // See authenticate()
    if (keytype == KT_KEY_B)
    {
        keyindex = 0x10 + keyno;
    }

    auto result = getPCSCReaderCardAdapter()->sendAPDUCommand(
        0xFF, 0x82, 0x00, keyindex, static_cast<unsigned char>(vector_key.size()),
        vector_key);

    if (!vol && result.getSW1() == 0x63 && result.getSW2() == 0x86)
    {
        if (keyno == 0)
        {
            r = loadKey(keyno, keytype, key, true);
        }
    }
    else
    {
        r = true;
    }

    return r;
}

void MifareSpringCardCommands::authenticate(unsigned char blockno, unsigned char keyno,
                                            MifareKeyType keytype)
{
    ByteVector command;

    unsigned char keyindex = 0x00 + keyno;
    if (keytype == KT_KEY_B)
    {
        keyindex = 0x10 + keyno;
    }

    command.push_back(0x01);
    command.push_back(0x00);
    command.push_back(blockno);
    command.push_back(0x00);
    command.push_back(keyindex);

    getPCSCReaderCardAdapter()->sendAPDUCommand(
        0xFF, 0x86, 0x00, 0x00, static_cast<unsigned char>(command.size()), command);
}

void MifareSpringCardCommands::changeValue(unsigned char operation, unsigned char source,
                                           uint32_t operand, unsigned char target)
{
    // The operand is the most significant byte first (H663, H512, CSB6 and SpringCore
    // manuals).
    const ByteVector data = {static_cast<unsigned char>(operand >> 24),
                             static_cast<unsigned char>(operand >> 16),
                             static_cast<unsigned char>(operand >> 8),
                             static_cast<unsigned char>(operand), target};
    getPCSCReaderCardAdapter()->sendAPDUCommand(
        0xFF, 0xF5, operation, source, static_cast<unsigned char>(data.size()), data);
}

void MifareSpringCardCommands::copyValueBlock(uint8_t source, uint8_t target)
{
    checkValueBlocks(source, target);
    changeValue(0xC2, source, 0, target);
}

void MifareSpringCardCommands::increment(unsigned char blockno, uint32_t value)
{
    changeValue(0xC1, blockno, value, blockno);
}

void MifareSpringCardCommands::decrement(unsigned char blockno, uint32_t value)
{
    changeValue(0xC0, blockno, value, blockno);
}
}
