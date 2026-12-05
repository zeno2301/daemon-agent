# System dependencies (installed via apt: libboost-all-dev libssl-dev).
find_package(Boost REQUIRED COMPONENTS system)
find_package(Threads REQUIRED)

add_executable(daemon-agent
    src/main.cpp
    src/app/daemon.cpp
    src/collector/metric_collector.cpp
    src/collector/proc_reader.cpp
    src/collector/log_tailer.cpp
    src/config/config.cpp
    src/transport/async_http_client.cpp
)

target_include_directories(daemon-agent
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(daemon-agent
    PRIVATE
        common
        Boost::system
        Threads::Threads
        OpenSSL::SSL
        OpenSSL::Crypto
)
