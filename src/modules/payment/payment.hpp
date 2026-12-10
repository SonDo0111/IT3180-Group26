#pragma once

#include "core/auth_interface.hpp"

#include <vector>

namespace it3180 {

struct Invoice {
    std::int64_t id{};
    std::string apartment_code;
    std::string period;
    std::string due_date;
    std::string area_m2;
    int occupied_days{};
    int period_days{};
    std::int64_t total_vnd{};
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

class InvoiceRepository {
public:
    virtual ~InvoiceRepository() = default;
    virtual Result generate(std::string_view period, std::string_view actor,
                            InvoiceGeneration& stats) = 0;
    virtual std::vector<Invoice> list(std::string_view period) const = 0;
    virtual std::optional<InvoiceDetail> find(std::int64_t id) const = 0;
};

class InvoiceService {
public:
    InvoiceService(ISessionAuthorizer& auth, InvoiceRepository& repository)
        : auth_(auth), repository_(repository) {}

    Result generate(std::string_view token, std::string_view period, InvoiceGeneration& stats);
    Result list(std::string_view token, std::string_view period, std::vector<Invoice>& invoices);
    Result find(std::string_view token, std::int64_t id, InvoiceDetail& detail);

private:
    ISessionAuthorizer& auth_;
    InvoiceRepository& repository_;
};

} // namespace it3180
