file(GLOB PARSERLOG_CLI_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/include/cli/*.hpp"
)
file(GLOB PARSERLOG_CLI_LIB_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)
list(REMOVE_ITEM PARSERLOG_CLI_LIB_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp"
)
file(GLOB PARSERLOG_CLI_TEST_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/test/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/test/*.hpp"
)

add_library(parserlog.native_cli_lib STATIC
    ${PARSERLOG_CLI_HEADERS}
    ${PARSERLOG_CLI_LIB_SOURCES}
)

target_include_directories(parserlog.native_cli_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_definitions(parserlog.native_cli_lib PRIVATE PARSERLOG_VERSION="${PARSERLOG_VERSION}")
target_link_libraries(parserlog.native_cli_lib PUBLIC Threads::Threads)
if(WIN32)
    target_link_libraries(parserlog.native_cli_lib PUBLIC kernel32)
endif()

add_executable(parserlog.native_cli
    ${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp
)

target_link_libraries(parserlog.native_cli PRIVATE
    parserlog.native_cli_lib
    Threads::Threads
)

add_executable(parserlog.native_cli_test
    ${PARSERLOG_CLI_TEST_SOURCES}
)

target_link_libraries(parserlog.native_cli_test PRIVATE
    parserlog.native_cli_lib
    Threads::Threads
    GTest::gtest
)

add_test(NAME parserlog.native_cli
         COMMAND parserlog.native_cli_test --gtest_output=xml:parserlog.native_cli_test.xml)

source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES
    ${PARSERLOG_CLI_HEADERS}
    ${PARSERLOG_CLI_LIB_SOURCES}
    ${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp
    ${PARSERLOG_CLI_TEST_SOURCES}
)
