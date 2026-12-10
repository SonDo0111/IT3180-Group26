#pragma once

#include "modules/report/financial_report.hpp"

namespace it3180 {

class PgFinancialReportRepository final : public IFinancialReportRepository {
public:
    explicit PgFinancialReportRepository(std::string connection_string)
        : connection_string_(std::move(connection_string)) {}

    FinancialReport read(const ReportPeriod& period) const override;

private:
    std::string connection_string_;
};

} // namespace it3180
