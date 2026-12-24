#include "modules/report/residency_report.hpp"

#include <set>

namespace it3180 {

std::string_view residencyLabel(std::string_view code)
{
    if (code == "RESIDING") return "Đang cư trú";
    if (code == "MOVED_OUT" || code == "MOVE_OUT") return "Đã chuyển đi";
    if (code == "DECEASED" || code == "DEATH") return "Đã mất";
    if (code == "TEMPORARY_STAY") return "Tạm trú";
    if (code == "TEMPORARY_ABSENCE") return "Tạm vắng";
    if (code == "SPLIT") return "Tách hộ";
    return "Khai sinh";
}

std::int64_t ResidencyReport::temporaryResidents(std::string_view type) const
{
    std::set<std::uint64_t> people;
    for (const auto& change : changes) {
        if (change.type == type) people.insert(change.resident_id);
    }
    return static_cast<std::int64_t>(people.size());
}

std::vector<SpreadsheetRow> ResidencyReport::spreadsheet(std::string_view period) const
{
    std::vector<SpreadsheetRow> rows{
        {std::string{"THỐNG KÊ NHÂN KHẨU TỔ DÂN PHỐ"}},
        {std::string{"Kỳ báo cáo"},std::string{period}},
        {std::string{"Số hộ"},households},
        {std::string{"Số nhân khẩu"},static_cast<std::int64_t>(residents.size())},
        {std::string{"Số người tạm trú"},temporaryResidents("TEMPORARY_STAY")},
        {std::string{"Số người tạm vắng"},temporaryResidents("TEMPORARY_ABSENCE")},
        {}, {std::string{"Căn hộ"},std::string{"Họ tên"},std::string{"Trạng thái"}}
    };
    for (const auto& person : residents) {
        rows.push_back({person.apartment,person.name,std::string{residencyLabel(person.status)}});
    }
    rows.push_back({});
    rows.push_back({std::string{"Căn hộ"},std::string{"Họ tên"},std::string{"Biến động"},
                    std::string{"Từ ngày"},std::string{"Đến ngày"}});
    for (const auto& event : changes) {
        rows.push_back({event.apartment,event.name,std::string{residencyLabel(event.type)},event.start,event.end});
    }
    return rows;
}

Result ResidencyReportService::read(std::string_view token, std::string_view period,
                                    ResidencyReport& data) const
{
    const auto access = auth_.authorizeAction(token, Permission::ManageResident, std::chrono::system_clock::now());
    if (!access.success) return access;
    const auto range = parseReportPeriod(period);
    if (!range) return Result::fail("Chọn kỳ theo dạng YYYY-MM, YYYY-Q1 đến YYYY-Q4, hoặc YYYY.");
    data = repository_.read(*range);
    return Result::ok(data.households || !data.residents.empty() || !data.changes.empty() ?
        "Đã tải báo cáo nhân khẩu." : "Không có dữ liệu trong kỳ đã chọn.");
}

} // namespace it3180
