#include "modules/auth/infra/pg_auth_repository.hpp"

#include <pqxx/pqxx>
#include <stdexcept>

namespace it3180 {
namespace {

double epoch(TimePoint now)
{
    return std::chrono::duration<double>(now.time_since_epoch()).count();
}

TimePoint fromEpoch(double seconds)
{
    return TimePoint{
        std::chrono::duration_cast<TimePoint::duration>(std::chrono::duration<double>{seconds})};
}

Role parseRole(std::string_view role)
{
    if (role == "BQT") {
        return Role::BQT;
    }
    if (role == "THU_QUY") {
        return Role::ThuQuy;
    }
    throw std::runtime_error("Unknown account role");
}

const char* roleName(Role role) { return role == Role::BQT ? "BQT" : "THU_QUY"; }

AccountStatus parseStatus(std::string_view status)
{
    if (status == "ACTIVE") {
        return AccountStatus::kActive;
    }
    if (status == "LOCKED") {
        return AccountStatus::kLocked;
    }
    if (status == "DISABLED") {
        return AccountStatus::kDisabled;
    }
    throw std::runtime_error("Unknown account status");
}

const char* statusName(AccountStatus status)
{
    switch (status) {
        case AccountStatus::kActive:
            return "ACTIVE";
        case AccountStatus::kLocked:
            return "LOCKED";
        case AccountStatus::kDisabled:
            return "DISABLED";
    }
    throw std::runtime_error("Unknown account status");
}

class PgAuthTransaction final : public IAuthTransaction {
public:
    explicit PgAuthTransaction(const std::string& connection_string)
        : connection_(connection_string), tx_(connection_)
    {
    }

    std::optional<AuthAccount> findAccount(std::string_view username) override
    {
        const auto rows =
            tx_.exec("SELECT id, username, password_hash, role, status, failed_attempt_count, "
                     "EXTRACT(EPOCH FROM locked_until)::float8, "
                     "EXTRACT(EPOCH FROM first_failed_attempt_at)::float8 FROM accounts "
                     "WHERE LOWER(username) = LOWER($1) FOR UPDATE",
                     pqxx::params{std::string{username}});
        if (rows.empty()) {
            return std::nullopt;
        }
        const auto row = rows[0];
        AuthAccount account{row[0].as<std::int64_t>(),
                            row[1].as<std::string>(),
                            row[2].as<std::string>(),
                            parseRole(row[3].c_str()),
                            parseStatus(row[4].c_str()),
                            row[5].as<int>(),
                            std::nullopt,
                            std::nullopt};
        if (!row[6].is_null()) {
            account.locked_until = fromEpoch(row[6].as<double>());
        }
        if (!row[7].is_null()) {
            account.first_failed_attempt_at = fromEpoch(row[7].as<double>());
        }
        return account;
    }

    void updateAccount(const AuthAccount& account, TimePoint now) override
    {
        // Khai báo cùng kiểu ở mọi chỗ dùng tham số để PostgreSQL không suy ra hai kiểu khác nhau.
        tx_.exec("UPDATE accounts SET status=$2::varchar, failed_attempt_count=$3::smallint, "
                 "first_failed_attempt_at=CASE WHEN $6::boolean THEN to_timestamp($7::float8) "
                 "ELSE NULL END, "
                 "locked_until=CASE WHEN $2::varchar='LOCKED' THEN to_timestamp($4::float8) ELSE "
                 "NULL END, "
                 "updated_at=to_timestamp($5::float8), version=version+1 WHERE id=$1",
                 pqxx::params{account.id, statusName(account.status), account.failed_attempt_count,
                              account.locked_until ? epoch(*account.locked_until) : 0.0, epoch(now),
                              account.first_failed_attempt_at.has_value(),
                              account.first_failed_attempt_at
                                  ? epoch(*account.first_failed_attempt_at)
                                  : 0.0});
    }

    void appendLoginHistory(std::optional<std::int64_t> account_id, std::string_view username,
                            std::string_view result, TimePoint now) override
    {
        tx_.exec("INSERT INTO login_history(account_id, attempted_username, result, occurred_at) "
                 "VALUES($1::bigint,LEFT($2,64),$3,to_timestamp($4::float8))",
                 pqxx::params{account_id, std::string{username}, std::string{result}, epoch(now)});
    }

    void updatePassword(std::int64_t account_id, std::string_view hash, TimePoint now) override
    {
        tx_.exec("UPDATE accounts SET password_hash=$2, updated_at=to_timestamp($3::float8), "
                 "version=version+1 WHERE id=$1",
                 pqxx::params{account_id, std::string{hash}, epoch(now)});
    }

    std::string issueRegistrationCode(std::string_view issuer, Role role, TimePoint now) override
    {
        // Sáu byte ngẫu nhiên tạo thành mã 8 ký tự. CSDL chỉ giữ giá trị SHA-256 của mã.
        const auto result = tx_.exec(
            "WITH generated AS MATERIALIZED ("
            "  SELECT translate(encode(substring(uuid_send(gen_random_uuid()) from 1 for 6),"
            "    'base64'), '+/', '-_') AS code"
            "), inserted AS ("
            "  INSERT INTO registration_codes(code_hash, role, issued_by, issued_at)"
            "  SELECT sha256(convert_to(g.code,'UTF8')), $2, a.id, to_timestamp($3::float8)"
            "  FROM generated g CROSS JOIN accounts a WHERE LOWER(a.username)=LOWER($1) RETURNING "
            "code_hash"
            ") SELECT g.code FROM generated g JOIN inserted i"
            " ON i.code_hash=sha256(convert_to(g.code,'UTF8'))",
            pqxx::params{std::string{issuer}, roleName(role), epoch(now)});
        if (result.empty()) {
            throw std::runtime_error("Could not issue registration code");
        }
        return result[0][0].as<std::string>();
    }

    std::optional<AccountContact> findContact(std::string_view username) override
    {
        const auto rows =
            tx_.exec("SELECT coalesce(full_name,''), coalesce(phone,''), coalesce(email,'') "
                     "FROM accounts WHERE LOWER(username)=LOWER($1)",
                     pqxx::params{std::string{username}});
        if (rows.empty()) {
            return std::nullopt;
        }
        return AccountContact{rows[0][0].as<std::string>(), rows[0][1].as<std::string>(),
                              rows[0][2].as<std::string>()};
    }

    void updateContact(std::string_view username, const AccountContact& contact) override
    {
        tx_.exec(
            "UPDATE accounts SET full_name=$2, phone=NULLIF($3,''), email=NULLIF($4,''), "
            "updated_at=clock_timestamp(), version=version+1 WHERE LOWER(username)=LOWER($1)",
            pqxx::params{std::string{username}, contact.full_name, contact.phone, contact.email});
    }

    bool useRegistrationCode(std::string_view code, Role role, TimePoint now) override
    {
        return !tx_.exec("UPDATE registration_codes SET used_at=to_timestamp($3::float8)"
                         " WHERE code_hash=sha256(convert_to($1,'UTF8')) AND role=$2"
                         " AND used_at IS NULL AND issued_at<=to_timestamp($3::float8)"
                         " AND issued_at > to_timestamp($3::float8) - INTERVAL '24 hours'"
                         " RETURNING code_hash",
                         pqxx::params{std::string{code}, roleName(role), epoch(now)})
                    .empty();
    }

    bool insertAccount(const RegistrationRequest& request, std::string_view hash) override
    {
        return !tx_.exec("INSERT INTO accounts(username, full_name, phone, password_hash, role)"
                         " VALUES($1,$2,$3,$4,$5) ON CONFLICT (lower(username)) DO NOTHING "
                         "RETURNING id",
                         pqxx::params{request.username, request.full_name, request.phone,
                                      std::string{hash}, roleName(request.role)})
                    .empty();
    }

    std::string createSession(std::int64_t account_id, TimePoint now) override
    {
        const auto rows = tx_.exec(
            "INSERT INTO sessions(account_id, started_at, last_activity_at) "
            "VALUES($1,to_timestamp($2::float8),to_timestamp($2::float8)) RETURNING id::text",
            pqxx::params{account_id, epoch(now)});
        return rows[0][0].as<std::string>();
    }

    std::optional<AuthSession> findSession(std::string_view token) override
    {
        const auto rows =
            tx_.exec("SELECT a.username, a.role, a.status, s.status, "
                     "EXTRACT(EPOCH FROM s.last_activity_at)::float8, "
                     "EXTRACT(EPOCH FROM s.started_at)::float8 FROM sessions s "
                     "JOIN accounts a ON a.id=s.account_id WHERE s.id=$1::uuid FOR UPDATE OF s, a",
                     pqxx::params{std::string{token}});
        if (rows.empty()) {
            return std::nullopt;
        }
        const auto row = rows[0];
        return AuthSession{SessionInfo{row[0].as<std::string>(), parseRole(row[1].c_str())},
                           parseStatus(row[2].c_str()), row[3].as<std::string>(),
                           fromEpoch(row[4].as<double>()), fromEpoch(row[5].as<double>())};
    }

    void touchSession(std::string_view token, TimePoint now) override
    {
        tx_.exec("UPDATE sessions SET "
                 "last_activity_at=GREATEST(last_activity_at,to_timestamp($2::float8)) "
                 "WHERE id=$1::uuid AND status='ACTIVE'",
                 pqxx::params{std::string{token}, epoch(now)});
    }

    void endSession(std::string_view token, std::string_view status, TimePoint now) override
    {
        tx_.exec("UPDATE sessions SET status=$2, ended_at=to_timestamp($3::float8) "
                 "WHERE id=$1::uuid AND status='ACTIVE'",
                 pqxx::params{std::string{token}, std::string{status}, epoch(now)});
    }

    void revokeOtherSessions(std::int64_t account_id, std::string_view keep_token,
                             TimePoint now) override
    {
        if (keep_token.empty()) {
            tx_.exec("UPDATE sessions SET status='REVOKED', ended_at=to_timestamp($2::float8) "
                     "WHERE account_id=$1 AND status='ACTIVE'",
                     pqxx::params{account_id, epoch(now)});
        }
        else {
            tx_.exec("UPDATE sessions SET status='REVOKED', ended_at=to_timestamp($3::float8) "
                     "WHERE account_id=$1 AND status='ACTIVE' AND id<>$2::uuid",
                     pqxx::params{account_id, std::string{keep_token}, epoch(now)});
        }
    }

    void commit() override { tx_.commit(); }

private:
    pqxx::connection connection_;
    pqxx::work tx_;
};

} // namespace

PgAuthRepository::PgAuthRepository(std::string connection_string)
    : connection_string_(std::move(connection_string))
{
}

std::unique_ptr<IAuthTransaction> PgAuthRepository::begin() const
{
    return std::make_unique<PgAuthTransaction>(connection_string_);
}

bool PgAuthRepository::ping() const
{
    pqxx::connection connection(connection_string_);
    pqxx::work tx(connection);
    const auto rows = tx.exec("SELECT CASE WHEN to_regclass('accounts') IS NOT NULL "
                              "AND to_regclass('sessions') IS NOT NULL "
                              "AND to_regclass('login_history') IS NOT NULL THEN 1 ELSE 0 END");
    tx.commit();
    return !rows.empty() && rows[0][0].as<int>() == 1;
}

} // namespace it3180
