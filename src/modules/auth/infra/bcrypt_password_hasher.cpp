#include "modules/auth/infra/bcrypt_password_hasher.hpp"

#include <cerrno>
#include <crypt.h>
#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

[[nodiscard]] bool constantTimeEqual(std::string_view lhs, std::string_view rhs) noexcept
{
    if (lhs.size() != rhs.size()) {
        return false;
    }

    volatile unsigned int diff = 0;
    for (std::size_t i = 0; i < lhs.size(); ++i) {
        const auto a = static_cast<unsigned int>(static_cast<unsigned char>(lhs[i]));
        const auto b = static_cast<unsigned int>(static_cast<unsigned char>(rhs[i]));
        diff |= (a ^ b);
    }

    return diff == 0U;
}

} // namespace

namespace it3180::auth {

BcryptPasswordHasher::BcryptPasswordHasher(unsigned long cost) : cost_(cost)
{
    if (cost < kMinBcryptCost || cost > kMaxBcryptCost) {
        throw std::invalid_argument("Bcrypt cost must be between 4 and 31, got: " +
                                    std::to_string(cost));
    }
}

std::string BcryptPasswordHasher::hash(std::string_view plain_password) const
{
    const bool is_valid = !plain_password.empty() && plain_password.size() <= kMaxPasswordLength &&
                          plain_password.find('\0') == std::string_view::npos;
    if (!is_valid) {
        throw std::invalid_argument(
            "Bcrypt password must be non-empty, <= 72 bytes, and contain no NUL.");
    }

    char salt_buf[CRYPT_GENSALT_OUTPUT_SIZE]{};
    if (crypt_gensalt_rn("$2b$", cost_, nullptr, 0, salt_buf, sizeof(salt_buf)) == nullptr) {
        throw std::runtime_error(std::string("Failed to generate bcrypt salt: ") +
                                 std::strerror(errno));
    }

    const std::string phrase{plain_password};
    crypt_data data{};
    const char* hashed = crypt_rn(phrase.c_str(), salt_buf, &data, static_cast<int>(sizeof(data)));
    if (hashed == nullptr) {
        throw std::runtime_error(std::string("Failed to generate bcrypt password hash: ") +
                                 std::strerror(errno));
    }

    return std::string{hashed};
}

bool BcryptPasswordHasher::verify(std::string_view plain_password,
                                  std::string_view password_hash) const
{
    const bool has_bcrypt_prefix = password_hash.starts_with("$2b$") ||
                                   password_hash.starts_with("$2a$") ||
                                   password_hash.starts_with("$2y$");
    const bool is_valid = !plain_password.empty() && plain_password.size() <= kMaxPasswordLength &&
                          plain_password.find('\0') == std::string_view::npos &&
                          password_hash.find('\0') == std::string_view::npos && has_bcrypt_prefix;
    if (!is_valid) {
        return false;
    }

    const std::string phrase{plain_password};
    const std::string stored{password_hash};

    crypt_data data{};
    const char* hashed =
        crypt_rn(phrase.c_str(), stored.c_str(), &data, static_cast<int>(sizeof(data)));
    if (hashed == nullptr) {
        return false;
    }

    return constantTimeEqual(std::string_view{hashed}, password_hash);
}

} // namespace it3180::auth
