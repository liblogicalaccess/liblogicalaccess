#include <logicalaccess/plugins/cards/desfire/transactionresponse.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <algorithm>
#include <string>

namespace logicalaccess
{
namespace TransactionManagement
{

std::uint32_t decodeTransactionCounter(const TransactionCounter &tmc) noexcept
{
    return static_cast<std::uint32_t>(tmc[0]) |
           (static_cast<std::uint32_t>(tmc[1]) << 8U) |
           (static_cast<std::uint32_t>(tmc[2]) << 16U) |
           (static_cast<std::uint32_t>(tmc[3]) << 24U);
}

TransactionMACFileData decodeTransactionMAC(const ByteVector &data)
{
    EXCEPTION_ASSERT_WITH_LOG(data.size() == TMAC_SIZE, LibLogicalAccessException,
        "Invalid Transaction MAC data size : " + std::to_string(data.size()) +
          " bytes, expected " + std::to_string(TMAC_SIZE) + " (TMC + TMV).");

    TransactionMACFileData result{};
    std::copy_n(data.begin(), TMC_SIZE, result.tmc.begin());
    std::copy_n(data.begin() + TMC_SIZE, TMV_SIZE, result.tmv.begin());
    return result;
}

TransactionSignatureFileData decodeTransactionSignature(const ByteVector &data)
{
    EXCEPTION_ASSERT_WITH_LOG(data.size() == TSIG_SIZE, LibLogicalAccessException,
        "Invalid Transaction Signature data size : " + std::to_string(data.size()) +
          " bytes, expected " + std::to_string(TSIG_SIZE) + " (TMC + TSV).");

    TransactionSignatureFileData result{};
    std::copy_n(data.begin(), TMC_SIZE, result.tmc.begin());
    std::copy_n(data.begin() + TMC_SIZE, TSV_SIZE, result.tsv.begin());
    return result;
}

CommitTransactionResult decodeCommitTransactionResponse(const ByteVector &data, bool credentialRequested,
                                                        bool signatureAllowed)
{
    CommitTransactionResult result;

    if (!credentialRequested)
    {
        EXCEPTION_ASSERT_WITH_LOG(data.empty(), LibLogicalAccessException,
            "CommitTransaction returned unexpected response data when no transaction credential was requested.");
        return result;
    }

    if (signatureAllowed && data.size() == TSIG_SIZE)
    {
        result.type      = CommitTransactionResult::Type::Signature;
        result.signature = decodeTransactionSignature(data);
        return result;
    }

    EXCEPTION_ASSERT_WITH_LOG(data.size() == TMAC_SIZE, LibLogicalAccessException,
        "CommitTransaction returned an invalid response size : " + std::to_string(data.size()) +
          " bytes, expected " + std::to_string(TMAC_SIZE) + " (TMC + TMV)" +
          (signatureAllowed ? " or " + std::to_string(TSIG_SIZE) + " (TMC + TSV)." : "."));

    result.type = CommitTransactionResult::Type::MAC;
    result.mac  = decodeTransactionMAC(data);
    return result;
}

} // namespace TransactionManagement
} // namespace logicalaccess
