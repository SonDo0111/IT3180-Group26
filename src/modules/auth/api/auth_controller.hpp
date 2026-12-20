#pragma once

#include "core/auth_interface.hpp"
#include "core/types.hpp"
#include "modules/auth/domain/auth_models.hpp"
#include "modules/auth/service/auth_service.hpp"

#include <chrono>
#include <cstddef>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>

namespace it3180::auth {

struct LoginHttpRequest {
    std::string username{};
    std::string password{};
};

struct ChangePasswordHttpRequest {
    std::string old_password{};
    std::string new_password{};
    std::string confirmation{};
};

struct RegisterHttpRequest {
    std::string full_name{};
    std::string username{};
    std::string phone{};
    std::string password{};
    std::string confirmation{};
    std::string role{};
    std::string code{};
};

enum class CookieAction {
    None,
    SetSession,
    ClearSession,
};

struct CookieDirective {
    CookieAction action{CookieAction::None};
    std::optional<std::string> session_token{std::nullopt};

    static CookieDirective none() { return CookieDirective{}; }

    static CookieDirective set(std::string token)
    {
        return CookieDirective{CookieAction::SetSession, std::move(token)};
    }

    static CookieDirective clear()
    {
        return CookieDirective{CookieAction::ClearSession, std::nullopt};
    }
};

struct LockedAccountInfo {
    TimePoint locked_until{};
};

using AuthResponseData =
    std::variant<std::monostate, SessionInfo, LockedAccountInfo, IssuedRegistrationCode>;

struct AuthHttpResponse {
    int status_code{200};
    bool success{false};
    std::string message{};
    AuthResponseData data{};
    CookieDirective cookie{};
};

class AuthController {
public:
    static constexpr std::size_t kChangePasswordMaxAttempts{5};
    static constexpr std::chrono::minutes kChangePasswordWindow{15};
    static constexpr std::size_t kMaxTrackedSessions{1024};

    explicit AuthController(AuthService& service) : service_{service} {}

    AuthController(const AuthController&) = delete;
    AuthController& operator=(const AuthController&) = delete;
    AuthController(AuthController&&) = delete;
    AuthController& operator=(AuthController&&) = delete;

    AuthHttpResponse handleMe(std::string_view session_token,
                              TimePoint now = std::chrono::system_clock::now()) const;
    AuthHttpResponse handleLogin(const LoginHttpRequest& login_request,
                                 std::optional<std::string> source_info = std::nullopt,
                                 TimePoint now = std::chrono::system_clock::now());
    AuthHttpResponse handleLogout(std::string_view session_token,
                                  TimePoint now = std::chrono::system_clock::now());
    AuthHttpResponse handleIssueRegistrationCode(std::string_view session_token,
                                                 std::string_view raw_role,
                                                 TimePoint now = std::chrono::system_clock::now());
    AuthHttpResponse handleRegister(const RegisterHttpRequest& register_request,
                                    TimePoint now = std::chrono::system_clock::now());
    AuthHttpResponse handleChangePassword(std::string_view session_token,
                                          const ChangePasswordHttpRequest& request,
                                          TimePoint now = std::chrono::system_clock::now());

private:
    bool allowChangePasswordAttempt(const std::string& normalized_token, TimePoint now);

    AuthService& service_;
    std::mutex rate_limit_mutex_{};
    std::unordered_map<std::string, std::deque<TimePoint>> change_password_attempts_{};
};
} // namespace it3180::auth
