#include "modules/fee/fee.hpp"

namespace it3180 {
namespace {

std::string_view feeKind(std::string_view name_key)
{
    if (name_key == "phi dich vu" || name_key == "phi dich vu chung cu") {
        return "SERVICE";
    }
    if (name_key == "phi quan ly" || name_key == "phi quan ly chung cu") {
        return "MANAGEMENT";
    }
    return "OTHER";
}

Result missingFee() { return Result::fail("Không tìm thấy khoản thu.", ErrorCode::kNotFound); }

} // namespace

Result validateFeePrice(std::string_view kind, std::int64_t price)
{
    if (price <= 0) {
        return Result::fail("Đơn giá phải là số nguyên dương.");
    }
    if (kind == "SERVICE" && (price < 2500 || price > 16500)) {
        return Result::fail("Phí dịch vụ phải từ 2.500 đến 16.500 đồng/m²/tháng.");
    }
    if (kind == "MANAGEMENT" && price < 7000) {
        return Result::fail("Phí quản lý phải từ 7.000 đồng/m²/tháng.");
    }
    return Result::ok();
}

Result FeeService::authorize(std::string_view token)
{
    return auth_.authorizeAction(token, Permission::ManageFee, std::chrono::system_clock::now());
}

Result FeeService::list(std::string_view token, std::vector<FeeItem>& items)
{
    const auto result = authorize(token);
    if (result.success) {
        items = repository_.list();
    }
    return result;
}

Result FeeService::create(std::string_view token, FeeDraft draft)
{
    const auto access = authorize(token);
    if (!access.success) {
        return access;
    }
    draft.name = trimCopy(draft.name);
    const auto name_chars = utf8CodepointCount(draft.name);
    const auto name_key = normalizeVietnameseFold(draft.name);
    if (!name_chars || *name_chars == 0 || *name_chars > 120 || name_key.empty() ||
        (draft.category != "MANDATORY" && draft.category != "VOLUNTARY") ||
        (draft.cycle != "MONTHLY" && draft.cycle != "CAMPAIGN") ||
        (draft.calculation != "AREA" && draft.calculation != "VEHICLE" &&
         draft.calculation != "FIXED")) {
        return Result::fail("Vui lòng nhập tên, loại, chu kỳ và cách tính hợp lệ.");
    }
    const auto kind = feeKind(name_key);
    const auto validation = validateFeePrice(kind, draft.unit_price_vnd);
    if (!validation.success) {
        return validation;
    }
    if (kind != "OTHER" && (draft.category != "MANDATORY" || draft.cycle != "MONTHLY" ||
                            draft.calculation != "AREA")) {
        return Result::fail(
            "Phí dịch vụ và phí quản lý là khoản bắt buộc tính theo m² hàng tháng.");
    }
    return repository_.create(draft, name_key, kind)
               ? Result::ok("Đã tạo khoản thu.")
               : Result::fail("Tên hoặc loại khoản thu mặc định đã tồn tại.", ErrorCode::kConflict);
}

Result FeeService::changePrice(std::string_view token, std::int64_t id, std::int64_t price)
{
    const auto access = authorize(token);
    if (!access.success) {
        return access;
    }
    const auto session = auth_.getSessionInfo(token);
    if (!session) {
        return Result::fail("Phiên đăng nhập đã hết hạn.", ErrorCode::kUnauthorized);
    }
    return repository_.changePrice(id, price, session->username);
}

Result FeeService::setActive(std::string_view token, std::int64_t id, bool active)
{
    const auto access = authorize(token);
    if (!access.success) {
        return access;
    }
    return repository_.setActive(id, active) ? Result::ok("Đã lưu trạng thái.") : missingFee();
}

Result FeeService::history(std::string_view token, std::int64_t id,
                           std::vector<FeePriceChange>& changes)
{
    const auto access = authorize(token);
    if (!access.success) {
        return access;
    }
    auto result = repository_.history(id);
    if (!result) {
        return missingFee();
    }
    changes = std::move(*result);
    return Result::ok();
}

} // namespace it3180
