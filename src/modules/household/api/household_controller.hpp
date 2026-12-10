#pragma once

#include "modules/household/household.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace it3180 {

template <typename T> struct ApiResponse {
    int status_code{200};
    bool success{false};
    std::string message{};
    std::optional<T> data{std::nullopt};
};

struct EmptyPayload {};

// Presentation / API Controller aligned with docs/api-contract.md (Section 3 & 7)
class HouseholdController {
public:
    explicit HouseholdController(HouseholdService& service);

    // GET /api/households (BQT, THU_QUY)
    ApiResponse<std::vector<Household>>
    handleListHouseholds(std::string_view session_token,
                         TimePoint now = std::chrono::system_clock::now()) const;

    // POST /api/households (BQT) -> 201 Created
    ApiResponse<Household>
    handleCreateHousehold(std::string_view session_token, const HouseholdInput& input,
                          TimePoint now = std::chrono::system_clock::now());

    // GET /api/households/{code} (BQT, THU_QUY)
    ApiResponse<Household>
    handleGetHousehold(std::string_view session_token, std::string_view apartment_code,
                       TimePoint now = std::chrono::system_clock::now()) const;

    // PUT /api/households/{code} (BQT)
    ApiResponse<Household>
    handleUpdateHousehold(std::string_view session_token, std::string_view apartment_code,
                          const HouseholdInput& input,
                          TimePoint now = std::chrono::system_clock::now());

    // GET /api/households/{code}/history (BQT)
    ApiResponse<std::vector<HouseholdChangeLog>>
    handleGetHouseholdHistory(std::string_view session_token, std::string_view apartment_code,
                              TimePoint now = std::chrono::system_clock::now()) const;

    // GET /api/households/{code}/residents (BQT)
    ApiResponse<std::vector<Resident>>
    handleListResidents(std::string_view session_token, std::string_view apartment_code,
                        TimePoint now = std::chrono::system_clock::now()) const;

    // POST /api/households/{code}/residents (BQT) -> 201 Created
    ApiResponse<EmptyPayload>
    handleAddResident(std::string_view session_token, std::string_view apartment_code,
                      const ResidentInput& input,
                      const YmdDate& current_date = getCurrentDate(),
                      TimePoint now = std::chrono::system_clock::now());

    // PUT /api/residents/{id} (BQT)
    ApiResponse<EmptyPayload>
    handleUpdateResident(std::string_view session_token, std::uint64_t resident_id,
                         const ResidentInput& input,
                         const YmdDate& current_date = getCurrentDate(),
                         TimePoint now = std::chrono::system_clock::now());

    // POST /api/residents/{id}/events (BQT) -> 201 Created (US-05)
    ApiResponse<EmptyPayload>
    handleRecordTemporaryResidency(std::string_view session_token, std::uint64_t resident_id,
                                   const TemporaryResidencyInput& input,
                                   const YmdDate& current_date = getCurrentDate(),
                                   TimePoint now = std::chrono::system_clock::now());

    // GET /api/residents/{id}/events (BQT) -> 200 OK (US-05)
    ApiResponse<std::vector<TemporaryResidencyRecord>>
    handleGetTemporaryResidencyHistory(std::string_view session_token, std::uint64_t resident_id,
                                       const YmdDate& current_date = getCurrentDate(),
                                       TimePoint now = std::chrono::system_clock::now()) const;

    // POST /api/households/{code}/births (BQT) -> 201 Created (US-17)
    ApiResponse<EmptyPayload>
    handleRecordNewbornBirth(std::string_view session_token, std::string_view apartment_code,
                             const NewbornInput& input,
                             const YmdDate& current_date = getCurrentDate(),
                             TimePoint now = std::chrono::system_clock::now());

    // POST /api/residents/{id}/events [MOVE_OUT] (BQT) -> 201 Created (US-17)
    ApiResponse<EmptyPayload> handleRecordResidentMoveOut(
        std::string_view session_token, std::uint64_t resident_id, std::string_view move_out_date,
        std::string_view destination_address,
        std::optional<std::uint64_t> new_head_resident_id = std::nullopt,
        TimePoint now = std::chrono::system_clock::now());

    // POST /api/residents/{id}/events [DEATH] (BQT) -> 201 Created (US-17)
    ApiResponse<EmptyPayload> handleRecordResidentDeath(
        std::string_view session_token, std::uint64_t resident_id, std::string_view death_date,
        const YmdDate& current_date = getCurrentDate(),
        std::optional<std::uint64_t> new_head_resident_id = std::nullopt,
        TimePoint now = std::chrono::system_clock::now());

    // GET /api/residents/{id}/events (BQT) -> 200 OK (US-17)
    ApiResponse<std::vector<ResidentLifecycleEventRecord>>
    handleGetResidentLifecycleEvents(std::string_view session_token, std::uint64_t resident_id,
                                     TimePoint now = std::chrono::system_clock::now()) const;

private:
    HouseholdService& service_;
};

} // namespace it3180
