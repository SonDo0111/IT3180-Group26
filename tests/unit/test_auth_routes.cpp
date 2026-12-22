#include "core/types.hpp"
#include "fixtures/auth_test_fixtures.hpp"
#include "modules/auth/api/auth_controller.hpp"
#include "modules/auth/api/auth_routes.hpp"
#include "modules/auth/domain/auth_models.hpp"
#include "modules/auth/service/auth_service.hpp"

#include <cassert>
#include <crow.h>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

namespace {

using namespace it3180;
using namespace it3180::auth;
using namespace it3180::auth::test_fixtures;

struct RouteTestHarness {
    AuthTestFixture fx{};
    AuthController controller{fx.service};
    crow::SimpleApp app{};

    explicit RouteTestHarness(AuthRouteOption options = {.cookie_secure = true})
    {
        app.loglevel(crow::LogLevel::Critical);
        registerAuthRoutes(app, controller, options);
        app.validate();
    }

    crow::response send(crow::HTTPMethod method, std::string url, std::string body = "",
                        std::string cookie = "", std::string remote_ip = "")
    {
        crow::request req{};
        req.method = method;
        req.raw_url = url;
        req.url = std::move(url);
        req.body = std::move(body);
        req.remote_ip_address = std::move(remote_ip);
        if (!cookie.empty()) {
            req.add_header("Cookie", std::move(cookie));
        }
        crow::response res{};
        app.handle_full(req, res);
        return res;
    }
};

crow::json::rvalue parseJsonResponse(const crow::response& res)
{
    auto body{crow::json::load(res.body)};
    assert(body && body.t() == crow::json::type::Object);
    assert(body.has("success") && (body["success"].t() == crow::json::type::True ||
                                   body["success"].t() == crow::json::type::False));
    assert(body.has("message") && body["message"].t() == crow::json::type::String);
    return body;
}

void assertAuthHeaders(const crow::response& res)
{
    assert(crow::get_header_value(res.headers, "Content-Type") ==
           "application/json; charset=utf-8");
    assert(crow::get_header_value(res.headers, "Cache-Control") == "no-store");
}

std::string extractTokenFromSetCookie(const std::string& set_cookie)
{
    const std::string_view prefix{"session_id="};
    assert(set_cookie.rfind(prefix, 0) == 0);
    const std::size_t semi = set_cookie.find(';');
    assert(semi != std::string::npos);
    return set_cookie.substr(prefix.size(), semi - prefix.size());
}

void testMalformedJsonAndTypeErrors()
{
    RouteTestHarness h{};

    // Malformed JSON, JSON array, JSON number -> 400 with envelope + Cache-Control: no-store
    for (const std::string& bad_body :
         {std::string{"{not-json"}, std::string{"[]"}, std::string{"42"}, std::string{""}}) {
        const crow::response res = h.send(crow::HTTPMethod::POST, "/api/auth/login", bad_body);
        assert(res.code == 400);
        assertAuthHeaders(res);
        assert(crow::get_header_value(res.headers, "Set-Cookie").empty());
        const auto json = parseJsonResponse(res);
        assert(!json["success"].b());
        assert(!json.has("data"));
    }

    // Wrong JSON field types (number / null / missing) -> 400 (never throws 500)
    const crow::response num_user = h.send(crow::HTTPMethod::POST, "/api/auth/login",
                                           R"({"username": 123, "password": "abc"})");
    assert(num_user.code == 400);
    assertAuthHeaders(num_user);
    assert(!parseJsonResponse(num_user)["success"].b());

    const crow::response null_role =
        h.send(crow::HTTPMethod::POST, "/api/auth/registration-codes", R"({"role": null})");
    assert(null_role.code == 400);
    assertAuthHeaders(null_role);

    const crow::response missing_field =
        h.send(crow::HTTPMethod::POST, "/api/auth/register", R"({"username": "u1"})");
    assert(missing_field.code == 400);
    assertAuthHeaders(missing_field);

    std::cout << "[PASS] testMalformedJsonAndTypeErrors\n";
}

void testLoginMeLogoutAndCookieSecurityFlags()
{
    // 1. Fail-closed default: cookie_secure = true -> "; Secure" present, NO Max-Age
    {
        RouteTestHarness h{};
        h.fx.seedAccount("admin", "Admin@123", Role::BQT);

        const crow::response login_res =
            h.send(crow::HTTPMethod::POST, "/api/auth/login",
                   R"({"username":"admin","password":"Admin@123"})", "", "192.168.1.42");
        assert(login_res.code == 200);
        assertAuthHeaders(login_res);

        const auto login_json = parseJsonResponse(login_res);
        assert(login_json["success"].b());
        assert(login_json.has("data"));
        assert(std::string{login_json["data"]["username"].s()} == "admin");
        assert(std::string{login_json["data"]["role"].s()} == "BQT");

        assert(!h.fx.repo.login_history.empty());
        assert(h.fx.repo.login_history.back().source_info ==
               std::optional<std::string>{"192.168.1.42"});

        const std::string set_cookie = crow::get_header_value(login_res.headers, "Set-Cookie");
        const std::string token = extractTokenFromSetCookie(set_cookie);
        assert(!token.empty());
        assert(set_cookie == "session_id=" + token + "; HttpOnly; Path=/; SameSite=Lax; Secure");
        assert(set_cookie.find("Max-Age") == std::string::npos);

        // Cookie parsing edge cases: look-alike prefix, malformed segment, multiple cookies
        const crow::response lookalike_only =
            h.send(crow::HTTPMethod::GET, "/api/auth/me", "", "fake_session_id=" + token);
        assert(lookalike_only.code == 401);
        assertAuthHeaders(lookalike_only);
        assert(!parseJsonResponse(lookalike_only).has("data"));

        const crow::response me_ok = h.send(
            crow::HTTPMethod::GET, "/api/auth/me", "",
            "theme=dark; malformed_flag; fake_session_id=bad; session_id=" + token + " ; lang=vi");
        assert(me_ok.code == 200);
        assertAuthHeaders(me_ok);
        const auto me_json = parseJsonResponse(me_ok);
        assert(me_json["success"].b());
        assert(std::string{me_json["data"]["username"].s()} == "admin");
        assert(std::string{me_json["data"]["role"].s()} == "BQT");

        // Logout -> 200 + ClearSession with Max-Age=0 and Secure (semicolon-separated!)
        const crow::response logout_ok =
            h.send(crow::HTTPMethod::POST, "/api/auth/logout", "", "session_id=" + token);
        assert(logout_ok.code == 200);
        assertAuthHeaders(logout_ok);
        assert(crow::get_header_value(logout_ok.headers, "Set-Cookie") ==
               "session_id=; HttpOnly; Path=/; SameSite=Lax; Max-Age=0; Secure");

        // Second logout on ended session -> 401 still clears cookie
        const crow::response logout_stale =
            h.send(crow::HTTPMethod::POST, "/api/auth/logout", "", "session_id=" + token);
        assert(logout_stale.code == 401);
        assert(crow::get_header_value(logout_stale.headers, "Set-Cookie") ==
               "session_id=; HttpOnly; Path=/; SameSite=Lax; Max-Age=0; Secure");
    }

    // 2. Local dev mode: cookie_secure = false -> NO "; Secure"
    {
        RouteTestHarness h{{.cookie_secure = false}};
        h.fx.seedAccount("admin", "Admin@123", Role::BQT);

        const crow::response login_res = h.send(crow::HTTPMethod::POST, "/api/auth/login",
                                                R"({"username":"admin","password":"Admin@123"})");
        assert(login_res.code == 200);
        const std::string set_cookie = crow::get_header_value(login_res.headers, "Set-Cookie");
        const std::string token = extractTokenFromSetCookie(set_cookie);
        assert(set_cookie == "session_id=" + token + "; HttpOnly; Path=/; SameSite=Lax");
        assert(set_cookie.find("Secure") == std::string::npos);

        // 500 during logout must leave cookie untouched (no Set-Cookie header)
        h.fx.repo.force_next_session_update_conflict = true;
        const crow::response logout_err =
            h.send(crow::HTTPMethod::POST, "/api/auth/logout", "", "session_id=" + token);
        assert(logout_err.code == 500);
        assert(crow::get_header_value(logout_err.headers, "Set-Cookie").empty());
    }

    std::cout << "[PASS] testLoginMeLogoutAndCookieSecurityFlags\n";
}

void testLockoutChangePasswordRegistrationAndErrorBoundary()
{
    RouteTestHarness h{{.cookie_secure = false}};
    h.fx.seedAccount("admin", "Admin@123", Role::BQT);
    h.fx.seedAccount("thuquy01", "Thuquy@123", Role::ThuQuy);

    // 5 failed logins -> 423 with data.locked_until
    for (int i = 0; i < 4; ++i) {
        const crow::response wrong = h.send(crow::HTTPMethod::POST, "/api/auth/login",
                                            R"({"username":"thuquy01","password":"Wrong@123"})");
        assert(wrong.code == 401);
    }
    const crow::response locked = h.send(crow::HTTPMethod::POST, "/api/auth/login",
                                         R"({"username":"thuquy01","password":"Wrong@123"})");
    assert(locked.code == 423);
    assertAuthHeaders(locked);
    const auto locked_json = parseJsonResponse(locked);
    assert(!locked_json["success"].b());
    assert(locked_json.has("data") && locked_json["data"].has("locked_until"));
    assert(!std::string{locked_json["data"]["locked_until"].s()}.empty());

    // BQT login -> issue registration code -> register new user -> new user logs in
    const crow::response bqt_login = h.send(crow::HTTPMethod::POST, "/api/auth/login",
                                            R"({"username":"admin","password":"Admin@123"})");
    assert(bqt_login.code == 200);
    const std::string bqt_token =
        extractTokenFromSetCookie(crow::get_header_value(bqt_login.headers, "Set-Cookie"));

    const crow::response code_res = h.send(crow::HTTPMethod::POST, "/api/auth/registration-codes",
                                           R"({"role":"THU_QUY"})", "session_id=" + bqt_token);
    assert(code_res.code == 201);
    assertAuthHeaders(code_res);
    const auto code_json = parseJsonResponse(code_res);
    assert(code_json["success"].b());
    assert(code_json.has("data"));
    const std::string issued_code{code_json["data"]["code"].s()};
    assert(issued_code.size() == AuthService::kRegistrationCodeChars);
    assert(std::string{code_json["data"]["role"].s()} == "THU_QUY");
    assert(!std::string{code_json["data"]["expires_at"].s()}.empty());

    const std::string reg_body =
        std::string{
            R"({"full_name":"Tran Van B","username":"new_cashier","phone":"0912345678",)"
            R"("password":"Cashier@1","confirmation":"Cashier@1","role":"THU_QUY","code":")"} +
        issued_code + R"("})";
    const crow::response reg_res = h.send(crow::HTTPMethod::POST, "/api/auth/register", reg_body);
    assert(reg_res.code == 201);
    assertAuthHeaders(reg_res);
    assert(parseJsonResponse(reg_res)["success"].b());
    assert(crow::get_header_value(reg_res.headers, "Set-Cookie").empty());

    // Newly registered cashier logs in and is blocked from issuing codes (403)
    const crow::response cashier_login =
        h.send(crow::HTTPMethod::POST, "/api/auth/login",
               R"({"username":"new_cashier","password":"Cashier@1"})");
    assert(cashier_login.code == 200);
    const std::string cashier_token =
        extractTokenFromSetCookie(crow::get_header_value(cashier_login.headers, "Set-Cookie"));

    const crow::response forbidden_code =
        h.send(crow::HTTPMethod::POST, "/api/auth/registration-codes", R"({"role":"BQT"})",
               "session_id=" + cashier_token);
    assert(forbidden_code.code == 403);
    assertAuthHeaders(forbidden_code);

    // Change password: wrong old pw -> 400 (no Set-Cookie), then valid -> 200 + ClearSession
    const crow::response wrong_old = h.send(
        crow::HTTPMethod::POST, "/api/auth/change-password",
        R"({"old_password":"Wrong@123","new_password":"NewPass@1","confirmation":"NewPass@1"})",
        "session_id=" + cashier_token);
    assert(wrong_old.code == 400);
    assert(crow::get_header_value(wrong_old.headers, "Set-Cookie").empty());

    const crow::response pw_ok = h.send(
        crow::HTTPMethod::POST, "/api/auth/change-password",
        R"({"old_password":"Cashier@1","new_password":"NewPass@1","confirmation":"NewPass@1"})",
        "session_id=" + cashier_token);
    assert(pw_ok.code == 200);
    assertAuthHeaders(pw_ok);
    assert(crow::get_header_value(pw_ok.headers, "Set-Cookie") ==
           "session_id=; HttpOnly; Path=/; SameSite=Lax; Max-Age=0");

    // Old session revoked after password change
    assert(h.send(crow::HTTPMethod::GET, "/api/auth/me", "", "session_id=" + cashier_token).code ==
           401);

    // Exception boundary: injected repo exception -> generic 500 JSON, no leaked e.what()
    h.fx.repo.throw_on_next_append_history = true;
    const crow::response boom = h.send(crow::HTTPMethod::POST, "/api/auth/login",
                                       R"({"username":"admin","password":"Admin@123"})");
    assert(boom.code == 500);
    assertAuthHeaders(boom);
    assert(crow::get_header_value(boom.headers, "Set-Cookie").empty());
    const auto boom_json = parseJsonResponse(boom);
    assert(!boom_json["success"].b());
    assert(boom.body.find("Injected DB failure") == std::string::npos);

    std::cout << "[PASS] testLockoutChangePasswordRegistrationAndErrorBoundary\n";
}

} // namespace

int main()
{
    testMalformedJsonAndTypeErrors();
    testLoginMeLogoutAndCookieSecurityFlags();
    testLockoutChangePasswordRegistrationAndErrorBoundary();
    std::cout << "All AuthRoutes Crow unit tests passed.\n";
    return 0;
}
