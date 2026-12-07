#pragma once

#include "core/types.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace it3180::auth {

enum class AccountStatus { Active, Locked, Disabled };

enum class SessionStatus { Active, Expired, LoggedOut, Revoked };

enum class LoginHistoryResult {
    Success,
    FailedInvalidCredentials,
    FailedAccountLocked,
    FailedAccountDisabled
};

// Maps directly to HTTP status codes in docs/api-contract.md (400/401/403/409/423)
enum class AuthErrorCode {
    None,
    InvalidInput,
    InvalidCredentials,
    AccountDisabled,
    AccountLocked,
    SessionExpired,
    Forbidden,
    Conflict
};

struct Account {
    std::int64_t id{0};
    std::string username{};
    std::string password_hash{};
    Role role{Role::ThuQuy};
    AccountStatus status{AccountStatus::Active};
    std::int16_t failed_attempt_count{0};
    std::optional<TimePoint> first_failed_attempt_at{std::nullopt};
    std::optional<TimePoint> locked_until{std::nullopt};
    std::int32_t version{1};
    TimePoint created_at{};
    TimePoint updated_at{};
};

struct Session {
    std::string id{};
    std::int64_t account_id{0};
    SessionStatus status{SessionStatus::Active};
    TimePoint started_at{};
    TimePoint last_activity_at{};
    std::optional<TimePoint> ended_at{std::nullopt};
};

struct LoginHistoryEntry {
    std::int64_t id{0};
    std::optional<std::int64_t> account_id{std::nullopt};
    std::string attempted_username{};
    TimePoint occurred_at{};
    LoginHistoryResult result{LoginHistoryResult::FailedInvalidCredentials};
    std::optional<std::string> source_info{std::nullopt};
};

struct LoginResult {
    bool success{false};
    AuthErrorCode error_code{AuthErrorCode::None};
    std::string message{};
    std::optional<std::string> session_id{std::nullopt};
    std::optional<std::int64_t> account_id{std::nullopt};
    std::optional<std::string> username{std::nullopt};
    std::optional<Role> role{std::nullopt};
    std::optional<TimePoint> locked_until{std::nullopt};
};

} // namespace it3180::auth
