#include "modules/report/financial_report.hpp"

#include <cstdio>

namespace it3180 {
namespace {

std::string isoStart(std::chrono::year_month month)
{
    char value[16]{};
    std::snprintf(value, sizeof(value), "%04d-%02u-01", int(month.year()), unsigned(month.month()));
    return value;
}

} // namespace

std::optional<ReportPeriod> parseReportPeriod(std::string_view period)
{
    if (period.size() < 4 || !isAllDigits(period.substr(0, 4))) {
        return std::nullopt;
    }
    const auto year_date = parseIsoDate(std::string{period.substr(0, 4)} + "-01-01");
    if (!year_date || year_date->year < 1 || year_date->year > 9998) {
        return std::nullopt;
    }
    unsigned int month = 1;
    int months = 12;
    if (period.size() == 7 && period.substr(4, 2) == "-Q" && period[6] >= '1' && period[6] <= '4') {
        month += 3U * static_cast<unsigned int>(period[6] - '1');
        months = 3;
    }
    else if (period.size() == 7) {
        const auto date = parseIsoDate(std::string{period} + "-01");
        if (!date) {
            return std::nullopt;
        }
        month = static_cast<unsigned int>(date->month);
        months = 1;
    }
    else if (period.size() != 4) {
        return std::nullopt;
    }
    const auto start = std::chrono::year{year_date->year} / std::chrono::month{month};
    return ReportPeriod{isoStart(start), isoStart(start + std::chrono::months{months})};
}

double FinancialReport::collectionRate() const
{
    return due_vnd > 0 ? 100.0 * static_cast<double>(collected_vnd) / static_cast<double>(due_vnd) : 0.0;
}

Result FinancialReportService::read(std::string_view token, std::string_view period,
                                    FinancialReport& data) const
{
    const auto access = auth_.authorizeAction(token, Permission::ViewReport,
                                              std::chrono::system_clock::now());
    if (!access.success) {
        return access;
    }
    const auto range = parseReportPeriod(period);
    if (!range) {
        return Result::fail("Chọn kỳ theo dạng YYYY-MM, YYYY-Q1 đến YYYY-Q4, hoặc YYYY.");
    }
    data = repository_.read(*range);
    return Result::ok();
}

} // namespace it3180
