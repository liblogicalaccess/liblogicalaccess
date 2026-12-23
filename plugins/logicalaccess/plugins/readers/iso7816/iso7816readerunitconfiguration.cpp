/**
 * \file iso7816readerunitconfiguration.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief PC/SC reader unit configuration.
 */

#include <boost/property_tree/ptree.hpp>
#include <logicalaccess/plugins/readers/iso7816/iso7816readerunitconfiguration.hpp>
#include <logicalaccess/plugins/readers/iso7816/samkeystoragecontext.hpp>

namespace logicalaccess
{
ISO7816ReaderUnitConfiguration::ISO7816ReaderUnitConfiguration(std::string rpt)
    : ReaderUnitConfiguration(rpt)
{
    ISO7816ReaderUnitConfiguration::resetConfiguration();
}

ISO7816ReaderUnitConfiguration::ISO7816ReaderUnitConfiguration()
    : ReaderUnitConfiguration(READER_ISO7816)
{
    ISO7816ReaderUnitConfiguration::resetConfiguration();
}

ISO7816ReaderUnitConfiguration::~ISO7816ReaderUnitConfiguration()
{
}

void ISO7816ReaderUnitConfiguration::resetConfiguration()
{
    d_skipCSN = false;
}

void ISO7816ReaderUnitConfiguration::serialize(boost::property_tree::ptree &node)
{
	node.put("SkipCSN", d_skipCSN);	
}

void ISO7816ReaderUnitConfiguration::unSerialize(boost::property_tree::ptree &node)
{
	auto skipNode = node.get_child_optional("SkipCSN");
	if (skipNode)
	{
		d_skipCSN = skipNode.get().get_value<bool>();
	}

    if (node.get_child_optional("SAMType"))
    {
        const auto contexts = getKeyStorageContexts();
        const auto previous = contexts->getKeyStorageContext(KST_SAM, "");
        const auto sam      = SAMKeyStorageContext::createFromReaderConfiguration(node);
        if (previous)
            contexts->remove(previous);
        if (sam)
            contexts->add(sam);
    }
}

std::string ISO7816ReaderUnitConfiguration::getDefaultXmlNodeName() const
{
    return "ISO7816ReaderUnitConfiguration";
}
}
