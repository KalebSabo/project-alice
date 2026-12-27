cmake_minimum_required(VERSION 3.20)
project(medulla-oled-mcp VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(FetchContent)

FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.3
    GIT_SHALLOW TRUE
)

FetchContent_Declare(
    cpp_httplib
    GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
    GIT_TAG v0.18.3
    GIT_SHALLOW TRUE
)

set(JSON_BuildTests OFF CACHE INTERNAL "")
set(HTTPLIB_COMPILE OFF CACHE BOOL "" FORCE)
set(HTTPLIB_INSTALL OFF CACHE BOOL "" FORCE)

FetchContent_MakeAvailable(nlohmann_json cpp_httplib)

find_package(CURL REQUIRED)
find_package(Threads REQUIRED)

add_executable(medulla-oled-mcp
    src/main.cpp
    src/reflex_client.cpp
    src/mcp_server.cpp
)

target_include_directories(medulla-oled-mcp PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(medulla-oled-mcp PRIVATE
    nlohmann_json::nlohmann_json
    httplib::httplib
    CURL::libcurl
    Threads::Threads
)

target_compile_options(medulla-oled-mcp PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)
