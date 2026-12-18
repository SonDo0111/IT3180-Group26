#pragma once

#include "core/db/pg_database.hpp"
#include "modules/auth/domain/auth_repositories.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>

namespace it3180::auth {

class PgAuthRepository final : public IAuthRepository {
public:
    explicit PgAuthRepository(PgDatabase& db);

    std::optional<Account> findAccountByUsername(std::string_view username) const override;
    std::optional<Account> findAccountById(std::int64_t account_id) const override;

    std::optional<Session> findSessionById(std::string_view session_id) const override;

    std::optional<RegistrationCode>
    findRegistrationCodeByHash(const Sha256Digest& code_hash) const override;
    std::unique_ptr<IAuthTransactionWriter> beginWrite() override;

private:
    PgDatabase& db_;
};

} // namespace it3180::auth
