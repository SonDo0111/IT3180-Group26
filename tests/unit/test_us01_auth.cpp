#include "core/types.hpp"
#include "modules/auth/domain/auth_models.hpp"
#include "modules/auth/domain/auth_ports.hpp"
#include "modules/auth/domain/auth_repositories.hpp"
#include "modules/auth/infra/bcrypt_password_hasher.hpp"
#include "modules/auth/service/auth_service.hpp"

#include <cassert>
#include <chrono>
#include <cstdint>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

using namespace it3180;
using namespace it3180::auth;
using namespace std::chrono_literals;

// ============================================================================
// 1. Test Doubles (Fakes) — Replace real bcrypt and PostgreSQL
// ============================================================================

// Fast deterministic hasher: stores "hash:<plain>" and counts verify() calls
// so we can assert timing-attack mitigation for unknown usernames.
class FakePasswordHasher final : public IPasswordHasher {
public:
    std::string hash(std::string_view plain_password) const override
    {
        return "hash:" + std::string(plain_password);
    }

    bool verify(std::string_view plain_password, std::string_view password_hash) const override
    {
        ++verify_calls;
        if (on_verify) {
            on_verify();
        }
        return password_hash == ("hash:" + std::string(plain_password));
    }

    mutable int verify_calls{0};
    std::function<void()> on_verify{};
};

// In-memory repository mimicking PostgreSQL tables (accounts, sessions, login_history)
// with staged Unit of Work transactions, RAII rollback, and optimistic locking.
class FakeAuthRepository final : public IAuthRepository {
public:
    // Helper for tests to insert accounts before calling AuthService.
    Account insertAccount(Account account)
    {
        if (account.id == 0) {
            account.id = next_account_id_++;
        }
        accounts_by_id_[account.id] = account;
        account_id_by_username_[account.username] = account.id;
        return account;
    }

    std::optional<Account> findAccountByUsername(std::string_view username) const override
    {
        auto it = account_id_by_username_.find(std::string(username));
        if (it == account_id_by_username_.end()) {
            return std::nullopt;
        }
        return findAccountById(it->second);
    }

    std::optional<Account> findAccountById(std::int64_t account_id) const override
    {
        auto it = accounts_by_id_.find(account_id);
        if (it == accounts_by_id_.end()) {
            return std::nullopt;
        }
        return it->second;
    }

    std::optional<Session> findSessionById(std::string_view session_id) const override
    {
        auto it = sessions_by_id_.find(std::string(session_id));
        if (it == sessions_by_id_.end()) {
            return std::nullopt;
        }
        return it->second;
    }

    std::unique_ptr<IAuthWriteTransaction> beginWrite() override;

    // Helper for tests to simulate out-of-band account mutation (e.g., admin disabling account)
    void setAccountStatus(std::int64_t account_id, AccountStatus status)
    {
        auto it = accounts_by_id_.find(account_id);
        assert(it != accounts_by_id_.end());
        it->second.status = status;
        it->second.version += 1;
    }

    // Test inspection & fault-injection fields
    std::vector<LoginHistoryEntry> login_history{};
    bool force_next_account_update_conflict{false};
    bool force_next_session_update_conflict{false};
    bool throw_on_next_append_history{false};
    int active_write_tx_count{0};
    int total_write_tx_opened{0};
    int total_write_tx_committed{0};

private:
    class FakeWriteTransaction final : public IAuthWriteTransaction {
    public:
        explicit FakeWriteTransaction(FakeAuthRepository& repo)
            : repo_{repo}, staged_accounts_{repo.accounts_by_id_},
              staged_sessions_{repo.sessions_by_id_}, staged_history_{repo.login_history},
              staged_next_session_seq_{repo.next_session_seq_}
        {
            ++repo_.active_write_tx_count;
            ++repo_.total_write_tx_opened;
        }

        ~FakeWriteTransaction() override { --repo_.active_write_tx_count; }

        bool updateAccount(const Account& account) override
        {
            ensureActive();
            if (repo_.force_next_account_update_conflict) {
                repo_.force_next_account_update_conflict = false;
                return false;
            }

            auto it = staged_accounts_.find(account.id);
            if (it == staged_accounts_.end()) {
                return false;
            }

            // Optimistic locking check: mirrors `WHERE id = $1 AND version = $2` in SQL.
            if (it->second.version != account.version) {
                return false;
            }

            Account updated = account;
            updated.version += 1;
            it->second = updated;
            return true;
        }

        Session createSession(std::int64_t account_id, TimePoint now) override
        {
            ensureActive();
            Session session{
                .id = "sess-" + std::to_string(staged_next_session_seq_++),
                .account_id = account_id,
                .status = SessionStatus::Active,
                .started_at = now,
                .last_activity_at = now,
                .ended_at = std::nullopt,
            };
            staged_sessions_[session.id] = session;
            return session;
        }

        bool updateSession(const Session& session) override
        {
            ensureActive();
            if (repo_.force_next_session_update_conflict) {
                repo_.force_next_session_update_conflict = false;
                return false;
            }

            auto it = staged_sessions_.find(session.id);
            if (it == staged_sessions_.end() || it->second.status != SessionStatus::Active) {
                return false;
            }
            it->second = session;
            return true;
        }

        void appendLoginHistory(const LoginHistoryEntry& entry) override
        {
            ensureActive();
            if (repo_.throw_on_next_append_history) {
                repo_.throw_on_next_append_history = false;
                throw std::runtime_error("Injected DB failure during appendLoginHistory");
            }

            LoginHistoryEntry stored = entry;
            stored.id = static_cast<std::int64_t>(staged_history_.size() + 1);
            staged_history_.push_back(std::move(stored));
        }

        void commit() override
        {
            ensureActive();
            committed_ = true;
            repo_.accounts_by_id_ = std::move(staged_accounts_);
            repo_.sessions_by_id_ = std::move(staged_sessions_);
            repo_.login_history = std::move(staged_history_);
            repo_.next_session_seq_ = staged_next_session_seq_;
            ++repo_.total_write_tx_committed;
        }

    private:
        void ensureActive() const
        {
            if (committed_) {
                throw std::logic_error("FakeWriteTransaction already committed.");
            }
        }

        FakeAuthRepository& repo_;
        std::unordered_map<std::int64_t, Account> staged_accounts_;
        std::unordered_map<std::string, Session> staged_sessions_;
        std::vector<LoginHistoryEntry> staged_history_;
        std::int64_t staged_next_session_seq_;
        bool committed_{false};
    };

    std::int64_t next_account_id_{1};
    std::int64_t next_session_seq_{1};
    std::unordered_map<std::int64_t, Account> accounts_by_id_{};
    std::unordered_map<std::string, std::int64_t> account_id_by_username_{};
    std::unordered_map<std::string, Session> sessions_by_id_{};
};

std::unique_ptr<IAuthWriteTransaction> FakeAuthRepository::beginWrite()
{
    return std::make_unique<FakeWriteTransaction>(*this);
}

// ============================================================================
// 2. Test Fixture — Fresh isolated AuthService for every test function
// ============================================================================

struct AuthTestFixture {
    FakeAuthRepository repo{};
    FakePasswordHasher hasher{};
    TimePoint now{std::chrono::hours{24 * 365 * 56}}; // Fixed deterministic timestamp
    AuthService service{repo, hasher};

    Account seedAccount(std::string username, std::string plain_password, Role role = Role::BQT,
                        AccountStatus status = AccountStatus::Active)
    {
        return repo.insertAccount(Account{
            .id = 0,
            .username = std::move(username),
            .password_hash = hasher.hash(plain_password),
            .role = role,
            .status = status,
            .failed_attempt_count = 0,
            .first_failed_attempt_at = std::nullopt,
            .locked_until = std::nullopt,
            .version = 1,
            .created_at = now,
            .updated_at = now,
        });
    }
};

// ============================================================================
// 3. Reference Tests (Complete Examples: Arrange -> Act -> Assert)
// ============================================================================

void testLoginSuccessAndAudit()
{
    // Arrange
    AuthTestFixture fx;
    const Account admin = fx.seedAccount("admin", "Secret123!", Role::BQT);

    // Act (leading/trailing spaces on username should be trimmed)
    const LoginResult res = fx.service.login("  admin  ", "Secret123!", "127.0.0.1", fx.now);

    // Assert
    assert(res.success);
    assert(res.error_code == AuthErrorCode::None);
    assert(res.session_id.has_value());
    assert(res.account_id == admin.id);
    assert(res.username == "admin");
    assert(res.role == Role::BQT);

    // Session is persisted as Active
    const auto session = fx.repo.findSessionById(*res.session_id);
    assert(session.has_value());
    assert(session->status == SessionStatus::Active);
    assert(!session->ended_at.has_value());

    // Audit log recorded Success
    assert(fx.repo.login_history.size() == 1);
    assert(fx.repo.login_history[0].account_id == admin.id);
    assert(fx.repo.login_history[0].attempted_username == "admin");
    assert(fx.repo.login_history[0].result == LoginHistoryResult::Success);
    assert(fx.repo.login_history[0].source_info == "127.0.0.1");

    std::cout << "[PASS] testLoginSuccessAndAudit\n";
}

void testLoginUnknownUserUsesDummyHash()
{
    // Arrange
    AuthTestFixture fx;

    // Act
    const LoginResult res = fx.service.login("ghost_user", "AnyPassword123", std::nullopt, fx.now);

    // Assert
    assert(!res.success);
    assert(res.error_code == AuthErrorCode::InvalidCredentials);
    assert(!res.session_id.has_value());

    // Timing-attack mitigation: verify() must still be called once with the dummy hash
    assert(fx.hasher.verify_calls == 1);

    // Audit log records attempt with nullopt account_id
    assert(fx.repo.login_history.size() == 1);
    assert(!fx.repo.login_history[0].account_id.has_value());
    assert(fx.repo.login_history[0].attempted_username == "ghost_user");
    assert(fx.repo.login_history[0].result == LoginHistoryResult::FailedInvalidCredentials);

    std::cout << "[PASS] testLoginUnknownUserUsesDummyHash\n";
}

void testLockoutAndLazyUnlock()
{
    // Arrange
    AuthTestFixture fx;
    fx.seedAccount("thuquy01", "CorrectPass!", Role::ThuQuy);

    // Act: 4 failed attempts -> still InvalidCredentials (not locked yet)
    for (int i = 0; i < 4; ++i) {
        const LoginResult r = fx.service.login("thuquy01", "WrongPass", std::nullopt, fx.now);
        assert(!r.success);
        assert(r.error_code == AuthErrorCode::InvalidCredentials);
        fx.now += 1min;
    }

    // 5th failed attempt within 15m -> account locks for 15 minutes
    const TimePoint lock_time = fx.now;
    const LoginResult fifth = fx.service.login("thuquy01", "WrongPass", std::nullopt, fx.now);
    assert(!fifth.success);
    assert(fifth.error_code == AuthErrorCode::AccountLocked);
    assert(fifth.locked_until == lock_time + 15min);

    // While locked (14 minutes later), even the correct password is rejected
    fx.now += 14min;
    const LoginResult still_locked =
        fx.service.login("thuquy01", "CorrectPass!", std::nullopt, fx.now);
    assert(!still_locked.success);
    assert(still_locked.error_code == AuthErrorCode::AccountLocked);
    assert(fx.repo.login_history.back().result == LoginHistoryResult::FailedAccountLocked);

    // After 15 minutes total -> lazy unlock succeeds with correct password
    fx.now += 1min;
    const LoginResult unlocked = fx.service.login("thuquy01", "CorrectPass!", std::nullopt, fx.now);
    assert(unlocked.success);
    assert(unlocked.session_id.has_value());

    const auto updated = fx.repo.findAccountByUsername("thuquy01");
    assert(updated.has_value());
    assert(updated->status == AccountStatus::Active);
    assert(updated->failed_attempt_count == 0);
    assert(!updated->locked_until.has_value());

    std::cout << "[PASS] testLockoutAndLazyUnlock\n";
}

// ============================================================================
// 4. Remaining US-01 Scenarios (Input, Disabled, Window, Session, RBAC, Lock)
// ============================================================================

void testInvalidInputDoesNotWriteHistory()
{
    AuthTestFixture fx;
    fx.seedAccount("admin", "Secret123!", Role::BQT);

    const std::string too_long_user(AuthService::kMaxUsernameLength + 1, 'a');
    const std::string too_long_pass(AuthService::kMaxPasswordLength + 1, 'p');

    const LoginResult empty_user = fx.service.login("", "Secret123!", std::nullopt, fx.now);
    const LoginResult blank_user = fx.service.login("   \t  ", "Secret123!", std::nullopt, fx.now);
    const LoginResult long_user =
        fx.service.login(too_long_user, "Secret123!", std::nullopt, fx.now);
    const LoginResult empty_pass = fx.service.login("admin", "", std::nullopt, fx.now);
    const LoginResult long_pass = fx.service.login("admin", too_long_pass, std::nullopt, fx.now);

    for (const auto& res : {empty_user, blank_user, long_user, empty_pass, long_pass}) {
        assert(!res.success);
        assert(res.error_code == AuthErrorCode::InvalidInput);
        assert(!res.session_id.has_value());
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
    assert(!res.session_id.has_value());
    assert(fx.repo.login_history.size() == 1);
    assert(fx.repo.login_history[0].account_id == disabled.id);
    assert(fx.repo.login_history[0].result == LoginHistoryResult::FailedAccountDisabled);

    std::cout << "[PASS] testDisabledAccountRejected\n";
}

void testSlidingWindowResetsAfter15Minutes()
{
    AuthTestFixture fx;
    fx.seedAccount("thuquy01", "CorrectPass!", Role::ThuQuy);

    // Fail 4 times within the first window
    for (int i = 0; i < 4; ++i) {
        const LoginResult r = fx.service.login("thuquy01", "WrongPass", std::nullopt, fx.now);
        assert(!r.success);
        assert(r.error_code == AuthErrorCode::InvalidCredentials);
    }

    // Advance beyond the 15-minute failure window
    fx.now += 16min;

    // 5th failure is in a new window -> resets count to 1, NOT locked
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

    // Part A: Explicit logout transitions session to LoggedOut with ended_at set
    const LoginResult login1 = fx.service.login("admin", "Secret123!", std::nullopt, fx.now);
    assert(login1.success && login1.session_id.has_value());

    fx.now += 5min;
    const Result out1 = fx.service.logout(*login1.session_id, fx.now);
    assert(out1.success);

    const auto ended_session = fx.repo.findSessionById(*login1.session_id);
    assert(ended_session.has_value());
    assert(ended_session->status == SessionStatus::LoggedOut);
    assert(ended_session->ended_at.has_value());

    // Logging out again fails with kUnauthorized
    const Result out_again = fx.service.logout(*login1.session_id, fx.now);
    assert(!out_again.success);
    assert(out_again.code == ErrorCode::kUnauthorized);

    // Part B: Idle timeout (>30m) marks session Expired with ended_at set
    const LoginResult login2 = fx.service.login("admin", "Secret123!", std::nullopt, fx.now);
    assert(login2.success && login2.session_id.has_value());

    fx.now += 31min;
    assert(!fx.service.getSessionInfo(*login2.session_id, fx.now).has_value());

    const Result auth_after_idle =
        fx.service.authorizeAction(*login2.session_id, Permission::ViewHousehold, fx.now);
    assert(!auth_after_idle.success);
    assert(auth_after_idle.code == ErrorCode::kUnauthorized);

    const auto expired_session = fx.repo.findSessionById(*login2.session_id);
    assert(expired_session.has_value());
    assert(expired_session->status == SessionStatus::Expired);
    assert(expired_session->ended_at.has_value());

    // Part C: Absolute timeout (>8h) expires session even when actively used (<30m between calls)
    const LoginResult login3 = fx.service.login("admin", "Secret123!", std::nullopt, fx.now);
    assert(login3.success && login3.session_id.has_value());

    for (int step = 0; step < 24; ++step) {
        fx.now += 20min; // 24 * 20m = 8h exact; each step stays within 30m idle window
        const Result keep_alive =
            fx.service.authorizeAction(*login3.session_id, Permission::ViewHousehold, fx.now);
        assert(keep_alive.success);
    }

    // 1 minute past 8h absolute lifetime (only 1m idle!) -> rejected & marked Expired
    fx.now += 1min;
    assert(!fx.service.getSessionInfo(*login3.session_id, fx.now).has_value());
    const Result auth_after_abs =
        fx.service.authorizeAction(*login3.session_id, Permission::ViewHousehold, fx.now);
    assert(!auth_after_abs.success);
    assert(auth_after_abs.code == ErrorCode::kUnauthorized);

    const auto abs_expired = fx.repo.findSessionById(*login3.session_id);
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
    assert(bqt_login.success && bqt_login.session_id.has_value());
    assert(cashier_login.success && cashier_login.session_id.has_value());

    // getSessionInfo returns username + role for active sessions
    const auto bqt_info = fx.service.getSessionInfo(*bqt_login.session_id, fx.now);
    assert(bqt_info.has_value());
    assert(bqt_info->username == "admin");
    assert(bqt_info->role == Role::BQT);

    // BQT can manage households
    const Result bqt_manage =
        fx.service.authorizeAction(*bqt_login.session_id, Permission::ManageHousehold, fx.now);
    assert(bqt_manage.success);

    // ThuQuy can view households, but cannot manage them (403 Forbidden)
    const Result cashier_view =
        fx.service.authorizeAction(*cashier_login.session_id, Permission::ViewHousehold, fx.now);
    assert(cashier_view.success);

    const Result cashier_manage =
        fx.service.authorizeAction(*cashier_login.session_id, Permission::ManageHousehold, fx.now);
    assert(!cashier_manage.success);
    assert(cashier_manage.code == ErrorCode::kForbidden);

    // Missing or unknown token is rejected (401 Unauthorized)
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

    // Simulate another concurrent request bumping Account::version first
    fx.repo.force_next_account_update_conflict = true;
    const LoginResult res = fx.service.login("admin", "Admin@123", std::nullopt, fx.now);

    assert(!res.success);
    assert(res.error_code == AuthErrorCode::Conflict);
    assert(!res.session_id.has_value());
    assert(fx.repo.login_history.empty());
    assert(fx.repo.active_write_tx_count == 0);
    assert(fx.repo.total_write_tx_committed == 0);

    std::cout << "[PASS] testOptimisticLockConflict\n";
}

void testAtomicRollbackOnMidTransactionFailure()
{
    AuthTestFixture fx;
    const Account admin = fx.seedAccount("admin", "Admin@123", Role::BQT);

    // Record 2 failed attempts first so version > 1 and failed_attempt_count == 2
    assert(!fx.service.login("admin", "WrongPass", std::nullopt, fx.now).success);
    assert(!fx.service.login("admin", "WrongPass", std::nullopt, fx.now).success);
    const auto before = fx.repo.findAccountById(admin.id);
    assert(before.has_value());
    assert(before->failed_attempt_count == 2);
    const std::int32_t version_before = before->version;
    const std::size_t history_before = fx.repo.login_history.size();

    // Inject DB failure on the 3rd write (appendLoginHistory) during a successful login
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

    // Earlier writes in the same UoW (updateAccount + createSession) must be rolled back!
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

    // Valid user login (real hash) + unknown user login (dummy hash)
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
    assert(login.success && login.session_id.has_value());

    // 1. Simulate concurrent logout/revocation between findSessionById and updateSession
    fx.repo.force_next_session_update_conflict = true;
    const Result raced =
        fx.service.authorizeAction(*login.session_id, Permission::ViewHousehold, fx.now + 1min);
    assert(!raced.success);
    assert(raced.code == ErrorCode::kUnauthorized);
    assert(fx.repo.active_write_tx_count == 0);

    // 2. Disabled account must return 401 Unauthorized (NOT 403 Forbidden), even on denied perm
    fx.repo.setAccountStatus(cashier.id, AccountStatus::Disabled);
    const Result disabled_res =
        fx.service.authorizeAction(*login.session_id, Permission::ManageHousehold, fx.now + 2min);
    assert(!disabled_res.success);
    assert(disabled_res.code == ErrorCode::kUnauthorized);

    std::cout << "[PASS] testAuthorizeActionConcurrentLogoutAndDisabledAccount\n";
}

// ============================================================================
// 5. Infrastructure Unit Tests — BcryptPasswordHasher (US-01 AC #6)
// ============================================================================

void testBcryptPasswordHasher()
{
    // 1. Verify against real $2b$10$ hashes from db/seed/001_seed_accounts.sql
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

    // 2. Round-trip hash() + verify() with unique random salts (cost = 4 for fast tests)
    const BcryptPasswordHasher fast_hasher{4};
    const std::string h1 = fast_hasher.hash("MyPass@123");
    const std::string h2 = fast_hasher.hash("MyPass@123");
    assert(h1.size() == 60);
    assert(h1.starts_with("$2b$04$"));
    assert(h1 != h2);
    assert(fast_hasher.verify("MyPass@123", h1));
    assert(fast_hasher.verify("MyPass@123", h2));
    assert(!fast_hasher.verify("WrongPass", h1));

    // 3. Reject non-bcrypt prefixes (e.g. MD5 $1$, SHA-512 $6$, plain text) and NUL bytes
    assert(!fast_hasher.verify("MyPass@123", "$1$saltsalt$abcdefghijklmnopqrstuv"));
    assert(!fast_hasher.verify("MyPass@123", "$6$saltsalt$abcdefghijklmnopqrstuv"));
    assert(!fast_hasher.verify("MyPass@123", "MyPass@123"));
    assert(!fast_hasher.verify("", h1));
    assert(!fast_hasher.verify(std::string(73, 'x'), h1));

    const std::string_view embedded_nul_pw{"abc\0def", 7};
    const std::string_view embedded_nul_hash{"$2b$04$abc\0def", 14};
    assert(!fast_hasher.verify(embedded_nul_pw, h1));
    assert(!fast_hasher.verify("MyPass@123", embedded_nul_hash));

    // 4. Exact 72-byte boundary succeeds, 73-byte throws std::invalid_argument in hash()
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

    // 5. End-to-end AuthService + real BcryptPasswordHasher integration
    FakeAuthRepository repo;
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
    AuthService real_hash_service{repo, default_hasher};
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
    // All US-01 Auth scenarios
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
