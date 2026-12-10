#include "modules/payment/payment.hpp"

namespace it3180 {
namespace {

bool validPeriod(std::string_view period)
{
    return period.size() == 7 && parseIsoDate(std::string{period} + "-01").has_value();
}

} // namespace

Result InvoiceService::generate(std::string_view token, std::string_view period,
                                InvoiceGeneration& stats)
{
    const auto access = auth_.authorizeAction(token, Permission::ManagePayment,
                                              std::chrono::system_clock::now());
    if (!access.success) {
        return access;
    }
    if (!validPeriod(period)) {
        return Result::fail("Kỳ thu phải có định dạng YYYY-MM.");
    }
    const auto session = auth_.getSessionInfo(token);
    if (!session) {
        return Result::fail("Phiên đăng nhập đã hết hạn.", ErrorCode::kUnauthorized);
    }
    if (session->role != Role::ThuQuy) {
        return Result::fail("Chỉ Thủ quỹ được lập thông báo phí.", ErrorCode::kForbidden);
    }
    return repository_.generate(period, session->username, stats);
}

Result InvoiceService::list(std::string_view token, std::string_view period,
                            std::vector<Invoice>& invoices)
{
    const auto access = auth_.authorizeAction(token, Permission::ViewReport,
                                              std::chrono::system_clock::now());
    if (!access.success) {
        return access;
    }
    if (!period.empty() && !validPeriod(period)) {
        return Result::fail("Kỳ thu phải có định dạng YYYY-MM.");
    }
    invoices = repository_.list(period);
    return Result::ok();
}

Result InvoiceService::find(std::string_view token, std::int64_t id, InvoiceDetail& detail)
{
    const auto access = auth_.authorizeAction(token, Permission::ViewReport,
                                              std::chrono::system_clock::now());
    if (!access.success) {
        return access;
    }
    auto result = repository_.find(id);
    if (!result) {
        return Result::fail("Không tìm thấy thông báo phí.", ErrorCode::kNotFound);
    }
    detail = std::move(*result);
    return Result::ok();
}

} // namespace it3180
