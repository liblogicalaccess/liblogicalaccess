/**
 * \file capfile.cpp
 * \brief Java Card package to load in a card.
 */

#include <logicalaccess/plugins/cards/globalplatform/capfile.hpp>

#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/cards/globalplatform/zipreader.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <algorithm>
#include <fstream>
#include <iterator>

namespace logicalaccess
{
namespace
{
struct Component
{
    const char *name;
    unsigned char tag;
    bool isRequired;
};

/// In the order of the Java Card specification. "Debug" and "Descriptor" are not for the
/// card.
const Component COMPONENTS[] = {{"Header", 1, true},
                                {"Directory", 2, true},
                                {"Import", 4, true},
                                {"Applet", 3, false},
                                {"Class", 6, true},
                                {"Method", 7, true},
                                {"StaticField", 8, true},
                                {"Export", 10, false},
                                {"ConstantPool", 5, true},
                                {"RefLocation", 9, true},
                                {"StaticResources", 13, false}};

const std::string EXTENSION = ".cap";
const std::string FOLDER    = "/javacard/";

constexpr size_t COMPONENT_HEADER_SIZE = 3; // Tag and length

void require(bool condition, const std::string &message = "The CAP file is damaged.")
{
    EXCEPTION_ASSERT_WITH_LOG(condition, LibLogicalAccessException, message);
}

/// The file name without its folder, that must be "javacard". Empty for the other files.
std::string getComponentName(const std::string &path)
{
    const auto folder = ("/" + path).rfind(FOLDER);
    if (folder == std::string::npos || path.size() < EXTENSION.size() ||
        path.compare(path.size() - EXTENSION.size(), EXTENSION.size(), EXTENSION) != 0)
        return "";
    const auto begin = folder + FOLDER.size() - 1;
    return path.substr(begin, path.size() - EXTENSION.size() - begin);
}

class Reader
{
  public:
    explicit Reader(const ByteVector &data)
        : data_(data)
        , offset_(COMPONENT_HEADER_SIZE)
    {
    }

    ByteVector bytes(size_t size)
    {
        require(size <= data_.size() - offset_);
        const auto begin = data_.begin() + offset_;
        offset_ += size;
        return ByteVector(begin, begin + size);
    }

    unsigned char byte()
    {
        return bytes(1)[0];
    }

    ByteVector aid()
    {
        const auto size = byte();
        require(size >= 5 && size <= 16);
        return bytes(size);
    }

  private:
    const ByteVector &data_;
    size_t offset_;
};
}

CapFile CapFile::open(const std::string &path)
{
    std::ifstream file(path, std::ios::binary);
    require(file.is_open(), "Cannot open the CAP file " + path);
    const ByteVector content{std::istreambuf_iterator<char>(file),
                             std::istreambuf_iterator<char>()};
    return CapFile(content);
}

CapFile::CapFile(const ByteVector &content)
{
    const auto files = globalplatform::readZip(
        content, [](const std::string &path) { return !getComponentName(path).empty(); });

    for (const auto &component : COMPONENTS)
    {
        const auto isComponent =
            [&component](const std::pair<const std::string, ByteVector> &f)
        { return getComponentName(f.first) == component.name; };
        const auto file = std::find_if(files.begin(), files.end(), isComponent);
        if (file == files.end())
        {
            require(!component.isRequired,
                    std::string("The file is not a CAP file: it has no ") +
                        component.name + " component.");
            continue;
        }
        require(std::find_if(std::next(file), files.end(), isComponent) == files.end(),
                "The CAP file has several packages.");

        const auto &data = file->second;
        require(data.size() >= COMPONENT_HEADER_SIZE && data[0] == component.tag &&
                static_cast<size_t>(data[1] << 8 | data[2]) ==
                    data.size() - COMPONENT_HEADER_SIZE);
        if (component.name == std::string("Header"))
            readHeader(data);
        else if (component.name == std::string("Applet"))
            readApplets(data);
        loadData_.insert(loadData_.end(), data.begin(), data.end());
    }
}

void CapFile::readHeader(const ByteVector &component)
{
    Reader reader(component);
    require(reader.bytes(4) == ByteVector({0xDE, 0xCA, 0xFF, 0xED}),
            "This format of CAP file is not supported.");
    reader.bytes(3); // Version of the format, and flags
    const auto minor = reader.byte();
    const auto major = reader.byte();
    version_         = std::to_string(major) + "." + std::to_string(minor);
    aid_             = reader.aid();
}

void CapFile::readApplets(const ByteVector &component)
{
    Reader reader(component);
    const auto count = reader.byte();
    for (unsigned int i = 0; i < count; ++i)
    {
        applets_.push_back(reader.aid());
        reader.bytes(2); // Address of its install method
    }
}
}
