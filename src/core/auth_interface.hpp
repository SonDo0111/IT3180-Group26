#pragma once

#include "core/types.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace it3180 {

struct SessionInfo {
    std::string username{};
    Role role{Role::BQT};
};

class ISessionAuthorizer {
public:
    virtual ~ISessionAuthorizer() = default;

    virtual Result authorizeAction(std::string_view session_token, Permission required_permission,
                                   TimePoint now = std::chrono::system_clock::now()) = 0;

    virtual std::optional<SessionInfo>
    getSessionInfo(std::string_view session_token,
                   TimePoint now = std::chrono::system_clock::now()) const = 0;
};

} // namespace it3180
