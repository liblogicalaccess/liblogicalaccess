#pragma once

#include "pkcs11.h"

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/services/pkcs_connection.hpp>

#include <memory>
#include <string>
#include <vector>

namespace logicalaccess
{
/**
 * The part of PKCS#11 that the plugin needs: log in to a token, and use its AES keys.
 */
namespace pkcs11
{
/**
 * Error reported by a PKCS#11 library.
 */
class Error : public LibLogicalAccessException
{
  public:
    Error(const std::string &operation, CK_RV code);

    /**
     * The PKCS#11 error (CKR_*).
     */
    CK_RV code() const
    {
        return code_;
    }

  private:
    CK_RV code_;
};

/**
 * A session with a token. It is closed when this object is destroyed.
 *
 * PKCS#11 allows a single operation at a time per session.
 */
class Session
{
  public:
    /**
     * @param readWrite Whether the session can change what the token contains.
     */
    Session(const CK_FUNCTION_LIST &functions, CK_SLOT_ID slot, bool readWrite);
    ~Session();

    Session(const Session &)            = delete;
    Session &operator=(const Session &) = delete;

    /**
     * Log in as the normal user.
     */
    void login(const std::string &password);
    void logout();

    /**
     * Get the first key that has the given CKA_ID, or CK_INVALID_HANDLE if there is none.
     */
    CK_OBJECT_HANDLE findKey(const ByteVector &id);

    /**
     * Get the objects that have all the given attributes.
     */
    std::vector<CK_OBJECT_HANDLE> findObjects(const PKCSAttributes &attributes);

    /**
     * Get attributes of an object, without the ones that are unavailable.
     */
    PKCSAttributes getAttributes(CK_OBJECT_HANDLE object, const std::vector<unsigned long> &types);

    /**
     * \brief Create an AES key in the token. Its value can't be read.
     * \param id The CKA_ID of the key.
     * \param length 16, 24 or 32 bytes.
     * \param label The CKA_LABEL of the key.
     */
    void generateAesKey(const ByteVector &id, size_t length, const std::string &label);
    void importAesKey(const ByteVector &id, const ByteVector &value, const std::string &label);

    /**
     * Delete the only secret key that has the given CKA_ID.
     */
    void deleteKey(const ByteVector &id);

    /**
     * AES-CBC, without padding.
     */
    ByteVector aesEncrypt(const ByteVector &data, const ByteVector &iv, CK_OBJECT_HANDLE key);
    ByteVector aesDecrypt(const ByteVector &data, const ByteVector &iv, CK_OBJECT_HANDLE key);

  private:
    const CK_FUNCTION_LIST &functions_;
    CK_SESSION_HANDLE handle_ = CK_INVALID_HANDLE;
};

/**
 * A loaded and initialized PKCS#11 library. It can be used by several threads.
 */
class Library
{
  public:
    /**
     * Get a library, and load it the first time.
     *
     * Libraries stay loaded until the process ends: it is not safe to unload them while it
     * exits, and loading them again can be slow.
     */
    static std::shared_ptr<Library> get(const std::string &path);

    /**
     * \brief Open a session on a slot.
     * \param slot The slot of the token.
     * \param readWrite Whether the session can change what the token contains.
     */
    std::unique_ptr<Session> openSession(CK_SLOT_ID slot, bool readWrite) const;

    std::vector<PKCSSlot> getSlots() const;

  private:
    explicit Library(const CK_FUNCTION_LIST &functions);

    const CK_FUNCTION_LIST &functions_;
};
}
}
