#include "sessionpool.hpp"

#include "cppkcs11/cppkcs11.hpp"
#include "cppkcs11/services/crypto_service.hpp"
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/services/pkcs_connection.hpp>
#include <boost/config.hpp>

namespace logicalaccess
{
namespace
{
class PooledPKCSConnection : public PKCSConnection
{
  public:
    explicit PooledPKCSConnection(std::shared_ptr<SessionPool> pool)
        : pool_(std::move(pool))
    {
    }

    void open() override
    {
        pool_->open();
    }

    bool isOpen() const override
    {
        return pool_->isOpen();
    }

    ByteVector aesEncrypt(const ByteVector &data, const ByteVector &iv,
                          const ByteVector &keyId) override
    {
        return pool_->run(keyId, [&](cppkcs::Session &session, const cppkcs::Object &key) {
            return cppkcs::CryptoService(session).aes_encrypt(
                cppkcs::SecureString(data.data(), data.size()), iv, key);
        });
    }

    ByteVector aesDecrypt(const ByteVector &data, const ByteVector &iv,
                          const ByteVector &keyId) override
    {
        return pool_->run(keyId, [&](cppkcs::Session &session, const cppkcs::Object &key) {
            const auto clear = cppkcs::CryptoService(session).aes_decrypt(data, iv, key);
            return ByteVector(clear.data(), clear.data() + clear.size());
        });
    }

  private:
    const std::shared_ptr<SessionPool> pool_;
};

/**
 * Get a loaded and initialized PKCS#11 library.
 *
 * Libraries stay loaded until the process ends: it is not safe to unload them while it
 * exits, and loading them again can be slow.
 */
std::shared_ptr<cppkcs::Library> getLibrary(const std::string &path)
{
    static auto &mutex     = *new std::mutex;
    static auto &libraries = *new std::map<std::string, std::shared_ptr<cppkcs::Library>>;

    std::lock_guard<std::mutex> lock(mutex);
    const auto known = libraries.find(path);
    if (known != libraries.end())
        return known->second;

    auto library = cppkcs::Library::load(path);
    if (!library->initialize())
        LOG(LogLevel::INFOS) << "The PKCS#11 library is already initialized: " << path;
    libraries[path] = library;
    return library;
}
}
}

extern "C" {

BOOST_SYMBOL_EXPORT char *getLibraryName()
{
    return (char *)"PKCSConnection";
}

BOOST_SYMBOL_EXPORT void
getPKCSConnection(std::shared_ptr<logicalaccess::PKCSConnection> &connection,
                  const std::string &libraryPath, size_t slotId, const std::string &password)
{
    connection = std::make_shared<logicalaccess::PooledPKCSConnection>(
        logicalaccess::SessionPool::get(logicalaccess::getLibrary(libraryPath),
                                        static_cast<CK_SLOT_ID>(slotId), password));
}
}
