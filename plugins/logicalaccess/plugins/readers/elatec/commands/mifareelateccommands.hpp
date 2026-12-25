/**
 * \file mifareelateccommands.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Mifare Classic commands for the Elatec TWN4.
 */

#ifndef LOGICALACCESS_MIFAREELATECCOMMANDS_HPP
#define LOGICALACCESS_MIFAREELATECCOMMANDS_HPP

#include <map>
#include <memory>

#include <logicalaccess/plugins/cards/mifare/mifarecommands.hpp>
#include <logicalaccess/plugins/readers/elatec/readercardadapters/elatecsimpleprotocolreadercardadapter.hpp>

namespace logicalaccess
{
#define CMD_MIFAREELATEC "MifareElatec"

/**
 * \brief The Mifare Classic commands of the TWN4, with the Simple Protocol.
 *
 * The reader doesn't store keys: they are sent for each authentication.
 */
class LLA_READERS_ELATEC_API MifareElatecCommands : public MifareCommands
{
  public:
    MifareElatecCommands();

    ByteVector readBinary(unsigned char blockno, size_t len) override;

    void updateBinary(unsigned char blockno, const ByteVector &buf) override;

    /**
     * \brief Keep a key for the next authentications, in this object.
     */
    bool loadKey(unsigned char keyno, MifareKeyType keytype,
                 std::shared_ptr<MifareKey> key, bool vol = false) override;

    void loadKey(std::shared_ptr<Location> location, MifareKeyType keytype,
                 std::shared_ptr<MifareKey> key) override;

    void authenticate(unsigned char blockno, unsigned char keyno,
                      MifareKeyType keytype) override;

    void authenticate(unsigned char blockno, std::shared_ptr<KeyStorage> key_storage,
                      MifareKeyType keytype) override;

    void increment(uint8_t blockno, uint32_t value) override;

    void decrement(uint8_t blockno, uint32_t value) override;

    void copyValueBlock(uint8_t source, uint8_t target) override;

  private:
    std::shared_ptr<ElatecSimpleProtocolReaderCardAdapter> getReader() const;
    void changeValue(ElatecSimpleCommand command, uint8_t blockno, uint32_t value);

    std::map<unsigned char, ByteVector> d_keys;
};
}

#endif
