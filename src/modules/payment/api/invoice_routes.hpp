#pragma once

#include "modules/payment/payment.hpp"

#include <crow.h>

namespace it3180 {

void registerInvoiceRoutes(crow::SimpleApp& app, InvoiceService& service,
                           std::string (*sessionToken)(const crow::request&));

} // namespace it3180
