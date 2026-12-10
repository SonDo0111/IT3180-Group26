#include "modules/report/api/residency_report_routes.hpp"

namespace it3180 {
namespace {

using Json = crow::json::wvalue;

crow::response reportJson(const Result& result, Json data = {})
{
    Json body;
    body["success"] = result.success;
    body["message"] = result.message;
    if (result.success) body["data"] = std::move(data);
    crow::response response(errorCodeToHttpStatus(result.code), body.dump());
    response.set_header("Content-Type","application/json; charset=utf-8");
    response.set_header("Cache-Control","no-store");
    return response;
}

} // namespace

void registerResidencyReportRoutes(crow::SimpleApp& app, const ResidencyReportService& service,
                                   std::string (*sessionToken)(const crow::request&))
{
    auto handler = [&service,sessionToken](bool download) {
        return [&service,sessionToken,download](const crow::request& request) {
            try {
                const auto* query = request.url_params.get("period");
                const std::string_view period = query ? query : "";
                ResidencyReport report;
                const auto result = service.read(sessionToken(request),period,report);
                if (!result.success) return reportJson(result);
                const bool empty = report.households == 0 && report.residents.empty() && report.changes.empty();
                if (download) {
                    if (empty) return reportJson(Result::fail(result.message,ErrorCode::kNotFound));
                    crow::response response(200,makeSpreadsheet(report.spreadsheet(period)));
                    response.set_header("Content-Type","application/vnd.openxmlformats-officedocument.spreadsheetml.sheet");
                    response.set_header("Content-Disposition","attachment; filename=thong-ke-nhan-khau.xlsx");
                    response.set_header("Cache-Control","no-store");
                    return response;
                }
                Json data;
                data["households"] = report.households;
                data["resident_count"] = report.residents.size();
                data["temporary_stay_count"] = report.temporaryResidents("TEMPORARY_STAY");
                data["temporary_absence_count"] = report.temporaryResidents("TEMPORARY_ABSENCE");
                data["empty"] = empty;
                Json::list residents, changes;
                for (const auto& entry : report.residents) {
                    Json row;
                    row["apartment_code"] = entry.apartment;
                    row["full_name"] = entry.name;
                    row["status"] = std::string{residencyLabel(entry.status)};
                    residents.push_back(std::move(row));
                }
                for (const auto& change : report.changes) {
                    Json row;
                    row["apartment_code"] = change.apartment;
                    row["full_name"] = change.name;
                    row["type"] = std::string{residencyLabel(change.type)};
                    row["start_date"] = change.start;
                    row["end_date"] = change.end;
                    changes.push_back(std::move(row));
                }
                data["residents"] = Json(std::move(residents));
                data["changes"] = Json(std::move(changes));
                return reportJson(result,std::move(data));
            } catch (const std::exception&) {
                return reportJson(Result::fail("Không thể đọc báo cáo nhân khẩu.",ErrorCode::kInternalError));
            }
        };
    };
    CROW_ROUTE(app,"/api/reports/residency")(handler(false));
    CROW_ROUTE(app,"/api/reports/residency/export")(handler(true));
}

} // namespace it3180
