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

# Golden screens (cli/test/golden/*.txt) are located relative to the test sources.
target_compile_definitions(parserlog.native_cli_test PRIVATE PARSERLOG_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/test")

add_test(NAME parserlog.native_cli
         COMMAND parserlog.native_cli_test --gtest_output=xml:parserlog.native_cli_test.xml)

# Process-level functional tests (level [3]): the real CLI executable is run
# without a console. The path to the executable is the first argument; the
# expected version comes from the same compile definition as in the CLI.
if(WIN32)
    file(GLOB PARSERLOG_CLI_FUNCTIONAL_TEST_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/test/functional/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/test/functional/*.hpp"
    )

    add_executable(parserlog.native_cli_functional_test
        ${PARSERLOG_CLI_FUNCTIONAL_TEST_SOURCES}
    )

    target_compile_definitions(parserlog.native_cli_functional_test PRIVATE PARSERLOG_VERSION="${PARSERLOG_VERSION}")
    target_link_libraries(parserlog.native_cli_functional_test PRIVATE
        Threads::Threads
        GTest::gtest
        shell32
    )
    add_dependencies(parserlog.native_cli_functional_test parserlog.native_cli)

    add_test(NAME parserlog.native_cli_functional
        COMMAND parserlog.native_cli_functional_test "$<TARGET_FILE:parserlog.native_cli>"
            --gtest_output=xml:parserlog.native_cli_functional_test.xml)
    set_tests_properties(parserlog.native_cli_functional PROPERTIES
        LABELS functional
        WORKING_DIRECTORY "$<TARGET_FILE_DIR:parserlog.native_cli_functional_test>"
        TIMEOUT 120
    )

    # Console-level tests (level [4]): the real CLI executable runs inside a
    # Windows pseudo console (ConPTY). The label `console` allows running the
    # suite alone (ctest -L console) or excluding it (ctest -LE console); by
    # default it runs with all other suites — its stability on a CI runner
    # was confirmed by the ConPTY spike (openspec design.md, «Результат спайка»).
    file(GLOB PARSERLOG_CLI_CONSOLE_TEST_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/test/console/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/test/console/*.hpp"
    )

    add_executable(parserlog.native_console_test
        ${PARSERLOG_CLI_CONSOLE_TEST_SOURCES}
    )

    target_link_libraries(parserlog.native_console_test PRIVATE
        parserlog.native_cli_lib
        Threads::Threads
        GTest::gtest
        shell32
    )
    add_dependencies(parserlog.native_console_test parserlog.native_cli)

    add_test(NAME parserlog.native_console
        COMMAND parserlog.native_console_test "$<TARGET_FILE:parserlog.native_cli>"
            --gtest_output=xml:parserlog.native_console_test.xml)
    set_tests_properties(parserlog.native_console PROPERTIES
        LABELS console
        WORKING_DIRECTORY "$<TARGET_FILE_DIR:parserlog.native_console_test>"
        TIMEOUT 300
    )
endif()

source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES
    ${PARSERLOG_CLI_HEADERS}
    ${PARSERLOG_CLI_LIB_SOURCES}
    ${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp
    ${PARSERLOG_CLI_TEST_SOURCES}
    ${PARSERLOG_CLI_FUNCTIONAL_TEST_SOURCES}
    ${PARSERLOG_CLI_CONSOLE_TEST_SOURCES}
)
