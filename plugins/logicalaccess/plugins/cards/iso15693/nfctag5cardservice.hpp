/**
 * \file nfctag5cardservice.hpp
 * \brief NFC Forum Type 5 Tag card service.
 */

#ifndef LOGICALACCESS_NFCTAG5CARDSERVICE_HPP
#define LOGICALACCESS_NFCTAG5CARDSERVICE_HPP

#include <logicalaccess/plugins/cards/iso15693/iso15693chip.hpp>
#include <logicalaccess/plugins/cards/iso15693/iso15693storagecardservice.hpp>
#include <logicalaccess/services/nfctag/nfctagcardservice.hpp>

namespace logicalaccess
{
#define CARDSERVICE_NFC_TAG5 "NFCTag5"

/**
 * \brief The NFC Forum Type 5 Tag card service: NDEF messages on ISO 15693 cards.
 */
class LLA_CARDS_ISO15693_API NFCTag5CardService : public NFCTagCardService
{
  public:
    explicit NFCTag5CardService(std::shared_ptr<Chip> chip);

    std::string getCSType() override
    {
        return CARDSERVICE_NFC_TAG5;
    }

    /**
     * \brief Read the NDEF message. Returns null if the card doesn't have any.
     */
    std::shared_ptr<NdefMessage> readNDEF() override;

    /**
     * \brief Write an NDEF message. A blank card (its first 4 bytes are 00h) is formatted
     * first. A card with other data is refused: call writeCapabilityContainer to use it anyway.
     */
    void writeNDEF(std::shared_ptr<NdefMessage> records) override;

    /**
     * \brief Replace the NDEF message by an empty one. The card stays formatted.
     */
    void eraseNDEF() override;

    /**
     * \brief Format the card: write the capability container at its beginning, whatever it
     * contains.
     */
    void writeCapabilityContainer();

  private:
    struct CapabilityContainer
    {
        bool blank      = false;
        bool valid      = false;
        bool writable   = false;
        size_t size     = 0; /**< Size of the container: the message follows it. */
        size_t areaSize = 0; /**< Size of what follows the container. */
    };

    CapabilityContainer readCapabilityContainer();

    ByteVector read(size_t block, size_t length);

    void write(size_t block, const ByteVector &data);

    /** \brief Write the data that follows the capability container. */
    void writeArea(const CapabilityContainer &cc, const ByteVector &tlv);

    std::shared_ptr<ISO15693Commands> getCommands() const;

    ISO15693StorageCardService storage_;
};
}

#endif /* LOGICALACCESS_NFCTAG5CARDSERVICE_HPP */
