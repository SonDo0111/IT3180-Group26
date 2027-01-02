#include "modules/household/api/household_routes.hpp"

#include "modules/household/api/household_controller.hpp"
#include "modules/household/infra/pg_household_repository.hpp"
#include "modules/report/api/report_controller.hpp"

#include <algorithm>
#include <limits>

namespace it3180 {
namespace {

using Json = crow::json::wvalue;

Json toJson(const Household& h)
{
    Json row;
    row["apartment_code"] = h.apartment_code;
    row["floor"] = h.floor;
    row["area_m2"] = h.area_m2;
    row["head_name"] = h.head_name;
    row["phone_number"] = h.phone_number;
    row["move_in_date"] = h.move_in_date;
    row["status"] = h.status == HouseholdStatus::kActive ? "ACTIVE" : "MOVED_OUT";
    row["credit_balance_vnd"] = h.credit_balance_vnd;
    if (!h.move_out_date.empty()) {
        row["move_out_date"] = h.move_out_date;
    }
    return row;
}

Json toJson(const Resident& r)
{
    Json row;
    row["resident_id"] = r.resident_id;
    row["full_name"] = r.full_name;
    row["birth_date"] = r.birth_date;
    row["gender"] = r.gender;
    row["relation_to_head"] = r.relation_to_head;
    row["cccd"] = r.cccd;
    switch (r.status) {
        case ResidentStatus::kResiding:
            row["status"] = "RESIDING";
            break;
        case ResidentStatus::kMovedOut:
            row["status"] = "MOVED_OUT";
            break;
        case ResidentStatus::kDeceased:
            row["status"] = "DECEASED";
            break;
    }
    return row;
}

Json toJson(const HouseholdChangeLog& log)
{
    Json row;
    row["changed_at"] = formatTimePoint(log.changed_at);
    row["changed_by"] = log.changed_by;
    row["summary"] = log.summary;
    row["old_area_m2"] = log.old_area_m2;
    row["new_area_m2"] = log.new_area_m2;
    return row;
}

Json toJson(const TemporaryResidencyRecord& record)
{
    Json row;
    row["type"] = record.type == TemporaryResidencyType::kTemporaryStay ? "TEMPORARY_STAY"
                                                                        : "TEMPORARY_ABSENCE";
    row["start_date"] = record.start_date;
    row["end_date"] = record.end_date;
    row["status"] = record.status == TemporaryResidencyStatus::kEnded ? "ENDED" : "ACTIVE";
    row["note"] = record.reason;
    row["recorded_by"] = record.recorded_by;
    row["permanent_address"] = record.permanent_address;
    row["destination_address"] = record.destination_address;
    return row;
}

Json toJson(const ResidentLifecycleEventRecord& record)
{
    Json row;
    switch (record.event_type) {
        case ResidentLifecycleEventType::kBirth:
            row["type"] = "BIRTH";
            break;
        case ResidentLifecycleEventType::kMoveOut:
            row["type"] = "MOVE_OUT";
            break;
        case ResidentLifecycleEventType::kDeath:
            row["type"] = "DEATH";
            break;
    }
    row["start_date"] = record.event_date;
    row["note"] = record.note;
    row["recorded_by"] = record.recorded_by;
    row["destination_address"] = record.destination_address;
    return row;
}

Json toJson(const EmptyPayload&) { return {}; }
Json toJson(Json value) { return value; }

template <typename T> Json toJson(std::vector<T> values)
{
    Json::list rows;
    for (auto& value : values)
        rows.push_back(toJson(std::move(value)));
    return Json(std::move(rows));
}

template <typename T> crow::response reply(ApiResponse<T> result)
{
    Json body;
    body["success"] = result.success;
    body["message"] = result.message;
    if (result.data) {
        body["data"] = toJson(std::move(*result.data));
    }
    crow::response response(result.status_code, body.dump());
    response.set_header("Content-Type", "application/json; charset=utf-8");
    response.set_header("Cache-Control", "no-store");
    return response;
}

crow::response error(int status, std::string_view message)
{
    return reply(ApiResponse<EmptyPayload>{status, false, std::string{message}, std::nullopt});
}

template <typename Handler>
crow::response withRepository(const std::string& url, ISessionAuthorizer& auth, bool writing,
                              Handler handler)
{
    try {
        PgHouseholdRepository repository(url, writing);
        HouseholdService service(auth, repository);
        HouseholdController controller(service);
        auto result = handler(repository, controller);
        if (writing && result.success) {
            repository.commit();
        }
        return reply(std::move(result));
    }
    catch (const pqxx::unique_violation&) {
        return error(409, "Số căn hộ, CCCD hoặc chủ hộ đã tồn tại.");
    }
    catch (const pqxx::data_exception&) {
        return error(400, "Dữ liệu không hợp lệ hoặc vượt quá độ dài cho phép.");
    }
    catch (const pqxx::check_violation&) {
        return error(400, "Dữ liệu không thỏa mãn ràng buộc của hộ hoặc nhân khẩu.");
    }
    catch (const std::exception&) {
        return error(500, "Không thể xử lý hồ sơ hộ hoặc nhân khẩu.");
    }
}

crow::json::rvalue readBody(const crow::request& request)
{
    if (request.body.size() > 8192 ||
        !request.get_header_value("Content-Type").starts_with("application/json")) {
        return {};
    }
    auto body = crow::json::load(request.body);
    if (!body || body.t() != crow::json::type::Object)
        return {};
    return body;
}

std::string field(const crow::json::rvalue& body, const char* name, bool allow_number = false)
{
    if (!body.has(name))
        return {};
    const auto& node = body[name];
    if (node.t() == crow::json::type::String) {
        const std::string value(node.s());
        return value.find('\0') == std::string::npos ? value : std::string{};
    }
    if (allow_number && node.t() == crow::json::type::Number) {
        try {
            if (node.nt() == crow::json::num_type::Unsigned_integer)
                return std::to_string(node.u());
            return std::to_string(node.d());
        }
        catch (const std::out_of_range&) {
            return {};
        }
    }
    return {};
}

HouseholdInput householdInput(const crow::json::rvalue& b)
{
    return {field(b, "apartment_code"), field(b, "floor", true),  field(b, "area_m2", true),
            field(b, "head_name"),      field(b, "phone_number"), field(b, "move_in_date")};
}

ResidentInput residentInput(const crow::json::rvalue& b)
{
    return {field(b, "full_name"), field(b, "birth_date"), field(b, "gender"),
            field(b, "relation_to_head"), field(b, "cccd")};
}

ApiResponse<EmptyPayload> recordEvent(ISessionAuthorizer& auth, HouseholdController& c,
                                      std::string_view token, std::uint64_t id,
                                      const crow::json::rvalue& b)
{
    const auto type = field(b, "type");
    if (type == "TEMPORARY_STAY" || type == "TEMPORARY_ABSENCE") {
        return c.handleRecordTemporaryResidency(
            token, id,
            {type == "TEMPORARY_STAY" ? TemporaryResidencyType::kTemporaryStay
                                      : TemporaryResidencyType::kTemporaryAbsence,
             field(b, "start_date"), field(b, "end_date"), field(b, "reason"),
             field(b, "permanent_address"), field(b, "destination_address")});
    }
    std::optional<std::uint64_t> new_head;
    if (b.has("new_head_resident_id") && b["new_head_resident_id"].t() != crow::json::type::Null) {
        const auto& value = b["new_head_resident_id"];
        if (value.t() != crow::json::type::Number ||
            value.nt() != crow::json::num_type::Unsigned_integer) {
            const auto access = auth.authorizeAction(token, Permission::ManageResident,
                                                     std::chrono::system_clock::now());
            if (!access.success) {
                return {errorCodeToHttpStatus(access.code), false, access.message, std::nullopt};
            }
            return {400, false, "Mã chủ hộ mới không hợp lệ.", std::nullopt};
        }
        try {
            new_head = value.u();
        }
        catch (const std::out_of_range&) {
            const auto access = auth.authorizeAction(token, Permission::ManageResident,
                                                     std::chrono::system_clock::now());
            if (!access.success) {
                return {errorCodeToHttpStatus(access.code), false, access.message, std::nullopt};
            }
            return {400, false, "Mã chủ hộ mới không hợp lệ.", std::nullopt};
        }
    }
    if (type == "MOVE_OUT")
        return c.handleRecordResidentMoveOut(token, id, field(b, "start_date"),
                                             field(b, "destination_address"), new_head);
    if (type == "DEATH")
        return c.handleRecordResidentDeath(token, id, field(b, "start_date"), getCurrentDate(),
                                           new_head);
    const auto access =
        auth.authorizeAction(token, Permission::ManageResident, std::chrono::system_clock::now());
    if (!access.success) {
        return {errorCodeToHttpStatus(access.code), false, access.message, std::nullopt};
    }
    return {400, false, "Loại sự kiện không hợp lệ.", std::nullopt};
}

std::optional<crow::response> rejectUnauthorized(ISessionAuthorizer& auth, std::string_view token,
                                                 Permission permission)
{
    const auto access = auth.authorizeAction(token, permission, std::chrono::system_clock::now());
    if (!access.success) {
        return error(errorCodeToHttpStatus(access.code), access.message);
    }
    return std::nullopt;
}

std::optional<std::uint64_t> nonnegativeInteger(const crow::json::rvalue& value)
{
    if (value.t() != crow::json::type::Number ||
        value.nt() != crow::json::num_type::Unsigned_integer) {
        return std::nullopt;
    }
    try {
        const auto number = value.u();
        if (number <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
            return number;
    }
    catch (const std::out_of_range&) {
    }
    return std::nullopt;
}

} // namespace

void registerHouseholdRoutes(crow::SimpleApp& app, ISessionAuthorizer& auth,
                             const IPaymentHistoryProvider& payments, std::string url,
                             std::string (*sessionToken)(const crow::request&))
{
    CROW_ROUTE(app,
               "/api/households")([&auth, &payments, url, sessionToken](const crow::request& req) {
        const auto* q = req.url_params.get("q");
        const auto* status = req.url_params.get("status");
        HouseholdSearchQuery query{q ? q : "", std::nullopt};
        if (status && *status) {
            const std::string_view value(status);
            if (value != "ACTIVE" && value != "MOVED_OUT") {
                if (auto denied =
                        rejectUnauthorized(auth, sessionToken(req), Permission::ViewHousehold)) {
                    return std::move(*denied);
                }
                return error(400, "Trạng thái cư trú không hợp lệ.");
            }
            query.status_filter =
                value == "ACTIVE" ? HouseholdStatus::kActive : HouseholdStatus::kMovedOut;
        }
        return withRepository(url, auth, false, [&](auto& repo, auto&) {
            ReportService service(auth, repo, payments);
            return ReportController(service).handleSearchHouseholds(sessionToken(req), query);
        });
    });
    CROW_ROUTE(app, "/api/households")
        .methods(crow::HTTPMethod::POST)([&auth, url, sessionToken](const crow::request& request) {
            const auto body = readBody(request);
            if (!body) {
                if (auto denied = rejectUnauthorized(auth, sessionToken(request),
                                                     Permission::ManageHousehold)) {
                    return std::move(*denied);
                }
                return error(400, "Yêu cầu thêm hộ không hợp lệ.");
            }
            return withRepository(url, auth, true, [&](auto&, auto& c) {
                return c.handleCreateHousehold(sessionToken(request), householdInput(body));
            });
        });
    CROW_ROUTE(app, "/api/households/<string>")(
        [&auth, url, sessionToken](const crow::request& request, const std::string& code) {
            return withRepository(url, auth, false, [&](auto&, auto& c) {
                return c.handleGetHousehold(sessionToken(request), code);
            });
        });
    CROW_ROUTE(app, "/api/households/<string>")
        .methods(crow::HTTPMethod::PUT)([&auth, url, sessionToken](const crow::request& request,
                                                                   const std::string& code) {
            const auto body = readBody(request);
            if (!body) {
                if (auto denied = rejectUnauthorized(auth, sessionToken(request),
                                                     Permission::ManageHousehold)) {
                    return std::move(*denied);
                }
                return error(400, "Yêu cầu sửa hộ không hợp lệ.");
            }
            return withRepository(url, auth, true, [&](auto&, auto& c) {
                return c.handleUpdateHousehold(sessionToken(request), code, householdInput(body));
            });
        });
    CROW_ROUTE(app, "/api/households/<string>/history")(
        [&auth, url, sessionToken](const crow::request& request, const std::string& code) {
            return withRepository(url, auth, false, [&](auto&, auto& c) {
                return c.handleGetHouseholdHistory(sessionToken(request), code);
            });
        });
    CROW_ROUTE(app, "/api/households/<string>/move-out")
        .methods(crow::HTTPMethod::POST)(
            [&auth, url, sessionToken](const crow::request& request, const std::string& code) {
                const auto body = readBody(request);
                if (!body) {
                    if (auto denied = rejectUnauthorized(auth, sessionToken(request),
                                                         Permission::ManageHousehold)) {
                        return std::move(*denied);
                    }
                    return error(400, "Yêu cầu chuyển đi không hợp lệ.");
                }
                std::optional<std::int64_t> confirmed;
                if (body.has("confirmed_debt_vnd")) {
                    const auto amount = nonnegativeInteger(body["confirmed_debt_vnd"]);
                    if (!amount) {
                        if (auto denied = rejectUnauthorized(auth, sessionToken(request),
                                                             Permission::ManageHousehold)) {
                            return std::move(*denied);
                        }
                        return error(400, "Số tiền xác nhận không hợp lệ.");
                    }
                    confirmed = static_cast<std::int64_t>(*amount);
                }
                return withRepository(url, auth, true, [&](auto& repo, auto&) {
                    std::int64_t debt = -1;
                    const auto result =
                        HouseholdTransitionService(auth, repo)
                            .moveOut(sessionToken(request), code, field(body, "move_out_date"),
                                     field(body, "reason"), confirmed, debt);
                    std::optional<Json> data;
                    if (debt >= 0) {
                        data.emplace();
                        (*data)["outstanding_vnd"] = debt;
                    }
                    return ApiResponse<Json>{errorCodeToHttpStatus(result.code), result.success,
                                             result.message, std::move(data)};
                });
            });
    CROW_ROUTE(app, "/api/households/<string>/split")
        .methods(crow::HTTPMethod::POST)(
            [&auth, url, sessionToken](const crow::request& request, const std::string& code) {
                const auto body = readBody(request);
                if (!body || !body.has("new_head_resident_id") || !body.has("resident_ids") ||
                    body["resident_ids"].t() != crow::json::type::List) {
                    if (auto denied = rejectUnauthorized(auth, sessionToken(request),
                                                         Permission::ManageHousehold)) {
                        return std::move(*denied);
                    }
                    return error(400, "Vui lòng chọn nhân khẩu cần tách và chủ hộ mới.");
                }
                const auto head = nonnegativeInteger(body["new_head_resident_id"]);
                std::optional<std::uint64_t> remaining_head;
                if (body.has("remaining_head_resident_id") &&
                    body["remaining_head_resident_id"].t() != crow::json::type::Null) {
                    remaining_head = nonnegativeInteger(body["remaining_head_resident_id"]);
                    if (!remaining_head) {
                        if (auto denied = rejectUnauthorized(auth, sessionToken(request),
                                                             Permission::ManageHousehold)) {
                            return std::move(*denied);
                        }
                        return error(400, "Chủ hộ ở lại không hợp lệ.");
                    }
                }
                if (!head) {
                    if (auto denied = rejectUnauthorized(auth, sessionToken(request),
                                                         Permission::ManageHousehold)) {
                        return std::move(*denied);
                    }
                    return error(400, "Chủ hộ mới không hợp lệ.");
                }
                HouseholdSplitInput input{householdInput(body), {}, *head, remaining_head};
                for (const auto& value : body["resident_ids"]) {
                    const auto id = nonnegativeInteger(value);
                    if (!id) {
                        if (auto denied = rejectUnauthorized(auth, sessionToken(request),
                                                             Permission::ManageHousehold)) {
                            return std::move(*denied);
                        }
                        return error(400, "Mã nhân khẩu không hợp lệ.");
                    }
                    input.resident_ids.push_back(*id);
                }
                return withRepository(url, auth, true, [&](auto& repo, auto&) {
                    const auto result = HouseholdTransitionService(auth, repo)
                                            .split(sessionToken(request), code, std::move(input));
                    return ApiResponse<EmptyPayload>{errorCodeToHttpStatus(result.code, 201),
                                                     result.success, result.message, std::nullopt};
                });
            });
    CROW_ROUTE(app, "/api/households/<string>/residents")(
        [&auth, url, sessionToken](const crow::request& request, const std::string& code) {
            return withRepository(url, auth, false, [&](auto& repo, auto& c) {
                auto result = c.handleListResidents(sessionToken(request), code);
                const auto* include_inactive = request.url_params.get("include_inactive");
                if (result.success && include_inactive &&
                    std::string_view{include_inactive} == "1") {
                    result.data = repo.findResidentsByApartment(trimCopy(code));
                }
                return result;
            });
        });
    CROW_ROUTE(app, "/api/households/<string>/residents")
        .methods(crow::HTTPMethod::POST)(
            [&auth, url, sessionToken](const crow::request& request, const std::string& code) {
                const auto body = readBody(request);
                if (!body) {
                    if (auto denied = rejectUnauthorized(auth, sessionToken(request),
                                                         Permission::ManageResident)) {
                        return std::move(*denied);
                    }
                    return error(400, "Yêu cầu thêm nhân khẩu không hợp lệ.");
                }
                return withRepository(url, auth, true, [&](auto&, auto& c) {
                    return c.handleAddResident(sessionToken(request), code, residentInput(body));
                });
            });
    CROW_ROUTE(app, "/api/households/<string>/births")
        .methods(crow::HTTPMethod::POST)([&auth, url, sessionToken](const crow::request& request,
                                                                    const std::string& code) {
            const auto body = readBody(request);
            if (!body) {
                if (auto denied = rejectUnauthorized(auth, sessionToken(request),
                                                     Permission::ManageResident)) {
                    return std::move(*denied);
                }
                return error(400, "Yêu cầu khai sinh không hợp lệ.");
            }
            return withRepository(url, auth, true, [&](auto&, auto& c) {
                return c.handleRecordNewbornBirth(sessionToken(request), code,
                                                  {field(body, "full_name"),
                                                   field(body, "birth_date"), field(body, "gender"),
                                                   field(body, "relation_to_head")});
            });
        });
    CROW_ROUTE(app, "/api/residents/<uint>")
        .methods(crow::HTTPMethod::PUT)(
            [&auth, url, sessionToken](const crow::request& request, std::uint64_t id) {
                const auto body = readBody(request);
                if (!body) {
                    if (auto denied = rejectUnauthorized(auth, sessionToken(request),
                                                         Permission::ManageResident)) {
                        return std::move(*denied);
                    }
                    return error(400, "Yêu cầu sửa nhân khẩu không hợp lệ.");
                }
                return withRepository(url, auth, true, [&](auto&, auto& c) {
                    return c.handleUpdateResident(sessionToken(request), id, residentInput(body));
                });
            });
    CROW_ROUTE(app, "/api/residents/<uint>/events")
        .methods(crow::HTTPMethod::POST)(
            [&auth, url, sessionToken](const crow::request& request, std::uint64_t id) {
                const auto body = readBody(request);
                if (!body) {
                    if (auto denied = rejectUnauthorized(auth, sessionToken(request),
                                                         Permission::ManageResident)) {
                        return std::move(*denied);
                    }
                    return error(400, "Yêu cầu thêm biến động không hợp lệ.");
                }
                return withRepository(url, auth, true, [&](auto&, auto& c) {
                    return recordEvent(auth, c, sessionToken(request), id, body);
                });
            });
    CROW_ROUTE(app, "/api/residents/<uint>/events")(
        [&auth, url, sessionToken](const crow::request& request, std::uint64_t id) {
            return withRepository(url, auth, false, [&](auto&, auto& c) {
                const auto token = sessionToken(request);
                const auto temp = c.handleGetTemporaryResidencyHistory(token, id);
                if (!temp.success)
                    return ApiResponse<Json>{temp.status_code, false, temp.message, std::nullopt};
                const auto lifecycle = c.handleGetResidentLifecycleEvents(token, id);
                if (!lifecycle.success)
                    return ApiResponse<Json>{lifecycle.status_code, false, lifecycle.message,
                                             std::nullopt};
                // Gộp hai loại biến động theo ngày nghiệp vụ mới nhất trước.
                std::vector<std::pair<std::string_view, Json>> events;
                for (const auto& event : *temp.data)
                    events.emplace_back(event.start_date, toJson(event));
                for (const auto& event : *lifecycle.data)
                    events.emplace_back(event.event_date, toJson(event));
                std::stable_sort(
                    events.begin(), events.end(),
                    [](const auto& lhs, const auto& rhs) { return lhs.first > rhs.first; });
                Json::list items;
                for (auto& event : events)
                    items.push_back(std::move(event.second));
                return ApiResponse<Json>{200, true, "Lịch sử biến động", Json(std::move(items))};
            });
        });
}

} // namespace it3180
