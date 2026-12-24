#pragma once

#include "modules/report/residency_report.hpp"

namespace it3180 {

class PgResidencyReportRepository final : public IResidencyReportRepository {
public:
    explicit PgResidencyReportRepository(std::string url) : url_(std::move(url)) {}
    ResidencyReport read(const ReportPeriod& period) const override;

private:
    std::string url_;
};

} // namespace it3180
