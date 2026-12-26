/**
 * \file alirocbor.hpp
 * \brief CBOR data (RFC 8949) of the Aliro documents.
 */

#ifndef LOGICALACCESS_ALIROCBOR_HPP
#define LOGICALACCESS_ALIROCBOR_HPP

#include <logicalaccess/lla_fwd.hpp>
#include <logicalaccess/plugins/cards/aliro/lla_cards_aliro_api.hpp>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace logicalaccess
{
/**
 * \brief A CBOR value. Its getters throw if it has another type.
 */
class LLA_CARDS_ALIRO_API CborValue
{
  public:
    /**
     * \brief Decode a value. Throws if it is malformed, followed by other data, has a map with
     * twice the same key, or uses indefinite lengths or floating-point numbers, which Aliro
     * doesn't.
     */
    static CborValue decode(const ByteVector &data);

    bool isMap() const;
    bool isArray() const;
    bool isNull() const;
    bool isBytes() const;

    int64_t getInteger() const;
    /// An integer that isn't negative.
    uint64_t getUnsigned() const;
    bool getBoolean() const;
    const ByteVector &getBytes() const;
    std::string getText() const;
    const std::vector<CborValue> &getArray() const;
    const std::vector<std::pair<CborValue, CborValue>> &getMap() const;

    /// The content of a tagged value.
    const CborValue &getTagged(uint64_t tag) const;

    /// A value of a map. find() returns nullptr if there is none, get() throws.
    const CborValue *find(const std::string &key) const;
    const CborValue *find(int64_t key) const;
    const CborValue &get(const std::string &key) const;
    const CborValue &get(int64_t key) const;

    /// The value as it was received.
    const ByteVector &getEncoded() const
    {
        return encoded_;
    }

    static ByteVector encodeUnsigned(uint64_t value);
    static ByteVector encodeBytes(const ByteVector &value);
    static ByteVector encodeText(const std::string &value);
    static ByteVector encodeBoolean(bool value);
    static ByteVector encodeTag(uint64_t tag, const ByteVector &value);
    /// The items are already encoded.
    static ByteVector encodeArray(const std::vector<ByteVector> &items);
    /// The keys and the values are already encoded. The keys are sorted.
    static ByteVector encodeMap(std::vector<std::pair<ByteVector, ByteVector>> items);

  private:
    static CborValue decode(const ByteVector &data, size_t &offset, unsigned int depth);
    void require(bool condition) const;

    unsigned char major_ = 0;
    uint64_t number_     = 0; /**< The value, length, tag or simple value */
    ByteVector bytes_;
    std::vector<CborValue> items_;
    std::vector<std::pair<CborValue, CborValue>> map_;
    ByteVector encoded_;
};
}

#endif /* LOGICALACCESS_ALIROCBOR_HPP */
