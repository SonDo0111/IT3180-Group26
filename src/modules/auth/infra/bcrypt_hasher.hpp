#pragma once

#include "modules/auth/domain/auth_repository.hpp"

namespace it3180 {

class BcryptHasher final : public IPasswordHasher {
public:
    bool verify(std::string_view password, std::string_view hash) const override;
    std::string hash(std::string_view password) const override;
};

} // namespace it3180
