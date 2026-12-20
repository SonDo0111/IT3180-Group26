#include "modules/auth/service/auth_service.hpp"

#include "core/types.hpp"
#include "modules/auth/domain/auth_models.hpp"
#include "modules/auth/domain/auth_ports.hpp"
#include "modules/auth/domain/auth_repositories.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace it3180::auth {

namespace {

// Precomputed bcrypt (cost 10) dummy hash to equalize timing when username is not found
constexpr std::string_view kDummyBcryptHash =
    "$2b$10$2baUveKB1NMeCiTDbvrByegG2AAayLwQ3XCL84rzjcZwK9iEIujei";

// 32-character Crockford Base32 alphabet (excludes I, L, O, U; exact 5 bits/char -> zero bias)
constexpr std::string_view kCrockfordAlphabet{"0123456789ABCDEFGHJKMNPQRSTVWXYZ"};
static_assert(kCrockfordAlphabet.size() == 32);

} // namespace

AuthService::AuthService(IAuthRepository& repo, IPasswordHasher& hasher,
                         ITokenCryptoProvider& crypto_provider)
    : repo_{repo}, hasher_{hasher}, crypto_provider_{crypto_provider}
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
    const bool is_valid = !(username.empty() || username.size() > kMaxUsernameBytes ||
                            username.find('\0') != std::string::npos || password.empty() ||
                            password.size() > kMaxPasswordBytes);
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
        std::unique_ptr<IAuthTransactionWriter> tx{repo_.beginWrite()};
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
        std::unique_ptr<IAuthTransactionWriter> tx{repo_.beginWrite()};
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

            std::unique_ptr<IAuthTransactionWriter> tx{repo_.beginWrite()};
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

        std::unique_ptr<IAuthTransactionWriter> tx{repo_.beginWrite()};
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
            .session_token = session.id,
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
    std::unique_ptr<IAuthTransactionWriter> tx{repo_.beginWrite()};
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

Result AuthService::logout(std::string_view session_token, TimePoint now)
{
    const std::string token = trimCopy(session_token);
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
    std::unique_ptr<IAuthTransactionWriter> tx{repo_.beginWrite()};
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

struct AuthenticatedSession {
    Session session;
    Account account;
};

std::variant<AuthenticatedSession, Result>
authenticateSession(IAuthRepository& repo, std::string_view session_token, TimePoint now)
{
    const std::string token = trimCopy(session_token);
    if (token.empty()) {
        return Result::fail("Authentication required.", ErrorCode::kUnauthorized);
    }

    std::optional<Session> session_opt{repo.findSessionById(token)};

    if (!session_opt.has_value() || session_opt->status != SessionStatus::Active) {
        return Result::fail("Session is invalid or inactive.", ErrorCode::kUnauthorized);
    }

    Session session{session_opt.value()};

    if (isSessionExpired(session, now)) {
        session.status = SessionStatus::Expired;
        session.ended_at = now;

        // Instantiate write worker
        std::unique_ptr<IAuthTransactionWriter> tx{repo.beginWrite()};
        if (tx->updateSession(session)) {
            tx->commit();
        }
        return Result::fail("Session expired. Please log in again.", ErrorCode::kUnauthorized);
    }

    std::optional<Account> account_opt{repo.findAccountById(session.account_id)};

    if (!account_opt.has_value() || account_opt->status != AccountStatus::Active) {
        return Result::fail("Account is no longer active.", ErrorCode::kUnauthorized);
    }

    Account account{account_opt.value()};
    return AuthenticatedSession{std::move(session), std::move(account)};
}
} // namespace

Result AuthService::authorizeAction(std::string_view session_token, Permission required_permission,
                                    TimePoint now)
{
    auto session_var{authenticateSession(repo_, session_token, now)};
    if (std::holds_alternative<Result>(session_var)) {
        return std::get<Result>(session_var);
    }

    Session& session{std::get<AuthenticatedSession>(session_var).session};
    Account& account{std::get<AuthenticatedSession>(session_var).account};

    session.last_activity_at = now;
    // Instantiate write worker
    std::unique_ptr<IAuthTransactionWriter> tx{repo_.beginWrite()};
    if (!tx->updateSession(session)) {
        return Result::fail("Session is invalid or inactive.", ErrorCode::kUnauthorized);
    }
    tx->commit();

    if (!hasPermission(account.role, required_permission)) {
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
std::size_t countUtf8CodePoints(std::string_view input)
{
    std::size_t code_points{0};
    for (const std::uint8_t c : input) {
        code_points += ((c & 0xC0U) != 0x80U) ? 1U : 0U;
    }
    return code_points;
}

bool isValidPassword(std::string_view password)
{
    if (password.empty() || password.size() > AuthService::kMaxPasswordBytes) {
        return false;
    }
    bool hasUpper{false};
    bool hasLower{false};
    bool hasDigit{false};
    for (const std::uint8_t c : password) {
        if (c == '\0') {
            return false;
        }
        hasUpper = hasUpper || (c >= 'A' && c <= 'Z');
        hasLower = hasLower || (c >= 'a' && c <= 'z');
        hasDigit = hasDigit || (c >= '0' && c <= '9');
    }
    return countUtf8CodePoints(password) >= AuthService::kMinPasswordCodePoints && hasDigit &&
           hasLower && hasUpper;
}

} // namespace
Result AuthService::changePassword(std::string_view session_token,
                                   std::string_view current_password, std::string_view new_password,
                                   TimePoint now)
{
    auto session_var{authenticateSession(repo_, session_token, now)};
    if (std::holds_alternative<Result>(session_var)) {
        return std::get<Result>(session_var);
    }

    Account& account{std::get<AuthenticatedSession>(session_var).account};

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
        return Result::fail("Current password is incorrect.", ErrorCode::kInvalidInput);
    }

    account.password_hash = hasher_.hash(new_password);
    account.updated_at = now;
    std::unique_ptr<IAuthTransactionWriter> tx{repo_.beginWrite()};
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

std::variant<IssuedRegistrationCode, Result>
AuthService::issueRegistrationCode(std::string_view session_token, Role target_role, TimePoint now)
{
    auto session_var{authenticateSession(repo_, session_token, now)};
    if (std::holds_alternative<Result>(session_var)) {
        return std::get<Result>(session_var);
    }
    Session& session{std::get<AuthenticatedSession>(session_var).session};
    Account& account{std::get<AuthenticatedSession>(session_var).account};

    if (account.role != Role::BQT) {
        return Result::fail("You do not have permission to issue registration codes.",
                            ErrorCode::kForbidden);
    }

    session.last_activity_at = now;

    std::unique_ptr<IAuthTransactionWriter> tx{repo_.beginWrite()};

    if (!tx->updateSession(session)) {
        return Result::fail("Session is invalid or inactive.", ErrorCode::kUnauthorized);
    }

    const TimePoint expires_at{now + kRegistrationCodeTTL};
    std::array<std::uint8_t, kRegistrationCodeChars> raw_bytes{};
    for (std::size_t i{0}; i < kMaxCodeGenerationAttempts; ++i) {
        crypto_provider_.fillRandomBytes(raw_bytes);

        std::string code{};
        code.reserve(kRegistrationCodeChars);
        for (const std::uint8_t b : raw_bytes) {
            code.push_back(kCrockfordAlphabet[b & 0x1FU]);
        }

        const Sha256Digest code_hash{crypto_provider_.sha256(code)};
        if (tx->createRegistrationCode(code_hash, target_role, account.id, now, expires_at)) {
            tx->commit();
            return IssuedRegistrationCode{
                .code = std::move(code),
                .role = target_role,
                .expires_at = expires_at,
            };
        }
    }
    return Result::fail("Failed to generate a unique registration code. Please try again.",
                        ErrorCode::kInternalError);
}

namespace {

constexpr std::string_view kInvalidRegistrationCodeMessage{
    "Registration code is invalid, expired, or has already been used."};

std::optional<std::string> normalizeRegistrationCode(std::string_view input)
{
    if (input.empty()) {
        return std::nullopt;
    }

    std::string normalized{};
    normalized.reserve(AuthService::kRegistrationCodeChars);

    for (const std::uint8_t raw : input) {
        if (raw == ' ' || raw == '\t' || raw == '\r' || raw == '\n' || raw == '-') {
            continue;
        }

        char ch = static_cast<char>(raw);
        if (raw >= 'a' && raw <= 'z') {
            ch = static_cast<char>(raw - 'a' + 'A');
        }

        if (ch == 'I' || ch == 'L') {
            ch = '1';
        }
        else if (ch == 'O') {
            ch = '0';
        }

        if (kCrockfordAlphabet.find(ch) == std::string_view::npos) {
            return std::nullopt;
        }

        if (normalized.size() >= AuthService::kRegistrationCodeChars) {
            return std::nullopt;
        }
        normalized.push_back(ch);
    }

    if (normalized.size() != AuthService::kRegistrationCodeChars) {
        return std::nullopt;
    }
    return normalized;
}

bool isValidUsername(std::string_view username)
{
    if (username.empty() || username.size() > AuthService::kMaxUsernameBytes) {
        return false;
    }
    for (const std::uint8_t c : username) {
        const bool is_allowed = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                                (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        if (!is_allowed) {
            return false;
        }
    }
    return true;
}

bool isValidFullName(std::string_view full_name)
{
    return !full_name.empty() && full_name.find('\0') == std::string_view::npos &&
           countUtf8CodePoints(full_name) <= AuthService::kMaxFullNameCodePoints;
}

bool isValidPhone(std::string_view phone)
{
    return phone.size() == AuthService::kPhoneDigits && phone[0] == '0' && isAllDigits(phone);
}

} // namespace

Result AuthService::registerAccount(const RegisterAccountRequest& request, TimePoint now)
{
    // Phase 1: Validate inputs and pre-check registration code & username before slow bcrypt
    const std::string username{trimCopy(request.username)};
    const std::string full_name{trimCopy(request.full_name)};
    const std::string phone{trimCopy(request.phone)};

    if (!isValidFullName(full_name)) {
        return Result::fail("Full name is required and must not exceed 120 characters.",
                            ErrorCode::kInvalidInput);
    }
    if (!isValidUsername(username)) {
        return Result::fail("Username is required (max 64 characters) and may only contain "
                            "letters, digits, '.', '_', or '-'.",
                            ErrorCode::kInvalidInput);
    }
    if (!isValidPhone(phone)) {
        return Result::fail("Phone number must be 10 digits starting with 0.",
                            ErrorCode::kInvalidInput);
    }
    if (!isValidPassword(request.password)) {
        return Result::fail("Password must be at least 8 characters (max 72 bytes) and include an "
                            "uppercase letter, a lowercase letter, and a digit.",
                            ErrorCode::kInvalidInput);
    }

    const auto canonical_code_opt{normalizeRegistrationCode(request.registration_code)};
    if (!canonical_code_opt.has_value()) {
        return Result::fail(std::string{kInvalidRegistrationCodeMessage}, ErrorCode::kInvalidInput);
    }

    const Sha256Digest code_hash{crypto_provider_.sha256(*canonical_code_opt)};
    const auto registration_opt{repo_.findRegistrationCodeByHash(code_hash)};
    if (!registration_opt.has_value() || registration_opt->role != request.role ||
        registration_opt->used_at.has_value() || now < registration_opt->issued_at ||
        now >= registration_opt->expires_at) {
        return Result::fail(std::string{kInvalidRegistrationCodeMessage}, ErrorCode::kInvalidInput);
    }

    if (repo_.findAccountByUsername(username).has_value()) {
        return Result::fail("Username already exists.", ErrorCode::kConflict);
    }

    // Phase 2: Slow password hashing outside any DB connection/transaction
    const std::string password_hash{hasher_.hash(request.password)};

    // Phase 3: Atomic account creation + conditional registration code consumption
    std::unique_ptr<IAuthTransactionWriter> tx{repo_.beginWrite()};
    const auto created_account_opt{tx->createAccount(NewAccount{
        .username = username,
        .password_hash = password_hash,
        .role = request.role,
        .full_name = full_name,
        .phone = phone,
        .created_at = now,
    })};
    if (!created_account_opt.has_value()) {
        return Result::fail("Username already exists.", ErrorCode::kConflict);
    }

    if (!tx->consumeRegistrationCode(code_hash, request.role, created_account_opt->id, now)) {
        return Result::fail(std::string{kInvalidRegistrationCodeMessage}, ErrorCode::kInvalidInput);
    }

    tx->commit();
    return Result::ok("Account registered successfully.");
}
} // namespace it3180::auth
