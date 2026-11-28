cmake_minimum_required(VERSION 3.20)

project(rediscpp VERSION 0.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
add_library(logging INTERFACE)
target_include_directories(logging INTERFACE ${CMAKE_SOURCE_DIR}/include)
add_subdirectory(server)
add_subdirectory(client)
