# Include variables for buildin cmake base.
include(CMakeLists.vars)

find_package(Threads REQUIRED)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(parserlog.native_cli_lib STATIC ${_cli_lib_sources})
target_include_directories(parserlog.native_cli_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(parserlog.native_cli_lib PUBLIC parserlog.native_core parserlog.native_model Threads::Threads)
if(WIN32)
    target_link_libraries(parserlog.native_cli_lib PUBLIC kernel32)
endif()

# Include cmake configuration base code.
include("${CMAKE_CURRENT_SOURCE_DIR}/../cmakebase/CMakeLists.base")

target_link_libraries(parserlog.native_cli
    parserlog.native_cli_lib
    Threads::Threads)
if(TARGET parserlog.native_cli_test)
    target_link_libraries(parserlog.native_cli_test
        parserlog.native_cli_lib
        Threads::Threads)
endif()
