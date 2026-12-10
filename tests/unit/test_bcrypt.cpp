#include "modules/auth/infra/bcrypt_hasher.hpp"

#include <cassert>
#include <iostream>

int main()
{
    it3180::BcryptHasher hasher;
    constexpr std::string_view kAdminHash =
        "$2b$10$C0D7gk4H0eaNZXm8vBb35OKx7pNV/9NbtDcBjsus7fEcGyaeIu0Aq";
    constexpr std::string_view kCashierHash =
        "$2b$10$GznMC36qB7tiO1lfTq.Xr.Ehm3Nvbq277JEprgindLn5AANCgb6Qu";
    constexpr std::string_view kOtherHash =
        "$2b$10$2baUveKB1NMeCiTDbvrByegG2AAayLwQ3XCL84rzjcZwK9iEIujei";
    assert(hasher.verify("Admin@123", kAdminHash));
    assert(hasher.verify("Thuquy@123", kCashierHash));
    assert(hasher.verify("Password@123", kOtherHash));
    assert(!hasher.verify("wrong", kAdminHash));
    assert(!hasher.verify("Admin@123", "not-a-bcrypt-hash"));
    assert(!hasher.verify(std::string(73, 'a'), kAdminHash));
    std::cout << "[PASS] Real bcrypt verification against development seed hashes.\n";
}
