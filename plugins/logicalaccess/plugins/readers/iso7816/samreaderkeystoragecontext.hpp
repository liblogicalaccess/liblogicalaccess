/**
 * \file samreaderkeystoragecontext.hpp
 * \brief Connection to a SAM in an ISO7816 reader.
 */

#ifndef LOGICALACCESS_SAMREADERKEYSTORAGECONTEXT_HPP
#define LOGICALACCESS_SAMREADERKEYSTORAGECONTEXT_HPP

#include <logicalaccess/cards/keystoragecontext.hpp>
#include <logicalaccess/plugins/readers/iso7816/lla_readers_iso7816_api.hpp>

namespace logicalaccess
{
class Chip;
class ISO7816ReaderProvider;
class ISO7816ReaderUnit;

/**
 * \brief Connection to a SAM of any type, in an ISO7816 reader.
 *
 * Unlike other contexts, it is required by default, and it must be opened before using a key.
 */
class LLA_READERS_ISO7816_API SAMReaderKeyStorageContext : public KeyStorageContext
{
  public:
    explicit SAMReaderKeyStorageContext(std::string name = "");

    /**
     * \brief The name of the reader of the SAM.
     */
    std::string getSAMReaderName() const;
    void setSAMReaderName(const std::string &name);

    /**
     * \brief Check that the SAM reader is available before use. True by default. This should
     * be disabled for network-based readers.
     */
    bool getCheckSAMReaderIsAvailable() const;
    void setCheckSAMReaderIsAvailable(bool check);

    /**
     * \brief Connect to the SAM reader when opening the context. True by default.
     */
    bool getAutoConnectToSAMReader() const;
    void setAutoConnectToSAMReader(bool autoConnect);

    /**
     * \brief The provider that creates the SAM reader. It is not kept alive.
     *
     * An ISO7816 reader unit gives its own to the contexts of its configuration that have none.
     */
    std::shared_ptr<ISO7816ReaderProvider> getReaderProvider() const;
    void setReaderProvider(std::shared_ptr<ISO7816ReaderProvider> provider);

    /**
     * \brief Connect to the SAM, even if it is already connected.
     */
    void open() override;

    /**
     * \brief Disconnect from the SAM. Its reader unit is kept for the next connection.
     */
    void close() override;

    std::shared_ptr<ISO7816ReaderUnit> getSAMReaderUnit() const;
    void setSAMReaderUnit(std::shared_ptr<ISO7816ReaderUnit> readerUnit);

  protected:
    /**
     * \brief Use the SAM that was found, or throw if it isn't the expected one.
     */
    virtual void setConnectedChip(const std::shared_ptr<Chip> &chip,
                                  const std::shared_ptr<ISO7816ReaderUnit> &readerUnit) = 0;

    /**
     * \brief Forget the SAM.
     */
    virtual void resetConnectedChip() = 0;

  private:
    std::shared_ptr<ISO7816ReaderUnit> findReaderUnit() const;

    std::string readerName_;
    bool checkReader_ = true;
    bool autoConnect_ = true;

    std::weak_ptr<ISO7816ReaderProvider> provider_;
    std::shared_ptr<ISO7816ReaderUnit> readerUnit_;

    // PC/SC context of the SAM reader, reused by the next connection.
    std::string clientContext_;
};
}

#endif /* LOGICALACCESS_SAMREADERKEYSTORAGECONTEXT_HPP */
