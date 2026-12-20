#pragma once

#include "core/auth_interface.hpp"
#include "core/types.hpp"
#include "modules/auth/domain/auth_models.hpp"
#include "modules/auth/domain/auth_ports.hpp"
#include "modules/auth/domain/auth_repositories.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace it3180::auth {

class AuthService final : public ISessionAuthorizer {
public:
    static constexpr std::size_t kMaxUsernameBytes{64};
    static constexpr std::size_t kMinPasswordCodePoints{8};
    static constexpr std::size_t kMaxPasswordBytes{72};
    static constexpr std::size_t kMaxFullNameCodePoints{120};
    static constexpr std::size_t kRegistrationCodeChars{8};
    static constexpr std::size_t kPhoneDigits{10};
    static constexpr std::int16_t kMaxFailedAttempts{5};
    static constexpr std::chrono::minutes kFailureWindow{15};
    static constexpr std::chrono::minutes kLockoutDuration{15};
    static constexpr std::chrono::minutes kSessionIdleTimeout{30};
    static constexpr std::chrono::hours kSessionAbsoluteTimeout{8};
    static constexpr std::chrono::hours kRegistrationCodeTTL{24};
    static constexpr std::size_t kMaxCodeGenerationAttempts{3};

    AuthService(IAuthRepository& repo, IPasswordHasher& hasher,
                ITokenCryptoProvider& crypto_provider);

    Result registerAccount(const RegisterAccountRequest& request,
                           TimePoint now = std::chrono::system_clock::now());
    LoginResult login(std::string_view raw_username, std::string_view password,
                      std::optional<std::string> source_info = std::nullopt,
                      TimePoint now = std::chrono::system_clock::now());

    Result logout(std::string_view session_token, TimePoint now = std::chrono::system_clock::now());

    Result authorizeAction(std::string_view session_token, Permission required_permission,
                           TimePoint now = std::chrono::system_clock::now()) override;
    Result changePassword(std::string_view session_token, std::string_view current_password,
                          std::string_view new_password,
                          TimePoint now = std::chrono::system_clock::now());
    std::variant<IssuedRegistrationCode, Result>
    issueRegistrationCode(std::string_view session_token, Role target_role,
                          TimePoint now = std::chrono::system_clock::now());
    std::optional<SessionInfo>
    getSessionInfo(std::string_view session_token,
                   TimePoint now = std::chrono::system_clock::now()) const override;

private:
    IAuthRepository& repo_;
    IPasswordHasher& hasher_;
    ITokenCryptoProvider& crypto_provider_;
};

} // namespace it3180::auth
