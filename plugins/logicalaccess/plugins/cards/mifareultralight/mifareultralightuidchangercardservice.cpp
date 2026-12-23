#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightuidchangercardservice.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/mifareultralight/mifareultralightlocation.hpp>

using namespace logicalaccess;

MifareUltralightUIDChangerCardService::MifareUltralightUIDChangerCardService(
    std::shared_ptr<StorageCardService> storage)
    : UIDChangerCardService(storage->getChip())
    , storage_(storage)
{
}

void MifareUltralightUIDChangerCardService::changeUID(const ByteVector &new_uid)
{
    auto loc = std::make_shared<MifareUltralightLocation>();
    EXCEPTION_ASSERT_WITH_LOG(new_uid.size() == 7, LibLogicalAccessException,
                              "Excepted 'new_uid' to have size 7.");

    // Page 0 contains 3 bytes of the 7 bytes UID, then a check byte that also covers the
    // cascade tag (88h).
    // Page 1 contains the last 4. Their check byte is the first one of page 2.
    auto uid_page0 = ByteVector(new_uid.begin(), new_uid.begin() + 3);
    uid_page0.push_back(0x88 ^ new_uid[0] ^ new_uid[1] ^ new_uid[2]);
    auto uid_page1 = ByteVector(new_uid.begin() + 3, new_uid.end());

    // The rest of page 2 (internal byte and lock bytes) must not change.
    loc->byte_      = 0;
    loc->page       = 2;
    auto page2      = storage_->readData(loc, nullptr, 4, CB_DEFAULT);
    const auto bcc1 = static_cast<unsigned char>(new_uid[3] ^ new_uid[4] ^ new_uid[5] ^
                                                 new_uid[6]);
    if (page2.at(0) != bcc1)
    {
        page2[0] = bcc1;
        storage_->writeData(loc, nullptr, nullptr, page2, CB_DEFAULT);
    }

    loc->byte_ = 0;
    loc->page  = 1;
    storage_->writeData(loc, nullptr, nullptr, uid_page1, CB_DEFAULT);

    loc->byte_ = 0;
    loc->page  = 0;
    storage_->writeData(loc, nullptr, nullptr, uid_page0, CB_DEFAULT);
}
