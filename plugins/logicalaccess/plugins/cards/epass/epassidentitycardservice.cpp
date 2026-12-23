#include <logicalaccess/plugins/cards/epass/epassidentitycardservice.hpp>
#include <logicalaccess/plugins/cards/epass/epassaccessinfo.hpp>
#include <logicalaccess/plugins/cards/epass/epasschip.hpp>
#include <boost/algorithm/string/replace.hpp>
#include <boost/algorithm/string/trim.hpp>
#include <cassert>
#include <memory>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/crypto/x509Certificate.hpp>
#include <logicalaccess/plugins/crypto/pkcs7Certificate.hpp>
#include <logicalaccess/plugins/crypto/lla_random.hpp>
#include <logicalaccess/plugins/crypto/openssl.hpp>

#include <iostream>
#include <string>
#include <stdio.h>
#include <time.h>

using namespace logicalaccess;

EPassIdentityCardService::EPassIdentityCardService(const std::shared_ptr<Chip> &chip)
    : IdentityCardService(chip)
{
    OpenSSL_add_all_algorithms();
}

std::string EPassIdentityCardService::getName()
{
    auto dg1 = getDG1();

    auto name = dg1.owner_name_;
    // We replace '<' by space, and truncate.

    boost::algorithm::replace_all(name, "<", " ");
    boost::algorithm::trim(name);
    return name;
}

ByteVector EPassIdentityCardService::getPicture()
{
    LLA_LOG_CTX("EPassIdentityCardService::getPicture");
    const auto dg2 = dg2_cache_ ? *dg2_cache_ : openSession()->readDG2();

    if (dg2.infos_.size())
        return dg2.infos_[0].image_data_;
    return {};
}

std::shared_ptr<EPassChip> EPassIdentityCardService::getEPassChip() const
{
    return std::dynamic_pointer_cast<EPassChip>(getChip());
}

std::shared_ptr<EPassAccessInfo> EPassIdentityCardService::getEPassAccessInfo() const
{
    auto ai = std::dynamic_pointer_cast<EPassAccessInfo>(access_info_);
    EXCEPTION_ASSERT_WITH_LOG(ai, LibLogicalAccessException,
                              "EPassIdentity Service expects a valid EPassAccessInfo");

    return ai;
}

std::shared_ptr<EPassCommands> EPassIdentityCardService::openSession()
{
    auto chip = getEPassChip();
    EXCEPTION_ASSERT_WITH_LOG(chip, LibLogicalAccessException,
                              "No or invalid chip object in EPassIdentityCardService");

    auto cmd = chip->getEPassCommands();
    assert(cmd);

    const auto ai = getEPassAccessInfo();
    EXCEPTION_ASSERT_WITH_LOG(cmd->authenticate(ai->mrz_, ai->can_),
                              LibLogicalAccessException,
                              "Authentication to the document failed.");
    return cmd;
}

EPassDG1 EPassIdentityCardService::getDG1()
{
    if (!dg1_cache_)
        dg1_cache_ = std::make_unique<EPassDG1>(openSession()->readDG1());
    return *dg1_cache_;
}

EPassPassiveAuthenticationResult
EPassIdentityCardService::verifyDocument(const std::vector<ByteVector> &cscaCertificates,
                                         const std::vector<ByteVector> &crls)
{
    LLA_LOG_CTX("EPassIdentityCardService::verifyDocument");
    dg1_cache_.reset();
    dg2_cache_.reset();

    EPassPassiveAuthenticationResult result;
    const auto cmd = openSession();
    const EPassSecurityObject sod(cmd->readSOD());

    result.signature_valid_ = sod.verify_signature();
    if (!result.signature_valid_)
        result.errors_.push_back("The signature of the Document Security Object is invalid.");
    else
        sod.verify_certificate(cscaCertificates, crls, result);

    const auto verify_data_group = [&](unsigned char number) {
        const auto raw = cmd->readDataGroup(number);
        if (sod.verify_data_group(number, raw))
        {
            result.authentic_data_groups_.push_back(number);
            return raw;
        }
        result.altered_data_groups_.push_back(number);
        result.errors_.push_back("The data group " + std::to_string(number) +
                                 " does not match the Document Security Object.");
        return ByteVector();
    };

    // Keep what has been verified: the chip could send something else the next time.
    const auto dg1 = verify_data_group(1);
    if (!dg1.empty())
        dg1_cache_ = std::make_unique<EPassDG1>(EPassUtils::parse_dg1(dg1));
    const auto dg2 = verify_data_group(2);
    if (!dg2.empty())
        dg2_cache_ = std::make_unique<EPassDG2>(EPassUtils::parse_dg2(dg2));

    // The signed list of files is used, as the chip could hide the ones that would reveal
    // that it is a copy.
    bool missing_file        = false;
    const auto read_optional = [&](unsigned char number) {
        ByteVector raw;
        if (!sod.get_hashes().count(number))
            return raw;
        try
        {
            raw = verify_data_group(number);
        }
        catch (const LibLogicalAccessException &e)
        {
            result.errors_.push_back("The data group " + std::to_string(number) +
                                     " cannot be read: " + e.what());
        }
        missing_file = missing_file || raw.empty();
        return raw;
    };
    const auto dg14 = read_optional(14);
    const auto dg15 = read_optional(15);

    const auto card_access = cmd->getSessionCardAccess();
    result.card_access_valid_ =
        card_access.empty() ||
        (!dg14.empty() && EPassSecurityObject::verify_card_access(card_access, dg14));

    if (missing_file)
        result.chip_status_ = EPassPassiveAuthenticationResult::ChipStatus::FAILED;
    else if (result.signature_valid_)
    {
        verifyChip(dg14, dg15, result);
        verifyChipMapping(cscaCertificates, crls, result);
    }

    if (!result.card_access_valid_)
        result.errors_.push_back("The PACE parameters are not authentic.");
    return result;
}

void EPassIdentityCardService::verifyChipMapping(
    const std::vector<ByteVector> &cscaCertificates, const std::vector<ByteVector> &crls,
    EPassPassiveAuthenticationResult &result)
{
    using ChipStatus = EPassPassiveAuthenticationResult::ChipStatus;
    // The mapping is not used to recover from a failure of the other protocols, as it is
    // not linked to the data groups.
    const bool verify_chip = result.chip_status_ == ChipStatus::NOT_VERIFIED;
    if (!verify_chip && result.card_access_valid_)
        return;

    auto cmd           = getEPassChip()->getEPassCommands();
    int key_id         = -1;
    const auto mapping = cmd->getChipAuthenticationMapping(key_id);
    if (!mapping)
        return;

    if (verify_chip)
        result.chip_status_ = ChipStatus::FAILED;
    try
    {
        const EPassCardSecurity file(cmd->readCardSecurity());
        EXCEPTION_ASSERT_WITH_LOG(file.verify_signature(), LibLogicalAccessException,
                                  "Invalid signature of EF.CardSecurity.");
        EPassPassiveAuthenticationResult signer;
        file.verify_certificate(cscaCertificates, crls, signer);
        const auto reason =
            signer.errors_.empty() ? std::string() : signer.errors_.front();
        EXCEPTION_ASSERT_WITH_LOG(signer.certificate_trusted_, LibLogicalAccessException,
                                  "EF.CardSecurity: " + reason);
        EXCEPTION_ASSERT_WITH_LOG(signer.signer_country_ == result.signer_country_,
                                  LibLogicalAccessException,
                                  "EF.CardSecurity comes from another country.");
        result.revocation_checked_ =
            result.revocation_checked_ && signer.revocation_checked_;

        // EF.DG14 is optional with this protocol.
        if (!result.card_access_valid_)
            result.card_access_valid_ =
                file.verify_card_access(cmd->getSessionCardAccess());
        if (!verify_chip)
            return;
        const auto key = file.get_public_key(key_id);
        EXCEPTION_ASSERT_WITH_LOG(!key.empty(), LibLogicalAccessException,
                                  "EF.CardSecurity does not contain the key of the chip.");
        EXCEPTION_ASSERT_WITH_LOG(mapping->verify_chip(key), LibLogicalAccessException,
                                  "Invalid Chip Authentication Data.");
        result.chip_status_ = ChipStatus::GENUINE;
    }
    catch (const std::exception &e)
    {
        result.errors_.push_back(
            std::string("The PACE Chip Authentication Mapping failed: ") + e.what());
    }
}

void EPassIdentityCardService::verifyChip(const ByteVector &dg14, const ByteVector &dg15,
                                          EPassPassiveAuthenticationResult &result)
{
    using ChipStatus = EPassPassiveAuthenticationResult::ChipStatus;
    auto cmd         = getEPassChip()->getEPassCommands();

    if (!dg14.empty())
    {
        try
        {
            if (const auto authentication = EPassChipAuthentication::create(dg14))
            {
                result.chip_status_ = ChipStatus::FAILED;
                cmd->authenticateChip(*authentication);
                result.chip_status_ = ChipStatus::GENUINE;
                return;
            }
        }
        catch (const std::exception &e)
        {
            result.chip_status_ = ChipStatus::FAILED;
            result.errors_.push_back(std::string("The Chip Authentication failed: ") +
                                     e.what());
        }
    }

    if (dg15.empty())
        return;
    try
    {
        const auto authentication = EPassActiveAuthentication::create(dg15);
        if (!authentication)
            return;
        // The session may have been lost by the Chip Authentication.
        if (result.chip_status_ == ChipStatus::FAILED)
            cmd = openSession();
        result.chip_status_ = ChipStatus::FAILED;

        const auto challenge = RandomHelper::bytes(8);
        const auto signature =
            cmd->signChallenge(challenge, authentication->get_signature_size());
        EXCEPTION_ASSERT_WITH_LOG(authentication->verify(challenge, signature),
                                  LibLogicalAccessException, "Invalid signature.");
        result.chip_status_ = ChipStatus::GENUINE;
    }
    catch (const std::exception &e)
    {
        result.chip_status_ = ChipStatus::FAILED;
        result.errors_.push_back(std::string("The Active Authentication failed: ") +
                                 e.what());
    }
}

EPassPassiveAuthenticationResult EPassIdentityCardService::verifyDocumentWithMasterList(
    const std::string &masterlistPath, const std::vector<ByteVector> &crls)
{
    return verifyDocument(getCSCACertificatesFromMasterlist(masterlistPath), crls);
}

ByteVector EPassIdentityCardService::getData(MetaData what)
{
    ByteVector out;
    if (what == MetaData::PICTURE)
    {
        out = getPicture();
    }

    return out;
}

int EPassIdentityCardService::verifyCertificate(ByteVector derCert, ByteVector x509Cert)
{
  int result;

  std::shared_ptr<logicalaccess::Pkcs7Certificate> p = std::make_shared<logicalaccess::Pkcs7Certificate>(std::string(derCert.begin(), derCert.end()));
  std::shared_ptr<logicalaccess::X509Certificate> px = std::make_shared<logicalaccess::X509Certificate>(std::string(x509Cert.begin(), x509Cert.end()));
  result = p->verify(px->getKey());
  return result;
}

int EPassIdentityCardService::verifyCertificate(ByteVector x509Cert)
{
  auto chip = getEPassChip();
  EXCEPTION_ASSERT_WITH_LOG(chip, LibLogicalAccessException,
                            "No or invalid chip object in EPassIdentityCardService");

  auto srv = std::dynamic_pointer_cast<logicalaccess::EPassIdentityCardService>(chip->getService(logicalaccess::CST_IDENTITY));
  ByteVector cds = srv->getCertificate();
  return verifyCertificate(cds, x509Cert);
}

std::vector<ByteVector> EPassIdentityCardService::getCSCACertificatesFromMasterlist(std::string path)
{
  std::ifstream myfile(path, std::ios::binary);
  std::string stock;

  if (myfile.is_open())
  {
    std::string s;
    while (std::getline(myfile, s))
    {
      stock += s + '\n';
    }
    myfile.close();
  }
  EXCEPTION_ASSERT_WITH_LOG(!stock.empty(), LibLogicalAccessException,
                            "Cannot read the masterlist.");
  stock.pop_back();
  ByteVector vec;
  vec.insert(vec.begin(), stock.begin(), stock.end());
  return extractCertificatesFromMasterList(vec);
}

std::vector<ByteVector> EPassIdentityCardService::extractCertificatesFromMasterList(const ByteVector &bytes)
{
  std::vector<ByteVector> certificates;
  std::vector<TLVPtr> tmp;
  // The masterlist is DER encoded: most lengths do not fit in a single byte.
  auto parse_child = [&tmp](size_t index) {
    EXCEPTION_ASSERT_WITH_LOG(index < tmp.size(), LibLogicalAccessException,
                              "Unexpected masterlist structure.");
    tmp = TLV::parse_tlvs_der(tmp[index]->value());
  };

  /*
  **  TLV tags of the masterlist doesn't help us at finding certficates but
  **  the location of certifcates is always the same in all masterlists so
  **  we can search it manually;
  */

  tmp = TLV::parse_tlvs_der(bytes);
  parse_child(0);
  parse_child(1);
  parse_child(0);
  parse_child(2);
  parse_child(1);
  parse_child(0);
  parse_child(0);
  parse_child(1);
  for (size_t j = 0; j != tmp.size(); j++)
    certificates.push_back(tmp[j]->getCompleteTLV());
  return certificates;
}

ByteVector  EPassIdentityCardService::binaryTo64Certificate(ByteVector derCert)
{
  std::string str("-----BEGIN CERTIFICATE-----\n");
  static const std::string base64_chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  size_t i = 0;
  size_t ix = 0;
  size_t leng = derCert.size();
  std::stringstream q;

  for(i = 0, ix = leng - leng % 3; i < ix; i += 3)
  {
      q<< base64_chars[ (derCert[i] & 0xfc) >> 2 ];
      q<< base64_chars[ ((derCert[i] & 0x03) << 4) + ((derCert[i + 1] & 0xf0) >> 4)  ];
      q<< base64_chars[ ((derCert[i + 1] & 0x0f) << 2) + ((derCert[i + 2] & 0xc0) >> 6)  ];
      q<< base64_chars[ derCert[i + 2] & 0x3f ];
  }
  if (ix < leng)
  {
    q<< base64_chars[ (derCert[ix] & 0xfc) >> 2 ];
    q<< base64_chars[ ((derCert[ix] & 0x03) << 4) + (ix + 1 < leng ? (derCert[ix + 1] & 0xf0) >> 4 : 0)];
    q<< (ix + 1 < leng ? base64_chars[ ((derCert[ix + 1] & 0x0f) << 2) ] : '=');
    q<< '=';
  }
  str += q.str();
  int l = 1;
  std::string base64;
  for (int j = 0; j != str.size(); j++)
  {
    base64 += str[j];
    if (l == 64)
    {
      base64+='\n';
      l = 0;
    }
    l++;
  }
  if (l != 0 && base64[base64.size() - 1] != '\n')
    base64 += '\n';
  base64 += "-----END CERTIFICATE-----\n";
  return ByteVector(base64.begin(), base64.end());
}

int EPassIdentityCardService::verifyCertificateWithMasterList(ByteVector derCert, std::string path)
{
  int ret = 0;
  std::vector<ByteVector> CSCAList = getCSCACertificatesFromMasterlist(path);

  for (size_t i = 0; i != CSCAList.size() && ret != 1; i++)
  {
    ByteVector vec = binaryTo64Certificate(CSCAList[i]);
    ret = verifyCertificate(vec);
  }
  return ret;
}

int EPassIdentityCardService::verifyCertificateWithMasterList(std::string path)
{
  auto chip = getEPassChip();
  EXCEPTION_ASSERT_WITH_LOG(chip, LibLogicalAccessException,
                            "No or invalid chip object in EPassIdentityCardService");

  auto srv = std::dynamic_pointer_cast<logicalaccess::EPassIdentityCardService>(chip->getService(logicalaccess::CST_IDENTITY));
  ByteVector cds = srv->getCertificate();
  return verifyCertificateWithMasterList(cds, path);
}

ByteVector EPassIdentityCardService::getCertificate()
{
  auto chip = getEPassChip();
  EXCEPTION_ASSERT_WITH_LOG(chip, LibLogicalAccessException,
                            "No or invalid chip object in EPassIdentityCardService");

  auto cmd = chip->getEPassCommands();
  assert(cmd);
  const auto sod = TLV::parse_tlvs_der(cmd->readSOD(), true);
  EXCEPTION_ASSERT_WITH_LOG(sod.size() == 1 && sod[0]->tag() == 0x77,
                            LibLogicalAccessException, "Invalid EF.SOD file.");
  return sod[0]->value();
}

std::string EPassIdentityCardService::getString(MetaData what)
{
    std::string out;
    if (what == MetaData::NAME)
    {
        out = getName();
    }
    else if (what == MetaData::NATIONALITY)
    {
        out = getDG1().nationality_;
    }
    else if (what == MetaData::DOC_NO)
    {
        out = getDG1().doc_no_;
    }
    return out;
}

std::chrono::system_clock::time_point EPassIdentityCardService::getTime(MetaData what)
{
    std::chrono::system_clock::time_point out;
    if (what == MetaData::BIRTHDATE)
    {
        out = getDG1().birthdate_;
    }
    else if (what == MetaData::EXPIRATION)
    {
        out = getDG1().expiration_;
    }
    return out;
}

std::string EPassIdentityCardService::getExpiryDate()
{
  ByteVector cert = getCertificate();
  std::string buff;

  std::shared_ptr<logicalaccess::Pkcs7Certificate> p = std::make_shared<logicalaccess::Pkcs7Certificate>(std::string(cert.begin(), cert.end()));
  buff = p->getExpiryDate();
  return buff;
}

bool EPassIdentityCardService::isExpired()
{
  return EPassUtils::is_expired(getExpiryDate());
}
