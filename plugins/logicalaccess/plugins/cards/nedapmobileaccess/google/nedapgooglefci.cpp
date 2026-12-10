#include <logicalaccess/plugins/cards/nedapmobileaccess/google/nedapgooglefci.hpp>
#include <logicalaccess/plugins/cards/nedapmobileaccess/google/nedapgoogletimestamp.hpp>

#include <logicalaccess/plugins/cards/nedapmobileaccess/nedapconstants.hpp>

#include <algorithm>

namespace logicalaccess
{

NedapFCIProtectionMode NedapGoogleFCIParser::detectFCIFormat(const std::vector<std::uint8_t> &data)
{
    if (data.empty())
        return NedapFCIProtectionMode::Unknown;

    switch (data[0])
    {
    case NedapConstants::FCI::PLAIN_TAG: return NedapFCIProtectionMode::Plain;

    case NedapConstants::FCI::ENCRYPTED_TAG: return NedapFCIProtectionMode::Encrypted;

    default: return NedapFCIProtectionMode::Unknown;
    }
}

bool NedapGoogleFCIParser::parse(const std::vector<std::uint8_t> &plaintext, NedapGoogleFCI &information)
{
    if (plaintext.size() != NedapConstants::FCI::PLAIN_FCI_SIZE)
        return false;

    // Fixed layout : 6F | len | 85 | len | info | PDCap1 | UID | version | issuance | expiration
    if (plaintext[0] != NedapConstants::FCI::PLAIN_TAG ||
        plaintext[1] != static_cast<std::uint8_t>(NedapConstants::FCI::OUTER_PAYLOAD_SIZE) ||
        plaintext[2] != NedapConstants::FCI::PAYLOAD_TAG ||
        plaintext[3] != static_cast<std::uint8_t>(NedapConstants::FCI::PLAIN_PAYLOAD_SIZE))
        return false;

    auto it = plaintext.begin() + NedapConstants::FCI::OUTER_HEADER_SIZE + NedapConstants::FCI::PAYLOAD_HEADER_SIZE;

    const auto readInto = [&it](auto &field) {
        std::copy_n(it, field.size(), field.begin());
        it += field.size();
    };

    NedapGoogleFCI parsed;

    parsed.info = *it++;
    readInto(parsed.pdCap1);
    readInto(parsed.uid);
    parsed.versionIdentifier = *it++;
    readInto(parsed.issuanceTimestampBytes);
    readInto(parsed.expirationTimestampBytes);

    parsed.issuanceTimestamp   = NedapGoogleTimestampValidator::decodeTimestamp(parsed.issuanceTimestampBytes);
    parsed.expirationTimestamp = NedapGoogleTimestampValidator::decodeTimestamp(parsed.expirationTimestampBytes);

    if (!validate(parsed))
        return false;

    information = parsed;

    return true;
}

bool NedapGoogleFCIParser::validate(const NedapGoogleFCI &information)
{
    // Validate supported MIFARE 2GO profile
    if (information.info != NedapConstants::FCI::EXPECTED_INFO ||
        information.pdCap1[0] != NedapConstants::FCI::EXPECTED_PDCAP1_1 ||
        information.pdCap1[1] != NedapConstants::FCI::EXPECTED_PDCAP1_2)
        return false;

    // Timestamp ordering and validity are not checked here.
    // This parser only validates the FCI structure and supported profile.

    return true;
}

} // namespace logicalaccess