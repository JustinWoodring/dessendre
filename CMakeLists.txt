cmake_minimum_required(VERSION 3.28)
project(dessendre VERSION 0.1.2 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(dessendre STATIC
    src/bake.cpp
    src/browser.cpp
    src/content.cpp
    src/material.cpp
    src/persona.cpp
)
add_library(dessendre::dessendre ALIAS dessendre)
target_compile_features(dessendre PUBLIC cxx_std_26)
set_target_properties(dessendre PROPERTIES CXX_EXTENSIONS OFF CXX_SCAN_FOR_MODULES OFF)

# Keep the checkout's include-to-src relationship intact so the same umbrella
# works in the install and in worlds that compile with just -I <checkout>/include.
set(dessendre_headers_dir "${CMAKE_INSTALL_INCLUDEDIR}/dessendre")
target_include_directories(dessendre PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:${dessendre_headers_dir}/include>"
)

if(CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
    set(dessendre_needs_threads OFF)
    target_link_libraries(dessendre PRIVATE embind)
else()
    set(dessendre_needs_threads ON)
    find_package(Threads REQUIRED)
    target_link_libraries(dessendre PRIVATE Threads::Threads)
endif()

install(TARGETS dessendre EXPORT dessendre-targets ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(FILES include/dessendre/dessendre.h include/dessendre/browser.h
    DESTINATION "${dessendre_headers_dir}/include/dessendre"
)
install(FILES
    src/bake.h
    src/content.h
    src/eng.h
    src/file.h
    src/gltf.h
    src/json.h
    src/material.h
    src/scene.h
    src/tex.h
    src/world.h
    DESTINATION "${dessendre_headers_dir}/src"
)

set(dessendre_config_dir "${CMAKE_INSTALL_DATADIR}/dessendre")
configure_package_config_file(cmake/dessendre-config.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/dessendre-config.cmake"
    INSTALL_DESTINATION "${dessendre_config_dir}"
)
install(EXPORT dessendre-targets NAMESPACE dessendre:: DESTINATION "${dessendre_config_dir}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/dessendre-config.cmake" LICENSE
    DESTINATION "${dessendre_config_dir}"
)

if(CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
    install(FILES ui/03_browser.js DESTINATION "${dessendre_config_dir}")
endif()
