#pragma once

#include "modules/household/domain/household_entities.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace it3180 {

struct PaymentHistoryRecord {
    std::string receipt_id{};
    std::string invoice_id{};
    std::string apartment_code{};
    std::string billing_period{};
    std::int64_t amount_paid_vnd{0};
    std::string paid_date{};
    std::string payment_method{};
    std::string status{};
};

struct HouseholdSearchQuery {
    std::string keyword{};
    std::optional<HouseholdStatus> status_filter{std::nullopt};
};

struct HouseholdDetailWithPayments {
    Household household{};
    std::vector<PaymentHistoryRecord> payment_history{};
};

} // namespace it3180
