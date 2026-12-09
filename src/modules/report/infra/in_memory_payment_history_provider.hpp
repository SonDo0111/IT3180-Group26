#pragma once

#include "modules/report/domain/payment_history_provider.hpp"

#include <string_view>
#include <vector>

namespace it3180 {

class InMemoryPaymentHistoryProvider final : public IPaymentHistoryProvider {
public:
    void addPaymentRecord(PaymentHistoryRecord record);

    std::vector<PaymentHistoryRecord>
    findPaymentsByApartment(std::string_view apartment_code) const override;

private:
    std::vector<PaymentHistoryRecord> records_{};
};

} // namespace it3180
