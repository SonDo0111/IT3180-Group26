#include "modules/household/api/household_controller.hpp"

namespace it3180 {

HouseholdController::HouseholdController(HouseholdService& service) : service_(service) {}

ApiResponse<std::vector<Household>>
HouseholdController::handleListHouseholds(std::string_view session_token, TimePoint now) const
{
    std::vector<Household> households;
    Result res = service_.listHouseholdsAuthorized(session_token, households, now);
    if (!res.success) {
        return ApiResponse<std::vector<Household>>{errorCodeToHttpStatus(res.code), false,
                                                   res.message, std::nullopt};
    }
    return ApiResponse<std::vector<Household>>{200, true, res.message, std::move(households)};
}

ApiResponse<Household> HouseholdController::handleCreateHousehold(std::string_view session_token,
                                                                  const HouseholdInput& input,
                                                                  TimePoint now)
{
    Result res = service_.createHousehold(session_token, input, now);
    if (!res.success) {
        return ApiResponse<Household>{errorCodeToHttpStatus(res.code), false, res.message,
                                      std::nullopt};
    }
    return ApiResponse<Household>{201, true, res.message,
                                  service_.getHouseholdDetails(input.apartment_code)};
}

ApiResponse<Household> HouseholdController::handleGetHousehold(std::string_view session_token,
                                                               std::string_view apartment_code,
                                                               TimePoint now) const
{
    std::optional<Household> hh;
    Result res = service_.getHouseholdDetailsAuthorized(session_token, apartment_code, hh, now);
    if (!res.success) {
        return ApiResponse<Household>{errorCodeToHttpStatus(res.code), false, res.message,
                                      std::nullopt};
    }
    return ApiResponse<Household>{200, true, res.message, std::move(hh)};
}

ApiResponse<Household> HouseholdController::handleUpdateHousehold(std::string_view session_token,
                                                                  std::string_view apartment_code,
                                                                  const HouseholdInput& input,
                                                                  TimePoint now)
{
    Result res = service_.updateHousehold(session_token, apartment_code, input, now);
    if (!res.success) {
        return ApiResponse<Household>{errorCodeToHttpStatus(res.code), false, res.message,
                                      std::nullopt};
    }
    return ApiResponse<Household>{200, true, res.message,
                                  service_.getHouseholdDetails(apartment_code)};
}

ApiResponse<std::vector<HouseholdChangeLog>>
HouseholdController::handleGetHouseholdHistory(std::string_view session_token,
                                               std::string_view apartment_code, TimePoint now) const
{
    std::vector<HouseholdChangeLog> history;
    Result res = service_.getChangeHistoryAuthorized(session_token, apartment_code, history, now);
    if (!res.success) {
        return ApiResponse<std::vector<HouseholdChangeLog>>{errorCodeToHttpStatus(res.code), false,
                                                            res.message, std::nullopt};
    }
    return ApiResponse<std::vector<HouseholdChangeLog>>{200, true, res.message, std::move(history)};
}

ApiResponse<std::vector<Resident>>
HouseholdController::handleListResidents(std::string_view session_token,
                                         std::string_view apartment_code, TimePoint now) const
{
    std::vector<Resident> residents;
    Result res = service_.listResidentsAuthorized(session_token, apartment_code, residents, now);
    if (!res.success) {
        return ApiResponse<std::vector<Resident>>{errorCodeToHttpStatus(res.code), false,
                                                  res.message, std::nullopt};
    }
    return ApiResponse<std::vector<Resident>>{200, true, res.message, std::move(residents)};
}

ApiResponse<EmptyPayload>
HouseholdController::handleAddResident(std::string_view session_token,
                                       std::string_view apartment_code, const ResidentInput& input,
                                       const YmdDate& current_date, TimePoint now)
{
    Result res = service_.addResident(session_token, apartment_code, input, current_date, now);
    if (!res.success) {
        return ApiResponse<EmptyPayload>{errorCodeToHttpStatus(res.code), false, res.message,
                                         std::nullopt};
    }
    return ApiResponse<EmptyPayload>{201, true, res.message, EmptyPayload{}};
}

ApiResponse<EmptyPayload>
HouseholdController::handleUpdateResident(std::string_view session_token, std::uint64_t resident_id,
                                          const ResidentInput& input, const YmdDate& current_date,
                                          TimePoint now)
{
    Result res = service_.updateResident(session_token, resident_id, input, current_date, now);
    if (!res.success) {
        return ApiResponse<EmptyPayload>{errorCodeToHttpStatus(res.code), false, res.message,
                                         std::nullopt};
    }
    return ApiResponse<EmptyPayload>{200, true, res.message, EmptyPayload{}};
}

ApiResponse<EmptyPayload>
HouseholdController::handleRecordNewbornBirth(std::string_view session_token,
                                              std::string_view apartment_code,
                                              const NewbornInput& input,
                                              const YmdDate& current_date, TimePoint now)
{
    Result res =
        service_.recordNewbornBirth(session_token, apartment_code, input, current_date, now);
    if (!res.success) {
        return ApiResponse<EmptyPayload>{errorCodeToHttpStatus(res.code), false, res.message,
                                         std::nullopt};
    }
    return ApiResponse<EmptyPayload>{201, true, res.message, EmptyPayload{}};
}

ApiResponse<EmptyPayload> HouseholdController::handleRecordResidentMoveOut(
    std::string_view session_token, std::uint64_t resident_id, std::string_view move_out_date,
    std::string_view destination_address, std::optional<std::uint64_t> new_head_resident_id,
    TimePoint now)
{
    Result res = service_.recordResidentMoveOut(session_token, resident_id, move_out_date,
                                                destination_address, new_head_resident_id, now);
    if (!res.success) {
        return ApiResponse<EmptyPayload>{errorCodeToHttpStatus(res.code), false, res.message,
                                         std::nullopt};
    }
    return ApiResponse<EmptyPayload>{201, true, res.message, EmptyPayload{}};
}

ApiResponse<EmptyPayload> HouseholdController::handleRecordResidentDeath(
    std::string_view session_token, std::uint64_t resident_id, std::string_view death_date,
    const YmdDate& current_date, std::optional<std::uint64_t> new_head_resident_id, TimePoint now)
{
    Result res = service_.recordResidentDeath(session_token, resident_id, death_date, current_date,
                                              new_head_resident_id, now);
    if (!res.success) {
        return ApiResponse<EmptyPayload>{errorCodeToHttpStatus(res.code), false, res.message,
                                         std::nullopt};
    }
    return ApiResponse<EmptyPayload>{201, true, res.message, EmptyPayload{}};
}

ApiResponse<std::vector<ResidentLifecycleEventRecord>>
HouseholdController::handleGetResidentLifecycleEvents(std::string_view session_token,
                                                      std::uint64_t resident_id,
                                                      TimePoint now) const
{
    std::vector<ResidentLifecycleEventRecord> events;
    Result res =
        service_.getResidentLifecycleEventsAuthorized(session_token, resident_id, events, now);
    if (!res.success) {
        return ApiResponse<std::vector<ResidentLifecycleEventRecord>>{
            errorCodeToHttpStatus(res.code), false, res.message, std::nullopt};
    }
    return ApiResponse<std::vector<ResidentLifecycleEventRecord>>{200, true, res.message,
                                                                  std::move(events)};
}

ApiResponse<EmptyPayload> HouseholdController::handleRecordTemporaryResidency(
    std::string_view session_token, std::uint64_t resident_id, const TemporaryResidencyInput& input,
    const YmdDate& current_date, TimePoint now)
{
    Result res =
        service_.recordTemporaryResidency(session_token, resident_id, input, current_date, now);
    if (!res.success) {
        return ApiResponse<EmptyPayload>{errorCodeToHttpStatus(res.code), false, res.message,
                                         std::nullopt};
    }
    return ApiResponse<EmptyPayload>{201, true, res.message, EmptyPayload{}};
}

ApiResponse<std::vector<TemporaryResidencyRecord>>
HouseholdController::handleGetTemporaryResidencyHistory(std::string_view session_token,
                                                        std::uint64_t resident_id,
                                                        const YmdDate& current_date,
                                                        TimePoint now) const
{
    std::vector<TemporaryResidencyRecord> records;
    Result res = service_.getTemporaryResidencyHistoryAuthorized(session_token, resident_id,
                                                                 records, current_date, now);
    if (!res.success) {
        return ApiResponse<std::vector<TemporaryResidencyRecord>>{
            errorCodeToHttpStatus(res.code), false, res.message, std::nullopt};
    }
    return ApiResponse<std::vector<TemporaryResidencyRecord>>{200, true, res.message,
                                                              std::move(records)};
}

} // namespace it3180
