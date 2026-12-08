#pragma once

#include "modules/auth/domain/auth_ports.hpp"

#include <cstddef>
#include <string>
#include <string_view>

namespace it3180::auth {

class BcryptPasswordHasher final : public IPasswordHasher {
public:
    static constexpr unsigned long kMinBcryptCost{4};
    static constexpr unsigned long kMaxBcryptCost{31};
    static constexpr std::size_t kMaxPasswordLength{72};

    explicit BcryptPasswordHasher(unsigned long cost = 10);

    std::string hash(std::string_view plain_password) const override;
    bool verify(std::string_view plain_password, std::string_view password_hash) const override;

private:
    unsigned long cost_{10};
};

} // namespace it3180::auth
