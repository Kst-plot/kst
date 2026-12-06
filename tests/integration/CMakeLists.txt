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
