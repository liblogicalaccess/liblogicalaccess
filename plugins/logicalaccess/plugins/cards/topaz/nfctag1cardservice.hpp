/**
* \file nfctag1cardservice.hpp
* \author Maxime C. <maxime@leosac.com>
* \brief NFC Tag Type 1 card service.
*/

#ifndef LOGICALACCESS_NFCTAG1CARDSERVICE_HPP
#define LOGICALACCESS_NFCTAG1CARDSERVICE_HPP

#include <logicalaccess/services/nfctag/nfctagcardservice.hpp>
#include <logicalaccess/services/nfctag/ndefmessage.hpp>
#include <logicalaccess/plugins/cards/topaz/topazchip.hpp>

namespace logicalaccess
{
#define NFC_TAG1_CARDSERVICE "NFCTag1"

/**
* \brief The NFC Tag 1 storage card service base class.
*/
class LLA_CARDS_TOPAZ_API NFCTag1CardService : public NFCTagCardService
{
  public:
    /**
    * \brief Constructor.
    * \param chip The chip.
    */
    explicit NFCTag1CardService(std::shared_ptr<Chip> chip)
        : NFCTagCardService(chip)
    {
    }

    virtual ~NFCTag1CardService()
    {
    }

    std::string getCSType() override
    {
        return NFC_TAG1_CARDSERVICE;
    }

    std::shared_ptr<NdefMessage> readNDEF() override;

    /**
     * \brief Write a message. A blank card is formatted. A card with something else than
     * NDEF is refused.
     */
    void writeNDEF(std::shared_ptr<NdefMessage> records) override;

    /**
     * \brief Replace the message by an empty one. The card stays an NDEF one.
     */
    void eraseNDEF() override;

  private:
    struct Memory
    {
        ByteVector data;          /**< \brief The content of the card, from page 0 */
        std::vector<size_t> area; /**< \brief Where the bytes of the message TLV go */
        bool blank     = false;
        bool valid     = false; /**< \brief NDEF card */
        bool writable  = false;
        bool truncated = false; /**< \brief The reader can't access the whole card */
    };

    Memory readMemory();
    static void findMessage(Memory &memory);
    static void format(Memory &memory);
    void writeMessage(Memory &memory, ByteVector tlv, bool writeHeader);

  protected:
    std::shared_ptr<TopazChip> getTopazChip() const
    {
        return std::dynamic_pointer_cast<TopazChip>(getChip());
    }
};
}

#endif /* LOGICALACCESS_NFCTAG1CARDSERVICE_HPP */
