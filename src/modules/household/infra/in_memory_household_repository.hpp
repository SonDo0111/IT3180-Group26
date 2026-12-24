#pragma once

#include "modules/household/domain/household_repository.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace it3180 {

class InMemoryHouseholdRepository final : public IHouseholdRepository {
public:
    bool existsHousehold(std::string_view apartment_code) const override;
    void saveHousehold(const Household& household) override;
    bool updateHousehold(const Household& household) override;
    std::optional<Household> findHouseholdByCode(std::string_view apartment_code) const override;
    std::vector<Household> findAllHouseholds() const override;

    void appendChangeLog(const HouseholdChangeLog& log_entry) override;
    std::vector<HouseholdChangeLog>
    findChangeLogsByApartment(std::string_view apartment_code) const override;

    std::string saveFeeNotice(FeeNoticeSnapshot notice) override;
    std::vector<FeeNoticeSnapshot>
    findFeeNoticesByApartment(std::string_view apartment_code) const override;

    bool existsCccd(std::string_view cccd,
                    std::optional<std::uint64_t> exclude_resident_id = std::nullopt) const override;
    std::uint64_t addResident(std::string_view apartment_code, Resident resident) override;
    bool updateResident(const Resident& updated_resident) override;
    bool removeResident(std::uint64_t resident_id) override;
    std::optional<Resident> findResidentById(std::uint64_t resident_id) const override;
    std::vector<Resident> findResidentsByApartment(std::string_view apartment_code) const override;

    std::uint64_t addTemporaryResidency(TemporaryResidencyRecord record) override;
    std::vector<TemporaryResidencyRecord>
    findTemporaryResidenciesByResident(std::uint64_t resident_id) const override;
    std::vector<TemporaryResidencyRecord> findAllTemporaryResidencies() const override;

    std::uint64_t addResidentLifecycleEvent(ResidentLifecycleEventRecord event) override;
    std::vector<ResidentLifecycleEventRecord>
    findResidentLifecycleEventsByResident(std::uint64_t resident_id) const override;

private:
    std::unordered_map<std::string, Household> households_{};
    std::vector<std::string> insertion_order_{};
    std::vector<HouseholdChangeLog> change_logs_{};
    std::vector<FeeNoticeSnapshot> fee_notices_{};
    std::vector<TemporaryResidencyRecord> temp_residency_records_{};
    std::unordered_map<std::string, std::uint64_t> cccd_index_{};
    std::uint64_t next_resident_id_{1};
    std::uint64_t next_notice_id_{1};
    std::uint64_t next_temp_record_id_{1};
    std::vector<ResidentLifecycleEventRecord> lifecycle_events_{};
    std::uint64_t next_event_id_{1};
};

} // namespace it3180
