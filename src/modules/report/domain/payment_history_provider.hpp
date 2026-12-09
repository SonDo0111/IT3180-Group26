#pragma once

#include "modules/report/domain/report_entities.hpp"

#include <string_view>
#include <vector>

namespace it3180 {

class IPaymentHistoryProvider {
public:
    virtual ~IPaymentHistoryProvider() = default;

    virtual std::vector<PaymentHistoryRecord>
    findPaymentsByApartment(std::string_view apartment_code) const = 0;
};

} // namespace it3180
