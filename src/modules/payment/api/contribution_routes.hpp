#pragma once

#include "modules/payment/contributions.hpp"

#include <crow.h>

namespace it3180 {

void registerContributionRoutes(crow::SimpleApp& app, ContributionService& service,
                                 std::string (*sessionToken)(const crow::request&));

} // namespace it3180
