# Lightweight unit tests for the parsers and the snapshot flattener.
# They reuse the server's JSON/ingest sources directly.

add_executable(daemon-agent-tests
    test_main.cpp
    ${CMAKE_SOURCE_DIR}/server/src/json/json.cpp
    ${CMAKE_SOURCE_DIR}/server/src/ingest/snapshot.cpp
    ${CMAKE_SOURCE_DIR}/agent/src/collector/log_tailer.cpp
)

target_include_directories(daemon-agent-tests
    PRIVATE
        ${CMAKE_SOURCE_DIR}/server/src
        ${CMAKE_SOURCE_DIR}/agent/src
)

target_link_libraries(daemon-agent-tests
    PRIVATE
        common
        libpqxx::pqxx
)

add_test(NAME daemon-agent-tests COMMAND daemon-agent-tests)
