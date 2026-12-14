#include "modules/auth/service/auth_service.hpp"

#include "core/types.hpp"
#include "modules/auth/domain/auth_models.hpp"
#include "modules/auth/domain/auth_repositories.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace it3180::auth {

namespace {

// Precomputed bcrypt (cost 10) dummy hash to equalize timing when username is not found
constexpr std::string_view kDummyBcryptHash =
    "$2b$10$2baUveKB1NMeCiTDbvrByegG2AAayLwQ3XCL84rzjcZwK9iEIujei";

} // namespace

AuthService::AuthService(IAuthRepository& repo, IPasswordHasher& hasher)
    : repo_(repo), hasher_(hasher)
{
}

LoginResult AuthService::login(std::string_view raw_username, std::string_view password,
                               std::optional<std::string> source_info, TimePoint now)
{
    const std::string username = trimCopy(raw_username);
    auto makeHistory = [&](std::optional<std::int64_t> account_id, LoginHistoryResult result) {
        return LoginHistoryEntry{
            .account_id = account_id,
            .attempted_username = username,
            .occurred_at = now,
            .result = result,
            .source_info = source_info,
        };
    };

    // InvalidInput (no LoginHistory written)
    const bool is_valid = !(username.empty() || username.size() > kMaxUsernameLength ||
                            password.empty() || password.size() > kMaxPasswordBytes);
    if (!is_valid) {
        return LoginResult{
            .success = false,
            .error_code = AuthErrorCode::InvalidInput,
            .message = "Username and password are required and must be within length limits.",
        };
    }

    // Account lookup
    auto account_opt = repo_.findAccountByUsername(username);
    if (!account_opt.has_value()) {
        (void)hasher_.verify(password, kDummyBcryptHash);
        std::unique_ptr<IAuthWriteTransaction> tx{repo_.beginWrite()};
        tx->appendLoginHistory(
            makeHistory(std::nullopt, LoginHistoryResult::FailedInvalidCredentials));
        tx->commit();
        return LoginResult{
            .success = false,
            .error_code = AuthErrorCode::InvalidCredentials,
            .message = "Invalid username or password.",
        };
    }

    Account account = *account_opt;

    // AccountDisabled
    if (account.status == AccountStatus::Disabled) {
        std::unique_ptr<IAuthWriteTransaction> tx{repo_.beginWrite()};
        tx->appendLoginHistory(makeHistory(account.id, LoginHistoryResult::FailedAccountDisabled));
        tx->commit();
        return LoginResult{
            .success = false,
            .error_code = AuthErrorCode::AccountDisabled,
            .message = "Account is disabled. Please contact the administration.",
        };
    }

    // AccountLocked
    if (account.status == AccountStatus::Locked) {
        if (account.locked_until.has_value() && now < *account.locked_until) {

            std::unique_ptr<IAuthWriteTransaction> tx{repo_.beginWrite()};
            tx->appendLoginHistory(
                makeHistory(account.id, LoginHistoryResult::FailedAccountLocked));
            tx->commit();
            return LoginResult{
                .success = false,
                .error_code = AuthErrorCode::AccountLocked,
                .message = "Account is locked. Please try again after " +
                           formatTimePoint(*account.locked_until) + ".",
                .locked_until = account.locked_until,
            };
        }

        // Lazy unlock: lock expired
        account.status = AccountStatus::Active;
        account.failed_attempt_count = 0;
        account.first_failed_attempt_at = std::nullopt;
        account.locked_until = std::nullopt;
    }

    // Password check
    if (hasher_.verify(password, account.password_hash)) {
        account.failed_attempt_count = 0;
        account.first_failed_attempt_at = std::nullopt;
        account.locked_until = std::nullopt;
        account.updated_at = now;

        std::unique_ptr<IAuthWriteTransaction> tx{repo_.beginWrite()};
        if (!tx->updateAccount(account)) {
            return LoginResult{
                .success = false,
                .error_code = AuthErrorCode::Conflict,
                .message = "Concurrent login update detected. Please try again.",
            };
        }

        const Session session = tx->createSession(account.id, now);
        tx->appendLoginHistory(makeHistory(account.id, LoginHistoryResult::Success));
        tx->commit();
        return LoginResult{
            .success = true,
            .error_code = AuthErrorCode::None,
            .message = "Login successful.",
            .session_id = session.id,
            .account_id = account.id,
            .username = account.username,
            .role = account.role,
        };
    }

    // Wrong password: 15-minute sliding window lockout
    const bool start_new_window = account.failed_attempt_count == 0 ||
                                  !account.first_failed_attempt_at.has_value() ||
                                  (now - *account.first_failed_attempt_at) > kFailureWindow;
    if (start_new_window) {
        account.failed_attempt_count = 1;
        account.first_failed_attempt_at = now;
    }
    else {
        account.failed_attempt_count = static_cast<std::int16_t>(account.failed_attempt_count + 1);
        if (account.failed_attempt_count >= kMaxFailedAttempts) {
            account.status = AccountStatus::Locked;
            account.locked_until = now + kLockoutDuration;
        }
    }
    account.updated_at = now;
    std::unique_ptr<IAuthWriteTransaction> tx{repo_.beginWrite()};
    if (!tx->updateAccount(account)) {
        return LoginResult{
            .success = false,
            .error_code = AuthErrorCode::Conflict,
            .message = "Concurrent login update detected. Please try again.",
        };
    }

    tx->appendLoginHistory(makeHistory(account.id, LoginHistoryResult::FailedInvalidCredentials));
    tx->commit();

    if (account.status == AccountStatus::Locked) {
        return LoginResult{
            .success = false,
            .error_code = AuthErrorCode::AccountLocked,
            .message = "Account is locked for 15 minutes. Please try again after " +
                       formatTimePoint(*account.locked_until) + ".",
            .locked_until = account.locked_until,
        };
    }

    return LoginResult{
        .success = false,
        .error_code = AuthErrorCode::InvalidCredentials,
        .message = "Invalid username or password.",
    };
}

Result AuthService::logout(std::string_view session_id, TimePoint now)
{
    const std::string token = trimCopy(session_id);
    if (token.empty()) {
        return Result::fail("Invalid session token.", ErrorCode::kUnauthorized);
    }

    auto session_opt = repo_.findSessionById(token);
    if (!session_opt.has_value() || session_opt->status != SessionStatus::Active) {
        return Result::fail("Session is invalid or already ended.", ErrorCode::kUnauthorized);
    }

    Session session = *session_opt;
    session.status = SessionStatus::LoggedOut;
    session.ended_at = now;

    // Instantiate write worker
    std::unique_ptr<IAuthWriteTransaction> tx{repo_.beginWrite()};
    if (!tx->updateSession(session)) {
        return Result::fail("Failed to end session.", ErrorCode::kInternalError);
    }
    tx->commit();
    return Result::ok("Logged out successfully.");
}

namespace {

bool isSessionExpired(const Session& session, TimePoint now)
{
    return (now - session.last_activity_at) > AuthService::kSessionIdleTimeout ||
           (now - session.started_at) > AuthService::kSessionAbsoluteTimeout;
}

} // namespace

Result AuthService::authorizeAction(std::string_view session_token, Permission required_permission,
                                    TimePoint now)
{
    const std::string token = trimCopy(session_token);
    if (token.empty()) {
        return Result::fail("Authentication required.", ErrorCode::kUnauthorized);
    }

    auto session_opt = repo_.findSessionById(token);
    if (!session_opt.has_value() || session_opt->status != SessionStatus::Active) {
        return Result::fail("Session is invalid or inactive.", ErrorCode::kUnauthorized);
    }

    Session session = *session_opt;
    if (isSessionExpired(session, now)) {
        session.status = SessionStatus::Expired;
        session.ended_at = now;

        // Instantiate write worker
        std::unique_ptr<IAuthWriteTransaction> tx{repo_.beginWrite()};
        if (tx->updateSession(session)) {
            tx->commit();
        }
        return Result::fail("Session expired. Please log in again.", ErrorCode::kUnauthorized);
    }

    auto account_opt = repo_.findAccountById(session.account_id);
    if (!account_opt.has_value() || account_opt->status != AccountStatus::Active) {
        return Result::fail("Account is no longer active.", ErrorCode::kUnauthorized);
    }

    session.last_activity_at = now;
    // Instantiate write worker
    std::unique_ptr<IAuthWriteTransaction> tx{repo_.beginWrite()};
    if (!tx->updateSession(session)) {
        return Result::fail("Session is invalid or inactive.", ErrorCode::kUnauthorized);
    }
    tx->commit();

    if (!hasPermission(account_opt->role, required_permission)) {
        return Result::fail("Permission denied.", ErrorCode::kForbidden);
    }

    return Result::ok();
}

std::optional<SessionInfo> AuthService::getSessionInfo(std::string_view session_token,
                                                       TimePoint now) const
{
    const std::string token = trimCopy(session_token);
    if (token.empty()) {
        return std::nullopt;
    }

    auto session_opt = repo_.findSessionById(token);
    if (!session_opt.has_value() || session_opt->status != SessionStatus::Active) {
        return std::nullopt;
    }

    if (isSessionExpired(*session_opt, now)) {
        return std::nullopt;
    }

    auto account_opt = repo_.findAccountById(session_opt->account_id);
    if (!account_opt.has_value() || account_opt->status != AccountStatus::Active) {
        return std::nullopt;
    }

    return SessionInfo{account_opt->username, account_opt->role};
}

namespace {
bool isValidPassword(std::string_view password)
{
    if (password.empty() || password.size() > AuthService::kMaxPasswordBytes) {
        return false;
    }
    bool hasUpper{false};
    bool hasLower{false};
    bool hasDigit{false};
    std::size_t code_points{0};
    for (std::uint8_t c : password) {
        if (c == '\0') {
            return false;
        }
        hasUpper = hasUpper || (c >= 'A' && c <= 'Z');
        hasLower = hasLower || (c >= 'a' && c <= 'z');
        hasDigit = hasDigit || (c >= '0' && c <= '9');
        code_points += ((c & 0xC0U) != 0x80U) ? 1U : 0U;
    }
    return code_points >= AuthService::kMinPasswordLength && hasDigit && hasLower && hasUpper;
}

} // namespace
Result AuthService::changePassword(std::string_view session_token,
                                   std::string_view current_password, std::string_view new_password,
                                   TimePoint now)
{
    const std::string token = trimCopy(session_token);
    if (token.empty()) {
        return Result::fail("Authentication required.", ErrorCode::kUnauthorized);
    }

    std::optional<Session> session_opt{repo_.findSessionById(token)};

    if (!session_opt.has_value() || session_opt->status != SessionStatus::Active) {
        return Result::fail("Session is invalid or inactive.", ErrorCode::kUnauthorized);
    }

    Session session{session_opt.value()};

    if (isSessionExpired(session, now)) {
        session.status = SessionStatus::Expired;
        session.ended_at = now;

        // Instantiate write worker
        std::unique_ptr<IAuthWriteTransaction> tx{repo_.beginWrite()};
        if (tx->updateSession(session)) {
            tx->commit();
        }
        return Result::fail("Session expired. Please log in again.", ErrorCode::kUnauthorized);
    }

    std::optional<Account> account_opt{repo_.findAccountById(session.account_id)};

    if (!account_opt.has_value() || account_opt->status != AccountStatus::Active) {
        return Result::fail("Account is no longer active.", ErrorCode::kUnauthorized);
    }

    Account account{account_opt.value()};

    // Precheck password
    if (current_password.empty() || current_password.size() > kMaxPasswordBytes) {
        return Result::fail("Current password is required and must not exceed 72 bytes.",
                            ErrorCode::kInvalidInput);
    }
    if (!isValidPassword(new_password)) {
        return Result::fail("New password must be at least 8 characters (max 72 bytes) and "
                            "include an uppercase letter, a lowercase letter, and a digit.",
                            ErrorCode::kInvalidInput);
    }
    if (new_password == current_password) {
        return Result::fail("New password must be different from the current password.",
                            ErrorCode::kInvalidInput);
    }

    if (!hasher_.verify(current_password, account.password_hash)) {
        return Result::fail("Current password is incorrect.", ErrorCode::kUnauthorized);
    }

    account.password_hash = hasher_.hash(new_password);
    account.updated_at = now;
    std::unique_ptr<IAuthWriteTransaction> tx{repo_.beginWrite()};
    if (!tx->updateAccount(account)) {
        return Result::fail("Concurrent account update detected. Please try again.",
                            ErrorCode::kConflict);
    }
    if (tx->revokeAllActiveSessions(account.id, now) == 0) {
        return Result::fail("Session is invalid or inactive.", ErrorCode::kUnauthorized);
    }
    tx->commit();
    return Result::ok("Password changed successfully. Please log in again.");
}

} // namespace it3180::auth
