#include "modules/report/api/financial_report_routes.hpp"

#include <iomanip>
#include <sstream>

namespace it3180 {
namespace {

enum class Output { summary, revenue, debts, csv };

crow::json::wvalue revenueJson(const FinancialReport& report)
{
    crow::json::wvalue::list rows;
    for (const auto& fee : report.revenue) {
        crow::json::wvalue row;
        row["fee_name"] = fee.fee_name;
        row["due_vnd"] = fee.due_vnd;
        row["collected_vnd"] = fee.collected_vnd;
        rows.push_back(std::move(row));
    }
    return crow::json::wvalue(std::move(rows));
}

crow::json::wvalue debtsJson(const FinancialReport& report)
{
    crow::json::wvalue::list rows;
    for (const auto& debt : report.debts) {
        crow::json::wvalue row;
        row["apartment_code"] = debt.apartment_code;
        row["head_name"] = debt.head_name;
        row["period"] = debt.period;
        row["due_date"] = debt.due_date;
        row["outstanding_vnd"] = debt.outstanding_vnd;
        row["overdue_days"] = debt.overdue_days;
        row["status"] = debt.status;
        rows.push_back(std::move(row));
    }
    return crow::json::wvalue(std::move(rows));
}

void csvText(std::ostream& out, std::string_view value)
{
    out << '"';
    const auto first = value.find_first_not_of(' ');
    // Ngăn tên hộ hoặc tên khoản thu được hiểu là công thức khi mở CSV bằng bảng tính.
    if (first != std::string_view::npos && std::string_view{"=+-@\t\r\n"}.find(value[first]) !=
        std::string_view::npos) {
        out << '\'';
    }
    for (const char ch : value) {
        if (ch == '"') {
            out << '"';
        }
        out << ch;
    }
    out << '"';
}

std::string reportCsv(const FinancialReport& report, std::string_view period)
{
    std::ostringstream out;
    out << "\xef\xbb\xbfKỳ thu,";
    csvText(out, period);
    out << "\r\nTổng phải thu," << report.due_vnd << "\r\nTổng đã thu," << report.collected_vnd
        << "\r\nTỷ lệ thu (%)," << std::fixed << std::setprecision(2) << report.collectionRate()
        << "\r\n\r\nKhoản thu,Phải thu (đồng),Đã thu (đồng)\r\n";
    for (const auto& fee : report.revenue) {
        csvText(out, fee.fee_name);
        out << ',' << fee.due_vnd << ',' << fee.collected_vnd << "\r\n";
    }
    out << "\r\nCăn hộ,Chủ hộ,Kỳ thu,Hạn nộp,Còn nợ (đồng),Trạng thái,Số ngày quá hạn\r\n";
    for (const auto& debt : report.debts) {
        csvText(out, debt.apartment_code);
        out << ',';
        csvText(out, debt.head_name);
        out << ',' << debt.period << ',' << debt.due_date << ',' << debt.outstanding_vnd << ',';
        const auto status = debt.status == "PARTIAL" ? "Nộp một phần" : "Chưa nộp";
        csvText(out, debt.overdue_days > 0 ? std::string{status} + " · Quá hạn" : status);
        out << ',' << debt.overdue_days << "\r\n";
    }
    return out.str();
}

crow::response jsonResponse(const Result& result, crow::json::wvalue data = {})
{
    crow::json::wvalue body;
    body["success"] = result.success;
    body["message"] = result.message;
    if (result.success) {
        body["data"] = std::move(data);
    }
    crow::response response(errorCodeToHttpStatus(result.code), body.dump());
    response.set_header("Content-Type", "application/json; charset=utf-8");
    response.set_header("Cache-Control", "no-store");
    return response;
}

} // namespace

void registerFinancialReportRoutes(crow::SimpleApp& app, FinancialReportService& service,
                                   std::string (*sessionToken)(const crow::request&))
{
    const auto route = [&service, sessionToken](Output output) {
        return [&service, sessionToken, output](const crow::request& request) {
            try {
                const auto* value = request.url_params.get("period");
                const std::string_view period = value ? value : "";
                FinancialReport report;
                const auto result = service.read(sessionToken(request), period, report);
                if (!result.success) {
                    return jsonResponse(result);
                }
                if (output == Output::csv) {
                    crow::response response(200, reportCsv(report, period));
                    response.set_header("Content-Type", "text/csv; charset=utf-8");
                    response.set_header("Content-Disposition", "attachment; filename=bluemoon-report.csv");
                    response.set_header("Cache-Control", "no-store");
                    return response;
                }
                crow::json::wvalue data;
                data["period"] = std::string{period};
                if (output != Output::debts) {
                    data["due_vnd"] = report.due_vnd;
                    data["collected_vnd"] = report.collected_vnd;
                    data["collection_rate"] = report.collectionRate();
                    data["revenue"] = revenueJson(report);
                }
                if (output != Output::revenue) {
                    data["debts"] = debtsJson(report);
                }
                if (output == Output::summary) {
                    // Giao diện tải đúng bản CSV của số liệu đang hiển thị dù dữ liệu thay đổi sau đó.
                    data["csv"] = reportCsv(report, period);
                }
                return jsonResponse(result, std::move(data));
            }
            catch (const std::exception&) {
                return jsonResponse(Result::fail("Không thể đọc báo cáo thu phí.", ErrorCode::kInternalError));
            }
        };
    };
    CROW_ROUTE(app, "/api/reports/revenue")(route(Output::revenue));
    CROW_ROUTE(app, "/api/reports/debts")(route(Output::debts));
    CROW_ROUTE(app, "/api/reports/export")(route(Output::csv));
    CROW_ROUTE(app, "/api/reports/summary")(route(Output::summary));
}

} // namespace it3180
