#include "modules/household/household.hpp"

#include "modules/household/infra/in_memory_household_repository.hpp"

#include <cctype>
#include <sstream>

namespace it3180 {

namespace {

std::string canonicalizeHeadRelation(std::string_view relation)
{
    const std::string trimmed = trimCopy(relation);
    if (trimmed == "Chu ho" || trimmed == "chu ho" || trimmed == "chuho" || trimmed == "Chủ hộ" ||
        trimmed == "chủ hộ") {
        return trimmed;
    }
    return "Chủ hộ";
}

} // namespace

std::vector<Household>
IHouseholdRepository::searchHouseholds(std::string_view keyword,
                                       std::optional<HouseholdStatus> status) const
{
    const auto trimmed_keyword = trimCopy(keyword);
    const auto folded_keyword = normalizeVietnameseFold(trimmed_keyword);
    if (!trimmed_keyword.empty() && folded_keyword.empty()) {
        return {};
    }
    std::vector<Household> results;
    for (const auto& household : findAllHouseholds()) {
        if (status && household.status != *status) {
            continue;
        }
        if (folded_keyword.empty() ||
            normalizeVietnameseFold(household.apartment_code).find(folded_keyword) !=
                std::string::npos ||
            normalizeVietnameseFold(household.head_name).find(folded_keyword) !=
                std::string::npos) {
            results.push_back(household);
        }
    }
    return results;
}

HouseholdService::HouseholdService(ISessionAuthorizer& auth_service)
    : auth_service_(auth_service),
      owned_repository_(std::make_unique<InMemoryHouseholdRepository>()),
      repository_(*owned_repository_)
{
}

HouseholdService::HouseholdService(ISessionAuthorizer& auth_service,
                                   IHouseholdRepository& repository)
    : auth_service_(auth_service), owned_repository_(nullptr), repository_(repository)
{
}

bool HouseholdService::isHeadRelation(std::string_view relation)
{
    const std::string trimmed = trimCopy(relation);
    const std::string norm = normalizeVietnameseFold(trimmed);
    if (norm != "chu ho" && norm != "chuho") {
        return false;
    }
    // Reject distinct Vietnamese kinship terms such as "Chú họ" that fold to "chu ho".
    static constexpr std::string_view kNonHeadVowels[] = {
        "ú", "Ú", "ù", "Ù", "ũ", "Ũ", "ụ", "Ụ", "ư", "Ư", "ứ", "Ứ", "ừ", "Ừ", "ử", "Ử", "ữ",
        "Ữ", "ự", "Ự", "ó", "Ó", "ò", "Ò", "ỏ", "Ỏ", "õ", "Õ", "ọ", "Ọ", "ố", "Ố", "ồ", "Ồ",
        "ổ", "Ổ", "ỗ", "Ỗ", "ơ", "Ơ", "ớ", "Ớ", "ờ", "Ờ", "ở", "Ở", "ỡ", "Ỡ", "ợ", "Ợ",
    };
    for (const auto vowel : kNonHeadVowels) {
        if (trimmed.find(vowel) != std::string::npos) {
            return false;
        }
    }
    return true;
}

Result HouseholdService::validateHouseholdInput(const HouseholdInput& input, int& out_floor,
                                                double& out_area)
{
    std::string apt = trimCopy(input.apartment_code);
    std::string flr_str = trimCopy(input.floor_input);
    std::string area_str = trimCopy(input.area_input);
    std::string head = trimCopy(input.head_name);
    std::string phone = trimCopy(input.phone_number);
    std::string move_in = trimCopy(input.move_in_date);

    // US-03 Scenario 2: Missing required fields
    if (apt.empty() || flr_str.empty() || area_str.empty() || head.empty() || phone.empty() ||
        move_in.empty()) {
        return Result::fail("Vui long nhap day du cac truong bat buoc cua ho gia dinh.",
                            ErrorCode::kInvalidInput);
    }

    const auto head_chars = utf8CodepointCount(head);
    const auto phone_chars = utf8CodepointCount(phone);
    if (!head_chars || *head_chars == 0 || *head_chars > 128 || !phone_chars || *phone_chars == 0 ||
        *phone_chars > 20) {
        return Result::fail("Ho ten chu ho hoac so dien thoai khong hop le.",
                            ErrorCode::kInvalidInput);
    }

    // US-03 Scenario 5: Apartment code must be 4 digits (2-digit floor 06-30 + 2-digit unit > 00)
    if (apt.size() != 4 || !isAllDigits(apt)) {
        return Result::fail(
            "So can ho sai dinh dang (phai gom 4 chu so: 2 chu so tang va 2 chu so thu tu, vi du "
            "1205).",
            ErrorCode::kInvalidInput);
    }

    int apt_floor = std::stoi(apt.substr(0, 2));
    int apt_unit = std::stoi(apt.substr(2, 2));
    if (apt_floor < 6 || apt_floor > 30 || apt_unit <= 0) {
        return Result::fail("Tang can ho phai nam trong khoang 06-30 va so thu tu can ho hop le.",
                            ErrorCode::kInvalidInput);
    }

    if (!isAllDigits(flr_str) || flr_str.size() > 2) {
        return Result::fail("Tang phai la so nguyen hop le.", ErrorCode::kInvalidInput);
    }
    out_floor = std::stoi(flr_str);
    if (out_floor < 6 || out_floor > 30 || out_floor != apt_floor) {
        return Result::fail(
            "Tang nhap vao phai nam trong khoang 06-30 va khop voi 2 chu so dau cua so can ho.",
            ErrorCode::kInvalidInput);
    }

    // US-03 Scenario 4: Area must be a valid finite number matching NUMERIC(8,2) > 0
    auto parsed_area = parseDoubleStrict(area_str);
    if (!parsed_area.has_value() || parsed_area.value() < 0.01 || parsed_area.value() > 999999.99) {
        return Result::fail("Dien tich can ho phai nam trong khoang 0.01 den 999999.99 m2.",
                            ErrorCode::kInvalidInput);
    }
    out_area = parsed_area.value();

    if (!parseIsoDate(move_in).has_value()) {
        return Result::fail("Ngay bat dau cu tru khong dung dinh dang YYYY-MM-DD.",
                            ErrorCode::kInvalidInput);
    }

    return Result::ok();
}

Result HouseholdService::createHousehold(std::string_view session_token,
                                         const HouseholdInput& input, TimePoint now)
{
    Result auth = auth_service_.authorizeAction(session_token, Permission::ManageHousehold, now);
    if (!auth.success) {
        return auth;
    }

    int floor_val = 0;
    double area_val = 0.0;
    Result valid = validateHouseholdInput(input, floor_val, area_val);
    if (!valid.success) {
        return valid;
    }

    std::string apt = trimCopy(input.apartment_code);

    // US-03 Scenario 3: Duplicate apartment code warning
    if (repository_.existsHousehold(apt)) {
        return Result::fail("Canh bao trung: So can ho " + apt + " da ton tai trong he thong.",
                            ErrorCode::kConflict);
    }

    Household hh{};
    hh.apartment_code = apt;
    hh.floor = floor_val;
    hh.area_m2 = area_val;
    hh.head_name = trimCopy(input.head_name);
    hh.phone_number = trimCopy(input.phone_number);
    hh.move_in_date = trimCopy(input.move_in_date);

    repository_.saveHousehold(hh);
    return Result::ok("Them ho so ho gia dinh thanh cong.");
}

Result HouseholdService::updateHousehold(std::string_view session_token,
                                         std::string_view apartment_code,
                                         const HouseholdInput& updated_input, TimePoint now)
{
    Result auth = auth_service_.authorizeAction(session_token, Permission::ManageHousehold, now);
    if (!auth.success) {
        return auth;
    }

    std::string target_apt = trimCopy(apartment_code);
    auto existing_opt = repository_.findHouseholdByCode(target_apt);
    if (!existing_opt.has_value()) {
        return Result::fail("Khong tim thay ho gia dinh voi so can ho " + target_apt + ".",
                            ErrorCode::kNotFound);
    }
    if (existing_opt->status == HouseholdStatus::kMovedOut) {
        return Result::fail("Hộ đã ngừng cư trú, chỉ có thể tra cứu.", ErrorCode::kConflict);
    }

    int floor_val = 0;
    double area_val = 0.0;
    Result valid = validateHouseholdInput(updated_input, floor_val, area_val);
    if (!valid.success) {
        return valid;
    }

    std::string new_apt = trimCopy(updated_input.apartment_code);
    if (new_apt != target_apt) {
        if (repository_.existsHousehold(new_apt)) {
            return Result::fail("Canh bao trung: So can ho " + new_apt +
                                    " da ton tai trong he thong.",
                                ErrorCode::kConflict);
        }
        return Result::fail("Khong the thay doi so can ho cua ho so ho da tao.",
                            ErrorCode::kInvalidInput);
    }

    Household hh = existing_opt.value();
    double old_area = hh.area_m2;
    std::string old_head = hh.head_name;
    std::string old_phone = hh.phone_number;

    hh.floor = floor_val;
    hh.area_m2 = area_val;
    hh.head_name = trimCopy(updated_input.head_name);
    hh.phone_number = trimCopy(updated_input.phone_number);
    hh.move_in_date = trimCopy(updated_input.move_in_date);

    repository_.updateHousehold(hh);
    if (hh.head_name != old_head) {
        for (Resident res : repository_.findResidentsByApartment(target_apt)) {
            if (res.status == ResidentStatus::kResiding && isHeadRelation(res.relation_to_head) &&
                res.full_name != hh.head_name) {
                res.full_name = hh.head_name;
                repository_.updateResident(res);
                break;
            }
        }
    }

    std::string actor = "system";
    auto sess = auth_service_.getSessionInfo(session_token);
    if (sess.has_value()) {
        actor = sess->username;
    }

    // US-03 Scenario 6: Save change history log
    std::ostringstream summary;
    summary << "Cap nhat ho " << target_apt << ": chu ho '" << old_head << "' -> '" << hh.head_name
            << "', SDT '" << old_phone << "' -> '" << hh.phone_number << "', dien tich " << old_area
            << "m2 -> " << hh.area_m2 << "m2";

    HouseholdChangeLog log_entry{};
    log_entry.apartment_code = target_apt;
    log_entry.changed_at = now;
    log_entry.changed_by = actor;
    log_entry.summary = summary.str();
    log_entry.old_area_m2 = old_area;
    log_entry.new_area_m2 = hh.area_m2;
    repository_.appendChangeLog(log_entry);

    return Result::ok("Cap nhat thong tin ho gia dinh va luu lich su thay doi thanh cong.");
}

Result HouseholdService::issueFeeNotice(std::string_view session_token,
                                        std::string_view apartment_code,
                                        std::string_view billing_period, double rate_per_m2,
                                        TimePoint now)
{
    Result auth = auth_service_.authorizeAction(session_token, Permission::ManagePayment, now);
    if (!auth.success) {
        return auth;
    }

    std::string apt = trimCopy(apartment_code);
    auto hh_opt = repository_.findHouseholdByCode(apt);
    if (!hh_opt.has_value()) {
        return Result::fail("Khong tim thay ho gia dinh.", ErrorCode::kNotFound);
    }

    // US-03 Scenario 7: Snapshot the household's current area_m2 at notice creation time
    FeeNoticeSnapshot notice{};
    notice.apartment_code = apt;
    notice.billing_period = trimCopy(billing_period);
    notice.billed_area_m2 = hh_opt->area_m2;
    notice.rate_per_m2 = rate_per_m2;
    notice.total_fee = notice.billed_area_m2 * rate_per_m2;
    repository_.saveFeeNotice(std::move(notice));

    return Result::ok("Lap thong bao phi thanh cong.");
}

Result HouseholdService::addResident(std::string_view session_token,
                                     std::string_view apartment_code, const ResidentInput& input,
                                     const YmdDate& current_date, TimePoint now)
{
    // US-01 Scenario 4: Only authorized roles (BQT) can manage residents
    Result auth = auth_service_.authorizeAction(session_token, Permission::ManageResident, now);
    if (!auth.success) {
        return auth;
    }

    std::string apt = trimCopy(apartment_code);
    auto hh_opt = repository_.findHouseholdByCode(apt);
    if (!hh_opt.has_value()) {
        return Result::fail("Ho gia dinh khong ton tai.", ErrorCode::kNotFound);
    }

    if (hh_opt->status == HouseholdStatus::kMovedOut) {
        return Result::fail("Hộ đã ngừng cư trú, chỉ có thể tra cứu.", ErrorCode::kConflict);
    }
    std::string name = trimCopy(input.full_name);
    std::string bdate_str = trimCopy(input.birth_date);
    std::string gender = trimCopy(input.gender);
    std::string relation = trimCopy(input.relation_to_head);
    std::string cccd = trimCopy(input.cccd);

    // US-04 Scenario 2: Required fields check
    if (name.empty() || bdate_str.empty() || gender.empty() || relation.empty()) {
        return Result::fail(
            "Vui long nhap day du thong tin nhan khau bat buoc (ho ten, ngay sinh, gioi tinh, quan "
            "he voi chu ho).",
            ErrorCode::kInvalidInput);
    }

    const auto name_chars = utf8CodepointCount(name);
    const auto gender_chars = utf8CodepointCount(gender);
    const auto relation_chars = utf8CodepointCount(relation);
    if (!name_chars || *name_chars > 128 || !gender_chars || *gender_chars > 16 ||
        !relation_chars || *relation_chars > 32) {
        return Result::fail("Thong tin nhan khau vuot qua do dai cho phep.",
                            ErrorCode::kInvalidInput);
    }

    auto parsed_bdate = parseIsoDate(bdate_str);
    if (!parsed_bdate.has_value()) {
        return Result::fail("Ngay sinh khong hop le (dinh dang YYYY-MM-DD).",
                            ErrorCode::kInvalidInput);
    }

    // US-04 Scenario 7: Birth date cannot be in the future
    if (parsed_bdate.value() > current_date) {
        return Result::fail("Ngay sinh khong duoc nam sau ngay hien tai.",
                            ErrorCode::kInvalidInput);
    }

    int age = calculateAgeYears(parsed_bdate.value(), current_date);

    // US-04 Scenario 1, 2, 4, 5: CCCD validation (under 14 may leave empty; >= 14 requires 12
    // digits)
    if (cccd.empty()) {
        if (age >= 14) {
            return Result::fail("Nhan khau tu 14 tuoi tro len bat buoc phai nhap CCCD 12 chu so.",
                                ErrorCode::kInvalidInput);
        }
    }
    else {
        if (cccd.size() != 12 || !isAllDigits(cccd)) {
            return Result::fail("CCCD khong hop le: Phai gom dung 12 chu so.",
                                ErrorCode::kInvalidInput);
        }
        // US-04 Scenario 3: Duplicate CCCD check across all residents
        if (repository_.existsCccd(cccd)) {
            return Result::fail("Canh bao trung: So dinh danh (CCCD) " + cccd + " da ton tai.",
                                ErrorCode::kConflict);
        }
    }

    // US-04 Scenario 6: Only one residing head of household ("Chu ho") per household
    if (isHeadRelation(relation)) {
        for (const Resident& existing : hh_opt->residents) {
            if (existing.status == ResidentStatus::kResiding &&
                isHeadRelation(existing.relation_to_head)) {
                return Result::fail("Canh bao: Moi ho gia dinh chi co mot Chu ho.",
                                    ErrorCode::kConflict);
            }
        }
        relation = canonicalizeHeadRelation(relation);
    }

    Resident res{};
    res.apartment_code = apt;
    res.full_name = name;
    res.birth_date = bdate_str;
    res.gender = gender;
    res.relation_to_head = relation;
    res.cccd = cccd;

    const bool adding_head = isHeadRelation(res.relation_to_head);
    const std::string added_name = res.full_name;
    repository_.addResident(apt, std::move(res));
    if (adding_head && hh_opt->head_name != added_name) {
        Household updated_hh = hh_opt.value();
        updated_hh.head_name = added_name;
        repository_.updateHousehold(updated_hh);
    }
    return Result::ok("Them nhan khau vao ho thanh cong.");
}

Result HouseholdService::updateResident(std::string_view session_token, std::uint64_t resident_id,
                                        const ResidentInput& updated_input,
                                        const YmdDate& current_date, TimePoint now)
{
    Result auth = auth_service_.authorizeAction(session_token, Permission::ManageResident, now);
    if (!auth.success) {
        return auth;
    }

    auto existing_res_opt = repository_.findResidentById(resident_id);
    if (!existing_res_opt.has_value()) {
        return Result::fail("Khong tim thay nhan khau.", ErrorCode::kNotFound);
    }
    auto household = repository_.findHouseholdByCode(existing_res_opt->apartment_code);
    if (household && household->status == HouseholdStatus::kMovedOut) {
        return Result::fail("Hộ đã ngừng cư trú, chỉ có thể tra cứu.", ErrorCode::kConflict);
    }
    if (existing_res_opt->status != ResidentStatus::kResiding) {
        return Result::fail("Nhân khẩu không ở trạng thái đang cư trú, không thể chỉnh sửa.",
                            ErrorCode::kConflict);
    }

    std::string name = trimCopy(updated_input.full_name);
    std::string bdate_str = trimCopy(updated_input.birth_date);
    std::string gender = trimCopy(updated_input.gender);
    std::string relation = trimCopy(updated_input.relation_to_head);
    std::string cccd = trimCopy(updated_input.cccd);

    if (name.empty() || bdate_str.empty() || gender.empty() || relation.empty()) {
        return Result::fail("Vui long nhap day du thong tin nhan khau bat buoc.",
                            ErrorCode::kInvalidInput);
    }

    const auto name_chars = utf8CodepointCount(name);
    const auto gender_chars = utf8CodepointCount(gender);
    const auto relation_chars = utf8CodepointCount(relation);
    if (!name_chars || *name_chars > 128 || !gender_chars || *gender_chars > 16 ||
        !relation_chars || *relation_chars > 32) {
        return Result::fail("Thong tin nhan khau vuot qua do dai cho phep.",
                            ErrorCode::kInvalidInput);
    }

    auto parsed_bdate = parseIsoDate(bdate_str);
    if (!parsed_bdate.has_value() || parsed_bdate.value() > current_date) {
        return Result::fail("Ngay sinh khong hop le hoac nam sau ngay hien tai.",
                            ErrorCode::kInvalidInput);
    }

    int age = calculateAgeYears(parsed_bdate.value(), current_date);
    if (cccd.empty()) {
        if (age >= 14) {
            return Result::fail("Nhan khau tu 14 tuoi tro len bat buoc phai nhap CCCD 12 chu so.",
                                ErrorCode::kInvalidInput);
        }
    }
    else {
        if (cccd.size() != 12 || !isAllDigits(cccd)) {
            return Result::fail("CCCD khong hop le: Phai gom dung 12 chu so.",
                                ErrorCode::kInvalidInput);
        }
        if (repository_.existsCccd(cccd, resident_id)) {
            return Result::fail("Canh bao trung: So dinh danh (CCCD) " + cccd + " da ton tai.",
                                ErrorCode::kConflict);
        }
    }

    const bool was_head = isHeadRelation(existing_res_opt->relation_to_head);
    const bool will_be_head = isHeadRelation(relation);
    if (was_head && !will_be_head) {
        auto residents = repository_.findResidentsByApartment(existing_res_opt->apartment_code);
        bool has_other_residing = false;
        for (const Resident& other : residents) {
            if (other.resident_id != resident_id && other.status == ResidentStatus::kResiding) {
                has_other_residing = true;
                break;
            }
        }
        if (has_other_residing) {
            return Result::fail("Khong the doi quan he cua Chu ho hien tai khi ho con nhan khau "
                                "khac dang cu tru.",
                                ErrorCode::kConflict);
        }
    }
    if (will_be_head) {
        auto residents = repository_.findResidentsByApartment(existing_res_opt->apartment_code);
        for (const Resident& other : residents) {
            if (other.resident_id != resident_id && other.status == ResidentStatus::kResiding &&
                isHeadRelation(other.relation_to_head)) {
                return Result::fail("Canh bao: Moi ho gia dinh chi co mot Chu ho.",
                                    ErrorCode::kConflict);
            }
        }
        relation = canonicalizeHeadRelation(relation);
    }

    Resident updated = existing_res_opt.value();
    updated.full_name = name;
    updated.birth_date = bdate_str;
    updated.gender = gender;
    updated.relation_to_head = relation;
    updated.cccd = cccd;

    repository_.updateResident(updated);
    if (isHeadRelation(updated.relation_to_head) && household &&
        household->head_name != updated.full_name) {
        household->head_name = updated.full_name;
        repository_.updateHousehold(*household);
    }
    return Result::ok("Cap nhat nhan khau thanh cong.");
}

Result HouseholdService::removeResident(std::string_view session_token, std::uint64_t resident_id,
                                        TimePoint now)
{
    Result auth = auth_service_.authorizeAction(session_token, Permission::ManageResident, now);
    if (!auth.success) {
        return auth;
    }

    if (!repository_.removeResident(resident_id)) {
        return Result::fail("Khong tim thay nhan khau.", ErrorCode::kNotFound);
    }
    return Result::ok("Xoa nhan khau thanh cong.");
}

Result HouseholdService::getHouseholdDetailsAuthorized(std::string_view session_token,
                                                       std::string_view apartment_code,
                                                       std::optional<Household>& out_household,
                                                       TimePoint now) const
{
    Result auth = auth_service_.authorizeAction(session_token, Permission::ViewHousehold, now);
    if (!auth.success) {
        return auth;
    }

    std::string apt = trimCopy(apartment_code);
    out_household = repository_.findHouseholdByCode(apt);
    if (!out_household.has_value()) {
        return Result::fail("Khong tim thay ho gia dinh voi so can ho " + apt + ".",
                            ErrorCode::kNotFound);
    }
    return Result::ok();
}

Result HouseholdService::listHouseholdsAuthorized(std::string_view session_token,
                                                  std::vector<Household>& out_households,
                                                  TimePoint now) const
{
    Result auth = auth_service_.authorizeAction(session_token, Permission::ViewHousehold, now);
    if (!auth.success) {
        return auth;
    }

    out_households = repository_.findAllHouseholds();
    return Result::ok();
}

Result HouseholdService::getChangeHistoryAuthorized(std::string_view session_token,
                                                    std::string_view apartment_code,
                                                    std::vector<HouseholdChangeLog>& out_history,
                                                    TimePoint now) const
{
    Result auth = auth_service_.authorizeAction(session_token, Permission::ManageHousehold, now);
    if (!auth.success) {
        return auth;
    }

    std::string apt = trimCopy(apartment_code);
    if (!repository_.existsHousehold(apt)) {
        return Result::fail("Khong tim thay ho gia dinh voi so can ho " + apt + ".",
                            ErrorCode::kNotFound);
    }
    out_history = repository_.findChangeLogsByApartment(apt);
    return Result::ok();
}

Result HouseholdService::listResidentsAuthorized(std::string_view session_token,
                                                 std::string_view apartment_code,
                                                 std::vector<Resident>& out_residents,
                                                 TimePoint now) const
{
    Result auth = auth_service_.authorizeAction(session_token, Permission::ManageResident, now);
    if (!auth.success) {
        return auth;
    }

    std::string apt = trimCopy(apartment_code);
    if (!repository_.existsHousehold(apt)) {
        return Result::fail("Khong tim thay ho gia dinh voi so can ho " + apt + ".",
                            ErrorCode::kNotFound);
    }
    out_residents = getResidingResidents(apt);
    return Result::ok();
}

std::optional<Household>
HouseholdService::getHouseholdDetails(std::string_view apartment_code) const
{
    return repository_.findHouseholdByCode(trimCopy(apartment_code));
}

std::vector<Household> HouseholdService::listHouseholds() const
{
    return repository_.findAllHouseholds();
}

std::vector<HouseholdChangeLog>
HouseholdService::getChangeHistory(std::string_view apartment_code) const
{
    return repository_.findChangeLogsByApartment(trimCopy(apartment_code));
}

std::vector<FeeNoticeSnapshot>
HouseholdService::getFeeNotices(std::string_view apartment_code) const
{
    return repository_.findFeeNoticesByApartment(trimCopy(apartment_code));
}

Result HouseholdService::recordNewbornBirth(std::string_view session_token,
                                            std::string_view apartment_code,
                                            const NewbornInput& input, const YmdDate& current_date,
                                            TimePoint now)
{
    Result auth = auth_service_.authorizeAction(session_token, Permission::ManageResident, now);
    if (!auth.success) {
        return auth;
    }

    std::string apt = trimCopy(apartment_code);
    const auto household = repository_.findHouseholdByCode(apt);
    if (!household) {
        return Result::fail("Ho gia dinh khong ton tai.", ErrorCode::kNotFound);
    }
    if (household->status == HouseholdStatus::kMovedOut) {
        return Result::fail("Hộ đã ngừng cư trú, chỉ có thể tra cứu.", ErrorCode::kConflict);
    }

    std::string name = trimCopy(input.full_name);
    std::string bdate_str = trimCopy(input.birth_date);
    std::string gender = trimCopy(input.gender);
    std::string relation = trimCopy(input.relation_to_head);

    if (name.empty() || bdate_str.empty() || gender.empty() || relation.empty()) {
        return Result::fail("Vui long nhap day du ho ten, ngay sinh, gioi tinh va quan he voi chu "
                            "ho khi khai sinh.",
                            ErrorCode::kInvalidInput);
    }

    const auto name_chars = utf8CodepointCount(name);
    const auto gender_chars = utf8CodepointCount(gender);
    const auto relation_chars = utf8CodepointCount(relation);
    if (!name_chars || *name_chars > 128 || !gender_chars || *gender_chars > 16 ||
        !relation_chars || *relation_chars > 32) {
        return Result::fail("Thong tin khai sinh vuot qua do dai cho phep.",
                            ErrorCode::kInvalidInput);
    }

    if (isHeadRelation(relation)) {
        return Result::fail("Tre moi sinh khong the co quan he la Chu ho.",
                            ErrorCode::kInvalidInput);
    }

    auto parsed_bdate = parseIsoDate(bdate_str);
    if (!parsed_bdate.has_value() || parsed_bdate.value() > current_date) {
        return Result::fail("Ngay sinh khong hop le hoac nam sau ngay hien tai.",
                            ErrorCode::kInvalidInput);
    }
    if (calculateAgeYears(parsed_bdate.value(), current_date) >= 14) {
        return Result::fail("Khai sinh chi ap dung cho tre em duoi 14 tuoi.",
                            ErrorCode::kInvalidInput);
    }

    // US-17 Scenario 3: Newborn added with empty CCCD
    Resident newborn{};
    newborn.apartment_code = apt;
    newborn.full_name = name;
    newborn.birth_date = bdate_str;
    newborn.gender = gender;
    newborn.relation_to_head = relation;
    newborn.cccd = "";
    newborn.status = ResidentStatus::kResiding;

    std::uint64_t new_id = repository_.addResident(apt, std::move(newborn));

    std::string actor = "system";
    auto sess = auth_service_.getSessionInfo(session_token);
    if (sess.has_value()) {
        actor = sess->username;
    }

    ResidentLifecycleEventRecord ev{};
    ev.resident_id = new_id;
    ev.apartment_code = apt;
    ev.event_type = ResidentLifecycleEventType::kBirth;
    ev.event_date = bdate_str;
    ev.note = "Ghi nhan khai sinh: " + name;
    ev.recorded_by = actor;
    repository_.addResidentLifecycleEvent(std::move(ev));

    return Result::ok("Ghi nhan khai sinh thanh cong.");
}

Result HouseholdService::handleResidentLifecycleExit(
    std::string_view session_token, std::uint64_t resident_id, ResidentStatus target_status,
    ResidentLifecycleEventType event_type, std::string_view event_date_str,
    std::string_view destination_address, std::optional<YmdDate> max_allowed_date,
    std::optional<std::uint64_t> new_head_resident_id, TimePoint now)
{
    Result auth = auth_service_.authorizeAction(session_token, Permission::ManageResident, now);
    if (!auth.success) {
        return auth;
    }
    if (event_type == ResidentLifecycleEventType::kMoveOut &&
        trimCopy(destination_address).empty()) {
        return Result::fail("Vui long nhap noi chuyen den.", ErrorCode::kInvalidInput);
    }

    std::string ev_date_clean = trimCopy(event_date_str);
    auto ev_date = parseIsoDate(ev_date_clean);
    if (!ev_date.has_value()) {
        return Result::fail("Ngay bien dong khong hop le (YYYY-MM-DD).", ErrorCode::kInvalidInput);
    }

    // US-17 Scenario 2: Death date cannot be after current date
    if (max_allowed_date.has_value() && ev_date.value() > max_allowed_date.value()) {
        return Result::fail("Ngay mat khong duoc nam sau ngay hien tai.", ErrorCode::kInvalidInput);
    }

    auto res_opt = repository_.findResidentById(resident_id);
    if (!res_opt.has_value()) {
        return Result::fail("Khong tim thay nhan khau.", ErrorCode::kNotFound);
    }

    Resident res = res_opt.value();
    if (res.status != ResidentStatus::kResiding) {
        return Result::fail("Nhan khau khong o trang thai dang cu tru.", ErrorCode::kConflict);
    }

    auto hh_opt = repository_.findHouseholdByCode(res.apartment_code);
    if (!hh_opt.has_value()) {
        return Result::fail("Khong tim thay ho gia dinh.", ErrorCode::kNotFound);
    }
    Household hh = hh_opt.value();
    if (hh.status == HouseholdStatus::kMovedOut) {
        return Result::fail("Hộ đã ngừng cư trú, chỉ có thể tra cứu.", ErrorCode::kConflict);
    }

    // US-17 Scenario 4: Event date cannot be earlier than birth date or household move_in_date
    auto bdate = parseIsoDate(res.birth_date);
    auto move_in = parseIsoDate(hh.move_in_date);
    if (bdate.has_value() && ev_date.value() < bdate.value()) {
        return Result::fail("Ngay chuyen di hoac ngay mat khong duoc som hon ngay sinh cua nhan "
                            "khau.",
                            ErrorCode::kInvalidInput);
    }
    if (move_in.has_value() && ev_date.value() < move_in.value()) {
        return Result::fail("Ngay chuyen di hoac ngay mat khong duoc som hon ngay bat dau cu tru "
                            "cua ho.",
                            ErrorCode::kInvalidInput);
    }

    // US-17 Scenario 5: Validate the new household head.
    std::optional<Resident> chosen_head;

    if (isHeadRelation(res.relation_to_head)) {
        std::vector<Resident> remaining_residing;

        for (const Resident& other : hh.residents) {
            if (other.resident_id != resident_id && other.status == ResidentStatus::kResiding) {
                remaining_residing.push_back(other);
            }
        }

        if (!remaining_residing.empty()) {
            if (!new_head_resident_id.has_value()) {
                return Result::fail("Chu ho chuyen di hoac qua doi khi ho con nhan khau khac: "
                                    "Vui long chi dinh chu ho moi truoc khi hoan tat.",
                                    ErrorCode::kConflict);
            }

            for (const Resident& candidate : remaining_residing) {
                if (candidate.resident_id == new_head_resident_id.value()) {
                    chosen_head = candidate;
                    break;
                }
            }

            if (!chosen_head.has_value()) {
                return Result::fail("Nhan khau duoc chi dinh lam chu ho moi khong hop le "
                                    "hoac khong thuoc ho.",
                                    ErrorCode::kInvalidInput);
            }
        }
    }

    // Update the old resident before assigning a new head.
    res.status = target_status;

    if (!repository_.updateResident(res)) {
        return Result::fail("Khong the cap nhat trang thai nhan khau.", ErrorCode::kInternalError);
    }

    // Assign the new household head.
    if (chosen_head.has_value()) {
        chosen_head->relation_to_head = "Chu ho";

        if (!repository_.updateResident(chosen_head.value())) {
            return Result::fail("Khong the cap nhat chu ho moi.", ErrorCode::kInternalError);
        }

        hh.head_name = chosen_head->full_name;

        if (!repository_.updateHousehold(hh)) {
            return Result::fail("Khong the cap nhat ho gia dinh.", ErrorCode::kInternalError);
        }
    }

    std::string actor = "system";
    auto sess = auth_service_.getSessionInfo(session_token);
    if (sess.has_value()) {
        actor = sess->username;
    }

    std::string dest_clean = trimCopy(destination_address);
    ResidentLifecycleEventRecord ev{};
    ev.resident_id = resident_id;
    ev.apartment_code = res.apartment_code;
    ev.event_type = event_type;
    ev.event_date = ev_date_clean;
    ev.destination_address = dest_clean;
    ev.note = (event_type == ResidentLifecycleEventType::kMoveOut)
                  ? ("Chuyen di den: " + dest_clean)
                  : "Ghi nhan qua doi";
    ev.recorded_by = actor;
    repository_.addResidentLifecycleEvent(std::move(ev));

    return Result::ok("Ghi nhan bien dong nhan khau thanh cong.");
}

Result HouseholdService::recordResidentMoveOut(std::string_view session_token,
                                               std::uint64_t resident_id,
                                               std::string_view move_out_date,
                                               std::string_view destination_address,
                                               std::optional<std::uint64_t> new_head_resident_id,
                                               TimePoint now)
{
    return handleResidentLifecycleExit(
        session_token, resident_id, ResidentStatus::kMovedOut, ResidentLifecycleEventType::kMoveOut,
        move_out_date, destination_address, std::nullopt, new_head_resident_id, now);
}
Result HouseholdService::recordResidentDeath(std::string_view session_token,
                                             std::uint64_t resident_id, std::string_view death_date,
                                             const YmdDate& current_date,
                                             std::optional<std::uint64_t> new_head_resident_id,
                                             TimePoint now)
{
    return handleResidentLifecycleExit(session_token, resident_id, ResidentStatus::kDeceased,
                                       ResidentLifecycleEventType::kDeath, death_date, "",
                                       current_date, new_head_resident_id, now);
}

Result HouseholdService::getResidentLifecycleEventsAuthorized(
    std::string_view session_token, std::uint64_t resident_id,
    std::vector<ResidentLifecycleEventRecord>& out_events, TimePoint now) const
{
    Result auth = auth_service_.authorizeAction(session_token, Permission::ManageResident, now);
    if (!auth.success) {
        return auth;
    }

    if (!repository_.findResidentById(resident_id).has_value()) {
        return Result::fail("Khong tim thay nhan khau.", ErrorCode::kNotFound);
    }

    out_events = repository_.findResidentLifecycleEventsByResident(resident_id);
    return Result::ok();
}

std::vector<Resident> HouseholdService::getResidingResidents(std::string_view apartment_code) const
{
    std::vector<Resident> result;
    auto all_residents = repository_.findResidentsByApartment(trimCopy(apartment_code));
    for (const Resident& res : all_residents) {
        if (res.status == ResidentStatus::kResiding) {
            result.push_back(res);
        }
    }
    return result;
}

std::vector<ResidentLifecycleEventRecord>
HouseholdService::getResidentLifecycleEvents(std::uint64_t resident_id) const
{
    return repository_.findResidentLifecycleEventsByResident(resident_id);
}

Result HouseholdService::recordTemporaryResidency(std::string_view session_token,
                                                  std::uint64_t resident_id,
                                                  const TemporaryResidencyInput& input,
                                                  const YmdDate& current_date, TimePoint now)
{
    Result auth = auth_service_.authorizeAction(session_token, Permission::ManageResident, now);
    if (!auth.success) {
        return auth;
    }

    auto resident_opt = repository_.findResidentById(resident_id);
    if (!resident_opt.has_value()) {
        return Result::fail("Khong tim thay nhan khau.", ErrorCode::kNotFound);
    }
    const auto household = repository_.findHouseholdByCode(resident_opt->apartment_code);
    if (household && household->status == HouseholdStatus::kMovedOut) {
        return Result::fail("Hộ đã ngừng cư trú, chỉ có thể tra cứu.", ErrorCode::kConflict);
    }
    if (resident_opt->status != ResidentStatus::kResiding) {
        return Result::fail("Nhan khau khong o trang thai dang cu tru.", ErrorCode::kConflict);
    }

    std::string start_str = trimCopy(input.start_date);
    std::string end_str = trimCopy(input.end_date);
    std::string reason = trimCopy(input.reason);
    std::string perm_addr = trimCopy(input.permanent_address);
    std::string dest_addr = trimCopy(input.destination_address);

    if (start_str.empty() || end_str.empty() || reason.empty()) {
        return Result::fail("Vui long nhap day du thoi gian bat dau, ket thuc va ly do.",
                            ErrorCode::kInvalidInput);
    }

    auto start_date = parseIsoDate(start_str);
    auto end_date = parseIsoDate(end_str);
    if (!start_date.has_value() || !end_date.has_value()) {
        return Result::fail("Dinh dang thoi gian tam tru / tam vang khong hop le (YYYY-MM-DD).",
                            ErrorCode::kInvalidInput);
    }

    // US-05 Scenario 2: End date earlier than start date fails
    if (end_date.value() < start_date.value()) {
        return Result::fail("Thoi gian ket thuc khong duoc som hon thoi gian bat dau.",
                            ErrorCode::kInvalidInput);
    }

    // US-05 Scenario 4: TemporaryStay requires permanent_address; TemporaryAbsence requires
    // destination_address
    if (input.type == TemporaryResidencyType::kTemporaryStay && perm_addr.empty()) {
        return Result::fail("Bien dong Tam tru bat buoc phai nhap dia chi thuong tru.",
                            ErrorCode::kInvalidInput);
    }
    if (input.type == TemporaryResidencyType::kTemporaryAbsence && dest_addr.empty()) {
        return Result::fail("Bien dong Tam vang bat buoc phai nhap noi den.",
                            ErrorCode::kInvalidInput);
    }

    // US-05 Scenario 5: Check overlapping period for the same movement type
    auto existing_records = repository_.findTemporaryResidenciesByResident(resident_id);
    for (const TemporaryResidencyRecord& existing : existing_records) {
        if (existing.type != input.type) {
            continue;
        }
        auto ex_start = parseIsoDate(existing.start_date);
        auto ex_end = parseIsoDate(existing.end_date);
        if (ex_start.has_value() && ex_end.has_value()) {
            bool no_overlap =
                (end_date.value() < ex_start.value()) || (start_date.value() > ex_end.value());
            if (!no_overlap) {
                return Result::fail(
                    "Canh bao trung: Nhan khau da co bien dong cung loai trong khoang thoi gian "
                    "chong lan.",
                    ErrorCode::kConflict);
            }
        }
    }

    std::string actor = "system";
    auto sess = auth_service_.getSessionInfo(session_token);
    if (sess.has_value()) {
        actor = sess->username;
    }

    TemporaryResidencyRecord rec{};
    rec.resident_id = resident_id;
    rec.apartment_code = resident_opt->apartment_code;
    rec.type = input.type;
    rec.start_date = start_str;
    rec.end_date = end_str;
    rec.reason = reason;
    rec.permanent_address = perm_addr;
    rec.destination_address = dest_addr;
    rec.status = (end_date.value() < current_date) ? TemporaryResidencyStatus::kEnded
                                                   : TemporaryResidencyStatus::kActive;
    rec.recorded_by = actor;

    repository_.addTemporaryResidency(std::move(rec));
    return Result::ok("Ghi nhan bien dong tam tru / tam vang thanh cong.");
}

Result HouseholdService::getTemporaryResidencyHistoryAuthorized(
    std::string_view session_token, std::uint64_t resident_id,
    std::vector<TemporaryResidencyRecord>& out_records, const YmdDate& current_date,
    TimePoint now) const
{
    Result auth = auth_service_.authorizeAction(session_token, Permission::ManageResident, now);
    if (!auth.success) {
        return auth;
    }

    if (!repository_.findResidentById(resident_id).has_value()) {
        return Result::fail("Khong tim thay nhan khau.", ErrorCode::kNotFound);
    }

    out_records = getTemporaryResidencyHistory(resident_id, current_date);
    return Result::ok();
}

std::vector<TemporaryResidencyRecord>
HouseholdService::getTemporaryResidencyHistory(std::uint64_t resident_id,
                                               const YmdDate& current_date) const
{
    auto records = repository_.findTemporaryResidenciesByResident(resident_id);
    for (TemporaryResidencyRecord& rec : records) {
        auto end_dt = parseIsoDate(rec.end_date);
        // US-05 Scenario 6: Automatically mark as Ended if end_date has passed
        if (end_dt.has_value() && end_dt.value() < current_date) {
            rec.status = TemporaryResidencyStatus::kEnded;
        }
        else {
            rec.status = TemporaryResidencyStatus::kActive;
        }
    }
    return records;
}

std::vector<TemporaryResidencyRecord>
HouseholdService::listTemporaryResidencies(const YmdDate& current_date) const
{
    auto records = repository_.findAllTemporaryResidencies();
    for (TemporaryResidencyRecord& rec : records) {
        auto end_dt = parseIsoDate(rec.end_date);
        if (end_dt.has_value() && end_dt.value() < current_date) {
            rec.status = TemporaryResidencyStatus::kEnded;
        }
        else {
            rec.status = TemporaryResidencyStatus::kActive;
        }
    }
    return records;
}

} // namespace it3180
