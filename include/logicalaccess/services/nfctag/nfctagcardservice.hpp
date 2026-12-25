/**
* \file nfctagcardservice.hpp
* \author Maxime C. <maxime@leosac.com>
* \brief NFC Tag card service.
*/

#ifndef LOGICALACCESS_NFCTAGCARDSERVICE_HPP
#define LOGICALACCESS_NFCTAGCARDSERVICE_HPP

#include <logicalaccess/services/cardservice.hpp>
#include <logicalaccess/services/nfctag/ndefmessage.hpp>

namespace logicalaccess
{
/**
* \brief A part of the memory of a tag, in bytes.
*/

struct MemoryData
{
  int byteAddr;
  unsigned int size;
};

/**
 * \brief The base class of the services that read and write NDEF messages.
 */
class LLA_CORE_API NFCTagCardService : public CardService
{
  public:
    /**
    * \brief Constructor.
    * \param chip The chip.
    */
    explicit NFCTagCardService(std::shared_ptr<Chip> chip);

    virtual ~NFCTagCardService();

    /**
     * \brief Write a message on the tag. This base class does nothing.
     */
    virtual void writeNDEF(std::shared_ptr<NdefMessage> records);

    /**
     * \brief Read the message of the tag.
     */
    virtual std::shared_ptr<NdefMessage> readNDEF() = 0;

    /**
     * \brief Erase the message of the tag. This base class does nothing.
     * \warning On some cards, this erases more than the message.
     */
    virtual void eraseNDEF();
};
}

#endif /* LOGICALACCESS_NFCTAGCARDSERVICE_HPP */
