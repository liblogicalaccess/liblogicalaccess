/**
 * \file keystoragecontext.cpp
 * \brief Live connections to the key stores used by key storages.
 */

#include <logicalaccess/cards/keystoragecontext.hpp>
#include <logicalaccess/cards/pkcskeystoragecontext.hpp>
#include <logicalaccess/cards/tpmkeystoragecontext.hpp>
#include <logicalaccess/dynlibrary/librarymanager.hpp>
#include <logicalaccess/myexception.hpp>
#include <logicalaccess/plugins/llacommon/logs.hpp>

#include <boost/property_tree/ptree.hpp>

#include <algorithm>
#include <utility>

namespace logicalaccess
{
KeyStorageContext::KeyStorageContext(std::string name, bool required)
    : name_(std::move(name))
    , required_(required)
{
}

std::string KeyStorageContext::getName() const
{
    return name_;
}

void KeyStorageContext::setName(const std::string &name)
{
    name_ = name;
}

bool KeyStorageContext::isRequired() const
{
    return required_;
}

void KeyStorageContext::setRequired(bool required)
{
    required_ = required;
}

std::shared_ptr<KeyStorageContext> KeyStorageContext::createFromType(KeyStorageType type)
{
    if (type == KST_PKCS)
        return std::make_shared<PKCSKeyStorageContext>();
    if (type == KST_TPM)
        return std::make_shared<TPMKeyStorageContext>();
    if (type == KST_SAM || type == KST_CALYPSO_SAM)
    {
        const auto context = LibraryManager::getInstance()->getKeyStorageContext(
            type == KST_SAM ? "SAM" : "CalypsoSAM");
        EXCEPTION_ASSERT_WITH_LOG(context, LibLogicalAccessException,
                                  "Cannot use a SAM: the ISO7816 reader plugin is missing.");
        return context;
    }
    THROW_EXCEPTION_WITH_LOG(LibLogicalAccessException,
                             "No key storage context exists for key storage type " +
                                 std::to_string(type) + ".");
}

void KeyStorageContext::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node;
    node.put("<xmlattr>.type", static_cast<unsigned int>(getType()));
    node.put("Name", name_);
    node.put("Required", required_);
    serializeSettings(node);
    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void KeyStorageContext::unSerialize(boost::property_tree::ptree &node)
{
    name_     = node.get_child("Name").get_value<std::string>();
    required_ = node.get<bool>("Required", required_);
    unSerializeSettings(node);
}

void KeyStorageContextRegistry::add(std::shared_ptr<KeyStorageContext> context)
{
    EXCEPTION_ASSERT_WITH_LOG(context, LibLogicalAccessException,
                              "Cannot add a null key storage context.");
    EXCEPTION_ASSERT_WITH_LOG(
        !getKeyStorageContext(context->getType(), context->getName()),
        LibLogicalAccessException,
        "There already is a key storage context named '" + context->getName() + "'.");
    std::lock_guard<std::mutex> lock(mutex_);
    contexts_.push_back(std::move(context));
}

void KeyStorageContextRegistry::remove(const std::shared_ptr<KeyStorageContext> &context)
{
    std::lock_guard<std::mutex> lock(mutex_);
    contexts_.erase(std::remove(contexts_.begin(), contexts_.end(), context), contexts_.end());
}

void KeyStorageContextRegistry::clear()
{
    std::lock_guard<std::mutex> lock(mutex_);
    contexts_.clear();
}

std::vector<std::shared_ptr<KeyStorageContext>> KeyStorageContextRegistry::getContexts() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return contexts_;
}

std::shared_ptr<KeyStorageContext>
KeyStorageContextRegistry::getKeyStorageContext(KeyStorageType type,
                                                const std::string &name) const
{
    for (const auto &context : getContexts())
    {
        if (context->getType() == type && context->getName() == name)
            return context;
    }
    return nullptr;
}

void KeyStorageContextRegistry::open()
{
    for (const auto &context : getContexts())
    {
        try
        {
            context->open();
        }
        catch (const std::exception &e)
        {
            LOG(LogLevel::ERRORS) << "Cannot open the key storage context '"
                                  << context->getName() << "': " << e.what();
            if (context->isRequired())
            {
                close();
                throw;
            }
        }
    }
}

void KeyStorageContextRegistry::close()
{
    for (const auto &context : getContexts())
    {
        try
        {
            context->close();
        }
        catch (const std::exception &e)
        {
            LOG(LogLevel::ERRORS) << "Cannot close the key storage context '"
                                  << context->getName() << "': " << e.what();
        }
    }
}

std::string KeyStorageContextRegistry::getDefaultXmlNodeName() const
{
    return "KeyStorageContexts";
}

void KeyStorageContextRegistry::serialize(boost::property_tree::ptree &parentNode)
{
    boost::property_tree::ptree node;
    for (const auto &context : getContexts())
        context->serialize(node);
    parentNode.add_child(getDefaultXmlNodeName(), node);
}

void KeyStorageContextRegistry::unSerialize(boost::property_tree::ptree &node)
{
    KeyStorageContextRegistry loaded;
    for (auto &child : node)
    {
        const auto type = child.second.get_optional<unsigned int>("<xmlattr>.type");
        if (!type)
            continue; // Not a context: an XML comment, for example.
        auto context = KeyStorageContext::createFromType(static_cast<KeyStorageType>(*type));
        context->unSerialize(child.second);
        loaded.add(context);
    }

    std::lock_guard<std::mutex> lock(mutex_);
    contexts_.swap(loaded.contexts_);
}

std::shared_ptr<KeyStorage>
resolveKeyStorage(const std::shared_ptr<Key> &key,
                  const std::shared_ptr<KeyStorageContextProvider> &provider)
{
    const auto storage = key ? key->getKeyStorage() : nullptr;
    if (!storage || !storage->needsContext())
        return storage;

    const auto name    = storage->getContextName();
    const auto context = provider ? provider->getKeyStorageContext(storage->getType(), name)
                                  : nullptr;
    EXCEPTION_ASSERT_WITH_LOG(context, LibLogicalAccessException,
                              "The key needs the key storage context '" + name + "' (" +
                                  storage->getDefaultXmlNodeName() +
                                  "), which is not configured.");
    return context->bind(key);
}
}
