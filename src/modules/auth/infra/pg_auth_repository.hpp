#pragma once

#include "modules/auth/domain/auth_repository.hpp"

namespace it3180 {

class PgAuthRepository final : public IAuthRepository {
public:
    explicit PgAuthRepository(std::string connection_string);
    std::unique_ptr<IAuthTransaction> begin() const override;
    bool ping() const;

private:
    std::string connection_string_;
};

} // namespace it3180
