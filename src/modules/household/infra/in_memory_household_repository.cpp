#include "modules/household/infra/in_memory_household_repository.hpp"

#include <utility>

namespace it3180 {

bool InMemoryHouseholdRepository::existsHousehold(std::string_view apartment_code) const
{
    return households_.find(std::string(apartment_code)) != households_.end();
}

void InMemoryHouseholdRepository::saveHousehold(const Household& household)
{
    households_[household.apartment_code] = household;
    insertion_order_.push_back(household.apartment_code);
}

bool InMemoryHouseholdRepository::updateHousehold(const Household& household)
{
    auto it = households_.find(household.apartment_code);
    if (it == households_.end()) {
        return false;
    }
    it->second.floor = household.floor;
    it->second.area_m2 = household.area_m2;
    it->second.head_name = household.head_name;
    it->second.phone_number = household.phone_number;
    it->second.move_in_date = household.move_in_date;
    return true;
}

std::optional<Household>
InMemoryHouseholdRepository::findHouseholdByCode(std::string_view apartment_code) const
{
    auto it = households_.find(std::string(apartment_code));
    if (it == households_.end()) {
        return std::nullopt;
    }
    return it->second;
}

std::vector<Household> InMemoryHouseholdRepository::findAllHouseholds() const
{
    std::vector<Household> result;
    result.reserve(insertion_order_.size());
    for (const std::string& apt : insertion_order_) {
        auto it = households_.find(apt);
        if (it != households_.end()) {
            result.push_back(it->second);
        }
    }
    return result;
}

void InMemoryHouseholdRepository::appendChangeLog(const HouseholdChangeLog& log_entry)
{
    change_logs_.push_back(log_entry);
}

std::vector<HouseholdChangeLog>
InMemoryHouseholdRepository::findChangeLogsByApartment(std::string_view apartment_code) const
{
    std::vector<HouseholdChangeLog> result;
    for (const HouseholdChangeLog& entry : change_logs_) {
        if (entry.apartment_code == apartment_code) {
            result.push_back(entry);
        }
    }
    return result;
}

std::string InMemoryHouseholdRepository::saveFeeNotice(FeeNoticeSnapshot notice)
{
    if (notice.notice_id.empty()) {
        notice.notice_id = "INV-" + std::to_string(next_notice_id_++);
    }
    std::string id = notice.notice_id;
    fee_notices_.push_back(std::move(notice));
    return id;
}

std::vector<FeeNoticeSnapshot>
InMemoryHouseholdRepository::findFeeNoticesByApartment(std::string_view apartment_code) const
{
    std::vector<FeeNoticeSnapshot> result;
    for (const FeeNoticeSnapshot& notice : fee_notices_) {
        if (notice.apartment_code == apartment_code) {
            result.push_back(notice);
        }
    }
    return result;
}

bool InMemoryHouseholdRepository::existsCccd(std::string_view cccd,
                                             std::optional<std::uint64_t> exclude_resident_id) const
{
    auto it = cccd_index_.find(std::string(cccd));
    if (it == cccd_index_.end()) {
        return false;
    }
    if (exclude_resident_id.has_value() && it->second == exclude_resident_id.value()) {
        return false;
    }
    return true;
}

std::uint64_t InMemoryHouseholdRepository::addResident(std::string_view apartment_code,
                                                       Resident resident)
{
    auto it = households_.find(std::string(apartment_code));
    if (it == households_.end()) {
        return 0;
    }
    resident.resident_id = next_resident_id_++;
    resident.apartment_code = std::string(apartment_code);
    std::uint64_t assigned_id = resident.resident_id;
    if (!resident.cccd.empty()) {
        cccd_index_[resident.cccd] = assigned_id;
    }
    it->second.residents.push_back(std::move(resident));
    return assigned_id;
}

bool InMemoryHouseholdRepository::updateResident(const Resident& updated_resident)
{
    const auto is_residing_head = [](const Resident& resident) {
        std::string relation = trimCopy(resident.relation_to_head);

        for (char& ch : relation) {
            ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        }

        return resident.status == ResidentStatus::kResiding &&
               (relation == "chu ho" || relation == "chủ hộ" || relation == "chuho");
    };

    for (auto& [apt_code, hh] : households_) {
        for (Resident& res : hh.residents) {
            if (res.resident_id == updated_resident.resident_id) {

                // Prevent two residing heads in the same household.
                if (is_residing_head(updated_resident)) {
                    for (const Resident& other : hh.residents) {
                        if (other.resident_id != res.resident_id && is_residing_head(other)) {
                            return false;
                        }
                    }
                }

                if (!res.cccd.empty()) {
                    cccd_index_.erase(res.cccd);
                }

                if (!updated_resident.cccd.empty()) {
                    cccd_index_[updated_resident.cccd] = updated_resident.resident_id;
                }

                res.full_name = updated_resident.full_name;
                res.birth_date = updated_resident.birth_date;
                res.gender = updated_resident.gender;
                res.relation_to_head = updated_resident.relation_to_head;
                res.cccd = updated_resident.cccd;
                res.status = updated_resident.status;

                return true;
            }
        }
    }

    return false;
}

bool InMemoryHouseholdRepository::removeResident(std::uint64_t resident_id)
{
    for (auto& [apt_code, hh] : households_) {
        for (auto it = hh.residents.begin(); it != hh.residents.end(); ++it) {
            if (it->resident_id == resident_id) {
                if (!it->cccd.empty()) {
                    cccd_index_.erase(it->cccd);
                }
                hh.residents.erase(it);
                return true;
            }
        }
    }
    return false;
}

std::optional<Resident>
InMemoryHouseholdRepository::findResidentById(std::uint64_t resident_id) const
{
    for (const auto& [apt_code, hh] : households_) {
        for (const Resident& res : hh.residents) {
            if (res.resident_id == resident_id) {
                return res;
            }
        }
    }
    return std::nullopt;
}

std::vector<Resident>
InMemoryHouseholdRepository::findResidentsByApartment(std::string_view apartment_code) const
{
    auto it = households_.find(std::string(apartment_code));
    if (it == households_.end()) {
        return {};
    }
    return it->second.residents;
}

std::uint64_t
InMemoryHouseholdRepository::addResidentLifecycleEvent(ResidentLifecycleEventRecord event)
{
    event.event_id = next_event_id_++;
    std::uint64_t assigned_id = event.event_id;
    lifecycle_events_.push_back(std::move(event));
    return assigned_id;
}

std::vector<ResidentLifecycleEventRecord>
InMemoryHouseholdRepository::findResidentLifecycleEventsByResident(std::uint64_t resident_id) const
{
    std::vector<ResidentLifecycleEventRecord> result;
    for (const ResidentLifecycleEventRecord& ev : lifecycle_events_) {
        if (ev.resident_id == resident_id) {
            result.push_back(ev);
        }
    }
    return result;
}

std::uint64_t InMemoryHouseholdRepository::addTemporaryResidency(TemporaryResidencyRecord record)
{
    record.record_id = next_temp_record_id_++;
    std::uint64_t assigned_id = record.record_id;
    temp_residency_records_.push_back(std::move(record));
    return assigned_id;
}

std::vector<TemporaryResidencyRecord>
InMemoryHouseholdRepository::findTemporaryResidenciesByResident(std::uint64_t resident_id) const
{
    std::vector<TemporaryResidencyRecord> result;
    for (const TemporaryResidencyRecord& rec : temp_residency_records_) {
        if (rec.resident_id == resident_id) {
            result.push_back(rec);
        }
    }
    return result;
}

std::vector<TemporaryResidencyRecord>
InMemoryHouseholdRepository::findAllTemporaryResidencies() const
{
    return temp_residency_records_;
}

} // namespace it3180
