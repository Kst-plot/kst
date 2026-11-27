# Core tests, built with -DKST_BUILD_TESTS=ON and run with ctest.
find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Test)
set(CMAKE_AUTOMOC ON)

add_executable(testdatavectorstreaming testdatavectorstreaming.cpp)
target_link_libraries(testdatavectorstreaming PRIVATE Kst6Core Qt6::Test)
# plugins are found relative to the executable, so run it from the build's bin directory
set_target_properties(testdatavectorstreaming PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
add_test(NAME testdatavectorstreaming COMMAND testdatavectorstreaming)
set_tests_properties(testdatavectorstreaming PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# SSDB plugin end to end (needs the database and ssdb-synth binaries from the Rust workspace)
if(TARGET datasource_ssdb)
    add_executable(testssdbsource testssdbsource.cpp)
    target_link_libraries(testssdbsource PRIVATE Kst6Core Qt6::Test Qt6::Network)
    target_compile_definitions(testssdbsource PRIVATE SSDB_BIN_DIR="${SSDB_WORKSPACE_ROOT}/target/release")
    set_target_properties(testssdbsource PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
    add_dependencies(testssdbsource datasource_ssdb)
    add_test(NAME testssdbsource COMMAND testssdbsource)
    set_tests_properties(testssdbsource PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
