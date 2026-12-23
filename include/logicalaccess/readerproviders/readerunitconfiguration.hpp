/**
 * \file readerunitconfiguration.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Reader unit configuration.
 */

#ifndef LOGICALACCESS_READERUNITCONFIGURATION_HPP
#define LOGICALACCESS_READERUNITCONFIGURATION_HPP

#include <logicalaccess/lla_core_api.hpp>
#include <logicalaccess/xmlserializable.hpp>
#include <memory>

namespace logicalaccess
{
class KeyStorageContextRegistry;

/**
 * \brief The reader unit configuration base class. Describe the configuration for a
 * reader unit.
 */
class LLA_CORE_API ReaderUnitConfiguration : public XmlSerializable
{
  public:
    /**
     * \brief Constructor.
     */
    explicit ReaderUnitConfiguration(std::string rpt);

    /**
     * \brief Destructor.
     */
    virtual ~ReaderUnitConfiguration();

    /**
     * \brief Get the reader provider type.
     * \return The reader provider type.
     */
    std::string getRPType() const;

    /**
     * \brief Reset the configuration to the default one.
     */
    virtual void resetConfiguration() = 0;

    /**
     * \brief Get the connections to the key stores used by the keys, such as PKCS#11 tokens.
     *
     * The reader unit opens them when it connects to the reader and closes them when it
     * disconnects. They are serialized with the reader unit, not with this object.
     */
    std::shared_ptr<KeyStorageContextRegistry> getKeyStorageContexts() const;

    /**
     * \brief Share the contexts of another configuration.
     */
    void setKeyStorageContexts(std::shared_ptr<KeyStorageContextRegistry> contexts);

  protected:
    /**
     * \brief The associated reader provider type for the reader unit configuration.
     */
    std::string d_readerProviderType;

  private:
    // Never null.
    std::shared_ptr<KeyStorageContextRegistry> d_keyStorageContexts;
};
}

#endif