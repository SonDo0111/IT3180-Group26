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

enum class ResidentStatus { kResiding, kMovedOut, kDeceased };

struct Resident {
    std::uint64_t resident_id{0};
    std::string apartment_code{};
    std::string full_name{};
    std::string birth_date{};
    std::string gender{};
    std::string relation_to_head{};
    std::string cccd{};
    ResidentStatus status{ResidentStatus::kResiding};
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
    std::int64_t credit_balance_vnd{0};
    std::string move_out_date{};
};

// US-05: Temporary Stay / Temporary Absence
enum class TemporaryResidencyType { kTemporaryStay, kTemporaryAbsence };

enum class TemporaryResidencyStatus { kActive, kEnded };

struct TemporaryResidencyInput {
    TemporaryResidencyType type{TemporaryResidencyType::kTemporaryStay};
    std::string start_date{};
    std::string end_date{};
    std::string reason{};
    std::string permanent_address{};
    std::string destination_address{};
};

struct TemporaryResidencyRecord {
    std::uint64_t record_id{0};
    std::uint64_t resident_id{0};
    std::string apartment_code{};
    TemporaryResidencyType type{TemporaryResidencyType::kTemporaryStay};
    std::string start_date{};
    std::string end_date{};
    std::string reason{};
    std::string permanent_address{};
    std::string destination_address{};
    TemporaryResidencyStatus status{TemporaryResidencyStatus::kActive};
    std::string recorded_by{};
};

// US-17: Newborn Birth, Move-Out, and Death Lifecycle Events
enum class ResidentLifecycleEventType { kBirth, kMoveOut, kDeath };

struct NewbornInput {
    std::string full_name{};
    std::string birth_date{};
    std::string gender{};
    std::string relation_to_head{};
};

struct ResidentLifecycleEventRecord {
    std::uint64_t event_id{0};
    std::uint64_t resident_id{0};
    std::string apartment_code{};
    ResidentLifecycleEventType event_type{ResidentLifecycleEventType::kBirth};
    std::string event_date{};
    std::string destination_address{};
    std::string note{};
    std::string recorded_by{};
};

} // namespace it3180
