#pragma once

#include "core/auth_interface.hpp"

#include <vector>

namespace it3180 {

struct ReportPeriod {
    std::string from;
    std::string until;
};
std::optional<ReportPeriod> parseReportPeriod(std::string_view period);

struct RevenueRow {
    std::string fee_name;
    std::int64_t due_vnd{};
    std::int64_t collected_vnd{};
};

struct DebtRow {
    std::string apartment_code;
    std::string head_name;
    std::string period;
    std::string due_date;
    std::int64_t outstanding_vnd{};
    int overdue_days{};
    std::string status;
};

struct FinancialReport {
    std::vector<RevenueRow> revenue;
    std::vector<DebtRow> debts;
    std::int64_t due_vnd{};
    std::int64_t collected_vnd{};

    double collectionRate() const;
};

class IFinancialReportRepository {
public:
    virtual ~IFinancialReportRepository() = default;
    virtual FinancialReport read(const ReportPeriod& period) const = 0;
};

class FinancialReportService {
public:
    FinancialReportService(ISessionAuthorizer& auth, const IFinancialReportRepository& repository)
        : auth_(auth), repository_(repository) {}

    Result read(std::string_view token, std::string_view period, FinancialReport& data) const;

private:
    ISessionAuthorizer& auth_;
    const IFinancialReportRepository& repository_;
};

} // namespace it3180
