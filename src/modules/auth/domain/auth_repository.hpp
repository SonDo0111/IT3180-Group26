#pragma once

#include "core/auth_interface.hpp"

#include <memory>

namespace it3180 {

enum class AccountStatus { kActive, kLocked, kDisabled };

struct AuthAccount {
    std::int64_t id{0};
    std::string username{};
    std::string password_hash{};
    Role role{Role::ThuQuy};
    AccountStatus status{AccountStatus::kDisabled};
    int failed_attempt_count{0};
    std::optional<TimePoint> locked_until{};
    std::optional<TimePoint> first_failed_attempt_at{};
};

struct AuthSession {
    SessionInfo info{};
    AccountStatus account_status{AccountStatus::kDisabled};
    std::string status{};
    TimePoint last_activity_at{};
    TimePoint started_at{};
};

struct RegistrationRequest {
    std::string full_name;
    std::string username;
    std::string phone;
    std::string password;
    std::string confirmation;
    Role role;
    std::string code;
};

struct AccountContact {
    std::string full_name;
    std::string phone;
    std::string email;
};

struct AccountProfile {
    std::string username;
    Role role;
    AccountContact contact;
};

// A unit of work: all changes commit together, or roll back on destruction.
class IAuthTransaction {
public:
    virtual ~IAuthTransaction() = default;
    virtual std::optional<AuthAccount> findAccount(std::string_view username) = 0;
    virtual void updateAccount(const AuthAccount& account, TimePoint now) = 0;
    virtual void updatePassword(std::int64_t account_id, std::string_view hash, TimePoint now) = 0;
    virtual std::optional<AccountContact> findContact(std::string_view username) = 0;
    virtual void updateContact(std::string_view username, const AccountContact& contact) = 0;
    virtual std::string issueRegistrationCode(std::string_view issuer, Role role,
                                              TimePoint now) = 0;
    virtual bool useRegistrationCode(std::string_view code, Role role, TimePoint now) = 0;
    virtual bool insertAccount(const RegistrationRequest& request, std::string_view hash) = 0;
    virtual void appendLoginHistory(std::optional<std::int64_t> account_id,
                                    std::string_view username, std::string_view result,
                                    TimePoint now) = 0;
    virtual std::string createSession(std::int64_t account_id, TimePoint now) = 0;
    virtual std::optional<AuthSession> findSession(std::string_view token) = 0;
    virtual void touchSession(std::string_view token, TimePoint now) = 0;
    virtual void endSession(std::string_view token, std::string_view status, TimePoint now) = 0;
    virtual void revokeOtherSessions(std::int64_t /*account_id*/, std::string_view /*keep_token*/,
                                     TimePoint /*now*/)
    {
    }
    virtual void commit() = 0;
};

class IAuthRepository {
public:
    virtual ~IAuthRepository() = default;
    virtual std::unique_ptr<IAuthTransaction> begin() const = 0;
};

class IPasswordHasher {
public:
    virtual ~IPasswordHasher() = default;
    virtual bool verify(std::string_view password, std::string_view hash) const = 0;
    virtual std::string hash(std::string_view password) const = 0;
};

} // namespace it3180
