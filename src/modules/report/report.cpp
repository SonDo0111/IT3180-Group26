#include "modules/report/report.hpp"

#include <string>

namespace it3180 {

ReportService::ReportService(ISessionAuthorizer& auth_service,
                             const IHouseholdRepository& household_repo,
                             const IPaymentHistoryProvider& payment_provider)
    : auth_service_(auth_service), household_repo_(household_repo),
      payment_provider_(payment_provider)
{
}

Result ReportService::searchHouseholds(std::string_view session_token,
                                       const HouseholdSearchQuery& query,
                                       std::vector<Household>& out_households, TimePoint now) const
{
    Result auth = auth_service_.authorizeAction(session_token, Permission::ViewHousehold, now);
    if (!auth.success) {
        return auth;
    }

    out_households = household_repo_.searchHouseholds(query.keyword, query.status_filter);

    // US-11 Scenario 3: Notify when no matching household is found
    if (out_households.empty()) {
        return Result::fail("Khong tim thay ho gia dinh phu hop.", ErrorCode::kNotFound);
    }

    return Result::ok("Tra cuu ho gia dinh thanh cong.");
}

Result ReportService::getHouseholdPaymentHistory(std::string_view session_token,
                                                 std::string_view apartment_code,
                                                 std::vector<PaymentHistoryRecord>& out_payments,
                                                 TimePoint now) const
{
    Result auth = auth_service_.authorizeAction(session_token, Permission::ViewHousehold, now);
    if (!auth.success) {
        return auth;
    }

    std::string apt = trimCopy(apartment_code);
    if (!household_repo_.existsHousehold(apt)) {
        return Result::fail("Khong tim thay ho gia dinh voi so can ho " + apt + ".",
                            ErrorCode::kNotFound);
    }

    out_payments = payment_provider_.findPaymentsByApartment(apt);
    return Result::ok("Tra cuu lich su dong phi thanh cong.");
}

Result ReportService::getHouseholdDetailWithPayments(
    std::string_view session_token, std::string_view apartment_code,
    std::optional<HouseholdDetailWithPayments>& out_detail, TimePoint now) const
{
    Result auth = auth_service_.authorizeAction(session_token, Permission::ViewHousehold, now);
    if (!auth.success) {
        return auth;
    }

    std::string apt = trimCopy(apartment_code);
    auto hh_opt = household_repo_.findHouseholdByCode(apt);
    if (!hh_opt.has_value()) {
        out_detail = std::nullopt;
        return Result::fail("Khong tim thay ho gia dinh voi so can ho " + apt + ".",
                            ErrorCode::kNotFound);
    }

    HouseholdDetailWithPayments detail{};
    detail.household = std::move(hh_opt.value());
    detail.payment_history = payment_provider_.findPaymentsByApartment(apt);
    out_detail = std::move(detail);
    return Result::ok("Tra cuu chi tiet ho va lich su dong phi thanh cong.");
}

} // namespace it3180
