#include "modules/auth/auth.hpp"
#include "modules/auth/infra/bcrypt_hasher.hpp"
#include "modules/auth/infra/pg_auth_repository.hpp"
#include "modules/fee/api/fee_routes.hpp"
#include "modules/fee/infra/pg_fee_repository.hpp"
#include "modules/household/api/household_routes.hpp"
#include "modules/payment/api/contribution_routes.hpp"
#include "modules/payment/api/invoice_routes.hpp"
#include "modules/payment/infra/pg_contribution_repository.hpp"
#include "modules/payment/infra/pg_invoice_repository.hpp"
#include "modules/report/api/financial_report_routes.hpp"
#include "modules/report/api/residency_report_routes.hpp"
#include "modules/report/infra/invoice_payment_history_provider.hpp"
#include "modules/report/infra/pg_financial_report_repository.hpp"
#include "modules/report/infra/pg_residency_report_repository.hpp"

#include <charconv>
#include <crow.h>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>

namespace {

using namespace it3180;

crow::response jsonResponse(int code, std::string_view message)
{
    crow::json::wvalue body;
    body["success"] = code >= 200 && code < 300;
    body["message"] = std::string{message};
    crow::response response(code, body.dump());
    response.set_header("Content-Type", "application/json; charset=utf-8");
    response.set_header("Cache-Control", "no-store");
    return response;
}

crow::response sessionResponse(const SessionInfo& session)
{
    crow::json::wvalue body;
    body["success"] = true;
    body["data"]["username"] = session.username;
    body["data"]["role"] = session.role == Role::BQT ? "BQT" : "THU_QUY";
    crow::response response(200, body.dump());
    response.set_header("Content-Type", "application/json; charset=utf-8");
    response.set_header("Cache-Control", "no-store");
    return response;
}

std::string sessionToken(const crow::request& request)
{
    const std::string cookie = request.get_header_value("Cookie");
    std::string_view header = cookie;
    while (!header.empty()) {
        const auto separator = header.find(';');
        const auto part = trimCopy(header.substr(0, separator));
        if (part.starts_with("session_id=")) {
            return part.substr(11);
        }
        if (separator == std::string_view::npos) {
            break;
        }
        header.remove_prefix(separator + 1);
    }
    return {};
}

crow::response webPage(const char* path, const char* mime = "text/html; charset=utf-8")
{
    std::ifstream file(path);
    if (!file) {
        return jsonResponse(500, "Start the server from the repository root.");
    }
    std::ostringstream content;
    content << file.rdbuf();
    crow::response response(200, content.str());
    response.set_header("Content-Type", mime);
    response.set_header("Cache-Control", "no-store");
    return response;
}

crow::response serverError()
{
    // Never log request bodies, passwords, session tokens or connection strings.
    std::cerr << "Auth request failed. Check PostgreSQL configuration.\n";
    return jsonResponse(500, "Loi he thong.");
}

crow::json::rvalue readAuthJson(const crow::request& request)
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

bool hasText(const crow::json::rvalue& body, const char* field)
{
    return body.has(field) && body[field].t() == crow::json::type::String;
}

std::optional<Role> registrationRole(const crow::json::rvalue& body)
{
    if (!hasText(body, "role")) {
        return std::nullopt;
    }
    const std::string value(body["role"].s());
    if (value == "BQT") {
        return Role::BQT;
    }
    if (value == "THU_QUY") {
        return Role::ThuQuy;
    }
    return std::nullopt;
}

crow::response profileResponse(AuthService& auth, std::string_view token,
                               std::optional<AccountContact> update = std::nullopt)
{
    try {
        std::optional<AccountProfile> profile;
        const auto result = auth.profile(token, std::move(update), profile);
        if (!result.success) {
            return jsonResponse(errorCodeToHttpStatus(result.code), result.message);
        }
        crow::json::wvalue body;
        body["success"] = true;
        body["message"] = result.message;
        body["data"]["username"] = profile->username;
        body["data"]["role"] = profile->role == Role::BQT ? "BQT" : "THU_QUY";
        body["data"]["full_name"] = profile->contact.full_name;
        body["data"]["phone"] = profile->contact.phone;
        body["data"]["email"] = profile->contact.email;
        crow::response response(200, body.dump());
        response.set_header("Content-Type", "application/json; charset=utf-8");
        response.set_header("Cache-Control", "no-store");
        return response;
    }
    catch (const std::exception&) {
        return serverError();
    }
}

} // namespace

int main()
{
    using namespace it3180;
    const char* database_url = std::getenv("DATABASE_URL");
    if (!database_url || *database_url == '\0') {
        std::cerr << "Set DATABASE_URL before starting the server.\n";
        return 1;
    }
    unsigned int port = 8080;
    if (const char* configured_port = std::getenv("BLUEMOON_PORT")) {
        const std::string_view value(configured_port);
        const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), port);
        if (error != std::errc{} || end != value.data() + value.size() || port == 0 ||
            port > 65535) {
            std::cerr << "BLUEMOON_PORT must be between 1 and 65535.\n";
            return 1;
        }
    }

    PgAuthRepository repository(database_url);
    BcryptHasher hasher;
    AuthService auth(repository, hasher);
    PgFeeRepository fee_repository(database_url);
    FeeService fees(auth, fee_repository);
    PgInvoiceRepository invoice_repository(database_url);
    InvoiceService invoices(auth, invoice_repository);
    InvoicePaymentHistoryProvider payment_history(invoice_repository);
    PgFinancialReportRepository report_repository(database_url);
    FinancialReportService reports(auth, report_repository);
    PgContributionRepository contribution_repository(database_url);
    ContributionService contributions(auth, contribution_repository);
    PgResidencyReportRepository residency_repository(database_url);
    ResidencyReportService residency(auth, residency_repository);
    crow::SimpleApp app;

    CROW_ROUTE(app, "/")([] { return webPage("web/login.html"); });
    CROW_ROUTE(app, "/index.html")([] { return webPage("web/index.html"); });
    CROW_ROUTE(app, "/login.html")([] { return webPage("web/login.html"); });
    CROW_ROUTE(app, "/account.html")([] { return webPage("web/account.html"); });
    CROW_ROUTE(app,
               "/styles.css")([] { return webPage("web/styles.css", "text/css; charset=utf-8"); });
    CROW_ROUTE(app,
               "/app.js")([] { return webPage("web/app.js", "text/javascript; charset=utf-8"); });
    CROW_ROUTE(app, "/navigation.css")(
        [] { return webPage("web/navigation.css", "text/css; charset=utf-8"); });
    CROW_ROUTE(app, "/confirm.js")(
        [] { return webPage("web/confirm.js", "text/javascript; charset=utf-8"); });
    CROW_ROUTE(app, "/fees.html")([] { return webPage("web/fees.html"); });
    CROW_ROUTE(app, "/invoices.html")([] { return webPage("web/invoices.html"); });
    CROW_ROUTE(app, "/reports.html")([] { return webPage("web/reports.html"); });
    CROW_ROUTE(app, "/contributions.html")([] { return webPage("web/contributions.html"); });
    CROW_ROUTE(app, "/residency-report.html")([] { return webPage("web/residency-report.html"); });
    CROW_ROUTE(app, "/household")([] {
        crow::response redirect(302);
        redirect.set_header("Location", "/household/index.html");
        return redirect;
    });
    CROW_ROUTE(app, "/household/index.html")([] { return webPage("web/household/index.html"); });
    CROW_ROUTE(app, "/household/style.css")(
        [] { return webPage("web/household/style.css", "text/css; charset=utf-8"); });
    CROW_ROUTE(app, "/household/api.js")(
        [] { return webPage("web/household/api.js", "text/javascript; charset=utf-8"); });
    CROW_ROUTE(app, "/household/app.js")(
        [] { return webPage("web/household/app.js", "text/javascript; charset=utf-8"); });
    registerFeeRoutes(app, fees, sessionToken);
    registerInvoiceRoutes(app, invoices, sessionToken);
    registerContributionRoutes(app, contributions, sessionToken);
    registerFinancialReportRoutes(app, reports, sessionToken);
    registerResidencyReportRoutes(app, residency, sessionToken);
    registerHouseholdRoutes(app, auth, payment_history, database_url, sessionToken);
    CROW_ROUTE(app, "/api/health")([&repository] {
        try {
            return repository.ping() ? jsonResponse(200, "Database ready.")
                                     : jsonResponse(503, "Database schema missing.");
        }
        catch (const std::exception&) {
            return jsonResponse(503, "Database unavailable.");
        }
    });

    CROW_ROUTE(app, "/api/auth/login")
        .methods(crow::HTTPMethod::POST)([&auth](const crow::request& request) {
            try {
                if (request.body.size() > 4096 ||
                    !request.get_header_value("Content-Type").starts_with("application/json")) {
                    return jsonResponse(400, "Invalid login request.");
                }
                const auto body = crow::json::load(request.body);
                if (!body || body.t() != crow::json::type::Object || !body.has("username") ||
                    !body.has("password") || body["username"].t() != crow::json::type::String ||
                    body["password"].t() != crow::json::type::String) {
                    return jsonResponse(400, "Vui long nhap ten dang nhap va mat khau.");
                }
                const auto result = auth.login(std::string(body["username"].s()),
                                               std::string(body["password"].s()));
                if (result.status_code != 200 || !result.session) {
                    if (result.locked_until) {
                        return jsonResponse(
                            result.status_code,
                            result.message + " Mo khoa: " + formatTimePoint(*result.locked_until));
                    }
                    return jsonResponse(result.status_code, result.message);
                }
                const auto prior_token = sessionToken(request);
                if (!prior_token.empty() && prior_token != result.session_token) {
                    auth.logout(prior_token);
                }
                auto response = sessionResponse(*result.session);
                response.set_header("Set-Cookie", "session_id=" + result.session_token +
                                                      "; Path=/; HttpOnly; SameSite=Strict");
                return response;
            }
            catch (const std::exception&) {
                return serverError();
            }
        });

    CROW_ROUTE(app, "/api/auth/me")([&auth](const crow::request& request) {
        try {
            const auto token = sessionToken(request);
            const auto result = auth.authorizeAction(token, Permission::ViewHousehold,
                                                     std::chrono::system_clock::now());
            if (!result.success) {
                return jsonResponse(errorCodeToHttpStatus(result.code), result.message);
            }
            const auto session = auth.getSessionInfo(token);
            return session ? sessionResponse(*session) : jsonResponse(401, "Session expired.");
        }
        catch (const std::exception&) {
            return serverError();
        }
    });

    CROW_ROUTE(app, "/api/auth/profile")([&auth](const crow::request& request) {
        return profileResponse(auth, sessionToken(request));
    });
    CROW_ROUTE(app, "/api/auth/profile")
        .methods(crow::HTTPMethod::PUT)([&auth](const crow::request& request) {
            try {
                const auto token = sessionToken(request);
                const auto body = readAuthJson(request);
                if (!body || body.size() != 3 || !hasText(body, "full_name") ||
                    !hasText(body, "phone") || !hasText(body, "email")) {
                    const auto access = auth.authorizeAction(token, Permission::ViewHousehold,
                                                             std::chrono::system_clock::now());
                    if (!access.success) {
                        return jsonResponse(errorCodeToHttpStatus(access.code), access.message);
                    }
                    return jsonResponse(400, "Chỉ gửi họ tên, số điện thoại và email.");
                }
                return profileResponse(auth, token,
                                       AccountContact{std::string{body["full_name"].s()},
                                                      std::string{body["phone"].s()},
                                                      std::string{body["email"].s()}});
            }
            catch (const std::exception&) {
                return serverError();
            }
        });

    CROW_ROUTE(app, "/api/auth/register")
        .methods(crow::HTTPMethod::POST)([&auth](const crow::request& request) {
            try {
                const auto body = readAuthJson(request);
                if (!body) {
                    return jsonResponse(400, "Yêu cầu đăng ký không hợp lệ.");
                }
                const auto role = registrationRole(body);
                if (!role) {
                    return jsonResponse(400, "Vui lòng chọn vai trò hợp lệ.");
                }
                for (const auto* field :
                     {"full_name", "username", "phone", "password", "confirmation", "code"}) {
                    if (!hasText(body, field)) {
                        return jsonResponse(400, "Vui lòng nhập đủ thông tin đăng ký.");
                    }
                }
                const auto result = auth.registerAccount(
                    {std::string(body["full_name"].s()), std::string(body["username"].s()),
                     std::string(body["phone"].s()), std::string(body["password"].s()),
                     std::string(body["confirmation"].s()), *role, std::string(body["code"].s())});
                return jsonResponse(result.success ? 201 : errorCodeToHttpStatus(result.code),
                                    result.message);
            }
            catch (const std::exception&) {
                return serverError();
            }
        });

    CROW_ROUTE(app, "/api/auth/registration-codes")
        .methods(crow::HTTPMethod::POST)([&auth](const crow::request& request) {
            try {
                const auto token = sessionToken(request);
                const auto body = readAuthJson(request);
                const auto role = body ? registrationRole(body) : std::nullopt;
                if (!role) {
                    const auto access = auth.authorizeAction(token, Permission::ManageHousehold,
                                                             std::chrono::system_clock::now());
                    if (!access.success) {
                        return jsonResponse(errorCodeToHttpStatus(access.code), access.message);
                    }
                    return jsonResponse(400, "Vui lòng chọn vai trò hợp lệ.");
                }
                std::string code;
                const auto result = auth.issueRegistrationCode(token, *role, code);
                if (!result.success) {
                    return jsonResponse(errorCodeToHttpStatus(result.code), result.message);
                }
                crow::json::wvalue output;
                output["success"] = true;
                output["data"]["code"] = std::move(code);
                output["data"]["role"] = *role == Role::BQT ? "BQT" : "THU_QUY";
                crow::response response(201, output.dump());
                response.set_header("Content-Type", "application/json; charset=utf-8");
                response.set_header("Cache-Control", "no-store");
                return response;
            }
            catch (const std::exception&) {
                return serverError();
            }
        });

    CROW_ROUTE(app, "/api/auth/change-password")
        .methods(crow::HTTPMethod::POST)([&auth](const crow::request& request) {
            try {
                const auto token = sessionToken(request);
                const auto body = readAuthJson(request);
                if (!body) {
                    const auto access = auth.authorizeAction(token, Permission::ViewHousehold,
                                                             std::chrono::system_clock::now());
                    if (!access.success) {
                        return jsonResponse(errorCodeToHttpStatus(access.code), access.message);
                    }
                    return jsonResponse(400, "Yêu cầu đổi mật khẩu không hợp lệ.");
                }
                for (const auto* field : {"old_password", "new_password", "confirmation"}) {
                    if (!hasText(body, field)) {
                        const auto access = auth.authorizeAction(token, Permission::ViewHousehold,
                                                                 std::chrono::system_clock::now());
                        if (!access.success) {
                            return jsonResponse(errorCodeToHttpStatus(access.code), access.message);
                        }
                        return jsonResponse(400, "Vui lòng nhập đủ thông tin đổi mật khẩu.");
                    }
                }
                const auto result = auth.changePassword(
                    token, std::string(body["old_password"].s()),
                    std::string(body["new_password"].s()), std::string(body["confirmation"].s()));
                return jsonResponse(errorCodeToHttpStatus(result.code), result.message);
            }
            catch (const std::exception&) {
                return serverError();
            }
        });

    CROW_ROUTE(app, "/api/auth/logout")
        .methods(crow::HTTPMethod::POST)([&auth](const crow::request& request) {
            try {
                const auto result = auth.logout(sessionToken(request));
                auto response = jsonResponse(errorCodeToHttpStatus(result.code), result.message);
                response.set_header("Set-Cookie",
                                    "session_id=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0");
                return response;
            }
            catch (const std::exception&) {
                return serverError();
            }
        });

    // Local development only. Use HTTPS and Secure cookies before deployment.
    std::cout << "BlueMoon: http://localhost:" << port << '\n';
    app.bindaddr("127.0.0.1").port(static_cast<std::uint16_t>(port)).run();
}
