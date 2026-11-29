
cmake_minimum_required(VERSION 3.20)

project(BlueMoon LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(apartment_management
    src/app/main.cpp
)

enable_testing()
add_test(NAME app_smoke_test COMMAND apartment_management)
