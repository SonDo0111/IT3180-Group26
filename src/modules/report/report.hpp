#pragma once

#include "core/auth_interface.hpp"
#include "core/types.hpp"
#include "modules/household/domain/household_repository.hpp"
#include "modules/report/domain/payment_history_provider.hpp"
#include "modules/report/domain/report_entities.hpp"

#include <chrono>
#include <optional>
#include <string_view>
#include <vector>

namespace it3180 {

class ReportService {
public:
    ReportService(ISessionAuthorizer& auth_service, const IHouseholdRepository& household_repo,
                  const IPaymentHistoryProvider& payment_provider);

    // US-11 Scenario 1, 3, 4, 5, 6: Search households by apartment code or accent-folded head name
    // with optional residency status filter
    Result searchHouseholds(std::string_view session_token, const HouseholdSearchQuery& query,
                            std::vector<Household>& out_households,
                            TimePoint now = std::chrono::system_clock::now()) const;

    // US-11 Scenario 2: View payment history for a specific household
    Result getHouseholdPaymentHistory(std::string_view session_token,
                                      std::string_view apartment_code,
                                      std::vector<PaymentHistoryRecord>& out_payments,
                                      TimePoint now = std::chrono::system_clock::now()) const;

    // US-11 Scenario 2: View household details together with payment history
    Result getHouseholdDetailWithPayments(std::string_view session_token,
                                          std::string_view apartment_code,
                                          std::optional<HouseholdDetailWithPayments>& out_detail,
                                          TimePoint now = std::chrono::system_clock::now()) const;

private:
    ISessionAuthorizer& auth_service_;
    const IHouseholdRepository& household_repo_;
    const IPaymentHistoryProvider& payment_provider_;
};

} // namespace it3180
