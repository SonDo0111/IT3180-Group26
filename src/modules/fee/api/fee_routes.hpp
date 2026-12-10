#pragma once

#include "modules/fee/fee.hpp"

#include <crow.h>

namespace it3180 {

void registerFeeRoutes(crow::SimpleApp& app, FeeService& service,
                       std::string (*sessionToken)(const crow::request&));

} // namespace it3180
