/**
 * \file mifareultralightpassword.hpp
 * \brief Mifare Ultralight EV1 and NTAG21x password.
 */

#ifndef LOGICALACCESS_MIFAREULTRALIGHTPASSWORD_HPP
#define LOGICALACCESS_MIFAREULTRALIGHTPASSWORD_HPP

#include <logicalaccess/key.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/lla_cards_mifareultralight_api.hpp>

namespace logicalaccess
{
#define MIFAREULTRALIGHT_PASSWORD_SIZE 4
#define MIFAREULTRALIGHT_PACK_SIZE 2

/**
 * \brief The password, or the acknowledge (PACK) the card answers to it.
 */
class LLA_CARDS_MIFAREULTRALIGHT_API MifareUltralightPassword : public Key
{
  public:
    using XmlSerializable::serialize;
    using XmlSerializable::unSerialize;

    /**
     * \brief Create an empty password.
     * \param length MIFAREULTRALIGHT_PASSWORD_SIZE or MIFAREULTRALIGHT_PACK_SIZE.
     */
    explicit MifareUltralightPassword(size_t length)
        : d_length(length)
    {
    }

    size_t getLength() const override
    {
        return d_length;
    }

    void serialize(boost::property_tree::ptree &parentNode) override;

    void unSerialize(boost::property_tree::ptree &node) override;

    std::string getDefaultXmlNodeName() const override;

  private:
    size_t d_length;
};
}

#endif /* LOGICALACCESS_MIFAREULTRALIGHTPASSWORD_HPP */
