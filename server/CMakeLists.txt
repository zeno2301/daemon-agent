# Dependencies are provided by system packages:
#   apt install libboost-all-dev libpqxx-dev libssl-dev
find_package(Boost REQUIRED COMPONENTS system)
find_package(Threads REQUIRED)

# Prefer the upstream CMake config package when available, but fall back to
# locating the headers and library directly: the Ubuntu/Debian libpqxx-dev
# package does not ship libpqxxConfig.cmake.
find_package(libpqxx CONFIG QUIET)
if(NOT libpqxx_FOUND)
    find_path(LIBPQXX_INCLUDE_DIR NAMES pqxx/pqxx)
    find_library(LIBPQXX_LIBRARY NAMES pqxx)
    if(NOT LIBPQXX_INCLUDE_DIR OR NOT LIBPQXX_LIBRARY)
        message(FATAL_ERROR
            "libpqxx not found. Install the development package, e.g. 'apt install libpqxx-dev'.")
    endif()
    add_library(libpqxx::pqxx UNKNOWN IMPORTED)
    set_target_properties(libpqxx::pqxx PROPERTIES
        IMPORTED_LOCATION "${LIBPQXX_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${LIBPQXX_INCLUDE_DIR}")
endif()

add_executable(daemon-agent-server
    src/main.cpp
    src/http/http_server.cpp
    src/db/metrics_store.cpp
    src/db/log_store.cpp
    src/ingest/snapshot.cpp
    src/ingest/logs.cpp
    src/json/json.cpp
)

target_include_directories(daemon-agent-server
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(daemon-agent-server
    PRIVATE
        common
        Boost::system
        Threads::Threads
        libpqxx::pqxx
        OpenSSL::SSL
        OpenSSL::Crypto
)
