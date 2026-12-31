cmake_minimum_required(VERSION 3.21)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)

project(Ruby VERSION 1.2.0)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS src/*.cpp)
add_library(${PROJECT_NAME} SHARED ${SOURCES})

if (NOT DEFINED ENV{GEODE_SDK})
    message(FATAL_ERROR "Set the GEODE_SDK environment variable to your Geode SDK (build.sh does)")
endif()

add_subdirectory($ENV{GEODE_SDK} ${CMAKE_CURRENT_BINARY_DIR}/geode)
include(cmake/PackageForGame.cmake)

option(RUBY_VERIFY "Check every frame against the engine's own code. Slow, for testing only." OFF)
if (RUBY_VERIFY)
    target_compile_definitions(${PROJECT_NAME} PRIVATE RUBY_VERIFY)
endif()

option(RUBY_TIMING "Log how long each step of a frame takes." OFF)
if (RUBY_TIMING)
    target_compile_definitions(${PROJECT_NAME} PRIVATE RUBY_TIMING)
endif()
