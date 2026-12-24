#pragma once

#include "modules/report/financial_report.hpp"

#include <crow.h>

namespace it3180 {

void registerFinancialReportRoutes(crow::SimpleApp& app, FinancialReportService& service,
                                   std::string (*sessionToken)(const crow::request&));

} // namespace it3180
