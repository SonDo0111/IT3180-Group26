#include "modules/auth/infra/openssl_token_crypto_provider.hpp"

#include <cstddef>
#include <limits>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <stdexcept>

namespace it3180::auth {

void OpenSslTokenCryptoProvider::fillRandomBytes(std::span<std::uint8_t> out) const
{
    if (out.empty()) {
        return;
    }

    if (out.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        throw std::invalid_argument(
            "Requested random byte count exceeds OpenSSL RAND_bytes limit.");
    }

    if (RAND_bytes(out.data(), static_cast<int>(out.size())) != 1) {
        throw std::runtime_error("OpenSSL RAND_bytes failed to generate secure random bytes.");
    }
}

Sha256Digest OpenSslTokenCryptoProvider::sha256(std::string_view input) const
{
    Sha256Digest digest{};
    unsigned int digest_len{0};

    const void* data =
        input.empty() ? static_cast<const void*>("") : static_cast<const void*>(input.data());

    if (EVP_Digest(data, input.size(), digest.data(), &digest_len, EVP_sha256(), nullptr) != 1) {
        throw std::runtime_error("OpenSSL EVP_Digest(SHA-256) failed.");
    }

    if (digest_len != digest.size()) {
        throw std::runtime_error("OpenSSL EVP_Digest(SHA-256) returned unexpected digest length.");
    }

    return digest;
}

} // namespace it3180::auth
