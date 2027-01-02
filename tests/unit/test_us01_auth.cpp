#include "modules/auth/auth.hpp"

#include <cassert>
#include <iostream>
#include <unordered_map>
#include <vector>

namespace {
using namespace it3180;
using namespace std::chrono;

constexpr std::string_view kToken = "12345678-1234-4321-abcd-123456789abc";

struct State {
    AuthAccount account{1, "admin",     "test-hash", Role::BQT, AccountStatus::kActive,
                        0, std::nullopt};
    std::unordered_map<std::string, AuthSession> sessions{};
    int session_seq{0};
    std::vector<std::string> history{};
    std::optional<Role> registration_role{};
    bool registration_used{false};
    AccountContact contact{};
};

class FakeTransaction final : public IAuthTransaction {
public:
    explicit FakeTransaction(State& state) : state_(state), working_(state) {}

    std::optional<AuthAccount> findAccount(std::string_view username) override
    {
        return username == working_.account.username ? std::optional{working_.account}
                                                     : std::nullopt;
    }
    void updateAccount(const AuthAccount& account, TimePoint) override
    {
        working_.account = account;
    }
    void updatePassword(std::int64_t account_id, std::string_view hash, TimePoint) override
    {
        assert(working_.account.id == account_id);
        working_.account.password_hash = hash;
    }
    std::optional<AccountContact> findContact(std::string_view username) override
    {
        return username == working_.account.username ? std::optional{working_.contact}
                                                     : std::nullopt;
    }
    void updateContact(std::string_view username, const AccountContact& contact) override
    {
        assert(username == working_.account.username);
        working_.contact = contact;
    }
    std::string issueRegistrationCode(std::string_view, Role role, TimePoint) override
    {
        working_.registration_role = role;
        working_.registration_used = false;
        return "ABCDE123";
    }
    bool useRegistrationCode(std::string_view code, Role role, TimePoint) override
    {
        if (code != "ABCDE123" || working_.registration_role != role ||
            working_.registration_used) {
            return false;
        }
        working_.registration_used = true;
        return true;
    }
    bool insertAccount(const RegistrationRequest& request, std::string_view hash) override
    {
        if (request.username == working_.account.username) {
            return false;
        }
        working_.account = {2, request.username, std::string{hash}, request.role,
                            AccountStatus::kActive};
        return true;
    }
    void appendLoginHistory(std::optional<std::int64_t>, std::string_view, std::string_view result,
                            TimePoint) override
    {
        working_.history.emplace_back(result);
    }
    std::string createSession(std::int64_t, TimePoint now) override
    {
        std::string token{kToken};
        if (working_.session_seq > 0) {
            const char hex[] = "0123456789abcdef";
            token.back() = hex[working_.session_seq & 0xf];
        }
        ++working_.session_seq;
        working_.sessions[token] =
            AuthSession{SessionInfo{working_.account.username, working_.account.role},
                        working_.account.status, "ACTIVE", now, now};
        return token;
    }
    std::optional<AuthSession> findSession(std::string_view token) override
    {
        const auto it = working_.sessions.find(std::string{token});
        if (it == working_.sessions.end()) {
            return std::nullopt;
        }
        auto session = it->second;
        session.account_status = working_.account.status;
        session.info.role = working_.account.role;
        return session;
    }
    void touchSession(std::string_view token, TimePoint now) override
    {
        working_.sessions.at(std::string{token}).last_activity_at = now;
    }
    void endSession(std::string_view token, std::string_view status, TimePoint) override
    {
        working_.sessions.at(std::string{token}).status = std::string{status};
    }
    void revokeOtherSessions(std::int64_t, std::string_view keep_token, TimePoint) override
    {
        for (auto& [tok, sess] : working_.sessions) {
            if (sess.status == "ACTIVE" && (keep_token.empty() || tok != keep_token)) {
                sess.status = "REVOKED";
            }
        }
    }
    void commit() override { state_ = working_; }

private:
    State& state_;
    State working_;
};

class FakeRepository final : public IAuthRepository {
public:
    mutable State state{};
    std::unique_ptr<IAuthTransaction> begin() const override
    {
        return std::make_unique<FakeTransaction>(state);
    }
};

class FakeHasher final : public IPasswordHasher {
public:
    std::string hash(std::string_view password) const override
    {
        return "fake:" + std::string{password};
    }
    bool verify(std::string_view password, std::string_view hash) const override
    {
        return hash == this->hash(password) || (password == "test-password" && hash == "test-hash");
    }
};

void testLoginAndLockout()
{
    FakeRepository repo;
    FakeHasher hasher;
    AuthService auth(repo, hasher);
    const auto now = system_clock::now();
    assert(auth.login("", "test-password", now).status_code == 400);
    assert(auth.login("unknown", "test-password", now).status_code == 401);
    for (int i = 0; i < 5; ++i) {
        assert(auth.login("admin", "wrong", now).status_code == 401);
    }
    assert(repo.state.account.failed_attempt_count == 5);
    const auto locked = auth.login("admin", "test-password", now);
    assert(locked.status_code == 423);
    assert(locked.locked_until == now + minutes{15});
    assert(auth.login("admin", "test-password", now + minutes{14}).status_code == 423);
    const auto success = auth.login("admin", "test-password", now + minutes{15});
    assert(success.status_code == 200 && success.session.has_value());
    assert(success.session->role == Role::BQT);
    assert(repo.state.account.failed_attempt_count == 0);
    assert(repo.state.account.status == AccountStatus::kActive);
    assert(repo.state.history.size() == 10);
    assert(repo.state.history.back() == "SUCCESS");
    repo.state.account.status = AccountStatus::kDisabled;
    assert(auth.login("admin", "test-password", now).status_code == 401);
    assert(repo.state.history.back() == "FAILED_ACCOUNT_DISABLED");
}

void testAuthorizationAndSession()
{
    FakeRepository repo;
    FakeHasher hasher;
    AuthService auth(repo, hasher);
    const auto now = system_clock::now();
    repo.state.account.role = Role::ThuQuy;
    const auto login = auth.login("admin", "test-password", now);
    assert(login.status_code == 200);
    const auto token = login.session_token;
    assert(auth.getSessionInfo(token).has_value());
    assert(auth.authorizeAction("invalid", Permission::ViewHousehold, now).code ==
           ErrorCode::kUnauthorized);
    assert(auth.authorizeAction(token, Permission::ManageResident, now).code ==
           ErrorCode::kForbidden);
    assert(auth.authorizeAction(token, Permission::ViewHousehold, now + minutes{29}).success);
    assert(auth.authorizeAction(token, Permission::ViewReport, now + minutes{58}).success);
    assert(auth.authorizeAction(token, Permission::ViewHousehold, now + minutes{88}).code ==
           ErrorCode::kUnauthorized);
    assert(repo.state.sessions.at(token).status == "EXPIRED");
    const auto relogin = auth.login("admin", "test-password", now);
    assert(relogin.status_code == 200);
    assert(auth.logout(relogin.session_token, now).success);
    assert(repo.state.sessions.at(relogin.session_token).status == "LOGGED_OUT");
    assert(!auth.getSessionInfo(relogin.session_token).has_value());
    assert(auth.authorizeAction(relogin.session_token, Permission::ViewHousehold, now).code ==
           ErrorCode::kUnauthorized);
}

void testChangePassword()
{
    FakeRepository repo;
    FakeHasher hasher;
    AuthService auth(repo, hasher);
    const auto now = system_clock::now();
    constexpr std::string_view old_password = "OldPassword1";
    constexpr std::string_view new_password = "NewPassword2";
    repo.state.account.password_hash = hasher.hash(old_password);

    assert(auth.changePassword("", old_password, new_password, new_password, now).code ==
           ErrorCode::kUnauthorized);
    const auto login = auth.login("admin", old_password, now);
    assert(login.status_code == 200);
    const auto& token = login.session_token;
    assert(!auth.changePassword(token, "wrong", new_password, new_password, now).success);
    assert(!auth.changePassword(token, old_password, new_password, "Mismatch3", now).success);
    assert(!auth.changePassword(token, old_password, "weak", "weak", now).success);
    assert(!auth.changePassword(token, old_password, old_password, old_password, now).success);
    assert(repo.state.account.password_hash == hasher.hash(old_password));
    assert(auth.changePassword(token, old_password, new_password, new_password, now).success);
    assert(auth.login("admin", old_password, now).status_code == 401);
    assert(auth.login("admin", new_password, now).status_code == 200);
}

void testRegistration()
{
    FakeRepository repo;
    FakeHasher hasher;
    AuthService auth(repo, hasher);
    const auto now = system_clock::now();
    const auto login = auth.login("admin", "test-password", now);
    std::string code;
    assert(auth.issueRegistrationCode(login.session_token, Role::ThuQuy, code, now).success);
    RegistrationRequest request{"Lê Minh",      "admin",      "0912345678", "NewPassword2",
                                "NewPassword2", Role::ThuQuy, code};
    assert(auth.registerAccount(request, now).code == ErrorCode::kConflict);
    assert(!repo.state.registration_used);
    request.username = "user with space";
    request.role = Role::ThuQuy;
    assert(!auth.registerAccount(request, now).success);
    // Multi-byte Vietnamese name > 120 bytes UTF-8 but <= 120 Unicode codepoints succeeds
    std::string long_vn_name;
    for (int i = 0; i < 60; ++i) {
        long_vn_name += "ễ ";
    }
    request.full_name = long_vn_name;
    request.username = "new-user";
    request.role = Role::BQT;
    assert(!auth.registerAccount(request, now).success);
    request.role = Role::ThuQuy;
    assert(auth.registerAccount(request, now).success);
    assert(repo.state.account.password_hash == hasher.hash(request.password));
    const auto user_login = auth.login("new-user", "NewPassword2", now);
    assert(user_login.status_code == 200);
    std::optional<AccountProfile> prof;
    assert(auth.profile(user_login.session_token,
                        AccountContact{long_vn_name, "0987654321", "user@example.vn"}, prof, now)
               .success);
    assert(prof.has_value());
    request.username = "another-user";
    assert(!auth.registerAccount(request, now).success);
}

void testAuthSecurityRegressions()
{
    FakeRepository repo;
    FakeHasher hasher;
    AuthService auth(repo, hasher);
    const auto now = system_clock::now();

    // Invalid UTF-8 in username or registration code returns 400 (never crashes DB).
    assert(auth.login("\xff\xfe", "test-password", now).status_code == 400);
    RegistrationRequest bad_code{"Lê Minh",
                                 "utf8user",
                                 "0912345678",
                                 "NewPassword2",
                                 "NewPassword2",
                                 Role::ThuQuy,
                                 "ABCD\xff\xfe"
                                 "12"};
    assert(auth.registerAccount(bad_code, now).code == ErrorCode::kInvalidInput);

    // 15-minute sliding window resets stale failed attempts instead of locking later.
    for (int i = 0; i < 5; ++i) {
        assert(auth.login("admin", "wrong", now).status_code == 401);
    }
    assert(repo.state.account.failed_attempt_count == 5);
    const auto after_window = auth.login("admin", "test-password", now + minutes{16});
    assert(after_window.status_code == 200);
    assert(repo.state.account.failed_attempt_count == 0);

    // 8-hour absolute session timeout expires an actively-refreshed session.
    auto t = now + minutes{16};
    const auto sess_token = after_window.session_token;
    for (int step = 1; step <= 19; ++step) {
        t += minutes{25};
        assert(auth.authorizeAction(sess_token, Permission::ViewHousehold, t).success);
    }
    // 20 * 25 min = 500 min > 480 min (8 hours)
    t += minutes{25};
    assert(auth.authorizeAction(sess_token, Permission::ViewHousehold, t).code ==
           ErrorCode::kUnauthorized);
    assert(repo.state.sessions.at(sess_token).status == "EXPIRED");

    // Password change revokes other active sessions while keeping current session active.
    constexpr std::string_view old_pw = "OldPassword1";
    constexpr std::string_view new_pw = "NewPassword2";
    repo.state.account.password_hash = hasher.hash(old_pw);
    const auto s1 = auth.login("admin", old_pw, t);
    const auto s2 = auth.login("admin", old_pw, t);
    assert(s1.status_code == 200 && s2.status_code == 200 && s1.session_token != s2.session_token);
    assert(auth.changePassword(s1.session_token, old_pw, new_pw, new_pw, t).success);
    assert(repo.state.sessions.at(s1.session_token).status == "ACTIVE");
    assert(repo.state.sessions.at(s2.session_token).status == "REVOKED");
    assert(auth.authorizeAction(s2.session_token, Permission::ViewHousehold, t).code ==
           ErrorCode::kUnauthorized);
}

} // namespace

int main()
{
    testLoginAndLockout();
    testAuthorizationAndSession();
    testChangePassword();
    testRegistration();
    testAuthSecurityRegressions();
    std::cout
        << "[PASS] US-01 login, lockout, audit, RBAC, idle/absolute timeout, and regressions.\n";
}
