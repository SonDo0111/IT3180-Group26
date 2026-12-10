#include "modules/auth/infra/bcrypt_hasher.hpp"

#include <crypt.h>
#include <stdexcept>

namespace it3180 {

std::string BcryptHasher::hash(std::string_view password) const
{
    if (password.empty() || password.size() > 72 || password.find('\0') != std::string_view::npos) {
        throw std::invalid_argument("Invalid bcrypt password length or content");
    }
    char setting[CRYPT_GENSALT_OUTPUT_SIZE]{};
    // libxcrypt lấy số ngẫu nhiên từ hệ điều hành để tạo salt mới cho mỗi lần băm.
    if (!crypt_gensalt_rn("$2b$", 12, nullptr, 0, setting, sizeof(setting))) {
        throw std::runtime_error("Could not generate bcrypt salt");
    }
    const std::string plain{password};
    crypt_data state{};
    const char* result = crypt_r(plain.c_str(), setting, &state);
    if (!result || !std::string_view{result}.starts_with("$2b$")) {
        throw std::runtime_error("Could not hash password with bcrypt");
    }
    return result;
}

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
