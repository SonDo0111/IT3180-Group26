#pragma once

#include "core/types.hpp"
#include "modules/auth/domain/auth_models.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>

namespace it3180::auth {

class IAuthTransactionWriter {
public:
    virtual ~IAuthTransactionWriter() = default;

    IAuthTransactionWriter(const IAuthTransactionWriter&) = delete;
    IAuthTransactionWriter& operator=(const IAuthTransactionWriter&) = delete;
    IAuthTransactionWriter(IAuthTransactionWriter&&) = delete;
    IAuthTransactionWriter& operator=(IAuthTransactionWriter&&) = delete;

    // Accounts
    virtual std::optional<Account> createAccount(const NewAccount& new_account) = 0;
    virtual bool updateAccount(const Account& account) = 0;
    // Sessions
    virtual bool updateSession(const Session& session) = 0;
    virtual Session createSession(std::int64_t account_id, TimePoint now) = 0;
    // Login Audit History (append-only)
    virtual void appendLoginHistory(const LoginHistoryEntry& entry) = 0;
    virtual std::int64_t revokeAllActiveSessions(std::int64_t account_id, TimePoint now) = 0;
    // Registration Code
    virtual bool createRegistrationCode(const Sha256Digest& code_hash, Role role,
                                        std::int64_t issued_by, TimePoint issued_at,
                                        TimePoint expires_at) = 0;
    virtual bool consumeRegistrationCode(const Sha256Digest& code_hash, Role expected_role,
                                         std::int64_t used_by_account_id, TimePoint used_at) = 0;
    virtual void commit() = 0;

protected:
    IAuthTransactionWriter() = default;
};
class IAuthRepository {
public:
    virtual ~IAuthRepository() = default;

    // Delete implicit copy/move constructor
    IAuthRepository(const IAuthRepository&) = delete;
    IAuthRepository& operator=(const IAuthRepository&) = delete;
    IAuthRepository(IAuthRepository&&) = delete;
    IAuthRepository& operator=(IAuthRepository&&) = delete;

    // Accounts
    virtual std::optional<Account> findAccountByUsername(std::string_view username) const = 0;
    virtual std::optional<Account> findAccountById(std::int64_t account_id) const = 0;

    // Sessions
    virtual std::optional<Session> findSessionById(std::string_view session_id) const = 0;

    // Registration Codes
    virtual std::optional<RegistrationCode>
    findRegistrationCodeByHash(const Sha256Digest& code_hash) const = 0;
    // Write worker
    virtual std::unique_ptr<IAuthTransactionWriter> beginWrite() = 0;

protected:
    IAuthRepository() = default;
};

} // namespace it3180::auth
