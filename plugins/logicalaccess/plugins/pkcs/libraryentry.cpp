#include "sessionpool.hpp"

#include <logicalaccess/services/pkcs_connection.hpp>
#include <boost/config.hpp>

#include <openssl/crypto.h>

#include <mutex>

namespace logicalaccess
{
namespace
{
class PooledPKCSConnection : public PKCSConnection
{
  public:
    PooledPKCSConnection(std::shared_ptr<pkcs11::Library> library, CK_SLOT_ID slot,
                         const std::string &password)
        : library_(std::move(library))
        , slot_(slot)
        , password_(password)
    {
    }

    ~PooledPKCSConnection() override
    {
        wipePassword();
    }

    void open() override
    {
        pool()->open();
    }

    bool isOpen() const override
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return pool_ && pool_->isOpen();
    }

    ByteVector aesEncrypt(const ByteVector &data, const ByteVector &iv,
                          const ByteVector &keyId) override
    {
        return pool()->run(keyId, [&](pkcs11::Session &session, CK_OBJECT_HANDLE key) {
            return session.encrypt(CKM_AES_CBC, data, iv, key);
        });
    }

    ByteVector aesDecrypt(const ByteVector &data, const ByteVector &iv,
                          const ByteVector &keyId) override
    {
        return pool()->run(keyId, [&](pkcs11::Session &session, CK_OBJECT_HANDLE key) {
            return session.decrypt(CKM_AES_CBC, data, iv, key);
        });
    }

    ByteVector tripleDESEncrypt(const ByteVector &data, const ByteVector &iv,
                                const ByteVector &keyId) override
    {
        return pool()->run(keyId, [&](pkcs11::Session &session, CK_OBJECT_HANDLE key) {
            return session.encrypt(CKM_DES3_CBC, data, iv, key);
        });
    }

    ByteVector tripleDESDecrypt(const ByteVector &data, const ByteVector &iv,
                                const ByteVector &keyId) override
    {
        return pool()->run(keyId, [&](pkcs11::Session &session, CK_OBJECT_HANDLE key) {
            return session.decrypt(CKM_DES3_CBC, data, iv, key);
        });
    }

    ByteVector ecdsaSign(const ByteVector &digest, const ByteVector &keyId) override
    {
        return pool()->run(
            keyId,
            [&](pkcs11::Session &session, CK_OBJECT_HANDLE key) {
                return session.sign(digest, key);
            },
            &pkcs11::Session::findPrivateKey);
    }

    ByteVector getECPublicKey(const ByteVector &keyId) override
    {
        return pool()->run(
            keyId,
            [&](pkcs11::Session &session, CK_OBJECT_HANDLE key) {
                return session.getECPublicKey(keyId, key);
            },
            &pkcs11::Session::findPrivateKey);
    }

    void generateAesKey(const ByteVector &keyId, size_t length, const std::string &label) override
    {
        pool()->createKey(keyId, [&](pkcs11::Session &session) {
            session.generateAesKey(keyId, length, label);
        });
    }

    void importAesKey(const ByteVector &keyId, const ByteVector &value,
                      const std::string &label) override
    {
        pool()->createKey(keyId, [&](pkcs11::Session &session) {
            session.importAesKey(keyId, value, label);
        });
    }

    void deleteKey(const ByteVector &keyId) override
    {
        pool()->deleteKey(keyId);
    }

    std::vector<PKCSAttributes> findObjects(const PKCSAttributes &attributes,
                                            const std::vector<unsigned long> &types) override
    {
        return pool()->findObjects(attributes, types);
    }

    std::vector<PKCSSlot> getSlots() override
    {
        return library_->getSlots();
    }

    void logout() override
    {
        pool()->logout();
    }

  private:
    /// Only when it is needed, as the slots can be listed without a valid slot or password.
    std::shared_ptr<SessionPool> pool()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!pool_)
        {
            pool_ = SessionPool::get(library_, slot_, password_);
            wipePassword();
        }
        return pool_;
    }

    void wipePassword()
    {
        if (!password_.empty())
            OPENSSL_cleanse(&password_[0], password_.size());
    }

    const std::shared_ptr<pkcs11::Library> library_;
    const CK_SLOT_ID slot_;

    mutable std::mutex mutex_;
    /// Until the pool has it.
    std::string password_;
    std::shared_ptr<SessionPool> pool_;
};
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
        logicalaccess::pkcs11::Library::get(libraryPath), static_cast<CK_SLOT_ID>(slotId),
        password);
}
}
