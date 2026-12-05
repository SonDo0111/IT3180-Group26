#pragma once

#include "core/types.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace it3180 {

struct HouseholdInput {
    std::string apartment_code{};
    std::string floor_input{};
    std::string area_input{};
    std::string head_name{};
    std::string phone_number{};
    std::string move_in_date{};
};

struct HouseholdChangeLog {
    std::string apartment_code{};
    TimePoint changed_at{};
    std::string changed_by{};
    std::string summary{};
    double old_area_m2{0.0};
    double new_area_m2{0.0};
};

struct FeeNoticeSnapshot {
    std::string notice_id{};
    std::string apartment_code{};
    std::string billing_period{};
    double billed_area_m2{0.0};
    double rate_per_m2{0.0};
    double total_fee{0.0};
};

struct ResidentInput {
    std::string full_name{};
    std::string birth_date{};
    std::string gender{};
    std::string relation_to_head{};
    std::string cccd{};
};

struct Resident {
    std::uint64_t resident_id{0};
    std::string apartment_code{};
    std::string full_name{};
    std::string birth_date{};
    std::string gender{};
    std::string relation_to_head{};
    std::string cccd{};
};

enum class HouseholdStatus { kActive, kMovedOut };

struct Household {
    std::string apartment_code{};
    int floor{0};
    double area_m2{0.0};
    std::string head_name{};
    std::string phone_number{};
    std::string move_in_date{};
    HouseholdStatus status{HouseholdStatus::kActive};
    std::vector<Resident> residents{};
};

} // namespace it3180
