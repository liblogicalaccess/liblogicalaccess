#include <logicalaccess/plugins/cards/epass/utils.hpp>
#include <cassert>
#include <cstring>
#include <ctime>
#include <iostream>
#include <logicalaccess/plugins/crypto/des_helper.hpp>
#include <logicalaccess/plugins/crypto/sha.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/tlv.hpp>
#include <vector>
#include <stdlib.h>

using namespace logicalaccess;

/**
 * Return the current factor depending on the current count.
 *
 * The factor is 731 731 731 731 ... 731 ...
 */
static int get_factor(int count)
{
    if (count % 3 == 0)
        return 7;
    if (count % 3 == 1)
        return 3;
    return 1;
}

uint8_t EPassUtils::compute_mrz_checksum(const std::string &in)
{
    uint64_t sum = 0;
    int count    = 0;

    for (const auto &c : in)
    {
        if (isdigit(c))
        {
            sum += (c - '0') * get_factor(count);
        }
        else if (c == '<')
        {
            sum += 0 * get_factor(count); // 0
        }
        else
        {
            sum += (c - 'A' + 10) * get_factor(count);
        }
        count++;
    }
    return static_cast<uint8_t>(sum % 10);
}

/**
 * If the document number has more than 9 characters, its check digit is replaced by a
 * filler and the optional data starts with the remaining characters and the check digit.
 */
static void extend_doc_no(std::string &doc_no, std::string &checksum,
                          const std::string &optional_data)
{
    const auto extension = optional_data.substr(0, optional_data.find('<'));
    if (checksum != "<" || extension.size() < 2)
        return;
    doc_no += extension.substr(0, extension.size() - 1);
    checksum = extension.substr(extension.size() - 1);
}

std::string EPassUtils::mrz_information(const std::string &in)
{
    std::string mrz;
    for (const auto &c : in)
    {
        if (!isspace(static_cast<unsigned char>(c)))
            mrz += c;
    }

    const size_t TD1_SIZE = 90;
    const size_t TD2_LINE = 36;
    const size_t TD3_LINE = 44;

    std::string doc_no, checksum, birthdate, expiration;
    if (mrz.size() == TD1_SIZE)
    {
        doc_no   = mrz.substr(5, 9);
        checksum = mrz.substr(14, 1);
        extend_doc_no(doc_no, checksum, mrz.substr(15, 15));
        birthdate  = mrz.substr(30, 7);
        expiration = mrz.substr(38, 7);
    }
    else
    {
        if (mrz.size() == 2 * TD2_LINE || mrz.size() == 2 * TD3_LINE)
            mrz = mrz.substr(mrz.size() / 2);
        EXCEPTION_ASSERT_WITH_LOG(mrz.size() >= 28, LibLogicalAccessException,
                                  "MRZ is too short.");
        doc_no   = mrz.substr(0, 9);
        checksum = mrz.substr(9, 1);
        if (mrz.size() == TD2_LINE)
            extend_doc_no(doc_no, checksum, mrz.substr(28, 7));
        birthdate  = mrz.substr(13, 7);
        expiration = mrz.substr(21, 7);
    }
    return doc_no + checksum + birthdate + expiration;
}

bool EPassUtils::is_expired(const std::string &asn1_time,
                            std::chrono::system_clock::time_point now)
{
    auto expiration = asn1_time;
    EXCEPTION_ASSERT_WITH_LOG((expiration.size() == 13 || expiration.size() == 15) &&
                                  expiration.back() == 'Z',
                              LibLogicalAccessException, "Invalid expiration date.");
    expiration.pop_back();
    if (expiration.size() == 12)
        expiration.insert(0, expiration[0] >= '5' ? "19" : "20");

    const auto time = std::chrono::system_clock::to_time_t(now);
    char buf[16];
    std::strftime(buf, sizeof(buf), "%Y%m%d%H%M%S", std::gmtime(&time));
    // Same fixed width format: the lexicographical order is the chronological one.
    return expiration < buf;
}

ByteVector EPassUtils::seed_from_mrz(const std::string &mrz)
{
    const auto information = mrz_information(mrz);
    auto sha1 = openssl::SHA1Hash(ByteVector(information.begin(), information.end()));
    return ByteVector(sha1.begin(), sha1.begin() + 16);
}

EPassEFCOM EPassUtils::parse_ef_com(const ByteVector &raw)
{
    EPassEFCOM efcom;
    auto itr             = raw.begin();
    auto has_enough_byte = [&](int len) {
        EXCEPTION_ASSERT_WITH_LOG((std::distance(itr, raw.end()) >= len),
                                  LibLogicalAccessException, "Failed to parse EF.COM");
    };
    EXCEPTION_ASSERT_WITH_LOG(*itr == 0x60, LibLogicalAccessException,
                              "Failed to parse EF.COM");
    itr += 2; // skip length

    // LDS version
    has_enough_byte(7);
    EXCEPTION_ASSERT_WITH_LOG(*itr == 0x5F && *(itr + 1) == 0x01 && *(itr + 2) == 0x04,
                              LibLogicalAccessException, "Cannot parse EF.COM");
    itr += 3;
    for (int i = 0; i < 4; ++i)
        efcom.lds_version_.push_back(*itr++);

    // Unicode Version
    has_enough_byte(9);
    EXCEPTION_ASSERT_WITH_LOG(*itr == 0x5F && *(itr + 1) == 0x36 && *(itr + 2) == 0x06,
                              LibLogicalAccessException, "Cannot parse EF.COM");
    itr += 3;
    for (int i = 0; i < 6; ++i)
        efcom.unicode_version_.push_back(*itr++);

    // Tags
    has_enough_byte(2);
    EXCEPTION_ASSERT_WITH_LOG(*itr == 0x5C, LibLogicalAccessException,
                              "Cannot parse EF.COM");
    ++itr;
    auto nb_tags = *itr;
    ++itr;
    has_enough_byte(nb_tags);

    for (int i = 0; i < nb_tags; ++i)
        efcom.tags_.push_back(*itr++);

    return efcom;
}

EPassDG2 EPassUtils::parse_dg2(const ByteVector &raw)
{
    EPassDG2 dg2;

    auto itr             = raw.begin();
    auto has_enough_byte = [&](int len, const std::string &why) {
        EXCEPTION_ASSERT_WITH_LOG((std::distance(itr, raw.end()) >= len),
                                  LibLogicalAccessException,
                                  "Failed to parse DG2: " + why);
    };

    // Initial 4 bytes: 0x75 0x82 + 2 len bytes.
    has_enough_byte(4, "initial DG2 data");
    itr += 4;

    // header + len
    has_enough_byte(5, "initial header");
    EXCEPTION_ASSERT_WITH_LOG(*itr == 0x7F && *(itr + 1) == 0x61 && *(itr + 2) == 0x82,
                              LibLogicalAccessException, "Cannot parse DG2");
    uint16_t len = *(itr + 3) << 8 | *(itr + 4);
    itr += 5;

    has_enough_byte(len, "total length");
    has_enough_byte(3,
                    "number of entries"); // Number of bio entry. Tag + len (=1) + value
    EXCEPTION_ASSERT_WITH_LOG(*itr == 0x02 && *(itr + 1) == 0x01,
                              LibLogicalAccessException, "Cannot parse DG2");
    uint8_t nb_bio_entry = *(itr + 2);
    itr += 3;

    for (int i = 0; i < nb_bio_entry; ++i)
        dg2.infos_.push_back(parse_dg2_entry(itr, raw.end()));
    assert(itr == raw.end());

    return dg2;
}

EPassDG2::BioInfo EPassUtils::parse_dg2_entry(ByteVector::const_iterator &itr,
                                              const ByteVector::const_iterator &end)
{
    auto has_enough_byte = [&](int len, const std::string &why) {
        EXCEPTION_ASSERT_WITH_LOG((std::distance(itr, end) >= len),
                                  LibLogicalAccessException,
                                  "Failed to parse DG2 entry: " + why);
    };
    EPassDG2::BioInfo bio;

    has_enough_byte(5, "entry tag + length");
    itr += 5;

    has_enough_byte(2, "entry header + len");
    EXCEPTION_ASSERT_WITH_LOG(*itr == 0xA1, LibLogicalAccessException,
                              "Cannot parse DG2 entry 1");
    uint8_t header_length = *(itr + 1);
    itr += 2;

    has_enough_byte(header_length, "entry header");
    auto expected_itr = itr + header_length;
    parse_dg2_entry_header(bio, itr, itr + header_length);
    assert(itr == expected_itr);
    has_enough_byte(5, "tag for biometric data + length");

    EXCEPTION_ASSERT_WITH_LOG((*itr == 0x5F || *itr == 0x7F) && *(itr + 1) == 0x2E &&
                                  *(itr + 2) == 0x82,
                              LibLogicalAccessException, "Cannot parse DG2 entry 2");
    // 5F2E: ISO/IEC 19794. 7F2E: ISO/IEC 39794.
    const bool iso19794  = *itr == 0x5F;
    uint16_t data_length = *(itr + 3) << 8 | *(itr + 4);
    itr += 5;
    has_enough_byte(data_length, "biometric data");
    if (iso19794 && bio.format_type_ == ByteVector{0x00, 0x08})
    {
        has_enough_byte(46, "Ignoring additional unknown data.");
        bio.facial_record_header_ = ByteVector(itr, itr + 14);
        itr += 14;

        // From the Facial Record Data we can find how many Facial Feature
        // are present, and derive the number of bytes before the starts of the image
        // file.
        auto facial_data     = ByteVector(itr, itr + 20);
        uint16_t nb_features = facial_data[4] << 8 | facial_data[5];
        has_enough_byte(20 + nb_features * 8 + 12, "advance to image data");
        itr += 20 + nb_features * 8 + 12;

        uint16_t image_offset = static_cast<uint16_t>(14 + 20 + 12 + (8 * nb_features));
        EXCEPTION_ASSERT_WITH_LOG(data_length >= image_offset, LibLogicalAccessException,
                                  "Failed to parse DG2 entry: invalid data length.");
        bio.image_data_       = ByteVector(itr, itr + data_length - image_offset);
        itr += data_length - image_offset;
    }
    else
    {
        bio.raw_bio_data_ = ByteVector(itr, itr + data_length);
        itr += data_length;
        if (!iso19794)
            bio.image_data_ = parse_iso39794_face(bio.raw_bio_data_);
    }

    return bio;
}

ByteVector EPassUtils::parse_iso39794_face(const ByteVector &data)
{
    // Every step is a constructed data object, up to the image itself. The optional fields
    // and the unknown extensions are ignored.
    static const uint8_t PATH[] = {
        0xA1, // Biometric data in standardized format (ICAO Doc 9303-10, table 2)
        0x65, // FaceImageDataBlock
        0xA1, // representationBlocks
        0x30, // RepresentationBlock: the ICAO profile has a single one
        0xA1, // imageRepresentation
        0xA0, // base
        0xA0, // imageRepresentation2DBlock
        0x80  // representationData2D
    };
    auto value = data;
    for (const auto tag : PATH)
    {
        const auto object = TLV::get_child(TLV::parse_tlvs_der(value, true), tag, false);
        if (!object)
        {
            LOG(WARNINGS) << "No 2D image in the ISO/IEC 39794 biometric data.";
            return {};
        }
        value = object->value();
    }
    return value;
}

void EPassUtils::parse_dg2_entry_header(EPassDG2::BioInfo &info,
                                        ByteVector::const_iterator &itr,
                                        const ByteVector::const_iterator &end)
{
    auto has_enough_byte = [&](int len, const std::string &why) {
        EXCEPTION_ASSERT_WITH_LOG((std::distance(itr, end) >= len),
                                  LibLogicalAccessException,
                                  "Failed to parse DG2 entry's header: " + why);
    };
    // We read all available TLV in the Header.
    while (itr != end)
    {
        has_enough_byte(2, "tag + length");
        const uint8_t tag = *itr;
        const uint8_t len = *(itr + 1);
        itr += 2;
        has_enough_byte(len, "value");
        const ByteVector value(itr, itr + len);
        itr += len;

        switch (tag)
        {
        case 0x80: info.header_ = value; break;
        case 0x81: info.element_type_ = value; break;
        case 0x82: info.element_subtype_ = value; break;
        case 0x83: info.created_at_ = value; break;
        case 0x85: info.valid_ = value; break;
        case 0x86: info.creator_ = value; break;
        case 0x87: info.format_owner_ = value; break;
        case 0x88: info.format_type_ = value; break;
        default: break;
        }
    }
}

EPassDG1 EPassUtils::parse_dg1(const ByteVector &raw)
{
    auto end = raw.end();
    auto itr = raw.begin();

    auto has_enough_byte = [&](int len, const std::string &why) {
        EXCEPTION_ASSERT_WITH_LOG((std::distance(itr, end) >= len),
                                  LibLogicalAccessException,
                                  "Failed to parse DG1: " + why);
    };

    auto extract_str = [&](int len) {
        has_enough_byte(len, "");
        auto s = std::string(itr, itr + len);
        itr += len;
        return s;
    };
    EPassDG1 dg1;
    // 61 || length || 5F1F || length || MRZ
    has_enough_byte(5, "Header");
    const uint8_t mrz_size = *(itr + 4);
    itr += 5;
    has_enough_byte(mrz_size, "MRZ");

    // all expiration dates are assumed to be 20XX.
    auto extract_expiration = [&]() {
        has_enough_byte(6, "Expiration date");
        const auto date = parse_dg1_date(ByteVector(itr, itr + 6), 100);
        itr += 6;
        return date;
    };
    auto extract_birthdate = [&]() {
        has_enough_byte(6, "Birth date");
        const auto date = parse_birthdate(ByteVector(itr, itr + 6));
        itr += 6;
        return date;
    };

    dg1.type_    = extract_str(2);
    dg1.emitter_ = extract_str(3);
    if (mrz_size == 90) // TD1
    {
        dg1.doc_no_              = extract_str(9);
        dg1.checksum_doc_no_     = extract_str(1);
        dg1.optional_data_       = extract_str(15);
        dg1.birthdate_           = extract_birthdate();
        dg1.checksum_birthdate_  = extract_str(1);
        dg1.gender_              = extract_str(1);
        dg1.expiration_          = extract_expiration();
        dg1.checksum_expiration_ = extract_str(1);
        dg1.nationality_         = extract_str(3);
        extract_str(11); // Optional data of the second line.
        dg1.checksum_   = extract_str(1);
        dg1.owner_name_ = extract_str(30);
        extend_doc_no(dg1.doc_no_, dg1.checksum_doc_no_, dg1.optional_data_);
        return dg1;
    }

    EXCEPTION_ASSERT_WITH_LOG(mrz_size == 72 || mrz_size == 88, LibLogicalAccessException,
                              "Failed to parse DG1: unknown MRZ format.");
    const bool td3           = mrz_size == 88;
    dg1.owner_name_          = extract_str(td3 ? 39 : 31);
    dg1.doc_no_              = extract_str(9);
    dg1.checksum_doc_no_     = extract_str(1);
    dg1.nationality_         = extract_str(3);
    dg1.birthdate_           = extract_birthdate();
    dg1.checksum_birthdate_  = extract_str(1);
    dg1.gender_              = extract_str(1);
    dg1.expiration_          = extract_expiration();
    dg1.checksum_expiration_ = extract_str(1);
    dg1.optional_data_       = extract_str(td3 ? 14 : 7);
    if (td3)
        dg1.checksum_optional_data_ = extract_str(1);
    else
        extend_doc_no(dg1.doc_no_, dg1.checksum_doc_no_, dg1.optional_data_);
    dg1.checksum_ = extract_str(1);
    return dg1;
}

std::chrono::system_clock::time_point
EPassUtils::parse_birthdate(const ByteVector &in, std::chrono::system_clock::time_point now)
{
    const auto date = parse_dg1_date(in, 100); // 20XX
    return date > now ? parse_dg1_date(in, -1) : date;
}

std::chrono::system_clock::time_point EPassUtils::parse_dg1_date(const ByteVector &in,
                                                                 int millenium_limit)
{
    assert(in.size() == 6);
    auto itr = in.begin();
    // Birth date extraction code
    auto year  = atoi(std::string(itr, itr + 2).c_str());
    auto month = atoi(std::string(itr + 2, itr + 4).c_str());
    auto day   = atoi(std::string(itr + 4, itr + 6).c_str());

    tm date;
    memset(&date, 0x00, sizeof(tm));
    date.tm_mon  = month - 1; // tm_mon starts at 0
    date.tm_mday = day;

    // Year is stored on 2 digits. We say that year > millenium_limit means 19XX.
    // Otherwise it means 20XX.
    // Note that tm_year is number of year since 1900.
    if (year > millenium_limit)
        date.tm_year = year;
    else
        date.tm_year = 100 + year;

    // On Windows, mktime() does not support the dates before 1970. The calendar repeats
    // itself every 28 years between 1901 and 2099.
    time_t offset = 0;
#ifdef _WIN32
    while (date.tm_year <= 70)
    {
        date.tm_year += 28;
        offset += 10227 * 24 * 3600;
    }
#endif
    return std::chrono::system_clock::from_time_t(mktime(&date) - offset);
}