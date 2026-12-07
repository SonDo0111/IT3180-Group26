#pragma once

#include "modules/auth/domain/auth_models.hpp"

#include <cstdint>
#include <optional>
#include <string_view>

namespace it3180::auth {

class IAuthRepository {
public:
    virtual ~IAuthRepository() = default;

    // Accounts
    virtual std::optional<Account> findAccountByUsername(std::string_view username) const = 0;
    virtual std::optional<Account> findAccountById(std::int64_t account_id) const = 0;
    virtual bool updateAccount(const Account& account) = 0;

    // Sessions
    virtual Session createSession(std::int64_t account_id, TimePoint now) = 0;
    virtual std::optional<Session> findSessionById(std::string_view session_id) const = 0;
    virtual bool updateSession(const Session& session) = 0;

    // Login Audit History (append-only)
    virtual void appendLoginHistory(const LoginHistoryEntry& entry) = 0;
};

} // namespace it3180::auth
