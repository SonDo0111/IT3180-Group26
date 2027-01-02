#include "modules/payment/payment.hpp"

#include <cctype>

namespace it3180 {
namespace {

bool validPeriod(std::string_view period)
{
    return period.size() == 7 && parseIsoDate(std::string{period} + "-01").has_value();
}

} // namespace

bool validRequestId(std::string_view id)
{
    if (id.size() != 36) {
        return false;
    }
    for (std::size_t i = 0; i < id.size(); ++i) {
        const bool separator = i == 8 || i == 13 || i == 18 || i == 23;
        if (separator ? id[i] != '-' : !std::isxdigit(static_cast<unsigned char>(id[i]))) {
            return false;
        }
    }
    return true;
}

Result InvoiceService::generate(std::string_view token, std::string_view period,
                                InvoiceGeneration& stats)
{
    std::string actor;
    const auto access = paymentActor(token, actor);
    if (!access.success) {
        return access;
    }
    if (!validPeriod(period)) {
        return Result::fail("Kỳ thu phải có định dạng YYYY-MM.");
    }
    return repository_.generate(period, actor, stats);
}

Result InvoiceService::list(std::string_view token, std::string_view period,
                            std::vector<Invoice>& invoices)
{
    const auto access = authorizeRead(token);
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
    const auto access = authorizeRead(token);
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

Result InvoiceService::paymentActor(std::string_view token, std::string& actor)
{
    const auto access =
        auth_.authorizeAction(token, Permission::ManagePayment, std::chrono::system_clock::now());
    if (!access.success) {
        return access;
    }
    const auto session = auth_.getSessionInfo(token);
    if (!session) {
        return Result::fail("Phiên đăng nhập đã hết hạn.", ErrorCode::kUnauthorized);
    }
    if (session->role != Role::ThuQuy) {
        return Result::fail("Chỉ Thủ quỹ được thực hiện thao tác thu phí.", ErrorCode::kForbidden);
    }
    actor = session->username;
    return Result::ok();
}

Result InvoiceService::authorizeWrite(std::string_view token)
{
    std::string actor;
    return paymentActor(token, actor);
}

Result InvoiceService::authorizeRead(std::string_view token)
{
    return auth_.authorizeAction(token, Permission::ViewReport, std::chrono::system_clock::now());
}

Result InvoiceService::recordPayment(std::string_view token, std::int64_t id,
                                     const PaymentRequest& payment, PaymentOutcome& outcome)
{
    std::string actor;
    const auto result = paymentActor(token, actor);
    if (!result.success) {
        return result;
    }
    if (payment.amount_vnd <= 0 || !validRequestId(payment.request_id)) {
        return Result::fail("Số tiền phải là số nguyên dương và yêu cầu cần mã UUID hợp lệ.");
    }
    return repository_.recordPayment(id, payment, actor, outcome);
}

Result InvoiceService::listReceipts(std::string_view token, std::int64_t invoice_id,
                                    std::vector<Receipt>& receipts)
{
    const auto result = authorizeRead(token);
    if (!result.success) {
        return result;
    }
    auto records = repository_.listReceipts(invoice_id);
    if (!records) {
        return Result::fail("Không tìm thấy thông báo phí.", ErrorCode::kNotFound);
    }
    receipts = std::move(*records);
    return Result::ok();
}

Result InvoiceService::householdReceipts(std::string_view token, std::string_view apartment,
                                         std::vector<Receipt>& receipts)
{
    const auto result = authorizeRead(token);
    if (!result.success) {
        return result;
    }
    if (apartment.size() != 4 || !isAllDigits(apartment)) {
        return Result::fail("Số căn hộ phải có 4 chữ số.");
    }
    auto records = repository_.householdReceipts(apartment);
    if (!records) {
        return Result::fail("Không tìm thấy hộ.", ErrorCode::kNotFound);
    }
    receipts = std::move(*records);
    return Result::ok();
}

Result InvoiceService::findReceipt(std::string_view token, std::int64_t id, ReceiptDetail& detail)
{
    const auto result = authorizeRead(token);
    if (!result.success) {
        return result;
    }
    auto receipt = repository_.findReceipt(id);
    if (!receipt) {
        return Result::fail("Không tìm thấy biên lai.", ErrorCode::kNotFound);
    }
    detail = std::move(*receipt);
    return Result::ok();
}

Result InvoiceService::voidReceipt(std::string_view token, std::int64_t id, std::string_view reason)
{
    std::string actor;
    const auto result = paymentActor(token, actor);
    if (!result.success) {
        return result;
    }
    const auto trimmed = trimCopy(reason);
    const auto chars = utf8CodepointCount(trimmed);
    if (!chars || *chars == 0 || *chars > 500 || trimmed.find('\0') != std::string::npos) {
        return Result::fail("Nhập lý do hủy hợp lệ, tối đa 500 ký tự.");
    }
    return repository_.voidReceipt(id, trimmed, actor);
}

} // namespace it3180
