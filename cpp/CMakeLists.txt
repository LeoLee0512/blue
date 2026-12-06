cmake_minimum_required(VERSION 3.20)
project(langao LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(LANGAO_BUILD_TESTS "Build unit tests" ON)

find_package(OpenSSL REQUIRED)
find_package(CURL REQUIRED)
find_package(PostgreSQL REQUIRED)
find_package(nlohmann_json 3.11 REQUIRED)

add_library(langao_core
  src/billing.cpp
  src/config.cpp
  src/whitelist.cpp
  src/catalog.cpp
  src/secret_box.cpp
  src/db.cpp
  src/auth.cpp
  src/store.cpp
  src/agent_stream.cpp
  src/engine.cpp
  src/graph.cpp
  src/http_server.cpp
)

target_include_directories(langao_core
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party
    ${PostgreSQL_INCLUDE_DIRS}
)

target_link_libraries(langao_core
  PUBLIC
    OpenSSL::SSL
    OpenSSL::Crypto
    CURL::libcurl
    PostgreSQL::PostgreSQL
    nlohmann_json::nlohmann_json
)

target_compile_definitions(langao_core
  PUBLIC
    CPPHTTPLIB_OPENSSL_SUPPORT
)

add_executable(langao_server src/main.cpp)
target_link_libraries(langao_server PRIVATE langao_core)

# Copy static web assets next to the binary for local runs.
add_custom_command(TARGET langao_server POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory
    ${CMAKE_CURRENT_SOURCE_DIR}/web
    $<TARGET_FILE_DIR:langao_server>/web
  COMMAND ${CMAKE_COMMAND} -E copy_directory
    ${CMAKE_CURRENT_SOURCE_DIR}/sql
    $<TARGET_FILE_DIR:langao_server>/sql
)

if(LANGAO_BUILD_TESTS)
  enable_testing()
  add_executable(langao_whitelist_test tests/whitelist_test.cpp)
  target_link_libraries(langao_whitelist_test PRIVATE langao_core)
  add_test(NAME whitelist COMMAND langao_whitelist_test)

  add_executable(langao_secret_box_test tests/secret_box_test.cpp)
  target_link_libraries(langao_secret_box_test PRIVATE langao_core)
  add_test(NAME secret_box COMMAND langao_secret_box_test)

  add_executable(langao_utf8_test tests/utf8_test.cpp)
  target_link_libraries(langao_utf8_test PRIVATE langao_core)
  add_test(NAME utf8 COMMAND langao_utf8_test)

  add_executable(langao_auth_cookie_test tests/auth_cookie_test.cpp)
  target_link_libraries(langao_auth_cookie_test PRIVATE langao_core)
  add_test(NAME auth_cookie COMMAND langao_auth_cookie_test)

  add_executable(langao_graph_test tests/graph_test.cpp)
  target_link_libraries(langao_graph_test PRIVATE langao_core)
  add_test(NAME graph COMMAND langao_graph_test)

  add_executable(langao_billing_test tests/billing_test.cpp)
  target_link_libraries(langao_billing_test PRIVATE langao_core)
  add_test(NAME billing COMMAND langao_billing_test)

  add_executable(langao_include_graph_test tests/include_graph_test.cpp)
  target_link_libraries(langao_include_graph_test PRIVATE langao_core)
  target_compile_definitions(langao_include_graph_test PRIVATE LANGAO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME include_graph COMMAND langao_include_graph_test)
endif()
