# Dependencies are provided by system packages:
#   apt install libboost-all-dev libpqxx-dev libssl-dev
find_package(Boost REQUIRED COMPONENTS system)
find_package(Threads REQUIRED)
find_package(libpqxx REQUIRED)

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
