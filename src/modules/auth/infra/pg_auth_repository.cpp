#include "modules/auth/infra/pg_auth_repository.hpp"

#include "core/db/pg_database.hpp"
#include "core/types.hpp"
#include "modules/auth/domain/auth_models.hpp"
#include "modules/auth/domain/auth_repositories.hpp"

#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <pqxx/pqxx>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

namespace it3180::auth {

// These are file-scoped helpers.
namespace {

class PgAuthWriteTransaction final : public IAuthTransactionWriter {
public:
    explicit PgAuthWriteTransaction(const PgDatabase& db) : cx_{db.openConnection()}, tx_{cx_} {}

    std::optional<Account> createAccount(const NewAccount& new_account) override;
    bool updateAccount(const Account& account) override;
    Session createSession(std::int64_t account_id, TimePoint now) override;
    bool updateSession(const Session& session) override;
    void appendLoginHistory(const LoginHistoryEntry& entry) override;
    std::int64_t revokeAllActiveSessions(std::int64_t account_id, TimePoint now) override;
    bool createRegistrationCode(const Sha256Digest& code_hash, Role role, std::int64_t issued_by,
                                TimePoint issued_at, TimePoint expires_at) override;
    bool consumeRegistrationCode(const Sha256Digest& code_hash, Role expected_role,
                                 std::int64_t used_by_account_id, TimePoint used_at) override;
    void commit() override { tx_.commit(); }

private:
    pqxx::connection cx_;
    pqxx::work tx_;
};

std::optional<AccountStatus> parseAccountStatus(std::string_view input)
{
    if (input == "ACTIVE") {
        return AccountStatus::Active;
    }
    if (input == "LOCKED") {
        return AccountStatus::Locked;
    }
    if (input == "DISABLED") {
        return AccountStatus::Disabled;
    }
    return std::nullopt;
}

std::string_view accountStatusToString(AccountStatus account_status)
{
    switch (account_status) {
        case AccountStatus::Active:
            return "ACTIVE";
        case AccountStatus::Locked:
            return "LOCKED";
        case AccountStatus::Disabled:
            return "DISABLED";
    }
    throw std::invalid_argument("Unknown AccountStatus value.");
}

Account mapAccountRow(const pqxx::row& row)
{
    Account result{};
    result.id = row["id"].as<std::int64_t>();
    result.username = row["username"].as<std::string>();
    result.password_hash = row["password_hash"].as<std::string>();
    std::optional<Role> role_opt = parseRole(row["role"].as<std::string_view>());
    std::optional<AccountStatus> status_opt =
        parseAccountStatus(row["status"].as<std::string_view>());
    if (!role_opt.has_value() || !status_opt.has_value()) {
        throw std::runtime_error("Invalid role or status in accounts table for id=" +
                                 std::to_string(result.id));
    }
    result.role = role_opt.value();
    result.status = status_opt.value();
    result.failed_attempt_count = row["failed_attempt_count"].as<std::int16_t>();
    result.first_failed_attempt_at =
        epochMicroToTimePoint(row["first_failed_attempt_at_us"].as<std::optional<std::int64_t>>());
    result.locked_until =
        epochMicroToTimePoint(row["locked_until_us"].as<std::optional<std::int64_t>>());
    result.version = row["version"].as<std::int32_t>();
    result.created_at = epochMicroToTimePoint(row["created_at_us"].as<std::int64_t>()).value();
    result.updated_at = epochMicroToTimePoint(row["updated_at_us"].as<std::int64_t>()).value();
    result.full_name = row["full_name"].as<std::optional<std::string>>();
    result.phone = row["phone"].as<std::optional<std::string>>();
    return result;
}

constexpr std::string_view kInsertAccountQueryPrefix{
    "INSERT INTO accounts "
    "(username, password_hash, role, full_name, phone, created_at, updated_at) "
    "VALUES ("
    "$1, "
    "$2, "
    "$3, "
    "$4, "
    "$5, "
    "TIMESTAMPTZ 'EPOCH' + ($6::BIGINT * INTERVAL '1 microsecond'), "
    "TIMESTAMPTZ 'EPOCH' + ($6::BIGINT * INTERVAL '1 microsecond')"
    ") "
    "ON CONFLICT (LOWER(username)) DO NOTHING "
    "RETURNING "};

constexpr std::string_view kAccountColumns{
    "id, username, password_hash, role, status, failed_attempt_count,"
    "((extract(epoch from first_failed_attempt_at))*1000000)::BIGINT as first_failed_attempt_at_us,"
    "((extract(epoch from locked_until))*1000000)::BIGINT as locked_until_us,"
    "version,"
    "((extract(epoch from created_at))*1000000)::BIGINT as created_at_us,"
    "((extract(epoch from updated_at))*1000000)::BIGINT as updated_at_us,"
    "full_name, phone "};

std::optional<Account> PgAuthWriteTransaction::createAccount(const NewAccount& new_account)
{
    const std::string kInsertAccountQuery{std::string{kInsertAccountQueryPrefix} +
                                          std::string{kAccountColumns}};
    pqxx::params parms{new_account.username,
                       new_account.password_hash,
                       roleToString(new_account.role),
                       new_account.full_name,
                       new_account.phone,
                       timePointToEpochMicro(new_account.created_at)};

    pqxx::result res{tx_.exec(kInsertAccountQuery, parms)};
    if (res.empty()) {
        return std::nullopt;
    }

    return mapAccountRow(res[0]);
}

} // namespace

PgAuthRepository::PgAuthRepository(PgDatabase& db) : db_{db} {}

std::optional<Account> PgAuthRepository::findAccountById(std::int64_t account_id) const
{
    pqxx::connection cx{db_.openConnection()};
    pqxx::read_transaction tx{cx};

    pqxx::result res{
        tx.exec("SELECT " + std::string(kAccountColumns) + " FROM accounts " + " where id = $1",
                pqxx::params{account_id})};

    if (res.empty()) {
        return std::nullopt;
    }

    return mapAccountRow(res[0]);
}

std::optional<Account> PgAuthRepository::findAccountByUsername(std::string_view username) const
{
    pqxx::connection cx{db_.openConnection()};
    pqxx::read_transaction tx{cx};
    pqxx::result res{tx.exec("SELECT " + std::string(kAccountColumns) + " FROM accounts " +
                                 " where lower(username) = lower($1)",
                             pqxx::params{username})};
    if (res.empty()) {
        return std::nullopt;
    }
    return mapAccountRow(res[0]);
}

namespace {

bool PgAuthWriteTransaction::updateAccount(const Account& account)
{
    constexpr std::string_view kUpdateAccountQuery{
        "update accounts "
        "set password_hash=$1,"
        "status=$2,"
        "failed_attempt_count=$3,"
        "first_failed_attempt_at=TIMESTAMPTZ 'epoch' + ($4::BIGINT * INTERVAL '1 microsecond'),"
        "locked_until=TIMESTAMPTZ 'epoch' + ($5::BIGINT * INTERVAL '1 microsecond'),"
        "version=version+1,"
        "updated_at=TIMESTAMPTZ 'epoch' + ($6::BIGINT * INTERVAL '1 microsecond') "
        "where id=$7 AND version=$8"};
    pqxx::params parms{account.password_hash,
                       accountStatusToString(account.status),
                       account.failed_attempt_count,
                       timePointToEpochMicro(account.first_failed_attempt_at),
                       timePointToEpochMicro(account.locked_until),
                       timePointToEpochMicro(account.updated_at),
                       account.id,
                       account.version};
    pqxx::result res{tx_.exec(kUpdateAccountQuery, parms)};

    if (res.affected_rows() != 1) {
        return false;
    }

    return true;
}

std::optional<SessionStatus> parseSessionStatus(std::string_view input)
{
    if (input == "ACTIVE") {
        return SessionStatus::Active;
    }
    if (input == "EXPIRED") {
        return SessionStatus::Expired;
    }
    if (input == "REVOKED") {
        return SessionStatus::Revoked;
    }
    if (input == "LOGGED_OUT") {
        return SessionStatus::LoggedOut;
    }
    return std::nullopt;
}

std::string_view sessionStatusToString(SessionStatus session_status)
{
    switch (session_status) {
        case SessionStatus::Active:
            return "ACTIVE";
        case SessionStatus::Expired:
            return "EXPIRED";
        case SessionStatus::Revoked:
            return "REVOKED";
        case SessionStatus::LoggedOut:
            return "LOGGED_OUT";
    }
    throw std::invalid_argument("Unknown SessionStatus value.");
}

bool isValidUUID(const std::string_view session_id)
{
    // Example UUID: a0eebc99-9c0b-4ef8-bb6d-6bb9bd380a11
    // The only uuid that we encounter is generated by PostgreSQL so we do  the least possible work
    // to check the uuid, if the uuid is not in non-standard form then it can come from other source
    // so it will be rejected, another reason is that, we don't have time to that(main reason)
    constexpr std::string_view kMask{"a0eebc99-9c0b-4ef8-bb6d-6bb9bd380a11"};
    if (kMask.size() != session_id.size()) {
        return false;
    }
    for (int i{0}; i < std::ssize(kMask); ++i) {
        if (kMask[i] == '-') {
            if (session_id[i] != '-') {
                return false;
            }
        }
        else {
            const char c{session_id[i]};
            bool is_lower_hex{(c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')};
            if (!is_lower_hex) {
                return false;
            }
        }
    }
    return true;
}

Session mapSessionRow(const pqxx::row& row)
{
    Session session{};
    session.id = row["id"].as<std::string>();
    session.account_id = row["account_id"].as<std::int64_t>();
    std::optional<SessionStatus> status_opt =
        parseSessionStatus(row["status"].as<std::string_view>());
    if (!status_opt.has_value()) {
        throw std::runtime_error("Invalid status in sessions table for id=" + session.id);
    }
    session.status = status_opt.value();
    session.started_at = epochMicroToTimePoint(row["started_at_us"].as<std::int64_t>()).value();
    session.last_activity_at =
        epochMicroToTimePoint(row["last_activity_at_us"].as<std::int64_t>()).value();
    session.ended_at = epochMicroToTimePoint(row["ended_at_us"].as<std::optional<std::int64_t>>());
    return session;
}

constexpr std::string_view kInsertSessionQueryPrefix{
    "INSERT INTO sessions (account_id,started_at, last_activity_at) "
    "VALUES "
    "("
    "$1,"
    "TIMESTAMPTZ 'EPOCH'+ ($2::BIGINT * INTERVAL '1 microsecond'),"
    "TIMESTAMPTZ 'EPOCH'+ ($2::BIGINT * INTERVAL '1 microsecond') "
    ") "
    "RETURNING "};

constexpr std::string_view kSessionColumns{
    "id, account_id, status, "
    "(EXTRACT(EPOCH FROM started_at) * 1000000)::BIGINT AS started_at_us, "
    "(EXTRACT(EPOCH FROM last_activity_at) *1000000)::BIGINT  AS last_activity_at_us, "
    "(EXTRACT(EPOCH FROM ended_at)*1000000)::BIGINT AS ended_at_us "};

Session PgAuthWriteTransaction::createSession(std::int64_t account_id, TimePoint now)
{

    pqxx::row row{tx_.exec(std::string{kInsertSessionQueryPrefix} + std::string{kSessionColumns},
                           pqxx::params{account_id, timePointToEpochMicro(now)})
                      .one_row()};
    Session session{mapSessionRow(row)};

    return session;
}

bool PgAuthWriteTransaction::updateSession(const Session& session)
{
    if (!isValidUUID(session.id)) {
        return false;
    }
    constexpr std::string_view kUpdateQuery{
        "UPDATE sessions "
        "SET status=$1,"
        "last_activity_at=TIMESTAMPTZ 'EPOCH'+ ($2::BIGINT * INTERVAL '1 microsecond'), "
        "ended_at=TIMESTAMPTZ 'EPOCH' + ($3::BIGINT * INTERVAL '1 microsecond') "
        "WHERE id=$4::uuid AND status = 'ACTIVE' "};
    pqxx::params parms{sessionStatusToString(session.status),
                       timePointToEpochMicro(session.last_activity_at),
                       timePointToEpochMicro(session.ended_at), session.id};
    pqxx::result result{tx_.exec(kUpdateQuery, parms)};

    if (result.affected_rows() != 1) {
        return false;
    }
    return true;
}

constexpr std::string_view kRevokeAllActiveSessionsQuery{
    "UPDATE sessions "
    "SET status = 'REVOKED', "
    "ended_at = TIMESTAMPTZ 'EPOCH' + ($1::BIGINT * INTERVAL '1 microsecond') "
    "WHERE account_id = $2 AND status = 'ACTIVE'"};

std::int64_t PgAuthWriteTransaction::revokeAllActiveSessions(std::int64_t account_id, TimePoint now)
{
    pqxx::params parms{timePointToEpochMicro(now), account_id};
    pqxx::result result{tx_.exec(kRevokeAllActiveSessionsQuery, parms)};
    return static_cast<std::int64_t>(result.affected_rows());
}

} // namespace
std::optional<Session> PgAuthRepository::findSessionById(std::string_view session_id) const
{
    if (!isValidUUID(session_id)) {
        return std::nullopt;
    }
    pqxx::connection cx{db_.openConnection()};

    pqxx::read_transaction tx{cx};

    const std::string kFindSessionQuery{"SELECT " + std::string{kSessionColumns} +
                                        "FROM "
                                        "sessions "
                                        "WHERE id = $1::uuid"};

    pqxx::result result{tx.exec(kFindSessionQuery, pqxx::params{session_id})};

    if (result.empty()) {
        return std::nullopt;
    }
    return mapSessionRow(result[0]);
}

namespace {

std::string_view loginHistoryResultToString(LoginHistoryResult result)
{
    switch (result) {
        case LoginHistoryResult::Success:
            return "SUCCESS";
        case LoginHistoryResult::FailedInvalidCredentials:
            return "FAILED_INVALID_CREDENTIALS";
        case LoginHistoryResult::FailedAccountLocked:
            return "FAILED_ACCOUNT_LOCKED";
        case LoginHistoryResult::FailedAccountDisabled:
            return "FAILED_ACCOUNT_DISABLED";
    }
    throw std::invalid_argument("Unknown LoginHistoryResult value.");
}

void PgAuthWriteTransaction::appendLoginHistory(const LoginHistoryEntry& entry)
{
    constexpr std::string_view kAppendLoginHistoryQuery{
        "INSERT INTO login_history "
        "(account_id, attempted_username, occurred_at, result, source_info) "
        "VALUES "
        "( "
        "$1, $2, "
        "TIMESTAMPTZ 'EPOCH' + ($3::BIGINT * INTERVAL '1 microsecond'), "
        "$4, $5 "
        ")"};
    pqxx::params parms{entry.account_id, entry.attempted_username,
                       timePointToEpochMicro(entry.occurred_at),
                       loginHistoryResultToString(entry.result), entry.source_info};
    (void)tx_.exec(kAppendLoginHistoryQuery, parms);
}

pqxx::bytes_view toBytesView(const Sha256Digest& digest) noexcept
{
    const auto bytes{std::as_bytes(std::span{digest})};
    return {bytes.data(), bytes.size()};
}

Sha256Digest toSha256Digest(const pqxx::bytes& bytes)
{
    Sha256Digest result{};
    if (bytes.size() != result.size()) {
        throw std::runtime_error("Unexpected SHA-256 digest length from PostgreSQL: expected " +
                                 std::to_string(result.size()) + " bytes, got " +
                                 std::to_string(bytes.size()) + ".");
    }
    std::memcpy(result.data(), bytes.data(), result.size());
    return result;
}

constexpr std::string_view kRegistrationCodeColumns{
    "code_hash, role, issued_by, "
    "(EXTRACT(EPOCH FROM issued_at) * 1000000)::BIGINT AS issued_at_us, "
    "(EXTRACT(EPOCH FROM expires_at) * 1000000)::BIGINT AS expires_at_us, "
    "(EXTRACT(EPOCH FROM used_at) * 1000000)::BIGINT AS used_at_us, "
    "used_by_account_id "};

bool PgAuthWriteTransaction::createRegistrationCode(const Sha256Digest& code_hash, Role role,
                                                    std::int64_t issued_by, TimePoint issued_at,
                                                    TimePoint expires_at)
{
    constexpr std::string_view kInsertRegistrationCode{
        "INSERT INTO registration_codes"
        "(code_hash, role, issued_by, issued_at, expires_at)"
        "VALUES"
        "("
        "$1,"
        "$2,"
        "$3,"
        "TIMESTAMPTZ 'EPOCH' + ($4::BIGINT * INTERVAL '1 MICROSECOND'),"
        "TIMESTAMPTZ 'EPOCH' + ($5::BIGINT * INTERVAL '1 MICROSECOND')"
        ") "
        "ON CONFLICT (code_hash) DO NOTHING"};

    pqxx::params parms{toBytesView(code_hash), roleToString(role), issued_by,
                       timePointToEpochMicro(issued_at), timePointToEpochMicro(expires_at)};

    pqxx::result result{tx_.exec(kInsertRegistrationCode, parms)};

    return (result.affected_rows() == 1);
}

bool PgAuthWriteTransaction::consumeRegistrationCode(const Sha256Digest& code_hash,
                                                     Role expected_role,
                                                     std::int64_t used_by_account_id,
                                                     TimePoint used_at)
{
    constexpr std::string_view kUpdateRegistrationCodeQuery{
        "UPDATE registration_codes "
        "SET used_at = TIMESTAMPTZ 'EPOCH' + ($1::BIGINT * INTERVAL '1 MICROSECOND'),"
        " used_by_account_id = $2 "
        "WHERE used_at IS NULL "
        "AND code_hash = $3 "
        "AND issued_at <= TIMESTAMPTZ 'EPOCH' + ($1::BIGINT * INTERVAL '1 MICROSECOND') "
        "AND expires_at > TIMESTAMPTZ 'EPOCH' + ($1::BIGINT * INTERVAL '1 MICROSECOND') "
        "AND role = $4"};

    pqxx::params parms{timePointToEpochMicro(used_at), used_by_account_id, toBytesView(code_hash),
                       roleToString(expected_role)};

    pqxx::result result{tx_.exec(kUpdateRegistrationCodeQuery, parms)};

    return result.affected_rows() == 1;
}

RegistrationCode mapRegistrationCodeRow(const pqxx::row& row)
{
    RegistrationCode result{};
    result.code_hash = toSha256Digest(row["code_hash"].as<pqxx::bytes>());
    std::optional<Role> role_opt = parseRole(row["role"].as<std::string_view>());
    if (!role_opt.has_value()) {
        throw std::runtime_error("Invalid role");
    }
    result.role = role_opt.value();
    result.issued_by = row["issued_by"].as<std::int64_t>();
    result.issued_at = epochMicroToTimePoint(row["issued_at_us"].as<std::int64_t>()).value();
    result.expires_at = epochMicroToTimePoint(row["expires_at_us"].as<std::int64_t>()).value();
    result.used_at = epochMicroToTimePoint(row["used_at_us"].as<std::optional<std::int64_t>>());
    result.used_by_account_id = row["used_by_account_id"].as<std::optional<std::int64_t>>();

    return result;
}
} // namespace
std::optional<RegistrationCode>
PgAuthRepository::findRegistrationCodeByHash(const Sha256Digest& code_hash) const
{
    pqxx::connection cx{db_.openConnection()};

    pqxx::read_transaction tx{cx};

    pqxx::result result{tx.exec("SELECT " + std::string{kRegistrationCodeColumns} +
                                    "FROM registration_codes WHERE code_hash = $1",
                                pqxx::params{toBytesView(code_hash)})};

    if (result.empty()) {
        return std::nullopt;
    }

    return mapRegistrationCodeRow(result[0]);
}
std::unique_ptr<IAuthTransactionWriter> PgAuthRepository::beginWrite()
{
    return std::make_unique<PgAuthWriteTransaction>(db_);
}

} // namespace it3180::auth
