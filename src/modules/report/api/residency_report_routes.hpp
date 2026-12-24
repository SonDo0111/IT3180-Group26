#pragma once

#include "modules/report/residency_report.hpp"

#include <crow.h>

namespace it3180 {

void registerResidencyReportRoutes(crow::SimpleApp& app, const ResidencyReportService& service,
                                   std::string (*sessionToken)(const crow::request&));

} // namespace it3180
