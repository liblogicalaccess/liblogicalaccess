/**
 * \file iso7816readerunit.hpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief PC/SC Reader unit.
 */

#ifndef LOGICALACCESS_ISO7816READERUNIT_HPP
#define LOGICALACCESS_ISO7816READERUNIT_HPP

#include <logicalaccess/readerproviders/readerunit.hpp>
#include <logicalaccess/plugins/readers/iso7816/iso7816readerunitconfiguration.hpp>
#include <logicalaccess/plugins/readers/iso7816/samkeystoragecontext.hpp>
#include <logicalaccess/cards/readermemorykeystorage.hpp>
#include <logicalaccess/readerproviders/readerunit.hpp>

namespace logicalaccess
{
class Chip;
class SAMChip;
class ISO7816ReaderProvider;

/**
 * \brief The ISO7816 reader unit class.
 */
class LLA_READERS_ISO7816_API ISO7816ReaderUnit : public ReaderUnit
{
  public:
    explicit ISO7816ReaderUnit(std::string rpt);

    virtual ~ISO7816ReaderUnit();
    /**
     * \brief Wait for a card insertion.
     * \return True if a card was inserted, false otherwise. If a card was inserted, the
     * name of the reader on which the insertion was detected is accessible with
     * getReader().
     * \warning If the card is already connected, then the method always fail.
     */
    bool waitInsertion(unsigned int /*maxwait*/) override
    {
        return true;
    }

    /**
     * \brief Wait for a card removal.
     * \return True if a card was removed, false otherwise. If a card was removed, the
     * name of the reader on which the removal was detected is accessible with
     * getReader().
     */
    bool waitRemoval(unsigned int /*maxwait*/) override
    {
        return true;
    }

    /**
     * \brief Check if the card is connected.
     * \return True if the card is connected, false otherwise.
     */
    bool isConnected() override
    {
        return true;
    }

    /**
     * \brief Set the forced card type.
     */
    void setCardType(std::string /*cardType*/) override
    {
    }

    /**
     * \brief Get the first and/or most accurate chip found.
     * \return The single chip.
     */
    std::shared_ptr<Chip> getSingleChip() override;

    /**
     * \brief Get chip available in the RFID rang.
     * \return The chip list.
     */
    std::vector<std::shared_ptr<Chip>> getChipList() override;

    /**
     * \brief Connect to the card.
     * \return True if the card was connected without error, false otherwise.
     *
     * If the card handle was already connected, connect() first call disconnect(). If you
     * intend to do a reconnection, call reconnect() instead.
     */
    bool connect() override
    {
        return true;
    }

    /**
     * \brief Disconnect from the card.
     */
    void disconnect() override
    {
    }

    bool reconnect(int action) override;

    /**
     * \brief Connect to the reader. Implicit connection on first command sent.
     * \return True if the connection succeeded.
     */
    bool connectToReader() override;

    /**
     * \brief Disconnect from reader.
     */
    void disconnectFromReader() override;

    virtual void reloadReaderConfiguration();

    /**
    * \brief Set the client context.
    * \param context The context.
    */
    virtual void setContext(const std::string &context);

    /**
    * \brief Get the client context.
    * \return The context.
    */
    virtual std::string getContext();

    /**
     * \brief Get the reader unit name.
     * \return The reader unit name.
     */
    std::string getName() const override
    {
        return "";
    }

    /**
     * \brief Get a string hexadecimal representation of the reader serial number
     * \return The reader serial number or an empty string on error.
     */
    std::string getReaderSerialNumber() override
    {
        return "";
    }

    std::shared_ptr<CardProbe> createCardProbe() override
    {
        return nullptr;
    }

    /**
     * \brief Keep the card for this program, if the reader can be used by several ones.
     * \return An object that releases the card when it is destroyed. It is null if there is
     * nothing to do.
     */
    virtual std::shared_ptr<void> lockCard()
    {
        return nullptr;
    }

    /**
     * \brief Get the SAM chip of the SAMKeyStorageContext that has an empty name.
     */
    virtual std::shared_ptr<SAMChip> getSAMChip();

    /**
     * \brief Set the SAM chip of the SAMKeyStorageContext that has an empty name.
     *
     * If there is none, one is added to the configuration, that does not connect to a SAM.
     */
    virtual void setSAMChip(std::shared_ptr<SAMChip> t);

    /**
     * \brief Get the SAM reader unit of the SAMKeyStorageContext that has an empty name.
     */
    virtual std::shared_ptr<ISO7816ReaderUnit> getSAMReaderUnit();

    /**
     * \brief Set the SAM reader unit of the SAMKeyStorageContext that has an empty name.
     *
     * If there is none, one is added as setSAMChip() does.
     */
    virtual void setSAMReaderUnit(std::shared_ptr<ISO7816ReaderUnit> t);

    /**
     * \brief Unlock a SAM inserted in this reader, with the settings of setOwnSAMContext(), or
     * else the ones of the SAMKeyStorageContext that has an empty name.
     */
    void unlockSAM(std::shared_ptr<Chip> samchip);

    /**
     * \brief Set the context that uses the SAM inserted in this reader. It is not kept alive.
     */
    virtual void setOwnSAMContext(std::shared_ptr<SAMKeyStorageContext> context);

  protected:
    std::shared_ptr<ResultChecker> createDefaultResultChecker() const override;

    /**
    * \brief Get the ISO7816 reader provider.
    * \return The ISO7816 reader provider.
    */
    std::shared_ptr<ISO7816ReaderProvider> getISO7816ReaderProvider() const;

    /**
     * \brief Get the ISO7816 reader unit configuration.
     * \return The ISO7816 reader unit configuration.
     */
    std::shared_ptr<ISO7816ReaderUnitConfiguration> getISO7816Configuration()
    {
        return std::dynamic_pointer_cast<ISO7816ReaderUnitConfiguration>(
            getConfiguration());
    }

    /**
     * \brief Give the reader provider to the SAM contexts, as they need it to connect.
     */
    void openKeyStorageContexts() override;

    /**
     * \brief Get the SAM contexts of the configuration.
     */
    std::vector<std::shared_ptr<SAMKeyStorageContext>> getSAMContexts() const;

    /**
     * \brief See setOwnSAMContext().
     */
    std::weak_ptr<SAMKeyStorageContext> d_own_sam_context;

    /**
     * \brief The client context.
     */
    std::string d_client_context;
};
}

#endif