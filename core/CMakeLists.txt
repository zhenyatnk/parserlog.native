file(GLOB PARSERLOG_CORE_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/include/parserlog.native/core/*.hpp"
)
file(GLOB PARSERLOG_CORE_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Iterators/*.cpp"
)
file(GLOB PARSERLOG_CORE_TESTS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/test/*.cpp"
)

add_library(parserlog.native_core STATIC
    ${PARSERLOG_CORE_HEADERS}
    ${PARSERLOG_CORE_SOURCES}
)

target_include_directories(parserlog.native_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(parserlog.native_core PUBLIC parserlog.native_model)

add_executable(parserlog.native_core_test
    ${PARSERLOG_CORE_TESTS}
)

target_link_libraries(parserlog.native_core_test PRIVATE
    parserlog.native_core
    GTest::gtest
    Threads::Threads
)

add_test(NAME parserlog.native_core
         COMMAND parserlog.native_core_test --gtest_output=xml:parserlog.native_core_test.xml)

source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES
    ${PARSERLOG_CORE_HEADERS}
    ${PARSERLOG_CORE_SOURCES}
    ${PARSERLOG_CORE_TESTS}
)
