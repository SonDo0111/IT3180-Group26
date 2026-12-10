#include "modules/auth/infra/bcrypt_hasher.hpp"

#include <crypt.h>

namespace it3180 {

bool BcryptHasher::verify(std::string_view password, std::string_view hash) const
{
    if (password.size() > 72 || password.find('\0') != std::string_view::npos ||
        hash.size() != 60 ||
        !(hash.starts_with("$2a$") || hash.starts_with("$2b$") || hash.starts_with("$2y$"))) {
        return false;
    }
    const std::string plain{password};
    const std::string stored{hash};
    crypt_data state{};
    const char* calculated = crypt_r(plain.c_str(), stored.c_str(), &state);
    if (!calculated || std::string_view{calculated}.size() != stored.size()) {
        return false;
    }
    unsigned int diff = 0;
    for (std::size_t i = 0; i < stored.size(); ++i) {
        diff |= static_cast<unsigned char>(calculated[i]) ^ static_cast<unsigned char>(stored[i]);
    }
    return diff == 0;
}

} // namespace it3180
