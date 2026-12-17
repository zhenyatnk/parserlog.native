cmake_minimum_required(VERSION 3.21 FATAL_ERROR)

project(parserlog.native C CXX)

set(PARSERLOG_VERSION "0.0.0-dev" CACHE STRING "Project version")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

set(CMAKE_DISABLE_SOURCE_CHANGES ON)
set(CMAKE_DISABLE_IN_SOURCE_BUILD ON)

set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY
    ${CMAKE_BINARY_DIR}/lib CACHE
    PATH "Directory where all the .lib files are dumped.")

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY
    ${CMAKE_BINARY_DIR}/bin CACHE
    PATH "Directory where .exe and .dll files are dumped.")

find_package(Threads REQUIRED)

enable_testing()

# Vendored googletest (offline build): only gtest is needed.
set(gtest_force_shared_crt ON CACHE BOOL "Always use msvcrt.dll" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "Disable googletest install rules" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "Disable building of googlemock" FORCE)
add_subdirectory(third_party/googletest)

add_subdirectory(model)
add_subdirectory(core)
add_subdirectory(cli)
