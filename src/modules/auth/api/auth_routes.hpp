#pragma once

#include "modules/auth/api/auth_controller.hpp"

#include <crow.h>

namespace it3180::auth {

struct AuthRouteOption {
    bool cookie_secure{true};
};

void registerAuthRoutes(crow::SimpleApp& app, AuthController& controller,
                        AuthRouteOption options = {});

} // namespace it3180::auth
