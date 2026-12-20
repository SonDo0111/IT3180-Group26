#include "core/auth_interface.hpp"
#include "core/types.hpp"
#include "fixtures/auth_test_fixtures.hpp"
#include "modules/auth/api/auth_controller.hpp"
#include "modules/auth/domain/auth_models.hpp"
#include "modules/auth/service/auth_service.hpp"

#include <atomic>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <iostream>
#include <optional>
#include <string>
#include <thread>
#include <variant>
#include <vector>

namespace {

using namespace it3180;
using namespace it3180::auth;
using namespace it3180::auth::test_fixtures;
using namespace std::chrono_literals;

void testHandleMeSuccessAndUnauthorized()
{
    AuthTestFixture fx;
    AuthController controller{fx.service};
    const Account admin = fx.seedAccount("admin", "Admin@123", Role::BQT);

    const LoginResult login = fx.service.login("admin", "Admin@123", std::nullopt, fx.now);
    assert(login.success && login.session_token.has_value());

    const AuthHttpResponse ok = controller.handleMe(*login.session_token, fx.now + 5min);
    assert(ok.status_code == 200);
    assert(ok.success);
    assert(ok.cookie.action == CookieAction::None);
    assert(std::holds_alternative<SessionInfo>(ok.data));
    const auto& info = std::get<SessionInfo>(ok.data);
    assert(info.username == "admin");
    assert(info.role == Role::BQT);

    // Empty, unknown, expired, and disabled-account sessions all return 401 with no cookie change
    for (const std::string& bad_token :
         {std::string{""}, std::string{"   "}, std::string{"nonexistent-token"}}) {
        const AuthHttpResponse unauth = controller.handleMe(bad_token, fx.now + 5min);
        assert(unauth.status_code == 401);
        assert(!unauth.success);
        assert(std::holds_alternative<std::monostate>(unauth.data));
        assert(unauth.cookie.action == CookieAction::None);
    }

    const AuthHttpResponse expired = controller.handleMe(*login.session_token, fx.now + 31min);
    assert(expired.status_code == 401);
    assert(!expired.success);
    assert(std::holds_alternative<std::monostate>(expired.data));

    fx.repo.setAccountStatus(admin.id, AccountStatus::Disabled);
    const AuthHttpResponse disabled = controller.handleMe(*login.session_token, fx.now + 1min);
    assert(disabled.status_code == 401);
    assert(!disabled.success);

    std::cout << "[PASS] testHandleMeSuccessAndUnauthorized\n";
}

void testHandleLoginSuccessAndAllErrorStatuses()
{
    AuthTestFixture fx;
    AuthController controller{fx.service};
    fx.seedAccount("admin", "Admin@123", Role::BQT);
    fx.seedAccount("disabled_user", "Pass@1234", Role::ThuQuy, AccountStatus::Disabled);

    // 400 InvalidInput
    const AuthHttpResponse bad_input =
        controller.handleLogin(LoginHttpRequest{"", "Admin@123"}, std::nullopt, fx.now);
    assert(bad_input.status_code == 400);
    assert(!bad_input.success);
    assert(std::holds_alternative<std::monostate>(bad_input.data));
    assert(bad_input.cookie.action == CookieAction::None);

    // 403 AccountDisabled
    const AuthHttpResponse disabled =
        controller.handleLogin(LoginHttpRequest{"disabled_user", "Pass@1234"}, "127.0.0.1", fx.now);
    assert(disabled.status_code == 403);
    assert(!disabled.success);
    assert(std::holds_alternative<std::monostate>(disabled.data));
    assert(disabled.cookie.action == CookieAction::None);

    // 409 Conflict (optimistic lock failure)
    fx.repo.force_next_account_update_conflict = true;
    const AuthHttpResponse conflict =
        controller.handleLogin(LoginHttpRequest{"admin", "Admin@123"}, "127.0.0.1", fx.now);
    assert(conflict.status_code == 409);
    assert(!conflict.success);
    assert(std::holds_alternative<std::monostate>(conflict.data));
    assert(conflict.cookie.action == CookieAction::None);

    // 200 Success + SetSession cookie + SessionInfo + source_info forwarded
    const AuthHttpResponse ok =
        controller.handleLogin(LoginHttpRequest{"admin", "Admin@123"}, "10.0.0.5", fx.now + 1min);
    assert(ok.status_code == 200);
    assert(ok.success);
    assert(ok.cookie.action == CookieAction::SetSession);
    assert(ok.cookie.session_token.has_value() && !ok.cookie.session_token->empty());
    assert(std::holds_alternative<SessionInfo>(ok.data));
    const auto& info = std::get<SessionInfo>(ok.data);
    assert(info.username == "admin");
    assert(info.role == Role::BQT);
    assert(!fx.repo.login_history.empty());
    assert(fx.repo.login_history.back().source_info == std::optional<std::string>{"10.0.0.5"});

    // 401 InvalidCredentials (4 failed attempts) -> 5th locks account with 423 + LockedAccountInfo
    for (int i = 0; i < 4; ++i) {
        const AuthHttpResponse wrong = controller.handleLogin(
            LoginHttpRequest{"admin", "Wrong@123"}, std::nullopt, fx.now + 2min + i * 1s);
        assert(wrong.status_code == 401);
        assert(!wrong.success);
        assert(std::holds_alternative<std::monostate>(wrong.data));
        assert(wrong.cookie.action == CookieAction::None);
    }

    const TimePoint lock_trigger_time = fx.now + 3min;
    const AuthHttpResponse locked_now = controller.handleLogin(
        LoginHttpRequest{"admin", "Wrong@123"}, std::nullopt, lock_trigger_time);
    assert(locked_now.status_code == 423);
    assert(!locked_now.success);
    assert(locked_now.cookie.action == CookieAction::None);
    assert(std::holds_alternative<LockedAccountInfo>(locked_now.data));
    assert(std::get<LockedAccountInfo>(locked_now.data).locked_until ==
           lock_trigger_time + AuthService::kLockoutDuration);

    // Subsequent login while locked also returns 423 with LockedAccountInfo
    const AuthHttpResponse still_locked = controller.handleLogin(
        LoginHttpRequest{"admin", "Admin@123"}, std::nullopt, lock_trigger_time + 5min);
    assert(still_locked.status_code == 423);
    assert(!still_locked.success);
    assert(std::holds_alternative<LockedAccountInfo>(still_locked.data));
    assert(std::get<LockedAccountInfo>(still_locked.data).locked_until ==
           lock_trigger_time + AuthService::kLockoutDuration);

    std::cout << "[PASS] testHandleLoginSuccessAndAllErrorStatuses\n";
}

void testHandleLogoutCookieDirectives()
{
    AuthTestFixture fx;
    AuthController controller{fx.service};
    fx.seedAccount("admin", "Admin@123", Role::BQT);

    const LoginResult login1 = fx.service.login("admin", "Admin@123", std::nullopt, fx.now);
    const LoginResult login2 = fx.service.login("admin", "Admin@123", std::nullopt, fx.now + 1min);
    assert(login1.success && login2.success);

    // 200 clears cookie
    const AuthHttpResponse ok = controller.handleLogout(*login1.session_token, fx.now + 2min);
    assert(ok.status_code == 200);
    assert(ok.success);
    assert(std::holds_alternative<std::monostate>(ok.data));
    assert(ok.cookie.action == CookieAction::ClearSession);

    // 401 (already logged out / unknown / empty) also clears cookie
    for (const std::string& stale_token :
         {*login1.session_token, std::string{"unknown"}, std::string{"   "}}) {
        const AuthHttpResponse stale = controller.handleLogout(stale_token, fx.now + 3min);
        assert(stale.status_code == 401);
        assert(!stale.success);
        assert(stale.cookie.action == CookieAction::ClearSession);
    }

    // 500 internal error leaves cookie untouched
    fx.repo.force_next_session_update_conflict = true;
    const AuthHttpResponse server_err =
        controller.handleLogout(*login2.session_token, fx.now + 4min);
    assert(server_err.status_code == 500);
    assert(!server_err.success);
    assert(server_err.cookie.action == CookieAction::None);

    std::cout << "[PASS] testHandleLogoutCookieDirectives\n";
}

void testHandleChangePasswordFlowAndCheckOrder()
{
    AuthTestFixture fx;
    AuthController controller{fx.service};
    fx.seedAccount("admin", "Admin@123", Role::BQT);

    // 401 on empty/whitespace token (must NOT consume rate-limit slots even if repeated > 5 times)
    for (int i = 0; i < 8; ++i) {
        const AuthHttpResponse empty_tok = controller.handleChangePassword(
            "   ", ChangePasswordHttpRequest{"Admin@123", "NewPass@123", "NewPass@123"}, fx.now);
        assert(empty_tok.status_code == 401);
        assert(!empty_tok.success);
        assert(empty_tok.cookie.action == CookieAction::None);
    }

    const LoginResult login = fx.service.login("admin", "Admin@123", std::nullopt, fx.now);
    assert(login.success && login.session_token.has_value());

    // Confirmation mismatch -> 400 before calling service / hasher
    const int verify_before_mismatch = fx.hasher.verify_calls;
    const AuthHttpResponse mismatch = controller.handleChangePassword(
        *login.session_token, ChangePasswordHttpRequest{"Admin@123", "NewPass@123", "Different@1"},
        fx.now + 1min);
    assert(mismatch.status_code == 400);
    assert(!mismatch.success);
    assert(mismatch.cookie.action == CookieAction::None);
    assert(fx.hasher.verify_calls == verify_before_mismatch);

    // Wrong old_password -> 400 (Q2: 401 is reserved strictly for missing/invalid/expired session)
    const AuthHttpResponse wrong_old = controller.handleChangePassword(
        *login.session_token, ChangePasswordHttpRequest{"Wrong@123", "NewPass@123", "NewPass@123"},
        fx.now + 2min);
    assert(wrong_old.status_code == 400);
    assert(!wrong_old.success);
    assert(wrong_old.cookie.action == CookieAction::None);

    // Unknown session token -> 401 without clearing cookie (Q4)
    const AuthHttpResponse unknown_tok = controller.handleChangePassword(
        "unknown-session-token",
        ChangePasswordHttpRequest{"Admin@123", "NewPass@123", "NewPass@123"}, fx.now + 2min);
    assert(unknown_tok.status_code == 401);
    assert(!unknown_tok.success);
    assert(unknown_tok.cookie.action == CookieAction::None);

    // Concurrent account update -> 409 without clearing cookie
    fx.repo.force_next_account_update_conflict = true;
    const AuthHttpResponse conflict = controller.handleChangePassword(
        *login.session_token, ChangePasswordHttpRequest{"Admin@123", "NewPass@123", "NewPass@123"},
        fx.now + 3min);
    assert(conflict.status_code == 409);
    assert(!conflict.success);
    assert(conflict.cookie.action == CookieAction::None);

    // Valid change-password -> 200 + ClearSession cookie + revokes active session
    const AuthHttpResponse ok = controller.handleChangePassword(
        *login.session_token, ChangePasswordHttpRequest{"Admin@123", "NewPass@123", "NewPass@123"},
        fx.now + 4min);
    assert(ok.status_code == 200);
    assert(ok.success);
    assert(ok.cookie.action == CookieAction::ClearSession);
    assert(controller.handleMe(*login.session_token, fx.now + 5min).status_code == 401);
    assert(controller
               .handleLogin(LoginHttpRequest{"admin", "NewPass@123"}, std::nullopt, fx.now + 5min)
               .status_code == 200);

    std::cout << "[PASS] testHandleChangePasswordFlowAndCheckOrder\n";
}

void testChangePasswordSlidingWindowRateLimitAndCap()
{
    AuthTestFixture fx;
    AuthController controller{fx.service};
    fx.seedAccount("admin", "Admin@123", Role::BQT);
    const LoginResult login = fx.service.login("admin", "Admin@123", std::nullopt, fx.now);
    assert(login.success && login.session_token.has_value());

    const TimePoint t0 = fx.now + 1min;
    const ChangePasswordHttpRequest wrong_old{"Wrong@123", "NewPass@123", "NewPass@123"};

    // 5 attempts at t0, t0+1m, t0+2m, t0+3m, t0+4m (mixing padded whitespace on token)
    for (int i = 0; i < 5; ++i) {
        const std::string token =
            (i % 2 == 0) ? *login.session_token : ("  " + *login.session_token + " \t");
        const AuthHttpResponse resp =
            controller.handleChangePassword(token, wrong_old, t0 + std::chrono::minutes{i});
        assert(resp.status_code == 400);
        assert(!resp.success);
    }

    // 6th attempt inside 15-minute window -> 429 before confirmation/service/hasher check
    const int verify_before_429 = fx.hasher.verify_calls;
    const AuthHttpResponse limited = controller.handleChangePassword(
        *login.session_token, ChangePasswordHttpRequest{"Admin@123", "NewPass@123", "Mismatch!"},
        t0 + 14min + 59s);
    assert(limited.status_code == 429);
    assert(!limited.success);
    assert(limited.cookie.action == CookieAction::None);
    assert(fx.hasher.verify_calls == verify_before_429);

    // At exactly t0 + 15min, the oldest attempt (t0) expires -> 1 slot opens (sliding window)
    const AuthHttpResponse reopened =
        controller.handleChangePassword(*login.session_token, wrong_old, t0 + 15min);
    assert(reopened.status_code == 400);

    // Immediate next attempt at t0 + 15min + 1s is blocked again (t0+1m..t0+4m + t0+15m = 5 active)
    const AuthHttpResponse blocked_again =
        controller.handleChangePassword(*login.session_token, wrong_old, t0 + 15min + 1s);
    assert(blocked_again.status_code == 429);

    // Bounded table cap (kMaxTrackedSessions = 1024) + sweep + fail-closed 429
    AuthTestFixture fx_cap;
    AuthController cap_controller{fx_cap.service};
    const ChangePasswordHttpRequest mismatch_req{"Old@1234", "NewPass@1", "Mismatch1"};
    const TimePoint cap_t0 = fx_cap.now;

    for (std::size_t i = 0; i < AuthController::kMaxTrackedSessions; ++i) {
        const AuthHttpResponse resp =
            cap_controller.handleChangePassword("tok-" + std::to_string(i), mismatch_req, cap_t0);
        assert(resp.status_code == 400);
    }

    // All 1024 entries still active at cap_t0 + 1min -> 1025th distinct token fails closed with 429
    const AuthHttpResponse cap_full =
        cap_controller.handleChangePassword("tok-overflow", mismatch_req, cap_t0 + 1min);
    assert(cap_full.status_code == 429);
    assert(!cap_full.success);

    // After window elapses (cap_t0 + 15min), sweep evicts expired entries and admits new token
    const AuthHttpResponse after_sweep = cap_controller.handleChangePassword(
        "tok-after-sweep", mismatch_req, cap_t0 + AuthController::kChangePasswordWindow);
    assert(after_sweep.status_code == 400);

    std::cout << "[PASS] testChangePasswordSlidingWindowRateLimitAndCap\n";
}

void testChangePasswordRateLimiterThreadSafety()
{
    AuthTestFixture fx;
    AuthController controller{fx.service};
    const ChangePasswordHttpRequest mismatch_req{"Old@1234", "NewPass@1", "Mismatch1"};

    constexpr int kThreads = 8;
    constexpr int kCallsPerThread = 4;
    std::atomic<int> count_400{0};
    std::atomic<int> count_429{0};

    std::vector<std::thread> workers{};
    workers.reserve(kThreads);
    for (int t = 0; t < kThreads; ++t) {
        workers.emplace_back([&]() {
            for (int c = 0; c < kCallsPerThread; ++c) {
                const AuthHttpResponse resp =
                    controller.handleChangePassword("shared-session-token", mismatch_req, fx.now);
                if (resp.status_code == 400) {
                    ++count_400;
                }
                else if (resp.status_code == 429) {
                    ++count_429;
                }
                else {
                    assert(false && "Unexpected status code in rate limiter concurrency test");
                }
            }
        });
    }
    for (auto& th : workers) {
        th.join();
    }

    assert(count_400.load() == static_cast<int>(AuthController::kChangePasswordMaxAttempts));
    assert(count_429.load() == (kThreads * kCallsPerThread) -
                                   static_cast<int>(AuthController::kChangePasswordMaxAttempts));

    std::cout << "[PASS] testChangePasswordRateLimiterThreadSafety\n";
}

void testHandleIssueRegistrationCodeRbacAndValidation()
{
    AuthTestFixture fx;
    AuthController controller{fx.service};
    fx.seedAccount("admin", "Admin@123", Role::BQT);
    fx.seedAccount("thuquy01", "Thuquy@123", Role::ThuQuy);

    const LoginResult bqt_login = fx.service.login("admin", "Admin@123", std::nullopt, fx.now);
    const LoginResult cashier_login =
        fx.service.login("thuquy01", "Thuquy@123", std::nullopt, fx.now);
    assert(bqt_login.success && cashier_login.success);

    // 201 Created for valid role (including trimmed role string)
    const TimePoint issue_time = fx.now + 2min;
    const AuthHttpResponse created =
        controller.handleIssueRegistrationCode(*bqt_login.session_token, "  THU_QUY ", issue_time);
    assert(created.status_code == 201);
    assert(created.success);
    assert(created.cookie.action == CookieAction::None);
    assert(std::holds_alternative<IssuedRegistrationCode>(created.data));
    const auto& issued = std::get<IssuedRegistrationCode>(created.data);
    assert(issued.code.size() == AuthService::kRegistrationCodeChars);
    assert(issued.role == Role::ThuQuy);
    assert(issued.expires_at == issue_time + AuthService::kRegistrationCodeTTL);

    // Valid role with unauthenticated -> 401; with ThuQuy -> 403
    assert(controller.handleIssueRegistrationCode("", "BQT", issue_time).status_code == 401);
    assert(controller.handleIssueRegistrationCode("unknown", "BQT", issue_time).status_code == 401);
    assert(controller.handleIssueRegistrationCode(*cashier_login.session_token, "BQT", issue_time)
               .status_code == 403);

    // Invalid role must still preserve 401 -> 403 -> 400 precedence
    const AuthHttpResponse unauth_bad_role =
        controller.handleIssueRegistrationCode("unknown", "ADMIN", issue_time);
    assert(unauth_bad_role.status_code == 401);
    assert(!unauth_bad_role.success);

    const AuthHttpResponse forbidden_bad_role =
        controller.handleIssueRegistrationCode(*cashier_login.session_token, "ADMIN", issue_time);
    assert(forbidden_bad_role.status_code == 403);
    assert(!forbidden_bad_role.success);

    const AuthHttpResponse bqt_bad_role =
        controller.handleIssueRegistrationCode(*bqt_login.session_token, "ADMIN", issue_time);
    assert(bqt_bad_role.status_code == 400);
    assert(!bqt_bad_role.success);
    assert(!bqt_bad_role.message.empty());

    // Code generation collision exhaustion -> 500 with success == false
    fx.repo.force_next_create_code_collisions =
        static_cast<int>(AuthService::kMaxCodeGenerationAttempts);
    const AuthHttpResponse gen_fail =
        controller.handleIssueRegistrationCode(*bqt_login.session_token, "BQT", issue_time + 1min);
    assert(gen_fail.status_code == 500);
    assert(!gen_fail.success);
    assert(std::holds_alternative<std::monostate>(gen_fail.data));

    std::cout << "[PASS] testHandleIssueRegistrationCodeRbacAndValidation\n";
}

void testHandleRegisterEndToEndAndErrors()
{
    AuthTestFixture fx;
    AuthController controller{fx.service};
    fx.seedAccount("admin", "Admin@123", Role::BQT);
    const LoginResult bqt_login = fx.service.login("admin", "Admin@123", std::nullopt, fx.now);
    assert(bqt_login.success && bqt_login.session_token.has_value());

    const TimePoint issue_time = fx.now + 1min;
    const AuthHttpResponse bqt_code_resp =
        controller.handleIssueRegistrationCode(*bqt_login.session_token, "BQT", issue_time);
    assert(bqt_code_resp.status_code == 201);
    const std::string bqt_code = std::get<IssuedRegistrationCode>(bqt_code_resp.data).code;

    const AuthHttpResponse tq_code_resp =
        controller.handleIssueRegistrationCode(*bqt_login.session_token, "THU_QUY", issue_time);
    assert(tq_code_resp.status_code == 201);
    const std::string tq_code = std::get<IssuedRegistrationCode>(tq_code_resp.data).code;

    // Confirmation mismatch -> 400 (does not consume code)
    const AuthHttpResponse mismatch = controller.handleRegister(
        RegisterHttpRequest{
            .full_name = "Nguyen Van A",
            .username = "new_bqt",
            .phone = "0912345678",
            .password = "Strong@123",
            .confirmation = "Other@123",
            .role = "BQT",
            .code = bqt_code,
        },
        issue_time + 5min);
    assert(mismatch.status_code == 400);
    assert(!mismatch.success);

    // Invalid role -> 400 (does not consume code)
    const AuthHttpResponse bad_role = controller.handleRegister(
        RegisterHttpRequest{
            .full_name = "Nguyen Van A",
            .username = "new_bqt",
            .phone = "0912345678",
            .password = "Strong@123",
            .confirmation = "Strong@123",
            .role = "SUPERADMIN",
            .code = bqt_code,
        },
        issue_time + 5min);
    assert(bad_role.status_code == 400);
    assert(!bad_role.success);

    // Successful registration with trimmed role -> 201 + no session cookie
    const AuthHttpResponse created = controller.handleRegister(
        RegisterHttpRequest{
            .full_name = "Nguyen Van A",
            .username = "  new_bqt  ",
            .phone = "0912345678",
            .password = "Strong@123",
            .confirmation = "Strong@123",
            .role = "  BQT ",
            .code = bqt_code,
        },
        issue_time + 10min);
    assert(created.status_code == 201);
    assert(created.success);
    assert(std::holds_alternative<std::monostate>(created.data));
    assert(created.cookie.action == CookieAction::None);

    // Newly created account can log in with Role::BQT
    const AuthHttpResponse new_login = controller.handleLogin(
        LoginHttpRequest{"new_bqt", "Strong@123"}, std::nullopt, issue_time + 11min);
    assert(new_login.status_code == 200);
    assert(std::get<SessionInfo>(new_login.data).role == Role::BQT);

    // Reusing consumed code -> 400
    const AuthHttpResponse reused = controller.handleRegister(
        RegisterHttpRequest{
            .full_name = "Nguyen Van B",
            .username = "another_bqt",
            .phone = "0912345679",
            .password = "Strong@123",
            .confirmation = "Strong@123",
            .role = "BQT",
            .code = bqt_code,
        },
        issue_time + 12min);
    assert(reused.status_code == 400);
    assert(!reused.success);

    // Duplicate username with valid fresh code -> 409 Conflict
    const AuthHttpResponse dup_user = controller.handleRegister(
        RegisterHttpRequest{
            .full_name = "Duplicate User",
            .username = "NEW_BQT",
            .phone = "0912345679",
            .password = "Strong@123",
            .confirmation = "Strong@123",
            .role = "THU_QUY",
            .code = tq_code,
        },
        issue_time + 12min);
    assert(dup_user.status_code == 409);
    assert(!dup_user.success);

    // Expired code (verifying `now` forwarding!) -> 400
    const AuthHttpResponse expired = controller.handleRegister(
        RegisterHttpRequest{
            .full_name = "Late User",
            .username = "late_user",
            .phone = "0912345679",
            .password = "Strong@123",
            .confirmation = "Strong@123",
            .role = "THU_QUY",
            .code = tq_code,
        },
        issue_time + AuthService::kRegistrationCodeTTL);
    assert(expired.status_code == 400);
    assert(!expired.success);

    std::cout << "[PASS] testHandleRegisterEndToEndAndErrors\n";
}

} // namespace

int main()
{
    testHandleMeSuccessAndUnauthorized();
    testHandleLoginSuccessAndAllErrorStatuses();
    testHandleLogoutCookieDirectives();
    testHandleChangePasswordFlowAndCheckOrder();
    testChangePasswordSlidingWindowRateLimitAndCap();
    testChangePasswordRateLimiterThreadSafety();
    testHandleIssueRegistrationCodeRbacAndValidation();
    testHandleRegisterEndToEndAndErrors();
    std::cout << "All AuthController unit tests passed.\n";
    return 0;
}
