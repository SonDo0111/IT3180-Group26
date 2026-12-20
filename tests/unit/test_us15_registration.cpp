#include "core/types.hpp"
#include "fixtures/auth_test_fixtures.hpp"
#include "modules/auth/domain/auth_models.hpp"
#include "modules/auth/infra/openssl_token_crypto_provider.hpp"
#include "modules/auth/service/auth_service.hpp"

#include <array>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace {

using namespace it3180;
using namespace it3180::auth;
using namespace it3180::auth::test_fixtures;
using namespace std::chrono_literals;

std::string digestToHex(const Sha256Digest& digest)
{
    std::ostringstream oss;
    oss << std::hex << std::setfill('0');
    for (const std::uint8_t b : digest) {
        oss << std::setw(2) << static_cast<unsigned int>(b);
    }
    return oss.str();
}

void testOpenSslTokenCryptoProvider()
{
    const OpenSslTokenCryptoProvider provider{};

    // NIST FIPS 180-4 SHA-256 test vectors
    assert(digestToHex(provider.sha256("")) ==
           "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    assert(digestToHex(provider.sha256("abc")) ==
           "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    // Empty default-constructed string_view (data() == nullptr) must work cleanly
    assert(provider.sha256(std::string_view{}) == provider.sha256(""));

    // 0-length random fill is a clean no-op
    std::array<std::uint8_t, 0> empty_buf{};
    provider.fillRandomBytes(empty_buf);

    // Two 32-byte random draws must be distinct and non-zero
    std::array<std::uint8_t, 32> r1{};
    std::array<std::uint8_t, 32> r2{};
    provider.fillRandomBytes(r1);
    provider.fillRandomBytes(r2);
    assert(r1 != r2);

    bool any_nonzero = false;
    for (const std::uint8_t b : r1) {
        if (b != 0U) {
            any_nonzero = true;
            break;
        }
    }
    assert(any_nonzero);

    std::cout << "[PASS] testOpenSslTokenCryptoProvider\n";
}

void testIssueRegistrationCodeBqtSuccessAndRbac()
{
    AuthTestFixture fx;
    const Account admin = fx.seedAccount("admin", "Admin@123", Role::BQT);
    fx.seedAccount("thuquy01", "Thuquy@123", Role::ThuQuy);

    const LoginResult bqt_login = fx.service.login("admin", "Admin@123", std::nullopt, fx.now);
    const LoginResult cashier_login =
        fx.service.login("thuquy01", "Thuquy@123", std::nullopt, fx.now);
    assert(bqt_login.success && bqt_login.session_token.has_value());
    assert(cashier_login.success && cashier_login.session_token.has_value());

    // Verify exact Crockford Base32 encoding with 5-bit mask (b & 0x1F):
    // 0x00 -> '0', 0x01 -> '1', 0x0A -> 'A', 0x12 -> 'J' (skips I),
    // 0x14 -> 'M' (skips L), 0x16 -> 'P' (skips O), 0x1B -> 'V' (skips U), 0xFF & 0x1F = 31 -> 'Z'
    fx.crypto.queued_random_blocks.push_back({0x00, 0x21, 0x4A, 0x12, 0x34, 0x56, 0x7B, 0xFF});

    const TimePoint issue_time = fx.now + 5min;
    const auto issued_var =
        fx.service.issueRegistrationCode(*bqt_login.session_token, Role::ThuQuy, issue_time);
    assert(std::holds_alternative<IssuedRegistrationCode>(issued_var));

    const auto& issued = std::get<IssuedRegistrationCode>(issued_var);
    assert(issued.code == "01AJMPVZ");
    assert(issued.role == Role::ThuQuy);
    assert(issued.expires_at == issue_time + AuthService::kRegistrationCodeTTL);

    // DB stores only the SHA-256 hash, with issuer metadata and null used_at
    const Sha256Digest expected_hash = fx.crypto.sha256(issued.code);
    const auto stored = fx.repo.findRegistrationCodeByHash(expected_hash);
    assert(stored.has_value());
    assert(stored->role == Role::ThuQuy);
    assert(stored->issued_by == admin.id);
    assert(stored->issued_at == issue_time);
    assert(stored->expires_at == issue_time + 24h);
    assert(!stored->used_at.has_value());
    assert(!stored->used_by_account_id.has_value());

    // BQT session sliding activity timestamp was refreshed atomically
    const auto bqt_sess = fx.repo.findSessionById(*bqt_login.session_token);
    assert(bqt_sess.has_value() && bqt_sess->last_activity_at == issue_time);

    // BQT can also issue codes for Role::BQT
    const auto bqt_code_var =
        fx.service.issueRegistrationCode(*bqt_login.session_token, Role::BQT, issue_time + 1min);
    assert(std::holds_alternative<IssuedRegistrationCode>(bqt_code_var));
    assert(std::get<IssuedRegistrationCode>(bqt_code_var).role == Role::BQT);

    // ThuQuy is rejected with 403 Forbidden without opening a write transaction
    const int tx_before = fx.repo.total_write_tx_opened;
    const auto forbidden_var =
        fx.service.issueRegistrationCode(*cashier_login.session_token, Role::ThuQuy, issue_time);
    assert(std::holds_alternative<Result>(forbidden_var));
    assert(std::get<Result>(forbidden_var).code == ErrorCode::kForbidden);
    assert(fx.repo.total_write_tx_opened == tx_before);

    // Invalid / expired session rejected with 401 Unauthorized
    const auto missing_var = fx.service.issueRegistrationCode("   ", Role::ThuQuy, issue_time);
    assert(std::holds_alternative<Result>(missing_var));
    assert(std::get<Result>(missing_var).code == ErrorCode::kUnauthorized);

    const auto expired_var = fx.service.issueRegistrationCode(*bqt_login.session_token,
                                                              Role::ThuQuy, issue_time + 40min);
    assert(std::holds_alternative<Result>(expired_var));
    assert(std::get<Result>(expired_var).code == ErrorCode::kUnauthorized);

    std::cout << "[PASS] testIssueRegistrationCodeBqtSuccessAndRbac\n";
}

void testIssueRegistrationCodeSessionRaceAndCollisionRetries()
{
    AuthTestFixture fx;
    fx.seedAccount("admin", "Admin@123", Role::BQT);
    const LoginResult login = fx.service.login("admin", "Admin@123", std::nullopt, fx.now);
    assert(login.success && login.session_token.has_value());

    // 1. Concurrent session revocation during Phase 3 -> kUnauthorized, zero codes created
    fx.repo.force_next_session_update_conflict = true;
    const auto raced_var =
        fx.service.issueRegistrationCode(*login.session_token, Role::ThuQuy, fx.now + 1min);
    assert(std::holds_alternative<Result>(raced_var));
    assert(std::get<Result>(raced_var).code == ErrorCode::kUnauthorized);
    assert(fx.repo.registrationCodeCount() == 0);
    assert(fx.repo.active_write_tx_count == 0);

    // 2. Two hash collisions followed by success on the 3rd attempt
    fx.repo.force_next_create_code_collisions = 2;
    const auto retry_ok =
        fx.service.issueRegistrationCode(*login.session_token, Role::ThuQuy, fx.now + 2min);
    assert(std::holds_alternative<IssuedRegistrationCode>(retry_ok));
    assert(fx.repo.registrationCodeCount() == 1);
    assert(fx.repo.findSessionById(*login.session_token)->last_activity_at == fx.now + 2min);

    // 3. Exhausting all 3 collision attempts -> kInternalError + RAII rollback of updateSession
    fx.repo.force_next_create_code_collisions = 3;
    const auto exhausted =
        fx.service.issueRegistrationCode(*login.session_token, Role::ThuQuy, fx.now + 5min);
    assert(std::holds_alternative<Result>(exhausted));
    assert(std::get<Result>(exhausted).code == ErrorCode::kInternalError);
    assert(fx.repo.registrationCodeCount() == 1);
    assert(fx.repo.active_write_tx_count == 0);
    assert(fx.repo.findSessionById(*login.session_token)->last_activity_at == fx.now + 2min);

    std::cout << "[PASS] testIssueRegistrationCodeSessionRaceAndCollisionRetries\n";
}

void testRegisterAccountSuccessAndCrockfordNormalization()
{
    AuthTestFixture fx;
    fx.seedAccount("admin", "Admin@123", Role::BQT);
    const LoginResult bqt_login = fx.service.login("admin", "Admin@123", std::nullopt, fx.now);
    assert(bqt_login.success && bqt_login.session_token.has_value());

    // Issue code "0101ABCD" (contains '0' and '1' so we can test Crockford typo folding O/I/L)
    fx.crypto.queued_random_blocks.push_back({0x00, 0x01, 0x00, 0x01, 0x0A, 0x0B, 0x0C, 0x0D});
    const auto issued_var =
        fx.service.issueRegistrationCode(*bqt_login.session_token, Role::ThuQuy, fx.now);
    assert(std::holds_alternative<IssuedRegistrationCode>(issued_var));
    assert(std::get<IssuedRegistrationCode>(issued_var).code == "0101ABCD");

    // Redeem with lowercase, surrounding spaces, hyphen, and human typos O->0, I/l->1.
    // Also verify leading/trailing space in password is preserved verbatim (NOT trimmed!).
    const TimePoint reg_time = fx.now + 10min;
    const Result reg = fx.service.registerAccount(
        RegisterAccountRequest{
            .username = "  thuquy.moi_01  ",
            .password = " PassWord1 ",
            .role = Role::ThuQuy,
            .full_name = "  Nguyễn Văn An  ",
            .phone = "  0901234567  ",
            .registration_code = "  oI0l-ab cd  ",
        },
        reg_time);
    assert(reg.success);
    assert(reg.code == ErrorCode::kNone);

    // Account persisted with trimmed metadata, Active status, and exact timestamps
    const auto created = fx.repo.findAccountByUsername("THUQUY.MOI_01");
    assert(created.has_value());
    assert(created->username == "thuquy.moi_01");
    assert(created->role == Role::ThuQuy);
    assert(created->status == AccountStatus::Active);
    assert(created->full_name == "Nguyễn Văn An");
    assert(created->phone == "0901234567");
    assert(created->created_at == reg_time);
    assert(created->updated_at == reg_time);

    // Code marked used with exact timestamp and used_by_account_id
    const auto used_code = fx.repo.findRegistrationCodeByHash(fx.crypto.sha256("0101ABCD"));
    assert(used_code.has_value());
    assert(used_code->used_at == reg_time);
    assert(used_code->used_by_account_id == created->id);

    // New user can log in with the exact untrimmed password (trimmed password must NOT match)
    assert(!fx.service.login("thuquy.moi_01", "PassWord1", std::nullopt, reg_time + 1min).success);
    const LoginResult new_login =
        fx.service.login("thuquy.moi_01", " PassWord1 ", std::nullopt, reg_time + 1min);
    assert(new_login.success);
    assert(new_login.role == Role::ThuQuy);

    // Reusing the same code fails with kInvalidInput and creates no second account
    const std::size_t count_before = fx.repo.accountCount();
    const Result reuse = fx.service.registerAccount(
        RegisterAccountRequest{
            .username = "another_user",
            .password = "ValidPass1",
            .role = Role::ThuQuy,
            .full_name = "Tran Thi B",
            .phone = "0912345678",
            .registration_code = "0101ABCD",
        },
        reg_time + 2min);
    assert(!reuse.success);
    assert(reuse.code == ErrorCode::kInvalidInput);
    assert(fx.repo.accountCount() == count_before);

    std::cout << "[PASS] testRegisterAccountSuccessAndCrockfordNormalization\n";
}

void testRegisterAccountFieldValidationBeforeDbAndBcrypt()
{
    AuthTestFixture fx;
    fx.seedAccount("admin", "Admin@123", Role::BQT);
    const LoginResult bqt_login = fx.service.login("admin", "Admin@123", std::nullopt, fx.now);
    assert(bqt_login.success && bqt_login.session_token.has_value());
    const auto issued = std::get<IssuedRegistrationCode>(
        fx.service.issueRegistrationCode(*bqt_login.session_token, Role::ThuQuy, fx.now));

    const int hash_before = fx.hasher.hash_calls;

    auto makeValid = [&]() {
        return RegisterAccountRequest{
            .username = "valid_user",
            .password = "ValidPass1",
            .role = Role::ThuQuy,
            .full_name = "Nguyen Van A",
            .phone = "0901234567",
            .registration_code = issued.code,
        };
    };

    // 1. Bad full_name (empty, whitespace, embedded NUL, 121 Unicode code points)
    std::string name_121_utf8{};
    for (int i = 0; i < 121; ++i) {
        name_121_utf8 += "Đ"; // 2 UTF-8 bytes per code point
    }
    for (const std::string& bad_name :
         {std::string{""}, std::string{"   "}, std::string{"Abc\0def", 7}, name_121_utf8}) {
        auto req = makeValid();
        req.full_name = bad_name;
        const Result r = fx.service.registerAccount(req, fx.now);
        assert(!r.success && r.code == ErrorCode::kInvalidInput);
    }

    // 2. Bad username (empty, >64 bytes, space inside, '@', embedded NUL, non-ASCII)
    for (const std::string& bad_user :
         {std::string{""}, std::string{"   "}, std::string(65, 'a'), std::string{"alice bob"},
          std::string{"alice@home"}, std::string{"ali\0ce", 6}, std::string{"nguyễn"}}) {
        auto req = makeValid();
        req.username = bad_user;
        const Result r = fx.service.registerAccount(req, fx.now);
        assert(!r.success && r.code == ErrorCode::kInvalidInput);
    }

    // 3. Bad phone (9 digits, 11 digits, doesn't start with 0, non-digit)
    for (const std::string& bad_phone :
         {std::string{""}, std::string{"090123456"}, std::string{"09012345678"},
          std::string{"1901234567"}, std::string{"090123456a"}}) {
        auto req = makeValid();
        req.phone = bad_phone;
        const Result r = fx.service.registerAccount(req, fx.now);
        assert(!r.success && r.code == ErrorCode::kInvalidInput);
    }

    // 4. Bad password (weak, >72 bytes, embedded NUL)
    for (const std::string& bad_pw :
         {std::string{""}, std::string{"Ab1cdef"}, std::string{"abcdefgh1"},
          std::string{"ABCDEFGH1"}, std::string{"Abcdefgh"},
          "Aa1" + std::string(AuthService::kMaxPasswordBytes - 2, 'x'),
          std::string{"Abcd1234\0x", 10}}) {
        auto req = makeValid();
        req.password = bad_pw;
        const Result r = fx.service.registerAccount(req, fx.now);
        assert(!r.success && r.code == ErrorCode::kInvalidInput);
    }

    // 5. Bad registration_code format (empty, 7 chars, 9 chars, contains 'U', punctuation, NUL)
    for (const std::string& bad_code :
         {std::string{""}, std::string{"2345678"}, std::string{"23456789A"},
          std::string{"2345678U"}, std::string{"2345!6789"}, std::string{"2345\0678", 8},
          std::string{"2345678Đ"}}) {
        auto req = makeValid();
        req.registration_code = bad_code;
        const Result r = fx.service.registerAccount(req, fx.now);
        assert(!r.success && r.code == ErrorCode::kInvalidInput);
    }

    // None of the invalid inputs may trigger slow bcrypt
    assert(fx.hasher.hash_calls == hash_before);

    // Exact 120 Vietnamese UTF-8 code points (240 bytes!) MUST succeed
    std::string name_120_utf8{};
    for (int i = 0; i < 120; ++i) {
        name_120_utf8 += "Đ";
    }
    assert(name_120_utf8.size() == 240);
    auto ok_req = makeValid();
    ok_req.full_name = name_120_utf8;
    const Result ok = fx.service.registerAccount(ok_req, fx.now);
    assert(ok.success);

    std::cout << "[PASS] testRegisterAccountFieldValidationBeforeDbAndBcrypt\n";
}

void testRegisterAccountCodeStatesAntiOracleAndBoundaries()
{
    AuthTestFixture fx;
    fx.seedAccount("admin", "Admin@123", Role::BQT);
    const LoginResult bqt_login = fx.service.login("admin", "Admin@123", std::nullopt, fx.now);
    assert(bqt_login.success && bqt_login.session_token.has_value());

    const auto thuquy_code = std::get<IssuedRegistrationCode>(
        fx.service.issueRegistrationCode(*bqt_login.session_token, Role::ThuQuy, fx.now));
    const auto bqt_code = std::get<IssuedRegistrationCode>(
        fx.service.issueRegistrationCode(*bqt_login.session_token, Role::BQT, fx.now));

    const int hash_before = fx.hasher.hash_calls;

    // 1. Anti-oracle: nonexistent code + EXISTING username ("admin") must return kInvalidInput,
    //    NOT kConflict, and never run bcrypt!
    const Result not_found = fx.service.registerAccount(
        RegisterAccountRequest{
            .username = "admin",
            .password = "ValidPass1",
            .role = Role::ThuQuy,
            .full_name = "Attacker",
            .phone = "0901234567",
            .registration_code = "ZZZZZZZZ",
        },
        fx.now);
    assert(!not_found.success && not_found.code == ErrorCode::kInvalidInput);

    // 2. Wrong role (THU_QUY code used for BQT) -> exact same message & kInvalidInput
    const Result wrong_role = fx.service.registerAccount(
        RegisterAccountRequest{
            .username = "admin",
            .password = "ValidPass1",
            .role = Role::BQT,
            .full_name = "Wrong Role",
            .phone = "0901234567",
            .registration_code = thuquy_code.code,
        },
        fx.now);
    assert(!wrong_role.success && wrong_role.code == ErrorCode::kInvalidInput);
    assert(wrong_role.message == not_found.message);

    // 3. Exact expiration boundary (now == expires_at) -> expired (matches SQL used_at <
    // expires_at)
    const Result exact_expired = fx.service.registerAccount(
        RegisterAccountRequest{
            .username = "fresh_user",
            .password = "ValidPass1",
            .role = Role::ThuQuy,
            .full_name = "Expired User",
            .phone = "0901234567",
            .registration_code = thuquy_code.code,
        },
        thuquy_code.expires_at);
    assert(!exact_expired.success && exact_expired.code == ErrorCode::kInvalidInput);
    assert(exact_expired.message == not_found.message);

    // 4. Clock-skew boundary (now < issued_at) -> clean kInvalidInput instead of PG CHECK crash
    const Result before_issued = fx.service.registerAccount(
        RegisterAccountRequest{
            .username = "fresh_user",
            .password = "ValidPass1",
            .role = Role::ThuQuy,
            .full_name = "Backdated User",
            .phone = "0901234567",
            .registration_code = thuquy_code.code,
        },
        fx.now - 1s);
    assert(!before_issued.success && before_issued.code == ErrorCode::kInvalidInput);
    assert(before_issued.message == not_found.message);

    // Zero bcrypt calls on any invalid/unusable code!
    assert(fx.hasher.hash_calls == hash_before);

    // 5. Valid boundaries: exact issued_at (now == issued_at) AND expires_at - 1us both SUCCEED
    const Result at_issued = fx.service.registerAccount(
        RegisterAccountRequest{
            .username = "instant_user",
            .password = "ValidPass1",
            .role = Role::ThuQuy,
            .full_name = "Instant User",
            .phone = "0901234567",
            .registration_code = thuquy_code.code,
        },
        fx.now);
    assert(at_issued.success);

    const Result last_micro = fx.service.registerAccount(
        RegisterAccountRequest{
            .username = "last_us_bqt",
            .password = "ValidPass1",
            .role = Role::BQT,
            .full_name = "Last Micro BQT",
            .phone = "0912345678",
            .registration_code = bqt_code.code,
        },
        bqt_code.expires_at - 1us);
    assert(last_micro.success);

    // 6. Already-used code returns the exact same anti-oracle message
    const Result already_used = fx.service.registerAccount(
        RegisterAccountRequest{
            .username = "admin",
            .password = "ValidPass1",
            .role = Role::ThuQuy,
            .full_name = "Replay",
            .phone = "0901234567",
            .registration_code = thuquy_code.code,
        },
        fx.now + 1min);
    assert(!already_used.success && already_used.code == ErrorCode::kInvalidInput);
    assert(already_used.message == not_found.message);

    std::cout << "[PASS] testRegisterAccountCodeStatesAntiOracleAndBoundaries\n";
}

void testRegisterAccountDuplicateUsernameAndPhase3RacesRollback()
{
    AuthTestFixture fx;
    fx.seedAccount("admin", "Admin@123", Role::BQT);
    const LoginResult bqt_login = fx.service.login("admin", "Admin@123", std::nullopt, fx.now);
    assert(bqt_login.success && bqt_login.session_token.has_value());
    const auto issued = std::get<IssuedRegistrationCode>(
        fx.service.issueRegistrationCode(*bqt_login.session_token, Role::ThuQuy, fx.now));
    const Sha256Digest code_hash = fx.crypto.sha256(issued.code);

    bool saw_open_tx_during_bcrypt = false;
    fx.hasher.on_hash = [&]() {
        if (fx.repo.active_write_tx_count > 0) {
            saw_open_tx_during_bcrypt = true;
        }
    };

    // 1. Phase 1 fast-fail duplicate username (case-insensitive) -> kConflict, no bcrypt, code
    // unused
    const int hash_before = fx.hasher.hash_calls;
    const Result dup_p1 = fx.service.registerAccount(
        RegisterAccountRequest{
            .username = "ADMIN",
            .password = "ValidPass1",
            .role = Role::ThuQuy,
            .full_name = "Dup User",
            .phone = "0901234567",
            .registration_code = issued.code,
        },
        fx.now + 1min);
    assert(!dup_p1.success && dup_p1.code == ErrorCode::kConflict);
    assert(fx.hasher.hash_calls == hash_before);
    assert(!fx.repo.findRegistrationCodeByHash(code_hash)->used_at.has_value());

    // 2. Phase 3 concurrent username race -> kConflict, RAII rollback, code stays unused
    const std::size_t accounts_before = fx.repo.accountCount();
    fx.repo.force_next_create_account_conflict = true;
    const Result dup_p3 = fx.service.registerAccount(
        RegisterAccountRequest{
            .username = "raced_user",
            .password = "ValidPass1",
            .role = Role::ThuQuy,
            .full_name = "Raced User",
            .phone = "0901234567",
            .registration_code = issued.code,
        },
        fx.now + 2min);
    assert(!dup_p3.success && dup_p3.code == ErrorCode::kConflict);
    assert(!saw_open_tx_during_bcrypt);
    assert(fx.repo.active_write_tx_count == 0);
    assert(fx.repo.accountCount() == accounts_before);
    assert(!fx.repo.findRegistrationCodeByHash(code_hash)->used_at.has_value());

    // 3. Phase 3 concurrent code consumption race -> kInvalidInput, RAII rolls back inserted
    // account!
    fx.repo.force_next_consume_code_fail = true;
    const Result code_raced = fx.service.registerAccount(
        RegisterAccountRequest{
            .username = "orphan_candidate",
            .password = "ValidPass1",
            .role = Role::ThuQuy,
            .full_name = "Orphan Candidate",
            .phone = "0901234567",
            .registration_code = issued.code,
        },
        fx.now + 3min);
    assert(!code_raced.success && code_raced.code == ErrorCode::kInvalidInput);
    assert(!saw_open_tx_during_bcrypt);
    assert(fx.repo.active_write_tx_count == 0);
    assert(fx.repo.accountCount() == accounts_before);
    assert(!fx.repo.findAccountByUsername("orphan_candidate").has_value());

    // 4. Legitimate registration still succeeds afterwards and runs bcrypt outside tx
    const Result ok = fx.service.registerAccount(
        RegisterAccountRequest{
            .username = "clean_new_user",
            .password = "ValidPass1",
            .role = Role::ThuQuy,
            .full_name = "Clean User",
            .phone = "0901234567",
            .registration_code = issued.code,
        },
        fx.now + 4min);
    assert(ok.success);
    assert(!saw_open_tx_during_bcrypt);
    assert(fx.repo.active_write_tx_count == 0);
    assert(fx.repo.findAccountByUsername("clean_new_user").has_value());
    assert(fx.repo.findRegistrationCodeByHash(code_hash)->used_at == fx.now + 4min);

    std::cout << "[PASS] testRegisterAccountDuplicateUsernameAndPhase3RacesRollback\n";
}

} // namespace

int main()
{
    testOpenSslTokenCryptoProvider();
    testIssueRegistrationCodeBqtSuccessAndRbac();
    testIssueRegistrationCodeSessionRaceAndCollisionRetries();
    testRegisterAccountSuccessAndCrockfordNormalization();
    testRegisterAccountFieldValidationBeforeDbAndBcrypt();
    testRegisterAccountCodeStatesAntiOracleAndBoundaries();
    testRegisterAccountDuplicateUsernameAndPhase3RacesRollback();

    std::cout << "=== ALL 7 US-15 REGISTRATION UNIT TESTS PASSED ===\n";
    return 0;
}
