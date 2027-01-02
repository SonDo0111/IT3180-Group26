#pragma once

#include "core/auth_interface.hpp"

#include <vector>

namespace it3180 {

bool validRequestId(std::string_view id);

struct Invoice {
    std::int64_t id{};
    std::string apartment_code;
    std::string period;
    std::string due_date;
    std::string area_m2;
    int occupied_days{};
    int period_days{};
    std::int64_t total_vnd{};
    std::int64_t paid_vnd{};
    std::int64_t credit_vnd{};
    std::int64_t outstanding_vnd{};
    std::string status;
};

struct InvoiceLine {
    std::string fee_name;
    std::string calculation;
    std::int64_t unit_price_vnd{};
    std::int64_t amount_vnd{};
};

struct InvoiceDetail {
    Invoice invoice;
    std::vector<InvoiceLine> lines;
};

struct InvoiceGeneration {
    std::int64_t created{};
    std::int64_t existing{};
};

struct Receipt {
    std::int64_t id{};
    std::int64_t invoice_id{};
    std::string apartment_code;
    std::string head_name;
    std::string period;
    std::int64_t amount_vnd{};
    std::int64_t applied_vnd{};
    std::int64_t excess_vnd{};
    std::string recorded_by;
    std::string recorded_at;
    std::string voided_by;
    std::string voided_at;
    std::string void_reason;
};

struct ReceiptDetail {
    Receipt receipt;
    std::vector<InvoiceLine> lines;
};

struct PaymentRequest {
    std::int64_t amount_vnd{};
    bool confirm_excess{};
    std::string request_id;
};

struct PaymentOutcome {
    std::int64_t receipt_id{};
    std::int64_t excess_vnd{};
};

class InvoiceRepository {
public:
    virtual ~InvoiceRepository() = default;
    virtual Result generate(std::string_view period, std::string_view actor,
                            InvoiceGeneration& stats) = 0;
    virtual std::vector<Invoice> list(std::string_view period) const = 0;
    virtual std::optional<InvoiceDetail> find(std::int64_t id) const = 0;
    virtual Result recordPayment(std::int64_t id, const PaymentRequest& payment,
                                 std::string_view actor, PaymentOutcome& outcome) = 0;
    virtual std::optional<std::vector<Receipt>> listReceipts(std::int64_t invoice_id) const = 0;
    virtual std::optional<std::vector<Receipt>>
    householdReceipts(std::string_view apartment) const = 0;
    virtual std::optional<ReceiptDetail> findReceipt(std::int64_t id) const = 0;
    virtual Result voidReceipt(std::int64_t id, std::string_view reason,
                               std::string_view actor) = 0;
};

class InvoiceService {
public:
    InvoiceService(ISessionAuthorizer& auth, InvoiceRepository& repository)
        : auth_(auth), repository_(repository)
    {
    }

    Result generate(std::string_view token, std::string_view period, InvoiceGeneration& stats);
    Result list(std::string_view token, std::string_view period, std::vector<Invoice>& invoices);
    Result find(std::string_view token, std::int64_t id, InvoiceDetail& detail);
    Result recordPayment(std::string_view token, std::int64_t id, const PaymentRequest& payment,
                         PaymentOutcome& outcome);
    Result listReceipts(std::string_view token, std::int64_t invoice_id,
                        std::vector<Receipt>& receipts);
    Result householdReceipts(std::string_view token, std::string_view apartment,
                             std::vector<Receipt>& receipts);
    Result findReceipt(std::string_view token, std::int64_t id, ReceiptDetail& detail);
    Result voidReceipt(std::string_view token, std::int64_t id, std::string_view reason);
    Result authorizeWrite(std::string_view token);

private:
    Result paymentActor(std::string_view token, std::string& actor);
    Result authorizeRead(std::string_view token);

    ISessionAuthorizer& auth_;
    InvoiceRepository& repository_;
};

} // namespace it3180
