#include "core/auth_interface.hpp"
#include "core/types.hpp"
#include "modules/household/infra/in_memory_household_repository.hpp"
#include "modules/report/api/report_controller.hpp"
#include "modules/report/infra/in_memory_payment_history_provider.hpp"
#include "modules/report/report.hpp"

#include <cassert>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <unordered_map>

namespace {

using namespace it3180;

class FakeSessionAuthorizer final : public ISessionAuthorizer {
public:
    void addSession(std::string token, std::string username, Role role)
    {
        sessions_[std::move(token)] = SessionInfo{std::move(username), role};
    }

    Result authorizeAction(std::string_view session_token, Permission required_permission,
                           TimePoint /*now*/) override
    {
        auto it = sessions_.find(std::string(session_token));
        if (it == sessions_.end()) {
            return Result::fail("Phien dang nhap khong hop le.", ErrorCode::kUnauthorized);
        }
        if (!hasPermission(it->second.role, required_permission)) {
            return Result::fail("Khong co quyen thuc hien chuc nang nay.", ErrorCode::kForbidden);
        }
        return Result::ok();
    }

    std::optional<SessionInfo> getSessionInfo(std::string_view session_token) const override
    {
        auto it = sessions_.find(std::string(session_token));
        if (it == sessions_.end()) {
            return std::nullopt;
        }
        return it->second;
    }

private:
    std::unordered_map<std::string, SessionInfo> sessions_{};
};

void testUs11Scenarios()
{
    FakeSessionAuthorizer auth;
    auth.addSession("tok_bqt", "bqt_admin", Role::BQT);
    auth.addSession("tok_cashier", "thuquy01", Role::ThuQuy);

    InMemoryHouseholdRepository hh_repo;
    InMemoryPaymentHistoryProvider pay_provider;

    Household hh1{
        "1205", 12, 75.0, "Nguyễn Văn An", "0901234567", "2025-02-01", HouseholdStatus::kActive,
        {}};
    Household hh2{
        "1502", 15, 90.0, "Trần Thị Bình", "0912345678", "2025-01-10", HouseholdStatus::kActive,
        {}};
    Household hh3{
        "0803", 8, 65.5, "Nguyễn Văn Cường", "0987654321", "2024-06-15", HouseholdStatus::kMovedOut,
        {}};
    hh_repo.saveHousehold(hh1);
    hh_repo.saveHousehold(hh2);
    hh_repo.saveHousehold(hh3);

    pay_provider.addPaymentRecord(PaymentHistoryRecord{"RCP-001", "INV-2026-10-1205", "1205",
                                                       "2026-10", 450000, "2026-10-05", "TRANSFER",
                                                       "PAID"});
    pay_provider.addPaymentRecord(PaymentHistoryRecord{
        "RCP-002", "INV-2026-11-1205", "1205", "2026-11", 450000, "2026-11-04", "CASH", "PAID"});

    ReportService service(auth, hh_repo, pay_provider);
    ReportController controller(service);
    TimePoint t0 = std::chrono::system_clock::now();

    // Unauthenticated request -> 401
    auto r_unauth = controller.handleSearchHouseholds("bad_tok", HouseholdSearchQuery{"1205"}, t0);
    assert(r_unauth.status_code == 401);

    // US-11 Scenario 1: Search by apartment code (both BQT and ThuQuy allowed)
    auto s1_apt =
        controller.handleSearchHouseholds("tok_cashier", HouseholdSearchQuery{"1205"}, t0);
    assert(s1_apt.success && s1_apt.status_code == 200);
    assert(s1_apt.data.has_value() && s1_apt.data->size() == 1);
    assert(s1_apt.data->at(0).apartment_code == "1205");

    // US-11 Scenario 5: Accent-insensitive partial head name search ("nguyen van" -> "Nguyễn Văn
    // An" & "Nguyễn Văn Cường")
    auto s5_unaccent =
        controller.handleSearchHouseholds("tok_bqt", HouseholdSearchQuery{"nguyen van"}, t0);
    assert(s5_unaccent.success && s5_unaccent.status_code == 200);
    assert(s5_unaccent.data.has_value() && s5_unaccent.data->size() == 2);

    // Also test Vietnamese đ/Đ folding ("dang" -> "Đặng")
    Household hh4{
        "1804", 18, 88.0, "Đặng Minh Đức", "0933222111", "2025-04-01", HouseholdStatus::kActive,
        {}};
    hh_repo.saveHousehold(hh4);
    auto s5_d =
        controller.handleSearchHouseholds("tok_bqt", HouseholdSearchQuery{"dang minh duc"}, t0);
    assert(s5_d.success && s5_d.data->size() == 1);
    assert(s5_d.data->at(0).apartment_code == "1804");

    // US-11 Scenario 6: Filter by residency status (Active vs MovedOut)
    auto s6_active = controller.handleSearchHouseholds(
        "tok_bqt", HouseholdSearchQuery{"nguyen van", HouseholdStatus::kActive}, t0);
    assert(s6_active.success && s6_active.data->size() == 1);
    assert(s6_active.data->at(0).apartment_code == "1205");

    auto s6_moved_out = controller.handleSearchHouseholds(
        "tok_bqt", HouseholdSearchQuery{"nguyen van", HouseholdStatus::kMovedOut}, t0);
    assert(s6_moved_out.success && s6_moved_out.data->size() == 1);
    assert(s6_moved_out.data->at(0).apartment_code == "0803");

    // US-11 Scenario 3: No matching household -> 404 Not Found with notification message
    auto s3_empty =
        controller.handleSearchHouseholds("tok_bqt", HouseholdSearchQuery{"khong ton tai"}, t0);
    assert(!s3_empty.success && s3_empty.status_code == 404);

    // Non-Vietnamese Unicode query must also return 404 (not match all households!)
    auto s3_unicode =
        controller.handleSearchHouseholds("tok_bqt", HouseholdSearchQuery{"中文"}, t0);
    assert(!s3_unicode.success && s3_unicode.status_code == 404);

    // US-11 Scenario 2: View household details and payment history
    auto s2_payments = controller.handleGetHouseholdPayments("tok_cashier", "1205", t0);
    assert(s2_payments.success && s2_payments.status_code == 200);
    assert(s2_payments.data.has_value() && s2_payments.data->size() == 2);
    assert(s2_payments.data->at(0).receipt_id == "RCP-001");
    assert(s2_payments.data->at(1).amount_paid_vnd == 450000);

    auto s2_detail = controller.handleGetHouseholdDetailWithPayments("tok_bqt", "1205", t0);
    assert(s2_detail.success && s2_detail.status_code == 200);
    assert(s2_detail.data->household.head_name == "Nguyễn Văn An");
    assert(s2_detail.data->payment_history.size() == 2);

    auto s2_missing = controller.handleGetHouseholdPayments("tok_bqt", "9999", t0);
    assert(!s2_missing.success && s2_missing.status_code == 404);

    std::cout << "[PASS] US-11: Scenarios 1, 2, 3, 5, 6 & API contract checks passed.\n";
}

void testUs11Performance500Households()
{
    FakeSessionAuthorizer auth;
    auth.addSession("tok_bqt", "bqt_admin", Role::BQT);

    InMemoryHouseholdRepository hh_repo;
    InMemoryPaymentHistoryProvider pay_provider;

    // Populate 500 households across floors 06..30 (20 units per floor)
    int count = 0;
    for (int floor = 6; floor <= 30 && count < 500; ++floor) {
        for (int unit = 1; unit <= 20 && count < 500; ++unit) {
            std::ostringstream apt;
            apt << std::setw(2) << std::setfill('0') << floor << std::setw(2) << std::setfill('0')
                << unit;
            std::string head = (count == 499) ? "Nguyễn Văn Đặc Biệt" : ("Cư Dân Số " + apt.str());
            Household hh{
                apt.str(), floor, 75.0, head, "0900000000", "2025-01-01", HouseholdStatus::kActive,
                {}};
            hh_repo.saveHousehold(hh);
            ++count;
        }
    }
    assert(count == 500);

    ReportService service(auth, hh_repo, pay_provider);
    TimePoint t0 = std::chrono::system_clock::now();

    auto start = std::chrono::steady_clock::now();
    std::vector<Household> results;
    Result res = service.searchHouseholds("tok_bqt", HouseholdSearchQuery{"nguyen van dac biet"},
                                          results, t0);
    auto end = std::chrono::steady_clock::now();
    auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count();

    assert(res.success);
    assert(results.size() == 1);
    assert(results[0].apartment_code == "3020");
    // US-11 Scenario 4: Search across 500 households completes within 2 seconds (2000 ms)
    assert(elapsed_ms < 2000);

    std::cout << "[PASS] US-11 Scenario 4: Search over 500 households completed in " << elapsed_ms
              << " ms (< 2000 ms).\n";
}

} // namespace

int main()
{
    testUs11Scenarios();
    testUs11Performance500Households();
    std::cout << "=== ALL US-11 HOUSEHOLD LOOKUP & PAYMENT HISTORY UNIT TESTS PASSED ===\n";
    return 0;
}
