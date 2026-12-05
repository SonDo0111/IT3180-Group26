#pragma once

#include "modules/household/api/household_controller.hpp"
#include "modules/report/report.hpp"

#include <chrono>
#include <string_view>
#include <vector>

namespace it3180 {

// Presentation / API Controller aligned with docs/api-contract.md (US-11)
class ReportController {
public:
    explicit ReportController(ReportService& service);

    // GET /api/households?q=...&status=... (BQT, THU_QUY)
    ApiResponse<std::vector<Household>>
    handleSearchHouseholds(std::string_view session_token, const HouseholdSearchQuery& query,
                           TimePoint now = std::chrono::system_clock::now()) const;

    // GET /api/households/{code}/payments (BQT, THU_QUY)
    ApiResponse<std::vector<PaymentHistoryRecord>>
    handleGetHouseholdPayments(std::string_view session_token, std::string_view apartment_code,
                               TimePoint now = std::chrono::system_clock::now()) const;

    // GET /api/households/{code} with payment history (BQT, THU_QUY)
    ApiResponse<HouseholdDetailWithPayments>
    handleGetHouseholdDetailWithPayments(std::string_view session_token,
                                         std::string_view apartment_code,
                                         TimePoint now = std::chrono::system_clock::now()) const;

private:
    ReportService& service_;
};

} // namespace it3180
