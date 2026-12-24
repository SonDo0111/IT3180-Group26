#pragma once

#include "core/auth_interface.hpp"

#include <crow.h>

namespace it3180 {

class IPaymentHistoryProvider;

void registerHouseholdRoutes(crow::SimpleApp& app, ISessionAuthorizer& auth,
                             const IPaymentHistoryProvider& payments, std::string database_url,
                             std::string (*sessionToken)(const crow::request&));

} // namespace it3180
