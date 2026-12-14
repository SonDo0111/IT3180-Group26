#include "core/db/pg_database.hpp"
#include "core/types.hpp"
#include "modules/auth/domain/auth_models.hpp"
#include "modules/auth/infra/bcrypt_password_hasher.hpp"
#include "modules/auth/infra/pg_auth_repository.hpp"
#include "modules/auth/service/auth_service.hpp"

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <pqxx/pqxx>
#include <source_location>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

using namespace it3180;
using namespace it3180::auth;
using namespace std::chrono_literals;

// Always active even under -DNDEBUG (Release builds), unlike <cassert>.
void expect(bool condition, std::string_view expr = "check failed",
            std::source_location loc = std::source_location::current())
{
    if (!condition) {
        throw std::runtime_error(std::string{loc.file_name()} + ":" + std::to_string(loc.line()) +
                                 " expectation failed: " + std::string{expr});
    }
}

void cleanupTestAccounts(PgDatabase& db)
{
    pqxx::connection conn = db.openConnection();
    pqxx::work tx{conn};
    (void)tx.exec("DELETE FROM login_history "
                  "WHERE LOWER(attempted_username) LIKE 'it\\_pg\\_test\\_%' ESCAPE '\\'");
    (void)tx.exec("DELETE FROM sessions WHERE account_id IN "
                  "(SELECT id FROM accounts "
                  "WHERE LOWER(username) LIKE 'it\\_pg\\_test\\_%' ESCAPE '\\')");
    (void)tx.exec(
        "DELETE FROM accounts WHERE LOWER(username) LIKE 'it\\_pg\\_test\\_%' ESCAPE '\\'");
    tx.commit();
}

struct ScopedDbCleanup {
    PgDatabase& db;
    explicit ScopedDbCleanup(PgDatabase& database) : db(database) { cleanupTestAccounts(db); }
    ~ScopedDbCleanup()
    {
        try {
            cleanupTestAccounts(db);
        }
        catch (...) {
        }
    }
};

std::int64_t insertFixtureAccount(PgDatabase& db, std::string_view username,
                                  std::string_view password_hash, Role role,
                                  std::string_view status = "ACTIVE", TimePoint now = {})
{
    pqxx::connection conn = db.openConnection();
    pqxx::work tx{conn};
    const auto now_us = timePointToEpochMicro(now);
    pqxx::row row =
        tx.exec("INSERT INTO accounts (username, password_hash, role, status, created_at, "
                "updated_at) "
                "VALUES ($1, $2, $3, $4, "
                "TIMESTAMPTZ 'epoch' + ($5::BIGINT * INTERVAL '1 microsecond'), "
                "TIMESTAMPTZ 'epoch' + ($5::BIGINT * INTERVAL '1 microsecond')) "
                "RETURNING id",
                pqxx::params{username, password_hash, roleToString(role), status, now_us})
            .one_row();
    const auto id = row["id"].as<std::int64_t>();
    tx.commit();
    return id;
}

std::string toUpperAscii(std::string s)
{
    for (char& ch : s) {
        if (ch >= 'a' && ch <= 'z') {
            ch = static_cast<char>(ch - ('a' - 'A'));
        }
    }
    return s;
}

void testAccountQueriesAndOptimisticLocking(PgDatabase& db, PgAuthRepository& repo)
{
    const TimePoint t0 = TimePoint{1'765'000'000'123'456us};
    const std::int64_t id =
        insertFixtureAccount(db, "it_pg_test_Alpha", "$2b$04$dummyhash", Role::BQT, "ACTIVE", t0);

    // 1. findAccountById (existing + missing)
    const auto by_id = repo.findAccountById(id);
    expect(by_id.has_value(), "findAccountById should find inserted account");
    expect(by_id->id == id);
    expect(by_id->username == "it_pg_test_Alpha");
    expect(by_id->role == Role::BQT);
    expect(by_id->status == AccountStatus::Active);
    expect(by_id->failed_attempt_count == 0);
    expect(!by_id->first_failed_attempt_at.has_value());
    expect(!by_id->locked_until.has_value());
    expect(by_id->version == 1);
    expect(by_id->created_at == t0);
    expect(by_id->updated_at == t0);

    expect(!repo.findAccountById(-999999).has_value());

    // 2. findAccountByUsername (case-insensitive match + missing)
    const auto by_lower = repo.findAccountByUsername("it_pg_test_alpha");
    expect(by_lower.has_value());
    expect(by_lower->id == id);

    const auto by_upper = repo.findAccountByUsername("IT_PG_TEST_ALPHA");
    expect(by_upper.has_value());
    expect(by_upper->id == id);

    expect(!repo.findAccountByUsername("it_pg_test_nonexistent").has_value());

    // 3. updateAccount (exact microsecond TIMESTAMPTZ round-trip + version increment)
    Account updated = *by_id;
    const TimePoint t_fail = t0 + 12'345'678us;
    const TimePoint t_lock = t0 + 15min;
    const TimePoint t_upd = t0 + 30'000'001us;
    updated.status = AccountStatus::Locked;
    updated.failed_attempt_count = 5;
    updated.first_failed_attempt_at = t_fail;
    updated.locked_until = t_lock;
    updated.updated_at = t_upd;

    bool updated_ok = false;
    {
        auto tx = repo.beginWrite();
        updated_ok = tx->updateAccount(updated);
        tx->commit();
    }
    expect(updated_ok, "updateAccount with matching version should succeed");

    const auto reloaded = repo.findAccountById(id);
    expect(reloaded.has_value());
    expect(reloaded->status == AccountStatus::Locked);
    expect(reloaded->failed_attempt_count == 5);
    expect(reloaded->first_failed_attempt_at == t_fail);
    expect(reloaded->locked_until == t_lock);
    expect(reloaded->updated_at == t_upd);
    expect(reloaded->version == 2);

    // 4. Optimistic locking conflict: stale version (1) must return false and not overwrite
    Account stale = *by_id;
    stale.failed_attempt_count = 99;
    bool stale_ok = true;
    {
        auto tx = repo.beginWrite();
        stale_ok = tx->updateAccount(stale);
    }
    expect(!stale_ok, "stale version update must fail");
    expect(repo.findAccountById(id)->failed_attempt_count == 5);

    // 5. DB CHECK constraint defense-in-depth: LOCKED with NULL locked_until throws & rolls back
    Account invalid = *reloaded;
    invalid.status = AccountStatus::Locked;
    invalid.locked_until = std::nullopt;
    bool threw_check_violation = false;
    try {
        auto tx = repo.beginWrite();
        (void)tx->updateAccount(invalid);
        tx->commit();
    }
    catch (const pqxx::check_violation&) {
        threw_check_violation = true;
    }
    expect(threw_check_violation, "LOCKED without locked_until must violate DB CHECK constraint");
}

void testSessionLifecycleAndZombiePrevention(PgDatabase& db, PgAuthRepository& repo)
{
    const TimePoint t0 = TimePoint{1'765'100'000'654'321us};
    const std::int64_t account_id = insertFixtureAccount(
        db, "it_pg_test_session_user", "$2b$04$dummyhash", Role::ThuQuy, "ACTIVE", t0);

    // 1. createSession + exact timestamp round-trip
    Session created{};
    {
        auto tx = repo.beginWrite();
        created = tx->createSession(account_id, t0);
        tx->commit();
    }
    expect(created.id.size() == 36);
    expect(created.account_id == account_id);
    expect(created.status == SessionStatus::Active);
    expect(created.started_at == t0);
    expect(created.last_activity_at == t0);
    expect(!created.ended_at.has_value());

    // 2. findSessionById: valid, missing valid UUID, malformed, uppercase, braced
    const auto found = repo.findSessionById(created.id);
    expect(found.has_value());
    expect(found->id == created.id);
    expect(found->started_at == t0);

    expect(!repo.findSessionById("00000000-0000-4000-8000-000000000000").has_value());
    expect(!repo.findSessionById("").has_value());
    expect(!repo.findSessionById("garbage-token").has_value());
    expect(!repo.findSessionById("{" + created.id + "}").has_value());
    expect(!repo.findSessionById(toUpperAscii(created.id)).has_value());

    // 3. updateSession: touch last_activity_at while ACTIVE
    Session active = *found;
    const TimePoint t1 = t0 + 5min;
    active.last_activity_at = t1;
    bool touch_ok = false;
    {
        auto tx = repo.beginWrite();
        touch_ok = tx->updateSession(active);
        tx->commit();
    }
    expect(touch_ok);
    expect(repo.findSessionById(created.id)->last_activity_at == t1);

    // 4. updateSession: transition ACTIVE -> LOGGED_OUT
    Session ending = active;
    const TimePoint t2 = t0 + 10min;
    ending.status = SessionStatus::LoggedOut;
    ending.ended_at = t2;
    bool logout_ok = false;
    {
        auto tx = repo.beginWrite();
        logout_ok = tx->updateSession(ending);
        tx->commit();
    }
    expect(logout_ok);

    const auto ended = repo.findSessionById(created.id);
    expect(ended.has_value());
    expect(ended->status == SessionStatus::LoggedOut);
    expect(ended->ended_at == t2);

    // 5. Zombie session resurrection defense: trying to set LOGGED_OUT back to ACTIVE must fail
    Session zombie_attempt = *ended;
    zombie_attempt.status = SessionStatus::Active;
    zombie_attempt.ended_at = std::nullopt;
    zombie_attempt.last_activity_at = t0 + 11min;
    bool zombie_ok = true;
    {
        auto tx = repo.beginWrite();
        zombie_ok = tx->updateSession(zombie_attempt);
    }
    expect(!zombie_ok, "terminated session must never transition back to ACTIVE");
    expect(repo.findSessionById(created.id)->status == SessionStatus::LoggedOut);

    // 6. Malformed session ID on updateSession returns false without throwing
    Session bad_id = active;
    bad_id.id = "not-a-uuid";
    bool bad_id_ok = true;
    {
        auto tx = repo.beginWrite();
        bad_id_ok = tx->updateSession(bad_id);
    }
    expect(!bad_id_ok);
}

void testAppendLoginHistoryAndEndToEndAuthService(PgDatabase& db, PgAuthRepository& repo)
{
    BcryptPasswordHasher hasher{4};
    AuthService service{repo, hasher};

    const TimePoint t0 = TimePoint{1'765'200'000'000'000us};
    const std::int64_t account_id = insertFixtureAccount(
        db, "it_pg_test_e2e_admin", hasher.hash("Correct@123"), Role::BQT, "ACTIVE", t0);

    // 1. Unknown username login writes NULL account_id audit row
    const auto unknown_res =
        service.login("it_pg_test_unknown_ghost", "Wrong@123", "127.0.0.1", t0);
    expect(!unknown_res.success);
    expect(unknown_res.error_code == AuthErrorCode::InvalidCredentials);

    // 2. Valid login (case-insensitive) + RBAC + idle timeout
    const auto login_res =
        service.login("IT_PG_TEST_E2E_ADMIN", "Correct@123", "10.0.0.1", t0 + 1s);
    expect(login_res.success);
    expect(login_res.session_id.has_value());
    expect(login_res.account_id == account_id);

    const std::string token = *login_res.session_id;
    const auto auth_ok = service.authorizeAction(token, Permission::ManageHousehold, t0 + 10min);
    expect(auth_ok.success);

    // Idle timeout (> 30 min since t0 + 10min) marks session EXPIRED in Postgres
    const auto expired_res =
        service.authorizeAction(token, Permission::ManageHousehold, t0 + 41min);
    expect(!expired_res.success);
    expect(expired_res.code == ErrorCode::kUnauthorized);
    expect(repo.findSessionById(token)->status == SessionStatus::Expired);

    // Verify login_history rows persisted in PostgreSQL
    pqxx::connection conn = db.openConnection();
    pqxx::read_transaction tx{conn};
    const auto rows =
        tx.exec("SELECT account_id, attempted_username, result, source_info "
                "FROM login_history "
                "WHERE LOWER(attempted_username) LIKE 'it\\_pg\\_test\\_%' ESCAPE '\\' "
                "ORDER BY id ASC");
    expect(rows.size() == 2);
    expect(rows[0]["account_id"].is_null());
    expect(rows[0]["result"].as<std::string>() == "FAILED_INVALID_CREDENTIALS");
    expect(rows[1]["account_id"].as<std::int64_t>() == account_id);
    expect(rows[1]["result"].as<std::string>() == "SUCCESS");
    expect(rows[1]["source_info"].as<std::string>() == "10.0.0.1");
}

void testWriteTransactionAtomicityAndRollback(PgDatabase& db, PgAuthRepository& repo)
{
    const TimePoint t0 = TimePoint{1'765'300'000'000'000us};
    const std::int64_t account_id = insertFixtureAccount(
        db, "it_pg_test_uow_user", "$2b$04$dummyhash", Role::BQT, "ACTIVE", t0);

    const auto initial = repo.findAccountById(account_id);
    expect(initial.has_value());
    expect(initial->version == 1);

    // A. RAII rollback: dropping IAuthWriteTransaction without commit() rolls back all 3 writes
    std::string rolled_back_session_id{};
    {
        auto tx = repo.beginWrite();
        Account updated = *initial;
        updated.failed_attempt_count = 3;
        updated.first_failed_attempt_at = t0;
        updated.updated_at = t0 + 1s;
        expect(tx->updateAccount(updated));

        const Session s = tx->createSession(account_id, t0 + 1s);
        rolled_back_session_id = s.id;

        tx->appendLoginHistory(LoginHistoryEntry{
            .account_id = account_id,
            .attempted_username = "it_pg_test_uow_user",
            .occurred_at = t0 + 1s,
            .result = LoginHistoryResult::Success,
            .source_info = "127.0.0.1",
        });
        // Intentionally NO tx->commit();
    }

    const auto after_drop = repo.findAccountById(account_id);
    expect(after_drop.has_value());
    expect(after_drop->version == 1, "uncommitted account update must roll back");
    expect(after_drop->failed_attempt_count == 0);
    expect(!repo.findSessionById(rolled_back_session_id).has_value(),
           "uncommitted session must roll back");

    // B. Mid-transaction DB error rolls back earlier valid writes in the same UoW
    std::string failed_tx_session_id{};
    bool threw_fk_violation = false;
    try {
        auto tx = repo.beginWrite();
        Account updated = *initial;
        updated.failed_attempt_count = 2;
        updated.first_failed_attempt_at = t0;
        updated.updated_at = t0 + 2s;
        expect(tx->updateAccount(updated));

        const Session s = tx->createSession(account_id, t0 + 2s);
        failed_tx_session_id = s.id;

        // Trigger a real FK violation on the 3rd write (non-existent account_id)
        tx->appendLoginHistory(LoginHistoryEntry{
            .account_id = -999999,
            .attempted_username = "it_pg_test_uow_user",
            .occurred_at = t0 + 2s,
            .result = LoginHistoryResult::Success,
            .source_info = "127.0.0.1",
        });
        tx->commit();
    }
    catch (const pqxx::foreign_key_violation&) {
        threw_fk_violation = true;
    }
    expect(threw_fk_violation, "non-existent account_id must violate FK constraint");
    expect(repo.findAccountById(account_id)->version == 1,
           "earlier account update must roll back on mid-tx error");
    expect(!repo.findSessionById(failed_tx_session_id).has_value(),
           "earlier createSession must roll back on mid-tx error");

    // C. Isolation before commit + atomic visibility after commit
    std::string committed_session_id{};
    {
        auto tx = repo.beginWrite();
        Account updated = *initial;
        updated.failed_attempt_count = 1;
        updated.first_failed_attempt_at = t0;
        updated.updated_at = t0 + 3s;
        expect(tx->updateAccount(updated));

        const Session s = tx->createSession(account_id, t0 + 3s);
        committed_session_id = s.id;

        tx->appendLoginHistory(LoginHistoryEntry{
            .account_id = account_id,
            .attempted_username = "it_pg_test_uow_user",
            .occurred_at = t0 + 3s,
            .result = LoginHistoryResult::Success,
            .source_info = "10.0.0.9",
        });

        // Before commit(): separate read connection sees none of the uncommitted writes
        expect(repo.findAccountById(account_id)->version == 1);
        expect(!repo.findSessionById(committed_session_id).has_value());

        tx->commit();
    }

    // After commit(): all 3 writes are durably visible together
    const auto after_commit = repo.findAccountById(account_id);
    expect(after_commit.has_value());
    expect(after_commit->version == 2);
    expect(after_commit->failed_attempt_count == 1);
    expect(repo.findSessionById(committed_session_id).has_value());

    pqxx::connection conn = db.openConnection();
    pqxx::read_transaction rtx{conn};
    const auto hist_rows = rtx.exec("SELECT source_info FROM login_history "
                                    "WHERE attempted_username = 'it_pg_test_uow_user'");
    expect(hist_rows.size() == 1);
    expect(hist_rows[0]["source_info"].as<std::string>() == "10.0.0.9");
}

void testRevokeAllActiveSessionsAndChangePasswordE2E(PgDatabase& db, PgAuthRepository& repo)
{
    BcryptPasswordHasher hasher{4};
    AuthService service{repo, hasher};

    const TimePoint t0 = TimePoint{1'765'400'000'000'000us};
    const std::int64_t user_a = insertFixtureAccount(
        db, "it_pg_test_chpw_a", hasher.hash("OldPass@123"), Role::BQT, "ACTIVE", t0);
    const std::int64_t user_b = insertFixtureAccount(
        db, "it_pg_test_chpw_b", hasher.hash("OtherPass@123"), Role::ThuQuy, "ACTIVE", t0);

    // 1. Direct repository test: revokeAllActiveSessions rolls back if uncommitted,
    //    and only revokes ACTIVE sessions of the target account when committed.
    Session a_s1{};
    Session a_s2{};
    Session a_logged_out{};
    Session b_s1{};
    {
        auto tx = repo.beginWrite();
        a_s1 = tx->createSession(user_a, t0);
        a_s2 = tx->createSession(user_a, t0 + 1s);
        a_logged_out = tx->createSession(user_a, t0 + 2s);
        b_s1 = tx->createSession(user_b, t0 + 2s);

        a_logged_out.status = SessionStatus::LoggedOut;
        a_logged_out.ended_at = t0 + 3s;
        expect(tx->updateSession(a_logged_out));
        tx->commit();
    }

    const TimePoint revoke_time = t0 + 10s;
    {
        auto tx = repo.beginWrite();
        const std::int64_t count = tx->revokeAllActiveSessions(user_a, revoke_time);
        expect(count == 2, "expected exactly 2 ACTIVE sessions for user_a");
        // Separate connection must still see ACTIVE before commit
        expect(repo.findSessionById(a_s1.id)->status == SessionStatus::Active);
        // Drop without commit -> RAII rollback
    }
    expect(repo.findSessionById(a_s1.id)->status == SessionStatus::Active);
    expect(repo.findSessionById(a_s2.id)->status == SessionStatus::Active);

    {
        auto tx = repo.beginWrite();
        expect(tx->revokeAllActiveSessions(user_a, revoke_time) == 2);
        tx->commit();
    }
    const auto a_s1_after = repo.findSessionById(a_s1.id);
    const auto a_s2_after = repo.findSessionById(a_s2.id);
    expect(a_s1_after->status == SessionStatus::Revoked && a_s1_after->ended_at == revoke_time);
    expect(a_s2_after->status == SessionStatus::Revoked && a_s2_after->ended_at == revoke_time);
    expect(repo.findSessionById(a_logged_out.id)->status == SessionStatus::LoggedOut);
    expect(repo.findSessionById(b_s1.id)->status == SessionStatus::Active);

    // 2. End-to-end AuthService::changePassword against real PostgreSQL + real bcrypt
    const auto login1 = service.login("it_pg_test_chpw_a", "OldPass@123", "10.0.0.1", t0 + 1min);
    const auto login2 = service.login("it_pg_test_chpw_a", "OldPass@123", "10.0.0.2", t0 + 2min);
    expect(login1.success && login1.session_id.has_value());
    expect(login2.success && login2.session_id.has_value());

    const TimePoint change_time = t0 + 5min;
    const Result changed =
        service.changePassword(*login1.session_id, "OldPass@123", "NewPassĐẹp2026", change_time);
    expect(changed.success);

    expect(repo.findSessionById(*login1.session_id)->status == SessionStatus::Revoked);
    expect(repo.findSessionById(*login1.session_id)->ended_at == change_time);
    expect(repo.findSessionById(*login2.session_id)->status == SessionStatus::Revoked);
    expect(repo.findSessionById(b_s1.id)->status == SessionStatus::Active);

    // Old password rejected, new Vietnamese UTF-8 password accepted
    expect(!service.login("it_pg_test_chpw_a", "OldPass@123", std::nullopt, t0 + 6min).success);
    expect(service.login("it_pg_test_chpw_a", "NewPassĐẹp2026", std::nullopt, t0 + 7min).success);
}

} // namespace

int main()
{
    // Security: require an explicit TEST_DATABASE_URL injected via environment; never hunt for
    // relative .env files, never fall back to hardcoded credentials, and never touch DATABASE_URL.
    const char* test_db_url = std::getenv("TEST_DATABASE_URL");
    if (test_db_url == nullptr || *test_db_url == '\0') {
        const char* require_pg = std::getenv("REQUIRE_PG_TESTS");
        if (require_pg != nullptr && std::string_view{require_pg} == "1") {
            std::cerr << "[FAIL] TEST_DATABASE_URL is not set.\n";
            return 1;
        }
        std::cout << "[SKIP] TEST_DATABASE_URL not set; skipping live PostgreSQL tests.\n";
        return 0;
    }

    PgDatabase db{test_db_url};
    if (!db.ping()) {
        std::cerr << "[FAIL] PostgreSQL is not reachable at TEST_DATABASE_URL.\n";
        return 1;
    }

    ScopedDbCleanup cleanup{db};

    PgAuthRepository repo{db};
    testAccountQueriesAndOptimisticLocking(db, repo);
    testSessionLifecycleAndZombiePrevention(db, repo);
    testAppendLoginHistoryAndEndToEndAuthService(db, repo);
    testWriteTransactionAtomicityAndRollback(db, repo);
    testRevokeAllActiveSessionsAndChangePasswordE2E(db, repo);

    std::cout << "[PASS] All PgAuthRepository PostgreSQL integration tests passed!\n";
    return 0;
}
