# Integration tests: real datasource plugins reading real files (fixtures in tests/data).
# A test skips only when its plugin was not built (optional dependency); a missing fixture fails.

foreach(test_name testdatasource testdatamatrix)
  kst_add_test(${test_name}
    SOURCES ${test_name}.cpp ${test_name}.h
    LIBS Kst6Core Kst6Math
    DEFINITIONS KST_SRC_DIR=${PROJECT_SOURCE_DIR}
    LABELS integration)
endforeach()

# DataVector with growing and streaming sources
kst_add_test(testdatavectorstreaming
  SOURCES testdatavectorstreaming.cpp
  LIBS Kst6Core
  LABELS integration)

# Short names stay unique, and references find their objects, when old session files are loaded
# after a data source changed its automatic primitives (the duplicate X574 bug, 2026-12-03)
kst_add_test(testshortnames
  SOURCES testshortnames.cpp
  LIBS Kst6Core
  LABELS integration)

# Session files from earlier Kst versions (tests/data/sessions) load, save and reload unchanged
kst_add_test(testsessionroundtrip
  SOURCES testsessionroundtrip.cpp
  LIBS Kst6App
  DEFINITIONS KST_SRC_DIR=${PROJECT_SOURCE_DIR}
  LABELS integration
  TIMEOUT 60)

# Not a test: writes a current-format session from a Kst command line (tests/data/sessions/README.md)
add_executable(writesession writesession.cpp)
target_link_libraries(writesession PRIVATE Kst6App)
set_target_properties(writesession PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# Dialogs never run a nested event loop, and none is shown in non-interactive mode
# (devel-docs/demodal_plan.md)
kst_add_test(testnonblockingdialogs
  SOURCES testnonblockingdialogs.cpp
  LIBS Kst6App
  DEFINITIONS KST_SRC_DIR=${PROJECT_SOURCE_DIR}
  LABELS integration
  TIMEOUT 60)

# Edit dialogs cope with their object being changed or deleted elsewhere; "New ..." buttons
# open non-modal dialogs (devel-docs/demodal_plan.md, steps e and f)
kst_add_test(testeditdialogs
  SOURCES testeditdialogs.cpp
  LIBS Kst6App
  LABELS integration
  TIMEOUT 60)

# The Equation and Event Monitor dialogs refuse bad expressions and say what is wrong
# (devel-docs/messages_plan.md)
kst_add_test(testexpressiondialogs
  SOURCES testexpressiondialogs.cpp
  LIBS Kst6App
  LABELS integration
  TIMEOUT 60)

# kst's own warnings and errors in the status bar: kept, grouped, summarised; the log icon
# (devel-docs/messages_plan.md)
kst_add_test(teststatusmessages
  SOURCES teststatusmessages.cpp
  LIBS Kst6App
  LABELS integration
  TIMEOUT 60)

# The IPC server over its socket: handshake, framing, objects, batches, session calls, the
# execution gate, and the kst binary started --headless --ipc-socket (devel-docs/ipc_protocol.md)
kst_add_test(testipcserver
  SOURCES testipcserver.cpp
  LIBS Kst6App
  LABELS integration
  TIMEOUT 120)
