#pragma once

#include "modules/report/financial_report.hpp"
#include "modules/report/xlsx.hpp"

namespace it3180 {

struct ResidencyEntry {
    std::uint64_t resident_id{};
    std::string apartment;
    std::string name;
    std::string status;
};

struct ResidencyChange {
    std::uint64_t resident_id{};
    std::string apartment;
    std::string name;
    std::string type;
    std::string start;
    std::string end;
};

struct ResidencyReport {
    std::int64_t households{};
    std::vector<ResidencyEntry> residents;
    std::vector<ResidencyChange> changes;
    std::int64_t temporaryResidents(std::string_view type) const;
    std::vector<SpreadsheetRow> spreadsheet(std::string_view period) const;
};

class IResidencyReportRepository {
public:
    virtual ~IResidencyReportRepository() = default;
    virtual ResidencyReport read(const ReportPeriod& period) const = 0;
};

class ResidencyReportService {
public:
    ResidencyReportService(ISessionAuthorizer& auth, const IResidencyReportRepository& repository)
        : auth_(auth), repository_(repository) {}
    Result read(std::string_view token, std::string_view period, ResidencyReport& data) const;

private:
    ISessionAuthorizer& auth_;
    const IResidencyReportRepository& repository_;
};

std::string_view residencyLabel(std::string_view code);

} // namespace it3180
