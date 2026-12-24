#pragma once

#include "modules/payment/payment.hpp"

namespace it3180 {

class PgInvoiceRepository final : public InvoiceRepository {
public:
    explicit PgInvoiceRepository(std::string connection_string)
        : connection_string_(std::move(connection_string)) {}

    Result generate(std::string_view period, std::string_view actor,
                    InvoiceGeneration& stats) override;
    std::vector<Invoice> list(std::string_view period) const override;
    std::optional<InvoiceDetail> find(std::int64_t id) const override;
    Result recordPayment(std::int64_t id, const PaymentRequest& payment,
                         std::string_view actor, PaymentOutcome& outcome) override;
    std::optional<std::vector<Receipt>> listReceipts(std::int64_t invoice_id) const override;
    std::optional<std::vector<Receipt>> householdReceipts(std::string_view apartment) const override;
    std::optional<ReceiptDetail> findReceipt(std::int64_t id) const override;
    Result voidReceipt(std::int64_t id, std::string_view reason, std::string_view actor) override;

private:
    std::string connection_string_;
};

} // namespace it3180
