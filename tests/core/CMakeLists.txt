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

# The data wizard and legacy dialogs with SSDB addresses (revived regression test; runs the real
# database on an empty store)
if(TARGET datasource_ssdb)
    add_executable(testwizardssdb testwizardssdb.cpp)
    target_link_libraries(testwizardssdb PRIVATE Kst6App Qt6::Test Qt6::Network)
    target_compile_definitions(testwizardssdb PRIVATE SSDB_BIN_DIR="${SSDB_WORKSPACE_ROOT}/target/release")
    set_target_properties(testwizardssdb PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
    add_dependencies(testwizardssdb datasource_ssdb datasource_ascii)
    add_test(NAME testwizardssdb COMMAND testwizardssdb)
    set_tests_properties(testwizardssdb PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
endif()

# Application settings are read back after a restart (the [%General] bug, fixed 2026-11-28)
add_executable(testapplicationsettings testapplicationsettings.cpp)
target_link_libraries(testapplicationsettings PRIVATE Kst6App Qt6::Test)
set_target_properties(testapplicationsettings PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
add_test(NAME testapplicationsettings COMMAND testapplicationsettings)

# Short names stay unique, and references find their objects, when old session files are loaded
# after a data source changed its automatic primitives (the duplicate X574 bug, 2026-12-03)
add_executable(testshortnames testshortnames.cpp)
target_link_libraries(testshortnames PRIVATE Kst6Core Qt6::Test)
set_target_properties(testshortnames PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
add_test(NAME testshortnames COMMAND testshortnames)
set_tests_properties(testshortnames PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Core tests from tests/regressions that need no datasource plugin (prepared datasources and
# matrix frame counts, revived 2026-11-29)
foreach(test_name testdatasourcepreparation testmatrixframecount)
    add_executable(${test_name} ../regressions/${test_name}.cpp)
    target_include_directories(${test_name} PRIVATE ../regressions)
    target_link_libraries(${test_name} PRIVATE Kst6Core Qt6::Test)
    set_target_properties(${test_name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
    add_test(NAME ${test_name} COMMAND ${test_name})
    set_tests_properties(${test_name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

# Session versions and legacy line-width migration remain stable across format upgrades.
add_executable(testsessionformat testsessionformat.cpp)
target_link_libraries(testsessionformat PRIVATE Kst6Core Kst6Math Qt6::Gui Qt6::Test)
set_target_properties(testsessionformat PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
add_test(NAME testsessionformat COMMAND testsessionformat)
set_tests_properties(testsessionformat PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
