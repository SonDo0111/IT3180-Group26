#include "modules/auth/api/auth_routes.hpp"

#include "core/auth_interface.hpp"
#include "core/types.hpp"
#include "modules/auth/api/auth_controller.hpp"
#include "modules/auth/domain/auth_models.hpp"

#include <crow/app.h>
#include <crow/common.h>
#include <crow/http_request.h>
#include <cstddef>
#include <exception>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace it3180::auth {

namespace {

std::string extractSessionCookie(const crow::request& request)
{
    std::string_view remaining{request.get_header_value("Cookie")};
    while (!remaining.empty()) {
        const std::size_t semi_pos{remaining.find(';')};
        std::string_view pair{remaining.substr(0, semi_pos)};

        // Advance `remaining` upfront so any early `continue` can never stall the loop.
        if (semi_pos == std::string_view::npos) {
            remaining = {};
        }
        else {
            remaining.remove_prefix(semi_pos + 1);
        }

        const std::size_t eq_pos{pair.find('=')};
        if (eq_pos == std::string_view::npos) {
            continue;
        }

        const std::string name{trimCopy(pair.substr(0, eq_pos))};
        if (name == "session_id") {
            pair.remove_prefix(eq_pos + 1);
            return trimCopy(pair);
        }
    }
    return "";
}

std::optional<crow::json::rvalue> parseJsonBody(const crow::request& request)
{
    crow::json::rvalue body{crow::json::load(request.body)};
    if (!body || body.t() != crow::json::type::Object) {
        return std::nullopt;
    }
    return body;
}

std::optional<std::string> getJsonString(const crow::json::rvalue& json, const std::string& key)
{
    if (json.has(key) && json[key].t() == crow::json::type::String) {
        return std::string{json[key].s()};
    }
    return std::nullopt;
}

crow::response toCrowResponse(const AuthHttpResponse& auth_response, bool cookie_secure)
{
    crow::json::wvalue payload{};
    payload["success"] = auth_response.success;
    payload["message"] = auth_response.message;

    if (const auto* session_info = std::get_if<SessionInfo>(&auth_response.data)) {
        payload["data"]["username"] = session_info->username;
        payload["data"]["role"] = roleToString(session_info->role);
    }
    else if (const auto* locked_info = std::get_if<LockedAccountInfo>(&auth_response.data)) {
        payload["data"]["locked_until"] = formatTimePoint(locked_info->locked_until);
    }
    else if (const auto* issued_code = std::get_if<IssuedRegistrationCode>(&auth_response.data)) {
        payload["data"]["code"] = issued_code->code;
        payload["data"]["role"] = roleToString(issued_code->role);
        payload["data"]["expires_at"] = formatTimePoint(issued_code->expires_at);
    }

    const std::string secure_flag{cookie_secure ? "; Secure" : ""};
    crow::response res{auth_response.status_code, payload.dump()};
    res.set_header("Content-Type", "application/json; charset=utf-8");
    res.set_header("Cache-Control", "no-store");

    switch (auth_response.cookie.action) {
        case CookieAction::SetSession:
            if (auth_response.cookie.session_token.has_value() &&
                !auth_response.cookie.session_token->empty()) {
                res.set_header("Set-Cookie", "session_id=" + *auth_response.cookie.session_token +
                                                 "; HttpOnly; Path=/; SameSite=Lax" + secure_flag);
            }
            break;
        case CookieAction::ClearSession:
            res.set_header("Set-Cookie",
                           "session_id=; HttpOnly; Path=/; SameSite=Lax; Max-Age=0" + secure_flag);
            break;
        case CookieAction::None:
            break;
    }

    return res;
}

crow::response makeErrorResponse(int status_code, std::string message)
{
    return toCrowResponse(
        AuthHttpResponse{
            .status_code = status_code,
            .success = false,
            .message = std::move(message),
        },
        false);
}

template <typename AuthHandler>
crow::response writeWithError(std::string_view route_name, const AuthHandler& fn)
{
    try {
        return fn();
    }
    catch (const std::exception&) {
        CROW_LOG_ERROR << "Unhandled exception in auth route: " << route_name;
        return makeErrorResponse(500, "Internal server error.");
    }
}

} // namespace

void registerAuthRoutes(crow::SimpleApp& app, AuthController& controller, AuthRouteOption options)
{
    CROW_ROUTE(app, "/api/auth/me")
        .methods(crow::HTTPMethod::GET)([&controller, options](const crow::request& req) {
            return writeWithError("GET /api/auth/me", [&]() {
                const std::string session_token{extractSessionCookie(req)};
                return toCrowResponse(controller.handleMe(session_token), options.cookie_secure);
            });
        });

    CROW_ROUTE(app, "/api/auth/login")
        .methods(crow::HTTPMethod::POST)([&controller, options](const crow::request& req) {
            return writeWithError("POST /api/auth/login", [&]() {
                const auto body_opt{parseJsonBody(req)};
                if (!body_opt.has_value()) {
                    return makeErrorResponse(400, "Invalid JSON request body.");
                }

                const auto& body{*body_opt};
                auto username{getJsonString(body, "username")};
                auto password{getJsonString(body, "password")};
                if (!username.has_value() || !password.has_value()) {
                    return makeErrorResponse(400,
                                             "Fields 'username' and 'password' must be strings.");
                }

                std::optional<std::string> source_info{
                    req.remote_ip_address.empty()
                        ? std::nullopt
                        : std::optional<std::string>{req.remote_ip_address}};
                const LoginHttpRequest request{
                    .username = std::move(*username),
                    .password = std::move(*password),
                };
                return toCrowResponse(controller.handleLogin(request, std::move(source_info)),
                                      options.cookie_secure);
            });
        });

    CROW_ROUTE(app, "/api/auth/logout")
        .methods(crow::HTTPMethod::POST)([&controller, options](const crow::request& req) {
            return writeWithError("POST /api/auth/logout", [&]() {
                const std::string session_token{extractSessionCookie(req)};
                return toCrowResponse(controller.handleLogout(session_token),
                                      options.cookie_secure);
            });
        });

    CROW_ROUTE(app, "/api/auth/change-password")
        .methods(crow::HTTPMethod::POST)([&controller, options](const crow::request& req) {
            return writeWithError("POST /api/auth/change-password", [&]() {
                const auto body_opt{parseJsonBody(req)};
                if (!body_opt.has_value()) {
                    return makeErrorResponse(400, "Invalid JSON request body.");
                }

                const auto& body{*body_opt};
                auto old_password{getJsonString(body, "old_password")};
                auto new_password{getJsonString(body, "new_password")};
                auto confirmation{getJsonString(body, "confirmation")};
                if (!old_password.has_value() || !new_password.has_value() ||
                    !confirmation.has_value()) {
                    return makeErrorResponse(
                        400, "Fields 'old_password', 'new_password', and 'confirmation' must be "
                             "strings.");
                }

                const std::string session_token{extractSessionCookie(req)};
                const ChangePasswordHttpRequest request{
                    .old_password = std::move(*old_password),
                    .new_password = std::move(*new_password),
                    .confirmation = std::move(*confirmation),
                };
                return toCrowResponse(controller.handleChangePassword(session_token, request),
                                      options.cookie_secure);
            });
        });

    CROW_ROUTE(app, "/api/auth/registration-codes")
        .methods(crow::HTTPMethod::POST)([&controller, options](const crow::request& req) {
            return writeWithError("POST /api/auth/registration-codes", [&]() {
                const auto body_opt{parseJsonBody(req)};
                if (!body_opt.has_value()) {
                    return makeErrorResponse(400, "Invalid JSON request body.");
                }

                const auto& body{*body_opt};
                const auto role_opt{getJsonString(body, "role")};
                if (!role_opt.has_value()) {
                    return makeErrorResponse(400, "Field 'role' must be a string.");
                }

                const std::string session_token{extractSessionCookie(req)};
                return toCrowResponse(
                    controller.handleIssueRegistrationCode(session_token, *role_opt),
                    options.cookie_secure);
            });
        });

    CROW_ROUTE(app, "/api/auth/register")
        .methods(crow::HTTPMethod::POST)([&controller, options](const crow::request& req) {
            return writeWithError("POST /api/auth/register", [&]() {
                const auto body_opt{parseJsonBody(req)};
                if (!body_opt.has_value()) {
                    return makeErrorResponse(400, "Invalid JSON request body.");
                }

                const auto& body{*body_opt};
                auto full_name{getJsonString(body, "full_name")};
                auto username{getJsonString(body, "username")};
                auto phone{getJsonString(body, "phone")};
                auto password{getJsonString(body, "password")};
                auto confirmation{getJsonString(body, "confirmation")};
                auto role{getJsonString(body, "role")};
                auto code{getJsonString(body, "code")};
                if (!full_name.has_value() || !username.has_value() || !phone.has_value() ||
                    !password.has_value() || !confirmation.has_value() || !role.has_value() ||
                    !code.has_value()) {
                    return makeErrorResponse(400,
                                             "Fields 'full_name', 'username', 'phone', 'password', "
                                             "'confirmation', 'role', and 'code' must be strings.");
                }

                const RegisterHttpRequest register_request{
                    .full_name = std::move(*full_name),
                    .username = std::move(*username),
                    .phone = std::move(*phone),
                    .password = std::move(*password),
                    .confirmation = std::move(*confirmation),
                    .role = std::move(*role),
                    .code = std::move(*code),
                };
                return toCrowResponse(controller.handleRegister(register_request),
                                      options.cookie_secure);
            });
        });
}

} // namespace it3180::auth
