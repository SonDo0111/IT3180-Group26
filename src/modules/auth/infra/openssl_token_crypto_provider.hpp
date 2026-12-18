#pragma once

#include "modules/auth/domain/auth_ports.hpp"

#include <cstdint>
#include <span>
#include <string_view>

namespace it3180::auth {

class OpenSslTokenCryptoProvider final : public ITokenCryptoProvider {
public:
    OpenSslTokenCryptoProvider() = default;

    void fillRandomBytes(std::span<std::uint8_t> out) const override;
    Sha256Digest sha256(std::string_view input) const override;
};

} // namespace it3180::auth
