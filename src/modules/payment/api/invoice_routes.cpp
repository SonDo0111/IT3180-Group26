#include "modules/payment/api/invoice_routes.hpp"

#include <limits>

namespace it3180 {
namespace {

crow::response respond(const Result& result, std::optional<crow::json::wvalue> data = std::nullopt,
                       int success_status = 200)
{
    crow::json::wvalue body;
    body["success"] = result.success;
    body["message"] = result.message;
    if (data) {
        body["data"] = std::move(*data);
    }
    crow::response response(errorCodeToHttpStatus(result.code, success_status), body.dump());
    response.set_header("Content-Type", "application/json; charset=utf-8");
    response.set_header("Cache-Control", "no-store");
    return response;
}

template <typename Action> crow::response handle(Action action)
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
    row["paid_vnd"] = invoice.paid_vnd;
    row["credit_vnd"] = invoice.credit_vnd;
    row["outstanding_vnd"] = invoice.outstanding_vnd;
    row["status"] = invoice.status;
    return row;
}

crow::json::wvalue linesJson(const std::vector<InvoiceLine>& source)
{
    crow::json::wvalue::list lines;
    for (const auto& line : source) {
        crow::json::wvalue row;
        row["fee_name"] = line.fee_name;
        row["calculation"] = line.calculation;
        row["unit_price_vnd"] = line.unit_price_vnd;
        row["amount_vnd"] = line.amount_vnd;
        lines.push_back(std::move(row));
    }
    return crow::json::wvalue(std::move(lines));
}

crow::json::wvalue receiptJson(const Receipt& receipt)
{
    crow::json::wvalue row;
    row["id"] = receipt.id;
    row["invoice_id"] = receipt.invoice_id;
    row["apartment_code"] = receipt.apartment_code;
    row["head_name"] = receipt.head_name;
    row["period"] = receipt.period;
    row["amount_vnd"] = receipt.amount_vnd;
    row["applied_vnd"] = receipt.applied_vnd;
    row["excess_vnd"] = receipt.excess_vnd;
    row["recorded_by"] = receipt.recorded_by;
    row["recorded_at"] = receipt.recorded_at;
    row["voided_by"] = receipt.voided_by;
    row["voided_at"] = receipt.voided_at;
    row["void_reason"] = receipt.void_reason;
    row["status"] = receipt.voided_at.empty() ? "ACTIVE" : "VOIDED";
    return row;
}

crow::json::wvalue receiptsJson(const std::vector<Receipt>& receipts)
{
    crow::json::wvalue::list rows;
    for (const auto& receipt : receipts) {
        rows.push_back(receiptJson(receipt));
    }
    return crow::json::wvalue(std::move(rows));
}

crow::json::rvalue readObject(const crow::request& request)
{
    if (request.body.size() > 4096 ||
        !request.get_header_value("Content-Type").starts_with("application/json")) {
        return {};
    }
    auto body = crow::json::load(request.body);
    if (!body || body.t() != crow::json::type::Object) {
        return {};
    }
    return body;
}

std::optional<PaymentRequest> readPayment(const crow::json::rvalue& body)
{
    if (!body || !body.has("amount_vnd") || !body.has("request_id") ||
        body["request_id"].t() != crow::json::type::String ||
        body["amount_vnd"].t() != crow::json::type::Number ||
        body["amount_vnd"].nt() != crow::json::num_type::Unsigned_integer) {
        return std::nullopt;
    }
    bool confirm = false;
    if (body.has("confirm_excess")) {
        const auto type = body["confirm_excess"].t();
        if (type != crow::json::type::True && type != crow::json::type::False) {
            return std::nullopt;
        }
        confirm = type == crow::json::type::True;
    }
    try {
        const auto amount = body["amount_vnd"].u();
        if (amount > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
            return std::nullopt;
        }
        return PaymentRequest{static_cast<std::int64_t>(amount), confirm,
                              std::string(body["request_id"].s())};
    }
    catch (const std::exception&) {
        return std::nullopt;
    }
}

} // namespace

void registerInvoiceRoutes(crow::SimpleApp& app, InvoiceService& service,
                           std::string (*sessionToken)(const crow::request&))
{
    CROW_ROUTE(app, "/api/invoices/generate")
        .methods(crow::HTTPMethod::POST)([&service, sessionToken](const crow::request& request) {
            return handle([&] {
                const auto token = sessionToken(request);
                if (request.body.size() > 1024 ||
                    !request.get_header_value("Content-Type").starts_with("application/json")) {
                    const auto access = service.authorizeWrite(token);
                    if (!access.success) {
                        return respond(access);
                    }
                    return respond(Result::fail("Yêu cầu lập thông báo phí không hợp lệ."));
                }
                const auto body = crow::json::load(request.body);
                if (!body || body.t() != crow::json::type::Object || !body.has("period") ||
                    body["period"].t() != crow::json::type::String) {
                    const auto access = service.authorizeWrite(token);
                    if (!access.success) {
                        return respond(access);
                    }
                    return respond(Result::fail("Vui lòng chọn kỳ thu."));
                }
                InvoiceGeneration stats;
                const auto result = service.generate(token, std::string(body["period"].s()), stats);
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
                data["lines"] = linesJson(detail.lines);
                return respond(result, std::move(data));
            });
        });

    CROW_ROUTE(app, "/api/invoices/<int>/payments")
        .methods(crow::HTTPMethod::POST)([&service, sessionToken](const crow::request& request,
                                                                  std::int64_t id) {
            return handle([&] {
                const auto token = sessionToken(request);
                const auto payment = readPayment(readObject(request));
                if (!payment) {
                    const auto access = service.authorizeWrite(token);
                    if (!access.success) {
                        return respond(access);
                    }
                    return respond(Result::fail("Nhập số tiền nguyên dương và mã yêu cầu hợp lệ."));
                }
                PaymentOutcome outcome;
                const auto result = service.recordPayment(token, id, *payment, outcome);
                if (!result.success && outcome.excess_vnd == 0) {
                    return respond(result);
                }
                crow::json::wvalue data;
                data["excess_vnd"] = outcome.excess_vnd;
                if (result.success) {
                    data["receipt_id"] = outcome.receipt_id;
                }
                return respond(result, std::move(data), 201);
            });
        });

    CROW_ROUTE(app, "/api/invoices/<int>/payments")(
        [&service, sessionToken](const crow::request& request, std::int64_t id) {
            return handle([&] {
                std::vector<Receipt> receipts;
                const auto result = service.listReceipts(sessionToken(request), id, receipts);
                return result.success ? respond(result, receiptsJson(receipts)) : respond(result);
            });
        });

    CROW_ROUTE(app, "/api/households/<string>/payments")(
        [&service, sessionToken](const crow::request& request, const std::string& apartment) {
            return handle([&] {
                std::vector<Receipt> receipts;
                const auto result =
                    service.householdReceipts(sessionToken(request), apartment, receipts);
                return result.success ? respond(result, receiptsJson(receipts)) : respond(result);
            });
        });

    CROW_ROUTE(app, "/api/receipts/<int>")(
        [&service, sessionToken](const crow::request& request, std::int64_t id) {
            return handle([&] {
                ReceiptDetail detail;
                const auto result = service.findReceipt(sessionToken(request), id, detail);
                if (!result.success) {
                    return respond(result);
                }
                auto data = receiptJson(detail.receipt);
                data["lines"] = linesJson(detail.lines);
                return respond(result, std::move(data));
            });
        });

    CROW_ROUTE(app, "/api/receipts/<int>/void")
        .methods(crow::HTTPMethod::POST)(
            [&service, sessionToken](const crow::request& request, std::int64_t id) {
                return handle([&] {
                    const auto token = sessionToken(request);
                    const auto body = readObject(request);
                    if (!body || !body.has("reason") ||
                        body["reason"].t() != crow::json::type::String) {
                        const auto access = service.authorizeWrite(token);
                        if (!access.success) {
                            return respond(access);
                        }
                        return respond(Result::fail("Nhập lý do hủy biên lai."));
                    }
                    return respond(service.voidReceipt(token, id, std::string(body["reason"].s())));
                });
            });
}

} // namespace it3180
