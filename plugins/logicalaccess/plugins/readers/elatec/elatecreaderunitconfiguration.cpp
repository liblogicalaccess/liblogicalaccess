/**
 * \file elatecreaderunitconfiguration.cpp
 * \author Maxime C. <maxime@leosac.com>
 * \brief  Elatec reader unit configuration.
 */

#include <boost/property_tree/ptree.hpp>
#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/plugins/readers/elatec/elatecreaderunitconfiguration.hpp>
#include <logicalaccess/plugins/readers/elatec/elatecreaderprovider.hpp>

namespace logicalaccess
{
namespace
{
// In hexadecimal, as XML doesn't keep a carriage return.
std::string toHex(const std::string &text)
{
    return BufferHelper::getHex(ByteVector(text.begin(), text.end()));
}

std::string fromHex(const std::string &hex)
{
    const ByteVector bytes = BufferHelper::fromHexString(hex);
    return std::string(bytes.begin(), bytes.end());
}
}

ElatecReaderUnitConfiguration::ElatecReaderUnitConfiguration()
    : ReaderUnitConfiguration(READER_ELATEC)
{
    ElatecReaderUnitConfiguration::resetConfiguration();
}

ElatecReaderUnitConfiguration::~ElatecReaderUnitConfiguration()
{
}

void ElatecReaderUnitConfiguration::resetConfiguration()
{
    d_protocol              = EP_TWN4_SIMPLE;
    d_binaryFrames          = false;
    d_useCRC                = false;
    d_lowFrequencyTagTypes  = 0;
    d_highFrequencyTagTypes = 0;
    d_identifierFormat      = EIF_HEXADECIMAL;
    d_prefix.clear();
    d_suffix         = "\r";
    d_removalTimeout = 2000;
}

void ElatecReaderUnitConfiguration::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node;
    node.put("Protocol", getProtocolName(d_protocol));
    node.put("BinaryFrames", d_binaryFrames);
    node.put("UseCRC", d_useCRC);
    node.put("LowFrequencyTagTypes", d_lowFrequencyTagTypes);
    node.put("HighFrequencyTagTypes", d_highFrequencyTagTypes);
    node.put("IdentifierFormat", static_cast<int>(d_identifierFormat));
    node.put("Prefix", toHex(d_prefix));
    node.put("Suffix", toHex(d_suffix));
    node.put("RemovalTimeout", d_removalTimeout);
    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void ElatecReaderUnitConfiguration::unSerialize(boost::property_tree::ptree &node)
{
    d_protocol = getProtocolFromName(node.get("Protocol", getProtocolName(d_protocol)));
    d_binaryFrames          = node.get("BinaryFrames", d_binaryFrames);
    d_useCRC                = node.get("UseCRC", d_useCRC);
    d_lowFrequencyTagTypes  = node.get("LowFrequencyTagTypes", d_lowFrequencyTagTypes);
    d_highFrequencyTagTypes = node.get("HighFrequencyTagTypes", d_highFrequencyTagTypes);

    const int format = node.get("IdentifierFormat", static_cast<int>(d_identifierFormat));
    EXCEPTION_ASSERT_WITH_LOG(format >= EIF_HEXADECIMAL && format <= EIF_BINARY,
                              std::invalid_argument, "Unknown identifier format.");
    d_identifierFormat = static_cast<ElatecIdentifierFormat>(format);

    d_prefix = fromHex(node.get("Prefix", toHex(d_prefix)));
    setSuffix(fromHex(node.get("Suffix", toHex(d_suffix))));
    d_removalTimeout = node.get("RemovalTimeout", d_removalTimeout);
}

std::string ElatecReaderUnitConfiguration::getDefaultXmlNodeName() const
{
    return "ElatecReaderUnitConfiguration";
}

std::string ElatecReaderUnitConfiguration::getProtocolName(ElatecProtocol protocol)
{
    switch (protocol)
    {
    case EP_TWN4_STANDARD: return "TWN4Standard";
    case EP_TWN3: return "TWN3";
    default: return "TWN4Simple";
    }
}

ElatecProtocol
ElatecReaderUnitConfiguration::getProtocolFromName(const std::string &name)
{
    for (const auto protocol : {EP_TWN4_SIMPLE, EP_TWN4_STANDARD, EP_TWN3})
    {
        if (name == getProtocolName(protocol))
            return protocol;
    }
    THROW_EXCEPTION_WITH_LOG(std::invalid_argument,
                             "Unknown Elatec protocol: \"" + name +
                                 "\". Use TWN4Simple, TWN4Standard or TWN3.");
}

void ElatecReaderUnitConfiguration::setSuffix(const std::string &suffix)
{
    EXCEPTION_ASSERT_WITH_LOG(!suffix.empty(), std::invalid_argument,
                              "The suffix can't be empty.");
    d_suffix = suffix;
}
}
