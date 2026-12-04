cmake_minimum_required(VERSION 3.28)
project(dessendre_package_check LANGUAGES CXX)

if(DEFINED DESSENDRE_SOURCE_DIR)
    add_subdirectory("${DESSENDRE_SOURCE_DIR}" dessendre)
else()
    find_package(dessendre CONFIG REQUIRED)
endif()

add_executable(dessendre_package_check main.cpp)
target_link_libraries(dessendre_package_check PRIVATE dessendre::dessendre)
set_target_properties(dessendre_package_check PROPERTIES CXX_EXTENSIONS OFF CXX_SCAN_FOR_MODULES OFF)

enable_testing()
add_test(NAME dessendre_package_check COMMAND dessendre_package_check)
