cmake_minimum_required(VERSION 3.20)
project(IT3180_Group26 VERSION 1.0.0 LANGUAGES CXX)


set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_compile_options(-Wall -Wextra -Wpedantic)

add_library(apartment_core
    src/core/types.cpp
    src/core/db/pg_database.cpp
    src/modules/auth/infra/bcrypt_password_hasher.cpp
    src/modules/auth/infra/openssl_token_crypto_provider.cpp
    src/modules/auth/infra/pg_auth_repository.cpp
    src/modules/auth/service/auth_service.cpp
    src/modules/auth/api/auth_controller.cpp
    src/modules/household/infra/in_memory_household_repository.cpp
    src/modules/household/household.cpp
    src/modules/household/api/household_controller.cpp
    src/modules/report/infra/in_memory_payment_history_provider.cpp
    src/modules/report/report.cpp
    src/modules/report/api/report_controller.cpp
)

target_include_directories(apartment_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
find_package(PkgConfig REQUIRED)
pkg_check_modules(PQXX REQUIRED IMPORTED_TARGET libpqxx)
find_package(OpenSSL REQUIRED)

target_link_libraries(apartment_core
    PUBLIC PkgConfig::PQXX
    PRIVATE crypt OpenSSL::Crypto
)

add_executable(apartment_management
    src/app/main.cpp
)
target_link_libraries(apartment_management PRIVATE apartment_core)

enable_testing()

add_executable(unit_tests
    tests/unit/test_us03_us04_household.cpp
)
target_link_libraries(unit_tests PRIVATE apartment_core)

add_test(NAME US03_US04_Household_UnitTests COMMAND unit_tests)

add_executable(auth_unit_tests
    tests/unit/test_us01_auth.cpp
)
target_include_directories(auth_unit_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(auth_unit_tests PRIVATE apartment_core)

add_test(NAME US01_Auth_UnitTests COMMAND auth_unit_tests)

add_executable(us02_change_password_unit_tests
    tests/unit/test_us02_change_password.cpp
)
target_include_directories(us02_change_password_unit_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(us02_change_password_unit_tests PRIVATE apartment_core)

add_test(NAME US02_ChangePassword_UnitTests COMMAND us02_change_password_unit_tests)

add_executable(us15_registration_unit_tests
    tests/unit/test_us15_registration.cpp
)
target_include_directories(us15_registration_unit_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(us15_registration_unit_tests PRIVATE apartment_core)

add_test(NAME US15_Registration_UnitTests COMMAND us15_registration_unit_tests)

add_executable(auth_controller_unit_tests
    tests/unit/test_auth_controller.cpp
)
target_include_directories(auth_controller_unit_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
target_link_libraries(auth_controller_unit_tests PRIVATE apartment_core)

add_test(NAME AuthController_UnitTests COMMAND auth_controller_unit_tests)

add_executable(auth_pg_integration_tests
    tests/integration/test_pg_auth_repository.cpp
)
target_link_libraries(auth_pg_integration_tests PRIVATE apartment_core)

add_test(NAME US01_PgAuthRepository_IntegrationTests COMMAND auth_pg_integration_tests)

add_executable(us05_unit_tests
    tests/unit/test_us05_temporary_residency.cpp
)
target_link_libraries(us05_unit_tests PRIVATE apartment_core)

add_test(NAME US05_TemporaryResidency_UnitTests COMMAND us05_unit_tests)

add_executable(us11_unit_tests
    tests/unit/test_us11_household_lookup.cpp
)
target_link_libraries(us11_unit_tests PRIVATE apartment_core)

add_test(NAME US11_HouseholdLookup_UnitTests COMMAND us11_unit_tests)
