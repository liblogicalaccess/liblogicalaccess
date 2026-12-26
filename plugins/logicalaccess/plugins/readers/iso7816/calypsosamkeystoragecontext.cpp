/**
 * \file calypsosamkeystoragecontext.cpp
 * \brief Connection to a Calypso SAM.
 */

#include <logicalaccess/plugins/readers/iso7816/calypsosamkeystoragecontext.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/calypso/calypsosamchip.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <boost/property_tree/ptree.hpp>

namespace logicalaccess
{
CalypsoSAMKeyStorageContext::CalypsoSAMKeyStorageContext(std::string name)
    : SAMReaderKeyStorageContext(std::move(name))
{
}

bool CalypsoSAMKeyStorageContext::isOpen() const
{
    return chip_ != nullptr;
}

std::shared_ptr<KeyStorage> CalypsoSAMKeyStorageContext::bind(const std::shared_ptr<Key> &)
{
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                             "The keys of a Calypso SAM can only be used by the secure sessions "
                             "of the Calypso cards.");
}

std::shared_ptr<CalypsoSAMChip> CalypsoSAMKeyStorageContext::getSAMChip() const
{
    return chip_;
}

void CalypsoSAMKeyStorageContext::setSAMChip(std::shared_ptr<CalypsoSAMChip> chip)
{
    chip_ = std::move(chip);
}

void CalypsoSAMKeyStorageContext::setConnectedChip(const std::shared_ptr<Chip> &chip,
                                                   const std::shared_ptr<ISO7816ReaderUnit> &)
{
    chip_ = std::dynamic_pointer_cast<CalypsoSAMChip>(chip);
    EXCEPTION_ASSERT_WITH_LOG(chip_, LibLogicalAccessException,
                              "The SAM on the reader isn't a Calypso SAM.");
}

void CalypsoSAMKeyStorageContext::resetConnectedChip()
{
    chip_.reset();
}

void CalypsoSAMKeyStorageContext::serializeSettings(boost::property_tree::ptree &node)
{
    node.put("SAMReaderName", getSAMReaderName());
    node.put("CheckSAMReaderIsAvailable", getCheckSAMReaderIsAvailable());
    node.put("AutoConnectToSAMReader", getAutoConnectToSAMReader());
}

void CalypsoSAMKeyStorageContext::unSerializeSettings(boost::property_tree::ptree &node)
{
    setSAMReaderName(node.get_child("SAMReaderName").get_value<std::string>());
    setCheckSAMReaderIsAvailable(node.get<bool>("CheckSAMReaderIsAvailable", true));
    setAutoConnectToSAMReader(node.get<bool>("AutoConnectToSAMReader", true));
}
}
