#include "core/types.hpp"
#include "fixtures/auth_test_fixtures.hpp"
#include "modules/auth/domain/auth_models.hpp"
#include "modules/auth/service/auth_service.hpp"

#include <cassert>
#include <chrono>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace {

using namespace it3180;
using namespace it3180::auth;
using namespace it3180::auth::test_fixtures;
using namespace std::chrono_literals;

void testChangePasswordSuccessAndRevokesAllSessions()
{
    AuthTestFixture fx;
    const Account admin = fx.seedAccount("admin", "admin123", Role::BQT); // Legacy weak password
    const Account cashier = fx.seedAccount("thuquy01", "Thuquy@123", Role::ThuQuy);

    const LoginResult admin_s1 = fx.service.login("admin", "admin123", std::nullopt, fx.now);
    const LoginResult admin_s2 = fx.service.login("admin", "admin123", std::nullopt, fx.now + 1min);
    const LoginResult admin_s3 = fx.service.login("admin", "admin123", std::nullopt, fx.now + 2min);
    const LoginResult cashier_s1 =
        fx.service.login("thuquy01", "Thuquy@123", std::nullopt, fx.now + 2min);
    assert(admin_s1.success && admin_s2.success && admin_s3.success && cashier_s1.success);

    assert(fx.service.logout(*admin_s3.session_token, fx.now + 3min).success);

    const TimePoint change_time = fx.now + 5min;
    const Result changed = fx.service.changePassword("  " + *admin_s1.session_token + "  ",
                                                     "admin123", "NewAdmin2026", change_time);
    assert(changed.success);
    assert(changed.code == ErrorCode::kNone);

    const auto s1_after = fx.repo.findSessionById(*admin_s1.session_token);
    const auto s2_after = fx.repo.findSessionById(*admin_s2.session_token);
    const auto s3_after = fx.repo.findSessionById(*admin_s3.session_token);
    const auto cashier_after = fx.repo.findSessionById(*cashier_s1.session_token);
    assert(s1_after.has_value() && s1_after->status == SessionStatus::Revoked &&
           s1_after->ended_at == change_time);
    assert(s2_after.has_value() && s2_after->status == SessionStatus::Revoked &&
           s2_after->ended_at == change_time);
    assert(s3_after.has_value() && s3_after->status == SessionStatus::LoggedOut);
    assert(cashier_after.has_value() && cashier_after->status == SessionStatus::Active);

    assert(!fx.service.getSessionInfo(*admin_s1.session_token, change_time + 1min).has_value());
    assert(!fx.service
                .authorizeAction(*admin_s2.session_token, Permission::ViewHousehold,
                                 change_time + 1min)
                .success);

    const auto admin_after = fx.repo.findAccountById(admin.id);
    assert(admin_after.has_value() && admin_after->updated_at == change_time);
    assert(!fx.service.login("admin", "admin123", std::nullopt, change_time + 1min).success);
    assert(fx.service.login("admin", "NewAdmin2026", std::nullopt, change_time + 2min).success);

    (void)cashier;
    std::cout << "[PASS] testChangePasswordSuccessAndRevokesAllSessions\n";
}

void testChangePasswordPolicyAndUnicodeRules()
{
    AuthTestFixture fx;
    fx.seedAccount("admin", "CurrentPass1", Role::BQT);
    const LoginResult login = fx.service.login("admin", "CurrentPass1", std::nullopt, fx.now);
    assert(login.success && login.session_token.has_value());
    const std::string token = *login.session_token;
    const int verify_before = fx.hasher.verify_calls;

    const Result empty_cur = fx.service.changePassword(token, "", "ValidPass1", fx.now);
    assert(!empty_cur.success && empty_cur.code == ErrorCode::kInvalidInput);

    const std::string over_max(AuthService::kMaxPasswordBytes + 1, 'A');
    const Result long_cur = fx.service.changePassword(token, over_max, "ValidPass1", fx.now);
    assert(!long_cur.success && long_cur.code == ErrorCode::kInvalidInput);

    const std::string embedded_nul{"Abcd1234\0xyz", 12};
    const std::string over_max_valid = "Aa1" + std::string(AuthService::kMaxPasswordBytes - 2, 'x');
    const std::vector<std::string> bad_new_passwords = {
        "",
        "Ab1cdef",      // 7 chars
        "abcdefgh1",    // no uppercase
        "ABCDEFGH1",    // no lowercase
        "Abcdefgh",     // no digit
        "ĂăĐA1",        // 5 Unicode code points (8 UTF-8 bytes) -> must fail min 8 code points
        over_max_valid, // 73 bytes -> exceeds bcrypt cap
        embedded_nul,   // embedded NUL byte
        "CurrentPass1", // identical to current_password
    };
    for (const auto& bad : bad_new_passwords) {
        const Result res = fx.service.changePassword(token, "CurrentPass1", bad, fx.now);
        assert(!res.success);
        assert(res.code == ErrorCode::kInvalidInput);
    }

    assert(fx.hasher.verify_calls == verify_before);

    const Result zero_digit = fx.service.changePassword(token, "CurrentPass1", "Password0", fx.now);
    assert(zero_digit.success);

    const LoginResult login2 = fx.service.login("admin", "Password0", std::nullopt, fx.now + 1min);
    assert(login2.success && login2.session_token.has_value());
    const Result utf8_ok = fx.service.changePassword(*login2.session_token, "Password0",
                                                     "Mat Khau Đẹp 1", fx.now + 2min);
    assert(utf8_ok.success);

    const LoginResult login3 =
        fx.service.login("admin", "Mat Khau Đẹp 1", std::nullopt, fx.now + 3min);
    assert(login3.success && login3.session_token.has_value());
    const std::string exact_72 = "Aa1" + std::string(AuthService::kMaxPasswordBytes - 3, 'z');
    assert(exact_72.size() == AuthService::kMaxPasswordBytes);
    const Result max_ok =
        fx.service.changePassword(*login3.session_token, "Mat Khau Đẹp 1", exact_72, fx.now + 4min);
    assert(max_ok.success);

    std::cout << "[PASS] testChangePasswordPolicyAndUnicodeRules\n";
}

void testChangePasswordAuthAndWrongCurrentPassword()
{
    AuthTestFixture fx;
    const Account admin = fx.seedAccount("admin", "Admin@123", Role::BQT);
    const LoginResult login = fx.service.login("admin", "Admin@123", std::nullopt, fx.now);
    assert(login.success && login.session_token.has_value());

    assert(fx.service.changePassword("   ", "Admin@123", "NewPass@123", fx.now).code ==
           ErrorCode::kUnauthorized);
    assert(fx.service.changePassword("missing-sess", "Admin@123", "NewPass@123", fx.now).code ==
           ErrorCode::kUnauthorized);

    const int tx_before = fx.repo.total_write_tx_opened;
    const Result wrong_pw =
        fx.service.changePassword(*login.session_token, "Wrong@123", "NewPass@123", fx.now + 1min);
    assert(!wrong_pw.success);
    assert(wrong_pw.code == ErrorCode::kInvalidInput);
    assert(fx.repo.total_write_tx_opened == tx_before);
    assert(fx.repo.findAccountById(admin.id)->failed_attempt_count == 0);
    assert(fx.repo.findAccountById(admin.id)->status == AccountStatus::Active);
    assert(fx.repo.findSessionById(*login.session_token)->status == SessionStatus::Active);

    const TimePoint expired_time = fx.now + 35min;
    const Result expired =
        fx.service.changePassword(*login.session_token, "Admin@123", "NewPass@123", expired_time);
    assert(!expired.success);
    assert(expired.code == ErrorCode::kUnauthorized);
    const auto s_expired = fx.repo.findSessionById(*login.session_token);
    assert(s_expired.has_value() && s_expired->status == SessionStatus::Expired &&
           s_expired->ended_at == expired_time);

    const LoginResult login2 = fx.service.login("admin", "Admin@123", std::nullopt, expired_time);
    assert(login2.success && login2.session_token.has_value());
    fx.repo.setAccountStatus(admin.id, AccountStatus::Disabled);
    const Result disabled = fx.service.changePassword(*login2.session_token, "Admin@123",
                                                      "NewPass@123", expired_time + 1min);
    assert(!disabled.success && disabled.code == ErrorCode::kUnauthorized);

    std::cout << "[PASS] testChangePasswordAuthAndWrongCurrentPassword\n";
}

void testChangePasswordAtomicityAndBcryptOutsideTx()
{
    AuthTestFixture fx;
    const Account admin = fx.seedAccount("admin", "Admin@123", Role::BQT);
    const LoginResult login = fx.service.login("admin", "Admin@123", std::nullopt, fx.now);
    assert(login.success && login.session_token.has_value());

    const auto before = fx.repo.findAccountById(admin.id);
    assert(before.has_value());

    bool saw_open_tx_during_bcrypt = false;
    fx.hasher.on_verify = [&]() {
        if (fx.repo.active_write_tx_count > 0) {
            saw_open_tx_during_bcrypt = true;
        }
    };
    fx.hasher.on_hash = [&]() {
        if (fx.repo.active_write_tx_count > 0) {
            saw_open_tx_during_bcrypt = true;
        }
    };

    fx.repo.force_next_account_update_conflict = true;
    const Result conflict =
        fx.service.changePassword(*login.session_token, "Admin@123", "NewPass@123", fx.now + 1min);
    assert(!conflict.success && conflict.code == ErrorCode::kConflict);
    assert(!saw_open_tx_during_bcrypt);
    assert(fx.repo.active_write_tx_count == 0);
    assert(fx.repo.findAccountById(admin.id)->password_hash == before->password_hash);
    assert(fx.repo.findSessionById(*login.session_token)->status == SessionStatus::Active);

    fx.repo.force_next_revoke_zero = true;
    const Result raced_logout =
        fx.service.changePassword(*login.session_token, "Admin@123", "NewPass@123", fx.now + 2min);
    assert(!raced_logout.success && raced_logout.code == ErrorCode::kUnauthorized);
    assert(!saw_open_tx_during_bcrypt);
    assert(fx.repo.active_write_tx_count == 0);
    assert(fx.repo.findAccountById(admin.id)->password_hash == before->password_hash);
    assert(fx.repo.findAccountById(admin.id)->version == before->version);

    std::cout << "[PASS] testChangePasswordAtomicityAndBcryptOutsideTx\n";
}

} // namespace

int main()
{
    testChangePasswordSuccessAndRevokesAllSessions();
    testChangePasswordPolicyAndUnicodeRules();
    testChangePasswordAuthAndWrongCurrentPassword();
    testChangePasswordAtomicityAndBcryptOutsideTx();

    std::cout << "=== ALL 4 US-02 CHANGE PASSWORD UNIT TESTS PASSED ===\n";
    return 0;
}
