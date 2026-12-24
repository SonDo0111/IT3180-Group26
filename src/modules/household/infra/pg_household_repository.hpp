#pragma once

#include "modules/household/household_transitions.hpp"

#include <pqxx/pqxx>

namespace it3180 {

// Một request nghiệp vụ dùng một transaction. Route chỉ commit nếu service trả thành công.
class PgHouseholdRepository final : public IHouseholdTransitionRepository {
public:
    explicit PgHouseholdRepository(const std::string& database_url, bool writing);
    void commit();

    bool existsHousehold(std::string_view apartment_code) const override;
    void saveHousehold(const Household& household) override;
    bool updateHousehold(const Household& household) override;
    std::optional<Household> findHouseholdByCode(std::string_view apartment_code) const override;
    std::vector<Household> findAllHouseholds() const override;
    std::vector<Household> searchHouseholds(
        std::string_view keyword, std::optional<HouseholdStatus> status) const override;
    void appendChangeLog(const HouseholdChangeLog& log) override;
    std::vector<HouseholdChangeLog> findChangeLogsByApartment(std::string_view apartment) const override;
    std::string saveFeeNotice(FeeNoticeSnapshot notice) override;
    std::vector<FeeNoticeSnapshot> findFeeNoticesByApartment(std::string_view apartment) const override;
    bool existsCccd(std::string_view cccd, std::optional<std::uint64_t> except) const override;
    std::uint64_t addResident(std::string_view apartment, Resident resident) override;
    bool updateResident(const Resident& resident) override;
    bool removeResident(std::uint64_t resident_id) override;
    std::optional<Resident> findResidentById(std::uint64_t resident_id) const override;
    std::vector<Resident> findResidentsByApartment(std::string_view apartment) const override;
    std::uint64_t addTemporaryResidency(TemporaryResidencyRecord record) override;
    std::vector<TemporaryResidencyRecord> findTemporaryResidenciesByResident(std::uint64_t id) const override;
    std::vector<TemporaryResidencyRecord> findAllTemporaryResidencies() const override;
    std::uint64_t addResidentLifecycleEvent(ResidentLifecycleEventRecord event) override;
    std::vector<ResidentLifecycleEventRecord> findResidentLifecycleEventsByResident(std::uint64_t id) const override;
    std::int64_t outstandingDebt(std::string_view apartment) const override;
    void endOccupancy(std::string_view apartment, std::string_view date) override;
    void transferResident(std::uint64_t id, std::string_view apartment, std::string_view relation) override;
    void recordTransfer(std::uint64_t id, std::string_view source, std::string_view target,
                        std::string_view date, std::string_view actor) override;

private:
    pqxx::connection connection_;
    mutable pqxx::work transaction_;
    bool writing_;
};

} // namespace it3180
