#pragma once

#include "modules/auth/domain/auth_models.hpp"
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace it3180::auth {

class IPasswordHasher {
public:
    virtual ~IPasswordHasher() = default;

    virtual std::string hash(std::string_view plain_password) const = 0;
    virtual bool verify(std::string_view plain_password, std::string_view password_hash) const = 0;
};

class ITokenCryptoProvider {
public:
    virtual ~ITokenCryptoProvider() = default;

    virtual void fillRandomBytes(std::span<std::uint8_t> out) const = 0;
    virtual Sha256Digest sha256(std::string_view input) const = 0;
};
} // namespace it3180::auth
