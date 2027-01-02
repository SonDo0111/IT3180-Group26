#include "modules/payment/api/contribution_routes.hpp"

#include "core/xlsx.hpp"

#include <limits>
#include <set>

namespace it3180 {
namespace {

using Json = crow::json::wvalue;

crow::response response(const Result& result, Json data = {}, int success_status = 200)
{
    Json body;
    body["success"] = result.success;
    body["message"] = result.message;
    if (result.success)
        body["data"] = std::move(data);
    crow::response value(errorCodeToHttpStatus(result.code, success_status), body.dump());
    value.set_header("Content-Type", "application/json; charset=utf-8");
    value.set_header("Cache-Control", "no-store");
    return value;
}

template <typename Action> crow::response handle(Action action)
{
    try {
        return action();
    }
    catch (const std::exception&) {
        return response(
            Result::fail("Không thể xử lý đóng góp tự nguyện.", ErrorCode::kInternalError));
    }
}

crow::json::rvalue readJson(const crow::request& request)
{
    if (request.body.size() > 4096 ||
        !request.get_header_value("Content-Type").starts_with("application/json"))
        return {};
    auto body = crow::json::load(request.body);
    if (!body || body.t() != crow::json::type::Object)
        return {};
    return body;
}

std::string field(const crow::json::rvalue& body, const char* name)
{
    if (body.has(name) && body[name].t() == crow::json::type::String)
        return std::string{body[name].s()};
    return {};
}

std::optional<std::int64_t> integer(const crow::json::rvalue& body, const char* name)
{
    if (!body.has(name) || body[name].t() != crow::json::type::Number ||
        body[name].nt() != crow::json::num_type::Unsigned_integer)
        return std::nullopt;
    try {
        const auto value = body[name].u();
        if (value <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
            return static_cast<std::int64_t>(value);
        }
    }
    catch (const std::out_of_range&) {
    }
    return std::nullopt;
}

std::string_view query(const crow::request& request, const char* key)
{
    const auto* value = request.url_params.get(key);
    return value ? value : "";
}

Json receiptJson(const ContributionReceipt& receipt)
{
    Json row;
    row["id"] = receipt.id;
    row["campaign_id"] = receipt.campaign_id;
    row["campaign_name"] = receipt.campaign_name;
    row["apartment_code"] = receipt.apartment;
    row["head_name"] = receipt.head_name;
    row["amount_vnd"] = receipt.amount_vnd;
    row["date"] = receipt.date;
    row["recorded_by"] = receipt.recorded_by;
    return row;
}

Json campaignJson(const ContributionCampaign& campaign)
{
    Json row;
    row["id"] = campaign.id;
    row["name"] = campaign.details.name;
    row["start_date"] = campaign.details.start_date;
    row["end_date"] = campaign.details.end_date;
    row["partner"] = campaign.details.partner;
    if (campaign.details.suggested_vnd)
        row["suggested_vnd"] = *campaign.details.suggested_vnd;
    row["open"] = campaign.open;
    row["households"] = campaign.households;
    row["total_vnd"] = campaign.total_vnd;
    row["average_vnd"] =
        campaign.households ? static_cast<double>(campaign.total_vnd) / campaign.households : 0;
    return row;
}

Json statisticsJson(const std::vector<ContributionReceipt>& receipts)
{
    Json data;
    Json::list entries;
    std::vector<SpreadsheetRow> workbook{{std::string{"STT"}, std::string{"Họ tên chủ hộ"},
                                          std::string{"Số căn hộ"}, std::string{"Số tiền (VND)"},
                                          std::string{"Ngày đóng"}}};
    std::set<std::string> households;
    std::int64_t total = 0;
    for (const auto& receipt : receipts) {
        entries.push_back(receiptJson(receipt));
        workbook.push_back({static_cast<std::int64_t>(entries.size()), receipt.head_name,
                            receipt.apartment, receipt.amount_vnd, receipt.date});
        households.insert(receipt.apartment);
        // Giữ tổng cùng kiểu dữ liệu với bảng tổng hợp PostgreSQL.
        if (receipt.amount_vnd > std::numeric_limits<std::int64_t>::max() - total) {
            throw std::overflow_error("Contribution total out of range");
        }
        total += receipt.amount_vnd;
    }
    data["receipts"] = Json(std::move(entries));
    data["households"] = households.size();
    data["total_vnd"] = total;
    data["average_vnd"] = households.empty() ? 0 : static_cast<double>(total) / households.size();
    if (!receipts.empty()) {
        // File xuất và danh sách cùng lấy từ một bản đọc, kể cả khi có khoản thu mới sau đó.
        const auto xlsx = makeSpreadsheet(workbook);
        data["xlsx_base64"] = crow::utility::base64encode(
            reinterpret_cast<const unsigned char*>(xlsx.data()), xlsx.size());
    }
    return data;
}

} // namespace

void registerContributionRoutes(crow::SimpleApp& app, ContributionService& service,
                                std::string (*sessionToken)(const crow::request&))
{
    CROW_ROUTE(app,
               "/api/contributions/campaigns")([&service, sessionToken](const crow::request& req) {
        return handle([&] {
            std::vector<ContributionCampaign> campaigns;
            const auto result =
                service.list(sessionToken(req), query(req, "from"), query(req, "to"), campaigns);
            Json::list rows;
            for (const auto& campaign : campaigns)
                rows.push_back(campaignJson(campaign));
            return response(result, Json(std::move(rows)));
        });
    });
    CROW_ROUTE(app, "/api/contributions/campaigns")
        .methods(crow::HTTPMethod::POST)([&service, sessionToken](const crow::request& req) {
            return handle([&] {
                const auto token = sessionToken(req);
                const auto body = readJson(req);
                if (!body) {
                    const auto access = service.authorizeCampaignAccess(token);
                    if (!access.success)
                        return response(access);
                    return response(Result::fail("Nội dung đợt đóng góp không hợp lệ."));
                }
                const bool has_suggested = body.has("suggested_vnd") &&
                                           body["suggested_vnd"].t() != crow::json::type::Null;
                const auto amount = integer(body, "suggested_vnd");
                if (has_suggested && !amount) {
                    const auto access = service.authorizeCampaignAccess(token);
                    if (!access.success)
                        return response(access);
                    return response(Result::fail("Mức đóng gợi ý phải là số nguyên dương."));
                }
                std::int64_t id{};
                const auto result = service.create(
                    token,
                    {field(body, "name"), field(body, "start_date"), field(body, "end_date"),
                     has_suggested ? amount : std::nullopt, field(body, "partner")},
                    id);
                Json data;
                data["id"] = id;
                return response(result, std::move(data), 201);
            });
        });
    CROW_ROUTE(app, "/api/contributions/campaigns/<int>/state")
        .methods(crow::HTTPMethod::PUT)(
            [&service, sessionToken](const crow::request& req, std::int64_t id) {
                return handle([&] {
                    const auto token = sessionToken(req);
                    const auto body = readJson(req);
                    if (!body || !body.has("open") ||
                        (body["open"].t() != crow::json::type::True &&
                         body["open"].t() != crow::json::type::False)) {
                        const auto access = service.authorizeCampaignAccess(token);
                        if (!access.success)
                            return response(access);
                        return response(Result::fail("Trạng thái đợt không hợp lệ."));
                    }
                    return response(service.setOpen(token, id, body["open"].b()));
                });
            });
    CROW_ROUTE(app, "/api/contributions/campaigns/<int>")
        .methods(crow::HTTPMethod::DELETE)(
            [&service, sessionToken](const crow::request& req, std::int64_t id) {
                return handle([&] { return response(service.remove(sessionToken(req), id)); });
            });
    CROW_ROUTE(app, "/api/contributions/campaigns/<int>/receipts")
        .methods(crow::HTTPMethod::POST)([&service, sessionToken](const crow::request& req,
                                                                  std::int64_t id) {
            return handle([&] {
                const auto token = sessionToken(req);
                const auto body = readJson(req);
                if (!body) {
                    const auto access = service.authorizeCollectionAccess(token);
                    if (!access.success)
                        return response(access);
                    return response(Result::fail("Nội dung đóng góp không hợp lệ."));
                }
                const auto amount = integer(body, "amount_vnd");
                if (!amount) {
                    const auto access = service.authorizeCollectionAccess(token);
                    if (!access.success)
                        return response(access);
                    return response(Result::fail("Số tiền phải là số nguyên dương."));
                }
                ContributionReceipt receipt;
                const auto result = service.record(
                    token, id, {field(body, "apartment_code"), *amount, field(body, "request_id")},
                    receipt);
                return response(result, receiptJson(receipt), 201);
            });
        });
    CROW_ROUTE(app, "/api/contributions/campaigns/<int>/statistics")(
        [&service, sessionToken](const crow::request& req, std::int64_t id) {
            return handle([&] {
                std::vector<ContributionReceipt> rows;
                const auto result = service.receipts(sessionToken(req), id, rows);
                return response(result, result.success ? statisticsJson(rows) : Json{});
            });
        });
    CROW_ROUTE(app, "/api/contributions/receipts/<int>")(
        [&service, sessionToken](const crow::request& req, std::int64_t id) {
            return handle([&] {
                ContributionReceipt receipt;
                const auto result = service.findReceipt(sessionToken(req), id, receipt);
                return response(result, receiptJson(receipt));
            });
        });
}

} // namespace it3180
