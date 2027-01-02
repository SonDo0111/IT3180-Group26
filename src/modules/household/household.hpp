#pragma once

#include "core/auth_interface.hpp"
#include "core/types.hpp"
#include "modules/household/domain/household_entities.hpp"
#include "modules/household/domain/household_repository.hpp"

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace it3180 {

class HouseholdService {
public:
    explicit HouseholdService(ISessionAuthorizer& auth_service);
    HouseholdService(ISessionAuthorizer& auth_service, IHouseholdRepository& repository);

    // US-03: Create and update household profile
    Result createHousehold(std::string_view session_token, const HouseholdInput& input,
                           TimePoint now = std::chrono::system_clock::now());

    Result updateHousehold(std::string_view session_token, std::string_view apartment_code,
                           const HouseholdInput& updated_input,
                           TimePoint now = std::chrono::system_clock::now());

    // US-03 Scenario 7 helper: Issue a fee notice that snapshots current household area
    Result issueFeeNotice(std::string_view session_token, std::string_view apartment_code,
                          std::string_view billing_period, double rate_per_m2,
                          TimePoint now = std::chrono::system_clock::now());

    // US-04: Add, update, and remove residents within a household
    Result addResident(std::string_view session_token, std::string_view apartment_code,
                       const ResidentInput& input, const YmdDate& current_date = getCurrentDate(),
                       TimePoint now = std::chrono::system_clock::now());

    Result updateResident(std::string_view session_token, std::uint64_t resident_id,
                          const ResidentInput& updated_input,
                          const YmdDate& current_date = getCurrentDate(),
                          TimePoint now = std::chrono::system_clock::now());

    Result removeResident(std::string_view session_token, std::uint64_t resident_id,
                          TimePoint now = std::chrono::system_clock::now());

    // US-05: Record temporary stay / temporary absence
    Result recordTemporaryResidency(std::string_view session_token, std::uint64_t resident_id,
                                    const TemporaryResidencyInput& input,
                                    const YmdDate& current_date = getCurrentDate(),
                                    TimePoint now = std::chrono::system_clock::now());

    // US-17: Record newborn birth, resident move-out, and resident death
    Result recordNewbornBirth(std::string_view session_token, std::string_view apartment_code,
                              const NewbornInput& input,
                              const YmdDate& current_date = getCurrentDate(),
                              TimePoint now = std::chrono::system_clock::now());

    Result recordResidentMoveOut(std::string_view session_token, std::uint64_t resident_id,
                                 std::string_view move_out_date,
                                 std::string_view destination_address,
                                 std::optional<std::uint64_t> new_head_resident_id = std::nullopt,
                                 TimePoint now = std::chrono::system_clock::now());

    Result recordResidentDeath(std::string_view session_token, std::uint64_t resident_id,
                               std::string_view death_date,
                               const YmdDate& current_date = getCurrentDate(),
                               std::optional<std::uint64_t> new_head_resident_id = std::nullopt,
                               TimePoint now = std::chrono::system_clock::now());

    // Authorized queries aligned with docs/api-contract.md
    Result getHouseholdDetailsAuthorized(std::string_view session_token,
                                         std::string_view apartment_code,
                                         std::optional<Household>& out_household,
                                         TimePoint now = std::chrono::system_clock::now()) const;

    Result listHouseholdsAuthorized(std::string_view session_token,
                                    std::vector<Household>& out_households,
                                    TimePoint now = std::chrono::system_clock::now()) const;

    Result getChangeHistoryAuthorized(std::string_view session_token,
                                      std::string_view apartment_code,
                                      std::vector<HouseholdChangeLog>& out_history,
                                      TimePoint now = std::chrono::system_clock::now()) const;

    Result listResidentsAuthorized(std::string_view session_token, std::string_view apartment_code,
                                   std::vector<Resident>& out_residents,
                                   TimePoint now = std::chrono::system_clock::now()) const;

    Result
    getTemporaryResidencyHistoryAuthorized(std::string_view session_token,
                                           std::uint64_t resident_id,
                                           std::vector<TemporaryResidencyRecord>& out_records,
                                           const YmdDate& current_date = getCurrentDate(),
                                           TimePoint now = std::chrono::system_clock::now()) const;

    Result
    getResidentLifecycleEventsAuthorized(std::string_view session_token, std::uint64_t resident_id,
                                         std::vector<ResidentLifecycleEventRecord>& out_events,
                                         TimePoint now = std::chrono::system_clock::now()) const;

    // Direct repository queries (for internal module callers and unit tests)
    std::optional<Household> getHouseholdDetails(std::string_view apartment_code) const;
    std::vector<Household> listHouseholds() const;
    std::vector<HouseholdChangeLog> getChangeHistory(std::string_view apartment_code) const;
    std::vector<FeeNoticeSnapshot> getFeeNotices(std::string_view apartment_code) const;
    std::vector<TemporaryResidencyRecord>
    getTemporaryResidencyHistory(std::uint64_t resident_id,
                                 const YmdDate& current_date = getCurrentDate()) const;
    std::vector<TemporaryResidencyRecord>
    listTemporaryResidencies(const YmdDate& current_date = getCurrentDate()) const;

    std::vector<Resident> getResidingResidents(std::string_view apartment_code) const;
    std::vector<ResidentLifecycleEventRecord>
    getResidentLifecycleEvents(std::uint64_t resident_id) const;
    static bool isHeadRelation(std::string_view relation);

private:
    static Result validateHouseholdInput(const HouseholdInput& input, int& out_floor,
                                         double& out_area);
    Result handleResidentLifecycleExit(
        std::string_view session_token, std::uint64_t resident_id, ResidentStatus target_status,
        ResidentLifecycleEventType event_type, std::string_view event_date_str,
        std::string_view destination_address, std::optional<YmdDate> max_allowed_date,
        std::optional<std::uint64_t> new_head_resident_id, TimePoint now);

    ISessionAuthorizer& auth_service_;
    std::unique_ptr<IHouseholdRepository> owned_repository_{};
    IHouseholdRepository& repository_;
};

} // namespace it3180
