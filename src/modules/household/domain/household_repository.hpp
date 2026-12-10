#pragma once

#include "modules/household/domain/household_entities.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace it3180 {

class IHouseholdRepository {
public:
    virtual ~IHouseholdRepository() = default;

    // Household operations (US-03)
    virtual bool existsHousehold(std::string_view apartment_code) const = 0;
    virtual void saveHousehold(const Household& household) = 0;
    virtual bool updateHousehold(const Household& household) = 0;
    virtual std::optional<Household> findHouseholdByCode(std::string_view apartment_code) const = 0;
    virtual std::vector<Household> findAllHouseholds() const = 0;
    virtual std::vector<Household> searchHouseholds(
        std::string_view keyword, std::optional<HouseholdStatus> status) const;

    // Change history & immutable fee notice snapshots (US-03 AC #6, #7)
    virtual void appendChangeLog(const HouseholdChangeLog& log_entry) = 0;
    virtual std::vector<HouseholdChangeLog>
    findChangeLogsByApartment(std::string_view apartment_code) const = 0;

    virtual std::string saveFeeNotice(FeeNoticeSnapshot notice) = 0;
    virtual std::vector<FeeNoticeSnapshot>
    findFeeNoticesByApartment(std::string_view apartment_code) const = 0;

    // Resident operations (US-04)
    virtual bool existsCccd(std::string_view cccd,
                            std::optional<std::uint64_t> exclude_resident_id = std::nullopt) const =
        0;
    virtual std::uint64_t addResident(std::string_view apartment_code, Resident resident) = 0;
    virtual bool updateResident(const Resident& updated_resident) = 0;
    virtual bool removeResident(std::uint64_t resident_id) = 0;
    virtual std::optional<Resident> findResidentById(std::uint64_t resident_id) const = 0;
    virtual std::vector<Resident>
    findResidentsByApartment(std::string_view apartment_code) const = 0;

    // Temporary stay / temporary absence operations (US-05)
    virtual std::uint64_t addTemporaryResidency(TemporaryResidencyRecord record) = 0;
    virtual std::vector<TemporaryResidencyRecord>
    findTemporaryResidenciesByResident(std::uint64_t resident_id) const = 0;
    virtual std::vector<TemporaryResidencyRecord> findAllTemporaryResidencies() const = 0;

    // Resident lifecycle events (US-17: Birth, Move-out, Death)
    virtual std::uint64_t addResidentLifecycleEvent(ResidentLifecycleEventRecord event) = 0;
    virtual std::vector<ResidentLifecycleEventRecord>
    findResidentLifecycleEventsByResident(std::uint64_t resident_id) const = 0;
};

} // namespace it3180
