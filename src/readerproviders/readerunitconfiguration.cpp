/**
 * \file readerunitconfiguration.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief Reader unit configuration.
 */

#include <logicalaccess/readerproviders/readerunitconfiguration.hpp>

#include <logicalaccess/cards/keystoragecontext.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <iostream>
#include <iomanip>
#include <sstream>

namespace logicalaccess
{
ReaderUnitConfiguration::ReaderUnitConfiguration(std::string rpt)
    : XmlSerializable()
    , d_readerProviderType(rpt)
    , d_keyStorageContexts(std::make_shared<KeyStorageContextRegistry>())
{
}

ReaderUnitConfiguration::~ReaderUnitConfiguration()
{
}

std::string ReaderUnitConfiguration::getRPType() const
{
    return d_readerProviderType;
}

std::shared_ptr<KeyStorageContextRegistry>
ReaderUnitConfiguration::getKeyStorageContexts() const
{
    return d_keyStorageContexts;
}

void ReaderUnitConfiguration::setKeyStorageContexts(
    std::shared_ptr<KeyStorageContextRegistry> contexts)
{
    EXCEPTION_ASSERT_WITH_LOG(contexts, LibLogicalAccessException,
                              "The key storage contexts cannot be null.");
    d_keyStorageContexts = contexts;
}
}