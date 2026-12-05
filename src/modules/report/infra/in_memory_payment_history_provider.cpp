#include "modules/report/infra/in_memory_payment_history_provider.hpp"

#include <utility>

namespace it3180 {

void InMemoryPaymentHistoryProvider::addPaymentRecord(PaymentHistoryRecord record)
{
    records_.push_back(std::move(record));
}

std::vector<PaymentHistoryRecord>
InMemoryPaymentHistoryProvider::findPaymentsByApartment(std::string_view apartment_code) const
{
    std::vector<PaymentHistoryRecord> result;
    for (const PaymentHistoryRecord& rec : records_) {
        if (rec.apartment_code == apartment_code) {
            result.push_back(rec);
        }
    }
    return result;
}

} // namespace it3180
