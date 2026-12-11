#pragma once

#include "core/db/pg_database.hpp"
#include "modules/auth/domain/auth_repositories.hpp"

#include <cstdint>
#include <optional>
#include <string_view>

namespace it3180::auth {

class PgAuthRepository final : public IAuthRepository {
public:
    explicit PgAuthRepository(PgDatabase& db);

    std::optional<Account> findAccountByUsername(std::string_view username) const override;
    std::optional<Account> findAccountById(std::int64_t account_id) const override;
    bool updateAccount(const Account& account) override;

    Session createSession(std::int64_t account_id, TimePoint now) override;
    std::optional<Session> findSessionById(std::string_view session_id) const override;
    bool updateSession(const Session& session) override;

    void appendLoginHistory(const LoginHistoryEntry& entry) override;

private:
    PgDatabase& db_;
};

} // namespace it3180::auth
