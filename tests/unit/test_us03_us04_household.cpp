#include "core/auth_interface.hpp"
#include "core/types.hpp"
#include "modules/household/api/household_controller.hpp"
#include "modules/household/household.hpp"
#include "modules/household/infra/in_memory_household_repository.hpp"

#include <cassert>
#include <chrono>
#include <cmath>
#include <iostream>
#include <string>
#include <unordered_map>

namespace {

using namespace it3180;
using namespace std::chrono_literals;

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

void testRbacEnforcement()
{
    FakeSessionAuthorizer auth;
    auth.addSession("tok_bqt", "bqt_admin", Role::BQT);
    auth.addSession("tok_cashier", "cashier_user", Role::ThuQuy);

    TimePoint t0 = std::chrono::system_clock::now();
    HouseholdService hh_service(auth);

    Result bqt_create = hh_service.createHousehold(
        "tok_bqt", HouseholdInput{"1001", "10", "80.0", "Pham Van A", "0909000111", "2025-01-01"},
        t0);
    assert(bqt_create.success);

    // ThuQuy cannot add residents (403 Forbidden)
    Result cashier_add = hh_service.addResident(
        "tok_cashier", "1001",
        ResidentInput{"Pham Van A", "1980-01-01", "Nam", "Chu ho", "001080000001"},
        YmdDate{2026, 11, 26}, t0);
    assert(!cashier_add.success);
    assert(cashier_add.code == ErrorCode::kForbidden);

    // Invalid token is rejected (401 Unauthorized)
    Result invalid_tok = hh_service.createHousehold(
        "bad_token", HouseholdInput{"1002", "10", "70.0", "Le Van B", "0909000222", "2025-01-01"},
        t0);
    assert(!invalid_tok.success);
    assert(invalid_tok.code == ErrorCode::kUnauthorized);

    std::cout << "[PASS] RBAC: Household/Resident authorization checks passed.\n";
}

void testUs03Scenarios()
{
    FakeSessionAuthorizer auth;
    auth.addSession("tok_bqt", "bqt_admin", Role::BQT);
    TimePoint t0 = std::chrono::system_clock::now();

    InMemoryHouseholdRepository repo;
    HouseholdService hh_service(auth, repo);
    const std::string token = "tok_bqt";

    // US-03 Scenario 1: Valid household creation appears in list
    Result s1 = hh_service.createHousehold(
        token, HouseholdInput{"1205", "12", "75.0", "Nguyen Van An", "0901234567", "2025-02-01"},
        t0);
    assert(s1.success);
    assert(hh_service.listHouseholds().size() == 1);

    // US-03 Scenario 2: Missing required field fails and does not save
    Result s2 = hh_service.createHousehold(
        token, HouseholdInput{"1206", "12", "75.0", "", "0901234567", "2025-02-01"}, t0);
    assert(!s2.success);
    assert(s2.code == ErrorCode::kInvalidInput);
    assert(hh_service.listHouseholds().size() == 1);

    // US-03 Scenario 3: Duplicate apartment code warns and fails (409 Conflict)
    Result s3 = hh_service.createHousehold(
        token, HouseholdInput{"1205", "12", "80.0", "Tran Van B", "0911222333", "2025-03-01"}, t0);
    assert(!s3.success);
    assert(s3.code == ErrorCode::kConflict);

    // US-03 Scenario 4: Area <= 0, non-numeric, or non-finite (NaN/Inf) fails
    Result s4_zero = hh_service.createHousehold(
        token, HouseholdInput{"1207", "12", "0", "Tran Van B", "0911222333", "2025-03-01"}, t0);
    assert(!s4_zero.success);
    Result s4_neg = hh_service.createHousehold(
        token, HouseholdInput{"1207", "12", "-45.5", "Tran Van B", "0911222333", "2025-03-01"}, t0);
    assert(!s4_neg.success);
    Result s4_nan = hh_service.createHousehold(
        token, HouseholdInput{"1207", "12", "NaN", "Tran Van B", "0911222333", "2025-03-01"}, t0);
    assert(!s4_nan.success);
    Result s4_inf = hh_service.createHousehold(
        token, HouseholdInput{"1207", "12", "inf", "Tran Van B", "0911222333", "2025-03-01"}, t0);
    assert(!s4_inf.success);
    Result s4_text = hh_service.createHousehold(
        token, HouseholdInput{"1207", "12", "75m2", "Tran Van B", "0911222333", "2025-03-01"}, t0);
    assert(!s4_text.success);

    // US-03 Scenario 5: Floor outside 06-30 or bad 4-digit apartment code fails
    Result s5_low_floor = hh_service.createHousehold(
        token, HouseholdInput{"0501", "05", "70.0", "Le Van C", "0922333444", "2025-03-01"}, t0);
    assert(!s5_low_floor.success);
    Result s5_high_floor = hh_service.createHousehold(
        token, HouseholdInput{"3101", "31", "70.0", "Le Van C", "0922333444", "2025-03-01"}, t0);
    assert(!s5_high_floor.success);
    Result s5_bad_fmt = hh_service.createHousehold(
        token, HouseholdInput{"A1205", "12", "70.0", "Le Van C", "0922333444", "2025-03-01"}, t0);
    assert(!s5_bad_fmt.success);

    // US-03 Scenario 6 & 7: Issue fee notice before updating area; update logs history and only
    // affects subsequent fee notices
    Result inv1 = hh_service.issueFeeNotice(token, "1205", "2026-10", 6000.0, t0);
    assert(inv1.success);

    Result s6 = hh_service.updateHousehold(
        token, "1205",
        HouseholdInput{"1205", "12", "85.0", "Nguyen Van An", "0988777666", "2025-02-01"},
        t0 + 1min);
    assert(s6.success);

    // Changing immutable apartment_code during updateHousehold fails with 400
    Result s6_wrong_apt = hh_service.updateHousehold(
        token, "1205",
        HouseholdInput{"1206", "12", "85.0", "Nguyen Van An", "0988777666", "2025-02-01"},
        t0 + 1min);
    assert(!s6_wrong_apt.success && s6_wrong_apt.code == ErrorCode::kInvalidInput);

    auto history = hh_service.getChangeHistory("1205");
    assert(history.size() == 1);
    assert(history[0].changed_by == "bqt_admin");
    assert(std::abs(history[0].old_area_m2 - 75.0) < 1e-6);
    assert(std::abs(history[0].new_area_m2 - 85.0) < 1e-6);

    Result inv2 = hh_service.issueFeeNotice(token, "1205", "2026-11", 6000.0, t0 + 2min);
    assert(inv2.success);

    auto notices = hh_service.getFeeNotices("1205");
    assert(notices.size() == 2);
    assert(std::abs(notices[0].billed_area_m2 - 75.0) < 1e-6);
    assert(std::abs(notices[0].total_fee - 450000.0) < 1e-6);
    assert(std::abs(notices[1].billed_area_m2 - 85.0) < 1e-6);
    assert(std::abs(notices[1].total_fee - 510000.0) < 1e-6);

    std::cout << "[PASS] US-03: All 7 Gherkin scenarios passed.\n";
}

void testUs04Scenarios()
{
    FakeSessionAuthorizer auth;
    auth.addSession("tok_bqt", "bqt_admin", Role::BQT);
    TimePoint t0 = std::chrono::system_clock::now();
    const std::string token = "tok_bqt";

    InMemoryHouseholdRepository repo;
    HouseholdService hh_service(auth, repo);
    hh_service.createHousehold(
        token, HouseholdInput{"1502", "15", "90.0", "Tran Thi Binh", "0912345678", "2025-01-10"},
        t0);

    YmdDate today{2026, 11, 26};

    // US-04 Scenario 1: Add valid adult resident with 12-digit CCCD
    Result s1 = hh_service.addResident(
        token, "1502", ResidentInput{"Tran Thi Binh", "1985-05-20", "Nu", "Chu ho", "001185012345"},
        today, t0);
    assert(s1.success);

    // US-04 Scenario 2: Missing required field fails
    Result s2 = hh_service.addResident(
        token, "1502", ResidentInput{"", "1990-01-01", "Nam", "Em trai", "001090012345"}, today,
        t0);
    assert(!s2.success);
    assert(s2.code == ErrorCode::kInvalidInput);

    // US-04 Scenario 3: Duplicate CCCD fails (409 Conflict)
    Result s3 = hh_service.addResident(
        token, "1502", ResidentInput{"Nguyen Van X", "1984-03-15", "Nam", "Chong", "001185012345"},
        today, t0);
    assert(!s3.success);
    assert(s3.code == ErrorCode::kConflict);

    // US-04 Scenario 4: CCCD not 12 digits or contains non-digit characters fails
    Result s4_short = hh_service.addResident(
        token, "1502", ResidentInput{"Nguyen Van X", "1984-03-15", "Nam", "Chong", "00118501"},
        today, t0);
    assert(!s4_short.success);
    Result s4_alpha = hh_service.addResident(
        token, "1502", ResidentInput{"Nguyen Van X", "1984-03-15", "Nam", "Chong", "00118501234A"},
        today, t0);
    assert(!s4_alpha.success);

    // US-04 Scenario 5: Resident under 14 years old with empty CCCD succeeds
    Result s5 = hh_service.addResident(
        token, "1502", ResidentInput{"Nguyen Bao Nam", "2018-08-12", "Nam", "Con", ""}, today, t0);
    assert(s5.success);

    // Adult (>= 14) with empty CCCD fails
    Result s5_adult_empty = hh_service.addResident(
        token, "1502", ResidentInput{"Nguyen Van X", "1984-03-15", "Nam", "Chong", ""}, today, t0);
    assert(!s5_adult_empty.success);

    // US-04 Scenario 6: Adding a second head of household ("Chu ho" / UTF-8 "CHỦ HỘ" / "Chu hộ")
    // fails (409 Conflict)
    Result s6 = hh_service.addResident(
        token, "1502", ResidentInput{"Nguyen Van X", "1984-03-15", "Nam", "Chu ho", "001084098765"},
        today, t0);
    assert(!s6.success);
    assert(s6.code == ErrorCode::kConflict);

    Result s6_utf8_upper = hh_service.addResident(
        token, "1502", ResidentInput{"Nguyen Van X", "1984-03-15", "Nam", "CHỦ HỘ", "001084098765"},
        today, t0);
    assert(!s6_utf8_upper.success && s6_utf8_upper.code == ErrorCode::kConflict);

    Result s6_mixed = hh_service.addResident(
        token, "1502", ResidentInput{"Nguyen Van X", "1984-03-15", "Nam", "Chu hộ", "001084098765"},
        today, t0);
    assert(!s6_mixed.success && s6_mixed.code == ErrorCode::kConflict);

    // US-04 Scenario 7: Birth date in the future fails
    Result s7 = hh_service.addResident(
        token, "1502", ResidentInput{"Nguyen Tuong Lai", "2027-01-01", "Nam", "Con", ""}, today,
        t0);
    assert(!s7.success);

    // Add valid spouse so household has 3 residents
    Result add_spouse = hh_service.addResident(
        token, "1502", ResidentInput{"Nguyen Van X", "1984-03-15", "Nam", "Chong", "001084098765"},
        today, t0);
    assert(add_spouse.success);

    // US-04 Scenario 8: Viewing household details displays all residents of the household
    auto details = hh_service.getHouseholdDetails("1502");
    assert(details.has_value());
    assert(details->residents.size() == 3);
    assert(details->residents[0].full_name == "Tran Thi Binh");
    assert(details->residents[1].full_name == "Nguyen Bao Nam");
    assert(details->residents[2].full_name == "Nguyen Van X");

    std::cout << "[PASS] US-04: All 8 Gherkin scenarios passed.\n";
}

void testApiContractController()
{
    FakeSessionAuthorizer auth;
    auth.addSession("tok_bqt", "bqt_admin", Role::BQT);
    auth.addSession("tok_cashier", "thuquy01", Role::ThuQuy);

    InMemoryHouseholdRepository repo;
    HouseholdService service(auth, repo);
    HouseholdController controller(service);
    TimePoint t0 = std::chrono::system_clock::now();
    YmdDate today{2026, 11, 26};

    // POST /api/households -> 201 Created for BQT, 403 for THU_QUY, 401 for unauthenticated
    auto r_unauth = controller.handleCreateHousehold(
        "invalid_tok",
        HouseholdInput{"0901", "09", "68.5", "Le Van Dung", "0911000111", "2025-05-01"}, t0);
    assert(r_unauth.status_code == 401);

    auto r_forbid = controller.handleCreateHousehold(
        "tok_cashier",
        HouseholdInput{"0901", "09", "68.5", "Le Van Dung", "0911000111", "2025-05-01"}, t0);
    assert(r_forbid.status_code == 403);

    auto r_created = controller.handleCreateHousehold(
        "tok_bqt", HouseholdInput{"0901", "09", "68.5", "Le Van Dung", "0911000111", "2025-05-01"},
        t0);
    assert(r_created.status_code == 201);
    assert(r_created.data.has_value());
    assert(r_created.data->apartment_code == "0901");

    // Duplicate POST /api/households -> 409 Conflict
    auto r_dup = controller.handleCreateHousehold(
        "tok_bqt", HouseholdInput{"0901", "09", "68.5", "Le Van Dung", "0911000111", "2025-05-01"},
        t0);
    assert(r_dup.status_code == 409);

    // GET /api/households & GET /api/households/{code} -> 200 OK for both BQT & THU_QUY; 404 if
    // missing
    auto r_list = controller.handleListHouseholds("tok_cashier", t0);
    assert(r_list.status_code == 200 && r_list.data->size() == 1);

    auto r_get = controller.handleGetHousehold("tok_cashier", "0901", t0);
    assert(r_get.status_code == 200 && r_get.data->head_name == "Le Van Dung");

    auto r_not_found = controller.handleGetHousehold("tok_bqt", "9999", t0);
    assert(r_not_found.status_code == 404);

    // PUT /api/households/{code} & GET /api/households/{code}/history
    auto r_update = controller.handleUpdateHousehold(
        "tok_bqt", "0901",
        HouseholdInput{"0901", "09", "72.0", "Le Van Dung", "0911000999", "2025-05-01"}, t0 + 1min);
    assert(r_update.status_code == 200);

    auto r_hist_forbid = controller.handleGetHouseholdHistory("tok_cashier", "0901", t0 + 1min);
    assert(r_hist_forbid.status_code == 403);

    auto r_hist = controller.handleGetHouseholdHistory("tok_bqt", "0901", t0 + 1min);
    assert(r_hist.status_code == 200 && r_hist.data->size() == 1);

    // POST /api/households/{code}/residents -> 201 Created, GET /residents -> 200, PUT /residents
    // -> 200
    auto r_add_res = controller.handleAddResident(
        "tok_bqt", "0901",
        ResidentInput{"Le Van Dung", "1981-01-15", "Nam", "Chu ho", "001081000901"}, today, t0);
    assert(r_add_res.status_code == 201);

    auto r_list_res = controller.handleListResidents("tok_bqt", "0901", t0);
    assert(r_list_res.status_code == 200 && r_list_res.data->size() == 1);

    std::uint64_t res_id = r_list_res.data->at(0).resident_id;
    auto r_upd_res = controller.handleUpdateResident(
        "tok_bqt", res_id,
        ResidentInput{"Le Van Dung Moi", "1981-01-15", "Nam", "Chu ho", "001081000902"}, today, t0);
    assert(r_upd_res.status_code == 200);
    // Syncs household head_name when residing head's full_name is updated
    assert(controller.handleGetHousehold("tok_bqt", "0901", t0).data->head_name ==
           "Le Van Dung Moi");

    std::cout << "[PASS] API Contract: All US-03 & US-04 endpoints & HTTP statuses passed.\n";
}

void testBusinessLogicRegressions()
{
    FakeSessionAuthorizer auth;
    auth.addSession("tok_bqt", "bqt_admin", Role::BQT);
    InMemoryHouseholdRepository repo;
    HouseholdService service(auth, repo);
    const TimePoint t0 = std::chrono::system_clock::now();
    const YmdDate today{2026, 11, 26};

    // "Chú họ" must not be misclassified as "Chủ hộ"
    assert(HouseholdService::isHeadRelation("Chủ hộ"));
    assert(HouseholdService::isHeadRelation("CHỦ HỘ"));
    assert(HouseholdService::isHeadRelation("Chu ho"));
    assert(HouseholdService::isHeadRelation("Chu hộ"));
    assert(!HouseholdService::isHeadRelation("Chú họ"));
    assert(!HouseholdService::isHeadRelation("CHÚ HỌ"));

    // Integer overflow on floor and out-of-range area_m2 return InvalidInput instead of throwing
    assert(service
               .createHousehold("tok_bqt",
                                HouseholdInput{"1401", "99999999999999", "60", "Tran A",
                                               "0912345678", "2025-01-01"},
                                t0)
               .code == ErrorCode::kInvalidInput);
    assert(service
               .createHousehold(
                   "tok_bqt",
                   HouseholdInput{"1401", "14", "0.004", "Tran A", "0912345678", "2025-01-01"}, t0)
               .code == ErrorCode::kInvalidInput);
    assert(service
               .createHousehold(
                   "tok_bqt",
                   HouseholdInput{"1401", "14", "1000000", "Tran A", "0912345678", "2025-01-01"},
                   t0)
               .code == ErrorCode::kInvalidInput);

    // Create household + add head resident ("Chủ hộ") syncs head_name + allow "Chú họ"
    assert(service
               .createHousehold(
                   "tok_bqt",
                   HouseholdInput{"1401", "14", "75.5", "Tran Van Cu", "0912345678", "2025-01-01"},
                   t0)
               .success);
    assert(service
               .addResident(
                   "tok_bqt", "1401",
                   ResidentInput{"Tran Van Moi", "1980-01-01", "Nam", "Chủ hộ", "001080001401"},
                   today, t0)
               .success);
    assert(repo.findHouseholdByCode("1401")->head_name == "Tran Van Moi");

    // Adding a resident with relation "Chú họ" succeeds alongside existing "Chủ hộ"
    assert(service
               .addResident(
                   "tok_bqt", "1401",
                   ResidentInput{"Tran Van Chu", "1975-05-05", "Nam", "Chú họ", "001075001402"},
                   today, t0)
               .success);

    // Demoting the sole "Chủ hộ" while other residing members remain is blocked with kConflict
    const auto residents = repo.findResidentsByApartment("1401");
    std::uint64_t head_id = 0;
    for (const auto& r : residents) {
        if (HouseholdService::isHeadRelation(r.relation_to_head)) {
            head_id = r.resident_id;
        }
    }
    assert(head_id != 0);
    assert(service
               .updateResident(
                   "tok_bqt", head_id,
                   ResidentInput{"Tran Van Moi", "1980-01-01", "Nam", "Thành viên", "001080001401"},
                   today, t0)
               .code == ErrorCode::kConflict);

    // Updating household head_name syncs the residing head resident's full_name
    assert(service
               .updateHousehold("tok_bqt", "1401",
                                HouseholdInput{"1401", "14", "75.5", "Tran Van Cap Nhat",
                                               "0912345678", "2025-01-01"},
                                t0)
               .success);
    assert(repo.findResidentById(head_id)->full_name == "Tran Van Cap Nhat");

    std::cout << "[PASS] Household business logic regressions passed.\n";
}

} // namespace

int main()
{
    testRbacEnforcement();
    testUs03Scenarios();
    testUs04Scenarios();
    testApiContractController();
    testBusinessLogicRegressions();
    std::cout << "=== ALL US-03 & US-04 LAYERED & API UNIT TESTS PASSED ===\n";
    return 0;
}
