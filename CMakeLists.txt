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

# ---- libpqxx (PostgreSQL C++ client) ----
# Defined at the top level so the imported target is visible to every
# subdirectory (server, tests). Prefer the upstream CMake config package when
# available, but fall back to locating the headers and library directly: the
# Ubuntu/Debian libpqxx-dev package does not ship libpqxxConfig.cmake.
find_package(libpqxx CONFIG QUIET)
if(NOT libpqxx_FOUND)
    find_path(LIBPQXX_INCLUDE_DIR NAMES pqxx/pqxx)
    find_library(LIBPQXX_LIBRARY NAMES pqxx)
    if(NOT LIBPQXX_INCLUDE_DIR OR NOT LIBPQXX_LIBRARY)
        message(FATAL_ERROR
            "libpqxx not found. Install the development package, e.g. 'apt install libpqxx-dev'.")
    endif()
    add_library(libpqxx::pqxx UNKNOWN IMPORTED GLOBAL)
    set_target_properties(libpqxx::pqxx PROPERTIES
        IMPORTED_LOCATION "${LIBPQXX_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${LIBPQXX_INCLUDE_DIR}")
endif()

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
