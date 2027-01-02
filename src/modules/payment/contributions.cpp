#include "modules/payment/contributions.hpp"

#include "modules/payment/payment.hpp"

namespace it3180 {

Result ContributionService::access(std::string_view token, Permission permission) const
{
    return auth_.authorizeAction(token, permission, std::chrono::system_clock::now());
}

Result ContributionService::authorizeCampaignAccess(std::string_view token, bool require_bqt) const
{
    return access(token, require_bqt ? Permission::ManageHousehold : Permission::ManageFee);
}

Result ContributionService::authorizeCollectionAccess(std::string_view token) const
{
    const auto allowed = access(token, Permission::ManagePayment);
    if (!allowed.success)
        return allowed;
    const auto session = auth_.getSessionInfo(token);
    if (!session)
        return Result::fail("Phiên đã hết hạn.", ErrorCode::kUnauthorized);
    if (session->role != Role::ThuQuy) {
        return Result::fail("Chỉ Thủ quỹ được thu tiền.", ErrorCode::kForbidden);
    }
    return Result::ok();
}

Result ContributionService::list(std::string_view token, std::string_view from, std::string_view to,
                                 std::vector<ContributionCampaign>& campaigns) const
{
    const auto allowed = access(token, Permission::ViewReport);
    if (!allowed.success)
        return allowed;
    const auto clean_from = trimCopy(from);
    const auto clean_to = trimCopy(to);
    if ((!clean_from.empty() && !parseIsoDate(clean_from)) ||
        (!clean_to.empty() && !parseIsoDate(clean_to)) ||
        (!clean_from.empty() && !clean_to.empty() && clean_to < clean_from)) {
        return Result::fail("Khoảng ngày xem thống kê không hợp lệ.");
    }
    campaigns = repository_.list(clean_from, clean_to);
    return Result::ok();
}

Result ContributionService::create(std::string_view token, ContributionCampaignInput input,
                                   std::int64_t& id)
{
    const auto allowed = access(token, Permission::ManageFee);
    if (!allowed.success)
        return allowed;
    const auto session = auth_.getSessionInfo(token);
    if (!session)
        return Result::fail("Phiên đã hết hạn.", ErrorCode::kUnauthorized);
    input.name = trimCopy(input.name);
    input.partner = trimCopy(input.partner);
    const auto name_chars = utf8CodepointCount(input.name);
    const auto partner_chars = utf8CodepointCount(input.partner);
    if (!name_chars || *name_chars == 0 || *name_chars > 160 || !partner_chars ||
        *partner_chars == 0 || *partner_chars > 160) {
        return Result::fail("Nhập tên quỹ và đơn vị phối hợp, tối đa 160 ký tự mỗi trường.");
    }
    input.start_date = trimCopy(input.start_date);
    input.end_date = trimCopy(input.end_date);
    if (!parseIsoDate(input.start_date) || !parseIsoDate(input.end_date) ||
        input.end_date < input.start_date) {
        return Result::fail("Ngày bắt đầu và ngày kết thúc không hợp lệ.");
    }
    if (input.suggested_vnd && *input.suggested_vnd <= 0) {
        return Result::fail("Mức đóng gợi ý phải là số nguyên dương.");
    }
    id = repository_.create(input, session->username);
    if (id == 0)
        return Result::fail("Đã có đợt cùng tên trong khoảng thời gian này.", ErrorCode::kConflict);
    return Result::ok("Đã tạo đợt đóng góp.");
}

Result ContributionService::setOpen(std::string_view token, std::int64_t id, bool open)
{
    const auto allowed = access(token, open ? Permission::ManageHousehold : Permission::ManageFee);
    return allowed.success ? repository_.setOpen(id, open) : allowed;
}

Result ContributionService::remove(std::string_view token, std::int64_t id)
{
    const auto allowed = access(token, Permission::ManageFee);
    return allowed.success ? repository_.remove(id) : allowed;
}

Result ContributionService::record(std::string_view token, std::int64_t campaign,
                                   ContributionRequest input, ContributionReceipt& receipt)
{
    const auto allowed = access(token, Permission::ManagePayment);
    if (!allowed.success)
        return allowed;
    const auto session = auth_.getSessionInfo(token);
    if (!session)
        return Result::fail("Phiên đã hết hạn.", ErrorCode::kUnauthorized);
    if (session->role != Role::ThuQuy)
        return Result::fail("Chỉ Thủ quỹ được thu tiền.", ErrorCode::kForbidden);
    input.apartment = trimCopy(input.apartment);
    if (input.apartment.size() != 4 || !isAllDigits(input.apartment) || input.amount_vnd <= 0 ||
        !validRequestId(input.request_id)) {
        return Result::fail("Nhập số căn, số tiền nguyên dương và mã yêu cầu hợp lệ.");
    }
    return repository_.record(campaign, input, session->username, receipt);
}

Result ContributionService::findReceipt(std::string_view token, std::int64_t id,
                                        ContributionReceipt& receipt) const
{
    const auto allowed = access(token, Permission::ViewReport);
    if (!allowed.success)
        return allowed;
    auto found = repository_.findReceipt(id);
    if (!found)
        return Result::fail("Không tìm thấy biên lai đóng góp.", ErrorCode::kNotFound);
    receipt = std::move(*found);
    return Result::ok();
}

Result ContributionService::receipts(std::string_view token, std::int64_t campaign,
                                     std::vector<ContributionReceipt>& rows) const
{
    const auto allowed = access(token, Permission::ViewReport);
    if (!allowed.success)
        return allowed;
    auto found = repository_.receipts(campaign);
    if (!found)
        return Result::fail("Không tìm thấy đợt đóng góp.", ErrorCode::kNotFound);
    rows = std::move(*found);
    return Result::ok(rows.empty() ? "Chưa có đóng góp trong đợt này."
                                   : "Đã tải thống kê đóng góp.");
}

} // namespace it3180
