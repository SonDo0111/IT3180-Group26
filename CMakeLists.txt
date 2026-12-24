cmake_minimum_required(VERSION 3.20)
project(IT3180_Group26 VERSION 1.0.0 LANGUAGES CXX)


set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_compile_options(-Wall -Wextra -Wpedantic)

add_library(apartment_core
    src/core/types.cpp
    src/core/xlsx.cpp
    src/modules/household/infra/in_memory_household_repository.cpp
    src/modules/household/household.cpp
    src/modules/household/household_transitions.cpp
    src/modules/household/api/household_controller.cpp
    src/modules/report/infra/in_memory_payment_history_provider.cpp
    src/modules/report/report.cpp
    src/modules/report/api/report_controller.cpp
    src/modules/report/financial_report.cpp
    src/modules/report/residency_report.cpp
    src/modules/fee/fee.cpp
    src/modules/payment/payment.cpp
    src/modules/payment/contributions.cpp
)

target_include_directories(apartment_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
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

# US-01: keep the domain test available without external database/HTTP dependencies.
target_sources(apartment_core PRIVATE src/modules/auth/auth.cpp)
add_executable(us01_unit_tests tests/unit/test_us01_auth.cpp)
target_link_libraries(us01_unit_tests PRIVATE apartment_core)
add_test(NAME US01_Auth_UnitTests COMMAND us01_unit_tests)

# Opt in for local HTTP/PostgreSQL integration; the existing preset stays offline-capable.
option(IT3180_BUILD_SERVER "Build the Crow HTTP server" OFF)
if(IT3180_BUILD_SERVER)
    find_library(CRYPT_LIBRARY crypt REQUIRED)
    include(FetchContent)

    # Build libpqxx with the same C++ standard as the application.
    set(SKIP_BUILD_TEST ON CACHE BOOL "" FORCE)
    set(BUILD_DOC OFF CACHE BOOL "" FORCE)
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

    FetchContent_Declare(libpqxx
        GIT_REPOSITORY https://github.com/jtv/libpqxx.git
        GIT_TAG 7.10.5
        GIT_SHALLOW TRUE
    )

    FetchContent_MakeAvailable(libpqxx)
    set(CROW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(CROW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(CROW_INSTALL OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(crow
        GIT_REPOSITORY https://github.com/CrowCpp/Crow.git
        GIT_TAG v1.2.1.2
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(crow)

    add_library(apartment_auth_infra
        src/modules/auth/infra/bcrypt_hasher.cpp
        src/modules/auth/infra/pg_auth_repository.cpp
    )
    target_link_libraries(apartment_auth_infra PUBLIC apartment_core
        PRIVATE pqxx ${CRYPT_LIBRARY})

    add_executable(apartment_server src/app/http_server.cpp
        src/modules/fee/api/fee_routes.cpp
        src/modules/fee/infra/pg_fee_repository.cpp
        src/modules/payment/api/invoice_routes.cpp
        src/modules/payment/api/contribution_routes.cpp
        src/modules/payment/infra/pg_contribution_repository.cpp
        src/modules/payment/infra/pg_invoice_repository.cpp
        src/modules/report/api/financial_report_routes.cpp
        src/modules/report/api/residency_report_routes.cpp
        src/modules/report/infra/pg_residency_report_repository.cpp
        src/modules/report/infra/pg_financial_report_repository.cpp
        src/modules/household/api/household_routes.cpp
        src/modules/household/infra/pg_household_repository.cpp
    )
    target_link_libraries(apartment_server PRIVATE apartment_auth_infra Crow::Crow pqxx)

    add_executable(bcrypt_unit_tests tests/unit/test_bcrypt.cpp)
    target_link_libraries(bcrypt_unit_tests PRIVATE apartment_auth_infra)
    add_test(NAME US01_Bcrypt_UnitTests COMMAND bcrypt_unit_tests)
endif()

add_executable(us17_unit_tests
    tests/unit/test_us17_resident_lifecycle.cpp
)
target_link_libraries(us17_unit_tests PRIVATE apartment_core)

add_test(NAME US17_ResidentLifecycle_UnitTests COMMAND us17_unit_tests)
