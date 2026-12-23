/**
 * \file pkcskeystoragecontext.cpp
 * \brief Connection to a PKCS#11 token.
 */

#include <logicalaccess/cards/pkcskeystoragecontext.hpp>
#include <logicalaccess/cards/pkcskeystorage.hpp>
#include <logicalaccess/dynlibrary/librarymanager.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>
#include <logicalaccess/services/pkcs_connection.hpp>

#include <boost/property_tree/ptree.hpp>

namespace logicalaccess
{
std::shared_ptr<PKCSConnection> PKCSKeyStorageContext::getConnection()
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!connection_)
    {
        EXCEPTION_ASSERT_WITH_LOG(
            hasRuntimePassword_ || !runtimePasswordRequired_, LibLogicalAccessException,
            "The application must provide the password of the PKCS#11 key storage context '" +
                getName() + "'.");
        connection_ = LibraryManager::getInstance()->getPKCSConnection(
            libraryPath_, properties_, slotId_,
            hasRuntimePassword_ ? runtimePassword_ : password_);
    }
    return connection_;
}

void PKCSKeyStorageContext::open()
{
    getConnection()->open();
}

void PKCSKeyStorageContext::close()
{
    // Declared before the lock, to close the connection once it is released.
    std::shared_ptr<PKCSConnection> connection;
    std::lock_guard<std::mutex> lock(mutex_);
    connection.swap(connection_);
}

bool PKCSKeyStorageContext::isOpen() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return connection_ && connection_->isOpen();
}

std::shared_ptr<KeyStorage> PKCSKeyStorageContext::bind(const std::shared_ptr<Key> &key)
{
    const auto storage =
        std::dynamic_pointer_cast<PKCSKeyStorage>(key ? key->getKeyStorage() : nullptr);
    EXCEPTION_ASSERT_WITH_LOG(storage, LibLogicalAccessException,
                              "A PKCS#11 context requires a key with a PKCS#11 key storage.");
    return std::make_shared<PKCSKeyStorage>(
        *storage, std::static_pointer_cast<PKCSKeyStorageContext>(shared_from_this()));
}

const std::string &PKCSKeyStorageContext::getLibraryPath() const
{
    return libraryPath_;
}

void PKCSKeyStorageContext::setLibraryPath(const std::string &path)
{
    close();
    libraryPath_ = path;
}

const std::unordered_map<std::string, std::string> &PKCSKeyStorageContext::getProperties() const
{
    return properties_;
}

void PKCSKeyStorageContext::setProperties(
    const std::unordered_map<std::string, std::string> &properties)
{
    close();
    properties_ = properties;
}

size_t PKCSKeyStorageContext::getSlotId() const
{
    return slotId_;
}

void PKCSKeyStorageContext::setSlotId(size_t slotId)
{
    close();
    slotId_ = slotId;
}

const std::string &PKCSKeyStorageContext::getPassword() const
{
    return password_;
}

void PKCSKeyStorageContext::setPassword(const std::string &password)
{
    close();
    password_                = password;
    runtimePasswordRequired_ = false;
}

void PKCSKeyStorageContext::setRuntimePassword(const std::string &password)
{
    close();
    runtimePassword_    = password;
    hasRuntimePassword_ = true;
    // Without a password in the settings, another process will need one from its application.
    if (password_.empty())
        runtimePasswordRequired_ = true;
}

void PKCSKeyStorageContext::requireRuntimePassword()
{
    close();
    password_.clear();
    runtimePasswordRequired_ = true;
}

bool PKCSKeyStorageContext::isRuntimePasswordRequired() const
{
    return runtimePasswordRequired_;
}

void PKCSKeyStorageContext::serializeSettings(boost::property_tree::ptree &node)
{
    node.put("LibraryPath", libraryPath_);
    boost::property_tree::ptree properties;
    for (const auto &property : properties_)
    {
        boost::property_tree::ptree propertyNode;
        propertyNode.put("Name", property.first);
        propertyNode.put("Value", property.second);
        properties.add_child("Property", propertyNode);
    }
    node.add_child("Properties", properties);
    node.put("SlotId", slotId_);
    node.put("RuntimePasswordRequired", runtimePasswordRequired_);
    if (!runtimePasswordRequired_)
        node.put("Password", password_);
}

void PKCSKeyStorageContext::unSerializeSettings(boost::property_tree::ptree &node)
{
    close();
    libraryPath_ = node.get_child("LibraryPath").get_value<std::string>();
    properties_.clear();
    const auto properties = node.get_child_optional("Properties");
    if (properties)
    {
        for (const auto &property : *properties)
        {
            if (property.first == "Property")
                properties_[property.second.get<std::string>("Name")] =
                    property.second.get<std::string>("Value");
        }
    }
    slotId_                  = node.get_child("SlotId").get_value<size_t>();
    runtimePasswordRequired_ = node.get<bool>("RuntimePasswordRequired", false);
    password_ = runtimePasswordRequired_ ? "" : node.get<std::string>("Password", "");
}
}
