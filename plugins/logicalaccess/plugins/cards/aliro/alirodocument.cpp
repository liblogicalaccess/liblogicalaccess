/**
 * \file alirodocument.cpp
 * \brief Signed documents of Aliro.
 */

#include <logicalaccess/plugins/cards/aliro/alirodocument.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/aliro/alirocertificate.hpp>
#include <logicalaccess/plugins/cards/aliro/alirocrypto.hpp>
#include <logicalaccess/plugins/crypto/sha.hpp>
#include <logicalaccess/plugins/crypto/x509V3Certificate.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <openssl/x509v3.h>

#include <algorithm>
#include <ctime>

namespace logicalaccess
{
namespace
{
constexpr uint64_t TAG_DATE    = 0;
constexpr uint64_t TAG_ENCODED = 24;

constexpr int64_t HEADER_ALGORITHM   = 1;
constexpr int64_t HEADER_KEY_ID      = 4;
constexpr int64_t HEADER_CERTIFICATE = 33;
constexpr int64_t ES256              = -7;

/// An access document may be this late, compared to the last one.
constexpr uint64_t ACCESS_ITERATION_TOLERANCE = 8;

void check(bool condition, const std::string &message)
{
    EXCEPTION_ASSERT_WITH_LOG(condition, LibLogicalAccessException, message);
}

/// Seconds since 1970 of a UTC date.
int64_t toTime(int year, int month, int day, int hour, int minute, int second)
{
    static const int DAYS[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool isLeap       = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    check(year >= 1970 && month >= 1 && month <= 12 && day >= 1 &&
              day <= DAYS[month - 1] + (isLeap && month == 2 ? 1 : 0) && hour >= 0 &&
              hour < 24 && minute >= 0 && minute < 60 && second >= 0 && second < 60,
          "Bad date in the Aliro document.");
    int64_t days = 0;
    for (int y = 1970; y < year; ++y)
        days += (y % 4 == 0 && y % 100 != 0) || y % 400 == 0 ? 366 : 365;
    for (int m = 1; m < month; ++m)
        days += DAYS[m - 1] + (isLeap && m == 2 ? 1 : 0);
    return (((days + day - 1) * 24 + hour) * 60 + minute) * 60 + second;
}

/// Such as 2024-06-01T13:30:02Z.
int64_t parseDate(const CborValue &value)
{
    const auto text            = value.getTagged(TAG_DATE).getText();
    const std::string expected = "dddd-dd-ddTdd:dd:ddZ";
    bool isValid               = text.size() == expected.size();
    for (size_t i = 0; isValid && i < text.size(); ++i)
        isValid = expected[i] == 'd' ? text[i] >= '0' && text[i] <= '9' : text[i] == expected[i];
    check(isValid, "Bad date in the Aliro document.");
    const auto number = [&text](size_t offset, size_t size) {
        return std::stoi(text.substr(offset, size));
    };
    return toTime(number(0, 4), number(5, 2), number(8, 2), number(11, 2), number(14, 2),
                  number(17, 2));
}

int64_t toTime(const ASN1_TIME *date)
{
    std::tm time = {};
    check(date && ASN1_TIME_to_tm(date, &time) == 1, "Bad date in the Aliro certificate.");
    return toTime(time.tm_year + 1900, time.tm_mon + 1, time.tm_mday, time.tm_hour,
                  time.tm_min, time.tm_sec);
}

ByteVector getKeyId(const ByteVector &publicKey)
{
    const std::string label = "key-identifier";
    ByteVector data(label.begin(), label.end());
    data.insert(data.end(), publicKey.begin(), publicKey.end());
    auto hash = openssl::SHA256Hash(data);
    hash.resize(8);
    return hash;
}

ByteVector parseDeviceKey(const CborValue &key)
{
    check(key.get(1).getInteger() == 2 && key.get(-1).getInteger() == 1,
          "The key of the Aliro credential must be on P-256.");
    ByteVector result = {0x04};
    for (const auto coordinate : {-2, -3})
    {
        const auto &bytes = key.get(coordinate).getBytes();
        result.insert(result.end(), bytes.begin(), bytes.end());
    }
    return result;
}
}

std::vector<AliroDocument> AliroDocument::fromResponse(const ByteVector &response)
{
    const auto data = CborValue::decode(response);
    check(data.get("1").getText() == "1.0", "Unknown version of the Aliro documents.");
    check(data.get("3").getUnsigned() == 0, "The phone refused to give its documents.");

    std::vector<AliroDocument> documents;
    const auto list = data.find("2");
    if (!list)
        return documents;
    for (const auto &item : list->getArray())
    {
        AliroDocument document;
        document.type_           = item.get("5").getText();
        const auto &issuerSigned = item.get("1");
        document.signature_      = issuerSigned.get("2").getArray();
        check(document.signature_.size() == 4, "Bad signature of the Aliro document.");
        if (const auto nameSpaces = issuerSigned.find("1"))
        {
            // The only namespace has the name of the document.
            if (const auto items = nameSpaces->find(document.type_))
                document.items_ = items->getArray();
        }
        documents.push_back(std::move(document));
    }
    return documents;
}

ByteVector AliroDocument::findIssuer(const AliroTrustedIssuers &issuers,
                                     const CborValue &header, int64_t signatureTime,
                                     const AliroTime &time) const
{
    if (const auto keyId = header.find(HEADER_KEY_ID))
    {
        for (const auto &key : issuers.publicKeys)
        {
            if (getKeyId(key) == keyId->getBytes())
                return key;
        }
    }

    const auto chain = header.find(HEADER_CERTIFICATE);
    check(chain != nullptr, "The issuer of the Aliro document isn't trusted.");
    check(chain->isBytes() || !chain->getArray().empty(),
          "The certificate of the Aliro document is missing.");
    const auto certificate =
        chain->isBytes() ? chain->getBytes() : chain->getArray().front().getBytes();
    const auto key = aliro::getCertificatePublicKey(certificate);
    if (std::find(issuers.publicKeys.begin(), issuers.publicKeys.end(), key) !=
        issuers.publicKeys.end())
        return key;

    check(std::any_of(issuers.authorities.begin(), issuers.authorities.end(),
                      [&certificate](const ByteVector &authority) {
                          return aliro::verifyCertificate(certificate, authority);
                      }),
          "The issuer of the Aliro document isn't trusted.");
    X509V3Certificate x509(certificate);
    // Fills the cache of the extensions, and tells if one is malformed.
    const auto flags = X509_get_extension_flags(x509.getX509());
    check(!(flags & (EXFLAG_INVALID | EXFLAG_CRITICAL)) && (flags & EXFLAG_KUSAGE) &&
              X509_get_key_usage(x509.getX509()) == KU_DIGITAL_SIGNATURE,
          "The certificate can't be the one of an Aliro issuer.");
    const auto begin = toTime(X509_get0_notBefore(x509.getX509()));
    const auto end   = toTime(X509_get0_notAfter(x509.getX509()));
    check(begin <= signatureTime && signatureTime <= end,
          "The Aliro document was signed out of the validity of its certificate.");
    check(!time.known || (begin <= time.utc && time.utc <= end),
          "The certificate of the issuer of the Aliro document isn't valid now.");
    return key;
}

void AliroDocument::readElements(const CborValue &signedDigests)
{
    const auto &digests = signedDigests.get(type_);
    for (const auto &item : items_)
    {
        const auto element = CborValue::decode(item.getTagged(TAG_ENCODED).getBytes());
        const auto &digest = digests.get(element.get("1").getInteger()).getBytes();
        check(digest == openssl::SHA256Hash(item.getEncoded()),
              "An element of the Aliro document was changed.");
        const auto name = element.get("3").getText();
        check(elements_.emplace(name, element.get("4")).second,
              "The Aliro document has twice the same element.");
    }
    check(!elements_.empty(), "The Aliro document has no element.");
}

void AliroDocument::verify(const AliroTrustedIssuers &issuers,
                           const ByteVector &credentialPublicKey, const AliroTime &time,
                           uint64_t iteration)
{
    verified_ = false;
    elements_.clear();
    const bool isAccess = type_ == ALIRO_ACCESS_DOCUMENT;
    check(isAccess || type_ == ALIRO_REVOCATION_DOCUMENT, "Unknown type of Aliro document.");

    const auto &protectedHeader = signature_[0].getBytes();
    const auto &payload         = signature_[2].getBytes();
    check(CborValue::decode(protectedHeader).get(HEADER_ALGORITHM).getInteger() == ES256,
          "Unknown algorithm of the signature of the Aliro document.");
    const auto content =
        CborValue::decode(CborValue::decode(payload).getTagged(TAG_ENCODED).getBytes());
    const auto &validity     = content.get("6");
    const auto signatureTime = parseDate(validity.get("1"));

    issuerPublicKey_      = findIssuer(issuers, signature_[1], signatureTime, time);
    const auto signedData = CborValue::encodeArray(
        {CborValue::encodeText("Signature1"), CborValue::encodeBytes(protectedHeader),
         CborValue::encodeBytes({}), CborValue::encodeBytes(payload)});
    check(aliro::verify(issuerPublicKey_, signedData, signature_[3].getBytes()),
          "The signature of the Aliro document is wrong.");

    check(content.get("1").getText() == "1.0" && content.get("2").getText() == "SHA-256" &&
              content.get("5").getText() == type_,
          "Unknown content of the Aliro document.");
    if (isAccess)
        check(parseDeviceKey(content.get("4").get("1")) == credentialPublicKey,
              "The Aliro document is the one of another credential.");
    else
        check(!content.find("4"), "An Aliro revocation document has no credential.");

    const bool timeRequired = content.get("7").getBoolean();
    if (time.known)
        check(parseDate(validity.get("2")) <= time.utc &&
                  time.utc <= parseDate(validity.get("3")),
              "The Aliro document isn't valid now.");
    else
        check(!timeRequired, "The Aliro document requires a reader with a clock.");

    const auto field = validity.find("5");
    iteration_       = field ? field->getUnsigned() : 0;
    if (field)
        check(iteration_ >= iteration ||
                  (isAccess && iteration - iteration_ < ACCESS_ITERATION_TOLERANCE),
              "The Aliro document was replaced by a newer one.");

    readElements(content.get("3"));
    verified_ = true;
}

void AliroDocument::checkVerified() const
{
    check(verified_, "The Aliro document must be verified first.");
}

uint64_t AliroDocument::getIteration() const
{
    checkVerified();
    return iteration_;
}

ByteVector AliroDocument::getIssuerPublicKey() const
{
    checkVerified();
    return issuerPublicKey_;
}

const std::map<std::string, CborValue> &AliroDocument::getElements() const
{
    checkVerified();
    return elements_;
}

bool AliroDocument::isAllowed(const std::string &element, AliroAction action,
                              const AliroTime &time) const
{
    checkVerified();
    const auto it = elements_.find(element);
    if (type_ != ALIRO_ACCESS_DOCUMENT || it == elements_.end())
        return false;
    try
    {
        return AliroAccessData::fromElement(it->second).isAllowed(action, time);
    }
    catch (const LibLogicalAccessException &e)
    {
        LOG(LogLevel::WARNINGS) << "Bad Aliro access data : " << e.what();
        return false;
    }
}
}
