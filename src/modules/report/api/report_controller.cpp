#include "modules/report/api/report_controller.hpp"

namespace it3180 {

ReportController::ReportController(ReportService& service) : service_(service) {}

ApiResponse<std::vector<Household>>
ReportController::handleSearchHouseholds(std::string_view session_token,
                                         const HouseholdSearchQuery& query, TimePoint now) const
{
    std::vector<Household> households;
    Result res = service_.searchHouseholds(session_token, query, households, now);
    if (!res.success) {
        return ApiResponse<std::vector<Household>>{errorCodeToHttpStatus(res.code), false,
                                                   res.message, std::nullopt};
    }
    return ApiResponse<std::vector<Household>>{200, true, res.message, std::move(households)};
}

ApiResponse<std::vector<PaymentHistoryRecord>>
ReportController::handleGetHouseholdPayments(std::string_view session_token,
                                             std::string_view apartment_code, TimePoint now) const
{
    std::vector<PaymentHistoryRecord> payments;
    Result res = service_.getHouseholdPaymentHistory(session_token, apartment_code, payments, now);
    if (!res.success) {
        return ApiResponse<std::vector<PaymentHistoryRecord>>{errorCodeToHttpStatus(res.code),
                                                              false, res.message, std::nullopt};
    }
    return ApiResponse<std::vector<PaymentHistoryRecord>>{200, true, res.message,
                                                          std::move(payments)};
}

ApiResponse<HouseholdDetailWithPayments>
ReportController::handleGetHouseholdDetailWithPayments(std::string_view session_token,
                                                       std::string_view apartment_code,
                                                       TimePoint now) const
{
    std::optional<HouseholdDetailWithPayments> detail;
    Result res =
        service_.getHouseholdDetailWithPayments(session_token, apartment_code, detail, now);
    if (!res.success) {
        return ApiResponse<HouseholdDetailWithPayments>{errorCodeToHttpStatus(res.code), false,
                                                        res.message, std::nullopt};
    }
    return ApiResponse<HouseholdDetailWithPayments>{200, true, res.message, std::move(detail)};
}

} // namespace it3180
