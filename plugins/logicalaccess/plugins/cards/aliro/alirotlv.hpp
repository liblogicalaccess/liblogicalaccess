/**
 * \file alirotlv.hpp
 * \brief BER-TLV data of Aliro.
 */

#ifndef LOGICALACCESS_ALIROTLV_HPP
#define LOGICALACCESS_ALIROTLV_HPP

#include <logicalaccess/bertlv.hpp>

namespace logicalaccess
{
namespace aliro
{
using bertlv::encodeTLV;
using bertlv::findTLV;
using bertlv::parseTLV;
using bertlv::TLVData;
}
}

#endif /* LOGICALACCESS_ALIROTLV_HPP */
