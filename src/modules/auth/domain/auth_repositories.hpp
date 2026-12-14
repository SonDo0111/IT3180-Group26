#pragma once

#include "core/types.hpp"
#include "modules/auth/domain/auth_models.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>

namespace it3180::auth {

class IAuthWriteTransaction {
public:
    virtual ~IAuthWriteTransaction() = default;

    IAuthWriteTransaction(const IAuthWriteTransaction&) = delete;
    IAuthWriteTransaction& operator=(const IAuthWriteTransaction&) = delete;
    IAuthWriteTransaction(IAuthWriteTransaction&&) = delete;
    IAuthWriteTransaction& operator=(IAuthWriteTransaction&&) = delete;

    // Accounts
    virtual bool updateAccount(const Account& account) = 0;
    // Sessions
    virtual bool updateSession(const Session& session) = 0;
    virtual Session createSession(std::int64_t account_id, TimePoint now) = 0;
    // Login Audit History (append-only)
    virtual void appendLoginHistory(const LoginHistoryEntry& entry) = 0;
    virtual std::int64_t revokeAllActiveSessions(std::int64_t account_id, TimePoint now) = 0;
    virtual void commit() = 0;

protected:
    IAuthWriteTransaction() = default;
};
class IAuthRepository {
public:
    virtual ~IAuthRepository() = default;

    // Accounts
    virtual std::optional<Account> findAccountByUsername(std::string_view username) const = 0;
    virtual std::optional<Account> findAccountById(std::int64_t account_id) const = 0;

    // Sessions
    virtual std::optional<Session> findSessionById(std::string_view session_id) const = 0;

    // Write worker
    virtual std::unique_ptr<IAuthWriteTransaction> beginWrite() = 0;
};

} // namespace it3180::auth
