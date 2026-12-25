//
// Created by xaqq on 3/21/19.
//

#ifndef LOGICALACCESS_SEOSFORMAT_HPP
#define LOGICALACCESS_SEOSFORMAT_HPP

#include "logicalaccess/lla_core_api.hpp"

namespace logicalaccess
{

/**
 * \brief Options of a format that is stored on a Seos card.
 */
class SeosFormat
{
  public:
    SeosFormat() : dont_wrap_with_so(false) {}
    /**
     * \brief Write the data as it is, instead of in a secure object.
     */
    bool dont_wrap_with_so;
};

/**
 * \brief A format with the options for Seos cards.
 * \tparam T The format.
 */
template <typename T>
class LLA_CORE_API SeosFormatT : public T, public SeosFormat
{
};

}

#endif // LOGICALACCESS_SEOSFORMAT_HPP
