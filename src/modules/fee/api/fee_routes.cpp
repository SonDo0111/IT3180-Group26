#include "modules/fee/api/fee_routes.hpp"

#include <limits>

namespace it3180 {
namespace {

crow::response respond(const Result& result, int success_status = 200,
                       std::optional<crow::json::wvalue> data = std::nullopt)
{
    crow::json::wvalue body;
    body["success"] = result.success;
    body["message"] = result.message;
    if (data) {
        body["data"] = std::move(*data);
    }
    crow::response response(result.success ? success_status : errorCodeToHttpStatus(result.code),
                            body.dump());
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
        return respond(
            Result::fail("Không thể xử lý danh mục khoản thu.", ErrorCode::kInternalError));
    }
}

crow::json::rvalue readBody(const crow::request& request)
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

std::optional<std::int64_t> readPrice(const crow::json::rvalue& body)
{
    if (!body || !body.has("unit_price_vnd")) {
        return std::nullopt;
    }
    const auto& price = body["unit_price_vnd"];
    if (price.t() != crow::json::type::Number ||
        price.nt() != crow::json::num_type::Unsigned_integer) {
        return std::nullopt;
    }
    try {
        const auto value = price.u();
        if (value > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
            return std::nullopt;
        }
        return static_cast<std::int64_t>(value);
    }
    catch (const std::exception&) {
        return std::nullopt;
    }
}

std::string textField(const crow::json::rvalue& body, const char* field)
{
    return body.has(field) && body[field].t() == crow::json::type::String
               ? std::string(body[field].s())
               : std::string{};
}

crow::json::wvalue toJson(const FeeItem& item)
{
    crow::json::wvalue row;
    row["id"] = item.id;
    row["name"] = item.details.name;
    row["kind"] = item.kind;
    row["category"] = item.details.category;
    row["cycle"] = item.details.cycle;
    row["calculation"] = item.details.calculation;
    row["unit_price_vnd"] = item.details.unit_price_vnd;
    row["active"] = item.active;
    return row;
}

} // namespace

void registerFeeRoutes(crow::SimpleApp& app, FeeService& service,
                       std::string (*sessionToken)(const crow::request&))
{
    CROW_ROUTE(app, "/api/fees")
        .methods(crow::HTTPMethod::GET)([&service, sessionToken](const crow::request& request) {
            return handle([&] {
                std::vector<FeeItem> items;
                const auto result = service.list(sessionToken(request), items);
                if (!result.success) {
                    return respond(result);
                }
                crow::json::wvalue::list rows;
                for (const auto& item : items) {
                    rows.push_back(toJson(item));
                }
                return respond(result, 200, crow::json::wvalue(std::move(rows)));
            });
        });

    CROW_ROUTE(app, "/api/fees")
        .methods(crow::HTTPMethod::POST)([&service, sessionToken](const crow::request& request) {
            return handle([&] {
                const auto token = sessionToken(request);
                const auto body = readBody(request);
                const auto price = readPrice(body);
                if (!price) {
                    const auto access = service.authorize(token);
                    if (!access.success) {
                        return respond(access);
                    }
                    return respond(Result::fail("Đơn giá phải là số nguyên dương."));
                }
                return respond(
                    service.create(token, {textField(body, "name"), textField(body, "category"),
                                           textField(body, "cycle"), textField(body, "calculation"),
                                           *price}),
                    201);
            });
        });

    CROW_ROUTE(app, "/api/fees/<int>")
        .methods(crow::HTTPMethod::PUT)(
            [&service, sessionToken](const crow::request& request, std::int64_t id) {
                return handle([&] {
                    const auto token = sessionToken(request);
                    const auto price = readPrice(readBody(request));
                    if (!price) {
                        const auto access = service.authorize(token);
                        if (!access.success) {
                            return respond(access);
                        }
                        return respond(Result::fail("Đơn giá phải là số nguyên dương."));
                    }
                    return respond(service.changePrice(token, id, *price));
                });
            });

    CROW_ROUTE(app, "/api/fees/<int>/status")
        .methods(crow::HTTPMethod::PATCH)([&service, sessionToken](const crow::request& request,
                                                                   std::int64_t id) {
            return handle([&] {
                const auto token = sessionToken(request);
                const auto body = readBody(request);
                if (!body || !body.has("active")) {
                    const auto access = service.authorize(token);
                    if (!access.success) {
                        return respond(access);
                    }
                    return respond(Result::fail("Thiếu trạng thái khoản thu."));
                }
                const auto state = body["active"].t();
                if (state != crow::json::type::True && state != crow::json::type::False) {
                    const auto access = service.authorize(token);
                    if (!access.success) {
                        return respond(access);
                    }
                    return respond(Result::fail("Trạng thái khoản thu phải là true hoặc false."));
                }
                return respond(service.setActive(token, id, state == crow::json::type::True));
            });
        });

    CROW_ROUTE(app, "/api/fees/<int>/history")(
        [&service, sessionToken](const crow::request& request, std::int64_t id) {
            return handle([&] {
                std::vector<FeePriceChange> history;
                const auto result = service.history(sessionToken(request), id, history);
                if (!result.success) {
                    return respond(result);
                }
                crow::json::wvalue::list rows;
                for (const auto& change : history) {
                    crow::json::wvalue row;
                    row["old_unit_price_vnd"] = change.old_price;
                    row["new_unit_price_vnd"] = change.new_price;
                    row["effective_at"] = change.effective_at;
                    row["changed_by"] = change.changed_by;
                    rows.push_back(std::move(row));
                }
                return respond(result, 200, crow::json::wvalue(std::move(rows)));
            });
        });
}

} // namespace it3180
