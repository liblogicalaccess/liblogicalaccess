#pragma once

/**
 * \file test_card_safety.hpp
 * \brief Applications that no basic_* test suite may ever write, delete or erase.
 *
 * Shared by every suite that can erase a card (DUOX suites, basic_desfire_sam) : while one of these
 * applications is present on the card, a full card erase is refused.
 */

#include <cstdint>
#include <string>
#include <vector>

namespace basic_test
{

/** \brief Named card application. */
struct Application
{
    std::string name;
    std::uint32_t aid;
};

/** \brief Pre-provisioned applications : no write, no deletion and no card erase while one of them is present */
const std::vector<Application> &protectedApplications();

/** \brief Returns true when the AID belongs to protectedApplications(). */
bool isProtectedApplication(std::uint32_t aid);

} // namespace basic_test
