/**
 * \file calypsosamkeystoragecontext.hpp
 * \brief Connection to a Calypso SAM.
 */

#ifndef LOGICALACCESS_CALYPSOSAMKEYSTORAGECONTEXT_HPP
#define LOGICALACCESS_CALYPSOSAMKEYSTORAGECONTEXT_HPP

#include <logicalaccess/plugins/readers/iso7816/samreaderkeystoragecontext.hpp>

namespace logicalaccess
{
class CalypsoSAMChip;

/**
 * \brief Connection to a Calypso SAM, used by CalypsoSAMKeyStorage.
 */
class LLA_READERS_ISO7816_API CalypsoSAMKeyStorageContext : public SAMReaderKeyStorageContext
{
  public:
    explicit CalypsoSAMKeyStorageContext(std::string name = "");

    KeyStorageType getType() const override
    {
        return KST_CALYPSO_SAM;
    }

    std::string getDefaultXmlNodeName() const override
    {
        return "CalypsoSAMKeyStorageContext";
    }

    bool isOpen() const override;

    /**
     * \brief Always fail: the keys of a Calypso SAM are only used by the secure sessions of
     * CalypsoCommands.
     */
    std::shared_ptr<KeyStorage> bind(const std::shared_ptr<Key> &key) override;

    std::shared_ptr<CalypsoSAMChip> getSAMChip() const;
    void setSAMChip(std::shared_ptr<CalypsoSAMChip> chip);

  protected:
    void serializeSettings(boost::property_tree::ptree &node) override;
    void unSerializeSettings(boost::property_tree::ptree &node) override;

    void setConnectedChip(const std::shared_ptr<Chip> &chip,
                          const std::shared_ptr<ISO7816ReaderUnit> &readerUnit) override;
    void resetConnectedChip() override;

  private:
    std::shared_ptr<CalypsoSAMChip> chip_;
};
}

#endif /* LOGICALACCESS_CALYPSOSAMKEYSTORAGECONTEXT_HPP */
