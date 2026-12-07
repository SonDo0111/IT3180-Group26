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

namespace it3180::auth {

class AuthService final : public ISessionAuthorizer {
public:
    static constexpr std::size_t kMaxUsernameLength{64};
    static constexpr std::size_t kMaxPasswordLength{72};
    static constexpr std::int16_t kMaxFailedAttempts{5};
    static constexpr std::chrono::minutes kFailureWindow{15};
    static constexpr std::chrono::minutes kLockoutDuration{15};
    static constexpr std::chrono::minutes kSessionIdleTimeout{30};

    AuthService(IAuthRepository& repo, IPasswordHasher& hasher, IClock& clock);

    LoginResult login(std::string_view raw_username, std::string_view password,
                      std::optional<std::string> source_info = std::nullopt);

    Result logout(std::string_view session_id);

    Result authorizeAction(std::string_view session_token, Permission required_permission,
                           TimePoint now) override;

    std::optional<SessionInfo> getSessionInfo(std::string_view session_token) const override;

private:
    void recordLoginAttempt(std::optional<std::int64_t> account_id,
                            std::string_view attempted_username, TimePoint occurred_at,
                            LoginHistoryResult result,
                            const std::optional<std::string>& source_info);

    IAuthRepository& repo_;
    IPasswordHasher& hasher_;
    IClock& clock_;
};

} // namespace it3180::auth
