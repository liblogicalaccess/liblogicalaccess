#include <logicalaccess/bufferhelper.hpp>
#include <logicalaccess/plugins/cards/desfire/desfirekey.hpp>
#include <logicalaccess/services/accesscontrol/formats/wiegand26format.hpp>

#include <iostream>

int main()
{
    logicalaccess::Wiegand26Format format;
    format.setFacilityCode(67);
    format.setUid(1000);
    std::cout << "Wiegand 26: " << logicalaccess::BufferHelper::getHex(format.getLinearData())
              << std::endl;

    logicalaccess::DESFireKey key;
    return key.getLength() == 16 ? 0 : 1;
}
