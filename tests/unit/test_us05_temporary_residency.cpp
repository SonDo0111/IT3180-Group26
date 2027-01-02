#include "core/auth_interface.hpp"
#include "core/types.hpp"
#include "modules/household/api/household_controller.hpp"
#include "modules/household/household.hpp"
#include "modules/household/infra/in_memory_household_repository.hpp"

#include <cassert>
#include <chrono>
#include <iostream>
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

void testUs05Scenarios()
{
    FakeSessionAuthorizer auth;
    auth.addSession("tok_bqt", "bqt_admin", Role::BQT);
    auth.addSession("tok_cashier", "thuquy01", Role::ThuQuy);

    InMemoryHouseholdRepository repo;
    HouseholdService service(auth, repo);
    HouseholdController controller(service);

    TimePoint t0 = std::chrono::system_clock::now();
    YmdDate today{2026, 12, 5};

    Result hh_res = service.createHousehold(
        "tok_bqt",
        HouseholdInput{"0803", "08", "65.5", "Le Minh Cuong", "0987654321", "2024-06-15"}, t0);
    assert(hh_res.success);

    Result add_res = service.addResident(
        "tok_bqt", "0803",
        ResidentInput{"Le Minh Cuong", "1980-02-10", "Nam", "Chu ho", "001080012345"}, today, t0);
    assert(add_res.success);

    std::uint64_t resident_id = service.getHouseholdDetails("0803")->residents[0].resident_id;

    // RBAC & Not Found checks via API Controller
    auto r_unauth = controller.handleRecordTemporaryResidency(
        "bad_token", resident_id,
        TemporaryResidencyInput{TemporaryResidencyType::kTemporaryAbsence, "2026-12-01",
                                "2026-12-15", "Cong tac", "", "Quan 1, TP.HCM"},
        today, t0);
    assert(r_unauth.status_code == 401);

    auto r_forbid = controller.handleRecordTemporaryResidency(
        "tok_cashier", resident_id,
        TemporaryResidencyInput{TemporaryResidencyType::kTemporaryAbsence, "2026-12-01",
                                "2026-12-15", "Cong tac", "", "Quan 1, TP.HCM"},
        today, t0);
    assert(r_forbid.status_code == 403);

    auto r_not_found = controller.handleRecordTemporaryResidency(
        "tok_bqt", 99999,
        TemporaryResidencyInput{TemporaryResidencyType::kTemporaryAbsence, "2026-12-01",
                                "2026-12-15", "Cong tac", "", "Quan 1, TP.HCM"},
        today, t0);
    assert(r_not_found.status_code == 404);

    // US-05 Scenario 1: Record valid temporary absence -> 201 Created
    auto s1 = controller.handleRecordTemporaryResidency(
        "tok_bqt", resident_id,
        TemporaryResidencyInput{TemporaryResidencyType::kTemporaryAbsence, "2026-12-01",
                                "2026-12-20", "Cong tac dai han", "", "Quan 1, TP.HCM"},
        today, t0);
    assert(s1.success && s1.status_code == 201);

    // US-05 Scenario 2: End date earlier than start date -> 400 Bad Request
    auto s2 = controller.handleRecordTemporaryResidency(
        "tok_bqt", resident_id,
        TemporaryResidencyInput{TemporaryResidencyType::kTemporaryAbsence, "2026-12-25",
                                "2026-12-21", "Cong tac", "", "Da Nang"},
        today, t0);
    assert(!s2.success && s2.status_code == 400);

    // US-05 Scenario 4: TemporaryStay requires permanent_address; TemporaryAbsence requires
    // destination_address -> 400 Bad Request
    auto s4_stay_missing = controller.handleRecordTemporaryResidency(
        "tok_bqt", resident_id,
        TemporaryResidencyInput{TemporaryResidencyType::kTemporaryStay, "2026-11-01", "2026-11-15",
                                "Tham gia dinh", "", "Ha Noi"},
        today, t0);
    assert(!s4_stay_missing.success && s4_stay_missing.status_code == 400);

    auto s4_abs_missing = controller.handleRecordTemporaryResidency(
        "tok_bqt", resident_id,
        TemporaryResidencyInput{TemporaryResidencyType::kTemporaryAbsence, "2026-12-22",
                                "2026-12-28", "Du lich", "Nam Dinh", ""},
        today, t0);
    assert(!s4_abs_missing.success && s4_abs_missing.status_code == 400);

    // US-05 Scenario 5: Overlapping period of the same movement type -> 409 Conflict
    auto s5_overlap = controller.handleRecordTemporaryResidency(
        "tok_bqt", resident_id,
        TemporaryResidencyInput{TemporaryResidencyType::kTemporaryAbsence, "2026-12-10",
                                "2026-12-25", "Cong tac dot 2", "", "Hai Phong"},
        today, t0);
    assert(!s5_overlap.success && s5_overlap.status_code == 409);

    // Overlapping period of a DIFFERENT movement type (TemporaryStay) is allowed
    auto past_stay = controller.handleRecordTemporaryResidency(
        "tok_bqt", resident_id,
        TemporaryResidencyInput{TemporaryResidencyType::kTemporaryStay, "2026-10-01", "2026-10-20",
                                "Luu tru ngan han", "TP. Hai Duong", ""},
        today, t0);
    assert(past_stay.success && past_stay.status_code == 201);

    // US-05 Scenario 3 & Scenario 6: Query history by resident via API; expired record becomes
    // kEnded automatically
    auto s3_hist = controller.handleGetTemporaryResidencyHistory("tok_bqt", resident_id, today, t0);
    assert(s3_hist.success && s3_hist.status_code == 200);
    assert(s3_hist.data.has_value() && s3_hist.data->size() == 2);
    assert(s3_hist.data->at(0).status == TemporaryResidencyStatus::kActive);
    assert(s3_hist.data->at(0).recorded_by == "bqt_admin");
    assert(s3_hist.data->at(1).status == TemporaryResidencyStatus::kEnded);

    // US-05 Scenario 6: When opening the list after 2026-12-20, the first record also transitions
    // to kEnded
    auto all_future = service.listTemporaryResidencies(YmdDate{2026, 12, 25});
    assert(all_future.size() == 2);
    assert(all_future[0].status == TemporaryResidencyStatus::kEnded);
    assert(all_future[1].status == TemporaryResidencyStatus::kEnded);

    // Non-residing (moved-out) resident cannot record new temporary residency -> 409 Conflict
    auto add_second = service.addResident(
        "tok_bqt", "0803", ResidentInput{"Le Minh Tam", "1995-04-12", "Nam", "Em", "001095012345"},
        today, t0);
    assert(add_second.success);
    std::uint64_t moved_id = service.getHouseholdDetails("0803")->residents[1].resident_id;
    assert(controller
               .handleRecordResidentMoveOut("tok_bqt", moved_id, "2026-11-20", "Ha Noi",
                                            std::nullopt, t0)
               .status_code == 201);
    auto non_residing_temp = controller.handleRecordTemporaryResidency(
        "tok_bqt", moved_id,
        TemporaryResidencyInput{TemporaryResidencyType::kTemporaryAbsence, "2026-12-01",
                                "2026-12-10", "Du lich", "", "Hue"},
        today, t0);
    assert(!non_residing_temp.success && non_residing_temp.status_code == 409);

    std::cout << "[PASS] US-05: All 6 Gherkin scenarios & API contract checks passed.\n";
}

} // namespace

int main()
{
    testUs05Scenarios();
    std::cout << "=== ALL US-05 TEMPORARY RESIDENCY UNIT TESTS PASSED ===\n";
    return 0;
}
