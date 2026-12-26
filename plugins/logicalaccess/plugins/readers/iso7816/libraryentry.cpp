#include <string>
#include <memory>
#include <logicalaccess/plugins/cards/twic/twiccommands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/twiciso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/cps3iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireiso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireev1iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireev2iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireev3iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/iso7816iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/nedapmobileaccessiso7816commands.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirechip.hpp>
#include <logicalaccess/plugins/readers/iso7816/lla_readers_iso7816_api.hpp>
#include <logicalaccess/plugins/readers/iso7816/calypsosamkeystoragecontext.hpp>
#include <logicalaccess/plugins/readers/iso7816/samkeystoragecontext.hpp>

extern "C" {
LLA_READERS_ISO7816_API char *getLibraryName()
{
    return (char *)"ISO7816";
}

LLA_READERS_ISO7816_API void
getTwicISO7816Commands(std::shared_ptr<logicalaccess::Commands> *commands)
{
    if (commands != nullptr)
    {
        *commands = std::make_shared<logicalaccess::TwicISO7816Commands>();
    }
}

LLA_READERS_ISO7816_API void
getCPS3ISO7816Commands(std::shared_ptr<logicalaccess::Commands> *commands)
{
    if (commands != nullptr)
    {
        *commands = std::make_shared<logicalaccess::CPS3ISO7816Commands>();
    }
}

LLA_READERS_ISO7816_API void
getDESFireISO7816Commands(std::shared_ptr<logicalaccess::Commands> *commands)
{
    if (commands != nullptr)
    {
        *commands = std::make_shared<logicalaccess::DESFireISO7816Commands>();
    }
}

LLA_READERS_ISO7816_API void
getDESFireEV2ISO7816Commands(std::shared_ptr<logicalaccess::Commands> *commands)
{
	if (commands != nullptr)
	{
		*commands = std::make_shared<logicalaccess::DESFireEV2ISO7816Commands>();
	}
}

LLA_READERS_ISO7816_API void
getDESFireEV3ISO7816Commands(std::shared_ptr<logicalaccess::Commands> *commands)
{
	if (commands != nullptr)
	{
		*commands = std::make_shared<logicalaccess::DESFireEV3ISO7816Commands>();
	}
}

LLA_READERS_ISO7816_API void
setCryptoContextDESFireISO7816Commands(std::shared_ptr<logicalaccess::Commands> *commands,
                                       std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (commands != nullptr && chip != nullptr)
    {
        const auto desfireChip =
            std::dynamic_pointer_cast<logicalaccess::DESFireChip>(*chip);
        if (desfireChip && desfireChip->getCrypto())
            desfireChip->getCrypto()->setCryptoContext(desfireChip->getChipIdentifier());
    }
}

LLA_READERS_ISO7816_API void
getDESFireEV1ISO7816Commands(std::shared_ptr<logicalaccess::Commands> *commands)
{
    if (commands != nullptr)
    {
        *commands = std::make_shared<logicalaccess::DESFireEV1ISO7816Commands>();
    }
}

LLA_READERS_ISO7816_API void setCryptoContextDESFireEV1ISO7816Commands(
    std::shared_ptr<logicalaccess::Commands> *commands,
    std::shared_ptr<logicalaccess::Chip> *chip)
{
    if (commands != nullptr && chip != nullptr)
    {
        const auto desfireChip =
            std::dynamic_pointer_cast<logicalaccess::DESFireChip>(*chip);
        if (desfireChip && desfireChip->getCrypto())
            desfireChip->getCrypto()->setCryptoContext(desfireChip->getChipIdentifier());
    }
}

LLA_READERS_ISO7816_API void
getISO7816ISO7816Commands(std::shared_ptr<logicalaccess::Commands> *commands)
{
    if (commands != nullptr)
    {
        *commands = std::make_shared<logicalaccess::ISO7816ISO7816Commands>();
    }
}

LLA_READERS_ISO7816_API void getNedapMobileAccessISO7816Commands(
    std::shared_ptr<logicalaccess::Commands> *commands)
{
    if (commands != nullptr)
    {
        *commands = std::make_shared<logicalaccess::NedapMobileAccessISO7816Commands>();
    }
}

LLA_READERS_ISO7816_API void
getSAMKeyStorageContext(std::shared_ptr<logicalaccess::KeyStorageContext> *context)
{
    if (context != nullptr)
    {
        *context = std::make_shared<logicalaccess::SAMKeyStorageContext>();
    }
}

LLA_READERS_ISO7816_API void
getCalypsoSAMKeyStorageContext(std::shared_ptr<logicalaccess::KeyStorageContext> *context)
{
    if (context != nullptr)
    {
        *context = std::make_shared<logicalaccess::CalypsoSAMKeyStorageContext>();
    }
}
}
