# Kst tests. Enabled with -DKST_BUILD_TESTS=ON; run with ctest from the build directory.
#
# Labels select a tier:  ctest -L unit          (fast, no plugins or external files)
#                        ctest -L integration   (datasource plugins reading fixture files)
#                        ctest -L ssdb          (needs the SSDB Rust binaries)
#                        ctest -L clients       (pykst and kstrs against a headless kst; pykst docs)
# Layout: unit/, integration/, ssdb/ (one per label); common/ shared headers; data/ fixtures.
# Manual data generators live in tools/, not here. See devel-docs/test_plan.md.

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Test)
set(CMAKE_AUTOMOC ON)

# kst_add_test(<name>
#     SOURCES <files...>        sources, relative to the calling directory (headers allowed)
#     [LIBS <targets...>]       linked in addition to Qt6::Test
#     [LABELS <labels...>]      ctest labels
#     [DEFINITIONS <defs...>]   compile definitions
#     [TIMEOUT <seconds>])
#
# The executable goes to <build>/bin because datasource plugins are found relative to it. The test
# runs with the offscreen Qt platform and, in a sanitizer build, the known leaks in lsan.supp
# suppressed.
function(kst_add_test name)
  cmake_parse_arguments(T "" "TIMEOUT" "SOURCES;LIBS;LABELS;DEFINITIONS" ${ARGN})
  add_executable(${name} ${T_SOURCES})
  target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/common)
  target_link_libraries(${name} PRIVATE Qt6::Test ${T_LIBS})
  if(T_DEFINITIONS)
    target_compile_definitions(${name} PRIVATE ${T_DEFINITIONS})
  endif()
  set_target_properties(${name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen;LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_FUNCTION_LIST_DIR}/lsan.supp:print_suppressions=0")
  if(T_LABELS)
    set_tests_properties(${name} PROPERTIES LABELS "${T_LABELS}")
  endif()
  if(T_TIMEOUT)
    set_tests_properties(${name} PROPERTIES TIMEOUT ${T_TIMEOUT})
  endif()
endfunction()

# No new nested event loops (static QMessageBox/QFileDialog/QInputDialog calls, processEvents());
# known sites are in nested_event_loops.allow. See devel-docs/demodal_plan.md.
find_program(KST_BASH bash)
if(KST_BASH)
  add_test(NAME nested_event_loops
    COMMAND ${KST_BASH} ${CMAKE_CURRENT_SOURCE_DIR}/check_nested_event_loops.sh ${PROJECT_SOURCE_DIR})
  set_tests_properties(nested_event_loops PROPERTIES LABELS lint)
endif()

# The scripting clients in clients/ against the kst built here (devel-docs/ipc_protocol.md).
# Optional: each needs its toolchain (python3; cargo, with serde_json in its cache or reachable).
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND AND TARGET kst)
  add_test(NAME pykst
    COMMAND ${Python3_EXECUTABLE} -m unittest discover -s tests
    WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}/clients/python)
  # The checked-in schema and generated layer match what this kst describes.
  add_test(NAME pykst_generated_current
    COMMAND ${Python3_EXECUTABLE} tools/generate.py --check --kst $<TARGET_FILE:kst>
    WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}/clients/python)
  set_tests_properties(pykst pykst_generated_current PROPERTIES
    LABELS clients TIMEOUT 300 ENVIRONMENT "KST_BINARY=$<TARGET_FILE:kst>")
  # pykst's manual builds without warnings (skipped without Sphinx).
  add_test(NAME pykst_docs
    COMMAND ${Python3_EXECUTABLE} tools/build_docs.py ${CMAKE_BINARY_DIR}/clients-python-docs
    WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}/clients/python)
  set_tests_properties(pykst_docs PROPERTIES LABELS clients TIMEOUT 300 SKIP_RETURN_CODE 77)
endif()

find_program(KST_CARGO cargo)
if(KST_CARGO AND KST_BASH AND TARGET kst)
  # Offline: skipped unless serde_json is in cargo's cache.
  add_test(NAME kstrs
    COMMAND ${KST_BASH} ${CMAKE_CURRENT_SOURCE_DIR}/run_kstrs_tests.sh ${KST_CARGO} ${PROJECT_SOURCE_DIR}/clients/rust)
  set_tests_properties(kstrs PROPERTIES
    LABELS clients TIMEOUT 600 SKIP_RETURN_CODE 77
    ENVIRONMENT "KST_BINARY=$<TARGET_FILE:kst>;CARGO_TARGET_DIR=${CMAKE_BINARY_DIR}/clients-rust")
endif()

add_subdirectory(unit)
add_subdirectory(integration)
add_subdirectory(ssdb)
