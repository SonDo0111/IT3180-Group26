#include "modules/auth/api/auth_controller.hpp"

#include "core/auth_interface.hpp"
#include "core/types.hpp"
#include "modules/auth/domain/auth_models.hpp"
#include "modules/auth/service/auth_service.hpp"

#include <deque>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <variant>

namespace it3180::auth {

bool AuthController::allowChangePasswordAttempt(const std::string& normalized_token, TimePoint now)
{
    std::scoped_lock lock{rate_limit_mutex_};

    auto pruneExpired{[&](std::deque<TimePoint>& attempts) {
        while (!attempts.empty() && now - attempts.front() >= kChangePasswordWindow) {
            attempts.pop_front();
        }
    }};

    auto map_it{change_password_attempts_.find(normalized_token)};

    // Pruning step
    // Session Token Found
    if (map_it != change_password_attempts_.end()) {
        pruneExpired(map_it->second);
        if (map_it->second.size() >= kChangePasswordMaxAttempts) {
            return false;
        }
        map_it->second.push_back(now);
        return true;
    }

    // Session Token Not Found
    // The number of change password request exceed the rule
    if (change_password_attempts_.size() >= kMaxTrackedSessions) {
        // Pruning dead entry
        // If the number of dead entry pruned is 0 then return false
        if (!std::erase_if(change_password_attempts_,
                           [&](std::pair<const std::string, std::deque<TimePoint>>& entry) {
                               pruneExpired(entry.second);
                               return entry.second.empty();
                           })) {
            return false;
        }
    }

    change_password_attempts_.emplace(normalized_token, std::deque<TimePoint>{now});
    return true;
}

AuthHttpResponse AuthController::handleMe(std::string_view session_token, TimePoint now) const
{
    auto session_info_opt{service_.getSessionInfo(session_token, now)};
    if (!session_info_opt.has_value()) {
        return {
            .status_code = 401,
            .success = false,
            .message = "Authentication required or session expired.",
        };
    }

    return {
        .status_code = 200,
        .success = true,
        .message = "OK",
        .data = session_info_opt.value(),
    };
}

AuthHttpResponse AuthController::handleLogout(std::string_view session_token, TimePoint now)
{
    const Result result{service_.logout(session_token, now)};
    const int status_code{errorCodeToHttpStatus(result.code, 200)};
    const CookieDirective cookie = (status_code == 200 || status_code == 401)
                                       ? CookieDirective::clear()
                                       : CookieDirective::none();
    return {
        .status_code = status_code,
        .success = result.success,
        .message = result.message,
        .cookie = cookie,
    };
}

AuthHttpResponse AuthController::handleLogin(const LoginHttpRequest& login_request,
                                             std::optional<std::string> source_info, TimePoint now)
{
    const LoginResult login_result{service_.login(login_request.username, login_request.password,
                                                  std::move(source_info), now)};
    if (login_result.success) {
        // Domain invariant: a successful login must carry a non-empty token, username, and role.
        if (!login_result.session_token.has_value() || login_result.session_token->empty() ||
            !login_result.username.has_value() || !login_result.role.has_value()) {
            return {
                .status_code = 500,
                .success = false,
                .message = "Internal server error.",
            };
        }

        const std::string& session_token{login_result.session_token.value()};
        const SessionInfo session_info{login_result.username.value(), login_result.role.value()};
        return {
            .status_code = 200,
            .success = true,
            .message = login_result.message,
            .data = session_info,
            .cookie = CookieDirective::set(session_token),
        };
    }

    switch (login_result.error_code) {
        case AuthErrorCode::InvalidInput:
            return {.status_code = 400, .success = false, .message = login_result.message};
        case AuthErrorCode::InvalidCredentials:
        case AuthErrorCode::SessionExpired:
            return {.status_code = 401, .success = false, .message = login_result.message};
        case AuthErrorCode::AccountDisabled:
        case AuthErrorCode::Forbidden:
            return {.status_code = 403, .success = false, .message = login_result.message};
        case AuthErrorCode::AccountLocked:
            // Domain invariant: AccountLocked always carries locked_until; otherwise break to 500.
            if (login_result.locked_until.has_value()) {
                return {
                    .status_code = 423,
                    .success = false,
                    .message = login_result.message,
                    .data = LockedAccountInfo{login_result.locked_until.value()},
                };
            }
            break;
        case AuthErrorCode::Conflict:
            return {.status_code = 409, .success = false, .message = login_result.message};
        case AuthErrorCode::None:
            // Unexpected failed login without an error code; break to 500.
            break;
    }

    return {.status_code = 500, .success = false, .message = "Internal server error."};
}
// For me in 3 month: If you don't understand why we input 500 to errorToHttp, just remember in
// case we return kNone, it mean internal server error in this auth module
AuthHttpResponse AuthController::handleChangePassword(std::string_view session_token,
                                                      const ChangePasswordHttpRequest& request,
                                                      TimePoint now)
{
    const std::string normalized_token{trimCopy(session_token)};
    if (normalized_token.empty()) {
        return {
            .status_code = 401,
            .success = false,
            .message = "Authentication required or session expired.",
        };
    }

    if (!allowChangePasswordAttempt(normalized_token, now)) {
        return {
            .status_code = 429,
            .success = false,
            .message = "Too many password change attempts. Please try again later.",
        };
    }

    if (request.new_password != request.confirmation) {
        return {
            .status_code = 400,
            .success = false,
            .message = "New password confirmation does not match.",
        };
    }

    const Result result{
        service_.changePassword(normalized_token, request.old_password, request.new_password, now)};
    const int status_code{result.success ? 200 : errorCodeToHttpStatus(result.code, 500)};
    const CookieDirective cookie{(status_code == 200) ? CookieDirective::clear()
                                                      : CookieDirective::none()};
    return {
        .status_code = status_code,
        .success = result.success,
        .message = result.message,
        .cookie = cookie,
    };
}

AuthHttpResponse AuthController::handleIssueRegistrationCode(std::string_view session_token,
                                                             std::string_view raw_role,
                                                             TimePoint now)
{
    const auto role_opt{parseRole(trimCopy(raw_role))};
    if (!role_opt.has_value()) {
        // Enforce 401 -> 403 -> 400 on invalid roles without adding DB reads to the happy path.
        const auto session_info_opt{service_.getSessionInfo(session_token, now)};
        if (!session_info_opt.has_value()) {
            return {
                .status_code = 401,
                .success = false,
                .message = "Authentication required or session expired.",
            };
        }
        if (session_info_opt->role != Role::BQT) {
            return {
                .status_code = 403,
                .success = false,
                .message = "You do not have permission to issue registration codes.",
            };
        }
        return {
            .status_code = 400,
            .success = false,
            .message = "Invalid role. Allowed values: 'BQT' or 'THU_QUY'.",
        };
    }

    const std::variant<IssuedRegistrationCode, Result> registration_code_var{
        service_.issueRegistrationCode(session_token, role_opt.value(), now)};

    if (std::holds_alternative<IssuedRegistrationCode>(registration_code_var)) {
        return {
            .status_code = 201,
            .success = true,
            .message = "Registration code created.",
            .data = std::get<IssuedRegistrationCode>(registration_code_var),
        };
    }

    const auto& result{std::get<Result>(registration_code_var)};
    const int status_code{errorCodeToHttpStatus(result.code, 500)};
    return {
        .status_code = status_code,
        .success = false,
        .message = result.message,
    };
}

AuthHttpResponse AuthController::handleRegister(const RegisterHttpRequest& register_request,
                                                TimePoint now)
{

    if (register_request.password != register_request.confirmation) {
        return {
            .status_code = 400,
            .success = false,
            .message = "Password confirmation does not match.",
        };
    }
    const auto role_opt{parseRole(trimCopy(register_request.role))};
    if (!role_opt.has_value()) {

        return {
            .status_code = 400,
            .success = false,
            .message = "Invalid role. Allowed values: 'BQT' or 'THU_QUY'.",
        };
    }

    const RegisterAccountRequest request{.username = trimCopy(register_request.username),
                                         .password = register_request.password,
                                         .role = role_opt.value(),
                                         .full_name = register_request.full_name,
                                         .phone = register_request.phone,
                                         .registration_code = register_request.code};

    const Result result{service_.registerAccount(request, now)};
    const int status_code{(result.success) ? 201 : errorCodeToHttpStatus(result.code, 500)};
    return {.status_code = status_code, .success = result.success, .message = result.message};
}
} // namespace it3180::auth
