cmake_minimum_required(VERSION 3.16)

project(daemon-agent
    VERSION 0.1.0
    DESCRIPTION "Metrics collection, aggregation and visualization service"
    LANGUAGES CXX
)

# ---- Language standard ----
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ---- Default build type ----
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Export compile_commands.json for tooling (clangd, etc.)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# ---- Common warnings ----
add_compile_options(-Wall -Wextra -Wpedantic)

# ---- Dependencies ----
find_package(OpenSSL REQUIRED)

# ---- Generated version header ----
# The project version is the single source of truth; the header is generated
# into the build tree so it cannot drift.
configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/common/include/common/version.hpp.in
    ${CMAKE_CURRENT_BINARY_DIR}/generated/common/version.hpp
    @ONLY
)

# ---- Subprojects ----
add_subdirectory(common)
add_subdirectory(agent)
add_subdirectory(server)

# ---- Tests ----
enable_testing()
add_subdirectory(tests)
