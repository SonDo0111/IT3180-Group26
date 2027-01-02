#include "modules/household/household_transitions.hpp"

#include <algorithm>
#include <set>

namespace it3180 {

Result HouseholdTransitionService::moveOut(std::string_view token, std::string_view apartment,
                                           std::string_view date, std::string_view reason,
                                           std::optional<std::int64_t> confirmed_debt,
                                           std::int64_t& debt, TimePoint now)
{
    const auto permission = auth_.authorizeAction(token, Permission::ManageHousehold, now);
    if (!permission.success)
        return permission;

    const std::string source_code = trimCopy(apartment);
    const auto house = repository_.findHouseholdByCode(source_code);
    if (!house)
        return Result::fail("Không tìm thấy hộ.", ErrorCode::kNotFound);
    if (house->status != HouseholdStatus::kActive) {
        return Result::fail("Hộ đã ngừng cư trú.", ErrorCode::kConflict);
    }
    const std::string clean_date = trimCopy(date);
    const auto day = parseIsoDate(clean_date);
    const auto note = trimCopy(reason);
    const auto note_chars = utf8CodepointCount(note);
    if (!day || *day > getCurrentDate(now) || clean_date < house->move_in_date || note.empty() ||
        !note_chars || *note_chars > 500) {
        return Result::fail("Nhập ngày chuyển đi hợp lệ và lý do tối đa 500 ký tự.");
    }
    for (const auto& resident : house->residents) {
        if (resident.status == ResidentStatus::kResiding && clean_date < resident.birth_date) {
            return Result::fail("Ngày chuyển đi sớm hơn ngày sinh của nhân khẩu đang cư trú.");
        }
    }
    // Khóa hộ được giữ đến lúc commit, cùng thứ tự với các thao tác ghi nhận thu phí.
    debt = repository_.outstandingDebt(house->apartment_code);
    if ((debt > 0 || confirmed_debt) && confirmed_debt != debt) {
        return Result::fail("Xác nhận số công nợ hiện tại trước khi cho hộ chuyển đi.",
                            ErrorCode::kConflict);
    }

    const auto actor = auth_.getSessionInfo(token);
    if (!actor)
        return Result::fail("Phiên làm việc đã hết hạn.", ErrorCode::kUnauthorized);
    repository_.endOccupancy(house->apartment_code, clean_date);
    for (auto resident : house->residents) {
        if (resident.status != ResidentStatus::kResiding)
            continue;
        resident.status = ResidentStatus::kMovedOut;
        repository_.updateResident(resident);
        repository_.addResidentLifecycleEvent({0, resident.resident_id, house->apartment_code,
                                               ResidentLifecycleEventType::kMoveOut, clean_date,
                                               "Rời chung cư", note, actor->username});
    }
    repository_.appendChangeLog({house->apartment_code, now, actor->username,
                                 "Hộ chuyển đi ngày " + clean_date + ". Lý do: " + note,
                                 house->area_m2, house->area_m2});
    return Result::ok("Đã ghi nhận hộ chuyển đi.");
}

Result HouseholdTransitionService::split(std::string_view token, std::string_view apartment,
                                         HouseholdSplitInput input, TimePoint now)
{
    const auto permission = auth_.authorizeAction(token, Permission::ManageHousehold, now);
    if (!permission.success)
        return permission;
    const std::string source_code = trimCopy(apartment);
    const auto house = repository_.findHouseholdByCode(source_code);
    if (!house)
        return Result::fail("Không tìm thấy hộ.", ErrorCode::kNotFound);
    if (house->status != HouseholdStatus::kActive) {
        return Result::fail("Hộ đã ngừng cư trú.", ErrorCode::kConflict);
    }
    const std::set<std::uint64_t> selected(input.resident_ids.begin(), input.resident_ids.end());
    const auto activeResidents = [&](const Resident& r) {
        return r.status == ResidentStatus::kResiding;
    };
    const auto active_count = std::ranges::count_if(house->residents, activeResidents);
    if (selected.empty() || selected.size() != input.resident_ids.size() ||
        selected.size() >= static_cast<std::size_t>(active_count) ||
        !selected.contains(input.new_head)) {
        return Result::fail("Chọn chủ hộ mới và chừa ít nhất một nhân khẩu ở hộ cũ.");
    }
    const Resident* new_head = nullptr;
    const Resident* remaining_head = nullptr;
    std::size_t matched = 0;
    bool current_head_leaves = false;
    bool remaining_has_head = false;
    for (const auto& resident : house->residents) {
        if (!activeResidents(resident))
            continue;
        if (selected.contains(resident.resident_id)) {
            ++matched;
            current_head_leaves |= HouseholdService::isHeadRelation(resident.relation_to_head);
            if (resident.resident_id == input.new_head)
                new_head = &resident;
        }
        else {
            remaining_has_head |= HouseholdService::isHeadRelation(resident.relation_to_head);
            if (input.remaining_head == resident.resident_id)
                remaining_head = &resident;
        }
    }
    const bool needs_remaining_head = current_head_leaves || !remaining_has_head;
    if (matched != selected.size() || !new_head || (needs_remaining_head && !remaining_head) ||
        (input.remaining_head && !remaining_head)) {
        return Result::fail("Danh sách nhân khẩu hoặc chủ hộ ở lại không hợp lệ.");
    }
    input.new_household.move_in_date = trimCopy(input.new_household.move_in_date);
    const auto date = parseIsoDate(input.new_household.move_in_date);
    if (!date || *date > getCurrentDate(now) ||
        input.new_household.move_in_date < house->move_in_date ||
        std::ranges::any_of(
            house->residents,
            [&](const Resident& r) {
                return selected.contains(r.resident_id) &&
                       input.new_household.move_in_date < r.birth_date;
            })) {
        return Result::fail("Ngày bắt đầu cư trú của hộ mới không hợp lệ.");
    }

    const auto actor = auth_.getSessionInfo(token);
    if (!actor)
        return Result::fail("Phiên làm việc đã hết hạn.", ErrorCode::kUnauthorized);
    input.new_household.head_name = new_head->full_name;
    const auto created =
        HouseholdService(auth_, repository_).createHousehold(token, input.new_household, now);
    if (!created.success)
        return created;
    const auto target = trimCopy(input.new_household.apartment_code);
    // Tránh đụng ràng buộc một chủ hộ khi chuyển nhiều nhân khẩu cùng lúc.
    for (const auto id : selected) {
        std::string next_relation = "Khac";
        if (id == input.new_head) {
            next_relation = "Chu ho";
        }
        else {
            for (const auto& resident : house->residents) {
                if (resident.resident_id == id) {
                    next_relation = HouseholdService::isHeadRelation(resident.relation_to_head)
                                        ? "Thành viên"
                                        : resident.relation_to_head;
                    break;
                }
            }
        }
        repository_.transferResident(id, target, next_relation);
        repository_.recordTransfer(id, house->apartment_code, target,
                                   input.new_household.move_in_date, actor->username);
    }
    if (needs_remaining_head) {
        repository_.transferResident(remaining_head->resident_id, house->apartment_code, "Chu ho");
        auto source = *house;
        source.head_name = remaining_head->full_name;
        repository_.updateHousehold(source);
    }
    const auto area = repository_.findHouseholdByCode(target)->area_m2;
    repository_.appendChangeLog({house->apartment_code, now, actor->username,
                                 "Đã tách nhân khẩu sang căn " + target, house->area_m2,
                                 house->area_m2});
    repository_.appendChangeLog(
        {target, now, actor->username, "Tách từ căn " + house->apartment_code, area, area});
    return Result::ok("Đã tách hộ.");
}

} // namespace it3180
