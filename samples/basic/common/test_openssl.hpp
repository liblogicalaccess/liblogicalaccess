#pragma once

/**
 * \file test_openssl.hpp
 * \brief Shared OpenSSL diagnostics, RAII wrappers and EC key helpers for the basic_* test suites linking OpenSSL.
 */

#include <openssl/core_names.h>
#include <openssl/ec.h>
#include <openssl/err.h>
#include <openssl/evp.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace basic_test
{

/** \brief Drains the OpenSSL error queue : "error 1 | error 2 | ..." */
inline std::string opensslErrorString()
{
    std::ostringstream stream;
    bool first = true;

    while (const unsigned long error = ERR_get_error())
    {
        std::array<char, 256> buffer{};

        ERR_error_string_n(error, buffer.data(), buffer.size());

        if (!first)
            stream << " | ";

        stream << buffer.data();
        first = false;
    }

    return first ? "No OpenSSL error available" : stream.str();
}

/** \brief Throws std::runtime_error("operation : <OpenSSL error queue>"). */
[[noreturn]] inline void opensslFailure(const std::string &operation)
{
    throw std::runtime_error(operation + " : " + opensslErrorString());
}

// ----------------------------------------
// RAII
// ----------------------------------------

// Test-only ownership wrappers : the production classes own their OpenSSL objects themselves

/** \brief EVP_PKEY deleter for std::unique_ptr. */
struct EVPKeyDeleter
{
    void operator()(EVP_PKEY *key) const noexcept
    {
        if (key != nullptr)
            EVP_PKEY_free(key);
    }
};

/** \brief EVP_PKEY_CTX deleter for std::unique_ptr. */
struct EVPKeyContextDeleter
{
    void operator()(EVP_PKEY_CTX *context) const noexcept
    {
        if (context != nullptr)
            EVP_PKEY_CTX_free(context);
    }
};

using EVPKeyPtr        = std::unique_ptr<EVP_PKEY, EVPKeyDeleter>;
using EVPKeyContextPtr = std::unique_ptr<EVP_PKEY_CTX, EVPKeyContextDeleter>;

// ----------------------------------------
// EC keys
// ----------------------------------------

/** \brief Generates an EC key pair on the given curve (throws std::runtime_error on OpenSSL failure). */
inline EVPKeyPtr generateECKey(int curveNID)
{
    EVPKeyContextPtr context(EVP_PKEY_CTX_new_id(EVP_PKEY_EC, nullptr));

    if (!context)
        opensslFailure("EVP_PKEY_CTX_new_id(EVP_PKEY_EC)");

    if (EVP_PKEY_keygen_init(context.get()) != 1)
        opensslFailure("EVP_PKEY_keygen_init");

    if (EVP_PKEY_CTX_set_ec_paramgen_curve_nid(context.get(), curveNID) != 1)
        opensslFailure("EVP_PKEY_CTX_set_ec_paramgen_curve_nid");

    EVP_PKEY *generated = nullptr;

    if (EVP_PKEY_keygen(context.get(), &generated) != 1)
        opensslFailure("EVP_PKEY_keygen");

    if (generated == nullptr)
        opensslFailure("EVP_PKEY_keygen returned null key");

    return EVPKeyPtr(generated);
}

/** \brief Returns false when this OpenSSL build cannot generate keys on the curve (e.g. Brainpool disabled). */
inline bool canGenerateCurve(int curveNID)
{
    try
    {
        return static_cast<bool>(generateECKey(curveNID));
    }
    catch (const std::runtime_error &) // opensslFailure() : curve unsupported by this OpenSSL build
    {
        ERR_clear_error();
        return false;
    }
}

/** \brief Uncompressed public point (04 || X || Y) of an EC key. */
inline std::vector<std::uint8_t> getUncompressedPublicPoint(EVP_PKEY *key)
{
    if (key == nullptr)
        throw std::invalid_argument("getUncompressedPublicPoint : null key");

    std::size_t required = 0U;

    if (EVP_PKEY_get_octet_string_param(key, OSSL_PKEY_PARAM_PUB_KEY, nullptr, 0, &required) != 1)
        opensslFailure("EVP_PKEY_get_octet_string_param(size)");

    if (required == 0U)
        throw std::runtime_error("EC public point is empty");

    std::vector<std::uint8_t> result(required);
    std::size_t written = 0U;

    if (EVP_PKEY_get_octet_string_param(key, OSSL_PKEY_PARAM_PUB_KEY, result.data(), result.size(), &written) != 1)
        opensslFailure("EVP_PKEY_get_octet_string_param");

    result.resize(written);

    return result;
}

} // namespace basic_test
