file(GLOB PARSERLOG_MODEL_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/include/parserlog.native/model/*.hpp"
)
file(GLOB PARSERLOG_MODEL_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)
file(GLOB PARSERLOG_MODEL_TESTS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/test/*.cpp"
)

add_library(parserlog.native_model STATIC
    ${PARSERLOG_MODEL_HEADERS}
    ${PARSERLOG_MODEL_SOURCES}
)

target_include_directories(parserlog.native_model PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)

add_executable(parserlog.native_model_test
    ${PARSERLOG_MODEL_TESTS}
)

target_link_libraries(parserlog.native_model_test PRIVATE
    parserlog.native_model
    GTest::gtest
    Threads::Threads
)

add_test(NAME parserlog.native_model
         COMMAND parserlog.native_model_test --gtest_output=xml:parserlog.native_model_test.xml)

source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES
    ${PARSERLOG_MODEL_HEADERS}
    ${PARSERLOG_MODEL_SOURCES}
    ${PARSERLOG_MODEL_TESTS}
)
