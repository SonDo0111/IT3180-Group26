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
void testCurrentDate()
{
    using namespace std::chrono;

    // 10/12/2026, 16:59 UTC = 23:59 in Vietnam.
    const auto before_midnight = sys_days{year{2026} / 12 / 10} + hours{16} + minutes{59};

    // 10/12/2026, 17:00 UTC = 11/12/2026, 00:00 in Vietnam.
    const auto after_midnight = before_midnight + minutes{1};

    assert((getCurrentDate(before_midnight) == YmdDate{2026, 12, 10}));
    assert((getCurrentDate(after_midnight) == YmdDate{2026, 12, 11}));

    std::cout << "[PASS] Current date follows Vietnam timezone.\n";
}

void testUs17Scenarios()
{
    FakeSessionAuthorizer auth;
    auth.addSession("tok_bqt", "bqt_admin", Role::BQT);
    auth.addSession("tok_cashier", "thuquy01", Role::ThuQuy);

    InMemoryHouseholdRepository repo;
    HouseholdService service(auth, repo);
    HouseholdController controller(service);

    TimePoint t0 = std::chrono::system_clock::now();
    YmdDate today{2026, 12, 5};

    service.createHousehold(
        "tok_bqt",
        HouseholdInput{"1601", "16", "82.0", "Hoang Van Nam", "0933444555", "2025-01-01"}, t0);
    service.addResident(
        "tok_bqt", "1601",
        ResidentInput{"Hoang Van Nam", "1980-03-10", "Nam", "Chu ho", "001080099991"}, today, t0);
    service.addResident("tok_bqt", "1601",
                        ResidentInput{"Vu Thi Mai", "1983-07-22", "Nu", "Vo", "001183099992"},
                        today, t0);
    service.addResident("tok_bqt", "1601",
                        ResidentInput{"Hoang Minh Duc", "2005-11-05", "Nam", "Con", "001205099993"},
                        today, t0);

    auto details_initial = service.getHouseholdDetails("1601");
    std::uint64_t head_id = details_initial->residents[0].resident_id;
    std::uint64_t wife_id = details_initial->residents[1].resident_id;
    std::uint64_t son_id = details_initial->residents[2].resident_id;

    // RBAC checks (401 unauthenticated, 403 ThuQuy)
    auto r_unauth = controller.handleRecordNewbornBirth(
        "bad_tok", "1601", NewbornInput{"Hoang Gia Han", "2026-10-10", "Nu", "Con"}, today, t0);
    assert(r_unauth.status_code == 401);

    auto r_forbid = controller.handleRecordNewbornBirth(
        "tok_cashier", "1601", NewbornInput{"Hoang Gia Han", "2026-10-10", "Nu", "Con"}, today, t0);
    assert(r_forbid.status_code == 403);

    // US-17 Scenario 3: Newborn birth registration adds resident with empty CCCD -> 201 Created
    auto s3_birth = controller.handleRecordNewbornBirth(
        "tok_bqt", "1601", NewbornInput{"Hoang Gia Han", "2026-10-10", "Nu", "Con"}, today, t0);
    assert(s3_birth.success && s3_birth.status_code == 201);
    auto residing_after_birth = service.getResidingResidents("1601");
    assert(residing_after_birth.size() == 4);
    assert(residing_after_birth.back().cccd.empty());

    // Adult (>= 14) cannot be registered via /births to bypass CCCD -> 400 Bad Request
    auto s3_adult_birth = controller.handleRecordNewbornBirth(
        "tok_bqt", "1601", NewbornInput{"Nguoi Lon", "1990-01-01", "Nam", "Em"}, today, t0);
    assert(!s3_adult_birth.success && s3_adult_birth.status_code == 400);
    // Uppercase UTF-8 "CHỦ HỘ" on newborn is also rejected -> 400 Bad Request
    auto s3_head_birth = controller.handleRecordNewbornBirth(
        "tok_bqt", "1601", NewbornInput{"Be Chu Ho", "2026-11-01", "Nam", "CHỦ HỘ"}, today, t0);
    assert(!s3_head_birth.success && s3_head_birth.status_code == 400);

    // US-17 Scenario 4: Move-out or death date earlier than birth date or household move_in_date
    // -> 400 Bad Request
    auto s4_before_move_in = controller.handleRecordResidentMoveOut("tok_bqt", son_id, "2024-12-31",
                                                                    "Da Nang", std::nullopt, t0);
    assert(!s4_before_move_in.success && s4_before_move_in.status_code == 400);

    std::uint64_t newborn_id = residing_after_birth.back().resident_id;
    auto s4_before_birth = controller.handleRecordResidentDeath("tok_bqt", newborn_id, "2026-05-01",
                                                                today, std::nullopt, t0);
    assert(!s4_before_birth.success && s4_before_birth.status_code == 400);
    // Regression: Authentication must be checked before input validation.
    auto move_out_unauthorized = controller.handleRecordResidentMoveOut(
        "bad_tok", son_id, "2026-11-01", "", std::nullopt, t0);

    assert(!move_out_unauthorized.success);
    assert(move_out_unauthorized.status_code == 401);

    // ThuQuy cannot record resident move-out.
    auto move_out_forbidden = controller.handleRecordResidentMoveOut(
        "tok_cashier", son_id, "2026-11-01", "", std::nullopt, t0);

    assert(!move_out_forbidden.success);
    assert(move_out_forbidden.status_code == 403);

    // Authorized BQT must provide a destination address.
    auto move_out_invalid = controller.handleRecordResidentMoveOut("tok_bqt", son_id, "2026-11-01",
                                                                   "", std::nullopt, t0);

    assert(!move_out_invalid.success);
    assert(move_out_invalid.status_code == 400);

    // Failed requests must not modify resident status.
    auto unchanged_resident = repo.findResidentById(son_id);

    assert(unchanged_resident.has_value());
    assert(unchanged_resident->status == ResidentStatus::kResiding);

    std::cout << "[PASS] Move-out authorization order verified.\n";

    // US-17 Scenario 1: Resident move-out changes status to kMovedOut and removes from residing
    // list -> 201 Created
    auto s1_move_out = controller.handleRecordResidentMoveOut(
        "tok_bqt", son_id, "2026-11-01", "Quan Cau Giay, Ha Noi", std::nullopt, t0);
    assert(s1_move_out.success && s1_move_out.status_code == 201);
    assert(service.getResidingResidents("1601").size() == 3);

    // Moved-out resident cannot be edited -> 409 Conflict
    auto edit_moved_out = controller.handleUpdateResident(
        "tok_bqt", son_id,
        ResidentInput{"Hoang Minh Duc", "2005-11-05", "Nam", "Con", "001205099993"}, today, t0);
    assert(!edit_moved_out.success && edit_moved_out.status_code == 409);

    // US-17 Scenario 5: Head of household (even with UTF-8 uppercase "CHỦ HỘ") moves out or dies
    // while other residents remain -> requires designating new head (409 Conflict)
    assert(controller
               .handleUpdateResident(
                   "tok_bqt", head_id,
                   ResidentInput{"Hoang Van Nam", "1980-03-10", "Nam", "CHỦ HỘ", "001080099991"},
                   today, t0)
               .status_code == 200);
    auto s5_no_new_head = controller.handleRecordResidentDeath("tok_bqt", head_id, "2026-11-15",
                                                               today, std::nullopt, t0);
    assert(!s5_no_new_head.success && s5_no_new_head.status_code == 409);

    // US-17 Scenario 2: Future death date fails (400 Bad Request)
    auto s2_future_death =
        controller.handleRecordResidentDeath("tok_bqt", head_id, "2026-12-31", today, wife_id, t0);
    assert(!s2_future_death.success && s2_future_death.status_code == 400);
    // Regression: Cannot assign a new head while
    // the previous head is still residing.
    auto candidate_head = repo.findResidentById(wife_id);
    assert(candidate_head.has_value());

    candidate_head->relation_to_head = "Chu ho";

    const bool duplicate_head_updated = repo.updateResident(candidate_head.value());

    assert(!duplicate_head_updated);

    auto unchanged_head = repo.findResidentById(head_id);
    assert(unchanged_head.has_value());
    assert(unchanged_head->status == ResidentStatus::kResiding);

    std::cout << "[PASS] Duplicate residing head rejected.\n";

    // US-17 Scenario 2 & Scenario 5: Valid death date + new head designated -> 201 Created
    auto s2_valid_death =
        controller.handleRecordResidentDeath("tok_bqt", head_id, "2026-11-15", today, wife_id, t0);
    assert(s2_valid_death.success && s2_valid_death.status_code == 201);
    assert(service.getResidingResidents("1601").size() == 2);
    assert(service.getHouseholdDetails("1601")->head_name == "Vu Thi Mai");
    // Regression: Previous head is deceased.
    auto previous_head = repo.findResidentById(head_id);

    assert(previous_head.has_value());
    assert(previous_head->status == ResidentStatus::kDeceased);

    // Regression: New head is residing and has the correct role.
    auto new_head = repo.findResidentById(wife_id);

    assert(new_head.has_value());
    assert(new_head->status == ResidentStatus::kResiding);
    assert(new_head->relation_to_head == "Chu ho");

    std::cout << "[PASS] Household head transition completed.\n";
    // Regression: Only residing residents appear in the API list.
    auto resident_list = controller.handleListResidents("tok_bqt", "1601", t0);

    assert(resident_list.success);
    assert(resident_list.status_code == 200);
    assert(resident_list.data.has_value());
    assert(resident_list.data->size() == 2);

    for (const Resident& resident : *resident_list.data) {
        assert(resident.status == ResidentStatus::kResiding);
        assert(resident.resident_id != head_id);
        assert(resident.resident_id != son_id);
    }

    // Historical resident data must be preserved.
    assert(repo.findResidentById(head_id).has_value());
    assert(repo.findResidentById(son_id).has_value());

    assert(repo.findResidentById(head_id)->status == ResidentStatus::kDeceased);

    assert(repo.findResidentById(son_id)->status == ResidentStatus::kMovedOut);

    std::cout << "[PASS] Active resident list filtered correctly.\n";

    // US-17 Scenario 6: Query event history by resident shows event type, date occurred, and actor
    auto s6_events = controller.handleGetResidentLifecycleEvents("tok_bqt", head_id, t0);
    assert(s6_events.success && s6_events.status_code == 200);
    assert(s6_events.data.has_value() && s6_events.data->size() == 1);
    assert(s6_events.data->at(0).event_type == ResidentLifecycleEventType::kDeath);
    assert(s6_events.data->at(0).event_date == "2026-11-15");
    assert(s6_events.data->at(0).recorded_by == "bqt_admin");

    auto s6_birth_events = controller.handleGetResidentLifecycleEvents("tok_bqt", newborn_id, t0);
    assert(s6_birth_events.success && s6_birth_events.data->size() == 1);
    assert(s6_birth_events.data->at(0).event_type == ResidentLifecycleEventType::kBirth);

    std::cout << "[PASS] US-17: All 6 Gherkin scenarios & API contract checks passed.\n";
}

} // namespace

int main()
{
    testCurrentDate();
    testUs17Scenarios();

    std::cout << "=== ALL US-17 RESIDENT LIFECYCLE UNIT TESTS PASSED ===\n";

    return 0;
}
