#pragma once

#include "modules/payment/payment.hpp"
#include "modules/report/domain/payment_history_provider.hpp"

namespace it3180 {

class InvoicePaymentHistoryProvider final : public IPaymentHistoryProvider {
public:
    explicit InvoicePaymentHistoryProvider(const InvoiceRepository& invoices) : invoices_(invoices) {}

    std::vector<PaymentHistoryRecord> findPaymentsByApartment(std::string_view apartment) const override
    {
        std::vector<PaymentHistoryRecord> records;
        const auto receipts = invoices_.householdReceipts(apartment);
        if (receipts) {
            for (const auto& receipt : *receipts) {
                records.push_back({std::to_string(receipt.id),std::to_string(receipt.invoice_id),
                    receipt.apartment_code,receipt.period,receipt.amount_vnd,receipt.recorded_at,
                    "",receipt.voided_at.empty() ? "ACTIVE" : "VOIDED"});
            }
        }
        return records;
    }

private:
    const InvoiceRepository& invoices_;
};

} // namespace it3180
