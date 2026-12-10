#include "modules/payment/api/invoice_routes.hpp"

namespace it3180 {
namespace {

crow::response respond(const Result& result, std::optional<crow::json::wvalue> data = std::nullopt)
{
    crow::json::wvalue body;
    body["success"] = result.success;
    body["message"] = result.message;
    if (data) {
        body["data"] = std::move(*data);
    }
    crow::response response(errorCodeToHttpStatus(result.code), body.dump());
    response.set_header("Content-Type", "application/json; charset=utf-8");
    response.set_header("Cache-Control", "no-store");
    return response;
}

template<typename Action>
crow::response handle(Action action)
{
    try {
        return action();
    }
    catch (const std::exception&) {
        return respond(Result::fail("Không thể xử lý thông báo phí.", ErrorCode::kInternalError));
    }
}

crow::json::wvalue invoiceJson(const Invoice& invoice)
{
    crow::json::wvalue row;
    row["id"] = invoice.id;
    row["apartment_code"] = invoice.apartment_code;
    row["period"] = invoice.period;
    row["due_date"] = invoice.due_date;
    row["area_m2"] = invoice.area_m2;
    row["occupied_days"] = invoice.occupied_days;
    row["period_days"] = invoice.period_days;
    row["total_vnd"] = invoice.total_vnd;
    row["status"] = "UNPAID";
    return row;
}

} // namespace

void registerInvoiceRoutes(crow::SimpleApp& app, InvoiceService& service,
                           std::string (*sessionToken)(const crow::request&))
{
    CROW_ROUTE(app, "/api/invoices/generate").methods(crow::HTTPMethod::POST)(
        [&service, sessionToken](const crow::request& request) {
            return handle([&] {
                if (request.body.size() > 1024 ||
                    !request.get_header_value("Content-Type").starts_with("application/json")) {
                    return respond(Result::fail("Yêu cầu lập thông báo phí không hợp lệ."));
                }
                const auto body = crow::json::load(request.body);
                if (!body || body.t() != crow::json::type::Object || !body.has("period") ||
                    body["period"].t() != crow::json::type::String) {
                    return respond(Result::fail("Vui lòng chọn kỳ thu."));
                }
                InvoiceGeneration stats;
                const auto result = service.generate(sessionToken(request),
                                                      std::string(body["period"].s()), stats);
                if (!result.success) {
                    return respond(result);
                }
                crow::json::wvalue data;
                data["created"] = stats.created;
                data["existing"] = stats.existing;
                return respond(result, std::move(data));
            });
        });

    CROW_ROUTE(app, "/api/invoices")([&service, sessionToken](const crow::request& request) {
        return handle([&] {
            const auto* value = request.url_params.get("period");
            const std::string_view period = value ? value : "";
            std::vector<Invoice> invoices;
            const auto result = service.list(sessionToken(request), period, invoices);
            if (!result.success) {
                return respond(result);
            }
            crow::json::wvalue::list rows;
            for (const auto& invoice : invoices) {
                rows.push_back(invoiceJson(invoice));
            }
            return respond(result, crow::json::wvalue(std::move(rows)));
        });
    });

    CROW_ROUTE(app, "/api/invoices/<int>")(
        [&service, sessionToken](const crow::request& request, std::int64_t id) {
            return handle([&] {
                InvoiceDetail detail;
                const auto result = service.find(sessionToken(request), id, detail);
                if (!result.success) {
                    return respond(result);
                }
                auto data = invoiceJson(detail.invoice);
                crow::json::wvalue::list lines;
                for (const auto& line : detail.lines) {
                    crow::json::wvalue row;
                    row["fee_name"] = line.fee_name;
                    row["calculation"] = line.calculation;
                    row["unit_price_vnd"] = line.unit_price_vnd;
                    row["amount_vnd"] = line.amount_vnd;
                    lines.push_back(std::move(row));
                }
                data["lines"] = crow::json::wvalue(std::move(lines));
                return respond(result, std::move(data));
            });
        });
}

} // namespace it3180
