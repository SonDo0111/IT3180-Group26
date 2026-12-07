#pragma once

#include <string>
#include <string_view>

namespace it3180::auth {

class IPasswordHasher {
public:
    virtual ~IPasswordHasher() = default;

    virtual std::string hash(std::string_view plain_password) const = 0;
    virtual bool verify(std::string_view plain_password, std::string_view password_hash) const = 0;
};

} // namespace it3180::auth
