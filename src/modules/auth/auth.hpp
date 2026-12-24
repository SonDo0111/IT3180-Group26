#pragma once

#include "modules/auth/domain/auth_repository.hpp"

namespace it3180 {

struct LoginResult {
    int status_code{500};
    std::string message{};
    std::string session_token{};
    std::optional<SessionInfo> session{};
    std::optional<TimePoint> locked_until{};
};

class AuthService final : public ISessionAuthorizer {
public:
    AuthService(IAuthRepository& repository, const IPasswordHasher& hasher);

    LoginResult login(std::string_view username, std::string_view password,
                      TimePoint now = std::chrono::system_clock::now());
    Result logout(std::string_view token, TimePoint now = std::chrono::system_clock::now());
    Result changePassword(std::string_view token, std::string_view old_password,
                          std::string_view new_password, std::string_view confirmation,
                          TimePoint now = std::chrono::system_clock::now());
    Result registerAccount(RegistrationRequest request,
                           TimePoint now = std::chrono::system_clock::now());
    Result issueRegistrationCode(std::string_view token, Role role, std::string& code,
                                 TimePoint now = std::chrono::system_clock::now());
    Result profile(std::string_view token, std::optional<AccountContact> update,
                   std::optional<AccountProfile>& output,
                   TimePoint now = std::chrono::system_clock::now());
    Result authorizeAction(std::string_view token, Permission permission, TimePoint now) override;
    std::optional<SessionInfo> getSessionInfo(std::string_view token) const override;

private:
    IAuthRepository& repository_;
    const IPasswordHasher& hasher_;
};

} // namespace it3180
