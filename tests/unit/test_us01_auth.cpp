#include "core/types.hpp"
#include "fixtures/auth_test_fixtures.hpp"
#include "modules/auth/domain/auth_models.hpp"
#include "modules/auth/infra/bcrypt_password_hasher.hpp"
#include "modules/auth/service/auth_service.hpp"

#include <cassert>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

using namespace it3180;
using namespace it3180::auth;
using namespace it3180::auth::test_fixtures;
using namespace std::chrono_literals;

void testLoginSuccessAndAudit()
{
    AuthTestFixture fx;
    const Account admin = fx.seedAccount("admin", "Secret123!", Role::BQT);

    const LoginResult res = fx.service.login("  admin  ", "Secret123!", "127.0.0.1", fx.now);

    assert(res.success);
    assert(res.error_code == AuthErrorCode::None);
    assert(res.session_token.has_value());
    assert(res.account_id == admin.id);
    assert(res.username == "admin");
    assert(res.role == Role::BQT);

    const auto session = fx.repo.findSessionById(*res.session_token);
    assert(session.has_value());
    assert(session->status == SessionStatus::Active);
    assert(!session->ended_at.has_value());

    assert(fx.repo.login_history.size() == 1);
    assert(fx.repo.login_history[0].account_id == admin.id);
    assert(fx.repo.login_history[0].attempted_username == "admin");
    assert(fx.repo.login_history[0].result == LoginHistoryResult::Success);
    assert(fx.repo.login_history[0].source_info == "127.0.0.1");

    std::cout << "[PASS] testLoginSuccessAndAudit\n";
}

void testLoginUnknownUserUsesDummyHash()
{
    AuthTestFixture fx;

    const LoginResult res = fx.service.login("ghost_user", "AnyPassword123", std::nullopt, fx.now);

    assert(!res.success);
    assert(res.error_code == AuthErrorCode::InvalidCredentials);
    assert(!res.session_token.has_value());

    assert(fx.hasher.verify_calls == 1);

    assert(fx.repo.login_history.size() == 1);
    assert(!fx.repo.login_history[0].account_id.has_value());
    assert(fx.repo.login_history[0].attempted_username == "ghost_user");
    assert(fx.repo.login_history[0].result == LoginHistoryResult::FailedInvalidCredentials);

    std::cout << "[PASS] testLoginUnknownUserUsesDummyHash\n";
}

void testLockoutAndLazyUnlock()
{
    AuthTestFixture fx;
    fx.seedAccount("thuquy01", "CorrectPass!", Role::ThuQuy);

    for (int i = 0; i < 4; ++i) {
        const LoginResult r = fx.service.login("thuquy01", "WrongPass", std::nullopt, fx.now);
        assert(!r.success);
        assert(r.error_code == AuthErrorCode::InvalidCredentials);
        fx.now += 1min;
    }

    const TimePoint lock_time = fx.now;
    const LoginResult fifth = fx.service.login("thuquy01", "WrongPass", std::nullopt, fx.now);
    assert(!fifth.success);
    assert(fifth.error_code == AuthErrorCode::AccountLocked);
    assert(fifth.locked_until == lock_time + 15min);

    fx.now += 14min;
    const LoginResult still_locked =
        fx.service.login("thuquy01", "CorrectPass!", std::nullopt, fx.now);
    assert(!still_locked.success);
    assert(still_locked.error_code == AuthErrorCode::AccountLocked);
    assert(fx.repo.login_history.back().result == LoginHistoryResult::FailedAccountLocked);

    fx.now += 1min;
    const LoginResult unlocked = fx.service.login("thuquy01", "CorrectPass!", std::nullopt, fx.now);
    assert(unlocked.success);
    assert(unlocked.session_token.has_value());

    const auto updated = fx.repo.findAccountByUsername("thuquy01");
    assert(updated.has_value());
    assert(updated->status == AccountStatus::Active);
    assert(updated->failed_attempt_count == 0);
    assert(!updated->locked_until.has_value());

    std::cout << "[PASS] testLockoutAndLazyUnlock\n";
}

void testInvalidInputDoesNotWriteHistory()
{
    AuthTestFixture fx;
    fx.seedAccount("admin", "Secret123!", Role::BQT);

    const std::string too_long_user(AuthService::kMaxUsernameBytes + 1, 'a');
    const std::string too_long_pass(AuthService::kMaxPasswordBytes + 1, 'p');
    const std::string nul_user{"adm\0in", 6};

    const LoginResult empty_user = fx.service.login("", "Secret123!", std::nullopt, fx.now);
    const LoginResult blank_user = fx.service.login("   \t  ", "Secret123!", std::nullopt, fx.now);
    const LoginResult long_user =
        fx.service.login(too_long_user, "Secret123!", std::nullopt, fx.now);
    const LoginResult embedded_nul = fx.service.login(nul_user, "Secret123!", std::nullopt, fx.now);
    const LoginResult empty_pass = fx.service.login("admin", "", std::nullopt, fx.now);
    const LoginResult long_pass = fx.service.login("admin", too_long_pass, std::nullopt, fx.now);

    for (const auto& res :
         {empty_user, blank_user, long_user, embedded_nul, empty_pass, long_pass}) {
        assert(!res.success);
        assert(res.error_code == AuthErrorCode::InvalidInput);
        assert(!res.session_token.has_value());
    }

    assert(fx.repo.login_history.empty());
    assert(fx.hasher.verify_calls == 0);

    std::cout << "[PASS] testInvalidInputDoesNotWriteHistory\n";
}

void testDisabledAccountRejected()
{
    AuthTestFixture fx;
    const Account disabled =
        fx.seedAccount("user_disabled", "Password@123", Role::ThuQuy, AccountStatus::Disabled);

    const LoginResult res = fx.service.login("user_disabled", "Password@123", std::nullopt, fx.now);

    assert(!res.success);
    assert(res.error_code == AuthErrorCode::AccountDisabled);
    assert(!res.session_token.has_value());
    assert(fx.repo.login_history.size() == 1);
    assert(fx.repo.login_history[0].account_id == disabled.id);
    assert(fx.repo.login_history[0].result == LoginHistoryResult::FailedAccountDisabled);

    std::cout << "[PASS] testDisabledAccountRejected\n";
}

void testSlidingWindowResetsAfter15Minutes()
{
    AuthTestFixture fx;
    fx.seedAccount("thuquy01", "CorrectPass!", Role::ThuQuy);

    for (int i = 0; i < 4; ++i) {
        const LoginResult r = fx.service.login("thuquy01", "WrongPass", std::nullopt, fx.now);
        assert(!r.success);
        assert(r.error_code == AuthErrorCode::InvalidCredentials);
    }

    fx.now += 16min;

    const LoginResult after_window =
        fx.service.login("thuquy01", "WrongPass", std::nullopt, fx.now);
    assert(!after_window.success);
    assert(after_window.error_code == AuthErrorCode::InvalidCredentials);

    const auto acc = fx.repo.findAccountByUsername("thuquy01");
    assert(acc.has_value());
    assert(acc->status == AccountStatus::Active);
    assert(acc->failed_attempt_count == 1);
    assert(!acc->locked_until.has_value());

    std::cout << "[PASS] testSlidingWindowResetsAfter15Minutes\n";
}

void testLogoutAndSessionIdleTimeout()
{
    AuthTestFixture fx;
    fx.seedAccount("admin", "Secret123!", Role::BQT);

    const LoginResult login1 = fx.service.login("admin", "Secret123!", std::nullopt, fx.now);
    assert(login1.success && login1.session_token.has_value());

    fx.now += 5min;
    const Result out1 = fx.service.logout(*login1.session_token, fx.now);
    assert(out1.success);

    const auto ended_session = fx.repo.findSessionById(*login1.session_token);
    assert(ended_session.has_value());
    assert(ended_session->status == SessionStatus::LoggedOut);
    assert(ended_session->ended_at.has_value());

    const Result out_again = fx.service.logout(*login1.session_token, fx.now);
    assert(!out_again.success);
    assert(out_again.code == ErrorCode::kUnauthorized);

    const LoginResult login2 = fx.service.login("admin", "Secret123!", std::nullopt, fx.now);
    assert(login2.success && login2.session_token.has_value());

    fx.now += 31min;
    assert(!fx.service.getSessionInfo(*login2.session_token, fx.now).has_value());

    const Result auth_after_idle =
        fx.service.authorizeAction(*login2.session_token, Permission::ViewHousehold, fx.now);
    assert(!auth_after_idle.success);
    assert(auth_after_idle.code == ErrorCode::kUnauthorized);

    const auto expired_session = fx.repo.findSessionById(*login2.session_token);
    assert(expired_session.has_value());
    assert(expired_session->status == SessionStatus::Expired);
    assert(expired_session->ended_at.has_value());

    const LoginResult login3 = fx.service.login("admin", "Secret123!", std::nullopt, fx.now);
    assert(login3.success && login3.session_token.has_value());

    for (int step = 0; step < 24; ++step) {
        fx.now += 20min;
        const Result keep_alive =
            fx.service.authorizeAction(*login3.session_token, Permission::ViewHousehold, fx.now);
        assert(keep_alive.success);
    }

    fx.now += 1min;
    assert(!fx.service.getSessionInfo(*login3.session_token, fx.now).has_value());
    const Result auth_after_abs =
        fx.service.authorizeAction(*login3.session_token, Permission::ViewHousehold, fx.now);
    assert(!auth_after_abs.success);
    assert(auth_after_abs.code == ErrorCode::kUnauthorized);

    const auto abs_expired = fx.repo.findSessionById(*login3.session_token);
    assert(abs_expired.has_value());
    assert(abs_expired->status == SessionStatus::Expired);
    assert(abs_expired->ended_at == fx.now);

    std::cout << "[PASS] testLogoutAndSessionIdleTimeout\n";
}

void testRbacAuthorizeAction()
{
    AuthTestFixture fx;
    fx.seedAccount("admin", "Admin@123", Role::BQT);
    fx.seedAccount("thuquy01", "Thuquy@123", Role::ThuQuy);

    const LoginResult bqt_login = fx.service.login("admin", "Admin@123", std::nullopt, fx.now);
    const LoginResult cashier_login =
        fx.service.login("thuquy01", "Thuquy@123", std::nullopt, fx.now);
    assert(bqt_login.success && bqt_login.session_token.has_value());
    assert(cashier_login.success && cashier_login.session_token.has_value());

    const auto bqt_info = fx.service.getSessionInfo(*bqt_login.session_token, fx.now);
    assert(bqt_info.has_value());
    assert(bqt_info->username == "admin");
    assert(bqt_info->role == Role::BQT);

    const Result bqt_manage =
        fx.service.authorizeAction(*bqt_login.session_token, Permission::ManageHousehold, fx.now);
    assert(bqt_manage.success);

    const Result cashier_view =
        fx.service.authorizeAction(*cashier_login.session_token, Permission::ViewHousehold, fx.now);
    assert(cashier_view.success);

    const Result cashier_manage = fx.service.authorizeAction(*cashier_login.session_token,
                                                             Permission::ManageHousehold, fx.now);
    assert(!cashier_manage.success);
    assert(cashier_manage.code == ErrorCode::kForbidden);

    const Result missing_tok = fx.service.authorizeAction("   ", Permission::ViewHousehold, fx.now);
    assert(!missing_tok.success);
    assert(missing_tok.code == ErrorCode::kUnauthorized);

    const Result unknown_tok =
        fx.service.authorizeAction("non-existent-session", Permission::ViewHousehold, fx.now);
    assert(!unknown_tok.success);
    assert(unknown_tok.code == ErrorCode::kUnauthorized);

    std::cout << "[PASS] testRbacAuthorizeAction\n";
}

void testOptimisticLockConflict()
{
    AuthTestFixture fx;
    fx.seedAccount("admin", "Admin@123", Role::BQT);

    fx.repo.force_next_account_update_conflict = true;
    const LoginResult res = fx.service.login("admin", "Admin@123", std::nullopt, fx.now);

    assert(!res.success);
    assert(res.error_code == AuthErrorCode::Conflict);
    assert(!res.session_token.has_value());
    assert(fx.repo.login_history.empty());
    assert(fx.repo.active_write_tx_count == 0);
    assert(fx.repo.total_write_tx_committed == 0);

    std::cout << "[PASS] testOptimisticLockConflict\n";
}

void testAtomicRollbackOnMidTransactionFailure()
{
    AuthTestFixture fx;
    const Account admin = fx.seedAccount("admin", "Admin@123", Role::BQT);

    assert(!fx.service.login("admin", "WrongPass", std::nullopt, fx.now).success);
    assert(!fx.service.login("admin", "WrongPass", std::nullopt, fx.now).success);
    const auto before = fx.repo.findAccountById(admin.id);
    assert(before.has_value());
    assert(before->failed_attempt_count == 2);
    const std::int32_t version_before = before->version;
    const std::size_t history_before = fx.repo.login_history.size();

    fx.repo.throw_on_next_append_history = true;
    bool threw = false;
    try {
        (void)fx.service.login("admin", "Admin@123", "127.0.0.1", fx.now);
    }
    catch (const std::runtime_error&) {
        threw = true;
    }
    assert(threw);
    assert(fx.repo.active_write_tx_count == 0);

    const auto after = fx.repo.findAccountById(admin.id);
    assert(after.has_value());
    assert(after->version == version_before);
    assert(after->failed_attempt_count == 2);
    assert(!fx.repo.findSessionById("sess-1").has_value());
    assert(fx.repo.login_history.size() == history_before);

    std::cout << "[PASS] testAtomicRollbackOnMidTransactionFailure\n";
}

void testBcryptRunsOutsideWriteTransaction()
{
    AuthTestFixture fx;
    fx.seedAccount("admin", "Admin@123", Role::BQT);

    bool saw_open_tx_during_bcrypt = false;
    fx.hasher.on_verify = [&]() {
        if (fx.repo.active_write_tx_count > 0) {
            saw_open_tx_during_bcrypt = true;
        }
    };

    const LoginResult ok = fx.service.login("admin", "Admin@123", "127.0.0.1", fx.now);
    assert(ok.success);
    const LoginResult ghost = fx.service.login("ghost_user", "WrongPass", "127.0.0.1", fx.now);
    assert(!ghost.success);

    assert(!saw_open_tx_during_bcrypt);
    assert(fx.hasher.verify_calls == 2);
    assert(fx.repo.active_write_tx_count == 0);
    assert(fx.repo.total_write_tx_opened == 2);
    assert(fx.repo.total_write_tx_committed == 2);

    std::cout << "[PASS] testBcryptRunsOutsideWriteTransaction\n";
}

void testAuthorizeActionConcurrentLogoutAndDisabledAccount()
{
    AuthTestFixture fx;
    const Account cashier = fx.seedAccount("thuquy01", "Thuquy@123", Role::ThuQuy);
    const LoginResult login = fx.service.login("thuquy01", "Thuquy@123", std::nullopt, fx.now);
    assert(login.success && login.session_token.has_value());

    fx.repo.force_next_session_update_conflict = true;
    const Result raced =
        fx.service.authorizeAction(*login.session_token, Permission::ViewHousehold, fx.now + 1min);
    assert(!raced.success);
    assert(raced.code == ErrorCode::kUnauthorized);
    assert(fx.repo.active_write_tx_count == 0);

    fx.repo.setAccountStatus(cashier.id, AccountStatus::Disabled);
    const Result disabled_res = fx.service.authorizeAction(
        *login.session_token, Permission::ManageHousehold, fx.now + 2min);
    assert(!disabled_res.success);
    assert(disabled_res.code == ErrorCode::kUnauthorized);

    std::cout << "[PASS] testAuthorizeActionConcurrentLogoutAndDisabledAccount\n";
}

void testBcryptPasswordHasher()
{
    BcryptPasswordHasher default_hasher{10};
    constexpr std::string_view kAdminSeedHash =
        "$2b$10$C0D7gk4H0eaNZXm8vBb35OKx7pNV/9NbtDcBjsus7fEcGyaeIu0Aq";
    constexpr std::string_view kThuQuySeedHash =
        "$2b$10$GznMC36qB7tiO1lfTq.Xr.Ehm3Nvbq277JEprgindLn5AANCgb6Qu";
    constexpr std::string_view kCommonSeedHash =
        "$2b$10$2baUveKB1NMeCiTDbvrByegG2AAayLwQ3XCL84rzjcZwK9iEIujei";

    assert(default_hasher.verify("Admin@123", kAdminSeedHash));
    assert(!default_hasher.verify("admin@123", kAdminSeedHash));
    assert(default_hasher.verify("Thuquy@123", kThuQuySeedHash));
    assert(default_hasher.verify("Password@123", kCommonSeedHash));

    const BcryptPasswordHasher fast_hasher{4};
    const std::string h1 = fast_hasher.hash("MyPass@123");
    const std::string h2 = fast_hasher.hash("MyPass@123");
    assert(h1.size() == 60);
    assert(h1.starts_with("$2b$04$"));
    assert(h1 != h2);
    assert(fast_hasher.verify("MyPass@123", h1));
    assert(fast_hasher.verify("MyPass@123", h2));
    assert(!fast_hasher.verify("WrongPass", h1));

    assert(!fast_hasher.verify("MyPass@123", "$1$saltsalt$abcdefghijklmnopqrstuv"));
    assert(!fast_hasher.verify("MyPass@123", "$6$saltsalt$abcdefghijklmnopqrstuv"));
    assert(!fast_hasher.verify("MyPass@123", "MyPass@123"));
    assert(!fast_hasher.verify("", h1));
    assert(!fast_hasher.verify(std::string(73, 'x'), h1));

    const std::string_view embedded_nul_pw{"abc\0def", 7};
    const std::string_view embedded_nul_hash{"$2b$04$abc\0def", 14};
    assert(!fast_hasher.verify(embedded_nul_pw, h1));
    assert(!fast_hasher.verify("MyPass@123", embedded_nul_hash));

    const std::string max_len_pw(72, 'Z');
    const std::string max_len_hash = fast_hasher.hash(max_len_pw);
    assert(fast_hasher.verify(max_len_pw, max_len_hash));

    bool threw_cost_low = false;
    try {
        (void)BcryptPasswordHasher{3};
    }
    catch (const std::invalid_argument&) {
        threw_cost_low = true;
    }
    assert(threw_cost_low);

    bool threw_cost_high = false;
    try {
        (void)BcryptPasswordHasher{32};
    }
    catch (const std::invalid_argument&) {
        threw_cost_high = true;
    }
    assert(threw_cost_high);

    const std::string over_max_pw(73, 'a');
    for (std::string_view bad_pw :
         {std::string_view{}, embedded_nul_pw, std::string_view{over_max_pw}}) {
        bool threw_bad_pw = false;
        try {
            (void)fast_hasher.hash(bad_pw);
        }
        catch (const std::invalid_argument&) {
            threw_bad_pw = true;
        }
        assert(threw_bad_pw);
    }

    FakeAuthRepository repo;
    FakeTokenCryptoProvider crypto;
    const TimePoint now{std::chrono::hours{24 * 365 * 56}};
    repo.insertAccount(Account{
        .id = 1,
        .username = "admin",
        .password_hash = std::string{kAdminSeedHash},
        .role = Role::BQT,
        .status = AccountStatus::Active,
        .version = 1,
        .created_at = now,
        .updated_at = now,
    });
    AuthService real_hash_service{repo, default_hasher, crypto};
    const LoginResult ok_login = real_hash_service.login("admin", "Admin@123", "127.0.0.1", now);
    assert(ok_login.success);
    const LoginResult ghost_login =
        real_hash_service.login("unknown_user", "Admin@123", "127.0.0.1", now);
    assert(!ghost_login.success);
    assert(ghost_login.error_code == AuthErrorCode::InvalidCredentials);

    std::cout << "[PASS] testBcryptPasswordHasher\n";
}

} // namespace

int main()
{
    testLoginSuccessAndAudit();
    testLoginUnknownUserUsesDummyHash();
    testLockoutAndLazyUnlock();
    testInvalidInputDoesNotWriteHistory();
    testDisabledAccountRejected();
    testSlidingWindowResetsAfter15Minutes();
    testLogoutAndSessionIdleTimeout();
    testRbacAuthorizeAction();
    testOptimisticLockConflict();
    testAtomicRollbackOnMidTransactionFailure();
    testBcryptRunsOutsideWriteTransaction();
    testAuthorizeActionConcurrentLogoutAndDisabledAccount();
    testBcryptPasswordHasher();

    std::cout << "=== ALL 13 US-01 AUTH UNIT TESTS PASSED ===\n";
    return 0;
}
