#include "modules/auth/auth.hpp"

#include <regex>

namespace it3180 {
namespace {

constexpr int kMaxFailedAttempts = 5;
constexpr auto kFailureWindow = std::chrono::minutes{15};
constexpr auto kLockDuration = std::chrono::minutes{15};
constexpr auto kIdleTimeout = std::chrono::minutes{30};
constexpr auto kAbsoluteTimeout = std::chrono::hours{8};

bool validToken(std::string_view token)
{
    if (token.size() != 36) {
        return false;
    }
    for (std::size_t i = 0; i < token.size(); ++i) {
        const char ch = token[i];
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (ch != '-') {
                return false;
            }
        }
        else if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') ||
                   (ch >= 'A' && ch <= 'F'))) {
            return false;
        }
    }
    return true;
}

bool isExpired(const AuthSession& session, TimePoint now)
{
    if (now - session.last_activity_at >= kIdleTimeout) {
        return true;
    }
    if (session.started_at != TimePoint{} && now - session.started_at >= kAbsoluteTimeout) {
        return true;
    }
    return false;
}

Result unauthorized()
{
    return Result::fail("Phien dang nhap khong hop le hoac da het han.", ErrorCode::kUnauthorized);
}

bool validBcryptInput(std::string_view password)
{
    return !password.empty() && password.size() <= 72 &&
           password.find('\0') == std::string_view::npos;
}

bool meetsPasswordPolicy(std::string_view password)
{
    bool upper = false;
    bool lower = false;
    bool digit = false;
    std::size_t characters = 0;
    for (const unsigned char c : password) {
        upper = upper || (c >= 'A' && c <= 'Z');
        lower = lower || (c >= 'a' && c <= 'z');
        digit = digit || (c >= '0' && c <= '9');
        characters += (c & 0xc0) != 0x80;
    }
    return characters >= 8 && upper && lower && digit;
}

} // namespace

AuthService::AuthService(IAuthRepository& repository, const IPasswordHasher& hasher)
    : repository_(repository), hasher_(hasher)
{
}

LoginResult AuthService::login(std::string_view username, std::string_view password, TimePoint now)
{
    const std::string name = trimCopy(username);
    auto tx = repository_.begin();
    // Keep invalid inputs out of the SQL parameters and bcrypt's 72-byte truncation boundary.
    const bool valid_name_utf8 =
        name.find('\0') == std::string::npos && utf8CodepointCount(name).has_value();
    if (name.empty() || name.size() > 64 || !valid_name_utf8 || !validBcryptInput(password)) {
        const auto attempted = valid_name_utf8 ? std::string_view{name} : std::string_view{};
        tx->appendLoginHistory(std::nullopt, attempted, "FAILED_INVALID_CREDENTIALS", now);
        tx->commit();
        return {400, "Vui long nhap ten dang nhap va mat khau hop le."};
    }

    auto account = tx->findAccount(name);
    if (!account) {
        // Run bcrypt even for an unknown username to reduce the timing difference.
        static constexpr std::string_view kDummyHash =
            "$2b$10$C0D7gk4H0eaNZXm8vBb35OKx7pNV/9NbtDcBjsus7fEcGyaeIu0Aq";
        hasher_.verify(password, kDummyHash);
        tx->appendLoginHistory(std::nullopt, name, "FAILED_INVALID_CREDENTIALS", now);
        tx->commit();
        return {401, "Ten dang nhap hoac mat khau khong dung."};
    }

    if (account->status == AccountStatus::kDisabled) {
        tx->appendLoginHistory(account->id, name, "FAILED_ACCOUNT_DISABLED", now);
        tx->commit();
        return {401, "Ten dang nhap hoac mat khau khong dung."};
    }

    if (account->status == AccountStatus::kLocked) {
        if (!account->locked_until || now < *account->locked_until) {
            tx->appendLoginHistory(account->id, name, "FAILED_ACCOUNT_LOCKED", now);
            tx->commit();
            return {423, "Tai khoan dang bi khoa.", {}, std::nullopt, account->locked_until};
        }
        account->status = AccountStatus::kActive;
        account->failed_attempt_count = 0;
        account->first_failed_attempt_at.reset();
        account->locked_until.reset();
    }

    // Expire stale failed-attempt counters outside the 15-minute sliding window (from feat/auth).
    if (account->failed_attempt_count > 0 && account->first_failed_attempt_at &&
        (now - *account->first_failed_attempt_at) > kFailureWindow) {
        account->failed_attempt_count = 0;
        account->first_failed_attempt_at.reset();
    }

    // US-01 AC #5: after five consecutive failures, block the sixth attempt for 15 minutes.
    if (account->failed_attempt_count >= kMaxFailedAttempts) {
        account->status = AccountStatus::kLocked;
        account->locked_until = now + kLockDuration;
        tx->updateAccount(*account, now);
        tx->revokeOtherSessions(account->id, "", now);
        tx->appendLoginHistory(account->id, name, "FAILED_ACCOUNT_LOCKED", now);
        tx->commit();
        return {423, "Tai khoan bi khoa 15 phut.", {}, std::nullopt, account->locked_until};
    }

    if (!hasher_.verify(password, account->password_hash)) {
        if (account->failed_attempt_count == 0 || !account->first_failed_attempt_at) {
            account->first_failed_attempt_at = now;
        }
        ++account->failed_attempt_count;
        tx->updateAccount(*account, now);
        tx->appendLoginHistory(account->id, name, "FAILED_INVALID_CREDENTIALS", now);
        tx->commit();
        return {401, "Ten dang nhap hoac mat khau khong dung."};
    }

    account->failed_attempt_count = 0;
    account->first_failed_attempt_at.reset();
    account->locked_until.reset();
    tx->updateAccount(*account, now);
    const auto token = tx->createSession(account->id, now);
    tx->appendLoginHistory(account->id, name, "SUCCESS", now);
    tx->commit();
    return {200, "Dang nhap thanh cong.", token, SessionInfo{account->username, account->role}};
}

Result AuthService::authorizeAction(std::string_view token, Permission permission, TimePoint now)
{
    if (!validToken(token)) {
        return unauthorized();
    }
    auto tx = repository_.begin();
    auto session = tx->findSession(token);
    if (!session || session->status != "ACTIVE") {
        return unauthorized();
    }
    if (isExpired(*session, now)) {
        tx->endSession(token, "EXPIRED", now);
        tx->commit();
        return unauthorized();
    }
    if (session->account_status != AccountStatus::kActive) {
        tx->endSession(token, "REVOKED", now);
        tx->commit();
        return unauthorized();
    }
    if (!hasPermission(session->info.role, permission)) {
        return Result::fail("Khong co quyen thuc hien chuc nang nay.", ErrorCode::kForbidden);
    }
    tx->touchSession(token, now);
    tx->commit();
    return Result::ok();
}

Result AuthService::logout(std::string_view token, TimePoint now)
{
    if (!validToken(token)) {
        return unauthorized();
    }
    auto tx = repository_.begin();
    const auto session = tx->findSession(token);
    if (!session || session->status != "ACTIVE") {
        return unauthorized();
    }
    if (isExpired(*session, now)) {
        tx->endSession(token, "EXPIRED", now);
        tx->commit();
        return unauthorized();
    }
    tx->endSession(token, "LOGGED_OUT", now);
    tx->commit();
    return Result::ok("Dang xuat thanh cong.");
}

Result AuthService::changePassword(std::string_view token, std::string_view old_password,
                                   std::string_view new_password, std::string_view confirmation,
                                   TimePoint now)
{
    if (!validToken(token)) {
        return unauthorized();
    }
    // Khóa bản ghi tài khoản cho tới khi đổi mật khẩu xong để hai yêu cầu không ghi đè nhau.
    auto tx = repository_.begin();
    const auto session = tx->findSession(token);
    if (!session || session->status != "ACTIVE") {
        return unauthorized();
    }
    if (isExpired(*session, now)) {
        tx->endSession(token, "EXPIRED", now);
        tx->commit();
        return unauthorized();
    }
    if (session->account_status != AccountStatus::kActive) {
        tx->endSession(token, "REVOKED", now);
        tx->commit();
        return unauthorized();
    }
    if (new_password != confirmation) {
        return Result::fail("Mật khẩu xác nhận không khớp.");
    }
    if (!validBcryptInput(new_password) || !meetsPasswordPolicy(new_password)) {
        return Result::fail("Mật khẩu phải có ít nhất 8 ký tự, gồm chữ hoa A-Z, chữ thường a-z "
                            "và chữ số, tối đa 72 byte.");
    }
    const auto account = tx->findAccount(session->info.username);
    if (!account) {
        return unauthorized();
    }
    if (!validBcryptInput(old_password) || !hasher_.verify(old_password, account->password_hash)) {
        return Result::fail("Mật khẩu hiện tại không đúng.");
    }
    if (new_password == old_password) {
        return Result::fail("Mật khẩu mới phải khác mật khẩu hiện tại.");
    }
    tx->updatePassword(account->id, hasher_.hash(new_password), now);
    tx->revokeOtherSessions(account->id, token, now);
    tx->touchSession(token, now);
    tx->commit();
    return Result::ok("Đổi mật khẩu thành công.");
}

Result AuthService::registerAccount(RegistrationRequest request, TimePoint now)
{
    request.username = trimCopy(request.username);
    request.full_name = trimCopy(request.full_name);
    const auto username_chars = utf8CodepointCount(request.username);
    const auto full_name_chars = utf8CodepointCount(request.full_name);
    bool has_space_in_username = false;
    for (const unsigned char ch : request.username) {
        if (std::isspace(ch) || ch < 0x21) {
            has_space_in_username = true;
            break;
        }
    }
    if (!username_chars || *username_chars == 0 || *username_chars > 64 ||
        request.username.size() > 64 || has_space_in_username || !full_name_chars ||
        *full_name_chars == 0 || *full_name_chars > 120) {
        return Result::fail("Vui lòng nhập họ tên và tên đăng nhập hợp lệ.");
    }
    if (request.phone.size() != 10 || request.phone.front() != '0' || !isAllDigits(request.phone)) {
        return Result::fail("Số điện thoại phải có 10 chữ số và bắt đầu bằng 0.");
    }
    if (request.password != request.confirmation) {
        return Result::fail("Mật khẩu xác nhận không khớp.");
    }
    if (!validBcryptInput(request.password) || !meetsPasswordPolicy(request.password)) {
        return Result::fail("Mật khẩu phải có ít nhất 8 ký tự, gồm chữ hoa A-Z, chữ thường a-z "
                            "và chữ số, tối đa 72 byte.");
    }
    if (request.code.size() != 8 || request.code.find('\0') != std::string::npos ||
        !utf8CodepointCount(request.code)) {
        return Result::fail("Mã đăng ký phải có đúng 8 ký tự.");
    }
    auto tx = repository_.begin();
    // Chỉ đánh dấu mã đã dùng khi giao dịch tạo tài khoản thành công.
    if (!tx->useRegistrationCode(request.code, request.role, now)) {
        return Result::fail("Mã đăng ký không hợp lệ, sai vai trò hoặc đã được sử dụng.");
    }
    if (!tx->insertAccount(request, hasher_.hash(request.password))) {
        return Result::fail("Tên đăng nhập đã tồn tại.", ErrorCode::kConflict);
    }
    tx->commit();
    return Result::ok("Đăng ký thành công. Bạn có thể đăng nhập.");
}

Result AuthService::issueRegistrationCode(std::string_view token, Role role, std::string& code,
                                          TimePoint now)
{
    if (!validToken(token)) {
        return unauthorized();
    }
    auto tx = repository_.begin();
    const auto session = tx->findSession(token);
    if (!session || session->status != "ACTIVE") {
        return unauthorized();
    }
    if (isExpired(*session, now)) {
        tx->endSession(token, "EXPIRED", now);
        tx->commit();
        return unauthorized();
    }
    if (session->account_status != AccountStatus::kActive) {
        tx->endSession(token, "REVOKED", now);
        tx->commit();
        return unauthorized();
    }
    if (session->info.role != Role::BQT) {
        return Result::fail("Chỉ Ban quản trị được cấp mã đăng ký.", ErrorCode::kForbidden);
    }
    code = tx->issueRegistrationCode(session->info.username, role, now);
    tx->touchSession(token, now);
    tx->commit();
    return Result::ok("Đã cấp mã đăng ký.");
}

Result AuthService::profile(std::string_view token, std::optional<AccountContact> update,
                            std::optional<AccountProfile>& output, TimePoint now)
{
    output.reset();
    if (!validToken(token)) {
        return unauthorized();
    }
    auto tx = repository_.begin();
    const auto session = tx->findSession(token);
    if (!session || session->status != "ACTIVE") {
        return unauthorized();
    }
    if (isExpired(*session, now)) {
        tx->endSession(token, "EXPIRED", now);
        tx->commit();
        return unauthorized();
    }
    if (session->account_status != AccountStatus::kActive) {
        tx->endSession(token, "REVOKED", now);
        tx->commit();
        return unauthorized();
    }
    const auto& username = session->info.username;
    auto contact = tx->findContact(username);
    if (!contact) {
        return unauthorized();
    }
    if (update) {
        update->full_name = trimCopy(update->full_name);
        update->phone = trimCopy(update->phone);
        update->email = trimCopy(update->email);
        const auto full_name_chars = utf8CodepointCount(update->full_name);
        if (!full_name_chars || *full_name_chars == 0 || *full_name_chars > 120) {
            return Result::fail("Họ tên là bắt buộc và tối đa 120 ký tự.");
        }
        if (!update->phone.empty() && (update->phone.size() != 10 || update->phone.front() != '0' ||
                                       !isAllDigits(update->phone))) {
            return Result::fail("Số điện thoại phải có 10 chữ số và bắt đầu bằng 0.");
        }
        static const std::regex email_format(
            R"([A-Za-z0-9_+%'-]+(?:\.[A-Za-z0-9_+%'-]+)*@[A-Za-z0-9](?:[A-Za-z0-9-]*[A-Za-z0-9])?(?:\.[A-Za-z0-9](?:[A-Za-z0-9-]*[A-Za-z0-9])?)*\.[A-Za-z]{2,})");
        if (!update->email.empty() && (update->email.size() > 254 || update->email.find('@') > 64 ||
                                       !std::regex_match(update->email, email_format))) {
            return Result::fail("Email không đúng định dạng.");
        }
        // Lấy danh tính từ phiên làm việc, chỉ lưu các trường liên hệ được phép sửa.
        tx->updateContact(username, *update);
        contact = std::move(update);
    }
    tx->touchSession(token, now);
    tx->commit();
    output = AccountProfile{username, session->info.role, std::move(*contact)};
    return Result::ok(update ? "Đã lưu thông tin cá nhân." : "Đã tải thông tin cá nhân.");
}

std::optional<SessionInfo> AuthService::getSessionInfo(std::string_view token) const
{
    if (!validToken(token)) {
        return std::nullopt;
    }
    auto tx = repository_.begin();
    const auto session = tx->findSession(token);
    if (!session || session->status != "ACTIVE" ||
        session->account_status != AccountStatus::kActive ||
        isExpired(*session, std::chrono::system_clock::now())) {
        return std::nullopt;
    }
    tx->commit();
    return session->info;
}

} // namespace it3180
