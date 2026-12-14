/**
 * \file test_card_safety.cpp
 * \brief Implementation of the protected application list (see test_card_safety.hpp).
 */

#include <common/test_card_safety.hpp>

#include <algorithm>

namespace basic_test
{

const std::vector<Application> &protectedApplications()
{
    // Factory EV Charging application : commonly displayed as 0xF61010, 0x1010F6 in MSB first representation
    static const std::vector<Application> applications = {{"Factory EV Charging", 0x1010F6}};
    return applications;
}

bool isProtectedApplication(std::uint32_t aid)
{
    const auto &applications = protectedApplications();
    return std::any_of(applications.begin(), applications.end(),
                       [aid](const Application &application) { return application.aid == aid; });
}

} // namespace basic_test
