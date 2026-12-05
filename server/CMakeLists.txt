# NOTE: PostgreSQL / libpqxx wiring will be added at the time-series
# storage stage.
find_package(Boost REQUIRED COMPONENTS system)
find_package(Threads REQUIRED)

add_executable(daemon-agent-server
    src/main.cpp
    src/http/http_server.cpp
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
)
